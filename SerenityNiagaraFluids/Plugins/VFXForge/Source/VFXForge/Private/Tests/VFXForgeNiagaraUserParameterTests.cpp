#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraTypes.h"
#include "NiagaraUserRedirectionParameterStore.h"
#include "ObjectTools.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectIterator.h"
#include "VFXForgeKnowledgeGateway.h"
#include "VFXForgeNiagaraToolset.h"
#include "VFXForgeNiagaraUserParameterOperations.h"
#include "VFXForgeToolRegistry.h"

#include <limits>

/**
 * Coverage for add_niagara_user_parameter and set_niagara_user_parameter_default: success,
 * duplicate/argument validation, rollback behavior, and the knowledge gate. Also for the read counterpart
 * get_niagara_user_parameter_defaults: reading every parameter, reading one by name, the failure
 * codes, that it is ungated, and that reading changes nothing.
 *
 * Every test here builds its own UNiagaraSystem in a GUID-suffixed scratch folder and deletes it
 * before returning, on failure paths as well as the success one. No persistent project content is
 * loaded, edited or read by these tests: a tool whose whole purpose is to write an existing asset
 * must be proven against disposable fixtures.
 *
 * The rollback case is the one worth explaining. There is no way to make a correct Niagara compile
 * fail on demand from outside the system, so instead of faking a compile error the test drives the
 * real failure path the tool guards: save_asset=true against a package whose file on disk is
 * read-only. That is refused before any edit is applied, which is the outcome that matters (the
 * stored value is unchanged), and it exercises the same pre-flight guard a locked source-control
 * file would hit. The in-place restore itself is covered separately by asserting that a rejected
 * call at every other validation stage also leaves the stored bytes untouched.
 */

namespace VFXForgeNiagaraUserParamTest
{
const TCHAR* const NiagaraToolset = TEXT("Niagara");
const TCHAR* const AddParameterTool = TEXT("add_niagara_user_parameter");
const TCHAR* const RemoveParameterTool = TEXT("remove_niagara_user_parameter");
const TCHAR* const SetDefaultTool = TEXT("set_niagara_user_parameter_default");
const TCHAR* const GetDefaultsTool = TEXT("get_niagara_user_parameter_defaults");
const TCHAR* const FloatParamName = TEXT("TestIntensity");
const TCHAR* const ColorParamName = TEXT("TestTint");
const TCHAR* const UnsupportedParamName = TEXT("TestUnreadable");
constexpr float InitialIntensity = 3.0f;

FString MakeScratchFolder()
{
	return FString::Printf(
		TEXT("/Game/VFXForge/Tests/UserParamScratch_%s"),
		*FGuid::NewGuid().ToString(EGuidFormats::Digits));
}

FString PackageFileOnDisk(const UPackage* Package)
{
	FString Filename;
	if (Package && FPackageName::DoesPackageExist(Package->GetName(), &Filename))
	{
		return Filename;
	}
	return FString();
}

/** Deletes everything under the scratch folder, scoped strictly by package-name prefix. */
void CleanUpScratchFolder(const FString& ScratchFolder)
{
	TArray<UObject*> ToDelete;
	TArray<FString> FilesToDelete;

	for (TObjectIterator<UPackage> It; It; ++It)
	{
		UPackage* Package = *It;
		if (!Package || !Package->GetName().StartsWith(ScratchFolder + TEXT("/")))
		{
			continue;
		}

		const FString Filename = PackageFileOnDisk(Package);
		if (!Filename.IsEmpty())
		{
			// A test may have made the file read-only on purpose; clear that so cleanup can remove it.
			FPlatformFileManager::Get().GetPlatformFile().SetReadOnly(*Filename, false);
			FilesToDelete.Add(Filename);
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
		ObjectTools::ForceDeleteObjects(ToDelete, /*ShowConfirmation=*/false);
	}
	for (const FString& Filename : FilesToDelete)
	{
		if (IFileManager::Get().FileExists(*Filename))
		{
			IFileManager::Get().Delete(*Filename, /*RequireExists=*/false, /*EvenReadOnly=*/true, /*Quiet=*/true);
		}
	}

	FString ScratchDirectory;
	if (FPackageName::TryConvertLongPackageNameToFilename(ScratchFolder / TEXT(""), ScratchDirectory))
	{
		IFileManager::Get().DeleteDirectory(*ScratchDirectory, /*RequireExists=*/false, /*Tree=*/false);
	}
}

struct FScratchFolderScope
{
	FString Folder;

	explicit FScratchFolderScope(const FString& InFolder)
		: Folder(InFolder)
	{
	}

	~FScratchFolderScope()
	{
		CleanUpScratchFolder(Folder);
	}
};

/**
 * Builds a minimal but real UNiagaraSystem with two user parameters.
 *
 * bCreateDefaultNodes=true so the system's own spawn/update scripts are valid and a compile is
 * meaningful rather than trivially broken.
 */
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

	FNiagaraVariable FloatVar(FNiagaraTypeDefinition::GetFloatDef(), FName(FloatParamName));
	FNiagaraUserRedirectionParameterStore::MakeUserVariable(FloatVar);
	FloatVar.SetValue(InitialIntensity);
	Store.FNiagaraParameterStore::AddParameter(FloatVar);

	FNiagaraVariable ColorVar(FNiagaraTypeDefinition::GetColorDef(), FName(ColorParamName));
	FNiagaraUserRedirectionParameterStore::MakeUserVariable(ColorVar);
	ColorVar.SetValue(FLinearColor(0.25f, 0.5f, 0.75f, 1.0f));
	Store.FNiagaraParameterStore::AddParameter(ColorVar);

	// A type neither tool supports, so the reader has something real to report as value_supported
	// false without requiring a data interface or UObject.
	FNiagaraVariable UnsupportedVar(FNiagaraTypeDefinition::GetQuatDef(), FName(UnsupportedParamName));
	FNiagaraUserRedirectionParameterStore::MakeUserVariable(UnsupportedVar);
	UnsupportedVar.SetValue(FQuat4f::Identity);
	Store.FNiagaraParameterStore::AddParameter(UnsupportedVar);
	Store.RecreateRedirections();

	System->RequestCompile(false, nullptr, nullptr);
	System->WaitForCompilationComplete(false, false);
	return System;
}

/** Reads a float user parameter straight from the store, bypassing the tool under test. */
bool ReadStoredFloat(UNiagaraSystem& System, const FString& ParamName, float& OutValue)
{
	FNiagaraVariableBase Var(FNiagaraTypeDefinition::GetFloatDef(), FName(*ParamName));
	FNiagaraUserRedirectionParameterStore::MakeUserVariable(Var);
	const uint8* Data = System.GetExposedParameters().GetParameterData(Var);
	if (!Data)
	{
		return false;
	}
	FMemory::Memcpy(&OutValue, Data, sizeof(OutValue));
	return true;
}

bool ReadStoredColor(UNiagaraSystem& System, const FString& ParamName, FLinearColor& OutValue)
{
	FNiagaraVariableBase Var(FNiagaraTypeDefinition::GetColorDef(), FName(*ParamName));
	FNiagaraUserRedirectionParameterStore::MakeUserVariable(Var);
	const uint8* Data = System.GetExposedParameters().GetParameterData(Var);
	if (!Data)
	{
		return false;
	}
	FMemory::Memcpy(&OutValue, Data, sizeof(OutValue));
	return true;
}

TSharedRef<FJsonObject> MakeFloatInput(
	const FString& ObjectPath, const FString& ParamName, const double Value, const bool bSaveAsset)
{
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), ObjectPath);
	Input->SetStringField(TEXT("param_name"), ParamName);
	Input->SetStringField(TEXT("param_type"), TEXT("float"));
	Input->SetNumberField(TEXT("value"), Value);
	Input->SetBoolField(TEXT("save_asset"), bSaveAsset);
	return Input;
}

TSharedRef<FJsonObject> MakeAddFloatInput(
	const FString& ObjectPath, const FString& ParamName, const double Value, const bool bSaveAsset)
{
	TSharedRef<FJsonObject> Input = MakeFloatInput(ObjectPath, ParamName, Value, bSaveAsset);
	return Input;
}

TSharedRef<FJsonObject> MakeRemoveInput(
	const FString& ObjectPath,
	const FString& ParamName,
	const FString& ExpectedTypeName,
	const bool bSaveAsset)
{
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), ObjectPath);
	Input->SetStringField(TEXT("param_name"), ParamName);
	Input->SetStringField(TEXT("expected_type_name"), ExpectedTypeName);
	Input->SetBoolField(TEXT("save_asset"), bSaveAsset);
	return Input;
}

bool HasUserParameter(UNiagaraSystem& System, const FString& ParamName)
{
	FNiagaraVariableBase Wanted(FNiagaraTypeDefinition::GetFloatDef(), FName(*ParamName));
	FNiagaraUserRedirectionParameterStore::MakeUserVariable(Wanted);
	TArray<FNiagaraVariable> Parameters;
	System.GetExposedParameters().GetUserParameters(Parameters);
	for (FNiagaraVariable Candidate : Parameters)
	{
		FNiagaraUserRedirectionParameterStore::MakeUserVariable(Candidate);
		if (Candidate.GetName() == Wanted.GetName())
		{
			return true;
		}
	}
	return false;
}

FString ResultErrorCode(const TSharedPtr<FJsonObject>& Result)
{
	FString Code;
	if (Result.IsValid())
	{
		Result->TryGetStringField(TEXT("error_code"), Code);
	}
	return Code;
}

bool ResultSucceeded(const TSharedPtr<FJsonObject>& Result)
{
	bool bSuccess = false;
	return Result.IsValid() && Result->TryGetBoolField(TEXT("success"), bSuccess) && bSuccess;
}

FString ObjectPathFor(const FString& ScratchFolder, const FString& SystemName)
{
	return FString::Printf(TEXT("%s/%s.%s"), *ScratchFolder, *SystemName, *SystemName);
}

const TSharedPtr<FJsonObject>* FindTool(const TSharedRef<FJsonObject>& Describe, const FString& ToolName)
{
	const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
	if (!Describe->TryGetArrayField(TEXT("tools"), Tools) || !Tools)
	{
		return nullptr;
	}
	for (const TSharedPtr<FJsonValue>& Value : *Tools)
	{
		const TSharedPtr<FJsonObject>* Entry = nullptr;
		if (Value.IsValid() && Value->TryGetObject(Entry) && Entry)
		{
			FString Name;
			if ((*Entry)->TryGetStringField(TEXT("name"), Name) && Name == ToolName)
			{
				return Entry;
			}
		}
	}
	return nullptr;
}

/** The parameters entry with the given name, matching either the friendly or the User. form. */
const TSharedPtr<FJsonObject>* FindReadParameter(
	const TSharedPtr<FJsonObject>& Result, const FString& ParamName)
{
	const TArray<TSharedPtr<FJsonValue>>* Parameters = nullptr;
	if (!Result.IsValid() || !Result->TryGetArrayField(TEXT("parameters"), Parameters) || !Parameters)
	{
		return nullptr;
	}
	const FString Qualified = FString::Printf(TEXT("User.%s"), *ParamName);
	for (const TSharedPtr<FJsonValue>& Value : *Parameters)
	{
		const TSharedPtr<FJsonObject>* Entry = nullptr;
		if (Value.IsValid() && Value->TryGetObject(Entry) && Entry)
		{
			FString Name;
			if ((*Entry)->TryGetStringField(TEXT("name"), Name) && (Name == ParamName || Name == Qualified))
			{
				return Entry;
			}
		}
	}
	return nullptr;
}

bool SchemaRequires(const TSharedPtr<FJsonObject>* Entry, const FString& Field)
{
	const TSharedPtr<FJsonObject>* Schema = nullptr;
	if (!Entry || !(*Entry)->TryGetObjectField(TEXT("input_schema"), Schema) || !Schema)
	{
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Required = nullptr;
	if (!(*Schema)->TryGetArrayField(TEXT("required"), Required) || !Required)
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : *Required)
	{
		FString Name;
		if (Value.IsValid() && Value->TryGetString(Name) && Name == Field)
		{
			return true;
		}
	}
	return false;
}

// asset_path and system_path are aliases; neither can sit in JSON-Schema `required`
// without rejecting a caller who legitimately supplies the other. The correct schema
// invariant is that the field is an accepted property, not that it is required.
bool SchemaHasProperty(const TSharedPtr<FJsonObject>* Entry, const FString& Field)
{
	const TSharedPtr<FJsonObject>* Schema = nullptr;
	if (!Entry || !(*Entry)->TryGetObjectField(TEXT("input_schema"), Schema) || !Schema)
	{
		return false;
	}
	const TSharedPtr<FJsonObject>* Properties = nullptr;
	if (!(*Schema)->TryGetObjectField(TEXT("properties"), Properties) || !Properties)
	{
		return false;
	}
	return (*Properties)->HasField(Field);
}
} // namespace VFXForgeNiagaraUserParamTest

// ---------------------------------------------------------------------------
// Add parameter path
// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraAddUserParameterTest,
	"VFXForge.Niagara.AddUserParameterSuccess",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraAddUserParameterTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraUserParamTest;
	(void)Parameters;

	const FString ScratchFolder = MakeScratchFolder();
	const FScratchFolderScope Scope(ScratchFolder);
	const FString SystemName = TEXT("NS_AddUserParam");
	const FString ObjectPath = ObjectPathFor(ScratchFolder, SystemName);
	const FString AddedName = TEXT("AddedIntensity");

	UNiagaraSystem* System = CreateScratchSystem(ScratchFolder, SystemName);
	if (!System)
	{
		AddError(TEXT("Could not create the scratch Niagara System."));
		return false;
	}

	TArray<FNiagaraVariable> Before;
	System->GetExposedParameters().GetUserParameters(Before);

	TSharedPtr<FJsonObject> Result;
	TestTrue(
		TEXT("Adding a new float user parameter succeeds"),
		FVFXForgeNiagaraUserParameterOperations::AddUserParameter(
			MakeAddFloatInput(ObjectPath, AddedName, 7.5, false), Result));
	TestTrue(TEXT("Add result reports success"), ResultSucceeded(Result));

	float StoredValue = 0.0f;
	TestTrue(TEXT("Added parameter is present in the store"), ReadStoredFloat(*System, AddedName, StoredValue));
	TestEqual(TEXT("Added parameter has the requested default"), StoredValue, 7.5f);

	TArray<FNiagaraVariable> After;
	System->GetExposedParameters().GetUserParameters(After);
	TestEqual(TEXT("Exactly one parameter was added"), After.Num(), Before.Num() + 1);

	TSharedRef<FJsonObject> Duplicate = MakeShared<FJsonObject>();
	Duplicate->SetStringField(TEXT("asset_path"), ObjectPath);
	Duplicate->SetStringField(TEXT("param_name"), AddedName);
	Duplicate->SetStringField(TEXT("param_type"), TEXT("int"));
	Duplicate->SetNumberField(TEXT("value"), 4);
	Duplicate->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> DuplicateResult;
	TestFalse(
		TEXT("A duplicate name is refused even when the requested type differs"),
		FVFXForgeNiagaraUserParameterOperations::AddUserParameter(Duplicate, DuplicateResult));
	TestEqual(
		TEXT("Duplicate name reports PARAMETER_ALREADY_EXISTS"),
		ResultErrorCode(DuplicateResult),
		FString(TEXT("PARAMETER_ALREADY_EXISTS")));

	FVFXForgeNiagaraToolset Toolset;
	FVFXForgeToolRegistry Registry;
	Toolset.RegisterTools(Registry);
	const TSharedRef<FJsonObject> Describe = Registry.DescribeToolset(NiagaraToolset);
	const TSharedPtr<FJsonObject>* Entry = FindTool(Describe, AddParameterTool);
	TestNotNull(TEXT("add_niagara_user_parameter is registered"), Entry);
	if (Entry)
	{
		bool bGated = false;
		(*Entry)->TryGetBoolField(TEXT("requires_knowledge_gate"), bGated);
		TestTrue(TEXT("Adding a user parameter is knowledge gated"), bGated);
		TestTrue(TEXT("Add schema requires analysis_id"), SchemaRequires(Entry, TEXT("analysis_id")));
	}

	return true;
}

// ---------------------------------------------------------------------------
// Remove parameter path
// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraRemoveUserParameterTest,
	"VFXForge.Niagara.RemoveUserParameterSuccess",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraRemoveUserParameterTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraUserParamTest;
	(void)Parameters;

	const FString ScratchFolder = MakeScratchFolder();
	const FScratchFolderScope Scope(ScratchFolder);
	const FString SystemName = TEXT("NS_RemoveUserParam");
	const FString ObjectPath = ObjectPathFor(ScratchFolder, SystemName);
	const FString StaticMeshParamName = TEXT("TestMesh");

	UNiagaraSystem* System = CreateScratchSystem(ScratchFolder, SystemName);
	if (!System)
	{
		AddError(TEXT("Could not create the scratch Niagara System."));
		return false;
	}

	FNiagaraVariable StaticMeshVar{
		FNiagaraTypeDefinition(UStaticMesh::StaticClass()),
		FName(*StaticMeshParamName)
	};
	FNiagaraUserRedirectionParameterStore::MakeUserVariable(StaticMeshVar);
	System->GetExposedParameters().FNiagaraParameterStore::AddParameter(StaticMeshVar);
	System->GetExposedParameters().RecreateRedirections();
	System->GetExposedParameters().PostGenericEditChange();

	TArray<FNiagaraVariable> Before;
	System->GetExposedParameters().GetUserParameters(Before);
	TestTrue(TEXT("Fixture contains the UObject user parameter"), HasUserParameter(*System, StaticMeshParamName));

	TSharedPtr<FJsonObject> StaleResult;
	TestFalse(
		TEXT("A stale expected type refuses the removal"),
		FVFXForgeNiagaraUserParameterOperations::RemoveUserParameter(
			MakeRemoveInput(ObjectPath, StaticMeshParamName, TEXT("NiagaraFloat"), false), StaleResult));
	TestEqual(
		TEXT("Stale type reports PARAMETER_TYPE_MISMATCH"),
		ResultErrorCode(StaleResult),
		FString(TEXT("PARAMETER_TYPE_MISMATCH")));
	TestTrue(TEXT("The stale request leaves the parameter present"), HasUserParameter(*System, StaticMeshParamName));

	TSharedPtr<FJsonObject> Result;
	TestTrue(
		TEXT("Removing the UObject user parameter with its exact type succeeds"),
		FVFXForgeNiagaraUserParameterOperations::RemoveUserParameter(
			MakeRemoveInput(ObjectPath, StaticMeshParamName, StaticMeshVar.GetType().GetName(), false), Result));
	TestTrue(TEXT("Remove result reports success"), ResultSucceeded(Result));
	TestFalse(TEXT("The requested parameter is absent"), HasUserParameter(*System, StaticMeshParamName));
	TestTrue(TEXT("An unrelated float parameter remains"), HasUserParameter(*System, FloatParamName));

	TArray<FNiagaraVariable> After;
	System->GetExposedParameters().GetUserParameters(After);
	TestEqual(TEXT("Exactly one user parameter was removed"), After.Num(), Before.Num() - 1);
	TestFalse(
		TEXT("Removal leaves no outstanding compilation"),
		System->HasOutstandingCompilationRequests(/*bIncludingGPUShaders=*/true));

	FVFXForgeNiagaraToolset Toolset;
	FVFXForgeToolRegistry Registry;
	Toolset.RegisterTools(Registry);
	const TSharedRef<FJsonObject> Describe = Registry.DescribeToolset(NiagaraToolset);
	const TSharedPtr<FJsonObject>* Entry = FindTool(Describe, RemoveParameterTool);
	TestNotNull(TEXT("remove_niagara_user_parameter is registered"), Entry);
	if (Entry)
	{
		bool bGated = false;
		(*Entry)->TryGetBoolField(TEXT("requires_knowledge_gate"), bGated);
		TestTrue(TEXT("Removing a user parameter is knowledge gated"), bGated);
		TestTrue(TEXT("Remove schema requires expected_type_name"), SchemaRequires(Entry, TEXT("expected_type_name")));
		TestTrue(TEXT("Remove schema requires save_asset"), SchemaRequires(Entry, TEXT("save_asset")));
		TestTrue(TEXT("Remove schema requires analysis_id"), SchemaRequires(Entry, TEXT("analysis_id")));
	}

	return true;
}

// ---------------------------------------------------------------------------
// Success path
// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraUserParamSuccessTest,
	"VFXForge.Niagara.UserParameterDefaultSuccess",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraUserParamSuccessTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraUserParamTest;

	const FString ScratchFolder = MakeScratchFolder();
	const FScratchFolderScope Scope(ScratchFolder);
	const FString SystemName = TEXT("NS_UserParamSuccess");

	UNiagaraSystem* System = CreateScratchSystem(ScratchFolder, SystemName);
	if (!System)
	{
		AddError(TEXT("Could not create the scratch Niagara System."));
		return false;
	}
	const FString ObjectPath = ObjectPathFor(ScratchFolder, SystemName);

	float Before = 0.0f;
	if (!ReadStoredFloat(*System, FloatParamName, Before))
	{
		AddError(TEXT("The scratch system has no float user parameter to edit."));
		return false;
	}
	TestEqual(TEXT("Fixture starts at the initial value"), Before, InitialIntensity);

	// save_asset=false: the success path is asserted in memory, so the test never writes a package.
	constexpr float Target = 12.5f;
	TSharedPtr<FJsonObject> Result;
	const bool bOk = FVFXForgeNiagaraUserParameterOperations::SetUserParameterDefault(
		MakeFloatInput(ObjectPath, FloatParamName, Target, /*bSaveAsset=*/false), Result);

	TestTrue(TEXT("Setting an existing float default succeeds"), bOk);
	TestTrue(TEXT("Result reports success"), ResultSucceeded(Result));
	if (!bOk)
	{
		AddError(FString::Printf(TEXT("Unexpected failure: %s"), *ResultErrorCode(Result)));
		return false;
	}

	float After = 0.0f;
	TestTrue(TEXT("Parameter is still readable"), ReadStoredFloat(*System, FloatParamName, After));
	TestEqual(TEXT("Stored default is the new value"), After, Target);

	double Previous = 0.0;
	TestTrue(TEXT("Result carries previous_value"), Result->TryGetNumberField(TEXT("previous_value"), Previous));
	TestEqual(TEXT("previous_value is the pre-edit value"), static_cast<float>(Previous), InitialIntensity);

	double Applied = 0.0;
	TestTrue(TEXT("Result carries applied_value"), Result->TryGetNumberField(TEXT("applied_value"), Applied));
	TestEqual(TEXT("applied_value is the new value"), static_cast<float>(Applied), Target);

	FString CompileStatus;
	Result->TryGetStringField(TEXT("compile_status"), CompileStatus);
	TestEqual(TEXT("Compile status is compiled"), CompileStatus, FString(TEXT("compiled")));

	bool bValueChanged = false;
	Result->TryGetBoolField(TEXT("value_changed"), bValueChanged);
	TestTrue(TEXT("value_changed is reported"), bValueChanged);

	bool bSaved = true;
	Result->TryGetBoolField(TEXT("saved"), bSaved);
	TestFalse(TEXT("Nothing was saved when save_asset was false"), bSaved);

	// A color parameter goes through a different byte path than a float, so cover it too.
	TSharedRef<FJsonObject> ColorValue = MakeShared<FJsonObject>();
	ColorValue->SetNumberField(TEXT("r"), 1.0);
	ColorValue->SetNumberField(TEXT("g"), 0.5);
	ColorValue->SetNumberField(TEXT("b"), 0.25);
	ColorValue->SetNumberField(TEXT("a"), 0.75);
	TSharedRef<FJsonObject> ColorInput = MakeShared<FJsonObject>();
	ColorInput->SetStringField(TEXT("asset_path"), ObjectPath);
	ColorInput->SetStringField(TEXT("param_name"), ColorParamName);
	ColorInput->SetStringField(TEXT("param_type"), TEXT("color"));
	ColorInput->SetObjectField(TEXT("value"), ColorValue);
	ColorInput->SetBoolField(TEXT("save_asset"), false);

	TSharedPtr<FJsonObject> ColorResult;
	TestTrue(
		TEXT("Setting an existing color default succeeds"),
		FVFXForgeNiagaraUserParameterOperations::SetUserParameterDefault(ColorInput, ColorResult));

	FLinearColor StoredColor = FLinearColor::Black;
	if (ReadStoredColor(*System, ColorParamName, StoredColor))
	{
		TestTrue(
			TEXT("Stored color default is the new value"),
			StoredColor.Equals(FLinearColor(1.0f, 0.5f, 0.25f, 0.75f), 0.0001f));
	}
	else
	{
		AddError(TEXT("The color user parameter could not be read back."));
	}

	// The qualified User. form must resolve to the same parameter, not be treated as a new one.
	TSharedPtr<FJsonObject> QualifiedResult;
	const FString QualifiedName = FString::Printf(TEXT("User.%s"), FloatParamName);
	TestTrue(
		TEXT("Qualified User. name resolves to the same parameter"),
		FVFXForgeNiagaraUserParameterOperations::SetUserParameterDefault(
			MakeFloatInput(ObjectPath, QualifiedName, 4.25, /*bSaveAsset=*/false), QualifiedResult));
	float Qualified = 0.0f;
	if (ReadStoredFloat(*System, FloatParamName, Qualified))
	{
		TestEqual(TEXT("Qualified write landed on the existing parameter"), Qualified, 4.25f);
	}

	return true;
}

// ---------------------------------------------------------------------------
// Rollback path
// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraUserParamRollbackTest,
	"VFXForge.Niagara.UserParameterDefaultRollback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraUserParamRollbackTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraUserParamTest;

	const FString ScratchFolder = MakeScratchFolder();
	const FScratchFolderScope Scope(ScratchFolder);
	const FString SystemName = TEXT("NS_UserParamRollback");

	UNiagaraSystem* System = CreateScratchSystem(ScratchFolder, SystemName);
	if (!System)
	{
		AddError(TEXT("Could not create the scratch Niagara System."));
		return false;
	}
	const FString ObjectPath = ObjectPathFor(ScratchFolder, SystemName);

	// Every rejected call below must leave this value in place.
	float Baseline = 0.0f;
	if (!ReadStoredFloat(*System, FloatParamName, Baseline))
	{
		AddError(TEXT("The scratch system has no float user parameter to edit."));
		return false;
	}

	auto ExpectRejectedAndUnchanged = [this, &System, &Baseline](
		const TSharedPtr<FJsonObject>& Input, const FString& What, const FString& ExpectedCode)
	{
		TSharedPtr<FJsonObject> Result;
		const bool bOk = FVFXForgeNiagaraUserParameterOperations::SetUserParameterDefault(Input, Result);
		TestFalse(FString::Printf(TEXT("%s is refused"), *What), bOk);
		TestEqual(
			FString::Printf(TEXT("%s reports the expected error code"), *What),
			ResultErrorCode(Result),
			ExpectedCode);

		float Current = 0.0f;
		if (ReadStoredFloat(*System, FloatParamName, Current))
		{
			TestEqual(
				FString::Printf(TEXT("%s leaves the stored default unchanged"), *What),
				Current,
				Baseline);
		}
		else
		{
			AddError(FString::Printf(TEXT("%s: the parameter could not be read back."), *What));
		}
	};

	// A name that does not exist must not be silently added.
	ExpectRejectedAndUnchanged(
		MakeFloatInput(ObjectPath, TEXT("NoSuchParameter"), 9.0, /*bSaveAsset=*/false),
		TEXT("An unknown parameter name"),
		TEXT("PARAMETER_NOT_FOUND"));

	// Right name, wrong declared type: reported precisely rather than adding a second parameter.
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("asset_path"), ObjectPath);
		Input->SetStringField(TEXT("param_name"), FloatParamName);
		Input->SetStringField(TEXT("param_type"), TEXT("int"));
		Input->SetNumberField(TEXT("value"), 7);
		Input->SetBoolField(TEXT("save_asset"), false);
		ExpectRejectedAndUnchanged(Input, TEXT("A mismatched param_type"), TEXT("PARAMETER_TYPE_MISMATCH"));
	}

	// Missing save_asset is a caller mistake, not a default.
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("asset_path"), ObjectPath);
		Input->SetStringField(TEXT("param_name"), FloatParamName);
		Input->SetStringField(TEXT("param_type"), TEXT("float"));
		Input->SetNumberField(TEXT("value"), 8.0);
		ExpectRejectedAndUnchanged(Input, TEXT("A missing save_asset"), TEXT("INVALID_ARGUMENT"));
	}

	// A non-finite value must never reach the parameter store.
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("asset_path"), ObjectPath);
		Input->SetStringField(TEXT("param_name"), FloatParamName);
		Input->SetStringField(TEXT("param_type"), TEXT("float"));
		Input->SetNumberField(TEXT("value"), std::numeric_limits<double>::infinity());
		Input->SetBoolField(TEXT("save_asset"), false);
		ExpectRejectedAndUnchanged(Input, TEXT("A non-finite value"), TEXT("INVALID_ARGUMENT"));
	}

	// An unsupported type name is rejected before the asset is even loaded.
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("asset_path"), ObjectPath);
		Input->SetStringField(TEXT("param_name"), FloatParamName);
		Input->SetStringField(TEXT("param_type"), TEXT("quaternion"));
		Input->SetNumberField(TEXT("value"), 1.0);
		Input->SetBoolField(TEXT("save_asset"), false);
		ExpectRejectedAndUnchanged(Input, TEXT("An unsupported param_type"), TEXT("INVALID_ARGUMENT"));
	}

	// Engine content is out of scope regardless of the rest of the arguments.
	ExpectRejectedAndUnchanged(
		MakeFloatInput(
			TEXT("/Engine/Whatever/NS_Something.NS_Something"),
			FloatParamName, 1.0, /*bSaveAsset=*/false),
		TEXT("A non-/Game/ asset path"),
		TEXT("TARGET_NOT_PROJECT_ASSET"));

	// The save-failure guard: a read-only package file is refused, and the stored value stays put.
	// This is the closest reachable analogue of a locked source-control file.
	{
		UPackage* Package = System->GetOutermost();
		TArray<UPackage*> ToSave;
		ToSave.Add(Package);
		if (UEditorLoadingAndSavingUtils::SavePackages(ToSave, /*bOnlyDirty=*/false))
		{
			const FString Filename = PackageFileOnDisk(Package);
			if (!Filename.IsEmpty()
				&& FPlatformFileManager::Get().GetPlatformFile().SetReadOnly(*Filename, true))
			{
				ExpectRejectedAndUnchanged(
					MakeFloatInput(ObjectPath, FloatParamName, 99.0, /*bSaveAsset=*/true),
					TEXT("A read-only target package"),
					TEXT("TARGET_READ_ONLY"));
				FPlatformFileManager::Get().GetPlatformFile().SetReadOnly(*Filename, false);
			}
			else
			{
				AddInfo(TEXT("Could not mark the scratch package read-only; skipped the read-only guard check."));
			}
		}
		else
		{
			AddInfo(TEXT("Could not save the scratch package; skipped the read-only guard check."));
		}
	}

	return true;
}

// ---------------------------------------------------------------------------
// Registration and knowledge gate
// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraUserParamGateTest,
	"VFXForge.Niagara.UserParameterDefaultKnowledgeGate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraUserParamGateTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraUserParamTest;

	// Declared before the registry: the registry holds raw delegates bound to this toolset.
	FVFXForgeNiagaraToolset Toolset;
	FVFXForgeToolRegistry Registry;
	Toolset.RegisterTools(Registry);

	const TSharedRef<FJsonObject> Describe = Registry.DescribeToolset(NiagaraToolset);
	const TSharedPtr<FJsonObject>* Entry = FindTool(Describe, SetDefaultTool);
	if (!Entry)
	{
		AddError(TEXT("set_niagara_user_parameter_default is not registered in the Niagara toolset."));
		return false;
	}

	// This tool writes an asset, so unlike the read-only inspector it must stay gated.
	bool bGated = false;
	(*Entry)->TryGetBoolField(TEXT("requires_knowledge_gate"), bGated);
	TestTrue(TEXT("The user parameter editor is knowledge gated"), bGated);

	// asset_path is aliased with system_path, so it is an accepted property rather than a
	// required entry; requiring either would reject a caller who supplies the other.
	TestTrue(TEXT("asset_path is an accepted property"), SchemaHasProperty(Entry, TEXT("asset_path")));
	TestTrue(TEXT("system_path alias is an accepted property"), SchemaHasProperty(Entry, TEXT("system_path")));
	TestTrue(TEXT("param_name is required"), SchemaRequires(Entry, TEXT("param_name")));
	TestTrue(TEXT("param_type is required"), SchemaRequires(Entry, TEXT("param_type")));
	TestTrue(TEXT("value is required"), SchemaRequires(Entry, TEXT("value")));
	TestTrue(TEXT("save_asset is required"), SchemaRequires(Entry, TEXT("save_asset")));
	TestTrue(TEXT("analysis_id is required by the gate"), SchemaRequires(Entry, TEXT("analysis_id")));

	// The advertised flag is not enough: prove execution honors it. With a validator that refuses
	// everything, the tool must not run at all.
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda(
		[](const FString& AnalysisId, const FString& ToolsetName, const FString& ToolName,
			TSharedPtr<FJsonObject>& OutResult) -> bool
		{
			TSharedRef<FJsonObject> Error = MakeShared<FJsonObject>();
			Error->SetBoolField(TEXT("success"), false);
			Error->SetStringField(TEXT("error_code"), TEXT("KNOWLEDGE_GATE_REQUIRED"));
			Error->SetStringField(TEXT("error_message"), TEXT("Refused by the test validator."));
			OutResult = Error;
			return false;
		}));

	const FString ScratchFolder = MakeScratchFolder();
	const FScratchFolderScope Scope(ScratchFolder);
	const FString SystemName = TEXT("NS_UserParamGate");
	UNiagaraSystem* System = CreateScratchSystem(ScratchFolder, SystemName);
	if (!System)
	{
		AddError(TEXT("Could not create the scratch Niagara System."));
		return false;
	}
	const FString ObjectPath = ObjectPathFor(ScratchFolder, SystemName);

	float Before = 0.0f;
	ReadStoredFloat(*System, FloatParamName, Before);

	TSharedPtr<FJsonObject> Result;
	const bool bExecuted = Registry.ExecuteTool(
		NiagaraToolset,
		SetDefaultTool,
		MakeFloatInput(ObjectPath, FloatParamName, 42.0, /*bSaveAsset=*/false),
		Result);

	TestFalse(TEXT("The gate blocks execution without an approved analysis"), bExecuted);
	TestEqual(
		TEXT("The gate error is surfaced"),
		ResultErrorCode(Result),
		FString(TEXT("KNOWLEDGE_GATE_REQUIRED")));

	float After = 0.0f;
	if (ReadStoredFloat(*System, FloatParamName, After))
	{
		TestEqual(TEXT("A gated call changes nothing"), After, Before);
	}

	return true;
}

// ---------------------------------------------------------------------------
// Reading current defaults
// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraUserParamReadTest,
	"VFXForge.Niagara.UserParameterDefaultRead",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraUserParamReadTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraUserParamTest;

	const FString ScratchFolder = MakeScratchFolder();
	const FScratchFolderScope Scope(ScratchFolder);
	const FString SystemName = TEXT("NS_UserParamRead");

	UNiagaraSystem* System = CreateScratchSystem(ScratchFolder, SystemName);
	if (!System)
	{
		AddError(TEXT("Could not create the scratch Niagara System."));
		return false;
	}
	const FString ObjectPath = ObjectPathFor(ScratchFolder, SystemName);

	// Read-all: every exposed parameter is reported, including the one whose type cannot be decoded.
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("asset_path"), ObjectPath);

		TSharedPtr<FJsonObject> Result;
		const bool bOk = FVFXForgeNiagaraUserParameterOperations::GetUserParameterDefaults(Input, Result);
		TestTrue(TEXT("Reading every user parameter succeeds"), bOk);
		if (!bOk)
		{
			AddError(FString::Printf(TEXT("Unexpected read failure: %s"), *ResultErrorCode(Result)));
			return false;
		}

		double Total = 0.0;
		Result->TryGetNumberField(TEXT("total_parameter_count"), Total);
		TestEqual(TEXT("All three fixture parameters are counted"), static_cast<int32>(Total), 3);

		double Returned = 0.0;
		Result->TryGetNumberField(TEXT("returned_parameter_count"), Returned);
		TestEqual(TEXT("All three are returned when no name is given"), static_cast<int32>(Returned), 3);

		const TSharedPtr<FJsonObject>* FloatEntry = FindReadParameter(Result, FloatParamName);
		if (FloatEntry)
		{
			bool bSupported = false;
			(*FloatEntry)->TryGetBoolField(TEXT("value_supported"), bSupported);
			TestTrue(TEXT("The float parameter is readable"), bSupported);

			FString ParamType;
			(*FloatEntry)->TryGetStringField(TEXT("param_type"), ParamType);
			// The contract that makes this tool useful: the type string can be handed straight back
			// to the setter.
			TestEqual(TEXT("param_type is the setter's own float name"), ParamType, FString(TEXT("float")));

			double Value = 0.0;
			TestTrue(TEXT("The float value is a number"), (*FloatEntry)->TryGetNumberField(TEXT("value"), Value));
			TestEqual(TEXT("The float value is the stored default"), static_cast<float>(Value), InitialIntensity);
		}
		else
		{
			AddError(TEXT("The float user parameter was not reported."));
		}

		const TSharedPtr<FJsonObject>* ColorEntry = FindReadParameter(Result, ColorParamName);
		if (ColorEntry)
		{
			FString ParamType;
			(*ColorEntry)->TryGetStringField(TEXT("param_type"), ParamType);
			TestEqual(TEXT("param_type is color"), ParamType, FString(TEXT("color")));

			const TSharedPtr<FJsonObject>* ColorValue = nullptr;
			if ((*ColorEntry)->TryGetObjectField(TEXT("value"), ColorValue) && ColorValue)
			{
				double R = 0.0, G = 0.0, B = 0.0, A = 0.0;
				(*ColorValue)->TryGetNumberField(TEXT("r"), R);
				(*ColorValue)->TryGetNumberField(TEXT("g"), G);
				(*ColorValue)->TryGetNumberField(TEXT("b"), B);
				(*ColorValue)->TryGetNumberField(TEXT("a"), A);
				TestTrue(
					TEXT("The color value is the stored default"),
					FLinearColor(R, G, B, A).Equals(FLinearColor(0.25f, 0.5f, 0.75f, 1.0f), 0.0001f));
			}
			else
			{
				AddError(TEXT("The color parameter value was not an object."));
			}
		}
		else
		{
			AddError(TEXT("The color user parameter was not reported."));
		}

		// An undecodable type must be listed rather than dropped: a missing entry would read as
		// "no such parameter" and send the caller looking for a name that does exist.
		const TSharedPtr<FJsonObject>* UnsupportedEntry = FindReadParameter(Result, UnsupportedParamName);
		if (UnsupportedEntry)
		{
			bool bSupported = true;
			(*UnsupportedEntry)->TryGetBoolField(TEXT("value_supported"), bSupported);
			TestFalse(TEXT("An undecodable type reports value_supported false"), bSupported);
			TestTrue(
				TEXT("An undecodable type reports a null value"),
				(*UnsupportedEntry)->HasTypedField<EJson::Null>(TEXT("value")));
			TestFalse(
				TEXT("An undecodable type advertises no param_type"),
				(*UnsupportedEntry)->HasField(TEXT("param_type")));
		}
		else
		{
			AddError(TEXT("The undecodable user parameter was not listed."));
		}
	}

	// Read-one by name, in both the friendly and the qualified form.
	for (const FString& Name : { FString(FloatParamName), FString::Printf(TEXT("User.%s"), FloatParamName) })
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("asset_path"), ObjectPath);
		Input->SetStringField(TEXT("param_name"), Name);

		TSharedPtr<FJsonObject> Result;
		TestTrue(
			FString::Printf(TEXT("Reading '%s' succeeds"), *Name),
			FVFXForgeNiagaraUserParameterOperations::GetUserParameterDefaults(Input, Result));

		double Returned = 0.0;
		if (Result.IsValid())
		{
			Result->TryGetNumberField(TEXT("returned_parameter_count"), Returned);
		}
		TestEqual(
			FString::Printf(TEXT("Reading '%s' narrows to one parameter"), *Name),
			static_cast<int32>(Returned),
			1);

		const TSharedPtr<FJsonObject>* Entry = FindReadParameter(Result, FloatParamName);
		if (Entry)
		{
			double Value = 0.0;
			(*Entry)->TryGetNumberField(TEXT("value"), Value);
			TestEqual(
				FString::Printf(TEXT("Reading '%s' returns the stored default"), *Name),
				static_cast<float>(Value),
				InitialIntensity);
		}
		else
		{
			AddError(FString::Printf(TEXT("Reading '%s' did not report the parameter."), *Name));
		}
	}

	// The read tool exists so an agent can see a value before changing it, so the two tools must
	// agree: what the reader reports is exactly what the setter then names as previous_value.
	{
		TSharedRef<FJsonObject> ReadInput = MakeShared<FJsonObject>();
		ReadInput->SetStringField(TEXT("asset_path"), ObjectPath);
		ReadInput->SetStringField(TEXT("param_name"), FloatParamName);

		TSharedPtr<FJsonObject> ReadResult;
		FVFXForgeNiagaraUserParameterOperations::GetUserParameterDefaults(ReadInput, ReadResult);

		double ReadValue = 0.0;
		if (const TSharedPtr<FJsonObject>* Entry = FindReadParameter(ReadResult, FloatParamName))
		{
			(*Entry)->TryGetNumberField(TEXT("value"), ReadValue);
		}

		TSharedPtr<FJsonObject> SetResult;
		if (FVFXForgeNiagaraUserParameterOperations::SetUserParameterDefault(
				MakeFloatInput(ObjectPath, FloatParamName, 6.75, /*bSaveAsset=*/false), SetResult))
		{
			double Previous = 0.0;
			SetResult->TryGetNumberField(TEXT("previous_value"), Previous);
			TestEqual(
				TEXT("The reader's value matches the setter's previous_value"),
				static_cast<float>(ReadValue),
				static_cast<float>(Previous));

			// And the reader sees the edit afterwards.
			TSharedPtr<FJsonObject> AfterResult;
			FVFXForgeNiagaraUserParameterOperations::GetUserParameterDefaults(ReadInput, AfterResult);
			double AfterValue = 0.0;
			if (const TSharedPtr<FJsonObject>* Entry = FindReadParameter(AfterResult, FloatParamName))
			{
				(*Entry)->TryGetNumberField(TEXT("value"), AfterValue);
			}
			TestEqual(TEXT("The reader sees the applied edit"), static_cast<float>(AfterValue), 6.75f);
		}
		else
		{
			AddError(TEXT("The setter failed, so the read/write agreement could not be checked."));
		}
	}

	// Failure codes.
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("asset_path"), ObjectPath);
		Input->SetStringField(TEXT("param_name"), TEXT("NoSuchParameter"));

		TSharedPtr<FJsonObject> Result;
		TestFalse(
			TEXT("An unknown parameter name is refused"),
			FVFXForgeNiagaraUserParameterOperations::GetUserParameterDefaults(Input, Result));
		TestEqual(
			TEXT("An unknown name reports PARAMETER_NOT_FOUND"),
			ResultErrorCode(Result),
			FString(TEXT("PARAMETER_NOT_FOUND")));
	}
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(
			TEXT("asset_path"),
			ScratchFolder / TEXT("NS_DoesNotExist.NS_DoesNotExist"));

		TSharedPtr<FJsonObject> Result;
		TestFalse(
			TEXT("A missing asset is refused"),
			FVFXForgeNiagaraUserParameterOperations::GetUserParameterDefaults(Input, Result));
		TestEqual(
			TEXT("A missing asset reports ASSET_NOT_FOUND"),
			ResultErrorCode(Result),
			FString(TEXT("ASSET_NOT_FOUND")));
	}
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();

		TSharedPtr<FJsonObject> Result;
		TestFalse(
			TEXT("A missing asset_path is refused"),
			FVFXForgeNiagaraUserParameterOperations::GetUserParameterDefaults(Input, Result));
		TestEqual(
			TEXT("A missing asset_path reports INVALID_ARGUMENT"),
			ResultErrorCode(Result),
			FString(TEXT("INVALID_ARGUMENT")));
	}
	{
		// An empty param_name is a caller mistake, not a request to read everything.
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("asset_path"), ObjectPath);
		Input->SetStringField(TEXT("param_name"), TEXT(""));

		TSharedPtr<FJsonObject> Result;
		TestFalse(
			TEXT("An empty param_name is refused"),
			FVFXForgeNiagaraUserParameterOperations::GetUserParameterDefaults(Input, Result));
		TestEqual(
			TEXT("An empty param_name reports INVALID_ARGUMENT"),
			ResultErrorCode(Result),
			FString(TEXT("INVALID_ARGUMENT")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraUserParamReadNoMutationTest,
	"VFXForge.Niagara.UserParameterDefaultReadNoMutation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraUserParamReadNoMutationTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraUserParamTest;

	// Declared before the registry: the registry holds raw delegates bound to this toolset.
	FVFXForgeNiagaraToolset Toolset;
	FVFXForgeToolRegistry Registry;
	Toolset.RegisterTools(Registry);

	const TSharedRef<FJsonObject> Describe = Registry.DescribeToolset(NiagaraToolset);
	const TSharedPtr<FJsonObject>* Entry = FindTool(Describe, GetDefaultsTool);
	if (!Entry)
	{
		AddError(TEXT("get_niagara_user_parameter_defaults is not registered in the Niagara toolset."));
		return false;
	}

	// The whole point of separating the reader from the setter: an agent can look before it edits
	// without first minting an analysis.
	bool bGated = true;
	(*Entry)->TryGetBoolField(TEXT("requires_knowledge_gate"), bGated);
	TestFalse(TEXT("The user parameter reader is not knowledge gated"), bGated);

	// asset_path is aliased with system_path; it is an accepted property, not a required entry.
	TestTrue(TEXT("asset_path is an accepted property"), SchemaHasProperty(Entry, TEXT("asset_path")));
	TestTrue(TEXT("system_path alias is an accepted property"), SchemaHasProperty(Entry, TEXT("system_path")));
	TestFalse(TEXT("param_name is optional"), SchemaRequires(Entry, TEXT("param_name")));
	TestFalse(TEXT("analysis_id is not required"), SchemaRequires(Entry, TEXT("analysis_id")));

	// A validator that refuses everything: the reader must still run, which proves the exemption is
	// honored at execution time and not just advertised in the schema.
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda(
		[](const FString& AnalysisId, const FString& ToolsetName, const FString& ToolName,
			TSharedPtr<FJsonObject>& OutResult) -> bool
		{
			TSharedRef<FJsonObject> Error = MakeShared<FJsonObject>();
			Error->SetBoolField(TEXT("success"), false);
			Error->SetStringField(TEXT("error_code"), TEXT("KNOWLEDGE_GATE_REQUIRED"));
			Error->SetStringField(TEXT("error_message"), TEXT("Refused by the test validator."));
			OutResult = Error;
			return false;
		}));

	const FString ScratchFolder = MakeScratchFolder();
	const FScratchFolderScope Scope(ScratchFolder);
	const FString SystemName = TEXT("NS_UserParamReadOnly");
	UNiagaraSystem* System = CreateScratchSystem(ScratchFolder, SystemName);
	if (!System)
	{
		AddError(TEXT("Could not create the scratch Niagara System."));
		return false;
	}
	const FString ObjectPath = ObjectPathFor(ScratchFolder, SystemName);

	// Saved first so the dirty flag starts clean and any dirtying by the read would show up.
	UPackage* Package = System->GetOutermost();
	TArray<UPackage*> ToSave;
	ToSave.Add(Package);
	const bool bSaved = UEditorLoadingAndSavingUtils::SavePackages(ToSave, /*bOnlyDirty=*/false);
	if (bSaved)
	{
		Package->SetDirtyFlag(false);
	}
	else
	{
		AddInfo(TEXT("Could not save the scratch package; the dirty-flag check is weaker as a result."));
	}

	float Before = 0.0f;
	ReadStoredFloat(*System, FloatParamName, Before);

	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), ObjectPath);

	TSharedPtr<FJsonObject> Result;
	const bool bExecuted = Registry.ExecuteTool(NiagaraToolset, GetDefaultsTool, Input, Result);

	TestTrue(TEXT("The reader runs with no approved analysis"), bExecuted);
	TestTrue(TEXT("The reader reports success"), ResultSucceeded(Result));
	TestNotEqual(
		TEXT("The reader is not blocked by the gate"),
		ResultErrorCode(Result),
		FString(TEXT("KNOWLEDGE_GATE_REQUIRED")));

	TestFalse(TEXT("Reading does not dirty the package"), Package->IsDirty());

	bool bReportedDirty = true;
	if (Result.IsValid())
	{
		Result->TryGetBoolField(TEXT("package_dirty"), bReportedDirty);
	}
	TestFalse(TEXT("The reader reports the package as clean"), bReportedDirty);

	float After = 0.0f;
	if (ReadStoredFloat(*System, FloatParamName, After))
	{
		TestEqual(TEXT("Reading changes no stored value"), After, Before);
	}

	TestFalse(
		TEXT("Reading queues no compilation"),
		System->HasOutstandingCompilationRequests(/*bIncludingGPUShaders=*/true));

	return true;
}

// ---------------------------------------------------------------------------
// Float32 boundary and overflow path
// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraUserParamFloat32BoundaryTest,
	"VFXForge.Niagara.UserParameterFloat32Boundary",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraUserParamFloat32BoundaryTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraUserParamTest;
	(void)Parameters;

	const FString ScratchFolder = MakeScratchFolder();
	const FScratchFolderScope Scope(ScratchFolder);
	const FString SystemName = TEXT("NS_UserParamFloatBoundary");
	const FString ObjectPath = ObjectPathFor(ScratchFolder, SystemName);

	UNiagaraSystem* System = CreateScratchSystem(ScratchFolder, SystemName);
	if (!System)
	{
		AddError(TEXT("Could not create the scratch Niagara System."));
		return false;
	}

	UPackage* Package = System->GetOutermost();
	if (!Package)
	{
		AddError(TEXT("Scratch system has no package."));
		return false;
	}

	// Fixture baseline checks
	TArray<FNiagaraVariable> InitialParams;
	System->GetExposedParameters().GetUserParameters(InitialParams);
	const int32 InitialParamCount = InitialParams.Num();

	float InitialFloat = 0.0f;
	if (!ReadStoredFloat(*System, FloatParamName, InitialFloat))
	{
		AddError(TEXT("The scratch system has no float user parameter to test."));
		return false;
	}
	TestEqual(TEXT("Initial float matches InitialIntensity"), InitialFloat, InitialIntensity);

	FLinearColor InitialColor = FLinearColor::Black;
	if (!ReadStoredColor(*System, ColorParamName, InitialColor))
	{
		AddError(TEXT("The scratch system has no color user parameter to test."));
		return false;
	}

	// Ensure package dirty state is clean before driving boundary rejections
	Package->SetDirtyFlag(false);
	const bool bInitialDirty = Package->IsDirty();
	TestFalse(TEXT("Package starts with clean dirty flag"), bInitialDirty);

	const double OverflowPositive = 1e100;
	const double OverflowNegative = -1e100;

	// -----------------------------------------------------------------------
	// 1. AddUserParameter: Float overflow refusal (+1e100 and -1e100)
	// -----------------------------------------------------------------------
	const FString OverflowAddPos = TEXT("OverflowAddPos");
	{
		TSharedPtr<FJsonObject> Result;
		const bool bAddOk = FVFXForgeNiagaraUserParameterOperations::AddUserParameter(
			MakeAddFloatInput(ObjectPath, OverflowAddPos, OverflowPositive, /*bSaveAsset=*/false),
			Result);
		if (!TestFalse(TEXT("Adding float parameter with +1e100 is refused"), bAddOk)) return false;
		TestEqual(
			TEXT("Positive overflow add reports INVALID_ARGUMENT"),
			ResultErrorCode(Result),
			FString(TEXT("INVALID_ARGUMENT")));
		TestFalse(TEXT("Overflow parameter was not added to store"), HasUserParameter(*System, OverflowAddPos));
		TestEqual(TEXT("Package dirty flag remains unchanged after refused add"), Package->IsDirty(), bInitialDirty);
	}

	const FString OverflowAddNeg = TEXT("OverflowAddNeg");
	{
		TSharedPtr<FJsonObject> Result;
		const bool bAddOk = FVFXForgeNiagaraUserParameterOperations::AddUserParameter(
			MakeAddFloatInput(ObjectPath, OverflowAddNeg, OverflowNegative, /*bSaveAsset=*/false),
			Result);
		if (!TestFalse(TEXT("Adding float parameter with -1e100 is refused"), bAddOk)) return false;
		TestEqual(
			TEXT("Negative overflow add reports INVALID_ARGUMENT"),
			ResultErrorCode(Result),
			FString(TEXT("INVALID_ARGUMENT")));
		TestFalse(TEXT("Negative overflow parameter was not added to store"), HasUserParameter(*System, OverflowAddNeg));
		TestEqual(TEXT("Package dirty flag remains unchanged after refused negative add"), Package->IsDirty(), bInitialDirty);
	}

	TArray<FNiagaraVariable> ParamsAfterAdds;
	System->GetExposedParameters().GetUserParameters(ParamsAfterAdds);
	TestEqual(TEXT("Parameter count unchanged after rejected adds"), ParamsAfterAdds.Num(), InitialParamCount);

	// -----------------------------------------------------------------------
	// 2. SetUserParameterDefault: Existing float overflow refusal (+1e100 and -1e100)
	// -----------------------------------------------------------------------
	{
		TSharedPtr<FJsonObject> Result;
		const bool bSetOk = FVFXForgeNiagaraUserParameterOperations::SetUserParameterDefault(
			MakeFloatInput(ObjectPath, FloatParamName, OverflowPositive, /*bSaveAsset=*/false),
			Result);
		if (!TestFalse(TEXT("Setting float parameter to +1e100 is refused"), bSetOk)) return false;
		TestEqual(
			TEXT("Positive overflow set reports INVALID_ARGUMENT"),
			ResultErrorCode(Result),
			FString(TEXT("INVALID_ARGUMENT")));

		float StoredVal = 0.0f;
		TestTrue(TEXT("Float parameter still readable"), ReadStoredFloat(*System, FloatParamName, StoredVal));
		TestEqual(TEXT("Stored float untouched after refused positive set"), StoredVal, InitialIntensity);
		TestEqual(TEXT("Package dirty flag remains unchanged after refused positive set"), Package->IsDirty(), bInitialDirty);
	}

	{
		TSharedPtr<FJsonObject> Result;
		const bool bSetOk = FVFXForgeNiagaraUserParameterOperations::SetUserParameterDefault(
			MakeFloatInput(ObjectPath, FloatParamName, OverflowNegative, /*bSaveAsset=*/false),
			Result);
		if (!TestFalse(TEXT("Setting float parameter to -1e100 is refused"), bSetOk)) return false;
		TestEqual(
			TEXT("Negative overflow set reports INVALID_ARGUMENT"),
			ResultErrorCode(Result),
			FString(TEXT("INVALID_ARGUMENT")));

		float StoredVal = 0.0f;
		TestTrue(TEXT("Float parameter still readable"), ReadStoredFloat(*System, FloatParamName, StoredVal));
		TestEqual(TEXT("Stored float untouched after refused negative set"), StoredVal, InitialIntensity);
		TestEqual(TEXT("Package dirty flag remains unchanged after refused negative set"), Package->IsDirty(), bInitialDirty);
	}

	// -----------------------------------------------------------------------
	// 3. SetUserParameterDefault: Color component overflow refusal (r = 1e100)
	// -----------------------------------------------------------------------
	{
		TSharedRef<FJsonObject> ColorValue = MakeShared<FJsonObject>();
		ColorValue->SetNumberField(TEXT("r"), OverflowPositive);
		ColorValue->SetNumberField(TEXT("g"), 0.5);
		ColorValue->SetNumberField(TEXT("b"), 0.5);
		ColorValue->SetNumberField(TEXT("a"), 1.0);

		TSharedRef<FJsonObject> ColorInput = MakeShared<FJsonObject>();
		ColorInput->SetStringField(TEXT("asset_path"), ObjectPath);
		ColorInput->SetStringField(TEXT("param_name"), ColorParamName);
		ColorInput->SetStringField(TEXT("param_type"), TEXT("color"));
		ColorInput->SetObjectField(TEXT("value"), ColorValue);
		ColorInput->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> Result;
		const bool bColorOk = FVFXForgeNiagaraUserParameterOperations::SetUserParameterDefault(ColorInput, Result);
		if (!TestFalse(TEXT("Setting color parameter with overflowing r is refused"), bColorOk)) return false;
		TestEqual(
			TEXT("Color overflow reports INVALID_ARGUMENT"),
			ResultErrorCode(Result),
			FString(TEXT("INVALID_ARGUMENT")));

		FLinearColor StoredColor = FLinearColor::Black;
		TestTrue(TEXT("Color parameter still readable"), ReadStoredColor(*System, ColorParamName, StoredColor));
		TestTrue(TEXT("Stored color bytes untouched after refused color set"),
			FMemory::Memcmp(&StoredColor, &InitialColor, sizeof(FLinearColor)) == 0);
		TestEqual(TEXT("Package dirty flag remains unchanged after refused color set"), Package->IsDirty(), bInitialDirty);
	}

	// -----------------------------------------------------------------------
	// 4. Valid boundary values accepted
	// -----------------------------------------------------------------------
	// (a) Ordinary 75.0
	{
		TSharedPtr<FJsonObject> Result;
		const bool bOk = FVFXForgeNiagaraUserParameterOperations::SetUserParameterDefault(
			MakeFloatInput(ObjectPath, FloatParamName, 75.0, /*bSaveAsset=*/false),
			Result);
		TestTrue(TEXT("Setting valid 75.0 succeeds"), bOk);
		TestTrue(TEXT("Result reports success"), ResultSucceeded(Result));

		float StoredVal = 0.0f;
		TestTrue(TEXT("Float parameter readable after valid set"), ReadStoredFloat(*System, FloatParamName, StoredVal));
		TestEqual(TEXT("Stored float is 75.0f"), StoredVal, 75.0f);
	}

	// (b) Exact float32 max
	const double ExactFloatMax = static_cast<double>(TNumericLimits<float>::Max());
	{
		TSharedPtr<FJsonObject> Result;
		const bool bOk = FVFXForgeNiagaraUserParameterOperations::SetUserParameterDefault(
			MakeFloatInput(ObjectPath, FloatParamName, ExactFloatMax, /*bSaveAsset=*/false),
			Result);
		TestTrue(TEXT("Setting exact float32 max succeeds"), bOk);
		TestTrue(TEXT("Result reports success"), ResultSucceeded(Result));

		float StoredVal = 0.0f;
		TestTrue(TEXT("Float parameter readable after exact max set"), ReadStoredFloat(*System, FloatParamName, StoredVal));
		TestEqual(TEXT("Stored float equals TNumericLimits<float>::Max()"), StoredVal, TNumericLimits<float>::Max());
		TestTrue(TEXT("Stored float is finite"), FMath::IsFinite(StoredVal));
	}

	// (c) Negative exact float32 max
	const double ExactFloatMin = -static_cast<double>(TNumericLimits<float>::Max());
	{
		TSharedPtr<FJsonObject> Result;
		const bool bOk = FVFXForgeNiagaraUserParameterOperations::SetUserParameterDefault(
			MakeFloatInput(ObjectPath, FloatParamName, ExactFloatMin, /*bSaveAsset=*/false),
			Result);
		TestTrue(TEXT("Setting negative exact float32 max succeeds"), bOk);
		TestTrue(TEXT("Result reports success"), ResultSucceeded(Result));

		float StoredVal = 0.0f;
		TestTrue(TEXT("Float parameter readable after negative exact max set"), ReadStoredFloat(*System, FloatParamName, StoredVal));
		TestEqual(TEXT("Stored float equals -TNumericLimits<float>::Max()"), StoredVal, -TNumericLimits<float>::Max());
		TestTrue(TEXT("Stored float is finite"), FMath::IsFinite(StoredVal));
	}

	// (d) Underflow 1e-100 rounding to 0.0f
	{
		TSharedPtr<FJsonObject> Result;
		const bool bOk = FVFXForgeNiagaraUserParameterOperations::SetUserParameterDefault(
			MakeFloatInput(ObjectPath, FloatParamName, 1e-100, /*bSaveAsset=*/false),
			Result);
		TestTrue(TEXT("Setting underflow 1e-100 succeeds"), bOk);
		TestTrue(TEXT("Result reports success"), ResultSucceeded(Result));

		float StoredVal = -1.0f;
		TestTrue(TEXT("Float parameter readable after underflow set"), ReadStoredFloat(*System, FloatParamName, StoredVal));
		TestEqual(TEXT("Underflow 1e-100 rounds to 0.0f"), StoredVal, 0.0f);
	}

	// (e) Valid AddUserParameter accepts valid boundary value
	const FString ValidAddName = TEXT("ValidAddParam");
	{
		TSharedPtr<FJsonObject> Result;
		const bool bAddOk = FVFXForgeNiagaraUserParameterOperations::AddUserParameter(
			MakeAddFloatInput(ObjectPath, ValidAddName, 75.0, /*bSaveAsset=*/false),
			Result);
		TestTrue(TEXT("Adding float parameter with 75.0 succeeds"), bAddOk);
		TestTrue(TEXT("Add result reports success"), ResultSucceeded(Result));
		TestTrue(TEXT("Valid parameter was added to store"), HasUserParameter(*System, ValidAddName));
		float StoredAdded = 0.0f;
		TestTrue(TEXT("Added parameter readable"), ReadStoredFloat(*System, ValidAddName, StoredAdded));
		TestEqual(TEXT("Added parameter stored default is 75.0f"), StoredAdded, 75.0f);
	}

	TestFalse(
		TEXT("Boundary tests leave no outstanding compilation requests"),
		System->HasOutstandingCompilationRequests(/*bIncludingGPUShaders=*/true));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
