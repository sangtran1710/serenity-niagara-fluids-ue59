#if WITH_DEV_AUTOMATION_TESTS

#include "AssetRegistry/AssetRegistryModule.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/Texture.h"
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

struct FResetFixtureScope
{
	TArray<TWeakObjectPtr<UObject>> OwnedAssets;

	~FResetFixtureScope()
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
	FVFXForgeMaterialInstanceScopedResetParametersTest,
	"VFXForge.MaterialInstance.ScopedResetParameters",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialInstanceScopedResetParametersTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FResetFixtureScope CleanupScope;

	FVFXForgeToolRegistry Registry;
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>&) { return true; }));
	FVFXForgeMaterialInstanceToolset Toolset;
	Toolset.RegisterTools(Registry);

	const FString EngineTexturePath = TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture");
	UTexture* EngineTexture = Cast<UTexture>(StaticLoadObject(UTexture::StaticClass(), nullptr, *EngineTexturePath));
	if (!TestNotNull(TEXT("Engine DefaultTexture exists and loads"), EngineTexture)) return false;

	const FString OverrideTexturePath = TEXT("/Engine/EngineResources/WhiteSquareTexture.WhiteSquareTexture");
	UTexture* OverrideTexture = Cast<UTexture>(StaticLoadObject(UTexture::StaticClass(), nullptr, *OverrideTexturePath));
	if (!TestNotNull(TEXT("Engine WhiteSquareTexture exists and loads"), OverrideTexture)) return false;
	if (!TestTrue(TEXT("Override texture is distinct from inherited DefaultTexture"), OverrideTexture != EngineTexture)) return false;

	const FString Suffix = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString RootMatName = TEXT("M_Reset_Root_") + Suffix;
	const FString RootPackageName = TEXT("/Game/_VFXForge_QA_Scratch/") + RootMatName;
	const FString RootPath = FString::Printf(TEXT("%s.%s"), *RootPackageName, *RootMatName);

	const FString ParentInstanceName = TEXT("MI_Reset_Parent_") + Suffix;
	const FString ParentPackageName = TEXT("/Game/_VFXForge_QA_Scratch/") + ParentInstanceName;
	const FString ParentPath = FString::Printf(TEXT("%s.%s"), *ParentPackageName, *ParentInstanceName);

	const FString ChildInstanceName = TEXT("MI_Reset_Child_") + Suffix;
	const FString ChildPackageName = TEXT("/Game/_VFXForge_QA_Scratch/") + ChildInstanceName;
	const FString ChildPath = FString::Printf(TEXT("%s.%s"), *ChildPackageName, *ChildInstanceName);

	// 1. Root Material with Roughness (0.5), BaseColor (1,0,0,1), DefaultMap (EngineTexture), ExtraScalar (10.0), AnotherScalar (20.0)
	UPackage* RootPackage = CreatePackage(*RootPackageName);
	if (!TestNotNull(TEXT("Root package created"), RootPackage)) return false;
	UMaterial* RootMaterial = NewObject<UMaterial>(RootPackage, *RootMatName, RF_Public | RF_Standalone | RF_Transactional);
	if (!TestNotNull(TEXT("Root material created"), RootMaterial)) return false;
	CleanupScope.Track(RootMaterial);

	UMaterialExpressionScalarParameter* RoughnessExpr = Cast<UMaterialExpressionScalarParameter>(
		UMaterialEditingLibrary::CreateMaterialExpression(RootMaterial, UMaterialExpressionScalarParameter::StaticClass()));
	if (!TestNotNull(TEXT("Roughness expression created"), RoughnessExpr)) return false;
	RoughnessExpr->ParameterName = TEXT("Roughness");
	RoughnessExpr->DefaultValue = 0.5f;

	UMaterialExpressionVectorParameter* BaseColorExpr = Cast<UMaterialExpressionVectorParameter>(
		UMaterialEditingLibrary::CreateMaterialExpression(RootMaterial, UMaterialExpressionVectorParameter::StaticClass()));
	if (!TestNotNull(TEXT("BaseColor expression created"), BaseColorExpr)) return false;
	BaseColorExpr->ParameterName = TEXT("BaseColor");
	BaseColorExpr->DefaultValue = FLinearColor(1.0f, 0.0f, 0.0f, 1.0f);

	UMaterialExpressionTextureSampleParameter2D* DefaultMapExpr = Cast<UMaterialExpressionTextureSampleParameter2D>(
		UMaterialEditingLibrary::CreateMaterialExpression(RootMaterial, UMaterialExpressionTextureSampleParameter2D::StaticClass()));
	if (!TestNotNull(TEXT("DefaultMap expression created"), DefaultMapExpr)) return false;
	DefaultMapExpr->ParameterName = TEXT("DefaultMap");
	DefaultMapExpr->Texture = EngineTexture;

	UMaterialExpressionScalarParameter* ExtraExpr = Cast<UMaterialExpressionScalarParameter>(
		UMaterialEditingLibrary::CreateMaterialExpression(RootMaterial, UMaterialExpressionScalarParameter::StaticClass()));
	if (!TestNotNull(TEXT("ExtraScalar expression created"), ExtraExpr)) return false;
	ExtraExpr->ParameterName = TEXT("ExtraScalar");
	ExtraExpr->DefaultValue = 10.0f;

	UMaterialExpressionScalarParameter* AnotherExpr = Cast<UMaterialExpressionScalarParameter>(
		UMaterialEditingLibrary::CreateMaterialExpression(RootMaterial, UMaterialExpressionScalarParameter::StaticClass()));
	if (!TestNotNull(TEXT("AnotherScalar expression created"), AnotherExpr)) return false;
	AnotherExpr->ParameterName = TEXT("AnotherScalar");
	AnotherExpr->DefaultValue = 20.0f;

	RootMaterial->PostEditChange();
	FAssetRegistryModule::AssetCreated(RootMaterial);

	// 2. Parent MIC: overrides Roughness=0.7, BaseColor=(0,0,1,1), DefaultMap=EngineTexture
	UPackage* ParentPackage = CreatePackage(*ParentPackageName);
	if (!TestNotNull(TEXT("Parent package created"), ParentPackage)) return false;
	UMaterialInstanceConstant* ParentInstance = NewObject<UMaterialInstanceConstant>(
		ParentPackage, *ParentInstanceName, RF_Public | RF_Standalone | RF_Transactional);
	if (!TestNotNull(TEXT("Parent instance created"), ParentInstance)) return false;
	CleanupScope.Track(ParentInstance);

	ParentInstance->SetParentEditorOnly(RootMaterial);
	ParentInstance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Roughness")), 0.7f);
	ParentInstance->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(TEXT("BaseColor")), FLinearColor(0.0f, 0.0f, 1.0f, 1.0f));
	ParentInstance->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(TEXT("DefaultMap")), EngineTexture);
	ParentInstance->PostEditChange();
	FAssetRegistryModule::AssetCreated(ParentInstance);

	// 3. Child MIC: overrides Roughness=0.9, BaseColor=(0,1,0,1), DefaultMap=OverrideTexture, ExtraScalar=3.0
	UPackage* ChildPackage = CreatePackage(*ChildPackageName);
	if (!TestNotNull(TEXT("Child package created"), ChildPackage)) return false;
	UMaterialInstanceConstant* ChildInstance = NewObject<UMaterialInstanceConstant>(
		ChildPackage, *ChildInstanceName, RF_Public | RF_Standalone | RF_Transactional);
	if (!TestNotNull(TEXT("Child instance created"), ChildInstance)) return false;
	CleanupScope.Track(ChildInstance);

	ChildInstance->SetParentEditorOnly(ParentInstance);
	ChildInstance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Roughness")), 0.9f);
	ChildInstance->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(TEXT("BaseColor")), FLinearColor(0.0f, 1.0f, 0.0f, 1.0f));
	ChildInstance->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(TEXT("DefaultMap")), OverrideTexture);
	ChildInstance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("ExtraScalar")), 3.0f);
	ChildInstance->PostEditChange();
	FAssetRegistryModule::AssetCreated(ChildInstance);

	const FTextureParameterValue* DefaultMapBefore = ChildInstance->TextureParameterValues.FindByPredicate(
		[](const FTextureParameterValue& P) { return P.ParameterInfo.Name == TEXT("DefaultMap"); });
	if (!TestNotNull(TEXT("DefaultMap override exists before reset"), DefaultMapBefore)) return false;
	TestEqual(TEXT("DefaultMap override has distinct texture before reset"), DefaultMapBefore->ParameterValue.Get(), OverrideTexture);

	const FScalarParameterValue* ExtraScalarBefore = ChildInstance->ScalarParameterValues.FindByPredicate(
		[](const FScalarParameterValue& P) { return P.ParameterInfo.Name == TEXT("ExtraScalar"); });
	if (!TestNotNull(TEXT("ExtraScalar override exists before reset"), ExtraScalarBefore)) return false;
	const float ExtraScalarValBefore = ExtraScalarBefore->ParameterValue;
	const FGuid ExtraScalarGuidBefore = ExtraScalarBefore->ExpressionGUID;

	// 4. Execute Scoped Reset:
	//    - reset Roughness, BaseColor, DefaultMap
	//    - set AnotherScalar = 20.0f (legacy equal-effective write establishing local override)
	//    - save_asset = false
	{
		TSharedRef<FJsonObject> ResetRoughness = MakeShared<FJsonObject>();
		ResetRoughness->SetStringField(TEXT("name"), TEXT("Roughness"));
		ResetRoughness->SetStringField(TEXT("type"), TEXT("scalar"));

		TSharedRef<FJsonObject> ResetBaseColor = MakeShared<FJsonObject>();
		ResetBaseColor->SetStringField(TEXT("name"), TEXT("BaseColor"));
		ResetBaseColor->SetStringField(TEXT("type"), TEXT("vector"));

		TSharedRef<FJsonObject> ResetDefaultMap = MakeShared<FJsonObject>();
		ResetDefaultMap->SetStringField(TEXT("name"), TEXT("DefaultMap"));
		ResetDefaultMap->SetStringField(TEXT("type"), TEXT("texture"));

		TSharedRef<FJsonObject> WriteAnother = MakeShared<FJsonObject>();
		WriteAnother->SetStringField(TEXT("name"), TEXT("AnotherScalar"));
		WriteAnother->SetNumberField(TEXT("value"), 20.0);

		TSharedRef<FJsonObject> SetInput = MakeShared<FJsonObject>();
		SetInput->SetStringField(TEXT("asset_path"), ChildPath);
		SetInput->SetArrayField(TEXT("reset_parameters"), {
			MakeShared<FJsonValueObject>(ResetRoughness),
			MakeShared<FJsonValueObject>(ResetBaseColor),
			MakeShared<FJsonValueObject>(ResetDefaultMap)
		});
		SetInput->SetArrayField(TEXT("scalar_parameters"), {
			MakeShared<FJsonValueObject>(WriteAnother)
		});
		SetInput->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> SetResult;
		const bool bSetOk = Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("set_material_instance_parameters"), SetInput, SetResult);
		if (!TestTrue(TEXT("set_material_instance_parameters executes with resets"), bSetOk) ||
			!TestTrue(TEXT("Result valid"), SetResult.IsValid()) ||
			!TestTrue(TEXT("Result success"), SetResult->GetBoolField(TEXT("success"))))
		{
			return false;
		}

		TestEqual(TEXT("Reset changed count is 3"), SetResult->GetNumberField(TEXT("reset_changed_count")), 3.0);
		TestEqual(TEXT("Scalar changed count is 1"), SetResult->GetNumberField(TEXT("scalar_changed_count")), 1.0);
		const TArray<TSharedPtr<FJsonValue>>* ResetNames = nullptr;
		TestTrue(TEXT("reset_changed_names present"), SetResult->TryGetArrayField(TEXT("reset_changed_names"), ResetNames) && ResetNames && ResetNames->Num() == 3);
	}

	// 5. Inspect Child MIC and assert:
	//    - Roughness restored to Parent's 0.7f, local override is false
	//    - BaseColor restored to Parent's (0,0,1,1), local override is false
	//    - DefaultMap restored to Parent's EngineTexture, local override is false
	//    - ExtraScalar preserved at 3.0f, local override is true, exact ExpressionGUID and value unchanged
	//    - AnotherScalar set to 20.0f, local override is true
	{
		TSharedRef<FJsonObject> InspectInput = MakeShared<FJsonObject>();
		InspectInput->SetStringField(TEXT("asset_path"), ChildPath);
		TSharedPtr<FJsonObject> InspectResult;
		const bool bInspectOk = Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("inspect_material_instance"), InspectInput, InspectResult);
		if (!TestTrue(TEXT("Inspect executes"), bInspectOk) || !TestTrue(TEXT("Inspect valid"), InspectResult.IsValid())) return false;

		const TArray<TSharedPtr<FJsonValue>>* ParamsArray = nullptr;
		if (!TestTrue(TEXT("Parameters array present"), InspectResult->TryGetArrayField(TEXT("parameters"), ParamsArray) && ParamsArray)) return false;

		// Roughness restored
		const TSharedPtr<FJsonObject>* RoughnessObj = FindParameterEntry(*ParamsArray, TEXT("Roughness"), TEXT("scalar"));
		if (TestNotNull(TEXT("Roughness found"), RoughnessObj) && RoughnessObj->IsValid())
		{
			const double RoughnessEffective = (*RoughnessObj)->GetNumberField(TEXT("effective_value"));
			TestTrue(TEXT("Roughness inherits parent value ~0.7"), FMath::IsNearlyEqual(static_cast<float>(RoughnessEffective), 0.7f, 1e-4f));
			TestFalse(TEXT("Roughness local override is false"), (*RoughnessObj)->GetBoolField(TEXT("is_overridden_in_instance")));
		}

		// BaseColor restored
		const TSharedPtr<FJsonObject>* BaseColorObj = FindParameterEntry(*ParamsArray, TEXT("BaseColor"), TEXT("vector"));
		if (TestNotNull(TEXT("BaseColor found"), BaseColorObj) && BaseColorObj->IsValid())
		{
			const TSharedPtr<FJsonObject>* ColorVal = nullptr;
			if (TestTrue(TEXT("BaseColor effective_value is object"), (*BaseColorObj)->TryGetObjectField(TEXT("effective_value"), ColorVal) && ColorVal && ColorVal->IsValid()))
			{
				TestEqual(TEXT("BaseColor R inherits parent 0.0"), (*ColorVal)->GetNumberField(TEXT("r")), 0.0);
				TestEqual(TEXT("BaseColor B inherits parent 1.0"), (*ColorVal)->GetNumberField(TEXT("b")), 1.0);
			}
			TestFalse(TEXT("BaseColor local override is false"), (*BaseColorObj)->GetBoolField(TEXT("is_overridden_in_instance")));
		}

		// DefaultMap restored
		const TSharedPtr<FJsonObject>* DefaultMapObj = FindParameterEntry(*ParamsArray, TEXT("DefaultMap"), TEXT("texture"));
		if (TestNotNull(TEXT("DefaultMap found"), DefaultMapObj) && DefaultMapObj->IsValid())
		{
			TestEqual(TEXT("DefaultMap inherits parent texture path"), (*DefaultMapObj)->GetStringField(TEXT("effective_value")), EngineTexture->GetPathName());
			TestFalse(TEXT("DefaultMap local override is false"), (*DefaultMapObj)->GetBoolField(TEXT("is_overridden_in_instance")));
		}

		// ExtraScalar preserved
		const TSharedPtr<FJsonObject>* ExtraObj = FindParameterEntry(*ParamsArray, TEXT("ExtraScalar"), TEXT("scalar"));
		if (TestNotNull(TEXT("ExtraScalar found"), ExtraObj) && ExtraObj->IsValid())
		{
			TestEqual(TEXT("ExtraScalar preserved at 3.0"), (*ExtraObj)->GetNumberField(TEXT("effective_value")), 3.0);
			TestTrue(TEXT("ExtraScalar local override is true"), (*ExtraObj)->GetBoolField(TEXT("is_overridden_in_instance")));
		}
		const FScalarParameterValue* ExtraScalarAfter = ChildInstance->ScalarParameterValues.FindByPredicate(
			[](const FScalarParameterValue& P) { return P.ParameterInfo.Name == TEXT("ExtraScalar"); });
		TestNotNull(TEXT("ExtraScalar override preserved in array"), ExtraScalarAfter);
		if (ExtraScalarAfter)
		{
			TestEqual(TEXT("ExtraScalar value unchanged"), ExtraScalarAfter->ParameterValue, ExtraScalarValBefore);
			TestEqual(TEXT("ExtraScalar ExpressionGUID unchanged"), ExtraScalarAfter->ExpressionGUID, ExtraScalarGuidBefore);
		}

		// AnotherScalar established
		const TSharedPtr<FJsonObject>* AnotherObj = FindParameterEntry(*ParamsArray, TEXT("AnotherScalar"), TEXT("scalar"));
		if (TestNotNull(TEXT("AnotherScalar found"), AnotherObj) && AnotherObj->IsValid())
		{
			TestEqual(TEXT("AnotherScalar value is 20.0"), (*AnotherObj)->GetNumberField(TEXT("effective_value")), 20.0);
			TestTrue(TEXT("AnotherScalar established local override"), (*AnotherObj)->GetBoolField(TEXT("is_overridden_in_instance")));
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialInstanceScopedResetNoOpAndRefusalsTest,
	"VFXForge.MaterialInstance.ScopedResetNoOpAndRefusals",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialInstanceScopedResetNoOpAndRefusalsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FResetFixtureScope CleanupScope;

	FVFXForgeToolRegistry Registry;
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>&) { return true; }));
	FVFXForgeMaterialInstanceToolset Toolset;
	Toolset.RegisterTools(Registry);

	const FString Suffix = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString RootMatName = TEXT("M_NoOp_Root_") + Suffix;
	const FString RootPackageName = TEXT("/Game/_VFXForge_QA_Scratch/") + RootMatName;
	const FString RootPath = FString::Printf(TEXT("%s.%s"), *RootPackageName, *RootMatName);

	const FString ChildInstanceName = TEXT("MI_NoOp_Child_") + Suffix;
	const FString ChildPackageName = TEXT("/Game/_VFXForge_QA_Scratch/") + ChildInstanceName;
	const FString ChildPath = FString::Printf(TEXT("%s.%s"), *ChildPackageName, *ChildInstanceName);

	UPackage* RootPackage = CreatePackage(*RootPackageName);
	if (!TestNotNull(TEXT("Root package created"), RootPackage)) return false;
	UMaterial* RootMaterial = NewObject<UMaterial>(RootPackage, *RootMatName, RF_Public | RF_Standalone | RF_Transactional);
	if (!TestNotNull(TEXT("Root material created"), RootMaterial)) return false;
	CleanupScope.Track(RootMaterial);

	UMaterialExpressionScalarParameter* RoughnessExpr = Cast<UMaterialExpressionScalarParameter>(
		UMaterialEditingLibrary::CreateMaterialExpression(RootMaterial, UMaterialExpressionScalarParameter::StaticClass()));
	if (!TestNotNull(TEXT("Roughness created"), RoughnessExpr)) return false;
	RoughnessExpr->ParameterName = TEXT("Roughness");
	RoughnessExpr->DefaultValue = 0.5f;

	RootMaterial->PostEditChange();
	FAssetRegistryModule::AssetCreated(RootMaterial);

	UPackage* ChildPackage = CreatePackage(*ChildPackageName);
	if (!TestNotNull(TEXT("Child package created"), ChildPackage)) return false;
	UMaterialInstanceConstant* ChildInstance = NewObject<UMaterialInstanceConstant>(
		ChildPackage, *ChildInstanceName, RF_Public | RF_Standalone | RF_Transactional);
	if (!TestNotNull(TEXT("Child instance created"), ChildInstance)) return false;
	CleanupScope.Track(ChildInstance);

	ChildInstance->SetParentEditorOnly(RootMaterial);
	ChildInstance->PostEditChange();
	ChildPackage->SetDirtyFlag(false); // Ensure clean initial package
	FAssetRegistryModule::AssetCreated(ChildInstance);

	// ---- NO-OP TEST 1: Clean package remains clean, ParameterStateId invariant ----
#if WITH_EDITORONLY_DATA
	const FGuid StateBeforeCleanNoOp = ChildInstance->ParameterStateId;
#endif
	{
		TSharedRef<FJsonObject> ResetItem = MakeShared<FJsonObject>();
		ResetItem->SetStringField(TEXT("name"), TEXT("Roughness"));
		ResetItem->SetStringField(TEXT("type"), TEXT("scalar"));

		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("asset_path"), ChildPath);
		Input->SetArrayField(TEXT("reset_parameters"), { MakeShared<FJsonValueObject>(ResetItem) });
		Input->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> Result;
		const bool bOk = Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("set_material_instance_parameters"), Input, Result);
		if (!TestTrue(TEXT("Clean no-op executes"), bOk) ||
			!TestTrue(TEXT("Clean no-op Result valid"), Result.IsValid()) ||
			!TestTrue(TEXT("Clean no-op Result success"), Result->GetBoolField(TEXT("success"))))
		{
			return false;
		}

		TestEqual(TEXT("Clean no-op reset_changed_count is 0"), Result->GetNumberField(TEXT("reset_changed_count")), 0.0);
		TestFalse(TEXT("Clean no-op saved is false"), Result->GetBoolField(TEXT("saved")));
		TestFalse(TEXT("Clean no-op package_dirty is false"), Result->GetBoolField(TEXT("package_dirty")));
		TestFalse(TEXT("Package clean state preserved on clean no-op"), ChildPackage->IsDirty());
#if WITH_EDITORONLY_DATA
		TestEqual(TEXT("ParameterStateId invariant on clean no-op"), ChildInstance->ParameterStateId, StateBeforeCleanNoOp);
#endif
	}

	// ---- NO-OP TEST 2: Dirty package remains dirty, ParameterStateId invariant ----
	ChildPackage->SetDirtyFlag(true);
#if WITH_EDITORONLY_DATA
	const FGuid StateBeforeDirtyNoOp = ChildInstance->ParameterStateId;
#endif
	{
		TSharedRef<FJsonObject> ResetItem = MakeShared<FJsonObject>();
		ResetItem->SetStringField(TEXT("name"), TEXT("Roughness"));
		ResetItem->SetStringField(TEXT("type"), TEXT("scalar"));

		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("asset_path"), ChildPath);
		Input->SetArrayField(TEXT("reset_parameters"), { MakeShared<FJsonValueObject>(ResetItem) });
		Input->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> Result;
		const bool bOk = Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("set_material_instance_parameters"), Input, Result);
		if (!TestTrue(TEXT("Dirty no-op executes"), bOk) ||
			!TestTrue(TEXT("Dirty no-op Result valid"), Result.IsValid()) ||
			!TestTrue(TEXT("Dirty no-op Result success"), Result->GetBoolField(TEXT("success"))))
		{
			return false;
		}

		TestEqual(TEXT("Dirty no-op reset_changed_count is 0"), Result->GetNumberField(TEXT("reset_changed_count")), 0.0);
		TestFalse(TEXT("Dirty no-op saved is false"), Result->GetBoolField(TEXT("saved")));
		TestTrue(TEXT("Dirty no-op package_dirty is true"), Result->GetBoolField(TEXT("package_dirty")));
		TestTrue(TEXT("Package dirty state preserved on dirty no-op"), ChildPackage->IsDirty());
#if WITH_EDITORONLY_DATA
		TestEqual(TEXT("ParameterStateId invariant on dirty no-op"), ChildInstance->ParameterStateId, StateBeforeDirtyNoOp);
#endif
	}

	// ---- REFUSAL 1: Duplicate reset entries -> DUPLICATE_PARAMETER ----
	{
		TSharedRef<FJsonObject> ResetItem1 = MakeShared<FJsonObject>();
		ResetItem1->SetStringField(TEXT("name"), TEXT("Roughness"));
		ResetItem1->SetStringField(TEXT("type"), TEXT("scalar"));
		TSharedRef<FJsonObject> ResetItem2 = MakeShared<FJsonObject>();
		ResetItem2->SetStringField(TEXT("name"), TEXT("roughness")); // case-insensitive duplicate
		ResetItem2->SetStringField(TEXT("type"), TEXT("scalar"));

		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("asset_path"), ChildPath);
		Input->SetArrayField(TEXT("reset_parameters"), { MakeShared<FJsonValueObject>(ResetItem1), MakeShared<FJsonValueObject>(ResetItem2) });
		Input->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> Result;
		TestFalse(TEXT("Duplicate reset refused"), Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("set_material_instance_parameters"), Input, Result));
		if (!TestTrue(TEXT("Duplicate Result valid"), Result.IsValid())) return false;
		FString Code;
		Result->TryGetStringField(TEXT("error_code"), Code);
		TestEqual(TEXT("Duplicate returns DUPLICATE_PARAMETER"), Code, FString(TEXT("DUPLICATE_PARAMETER")));
	}

	// ---- REFUSAL 2: Unknown parameter name -> PARAMETER_NOT_FOUND ----
	{
		TSharedRef<FJsonObject> ResetItem = MakeShared<FJsonObject>();
		ResetItem->SetStringField(TEXT("name"), TEXT("UnknownParam"));
		ResetItem->SetStringField(TEXT("type"), TEXT("scalar"));

		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("asset_path"), ChildPath);
		Input->SetArrayField(TEXT("reset_parameters"), { MakeShared<FJsonValueObject>(ResetItem) });
		Input->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> Result;
		TestFalse(TEXT("Unknown parameter refused"), Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("set_material_instance_parameters"), Input, Result));
		if (!TestTrue(TEXT("Unknown Result valid"), Result.IsValid())) return false;
		FString Code;
		Result->TryGetStringField(TEXT("error_code"), Code);
		TestEqual(TEXT("Unknown returns PARAMETER_NOT_FOUND"), Code, FString(TEXT("PARAMETER_NOT_FOUND")));
	}

	// ---- REFUSAL 3: Invalid type -> INVALID_ARGUMENT ----
	{
		TSharedRef<FJsonObject> ResetItem = MakeShared<FJsonObject>();
		ResetItem->SetStringField(TEXT("name"), TEXT("Roughness"));
		ResetItem->SetStringField(TEXT("type"), TEXT("static_switch")); // static_switch not supported in reset v1

		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("asset_path"), ChildPath);
		Input->SetArrayField(TEXT("reset_parameters"), { MakeShared<FJsonValueObject>(ResetItem) });
		Input->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> Result;
		TestFalse(TEXT("Invalid type refused"), Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("set_material_instance_parameters"), Input, Result));
		if (!TestTrue(TEXT("Invalid type Result valid"), Result.IsValid())) return false;
		FString Code;
		Result->TryGetStringField(TEXT("error_code"), Code);
		TestEqual(TEXT("Invalid type returns INVALID_ARGUMENT"), Code, FString(TEXT("INVALID_ARGUMENT")));
	}

	// ---- REFUSAL 4: Late-invalid reset (valid first item, malformed second item with unknown field) ----
	ChildInstance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Roughness")), 0.9f);
	ChildInstance->PostEditChange();
	ChildPackage->SetDirtyFlag(false);
	const TArray<FScalarParameterValue> ScalarsBeforeLate = ChildInstance->ScalarParameterValues;
	const TArray<FVectorParameterValue> VectorsBeforeLate = ChildInstance->VectorParameterValues;
	const TArray<FTextureParameterValue> TexturesBeforeLate = ChildInstance->TextureParameterValues;
	const bool bDirtyBeforeLate = ChildPackage->IsDirty();
#if WITH_EDITORONLY_DATA
	const FGuid StateIdBeforeLate = ChildInstance->ParameterStateId;
#endif
	{
		TSharedRef<FJsonObject> ValidReset = MakeShared<FJsonObject>();
		ValidReset->SetStringField(TEXT("name"), TEXT("Roughness"));
		ValidReset->SetStringField(TEXT("type"), TEXT("scalar"));

		TSharedRef<FJsonObject> MalformedReset = MakeShared<FJsonObject>();
		MalformedReset->SetStringField(TEXT("name"), TEXT("Roughness"));
		MalformedReset->SetStringField(TEXT("type"), TEXT("scalar"));
		MalformedReset->SetStringField(TEXT("unknown_field"), TEXT("unrecognized"));

		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("asset_path"), ChildPath);
		Input->SetArrayField(TEXT("reset_parameters"), {
			MakeShared<FJsonValueObject>(ValidReset),
			MakeShared<FJsonValueObject>(MalformedReset)
		});
		Input->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> Result;
		TestFalse(TEXT("Late-invalid reset refused"), Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("set_material_instance_parameters"), Input, Result));
		if (!TestTrue(TEXT("Late-invalid Result valid"), Result.IsValid())) return false;
		FString Code;
		Result->TryGetStringField(TEXT("error_code"), Code);
		TestEqual(TEXT("Late-invalid returns INVALID_ARGUMENT"), Code, FString(TEXT("INVALID_ARGUMENT")));

		// Prove zero mutation occurred across all parameter arrays, dirty flag, and ParameterStateId
		TestEqual(TEXT("Scalar overrides count unchanged"), ChildInstance->ScalarParameterValues.Num(), ScalarsBeforeLate.Num());
		for (int32 Idx = 0; Idx < ScalarsBeforeLate.Num(); ++Idx)
		{
			if (ChildInstance->ScalarParameterValues.IsValidIndex(Idx))
			{
				TestEqual(TEXT("Scalar info unchanged"), ChildInstance->ScalarParameterValues[Idx].ParameterInfo.Name, ScalarsBeforeLate[Idx].ParameterInfo.Name);
				TestEqual(TEXT("Scalar value unchanged"), ChildInstance->ScalarParameterValues[Idx].ParameterValue, ScalarsBeforeLate[Idx].ParameterValue);
				TestEqual(TEXT("Scalar GUID unchanged"), ChildInstance->ScalarParameterValues[Idx].ExpressionGUID, ScalarsBeforeLate[Idx].ExpressionGUID);
			}
		}
		TestEqual(TEXT("Vector overrides count unchanged"), ChildInstance->VectorParameterValues.Num(), VectorsBeforeLate.Num());
		TestEqual(TEXT("Texture overrides count unchanged"), ChildInstance->TextureParameterValues.Num(), TexturesBeforeLate.Num());
		TestEqual(TEXT("Package dirty unchanged"), ChildPackage->IsDirty(), bDirtyBeforeLate);
#if WITH_EDITORONLY_DATA
		TestEqual(TEXT("ParameterStateId unchanged"), ChildInstance->ParameterStateId, StateIdBeforeLate);
#endif
	}

	// ---- REFUSAL 5: Conflicting set and reset on same identity -> CONFLICTING_PARAMETER_OPERATION ----
	{
		TSharedRef<FJsonObject> ResetItem = MakeShared<FJsonObject>();
		ResetItem->SetStringField(TEXT("name"), TEXT("Roughness"));
		ResetItem->SetStringField(TEXT("type"), TEXT("scalar"));

		TSharedRef<FJsonObject> WriteItem = MakeShared<FJsonObject>();
		WriteItem->SetStringField(TEXT("name"), TEXT("Roughness"));
		WriteItem->SetNumberField(TEXT("value"), 0.1);

		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("asset_path"), ChildPath);
		Input->SetArrayField(TEXT("reset_parameters"), { MakeShared<FJsonValueObject>(ResetItem) });
		Input->SetArrayField(TEXT("scalar_parameters"), { MakeShared<FJsonValueObject>(WriteItem) });
		Input->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> Result;
		TestFalse(TEXT("Conflicting set/reset refused"), Registry.ExecuteTool(TEXT("MaterialInstance"), TEXT("set_material_instance_parameters"), Input, Result));
		if (!TestTrue(TEXT("Conflict Result valid"), Result.IsValid())) return false;
		FString Code;
		Result->TryGetStringField(TEXT("error_code"), Code);
		TestEqual(TEXT("Conflict returns CONFLICTING_PARAMETER_OPERATION"), Code, FString(TEXT("CONFLICTING_PARAMETER_OPERATION")));

		// Assert zero mutation occurred: Roughness override still present at 0.9f
		const FScalarParameterValue* OverriddenVal = ChildInstance->ScalarParameterValues.FindByPredicate(
			[](const FScalarParameterValue& P) { return P.ParameterInfo.Name == TEXT("Roughness"); });
		TestNotNull(TEXT("Roughness override still exists"), OverriddenVal);
		if (OverriddenVal)
		{
			TestEqual(TEXT("Roughness value still 0.9"), OverriddenVal->ParameterValue, 0.9f);
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
