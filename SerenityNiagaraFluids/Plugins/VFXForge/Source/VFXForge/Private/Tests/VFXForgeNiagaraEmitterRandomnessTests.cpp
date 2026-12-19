#if WITH_DEV_AUTOMATION_TESTS

#include "AssetRegistry/AssetRegistryModule.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "NiagaraCommon.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraScript.h"
#include "NiagaraSystem.h"
#include "UObject/UnrealType.h"
#include "VFXForgeNiagaraInspection.h"
#include "VFXForgeNiagaraModuleInputOperations.h"
#include "VFXForgeNiagaraRendererOperations.h"
#include "VFXForgeNiagaraStructureOperations.h"
#include "VFXForgeNiagaraToolset.h"
#include "VFXForgeToolRegistry.h"

namespace
{
const TCHAR* RandomnessToolName = TEXT("set_niagara_emitter_randomness");

bool Succeeded(const TSharedPtr<FJsonObject>& Result)
{
	bool bOk = false;
	return Result.IsValid() && Result->TryGetBoolField(TEXT("success"), bOk) && bOk;
}

FString ErrorCode(const TSharedPtr<FJsonObject>& Result)
{
	FString Code;
	if (Result.IsValid())
	{
		Result->TryGetStringField(TEXT("error_code"), Code);
	}
	return Code;
}

const TSharedPtr<FJsonObject>* FindTool(const TSharedPtr<FJsonObject>& Describe, const FString& Name)
{
	const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
	if (!Describe.IsValid() || !Describe->TryGetArrayField(TEXT("tools"), Tools) || !Tools)
	{
		return nullptr;
	}
	for (const TSharedPtr<FJsonValue>& Value : *Tools)
	{
		const TSharedPtr<FJsonObject>* Tool = nullptr;
		if (Value.IsValid() && Value->TryGetObject(Tool) && Tool && (*Tool)->GetStringField(TEXT("name")) == Name)
		{
			return Tool;
		}
	}
	return nullptr;
}

bool SchemaRequires(const TSharedPtr<FJsonObject>* Entry, const TCHAR* Field)
{
	const TSharedPtr<FJsonObject>* Schema = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Required = nullptr;
	if (!Entry || !(*Entry)->TryGetObjectField(TEXT("input_schema"), Schema) || !Schema
		|| !(*Schema)->TryGetArrayField(TEXT("required"), Required) || !Required)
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

FString SchemaPropType(const TSharedPtr<FJsonObject>* Entry, const TCHAR* Field)
{
	const TSharedPtr<FJsonObject>* Schema = nullptr;
	const TSharedPtr<FJsonObject>* Props = nullptr;
	const TSharedPtr<FJsonObject>* Prop = nullptr;
	if (!Entry || !(*Entry)->TryGetObjectField(TEXT("input_schema"), Schema) || !Schema
		|| !(*Schema)->TryGetObjectField(TEXT("properties"), Props) || !Props
		|| !(*Props)->TryGetObjectField(Field, Prop) || !Prop)
	{
		return FString();
	}
	FString Type;
	(*Prop)->TryGetStringField(TEXT("type"), Type);
	return Type;
}

TSharedRef<FJsonObject> BaseRandomnessRequest(const FString& AssetPath, const FString& EmitterName)
{
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), AssetPath);
	Input->SetStringField(TEXT("emitter_name"), EmitterName);
	return Input;
}

void ReleaseAsset(UObject* Asset)
{
	if (!Asset)
	{
		return;
	}
	if (UPackage* Package = Asset->GetOutermost())
	{
		Package->SetDirtyFlag(false);
	}
	FAssetRegistryModule::AssetDeleted(Asset);
	Asset->ClearFlags(RF_Public | RF_Standalone);
	Asset->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
	Asset->MarkAsGarbage();
}

bool CreateBlankRandomnessStack(
	FAutomationTestBase& Test,
	const FString& Folder,
	const FString& SystemName,
	const FString& EmitterAssetName,
	const FString& HandleName,
	FString& OutSystemPath,
	UNiagaraSystem*& OutSystem,
	UNiagaraEmitter*& OutEmitter)
{
	TSharedRef<FJsonObject> CreateSys = MakeShared<FJsonObject>();
	CreateSys->SetStringField(TEXT("asset_path"), Folder / SystemName);
	CreateSys->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> SysResult;
	if (!FVFXForgeNiagaraStructureOperations::CreateSystem(CreateSys, SysResult) || !Succeeded(SysResult))
	{
		Test.AddError(TEXT("CreateSystem failed."));
		return false;
	}

	TSharedRef<FJsonObject> CreateEmit = MakeShared<FJsonObject>();
	CreateEmit->SetStringField(TEXT("asset_path"), Folder / EmitterAssetName);
	CreateEmit->SetBoolField(TEXT("save_asset"), false);
	CreateEmit->SetBoolField(TEXT("add_default_modules_and_renderer"), false);
	TSharedPtr<FJsonObject> EmitResult;
	if (!FVFXForgeNiagaraStructureOperations::CreateEmitter(CreateEmit, EmitResult) || !Succeeded(EmitResult))
	{
		Test.AddError(TEXT("CreateEmitter failed."));
		return false;
	}

	TSharedRef<FJsonObject> AddEmit = MakeShared<FJsonObject>();
	AddEmit->SetStringField(TEXT("asset_path"), Folder / SystemName);
	AddEmit->SetStringField(TEXT("source_emitter_path"), Folder / EmitterAssetName);
	AddEmit->SetStringField(TEXT("emitter_name"), HandleName);
	AddEmit->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> AddResult;
	if (!FVFXForgeNiagaraStructureOperations::AddEmitter(AddEmit, AddResult) || !Succeeded(AddResult))
	{
		Test.AddError(TEXT("AddEmitter failed."));
		return false;
	}

	OutSystemPath = Folder / SystemName;
	OutSystem = LoadObject<UNiagaraSystem>(nullptr, *OutSystemPath);
	OutEmitter = LoadObject<UNiagaraEmitter>(nullptr, *(Folder / EmitterAssetName));
	return OutSystem && OutEmitter;
}

bool ReadInspectedRandomness(const FString& SystemPath, const FString& EmitterName, bool& OutDeterminism, int32& OutSeed)
{
	TSharedPtr<FJsonObject> Result;
	if (!FVFXForgeNiagaraInspection::Inspect(SystemPath, 32, 200, Result) || !Result.IsValid())
	{
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Emitters = nullptr;
	if (!Result->TryGetArrayField(TEXT("emitters"), Emitters) || !Emitters)
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& EmitterValue : *Emitters)
	{
		const TSharedPtr<FJsonObject>* EmitterObj = nullptr;
		if (EmitterValue.IsValid() && EmitterValue->TryGetObject(EmitterObj) && EmitterObj && *EmitterObj)
		{
			FString Name;
			if ((*EmitterObj)->TryGetStringField(TEXT("name"), Name) && Name == EmitterName)
			{
				double SeedNum = 0.0;
				return (*EmitterObj)->TryGetBoolField(TEXT("determinism"), OutDeterminism)
					&& (*EmitterObj)->TryGetNumberField(TEXT("random_seed"), SeedNum)
					&& (OutSeed = static_cast<int32>(SeedNum), true);
			}
		}
	}
	return false;
}

bool ReadSpawnRateValue(const FString& SystemPath, double& OutValue, const FString& TargetEmitterName)
{
	if (TargetEmitterName.IsEmpty())
	{
		return false;
	}

	TSharedRef<FJsonObject> GetInputs = MakeShared<FJsonObject>();
	GetInputs->SetStringField(TEXT("asset_path"), SystemPath);
	TSharedPtr<FJsonObject> InputsResult;
	FVFXForgeNiagaraToolset ModuleInputToolset;
	FVFXForgeToolRegistry ModuleInputRegistry;
	ModuleInputToolset.RegisterTools(ModuleInputRegistry);
	if (!ModuleInputRegistry.ExecuteTool(TEXT("Niagara"), TEXT("get_niagara_module_inputs"), GetInputs, InputsResult)
		|| !Succeeded(InputsResult))
	{
		return false;
	}

	bool bModulesTruncated = false;
	if (InputsResult->TryGetBoolField(TEXT("modules_truncated"), bModulesTruncated) && bModulesTruncated)
	{
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* Emitters = nullptr;
	if (!InputsResult->TryGetArrayField(TEXT("emitters"), Emitters) || !Emitters)
	{
		return false;
	}

	const TSharedPtr<FJsonObject>* SelectedEmitter = nullptr;
	int32 EmitterMatches = 0;
	for (const TSharedPtr<FJsonValue>& EmitterValue : *Emitters)
	{
		const TSharedPtr<FJsonObject>* Emitter = nullptr;
		if (!EmitterValue.IsValid() || !EmitterValue->TryGetObject(Emitter) || !Emitter || !*Emitter)
		{
			continue;
		}
		FString Name;
		if ((*Emitter)->TryGetStringField(TEXT("name"), Name) && Name.Equals(TargetEmitterName, ESearchCase::CaseSensitive))
		{
			++EmitterMatches;
			SelectedEmitter = Emitter;
		}
	}
	if (EmitterMatches != 1 || !SelectedEmitter || !*SelectedEmitter)
	{
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* Stages = nullptr;
	if (!(*SelectedEmitter)->TryGetArrayField(TEXT("stages"), Stages) || !Stages)
	{
		return false;
	}

	int32 ValueMatches = 0;
	double FoundValue = 0.0;
	for (const TSharedPtr<FJsonValue>& StageValue : *Stages)
	{
		const TSharedPtr<FJsonObject>* Stage = nullptr;
		if (!StageValue.IsValid() || !StageValue->TryGetObject(Stage) || !Stage || !*Stage)
		{
			continue;
		}
		const TArray<TSharedPtr<FJsonValue>>* Modules = nullptr;
		if (!(*Stage)->TryGetArrayField(TEXT("modules"), Modules) || !Modules)
		{
			continue;
		}
		for (const TSharedPtr<FJsonValue>& ModuleValue : *Modules)
		{
			const TSharedPtr<FJsonObject>* Module = nullptr;
			if (!ModuleValue.IsValid() || !ModuleValue->TryGetObject(Module) || !Module || !*Module)
			{
				continue;
			}
			FString FunctionName;
			if (!(*Module)->TryGetStringField(TEXT("function_name"), FunctionName) || FunctionName != TEXT("SpawnRate"))
			{
				continue;
			}
			bool bInputsTruncated = false;
			if ((*Module)->TryGetBoolField(TEXT("inputs_truncated"), bInputsTruncated) && bInputsTruncated)
			{
				return false;
			}
			const TArray<TSharedPtr<FJsonValue>>* Inputs = nullptr;
			if (!(*Module)->TryGetArrayField(TEXT("inputs"), Inputs) || !Inputs)
			{
				continue;
			}
			for (const TSharedPtr<FJsonValue>& InputValue : *Inputs)
			{
				const TSharedPtr<FJsonObject>* Input = nullptr;
				if (!InputValue.IsValid() || !InputValue->TryGetObject(Input) || !Input || !*Input)
				{
					continue;
				}
				FString InputName;
				if (!(*Input)->TryGetStringField(TEXT("name"), InputName) || InputName != TEXT("Module.SpawnRate"))
				{
					continue;
				}
				double NumericValue = 0.0;
				if (!(*Input)->TryGetNumberField(TEXT("value"), NumericValue))
				{
					return false;
				}
				FoundValue = NumericValue;
				++ValueMatches;
			}
		}
	}
	if (ValueMatches != 1)
	{
		return false;
	}
	OutValue = FoundValue;
	return true;
}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraEmitterRandomnessSchemaTest,
	"VFXForge.Niagara.EmitterRandomnessSchema",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraEmitterRandomnessSchemaTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FVFXForgeNiagaraToolset Toolset;
	FVFXForgeToolRegistry Registry;
	Toolset.RegisterTools(Registry);

	const TSharedPtr<FJsonObject> Describe = Registry.DescribeToolset(TEXT("Niagara"));
	TestTrue(TEXT("describe_toolset Niagara succeeds"), Succeeded(Describe));
	const TSharedPtr<FJsonObject>* ToolEntry = FindTool(Describe, RandomnessToolName);
	TestNotNull(TEXT("set_niagara_emitter_randomness is registered in Niagara toolset"), ToolEntry);
	if (!ToolEntry)
	{
		return false;
	}

	// Schema assertions
	TestEqual(TEXT("asset_path declared string property"), SchemaPropType(ToolEntry, TEXT("asset_path")), FString(TEXT("string")));
	TestEqual(TEXT("system_path declared string property (legacy alias)"), SchemaPropType(ToolEntry, TEXT("system_path")), FString(TEXT("string")));
	TestEqual(TEXT("emitter_name is string"), SchemaPropType(ToolEntry, TEXT("emitter_name")), FString(TEXT("string")));
	TestEqual(TEXT("determinism is boolean"), SchemaPropType(ToolEntry, TEXT("determinism")), FString(TEXT("boolean")));
	TestEqual(TEXT("random_seed is number"), SchemaPropType(ToolEntry, TEXT("random_seed")), FString(TEXT("number")));
	TestEqual(TEXT("save_asset is boolean"), SchemaPropType(ToolEntry, TEXT("save_asset")), FString(TEXT("boolean")));

	TestFalse(TEXT("asset_path excluded from required array due to alias mechanism"), SchemaRequires(ToolEntry, TEXT("asset_path")));
	TestFalse(TEXT("system_path excluded from required array due to alias mechanism"), SchemaRequires(ToolEntry, TEXT("system_path")));
	TestTrue(TEXT("emitter_name is required by schema"), SchemaRequires(ToolEntry, TEXT("emitter_name")));
	TestFalse(TEXT("determinism is optional in schema"), SchemaRequires(ToolEntry, TEXT("determinism")));
	TestFalse(TEXT("random_seed is optional in schema"), SchemaRequires(ToolEntry, TEXT("random_seed")));
	TestFalse(TEXT("save_asset is optional in schema"), SchemaRequires(ToolEntry, TEXT("save_asset")));

	TSharedPtr<FJsonObject> Result;

	// 1. Missing both paths
	TSharedRef<FJsonObject> MissingBothPaths = MakeShared<FJsonObject>();
	MissingBothPaths->SetStringField(TEXT("emitter_name"), TEXT("Emitter"));
	MissingBothPaths->SetBoolField(TEXT("determinism"), true);
	TestFalse(TEXT("missing both paths is refused"), Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, MissingBothPaths, Result));
	TestEqual(TEXT("missing both paths code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	// 2. Conflicting paths
	TSharedRef<FJsonObject> ConflictingPaths = MakeShared<FJsonObject>();
	ConflictingPaths->SetStringField(TEXT("asset_path"), TEXT("/Game/VFXForge/Tests/PathA.PathA"));
	ConflictingPaths->SetStringField(TEXT("system_path"), TEXT("/Game/VFXForge/Tests/PathB.PathB"));
	ConflictingPaths->SetStringField(TEXT("emitter_name"), TEXT("Emitter"));
	ConflictingPaths->SetBoolField(TEXT("determinism"), true);
	TestFalse(TEXT("conflicting paths is refused"), Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, ConflictingPaths, Result));
	TestEqual(TEXT("conflicting paths code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	// 3. Canonical nonexistent asset_path
	TSharedRef<FJsonObject> NonExistentCanonical = BaseRandomnessRequest(TEXT("/Game/VFXForge/Tests/DoesNotExist.DoesNotExist"), TEXT("Emitter"));
	NonExistentCanonical->SetBoolField(TEXT("determinism"), true);
	TestFalse(TEXT("canonical nonexistent asset_path is refused"), Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, NonExistentCanonical, Result));
	TestEqual(TEXT("canonical nonexistent code"), ErrorCode(Result), FString(TEXT("ASSET_NOT_FOUND")));

	// 4. Legacy alias-only nonexistent system_path
	TSharedRef<FJsonObject> NonExistentAliasOnly = MakeShared<FJsonObject>();
	NonExistentAliasOnly->SetStringField(TEXT("system_path"), TEXT("/Game/VFXForge/Tests/DoesNotExistAlias.DoesNotExistAlias"));
	NonExistentAliasOnly->SetStringField(TEXT("emitter_name"), TEXT("Emitter"));
	NonExistentAliasOnly->SetBoolField(TEXT("determinism"), true);
	TestFalse(TEXT("alias-only nonexistent system_path is normalized and refused"), Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, NonExistentAliasOnly, Result));
	TestEqual(TEXT("alias-only nonexistent code"), ErrorCode(Result), FString(TEXT("ASSET_NOT_FOUND")));

	// 5. Missing both determinism and random_seed
	TSharedRef<FJsonObject> MissingBothFields = BaseRandomnessRequest(TEXT("/Game/VFXForge/Tests/DoesNotExist.DoesNotExist"), TEXT("Emitter"));
	TestFalse(TEXT("missing both determinism and random_seed is refused"), Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, MissingBothFields, Result));
	TestEqual(TEXT("missing both fields code"), ErrorCode(Result), FString(TEXT("AT_LEAST_ONE_FIELD_REQUIRED")));

	// 6. Null determinism
	TSharedRef<FJsonObject> NullDeterminism = BaseRandomnessRequest(TEXT("/Game/VFXForge/Tests/DoesNotExist.DoesNotExist"), TEXT("Emitter"));
	NullDeterminism->SetField(TEXT("determinism"), MakeShared<FJsonValueNull>());
	TestFalse(TEXT("null determinism is refused"), Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, NullDeterminism, Result));
	TestEqual(TEXT("null determinism code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	// 7. Null random_seed
	TSharedRef<FJsonObject> NullSeed = BaseRandomnessRequest(TEXT("/Game/VFXForge/Tests/DoesNotExist.DoesNotExist"), TEXT("Emitter"));
	NullSeed->SetField(TEXT("random_seed"), MakeShared<FJsonValueNull>());
	TestFalse(TEXT("null random_seed is refused"), Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, NullSeed, Result));
	TestEqual(TEXT("null random_seed code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	// 8. Numeric determinism
	TSharedRef<FJsonObject> NumericDeterminism = BaseRandomnessRequest(TEXT("/Game/VFXForge/Tests/DoesNotExist.DoesNotExist"), TEXT("Emitter"));
	NumericDeterminism->SetNumberField(TEXT("determinism"), 1.0);
	TestFalse(TEXT("numeric determinism is refused"), Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, NumericDeterminism, Result));
	TestEqual(TEXT("numeric determinism code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	// 9. String determinism
	TSharedRef<FJsonObject> StringDeterminism = BaseRandomnessRequest(TEXT("/Game/VFXForge/Tests/DoesNotExist.DoesNotExist"), TEXT("Emitter"));
	StringDeterminism->SetStringField(TEXT("determinism"), TEXT("true"));
	TestFalse(TEXT("string determinism is refused"), Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, StringDeterminism, Result));
	TestEqual(TEXT("string determinism code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	// 10. String random_seed
	TSharedRef<FJsonObject> StringSeed = BaseRandomnessRequest(TEXT("/Game/VFXForge/Tests/DoesNotExist.DoesNotExist"), TEXT("Emitter"));
	StringSeed->SetStringField(TEXT("random_seed"), TEXT("12345"));
	TestFalse(TEXT("string random_seed is refused"), Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, StringSeed, Result));
	TestEqual(TEXT("string random_seed code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	// 11. Boolean random_seed
	TSharedRef<FJsonObject> BoolSeed = BaseRandomnessRequest(TEXT("/Game/VFXForge/Tests/DoesNotExist.DoesNotExist"), TEXT("Emitter"));
	BoolSeed->SetBoolField(TEXT("random_seed"), true);
	TestFalse(TEXT("boolean random_seed is refused"), Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, BoolSeed, Result));
	TestEqual(TEXT("boolean random_seed code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	// 12. Fractional random_seed
	TSharedRef<FJsonObject> FractionalSeed = BaseRandomnessRequest(TEXT("/Game/VFXForge/Tests/DoesNotExist.DoesNotExist"), TEXT("Emitter"));
	FractionalSeed->SetNumberField(TEXT("random_seed"), 123.45);
	TestFalse(TEXT("fractional random_seed is refused"), Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, FractionalSeed, Result));
	TestEqual(TEXT("fractional random_seed code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	// 13. Out of bounds random_seed > MAX_int32
	TSharedRef<FJsonObject> TooLargeSeed = BaseRandomnessRequest(TEXT("/Game/VFXForge/Tests/DoesNotExist.DoesNotExist"), TEXT("Emitter"));
	TooLargeSeed->SetNumberField(TEXT("random_seed"), 2147483648.0);
	TestFalse(TEXT("out-of-bounds > MAX_int32 random_seed is refused"), Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, TooLargeSeed, Result));
	TestEqual(TEXT("too large seed code"), ErrorCode(Result), FString(TEXT("OUT_OF_BOUNDS")));

	// 14. Out of bounds random_seed < MIN_int32
	TSharedRef<FJsonObject> TooSmallSeed = BaseRandomnessRequest(TEXT("/Game/VFXForge/Tests/DoesNotExist.DoesNotExist"), TEXT("Emitter"));
	TooSmallSeed->SetNumberField(TEXT("random_seed"), -2147483649.0);
	TestFalse(TEXT("out-of-bounds < MIN_int32 random_seed is refused"), Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, TooSmallSeed, Result));
	TestEqual(TEXT("too small seed code"), ErrorCode(Result), FString(TEXT("OUT_OF_BOUNDS")));

	// 15. Numeric save_asset
	TSharedRef<FJsonObject> NumericSaveAsset = BaseRandomnessRequest(TEXT("/Game/VFXForge/Tests/DoesNotExist.DoesNotExist"), TEXT("Emitter"));
	NumericSaveAsset->SetBoolField(TEXT("determinism"), true);
	NumericSaveAsset->SetNumberField(TEXT("save_asset"), 1.0);
	TestFalse(TEXT("numeric save_asset is refused"), Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, NumericSaveAsset, Result));
	TestEqual(TEXT("numeric save_asset code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	// 16. Non-project asset path
	TSharedRef<FJsonObject> NonProject = BaseRandomnessRequest(TEXT("/Engine/VFXForge/Tests/EngineSystem.EngineSystem"), TEXT("Emitter"));
	NonProject->SetBoolField(TEXT("determinism"), true);
	TestFalse(TEXT("non-project asset is refused"), Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, NonProject, Result));
	TestEqual(TEXT("non-project asset code"), ErrorCode(Result), FString(TEXT("TARGET_NOT_PROJECT_ASSET")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraEmitterRandomnessExecutionTest,
	"VFXForge.Niagara.EmitterRandomnessExecution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraEmitterRandomnessExecutionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const FString Folder = FString::Printf(TEXT("/Game/VFXForge/Tests/Randomness_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	FString SystemPath;
	UNiagaraSystem* System = nullptr;
	UNiagaraEmitter* Emitter = nullptr;
	if (!CreateBlankRandomnessStack(*this, Folder, TEXT("NS_Randomness"), TEXT("NE_Randomness"), TEXT("RandomnessEmitter"), SystemPath, System, Emitter))
	{
		return false;
	}

	const TCHAR* Modules[][2] = {
		{ TEXT("EmitterUpdate"), TEXT("/Niagara/Modules/Emitter/EmitterState.EmitterState") },
		{ TEXT("EmitterUpdate"), TEXT("/Niagara/Modules/Emitter/SpawnRate.SpawnRate") },
		{ TEXT("ParticleSpawn"), TEXT("/Niagara/Modules/Spawn/Initialization/V2/InitializeParticle.InitializeParticle") },
		{ TEXT("ParticleUpdate"), TEXT("/Niagara/Modules/Update/Lifetime/ParticleState.ParticleState") },
	};
	for (const TCHAR* const* Module : Modules)
	{
		TSharedRef<FJsonObject> Add = MakeShared<FJsonObject>();
		Add->SetStringField(TEXT("asset_path"), SystemPath);
		Add->SetStringField(TEXT("emitter_name"), TEXT("RandomnessEmitter"));
		Add->SetStringField(TEXT("stage"), Module[0]);
		Add->SetStringField(TEXT("module_script_path"), Module[1]);
		Add->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> AddResult;
		if (!FVFXForgeNiagaraStructureOperations::AddModule(Add, AddResult) || !Succeeded(AddResult))
		{
			AddError(FString::Printf(TEXT("AddModule failed for %s"), Module[1]));
			ReleaseAsset(System);
			ReleaseAsset(Emitter);
			return false;
		}
	}

	TSharedRef<FJsonObject> Renderer = MakeShared<FJsonObject>();
	Renderer->SetStringField(TEXT("asset_path"), SystemPath);
	Renderer->SetStringField(TEXT("emitter_name"), TEXT("RandomnessEmitter"));
	Renderer->SetStringField(TEXT("renderer_type"), TEXT("sprite"));
	Renderer->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> RendererResult;
	if (!FVFXForgeNiagaraRendererOperations::AddRenderer(Renderer, RendererResult) || !Succeeded(RendererResult))
	{
		AddError(TEXT("AddRenderer failed."));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}

	TSharedRef<FJsonObject> Spawn = MakeShared<FJsonObject>();
	Spawn->SetStringField(TEXT("asset_path"), SystemPath);
	Spawn->SetStringField(TEXT("emitter_name"), TEXT("RandomnessEmitter"));
	Spawn->SetStringField(TEXT("stage"), TEXT("EmitterUpdate"));
	Spawn->SetStringField(TEXT("module_name"), TEXT("SpawnRate"));
	Spawn->SetStringField(TEXT("input_name"), TEXT("Module.SpawnRate"));
	Spawn->SetStringField(TEXT("input_type"), TEXT("float"));
	Spawn->SetNumberField(TEXT("value"), 17.5);
	Spawn->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> SpawnResult;
	if (!FVFXForgeNiagaraModuleInputOperations::SetModuleInput(Spawn, SpawnResult) || !Succeeded(SpawnResult))
	{
		AddError(TEXT("SpawnRate authoring failed."));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}

	FVFXForgeNiagaraToolset Toolset;
	FVFXForgeToolRegistry Registry;
	Toolset.RegisterTools(Registry);

	System->EnsureFullyLoaded();
	System->RequestCompile(false, nullptr, nullptr);
	System->WaitForCompilationComplete(false, false);

	const FVersionedNiagaraEmitterData* InitialData = System->GetEmitterHandles()[0].GetEmitterData();
	if (!InitialData || !System->IsReadyToRun())
	{
		AddError(TEXT("Authored CPU fixture is not ready to run after initial compile."));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}

	TSharedPtr<FJsonObject> Result;

	// Unknown emitter guard
	TSharedRef<FJsonObject> GhostReq = BaseRandomnessRequest(SystemPath, TEXT("GhostEmitter"));
	GhostReq->SetBoolField(TEXT("determinism"), true);
	TestFalse(TEXT("unknown emitter is refused"), Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, GhostReq, Result));
	TestEqual(TEXT("unknown emitter error code"), ErrorCode(Result), FString(TEXT("EMITTER_NOT_FOUND")));

	// Stateless refusal via native SetEmitterMode API
	System->GetEmitterHandles()[0].SetEmitterMode(*System, ENiagaraEmitterMode::Stateless);
	TSharedRef<FJsonObject> StatelessReq = BaseRandomnessRequest(SystemPath, TEXT("RandomnessEmitter"));
	StatelessReq->SetBoolField(TEXT("determinism"), true);
	TestFalse(TEXT("stateless emitter is refused"), Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, StatelessReq, Result));
	TestEqual(TEXT("stateless emitter error code"), ErrorCode(Result), FString(TEXT("STATELESS_EMITTER_UNSUPPORTED")));

	// Restore mode to Standard: retains stateless pointer
	System->GetEmitterHandles()[0].SetEmitterMode(*System, ENiagaraEmitterMode::Standard);
	System->EnsureFullyLoaded();
	System->RequestCompile(false, nullptr, nullptr);
	System->WaitForCompilationComplete(false, false);

	TestEqual(TEXT("emitter mode restored to Standard"), System->GetEmitterHandles()[0].GetEmitterMode(), ENiagaraEmitterMode::Standard);
	TestNotNull(TEXT("stateless emitter pointer retained after mode restore"), System->GetEmitterHandles()[0].GetStatelessEmitter());

	// Snapshot baseline settings before any mutation
	const FVersionedNiagaraEmitterData* ActiveData = System->GetEmitterHandles()[0].GetEmitterData();
	if (!ActiveData)
	{
		AddError(TEXT("Active emitter data missing after mode restore."));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}
	TestFalse(TEXT("baseline determinism is false"), ActiveData->bDeterminism);
	TestEqual(TEXT("baseline random_seed is 0"), ActiveData->RandomSeed, 0);

	const bool BaselineLocalSpace = ActiveData->bLocalSpace;
	const ENiagaraSimTarget BaselineSimTarget = ActiveData->SimTarget;
	const ENiagaraEmitterCalculateBoundMode BaselineBoundsMode = ActiveData->CalculateBoundsMode;
	const FBox BaselineEmitterBounds = ActiveData->FixedBounds;
	const bool bBaselineSystemFixed = System->bFixedBounds;
	const FBox BaselineSystemBounds = System->GetFixedBounds();

	auto GetRendererIdentities = [](const FVersionedNiagaraEmitterData* Data) -> TArray<FString>
	{
		TArray<FString> Identities;
		if (Data)
		{
			for (const UNiagaraRendererProperties* RendererProp : Data->GetRenderers())
			{
				if (RendererProp)
				{
					Identities.Add(FString::Printf(TEXT("%s::%s"), *RendererProp->GetClass()->GetPathName(), *RendererProp->GetName()));
				}
			}
		}
		return Identities;
	};
	const TArray<FString> BaselineRendererIdentities = GetRendererIdentities(ActiveData);

	// Snapshot parent standalone emitter baseline
	UPackage* ParentPackage = Emitter ? Emitter->GetOutermost() : nullptr;
	if (ParentPackage)
	{
		ParentPackage->SetDirtyFlag(false);
	}
	const FVersionedNiagaraEmitterData* ParentInitialData = Emitter ? Emitter->GetLatestEmitterData() : nullptr;
	const bool BaselineParentDeterminism = ParentInitialData ? ParentInitialData->bDeterminism : false;
	const int32 BaselineParentSeed = ParentInitialData ? ParentInitialData->RandomSeed : 0;
	const bool bBaselineParentDirty = ParentPackage ? ParentPackage->IsDirty() : false;

	// Establish clean package baseline
	System->GetOutermost()->SetDirtyFlag(false);

	// No-op save refusal: determinism=false, random_seed=0, save_asset=true must be refused
	TSharedRef<FJsonObject> NoOpSaveRefusedReq = BaseRandomnessRequest(SystemPath, TEXT("RandomnessEmitter"));
	NoOpSaveRefusedReq->SetBoolField(TEXT("determinism"), false);
	NoOpSaveRefusedReq->SetNumberField(TEXT("random_seed"), 0);
	NoOpSaveRefusedReq->SetBoolField(TEXT("save_asset"), true);
	TestFalse(TEXT("no-op save_asset is refused"), Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, NoOpSaveRefusedReq, Result));
	TestEqual(TEXT("no-op save_asset error code"), ErrorCode(Result), FString(TEXT("NO_OP_SAVE_REFUSED")));

	// No-op clean success: determinism=false, random_seed=0, save_asset=false
	TSharedRef<FJsonObject> NoOpCleanReq = BaseRandomnessRequest(SystemPath, TEXT("RandomnessEmitter"));
	NoOpCleanReq->SetBoolField(TEXT("determinism"), false);
	NoOpCleanReq->SetNumberField(TEXT("random_seed"), 0);
	NoOpCleanReq->SetBoolField(TEXT("save_asset"), false);
	TestTrue(TEXT("no-op clean call succeeds"), Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, NoOpCleanReq, Result));
	bool bNoOp = false;
	TestTrue(TEXT("no-op clean reports no_op true"), Result.IsValid() && Result->TryGetBoolField(TEXT("no_op"), bNoOp) && bNoOp);
	TestFalse(TEXT("no-op clean leaves package clean"), System->GetOutermost()->IsDirty());

	// Preexisting dirty preservation on no-op
	System->GetOutermost()->SetDirtyFlag(true);
	TestTrue(TEXT("preexisting dirty no-op call succeeds"), Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, NoOpCleanReq, Result));
	TestTrue(TEXT("preexisting dirty is preserved on no-op"), System->GetOutermost()->IsDirty());
	System->GetOutermost()->SetDirtyFlag(false);

	UNiagaraScript* SpawnScript = System->GetSystemSpawnScript();
	UNiagaraScript* UpdateScript = System->GetSystemUpdateScript();
	if (!SpawnScript || !UpdateScript
		|| SpawnScript->GetLastCompileStatus() != ENiagaraScriptCompileStatus::NCS_UpToDate
		|| UpdateScript->GetLastCompileStatus() != ENiagaraScriptCompileStatus::NCS_UpToDate
		|| System->HasOutstandingCompilationRequests(false))
	{
		AddError(TEXT("CPU fixture scripts are not NCS_UpToDate before seed-only health checks."));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}
	bool bReportedHealthyNoOp = false;
	bool bSeedNotified = true;
	TestTrue(TEXT("healthy no-op reports compile_healthy from current scripts"), Result->TryGetBoolField(TEXT("compile_healthy"), bReportedHealthyNoOp) && bReportedHealthyNoOp);
	TestTrue(TEXT("healthy no-op does not claim seed notification"), Result->TryGetBoolField(TEXT("native_seed_notification"), bSeedNotified) && !bSeedNotified);

	SpawnScript->InvalidateCompileResults(TEXT("randomness seed-only baseline refusal"));
	TestFalse(TEXT("invalidated baseline is not an outstanding compile"), System->HasOutstandingCompilationRequests(false));
	TestTrue(TEXT("unhealthy no-op still succeeds"), Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, NoOpCleanReq, Result));
	TestTrue(TEXT("unhealthy no-op reports no_op"), Result.IsValid() && Result->TryGetBoolField(TEXT("no_op"), bNoOp) && bNoOp);
	bReportedHealthyNoOp = true;
	TestTrue(TEXT("unhealthy no-op reports compile_healthy false"), Result->TryGetBoolField(TEXT("compile_healthy"), bReportedHealthyNoOp) && !bReportedHealthyNoOp);
	bSeedNotified = true;
	TestTrue(TEXT("unhealthy no-op does not claim seed notification"), Result->TryGetBoolField(TEXT("native_seed_notification"), bSeedNotified) && !bSeedNotified);
	TestEqual(TEXT("unhealthy no-op leaves random_seed at 0"), System->GetEmitterHandles()[0].GetEmitterData()->RandomSeed, 0);

	TSharedRef<FJsonObject> UnhealthySeedReq = BaseRandomnessRequest(SystemPath, TEXT("RandomnessEmitter"));
	UnhealthySeedReq->SetNumberField(TEXT("random_seed"), 42);
	UnhealthySeedReq->SetBoolField(TEXT("save_asset"), false);
	TestFalse(TEXT("seed-only change refuses an unhealthy baseline"), Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, UnhealthySeedReq, Result));
	TestEqual(TEXT("unhealthy seed-only code"), ErrorCode(Result), FString(TEXT("BASELINE_COMPILE_UNHEALTHY")));
	bSeedNotified = true;
	TestTrue(TEXT("unhealthy refusal does not claim seed notification"), Result.IsValid() && Result->TryGetBoolField(TEXT("native_seed_notification"), bSeedNotified) && !bSeedNotified);
	TestEqual(TEXT("unhealthy refusal leaves random_seed at 0"), System->GetEmitterHandles()[0].GetEmitterData()->RandomSeed, 0);

	System->RequestCompile(false, nullptr, nullptr);
	if (!System->HasOutstandingCompilationRequests(false))
	{
		System->WaitForCompilationComplete(false, false);
		AddError(TEXT("COMPILE_PENDING was not observable after RequestCompile; seed-only pending refusal was not exercised."));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}
	TSharedRef<FJsonObject> PendingSeedReq = BaseRandomnessRequest(SystemPath, TEXT("RandomnessEmitter"));
	PendingSeedReq->SetNumberField(TEXT("random_seed"), 77);
	PendingSeedReq->SetBoolField(TEXT("save_asset"), false);
	TestFalse(TEXT("seed-only change refuses a pending compile"), Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, PendingSeedReq, Result));
	TestEqual(TEXT("pending seed-only code"), ErrorCode(Result), FString(TEXT("COMPILE_PENDING")));
	bSeedNotified = true;
	TestTrue(TEXT("pending refusal does not claim seed notification"), Result.IsValid() && Result->TryGetBoolField(TEXT("native_seed_notification"), bSeedNotified) && !bSeedNotified);
	TestEqual(TEXT("pending refusal leaves random_seed at 0"), System->GetEmitterHandles()[0].GetEmitterData()->RandomSeed, 0);
	System->WaitForCompilationComplete(false, false);
	if (SpawnScript->GetLastCompileStatus() != ENiagaraScriptCompileStatus::NCS_UpToDate
		|| UpdateScript->GetLastCompileStatus() != ENiagaraScriptCompileStatus::NCS_UpToDate
		|| System->HasOutstandingCompilationRequests(false))
	{
		AddError(TEXT("Fixture did not return to NCS_UpToDate after the pending refusal. Later seed checks were not run."));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}

	// Mutation 1: Set determinism=true only (omitted random_seed must preserve current 0)
	TSharedRef<FJsonObject> DetOnlyReq = BaseRandomnessRequest(SystemPath, TEXT("RandomnessEmitter"));
	DetOnlyReq->SetBoolField(TEXT("determinism"), true);
	DetOnlyReq->SetBoolField(TEXT("save_asset"), false);
	if (!Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, DetOnlyReq, Result) || !Succeeded(Result))
	{
		AddError(FString::Printf(TEXT("Failed setting determinism true: %s"), *ErrorCode(Result)));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}

	bool bReportedDet = false;
	double ReportedSeed = -1.0;
	bool bReportedNoOp = true;
	bool bReportedHealthy = false;
	TestTrue(TEXT("result reports determinism true"), Result->TryGetBoolField(TEXT("determinism"), bReportedDet) && bReportedDet);
	TestTrue(TEXT("result reports random_seed preserved at 0"), Result->TryGetNumberField(TEXT("random_seed"), ReportedSeed) && ReportedSeed == 0.0);
	TestTrue(TEXT("result reports no_op false"), Result->TryGetBoolField(TEXT("no_op"), bReportedNoOp) && !bReportedNoOp);
	TestTrue(TEXT("result reports compile_healthy true"), Result->TryGetBoolField(TEXT("compile_healthy"), bReportedHealthy) && bReportedHealthy);
	bSeedNotified = true;
	TestTrue(TEXT("determinism change does not claim seed notification"), Result->TryGetBoolField(TEXT("native_seed_notification"), bSeedNotified) && !bSeedNotified);

	const FVersionedNiagaraEmitterData* DataAfterDet = System->GetEmitterHandles()[0].GetEmitterData();
	TestNotNull(TEXT("DataAfterDet valid"), DataAfterDet);
	if (DataAfterDet)
	{
		TestTrue(TEXT("native bDeterminism is true"), DataAfterDet->bDeterminism);
		TestEqual(TEXT("native RandomSeed is preserved at 0"), DataAfterDet->RandomSeed, 0);
	}

	bool bInspectedDet = false;
	int32 InspectedSeed = -1;
	TestTrue(TEXT("inspection reads determinism true and seed 0"), ReadInspectedRandomness(SystemPath, TEXT("RandomnessEmitter"), bInspectedDet, InspectedSeed) && bInspectedDet && InspectedSeed == 0);

	struct FScriptCompileState
	{
		const UNiagaraScript* Script = nullptr;
		FString Path;
		ENiagaraScriptCompileStatus Status = ENiagaraScriptCompileStatus::NCS_Unknown;
	};
	auto CaptureScriptState = [&]() -> TArray<FScriptCompileState>
	{
		TArray<FScriptCompileState> States;
		auto AddScript = [&](const UNiagaraScript* Script)
		{
			if (!Script)
			{
				return;
			}
			FScriptCompileState State;
			State.Script = Script;
			State.Path = Script->GetPathName();
			State.Status = Script->GetLastCompileStatus();
			States.Add(State);
		};
		AddScript(System->GetSystemSpawnScript());
		AddScript(System->GetSystemUpdateScript());
		if (const FVersionedNiagaraEmitterData* Data = System->GetEmitterHandles()[0].GetEmitterData())
		{
			TArray<UNiagaraScript*> Scripts;
			Data->GetScripts(Scripts, true, false);
			for (const UNiagaraScript* Script : Scripts)
			{
				AddScript(Script);
			}
		}
		return States;
	};
	const TArray<FScriptCompileState> ScriptsBeforeSeed = CaptureScriptState();
	TestTrue(TEXT("compiled scripts exist before seed-only change"), ScriptsBeforeSeed.Num() >= 2);
	for (const FScriptCompileState& State : ScriptsBeforeSeed)
	{
		TestEqual(TEXT("script is NCS_UpToDate before seed-only change"), State.Status, ENiagaraScriptCompileStatus::NCS_UpToDate);
	}

	// Mutation 2: Set random_seed=12345 only (omitted determinism must preserve current true)
	TSharedRef<FJsonObject> SeedOnlyReq = BaseRandomnessRequest(SystemPath, TEXT("RandomnessEmitter"));
	SeedOnlyReq->SetNumberField(TEXT("random_seed"), 12345);
	SeedOnlyReq->SetBoolField(TEXT("save_asset"), false);
	if (!Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, SeedOnlyReq, Result) || !Succeeded(Result))
	{
		AddError(FString::Printf(TEXT("Failed setting random_seed 12345: %s"), *ErrorCode(Result)));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}

	TestTrue(TEXT("result reports determinism preserved as true"), Result->TryGetBoolField(TEXT("determinism"), bReportedDet) && bReportedDet);
	TestTrue(TEXT("result reports random_seed 12345"), Result->TryGetNumberField(TEXT("random_seed"), ReportedSeed) && ReportedSeed == 12345.0);
	TestTrue(TEXT("result reports compile_healthy true on seed-only"), Result->TryGetBoolField(TEXT("compile_healthy"), bReportedHealthy) && bReportedHealthy);
	bSeedNotified = false;
	TestTrue(TEXT("seed-only change reports native seed notification"), Result->TryGetBoolField(TEXT("native_seed_notification"), bSeedNotified) && bSeedNotified);
	const TArray<FScriptCompileState> ScriptsAfterSeed = CaptureScriptState();
	TestEqual(TEXT("seed-only change preserves compiled script count"), ScriptsAfterSeed.Num(), ScriptsBeforeSeed.Num());
	for (int32 ScriptIndex = 0; ScriptIndex < ScriptsBeforeSeed.Num() && ScriptIndex < ScriptsAfterSeed.Num(); ++ScriptIndex)
	{
		TestEqual(TEXT("seed-only change preserves script object"), ScriptsAfterSeed[ScriptIndex].Script, ScriptsBeforeSeed[ScriptIndex].Script);
		TestEqual(TEXT("seed-only change preserves script path"), ScriptsAfterSeed[ScriptIndex].Path, ScriptsBeforeSeed[ScriptIndex].Path);
		TestEqual(TEXT("seed-only change preserves NCS_UpToDate"), ScriptsAfterSeed[ScriptIndex].Status, ENiagaraScriptCompileStatus::NCS_UpToDate);
	}

	const FVersionedNiagaraEmitterData* DataAfterSeed = System->GetEmitterHandles()[0].GetEmitterData();
	TestNotNull(TEXT("DataAfterSeed valid"), DataAfterSeed);
	if (DataAfterSeed)
	{
		TestTrue(TEXT("native bDeterminism preserved as true"), DataAfterSeed->bDeterminism);
		TestEqual(TEXT("native RandomSeed is 12345"), DataAfterSeed->RandomSeed, 12345);
	}
	TestTrue(TEXT("inspection reads determinism true and seed 12345"), ReadInspectedRandomness(SystemPath, TEXT("RandomnessEmitter"), bInspectedDet, InspectedSeed) && bInspectedDet && InspectedSeed == 12345);

	// Mutation 3: Atomic update of both fields (determinism=false, random_seed=-9999)
	TSharedRef<FJsonObject> BothReq = BaseRandomnessRequest(SystemPath, TEXT("RandomnessEmitter"));
	BothReq->SetBoolField(TEXT("determinism"), false);
	BothReq->SetNumberField(TEXT("random_seed"), -9999);
	BothReq->SetBoolField(TEXT("save_asset"), false);
	if (!Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, BothReq, Result) || !Succeeded(Result))
	{
		AddError(FString::Printf(TEXT("Failed atomic both update: %s"), *ErrorCode(Result)));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}

	TestTrue(TEXT("result reports determinism false"), Result->TryGetBoolField(TEXT("determinism"), bReportedDet) && !bReportedDet);
	TestTrue(TEXT("result reports random_seed -9999"), Result->TryGetNumberField(TEXT("random_seed"), ReportedSeed) && ReportedSeed == -9999.0);
	bSeedNotified = true;
	TestTrue(TEXT("determinism-and-seed change does not claim seed notification"), Result->TryGetBoolField(TEXT("native_seed_notification"), bSeedNotified) && !bSeedNotified);

	const FVersionedNiagaraEmitterData* DataAfterBoth = System->GetEmitterHandles()[0].GetEmitterData();
	TestNotNull(TEXT("DataAfterBoth valid"), DataAfterBoth);
	if (DataAfterBoth)
	{
		TestFalse(TEXT("native bDeterminism is false"), DataAfterBoth->bDeterminism);
		TestEqual(TEXT("native RandomSeed is -9999"), DataAfterBoth->RandomSeed, -9999);
	}
	TestTrue(TEXT("inspection reads determinism false and seed -9999"), ReadInspectedRandomness(SystemPath, TEXT("RandomnessEmitter"), bInspectedDet, InspectedSeed) && !bInspectedDet && InspectedSeed == -9999);

	// Mutation 4: Mathematical integral number format (1.0)
	TSharedRef<FJsonObject> IntegralFloatReq = BaseRandomnessRequest(SystemPath, TEXT("RandomnessEmitter"));
	IntegralFloatReq->SetNumberField(TEXT("random_seed"), 1.0);
	IntegralFloatReq->SetBoolField(TEXT("save_asset"), false);
	TestTrue(TEXT("integral float format 1.0 accepted"), Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, IntegralFloatReq, Result));
	TestTrue(TEXT("integral float result reports 1"), Result->TryGetNumberField(TEXT("random_seed"), ReportedSeed) && ReportedSeed == 1.0);

	// Mutation 5: Exact boundary values (MAX_int32 and MIN_int32)
	TSharedRef<FJsonObject> MaxSeedReq = BaseRandomnessRequest(SystemPath, TEXT("RandomnessEmitter"));
	MaxSeedReq->SetNumberField(TEXT("random_seed"), 2147483647.0);
	MaxSeedReq->SetBoolField(TEXT("save_asset"), false);
	TestTrue(TEXT("MAX_int32 seed accepted"), Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, MaxSeedReq, Result));
	TestTrue(TEXT("result reports MAX_int32"), Result->TryGetNumberField(TEXT("random_seed"), ReportedSeed) && ReportedSeed == 2147483647.0);

	TSharedRef<FJsonObject> MinSeedReq = BaseRandomnessRequest(SystemPath, TEXT("RandomnessEmitter"));
	MinSeedReq->SetNumberField(TEXT("random_seed"), -2147483648.0);
	MinSeedReq->SetBoolField(TEXT("save_asset"), false);
	TestTrue(TEXT("MIN_int32 seed accepted"), Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, MinSeedReq, Result));
	TestTrue(TEXT("result reports MIN_int32"), Result->TryGetNumberField(TEXT("random_seed"), ReportedSeed) && ReportedSeed == -2147483648.0);

	// Verification of preserved settings throughout all mutations
	const FVersionedNiagaraEmitterData* FinalData = System->GetEmitterHandles()[0].GetEmitterData();
	TestNotNull(TEXT("FinalData valid"), FinalData);
	if (FinalData)
	{
		TestEqual(TEXT("bLocalSpace preserved"), FinalData->bLocalSpace, BaselineLocalSpace);
		TestEqual(TEXT("SimTarget preserved as CPUSim"), FinalData->SimTarget, BaselineSimTarget);
		TestEqual(TEXT("CalculateBoundsMode preserved"), FinalData->CalculateBoundsMode, BaselineBoundsMode);
		TestTrue(TEXT("emitter fixed bounds preserved"), FinalData->FixedBounds.Min.Equals(BaselineEmitterBounds.Min, 0.0) && FinalData->FixedBounds.Max.Equals(BaselineEmitterBounds.Max, 0.0));
		TestEqual(TEXT("system fixed bounds enabled preserved"), System->bFixedBounds, bBaselineSystemFixed);
		TestTrue(TEXT("system fixed bounds min preserved"), System->GetFixedBounds().Min.Equals(BaselineSystemBounds.Min, 0.0));
		TestTrue(TEXT("system fixed bounds max preserved"), System->GetFixedBounds().Max.Equals(BaselineSystemBounds.Max, 0.0));
		TestEqual(TEXT("renderer identities preserved"), GetRendererIdentities(FinalData), BaselineRendererIdentities);
	}

	// Verify Parent standalone emitter asset was never mutated
	const FVersionedNiagaraEmitterData* FinalParentData = Emitter ? Emitter->GetLatestEmitterData() : nullptr;
	TestTrue(TEXT("parent determinism preserved"), FinalParentData && FinalParentData->bDeterminism == BaselineParentDeterminism);
	TestTrue(TEXT("parent seed preserved"), FinalParentData && FinalParentData->RandomSeed == BaselineParentSeed);
	TestTrue(TEXT("parent package dirty state preserved"), ParentPackage && ParentPackage->IsDirty() == bBaselineParentDirty);

	// Module input preservation verified
	double FinalSpawnRate = 0.0;
	TestTrue(TEXT("SpawnRate 17.5 preserved across all randomness mutations"), ReadSpawnRateValue(SystemPath, FinalSpawnRate, TEXT("RandomnessEmitter")) && FinalSpawnRate == 17.5);

	FProperty* SeedProperty = FindFProperty<FProperty>(
		FVersionedNiagaraEmitterData::StaticStruct(),
		GET_MEMBER_NAME_CHECKED(FVersionedNiagaraEmitterData, RandomSeed));
	TestNotNull(TEXT("RandomSeed notification property resolves"), SeedProperty);
	TestEqual(TEXT("native RandomSeed default is 0"), FVersionedNiagaraEmitterData().RandomSeed, 0);

	UNiagaraEmitter* InstanceEmitter = System->GetEmitterHandles()[0].GetInstance().Emitter.Get();
	const FVersionedNiagaraEmitterData* SelectedBeforeExtraVersion = System->GetEmitterHandles()[0].GetEmitterData();
	if (!InstanceEmitter || !SelectedBeforeExtraVersion || InstanceEmitter->GetAllAvailableVersions().Num() != 1)
	{
		AddError(TEXT("Seed version refusal requires a single-version system emitter."));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}
	const int32 SelectedSeedBeforeExtraVersion = SelectedBeforeExtraVersion->RandomSeed;
	const FGuid SelectedVersion = System->GetEmitterHandles()[0].GetInstance().Version;
	InstanceEmitter->EnableVersioning();
	const FGuid ExtraVersion = InstanceEmitter->AddNewVersion(1, 1);
	const FVersionedNiagaraEmitterData* ExtraData = ExtraVersion.IsValid() ? InstanceEmitter->GetEmitterData(ExtraVersion) : nullptr;
	const FVersionedNiagaraEmitterData* SelectedAfterExtraVersion = InstanceEmitter->GetEmitterData(SelectedVersion);
	if (!ExtraVersion.IsValid() || !ExtraData || !SelectedAfterExtraVersion || InstanceEmitter->GetAllAvailableVersions().Num() != 2)
	{
		AddError(TEXT("Could not add a second emitter version, so the version refusal was not exercised."));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}
	const int32 ExtraSeedBefore = ExtraData->RandomSeed;
	TSharedRef<FJsonObject> MultiVersionSeedReq = BaseRandomnessRequest(SystemPath, TEXT("RandomnessEmitter"));
	MultiVersionSeedReq->SetNumberField(TEXT("random_seed"), 7);
	MultiVersionSeedReq->SetBoolField(TEXT("save_asset"), false);
	TestFalse(TEXT("seed-only change refuses an emitter with another version"), Registry.ExecuteTool(TEXT("Niagara"), RandomnessToolName, MultiVersionSeedReq, Result));
	TestEqual(TEXT("multi-version seed code"), ErrorCode(Result), FString(TEXT("UNSUPPORTED_EMITTER_VERSION")));
	bSeedNotified = true;
	TestTrue(TEXT("multi-version refusal does not claim seed notification"), Result.IsValid() && Result->TryGetBoolField(TEXT("native_seed_notification"), bSeedNotified) && !bSeedNotified);
	TestEqual(TEXT("selected version seed is unchanged"), SelectedAfterExtraVersion->RandomSeed, SelectedSeedBeforeExtraVersion);
	TestEqual(TEXT("other version seed is unchanged"), ExtraData->RandomSeed, ExtraSeedBefore);
	InstanceEmitter->DeleteVersion(ExtraVersion);

	const FVersionedNiagaraEmitterData* ParentAfterVersionProbe = Emitter ? Emitter->GetLatestEmitterData() : nullptr;
	TestTrue(TEXT("parent determinism preserved after version refusal"), ParentAfterVersionProbe && ParentAfterVersionProbe->bDeterminism == BaselineParentDeterminism);
	TestTrue(TEXT("parent seed preserved after version refusal"), ParentAfterVersionProbe && ParentAfterVersionProbe->RandomSeed == BaselineParentSeed);

	ReleaseAsset(System);
	ReleaseAsset(Emitter);
	return true;
}

#endif
