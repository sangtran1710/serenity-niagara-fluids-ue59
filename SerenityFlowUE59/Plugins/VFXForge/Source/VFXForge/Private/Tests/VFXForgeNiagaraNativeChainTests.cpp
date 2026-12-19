#if WITH_DEV_AUTOMATION_TESTS

#include "AssetRegistry/AssetRegistryModule.h"
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/App.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "NiagaraCommon.h"
#include "NiagaraComponent.h"
#include "NiagaraDataSet.h"
#include "NiagaraDataSetAccessor.h"
#include "NiagaraEditorSettings.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraEmitterInstance.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraNodeInput.h"
#include "NiagaraDataInterfaceVector2DCurve.h"
#include "UObject/UObjectIterator.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraScript.h"
#include "NiagaraScriptSource.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemInstance.h"
#include "NiagaraSystemInstanceController.h"
#include "PreviewScene.h"
#include "RenderingThread.h"
#include "NiagaraParameterStore.h"
#include "NiagaraSimCache.h"
#include "NiagaraGpuComputeDispatchInterface.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/StrongObjectPtr.h"
#include "VFXForgeNiagaraInspection.h"
#include "VFXForgeNiagaraCurveInputOperations.h"
#include "VFXForgeNiagaraInputSourceOperations.h"
#include "VFXForgeNiagaraModuleInputOperations.h"
#include "VFXForgeNiagaraRendererOperations.h"
#include "VFXForgeNiagaraStackAccess.h"
#include "VFXForgeNiagaraStructureOperations.h"
#include "VFXForgeNiagaraUserParameterOperations.h"
#include "VFXForgeNiagaraOperations.h"
#include "VFXForgeNiagaraValueCodec.h"
#include "ViewModels/Stack/NiagaraParameterHandle.h"
#include "VFXForgeNiagaraToolset.h"
#include "VFXForgeToolRegistry.h"

namespace VFXForgeNiagaraNativeChainTest
{
const TCHAR* const ModuleEmitterState =
	TEXT("/Niagara/Modules/Emitter/EmitterState.EmitterState");
const TCHAR* const ModuleSpawnRate =
	TEXT("/Niagara/Modules/Emitter/SpawnRate.SpawnRate");
const TCHAR* const ModuleInitializeParticle =
	TEXT("/Niagara/Modules/Spawn/Initialization/V2/InitializeParticle.InitializeParticle");
const TCHAR* const ModuleShapeLocation =
	TEXT("/Niagara/Modules/Spawn/Location/V2/ShapeLocation.ShapeLocation");
const TCHAR* const ModuleAddVelocity =
	TEXT("/Niagara/Modules/Spawn/Velocity/AddVelocity.AddVelocity");
const TCHAR* const ModuleParticleState =
	TEXT("/Niagara/Modules/Update/Lifetime/ParticleState.ParticleState");
const TCHAR* const ModuleGravityForce =
	TEXT("/Niagara/Modules/Update/Forces/GravityForce.GravityForce");
const TCHAR* const ModuleDrag =
	TEXT("/Niagara/Modules/Update/Forces/Drag.Drag");
const TCHAR* const ModuleSolveForces =
	TEXT("/Niagara/Modules/Solvers/SolveForcesAndVelocity.SolveForcesAndVelocity");
const TCHAR* const ModuleScaleColor =
	TEXT("/Niagara/Modules/Update/Color/ScaleColor.ScaleColor");
const TCHAR* const ModuleScaleSpriteSize =
	TEXT("/Niagara/Modules/Update/Size/ScaleSpriteSize.ScaleSpriteSize");
const TCHAR* const ModuleCollision =
	TEXT("/Niagara/Modules/Collision/Collision.Collision");
const TCHAR* const ModuleColor =
	TEXT("/Niagara/Modules/Update/Color/Color.Color");

struct FNativeChainFixture
{
	FString ScratchFolder;
	TArray<TObjectPtr<UObject>> CreatedAssets;
	UNiagaraSystem* System = nullptr;
	UNiagaraEmitter* Emitter = nullptr;
	FString SystemObjectPath;
	FString EmitterObjectPath;

	FNativeChainFixture()
	{
		ScratchFolder = FString::Printf(
			TEXT("/Game/VFXForge/Tests/NativeChainScratch_%s"),
			*FGuid::NewGuid().ToString(EGuidFormats::Digits));
	}

	~FNativeChainFixture()
	{
		for (int32 Index = CreatedAssets.Num() - 1; Index >= 0; --Index)
		{
			UObject* Asset = CreatedAssets[Index].Get();
			if (!Asset)
			{
				continue;
			}
			if (UPackage* Package = Asset->GetOutermost())
			{
				Package->SetDirtyFlag(false);
			}
			FAssetRegistryModule::AssetDeleted(Asset);
			Asset->ClearFlags(RF_Public | RF_Standalone);
			Asset->Rename(
				nullptr,
				GetTransientPackage(),
				REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
			Asset->MarkAsGarbage();
		}
		CreatedAssets.Reset();
		CollectGarbage(RF_NoFlags);
	}

	template <typename TAsset>
	TAsset* Track(const FString& ObjectPath)
	{
		TAsset* Asset = LoadObject<TAsset>(nullptr, *ObjectPath);
		if (Asset)
		{
			CreatedAssets.Add(Asset);
		}
		return Asset;
	}

	static TArray<UNiagaraNodeFunctionCall*> ReadStageModulesForSystem(
		UNiagaraSystem* TargetSystem,
		const FString& InEmitterName,
		const ENiagaraScriptUsage Usage)
	{
		if (!TargetSystem)
		{
			return {};
		}
		for (const FNiagaraEmitterHandle& Handle : TargetSystem->GetEmitterHandles())
		{
			if (!Handle.GetName().ToString().Equals(InEmitterName, ESearchCase::IgnoreCase))
			{
				continue;
			}
			const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
			const FVersionedNiagaraEmitterData* Data = Instance.Emitter ? Instance.GetEmitterData() : nullptr;
			UNiagaraScriptSource* Source = Data ? Cast<UNiagaraScriptSource>(Data->GraphSource) : nullptr;
			UNiagaraNodeOutput* Output = Source && Source->NodeGraph
				? Source->NodeGraph->FindEquivalentOutputNode(Usage, FGuid())
				: nullptr;
			return Output
				? VFXForgeNiagaraStackAccess::ReadOrderedModuleNodes(*Output)
				: TArray<UNiagaraNodeFunctionCall*>();
		}
		return {};
	}

	TArray<UNiagaraNodeFunctionCall*> ReadStageModules(
		const FString& InEmitterName,
		const ENiagaraScriptUsage Usage) const
	{
		return ReadStageModulesForSystem(System, InEmitterName, Usage);
	}
};

bool Succeeded(const TSharedPtr<FJsonObject>& Result)
{
	bool bOk = false;
	return Result.IsValid() && Result->TryGetBoolField(TEXT("success"), bOk) && bOk;
}

FString ErrorCode(const TSharedPtr<FJsonObject>& Result)
{
	FString Code;
	if (Result.IsValid() && Result->TryGetStringField(TEXT("error_code"), Code))
	{
		return Code;
	}
	return FString();
}

FString GetModuleScriptPath(const UNiagaraNodeFunctionCall& Module)
{
	if (Module.FunctionScript)
	{
		return Module.FunctionScript->GetPathName();
	}
	return Module.FunctionScriptAssetObjectPath.ToString();
}

struct FInspectedChoice
{
	FString Name;
	FString DisplayName;
	int64 Value = 0;
};

struct FInspectedInput
{
	FString Name;
	FString Type;
	FString WriteType;
	FString Source;
	bool bIsModuleInput = false;
	bool bIsStaticSwitch = false;
	bool bIsHidden = false;
	FString IsHiddenScope;
	TSharedPtr<FJsonValue> IsHiddenInStack;
	FString StackVisibilitySource;
	TSharedPtr<FJsonValue> Value;
	FString EnumPath;
	TArray<FInspectedChoice> EnumChoices;
};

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
	for (const TSharedPtr<FJsonValue>& EVal : *Emitters)
	{
		const TSharedPtr<FJsonObject>* EmitterObj = nullptr;
		if (!EVal.IsValid() || !EVal->TryGetObject(EmitterObj) || !EmitterObj) continue;
		FString EName;
		if (!(*EmitterObj)->TryGetStringField(TEXT("name"), EName) || !EName.Equals(EmitterName, ESearchCase::IgnoreCase)) continue;

		const TArray<TSharedPtr<FJsonValue>>* Stages = nullptr;
		if (!(*EmitterObj)->TryGetArrayField(TEXT("stages"), Stages) || !Stages) continue;
		for (const TSharedPtr<FJsonValue>& SVal : *Stages)
		{
			const TSharedPtr<FJsonObject>* StageObj = nullptr;
			if (!SVal.IsValid() || !SVal->TryGetObject(StageObj) || !StageObj) continue;
			FString SLabel;
			if (!(*StageObj)->TryGetStringField(TEXT("stage"), SLabel) || !SLabel.Equals(StageLabel, ESearchCase::IgnoreCase)) continue;

			const TArray<TSharedPtr<FJsonValue>>* Modules = nullptr;
			if (!(*StageObj)->TryGetArrayField(TEXT("modules"), Modules) || !Modules) continue;
			for (const TSharedPtr<FJsonValue>& MVal : *Modules)
			{
				const TSharedPtr<FJsonObject>* ModObj = nullptr;
				if (!MVal.IsValid() || !MVal->TryGetObject(ModObj) || !ModObj) continue;
				FString MFn;
				if (!(*ModObj)->TryGetStringField(TEXT("function_name"), MFn) || !MFn.Equals(ModuleFunctionName, ESearchCase::IgnoreCase)) continue;

				const TArray<TSharedPtr<FJsonValue>>* Inputs = nullptr;
				if (!(*ModObj)->TryGetArrayField(TEXT("inputs"), Inputs) || !Inputs) continue;
				for (const TSharedPtr<FJsonValue>& IVal : *Inputs)
				{
					const TSharedPtr<FJsonObject>* InputObj = nullptr;
					if (!IVal.IsValid() || !IVal->TryGetObject(InputObj) || !InputObj) continue;
					FString IName;
					if (!(*InputObj)->TryGetStringField(TEXT("name"), IName)) continue;
					if (IName.Equals(InputName, ESearchCase::IgnoreCase)
						|| IName.EndsWith(TEXT(".") + InputName, ESearchCase::IgnoreCase))
					{
						OutInput.Name = IName;
						(*InputObj)->TryGetStringField(TEXT("type"), OutInput.Type);
						(*InputObj)->TryGetStringField(TEXT("write_type"), OutInput.WriteType);
						(*InputObj)->TryGetStringField(TEXT("source"), OutInput.Source);
						(*InputObj)->TryGetBoolField(TEXT("is_module_input"), OutInput.bIsModuleInput);
						(*InputObj)->TryGetBoolField(TEXT("is_static_switch_input"), OutInput.bIsStaticSwitch);
						(*InputObj)->TryGetBoolField(TEXT("is_hidden"), OutInput.bIsHidden);
						(*InputObj)->TryGetStringField(TEXT("is_hidden_scope"), OutInput.IsHiddenScope);
						OutInput.IsHiddenInStack = (*InputObj)->TryGetField(TEXT("is_hidden_in_stack"));
						(*InputObj)->TryGetStringField(TEXT("stack_visibility_source"), OutInput.StackVisibilitySource);
						OutInput.Value = (*InputObj)->TryGetField(TEXT("value"));
						(*InputObj)->TryGetStringField(TEXT("enum_path"), OutInput.EnumPath);
						OutInput.EnumChoices.Reset();
						const TArray<TSharedPtr<FJsonValue>>* ChoicesJson = nullptr;
						if ((*InputObj)->TryGetArrayField(TEXT("enum_choices"), ChoicesJson) && ChoicesJson)
						{
							for (const TSharedPtr<FJsonValue>& CVal : *ChoicesJson)
							{
								const TSharedPtr<FJsonObject>* CObj = nullptr;
								if (CVal.IsValid() && CVal->TryGetObject(CObj) && CObj)
								{
									FInspectedChoice Choice;
									(*CObj)->TryGetStringField(TEXT("name"), Choice.Name);
									(*CObj)->TryGetStringField(TEXT("display_name"), Choice.DisplayName);
									double ValNum = 0.0;
									if ((*CObj)->TryGetNumberField(TEXT("value"), ValNum))
									{
										Choice.Value = static_cast<int64>(ValNum);
									}
									OutInput.EnumChoices.Add(Choice);
								}
							}
						}
						return true;
					}
				}
			}
		}
	}
	return false;
}

bool AddNativeChainModule(
	const FString& SystemObjectPath,
	const FString& EmitterName,
	const FString& Stage,
	const TCHAR* ScriptPath,
	FString& OutErrorMessage)
{
	TSharedRef<FJsonObject> AddReq = MakeShared<FJsonObject>();
	AddReq->SetStringField(TEXT("asset_path"), SystemObjectPath);
	AddReq->SetStringField(TEXT("emitter_name"), EmitterName);
	AddReq->SetStringField(TEXT("stage"), Stage);
	AddReq->SetStringField(TEXT("module_script_path"), ScriptPath);
	AddReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> AddRes;
	const bool bOk = FVFXForgeNiagaraStructureOperations::AddModule(AddReq, AddRes);
	if (!bOk && AddRes.IsValid())
	{
		AddRes->TryGetStringField(TEXT("error_message"), OutErrorMessage);
	}
	return bOk && Succeeded(AddRes);
}

bool AddSpriteRenderer(
	const FString& SystemObjectPath,
	const FString& EmitterName,
	FString& OutErrorMessage)
{
	TSharedRef<FJsonObject> AddRendReq = MakeShared<FJsonObject>();
	AddRendReq->SetStringField(TEXT("asset_path"), SystemObjectPath);
	AddRendReq->SetStringField(TEXT("emitter_name"), EmitterName);
	AddRendReq->SetStringField(TEXT("renderer_type"), TEXT("sprite"));
	AddRendReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> Result;
	const bool bOk = FVFXForgeNiagaraRendererOperations::AddRenderer(AddRendReq, Result);
	if (!bOk && Result.IsValid())
	{
		Result->TryGetStringField(TEXT("error_message"), OutErrorMessage);
	}
	return bOk && Succeeded(Result);
}

bool AddNativeChainModuleAtIndex(
	const FString& SystemObjectPath,
	const FString& EmitterName,
	const FString& Stage,
	const TCHAR* ScriptPath,
	const int32 TargetIndex,
	FString& OutErrorMessage);

bool AssembleNativeChainModulesAndRenderer(
	const FString& SystemObjectPath,
	const FString& EmitterName,
	FString& OutErrorMessage)
{
	if (!AddNativeChainModule(SystemObjectPath, EmitterName, TEXT("EmitterUpdate"), ModuleEmitterState, OutErrorMessage)) return false;
	if (!AddNativeChainModule(SystemObjectPath, EmitterName, TEXT("EmitterUpdate"), ModuleSpawnRate, OutErrorMessage)) return false;

	// In ParticleUpdate, establish lifecycle and solver provider first so force/velocity post-dependencies are satisfied
	if (!AddNativeChainModule(SystemObjectPath, EmitterName, TEXT("ParticleUpdate"), ModuleParticleState, OutErrorMessage)) return false;
	if (!AddNativeChainModule(SystemObjectPath, EmitterName, TEXT("ParticleUpdate"), ModuleSolveForces, OutErrorMessage)) return false;
	if (!AddNativeChainModule(SystemObjectPath, EmitterName, TEXT("ParticleUpdate"), ModuleScaleColor, OutErrorMessage)) return false;
	if (!AddNativeChainModule(SystemObjectPath, EmitterName, TEXT("ParticleUpdate"), ModuleScaleSpriteSize, OutErrorMessage)) return false;
	// Explicitly insert forces before SolveForcesAndVelocity
	if (!AddNativeChainModuleAtIndex(SystemObjectPath, EmitterName, TEXT("ParticleUpdate"), ModuleGravityForce, 1, OutErrorMessage)) return false;
	if (!AddNativeChainModuleAtIndex(SystemObjectPath, EmitterName, TEXT("ParticleUpdate"), ModuleDrag, 2, OutErrorMessage)) return false;

	// ParticleSpawn modules (AddVelocity post-dependency on SolveForcesAndVelocity is now satisfied)
	if (!AddNativeChainModule(SystemObjectPath, EmitterName, TEXT("ParticleSpawn"), ModuleInitializeParticle, OutErrorMessage)) return false;
	if (!AddNativeChainModule(SystemObjectPath, EmitterName, TEXT("ParticleSpawn"), ModuleShapeLocation, OutErrorMessage)) return false;
	if (!AddNativeChainModule(SystemObjectPath, EmitterName, TEXT("ParticleSpawn"), ModuleAddVelocity, OutErrorMessage)) return false;

	return AddSpriteRenderer(SystemObjectPath, EmitterName, OutErrorMessage);
}


bool AuthorModuleInput(
	const FString& SystemObjectPath,
	const FString& EmitterName,
	const FString& Stage,
	const FString& ModName,
	const FString& InName,
	const FString& InType,
	const TSharedPtr<FJsonValue>& InVal,
	FString& OutErrorMessage)
{
	TSharedRef<FJsonObject> SetReq = MakeShared<FJsonObject>();
	SetReq->SetStringField(TEXT("asset_path"), SystemObjectPath);
	SetReq->SetStringField(TEXT("emitter_name"), EmitterName);
	SetReq->SetStringField(TEXT("stage"), Stage);
	SetReq->SetStringField(TEXT("module_name"), ModName);
	SetReq->SetStringField(TEXT("input_name"), InName);
	SetReq->SetStringField(TEXT("input_type"), InType);
	SetReq->SetField(TEXT("value"), InVal);
	SetReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> SetRes;
	const bool bOk = FVFXForgeNiagaraModuleInputOperations::SetModuleInput(SetReq, SetRes);
	if (!bOk && SetRes.IsValid())
	{
		SetRes->TryGetStringField(TEXT("error_message"), OutErrorMessage);
	}
	return bOk && Succeeded(SetRes);
}

struct FSimParticleSample
{
	FVector3f Position = FVector3f::ZeroVector;
	FVector3f Velocity = FVector3f::ZeroVector;
	FLinearColor Color = FLinearColor::Black;
	FVector2f SpriteSize = FVector2f::ZeroVector;
	float Lifetime = 0.0f;
	float Age = 0.0f;
};

struct FSimResult
{
	bool bSuccess = false;
	int32 ParticleCount = 0;
	TArray<FSimParticleSample> Particles;
	float MeanVz = 0.0f;
	float MeanSpeed = 0.0f;
};

struct FSimSystemConfig
{
	FString SystemAssetName;
	FString EmitterAssetName;
	FString EmitterInstanceName = TEXT("CPUChain");
	double GravityZ = -980.0;
	double DragVal = 0.0;
	double InitialVz = 250.0;
	double SpawnRate = 75.0;
	double Lifetime = 3.5;
	FLinearColor AuthoredColor = FLinearColor(0.5f, 0.75f, 1.0f, 1.0f);
	float AuthoredSpriteSize = 24.0f;
	int32 RandomSeed = 12345;
};

UNiagaraSystem* BuildNativeChainSimSystem(
	FNativeChainFixture& Fixture,
	const FSimSystemConfig& Config,
	FAutomationTestBase& Test)
{
	const FString SysPackage = Fixture.ScratchFolder / Config.SystemAssetName;
	const FString SysPath = SysPackage + TEXT(".") + Config.SystemAssetName;
	const FString EmitPackage = Fixture.ScratchFolder / Config.EmitterAssetName;
	const FString EmitPath = EmitPackage + TEXT(".") + Config.EmitterAssetName;

	// Create system in memory
	TSharedRef<FJsonObject> CreateSysReq = MakeShared<FJsonObject>();
	CreateSysReq->SetStringField(TEXT("asset_path"), SysPackage);
	CreateSysReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> SysResult;
	if (!Test.TestTrue(TEXT("Sim CreateSystem succeeds"), FVFXForgeNiagaraStructureOperations::CreateSystem(CreateSysReq, SysResult))
		|| !Test.TestTrue(TEXT("Sim CreateSystem reports success"), Succeeded(SysResult)))
	{
		return nullptr;
	}
	UNiagaraSystem* System = Fixture.Track<UNiagaraSystem>(SysPath);
	if (!Test.TestNotNull(TEXT("Sim System loaded"), System))
	{
		return nullptr;
	}

	// Create blank emitter
	TSharedRef<FJsonObject> CreateEmitReq = MakeShared<FJsonObject>();
	CreateEmitReq->SetStringField(TEXT("asset_path"), EmitPackage);
	CreateEmitReq->SetBoolField(TEXT("add_default_modules_and_renderer"), false);
	CreateEmitReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> EmitResult;
	if (!Test.TestTrue(TEXT("Sim CreateEmitter blank succeeds"), FVFXForgeNiagaraStructureOperations::CreateEmitter(CreateEmitReq, EmitResult))
		|| !Test.TestTrue(TEXT("Sim CreateEmitter reports success"), Succeeded(EmitResult)))
	{
		return nullptr;
	}
	UNiagaraEmitter* Emitter = Fixture.Track<UNiagaraEmitter>(EmitPath);
	if (!Test.TestNotNull(TEXT("Sim Emitter loaded"), Emitter))
	{
		return nullptr;
	}

	// Set determinism on transient source emitter BEFORE instancing
	if (FVersionedNiagaraEmitterData* EmitterData = Emitter->GetEmitterData(FGuid()))
	{
		EmitterData->bDeterminism = true;
		EmitterData->RandomSeed = Config.RandomSeed;
	}

	// Add blank emitter to system
	TSharedRef<FJsonObject> AddEmitReq = MakeShared<FJsonObject>();
	AddEmitReq->SetStringField(TEXT("asset_path"), SysPath);
	AddEmitReq->SetStringField(TEXT("source_emitter_path"), EmitPath);
	AddEmitReq->SetStringField(TEXT("emitter_name"), Config.EmitterInstanceName);
	AddEmitReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> AddEmitResult;
	if (!Test.TestTrue(TEXT("Sim AddEmitter succeeds"), FVFXForgeNiagaraStructureOperations::AddEmitter(AddEmitReq, AddEmitResult))
		|| !Test.TestTrue(TEXT("Sim AddEmitter reports success"), Succeeded(AddEmitResult)))
	{
		return nullptr;
	}

	// Set determinism on emitter instance inside system
	if (System->GetEmitterHandles().Num() > 0)
	{
		const FVersionedNiagaraEmitter HandleInstance = System->GetEmitterHandles()[0].GetInstance();
		if (HandleInstance.Emitter)
		{
			if (FVersionedNiagaraEmitterData* HandleData = HandleInstance.Emitter->GetEmitterData(HandleInstance.Version))
			{
				HandleData->bDeterminism = true;
				HandleData->RandomSeed = Config.RandomSeed;
			}
		}
	}

	// Assemble all 11 modules + Sprite Renderer
	FString AssemblyErr;
	if (!Test.TestTrue(TEXT("Sim Assemble modules and renderer succeeds"),
		AssembleNativeChainModulesAndRenderer(SysPath, Config.EmitterInstanceName, AssemblyErr)))
	{
		Test.AddError(AssemblyErr);
		return nullptr;
	}

	// Inspect declared inputs to find exact pin handles
	FVFXForgeNiagaraInspection::FModuleInputQuery Query;
	Query.AssetPath = SysPath;
	Query.EmitterName = Config.EmitterInstanceName;
	Query.MaxModules = 64;
	Query.MaxInputsPerModule = 128;
	TSharedPtr<FJsonObject> InitialInspection;
	if (!Test.TestTrue(TEXT("Sim ReadModuleInputs initial succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, InitialInspection)))
	{
		return nullptr;
	}

	// Activate static switch branches on InitializeParticle, ShapeLocation, and GravityForce
	auto FindModuleInput = [&Test](const TSharedPtr<FJsonObject>& Data, const FString& EmitterName,
		const FString& Stage, const FString& Module, const FString& Input, FInspectedInput& Found)
	{
		const bool bFound = VFXForgeNiagaraNativeChainTest::FindModuleInput(Data, EmitterName, Stage, Module, Input, Found);
		if (!bFound) Test.AddError(FString::Printf(TEXT("Required input missing: %s.%s"), *Module, *Input));
		return bFound;
	};
	FInspectedInput InCheck;
	FString AuthorErr;
	if (FindModuleInput(InitialInspection, Config.EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime Mode"), InCheck))
	{
		Test.TestTrue(TEXT("Sim Set Lifetime Mode Direct Set"),
			AuthorModuleInput(SysPath, Config.EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), InCheck.Name, TEXT("enum"), MakeShared<FJsonValueString>(TEXT("Direct Set")), AuthorErr));
	}
	if (FindModuleInput(InitialInspection, Config.EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Color Mode"), InCheck))
	{
		Test.TestTrue(TEXT("Sim Set Color Mode Direct Set"),
			AuthorModuleInput(SysPath, Config.EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), InCheck.Name, TEXT("enum"), MakeShared<FJsonValueString>(TEXT("Direct Set")), AuthorErr));
	}
	if (FindModuleInput(InitialInspection, Config.EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Sprite Size Mode"), InCheck))
	{
		Test.TestTrue(TEXT("Sim Set Sprite Size Mode Uniform"),
			AuthorModuleInput(SysPath, Config.EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), InCheck.Name, TEXT("enum"), MakeShared<FJsonValueString>(TEXT("Uniform")), AuthorErr));
	}
	if (FindModuleInput(InitialInspection, Config.EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("ShapeLocation"), TEXT("Shape Primitive"), InCheck))
	{
		Test.TestTrue(TEXT("Sim Set Shape Primitive Torus"),
			AuthorModuleInput(SysPath, Config.EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("ShapeLocation"), InCheck.Name, TEXT("enum"), MakeShared<FJsonValueString>(TEXT("Torus")), AuthorErr));
	}
	if (FindModuleInput(InitialInspection, Config.EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("GravityForce"), TEXT("Coordinate Space"), InCheck))
	{
		Test.TestTrue(TEXT("Sim Set Gravity Coordinate Space World"),
			AuthorModuleInput(SysPath, Config.EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("GravityForce"), InCheck.Name, TEXT("enum"), MakeShared<FJsonValueString>(TEXT("World")), AuthorErr));
	}
	if (FindModuleInput(InitialInspection, Config.EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("ScaleSpriteSize"), TEXT("Scale Sprite Size Mode"), InCheck))
	{
		Test.TestTrue(TEXT("Sim Set Scale Sprite Size Mode Non-Uniform"),
			AuthorModuleInput(SysPath, Config.EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("ScaleSpriteSize"), InCheck.Name, TEXT("enum"), MakeShared<FJsonValueString>(TEXT("Non-Uniform")), AuthorErr));
	}

	// Re-inspect inputs after static switches to discover active parameter pins
	TSharedPtr<FJsonObject> PostSwitchInspection;
	if (!Test.TestTrue(TEXT("Sim ReadModuleInputs post-switch succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, PostSwitchInspection)))
	{
		return nullptr;
	}

	// Author literal inputs across stages
	// 1. SpawnRate
	if (FindModuleInput(PostSwitchInspection, Config.EmitterInstanceName, TEXT("EmitterUpdate"), TEXT("SpawnRate"), TEXT("SpawnRate"), InCheck))
	{
		Test.TestTrue(TEXT("Sim Author SpawnRate"),
			AuthorModuleInput(SysPath, Config.EmitterInstanceName, TEXT("EmitterUpdate"), TEXT("SpawnRate"), InCheck.Name, TEXT("float"), MakeShared<FJsonValueNumber>(Config.SpawnRate), AuthorErr));
	}
	// 2. InitializeParticle: Lifetime
	if (FindModuleInput(PostSwitchInspection, Config.EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime"), InCheck))
	{
		Test.TestTrue(TEXT("Sim Author Lifetime"),
			AuthorModuleInput(SysPath, Config.EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), InCheck.Name, TEXT("float"), MakeShared<FJsonValueNumber>(Config.Lifetime), AuthorErr));
	}
	// 3. InitializeParticle: Color
	if (FindModuleInput(PostSwitchInspection, Config.EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Color"), InCheck))
	{
		TSharedRef<FJsonObject> ColObj = MakeShared<FJsonObject>();
		ColObj->SetNumberField(TEXT("r"), Config.AuthoredColor.R);
		ColObj->SetNumberField(TEXT("g"), Config.AuthoredColor.G);
		ColObj->SetNumberField(TEXT("b"), Config.AuthoredColor.B);
		ColObj->SetNumberField(TEXT("a"), Config.AuthoredColor.A);
		Test.TestTrue(TEXT("Sim Author Color"),
			AuthorModuleInput(SysPath, Config.EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), InCheck.Name, TEXT("color"), MakeShared<FJsonValueObject>(ColObj), AuthorErr));
	}
	// 4. InitializeParticle: Uniform Sprite Size (or Sprite Size)
	if (FindModuleInput(PostSwitchInspection, Config.EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Uniform Sprite Size"), InCheck))
	{
		Test.TestTrue(TEXT("Sim Author Uniform Sprite Size"),
			AuthorModuleInput(SysPath, Config.EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), InCheck.Name, TEXT("float"), MakeShared<FJsonValueNumber>(Config.AuthoredSpriteSize), AuthorErr));
	}
	else if (FindModuleInput(PostSwitchInspection, Config.EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Sprite Size"), InCheck))
	{
		TSharedRef<FJsonObject> SzObj = MakeShared<FJsonObject>();
		SzObj->SetNumberField(TEXT("x"), Config.AuthoredSpriteSize);
		SzObj->SetNumberField(TEXT("y"), Config.AuthoredSpriteSize);
		Test.TestTrue(TEXT("Sim Author Sprite Size vec2"),
			AuthorModuleInput(SysPath, Config.EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), InCheck.Name, TEXT("vec2"), MakeShared<FJsonValueObject>(SzObj), AuthorErr));
	}
	// 5. AddVelocity: Velocity (0, 0, InitialVz)
	if (FindModuleInput(PostSwitchInspection, Config.EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("AddVelocity"), TEXT("Velocity"), InCheck))
	{
		TSharedRef<FJsonObject> VelObj = MakeShared<FJsonObject>();
		VelObj->SetNumberField(TEXT("x"), 0.0);
		VelObj->SetNumberField(TEXT("y"), 0.0);
		VelObj->SetNumberField(TEXT("z"), Config.InitialVz);
		Test.TestTrue(TEXT("Sim Author Velocity vec3"),
			AuthorModuleInput(SysPath, Config.EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("AddVelocity"), InCheck.Name, TEXT("vec3"), MakeShared<FJsonValueObject>(VelObj), AuthorErr));
	}
	// 6. GravityForce: Gravity (0, 0, GravityZ)
	if (FindModuleInput(PostSwitchInspection, Config.EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("GravityForce"), TEXT("Gravity"), InCheck))
	{
		TSharedRef<FJsonObject> GravObj = MakeShared<FJsonObject>();
		GravObj->SetNumberField(TEXT("x"), 0.0);
		GravObj->SetNumberField(TEXT("y"), 0.0);
		GravObj->SetNumberField(TEXT("z"), Config.GravityZ);
		Test.TestTrue(TEXT("Sim Author Gravity vec3"),
			AuthorModuleInput(SysPath, Config.EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("GravityForce"), InCheck.Name, TEXT("vec3"), MakeShared<FJsonValueObject>(GravObj), AuthorErr));
	}
	// 7. Drag: Drag
	if (FindModuleInput(PostSwitchInspection, Config.EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("Drag"), TEXT("Drag"), InCheck))
	{
		Test.TestTrue(TEXT("Sim Author Drag"),
			AuthorModuleInput(SysPath, Config.EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("Drag"), InCheck.Name, TEXT("float"), MakeShared<FJsonValueNumber>(Config.DragVal), AuthorErr));
	}
	// 8. ScaleColor: Scale RGB (1, 1, 1) identity
	if (FindModuleInput(PostSwitchInspection, Config.EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("ScaleColor"), TEXT("Scale RGB"), InCheck))
	{
		TSharedRef<FJsonObject> ScColObj = MakeShared<FJsonObject>();
		ScColObj->SetNumberField(TEXT("x"), 1.0);
		ScColObj->SetNumberField(TEXT("y"), 1.0);
		ScColObj->SetNumberField(TEXT("z"), 1.0);
		Test.TestTrue(TEXT("Sim Author Scale RGB identity"),
			AuthorModuleInput(SysPath, Config.EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("ScaleColor"), InCheck.Name, TEXT("vec3"), MakeShared<FJsonValueObject>(ScColObj), AuthorErr));
	}
	// 9. ScaleSpriteSize: Scale Factor (1, 1) identity
	if (FindModuleInput(PostSwitchInspection, Config.EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("ScaleSpriteSize"), TEXT("Scale Factor"), InCheck))
	{
		TSharedRef<FJsonObject> ScSzObj = MakeShared<FJsonObject>();
		ScSzObj->SetNumberField(TEXT("x"), 1.0);
		ScSzObj->SetNumberField(TEXT("y"), 1.0);
		Test.TestTrue(TEXT("Sim Author Scale Factor identity"),
			AuthorModuleInput(SysPath, Config.EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("ScaleSpriteSize"), InCheck.Name, TEXT("vec2"), MakeShared<FJsonValueObject>(ScSzObj), AuthorErr));
	}

	// Final authoritative readback
	TSharedPtr<FJsonObject> FinalInspection;
	if (!Test.TestTrue(TEXT("Sim ReadModuleInputs final succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, FinalInspection)))
	{
		return nullptr;
	}
	if (FindModuleInput(FinalInspection, Config.EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("AddVelocity"), TEXT("Velocity"), InCheck))
	{
		const TSharedPtr<FJsonObject>* VObj = nullptr;
		double Vz = 0.0;
		if (InCheck.Value.IsValid() && InCheck.Value->TryGetObject(VObj) && VObj && (*VObj)->TryGetNumberField(TEXT("z"), Vz))
		{
			Test.TestEqual(TEXT("Sim Readback Velocity Z matches"), Vz, Config.InitialVz);
		}
	}
	if (FindModuleInput(FinalInspection, Config.EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("GravityForce"), TEXT("Gravity"), InCheck))
	{
		const TSharedPtr<FJsonObject>* GObj = nullptr;
		double Gz = 0.0;
		if (InCheck.Value.IsValid() && InCheck.Value->TryGetObject(GObj) && GObj && (*GObj)->TryGetNumberField(TEXT("z"), Gz))
		{
			Test.TestEqual(TEXT("Sim Readback Gravity Z matches"), Gz, Config.GravityZ);
		}
	}
	if (FindModuleInput(FinalInspection, Config.EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("Drag"), TEXT("Drag"), InCheck))
	{
		double DVal = 0.0;
		if (InCheck.Value.IsValid() && InCheck.Value->TryGetNumber(DVal))
		{
			Test.TestEqual(TEXT("Sim Readback Drag matches"), DVal, Config.DragVal);
		}
	}

	TArray<UNiagaraScript*> ParameterScripts;
	System->GetEmitterHandles()[0].GetEmitterData()->GetScripts(ParameterScripts, false);
	ParameterScripts.Add(System->GetSystemSpawnScript());
	ParameterScripts.Add(System->GetSystemUpdateScript());
	bool bSystemRateFound = false;
	for (UNiagaraScript* Script : ParameterScripts)
	{
		TArray<FNiagaraVariable> Parameters;
		Script->RapidIterationParameters.GetParameters(Parameters);
		for (const FNiagaraVariable& Parameter : Parameters)
		{
			if (Parameter.GetType() == FNiagaraTypeDefinition::GetFloatDef()
				&& Parameter.GetName().ToString().EndsWith(TEXT("SpawnRate.SpawnRate")))
			{
				const uint8* Bytes = Script->RapidIterationParameters.GetParameterData(Parameter);
				if (Bytes)
				{
					float StoredRate = 0.0f;
					FMemory::Memcpy(&StoredRate, Bytes, sizeof(StoredRate));
					Test.AddInfo(FString::Printf(TEXT("SpawnRate store %s (%s): %.2f"),
						*Script->GetName(), *Parameter.GetName().ToString(), StoredRate));
					Test.TestTrue(TEXT("SpawnRate propagates to affected store"),
						FMath::IsNearlyEqual(StoredRate, float(Config.SpawnRate), 0.001f));
					bSystemRateFound |= Script == System->GetSystemUpdateScript();
				}
			}
		}
	}
	Test.TestTrue(TEXT("System update has authored SpawnRate constant"), bSystemRateFound);
	return System;
}

bool ExecuteSimAndCollectSamples(
	UNiagaraComponent* Component,
	const int32 TickCount,
	const float TickDeltaSeconds,
	FSimResult& OutResult,
	FAutomationTestBase& Test)
{
	if (!Test.TestNotNull(TEXT("Sim Component is valid"), Component))
	{
		return false;
	}

	for (int32 Tick = 0; Tick < TickCount; ++Tick)
	{
		Component->AdvanceSimulation(1, TickDeltaSeconds);
		if (Tick < 3)
		{
			const auto TickController = Component->GetSystemInstanceController();
			if (TickController.IsValid())
			{
				TickController->WaitForConcurrentTickAndFinalize();
				FNiagaraSystemInstance* TickInstance = TickController->GetSystemInstance_Unsafe();
				if (TickInstance && TickInstance->GetEmitters().Num() > 0)
				{
					const auto& TickEmitter = TickInstance->GetEmitters()[0];
					int32 RequestedSpawns = 0;
					PRAGMA_DISABLE_DEPRECATION_WARNINGS
					for (const auto& SpawnInfo : TickEmitter->GetSpawnInfo()) RequestedSpawns += SpawnInfo.Count;
					PRAGMA_ENABLE_DEPRECATION_WARNINGS
					Test.AddInfo(FString::Printf(TEXT("Sim tick %d: requested_spawns=%d"), Tick + 1, RequestedSpawns));
					Test.AddInfo(FString::Printf(TEXT("Sim tick %d: age=%.4f system_state=%d emitter_state=%d particles=%d"),
						Tick + 1, TickInstance->GetAge(), int32(TickInstance->GetActualExecutionState()),
						int32(TickEmitter->GetExecutionState()), TickEmitter->GetNumParticles()));
				}
			}
		}
	}

	const FNiagaraSystemInstanceControllerPtr Controller = Component->GetSystemInstanceController();
	if (!Test.TestTrue(TEXT("Controller is valid"), Controller.IsValid()))
	{
		return false;
	}
	Controller->WaitForConcurrentTickAndFinalize();
	FlushRenderingCommands();

	FNiagaraSystemInstance* SystemInstance = Controller->GetSystemInstance_Unsafe();
	if (!Test.TestNotNull(TEXT("SystemInstance is valid"), SystemInstance))
	{
		return false;
	}
	if (!Test.TestTrue(TEXT("SystemInstance has emitters"), SystemInstance->GetEmitters().Num() > 0))
	{
		return false;
	}

	const FNiagaraEmitterInstanceRef& EmitterInstance = SystemInstance->GetEmitters()[0];
	const int32 NumParticles = EmitterInstance->GetNumParticles();
	OutResult.ParticleCount = NumParticles;
	if (!Test.TestTrue(TEXT("Simulation produced actual particles (> 0)"), NumParticles > 0))
	{
		return false;
	}

	const FNiagaraDataSet& ParticleData = EmitterInstance->GetParticleData();
	const auto PosReader = FNiagaraDataSetAccessor<FNiagaraPosition>::CreateReader(ParticleData, TEXT("Position"));
	const auto VelReader = FNiagaraDataSetAccessor<FVector3f>::CreateReader(ParticleData, TEXT("Velocity"));
	const auto ColorReader = FNiagaraDataSetAccessor<FLinearColor>::CreateReader(ParticleData, TEXT("Color"));
	const auto SizeReader = FNiagaraDataSetAccessor<FVector2f>::CreateReader(ParticleData, TEXT("SpriteSize"));
	const auto LifeReader = FNiagaraDataSetAccessor<float>::CreateReader(ParticleData, TEXT("Lifetime"));
	const auto AgeReader = FNiagaraDataSetAccessor<float>::CreateReader(ParticleData, TEXT("Age"));

	if (!Test.TestTrue(TEXT("PosReader is valid"), PosReader.IsValid())
		|| !Test.TestTrue(TEXT("VelReader is valid"), VelReader.IsValid())
		|| !Test.TestTrue(TEXT("ColorReader is valid"), ColorReader.IsValid())
		|| !Test.TestTrue(TEXT("SizeReader is valid"), SizeReader.IsValid())
		|| !Test.TestTrue(TEXT("LifeReader is valid"), LifeReader.IsValid())
		|| !Test.TestTrue(TEXT("AgeReader is valid"), AgeReader.IsValid()))
	{
		return false;
	}

	float SumVz = 0.0f;
	float SumSpeed = 0.0f;
	OutResult.Particles.Empty(NumParticles);

	for (int32 i = 0; i < NumParticles; ++i)
	{
		const FVector3f Pos = PosReader.Get(i);
		const FVector3f Vel = VelReader.Get(i);
		const FLinearColor Col = ColorReader.Get(i);
		const FVector2f Sz = SizeReader.Get(i);
		const float Life = LifeReader.Get(i);
		const float Age = AgeReader.Get(i);

		if (!Test.TestTrue(TEXT("Position is finite"), !Pos.ContainsNaN())
			|| !Test.TestTrue(TEXT("Velocity is finite"), !Vel.ContainsNaN())
			|| !Test.TestTrue(TEXT("Color is finite"), FMath::IsFinite(Col.R) && FMath::IsFinite(Col.G) && FMath::IsFinite(Col.B) && FMath::IsFinite(Col.A))
			|| !Test.TestTrue(TEXT("SpriteSize is finite and positive"), !Sz.ContainsNaN() && Sz.X > 0.0f && Sz.Y > 0.0f)
			|| !Test.TestTrue(TEXT("Lifetime is finite and positive"), FMath::IsFinite(Life) && Life > 0.0f)
			|| !Test.TestTrue(TEXT("Age is finite and non-negative"), FMath::IsFinite(Age) && Age >= 0.0f))
		{
			return false;
		}

		FSimParticleSample Sample;
		Sample.Position = Pos;
		Sample.Velocity = Vel;
		Sample.Color = Col;
		Sample.SpriteSize = Sz;
		Sample.Lifetime = Life;
		Sample.Age = Age;
		OutResult.Particles.Add(Sample);

		SumVz += Vel.Z;
		SumSpeed += Vel.Size();
	}

	OutResult.MeanVz = SumVz / static_cast<float>(NumParticles);
	OutResult.MeanSpeed = SumSpeed / static_cast<float>(NumParticles);

	// Deterministic sort by Age then Vel.Z then Pos.Z
	OutResult.Particles.Sort([](const FSimParticleSample& A, const FSimParticleSample& B)
	{
		if (A.Age != B.Age)
		{
			return A.Age < B.Age;
		}
		if (A.Velocity.Z != B.Velocity.Z)
		{
			return A.Velocity.Z < B.Velocity.Z;
		}
		return A.Position.Z < B.Position.Z;
	});

	OutResult.bSuccess = true;
	return true;
}

bool SetNativeChainModuleEnabled(
	const FString& SystemObjectPath,
	const FString& EmitterName,
	const FString& Stage,
	const int32 ModuleIndex,
	const TCHAR* ExpectedScriptPath,
	const bool bEnabled,
	FString& OutErrorMessage)
{
	TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
	Req->SetStringField(TEXT("asset_path"), SystemObjectPath);
	Req->SetStringField(TEXT("emitter_name"), EmitterName);
	Req->SetStringField(TEXT("stage"), Stage);
	Req->SetNumberField(TEXT("module_index"), ModuleIndex);
	Req->SetStringField(TEXT("expected_module_script_path"), ExpectedScriptPath);
	Req->SetBoolField(TEXT("enabled"), bEnabled);
	Req->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> Result;
	const bool bOk = FVFXForgeNiagaraStructureOperations::SetModuleEnabled(Req, Result);
	if (!bOk && Result.IsValid())
	{
		Result->TryGetStringField(TEXT("error_message"), OutErrorMessage);
	}
	return bOk && Succeeded(Result);
}

bool CompareSamplesMatch(
	const FSimResult& A,
	const FSimResult& B,
	const float TolerancePosVel,
	const float ToleranceVisual,
	FString& OutDiffReason)
{
	if (!A.bSuccess || !B.bSuccess)
	{
		OutDiffReason = TEXT("One or both sample sets reported simulation failure");
		return false;
	}
	if (A.ParticleCount != B.ParticleCount || A.Particles.Num() != B.Particles.Num())
	{
		OutDiffReason = FString::Printf(TEXT("Count mismatch: %d vs %d"), A.ParticleCount, B.ParticleCount);
		return false;
	}
	if (A.ParticleCount == 0)
	{
		OutDiffReason = TEXT("Particle count is zero; cannot compare empty samples");
		return false;
	}
	for (int32 i = 0; i < A.Particles.Num(); ++i)
	{
		const FSimParticleSample& P1 = A.Particles[i];
		const FSimParticleSample& P2 = B.Particles[i];
		if (!FMath::IsNearlyEqual(P1.Age, P2.Age, 1e-4f))
		{
			OutDiffReason = FString::Printf(TEXT("Particle %d Age mismatch: %f vs %f"), i, P1.Age, P2.Age);
			return false;
		}
		if (!P1.Velocity.Equals(P2.Velocity, TolerancePosVel))
		{
			OutDiffReason = FString::Printf(TEXT("Particle %d Velocity mismatch: (%f,%f,%f) vs (%f,%f,%f)"),
				i, P1.Velocity.X, P1.Velocity.Y, P1.Velocity.Z, P2.Velocity.X, P2.Velocity.Y, P2.Velocity.Z);
			return false;
		}
		if (!P1.Position.Equals(P2.Position, TolerancePosVel))
		{
			OutDiffReason = FString::Printf(TEXT("Particle %d Position mismatch: (%f,%f,%f) vs (%f,%f,%f)"),
				i, P1.Position.X, P1.Position.Y, P1.Position.Z, P2.Position.X, P2.Position.Y, P2.Position.Z);
			return false;
		}
		if (!P1.Color.Equals(P2.Color, ToleranceVisual))
		{
			OutDiffReason = FString::Printf(TEXT("Particle %d Color mismatch"), i);
			return false;
		}
		if (!FMath::IsNearlyEqual(P1.Lifetime, P2.Lifetime, ToleranceVisual))
		{
			OutDiffReason = FString::Printf(TEXT("Particle %d Lifetime mismatch"), i);
			return false;
		}
		if (!P1.SpriteSize.Equals(P2.SpriteSize, ToleranceVisual))
		{
			OutDiffReason = FString::Printf(TEXT("Particle %d SpriteSize mismatch"), i);
			return false;
		}
	}
	return true;
}

bool VerifyNativeUpdateOrder(FNativeChainFixture& Fixture, UNiagaraSystem* System,
	const FString& EmitterName, FAutomationTestBase& Test)
{
	const TCHAR* Expected[] = { ModuleParticleState, ModuleGravityForce, ModuleDrag,
		ModuleSolveForces, ModuleScaleColor, ModuleScaleSpriteSize };
	const TArray<UNiagaraNodeFunctionCall*> Modules = Fixture.ReadStageModulesForSystem(
		System, EmitterName, ENiagaraScriptUsage::ParticleUpdateScript);
	if (!Test.TestEqual(TEXT("ParticleUpdate retains all six modules"), Modules.Num(), 6)) return false;
	for (int32 Index = 0; Index < Modules.Num(); ++Index)
	{
		if (!Test.TestNotNull(TEXT("Ordered module exists"), Modules[Index])
			|| !Test.TestEqual(FString::Printf(TEXT("ParticleUpdate order at %d"), Index),
				GetModuleScriptPath(*Modules[Index]), FString(Expected[Index]))) return false;
	}
	return true;
}

bool AddNativeChainModuleAtIndex(
	const FString& SystemObjectPath,
	const FString& EmitterName,
	const FString& Stage,
	const TCHAR* ScriptPath,
	const int32 TargetIndex,
	FString& OutErrorMessage)
{
	TSharedRef<FJsonObject> AddReq = MakeShared<FJsonObject>();
	AddReq->SetStringField(TEXT("asset_path"), SystemObjectPath);
	AddReq->SetStringField(TEXT("emitter_name"), EmitterName);
	AddReq->SetStringField(TEXT("stage"), Stage);
	AddReq->SetStringField(TEXT("module_script_path"), ScriptPath);
	if (TargetIndex != INDEX_NONE)
	{
		AddReq->SetNumberField(TEXT("target_index"), TargetIndex);
	}
	AddReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> AddRes;
	const bool bOk = FVFXForgeNiagaraStructureOperations::AddModule(AddReq, AddRes);
	if (!bOk && AddRes.IsValid())
	{
		AddRes->TryGetStringField(TEXT("error_message"), OutErrorMessage);
	}
	return bOk && Succeeded(AddRes);
}

bool FindOrLogModuleInput(
	const TSharedPtr<FJsonObject>& ReadResult,
	const FString& EmitterName,
	const FString& StageLabel,
	const FString& ModuleFunctionName,
	const FString& InputName,
	FInspectedInput& OutInput,
	FAutomationTestBase& Test)
{
	if (FindModuleInput(ReadResult, EmitterName, StageLabel, ModuleFunctionName, InputName, OutInput))
	{
		return true;
	}
	TArray<FString> Available;
	const TArray<TSharedPtr<FJsonValue>>* Emitters = nullptr;
	if (ReadResult.IsValid() && ReadResult->TryGetArrayField(TEXT("emitters"), Emitters) && Emitters)
	{
		for (const TSharedPtr<FJsonValue>& EVal : *Emitters)
		{
			const TSharedPtr<FJsonObject>* EmitterObj = nullptr;
			if (!EVal.IsValid() || !EVal->TryGetObject(EmitterObj) || !EmitterObj) continue;
			FString EName;
			if (!(*EmitterObj)->TryGetStringField(TEXT("name"), EName) || !EName.Equals(EmitterName, ESearchCase::IgnoreCase)) continue;
			const TArray<TSharedPtr<FJsonValue>>* Stages = nullptr;
			if (!(*EmitterObj)->TryGetArrayField(TEXT("stages"), Stages) || !Stages) continue;
			for (const TSharedPtr<FJsonValue>& SVal : *Stages)
			{
				const TSharedPtr<FJsonObject>* StageObj = nullptr;
				if (!SVal.IsValid() || !SVal->TryGetObject(StageObj) || !StageObj) continue;
				FString SLabel;
				if (!(*StageObj)->TryGetStringField(TEXT("stage"), SLabel) || !SLabel.Equals(StageLabel, ESearchCase::IgnoreCase)) continue;
				const TArray<TSharedPtr<FJsonValue>>* Modules = nullptr;
				if (!(*StageObj)->TryGetArrayField(TEXT("modules"), Modules) || !Modules) continue;
				for (const TSharedPtr<FJsonValue>& MVal : *Modules)
				{
					const TSharedPtr<FJsonObject>* ModObj = nullptr;
					if (!MVal.IsValid() || !MVal->TryGetObject(ModObj) || !ModObj) continue;
					FString MFn;
					if (!(*ModObj)->TryGetStringField(TEXT("function_name"), MFn) || !MFn.Equals(ModuleFunctionName, ESearchCase::IgnoreCase)) continue;
					const TArray<TSharedPtr<FJsonValue>>* Inputs = nullptr;
					if (!(*ModObj)->TryGetArrayField(TEXT("inputs"), Inputs) || !Inputs) continue;
					for (const TSharedPtr<FJsonValue>& IVal : *Inputs)
					{
						const TSharedPtr<FJsonObject>* InputObj = nullptr;
						if (!IVal.IsValid() || !IVal->TryGetObject(InputObj) || !InputObj) continue;
						FString IName;
						if ((*InputObj)->TryGetStringField(TEXT("name"), IName))
						{
							Available.Add(IName);
						}
					}
				}
			}
		}
	}
	Test.AddError(FString::Printf(TEXT("Module '%s' input '%s' not found. Available inputs (%d): %s"),
		*ModuleFunctionName, *InputName, Available.Num(), *FString::Join(Available, TEXT(", "))));
	return false;
}

bool VerifyNativeCollisionUpdateOrder(FNativeChainFixture& Fixture, UNiagaraSystem* System,
	const FString& EmitterName, FAutomationTestBase& Test)
{
	const TCHAR* Expected[] = { ModuleParticleState, ModuleGravityForce, ModuleDrag, ModuleCollision,
		ModuleSolveForces, ModuleScaleColor, ModuleScaleSpriteSize };
	const TArray<UNiagaraNodeFunctionCall*> Modules = Fixture.ReadStageModulesForSystem(
		System, EmitterName, ENiagaraScriptUsage::ParticleUpdateScript);
	if (!Test.TestEqual(TEXT("ParticleUpdate retains all seven modules"), Modules.Num(), 7)) return false;
	for (int32 Index = 0; Index < Modules.Num(); ++Index)
	{
		if (!Test.TestNotNull(TEXT("Ordered module exists"), Modules[Index])
			|| !Test.TestEqual(FString::Printf(TEXT("ParticleUpdate order at %d"), Index),
				GetModuleScriptPath(*Modules[Index]), FString(Expected[Index]))) return false;
	}
	return true;
}
} // namespace VFXForgeNiagaraNativeChainTest

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNativeChainIntegrationTest,
	"VFXForge.Niagara.NativeChainIntegration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNativeChainIntegrationTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraNativeChainTest;

	FNativeChainFixture Fixture;
	const FString EmitterName = TEXT("CPUChain");
	const FString SystemPackagePath = Fixture.ScratchFolder / TEXT("NS_NativeChain");
	Fixture.SystemObjectPath = SystemPackagePath + TEXT(".NS_NativeChain");
	const FString EmitterPackagePath = Fixture.ScratchFolder / TEXT("NE_BlankCPU");
	Fixture.EmitterObjectPath = EmitterPackagePath + TEXT(".NE_BlankCPU");

	// Step 1: Create system in memory (save_asset = false)
	TSharedRef<FJsonObject> CreateSysReq = MakeShared<FJsonObject>();
	CreateSysReq->SetStringField(TEXT("asset_path"), SystemPackagePath);
	CreateSysReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> Result;
	if (!TestTrue(TEXT("CreateSystem succeeds"), FVFXForgeNiagaraStructureOperations::CreateSystem(CreateSysReq, Result))
		|| !TestTrue(TEXT("CreateSystem reports success"), Succeeded(Result)))
	{
		return false;
	}
	Fixture.System = Fixture.Track<UNiagaraSystem>(Fixture.SystemObjectPath);
	if (!TestNotNull(TEXT("System resolves by object path"), Fixture.System))
	{
		return false;
	}

	// Step 2: Create blank emitter asset (add_default_modules_and_renderer = false)
	TSharedRef<FJsonObject> CreateEmitReq = MakeShared<FJsonObject>();
	CreateEmitReq->SetStringField(TEXT("asset_path"), EmitterPackagePath);
	CreateEmitReq->SetBoolField(TEXT("add_default_modules_and_renderer"), false);
	CreateEmitReq->SetBoolField(TEXT("save_asset"), false);
	Result.Reset();
	if (!TestTrue(TEXT("CreateEmitter blank succeeds"), FVFXForgeNiagaraStructureOperations::CreateEmitter(CreateEmitReq, Result))
		|| !TestTrue(TEXT("CreateEmitter reports success"), Succeeded(Result)))
	{
		return false;
	}
	Fixture.Emitter = Fixture.Track<UNiagaraEmitter>(Fixture.EmitterObjectPath);
	if (!TestNotNull(TEXT("Emitter resolves by object path"), Fixture.Emitter))
	{
		return false;
	}

	// Step 3: Add blank emitter instance to system
	TSharedRef<FJsonObject> AddEmitReq = MakeShared<FJsonObject>();
	AddEmitReq->SetStringField(TEXT("asset_path"), Fixture.SystemObjectPath);
	AddEmitReq->SetStringField(TEXT("source_emitter_path"), Fixture.EmitterObjectPath);
	AddEmitReq->SetStringField(TEXT("emitter_name"), EmitterName);
	AddEmitReq->SetBoolField(TEXT("save_asset"), false);
	Result.Reset();
	if (!TestTrue(TEXT("AddEmitter succeeds"), FVFXForgeNiagaraStructureOperations::AddEmitter(AddEmitReq, Result))
		|| !TestTrue(TEXT("AddEmitter reports success"), Succeeded(Result)))
	{
		return false;
	}

	// Explicitly verify SimTarget is CPUSim and exposed version is valid
	if (!TestEqual(TEXT("Exactly one emitter attached"), Fixture.System->GetEmitterHandles().Num(), 1)) return false;
	const FVersionedNiagaraEmitter Instance = Fixture.System->GetEmitterHandles()[0].GetInstance();
	const FVersionedNiagaraEmitterData* EmitterData = Instance.Emitter ? Instance.GetEmitterData() : nullptr;
	if (!TestNotNull(TEXT("EmitterData exists on instance"), EmitterData))
	{
		return false;
	}
	TestEqual(TEXT("SimTarget is strictly CPUSim"), EmitterData->SimTarget, ENiagaraSimTarget::CPUSim);
	TestTrue(TEXT("Emitter exposed version is valid"), Instance.Emitter->GetExposedVersion().VersionGuid.IsValid());

	// Step 4: Sequentially assemble all 11 modules into exact stage stack locations
	auto AddMod = [&](const FString& Stage, const TCHAR* ScriptPath, int32 TargetIndex = INDEX_NONE) -> bool
	{
		TSharedRef<FJsonObject> AddReq = MakeShared<FJsonObject>();
		AddReq->SetStringField(TEXT("asset_path"), Fixture.SystemObjectPath);
		AddReq->SetStringField(TEXT("emitter_name"), EmitterName);
		AddReq->SetStringField(TEXT("stage"), Stage);
		AddReq->SetStringField(TEXT("module_script_path"), ScriptPath);
		if (TargetIndex != INDEX_NONE)
		{
			AddReq->SetNumberField(TEXT("target_index"), TargetIndex);
		}
		AddReq->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> AddRes;
		const bool bOk = FVFXForgeNiagaraStructureOperations::AddModule(AddReq, AddRes);
		if (!bOk)
		{
			AddError(FString::Printf(TEXT("AddModule %s to %s failed: %s"), ScriptPath, *Stage,
				AddRes.IsValid() ? *AddRes->GetStringField(TEXT("error_message")) : TEXT("unknown")));
		}
		return bOk && Succeeded(AddRes);
	};

	// 2 EmitterUpdate modules
	if (!TestTrue(TEXT("Add EmitterState"), AddMod(TEXT("EmitterUpdate"), ModuleEmitterState))) return false;
	if (!TestTrue(TEXT("Add SpawnRate"), AddMod(TEXT("EmitterUpdate"), ModuleSpawnRate))) return false;

	// In ParticleUpdate, establish lifecycle and solver provider first so force/velocity post-dependencies are satisfied
	if (!TestTrue(TEXT("Add ParticleState"), AddMod(TEXT("ParticleUpdate"), ModuleParticleState))) return false;
	if (!TestTrue(TEXT("Add SolveForcesAndVelocity"), AddMod(TEXT("ParticleUpdate"), ModuleSolveForces))) return false;
	if (!TestTrue(TEXT("Add ScaleColor"), AddMod(TEXT("ParticleUpdate"), ModuleScaleColor))) return false;
	if (!TestTrue(TEXT("Add ScaleSpriteSize"), AddMod(TEXT("ParticleUpdate"), ModuleScaleSpriteSize))) return false;
	// Explicitly insert forces before SolveForcesAndVelocity
	if (!TestTrue(TEXT("Add GravityForce"), AddMod(TEXT("ParticleUpdate"), ModuleGravityForce, 1))) return false;
	if (!TestTrue(TEXT("Add Drag"), AddMod(TEXT("ParticleUpdate"), ModuleDrag, 2))) return false;

	// 3 ParticleSpawn modules (AddVelocity post-dependency on SolveForcesAndVelocity is now satisfied)
	if (!TestTrue(TEXT("Add InitializeParticle V2"), AddMod(TEXT("ParticleSpawn"), ModuleInitializeParticle))) return false;
	if (!TestTrue(TEXT("Add ShapeLocation V2"), AddMod(TEXT("ParticleSpawn"), ModuleShapeLocation))) return false;
	if (!TestTrue(TEXT("Add AddVelocity"), AddMod(TEXT("ParticleSpawn"), ModuleAddVelocity))) return false;

	// Step 5: Add Sprite Renderer
	TSharedRef<FJsonObject> AddRendReq = MakeShared<FJsonObject>();
	AddRendReq->SetStringField(TEXT("asset_path"), Fixture.SystemObjectPath);
	AddRendReq->SetStringField(TEXT("emitter_name"), EmitterName);
	AddRendReq->SetStringField(TEXT("renderer_type"), TEXT("sprite"));
	AddRendReq->SetBoolField(TEXT("save_asset"), false);
	Result.Reset();
	if (!TestTrue(TEXT("AddRenderer sprite succeeds"), FVFXForgeNiagaraRendererOperations::AddRenderer(AddRendReq, Result))
		|| !TestTrue(TEXT("AddRenderer reports success"), Succeeded(Result)))
	{
		return false;
	}

	// Step 6: Verify Stack Topology, Module Order, Enabled States, and Renderer Material
	TArray<UNiagaraNodeFunctionCall*> EmitterUpdateMods =
		Fixture.ReadStageModules(EmitterName, ENiagaraScriptUsage::EmitterUpdateScript);
	TestEqual(TEXT("EmitterUpdate module count is 2"), EmitterUpdateMods.Num(), 2);
	if (EmitterUpdateMods.Num() == 2)
	{
		TestTrue(TEXT("EmitterState is enabled"), EmitterUpdateMods[0]->IsNodeEnabled());
		TestEqual(TEXT("EmitterState path"), GetModuleScriptPath(*EmitterUpdateMods[0]), FString(ModuleEmitterState));
		TestTrue(TEXT("SpawnRate is enabled"), EmitterUpdateMods[1]->IsNodeEnabled());
		TestEqual(TEXT("SpawnRate path"), GetModuleScriptPath(*EmitterUpdateMods[1]), FString(ModuleSpawnRate));
	}

	TArray<UNiagaraNodeFunctionCall*> ParticleSpawnMods =
		Fixture.ReadStageModules(EmitterName, ENiagaraScriptUsage::ParticleSpawnScript);
	TestEqual(TEXT("ParticleSpawn module count is 3"), ParticleSpawnMods.Num(), 3);
	if (ParticleSpawnMods.Num() == 3)
	{
		TestTrue(TEXT("InitializeParticle is enabled"), ParticleSpawnMods[0]->IsNodeEnabled());
		TestEqual(TEXT("InitializeParticle path"), GetModuleScriptPath(*ParticleSpawnMods[0]), FString(ModuleInitializeParticle));
		TestTrue(TEXT("ShapeLocation is enabled"), ParticleSpawnMods[1]->IsNodeEnabled());
		TestEqual(TEXT("ShapeLocation path"), GetModuleScriptPath(*ParticleSpawnMods[1]), FString(ModuleShapeLocation));
		TestTrue(TEXT("AddVelocity is enabled"), ParticleSpawnMods[2]->IsNodeEnabled());
		TestEqual(TEXT("AddVelocity path"), GetModuleScriptPath(*ParticleSpawnMods[2]), FString(ModuleAddVelocity));
	}

	TArray<UNiagaraNodeFunctionCall*> ParticleUpdateMods =
		Fixture.ReadStageModules(EmitterName, ENiagaraScriptUsage::ParticleUpdateScript);
	TestEqual(TEXT("ParticleUpdate module count is 6"), ParticleUpdateMods.Num(), 6);
	if (ParticleUpdateMods.Num() == 6)
	{
		TestTrue(TEXT("ParticleState is enabled"), ParticleUpdateMods[0]->IsNodeEnabled());
		TestEqual(TEXT("ParticleState path"), GetModuleScriptPath(*ParticleUpdateMods[0]), FString(ModuleParticleState));
		TestTrue(TEXT("GravityForce is enabled"), ParticleUpdateMods[1]->IsNodeEnabled());
		TestEqual(TEXT("GravityForce path"), GetModuleScriptPath(*ParticleUpdateMods[1]), FString(ModuleGravityForce));
		TestTrue(TEXT("Drag is enabled"), ParticleUpdateMods[2]->IsNodeEnabled());
		TestEqual(TEXT("Drag path"), GetModuleScriptPath(*ParticleUpdateMods[2]), FString(ModuleDrag));
		TestTrue(TEXT("SolveForces is enabled"), ParticleUpdateMods[3]->IsNodeEnabled());
		TestEqual(TEXT("SolveForces path"), GetModuleScriptPath(*ParticleUpdateMods[3]), FString(ModuleSolveForces));
		TestTrue(TEXT("ScaleColor is enabled"), ParticleUpdateMods[4]->IsNodeEnabled());
		TestEqual(TEXT("ScaleColor path"), GetModuleScriptPath(*ParticleUpdateMods[4]), FString(ModuleScaleColor));
		TestTrue(TEXT("ScaleSpriteSize is enabled"), ParticleUpdateMods[5]->IsNodeEnabled());
		TestEqual(TEXT("ScaleSpriteSize path"), GetModuleScriptPath(*ParticleUpdateMods[5]), FString(ModuleScaleSpriteSize));
	}

	// Verify renderer count and default sprite material
	TestEqual(TEXT("Renderer count is 1"), EmitterData->GetRenderers().Num(), 1);
	UNiagaraSpriteRendererProperties* SpriteProp = EmitterData->GetRenderers().Num() > 0
		? Cast<UNiagaraSpriteRendererProperties>(EmitterData->GetRenderers()[0])
		: nullptr;
	TestNotNull(TEXT("Renderer is UNiagaraSpriteRendererProperties"), SpriteProp);
	TestNotNull(TEXT("Default sprite material is assigned"), SpriteProp ? SpriteProp->Material.Get() : nullptr);

	// Step 7: Inspect actual declared inputs using ReadModuleInputs
	FVFXForgeNiagaraInspection::FModuleInputQuery Query;
	Query.AssetPath = Fixture.SystemObjectPath;
	Query.EmitterName = EmitterName;
	Query.MaxModules = 64;
	Query.MaxInputsPerModule = 128;
	TSharedPtr<FJsonObject> InitialInspection;
	if (!TestTrue(TEXT("ReadModuleInputs succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, InitialInspection)))
	{
		return false;
	}

	// Step 8: Author representative inputs across stages
	auto AuthorInput = [&](const FString& Stage, const FString& ModName, const FString& InName,
		const FString& InType, const TSharedPtr<FJsonValue>& InVal) -> bool
	{
		TSharedRef<FJsonObject> SetReq = MakeShared<FJsonObject>();
		SetReq->SetStringField(TEXT("asset_path"), Fixture.SystemObjectPath);
		SetReq->SetStringField(TEXT("emitter_name"), EmitterName);
		SetReq->SetStringField(TEXT("stage"), Stage);
		SetReq->SetStringField(TEXT("module_name"), ModName);
		SetReq->SetStringField(TEXT("input_name"), InName);
		SetReq->SetStringField(TEXT("input_type"), InType);
		SetReq->SetField(TEXT("value"), InVal);
		SetReq->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> SetRes;
		const bool bOk = FVFXForgeNiagaraModuleInputOperations::SetModuleInput(SetReq, SetRes);
		if (!bOk)
		{
			AddError(FString::Printf(TEXT("SetModuleInput %s.%s (%s) failed: %s"), *ModName, *InName, *InType,
				SetRes.IsValid() ? *SetRes->GetStringField(TEXT("error_message")) : TEXT("unknown")));
		}
		return bOk && Succeeded(SetRes);
	};

	// 8a. EmitterUpdate: SpawnRate float = 75.0
	FInspectedInput FoundSpawnRate;
	if (!TestTrue(TEXT("Declared input SpawnRate found"),
		FindModuleInput(InitialInspection, EmitterName, TEXT("EmitterUpdate"), TEXT("SpawnRate"), TEXT("SpawnRate"), FoundSpawnRate)))
	{
		return false;
	}
	TestEqual(TEXT("SpawnRate write_type is float"), FoundSpawnRate.WriteType, FString(TEXT("float")));
	TestTrue(TEXT("Author SpawnRate"), AuthorInput(TEXT("EmitterUpdate"), TEXT("SpawnRate"),
		FoundSpawnRate.Name, TEXT("float"), MakeShared<FJsonValueNumber>(75.0)));

	// 8b. ParticleSpawn: Lifetime float = 3.5
	FInspectedInput FoundLifetime;
	if (!TestTrue(TEXT("Declared input Lifetime found"),
		FindModuleInput(InitialInspection, EmitterName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime"), FoundLifetime)))
	{
		return false;
	}
	TestEqual(TEXT("Lifetime write_type is float"), FoundLifetime.WriteType, FString(TEXT("float")));
	TestTrue(TEXT("Author Lifetime"), AuthorInput(TEXT("ParticleSpawn"), TEXT("InitializeParticle"),
		FoundLifetime.Name, TEXT("float"), MakeShared<FJsonValueNumber>(3.5)));

	// 8c. ParticleSpawn: ShapeLocation static enum Shape Primitive
	FInspectedInput FoundShapePrimitive;
	if (!TestTrue(TEXT("Declared static switch Shape Primitive found"),
		FindModuleInput(InitialInspection, EmitterName, TEXT("ParticleSpawn"), TEXT("ShapeLocation"), TEXT("Shape Primitive"), FoundShapePrimitive)))
	{
		return false;
	}
	TestTrue(TEXT("Shape Primitive is static switch pin"), FoundShapePrimitive.bIsStaticSwitch);
	TestEqual(TEXT("Shape Primitive write_type is enum"), FoundShapePrimitive.WriteType, FString(TEXT("enum")));
	// Read actual entry from reader without guessing; switch to valid alternative "Torus"
	TestTrue(TEXT("Author Shape Primitive static enum Torus"), AuthorInput(TEXT("ParticleSpawn"), TEXT("ShapeLocation"),
		FoundShapePrimitive.Name, TEXT("enum"), MakeShared<FJsonValueString>(TEXT("Torus"))));

	// 8d. ParticleSpawn: AddVelocity Velocity vec3 = {x: 0, y: 0, z: 250}
	FInspectedInput FoundVelocity;
	if (!TestTrue(TEXT("Declared input Velocity found"),
		FindModuleInput(InitialInspection, EmitterName, TEXT("ParticleSpawn"), TEXT("AddVelocity"), TEXT("Velocity"), FoundVelocity)))
	{
		return false;
	}
	TestEqual(TEXT("Velocity write_type is vec3"), FoundVelocity.WriteType, FString(TEXT("vec3")));
	TSharedRef<FJsonObject> VelVal = MakeShared<FJsonObject>();
	VelVal->SetNumberField(TEXT("x"), 0.0);
	VelVal->SetNumberField(TEXT("y"), 0.0);
	VelVal->SetNumberField(TEXT("z"), 250.0);
	TestTrue(TEXT("Author Velocity vec3"), AuthorInput(TEXT("ParticleSpawn"), TEXT("AddVelocity"),
		FoundVelocity.Name, TEXT("vec3"), MakeShared<FJsonValueObject>(VelVal)));

	// 8e. ParticleUpdate: GravityForce Gravity vec3 = {x: 0, y: 0, z: -980}
	FInspectedInput FoundGravity;
	if (!TestTrue(TEXT("Declared input Gravity found"),
		FindModuleInput(InitialInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("GravityForce"), TEXT("Gravity"), FoundGravity)))
	{
		return false;
	}
	TestEqual(TEXT("Gravity write_type is vec3"), FoundGravity.WriteType, FString(TEXT("vec3")));
	TSharedRef<FJsonObject> GravVal = MakeShared<FJsonObject>();
	GravVal->SetNumberField(TEXT("x"), 0.0);
	GravVal->SetNumberField(TEXT("y"), 0.0);
	GravVal->SetNumberField(TEXT("z"), -980.0);
	TestTrue(TEXT("Author Gravity vec3"), AuthorInput(TEXT("ParticleUpdate"), TEXT("GravityForce"),
		FoundGravity.Name, TEXT("vec3"), MakeShared<FJsonValueObject>(GravVal)));

	// 8f. ParticleUpdate: GravityForce static enum Coordinate Space = "World"
	FInspectedInput FoundCoordSpace;
	if (!TestTrue(TEXT("Declared static switch Coordinate Space found"),
		FindModuleInput(InitialInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("GravityForce"), TEXT("Coordinate Space"), FoundCoordSpace)))
	{
		return false;
	}
	TestTrue(TEXT("Coordinate Space is static switch pin"), FoundCoordSpace.bIsStaticSwitch);
	TestEqual(TEXT("Coordinate Space write_type is enum"), FoundCoordSpace.WriteType, FString(TEXT("enum")));
	TestTrue(TEXT("Author Coordinate Space static enum World"), AuthorInput(TEXT("ParticleUpdate"), TEXT("GravityForce"),
		FoundCoordSpace.Name, TEXT("enum"), MakeShared<FJsonValueString>(TEXT("World"))));

	// 8g. ParticleUpdate: Drag float = 1.25
	FInspectedInput FoundDrag;
	if (!TestTrue(TEXT("Declared input Drag found"),
		FindModuleInput(InitialInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("Drag"), TEXT("Drag"), FoundDrag)))
	{
		return false;
	}
	TestEqual(TEXT("Drag write_type is float"), FoundDrag.WriteType, FString(TEXT("float")));
	TestTrue(TEXT("Author Drag"), AuthorInput(TEXT("ParticleUpdate"), TEXT("Drag"),
		FoundDrag.Name, TEXT("float"), MakeShared<FJsonValueNumber>(1.25)));

	// 8h. ParticleUpdate: ScaleColor Scale RGB vec3 = {x: 1, y: 0.5, z: 0.25}
	FInspectedInput FoundScaleRGB;
	if (!TestTrue(TEXT("Declared input Scale RGB found"),
		FindModuleInput(InitialInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("ScaleColor"), TEXT("Scale RGB"), FoundScaleRGB)))
	{
		return false;
	}
	TestEqual(TEXT("Scale RGB write_type is vec3"), FoundScaleRGB.WriteType, FString(TEXT("vec3")));
	TSharedRef<FJsonObject> ColorVal = MakeShared<FJsonObject>();
	ColorVal->SetNumberField(TEXT("x"), 1.0);
	ColorVal->SetNumberField(TEXT("y"), 0.5);
	ColorVal->SetNumberField(TEXT("z"), 0.25);
	TestTrue(TEXT("Author Scale RGB vec3"), AuthorInput(TEXT("ParticleUpdate"), TEXT("ScaleColor"),
		FoundScaleRGB.Name, TEXT("vec3"), MakeShared<FJsonValueObject>(ColorVal)));

	// 8i. ParticleUpdate: ScaleSpriteSize Scale Factor vec2 = {x: 2.0, y: 3.0}
	FInspectedInput FoundScaleFactor;
	if (!TestTrue(TEXT("Declared input Scale Factor found"),
		FindModuleInput(InitialInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("ScaleSpriteSize"), TEXT("Scale Factor"), FoundScaleFactor)))
	{
		return false;
	}
	TestEqual(TEXT("Scale Factor write_type is vec2"), FoundScaleFactor.WriteType, FString(TEXT("vec2")));
	TSharedRef<FJsonObject> SizeVal = MakeShared<FJsonObject>();
	SizeVal->SetNumberField(TEXT("x"), 2.0);
	SizeVal->SetNumberField(TEXT("y"), 3.0);
	TestTrue(TEXT("Author Scale Factor vec2"), AuthorInput(TEXT("ParticleUpdate"), TEXT("ScaleSpriteSize"),
		FoundScaleFactor.Name, TEXT("vec2"), MakeShared<FJsonValueObject>(SizeVal)));

	// Step 9: Authoritative readback after full authoring
	auto VerifyAuthoredInputs = [&](const TSharedPtr<FJsonObject>& ReadData, const FString& ContextLabel) -> bool
	{
		FInspectedInput InCheck;

		// SpawnRate: 75.0
		if (!FindModuleInput(ReadData, EmitterName, TEXT("EmitterUpdate"), TEXT("SpawnRate"), TEXT("SpawnRate"), InCheck)) return false;
		double VSpawnRate = 0.0;
		if (!InCheck.Value.IsValid() || !InCheck.Value->TryGetNumber(VSpawnRate) || VSpawnRate != 75.0) return false;

		// Lifetime: 3.5
		if (!FindModuleInput(ReadData, EmitterName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime"), InCheck)) return false;
		double VLife = 0.0;
		if (!InCheck.Value.IsValid() || !InCheck.Value->TryGetNumber(VLife) || VLife != 3.5) return false;

		// Shape Primitive: Torus
		if (!FindModuleInput(ReadData, EmitterName, TEXT("ParticleSpawn"), TEXT("ShapeLocation"), TEXT("Shape Primitive"), InCheck)) return false;
		const TSharedPtr<FJsonObject>* ShapeObj = nullptr;
		FString ShapeEntry;
		if (!InCheck.Value.IsValid() || !InCheck.Value->TryGetObject(ShapeObj) || !ShapeObj
			|| (!(*ShapeObj)->TryGetStringField(TEXT("display_name"), ShapeEntry) && !(*ShapeObj)->TryGetStringField(TEXT("name"), ShapeEntry))
			|| !ShapeEntry.Equals(TEXT("Torus"), ESearchCase::IgnoreCase)) return false;

		// Velocity: all authored components must survive.
		if (!FindModuleInput(ReadData, EmitterName, TEXT("ParticleSpawn"), TEXT("AddVelocity"), TEXT("Velocity"), InCheck)) return false;
		const TSharedPtr<FJsonObject>* VelObj = nullptr;
		double Vx = 0.0, Vy = 0.0, Vz = 0.0;
		if (!InCheck.Value.IsValid() || !InCheck.Value->TryGetObject(VelObj) || !VelObj
			|| !(*VelObj)->TryGetNumberField(TEXT("x"), Vx) || !(*VelObj)->TryGetNumberField(TEXT("y"), Vy)
			|| !(*VelObj)->TryGetNumberField(TEXT("z"), Vz) || Vx != 0.0 || Vy != 0.0 || Vz != 250.0) return false;

		// Gravity: z = -980.0
		if (!FindModuleInput(ReadData, EmitterName, TEXT("ParticleUpdate"), TEXT("GravityForce"), TEXT("Gravity"), InCheck)) return false;
		const TSharedPtr<FJsonObject>* GravObj = nullptr;
		double Gx = 0.0, Gy = 0.0, Gz = 0.0;
		if (!InCheck.Value.IsValid() || !InCheck.Value->TryGetObject(GravObj) || !GravObj
			|| !(*GravObj)->TryGetNumberField(TEXT("x"), Gx) || !(*GravObj)->TryGetNumberField(TEXT("y"), Gy)
			|| !(*GravObj)->TryGetNumberField(TEXT("z"), Gz) || Gx != 0.0 || Gy != 0.0 || Gz != -980.0) return false;

		// Coordinate Space: World
		if (!FindModuleInput(ReadData, EmitterName, TEXT("ParticleUpdate"), TEXT("GravityForce"), TEXT("Coordinate Space"), InCheck)) return false;
		const TSharedPtr<FJsonObject>* CoordObj = nullptr;
		FString CoordEntry;
		if (!InCheck.Value.IsValid() || !InCheck.Value->TryGetObject(CoordObj) || !CoordObj
			|| (!(*CoordObj)->TryGetStringField(TEXT("display_name"), CoordEntry) && !(*CoordObj)->TryGetStringField(TEXT("name"), CoordEntry))
			|| !CoordEntry.Equals(TEXT("World"), ESearchCase::IgnoreCase)) return false;

		// Drag: 1.25
		if (!FindModuleInput(ReadData, EmitterName, TEXT("ParticleUpdate"), TEXT("Drag"), TEXT("Drag"), InCheck)) return false;
		double VDrag = 0.0;
		if (!InCheck.Value.IsValid() || !InCheck.Value->TryGetNumber(VDrag) || VDrag != 1.25) return false;

		// Scale RGB: x = 1.0, y = 0.5, z = 0.25
		if (!FindModuleInput(ReadData, EmitterName, TEXT("ParticleUpdate"), TEXT("ScaleColor"), TEXT("Scale RGB"), InCheck)) return false;
		const TSharedPtr<FJsonObject>* ColorObj = nullptr;
		double Cr = 0.0, Cg = 0.0, Cb = 0.0;
		if (!InCheck.Value.IsValid() || !InCheck.Value->TryGetObject(ColorObj) || !ColorObj
			|| !(*ColorObj)->TryGetNumberField(TEXT("x"), Cr) || !(*ColorObj)->TryGetNumberField(TEXT("y"), Cg) || !(*ColorObj)->TryGetNumberField(TEXT("z"), Cb)
			|| Cr != 1.0 || Cg != 0.5 || Cb != 0.25) return false;

		// Scale Factor: x = 2.0, y = 3.0
		if (!FindModuleInput(ReadData, EmitterName, TEXT("ParticleUpdate"), TEXT("ScaleSpriteSize"), TEXT("Scale Factor"), InCheck)) return false;
		const TSharedPtr<FJsonObject>* SizeObj = nullptr;
		double Sx = 0.0, Sy = 0.0;
		if (!InCheck.Value.IsValid() || !InCheck.Value->TryGetObject(SizeObj) || !SizeObj
			|| !(*SizeObj)->TryGetNumberField(TEXT("x"), Sx) || !(*SizeObj)->TryGetNumberField(TEXT("y"), Sy)
			|| Sx != 2.0 || Sy != 3.0) return false;

		return true;
	};

	TSharedPtr<FJsonObject> PostAuthorInspection;
	TestTrue(TEXT("ReadModuleInputs post-author succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, PostAuthorInspection));
	TestTrue(TEXT("All authored inputs read back accurately"), VerifyAuthoredInputs(PostAuthorInspection, TEXT("post-author")));

	// Step 10: Structural Force Swap (Move Drag from index 2 to index 1)
	// Current ParticleUpdate stack:
	// 0: ParticleState, 1: GravityForce, 2: Drag, 3: SolveForces, 4: ScaleColor, 5: ScaleSpriteSize
	TSharedRef<FJsonObject> SwapReq = MakeShared<FJsonObject>();
	SwapReq->SetStringField(TEXT("asset_path"), Fixture.SystemObjectPath);
	SwapReq->SetStringField(TEXT("emitter_name"), EmitterName);
	SwapReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	SwapReq->SetNumberField(TEXT("module_index"), 2);
	SwapReq->SetNumberField(TEXT("target_index"), 1);
	SwapReq->SetStringField(TEXT("expected_module_script_path"), ModuleDrag);
	SwapReq->SetBoolField(TEXT("save_asset"), false);
	Result.Reset();
	TestTrue(TEXT("MoveModule force swap succeeds"), FVFXForgeNiagaraStructureOperations::MoveModule(SwapReq, Result));
	TestTrue(TEXT("MoveModule force swap reports success"), Succeeded(Result));

	// Verify new order: 0: ParticleState, 1: Drag, 2: GravityForce, 3: SolveForces...
	ParticleUpdateMods = Fixture.ReadStageModules(EmitterName, ENiagaraScriptUsage::ParticleUpdateScript);
	TestEqual(TEXT("ParticleUpdate count remains 6 after swap"), ParticleUpdateMods.Num(), 6);
	if (ParticleUpdateMods.Num() == 6)
	{
		TestEqual(TEXT("Swapped index 1 is Drag"), GetModuleScriptPath(*ParticleUpdateMods[1]), FString(ModuleDrag));
		TestEqual(TEXT("Swapped index 2 is GravityForce"), GetModuleScriptPath(*ParticleUpdateMods[2]), FString(ModuleGravityForce));
		TestEqual(TEXT("Solver remains at index 3 strictly after forces"), GetModuleScriptPath(*ParticleUpdateMods[3]), FString(ModuleSolveForces));
	}

	// Verify authored inputs survive structural reordering
	TSharedPtr<FJsonObject> PostSwapInspection;
	TestTrue(TEXT("ReadModuleInputs post-swap succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, PostSwapInspection));
	TestTrue(TEXT("All authored inputs preserved after force swap"), VerifyAuthoredInputs(PostSwapInspection, TEXT("post-swap")));

	// Step 11: Force Restoration (Move Drag from index 1 back to index 2)
	TSharedRef<FJsonObject> RestoreReq = MakeShared<FJsonObject>();
	RestoreReq->SetStringField(TEXT("asset_path"), Fixture.SystemObjectPath);
	RestoreReq->SetStringField(TEXT("emitter_name"), EmitterName);
	RestoreReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	RestoreReq->SetNumberField(TEXT("module_index"), 1);
	RestoreReq->SetNumberField(TEXT("target_index"), 2);
	RestoreReq->SetStringField(TEXT("expected_module_script_path"), ModuleDrag);
	RestoreReq->SetBoolField(TEXT("save_asset"), false);
	Result.Reset();
	TestTrue(TEXT("MoveModule force restoration succeeds"), FVFXForgeNiagaraStructureOperations::MoveModule(RestoreReq, Result));
	TestTrue(TEXT("MoveModule force restoration reports success"), Succeeded(Result));

	// Verify restored order: 1: GravityForce, 2: Drag, 3: SolveForces...
	ParticleUpdateMods = Fixture.ReadStageModules(EmitterName, ENiagaraScriptUsage::ParticleUpdateScript);
	TestEqual(TEXT("ParticleUpdate count remains 6 after restoration"), ParticleUpdateMods.Num(), 6);
	if (ParticleUpdateMods.Num() == 6)
	{
		TestEqual(TEXT("Restored index 1 is GravityForce"), GetModuleScriptPath(*ParticleUpdateMods[1]), FString(ModuleGravityForce));
		TestEqual(TEXT("Restored index 2 is Drag"), GetModuleScriptPath(*ParticleUpdateMods[2]), FString(ModuleDrag));
		TestEqual(TEXT("Restored index 3 is SolveForces"), GetModuleScriptPath(*ParticleUpdateMods[3]), FString(ModuleSolveForces));
	}

	// Verify authored inputs survive restoration
	TSharedPtr<FJsonObject> PostRestoreInspection;
	TestTrue(TEXT("ReadModuleInputs post-restore succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, PostRestoreInspection));
	TestTrue(TEXT("All authored inputs preserved after force restoration"), VerifyAuthoredInputs(PostRestoreInspection, TEXT("post-restore")));

	// Step 12: Stale Guard Refusal
	// Pass module_index 2 (Drag) with mismatched expected_module_script_path (ModuleSolveForces)
	TSharedRef<FJsonObject> StaleReq = MakeShared<FJsonObject>();
	StaleReq->SetStringField(TEXT("asset_path"), Fixture.SystemObjectPath);
	StaleReq->SetStringField(TEXT("emitter_name"), EmitterName);
	StaleReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	StaleReq->SetNumberField(TEXT("module_index"), 2);
	StaleReq->SetNumberField(TEXT("target_index"), 1);
	StaleReq->SetStringField(TEXT("expected_module_script_path"), ModuleSolveForces);
	StaleReq->SetBoolField(TEXT("save_asset"), false);
	Result.Reset();
	TestFalse(TEXT("Stale MoveModule is refused"), FVFXForgeNiagaraStructureOperations::MoveModule(StaleReq, Result));
	TestEqual(TEXT("Stale error code is PRECONDITION_FAILED"), ErrorCode(Result), FString(TEXT("PRECONDITION_FAILED")));

	// Assert exact order is strictly untouched after refusal
	ParticleUpdateMods = Fixture.ReadStageModules(EmitterName, ENiagaraScriptUsage::ParticleUpdateScript);
	TestEqual(TEXT("ParticleUpdate count untouched"), ParticleUpdateMods.Num(), 6);
	if (ParticleUpdateMods.Num() == 6)
	{
		TestEqual(TEXT("Index 0 remains ParticleState after stale refusal"), GetModuleScriptPath(*ParticleUpdateMods[0]), FString(ModuleParticleState));
		TestEqual(TEXT("Index 1 remains GravityForce after stale refusal"), GetModuleScriptPath(*ParticleUpdateMods[1]), FString(ModuleGravityForce));
		TestEqual(TEXT("Index 2 remains Drag after stale refusal"), GetModuleScriptPath(*ParticleUpdateMods[2]), FString(ModuleDrag));
		TestEqual(TEXT("Index 3 remains SolveForces after stale refusal"), GetModuleScriptPath(*ParticleUpdateMods[3]), FString(ModuleSolveForces));
		TestEqual(TEXT("Index 4 remains ScaleColor after stale refusal"), GetModuleScriptPath(*ParticleUpdateMods[4]), FString(ModuleScaleColor));
		TestEqual(TEXT("Index 5 remains ScaleSpriteSize after stale refusal"), GetModuleScriptPath(*ParticleUpdateMods[5]), FString(ModuleScaleSpriteSize));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNativeChainSimTest,
	"VFXForge.Niagara.NativeChainSimulation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNativeChainSimTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	using namespace VFXForgeNiagaraNativeChainTest;

	FNativeChainFixture Fixture;
	const FString EmitterName = TEXT("CPUChain");

	// 1. Build Baseline System (G = -980, D = 0, Vz = 250)
	FSimSystemConfig ConfigBase;
	ConfigBase.SystemAssetName = TEXT("NS_SimBaseline");
	ConfigBase.EmitterAssetName = TEXT("NE_SimBase");
	ConfigBase.EmitterInstanceName = EmitterName;
	ConfigBase.GravityZ = -980.0;
	ConfigBase.DragVal = 0.0;
	ConfigBase.InitialVz = 250.0;
	ConfigBase.SpawnRate = 75.0;
	ConfigBase.Lifetime = 3.5;
	ConfigBase.AuthoredColor = FLinearColor(0.5f, 0.75f, 1.0f, 1.0f);
	ConfigBase.AuthoredSpriteSize = 24.0f;
	ConfigBase.RandomSeed = 12345;

	UNiagaraSystem* SystemBaseline = BuildNativeChainSimSystem(Fixture, ConfigBase, *this);
	if (!TestNotNull(TEXT("SystemBaseline built successfully"), SystemBaseline))
	{
		return false;
	}

	// 2. Build Zero-Force Control System (G = 0, D = 0, Vz = 250)
	FSimSystemConfig ConfigZero;
	ConfigZero.SystemAssetName = TEXT("NS_SimZeroForce");
	ConfigZero.EmitterAssetName = TEXT("NE_SimZero");
	ConfigZero.EmitterInstanceName = EmitterName;
	ConfigZero.GravityZ = 0.0;
	ConfigZero.DragVal = 0.0;
	ConfigZero.InitialVz = 250.0;
	ConfigZero.SpawnRate = 75.0;
	ConfigZero.Lifetime = 3.5;
	ConfigZero.AuthoredColor = FLinearColor(0.5f, 0.75f, 1.0f, 1.0f);
	ConfigZero.AuthoredSpriteSize = 24.0f;
	ConfigZero.RandomSeed = 12345;

	UNiagaraSystem* SystemZeroForce = BuildNativeChainSimSystem(Fixture, ConfigZero, *this);
	if (!TestNotNull(TEXT("SystemZeroForce built successfully"), SystemZeroForce))
	{
		return false;
	}

	// 3. Build Drag Control System (G = 0, D = 1.25, Vz = 250)
	FSimSystemConfig ConfigDrag;
	ConfigDrag.SystemAssetName = TEXT("NS_SimDrag");
	ConfigDrag.EmitterAssetName = TEXT("NE_SimDrag");
	ConfigDrag.EmitterInstanceName = EmitterName;
	ConfigDrag.GravityZ = 0.0;
	ConfigDrag.DragVal = 1.25;
	ConfigDrag.InitialVz = 250.0;
	ConfigDrag.SpawnRate = 75.0;
	ConfigDrag.Lifetime = 3.5;
	ConfigDrag.AuthoredColor = FLinearColor(0.5f, 0.75f, 1.0f, 1.0f);
	ConfigDrag.AuthoredSpriteSize = 24.0f;
	ConfigDrag.RandomSeed = 12345;

	UNiagaraSystem* SystemDrag = BuildNativeChainSimSystem(Fixture, ConfigDrag, *this);
	if (!TestNotNull(TEXT("SystemDrag built successfully"), SystemDrag))
	{
		return false;
	}

	// Prepare transient preview scene
	FPreviewScene PreviewScene;
	UWorld* World = PreviewScene.GetWorld();
	if (!TestNotNull(TEXT("Preview world exists"), World)) return false;
	if (!World->FXSystem)
	{
		World->CreateFXSystem();
	}

	constexpr int32 SimTicks = 30;
	constexpr float SimDt = 1.0f / 30.0f;

	// === RUN 1: Baseline Simulation ===
	UNiagaraComponent* BaseComp = NewObject<UNiagaraComponent>(World);
	BaseComp->SetAsset(SystemBaseline);
	BaseComp->SetForceSolo(true);
	BaseComp->bAutoActivate = false;
	PreviewScene.AddComponent(BaseComp, FTransform::Identity);
	BaseComp->Activate(/*bReset=*/true);

	FSimResult ResultBaseline;
	if (!TestTrue(TEXT("Baseline simulation executes successfully"),
		ExecuteSimAndCollectSamples(BaseComp, SimTicks, SimDt, ResultBaseline, *this)))
	{
		BaseComp->Deactivate();
		PreviewScene.RemoveComponent(BaseComp);
		return false;
	}

	AddInfo(FString::Printf(TEXT("Baseline particles: %d, Mean Vz: %.2f, Mean Speed: %.2f"),
		ResultBaseline.ParticleCount, ResultBaseline.MeanVz, ResultBaseline.MeanSpeed));

	// Verify authored output attributes on Baseline particles (fail if inactive or default)
	for (int32 i = 0; i < ResultBaseline.Particles.Num(); ++i)
	{
		const FSimParticleSample& P = ResultBaseline.Particles[i];
		if (!TestTrue(TEXT("Particle Lifetime equals authored 3.5"), FMath::IsNearlyEqual(P.Lifetime, 3.5f, 0.01f))
			|| !TestTrue(TEXT("Particle SpriteSize equals authored 24.0"), FMath::IsNearlyEqual(P.SpriteSize.X, 24.0f, 0.01f) && FMath::IsNearlyEqual(P.SpriteSize.Y, 24.0f, 0.01f))
			|| !TestTrue(TEXT("Particle Color matches authored (0.5, 0.75, 1.0, 1.0)"),
				FMath::IsNearlyEqual(P.Color.R, 0.5f, 0.01f)
				&& FMath::IsNearlyEqual(P.Color.G, 0.75f, 0.01f)
				&& FMath::IsNearlyEqual(P.Color.B, 1.0f, 0.01f)
				&& FMath::IsNearlyEqual(P.Color.A, 1.0f, 0.01f)))
		{
			break;
		}
	}

	// ResetSystem resets the system age but retains emitter particles. ResetAll clears both.
	BaseComp->GetSystemInstanceController()->Reset(FNiagaraSystemInstance::EResetMode::ResetAll);
	FSimResult ResultRepeat;
	if (!TestTrue(TEXT("Repeat baseline simulation executes successfully"),
		ExecuteSimAndCollectSamples(BaseComp, SimTicks, SimDt, ResultRepeat, *this)))
	{
		BaseComp->Deactivate();
		PreviewScene.RemoveComponent(BaseComp);
		return false;
	}

	BaseComp->Deactivate();
	PreviewScene.RemoveComponent(BaseComp);

	// Deterministic repeat assertions
	if (!TestEqual(TEXT("Repeat baseline particle count strictly equals Run 1 count"),
		ResultRepeat.ParticleCount, ResultBaseline.ParticleCount)) return false;
	TestTrue(TEXT("Mean Vz repeat matches Run 1 within tolerance"),
		FMath::IsNearlyEqual(ResultBaseline.MeanVz, ResultRepeat.MeanVz, 1e-3f));
	TestTrue(TEXT("Mean speed repeat matches Run 1 within tolerance"),
		FMath::IsNearlyEqual(ResultBaseline.MeanSpeed, ResultRepeat.MeanSpeed, 1e-3f));

	for (int32 i = 0; i < ResultBaseline.Particles.Num(); ++i)
	{
		const FSimParticleSample& P1 = ResultBaseline.Particles[i];
		const FSimParticleSample& P2 = ResultRepeat.Particles[i];
		if (!TestTrue(TEXT("Repeat particle Age match"), FMath::IsNearlyEqual(P1.Age, P2.Age, 1e-4f))
			|| !TestTrue(TEXT("Repeat particle Lifetime match"), FMath::IsNearlyEqual(P1.Lifetime, P2.Lifetime, 1e-4f))
			|| !TestTrue(TEXT("Repeat particle Position match"), P1.Position.Equals(P2.Position, 1e-3f))
			|| !TestTrue(TEXT("Repeat particle Velocity match"), P1.Velocity.Equals(P2.Velocity, 1e-3f))
			|| !TestTrue(TEXT("Repeat particle Color match"), P1.Color.Equals(P2.Color, 1e-4f))
			|| !TestTrue(TEXT("Repeat particle SpriteSize match"), P1.SpriteSize.Equals(P2.SpriteSize, 1e-4f)))
		{
			break;
		}
	}

	// === RUN 3: Zero-Force Control Simulation (G = 0, D = 0) ===
	UNiagaraComponent* ZeroComp = NewObject<UNiagaraComponent>(World);
	ZeroComp->SetAsset(SystemZeroForce);
	ZeroComp->SetForceSolo(true);
	ZeroComp->bAutoActivate = false;
	PreviewScene.AddComponent(ZeroComp, FTransform::Identity);
	ZeroComp->Activate(/*bReset=*/true);

	FSimResult ResultZeroForce;
	if (!TestTrue(TEXT("ZeroForce simulation executes successfully"),
		ExecuteSimAndCollectSamples(ZeroComp, SimTicks, SimDt, ResultZeroForce, *this)))
	{
		ZeroComp->Deactivate();
		PreviewScene.RemoveComponent(ZeroComp);
		return false;
	}
	ZeroComp->Deactivate();
	PreviewScene.RemoveComponent(ZeroComp);

	AddInfo(FString::Printf(TEXT("ZeroForce particles: %d, Mean Vz: %.2f, Mean Speed: %.2f"),
		ResultZeroForce.ParticleCount, ResultZeroForce.MeanVz, ResultZeroForce.MeanSpeed));
	if (!TestEqual(TEXT("ZeroForce particle count matches Baseline"),
		ResultZeroForce.ParticleCount, ResultBaseline.ParticleCount)) return false;

	// === RUN 4: Drag Control Simulation (G = 0, D = 1.25) ===
	UNiagaraComponent* DragComp = NewObject<UNiagaraComponent>(World);
	DragComp->SetAsset(SystemDrag);
	DragComp->SetForceSolo(true);
	DragComp->bAutoActivate = false;
	PreviewScene.AddComponent(DragComp, FTransform::Identity);
	DragComp->Activate(/*bReset=*/true);

	FSimResult ResultDrag;
	if (!TestTrue(TEXT("Drag simulation executes successfully"),
		ExecuteSimAndCollectSamples(DragComp, SimTicks, SimDt, ResultDrag, *this)))
	{
		DragComp->Deactivate();
		PreviewScene.RemoveComponent(DragComp);
		return false;
	}
	DragComp->Deactivate();
	PreviewScene.RemoveComponent(DragComp);

	AddInfo(FString::Printf(TEXT("Drag particles: %d, Mean Vz: %.2f, Mean Speed: %.2f"),
		ResultDrag.ParticleCount, ResultDrag.MeanVz, ResultDrag.MeanSpeed));
	if (!TestEqual(TEXT("Drag particle count matches Baseline"),
		ResultDrag.ParticleCount, ResultBaseline.ParticleCount)) return false;

	// === COMPARATIVE PHYSICS ASSERTIONS ===
	// 1. Gravity lowers Z velocity vs Zero-Force control
	TestTrue(TEXT("Aggregate: Gravity lowers mean Z velocity compared to ZeroForce"),
		ResultBaseline.MeanVz < ResultZeroForce.MeanVz - 10.0f);

	for (int32 i = 0; i < ResultBaseline.Particles.Num(); ++i)
	{
		const FSimParticleSample& PBase = ResultBaseline.Particles[i];
		const FSimParticleSample& PZero = ResultZeroForce.Particles[i];
		if (!TestTrue(TEXT("Gravity control age correspondence"), FMath::IsNearlyEqual(PBase.Age, PZero.Age, 1e-5f))) return false;
		if (PBase.Age > 0.001f)
		{
			if (!TestTrue(TEXT("Matched particle: Gravity lowers Z velocity"),
				PBase.Velocity.Z < PZero.Velocity.Z))
			{
				break;
			}
		}
	}

	// 2. Drag reduces velocity magnitude vs Zero-Force control
	TestTrue(TEXT("Aggregate: Drag reduces mean speed compared to ZeroForce"),
		ResultDrag.MeanSpeed < ResultZeroForce.MeanSpeed - 5.0f);

	for (int32 i = 0; i < ResultDrag.Particles.Num(); ++i)
	{
		const FSimParticleSample& PDrag = ResultDrag.Particles[i];
		const FSimParticleSample& PZero = ResultZeroForce.Particles[i];
		if (!TestTrue(TEXT("Drag control age correspondence"), FMath::IsNearlyEqual(PDrag.Age, PZero.Age, 1e-5f))) return false;
		if (PDrag.Age > 0.001f)
		{
			if (!TestTrue(TEXT("Matched particle: Drag reduces speed"),
				PDrag.Velocity.Size() < PZero.Velocity.Size()))
			{
				break;
			}
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNativeChainToggleSimTest,
	"VFXForge.Niagara.NativeChainToggleSimulation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNativeChainToggleSimTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeNiagaraNativeChainTest;

	FNativeChainFixture Fixture;
	const FString EmitterName = TEXT("CPUChain");

	// 1. Build Zero-Force Control System (G = 0, D = 0)
	FSimSystemConfig ConfigZero;
	ConfigZero.SystemAssetName = TEXT("NS_ToggleZeroControl");
	ConfigZero.EmitterAssetName = TEXT("NE_ToggleZeroControl");
	ConfigZero.EmitterInstanceName = EmitterName;
	ConfigZero.GravityZ = 0.0;
	ConfigZero.DragVal = 0.0;
	ConfigZero.InitialVz = 250.0;
	ConfigZero.SpawnRate = 75.0;
	ConfigZero.Lifetime = 3.5;
	ConfigZero.AuthoredColor = FLinearColor(0.5f, 0.75f, 1.0f, 1.0f);
	ConfigZero.AuthoredSpriteSize = 24.0f;
	ConfigZero.RandomSeed = 12345;

	UNiagaraSystem* SystemZeroControl = BuildNativeChainSimSystem(Fixture, ConfigZero, *this);
	if (!TestNotNull(TEXT("SystemZeroControl built successfully"), SystemZeroControl))
	{
		return false;
	}

	// 2. Build Gravity Baseline System (G = -980, D = 0)
	FSimSystemConfig ConfigGrav;
	ConfigGrav.SystemAssetName = TEXT("NS_ToggleGravSim");
	ConfigGrav.EmitterAssetName = TEXT("NE_ToggleGravSim");
	ConfigGrav.EmitterInstanceName = EmitterName;
	ConfigGrav.GravityZ = -980.0;
	ConfigGrav.DragVal = 0.0;
	ConfigGrav.InitialVz = 250.0;
	ConfigGrav.SpawnRate = 75.0;
	ConfigGrav.Lifetime = 3.5;
	ConfigGrav.AuthoredColor = FLinearColor(0.5f, 0.75f, 1.0f, 1.0f);
	ConfigGrav.AuthoredSpriteSize = 24.0f;
	ConfigGrav.RandomSeed = 12345;

	UNiagaraSystem* SystemGravity = BuildNativeChainSimSystem(Fixture, ConfigGrav, *this);
	if (!TestNotNull(TEXT("SystemGravity built successfully"), SystemGravity))
	{
		return false;
	}

	// 3. Build Drag Baseline System (G = 0, D = 1.25)
	FSimSystemConfig ConfigDrag;
	ConfigDrag.SystemAssetName = TEXT("NS_ToggleDragSim");
	ConfigDrag.EmitterAssetName = TEXT("NE_ToggleDragSim");
	ConfigDrag.EmitterInstanceName = EmitterName;
	ConfigDrag.GravityZ = 0.0;
	ConfigDrag.DragVal = 1.25;
	ConfigDrag.InitialVz = 250.0;
	ConfigDrag.SpawnRate = 75.0;
	ConfigDrag.Lifetime = 3.5;
	ConfigDrag.AuthoredColor = FLinearColor(0.5f, 0.75f, 1.0f, 1.0f);
	ConfigDrag.AuthoredSpriteSize = 24.0f;
	ConfigDrag.RandomSeed = 12345;

	UNiagaraSystem* SystemDrag = BuildNativeChainSimSystem(Fixture, ConfigDrag, *this);
	if (!TestNotNull(TEXT("SystemDrag built successfully"), SystemDrag))
	{
		return false;
	}

	FPreviewScene PreviewScene;
	UWorld* World = PreviewScene.GetWorld();
	if (!TestNotNull(TEXT("Preview world exists"), World)) return false;
	if (!World->FXSystem)
	{
		World->CreateFXSystem();
	}

	constexpr int32 SimTicks = 30;
	constexpr float SimDt = 1.0f / 30.0f;

	// Capture independent Zero-Control sample
	FSimResult ResultZeroControl;
	{
		UNiagaraComponent* ZeroComp = NewObject<UNiagaraComponent>(World);
		ZeroComp->SetAsset(SystemZeroControl);
		ZeroComp->SetForceSolo(true);
		ZeroComp->bAutoActivate = false;
		PreviewScene.AddComponent(ZeroComp, FTransform::Identity);
		ZeroComp->Activate(true);

		const bool bZeroSimOk = ExecuteSimAndCollectSamples(ZeroComp, SimTicks, SimDt, ResultZeroControl, *this);
		ZeroComp->Deactivate();
		PreviewScene.RemoveComponent(ZeroComp);
		if (!TestTrue(TEXT("Zero-control simulation executes"), bZeroSimOk)
			|| !TestTrue(TEXT("Zero-control produced particles"), ResultZeroControl.ParticleCount > 0))
		{
			return false;
		}
	}

	// === PART 1: GRAVITY TOGGLE ON SAME COMPONENT AND SYSTEM ===
	{
		UNiagaraComponent* Comp = NewObject<UNiagaraComponent>(World);
		Comp->SetAsset(SystemGravity);
		Comp->SetForceSolo(true);
		Comp->bAutoActivate = false;
		PreviewScene.AddComponent(Comp, FTransform::Identity);
		Comp->Activate(true);

		ON_SCOPE_EXIT
		{
			Comp->Deactivate();
			PreviewScene.RemoveComponent(Comp);
		};

		const UNiagaraComponent* const TargetComp = Comp;
		const UNiagaraSystem* const TargetSys = SystemGravity;
		const FString GravSysPath = SystemGravity->GetPathName();

		// 1A. Run Baseline (G = -980, D = 0)
		FSimResult ResultBase;
		if (!TestTrue(TEXT("Gravity baseline simulation executes"),
			ExecuteSimAndCollectSamples(Comp, SimTicks, SimDt, ResultBase, *this))
			|| !TestTrue(TEXT("Gravity baseline produced particles"), ResultBase.ParticleCount > 0))
		{
			return false;
		}

		// 1B. Disable Gravity (idx 1 in ParticleUpdate) via writer
		if (!TestTrue(TEXT("Enabled Gravity baseline differs from zero-force control"),
			ResultBase.MeanVz < ResultZeroControl.MeanVz - 10.0f)) return false;
		FString ToggleErr;
		if (!TestTrue(TEXT("Disable Gravity module idx 1 succeeds"),
			SetNativeChainModuleEnabled(GravSysPath, EmitterName, TEXT("ParticleUpdate"), 1, ModuleGravityForce, false, ToggleErr)))
		{
			AddError(FString::Printf(TEXT("Disable Gravity failed: %s"), *ToggleErr));
			return false;
		}

		// Assert same-UObject identity
		TestTrue(TEXT("Comp same-UObject identity preserved after disable Gravity"), Comp == TargetComp);
		TestTrue(TEXT("System asset preserved on Comp after disable Gravity"), Comp->GetAsset() == TargetSys);

		// Fresh controller acquisition and ResetAll
		const FNiagaraSystemInstanceControllerPtr ControllerAfterDisable = Comp->GetSystemInstanceController();
		if (!TestTrue(TEXT("Controller is valid after disable Gravity"), ControllerAfterDisable.IsValid()))
		{
			return false;
		}
		ControllerAfterDisable->Reset(FNiagaraSystemInstance::EResetMode::ResetAll);

		FSimResult ResultGravOff;
		if (!TestTrue(TEXT("Gravity disabled simulation executes"),
			ExecuteSimAndCollectSamples(Comp, SimTicks, SimDt, ResultGravOff, *this)))
		{
			return false;
		}

		// Verify Gravity disabled matches independent zero-control (count, age, velocity)
		FString DiffReason;
		if (!TestTrue(TEXT("Gravity disabled matches independent ZeroControl"),
			CompareSamplesMatch(ResultGravOff, ResultZeroControl, 1e-3f, 1e-4f, DiffReason)))
		{
			AddError(FString::Printf(TEXT("GravOff vs ZeroControl mismatch: %s"), *DiffReason));
			return false;
		}

		// 1C. Re-enable Gravity (idx 1 in ParticleUpdate) via writer
		ToggleErr.Reset();
		if (!TestTrue(TEXT("Re-enable Gravity module idx 1 succeeds"),
			SetNativeChainModuleEnabled(GravSysPath, EmitterName, TEXT("ParticleUpdate"), 1, ModuleGravityForce, true, ToggleErr)))
		{
			AddError(FString::Printf(TEXT("Re-enable Gravity failed: %s"), *ToggleErr));
			return false;
		}

		// Assert same-UObject identity
		TestTrue(TEXT("Comp same-UObject identity preserved after re-enable Gravity"), Comp == TargetComp);
		TestTrue(TEXT("System asset preserved on Comp after re-enable Gravity"), Comp->GetAsset() == TargetSys);

		// Fresh controller acquisition and ResetAll
		const FNiagaraSystemInstanceControllerPtr ControllerAfterReenable = Comp->GetSystemInstanceController();
		if (!TestTrue(TEXT("Controller is valid after re-enable Gravity"), ControllerAfterReenable.IsValid()))
		{
			return false;
		}
		ControllerAfterReenable->Reset(FNiagaraSystemInstance::EResetMode::ResetAll);

		FSimResult ResultGravReenabled;
		if (!TestTrue(TEXT("Gravity re-enabled simulation executes"),
			ExecuteSimAndCollectSamples(Comp, SimTicks, SimDt, ResultGravReenabled, *this)))
		{
			return false;
		}

		// Verify Gravity re-enabled matches original baseline
		DiffReason.Reset();
		if (!TestTrue(TEXT("Gravity re-enabled matches original baseline"),
			CompareSamplesMatch(ResultGravReenabled, ResultBase, 1e-3f, 1e-4f, DiffReason)))
		{
			AddError(FString::Printf(TEXT("GravReenabled vs Base mismatch: %s"), *DiffReason));
			return false;
		}

		// Preserve module order/count and authored values guard
		if (!VerifyNativeUpdateOrder(Fixture, SystemGravity, EmitterName, *this)) return false;
		TArray<UNiagaraNodeFunctionCall*> UpdateMods = Fixture.ReadStageModulesForSystem(SystemGravity, EmitterName, ENiagaraScriptUsage::ParticleUpdateScript);
		if (!TestEqual(TEXT("ParticleUpdate module count remains 6"), UpdateMods.Num(), 6)) return false;
		TestTrue(TEXT("Gravity module idx 1 is enabled"), UpdateMods[1]->IsNodeEnabled());
		TestEqual(TEXT("Gravity module path matches"), GetModuleScriptPath(*UpdateMods[1]), FString(ModuleGravityForce));

		FVFXForgeNiagaraInspection::FModuleInputQuery GravQuery;
		GravQuery.AssetPath = GravSysPath;
		GravQuery.EmitterName = EmitterName;
		TSharedPtr<FJsonObject> GravInspection;
		if (TestTrue(TEXT("ReadModuleInputs after Gravity toggle succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(GravQuery, GravInspection)))
		{
			FInspectedInput GravInput;
			if (TestTrue(TEXT("Gravity input found"), FindModuleInput(GravInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("GravityForce"), TEXT("Gravity"), GravInput)))
			{
				const TSharedPtr<FJsonObject>* GObj = nullptr;
				double Gz = 0.0;
				if (TestTrue(TEXT("Gravity readback is a finite numeric vector"),
					GravInput.Value.IsValid() && GravInput.Value->TryGetObject(GObj) && GObj
					&& (*GObj)->TryGetNumberField(TEXT("z"), Gz) && FMath::IsFinite(Gz)))
				{
					TestEqual(TEXT("Authored Gravity Z preserved at -980"), Gz, -980.0);
				}
			}
		}
		AddInfo(FString::Printf(TEXT("Gravity toggle: count=%d, baseline/off/restored mean Vz=%.2f/%.2f/%.2f"),
			ResultBase.ParticleCount, ResultBase.MeanVz, ResultGravOff.MeanVz, ResultGravReenabled.MeanVz));
	}

	// === PART 2: DRAG TOGGLE ON SAME COMPONENT AND SYSTEM ===
	{
		UNiagaraComponent* DragComp = NewObject<UNiagaraComponent>(World);
		DragComp->SetAsset(SystemDrag);
		DragComp->SetForceSolo(true);
		DragComp->bAutoActivate = false;
		PreviewScene.AddComponent(DragComp, FTransform::Identity);
		DragComp->Activate(true);

		ON_SCOPE_EXIT
		{
			DragComp->Deactivate();
			PreviewScene.RemoveComponent(DragComp);
		};

		const UNiagaraComponent* const TargetDragComp = DragComp;
		const UNiagaraSystem* const TargetDragSys = SystemDrag;
		const FString DragSysPath = SystemDrag->GetPathName();

		// 2A. Run Drag baseline (G = 0, D = 1.25)
		FSimResult ResultDragBase;
		if (!TestTrue(TEXT("Drag baseline simulation executes"),
			ExecuteSimAndCollectSamples(DragComp, SimTicks, SimDt, ResultDragBase, *this))
			|| !TestTrue(TEXT("Drag baseline produced particles"), ResultDragBase.ParticleCount > 0))
		{
			return false;
		}

		// 2B. Disable Drag (idx 2 in ParticleUpdate) via writer
		if (!TestTrue(TEXT("Enabled Drag baseline differs from zero-force control"),
			ResultDragBase.MeanSpeed < ResultZeroControl.MeanSpeed - 5.0f)) return false;
		FString DragToggleErr;
		if (!TestTrue(TEXT("Disable Drag module idx 2 succeeds"),
			SetNativeChainModuleEnabled(DragSysPath, EmitterName, TEXT("ParticleUpdate"), 2, ModuleDrag, false, DragToggleErr)))
		{
			AddError(FString::Printf(TEXT("Disable Drag failed: %s"), *DragToggleErr));
			return false;
		}

		// Assert same-UObject identity
		TestTrue(TEXT("DragComp same-UObject identity preserved after disable Drag"), DragComp == TargetDragComp);
		TestTrue(TEXT("SystemDrag asset preserved on DragComp after disable Drag"), DragComp->GetAsset() == TargetDragSys);

		// Fresh controller acquisition and ResetAll
		const FNiagaraSystemInstanceControllerPtr ControllerAfterDragDisable = DragComp->GetSystemInstanceController();
		if (!TestTrue(TEXT("Controller is valid after disable Drag"), ControllerAfterDragDisable.IsValid()))
		{
			return false;
		}
		ControllerAfterDragDisable->Reset(FNiagaraSystemInstance::EResetMode::ResetAll);

		FSimResult ResultDragOff;
		if (!TestTrue(TEXT("Drag disabled simulation executes"),
			ExecuteSimAndCollectSamples(DragComp, SimTicks, SimDt, ResultDragOff, *this)))
		{
			return false;
		}

		// Verify Drag disabled matches independent zero-control (count, age, velocity)
		FString DragDiffReason;
		if (!TestTrue(TEXT("Drag disabled matches independent ZeroControl"),
			CompareSamplesMatch(ResultDragOff, ResultZeroControl, 1e-3f, 1e-4f, DragDiffReason)))
		{
			AddError(FString::Printf(TEXT("DragOff vs ZeroControl mismatch: %s"), *DragDiffReason));
			return false;
		}

		// 2C. Re-enable Drag (idx 2 in ParticleUpdate) via writer
		DragToggleErr.Reset();
		if (!TestTrue(TEXT("Re-enable Drag module idx 2 succeeds"),
			SetNativeChainModuleEnabled(DragSysPath, EmitterName, TEXT("ParticleUpdate"), 2, ModuleDrag, true, DragToggleErr)))
		{
			AddError(FString::Printf(TEXT("Re-enable Drag failed: %s"), *DragToggleErr));
			return false;
		}

		// Assert same-UObject identity
		TestTrue(TEXT("DragComp same-UObject identity preserved after re-enable Drag"), DragComp == TargetDragComp);
		TestTrue(TEXT("SystemDrag asset preserved on DragComp after re-enable Drag"), DragComp->GetAsset() == TargetDragSys);

		// Fresh controller acquisition and ResetAll
		const FNiagaraSystemInstanceControllerPtr ControllerAfterDragReenable = DragComp->GetSystemInstanceController();
		if (!TestTrue(TEXT("Controller is valid after re-enable Drag"), ControllerAfterDragReenable.IsValid()))
		{
			return false;
		}
		ControllerAfterDragReenable->Reset(FNiagaraSystemInstance::EResetMode::ResetAll);

		FSimResult ResultDragReenabled;
		if (!TestTrue(TEXT("Drag re-enabled simulation executes"),
			ExecuteSimAndCollectSamples(DragComp, SimTicks, SimDt, ResultDragReenabled, *this)))
		{
			return false;
		}

		// Verify Drag re-enabled matches original drag baseline
		DragDiffReason.Reset();
		if (!TestTrue(TEXT("Drag re-enabled matches original drag baseline"),
			CompareSamplesMatch(ResultDragReenabled, ResultDragBase, 1e-3f, 1e-4f, DragDiffReason)))
		{
			AddError(FString::Printf(TEXT("DragReenabled vs DragBase mismatch: %s"), *DragDiffReason));
			return false;
		}

		// Preserve module order/count and authored values guard
		if (!VerifyNativeUpdateOrder(Fixture, SystemDrag, EmitterName, *this)) return false;
		TArray<UNiagaraNodeFunctionCall*> DragUpdateMods = Fixture.ReadStageModulesForSystem(SystemDrag, EmitterName, ENiagaraScriptUsage::ParticleUpdateScript);
		if (!TestEqual(TEXT("ParticleUpdate module count on DragSystem remains 6"), DragUpdateMods.Num(), 6)) return false;
		TestTrue(TEXT("Drag module idx 2 is enabled"), DragUpdateMods[2]->IsNodeEnabled());
		TestEqual(TEXT("Drag module path matches"), GetModuleScriptPath(*DragUpdateMods[2]), FString(ModuleDrag));

		FVFXForgeNiagaraInspection::FModuleInputQuery DragQuery;
		DragQuery.AssetPath = DragSysPath;
		DragQuery.EmitterName = EmitterName;
		TSharedPtr<FJsonObject> DragInspection;
		if (TestTrue(TEXT("ReadModuleInputs after Drag toggle succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(DragQuery, DragInspection)))
		{
			FInspectedInput DragInput;
			if (TestTrue(TEXT("Drag input found"), FindModuleInput(DragInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("Drag"), TEXT("Drag"), DragInput)))
			{
				double DVal = 0.0;
				if (TestTrue(TEXT("Drag readback is a finite number"),
					DragInput.Value.IsValid() && DragInput.Value->TryGetNumber(DVal) && FMath::IsFinite(DVal)))
				{
					TestEqual(TEXT("Authored Drag preserved at 1.25"), DVal, 1.25);
				}
			}
		}
		AddInfo(FString::Printf(TEXT("Drag toggle: count=%d, baseline/off/restored mean speed=%.2f/%.2f/%.2f"),
			ResultDragBase.ParticleCount, ResultDragBase.MeanSpeed, ResultDragOff.MeanSpeed, ResultDragReenabled.MeanSpeed));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNativeChainParameterRefreshSimTest,
	"VFXForge.Niagara.NativeChainParameterRefreshSimulation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNativeChainParameterRefreshSimTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeNiagaraNativeChainTest;

	FNativeChainFixture Fixture;
	const FString EmitterName = TEXT("CPUChain");

	// Build baseline system (G = -980, SpawnRate = 75, D = 0, Vz = 250)
	FSimSystemConfig Config;
	Config.SystemAssetName = TEXT("NS_ParamRefreshSim");
	Config.EmitterAssetName = TEXT("NE_ParamRefreshSim");
	Config.EmitterInstanceName = EmitterName;
	Config.GravityZ = -980.0;
	Config.DragVal = 0.0;
	Config.InitialVz = 250.0;
	Config.SpawnRate = 75.0;
	Config.Lifetime = 3.5;
	Config.AuthoredColor = FLinearColor(0.5f, 0.75f, 1.0f, 1.0f);
	Config.AuthoredSpriteSize = 24.0f;
	Config.RandomSeed = 12345;

	UNiagaraSystem* System = BuildNativeChainSimSystem(Fixture, Config, *this);
	if (!TestNotNull(TEXT("System built successfully"), System))
	{
		return false;
	}

	FPreviewScene PreviewScene;
	UWorld* World = PreviewScene.GetWorld();
	if (!TestNotNull(TEXT("Preview world exists"), World)) return false;
	if (!World->FXSystem)
	{
		World->CreateFXSystem();
	}

	constexpr int32 SimTicks = 30;
	constexpr float SimDt = 1.0f / 30.0f;

	UNiagaraComponent* Comp = NewObject<UNiagaraComponent>(World);
	Comp->SetAsset(System);
	Comp->SetForceSolo(true);
	Comp->bAutoActivate = false;
	PreviewScene.AddComponent(Comp, FTransform::Identity);
	Comp->Activate(true);

	ON_SCOPE_EXIT
	{
		Comp->Deactivate();
		PreviewScene.RemoveComponent(Comp);
	};

	const UNiagaraComponent* const TargetComp = Comp;
	const UNiagaraSystem* const TargetSys = System;
	const FString SysPath = System->GetPathName();

	// Step 1: Run Baseline (G = -980, SpawnRate = 75)
	FSimResult ResultBaseline;
	if (!TestTrue(TEXT("Baseline simulation executes successfully"),
		ExecuteSimAndCollectSamples(Comp, SimTicks, SimDt, ResultBaseline, *this))
		|| !TestTrue(TEXT("Baseline produced particles"), ResultBaseline.ParticleCount > 0))
	{
		return false;
	}

	// Discover exact pin names for Gravity and SpawnRate
	FVFXForgeNiagaraInspection::FModuleInputQuery Query;
	Query.AssetPath = SysPath;
	Query.EmitterName = EmitterName;
	TSharedPtr<FJsonObject> InitialInspection;
	if (!TestTrue(TEXT("ReadModuleInputs initial succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, InitialInspection)))
	{
		return false;
	}

	FInspectedInput InGrav;
	if (!TestTrue(TEXT("Gravity input found"), FindModuleInput(InitialInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("GravityForce"), TEXT("Gravity"), InGrav)))
	{
		return false;
	}
	FInspectedInput InSpawn;
	if (!TestTrue(TEXT("SpawnRate input found"), FindModuleInput(InitialInspection, EmitterName, TEXT("EmitterUpdate"), TEXT("SpawnRate"), TEXT("SpawnRate"), InSpawn)))
	{
		return false;
	}

	// Step 2: Set Gravity to -490 via writer
	TSharedRef<FJsonObject> HalfGObj = MakeShared<FJsonObject>();
	HalfGObj->SetNumberField(TEXT("x"), 0.0);
	HalfGObj->SetNumberField(TEXT("y"), 0.0);
	HalfGObj->SetNumberField(TEXT("z"), -490.0);
	FString AuthorErr;
	if (!TestTrue(TEXT("Set Gravity to -490 succeeds"),
		AuthorModuleInput(SysPath, EmitterName, TEXT("ParticleUpdate"), TEXT("GravityForce"), InGrav.Name, TEXT("vec3"), MakeShared<FJsonValueObject>(HalfGObj), AuthorErr)))
	{
		AddError(FString::Printf(TEXT("Set Gravity error: %s"), *AuthorErr));
		return false;
	}

	// Assert same-UObject identity
	TestTrue(TEXT("Component same-UObject preserved after Gravity edit"), Comp == TargetComp);
	TestTrue(TEXT("System asset preserved on Component after Gravity edit"), Comp->GetAsset() == TargetSys);

	// Fresh controller acquisition and ResetAll
	const FNiagaraSystemInstanceControllerPtr ControllerHalfG = Comp->GetSystemInstanceController();
	if (!TestTrue(TEXT("Controller is valid after Gravity edit"), ControllerHalfG.IsValid()))
	{
		return false;
	}
	ControllerHalfG->Reset(FNiagaraSystemInstance::EResetMode::ResetAll);

	FSimResult ResultHalfG;
	if (!TestTrue(TEXT("Half-gravity simulation executes successfully"),
		ExecuteSimAndCollectSamples(Comp, SimTicks, SimDt, ResultHalfG, *this)))
	{
		return false;
	}

	// Assertions for HalfG vs Baseline:
	// - Equal count
	if (!TestEqual(TEXT("HalfG particle count equals Baseline"), ResultHalfG.ParticleCount, ResultBaseline.ParticleCount))
	{
		return false;
	}

	// - Directional aggregate check
	TestTrue(TEXT("HalfG mean Vz is less downward than Baseline"), ResultHalfG.MeanVz > ResultBaseline.MeanVz + 5.0f);

	// - Every particle with age > 0.001 is less downward than baseline and exact direction of change
	for (int32 i = 0; i < ResultHalfG.Particles.Num(); ++i)
	{
		const FSimParticleSample& PHalf = ResultHalfG.Particles[i];
		const FSimParticleSample& PBase = ResultBaseline.Particles[i];
		if (!TestTrue(TEXT("Particle age correspondence between HalfG and Baseline"), FMath::IsNearlyEqual(PHalf.Age, PBase.Age, 1e-4f)))
		{
			return false;
		}
		if (PHalf.Age > 0.001f)
		{
			if (!TestTrue(TEXT("Matched particle: Half-gravity Z velocity is less downward than baseline"),
				PHalf.Velocity.Z > PBase.Velocity.Z))
			{
				AddError(FString::Printf(TEXT("Particle %d (Age %f) Vz not less downward: HalfG=%f, Base=%f"),
					i, PHalf.Age, PHalf.Velocity.Z, PBase.Velocity.Z));
				break;
			}
		}
	}

	// Step 3: Set SpawnRate from 75 to 150 via writer
	AuthorErr.Reset();
	if (!TestTrue(TEXT("Set SpawnRate to 150 succeeds"),
		AuthorModuleInput(SysPath, EmitterName, TEXT("EmitterUpdate"), TEXT("SpawnRate"), InSpawn.Name, TEXT("float"), MakeShared<FJsonValueNumber>(150.0), AuthorErr)))
	{
		AddError(FString::Printf(TEXT("Set SpawnRate error: %s"), *AuthorErr));
		return false;
	}

	// Assert same-UObject identity
	TestTrue(TEXT("Component same-UObject preserved after SpawnRate edit"), Comp == TargetComp);
	TestTrue(TEXT("System asset preserved on Component after SpawnRate edit"), Comp->GetAsset() == TargetSys);

	// Fresh controller acquisition and ResetAll
	const FNiagaraSystemInstanceControllerPtr ControllerSpawn150 = Comp->GetSystemInstanceController();
	if (!TestTrue(TEXT("Controller is valid after SpawnRate edit"), ControllerSpawn150.IsValid()))
	{
		return false;
	}
	ControllerSpawn150->Reset(FNiagaraSystemInstance::EResetMode::ResetAll);

	FSimResult ResultSpawn150;
	if (!TestTrue(TEXT("SpawnRate 150 simulation executes successfully"),
		ExecuteSimAndCollectSamples(Comp, SimTicks, SimDt, ResultSpawn150, *this)))
	{
		return false;
	}

	// Count grows
	TestTrue(TEXT("Particle count grows with SpawnRate 150 vs Baseline"),
		ResultSpawn150.ParticleCount > ResultBaseline.ParticleCount);
	AddInfo(FString::Printf(TEXT("SpawnRate 150 particle count: %d (Baseline was %d)"),
		ResultSpawn150.ParticleCount, ResultBaseline.ParticleCount));

	// Compiler / store readback agrees with 150
	TSharedPtr<FJsonObject> Post150Inspection;
	if (TestTrue(TEXT("ReadModuleInputs after SpawnRate 150 succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Post150Inspection)))
	{
		FInspectedInput ReadSpawn;
		if (TestTrue(TEXT("SpawnRate input found in readback"), FindModuleInput(Post150Inspection, EmitterName, TEXT("EmitterUpdate"), TEXT("SpawnRate"), TEXT("SpawnRate"), ReadSpawn)))
		{
			double VSpawn = 0.0;
			if (TestTrue(TEXT("SpawnRate readback is a finite number"),
				ReadSpawn.Value.IsValid() && ReadSpawn.Value->TryGetNumber(VSpawn) && FMath::IsFinite(VSpawn)))
			{
				TestEqual(TEXT("ReadModuleInputs SpawnRate readback is 150.0"), VSpawn, 150.0);
			}
		}
	}

	// Check RapidIteration store
	TArray<UNiagaraScript*> ParameterScripts;
	System->GetEmitterHandles()[0].GetEmitterData()->GetScripts(ParameterScripts, false);
	ParameterScripts.Add(System->GetSystemSpawnScript());
	ParameterScripts.Add(System->GetSystemUpdateScript());
	bool bSystem150Found = false;
	bool bEmitter150Found = false;
	for (UNiagaraScript* Script : ParameterScripts)
	{
		if (!TestNotNull(TEXT("Parameter-store script exists"), Script)) return false;
		TArray<FNiagaraVariable> StoreParameters;
		Script->RapidIterationParameters.GetParameters(StoreParameters);
		for (const FNiagaraVariable& Parameter : StoreParameters)
		{
			if (Parameter.GetType() == FNiagaraTypeDefinition::GetFloatDef()
				&& Parameter.GetName().ToString().EndsWith(TEXT("SpawnRate.SpawnRate")))
			{
				const uint8* Bytes = Script->RapidIterationParameters.GetParameterData(Parameter);
				if (TestTrue(TEXT("SpawnRate store bytes exist"), Bytes != nullptr))
				{
					float StoredRate = 0.0f;
					FMemory::Memcpy(&StoredRate, Bytes, sizeof(StoredRate));
					if (TestEqual(TEXT("Each surviving SpawnRate store holds 150"), StoredRate, 150.0f))
					{
						bSystem150Found |= Script == System->GetSystemUpdateScript();
						bEmitter150Found |= Script == System->GetEmitterHandles()[0].GetEmitterData()->EmitterUpdateScriptProps.Script;
					}
				}
			}
		}
	}
	TestTrue(TEXT("SystemUpdate RapidIterationParameters store holds 150.0f"), bSystem150Found);
	TestTrue(TEXT("EmitterUpdate RapidIterationParameters store holds 150.0f"), bEmitter150Found);

	// DO NOT compare particles one-to-one across changed spawn count.

	// Step 4: Restore Baseline (G = -980.0, SpawnRate = 75.0)
	TSharedRef<FJsonObject> RestoreGObj = MakeShared<FJsonObject>();
	RestoreGObj->SetNumberField(TEXT("x"), 0.0);
	RestoreGObj->SetNumberField(TEXT("y"), 0.0);
	RestoreGObj->SetNumberField(TEXT("z"), -980.0);
	AuthorErr.Reset();
	if (!TestTrue(TEXT("Restore Gravity to -980 succeeds"),
		AuthorModuleInput(SysPath, EmitterName, TEXT("ParticleUpdate"), TEXT("GravityForce"), InGrav.Name, TEXT("vec3"), MakeShared<FJsonValueObject>(RestoreGObj), AuthorErr)))
	{
		AddError(FString::Printf(TEXT("Restore Gravity error: %s"), *AuthorErr));
		return false;
	}

	AuthorErr.Reset();
	if (!TestTrue(TEXT("Restore SpawnRate to 75 succeeds"),
		AuthorModuleInput(SysPath, EmitterName, TEXT("EmitterUpdate"), TEXT("SpawnRate"), InSpawn.Name, TEXT("float"), MakeShared<FJsonValueNumber>(75.0), AuthorErr)))
	{
		AddError(FString::Printf(TEXT("Restore SpawnRate error: %s"), *AuthorErr));
		return false;
	}

	// Assert same-UObject identity
	TestTrue(TEXT("Component same-UObject preserved after restoration"), Comp == TargetComp);
	TestTrue(TEXT("System asset preserved on Component after restoration"), Comp->GetAsset() == TargetSys);

	// Fresh controller acquisition and ResetAll
	const FNiagaraSystemInstanceControllerPtr ControllerRestored = Comp->GetSystemInstanceController();
	if (!TestTrue(TEXT("Controller is valid after restoration"), ControllerRestored.IsValid()))
	{
		return false;
	}
	ControllerRestored->Reset(FNiagaraSystemInstance::EResetMode::ResetAll);

	FSimResult ResultRestored;
	if (!TestTrue(TEXT("Restored baseline simulation executes successfully"),
		ExecuteSimAndCollectSamples(Comp, SimTicks, SimDt, ResultRestored, *this)))
	{
		return false;
	}

	// Verify restored count, age, velocity match original baseline
	FString DiffReason;
	if (!TestTrue(TEXT("Restored simulation matches original baseline"),
		CompareSamplesMatch(ResultRestored, ResultBaseline, 1e-3f, 1e-4f, DiffReason)))
	{
		AddError(FString::Printf(TEXT("Restored vs Baseline mismatch: %s"), *DiffReason));
		return false;
	}

	if (!VerifyNativeUpdateOrder(Fixture, System, EmitterName, *this)) return false;
	AddInfo(FString::Printf(TEXT("Parameter refresh: baseline/half-gravity/restored mean Vz=%.2f/%.2f/%.2f; spawn counts=%d/%d/%d"),
		ResultBaseline.MeanVz, ResultHalfG.MeanVz, ResultRestored.MeanVz,
		ResultBaseline.ParticleCount, ResultSpawn150.ParticleCount, ResultRestored.ParticleCount));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNativeChainCollisionSimTest,
	"VFXForge.Niagara.NativeChainCollisionSimulation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNativeChainCollisionSimTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeNiagaraNativeChainTest;

	FNativeChainFixture Fixture;
	const FString EmitterName = TEXT("CPUChain");

	// 1. Build initial system: G = 0, Drag = 0, Initial Vz = -200, SpawnRate = 75, Seed = 12345
	FSimSystemConfig Config;
	Config.SystemAssetName = TEXT("NS_NativeChainCollision");
	Config.EmitterAssetName = TEXT("NE_NativeChainCollision");
	Config.EmitterInstanceName = EmitterName;
	Config.GravityZ = 0.0;
	Config.DragVal = 0.0;
	Config.InitialVz = -200.0;
	Config.SpawnRate = 75.0;
	Config.Lifetime = 3.5;
	Config.AuthoredColor = FLinearColor(0.5f, 0.75f, 1.0f, 1.0f);
	Config.AuthoredSpriteSize = 24.0f;
	Config.RandomSeed = 12345;

	UNiagaraSystem* System = BuildNativeChainSimSystem(Fixture, Config, *this);
	if (!TestNotNull(TEXT("Collision simulation system built successfully"), System))
	{
		return false;
	}
	const FString SysPath = System->GetPathName();

	// 2. Prevent random spawn geometry by disabling ShapeLocation (idx 1 in ParticleSpawn)
	FString ShapeErr;
	if (!TestTrue(TEXT("Disable ShapeLocation succeeds"),
		SetNativeChainModuleEnabled(SysPath, EmitterName, TEXT("ParticleSpawn"), 1, ModuleShapeLocation, false, ShapeErr)))
	{
		AddError(FString::Printf(TEXT("Disable ShapeLocation error: %s"), *ShapeErr));
		return false;
	}

	// 3. Add Collision module at index 3 in ParticleUpdate (before SolveForces)
	FString AddColErr;
	if (!TestTrue(TEXT("Add Collision module at index 3 succeeds"),
		AddNativeChainModuleAtIndex(SysPath, EmitterName, TEXT("ParticleUpdate"), ModuleCollision, 3, AddColErr)))
	{
		AddError(FString::Printf(TEXT("Add Collision error: %s"), *AddColErr));
		return false;
	}

	// 4. Configure Collision static switches & runtime inputs
	FVFXForgeNiagaraInspection::FModuleInputQuery Query;
	Query.AssetPath = SysPath;
	Query.EmitterName = EmitterName;
	TSharedPtr<FJsonObject> Inspection;
	if (!TestTrue(TEXT("Inspect module inputs after adding Collision succeeds"),
		FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Inspection)))
	{
		return false;
	}

	FString AuthorErr;
	Query.MaxInputsPerModule = 200;
	// Every required input must be exposed, correctly typed, authored and read back.
	auto WriteCollision = [&](const FString& Name, const FString& Type, const TSharedPtr<FJsonValue>& Value, bool bStatic) -> bool
	{
		if (!FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Inspection)) return false;
		FInspectedInput Input;
		if (!FindOrLogModuleInput(Inspection, EmitterName, TEXT("ParticleUpdate"), TEXT("Collision"), Name, Input, *this)) return false;
		if (!TestEqual(*FString::Printf(TEXT("%s declared write type"), *Name), Input.WriteType, Type)
			|| !TestEqual(*FString::Printf(TEXT("%s static-switch classification"), *Name), Input.bIsStaticSwitch, bStatic)) return false;
		AuthorErr.Reset();
		bool bAuthored = false;
		if (!bStatic && (Type == TEXT("enum") || Type == TEXT("bool")))
		{
			// Native non-static enums/bools are pin literals, not rapid iteration types.
			TSharedRef<FJsonObject> Args = MakeShared<FJsonObject>();
			Args->SetStringField(TEXT("asset_path"), SysPath);
			Args->SetStringField(TEXT("emitter_name"), EmitterName);
			Args->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
			Args->SetStringField(TEXT("module_name"), TEXT("Collision"));
			Args->SetStringField(TEXT("input_name"), Input.Name);
			Args->SetStringField(TEXT("expected_input_type"), Input.Type);
			Args->SetBoolField(TEXT("save_asset"), false);
			// The RI-only writer must refuse this route before touching parameter stores.
			Args->SetStringField(TEXT("input_type"), Type);
			Args->SetField(TEXT("value"), Value);
			TSharedPtr<FJsonObject> Refusal;
			FString RefusalCode;
			if (!TestFalse(TEXT("Non-static enum/bool RI route refused"),
				FVFXForgeNiagaraModuleInputOperations::SetModuleInput(Args, Refusal))
				|| !Refusal.IsValid() || !Refusal->TryGetStringField(TEXT("error_code"), RefusalCode)
				|| !TestEqual(TEXT("Non-static input refusal points to literal writer"), RefusalCode, FString(TEXT("INPUT_REQUIRES_LITERAL_SOURCE")))) return false;
			TSharedRef<FJsonObject> Source = MakeShared<FJsonObject>();
			Source->SetStringField(TEXT("kind"), TEXT("literal"));
			Source->SetField(TEXT("value"), Value);
			Args->SetObjectField(TEXT("source"), Source);
			TSharedPtr<FJsonObject> Result;
			bAuthored = FVFXForgeNiagaraInputSourceOperations::SetModuleInputSource(Args, Result);
			if (Result.IsValid()) Result->TryGetStringField(TEXT("error"), AuthorErr);
		}
		else
		{
			bAuthored = AuthorModuleInput(SysPath, EmitterName, TEXT("ParticleUpdate"), TEXT("Collision"), Input.Name, Input.WriteType, Value, AuthorErr);
		}
		if (!bAuthored)
		{
			AddError(FString::Printf(TEXT("%s author failed: %s"), *Name, *AuthorErr));
			return false;
		}
		if (!FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Inspection)
			|| !FindOrLogModuleInput(Inspection, EmitterName, TEXT("ParticleUpdate"), TEXT("Collision"), Name, Input, *this)
			|| !Input.Value.IsValid()) return false;
		bool bMatches = false;
		if (Type == TEXT("enum"))
		{
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			FString Actual;
			bMatches = Input.Value->TryGetObject(Obj) && Obj
				&& ((*Obj)->TryGetStringField(TEXT("display_name"), Actual) || (*Obj)->TryGetStringField(TEXT("name"), Actual))
				&& Actual.Equals(Value->AsString(), ESearchCase::IgnoreCase);
		}
		else if (Type == TEXT("bool"))
		{
			bool Actual = false;
			bMatches = Input.Value->TryGetBool(Actual) && Actual == Value->AsBool();
		}
		else if (Type == TEXT("vec3"))
		{
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			bMatches = Input.Value->TryGetObject(Obj) && Obj;
			for (const TCHAR* Axis : { TEXT("x"), TEXT("y"), TEXT("z") })
			{
				double Actual = 0;
				bMatches = bMatches && (*Obj)->TryGetNumberField(Axis, Actual)
					&& FMath::IsNearlyEqual(Actual, Value->AsObject()->GetNumberField(Axis), 1e-5);
			}
		}
		else
		{
			double Actual = 0;
			bMatches = Input.Value->TryGetNumber(Actual) && FMath::IsNearlyEqual(Actual, Value->AsNumber(), 1e-5);
		}
		return TestTrue(*FString::Printf(TEXT("%s authored readback matches"), *Name), bMatches);
	};
	auto VectorValue = [](double X, double Y, double Z) -> TSharedPtr<FJsonValue>
	{
		TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetNumberField(TEXT("x"), X);
		Obj->SetNumberField(TEXT("y"), Y);
		Obj->SetNumberField(TEXT("z"), Z);
		return MakeShared<FJsonValueObject>(Obj);
	};
	if (!WriteCollision(TEXT("CPU Collision Type"), TEXT("enum"), MakeShared<FJsonValueString>(TEXT("Analytical Planes")), true)
		|| !WriteCollision(TEXT("Radius Calculation Type"), TEXT("enum"), MakeShared<FJsonValueString>(TEXT("Custom")), true)
		|| !WriteCollision(TEXT("KillOnCollision"), TEXT("bool"), MakeShared<FJsonValueBoolean>(false), true)
		|| !WriteCollision(TEXT("Perform 2 Analytical Collision Queries"), TEXT("bool"), MakeShared<FJsonValueBoolean>(false), true)
		|| !WriteCollision(TEXT("Analytical Collision Plane Space"), TEXT("enum"), MakeShared<FJsonValueString>(TEXT("World")), false)
		|| !WriteCollision(TEXT("Analytical Collision Normal 1"), TEXT("vec3"), VectorValue(0, 0, 1), false)
		|| !WriteCollision(TEXT("Analytical Collision Plane Position 1"), TEXT("vec3"), VectorValue(0, 0, -100), false)
		|| !WriteCollision(TEXT("Particle Radius"), TEXT("float"), MakeShared<FJsonValueNumber>(2), false)
		|| !WriteCollision(TEXT("Restitution"), TEXT("float"), MakeShared<FJsonValueNumber>(1), false)
		|| !WriteCollision(TEXT("Friction"), TEXT("float"), MakeShared<FJsonValueNumber>(0), false)
		|| !WriteCollision(TEXT("Collision Enabled"), TEXT("bool"), MakeShared<FJsonValueBoolean>(true), false)) return false;

	FInspectedInput BounceFriction;
	if (FindModuleInput(Inspection, EmitterName, TEXT("ParticleUpdate"), TEXT("Collision"), TEXT("Friction During a Bounce"), BounceFriction)
		&& !WriteCollision(TEXT("Friction During a Bounce"), TEXT("float"), MakeShared<FJsonValueNumber>(0), false)) return false;

	// Verify all 7 ordered modules
	if (!VerifyNativeCollisionUpdateOrder(Fixture, System, EmitterName, *this))
	{
		return false;
	}

	// Setup PreviewScene and UNiagaraComponent
	FPreviewScene PreviewScene;
	UWorld* World = PreviewScene.GetWorld();
	if (!TestNotNull(TEXT("Preview world exists"), World)) return false;
	if (!World->FXSystem)
	{
		World->CreateFXSystem();
	}

	constexpr int32 PrecontactTicks = 6;
	constexpr int32 SimTicks = 30;
	constexpr float SimDt = 1.0f / 30.0f;

	UNiagaraComponent* Comp = NewObject<UNiagaraComponent>(World);
	Comp->SetAsset(System);
	Comp->SetForceSolo(true);
	Comp->bAutoActivate = false;
	PreviewScene.AddComponent(Comp, FTransform::Identity);
	Comp->Activate(true);

	ON_SCOPE_EXIT
	{
		Comp->Deactivate();
		PreviewScene.RemoveComponent(Comp);
	};

	const UNiagaraComponent* const TargetComp = Comp;
	const UNiagaraSystem* const TargetSys = System;

	// === STEP 1: PRECONTACT SNAPSHOT (~6 ticks) ===
	FSimResult ResultPrecontact;
	if (!TestTrue(TEXT("Precontact simulation executes"),
		ExecuteSimAndCollectSamples(Comp, PrecontactTicks, SimDt, ResultPrecontact, *this))
		|| !TestTrue(TEXT("Precontact produced particles"), ResultPrecontact.ParticleCount > 0))
	{
		return false;
	}
	// Check initial origin: particles spawn near z = 0, x/y near 0 (ShapeLocation disabled)
	for (const FSimParticleSample& P : ResultPrecontact.Particles)
	{
		TestTrue(TEXT("Precontact particle near origin XY"), FMath::Abs(P.Position.X) < 5.0f && FMath::Abs(P.Position.Y) < 5.0f);
		TestTrue(TEXT("Precontact particle downward above plane"), P.Position.Z <= 5.0f && P.Position.Z >= -45.0f);
		TestTrue(TEXT("Precontact downward velocity"), P.Velocity.Z < -150.0f);
	}

	// Reset for 30-tick baseline
	const FNiagaraSystemInstanceControllerPtr ControllerPre = Comp->GetSystemInstanceController();
	if (!TestTrue(TEXT("Controller valid after precontact"), ControllerPre.IsValid())) return false;
	ControllerPre->Reset(FNiagaraSystemInstance::EResetMode::ResetAll);

	// === STEP 2: 30-TICK BASELINE (BOUNCE CAPTURE) ===
	FSimResult ResultBaseline;
	if (!TestTrue(TEXT("Baseline collision simulation executes"),
		ExecuteSimAndCollectSamples(Comp, SimTicks, SimDt, ResultBaseline, *this))
		|| !TestTrue(TEXT("Baseline collision produced particles"), ResultBaseline.ParticleCount > 0))
	{
		return false;
	}

	// Cohort segregation: young (Age < 0.35s) vs old (Age > 0.6s)
	TArray<FSimParticleSample> YoungCohort;
	TArray<FSimParticleSample> OldCohort;
	for (const FSimParticleSample& P : ResultBaseline.Particles)
	{
		if (P.Age < 0.35f)
		{
			YoungCohort.Add(P);
		}
		else if (P.Age > 0.6f)
		{
			OldCohort.Add(P);
		}
	}

	TestTrue(TEXT("Young cohort is non-empty"), YoungCohort.Num() > 0);
	TestTrue(TEXT("Old cohort is non-empty"), OldCohort.Num() > 0);

	// Young cohort remains downward (has not hit plane yet: z > -75)
	for (const FSimParticleSample& PYoung : YoungCohort)
	{
		TestTrue(TEXT("Young particle moves downward"), PYoung.Velocity.Z < -150.0f);
		TestTrue(TEXT("Young particle is above plane"), PYoung.Position.Z > -75.0f);
	}

	// Old cohort has bounced: Vz > 50.0f (rebounded upward) and stays above plane+radius tolerance (z >= -100.5f)
	for (const FSimParticleSample& POld : OldCohort)
	{
		TestTrue(TEXT("Old particle bounced upward"), POld.Velocity.Z > 50.0f);
		TestTrue(TEXT("Old particle is above collision plane boundary"), POld.Position.Z >= -100.5f);
	}

	// === STEP 3: CONTROL - DISABLE COLLISION (idx 3) ===
	FString ColToggleErr;
	if (!TestTrue(TEXT("Disable Collision module idx 3 succeeds"),
		SetNativeChainModuleEnabled(SysPath, EmitterName, TEXT("ParticleUpdate"), 3, ModuleCollision, false, ColToggleErr)))
	{
		AddError(FString::Printf(TEXT("Disable Collision error: %s"), *ColToggleErr));
		return false;
	}

	TestTrue(TEXT("Comp same-UObject preserved after disable Collision"), Comp == TargetComp);
	TestTrue(TEXT("System asset preserved on Comp after disable Collision"), Comp->GetAsset() == TargetSys);

	const FNiagaraSystemInstanceControllerPtr ControllerColOff = Comp->GetSystemInstanceController();
	if (!TestTrue(TEXT("Controller is valid after disable Collision"), ControllerColOff.IsValid())) return false;
	ControllerColOff->Reset(FNiagaraSystemInstance::EResetMode::ResetAll);

	FSimResult ResultColOff;
	if (!TestTrue(TEXT("Collision disabled simulation executes"),
		ExecuteSimAndCollectSamples(Comp, SimTicks, SimDt, ResultColOff, *this)))
	{
		return false;
	}

	// Counts match bounce baseline
	TestEqual(TEXT("Particle count with Collision disabled matches baseline"), ResultColOff.ParticleCount, ResultBaseline.ParticleCount);

	// Old cohort crosses plane and remains downward (Z < -100, Vz < -150)
	int32 OldColOffCount = 0;
	for (const FSimParticleSample& P : ResultColOff.Particles)
	{
		if (P.Age > 0.6f)
		{
			OldColOffCount++;
			TestTrue(TEXT("Uncollided old particle moves downward"), P.Velocity.Z < -150.0f);
			TestTrue(TEXT("Uncollided old particle crosses plane"), P.Position.Z < -100.0f);
		}
	}
	TestTrue(TEXT("Old uncollided cohort found"), OldColOffCount > 0);

	// === STEP 4: RE-ENABLE COLLISION (idx 3) & RESTORE BASELINE ===
	ColToggleErr.Reset();
	if (!TestTrue(TEXT("Re-enable Collision module idx 3 succeeds"),
		SetNativeChainModuleEnabled(SysPath, EmitterName, TEXT("ParticleUpdate"), 3, ModuleCollision, true, ColToggleErr)))
	{
		AddError(FString::Printf(TEXT("Re-enable Collision error: %s"), *ColToggleErr));
		return false;
	}

	TestTrue(TEXT("Comp same-UObject preserved after re-enable Collision"), Comp == TargetComp);
	TestTrue(TEXT("System asset preserved after re-enable Collision"), Comp->GetAsset() == TargetSys);
	const FNiagaraSystemInstanceControllerPtr ControllerReenabled = Comp->GetSystemInstanceController();
	if (!TestTrue(TEXT("Controller is valid after re-enable Collision"), ControllerReenabled.IsValid())) return false;
	ControllerReenabled->Reset(FNiagaraSystemInstance::EResetMode::ResetAll);

	FSimResult ResultReenabled;
	if (!TestTrue(TEXT("Collision re-enabled simulation executes"),
		ExecuteSimAndCollectSamples(Comp, SimTicks, SimDt, ResultReenabled, *this)))
	{
		return false;
	}

	FString DiffReason;
	if (!TestTrue(TEXT("Collision re-enabled matches original baseline"),
		CompareSamplesMatch(ResultReenabled, ResultBaseline, 1e-3f, 1e-4f, DiffReason)))
	{
		AddError(FString::Printf(TEXT("Reenabled vs Baseline mismatch: %s"), *DiffReason));
		return false;
	}

	// === STEP 5: KILL ON COLLISION TEST (static false -> true) ===
	if (!TestTrue(TEXT("Re-read inputs for KillOnCollision test"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Inspection))) return false;

	if (!WriteCollision(TEXT("KillOnCollision"), TEXT("bool"), MakeShared<FJsonValueBoolean>(true), true)
		|| !WriteCollision(TEXT("Kill On Collision"), TEXT("int"), MakeShared<FJsonValueNumber>(1), false)) return false;

	TestTrue(TEXT("Comp same-UObject preserved after KillOnCollision edit"), Comp == TargetComp);
	TestTrue(TEXT("System asset preserved after KillOnCollision edit"), Comp->GetAsset() == TargetSys);
	const FNiagaraSystemInstanceControllerPtr ControllerKill = Comp->GetSystemInstanceController();
	if (!TestTrue(TEXT("Controller is valid after KillOnCollision edit"), ControllerKill.IsValid())) return false;
	ControllerKill->Reset(FNiagaraSystemInstance::EResetMode::ResetAll);

	FSimResult ResultKill;
	if (!TestTrue(TEXT("KillOnCollision simulation executes"),
		ExecuteSimAndCollectSamples(Comp, SimTicks, SimDt, ResultKill, *this)))
	{
		return false;
	}

	// Survivor count > 0 (young particles survive) and < baseline
	TestTrue(TEXT("KillOnCollision survivor count > 0"), ResultKill.ParticleCount > 0);
	TestTrue(TEXT("KillOnCollision survivor count < baseline bounce count"), ResultKill.ParticleCount < ResultBaseline.ParticleCount);

	// Old cohort (Age > 0.6s) must be completely absent (killed upon contact)
	int32 SurvivingOldCount = 0;
	for (const FSimParticleSample& P : ResultKill.Particles)
	{
		if (P.Age > 0.6f)
		{
			SurvivingOldCount++;
		}
	}
	TestEqual(TEXT("Old particles (Age > 0.6s) completely absent with KillOnCollision"), SurvivingOldCount, 0);

	// === STEP 6: RESTORE KILL ON COLLISION TO FALSE ===
	if (!TestTrue(TEXT("Re-read inputs for restore KillOnCollision"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Inspection))) return false;

	if (!WriteCollision(TEXT("KillOnCollision"), TEXT("bool"), MakeShared<FJsonValueBoolean>(false), true)) return false;

	TestTrue(TEXT("Comp same-UObject preserved after restore KillOnCollision"), Comp == TargetComp);
	TestTrue(TEXT("System asset preserved after restore KillOnCollision"), Comp->GetAsset() == TargetSys);
	const FNiagaraSystemInstanceControllerPtr ControllerKillRestored = Comp->GetSystemInstanceController();
	if (!TestTrue(TEXT("Controller is valid after restore KillOnCollision"), ControllerKillRestored.IsValid())) return false;
	ControllerKillRestored->Reset(FNiagaraSystemInstance::EResetMode::ResetAll);

	FSimResult ResultKillRestored;
	if (!TestTrue(TEXT("Restored KillOnCollision simulation executes"),
		ExecuteSimAndCollectSamples(Comp, SimTicks, SimDt, ResultKillRestored, *this)))
	{
		return false;
	}

	DiffReason.Reset();
	if (!TestTrue(TEXT("Restored KillOnCollision matches original baseline"),
		CompareSamplesMatch(ResultKillRestored, ResultBaseline, 1e-3f, 1e-4f, DiffReason)))
	{
		AddError(FString::Printf(TEXT("KillRestored vs Baseline mismatch: %s"), *DiffReason));
		return false;
	}

	// Verify update order remains 7 modules
	if (!VerifyNativeCollisionUpdateOrder(Fixture, System, EmitterName, *this))
	{
		return false;
	}

	AddInfo(FString::Printf(TEXT("Collision sim: baseline count=%d, col_off count=%d, kill survivors=%d, restored count=%d"),
		ResultBaseline.ParticleCount, ResultColOff.ParticleCount, ResultKill.ParticleCount, ResultKillRestored.ParticleCount));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNativeChainRandomRangeSimTest,
	"VFXForge.Niagara.NativeChainRandomRangeSimulation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNativeChainRandomRangeSimTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeNiagaraNativeChainTest;

	FNativeChainFixture Fixture;
	const FString EmitterName = TEXT("CPUChain");

	FSimSystemConfig Config;
	Config.SystemAssetName = TEXT("NS_NativeChainRandomRange");
	Config.EmitterAssetName = TEXT("NE_NativeChainRandomRange");
	Config.EmitterInstanceName = EmitterName;
	Config.GravityZ = -980.0;
	Config.DragVal = 0.0;
	Config.InitialVz = 250.0;
	Config.SpawnRate = 75.0;
	Config.Lifetime = 3.5;
	Config.AuthoredColor = FLinearColor(0.5f, 0.75f, 1.0f, 1.0f);
	Config.AuthoredSpriteSize = 24.0f;
	Config.RandomSeed = 12345;

	UNiagaraSystem* System = BuildNativeChainSimSystem(Fixture, Config, *this);
	if (!TestNotNull(TEXT("RandomRange simulation system built successfully"), System))
	{
		return false;
	}
	const FString SysPath = System->GetPathName();

	FVFXForgeNiagaraInspection::FModuleInputQuery Query;
	Query.AssetPath = SysPath;
	Query.EmitterName = EmitterName;
	Query.MaxInputsPerModule = 128;
	TSharedPtr<FJsonObject> Inspection;
	if (!TestTrue(TEXT("ReadModuleInputs succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Inspection)))
	{
		return false;
	}

	FInspectedInput InLifetime;
	if (!TestTrue(TEXT("Lifetime input found on InitializeParticle"),
		FindModuleInput(Inspection, EmitterName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime"), InLifetime)))
	{
		return false;
	}
	TestEqual(TEXT("Lifetime declared write type is float"), InLifetime.WriteType, FString(TEXT("float")));

	auto WriteRandomRangeLifetime = [&](double MinVal, double MaxVal) -> bool
	{
		TSharedRef<FJsonObject> RangeReq = MakeShared<FJsonObject>();
		RangeReq->SetStringField(TEXT("asset_path"), SysPath);
		RangeReq->SetStringField(TEXT("emitter_name"), EmitterName);
		RangeReq->SetStringField(TEXT("stage"), TEXT("ParticleSpawn"));
		RangeReq->SetStringField(TEXT("module_name"), TEXT("InitializeParticle"));
		RangeReq->SetStringField(TEXT("input_name"), InLifetime.Name);
		RangeReq->SetStringField(TEXT("range_type"), TEXT("float"));
		RangeReq->SetField(TEXT("minimum"), MakeShared<FJsonValueNumber>(MinVal));
		RangeReq->SetField(TEXT("maximum"), MakeShared<FJsonValueNumber>(MaxVal));
		RangeReq->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> RangeRes;
		const bool bOk = FVFXForgeNiagaraInputSourceOperations::SetModuleInputRandomRange(RangeReq, RangeRes);
		if (!bOk)
		{
			AddError(FString::Printf(TEXT("SetModuleInputRandomRange failed [%.1f..%.1f]: %s"),
				MinVal, MaxVal, RangeRes.IsValid() ? *RangeRes->GetStringField(TEXT("error_message")) : TEXT("unknown")));
		}
		return bOk && Succeeded(RangeRes);
	};

	// 1. Author RandomRange [2.0, 4.0]
	if (!TestTrue(TEXT("Author RandomRange Lifetime [2..4] succeeds"), WriteRandomRangeLifetime(2.0, 4.0)))
	{
		return false;
	}

	// Inspect dynamic input source and script path
	TSharedPtr<FJsonObject> PostRangeInspection;
	if (!TestTrue(TEXT("ReadModuleInputs after dynamic input author succeeds"),
		FVFXForgeNiagaraInspection::ReadModuleInputs(Query, PostRangeInspection)))
	{
		return false;
	}
	FInspectedInput InLifetimeAfter;
	if (!TestTrue(TEXT("Inspect Lifetime dynamic input after author"),
		FindModuleInput(PostRangeInspection, EmitterName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime"), InLifetimeAfter)))
	{
		return false;
	}
	TestEqual(TEXT("Lifetime input source is dynamic_input"), InLifetimeAfter.Source, FString(TEXT("dynamic_input")));
	bool bNativeRandomScript = false;
	for (TObjectIterator<UNiagaraNodeFunctionCall> It; It; ++It)
	{
		if (It->GetOutermost() == System->GetOutermost() && It->FunctionScript
			&& It->FunctionScript->GetPathName() == TEXT("/Niagara/DynamicInputs/UniformRange/V2/RandomRangeFloat.RandomRangeFloat"))
		{
			bNativeRandomScript = true;
		}
	}
	TestTrue(TEXT("Fixture references native RandomRangeFloat script"), bNativeRandomScript);
	TestTrue(TEXT("Unsaved dynamic graph edit marks fixture package dirty"), System->GetOutermost()->IsDirty());

	// Setup PreviewScene and UNiagaraComponent
	FPreviewScene PreviewScene;
	UWorld* World = PreviewScene.GetWorld();
	if (!TestNotNull(TEXT("Preview world exists"), World)) return false;
	if (!World->FXSystem)
	{
		World->CreateFXSystem();
	}

	constexpr int32 SimTicks = 30;
	constexpr float SimDt = 1.0f / 30.0f;

	UNiagaraComponent* Comp = NewObject<UNiagaraComponent>(World);
	Comp->SetAsset(System);
	Comp->SetForceSolo(true);
	Comp->bAutoActivate = false;
	PreviewScene.AddComponent(Comp, FTransform::Identity);
	Comp->Activate(true);

	ON_SCOPE_EXIT
	{
		Comp->Deactivate();
		PreviewScene.RemoveComponent(Comp);
	};

	const UNiagaraComponent* const TargetComp = Comp;
	const UNiagaraSystem* const TargetSys = System;

	auto StrictSortParticles = [](TArray<FSimParticleSample>& Samples)
	{
		Samples.Sort([](const FSimParticleSample& A, const FSimParticleSample& B)
		{
			if (A.Age != B.Age) return A.Age < B.Age;
			if (A.Lifetime != B.Lifetime) return A.Lifetime < B.Lifetime;
			if (A.Position.X != B.Position.X) return A.Position.X < B.Position.X;
			if (A.Position.Y != B.Position.Y) return A.Position.Y < B.Position.Y;
			if (A.Position.Z != B.Position.Z) return A.Position.Z < B.Position.Z;
			if (A.Velocity.X != B.Velocity.X) return A.Velocity.X < B.Velocity.X;
			if (A.Velocity.Y != B.Velocity.Y) return A.Velocity.Y < B.Velocity.Y;
			return A.Velocity.Z < B.Velocity.Z;
		});
	};

	// === STEP 1: BASELINE RUN (Range 2..4) ===
	FSimResult ResultBaseline;
	if (!TestTrue(TEXT("Baseline RandomRange simulation executes"),
		ExecuteSimAndCollectSamples(Comp, SimTicks, SimDt, ResultBaseline, *this)))
	{
		return false;
	}
	TestEqual(TEXT("Baseline particle count is 72"), ResultBaseline.ParticleCount, 72);
	if (ResultBaseline.Particles.Num() == 0) return false;

	float MinLife = ResultBaseline.Particles[0].Lifetime;
	float MaxLife = ResultBaseline.Particles[0].Lifetime;
	for (const FSimParticleSample& P : ResultBaseline.Particles)
	{
		TestTrue(TEXT("Particle Lifetime >= 2.0"), P.Lifetime >= 2.0f - 1e-4f);
		TestTrue(TEXT("Particle Lifetime <= 4.0"), P.Lifetime <= 4.0f + 1e-4f);
		MinLife = FMath::Min(MinLife, P.Lifetime);
		MaxLife = FMath::Max(MaxLife, P.Lifetime);
	}
	TestTrue(TEXT("Baseline Lifetime spread > 0.1s"), (MaxLife - MinLife) > 0.1f);

	TArray<FSimParticleSample> SortedBaseline = ResultBaseline.Particles;
	StrictSortParticles(SortedBaseline);

	// === STEP 2: RESET REPEAT MATCHES ===
	TestTrue(TEXT("Comp same-UObject preserved before repeat"), Comp == TargetComp);
	TestTrue(TEXT("System asset preserved before repeat"), Comp->GetAsset() == TargetSys);
	const FNiagaraSystemInstanceControllerPtr ControllerRepeat = Comp->GetSystemInstanceController();
	if (!TestTrue(TEXT("Controller is valid before repeat"), ControllerRepeat.IsValid())) return false;
	ControllerRepeat->Reset(FNiagaraSystemInstance::EResetMode::ResetAll);

	FSimResult ResultRepeat;
	if (!TestTrue(TEXT("Repeat RandomRange simulation executes"),
		ExecuteSimAndCollectSamples(Comp, SimTicks, SimDt, ResultRepeat, *this)))
	{
		return false;
	}
	TestEqual(TEXT("Repeat particle count equals 72"), ResultRepeat.ParticleCount, 72);

	TArray<FSimParticleSample> SortedRepeat = ResultRepeat.Particles;
	StrictSortParticles(SortedRepeat);

	if (!TestEqual(TEXT("Sorted repeat count matches baseline"), SortedRepeat.Num(), SortedBaseline.Num())) return false;
	for (int32 i = 0; i < SortedRepeat.Num(); ++i)
	{
		TestTrue(TEXT("Repeat particle matches baseline strictly"),
			FMath::IsNearlyEqual(SortedRepeat[i].Age, SortedBaseline[i].Age, 1e-4f)
			&& FMath::IsNearlyEqual(SortedRepeat[i].Lifetime, SortedBaseline[i].Lifetime, 1e-4f)
			&& SortedRepeat[i].Position.Equals(SortedBaseline[i].Position, 1e-3f)
			&& SortedRepeat[i].Velocity.Equals(SortedBaseline[i].Velocity, 1e-3f));
	}

	// === STEP 3: CHANGE TO RANGE [5.0, 7.0] ===
	if (!TestTrue(TEXT("Reauthor RandomRange Lifetime [5..7] succeeds"), WriteRandomRangeLifetime(5.0, 7.0)))
	{
		return false;
	}

	TestTrue(TEXT("Comp same-UObject preserved after Range [5..7] edit"), Comp == TargetComp);
	TestTrue(TEXT("System asset preserved after Range [5..7] edit"), Comp->GetAsset() == TargetSys);
	const FNiagaraSystemInstanceControllerPtr ControllerRange57 = Comp->GetSystemInstanceController();
	if (!TestTrue(TEXT("Controller is valid after Range [5..7] edit"), ControllerRange57.IsValid())) return false;
	ControllerRange57->Reset(FNiagaraSystemInstance::EResetMode::ResetAll);

	FSimResult ResultRange57;
	if (!TestTrue(TEXT("Range [5..7] simulation executes"),
		ExecuteSimAndCollectSamples(Comp, SimTicks, SimDt, ResultRange57, *this)))
	{
		return false;
	}
	TestEqual(TEXT("Range [5..7] particle count is 72"), ResultRange57.ParticleCount, 72);
	if (ResultRange57.Particles.Num() == 0) return false;

	float MinLife57 = ResultRange57.Particles[0].Lifetime;
	float MaxLife57 = ResultRange57.Particles[0].Lifetime;
	for (const FSimParticleSample& P : ResultRange57.Particles)
	{
		TestTrue(TEXT("Particle Lifetime >= 5.0"), P.Lifetime >= 5.0f - 1e-4f);
		TestTrue(TEXT("Particle Lifetime <= 7.0"), P.Lifetime <= 7.0f + 1e-4f);
		MinLife57 = FMath::Min(MinLife57, P.Lifetime);
		MaxLife57 = FMath::Max(MaxLife57, P.Lifetime);
	}
	TestTrue(TEXT("Range [5..7] Lifetime spread > 0.1s"), (MaxLife57 - MinLife57) > 0.1f);

	TArray<FSimParticleSample> SortedRange57 = ResultRange57.Particles;
	StrictSortParticles(SortedRange57);

	bool bAnyLifetimeDiff = false;
	for (int32 i = 0; i < FMath::Min(SortedRange57.Num(), SortedBaseline.Num()); ++i)
	{
		if (!FMath::IsNearlyEqual(SortedRange57[i].Lifetime, SortedBaseline[i].Lifetime, 0.1f))
		{
			bAnyLifetimeDiff = true;
			break;
		}
	}
	TestTrue(TEXT("Range [5..7] lifetimes differ from [2..4] baseline"), bAnyLifetimeDiff);

	// === STEP 4: RESTORE BASELINE RANGE [2.0, 4.0] ===
	if (!TestTrue(TEXT("Restore RandomRange Lifetime [2..4] succeeds"), WriteRandomRangeLifetime(2.0, 4.0)))
	{
		return false;
	}

	TestTrue(TEXT("Comp same-UObject preserved after restore [2..4]"), Comp == TargetComp);
	TestTrue(TEXT("System asset preserved after restore [2..4]"), Comp->GetAsset() == TargetSys);
	const FNiagaraSystemInstanceControllerPtr ControllerRestored = Comp->GetSystemInstanceController();
	if (!TestTrue(TEXT("Controller is valid after restore [2..4]"), ControllerRestored.IsValid())) return false;
	ControllerRestored->Reset(FNiagaraSystemInstance::EResetMode::ResetAll);

	FSimResult ResultRestored;
	if (!TestTrue(TEXT("Restored [2..4] simulation executes"),
		ExecuteSimAndCollectSamples(Comp, SimTicks, SimDt, ResultRestored, *this)))
	{
		return false;
	}
	TestEqual(TEXT("Restored particle count is 72"), ResultRestored.ParticleCount, 72);

	TArray<FSimParticleSample> SortedRestored = ResultRestored.Particles;
	StrictSortParticles(SortedRestored);

	if (!TestEqual(TEXT("Sorted restored count matches baseline"), SortedRestored.Num(), SortedBaseline.Num())) return false;
	for (int32 i = 0; i < SortedRestored.Num(); ++i)
	{
		TestTrue(TEXT("Restored particle matches original baseline strictly"),
			FMath::IsNearlyEqual(SortedRestored[i].Age, SortedBaseline[i].Age, 1e-4f)
			&& FMath::IsNearlyEqual(SortedRestored[i].Lifetime, SortedBaseline[i].Lifetime, 1e-4f)
			&& SortedRestored[i].Position.Equals(SortedBaseline[i].Position, 1e-3f)
			&& SortedRestored[i].Velocity.Equals(SortedBaseline[i].Velocity, 1e-3f));
	}

	AddInfo(FString::Printf(TEXT("RandomRange sim: baseline min/max=%.2f/%.2f, range57 min/max=%.2f/%.2f, count=%d"),
		MinLife, MaxLife, MinLife57, MaxLife57, ResultBaseline.ParticleCount));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNativeChainCurveSimTest,
	"VFXForge.Niagara.NativeChainCurveSimulation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNativeChainCurveSimTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeNiagaraNativeChainTest;

	FNativeChainFixture Fixture;
	const FString EmitterName = TEXT("CPUChain");

	FSimSystemConfig Config;
	Config.SystemAssetName = TEXT("NS_NativeChainCurve");
	Config.EmitterAssetName = TEXT("NE_NativeChainCurve");
	Config.EmitterInstanceName = EmitterName;
	Config.GravityZ = -980.0;
	Config.DragVal = 0.0;
	Config.InitialVz = 250.0;
	Config.SpawnRate = 75.0;
	Config.Lifetime = 3.5;
	Config.AuthoredColor = FLinearColor(0.5f, 0.75f, 1.0f, 1.0f);
	Config.AuthoredSpriteSize = 24.0f;
	Config.RandomSeed = 12345;

	UNiagaraSystem* System = BuildNativeChainSimSystem(Fixture, Config, *this);
	if (!TestNotNull(TEXT("Curve simulation system built successfully"), System))
	{
		return false;
	}
	const FString SysPath = System->GetPathName();

	FVFXForgeNiagaraInspection::FModuleInputQuery Query;
	Query.AssetPath = SysPath;
	Query.EmitterName = EmitterName;
	Query.MaxInputsPerModule = 128;
	TSharedPtr<FJsonObject> Inspection;
	if (!TestTrue(TEXT("ReadModuleInputs succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Inspection)))
	{
		return false;
	}

	FInspectedInput InScaleFactor;
	if (!TestTrue(TEXT("Scale Factor input found on ScaleSpriteSize"),
		FindModuleInput(Inspection, EmitterName, TEXT("ParticleUpdate"), TEXT("ScaleSpriteSize"), TEXT("Scale Factor"), InScaleFactor)))
	{
		return false;
	}
	TestEqual(TEXT("Scale Factor declared write type is vec2"), InScaleFactor.WriteType, FString(TEXT("vec2")));

	auto WriteVec2Curve = [&](double V0, double V1, const TCHAR* InterpStr) -> bool
	{
		TSharedRef<FJsonObject> CurveReq = MakeShared<FJsonObject>();
		CurveReq->SetStringField(TEXT("asset_path"), SysPath);
		CurveReq->SetStringField(TEXT("emitter_name"), EmitterName);
		CurveReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		CurveReq->SetStringField(TEXT("module_name"), TEXT("ScaleSpriteSize"));
		CurveReq->SetStringField(TEXT("input_name"), InScaleFactor.Name);
		CurveReq->SetStringField(TEXT("input_type"), TEXT("vec2"));

		auto MakeVec2Key = [](double T, double V, const TCHAR* Interp) -> TSharedPtr<FJsonValue>
		{
			TSharedRef<FJsonObject> KeyObj = MakeShared<FJsonObject>();
			KeyObj->SetNumberField(TEXT("time"), T);
			TSharedRef<FJsonObject> ValObj = MakeShared<FJsonObject>();
			ValObj->SetNumberField(TEXT("x"), V);
			ValObj->SetNumberField(TEXT("y"), V);
			KeyObj->SetObjectField(TEXT("value"), ValObj);
			KeyObj->SetStringField(TEXT("interp"), Interp);
			return MakeShared<FJsonValueObject>(KeyObj);
		};

		TArray<TSharedPtr<FJsonValue>> Keys;
		Keys.Add(MakeVec2Key(0.0, V0, InterpStr));
		Keys.Add(MakeVec2Key(1.0, V1, InterpStr));
		CurveReq->SetArrayField(TEXT("keys"), Keys);
		CurveReq->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> CurveRes;
		const bool bOk = FVFXForgeNiagaraCurveInputOperations::SetModuleInputCurve(CurveReq, CurveRes);
		if (!bOk)
		{
			AddError(FString::Printf(TEXT("SetModuleInputCurve failed [%.1f..%.1f]: %s"),
				V0, V1, CurveRes.IsValid() ? *CurveRes->GetStringField(TEXT("error_message")) : TEXT("unknown")));
		}
		return bOk && Succeeded(CurveRes);
	};
	auto VerifyCurveOwnership = [&]()
	{
		int32 OwnedReferences = 0;
		for (TObjectIterator<UNiagaraNodeInput> It; It; ++It)
		{
			if (It->GetOutermost() != System->GetOutermost()) continue;
			UNiagaraDataInterfaceVector2DCurve* DI = Cast<UNiagaraDataInterfaceVector2DCurve>(
				VFXForgeNiagaraStackAccess::FindInputNodeDataInterface(**It));
			if (!DI) continue;
			++OwnedReferences;
			TestTrue(TEXT("Curve DI belongs to fixture package"), DI->GetOutermost() == System->GetOutermost());
		}
		TestEqual(TEXT("Exactly one authored curve DI reference"), OwnedReferences, 1);
	};

	auto VerifyCurveReadbackKeys = [&](int32 ExpectedKeyCount, double ExpectedV0, double ExpectedV1) -> bool
	{
		TSharedRef<FJsonObject> ReadReq = MakeShared<FJsonObject>();
		ReadReq->SetStringField(TEXT("asset_path"), SysPath);
		ReadReq->SetStringField(TEXT("emitter_name"), EmitterName);
		ReadReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
		ReadReq->SetStringField(TEXT("module_name"), TEXT("ScaleSpriteSize"));
		ReadReq->SetStringField(TEXT("input_name"), InScaleFactor.Name);
		ReadReq->SetStringField(TEXT("input_type"), TEXT("vec2"));

		TSharedPtr<FJsonObject> ReadRes;
		if (!TestTrue(TEXT("GetModuleInputCurve succeeds"),
			FVFXForgeNiagaraCurveInputOperations::GetModuleInputCurve(ReadReq, ReadRes))
			|| !TestTrue(TEXT("GetModuleInputCurve reports success"), Succeeded(ReadRes)))
		{
			return false;
		}

		double KeyCount = 0;
		if (!TestTrue(TEXT("Curve key count present"), ReadRes->TryGetNumberField(TEXT("key_count"), KeyCount))) return false;
		TestEqual(TEXT("Curve key count matches"), static_cast<int32>(KeyCount), ExpectedKeyCount);
		bool bAligned = false;
		TestTrue(TEXT("Curve keys aligned"), ReadRes->TryGetBoolField(TEXT("keys_aligned"), bAligned) && bAligned);
		TestEqual(TEXT("Native curve script"), ReadRes->GetStringField(TEXT("dynamic_input_script")),
			FString(TEXT("/Niagara/DynamicInputs/ValueFromCurve/Vector2DFromCurve.Vector2DFromCurve")));
		VerifyCurveOwnership();

		const TArray<TSharedPtr<FJsonValue>>* Keys = nullptr;
		if (!TestTrue(TEXT("Keys array present"), ReadRes->TryGetArrayField(TEXT("keys"), Keys)) || !Keys || Keys->Num() < 2)
		{
			return false;
		}

		const TSharedPtr<FJsonObject>* K0 = nullptr;
		const TSharedPtr<FJsonObject>* K1 = nullptr;
		if (!TestTrue(TEXT("Both curve keys are objects"), (*Keys)[0]->TryGetObject(K0) && (*Keys)[1]->TryGetObject(K1))) return false;
		{
			TestEqual(TEXT("Key 0 time"), (*K0)->GetNumberField(TEXT("time")), 0.0);
			TestEqual(TEXT("Key 1 time"), (*K1)->GetNumberField(TEXT("time")), 1.0);
			const TSharedPtr<FJsonObject>* V0 = nullptr;
			const TSharedPtr<FJsonObject>* V1 = nullptr;
			if (!TestTrue(TEXT("Both key values are objects"), (*K0)->TryGetObjectField(TEXT("value"), V0) && (*K1)->TryGetObjectField(TEXT("value"), V1))) return false;
			{
				double X0 = 0, Y0 = 0, X1 = 0, Y1 = 0;
				if (!TestTrue(TEXT("All curve key components present"),
					(*V0)->TryGetNumberField(TEXT("x"), X0) && (*V0)->TryGetNumberField(TEXT("y"), Y0)
					&& (*V1)->TryGetNumberField(TEXT("x"), X1) && (*V1)->TryGetNumberField(TEXT("y"), Y1))) return false;
				TestTrue(TEXT("Key 0 matches expected value"), FMath::IsNearlyEqual(X0, ExpectedV0, 1e-4) && FMath::IsNearlyEqual(Y0, ExpectedV0, 1e-4));
				TestTrue(TEXT("Key 1 matches expected value"), FMath::IsNearlyEqual(X1, ExpectedV1, 1e-4) && FMath::IsNearlyEqual(Y1, ExpectedV1, 1e-4));
			}
		}
		return true;
	};

	// 1. Author Ramp Curve [1.0 -> 3.0]
	if (!TestTrue(TEXT("Author Ramp Curve [1..3] succeeds"), WriteVec2Curve(1.0, 3.0, TEXT("linear"))))
	{
		return false;
	}
	if (!VerifyCurveReadbackKeys(2, 1.0, 3.0))
	{
		return false;
	}

	// Inspect dynamic input source on Scale Factor
	TSharedPtr<FJsonObject> PostCurveInspection;
	if (!TestTrue(TEXT("ReadModuleInputs after curve author succeeds"),
		FVFXForgeNiagaraInspection::ReadModuleInputs(Query, PostCurveInspection)))
	{
		return false;
	}
	FInspectedInput InScaleFactorAfter;
	if (!TestTrue(TEXT("Inspect Scale Factor after curve author"),
		FindModuleInput(PostCurveInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("ScaleSpriteSize"), TEXT("Scale Factor"), InScaleFactorAfter)))
	{
		return false;
	}
	TestEqual(TEXT("Scale Factor source is dynamic_input"), InScaleFactorAfter.Source, FString(TEXT("dynamic_input")));
	TestTrue(TEXT("Unsaved curve graph edit marks fixture package dirty"), System->GetOutermost()->IsDirty());

	// Setup PreviewScene and UNiagaraComponent
	FPreviewScene PreviewScene;
	UWorld* World = PreviewScene.GetWorld();
	if (!TestNotNull(TEXT("Preview world exists"), World)) return false;
	if (!World->FXSystem)
	{
		World->CreateFXSystem();
	}

	constexpr int32 SimTicks = 30;
	constexpr float SimDt = 1.0f / 30.0f;

	UNiagaraComponent* Comp = NewObject<UNiagaraComponent>(World);
	Comp->SetAsset(System);
	Comp->SetForceSolo(true);
	Comp->bAutoActivate = false;
	PreviewScene.AddComponent(Comp, FTransform::Identity);
	Comp->Activate(true);

	ON_SCOPE_EXIT
	{
		Comp->Deactivate();
		PreviewScene.RemoveComponent(Comp);
	};

	const UNiagaraComponent* const TargetComp = Comp;
	const UNiagaraSystem* const TargetSys = System;

	auto StrictSortParticles = [](TArray<FSimParticleSample>& Samples)
	{
		Samples.Sort([](const FSimParticleSample& A, const FSimParticleSample& B)
		{
			if (A.Age != B.Age) return A.Age < B.Age;
			if (A.Lifetime != B.Lifetime) return A.Lifetime < B.Lifetime;
			if (A.Position.X != B.Position.X) return A.Position.X < B.Position.X;
			if (A.Position.Y != B.Position.Y) return A.Position.Y < B.Position.Y;
			if (A.Position.Z != B.Position.Z) return A.Position.Z < B.Position.Z;
			if (A.Velocity.X != B.Velocity.X) return A.Velocity.X < B.Velocity.X;
			if (A.Velocity.Y != B.Velocity.Y) return A.Velocity.Y < B.Velocity.Y;
			return A.Velocity.Z < B.Velocity.Z;
		});
	};

	// === STEP 1: BASELINE RAMP SIMULATION ===
	FSimResult ResultBaseline;
	if (!TestTrue(TEXT("Baseline Ramp simulation executes"),
		ExecuteSimAndCollectSamples(Comp, SimTicks, SimDt, ResultBaseline, *this)))
	{
		return false;
	}
	TestEqual(TEXT("Baseline Ramp particle count is 72"), ResultBaseline.ParticleCount, 72);
	if (ResultBaseline.Particles.Num() == 0) return false;

	float MinAge = ResultBaseline.Particles[0].Age;
	float MaxAge = ResultBaseline.Particles[0].Age;
	float MinSizeX = ResultBaseline.Particles[0].SpriteSize.X;
	float MaxSizeX = ResultBaseline.Particles[0].SpriteSize.X;

	for (const FSimParticleSample& P : ResultBaseline.Particles)
	{
		const float ExpectedFactor = 1.0f + 2.0f * (P.Age / P.Lifetime);
		const float ExpectedSize = 24.0f * ExpectedFactor;
		TestTrue(TEXT("SpriteSize.X matches analytic curve formula within 0.02cm"),
			FMath::IsNearlyEqual(P.SpriteSize.X, ExpectedSize, 0.02f));
		TestTrue(TEXT("SpriteSize.Y matches analytic curve formula within 0.02cm"),
			FMath::IsNearlyEqual(P.SpriteSize.Y, ExpectedSize, 0.02f));

		MinAge = FMath::Min(MinAge, P.Age);
		MaxAge = FMath::Max(MaxAge, P.Age);
		MinSizeX = FMath::Min(MinSizeX, P.SpriteSize.X);
		MaxSizeX = FMath::Max(MaxSizeX, P.SpriteSize.X);
	}
	TestTrue(TEXT("Age spread > 0.5s"), (MaxAge - MinAge) > 0.5f);
	TestTrue(TEXT("Size spread > 1.0cm"), (MaxSizeX - MinSizeX) > 1.0f);

	TArray<FSimParticleSample> SortedBaseline = ResultBaseline.Particles;
	StrictSortParticles(SortedBaseline);

	// === STEP 2: REAPPLY FLAT 2.0 CURVE ===
	if (!TestTrue(TEXT("Reapply Flat 2.0 curve succeeds"), WriteVec2Curve(2.0, 2.0, TEXT("linear"))))
	{
		return false;
	}
	if (!VerifyCurveReadbackKeys(2, 2.0, 2.0))
	{
		return false;
	}

	TestTrue(TEXT("Comp same-UObject preserved after Flat 2.0 edit"), Comp == TargetComp);
	TestTrue(TEXT("System asset preserved after Flat 2.0 edit"), Comp->GetAsset() == TargetSys);
	const FNiagaraSystemInstanceControllerPtr ControllerFlat = Comp->GetSystemInstanceController();
	if (!TestTrue(TEXT("Controller is valid after Flat 2.0 edit"), ControllerFlat.IsValid())) return false;
	ControllerFlat->Reset(FNiagaraSystemInstance::EResetMode::ResetAll);

	FSimResult ResultFlat;
	if (!TestTrue(TEXT("Flat 2.0 curve simulation executes"),
		ExecuteSimAndCollectSamples(Comp, SimTicks, SimDt, ResultFlat, *this)))
	{
		return false;
	}
	TestEqual(TEXT("Flat 2.0 particle count is 72"), ResultFlat.ParticleCount, 72);

	for (const FSimParticleSample& P : ResultFlat.Particles)
	{
		TestTrue(TEXT("Flat particle SpriteSize.X is 48.0 within 0.02cm"), FMath::IsNearlyEqual(P.SpriteSize.X, 48.0f, 0.02f));
		TestTrue(TEXT("Flat particle SpriteSize.Y is 48.0 within 0.02cm"), FMath::IsNearlyEqual(P.SpriteSize.Y, 48.0f, 0.02f));
	}

	// === STEP 3: REAPPLY RAMP [1.0 -> 3.0] & COMPARE WITH BASELINE ===
	if (!TestTrue(TEXT("Reapply Ramp [1..3] curve succeeds"), WriteVec2Curve(1.0, 3.0, TEXT("linear"))))
	{
		return false;
	}
	if (!VerifyCurveReadbackKeys(2, 1.0, 3.0))
	{
		return false;
	}

	TestTrue(TEXT("Comp same-UObject preserved after restore Ramp"), Comp == TargetComp);
	TestTrue(TEXT("System asset preserved after restore Ramp"), Comp->GetAsset() == TargetSys);
	const FNiagaraSystemInstanceControllerPtr ControllerRestored = Comp->GetSystemInstanceController();
	if (!TestTrue(TEXT("Controller is valid after restore Ramp"), ControllerRestored.IsValid())) return false;
	ControllerRestored->Reset(FNiagaraSystemInstance::EResetMode::ResetAll);

	FSimResult ResultRestored;
	if (!TestTrue(TEXT("Restored Ramp simulation executes"),
		ExecuteSimAndCollectSamples(Comp, SimTicks, SimDt, ResultRestored, *this)))
	{
		return false;
	}
	TestEqual(TEXT("Restored Ramp particle count is 72"), ResultRestored.ParticleCount, 72);

	TArray<FSimParticleSample> SortedRestored = ResultRestored.Particles;
	StrictSortParticles(SortedRestored);

	if (!TestEqual(TEXT("Sorted restored count matches baseline"), SortedRestored.Num(), SortedBaseline.Num())) return false;
	for (int32 i = 0; i < SortedRestored.Num(); ++i)
	{
		TestTrue(TEXT("Restored curve particle matches baseline strictly"),
			FMath::IsNearlyEqual(SortedRestored[i].Age, SortedBaseline[i].Age, 1e-4f)
			&& FMath::IsNearlyEqual(SortedRestored[i].Lifetime, SortedBaseline[i].Lifetime, 1e-4f)
			&& SortedRestored[i].Position.Equals(SortedBaseline[i].Position, 1e-3f)
			&& SortedRestored[i].Velocity.Equals(SortedBaseline[i].Velocity, 1e-3f)
			&& FMath::IsNearlyEqual(SortedRestored[i].SpriteSize.X, SortedBaseline[i].SpriteSize.X, 1e-4f)
			&& FMath::IsNearlyEqual(SortedRestored[i].SpriteSize.Y, SortedBaseline[i].SpriteSize.Y, 1e-4f));
	}

	AddInfo(FString::Printf(TEXT("Curve sim: baseline min/max size=%.2f/%.2f, flat count=%d, restored count=%d"),
		MinSizeX, MaxSizeX, ResultFlat.ParticleCount, ResultRestored.ParticleCount));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNativeChainUserLinkSimTest,
	"VFXForge.Niagara.NativeChainUserLinkSimulation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNativeChainUserLinkSimTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeNiagaraNativeChainTest;

	FNativeChainFixture Fixture;
	const FString EmitterName = TEXT("CPUChain");

	FSimSystemConfig Config;
	Config.SystemAssetName = TEXT("NS_NativeChainUserLink");
	Config.EmitterAssetName = TEXT("NE_NativeChainUserLink");
	Config.EmitterInstanceName = EmitterName;
	Config.GravityZ = -980.0;
	Config.DragVal = 0.0;
	Config.InitialVz = 250.0;
	Config.SpawnRate = 75.0;
	Config.Lifetime = 3.5;
	Config.AuthoredColor = FLinearColor(0.5f, 0.75f, 1.0f, 1.0f);
	Config.AuthoredSpriteSize = 24.0f;
	Config.RandomSeed = 12345;

	UNiagaraSystem* System = BuildNativeChainSimSystem(Fixture, Config, *this);
	if (!TestNotNull(TEXT("UserLink simulation system built successfully"), System))
	{
		return false;
	}
	const FString SysPath = System->GetPathName();

	// Step A: Add public User.NativeSpawnRate float 75.0 BEFORE linking SpawnRate
	TSharedRef<FJsonObject> AddUserParamReq = MakeShared<FJsonObject>();
	AddUserParamReq->SetStringField(TEXT("asset_path"), SysPath);
	AddUserParamReq->SetStringField(TEXT("param_name"), TEXT("NativeSpawnRate"));
	AddUserParamReq->SetStringField(TEXT("param_type"), TEXT("float"));
	AddUserParamReq->SetNumberField(TEXT("value"), 75.0);
	AddUserParamReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> AddUserParamRes;
	if (!TestTrue(TEXT("AddUserParameter NativeSpawnRate succeeds"),
		FVFXForgeNiagaraUserParameterOperations::AddUserParameter(AddUserParamReq, AddUserParamRes))
		|| !TestTrue(TEXT("AddUserParameter reports success"), Succeeded(AddUserParamRes)))
	{
		return false;
	}

	// Verify asset default via GetUserParameterDefaults
	TSharedRef<FJsonObject> GetUserParamReq = MakeShared<FJsonObject>();
	GetUserParamReq->SetStringField(TEXT("asset_path"), SysPath);
	GetUserParamReq->SetStringField(TEXT("param_name"), TEXT("NativeSpawnRate"));
	TSharedPtr<FJsonObject> GetUserParamRes;
	if (!TestTrue(TEXT("GetUserParameterDefaults succeeds"),
		FVFXForgeNiagaraUserParameterOperations::GetUserParameterDefaults(GetUserParamReq, GetUserParamRes))
		|| !TestTrue(TEXT("GetUserParameterDefaults reports success"), Succeeded(GetUserParamRes)))
	{
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* RetParams = nullptr;
	if (!TestTrue(TEXT("GetUserParameterDefaults returns parameters array"),
		GetUserParamRes->TryGetArrayField(TEXT("parameters"), RetParams) && RetParams && RetParams->Num() == 1))
	{
		return false;
	}
	const TSharedPtr<FJsonObject>* ParamObj = nullptr;
	double StoredDefVal = 0.0;
	if (!TestTrue(TEXT("Parameter object valid"), (*RetParams)[0]->TryGetObject(ParamObj) && ParamObj)
		|| !TestTrue(TEXT("Asset default value is 75.0"), (*ParamObj)->TryGetNumberField(TEXT("value"), StoredDefVal) && FMath::IsNearlyEqual(float(StoredDefVal), 75.0f, 1e-4f)))
	{
		return false;
	}

	// Step B: Query module inputs to locate SpawnRate input
	FVFXForgeNiagaraInspection::FModuleInputQuery Query;
	Query.AssetPath = SysPath;
	Query.EmitterName = EmitterName;
	Query.MaxInputsPerModule = 128;
	TSharedPtr<FJsonObject> Inspection;
	if (!TestTrue(TEXT("ReadModuleInputs succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Inspection)))
	{
		return false;
	}

	FInspectedInput InSpawnRate;
	if (!TestTrue(TEXT("SpawnRate input found on SpawnRate module"),
		FindModuleInput(Inspection, EmitterName, TEXT("EmitterUpdate"), TEXT("SpawnRate"), TEXT("SpawnRate"), InSpawnRate)))
	{
		return false;
	}

	// Step C: Link SpawnRate exact input via public SetModuleInputSource linked_parameter
	TSharedRef<FJsonObject> LinkReq = MakeShared<FJsonObject>();
	LinkReq->SetStringField(TEXT("asset_path"), SysPath);
	LinkReq->SetStringField(TEXT("emitter_name"), EmitterName);
	LinkReq->SetStringField(TEXT("stage"), TEXT("EmitterUpdate"));
	LinkReq->SetStringField(TEXT("module_name"), TEXT("SpawnRate"));
	LinkReq->SetStringField(TEXT("input_name"), InSpawnRate.Name);
	LinkReq->SetBoolField(TEXT("save_asset"), false);

	TSharedRef<FJsonObject> LinkSource = MakeShared<FJsonObject>();
	LinkSource->SetStringField(TEXT("kind"), TEXT("linked_parameter"));
	LinkSource->SetStringField(TEXT("parameter_name"), TEXT("User.NativeSpawnRate"));
	LinkReq->SetObjectField(TEXT("source"), LinkSource);

	TSharedPtr<FJsonObject> LinkRes;
	if (!TestTrue(TEXT("SetModuleInputSource linked_parameter succeeds"),
		FVFXForgeNiagaraInputSourceOperations::SetModuleInputSource(LinkReq, LinkRes))
		|| !TestTrue(TEXT("SetModuleInputSource reports success"), Succeeded(LinkRes)))
	{
		return false;
	}

	// Readback verification of linked source
	TSharedPtr<FJsonObject> PostLinkInspection;
	if (!TestTrue(TEXT("ReadModuleInputs post-link succeeds"),
		FVFXForgeNiagaraInspection::ReadModuleInputs(Query, PostLinkInspection)))
	{
		return false;
	}
	FInspectedInput InLinkedCheck;
	if (!TestTrue(TEXT("Inspect linked SpawnRate input"),
		FindModuleInput(PostLinkInspection, EmitterName, TEXT("EmitterUpdate"), TEXT("SpawnRate"), TEXT("SpawnRate"), InLinkedCheck)))
	{
		return false;
	}
	TestEqual(TEXT("Linked SpawnRate source is linked_parameter"), InLinkedCheck.Source, FString(TEXT("linked_parameter")));

	// Setup PreviewScene and UNiagaraComponent
	FPreviewScene PreviewScene;
	UWorld* World = PreviewScene.GetWorld();
	if (!TestNotNull(TEXT("Preview world exists"), World)) return false;
	if (!World->FXSystem)
	{
		World->CreateFXSystem();
	}

	constexpr int32 SimTicks = 30;
	constexpr float SimDt = 1.0f / 30.0f;

	UNiagaraComponent* Comp = NewObject<UNiagaraComponent>(World);
	Comp->SetAsset(System);
	Comp->SetForceSolo(true);
	Comp->bAutoActivate = false;
	PreviewScene.AddComponent(Comp, FTransform::Identity);
	Comp->Activate(true);

	ON_SCOPE_EXIT
	{
		Comp->Deactivate();
		PreviewScene.RemoveComponent(Comp);
	};

	const UNiagaraComponent* const TargetComp = Comp;
	const UNiagaraSystem* const TargetSys = System;

	const FNiagaraVariable UserVar(FNiagaraTypeDefinition::GetFloatDef(), FName(TEXT("User.NativeSpawnRate")));
	TestFalse(TEXT("Comp has no explicit parameter override initially"), Comp->HasParameterOverride(UserVar));

	bool bCompValValid = false;
	float CompSpawnRate = Comp->GetVariableFloat(FName(TEXT("User.NativeSpawnRate")), bCompValValid);
	TestTrue(TEXT("Comp has valid initial User.NativeSpawnRate"), bCompValValid);
	TestTrue(TEXT("Comp initial User.NativeSpawnRate equals 75.0"), FMath::IsNearlyEqual(CompSpawnRate, 75.0f, 1e-4f));

	auto StrictSortParticles = [](TArray<FSimParticleSample>& Samples)
	{
		Samples.Sort([](const FSimParticleSample& A, const FSimParticleSample& B)
		{
			if (A.Age != B.Age) return A.Age < B.Age;
			if (A.Lifetime != B.Lifetime) return A.Lifetime < B.Lifetime;
			if (A.Position.X != B.Position.X) return A.Position.X < B.Position.X;
			if (A.Position.Y != B.Position.Y) return A.Position.Y < B.Position.Y;
			if (A.Position.Z != B.Position.Z) return A.Position.Z < B.Position.Z;
			if (A.Velocity.X != B.Velocity.X) return A.Velocity.X < B.Velocity.X;
			if (A.Velocity.Y != B.Velocity.Y) return A.Velocity.Y < B.Velocity.Y;
			return A.Velocity.Z < B.Velocity.Z;
		});
	};

	// === STEP 1: BASELINE RUN (SpawnRate default 75.0) ===
	FSimResult ResultBaseline;
	if (!TestTrue(TEXT("Baseline linked simulation executes"),
		ExecuteSimAndCollectSamples(Comp, SimTicks, SimDt, ResultBaseline, *this)))
	{
		return false;
	}
	if (!TestEqual(TEXT("Baseline particle count is 72"), ResultBaseline.ParticleCount, 72))
	{
		return false;
	}
	if (!TestTrue(TEXT("Baseline particles array non-empty"), ResultBaseline.Particles.Num() > 0))
	{
		return false;
	}
	for (const FSimParticleSample& P : ResultBaseline.Particles)
	{
		if (!TestTrue(TEXT("Baseline particle Age is finite"), FMath::IsFinite(P.Age))
			|| !TestTrue(TEXT("Baseline particle Lifetime is finite"), FMath::IsFinite(P.Lifetime))
			|| !TestTrue(TEXT("Baseline particle Position is finite"), !P.Position.ContainsNaN())
			|| !TestTrue(TEXT("Baseline particle Velocity is finite"), !P.Velocity.ContainsNaN()))
		{
			return false;
		}
	}

	TArray<FSimParticleSample> SortedBaseline = ResultBaseline.Particles;
	StrictSortParticles(SortedBaseline);

	// === STEP 2: SET USER PARAMETER DEFAULT 150.0 ===
	TSharedRef<FJsonObject> SetParamReq150 = MakeShared<FJsonObject>();
	SetParamReq150->SetStringField(TEXT("asset_path"), SysPath);
	SetParamReq150->SetStringField(TEXT("param_name"), TEXT("NativeSpawnRate"));
	SetParamReq150->SetStringField(TEXT("param_type"), TEXT("float"));
	SetParamReq150->SetNumberField(TEXT("value"), 150.0);
	SetParamReq150->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> SetParamRes150;
	if (!TestTrue(TEXT("SetUserParameterDefault 150 succeeds"),
		FVFXForgeNiagaraUserParameterOperations::SetUserParameterDefault(SetParamReq150, SetParamRes150))
		|| !TestTrue(TEXT("SetUserParameterDefault 150 reports success"), Succeeded(SetParamRes150)))
	{
		return false;
	}

	TestTrue(TEXT("Comp same-UObject preserved after default 150 edit"), Comp == TargetComp);
	TestTrue(TEXT("System asset preserved after default 150 edit"), Comp->GetAsset() == TargetSys);

	// Readback asset default via GetUserParameterDefaults
	GetUserParamReq = MakeShared<FJsonObject>();
	GetUserParamReq->SetStringField(TEXT("asset_path"), SysPath);
	GetUserParamReq->SetStringField(TEXT("param_name"), TEXT("NativeSpawnRate"));
	if (!TestTrue(TEXT("GetUserParameterDefaults after 150 edit succeeds"),
		FVFXForgeNiagaraUserParameterOperations::GetUserParameterDefaults(GetUserParamReq, GetUserParamRes))
		|| !TestTrue(TEXT("GetUserParameterDefaults after 150 reports success"), Succeeded(GetUserParamRes)))
	{
		return false;
	}
	if (!TestTrue(TEXT("GetUserParameterDefaults returns 1 parameter"),
		GetUserParamRes->TryGetArrayField(TEXT("parameters"), RetParams) && RetParams && RetParams->Num() == 1))
	{
		return false;
	}
	if (!TestTrue(TEXT("Parameter 150 object valid"), (*RetParams)[0]->TryGetObject(ParamObj) && ParamObj)
		|| !TestTrue(TEXT("Asset stored default value is 150.0"), (*ParamObj)->TryGetNumberField(TEXT("value"), StoredDefVal) && FMath::IsNearlyEqual(float(StoredDefVal), 150.0f, 1e-4f)))
	{
		return false;
	}

	// Assert no explicit component override and read back component store
	TestFalse(TEXT("Comp still has no explicit parameter override after 150 default edit"), Comp->HasParameterOverride(UserVar));
	bCompValValid = false;
	CompSpawnRate = Comp->GetVariableFloat(FName(TEXT("User.NativeSpawnRate")), bCompValValid);
	TestTrue(TEXT("Comp has valid User.NativeSpawnRate after 150 default edit"), bCompValValid);
	TestTrue(TEXT("Comp User.NativeSpawnRate equals 150.0 via native OnChanged sync"), FMath::IsNearlyEqual(CompSpawnRate, 150.0f, 1e-4f));

	// Reacquire fresh controller after native callback recreation
	const FNiagaraSystemInstanceControllerPtr Controller150 = Comp->GetSystemInstanceController();
	if (!TestTrue(TEXT("Fresh Controller is valid after default 150 edit"), Controller150.IsValid()))
	{
		return false;
	}
	Controller150->Reset(FNiagaraSystemInstance::EResetMode::ResetAll);

	FSimResult Result150;
	if (!TestTrue(TEXT("Rate 150 simulation executes"),
		ExecuteSimAndCollectSamples(Comp, SimTicks, SimDt, Result150, *this)))
	{
		return false;
	}
	if (!TestEqual(TEXT("Rate 150 particle count is 145"), Result150.ParticleCount, 145))
	{
		return false;
	}
	if (!TestTrue(TEXT("Rate 150 particles array non-empty"), Result150.Particles.Num() > 0))
	{
		return false;
	}
	for (const FSimParticleSample& P : Result150.Particles)
	{
		if (!TestTrue(TEXT("Rate 150 particle Age is finite"), FMath::IsFinite(P.Age))
			|| !TestTrue(TEXT("Rate 150 particle Lifetime is finite"), FMath::IsFinite(P.Lifetime))
			|| !TestTrue(TEXT("Rate 150 particle Position is finite"), !P.Position.ContainsNaN())
			|| !TestTrue(TEXT("Rate 150 particle Velocity is finite"), !P.Velocity.ContainsNaN()))
		{
			return false;
		}
	}

	// === STEP 3: RESTORE BASELINE DEFAULT 75.0 ===
	TSharedRef<FJsonObject> SetParamReq75 = MakeShared<FJsonObject>();
	SetParamReq75->SetStringField(TEXT("asset_path"), SysPath);
	SetParamReq75->SetStringField(TEXT("param_name"), TEXT("NativeSpawnRate"));
	SetParamReq75->SetStringField(TEXT("param_type"), TEXT("float"));
	SetParamReq75->SetNumberField(TEXT("value"), 75.0);
	SetParamReq75->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> SetParamRes75;
	if (!TestTrue(TEXT("Restore SetUserParameterDefault 75 succeeds"),
		FVFXForgeNiagaraUserParameterOperations::SetUserParameterDefault(SetParamReq75, SetParamRes75))
		|| !TestTrue(TEXT("Restore SetUserParameterDefault 75 reports success"), Succeeded(SetParamRes75)))
	{
		return false;
	}

	TestTrue(TEXT("Comp same-UObject preserved after restore 75"), Comp == TargetComp);
	TestTrue(TEXT("System asset preserved after restore 75"), Comp->GetAsset() == TargetSys);

	// Readback asset default via GetUserParameterDefaults
	GetUserParamReq = MakeShared<FJsonObject>();
	GetUserParamReq->SetStringField(TEXT("asset_path"), SysPath);
	GetUserParamReq->SetStringField(TEXT("param_name"), TEXT("NativeSpawnRate"));
	if (!TestTrue(TEXT("GetUserParameterDefaults after restore 75 succeeds"),
		FVFXForgeNiagaraUserParameterOperations::GetUserParameterDefaults(GetUserParamReq, GetUserParamRes))
		|| !TestTrue(TEXT("GetUserParameterDefaults after restore 75 reports success"), Succeeded(GetUserParamRes)))
	{
		return false;
	}
	if (!TestTrue(TEXT("GetUserParameterDefaults returns 1 parameter after restore"),
		GetUserParamRes->TryGetArrayField(TEXT("parameters"), RetParams) && RetParams && RetParams->Num() == 1))
	{
		return false;
	}
	if (!TestTrue(TEXT("Parameter restore object valid"), (*RetParams)[0]->TryGetObject(ParamObj) && ParamObj)
		|| !TestTrue(TEXT("Asset stored default value is 75.0 after restore"), (*ParamObj)->TryGetNumberField(TEXT("value"), StoredDefVal) && FMath::IsNearlyEqual(float(StoredDefVal), 75.0f, 1e-4f)))
	{
		return false;
	}

	// Assert no explicit component override and read back component store
	TestFalse(TEXT("Comp still has no explicit parameter override after restore 75"), Comp->HasParameterOverride(UserVar));
	bCompValValid = false;
	CompSpawnRate = Comp->GetVariableFloat(FName(TEXT("User.NativeSpawnRate")), bCompValValid);
	TestTrue(TEXT("Comp has valid User.NativeSpawnRate after restore 75"), bCompValValid);
	TestTrue(TEXT("Comp User.NativeSpawnRate equals 75.0 after restore 75"), FMath::IsNearlyEqual(CompSpawnRate, 75.0f, 1e-4f));

	// Reacquire fresh controller after native callback recreation
	const FNiagaraSystemInstanceControllerPtr ControllerRestored = Comp->GetSystemInstanceController();
	if (!TestTrue(TEXT("Fresh Controller is valid after restore 75"), ControllerRestored.IsValid()))
	{
		return false;
	}
	ControllerRestored->Reset(FNiagaraSystemInstance::EResetMode::ResetAll);

	FSimResult ResultRestored;
	if (!TestTrue(TEXT("Restored 75 simulation executes"),
		ExecuteSimAndCollectSamples(Comp, SimTicks, SimDt, ResultRestored, *this)))
	{
		return false;
	}
	if (!TestEqual(TEXT("Restored 75 particle count is 72"), ResultRestored.ParticleCount, 72))
	{
		return false;
	}

	TArray<FSimParticleSample> SortedRestored = ResultRestored.Particles;
	StrictSortParticles(SortedRestored);

	if (!TestEqual(TEXT("Sorted restored count matches baseline"), SortedRestored.Num(), SortedBaseline.Num()))
	{
		return false;
	}
	for (int32 i = 0; i < SortedRestored.Num(); ++i)
	{
		TestTrue(TEXT("Restored user link particle matches baseline strictly"),
			FMath::IsNearlyEqual(SortedRestored[i].Age, SortedBaseline[i].Age, 1e-4f)
			&& FMath::IsNearlyEqual(SortedRestored[i].Lifetime, SortedBaseline[i].Lifetime, 1e-4f)
			&& SortedRestored[i].Position.Equals(SortedBaseline[i].Position, 1e-3f)
			&& SortedRestored[i].Velocity.Equals(SortedBaseline[i].Velocity, 1e-3f));
	}

	AddInfo(FString::Printf(TEXT("UserLink sim: baseline count=%d, rate150 count=%d, restored count=%d"),
		ResultBaseline.ParticleCount, Result150.ParticleCount, ResultRestored.ParticleCount));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNativeChainSourceSwitchSimTest,
	"VFXForge.Niagara.NativeChainSourceSwitchSimulation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNativeChainSourceSwitchSimTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeNiagaraNativeChainTest;

	FNativeChainFixture Fixture;
	const FString EmitterName = TEXT("CPUChain");

	FSimSystemConfig Config;
	Config.SystemAssetName = TEXT("NS_NativeChainSourceSwitch");
	Config.EmitterAssetName = TEXT("NE_NativeChainSourceSwitch");
	Config.EmitterInstanceName = EmitterName;
	Config.GravityZ = -980.0;
	Config.DragVal = 0.0;
	Config.InitialVz = 250.0;
	Config.SpawnRate = 75.0;
	Config.Lifetime = 3.5;
	Config.AuthoredColor = FLinearColor(0.5f, 0.75f, 1.0f, 1.0f);
	Config.AuthoredSpriteSize = 24.0f;
	Config.RandomSeed = 12345;

	UNiagaraSystem* System = BuildNativeChainSimSystem(Fixture, Config, *this);
	if (!TestNotNull(TEXT("SourceSwitch simulation system built successfully"), System))
	{
		return false;
	}
	const FString SysPath = System->GetPathName();

	// Step A: Add public float User.NativeSpawnRate 75.0 BEFORE linking SpawnRate
	TSharedRef<FJsonObject> AddUserParamReq = MakeShared<FJsonObject>();
	AddUserParamReq->SetStringField(TEXT("asset_path"), SysPath);
	AddUserParamReq->SetStringField(TEXT("param_name"), TEXT("NativeSpawnRate"));
	AddUserParamReq->SetStringField(TEXT("param_type"), TEXT("float"));
	AddUserParamReq->SetNumberField(TEXT("value"), 75.0);
	AddUserParamReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> AddUserParamRes;
	if (!TestTrue(TEXT("AddUserParameter NativeSpawnRate succeeds"),
		FVFXForgeNiagaraUserParameterOperations::AddUserParameter(AddUserParamReq, AddUserParamRes))
		|| !TestTrue(TEXT("AddUserParameter reports success"), Succeeded(AddUserParamRes)))
	{
		return false;
	}

	// Query module inputs to locate SpawnRate input
	FVFXForgeNiagaraInspection::FModuleInputQuery Query;
	Query.AssetPath = SysPath;
	Query.EmitterName = EmitterName;
	Query.MaxInputsPerModule = 128;
	TSharedPtr<FJsonObject> Inspection;
	if (!TestTrue(TEXT("ReadModuleInputs succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Inspection)))
	{
		return false;
	}

	FInspectedInput InSpawnRate;
	if (!TestTrue(TEXT("SpawnRate input found on SpawnRate module"),
		FindModuleInput(Inspection, EmitterName, TEXT("EmitterUpdate"), TEXT("SpawnRate"), TEXT("SpawnRate"), InSpawnRate)))
	{
		return false;
	}

	// Helper to find exact input JSON object for deep field inspection (e.g. linked_parameter)
	auto FindInputJson = [&](const TSharedPtr<FJsonObject>& ReadData, TSharedPtr<FJsonObject>& OutInputObj) -> bool
	{
		if (!ReadData.IsValid()) return false;
		const TArray<TSharedPtr<FJsonValue>>* Emitters = nullptr;
		if (!ReadData->TryGetArrayField(TEXT("emitters"), Emitters) || !Emitters) return false;
		for (const auto& EVal : *Emitters)
		{
			const TSharedPtr<FJsonObject>* EObj = nullptr;
			if (!EVal.IsValid() || !EVal->TryGetObject(EObj) || !EObj) continue;
			FString FoundEmitter;
			if (!(*EObj)->TryGetStringField(TEXT("name"), FoundEmitter) || FoundEmitter != EmitterName) continue;
			const TArray<TSharedPtr<FJsonValue>>* Stages = nullptr;
			if (!(*EObj)->TryGetArrayField(TEXT("stages"), Stages) || !Stages) continue;
			for (const auto& SVal : *Stages)
			{
				const TSharedPtr<FJsonObject>* SObj = nullptr;
				if (!SVal.IsValid() || !SVal->TryGetObject(SObj) || !SObj) continue;
				FString FoundStage;
				if (!(*SObj)->TryGetStringField(TEXT("stage"), FoundStage) || FoundStage != TEXT("EmitterUpdate")) continue;
				const TArray<TSharedPtr<FJsonValue>>* Modules = nullptr;
				if (!(*SObj)->TryGetArrayField(TEXT("modules"), Modules) || !Modules) continue;
				for (const auto& MVal : *Modules)
				{
					const TSharedPtr<FJsonObject>* MObj = nullptr;
					if (!MVal.IsValid() || !MVal->TryGetObject(MObj) || !MObj) continue;
					FString MFn;
					if (!(*MObj)->TryGetStringField(TEXT("function_name"), MFn) || !MFn.Equals(TEXT("SpawnRate"), ESearchCase::IgnoreCase)) continue;
					const TArray<TSharedPtr<FJsonValue>>* Inputs = nullptr;
					if (!(*MObj)->TryGetArrayField(TEXT("inputs"), Inputs) || !Inputs) continue;
					for (const auto& IVal : *Inputs)
					{
						const TSharedPtr<FJsonObject>* IObj = nullptr;
						if (!IVal.IsValid() || !IVal->TryGetObject(IObj) || !IObj) continue;
						FString IName;
						if ((*IObj)->TryGetStringField(TEXT("name"), IName)
							&& (IName.Equals(InSpawnRate.Name, ESearchCase::IgnoreCase) || IName.EndsWith(TEXT(".") + InSpawnRate.Name, ESearchCase::IgnoreCase)))
						{
							OutInputObj = *IObj;
							return true;
						}
					}
				}
			}
		}
		return false;
	};

	// Helper to set SpawnRate module input source
	auto WriteSpawnRateSource = [&](const TSharedRef<FJsonObject>& SourceObj) -> bool
	{
		TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
		Req->SetStringField(TEXT("asset_path"), SysPath);
		Req->SetStringField(TEXT("emitter_name"), EmitterName);
		Req->SetStringField(TEXT("stage"), TEXT("EmitterUpdate"));
		Req->SetStringField(TEXT("module_name"), TEXT("SpawnRate"));
		Req->SetStringField(TEXT("input_name"), InSpawnRate.Name);
		Req->SetBoolField(TEXT("save_asset"), false);
		Req->SetObjectField(TEXT("source"), SourceObj);
		TSharedPtr<FJsonObject> Res;
		return FVFXForgeNiagaraInputSourceOperations::SetModuleInputSource(Req, Res) && Succeeded(Res);
	};

	// Step B: Set input source to linked User.NativeSpawnRate
	TSharedRef<FJsonObject> LinkedSourceObj = MakeShared<FJsonObject>();
	LinkedSourceObj->SetStringField(TEXT("kind"), TEXT("linked_parameter"));
	LinkedSourceObj->SetStringField(TEXT("parameter_name"), TEXT("User.NativeSpawnRate"));
	if (!TestTrue(TEXT("Initial SetModuleInputSource linked_parameter succeeds"), WriteSpawnRateSource(LinkedSourceObj)))
	{
		return false;
	}

	// Verify initial linked inspection readback
	TSharedPtr<FJsonObject> LinkedInspection;
	if (!TestTrue(TEXT("ReadModuleInputs after linking succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, LinkedInspection)))
	{
		return false;
	}
	TSharedPtr<FJsonObject> LinkedInputJson;
	if (!TestTrue(TEXT("SpawnRate input found in inspection"), FindInputJson(LinkedInspection, LinkedInputJson)) || !LinkedInputJson.IsValid())
	{
		return false;
	}
	FString InitialSource;
	LinkedInputJson->TryGetStringField(TEXT("source"), InitialSource);
	TestEqual(TEXT("Initial source is linked_parameter"), InitialSource, FString(TEXT("linked_parameter")));
	FString InitialLinkedParam;
	TestTrue(TEXT("Inspection contains exact linked_parameter field"), LinkedInputJson->TryGetStringField(TEXT("linked_parameter"), InitialLinkedParam));
	TestEqual(TEXT("linked_parameter references exact User.NativeSpawnRate"),
		InitialLinkedParam, FString(TEXT("User.NativeSpawnRate")));

	// Setup PreviewScene and UNiagaraComponent
	FPreviewScene PreviewScene;
	UWorld* World = PreviewScene.GetWorld();
	if (!TestNotNull(TEXT("Preview world exists"), World)) return false;
	if (!World->FXSystem)
	{
		World->CreateFXSystem();
	}

	constexpr int32 SimTicks = 30;
	constexpr float SimDt = 1.0f / 30.0f;

	UNiagaraComponent* Comp = NewObject<UNiagaraComponent>(World);
	Comp->SetAsset(System);
	Comp->SetForceSolo(true);
	Comp->bAutoActivate = false;
	PreviewScene.AddComponent(Comp, FTransform::Identity);
	Comp->Activate(true);

	ON_SCOPE_EXIT
	{
		Comp->Deactivate();
		PreviewScene.RemoveComponent(Comp);
	};

	const UNiagaraComponent* const TargetComp = Comp;
	const UNiagaraSystem* const TargetSys = System;
	const FNiagaraVariable UserVar(FNiagaraTypeDefinition::GetFloatDef(), FName(TEXT("User.NativeSpawnRate")));

	// Lambda to verify User.NativeSpawnRate stays 75.0 on asset and component with no override
	auto VerifyUserParamState = [&](const TCHAR* PhaseLabel) -> bool
	{
		// Asset default check
		TSharedRef<FJsonObject> GetReq = MakeShared<FJsonObject>();
		GetReq->SetStringField(TEXT("asset_path"), SysPath);
		GetReq->SetStringField(TEXT("param_name"), TEXT("NativeSpawnRate"));
		TSharedPtr<FJsonObject> GetRes;
		if (!TestTrue(*FString::Printf(TEXT("[%s] GetUserParameterDefaults succeeds"), PhaseLabel),
			FVFXForgeNiagaraUserParameterOperations::GetUserParameterDefaults(GetReq, GetRes))
			|| !TestTrue(*FString::Printf(TEXT("[%s] GetUserParameterDefaults reports success"), PhaseLabel), Succeeded(GetRes)))
		{
			return false;
		}
		const TArray<TSharedPtr<FJsonValue>>* RetParams = nullptr;
		if (!TestTrue(*FString::Printf(TEXT("[%s] 1 parameter returned"), PhaseLabel),
			GetRes->TryGetArrayField(TEXT("parameters"), RetParams) && RetParams && RetParams->Num() == 1))
		{
			return false;
		}
		const TSharedPtr<FJsonObject>* PObj = nullptr;
		double AssetDefVal = 0.0;
		if (!TestTrue(*FString::Printf(TEXT("[%s] Parameter object valid"), PhaseLabel), (*RetParams)[0]->TryGetObject(PObj) && PObj)
			|| !TestTrue(*FString::Printf(TEXT("[%s] Asset default remains 75.0"), PhaseLabel),
				(*PObj)->TryGetNumberField(TEXT("value"), AssetDefVal) && FMath::IsNearlyEqual(float(AssetDefVal), 75.0f, 1e-4f)))
		{
			return false;
		}

		// Component override absence
		if (!TestFalse(*FString::Printf(TEXT("[%s] Comp has no explicit override"), PhaseLabel), Comp->HasParameterOverride(UserVar)))
		{
			return false;
		}

		// Component store check (must remain 75.0 throughout, never 150.0)
		bool bCompValValid = false;
		float CompVal = Comp->GetVariableFloat(FName(TEXT("User.NativeSpawnRate")), bCompValValid);
		if (!TestTrue(*FString::Printf(TEXT("[%s] Comp User.NativeSpawnRate is valid"), PhaseLabel), bCompValValid)
			|| !TestTrue(*FString::Printf(TEXT("[%s] Comp User.NativeSpawnRate remains 75.0"), PhaseLabel), FMath::IsNearlyEqual(CompVal, 75.0f, 1e-4f)))
		{
			return false;
		}
		return true;
	};

	// Lambda to reset fresh controller and execute simulation with fail-fast checks
	auto RunSimulationPhase = [&](const TCHAR* PhaseLabel, int32 ExpectedCount, FSimResult& OutResult) -> bool
	{
		TestTrue(*FString::Printf(TEXT("[%s] Comp same-UObject preserved"), PhaseLabel), Comp == TargetComp);
		TestTrue(*FString::Printf(TEXT("[%s] System asset preserved"), PhaseLabel), Comp->GetAsset() == TargetSys);

		const FNiagaraSystemInstanceControllerPtr Controller = Comp->GetSystemInstanceController();
		if (!TestTrue(*FString::Printf(TEXT("[%s] Fresh Controller is valid"), PhaseLabel), Controller.IsValid()))
		{
			return false;
		}
		Controller->Reset(FNiagaraSystemInstance::EResetMode::ResetAll);

		if (!TestTrue(*FString::Printf(TEXT("[%s] Simulation executes"), PhaseLabel),
			ExecuteSimAndCollectSamples(Comp, SimTicks, SimDt, OutResult, *this)))
		{
			return false;
		}
		if (!TestEqual(*FString::Printf(TEXT("[%s] Particle count matches expected %d"), PhaseLabel, ExpectedCount), OutResult.ParticleCount, ExpectedCount))
		{
			return false;
		}
		if (!TestTrue(*FString::Printf(TEXT("[%s] Particles array non-empty"), PhaseLabel), OutResult.Particles.Num() > 0))
		{
			return false;
		}
		for (const FSimParticleSample& P : OutResult.Particles)
		{
			if (!TestTrue(*FString::Printf(TEXT("[%s] Particle sample is finite"), PhaseLabel),
				FMath::IsFinite(P.Age) && FMath::IsFinite(P.Lifetime) && !P.Position.ContainsNaN() && !P.Velocity.ContainsNaN()))
			{
				return false;
			}
		}
		return true;
	};

	// === STEP 1: BASELINE RUN (Linked User.NativeSpawnRate default 75.0 -> expect 72) ===
	if (!VerifyUserParamState(TEXT("Baseline"))) return false;

	FSimResult ResultBaseline;
	if (!RunSimulationPhase(TEXT("Baseline"), 72, ResultBaseline)) return false;

	// === STEP 2: SWITCH TO LITERAL FLOAT 150.0 (Expect 145) ===
	TSharedRef<FJsonObject> LiteralSourceObj = MakeShared<FJsonObject>();
	LiteralSourceObj->SetStringField(TEXT("kind"), TEXT("literal"));
	LiteralSourceObj->SetNumberField(TEXT("value"), 150.0);
	if (!TestTrue(TEXT("Switch to literal float 150.0 succeeds"), WriteSpawnRateSource(LiteralSourceObj)))
	{
		return false;
	}

	// Readback inspection: must report source "override_pin" and value 150.0
	TSharedPtr<FJsonObject> LiteralInspection;
	if (!TestTrue(TEXT("ReadModuleInputs after literal switch succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, LiteralInspection)))
	{
		return false;
	}
	TSharedPtr<FJsonObject> LiteralInputJson;
	if (!TestTrue(TEXT("SpawnRate input found after literal switch"), FindInputJson(LiteralInspection, LiteralInputJson)) || !LiteralInputJson.IsValid())
	{
		return false;
	}
	FString LiteralSourceStr;
	LiteralInputJson->TryGetStringField(TEXT("source"), LiteralSourceStr);
	TestEqual(TEXT("Literal source is override_pin"), LiteralSourceStr, FString(TEXT("override_pin")));
	double LiteralValue = 0.0;
	TestTrue(TEXT("Literal value is 150.0"), LiteralInputJson->TryGetNumberField(TEXT("value"), LiteralValue) && FMath::IsNearlyEqual(float(LiteralValue), 150.0f, 1e-4f));
	TestFalse(TEXT("Literal input has no linked_parameter field"), LiteralInputJson->HasField(TEXT("linked_parameter")));

	// Verify User.NativeSpawnRate remains 75.0 on asset & component
	if (!VerifyUserParamState(TEXT("Literal150"))) return false;

	FSimResult ResultLiteral;
	if (!RunSimulationPhase(TEXT("Literal150"), 145, ResultLiteral)) return false;

	// === STEP 3: RESTORE LINKED USER.NATIVESPAWNRATE (Expect 72 & per-particle baseline match) ===
	if (!TestTrue(TEXT("Restore linked User.NativeSpawnRate succeeds"), WriteSpawnRateSource(LinkedSourceObj)))
	{
		return false;
	}

	// Readback inspection after restore
	TSharedPtr<FJsonObject> RestoredInspection;
	if (!TestTrue(TEXT("ReadModuleInputs after restore succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, RestoredInspection)))
	{
		return false;
	}
	TSharedPtr<FJsonObject> RestoredInputJson;
	if (!TestTrue(TEXT("SpawnRate input found after restore"), FindInputJson(RestoredInspection, RestoredInputJson)) || !RestoredInputJson.IsValid())
	{
		return false;
	}
	FString RestoredSourceStr;
	RestoredInputJson->TryGetStringField(TEXT("source"), RestoredSourceStr);
	TestEqual(TEXT("Restored source is linked_parameter"), RestoredSourceStr, FString(TEXT("linked_parameter")));
	FString RestoredLinkedParam;
	TestTrue(TEXT("Restored inspection contains exact linked_parameter field"), RestoredInputJson->TryGetStringField(TEXT("linked_parameter"), RestoredLinkedParam));
	TestEqual(TEXT("Restored linked_parameter references exact User.NativeSpawnRate"),
		RestoredLinkedParam, FString(TEXT("User.NativeSpawnRate")));

	// Verify User.NativeSpawnRate remains 75.0 on asset & component
	if (!VerifyUserParamState(TEXT("Restored"))) return false;

	FSimResult ResultRestored;
	if (!RunSimulationPhase(TEXT("Restored"), 72, ResultRestored)) return false;

	// Per-particle strict comparison with baseline
	FString DiffReason;
	if (!TestTrue(TEXT("Restored simulation matches original baseline strictly"),
		CompareSamplesMatch(ResultRestored, ResultBaseline, 1e-3f, 1e-4f, DiffReason)))
	{
		AddError(FString::Printf(TEXT("Restored vs Baseline mismatch: %s"), *DiffReason));
		return false;
	}

	AddInfo(FString::Printf(TEXT("SourceSwitch sim: baseline count=%d, literal150 count=%d, restored count=%d"),
		ResultBaseline.ParticleCount, ResultLiteral.ParticleCount, ResultRestored.ParticleCount));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNativeChainComponentOverrideSimTest,
	"VFXForge.Niagara.NativeChainComponentOverrideSimulation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNativeChainComponentOverrideSimTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeNiagaraNativeChainTest;

	FNativeChainFixture Fixture;
	const FString EmitterName = TEXT("CPUChain");

	FSimSystemConfig Config;
	Config.SystemAssetName = TEXT("NS_NativeChainCompOverride");
	Config.EmitterAssetName = TEXT("NE_NativeChainCompOverride");
	Config.EmitterInstanceName = EmitterName;
	Config.GravityZ = -980.0;
	Config.DragVal = 0.0;
	Config.InitialVz = 250.0;
	Config.SpawnRate = 75.0;
	Config.Lifetime = 3.5;
	Config.AuthoredColor = FLinearColor(0.5f, 0.75f, 1.0f, 1.0f);
	Config.AuthoredSpriteSize = 24.0f;
	Config.RandomSeed = 12345;

	UNiagaraSystem* System = BuildNativeChainSimSystem(Fixture, Config, *this);
	if (!TestNotNull(TEXT("CompOverride simulation system built successfully"), System))
	{
		return false;
	}
	const FString SysPath = System->GetPathName();
	UPackage* SysPkg = System->GetOutermost();

	// Step A: Add public float User.NativeSpawnRate 75.0 BEFORE linking SpawnRate
	TSharedRef<FJsonObject> AddUserParamReq = MakeShared<FJsonObject>();
	AddUserParamReq->SetStringField(TEXT("asset_path"), SysPath);
	AddUserParamReq->SetStringField(TEXT("param_name"), TEXT("NativeSpawnRate"));
	AddUserParamReq->SetStringField(TEXT("param_type"), TEXT("float"));
	AddUserParamReq->SetNumberField(TEXT("value"), 75.0);
	AddUserParamReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> AddUserParamRes;
	if (!TestTrue(TEXT("AddUserParameter NativeSpawnRate succeeds"),
		FVFXForgeNiagaraUserParameterOperations::AddUserParameter(AddUserParamReq, AddUserParamRes))
		|| !TestTrue(TEXT("AddUserParameter reports success"), Succeeded(AddUserParamRes)))
	{
		return false;
	}

	// Locate SpawnRate module input via inspection
	FVFXForgeNiagaraInspection::FModuleInputQuery Query;
	Query.AssetPath = SysPath;
	Query.EmitterName = EmitterName;
	Query.MaxInputsPerModule = 128;
	TSharedPtr<FJsonObject> Inspection;
	if (!TestTrue(TEXT("ReadModuleInputs succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Inspection)))
	{
		return false;
	}

	FInspectedInput InSpawnRate;
	if (!TestTrue(TEXT("SpawnRate input found on SpawnRate module"),
		FindModuleInput(Inspection, EmitterName, TEXT("EmitterUpdate"), TEXT("SpawnRate"), TEXT("SpawnRate"), InSpawnRate)))
	{
		return false;
	}

	// Link SpawnRate to User.NativeSpawnRate
	TSharedRef<FJsonObject> LinkReq = MakeShared<FJsonObject>();
	LinkReq->SetStringField(TEXT("asset_path"), SysPath);
	LinkReq->SetStringField(TEXT("emitter_name"), EmitterName);
	LinkReq->SetStringField(TEXT("stage"), TEXT("EmitterUpdate"));
	LinkReq->SetStringField(TEXT("module_name"), TEXT("SpawnRate"));
	LinkReq->SetStringField(TEXT("input_name"), InSpawnRate.Name);
	LinkReq->SetBoolField(TEXT("save_asset"), false);

	TSharedRef<FJsonObject> LinkSource = MakeShared<FJsonObject>();
	LinkSource->SetStringField(TEXT("kind"), TEXT("linked_parameter"));
	LinkSource->SetStringField(TEXT("parameter_name"), TEXT("User.NativeSpawnRate"));
	LinkReq->SetObjectField(TEXT("source"), LinkSource);

	TSharedPtr<FJsonObject> LinkRes;
	if (!TestTrue(TEXT("SetModuleInputSource linked_parameter succeeds"),
		FVFXForgeNiagaraInputSourceOperations::SetModuleInputSource(LinkReq, LinkRes))
		|| !TestTrue(TEXT("SetModuleInputSource reports success"), Succeeded(LinkRes)))
	{
		return false;
	}

	// Readback verification of linked source
	TSharedPtr<FJsonObject> PostLinkInspection;
	if (!TestTrue(TEXT("ReadModuleInputs post-link succeeds"),
		FVFXForgeNiagaraInspection::ReadModuleInputs(Query, PostLinkInspection)))
	{
		return false;
	}
	FInspectedInput InLinkedCheck;
	if (!TestTrue(TEXT("Inspect linked SpawnRate input"),
		FindModuleInput(PostLinkInspection, EmitterName, TEXT("EmitterUpdate"), TEXT("SpawnRate"), TEXT("SpawnRate"), InLinkedCheck)))
	{
		return false;
	}
	TestEqual(TEXT("Linked SpawnRate source is linked_parameter"), InLinkedCheck.Source, FString(TEXT("linked_parameter")));

	// Setup PreviewScene and UNiagaraComponent
	FPreviewScene PreviewScene;
	UWorld* World = PreviewScene.GetWorld();
	if (!TestNotNull(TEXT("Preview world exists"), World)) return false;
	if (!World->FXSystem)
	{
		World->CreateFXSystem();
	}

	constexpr int32 SimTicks = 30;
	constexpr float SimDt = 1.0f / 30.0f;

	UNiagaraComponent* Comp = NewObject<UNiagaraComponent>(World);
	Comp->SetAsset(System);
	Comp->SetForceSolo(true);
	Comp->bAutoActivate = false;
	PreviewScene.AddComponent(Comp, FTransform::Identity);
	Comp->Activate(true);

	ON_SCOPE_EXIT
	{
		Comp->Deactivate();
		PreviewScene.RemoveComponent(Comp);
	};

	const UNiagaraComponent* const TargetComp = Comp;
	const UNiagaraSystem* const TargetSys = System;
	const FNiagaraVariable UserVar(FNiagaraTypeDefinition::GetFloatDef(), FName(TEXT("User.NativeSpawnRate")));


	// Check the exact linked parameter on the targeted input, not merely its source kind.
	bool bExactLinkedParameter = false;
	for (const auto& E : PostLinkInspection->GetArrayField(TEXT("emitters")))
	{
		const auto EO = E->AsObject();
		if (EO->GetStringField(TEXT("name")) != EmitterName) continue;
		for (const auto& S : EO->GetArrayField(TEXT("stages")))
		{
			const auto SO = S->AsObject();
			if (SO->GetStringField(TEXT("stage")) != TEXT("EmitterUpdate")) continue;
			for (const auto& M : SO->GetArrayField(TEXT("modules")))
			{
				const auto MO = M->AsObject();
				if (MO->GetStringField(TEXT("function_name")) != TEXT("SpawnRate")) continue;
				for (const auto& I : MO->GetArrayField(TEXT("inputs")))
				{
					const auto IO = I->AsObject();
					FString LinkedName;
					if (IO->GetStringField(TEXT("name")) == InSpawnRate.Name)
					{
						bExactLinkedParameter = IO->TryGetStringField(TEXT("linked_parameter"), LinkedName)
							&& LinkedName == TEXT("User.NativeSpawnRate");
					}
				}
			}
		}
	}
	if (!TestTrue(TEXT("SpawnRate links to exact User.NativeSpawnRate"), bExactLinkedParameter)) return false;

	// Helper to mutate asset default via public operations
	auto SetAssetDefault = [&](double Value) -> bool
	{
		TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
		Req->SetStringField(TEXT("asset_path"), SysPath);
		Req->SetStringField(TEXT("param_name"), TEXT("NativeSpawnRate"));
		Req->SetStringField(TEXT("param_type"), TEXT("float"));
		Req->SetNumberField(TEXT("value"), Value);
		Req->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> Res;
		return FVFXForgeNiagaraUserParameterOperations::SetUserParameterDefault(Req, Res) && Succeeded(Res);
	};

	// Helper to verify asset readback, component effective value and override status
	auto VerifyState = [&](const TCHAR* PhaseLabel, float ExpectedAssetVal, float ExpectedCompVal, bool bExpectedOverride) -> bool
	{
		TestTrue(*FString::Printf(TEXT("[%s] Comp same-UObject preserved"), PhaseLabel), Comp == TargetComp);
		TestTrue(*FString::Printf(TEXT("[%s] System asset preserved"), PhaseLabel), Comp->GetAsset() == TargetSys);

		// Public Asset default readback via GetUserParameterDefaults
		TSharedRef<FJsonObject> GetReq = MakeShared<FJsonObject>();
		GetReq->SetStringField(TEXT("asset_path"), SysPath);
		GetReq->SetStringField(TEXT("param_name"), TEXT("NativeSpawnRate"));
		TSharedPtr<FJsonObject> GetRes;
		if (!TestTrue(*FString::Printf(TEXT("[%s] GetUserParameterDefaults succeeds"), PhaseLabel),
			FVFXForgeNiagaraUserParameterOperations::GetUserParameterDefaults(GetReq, GetRes))
			|| !TestTrue(*FString::Printf(TEXT("[%s] GetUserParameterDefaults reports success"), PhaseLabel), Succeeded(GetRes)))
		{
			return false;
		}
		const TArray<TSharedPtr<FJsonValue>>* RetParams = nullptr;
		if (!TestTrue(*FString::Printf(TEXT("[%s] 1 parameter returned"), PhaseLabel),
			GetRes->TryGetArrayField(TEXT("parameters"), RetParams) && RetParams && RetParams->Num() == 1))
		{
			return false;
		}
		const TSharedPtr<FJsonObject>* PObj = nullptr;
		double ReadAssetVal = 0.0;
		if (!TestTrue(*FString::Printf(TEXT("[%s] Parameter JSON valid"), PhaseLabel), (*RetParams)[0]->TryGetObject(PObj) && PObj)
			|| !TestTrue(*FString::Printf(TEXT("[%s] Asset default is %f"), PhaseLabel, ExpectedAssetVal),
				(*PObj)->TryGetNumberField(TEXT("value"), ReadAssetVal) && FMath::IsNearlyEqual(float(ReadAssetVal), ExpectedAssetVal, 1e-4f)))
		{
			return false;
		}

		// Component override status
		if (!TestEqual(*FString::Printf(TEXT("[%s] Comp override status"), PhaseLabel),
			Comp->HasParameterOverride(UserVar), bExpectedOverride))
		{
			return false;
		}

		// Component effective value
		bool bCompValValid = false;
		const float CompVal = Comp->GetVariableFloat(FName(TEXT("User.NativeSpawnRate")), bCompValValid);
		if (!TestTrue(*FString::Printf(TEXT("[%s] Comp User.NativeSpawnRate valid"), PhaseLabel), bCompValValid)
			|| !TestTrue(*FString::Printf(TEXT("[%s] Comp User.NativeSpawnRate matches %f"), PhaseLabel, ExpectedCompVal),
				FMath::IsNearlyEqual(CompVal, ExpectedCompVal, 1e-4f)))
		{
			return false;
		}
		return true;
	};

	// Helper to execute simulation phase with explicit reset-and-rerun lifecycle
	auto RunSimulationPhase = [&](const TCHAR* PhaseLabel, int32 ExpectedCount, FSimResult& OutResult) -> bool
	{
		if (!Comp->IsActive())
		{
			AddInfo(FString::Printf(TEXT("[%s] Component inactive; explicitly activating"), PhaseLabel));
			Comp->Activate(/*bReset=*/true);
		}

		FNiagaraSystemInstanceControllerPtr Controller = Comp->GetSystemInstanceController();
		if (!Controller.IsValid())
		{
			AddInfo(FString::Printf(TEXT("[%s] Controller invalid; activating component to establish fresh controller"), PhaseLabel));
			Comp->Activate(/*bReset=*/true);
			Controller = Comp->GetSystemInstanceController();
		}

		if (!TestTrue(*FString::Printf(TEXT("[%s] Controller is valid"), PhaseLabel), Controller.IsValid()))
		{
			return false;
		}
		Controller->Reset(FNiagaraSystemInstance::EResetMode::ResetAll);

		if (!TestTrue(*FString::Printf(TEXT("[%s] Simulation executes"), PhaseLabel),
			ExecuteSimAndCollectSamples(Comp, SimTicks, SimDt, OutResult, *this)))
		{
			return false;
		}

		if (ExpectedCount >= 0)
		{
			if (!TestEqual(*FString::Printf(TEXT("[%s] Particle count matches %d"), PhaseLabel, ExpectedCount),
				OutResult.ParticleCount, ExpectedCount))
			{
				return false;
			}
		}
		else
		{
			if (!TestTrue(*FString::Printf(TEXT("[%s] Particle count (%d) is greater than 145"), PhaseLabel, OutResult.ParticleCount),
				OutResult.ParticleCount > 145))
			{
				return false;
			}
			AddInfo(FString::Printf(TEXT("[%s] Measured particle count: %d"), PhaseLabel, OutResult.ParticleCount));
		}

		if (!TestTrue(*FString::Printf(TEXT("[%s] Particles array non-empty"), PhaseLabel), OutResult.Particles.Num() > 0))
		{
			return false;
		}

		for (const FSimParticleSample& P : OutResult.Particles)
		{
			if (!TestTrue(*FString::Printf(TEXT("[%s] Particle sample is finite"), PhaseLabel),
				FMath::IsFinite(P.Age) && FMath::IsFinite(P.Lifetime) && !P.Position.ContainsNaN() && !P.Velocity.ContainsNaN()))
			{
				return false;
			}
		}
		return true;
	};

	// === PHASE 1: BASELINE (Asset default 75.0, no component override -> expect 72) ===
	if (!VerifyState(TEXT("Phase 1 - Baseline"), 75.0f, 75.0f, /*bExpectedOverride=*/false)) return false;

	FSimResult ResultBaseline;
	if (!RunSimulationPhase(TEXT("Phase 1 - Baseline"), 72, ResultBaseline)) return false;

	// === PHASE 2: NATIVE COMPONENT OVERRIDE (SetVariableFloat 150.0 -> override true, expect 145) ===
	const bool bPkgDirtyBeforeP2 = SysPkg ? SysPkg->IsDirty() : false;
	Comp->SetVariableFloat(FName(TEXT("User.NativeSpawnRate")), 150.0f);
	if (SysPkg)
	{
		TestEqual(TEXT("Package dirty state unaffected by SetVariableFloat"), SysPkg->IsDirty(), bPkgDirtyBeforeP2);
	}

	if (!VerifyState(TEXT("Phase 2 - Override 150"), 75.0f, 150.0f, /*bExpectedOverride=*/true)) return false;

	FSimResult ResultOverride150;
	if (!RunSimulationPhase(TEXT("Phase 2 - Override 150"), 145, ResultOverride150)) return false;

	// === PHASE 3: ASSET DEFAULT 225.0 WHILE COMPONENT RETAINS OVERRIDE 150.0 (expect 145) ===
	if (!TestTrue(TEXT("SetUserParameterDefault 225.0 succeeds"), SetAssetDefault(225.0))) return false;

	if (!VerifyState(TEXT("Phase 3 - Asset 225 Comp 150"), 225.0f, 150.0f, /*bExpectedOverride=*/true)) return false;

	FSimResult ResultAsset225Comp150;
	if (!RunSimulationPhase(TEXT("Phase 3 - Asset 225 Comp 150"), 145, ResultAsset225Comp150)) return false;

	// === PHASE 4: REMOVE PARAMETER OVERRIDE (Fallback to asset default 225.0 -> expect count > 145) ===
	const bool bPkgDirtyBeforeP4 = SysPkg ? SysPkg->IsDirty() : false;
	TSharedPtr<FJsonObject> ClearResult;
	if (!TestTrue(TEXT("ClearComponentFloatOverride succeeds"),
		FVFXForgeNiagaraOperations::ClearComponentFloatOverride(Comp, UserVar.GetName(), ClearResult)))
	{
		return false;
	}
	if (!TestTrue(TEXT("Clear result reports success"), ClearResult.IsValid() && ClearResult->GetBoolField(TEXT("success")))) return false;
	TestTrue(TEXT("Clear result reports had_override"), ClearResult->GetBoolField(TEXT("had_override")));
	TestTrue(TEXT("Clear result reports cleared"), ClearResult->GetBoolField(TEXT("cleared")));
	TestTrue(TEXT("Clear result reports was_active"), ClearResult->GetBoolField(TEXT("was_active")));
	TestTrue(TEXT("Clear result reports reactivated"), ClearResult->GetBoolField(TEXT("reactivated")));
	if (!TestTrue(TEXT("Forge helper preserves active simulation"), Comp->IsActive())
		|| !TestTrue(TEXT("Forge helper establishes controller"), Comp->GetSystemInstanceController().IsValid())) return false;
	TestEqual(TEXT("Clear result reads effective value 225"), ClearResult->GetNumberField(TEXT("effective_value")), 225.0);
	if (SysPkg)
	{
		TestEqual(TEXT("Package dirty state unaffected by ClearComponentFloatOverride"), SysPkg->IsDirty(), bPkgDirtyBeforeP4);
	}

	if (!VerifyState(TEXT("Phase 4 - Fallback 225"), 225.0f, 225.0f, /*bExpectedOverride=*/false)) return false;

	FSimResult ResultFallback225;
	if (!RunSimulationPhase(TEXT("Phase 4 - Fallback 225"), -1, ResultFallback225)) return false;

	// === PHASE 5: RESTORE ASSET DEFAULT 75.0 (expect 72 and match baseline) ===
	if (!TestTrue(TEXT("Restore SetUserParameterDefault 75.0 succeeds"), SetAssetDefault(75.0))) return false;

	if (!VerifyState(TEXT("Phase 5 - Restored 75"), 75.0f, 75.0f, /*bExpectedOverride=*/false)) return false;

	FSimResult ResultRestored75;
	if (!RunSimulationPhase(TEXT("Phase 5 - Restored 75"), 72, ResultRestored75)) return false;

	// Strict per-particle comparison with Phase 1 Baseline
	FString DiffReason;
	if (!TestTrue(TEXT("Restored simulation matches original baseline strictly"),
		CompareSamplesMatch(ResultRestored75, ResultBaseline, 1e-3f, 1e-4f, DiffReason)))
	{
		AddError(FString::Printf(TEXT("Restored vs Baseline mismatch: %s"), *DiffReason));
		return false;
	}

	AddInfo(FString::Printf(TEXT("CompOverride sim: P1 baseline=%d, P2 override150=%d, P3 asset225_override150=%d, P4 fallback225=%d, P5 restored=%d"),
		ResultBaseline.ParticleCount, ResultOverride150.ParticleCount, ResultAsset225Comp150.ParticleCount, ResultFallback225.ParticleCount, ResultRestored75.ParticleCount));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNativeChainStructureSimTest,
	"VFXForge.Niagara.NativeChainStructureSimulation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNativeChainStructureSimTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeNiagaraNativeChainTest;

	FNativeChainFixture Fixture;
	const FString EmitterName = TEXT("CPUChain");

	// 1. Build Independent Zero-Force Control System (G = 0.0, D = 0.0, Vz = 250.0, Seed = 12345, Rate = 75.0, Lifetime = 3.5)
	FSimSystemConfig ConfigZero;
	ConfigZero.SystemAssetName = TEXT("NS_NativeChainStructureZeroControl");
	ConfigZero.EmitterAssetName = TEXT("NE_NativeChainStructureZeroControl");
	ConfigZero.EmitterInstanceName = EmitterName;
	ConfigZero.GravityZ = 0.0;
	ConfigZero.DragVal = 0.0;
	ConfigZero.InitialVz = 250.0;
	ConfigZero.SpawnRate = 75.0;
	ConfigZero.Lifetime = 3.5;
	ConfigZero.AuthoredColor = FLinearColor(0.5f, 0.75f, 1.0f, 1.0f);
	ConfigZero.AuthoredSpriteSize = 24.0f;
	ConfigZero.RandomSeed = 12345;

	UNiagaraSystem* SystemZeroControl = BuildNativeChainSimSystem(Fixture, ConfigZero, *this);
	if (!TestNotNull(TEXT("ZeroControl system built successfully"), SystemZeroControl))
	{
		return false;
	}

	// 2. Build Target System with Initial Gravity (G = -980.0, D = 0.0, Vz = 250.0, Seed = 12345, Rate = 75.0, Lifetime = 3.5)
	FSimSystemConfig ConfigTarget;
	ConfigTarget.SystemAssetName = TEXT("NS_NativeChainStructureTarget");
	ConfigTarget.EmitterAssetName = TEXT("NE_NativeChainStructureTarget");
	ConfigTarget.EmitterInstanceName = EmitterName;
	ConfigTarget.GravityZ = -980.0;
	ConfigTarget.DragVal = 0.0;
	ConfigTarget.InitialVz = 250.0;
	ConfigTarget.SpawnRate = 75.0;
	ConfigTarget.Lifetime = 3.5;
	ConfigTarget.AuthoredColor = FLinearColor(0.5f, 0.75f, 1.0f, 1.0f);
	ConfigTarget.AuthoredSpriteSize = 24.0f;
	ConfigTarget.RandomSeed = 12345;

	UNiagaraSystem* SystemTarget = BuildNativeChainSimSystem(Fixture, ConfigTarget, *this);
	if (!TestNotNull(TEXT("Target system built successfully"), SystemTarget))
	{
		return false;
	}
	const FString SysPath = SystemTarget->GetPathName();

	// Setup PreviewScene
	FPreviewScene PreviewScene;
	UWorld* World = PreviewScene.GetWorld();
	if (!TestNotNull(TEXT("Preview world exists"), World)) return false;
	if (!World->FXSystem)
	{
		World->CreateFXSystem();
	}

	constexpr int32 SimTicks = 30;
	constexpr float SimDt = 1.0f / 30.0f;

	// Helper for running simulation phase with a FRESH component per phase (clean isolation)
	auto RunPhaseSim = [&](UNiagaraSystem* Sys, const TCHAR* PhaseLabel, FSimResult& OutResult) -> bool
	{
		UNiagaraComponent* PhaseComp = NewObject<UNiagaraComponent>(World);
		PhaseComp->SetAsset(Sys);
		PhaseComp->SetForceSolo(true);
		PhaseComp->bAutoActivate = false;
		PreviewScene.AddComponent(PhaseComp, FTransform::Identity);
		PhaseComp->Activate(/*bReset=*/true);

		const bool bSimOk = ExecuteSimAndCollectSamples(PhaseComp, SimTicks, SimDt, OutResult, *this);

		PhaseComp->Deactivate();
		PreviewScene.RemoveComponent(PhaseComp);

		if (!TestTrue(*FString::Printf(TEXT("[%s] Sim executes successfully"), PhaseLabel), bSimOk))
		{
			return false;
		}
		if (!TestTrue(*FString::Printf(TEXT("[%s] Sim produced non-zero particles"), PhaseLabel), OutResult.ParticleCount > 0))
		{
			return false;
		}
		return true;
	};

	// Helper for post-mutation load-flush and readiness audit (FORGE-NATIVE-LOAD-COMPILE-01 contract)
	auto FlushAndVerifyReadiness = [&](UNiagaraSystem* TargetSys, const TCHAR* StepLabel) -> bool
	{
		if (!TestNotNull(*FString::Printf(TEXT("[%s] Target system is valid"), StepLabel), TargetSys))
		{
			return false;
		}
		TargetSys->EnsureFullyLoaded();
		TargetSys->WaitForCompilationComplete(false, false);

		if (!TestFalse(*FString::Printf(TEXT("[%s] No outstanding CPU compilation requests"), StepLabel),
				TargetSys->HasOutstandingCompilationRequests(/*bIncludingGPUShaders=*/false)))
		{
			return false;
		}

		if (!TestTrue(*FString::Printf(TEXT("[%s] System IsReadyToRun returns true"), StepLabel),
				TargetSys->IsReadyToRun()))
		{
			return false;
		}

		UNiagaraScript* SysSpawn = TargetSys->GetSystemSpawnScript();
		UNiagaraScript* SysUpdate = TargetSys->GetSystemUpdateScript();
		if (!TestNotNull(*FString::Printf(TEXT("[%s] SysSpawn non-null"), StepLabel), SysSpawn) ||
			!TestNotNull(*FString::Printf(TEXT("[%s] SysUpdate non-null"), StepLabel), SysUpdate))
		{
			return false;
		}

		if (TargetSys->GetEmitterHandles().IsEmpty())
		{
			AddError(FString::Printf(TEXT("[%s] Emitter handles empty"), StepLabel));
			return false;
		}
		const FVersionedNiagaraEmitterData* EmitterData = TargetSys->GetEmitterHandles()[0].GetEmitterData();
		if (!TestNotNull(*FString::Printf(TEXT("[%s] EmitterData non-null"), StepLabel), EmitterData))
		{
			return false;
		}
		UNiagaraScript* PartSpawn = EmitterData->SpawnScriptProps.Script;
		UNiagaraScript* PartUpdate = EmitterData->UpdateScriptProps.Script;
		if (!TestNotNull(*FString::Printf(TEXT("[%s] PartSpawn non-null"), StepLabel), PartSpawn) ||
			!TestNotNull(*FString::Printf(TEXT("[%s] PartUpdate non-null"), StepLabel), PartUpdate))
		{
			return false;
		}

		UNiagaraScript* Scripts[4] = { SysSpawn, SysUpdate, PartSpawn, PartUpdate };
		const TCHAR* ScriptNames[4] = { TEXT("SystemSpawn"), TEXT("SystemUpdate"), TEXT("ParticleSpawn"), TEXT("ParticleUpdate") };
		for (int32 i = 0; i < 4; ++i)
		{
			const ENiagaraScriptCompileStatus Status = Scripts[i]->GetLastCompileStatus();
			if (!TestEqual(*FString::Printf(TEXT("[%s] %s status is NCS_UpToDate"), StepLabel, ScriptNames[i]),
					Status, ENiagaraScriptCompileStatus::NCS_UpToDate))
			{
				return false;
			}
			int32 Errors = 0, Warns = 0;
			for (const FNiagaraCompileEvent& Evt : Scripts[i]->GetVMExecutableData().LastCompileEvents)
			{
				if (Evt.Severity == FNiagaraCompileEventSeverity::Error) Errors++;
				if (Evt.Severity == FNiagaraCompileEventSeverity::Warning) Warns++;
			}
			if (!TestEqual(*FString::Printf(TEXT("[%s] %s 0 errors"), StepLabel, ScriptNames[i]), Errors, 0) ||
				!TestEqual(*FString::Printf(TEXT("[%s] %s 0 warnings"), StepLabel, ScriptNames[i]), Warns, 0))
			{
				return false;
			}
			if (!TestTrue(*FString::Printf(TEXT("[%s] %s VM executable data valid"), StepLabel, ScriptNames[i]),
					Scripts[i]->GetVMExecutableData().IsValid()))
			{
				return false;
			}
		}

		return true;
	};

	// Helper for verifying the exact 5-module stack after GravityForce removal
	auto VerifyRemovedUpdateOrder = [&](UNiagaraSystem* TargetSys) -> bool
	{
		const TCHAR* Expected5[] = {
			ModuleParticleState,
			ModuleDrag,
			ModuleSolveForces,
			ModuleScaleColor,
			ModuleScaleSpriteSize
		};
		const TArray<UNiagaraNodeFunctionCall*> Mods = Fixture.ReadStageModulesForSystem(
			TargetSys, EmitterName, ENiagaraScriptUsage::ParticleUpdateScript);
		if (!TestEqual(TEXT("ParticleUpdate has exactly 5 modules after removal"), Mods.Num(), 5))
		{
			return false;
		}
		for (int32 Idx = 0; Idx < 5; ++Idx)
		{
			if (!TestNotNull(*FString::Printf(TEXT("Removed stack module %d is non-null"), Idx), Mods[Idx]))
			{
				return false;
			}
			const FString Path = GetModuleScriptPath(*Mods[Idx]);
			if (!TestEqual(*FString::Printf(TEXT("Removed stack module %d matches expected %s"), Idx, Expected5[Idx]),
					Path, FString(Expected5[Idx])))
			{
				return false;
			}
			if (!TestFalse(*FString::Printf(TEXT("Removed stack module %d is NOT GravityForce"), Idx),
					Path.Equals(ModuleGravityForce, ESearchCase::IgnoreCase)))
			{
				return false;
			}
		}
		return true;
	};

	// === STEP 0: RUN INDEPENDENT ZERO-CONTROL SIMULATION ===
	FSimResult ResultZeroControl;
	if (!RunPhaseSim(SystemZeroControl, TEXT("ZeroControl"), ResultZeroControl))
	{
		return false;
	}
	AddInfo(FString::Printf(TEXT("ZeroControl sim: count=%d, mean Vz=%.4f, mean speed=%.4f"),
		ResultZeroControl.ParticleCount, ResultZeroControl.MeanVz, ResultZeroControl.MeanSpeed));

	// Verify ZeroControl has near-constant Vz = 250.0 cm/s
	for (const FSimParticleSample& P : ResultZeroControl.Particles)
	{
		if (!TestTrue(TEXT("ZeroControl particle Vz is 250.0 within 0.01 cm/s"),
				FMath::IsNearlyEqual(P.Velocity.Z, 250.0f, 0.01f)))
		{
			return false;
		}
	}

	// === STEP 1: PHASE 1 - BASELINE SIMULATION (G = -980) ===
	// Verify initial 6-module stack order before simulation
	if (!VerifyNativeUpdateOrder(Fixture, SystemTarget, EmitterName, *this))
	{
		return false;
	}
	if (!FlushAndVerifyReadiness(SystemTarget, TEXT("Phase1-Baseline")))
	{
		return false;
	}

	FSimResult ResultBaseline;
	if (!RunPhaseSim(SystemTarget, TEXT("Phase1-Baseline"), ResultBaseline))
	{
		return false;
	}
	AddInfo(FString::Printf(TEXT("Phase 1 Baseline sim: count=%d, mean Vz=%.4f, mean speed=%.4f"),
		ResultBaseline.ParticleCount, ResultBaseline.MeanVz, ResultBaseline.MeanSpeed));

	// Verify Baseline particles: count equal to ZeroControl, finite, mean Vz < 200 cm/s due to downward gravity
	TestEqual(TEXT("Baseline count equals ZeroControl count"), ResultBaseline.ParticleCount, ResultZeroControl.ParticleCount);
	TestTrue(TEXT("Baseline mean Vz is less than 200.0 cm/s (downward gravity effect)"), ResultBaseline.MeanVz < 200.0f);

	// === STEP 2: PHASE 2 - REMOVE GRAVITYFORCE (STRUCTURAL REMOVAL) ===
	// Precondition inspection: index 1 must strictly be GravityForce in ParticleUpdate
	TArray<UNiagaraNodeFunctionCall*> PreRemoveMods = Fixture.ReadStageModulesForSystem(
		SystemTarget, EmitterName, ENiagaraScriptUsage::ParticleUpdateScript);
	if (!TestEqual(TEXT("Pre-remove ParticleUpdate module count is 6"), PreRemoveMods.Num(), 6)
		|| !TestEqual(TEXT("Pre-remove index 1 is GravityForce"), GetModuleScriptPath(*PreRemoveMods[1]), FString(ModuleGravityForce)))
	{
		return false;
	}

	// Execute public RemoveModule
	TSharedRef<FJsonObject> RemoveReq = MakeShared<FJsonObject>();
	RemoveReq->SetStringField(TEXT("asset_path"), SysPath);
	RemoveReq->SetStringField(TEXT("emitter_name"), EmitterName);
	RemoveReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	RemoveReq->SetNumberField(TEXT("module_index"), 1);
	RemoveReq->SetStringField(TEXT("expected_module_script_path"), ModuleGravityForce);
	RemoveReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> RemoveRes;
	const bool bRemoveCall = FVFXForgeNiagaraStructureOperations::RemoveModule(RemoveReq, RemoveRes);
	if (!TestTrue(*FString::Printf(TEXT("RemoveModule GravityForce succeeds: %s"), *ErrorCode(RemoveRes)), bRemoveCall)
		|| !TestTrue(TEXT("RemoveModule reports success"), Succeeded(RemoveRes)))
	{
		return false;
	}

	// Immediate graph verification: stack reduced to exactly 5 modules without GravityForce
	if (!VerifyRemovedUpdateOrder(SystemTarget))
	{
		return false;
	}

	// Post-mutation load-flush & readiness audit (FORGE-NATIVE-LOAD-COMPILE-01 contract)
	if (!FlushAndVerifyReadiness(SystemTarget, TEXT("Phase2-PostRemoveFlush")))
	{
		return false;
	}

	// Post-flush graph verification: EnsureFullyLoaded did NOT resurrect GravityForce
	if (!VerifyRemovedUpdateOrder(SystemTarget))
	{
		return false;
	}

	// Run Phase 2 simulation on FRESH component
	FSimResult ResultRemoved;
	if (!RunPhaseSim(SystemTarget, TEXT("Phase2-Removed"), ResultRemoved))
	{
		return false;
	}
	AddInfo(FString::Printf(TEXT("Phase 2 Removed sim: count=%d, mean Vz=%.4f, mean speed=%.4f"),
		ResultRemoved.ParticleCount, ResultRemoved.MeanVz, ResultRemoved.MeanSpeed));

	// Verification of Phase 2 physics response:
	// a. Matched non-zero counts
	TestEqual(TEXT("Removed particle count equals Baseline count"), ResultRemoved.ParticleCount, ResultBaseline.ParticleCount);
	TestEqual(TEXT("Removed particle count equals ZeroControl count"), ResultRemoved.ParticleCount, ResultZeroControl.ParticleCount);

	// b. Finite positions/velocities and Vz near 250.0 cm/s
	for (int32 i = 0; i < ResultRemoved.Particles.Num(); ++i)
	{
		const FSimParticleSample& P = ResultRemoved.Particles[i];
		TestTrue(TEXT("Removed particle Position is finite"), !P.Position.ContainsNaN());
		TestTrue(TEXT("Removed particle Velocity is finite"), !P.Velocity.ContainsNaN());
		TestTrue(TEXT("Removed particle Age is finite and >= 0"), FMath::IsFinite(P.Age) && P.Age >= 0.0f);
		TestTrue(TEXT("Removed particle Lifetime is finite and > 0"), FMath::IsFinite(P.Lifetime) && P.Lifetime > 0.0f);
		TestTrue(*FString::Printf(TEXT("Particle %d Vz (%f) is near 250.0 within 0.01 cm/s"), i, P.Velocity.Z),
			FMath::IsNearlyEqual(P.Velocity.Z, 250.0f, 0.01f));
	}

	// c. Contrast with baseline
	TestTrue(TEXT("Removed mean Vz is near 250.0 cm/s"), FMath::IsNearlyEqual(ResultRemoved.MeanVz, 250.0f, 0.01f));
	TestTrue(TEXT("Removed mean Vz is substantially greater than Baseline mean Vz"), ResultRemoved.MeanVz > ResultBaseline.MeanVz + 50.0f);

	// d. Strict comparison against independent ZeroControl
	FString ZeroDiffReason;
	if (!TestTrue(TEXT("Removed simulation strictly matches independent ZeroControl"),
			CompareSamplesMatch(ResultRemoved, ResultZeroControl, 1e-3f, 1e-4f, ZeroDiffReason)))
	{
		AddError(FString::Printf(TEXT("Removed vs ZeroControl mismatch: %s"), *ZeroDiffReason));
		return false;
	}

	// Compute and report max delta vs ZeroControl
	float MaxZeroPosDiff = 0.0f;
	float MaxZeroVelDiff = 0.0f;
	float MaxZeroAgeDiff = 0.0f;
	for (int32 i = 0; i < ResultRemoved.Particles.Num(); ++i)
	{
		MaxZeroPosDiff = FMath::Max(MaxZeroPosDiff, FVector3f::Distance(ResultRemoved.Particles[i].Position, ResultZeroControl.Particles[i].Position));
		MaxZeroVelDiff = FMath::Max(MaxZeroVelDiff, FVector3f::Distance(ResultRemoved.Particles[i].Velocity, ResultZeroControl.Particles[i].Velocity));
		MaxZeroAgeDiff = FMath::Max(MaxZeroAgeDiff, FMath::Abs(ResultRemoved.Particles[i].Age - ResultZeroControl.Particles[i].Age));
	}
	AddInfo(FString::Printf(TEXT("Removed vs ZeroControl deltas: max Pos=%.6f cm, max Vel=%.6f cm/s, max Age=%.6f s"),
		MaxZeroPosDiff, MaxZeroVelDiff, MaxZeroAgeDiff));

	// === STEP 3: PHASE 3 - RE-ADD GRAVITYFORCE (STRUCTURAL RESTORATION) ===
	FString AddErr;
	if (!TestTrue(TEXT("Add GravityForce at index 1 succeeds"),
			AddNativeChainModuleAtIndex(SysPath, EmitterName, TEXT("ParticleUpdate"), ModuleGravityForce, 1, AddErr)))
	{
		AddError(FString::Printf(TEXT("Add GravityForce error: %s"), *AddErr));
		return false;
	}

	// Read newly declared inputs from public reader without reusing stale node GUIDs
	FVFXForgeNiagaraInspection::FModuleInputQuery ReaddInputQuery;
	ReaddInputQuery.AssetPath = SysPath;
	ReaddInputQuery.EmitterName = EmitterName;
	ReaddInputQuery.MaxModules = 64;
	ReaddInputQuery.MaxInputsPerModule = 128;
	TSharedPtr<FJsonObject> ReaddInspection;
	if (!TestTrue(TEXT("ReadModuleInputs after re-add succeeds"),
			FVFXForgeNiagaraInspection::ReadModuleInputs(ReaddInputQuery, ReaddInspection)))
	{
		return false;
	}

	FInspectedInput ReaddedGravityInput;
	if (!TestTrue(TEXT("Gravity input found on re-added GravityForce module"),
			FindModuleInput(ReaddInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("GravityForce"), TEXT("Gravity"), ReaddedGravityInput)))
	{
		return false;
	}
	TestEqual(TEXT("Gravity input write_type is vec3"), ReaddedGravityInput.WriteType, FString(TEXT("vec3")));

	// Explicitly author Gravity = (0, 0, -980.0)
	TSharedRef<FJsonObject> GravVecObj = MakeShared<FJsonObject>();
	GravVecObj->SetNumberField(TEXT("x"), 0.0);
	GravVecObj->SetNumberField(TEXT("y"), 0.0);
	GravVecObj->SetNumberField(TEXT("z"), -980.0);
	FString AuthorGravErr;
	if (!TestTrue(TEXT("Author Gravity vec3 on re-added module succeeds"),
			AuthorModuleInput(SysPath, EmitterName, TEXT("ParticleUpdate"), TEXT("GravityForce"),
				ReaddedGravityInput.Name, TEXT("vec3"), MakeShared<FJsonValueObject>(GravVecObj), AuthorGravErr)))
	{
		AddError(FString::Printf(TEXT("Author Gravity error: %s"), *AuthorGravErr));
		return false;
	}

	// Author Coordinate Space = World with fail-closed gates
	FInspectedInput ReaddedCoordSpace;
	if (!TestTrue(TEXT("Coordinate Space static switch pin found on re-added GravityForce"),
			FindModuleInput(ReaddInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("GravityForce"), TEXT("Coordinate Space"), ReaddedCoordSpace)))
	{
		return false;
	}
	TestTrue(TEXT("Re-added Coordinate Space is static switch pin"), ReaddedCoordSpace.bIsStaticSwitch);
	TestEqual(TEXT("Re-added Coordinate Space write_type is enum"), ReaddedCoordSpace.WriteType, FString(TEXT("enum")));

	FString AuthorCoordErr;
	if (!TestTrue(TEXT("Author Coordinate Space enum World on re-added GravityForce succeeds"),
			AuthorModuleInput(SysPath, EmitterName, TEXT("ParticleUpdate"), TEXT("GravityForce"),
				ReaddedCoordSpace.Name, TEXT("enum"), MakeShared<FJsonValueString>(TEXT("World")), AuthorCoordErr)))
	{
		AddError(FString::Printf(TEXT("Author Coordinate Space error: %s"), *AuthorCoordErr));
		return false;
	}

	// Verify whole stack order restored to 6 modules before load-flush
	if (!VerifyNativeUpdateOrder(Fixture, SystemTarget, EmitterName, *this))
	{
		return false;
	}

	// Post-mutation load-flush & readiness audit
	if (!FlushAndVerifyReadiness(SystemTarget, TEXT("Phase3-PostReaddFlush")))
	{
		return false;
	}

	// Verify whole stack order preserved post-flush
	if (!VerifyNativeUpdateOrder(Fixture, SystemTarget, EmitterName, *this))
	{
		return false;
	}

	// Authoritative public readback of Gravity and Coordinate Space AFTER flush and BEFORE component creation
	FVFXForgeNiagaraInspection::FModuleInputQuery PostFlushQuery;
	PostFlushQuery.AssetPath = SysPath;
	PostFlushQuery.EmitterName = EmitterName;
	PostFlushQuery.MaxModules = 64;
	PostFlushQuery.MaxInputsPerModule = 128;
	TSharedPtr<FJsonObject> PostFlushInspection;
	if (!TestTrue(TEXT("ReadModuleInputs after Phase 3 post-readd flush succeeds"),
			FVFXForgeNiagaraInspection::ReadModuleInputs(PostFlushQuery, PostFlushInspection)))
	{
		return false;
	}

	// Assert Gravity post-flush readback
	FInspectedInput PostFlushGravity;
	if (!TestTrue(TEXT("Gravity input found on GravityForce after flush"),
			FindModuleInput(PostFlushInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("GravityForce"), TEXT("Gravity"), PostFlushGravity)))
	{
		return false;
	}
	TestEqual(TEXT("Post-flush Gravity write_type is vec3"), PostFlushGravity.WriteType, FString(TEXT("vec3")));
	TestEqual(TEXT("Post-flush Gravity source is rapid_iteration"), PostFlushGravity.Source, FString(TEXT("rapid_iteration")));
	const TSharedPtr<FJsonObject>* PostGravObj = nullptr;
	double PostGx = 0.0, PostGy = 0.0, PostGz = 0.0;
	if (!TestTrue(TEXT("Post-flush Gravity value is valid JsonObject"),
			PostFlushGravity.Value.IsValid() && PostFlushGravity.Value->TryGetObject(PostGravObj) && PostGravObj != nullptr)
		|| !TestTrue(TEXT("Post-flush Gravity x field is 0.0"), (*PostGravObj)->TryGetNumberField(TEXT("x"), PostGx) && PostGx == 0.0)
		|| !TestTrue(TEXT("Post-flush Gravity y field is 0.0"), (*PostGravObj)->TryGetNumberField(TEXT("y"), PostGy) && PostGy == 0.0)
		|| !TestTrue(TEXT("Post-flush Gravity z field is -980.0"), (*PostGravObj)->TryGetNumberField(TEXT("z"), PostGz) && PostGz == -980.0))
	{
		AddError(FString::Printf(TEXT("Post-flush Gravity value mismatch: x=%.2f, y=%.2f, z=%.2f"), PostGx, PostGy, PostGz));
		return false;
	}

	// Assert Coordinate Space post-flush readback
	FInspectedInput PostFlushCoordSpace;
	if (!TestTrue(TEXT("Coordinate Space input found on GravityForce after flush"),
			FindModuleInput(PostFlushInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("GravityForce"), TEXT("Coordinate Space"), PostFlushCoordSpace)))
	{
		return false;
	}
	TestEqual(TEXT("Post-flush Coordinate Space write_type is enum"), PostFlushCoordSpace.WriteType, FString(TEXT("enum")));
	TestTrue(TEXT("Post-flush Coordinate Space is static switch pin"), PostFlushCoordSpace.bIsStaticSwitch);
	TestEqual(TEXT("Post-flush Coordinate Space source is static_switch_pin"), PostFlushCoordSpace.Source, FString(TEXT("static_switch_pin")));
	const TSharedPtr<FJsonObject>* PostCoordObj = nullptr;
	FString PostCoordEntry;
	if (!TestTrue(TEXT("Post-flush Coordinate Space value is valid JsonObject"),
			PostFlushCoordSpace.Value.IsValid() && PostFlushCoordSpace.Value->TryGetObject(PostCoordObj) && PostCoordObj != nullptr)
		|| !TestTrue(TEXT("Post-flush Coordinate Space display_name or name equals World"),
			((*PostCoordObj)->TryGetStringField(TEXT("display_name"), PostCoordEntry) || (*PostCoordObj)->TryGetStringField(TEXT("name"), PostCoordEntry))
			&& PostCoordEntry.Equals(TEXT("World"), ESearchCase::IgnoreCase)))
	{
		AddError(FString::Printf(TEXT("Post-flush Coordinate Space readback mismatch: entry='%s'"), *PostCoordEntry));
		return false;
	}

	// Run Phase 3 simulation on FRESH component
	FSimResult ResultRestored;
	if (!RunPhaseSim(SystemTarget, TEXT("Phase3-Restored"), ResultRestored))
	{
		return false;
	}
	AddInfo(FString::Printf(TEXT("Phase 3 Restored sim: count=%d, mean Vz=%.4f, mean speed=%.4f"),
		ResultRestored.ParticleCount, ResultRestored.MeanVz, ResultRestored.MeanSpeed));

	// Verification of Phase 3 physics response:
	// a. Count matches Baseline
	TestEqual(TEXT("Restored count equals Baseline count"), ResultRestored.ParticleCount, ResultBaseline.ParticleCount);

	// b. Strict per-particle comparison with Phase 1 Baseline
	FString BaseDiffReason;
	if (!TestTrue(TEXT("Restored simulation strictly matches original Baseline"),
			CompareSamplesMatch(ResultRestored, ResultBaseline, 1e-3f, 1e-4f, BaseDiffReason)))
	{
		AddError(FString::Printf(TEXT("Restored vs Baseline mismatch: %s"), *BaseDiffReason));
		return false;
	}

	// Compute and report max delta vs Baseline
	float MaxBasePosDiff = 0.0f;
	float MaxBaseVelDiff = 0.0f;
	float MaxBaseAgeDiff = 0.0f;
	for (int32 i = 0; i < ResultRestored.Particles.Num(); ++i)
	{
		MaxBasePosDiff = FMath::Max(MaxBasePosDiff, FVector3f::Distance(ResultRestored.Particles[i].Position, ResultBaseline.Particles[i].Position));
		MaxBaseVelDiff = FMath::Max(MaxBaseVelDiff, FVector3f::Distance(ResultRestored.Particles[i].Velocity, ResultBaseline.Particles[i].Velocity));
		MaxBaseAgeDiff = FMath::Max(MaxBaseAgeDiff, FMath::Abs(ResultRestored.Particles[i].Age - ResultBaseline.Particles[i].Age));
	}
	AddInfo(FString::Printf(TEXT("Restored vs Baseline deltas: max Pos=%.6f cm, max Vel=%.6f cm/s, max Age=%.6f s"),
		MaxBasePosDiff, MaxBaseVelDiff, MaxBaseAgeDiff));

	AddInfo(FString::Printf(TEXT("[STRUCTURE_SIM_SUCCESS] 3-phase structural simulation verified: Baseline count=%d meanVz=%.2f -> Removed count=%d meanVz=%.2f (matches ZeroControl within 1e-3) -> Restored count=%d meanVz=%.2f (matches Baseline within 1e-3)."),
		ResultBaseline.ParticleCount, ResultBaseline.MeanVz,
		ResultRemoved.ParticleCount, ResultRemoved.MeanVz,
		ResultRestored.ParticleCount, ResultRestored.MeanVz));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNativeChainReplaceSimTest,
	"VFXForge.Niagara.NativeChainReplaceSimulation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNativeChainReplaceSimTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeNiagaraNativeChainTest;

	FNativeChainFixture Fixture;
	const FString EmitterName = TEXT("CPUChain");

	// Setup PreviewScene
	FPreviewScene PreviewScene;
	UWorld* World = PreviewScene.GetWorld();
	if (!TestNotNull(TEXT("Preview world exists"), World)) return false;
	if (!World->FXSystem)
	{
		World->CreateFXSystem();
	}

	constexpr int32 SimTicks = 30;
	constexpr float SimDt = 1.0f / 30.0f;

	// Helper for running simulation phase with a FRESH component per phase (clean isolation)
	auto RunPhaseSim = [&](UNiagaraSystem* Sys, const TCHAR* PhaseLabel, FSimResult& OutResult) -> bool
	{
		UNiagaraComponent* PhaseComp = NewObject<UNiagaraComponent>(World);
		PhaseComp->SetAsset(Sys);
		PhaseComp->SetForceSolo(true);
		PhaseComp->bAutoActivate = false;
		PreviewScene.AddComponent(PhaseComp, FTransform::Identity);
		PhaseComp->Activate(/*bReset=*/true);

		const bool bSimOk = ExecuteSimAndCollectSamples(PhaseComp, SimTicks, SimDt, OutResult, *this);

		PhaseComp->DeactivateImmediate();
		PhaseComp->DestroyInstance();
		const bool bControllerInvalid = !PhaseComp->GetSystemInstanceController().IsValid();
		TestTrue(*FString::Printf(TEXT("[%s] SystemInstanceController released after DestroyInstance"), PhaseLabel), bControllerInvalid);
		PreviewScene.RemoveComponent(PhaseComp);
		if (!bControllerInvalid)
		{
			AddError(FString::Printf(TEXT("[%s] Component controller remained valid after DestroyInstance"), PhaseLabel));
			return false;
		}

		// Flush deferred world / Niagara deletion queue so retired component instance actually cleans up
		World->Tick(LEVELTICK_All, 0.0f);

		if (!TestTrue(*FString::Printf(TEXT("[%s] Sim executes successfully"), PhaseLabel), bSimOk))
		{
			return false;
		}
		if (!TestTrue(*FString::Printf(TEXT("[%s] Sim produced non-zero particles"), PhaseLabel), OutResult.ParticleCount > 0))
		{
			return false;
		}
		return true;
	};

	// Helper for post-mutation load-flush and readiness audit (FORGE-NATIVE-LOAD-COMPILE-01 contract)
	auto FlushAndVerifyReadiness = [&](UNiagaraSystem* TargetSys, const TCHAR* StepLabel) -> bool
	{
		if (!TestNotNull(*FString::Printf(TEXT("[%s] Target system is valid"), StepLabel), TargetSys))
		{
			return false;
		}
		{
			FNiagaraSystemUpdateContext UpdateCtx(TargetSys, true);
		}
		TargetSys->EnsureFullyLoaded();
		TargetSys->WaitForCompilationComplete(false, false);

		if (!TestFalse(*FString::Printf(TEXT("[%s] No outstanding CPU compilation requests"), StepLabel),
				TargetSys->HasOutstandingCompilationRequests(/*bIncludingGPUShaders=*/false)))
		{
			return false;
		}

		if (!TestTrue(*FString::Printf(TEXT("[%s] System IsReadyToRun returns true"), StepLabel),
				TargetSys->IsReadyToRun()))
		{
			return false;
		}

		UNiagaraScript* SysSpawn = TargetSys->GetSystemSpawnScript();
		UNiagaraScript* SysUpdate = TargetSys->GetSystemUpdateScript();
		if (!TestNotNull(*FString::Printf(TEXT("[%s] SysSpawn non-null"), StepLabel), SysSpawn) ||
			!TestNotNull(*FString::Printf(TEXT("[%s] SysUpdate non-null"), StepLabel), SysUpdate))
		{
			return false;
		}

		if (TargetSys->GetEmitterHandles().IsEmpty())
		{
			AddError(FString::Printf(TEXT("[%s] Emitter handles empty"), StepLabel));
			return false;
		}
		const FVersionedNiagaraEmitterData* EmitterData = TargetSys->GetEmitterHandles()[0].GetEmitterData();
		if (!TestNotNull(*FString::Printf(TEXT("[%s] EmitterData non-null"), StepLabel), EmitterData))
		{
			return false;
		}
		if (!TestEqual(*FString::Printf(TEXT("[%s] Emitter SimTarget is CPUSim"), StepLabel),
				EmitterData->SimTarget, ENiagaraSimTarget::CPUSim))
		{
			return false;
		}

		UNiagaraScript* PartSpawn = EmitterData->SpawnScriptProps.Script;
		UNiagaraScript* PartUpdate = EmitterData->UpdateScriptProps.Script;
		if (!TestNotNull(*FString::Printf(TEXT("[%s] PartSpawn non-null"), StepLabel), PartSpawn) ||
			!TestNotNull(*FString::Printf(TEXT("[%s] PartUpdate non-null"), StepLabel), PartUpdate))
		{
			return false;
		}

		UNiagaraScript* Scripts[4] = { SysSpawn, SysUpdate, PartSpawn, PartUpdate };
		const TCHAR* ScriptNames[4] = { TEXT("SystemSpawn"), TEXT("SystemUpdate"), TEXT("ParticleSpawn"), TEXT("ParticleUpdate") };
		for (int32 i = 0; i < 4; ++i)
		{
			const ENiagaraScriptCompileStatus Status = Scripts[i]->GetLastCompileStatus();
			if (!TestEqual(*FString::Printf(TEXT("[%s] %s status is NCS_UpToDate"), StepLabel, ScriptNames[i]),
					Status, ENiagaraScriptCompileStatus::NCS_UpToDate))
			{
				return false;
			}
			int32 Errors = 0, Warns = 0;
			for (const FNiagaraCompileEvent& Evt : Scripts[i]->GetVMExecutableData().LastCompileEvents)
			{
				if (Evt.Severity == FNiagaraCompileEventSeverity::Error) Errors++;
				if (Evt.Severity == FNiagaraCompileEventSeverity::Warning) Warns++;
			}
			if (!TestEqual(*FString::Printf(TEXT("[%s] %s 0 errors"), StepLabel, ScriptNames[i]), Errors, 0) ||
				!TestEqual(*FString::Printf(TEXT("[%s] %s 0 warnings"), StepLabel, ScriptNames[i]), Warns, 0))
			{
				return false;
			}
			if (!TestTrue(*FString::Printf(TEXT("[%s] %s VM executable data valid"), StepLabel, ScriptNames[i]),
					Scripts[i]->GetVMExecutableData().IsValid()))
			{
				return false;
			}
		}

		return true;
	};

	// Helper for verifying the exact 6-module stack with expected module at index 4 and all modules enabled
	auto VerifyStackOrderAndEnabled = [&](UNiagaraSystem* TargetSys, const TCHAR* ExpectedModule4, const TCHAR* StepLabel) -> bool
	{
		const TCHAR* Expected6[] = {
			ModuleParticleState,
			ModuleGravityForce,
			ModuleDrag,
			ModuleSolveForces,
			ExpectedModule4,
			ModuleScaleSpriteSize
		};
		const TArray<UNiagaraNodeFunctionCall*> Mods = Fixture.ReadStageModulesForSystem(
			TargetSys, EmitterName, ENiagaraScriptUsage::ParticleUpdateScript);
		if (!TestEqual(*FString::Printf(TEXT("[%s] ParticleUpdate has exactly 6 modules"), StepLabel), Mods.Num(), 6))
		{
			return false;
		}
		for (int32 Idx = 0; Idx < 6; ++Idx)
		{
			if (!TestNotNull(*FString::Printf(TEXT("[%s] Stack module %d is non-null"), StepLabel, Idx), Mods[Idx]))
			{
				return false;
			}
			const FString Path = GetModuleScriptPath(*Mods[Idx]);
			if (!TestEqual(*FString::Printf(TEXT("[%s] Stack module %d matches expected %s"), StepLabel, Idx, Expected6[Idx]),
					Path, FString(Expected6[Idx])))
			{
				return false;
			}
			const bool bEnabled = Mods[Idx]->IsNodeEnabled();
			if (!TestTrue(*FString::Printf(TEXT("[%s] Stack module %d is enabled"), StepLabel, Idx), bEnabled))
			{
				return false;
			}
		}
		return true;
	};

	// Helper for verifying finite values on all particle samples and non-empty count consistency
	auto VerifyFiniteSamples = [&](const FSimResult& Res, const TCHAR* StepLabel) -> bool
	{
		if (!TestTrue(*FString::Printf(TEXT("[%s] Particle count matches collected particle array length"), StepLabel),
				Res.ParticleCount > 0 && Res.ParticleCount == Res.Particles.Num()))
		{
			return false;
		}
		for (int32 i = 0; i < Res.Particles.Num(); ++i)
		{
			const FSimParticleSample& P = Res.Particles[i];
			if (!FMath::IsFinite(P.Position.X) || !FMath::IsFinite(P.Position.Y) || !FMath::IsFinite(P.Position.Z) ||
				!FMath::IsFinite(P.Velocity.X) || !FMath::IsFinite(P.Velocity.Y) || !FMath::IsFinite(P.Velocity.Z) ||
				!FMath::IsFinite(P.Age) || !FMath::IsFinite(P.Lifetime) ||
				!FMath::IsFinite(P.SpriteSize.X) || !FMath::IsFinite(P.SpriteSize.Y) ||
				!FMath::IsFinite(P.Color.R) || !FMath::IsFinite(P.Color.G) || !FMath::IsFinite(P.Color.B) || !FMath::IsFinite(P.Color.A))
			{
				AddError(FString::Printf(TEXT("[%s] Particle %d contains non-finite values"), StepLabel, i));
				return false;
			}
		}
		return true;
	};

	// Helper for comparing kinematics only (position, velocity, age, lifetime, sprite size) without requiring color match
	auto CompareKinematicsMatch = [](const FSimResult& A, const FSimResult& B,
		const float TolerancePosVel, const float ToleranceVisual, FString& OutDiffReason) -> bool
	{
		if (!A.bSuccess || !B.bSuccess)
		{
			OutDiffReason = TEXT("One or both sample sets reported simulation failure");
			return false;
		}
		if (A.ParticleCount != B.ParticleCount || A.Particles.Num() != B.Particles.Num())
		{
			OutDiffReason = FString::Printf(TEXT("Count mismatch: %d vs %d"), A.ParticleCount, B.ParticleCount);
			return false;
		}
		if (A.ParticleCount == 0)
		{
			OutDiffReason = TEXT("Particle count is zero; cannot compare empty samples");
			return false;
		}
		for (int32 i = 0; i < A.Particles.Num(); ++i)
		{
			const FSimParticleSample& P1 = A.Particles[i];
			const FSimParticleSample& P2 = B.Particles[i];
			if (!FMath::IsNearlyEqual(P1.Age, P2.Age, 1e-4f))
			{
				OutDiffReason = FString::Printf(TEXT("Particle %d Age mismatch: %f vs %f"), i, P1.Age, P2.Age);
				return false;
			}
			if (!P1.Velocity.Equals(P2.Velocity, TolerancePosVel))
			{
				OutDiffReason = FString::Printf(TEXT("Particle %d Velocity mismatch: (%f,%f,%f) vs (%f,%f,%f)"),
					i, P1.Velocity.X, P1.Velocity.Y, P1.Velocity.Z, P2.Velocity.X, P2.Velocity.Y, P2.Velocity.Z);
				return false;
			}
			if (!P1.Position.Equals(P2.Position, TolerancePosVel))
			{
				OutDiffReason = FString::Printf(TEXT("Particle %d Position mismatch: (%f,%f,%f) vs (%f,%f,%f)"),
					i, P1.Position.X, P1.Position.Y, P1.Position.Z, P2.Position.X, P2.Position.Y, P2.Position.Z);
				return false;
			}
			if (!FMath::IsNearlyEqual(P1.Lifetime, P2.Lifetime, ToleranceVisual))
			{
				OutDiffReason = FString::Printf(TEXT("Particle %d Lifetime mismatch: %f vs %f"), i, P1.Lifetime, P2.Lifetime);
				return false;
			}
			if (!P1.SpriteSize.Equals(P2.SpriteSize, ToleranceVisual))
			{
				OutDiffReason = FString::Printf(TEXT("Particle %d SpriteSize mismatch"), i);
				return false;
			}
		}
		return true;
	};

	// === STEP 0: BUILD INDEPENDENT COLOR CONTROL SYSTEM FROM SCRATCH ===
	FSimSystemConfig ConfigColorControl;
	ConfigColorControl.SystemAssetName = TEXT("NS_NativeChainReplaceColorControl");
	ConfigColorControl.EmitterAssetName = TEXT("NE_NativeChainReplaceColorControl");
	ConfigColorControl.EmitterInstanceName = EmitterName;
	ConfigColorControl.GravityZ = -980.0;
	ConfigColorControl.DragVal = 0.0;
	ConfigColorControl.InitialVz = 250.0;
	ConfigColorControl.SpawnRate = 75.0;
	ConfigColorControl.Lifetime = 3.5;
	ConfigColorControl.AuthoredColor = FLinearColor(0.5f, 0.75f, 1.0f, 1.0f);
	ConfigColorControl.AuthoredSpriteSize = 24.0f;
	ConfigColorControl.RandomSeed = 12345;

	auto BuildColorControlSystem = [&]() -> UNiagaraSystem*
	{
		const FString SysPackage = Fixture.ScratchFolder / ConfigColorControl.SystemAssetName;
		const FString SysPath = SysPackage + TEXT(".") + ConfigColorControl.SystemAssetName;
		const FString EmitPackage = Fixture.ScratchFolder / ConfigColorControl.EmitterAssetName;
		const FString EmitPath = EmitPackage + TEXT(".") + ConfigColorControl.EmitterAssetName;

		TSharedRef<FJsonObject> CreateSysReq = MakeShared<FJsonObject>();
		CreateSysReq->SetStringField(TEXT("asset_path"), SysPackage);
		CreateSysReq->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> SysResult;
		if (!TestTrue(TEXT("ColorControl CreateSystem succeeds"), FVFXForgeNiagaraStructureOperations::CreateSystem(CreateSysReq, SysResult))
			|| !TestTrue(TEXT("ColorControl CreateSystem reports success"), Succeeded(SysResult)))
		{
			return nullptr;
		}
		UNiagaraSystem* System = Fixture.Track<UNiagaraSystem>(SysPath);
		if (!TestNotNull(TEXT("ColorControl System loaded"), System)) return nullptr;

		TSharedRef<FJsonObject> CreateEmitReq = MakeShared<FJsonObject>();
		CreateEmitReq->SetStringField(TEXT("asset_path"), EmitPackage);
		CreateEmitReq->SetBoolField(TEXT("add_default_modules_and_renderer"), false);
		CreateEmitReq->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> EmitResult;
		if (!TestTrue(TEXT("ColorControl CreateEmitter blank succeeds"), FVFXForgeNiagaraStructureOperations::CreateEmitter(CreateEmitReq, EmitResult))
			|| !TestTrue(TEXT("ColorControl CreateEmitter reports success"), Succeeded(EmitResult)))
		{
			return nullptr;
		}
		UNiagaraEmitter* Emitter = Fixture.Track<UNiagaraEmitter>(EmitPath);
		if (!TestNotNull(TEXT("ColorControl Emitter loaded"), Emitter)) return nullptr;

		if (FVersionedNiagaraEmitterData* EmitterData = Emitter->GetEmitterData(FGuid()))
		{
			EmitterData->bDeterminism = true;
			EmitterData->RandomSeed = ConfigColorControl.RandomSeed;
		}

		TSharedRef<FJsonObject> AddEmitReq = MakeShared<FJsonObject>();
		AddEmitReq->SetStringField(TEXT("asset_path"), SysPath);
		AddEmitReq->SetStringField(TEXT("source_emitter_path"), EmitPath);
		AddEmitReq->SetStringField(TEXT("emitter_name"), ConfigColorControl.EmitterInstanceName);
		AddEmitReq->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> AddEmitResult;
		if (!TestTrue(TEXT("ColorControl AddEmitter succeeds"), FVFXForgeNiagaraStructureOperations::AddEmitter(AddEmitReq, AddEmitResult))
			|| !TestTrue(TEXT("ColorControl AddEmitter reports success"), Succeeded(AddEmitResult)))
		{
			return nullptr;
		}

		if (System->GetEmitterHandles().Num() > 0)
		{
			const FVersionedNiagaraEmitter HandleInstance = System->GetEmitterHandles()[0].GetInstance();
			if (HandleInstance.Emitter)
			{
				if (FVersionedNiagaraEmitterData* HandleData = HandleInstance.Emitter->GetEmitterData(HandleInstance.Version))
				{
					HandleData->bDeterminism = true;
					HandleData->RandomSeed = ConfigColorControl.RandomSeed;
				}
			}
		}

		// Assemble modules: EmitterUpdate
		FString AssemblyErr;
		if (!AddNativeChainModule(SysPath, ConfigColorControl.EmitterInstanceName, TEXT("EmitterUpdate"), ModuleEmitterState, AssemblyErr)) return nullptr;
		if (!AddNativeChainModule(SysPath, ConfigColorControl.EmitterInstanceName, TEXT("EmitterUpdate"), ModuleSpawnRate, AssemblyErr)) return nullptr;

		// ParticleUpdate: ParticleState, SolveForces, Color (NOT ScaleColor!), ScaleSpriteSize
		if (!AddNativeChainModule(SysPath, ConfigColorControl.EmitterInstanceName, TEXT("ParticleUpdate"), ModuleParticleState, AssemblyErr)) return nullptr;
		if (!AddNativeChainModule(SysPath, ConfigColorControl.EmitterInstanceName, TEXT("ParticleUpdate"), ModuleSolveForces, AssemblyErr)) return nullptr;
		if (!AddNativeChainModule(SysPath, ConfigColorControl.EmitterInstanceName, TEXT("ParticleUpdate"), ModuleColor, AssemblyErr)) return nullptr;
		if (!AddNativeChainModule(SysPath, ConfigColorControl.EmitterInstanceName, TEXT("ParticleUpdate"), ModuleScaleSpriteSize, AssemblyErr)) return nullptr;
		// Insert forces before SolveForcesAndVelocity
		if (!AddNativeChainModuleAtIndex(SysPath, ConfigColorControl.EmitterInstanceName, TEXT("ParticleUpdate"), ModuleGravityForce, 1, AssemblyErr)) return nullptr;
		if (!AddNativeChainModuleAtIndex(SysPath, ConfigColorControl.EmitterInstanceName, TEXT("ParticleUpdate"), ModuleDrag, 2, AssemblyErr)) return nullptr;

		// ParticleSpawn
		if (!AddNativeChainModule(SysPath, ConfigColorControl.EmitterInstanceName, TEXT("ParticleSpawn"), ModuleInitializeParticle, AssemblyErr)) return nullptr;
		if (!AddNativeChainModule(SysPath, ConfigColorControl.EmitterInstanceName, TEXT("ParticleSpawn"), ModuleShapeLocation, AssemblyErr)) return nullptr;
		if (!AddNativeChainModule(SysPath, ConfigColorControl.EmitterInstanceName, TEXT("ParticleSpawn"), ModuleAddVelocity, AssemblyErr)) return nullptr;

		if (!AddSpriteRenderer(SysPath, ConfigColorControl.EmitterInstanceName, AssemblyErr)) return nullptr;

		FVFXForgeNiagaraInspection::FModuleInputQuery Query;
		Query.AssetPath = SysPath;
		Query.EmitterName = ConfigColorControl.EmitterInstanceName;
		Query.MaxModules = 64;
		Query.MaxInputsPerModule = 128;
		TSharedPtr<FJsonObject> InitialInspection;
		if (!TestTrue(TEXT("ColorControl ReadModuleInputs initial succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, InitialInspection)))
		{
			return nullptr;
		}

		FInspectedInput InCheck;
		FString AuthorErr;

		auto RequireInitialAuthor = [&](const TCHAR* ModName, const TCHAR* PinDisplay, const TCHAR* Type, const TSharedPtr<FJsonValue>& Val) -> bool
		{
			if (!TestTrue(*FString::Printf(TEXT("ColorControl initial pin found: %s.%s"), ModName, PinDisplay),
					FindModuleInput(InitialInspection, ConfigColorControl.EmitterInstanceName, TEXT("ParticleSpawn"), ModName, PinDisplay, InCheck)))
			{
				return false;
			}
			if (!TestTrue(*FString::Printf(TEXT("ColorControl initial author succeeds: %s.%s"), ModName, PinDisplay),
					AuthorModuleInput(SysPath, ConfigColorControl.EmitterInstanceName, TEXT("ParticleSpawn"), ModName, InCheck.Name, Type, Val, AuthorErr)))
			{
				AddError(FString::Printf(TEXT("ColorControl initial author error for %s.%s: %s"), ModName, PinDisplay, *AuthorErr));
				return false;
			}
			return true;
		};

		if (!RequireInitialAuthor(TEXT("InitializeParticle"), TEXT("Lifetime Mode"), TEXT("enum"), MakeShared<FJsonValueString>(TEXT("Direct Set")))) return nullptr;
		if (!RequireInitialAuthor(TEXT("InitializeParticle"), TEXT("Color Mode"), TEXT("enum"), MakeShared<FJsonValueString>(TEXT("Direct Set")))) return nullptr;
		if (!RequireInitialAuthor(TEXT("InitializeParticle"), TEXT("Sprite Size Mode"), TEXT("enum"), MakeShared<FJsonValueString>(TEXT("Uniform")))) return nullptr;
		if (!RequireInitialAuthor(TEXT("ShapeLocation"), TEXT("Shape Primitive"), TEXT("enum"), MakeShared<FJsonValueString>(TEXT("Torus")))) return nullptr;

		if (!TestTrue(TEXT("ColorControl initial pin found: GravityForce.Coordinate Space"),
				FindModuleInput(InitialInspection, ConfigColorControl.EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("GravityForce"), TEXT("Coordinate Space"), InCheck)) ||
			!TestTrue(TEXT("ColorControl initial author succeeds: GravityForce.Coordinate Space"),
				AuthorModuleInput(SysPath, ConfigColorControl.EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("GravityForce"), InCheck.Name, TEXT("enum"), MakeShared<FJsonValueString>(TEXT("World")), AuthorErr)))
		{
			AddError(FString::Printf(TEXT("ColorControl GravityForce Coordinate Space error: %s"), *AuthorErr));
			return nullptr;
		}

		if (!TestTrue(TEXT("ColorControl initial pin found: ScaleSpriteSize.Scale Sprite Size Mode"),
				FindModuleInput(InitialInspection, ConfigColorControl.EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("ScaleSpriteSize"), TEXT("Scale Sprite Size Mode"), InCheck)) ||
			!TestTrue(TEXT("ColorControl initial author succeeds: ScaleSpriteSize.Scale Sprite Size Mode"),
				AuthorModuleInput(SysPath, ConfigColorControl.EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("ScaleSpriteSize"), InCheck.Name, TEXT("enum"), MakeShared<FJsonValueString>(TEXT("Non-Uniform")), AuthorErr)))
		{
			AddError(FString::Printf(TEXT("ColorControl ScaleSpriteSize Mode error: %s"), *AuthorErr));
			return nullptr;
		}

		TSharedPtr<FJsonObject> PostSwitchInspection;
		if (!TestTrue(TEXT("ColorControl ReadModuleInputs post-switch succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, PostSwitchInspection)))
		{
			return nullptr;
		}

		if (!TestTrue(TEXT("ColorControl pin found: EmitterUpdate.SpawnRate"),
				FindModuleInput(PostSwitchInspection, ConfigColorControl.EmitterInstanceName, TEXT("EmitterUpdate"), TEXT("SpawnRate"), TEXT("SpawnRate"), InCheck)) ||
			!TestTrue(TEXT("ColorControl author succeeds: EmitterUpdate.SpawnRate"),
				AuthorModuleInput(SysPath, ConfigColorControl.EmitterInstanceName, TEXT("EmitterUpdate"), TEXT("SpawnRate"), InCheck.Name, TEXT("float"), MakeShared<FJsonValueNumber>(ConfigColorControl.SpawnRate), AuthorErr)))
		{
			AddError(FString::Printf(TEXT("ColorControl SpawnRate error: %s"), *AuthorErr));
			return nullptr;
		}

		if (!TestTrue(TEXT("ColorControl pin found: ParticleSpawn.Lifetime"),
				FindModuleInput(PostSwitchInspection, ConfigColorControl.EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime"), InCheck)) ||
			!TestTrue(TEXT("ColorControl author succeeds: ParticleSpawn.Lifetime"),
				AuthorModuleInput(SysPath, ConfigColorControl.EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), InCheck.Name, TEXT("float"), MakeShared<FJsonValueNumber>(ConfigColorControl.Lifetime), AuthorErr)))
		{
			AddError(FString::Printf(TEXT("ColorControl Lifetime error: %s"), *AuthorErr));
			return nullptr;
		}

		TSharedRef<FJsonObject> ColObj = MakeShared<FJsonObject>();
		ColObj->SetNumberField(TEXT("r"), ConfigColorControl.AuthoredColor.R);
		ColObj->SetNumberField(TEXT("g"), ConfigColorControl.AuthoredColor.G);
		ColObj->SetNumberField(TEXT("b"), ConfigColorControl.AuthoredColor.B);
		ColObj->SetNumberField(TEXT("a"), ConfigColorControl.AuthoredColor.A);
		if (!TestTrue(TEXT("ColorControl pin found: ParticleSpawn.Color"),
				FindModuleInput(PostSwitchInspection, ConfigColorControl.EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Color"), InCheck)) ||
			!TestTrue(TEXT("ColorControl author succeeds: ParticleSpawn.Color"),
				AuthorModuleInput(SysPath, ConfigColorControl.EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), InCheck.Name, TEXT("color"), MakeShared<FJsonValueObject>(ColObj), AuthorErr)))
		{
			AddError(FString::Printf(TEXT("ColorControl Color error: %s"), *AuthorErr));
			return nullptr;
		}

		bool bSpriteSizeFound = false;
		if (FindModuleInput(PostSwitchInspection, ConfigColorControl.EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Uniform Sprite Size"), InCheck))
		{
			bSpriteSizeFound = true;
			if (!TestTrue(TEXT("ColorControl author succeeds: Uniform Sprite Size"),
					AuthorModuleInput(SysPath, ConfigColorControl.EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), InCheck.Name, TEXT("float"), MakeShared<FJsonValueNumber>(ConfigColorControl.AuthoredSpriteSize), AuthorErr)))
			{
				AddError(FString::Printf(TEXT("ColorControl Uniform Sprite Size error: %s"), *AuthorErr));
				return nullptr;
			}
		}
		else if (FindModuleInput(PostSwitchInspection, ConfigColorControl.EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Sprite Size"), InCheck))
		{
			bSpriteSizeFound = true;
			TSharedRef<FJsonObject> SzObj = MakeShared<FJsonObject>();
			SzObj->SetNumberField(TEXT("x"), ConfigColorControl.AuthoredSpriteSize);
			SzObj->SetNumberField(TEXT("y"), ConfigColorControl.AuthoredSpriteSize);
			if (!TestTrue(TEXT("ColorControl author succeeds: Sprite Size vec2"),
					AuthorModuleInput(SysPath, ConfigColorControl.EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), InCheck.Name, TEXT("vec2"), MakeShared<FJsonValueObject>(SzObj), AuthorErr)))
			{
				AddError(FString::Printf(TEXT("ColorControl Sprite Size vec2 error: %s"), *AuthorErr));
				return nullptr;
			}
		}
		if (!TestTrue(TEXT("ColorControl Sprite Size pin found (Uniform or vec2)"), bSpriteSizeFound))
		{
			return nullptr;
		}

		TSharedRef<FJsonObject> VelObj = MakeShared<FJsonObject>();
		VelObj->SetNumberField(TEXT("x"), 0.0);
		VelObj->SetNumberField(TEXT("y"), 0.0);
		VelObj->SetNumberField(TEXT("z"), ConfigColorControl.InitialVz);
		if (!TestTrue(TEXT("ColorControl pin found: ParticleSpawn.Velocity"),
				FindModuleInput(PostSwitchInspection, ConfigColorControl.EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("AddVelocity"), TEXT("Velocity"), InCheck)) ||
			!TestTrue(TEXT("ColorControl author succeeds: ParticleSpawn.Velocity"),
				AuthorModuleInput(SysPath, ConfigColorControl.EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("AddVelocity"), InCheck.Name, TEXT("vec3"), MakeShared<FJsonValueObject>(VelObj), AuthorErr)))
		{
			AddError(FString::Printf(TEXT("ColorControl Velocity error: %s"), *AuthorErr));
			return nullptr;
		}

		TSharedRef<FJsonObject> GravObj = MakeShared<FJsonObject>();
		GravObj->SetNumberField(TEXT("x"), 0.0);
		GravObj->SetNumberField(TEXT("y"), 0.0);
		GravObj->SetNumberField(TEXT("z"), ConfigColorControl.GravityZ);
		if (!TestTrue(TEXT("ColorControl pin found: ParticleUpdate.Gravity"),
				FindModuleInput(PostSwitchInspection, ConfigColorControl.EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("GravityForce"), TEXT("Gravity"), InCheck)) ||
			!TestTrue(TEXT("ColorControl author succeeds: ParticleUpdate.Gravity"),
				AuthorModuleInput(SysPath, ConfigColorControl.EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("GravityForce"), InCheck.Name, TEXT("vec3"), MakeShared<FJsonValueObject>(GravObj), AuthorErr)))
		{
			AddError(FString::Printf(TEXT("ColorControl Gravity error: %s"), *AuthorErr));
			return nullptr;
		}

		if (!TestTrue(TEXT("ColorControl pin found: ParticleUpdate.Drag"),
				FindModuleInput(PostSwitchInspection, ConfigColorControl.EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("Drag"), TEXT("Drag"), InCheck)) ||
			!TestTrue(TEXT("ColorControl author succeeds: ParticleUpdate.Drag"),
				AuthorModuleInput(SysPath, ConfigColorControl.EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("Drag"), InCheck.Name, TEXT("float"), MakeShared<FJsonValueNumber>(ConfigColorControl.DragVal), AuthorErr)))
		{
			AddError(FString::Printf(TEXT("ColorControl Drag error: %s"), *AuthorErr));
			return nullptr;
		}

		// Author Color module at index 4: Color = (1.0, 0.2, 0.1, 1.0)
		TSharedRef<FJsonObject> C4Obj = MakeShared<FJsonObject>();
		C4Obj->SetNumberField(TEXT("r"), 1.0);
		C4Obj->SetNumberField(TEXT("g"), 0.2);
		C4Obj->SetNumberField(TEXT("b"), 0.1);
		C4Obj->SetNumberField(TEXT("a"), 1.0);
		if (!TestTrue(TEXT("ColorControl pin found: ParticleUpdate.Color"),
				FindModuleInput(PostSwitchInspection, ConfigColorControl.EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("Color"), TEXT("Color"), InCheck)) ||
			!TestTrue(TEXT("ColorControl Author Color (1.0, 0.2, 0.1, 1.0) succeeds"),
				AuthorModuleInput(SysPath, ConfigColorControl.EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("Color"), InCheck.Name, TEXT("color"), MakeShared<FJsonValueObject>(C4Obj), AuthorErr)))
		{
			AddError(FString::Printf(TEXT("ColorControl Color input error: %s"), *AuthorErr));
			return nullptr;
		}

		TSharedRef<FJsonObject> ScSzObj = MakeShared<FJsonObject>();
		ScSzObj->SetNumberField(TEXT("x"), 1.0);
		ScSzObj->SetNumberField(TEXT("y"), 1.0);
		if (!TestTrue(TEXT("ColorControl pin found: ParticleUpdate.ScaleSpriteSize.Scale Factor"),
				FindModuleInput(PostSwitchInspection, ConfigColorControl.EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("ScaleSpriteSize"), TEXT("Scale Factor"), InCheck)) ||
			!TestTrue(TEXT("ColorControl author succeeds: ParticleUpdate.ScaleSpriteSize.Scale Factor"),
				AuthorModuleInput(SysPath, ConfigColorControl.EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("ScaleSpriteSize"), InCheck.Name, TEXT("vec2"), MakeShared<FJsonValueObject>(ScSzObj), AuthorErr)))
		{
			AddError(FString::Printf(TEXT("ColorControl Scale Factor error: %s"), *AuthorErr));
			return nullptr;
		}

		return System;
	};

	UNiagaraSystem* SystemColorControl = BuildColorControlSystem();
	if (!TestNotNull(TEXT("SystemColorControl built successfully"), SystemColorControl))
	{
		return false;
	}

	if (!VerifyStackOrderAndEnabled(SystemColorControl, ModuleColor, TEXT("ColorControl-PreFlush"))) return false;
	if (!FlushAndVerifyReadiness(SystemColorControl, TEXT("ColorControl-PreSim"))) return false;
	if (!VerifyStackOrderAndEnabled(SystemColorControl, ModuleColor, TEXT("ColorControl-PostFlush"))) return false;

	// Fresh readback of Color on Color module after flush
	const FString ColorControlSysPath = Fixture.ScratchFolder / ConfigColorControl.SystemAssetName + TEXT(".") + ConfigColorControl.SystemAssetName;
	FVFXForgeNiagaraInspection::FModuleInputQuery ControlPostFlushQuery;
	ControlPostFlushQuery.AssetPath = ColorControlSysPath;
	ControlPostFlushQuery.EmitterName = ConfigColorControl.EmitterInstanceName;
	ControlPostFlushQuery.MaxModules = 64;
	ControlPostFlushQuery.MaxInputsPerModule = 128;
	TSharedPtr<FJsonObject> ControlPostFlushInspection;
	if (!TestTrue(TEXT("ColorControl ReadModuleInputs post-flush succeeds"),
			FVFXForgeNiagaraInspection::ReadModuleInputs(ControlPostFlushQuery, ControlPostFlushInspection)))
	{
		return false;
	}
	FInspectedInput ControlPostFlushColorInput;
	if (!TestTrue(TEXT("ColorControl Color input found post-flush"),
			FindModuleInput(ControlPostFlushInspection, ConfigColorControl.EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("Color"), TEXT("Color"), ControlPostFlushColorInput)))
	{
		return false;
	}
	TestEqual(TEXT("ColorControl post-flush Color write_type is color"), ControlPostFlushColorInput.WriteType, FString(TEXT("color")));
	const TSharedPtr<FJsonObject>* CtrlColObj = nullptr;
	double CtrlCr = 0.0, CtrlCg = 0.0, CtrlCb = 0.0, CtrlCa = 0.0;
	if (!TestTrue(TEXT("ColorControl post-flush Color value is valid JsonObject"),
			ControlPostFlushColorInput.Value.IsValid() && ControlPostFlushColorInput.Value->TryGetObject(CtrlColObj) && CtrlColObj != nullptr)
		|| !TestTrue(TEXT("ColorControl post-flush Color r is 1.0"), (*CtrlColObj)->TryGetNumberField(TEXT("r"), CtrlCr) && FMath::IsNearlyEqual(CtrlCr, 1.0, 1e-4))
		|| !TestTrue(TEXT("ColorControl post-flush Color g is 0.2"), (*CtrlColObj)->TryGetNumberField(TEXT("g"), CtrlCg) && FMath::IsNearlyEqual(CtrlCg, 0.2, 1e-4))
		|| !TestTrue(TEXT("ColorControl post-flush Color b is 0.1"), (*CtrlColObj)->TryGetNumberField(TEXT("b"), CtrlCb) && FMath::IsNearlyEqual(CtrlCb, 0.1, 1e-4))
		|| !TestTrue(TEXT("ColorControl post-flush Color a is 1.0"), (*CtrlColObj)->TryGetNumberField(TEXT("a"), CtrlCa) && FMath::IsNearlyEqual(CtrlCa, 1.0, 1e-4)))
	{
		AddError(FString::Printf(TEXT("ColorControl post-flush Color mismatch: r=%.2f, g=%.2f, b=%.2f, a=%.2f"), CtrlCr, CtrlCg, CtrlCb, CtrlCa));
		return false;
	}

	FSimResult ResultColorControl;
	if (!RunPhaseSim(SystemColorControl, TEXT("ColorControl"), ResultColorControl)) return false;
	if (!VerifyFiniteSamples(ResultColorControl, TEXT("ColorControl"))) return false;

	TestEqual(TEXT("ColorControl particle count is 72"), ResultColorControl.ParticleCount, 72);
	for (int32 i = 0; i < ResultColorControl.Particles.Num(); ++i)
	{
		const FSimParticleSample& P = ResultColorControl.Particles[i];
		if (!TestTrue(*FString::Printf(TEXT("ColorControl particle %d Color matches (1.0, 0.2, 0.1, 1.0)"), i),
			FMath::IsNearlyEqual(P.Color.R, 1.0f, 1e-4f)
			&& FMath::IsNearlyEqual(P.Color.G, 0.2f, 1e-4f)
			&& FMath::IsNearlyEqual(P.Color.B, 0.1f, 1e-4f)
			&& FMath::IsNearlyEqual(P.Color.A, 1.0f, 1e-4f)))
		{
			break;
		}
	}
	AddInfo(FString::Printf(TEXT("ColorControl sim: count=%d, mean Vz=%.4f, mean speed=%.4f"),
		ResultColorControl.ParticleCount, ResultColorControl.MeanVz, ResultColorControl.MeanSpeed));

	// 2. Build Target System with ScaleColor at index 4 (G = -980.0, D = 0.0, Vz = 250.0, Seed = 12345, Rate = 75.0, Lifetime = 3.5)
	FSimSystemConfig ConfigTarget;
	ConfigTarget.SystemAssetName = TEXT("NS_NativeChainReplaceTarget");
	ConfigTarget.EmitterAssetName = TEXT("NE_NativeChainReplaceTarget");
	ConfigTarget.EmitterInstanceName = EmitterName;
	ConfigTarget.GravityZ = -980.0;
	ConfigTarget.DragVal = 0.0;
	ConfigTarget.InitialVz = 250.0;
	ConfigTarget.SpawnRate = 75.0;
	ConfigTarget.Lifetime = 3.5;
	ConfigTarget.AuthoredColor = FLinearColor(0.5f, 0.75f, 1.0f, 1.0f);
	ConfigTarget.AuthoredSpriteSize = 24.0f;
	ConfigTarget.RandomSeed = 12345;

	UNiagaraSystem* SystemTarget = BuildNativeChainSimSystem(Fixture, ConfigTarget, *this);
	if (!TestNotNull(TEXT("Target system built successfully"), SystemTarget))
	{
		return false;
	}
	const FString SysPath = SystemTarget->GetPathName();

	// === STEP 1: PHASE 1 - BASELINE SIMULATION (ScaleColor at index 4) ===
	if (!VerifyStackOrderAndEnabled(SystemTarget, ModuleScaleColor, TEXT("Phase1-PreFlush"))) return false;
	if (!FlushAndVerifyReadiness(SystemTarget, TEXT("Phase1-Baseline"))) return false;
	if (!VerifyStackOrderAndEnabled(SystemTarget, ModuleScaleColor, TEXT("Phase1-PostFlush"))) return false;

	// Fresh readback of Scale RGB on ScaleColor module after flush
	FVFXForgeNiagaraInspection::FModuleInputQuery BasePostFlushQuery;
	BasePostFlushQuery.AssetPath = SysPath;
	BasePostFlushQuery.EmitterName = EmitterName;
	BasePostFlushQuery.MaxModules = 64;
	BasePostFlushQuery.MaxInputsPerModule = 128;
	TSharedPtr<FJsonObject> BasePostFlushInspection;
	if (!TestTrue(TEXT("Baseline ReadModuleInputs post-flush succeeds"),
			FVFXForgeNiagaraInspection::ReadModuleInputs(BasePostFlushQuery, BasePostFlushInspection)))
	{
		return false;
	}
	FInspectedInput BasePostFlushScaleRGBInput;
	if (!TestTrue(TEXT("Baseline Scale RGB input found post-flush"),
			FindModuleInput(BasePostFlushInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("ScaleColor"), TEXT("Scale RGB"), BasePostFlushScaleRGBInput)))
	{
		return false;
	}
	TestEqual(TEXT("Baseline post-flush Scale RGB write_type is vec3"), BasePostFlushScaleRGBInput.WriteType, FString(TEXT("vec3")));
	const TSharedPtr<FJsonObject>* BaseScColObj = nullptr;
	double BaseSx = 0.0, BaseSy = 0.0, BaseSz = 0.0;
	if (!TestTrue(TEXT("Baseline post-flush Scale RGB value is valid JsonObject"),
			BasePostFlushScaleRGBInput.Value.IsValid() && BasePostFlushScaleRGBInput.Value->TryGetObject(BaseScColObj) && BaseScColObj != nullptr)
		|| !TestTrue(TEXT("Baseline post-flush Scale RGB x is 1.0"), (*BaseScColObj)->TryGetNumberField(TEXT("x"), BaseSx) && FMath::IsNearlyEqual(BaseSx, 1.0, 1e-4))
		|| !TestTrue(TEXT("Baseline post-flush Scale RGB y is 1.0"), (*BaseScColObj)->TryGetNumberField(TEXT("y"), BaseSy) && FMath::IsNearlyEqual(BaseSy, 1.0, 1e-4))
		|| !TestTrue(TEXT("Baseline post-flush Scale RGB z is 1.0"), (*BaseScColObj)->TryGetNumberField(TEXT("z"), BaseSz) && FMath::IsNearlyEqual(BaseSz, 1.0, 1e-4)))
	{
		AddError(FString::Printf(TEXT("Baseline post-flush Scale RGB mismatch: x=%.2f, y=%.2f, z=%.2f"), BaseSx, BaseSy, BaseSz));
		return false;
	}

	FSimResult ResultBaseline;
	if (!RunPhaseSim(SystemTarget, TEXT("Phase1-Baseline"), ResultBaseline)) return false;
	if (!VerifyFiniteSamples(ResultBaseline, TEXT("Phase1-Baseline"))) return false;
	AddInfo(FString::Printf(TEXT("Phase 1 Baseline sim: count=%d, mean Vz=%.4f, mean speed=%.4f"),
		ResultBaseline.ParticleCount, ResultBaseline.MeanVz, ResultBaseline.MeanSpeed));

	TestEqual(TEXT("Baseline count equals ColorControl count (72)"), ResultBaseline.ParticleCount, ResultColorControl.ParticleCount);
	for (int32 i = 0; i < ResultBaseline.Particles.Num(); ++i)
	{
		const FSimParticleSample& P = ResultBaseline.Particles[i];
		if (!TestTrue(*FString::Printf(TEXT("Baseline particle %d Color matches authored (0.5, 0.75, 1.0, 1.0)"), i),
			FMath::IsNearlyEqual(P.Color.R, 0.5f, 1e-4f)
			&& FMath::IsNearlyEqual(P.Color.G, 0.75f, 1e-4f)
			&& FMath::IsNearlyEqual(P.Color.B, 1.0f, 1e-4f)
			&& FMath::IsNearlyEqual(P.Color.A, 1.0f, 1e-4f)))
		{
			break;
		}
	}

	// === STEP 2: PHASE 2 - REPLACE MODULE (ScaleColor -> Color at index 4) ===
	// Precondition assertion: index 4 must strictly be ScaleColor
	TArray<UNiagaraNodeFunctionCall*> PreReplaceMods = Fixture.ReadStageModulesForSystem(
		SystemTarget, EmitterName, ENiagaraScriptUsage::ParticleUpdateScript);
	if (!TestEqual(TEXT("Pre-replace ParticleUpdate module count is 6"), PreReplaceMods.Num(), 6)
		|| !TestEqual(TEXT("Pre-replace index 4 is ScaleColor"), GetModuleScriptPath(*PreReplaceMods[4]), FString(ModuleScaleColor)))
	{
		return false;
	}

	// Call ReplaceModule
	TSharedRef<FJsonObject> ReplaceReq = MakeShared<FJsonObject>();
	ReplaceReq->SetStringField(TEXT("asset_path"), SysPath);
	ReplaceReq->SetStringField(TEXT("emitter_name"), EmitterName);
	ReplaceReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	ReplaceReq->SetNumberField(TEXT("module_index"), 4);
	ReplaceReq->SetStringField(TEXT("expected_module_script_path"), ModuleScaleColor);
	ReplaceReq->SetStringField(TEXT("new_module_script_path"), ModuleColor);
	ReplaceReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> ReplaceRes;
	const bool bReplaceCall = FVFXForgeNiagaraStructureOperations::ReplaceModule(ReplaceReq, ReplaceRes);
	if (!TestTrue(*FString::Printf(TEXT("ReplaceModule ScaleColor -> Color succeeds: %s"), *ErrorCode(ReplaceRes)), bReplaceCall)
		|| !TestTrue(TEXT("ReplaceModule reports success"), Succeeded(ReplaceRes)))
	{
		return false;
	}

	// Immediate stack verification
	if (!VerifyStackOrderAndEnabled(SystemTarget, ModuleColor, TEXT("Phase2-PreFlush"))) return false;

	// Query declared inputs on replaced module
	FVFXForgeNiagaraInspection::FModuleInputQuery ReplacedInputQuery;
	ReplacedInputQuery.AssetPath = SysPath;
	ReplacedInputQuery.EmitterName = EmitterName;
	ReplacedInputQuery.MaxModules = 64;
	ReplacedInputQuery.MaxInputsPerModule = 128;
	TSharedPtr<FJsonObject> ReplacedInspection;
	if (!TestTrue(TEXT("ReadModuleInputs after ReplaceModule succeeds"),
			FVFXForgeNiagaraInspection::ReadModuleInputs(ReplacedInputQuery, ReplacedInspection)))
	{
		return false;
	}

	FInspectedInput ReplacedColorInput;
	if (!TestTrue(TEXT("Color input found on replaced Color module"),
			FindModuleInput(ReplacedInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("Color"), TEXT("Color"), ReplacedColorInput)))
	{
		return false;
	}
	TestEqual(TEXT("Replaced Color input write_type is color"), ReplacedColorInput.WriteType, FString(TEXT("color")));

	// Explicitly author Color = (1.0, 0.2, 0.1, 1.0)
	TSharedRef<FJsonObject> ReplaceColorValObj = MakeShared<FJsonObject>();
	ReplaceColorValObj->SetNumberField(TEXT("r"), 1.0);
	ReplaceColorValObj->SetNumberField(TEXT("g"), 0.2);
	ReplaceColorValObj->SetNumberField(TEXT("b"), 0.1);
	ReplaceColorValObj->SetNumberField(TEXT("a"), 1.0);
	FString AuthorColorErr;
	if (!TestTrue(TEXT("Author Color (1.0, 0.2, 0.1, 1.0) on replaced module succeeds"),
			AuthorModuleInput(SysPath, EmitterName, TEXT("ParticleUpdate"), TEXT("Color"),
				ReplacedColorInput.Name, TEXT("color"), MakeShared<FJsonValueObject>(ReplaceColorValObj), AuthorColorErr)))
	{
		AddError(FString::Printf(TEXT("Author Color error: %s"), *AuthorColorErr));
		return false;
	}

	// Post-mutation load-flush & readiness audit (FORGE-NATIVE-LOAD-COMPILE-01 contract)
	if (!FlushAndVerifyReadiness(SystemTarget, TEXT("Phase2-PostReplaceFlush"))) return false;

	// Post-flush stack verification
	if (!VerifyStackOrderAndEnabled(SystemTarget, ModuleColor, TEXT("Phase2-PostFlush"))) return false;

	// Authoritative public readback of Color AFTER flush and BEFORE component creation
	FVFXForgeNiagaraInspection::FModuleInputQuery PostReplaceFlushQuery;
	PostReplaceFlushQuery.AssetPath = SysPath;
	PostReplaceFlushQuery.EmitterName = EmitterName;
	PostReplaceFlushQuery.MaxModules = 64;
	PostReplaceFlushQuery.MaxInputsPerModule = 128;
	TSharedPtr<FJsonObject> PostReplaceFlushInspection;
	if (!TestTrue(TEXT("ReadModuleInputs after Phase 2 post-replace flush succeeds"),
			FVFXForgeNiagaraInspection::ReadModuleInputs(PostReplaceFlushQuery, PostReplaceFlushInspection)))
	{
		return false;
	}

	FInspectedInput PostFlushColorInput;
	if (!TestTrue(TEXT("Color input found on Color module after flush"),
			FindModuleInput(PostReplaceFlushInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("Color"), TEXT("Color"), PostFlushColorInput)))
	{
		return false;
	}
	TestEqual(TEXT("Post-flush Color write_type is color"), PostFlushColorInput.WriteType, FString(TEXT("color")));
	TestEqual(TEXT("Post-flush Color source is rapid_iteration"), PostFlushColorInput.Source, FString(TEXT("rapid_iteration")));
	const TSharedPtr<FJsonObject>* PostColObj = nullptr;
	double PostCr = 0.0, PostCg = 0.0, PostCb = 0.0, PostCa = 0.0;
	if (!TestTrue(TEXT("Post-flush Color value is valid JsonObject"),
			PostFlushColorInput.Value.IsValid() && PostFlushColorInput.Value->TryGetObject(PostColObj) && PostColObj != nullptr)
		|| !TestTrue(TEXT("Post-flush Color r field is 1.0"), (*PostColObj)->TryGetNumberField(TEXT("r"), PostCr) && FMath::IsNearlyEqual(PostCr, 1.0, 1e-4))
		|| !TestTrue(TEXT("Post-flush Color g field is 0.2"), (*PostColObj)->TryGetNumberField(TEXT("g"), PostCg) && FMath::IsNearlyEqual(PostCg, 0.2, 1e-4))
		|| !TestTrue(TEXT("Post-flush Color b field is 0.1"), (*PostColObj)->TryGetNumberField(TEXT("b"), PostCb) && FMath::IsNearlyEqual(PostCb, 0.1, 1e-4))
		|| !TestTrue(TEXT("Post-flush Color a field is 1.0"), (*PostColObj)->TryGetNumberField(TEXT("a"), PostCa) && FMath::IsNearlyEqual(PostCa, 1.0, 1e-4)))
	{
		AddError(FString::Printf(TEXT("Post-flush Color value mismatch: r=%.2f, g=%.2f, b=%.2f, a=%.2f"), PostCr, PostCg, PostCb, PostCa));
		return false;
	}

	// Run Phase 2 simulation on FRESH component
	FSimResult ResultReplaced;
	if (!RunPhaseSim(SystemTarget, TEXT("Phase2-Replaced"), ResultReplaced)) return false;
	if (!VerifyFiniteSamples(ResultReplaced, TEXT("Phase2-Replaced"))) return false;
	AddInfo(FString::Printf(TEXT("Phase 2 Replaced sim: count=%d, mean Vz=%.4f, mean speed=%.4f"),
		ResultReplaced.ParticleCount, ResultReplaced.MeanVz, ResultReplaced.MeanSpeed));

	// Verification of Phase 2:
	// a. Particle counts match Baseline and ColorControl
	TestEqual(TEXT("Replaced count equals Baseline count (72)"), ResultReplaced.ParticleCount, ResultBaseline.ParticleCount);
	TestEqual(TEXT("Replaced count equals ColorControl count (72)"), ResultReplaced.ParticleCount, ResultColorControl.ParticleCount);

	// b. EVERY particle Color matches (1.0, 0.2, 0.1, 1.0)
	for (int32 i = 0; i < ResultReplaced.Particles.Num(); ++i)
	{
		const FSimParticleSample& P = ResultReplaced.Particles[i];
		TestTrue(*FString::Printf(TEXT("Replaced particle %d Color matches (1.0, 0.2, 0.1, 1.0)"), i),
			FMath::IsNearlyEqual(P.Color.R, 1.0f, 1e-4f)
			&& FMath::IsNearlyEqual(P.Color.G, 0.2f, 1e-4f)
			&& FMath::IsNearlyEqual(P.Color.B, 0.1f, 1e-4f)
			&& FMath::IsNearlyEqual(P.Color.A, 1.0f, 1e-4f));
	}

	// c. Kinematics-only comparison vs Baseline (positions, velocities, ages, lifetimes, sprite sizes identical)
	FString KinDiffReason;
	if (!TestTrue(TEXT("Replaced kinematics strictly matches Baseline"),
			CompareKinematicsMatch(ResultReplaced, ResultBaseline, 1e-3f, 1e-4f, KinDiffReason)))
	{
		AddError(FString::Printf(TEXT("Replaced vs Baseline kinematics mismatch: %s"), *KinDiffReason));
		return false;
	}

	// Report max deltas vs Baseline kinematics
	float MaxBasePosDiff = 0.0f;
	float MaxBaseVelDiff = 0.0f;
	float MaxBaseAgeDiff = 0.0f;
	for (int32 i = 0; i < ResultReplaced.Particles.Num(); ++i)
	{
		MaxBasePosDiff = FMath::Max(MaxBasePosDiff, FVector3f::Distance(ResultReplaced.Particles[i].Position, ResultBaseline.Particles[i].Position));
		MaxBaseVelDiff = FMath::Max(MaxBaseVelDiff, FVector3f::Distance(ResultReplaced.Particles[i].Velocity, ResultBaseline.Particles[i].Velocity));
		MaxBaseAgeDiff = FMath::Max(MaxBaseAgeDiff, FMath::Abs(ResultReplaced.Particles[i].Age - ResultBaseline.Particles[i].Age));
	}
	AddInfo(FString::Printf(TEXT("Replaced vs Baseline kinematics deltas: max Pos=%.6f cm, max Vel=%.6f cm/s, max Age=%.6f s"),
		MaxBasePosDiff, MaxBaseVelDiff, MaxBaseAgeDiff));

	// d. Full sample comparison vs independent ColorControl (including Color)
	FString ControlDiffReason;
	if (!TestTrue(TEXT("Replaced simulation strictly matches independent ColorControl"),
			CompareSamplesMatch(ResultReplaced, ResultColorControl, 1e-3f, 1e-4f, ControlDiffReason)))
	{
		AddError(FString::Printf(TEXT("Replaced vs ColorControl mismatch: %s"), *ControlDiffReason));
		return false;
	}

	// Report max deltas vs ColorControl
	float MaxControlPosDiff = 0.0f;
	float MaxControlVelDiff = 0.0f;
	float MaxControlAgeDiff = 0.0f;
	float MaxControlColDiff = 0.0f;
	for (int32 i = 0; i < ResultReplaced.Particles.Num(); ++i)
	{
		MaxControlPosDiff = FMath::Max(MaxControlPosDiff, FVector3f::Distance(ResultReplaced.Particles[i].Position, ResultColorControl.Particles[i].Position));
		MaxControlVelDiff = FMath::Max(MaxControlVelDiff, FVector3f::Distance(ResultReplaced.Particles[i].Velocity, ResultColorControl.Particles[i].Velocity));
		MaxControlAgeDiff = FMath::Max(MaxControlAgeDiff, FMath::Abs(ResultReplaced.Particles[i].Age - ResultColorControl.Particles[i].Age));
		const FLinearColor CDiff = ResultReplaced.Particles[i].Color - ResultColorControl.Particles[i].Color;
		MaxControlColDiff = FMath::Max(MaxControlColDiff, FMath::Max(FMath::Abs(CDiff.R), FMath::Max(FMath::Abs(CDiff.G), FMath::Max(FMath::Abs(CDiff.B), FMath::Abs(CDiff.A)))));
	}
	AddInfo(FString::Printf(TEXT("Replaced vs ColorControl deltas: max Pos=%.6f cm, max Vel=%.6f cm/s, max Age=%.6f s, max Col=%.6f"),
		MaxControlPosDiff, MaxControlVelDiff, MaxControlAgeDiff, MaxControlColDiff));

	// === STEP 3: PHASE 3 - REVERSE REPLACE (Color -> ScaleColor at index 4) ===
	// Precondition: index 4 must be Color
	TArray<UNiagaraNodeFunctionCall*> PreRestoreMods = Fixture.ReadStageModulesForSystem(
		SystemTarget, EmitterName, ENiagaraScriptUsage::ParticleUpdateScript);
	if (!TestEqual(TEXT("Pre-restore ParticleUpdate module count is 6"), PreRestoreMods.Num(), 6)
		|| !TestEqual(TEXT("Pre-restore index 4 is Color"), GetModuleScriptPath(*PreRestoreMods[4]), FString(ModuleColor)))
	{
		return false;
	}

	// Call ReplaceModule to restore ScaleColor
	TSharedRef<FJsonObject> RestoreReq = MakeShared<FJsonObject>();
	RestoreReq->SetStringField(TEXT("asset_path"), SysPath);
	RestoreReq->SetStringField(TEXT("emitter_name"), EmitterName);
	RestoreReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	RestoreReq->SetNumberField(TEXT("module_index"), 4);
	RestoreReq->SetStringField(TEXT("expected_module_script_path"), ModuleColor);
	RestoreReq->SetStringField(TEXT("new_module_script_path"), ModuleScaleColor);
	RestoreReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> RestoreRes;
	const bool bRestoreCall = FVFXForgeNiagaraStructureOperations::ReplaceModule(RestoreReq, RestoreRes);
	if (!TestTrue(*FString::Printf(TEXT("ReplaceModule Color -> ScaleColor succeeds: %s"), *ErrorCode(RestoreRes)), bRestoreCall)
		|| !TestTrue(TEXT("ReplaceModule reports success"), Succeeded(RestoreRes)))
	{
		return false;
	}

	// Verify stack restored to 6 modules with ScaleColor at index 4 before flush
	if (!VerifyStackOrderAndEnabled(SystemTarget, ModuleScaleColor, TEXT("Phase3-PreFlush"))) return false;

	// Query declared inputs on restored module
	FVFXForgeNiagaraInspection::FModuleInputQuery RestoreInputQuery;
	RestoreInputQuery.AssetPath = SysPath;
	RestoreInputQuery.EmitterName = EmitterName;
	RestoreInputQuery.MaxModules = 64;
	RestoreInputQuery.MaxInputsPerModule = 128;
	TSharedPtr<FJsonObject> RestoreInspection;
	if (!TestTrue(TEXT("ReadModuleInputs after reverse ReplaceModule succeeds"),
			FVFXForgeNiagaraInspection::ReadModuleInputs(RestoreInputQuery, RestoreInspection)))
	{
		return false;
	}

	FInspectedInput RestoredScaleRGBInput;
	if (!TestTrue(TEXT("Scale RGB input found on restored ScaleColor module"),
			FindModuleInput(RestoreInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("ScaleColor"), TEXT("Scale RGB"), RestoredScaleRGBInput)))
	{
		return false;
	}
	TestEqual(TEXT("Restored Scale RGB input write_type is vec3"), RestoredScaleRGBInput.WriteType, FString(TEXT("vec3")));

	// Explicitly author Scale RGB = (1.0, 1.0, 1.0)
	TSharedRef<FJsonObject> RestoreScColObj = MakeShared<FJsonObject>();
	RestoreScColObj->SetNumberField(TEXT("x"), 1.0);
	RestoreScColObj->SetNumberField(TEXT("y"), 1.0);
	RestoreScColObj->SetNumberField(TEXT("z"), 1.0);
	FString AuthorRestoreErr;
	if (!TestTrue(TEXT("Author Scale RGB (1, 1, 1) on restored module succeeds"),
			AuthorModuleInput(SysPath, EmitterName, TEXT("ParticleUpdate"), TEXT("ScaleColor"),
				RestoredScaleRGBInput.Name, TEXT("vec3"), MakeShared<FJsonValueObject>(RestoreScColObj), AuthorRestoreErr)))
	{
		AddError(FString::Printf(TEXT("Author Scale RGB error: %s"), *AuthorRestoreErr));
		return false;
	}

	// Post-mutation load-flush & readiness audit
	if (!FlushAndVerifyReadiness(SystemTarget, TEXT("Phase3-PostRestoreFlush"))) return false;

	// Verify whole stack order preserved post-flush
	if (!VerifyStackOrderAndEnabled(SystemTarget, ModuleScaleColor, TEXT("Phase3-PostFlush"))) return false;

	// Authoritative public readback of Scale RGB AFTER flush and BEFORE component creation
	FVFXForgeNiagaraInspection::FModuleInputQuery PostRestoreFlushQuery;
	PostRestoreFlushQuery.AssetPath = SysPath;
	PostRestoreFlushQuery.EmitterName = EmitterName;
	PostRestoreFlushQuery.MaxModules = 64;
	PostRestoreFlushQuery.MaxInputsPerModule = 128;
	TSharedPtr<FJsonObject> PostRestoreFlushInspection;
	if (!TestTrue(TEXT("ReadModuleInputs after Phase 3 post-restore flush succeeds"),
			FVFXForgeNiagaraInspection::ReadModuleInputs(PostRestoreFlushQuery, PostRestoreFlushInspection)))
	{
		return false;
	}

	FInspectedInput PostFlushScaleRGBInput;
	if (!TestTrue(TEXT("Scale RGB input found on ScaleColor module after flush"),
			FindModuleInput(PostRestoreFlushInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("ScaleColor"), TEXT("Scale RGB"), PostFlushScaleRGBInput)))
	{
		return false;
	}
	TestEqual(TEXT("Post-flush Scale RGB write_type is vec3"), PostFlushScaleRGBInput.WriteType, FString(TEXT("vec3")));
	TestEqual(TEXT("Post-flush Scale RGB source is rapid_iteration"), PostFlushScaleRGBInput.Source, FString(TEXT("rapid_iteration")));
	const TSharedPtr<FJsonObject>* PostScColObj = nullptr;
	double PostSx = 0.0, PostSy = 0.0, PostSz = 0.0;
	if (!TestTrue(TEXT("Post-flush Scale RGB value is valid JsonObject"),
			PostFlushScaleRGBInput.Value.IsValid() && PostFlushScaleRGBInput.Value->TryGetObject(PostScColObj) && PostScColObj != nullptr)
		|| !TestTrue(TEXT("Post-flush Scale RGB x field is 1.0"), (*PostScColObj)->TryGetNumberField(TEXT("x"), PostSx) && FMath::IsNearlyEqual(PostSx, 1.0, 1e-4))
		|| !TestTrue(TEXT("Post-flush Scale RGB y field is 1.0"), (*PostScColObj)->TryGetNumberField(TEXT("y"), PostSy) && FMath::IsNearlyEqual(PostSy, 1.0, 1e-4))
		|| !TestTrue(TEXT("Post-flush Scale RGB z field is 1.0"), (*PostScColObj)->TryGetNumberField(TEXT("z"), PostSz) && FMath::IsNearlyEqual(PostSz, 1.0, 1e-4)))
	{
		AddError(FString::Printf(TEXT("Post-flush Scale RGB value mismatch: x=%.2f, y=%.2f, z=%.2f"), PostSx, PostSy, PostSz));
		return false;
	}

	// Run Phase 3 simulation on FRESH component
	FSimResult ResultRestored;
	if (!RunPhaseSim(SystemTarget, TEXT("Phase3-Restored"), ResultRestored)) return false;
	if (!VerifyFiniteSamples(ResultRestored, TEXT("Phase3-Restored"))) return false;
	AddInfo(FString::Printf(TEXT("Phase 3 Restored sim: count=%d, mean Vz=%.4f, mean speed=%.4f"),
		ResultRestored.ParticleCount, ResultRestored.MeanVz, ResultRestored.MeanSpeed));

	// Verification of Phase 3:
	// a. Count matches Baseline
	TestEqual(TEXT("Restored count equals Baseline count (72)"), ResultRestored.ParticleCount, ResultBaseline.ParticleCount);

	// b. Strict per-particle comparison with Phase 1 Baseline (all attributes including Color match within tolerances)
	FString BaseDiffReason;
	if (!TestTrue(TEXT("Restored simulation strictly matches original Baseline"),
			CompareSamplesMatch(ResultRestored, ResultBaseline, 1e-3f, 1e-4f, BaseDiffReason)))
	{
		AddError(FString::Printf(TEXT("Restored vs Baseline mismatch: %s"), *BaseDiffReason));
		return false;
	}

	// c. EVERY particle Color matches authored (0.5, 0.75, 1.0, 1.0)
	for (int32 i = 0; i < ResultRestored.Particles.Num(); ++i)
	{
		const FSimParticleSample& P = ResultRestored.Particles[i];
		TestTrue(*FString::Printf(TEXT("Restored particle %d Color matches authored (0.5, 0.75, 1.0, 1.0)"), i),
			FMath::IsNearlyEqual(P.Color.R, 0.5f, 1e-4f)
			&& FMath::IsNearlyEqual(P.Color.G, 0.75f, 1e-4f)
			&& FMath::IsNearlyEqual(P.Color.B, 1.0f, 1e-4f)
			&& FMath::IsNearlyEqual(P.Color.A, 1.0f, 1e-4f));
	}

	// Report max deltas vs Baseline
	float MaxRestoredPosDiff = 0.0f;
	float MaxRestoredVelDiff = 0.0f;
	float MaxRestoredAgeDiff = 0.0f;
	float MaxRestoredColDiff = 0.0f;
	for (int32 i = 0; i < ResultRestored.Particles.Num(); ++i)
	{
		MaxRestoredPosDiff = FMath::Max(MaxRestoredPosDiff, FVector3f::Distance(ResultRestored.Particles[i].Position, ResultBaseline.Particles[i].Position));
		MaxRestoredVelDiff = FMath::Max(MaxRestoredVelDiff, FVector3f::Distance(ResultRestored.Particles[i].Velocity, ResultBaseline.Particles[i].Velocity));
		MaxRestoredAgeDiff = FMath::Max(MaxRestoredAgeDiff, FMath::Abs(ResultRestored.Particles[i].Age - ResultBaseline.Particles[i].Age));
		const FLinearColor CDiff = ResultRestored.Particles[i].Color - ResultBaseline.Particles[i].Color;
		MaxRestoredColDiff = FMath::Max(MaxRestoredColDiff, FMath::Max(FMath::Abs(CDiff.R), FMath::Max(FMath::Abs(CDiff.G), FMath::Max(FMath::Abs(CDiff.B), FMath::Abs(CDiff.A)))));
	}
	AddInfo(FString::Printf(TEXT("Restored vs Baseline deltas: max Pos=%.6f cm, max Vel=%.6f cm/s, max Age=%.6f s, max Col=%.6f"),
		MaxRestoredPosDiff, MaxRestoredVelDiff, MaxRestoredAgeDiff, MaxRestoredColDiff));

	AddInfo(FString::Printf(TEXT("[REPLACE_SIM_SUCCESS] 3-phase replacement simulation verified: Baseline count=%d Color=(0.5,0.75,1.0,1.0) -> Replaced count=%d Color=(1.0,0.2,0.1,1.0) (matches ColorControl within 1e-4 visual, 1e-3 pos/vel) -> Restored count=%d Color=(0.5,0.75,1.0,1.0) (matches Baseline within 1e-4 visual, 1e-3 pos/vel)."),
		ResultBaseline.ParticleCount,
		ResultReplaced.ParticleCount,
		ResultRestored.ParticleCount));

	return true;
}

// -------------------------------------------------------------------------------------------------
// Native Chain Move Simulation Test (FORGE-NATIVE-MOVE-RUNTIME-01)
// Proves genuine runtime VM execution order semantics via public MoveModule crossing adjacent
// Color and ScaleColor in ParticleUpdate without re-authoring inputs across mutations.
// Order A [Color, ScaleColor] multiplies: Particles.Color = (0.5, 0.1, 0.05, 1.0)
// Order B [ScaleColor, Color] overwrites: Particles.Color = (1.0, 0.2, 0.1, 1.0)
// -------------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNativeChainMoveSimTest,
	"VFXForge.Niagara.NativeChainMoveSimulation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNativeChainMoveSimTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeNiagaraNativeChainTest;

	FNativeChainFixture Fixture;
	const FString EmitterName = TEXT("CPUChain");

	FPreviewScene PreviewScene;
	UWorld* World = PreviewScene.GetWorld();
	if (!TestNotNull(TEXT("Preview world exists"), World)) return false;
	if (!World->FXSystem)
	{
		World->CreateFXSystem();
	}

	constexpr int32 SimTicks = 30;
	constexpr float SimDt = 1.0f / 30.0f;

	// Native lifecycle teardown helper: fresh component per phase, zero-dt world tick flush
	auto RunPhaseSim = [&](UNiagaraSystem* Sys, const TCHAR* PhaseLabel, FSimResult& OutResult) -> bool
	{
		UNiagaraComponent* PhaseComp = NewObject<UNiagaraComponent>(World);
		PhaseComp->SetAsset(Sys);
		PhaseComp->SetForceSolo(true);
		PhaseComp->bAutoActivate = false;
		PreviewScene.AddComponent(PhaseComp, FTransform::Identity);
		PhaseComp->Activate(/*bReset=*/true);

		const bool bSimOk = ExecuteSimAndCollectSamples(PhaseComp, SimTicks, SimDt, OutResult, *this);

		PhaseComp->DeactivateImmediate();
		PhaseComp->DestroyInstance();
		const bool bControllerInvalid = !PhaseComp->GetSystemInstanceController().IsValid();
		TestTrue(*FString::Printf(TEXT("[%s] SystemInstanceController released after DestroyInstance"), PhaseLabel), bControllerInvalid);
		PreviewScene.RemoveComponent(PhaseComp);
		if (!bControllerInvalid)
		{
			AddError(FString::Printf(TEXT("[%s] Component controller remained valid after DestroyInstance"), PhaseLabel));
			return false;
		}

		// Flush deferred world / Niagara deletion queue so retired component instance cleanly unbinds
		World->Tick(LEVELTICK_All, 0.0f);

		if (!TestTrue(*FString::Printf(TEXT("[%s] Sim executes successfully"), PhaseLabel), bSimOk))
		{
			return false;
		}
		if (!TestTrue(*FString::Printf(TEXT("[%s] Sim produced non-zero particles"), PhaseLabel), OutResult.ParticleCount > 0))
		{
			return false;
		}
		return true;
	};

	// Helper for post-mutation load-flush and readiness audit
	auto FlushAndVerifyReadiness = [&](UNiagaraSystem* TargetSys, const TCHAR* StepLabel) -> bool
	{
		if (!TestNotNull(*FString::Printf(TEXT("[%s] Target system is valid"), StepLabel), TargetSys))
		{
			return false;
		}
		{
			FNiagaraSystemUpdateContext UpdateCtx(TargetSys, true);
		}
		TargetSys->EnsureFullyLoaded();
		TargetSys->WaitForCompilationComplete(false, false);

		if (!TestFalse(*FString::Printf(TEXT("[%s] No outstanding CPU compilation requests"), StepLabel),
				TargetSys->HasOutstandingCompilationRequests(/*bIncludingGPUShaders=*/false)))
		{
			return false;
		}

		if (!TestTrue(*FString::Printf(TEXT("[%s] System IsReadyToRun returns true"), StepLabel),
				TargetSys->IsReadyToRun()))
		{
			return false;
		}

		UNiagaraScript* SysSpawn = TargetSys->GetSystemSpawnScript();
		UNiagaraScript* SysUpdate = TargetSys->GetSystemUpdateScript();
		if (!TestNotNull(*FString::Printf(TEXT("[%s] SysSpawn non-null"), StepLabel), SysSpawn) ||
			!TestNotNull(*FString::Printf(TEXT("[%s] SysUpdate non-null"), StepLabel), SysUpdate))
		{
			return false;
		}

		if (TargetSys->GetEmitterHandles().IsEmpty())
		{
			AddError(FString::Printf(TEXT("[%s] Emitter handles empty"), StepLabel));
			return false;
		}
		const FVersionedNiagaraEmitterData* EmitterData = TargetSys->GetEmitterHandles()[0].GetEmitterData();
		if (!TestNotNull(*FString::Printf(TEXT("[%s] EmitterData non-null"), StepLabel), EmitterData))
		{
			return false;
		}
		if (!TestEqual(*FString::Printf(TEXT("[%s] Emitter SimTarget is CPUSim"), StepLabel),
				EmitterData->SimTarget, ENiagaraSimTarget::CPUSim))
		{
			return false;
		}

		UNiagaraScript* PartSpawn = EmitterData->SpawnScriptProps.Script;
		UNiagaraScript* PartUpdate = EmitterData->UpdateScriptProps.Script;
		if (!TestNotNull(*FString::Printf(TEXT("[%s] PartSpawn non-null"), StepLabel), PartSpawn) ||
			!TestNotNull(*FString::Printf(TEXT("[%s] PartUpdate non-null"), StepLabel), PartUpdate))
		{
			return false;
		}

		UNiagaraScript* Scripts[4] = { SysSpawn, SysUpdate, PartSpawn, PartUpdate };
		const TCHAR* ScriptNames[4] = { TEXT("SystemSpawn"), TEXT("SystemUpdate"), TEXT("ParticleSpawn"), TEXT("ParticleUpdate") };
		for (int32 i = 0; i < 4; ++i)
		{
			const ENiagaraScriptCompileStatus Status = Scripts[i]->GetLastCompileStatus();
			if (!TestEqual(*FString::Printf(TEXT("[%s] %s status is NCS_UpToDate"), StepLabel, ScriptNames[i]),
					Status, ENiagaraScriptCompileStatus::NCS_UpToDate))
			{
				return false;
			}
			int32 Errors = 0, Warns = 0;
			for (const FNiagaraCompileEvent& Evt : Scripts[i]->GetVMExecutableData().LastCompileEvents)
			{
				if (Evt.Severity == FNiagaraCompileEventSeverity::Error) Errors++;
				if (Evt.Severity == FNiagaraCompileEventSeverity::Warning) Warns++;
			}
			if (!TestEqual(*FString::Printf(TEXT("[%s] %s 0 errors"), StepLabel, ScriptNames[i]), Errors, 0) ||
				!TestEqual(*FString::Printf(TEXT("[%s] %s 0 warnings"), StepLabel, ScriptNames[i]), Warns, 0))
			{
				return false;
			}
			if (!TestTrue(*FString::Printf(TEXT("[%s] %s VM executable data valid"), StepLabel, ScriptNames[i]),
					Scripts[i]->GetVMExecutableData().IsValid()))
			{
				return false;
			}
		}

		return true;
	};

	// Helper for verifying exact 7-module stack order and enabled status
	auto Verify7StackOrderAndEnabled = [&](UNiagaraSystem* TargetSys, const TCHAR* ExpectedMod4, const TCHAR* ExpectedMod5, const TCHAR* StepLabel) -> bool
	{
		const TCHAR* Expected7[] = {
			ModuleParticleState,
			ModuleGravityForce,
			ModuleDrag,
			ModuleSolveForces,
			ExpectedMod4,
			ExpectedMod5,
			ModuleScaleSpriteSize
		};
		const TArray<UNiagaraNodeFunctionCall*> Mods = Fixture.ReadStageModulesForSystem(
			TargetSys, EmitterName, ENiagaraScriptUsage::ParticleUpdateScript);
		if (!TestEqual(*FString::Printf(TEXT("[%s] ParticleUpdate has exactly 7 modules"), StepLabel), Mods.Num(), 7))
		{
			return false;
		}
		for (int32 Idx = 0; Idx < 7; ++Idx)
		{
			const FString Path = GetModuleScriptPath(*Mods[Idx]);
			if (!TestEqual(*FString::Printf(TEXT("[%s] Stack module %d matches expected %s"), StepLabel, Idx, Expected7[Idx]), Path, FString(Expected7[Idx])))
			{
				return false;
			}
			if (!TestTrue(*FString::Printf(TEXT("[%s] Stack module %d (%s) is enabled"), StepLabel, Idx, Expected7[Idx]), Mods[Idx]->IsNodeEnabled()))
			{
				return false;
			}
		}
		return true;
	};

	// Helper for validating all particle samples are finite and non-empty
	auto VerifyFiniteSamples = [&](const FSimResult& Res, const TCHAR* Label) -> bool
	{
		if (!TestTrue(*FString::Printf(TEXT("[%s] Sample count matches ParticleCount"), Label), Res.Particles.Num() == Res.ParticleCount && Res.ParticleCount > 0))
		{
			return false;
		}
		for (int32 i = 0; i < Res.Particles.Num(); ++i)
		{
			const FSimParticleSample& P = Res.Particles[i];
			if (!FMath::IsFinite(P.Position.X) || !FMath::IsFinite(P.Position.Y) || !FMath::IsFinite(P.Position.Z) ||
				!FMath::IsFinite(P.Velocity.X) || !FMath::IsFinite(P.Velocity.Y) || !FMath::IsFinite(P.Velocity.Z) ||
				!FMath::IsFinite(P.Age) || !FMath::IsFinite(P.Lifetime) ||
				!FMath::IsFinite(P.SpriteSize.X) || !FMath::IsFinite(P.SpriteSize.Y) ||
				!FMath::IsFinite(P.Color.R) || !FMath::IsFinite(P.Color.G) || !FMath::IsFinite(P.Color.B) || !FMath::IsFinite(P.Color.A))
			{
				AddError(FString::Printf(TEXT("[%s] Particle %d has non-finite attributes"), Label, i));
				return false;
			}
		}
		return true;
	};

	// Standard fixed kinematics baseline configuration
	FSimSystemConfig ConfigTarget;
	ConfigTarget.SystemAssetName = TEXT("NS_NativeChainMoveTarget");
	ConfigTarget.EmitterAssetName = TEXT("NE_NativeChainMoveTarget");
	ConfigTarget.EmitterInstanceName = EmitterName;
	ConfigTarget.GravityZ = -980.0;
	ConfigTarget.DragVal = 0.0;
	ConfigTarget.InitialVz = 250.0;
	ConfigTarget.SpawnRate = 75.0;
	ConfigTarget.Lifetime = 3.5;
	ConfigTarget.AuthoredColor = FLinearColor(0.5f, 0.75f, 1.0f, 1.0f);
	ConfigTarget.AuthoredSpriteSize = 24.0f;
	ConfigTarget.RandomSeed = 12345;

	// === TARGET PREPARATION: 6-module baseline + AddModule Color at target_index 4 ===
	UNiagaraSystem* TargetSys = BuildNativeChainSimSystem(Fixture, ConfigTarget, *this);
	if (!TestNotNull(TEXT("Target system built"), TargetSys)) return false;
	const FString TargetPath = TargetSys->GetPathName();

	// Insert Color module at index 4 (pushes ScaleColor to 5, ScaleSpriteSize to 6)
	TSharedRef<FJsonObject> AddColReq = MakeShared<FJsonObject>();
	AddColReq->SetStringField(TEXT("asset_path"), TargetPath);
	AddColReq->SetStringField(TEXT("emitter_name"), EmitterName);
	AddColReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	AddColReq->SetStringField(TEXT("module_script_path"), ModuleColor);
	AddColReq->SetNumberField(TEXT("target_index"), 4);
	AddColReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> AddColRes;
	const bool bAddColCall = FVFXForgeNiagaraStructureOperations::AddModule(AddColReq, AddColRes);
	if (!TestTrue(TEXT("AddModule Color at target_index 4 succeeds"), bAddColCall && Succeeded(AddColRes)))
	{
		return false;
	}

	// Verify target stack has exactly 7 modules: [..SolveForces, Color, ScaleColor, ScaleSpriteSize]
	if (!Verify7StackOrderAndEnabled(TargetSys, ModuleColor, ModuleScaleColor, TEXT("Target-PreAuthor"))) return false;

	// Record NodeGuid of the newly added Color module for identity tracking across MoveModule
	TArray<UNiagaraNodeFunctionCall*> TargetModsPreAuthor = Fixture.ReadStageModulesForSystem(
		TargetSys, EmitterName, ENiagaraScriptUsage::ParticleUpdateScript);
	const FGuid ColorNodeGuid = TargetModsPreAuthor[4]->NodeGuid;
	if (!TestTrue(TEXT("Color node has valid GUID"), ColorNodeGuid.IsValid())) return false;

	// Query declared inputs on target system
	FVFXForgeNiagaraInspection::FModuleInputQuery TargetInputQuery;
	TargetInputQuery.AssetPath = TargetPath;
	TargetInputQuery.EmitterName = EmitterName;
	TargetInputQuery.MaxModules = 64;
	TargetInputQuery.MaxInputsPerModule = 128;
	TSharedPtr<FJsonObject> TargetInspection;
	if (!TestTrue(TEXT("ReadModuleInputs on Target succeeds"),
			FVFXForgeNiagaraInspection::ReadModuleInputs(TargetInputQuery, TargetInspection)))
	{
		return false;
	}

	// Author Color input on Color module at index 4: (1.0, 0.2, 0.1, 1.0)
	FInspectedInput TargetColInput;
	if (!TestTrue(TEXT("Color input found on Color module"),
			FindModuleInput(TargetInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("Color"), TEXT("Color"), TargetColInput)))
	{
		return false;
	}
	TestEqual(TEXT("Target Color input write_type is color"), TargetColInput.WriteType, FString(TEXT("color")));

	TSharedRef<FJsonObject> ColValObj = MakeShared<FJsonObject>();
	ColValObj->SetNumberField(TEXT("r"), 1.0);
	ColValObj->SetNumberField(TEXT("g"), 0.2);
	ColValObj->SetNumberField(TEXT("b"), 0.1);
	ColValObj->SetNumberField(TEXT("a"), 1.0);
	FString AuthorColErr;
	if (!TestTrue(TEXT("Author Color (1, 0.2, 0.1, 1) succeeds"),
			AuthorModuleInput(TargetPath, EmitterName, TEXT("ParticleUpdate"), TEXT("Color"),
				TargetColInput.Name, TEXT("color"), MakeShared<FJsonValueObject>(ColValObj), AuthorColErr)))
	{
		AddError(FString::Printf(TEXT("Author Color error: %s"), *AuthorColErr));
		return false;
	}

	// Author Scale RGB on ScaleColor module at index 5: (0.5, 0.5, 0.5) (non-identity multiplier)
	FInspectedInput TargetScaleRGBInput;
	if (!TestTrue(TEXT("Scale RGB input found on ScaleColor module"),
			FindModuleInput(TargetInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("ScaleColor"), TEXT("Scale RGB"), TargetScaleRGBInput)))
	{
		return false;
	}
	TestEqual(TEXT("Target Scale RGB input write_type is vec3"), TargetScaleRGBInput.WriteType, FString(TEXT("vec3")));

	TSharedRef<FJsonObject> ScColObj = MakeShared<FJsonObject>();
	ScColObj->SetNumberField(TEXT("x"), 0.5);
	ScColObj->SetNumberField(TEXT("y"), 0.5);
	ScColObj->SetNumberField(TEXT("z"), 0.5);
	FString AuthorScColErr;
	if (!TestTrue(TEXT("Author Scale RGB (0.5, 0.5, 0.5) succeeds"),
			AuthorModuleInput(TargetPath, EmitterName, TEXT("ParticleUpdate"), TEXT("ScaleColor"),
				TargetScaleRGBInput.Name, TEXT("vec3"), MakeShared<FJsonValueObject>(ScColObj), AuthorScColErr)))
	{
		AddError(FString::Printf(TEXT("Author Scale RGB error: %s"), *AuthorScColErr));
		return false;
	}

	// Ensure Scale Alpha is 1.0 if explicitly exposed
	FInspectedInput TargetScaleAlphaInput;
	if (FindModuleInput(TargetInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("ScaleColor"), TEXT("Scale Alpha"), TargetScaleAlphaInput))
	{
		FString AuthorScAlphaErr;
		AuthorModuleInput(TargetPath, EmitterName, TEXT("ParticleUpdate"), TEXT("ScaleColor"),
			TargetScaleAlphaInput.Name, TEXT("float"), MakeShared<FJsonValueNumber>(1.0), AuthorScAlphaErr);
	}

	// Post-authoring load-flush & readiness audit for Target
	if (!FlushAndVerifyReadiness(TargetSys, TEXT("Target-Phase1Flush"))) return false;

	// Verify whole 7-stack order preserved post-flush: [..SolveForces, Color, ScaleColor, ScaleSpriteSize]
	if (!Verify7StackOrderAndEnabled(TargetSys, ModuleColor, ModuleScaleColor, TEXT("Target-Phase1PostFlush"))) return false;

	// Verify Color node identity preserved post-flush
	TArray<UNiagaraNodeFunctionCall*> TargetModsPostFlush = Fixture.ReadStageModulesForSystem(
		TargetSys, EmitterName, ENiagaraScriptUsage::ParticleUpdateScript);
	TestEqual(TEXT("Color node GUID preserved at index 4 post-flush"), TargetModsPostFlush[4]->NodeGuid, ColorNodeGuid);

	// Public readback of authored values on Target AFTER flush and BEFORE Phase 1 simulation
	FVFXForgeNiagaraInspection::FModuleInputQuery TargetPostFlushQuery;
	TargetPostFlushQuery.AssetPath = TargetPath;
	TargetPostFlushQuery.EmitterName = EmitterName;
	TargetPostFlushQuery.MaxModules = 64;
	TargetPostFlushQuery.MaxInputsPerModule = 128;
	TSharedPtr<FJsonObject> TargetPostFlushInspection;
	if (!TestTrue(TEXT("ReadModuleInputs after Phase 1 flush succeeds"),
			FVFXForgeNiagaraInspection::ReadModuleInputs(TargetPostFlushQuery, TargetPostFlushInspection)))
	{
		return false;
	}

	FInspectedInput PostFlushColInput;
	if (!TestTrue(TEXT("Color input found post-flush"),
			FindModuleInput(TargetPostFlushInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("Color"), TEXT("Color"), PostFlushColInput)))
	{
		return false;
	}
	TestEqual(TEXT("Post-flush Color write_type is color"), PostFlushColInput.WriteType, FString(TEXT("color")));
	TestEqual(TEXT("Post-flush Color source is rapid_iteration"), PostFlushColInput.Source, FString(TEXT("rapid_iteration")));
	const TSharedPtr<FJsonObject>* PostColObj = nullptr;
	double PostCr = 0.0, PostCg = 0.0, PostCb = 0.0, PostCa = 0.0;
	if (!TestTrue(TEXT("Post-flush Color value object valid"), PostFlushColInput.Value.IsValid() && PostFlushColInput.Value->TryGetObject(PostColObj) && PostColObj != nullptr)
		|| !TestTrue(TEXT("Post-flush Color r=1.0"), (*PostColObj)->TryGetNumberField(TEXT("r"), PostCr) && FMath::IsNearlyEqual(PostCr, 1.0, 1e-4))
		|| !TestTrue(TEXT("Post-flush Color g=0.2"), (*PostColObj)->TryGetNumberField(TEXT("g"), PostCg) && FMath::IsNearlyEqual(PostCg, 0.2, 1e-4))
		|| !TestTrue(TEXT("Post-flush Color b=0.1"), (*PostColObj)->TryGetNumberField(TEXT("b"), PostCb) && FMath::IsNearlyEqual(PostCb, 0.1, 1e-4))
		|| !TestTrue(TEXT("Post-flush Color a=1.0"), (*PostColObj)->TryGetNumberField(TEXT("a"), PostCa) && FMath::IsNearlyEqual(PostCa, 1.0, 1e-4)))
	{
		AddError(FString::Printf(TEXT("Post-flush Color value mismatch: r=%.2f, g=%.2f, b=%.2f, a=%.2f"), PostCr, PostCg, PostCb, PostCa));
		return false;
	}

	FInspectedInput PostFlushScaleRGBInput;
	if (!TestTrue(TEXT("Scale RGB input found post-flush"),
			FindModuleInput(TargetPostFlushInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("ScaleColor"), TEXT("Scale RGB"), PostFlushScaleRGBInput)))
	{
		return false;
	}
	TestEqual(TEXT("Post-flush Scale RGB write_type is vec3"), PostFlushScaleRGBInput.WriteType, FString(TEXT("vec3")));
	TestEqual(TEXT("Post-flush Scale RGB source is rapid_iteration"), PostFlushScaleRGBInput.Source, FString(TEXT("rapid_iteration")));
	const TSharedPtr<FJsonObject>* PostScColObj = nullptr;
	double PostSx = 0.0, PostSy = 0.0, PostSz = 0.0;
	if (!TestTrue(TEXT("Post-flush Scale RGB value object valid"), PostFlushScaleRGBInput.Value.IsValid() && PostFlushScaleRGBInput.Value->TryGetObject(PostScColObj) && PostScColObj != nullptr)
		|| !TestTrue(TEXT("Post-flush Scale RGB x=0.5"), (*PostScColObj)->TryGetNumberField(TEXT("x"), PostSx) && FMath::IsNearlyEqual(PostSx, 0.5, 1e-4))
		|| !TestTrue(TEXT("Post-flush Scale RGB y=0.5"), (*PostScColObj)->TryGetNumberField(TEXT("y"), PostSy) && FMath::IsNearlyEqual(PostSy, 0.5, 1e-4))
		|| !TestTrue(TEXT("Post-flush Scale RGB z=0.5"), (*PostScColObj)->TryGetNumberField(TEXT("z"), PostSz) && FMath::IsNearlyEqual(PostSz, 0.5, 1e-4)))
	{
		AddError(FString::Printf(TEXT("Post-flush Scale RGB value mismatch: x=%.2f, y=%.2f, z=%.2f"), PostSx, PostSy, PostSz));
		return false;
	}

	// === INDEPENDENT CONTROL PREPARATION: Assembled DIRECTLY in Order B [ScaleColor at 4, Color at 5] ===
	FSimSystemConfig ConfigControl;
	ConfigControl.SystemAssetName = TEXT("NS_NativeChainMoveControl");
	ConfigControl.EmitterAssetName = TEXT("NE_NativeChainMoveControl");
	ConfigControl.EmitterInstanceName = EmitterName;
	ConfigControl.GravityZ = -980.0;
	ConfigControl.DragVal = 0.0;
	ConfigControl.InitialVz = 250.0;
	ConfigControl.SpawnRate = 75.0;
	ConfigControl.Lifetime = 3.5;
	ConfigControl.AuthoredColor = FLinearColor(0.5f, 0.75f, 1.0f, 1.0f);
	ConfigControl.AuthoredSpriteSize = 24.0f;
	ConfigControl.RandomSeed = 12345;

	UNiagaraSystem* ControlSys = BuildNativeChainSimSystem(Fixture, ConfigControl, *this);
	if (!TestNotNull(TEXT("Control system built"), ControlSys)) return false;
	const FString ControlPath = ControlSys->GetPathName();

	// Insert Color at target_index 5 (after ScaleColor at index 4)
	TSharedRef<FJsonObject> AddCtrlColReq = MakeShared<FJsonObject>();
	AddCtrlColReq->SetStringField(TEXT("asset_path"), ControlPath);
	AddCtrlColReq->SetStringField(TEXT("emitter_name"), EmitterName);
	AddCtrlColReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	AddCtrlColReq->SetStringField(TEXT("module_script_path"), ModuleColor);
	AddCtrlColReq->SetNumberField(TEXT("target_index"), 5);
	AddCtrlColReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> AddCtrlColRes;
	const bool bAddCtrlColCall = FVFXForgeNiagaraStructureOperations::AddModule(AddCtrlColReq, AddCtrlColRes);
	if (!TestTrue(TEXT("AddModule Color at target_index 5 on Control succeeds"), bAddCtrlColCall && Succeeded(AddCtrlColRes)))
	{
		return false;
	}

	// Verify Control stack has exactly 7 modules in Order B: [..SolveForces, ScaleColor, Color, ScaleSpriteSize]
	if (!Verify7StackOrderAndEnabled(ControlSys, ModuleScaleColor, ModuleColor, TEXT("Control-PreAuthor"))) return false;

	// Query inputs on Control
	FVFXForgeNiagaraInspection::FModuleInputQuery ControlInputQuery;
	ControlInputQuery.AssetPath = ControlPath;
	ControlInputQuery.EmitterName = EmitterName;
	ControlInputQuery.MaxModules = 64;
	ControlInputQuery.MaxInputsPerModule = 128;
	TSharedPtr<FJsonObject> ControlInspection;
	if (!TestTrue(TEXT("ReadModuleInputs on Control succeeds"),
			FVFXForgeNiagaraInspection::ReadModuleInputs(ControlInputQuery, ControlInspection)))
	{
		return false;
	}

	// Author Scale RGB (0.5, 0.5, 0.5) on ScaleColor (index 4)
	FInspectedInput CtrlScaleRGBInput;
	if (!TestTrue(TEXT("Control Scale RGB input found"),
			FindModuleInput(ControlInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("ScaleColor"), TEXT("Scale RGB"), CtrlScaleRGBInput)))
	{
		return false;
	}
	FString AuthorCtrlScColErr;
	if (!TestTrue(TEXT("Author Control Scale RGB (0.5, 0.5, 0.5) succeeds"),
			AuthorModuleInput(ControlPath, EmitterName, TEXT("ParticleUpdate"), TEXT("ScaleColor"),
				CtrlScaleRGBInput.Name, TEXT("vec3"), MakeShared<FJsonValueObject>(ScColObj), AuthorCtrlScColErr)))
	{
		return false;
	}

	// Author Color (1, 0.2, 0.1, 1) on Color (index 5)
	FInspectedInput CtrlColInput;
	if (!TestTrue(TEXT("Control Color input found"),
			FindModuleInput(ControlInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("Color"), TEXT("Color"), CtrlColInput)))
	{
		return false;
	}
	FString AuthorCtrlColErr;
	if (!TestTrue(TEXT("Author Control Color (1, 0.2, 0.1, 1) succeeds"),
			AuthorModuleInput(ControlPath, EmitterName, TEXT("ParticleUpdate"), TEXT("Color"),
				CtrlColInput.Name, TEXT("color"), MakeShared<FJsonValueObject>(ColValObj), AuthorCtrlColErr)))
	{
		return false;
	}

	// Flush and verify readiness for Control
	if (!FlushAndVerifyReadiness(ControlSys, TEXT("Control-PostAuthorFlush"))) return false;
	if (!Verify7StackOrderAndEnabled(ControlSys, ModuleScaleColor, ModuleColor, TEXT("Control-PostFlush"))) return false;

	// Run Independent Control simulation on fresh component
	FSimResult ResultControl;
	if (!RunPhaseSim(ControlSys, TEXT("Control-OrderB"), ResultControl)) return false;
	if (!VerifyFiniteSamples(ResultControl, TEXT("Control-OrderB"))) return false;
	AddInfo(FString::Printf(TEXT("Independent Control (Order B) sim: count=%d, mean Vz=%.4f, mean speed=%.4f"),
		ResultControl.ParticleCount, ResultControl.MeanVz, ResultControl.MeanSpeed));

	// Verify EVERY particle in Control matches Order B color: (1.0, 0.2, 0.1, 1.0)
	for (int32 i = 0; i < ResultControl.Particles.Num(); ++i)
	{
		const FSimParticleSample& P = ResultControl.Particles[i];
		TestTrue(*FString::Printf(TEXT("Control particle %d Color matches authored (1.0, 0.2, 0.1, 1.0)"), i),
			FMath::IsNearlyEqual(P.Color.R, 1.0f, 1e-4f)
			&& FMath::IsNearlyEqual(P.Color.G, 0.2f, 1e-4f)
			&& FMath::IsNearlyEqual(P.Color.B, 0.1f, 1e-4f)
			&& FMath::IsNearlyEqual(P.Color.A, 1.0f, 1e-4f));
	}

	// === STEP 1: PHASE 1 - BASELINE SIMULATION (Order A: Color at 4, ScaleColor at 5) ===
	FSimResult ResultBaseline;
	if (!RunPhaseSim(TargetSys, TEXT("Phase1-Baseline"), ResultBaseline)) return false;
	if (!VerifyFiniteSamples(ResultBaseline, TEXT("Phase1-Baseline"))) return false;
	AddInfo(FString::Printf(TEXT("Phase 1 Baseline (Order A) sim: count=%d, mean Vz=%.4f, mean speed=%.4f, P0=(%.4f,%.4f,%.4f,%.4f)"),
		ResultBaseline.ParticleCount, ResultBaseline.MeanVz, ResultBaseline.MeanSpeed,
		ResultBaseline.Particles.Num() > 0 ? ResultBaseline.Particles[0].Color.R : -1.f,
		ResultBaseline.Particles.Num() > 0 ? ResultBaseline.Particles[0].Color.G : -1.f,
		ResultBaseline.Particles.Num() > 0 ? ResultBaseline.Particles[0].Color.B : -1.f,
		ResultBaseline.Particles.Num() > 0 ? ResultBaseline.Particles[0].Color.A : -1.f));

	// In Order A: Color sets (1.0, 0.2, 0.1, 1.0), then ScaleColor executes with Color Value To Scale
	// defaulting to Particles.Initial.Color (0.5, 0.75, 1.0, 1.0) * Scale RGB (0.5, 0.5, 0.5),
	// overwriting Particles.Color with (0.25, 0.375, 0.5, 1.0).
	for (int32 i = 0; i < ResultBaseline.Particles.Num(); ++i)
	{
		const FSimParticleSample& P = ResultBaseline.Particles[i];
		TestTrue(*FString::Printf(TEXT("Baseline particle %d Color matches (0.25, 0.375, 0.5, 1.0)"), i),
			FMath::IsNearlyEqual(P.Color.R, 0.25f, 1e-4f)
			&& FMath::IsNearlyEqual(P.Color.G, 0.375f, 1e-4f)
			&& FMath::IsNearlyEqual(P.Color.B, 0.5f, 1e-4f)
			&& FMath::IsNearlyEqual(P.Color.A, 1.0f, 1e-4f));
	}

	// === STEP 2: PHASE 2 - MOVE Color FROM INDEX 4 TO TARGET_INDEX 5 ===
	// CRITICAL: NO AuthorModuleInput calls on TargetSys after baseline sim starts!
	TSharedRef<FJsonObject> MoveReq = MakeShared<FJsonObject>();
	MoveReq->SetStringField(TEXT("asset_path"), TargetPath);
	MoveReq->SetStringField(TEXT("emitter_name"), EmitterName);
	MoveReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	MoveReq->SetNumberField(TEXT("module_index"), 4);
	MoveReq->SetNumberField(TEXT("target_index"), 5);
	MoveReq->SetStringField(TEXT("expected_module_script_path"), ModuleColor);
	MoveReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> MoveRes;
	const bool bMoveCall = FVFXForgeNiagaraStructureOperations::MoveModule(MoveReq, MoveRes);
	if (!TestTrue(TEXT("MoveModule Color 4 -> 5 succeeds"), bMoveCall && Succeeded(MoveRes)))
	{
		return false;
	}

	// Verify stack reordered to Order B: [..SolveForces, ScaleColor, Color, ScaleSpriteSize] before flush
	if (!Verify7StackOrderAndEnabled(TargetSys, ModuleScaleColor, ModuleColor, TEXT("Phase2-PreFlush"))) return false;

	// Verify moved Color node identity: NodeGuid at index 5 must match original ColorNodeGuid!
	TArray<UNiagaraNodeFunctionCall*> TargetModsPhase2PreFlush = Fixture.ReadStageModulesForSystem(
		TargetSys, EmitterName, ENiagaraScriptUsage::ParticleUpdateScript);
	TestEqual(TEXT("Moved Color node at index 5 has same NodeGuid"), TargetModsPhase2PreFlush[5]->NodeGuid, ColorNodeGuid);

	// Verify natural parameter preservation immediately after move (pre-flush) without re-authoring
	FVFXForgeNiagaraInspection::FModuleInputQuery PreFlushMoveQuery;
	PreFlushMoveQuery.AssetPath = TargetPath;
	PreFlushMoveQuery.EmitterName = EmitterName;
	PreFlushMoveQuery.MaxModules = 64;
	PreFlushMoveQuery.MaxInputsPerModule = 128;
	TSharedPtr<FJsonObject> PreFlushMoveInspection;
	if (!TestTrue(TEXT("ReadModuleInputs immediately after move succeeds"),
			FVFXForgeNiagaraInspection::ReadModuleInputs(PreFlushMoveQuery, PreFlushMoveInspection)))
	{
		return false;
	}

	FInspectedInput PreFlushMovedColInput;
	if (!TestTrue(TEXT("Color input preserved on moved module"),
			FindModuleInput(PreFlushMoveInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("Color"), TEXT("Color"), PreFlushMovedColInput)))
	{
		return false;
	}
	TestEqual(TEXT("Pre-flush moved Color write_type is color"), PreFlushMovedColInput.WriteType, FString(TEXT("color")));

	FInspectedInput PreFlushMovedScColInput;
	if (!TestTrue(TEXT("Scale RGB input preserved on shifted ScaleColor module"),
			FindModuleInput(PreFlushMoveInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("ScaleColor"), TEXT("Scale RGB"), PreFlushMovedScColInput)))
	{
		return false;
	}
	TestEqual(TEXT("Pre-flush shifted Scale RGB write_type is vec3"), PreFlushMovedScColInput.WriteType, FString(TEXT("vec3")));

	// Post-move load-flush & readiness audit
	if (!FlushAndVerifyReadiness(TargetSys, TEXT("Phase2-PostMoveFlush"))) return false;

	// Verify whole 7-stack order preserved post-flush: [..SolveForces, ScaleColor, Color, ScaleSpriteSize]
	if (!Verify7StackOrderAndEnabled(TargetSys, ModuleScaleColor, ModuleColor, TEXT("Phase2-PostFlush"))) return false;

	// Verify NodeGuid at index 5 is still ColorNodeGuid post-flush
	TArray<UNiagaraNodeFunctionCall*> TargetModsPhase2PostFlush = Fixture.ReadStageModulesForSystem(
		TargetSys, EmitterName, ENiagaraScriptUsage::ParticleUpdateScript);
	TestEqual(TEXT("Moved Color node GUID preserved post-flush"), TargetModsPhase2PostFlush[5]->NodeGuid, ColorNodeGuid);

	// Authoritative fresh typed readback AFTER flush and BEFORE Phase 2 component creation
	FVFXForgeNiagaraInspection::FModuleInputQuery PostMoveFlushQuery;
	PostMoveFlushQuery.AssetPath = TargetPath;
	PostMoveFlushQuery.EmitterName = EmitterName;
	PostMoveFlushQuery.MaxModules = 64;
	PostMoveFlushQuery.MaxInputsPerModule = 128;
	TSharedPtr<FJsonObject> PostMoveFlushInspection;
	if (!TestTrue(TEXT("ReadModuleInputs after Phase 2 post-move flush succeeds"),
			FVFXForgeNiagaraInspection::ReadModuleInputs(PostMoveFlushQuery, PostMoveFlushInspection)))
	{
		return false;
	}

	FInspectedInput PostMoveColInput;
	if (!TestTrue(TEXT("Color input found post-move post-flush"),
			FindModuleInput(PostMoveFlushInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("Color"), TEXT("Color"), PostMoveColInput)))
	{
		return false;
	}
	TestEqual(TEXT("Post-move Color write_type is color"), PostMoveColInput.WriteType, FString(TEXT("color")));
	TestEqual(TEXT("Post-move Color source is rapid_iteration"), PostMoveColInput.Source, FString(TEXT("rapid_iteration")));
	const TSharedPtr<FJsonObject>* PostMoveColObj = nullptr;
	double PmCr = 0.0, PmCg = 0.0, PmCb = 0.0, PmCa = 0.0;
	if (!TestTrue(TEXT("Post-move Color value valid"), PostMoveColInput.Value.IsValid() && PostMoveColInput.Value->TryGetObject(PostMoveColObj) && PostMoveColObj != nullptr)
		|| !TestTrue(TEXT("Post-move Color r=1.0"), (*PostMoveColObj)->TryGetNumberField(TEXT("r"), PmCr) && FMath::IsNearlyEqual(PmCr, 1.0, 1e-4))
		|| !TestTrue(TEXT("Post-move Color g=0.2"), (*PostMoveColObj)->TryGetNumberField(TEXT("g"), PmCg) && FMath::IsNearlyEqual(PmCg, 0.2, 1e-4))
		|| !TestTrue(TEXT("Post-move Color b=0.1"), (*PostMoveColObj)->TryGetNumberField(TEXT("b"), PmCb) && FMath::IsNearlyEqual(PmCb, 0.1, 1e-4))
		|| !TestTrue(TEXT("Post-move Color a=1.0"), (*PostMoveColObj)->TryGetNumberField(TEXT("a"), PmCa) && FMath::IsNearlyEqual(PmCa, 1.0, 1e-4)))
	{
		AddError(FString::Printf(TEXT("Post-move Color value mismatch: r=%.2f, g=%.2f, b=%.2f, a=%.2f"), PmCr, PmCg, PmCb, PmCa));
		return false;
	}

	FInspectedInput PostMoveScColInput;
	if (!TestTrue(TEXT("Scale RGB input found post-move post-flush"),
			FindModuleInput(PostMoveFlushInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("ScaleColor"), TEXT("Scale RGB"), PostMoveScColInput)))
	{
		return false;
	}
	TestEqual(TEXT("Post-move Scale RGB write_type is vec3"), PostMoveScColInput.WriteType, FString(TEXT("vec3")));
	TestEqual(TEXT("Post-move Scale RGB source is rapid_iteration"), PostMoveScColInput.Source, FString(TEXT("rapid_iteration")));
	const TSharedPtr<FJsonObject>* PostMoveScColObj = nullptr;
	double PmSx = 0.0, PmSy = 0.0, PmSz = 0.0;
	if (!TestTrue(TEXT("Post-move Scale RGB value valid"), PostMoveScColInput.Value.IsValid() && PostMoveScColInput.Value->TryGetObject(PostMoveScColObj) && PostMoveScColObj != nullptr)
		|| !TestTrue(TEXT("Post-move Scale RGB x=0.5"), (*PostMoveScColObj)->TryGetNumberField(TEXT("x"), PmSx) && FMath::IsNearlyEqual(PmSx, 0.5, 1e-4))
		|| !TestTrue(TEXT("Post-move Scale RGB y=0.5"), (*PostMoveScColObj)->TryGetNumberField(TEXT("y"), PmSy) && FMath::IsNearlyEqual(PmSy, 0.5, 1e-4))
		|| !TestTrue(TEXT("Post-move Scale RGB z=0.5"), (*PostMoveScColObj)->TryGetNumberField(TEXT("z"), PmSz) && FMath::IsNearlyEqual(PmSz, 0.5, 1e-4)))
	{
		AddError(FString::Printf(TEXT("Post-move Scale RGB value mismatch: x=%.2f, y=%.2f, z=%.2f"), PmSx, PmSy, PmSz));
		return false;
	}

	// Run Phase 2 simulation on FRESH component
	FSimResult ResultMoved;
	if (!RunPhaseSim(TargetSys, TEXT("Phase2-Moved"), ResultMoved)) return false;
	if (!VerifyFiniteSamples(ResultMoved, TEXT("Phase2-Moved"))) return false;
	AddInfo(FString::Printf(TEXT("Phase 2 Moved (Order B) sim: count=%d, mean Vz=%.4f, mean speed=%.4f, P0=(%.4f,%.4f,%.4f,%.4f)"),
		ResultMoved.ParticleCount, ResultMoved.MeanVz, ResultMoved.MeanSpeed,
		ResultMoved.Particles.Num() > 0 ? ResultMoved.Particles[0].Color.R : -1.f,
		ResultMoved.Particles.Num() > 0 ? ResultMoved.Particles[0].Color.G : -1.f,
		ResultMoved.Particles.Num() > 0 ? ResultMoved.Particles[0].Color.B : -1.f,
		ResultMoved.Particles.Num() > 0 ? ResultMoved.Particles[0].Color.A : -1.f));

	// Verification of Phase 2:
	// a. Count matches Baseline (72)
	TestEqual(TEXT("Moved count equals Baseline count (72)"), ResultMoved.ParticleCount, ResultBaseline.ParticleCount);

	// b. In Order B: ScaleColor runs first, then Color runs second and OVERWRITES Particles.Color with (1.0, 0.2, 0.1, 1.0)
	for (int32 i = 0; i < ResultMoved.Particles.Num(); ++i)
	{
		const FSimParticleSample& P = ResultMoved.Particles[i];
		TestTrue(*FString::Printf(TEXT("Moved particle %d Color matches overwritten (1.0, 0.2, 0.1, 1.0)"), i),
			FMath::IsNearlyEqual(P.Color.R, 1.0f, 1e-4f)
			&& FMath::IsNearlyEqual(P.Color.G, 0.2f, 1e-4f)
			&& FMath::IsNearlyEqual(P.Color.B, 0.1f, 1e-4f)
			&& FMath::IsNearlyEqual(P.Color.A, 1.0f, 1e-4f));
	}

	// c. Strict per-particle comparison with Independent Control (matches in full samples)
	FString ControlDiffReason;
	if (!TestTrue(TEXT("Moved simulation strictly matches Independent Control"),
			CompareSamplesMatch(ResultMoved, ResultControl, 1e-3f, 1e-4f, ControlDiffReason)))
	{
		AddError(FString::Printf(TEXT("Moved vs Control mismatch: %s"), *ControlDiffReason));
		return false;
	}

	// d. Measured Color Delta against Phase 1 Baseline:
	// Delta R = |1.0 - 0.5| = 0.50 (minimum Delta R >= 0.49 across all particles)
	float MinMovedColRDiff = 1000.0f;
	float MaxMovedColRDiff = 0.0f;
	float MaxMovedPosDiff = 0.0f;
	float MaxMovedVelDiff = 0.0f;
	float MaxMovedAgeDiff = 0.0f;
	float MaxMovedSzDiff = 0.0f;
	for (int32 i = 0; i < ResultMoved.Particles.Num(); ++i)
	{
		const float RDiff = FMath::Abs(ResultMoved.Particles[i].Color.R - ResultBaseline.Particles[i].Color.R);
		MinMovedColRDiff = FMath::Min(MinMovedColRDiff, RDiff);
		MaxMovedColRDiff = FMath::Max(MaxMovedColRDiff, RDiff);
		MaxMovedPosDiff = FMath::Max(MaxMovedPosDiff, FVector3f::Distance(ResultMoved.Particles[i].Position, ResultBaseline.Particles[i].Position));
		MaxMovedVelDiff = FMath::Max(MaxMovedVelDiff, FVector3f::Distance(ResultMoved.Particles[i].Velocity, ResultBaseline.Particles[i].Velocity));
		MaxMovedAgeDiff = FMath::Max(MaxMovedAgeDiff, FMath::Abs(ResultMoved.Particles[i].Age - ResultBaseline.Particles[i].Age));
		MaxMovedSzDiff = FMath::Max(MaxMovedSzDiff, FVector2f::Distance(ResultMoved.Particles[i].SpriteSize, ResultBaseline.Particles[i].SpriteSize));
	}
	TestTrue(TEXT("Moved vs Baseline Color R delta ~ 0.75 (min >= 0.49)"), MinMovedColRDiff >= 0.49f);
	TestTrue(TEXT("Moved vs Baseline Position invariant within 1e-3 cm"), MaxMovedPosDiff <= 1e-3f);
	TestTrue(TEXT("Moved vs Baseline Velocity invariant within 1e-3 cm/s"), MaxMovedVelDiff <= 1e-3f);
	TestTrue(TEXT("Moved vs Baseline Age invariant within 1e-4 s"), MaxMovedAgeDiff <= 1e-4f);
	TestTrue(TEXT("Moved vs Baseline SpriteSize invariant within 1e-4"), MaxMovedSzDiff <= 1e-4f);
	AddInfo(FString::Printf(TEXT("Moved vs Baseline deltas: Color R min=%.6f max=%.6f, max Pos=%.6f cm, max Vel=%.6f cm/s, max Age=%.6f s, max Sz=%.6f"),
		MinMovedColRDiff, MaxMovedColRDiff, MaxMovedPosDiff, MaxMovedVelDiff, MaxMovedAgeDiff, MaxMovedSzDiff));

	// === STEP 3: PHASE 3 - REVERSE MOVE Color FROM INDEX 5 BACK TO TARGET_INDEX 4 ===
	// CRITICAL: NO AuthorModuleInput calls!
	TSharedRef<FJsonObject> RestoreReq = MakeShared<FJsonObject>();
	RestoreReq->SetStringField(TEXT("asset_path"), TargetPath);
	RestoreReq->SetStringField(TEXT("emitter_name"), EmitterName);
	RestoreReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	RestoreReq->SetNumberField(TEXT("module_index"), 5);
	RestoreReq->SetNumberField(TEXT("target_index"), 4);
	RestoreReq->SetStringField(TEXT("expected_module_script_path"), ModuleColor);
	RestoreReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> RestoreRes;
	const bool bRestoreCall = FVFXForgeNiagaraStructureOperations::MoveModule(RestoreReq, RestoreRes);
	if (!TestTrue(TEXT("MoveModule Color 5 -> 4 succeeds"), bRestoreCall && Succeeded(RestoreRes)))
	{
		return false;
	}

	// Verify stack restored to Order A: [..SolveForces, Color, ScaleColor, ScaleSpriteSize] before flush
	if (!Verify7StackOrderAndEnabled(TargetSys, ModuleColor, ModuleScaleColor, TEXT("Phase3-PreFlush"))) return false;

	// Verify moved Color node identity: NodeGuid at index 4 must STILL match ColorNodeGuid!
	TArray<UNiagaraNodeFunctionCall*> TargetModsPhase3PreFlush = Fixture.ReadStageModulesForSystem(
		TargetSys, EmitterName, ENiagaraScriptUsage::ParticleUpdateScript);
	TestEqual(TEXT("Restored Color node at index 4 has same NodeGuid"), TargetModsPhase3PreFlush[4]->NodeGuid, ColorNodeGuid);

	// Post-mutation load-flush & readiness audit
	if (!FlushAndVerifyReadiness(TargetSys, TEXT("Phase3-PostRestoreFlush"))) return false;

	// Verify whole 7-stack order preserved post-flush: [..SolveForces, Color, ScaleColor, ScaleSpriteSize]
	if (!Verify7StackOrderAndEnabled(TargetSys, ModuleColor, ModuleScaleColor, TEXT("Phase3-PostFlush"))) return false;

	// Verify NodeGuid at index 4 is still ColorNodeGuid post-flush
	TArray<UNiagaraNodeFunctionCall*> TargetModsPhase3PostFlush = Fixture.ReadStageModulesForSystem(
		TargetSys, EmitterName, ENiagaraScriptUsage::ParticleUpdateScript);
	TestEqual(TEXT("Restored Color node GUID preserved post-flush"), TargetModsPhase3PostFlush[4]->NodeGuid, ColorNodeGuid);

	// Authoritative fresh typed readback AFTER flush and BEFORE Phase 3 component creation
	FVFXForgeNiagaraInspection::FModuleInputQuery PostRestoreFlushQuery;
	PostRestoreFlushQuery.AssetPath = TargetPath;
	PostRestoreFlushQuery.EmitterName = EmitterName;
	PostRestoreFlushQuery.MaxModules = 64;
	PostRestoreFlushQuery.MaxInputsPerModule = 128;
	TSharedPtr<FJsonObject> PostRestoreFlushInspection;
	if (!TestTrue(TEXT("ReadModuleInputs after Phase 3 post-restore flush succeeds"),
			FVFXForgeNiagaraInspection::ReadModuleInputs(PostRestoreFlushQuery, PostRestoreFlushInspection)))
	{
		return false;
	}

	FInspectedInput PostRestoreColInput;
	if (!TestTrue(TEXT("Color input found post-restore post-flush"),
			FindModuleInput(PostRestoreFlushInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("Color"), TEXT("Color"), PostRestoreColInput)))
	{
		return false;
	}
	TestEqual(TEXT("Post-restore Color write_type is color"), PostRestoreColInput.WriteType, FString(TEXT("color")));
	const TSharedPtr<FJsonObject>* PostRestColObj = nullptr;
	double PrCr = 0.0, PrCg = 0.0, PrCb = 0.0, PrCa = 0.0;
	if (!TestTrue(TEXT("Post-restore Color value valid"), PostRestoreColInput.Value.IsValid() && PostRestoreColInput.Value->TryGetObject(PostRestColObj) && PostRestColObj != nullptr)
		|| !TestTrue(TEXT("Post-restore Color r=1.0"), (*PostRestColObj)->TryGetNumberField(TEXT("r"), PrCr) && FMath::IsNearlyEqual(PrCr, 1.0, 1e-4))
		|| !TestTrue(TEXT("Post-restore Color g=0.2"), (*PostRestColObj)->TryGetNumberField(TEXT("g"), PrCg) && FMath::IsNearlyEqual(PrCg, 0.2, 1e-4))
		|| !TestTrue(TEXT("Post-restore Color b=0.1"), (*PostRestColObj)->TryGetNumberField(TEXT("b"), PrCb) && FMath::IsNearlyEqual(PrCb, 0.1, 1e-4))
		|| !TestTrue(TEXT("Post-restore Color a=1.0"), (*PostRestColObj)->TryGetNumberField(TEXT("a"), PrCa) && FMath::IsNearlyEqual(PrCa, 1.0, 1e-4)))
	{
		AddError(FString::Printf(TEXT("Post-restore Color value mismatch: r=%.2f, g=%.2f, b=%.2f, a=%.2f"), PrCr, PrCg, PrCb, PrCa));
		return false;
	}

	FInspectedInput PostRestoreScaleRGBInput;
	if (!TestTrue(TEXT("Scale RGB input found post-restore post-flush"),
			FindModuleInput(PostRestoreFlushInspection, EmitterName, TEXT("ParticleUpdate"), TEXT("ScaleColor"), TEXT("Scale RGB"), PostRestoreScaleRGBInput)))
	{
		return false;
	}
	TestEqual(TEXT("Post-restore Scale RGB write_type is vec3"), PostRestoreScaleRGBInput.WriteType, FString(TEXT("vec3")));
	const TSharedPtr<FJsonObject>* PostRestScColObj = nullptr;
	double PrSx = 0.0, PrSy = 0.0, PrSz = 0.0;
	if (!TestTrue(TEXT("Post-restore Scale RGB value valid"), PostRestoreScaleRGBInput.Value.IsValid() && PostRestoreScaleRGBInput.Value->TryGetObject(PostRestScColObj) && PostRestScColObj != nullptr)
		|| !TestTrue(TEXT("Post-restore Scale RGB x=0.5"), (*PostRestScColObj)->TryGetNumberField(TEXT("x"), PrSx) && FMath::IsNearlyEqual(PrSx, 0.5, 1e-4))
		|| !TestTrue(TEXT("Post-restore Scale RGB y=0.5"), (*PostRestScColObj)->TryGetNumberField(TEXT("y"), PrSy) && FMath::IsNearlyEqual(PrSy, 0.5, 1e-4))
		|| !TestTrue(TEXT("Post-restore Scale RGB z=0.5"), (*PostRestScColObj)->TryGetNumberField(TEXT("z"), PrSz) && FMath::IsNearlyEqual(PrSz, 0.5, 1e-4)))
	{
		AddError(FString::Printf(TEXT("Post-restore Scale RGB value mismatch: x=%.2f, y=%.2f, z=%.2f"), PrSx, PrSy, PrSz));
		return false;
	}

	// Run Phase 3 simulation on FRESH component
	FSimResult ResultRestored;
	if (!RunPhaseSim(TargetSys, TEXT("Phase3-Restored"), ResultRestored)) return false;
	if (!VerifyFiniteSamples(ResultRestored, TEXT("Phase3-Restored"))) return false;
	AddInfo(FString::Printf(TEXT("Phase 3 Restored (Order A) sim: count=%d, mean Vz=%.4f, mean speed=%.4f"),
		ResultRestored.ParticleCount, ResultRestored.MeanVz, ResultRestored.MeanSpeed));

	// Verification of Phase 3:
	// a. Count matches Baseline (72)
	TestEqual(TEXT("Restored count equals Baseline count (72)"), ResultRestored.ParticleCount, ResultBaseline.ParticleCount);

	// b. Strict per-particle comparison with Phase 1 Baseline (all attributes match within tolerances)
	FString BaseDiffReason;
	if (!TestTrue(TEXT("Restored simulation strictly matches original Baseline"),
			CompareSamplesMatch(ResultRestored, ResultBaseline, 1e-3f, 1e-4f, BaseDiffReason)))
	{
		AddError(FString::Printf(TEXT("Restored vs Baseline mismatch: %s"), *BaseDiffReason));
		return false;
	}

	// c. EVERY particle Color matches authored (0.25, 0.375, 0.5, 1.0)
	for (int32 i = 0; i < ResultRestored.Particles.Num(); ++i)
	{
		const FSimParticleSample& P = ResultRestored.Particles[i];
		TestTrue(*FString::Printf(TEXT("Restored particle %d Color matches (0.25, 0.375, 0.5, 1.0)"), i),
			FMath::IsNearlyEqual(P.Color.R, 0.25f, 1e-4f)
			&& FMath::IsNearlyEqual(P.Color.G, 0.375f, 1e-4f)
			&& FMath::IsNearlyEqual(P.Color.B, 0.5f, 1e-4f)
			&& FMath::IsNearlyEqual(P.Color.A, 1.0f, 1e-4f));
	}

	// Report max deltas vs Baseline
	float MaxRestoredPosDiff = 0.0f;
	float MaxRestoredVelDiff = 0.0f;
	float MaxRestoredAgeDiff = 0.0f;
	float MaxRestoredColDiff = 0.0f;
	for (int32 i = 0; i < ResultRestored.Particles.Num(); ++i)
	{
		MaxRestoredPosDiff = FMath::Max(MaxRestoredPosDiff, FVector3f::Distance(ResultRestored.Particles[i].Position, ResultBaseline.Particles[i].Position));
		MaxRestoredVelDiff = FMath::Max(MaxRestoredVelDiff, FVector3f::Distance(ResultRestored.Particles[i].Velocity, ResultBaseline.Particles[i].Velocity));
		MaxRestoredAgeDiff = FMath::Max(MaxRestoredAgeDiff, FMath::Abs(ResultRestored.Particles[i].Age - ResultBaseline.Particles[i].Age));
		const FLinearColor CDiff = ResultRestored.Particles[i].Color - ResultBaseline.Particles[i].Color;
		MaxRestoredColDiff = FMath::Max(MaxRestoredColDiff, FMath::Max(FMath::Abs(CDiff.R), FMath::Max(FMath::Abs(CDiff.G), FMath::Max(FMath::Abs(CDiff.B), FMath::Abs(CDiff.A)))));
	}
	AddInfo(FString::Printf(TEXT("Restored vs Baseline deltas: max Pos=%.6f cm, max Vel=%.6f cm/s, max Age=%.6f s, max Col=%.6f"),
		MaxRestoredPosDiff, MaxRestoredVelDiff, MaxRestoredAgeDiff, MaxRestoredColDiff));

	AddInfo(FString::Printf(TEXT("[MOVE_SIM_SUCCESS] 3-phase move simulation verified: Baseline (Order A [Color, ScaleColor]) count=%d Color=(0.25,0.375,0.5,1.0) -> Moved (Order B [ScaleColor, Color]) count=%d Color=(1.0,0.2,0.1,1.0) (matches Independent Control within 1e-4 visual, 1e-3 pos/vel, Delta R ~ 0.75) -> Restored (Order A) count=%d Color=(0.25,0.375,0.5,1.0) (matches Baseline within 1e-4 visual, 1e-3 pos/vel). NodeGuid preserved across mutations."),
		ResultBaseline.ParticleCount,
		ResultMoved.ParticleCount,
		ResultRestored.ParticleCount));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeModuleInputStaticSwitchDiscoveryTest,
	"VFXForge.Niagara.ModuleInputStaticSwitchDiscovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeModuleInputStaticSwitchDiscoveryTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeNiagaraNativeChainTest;

	FNativeChainFixture Fixture;
	const FString EmitterName = TEXT("CPUChain");

	FPreviewScene PreviewScene;
	UWorld* World = PreviewScene.GetWorld();
	if (!TestNotNull(TEXT("Preview world exists"), World)) return false;
	if (!World->FXSystem)
	{
		World->CreateFXSystem();
	}

	constexpr int32 SimTicks = 30;
	constexpr float SimDt = 1.0f / 30.0f;

	const FString SysPackage = Fixture.ScratchFolder / TEXT("NS_InputDiscoverySys");
	const FString SysPath = SysPackage + TEXT(".NS_InputDiscoverySys");
	const FString EmitPackage = Fixture.ScratchFolder / TEXT("NE_InputDiscoveryEmit");
	const FString EmitPath = EmitPackage + TEXT(".NE_InputDiscoveryEmit");

	// 1. Create system in memory
	TSharedRef<FJsonObject> CreateSysReq = MakeShared<FJsonObject>();
	CreateSysReq->SetStringField(TEXT("asset_path"), SysPackage);
	CreateSysReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> SysResult;
	if (!TestTrue(TEXT("Discovery CreateSystem succeeds"), FVFXForgeNiagaraStructureOperations::CreateSystem(CreateSysReq, SysResult))
		|| !TestTrue(TEXT("Discovery CreateSystem reports success"), Succeeded(SysResult)))
	{
		return false;
	}
	UNiagaraSystem* System = Fixture.Track<UNiagaraSystem>(SysPath);
	if (!TestNotNull(TEXT("Discovery System loaded"), System)) return false;

	// 2. Create blank emitter
	TSharedRef<FJsonObject> CreateEmitReq = MakeShared<FJsonObject>();
	CreateEmitReq->SetStringField(TEXT("asset_path"), EmitPackage);
	CreateEmitReq->SetBoolField(TEXT("add_default_modules_and_renderer"), false);
	CreateEmitReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> EmitResult;
	if (!TestTrue(TEXT("Discovery CreateEmitter blank succeeds"), FVFXForgeNiagaraStructureOperations::CreateEmitter(CreateEmitReq, EmitResult))
		|| !TestTrue(TEXT("Discovery CreateEmitter reports success"), Succeeded(EmitResult)))
	{
		return false;
	}
	UNiagaraEmitter* Emitter = Fixture.Track<UNiagaraEmitter>(EmitPath);
	if (!TestNotNull(TEXT("Discovery Emitter loaded"), Emitter)) return false;

	if (FVersionedNiagaraEmitterData* EmitterData = Emitter->GetEmitterData(FGuid()))
	{
		EmitterData->bDeterminism = true;
		EmitterData->RandomSeed = 12345;
	}

	// 3. Add blank emitter to system
	TSharedRef<FJsonObject> AddEmitReq = MakeShared<FJsonObject>();
	AddEmitReq->SetStringField(TEXT("asset_path"), SysPath);
	AddEmitReq->SetStringField(TEXT("source_emitter_path"), EmitPath);
	AddEmitReq->SetStringField(TEXT("emitter_name"), EmitterName);
	AddEmitReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> AddEmitResult;
	if (!TestTrue(TEXT("Discovery AddEmitter succeeds"), FVFXForgeNiagaraStructureOperations::AddEmitter(AddEmitReq, AddEmitResult))
		|| !TestTrue(TEXT("Discovery AddEmitter reports success"), Succeeded(AddEmitResult)))
	{
		return false;
	}

	if (System->GetEmitterHandles().Num() > 0)
	{
		const FVersionedNiagaraEmitter HandleInstance = System->GetEmitterHandles()[0].GetInstance();
		if (HandleInstance.Emitter)
		{
			if (FVersionedNiagaraEmitterData* HandleData = HandleInstance.Emitter->GetEmitterData(HandleInstance.Version))
			{
				HandleData->bDeterminism = true;
				HandleData->RandomSeed = 12345;
			}
		}
	}

	// 4. Assemble all 11 modules + Sprite Renderer
	FString AssemblyErr;
	if (!TestTrue(TEXT("Discovery Assemble modules and renderer succeeds"),
		AssembleNativeChainModulesAndRenderer(SysPath, EmitterName, AssemblyErr)))
	{
		AddError(AssemblyErr);
		return false;
	}

	// Query inputs for Pass 1
	FVFXForgeNiagaraInspection::FModuleInputQuery Query;
	Query.AssetPath = SysPath;
	Query.EmitterName = EmitterName;
	Query.MaxModules = 64;
	Query.MaxInputsPerModule = 128;

	TSharedPtr<FJsonObject> Pass1Inspection;
	if (!TestTrue(TEXT("Pass 1 ReadModuleInputs succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Pass1Inspection)))
	{
		return false;
	}

	// 5. PASS 1: PUBLIC INSPECTION & METADATA DISCOVERY
	// Target Module 1: InitializeParticle -> Lifetime Mode
	FInspectedInput LifetimeModeInput;
	if (!TestTrue(TEXT("Pass 1: Lifetime Mode input found on InitializeParticle"),
		FindModuleInput(Pass1Inspection, EmitterName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime Mode"), LifetimeModeInput)))
	{
		return false;
	}
	TestEqual(TEXT("Pass 1: Lifetime Mode write_type is enum"), LifetimeModeInput.WriteType, FString(TEXT("enum")));
	TestTrue(TEXT("Pass 1: Lifetime Mode is static switch input"), LifetimeModeInput.bIsStaticSwitch);
	TestTrue(TEXT("Pass 1: Lifetime Mode enum_choices is non-empty"), LifetimeModeInput.EnumChoices.Num() > 0);
	TestFalse(TEXT("Pass 1: Lifetime Mode enum_path is non-empty"), LifetimeModeInput.EnumPath.IsEmpty());

	// Verify all emitted Lifetime Mode choices encode through codec successfully with matching integer values
	UEnum* LifetimeEnum = LoadObject<UEnum>(nullptr, *LifetimeModeInput.EnumPath);
	if (!TestNotNull(TEXT("Pass 1: LifetimeMode UEnum loaded from enum_path"), LifetimeEnum))
	{
		return false;
	}
	const FNiagaraTypeDefinition LifetimeEnumType(LifetimeEnum);
	for (const FInspectedChoice& Choice : LifetimeModeInput.EnumChoices)
	{
		TArray<uint8> EncodedBytes;
		FString EncError;
		const bool bEncoded = VFXForgeNiagaraValueCodec::EncodeValue(LifetimeEnumType, MakeShared<FJsonValueString>(Choice.Name), EncodedBytes, EncError);
		if (!TestTrue(*FString::Printf(TEXT("LifetimeMode choice '%s' encodes successfully"), *Choice.Name), bEncoded)
			|| !TestTrue(*FString::Printf(TEXT("LifetimeMode choice '%s' encoded bytes >= 4"), *Choice.Name), EncodedBytes.Num() >= sizeof(int32)))
		{
			AddError(FString::Printf(TEXT("LifetimeMode choice '%s' encode error: %s"), *Choice.Name, *EncError));
			return false;
		}
		const int32 EncodedInt = *reinterpret_cast<const int32*>(EncodedBytes.GetData());
		if (!TestEqual(*FString::Printf(TEXT("LifetimeMode choice '%s' encoded int matches metadata value (%lld)"), *Choice.Name, Choice.Value), static_cast<int64>(EncodedInt), Choice.Value))
		{
			return false;
		}
	}

	// Dynamically discover valid writer-accepted option for Direct Set from metadata (prefer canonical Choice.Name)
	FInspectedChoice DirectSetChoice;
	bool bFoundDirectSet = false;
	for (const FInspectedChoice& Choice : LifetimeModeInput.EnumChoices)
	{
		if (Choice.DisplayName.Equals(TEXT("Direct Set"), ESearchCase::IgnoreCase)
			|| Choice.Name.EndsWith(TEXT("DirectSet"), ESearchCase::IgnoreCase))
		{
			DirectSetChoice = Choice;
			bFoundDirectSet = true;
			break;
		}
	}
	if (!TestTrue(TEXT("Pass 1: Discovered 'Direct Set' option in Lifetime Mode metadata"), bFoundDirectSet))
	{
		return false;
	}
	AddInfo(FString::Printf(TEXT("Pass 1: Discovered Lifetime Mode canonical option: '%s' (display='%s', value=%lld) from %d choices"),
		*DirectSetChoice.Name, *DirectSetChoice.DisplayName, DirectSetChoice.Value, LifetimeModeInput.EnumChoices.Num()));

	// Target Module 2: ScaleSpriteSize -> Scale Sprite Size Mode
	FInspectedInput ScaleSizeModeInput;
	if (!TestTrue(TEXT("Pass 1: Scale Sprite Size Mode input found on ScaleSpriteSize"),
		FindModuleInput(Pass1Inspection, EmitterName, TEXT("ParticleUpdate"), TEXT("ScaleSpriteSize"), TEXT("Scale Sprite Size Mode"), ScaleSizeModeInput)))
	{
		return false;
	}
	TestEqual(TEXT("Pass 1: Scale Sprite Size Mode write_type is enum"), ScaleSizeModeInput.WriteType, FString(TEXT("enum")));
	TestTrue(TEXT("Pass 1: Scale Sprite Size Mode is static switch input"), ScaleSizeModeInput.bIsStaticSwitch);
	TestTrue(TEXT("Pass 1: Scale Sprite Size Mode enum_choices is non-empty"), ScaleSizeModeInput.EnumChoices.Num() > 0);
	TestFalse(TEXT("Pass 1: Scale Sprite Size Mode enum_path is non-empty"), ScaleSizeModeInput.EnumPath.IsEmpty());

	// Verify all emitted Scale Sprite Size Mode choices encode through codec successfully with matching integer values
	UEnum* ScaleSizeEnum = LoadObject<UEnum>(nullptr, *ScaleSizeModeInput.EnumPath);
	if (!TestNotNull(TEXT("Pass 1: ScaleSizeMode UEnum loaded from enum_path"), ScaleSizeEnum))
	{
		return false;
	}
	const FNiagaraTypeDefinition ScaleSizeEnumType(ScaleSizeEnum);
	for (const FInspectedChoice& Choice : ScaleSizeModeInput.EnumChoices)
	{
		TArray<uint8> EncodedBytes;
		FString EncError;
		const bool bEncoded = VFXForgeNiagaraValueCodec::EncodeValue(ScaleSizeEnumType, MakeShared<FJsonValueString>(Choice.Name), EncodedBytes, EncError);
		if (!TestTrue(*FString::Printf(TEXT("ScaleSizeMode choice '%s' encodes successfully"), *Choice.Name), bEncoded)
			|| !TestTrue(*FString::Printf(TEXT("ScaleSizeMode choice '%s' encoded bytes >= 4"), *Choice.Name), EncodedBytes.Num() >= sizeof(int32)))
		{
			AddError(FString::Printf(TEXT("ScaleSizeMode choice '%s' encode error: %s"), *Choice.Name, *EncError));
			return false;
		}
		const int32 EncodedInt = *reinterpret_cast<const int32*>(EncodedBytes.GetData());
		if (!TestEqual(*FString::Printf(TEXT("ScaleSizeMode choice '%s' encoded int matches metadata value (%lld)"), *Choice.Name, Choice.Value), static_cast<int64>(EncodedInt), Choice.Value))
		{
			return false;
		}
	}

	// Dynamically discover valid writer-accepted option for Non-Uniform from metadata (prefer canonical Choice.Name)
	FInspectedChoice NonUniformChoice;
	bool bFoundNonUniform = false;
	for (const FInspectedChoice& Choice : ScaleSizeModeInput.EnumChoices)
	{
		if (Choice.DisplayName.Equals(TEXT("Non-Uniform"), ESearchCase::IgnoreCase)
			|| Choice.Name.EndsWith(TEXT("NonUniform"), ESearchCase::IgnoreCase))
		{
			NonUniformChoice = Choice;
			bFoundNonUniform = true;
			break;
		}
	}
	if (!TestTrue(TEXT("Pass 1: Discovered 'Non-Uniform' option in Scale Sprite Size Mode metadata"), bFoundNonUniform))
	{
		return false;
	}
	AddInfo(FString::Printf(TEXT("Pass 1: Discovered Scale Sprite Size Mode canonical option: '%s' (display='%s', value=%lld) from %d choices"),
		*NonUniformChoice.Name, *NonUniformChoice.DisplayName, NonUniformChoice.Value, ScaleSizeModeInput.EnumChoices.Num()));

	// Audit Pass 1 pre-switch membership and visibility provenance for Lifetime and Scale Factor
	FInspectedInput PreLifetimeInput;
	const bool bPreLifetimeFound = FindModuleInput(Pass1Inspection, EmitterName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime"), PreLifetimeInput);

	FInspectedInput PreScaleFactorInput;
	const bool bPreScaleFactorFound = FindModuleInput(Pass1Inspection, EmitterName, TEXT("ParticleUpdate"), TEXT("ScaleSpriteSize"), TEXT("Scale Factor"), PreScaleFactorInput);

	AddInfo(FString::Printf(TEXT("Pass 1 Pre-switch audit: Lifetime present=%d (write_type='%s', is_hidden=%d, scope='%s', stack_source='%s'); Scale Factor present=%d (write_type='%s', is_hidden=%d, scope='%s', stack_source='%s')"),
		bPreLifetimeFound ? 1 : 0, *PreLifetimeInput.WriteType, PreLifetimeInput.bIsHidden ? 1 : 0, *PreLifetimeInput.IsHiddenScope, *PreLifetimeInput.StackVisibilitySource,
		bPreScaleFactorFound ? 1 : 0, *PreScaleFactorInput.WriteType, PreScaleFactorInput.bIsHidden ? 1 : 0, *PreScaleFactorInput.IsHiddenScope, *PreScaleFactorInput.StackVisibilitySource));

	// 6. NEGATIVE CHECK: Refusal on unknown enum choice with semantic Value and Source invariance
	const FString BeforeSource = LifetimeModeInput.Source;
	const FString BeforeWriteType = LifetimeModeInput.WriteType;
	const TSharedPtr<FJsonObject>* BeforeValObj = nullptr;
	int64 BeforeIntVal = INDEX_NONE;
	FString BeforeNameVal;
	FString BeforeDisplayNameVal;

	if (!TestTrue(TEXT("Negative check: Before Lifetime Mode has valid JSON object value"),
		LifetimeModeInput.Value.IsValid() && LifetimeModeInput.Value->TryGetObject(BeforeValObj) && BeforeValObj != nullptr && (*BeforeValObj).IsValid()))
	{
		return false;
	}

	double BeforeNumVal = 0.0;
	if (!TestTrue(TEXT("Negative check: Before Lifetime Mode has numeric value field"), (*BeforeValObj)->TryGetNumberField(TEXT("value"), BeforeNumVal))
		|| !TestTrue(TEXT("Negative check: Before Lifetime Mode value is finite integral and int32-representable"),
			FMath::IsFinite(BeforeNumVal) && FMath::FloorToDouble(BeforeNumVal) == BeforeNumVal && BeforeNumVal >= MIN_int32 && BeforeNumVal <= MAX_int32))
	{
		return false;
	}
	BeforeIntVal = static_cast<int64>(BeforeNumVal);

	if (!TestTrue(TEXT("Negative check: Before Lifetime Mode has non-empty canonical name string"),
		(*BeforeValObj)->TryGetStringField(TEXT("name"), BeforeNameVal) && !BeforeNameVal.IsEmpty()))
	{
		return false;
	}

	// Note: Non-empty display_name assertion is fixture-specific for this tested enum, not a universal UEnum engine contract.
	if (!TestTrue(TEXT("Negative check: Before Lifetime Mode has non-empty display_name string (fixture-specific)"),
		(*BeforeValObj)->TryGetStringField(TEXT("display_name"), BeforeDisplayNameVal) && !BeforeDisplayNameVal.IsEmpty()))
	{
		return false;
	}

	FString RefusalErr;
	const bool bRefusalSucceeded = !AuthorModuleInput(
		SysPath, EmitterName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"),
		LifetimeModeInput.Name, TEXT("enum"),
		MakeShared<FJsonValueString>(TEXT("NonExistent_Invalid_Mode_XYZ")),
		RefusalErr);
	if (!TestTrue(TEXT("Negative check: Authoring unknown choice 'NonExistent_Invalid_Mode_XYZ' is refused"), bRefusalSucceeded)
		|| !TestFalse(TEXT("Negative check: Refusal returns non-empty error message"), RefusalErr.IsEmpty()))
	{
		return false;
	}

	TSharedPtr<FJsonObject> PostRefusalInspection;
	if (!TestTrue(TEXT("Negative check: ReadModuleInputs after refusal succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, PostRefusalInspection)))
	{
		return false;
	}
	FInspectedInput PostRefusalLifetimeMode;
	if (!TestTrue(TEXT("Negative check: Lifetime Mode found after refusal"),
		FindModuleInput(PostRefusalInspection, EmitterName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime Mode"), PostRefusalLifetimeMode)))
	{
		return false;
	}

	TestEqual(TEXT("Negative check: Lifetime Mode write_type unchanged after refusal"), PostRefusalLifetimeMode.WriteType, BeforeWriteType);
	TestEqual(TEXT("Negative check: Lifetime Mode source unchanged after refusal"), PostRefusalLifetimeMode.Source, BeforeSource);

	const TSharedPtr<FJsonObject>* AfterValObj = nullptr;
	int64 AfterIntVal = INDEX_NONE;
	FString AfterNameVal;
	FString AfterDisplayNameVal;

	if (!TestTrue(TEXT("Negative check: After Lifetime Mode has valid JSON object value"),
		PostRefusalLifetimeMode.Value.IsValid() && PostRefusalLifetimeMode.Value->TryGetObject(AfterValObj) && AfterValObj != nullptr && (*AfterValObj).IsValid()))
	{
		return false;
	}

	double AfterNumVal = 0.0;
	if (!TestTrue(TEXT("Negative check: After Lifetime Mode has numeric value field"), (*AfterValObj)->TryGetNumberField(TEXT("value"), AfterNumVal))
		|| !TestTrue(TEXT("Negative check: After Lifetime Mode value is finite integral and int32-representable"),
			FMath::IsFinite(AfterNumVal) && FMath::FloorToDouble(AfterNumVal) == AfterNumVal && AfterNumVal >= MIN_int32 && AfterNumVal <= MAX_int32))
	{
		return false;
	}
	AfterIntVal = static_cast<int64>(AfterNumVal);

	if (!TestTrue(TEXT("Negative check: After Lifetime Mode has non-empty canonical name string"),
		(*AfterValObj)->TryGetStringField(TEXT("name"), AfterNameVal) && !AfterNameVal.IsEmpty()))
	{
		return false;
	}

	// Note: Non-empty display_name assertion is fixture-specific for this tested enum, not a universal UEnum engine contract.
	if (!TestTrue(TEXT("Negative check: After Lifetime Mode has non-empty display_name string (fixture-specific)"),
		(*AfterValObj)->TryGetStringField(TEXT("display_name"), AfterDisplayNameVal) && !AfterDisplayNameVal.IsEmpty()))
	{
		return false;
	}

	TestEqual(TEXT("Negative check: Lifetime Mode integer value unchanged after refusal"), AfterIntVal, BeforeIntVal);
	TestEqual(TEXT("Negative check: Lifetime Mode name unchanged after refusal"), AfterNameVal, BeforeNameVal);
	TestEqual(TEXT("Negative check: Lifetime Mode display_name unchanged after refusal"), AfterDisplayNameVal, BeforeDisplayNameVal);

	// 7. MODE SWITCH: Call AuthorModuleInput using discovered canonical option names
	FString SwitchLifetimeErr;
	if (!TestTrue(TEXT("Mode switch: Author Lifetime Mode -> Direct Set succeeds"),
		AuthorModuleInput(SysPath, EmitterName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"),
			LifetimeModeInput.Name, TEXT("enum"), MakeShared<FJsonValueString>(DirectSetChoice.Name), SwitchLifetimeErr)))
	{
		AddError(FString::Printf(TEXT("Author Lifetime Mode error: %s"), *SwitchLifetimeErr));
		return false;
	}

	FString SwitchScaleErr;
	if (!TestTrue(TEXT("Mode switch: Author Scale Sprite Size Mode -> Non-Uniform succeeds"),
		AuthorModuleInput(SysPath, EmitterName, TEXT("ParticleUpdate"), TEXT("ScaleSpriteSize"),
			ScaleSizeModeInput.Name, TEXT("enum"), MakeShared<FJsonValueString>(NonUniformChoice.Name), SwitchScaleErr)))
	{
		AddError(FString::Printf(TEXT("Author Scale Sprite Size Mode error: %s"), *SwitchScaleErr));
		return false;
	}

	// Activate secondary static switches required for valid fixture execution (gated fail-closed)
	FInspectedInput AuxSwitchInput;
	FString AuxSwitchErr;
	if (!TestTrue(TEXT("Setup: Color Mode found on InitializeParticle"),
		FindModuleInput(Pass1Inspection, EmitterName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Color Mode"), AuxSwitchInput)))
	{
		return false;
	}
	if (!TestTrue(TEXT("Setup: Author Color Mode -> Direct Set succeeds"),
		AuthorModuleInput(SysPath, EmitterName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), AuxSwitchInput.Name, TEXT("enum"), MakeShared<FJsonValueString>(TEXT("Direct Set")), AuxSwitchErr)))
	{
		AddError(FString::Printf(TEXT("Author Color Mode error: %s"), *AuxSwitchErr));
		return false;
	}

	if (!TestTrue(TEXT("Setup: Sprite Size Mode found on InitializeParticle"),
		FindModuleInput(Pass1Inspection, EmitterName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Sprite Size Mode"), AuxSwitchInput)))
	{
		return false;
	}
	if (!TestTrue(TEXT("Setup: Author Sprite Size Mode -> Uniform succeeds"),
		AuthorModuleInput(SysPath, EmitterName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), AuxSwitchInput.Name, TEXT("enum"), MakeShared<FJsonValueString>(TEXT("Uniform")), AuxSwitchErr)))
	{
		AddError(FString::Printf(TEXT("Author Sprite Size Mode error: %s"), *AuxSwitchErr));
		return false;
	}

	if (!TestTrue(TEXT("Setup: Shape Primitive found on ShapeLocation"),
		FindModuleInput(Pass1Inspection, EmitterName, TEXT("ParticleSpawn"), TEXT("ShapeLocation"), TEXT("Shape Primitive"), AuxSwitchInput)))
	{
		return false;
	}
	if (!TestTrue(TEXT("Setup: Author Shape Primitive -> Torus succeeds"),
		AuthorModuleInput(SysPath, EmitterName, TEXT("ParticleSpawn"), TEXT("ShapeLocation"), AuxSwitchInput.Name, TEXT("enum"), MakeShared<FJsonValueString>(TEXT("Torus")), AuxSwitchErr)))
	{
		AddError(FString::Printf(TEXT("Author Shape Primitive error: %s"), *AuxSwitchErr));
		return false;
	}

	if (!TestTrue(TEXT("Setup: Coordinate Space found on GravityForce"),
		FindModuleInput(Pass1Inspection, EmitterName, TEXT("ParticleUpdate"), TEXT("GravityForce"), TEXT("Coordinate Space"), AuxSwitchInput)))
	{
		return false;
	}
	if (!TestTrue(TEXT("Setup: Author Coordinate Space -> World succeeds"),
		AuthorModuleInput(SysPath, EmitterName, TEXT("ParticleUpdate"), TEXT("GravityForce"), AuxSwitchInput.Name, TEXT("enum"), MakeShared<FJsonValueString>(TEXT("World")), AuxSwitchErr)))
	{
		AddError(FString::Printf(TEXT("Author Coordinate Space error: %s"), *AuxSwitchErr));
		return false;
	}

	// 8. PASS 2: IMMEDIATE FRESH ReadModuleInputs VERIFYING CONDITIONAL / ACTIVE INPUTS
	TSharedPtr<FJsonObject> Pass2Inspection;
	if (!TestTrue(TEXT("Pass 2: ReadModuleInputs after mode switch succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Pass2Inspection)))
	{
		return false;
	}

	// Readback of Lifetime Mode to confirm selected mode matches discovered canonical name and value
	FInspectedInput PostLifetimeMode;
	if (!TestTrue(TEXT("Pass 2: Lifetime Mode found after switch"),
		FindModuleInput(Pass2Inspection, EmitterName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime Mode"), PostLifetimeMode)))
	{
		return false;
	}
	const TSharedPtr<FJsonObject>* PostLtModeObj = nullptr;
	if (!TestTrue(TEXT("Pass 2: Lifetime Mode value is valid JSON object"), PostLifetimeMode.Value.IsValid() && PostLifetimeMode.Value->TryGetObject(PostLtModeObj) && PostLtModeObj != nullptr))
	{
		return false;
	}
	double PostLtVal = 0.0;
	FString PostLtName;
	if (!TestTrue(TEXT("Pass 2: Lifetime Mode has value number"), (*PostLtModeObj)->TryGetNumberField(TEXT("value"), PostLtVal))
		|| !TestTrue(TEXT("Pass 2: Lifetime Mode has name string"), (*PostLtModeObj)->TryGetStringField(TEXT("name"), PostLtName)))
	{
		return false;
	}
	TestEqual(TEXT("Pass 2: Lifetime Mode readback matches discovered canonical value"), static_cast<int64>(PostLtVal), DirectSetChoice.Value);
	TestEqual(TEXT("Pass 2: Lifetime Mode readback matches discovered canonical name"), PostLtName, DirectSetChoice.Name);

	// Readback of Scale Sprite Size Mode to confirm selected mode matches discovered canonical name and value
	FInspectedInput PostScaleSizeMode;
	if (!TestTrue(TEXT("Pass 2: Scale Sprite Size Mode found after switch"),
		FindModuleInput(Pass2Inspection, EmitterName, TEXT("ParticleUpdate"), TEXT("ScaleSpriteSize"), TEXT("Scale Sprite Size Mode"), PostScaleSizeMode)))
	{
		return false;
	}
	const TSharedPtr<FJsonObject>* PostScModeObj = nullptr;
	if (!TestTrue(TEXT("Pass 2: Scale Sprite Size Mode value is valid JSON object"), PostScaleSizeMode.Value.IsValid() && PostScaleSizeMode.Value->TryGetObject(PostScModeObj) && PostScModeObj != nullptr))
	{
		return false;
	}
	double PostScVal = 0.0;
	FString PostScName;
	if (!TestTrue(TEXT("Pass 2: Scale Sprite Size Mode has value number"), (*PostScModeObj)->TryGetNumberField(TEXT("value"), PostScVal))
		|| !TestTrue(TEXT("Pass 2: Scale Sprite Size Mode has name string"), (*PostScModeObj)->TryGetStringField(TEXT("name"), PostScName)))
	{
		return false;
	}
	TestEqual(TEXT("Pass 2: Scale Sprite Size Mode readback matches discovered canonical value"), static_cast<int64>(PostScVal), NonUniformChoice.Value);
	TestEqual(TEXT("Pass 2: Scale Sprite Size Mode readback matches discovered canonical name"), PostScName, NonUniformChoice.Name);

	// Input 1: Lifetime float pin on InitializeParticle
	FInspectedInput SurfacedLifetimeInput;
	if (!TestTrue(TEXT("Pass 2: 'Lifetime' input found on InitializeParticle"),
		FindModuleInput(Pass2Inspection, EmitterName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime"), SurfacedLifetimeInput)))
	{
		return false;
	}
	TestEqual(TEXT("Pass 2: Lifetime write_type is float"), SurfacedLifetimeInput.WriteType, FString(TEXT("float")));
	if (bPreLifetimeFound)
	{
		AddInfo(FString::Printf(TEXT("Pass 2: Lifetime was already listed in Pass 1; confirmed typed authorable availability (write_type='%s', is_hidden=%d, stack_source='%s')"),
			*SurfacedLifetimeInput.WriteType, SurfacedLifetimeInput.bIsHidden ? 1 : 0, *SurfacedLifetimeInput.StackVisibilitySource));
	}
	else
	{
		AddInfo(FString::Printf(TEXT("Pass 2: Lifetime newly emerged after Lifetime Mode switch (write_type='%s')"), *SurfacedLifetimeInput.WriteType));
	}

	// Input 2: Scale Factor vec2 pin on ScaleSpriteSize
	FInspectedInput SurfacedScaleFactorInput;
	if (!TestTrue(TEXT("Pass 2: 'Scale Factor' input found on ScaleSpriteSize"),
		FindModuleInput(Pass2Inspection, EmitterName, TEXT("ParticleUpdate"), TEXT("ScaleSpriteSize"), TEXT("Scale Factor"), SurfacedScaleFactorInput)))
	{
		return false;
	}
	TestEqual(TEXT("Pass 2: Scale Factor write_type is vec2"), SurfacedScaleFactorInput.WriteType, FString(TEXT("vec2")));
	if (bPreScaleFactorFound)
	{
		AddInfo(FString::Printf(TEXT("Pass 2: Scale Factor was already listed in Pass 1; confirmed typed authorable availability (write_type='%s', is_hidden=%d, stack_source='%s')"),
			*SurfacedScaleFactorInput.WriteType, SurfacedScaleFactorInput.bIsHidden ? 1 : 0, *SurfacedScaleFactorInput.StackVisibilitySource));
	}
	else
	{
		AddInfo(FString::Printf(TEXT("Pass 2: Scale Factor newly emerged after Scale Sprite Size Mode switch (write_type='%s')"), *SurfacedScaleFactorInput.WriteType));
	}

	// 9. AUTHOR SURFACED INPUTS AND SIMULATION BASELINE (All gated fail-closed)
	// Author Lifetime = 2.5f
	FString AuthorLifetimeValErr;
	if (!TestTrue(TEXT("Author Lifetime = 2.5f succeeds"),
		AuthorModuleInput(SysPath, EmitterName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"),
			SurfacedLifetimeInput.Name, TEXT("float"), MakeShared<FJsonValueNumber>(2.5), AuthorLifetimeValErr)))
	{
		AddError(FString::Printf(TEXT("Author Lifetime error: %s"), *AuthorLifetimeValErr));
		return false;
	}

	// Author Scale Factor = (1.5, 0.5)
	TSharedRef<FJsonObject> ScaleFactorObj = MakeShared<FJsonObject>();
	ScaleFactorObj->SetNumberField(TEXT("x"), 1.5);
	ScaleFactorObj->SetNumberField(TEXT("y"), 0.5);
	FString AuthorScaleFactorValErr;
	if (!TestTrue(TEXT("Author Scale Factor = (1.5, 0.5) succeeds"),
		AuthorModuleInput(SysPath, EmitterName, TEXT("ParticleUpdate"), TEXT("ScaleSpriteSize"),
			SurfacedScaleFactorInput.Name, TEXT("vec2"), MakeShared<FJsonValueObject>(ScaleFactorObj), AuthorScaleFactorValErr)))
	{
		AddError(FString::Printf(TEXT("Author Scale Factor error: %s"), *AuthorScaleFactorValErr));
		return false;
	}

	// Author Uniform Sprite Size = 20.0f
	FInspectedInput InSpriteSize;
	FString AuthorSpriteSizeErr;
	if (!TestTrue(TEXT("Uniform Sprite Size found on InitializeParticle"),
		FindModuleInput(Pass2Inspection, EmitterName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Uniform Sprite Size"), InSpriteSize)))
	{
		return false;
	}
	if (!TestTrue(TEXT("Author Uniform Sprite Size = 20.0 succeeds"),
		AuthorModuleInput(SysPath, EmitterName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), InSpriteSize.Name, TEXT("float"), MakeShared<FJsonValueNumber>(20.0), AuthorSpriteSizeErr)))
	{
		AddError(FString::Printf(TEXT("Author Uniform Sprite Size error: %s"), *AuthorSpriteSizeErr));
		return false;
	}

	// Author SpawnRate = 75.0f
	FInspectedInput InSpawnRate;
	FString AuthorSpawnRateErr;
	if (!TestTrue(TEXT("SpawnRate input found on SpawnRate module"),
		FindModuleInput(Pass2Inspection, EmitterName, TEXT("EmitterUpdate"), TEXT("SpawnRate"), TEXT("SpawnRate"), InSpawnRate)))
	{
		return false;
	}
	if (!TestTrue(TEXT("Author SpawnRate = 75.0 succeeds"),
		AuthorModuleInput(SysPath, EmitterName, TEXT("EmitterUpdate"), TEXT("SpawnRate"), InSpawnRate.Name, TEXT("float"), MakeShared<FJsonValueNumber>(75.0), AuthorSpawnRateErr)))
	{
		AddError(FString::Printf(TEXT("Author SpawnRate error: %s"), *AuthorSpawnRateErr));
		return false;
	}

	// Author Velocity = (0, 0, 250)
	FInspectedInput InVel;
	FString AuthorVelErr;
	if (!TestTrue(TEXT("Velocity input found on AddVelocity"),
		FindModuleInput(Pass2Inspection, EmitterName, TEXT("ParticleSpawn"), TEXT("AddVelocity"), TEXT("Velocity"), InVel)))
	{
		return false;
	}
	TSharedRef<FJsonObject> VelObj = MakeShared<FJsonObject>();
	VelObj->SetNumberField(TEXT("x"), 0.0);
	VelObj->SetNumberField(TEXT("y"), 0.0);
	VelObj->SetNumberField(TEXT("z"), 250.0);
	if (!TestTrue(TEXT("Author Velocity = (0, 0, 250) succeeds"),
		AuthorModuleInput(SysPath, EmitterName, TEXT("ParticleSpawn"), TEXT("AddVelocity"), InVel.Name, TEXT("vec3"), MakeShared<FJsonValueObject>(VelObj), AuthorVelErr)))
	{
		AddError(FString::Printf(TEXT("Author Velocity error: %s"), *AuthorVelErr));
		return false;
	}

	// Author Gravity = (0, 0, -980)
	FInspectedInput InGrav;
	FString AuthorGravErr;
	if (!TestTrue(TEXT("Gravity input found on GravityForce"),
		FindModuleInput(Pass2Inspection, EmitterName, TEXT("ParticleUpdate"), TEXT("GravityForce"), TEXT("Gravity"), InGrav)))
	{
		return false;
	}
	TSharedRef<FJsonObject> GravObj = MakeShared<FJsonObject>();
	GravObj->SetNumberField(TEXT("x"), 0.0);
	GravObj->SetNumberField(TEXT("y"), 0.0);
	GravObj->SetNumberField(TEXT("z"), -980.0);
	if (!TestTrue(TEXT("Author Gravity = (0, 0, -980) succeeds"),
		AuthorModuleInput(SysPath, EmitterName, TEXT("ParticleUpdate"), TEXT("GravityForce"), InGrav.Name, TEXT("vec3"), MakeShared<FJsonValueObject>(GravObj), AuthorGravErr)))
	{
		AddError(FString::Printf(TEXT("Author Gravity error: %s"), *AuthorGravErr));
		return false;
	}

	// Author Scale RGB = (1, 1, 1) identity
	FInspectedInput InScaleRGB;
	FString AuthorScaleRGBErr;
	if (!TestTrue(TEXT("Scale RGB input found on ScaleColor"),
		FindModuleInput(Pass2Inspection, EmitterName, TEXT("ParticleUpdate"), TEXT("ScaleColor"), TEXT("Scale RGB"), InScaleRGB)))
	{
		return false;
	}
	TSharedRef<FJsonObject> ScColObj = MakeShared<FJsonObject>();
	ScColObj->SetNumberField(TEXT("x"), 1.0);
	ScColObj->SetNumberField(TEXT("y"), 1.0);
	ScColObj->SetNumberField(TEXT("z"), 1.0);
	if (!TestTrue(TEXT("Author Scale RGB = (1, 1, 1) succeeds"),
		AuthorModuleInput(SysPath, EmitterName, TEXT("ParticleUpdate"), TEXT("ScaleColor"), InScaleRGB.Name, TEXT("vec3"), MakeShared<FJsonValueObject>(ScColObj), AuthorScaleRGBErr)))
	{
		AddError(FString::Printf(TEXT("Author Scale RGB error: %s"), *AuthorScaleRGBErr));
		return false;
	}

	// 10. LOAD-FLUSH & READINESS VERIFICATION (Strict 4-script CPU VM audit)
	{
		FNiagaraSystemUpdateContext UpdateCtx(System, true);
	}
	System->EnsureFullyLoaded();
	System->WaitForCompilationComplete(false, false);

	if (!TestFalse(TEXT("Readiness: No outstanding compilation requests"),
			System->HasOutstandingCompilationRequests(/*bIncludingGPUShaders=*/false)))
	{
		return false;
	}
	if (!TestTrue(TEXT("Readiness: System IsReadyToRun returns true"), System->IsReadyToRun()))
	{
		return false;
	}

	UNiagaraScript* SysSpawn = System->GetSystemSpawnScript();
	UNiagaraScript* SysUpdate = System->GetSystemUpdateScript();
	if (!TestNotNull(TEXT("Readiness: SysSpawn non-null"), SysSpawn) ||
		!TestNotNull(TEXT("Readiness: SysUpdate non-null"), SysUpdate))
	{
		return false;
	}

	if (!TestFalse(TEXT("Readiness: System emitter handles non-empty"), System->GetEmitterHandles().IsEmpty()))
	{
		return false;
	}
	const FVersionedNiagaraEmitterData* EmitterData = System->GetEmitterHandles()[0].GetEmitterData();
	if (!TestNotNull(TEXT("Readiness: EmitterData non-null"), EmitterData))
	{
		return false;
	}
	if (!TestEqual(TEXT("Readiness: Emitter SimTarget is CPUSim"),
			EmitterData->SimTarget, ENiagaraSimTarget::CPUSim))
	{
		return false;
	}
	UNiagaraScript* PartSpawn = EmitterData->SpawnScriptProps.Script;
	UNiagaraScript* PartUpdate = EmitterData->UpdateScriptProps.Script;
	if (!TestNotNull(TEXT("Readiness: PartSpawn non-null"), PartSpawn) ||
		!TestNotNull(TEXT("Readiness: PartUpdate non-null"), PartUpdate))
	{
		return false;
	}

	UNiagaraScript* Scripts[4] = { SysSpawn, SysUpdate, PartSpawn, PartUpdate };
	const TCHAR* ScriptNames[4] = { TEXT("SystemSpawn"), TEXT("SystemUpdate"), TEXT("ParticleSpawn"), TEXT("ParticleUpdate") };
	for (int32 i = 0; i < 4; ++i)
	{
		const ENiagaraScriptCompileStatus Status = Scripts[i]->GetLastCompileStatus();
		if (!TestEqual(*FString::Printf(TEXT("Readiness: %s status is NCS_UpToDate"), ScriptNames[i]),
				Status, ENiagaraScriptCompileStatus::NCS_UpToDate))
		{
			return false;
		}
		int32 Errors = 0, Warns = 0;
		for (const FNiagaraCompileEvent& Evt : Scripts[i]->GetVMExecutableData().LastCompileEvents)
		{
			if (Evt.Severity == FNiagaraCompileEventSeverity::Error) Errors++;
			if (Evt.Severity == FNiagaraCompileEventSeverity::Warning) Warns++;
		}
		if (!TestEqual(*FString::Printf(TEXT("Readiness: %s 0 errors"), ScriptNames[i]), Errors, 0) ||
			!TestEqual(*FString::Printf(TEXT("Readiness: %s 0 warnings"), ScriptNames[i]), Warns, 0))
		{
			return false;
		}
		if (!TestTrue(*FString::Printf(TEXT("Readiness: %s VM executable data valid"), ScriptNames[i]),
				Scripts[i]->GetVMExecutableData().IsValid()))
		{
			return false;
		}
	}

	// 11. RUN SIMULATION ON FRESH COMPONENT & VERIFY PARTICLES
	UNiagaraComponent* Comp = NewObject<UNiagaraComponent>(World);
	Comp->SetAsset(System);
	Comp->SetForceSolo(true);
	Comp->bAutoActivate = false;
	PreviewScene.AddComponent(Comp, FTransform::Identity);
	Comp->Activate(/*bReset=*/true);

	FSimResult SimResult;
	const bool bSimOk = ExecuteSimAndCollectSamples(Comp, SimTicks, SimDt, SimResult, *this);

	Comp->DeactivateImmediate();
	Comp->DestroyInstance();
	const bool bControllerInvalid = !Comp->GetSystemInstanceController().IsValid();
	TestTrue(TEXT("Fresh component controller released after DestroyInstance"), bControllerInvalid);
	PreviewScene.RemoveComponent(Comp);
	World->Tick(LEVELTICK_All, 0.0f);

	if (!TestTrue(TEXT("Simulation executed successfully"), bSimOk))
	{
		return false;
	}
	if (!TestTrue(TEXT("Simulation produced non-zero particles"), SimResult.ParticleCount > 0 && SimResult.Particles.Num() > 0))
	{
		return false;
	}
	TestEqual(TEXT("Simulation particle count is 72"), SimResult.ParticleCount, 72);

	for (int32 i = 0; i < SimResult.Particles.Num(); ++i)
	{
		const FSimParticleSample& P = SimResult.Particles[i];
		if (!FMath::IsFinite(P.Lifetime) || !FMath::IsFinite(P.Age)
			|| !FMath::IsFinite(P.SpriteSize.X) || !FMath::IsFinite(P.SpriteSize.Y)
			|| P.Position.ContainsNaN() || P.Velocity.ContainsNaN())
		{
			AddError(FString::Printf(TEXT("Particle %d has non-finite attributes"), i));
			return false;
		}

		// Authored Lifetime was 2.5f
		if (!FMath::IsNearlyEqual(P.Lifetime, 2.5f, 0.01f))
		{
			AddError(FString::Printf(TEXT("Particle %d Lifetime (%f) does not match authored 2.5"), i, P.Lifetime));
			return false;
		}

		// Base sprite size was 20x20, Scale Factor was (1.5, 0.5) -> expected (30.0, 10.0)
		if (!TestTrue(*FString::Printf(TEXT("Particle %d SpriteSize is non-uniform (X > Y)"), i), P.SpriteSize.X > P.SpriteSize.Y))
		{
			return false;
		}
		if (!FMath::IsNearlyEqual(P.SpriteSize.X, 30.0f, 0.2f) || !FMath::IsNearlyEqual(P.SpriteSize.Y, 10.0f, 0.2f))
		{
			AddError(FString::Printf(TEXT("Particle %d SpriteSize (%.2f, %.2f) does not match expected (30.0, 10.0)"), i, P.SpriteSize.X, P.SpriteSize.Y));
			return false;
		}
	}

	AddInfo(FString::Printf(TEXT("[STATIC_SWITCH_DISCOVERY_SUCCESS] Discovered LifetimeMode canonical '%s' (from %d choices) and ScaleSpriteSizeMode canonical '%s' (from %d choices) -> Switched modes -> Confirmed Lifetime float typed availability & Scale Factor vec2 unhidden graph input -> Authored 2.5f & (1.5, 0.5) -> Verified sim particles count=%d, Lifetime=%.2f, SpriteSize=(%.2f, %.2f)."),
		*DirectSetChoice.Name, LifetimeModeInput.EnumChoices.Num(),
		*NonUniformChoice.Name, ScaleSizeModeInput.EnumChoices.Num(),
		SimResult.ParticleCount,
		SimResult.Particles[0].Lifetime,
		SimResult.Particles[0].SpriteSize.X, SimResult.Particles[0].SpriteSize.Y));

	return true;
}

namespace VFXForgeNiagaraNativeChainGpuCommon
{
	using namespace VFXForgeNiagaraNativeChainTest;

		inline bool FindModuleInputInInspection(
		FAutomationTestBase& Test,
		const TSharedPtr<FJsonObject>& Data,
		const FString& EName,
		const FString& Stage,
		const FString& Module,
		const FString& Input,
		FInspectedInput& Found)
	{
		const bool bFound = VFXForgeNiagaraNativeChainTest::FindModuleInput(Data, EName, Stage, Module, Input, Found);
		if (!bFound) Test.AddError(FString::Printf(TEXT("Required input missing: %s.%s"), *Module, *Input));
		return bFound;
	}

	inline UNiagaraNodeFunctionCall* FindStageModuleObject(
		UNiagaraSystem* System,
		const FString& EmitterName,
		ENiagaraScriptUsage Usage,
		int32 ModuleIndex)
	{
		const TArray<UNiagaraNodeFunctionCall*> Modules = FNativeChainFixture::ReadStageModulesForSystem(System, EmitterName, Usage);
		return Modules.IsValidIndex(ModuleIndex) ? Modules[ModuleIndex] : nullptr;
	}

	inline UNiagaraNodeFunctionCall* FindStageModuleObject(
		UNiagaraSystem* System,
		const FString& EmitterName,
		ENiagaraScriptUsage Usage,
		const FString& ModuleFunctionName)
	{
		const TArray<UNiagaraNodeFunctionCall*> Modules = FNativeChainFixture::ReadStageModulesForSystem(System, EmitterName, Usage);
		for (UNiagaraNodeFunctionCall* Node : Modules)
		{
			if (Node && Node->GetFunctionName().Equals(ModuleFunctionName, ESearchCase::IgnoreCase))
			{
				return Node;
			}
		}
		return nullptr;
	}

	inline bool FindInspectedModule(
		const TSharedPtr<FJsonObject>& Data,
		const FString& EmitterName,
		const FString& StageLabel,
		const FString& ModuleFunctionName,
		TSharedPtr<FJsonObject>& OutModObj)
	{
		if (!Data.IsValid()) return false;
		const TArray<TSharedPtr<FJsonValue>>* Emitters = nullptr;
		if (!Data->TryGetArrayField(TEXT("emitters"), Emitters) || !Emitters) return false;
		for (const TSharedPtr<FJsonValue>& EVal : *Emitters)
		{
			const TSharedPtr<FJsonObject>* EmitObj = nullptr;
			if (!EVal.IsValid() || !EVal->TryGetObject(EmitObj) || !EmitObj) continue;
			FString EName;
			if (!(*EmitObj)->TryGetStringField(TEXT("name"), EName) && !(*EmitObj)->TryGetStringField(TEXT("emitter_name"), EName)) continue;
			if (!EName.Equals(EmitterName, ESearchCase::IgnoreCase)) continue;
			const TArray<TSharedPtr<FJsonValue>>* Stages = nullptr;
			if (!(*EmitObj)->TryGetArrayField(TEXT("stages"), Stages) || !Stages) continue;
			for (const TSharedPtr<FJsonValue>& SVal : *Stages)
			{
				const TSharedPtr<FJsonObject>* StageObj = nullptr;
				if (!SVal.IsValid() || !SVal->TryGetObject(StageObj) || !StageObj) continue;
				FString SLabel;
				if (!(*StageObj)->TryGetStringField(TEXT("stage"), SLabel) || !SLabel.Equals(StageLabel, ESearchCase::IgnoreCase)) continue;
				const TArray<TSharedPtr<FJsonValue>>* Modules = nullptr;
				if (!(*StageObj)->TryGetArrayField(TEXT("modules"), Modules) || !Modules) continue;
				for (const TSharedPtr<FJsonValue>& MVal : *Modules)
				{
					const TSharedPtr<FJsonObject>* ModObj = nullptr;
					if (!MVal.IsValid() || !MVal->TryGetObject(ModObj) || !ModObj) continue;
					FString MFn;
					if (!(*ModObj)->TryGetStringField(TEXT("function_name"), MFn) || !MFn.Equals(ModuleFunctionName, ESearchCase::IgnoreCase)) continue;
					OutModObj = *ModObj;
					return true;
				}
			}
		}
		return false;
	}

	inline bool VerifyStoredGravityConstant(
		FAutomationTestBase& Test,
		const UNiagaraScript* Script,
		const FString& EmitterName,
		double ExpectedZ,
		const FName& FunctionName = FName(TEXT("GravityForce")))
	{
		if (!Script)
		{
			Test.AddError(TEXT("VerifyStoredGravityConstant: Script is null."));
			return false;
		}

		const FNiagaraParameterHandle AliasedHandle = FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(
			FName(TEXT("Module.Gravity")),
			FunctionName);

		const FNiagaraVariable ExpectedVariable = FNiagaraUtilities::ConvertVariableToRapidIterationConstantName(
			FNiagaraVariable(FNiagaraTypeDefinition::GetVec3Def(), AliasedHandle.GetParameterHandleString()),
			EmitterName.IsEmpty() ? nullptr : *EmitterName,
			ENiagaraScriptUsage::ParticleUpdateScript);

		const uint8* ParamData = Script->RapidIterationParameters.GetParameterData(ExpectedVariable);
		if (!ParamData)
		{
			Test.AddError(FString::Printf(TEXT("Stored RI constant %s not found in script %s."),
				*ExpectedVariable.GetName().ToString(), *Script->GetName()));
			return false;
		}

		const FVector3f GravVal = *reinterpret_cast<const FVector3f*>(ParamData);
		if (!FMath::IsFinite(GravVal.X) || !FMath::IsFinite(GravVal.Y) || !FMath::IsFinite(GravVal.Z))
		{
			Test.AddError(TEXT("Stored RI Gravity is non-finite."));
			return false;
		}

		bool bOk = true;
		bOk &= Test.TestEqual(TEXT("Preserved Gravity X matches 0.0"), GravVal.X, 0.0f);
		bOk &= Test.TestEqual(TEXT("Preserved Gravity Y matches 0.0"), GravVal.Y, 0.0f);
		bOk &= Test.TestEqual(TEXT("Preserved Gravity Z matches ExpectedZ"), GravVal.Z, static_cast<float>(ExpectedZ));
		return bOk;
	}

	struct FGpuCaptureResult
	{
		int32 InstanceCount = 0;
		TArray<FVector> Positions;
		TArray<FVector> Velocities;
		TArray<float> Ages;
		TArray<float> Lifetimes;
		TArray<FLinearColor> Colors;
		double MeanZ = 0.0;
		double MeanVz = 0.0;
	};

	inline bool AssembleGpuSystem(
		FAutomationTestBase& Test,
		FNativeChainFixture& Fixture,
		const FString& SysAssetName,
		const FString& EmitterAssetName,
		const FString& EmitterInstanceName,
		double GravityZ,
		double DragVal,
		UNiagaraSystem*& OutSys)
	{
		const FString SysPackage = Fixture.ScratchFolder / SysAssetName;
		const FString SysPath = SysPackage + TEXT(".") + SysAssetName;
		const FString EmitPackage = Fixture.ScratchFolder / EmitterAssetName;
		const FString EmitPath = EmitPackage + TEXT(".") + EmitterAssetName;

		// Create System
		TSharedRef<FJsonObject> CreateSysReq = MakeShared<FJsonObject>();
		CreateSysReq->SetStringField(TEXT("asset_path"), SysPackage);
		CreateSysReq->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> SysResult;
		if (!Test.TestTrue(TEXT("GPU CreateSystem succeeds"), FVFXForgeNiagaraStructureOperations::CreateSystem(CreateSysReq, SysResult))
			|| !Test.TestTrue(TEXT("GPU CreateSystem reports success"), Succeeded(SysResult)))
		{
			return false;
		}
		UNiagaraSystem* System = Fixture.Track<UNiagaraSystem>(SysPath);
		if (!Test.TestNotNull(TEXT("GPU System loaded"), System)) return false;

		// Create Emitter
		TSharedRef<FJsonObject> CreateEmitReq = MakeShared<FJsonObject>();
		CreateEmitReq->SetStringField(TEXT("asset_path"), EmitPackage);
		CreateEmitReq->SetBoolField(TEXT("add_default_modules_and_renderer"), false);
		CreateEmitReq->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> EmitResult;
		if (!Test.TestTrue(TEXT("GPU CreateEmitter blank succeeds"), FVFXForgeNiagaraStructureOperations::CreateEmitter(CreateEmitReq, EmitResult))
			|| !Test.TestTrue(TEXT("GPU CreateEmitter reports success"), Succeeded(EmitResult)))
		{
			return false;
		}
		UNiagaraEmitter* Emitter = Fixture.Track<UNiagaraEmitter>(EmitPath);
		if (!Test.TestNotNull(TEXT("GPU Emitter loaded"), Emitter)) return false;

		if (FVersionedNiagaraEmitterData* EmitterData = Emitter->GetEmitterData(FGuid()))
		{
			EmitterData->bDeterminism = true;
			EmitterData->RandomSeed = 12345;
			EmitterData->SimTarget = ENiagaraSimTarget::GPUComputeSim;
			EmitterData->CalculateBoundsMode = ENiagaraEmitterCalculateBoundMode::Fixed;
			EmitterData->FixedBounds = FBox(FVector(-500.0f, -500.0f, -500.0f), FVector(500.0f, 500.0f, 500.0f));
		}

		// Add Emitter to System
		TSharedRef<FJsonObject> AddEmitReq = MakeShared<FJsonObject>();
		AddEmitReq->SetStringField(TEXT("asset_path"), SysPath);
		AddEmitReq->SetStringField(TEXT("source_emitter_path"), EmitPath);
		AddEmitReq->SetStringField(TEXT("emitter_name"), EmitterInstanceName);
		AddEmitReq->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> AddEmitResult;
		if (!Test.TestTrue(TEXT("GPU AddEmitter succeeds"), FVFXForgeNiagaraStructureOperations::AddEmitter(AddEmitReq, AddEmitResult))
			|| !Test.TestTrue(TEXT("GPU AddEmitter reports success"), Succeeded(AddEmitResult)))
		{
			return false;
		}

		// Configure GPUComputeSim and Fixed Bounds on emitter handle in System
		if (!Test.TestTrue(TEXT("GPU: System has emitter handles"), System->GetEmitterHandles().Num() > 0)) return false;
		const FVersionedNiagaraEmitter HandleInstance = System->GetEmitterHandles()[0].GetInstance();
		if (!Test.TestNotNull(TEXT("GPU: HandleInstance Emitter valid"), HandleInstance.Emitter.Get())) return false;
		FVersionedNiagaraEmitterData* HandleData = HandleInstance.Emitter->GetEmitterData(HandleInstance.Version);
		if (!Test.TestNotNull(TEXT("GPU: HandleData valid"), HandleData)) return false;

		HandleData->bDeterminism = true;
		HandleData->RandomSeed = 12345;
		HandleData->SimTarget = ENiagaraSimTarget::GPUComputeSim;
		HandleData->CalculateBoundsMode = ENiagaraEmitterCalculateBoundMode::Fixed;
		HandleData->FixedBounds = FBox(FVector(-500.0f, -500.0f, -500.0f), FVector(500.0f, 500.0f, 500.0f));

		System->bFixedBounds = true;
		System->SetFixedBounds(FBox(FVector(-500.0f, -500.0f, -500.0f), FVector(500.0f, 500.0f, 500.0f)));

		// Add Minimal Modules (7 modules + 1 renderer)
		FString ModErr;
		if (!Test.TestTrue(TEXT("GPU Add EmitterState"), AddNativeChainModule(SysPath, EmitterInstanceName, TEXT("EmitterUpdate"), ModuleEmitterState, ModErr))) return false;
		if (!Test.TestTrue(TEXT("GPU Add SpawnRate"), AddNativeChainModule(SysPath, EmitterInstanceName, TEXT("EmitterUpdate"), ModuleSpawnRate, ModErr))) return false;
		if (!Test.TestTrue(TEXT("GPU Add ParticleState"), AddNativeChainModule(SysPath, EmitterInstanceName, TEXT("ParticleUpdate"), ModuleParticleState, ModErr))) return false;
		if (!Test.TestTrue(TEXT("GPU Add SolveForces"), AddNativeChainModule(SysPath, EmitterInstanceName, TEXT("ParticleUpdate"), ModuleSolveForces, ModErr))) return false;
		if (!Test.TestTrue(TEXT("GPU Insert GravityForce at 1"), AddNativeChainModuleAtIndex(SysPath, EmitterInstanceName, TEXT("ParticleUpdate"), ModuleGravityForce, 1, ModErr))) return false;
		if (!Test.TestTrue(TEXT("GPU Insert Drag at 2"), AddNativeChainModuleAtIndex(SysPath, EmitterInstanceName, TEXT("ParticleUpdate"), ModuleDrag, 2, ModErr))) return false;
		if (!Test.TestTrue(TEXT("GPU Add InitializeParticle"), AddNativeChainModule(SysPath, EmitterInstanceName, TEXT("ParticleSpawn"), ModuleInitializeParticle, ModErr))) return false;
		if (!Test.TestTrue(TEXT("GPU Add SpriteRenderer"), AddSpriteRenderer(SysPath, EmitterInstanceName, ModErr))) return false;

		// Inspect and Activate Static Switches
		FVFXForgeNiagaraInspection::FModuleInputQuery Query;
		Query.AssetPath = SysPath;
		Query.EmitterName = EmitterInstanceName;
		Query.MaxModules = 64;
		Query.MaxInputsPerModule = 128;
		TSharedPtr<FJsonObject> InitialInspection;
		if (!Test.TestTrue(TEXT("GPU ReadModuleInputs initial succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, InitialInspection)))
		{
			return false;
		}

		auto FindModuleInputLocal = [&Test](const TSharedPtr<FJsonObject>& Data, const FString& EName,
			const FString& Stage, const FString& Module, const FString& Input, FInspectedInput& Found) -> bool
		{
			const bool bFound = VFXForgeNiagaraNativeChainTest::FindModuleInput(Data, EName, Stage, Module, Input, Found);
			if (!bFound) Test.AddError(FString::Printf(TEXT("Required input missing: %s.%s"), *Module, *Input));
			return bFound;
		};

		FInspectedInput InCheck;
		FString AuthorErr;
		// 1. Static switch: Lifetime Mode -> Direct Set (fail-closed)
		if (!FindModuleInputLocal(InitialInspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime Mode"), InCheck)
			|| !Test.TestTrue(TEXT("GPU Set Lifetime Mode Direct Set"),
				AuthorModuleInput(SysPath, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), InCheck.Name, TEXT("enum"), MakeShared<FJsonValueString>(TEXT("Direct Set")), AuthorErr)))
		{
			return false;
		}
		// 2. Static switch: Gravity Coordinate Space -> World (fail-closed)
		if (!FindModuleInputLocal(InitialInspection, EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("GravityForce"), TEXT("Coordinate Space"), InCheck)
			|| !Test.TestTrue(TEXT("GPU Set Gravity Coordinate Space World"),
				AuthorModuleInput(SysPath, EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("GravityForce"), InCheck.Name, TEXT("enum"), MakeShared<FJsonValueString>(TEXT("World")), AuthorErr)))
		{
			return false;
		}

		// Re-inspect inputs after switches
		TSharedPtr<FJsonObject> PostSwitchInspection;
		if (!Test.TestTrue(TEXT("GPU ReadModuleInputs post-switch succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, PostSwitchInspection)))
		{
			return false;
		}

		// Author Literal Inputs Fail-Closed
		if (!FindModuleInputLocal(PostSwitchInspection, EmitterInstanceName, TEXT("EmitterUpdate"), TEXT("SpawnRate"), TEXT("SpawnRate"), InCheck)
			|| !Test.TestTrue(TEXT("GPU Author SpawnRate = 60.0"),
				AuthorModuleInput(SysPath, EmitterInstanceName, TEXT("EmitterUpdate"), TEXT("SpawnRate"), InCheck.Name, TEXT("float"), MakeShared<FJsonValueNumber>(60.0), AuthorErr)))
		{
			return false;
		}
		if (!FindModuleInputLocal(PostSwitchInspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime"), InCheck)
			|| !Test.TestTrue(TEXT("GPU Author Lifetime = 5.0"),
				AuthorModuleInput(SysPath, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), InCheck.Name, TEXT("float"), MakeShared<FJsonValueNumber>(5.0), AuthorErr)))
		{
			return false;
		}
		if (!FindModuleInputLocal(PostSwitchInspection, EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("GravityForce"), TEXT("Gravity"), InCheck))
		{
			return false;
		}
		TSharedRef<FJsonObject> GravObj = MakeShared<FJsonObject>();
		GravObj->SetNumberField(TEXT("x"), 0.0);
		GravObj->SetNumberField(TEXT("y"), 0.0);
		GravObj->SetNumberField(TEXT("z"), GravityZ);
		if (!Test.TestTrue(TEXT("GPU Author Gravity vec3"),
			AuthorModuleInput(SysPath, EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("GravityForce"), InCheck.Name, TEXT("vec3"), MakeShared<FJsonValueObject>(GravObj), AuthorErr)))
		{
			return false;
		}
		if (!FindModuleInputLocal(PostSwitchInspection, EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("Drag"), TEXT("Drag"), InCheck)
			|| !Test.TestTrue(TEXT("GPU Author Drag = 0.5"),
				AuthorModuleInput(SysPath, EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("Drag"), InCheck.Name, TEXT("float"), MakeShared<FJsonValueNumber>(DragVal), AuthorErr)))
		{
			return false;
		}

		// Fresh public readbacks before simulation (fail-closed)
		TSharedPtr<FJsonObject> FinalInspection;
		if (!Test.TestTrue(TEXT("GPU ReadModuleInputs final before sim succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, FinalInspection)))
		{
			return false;
		}

		FInspectedInput RbLtMode;
		if (!FindModuleInputLocal(FinalInspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime Mode"), RbLtMode)
			|| !Test.TestEqual(TEXT("GPU Readback Lifetime Mode write_type is enum"), RbLtMode.WriteType, FString(TEXT("enum")))
			|| !Test.TestEqual(TEXT("GPU Readback Lifetime Mode source is static_switch_pin"), RbLtMode.Source, FString(TEXT("static_switch_pin"))))
		{
			return false;
		}
		const TSharedPtr<FJsonObject>* LtModeValObj = nullptr;
		if (!Test.TestTrue(TEXT("GPU Readback Lifetime Mode value is object"), RbLtMode.Value.IsValid() && RbLtMode.Value->TryGetObject(LtModeValObj) && LtModeValObj != nullptr))
		{
			return false;
		}
		FString LtModeName, LtModeDisp;
		double LtModeNum = -1.0;
		(*LtModeValObj)->TryGetStringField(TEXT("name"), LtModeName);
		(*LtModeValObj)->TryGetStringField(TEXT("display_name"), LtModeDisp);
		(*LtModeValObj)->TryGetNumberField(TEXT("value"), LtModeNum);
		if (!Test.TestTrue(TEXT("GPU Readback Lifetime Mode has non-empty canonical name"), !LtModeName.IsEmpty())
			|| !Test.TestEqual(TEXT("GPU Readback Lifetime Mode display name matches Direct Set"), LtModeDisp, FString(TEXT("Direct Set")))
			|| !Test.TestEqual(TEXT("GPU Readback Lifetime Mode value matches 0"), static_cast<int64>(LtModeNum), static_cast<int64>(0)))
		{
			return false;
		}
		bool bFoundLtChoice = false;
		for (const FInspectedChoice& Choice : RbLtMode.EnumChoices)
		{
			if (Choice.Name.Equals(LtModeName, ESearchCase::IgnoreCase) || Choice.DisplayName.Equals(TEXT("Direct Set"), ESearchCase::IgnoreCase))
			{
				bFoundLtChoice = true;
				break;
			}
		}
		if (!Test.TestTrue(TEXT("GPU Readback Lifetime Mode matched in enum_choices"), bFoundLtChoice))
		{
			return false;
		}

		FInspectedInput RbGravSpace;
		if (!FindModuleInputLocal(FinalInspection, EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("GravityForce"), TEXT("Coordinate Space"), RbGravSpace)
			|| !Test.TestEqual(TEXT("GPU Readback Gravity Space write_type is enum"), RbGravSpace.WriteType, FString(TEXT("enum")))
			|| !Test.TestEqual(TEXT("GPU Readback Gravity Space source is static_switch_pin"), RbGravSpace.Source, FString(TEXT("static_switch_pin"))))
		{
			return false;
		}
		const TSharedPtr<FJsonObject>* GravSpaceValObj = nullptr;
		if (!Test.TestTrue(TEXT("GPU Readback Gravity Space value is object"), RbGravSpace.Value.IsValid() && RbGravSpace.Value->TryGetObject(GravSpaceValObj) && GravSpaceValObj != nullptr))
		{
			return false;
		}
		FString GravSpaceName, GravSpaceDisp;
		double GravSpaceNum = -1.0;
		(*GravSpaceValObj)->TryGetStringField(TEXT("name"), GravSpaceName);
		(*GravSpaceValObj)->TryGetStringField(TEXT("display_name"), GravSpaceDisp);
		(*GravSpaceValObj)->TryGetNumberField(TEXT("value"), GravSpaceNum);
		if (!Test.TestTrue(TEXT("GPU Readback Gravity Space canonical name non-empty"), !GravSpaceName.IsEmpty())
			|| !Test.TestEqual(TEXT("GPU Readback Gravity Space display name is World"), GravSpaceDisp, FString(TEXT("World")))
			|| !Test.TestEqual(TEXT("GPU Readback Gravity Space value is 1 (World)"), static_cast<int64>(GravSpaceNum), static_cast<int64>(1)))
		{
			return false;
		}
		bool bFoundGravChoice = false;
		for (const FInspectedChoice& Choice : RbGravSpace.EnumChoices)
		{
			if (Choice.Value == 1 && (Choice.DisplayName.Equals(TEXT("World"), ESearchCase::IgnoreCase) || Choice.Name.Equals(GravSpaceName, ESearchCase::IgnoreCase)))
			{
				bFoundGravChoice = true;
				break;
			}
		}
		if (!Test.TestTrue(TEXT("GPU Readback Gravity Space matched World in enum_choices"), bFoundGravChoice))
		{
			return false;
		}

		FInspectedInput RbSpawnRate;
		double RbSpawnRateVal = 0.0;
		if (!FindModuleInputLocal(FinalInspection, EmitterInstanceName, TEXT("EmitterUpdate"), TEXT("SpawnRate"), TEXT("SpawnRate"), RbSpawnRate)
			|| !Test.TestTrue(TEXT("GPU Readback SpawnRate has number"), RbSpawnRate.Value.IsValid() && RbSpawnRate.Value->TryGetNumber(RbSpawnRateVal))
			|| !Test.TestEqual(TEXT("GPU Readback SpawnRate value matches 60.0"), RbSpawnRateVal, 60.0))
		{
			return false;
		}
		FInspectedInput RbLifetime;
		double RbLifetimeVal = 0.0;
		if (!FindModuleInputLocal(FinalInspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime"), RbLifetime)
			|| !Test.TestTrue(TEXT("GPU Readback Lifetime has number"), RbLifetime.Value.IsValid() && RbLifetime.Value->TryGetNumber(RbLifetimeVal))
			|| !Test.TestEqual(TEXT("GPU Readback Lifetime value matches 5.0"), RbLifetimeVal, 5.0))
		{
			return false;
		}
		FInspectedInput RbDrag;
		double RbDragVal = 0.0;
		if (!FindModuleInputLocal(FinalInspection, EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("Drag"), TEXT("Drag"), RbDrag)
			|| !Test.TestTrue(TEXT("GPU Readback Drag has number"), RbDrag.Value.IsValid() && RbDrag.Value->TryGetNumber(RbDragVal))
			|| !Test.TestEqual(TEXT("GPU Readback Drag value matches DragVal"), RbDragVal, DragVal))
		{
			return false;
		}
		FInspectedInput RbGrav;
		const TSharedPtr<FJsonObject>* RbGravObj = nullptr;
		double RbGravX = -1.0, RbGravY = -1.0, RbGravZ = -1.0;
		if (!FindModuleInputLocal(FinalInspection, EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("GravityForce"), TEXT("Gravity"), RbGrav)
			|| !Test.TestTrue(TEXT("GPU Readback Gravity is object"), RbGrav.Value.IsValid() && RbGrav.Value->TryGetObject(RbGravObj) && RbGravObj != nullptr)
			|| !Test.TestTrue(TEXT("GPU Readback Gravity has x field"), (*RbGravObj)->TryGetNumberField(TEXT("x"), RbGravX))
			|| !Test.TestTrue(TEXT("GPU Readback Gravity has y field"), (*RbGravObj)->TryGetNumberField(TEXT("y"), RbGravY))
			|| !Test.TestTrue(TEXT("GPU Readback Gravity has z field"), (*RbGravObj)->TryGetNumberField(TEXT("z"), RbGravZ))
			|| !Test.TestEqual(TEXT("GPU Readback Gravity X matches 0.0"), RbGravX, 0.0)
			|| !Test.TestEqual(TEXT("GPU Readback Gravity Y matches 0.0"), RbGravY, 0.0)
			|| !Test.TestEqual(TEXT("GPU Readback Gravity Z matches"), RbGravZ, GravityZ))
		{
			return false;
		}

		// Flush, Invalidate, and Wait for GPU Compilation
		{
			FNiagaraSystemUpdateContext UpdateCtx(System, true);
		}
		System->EnsureFullyLoaded();
		System->WaitForCompilationComplete(/*bIncludingGPUShaders=*/true, /*bShowProgress=*/false);

		if (!Test.TestFalse(TEXT("GPU: No outstanding compilation requests (including GPU shaders)"), System->HasOutstandingCompilationRequests(/*bIncludingGPUShaders=*/true)))
		{
			Test.AddError(TEXT("GPU shader compilation timed out or has outstanding requests."));
			return false;
		}
		if (!Test.TestTrue(TEXT("GPU: System IsReadyToRun returns true"), System->IsReadyToRun()))
		{
			Test.AddError(TEXT("System IsReadyToRun returned false for GPUComputeSim system."));
			return false;
		}

		// Assert GPUComputeSim and script readiness
		if (!Test.TestTrue(TEXT("GPU: System has emitter handles"), System->GetEmitterHandles().Num() > 0)) return false;
		const FVersionedNiagaraEmitterData* EmitterData = System->GetEmitterHandles()[0].GetEmitterData();
		if (!Test.TestNotNull(TEXT("GPU: EmitterData valid"), EmitterData)) return false;
		if (!Test.TestEqual(TEXT("GPU: Emitter SimTarget is GPUComputeSim"), EmitterData->SimTarget, ENiagaraSimTarget::GPUComputeSim)) return false;

		const UNiagaraScript* PartSpawn = EmitterData->SpawnScriptProps.Script;
		const UNiagaraScript* PartUpdate = EmitterData->UpdateScriptProps.Script;
		const UNiagaraScript* GpuScript = EmitterData->GetGPUComputeScript();
		if (!Test.TestNotNull(TEXT("GPU: PartSpawn script valid"), PartSpawn) ||
			!Test.TestNotNull(TEXT("GPU: PartUpdate script valid"), PartUpdate) ||
			!Test.TestNotNull(TEXT("GPU: GpuScript valid"), GpuScript)) return false;

		Test.TestEqual(TEXT("GPU: PartSpawn compile status is NCS_UpToDate"), PartSpawn->GetLastCompileStatus(), ENiagaraScriptCompileStatus::NCS_UpToDate);
		Test.TestEqual(TEXT("GPU: PartUpdate compile status is NCS_UpToDate"), PartUpdate->GetLastCompileStatus(), ENiagaraScriptCompileStatus::NCS_UpToDate);

		Test.TestTrue(TEXT("GPU: GpuScript CanBeRunOnGpu"), GpuScript->CanBeRunOnGpu());
		Test.TestEqual(TEXT("GPU: GpuScript compile status is NCS_UpToDate"), GpuScript->GetLastCompileStatus(), ENiagaraScriptCompileStatus::NCS_UpToDate);
		Test.TestTrue(TEXT("GPU: GpuScript IsReadyToRun GPUComputeSim"), GpuScript->IsReadyToRun(ENiagaraSimTarget::GPUComputeSim));

		OutSys = System;
		return true;
	}

	inline bool SimulateAndCapture(
		FAutomationTestBase& Test,
		UWorld* World,
		FPreviewScene& PreviewScene,
		FNiagaraGpuComputeDispatchInterface* Dispatch,
		UNiagaraSystem* Sys,
		const FString& EmitterInstanceName,
		const TCHAR* PhaseLabel,
		FGpuCaptureResult& OutRes,
		bool bCaptureColor = false)
	{
		TStrongObjectPtr<UNiagaraComponent> Comp(NewObject<UNiagaraComponent>(World));
		Comp->SetAsset(Sys);
		Comp->SetForceSolo(true);
		Comp->bAutoActivate = false;
		PreviewScene.AddComponent(Comp.Get(), FTransform::Identity);
		Comp->Activate(true);

		bool bCleanedUp = false;
		auto PerformCleanup = [&]()
		{
			if (bCleanedUp) return;
			bCleanedUp = true;
			if (Comp.IsValid())
			{
				Comp->DeactivateImmediate();
				Comp->DestroyInstance();
				Test.TestFalse(*FString::Printf(TEXT("[%s] Cleanup: SystemInstanceController is destroyed after DestroyInstance"), PhaseLabel),
					Comp->GetSystemInstanceController().IsValid());
				PreviewScene.RemoveComponent(Comp.Get());
				World->Tick(LEVELTICK_All, 0.0f);
				FlushRenderingCommands();
			}
		};

		ON_SCOPE_EXIT
		{
			PerformCleanup();
		};

		// Require Controller exists per phase before ticks
		const auto InitController = Comp->GetSystemInstanceController();
		if (!Test.TestTrue(*FString::Printf(TEXT("[%s] SystemInstanceController exists before ticks"), PhaseLabel), InitController.IsValid()))
		{
			return false;
		}

		constexpr int32 SimTicks = 20;
		constexpr float SimDt = 1.0f / 30.0f;
		for (int32 TickIdx = 1; TickIdx <= SimTicks; ++TickIdx)
		{
			Comp->AdvanceSimulation(1, SimDt);
			const auto TickController = Comp->GetSystemInstanceController();
			if (!Test.TestTrue(*FString::Printf(TEXT("[%s] Controller valid at tick %d"), PhaseLabel, TickIdx), TickController.IsValid()))
			{
				return false;
			}
			TickController->WaitForConcurrentTickAndFinalize();
			FlushRenderingCommands();
			if (Dispatch)
			{
				Dispatch->FlushAndWait_GameThread();
			}
		}

		// Capture using UNiagaraSimCache with strong object reference
		TStrongObjectPtr<UNiagaraSimCache> SimCache(NewObject<UNiagaraSimCache>(GetTransientPackage()));
		FNiagaraSimCacheCreateParameters CacheParams = FNiagaraSimCacheCreateParameters::CreateForDebugging();
		if (!Test.TestTrue(*FString::Printf(TEXT("[%s] SimCache BeginWrite succeeds"), PhaseLabel), SimCache->BeginWrite(CacheParams, Comp.Get())))
		{
			return false;
		}
		const bool bWriteFrameOk = SimCache->WriteFrame(Comp.Get());
		const bool bEndWriteOk = SimCache->EndWrite();
		if (!Test.TestTrue(*FString::Printf(TEXT("[%s] SimCache WriteFrame succeeds"), PhaseLabel), bWriteFrameOk) ||
			!Test.TestTrue(*FString::Printf(TEXT("[%s] SimCache EndWrite succeeds"), PhaseLabel), bEndWriteOk))
		{
			return false;
		}

		// Explicit teardown of component and assert controller release fail-closed
		PerformCleanup();

		// Validate exactly 1 cache frame
		if (!Test.TestEqual(*FString::Printf(TEXT("[%s] SimCache has exactly 1 frame"), PhaseLabel), SimCache->GetNumFrames(), 1))
		{
			return false;
		}

		// Read attributes from SimCache
		const FName EmitterFName(*EmitterInstanceName);
		const int32 EmitterIdx = SimCache->GetEmitterIndex(EmitterFName);
		if (!Test.TestTrue(*FString::Printf(TEXT("[%s] Emitter found in SimCache"), PhaseLabel), EmitterIdx != INDEX_NONE))
		{
			return false;
		}

		OutRes.InstanceCount = SimCache->GetEmitterNumInstances(EmitterIdx, 0);
		if (!Test.TestTrue(*FString::Printf(TEXT("[%s] GPU particle count > 0"), PhaseLabel), OutRes.InstanceCount > 0))
		{
			return false;
		}

		SimCache->ReadPositionAttribute(OutRes.Positions, FName("Position"), EmitterFName, false, 0);
		SimCache->ReadVectorAttribute(OutRes.Velocities, FName("Velocity"), EmitterFName, 0);
		SimCache->ReadFloatAttribute(OutRes.Ages, FName("Age"), EmitterFName, 0);
		SimCache->ReadFloatAttribute(OutRes.Lifetimes, FName("Lifetime"), EmitterFName, 0);

		if (!Test.TestEqual(*FString::Printf(TEXT("[%s] Positions array length matches count"), PhaseLabel), OutRes.Positions.Num(), OutRes.InstanceCount) ||
			!Test.TestEqual(*FString::Printf(TEXT("[%s] Velocities array length matches count"), PhaseLabel), OutRes.Velocities.Num(), OutRes.InstanceCount) ||
			!Test.TestEqual(*FString::Printf(TEXT("[%s] Ages array length matches count"), PhaseLabel), OutRes.Ages.Num(), OutRes.InstanceCount) ||
			!Test.TestEqual(*FString::Printf(TEXT("[%s] Lifetimes array length matches count"), PhaseLabel), OutRes.Lifetimes.Num(), OutRes.InstanceCount))
		{
			return false;
		}

		if (bCaptureColor)
		{
			OutRes.Colors.Reset();
			SimCache->ReadColorAttribute(OutRes.Colors, FName("Color"), EmitterFName, 0);
			if (!Test.TestEqual(*FString::Printf(TEXT("[%s] Colors array length matches count"), PhaseLabel), OutRes.Colors.Num(), OutRes.InstanceCount))
			{
				return false;
			}
			for (int32 i = 0; i < OutRes.InstanceCount; ++i)
			{
				const FLinearColor& Col = OutRes.Colors[i];
				if (!FMath::IsFinite(Col.R) || !FMath::IsFinite(Col.G) || !FMath::IsFinite(Col.B) || !FMath::IsFinite(Col.A))
				{
					Test.AddError(FString::Printf(TEXT("[%s] Particle %d has non-finite Color (R=%f, G=%f, B=%f, A=%f)"), PhaseLabel, i, Col.R, Col.G, Col.B, Col.A));
					return false;
				}
			}
		}

		double SumZ = 0.0;
		double SumVz = 0.0;
		for (int32 i = 0; i < OutRes.InstanceCount; ++i)
		{
			const FVector& Pos = OutRes.Positions[i];
			const FVector& Vel = OutRes.Velocities[i];
			const float Age = OutRes.Ages[i];
			const float Lt = OutRes.Lifetimes[i];
			if (!FMath::IsFinite(Pos.X) || !FMath::IsFinite(Pos.Y) || !FMath::IsFinite(Pos.Z) ||
				!FMath::IsFinite(Vel.X) || !FMath::IsFinite(Vel.Y) || !FMath::IsFinite(Vel.Z) ||
				!FMath::IsFinite(Age) || !FMath::IsFinite(Lt))
			{
				Test.AddError(FString::Printf(TEXT("[%s] Particle %d has non-finite attributes"), PhaseLabel, i));
				return false;
			}
			SumZ += Pos.Z;
			SumVz += Vel.Z;
		}
		OutRes.MeanZ = SumZ / OutRes.InstanceCount;
		OutRes.MeanVz = SumVz / OutRes.InstanceCount;

		return true;
	}
} // namespace VFXForgeNiagaraNativeChainGpuCommon

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNativeChainGpuSimTest,
	"VFXForge.Niagara.NativeChainGpuSimulation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNativeChainGpuSimTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeNiagaraNativeChainTest;

	// 1. RHI & Environment Pre-flight
	if (!TestTrue(TEXT("RHI Pre-flight: Engine can render (FApp::CanEverRender)"), FApp::CanEverRender()))
	{
		AddError(TEXT("Engine cannot render (CanEverRender == false); cannot execute GPU compute simulation."));
		return false;
	}
	if (!TestTrue(TEXT("RHI Pre-flight: GDynamicRHI is valid"), GDynamicRHI != nullptr))
	{
		AddError(TEXT("GDynamicRHI is null."));
		return false;
	}
	const FString RHIName = GDynamicRHI->GetName();
	AddInfo(FString::Printf(TEXT("RHI Pre-flight: Active RHI='%s', FeatureLevel=%d"), *RHIName, static_cast<int32>(GMaxRHIFeatureLevel)));
	if (!TestTrue(TEXT("RHI Pre-flight: Feature level supports SM5 or SM6"), GMaxRHIFeatureLevel >= ERHIFeatureLevel::SM5))
	{
		AddError(FString::Printf(TEXT("Insufficient RHI feature level (%d) for GPU compute simulation."), static_cast<int32>(GMaxRHIFeatureLevel)));
		return false;
	}

	FNativeChainFixture Fixture;
	const FString EmitterInstanceName = TEXT("GPUChain");

	FPreviewScene PreviewScene;
	UWorld* World = PreviewScene.GetWorld();
	if (!TestNotNull(TEXT("Preview world exists"), World)) return false;
	if (!World->FXSystem)
	{
		World->CreateFXSystem();
	}

	FNiagaraGpuComputeDispatchInterface* Dispatch = FNiagaraGpuComputeDispatchInterface::Get(World);
	if (!TestNotNull(TEXT("FNiagaraGpuComputeDispatchInterface exists for World"), Dispatch))
	{
		return false;
	}

	using namespace VFXForgeNiagaraNativeChainGpuCommon;

	// 2. Assemble Active System: Gravity = -980.0, Drag = 0.5
	UNiagaraSystem* ActiveSys = nullptr;
	if (!AssembleGpuSystem(*this, Fixture, TEXT("NS_GpuActive"), TEXT("NE_GpuActive"), EmitterInstanceName, -980.0, 0.5, ActiveSys))
	{
		return false;
	}

	// 3. Assemble Independent Control System: Gravity = 0.0, Drag = 0.5
	UNiagaraSystem* ControlSys = nullptr;
	if (!AssembleGpuSystem(*this, Fixture, TEXT("NS_GpuControl"), TEXT("NE_GpuControl"), EmitterInstanceName, 0.0, 0.5, ControlSys))
	{
		return false;
	}

	// 4. Simulate and capture Active system
	FGpuCaptureResult ActiveRes;
	if (!SimulateAndCapture(*this, World, PreviewScene, Dispatch, ActiveSys, EmitterInstanceName, TEXT("Active-Gravity"), ActiveRes))
	{
		return false;
	}

	// 5. Simulate and capture Control system
	FGpuCaptureResult ControlRes;
	if (!SimulateAndCapture(*this, World, PreviewScene, Dispatch, ControlSys, EmitterInstanceName, TEXT("Control-ZeroGravity"), ControlRes))
	{
		return false;
	}

	// Re-assert SimTarget is GPUComputeSim after simulation and capture
	TestEqual(TEXT("Active emitter remains GPUComputeSim post-capture"),
		ActiveSys->GetEmitterHandles()[0].GetEmitterData()->SimTarget, ENiagaraSimTarget::GPUComputeSim);
	TestEqual(TEXT("Control emitter remains GPUComputeSim post-capture"),
		ControlSys->GetEmitterHandles()[0].GetEmitterData()->SimTarget, ENiagaraSimTarget::GPUComputeSim);

	// Assert matching non-empty counts across Active and Control
	if (!TestEqual(TEXT("Active and Control instance counts match"), ActiveRes.InstanceCount, ControlRes.InstanceCount)
		|| !TestTrue(TEXT("Instance count is positive"), ActiveRes.InstanceCount > 0))
	{
		return false;
	}

	// Verify all Lifetimes match authored 5.0s within tolerance 0.01s
	for (int32 i = 0; i < ActiveRes.InstanceCount; ++i)
	{
		if (!TestTrue(*FString::Printf(TEXT("Active particle %d Lifetime is 5.0 (%.3f)"), i, ActiveRes.Lifetimes[i]),
				FMath::IsNearlyEqual(ActiveRes.Lifetimes[i], 5.0f, 0.01f)) ||
			!TestTrue(*FString::Printf(TEXT("Control particle %d Lifetime is 5.0 (%.3f)"), i, ControlRes.Lifetimes[i]),
				FMath::IsNearlyEqual(ControlRes.Lifetimes[i], 5.0f, 0.01f)))
		{
			return false;
		}
	}

	// Copy and sort Age arrays to compare distributions without assuming GPU index identity
	TArray<float> SortedActiveAges = ActiveRes.Ages;
	TArray<float> SortedControlAges = ControlRes.Ages;
	SortedActiveAges.Sort();
	SortedControlAges.Sort();

	float MaxAgeDelta = 0.0f;
	double SumActiveAge = 0.0;
	double SumControlAge = 0.0;
	for (int32 i = 0; i < ActiveRes.InstanceCount; ++i)
	{
		const float ActAge = SortedActiveAges[i];
		const float CtrlAge = SortedControlAges[i];

		if (!TestTrue(*FString::Printf(TEXT("Sorted Active Age %d in [0, 5.0) (%.4f)"), i, ActAge), ActAge >= 0.0f && ActAge < 5.0f) ||
			!TestTrue(*FString::Printf(TEXT("Sorted Control Age %d in [0, 5.0) (%.4f)"), i, CtrlAge), CtrlAge >= 0.0f && CtrlAge < 5.0f))
		{
			return false;
		}

		const float Delta = FMath::Abs(ActAge - CtrlAge);
		MaxAgeDelta = FMath::Max(MaxAgeDelta, Delta);
		if (!TestTrue(*FString::Printf(TEXT("Sorted Age %d delta <= 1e-3s (Act=%.4f, Ctrl=%.4f, diff=%.6f)"), i, ActAge, CtrlAge, Delta),
				Delta <= 1e-3f))
		{
			return false;
		}
		SumActiveAge += ActAge;
		SumControlAge += CtrlAge;
	}

	const double MeanActiveAge = SumActiveAge / ActiveRes.InstanceCount;
	const double MeanControlAge = SumControlAge / ControlRes.InstanceCount;
	AddInfo(FString::Printf(TEXT("Age distribution comparability: Count=%d, MaxAgeDelta=%.6fs (tolerance <= 1e-3s), MeanActiveAge=%.4fs, MeanControlAge=%.4fs, ActiveAgeRange=[%.4f, %.4f], ControlAgeRange=[%.4f, %.4f]"),
		ActiveRes.InstanceCount, MaxAgeDelta, MeanActiveAge, MeanControlAge,
		SortedActiveAges[0], SortedActiveAges.Last(),
		SortedControlAges[0], SortedControlAges.Last()));

	// Rule out mean cancellation on Control system: every single particle Position and Velocity XYZ must be near zero
	for (int32 i = 0; i < ControlRes.InstanceCount; ++i)
	{
		const FVector& Pos = ControlRes.Positions[i];
		const FVector& Vel = ControlRes.Velocities[i];
		constexpr double Tolerance = 0.01;
		if (!TestTrue(*FString::Printf(TEXT("Control particle %d Pos X near zero (|%.4f| < 0.01)"), i, Pos.X), FMath::Abs(Pos.X) < Tolerance) ||
			!TestTrue(*FString::Printf(TEXT("Control particle %d Pos Y near zero (|%.4f| < 0.01)"), i, Pos.Y), FMath::Abs(Pos.Y) < Tolerance) ||
			!TestTrue(*FString::Printf(TEXT("Control particle %d Pos Z near zero (|%.4f| < 0.01)"), i, Pos.Z), FMath::Abs(Pos.Z) < Tolerance) ||
			!TestTrue(*FString::Printf(TEXT("Control particle %d Vel X near zero (|%.4f| < 0.01)"), i, Vel.X), FMath::Abs(Vel.X) < Tolerance) ||
			!TestTrue(*FString::Printf(TEXT("Control particle %d Vel Y near zero (|%.4f| < 0.01)"), i, Vel.Y), FMath::Abs(Vel.Y) < Tolerance) ||
			!TestTrue(*FString::Printf(TEXT("Control particle %d Vel Z near zero (|%.4f| < 0.01)"), i, Vel.Z), FMath::Abs(Vel.Z) < Tolerance))
		{
			AddError(FString::Printf(TEXT("Control particle %d exceeds zero-state tolerance: Pos=(%.4f, %.4f, %.4f), Vel=(%.4f, %.4f, %.4f)"),
				i, Pos.X, Pos.Y, Pos.Z, Vel.X, Vel.Y, Vel.Z));
			return false;
		}
	}
	AddInfo(FString::Printf(TEXT("Measured zeroControl state: all %d Control particles have |Pos XYZ| < 0.01 cm and |Vel XYZ| < 0.01 cm/s (ruling out mean cancellation; reflects measured default zero-state, not universal initial condition proof)."),
		ControlRes.InstanceCount));

	// Physical & numerical response assertions (coarse smoke response, not solver accuracy or Drag-independent proof)
	TestTrue(*FString::Printf(TEXT("Control Mean Vz is near zero (|%.2f| < 2.0)"), ControlRes.MeanVz),
		FMath::Abs(ControlRes.MeanVz) < 2.0);
	TestTrue(*FString::Printf(TEXT("Control Mean Z is near zero (|%.2f| < 2.0)"), ControlRes.MeanZ),
		FMath::Abs(ControlRes.MeanZ) < 2.0);

	TestTrue(*FString::Printf(TEXT("Active Mean Vz is significantly negative (%.2f < -20.0)"), ActiveRes.MeanVz),
		ActiveRes.MeanVz < -20.0);
	TestTrue(*FString::Printf(TEXT("Active Mean Z is significantly negative (%.2f < -10.0)"), ActiveRes.MeanZ),
		ActiveRes.MeanZ < -10.0);

	TestTrue(*FString::Printf(TEXT("Active Mean Vz (%.2f) is substantially lower than Control (%.2f)"), ActiveRes.MeanVz, ControlRes.MeanVz),
		ActiveRes.MeanVz < (ControlRes.MeanVz - 20.0));
	TestTrue(*FString::Printf(TEXT("Active Mean Z (%.2f) is substantially lower than Control (%.2f)"), ActiveRes.MeanZ, ControlRes.MeanZ),
		ActiveRes.MeanZ < (ControlRes.MeanZ - 10.0));

	AddInfo(FString::Printf(TEXT("[GPU_SMOKE_SUCCESS] Active GPU particles=%d (MeanVz=%.2f, MeanZ=%.2f) vs Control GPU particles=%d (MeanVz=%.2f, MeanZ=%.2f). Confirmed GPUComputeSim shader readiness, dispatch, finite readback, and physical gravity acceleration response."),
		ActiveRes.InstanceCount, ActiveRes.MeanVz, ActiveRes.MeanZ,
		ControlRes.InstanceCount, ControlRes.MeanVz, ControlRes.MeanZ));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNativeChainGpuParamMutationTest,
	"VFXForge.Niagara.NativeChainGpuParameterMutation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNativeChainGpuParamMutationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeNiagaraNativeChainTest;
	using namespace VFXForgeNiagaraNativeChainGpuCommon;

	// 1. RHI & Environment Pre-flight
	if (!TestTrue(TEXT("RHI Pre-flight: Engine can render (FApp::CanEverRender)"), FApp::CanEverRender()))
	{
		AddError(TEXT("Engine cannot render (CanEverRender == false); cannot execute GPU compute simulation."));
		return false;
	}
	if (!TestTrue(TEXT("RHI Pre-flight: GDynamicRHI is valid"), GDynamicRHI != nullptr))
	{
		AddError(TEXT("GDynamicRHI is null."));
		return false;
	}
	const FString RHIName = GDynamicRHI->GetName();
	AddInfo(FString::Printf(TEXT("RHI Pre-flight: Active RHI='%s', FeatureLevel=%d"), *RHIName, static_cast<int32>(GMaxRHIFeatureLevel)));
	if (!TestTrue(TEXT("RHI Pre-flight: Feature level supports SM5 or SM6"), GMaxRHIFeatureLevel >= ERHIFeatureLevel::SM5))
	{
		AddError(FString::Printf(TEXT("Insufficient RHI feature level (%d) for GPU compute simulation."), static_cast<int32>(GMaxRHIFeatureLevel)));
		return false;
	}

	FNativeChainFixture Fixture;
	const FString EmitterInstanceName = TEXT("GPUChain");

	FPreviewScene PreviewScene;
	UWorld* World = PreviewScene.GetWorld();
	if (!TestNotNull(TEXT("Preview world exists"), World)) return false;
	if (!World->FXSystem)
	{
		World->CreateFXSystem();
	}

	FNiagaraGpuComputeDispatchInterface* Dispatch = FNiagaraGpuComputeDispatchInterface::Get(World);
	if (!TestNotNull(TEXT("FNiagaraGpuComputeDispatchInterface exists for World"), Dispatch))
	{
		return false;
	}

	// 2. Assemble Active system (Baseline Gravity = -980.0, Drag = 0.5)
	UNiagaraSystem* ActiveSys = nullptr;
	if (!AssembleGpuSystem(*this, Fixture, TEXT("NS_GpuParamActive"), TEXT("NE_GpuParamActive"), EmitterInstanceName, -980.0, 0.5, ActiveSys))
	{
		return false;
	}

	// 3. Assemble Independent Control system (Directly assembled Zero Gravity = 0.0, Drag = 0.5)
	UNiagaraSystem* ControlSys = nullptr;
	if (!AssembleGpuSystem(*this, Fixture, TEXT("NS_GpuParamControl"), TEXT("NE_GpuParamControl"), EmitterInstanceName, 0.0, 0.5, ControlSys))
	{
		return false;
	}

	const FString ActiveSysPackage = Fixture.ScratchFolder / TEXT("NS_GpuParamActive");
	const FString ActiveSysPath = ActiveSysPackage + TEXT(".NS_GpuParamActive");

	FVFXForgeNiagaraInspection::FModuleInputQuery Query;
	Query.AssetPath = ActiveSysPath;
	Query.EmitterName = EmitterInstanceName;
	Query.MaxModules = 64;
	Query.MaxInputsPerModule = 128;

	// Phase 1 (Baseline): Simulate Active with FRESH component 1 -> Measure Phase 1
	FGpuCaptureResult Phase1Res;
	if (!SimulateAndCapture(*this, World, PreviewScene, Dispatch, ActiveSys, EmitterInstanceName, TEXT("Active-Phase1-Baseline"), Phase1Res))
	{
		return false;
	}

	// Phase 2 (Mutation): Mutate Gravity to (0, 0, 0)
	// Query input to get canonical input name
	TSharedPtr<FJsonObject> PreMutateInspection;
	if (!TestTrue(TEXT("Phase 2 ReadModuleInputs before mutate succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, PreMutateInspection)))
	{
		return false;
	}
	FInspectedInput GravInput;
	if (!FindModuleInputInInspection(*this, PreMutateInspection, EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("GravityForce"), TEXT("Gravity"), GravInput))
	{
		return false;
	}

	TSharedRef<FJsonObject> ZeroGravObj = MakeShared<FJsonObject>();
	ZeroGravObj->SetNumberField(TEXT("x"), 0.0);
	ZeroGravObj->SetNumberField(TEXT("y"), 0.0);
	ZeroGravObj->SetNumberField(TEXT("z"), 0.0);
	FString AuthorErr;
	if (!TestTrue(TEXT("Phase 2 Author Gravity = (0, 0, 0) succeeds"),
		AuthorModuleInput(ActiveSysPath, EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("GravityForce"), GravInput.Name, TEXT("vec3"), MakeShared<FJsonValueObject>(ZeroGravObj), AuthorErr)))
	{
		return false;
	}

	// Flush, Invalidate, and Wait for GPU Compilation
	{
		FNiagaraSystemUpdateContext UpdateCtx(ActiveSys, true);
	}
	ActiveSys->EnsureFullyLoaded();
	ActiveSys->WaitForCompilationComplete(/*bIncludingGPUShaders=*/true, /*bShowProgress=*/false);
	if (!TestFalse(TEXT("Phase 2: No outstanding compilation requests (including GPU shaders)"), ActiveSys->HasOutstandingCompilationRequests(/*bIncludingGPUShaders=*/true))
		|| !TestTrue(TEXT("Phase 2: System IsReadyToRun returns true"), ActiveSys->IsReadyToRun()))
	{
		return false;
	}

	// Fresh public readbacks after mutation (fail-closed)
	TSharedPtr<FJsonObject> Phase2Inspection;
	if (!TestTrue(TEXT("Phase 2 ReadModuleInputs post-mutate succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Phase2Inspection)))
	{
		return false;
	}

	FInspectedInput RbGrav2;
	const TSharedPtr<FJsonObject>* Grav2Obj = nullptr;
	double Grav2X = -1.0, Grav2Y = -1.0, Grav2Z = -1.0;
	if (!FindModuleInputInInspection(*this, Phase2Inspection, EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("GravityForce"), TEXT("Gravity"), RbGrav2)
		|| !TestTrue(TEXT("Phase 2 RbGrav2 is object"), RbGrav2.Value.IsValid() && RbGrav2.Value->TryGetObject(Grav2Obj) && Grav2Obj != nullptr)
		|| !TestTrue(TEXT("Phase 2 RbGrav2 has x"), (*Grav2Obj)->TryGetNumberField(TEXT("x"), Grav2X))
		|| !TestTrue(TEXT("Phase 2 RbGrav2 has y"), (*Grav2Obj)->TryGetNumberField(TEXT("y"), Grav2Y))
		|| !TestTrue(TEXT("Phase 2 RbGrav2 has z"), (*Grav2Obj)->TryGetNumberField(TEXT("z"), Grav2Z))
		|| !TestEqual(TEXT("Phase 2 Gravity X is 0"), Grav2X, 0.0)
		|| !TestEqual(TEXT("Phase 2 Gravity Y is 0"), Grav2Y, 0.0)
		|| !TestEqual(TEXT("Phase 2 Gravity Z is 0"), Grav2Z, 0.0))
	{
		return false;
	}

	// Verify unchanged scalars
	FInspectedInput RbSpawnRate2, RbLifetime2, RbDrag2;
	double ValSR2 = 0.0, ValLt2 = 0.0, ValDrag2 = 0.0;
	if (!FindModuleInputInInspection(*this, Phase2Inspection, EmitterInstanceName, TEXT("EmitterUpdate"), TEXT("SpawnRate"), TEXT("SpawnRate"), RbSpawnRate2)
		|| !TestTrue(TEXT("Phase 2 RbSpawnRate2 number"), RbSpawnRate2.Value.IsValid() && RbSpawnRate2.Value->TryGetNumber(ValSR2))
		|| !TestEqual(TEXT("Phase 2 SpawnRate == 60.0"), ValSR2, 60.0)
		|| !FindModuleInputInInspection(*this, Phase2Inspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime"), RbLifetime2)
		|| !TestTrue(TEXT("Phase 2 RbLifetime2 number"), RbLifetime2.Value.IsValid() && RbLifetime2.Value->TryGetNumber(ValLt2))
		|| !TestEqual(TEXT("Phase 2 Lifetime == 5.0"), ValLt2, 5.0)
		|| !FindModuleInputInInspection(*this, Phase2Inspection, EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("Drag"), TEXT("Drag"), RbDrag2)
		|| !TestTrue(TEXT("Phase 2 RbDrag2 number"), RbDrag2.Value.IsValid() && RbDrag2.Value->TryGetNumber(ValDrag2))
		|| !TestEqual(TEXT("Phase 2 Drag == 0.5"), ValDrag2, 0.5))
	{
		return false;
	}

	// Simulate mutated system with FRESH component 2 -> Measure Phase 2
	FGpuCaptureResult Phase2Res;
	if (!SimulateAndCapture(*this, World, PreviewScene, Dispatch, ActiveSys, EmitterInstanceName, TEXT("Active-Phase2-MutatedZero"), Phase2Res))
	{
		return false;
	}

	// Phase 3 (Restoration): Mutate Gravity back to (0, 0, -980.0)
	TSharedRef<FJsonObject> RestoredGravObj = MakeShared<FJsonObject>();
	RestoredGravObj->SetNumberField(TEXT("x"), 0.0);
	RestoredGravObj->SetNumberField(TEXT("y"), 0.0);
	RestoredGravObj->SetNumberField(TEXT("z"), -980.0);
	if (!TestTrue(TEXT("Phase 3 Author Gravity = (0, 0, -980) succeeds"),
		AuthorModuleInput(ActiveSysPath, EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("GravityForce"), GravInput.Name, TEXT("vec3"), MakeShared<FJsonValueObject>(RestoredGravObj), AuthorErr)))
	{
		return false;
	}

	// Flush, Invalidate, and Wait for GPU Compilation
	{
		FNiagaraSystemUpdateContext UpdateCtx(ActiveSys, true);
	}
	ActiveSys->EnsureFullyLoaded();
	ActiveSys->WaitForCompilationComplete(/*bIncludingGPUShaders=*/true, /*bShowProgress=*/false);
	if (!TestFalse(TEXT("Phase 3: No outstanding compilation requests (including GPU shaders)"), ActiveSys->HasOutstandingCompilationRequests(/*bIncludingGPUShaders=*/true))
		|| !TestTrue(TEXT("Phase 3: System IsReadyToRun returns true"), ActiveSys->IsReadyToRun()))
	{
		return false;
	}

	// Fresh public readbacks after restoration (fail-closed)
	TSharedPtr<FJsonObject> Phase3Inspection;
	if (!TestTrue(TEXT("Phase 3 ReadModuleInputs post-restore succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Phase3Inspection)))
	{
		return false;
	}

	FInspectedInput RbGrav3;
	const TSharedPtr<FJsonObject>* Grav3Obj = nullptr;
	double Grav3X = -1.0, Grav3Y = -1.0, Grav3Z = 0.0;
	if (!FindModuleInputInInspection(*this, Phase3Inspection, EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("GravityForce"), TEXT("Gravity"), RbGrav3)
		|| !TestTrue(TEXT("Phase 3 RbGrav3 is object"), RbGrav3.Value.IsValid() && RbGrav3.Value->TryGetObject(Grav3Obj) && Grav3Obj != nullptr)
		|| !TestTrue(TEXT("Phase 3 RbGrav3 has x"), (*Grav3Obj)->TryGetNumberField(TEXT("x"), Grav3X))
		|| !TestTrue(TEXT("Phase 3 RbGrav3 has y"), (*Grav3Obj)->TryGetNumberField(TEXT("y"), Grav3Y))
		|| !TestTrue(TEXT("Phase 3 RbGrav3 has z"), (*Grav3Obj)->TryGetNumberField(TEXT("z"), Grav3Z))
		|| !TestEqual(TEXT("Phase 3 Gravity X is 0"), Grav3X, 0.0)
		|| !TestEqual(TEXT("Phase 3 Gravity Y is 0"), Grav3Y, 0.0)
		|| !TestEqual(TEXT("Phase 3 Gravity Z is -980.0"), Grav3Z, -980.0))
	{
		return false;
	}

	FInspectedInput RbSpawnRate3, RbLifetime3, RbDrag3;
	double ValSR3 = 0.0, ValLt3 = 0.0, ValDrag3 = 0.0;
	if (!FindModuleInputInInspection(*this, Phase3Inspection, EmitterInstanceName, TEXT("EmitterUpdate"), TEXT("SpawnRate"), TEXT("SpawnRate"), RbSpawnRate3)
		|| !TestTrue(TEXT("Phase 3 RbSpawnRate3 number"), RbSpawnRate3.Value.IsValid() && RbSpawnRate3.Value->TryGetNumber(ValSR3))
		|| !TestEqual(TEXT("Phase 3 SpawnRate == 60.0"), ValSR3, 60.0)
		|| !FindModuleInputInInspection(*this, Phase3Inspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime"), RbLifetime3)
		|| !TestTrue(TEXT("Phase 3 RbLifetime3 number"), RbLifetime3.Value.IsValid() && RbLifetime3.Value->TryGetNumber(ValLt3))
		|| !TestEqual(TEXT("Phase 3 Lifetime == 5.0"), ValLt3, 5.0)
		|| !FindModuleInputInInspection(*this, Phase3Inspection, EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("Drag"), TEXT("Drag"), RbDrag3)
		|| !TestTrue(TEXT("Phase 3 RbDrag3 number"), RbDrag3.Value.IsValid() && RbDrag3.Value->TryGetNumber(ValDrag3))
		|| !TestEqual(TEXT("Phase 3 Drag == 0.5"), ValDrag3, 0.5))
	{
		return false;
	}

	// Simulate restored system with FRESH component 3 -> Measure Phase 3
	FGpuCaptureResult Phase3Res;
	if (!SimulateAndCapture(*this, World, PreviewScene, Dispatch, ActiveSys, EmitterInstanceName, TEXT("Active-Phase3-Restored"), Phase3Res))
	{
		return false;
	}

	// Independent Control Simulation
	FGpuCaptureResult ControlRes;
	if (!SimulateAndCapture(*this, World, PreviewScene, Dispatch, ControlSys, EmitterInstanceName, TEXT("Control-ZeroGravity"), ControlRes))
	{
		return false;
	}

	// Re-assert SimTarget is GPUComputeSim after all simulation runs
	TestEqual(TEXT("Active emitter remains GPUComputeSim post-capture"),
		ActiveSys->GetEmitterHandles()[0].GetEmitterData()->SimTarget, ENiagaraSimTarget::GPUComputeSim);
	TestEqual(TEXT("Control emitter remains GPUComputeSim post-capture"),
		ControlSys->GetEmitterHandles()[0].GetEmitterData()->SimTarget, ENiagaraSimTarget::GPUComputeSim);

	// Assert instance counts match and are positive across all 4 runs
	if (!TestEqual(TEXT("Phase 1 count matches Control"), Phase1Res.InstanceCount, ControlRes.InstanceCount) ||
		!TestEqual(TEXT("Phase 2 count matches Control"), Phase2Res.InstanceCount, ControlRes.InstanceCount) ||
		!TestEqual(TEXT("Phase 3 count matches Control"), Phase3Res.InstanceCount, ControlRes.InstanceCount) ||
		!TestTrue(TEXT("Instance count is positive"), ControlRes.InstanceCount > 0))
	{
		return false;
	}

	const int32 Count = ControlRes.InstanceCount;

	// Verify Lifetimes match 5.0s (+-0.01s) across all 4 runs
	for (int32 i = 0; i < Count; ++i)
	{
		if (!TestTrue(*FString::Printf(TEXT("Phase 1 particle %d Lifetime is 5.0"), i), FMath::IsNearlyEqual(Phase1Res.Lifetimes[i], 5.0f, 0.01f)) ||
			!TestTrue(*FString::Printf(TEXT("Phase 2 particle %d Lifetime is 5.0"), i), FMath::IsNearlyEqual(Phase2Res.Lifetimes[i], 5.0f, 0.01f)) ||
			!TestTrue(*FString::Printf(TEXT("Phase 3 particle %d Lifetime is 5.0"), i), FMath::IsNearlyEqual(Phase3Res.Lifetimes[i], 5.0f, 0.01f)) ||
			!TestTrue(*FString::Printf(TEXT("Control particle %d Lifetime is 5.0"), i), FMath::IsNearlyEqual(ControlRes.Lifetimes[i], 5.0f, 0.01f)))
		{
			return false;
		}
	}

	// Copy and sort Age arrays to compare distributions pairwise
	TArray<float> SortedP1Ages = Phase1Res.Ages;
	TArray<float> SortedP2Ages = Phase2Res.Ages;
	TArray<float> SortedP3Ages = Phase3Res.Ages;
	TArray<float> SortedCtrlAges = ControlRes.Ages;
	SortedP1Ages.Sort();
	SortedP2Ages.Sort();
	SortedP3Ages.Sort();
	SortedCtrlAges.Sort();

	float MaxP1Delta = 0.0f, MaxP2Delta = 0.0f, MaxP3Delta = 0.0f;
	for (int32 i = 0; i < Count; ++i)
	{
		const float P1Age = SortedP1Ages[i];
		const float P2Age = SortedP2Ages[i];
		const float P3Age = SortedP3Ages[i];
		const float CtrlAge = SortedCtrlAges[i];

		if (!TestTrue(TEXT("P1 Age in [0, 5.0)"), P1Age >= 0.0f && P1Age < 5.0f) ||
			!TestTrue(TEXT("P2 Age in [0, 5.0)"), P2Age >= 0.0f && P2Age < 5.0f) ||
			!TestTrue(TEXT("P3 Age in [0, 5.0)"), P3Age >= 0.0f && P3Age < 5.0f) ||
			!TestTrue(TEXT("Ctrl Age in [0, 5.0)"), CtrlAge >= 0.0f && CtrlAge < 5.0f))
		{
			return false;
		}

		const float D1 = FMath::Abs(P1Age - CtrlAge);
		const float D2 = FMath::Abs(P2Age - CtrlAge);
		const float D3 = FMath::Abs(P3Age - CtrlAge);
		MaxP1Delta = FMath::Max(MaxP1Delta, D1);
		MaxP2Delta = FMath::Max(MaxP2Delta, D2);
		MaxP3Delta = FMath::Max(MaxP3Delta, D3);

		if (!TestTrue(*FString::Printf(TEXT("Sorted Age %d P1 delta <= 1e-3s (diff=%.6f)"), i, D1), D1 <= 1e-3f) ||
			!TestTrue(*FString::Printf(TEXT("Sorted Age %d P2 delta <= 1e-3s (diff=%.6f)"), i, D2), D2 <= 1e-3f) ||
			!TestTrue(*FString::Printf(TEXT("Sorted Age %d P3 delta <= 1e-3s (diff=%.6f)"), i, D3), D3 <= 1e-3f))
		{
			return false;
		}
	}

	AddInfo(FString::Printf(TEXT("Age distribution comparability across 4 runs: Count=%d, MaxP1Delta=%.6fs, MaxP2Delta=%.6fs, MaxP3Delta=%.6fs (all <= 1e-3s)."),
		Count, MaxP1Delta, MaxP2Delta, MaxP3Delta));

	// Per-particle zero check on Control AND Phase 2
	constexpr double ZeroTol = 0.01;
	for (int32 i = 0; i < Count; ++i)
	{
		const FVector& cPos = ControlRes.Positions[i];
		const FVector& cVel = ControlRes.Velocities[i];
		if (!TestTrue(*FString::Printf(TEXT("Control particle %d Pos X near zero"), i), FMath::Abs(cPos.X) < ZeroTol) ||
			!TestTrue(*FString::Printf(TEXT("Control particle %d Pos Y near zero"), i), FMath::Abs(cPos.Y) < ZeroTol) ||
			!TestTrue(*FString::Printf(TEXT("Control particle %d Pos Z near zero"), i), FMath::Abs(cPos.Z) < ZeroTol) ||
			!TestTrue(*FString::Printf(TEXT("Control particle %d Vel X near zero"), i), FMath::Abs(cVel.X) < ZeroTol) ||
			!TestTrue(*FString::Printf(TEXT("Control particle %d Vel Y near zero"), i), FMath::Abs(cVel.Y) < ZeroTol) ||
			!TestTrue(*FString::Printf(TEXT("Control particle %d Vel Z near zero"), i), FMath::Abs(cVel.Z) < ZeroTol))
		{
			AddError(FString::Printf(TEXT("Control particle %d exceeds zero-state tolerance"), i));
			return false;
		}

		const FVector& p2Pos = Phase2Res.Positions[i];
		const FVector& p2Vel = Phase2Res.Velocities[i];
		if (!TestTrue(*FString::Printf(TEXT("Phase 2 particle %d Pos X near zero"), i), FMath::Abs(p2Pos.X) < ZeroTol) ||
			!TestTrue(*FString::Printf(TEXT("Phase 2 particle %d Pos Y near zero"), i), FMath::Abs(p2Pos.Y) < ZeroTol) ||
			!TestTrue(*FString::Printf(TEXT("Phase 2 particle %d Pos Z near zero"), i), FMath::Abs(p2Pos.Z) < ZeroTol) ||
			!TestTrue(*FString::Printf(TEXT("Phase 2 particle %d Vel X near zero"), i), FMath::Abs(p2Vel.X) < ZeroTol) ||
			!TestTrue(*FString::Printf(TEXT("Phase 2 particle %d Vel Y near zero"), i), FMath::Abs(p2Vel.Y) < ZeroTol) ||
			!TestTrue(*FString::Printf(TEXT("Phase 2 particle %d Vel Z near zero"), i), FMath::Abs(p2Vel.Z) < ZeroTol))
		{
			AddError(FString::Printf(TEXT("Phase 2 particle %d exceeds zero-state tolerance"), i));
			return false;
		}
	}
	AddInfo(FString::Printf(TEXT("Per-particle zero check: 100%% of %d particles in Control and Phase 2 have |Pos XYZ| < 0.01 cm and |Vel XYZ| < 0.01 cm/s."), Count));

	// Coarse physical response assertions
	// Control and Phase 2 near zero (< 2.0 cm/s, < 2.0 cm)
	TestTrue(*FString::Printf(TEXT("Control Mean Vz near zero (|%.2f| < 2.0)"), ControlRes.MeanVz), FMath::Abs(ControlRes.MeanVz) < 2.0);
	TestTrue(*FString::Printf(TEXT("Control Mean Z near zero (|%.2f| < 2.0)"), ControlRes.MeanZ), FMath::Abs(ControlRes.MeanZ) < 2.0);
	TestTrue(*FString::Printf(TEXT("Phase 2 Mean Vz near zero (|%.2f| < 2.0)"), Phase2Res.MeanVz), FMath::Abs(Phase2Res.MeanVz) < 2.0);
	TestTrue(*FString::Printf(TEXT("Phase 2 Mean Z near zero (|%.2f| < 2.0)"), Phase2Res.MeanZ), FMath::Abs(Phase2Res.MeanZ) < 2.0);

	// Phase 1 and Phase 3 significantly negative (< -20.0 cm/s, < -10.0 cm)
	TestTrue(*FString::Printf(TEXT("Phase 1 Mean Vz < -20.0 (%.2f)"), Phase1Res.MeanVz), Phase1Res.MeanVz < -20.0);
	TestTrue(*FString::Printf(TEXT("Phase 1 Mean Z < -10.0 (%.2f)"), Phase1Res.MeanZ), Phase1Res.MeanZ < -10.0);
	TestTrue(*FString::Printf(TEXT("Phase 3 Mean Vz < -20.0 (%.2f)"), Phase3Res.MeanVz), Phase3Res.MeanVz < -20.0);
	TestTrue(*FString::Printf(TEXT("Phase 3 Mean Z < -10.0 (%.2f)"), Phase3Res.MeanZ), Phase3Res.MeanZ < -10.0);

	// Phase 1 and Phase 3 vs Control
	TestTrue(*FString::Printf(TEXT("Phase 1 Mean Vz (%.2f) < Control (%.2f) - 20.0"), Phase1Res.MeanVz, ControlRes.MeanVz),
		Phase1Res.MeanVz < (ControlRes.MeanVz - 20.0));
	TestTrue(*FString::Printf(TEXT("Phase 1 Mean Z (%.2f) < Control (%.2f) - 10.0"), Phase1Res.MeanZ, ControlRes.MeanZ),
		Phase1Res.MeanZ < (ControlRes.MeanZ - 10.0));
	TestTrue(*FString::Printf(TEXT("Phase 3 Mean Vz (%.2f) < Control (%.2f) - 20.0"), Phase3Res.MeanVz, ControlRes.MeanVz),
		Phase3Res.MeanVz < (ControlRes.MeanVz - 20.0));
	TestTrue(*FString::Printf(TEXT("Phase 3 Mean Z (%.2f) < Control (%.2f) - 10.0"), Phase3Res.MeanZ, ControlRes.MeanZ),
		Phase3Res.MeanZ < (ControlRes.MeanZ - 10.0));

	// Restoration delta (Phase 3 vs Phase 1)
	const double DeltaMeanVz = FMath::Abs(Phase3Res.MeanVz - Phase1Res.MeanVz);
	const double DeltaMeanZ = FMath::Abs(Phase3Res.MeanZ - Phase1Res.MeanZ);
	TestTrue(*FString::Printf(TEXT("Restoration |Delta Mean Vz| < 5.0 cm/s (actual=%.4f)"), DeltaMeanVz), DeltaMeanVz < 5.0);
	TestTrue(*FString::Printf(TEXT("Restoration |Delta Mean Z| < 2.0 cm (actual=%.4f)"), DeltaMeanZ), DeltaMeanZ < 2.0);

	AddInfo(FString::Printf(TEXT("[GPU_PARAM_MUTATION_SUCCESS] Measured 3-phase parameter mutation cycle on SAME UNiagaraSystem:\n")
		TEXT("  Phase 1 (Baseline -980): MeanVz=%.2f cm/s, MeanZ=%.2f cm, Count=%d\n")
		TEXT("  Phase 2 (Mutated 0):    MeanVz=%.2f cm/s, MeanZ=%.2f cm, Count=%d\n")
		TEXT("  Phase 3 (Restored -980): MeanVz=%.2f cm/s, MeanZ=%.2f cm, Count=%d\n")
		TEXT("  Control (Assembled 0):   MeanVz=%.2f cm/s, MeanZ=%.2f cm, Count=%d\n")
		TEXT("  Restoration Deltas: |Delta Mean Vz|=%.4f cm/s (< 5.0 cm/s), |Delta Mean Z|=%.4f cm (< 2.0 cm)."),
		Phase1Res.MeanVz, Phase1Res.MeanZ, Phase1Res.InstanceCount,
		Phase2Res.MeanVz, Phase2Res.MeanZ, Phase2Res.InstanceCount,
		Phase3Res.MeanVz, Phase3Res.MeanZ, Phase3Res.InstanceCount,
		ControlRes.MeanVz, ControlRes.MeanZ, ControlRes.InstanceCount,
		DeltaMeanVz, DeltaMeanZ));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNativeChainGpuToggleSimTest,
	"VFXForge.Niagara.NativeChainGpuToggleSimulation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNativeChainGpuToggleSimTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeNiagaraNativeChainTest;
	using namespace VFXForgeNiagaraNativeChainGpuCommon;

	// 1. RHI & Environment Pre-flight
	if (!TestTrue(TEXT("RHI Pre-flight: Engine can render (FApp::CanEverRender)"), FApp::CanEverRender()))
	{
		AddError(TEXT("Engine cannot render (CanEverRender == false); cannot execute GPU compute simulation."));
		return false;
	}
	if (!TestTrue(TEXT("RHI Pre-flight: GDynamicRHI is valid"), GDynamicRHI != nullptr))
	{
		AddError(TEXT("GDynamicRHI is null."));
		return false;
	}
	const FString RHIName = GDynamicRHI->GetName();
	AddInfo(FString::Printf(TEXT("RHI Pre-flight: Active RHI='%s', FeatureLevel=%d"), *RHIName, static_cast<int32>(GMaxRHIFeatureLevel)));
	if (!TestTrue(TEXT("RHI Pre-flight: Feature level supports SM5 or SM6"), GMaxRHIFeatureLevel >= ERHIFeatureLevel::SM5))
	{
		AddError(FString::Printf(TEXT("Insufficient RHI feature level (%d) for GPU compute simulation."), static_cast<int32>(GMaxRHIFeatureLevel)));
		return false;
	}

	FNativeChainFixture Fixture;
	const FString EmitterInstanceName = TEXT("GPUChain");

	FPreviewScene PreviewScene;
	UWorld* World = PreviewScene.GetWorld();
	if (!TestNotNull(TEXT("Preview world exists"), World)) return false;
	if (!World->FXSystem)
	{
		World->CreateFXSystem();
	}

	FNiagaraGpuComputeDispatchInterface* Dispatch = FNiagaraGpuComputeDispatchInterface::Get(World);
	if (!TestNotNull(TEXT("FNiagaraGpuComputeDispatchInterface exists for World"), Dispatch))
	{
		return false;
	}

	// 2. Assemble Active system (Baseline Gravity = -980.0, Drag = 0.5)
	UNiagaraSystem* ActiveSys = nullptr;
	if (!AssembleGpuSystem(*this, Fixture, TEXT("NS_GpuToggleActive"), TEXT("NE_GpuToggleActive"), EmitterInstanceName, -980.0, 0.5, ActiveSys))
	{
		return false;
	}

	// 3. Assemble Independent Control system (Directly assembled Zero Gravity = 0.0, Drag = 0.5)
	UNiagaraSystem* ControlSys = nullptr;
	if (!AssembleGpuSystem(*this, Fixture, TEXT("NS_GpuToggleControl"), TEXT("NE_GpuToggleControl"), EmitterInstanceName, 0.0, 0.5, ControlSys))
	{
		return false;
	}

	// Baseline Identity Snapshot on ActiveSys
	if (!TestTrue(TEXT("ActiveSys has emitter handles"), ActiveSys->GetEmitterHandles().Num() > 0)) return false;
	const FGuid BaselineEmitterGuid = ActiveSys->GetEmitterHandles()[0].GetId();
	if (!TestTrue(TEXT("Baseline emitter handle GUID valid"), BaselineEmitterGuid.IsValid())) return false;

	TArray<UNiagaraNodeFunctionCall*> BaselineModules = FNativeChainFixture::ReadStageModulesForSystem(ActiveSys, EmitterInstanceName, ENiagaraScriptUsage::ParticleUpdateScript);
	if (!TestEqual(TEXT("Baseline ParticleUpdate module count is 4"), BaselineModules.Num(), 4)) return false;

	TArray<FGuid> BaselineModuleGuids;
	TArray<FString> BaselineModulePaths;
	for (int32 i = 0; i < BaselineModules.Num(); ++i)
	{
		UNiagaraNodeFunctionCall* ModNode = BaselineModules[i];
		if (!TestNotNull(*FString::Printf(TEXT("Baseline module %d valid"), i), ModNode) ||
			!TestTrue(*FString::Printf(TEXT("Baseline module %d GUID valid"), i), ModNode->NodeGuid.IsValid()) ||
			!TestTrue(*FString::Printf(TEXT("Baseline module %d is enabled"), i), ModNode->IsNodeEnabled()))
		{
			return false;
		}
		BaselineModuleGuids.Add(ModNode->NodeGuid);
		BaselineModulePaths.Add(GetModuleScriptPath(*ModNode));
	}

	const FString ActiveSysPackage = Fixture.ScratchFolder / TEXT("NS_GpuToggleActive");
	const FString ActiveSysPath = ActiveSysPackage + TEXT(".NS_GpuToggleActive");

	FVFXForgeNiagaraInspection::FModuleInputQuery Query;
	Query.AssetPath = ActiveSysPath;
	Query.EmitterName = EmitterInstanceName;
	Query.MaxModules = 64;
	Query.MaxInputsPerModule = 128;

	// Phase 1 (Baseline Enabled): Simulate Active with FRESH component 1 -> Measure Phase 1
	FGpuCaptureResult Phase1Res;
	if (!SimulateAndCapture(*this, World, PreviewScene, Dispatch, ActiveSys, EmitterInstanceName, TEXT("Active-Phase1-BaselineEnabled"), Phase1Res))
	{
		return false;
	}

	// Phase 2 (Disable GravityForce module via public API):
	FString DisableErr;
	if (!TestTrue(TEXT("Phase 2: SetNativeChainModuleEnabled false succeeds"),
		SetNativeChainModuleEnabled(ActiveSysPath, EmitterInstanceName, TEXT("ParticleUpdate"), 1, ModuleGravityForce, false, DisableErr)))
	{
		AddError(FString::Printf(TEXT("Failed to disable module: %s"), *DisableErr));
		return false;
	}

	// Standard post-edit update context, EnsureFullyLoaded, and wait for GPU compilation
	{
		FNiagaraSystemUpdateContext UpdateCtx(ActiveSys, true);
	}
	ActiveSys->EnsureFullyLoaded();
	ActiveSys->WaitForCompilationComplete(/*bIncludingGPUShaders=*/true, /*bShowProgress=*/false);
	if (!TestFalse(TEXT("Phase 2: No outstanding compilation requests (including GPU shaders)"), ActiveSys->HasOutstandingCompilationRequests(/*bIncludingGPUShaders=*/true))
		|| !TestTrue(TEXT("Phase 2: System IsReadyToRun returns true"), ActiveSys->IsReadyToRun()))
	{
		return false;
	}

	// Re-fetch EmitterData and GPU Compute Script after compile (no stale pointers)
	if (!TestTrue(TEXT("Phase 2: ActiveSys has emitter handles"), ActiveSys->GetEmitterHandles().Num() > 0)) return false;
	const FGuid Phase2EmitterGuid = ActiveSys->GetEmitterHandles()[0].GetId();
	if (!TestEqual(TEXT("Phase 2: Emitter handle GUID unchanged"), Phase2EmitterGuid, BaselineEmitterGuid)) return false;

	const FVersionedNiagaraEmitterData* Phase2EmitterData = ActiveSys->GetEmitterHandles()[0].GetEmitterData();
	if (!TestNotNull(TEXT("Phase 2: EmitterData valid"), Phase2EmitterData)
		|| !TestEqual(TEXT("Phase 2: SimTarget is GPUComputeSim"), Phase2EmitterData->SimTarget, ENiagaraSimTarget::GPUComputeSim))
	{
		return false;
	}

	const UNiagaraScript* Phase2GpuScript = Phase2EmitterData->GetGPUComputeScript();
	if (!TestNotNull(TEXT("Phase 2: GPU compute script valid"), Phase2GpuScript)
		|| !TestTrue(TEXT("Phase 2: GPU compute script CanBeRunOnGpu"), Phase2GpuScript->CanBeRunOnGpu())
		|| !TestEqual(TEXT("Phase 2: GPU compute script status is NCS_UpToDate"), Phase2GpuScript->GetLastCompileStatus(), ENiagaraScriptCompileStatus::NCS_UpToDate)
		|| !TestTrue(TEXT("Phase 2: GPU compute script IsReadyToRun GPUComputeSim"), Phase2GpuScript->IsReadyToRun(ENiagaraSimTarget::GPUComputeSim)))
	{
		return false;
	}

	// Re-fetch and verify stage module graph nodes in ParticleUpdate
	TArray<UNiagaraNodeFunctionCall*> Phase2Modules = FNativeChainFixture::ReadStageModulesForSystem(ActiveSys, EmitterInstanceName, ENiagaraScriptUsage::ParticleUpdateScript);
	if (!TestEqual(TEXT("Phase 2: ParticleUpdate module count is 4"), Phase2Modules.Num(), 4)) return false;

	for (int32 i = 0; i < 4; ++i)
	{
		if (!TestNotNull(*FString::Printf(TEXT("Phase 2: Module %d valid"), i), Phase2Modules[i]) ||
			!TestEqual(*FString::Printf(TEXT("Phase 2: Module %d GUID unchanged"), i), Phase2Modules[i]->NodeGuid, BaselineModuleGuids[i]) ||
			!TestEqual(*FString::Printf(TEXT("Phase 2: Module %d script path unchanged"), i), GetModuleScriptPath(*Phase2Modules[i]), BaselineModulePaths[i]))
		{
			return false;
		}
	}
	TestTrue(TEXT("Phase 2: Module 0 (ParticleState) is enabled"), Phase2Modules[0]->IsNodeEnabled());
	TestFalse(TEXT("Phase 2: Module 1 (GravityForce) is disabled"), Phase2Modules[1]->IsNodeEnabled());
	TestTrue(TEXT("Phase 2: Module 2 (Drag) is enabled"), Phase2Modules[2]->IsNodeEnabled());
	TestTrue(TEXT("Phase 2: Module 3 (SolveForces) is enabled"), Phase2Modules[3]->IsNodeEnabled());

	// Public inspection readbacks for Phase 2
	TSharedPtr<FJsonObject> Phase2Inspection;
	if (!TestTrue(TEXT("Phase 2: ReadModuleInputs succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Phase2Inspection)))
	{
		return false;
	}

	TSharedPtr<FJsonObject> GravModJson2;
	if (FindInspectedModule(Phase2Inspection, EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("GravityForce"), GravModJson2))
	{
		bool bModEnabled2 = true;
		if (!TestTrue(TEXT("Phase 2: GravityForce has enabled field in inspection"), GravModJson2->TryGetBoolField(TEXT("enabled"), bModEnabled2))
			|| !TestFalse(TEXT("Phase 2: GravityForce inspection reports enabled == false"), bModEnabled2))
		{
			return false;
		}
	}
	else
	{
		AddError(TEXT("Phase 2: GravityForce module not found in ReadModuleInputs inspection."));
		return false;
	}

	FInspectedInput RbGravDisabled;
	if (VFXForgeNiagaraNativeChainTest::FindModuleInput(Phase2Inspection, EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("GravityForce"), TEXT("Gravity"), RbGravDisabled))
	{
		const TSharedPtr<FJsonObject>* GravValObj = nullptr;
		double GravX = -1.0, GravY = -1.0, GravZ = 0.0;
		if (!TestTrue(TEXT("Phase 2: RbGravDisabled is object"), RbGravDisabled.Value.IsValid() && RbGravDisabled.Value->TryGetObject(GravValObj) && GravValObj != nullptr)
			|| !TestTrue(TEXT("Phase 2: RbGravDisabled has x"), (*GravValObj)->TryGetNumberField(TEXT("x"), GravX))
			|| !TestTrue(TEXT("Phase 2: RbGravDisabled has y"), (*GravValObj)->TryGetNumberField(TEXT("y"), GravY))
			|| !TestTrue(TEXT("Phase 2: RbGravDisabled has z"), (*GravValObj)->TryGetNumberField(TEXT("z"), GravZ))
			|| !TestEqual(TEXT("Phase 2: Preserved Gravity X matches 0.0"), GravX, 0.0)
			|| !TestEqual(TEXT("Phase 2: Preserved Gravity Y matches 0.0"), GravY, 0.0)
			|| !TestEqual(TEXT("Phase 2: Preserved Gravity Z matches -980.0"), GravZ, -980.0))
		{
			return false;
		}
	}
	else
	{
		AddInfo(TEXT("Phase 2: GravityForce inputs omitted from ReadModuleInputs while disabled (bIgnoreDisabled=true in stack traversal)."));
	}

	// Always verify preserved constant directly from UpdateScript rapid iteration parameters with exact native RI variable
	const UNiagaraScript* PartUpdateScript = Phase2EmitterData->UpdateScriptProps.Script;
	if (!VerifyStoredGravityConstant(*this, PartUpdateScript, EmitterInstanceName, -980.0, FName(TEXT("GravityForce"))))
	{
		return false;
	}

	// Verify Lifetime Mode in Phase 2 inspection
	FInspectedInput RbLtMode2;
	if (!FindModuleInputInInspection(*this, Phase2Inspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime Mode"), RbLtMode2)
		|| !TestEqual(TEXT("Phase 2: Lifetime Mode write_type is enum"), RbLtMode2.WriteType, FString(TEXT("enum")))
		|| !TestEqual(TEXT("Phase 2: Lifetime Mode source is static_switch_pin"), RbLtMode2.Source, FString(TEXT("static_switch_pin"))))
	{
		return false;
	}
	const TSharedPtr<FJsonObject>* LtModeValObj2 = nullptr;
	FString LtModeName2, LtModeDisp2;
	double LtModeNum2 = -1.0;
	if (!TestTrue(TEXT("Phase 2: RbLtMode2 is object"), RbLtMode2.Value.IsValid() && RbLtMode2.Value->TryGetObject(LtModeValObj2) && LtModeValObj2 != nullptr)
		|| !TestTrue(TEXT("Phase 2: RbLtMode2 has name"), (*LtModeValObj2)->TryGetStringField(TEXT("name"), LtModeName2))
		|| !TestTrue(TEXT("Phase 2: RbLtMode2 has display_name"), (*LtModeValObj2)->TryGetStringField(TEXT("display_name"), LtModeDisp2))
		|| !TestTrue(TEXT("Phase 2: RbLtMode2 has value"), (*LtModeValObj2)->TryGetNumberField(TEXT("value"), LtModeNum2))
		|| !TestEqual(TEXT("Phase 2: Lifetime Mode display name matches Direct Set"), LtModeDisp2, FString(TEXT("Direct Set")))
		|| !TestEqual(TEXT("Phase 2: Lifetime Mode value matches 0"), static_cast<int64>(LtModeNum2), static_cast<int64>(0)))
	{
		return false;
	}
	bool bFoundLtChoice2 = false;
	for (const FInspectedChoice& Choice : RbLtMode2.EnumChoices)
	{
		if (Choice.Value == 0 && (Choice.DisplayName.Equals(TEXT("Direct Set"), ESearchCase::IgnoreCase) || Choice.Name.Equals(LtModeName2, ESearchCase::IgnoreCase)))
		{
			bFoundLtChoice2 = true;
			break;
		}
	}
	if (!TestTrue(TEXT("Phase 2: Lifetime Mode matched Direct Set in enum_choices"), bFoundLtChoice2))
	{
		return false;
	}

	// Check hidden Coordinate Space pin on disabled GravityForce node in Phase 2
	bool bFoundCoordPin2 = false;
	for (UEdGraphPin* Pin : Phase2Modules[1]->Pins)
	{
		if (Pin && Pin->PinName.ToString().Contains(TEXT("Coordinate Space")))
		{
			bFoundCoordPin2 = true;
			TestTrue(TEXT("Phase 2: Disabled GravityForce Coordinate Space pin default value is World or 1"),
				Pin->DefaultValue.Equals(TEXT("World"), ESearchCase::IgnoreCase) || Pin->DefaultValue.Equals(TEXT("1")));
			break;
		}
	}
	if (!bFoundCoordPin2)
	{
		AddInfo(TEXT("Phase 2: Hidden static-pin resolution public contract unavailable on disabled GravityForce node."));
	}

	// Verify unchanged scalar inputs in Phase 2 inspection
	FInspectedInput RbSpawnRate2, RbLifetime2, RbDrag2;
	double ValSR2 = 0.0, ValLt2 = 0.0, ValDrag2 = 0.0;
	if (!FindModuleInputInInspection(*this, Phase2Inspection, EmitterInstanceName, TEXT("EmitterUpdate"), TEXT("SpawnRate"), TEXT("SpawnRate"), RbSpawnRate2)
		|| !TestTrue(TEXT("Phase 2 RbSpawnRate2 number"), RbSpawnRate2.Value.IsValid() && RbSpawnRate2.Value->TryGetNumber(ValSR2))
		|| !TestEqual(TEXT("Phase 2 SpawnRate == 60.0"), ValSR2, 60.0)
		|| !FindModuleInputInInspection(*this, Phase2Inspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime"), RbLifetime2)
		|| !TestTrue(TEXT("Phase 2 RbLifetime2 number"), RbLifetime2.Value.IsValid() && RbLifetime2.Value->TryGetNumber(ValLt2))
		|| !TestEqual(TEXT("Phase 2 Lifetime == 5.0"), ValLt2, 5.0)
		|| !FindModuleInputInInspection(*this, Phase2Inspection, EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("Drag"), TEXT("Drag"), RbDrag2)
		|| !TestTrue(TEXT("Phase 2 RbDrag2 number"), RbDrag2.Value.IsValid() && RbDrag2.Value->TryGetNumber(ValDrag2))
		|| !TestEqual(TEXT("Phase 2 Drag == 0.5"), ValDrag2, 0.5))
	{
		return false;
	}

	// Simulate disabled system with FRESH component 2 -> Measure Phase 2
	FGpuCaptureResult Phase2Res;
	if (!SimulateAndCapture(*this, World, PreviewScene, Dispatch, ActiveSys, EmitterInstanceName, TEXT("Active-Phase2-DisabledGravity"), Phase2Res))
	{
		return false;
	}

	// Phase 3 (Restore GravityForce to Enabled):
	FString RestoreErr;
	if (!TestTrue(TEXT("Phase 3: SetNativeChainModuleEnabled true succeeds"),
		SetNativeChainModuleEnabled(ActiveSysPath, EmitterInstanceName, TEXT("ParticleUpdate"), 1, ModuleGravityForce, true, RestoreErr)))
	{
		AddError(FString::Printf(TEXT("Failed to restore module: %s"), *RestoreErr));
		return false;
	}

	// Post-edit sync
	{
		FNiagaraSystemUpdateContext UpdateCtx(ActiveSys, true);
	}
	ActiveSys->EnsureFullyLoaded();
	ActiveSys->WaitForCompilationComplete(/*bIncludingGPUShaders=*/true, /*bShowProgress=*/false);
	if (!TestFalse(TEXT("Phase 3: No outstanding compilation requests (including GPU shaders)"), ActiveSys->HasOutstandingCompilationRequests(/*bIncludingGPUShaders=*/true))
		|| !TestTrue(TEXT("Phase 3: System IsReadyToRun returns true"), ActiveSys->IsReadyToRun()))
	{
		return false;
	}

	// Re-fetch EmitterData and GPU Compute Script after compile
	if (!TestTrue(TEXT("Phase 3: ActiveSys has emitter handles"), ActiveSys->GetEmitterHandles().Num() > 0)) return false;
	const FGuid Phase3EmitterGuid = ActiveSys->GetEmitterHandles()[0].GetId();
	if (!TestEqual(TEXT("Phase 3: Emitter handle GUID unchanged"), Phase3EmitterGuid, BaselineEmitterGuid)) return false;

	const FVersionedNiagaraEmitterData* Phase3EmitterData = ActiveSys->GetEmitterHandles()[0].GetEmitterData();
	if (!TestNotNull(TEXT("Phase 3: EmitterData valid"), Phase3EmitterData)
		|| !TestEqual(TEXT("Phase 3: SimTarget is GPUComputeSim"), Phase3EmitterData->SimTarget, ENiagaraSimTarget::GPUComputeSim))
	{
		return false;
	}

	const UNiagaraScript* Phase3GpuScript = Phase3EmitterData->GetGPUComputeScript();
	if (!TestNotNull(TEXT("Phase 3: GPU compute script valid"), Phase3GpuScript)
		|| !TestTrue(TEXT("Phase 3: GPU compute script CanBeRunOnGpu"), Phase3GpuScript->CanBeRunOnGpu())
		|| !TestEqual(TEXT("Phase 3: GPU compute script status is NCS_UpToDate"), Phase3GpuScript->GetLastCompileStatus(), ENiagaraScriptCompileStatus::NCS_UpToDate)
		|| !TestTrue(TEXT("Phase 3: GPU compute script IsReadyToRun GPUComputeSim"), Phase3GpuScript->IsReadyToRun(ENiagaraSimTarget::GPUComputeSim)))
	{
		return false;
	}

	// Re-fetch and verify stage module graph nodes in ParticleUpdate
	TArray<UNiagaraNodeFunctionCall*> Phase3Modules = FNativeChainFixture::ReadStageModulesForSystem(ActiveSys, EmitterInstanceName, ENiagaraScriptUsage::ParticleUpdateScript);
	if (!TestEqual(TEXT("Phase 3: ParticleUpdate module count is 4"), Phase3Modules.Num(), 4)) return false;

	for (int32 i = 0; i < 4; ++i)
	{
		if (!TestNotNull(*FString::Printf(TEXT("Phase 3: Module %d valid"), i), Phase3Modules[i]) ||
			!TestEqual(*FString::Printf(TEXT("Phase 3: Module %d GUID unchanged"), i), Phase3Modules[i]->NodeGuid, BaselineModuleGuids[i]) ||
			!TestEqual(*FString::Printf(TEXT("Phase 3: Module %d script path unchanged"), i), GetModuleScriptPath(*Phase3Modules[i]), BaselineModulePaths[i]) ||
			!TestTrue(*FString::Printf(TEXT("Phase 3: Module %d is enabled"), i), Phase3Modules[i]->IsNodeEnabled()))
		{
			return false;
		}
	}

	// Always verify preserved constant directly from UpdateScript rapid iteration parameters with exact native RI variable
	const UNiagaraScript* Phase3UpdateScript = Phase3EmitterData->UpdateScriptProps.Script;
	if (!VerifyStoredGravityConstant(*this, Phase3UpdateScript, EmitterInstanceName, -980.0, FName(TEXT("GravityForce"))))
	{
		return false;
	}

	// Public inspection readbacks for Phase 3
	TSharedPtr<FJsonObject> Phase3Inspection;
	if (!TestTrue(TEXT("Phase 3: ReadModuleInputs succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Phase3Inspection)))
	{
		return false;
	}

	TSharedPtr<FJsonObject> GravModJson3;
	if (FindInspectedModule(Phase3Inspection, EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("GravityForce"), GravModJson3))
	{
		bool bModEnabled3 = false;
		if (!TestTrue(TEXT("Phase 3: GravityForce has enabled field in inspection"), GravModJson3->TryGetBoolField(TEXT("enabled"), bModEnabled3))
			|| !TestTrue(TEXT("Phase 3: GravityForce inspection reports enabled == true"), bModEnabled3))
		{
			return false;
		}
	}
	else
	{
		AddError(TEXT("Phase 3: GravityForce module not found in ReadModuleInputs inspection."));
		return false;
	}

	FInspectedInput RbGrav3;
	const TSharedPtr<FJsonObject>* Grav3Obj = nullptr;
	double Grav3X = -1.0, Grav3Y = -1.0, Grav3Z = 0.0;
	if (!FindModuleInputInInspection(*this, Phase3Inspection, EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("GravityForce"), TEXT("Gravity"), RbGrav3)
		|| !TestTrue(TEXT("Phase 3 RbGrav3 is object"), RbGrav3.Value.IsValid() && RbGrav3.Value->TryGetObject(Grav3Obj) && Grav3Obj != nullptr)
		|| !TestTrue(TEXT("Phase 3 RbGrav3 has x"), (*Grav3Obj)->TryGetNumberField(TEXT("x"), Grav3X))
		|| !TestTrue(TEXT("Phase 3 RbGrav3 has y"), (*Grav3Obj)->TryGetNumberField(TEXT("y"), Grav3Y))
		|| !TestTrue(TEXT("Phase 3 RbGrav3 has z"), (*Grav3Obj)->TryGetNumberField(TEXT("z"), Grav3Z))
		|| !TestEqual(TEXT("Phase 3 Gravity X is 0"), Grav3X, 0.0)
		|| !TestEqual(TEXT("Phase 3 Gravity Y is 0"), Grav3Y, 0.0)
		|| !TestEqual(TEXT("Phase 3 Gravity Z is -980.0"), Grav3Z, -980.0))
	{
		return false;
	}

	// Verify Lifetime Mode in Phase 3 inspection
	FInspectedInput RbLtMode3;
	if (!FindModuleInputInInspection(*this, Phase3Inspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime Mode"), RbLtMode3)
		|| !TestEqual(TEXT("Phase 3: Lifetime Mode write_type is enum"), RbLtMode3.WriteType, FString(TEXT("enum")))
		|| !TestEqual(TEXT("Phase 3: Lifetime Mode source is static_switch_pin"), RbLtMode3.Source, FString(TEXT("static_switch_pin"))))
	{
		return false;
	}
	const TSharedPtr<FJsonObject>* LtModeValObj3 = nullptr;
	FString LtModeName3, LtModeDisp3;
	double LtModeNum3 = -1.0;
	if (!TestTrue(TEXT("Phase 3: RbLtMode3 is object"), RbLtMode3.Value.IsValid() && RbLtMode3.Value->TryGetObject(LtModeValObj3) && LtModeValObj3 != nullptr)
		|| !TestTrue(TEXT("Phase 3: RbLtMode3 has name"), (*LtModeValObj3)->TryGetStringField(TEXT("name"), LtModeName3))
		|| !TestTrue(TEXT("Phase 3: RbLtMode3 has display_name"), (*LtModeValObj3)->TryGetStringField(TEXT("display_name"), LtModeDisp3))
		|| !TestTrue(TEXT("Phase 3: RbLtMode3 has value"), (*LtModeValObj3)->TryGetNumberField(TEXT("value"), LtModeNum3))
		|| !TestEqual(TEXT("Phase 3: Lifetime Mode display name matches Direct Set"), LtModeDisp3, FString(TEXT("Direct Set")))
		|| !TestEqual(TEXT("Phase 3: Lifetime Mode value matches 0"), static_cast<int64>(LtModeNum3), static_cast<int64>(0)))
	{
		return false;
	}
	bool bFoundLtChoice3 = false;
	for (const FInspectedChoice& Choice : RbLtMode3.EnumChoices)
	{
		if (Choice.Value == 0 && (Choice.DisplayName.Equals(TEXT("Direct Set"), ESearchCase::IgnoreCase) || Choice.Name.Equals(LtModeName3, ESearchCase::IgnoreCase)))
		{
			bFoundLtChoice3 = true;
			break;
		}
	}
	if (!TestTrue(TEXT("Phase 3: Lifetime Mode matched Direct Set in enum_choices"), bFoundLtChoice3))
	{
		return false;
	}

	// Verify Coordinate Space in Phase 3 inspection
	FInspectedInput RbGravSpace3;
	if (!FindModuleInputInInspection(*this, Phase3Inspection, EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("GravityForce"), TEXT("Coordinate Space"), RbGravSpace3)
		|| !TestEqual(TEXT("Phase 3: Gravity Space write_type is enum"), RbGravSpace3.WriteType, FString(TEXT("enum")))
		|| !TestEqual(TEXT("Phase 3: Gravity Space source is static_switch_pin"), RbGravSpace3.Source, FString(TEXT("static_switch_pin"))))
	{
		return false;
	}
	const TSharedPtr<FJsonObject>* GravSpaceValObj3 = nullptr;
	FString GravSpaceName3, GravSpaceDisp3;
	double GravSpaceNum3 = -1.0;
	if (!TestTrue(TEXT("Phase 3: RbGravSpace3 is object"), RbGravSpace3.Value.IsValid() && RbGravSpace3.Value->TryGetObject(GravSpaceValObj3) && GravSpaceValObj3 != nullptr)
		|| !TestTrue(TEXT("Phase 3: RbGravSpace3 has name"), (*GravSpaceValObj3)->TryGetStringField(TEXT("name"), GravSpaceName3))
		|| !TestTrue(TEXT("Phase 3: RbGravSpace3 has display_name"), (*GravSpaceValObj3)->TryGetStringField(TEXT("display_name"), GravSpaceDisp3))
		|| !TestTrue(TEXT("Phase 3: RbGravSpace3 has value"), (*GravSpaceValObj3)->TryGetNumberField(TEXT("value"), GravSpaceNum3))
		|| !TestEqual(TEXT("Phase 3: Gravity Space display name is World"), GravSpaceDisp3, FString(TEXT("World")))
		|| !TestEqual(TEXT("Phase 3: Gravity Space value is 1 (World)"), static_cast<int64>(GravSpaceNum3), static_cast<int64>(1)))
	{
		return false;
	}
	bool bFoundGravChoice3 = false;
	for (const FInspectedChoice& Choice : RbGravSpace3.EnumChoices)
	{
		if (Choice.Value == 1 && (Choice.DisplayName.Equals(TEXT("World"), ESearchCase::IgnoreCase) || Choice.Name.Equals(GravSpaceName3, ESearchCase::IgnoreCase)))
		{
			bFoundGravChoice3 = true;
			break;
		}
	}
	if (!TestTrue(TEXT("Phase 3: Gravity Space matched World in enum_choices"), bFoundGravChoice3))
	{
		return false;
	}

	FInspectedInput RbSpawnRate3, RbLifetime3, RbDrag3;
	double ValSR3 = 0.0, ValLt3 = 0.0, ValDrag3 = 0.0;
	if (!FindModuleInputInInspection(*this, Phase3Inspection, EmitterInstanceName, TEXT("EmitterUpdate"), TEXT("SpawnRate"), TEXT("SpawnRate"), RbSpawnRate3)
		|| !TestTrue(TEXT("Phase 3 RbSpawnRate3 number"), RbSpawnRate3.Value.IsValid() && RbSpawnRate3.Value->TryGetNumber(ValSR3))
		|| !TestEqual(TEXT("Phase 3 SpawnRate == 60.0"), ValSR3, 60.0)
		|| !FindModuleInputInInspection(*this, Phase3Inspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime"), RbLifetime3)
		|| !TestTrue(TEXT("Phase 3 RbLifetime3 number"), RbLifetime3.Value.IsValid() && RbLifetime3.Value->TryGetNumber(ValLt3))
		|| !TestEqual(TEXT("Phase 3 Lifetime == 5.0"), ValLt3, 5.0)
		|| !FindModuleInputInInspection(*this, Phase3Inspection, EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("Drag"), TEXT("Drag"), RbDrag3)
		|| !TestTrue(TEXT("Phase 3 RbDrag3 number"), RbDrag3.Value.IsValid() && RbDrag3.Value->TryGetNumber(ValDrag3))
		|| !TestEqual(TEXT("Phase 3 Drag == 0.5"), ValDrag3, 0.5))
	{
		return false;
	}

	// Simulate restored system with FRESH component 3 -> Measure Phase 3
	FGpuCaptureResult Phase3Res;
	if (!SimulateAndCapture(*this, World, PreviewScene, Dispatch, ActiveSys, EmitterInstanceName, TEXT("Active-Phase3-RestoredGravity"), Phase3Res))
	{
		return false;
	}

	// Independent Control Simulation
	FGpuCaptureResult ControlRes;
	if (!SimulateAndCapture(*this, World, PreviewScene, Dispatch, ControlSys, EmitterInstanceName, TEXT("Control-ZeroGravity"), ControlRes))
	{
		return false;
	}

	// Re-assert SimTarget is GPUComputeSim after all simulation runs
	TestEqual(TEXT("Active emitter remains GPUComputeSim post-capture"),
		ActiveSys->GetEmitterHandles()[0].GetEmitterData()->SimTarget, ENiagaraSimTarget::GPUComputeSim);
	TestEqual(TEXT("Control emitter remains GPUComputeSim post-capture"),
		ControlSys->GetEmitterHandles()[0].GetEmitterData()->SimTarget, ENiagaraSimTarget::GPUComputeSim);

	// Rigorous comparisons across all 4 runs
	const int32 Count = Phase1Res.InstanceCount;
	if (!TestTrue(TEXT("Phase 1 GPU particle count > 0"), Count > 0) ||
		!TestEqual(TEXT("Phase 2 particle count matches Phase 1"), Phase2Res.InstanceCount, Count) ||
		!TestEqual(TEXT("Phase 3 particle count matches Phase 1"), Phase3Res.InstanceCount, Count) ||
		!TestEqual(TEXT("Control particle count matches Phase 1"), ControlRes.InstanceCount, Count))
	{
		AddError(FString::Printf(TEXT("Instance count mismatch across runs: P1=%d, P2=%d, P3=%d, Ctrl=%d"),
			Phase1Res.InstanceCount, Phase2Res.InstanceCount, Phase3Res.InstanceCount, ControlRes.InstanceCount));
		return false;
	}

	// Lifetime consistency: 5.0s on all particles
	for (int32 i = 0; i < Count; ++i)
	{
		if (!TestTrue(*FString::Printf(TEXT("Phase 1 particle %d Lifetime == 5.0"), i), FMath::IsNearlyEqual(Phase1Res.Lifetimes[i], 5.0f, 0.01f)) ||
			!TestTrue(*FString::Printf(TEXT("Phase 2 particle %d Lifetime == 5.0"), i), FMath::IsNearlyEqual(Phase2Res.Lifetimes[i], 5.0f, 0.01f)) ||
			!TestTrue(*FString::Printf(TEXT("Phase 3 particle %d Lifetime == 5.0"), i), FMath::IsNearlyEqual(Phase3Res.Lifetimes[i], 5.0f, 0.01f)) ||
			!TestTrue(*FString::Printf(TEXT("Control particle %d Lifetime == 5.0"), i), FMath::IsNearlyEqual(ControlRes.Lifetimes[i], 5.0f, 0.01f)))
		{
			return false;
		}
	}

	// Age distribution comparability
	TArray<float> P1SortedAges = Phase1Res.Ages;
	TArray<float> P2SortedAges = Phase2Res.Ages;
	TArray<float> P3SortedAges = Phase3Res.Ages;
	TArray<float> CtrlSortedAges = ControlRes.Ages;
	P1SortedAges.Sort();
	P2SortedAges.Sort();
	P3SortedAges.Sort();
	CtrlSortedAges.Sort();

	float MaxP1Delta = 0.0f;
	float MaxP2Delta = 0.0f;
	float MaxP3Delta = 0.0f;
	for (int32 i = 0; i < Count; ++i)
	{
		const float P1Age = P1SortedAges[i];
		const float P2Age = P2SortedAges[i];
		const float P3Age = P3SortedAges[i];
		const float CtrlAge = CtrlSortedAges[i];
		const float D1 = FMath::Abs(P1Age - CtrlAge);
		const float D2 = FMath::Abs(P2Age - CtrlAge);
		const float D3 = FMath::Abs(P3Age - CtrlAge);
		MaxP1Delta = FMath::Max(MaxP1Delta, D1);
		MaxP2Delta = FMath::Max(MaxP2Delta, D2);
		MaxP3Delta = FMath::Max(MaxP3Delta, D3);

		if (!TestTrue(*FString::Printf(TEXT("Sorted Age %d P1 delta <= 1e-3s (diff=%.6f)"), i, D1), D1 <= 1e-3f) ||
			!TestTrue(*FString::Printf(TEXT("Sorted Age %d P2 delta <= 1e-3s (diff=%.6f)"), i, D2), D2 <= 1e-3f) ||
			!TestTrue(*FString::Printf(TEXT("Sorted Age %d P3 delta <= 1e-3s (diff=%.6f)"), i, D3), D3 <= 1e-3f))
		{
			return false;
		}
	}

	AddInfo(FString::Printf(TEXT("Age distribution comparability across 4 runs: Count=%d, MaxP1Delta=%.6fs, MaxP2Delta=%.6fs, MaxP3Delta=%.6fs (all <= 1e-3s)."),
		Count, MaxP1Delta, MaxP2Delta, MaxP3Delta));

	// Per-particle zero check on Control AND Phase 2
	constexpr double ZeroTol = 0.01;
	for (int32 i = 0; i < Count; ++i)
	{
		const FVector& cPos = ControlRes.Positions[i];
		const FVector& cVel = ControlRes.Velocities[i];
		if (!TestTrue(*FString::Printf(TEXT("Control particle %d Pos X near zero"), i), FMath::Abs(cPos.X) < ZeroTol) ||
			!TestTrue(*FString::Printf(TEXT("Control particle %d Pos Y near zero"), i), FMath::Abs(cPos.Y) < ZeroTol) ||
			!TestTrue(*FString::Printf(TEXT("Control particle %d Pos Z near zero"), i), FMath::Abs(cPos.Z) < ZeroTol) ||
			!TestTrue(*FString::Printf(TEXT("Control particle %d Vel X near zero"), i), FMath::Abs(cVel.X) < ZeroTol) ||
			!TestTrue(*FString::Printf(TEXT("Control particle %d Vel Y near zero"), i), FMath::Abs(cVel.Y) < ZeroTol) ||
			!TestTrue(*FString::Printf(TEXT("Control particle %d Vel Z near zero"), i), FMath::Abs(cVel.Z) < ZeroTol))
		{
			AddError(FString::Printf(TEXT("Control particle %d exceeds zero-state tolerance"), i));
			return false;
		}

		const FVector& p2Pos = Phase2Res.Positions[i];
		const FVector& p2Vel = Phase2Res.Velocities[i];
		if (!TestTrue(*FString::Printf(TEXT("Phase 2 particle %d Pos X near zero"), i), FMath::Abs(p2Pos.X) < ZeroTol) ||
			!TestTrue(*FString::Printf(TEXT("Phase 2 particle %d Pos Y near zero"), i), FMath::Abs(p2Pos.Y) < ZeroTol) ||
			!TestTrue(*FString::Printf(TEXT("Phase 2 particle %d Pos Z near zero"), i), FMath::Abs(p2Pos.Z) < ZeroTol) ||
			!TestTrue(*FString::Printf(TEXT("Phase 2 particle %d Vel X near zero"), i), FMath::Abs(p2Vel.X) < ZeroTol) ||
			!TestTrue(*FString::Printf(TEXT("Phase 2 particle %d Vel Y near zero"), i), FMath::Abs(p2Vel.Y) < ZeroTol) ||
			!TestTrue(*FString::Printf(TEXT("Phase 2 particle %d Vel Z near zero"), i), FMath::Abs(p2Vel.Z) < ZeroTol))
		{
			AddError(FString::Printf(TEXT("Phase 2 particle %d exceeds zero-state tolerance"), i));
			return false;
		}
	}
	AddInfo(FString::Printf(TEXT("Per-particle zero check: 100%% of %d particles in Control and Phase 2 have |Pos XYZ| < 0.01 cm and |Vel XYZ| < 0.01 cm/s."), Count));

	// Coarse physical response assertions
	// Control and Phase 2 near zero (< 2.0 cm/s, < 2.0 cm)
	TestTrue(*FString::Printf(TEXT("Control Mean Vz near zero (|%.2f| < 2.0)"), ControlRes.MeanVz), FMath::Abs(ControlRes.MeanVz) < 2.0);
	TestTrue(*FString::Printf(TEXT("Control Mean Z near zero (|%.2f| < 2.0)"), ControlRes.MeanZ), FMath::Abs(ControlRes.MeanZ) < 2.0);
	TestTrue(*FString::Printf(TEXT("Phase 2 Mean Vz near zero (|%.2f| < 2.0)"), Phase2Res.MeanVz), FMath::Abs(Phase2Res.MeanVz) < 2.0);
	TestTrue(*FString::Printf(TEXT("Phase 2 Mean Z near zero (|%.2f| < 2.0)"), Phase2Res.MeanZ), FMath::Abs(Phase2Res.MeanZ) < 2.0);

	// Phase 1 and Phase 3 significantly negative (< -20.0 cm/s, < -10.0 cm)
	TestTrue(*FString::Printf(TEXT("Phase 1 Mean Vz < -20.0 (%.2f)"), Phase1Res.MeanVz), Phase1Res.MeanVz < -20.0);
	TestTrue(*FString::Printf(TEXT("Phase 1 Mean Z < -10.0 (%.2f)"), Phase1Res.MeanZ), Phase1Res.MeanZ < -10.0);
	TestTrue(*FString::Printf(TEXT("Phase 3 Mean Vz < -20.0 (%.2f)"), Phase3Res.MeanVz), Phase3Res.MeanVz < -20.0);
	TestTrue(*FString::Printf(TEXT("Phase 3 Mean Z < -10.0 (%.2f)"), Phase3Res.MeanZ), Phase3Res.MeanZ < -10.0);

	// Phase 1 and Phase 3 vs Control
	TestTrue(*FString::Printf(TEXT("Phase 1 Mean Vz (%.2f) < Control (%.2f) - 20.0"), Phase1Res.MeanVz, ControlRes.MeanVz),
		Phase1Res.MeanVz < (ControlRes.MeanVz - 20.0));
	TestTrue(*FString::Printf(TEXT("Phase 1 Mean Z (%.2f) < Control (%.2f) - 10.0"), Phase1Res.MeanZ, ControlRes.MeanZ),
		Phase1Res.MeanZ < (ControlRes.MeanZ - 10.0));
	TestTrue(*FString::Printf(TEXT("Phase 3 Mean Vz (%.2f) < Control (%.2f) - 20.0"), Phase3Res.MeanVz, ControlRes.MeanVz),
		Phase3Res.MeanVz < (ControlRes.MeanVz - 20.0));
	TestTrue(*FString::Printf(TEXT("Phase 3 Mean Z (%.2f) < Control (%.2f) - 10.0"), Phase3Res.MeanZ, ControlRes.MeanZ),
		Phase3Res.MeanZ < (ControlRes.MeanZ - 10.0));

	// Restoration delta (Phase 3 vs Phase 1)
	const double DeltaMeanVz = FMath::Abs(Phase3Res.MeanVz - Phase1Res.MeanVz);
	const double DeltaMeanZ = FMath::Abs(Phase3Res.MeanZ - Phase1Res.MeanZ);
	TestTrue(*FString::Printf(TEXT("Restoration |Delta Mean Vz| < 5.0 cm/s (actual=%.4f)"), DeltaMeanVz), DeltaMeanVz < 5.0);
	TestTrue(*FString::Printf(TEXT("Restoration |Delta Mean Z| < 2.0 cm (actual=%.4f)"), DeltaMeanZ), DeltaMeanZ < 2.0);

	AddInfo(FString::Printf(TEXT("[GPU_TOGGLE_SIM_SUCCESS] Measured 3-phase toggle cycle on SAME UNiagaraSystem:\n")
		TEXT("  Phase 1 (Baseline Enabled):  MeanVz=%.2f cm/s, MeanZ=%.2f cm, Count=%d\n")
		TEXT("  Phase 2 (Disabled Gravity):  MeanVz=%.2f cm/s, MeanZ=%.2f cm, Count=%d\n")
		TEXT("  Phase 3 (Restored Enabled):  MeanVz=%.2f cm/s, MeanZ=%.2f cm, Count=%d\n")
		TEXT("  Control (Assembled Zero):    MeanVz=%.2f cm/s, MeanZ=%.2f cm, Count=%d\n")
		TEXT("  Restoration Deltas: |Delta Mean Vz|=%.4f cm/s (< 5.0 cm/s), |Delta Mean Z|=%.4f cm (< 2.0 cm)."),
		Phase1Res.MeanVz, Phase1Res.MeanZ, Phase1Res.InstanceCount,
		Phase2Res.MeanVz, Phase2Res.MeanZ, Phase2Res.InstanceCount,
		Phase3Res.MeanVz, Phase3Res.MeanZ, Phase3Res.InstanceCount,
		ControlRes.MeanVz, ControlRes.MeanZ, ControlRes.InstanceCount,
		DeltaMeanVz, DeltaMeanZ));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNativeChainGpuStructureSimTest,
	"VFXForge.Niagara.NativeChainGpuStructureSimulation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNativeChainGpuStructureSimTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeNiagaraNativeChainTest;
	using namespace VFXForgeNiagaraNativeChainGpuCommon;

	// 1. RHI & Environment Pre-flight
	if (!TestTrue(TEXT("RHI Pre-flight: Engine can render (FApp::CanEverRender)"), FApp::CanEverRender()))
	{
		AddError(TEXT("Engine cannot render (CanEverRender == false); cannot execute GPU compute simulation."));
		return false;
	}
	if (!TestTrue(TEXT("RHI Pre-flight: GDynamicRHI is valid"), GDynamicRHI != nullptr))
	{
		AddError(TEXT("GDynamicRHI is null."));
		return false;
	}
	const FString RHIName = GDynamicRHI->GetName();
	AddInfo(FString::Printf(TEXT("RHI Pre-flight: Active RHI='%s', FeatureLevel=%d"), *RHIName, static_cast<int32>(GMaxRHIFeatureLevel)));
	if (!TestTrue(TEXT("RHI Pre-flight: Feature level supports SM5 or SM6"), GMaxRHIFeatureLevel >= ERHIFeatureLevel::SM5))
	{
		AddError(FString::Printf(TEXT("Insufficient RHI feature level (%d) for GPU compute simulation."), static_cast<int32>(GMaxRHIFeatureLevel)));
		return false;
	}

	FNativeChainFixture Fixture;
	const FString EmitterInstanceName = TEXT("GPUChain");

	FPreviewScene PreviewScene;
	UWorld* World = PreviewScene.GetWorld();
	if (!TestNotNull(TEXT("Preview world exists"), World)) return false;
	if (!World->FXSystem)
	{
		World->CreateFXSystem();
	}

	FNiagaraGpuComputeDispatchInterface* Dispatch = FNiagaraGpuComputeDispatchInterface::Get(World);
	if (!TestNotNull(TEXT("FNiagaraGpuComputeDispatchInterface exists for World"), Dispatch))
	{
		return false;
	}

	// 2. Assemble Active system (Baseline Gravity = -980.0, Drag = 0.5)
	UNiagaraSystem* ActiveSys = nullptr;
	if (!AssembleGpuSystem(*this, Fixture, TEXT("NS_GpuStructureActive"), TEXT("NE_GpuStructureActive"), EmitterInstanceName, -980.0, 0.5, ActiveSys))
	{
		return false;
	}

	// 3. Assemble Independent Control system (Directly assembled Zero Gravity = 0.0, Drag = 0.5)
	UNiagaraSystem* ControlSys = nullptr;
	if (!AssembleGpuSystem(*this, Fixture, TEXT("NS_GpuStructureControl"), TEXT("NE_GpuStructureControl"), EmitterInstanceName, 0.0, 0.5, ControlSys))
	{
		return false;
	}

	const FString ActiveSysPackage = Fixture.ScratchFolder / TEXT("NS_GpuStructureActive");
	const FString ActiveSysPath = ActiveSysPackage + TEXT(".NS_GpuStructureActive");

	FVFXForgeNiagaraInspection::FModuleInputQuery Query;
	Query.AssetPath = ActiveSysPath;
	Query.EmitterName = EmitterInstanceName;
	Query.MaxModules = 64;
	Query.MaxInputsPerModule = 128;

	// Baseline Identity Snapshot on ActiveSys
	if (!TestTrue(TEXT("ActiveSys has emitter handles"), ActiveSys->GetEmitterHandles().Num() > 0)) return false;
	const FGuid BaselineEmitterGuid = ActiveSys->GetEmitterHandles()[0].GetId();
	if (!TestTrue(TEXT("Baseline emitter handle GUID valid"), BaselineEmitterGuid.IsValid())) return false;

	TArray<UNiagaraNodeFunctionCall*> BaselineModules = FNativeChainFixture::ReadStageModulesForSystem(ActiveSys, EmitterInstanceName, ENiagaraScriptUsage::ParticleUpdateScript);
	if (!TestEqual(TEXT("Baseline ParticleUpdate module count is 4"), BaselineModules.Num(), 4)) return false;

	TArray<FGuid> BaselineModuleGuids;
	TArray<FString> BaselineModulePaths;
	for (int32 i = 0; i < BaselineModules.Num(); ++i)
	{
		UNiagaraNodeFunctionCall* ModNode = BaselineModules[i];
		if (!TestNotNull(*FString::Printf(TEXT("Baseline module %d valid"), i), ModNode) ||
			!TestTrue(*FString::Printf(TEXT("Baseline module %d GUID valid"), i), ModNode->NodeGuid.IsValid()) ||
			!TestTrue(*FString::Printf(TEXT("Baseline module %d is enabled"), i), ModNode->IsNodeEnabled()))
		{
			return false;
		}
		BaselineModuleGuids.Add(ModNode->NodeGuid);
		BaselineModulePaths.Add(GetModuleScriptPath(*ModNode));
	}

	const FGuid OriginalGravityGuid = BaselineModuleGuids[1];
	if (!TestTrue(TEXT("Baseline OriginalGravityGuid valid"), OriginalGravityGuid.IsValid())) return false;

	// Initial stored RI constant verification on ActiveSys UpdateScript
	const FVersionedNiagaraEmitterData* BaselineEmitterData = ActiveSys->GetEmitterHandles()[0].GetEmitterData();
	if (!TestNotNull(TEXT("Baseline EmitterData valid"), BaselineEmitterData)) return false;
	if (!VerifyStoredGravityConstant(*this, BaselineEmitterData->UpdateScriptProps.Script, EmitterInstanceName, -980.0, FName(TEXT("GravityForce"))))
	{
		return false;
	}

	// Phase 1 (Baseline Enabled): Simulate Active with FRESH component 1 -> Measure Phase 1
	FGpuCaptureResult Phase1Res;
	if (!SimulateAndCapture(*this, World, PreviewScene, Dispatch, ActiveSys, EmitterInstanceName, TEXT("Active-Phase1-Baseline"), Phase1Res))
	{
		return false;
	}

	// === PHASE 2: PUBLIC RemoveModule ===
	TSharedRef<FJsonObject> RemoveReq = MakeShared<FJsonObject>();
	RemoveReq->SetStringField(TEXT("asset_path"), ActiveSysPath);
	RemoveReq->SetStringField(TEXT("emitter_name"), EmitterInstanceName);
	RemoveReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	RemoveReq->SetNumberField(TEXT("module_index"), 1);
	RemoveReq->SetStringField(TEXT("expected_module_script_path"), ModuleGravityForce);
	RemoveReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> RemoveRes;
	const bool bRemoveCall = FVFXForgeNiagaraStructureOperations::RemoveModule(RemoveReq, RemoveRes);
	if (!TestTrue(*FString::Printf(TEXT("Phase 2: RemoveModule GravityForce succeeds: %s"), *ErrorCode(RemoveRes)), bRemoveCall)
		|| !TestTrue(TEXT("Phase 2: RemoveModule reports success"), Succeeded(RemoveRes)))
	{
		return false;
	}

	// Standard post-edit update context, EnsureFullyLoaded, and wait for GPU compilation
	{
		FNiagaraSystemUpdateContext UpdateCtx(ActiveSys, true);
	}
	ActiveSys->EnsureFullyLoaded();
	ActiveSys->WaitForCompilationComplete(/*bIncludingGPUShaders=*/true, /*bShowProgress=*/false);
	if (!TestFalse(TEXT("Phase 2: No outstanding compilation requests (including GPU shaders)"), ActiveSys->HasOutstandingCompilationRequests(/*bIncludingGPUShaders=*/true))
		|| !TestTrue(TEXT("Phase 2: System IsReadyToRun returns true"), ActiveSys->IsReadyToRun()))
	{
		return false;
	}

	// Re-fetch EmitterData and GPU Compute Script after compile (no stale pointers)
	if (!TestTrue(TEXT("Phase 2: ActiveSys has emitter handles"), ActiveSys->GetEmitterHandles().Num() > 0)) return false;
	const FGuid Phase2EmitterGuid = ActiveSys->GetEmitterHandles()[0].GetId();
	if (!TestEqual(TEXT("Phase 2: Emitter handle GUID unchanged"), Phase2EmitterGuid, BaselineEmitterGuid)) return false;

	const FVersionedNiagaraEmitterData* Phase2EmitterData = ActiveSys->GetEmitterHandles()[0].GetEmitterData();
	if (!TestNotNull(TEXT("Phase 2: EmitterData valid"), Phase2EmitterData)
		|| !TestEqual(TEXT("Phase 2: SimTarget is GPUComputeSim"), Phase2EmitterData->SimTarget, ENiagaraSimTarget::GPUComputeSim))
	{
		return false;
	}

	const UNiagaraScript* Phase2GpuScript = Phase2EmitterData->GetGPUComputeScript();
	if (!TestNotNull(TEXT("Phase 2: GPU compute script valid"), Phase2GpuScript)
		|| !TestTrue(TEXT("Phase 2: GPU compute script CanBeRunOnGpu"), Phase2GpuScript->CanBeRunOnGpu())
		|| !TestEqual(TEXT("Phase 2: GPU compute script status is NCS_UpToDate"), Phase2GpuScript->GetLastCompileStatus(), ENiagaraScriptCompileStatus::NCS_UpToDate)
		|| !TestTrue(TEXT("Phase 2: GPU compute script IsReadyToRun GPUComputeSim"), Phase2GpuScript->IsReadyToRun(ENiagaraSimTarget::GPUComputeSim)))
	{
		return false;
	}

	// Re-fetch and verify stage module graph nodes in ParticleUpdate (reduced to 3)
	TArray<UNiagaraNodeFunctionCall*> Phase2Modules = FNativeChainFixture::ReadStageModulesForSystem(ActiveSys, EmitterInstanceName, ENiagaraScriptUsage::ParticleUpdateScript);
	if (!TestEqual(TEXT("Phase 2: ParticleUpdate module count is 3"), Phase2Modules.Num(), 3)) return false;

	// Module 0: ParticleState (unchanged)
	if (!TestNotNull(TEXT("Phase 2: Module 0 (ParticleState) valid"), Phase2Modules[0])
		|| !TestEqual(TEXT("Phase 2: Module 0 GUID unchanged"), Phase2Modules[0]->NodeGuid, BaselineModuleGuids[0])
		|| !TestEqual(TEXT("Phase 2: Module 0 script path unchanged"), GetModuleScriptPath(*Phase2Modules[0]), BaselineModulePaths[0])
		|| !TestTrue(TEXT("Phase 2: Module 0 is enabled"), Phase2Modules[0]->IsNodeEnabled()))
	{
		return false;
	}

	// Module 1: Drag (shifted from index 2, unchanged GUID/path)
	if (!TestNotNull(TEXT("Phase 2: Module 1 (Drag) valid"), Phase2Modules[1])
		|| !TestEqual(TEXT("Phase 2: Module 1 GUID unchanged"), Phase2Modules[1]->NodeGuid, BaselineModuleGuids[2])
		|| !TestEqual(TEXT("Phase 2: Module 1 script path unchanged"), GetModuleScriptPath(*Phase2Modules[1]), BaselineModulePaths[2])
		|| !TestTrue(TEXT("Phase 2: Module 1 is enabled"), Phase2Modules[1]->IsNodeEnabled()))
	{
		return false;
	}

	// Module 2: SolveForces (shifted from index 3, unchanged GUID/path)
	if (!TestNotNull(TEXT("Phase 2: Module 2 (SolveForces) valid"), Phase2Modules[2])
		|| !TestEqual(TEXT("Phase 2: Module 2 GUID unchanged"), Phase2Modules[2]->NodeGuid, BaselineModuleGuids[3])
		|| !TestEqual(TEXT("Phase 2: Module 2 script path unchanged"), GetModuleScriptPath(*Phase2Modules[2]), BaselineModulePaths[3])
		|| !TestTrue(TEXT("Phase 2: Module 2 is enabled"), Phase2Modules[2]->IsNodeEnabled()))
	{
		return false;
	}

	// Assert original Gravity GUID is absent from all surviving modules
	for (int32 i = 0; i < Phase2Modules.Num(); ++i)
	{
		if (!TestFalse(*FString::Printf(TEXT("Phase 2: Module %d GUID is NOT original Gravity GUID"), i),
				Phase2Modules[i]->NodeGuid == OriginalGravityGuid))
		{
			return false;
		}
	}

	// Public inspection readbacks for Phase 2
	TSharedPtr<FJsonObject> Phase2Inspection;
	if (!TestTrue(TEXT("Phase 2: ReadModuleInputs succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Phase2Inspection)))
	{
		return false;
	}

	// Verify GravityForce is absent from public inspection
	TSharedPtr<FJsonObject> GravModJson2;
	TestFalse(TEXT("Phase 2: GravityForce not found in ParticleUpdate inspection"),
		FindInspectedModule(Phase2Inspection, EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("GravityForce"), GravModJson2));

	// Helper for checking integer validity of double before casting
	auto ValidateIntegralEnumValue = [](FAutomationTestBase& TestRef, double ValueNum, int64& OutIntegralVal, const TCHAR* ContextLabel) -> bool
	{
		if (!FMath::IsFinite(ValueNum))
		{
			TestRef.AddError(FString::Printf(TEXT("%s: Value is non-finite (%f)."), ContextLabel, ValueNum));
			return false;
		}
		const double Rounded = FMath::RoundToDouble(ValueNum);
		if (!FMath::IsNearlyEqual(ValueNum, Rounded, 1e-6))
		{
			TestRef.AddError(FString::Printf(TEXT("%s: Value is not integral (%f)."), ContextLabel, ValueNum));
			return false;
		}
		if (Rounded < static_cast<double>(TNumericLimits<int32>::Min()) || Rounded > static_cast<double>(TNumericLimits<int32>::Max()))
		{
			TestRef.AddError(FString::Printf(TEXT("%s: Value is out of signed int32 range (%f)."), ContextLabel, ValueNum));
			return false;
		}
		OutIntegralVal = static_cast<int64>(Rounded);
		return true;
	};

	// Verify Lifetime Mode in Phase 2 inspection (fail-closed, discover canonical enum without assuming ENiagaraDefaultMode)
	FInspectedInput RbLtMode2;
	if (!FindModuleInputInInspection(*this, Phase2Inspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime Mode"), RbLtMode2)
		|| !TestEqual(TEXT("Phase 2: Lifetime Mode write_type is enum"), RbLtMode2.WriteType, FString(TEXT("enum")))
		|| !TestEqual(TEXT("Phase 2: Lifetime Mode source is static_switch_pin"), RbLtMode2.Source, FString(TEXT("static_switch_pin"))))
	{
		return false;
	}
	const TSharedPtr<FJsonObject>* LtModeValObj2 = nullptr;
	FString LtModeName2, LtModeDisp2;
	double LtModeNum2 = -1.0;
	int64 LtModeInt2 = -1;
	if (!TestTrue(TEXT("Phase 2: RbLtMode2 is object"), RbLtMode2.Value.IsValid() && RbLtMode2.Value->TryGetObject(LtModeValObj2) && LtModeValObj2 != nullptr)
		|| !TestTrue(TEXT("Phase 2: RbLtMode2 has name"), (*LtModeValObj2)->TryGetStringField(TEXT("name"), LtModeName2))
		|| !TestTrue(TEXT("Phase 2: RbLtMode2 has display_name"), (*LtModeValObj2)->TryGetStringField(TEXT("display_name"), LtModeDisp2))
		|| !TestTrue(TEXT("Phase 2: RbLtMode2 has value"), (*LtModeValObj2)->TryGetNumberField(TEXT("value"), LtModeNum2))
		|| !ValidateIntegralEnumValue(*this, LtModeNum2, LtModeInt2, TEXT("Phase 2 Lifetime Mode"))
		|| !TestEqual(TEXT("Phase 2: Lifetime Mode display name matches Direct Set"), LtModeDisp2, FString(TEXT("Direct Set")))
		|| !TestEqual(TEXT("Phase 2: Lifetime Mode value matches 0"), LtModeInt2, static_cast<int64>(0)))
	{
		return false;
	}
	const UEnum* DiscoveredLtEnum2 = !RbLtMode2.EnumPath.IsEmpty() ? FindFirstObjectSafe<UEnum>(*RbLtMode2.EnumPath) : nullptr;
	const FString ExpectedLtCanonical2 = DiscoveredLtEnum2 ? DiscoveredLtEnum2->GetNameStringByValue(0) : FString();
	bool bFoundLtChoice2 = false;
	for (const FInspectedChoice& Choice : RbLtMode2.EnumChoices)
	{
		if (Choice.Value == 0 && (Choice.DisplayName.Equals(TEXT("Direct Set"), ESearchCase::IgnoreCase)
			|| (!ExpectedLtCanonical2.IsEmpty() && Choice.Name.Equals(ExpectedLtCanonical2, ESearchCase::IgnoreCase))
			|| Choice.Name.Equals(LtModeName2, ESearchCase::IgnoreCase)))
		{
			bFoundLtChoice2 = true;
			break;
		}
	}
	if (!TestTrue(TEXT("Phase 2: Lifetime Mode matched Direct Set in enum_choices"), bFoundLtChoice2))
	{
		return false;
	}

	// Verify unchanged scalar inputs in Phase 2 inspection
	FInspectedInput RbSpawnRate2, RbLifetime2, RbDrag2;
	double ValSR2 = 0.0, ValLt2 = 0.0, ValDrag2 = 0.0;
	if (!FindModuleInputInInspection(*this, Phase2Inspection, EmitterInstanceName, TEXT("EmitterUpdate"), TEXT("SpawnRate"), TEXT("SpawnRate"), RbSpawnRate2)
		|| !TestTrue(TEXT("Phase 2 RbSpawnRate2 number"), RbSpawnRate2.Value.IsValid() && RbSpawnRate2.Value->TryGetNumber(ValSR2))
		|| !TestEqual(TEXT("Phase 2 SpawnRate == 60.0"), ValSR2, 60.0)
		|| !FindModuleInputInInspection(*this, Phase2Inspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime"), RbLifetime2)
		|| !TestTrue(TEXT("Phase 2 RbLifetime2 number"), RbLifetime2.Value.IsValid() && RbLifetime2.Value->TryGetNumber(ValLt2))
		|| !TestEqual(TEXT("Phase 2 Lifetime == 5.0"), ValLt2, 5.0)
		|| !FindModuleInputInInspection(*this, Phase2Inspection, EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("Drag"), TEXT("Drag"), RbDrag2)
		|| !TestTrue(TEXT("Phase 2 RbDrag2 number"), RbDrag2.Value.IsValid() && RbDrag2.Value->TryGetNumber(ValDrag2))
		|| !TestEqual(TEXT("Phase 2 Drag == 0.5"), ValDrag2, 0.5))
	{
		return false;
	}

	// Simulate disabled system with FRESH component 2 -> Measure Phase 2
	FGpuCaptureResult Phase2Res;
	if (!SimulateAndCapture(*this, World, PreviewScene, Dispatch, ActiveSys, EmitterInstanceName, TEXT("Active-Phase2-RemovedGravity"), Phase2Res))
	{
		return false;
	}

	// Simulate independent Control system
	FGpuCaptureResult ControlRes;
	if (!SimulateAndCapture(*this, World, PreviewScene, Dispatch, ControlSys, EmitterInstanceName, TEXT("Control-ZeroGravity"), ControlRes))
	{
		return false;
	}

	// === PHASE 3: PUBLIC AddModule & Re-author NEW node ===
	TSharedRef<FJsonObject> AddReq = MakeShared<FJsonObject>();
	AddReq->SetStringField(TEXT("asset_path"), ActiveSysPath);
	AddReq->SetStringField(TEXT("emitter_name"), EmitterInstanceName);
	AddReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	AddReq->SetStringField(TEXT("module_script_path"), ModuleGravityForce);
	AddReq->SetNumberField(TEXT("target_index"), 1);
	AddReq->SetStringField(TEXT("suggested_name"), TEXT("GravityForce"));
	AddReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> AddRes;
	const bool bAddCall = FVFXForgeNiagaraStructureOperations::AddModule(AddReq, AddRes);
	if (!TestTrue(*FString::Printf(TEXT("Phase 3: AddModule GravityForce succeeds: %s"), *ErrorCode(AddRes)), bAddCall)
		|| !TestTrue(TEXT("Phase 3: AddModule reports success"), Succeeded(AddRes)))
	{
		return false;
	}

	FString ActualModuleName;
	if (!TestTrue(TEXT("Phase 3: AddModule returns module_name"), AddRes->TryGetStringField(TEXT("module_name"), ActualModuleName))
		|| !TestFalse(TEXT("Phase 3: ActualModuleName is non-empty"), ActualModuleName.IsEmpty()))
	{
		return false;
	}
	AddInfo(FString::Printf(TEXT("Phase 3: AddModule returned ActualModuleName='%s'"), *ActualModuleName));

	// Read newly declared inputs from public reader
	TSharedPtr<FJsonObject> PostAddInspection;
	if (!TestTrue(TEXT("Phase 3: ReadModuleInputs after AddModule succeeds"),
			FVFXForgeNiagaraInspection::ReadModuleInputs(Query, PostAddInspection)))
	{
		return false;
	}

	// Author Coordinate Space = World on NEW node
	FInspectedInput NewCoordSpaceInput;
	if (!TestTrue(*FString::Printf(TEXT("Phase 3: Coordinate Space static switch found on %s"), *ActualModuleName),
			VFXForgeNiagaraNativeChainTest::FindModuleInput(PostAddInspection, EmitterInstanceName, TEXT("ParticleUpdate"), ActualModuleName, TEXT("Coordinate Space"), NewCoordSpaceInput)))
	{
		return false;
	}
	TestTrue(TEXT("Phase 3: New Coordinate Space is static switch pin"), NewCoordSpaceInput.bIsStaticSwitch);
	TestEqual(TEXT("Phase 3: New Coordinate Space write_type is enum"), NewCoordSpaceInput.WriteType, FString(TEXT("enum")));

	FString AuthorCoordErr;
	if (!TestTrue(*FString::Printf(TEXT("Phase 3: Author Coordinate Space enum World on %s succeeds"), *ActualModuleName),
			AuthorModuleInput(ActiveSysPath, EmitterInstanceName, TEXT("ParticleUpdate"), ActualModuleName,
				NewCoordSpaceInput.Name, TEXT("enum"), MakeShared<FJsonValueString>(TEXT("World")), AuthorCoordErr)))
	{
		AddError(FString::Printf(TEXT("Author Coordinate Space error: %s"), *AuthorCoordErr));
		return false;
	}

	// Re-inspect to obtain Gravity vector input on NEW node after static switch resolution
	TSharedPtr<FJsonObject> PostCoordInspection;
	if (!TestTrue(TEXT("Phase 3: ReadModuleInputs after Coordinate Space switch succeeds"),
			FVFXForgeNiagaraInspection::ReadModuleInputs(Query, PostCoordInspection)))
	{
		return false;
	}

	FInspectedInput NewGravityInput;
	if (!TestTrue(*FString::Printf(TEXT("Phase 3: Gravity input found on %s"), *ActualModuleName),
			VFXForgeNiagaraNativeChainTest::FindModuleInput(PostCoordInspection, EmitterInstanceName, TEXT("ParticleUpdate"), ActualModuleName, TEXT("Gravity"), NewGravityInput)))
	{
		return false;
	}
	TestEqual(TEXT("Phase 3: New Gravity input write_type is vec3"), NewGravityInput.WriteType, FString(TEXT("vec3")));

	TSharedRef<FJsonObject> GravVecObj = MakeShared<FJsonObject>();
	GravVecObj->SetNumberField(TEXT("x"), 0.0);
	GravVecObj->SetNumberField(TEXT("y"), 0.0);
	GravVecObj->SetNumberField(TEXT("z"), -980.0);
	FString AuthorGravErr;
	if (!TestTrue(*FString::Printf(TEXT("Phase 3: Author Gravity vec3 on %s succeeds"), *ActualModuleName),
			AuthorModuleInput(ActiveSysPath, EmitterInstanceName, TEXT("ParticleUpdate"), ActualModuleName,
				NewGravityInput.Name, TEXT("vec3"), MakeShared<FJsonValueObject>(GravVecObj), AuthorGravErr)))
	{
		AddError(FString::Printf(TEXT("Author Gravity error: %s"), *AuthorGravErr));
		return false;
	}

	// Post-mutation load-flush & GPU compilation
	{
		FNiagaraSystemUpdateContext UpdateCtx(ActiveSys, true);
	}
	ActiveSys->EnsureFullyLoaded();
	ActiveSys->WaitForCompilationComplete(/*bIncludingGPUShaders=*/true, /*bShowProgress=*/false);
	if (!TestFalse(TEXT("Phase 3: No outstanding compilation requests (including GPU shaders)"), ActiveSys->HasOutstandingCompilationRequests(/*bIncludingGPUShaders=*/true))
		|| !TestTrue(TEXT("Phase 3: System IsReadyToRun returns true"), ActiveSys->IsReadyToRun()))
	{
		return false;
	}

	// Re-fetch EmitterData and GPU Compute Script after compile
	if (!TestTrue(TEXT("Phase 3: ActiveSys has emitter handles"), ActiveSys->GetEmitterHandles().Num() > 0)) return false;
	const FGuid Phase3EmitterGuid = ActiveSys->GetEmitterHandles()[0].GetId();
	if (!TestEqual(TEXT("Phase 3: Emitter handle GUID unchanged"), Phase3EmitterGuid, BaselineEmitterGuid)) return false;

	const FVersionedNiagaraEmitterData* Phase3EmitterData = ActiveSys->GetEmitterHandles()[0].GetEmitterData();
	if (!TestNotNull(TEXT("Phase 3: EmitterData valid"), Phase3EmitterData)
		|| !TestEqual(TEXT("Phase 3: SimTarget is GPUComputeSim"), Phase3EmitterData->SimTarget, ENiagaraSimTarget::GPUComputeSim))
	{
		return false;
	}

	const UNiagaraScript* Phase3GpuScript = Phase3EmitterData->GetGPUComputeScript();
	if (!TestNotNull(TEXT("Phase 3: GPU compute script valid"), Phase3GpuScript)
		|| !TestTrue(TEXT("Phase 3: GPU compute script CanBeRunOnGpu"), Phase3GpuScript->CanBeRunOnGpu())
		|| !TestEqual(TEXT("Phase 3: GPU compute script status is NCS_UpToDate"), Phase3GpuScript->GetLastCompileStatus(), ENiagaraScriptCompileStatus::NCS_UpToDate)
		|| !TestTrue(TEXT("Phase 3: GPU compute script IsReadyToRun GPUComputeSim"), Phase3GpuScript->IsReadyToRun(ENiagaraSimTarget::GPUComputeSim)))
	{
		return false;
	}

	// Re-fetch and verify stage module graph nodes in ParticleUpdate (should be 4)
	TArray<UNiagaraNodeFunctionCall*> Phase3Modules = FNativeChainFixture::ReadStageModulesForSystem(ActiveSys, EmitterInstanceName, ENiagaraScriptUsage::ParticleUpdateScript);
	if (!TestEqual(TEXT("Phase 3: ParticleUpdate module count restored to 4"), Phase3Modules.Num(), 4)) return false;

	// Module 0: ParticleState (unchanged)
	if (!TestNotNull(TEXT("Phase 3: Module 0 (ParticleState) valid"), Phase3Modules[0])
		|| !TestEqual(TEXT("Phase 3: Module 0 GUID unchanged"), Phase3Modules[0]->NodeGuid, BaselineModuleGuids[0])
		|| !TestEqual(TEXT("Phase 3: Module 0 script path unchanged"), GetModuleScriptPath(*Phase3Modules[0]), BaselineModulePaths[0])
		|| !TestTrue(TEXT("Phase 3: Module 0 is enabled"), Phase3Modules[0]->IsNodeEnabled()))
	{
		return false;
	}

	// Module 1: Re-added GravityForce
	if (!TestNotNull(TEXT("Phase 3: Module 1 (re-added GravityForce) valid"), Phase3Modules[1])
		|| !TestEqual(TEXT("Phase 3: Module 1 script path matches ModuleGravityForce"), GetModuleScriptPath(*Phase3Modules[1]), FString(ModuleGravityForce))
		|| !TestEqual(TEXT("Phase 3: Module 1 function name matches ActualModuleName"), Phase3Modules[1]->GetFunctionName(), ActualModuleName)
		|| !TestTrue(TEXT("Phase 3: Module 1 NodeGuid is valid"), Phase3Modules[1]->NodeGuid.IsValid())
		|| !TestFalse(TEXT("Phase 3: Module 1 NodeGuid is distinct from original Gravity GUID"), Phase3Modules[1]->NodeGuid == OriginalGravityGuid)
		|| !TestTrue(TEXT("Phase 3: Module 1 is enabled"), Phase3Modules[1]->IsNodeEnabled()))
	{
		return false;
	}

	// Module 2: Drag (unchanged)
	if (!TestNotNull(TEXT("Phase 3: Module 2 (Drag) valid"), Phase3Modules[2])
		|| !TestEqual(TEXT("Phase 3: Module 2 GUID unchanged"), Phase3Modules[2]->NodeGuid, BaselineModuleGuids[2])
		|| !TestEqual(TEXT("Phase 3: Module 2 script path unchanged"), GetModuleScriptPath(*Phase3Modules[2]), BaselineModulePaths[2])
		|| !TestTrue(TEXT("Phase 3: Module 2 is enabled"), Phase3Modules[2]->IsNodeEnabled()))
	{
		return false;
	}

	// Module 3: SolveForces (unchanged)
	if (!TestNotNull(TEXT("Phase 3: Module 3 (SolveForces) valid"), Phase3Modules[3])
		|| !TestEqual(TEXT("Phase 3: Module 3 GUID unchanged"), Phase3Modules[3]->NodeGuid, BaselineModuleGuids[3])
		|| !TestEqual(TEXT("Phase 3: Module 3 script path unchanged"), GetModuleScriptPath(*Phase3Modules[3]), BaselineModulePaths[3])
		|| !TestTrue(TEXT("Phase 3: Module 3 is enabled"), Phase3Modules[3]->IsNodeEnabled()))
	{
		return false;
	}

	// Verify stored RI constant on Phase 3 UpdateScript using ActualModuleName
	const UNiagaraScript* Phase3UpdateScript = Phase3EmitterData->UpdateScriptProps.Script;
	if (!VerifyStoredGravityConstant(*this, Phase3UpdateScript, EmitterInstanceName, -980.0, FName(*ActualModuleName)))
	{
		return false;
	}

	// Public inspection readbacks for Phase 3
	TSharedPtr<FJsonObject> Phase3Inspection;
	if (!TestTrue(TEXT("Phase 3: ReadModuleInputs succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Phase3Inspection)))
	{
		return false;
	}

	// Verify Gravity on ActualModuleName in Phase 3 inspection
	FInspectedInput RbGrav3;
	const TSharedPtr<FJsonObject>* Grav3Obj = nullptr;
	double Grav3X = -1.0, Grav3Y = -1.0, Grav3Z = 0.0;
	if (!FindModuleInputInInspection(*this, Phase3Inspection, EmitterInstanceName, TEXT("ParticleUpdate"), ActualModuleName, TEXT("Gravity"), RbGrav3)
		|| !TestTrue(TEXT("Phase 3 RbGrav3 is object"), RbGrav3.Value.IsValid() && RbGrav3.Value->TryGetObject(Grav3Obj) && Grav3Obj != nullptr)
		|| !TestTrue(TEXT("Phase 3 RbGrav3 has x"), (*Grav3Obj)->TryGetNumberField(TEXT("x"), Grav3X))
		|| !TestTrue(TEXT("Phase 3 RbGrav3 has y"), (*Grav3Obj)->TryGetNumberField(TEXT("y"), Grav3Y))
		|| !TestTrue(TEXT("Phase 3 RbGrav3 has z"), (*Grav3Obj)->TryGetNumberField(TEXT("z"), Grav3Z))
		|| !TestEqual(TEXT("Phase 3 Gravity X is 0"), Grav3X, 0.0)
		|| !TestEqual(TEXT("Phase 3 Gravity Y is 0"), Grav3Y, 0.0)
		|| !TestEqual(TEXT("Phase 3 Gravity Z is -980.0"), Grav3Z, -980.0))
	{
		return false;
	}

	// Verify Coordinate Space on ActualModuleName in Phase 3 inspection
	FInspectedInput RbGravSpace3;
	if (!FindModuleInputInInspection(*this, Phase3Inspection, EmitterInstanceName, TEXT("ParticleUpdate"), ActualModuleName, TEXT("Coordinate Space"), RbGravSpace3)
		|| !TestEqual(TEXT("Phase 3: Gravity Space write_type is enum"), RbGravSpace3.WriteType, FString(TEXT("enum")))
		|| !TestEqual(TEXT("Phase 3: Gravity Space source is static_switch_pin"), RbGravSpace3.Source, FString(TEXT("static_switch_pin"))))
	{
		return false;
	}
	const TSharedPtr<FJsonObject>* GravSpaceValObj3 = nullptr;
	FString GravSpaceName3, GravSpaceDisp3;
	double GravSpaceNum3 = -1.0;
	int64 GravSpaceInt3 = -1;

	const UEnum* DiscoveredCoordEnum3 = !RbGravSpace3.EnumPath.IsEmpty() ? FindFirstObjectSafe<UEnum>(*RbGravSpace3.EnumPath) : nullptr;
	const UEnum* CanonicalCoordEnum3 = DiscoveredCoordEnum3 ? DiscoveredCoordEnum3 : StaticEnum<ENiagaraCoordinateSpace>();
	const int64 ExpectedWorldVal = static_cast<int64>(ENiagaraCoordinateSpace::World); // 1
	const FString ExpectedWorldCanonical = CanonicalCoordEnum3 ? CanonicalCoordEnum3->GetNameStringByValue(ExpectedWorldVal) : TEXT("World");

	if (!TestTrue(TEXT("Phase 3: RbGravSpace3 is object"), RbGravSpace3.Value.IsValid() && RbGravSpace3.Value->TryGetObject(GravSpaceValObj3) && GravSpaceValObj3 != nullptr)
		|| !TestTrue(TEXT("Phase 3: RbGravSpace3 has name"), (*GravSpaceValObj3)->TryGetStringField(TEXT("name"), GravSpaceName3))
		|| !TestTrue(TEXT("Phase 3: RbGravSpace3 has display_name"), (*GravSpaceValObj3)->TryGetStringField(TEXT("display_name"), GravSpaceDisp3))
		|| !TestTrue(TEXT("Phase 3: RbGravSpace3 has value"), (*GravSpaceValObj3)->TryGetNumberField(TEXT("value"), GravSpaceNum3))
		|| !ValidateIntegralEnumValue(*this, GravSpaceNum3, GravSpaceInt3, TEXT("Phase 3 Gravity Space"))
		|| !TestEqual(TEXT("Phase 3: Gravity Space display name is World"), GravSpaceDisp3, FString(TEXT("World")))
		|| !TestEqual(TEXT("Phase 3: Gravity Space value is 1 (World)"), GravSpaceInt3, ExpectedWorldVal)
		|| !TestTrue(TEXT("Phase 3: Gravity Space canonical name matches World"),
				GravSpaceName3.Equals(ExpectedWorldCanonical, ESearchCase::IgnoreCase) || GravSpaceName3.Contains(TEXT("World"))))
	{
		return false;
	}
	bool bFoundGravChoice3 = false;
	for (const FInspectedChoice& Choice : RbGravSpace3.EnumChoices)
	{
		if (Choice.Value == ExpectedWorldVal && (Choice.DisplayName.Equals(TEXT("World"), ESearchCase::IgnoreCase)
			|| Choice.Name.Equals(ExpectedWorldCanonical, ESearchCase::IgnoreCase)
			|| Choice.Name.Equals(GravSpaceName3, ESearchCase::IgnoreCase)))
		{
			bFoundGravChoice3 = true;
			break;
		}
	}
	if (!TestTrue(TEXT("Phase 3: Gravity Space matched World in enum_choices"), bFoundGravChoice3))
	{
		return false;
	}

	// Verify Lifetime Mode in Phase 3 inspection
	FInspectedInput RbLtMode3;
	if (!FindModuleInputInInspection(*this, Phase3Inspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime Mode"), RbLtMode3)
		|| !TestEqual(TEXT("Phase 3: Lifetime Mode write_type is enum"), RbLtMode3.WriteType, FString(TEXT("enum")))
		|| !TestEqual(TEXT("Phase 3: Lifetime Mode source is static_switch_pin"), RbLtMode3.Source, FString(TEXT("static_switch_pin"))))
	{
		return false;
	}
	const TSharedPtr<FJsonObject>* LtModeValObj3 = nullptr;
	FString LtModeName3, LtModeDisp3;
	double LtModeNum3 = -1.0;
	int64 LtModeInt3 = -1;
	if (!TestTrue(TEXT("Phase 3: RbLtMode3 is object"), RbLtMode3.Value.IsValid() && RbLtMode3.Value->TryGetObject(LtModeValObj3) && LtModeValObj3 != nullptr)
		|| !TestTrue(TEXT("Phase 3: RbLtMode3 has name"), (*LtModeValObj3)->TryGetStringField(TEXT("name"), LtModeName3))
		|| !TestTrue(TEXT("Phase 3: RbLtMode3 has display_name"), (*LtModeValObj3)->TryGetStringField(TEXT("display_name"), LtModeDisp3))
		|| !TestTrue(TEXT("Phase 3: RbLtMode3 has value"), (*LtModeValObj3)->TryGetNumberField(TEXT("value"), LtModeNum3))
		|| !ValidateIntegralEnumValue(*this, LtModeNum3, LtModeInt3, TEXT("Phase 3 Lifetime Mode"))
		|| !TestEqual(TEXT("Phase 3: Lifetime Mode display name matches Direct Set"), LtModeDisp3, FString(TEXT("Direct Set")))
		|| !TestEqual(TEXT("Phase 3: Lifetime Mode value matches 0"), LtModeInt3, static_cast<int64>(0)))
	{
		return false;
	}
	const UEnum* DiscoveredLtEnum3 = !RbLtMode3.EnumPath.IsEmpty() ? FindFirstObjectSafe<UEnum>(*RbLtMode3.EnumPath) : nullptr;
	const FString ExpectedLtCanonical3 = DiscoveredLtEnum3 ? DiscoveredLtEnum3->GetNameStringByValue(0) : FString();
	bool bFoundLtChoice3 = false;
	for (const FInspectedChoice& Choice : RbLtMode3.EnumChoices)
	{
		if (Choice.Value == 0 && (Choice.DisplayName.Equals(TEXT("Direct Set"), ESearchCase::IgnoreCase)
			|| (!ExpectedLtCanonical3.IsEmpty() && Choice.Name.Equals(ExpectedLtCanonical3, ESearchCase::IgnoreCase))
			|| Choice.Name.Equals(LtModeName3, ESearchCase::IgnoreCase)))
		{
			bFoundLtChoice3 = true;
			break;
		}
	}
	if (!TestTrue(TEXT("Phase 3: Lifetime Mode matched Direct Set in enum_choices"), bFoundLtChoice3))
	{
		return false;
	}

	// Verify unchanged scalar inputs in Phase 3 inspection
	FInspectedInput RbSpawnRate3, RbLifetime3, RbDrag3;
	double ValSR3 = 0.0, ValLt3 = 0.0, ValDrag3 = 0.0;
	if (!FindModuleInputInInspection(*this, Phase3Inspection, EmitterInstanceName, TEXT("EmitterUpdate"), TEXT("SpawnRate"), TEXT("SpawnRate"), RbSpawnRate3)
		|| !TestTrue(TEXT("Phase 3 RbSpawnRate3 number"), RbSpawnRate3.Value.IsValid() && RbSpawnRate3.Value->TryGetNumber(ValSR3))
		|| !TestEqual(TEXT("Phase 3 SpawnRate == 60.0"), ValSR3, 60.0)
		|| !FindModuleInputInInspection(*this, Phase3Inspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime"), RbLifetime3)
		|| !TestTrue(TEXT("Phase 3 RbLifetime3 number"), RbLifetime3.Value.IsValid() && RbLifetime3.Value->TryGetNumber(ValLt3))
		|| !TestEqual(TEXT("Phase 3 Lifetime == 5.0"), ValLt3, 5.0)
		|| !FindModuleInputInInspection(*this, Phase3Inspection, EmitterInstanceName, TEXT("ParticleUpdate"), TEXT("Drag"), TEXT("Drag"), RbDrag3)
		|| !TestTrue(TEXT("Phase 3 RbDrag3 number"), RbDrag3.Value.IsValid() && RbDrag3.Value->TryGetNumber(ValDrag3))
		|| !TestEqual(TEXT("Phase 3 Drag == 0.5"), ValDrag3, 0.5))
	{
		return false;
	}

	// Simulate restored system with FRESH component 3 -> Measure Phase 3
	FGpuCaptureResult Phase3Res;
	if (!SimulateAndCapture(*this, World, PreviewScene, Dispatch, ActiveSys, EmitterInstanceName, TEXT("Active-Phase3-RestoredGravity"), Phase3Res))
	{
		return false;
	}

	// Re-assert SimTarget is GPUComputeSim after all simulation runs
	TestEqual(TEXT("Active emitter remains GPUComputeSim post-capture"),
		ActiveSys->GetEmitterHandles()[0].GetEmitterData()->SimTarget, ENiagaraSimTarget::GPUComputeSim);
	TestEqual(TEXT("Control emitter remains GPUComputeSim post-capture"),
		ControlSys->GetEmitterHandles()[0].GetEmitterData()->SimTarget, ENiagaraSimTarget::GPUComputeSim);

	// Rigorous comparisons across all 4 runs
	const int32 Count = Phase1Res.InstanceCount;
	if (!TestTrue(TEXT("Phase 1 GPU particle count > 0"), Count > 0) ||
		!TestEqual(TEXT("Phase 2 particle count matches Phase 1"), Phase2Res.InstanceCount, Count) ||
		!TestEqual(TEXT("Phase 3 particle count matches Phase 1"), Phase3Res.InstanceCount, Count) ||
		!TestEqual(TEXT("Control particle count matches Phase 1"), ControlRes.InstanceCount, Count))
	{
		AddError(FString::Printf(TEXT("Instance count mismatch across runs: P1=%d, P2=%d, P3=%d, Ctrl=%d"),
			Phase1Res.InstanceCount, Phase2Res.InstanceCount, Phase3Res.InstanceCount, ControlRes.InstanceCount));
		return false;
	}

	// Lifetime consistency: 5.0s on all particles
	for (int32 i = 0; i < Count; ++i)
	{
		if (!TestTrue(*FString::Printf(TEXT("Phase 1 particle %d Lifetime == 5.0"), i), FMath::IsNearlyEqual(Phase1Res.Lifetimes[i], 5.0f, 0.01f)) ||
			!TestTrue(*FString::Printf(TEXT("Phase 2 particle %d Lifetime == 5.0"), i), FMath::IsNearlyEqual(Phase2Res.Lifetimes[i], 5.0f, 0.01f)) ||
			!TestTrue(*FString::Printf(TEXT("Phase 3 particle %d Lifetime == 5.0"), i), FMath::IsNearlyEqual(Phase3Res.Lifetimes[i], 5.0f, 0.01f)) ||
			!TestTrue(*FString::Printf(TEXT("Control particle %d Lifetime == 5.0"), i), FMath::IsNearlyEqual(ControlRes.Lifetimes[i], 5.0f, 0.01f)))
		{
			return false;
		}
	}

	// Age distribution comparability
	TArray<float> P1SortedAges = Phase1Res.Ages;
	TArray<float> P2SortedAges = Phase2Res.Ages;
	TArray<float> P3SortedAges = Phase3Res.Ages;
	TArray<float> CtrlSortedAges = ControlRes.Ages;
	P1SortedAges.Sort();
	P2SortedAges.Sort();
	P3SortedAges.Sort();
	CtrlSortedAges.Sort();

	float MaxP1Delta = 0.0f;
	float MaxP2Delta = 0.0f;
	float MaxP3Delta = 0.0f;
	for (int32 i = 0; i < Count; ++i)
	{
		const float P1Age = P1SortedAges[i];
		const float P2Age = P2SortedAges[i];
		const float P3Age = P3SortedAges[i];
		const float CtrlAge = CtrlSortedAges[i];
		const float D1 = FMath::Abs(P1Age - CtrlAge);
		const float D2 = FMath::Abs(P2Age - CtrlAge);
		const float D3 = FMath::Abs(P3Age - CtrlAge);
		MaxP1Delta = FMath::Max(MaxP1Delta, D1);
		MaxP2Delta = FMath::Max(MaxP2Delta, D2);
		MaxP3Delta = FMath::Max(MaxP3Delta, D3);

		if (!TestTrue(*FString::Printf(TEXT("Sorted Age %d P1 delta <= 1e-3s (diff=%.6f)"), i, D1), D1 <= 1e-3f) ||
			!TestTrue(*FString::Printf(TEXT("Sorted Age %d P2 delta <= 1e-3s (diff=%.6f)"), i, D2), D2 <= 1e-3f) ||
			!TestTrue(*FString::Printf(TEXT("Sorted Age %d P3 delta <= 1e-3s (diff=%.6f)"), i, D3), D3 <= 1e-3f))
		{
			return false;
		}
	}

	AddInfo(FString::Printf(TEXT("Age distribution comparability across 4 runs: Count=%d, MaxP1Delta=%.6fs, MaxP2Delta=%.6fs, MaxP3Delta=%.6fs (all <= 1e-3s)."),
		Count, MaxP1Delta, MaxP2Delta, MaxP3Delta));

	// Per-particle zero check on Control AND Phase 2
	constexpr double ZeroTol = 0.01;
	for (int32 i = 0; i < Count; ++i)
	{
		const FVector& cPos = ControlRes.Positions[i];
		const FVector& cVel = ControlRes.Velocities[i];
		if (!TestTrue(*FString::Printf(TEXT("Control particle %d Pos X near zero"), i), FMath::Abs(cPos.X) < ZeroTol) ||
			!TestTrue(*FString::Printf(TEXT("Control particle %d Pos Y near zero"), i), FMath::Abs(cPos.Y) < ZeroTol) ||
			!TestTrue(*FString::Printf(TEXT("Control particle %d Pos Z near zero"), i), FMath::Abs(cPos.Z) < ZeroTol) ||
			!TestTrue(*FString::Printf(TEXT("Control particle %d Vel X near zero"), i), FMath::Abs(cVel.X) < ZeroTol) ||
			!TestTrue(*FString::Printf(TEXT("Control particle %d Vel Y near zero"), i), FMath::Abs(cVel.Y) < ZeroTol) ||
			!TestTrue(*FString::Printf(TEXT("Control particle %d Vel Z near zero"), i), FMath::Abs(cVel.Z) < ZeroTol))
		{
			AddError(FString::Printf(TEXT("Control particle %d exceeds zero-state tolerance"), i));
			return false;
		}

		const FVector& p2Pos = Phase2Res.Positions[i];
		const FVector& p2Vel = Phase2Res.Velocities[i];
		if (!TestTrue(*FString::Printf(TEXT("Phase 2 particle %d Pos X near zero"), i), FMath::Abs(p2Pos.X) < ZeroTol) ||
			!TestTrue(*FString::Printf(TEXT("Phase 2 particle %d Pos Y near zero"), i), FMath::Abs(p2Pos.Y) < ZeroTol) ||
			!TestTrue(*FString::Printf(TEXT("Phase 2 particle %d Pos Z near zero"), i), FMath::Abs(p2Pos.Z) < ZeroTol) ||
			!TestTrue(*FString::Printf(TEXT("Phase 2 particle %d Vel X near zero"), i), FMath::Abs(p2Vel.X) < ZeroTol) ||
			!TestTrue(*FString::Printf(TEXT("Phase 2 particle %d Vel Y near zero"), i), FMath::Abs(p2Vel.Y) < ZeroTol) ||
			!TestTrue(*FString::Printf(TEXT("Phase 2 particle %d Vel Z near zero"), i), FMath::Abs(p2Vel.Z) < ZeroTol))
		{
			AddError(FString::Printf(TEXT("Phase 2 particle %d exceeds zero-state tolerance"), i));
			return false;
		}
	}
	AddInfo(FString::Printf(TEXT("Per-particle zero check: 100%% of %d particles in Control and Phase 2 have |Pos XYZ| < 0.01 cm and |Vel XYZ| < 0.01 cm/s."), Count));

	// Coarse physical response assertions
	// Control and Phase 2 near zero (< 2.0 cm/s, < 2.0 cm)
	TestTrue(*FString::Printf(TEXT("Control Mean Vz near zero (|%.2f| < 2.0)"), ControlRes.MeanVz), FMath::Abs(ControlRes.MeanVz) < 2.0);
	TestTrue(*FString::Printf(TEXT("Control Mean Z near zero (|%.2f| < 2.0)"), ControlRes.MeanZ), FMath::Abs(ControlRes.MeanZ) < 2.0);
	TestTrue(*FString::Printf(TEXT("Phase 2 Mean Vz near zero (|%.2f| < 2.0)"), Phase2Res.MeanVz), FMath::Abs(Phase2Res.MeanVz) < 2.0);
	TestTrue(*FString::Printf(TEXT("Phase 2 Mean Z near zero (|%.2f| < 2.0)"), Phase2Res.MeanZ), FMath::Abs(Phase2Res.MeanZ) < 2.0);

	// Phase 1 and Phase 3 significantly negative (< -20.0 cm/s, < -10.0 cm)
	TestTrue(*FString::Printf(TEXT("Phase 1 Mean Vz < -20.0 (%.2f)"), Phase1Res.MeanVz), Phase1Res.MeanVz < -20.0);
	TestTrue(*FString::Printf(TEXT("Phase 1 Mean Z < -10.0 (%.2f)"), Phase1Res.MeanZ), Phase1Res.MeanZ < -10.0);
	TestTrue(*FString::Printf(TEXT("Phase 3 Mean Vz < -20.0 (%.2f)"), Phase3Res.MeanVz), Phase3Res.MeanVz < -20.0);
	TestTrue(*FString::Printf(TEXT("Phase 3 Mean Z < -10.0 (%.2f)"), Phase3Res.MeanZ), Phase3Res.MeanZ < -10.0);

	// Phase 1 and Phase 3 vs Control
	TestTrue(*FString::Printf(TEXT("Phase 1 Mean Vz (%.2f) < Control (%.2f) - 20.0"), Phase1Res.MeanVz, ControlRes.MeanVz),
		Phase1Res.MeanVz < (ControlRes.MeanVz - 20.0));
	TestTrue(*FString::Printf(TEXT("Phase 1 Mean Z (%.2f) < Control (%.2f) - 10.0"), Phase1Res.MeanZ, ControlRes.MeanZ),
		Phase1Res.MeanZ < (ControlRes.MeanZ - 10.0));
	TestTrue(*FString::Printf(TEXT("Phase 3 Mean Vz (%.2f) < Control (%.2f) - 20.0"), Phase3Res.MeanVz, ControlRes.MeanVz),
		Phase3Res.MeanVz < (ControlRes.MeanVz - 20.0));
	TestTrue(*FString::Printf(TEXT("Phase 3 Mean Z (%.2f) < Control (%.2f) - 10.0"), Phase3Res.MeanZ, ControlRes.MeanZ),
		Phase3Res.MeanZ < (ControlRes.MeanZ - 10.0));

	// Restoration delta (Phase 3 vs Phase 1)
	const double DeltaMeanVz = FMath::Abs(Phase3Res.MeanVz - Phase1Res.MeanVz);
	const double DeltaMeanZ = FMath::Abs(Phase3Res.MeanZ - Phase1Res.MeanZ);
	TestTrue(*FString::Printf(TEXT("Restoration |Delta Mean Vz| < 5.0 cm/s (actual=%.4f)"), DeltaMeanVz), DeltaMeanVz < 5.0);
	TestTrue(*FString::Printf(TEXT("Restoration |Delta Mean Z| < 2.0 cm (actual=%.4f)"), DeltaMeanZ), DeltaMeanZ < 2.0);

	AddInfo(FString::Printf(TEXT("[GPU_STRUCTURE_SIM_SUCCESS] Measured 3-phase topology mutation cycle on SAME UNiagaraSystem:\n")
		TEXT("  Phase 1 (Baseline 4 modules): MeanVz=%.2f cm/s, MeanZ=%.2f cm, Count=%d\n")
		TEXT("  Phase 2 (Removed 3 modules):  MeanVz=%.2f cm/s, MeanZ=%.2f cm, Count=%d\n")
		TEXT("  Phase 3 (Restored 4 modules): MeanVz=%.2f cm/s, MeanZ=%.2f cm, Count=%d\n")
		TEXT("  Control (Assembled Zero):     MeanVz=%.2f cm/s, MeanZ=%.2f cm, Count=%d\n")
		TEXT("  Restoration Deltas: |Delta Mean Vz|=%.4f cm/s (< 5.0 cm/s), |Delta Mean Z|=%.4f cm (< 2.0 cm)."),
		Phase1Res.MeanVz, Phase1Res.MeanZ, Phase1Res.InstanceCount,
		Phase2Res.MeanVz, Phase2Res.MeanZ, Phase2Res.InstanceCount,
		Phase3Res.MeanVz, Phase3Res.MeanZ, Phase3Res.InstanceCount,
		ControlRes.MeanVz, ControlRes.MeanZ, ControlRes.InstanceCount,
		DeltaMeanVz, DeltaMeanZ));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNativeChainGpuReplaceSimTest,
	"VFXForge.Niagara.NativeChainGpuReplaceSimulation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNativeChainGpuReplaceSimTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeNiagaraNativeChainTest;
	using namespace VFXForgeNiagaraNativeChainGpuCommon;

	FNativeChainFixture Fixture;
	const FString EmitterInstanceName = TEXT("GPUChain");

	// 1. Setup PreviewScene, World, FXSystem, and Dispatch Interface
	FPreviewScene PreviewScene;
	UWorld* World = PreviewScene.GetWorld();
	if (!TestNotNull(TEXT("Preview world exists"), World)) return false;
	if (!World->FXSystem)
	{
		World->CreateFXSystem();
	}
	FNiagaraGpuComputeDispatchInterface* Dispatch = FNiagaraGpuComputeDispatchInterface::Get(World);
	if (!TestNotNull(TEXT("GPU Compute Dispatch Interface valid"), Dispatch))
	{
		return false;
	}

	// 2. Assemble Active GPU System (Baseline with common physics: Gravity=-980, Drag=0.5, Spawn=60, Lifetime=5)
	UNiagaraSystem* ActiveSys = nullptr;
	if (!AssembleGpuSystem(*this, Fixture, TEXT("NS_GpuReplaceActive"), TEXT("NE_GpuReplaceActive"), EmitterInstanceName, -980.0, 0.5, ActiveSys))
	{
		return false;
	}
	const FString ActiveSysPackage = Fixture.ScratchFolder / TEXT("NS_GpuReplaceActive");
	const FString ActiveSysPath = ActiveSysPackage + TEXT(".NS_GpuReplaceActive");

	// Require exactly one emitter handle and track its GUID
	if (!TestEqual(TEXT("ActiveSys has exactly 1 emitter handle"), ActiveSys->GetEmitterHandles().Num(), 1)) return false;
	const FGuid ActiveEmitterGuid = ActiveSys->GetEmitterHandles()[0].GetId();
	if (!TestTrue(TEXT("Active emitter handle GUID valid"), ActiveEmitterGuid.IsValid())) return false;

	// 3. Assemble Independent Control GPU System (Directly assembled with common physics, will receive Color directly without ReplaceModule)
	UNiagaraSystem* ControlSys = nullptr;
	if (!AssembleGpuSystem(*this, Fixture, TEXT("NS_GpuReplaceControl"), TEXT("NE_GpuReplaceControl"), EmitterInstanceName, -980.0, 0.5, ControlSys))
	{
		return false;
	}
	const FString ControlSysPackage = Fixture.ScratchFolder / TEXT("NS_GpuReplaceControl");
	const FString ControlSysPath = ControlSysPackage + TEXT(".NS_GpuReplaceControl");

	// Require exactly one emitter handle and track its GUID
	if (!TestEqual(TEXT("ControlSys has exactly 1 emitter handle"), ControlSys->GetEmitterHandles().Num(), 1)) return false;
	const FGuid ControlEmitterGuid = ControlSys->GetEmitterHandles()[0].GetId();
	if (!TestTrue(TEXT("Control emitter handle GUID valid"), ControlEmitterGuid.IsValid())) return false;

	// Validation helpers
	auto ValidateIntegralEnumValue = [](FAutomationTestBase& TestRef, double ValueNum, int64& OutIntegralVal, const TCHAR* ContextLabel) -> bool
	{
		if (!FMath::IsFinite(ValueNum))
		{
			TestRef.AddError(FString::Printf(TEXT("%s: Value is non-finite (%f)."), ContextLabel, ValueNum));
			return false;
		}
		const double Rounded = FMath::RoundToDouble(ValueNum);
		if (!FMath::IsNearlyEqual(ValueNum, Rounded, 1e-6))
		{
			TestRef.AddError(FString::Printf(TEXT("%s: Value is not integral (%f)."), ContextLabel, ValueNum));
			return false;
		}
		if (Rounded < static_cast<double>(TNumericLimits<int32>::Min()) || Rounded > static_cast<double>(TNumericLimits<int32>::Max()))
		{
			TestRef.AddError(FString::Printf(TEXT("%s: Value is out of signed int32 range (%f)."), ContextLabel, ValueNum));
			return false;
		}
		OutIntegralVal = static_cast<int64>(Rounded);
		return true;
	};

	auto ValidateEnumReadback = [&](const FInspectedInput& EnumInput, const TCHAR* ExpectedCanonicalOrDisplay, const TCHAR* ContextLabel) -> bool
	{
		if (!TestEqual(*FString::Printf(TEXT("%s: write_type is enum"), ContextLabel), EnumInput.WriteType, FString(TEXT("enum"))))
		{
			return false;
		}
		const TSharedPtr<FJsonObject>* ValObj = nullptr;
		if (!TestTrue(*FString::Printf(TEXT("%s: Value is object"), ContextLabel), EnumInput.Value.IsValid() && EnumInput.Value->TryGetObject(ValObj) && ValObj != nullptr))
		{
			return false;
		}
		FString ReadName, ReadDisplay;
		double ReadNum = -1.0;
		(*ValObj)->TryGetStringField(TEXT("name"), ReadName);
		(*ValObj)->TryGetStringField(TEXT("display_name"), ReadDisplay);
		if (!(*ValObj)->TryGetNumberField(TEXT("value"), ReadNum))
		{
			AddError(FString::Printf(TEXT("%s: value field missing or not numeric"), ContextLabel));
			return false;
		}
		int64 IntegralVal = 0;
		if (!ValidateIntegralEnumValue(*this, ReadNum, IntegralVal, ContextLabel))
		{
			return false;
		}

		bool bFoundInChoices = false;
		for (const FInspectedChoice& Choice : EnumInput.EnumChoices)
		{
			if (Choice.Value == IntegralVal)
			{
				if (Choice.Name.Equals(ExpectedCanonicalOrDisplay, ESearchCase::IgnoreCase) ||
					Choice.DisplayName.Equals(ExpectedCanonicalOrDisplay, ESearchCase::IgnoreCase))
				{
					bFoundInChoices = true;
					break;
				}
			}
		}
		if (!TestTrue(*FString::Printf(TEXT("%s: enum choice found in EnumChoices matching %s"), ContextLabel, ExpectedCanonicalOrDisplay), bFoundInChoices))
		{
			return false;
		}

		if (!TestFalse(*FString::Printf(TEXT("%s: EnumPath is non-empty"), ContextLabel), EnumInput.EnumPath.IsEmpty()))
		{
			return false;
		}
		UEnum* ResolvedEnum = FindFirstObjectSafe<UEnum>(*EnumInput.EnumPath);
		if (!TestNotNull(*FString::Printf(TEXT("%s: Resolved UEnum from EnumPath (%s) is valid"), ContextLabel, *EnumInput.EnumPath), ResolvedEnum))
		{
			return false;
		}
		const FString CanonicalEnumString = ResolvedEnum->GetNameStringByValue(IntegralVal);
		const FText DisplayText = ResolvedEnum->GetDisplayNameTextByValue(IntegralVal);
		const FString CanonicalDisplayString = DisplayText.ToString();
		const bool bMatchCanonical = ReadName.Equals(CanonicalEnumString, ESearchCase::IgnoreCase) ||
			ReadDisplay.Equals(CanonicalDisplayString, ESearchCase::IgnoreCase);
		if (!TestTrue(*FString::Printf(TEXT("%s: Readback name/display matches UEnum reflection"), ContextLabel), bMatchCanonical))
		{
			return false;
		}

		const bool bMatchesExpected = ReadName.Equals(ExpectedCanonicalOrDisplay, ESearchCase::IgnoreCase) ||
			ReadDisplay.Equals(ExpectedCanonicalOrDisplay, ESearchCase::IgnoreCase);
		return TestTrue(*FString::Printf(TEXT("%s: Readback name/display strictly matches expected (%s)"), ContextLabel, ExpectedCanonicalOrDisplay), bMatchesExpected);
	};

	auto VerifyFreshGpuEmitterState = [](FAutomationTestBase& TestRef, UNiagaraSystem* TargetSys, const FGuid& ExpectedEmitterGuid, const TCHAR* ContextLabel) -> bool
	{
		if (!TestRef.TestNotNull(*FString::Printf(TEXT("%s: TargetSys valid"), ContextLabel), TargetSys))
		{
			return false;
		}
		if (!TestRef.TestFalse(*FString::Printf(TEXT("%s: No outstanding GPU compilation requests"), ContextLabel), TargetSys->HasOutstandingCompilationRequests(/*bIncludingGPUShaders=*/true)) ||
			!TestRef.TestTrue(*FString::Printf(TEXT("%s: System IsReadyToRun"), ContextLabel), TargetSys->IsReadyToRun()))
		{
			return false;
		}
		if (!TestRef.TestEqual(*FString::Printf(TEXT("%s: Emitter handle count is exactly 1"), ContextLabel), TargetSys->GetEmitterHandles().Num(), 1))
		{
			return false;
		}
		const FGuid CurrentEmitterGuid = TargetSys->GetEmitterHandles()[0].GetId();
		if (!TestRef.TestTrue(*FString::Printf(TEXT("%s: Emitter handle GUID valid"), ContextLabel), CurrentEmitterGuid.IsValid()) ||
			!TestRef.TestEqual(*FString::Printf(TEXT("%s: Emitter handle GUID matches expected"), ContextLabel), CurrentEmitterGuid, ExpectedEmitterGuid))
		{
			return false;
		}
		const FVersionedNiagaraEmitterData* EmitterData = TargetSys->GetEmitterHandles()[0].GetEmitterData();
		if (!TestRef.TestNotNull(*FString::Printf(TEXT("%s: EmitterData nonnull"), ContextLabel), EmitterData) ||
			!TestRef.TestEqual(*FString::Printf(TEXT("%s: SimTarget is GPUComputeSim"), ContextLabel), EmitterData->SimTarget, ENiagaraSimTarget::GPUComputeSim))
		{
			return false;
		}
		const UNiagaraScript* GpuScript = EmitterData->GetGPUComputeScript();
		if (!TestRef.TestNotNull(*FString::Printf(TEXT("%s: GPU compute script valid"), ContextLabel), GpuScript) ||
			!TestRef.TestTrue(*FString::Printf(TEXT("%s: GPU compute script CanBeRunOnGpu"), ContextLabel), GpuScript->CanBeRunOnGpu()) ||
			!TestRef.TestEqual(*FString::Printf(TEXT("%s: GPU compute script status is NCS_UpToDate"), ContextLabel), GpuScript->GetLastCompileStatus(), ENiagaraScriptCompileStatus::NCS_UpToDate) ||
			!TestRef.TestTrue(*FString::Printf(TEXT("%s: GPU compute script IsReadyToRun GPUComputeSim"), ContextLabel), GpuScript->IsReadyToRun(ENiagaraSimTarget::GPUComputeSim)))
		{
			return false;
		}
		return true;
	};

	// 4. Test-local preparation for ActiveSys:
	// a. Author InitializeParticle Color = (0.5, 0.75, 1.0, 1.0)
	FVFXForgeNiagaraInspection::FModuleInputQuery ActiveQuery;
	ActiveQuery.AssetPath = ActiveSysPath;
	ActiveQuery.EmitterName = EmitterInstanceName;
	ActiveQuery.MaxModules = 64;
	ActiveQuery.MaxInputsPerModule = 128;
	TSharedPtr<FJsonObject> ActiveInitialInspection;
	if (!TestTrue(TEXT("ActiveSys initial inspection succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(ActiveQuery, ActiveInitialInspection)))
	{
		return false;
	}

	FInspectedInput InCheck;
	FString AuthorErr;
	if (!TestTrue(TEXT("ActiveSys initial inspection has Color Mode input"),
			FindModuleInput(ActiveInitialInspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Color Mode"), InCheck)))
	{
		return false;
	}
	if (!TestFalse(TEXT("ActiveSys Color Mode EnumPath is non-empty"), InCheck.EnumPath.IsEmpty()))
	{
		return false;
	}
	UEnum* ActiveColorModeEnum = FindFirstObjectSafe<UEnum>(*InCheck.EnumPath);
	if (!TestNotNull(TEXT("ActiveSys Color Mode resolved UEnum is valid"), ActiveColorModeEnum))
	{
		return false;
	}
	bool bActiveHasDirectSet = false;
	for (const FInspectedChoice& Choice : InCheck.EnumChoices)
	{
		if (Choice.Name.Equals(TEXT("Direct Set"), ESearchCase::IgnoreCase) || Choice.DisplayName.Equals(TEXT("Direct Set"), ESearchCase::IgnoreCase))
		{
			bActiveHasDirectSet = true;
			break;
		}
	}
	if (!TestTrue(TEXT("ActiveSys Color Mode has Direct Set choice"), bActiveHasDirectSet)
		|| !TestTrue(TEXT("ActiveSys Author Color Mode Direct Set succeeds"),
			AuthorModuleInput(ActiveSysPath, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), InCheck.Name, TEXT("enum"), MakeShared<FJsonValueString>(TEXT("Direct Set")), AuthorErr)))
	{
		return false;
	}

	TSharedPtr<FJsonObject> ActivePostColorModeInspection;
	if (!TestTrue(TEXT("ActiveSys post-color-mode inspection succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(ActiveQuery, ActivePostColorModeInspection)))
	{
		return false;
	}
	if (!TestTrue(TEXT("ActiveSys InitializeParticle Color input found"),
			FindModuleInput(ActivePostColorModeInspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Color"), InCheck)))
	{
		return false;
	}
	TSharedRef<FJsonObject> InitColObj = MakeShared<FJsonObject>();
	InitColObj->SetNumberField(TEXT("r"), 0.5);
	InitColObj->SetNumberField(TEXT("g"), 0.75);
	InitColObj->SetNumberField(TEXT("b"), 1.0);
	InitColObj->SetNumberField(TEXT("a"), 1.0);
	if (!TestTrue(TEXT("ActiveSys Author InitializeParticle Color (0.5, 0.75, 1.0, 1.0) succeeds"),
		AuthorModuleInput(ActiveSysPath, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), InCheck.Name, TEXT("color"), MakeShared<FJsonValueObject>(InitColObj), AuthorErr)))
	{
		return false;
	}

	// b. Append ScaleColor to ActiveSys at index 4
	TSharedRef<FJsonObject> AddScaleColorReq = MakeShared<FJsonObject>();
	AddScaleColorReq->SetStringField(TEXT("asset_path"), ActiveSysPath);
	AddScaleColorReq->SetStringField(TEXT("emitter_name"), EmitterInstanceName);
	AddScaleColorReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	AddScaleColorReq->SetNumberField(TEXT("target_index"), 4);
	AddScaleColorReq->SetStringField(TEXT("module_script_path"), ModuleScaleColor);
	AddScaleColorReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> AddScaleColorRes;
	if (!TestTrue(TEXT("ActiveSys AddModule ScaleColor at index 4 succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddScaleColorReq, AddScaleColorRes))
		|| !TestTrue(TEXT("ActiveSys AddModule ScaleColor reports success"), Succeeded(AddScaleColorRes)))
	{
		return false;
	}
	FString ActiveScaleColorModName;
	if (!TestTrue(TEXT("AddScaleColorRes has module_name"), AddScaleColorRes->TryGetStringField(TEXT("module_name"), ActiveScaleColorModName)))
	{
		return false;
	}

	// c. Author Scale RGB = (1, 1, 1) on ActiveScaleColorModName
	TSharedPtr<FJsonObject> ActivePostAddInspection;
	if (!TestTrue(TEXT("ActiveSys post-add inspection succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(ActiveQuery, ActivePostAddInspection)))
	{
		return false;
	}
	if (!TestTrue(TEXT("ActiveSys Scale RGB input found"),
			FindModuleInput(ActivePostAddInspection, EmitterInstanceName, TEXT("ParticleUpdate"), ActiveScaleColorModName, TEXT("Scale RGB"), InCheck)))
	{
		return false;
	}
	TSharedRef<FJsonObject> ScaleRgbObj = MakeShared<FJsonObject>();
	ScaleRgbObj->SetNumberField(TEXT("x"), 1.0);
	ScaleRgbObj->SetNumberField(TEXT("y"), 1.0);
	ScaleRgbObj->SetNumberField(TEXT("z"), 1.0);
	if (!TestTrue(TEXT("ActiveSys Author Scale RGB (1, 1, 1) succeeds"),
		AuthorModuleInput(ActiveSysPath, EmitterInstanceName, TEXT("ParticleUpdate"), ActiveScaleColorModName, InCheck.Name, TEXT("vec3"), MakeShared<FJsonValueObject>(ScaleRgbObj), AuthorErr)))
	{
		return false;
	}

	// d. Standard post-edit flush and GPU shader compilation for ActiveSys
	{
		FNiagaraSystemUpdateContext UpdateCtx(ActiveSys, true);
	}
	ActiveSys->EnsureFullyLoaded();
	ActiveSys->WaitForCompilationComplete(/*bIncludingGPUShaders=*/true, /*bShowProgress=*/false);
	if (!TestFalse(TEXT("ActiveSys pre-sim no outstanding compile requests"), ActiveSys->HasOutstandingCompilationRequests(true))
		|| !TestTrue(TEXT("ActiveSys pre-sim IsReadyToRun returns true"), ActiveSys->IsReadyToRun()))
	{
		return false;
	}

	// e. Post-flush readbacks and baseline identity snapshot for ActiveSys
	TSharedPtr<FJsonObject> ActiveBaselineInspection;
	if (!TestTrue(TEXT("ActiveSys baseline post-flush inspection succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(ActiveQuery, ActiveBaselineInspection)))
	{
		return false;
	}
	FInspectedInput ActiveRbLtMode;
	if (!TestTrue(TEXT("ActiveSys baseline post-flush Lifetime Mode found"),
			FindModuleInput(ActiveBaselineInspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime Mode"), ActiveRbLtMode))
		|| !ValidateEnumReadback(ActiveRbLtMode, TEXT("Direct Set"), TEXT("ActiveSys Lifetime Mode")))
	{
		return false;
	}
	FInspectedInput ActiveRbColorMode;
	if (!TestTrue(TEXT("ActiveSys baseline post-flush Color Mode found"),
			FindModuleInput(ActiveBaselineInspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Color Mode"), ActiveRbColorMode))
		|| !ValidateEnumReadback(ActiveRbColorMode, TEXT("Direct Set"), TEXT("ActiveSys Color Mode")))
	{
		return false;
	}

	FInspectedInput ActiveRbInitColor;
	const TSharedPtr<FJsonObject>* ActiveInitColObj = nullptr;
	double InitCr = 0.0, InitCg = 0.0, InitCb = 0.0, InitCa = 0.0;
	if (!TestTrue(TEXT("ActiveSys baseline InitializeParticle Color found"),
			FindModuleInput(ActiveBaselineInspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Color"), ActiveRbInitColor))
		|| !TestEqual(TEXT("ActiveSys baseline InitializeParticle Color write_type is color"), ActiveRbInitColor.WriteType, FString(TEXT("color")))
		|| !TestTrue(TEXT("ActiveSys baseline InitializeParticle Color has object"), ActiveRbInitColor.Value.IsValid() && ActiveRbInitColor.Value->TryGetObject(ActiveInitColObj) && ActiveInitColObj != nullptr)
		|| !TestTrue(TEXT("ActiveSys baseline InitializeParticle Color r is 0.5"), (*ActiveInitColObj)->TryGetNumberField(TEXT("r"), InitCr) && FMath::IsNearlyEqual(InitCr, 0.5, 1e-4))
		|| !TestTrue(TEXT("ActiveSys baseline InitializeParticle Color g is 0.75"), (*ActiveInitColObj)->TryGetNumberField(TEXT("g"), InitCg) && FMath::IsNearlyEqual(InitCg, 0.75, 1e-4))
		|| !TestTrue(TEXT("ActiveSys baseline InitializeParticle Color b is 1.0"), (*ActiveInitColObj)->TryGetNumberField(TEXT("b"), InitCb) && FMath::IsNearlyEqual(InitCb, 1.0, 1e-4))
		|| !TestTrue(TEXT("ActiveSys baseline InitializeParticle Color a is 1.0"), (*ActiveInitColObj)->TryGetNumberField(TEXT("a"), InitCa) && FMath::IsNearlyEqual(InitCa, 1.0, 1e-4)))
	{
		return false;
	}

	FInspectedInput ActiveRbScaleRgb;
	const TSharedPtr<FJsonObject>* ActiveScaleObj = nullptr;
	double ScaleX = 0.0, ScaleY = 0.0, ScaleZ = 0.0;
	if (!TestTrue(TEXT("ActiveSys baseline Scale RGB found"),
			FindModuleInput(ActiveBaselineInspection, EmitterInstanceName, TEXT("ParticleUpdate"), ActiveScaleColorModName, TEXT("Scale RGB"), ActiveRbScaleRgb))
		|| !TestEqual(TEXT("ActiveSys baseline Scale RGB write_type is vec3"), ActiveRbScaleRgb.WriteType, FString(TEXT("vec3")))
		|| !TestTrue(TEXT("ActiveSys baseline Scale RGB has object"), ActiveRbScaleRgb.Value.IsValid() && ActiveRbScaleRgb.Value->TryGetObject(ActiveScaleObj) && ActiveScaleObj != nullptr)
		|| !TestTrue(TEXT("ActiveSys baseline Scale RGB x is 1.0"), (*ActiveScaleObj)->TryGetNumberField(TEXT("x"), ScaleX) && FMath::IsNearlyEqual(ScaleX, 1.0, 1e-4))
		|| !TestTrue(TEXT("ActiveSys baseline Scale RGB y is 1.0"), (*ActiveScaleObj)->TryGetNumberField(TEXT("y"), ScaleY) && FMath::IsNearlyEqual(ScaleY, 1.0, 1e-4))
		|| !TestTrue(TEXT("ActiveSys baseline Scale RGB z is 1.0"), (*ActiveScaleObj)->TryGetNumberField(TEXT("z"), ScaleZ) && FMath::IsNearlyEqual(ScaleZ, 1.0, 1e-4)))
	{
		return false;
	}

	TArray<UNiagaraNodeFunctionCall*> BaselineModules = FNativeChainFixture::ReadStageModulesForSystem(ActiveSys, EmitterInstanceName, ENiagaraScriptUsage::ParticleUpdateScript);
	if (!TestEqual(TEXT("ActiveSys Baseline ParticleUpdate module count is 5"), BaselineModules.Num(), 5)) return false;

	TArray<FGuid> BaselineModuleGuids;
	TArray<FString> BaselineModulePaths;
	for (int32 i = 0; i < BaselineModules.Num(); ++i)
	{
		UNiagaraNodeFunctionCall* ModNode = BaselineModules[i];
		if (!TestNotNull(*FString::Printf(TEXT("ActiveSys Baseline module %d valid"), i), ModNode) ||
			!TestTrue(*FString::Printf(TEXT("ActiveSys Baseline module %d GUID valid"), i), ModNode->NodeGuid.IsValid()) ||
			!TestTrue(*FString::Printf(TEXT("ActiveSys Baseline module %d is enabled"), i), ModNode->IsNodeEnabled()))
		{
			return false;
		}
		BaselineModuleGuids.Add(ModNode->NodeGuid);
		BaselineModulePaths.Add(GetModuleScriptPath(*ModNode));
	}
	if (!TestEqual(TEXT("ActiveSys Baseline module 4 is ScaleColor"), BaselineModulePaths[4], FString(ModuleScaleColor))) return false;

	// 5. Test-local preparation for Independent ControlSys:
	// Assemble direct replacement with Color module (NOT through ReplaceModule)
	FVFXForgeNiagaraInspection::FModuleInputQuery ControlQuery;
	ControlQuery.AssetPath = ControlSysPath;
	ControlQuery.EmitterName = EmitterInstanceName;
	ControlQuery.MaxModules = 64;
	ControlQuery.MaxInputsPerModule = 128;
	TSharedPtr<FJsonObject> ControlInitialInspection;
	if (!TestTrue(TEXT("ControlSys initial inspection succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(ControlQuery, ControlInitialInspection)))
	{
		return false;
	}

	if (!TestTrue(TEXT("ControlSys initial inspection has Color Mode input"),
			FindModuleInput(ControlInitialInspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Color Mode"), InCheck)))
	{
		return false;
	}
	if (!TestFalse(TEXT("ControlSys Color Mode EnumPath is non-empty"), InCheck.EnumPath.IsEmpty()))
	{
		return false;
	}
	UEnum* ControlColorModeEnum = FindFirstObjectSafe<UEnum>(*InCheck.EnumPath);
	if (!TestNotNull(TEXT("ControlSys Color Mode resolved UEnum is valid"), ControlColorModeEnum))
	{
		return false;
	}
	bool bControlHasDirectSet = false;
	for (const FInspectedChoice& Choice : InCheck.EnumChoices)
	{
		if (Choice.Name.Equals(TEXT("Direct Set"), ESearchCase::IgnoreCase) || Choice.DisplayName.Equals(TEXT("Direct Set"), ESearchCase::IgnoreCase))
		{
			bControlHasDirectSet = true;
			break;
		}
	}
	if (!TestTrue(TEXT("ControlSys Color Mode has Direct Set choice"), bControlHasDirectSet)
		|| !TestTrue(TEXT("ControlSys Author Color Mode Direct Set succeeds"),
			AuthorModuleInput(ControlSysPath, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), InCheck.Name, TEXT("enum"), MakeShared<FJsonValueString>(TEXT("Direct Set")), AuthorErr)))
	{
		return false;
	}

	TSharedPtr<FJsonObject> ControlPostColorModeInspection;
	if (!TestTrue(TEXT("ControlSys post-color-mode inspection succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(ControlQuery, ControlPostColorModeInspection)))
	{
		return false;
	}
	if (!TestTrue(TEXT("ControlSys InitializeParticle Color input found"),
			FindModuleInput(ControlPostColorModeInspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Color"), InCheck)))
	{
		return false;
	}
	if (!TestTrue(TEXT("ControlSys Author InitializeParticle Color (0.5, 0.75, 1.0, 1.0) succeeds"),
		AuthorModuleInput(ControlSysPath, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), InCheck.Name, TEXT("color"), MakeShared<FJsonValueObject>(InitColObj), AuthorErr)))
	{
		return false;
	}

	// Directly add Color module to ControlSys at index 4 (AddModule, NOT ReplaceModule)
	TSharedRef<FJsonObject> AddControlColorReq = MakeShared<FJsonObject>();
	AddControlColorReq->SetStringField(TEXT("asset_path"), ControlSysPath);
	AddControlColorReq->SetStringField(TEXT("emitter_name"), EmitterInstanceName);
	AddControlColorReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	AddControlColorReq->SetNumberField(TEXT("target_index"), 4);
	AddControlColorReq->SetStringField(TEXT("module_script_path"), ModuleColor);
	AddControlColorReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> AddControlColorRes;
	if (!TestTrue(TEXT("ControlSys AddModule Color at index 4 succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddControlColorReq, AddControlColorRes))
		|| !TestTrue(TEXT("ControlSys AddModule Color reports success"), Succeeded(AddControlColorRes)))
	{
		return false;
	}
	FString ControlColorModName;
	if (!TestTrue(TEXT("AddControlColorRes has module_name"), AddControlColorRes->TryGetStringField(TEXT("module_name"), ControlColorModName)))
	{
		return false;
	}

	// Author Color = (1.0, 0.2, 0.1, 1.0) on ControlColorModName
	TSharedPtr<FJsonObject> ControlPostAddInspection;
	if (!TestTrue(TEXT("ControlSys post-add inspection succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(ControlQuery, ControlPostAddInspection)))
	{
		return false;
	}
	if (!TestTrue(TEXT("ControlSys Color input found"),
			FindModuleInput(ControlPostAddInspection, EmitterInstanceName, TEXT("ParticleUpdate"), ControlColorModName, TEXT("Color"), InCheck)))
	{
		return false;
	}
	TSharedRef<FJsonObject> ControlTargetColObj = MakeShared<FJsonObject>();
	ControlTargetColObj->SetNumberField(TEXT("r"), 1.0);
	ControlTargetColObj->SetNumberField(TEXT("g"), 0.2);
	ControlTargetColObj->SetNumberField(TEXT("b"), 0.1);
	ControlTargetColObj->SetNumberField(TEXT("a"), 1.0);
	if (!TestTrue(TEXT("ControlSys Author Color (1.0, 0.2, 0.1, 1.0) succeeds"),
		AuthorModuleInput(ControlSysPath, EmitterInstanceName, TEXT("ParticleUpdate"), ControlColorModName, InCheck.Name, TEXT("color"), MakeShared<FJsonValueObject>(ControlTargetColObj), AuthorErr)))
	{
		return false;
	}

	// Flush and wait for GPU compilation on ControlSys
	{
		FNiagaraSystemUpdateContext UpdateCtx(ControlSys, true);
	}
	ControlSys->EnsureFullyLoaded();
	ControlSys->WaitForCompilationComplete(/*bIncludingGPUShaders=*/true, /*bShowProgress=*/false);
	if (!TestFalse(TEXT("ControlSys pre-sim no outstanding compile requests"), ControlSys->HasOutstandingCompilationRequests(true))
		|| !TestTrue(TEXT("ControlSys pre-sim IsReadyToRun returns true"), ControlSys->IsReadyToRun()))
	{
		return false;
	}

	// Post-flush readbacks on ControlSys
	TSharedPtr<FJsonObject> ControlPostFlushInspection;
	if (!TestTrue(TEXT("ControlSys post-flush inspection succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(ControlQuery, ControlPostFlushInspection)))
	{
		return false;
	}
	FInspectedInput ControlRbLtMode;
	if (!TestTrue(TEXT("ControlSys post-flush Lifetime Mode found"),
			FindModuleInput(ControlPostFlushInspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime Mode"), ControlRbLtMode))
		|| !ValidateEnumReadback(ControlRbLtMode, TEXT("Direct Set"), TEXT("ControlSys Lifetime Mode")))
	{
		return false;
	}
	FInspectedInput ControlRbColorMode;
	if (!TestTrue(TEXT("ControlSys post-flush Color Mode found"),
			FindModuleInput(ControlPostFlushInspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Color Mode"), ControlRbColorMode))
		|| !ValidateEnumReadback(ControlRbColorMode, TEXT("Direct Set"), TEXT("ControlSys Color Mode")))
	{
		return false;
	}

	FInspectedInput ControlRbColor;
	const TSharedPtr<FJsonObject>* CtrlColObj = nullptr;
	double CtrlCr = 0.0, CtrlCg = 0.0, CtrlCb = 0.0, CtrlCa = 0.0;
	if (!TestTrue(TEXT("ControlSys post-flush Color found"),
			FindModuleInput(ControlPostFlushInspection, EmitterInstanceName, TEXT("ParticleUpdate"), ControlColorModName, TEXT("Color"), ControlRbColor))
		|| !TestEqual(TEXT("ControlSys post-flush Color write_type is color"), ControlRbColor.WriteType, FString(TEXT("color")))
		|| !TestTrue(TEXT("ControlSys post-flush Color has object"), ControlRbColor.Value.IsValid() && ControlRbColor.Value->TryGetObject(CtrlColObj) && CtrlColObj != nullptr)
		|| !TestTrue(TEXT("ControlSys post-flush Color r is 1.0"), (*CtrlColObj)->TryGetNumberField(TEXT("r"), CtrlCr) && FMath::IsNearlyEqual(CtrlCr, 1.0, 1e-4))
		|| !TestTrue(TEXT("ControlSys post-flush Color g is 0.2"), (*CtrlColObj)->TryGetNumberField(TEXT("g"), CtrlCg) && FMath::IsNearlyEqual(CtrlCg, 0.2, 1e-4))
		|| !TestTrue(TEXT("ControlSys post-flush Color b is 0.1"), (*CtrlColObj)->TryGetNumberField(TEXT("b"), CtrlCb) && FMath::IsNearlyEqual(CtrlCb, 0.1, 1e-4))
		|| !TestTrue(TEXT("ControlSys post-flush Color a is 1.0"), (*CtrlColObj)->TryGetNumberField(TEXT("a"), CtrlCa) && FMath::IsNearlyEqual(CtrlCa, 1.0, 1e-4)))
	{
		return false;
	}

	// 6. Simulate Independent ControlSys (Direct Replacement Baseline)
	if (!VerifyFreshGpuEmitterState(*this, ControlSys, ControlEmitterGuid, TEXT("ControlSys Pre-Capture")))
	{
		return false;
	}
	FGpuCaptureResult ControlRes;
	if (!SimulateAndCapture(*this, World, PreviewScene, Dispatch, ControlSys, EmitterInstanceName, TEXT("Control-DirectColor"), ControlRes, /*bCaptureColor=*/true))
	{
		return false;
	}

	// === 7. PHASE 1 (Baseline ActiveSys): Simulate with FRESH component 1 ===
	if (!VerifyFreshGpuEmitterState(*this, ActiveSys, ActiveEmitterGuid, TEXT("ActiveSys Phase 1 Baseline Pre-Capture")))
	{
		return false;
	}
	FGpuCaptureResult Phase1Res;
	if (!SimulateAndCapture(*this, World, PreviewScene, Dispatch, ActiveSys, EmitterInstanceName, TEXT("Active-Phase1-Baseline"), Phase1Res, /*bCaptureColor=*/true))
	{
		return false;
	}

	// === 8. PHASE 2: PUBLIC ReplaceModule (ScaleColor -> Color at index 4) ===
	TArray<UNiagaraNodeFunctionCall*> PreReplaceModules = FNativeChainFixture::ReadStageModulesForSystem(ActiveSys, EmitterInstanceName, ENiagaraScriptUsage::ParticleUpdateScript);
	if (!TestEqual(TEXT("Pre-replace ParticleUpdate module count is 5"), PreReplaceModules.Num(), 5)
		|| !TestEqual(TEXT("Pre-replace index 4 is ScaleColor"), GetModuleScriptPath(*PreReplaceModules[4]), FString(ModuleScaleColor)))
	{
		return false;
	}
	const FGuid OriginalScaleColorGuid = PreReplaceModules[4]->NodeGuid;

	TSharedRef<FJsonObject> ReplaceReq = MakeShared<FJsonObject>();
	ReplaceReq->SetStringField(TEXT("asset_path"), ActiveSysPath);
	ReplaceReq->SetStringField(TEXT("emitter_name"), EmitterInstanceName);
	ReplaceReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	ReplaceReq->SetNumberField(TEXT("module_index"), 4);
	ReplaceReq->SetStringField(TEXT("expected_module_script_path"), ModuleScaleColor);
	ReplaceReq->SetStringField(TEXT("new_module_script_path"), ModuleColor);
	ReplaceReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> ReplaceRes;
	const bool bReplaceCall = FVFXForgeNiagaraStructureOperations::ReplaceModule(ReplaceReq, ReplaceRes);
	if (!TestTrue(*FString::Printf(TEXT("Phase 2: ReplaceModule ScaleColor -> Color succeeds: %s"), *ErrorCode(ReplaceRes)), bReplaceCall)
		|| !TestTrue(TEXT("Phase 2: ReplaceModule reports success"), Succeeded(ReplaceRes)))
	{
		return false;
	}

	FString ReplacedModuleName;
	if (!TestTrue(TEXT("Phase 2: ReplaceRes has module_name"), ReplaceRes->TryGetStringField(TEXT("module_name"), ReplacedModuleName)))
	{
		return false;
	}

	// Query declared inputs on replaced module and author Color = (1.0, 0.2, 0.1, 1.0)
	TSharedPtr<FJsonObject> Phase2PreAuthorInspection;
	if (!TestTrue(TEXT("Phase 2: ReadModuleInputs succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(ActiveQuery, Phase2PreAuthorInspection)))
	{
		return false;
	}
	FInspectedInput ReplacedColorInput;
	if (!TestTrue(TEXT("Phase 2: Color input found on replaced module"),
			FindModuleInput(Phase2PreAuthorInspection, EmitterInstanceName, TEXT("ParticleUpdate"), ReplacedModuleName, TEXT("Color"), ReplacedColorInput)))
	{
		return false;
	}
	TestEqual(TEXT("Phase 2: Replaced Color input write_type is color"), ReplacedColorInput.WriteType, FString(TEXT("color")));

	TSharedRef<FJsonObject> Phase2ColObj = MakeShared<FJsonObject>();
	Phase2ColObj->SetNumberField(TEXT("r"), 1.0);
	Phase2ColObj->SetNumberField(TEXT("g"), 0.2);
	Phase2ColObj->SetNumberField(TEXT("b"), 0.1);
	Phase2ColObj->SetNumberField(TEXT("a"), 1.0);
	if (!TestTrue(TEXT("Phase 2: Author Color (1.0, 0.2, 0.1, 1.0) succeeds"),
			AuthorModuleInput(ActiveSysPath, EmitterInstanceName, TEXT("ParticleUpdate"), ReplacedModuleName, ReplacedColorInput.Name, TEXT("color"), MakeShared<FJsonValueObject>(Phase2ColObj), AuthorErr)))
	{
		return false;
	}

	// Post-edit update context, EnsureFullyLoaded, and wait for GPU compilation
	{
		FNiagaraSystemUpdateContext UpdateCtx(ActiveSys, true);
	}
	ActiveSys->EnsureFullyLoaded();
	ActiveSys->WaitForCompilationComplete(/*bIncludingGPUShaders=*/true, /*bShowProgress=*/false);
	if (!TestFalse(TEXT("Phase 2: No outstanding GPU compilation requests"), ActiveSys->HasOutstandingCompilationRequests(true))
		|| !TestTrue(TEXT("Phase 2: System IsReadyToRun returns true"), ActiveSys->IsReadyToRun()))
	{
		return false;
	}

	// Verify stack structure after ReplaceModule
	TArray<UNiagaraNodeFunctionCall*> Phase2Modules = FNativeChainFixture::ReadStageModulesForSystem(ActiveSys, EmitterInstanceName, ENiagaraScriptUsage::ParticleUpdateScript);
	if (!TestEqual(TEXT("Phase 2: ParticleUpdate module count is 5"), Phase2Modules.Num(), 5)) return false;

	// Modules 0-3 GUIDs unchanged
	for (int32 i = 0; i < 4; ++i)
	{
		if (!TestNotNull(*FString::Printf(TEXT("Phase 2: Module %d valid"), i), Phase2Modules[i])
			|| !TestEqual(*FString::Printf(TEXT("Phase 2: Module %d GUID unchanged"), i), Phase2Modules[i]->NodeGuid, BaselineModuleGuids[i])
			|| !TestEqual(*FString::Printf(TEXT("Phase 2: Module %d script path unchanged"), i), GetModuleScriptPath(*Phase2Modules[i]), BaselineModulePaths[i])
			|| !TestTrue(*FString::Printf(TEXT("Phase 2: Module %d is enabled"), i), Phase2Modules[i]->IsNodeEnabled()))
		{
			return false;
		}
	}
	// Module 4: Color with new distinct GUID
	if (!TestNotNull(TEXT("Phase 2: Module 4 valid"), Phase2Modules[4])
		|| !TestTrue(TEXT("Phase 2: Module 4 GUID valid"), Phase2Modules[4]->NodeGuid.IsValid())
		|| !TestFalse(TEXT("Phase 2: Module 4 GUID is distinct from original ScaleColor GUID"), Phase2Modules[4]->NodeGuid == OriginalScaleColorGuid)
		|| !TestEqual(TEXT("Phase 2: Module 4 script path is Color"), GetModuleScriptPath(*Phase2Modules[4]), FString(ModuleColor))
		|| !TestTrue(TEXT("Phase 2: Module 4 is enabled"), Phase2Modules[4]->IsNodeEnabled()))
	{
		return false;
	}
	const FGuid Phase2ColorGuid = Phase2Modules[4]->NodeGuid;

	// Fresh public readback AFTER flush and BEFORE component creation
	TSharedPtr<FJsonObject> Phase2PostFlushInspection;
	if (!TestTrue(TEXT("Phase 2: Post-flush ReadModuleInputs succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(ActiveQuery, Phase2PostFlushInspection)))
	{
		return false;
	}
	FInspectedInput Phase2RbLtMode;
	if (!TestTrue(TEXT("Phase 2: Lifetime Mode found post-flush"),
			FindModuleInput(Phase2PostFlushInspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime Mode"), Phase2RbLtMode))
		|| !ValidateEnumReadback(Phase2RbLtMode, TEXT("Direct Set"), TEXT("Phase 2 Lifetime Mode")))
	{
		return false;
	}
	FInspectedInput Phase2RbColorMode;
	if (!TestTrue(TEXT("Phase 2: Color Mode found post-flush"),
			FindModuleInput(Phase2PostFlushInspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Color Mode"), Phase2RbColorMode))
		|| !ValidateEnumReadback(Phase2RbColorMode, TEXT("Direct Set"), TEXT("Phase 2 Color Mode")))
	{
		return false;
	}

	FInspectedInput Phase2PostFlushColorInput;
	const TSharedPtr<FJsonObject>* P2ColObj = nullptr;
	double P2Cr = 0.0, P2Cg = 0.0, P2Cb = 0.0, P2Ca = 0.0;
	if (!TestTrue(TEXT("Phase 2: Color input found post-flush"),
			FindModuleInput(Phase2PostFlushInspection, EmitterInstanceName, TEXT("ParticleUpdate"), ReplacedModuleName, TEXT("Color"), Phase2PostFlushColorInput))
		|| !TestEqual(TEXT("Phase 2: Post-flush Color write_type is color"), Phase2PostFlushColorInput.WriteType, FString(TEXT("color")))
		|| !TestEqual(TEXT("Phase 2: Post-flush Color source is rapid_iteration"), Phase2PostFlushColorInput.Source, FString(TEXT("rapid_iteration")))
		|| !TestTrue(TEXT("Phase 2: Post-flush Color has object"), Phase2PostFlushColorInput.Value.IsValid() && Phase2PostFlushColorInput.Value->TryGetObject(P2ColObj) && P2ColObj != nullptr)
		|| !TestTrue(TEXT("Phase 2: Post-flush Color r is 1.0"), (*P2ColObj)->TryGetNumberField(TEXT("r"), P2Cr) && FMath::IsNearlyEqual(P2Cr, 1.0, 1e-4))
		|| !TestTrue(TEXT("Phase 2: Post-flush Color g is 0.2"), (*P2ColObj)->TryGetNumberField(TEXT("g"), P2Cg) && FMath::IsNearlyEqual(P2Cg, 0.2, 1e-4))
		|| !TestTrue(TEXT("Phase 2: Post-flush Color b is 0.1"), (*P2ColObj)->TryGetNumberField(TEXT("b"), P2Cb) && FMath::IsNearlyEqual(P2Cb, 0.1, 1e-4))
		|| !TestTrue(TEXT("Phase 2: Post-flush Color a is 1.0"), (*P2ColObj)->TryGetNumberField(TEXT("a"), P2Ca) && FMath::IsNearlyEqual(P2Ca, 1.0, 1e-4)))
	{
		return false;
	}

	// Run Phase 2 simulation on FRESH component 2
	if (!VerifyFreshGpuEmitterState(*this, ActiveSys, ActiveEmitterGuid, TEXT("ActiveSys Phase 2 Replaced Pre-Capture")))
	{
		return false;
	}
	FGpuCaptureResult Phase2Res;
	if (!SimulateAndCapture(*this, World, PreviewScene, Dispatch, ActiveSys, EmitterInstanceName, TEXT("Active-Phase2-Replaced"), Phase2Res, /*bCaptureColor=*/true))
	{
		return false;
	}

	// === 9. PHASE 3: PUBLIC ReplaceModule (Color -> ScaleColor at index 4) RESTORATION ===
	TSharedRef<FJsonObject> RestoreReq = MakeShared<FJsonObject>();
	RestoreReq->SetStringField(TEXT("asset_path"), ActiveSysPath);
	RestoreReq->SetStringField(TEXT("emitter_name"), EmitterInstanceName);
	RestoreReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	RestoreReq->SetNumberField(TEXT("module_index"), 4);
	RestoreReq->SetStringField(TEXT("expected_module_script_path"), ModuleColor);
	RestoreReq->SetStringField(TEXT("new_module_script_path"), ModuleScaleColor);
	RestoreReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> RestoreRes;
	const bool bRestoreCall = FVFXForgeNiagaraStructureOperations::ReplaceModule(RestoreReq, RestoreRes);
	if (!TestTrue(*FString::Printf(TEXT("Phase 3: ReplaceModule Color -> ScaleColor succeeds: %s"), *ErrorCode(RestoreRes)), bRestoreCall)
		|| !TestTrue(TEXT("Phase 3: ReplaceModule reports success"), Succeeded(RestoreRes)))
	{
		return false;
	}

	FString RestoredModuleName;
	if (!TestTrue(TEXT("Phase 3: RestoreRes has module_name"), RestoreRes->TryGetStringField(TEXT("module_name"), RestoredModuleName)))
	{
		return false;
	}

	// Query declared inputs on restored module and author Scale RGB = (1.0, 1.0, 1.0)
	TSharedPtr<FJsonObject> Phase3PreAuthorInspection;
	if (!TestTrue(TEXT("Phase 3: ReadModuleInputs succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(ActiveQuery, Phase3PreAuthorInspection)))
	{
		return false;
	}
	FInspectedInput RestoredScaleRGBInput;
	if (!TestTrue(TEXT("Phase 3: Scale RGB input found on restored module"),
			FindModuleInput(Phase3PreAuthorInspection, EmitterInstanceName, TEXT("ParticleUpdate"), RestoredModuleName, TEXT("Scale RGB"), RestoredScaleRGBInput)))
	{
		return false;
	}
	TestEqual(TEXT("Phase 3: Restored Scale RGB input write_type is vec3"), RestoredScaleRGBInput.WriteType, FString(TEXT("vec3")));

	TSharedRef<FJsonObject> Phase3ScaleObj = MakeShared<FJsonObject>();
	Phase3ScaleObj->SetNumberField(TEXT("x"), 1.0);
	Phase3ScaleObj->SetNumberField(TEXT("y"), 1.0);
	Phase3ScaleObj->SetNumberField(TEXT("z"), 1.0);
	if (!TestTrue(TEXT("Phase 3: Author Scale RGB (1, 1, 1) succeeds"),
			AuthorModuleInput(ActiveSysPath, EmitterInstanceName, TEXT("ParticleUpdate"), RestoredModuleName, RestoredScaleRGBInput.Name, TEXT("vec3"), MakeShared<FJsonValueObject>(Phase3ScaleObj), AuthorErr)))
	{
		return false;
	}

	// Post-edit update context, EnsureFullyLoaded, and wait for GPU compilation
	{
		FNiagaraSystemUpdateContext UpdateCtx(ActiveSys, true);
	}
	ActiveSys->EnsureFullyLoaded();
	ActiveSys->WaitForCompilationComplete(/*bIncludingGPUShaders=*/true, /*bShowProgress=*/false);
	if (!TestFalse(TEXT("Phase 3: No outstanding GPU compilation requests"), ActiveSys->HasOutstandingCompilationRequests(true))
		|| !TestTrue(TEXT("Phase 3: System IsReadyToRun returns true"), ActiveSys->IsReadyToRun()))
	{
		return false;
	}

	// Verify stack structure after restoration
	TArray<UNiagaraNodeFunctionCall*> Phase3Modules = FNativeChainFixture::ReadStageModulesForSystem(ActiveSys, EmitterInstanceName, ENiagaraScriptUsage::ParticleUpdateScript);
	if (!TestEqual(TEXT("Phase 3: ParticleUpdate module count is 5"), Phase3Modules.Num(), 5)) return false;

	// Modules 0-3 GUIDs unchanged
	for (int32 i = 0; i < 4; ++i)
	{
		if (!TestNotNull(*FString::Printf(TEXT("Phase 3: Module %d valid"), i), Phase3Modules[i])
			|| !TestEqual(*FString::Printf(TEXT("Phase 3: Module %d GUID unchanged"), i), Phase3Modules[i]->NodeGuid, BaselineModuleGuids[i])
			|| !TestEqual(*FString::Printf(TEXT("Phase 3: Module %d script path unchanged"), i), GetModuleScriptPath(*Phase3Modules[i]), BaselineModulePaths[i])
			|| !TestTrue(*FString::Printf(TEXT("Phase 3: Module %d is enabled"), i), Phase3Modules[i]->IsNodeEnabled()))
		{
			return false;
		}
	}
	// Module 4: ScaleColor with new distinct GUID (distinct from Phase 2 Color GUID and Original ScaleColor GUID)
	if (!TestNotNull(TEXT("Phase 3: Module 4 valid"), Phase3Modules[4])
		|| !TestTrue(TEXT("Phase 3: Module 4 GUID valid"), Phase3Modules[4]->NodeGuid.IsValid())
		|| !TestFalse(TEXT("Phase 3: Module 4 GUID is distinct from Phase 2 Color GUID"), Phase3Modules[4]->NodeGuid == Phase2ColorGuid)
		|| !TestFalse(TEXT("Phase 3: Module 4 GUID is distinct from original ScaleColor GUID"), Phase3Modules[4]->NodeGuid == OriginalScaleColorGuid)
		|| !TestEqual(TEXT("Phase 3: Module 4 script path is ScaleColor"), GetModuleScriptPath(*Phase3Modules[4]), FString(ModuleScaleColor))
		|| !TestTrue(TEXT("Phase 3: Module 4 is enabled"), Phase3Modules[4]->IsNodeEnabled()))
	{
		return false;
	}

	// Fresh public readback of Scale RGB post-flush
	TSharedPtr<FJsonObject> Phase3PostFlushInspection;
	if (!TestTrue(TEXT("Phase 3: Post-flush ReadModuleInputs succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(ActiveQuery, Phase3PostFlushInspection)))
	{
		return false;
	}
	FInspectedInput Phase3RbLtMode;
	if (!TestTrue(TEXT("Phase 3: Lifetime Mode found post-flush"),
			FindModuleInput(Phase3PostFlushInspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime Mode"), Phase3RbLtMode))
		|| !ValidateEnumReadback(Phase3RbLtMode, TEXT("Direct Set"), TEXT("Phase 3 Lifetime Mode")))
	{
		return false;
	}
	FInspectedInput Phase3RbColorMode;
	if (!TestTrue(TEXT("Phase 3: Color Mode found post-flush"),
			FindModuleInput(Phase3PostFlushInspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Color Mode"), Phase3RbColorMode))
		|| !ValidateEnumReadback(Phase3RbColorMode, TEXT("Direct Set"), TEXT("Phase 3 Color Mode")))
	{
		return false;
	}

	FInspectedInput Phase3PostFlushScaleInput;
	const TSharedPtr<FJsonObject>* P3ScaleObj = nullptr;
	double P3Sx = 0.0, P3Sy = 0.0, P3Sz = 0.0;
	if (!TestTrue(TEXT("Phase 3: Scale RGB found post-flush"),
			FindModuleInput(Phase3PostFlushInspection, EmitterInstanceName, TEXT("ParticleUpdate"), RestoredModuleName, TEXT("Scale RGB"), Phase3PostFlushScaleInput))
		|| !TestEqual(TEXT("Phase 3: Post-flush Scale RGB write_type is vec3"), Phase3PostFlushScaleInput.WriteType, FString(TEXT("vec3")))
		|| !TestTrue(TEXT("Phase 3: Post-flush Scale RGB has object"), Phase3PostFlushScaleInput.Value.IsValid() && Phase3PostFlushScaleInput.Value->TryGetObject(P3ScaleObj) && P3ScaleObj != nullptr)
		|| !TestTrue(TEXT("Phase 3: Post-flush Scale RGB x is 1.0"), (*P3ScaleObj)->TryGetNumberField(TEXT("x"), P3Sx) && FMath::IsNearlyEqual(P3Sx, 1.0, 1e-4))
		|| !TestTrue(TEXT("Phase 3: Post-flush Scale RGB y is 1.0"), (*P3ScaleObj)->TryGetNumberField(TEXT("y"), P3Sy) && FMath::IsNearlyEqual(P3Sy, 1.0, 1e-4))
		|| !TestTrue(TEXT("Phase 3: Post-flush Scale RGB z is 1.0"), (*P3ScaleObj)->TryGetNumberField(TEXT("z"), P3Sz) && FMath::IsNearlyEqual(P3Sz, 1.0, 1e-4)))
	{
		return false;
	}

	// Run Phase 3 simulation on FRESH component 3
	if (!VerifyFreshGpuEmitterState(*this, ActiveSys, ActiveEmitterGuid, TEXT("ActiveSys Phase 3 Restored Pre-Capture")))
	{
		return false;
	}
	FGpuCaptureResult Phase3Res;
	if (!SimulateAndCapture(*this, World, PreviewScene, Dispatch, ActiveSys, EmitterInstanceName, TEXT("Active-Phase3-Restored"), Phase3Res, /*bCaptureColor=*/true))
	{
		return false;
	}

	// === 10. Rigorous cross-phase assertions across all 4 runs ===
	const int32 Count = Phase1Res.InstanceCount;
	if (!TestTrue(TEXT("Phase 1 GPU particle count > 0"), Count > 0) ||
		!TestEqual(TEXT("Control particle count matches Phase 1"), ControlRes.InstanceCount, Count) ||
		!TestEqual(TEXT("Phase 2 particle count matches Phase 1"), Phase2Res.InstanceCount, Count) ||
		!TestEqual(TEXT("Phase 3 particle count matches Phase 1"), Phase3Res.InstanceCount, Count))
	{
		AddError(FString::Printf(TEXT("Instance count mismatch across runs: P1=%d, Ctrl=%d, P2=%d, P3=%d"),
			Phase1Res.InstanceCount, ControlRes.InstanceCount, Phase2Res.InstanceCount, Phase3Res.InstanceCount));
		return false;
	}

	// Explicit Lifetime 5.0s (± 0.01s) on all 4 captures
	for (int32 i = 0; i < Count; ++i)
	{
		if (!TestTrue(*FString::Printf(TEXT("Control particle %d Lifetime == 5.0 (actual=%.4f)"), i, ControlRes.Lifetimes[i]), FMath::IsNearlyEqual(ControlRes.Lifetimes[i], 5.0f, 0.01f)) ||
			!TestTrue(*FString::Printf(TEXT("Phase 1 particle %d Lifetime == 5.0 (actual=%.4f)"), i, Phase1Res.Lifetimes[i]), FMath::IsNearlyEqual(Phase1Res.Lifetimes[i], 5.0f, 0.01f)) ||
			!TestTrue(*FString::Printf(TEXT("Phase 2 particle %d Lifetime == 5.0 (actual=%.4f)"), i, Phase2Res.Lifetimes[i]), FMath::IsNearlyEqual(Phase2Res.Lifetimes[i], 5.0f, 0.01f)) ||
			!TestTrue(*FString::Printf(TEXT("Phase 3 particle %d Lifetime == 5.0 (actual=%.4f)"), i, Phase3Res.Lifetimes[i]), FMath::IsNearlyEqual(Phase3Res.Lifetimes[i], 5.0f, 0.01f)))
		{
			return false;
		}
	}

	// Sorted Age distributions within 1e-3s comparability
	TArray<float> CtrlSortedAges = ControlRes.Ages;
	TArray<float> P1SortedAges = Phase1Res.Ages;
	TArray<float> P2SortedAges = Phase2Res.Ages;
	TArray<float> P3SortedAges = Phase3Res.Ages;
	CtrlSortedAges.Sort();
	P1SortedAges.Sort();
	P2SortedAges.Sort();
	P3SortedAges.Sort();

	float MaxP1AgeDelta = 0.0f;
	float MaxP2AgeDelta = 0.0f;
	float MaxP3AgeDelta = 0.0f;
	for (int32 i = 0; i < Count; ++i)
	{
		const float CtrlAge = CtrlSortedAges[i];
		const float P1Age = P1SortedAges[i];
		const float P2Age = P2SortedAges[i];
		const float P3Age = P3SortedAges[i];
		const float D1 = FMath::Abs(P1Age - CtrlAge);
		const float D2 = FMath::Abs(P2Age - CtrlAge);
		const float D3 = FMath::Abs(P3Age - CtrlAge);
		MaxP1AgeDelta = FMath::Max(MaxP1AgeDelta, D1);
		MaxP2AgeDelta = FMath::Max(MaxP2AgeDelta, D2);
		MaxP3AgeDelta = FMath::Max(MaxP3AgeDelta, D3);

		if (!TestTrue(*FString::Printf(TEXT("Sorted Age %d P1 vs Ctrl delta <= 1e-3s (diff=%.6f)"), i, D1), D1 <= 1e-3f) ||
			!TestTrue(*FString::Printf(TEXT("Sorted Age %d P2 vs Ctrl delta <= 1e-3s (diff=%.6f)"), i, D2), D2 <= 1e-3f) ||
			!TestTrue(*FString::Printf(TEXT("Sorted Age %d P3 vs Ctrl delta <= 1e-3s (diff=%.6f)"), i, D3), D3 <= 1e-3f))
		{
			return false;
		}
	}

	// Expected vs measured colors across all 4 phases and diffs
	const FLinearColor ExpectedControlColor(1.0f, 0.2f, 0.1f, 1.0f);
	const FLinearColor ExpectedP1Color(0.5f, 0.75f, 1.0f, 1.0f);
	const FLinearColor ExpectedP2Color(1.0f, 0.2f, 0.1f, 1.0f);
	const FLinearColor ExpectedP3Color(0.5f, 0.75f, 1.0f, 1.0f);

	float MaxControlColorError = 0.0f;
	for (int32 i = 0; i < Count; ++i)
	{
		const FLinearColor& Col = ControlRes.Colors[i];
		const float Err = FMath::Max(FMath::Max(FMath::Abs(Col.R - ExpectedControlColor.R), FMath::Abs(Col.G - ExpectedControlColor.G)),
			FMath::Max(FMath::Abs(Col.B - ExpectedControlColor.B), FMath::Abs(Col.A - ExpectedControlColor.A)));
		MaxControlColorError = FMath::Max(MaxControlColorError, Err);
		if (!TestTrue(*FString::Printf(TEXT("Control particle %d Color matches expected (1.0, 0.2, 0.1, 1.0)"), i), Err <= 1e-4f))
		{
			return false;
		}
	}

	float MaxP1ColorError = 0.0f;
	for (int32 i = 0; i < Count; ++i)
	{
		const FLinearColor& Col = Phase1Res.Colors[i];
		const float Err = FMath::Max(FMath::Max(FMath::Abs(Col.R - ExpectedP1Color.R), FMath::Abs(Col.G - ExpectedP1Color.G)),
			FMath::Max(FMath::Abs(Col.B - ExpectedP1Color.B), FMath::Abs(Col.A - ExpectedP1Color.A)));
		MaxP1ColorError = FMath::Max(MaxP1ColorError, Err);
		if (!TestTrue(*FString::Printf(TEXT("Phase 1 particle %d Color matches expected (0.5, 0.75, 1.0, 1.0)"), i), Err <= 1e-4f))
		{
			return false;
		}
	}

	float MaxP2ColorError = 0.0f;
	float MaxP2VsControlColorDiff = 0.0f;
	for (int32 i = 0; i < Count; ++i)
	{
		const FLinearColor& Col = Phase2Res.Colors[i];
		const FLinearColor& CtrlCol = ControlRes.Colors[i];
		const float ErrExpected = FMath::Max(FMath::Max(FMath::Abs(Col.R - ExpectedP2Color.R), FMath::Abs(Col.G - ExpectedP2Color.G)),
			FMath::Max(FMath::Abs(Col.B - ExpectedP2Color.B), FMath::Abs(Col.A - ExpectedP2Color.A)));
		const float ErrControl = FMath::Max(FMath::Max(FMath::Abs(Col.R - CtrlCol.R), FMath::Abs(Col.G - CtrlCol.G)),
			FMath::Max(FMath::Abs(Col.B - CtrlCol.B), FMath::Abs(Col.A - CtrlCol.A)));
		MaxP2ColorError = FMath::Max(MaxP2ColorError, ErrExpected);
		MaxP2VsControlColorDiff = FMath::Max(MaxP2VsControlColorDiff, ErrControl);
		if (!TestTrue(*FString::Printf(TEXT("Phase 2 particle %d Color matches expected (1.0, 0.2, 0.1, 1.0)"), i), ErrExpected <= 1e-4f) ||
			!TestTrue(*FString::Printf(TEXT("Phase 2 particle %d Color matches ControlSys"), i), ErrControl <= 1e-4f))
		{
			return false;
		}
	}

	float MaxP3ColorError = 0.0f;
	float MaxP3VsP1ColorDiff = 0.0f;
	for (int32 i = 0; i < Count; ++i)
	{
		const FLinearColor& Col = Phase3Res.Colors[i];
		const FLinearColor& BaseCol = Phase1Res.Colors[i];
		const float ErrExpected = FMath::Max(FMath::Max(FMath::Abs(Col.R - ExpectedP3Color.R), FMath::Abs(Col.G - ExpectedP3Color.G)),
			FMath::Max(FMath::Abs(Col.B - ExpectedP3Color.B), FMath::Abs(Col.A - ExpectedP3Color.A)));
		const float ErrBase = FMath::Max(FMath::Max(FMath::Abs(Col.R - BaseCol.R), FMath::Abs(Col.G - BaseCol.G)),
			FMath::Max(FMath::Abs(Col.B - BaseCol.B), FMath::Abs(Col.A - BaseCol.A)));
		MaxP3ColorError = FMath::Max(MaxP3ColorError, ErrExpected);
		MaxP3VsP1ColorDiff = FMath::Max(MaxP3VsP1ColorDiff, ErrBase);
		if (!TestTrue(*FString::Printf(TEXT("Phase 3 particle %d Color matches expected (0.5, 0.75, 1.0, 1.0)"), i), ErrExpected <= 1e-4f) ||
			!TestTrue(*FString::Printf(TEXT("Phase 3 particle %d Color matches Phase 1 Baseline"), i), ErrBase <= 1e-4f))
		{
			return false;
		}
	}

	// Kinematics mean bounds (invariant kinematics under color change)
	const double P2DeltaMeanVz = FMath::Abs(Phase2Res.MeanVz - Phase1Res.MeanVz);
	const double P2DeltaMeanZ = FMath::Abs(Phase2Res.MeanZ - Phase1Res.MeanZ);
	TestTrue(*FString::Printf(TEXT("Phase 2 vs Phase 1 |Delta Mean Vz| < 5.0 cm/s (actual=%.4f)"), P2DeltaMeanVz), P2DeltaMeanVz < 5.0);
	TestTrue(*FString::Printf(TEXT("Phase 2 vs Phase 1 |Delta Mean Z| < 2.0 cm (actual=%.4f)"), P2DeltaMeanZ), P2DeltaMeanZ < 2.0);

	const double CtrlDeltaMeanVz = FMath::Abs(Phase2Res.MeanVz - ControlRes.MeanVz);
	const double CtrlDeltaMeanZ = FMath::Abs(Phase2Res.MeanZ - ControlRes.MeanZ);
	TestTrue(*FString::Printf(TEXT("Phase 2 vs Control |Delta Mean Vz| < 5.0 cm/s (actual=%.4f)"), CtrlDeltaMeanVz), CtrlDeltaMeanVz < 5.0);
	TestTrue(*FString::Printf(TEXT("Phase 2 vs Control |Delta Mean Z| < 2.0 cm (actual=%.4f)"), CtrlDeltaMeanZ), CtrlDeltaMeanZ < 2.0);

	const double P3DeltaMeanVz = FMath::Abs(Phase3Res.MeanVz - Phase1Res.MeanVz);
	const double P3DeltaMeanZ = FMath::Abs(Phase3Res.MeanZ - Phase1Res.MeanZ);
	TestTrue(*FString::Printf(TEXT("Restoration |Delta Mean Vz| < 5.0 cm/s (actual=%.4f)"), P3DeltaMeanVz), P3DeltaMeanVz < 5.0);
	TestTrue(*FString::Printf(TEXT("Restoration |Delta Mean Z| < 2.0 cm (actual=%.4f)"), P3DeltaMeanZ), P3DeltaMeanZ < 2.0);

	AddInfo(FString::Printf(TEXT("[GPU_REPLACE_SIM_SUCCESS] Measured 3-phase replacement cycle on SAME UNiagaraSystem:\n")
		TEXT("  Control (Direct Color):        Count=%d, Expected=(1.0,0.2,0.1,1), MaxError=%.6f, MeanVz=%.2f cm/s, MeanZ=%.2f cm\n")
		TEXT("  Phase 1 (Baseline ScaleColor): Count=%d, Expected=(0.5,0.75,1,1), MaxError=%.6f, MeanVz=%.2f cm/s, MeanZ=%.2f cm\n")
		TEXT("  Phase 2 (Replaced Color):      Count=%d, Expected=(1.0,0.2,0.1,1), MaxError=%.6f, MaxVsCtrlDiff=%.6f, MeanVz=%.2f cm/s, MeanZ=%.2f cm\n")
		TEXT("  Phase 3 (Restored ScaleColor): Count=%d, Expected=(0.5,0.75,1,1), MaxError=%.6f, MaxVsBaseDiff=%.6f, MeanVz=%.2f cm/s, MeanZ=%.2f cm\n")
		TEXT("  Age distribution comparability: MaxP1AgeDelta=%.6fs, MaxP2AgeDelta=%.6fs, MaxP3AgeDelta=%.6fs (all <= 1e-3s)\n")
		TEXT("  Kinematics Mean Bounds: P2 vs P1 |Delta Mean Vz|=%.4f cm/s (<5.0), |Delta Mean Z|=%.4f cm (<2.0)\n")
		TEXT("  Restoration Mean Bounds: P3 vs P1 |Delta Mean Vz|=%.4f cm/s (<5.0), |Delta Mean Z|=%.4f cm (<2.0)\n")
		TEXT("  (Bounded mean kinematics verified; full XYZ per-particle identity across GPU index is not asserted)."),
		ControlRes.InstanceCount, MaxControlColorError, ControlRes.MeanVz, ControlRes.MeanZ,
		Phase1Res.InstanceCount, MaxP1ColorError, Phase1Res.MeanVz, Phase1Res.MeanZ,
		Phase2Res.InstanceCount, MaxP2ColorError, MaxP2VsControlColorDiff, Phase2Res.MeanVz, Phase2Res.MeanZ,
		Phase3Res.InstanceCount, MaxP3ColorError, MaxP3VsP1ColorDiff, Phase3Res.MeanVz, Phase3Res.MeanZ,
		MaxP1AgeDelta, MaxP2AgeDelta, MaxP3AgeDelta,
		P2DeltaMeanVz, P2DeltaMeanZ,
		P3DeltaMeanVz, P3DeltaMeanZ));

	return true;
}


// -------------------------------------------------------------------------------------------------
// -------------------------------------------------------------------------------------------------
// Native Chain GPU Move Simulation Test (FORGE-NATIVE-GPU-MOVE-01)
// Proves genuine runtime execution order semantics via public MoveModule crossing adjacent
// Color and ScaleColor in ParticleUpdate on GPU Compute Sim (D3D12 SM6) without re-authoring
// inputs across mutations.
// Order A [Color at 4, ScaleColor at 5]: Color sets (1, 0.2, 0.1, 1), then ScaleColor executes with
//   Color Value To Scale defaulting to Particles.Initial.Color (0.5, 0.75, 1.0, 1.0) * Scale RGB (0.5, 0.5, 0.5),
//   overwriting Particles.Color with (0.25, 0.375, 0.5, 1.0).
// Order B [ScaleColor at 4, Color at 5]: ScaleColor writes first, then Color executes second and
//   overwrites Particles.Color with (1.0, 0.2, 0.1, 1.0).
// -------------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNativeChainGpuMoveSimTest,
	"VFXForge.Niagara.NativeChainGpuMoveSimulation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNativeChainGpuMoveSimTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeNiagaraNativeChainTest;
	using namespace VFXForgeNiagaraNativeChainGpuCommon;

	FNativeChainFixture Fixture;
	const FString EmitterInstanceName = TEXT("GpuMoveEmitter");

	FPreviewScene PreviewScene;
	UWorld* World = PreviewScene.GetWorld();
	if (!TestNotNull(TEXT("Preview world exists"), World)) return false;
	if (!World->FXSystem)
	{
		World->CreateFXSystem();
	}
	FNiagaraGpuComputeDispatchInterface* Dispatch = FNiagaraGpuComputeDispatchInterface::Get(World);
	if (!TestNotNull(TEXT("GPU Compute Dispatch Interface valid"), Dispatch))
	{
		return false;
	}

	constexpr int32 DispatchTicks = 20;

	// === 1. BUILD INITIAL SYSTEMS VIA AssembleGpuSystem ===
	UNiagaraSystem* ActiveSys = nullptr;
	if (!AssembleGpuSystem(*this, Fixture, TEXT("NS_GpuMoveActive"), TEXT("NE_GpuMoveActive"), EmitterInstanceName, -980.0, 0.5, ActiveSys))
	{
		return false;
	}
	if (!TestNotNull(TEXT("ActiveSys assembled"), ActiveSys)) return false;
	const FString ActiveSysPath = ActiveSys->GetPathName();

	UNiagaraSystem* ControlSys = nullptr;
	if (!AssembleGpuSystem(*this, Fixture, TEXT("NS_GpuMoveControl"), TEXT("NE_GpuMoveControl"), EmitterInstanceName, -980.0, 0.5, ControlSys))
	{
		return false;
	}
	if (!TestNotNull(TEXT("ControlSys assembled"), ControlSys)) return false;
	const FString ControlSysPath = ControlSys->GetPathName();

	// Verify both systems have exactly 1 emitter handle and capture stable handle GUIDs
	if (!TestEqual(TEXT("ActiveSys emitter handle count is 1"), ActiveSys->GetEmitterHandles().Num(), 1) ||
		!TestEqual(TEXT("ControlSys emitter handle count is 1"), ControlSys->GetEmitterHandles().Num(), 1))
	{
		return false;
	}
	const FGuid ActiveEmitterGuid = ActiveSys->GetEmitterHandles()[0].GetId();
	const FGuid ControlEmitterGuid = ControlSys->GetEmitterHandles()[0].GetId();
	if (!TestTrue(TEXT("Active emitter handle GUID valid"), ActiveEmitterGuid.IsValid()) ||
		!TestTrue(TEXT("Control emitter handle GUID valid"), ControlEmitterGuid.IsValid()))
	{
		return false;
	}

	// === 2. ASSERT INITIAL 4 PHYSICS MODULES IN ParticleUpdate FOR BOTH SYSTEMS ===
	const TCHAR* ExpectedPhysics4[] = {
		ModuleParticleState,
		ModuleGravityForce,
		ModuleDrag,
		ModuleSolveForces
	};

	TArray<UNiagaraNodeFunctionCall*> ActiveInitMods = FNativeChainFixture::ReadStageModulesForSystem(
		ActiveSys, EmitterInstanceName, ENiagaraScriptUsage::ParticleUpdateScript);
	if (!TestEqual(TEXT("ActiveSys initial ParticleUpdate module count is 4"), ActiveInitMods.Num(), 4)) return false;
	TArray<FGuid> ActivePhysicsGuids;
	for (int32 i = 0; i < 4; ++i)
	{
		if (!TestEqual(*FString::Printf(TEXT("ActiveSys initial module %d matches %s"), i, ExpectedPhysics4[i]),
				GetModuleScriptPath(*ActiveInitMods[i]), FString(ExpectedPhysics4[i])))
		{
			return false;
		}
		if (!TestNotNull(*FString::Printf(TEXT("ActiveSys initial module %d valid"), i), ActiveInitMods[i]) ||
			!TestTrue(*FString::Printf(TEXT("ActiveSys initial module %d GUID valid"), i), ActiveInitMods[i]->NodeGuid.IsValid()) ||
			!TestTrue(*FString::Printf(TEXT("ActiveSys initial module %d is enabled"), i), ActiveInitMods[i]->IsNodeEnabled()))
		{
			return false;
		}
		ActivePhysicsGuids.Add(ActiveInitMods[i]->NodeGuid);
	}

	TArray<UNiagaraNodeFunctionCall*> ControlInitMods = FNativeChainFixture::ReadStageModulesForSystem(
		ControlSys, EmitterInstanceName, ENiagaraScriptUsage::ParticleUpdateScript);
	if (!TestEqual(TEXT("ControlSys initial ParticleUpdate module count is 4"), ControlInitMods.Num(), 4)) return false;
	TArray<FGuid> ControlPhysicsGuids;
	for (int32 i = 0; i < 4; ++i)
	{
		if (!TestEqual(*FString::Printf(TEXT("ControlSys initial module %d matches %s"), i, ExpectedPhysics4[i]),
				GetModuleScriptPath(*ControlInitMods[i]), FString(ExpectedPhysics4[i])))
		{
			return false;
		}
		if (!TestNotNull(*FString::Printf(TEXT("ControlSys initial module %d valid"), i), ControlInitMods[i]) ||
			!TestTrue(*FString::Printf(TEXT("ControlSys initial module %d GUID valid"), i), ControlInitMods[i]->NodeGuid.IsValid()) ||
			!TestTrue(*FString::Printf(TEXT("ControlSys initial module %d is enabled"), i), ControlInitMods[i]->IsNodeEnabled()))
		{
			return false;
		}
		ControlPhysicsGuids.Add(ControlInitMods[i]->NodeGuid);
	}

	// === 3. LOCAL VALIDATION HELPERS ===
	auto ValidateIntegralEnumValue = [](FAutomationTestBase& TestRef, double ValueNum, int64& OutIntegralVal, const TCHAR* ContextLabel) -> bool
	{
		if (!FMath::IsFinite(ValueNum))
		{
			TestRef.AddError(FString::Printf(TEXT("%s: Value is non-finite (%f)."), ContextLabel, ValueNum));
			return false;
		}
		const double Rounded = FMath::RoundToDouble(ValueNum);
		if (!FMath::IsNearlyEqual(ValueNum, Rounded, 1e-6))
		{
			TestRef.AddError(FString::Printf(TEXT("%s: Value is not integral (%f)."), ContextLabel, ValueNum));
			return false;
		}
		if (Rounded < static_cast<double>(TNumericLimits<int32>::Min()) || Rounded > static_cast<double>(TNumericLimits<int32>::Max()))
		{
			TestRef.AddError(FString::Printf(TEXT("%s: Value is out of signed int32 range (%f)."), ContextLabel, ValueNum));
			return false;
		}
		OutIntegralVal = static_cast<int64>(Rounded);
		return true;
	};

	auto ValidateEnumReadback = [&](const FInspectedInput& EnumInput, const TCHAR* ExpectedCanonicalOrDisplay, const TCHAR* ContextLabel) -> bool
	{
		if (!TestEqual(*FString::Printf(TEXT("%s: write_type is enum"), ContextLabel), EnumInput.WriteType, FString(TEXT("enum"))))
		{
			return false;
		}
		const TSharedPtr<FJsonObject>* ValObj = nullptr;
		if (!TestTrue(*FString::Printf(TEXT("%s: Value is object"), ContextLabel), EnumInput.Value.IsValid() && EnumInput.Value->TryGetObject(ValObj) && ValObj != nullptr))
		{
			return false;
		}
		FString ReadName, ReadDisplay;
		double ReadNum = -1.0;
		(*ValObj)->TryGetStringField(TEXT("name"), ReadName);
		(*ValObj)->TryGetStringField(TEXT("display_name"), ReadDisplay);
		if (!(*ValObj)->TryGetNumberField(TEXT("value"), ReadNum))
		{
			AddError(FString::Printf(TEXT("%s: value field missing or not numeric"), ContextLabel));
			return false;
		}
		int64 IntegralVal = 0;
		if (!ValidateIntegralEnumValue(*this, ReadNum, IntegralVal, ContextLabel))
		{
			return false;
		}

		bool bFoundInChoices = false;
		for (const FInspectedChoice& Choice : EnumInput.EnumChoices)
		{
			if (Choice.Value == IntegralVal)
			{
				if (Choice.Name.Equals(ExpectedCanonicalOrDisplay, ESearchCase::IgnoreCase) ||
					Choice.DisplayName.Equals(ExpectedCanonicalOrDisplay, ESearchCase::IgnoreCase))
				{
					bFoundInChoices = true;
					break;
				}
			}
		}
		if (!TestTrue(*FString::Printf(TEXT("%s: enum choice found in EnumChoices matching %s"), ContextLabel, ExpectedCanonicalOrDisplay), bFoundInChoices))
		{
			return false;
		}

		if (!TestFalse(*FString::Printf(TEXT("%s: EnumPath is non-empty"), ContextLabel), EnumInput.EnumPath.IsEmpty()))
		{
			return false;
		}
		UEnum* ResolvedEnum = FindFirstObjectSafe<UEnum>(*EnumInput.EnumPath);
		if (!TestNotNull(*FString::Printf(TEXT("%s: Resolved UEnum from EnumPath (%s) is valid"), ContextLabel, *EnumInput.EnumPath), ResolvedEnum))
		{
			return false;
		}
		const FString CanonicalEnumString = ResolvedEnum->GetNameStringByValue(IntegralVal);
		const FText DisplayText = ResolvedEnum->GetDisplayNameTextByValue(IntegralVal);
		const FString CanonicalDisplayString = DisplayText.ToString();
		const bool bMatchCanonical = ReadName.Equals(CanonicalEnumString, ESearchCase::IgnoreCase) ||
			ReadDisplay.Equals(CanonicalDisplayString, ESearchCase::IgnoreCase);
		if (!TestTrue(*FString::Printf(TEXT("%s: Readback name/display matches UEnum reflection"), ContextLabel), bMatchCanonical))
		{
			return false;
		}

		const bool bMatchesExpected = ReadName.Equals(ExpectedCanonicalOrDisplay, ESearchCase::IgnoreCase) ||
			ReadDisplay.Equals(ExpectedCanonicalOrDisplay, ESearchCase::IgnoreCase);
		return TestTrue(*FString::Printf(TEXT("%s: Readback name/display strictly matches expected (%s)"), ContextLabel, ExpectedCanonicalOrDisplay), bMatchesExpected);
	};

	auto VerifyFreshGpuEmitterState = [](FAutomationTestBase& TestRef, UNiagaraSystem* TargetSys, const FGuid& ExpectedEmitterGuid, const TCHAR* ContextLabel) -> bool
	{
		if (!TestRef.TestNotNull(*FString::Printf(TEXT("%s: TargetSys valid"), ContextLabel), TargetSys))
		{
			return false;
		}
		if (!TestRef.TestFalse(*FString::Printf(TEXT("%s: No outstanding GPU compilation requests"), ContextLabel), TargetSys->HasOutstandingCompilationRequests(/*bIncludingGPUShaders=*/true)) ||
			!TestRef.TestTrue(*FString::Printf(TEXT("%s: System IsReadyToRun"), ContextLabel), TargetSys->IsReadyToRun()))
		{
			return false;
		}
		if (!TestRef.TestEqual(*FString::Printf(TEXT("%s: Emitter handle count is exactly 1"), ContextLabel), TargetSys->GetEmitterHandles().Num(), 1))
		{
			return false;
		}
		const FGuid CurrentEmitterGuid = TargetSys->GetEmitterHandles()[0].GetId();
		if (!TestRef.TestTrue(*FString::Printf(TEXT("%s: Emitter handle GUID valid"), ContextLabel), CurrentEmitterGuid.IsValid()) ||
			!TestRef.TestEqual(*FString::Printf(TEXT("%s: Emitter handle GUID matches expected"), ContextLabel), CurrentEmitterGuid, ExpectedEmitterGuid))
		{
			return false;
		}
		const FVersionedNiagaraEmitterData* EmitterData = TargetSys->GetEmitterHandles()[0].GetEmitterData();
		if (!TestRef.TestNotNull(*FString::Printf(TEXT("%s: EmitterData nonnull"), ContextLabel), EmitterData) ||
			!TestRef.TestEqual(*FString::Printf(TEXT("%s: SimTarget is GPUComputeSim"), ContextLabel), EmitterData->SimTarget, ENiagaraSimTarget::GPUComputeSim))
		{
			return false;
		}
		const UNiagaraScript* GpuScript = EmitterData->GetGPUComputeScript();
		if (!TestRef.TestNotNull(*FString::Printf(TEXT("%s: GPU compute script valid"), ContextLabel), GpuScript) ||
			!TestRef.TestTrue(*FString::Printf(TEXT("%s: GPU compute script CanBeRunOnGpu"), ContextLabel), GpuScript->CanBeRunOnGpu()) ||
			!TestRef.TestEqual(*FString::Printf(TEXT("%s: GPU compute script status is NCS_UpToDate"), ContextLabel), GpuScript->GetLastCompileStatus(), ENiagaraScriptCompileStatus::NCS_UpToDate) ||
			!TestRef.TestTrue(*FString::Printf(TEXT("%s: GPU compute script IsReadyToRun GPUComputeSim"), ContextLabel), GpuScript->IsReadyToRun(ENiagaraSimTarget::GPUComputeSim)))
		{
			return false;
		}
		return true;
	};

	auto VerifyStackOrderAndGuids = [&](UNiagaraSystem* TargetSys,
		const TCHAR* ExpectedOrderLabel,
		const TArray<FGuid>& ExpectedPhysicsGuids,
		const FGuid& ExpectedColorGuid,
		const FGuid& ExpectedScaleColorGuid,
		const TCHAR* ContextLabel) -> bool
	{
		if (!TestNotNull(*FString::Printf(TEXT("%s: TargetSys valid"), ContextLabel), TargetSys))
		{
			return false;
		}
		TArray<UNiagaraNodeFunctionCall*> StageMods = FNativeChainFixture::ReadStageModulesForSystem(
			TargetSys, EmitterInstanceName, ENiagaraScriptUsage::ParticleUpdateScript);
		if (!TestEqual(*FString::Printf(TEXT("%s: module count is 6"), ContextLabel), StageMods.Num(), 6))
		{
			return false;
		}
		if (!TestTrue(*FString::Printf(TEXT("%s: Color and ScaleColor GUIDs distinct"), ContextLabel), ExpectedColorGuid != ExpectedScaleColorGuid))
		{
			return false;
		}
		for (int32 i = 0; i < 6; ++i)
		{
			if (!TestNotNull(*FString::Printf(TEXT("%s: module %d non-null"), ContextLabel, i), StageMods[i]) ||
				!TestTrue(*FString::Printf(TEXT("%s: module %d GUID valid"), ContextLabel, i), StageMods[i]->NodeGuid.IsValid()) ||
				!TestTrue(*FString::Printf(TEXT("%s: module %d is enabled"), ContextLabel, i), StageMods[i]->IsNodeEnabled()))
			{
				return false;
			}
		}
		for (int32 i = 0; i < 4; ++i)
		{
			if (!TestEqual(*FString::Printf(TEXT("%s: physics module %d script path matches"), ContextLabel, i),
					GetModuleScriptPath(*StageMods[i]), FString(ExpectedPhysics4[i])) ||
				!TestEqual(*FString::Printf(TEXT("%s: physics module %d GUID preserved"), ContextLabel, i),
					StageMods[i]->NodeGuid, ExpectedPhysicsGuids[i]))
			{
				return false;
			}
		}
		if (FCString::Strcmp(ExpectedOrderLabel, TEXT("OrderA")) == 0)
		{
			if (!TestEqual(*FString::Printf(TEXT("%s: module 4 is Color"), ContextLabel),
					GetModuleScriptPath(*StageMods[4]), FString(ModuleColor)) ||
				!TestEqual(*FString::Printf(TEXT("%s: module 5 is ScaleColor"), ContextLabel),
					GetModuleScriptPath(*StageMods[5]), FString(ModuleScaleColor)) ||
				!TestEqual(*FString::Printf(TEXT("%s: module 4 GUID matches Color"), ContextLabel),
					StageMods[4]->NodeGuid, ExpectedColorGuid) ||
				!TestEqual(*FString::Printf(TEXT("%s: module 5 GUID matches ScaleColor"), ContextLabel),
					StageMods[5]->NodeGuid, ExpectedScaleColorGuid))
			{
				return false;
			}
		}
		else
		{
			if (!TestEqual(*FString::Printf(TEXT("%s: module 4 is ScaleColor"), ContextLabel),
					GetModuleScriptPath(*StageMods[4]), FString(ModuleScaleColor)) ||
				!TestEqual(*FString::Printf(TEXT("%s: module 5 is Color"), ContextLabel),
					GetModuleScriptPath(*StageMods[5]), FString(ModuleColor)) ||
				!TestEqual(*FString::Printf(TEXT("%s: module 4 GUID matches ScaleColor"), ContextLabel),
					StageMods[4]->NodeGuid, ExpectedScaleColorGuid) ||
				!TestEqual(*FString::Printf(TEXT("%s: module 5 GUID matches Color"), ContextLabel),
					StageMods[5]->NodeGuid, ExpectedColorGuid))
			{
				return false;
			}
		}
		return true;
	};

	auto VerifySystemParameters = [&](UNiagaraSystem* TargetSys,
		const FString& SysPath,
		const FString& ColorModName,
		const FString& ScaleColorModName,
		const TCHAR* ContextLabel) -> bool
	{
		FVFXForgeNiagaraInspection::FModuleInputQuery Query;
		Query.AssetPath = SysPath;
		Query.EmitterName = EmitterInstanceName;
		Query.MaxModules = 64;
		Query.MaxInputsPerModule = 128;
		TSharedPtr<FJsonObject> Inspection;
		if (!TestTrue(*FString::Printf(TEXT("%s: ReadModuleInputs succeeds"), ContextLabel),
				FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Inspection)) || !Inspection.IsValid())
		{
			return false;
		}

		// 1. InitializeParticle: Lifetime Mode (enum Direct Set, static_switch_pin)
		FInspectedInput LtModeInput;
		if (!TestTrue(*FString::Printf(TEXT("%s: Lifetime Mode input found"), ContextLabel),
				FindModuleInput(Inspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime Mode"), LtModeInput)) ||
			!TestEqual(*FString::Printf(TEXT("%s: Lifetime Mode source is static_switch_pin"), ContextLabel), LtModeInput.Source, FString(TEXT("static_switch_pin"))) ||
			!ValidateEnumReadback(LtModeInput, TEXT("Direct Set"), *FString::Printf(TEXT("%s Lifetime Mode"), ContextLabel)))
		{
			return false;
		}

		// 2. InitializeParticle: Color Mode (enum Direct Set, static_switch_pin)
		FInspectedInput ColorModeInput;
		if (!TestTrue(*FString::Printf(TEXT("%s: Color Mode input found"), ContextLabel),
				FindModuleInput(Inspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Color Mode"), ColorModeInput)) ||
			!TestEqual(*FString::Printf(TEXT("%s: Color Mode source is static_switch_pin"), ContextLabel), ColorModeInput.Source, FString(TEXT("static_switch_pin"))) ||
			!ValidateEnumReadback(ColorModeInput, TEXT("Direct Set"), *FString::Printf(TEXT("%s Color Mode"), ContextLabel)))
		{
			return false;
		}

		// 3. InitializeParticle: Lifetime (float 5.0, rapid_iteration)
		FInspectedInput LifetimeInput;
		double LtVal = 0.0;
		if (!TestTrue(*FString::Printf(TEXT("%s: InitializeParticle Lifetime input found"), ContextLabel),
				FindModuleInput(Inspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime"), LifetimeInput)) ||
			!TestEqual(*FString::Printf(TEXT("%s: Lifetime write_type is float"), ContextLabel), LifetimeInput.WriteType, FString(TEXT("float"))) ||
			!TestEqual(*FString::Printf(TEXT("%s: Lifetime source is rapid_iteration"), ContextLabel), LifetimeInput.Source, FString(TEXT("rapid_iteration"))) ||
			!TestTrue(*FString::Printf(TEXT("%s: Lifetime value is 5.0"), ContextLabel),
				LifetimeInput.Value.IsValid() && LifetimeInput.Value->TryGetNumber(LtVal) && FMath::IsNearlyEqual(LtVal, 5.0, 1e-4)))
		{
			return false;
		}

		// 4. InitializeParticle: Color (color (0.5, 0.75, 1.0, 1.0), rapid_iteration)
		FInspectedInput InitColorInput;
		const TSharedPtr<FJsonObject>* InitColValObj = nullptr;
		double ICr=0, ICg=0, ICb=0, ICa=0;
		if (!TestTrue(*FString::Printf(TEXT("%s: InitializeParticle Color input found"), ContextLabel),
				FindModuleInput(Inspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Color"), InitColorInput)) ||
			!TestEqual(*FString::Printf(TEXT("%s: Initialize Color write_type is color"), ContextLabel), InitColorInput.WriteType, FString(TEXT("color"))) ||
			!TestEqual(*FString::Printf(TEXT("%s: Initialize Color source is rapid_iteration"), ContextLabel), InitColorInput.Source, FString(TEXT("rapid_iteration"))) ||
			!TestTrue(*FString::Printf(TEXT("%s: Initialize Color has object"), ContextLabel),
				InitColorInput.Value.IsValid() && InitColorInput.Value->TryGetObject(InitColValObj) && InitColValObj != nullptr) ||
			!TestTrue(*FString::Printf(TEXT("%s: Initialize Color r=0.5"), ContextLabel), (*InitColValObj)->TryGetNumberField(TEXT("r"), ICr) && FMath::IsNearlyEqual(ICr, 0.5, 1e-4)) ||
			!TestTrue(*FString::Printf(TEXT("%s: Initialize Color g=0.75"), ContextLabel), (*InitColValObj)->TryGetNumberField(TEXT("g"), ICg) && FMath::IsNearlyEqual(ICg, 0.75, 1e-4)) ||
			!TestTrue(*FString::Printf(TEXT("%s: Initialize Color b=1.0"), ContextLabel), (*InitColValObj)->TryGetNumberField(TEXT("b"), ICb) && FMath::IsNearlyEqual(ICb, 1.0, 1e-4)) ||
			!TestTrue(*FString::Printf(TEXT("%s: Initialize Color a=1.0"), ContextLabel), (*InitColValObj)->TryGetNumberField(TEXT("a"), ICa) && FMath::IsNearlyEqual(ICa, 1.0, 1e-4)))
		{
			return false;
		}

		// 5. Update Color module: Color (color (1.0, 0.2, 0.1, 1.0), rapid_iteration)
		FInspectedInput UpdateColInput;
		const TSharedPtr<FJsonObject>* UpColValObj = nullptr;
		double UCr=0, UCg=0, UCb=0, UCa=0;
		if (!TestTrue(*FString::Printf(TEXT("%s: Update Color input found"), ContextLabel),
				FindModuleInput(Inspection, EmitterInstanceName, TEXT("ParticleUpdate"), ColorModName, TEXT("Color"), UpdateColInput)) ||
			!TestEqual(*FString::Printf(TEXT("%s: Update Color write_type is color"), ContextLabel), UpdateColInput.WriteType, FString(TEXT("color"))) ||
			!TestEqual(*FString::Printf(TEXT("%s: Update Color source is rapid_iteration"), ContextLabel), UpdateColInput.Source, FString(TEXT("rapid_iteration"))) ||
			!TestTrue(*FString::Printf(TEXT("%s: Update Color has object"), ContextLabel),
				UpdateColInput.Value.IsValid() && UpdateColInput.Value->TryGetObject(UpColValObj) && UpColValObj != nullptr) ||
			!TestTrue(*FString::Printf(TEXT("%s: Update Color r=1.0"), ContextLabel), (*UpColValObj)->TryGetNumberField(TEXT("r"), UCr) && FMath::IsNearlyEqual(UCr, 1.0, 1e-4)) ||
			!TestTrue(*FString::Printf(TEXT("%s: Update Color g=0.2"), ContextLabel), (*UpColValObj)->TryGetNumberField(TEXT("g"), UCg) && FMath::IsNearlyEqual(UCg, 0.2, 1e-4)) ||
			!TestTrue(*FString::Printf(TEXT("%s: Update Color b=0.1"), ContextLabel), (*UpColValObj)->TryGetNumberField(TEXT("b"), UCb) && FMath::IsNearlyEqual(UCb, 0.1, 1e-4)) ||
			!TestTrue(*FString::Printf(TEXT("%s: Update Color a=1.0"), ContextLabel), (*UpColValObj)->TryGetNumberField(TEXT("a"), UCa) && FMath::IsNearlyEqual(UCa, 1.0, 1e-4)))
		{
			return false;
		}

		// 6. Update ScaleColor module: Scale RGB (vec3 (0.5, 0.5, 0.5), rapid_iteration)
		FInspectedInput ScaleRgbInput;
		const TSharedPtr<FJsonObject>* ScaleValObj = nullptr;
		double Sx=0, Sy=0, Sz=0;
		if (!TestTrue(*FString::Printf(TEXT("%s: Scale RGB input found"), ContextLabel),
				FindModuleInput(Inspection, EmitterInstanceName, TEXT("ParticleUpdate"), ScaleColorModName, TEXT("Scale RGB"), ScaleRgbInput)) ||
			!TestEqual(*FString::Printf(TEXT("%s: Scale RGB write_type is vec3"), ContextLabel), ScaleRgbInput.WriteType, FString(TEXT("vec3"))) ||
			!TestEqual(*FString::Printf(TEXT("%s: Scale RGB source is rapid_iteration"), ContextLabel), ScaleRgbInput.Source, FString(TEXT("rapid_iteration"))) ||
			!TestTrue(*FString::Printf(TEXT("%s: Scale RGB has object"), ContextLabel),
				ScaleRgbInput.Value.IsValid() && ScaleRgbInput.Value->TryGetObject(ScaleValObj) && ScaleValObj != nullptr) ||
			!TestTrue(*FString::Printf(TEXT("%s: Scale RGB x=0.5"), ContextLabel), (*ScaleValObj)->TryGetNumberField(TEXT("x"), Sx) && FMath::IsNearlyEqual(Sx, 0.5, 1e-4)) ||
			!TestTrue(*FString::Printf(TEXT("%s: Scale RGB y=0.5"), ContextLabel), (*ScaleValObj)->TryGetNumberField(TEXT("y"), Sy) && FMath::IsNearlyEqual(Sy, 0.5, 1e-4)) ||
			!TestTrue(*FString::Printf(TEXT("%s: Scale RGB z=0.5"), ContextLabel), (*ScaleValObj)->TryGetNumberField(TEXT("z"), Sz) && FMath::IsNearlyEqual(Sz, 0.5, 1e-4)))
		{
			return false;
		}

		return true;
	};

	// === 4. PREPARE ActiveSys (ORDER A: Color at 4, ScaleColor at 5) ===
	FVFXForgeNiagaraInspection::FModuleInputQuery ActiveQuery;
	ActiveQuery.AssetPath = ActiveSysPath;
	ActiveQuery.EmitterName = EmitterInstanceName;
	ActiveQuery.MaxModules = 64;
	ActiveQuery.MaxInputsPerModule = 128;
	TSharedPtr<FJsonObject> ActiveInitialInspection;
	if (!TestTrue(TEXT("ActiveSys initial inspection succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(ActiveQuery, ActiveInitialInspection)))
	{
		return false;
	}

	FInspectedInput InCheck;
	FString AuthorErr;

	// Lifetime Mode: Direct Set
	if (!TestTrue(TEXT("ActiveSys initial inspection has Lifetime Mode input"),
			FindModuleInput(ActiveInitialInspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime Mode"), InCheck)))
	{
		return false;
	}
	if (!TestFalse(TEXT("ActiveSys Lifetime Mode EnumPath is non-empty"), InCheck.EnumPath.IsEmpty())) return false;
	UEnum* ActiveLtModeEnum = FindFirstObjectSafe<UEnum>(*InCheck.EnumPath);
	if (!TestNotNull(TEXT("ActiveSys Lifetime Mode resolved UEnum is valid"), ActiveLtModeEnum)) return false;
	if (!TestTrue(TEXT("ActiveSys Author Lifetime Mode Direct Set succeeds"),
			AuthorModuleInput(ActiveSysPath, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), InCheck.Name, TEXT("enum"), MakeShared<FJsonValueString>(TEXT("Direct Set")), AuthorErr)))
	{
		return false;
	}

	// Color Mode: Direct Set
	if (!TestTrue(TEXT("ActiveSys initial inspection has Color Mode input"),
			FindModuleInput(ActiveInitialInspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Color Mode"), InCheck)))
	{
		return false;
	}
	if (!TestFalse(TEXT("ActiveSys Color Mode EnumPath is non-empty"), InCheck.EnumPath.IsEmpty())) return false;
	UEnum* ActiveColorModeEnum = FindFirstObjectSafe<UEnum>(*InCheck.EnumPath);
	if (!TestNotNull(TEXT("ActiveSys Color Mode resolved UEnum is valid"), ActiveColorModeEnum)) return false;
	if (!TestTrue(TEXT("ActiveSys Author Color Mode Direct Set succeeds"),
			AuthorModuleInput(ActiveSysPath, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), InCheck.Name, TEXT("enum"), MakeShared<FJsonValueString>(TEXT("Direct Set")), AuthorErr)))
	{
		return false;
	}

	// Post-mode inspection for Lifetime and Color values
	TSharedPtr<FJsonObject> ActivePostModeInspection;
	if (!TestTrue(TEXT("ActiveSys post-mode inspection succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(ActiveQuery, ActivePostModeInspection)))
	{
		return false;
	}
	if (!TestTrue(TEXT("ActiveSys InitializeParticle Lifetime input found"),
			FindModuleInput(ActivePostModeInspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime"), InCheck))
		|| !TestTrue(TEXT("ActiveSys Author InitializeParticle Lifetime 5.0 succeeds"),
			AuthorModuleInput(ActiveSysPath, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), InCheck.Name, TEXT("float"), MakeShared<FJsonValueNumber>(5.0), AuthorErr)))
	{
		return false;
	}
	if (!TestTrue(TEXT("ActiveSys InitializeParticle Color input found"),
			FindModuleInput(ActivePostModeInspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Color"), InCheck)))
	{
		return false;
	}
	TSharedRef<FJsonObject> InitColObj = MakeShared<FJsonObject>();
	InitColObj->SetNumberField(TEXT("r"), 0.5);
	InitColObj->SetNumberField(TEXT("g"), 0.75);
	InitColObj->SetNumberField(TEXT("b"), 1.0);
	InitColObj->SetNumberField(TEXT("a"), 1.0);
	if (!TestTrue(TEXT("ActiveSys Author InitializeParticle Color (0.5, 0.75, 1.0, 1.0) succeeds"),
		AuthorModuleInput(ActiveSysPath, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), InCheck.Name, TEXT("color"), MakeShared<FJsonValueObject>(InitColObj), AuthorErr)))
	{
		return false;
	}

	// Add Color at index 4
	TSharedRef<FJsonObject> AddColReq = MakeShared<FJsonObject>();
	AddColReq->SetStringField(TEXT("asset_path"), ActiveSysPath);
	AddColReq->SetStringField(TEXT("emitter_name"), EmitterInstanceName);
	AddColReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	AddColReq->SetNumberField(TEXT("target_index"), 4);
	AddColReq->SetStringField(TEXT("module_script_path"), ModuleColor);
	AddColReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> AddColRes;
	if (!TestTrue(TEXT("ActiveSys AddModule Color at index 4 succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddColReq, AddColRes))
		|| !TestTrue(TEXT("ActiveSys AddModule Color reports success"), Succeeded(AddColRes)))
	{
		return false;
	}
	FString ActiveColModName;
	if (!TestTrue(TEXT("AddColRes has module_name"), AddColRes->TryGetStringField(TEXT("module_name"), ActiveColModName))) return false;

	// Add ScaleColor at index 5
	TSharedRef<FJsonObject> AddScColReq = MakeShared<FJsonObject>();
	AddScColReq->SetStringField(TEXT("asset_path"), ActiveSysPath);
	AddScColReq->SetStringField(TEXT("emitter_name"), EmitterInstanceName);
	AddScColReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	AddScColReq->SetNumberField(TEXT("target_index"), 5);
	AddScColReq->SetStringField(TEXT("module_script_path"), ModuleScaleColor);
	AddScColReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> AddScColRes;
	if (!TestTrue(TEXT("ActiveSys AddModule ScaleColor at index 5 succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddScColReq, AddScColRes))
		|| !TestTrue(TEXT("ActiveSys AddModule ScaleColor reports success"), Succeeded(AddScColRes)))
	{
		return false;
	}
	FString ActiveScColModName;
	if (!TestTrue(TEXT("AddScColRes has module_name"), AddScColRes->TryGetStringField(TEXT("module_name"), ActiveScColModName))) return false;

	// Author inputs for Color (1, 0.2, 0.1, 1) and ScaleColor (0.5, 0.5, 0.5) on ActiveSys
	TSharedPtr<FJsonObject> ActivePostAddInspection;
	if (!TestTrue(TEXT("ActiveSys post-add inspection succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(ActiveQuery, ActivePostAddInspection)))
	{
		return false;
	}

	if (!TestTrue(TEXT("ActiveSys Color input found on Color module"),
			FindModuleInput(ActivePostAddInspection, EmitterInstanceName, TEXT("ParticleUpdate"), ActiveColModName, TEXT("Color"), InCheck)))
	{
		return false;
	}
	TSharedRef<FJsonObject> UpdateColObj = MakeShared<FJsonObject>();
	UpdateColObj->SetNumberField(TEXT("r"), 1.0);
	UpdateColObj->SetNumberField(TEXT("g"), 0.2);
	UpdateColObj->SetNumberField(TEXT("b"), 0.1);
	UpdateColObj->SetNumberField(TEXT("a"), 1.0);
	if (!TestTrue(TEXT("ActiveSys Author Color (1, 0.2, 0.1, 1) succeeds"),
		AuthorModuleInput(ActiveSysPath, EmitterInstanceName, TEXT("ParticleUpdate"), ActiveColModName, InCheck.Name, TEXT("color"), MakeShared<FJsonValueObject>(UpdateColObj), AuthorErr)))
	{
		return false;
	}

	if (!TestTrue(TEXT("ActiveSys Scale RGB input found on ScaleColor module"),
			FindModuleInput(ActivePostAddInspection, EmitterInstanceName, TEXT("ParticleUpdate"), ActiveScColModName, TEXT("Scale RGB"), InCheck)))
	{
		return false;
	}
	TSharedRef<FJsonObject> ScaleRgbObj = MakeShared<FJsonObject>();
	ScaleRgbObj->SetNumberField(TEXT("x"), 0.5);
	ScaleRgbObj->SetNumberField(TEXT("y"), 0.5);
	ScaleRgbObj->SetNumberField(TEXT("z"), 0.5);
	if (!TestTrue(TEXT("ActiveSys Author Scale RGB (0.5, 0.5, 0.5) succeeds"),
		AuthorModuleInput(ActiveSysPath, EmitterInstanceName, TEXT("ParticleUpdate"), ActiveScColModName, InCheck.Name, TEXT("vec3"), MakeShared<FJsonValueObject>(ScaleRgbObj), AuthorErr)))
	{
		return false;
	}
	// Inspect ScaleColor default/linked pin contract for 'Color Value To Scale'
	FInspectedInput ExtractorColCheck;
	const bool bExtractorExposedColorVal = FindModuleInput(ActivePostAddInspection, EmitterInstanceName, TEXT("ParticleUpdate"), ActiveScColModName, TEXT("Color Value To Scale"), ExtractorColCheck);

	AddInfo(FString::Printf(TEXT("ScaleColor Contract: Input 'Color Value To Scale' exposed=%s (Source=%s). Graph pin link source is unavailable on function call node -> INTERNAL BINDING UNVERIFIED (runtime order response established by fixed expected colors and independent control)."),
		bExtractorExposedColorVal ? TEXT("true") : TEXT("false"),
		bExtractorExposedColorVal ? *ExtractorColCheck.Source : TEXT("none")));

	TArray<UNiagaraNodeFunctionCall*> ActivePreFlushModules = FNativeChainFixture::ReadStageModulesForSystem(ActiveSys, EmitterInstanceName, ENiagaraScriptUsage::ParticleUpdateScript);
	if (!TestEqual(TEXT("ActiveSys pre-flush ParticleUpdate module count is 6"), ActivePreFlushModules.Num(), 6)) return false;
	const FGuid ActiveColorNodeGuid = ActivePreFlushModules[4]->NodeGuid;
	const FGuid ActiveScaleColorNodeGuid = ActivePreFlushModules[5]->NodeGuid;
	if (!VerifyStackOrderAndGuids(ActiveSys, TEXT("OrderA"), ActivePhysicsGuids, ActiveColorNodeGuid, ActiveScaleColorNodeGuid, TEXT("ActiveSys Baseline Pre-Flush")))
	{
		return false;
	}

	// Standard load-flush and GPU shader compile for ActiveSys baseline
	{
		FNiagaraSystemUpdateContext UpdateCtx(ActiveSys, true);
	}
	ActiveSys->EnsureFullyLoaded();
	ActiveSys->WaitForCompilationComplete(/*bIncludingGPUShaders=*/true, /*bShowProgress=*/false);
	if (!TestFalse(TEXT("ActiveSys pre-sim no outstanding compile requests"), ActiveSys->HasOutstandingCompilationRequests(true))
		|| !TestTrue(TEXT("ActiveSys pre-sim IsReadyToRun returns true"), ActiveSys->IsReadyToRun()))
	{
		return false;
	}

	if (!VerifyStackOrderAndGuids(ActiveSys, TEXT("OrderA"), ActivePhysicsGuids, ActiveColorNodeGuid, ActiveScaleColorNodeGuid, TEXT("ActiveSys Baseline Post-Flush")) ||
		!VerifySystemParameters(ActiveSys, ActiveSysPath, ActiveColModName, ActiveScColModName, TEXT("ActiveSys Baseline Post-Flush Pre-Capture")))
	{
		return false;
	}

	// === 5. PREPARE ControlSys (ORDER B DIRECTLY: ScaleColor at 4, Color at 5) ===
	FVFXForgeNiagaraInspection::FModuleInputQuery ControlQuery;
	ControlQuery.AssetPath = ControlSysPath;
	ControlQuery.EmitterName = EmitterInstanceName;
	ControlQuery.MaxModules = 64;
	ControlQuery.MaxInputsPerModule = 128;
	TSharedPtr<FJsonObject> ControlInitialInspection;
	if (!TestTrue(TEXT("ControlSys initial inspection succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(ControlQuery, ControlInitialInspection)))
	{
		return false;
	}

	// Lifetime Mode: Direct Set
	if (!TestTrue(TEXT("ControlSys initial inspection has Lifetime Mode input"),
			FindModuleInput(ControlInitialInspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime Mode"), InCheck)))
	{
		return false;
	}
	if (!TestFalse(TEXT("ControlSys Lifetime Mode EnumPath is non-empty"), InCheck.EnumPath.IsEmpty())) return false;
	UEnum* ControlLtModeEnum = FindFirstObjectSafe<UEnum>(*InCheck.EnumPath);
	if (!TestNotNull(TEXT("ControlSys Lifetime Mode resolved UEnum is valid"), ControlLtModeEnum)) return false;
	if (!TestTrue(TEXT("ControlSys Author Lifetime Mode Direct Set succeeds"),
			AuthorModuleInput(ControlSysPath, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), InCheck.Name, TEXT("enum"), MakeShared<FJsonValueString>(TEXT("Direct Set")), AuthorErr)))
	{
		return false;
	}

	// Color Mode: Direct Set
	if (!TestTrue(TEXT("ControlSys initial inspection has Color Mode input"),
			FindModuleInput(ControlInitialInspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Color Mode"), InCheck)))
	{
		return false;
	}
	if (!TestFalse(TEXT("ControlSys Color Mode EnumPath is non-empty"), InCheck.EnumPath.IsEmpty())) return false;
	UEnum* ControlColorModeEnum = FindFirstObjectSafe<UEnum>(*InCheck.EnumPath);
	if (!TestNotNull(TEXT("ControlSys Color Mode resolved UEnum is valid"), ControlColorModeEnum)) return false;
	if (!TestTrue(TEXT("ControlSys Author Color Mode Direct Set succeeds"),
			AuthorModuleInput(ControlSysPath, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), InCheck.Name, TEXT("enum"), MakeShared<FJsonValueString>(TEXT("Direct Set")), AuthorErr)))
	{
		return false;
	}

	TSharedPtr<FJsonObject> ControlPostModeInspection;
	if (!TestTrue(TEXT("ControlSys post-mode inspection succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(ControlQuery, ControlPostModeInspection)))
	{
		return false;
	}
	if (!TestTrue(TEXT("ControlSys InitializeParticle Lifetime input found"),
			FindModuleInput(ControlPostModeInspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime"), InCheck))
		|| !TestTrue(TEXT("ControlSys Author InitializeParticle Lifetime 5.0 succeeds"),
			AuthorModuleInput(ControlSysPath, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), InCheck.Name, TEXT("float"), MakeShared<FJsonValueNumber>(5.0), AuthorErr)))
	{
		return false;
	}
	if (!TestTrue(TEXT("ControlSys InitializeParticle Color input found"),
			FindModuleInput(ControlPostModeInspection, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Color"), InCheck))
		|| !TestTrue(TEXT("ControlSys Author InitializeParticle Color (0.5, 0.75, 1.0, 1.0) succeeds"),
			AuthorModuleInput(ControlSysPath, EmitterInstanceName, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), InCheck.Name, TEXT("color"), MakeShared<FJsonValueObject>(InitColObj), AuthorErr)))
	{
		return false;
	}

	// Add ScaleColor at target_index 4 on ControlSys
	TSharedRef<FJsonObject> AddCtrlScReq = MakeShared<FJsonObject>();
	AddCtrlScReq->SetStringField(TEXT("asset_path"), ControlSysPath);
	AddCtrlScReq->SetStringField(TEXT("emitter_name"), EmitterInstanceName);
	AddCtrlScReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	AddCtrlScReq->SetNumberField(TEXT("target_index"), 4);
	AddCtrlScReq->SetStringField(TEXT("module_script_path"), ModuleScaleColor);
	AddCtrlScReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> AddCtrlScRes;
	if (!TestTrue(TEXT("ControlSys AddModule ScaleColor at index 4 succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddCtrlScReq, AddCtrlScRes))
		|| !TestTrue(TEXT("ControlSys AddModule ScaleColor reports success"), Succeeded(AddCtrlScRes)))
	{
		return false;
	}
	FString ControlScColModName;
	if (!TestTrue(TEXT("AddCtrlScRes has module_name"), AddCtrlScRes->TryGetStringField(TEXT("module_name"), ControlScColModName))) return false;

	// Add Color at target_index 5 on ControlSys
	TSharedRef<FJsonObject> AddCtrlColReq = MakeShared<FJsonObject>();
	AddCtrlColReq->SetStringField(TEXT("asset_path"), ControlSysPath);
	AddCtrlColReq->SetStringField(TEXT("emitter_name"), EmitterInstanceName);
	AddCtrlColReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	AddCtrlColReq->SetNumberField(TEXT("target_index"), 5);
	AddCtrlColReq->SetStringField(TEXT("module_script_path"), ModuleColor);
	AddCtrlColReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> AddCtrlColRes;
	if (!TestTrue(TEXT("ControlSys AddModule Color at index 5 succeeds"), FVFXForgeNiagaraStructureOperations::AddModule(AddCtrlColReq, AddCtrlColRes))
		|| !TestTrue(TEXT("ControlSys AddModule Color reports success"), Succeeded(AddCtrlColRes)))
	{
		return false;
	}
	FString ControlColModName;
	if (!TestTrue(TEXT("AddCtrlColRes has module_name"), AddCtrlColRes->TryGetStringField(TEXT("module_name"), ControlColModName))) return false;

	// Author parameters on ControlSys: Scale RGB (0.5, 0.5, 0.5) and Color (1, 0.2, 0.1, 1)
	TSharedPtr<FJsonObject> ControlPostAddInspection;
	if (!TestTrue(TEXT("ControlSys post-add inspection succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(ControlQuery, ControlPostAddInspection)))
	{
		return false;
	}
	if (!TestTrue(TEXT("ControlSys Scale RGB input found"),
			FindModuleInput(ControlPostAddInspection, EmitterInstanceName, TEXT("ParticleUpdate"), ControlScColModName, TEXT("Scale RGB"), InCheck))
		|| !TestTrue(TEXT("ControlSys Author Scale RGB (0.5, 0.5, 0.5) succeeds"),
			AuthorModuleInput(ControlSysPath, EmitterInstanceName, TEXT("ParticleUpdate"), ControlScColModName, InCheck.Name, TEXT("vec3"), MakeShared<FJsonValueObject>(ScaleRgbObj), AuthorErr)))
	{
		return false;
	}
	if (!TestTrue(TEXT("ControlSys Color input found"),
			FindModuleInput(ControlPostAddInspection, EmitterInstanceName, TEXT("ParticleUpdate"), ControlColModName, TEXT("Color"), InCheck))
		|| !TestTrue(TEXT("ControlSys Author Color (1, 0.2, 0.1, 1) succeeds"),
			AuthorModuleInput(ControlSysPath, EmitterInstanceName, TEXT("ParticleUpdate"), ControlColModName, InCheck.Name, TEXT("color"), MakeShared<FJsonValueObject>(UpdateColObj), AuthorErr)))
	{
		return false;
	}

	TArray<UNiagaraNodeFunctionCall*> ControlPreFlushModules = FNativeChainFixture::ReadStageModulesForSystem(ControlSys, EmitterInstanceName, ENiagaraScriptUsage::ParticleUpdateScript);
	if (!TestEqual(TEXT("ControlSys pre-flush module count is 6"), ControlPreFlushModules.Num(), 6)) return false;
	const FGuid ControlScaleColorNodeGuid = ControlPreFlushModules[4]->NodeGuid;
	const FGuid ControlColorNodeGuid = ControlPreFlushModules[5]->NodeGuid;
	if (!VerifyStackOrderAndGuids(ControlSys, TEXT("OrderB"), ControlPhysicsGuids, ControlColorNodeGuid, ControlScaleColorNodeGuid, TEXT("ControlSys Pre-Flush")))
	{
		return false;
	}

	// Flush and compile ControlSys
	{
		FNiagaraSystemUpdateContext UpdateCtx(ControlSys, true);
	}
	ControlSys->EnsureFullyLoaded();
	ControlSys->WaitForCompilationComplete(true, false);
	if (!TestFalse(TEXT("ControlSys no outstanding compile requests"), ControlSys->HasOutstandingCompilationRequests(true))
		|| !TestTrue(TEXT("ControlSys IsReadyToRun returns true"), ControlSys->IsReadyToRun()))
	{
		return false;
	}

	if (!VerifyStackOrderAndGuids(ControlSys, TEXT("OrderB"), ControlPhysicsGuids, ControlColorNodeGuid, ControlScaleColorNodeGuid, TEXT("ControlSys Post-Flush")) ||
		!VerifySystemParameters(ControlSys, ControlSysPath, ControlColModName, ControlScColModName, TEXT("ControlSys Post-Flush Pre-Capture")))
	{
		return false;
	}

	// === 6. CAPTURE SIMULATION 0: ControlSys (ORDER B) ON FRESH COMPONENT ===
	if (!VerifyFreshGpuEmitterState(*this, ControlSys, ControlEmitterGuid, TEXT("ControlSys Pre-Capture"))) return false;
	FGpuCaptureResult ControlRes;
	if (!SimulateAndCapture(*this, World, PreviewScene, Dispatch, ControlSys, EmitterInstanceName, TEXT("Control-OrderB"), ControlRes, /*bCaptureColor=*/true))
	{
		return false;
	}

	// === 7. CAPTURE SIMULATION 1: ActiveSys Phase 1 Baseline (ORDER A) ON FRESH COMPONENT ===
	if (!VerifyFreshGpuEmitterState(*this, ActiveSys, ActiveEmitterGuid, TEXT("ActiveSys Phase 1 Baseline Pre-Capture"))) return false;
	FGpuCaptureResult Phase1Res;
	if (!SimulateAndCapture(*this, World, PreviewScene, Dispatch, ActiveSys, EmitterInstanceName, TEXT("Active-Phase1-Baseline"), Phase1Res, /*bCaptureColor=*/true))
	{
		return false;
	}

	// === 8. PHASE 2: PUBLIC MoveModule (Color at 4 -> target_index 5) REORDERING ===
	// ZERO input re-authoring after baseline!
	if (!VerifyStackOrderAndGuids(ActiveSys, TEXT("OrderA"), ActivePhysicsGuids, ActiveColorNodeGuid, ActiveScaleColorNodeGuid, TEXT("Phase 2 Pre-Move")))
	{
		return false;
	}

	TSharedRef<FJsonObject> MoveReq = MakeShared<FJsonObject>();
	MoveReq->SetStringField(TEXT("asset_path"), ActiveSysPath);
	MoveReq->SetStringField(TEXT("emitter_name"), EmitterInstanceName);
	MoveReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	MoveReq->SetNumberField(TEXT("module_index"), 4);
	MoveReq->SetNumberField(TEXT("target_index"), 5);
	MoveReq->SetStringField(TEXT("expected_module_script_path"), ModuleColor);
	MoveReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> MoveRes;
	const bool bMoveCall = FVFXForgeNiagaraStructureOperations::MoveModule(MoveReq, MoveRes);
	if (!TestTrue(*FString::Printf(TEXT("Phase 2: MoveModule Color 4 -> 5 succeeds: %s"), *ErrorCode(MoveRes)), bMoveCall)
		|| !TestTrue(TEXT("Phase 2: MoveModule reports success"), Succeeded(MoveRes)))
	{
		return false;
	}
	TestTrue(TEXT("Phase 2: MoveModule reports value_changed true"), MoveRes->GetBoolField(TEXT("value_changed")));

	// Verify pre-flush stack reordered to Order B: [Physics 0..3, ScaleColor, Color]
	if (!VerifyStackOrderAndGuids(ActiveSys, TEXT("OrderB"), ActivePhysicsGuids, ActiveColorNodeGuid, ActiveScaleColorNodeGuid, TEXT("Phase 2 Post-Move Pre-Flush")))
	{
		return false;
	}

	// Standard post-move load-flush & GPU shader compile
	{
		FNiagaraSystemUpdateContext UpdateCtx(ActiveSys, true);
	}
	ActiveSys->EnsureFullyLoaded();
	ActiveSys->WaitForCompilationComplete(true, false);
	if (!TestFalse(TEXT("Phase 2 post-move no outstanding compile requests"), ActiveSys->HasOutstandingCompilationRequests(true))
		|| !TestTrue(TEXT("Phase 2 post-move IsReadyToRun returns true"), ActiveSys->IsReadyToRun()))
	{
		return false;
	}

	// Verify post-flush stack order, GUIDs, and fresh public parameter readback
	if (!VerifyStackOrderAndGuids(ActiveSys, TEXT("OrderB"), ActivePhysicsGuids, ActiveColorNodeGuid, ActiveScaleColorNodeGuid, TEXT("Phase 2 Post-Flush")) ||
		!VerifySystemParameters(ActiveSys, ActiveSysPath, ActiveColModName, ActiveScColModName, TEXT("Phase 2 Post-Move Pre-Capture")))
	{
		return false;
	}

	// Capture Simulation 2: Phase 2 Reordered (Order B) on fresh component
	if (!VerifyFreshGpuEmitterState(*this, ActiveSys, ActiveEmitterGuid, TEXT("ActiveSys Phase 2 Reordered Pre-Capture"))) return false;
	FGpuCaptureResult Phase2Res;
	if (!SimulateAndCapture(*this, World, PreviewScene, Dispatch, ActiveSys, EmitterInstanceName, TEXT("Active-Phase2-Reordered"), Phase2Res, /*bCaptureColor=*/true))
	{
		return false;
	}

	// === 9. PHASE 3: PUBLIC MoveModule (Color at 5 -> target_index 4) RESTORATION ===
	// ZERO input re-authoring!
	if (!VerifyStackOrderAndGuids(ActiveSys, TEXT("OrderB"), ActivePhysicsGuids, ActiveColorNodeGuid, ActiveScaleColorNodeGuid, TEXT("Phase 3 Pre-Move")))
	{
		return false;
	}

	TSharedRef<FJsonObject> RestoreReq = MakeShared<FJsonObject>();
	RestoreReq->SetStringField(TEXT("asset_path"), ActiveSysPath);
	RestoreReq->SetStringField(TEXT("emitter_name"), EmitterInstanceName);
	RestoreReq->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
	RestoreReq->SetNumberField(TEXT("module_index"), 5);
	RestoreReq->SetNumberField(TEXT("target_index"), 4);
	RestoreReq->SetStringField(TEXT("expected_module_script_path"), ModuleColor);
	RestoreReq->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> RestoreRes;
	const bool bRestoreCall = FVFXForgeNiagaraStructureOperations::MoveModule(RestoreReq, RestoreRes);
	if (!TestTrue(*FString::Printf(TEXT("Phase 3: MoveModule Color 5 -> 4 succeeds: %s"), *ErrorCode(RestoreRes)), bRestoreCall)
		|| !TestTrue(TEXT("Phase 3: MoveModule reports success"), Succeeded(RestoreRes)))
	{
		return false;
	}
	TestTrue(TEXT("Phase 3: MoveModule reports value_changed true"), RestoreRes->GetBoolField(TEXT("value_changed")));

	// Verify pre-flush stack restored to Order A: [Physics 0..3, Color, ScaleColor]
	if (!VerifyStackOrderAndGuids(ActiveSys, TEXT("OrderA"), ActivePhysicsGuids, ActiveColorNodeGuid, ActiveScaleColorNodeGuid, TEXT("Phase 3 Post-Move Pre-Flush")))
	{
		return false;
	}

	// Standard post-restore load-flush & GPU shader compile
	{
		FNiagaraSystemUpdateContext UpdateCtx(ActiveSys, true);
	}
	ActiveSys->EnsureFullyLoaded();
	ActiveSys->WaitForCompilationComplete(true, false);
	if (!TestFalse(TEXT("Phase 3 post-restore no outstanding compile requests"), ActiveSys->HasOutstandingCompilationRequests(true))
		|| !TestTrue(TEXT("Phase 3 post-restore IsReadyToRun returns true"), ActiveSys->IsReadyToRun()))
	{
		return false;
	}

	// Verify post-flush restored stack order, GUIDs, and fresh public parameter readback
	if (!VerifyStackOrderAndGuids(ActiveSys, TEXT("OrderA"), ActivePhysicsGuids, ActiveColorNodeGuid, ActiveScaleColorNodeGuid, TEXT("Phase 3 Post-Flush")) ||
		!VerifySystemParameters(ActiveSys, ActiveSysPath, ActiveColModName, ActiveScColModName, TEXT("Phase 3 Post-Restore Pre-Capture")))
	{
		return false;
	}

	// Capture Simulation 3: Phase 3 Restored (Order A) on fresh component
	if (!VerifyFreshGpuEmitterState(*this, ActiveSys, ActiveEmitterGuid, TEXT("ActiveSys Phase 3 Restored Pre-Capture"))) return false;
	FGpuCaptureResult Phase3Res;
	if (!SimulateAndCapture(*this, World, PreviewScene, Dispatch, ActiveSys, EmitterInstanceName, TEXT("Active-Phase3-Restored"), Phase3Res, /*bCaptureColor=*/true))
	{
		return false;
	}

	// === 10. RIGOROUS CROSS-PHASE ASSERTIONS ACROSS ALL 4 RUNS ===
	const int32 Count = Phase1Res.InstanceCount;
	if (!TestTrue(TEXT("Phase 1 GPU particle count > 0"), Count > 0) ||
		!TestEqual(TEXT("Control particle count matches Phase 1"), ControlRes.InstanceCount, Count) ||
		!TestEqual(TEXT("Phase 2 particle count matches Phase 1"), Phase2Res.InstanceCount, Count) ||
		!TestEqual(TEXT("Phase 3 particle count matches Phase 1"), Phase3Res.InstanceCount, Count))
	{
		AddError(FString::Printf(TEXT("Instance count mismatch across runs: P1=%d, Ctrl=%d, P2=%d, P3=%d"),
			Phase1Res.InstanceCount, ControlRes.InstanceCount, Phase2Res.InstanceCount, Phase3Res.InstanceCount));
		return false;
	}

	// Explicit Lifetime 5.0s (± 0.01s) on all 4 captures
	for (int32 i = 0; i < Count; ++i)
	{
		if (!TestTrue(*FString::Printf(TEXT("Control particle %d Lifetime == 5.0 (actual=%.4f)"), i, ControlRes.Lifetimes[i]), FMath::IsNearlyEqual(ControlRes.Lifetimes[i], 5.0f, 0.01f)) ||
			!TestTrue(*FString::Printf(TEXT("Phase 1 particle %d Lifetime == 5.0 (actual=%.4f)"), i, Phase1Res.Lifetimes[i]), FMath::IsNearlyEqual(Phase1Res.Lifetimes[i], 5.0f, 0.01f)) ||
			!TestTrue(*FString::Printf(TEXT("Phase 2 particle %d Lifetime == 5.0 (actual=%.4f)"), i, Phase2Res.Lifetimes[i]), FMath::IsNearlyEqual(Phase2Res.Lifetimes[i], 5.0f, 0.01f)) ||
			!TestTrue(*FString::Printf(TEXT("Phase 3 particle %d Lifetime == 5.0 (actual=%.4f)"), i, Phase3Res.Lifetimes[i]), FMath::IsNearlyEqual(Phase3Res.Lifetimes[i], 5.0f, 0.01f)))
		{
			return false;
		}
	}

	// Sorted Age distributions within 1e-3s comparability
	TArray<float> CtrlSortedAges = ControlRes.Ages;
	TArray<float> P1SortedAges = Phase1Res.Ages;
	TArray<float> P2SortedAges = Phase2Res.Ages;
	TArray<float> P3SortedAges = Phase3Res.Ages;
	CtrlSortedAges.Sort();
	P1SortedAges.Sort();
	P2SortedAges.Sort();
	P3SortedAges.Sort();

	float MaxP1AgeDelta = 0.0f;
	float MaxP2AgeDelta = 0.0f;
	float MaxP3AgeDelta = 0.0f;
	for (int32 i = 0; i < Count; ++i)
	{
		const float CtrlAge = CtrlSortedAges[i];
		const float P1Age = P1SortedAges[i];
		const float P2Age = P2SortedAges[i];
		const float P3Age = P3SortedAges[i];
		const float D1 = FMath::Abs(P1Age - CtrlAge);
		const float D2 = FMath::Abs(P2Age - CtrlAge);
		const float D3 = FMath::Abs(P3Age - CtrlAge);
		MaxP1AgeDelta = FMath::Max(MaxP1AgeDelta, D1);
		MaxP2AgeDelta = FMath::Max(MaxP2AgeDelta, D2);
		MaxP3AgeDelta = FMath::Max(MaxP3AgeDelta, D3);

		if (!TestTrue(*FString::Printf(TEXT("Sorted Age %d P1 vs Ctrl delta <= 1e-3s (diff=%.6f)"), i, D1), D1 <= 1e-3f) ||
			!TestTrue(*FString::Printf(TEXT("Sorted Age %d P2 vs Ctrl delta <= 1e-3s (diff=%.6f)"), i, D2), D2 <= 1e-3f) ||
			!TestTrue(*FString::Printf(TEXT("Sorted Age %d P3 vs Ctrl delta <= 1e-3s (diff=%.6f)"), i, D3), D3 <= 1e-3f))
		{
			return false;
		}
	}

	// Expected Constant Colors:
	// Order A (Phase 1 Baseline & Phase 3 Restored): (0.25, 0.375, 0.5, 1.0)
	// Order B (Control & Phase 2 Reordered):          (1.0, 0.2, 0.1, 1.0)
	const FLinearColor ExpectedOrderAColor(0.25f, 0.375f, 0.5f, 1.0f);
	const FLinearColor ExpectedOrderBColor(1.0f, 0.2f, 0.1f, 1.0f);

	float MaxControlColorError = 0.0f;
	for (int32 i = 0; i < Count; ++i)
	{
		const FLinearColor& Col = ControlRes.Colors[i];
		const float Err = FMath::Max(FMath::Max(FMath::Abs(Col.R - ExpectedOrderBColor.R), FMath::Abs(Col.G - ExpectedOrderBColor.G)),
			FMath::Max(FMath::Abs(Col.B - ExpectedOrderBColor.B), FMath::Abs(Col.A - ExpectedOrderBColor.A)));
		MaxControlColorError = FMath::Max(MaxControlColorError, Err);
		if (!TestTrue(*FString::Printf(TEXT("Control particle %d Color matches expected Order B (1.0, 0.2, 0.1, 1.0)"), i), Err <= 1e-4f))
		{
			return false;
		}
	}

	float MaxP1ColorError = 0.0f;
	for (int32 i = 0; i < Count; ++i)
	{
		const FLinearColor& Col = Phase1Res.Colors[i];
		const float Err = FMath::Max(FMath::Max(FMath::Abs(Col.R - ExpectedOrderAColor.R), FMath::Abs(Col.G - ExpectedOrderAColor.G)),
			FMath::Max(FMath::Abs(Col.B - ExpectedOrderAColor.B), FMath::Abs(Col.A - ExpectedOrderAColor.A)));
		MaxP1ColorError = FMath::Max(MaxP1ColorError, Err);
		if (!TestTrue(*FString::Printf(TEXT("Phase 1 particle %d Color matches expected Order A (0.25, 0.375, 0.5, 1.0)"), i), Err <= 1e-4f))
		{
			return false;
		}
	}

	float MaxP2ColorError = 0.0f;
	float MaxP2VsControlColorDiff = 0.0f;
	for (int32 i = 0; i < Count; ++i)
	{
		const FLinearColor& Col = Phase2Res.Colors[i];
		const FLinearColor& CtrlCol = ControlRes.Colors[i];
		const float ErrExpected = FMath::Max(FMath::Max(FMath::Abs(Col.R - ExpectedOrderBColor.R), FMath::Abs(Col.G - ExpectedOrderBColor.G)),
			FMath::Max(FMath::Abs(Col.B - ExpectedOrderBColor.B), FMath::Abs(Col.A - ExpectedOrderBColor.A)));
		const float ErrControl = FMath::Max(FMath::Max(FMath::Abs(Col.R - CtrlCol.R), FMath::Abs(Col.G - CtrlCol.G)),
			FMath::Max(FMath::Abs(Col.B - CtrlCol.B), FMath::Abs(Col.A - CtrlCol.A)));
		MaxP2ColorError = FMath::Max(MaxP2ColorError, ErrExpected);
		MaxP2VsControlColorDiff = FMath::Max(MaxP2VsControlColorDiff, ErrControl);
		if (!TestTrue(*FString::Printf(TEXT("Phase 2 particle %d Color matches expected Order B (1.0, 0.2, 0.1, 1.0)"), i), ErrExpected <= 1e-4f) ||
			!TestTrue(*FString::Printf(TEXT("Phase 2 particle %d Color matches ControlSys"), i), ErrControl <= 1e-4f))
		{
			return false;
		}
	}

	float MaxP3ColorError = 0.0f;
	float MaxP3VsP1ColorDiff = 0.0f;
	for (int32 i = 0; i < Count; ++i)
	{
		const FLinearColor& Col = Phase3Res.Colors[i];
		const FLinearColor& BaseCol = Phase1Res.Colors[i];
		const float ErrExpected = FMath::Max(FMath::Max(FMath::Abs(Col.R - ExpectedOrderAColor.R), FMath::Abs(Col.G - ExpectedOrderAColor.G)),
			FMath::Max(FMath::Abs(Col.B - ExpectedOrderAColor.B), FMath::Abs(Col.A - ExpectedOrderAColor.A)));
		const float ErrBase = FMath::Max(FMath::Max(FMath::Abs(Col.R - BaseCol.R), FMath::Abs(Col.G - BaseCol.G)),
			FMath::Max(FMath::Abs(Col.B - BaseCol.B), FMath::Abs(Col.A - BaseCol.A)));
		MaxP3ColorError = FMath::Max(MaxP3ColorError, ErrExpected);
		MaxP3VsP1ColorDiff = FMath::Max(MaxP3VsP1ColorDiff, ErrBase);
		if (!TestTrue(*FString::Printf(TEXT("Phase 3 particle %d Color matches expected Order A (0.25, 0.375, 0.5, 1.0)"), i), ErrExpected <= 1e-4f) ||
			!TestTrue(*FString::Printf(TEXT("Phase 3 particle %d Color matches Phase 1 Baseline"), i), ErrBase <= 1e-4f))
		{
			return false;
		}
	}

	// Assert clear 0.75 Red channel delta between Phase 2 (Order B) and Phase 1 (Order A): |1.0 - 0.25| = 0.75
	const float MeasuredRedDelta = FMath::Abs(Phase2Res.Colors[0].R - Phase1Res.Colors[0].R);
	TestTrue(*FString::Printf(TEXT("Clear 0.75 Red channel delta observed (|1.0 - 0.25| = 0.75, measured=%.4f)"), MeasuredRedDelta),
		FMath::IsNearlyEqual(MeasuredRedDelta, 0.75f, 1e-3f));

	// Kinematics mean bounds (invariant kinematics under module reordering)
	const double P2DeltaMeanVz = FMath::Abs(Phase2Res.MeanVz - Phase1Res.MeanVz);
	const double P2DeltaMeanZ = FMath::Abs(Phase2Res.MeanZ - Phase1Res.MeanZ);
	TestTrue(*FString::Printf(TEXT("Phase 2 vs Phase 1 |Delta Mean Vz| < 5.0 cm/s (actual=%.4f)"), P2DeltaMeanVz), P2DeltaMeanVz < 5.0);
	TestTrue(*FString::Printf(TEXT("Phase 2 vs Phase 1 |Delta Mean Z| < 2.0 cm (actual=%.4f)"), P2DeltaMeanZ), P2DeltaMeanZ < 2.0);

	const double CtrlDeltaMeanVz = FMath::Abs(Phase2Res.MeanVz - ControlRes.MeanVz);
	const double CtrlDeltaMeanZ = FMath::Abs(Phase2Res.MeanZ - ControlRes.MeanZ);
	TestTrue(*FString::Printf(TEXT("Phase 2 vs Control |Delta Mean Vz| < 5.0 cm/s (actual=%.4f)"), CtrlDeltaMeanVz), CtrlDeltaMeanVz < 5.0);
	TestTrue(*FString::Printf(TEXT("Phase 2 vs Control |Delta Mean Z| < 2.0 cm (actual=%.4f)"), CtrlDeltaMeanZ), CtrlDeltaMeanZ < 2.0);

	const double P3DeltaMeanVz = FMath::Abs(Phase3Res.MeanVz - Phase1Res.MeanVz);
	const double P3DeltaMeanZ = FMath::Abs(Phase3Res.MeanZ - Phase1Res.MeanZ);
	TestTrue(*FString::Printf(TEXT("Restoration |Delta Mean Vz| < 5.0 cm/s (actual=%.4f)"), P3DeltaMeanVz), P3DeltaMeanVz < 5.0);
	TestTrue(*FString::Printf(TEXT("Restoration |Delta Mean Z| < 2.0 cm (actual=%.4f)"), P3DeltaMeanZ), P3DeltaMeanZ < 2.0);

	AddInfo(FString::Printf(TEXT("[GPU_MOVE_SIM_SUCCESS] Measured 3-phase execution order cycle on SAME UNiagaraSystem:\n")
		TEXT("  Control (Order B Direct):      Count=%d, Expected=(1.0,0.2,0.1,1), MaxError=%.6f, MeanVz=%.2f cm/s, MeanZ=%.2f cm\n")
		TEXT("  Phase 1 (Baseline Order A):    Count=%d, Expected=(0.25,0.375,0.5,1), MaxError=%.6f, MeanVz=%.2f cm/s, MeanZ=%.2f cm\n")
		TEXT("  Phase 2 (Reordered Order B):   Count=%d, Expected=(1.0,0.2,0.1,1), MaxError=%.6f, MaxVsCtrlDiff=%.6f, MeanVz=%.2f cm/s, MeanZ=%.2f cm\n")
		TEXT("  Phase 3 (Restored Order A):    Count=%d, Expected=(0.25,0.375,0.5,1), MaxError=%.6f, MaxVsBaseDiff=%.6f, MeanVz=%.2f cm/s, MeanZ=%.2f cm\n")
		TEXT("  Red channel delta: Measured=%.4f (expected=0.75)\n")
		TEXT("  Age distribution comparability: MaxP1AgeDelta=%.6fs, MaxP2AgeDelta=%.6fs, MaxP3AgeDelta=%.6fs (all <= 1e-3s)\n")
		TEXT("  Kinematics Mean Bounds: P2 vs P1 |Delta Mean Vz|=%.4f cm/s (<5.0), |Delta Mean Z|=%.4f cm (<2.0)\n")
		TEXT("  Restoration Mean Bounds: P3 vs P1 |Delta Mean Vz|=%.4f cm/s (<5.0), |Delta Mean Z|=%.4f cm (<2.0)\n")
		TEXT("  (Bounded mean kinematics verified; full XYZ per-particle identity across GPU index is not asserted)."),
		ControlRes.InstanceCount, MaxControlColorError, ControlRes.MeanVz, ControlRes.MeanZ,
		Phase1Res.InstanceCount, MaxP1ColorError, Phase1Res.MeanVz, Phase1Res.MeanZ,
		Phase2Res.InstanceCount, MaxP2ColorError, MaxP2VsControlColorDiff, Phase2Res.MeanVz, Phase2Res.MeanZ,
		Phase3Res.InstanceCount, MaxP3ColorError, MaxP3VsP1ColorDiff, Phase3Res.MeanVz, Phase3Res.MeanZ,
		MeasuredRedDelta,
		MaxP1AgeDelta, MaxP2AgeDelta, MaxP3AgeDelta,
		P2DeltaMeanVz, P2DeltaMeanZ,
		P3DeltaMeanVz, P3DeltaMeanZ));

	return true;
}

// -------------------------------------------------------------------------------------------------
// Native Chain CPU Local Space Response Test (FORGE-LOCALSPACE-RESPONSE-20261007)
// Proves genuine physical CPU particle motion response to public set_niagara_emitter_local_space writer.
// Evaluates 3 sequential asset states: false (baseline world space) -> true (local space active) -> false (restoration).
// In each state, fresh components are instantiated in FPreviewScene at non-zero initial translation (X = 200cm).
// A stationary control component is stepped in lockstep at X = 200cm.
// A finite instantaneous burst cohort is spawned (zero velocity, no forces, finite lifetime).
// After initial spawn inspection, the moving component is translated by +100cm (to X = 300cm, TeleportPhysics).
// After a short fixed step:
// - In WorldSpace: raw buffer X remains ~200cm, world position remains ~200cm, invariant vs stationary control (Delta ~ 0cm).
// - In LocalSpace: raw buffer X remains ~0cm (local), world position follows component to ~300cm (Delta vs control = +100cm).
// - In Restored WorldSpace: restoration verified.
// -------------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraEmitterLocalSpaceResponseTest,
	"VFXForge.Niagara.EmitterLocalSpaceResponse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraEmitterLocalSpaceResponseTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeNiagaraNativeChainTest;

	FVFXForgeNiagaraToolset Toolset;
	FVFXForgeToolRegistry Registry;
	Toolset.RegisterTools(Registry);
	const FString LocalSpaceToolName = TEXT("set_niagara_emitter_local_space");

	// 1. Fixture & Asset creation
	const FString UniqueId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString Folder = FString::Printf(TEXT("/Game/VFXForge/Tests/LocalSpaceResp_%s"), *UniqueId);
	const FString SystemName = TEXT("NS_LocalSpaceResp");
	const FString EmitterAssetName = TEXT("NE_LocalSpaceResp");
	const FString HandleName = TEXT("RespEmitter");

	TArray<TObjectPtr<UObject>> CreatedAssets;
	auto CleanupAssets = [&CreatedAssets]()
	{
		for (int32 Index = CreatedAssets.Num() - 1; Index >= 0; --Index)
		{
			UObject* Asset = CreatedAssets[Index].Get();
			if (!Asset)
			{
				continue;
			}
			if (UPackage* Package = Asset->GetOutermost())
			{
				Package->SetDirtyFlag(false);
			}
			FAssetRegistryModule::AssetDeleted(Asset);
			Asset->ClearFlags(RF_Public | RF_Standalone);
			Asset->Rename(
				nullptr,
				GetTransientPackage(),
				REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
			Asset->MarkAsGarbage();
		}
		CreatedAssets.Reset();
		CollectGarbage(RF_NoFlags);
	};
	ON_SCOPE_EXIT
	{
		CleanupAssets();
	};

	TSharedRef<FJsonObject> CreateSys = MakeShared<FJsonObject>();
	CreateSys->SetStringField(TEXT("asset_path"), Folder / SystemName);
	CreateSys->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> SysResult;
	if (!FVFXForgeNiagaraStructureOperations::CreateSystem(CreateSys, SysResult) || !Succeeded(SysResult))
	{
		AddError(TEXT("CreateSystem failed for LocalSpaceResponse test."));
		return false;
	}
	FString SystemPath;
	SysResult->TryGetStringField(TEXT("asset_path"), SystemPath);
	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *SystemPath);
	if (!TestNotNull(TEXT("System loaded"), System))
	{
		return false;
	}
	CreatedAssets.Add(System);

	TSharedRef<FJsonObject> CreateEmit = MakeShared<FJsonObject>();
	CreateEmit->SetStringField(TEXT("asset_path"), Folder / EmitterAssetName);
	CreateEmit->SetBoolField(TEXT("add_default_modules_and_renderer"), false);
	CreateEmit->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> EmitResult;
	if (!FVFXForgeNiagaraStructureOperations::CreateEmitter(CreateEmit, EmitResult) || !Succeeded(EmitResult))
	{
		AddError(TEXT("CreateEmitter failed for LocalSpaceResponse test."));
		return false;
	}
	FString EmitterPath;
	EmitResult->TryGetStringField(TEXT("asset_path"), EmitterPath);
	UNiagaraEmitter* Emitter = LoadObject<UNiagaraEmitter>(nullptr, *EmitterPath);
	if (!TestNotNull(TEXT("Emitter loaded"), Emitter))
	{
		return false;
	}
	CreatedAssets.Add(Emitter);

	TSharedRef<FJsonObject> AddEmit = MakeShared<FJsonObject>();
	AddEmit->SetStringField(TEXT("asset_path"), SystemPath);
	AddEmit->SetStringField(TEXT("source_emitter_path"), EmitterPath);
	AddEmit->SetStringField(TEXT("emitter_name"), HandleName);
	AddEmit->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> AddResult;
	if (!FVFXForgeNiagaraStructureOperations::AddEmitter(AddEmit, AddResult) || !Succeeded(AddResult))
	{
		AddError(TEXT("AddEmitter failed for LocalSpaceResponse test."));
		return false;
	}

	// 2. Build Module Stack: established 6-module topology without external forces
	// EmitterUpdate: EmitterState, SpawnBurst_Instantaneous
	// ParticleUpdate: ParticleState, SolveForcesAndVelocity (solver provider before spawn AddVelocity authoring)
	// ParticleSpawn: InitializeParticle, AddVelocity
	const TCHAR* Modules[][2] = {
		{ TEXT("EmitterUpdate"), ModuleEmitterState },
		{ TEXT("EmitterUpdate"), TEXT("/Niagara/Modules/Emitter/SpawnBurst_Instantaneous.SpawnBurst_Instantaneous") },
		{ TEXT("ParticleUpdate"), ModuleParticleState },
		{ TEXT("ParticleUpdate"), ModuleSolveForces },
		{ TEXT("ParticleSpawn"), ModuleInitializeParticle },
		{ TEXT("ParticleSpawn"), ModuleAddVelocity },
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

	// 3. Inspect module inputs dynamically using existing FindModuleInput helper and configure:
	// a. Finite burst of 10 particles on SpawnBurst_Instantaneous
	// b. Explicit zero initial velocity vec3(0,0,0) on AddVelocity
	FVFXForgeNiagaraInspection::FModuleInputQuery ModuleQuery;
	ModuleQuery.AssetPath = SystemPath;
	ModuleQuery.EmitterName = HandleName;
	ModuleQuery.MaxModules = 64;
	ModuleQuery.MaxInputsPerModule = 128;
	TSharedPtr<FJsonObject> InitialInspectResult;
	if (!TestTrue(TEXT("Initial inspection succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(ModuleQuery, InitialInspectResult)))
	{
		return false;
	}

	// 3a. Configure Spawn Count = 10
	FInspectedInput SpawnCountPin;
	if (!TestTrue(TEXT("FindModuleInput discovers Spawn Count pin"),
			FindModuleInput(InitialInspectResult, HandleName, TEXT("EmitterUpdate"), TEXT("SpawnBurst_Instantaneous"), TEXT("Spawn Count"), SpawnCountPin))
		|| !TestFalse(TEXT("Spawn Count pin name is non-empty"), SpawnCountPin.Name.IsEmpty()))
	{
		AddError(TEXT("Failed to discover Spawn Count pin on SpawnBurst_Instantaneous via FindModuleInput."));
		return false;
	}

	constexpr int32 ConfiguredCohortCount = 10;
	TSharedRef<FJsonObject> SetBurst = MakeShared<FJsonObject>();
	SetBurst->SetStringField(TEXT("asset_path"), SystemPath);
	SetBurst->SetStringField(TEXT("emitter_name"), HandleName);
	SetBurst->SetStringField(TEXT("stage"), TEXT("EmitterUpdate"));
	SetBurst->SetStringField(TEXT("module_name"), TEXT("SpawnBurst_Instantaneous"));
	SetBurst->SetStringField(TEXT("input_name"), SpawnCountPin.Name);
	SetBurst->SetStringField(TEXT("input_type"), SpawnCountPin.WriteType.IsEmpty() ? TEXT("int") : SpawnCountPin.WriteType);
	SetBurst->SetField(TEXT("value"), MakeShared<FJsonValueNumber>(ConfiguredCohortCount));
	SetBurst->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> SetBurstRes;
	if (!TestTrue(TEXT("SetModuleInput for Spawn Count succeeds"), FVFXForgeNiagaraModuleInputOperations::SetModuleInput(SetBurst, SetBurstRes))
		|| !TestTrue(TEXT("SetModuleInput reports success"), Succeeded(SetBurstRes)))
	{
		AddError(TEXT("SetModuleInput failed to set Spawn Count to 10."));
		return false;
	}

	// 3b. Configure AddVelocity.Velocity = vec3(0,0,0)
	FInspectedInput VelocityPin;
	if (!TestTrue(TEXT("FindModuleInput discovers Velocity pin on AddVelocity"),
			FindModuleInput(InitialInspectResult, HandleName, TEXT("ParticleSpawn"), TEXT("AddVelocity"), TEXT("Velocity"), VelocityPin))
		|| !TestFalse(TEXT("Velocity pin name is non-empty"), VelocityPin.Name.IsEmpty()))
	{
		AddError(TEXT("Failed to discover Velocity pin on AddVelocity via FindModuleInput."));
		return false;
	}

	TSharedRef<FJsonObject> ZeroVelVal = MakeShared<FJsonObject>();
	ZeroVelVal->SetNumberField(TEXT("x"), 0.0);
	ZeroVelVal->SetNumberField(TEXT("y"), 0.0);
	ZeroVelVal->SetNumberField(TEXT("z"), 0.0);

	TSharedRef<FJsonObject> SetVel = MakeShared<FJsonObject>();
	SetVel->SetStringField(TEXT("asset_path"), SystemPath);
	SetVel->SetStringField(TEXT("emitter_name"), HandleName);
	SetVel->SetStringField(TEXT("stage"), TEXT("ParticleSpawn"));
	SetVel->SetStringField(TEXT("module_name"), TEXT("AddVelocity"));
	SetVel->SetStringField(TEXT("input_name"), VelocityPin.Name);
	SetVel->SetStringField(TEXT("input_type"), VelocityPin.WriteType.IsEmpty() ? TEXT("vec3") : VelocityPin.WriteType);
	SetVel->SetField(TEXT("value"), MakeShared<FJsonValueObject>(ZeroVelVal));
	SetVel->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> SetVelRes;
	if (!TestTrue(TEXT("SetModuleInput for Velocity succeeds"), FVFXForgeNiagaraModuleInputOperations::SetModuleInput(SetVel, SetVelRes))
		|| !TestTrue(TEXT("SetModuleInput reports success for Velocity"), Succeeded(SetVelRes)))
	{
		AddError(TEXT("SetModuleInput failed to set Velocity to vec3(0,0,0)."));
		return false;
	}

	// Verify write readback for both Spawn Count and Velocity
	TSharedPtr<FJsonObject> ReadbackInspect;
	if (!TestTrue(TEXT("Readback inspection succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(ModuleQuery, ReadbackInspect)))
	{
		return false;
	}

	FInspectedInput ReadbackCountPin;
	if (!TestTrue(TEXT("FindModuleInput on readback Spawn Count succeeds"),
			FindModuleInput(ReadbackInspect, HandleName, TEXT("EmitterUpdate"), TEXT("SpawnBurst_Instantaneous"), TEXT("Spawn Count"), ReadbackCountPin))
		|| !TestNotNull(TEXT("Readback Spawn Count pin value is valid"), ReadbackCountPin.Value.Get()))
	{
		return false;
	}
	double ReadbackCountVal = 0.0;
	if (!TestTrue(TEXT("Readback Spawn Count is exactly 10"),
			ReadbackCountPin.Value->TryGetNumber(ReadbackCountVal) && FMath::IsNearlyEqual(ReadbackCountVal, static_cast<double>(ConfiguredCohortCount), 1e-3)))
	{
		AddError(FString::Printf(TEXT("Readback Spawn Count mismatch: expected %d, got %f"), ConfiguredCohortCount, ReadbackCountVal));
		return false;
	}

	FInspectedInput ReadbackVelPin;
	if (!TestTrue(TEXT("FindModuleInput on readback Velocity succeeds"),
			FindModuleInput(ReadbackInspect, HandleName, TEXT("ParticleSpawn"), TEXT("AddVelocity"), TEXT("Velocity"), ReadbackVelPin))
		|| !TestNotNull(TEXT("Readback Velocity pin value is valid"), ReadbackVelPin.Value.Get()))
	{
		return false;
	}
	const TSharedPtr<FJsonObject>* VelObjPtr = nullptr;
	if (!TestTrue(TEXT("Readback Velocity is JSON object"), ReadbackVelPin.Value->TryGetObject(VelObjPtr)) || !VelObjPtr)
	{
		AddError(TEXT("Readback Velocity value is not a JSON object."));
		return false;
	}
	double Vx = 0.0, Vy = 0.0, Vz = 0.0;
	(*VelObjPtr)->TryGetNumberField(TEXT("x"), Vx);
	(*VelObjPtr)->TryGetNumberField(TEXT("y"), Vy);
	(*VelObjPtr)->TryGetNumberField(TEXT("z"), Vz);
	if (!TestTrue(TEXT("Readback Velocity is exactly vec3(0,0,0)"),
			FMath::IsNearlyZero(Vx, 1e-3) && FMath::IsNearlyZero(Vy, 1e-3) && FMath::IsNearlyZero(Vz, 1e-3)))
	{
		AddError(FString::Printf(TEXT("Readback Velocity non-zero: (x=%f, y=%f, z=%f)"), Vx, Vy, Vz));
		return false;
	}

	// 4. Initial Compile and Readiness check
	System->EnsureFullyLoaded();
	System->RequestCompile(false, nullptr, nullptr);
	System->WaitForCompilationComplete(true, false);
	if (!TestTrue(TEXT("Baseline system is ready to run"), System->IsReadyToRun()))
	{
		return false;
	}

	// 5. Execute 3 sequential asset states: false (baseline) -> true (local space active) -> false (restoration)
	const bool StateTargets[3] = { false, true, false };
	const TCHAR* StateNames[3] = {
		TEXT("Phase 1 (Baseline WorldSpace)"),
		TEXT("Phase 2 (LocalSpace Active)"),
		TEXT("Phase 3 (Restored WorldSpace)")
	};

	constexpr float SimDt = 1.0f / 30.0f;
	const FVector InitialLocation(200.0, 0.0, 0.0); // Non-zero initial translation (X=200cm) within first LWC tile (tile 0)
	const FVector MovedLocation(300.0, 0.0, 0.0);   // +100cm translation within tile 0

	for (int32 StateIndex = 0; StateIndex < 3; ++StateIndex)
	{
		const bool bTargetLocalSpace = StateTargets[StateIndex];
		const TCHAR* StateLabel = StateNames[StateIndex];

		// Step A: Invoke public writer
		TSharedRef<FJsonObject> WriterReq = MakeShared<FJsonObject>();
		WriterReq->SetStringField(TEXT("asset_path"), SystemPath);
		WriterReq->SetStringField(TEXT("emitter_name"), HandleName);
		WriterReq->SetBoolField(TEXT("local_space"), bTargetLocalSpace);
		WriterReq->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> WriterRes;
		if (!TestTrue(*FString::Printf(TEXT("%s: writer call succeeds"), StateLabel),
				Registry.ExecuteTool(TEXT("Niagara"), LocalSpaceToolName, WriterReq, WriterRes))
			|| !TestTrue(*FString::Printf(TEXT("%s: writer reported success"), StateLabel), Succeeded(WriterRes)))
		{
			return false;
		}

		// Step B: Wait for complete compilation & refetch fresh asset
		UNiagaraSystem* ActiveSystem = LoadObject<UNiagaraSystem>(nullptr, *SystemPath);
		if (!TestNotNull(*FString::Printf(TEXT("%s: ActiveSystem reloaded"), StateLabel), ActiveSystem))
		{
			return false;
		}
		ActiveSystem->EnsureFullyLoaded();
		ActiveSystem->WaitForCompilationComplete(true, false);
		if (!TestTrue(*FString::Printf(TEXT("%s: ActiveSystem is ready to run"), StateLabel), ActiveSystem->IsReadyToRun()))
		{
			return false;
		}

		// Step C: Instantiate FRESH components in transient FPreviewScene
		FPreviewScene PreviewScene;
		UWorld* World = PreviewScene.GetWorld();
		if (!TestNotNull(TEXT("Preview world exists"), World))
		{
			return false;
		}
		if (!World->FXSystem)
		{
			World->CreateFXSystem();
		}

		UNiagaraComponent* MovingComp = NewObject<UNiagaraComponent>(World);
		MovingComp->SetAsset(ActiveSystem);
		MovingComp->SetForceSolo(true);
		MovingComp->bAutoActivate = false;
		PreviewScene.AddComponent(MovingComp, FTransform(InitialLocation));
		MovingComp->Activate(/*bReset=*/true);

		UNiagaraComponent* ControlComp = NewObject<UNiagaraComponent>(World);
		ControlComp->SetAsset(ActiveSystem);
		ControlComp->SetForceSolo(true);
		ControlComp->bAutoActivate = false;
		PreviewScene.AddComponent(ControlComp, FTransform(InitialLocation));
		ControlComp->Activate(/*bReset=*/true);

		// Native teardown protocol helper
		auto TeardownComponents = [&]()
		{
			if (MovingComp)
			{
				MovingComp->DeactivateImmediate();
				MovingComp->DestroyInstance();
				TestFalse(TEXT("MovingComp controller released after DestroyInstance"),
					MovingComp->GetSystemInstanceController().IsValid());
				PreviewScene.RemoveComponent(MovingComp);
			}
			if (ControlComp)
			{
				ControlComp->DeactivateImmediate();
				ControlComp->DestroyInstance();
				TestFalse(TEXT("ControlComp controller released after DestroyInstance"),
					ControlComp->GetSystemInstanceController().IsValid());
				PreviewScene.RemoveComponent(ControlComp);
			}
			if (World)
			{
				World->Tick(LEVELTICK_All, 0.0f);
			}
		};

		// Step D: Tick 1 — Spawn finite instantaneous burst cohort
		MovingComp->AdvanceSimulation(1, SimDt);
		ControlComp->AdvanceSimulation(1, SimDt);
		const auto MovingController = MovingComp->GetSystemInstanceController();
		const auto ControlController = ControlComp->GetSystemInstanceController();
		if (!TestTrue(TEXT("MovingController valid"), MovingController.IsValid())
			|| !TestTrue(TEXT("ControlController valid"), ControlController.IsValid()))
		{
			TeardownComponents();
			return false;
		}
		MovingController->WaitForConcurrentTickAndFinalize();
		ControlController->WaitForConcurrentTickAndFinalize();
		FlushRenderingCommands();

		FNiagaraSystemInstance* MovingSysInst = MovingController->GetSystemInstance_Unsafe();
		FNiagaraSystemInstance* ControlSysInst = ControlController->GetSystemInstance_Unsafe();
		if (!TestNotNull(TEXT("MovingSysInst valid"), MovingSysInst)
			|| !TestNotNull(TEXT("ControlSysInst valid"), ControlSysInst)
			|| !TestTrue(TEXT("MovingSysInst has emitters"), MovingSysInst->GetEmitters().Num() > 0)
			|| !TestTrue(TEXT("ControlSysInst has emitters"), ControlSysInst->GetEmitters().Num() > 0))
		{
			TeardownComponents();
			return false;
		}

		// Source-cite and assert LWC Tile 0 limitation
		TestTrue(TEXT("MovingSysInst LWC Tile is 0"), MovingSysInst->GetLWCTile().IsNearlyZero());
		TestTrue(TEXT("ControlSysInst LWC Tile is 0"), ControlSysInst->GetLWCTile().IsNearlyZero());

		const FNiagaraEmitterInstanceRef& MovingEmitter = MovingSysInst->GetEmitters()[0];
		const FNiagaraEmitterInstanceRef& ControlEmitter = ControlSysInst->GetEmitters()[0];

		// Verify native emitter compiled state matches target
		TestEqual(*FString::Printf(TEXT("%s: MovingEmitter IsLocalSpace matches target"), StateLabel),
			MovingEmitter->IsLocalSpace(), bTargetLocalSpace);
		TestEqual(*FString::Printf(TEXT("%s: ControlEmitter IsLocalSpace matches target"), StateLabel),
			ControlEmitter->IsLocalSpace(), bTargetLocalSpace);

		// Fail-closed count gates: strictly require configured count = 10
		const int32 MovingCount = MovingEmitter->GetNumParticles();
		const int32 ControlCount = ControlEmitter->GetNumParticles();
		if (!TestEqual(*FString::Printf(TEXT("%s: MovingEmitter particle count strictly equals configured 10"), StateLabel), MovingCount, ConfiguredCohortCount)
			|| !TestEqual(*FString::Printf(TEXT("%s: ControlEmitter particle count strictly equals configured 10"), StateLabel), ControlCount, ConfiguredCohortCount))
		{
			AddError(FString::Printf(TEXT("%s: Cohort count mismatch! Moving=%d, Control=%d, Expected=%d"),
				StateLabel, MovingCount, ControlCount, ConfiguredCohortCount));
			TeardownComponents();
			return false;
		}

		// Readers for pre-move attributes
		const auto PrePosReaderMoving = FNiagaraDataSetAccessor<FNiagaraPosition>::CreateReader(MovingEmitter->GetParticleData(), TEXT("Position"));
		const auto PrePosReaderControl = FNiagaraDataSetAccessor<FNiagaraPosition>::CreateReader(ControlEmitter->GetParticleData(), TEXT("Position"));
		const auto PreVelReaderMoving = FNiagaraDataSetAccessor<FVector3f>::CreateReader(MovingEmitter->GetParticleData(), TEXT("Velocity"));
		const auto PreVelReaderControl = FNiagaraDataSetAccessor<FVector3f>::CreateReader(ControlEmitter->GetParticleData(), TEXT("Velocity"));
		const auto PreAgeReaderMoving = FNiagaraDataSetAccessor<float>::CreateReader(MovingEmitter->GetParticleData(), TEXT("Age"));
		const auto PreAgeReaderControl = FNiagaraDataSetAccessor<float>::CreateReader(ControlEmitter->GetParticleData(), TEXT("Age"));
		const auto PreLifeReaderMoving = FNiagaraDataSetAccessor<float>::CreateReader(MovingEmitter->GetParticleData(), TEXT("Lifetime"));
		const auto PreLifeReaderControl = FNiagaraDataSetAccessor<float>::CreateReader(ControlEmitter->GetParticleData(), TEXT("Lifetime"));

		if (!TestTrue(TEXT("PrePosReaderMoving valid"), PrePosReaderMoving.IsValid())
			|| !TestTrue(TEXT("PrePosReaderControl valid"), PrePosReaderControl.IsValid())
			|| !TestTrue(TEXT("PreVelReaderMoving valid"), PreVelReaderMoving.IsValid())
			|| !TestTrue(TEXT("PreVelReaderControl valid"), PreVelReaderControl.IsValid())
			|| !TestTrue(TEXT("PreAgeReaderMoving valid"), PreAgeReaderMoving.IsValid())
			|| !TestTrue(TEXT("PreAgeReaderControl valid"), PreAgeReaderControl.IsValid())
			|| !TestTrue(TEXT("PreLifeReaderMoving valid"), PreLifeReaderMoving.IsValid())
			|| !TestTrue(TEXT("PreLifeReaderControl valid"), PreLifeReaderControl.IsValid()))
		{
			TeardownComponents();
			return false;
		}

		// Snapshot pre-move cohort attributes for all 10 particles
		TArray<float> PreAgesMoving;
		TArray<FVector3f> PreRawPositionsMoving;
		PreAgesMoving.Reserve(ConfiguredCohortCount);
		PreRawPositionsMoving.Reserve(ConfiguredCohortCount);

		for (int32 i = 0; i < ConfiguredCohortCount; ++i)
		{
			const FVector3f PosM = PrePosReaderMoving.Get(i);
			const FVector3f PosC = PrePosReaderControl.Get(i);
			const FVector3f VelM = PreVelReaderMoving.Get(i);
			const FVector3f VelC = PreVelReaderControl.Get(i);
			const float AgeM = PreAgeReaderMoving.Get(i);
			const float AgeC = PreAgeReaderControl.Get(i);
			const float LifeM = PreLifeReaderMoving.Get(i);
			const float LifeC = PreLifeReaderControl.Get(i);

			PreAgesMoving.Add(AgeM);
			PreRawPositionsMoving.Add(PosM);

			// Finite checks
			if (!TestTrue(*FString::Printf(TEXT("%s: Particle %d pre-values finite"), StateLabel, i),
					!PosM.ContainsNaN() && !PosC.ContainsNaN() && !VelM.ContainsNaN() && !VelC.ContainsNaN()
					&& FMath::IsFinite(AgeM) && FMath::IsFinite(AgeC) && FMath::IsFinite(LifeM) && FMath::IsFinite(LifeC)))
			{
				TeardownComponents();
				return false;
			}

			// Zero velocity invariant (< 1e-4 cm/s)
			if (!TestTrue(*FString::Printf(TEXT("%s: Particle %d zero velocity invariant"), StateLabel, i),
					VelM.Size() < 1e-4f && VelC.Size() < 1e-4f))
			{
				TeardownComponents();
				return false;
			}

			// Lifetime > full test duration (default-derived baseline, test duration is 2 * SimDt ≈ 0.067s)
			if (!TestTrue(*FString::Printf(TEXT("%s: Particle %d lifetime > test duration (default-derived baseline)"), StateLabel, i),
					LifeM > (SimDt * 2.5f) && LifeC > (SimDt * 2.5f)))
			{
				TeardownComponents();
				return false;
			}

			// Age parity between moving and control (< 1e-4s)
			if (!TestTrue(*FString::Printf(TEXT("%s: Particle %d pre-age parity moving vs control"), StateLabel, i),
					FMath::Abs(AgeM - AgeC) < 1e-4f))
			{
				TeardownComponents();
				return false;
			}

			// Pre-move Anti-Circularity Assertions for ALL particles:
			// In WorldSpace: raw dataset Position is in world space (~200cm, tolerance 1e-3cm)
			// In LocalSpace: raw dataset Position is in emitter local space (~0cm, tolerance 1e-3cm)
			if (!bTargetLocalSpace)
			{
				if (!TestTrue(*FString::Printf(TEXT("%s: Particle %d WorldSpace raw spawn X is 200cm"), StateLabel, i),
						FMath::IsNearlyEqual(PosM.X, 200.0f, 1e-3f) && FMath::IsNearlyEqual(PosC.X, 200.0f, 1e-3f))
					|| !TestTrue(*FString::Printf(TEXT("%s: Particle %d spawn Y/Z is zero"), StateLabel, i),
						FMath::IsNearlyZero(PosM.Y, 1e-3f) && FMath::IsNearlyZero(PosM.Z, 1e-3f)))
				{
					TeardownComponents();
					return false;
				}
			}
			else
			{
				if (!TestTrue(*FString::Printf(TEXT("%s: Particle %d LocalSpace raw spawn X is 0cm"), StateLabel, i),
						FMath::IsNearlyZero(PosM.X, 1e-3f) && FMath::IsNearlyZero(PosC.X, 1e-3f))
					|| !TestTrue(*FString::Printf(TEXT("%s: Particle %d spawn Y/Z is zero"), StateLabel, i),
						FMath::IsNearlyZero(PosM.Y, 1e-3f) && FMath::IsNearlyZero(PosM.Z, 1e-3f)))
				{
					TeardownComponents();
					return false;
				}
			}
		}

		// Step E: Translate MovingComp by +100cm (to X = 300cm, TeleportPhysics)
		// ControlComp remains strictly stationary at X = 200cm
		MovingComp->SetWorldLocation(MovedLocation, false, nullptr, ETeleportType::TeleportPhysics);
		MovingComp->UpdateComponentToWorld();

		// Step F: Short fixed-step simulation (1 tick) to observe living particle response
		MovingComp->AdvanceSimulation(1, SimDt);
		ControlComp->AdvanceSimulation(1, SimDt);
		MovingController->WaitForConcurrentTickAndFinalize();
		ControlController->WaitForConcurrentTickAndFinalize();
		FlushRenderingCommands();

		// Step G: Assert Cohort Preservation (Zero Churn Invariants)
		if (!TestEqual(*FString::Printf(TEXT("%s: MovingComp particle count unchanged after move"), StateLabel),
				MovingEmitter->GetNumParticles(), ConfiguredCohortCount)
			|| !TestEqual(*FString::Printf(TEXT("%s: ControlComp particle count unchanged after step"), StateLabel),
				ControlEmitter->GetNumParticles(), ConfiguredCohortCount))
		{
			AddError(FString::Printf(TEXT("%s: Post-move count churn! Moving=%d, Control=%d"),
				StateLabel, MovingEmitter->GetNumParticles(), ControlEmitter->GetNumParticles()));
			TeardownComponents();
			return false;
		}

		// Readers for post-move attributes
		const auto PostPosReaderMoving = FNiagaraDataSetAccessor<FNiagaraPosition>::CreateReader(MovingEmitter->GetParticleData(), TEXT("Position"));
		const auto PostPosReaderControl = FNiagaraDataSetAccessor<FNiagaraPosition>::CreateReader(ControlEmitter->GetParticleData(), TEXT("Position"));
		const auto PostVelReaderMoving = FNiagaraDataSetAccessor<FVector3f>::CreateReader(MovingEmitter->GetParticleData(), TEXT("Velocity"));
		const auto PostVelReaderControl = FNiagaraDataSetAccessor<FVector3f>::CreateReader(ControlEmitter->GetParticleData(), TEXT("Velocity"));
		const auto PostAgeReaderMoving = FNiagaraDataSetAccessor<float>::CreateReader(MovingEmitter->GetParticleData(), TEXT("Age"));
		const auto PostAgeReaderControl = FNiagaraDataSetAccessor<float>::CreateReader(ControlEmitter->GetParticleData(), TEXT("Age"));
		const auto PostLifeReaderMoving = FNiagaraDataSetAccessor<float>::CreateReader(MovingEmitter->GetParticleData(), TEXT("Lifetime"));
		const auto PostLifeReaderControl = FNiagaraDataSetAccessor<float>::CreateReader(ControlEmitter->GetParticleData(), TEXT("Lifetime"));

		if (!TestTrue(TEXT("PostPosReaderMoving valid"), PostPosReaderMoving.IsValid())
			|| !TestTrue(TEXT("PostPosReaderControl valid"), PostPosReaderControl.IsValid())
			|| !TestTrue(TEXT("PostVelReaderMoving valid"), PostVelReaderMoving.IsValid())
			|| !TestTrue(TEXT("PostVelReaderControl valid"), PostVelReaderControl.IsValid())
			|| !TestTrue(TEXT("PostAgeReaderMoving valid"), PostAgeReaderMoving.IsValid())
			|| !TestTrue(TEXT("PostAgeReaderControl valid"), PostAgeReaderControl.IsValid())
			|| !TestTrue(TEXT("PostLifeReaderMoving valid"), PostLifeReaderMoving.IsValid())
			|| !TestTrue(TEXT("PostLifeReaderControl valid"), PostLifeReaderControl.IsValid()))
		{
			TeardownComponents();
			return false;
		}

		float MinPreAge = TNumericLimits<float>::Max();
		float MaxPreAge = -TNumericLimits<float>::Max();
		float MinPostAge = TNumericLimits<float>::Max();
		float MaxPostAge = -TNumericLimits<float>::Max();
		float MaxAgeDeltaVsDt = 0.0f;
		float MaxAgeDiffVsCtrl = 0.0f;
		float MaxVelSize = 0.0f;
		float MinRawMovingX = TNumericLimits<float>::Max();
		float MaxRawMovingX = -TNumericLimits<float>::Max();
		double MinWorldDeltaX = TNumericLimits<double>::Max();
		double MaxWorldDeltaX = -TNumericLimits<double>::Max();
		double MaxPosToleranceError = 0.0;

		// Verify finite age advancement, zero velocity, and motion response for every particle in cohort
		for (int32 ParticleIdx = 0; ParticleIdx < ConfiguredCohortCount; ++ParticleIdx)
		{
			const float AgePostM = PostAgeReaderMoving.Get(ParticleIdx);
			const float AgePostC = PostAgeReaderControl.Get(ParticleIdx);
			const float AgePreM = PreAgesMoving[ParticleIdx];
			const float LifePostM = PostLifeReaderMoving.Get(ParticleIdx);
			const FVector3f VelPostM = PostVelReaderMoving.Get(ParticleIdx);
			const FVector3f RawMoving = PostPosReaderMoving.Get(ParticleIdx);
			const FVector3f RawControl = PostPosReaderControl.Get(ParticleIdx);

			MinPreAge = FMath::Min(MinPreAge, AgePreM);
			MaxPreAge = FMath::Max(MaxPreAge, AgePreM);
			MinPostAge = FMath::Min(MinPostAge, AgePostM);
			MaxPostAge = FMath::Max(MaxPostAge, AgePostM);
			MinRawMovingX = FMath::Min(MinRawMovingX, RawMoving.X);
			MaxRawMovingX = FMath::Max(MaxRawMovingX, RawMoving.X);

			const float AgeStepDelta = FMath::Abs(AgePostM - AgePreM - SimDt);
			const float AgeCtrlDiff = FMath::Abs(AgePostM - AgePostC);
			MaxAgeDeltaVsDt = FMath::Max(MaxAgeDeltaVsDt, AgeStepDelta);
			MaxAgeDiffVsCtrl = FMath::Max(MaxAgeDiffVsCtrl, AgeCtrlDiff);
			MaxVelSize = FMath::Max(MaxVelSize, VelPostM.Size());

			// Age advancement delta ≈ dt (tolerance 1e-4s)
			if (!TestTrue(*FString::Printf(TEXT("%s: Particle %d post-age advanced by dt (error=%.6fs)"), StateLabel, ParticleIdx, AgeStepDelta),
					AgeStepDelta < 1e-4f))
			{
				TeardownComponents();
				return false;
			}

			// Control age parity (tolerance 1e-4s)
			if (!TestTrue(*FString::Printf(TEXT("%s: Particle %d post-age matches control (diff=%.6fs)"), StateLabel, ParticleIdx, AgeCtrlDiff),
					AgeCtrlDiff < 1e-4f))
			{
				TeardownComponents();
				return false;
			}

			// Zero velocity invariant maintained (< 1e-4 cm/s)
			if (!TestTrue(*FString::Printf(TEXT("%s: Particle %d velocity zero invariant"), StateLabel, ParticleIdx),
					VelPostM.Size() < 1e-4f))
			{
				TeardownComponents();
				return false;
			}

			// Lifetime still > duration
			if (!TestTrue(*FString::Printf(TEXT("%s: Particle %d lifetime finite and positive"), StateLabel, ParticleIdx),
					FMath::IsFinite(LifePostM) && LifePostM > (SimDt * 2.5f)))
			{
				TeardownComponents();
				return false;
			}

			// Compute explicitly DERIVED World-space representations from native raw buffer + component transform:
			// (Note: within LWC Tile 0, WorldPos = RawPos for WorldSpace; WorldPos = TransformPosition(RawPos) for LocalSpace)
			const FVector WorldMoving = bTargetLocalSpace
				? MovingComp->GetComponentTransform().TransformPosition(FVector(RawMoving))
				: FVector(RawMoving);
			const FVector WorldControl = bTargetLocalSpace
				? ControlComp->GetComponentTransform().TransformPosition(FVector(RawControl))
				: FVector(RawControl);

			// Component-relative local position
			const FVector LocalRelMoving = MovingComp->GetComponentTransform().InverseTransformPosition(WorldMoving);

			const double DeltaX = WorldMoving.X - WorldControl.X;
			MinWorldDeltaX = FMath::Min(MinWorldDeltaX, DeltaX);
			MaxWorldDeltaX = FMath::Max(MaxWorldDeltaX, DeltaX);

			if (!bTargetLocalSpace)
			{
				// WorldSpace behavior:
				// 1. Raw buffer X is invariant under component movement (= 200.0cm, planned tolerance 1e-3cm)
				const double RawErr = FMath::Abs(static_cast<double>(RawMoving.X) - 200.0);
				MaxPosToleranceError = FMath::Max(MaxPosToleranceError, RawErr);
				if (!TestTrue(*FString::Printf(TEXT("%s: Particle %d raw X is 200cm (actual=%.4f)"), StateLabel, ParticleIdx, RawMoving.X),
						RawErr < 1e-3))
				{
					TeardownComponents();
					return false;
				}

				// 2. World position is invariant vs stationary control (Delta = 0cm, planned tolerance 1e-3cm)
				const double WorldDeltaErr = FMath::Abs(DeltaX);
				MaxPosToleranceError = FMath::Max(MaxPosToleranceError, WorldDeltaErr);
				if (!TestTrue(*FString::Printf(TEXT("%s: Particle %d world X delta vs control is 0cm (actual=%.4f)"), StateLabel, ParticleIdx, DeltaX),
						WorldDeltaErr < 1e-3))
				{
					TeardownComponents();
					return false;
				}

				// 3. Component-local relative X shifted by -100cm (tolerance 1e-3cm)
				const double LocalRelErr = FMath::Abs(LocalRelMoving.X - (-100.0));
				MaxPosToleranceError = FMath::Max(MaxPosToleranceError, LocalRelErr);
				if (!TestTrue(*FString::Printf(TEXT("%s: Particle %d local relative X shifted to -100cm (actual=%.4f)"), StateLabel, ParticleIdx, LocalRelMoving.X),
						LocalRelErr < 1e-3))
				{
					TeardownComponents();
					return false;
				}
			}
			else
			{
				// LocalSpace behavior:
				// 1. Raw buffer X remains in local emitter frame (= 0.0cm, planned tolerance 1e-3cm)
				const double RawErr = FMath::Abs(static_cast<double>(RawMoving.X));
				MaxPosToleranceError = FMath::Max(MaxPosToleranceError, RawErr);
				if (!TestTrue(*FString::Printf(TEXT("%s: Particle %d raw X is 0cm (actual=%.4f)"), StateLabel, ParticleIdx, RawMoving.X),
						RawErr < 1e-3))
				{
					TeardownComponents();
					return false;
				}

				// 2. World position followed component translation by +100cm (tolerance 1e-3cm)
				const double WorldDeltaErr = FMath::Abs(DeltaX - 100.0);
				MaxPosToleranceError = FMath::Max(MaxPosToleranceError, WorldDeltaErr);
				if (!TestTrue(*FString::Printf(TEXT("%s: Particle %d world X delta vs control is +100cm (actual=%.4f)"), StateLabel, ParticleIdx, DeltaX),
						WorldDeltaErr < 1e-3))
				{
					TeardownComponents();
					return false;
				}

				// 3. Component-local relative X remains 0cm (tolerance 1e-3cm)
				const double LocalRelErr = FMath::Abs(LocalRelMoving.X);
				MaxPosToleranceError = FMath::Max(MaxPosToleranceError, LocalRelErr);
				if (!TestTrue(*FString::Printf(TEXT("%s: Particle %d local relative X remains 0cm (actual=%.4f)"), StateLabel, ParticleIdx, LocalRelMoving.X),
						LocalRelErr < 1e-3))
				{
					TeardownComponents();
					return false;
				}
			}
		}

		// Log measured metrics with explicit MEASUREMENTS label (no unconditional SUCCESS)
		AddInfo(FString::Printf(TEXT("[MEASUREMENTS %s] CohortCount=%d, PreAge=[%.4f..%.4f], PostAge=[%.4f..%.4f], AgeDeltaVsDtMaxErr=%.6fs, AgeCtrlDiffMaxErr=%.6fs, MaxVel=%.6f cm/s, RawMovingX=[%.4f..%.4f], WorldDeltaX=[%.4f..%.4f], MaxPosTolErr=%.6f cm"),
			StateLabel, ConfiguredCohortCount,
			MinPreAge, MaxPreAge,
			MinPostAge, MaxPostAge,
			MaxAgeDeltaVsDt, MaxAgeDiffVsCtrl,
			MaxVelSize,
			MinRawMovingX, MaxRawMovingX,
			MinWorldDeltaX, MaxWorldDeltaX,
			MaxPosToleranceError));

		// Step H: Teardown components using native DestroyInstance protocol
		TeardownComponents();
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS

