#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "VFXForgeTestProjectGuard.h"
#include "Misc/ScopeExit.h"
#include "NiagaraActor.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraTypes.h"
#include "NiagaraUserRedirectionParameterStore.h"
#include "PreviewScene.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectIterator.h"
#include "VFXForgeNiagaraOperations.h"
#include "VFXForgeNiagaraToolset.h"
#include "VFXForgeToolRegistry.h"

namespace
{
FString MakeScratchFolder()
{
	return FString::Printf(
		TEXT("/Game/VFXForge/Tests/CompOverrideScratch_%s"),
		*FGuid::NewGuid().ToString(EGuidFormats::Digits));
}

void CleanUpScratchFolder(const FString& ScratchFolder)
{
	TArray<UObject*> ToDelete;
	for (TObjectIterator<UPackage> It; It; ++It)
	{
		UPackage* Package = *It;
		if (!Package || !Package->GetName().StartsWith(ScratchFolder + TEXT("/")))
		{
			continue;
		}
		TArray<UObject*> Contents;
		GetObjectsWithOuter(Package, Contents, EGetObjectsFlags::None);
		for (UObject* Object : Contents)
		{
			if (Object && Object->IsAsset())
			{
				ToDelete.Add(Object);
			}
		}
	}
	if (!ToDelete.IsEmpty())
	{
		for (UObject* Object : ToDelete)
		{
			Object->GetOutermost()->SetDirtyFlag(false);
			Object->ClearFlags(RF_Public | RF_Standalone);
			Object->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
			Object->MarkAsGarbage();
		}
	}
}

struct FScratchFolderScope
{
	FString Folder;
	explicit FScratchFolderScope(const FString& InFolder) : Folder(InFolder) {}
	~FScratchFolderScope() { CleanUpScratchFolder(Folder); }
};

UNiagaraSystem* CreateScratchSystem(const FString& ScratchFolder, const FString& SystemName)
{
	const FString PackageName = ScratchFolder / SystemName;
	UPackage* Package = CreatePackage(*PackageName);
	if (!Package)
	{
		return nullptr;
	}

	UNiagaraSystem* System = NewObject<UNiagaraSystem>(
		Package, *SystemName, RF_Public | RF_Standalone | RF_Transactional);
	if (!System)
	{
		return nullptr;
	}
	UNiagaraSystemFactoryNew::InitializeSystem(System, true);

	FNiagaraUserRedirectionParameterStore& Store = System->GetExposedParameters();

	// Add float parameter TestFloat (default 3.0f)
	FNiagaraVariable FloatVar(FNiagaraTypeDefinition::GetFloatDef(), FName(TEXT("TestFloat")));
	FNiagaraUserRedirectionParameterStore::MakeUserVariable(FloatVar);
	FloatVar.SetValue(3.0f);
	Store.FNiagaraParameterStore::AddParameter(FloatVar);

	// Add color parameter TestColor
	FNiagaraVariable ColorVar(FNiagaraTypeDefinition::GetColorDef(), FName(TEXT("TestColor")));
	FNiagaraUserRedirectionParameterStore::MakeUserVariable(ColorVar);
	ColorVar.SetValue(FLinearColor(1.0f, 0.0f, 0.0f, 1.0f));
	Store.FNiagaraParameterStore::AddParameter(ColorVar);

	Store.RecreateRedirections();

	System->RequestCompile(false, nullptr, nullptr);
	System->WaitForCompilationComplete(false, false);
	return System;
}

FString GetResultErrorCode(const TSharedPtr<FJsonObject>& Result)
{
	FString Code;
	if (Result.IsValid())
	{
		Result->TryGetStringField(TEXT("error_code"), Code);
	}
	return Code;
}

// Kept for the dedicated runner process: save validation runs on later ticks.
struct FPersistenceMountPoint
{
	FString RootPath;
	FString ContentPath;
	bool bMounted = false;

	FPersistenceMountPoint(const FString& InRoot, const FString& InContent)
		: RootPath(InRoot), ContentPath(InContent)
	{
		bMounted = FPackageName::RegisterMountPoint(RootPath, ContentPath).IsValid();
	}

};

bool ValidatePersistenceId(FAutomationTestBase& Test, FString& OutId)
{
	if (!FParse::Param(FCommandLine::Get(), TEXT("ForgePersistenceTests")))
	{
		Test.AddError(TEXT("ForgePersistenceTests command-line flag is required."));
		return false;
	}

	if (!FParse::Value(FCommandLine::Get(), TEXT("ForgePersistenceId="), OutId) || OutId.Len() != 32)
	{
		Test.AddError(TEXT("ForgePersistenceId must be a 32-hex character string."));
		return false;
	}

	bool bNonZero = false;
	for (TCHAR Ch : OutId)
	{
		if (!FChar::IsHexDigit(Ch))
		{
			Test.AddError(FString::Printf(TEXT("ForgePersistenceId contains non-hex char: %c"), Ch));
			return false;
		}
		if (Ch != '0')
		{
			bNonZero = true;
		}
	}
	if (!bNonZero)
	{
		Test.AddError(TEXT("ForgePersistenceId must be non-zero."));
		return false;
	}
	return true;
}

bool ValidatePersistenceRunnerWorld(FAutomationTestBase& Test, UWorld*& OutWorld)
{
	if (!VFXForgeTestProjectGuard::RequireApprovedSandbox(Test)) return false;
	if (!GEditor)
	{
		Test.AddError(TEXT("GEditor is not available."));
		return false;
	}
	OutWorld = GEditor->GetEditorWorldContext().World();
	if (!OutWorld)
	{
		Test.AddError(TEXT("No active editor world available."));
		return false;
	}
	const FString WorldPkgName = OutWorld->GetPackage()->GetName();
	if (WorldPkgName != TEXT("/Engine/Maps/Entry") || OutWorld->GetPackage()->IsDirty())
	{
		Test.AddError(FString::Printf(TEXT("Current runner world must be /Engine/Maps/Entry, got: %s"), *WorldPkgName));
		return false;
	}
	return true;
}
} // namespace

// ---------------------------------------------------------------------------
// Component Override Validation Tests
// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraComponentOverrideValidationTest,
	"VFXForge.Niagara.ComponentOverrideValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraComponentOverrideValidationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// (a) Null component rejected
	{
		TSharedPtr<FJsonObject> Result;
		TestFalse(TEXT("Null component rejected"),
			FVFXForgeNiagaraOperations::ClearComponentFloatOverride(nullptr, FName(TEXT("User.TestFloat")), Result));
		TestEqual(TEXT("Null component error code is INVALID_ARGUMENT"),
			GetResultErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));
	}

	// (b) Template/CDO component rejected
	{
		TSharedPtr<FJsonObject> Result;
		UNiagaraComponent* TemplateComp = GetMutableDefault<UNiagaraComponent>();
		TestFalse(TEXT("Template component rejected"),
			FVFXForgeNiagaraOperations::ClearComponentFloatOverride(TemplateComp, FName(TEXT("User.TestFloat")), Result));
		TestEqual(TEXT("Template component error code is INVALID_ARGUMENT"),
			GetResultErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));
	}

	// (c) Component without asset rejected
	{
		TSharedPtr<FJsonObject> Result;
		UNiagaraComponent* CompNoAsset = NewObject<UNiagaraComponent>(GetTransientPackage());
		TestFalse(TEXT("Component without asset rejected"),
			FVFXForgeNiagaraOperations::ClearComponentFloatOverride(CompNoAsset, FName(TEXT("User.TestFloat")), Result));
		TestEqual(TEXT("Component without asset error code is ASSET_NOT_FOUND"),
			GetResultErrorCode(Result), FString(TEXT("ASSET_NOT_FOUND")));
	}

	// Build scratch system for testing valid component and parameter lookups
	const FString ScratchFolder = MakeScratchFolder();
	const FScratchFolderScope FolderScope(ScratchFolder);
	const FString SystemName = TEXT("NS_CompOverrideValidation");
	UNiagaraSystem* System = CreateScratchSystem(ScratchFolder, SystemName);
	if (!TestNotNull(TEXT("Scratch system created"), System))
	{
		return false;
	}

	FPreviewScene PreviewScene;
	UWorld* World = PreviewScene.GetWorld();
	UNiagaraComponent* Comp = NewObject<UNiagaraComponent>(World);
	Comp->SetAsset(System);
	Comp->bAutoActivate = false;
	PreviewScene.AddComponent(Comp, FTransform::Identity);
	UPackage* ComponentPackage = Comp->GetOutermost();

	ON_SCOPE_EXIT
	{
		if (Comp->IsActive())
		{
			Comp->Deactivate();
		}
		PreviewScene.RemoveComponent(Comp);
	};

	// (d) Empty parameter name rejected
	{
		TSharedPtr<FJsonObject> Result;
		TestFalse(TEXT("Empty parameter name rejected"),
			FVFXForgeNiagaraOperations::ClearComponentFloatOverride(Comp, FName(), Result));
		TestEqual(TEXT("Empty parameter name error code is INVALID_ARGUMENT"),
			GetResultErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));
	}

	// (e) Missing parameter on system rejected
	{
		TSharedPtr<FJsonObject> Result;
		TestFalse(TEXT("Missing parameter rejected"),
			FVFXForgeNiagaraOperations::ClearComponentFloatOverride(Comp, FName(TEXT("NoSuchParam")), Result));
		TestEqual(TEXT("Missing parameter error code is PARAMETER_NOT_FOUND"),
			GetResultErrorCode(Result), FString(TEXT("PARAMETER_NOT_FOUND")));
	}

	// (f) Parameter type mismatch (Color parameter requested for float override clear) rejected
	{
		TSharedPtr<FJsonObject> Result;
		TestFalse(TEXT("Color parameter rejected for float clear"),
			FVFXForgeNiagaraOperations::ClearComponentFloatOverride(Comp, FName(TEXT("TestColor")), Result));
		TestEqual(TEXT("Color parameter error code is PARAMETER_TYPE_MISMATCH"),
			GetResultErrorCode(Result), FString(TEXT("PARAMETER_TYPE_MISMATCH")));
	}

	const FNiagaraVariable UserVar(FNiagaraTypeDefinition::GetFloatDef(), FName(TEXT("User.TestFloat")));

	// (g) Idempotent no-op when component has no override
	{
		const bool bDirtyBefore = ComponentPackage->IsDirty();
		const auto ControllerBefore = Comp->GetSystemInstanceController();
		TestFalse(TEXT("Comp initially has no override"), Comp->HasParameterOverride(UserVar));

		TSharedPtr<FJsonObject> Result;
		if (!TestTrue(TEXT("Idempotent clear succeeds when no override exists"),
			FVFXForgeNiagaraOperations::ClearComponentFloatOverride(Comp, FName(TEXT("TestFloat")), Result))
			|| !TestTrue(TEXT("Idempotent result is valid"), Result.IsValid())) return false;
		TestTrue(TEXT("Idempotent result success is true"), Result.IsValid() && Result->GetBoolField(TEXT("success")));
		TestFalse(TEXT("Idempotent had_override is false"), Result->GetBoolField(TEXT("had_override")));
		TestFalse(TEXT("Idempotent cleared is false"), Result->GetBoolField(TEXT("cleared")));
		TestFalse(TEXT("Idempotent reactivated is false"), Result->GetBoolField(TEXT("reactivated")));
		TestEqual(TEXT("Idempotent effective_value matches asset default 3.0"),
			static_cast<float>(Result->GetNumberField(TEXT("effective_value"))), 3.0f);
		TestFalse(TEXT("Comp still has no override after no-op"), Comp->HasParameterOverride(UserVar));
		TestEqual(TEXT("No-op preserves component package dirty flag"), ComponentPackage->IsDirty(), bDirtyBefore);
		TestTrue(TEXT("No-op preserves controller"), Comp->GetSystemInstanceController() == ControllerBefore);
	}

	// (h) Shortname override clear: set override then clear with shortname (unprefixed)
	{
		Comp->SetVariableFloat(FName(TEXT("User.TestFloat")), 42.0f);
		TestTrue(TEXT("Comp now has parameter override"), Comp->HasParameterOverride(UserVar));

		bool bValValid = false;
		float ReadVal = Comp->GetVariableFloat(FName(TEXT("User.TestFloat")), bValValid);
		TestTrue(TEXT("Overridden ReadVal is valid"), bValValid);
		TestEqual(TEXT("Overridden ReadVal is 42.0"), ReadVal, 42.0f);

		TSharedPtr<FJsonObject> Result;
		if (!TestTrue(TEXT("ClearComponentFloatOverride with shortname succeeds"),
			FVFXForgeNiagaraOperations::ClearComponentFloatOverride(Comp, FName(TEXT("TestFloat")), Result))
			|| !TestTrue(TEXT("Clear result is valid"), Result.IsValid())) return false;
		TestFalse(TEXT("Inactive component is not reactivated"), Result->GetBoolField(TEXT("reactivated")));
		TestFalse(TEXT("Component remains inactive"), Comp->IsActive());
		TestTrue(TEXT("Clear result reports success"), Result.IsValid() && Result->GetBoolField(TEXT("success")));
		TestTrue(TEXT("Clear result reports had_override"), Result->GetBoolField(TEXT("had_override")));
		TestTrue(TEXT("Clear result reports cleared"), Result->GetBoolField(TEXT("cleared")));
		TestEqual(TEXT("param_name reported as User.TestFloat"),
			Result->GetStringField(TEXT("param_name")), FString(TEXT("User.TestFloat")));
		TestEqual(TEXT("effective_value restored to default 3.0"),
			static_cast<float>(Result->GetNumberField(TEXT("effective_value"))), 3.0f);

		TestFalse(TEXT("Comp parameter override is removed"), Comp->HasParameterOverride(UserVar));

		bValValid = false;
		ReadVal = Comp->GetVariableFloat(FName(TEXT("User.TestFloat")), bValValid);
		TestTrue(TEXT("Restored ReadVal is valid"), bValValid);
		TestEqual(TEXT("Restored ReadVal equals asset default 3.0"), ReadVal, 3.0f);
	}

	// (i) Second clear immediately after is idempotent no-op again
	{
		TSharedPtr<FJsonObject> Result;
		const bool bDirtyBefore = ComponentPackage->IsDirty();
		if (!TestTrue(TEXT("Second clear is idempotent no-op"),
			FVFXForgeNiagaraOperations::ClearComponentFloatOverride(Comp, FName(TEXT("TestFloat")), Result))
			|| !TestTrue(TEXT("Second clear result is valid"), Result.IsValid())) return false;
		TestTrue(TEXT("Second clear success is true"), Result.IsValid() && Result->GetBoolField(TEXT("success")));
		TestFalse(TEXT("Second clear had_override is false"), Result->GetBoolField(TEXT("had_override")));
		TestFalse(TEXT("Second clear cleared is false"), Result->GetBoolField(TEXT("cleared")));
		TestEqual(TEXT("Second no-op preserves dirty flag"), ComponentPackage->IsDirty(), bDirtyBefore);
	}

	// Real active CPU simulation is covered by NativeChainComponentOverrideSimulation.

	return true;
}

// ---------------------------------------------------------------------------
// Tool Registration & Schema Tests
// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraClearOverrideToolRegistrationTest,
	"VFXForge.Niagara.ClearOverrideToolRegistration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraClearOverrideToolRegistrationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FVFXForgeToolRegistry Registry;
	FVFXForgeNiagaraToolset Toolset;
	Toolset.RegisterTools(Registry);

	const TSharedRef<FJsonObject> Describe = Registry.DescribeToolset(TEXT("Niagara"));
	const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
	TestTrue(TEXT("Tools array exists in toolset description"),
		Describe->TryGetArrayField(TEXT("tools"), Tools) && Tools != nullptr);

	const TSharedPtr<FJsonObject>* ToolEntry = nullptr;
	if (Tools)
	{
		for (const TSharedPtr<FJsonValue>& Val : *Tools)
		{
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			if (Val.IsValid() && Val->TryGetObject(Obj) && Obj)
			{
				FString Name;
				if ((*Obj)->TryGetStringField(TEXT("name"), Name) && Name == TEXT("clear_niagara_parameter_override"))
				{
					ToolEntry = Obj;
					break;
				}
			}
		}
	}

	TestNotNull(TEXT("clear_niagara_parameter_override tool is registered"), ToolEntry);
	if (ToolEntry)
	{
		const TSharedPtr<FJsonObject>* Schema = nullptr;
		TestTrue(TEXT("input_schema exists"),
			(*ToolEntry)->TryGetObjectField(TEXT("input_schema"), Schema) && Schema != nullptr);
		if (Schema)
		{
			const TArray<TSharedPtr<FJsonValue>>* Required = nullptr;
			TestTrue(TEXT("required array exists"),
				(*Schema)->TryGetArrayField(TEXT("required"), Required) && Required != nullptr);
			if (Required)
			{
				TSet<FString> RequiredFields;
				for (const TSharedPtr<FJsonValue>& R : *Required)
				{
					FString FNameStr;
					if (R.IsValid() && R->TryGetString(FNameStr))
					{
						RequiredFields.Add(FNameStr);
					}
				}
				TestTrue(TEXT("Schema requires 'label'"), RequiredFields.Contains(TEXT("label")));
				TestTrue(TEXT("Schema requires 'param_name'"), RequiredFields.Contains(TEXT("param_name")));
				TestTrue(TEXT("Schema requires 'param_type'"), RequiredFields.Contains(TEXT("param_type")));
			}
		}
	}

	return true;
}

// ---------------------------------------------------------------------------
// Actor Override Public Wrapper & Undo Integration Tests
// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraComponentOverrideActorUndoIntegrationTest,
	"VFXForge.Niagara.ComponentOverrideActorUndoIntegration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraComponentOverrideActorUndoIntegrationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// Strict explicit command-line guard: fail fast if missing
	if (!FParse::Param(FCommandLine::Get(), TEXT("ForgeActorOverrideTests")))
	{
		AddError(TEXT("ForgeActorOverrideTests command-line flag is required to run actor undo integration test."));
		return false;
	}

	if (!GEditor)
	{
		AddError(TEXT("GEditor is not available."));
		return false;
	}

	UWorld* World = GEditor->GetEditorWorldContext().World();
	if (!World)
	{
		AddError(TEXT("No active editor world available."));
		return false;
	}

	if (!GEditor->Trans)
	{
		AddError(TEXT("GEditor->Trans transaction buffer is not available."));
		return false;
	}

	UPackage* WorldPackage = World->GetOutermost();
	const bool bInitialWorldDirty = WorldPackage ? WorldPackage->IsDirty() : false;

	const FString ScratchFolder = MakeScratchFolder();
	const FScratchFolderScope FolderScope(ScratchFolder);
	const FString SystemName = TEXT("NS_ActorUndoIntegration");
	UNiagaraSystem* System = CreateScratchSystem(ScratchFolder, SystemName);
	if (!TestNotNull(TEXT("Scratch system created"), System))
	{
		return false;
	}
	UPackage* SystemPackage = System->GetOutermost();

	FActorSpawnParameters SpawnParams;
	SpawnParams.ObjectFlags = RF_Transient | RF_Transactional;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ANiagaraActor* Actor1 = World->SpawnActor<ANiagaraActor>(ANiagaraActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	ANiagaraActor* Actor2 = World->SpawnActor<ANiagaraActor>(ANiagaraActor::StaticClass(), FVector(100.0f, 0.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("Actor1 spawned successfully"), Actor1) || !TestNotNull(TEXT("Actor2 spawned successfully"), Actor2))
	{
		if (Actor1) Actor1->Destroy();
		if (Actor2) Actor2->Destroy();
		if (WorldPackage) WorldPackage->SetDirtyFlag(bInitialWorldDirty);
		return false;
	}

	ON_SCOPE_EXIT
	{
		if (IsValid(Actor1))
		{
			Actor1->Destroy();
		}
		if (IsValid(Actor2))
		{
			Actor2->Destroy();
		}
		if (WorldPackage)
		{
			WorldPackage->SetDirtyFlag(bInitialWorldDirty);
		}
	};

	Actor1->SetFlags(RF_Transient | RF_Transactional);
	Actor2->SetFlags(RF_Transient | RF_Transactional);

	UNiagaraComponent* Comp1 = Actor1->GetNiagaraComponent();
	UNiagaraComponent* Comp2 = Actor2->GetNiagaraComponent();
	if (!TestNotNull(TEXT("Comp1 exists on Actor1"), Comp1) || !TestNotNull(TEXT("Comp2 exists on Actor2"), Comp2))
	{
		return false;
	}

	Comp1->SetFlags(RF_Transactional);
	Comp1->bAutoActivate = false;
	Comp1->Deactivate();
	Comp1->SetAsset(System);

	Comp2->SetFlags(RF_Transactional);
	Comp2->bAutoActivate = false;
	Comp2->Deactivate();
	Comp2->SetAsset(System);

	// Set native float overrides on both components without wrapping in transaction
	const FNiagaraVariable UserVar(FNiagaraTypeDefinition::GetFloatDef(), FName(TEXT("User.TestFloat")));
	Comp1->SetVariableFloat(FName(TEXT("User.TestFloat")), 42.0f);
	Comp2->SetVariableFloat(FName(TEXT("User.TestFloat")), 84.0f);

	if (!TestTrue(TEXT("Comp1 has native override 42"), Comp1->HasParameterOverride(UserVar))
		|| !TestTrue(TEXT("Comp2 has native override 84"), Comp2->HasParameterOverride(UserVar)))
	{
		return false;
	}

	// 1. Duplicate GUID labels probe -> AMBIGUOUS_ACTOR_LABEL, both unchanged
	const FString SharedLabel = FString::Printf(TEXT("TestActorDup_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	Actor1->SetActorLabel(SharedLabel);
	Actor2->SetActorLabel(SharedLabel);
	WorldPackage->SetDirtyFlag(false);
	SystemPackage->SetDirtyFlag(false);
	const auto CheckRefusalState = [&]()
	{
		bool bValid1 = false, bValid2 = false;
		const float Value1 = Comp1->GetVariableFloat(UserVar.GetName(), bValid1);
		const float Value2 = Comp2->GetVariableFloat(UserVar.GetName(), bValid2);
		return TestTrue(TEXT("Refusal preserves valid component values"), bValid1 && bValid2)
			&& TestEqual(TEXT("Refusal preserves first value"), Value1, 42.0f)
			&& TestEqual(TEXT("Refusal preserves second value"), Value2, 84.0f)
			&& TestTrue(TEXT("Refusal preserves both overrides"), Comp1->HasParameterOverride(UserVar) && Comp2->HasParameterOverride(UserVar))
			&& TestFalse(TEXT("Refusal preserves clean world"), WorldPackage->IsDirty())
			&& TestFalse(TEXT("Refusal preserves clean system"), SystemPackage->IsDirty());
	};

	{
		TSharedRef<FJsonObject> DupInput = MakeShared<FJsonObject>();
		DupInput->SetStringField(TEXT("label"), SharedLabel);
		DupInput->SetStringField(TEXT("param_name"), TEXT("TestFloat"));
		DupInput->SetStringField(TEXT("param_type"), TEXT("float"));

		TSharedPtr<FJsonObject> DupResult;
		TestFalse(TEXT("Duplicate label rejected"),
			FVFXForgeNiagaraOperations::ClearNiagaraParameterOverride(DupInput, DupResult));
		TestEqual(TEXT("Duplicate label reports AMBIGUOUS_ACTOR_LABEL"),
			GetResultErrorCode(DupResult), FString(TEXT("AMBIGUOUS_ACTOR_LABEL")));

		TestTrue(TEXT("Comp1 retains override 42 after ambiguous refusal"), Comp1->HasParameterOverride(UserVar));
		TestTrue(TEXT("Comp2 retains override 84 after ambiguous refusal"), Comp2->HasParameterOverride(UserVar));
		bool bV1Valid = false;
		TestEqual(TEXT("Comp1 value unchanged 42.0"), Comp1->GetVariableFloat(FName(TEXT("User.TestFloat")), bV1Valid), 42.0f);
		bool bV2Valid = false;
		TestEqual(TEXT("Comp2 value unchanged 84.0"), Comp2->GetVariableFloat(FName(TEXT("User.TestFloat")), bV2Valid), 84.0f);
		if (!CheckRefusalState()) return false;
	}

	// Assign unique GUID labels to Actor1 and Actor2
	const FString UniqueLabel1 = FString::Printf(TEXT("TestActorUnique1_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	const FString UniqueLabel2 = FString::Printf(TEXT("TestActorUnique2_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	Actor1->SetActorLabel(UniqueLabel1);
	Actor2->SetActorLabel(UniqueLabel2);
	WorldPackage->SetDirtyFlag(false);

	// 2. Unknown actor label refusal -> ACTOR_NOT_FOUND
	{
		TSharedRef<FJsonObject> MissingInput = MakeShared<FJsonObject>();
		MissingInput->SetStringField(TEXT("label"), TEXT("NonExistentActor_XYZ"));
		MissingInput->SetStringField(TEXT("param_name"), TEXT("TestFloat"));
		MissingInput->SetStringField(TEXT("param_type"), TEXT("float"));

		TSharedPtr<FJsonObject> MissingResult;
		TestFalse(TEXT("Missing actor rejected"),
			FVFXForgeNiagaraOperations::ClearNiagaraParameterOverride(MissingInput, MissingResult));
		TestEqual(TEXT("Missing actor reports ACTOR_NOT_FOUND"),
			GetResultErrorCode(MissingResult), FString(TEXT("ACTOR_NOT_FOUND")));
		if (!CheckRefusalState()) return false;
	}

	// 3. Wrong type refusal -> INVALID_ARGUMENT
	{
		TSharedRef<FJsonObject> WrongTypeInput = MakeShared<FJsonObject>();
		WrongTypeInput->SetStringField(TEXT("label"), UniqueLabel1);
		WrongTypeInput->SetStringField(TEXT("param_name"), TEXT("TestFloat"));
		WrongTypeInput->SetStringField(TEXT("param_type"), TEXT("int"));

		TSharedPtr<FJsonObject> WrongTypeResult;
		TestFalse(TEXT("Wrong param_type rejected"),
			FVFXForgeNiagaraOperations::ClearNiagaraParameterOverride(WrongTypeInput, WrongTypeResult));
		TestEqual(TEXT("Wrong param_type reports INVALID_ARGUMENT"),
			GetResultErrorCode(WrongTypeResult), FString(TEXT("INVALID_ARGUMENT")));
		if (!CheckRefusalState()) return false;
	}

	// 4. Public wrapper clear unique Actor1 => 42 to 3
	UPackage* Actor1Package = Actor1->GetOutermost();
	const bool bSysDirtyBeforeClear = SystemPackage ? SystemPackage->IsDirty() : false;

	TSharedRef<FJsonObject> ClearInput = MakeShared<FJsonObject>();
	ClearInput->SetStringField(TEXT("label"), UniqueLabel1);
	ClearInput->SetStringField(TEXT("param_name"), TEXT("TestFloat"));
	ClearInput->SetStringField(TEXT("param_type"), TEXT("float"));

	TSharedPtr<FJsonObject> ClearResult;
	if (!TestTrue(TEXT("ClearNiagaraParameterOverride succeeds on unique actor"),
		FVFXForgeNiagaraOperations::ClearNiagaraParameterOverride(ClearInput, ClearResult))
		|| !TestTrue(TEXT("Clear result is valid"), ClearResult.IsValid()))
	{
		return false;
	}

	TestTrue(TEXT("Clear reports success"), ClearResult->GetBoolField(TEXT("success")));
	TestTrue(TEXT("Clear reports had_override"), ClearResult->GetBoolField(TEXT("had_override")));
	TestTrue(TEXT("Clear reports cleared"), ClearResult->GetBoolField(TEXT("cleared")));
	TestEqual(TEXT("Clear reports effective_value 3.0"),
		static_cast<float>(ClearResult->GetNumberField(TEXT("effective_value"))), 3.0f);
	TestFalse(TEXT("Comp1 no longer has parameter override"), Comp1->HasParameterOverride(UserVar));

	bool bClearedValValid = false;
	const float ClearedVal = Comp1->GetVariableFloat(FName(TEXT("User.TestFloat")), bClearedValValid);
	TestTrue(TEXT("Cleared variable valid"), bClearedValValid);
	TestEqual(TEXT("Cleared variable restored to 3.0f"), ClearedVal, 3.0f);

	if (SystemPackage)
	{
		TestEqual(TEXT("System package dirty state unaffected by actor clear"),
			SystemPackage->IsDirty(), bSysDirtyBeforeClear);
	}
	if (Actor1Package)
	{
		TestTrue(TEXT("Actor1 package is marked dirty after clear"), Actor1Package->IsDirty());
	}

	// 5. Verify transaction top title via GEditor Trans API
	if (GEditor && GEditor->Trans)
	{
		const FTransactionContext UndoContext = GEditor->Trans->GetUndoContext();
		if (!TestEqual(TEXT("Top transaction title is 'Clear Niagara Parameter Override'"),
			UndoContext.Title.ToString(), FString(TEXT("Clear Niagara Parameter Override")))) return false;
	}

	// 6. Undo immediately after only clear -> verify 42 + override restored
	const bool bUndoSuccess = GEditor->UndoTransaction();
	if (!TestTrue(TEXT("GEditor->UndoTransaction succeeds"), bUndoSuccess))
	{
		AddError(TEXT("Failed to undo Clear Niagara Parameter Override transaction."));
		return false;
	}

	TestTrue(TEXT("After Undo: Comp1 has parameter override restored"), Comp1->HasParameterOverride(UserVar));
	bool bUndoValValid = false;
	const float UndoVal = Comp1->GetVariableFloat(FName(TEXT("User.TestFloat")), bUndoValValid);
	TestTrue(TEXT("After Undo: Comp1 float variable is valid"), bUndoValValid);
	TestEqual(TEXT("After Undo: Comp1 float value restored to 42.0"), UndoVal, 42.0f);
	if (!Comp1->HasParameterOverride(UserVar) || !bUndoValValid || UndoVal != 42.0f) return false;

	// 7. Redo -> verify 3 + no override
	const bool bRedoSuccess = GEditor->RedoTransaction();
	if (!TestTrue(TEXT("GEditor->RedoTransaction succeeds"), bRedoSuccess))
	{
		AddError(TEXT("Failed to redo Clear Niagara Parameter Override transaction."));
		return false;
	}

	TestFalse(TEXT("After Redo: Comp1 parameter override removed again"), Comp1->HasParameterOverride(UserVar));
	bool bRedoValValid = false;
	const float RedoVal = Comp1->GetVariableFloat(FName(TEXT("User.TestFloat")), bRedoValValid);
	TestTrue(TEXT("After Redo: Comp1 float variable is valid"), bRedoValValid);
	TestEqual(TEXT("After Redo: Comp1 float value restored to 3.0"), RedoVal, 3.0f);
	if (Comp1->HasParameterOverride(UserVar) || !bRedoValValid || RedoVal != 3.0f) return false;

	// 8. Idempotent no-op on already cleared actor: preserves dirty, controller, no new transaction
	const bool bActor1DirtyBeforeNoOp = Actor1Package ? Actor1Package->IsDirty() : false;
	const auto ControllerBeforeNoOp = Comp1->GetSystemInstanceController();
	const int32 QueueLengthBeforeNoOp = GEditor->Trans ? GEditor->Trans->GetQueueLength() : 0;

	TSharedPtr<FJsonObject> NoOpResult;
	if (!TestTrue(TEXT("Idempotent clear on actor succeeds"),
		FVFXForgeNiagaraOperations::ClearNiagaraParameterOverride(ClearInput, NoOpResult))
		|| !TestTrue(TEXT("NoOpResult is valid"), NoOpResult.IsValid()))
	{
		return false;
	}

	TestTrue(TEXT("No-op reports success"), NoOpResult->GetBoolField(TEXT("success")));
	TestFalse(TEXT("No-op reports had_override false"), NoOpResult->GetBoolField(TEXT("had_override")));
	TestFalse(TEXT("No-op reports cleared false"), NoOpResult->GetBoolField(TEXT("cleared")));
	TestEqual(TEXT("No-op preserves effective_value 3.0"),
		static_cast<float>(NoOpResult->GetNumberField(TEXT("effective_value"))), 3.0f);

	if (Actor1Package)
	{
		TestEqual(TEXT("No-op preserves actor package dirty state"),
			Actor1Package->IsDirty(), bActor1DirtyBeforeNoOp);
	}
	TestTrue(TEXT("No-op preserves controller"),
		Comp1->GetSystemInstanceController() == ControllerBeforeNoOp);
	if (GEditor->Trans)
	{
		TestEqual(TEXT("No-op does not create new transaction"),
			GEditor->Trans->GetQueueLength(), QueueLengthBeforeNoOp);
	}

	return true;
}

// ---------------------------------------------------------------------------
// 3-Process Persistence Integration Tests (Write / Clear / Read)
// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraComponentOverridePersistenceWriteTest,
	"VFXForge.Niagara.ComponentOverridePersistenceWrite",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraComponentOverridePersistenceWriteTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FString PersistenceId;
	if (!ValidatePersistenceId(*this, PersistenceId))
	{
		return false;
	}

	UWorld* RunnerWorld = nullptr;
	if (!ValidatePersistenceRunnerWorld(*this, RunnerWorld))
	{
		return false;
	}

	const FString MountDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ForgePersistence") / PersistenceId);
	const FString MountRoot = FString::Printf(TEXT("/Game/ForgePersistence_%s/"), *PersistenceId);

	FPersistenceMountPoint MountScope(MountRoot, MountDir);
	if (!MountScope.bMounted)
	{
		AddError(FString::Printf(TEXT("Failed to register mount point %s -> %s"), *MountRoot, *MountDir));
		return false;
	}

	const FString MapAssetPath = MountRoot + TEXT("L_Override");
	FString MapFilename;
	FPackageName::TryConvertLongPackageNameToFilename(MapAssetPath, MapFilename, FPackageName::GetMapPackageExtension());

	const FString SystemAssetPath = MountRoot + TEXT("Fixtures/NS_PersistenceProbe");
	FString SystemFilename;
	FPackageName::TryConvertLongPackageNameToFilename(SystemAssetPath, SystemFilename, FPackageName::GetAssetPackageExtension());

	// Writer refuses existing target files
	if (FPlatformFileManager::Get().GetPlatformFile().FileExists(*MapFilename)
		|| FPlatformFileManager::Get().GetPlatformFile().FileExists(*SystemFilename))
	{
		AddError(TEXT("Target persistence files already exist on disk; writer refuses overwrite."));
		return false;
	}

	IFileManager::Get().MakeDirectory(*MountDir, true);
	IFileManager::Get().MakeDirectory(*(MountDir / TEXT("Fixtures")), true);

	// Create non-partitioned runner world
	UWorld* NewWorld = GEditor->NewMap(false);
	if (!TestNotNull(TEXT("NewMap succeeded"), NewWorld))
	{
		return false;
	}
	if (!TestNull(TEXT("New world has no WorldPartition"), NewWorld->GetWorldPartition())) return false;

	// Create scratch System asset and save to disk
	UNiagaraSystem* System = CreateScratchSystem(MountRoot + TEXT("Fixtures"), TEXT("NS_PersistenceProbe"));
	if (!TestNotNull(TEXT("Scratch system created"), System))
	{
		return false;
	}
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	const bool bSysSaved = UPackage::SavePackage(System->GetPackage(), System, *SystemFilename, SaveArgs);
	if (!TestTrue(TEXT("System asset saved to disk"), bSysSaved && FPlatformFileManager::Get().GetPlatformFile().FileExists(*SystemFilename)))
	{
		return false;
	}

	// Spawn Actor with unique GUID label; RF_Transactional, NOT RF_Transient
	const FString ActorLabel = FString::Printf(TEXT("NiagaraPersistenceProbe_%s"), *PersistenceId);
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ANiagaraActor* Actor = NewWorld->SpawnActor<ANiagaraActor>(ANiagaraActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("Actor spawned"), Actor))
	{
		return false;
	}

	Actor->SetFlags(RF_Transactional);
	Actor->ClearFlags(RF_Transient);
	TestFalse(TEXT("Actor is not transient"), Actor->HasAnyFlags(RF_Transient));
	if (!TestFalse(TEXT("Actor has no external package"), Actor->IsPackageExternal())) return false;
	Actor->SetActorLabel(ActorLabel);

	UNiagaraComponent* Comp = Actor->GetNiagaraComponent();
	if (!TestNotNull(TEXT("Actor NiagaraComponent exists"), Comp))
	{
		return false;
	}
	Comp->SetFlags(RF_Transactional);
	Comp->ClearFlags(RF_Transient);
	Comp->bAutoActivate = false;
	Comp->Deactivate();
	Comp->SetAsset(System);
	TestFalse(TEXT("Component is not transient"), Comp->HasAnyFlags(RF_Transient));

	// Native set float override 42
	const FNiagaraVariable UserVar(FNiagaraTypeDefinition::GetFloatDef(), FName(TEXT("User.TestFloat")));
	Comp->SetVariableFloat(FName(TEXT("User.TestFloat")), 42.0f);
	if (!TestTrue(TEXT("Component has override 42"), Comp->HasParameterOverride(UserVar)))
	{
		return false;
	}

	bool bValValid = false;
	const float WrittenVal = Comp->GetVariableFloat(FName(TEXT("User.TestFloat")), bValValid);
	if (!TestTrue(TEXT("Written override value is valid"), bValValid)
		|| !TestEqual(TEXT("Written override value equals 42.0"), WrittenVal, 42.0f))
	{
		return false;
	}

	// Save baseline map
	const bool bMapSaved = UEditorLoadingAndSavingUtils::SaveMap(NewWorld, MapAssetPath);
	if (!TestTrue(TEXT("Map saved to disk"), bMapSaved && FPlatformFileManager::Get().GetPlatformFile().FileExists(*MapFilename)))
	{
		return false;
	}

	TestTrue(TEXT("Writer has override"), Comp->HasParameterOverride(UserVar));
	TestEqual(TEXT("Writer effective value is 42.0"), Comp->GetVariableFloat(FName(TEXT("User.TestFloat")), bValValid), 42.0f);

	AddInfo(FString::Printf(TEXT("[PERSISTENCE_WRITE] PID=%u GUID=%s Value=%f Override=%s Map=%s"),
		FPlatformProcess::GetCurrentProcessId(), *PersistenceId, WrittenVal,
		Comp->HasParameterOverride(UserVar) ? TEXT("true") : TEXT("false"), *MapFilename));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraComponentOverridePersistenceClearTest,
	"VFXForge.Niagara.ComponentOverridePersistenceClear",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraComponentOverridePersistenceClearTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FString PersistenceId;
	if (!ValidatePersistenceId(*this, PersistenceId))
	{
		return false;
	}

	UWorld* RunnerWorld = nullptr;
	if (!ValidatePersistenceRunnerWorld(*this, RunnerWorld))
	{
		return false;
	}

	const FString MountDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ForgePersistence") / PersistenceId);
	const FString MountRoot = FString::Printf(TEXT("/Game/ForgePersistence_%s/"), *PersistenceId);

	FPersistenceMountPoint MountScope(MountRoot, MountDir);
	if (!MountScope.bMounted)
	{
		AddError(FString::Printf(TEXT("Failed to register mount point %s -> %s"), *MountRoot, *MountDir));
		return false;
	}

	const FString MapAssetPath = MountRoot + TEXT("L_Override");
	FString MapFilename;
	FPackageName::TryConvertLongPackageNameToFilename(MapAssetPath, MapFilename, FPackageName::GetMapPackageExtension());

	const FString SystemAssetPath = MountRoot + TEXT("Fixtures/NS_PersistenceProbe");
	FString SystemFilename;
	FPackageName::TryConvertLongPackageNameToFilename(SystemAssetPath, SystemFilename, FPackageName::GetAssetPackageExtension());

	if (!FPlatformFileManager::Get().GetPlatformFile().FileExists(*MapFilename)
		|| !FPlatformFileManager::Get().GetPlatformFile().FileExists(*SystemFilename))
	{
		AddError(TEXT("Target persistence files do not exist on disk for Clear phase."));
		return false;
	}

	UWorld* LoadedWorld = UEditorLoadingAndSavingUtils::LoadMap(MapFilename);
	if (!TestNotNull(TEXT("LoadMap succeeded"), LoadedWorld))
	{
		return false;
	}

	const FString ActorLabel = FString::Printf(TEXT("NiagaraPersistenceProbe_%s"), *PersistenceId);
	ANiagaraActor* TargetActor = nullptr;
	int32 MatchCount = 0;
	for (TActorIterator<ANiagaraActor> It(LoadedWorld); It; ++It)
	{
		if (It->GetActorLabel() == ActorLabel)
		{
			TargetActor = *It;
			++MatchCount;
		}
	}
	if (!TestEqual(TEXT("Exactly one target actor in loaded map"), MatchCount, 1)
		|| !TestNotNull(TEXT("Target actor found in loaded map"), TargetActor))
	{
		return false;
	}

	UNiagaraComponent* Comp = TargetActor->GetNiagaraComponent();
	if (!TestNotNull(TEXT("Target component exists"), Comp))
	{
		return false;
	}

	const FNiagaraVariable UserVar(FNiagaraTypeDefinition::GetFloatDef(), FName(TEXT("User.TestFloat")));
	if (!TestTrue(TEXT("Loaded actor has override"), Comp->HasParameterOverride(UserVar)))
	{
		return false;
	}

	bool bLoadedValValid = false;
	const float LoadedVal = Comp->GetVariableFloat(FName(TEXT("User.TestFloat")), bLoadedValValid);
	if (!TestTrue(TEXT("Loaded value is valid"), bLoadedValValid)
		|| !TestEqual(TEXT("Loaded override value equals 42.0"), LoadedVal, 42.0f))
	{
		return false;
	}

	UNiagaraSystem* Asset = Comp->GetAsset();
	if (!TestNotNull(TEXT("Loaded component has assigned System asset"), Asset))
	{
		return false;
	}
	if (!TestEqual(TEXT("Loaded System is exact persistence fixture"), Asset->GetOutermost()->GetName(), SystemAssetPath)) return false;
	const uint8* DefData = Asset->GetExposedParameters().GetParameterData(UserVar);
	if (!TestNotNull(TEXT("Asset default data exists"), DefData))
	{
		return false;
	}
	float AssetDefVal = 0.0f;
	FMemory::Memcpy(&AssetDefVal, DefData, sizeof(float));
	if (!TestEqual(TEXT("Asset default value equals 3.0 before clear"), AssetDefVal, 3.0f))
	{
		return false;
	}

	// Call public ClearNiagaraParameterOverride
	TSharedRef<FJsonObject> ClearInput = MakeShared<FJsonObject>();
	ClearInput->SetStringField(TEXT("label"), ActorLabel);
	ClearInput->SetStringField(TEXT("param_name"), TEXT("TestFloat"));
	ClearInput->SetStringField(TEXT("param_type"), TEXT("float"));

	TSharedPtr<FJsonObject> ClearResult;
	if (!TestTrue(TEXT("ClearNiagaraParameterOverride succeeds"),
		FVFXForgeNiagaraOperations::ClearNiagaraParameterOverride(ClearInput, ClearResult))
		|| !TestTrue(TEXT("ClearResult is valid"), ClearResult.IsValid()))
	{
		return false;
	}

	TestTrue(TEXT("Clear reports success"), ClearResult->GetBoolField(TEXT("success")));
	TestTrue(TEXT("Clear reports had_override"), ClearResult->GetBoolField(TEXT("had_override")));
	TestTrue(TEXT("Clear reports cleared"), ClearResult->GetBoolField(TEXT("cleared")));
	TestEqual(TEXT("Clear reports effective_value 3.0"),
		static_cast<float>(ClearResult->GetNumberField(TEXT("effective_value"))), 3.0f);
	TestFalse(TEXT("Comp no longer has parameter override"), Comp->HasParameterOverride(UserVar));

	bool bAfterClearValid = false;
	const float AfterClearVal = Comp->GetVariableFloat(FName(TEXT("User.TestFloat")), bAfterClearValid);
	TestTrue(TEXT("After clear value valid"), bAfterClearValid);
	TestEqual(TEXT("After clear value equals 3.0"), AfterClearVal, 3.0f);
	if (!bAfterClearValid || AfterClearVal != 3.0f || Comp->HasParameterOverride(UserVar)) return false;

	// Save ONLY that scratch map
	const bool bMapSaved = UEditorLoadingAndSavingUtils::SaveMap(LoadedWorld, MapAssetPath);
	if (!TestTrue(TEXT("Cleared map saved to disk"), bMapSaved))
	{
		return false;
	}

	AddInfo(FString::Printf(TEXT("[PERSISTENCE_CLEAR] PID=%u GUID=%s BeforeValue=%f AfterValue=%f Override=%s"),
		FPlatformProcess::GetCurrentProcessId(), *PersistenceId, LoadedVal, AfterClearVal,
		Comp->HasParameterOverride(UserVar) ? TEXT("true") : TEXT("false")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraComponentOverridePersistenceReadTest,
	"VFXForge.Niagara.ComponentOverridePersistenceRead",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraComponentOverridePersistenceReadTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FString PersistenceId;
	if (!ValidatePersistenceId(*this, PersistenceId))
	{
		return false;
	}

	UWorld* RunnerWorld = nullptr;
	if (!ValidatePersistenceRunnerWorld(*this, RunnerWorld))
	{
		return false;
	}

	const FString MountDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ForgePersistence") / PersistenceId);
	const FString MountRoot = FString::Printf(TEXT("/Game/ForgePersistence_%s/"), *PersistenceId);

	FPersistenceMountPoint MountScope(MountRoot, MountDir);
	if (!MountScope.bMounted)
	{
		AddError(FString::Printf(TEXT("Failed to register mount point %s -> %s"), *MountRoot, *MountDir));
		return false;
	}

	const FString MapAssetPath = MountRoot + TEXT("L_Override");
	FString MapFilename;
	FPackageName::TryConvertLongPackageNameToFilename(MapAssetPath, MapFilename, FPackageName::GetMapPackageExtension());

	const FString SystemAssetPath = MountRoot + TEXT("Fixtures/NS_PersistenceProbe");
	FString SystemFilename;
	FPackageName::TryConvertLongPackageNameToFilename(SystemAssetPath, SystemFilename, FPackageName::GetAssetPackageExtension());

	if (!FPlatformFileManager::Get().GetPlatformFile().FileExists(*MapFilename)
		|| !FPlatformFileManager::Get().GetPlatformFile().FileExists(*SystemFilename))
	{
		AddError(TEXT("Target persistence files do not exist on disk for Read phase."));
		return false;
	}

	UWorld* LoadedWorld = UEditorLoadingAndSavingUtils::LoadMap(MapFilename);
	if (!TestNotNull(TEXT("LoadMap succeeded in read process"), LoadedWorld))
	{
		return false;
	}

	const FString ActorLabel = FString::Printf(TEXT("NiagaraPersistenceProbe_%s"), *PersistenceId);
	ANiagaraActor* TargetActor = nullptr;
	int32 MatchCount = 0;
	for (TActorIterator<ANiagaraActor> It(LoadedWorld); It; ++It)
	{
		if (It->GetActorLabel() == ActorLabel)
		{
			TargetActor = *It;
			++MatchCount;
		}
	}
	if (!TestEqual(TEXT("Exactly one target actor in fresh loaded map"), MatchCount, 1)
		|| !TestNotNull(TEXT("Target actor found in fresh loaded map"), TargetActor))
	{
		return false;
	}

	UNiagaraComponent* Comp = TargetActor->GetNiagaraComponent();
	if (!TestNotNull(TEXT("Target component exists"), Comp))
	{
		return false;
	}

	const FNiagaraVariable UserVar(FNiagaraTypeDefinition::GetFloatDef(), FName(TEXT("User.TestFloat")));
	TestFalse(TEXT("Fresh loaded actor has no parameter override"), Comp->HasParameterOverride(UserVar));

	bool bReadValValid = false;
	const float ReadVal = Comp->GetVariableFloat(FName(TEXT("User.TestFloat")), bReadValValid);
	TestTrue(TEXT("Fresh read value is valid"), bReadValValid);
	TestEqual(TEXT("Fresh read value equals 3.0 from disk"), ReadVal, 3.0f);

	UNiagaraSystem* Asset = Comp->GetAsset();
	if (!TestNotNull(TEXT("Loaded component has assigned System asset"), Asset))
	{
		return false;
	}
	if (!TestEqual(TEXT("Read System is exact persistence fixture"), Asset->GetOutermost()->GetName(), SystemAssetPath)) return false;
	const uint8* DefData = Asset->GetExposedParameters().GetParameterData(UserVar);
	if (!TestNotNull(TEXT("Asset default data exists"), DefData))
	{
		return false;
	}
	float AssetDefVal = 0.0f;
	FMemory::Memcpy(&AssetDefVal, DefData, sizeof(float));
	TestEqual(TEXT("Asset default value equals 3.0"), AssetDefVal, 3.0f);

	AddInfo(FString::Printf(TEXT("[PERSISTENCE_READ] PID=%u GUID=%s StoredValue=%f Override=%s Default=%f"),
		FPlatformProcess::GetCurrentProcessId(), *PersistenceId, ReadVal,
		Comp->HasParameterOverride(UserVar) ? TEXT("true") : TEXT("false"), AssetDefVal));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
