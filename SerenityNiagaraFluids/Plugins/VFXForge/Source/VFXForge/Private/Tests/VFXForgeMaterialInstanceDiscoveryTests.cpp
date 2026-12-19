#if WITH_DEV_AUTOMATION_TESTS

#include "AssetRegistry/AssetRegistryModule.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/Texture.h"
#include "Engine/Texture2D.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/AutomationTest.h"
#include "StaticParameterSet.h"
#include "UObject/Package.h"
#include "VFXForgeMaterialInstanceToolset.h"
#include "VFXForgeToolRegistry.h"

namespace
{
void DiscardScratchAsset(UObject* Asset)
{
	if (!Asset) return;
	UPackage* Package = Asset->GetOutermost();
	FAssetRegistryModule::AssetDeleted(Asset);
	Asset->ClearFlags(RF_Public | RF_Standalone);
	Asset->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
	Asset->MarkAsGarbage();
	if (Package) Package->SetDirtyFlag(false);
}

struct FDiscoveryFixtureScope
{
	TArray<TWeakObjectPtr<UObject>> OwnedAssets;

	~FDiscoveryFixtureScope()
	{
		for (int32 Index = OwnedAssets.Num() - 1; Index >= 0; --Index)
		{
			if (UObject* Asset = OwnedAssets[Index].Get())
			{
				DiscardScratchAsset(Asset);
			}
		}
	}

	void Track(UObject* Asset)
	{
		if (Asset)
		{
			OwnedAssets.Add(Asset);
		}
	}
};

struct FMIStateSnapshot
{
	bool bDirty = false;
	TArray<FScalarParameterValue> Scalars;
	TArray<FVectorParameterValue> Vectors;
	TArray<FTextureParameterValue> Textures;
	TArray<FStaticSwitchParameter> StaticSwitches;

	static FMIStateSnapshot Capture(const UMaterialInstanceConstant* Instance)
	{
		FMIStateSnapshot Snapshot;
		if (Instance)
		{
			Snapshot.bDirty = Instance->GetOutermost()->IsDirty();
			Snapshot.Scalars = Instance->ScalarParameterValues;
			Snapshot.Vectors = Instance->VectorParameterValues;
			Snapshot.Textures = Instance->TextureParameterValues;
			Snapshot.StaticSwitches = Instance->GetStaticParameters().StaticSwitchParameters;
		}
		return Snapshot;
	}

	bool Matches(const UMaterialInstanceConstant* Instance) const
	{
		if (!Instance) return false;
		if (Instance->GetOutermost()->IsDirty() != bDirty) return false;
		if (Instance->ScalarParameterValues.Num() != Scalars.Num()) return false;
		for (int32 Index = 0; Index < Scalars.Num(); ++Index)
		{
			if (Instance->ScalarParameterValues[Index].ParameterInfo != Scalars[Index].ParameterInfo ||
				Instance->ScalarParameterValues[Index].ParameterValue != Scalars[Index].ParameterValue ||
				Instance->ScalarParameterValues[Index].ExpressionGUID != Scalars[Index].ExpressionGUID)
			{
				return false;
			}
		}
		if (Instance->VectorParameterValues.Num() != Vectors.Num()) return false;
		for (int32 Index = 0; Index < Vectors.Num(); ++Index)
		{
			if (Instance->VectorParameterValues[Index].ParameterInfo != Vectors[Index].ParameterInfo ||
				Instance->VectorParameterValues[Index].ParameterValue != Vectors[Index].ParameterValue ||
				Instance->VectorParameterValues[Index].ExpressionGUID != Vectors[Index].ExpressionGUID)
			{
				return false;
			}
		}
		if (Instance->TextureParameterValues.Num() != Textures.Num()) return false;
		for (int32 Index = 0; Index < Textures.Num(); ++Index)
		{
			if (Instance->TextureParameterValues[Index].ParameterInfo != Textures[Index].ParameterInfo ||
				Instance->TextureParameterValues[Index].ParameterValue != Textures[Index].ParameterValue ||
				Instance->TextureParameterValues[Index].ExpressionGUID != Textures[Index].ExpressionGUID)
			{
				return false;
			}
		}
		const TArray<FStaticSwitchParameter>& CurrentSwitches = Instance->GetStaticParameters().StaticSwitchParameters;
		if (CurrentSwitches.Num() != StaticSwitches.Num()) return false;
		for (int32 Index = 0; Index < StaticSwitches.Num(); ++Index)
		{
			if (CurrentSwitches[Index].ParameterInfo != StaticSwitches[Index].ParameterInfo ||
				CurrentSwitches[Index].Value != StaticSwitches[Index].Value ||
				CurrentSwitches[Index].bOverride != StaticSwitches[Index].bOverride ||
				CurrentSwitches[Index].ExpressionGUID != StaticSwitches[Index].ExpressionGUID)
			{
				return false;
			}
		}
		return true;
	}
};

const TSharedPtr<FJsonObject>* FindParameterEntry(const TArray<TSharedPtr<FJsonValue>>& Array, const FString& Name, const FString& ExpectedType)
{
	for (const TSharedPtr<FJsonValue>& Val : Array)
	{
		if (!Val.IsValid()) continue;
		const TSharedPtr<FJsonObject>* Obj = nullptr;
		if (Val->TryGetObject(Obj) && Obj && Obj->IsValid())
		{
			FString EntryName, EntryType;
			if ((*Obj)->TryGetStringField(TEXT("name"), EntryName) && EntryName == Name &&
				(*Obj)->TryGetStringField(TEXT("type"), EntryType) && EntryType == ExpectedType)
			{
				return Obj;
			}
		}
	}
	return nullptr;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialInstanceDiscoveryTest,
	"VFXForge.MaterialInstance.ParameterDiscovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialInstanceDiscoveryTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FDiscoveryFixtureScope CleanupScope;

	FVFXForgeToolRegistry Registry;
	FVFXForgeMaterialInstanceToolset Toolset;
	Toolset.RegisterTools(Registry);

	// Verify existing engine texture for positive non-null texture readback
	const FString EngineTexturePath = TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture");
	UTexture* EngineTexture = Cast<UTexture>(StaticLoadObject(UTexture::StaticClass(), nullptr, *EngineTexturePath));
	if (!TestNotNull(TEXT("Engine DefaultTexture exists and loads"), EngineTexture))
	{
		return false;
	}

	const FString Suffix = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString RootMatName = TEXT("M_Discover_Root_") + Suffix;
	const FString RootPackageName = TEXT("/Game/_VFXForge_QA_Scratch/") + RootMatName;
	const FString RootPath = FString::Printf(TEXT("%s.%s"), *RootPackageName, *RootMatName);

	const FString ParentInstanceName = TEXT("MI_Discover_Parent_") + Suffix;
	const FString ParentPackageName = TEXT("/Game/_VFXForge_QA_Scratch/") + ParentInstanceName;
	const FString ParentPath = FString::Printf(TEXT("%s.%s"), *ParentPackageName, *ParentInstanceName);

	const FString ChildInstanceName = TEXT("MI_Discover_Child_") + Suffix;
	const FString ChildPackageName = TEXT("/Game/_VFXForge_QA_Scratch/") + ChildInstanceName;
	const FString ChildPath = FString::Printf(TEXT("%s.%s"), *ChildPackageName, *ChildInstanceName);

	// 1. Create Root Material with 4 parameters:
	//    - Roughness (scalar, default 0.5f)
	//    - BaseColor (vector, default 1, 0, 0, 1)
	//    - UnassignedMap (texture, nullptr)
	//    - DefaultMap (texture, EngineTexture)
	UPackage* RootPackage = CreatePackage(*RootPackageName);
	if (!TestNotNull(TEXT("Root package created"), RootPackage)) return false;
	UMaterial* RootMaterial = NewObject<UMaterial>(RootPackage, *RootMatName, RF_Public | RF_Standalone | RF_Transactional);
	if (!TestNotNull(TEXT("Root material created"), RootMaterial)) return false;
	CleanupScope.Track(RootMaterial);

	UMaterialExpressionScalarParameter* ScalarExpr = Cast<UMaterialExpressionScalarParameter>(
		UMaterialEditingLibrary::CreateMaterialExpression(RootMaterial, UMaterialExpressionScalarParameter::StaticClass()));
	if (!TestNotNull(TEXT("Scalar expression created"), ScalarExpr)) return false;
	ScalarExpr->ParameterName = TEXT("Roughness");
	ScalarExpr->DefaultValue = 0.5f;
	ScalarExpr->ExpressionGUID = FGuid::NewGuid();

	UMaterialExpressionVectorParameter* VectorExpr = Cast<UMaterialExpressionVectorParameter>(
		UMaterialEditingLibrary::CreateMaterialExpression(RootMaterial, UMaterialExpressionVectorParameter::StaticClass()));
	if (!TestNotNull(TEXT("Vector expression created"), VectorExpr)) return false;
	VectorExpr->ParameterName = TEXT("BaseColor");
	VectorExpr->DefaultValue = FLinearColor(1.0f, 0.0f, 0.0f, 1.0f);
	VectorExpr->ExpressionGUID = FGuid::NewGuid();

	UMaterialExpressionTextureSampleParameter2D* UnassignedTexExpr = Cast<UMaterialExpressionTextureSampleParameter2D>(
		UMaterialEditingLibrary::CreateMaterialExpression(RootMaterial, UMaterialExpressionTextureSampleParameter2D::StaticClass()));
	if (!TestNotNull(TEXT("Unassigned texture expression created"), UnassignedTexExpr)) return false;
	UnassignedTexExpr->ParameterName = TEXT("UnassignedMap");
	UnassignedTexExpr->Texture = nullptr;
	UnassignedTexExpr->ExpressionGUID = FGuid::NewGuid();

	UMaterialExpressionTextureSampleParameter2D* AssignedTexExpr = Cast<UMaterialExpressionTextureSampleParameter2D>(
		UMaterialEditingLibrary::CreateMaterialExpression(RootMaterial, UMaterialExpressionTextureSampleParameter2D::StaticClass()));
	if (!TestNotNull(TEXT("Assigned texture expression created"), AssignedTexExpr)) return false;
	AssignedTexExpr->ParameterName = TEXT("DefaultMap");
	AssignedTexExpr->Texture = EngineTexture;
	AssignedTexExpr->ExpressionGUID = FGuid::NewGuid();

	RootMaterial->PostEditChange();
	FAssetRegistryModule::AssetCreated(RootMaterial);

	// 2. Create Parent MIC and override Roughness to 0.8f
	UPackage* ParentPackage = CreatePackage(*ParentPackageName);
	if (!TestNotNull(TEXT("Parent package created"), ParentPackage)) return false;
	UMaterialInstanceConstant* ParentInstance = NewObject<UMaterialInstanceConstant>(
		ParentPackage, *ParentInstanceName, RF_Public | RF_Standalone | RF_Transactional);
	if (!TestNotNull(TEXT("Parent instance created"), ParentInstance)) return false;
	CleanupScope.Track(ParentInstance);

	ParentInstance->SetParentEditorOnly(RootMaterial);
	ParentInstance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Roughness")), 0.8f);
	ParentInstance->PostEditChange();
	FAssetRegistryModule::AssetCreated(ParentInstance);

	// 3. Create Child MIC with parent ParentInstance (clean, no local overrides initially)
	UPackage* ChildPackage = CreatePackage(*ChildPackageName);
	if (!TestNotNull(TEXT("Child package created"), ChildPackage)) return false;
	UMaterialInstanceConstant* ChildInstance = NewObject<UMaterialInstanceConstant>(
		ChildPackage, *ChildInstanceName, RF_Public | RF_Standalone | RF_Transactional);
	if (!TestNotNull(TEXT("Child instance created"), ChildInstance)) return false;
	CleanupScope.Track(ChildInstance);

	ChildInstance->SetParentEditorOnly(ParentInstance);
	ChildInstance->PostEditChange();
	FAssetRegistryModule::AssetCreated(ChildInstance);

	// ---- SNAPSHOT 1: Capture state before initial inspect ----
	const bool bRootDirtyBeforeP1 = RootPackage->IsDirty();
	const FMIStateSnapshot ParentSnapBeforeP1 = FMIStateSnapshot::Capture(ParentInstance);
	const FMIStateSnapshot ChildSnapBeforeP1 = FMIStateSnapshot::Capture(ChildInstance);

	// 4. Test Inspect Child MIC (Phase 1: Discovering inherited parameters)
	{
		TSharedRef<FJsonObject> InspectInput = MakeShared<FJsonObject>();
		InspectInput->SetStringField(TEXT("asset_path"), ChildPath);
		TSharedPtr<FJsonObject> InspectResult;

		const bool bInspectOk = Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("inspect_material_instance"), InspectInput, InspectResult);
		if (!TestTrue(TEXT("inspect_material_instance executes on clean Child MIC"), bInspectOk) ||
			!TestTrue(TEXT("Inspect result valid"), InspectResult.IsValid()) ||
			!TestTrue(TEXT("Inspect reports success"), InspectResult->GetBoolField(TEXT("success"))))
		{
			return false;
		}

		// Legacy field preservation
		TestEqual(TEXT("Inspect reports exact child asset_path"), InspectResult->GetStringField(TEXT("asset_path")), ChildPath);
		TestEqual(TEXT("Inspect reports parent_path"), InspectResult->GetStringField(TEXT("parent_path")), ParentInstance->GetPathName());
		TestEqual(TEXT("Inspect reports package_dirty accurately"), InspectResult->GetBoolField(TEXT("package_dirty")), ChildSnapBeforeP1.bDirty);

		const TArray<TSharedPtr<FJsonValue>>* ScalarOverrides = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* VectorOverrides = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* TextureOverrides = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* StaticSwitchOverrides = nullptr;
		TestTrue(TEXT("scalar_overrides present"), InspectResult->TryGetArrayField(TEXT("scalar_overrides"), ScalarOverrides) && ScalarOverrides);
		TestTrue(TEXT("vector_overrides present"), InspectResult->TryGetArrayField(TEXT("vector_overrides"), VectorOverrides) && VectorOverrides);
		TestTrue(TEXT("texture_overrides present"), InspectResult->TryGetArrayField(TEXT("texture_overrides"), TextureOverrides) && TextureOverrides);
		TestTrue(TEXT("static_switch_overrides present"), InspectResult->TryGetArrayField(TEXT("static_switch_overrides"), StaticSwitchOverrides) && StaticSwitchOverrides);
		TestEqual(TEXT("Child MIC has 0 scalar overrides initially"), ScalarOverrides ? ScalarOverrides->Num() : -1, 0);
		TestEqual(TEXT("Child MIC has 0 vector overrides initially"), VectorOverrides ? VectorOverrides->Num() : -1, 0);
		TestEqual(TEXT("Child MIC has 0 texture overrides initially"), TextureOverrides ? TextureOverrides->Num() : -1, 0);
		TestEqual(TEXT("Child MIC has 0 static switch overrides initially"), StaticSwitchOverrides ? StaticSwitchOverrides->Num() : -1, 0);

		// Discovery parameters array
		const TArray<TSharedPtr<FJsonValue>>* ParametersArray = nullptr;
		if (!TestTrue(TEXT("parameters array present in inspect result"), InspectResult->TryGetArrayField(TEXT("parameters"), ParametersArray) && ParametersArray) ||
			!TestEqual(TEXT("parameters array contains 4 entries"), ParametersArray->Num(), 4))
		{
			return false;
		}

		// Verify sort order: scalar (index 0), vector (index 1), textures (indices 2, 3 sorted by name)
		const TSharedPtr<FJsonObject>* Param0 = nullptr;
		const TSharedPtr<FJsonObject>* Param1 = nullptr;
		const TSharedPtr<FJsonObject>* Param2 = nullptr;
		const TSharedPtr<FJsonObject>* Param3 = nullptr;
		if (!TestTrue(TEXT("Param 0 is object"), (*ParametersArray)[0].IsValid() && (*ParametersArray)[0]->TryGetObject(Param0) && Param0 && Param0->IsValid()) ||
			!TestTrue(TEXT("Param 1 is object"), (*ParametersArray)[1].IsValid() && (*ParametersArray)[1]->TryGetObject(Param1) && Param1 && Param1->IsValid()) ||
			!TestTrue(TEXT("Param 2 is object"), (*ParametersArray)[2].IsValid() && (*ParametersArray)[2]->TryGetObject(Param2) && Param2 && Param2->IsValid()) ||
			!TestTrue(TEXT("Param 3 is object"), (*ParametersArray)[3].IsValid() && (*ParametersArray)[3]->TryGetObject(Param3) && Param3 && Param3->IsValid()))
		{
			return false;
		}

		TestEqual(TEXT("Param 0 type is scalar"), (*Param0)->GetStringField(TEXT("type")), FString(TEXT("scalar")));
		TestEqual(TEXT("Param 1 type is vector"), (*Param1)->GetStringField(TEXT("type")), FString(TEXT("vector")));
		TestEqual(TEXT("Param 2 type is texture"), (*Param2)->GetStringField(TEXT("type")), FString(TEXT("texture")));
		TestEqual(TEXT("Param 3 type is texture"), (*Param3)->GetStringField(TEXT("type")), FString(TEXT("texture")));
		TestEqual(TEXT("Texture parameters sorted by name: DefaultMap first"), (*Param2)->GetStringField(TEXT("name")), FString(TEXT("DefaultMap")));
		TestEqual(TEXT("Texture parameters sorted by name: UnassignedMap second"), (*Param3)->GetStringField(TEXT("name")), FString(TEXT("UnassignedMap")));

		// 1. Verify Roughness (inherited from Parent MIC's override of 0.8f)
		const TSharedPtr<FJsonObject>* RoughnessObj = FindParameterEntry(*ParametersArray, TEXT("Roughness"), TEXT("scalar"));
		if (TestNotNull(TEXT("Roughness parameter entry found"), RoughnessObj) && RoughnessObj->IsValid())
		{
			TestEqual(TEXT("Roughness association"), (*RoughnessObj)->GetStringField(TEXT("association")), FString(TEXT("GlobalParameter")));
			TestEqual(TEXT("Roughness index"), static_cast<int32>((*RoughnessObj)->GetNumberField(TEXT("index"))), INDEX_NONE);
			TestTrue(TEXT("Roughness value_resolved is true"), (*RoughnessObj)->GetBoolField(TEXT("value_resolved")));
			TestEqual(TEXT("Roughness inherits Parent MIC override 0.8f"), (*RoughnessObj)->GetNumberField(TEXT("effective_value")), 0.8);
			TestFalse(TEXT("Roughness is_overridden_in_instance is false for clean child"), (*RoughnessObj)->GetBoolField(TEXT("is_overridden_in_instance")));
		}

		// 2. Verify BaseColor (inherited from Root Material default 1,0,0,1)
		const TSharedPtr<FJsonObject>* BaseColorObj = FindParameterEntry(*ParametersArray, TEXT("BaseColor"), TEXT("vector"));
		if (TestNotNull(TEXT("BaseColor parameter entry found"), BaseColorObj) && BaseColorObj->IsValid())
		{
			TestEqual(TEXT("BaseColor association"), (*BaseColorObj)->GetStringField(TEXT("association")), FString(TEXT("GlobalParameter")));
			TestEqual(TEXT("BaseColor index"), static_cast<int32>((*BaseColorObj)->GetNumberField(TEXT("index"))), INDEX_NONE);
			TestTrue(TEXT("BaseColor value_resolved is true"), (*BaseColorObj)->GetBoolField(TEXT("value_resolved")));
			const TSharedPtr<FJsonObject>* ColorVal = nullptr;
			if (TestTrue(TEXT("BaseColor effective_value is object"), (*BaseColorObj)->TryGetObjectField(TEXT("effective_value"), ColorVal) && ColorVal && ColorVal->IsValid()))
			{
				TestEqual(TEXT("BaseColor R is 1.0"), (*ColorVal)->GetNumberField(TEXT("r")), 1.0);
				TestEqual(TEXT("BaseColor G is 0.0"), (*ColorVal)->GetNumberField(TEXT("g")), 0.0);
				TestEqual(TEXT("BaseColor B is 0.0"), (*ColorVal)->GetNumberField(TEXT("b")), 0.0);
				TestEqual(TEXT("BaseColor A is 1.0"), (*ColorVal)->GetNumberField(TEXT("a")), 1.0);
			}
			TestFalse(TEXT("BaseColor is_overridden_in_instance is false for clean child"), (*BaseColorObj)->GetBoolField(TEXT("is_overridden_in_instance")));
		}

		// 3. Verify DefaultMap (positive non-null engine texture readback)
		const TSharedPtr<FJsonObject>* DefaultMapObj = FindParameterEntry(*ParametersArray, TEXT("DefaultMap"), TEXT("texture"));
		if (TestNotNull(TEXT("DefaultMap parameter entry found"), DefaultMapObj) && DefaultMapObj->IsValid())
		{
			TestEqual(TEXT("DefaultMap association"), (*DefaultMapObj)->GetStringField(TEXT("association")), FString(TEXT("GlobalParameter")));
			TestEqual(TEXT("DefaultMap index"), static_cast<int32>((*DefaultMapObj)->GetNumberField(TEXT("index"))), INDEX_NONE);
			TestTrue(TEXT("DefaultMap value_resolved is true"), (*DefaultMapObj)->GetBoolField(TEXT("value_resolved")));
			FString ResolvedTexPath;
			TestTrue(TEXT("DefaultMap effective_value is string path"), (*DefaultMapObj)->TryGetStringField(TEXT("effective_value"), ResolvedTexPath));
			TestEqual(TEXT("DefaultMap matches engine texture object path"), ResolvedTexPath, EngineTexture->GetPathName());
			TestFalse(TEXT("DefaultMap is_overridden_in_instance is false for clean child"), (*DefaultMapObj)->GetBoolField(TEXT("is_overridden_in_instance")));
		}

		// 4. Verify UnassignedMap (null texture nullptr: value_resolved=true, effective_value=null)
		const TSharedPtr<FJsonObject>* UnassignedMapObj = FindParameterEntry(*ParametersArray, TEXT("UnassignedMap"), TEXT("texture"));
		if (TestNotNull(TEXT("UnassignedMap parameter entry found"), UnassignedMapObj) && UnassignedMapObj->IsValid())
		{
			TestEqual(TEXT("UnassignedMap association"), (*UnassignedMapObj)->GetStringField(TEXT("association")), FString(TEXT("GlobalParameter")));
			TestEqual(TEXT("UnassignedMap index"), static_cast<int32>((*UnassignedMapObj)->GetNumberField(TEXT("index"))), INDEX_NONE);
			TestTrue(TEXT("UnassignedMap value_resolved is true"), (*UnassignedMapObj)->GetBoolField(TEXT("value_resolved")));
			const TSharedPtr<FJsonValue> NullVal = (*UnassignedMapObj)->TryGetField(TEXT("effective_value"));
			TestTrue(TEXT("UnassignedMap effective_value is null for nullptr texture"), NullVal.IsValid() && NullVal->IsNull());
			TestFalse(TEXT("UnassignedMap is_overridden_in_instance is false for clean child"), (*UnassignedMapObj)->GetBoolField(TEXT("is_overridden_in_instance")));
		}
	}

	// Verify exact state snapshots unchanged after Phase 1 inspect
	TestEqual(TEXT("Root package dirty state preserved after Phase 1 inspect"), RootPackage->IsDirty(), bRootDirtyBeforeP1);
	TestTrue(TEXT("Parent MIC overrides and dirty preserved after Phase 1 inspect"), ParentSnapBeforeP1.Matches(ParentInstance));
	TestTrue(TEXT("Child MIC overrides and dirty preserved after Phase 1 inspect"), ChildSnapBeforeP1.Matches(ChildInstance));

	// 5. Apply explicit Child MIC overrides:
	//    - BaseColor = (0, 1, 0, 1)
	//    - Roughness = 0.8f (EXACT same value as Parent override; local override must be true!)
	ChildInstance->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(TEXT("BaseColor")), FLinearColor(0.0f, 1.0f, 0.0f, 1.0f));
	ChildInstance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Roughness")), 0.8f);
	ChildInstance->PostEditChange();

	// ---- SNAPSHOT 2: Capture state before second inspect ----
	const bool bRootDirtyBeforeP2 = RootPackage->IsDirty();
	const FMIStateSnapshot ParentSnapBeforeP2 = FMIStateSnapshot::Capture(ParentInstance);
	const FMIStateSnapshot ChildSnapBeforeP2 = FMIStateSnapshot::Capture(ChildInstance);

	// 6. Test Inspect Child MIC (Phase 2: Overridden Child MIC)
	{
		TSharedRef<FJsonObject> InspectInput = MakeShared<FJsonObject>();
		InspectInput->SetStringField(TEXT("asset_path"), ChildPath);
		TSharedPtr<FJsonObject> InspectResult;

		const bool bInspectOk = Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("inspect_material_instance"), InspectInput, InspectResult);
		if (!TestTrue(TEXT("inspect_material_instance executes on overridden Child MIC"), bInspectOk) ||
			!TestTrue(TEXT("Inspect result valid"), InspectResult.IsValid()) ||
			!TestTrue(TEXT("Inspect reports success"), InspectResult->GetBoolField(TEXT("success"))))
		{
			return false;
		}

		const TArray<TSharedPtr<FJsonValue>>* ParametersArray = nullptr;
		if (!TestTrue(TEXT("parameters array present"), InspectResult->TryGetArrayField(TEXT("parameters"), ParametersArray) && ParametersArray))
		{
			return false;
		}

		// Same-as-parent override test: Roughness has same value (0.8f), but is_overridden_in_instance is true!
		const TSharedPtr<FJsonObject>* RoughnessObj = FindParameterEntry(*ParametersArray, TEXT("Roughness"), TEXT("scalar"));
		if (TestNotNull(TEXT("Roughness found after override"), RoughnessObj) && RoughnessObj->IsValid())
		{
			TestEqual(TEXT("Roughness effective_value remains 0.8f"), (*RoughnessObj)->GetNumberField(TEXT("effective_value")), 0.8);
			TestTrue(TEXT("Roughness is_overridden_in_instance is true for explicit override matching parent"), (*RoughnessObj)->GetBoolField(TEXT("is_overridden_in_instance")));
		}

		// Local override test: BaseColor updated to green
		const TSharedPtr<FJsonObject>* BaseColorObj = FindParameterEntry(*ParametersArray, TEXT("BaseColor"), TEXT("vector"));
		if (TestNotNull(TEXT("BaseColor found after override"), BaseColorObj) && BaseColorObj->IsValid())
		{
			const TSharedPtr<FJsonObject>* ColorVal = nullptr;
			if (TestTrue(TEXT("BaseColor effective_value is object"), (*BaseColorObj)->TryGetObjectField(TEXT("effective_value"), ColorVal) && ColorVal && ColorVal->IsValid()))
			{
				TestEqual(TEXT("BaseColor R is now 0.0"), (*ColorVal)->GetNumberField(TEXT("r")), 0.0);
				TestEqual(TEXT("BaseColor G is now 1.0"), (*ColorVal)->GetNumberField(TEXT("g")), 1.0);
			}
			TestTrue(TEXT("BaseColor is_overridden_in_instance is true"), (*BaseColorObj)->GetBoolField(TEXT("is_overridden_in_instance")));
		}

		// Textures remain un-overridden on child
		const TSharedPtr<FJsonObject>* DefaultMapObj = FindParameterEntry(*ParametersArray, TEXT("DefaultMap"), TEXT("texture"));
		if (TestNotNull(TEXT("DefaultMap found after override"), DefaultMapObj) && DefaultMapObj->IsValid())
		{
			TestFalse(TEXT("DefaultMap is_overridden_in_instance remains false"), (*DefaultMapObj)->GetBoolField(TEXT("is_overridden_in_instance")));
		}
		const TSharedPtr<FJsonObject>* UnassignedMapObj = FindParameterEntry(*ParametersArray, TEXT("UnassignedMap"), TEXT("texture"));
		if (TestNotNull(TEXT("UnassignedMap found after override"), UnassignedMapObj) && UnassignedMapObj->IsValid())
		{
			TestFalse(TEXT("UnassignedMap is_overridden_in_instance remains false"), (*UnassignedMapObj)->GetBoolField(TEXT("is_overridden_in_instance")));
		}

		// Legacy override arrays reflection
		const TArray<TSharedPtr<FJsonValue>>* ScalarOverrides = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* VectorOverrides = nullptr;
		TestTrue(TEXT("scalar_overrides present"), InspectResult->TryGetArrayField(TEXT("scalar_overrides"), ScalarOverrides) && ScalarOverrides);
		TestTrue(TEXT("vector_overrides present"), InspectResult->TryGetArrayField(TEXT("vector_overrides"), VectorOverrides) && VectorOverrides);
		TestEqual(TEXT("Child MIC has exactly 1 scalar override"), ScalarOverrides ? ScalarOverrides->Num() : -1, 1);
		TestEqual(TEXT("Child MIC has exactly 1 vector override"), VectorOverrides ? VectorOverrides->Num() : -1, 1);
	}

	// Verify exact state snapshots unchanged after Phase 2 inspect
	TestEqual(TEXT("Root package dirty state preserved after Phase 2 inspect"), RootPackage->IsDirty(), bRootDirtyBeforeP2);
	TestTrue(TEXT("Parent MIC overrides and dirty preserved after Phase 2 inspect"), ParentSnapBeforeP2.Matches(ParentInstance));
	TestTrue(TEXT("Child MIC overrides and dirty preserved after Phase 2 inspect"), ChildSnapBeforeP2.Matches(ChildInstance));

	// 7. Refusal Tests:
	// A. Wrong asset type (pass Root Material path -> expects ASSET_TYPE_MISMATCH)
	{
		TSharedRef<FJsonObject> WrongTypeInput = MakeShared<FJsonObject>();
		WrongTypeInput->SetStringField(TEXT("asset_path"), RootPath);
		TSharedPtr<FJsonObject> RefuseResult;
		const bool bOk = Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("inspect_material_instance"), WrongTypeInput, RefuseResult);
		TestFalse(TEXT("Wrong asset type inspection refused"), bOk);
		FString ErrorCode;
		if (RefuseResult.IsValid()) RefuseResult->TryGetStringField(TEXT("error_code"), ErrorCode);
		TestEqual(TEXT("Wrong asset type returns ASSET_TYPE_MISMATCH"), ErrorCode, FString(TEXT("ASSET_TYPE_MISMATCH")));
	}

	// B. Non-existent asset path -> expects ASSET_NOT_FOUND
	{
		TSharedRef<FJsonObject> MissingInput = MakeShared<FJsonObject>();
		MissingInput->SetStringField(TEXT("asset_path"), TEXT("/Game/_VFXForge_QA_Scratch/MI_NonExistent_9999"));
		TSharedPtr<FJsonObject> RefuseResult;
		const bool bOk = Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("inspect_material_instance"), MissingInput, RefuseResult);
		TestFalse(TEXT("Missing asset inspection refused"), bOk);
		FString ErrorCode;
		if (RefuseResult.IsValid()) RefuseResult->TryGetStringField(TEXT("error_code"), ErrorCode);
		TestEqual(TEXT("Missing asset returns ASSET_NOT_FOUND"), ErrorCode, FString(TEXT("ASSET_NOT_FOUND")));
	}

	// C. Empty asset path -> expects INVALID_ARGUMENT
	{
		TSharedRef<FJsonObject> EmptyInput = MakeShared<FJsonObject>();
		EmptyInput->SetStringField(TEXT("asset_path"), TEXT(""));
		TSharedPtr<FJsonObject> RefuseResult;
		const bool bOk = Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("inspect_material_instance"), EmptyInput, RefuseResult);
		TestFalse(TEXT("Empty asset_path inspection refused"), bOk);
		FString ErrorCode;
		if (RefuseResult.IsValid()) RefuseResult->TryGetStringField(TEXT("error_code"), ErrorCode);
		TestEqual(TEXT("Empty asset_path returns INVALID_ARGUMENT"), ErrorCode, FString(TEXT("INVALID_ARGUMENT")));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
