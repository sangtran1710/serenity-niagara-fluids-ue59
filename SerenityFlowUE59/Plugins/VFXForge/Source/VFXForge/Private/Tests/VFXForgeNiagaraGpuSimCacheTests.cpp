#if WITH_DEV_AUTOMATION_TESTS

#include "AssetRegistry/AssetRegistryModule.h"
#include "Async/TaskGraphInterfaces.h"
#include "VFXForgeNiagaraGpuSimCache.h"
#include "VFXForgeNiagaraSimulationAudit.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "DynamicRHI.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"
#include "UObject/StrongObjectPtr.h"
#include "NiagaraCommon.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraSystem.h"
#include "VFXForgeNiagaraInspection.h"
#include "VFXForgeNiagaraModuleInputOperations.h"
#include "VFXForgeNiagaraRendererOperations.h"
#include "VFXForgeNiagaraStructureOperations.h"
#include "VFXForgeNiagaraToolset.h"
#include "VFXForgeToolRegistry.h"
#include <limits>

namespace
{
const TCHAR* ReadTool = TEXT("read_niagara_gpu_sim_cache");
const TCHAR* ConfigTool = TEXT("set_niagara_emitter_simulation");
const TCHAR* HandleName = TEXT("GpuReadEmitter");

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

bool SchemaHasProperty(const TSharedPtr<FJsonObject>* Entry, const TCHAR* Field)
{
	const TSharedPtr<FJsonObject>* Schema = nullptr;
	const TSharedPtr<FJsonObject>* Properties = nullptr;
	return Entry && (*Entry)->TryGetObjectField(TEXT("input_schema"), Schema) && Schema
		&& (*Schema)->TryGetObjectField(TEXT("properties"), Properties) && Properties
		&& (*Properties)->HasField(Field);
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

const TSharedPtr<FJsonObject>* FindTool(const TSharedRef<FJsonObject>& Describe, const TCHAR* Name)
{
	const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
	if (!Describe->TryGetArrayField(TEXT("tools"), Tools) || !Tools)
	{
		return nullptr;
	}
	for (const TSharedPtr<FJsonValue>& Value : *Tools)
	{
		const TSharedPtr<FJsonObject>* Tool = nullptr;
		FString ToolName;
		if (Value.IsValid() && Value->TryGetObject(Tool) && Tool && (*Tool)->TryGetStringField(TEXT("name"), ToolName) && ToolName == Name)
		{
			return Tool;
		}
	}
	return nullptr;
}

void AcceptGate(FVFXForgeToolRegistry& Registry)
{
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda(
		[](const FString& AnalysisId, const FString&, const FString&, TSharedPtr<FJsonObject>& OutResult) -> bool
		{
			if (AnalysisId == TEXT("gpu-readback-test"))
			{
				return true;
			}
			OutResult = MakeShared<FJsonObject>();
			OutResult->SetBoolField(TEXT("success"), false);
			OutResult->SetStringField(TEXT("error_code"), TEXT("KNOWLEDGE_GATE_REQUIRED"));
			OutResult->SetStringField(TEXT("error_message"), TEXT("Refused by the test validator."));
			return false;
		}));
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

bool CreateBlankStack(FAutomationTestBase& Test, const FString& Folder, FString& OutSystemPath, UNiagaraSystem*& OutSystem, UNiagaraEmitter*& OutEmitter)
{
	TSharedRef<FJsonObject> CreateSys = MakeShared<FJsonObject>();
	CreateSys->SetStringField(TEXT("asset_path"), Folder / TEXT("NS_GpuRead"));
	CreateSys->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> SysResult;
	if (!FVFXForgeNiagaraStructureOperations::CreateSystem(CreateSys, SysResult) || !Succeeded(SysResult))
	{
		Test.AddError(TEXT("CreateSystem failed."));
		return false;
	}
	SysResult->TryGetStringField(TEXT("asset_path"), OutSystemPath);
	OutSystem = LoadObject<UNiagaraSystem>(nullptr, *OutSystemPath);

	TSharedRef<FJsonObject> CreateEmit = MakeShared<FJsonObject>();
	CreateEmit->SetStringField(TEXT("asset_path"), Folder / TEXT("NE_GpuRead"));
	CreateEmit->SetBoolField(TEXT("add_default_modules_and_renderer"), false);
	CreateEmit->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> EmitResult;
	if (!FVFXForgeNiagaraStructureOperations::CreateEmitter(CreateEmit, EmitResult) || !Succeeded(EmitResult))
	{
		Test.AddError(TEXT("CreateEmitter failed."));
		return false;
	}
	FString EmitterPath;
	EmitResult->TryGetStringField(TEXT("asset_path"), EmitterPath);
	OutEmitter = LoadObject<UNiagaraEmitter>(nullptr, *EmitterPath);

	TSharedRef<FJsonObject> AddEmit = MakeShared<FJsonObject>();
	AddEmit->SetStringField(TEXT("asset_path"), OutSystemPath);
	AddEmit->SetStringField(TEXT("source_emitter_path"), EmitterPath);
	AddEmit->SetStringField(TEXT("emitter_name"), HandleName);
	AddEmit->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> AddResult;
	if (!FVFXForgeNiagaraStructureOperations::AddEmitter(AddEmit, AddResult) || !Succeeded(AddResult) || !OutSystem)
	{
		Test.AddError(TEXT("AddEmitter failed."));
		return false;
	}
	return true;
}

bool FindInputName(const FString& SystemPath, const TCHAR* Stage, const TCHAR* Module, const TCHAR* Display, FString& OutName)
{
	FVFXForgeNiagaraInspection::FModuleInputQuery Query;
	Query.AssetPath = SystemPath;
	Query.EmitterName = HandleName;
	Query.StageLabel = Stage;
	Query.ModuleName = Module;
	Query.MaxInputsPerModule = 200;
	TSharedPtr<FJsonObject> Result;
	if (!FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Result) || !Result.IsValid())
	{
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Emitters = nullptr;
	if (!Result->TryGetArrayField(TEXT("emitters"), Emitters) || !Emitters)
	{
		return false;
	}
	int32 Matches = 0;
	for (const TSharedPtr<FJsonValue>& EmitterValue : *Emitters)
	{
		const TSharedPtr<FJsonObject>* Emitter = nullptr;
		if (!EmitterValue.IsValid() || !EmitterValue->TryGetObject(Emitter) || !Emitter)
		{
			continue;
		}
		const TArray<TSharedPtr<FJsonValue>>* Stages = nullptr;
		if (!(*Emitter)->TryGetArrayField(TEXT("stages"), Stages) || !Stages)
		{
			continue;
		}
		for (const TSharedPtr<FJsonValue>& StageValue : *Stages)
		{
			const TSharedPtr<FJsonObject>* StageObject = nullptr;
			if (!StageValue.IsValid() || !StageValue->TryGetObject(StageObject) || !StageObject)
			{
				continue;
			}
			const TArray<TSharedPtr<FJsonValue>>* Modules = nullptr;
			if (!(*StageObject)->TryGetArrayField(TEXT("modules"), Modules) || !Modules)
			{
				continue;
			}
			for (const TSharedPtr<FJsonValue>& ModuleValue : *Modules)
			{
				const TSharedPtr<FJsonObject>* ModuleObject = nullptr;
				if (!ModuleValue.IsValid() || !ModuleValue->TryGetObject(ModuleObject) || !ModuleObject)
				{
					continue;
				}
				const TArray<TSharedPtr<FJsonValue>>* Inputs = nullptr;
				if (!(*ModuleObject)->TryGetArrayField(TEXT("inputs"), Inputs) || !Inputs)
				{
					continue;
				}
				for (const TSharedPtr<FJsonValue>& InputValue : *Inputs)
				{
					const TSharedPtr<FJsonObject>* Input = nullptr;
					FString DisplayName;
					FString Name;
					if (!InputValue.IsValid() || !InputValue->TryGetObject(Input) || !Input
						|| !(*Input)->TryGetStringField(TEXT("display_name"), DisplayName)
						|| DisplayName != Display
						|| !(*Input)->TryGetStringField(TEXT("name"), Name) || Name.IsEmpty())
					{
						continue;
					}
					++Matches;
					OutName = Name;
				}
			}
		}
	}
	return Matches == 1;
}

bool SetInput(const FString& SystemPath, const TCHAR* Stage, const TCHAR* Module, const FString& InputName, const TCHAR* InputType, const TSharedPtr<FJsonValue>& Value)
{
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), SystemPath);
	Input->SetStringField(TEXT("emitter_name"), HandleName);
	Input->SetStringField(TEXT("stage"), Stage);
	Input->SetStringField(TEXT("module_name"), Module);
	Input->SetStringField(TEXT("input_name"), InputName);
	Input->SetStringField(TEXT("input_type"), InputType);
	Input->SetField(TEXT("value"), Value);
	Input->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> Result;
	return FVFXForgeNiagaraModuleInputOperations::SetModuleInput(Input, Result) && Succeeded(Result);
}

struct FState
{
	ENiagaraSimTarget Target = ENiagaraSimTarget::CPUSim;
	ENiagaraEmitterCalculateBoundMode Mode{};
	FVector BoundsMin = FVector::ZeroVector;
	FVector BoundsMax = FVector::ZeroVector;
	bool bSystemFixed = false;
	FVector SystemMin = FVector::ZeroVector;
	FVector SystemMax = FVector::ZeroVector;
	bool bDirty = false;
};

bool CaptureState(UNiagaraSystem* System, FState& Out)
{
	if (!System || System->GetEmitterHandles().Num() != 1)
	{
		return false;
	}
	const FVersionedNiagaraEmitterData* Data = System->GetEmitterHandles()[0].GetEmitterData();
	if (!Data)
	{
		return false;
	}
	Out.Target = Data->SimTarget;
	Out.Mode = Data->CalculateBoundsMode;
	Out.BoundsMin = Data->FixedBounds.Min;
	Out.BoundsMax = Data->FixedBounds.Max;
	Out.bSystemFixed = System->bFixedBounds;
	const FBox SystemBounds = System->GetFixedBounds();
	Out.SystemMin = SystemBounds.Min;
	Out.SystemMax = SystemBounds.Max;
	Out.bDirty = System->GetOutermost() && System->GetOutermost()->IsDirty();
	return true;
}

bool SameState(const FState& Left, const FState& Right)
{
	return Left.Target == Right.Target
		&& Left.Mode == Right.Mode
		&& Left.bSystemFixed == Right.bSystemFixed
		&& Left.bDirty == Right.bDirty
		&& Left.BoundsMin.Equals(Right.BoundsMin, 0.0)
		&& Left.BoundsMax.Equals(Right.BoundsMax, 0.0)
		&& Left.SystemMin.Equals(Right.SystemMin, 0.0)
		&& Left.SystemMax.Equals(Right.SystemMax, 0.0);
}

TSharedRef<FJsonObject> ReadRequest(const FString& SystemPath, const TCHAR* Emitter)
{
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), SystemPath);
	Input->SetStringField(TEXT("emitter_name"), Emitter);
	Input->SetNumberField(TEXT("dt"), 1.0 / 30.0);
	Input->SetNumberField(TEXT("step_count"), 20.0);
	Input->SetNumberField(TEXT("max_rows"), 64.0);
	return Input;
}

bool FiniteRow(const TSharedPtr<FJsonObject>& Row)
{
	const TSharedPtr<FJsonObject>* Position = nullptr;
	const TSharedPtr<FJsonObject>* Velocity = nullptr;
	double X = 0.0;
	double Y = 0.0;
	double Z = 0.0;
	double Vx = 0.0;
	double Vy = 0.0;
	double Vz = 0.0;
	double Age = 0.0;
	double Lifetime = 0.0;
	if (!Row.IsValid()
		|| !Row->TryGetObjectField(TEXT("position"), Position) || !Position
		|| !(*Position)->TryGetNumberField(TEXT("x"), X) || !(*Position)->TryGetNumberField(TEXT("y"), Y) || !(*Position)->TryGetNumberField(TEXT("z"), Z)
		|| !Row->TryGetObjectField(TEXT("velocity"), Velocity) || !Velocity
		|| !(*Velocity)->TryGetNumberField(TEXT("x"), Vx) || !(*Velocity)->TryGetNumberField(TEXT("y"), Vy) || !(*Velocity)->TryGetNumberField(TEXT("z"), Vz)
		|| !Row->TryGetNumberField(TEXT("age"), Age) || !Row->TryGetNumberField(TEXT("lifetime"), Lifetime))
	{
		return false;
	}
	return FMath::IsFinite(X) && FMath::IsFinite(Y) && FMath::IsFinite(Z)
		&& FMath::IsFinite(Vx) && FMath::IsFinite(Vy) && FMath::IsFinite(Vz)
		&& FMath::IsFinite(Age) && FMath::IsFinite(Lifetime);
}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraGpuSimCacheCaptureTest,
	"VFXForge.Niagara.GpuSimCacheCapture",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraGpuSimCacheCaptureTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FVFXForgeNiagaraToolset Toolset;
	FVFXForgeToolRegistry Registry;
	Toolset.RegisterTools(Registry);
	AcceptGate(Registry);

	const TSharedRef<FJsonObject> Describe = Registry.DescribeToolset(TEXT("Niagara"));
	const TSharedPtr<FJsonObject>* ReadEntry = FindTool(Describe, ReadTool);
	if (!ReadEntry)
	{
		AddError(TEXT("read_niagara_gpu_sim_cache is not registered."));
		return false;
	}
	bool bGated = true;
	(*ReadEntry)->TryGetBoolField(TEXT("requires_knowledge_gate"), bGated);
	TestFalse(TEXT("GPU SimCache read is not knowledge gated"), bGated);
	// NSchema omits asset_path from required and adds system_path so either alias is legal.
	// It does not emit anyOf. Missing both paths is refused at execution.
	TestTrue(TEXT("asset_path is an accepted property"), SchemaHasProperty(ReadEntry, TEXT("asset_path")));
	TestTrue(TEXT("system_path alias is an accepted property"), SchemaHasProperty(ReadEntry, TEXT("system_path")));
	TestFalse(TEXT("asset_path is not top-level required"), SchemaRequires(ReadEntry, TEXT("asset_path")));
	TestFalse(TEXT("system_path is not top-level required"), SchemaRequires(ReadEntry, TEXT("system_path")));
	TestTrue(TEXT("emitter_name is required"), SchemaRequires(ReadEntry, TEXT("emitter_name")));
	TestTrue(TEXT("dt is required"), SchemaRequires(ReadEntry, TEXT("dt")));
	TestTrue(TEXT("step_count is required"), SchemaRequires(ReadEntry, TEXT("step_count")));
	TestTrue(TEXT("max_rows is an accepted property"), SchemaHasProperty(ReadEntry, TEXT("max_rows")));
	TestFalse(TEXT("max_rows is optional"), SchemaRequires(ReadEntry, TEXT("max_rows")));

	const FString Folder = FString::Printf(TEXT("/Game/VFXForge/Tests/GpuRead_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	FString SystemPath;
	UNiagaraSystem* System = nullptr;
	UNiagaraEmitter* Emitter = nullptr;
	if (!CreateBlankStack(*this, Folder, SystemPath, System, Emitter))
	{
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}
	const TCHAR* Modules[][2] = {
		{ TEXT("EmitterUpdate"), TEXT("/Niagara/Modules/Emitter/EmitterState.EmitterState") },
		{ TEXT("EmitterUpdate"), TEXT("/Niagara/Modules/Emitter/SpawnRate.SpawnRate") },
		{ TEXT("ParticleUpdate"), TEXT("/Niagara/Modules/Update/Lifetime/ParticleState.ParticleState") },
		{ TEXT("ParticleUpdate"), TEXT("/Niagara/Modules/Solvers/SolveForcesAndVelocity.SolveForcesAndVelocity") },
		{ TEXT("ParticleSpawn"), TEXT("/Niagara/Modules/Spawn/Initialization/V2/InitializeParticle.InitializeParticle") },
	};
	for (const TCHAR* const* Module : Modules)
	{
		TSharedRef<FJsonObject> Add = MakeShared<FJsonObject>();
		Add->SetStringField(TEXT("asset_path"), SystemPath);
		Add->SetStringField(TEXT("emitter_name"), HandleName);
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
	Renderer->SetStringField(TEXT("emitter_name"), HandleName);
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
	FString SpawnName;
	FString LifetimeModeName;
	FString LifetimeName;
	if (!FindInputName(SystemPath, TEXT("EmitterUpdate"), TEXT("SpawnRate"), TEXT("SpawnRate"), SpawnName)
		|| SpawnName != TEXT("Module.SpawnRate")
		|| !SetInput(SystemPath, TEXT("EmitterUpdate"), TEXT("SpawnRate"), SpawnName, TEXT("float"), MakeShared<FJsonValueNumber>(60.0))
		|| !FindInputName(SystemPath, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime Mode"), LifetimeModeName)
		|| !SetInput(SystemPath, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), LifetimeModeName, TEXT("enum"), MakeShared<FJsonValueString>(TEXT("Direct Set")))
		|| !FindInputName(SystemPath, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime"), LifetimeName)
		|| !SetInput(SystemPath, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), LifetimeName, TEXT("float"), MakeShared<FJsonValueNumber>(5.0)))
	{
		AddError(TEXT("SpawnRate or Lifetime setup failed."));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}

	FState Before;
	if (!CaptureState(System, Before))
	{
		AddError(TEXT("Could not snapshot the CPU fixture."));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}

	auto ExpectUnchanged = [this, System, &Before](const TCHAR* Label) -> bool
	{
		FState After;
		if (!CaptureState(System, After) || !SameState(Before, After))
		{
			AddError(FString::Printf(TEXT("%s changed emitter, bounds, or dirty state."), Label));
			return false;
		}
		return true;
	};

	TSharedPtr<FJsonObject> Result;
	TSharedRef<FJsonObject> MissingPath = MakeShared<FJsonObject>();
	MissingPath->SetStringField(TEXT("emitter_name"), HandleName);
	MissingPath->SetNumberField(TEXT("dt"), 1.0 / 30.0);
	MissingPath->SetNumberField(TEXT("step_count"), 20.0);
	TestFalse(TEXT("missing asset path is refused"), Registry.ExecuteTool(TEXT("Niagara"), ReadTool, MissingPath, Result));
	TestEqual(TEXT("missing asset path code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));
	if (!ExpectUnchanged(TEXT("missing asset path")))
	{
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}

	TSharedRef<FJsonObject> BoolDt = ReadRequest(SystemPath, HandleName);
	BoolDt->SetBoolField(TEXT("dt"), true);
	TestFalse(TEXT("boolean dt is refused"), Registry.ExecuteTool(TEXT("Niagara"), ReadTool, BoolDt, Result));
	TestEqual(TEXT("boolean dt code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));
	if (!ExpectUnchanged(TEXT("boolean dt")))
	{
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}

	TSharedRef<FJsonObject> NanDt = ReadRequest(SystemPath, HandleName);
	NanDt->SetNumberField(TEXT("dt"), std::numeric_limits<double>::quiet_NaN());
	TestFalse(TEXT("non-finite dt is refused"), Registry.ExecuteTool(TEXT("Niagara"), ReadTool, NanDt, Result));
	TestEqual(TEXT("non-finite dt code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));
	if (!ExpectUnchanged(TEXT("non-finite dt")))
	{
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}

	TSharedRef<FJsonObject> Fraction = ReadRequest(SystemPath, HandleName);
	Fraction->SetNumberField(TEXT("step_count"), 1.5);
	TestFalse(TEXT("fractional step_count is refused"), Registry.ExecuteTool(TEXT("Niagara"), ReadTool, Fraction, Result));
	TestEqual(TEXT("fractional step_count code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));
	if (!ExpectUnchanged(TEXT("fractional step_count")))
	{
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}

	TSharedRef<FJsonObject> OverCap = ReadRequest(SystemPath, HandleName);
	OverCap->SetNumberField(TEXT("step_count"), 241.0);
	TestFalse(TEXT("step_count over cap (240) is refused"), Registry.ExecuteTool(TEXT("Niagara"), ReadTool, OverCap, Result));
	TestEqual(TEXT("over-cap code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));
	if (!ExpectUnchanged(TEXT("over-cap step_count")))
	{
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}

	TSharedRef<FJsonObject> OverDuration = ReadRequest(SystemPath, HandleName);
	OverDuration->SetNumberField(TEXT("dt"), 1.0 / 15.0);
	OverDuration->SetNumberField(TEXT("step_count"), 121.0);
	TestFalse(TEXT("step_count * dt over 8s is refused"), Registry.ExecuteTool(TEXT("Niagara"), ReadTool, OverDuration, Result));
	TestEqual(TEXT("over-duration code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	TSharedRef<FJsonObject> OverRows = ReadRequest(SystemPath, HandleName);
	OverRows->SetNumberField(TEXT("max_rows"), 513.0);
	TestFalse(TEXT("max_rows over 512 is refused"), Registry.ExecuteTool(TEXT("Niagara"), ReadTool, OverRows, Result));
	TestEqual(TEXT("over-rows code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	TSharedRef<FJsonObject> Missing = ReadRequest(SystemPath, TEXT("NotAnEmitter"));
	TestFalse(TEXT("missing emitter is refused"), Registry.ExecuteTool(TEXT("Niagara"), ReadTool, Missing, Result));
	TestEqual(TEXT("missing emitter code"), ErrorCode(Result), FString(TEXT("EMITTER_NOT_FOUND")));
	if (!ExpectUnchanged(TEXT("missing emitter")))
	{
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}

	TSharedRef<FJsonObject> CpuRead = ReadRequest(SystemPath, HandleName);
	TestFalse(TEXT("CPU emitter is refused"), Registry.ExecuteTool(TEXT("Niagara"), ReadTool, CpuRead, Result));
	TestEqual(TEXT("CPU emitter code"), ErrorCode(Result), FString(TEXT("NOT_GPU")));
	if (!ExpectUnchanged(TEXT("CPU read")))
	{
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}

	TSharedRef<FJsonObject> Gpu = MakeShared<FJsonObject>();
	Gpu->SetStringField(TEXT("asset_path"), SystemPath);
	Gpu->SetStringField(TEXT("emitter_name"), HandleName);
	Gpu->SetStringField(TEXT("sim_target"), TEXT("GPUComputeSim"));
	Gpu->SetStringField(TEXT("analysis_id"), TEXT("gpu-readback-test"));
	TSharedRef<FJsonObject> Min = MakeShared<FJsonObject>();
	TSharedRef<FJsonObject> Max = MakeShared<FJsonObject>();
	Min->SetNumberField(TEXT("x"), -500.0);
	Min->SetNumberField(TEXT("y"), -500.0);
	Min->SetNumberField(TEXT("z"), -500.0);
	Max->SetNumberField(TEXT("x"), 500.0);
	Max->SetNumberField(TEXT("y"), 500.0);
	Max->SetNumberField(TEXT("z"), 500.0);
	Gpu->SetObjectField(TEXT("min"), Min);
	Gpu->SetObjectField(TEXT("max"), Max);
	Gpu->SetBoolField(TEXT("apply_system_fixed_bounds"), true);
	Gpu->SetBoolField(TEXT("save_asset"), false);
	if (!Registry.ExecuteTool(TEXT("Niagara"), ConfigTool, Gpu, Result) || !Succeeded(Result))
	{
		AddError(FString::Printf(TEXT("GPU configuration failed: %s"), *ErrorCode(Result)));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}
	bool bHealthy = false;
	bool bPending = true;
	const TSharedPtr<FJsonObject>* GpuScript = nullptr;
	FString Status;
	bool bCanRun = false;
	bool bReady = false;
	const UEnum* StatusEnum = StaticEnum<ENiagaraScriptCompileStatus>();
	const FString UpToDate = StatusEnum
		? StatusEnum->GetNameStringByValue(static_cast<int64>(ENiagaraScriptCompileStatus::NCS_UpToDate))
		: FString();
	if (UpToDate.IsEmpty()
		|| !Result->TryGetBoolField(TEXT("compile_healthy"), bHealthy) || !bHealthy
		|| !Result->TryGetBoolField(TEXT("outstanding_compilation"), bPending) || bPending
		|| !Result->TryGetObjectField(TEXT("gpu_script"), GpuScript) || !GpuScript
		|| !(*GpuScript)->TryGetStringField(TEXT("status"), Status) || Status != UpToDate
		|| !(*GpuScript)->TryGetBoolField(TEXT("can_be_run_on_gpu"), bCanRun) || !bCanRun
		|| !(*GpuScript)->TryGetBoolField(TEXT("is_ready_to_run"), bReady) || !bReady)
	{
		AddError(TEXT("GPU configuration did not report a strict ready shader."));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}

	FString ConfigHandle;
	FString ConfigAsset;
	if (!Result->TryGetStringField(TEXT("emitter_handle_id"), ConfigHandle) || ConfigHandle.IsEmpty()
		|| !Result->TryGetStringField(TEXT("asset_path"), ConfigAsset) || ConfigAsset != SystemPath)
	{
		AddError(TEXT("GPU configuration did not return the requested asset path and a handle id."));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}
	TSharedRef<FJsonObject> Capture = ReadRequest(SystemPath, HandleName);
	if (!Registry.ExecuteTool(TEXT("Niagara"), ReadTool, Capture, Result) || !Succeeded(Result))
	{
		double PositionCount = -1.0;
		double VelocityCount = -1.0;
		double AgeCount = -1.0;
		double LifetimeCount = -1.0;
		double InstanceCount = -1.0;
		const bool bHasCounts = Result.IsValid();
		if (bHasCounts)
		{
			Result->TryGetNumberField(TEXT("position_count"), PositionCount);
			Result->TryGetNumberField(TEXT("velocity_count"), VelocityCount);
			Result->TryGetNumberField(TEXT("age_count"), AgeCount);
			Result->TryGetNumberField(TEXT("lifetime_count"), LifetimeCount);
			Result->TryGetNumberField(TEXT("instance_count"), InstanceCount);
		}
		AddError(FString::Printf(
			TEXT("GPU SimCache capture failed: %s. instance_count=%g position_count=%g velocity_count=%g age_count=%g lifetime_count=%g"),
			*ErrorCode(Result), InstanceCount, PositionCount, VelocityCount, AgeCount, LifetimeCount));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}
	double FrameIndex = -1.0;
	double NumFrames = 0.0;
	double Steps = 0.0;
	double StepsCompleted = 0.0;
	double Dt = 0.0;
	double SimulatedTime = 0.0;
	double Count = 0.0;
	double RowsReturned = -1.0;
	double MaxRows = 0.0;
	FString ReportedAsset;
	FString ReportedEmitter;
	FString ReportedHandle;
	bool bTruncated = true;
	bool bFull = false;
	bool bPersistent = true;
	bool bLocalToWorld = true;
	bool bCleanup = false;
	bool bDispatch = false;
	bool bSaved = true;
	bool bPreserved = false;
	bool bFlushInterruptible = true;
	bool bLocalSpace = false;
	const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
	const bool bLocalSpacePresent = Result->TryGetBoolField(TEXT("local_space"), bLocalSpace);
	if (!Result->TryGetNumberField(TEXT("frame_index"), FrameIndex) || FrameIndex != 0.0
		|| !Result->TryGetNumberField(TEXT("num_frames"), NumFrames) || NumFrames != 1.0
		|| !Result->TryGetNumberField(TEXT("step_count"), Steps) || Steps != 20.0
		|| !Result->TryGetNumberField(TEXT("steps_completed"), StepsCompleted) || StepsCompleted != 20.0
		|| !Result->TryGetNumberField(TEXT("dt"), Dt) || Dt != (1.0 / 30.0)
		|| !Result->TryGetNumberField(TEXT("simulated_time"), SimulatedTime) || SimulatedTime != (20.0 * (1.0 / 30.0))
		|| !Result->TryGetNumberField(TEXT("max_rows"), MaxRows) || MaxRows != 64.0
		|| !Result->TryGetStringField(TEXT("asset_path"), ReportedAsset) || ReportedAsset != SystemPath
		|| !Result->TryGetStringField(TEXT("emitter_name"), ReportedEmitter) || ReportedEmitter != HandleName
		|| !Result->TryGetStringField(TEXT("emitter_handle_id"), ReportedHandle) || ReportedHandle != ConfigHandle
		|| !Result->TryGetNumberField(TEXT("instance_count"), Count) || Count <= 0.0 || Count > 64.0
		|| !Result->TryGetNumberField(TEXT("rows_returned"), RowsReturned) || RowsReturned != Count
		|| !Result->TryGetBoolField(TEXT("truncated"), bTruncated) || bTruncated
		|| !Result->TryGetBoolField(TEXT("full_population"), bFull) || !bFull
		|| !Result->TryGetBoolField(TEXT("row_index_is_persistent_id"), bPersistent) || bPersistent
		|| !Result->TryGetBoolField(TEXT("position_local_to_world_applied"), bLocalToWorld) || bLocalToWorld
		|| !bLocalSpacePresent
		|| !Result->TryGetBoolField(TEXT("cleanup_ok"), bCleanup) || !bCleanup
		|| !Result->TryGetBoolField(TEXT("gpu_dispatch"), bDispatch) || !bDispatch
		|| !Result->TryGetBoolField(TEXT("saved"), bSaved) || bSaved
		|| !Result->TryGetBoolField(TEXT("target_preserved"), bPreserved) || !bPreserved
		|| !Result->TryGetBoolField(TEXT("bounds_preserved"), bPreserved) || !bPreserved
		|| !Result->TryGetBoolField(TEXT("system_bounds_preserved"), bPreserved) || !bPreserved
		|| !Result->TryGetBoolField(TEXT("package_dirty_unchanged"), bPreserved) || !bPreserved
		|| !Result->TryGetBoolField(TEXT("flush_interruptible"), bFlushInterruptible) || bFlushInterruptible
		|| !Result->TryGetArrayField(TEXT("rows"), Rows) || !Rows
		|| Rows->Num() <= 0
		|| RowsReturned != static_cast<double>(Rows->Num()))
	{
		AddError(FString::Printf(
			TEXT("GPU SimCache response missed the full small-fixture contract. asset=%s emitter=%s handle=%s count=%g rows_returned=%g truncated=%s full=%s steps_completed=%g dt=%g frame=%g"),
			*ReportedAsset, *ReportedEmitter, *ReportedHandle, Count, RowsReturned,
			bTruncated ? TEXT("true") : TEXT("false"), bFull ? TEXT("true") : TEXT("false"),
			StepsCompleted, Dt, FrameIndex));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}
	for (const TSharedPtr<FJsonValue>& RowValue : *Rows)
	{
		const TSharedPtr<FJsonObject>* Row = nullptr;
		if (!RowValue.IsValid() || !RowValue->TryGetObject(Row) || !Row || !FiniteRow(*Row))
		{
			AddError(TEXT("A returned GPU row is missing or not finite."));
			ReleaseAsset(System);
			ReleaseAsset(Emitter);
			return false;
		}
	}
	if (System->GetEmitterHandles().Num() != 1 || !System->GetEmitterHandles()[0].GetEmitterData()
		|| System->GetEmitterHandles()[0].GetEmitterData()->SimTarget != ENiagaraSimTarget::GPUComputeSim)
	{
		AddError(TEXT("Capture changed the emitter off GPUComputeSim."));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}
	const auto* Metrics = &Result->GetObjectField(TEXT("population_metrics"));
	TestTrue(TEXT("GPU full population statistics measured before row truncation"), (*Metrics)->GetBoolField(TEXT("full_population_measured")));
	TestEqual(TEXT("GPU metrics count equals cache count"), (*Metrics)->GetNumberField(TEXT("population_count")), Count);
	TestTrue(TEXT("Actual controller age is measured"), Result->HasTypedField<EJson::Number>(TEXT("actual_system_age")));

	const TSharedPtr<FJsonObject>* SummaryStats = nullptr;
	TestTrue(TEXT("summary_stats object is present"), Result->TryGetObjectField(TEXT("summary_stats"), SummaryStats) && SummaryStats && SummaryStats->IsValid());
	if (SummaryStats && SummaryStats->IsValid())
	{
		TestEqual(TEXT("summary_stats.total_particles equals instance_count"), (*SummaryStats)->GetNumberField(TEXT("total_particles")), Count);
		TestTrue(TEXT("summary_stats.bbox_min present"), (*SummaryStats)->HasTypedField<EJson::Object>(TEXT("bbox_min")));
		TestTrue(TEXT("summary_stats.bbox_max present"), (*SummaryStats)->HasTypedField<EJson::Object>(TEXT("bbox_max")));
		const TSharedPtr<FJsonObject>* ZPct = nullptr;
		const TSharedPtr<FJsonObject>* SpeedPct = nullptr;
		TestTrue(TEXT("summary_stats.z_percentiles present"), (*SummaryStats)->TryGetObjectField(TEXT("z_percentiles"), ZPct) && ZPct && ZPct->IsValid());
		if (ZPct && ZPct->IsValid())
		{
			TestTrue(TEXT("z_percentiles has p10/p50/p90/p95"),
				(*ZPct)->HasTypedField<EJson::Number>(TEXT("p10"))
				&& (*ZPct)->HasTypedField<EJson::Number>(TEXT("p50"))
				&& (*ZPct)->HasTypedField<EJson::Number>(TEXT("p90"))
				&& (*ZPct)->HasTypedField<EJson::Number>(TEXT("p95")));
		}
		TestTrue(TEXT("summary_stats.speed_percentiles present"), (*SummaryStats)->TryGetObjectField(TEXT("speed_percentiles"), SpeedPct) && SpeedPct && SpeedPct->IsValid());
		if (SpeedPct && SpeedPct->IsValid())
		{
			TestTrue(TEXT("speed_percentiles has p10/p50/p90"),
				(*SpeedPct)->HasTypedField<EJson::Number>(TEXT("p10"))
				&& (*SpeedPct)->HasTypedField<EJson::Number>(TEXT("p50"))
				&& (*SpeedPct)->HasTypedField<EJson::Number>(TEXT("p90")));
		}
		double Calm5 = -1.0, Calm15 = -1.0;
		TestTrue(TEXT("calm_speed_fraction_lt_5cms in [0,1]"),
			(*SummaryStats)->TryGetNumberField(TEXT("calm_speed_fraction_lt_5cms"), Calm5) && Calm5 >= 0.0 && Calm5 <= 1.0);
		TestTrue(TEXT("calm_speed_fraction_lt_15cms in [0,1]"),
			(*SummaryStats)->TryGetNumberField(TEXT("calm_speed_fraction_lt_15cms"), Calm15) && Calm15 >= 0.0 && Calm15 <= 1.0);
		TestTrue(TEXT("calm_speed_fraction_lt_5cms <= calm_speed_fraction_lt_15cms"), Calm5 <= Calm15);
	}

	// Verify omitted max_rows defaults to 64 and summary_stats covers full population even when max_rows=1.
	TSharedRef<FJsonObject> TruncatedCapture = MakeShared<FJsonObject>();
	TruncatedCapture->SetStringField(TEXT("asset_path"), SystemPath);
	TruncatedCapture->SetStringField(TEXT("emitter_name"), HandleName);
	TruncatedCapture->SetNumberField(TEXT("dt"), 1.0 / 30.0);
	TruncatedCapture->SetNumberField(TEXT("step_count"), 20.0);
	TruncatedCapture->SetNumberField(TEXT("max_rows"), 1.0);
	TSharedPtr<FJsonObject> TruncResult;
	if (TestTrue(TEXT("max_rows=1 GPU capture succeeds"), Registry.ExecuteTool(TEXT("Niagara"), ReadTool, TruncatedCapture, TruncResult) && Succeeded(TruncResult)))
	{
		TestEqual(TEXT("rows_returned is capped at 1"), TruncResult->GetNumberField(TEXT("rows_returned")), 1.0);
		const TSharedPtr<FJsonObject>* TruncStats = nullptr;
		if (TestTrue(TEXT("summary_stats present on truncated capture"), TruncResult->TryGetObjectField(TEXT("summary_stats"), TruncStats) && TruncStats && TruncStats->IsValid()))
		{
			TestEqual(TEXT("summary_stats.total_particles is not truncated at max_rows"),
				(*TruncStats)->GetNumberField(TEXT("total_particles")), TruncResult->GetNumberField(TEXT("instance_count")));
		}
	}
	TSharedRef<FJsonObject> AuditRequest = MakeShared<FJsonObject>();
	AuditRequest->SetStringField(TEXT("asset_path"), SystemPath); AuditRequest->SetStringField(TEXT("emitter_name"), HandleName);
	AuditRequest->SetStringField(TEXT("expected_emitter_handle_id"), ConfigHandle);
	TSharedPtr<FJsonObject> AuditResult;
	FState BeforeAudit;
	if (!CaptureState(System, BeforeAudit)) { ReleaseAsset(System); ReleaseAsset(Emitter); return false; }
	if (!TestTrue(TEXT("Native GPU audit returns a receipt"), VFXForgeNiagaraSimulationAudit::Audit(AuditRequest, AuditResult))) { ReleaseAsset(System); ReleaseAsset(Emitter); return false; }
	TestTrue(TEXT("Two native samples captured"), AuditResult->GetBoolField(TEXT("all_samples_captured")));
	TestTrue(TEXT("Actual system age verifies 0.5 and 1.0 seconds"), AuditResult->GetBoolField(TEXT("requested_ages_verified")));
	TestFalse(TEXT("No fictional continuous cohort claim"), AuditResult->GetBoolField(TEXT("same_particle_cohort")));
	TestFalse(TEXT("No coverage claim"), AuditResult->GetBoolField(TEXT("screen_coverage_measured")));
	TestEqual(TEXT("Default sample count"), AuditResult->GetArrayField(TEXT("samples")).Num(), 2);
	for (const auto& Sample : AuditResult->GetArrayField(TEXT("samples")))
	{
		const auto Frame = Sample->AsObject();
		TestTrue(TEXT("Summary uses complete native population even with one raw row"), Frame->GetObjectField(TEXT("population_metrics"))->GetBoolField(TEXT("full_population_measured")));
		TestEqual(TEXT("Native population count matches summary"), Frame->GetObjectField(TEXT("population_metrics"))->GetNumberField(TEXT("population_count")), Frame->GetNumberField(TEXT("instance_count")));
		TestTrue(TEXT("Owned preview cleanup"), Frame->GetBoolField(TEXT("cleanup_ok")));
	}
	FState AfterAudit;
	if (!CaptureState(System, AfterAudit) || !SameState(BeforeAudit, AfterAudit)) { AddError(TEXT("GPU audit changed the ready GPU fixture state.")); ReleaseAsset(System); ReleaseAsset(Emitter); return false; }

	ReleaseAsset(System);
	ReleaseAsset(Emitter);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraGpuSimCacheUnsafeTaskContextTest,
	"VFXForge.Niagara.GpuSimCacheUnsafeTaskContext",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraGpuSimCacheUnsafeTaskContextTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	// ProcessThreadUntilIdle requires the caller to already be this named thread (TaskGraph.cpp 1441–1447).
	if (!IsInGameThread())
	{
		AddError(TEXT("Unsafe-context test must start on the game thread."));
		return false;
	}
	if (FTaskGraphInterface::Get().IsThreadProcessingTasks(ENamedThreads::GameThread))
	{
		AddError(TEXT("This test is already inside the game-thread task pump, so the refusal cannot be isolated."));
		return false;
	}

	bool bRan = false;
	FGraphEventRef Done = FFunctionGraphTask::CreateAndDispatchWhenReady([&]()
	{
		bRan = true;
		if (!FTaskGraphInterface::Get().IsThreadProcessingTasks(ENamedThreads::GameThread))
		{
			AddError(TEXT("The dispatched GameThread task was not inside the named task pump."));
			return;
		}
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("asset_path"), TEXT("/Game/VFXForge/Tests/UnsafeContext_NotLoaded.UnsafeContext_NotLoaded"));
		Input->SetStringField(TEXT("emitter_name"), TEXT("GpuReadEmitter"));
		Input->SetNumberField(TEXT("dt"), 1.0 / 30.0);
		Input->SetNumberField(TEXT("step_count"), 20.0);
		TSharedPtr<FJsonObject> Result;
		TestFalse(TEXT("Named-task capture does not run"), FVFXForgeNiagaraGpuSimCache::Capture(Input, Result));
		bool bSuccess = true;
		bool bSaved = true;
		bool bDispatch = true;
		bool bCleanup = false;
		FString Code;
		FString Message;
		const bool bHasCleanup = Result.IsValid() && Result->TryGetBoolField(TEXT("cleanup_ok"), bCleanup);
		if (!Result.IsValid()
			|| !Result->TryGetBoolField(TEXT("success"), bSuccess) || bSuccess
			|| !Result->TryGetBoolField(TEXT("saved"), bSaved) || bSaved
			|| !Result->TryGetBoolField(TEXT("gpu_dispatch"), bDispatch) || bDispatch
			|| !Result->TryGetStringField(TEXT("error_code"), Code) || Code != TEXT("UNSAFE_TASKGRAPH_CONTEXT")
			|| !Result->TryGetStringField(TEXT("error_message"), Message)
			|| Message != TEXT("Synchronous preview cleanup cannot run inside a GameThread task.")
			|| (bHasCleanup && bCleanup)
			|| Result->HasField(TEXT("rows")))
		{
			AddError(TEXT("Named-task capture did not return the unsafe-context refusal."));
		}
	}, TStatId(), nullptr, ENamedThreads::GameThread);
	// WaitUntilTasksComplete retracts and runs the task before named waiting (TaskGraph.cpp 1472–1479).
	// ProcessThreadUntilIdle enters ProcessTasksUntilIdle, which holds RecursionGuard (TaskGraph.cpp 1441–1447, 700–705).
	FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
	if (!bRan || !Done.IsValid() || !Done->IsCompleted())
	{
		AddError(TEXT("The named-task pump did not finish the refusal body."));
		return false;
	}
	return true;
}

const TCHAR* BeginTool = TEXT("begin_niagara_gpu_sim_cache");
const TCHAR* PollTool = TEXT("poll_niagara_gpu_sim_cache");

TSharedRef<FJsonObject> QueueRequest()
{
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), TEXT("/Game/VFXForge/Tests/AsyncQueue_NotLoaded.AsyncQueue_NotLoaded"));
	Input->SetStringField(TEXT("emitter_name"), HandleName);
	Input->SetNumberField(TEXT("dt"), 1.0 / 30.0);
	Input->SetNumberField(TEXT("step_count"), 1.0);
	return Input;
}

FString FieldText(const TSharedPtr<FJsonObject>& Result, const TCHAR* Field)
{
	FString Value;
	if (Result.IsValid())
	{
		Result->TryGetStringField(Field, Value);
	}
	return Value;
}

bool BuildReadyGpuReadSystem(FAutomationTestBase& Test, FString& OutSystemPath, UNiagaraSystem*& OutSystem, UNiagaraEmitter*& OutEmitter)
{
	const FString Folder = FString::Printf(TEXT("/Game/VFXForge/Tests/GpuAsync_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	if (!CreateBlankStack(Test, Folder, OutSystemPath, OutSystem, OutEmitter))
	{
		return false;
	}
	const TCHAR* Modules[][2] = {
		{ TEXT("EmitterUpdate"), TEXT("/Niagara/Modules/Emitter/EmitterState.EmitterState") },
		{ TEXT("EmitterUpdate"), TEXT("/Niagara/Modules/Emitter/SpawnRate.SpawnRate") },
		{ TEXT("ParticleUpdate"), TEXT("/Niagara/Modules/Update/Lifetime/ParticleState.ParticleState") },
		{ TEXT("ParticleUpdate"), TEXT("/Niagara/Modules/Solvers/SolveForcesAndVelocity.SolveForcesAndVelocity") },
		{ TEXT("ParticleSpawn"), TEXT("/Niagara/Modules/Spawn/Initialization/V2/InitializeParticle.InitializeParticle") },
	};
	for (const TCHAR* const* Module : Modules)
	{
		TSharedRef<FJsonObject> Add = MakeShared<FJsonObject>();
		Add->SetStringField(TEXT("asset_path"), OutSystemPath);
		Add->SetStringField(TEXT("emitter_name"), HandleName);
		Add->SetStringField(TEXT("stage"), Module[0]);
		Add->SetStringField(TEXT("module_script_path"), Module[1]);
		Add->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> AddResult;
		if (!FVFXForgeNiagaraStructureOperations::AddModule(Add, AddResult) || !Succeeded(AddResult))
		{
			Test.AddError(FString::Printf(TEXT("Async fixture AddModule failed for %s"), Module[1]));
			return false;
		}
	}
	TSharedRef<FJsonObject> Renderer = MakeShared<FJsonObject>();
	Renderer->SetStringField(TEXT("asset_path"), OutSystemPath);
	Renderer->SetStringField(TEXT("emitter_name"), HandleName);
	Renderer->SetStringField(TEXT("renderer_type"), TEXT("sprite"));
	Renderer->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> RendererResult;
	if (!FVFXForgeNiagaraRendererOperations::AddRenderer(Renderer, RendererResult) || !Succeeded(RendererResult))
	{
		Test.AddError(TEXT("Async fixture AddRenderer failed."));
		return false;
	}
	FString SpawnName;
	FString LifetimeModeName;
	FString LifetimeName;
	if (!FindInputName(OutSystemPath, TEXT("EmitterUpdate"), TEXT("SpawnRate"), TEXT("SpawnRate"), SpawnName)
		|| SpawnName != TEXT("Module.SpawnRate")
		|| !SetInput(OutSystemPath, TEXT("EmitterUpdate"), TEXT("SpawnRate"), SpawnName, TEXT("float"), MakeShared<FJsonValueNumber>(60.0))
		|| !FindInputName(OutSystemPath, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime Mode"), LifetimeModeName)
		|| !SetInput(OutSystemPath, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), LifetimeModeName, TEXT("enum"), MakeShared<FJsonValueString>(TEXT("Direct Set")))
		|| !FindInputName(OutSystemPath, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), TEXT("Lifetime"), LifetimeName)
		|| !SetInput(OutSystemPath, TEXT("ParticleSpawn"), TEXT("InitializeParticle"), LifetimeName, TEXT("float"), MakeShared<FJsonValueNumber>(5.0)))
	{
		Test.AddError(TEXT("Async fixture SpawnRate or Lifetime setup failed."));
		return false;
	}

	FVFXForgeNiagaraToolset Toolset;
	FVFXForgeToolRegistry Registry;
	Toolset.RegisterTools(Registry);
	AcceptGate(Registry);
	TSharedRef<FJsonObject> Gpu = MakeShared<FJsonObject>();
	Gpu->SetStringField(TEXT("asset_path"), OutSystemPath);
	Gpu->SetStringField(TEXT("emitter_name"), HandleName);
	Gpu->SetStringField(TEXT("sim_target"), TEXT("GPUComputeSim"));
	Gpu->SetStringField(TEXT("analysis_id"), TEXT("gpu-readback-test"));
	TSharedRef<FJsonObject> Min = MakeShared<FJsonObject>();
	TSharedRef<FJsonObject> Max = MakeShared<FJsonObject>();
	Min->SetNumberField(TEXT("x"), -500.0);
	Min->SetNumberField(TEXT("y"), -500.0);
	Min->SetNumberField(TEXT("z"), -500.0);
	Max->SetNumberField(TEXT("x"), 500.0);
	Max->SetNumberField(TEXT("y"), 500.0);
	Max->SetNumberField(TEXT("z"), 500.0);
	Gpu->SetObjectField(TEXT("min"), Min);
	Gpu->SetObjectField(TEXT("max"), Max);
	Gpu->SetBoolField(TEXT("apply_system_fixed_bounds"), true);
	Gpu->SetBoolField(TEXT("save_asset"), false);
	TSharedPtr<FJsonObject> Configured;
	if (!Registry.ExecuteTool(TEXT("Niagara"), ConfigTool, Gpu, Configured) || !Succeeded(Configured))
	{
		Test.AddError(FString::Printf(TEXT("Async fixture GPU configuration failed: %s"), *ErrorCode(Configured)));
		return false;
	}
	bool bHealthy = false;
	bool bPending = true;
	const TSharedPtr<FJsonObject>* GpuScript = nullptr;
	FString Status;
	bool bCanRun = false;
	bool bReady = false;
	const UEnum* StatusEnum = StaticEnum<ENiagaraScriptCompileStatus>();
	const FString UpToDate = StatusEnum
		? StatusEnum->GetNameStringByValue(static_cast<int64>(ENiagaraScriptCompileStatus::NCS_UpToDate))
		: FString();
	if (UpToDate.IsEmpty()
		|| !Configured->TryGetBoolField(TEXT("compile_healthy"), bHealthy) || !bHealthy
		|| !Configured->TryGetBoolField(TEXT("outstanding_compilation"), bPending) || bPending
		|| !Configured->TryGetObjectField(TEXT("gpu_script"), GpuScript) || !GpuScript
		|| !(*GpuScript)->TryGetStringField(TEXT("status"), Status) || Status != UpToDate
		|| !(*GpuScript)->TryGetBoolField(TEXT("can_be_run_on_gpu"), bCanRun) || !bCanRun
		|| !(*GpuScript)->TryGetBoolField(TEXT("is_ready_to_run"), bReady) || !bReady)
	{
		Test.AddError(TEXT("Async fixture did not report a strict ready shader."));
		return false;
	}
	return true;
}

bool ExpectFinishedCapture(FAutomationTestBase& Test, const TSharedPtr<FJsonObject>& PollResult, const FString& SystemPath, const FString& JobId)
{
	bool bPollSuccess = false;
	bool bEnvelopeDispatch = true;
	bool bEnvelopeSaved = true;
	FString Status;
	FString ReportedId;
	const TSharedPtr<FJsonObject>* Capture = nullptr;
	if (!PollResult.IsValid()
		|| !PollResult->TryGetBoolField(TEXT("success"), bPollSuccess) || !bPollSuccess
		|| !PollResult->TryGetStringField(TEXT("status"), Status) || Status != TEXT("succeeded")
		|| !PollResult->TryGetStringField(TEXT("job_id"), ReportedId) || ReportedId != JobId
		|| !PollResult->TryGetBoolField(TEXT("gpu_dispatch"), bEnvelopeDispatch) || bEnvelopeDispatch
		|| !PollResult->TryGetBoolField(TEXT("saved"), bEnvelopeSaved) || bEnvelopeSaved
		|| PollResult->HasField(TEXT("rows"))
		|| !PollResult->TryGetObjectField(TEXT("capture_result"), Capture) || !Capture)
	{
		Test.AddError(TEXT("Poll envelope is not a succeeded retrieval."));
		return false;
	}
	bool bCaptureSuccess = false;
	bool bCleanup = false;
	bool bSaved = true;
	bool bDispatch = false;
	double FrameIndex = -1.0;
	const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
	FString Asset;
	if (!(*Capture)->TryGetBoolField(TEXT("success"), bCaptureSuccess) || !bCaptureSuccess
		|| !(*Capture)->TryGetBoolField(TEXT("cleanup_ok"), bCleanup) || !bCleanup
		|| !(*Capture)->TryGetBoolField(TEXT("saved"), bSaved) || bSaved
		|| !(*Capture)->TryGetBoolField(TEXT("gpu_dispatch"), bDispatch) || !bDispatch
		|| !(*Capture)->TryGetNumberField(TEXT("frame_index"), FrameIndex) || !FMath::IsFinite(FrameIndex)
		|| !(*Capture)->TryGetStringField(TEXT("asset_path"), Asset) || Asset != SystemPath
		|| !(*Capture)->TryGetArrayField(TEXT("rows"), Rows) || !Rows || Rows->Num() <= 0)
	{
		Test.AddError(TEXT("Nested capture_result is missing a finite cleaned-up frame."));
		return false;
	}
	for (const TSharedPtr<FJsonValue>& RowValue : *Rows)
	{
		const TSharedPtr<FJsonObject>* Row = nullptr;
		if (!RowValue.IsValid() || !RowValue->TryGetObject(Row) || !Row || !FiniteRow(*Row))
		{
			Test.AddError(TEXT("Queued capture returned a non-finite row."));
			return false;
		}
	}
	return true;
}

class FGpuAsyncCoreTickerWait final : public IAutomationLatentCommand
{
public:
	FGpuAsyncCoreTickerWait(FAutomationTestBase* InTest, FString InJobId, FString InSystemPath, UNiagaraSystem* InSystem, UNiagaraEmitter* InEmitter)
		: Test(InTest)
		, JobId(MoveTemp(InJobId))
		, SystemPath(MoveTemp(InSystemPath))
		, System(InSystem)
		, Emitter(InEmitter)
	{
	}

	bool Update() override
	{
		++Frames;
		TSharedRef<FJsonObject> PollInput = MakeShared<FJsonObject>();
		PollInput->SetStringField(TEXT("job_id"), JobId);
		TSharedPtr<FJsonObject> Result;
		const bool bRetrieved = FVFXForgeNiagaraGpuSimCache::Poll(PollInput, Result);
		const FString Status = FieldText(Result, TEXT("status"));
		if (bRetrieved && Status == TEXT("pending"))
		{
			if (Frames < 120)
			{
				return false;
			}
			Test->AddError(TEXT("Core ticker did not finish the queued GPU job within the frame bound."));
			FVFXForgeNiagaraGpuSimCache::ShutdownJobs();
			Release();
			return true;
		}
		if (!bRetrieved || !ExpectFinishedCapture(*Test, Result, SystemPath, JobId))
		{
			Test->AddError(FString::Printf(TEXT("Queued core-ticker capture failed. status=%s code=%s"), *Status, *ErrorCode(Result)));
			FVFXForgeNiagaraGpuSimCache::ShutdownJobs();
		}
		Release();
		return true;
	}

private:
	void Release()
	{
		ReleaseAsset(System.Get());
		ReleaseAsset(Emitter.Get());
		System.Reset();
		Emitter.Reset();
	}

	FAutomationTestBase* Test = nullptr;
	FString JobId;
	FString SystemPath;
	TStrongObjectPtr<UNiagaraSystem> System;
	TStrongObjectPtr<UNiagaraEmitter> Emitter;
	int32 Frames = 0;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraGpuSimCacheAsyncProtocolTest,
	"VFXForge.Niagara.GpuSimCacheAsyncProtocol",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraGpuSimCacheAsyncProtocolTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FVFXForgeNiagaraGpuSimCache::ShutdownJobs();
	ON_SCOPE_EXIT
	{
		FVFXForgeNiagaraGpuSimCache::ShutdownJobs();
	};

	FVFXForgeNiagaraToolset Toolset;
	FVFXForgeToolRegistry Registry;
	Toolset.RegisterTools(Registry);
	AcceptGate(Registry);
	const TSharedRef<FJsonObject> Describe = Registry.DescribeToolset(TEXT("Niagara"));
	const TSharedPtr<FJsonObject>* BeginEntry = FindTool(Describe, BeginTool);
	const TSharedPtr<FJsonObject>* PollEntry = FindTool(Describe, PollTool);
	if (!BeginEntry || !PollEntry)
	{
		AddError(TEXT("begin_niagara_gpu_sim_cache or poll_niagara_gpu_sim_cache is not registered."));
		return false;
	}
	bool bBeginGated = true;
	bool bPollGated = true;
	(*BeginEntry)->TryGetBoolField(TEXT("requires_knowledge_gate"), bBeginGated);
	(*PollEntry)->TryGetBoolField(TEXT("requires_knowledge_gate"), bPollGated);
	TestFalse(TEXT("begin is not knowledge gated"), bBeginGated);
	TestFalse(TEXT("poll is not knowledge gated"), bPollGated);
	TestTrue(TEXT("poll requires job_id"), SchemaRequires(PollEntry, TEXT("job_id")));

	TSharedPtr<FJsonObject> Result;
	TSharedRef<FJsonObject> BoolDt = QueueRequest();
	BoolDt->SetBoolField(TEXT("dt"), true);
	TestFalse(TEXT("boolean dt is not queued"), Registry.ExecuteTool(TEXT("Niagara"), BeginTool, BoolDt, Result));
	TestEqual(TEXT("boolean dt code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	TSharedRef<FJsonObject> BoolSteps = QueueRequest();
	BoolSteps->SetBoolField(TEXT("step_count"), true);
	TestFalse(TEXT("boolean step_count is not queued"), Registry.ExecuteTool(TEXT("Niagara"), BeginTool, BoolSteps, Result));
	TestEqual(TEXT("boolean step_count code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	TSharedRef<FJsonObject> BoolRows = QueueRequest();
	BoolRows->SetBoolField(TEXT("max_rows"), true);
	TestFalse(TEXT("boolean max_rows is not queued"), Registry.ExecuteTool(TEXT("Niagara"), BeginTool, BoolRows, Result));
	TestEqual(TEXT("boolean max_rows code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	TSharedRef<FJsonObject> Fraction = QueueRequest();
	Fraction->SetNumberField(TEXT("step_count"), 1.5);
	TestFalse(TEXT("fractional step_count is not queued"), Registry.ExecuteTool(TEXT("Niagara"), BeginTool, Fraction, Result));
	TestEqual(TEXT("fractional step_count code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	TSharedRef<FJsonObject> OverCap = QueueRequest();
	OverCap->SetNumberField(TEXT("step_count"), 241.0);
	TestFalse(TEXT("step_count over cap (240) is not queued"), Registry.ExecuteTool(TEXT("Niagara"), BeginTool, OverCap, Result));
	TestEqual(TEXT("over-cap code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	TSharedRef<FJsonObject> Rows = QueueRequest();
	Rows->SetNumberField(TEXT("max_rows"), 0.0);
	TestFalse(TEXT("max_rows below 1 is not queued"), Registry.ExecuteTool(TEXT("Niagara"), BeginTool, Rows, Result));
	TestEqual(TEXT("max_rows code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	TSharedRef<FJsonObject> Save = QueueRequest();
	Save->SetBoolField(TEXT("save_asset"), false);
	TestFalse(TEXT("save_asset is not queued"), Registry.ExecuteTool(TEXT("Niagara"), BeginTool, Save, Result));
	TestEqual(TEXT("save_asset code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	TSharedRef<FJsonObject> Path = QueueRequest();
	Path->SetStringField(TEXT("asset_path"), TEXT("/Engine/NotAProjectSystem.NotAProjectSystem"));
	TestFalse(TEXT("non-project path is not queued"), Registry.ExecuteTool(TEXT("Niagara"), BeginTool, Path, Result));
	TestEqual(TEXT("non-project path code"), ErrorCode(Result), FString(TEXT("TARGET_NOT_PROJECT_ASSET")));

	TSharedRef<FJsonObject> Owner = QueueRequest();
	Owner->SetStringField(TEXT("owner"), TEXT("client-a"));
	TestFalse(TEXT("owner is not accepted"), Registry.ExecuteTool(TEXT("Niagara"), BeginTool, Owner, Result));
	TestEqual(TEXT("owner code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	TSharedRef<FJsonObject> MissingPoll = MakeShared<FJsonObject>();
	TestFalse(TEXT("missing job_id is refused"), Registry.ExecuteTool(TEXT("Niagara"), PollTool, MissingPoll, Result));
	TestEqual(TEXT("missing job_id code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	TSharedRef<FJsonObject> ZeroPoll = MakeShared<FJsonObject>();
	ZeroPoll->SetStringField(TEXT("job_id"), TEXT("00000000-0000-0000-0000-000000000000"));
	TestFalse(TEXT("zero job_id is refused"), Registry.ExecuteTool(TEXT("Niagara"), PollTool, ZeroPoll, Result));
	TestEqual(TEXT("zero job_id code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	const FGuid UnknownId = FGuid::NewGuid();
	TSharedRef<FJsonObject> UnknownPoll = MakeShared<FJsonObject>();
	UnknownPoll->SetStringField(TEXT("job_id"), UnknownId.ToString(EGuidFormats::DigitsWithHyphens));
	TestFalse(TEXT("unknown job_id is refused"), Registry.ExecuteTool(TEXT("Niagara"), PollTool, UnknownPoll, Result));
	TestEqual(TEXT("unknown job_id code"), ErrorCode(Result), FString(TEXT("JOB_NOT_FOUND")));

	TSharedRef<FJsonObject> First = QueueRequest();
	TestTrue(TEXT("first job queues"), Registry.ExecuteTool(TEXT("Niagara"), BeginTool, First, Result));
	bool bQueued = false;
	bool bSaved = true;
	bool bDispatch = true;
	FString Status;
	FString JobId;
	if (!Result.IsValid()
		|| !Result->TryGetBoolField(TEXT("success"), bQueued) || !bQueued
		|| !Result->TryGetStringField(TEXT("status"), Status) || Status != TEXT("pending")
		|| !Result->TryGetStringField(TEXT("job_id"), JobId) || JobId.IsEmpty()
		|| !Result->TryGetBoolField(TEXT("saved"), bSaved) || bSaved
		|| !Result->TryGetBoolField(TEXT("gpu_dispatch"), bDispatch) || bDispatch
		|| Result->HasField(TEXT("rows"))
		|| Result->HasField(TEXT("capture_result")))
	{
		AddError(TEXT("Begin did not return a pending job without a capture payload."));
		return false;
	}
	FGuid Parsed;
	TestTrue(TEXT("job_id is a non-zero GUID"), FGuid::Parse(JobId, Parsed) && Parsed.IsValid());
	First->SetStringField(TEXT("asset_path"), TEXT("/Game/VFXForge/Tests/MutatedAfterQueue.MutatedAfterQueue"));

	TSharedRef<FJsonObject> Second = QueueRequest();
	TestFalse(TEXT("second job is busy"), Registry.ExecuteTool(TEXT("Niagara"), BeginTool, Second, Result));
	TestEqual(TEXT("busy code"), ErrorCode(Result), FString(TEXT("JOB_BUSY")));

	TSharedRef<FJsonObject> Poll = MakeShared<FJsonObject>();
	Poll->SetStringField(TEXT("job_id"), JobId);
	TestTrue(TEXT("queued token can be polled"), Registry.ExecuteTool(TEXT("Niagara"), PollTool, Poll, Result));
	TestEqual(TEXT("queued status"), FieldText(Result, TEXT("status")), FString(TEXT("pending")));
	TestFalse(TEXT("pending poll has no capture_result"), Result.IsValid() && Result->HasField(TEXT("capture_result")));

	TSharedRef<FJsonObject> Other = MakeShared<FJsonObject>();
	Other->SetStringField(TEXT("job_id"), FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphens));
	TestFalse(TEXT("another token is not this job"), Registry.ExecuteTool(TEXT("Niagara"), PollTool, Other, Result));
	TestEqual(TEXT("other token code"), ErrorCode(Result), FString(TEXT("JOB_NOT_FOUND")));

	FVFXForgeNiagaraGpuSimCache::ShutdownJobs();
	TestTrue(TEXT("cancelled token can be retrieved"), Registry.ExecuteTool(TEXT("Niagara"), PollTool, Poll, Result));
	bool bRetrieved = false;
	if (!Result.IsValid()
		|| !Result->TryGetBoolField(TEXT("success"), bRetrieved) || !bRetrieved
		|| FieldText(Result, TEXT("status")) != TEXT("failed")
		|| ErrorCode(Result) != TEXT("JOB_CANCELLED")
		|| Result->HasField(TEXT("capture_result"))
		|| Result->HasField(TEXT("rows")))
	{
		AddError(TEXT("Shutdown did not leave a cancelled receipt without a capture payload."));
		return false;
	}

	TestFalse(TEXT("cancelled token does not match a new id"), Registry.ExecuteTool(TEXT("Niagara"), PollTool, Other, Result));
	TestTrue(TEXT("a new job can queue after shutdown"), Registry.ExecuteTool(TEXT("Niagara"), BeginTool, QueueRequest(), Result));
	const FString ReplacementId = FieldText(Result, TEXT("job_id"));
	TestFalse(TEXT("replacement id differs"), ReplacementId.IsEmpty() || ReplacementId == JobId);
	Poll->SetStringField(TEXT("job_id"), JobId);
	TestFalse(TEXT("the cancelled id was not retained beside the new job"), Registry.ExecuteTool(TEXT("Niagara"), PollTool, Poll, Result));
	TestEqual(TEXT("replaced id code"), ErrorCode(Result), FString(TEXT("JOB_NOT_FOUND")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraGpuSimCacheAsyncCoreTickerTest,
	"VFXForge.Niagara.GpuSimCacheAsyncCoreTicker",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraGpuSimCacheAsyncCoreTickerTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	if (!IsInGameThread())
	{
		AddError(TEXT("Async core-ticker test must start on the game thread."));
		return false;
	}
	if (!GDynamicRHI || FString(GDynamicRHI->GetName()) != TEXT("D3D12"))
	{
		AddError(TEXT("Async core-ticker capture requires the existing D3D12 GPU fixture."));
		return false;
	}
	FVFXForgeNiagaraGpuSimCache::ShutdownJobs();

	FString SystemPath;
	UNiagaraSystem* System = nullptr;
	UNiagaraEmitter* Emitter = nullptr;
	if (!BuildReadyGpuReadSystem(*this, SystemPath, System, Emitter))
	{
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		FVFXForgeNiagaraGpuSimCache::ShutdownJobs();
		return false;
	}

	TSharedRef<FJsonObject> Input = ReadRequest(SystemPath, HandleName);
	TSharedPtr<FJsonObject> Queued;
	if (!FVFXForgeNiagaraGpuSimCache::Begin(Input, Queued))
	{
		AddError(FString::Printf(TEXT("Begin did not queue the ready GPU fixture: %s"), *ErrorCode(Queued)));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		FVFXForgeNiagaraGpuSimCache::ShutdownJobs();
		return false;
	}
	const FString JobId = FieldText(Queued, TEXT("job_id"));
	FString Status;
	bool bQueued = false;
	if (JobId.IsEmpty() || !Queued->TryGetBoolField(TEXT("success"), bQueued) || !bQueued
		|| !Queued->TryGetStringField(TEXT("status"), Status) || Status != TEXT("pending"))
	{
		AddError(TEXT("Begin did not return a pending job for the ready GPU fixture."));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		FVFXForgeNiagaraGpuSimCache::ShutdownJobs();
		return false;
	}
	Input->SetStringField(TEXT("asset_path"), TEXT("/Game/VFXForge/Tests/MutatedAfterQueue.MutatedAfterQueue"));
	ADD_LATENT_AUTOMATION_COMMAND(FGpuAsyncCoreTickerWait(this, JobId, SystemPath, System, Emitter));
	return true;
}

class FSimulationAuditWait final : public IAutomationLatentCommand
{
public:
	FSimulationAuditWait(FAutomationTestBase* InTest, FString InId, UNiagaraSystem* InSystem, UNiagaraEmitter* InEmitter)
		: Test(InTest), Id(MoveTemp(InId)), System(InSystem), Emitter(InEmitter) { CaptureState(InSystem, Before); }
	bool Update() override
	{
		++Frames;
		TSharedRef<FJsonObject> Request = MakeShared<FJsonObject>(); Request->SetStringField(TEXT("job_id"), Id);
		TSharedPtr<FJsonObject> Receipt;
		const bool Found = VFXForgeNiagaraSimulationAudit::Poll(Request, Receipt);
		const FString State = FieldText(Receipt, TEXT("state"));
		if (Found && (State == TEXT("queued") || State == TEXT("running")) && Frames < 120) return false;
		const TSharedPtr<FJsonObject>* Result = nullptr;
		if (!Found || State != TEXT("finished") || !Receipt->TryGetObjectField(TEXT("result"), Result) || !Result)
			Test->AddError(TEXT("Queued simulation audit did not finish through the core ticker."));
		else
		{
			Test->TestTrue(TEXT("Queued GPU samples measured"), (*Result)->GetBoolField(TEXT("all_samples_captured")));
			Test->TestTrue(TEXT("Queued sample ages verified"), (*Result)->GetBoolField(TEXT("requested_ages_verified")));
			Test->TestEqual(TEXT("Input mutation after queue does not retarget audit"), (*Result)->GetStringField(TEXT("asset_path")), System->GetPathName());
			Test->TestEqual(TEXT("Threshold scalar mutation does not alter queued contract"),(*Result)->GetObjectField(TEXT("threshold_contract"))->GetNumberField(TEXT("population_min")),0.0);
			Test->TestEqual(TEXT("Original nonnegative population contract passes"),(*Result)->GetStringField(TEXT("threshold_status")),FString(TEXT("passed")));
			FState After; Test->TestTrue(TEXT("Async audit preserves owned asset state"), CaptureState(System.Get(), After) && SameState(Before, After));
		}
		VFXForgeNiagaraSimulationAudit::ShutdownJobs(); ReleaseAsset(System.Get()); ReleaseAsset(Emitter.Get()); System.Reset(); Emitter.Reset(); return true;
	}
private:
	FAutomationTestBase* Test; FString Id; TStrongObjectPtr<UNiagaraSystem> System; TStrongObjectPtr<UNiagaraEmitter> Emitter; FState Before; int32 Frames = 0;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeSimulationAuditAsyncTest, "VFXForge.Niagara.SimulationAuditAsync", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeSimulationAuditAsyncTest::RunTest(const FString& Parameters)
{
	VFXForgeNiagaraSimulationAudit::ShutdownJobs();
	FString Path; UNiagaraSystem* System = nullptr; UNiagaraEmitter* Emitter = nullptr;
	if (!BuildReadyGpuReadSystem(*this, Path, System, Emitter)) { ReleaseAsset(System); ReleaseAsset(Emitter); return false; }
	TSharedRef<FJsonObject> Request = MakeShared<FJsonObject>();
	Request->SetStringField(TEXT("asset_path"), Path); Request->SetStringField(TEXT("emitter_name"), HandleName);
	Request->SetStringField(TEXT("expected_emitter_handle_id"), System->GetEmitterHandles()[0].GetId().ToString());
	auto Threshold=MakeShared<FJsonObject>();Threshold->SetStringField(TEXT("metric_space"),TEXT("native_simulation"));Threshold->SetNumberField(TEXT("population_min"),0);
	Request->SetObjectField(TEXT("thresholds"),Threshold);
	TSharedPtr<FJsonObject> Receipt;
	FVFXForgeNiagaraToolset Toolset; FVFXForgeToolRegistry Registry; Toolset.RegisterTools(Registry);
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>&) { return false; }));
	if (!TestTrue(TEXT("Registered read audit queues"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("audit_niagara_simulation"), Request, Receipt))) { ReleaseAsset(System); ReleaseAsset(Emitter); return false; }
	const FString CancelId = Receipt->GetStringField(TEXT("job_id"));
	TestEqual(TEXT("Queue is not measurement success"), Receipt->GetStringField(TEXT("state")), FString(TEXT("queued")));
	TestFalse(TEXT("No sample payload returned before ticker"), Receipt->HasField(TEXT("result")));
	TestFalse(TEXT("One process-local audit at a time"), VFXForgeNiagaraSimulationAudit::Begin(Request, Receipt));
	VFXForgeNiagaraSimulationAudit::ShutdownJobs();
	TSharedRef<FJsonObject> Query = MakeShared<FJsonObject>(); Query->SetStringField(TEXT("job_id"), CancelId);
	TestTrue(TEXT("Cancelled ticket retains a refusal receipt"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("poll_niagara_simulation_audit"), Query, Receipt));
	TestEqual(TEXT("Queued cancellation is explicit"), Receipt->GetObjectField(TEXT("result"))->GetStringField(TEXT("error_code")), FString(TEXT("AUDIT_CANCELLED")));
	if (!TestTrue(TEXT("Fresh audit after cancellation queues"), VFXForgeNiagaraSimulationAudit::Begin(Request, Receipt))) { ReleaseAsset(System); ReleaseAsset(Emitter); return false; }
	const FString Id = Receipt->GetStringField(TEXT("job_id"));
	Request->SetStringField(TEXT("asset_path"), TEXT("/Game/ChangedAfterQueue.ChangedAfterQueue"));
	Threshold->SetNumberField(TEXT("population_min"),1000000);
	ADD_LATENT_AUTOMATION_COMMAND(FSimulationAuditWait(this, Id, System, Emitter));
	return true;
}
#endif
