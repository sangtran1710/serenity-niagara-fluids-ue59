#if WITH_DEV_AUTOMATION_TESTS

#include "AssetRegistry/AssetRegistryModule.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/Optional.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "UObject/UnrealType.h"
#include "NiagaraComponent.h"
#include "NiagaraDataSetAccessor.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraScript.h"
#include "NiagaraScriptSourceBase.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemInstance.h"
#include "NiagaraSystemInstanceController.h"
#include "NiagaraTypes.h"
#include "PreviewScene.h"
#include "RenderingThread.h"
#include "VFXForgeNiagaraInspection.h"
#include "VFXForgeNiagaraRendererOperations.h"
#include "VFXForgeNiagaraStructureOperations.h"
#include "VFXForgeNiagaraToolset.h"
#include "VFXForgeToolRegistry.h"

namespace
{
const TCHAR* RandomnessTool = TEXT("set_niagara_emitter_randomness");
const TCHAR* ModuleInputTool = TEXT("set_niagara_module_input");
const TCHAR* RandomRangeTool = TEXT("set_niagara_module_input_random_range");
const TCHAR* RandomRangeFloatScript =
	TEXT("/Niagara/DynamicInputs/UniformRange/V2/RandomRangeFloat.RandomRangeFloat");
const TCHAR* DirectSetChoice = TEXT("Direct Set");

constexpr int32 CohortCount = 20;
constexpr int32 TickCount = 5;
constexpr float TickDt = 1.0f / 30.0f;
constexpr int32 SeedA = 12345;
constexpr int32 SeedB = 54321;
constexpr double LifetimeMinimum = 1.0;
constexpr double LifetimeMaximum = 10.0;
constexpr float ValueTolerance = 1.0e-4f;
constexpr float SensitivityDelta = 0.05f;
constexpr float MinimumLifetimeSpread = 1.0f;
constexpr int32 SystemSeed = 0;

const TCHAR* EmitterStateScript = TEXT("/Niagara/Modules/Emitter/EmitterState.EmitterState");
const TCHAR* SpawnBurstScript = TEXT("/Niagara/Modules/Emitter/SpawnBurst_Instantaneous.SpawnBurst_Instantaneous");
const TCHAR* ParticleStateScript = TEXT("/Niagara/Modules/Update/Lifetime/ParticleState.ParticleState");
const TCHAR* InitializeParticleScript =
	TEXT("/Niagara/Modules/Spawn/Initialization/V2/InitializeParticle.InitializeParticle");

struct FInspectedChoice
{
	FString Name;
	FString DisplayName;
};

struct FInspectedInput
{
	FString Name;
	FString WriteType;
	FString Source;
	FString DynamicScriptPath;
	TSharedPtr<FJsonValue> Value;
	TSharedPtr<FJsonObject> SourceTree;
	TArray<FInspectedChoice> EnumChoices;
};

struct FParticleSample
{
	FNiagaraID Id;
	float Age = 0.0f;
	float Lifetime = 0.0f;
};

struct FCohort
{
	TMap<FNiagaraID, FParticleSample> ById;
};

bool Succeeded(const TSharedPtr<FJsonObject>& Result)
{
	bool bOk = false;
	return Result.IsValid() && Result->TryGetBoolField(TEXT("success"), bOk) && bOk;
}

FString ErrorText(const TSharedPtr<FJsonObject>& Result)
{
	FString Code;
	FString Message;
	if (Result.IsValid())
	{
		Result->TryGetStringField(TEXT("error_code"), Code);
		Result->TryGetStringField(TEXT("error_message"), Message);
	}
	return FString::Printf(TEXT("%s: %s"), *Code, *Message);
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

bool FindModuleInput(
	const TSharedPtr<FJsonObject>& ReadResult,
	const FString& EmitterName,
	const FString& StageLabel,
	const FString& ModuleFunctionName,
	const FString& InputName,
	FInspectedInput& OutInput)
{
	const TArray<TSharedPtr<FJsonValue>>* Emitters = nullptr;
	if (!ReadResult.IsValid() || !ReadResult->TryGetArrayField(TEXT("emitters"), Emitters) || !Emitters)
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& EmitterValue : *Emitters)
	{
		const TSharedPtr<FJsonObject>* EmitterObj = nullptr;
		if (!EmitterValue.IsValid() || !EmitterValue->TryGetObject(EmitterObj) || !EmitterObj)
		{
			continue;
		}
		FString FoundEmitter;
		if (!(*EmitterObj)->TryGetStringField(TEXT("name"), FoundEmitter)
			|| !FoundEmitter.Equals(EmitterName, ESearchCase::IgnoreCase))
		{
			continue;
		}
		const TArray<TSharedPtr<FJsonValue>>* Stages = nullptr;
		if (!(*EmitterObj)->TryGetArrayField(TEXT("stages"), Stages) || !Stages)
		{
			continue;
		}
		for (const TSharedPtr<FJsonValue>& StageValue : *Stages)
		{
			const TSharedPtr<FJsonObject>* StageObj = nullptr;
			if (!StageValue.IsValid() || !StageValue->TryGetObject(StageObj) || !StageObj)
			{
				continue;
			}
			FString FoundStage;
			if (!(*StageObj)->TryGetStringField(TEXT("stage"), FoundStage)
				|| !FoundStage.Equals(StageLabel, ESearchCase::IgnoreCase))
			{
				continue;
			}
			const TArray<TSharedPtr<FJsonValue>>* Modules = nullptr;
			if (!(*StageObj)->TryGetArrayField(TEXT("modules"), Modules) || !Modules)
			{
				continue;
			}
			for (const TSharedPtr<FJsonValue>& ModuleValue : *Modules)
			{
				const TSharedPtr<FJsonObject>* ModuleObj = nullptr;
				if (!ModuleValue.IsValid() || !ModuleValue->TryGetObject(ModuleObj) || !ModuleObj)
				{
					continue;
				}
				FString FoundModule;
				if (!(*ModuleObj)->TryGetStringField(TEXT("function_name"), FoundModule)
					|| !FoundModule.Equals(ModuleFunctionName, ESearchCase::IgnoreCase))
				{
					continue;
				}
				const TArray<TSharedPtr<FJsonValue>>* Inputs = nullptr;
				if (!(*ModuleObj)->TryGetArrayField(TEXT("inputs"), Inputs) || !Inputs)
				{
					continue;
				}
				for (const TSharedPtr<FJsonValue>& InputValue : *Inputs)
				{
					const TSharedPtr<FJsonObject>* InputObj = nullptr;
					if (!InputValue.IsValid() || !InputValue->TryGetObject(InputObj) || !InputObj)
					{
						continue;
					}
					FString FoundInput;
					if (!(*InputObj)->TryGetStringField(TEXT("name"), FoundInput))
					{
						continue;
					}
					if (!FoundInput.Equals(InputName, ESearchCase::IgnoreCase)
						&& !FoundInput.EndsWith(TEXT(".") + InputName, ESearchCase::IgnoreCase))
					{
						continue;
					}
					OutInput = FInspectedInput();
					OutInput.Name = FoundInput;
					(*InputObj)->TryGetStringField(TEXT("write_type"), OutInput.WriteType);
					(*InputObj)->TryGetStringField(TEXT("source"), OutInput.Source);
					(*InputObj)->TryGetStringField(TEXT("dynamic_input_script_path"), OutInput.DynamicScriptPath);
					OutInput.Value = (*InputObj)->TryGetField(TEXT("value"));
					const TSharedPtr<FJsonObject>* Tree = nullptr;
					if ((*InputObj)->TryGetObjectField(TEXT("source_tree"), Tree) && Tree)
					{
						OutInput.SourceTree = *Tree;
					}
					const TArray<TSharedPtr<FJsonValue>>* Choices = nullptr;
					if ((*InputObj)->TryGetArrayField(TEXT("enum_choices"), Choices) && Choices)
					{
						for (const TSharedPtr<FJsonValue>& ChoiceValue : *Choices)
						{
							const TSharedPtr<FJsonObject>* ChoiceObj = nullptr;
							if (!ChoiceValue.IsValid() || !ChoiceValue->TryGetObject(ChoiceObj) || !ChoiceObj)
							{
								continue;
							}
							FInspectedChoice Choice;
							(*ChoiceObj)->TryGetStringField(TEXT("name"), Choice.Name);
							(*ChoiceObj)->TryGetStringField(TEXT("display_name"), Choice.DisplayName);
							OutInput.EnumChoices.Add(Choice);
						}
					}
					return true;
				}
			}
		}
	}
	return false;
}

FString FormatChoices(const TArray<FInspectedChoice>& Choices)
{
	TArray<FString> Parts;
	for (const FInspectedChoice& Choice : Choices)
	{
		Parts.Add(FString::Printf(TEXT("%s/%s"), *Choice.Name, *Choice.DisplayName));
	}
	return FString::Join(Parts, TEXT(", "));
}

const FInspectedChoice* FindDirectSetChoice(const FInspectedInput& Input)
{
	for (const FInspectedChoice& Choice : Input.EnumChoices)
	{
		if (Choice.Name.Equals(DirectSetChoice, ESearchCase::CaseSensitive)
			|| Choice.DisplayName.Equals(DirectSetChoice, ESearchCase::CaseSensitive))
		{
			return &Choice;
		}
	}
	return nullptr;
}

bool ExecuteRegistered(
	FAutomationTestBase& Test,
	FVFXForgeToolRegistry& Registry,
	const TCHAR* ToolName,
	const TSharedRef<FJsonObject>& Request,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!Test.TestTrue(
			*FString::Printf(TEXT("%s executes"), ToolName),
			Registry.ExecuteTool(TEXT("Niagara"), ToolName, Request, OutResult))
		|| !Test.TestTrue(
			*FString::Printf(TEXT("%s reports success"), ToolName),
			Succeeded(OutResult)))
	{
		Test.AddError(ErrorText(OutResult));
		return false;
	}
	return true;
}

bool ReadInputs(
	FAutomationTestBase& Test,
	const FString& SystemPath,
	const FString& EmitterName,
	TSharedPtr<FJsonObject>& OutResult)
{
	FVFXForgeNiagaraInspection::FModuleInputQuery Query;
	Query.AssetPath = SystemPath;
	Query.EmitterName = EmitterName;
	Query.MaxModules = 64;
	Query.MaxInputsPerModule = 128;
	return Test.TestTrue(TEXT("ReadModuleInputs succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, OutResult));
}

bool ReadInspectedRandomness(
	const FString& SystemPath,
	const FString& EmitterName,
	bool& OutDeterminism,
	int32& OutSeed)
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
		if (!EmitterValue.IsValid() || !EmitterValue->TryGetObject(EmitterObj) || !EmitterObj)
		{
			continue;
		}
		FString Name;
		double SeedNumber = 0.0;
		if ((*EmitterObj)->TryGetStringField(TEXT("name"), Name) && Name == EmitterName
			&& (*EmitterObj)->TryGetBoolField(TEXT("determinism"), OutDeterminism)
			&& (*EmitterObj)->TryGetNumberField(TEXT("random_seed"), SeedNumber))
		{
			OutSeed = static_cast<int32>(SeedNumber);
			return true;
		}
	}
	return false;
}

UNiagaraEmitter* FindOwnedEmitter(UNiagaraSystem* System, const FString& EmitterName)
{
	if (!System)
	{
		return nullptr;
	}
	for (FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		if (Handle.GetName().ToString() == EmitterName)
		{
			return Handle.GetInstance().Emitter.Get();
		}
	}
	return nullptr;
}

FVersionedNiagaraEmitterData* FindOwnedEmitterData(UNiagaraSystem* System, const FString& EmitterName)
{
	UNiagaraEmitter* Emitter = FindOwnedEmitter(System, EmitterName);
	if (!Emitter)
	{
		return nullptr;
	}
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		if (Handle.GetName().ToString() == EmitterName)
		{
			return Emitter->GetEmitterData(Handle.GetInstance().Version);
		}
	}
	return nullptr;
}

bool VerifyCpuReadiness(FAutomationTestBase& Test, UNiagaraSystem* System, const FString& EmitterName, const TCHAR* Label)
{
	if (!Test.TestNotNull(*FString::Printf(TEXT("%s system"), Label), System))
	{
		return false;
	}
	System->EnsureFullyLoaded();
	System->WaitForCompilationComplete(false, false);
	if (!Test.TestFalse(
			*FString::Printf(TEXT("%s has no outstanding CPU compilation"), Label),
			System->HasOutstandingCompilationRequests(false))
		|| !Test.TestTrue(
			*FString::Printf(TEXT("%s IsReadyToRun"), Label),
			System->IsReadyToRun()))
	{
		return false;
	}
	const FVersionedNiagaraEmitterData* EmitterData = FindOwnedEmitterData(System, EmitterName);
	if (!Test.TestNotNull(*FString::Printf(TEXT("%s emitter data"), Label), EmitterData)
		|| !Test.TestEqual(
			*FString::Printf(TEXT("%s SimTarget is CPUSim"), Label),
			EmitterData->SimTarget,
			ENiagaraSimTarget::CPUSim))
	{
		return false;
	}
	UNiagaraScript* Scripts[4] = {
		System->GetSystemSpawnScript(),
		System->GetSystemUpdateScript(),
		EmitterData->SpawnScriptProps.Script,
		EmitterData->UpdateScriptProps.Script
	};
	const TCHAR* ScriptNames[4] = {
		TEXT("SystemSpawn"),
		TEXT("SystemUpdate"),
		TEXT("ParticleSpawn"),
		TEXT("ParticleUpdate")
	};
	for (int32 Index = 0; Index < 4; ++Index)
	{
		if (!Test.TestNotNull(*FString::Printf(TEXT("%s %s script"), Label, ScriptNames[Index]), Scripts[Index]))
		{
			return false;
		}
		if (!Test.TestEqual(
				*FString::Printf(TEXT("%s %s is NCS_UpToDate"), Label, ScriptNames[Index]),
				Scripts[Index]->GetLastCompileStatus(),
				ENiagaraScriptCompileStatus::NCS_UpToDate))
		{
			return false;
		}
		const FNiagaraVMExecutableData& VmData = Scripts[Index]->GetVMExecutableData();
		int32 ErrorCount = 0;
		for (const FNiagaraCompileEvent& Event : VmData.LastCompileEvents)
		{
			if (Event.Severity == FNiagaraCompileEventSeverity::Error)
			{
				++ErrorCount;
			}
		}
		if (!Test.TestTrue(
				*FString::Printf(TEXT("%s %s VM data is valid"), Label, ScriptNames[Index]),
				VmData.IsValid())
			|| !Test.TestEqual(
				*FString::Printf(TEXT("%s %s VM error count"), Label, ScriptNames[Index]),
				ErrorCount,
				0))
		{
			return false;
		}
	}
	return true;
}

void CaptureRunnableScripts(UNiagaraSystem* System, const FString& EmitterName, TArray<const UNiagaraScript*>& OutScripts)
{
	OutScripts.Reset();
	if (!System)
	{
		return;
	}
	OutScripts.Add(System->GetSystemSpawnScript());
	OutScripts.Add(System->GetSystemUpdateScript());
	if (const FVersionedNiagaraEmitterData* EmitterData = FindOwnedEmitterData(System, EmitterName))
	{
		OutScripts.Add(EmitterData->SpawnScriptProps.Script);
		OutScripts.Add(EmitterData->UpdateScriptProps.Script);
	}
}

bool SameScriptIdentity(
	FAutomationTestBase& Test,
	const TArray<const UNiagaraScript*>& Before,
	const TArray<const UNiagaraScript*>& After)
{
	if (!Test.TestEqual(TEXT("Seed-only runnable script count"), After.Num(), Before.Num()))
	{
		return false;
	}
	for (int32 Index = 0; Index < Before.Num(); ++Index)
	{
		if (!Test.TestEqual(TEXT("Seed-only preserves script object"), After[Index], Before[Index])
			|| !Test.TestNotNull(TEXT("Seed-only script object"), After[Index])
			|| !Test.TestEqual(
				TEXT("Seed-only preserves script path"),
				After[Index]->GetPathName(),
				Before[Index]->GetPathName())
			|| !Test.TestEqual(
				TEXT("Seed-only preserves NCS_UpToDate"),
				After[Index]->GetLastCompileStatus(),
				ENiagaraScriptCompileStatus::NCS_UpToDate))
		{
			return false;
		}
	}
	return true;
}

bool WithinTolerance(const float Left, const float Right)
{
	return FMath::Abs(Left - Right) <= ValueTolerance;
}

bool ValidateCohort(FAutomationTestBase& Test, const TCHAR* Label, const FCohort& Cohort, float& OutSpread)
{
	if (!Test.TestEqual(*FString::Printf(TEXT("%s particle count"), Label), Cohort.ById.Num(), CohortCount))
	{
		return false;
	}
	float MinLifetime = 0.0f;
	float MaxLifetime = 0.0f;
	bool bHaveLifetime = false;
	for (const TPair<FNiagaraID, FParticleSample>& Pair : Cohort.ById)
	{
		const FParticleSample& Sample = Pair.Value;
		if (!Test.TestTrue(
				*FString::Printf(TEXT("%s ID is a living persistent id"), Label),
				Sample.Id.Index >= 0 && Sample.Id.AcquireTag >= 0)
			|| !Test.TestTrue(
				*FString::Printf(TEXT("%s age is finite and non-negative"), Label),
				FMath::IsFinite(Sample.Age) && Sample.Age >= 0.0f)
			|| !Test.TestTrue(
				*FString::Printf(TEXT("%s lifetime is finite and inside 1..10"), Label),
				FMath::IsFinite(Sample.Lifetime)
					&& Sample.Lifetime >= static_cast<float>(LifetimeMinimum) - ValueTolerance
					&& Sample.Lifetime <= static_cast<float>(LifetimeMaximum) + ValueTolerance)
			|| !Test.TestTrue(
				*FString::Printf(TEXT("%s age is below lifetime"), Label),
				Sample.Age + ValueTolerance < Sample.Lifetime))
		{
			return false;
		}
		if (!bHaveLifetime)
		{
			MinLifetime = MaxLifetime = Sample.Lifetime;
			bHaveLifetime = true;
		}
		else
		{
			MinLifetime = FMath::Min(MinLifetime, Sample.Lifetime);
			MaxLifetime = FMath::Max(MaxLifetime, Sample.Lifetime);
		}
	}
	OutSpread = bHaveLifetime ? MaxLifetime - MinLifetime : 0.0f;
	return true;
}

bool SameKeyset(FAutomationTestBase& Test, const TCHAR* Label, const FCohort& Left, const FCohort& Right)
{
	if (!Test.TestEqual(*FString::Printf(TEXT("%s keyset count"), Label), Right.ById.Num(), Left.ById.Num()))
	{
		return false;
	}
	for (const TPair<FNiagaraID, FParticleSample>& Pair : Left.ById)
	{
		if (!Test.TestTrue(
				*FString::Printf(TEXT("%s contains baseline ID %d:%d"), Label, Pair.Key.Index, Pair.Key.AcquireTag),
				Right.ById.Contains(Pair.Key)))
		{
			return false;
		}
	}
	return true;
}

bool AttributesMatch(FAutomationTestBase& Test, const TCHAR* Label, const FCohort& Expected, const FCohort& Actual)
{
	if (!SameKeyset(Test, Label, Expected, Actual))
	{
		return false;
	}
	for (const TPair<FNiagaraID, FParticleSample>& Pair : Expected.ById)
	{
		const FParticleSample* Found = Actual.ById.Find(Pair.Key);
		if (!Found)
		{
			return false;
		}
		if (!Test.TestTrue(
				*FString::Printf(TEXT("%s age matches ID %d:%d"), Label, Pair.Key.Index, Pair.Key.AcquireTag),
				WithinTolerance(Pair.Value.Age, Found->Age))
			|| !Test.TestTrue(
				*FString::Printf(TEXT("%s lifetime matches ID %d:%d"), Label, Pair.Key.Index, Pair.Key.AcquireTag),
				WithinTolerance(Pair.Value.Lifetime, Found->Lifetime)))
		{
			return false;
		}
	}
	return true;
}

bool AgesMatch(FAutomationTestBase& Test, const TCHAR* Label, const FCohort& Expected, const FCohort& Actual)
{
	if (!SameKeyset(Test, Label, Expected, Actual))
	{
		return false;
	}
	for (const TPair<FNiagaraID, FParticleSample>& Pair : Expected.ById)
	{
		const FParticleSample* Found = Actual.ById.Find(Pair.Key);
		if (!Found
			|| !Test.TestTrue(
				*FString::Printf(TEXT("%s age matches ID %d:%d"), Label, Pair.Key.Index, Pair.Key.AcquireTag),
				WithinTolerance(Pair.Value.Age, Found->Age)))
		{
			return false;
		}
	}
	return true;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraEmitterRandomnessCpuResponseTest,
	"VFXForge.Niagara.EmitterRandomnessCpuResponse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraEmitterRandomnessCpuResponseTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FString UniqueId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString Folder = FString::Printf(TEXT("/Game/VFXForge/Tests/RandomnessCpu_%s"), *UniqueId);
	const FString HandleName = TEXT("CpuRandomEmitter");
	TArray<TObjectPtr<UObject>> CreatedAssets;
	ON_SCOPE_EXIT
	{
		for (int32 Index = CreatedAssets.Num() - 1; Index >= 0; --Index)
		{
			ReleaseAsset(CreatedAssets[Index].Get());
		}
		CreatedAssets.Reset();
	};

	TSharedRef<FJsonObject> CreateSys = MakeShared<FJsonObject>();
	CreateSys->SetStringField(TEXT("asset_path"), Folder / TEXT("NS_RandomnessCpu"));
	CreateSys->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> SysResult;
	if (!FVFXForgeNiagaraStructureOperations::CreateSystem(CreateSys, SysResult) || !Succeeded(SysResult))
	{
		AddError(TEXT("CreateSystem failed."));
		return false;
	}
	FString SystemPath;
	if (!SysResult->TryGetStringField(TEXT("asset_path"), SystemPath) || SystemPath.IsEmpty())
	{
		AddError(TEXT("CreateSystem did not return asset_path."));
		return false;
	}
	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *SystemPath);
	if (!TestNotNull(TEXT("System loaded"), System))
	{
		return false;
	}
	CreatedAssets.Add(System);

	// Fixture-only system RNG lock. UNiagaraSystem::bDeterminism and RandomSeed are protected, so this uses
	// reflection instead of an emitter-field bypass. Emitter bDeterminism/RandomSeed stay on the public writer.
	// NiagaraSystemInstance.cpp:893 assigns instance RandomSeed from NeedsDeterminism()?GetRandomSeed():FMath::Rand().
	// NiagaraSystemInstance.cpp:2138 feeds system-script parameters as that value plus RandomSeedOffset.
	// Emitter particle seed is EmitterData->RandomSeed + instance offset (NiagaraEmitterInstanceImpl.cpp:247), not the system RandomSeed.
	FBoolProperty* SystemDeterminismProperty = FindFProperty<FBoolProperty>(UNiagaraSystem::StaticClass(), TEXT("bDeterminism"));
	FIntProperty* SystemSeedProperty = FindFProperty<FIntProperty>(UNiagaraSystem::StaticClass(), TEXT("RandomSeed"));
	if (!TestNotNull(TEXT("System bDeterminism property"), SystemDeterminismProperty)
		|| !TestNotNull(TEXT("System RandomSeed property"), SystemSeedProperty))
	{
		return false;
	}
	SystemDeterminismProperty->SetPropertyValue_InContainer(System, true);
	SystemSeedProperty->SetPropertyValue_InContainer(System, SystemSeed);
	if (!TestTrue(TEXT("Fixture system determinism lock"), System->NeedsDeterminism())
		|| !TestEqual(TEXT("Fixture system seed lock"), System->GetRandomSeed(), SystemSeed))
	{
		return false;
	}

	TSharedRef<FJsonObject> CreateEmit = MakeShared<FJsonObject>();
	CreateEmit->SetStringField(TEXT("asset_path"), Folder / TEXT("NE_RandomnessCpu"));
	CreateEmit->SetBoolField(TEXT("add_default_modules_and_renderer"), false);
	CreateEmit->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> EmitResult;
	if (!FVFXForgeNiagaraStructureOperations::CreateEmitter(CreateEmit, EmitResult) || !Succeeded(EmitResult))
	{
		AddError(TEXT("CreateEmitter failed."));
		return false;
	}
	FString EmitterPath;
	if (!EmitResult->TryGetStringField(TEXT("asset_path"), EmitterPath) || EmitterPath.IsEmpty())
	{
		AddError(TEXT("CreateEmitter did not return asset_path."));
		return false;
	}
	UNiagaraEmitter* ParentEmitter = LoadObject<UNiagaraEmitter>(nullptr, *EmitterPath);
	if (!TestNotNull(TEXT("Parent emitter loaded"), ParentEmitter))
	{
		return false;
	}
	CreatedAssets.Add(ParentEmitter);
	const FVersionedNiagaraEmitterData* ParentDataAtCreate = ParentEmitter->GetLatestEmitterData();
	if (!TestNotNull(TEXT("Parent emitter data at create"), ParentDataAtCreate))
	{
		return false;
	}
	const bool ParentDeterminism = ParentDataAtCreate->bDeterminism;
	const int32 ParentSeed = ParentDataAtCreate->RandomSeed;

	TSharedRef<FJsonObject> AddEmit = MakeShared<FJsonObject>();
	AddEmit->SetStringField(TEXT("asset_path"), SystemPath);
	AddEmit->SetStringField(TEXT("source_emitter_path"), EmitterPath);
	AddEmit->SetStringField(TEXT("emitter_name"), HandleName);
	AddEmit->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> AddResult;
	if (!FVFXForgeNiagaraStructureOperations::AddEmitter(AddEmit, AddResult) || !Succeeded(AddResult))
	{
		AddError(TEXT("AddEmitter failed."));
		return false;
	}

	const TCHAR* Modules[][2] = {
		{ TEXT("EmitterUpdate"), EmitterStateScript },
		{ TEXT("EmitterUpdate"), SpawnBurstScript },
		{ TEXT("ParticleUpdate"), ParticleStateScript },
		{ TEXT("ParticleSpawn"), InitializeParticleScript },
	};
	for (const TCHAR* const* Module : Modules)
	{
		TSharedRef<FJsonObject> Add = MakeShared<FJsonObject>();
		Add->SetStringField(TEXT("asset_path"), SystemPath);
		Add->SetStringField(TEXT("emitter_name"), HandleName);
		Add->SetStringField(TEXT("stage"), Module[0]);
		Add->SetStringField(TEXT("module_script_path"), Module[1]);
		Add->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> AddModResult;
		if (!FVFXForgeNiagaraStructureOperations::AddModule(Add, AddModResult) || !Succeeded(AddModResult))
		{
			AddError(FString::Printf(TEXT("AddModule failed for %s"), Module[1]));
			return false;
		}
	}

	TSharedRef<FJsonObject> Renderer = MakeShared<FJsonObject>();
	Renderer->SetStringField(TEXT("asset_path"), SystemPath);
	Renderer->SetStringField(TEXT("emitter_name"), HandleName);
	Renderer->SetStringField(TEXT("renderer_type"), TEXT("sprite"));
	Renderer->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> RendererResult;
	if (!FVFXForgeNiagaraRendererOperations::AddRenderer(Renderer, RendererResult) || !Succeeded(RendererResult))
	{
		AddError(TEXT("AddRenderer failed."));
		return false;
	}

	FVFXForgeNiagaraToolset Toolset;
	FVFXForgeToolRegistry Registry;
	Toolset.RegisterTools(Registry);

	TSharedPtr<FJsonObject> InitialInputs;
	if (!ReadInputs(*this, SystemPath, HandleName, InitialInputs))
	{
		return false;
	}

	FInspectedInput LifetimeMode;
	if (FindModuleInput(InitialInputs, HandleName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime Mode"), LifetimeMode))
	{
		const FInspectedChoice* DirectSet = FindDirectSetChoice(LifetimeMode);
		if (!TestNotNull(TEXT("Lifetime Mode advertises Direct Set"), DirectSet)
			|| !TestEqual(TEXT("Lifetime Mode write_type is enum"), LifetimeMode.WriteType, FString(TEXT("enum"))))
		{
			AddError(FString::Printf(TEXT("Lifetime Mode choices: %s"), *FormatChoices(LifetimeMode.EnumChoices)));
			return false;
		}
		TSharedRef<FJsonObject> SetMode = MakeShared<FJsonObject>();
		SetMode->SetStringField(TEXT("asset_path"), SystemPath);
		SetMode->SetStringField(TEXT("emitter_name"), HandleName);
		SetMode->SetStringField(TEXT("stage"), TEXT("ParticleSpawn"));
		SetMode->SetStringField(TEXT("module_name"), TEXT("InitializeParticle"));
		SetMode->SetStringField(TEXT("input_name"), LifetimeMode.Name);
		SetMode->SetStringField(TEXT("input_type"), LifetimeMode.WriteType);
		SetMode->SetStringField(TEXT("value"), DirectSet->Name);
		SetMode->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> SetModeResult;
		if (!ExecuteRegistered(*this, Registry, ModuleInputTool, SetMode, SetModeResult))
		{
			return false;
		}
		if (!ReadInputs(*this, SystemPath, HandleName, InitialInputs))
		{
			return false;
		}
	}

	FInspectedInput LifetimePin;
	if (!TestTrue(
			TEXT("InitializeParticle exposes Lifetime"),
			FindModuleInput(InitialInputs, HandleName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime"), LifetimePin))
		|| !TestEqual(TEXT("Lifetime write_type is float"), LifetimePin.WriteType, FString(TEXT("float"))))
	{
		AddError(TEXT("Lifetime float pin was not available after inspection. Random Range mode and guessed Min/Max pins were not used."));
		return false;
	}

	FInspectedInput SpawnCountPin;
	if (!TestTrue(
			TEXT("SpawnBurst exposes Spawn Count"),
			FindModuleInput(InitialInputs, HandleName, TEXT("EmitterUpdate"), TEXT("SpawnBurst_Instantaneous"), TEXT("Spawn Count"), SpawnCountPin))
		|| !TestFalse(TEXT("Spawn Count name is non-empty"), SpawnCountPin.Name.IsEmpty())
		|| !TestFalse(TEXT("Spawn Count write_type is non-empty"), SpawnCountPin.WriteType.IsEmpty()))
	{
		return false;
	}

	TSharedRef<FJsonObject> SetBurst = MakeShared<FJsonObject>();
	SetBurst->SetStringField(TEXT("asset_path"), SystemPath);
	SetBurst->SetStringField(TEXT("emitter_name"), HandleName);
	SetBurst->SetStringField(TEXT("stage"), TEXT("EmitterUpdate"));
	SetBurst->SetStringField(TEXT("module_name"), TEXT("SpawnBurst_Instantaneous"));
	SetBurst->SetStringField(TEXT("input_name"), SpawnCountPin.Name);
	SetBurst->SetStringField(TEXT("input_type"), SpawnCountPin.WriteType);
	SetBurst->SetField(TEXT("value"), MakeShared<FJsonValueNumber>(CohortCount));
	SetBurst->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> SetBurstResult;
	if (!ExecuteRegistered(*this, Registry, ModuleInputTool, SetBurst, SetBurstResult))
	{
		return false;
	}

	TSharedRef<FJsonObject> SetRange = MakeShared<FJsonObject>();
	SetRange->SetStringField(TEXT("asset_path"), SystemPath);
	SetRange->SetStringField(TEXT("emitter_name"), HandleName);
	SetRange->SetStringField(TEXT("stage"), TEXT("ParticleSpawn"));
	SetRange->SetStringField(TEXT("module_name"), TEXT("InitializeParticle"));
	SetRange->SetStringField(TEXT("input_name"), LifetimePin.Name);
	SetRange->SetStringField(TEXT("range_type"), TEXT("float"));
	SetRange->SetField(TEXT("minimum"), MakeShared<FJsonValueNumber>(LifetimeMinimum));
	SetRange->SetField(TEXT("maximum"), MakeShared<FJsonValueNumber>(LifetimeMaximum));
	SetRange->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> SetRangeResult;
	if (!ExecuteRegistered(*this, Registry, RandomRangeTool, SetRange, SetRangeResult))
	{
		return false;
	}

	TSharedPtr<FJsonObject> RangeReadback;
	if (!ReadInputs(*this, SystemPath, HandleName, RangeReadback))
	{
		return false;
	}
	FInspectedInput LifetimeAfter;
	if (!TestTrue(
			TEXT("Lifetime readback after random range"),
			FindModuleInput(RangeReadback, HandleName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime"), LifetimeAfter))
		|| !TestEqual(TEXT("Lifetime source is dynamic_input"), LifetimeAfter.Source, FString(TEXT("dynamic_input")))
		|| !TestEqual(TEXT("Lifetime dynamic script is RandomRangeFloat"), LifetimeAfter.DynamicScriptPath, FString(RandomRangeFloatScript))
		|| !TestNotNull(TEXT("Lifetime source_tree"), LifetimeAfter.SourceTree.Get()))
	{
		return false;
	}
	FString TreeScript;
	LifetimeAfter.SourceTree->TryGetStringField(TEXT("script_path"), TreeScript);
	if (!TestEqual(TEXT("Lifetime source_tree script is RandomRangeFloat"), TreeScript, FString(RandomRangeFloatScript)))
	{
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* RangeChildren = nullptr;
	if (!TestTrue(
			TEXT("RandomRangeFloat source_tree has child inputs"),
			LifetimeAfter.SourceTree->TryGetArrayField(TEXT("inputs"), RangeChildren) && RangeChildren != nullptr))
	{
		return false;
	}
	bool bSawMinimum = false;
	bool bSawMaximum = false;
	bool bSawDynamicSeed = false;
	for (const TSharedPtr<FJsonValue>& ChildValue : *RangeChildren)
	{
		const TSharedPtr<FJsonObject>* ChildObj = nullptr;
		const TSharedPtr<FJsonObject>* ChildSource = nullptr;
		if (!ChildValue.IsValid() || !ChildValue->TryGetObject(ChildObj) || !ChildObj
			|| !(*ChildObj)->TryGetObjectField(TEXT("source"), ChildSource) || !ChildSource)
		{
			continue;
		}
		FString ChildName;
		FString ChildKind;
		(*ChildObj)->TryGetStringField(TEXT("input_name"), ChildName);
		(*ChildSource)->TryGetStringField(TEXT("kind"), ChildKind);
		double ChildNumber = 0.0;
		const bool bNumeric = (*ChildSource)->TryGetNumberField(TEXT("value"), ChildNumber);
		if (ChildName == TEXT("Module.Minimum") || ChildName == TEXT("Minimum"))
		{
			bSawMinimum = ChildKind == TEXT("literal")
				&& bNumeric
				&& FMath::IsNearlyEqual(ChildNumber, LifetimeMinimum, static_cast<double>(ValueTolerance));
		}
		else if (ChildName == TEXT("Module.Maximum") || ChildName == TEXT("Maximum"))
		{
			bSawMaximum = ChildKind == TEXT("literal")
				&& bNumeric
				&& FMath::IsNearlyEqual(ChildNumber, LifetimeMaximum, static_cast<double>(ValueTolerance));
		}
		else if (ChildName == TEXT("Module.Random Seed") || ChildName == TEXT("Random Seed"))
		{
			bSawDynamicSeed = ChildKind == TEXT("rapid_iteration") && bNumeric && ChildNumber == 0.0;
		}
	}
	if (!TestTrue(TEXT("RandomRangeFloat Minimum readback is 1"), bSawMinimum)
		|| !TestTrue(TEXT("RandomRangeFloat Maximum readback is 10"), bSawMaximum)
		|| !TestTrue(TEXT("RandomRangeFloat rapid-iteration seed readback is 0"), bSawDynamicSeed))
	{
		return false;
	}

	FInspectedInput SpawnReadback;
	if (!TestTrue(
			TEXT("Spawn Count readback"),
			FindModuleInput(RangeReadback, HandleName, TEXT("EmitterUpdate"), TEXT("SpawnBurst_Instantaneous"), TEXT("Spawn Count"), SpawnReadback))
		|| !TestNotNull(TEXT("Spawn Count value"), SpawnReadback.Value.Get()))
	{
		return false;
	}
	double SpawnReadValue = 0.0;
	if (!TestTrue(
			TEXT("Spawn Count readback is 20"),
			SpawnReadback.Value->TryGetNumber(SpawnReadValue)
				&& FMath::IsNearlyEqual(SpawnReadValue, static_cast<double>(CohortCount), 1.0e-3)))
	{
		return false;
	}

	UNiagaraEmitter* OwnedEmitter = FindOwnedEmitter(System, HandleName);
	FVersionedNiagaraEmitterData* OwnedData = FindOwnedEmitterData(System, HandleName);
	if (!TestNotNull(TEXT("Owned emitter"), OwnedEmitter) || !TestNotNull(TEXT("Owned emitter data"), OwnedData))
	{
		return false;
	}
	if (!TestEqual(TEXT("Seed notification requires one emitter version"), OwnedEmitter->GetAllAvailableVersions().Num(), 1))
	{
		return false;
	}
	// NiagaraEmitter.cpp:1266 marks the graph unsynchronized when bRequiresPersistentIDs changes.
	// RequestCompile(false) follows that editor path. This is not RequestCompile(true).
	OwnedData->bRequiresPersistentIDs = true;
	if (OwnedData->GraphSource)
	{
		OwnedData->GraphSource->MarkNotSynchronized(TEXT("Fixture Requires Persistent IDs"));
	}
	System->RequestCompile(false, nullptr, nullptr);
	if (!VerifyCpuReadiness(*this, System, HandleName, TEXT("Persistent-ID compile")))
	{
		return false;
	}
	System = LoadObject<UNiagaraSystem>(nullptr, *SystemPath);
	if (!VerifyCpuReadiness(*this, System, HandleName, TEXT("Refetched persistent-ID compile")))
	{
		return false;
	}
	if (!TestTrue(TEXT("Fixture system determinism remains enabled"), System->NeedsDeterminism())
		|| !TestEqual(TEXT("Fixture system seed remains 0"), System->GetRandomSeed(), SystemSeed))
	{
		return false;
	}

	auto WriteRandomness = [&](const TOptional<bool> Determinism, const TOptional<int32> Seed, const bool bExpectSeedNotification) -> bool
	{
		TArray<const UNiagaraScript*> ScriptsBefore;
		CaptureRunnableScripts(System, HandleName, ScriptsBefore);
		UNiagaraEmitter* BeforeEmitter = FindOwnedEmitter(System, HandleName);
		if (!TestNotNull(TEXT("Owned emitter before randomness write"), BeforeEmitter)
			|| !TestEqual(TEXT("One emitter version before randomness write"), BeforeEmitter->GetAllAvailableVersions().Num(), 1))
		{
			return false;
		}
		if (bExpectSeedNotification
			&& !TestFalse(TEXT("Seed-only baseline has no pending compile"), System->HasOutstandingCompilationRequests(false)))
		{
			return false;
		}

		TSharedRef<FJsonObject> Request = MakeShared<FJsonObject>();
		Request->SetStringField(TEXT("asset_path"), SystemPath);
		Request->SetStringField(TEXT("emitter_name"), HandleName);
		Request->SetBoolField(TEXT("save_asset"), false);
		if (Determinism.IsSet())
		{
			Request->SetBoolField(TEXT("determinism"), Determinism.GetValue());
		}
		if (Seed.IsSet())
		{
			Request->SetNumberField(TEXT("random_seed"), Seed.GetValue());
		}
		TSharedPtr<FJsonObject> Result;
		if (!ExecuteRegistered(*this, Registry, RandomnessTool, Request, Result))
		{
			return false;
		}
		bool bNoOp = true;
		bool bHealthy = false;
		bool bNotified = !bExpectSeedNotification;
		bool bReportedDeterminism = false;
		double ReportedSeed = 0.0;
		if (!TestTrue(TEXT("Randomness writer no_op is false"), Result->TryGetBoolField(TEXT("no_op"), bNoOp) && !bNoOp)
			|| !TestTrue(TEXT("Randomness writer compile_healthy"), Result->TryGetBoolField(TEXT("compile_healthy"), bHealthy) && bHealthy)
			|| !TestTrue(
				TEXT("Randomness writer seed notification matches the call kind"),
				Result->TryGetBoolField(TEXT("native_seed_notification"), bNotified) && bNotified == bExpectSeedNotification))
		{
			return false;
		}
		const bool bExpectedDeterminism = Determinism.IsSet() ? Determinism.GetValue() : true;
		const int32 ExpectedSeed = Seed.IsSet() ? Seed.GetValue() : 0;
		if (!TestTrue(
				TEXT("Randomness writer receipt determinism"),
				Result->TryGetBoolField(TEXT("determinism"), bReportedDeterminism) && bReportedDeterminism == bExpectedDeterminism)
			|| !TestTrue(
				TEXT("Randomness writer receipt seed"),
				Result->TryGetNumberField(TEXT("random_seed"), ReportedSeed) && ReportedSeed == static_cast<double>(ExpectedSeed)))
		{
			return false;
		}

		System = LoadObject<UNiagaraSystem>(nullptr, *SystemPath);
		if (!VerifyCpuReadiness(*this, System, HandleName, TEXT("After randomness writer")))
		{
			return false;
		}
		const FVersionedNiagaraEmitterData* Data = FindOwnedEmitterData(System, HandleName);
		if (!TestNotNull(TEXT("Emitter data after randomness writer"), Data)
			|| !TestEqual(TEXT("Emitter determinism readback"), Data->bDeterminism, bExpectedDeterminism)
			|| !TestEqual(TEXT("Emitter RandomSeed readback"), Data->RandomSeed, ExpectedSeed)
			|| !TestEqual(TEXT("Emitter remains CPUSim"), Data->SimTarget, ENiagaraSimTarget::CPUSim)
			|| !TestTrue(TEXT("Persistent IDs remain enabled"), Data->bRequiresPersistentIDs != 0))
		{
			return false;
		}
		bool bInspectedDeterminism = !bExpectedDeterminism;
		int32 InspectedSeed = ExpectedSeed + 1;
		if (!TestTrue(
				TEXT("Inspection readback matches writer"),
				ReadInspectedRandomness(SystemPath, HandleName, bInspectedDeterminism, InspectedSeed)
					&& bInspectedDeterminism == bExpectedDeterminism
					&& InspectedSeed == ExpectedSeed))
		{
			return false;
		}
		if (!TestTrue(TEXT("System determinism remains the fixture lock"), System->NeedsDeterminism())
			|| !TestEqual(TEXT("System seed remains the fixture lock"), System->GetRandomSeed(), SystemSeed))
		{
			return false;
		}
		if (bExpectSeedNotification)
		{
			TArray<const UNiagaraScript*> ScriptsAfter;
			CaptureRunnableScripts(System, HandleName, ScriptsAfter);
			if (!SameScriptIdentity(*this, ScriptsBefore, ScriptsAfter)
				|| !TestFalse(TEXT("Seed-only leaves no pending compile"), System->HasOutstandingCompilationRequests(false)))
			{
				return false;
			}
		}
		return true;
	};

	if (!WriteRandomness(TOptional<bool>(true), TOptional<int32>(SeedA), false))
	{
		return false;
	}

	FPreviewScene PreviewScene;
	UWorld* World = PreviewScene.GetWorld();
	if (!TestNotNull(TEXT("Preview world"), World))
	{
		return false;
	}
	if (!World->FXSystem)
	{
		World->CreateFXSystem();
	}

	UNiagaraComponent* PhaseComponent = nullptr;
	bool bPhaseAdded = false;
	auto ReleasePhase = [&]() -> bool
	{
		if (!PhaseComponent)
		{
			return true;
		}
		PhaseComponent->DeactivateImmediate();
		PhaseComponent->DestroyInstance();
		const bool bReleased = !PhaseComponent->GetSystemInstanceController().IsValid();
		TestTrue(TEXT("SystemInstanceController released after DestroyInstance"), bReleased);
		if (bPhaseAdded)
		{
			PreviewScene.RemoveComponent(PhaseComponent);
			World->Tick(LEVELTICK_All, 0.0f);
		}
		PhaseComponent = nullptr;
		bPhaseAdded = false;
		return bReleased;
	};
	ON_SCOPE_EXIT
	{
		ReleasePhase();
	};

	int32 ComponentOffset = 0;
	auto RunPhase = [&](const TCHAR* Label, FCohort& OutCohort) -> bool
	{
		OutCohort.ById.Reset();
		System = LoadObject<UNiagaraSystem>(nullptr, *SystemPath);
		if (!TestNotNull(*FString::Printf(TEXT("%s system"), Label), System)
			|| !TestTrue(*FString::Printf(TEXT("%s system determinism"), Label), System->NeedsDeterminism())
			|| !TestEqual(*FString::Printf(TEXT("%s system seed"), Label), System->GetRandomSeed(), SystemSeed))
		{
			return false;
		}
		PhaseComponent = NewObject<UNiagaraComponent>(World);
		PhaseComponent->SetAsset(System);
		PhaseComponent->SetForceSolo(true);
		PhaseComponent->bAutoActivate = false;
		PhaseComponent->SetRandomSeedOffset(ComponentOffset);
		if (!TestEqual(
				*FString::Printf(TEXT("%s component seed offset before activation"), Label),
				PhaseComponent->GetRandomSeedOffset(),
				ComponentOffset))
		{
			ReleasePhase();
			return false;
		}
		PreviewScene.AddComponent(PhaseComponent, FTransform::Identity);
		bPhaseAdded = true;
		PhaseComponent->Activate(true);
		for (int32 Tick = 0; Tick < TickCount; ++Tick)
		{
			PhaseComponent->AdvanceSimulation(1, TickDt);
		}
		const FNiagaraSystemInstanceControllerPtr Controller = PhaseComponent->GetSystemInstanceController();
		if (!TestTrue(*FString::Printf(TEXT("%s controller"), Label), Controller.IsValid()))
		{
			ReleasePhase();
			return false;
		}
		Controller->WaitForConcurrentTickAndFinalize();
		FlushRenderingCommands();
		FNiagaraSystemInstance* Instance = Controller->GetSystemInstance_Unsafe();
		if (!TestNotNull(*FString::Printf(TEXT("%s system instance"), Label), Instance)
			|| !TestEqual(
				*FString::Printf(TEXT("%s instance seed offset"), Label),
				Instance->GetRandomSeedOffset(),
				ComponentOffset)
			|| !TestTrue(*FString::Printf(TEXT("%s has one emitter"), Label), Instance->GetEmitters().Num() == 1))
		{
			ReleasePhase();
			return false;
		}
		const FNiagaraEmitterInstanceRef& EmitterInstance = Instance->GetEmitters()[0];
		if (!TestEqual(*FString::Printf(TEXT("%s count is 20"), Label), EmitterInstance->GetNumParticles(), CohortCount))
		{
			ReleasePhase();
			return false;
		}
		const FNiagaraDataSet& ParticleData = EmitterInstance->GetParticleData();
		const auto IdReader = FNiagaraDataSetAccessor<FNiagaraID>::CreateReader(ParticleData, TEXT("ID"));
		const auto AgeReader = FNiagaraDataSetAccessor<float>::CreateReader(ParticleData, TEXT("Age"));
		const auto LifeReader = FNiagaraDataSetAccessor<float>::CreateReader(ParticleData, TEXT("Lifetime"));
		if (!TestTrue(*FString::Printf(TEXT("%s ID accessor"), Label), IdReader.IsValid())
			|| !TestTrue(*FString::Printf(TEXT("%s Age accessor"), Label), AgeReader.IsValid())
			|| !TestTrue(*FString::Printf(TEXT("%s Lifetime accessor"), Label), LifeReader.IsValid()))
		{
			AddError(TEXT("Persistent ID, Age, or Lifetime accessor is missing. No execution-index or lifetime sort fallback was used."));
			ReleasePhase();
			return false;
		}
		for (int32 Index = 0; Index < CohortCount; ++Index)
		{
			FParticleSample Sample;
			Sample.Id = IdReader.Get(Index);
			Sample.Age = AgeReader.Get(Index);
			Sample.Lifetime = LifeReader.Get(Index);
			if (OutCohort.ById.Contains(Sample.Id))
			{
				AddError(FString::Printf(
					TEXT("%s duplicate persistent ID Index=%d AcquireTag=%d"),
					Label,
					Sample.Id.Index,
					Sample.Id.AcquireTag));
				ReleasePhase();
				return false;
			}
			OutCohort.ById.Add(Sample.Id, Sample);
		}
		float Spread = 0.0f;
		if (!ValidateCohort(*this, Label, OutCohort, Spread))
		{
			ReleasePhase();
			return false;
		}
		AddInfo(FString::Printf(TEXT("%s lifetime spread %.6f"), Label, Spread));
		if (!ReleasePhase())
		{
			return false;
		}
		return true;
	};

	FCohort Baseline;
	if (!RunPhase(TEXT("Baseline A"), Baseline))
	{
		return false;
	}
	float BaselineSpread = 0.0f;
	if (!ValidateCohort(*this, TEXT("Baseline A spread"), Baseline, BaselineSpread)
		|| !TestTrue(TEXT("Baseline lifetime spread is at least 1s"), BaselineSpread >= MinimumLifetimeSpread))
	{
		return false;
	}

	FCohort Repeated;
	if (!RunPhase(TEXT("Repeat A"), Repeated)
		|| !AttributesMatch(*this, TEXT("Repeat A"), Baseline, Repeated))
	{
		return false;
	}

	// Test actual randomized CPU values for the component offset used by capture,
	// not merely its getter or a coincident zero-velocity transport fixture.
	ComponentOffset = 17;
	FCohort OffsetFirst, OffsetRepeat;
	if (!RunPhase(TEXT("Offset17 first"), OffsetFirst)
		|| !RunPhase(TEXT("Offset17 repeat"), OffsetRepeat)
		|| !AttributesMatch(*this, TEXT("Offset17 repeat"), OffsetFirst, OffsetRepeat)
		|| !AgesMatch(*this, TEXT("Offset17 versus zero"), Baseline, OffsetFirst))return false;
	int32 OffsetChanged = 0;
	float OffsetMaximumDelta = 0;
	for (const auto& Pair : Baseline.ById)
	{
		const auto* Other = OffsetFirst.ById.Find(Pair.Key);
		if (!Other){AddError(TEXT("Offset17 lost a baseline persistent ID"));return false;}
		const float Delta = FMath::Abs(Pair.Value.Lifetime-Other->Lifetime);
		OffsetMaximumDelta = FMath::Max(OffsetMaximumDelta,Delta);
		if (Delta>SensitivityDelta)++OffsetChanged;
	}
	AddInfo(FString::Printf(TEXT("Component offset17 lifetime sensitivity changed_count=%d max_delta=%.6f; CPU sampling only, not rendered-capture repeatability."),OffsetChanged,OffsetMaximumDelta));
	if (!TestTrue(TEXT("Component offset changes actual random lifetime"),OffsetChanged>=1))return false;
	ComponentOffset = 0;
	FCohort OffsetRestored;
	if (!RunPhase(TEXT("Offset restored zero"), OffsetRestored)
		|| !AttributesMatch(*this,TEXT("Offset restored zero"),Baseline,OffsetRestored))return false;
	if (!WriteRandomness(TOptional<bool>(), TOptional<int32>(SeedB), true))
	{
		return false;
	}
	FCohort Diverged;
	if (!RunPhase(TEXT("Seed B"), Diverged)
		|| !AgesMatch(*this, TEXT("Seed B"), Baseline, Diverged))
	{
		return false;
	}
	int32 ChangedCount = 0;
	float MaxLifetimeDelta = 0.0f;
	for (const TPair<FNiagaraID, FParticleSample>& Pair : Baseline.ById)
	{
		const FParticleSample* Other = Diverged.ById.Find(Pair.Key);
		if (!Other)
		{
			AddError(TEXT("Seed B lost a baseline ID after the keyset check."));
			return false;
		}
		const float Delta = FMath::Abs(Pair.Value.Lifetime - Other->Lifetime);
		MaxLifetimeDelta = FMath::Max(MaxLifetimeDelta, Delta);
		if (Delta > SensitivityDelta)
		{
			++ChangedCount;
		}
	}
	AddInfo(FString::Printf(
		TEXT("Seed B lifetime sensitivity changed_count=%d max_lifetime_delta=%.6f"),
		ChangedCount,
		MaxLifetimeDelta));
	if (!TestTrue(TEXT("Seed B changes at least one per-key lifetime by more than 0.05s"), ChangedCount >= 1))
	{
		return false;
	}

	if (!WriteRandomness(TOptional<bool>(), TOptional<int32>(SeedA), true))
	{
		return false;
	}
	FCohort Restored;
	if (!RunPhase(TEXT("Restored A"), Restored)
		|| !AttributesMatch(*this, TEXT("Restored A"), Baseline, Restored))
	{
		return false;
	}

	const FVersionedNiagaraEmitterData* ParentData = ParentEmitter->GetLatestEmitterData();
	if (!TestNotNull(TEXT("Parent emitter data after response"), ParentData)
		|| !TestEqual(TEXT("Parent determinism unchanged"), ParentData->bDeterminism, ParentDeterminism)
		|| !TestEqual(TEXT("Parent seed unchanged"), ParentData->RandomSeed, ParentSeed))
	{
		return false;
	}
	FString SavedSystemFile;
	FString SavedEmitterFile;
	if (!TestFalse(
			TEXT("System package was not saved"),
			FPackageName::DoesPackageExist(System->GetOutermost()->GetName(), &SavedSystemFile))
		|| !TestFalse(
			TEXT("Emitter package was not saved"),
			FPackageName::DoesPackageExist(ParentEmitter->GetOutermost()->GetName(), &SavedEmitterFile)))
	{
		return false;
	}
	return true;
}

#endif
