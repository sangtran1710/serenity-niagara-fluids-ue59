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
#include "NiagaraSystem.h"
#include "VFXForgeNiagaraInspection.h"
#include "VFXForgeNiagaraModuleInputOperations.h"
#include <limits>
#include "VFXForgeNiagaraRendererOperations.h"
#include "VFXForgeNiagaraStructureOperations.h"
#include "VFXForgeNiagaraToolset.h"
#include "VFXForgeToolRegistry.h"

namespace
{
const TCHAR* ToolName = TEXT("set_niagara_emitter_simulation");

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

void AcceptGate(FVFXForgeToolRegistry& Registry)
{
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda(
		[](const FString& AnalysisId, const FString&, const FString&, TSharedPtr<FJsonObject>& OutResult) -> bool
		{
			if (AnalysisId == TEXT("gpu-config-test"))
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

TSharedRef<FJsonObject> BaseRequest(const FString& AssetPath, const FString& EmitterName, const FString& SimTarget)
{
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), AssetPath);
	Input->SetStringField(TEXT("emitter_name"), EmitterName);
	Input->SetStringField(TEXT("sim_target"), SimTarget);
	Input->SetStringField(TEXT("analysis_id"), TEXT("gpu-config-test"));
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

bool CreateBlankStack(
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
	SysResult->TryGetStringField(TEXT("asset_path"), OutSystemPath);
	OutSystem = LoadObject<UNiagaraSystem>(nullptr, *OutSystemPath);

	TSharedRef<FJsonObject> CreateEmit = MakeShared<FJsonObject>();
	CreateEmit->SetStringField(TEXT("asset_path"), Folder / EmitterAssetName);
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
	if (!FVFXForgeNiagaraStructureOperations::AddEmitter(AddEmit, AddResult) || !Succeeded(AddResult))
	{
		Test.AddError(TEXT("AddEmitter failed."));
		return false;
	}
	return OutSystem != nullptr;
}

bool ReadSpawnRate(const FString& SystemPath, double& OutValue, const FString& EmitterName = TEXT("ConfigEmitter"))
{
	FVFXForgeNiagaraInspection::FModuleInputQuery Query;
	Query.AssetPath = SystemPath;
	Query.EmitterName = EmitterName;
	Query.StageLabel = TEXT("EmitterUpdate");
	Query.ModuleName = TEXT("SpawnRate");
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
				const TSharedPtr<FJsonObject>* Module = nullptr;
				if (!ModuleValue.IsValid() || !ModuleValue->TryGetObject(Module) || !Module)
				{
					continue;
				}
				const TArray<TSharedPtr<FJsonValue>>* Inputs = nullptr;
				if (!(*Module)->TryGetArrayField(TEXT("inputs"), Inputs) || !Inputs)
				{
					continue;
				}
				for (const TSharedPtr<FJsonValue>& InputValue : *Inputs)
				{
					const TSharedPtr<FJsonObject>* Input = nullptr;
					FString Name;
					if (!InputValue.IsValid() || !InputValue->TryGetObject(Input) || !Input
						|| !(*Input)->TryGetStringField(TEXT("name"), Name)
						|| Name != TEXT("Module.SpawnRate"))
					{
						continue;
					}
					return (*Input)->TryGetNumberField(TEXT("value"), OutValue);
				}
			}
		}
	}
	return false;
}

struct FEmitterState
{
	ENiagaraSimTarget Target = ENiagaraSimTarget::CPUSim;
	ENiagaraEmitterCalculateBoundMode Mode{};
	FVector BoundsMin = FVector::ZeroVector;
	FVector BoundsMax = FVector::ZeroVector;
	bool bSystemFixed = false;
	FVector SystemMin = FVector::ZeroVector;
	FVector SystemMax = FVector::ZeroVector;
};

bool CaptureEmitterState(UNiagaraSystem* System, FEmitterState& Out)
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
	return true;
}

bool SameEmitterState(const FEmitterState& Left, const FEmitterState& Right)
{
	return Left.Target == Right.Target
		&& Left.Mode == Right.Mode
		&& Left.bSystemFixed == Right.bSystemFixed
		&& Left.BoundsMin.Equals(Right.BoundsMin, 0.0)
		&& Left.BoundsMax.Equals(Right.BoundsMax, 0.0)
		&& Left.SystemMin.Equals(Right.SystemMin, 0.0)
		&& Left.SystemMax.Equals(Right.SystemMax, 0.0);
}

bool RequireBool(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, bool& OutValue)
{
	const TSharedPtr<FJsonValue> Value = Object.IsValid() ? Object->TryGetField(Field) : nullptr;
	return Value.IsValid() && Value->Type == EJson::Boolean && Value->TryGetBool(OutValue);
}

bool RequireString(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, FString& OutValue)
{
	const TSharedPtr<FJsonValue> Value = Object.IsValid() ? Object->TryGetField(Field) : nullptr;
	return Value.IsValid() && Value->Type == EJson::String && Value->TryGetString(OutValue);
}

FString EnumValueName(const UEnum* Enum, const int64 Value)
{
	return Enum ? Enum->GetNameStringByValue(Value) : FString();
}

bool RequireVec3(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, double& X, double& Y, double& Z)
{
	const TSharedPtr<FJsonObject>* Vec = nullptr;
	if (!Object.IsValid() || !Object->TryGetObjectField(Field, Vec) || !Vec || !(*Vec).IsValid())
	{
		return false;
	}
	return (*Vec)->TryGetNumberField(TEXT("x"), X)
		&& (*Vec)->TryGetNumberField(TEXT("y"), Y)
		&& (*Vec)->TryGetNumberField(TEXT("z"), Z);
}

const TCHAR* LocalSpaceToolName = TEXT("set_niagara_emitter_local_space");

TSharedRef<FJsonObject> BaseLocalSpaceRequest(const FString& AssetPath, const FString& EmitterName, const bool bLocalSpace)
{
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), AssetPath);
	Input->SetStringField(TEXT("emitter_name"), EmitterName);
	Input->SetBoolField(TEXT("local_space"), bLocalSpace);
	return Input;
}

bool ReadInspectedLocalSpace(const FString& SystemPath, const FString& EmitterName, bool& OutLocalSpace)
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
	for (const TSharedPtr<FJsonValue>& Val : *Emitters)
	{
		const TSharedPtr<FJsonObject>* EmitterObj = nullptr;
		if (Val.IsValid() && Val->TryGetObject(EmitterObj) && EmitterObj)
		{
			FString Name;
			if ((*EmitterObj)->TryGetStringField(TEXT("name"), Name) && Name == EmitterName)
			{
				return (*EmitterObj)->TryGetBoolField(TEXT("local_space"), OutLocalSpace);
			}
		}
	}
	return false;
}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraEmitterSimulationRefusalTest,
	"VFXForge.Niagara.EmitterSimulationRefusal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraEmitterSimulationRefusalTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FVFXForgeNiagaraToolset Toolset;
	FVFXForgeToolRegistry Registry;
	Toolset.RegisterTools(Registry);
	AcceptGate(Registry);

	const TSharedRef<FJsonObject> Describe = Registry.DescribeToolset(TEXT("Niagara"));
	const TSharedPtr<FJsonObject>* Entry = FindTool(Describe, ToolName);
	if (!Entry)
	{
		AddError(TEXT("set_niagara_emitter_simulation is not registered."));
		return false;
	}
	bool bGated = false;
	(*Entry)->TryGetBoolField(TEXT("requires_knowledge_gate"), bGated);
	TestTrue(TEXT("simulation writer is knowledge gated"), bGated);
	TestTrue(TEXT("analysis_id is required"), SchemaRequires(Entry, TEXT("analysis_id")));
	TestTrue(TEXT("sim_target is required"), SchemaRequires(Entry, TEXT("sim_target")));
	TestFalse(TEXT("save_asset defaults and is not required"), SchemaRequires(Entry, TEXT("save_asset")));

	TSharedPtr<FJsonObject> Result;
	TSharedRef<FJsonObject> BadTarget = BaseRequest(TEXT("/Game/VFXForge/Tests/DoesNotExist.DoesNotExist"), TEXT("Emitter"), TEXT("Gpu"));
	TestFalse(TEXT("unknown sim_target is refused"), Registry.ExecuteTool(TEXT("Niagara"), ToolName, BadTarget, Result));
	TestEqual(TEXT("unknown sim_target code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	TSharedRef<FJsonObject> BoolNumber = BaseRequest(TEXT("/Game/VFXForge/Tests/DoesNotExist.DoesNotExist"), TEXT("Emitter"), TEXT("CPUSim"));
	BoolNumber->SetNumberField(TEXT("save_asset"), 1.0);
	TestFalse(TEXT("numeric save_asset is refused"), Registry.ExecuteTool(TEXT("Niagara"), ToolName, BoolNumber, Result));
	TestEqual(TEXT("numeric save_asset code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	TSharedRef<FJsonObject> BadBounds = BaseRequest(TEXT("/Game/VFXForge/Tests/DoesNotExist.DoesNotExist"), TEXT("Emitter"), TEXT("GPUComputeSim"));
	TSharedRef<FJsonObject> Min = MakeShared<FJsonObject>();
	TSharedRef<FJsonObject> Max = MakeShared<FJsonObject>();
	Min->SetNumberField(TEXT("x"), 1.0);
	Min->SetNumberField(TEXT("y"), 0.0);
	Min->SetNumberField(TEXT("z"), 0.0);
	Max->SetNumberField(TEXT("x"), 1.0);
	Max->SetNumberField(TEXT("y"), 1.0);
	Max->SetNumberField(TEXT("z"), 1.0);
	BadBounds->SetObjectField(TEXT("min"), Min);
	BadBounds->SetObjectField(TEXT("max"), Max);
	TestFalse(TEXT("inverted bounds are refused"), Registry.ExecuteTool(TEXT("Niagara"), ToolName, BadBounds, Result));
	TestEqual(TEXT("inverted bounds code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	TSharedRef<FJsonObject> NanBounds = BaseRequest(TEXT("/Game/VFXForge/Tests/DoesNotExist.DoesNotExist"), TEXT("Emitter"), TEXT("GPUComputeSim"));
	TSharedRef<FJsonObject> NanMin = MakeShared<FJsonObject>();
	TSharedRef<FJsonObject> NanMax = MakeShared<FJsonObject>();
	NanMin->SetNumberField(TEXT("x"), std::numeric_limits<double>::quiet_NaN());
	NanMin->SetNumberField(TEXT("y"), -1.0);
	NanMin->SetNumberField(TEXT("z"), -1.0);
	NanMax->SetNumberField(TEXT("x"), 1.0);
	NanMax->SetNumberField(TEXT("y"), 1.0);
	NanMax->SetNumberField(TEXT("z"), 1.0);
	NanBounds->SetObjectField(TEXT("min"), NanMin);
	NanBounds->SetObjectField(TEXT("max"), NanMax);
	TestFalse(TEXT("NaN bounds are refused"), Registry.ExecuteTool(TEXT("Niagara"), ToolName, NanBounds, Result));
	TestEqual(TEXT("NaN bounds code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	const FString Folder = FString::Printf(TEXT("/Game/VFXForge/Tests/GpuConfigRefusal_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	FString SystemPath;
	UNiagaraSystem* System = nullptr;
	UNiagaraEmitter* Emitter = nullptr;
	if (!CreateBlankStack(*this, Folder, TEXT("NS_GpuConfigRefusal"), TEXT("NE_GpuConfigRefusal"), TEXT("ConfigEmitter"), SystemPath, System, Emitter))
	{
		return false;
	}
	const ENiagaraSimTarget Before = System->GetEmitterHandles()[0].GetEmitterData()->SimTarget;

	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda(
		[](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>& OutResult) -> bool
		{
			OutResult = MakeShared<FJsonObject>();
			OutResult->SetBoolField(TEXT("success"), false);
			OutResult->SetStringField(TEXT("error_code"), TEXT("KNOWLEDGE_GATE_REQUIRED"));
			OutResult->SetStringField(TEXT("error_message"), TEXT("Refused by the test validator."));
			return false;
		}));
	TSharedRef<FJsonObject> Gated = BaseRequest(SystemPath, TEXT("ConfigEmitter"), TEXT("GPUComputeSim"));
	TSharedRef<FJsonObject> GateMin = MakeShared<FJsonObject>();
	TSharedRef<FJsonObject> GateMax = MakeShared<FJsonObject>();
	GateMin->SetNumberField(TEXT("x"), -10.0);
	GateMin->SetNumberField(TEXT("y"), -10.0);
	GateMin->SetNumberField(TEXT("z"), -10.0);
	GateMax->SetNumberField(TEXT("x"), 10.0);
	GateMax->SetNumberField(TEXT("y"), 10.0);
	GateMax->SetNumberField(TEXT("z"), 10.0);
	Gated->SetObjectField(TEXT("min"), GateMin);
	Gated->SetObjectField(TEXT("max"), GateMax);
	TestFalse(TEXT("missing approval does not execute"), Registry.ExecuteTool(TEXT("Niagara"), ToolName, Gated, Result));
	TestEqual(TEXT("gate code"), ErrorCode(Result), FString(TEXT("KNOWLEDGE_GATE_REQUIRED")));
	TestEqual(TEXT("refused call leaves SimTarget"), System->GetEmitterHandles()[0].GetEmitterData()->SimTarget, Before);

	AcceptGate(Registry);
	TSharedRef<FJsonObject> Missing = BaseRequest(SystemPath, TEXT("NotAnEmitter"), TEXT("CPUSim"));
	TestFalse(TEXT("missing emitter is refused"), Registry.ExecuteTool(TEXT("Niagara"), ToolName, Missing, Result));
	TestEqual(TEXT("missing emitter code"), ErrorCode(Result), FString(TEXT("EMITTER_NOT_FOUND")));

	FEmitterState BeforeRefusal;
	if (!CaptureEmitterState(System, BeforeRefusal))
	{
		AddError(TEXT("Could not snapshot the refusal fixture."));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}

	auto ExpectUnchanged = [this, System, &BeforeRefusal](const TCHAR* Label) -> bool
	{
		FEmitterState AfterRefusal;
		if (!CaptureEmitterState(System, AfterRefusal) || !SameEmitterState(BeforeRefusal, AfterRefusal))
		{
			AddError(FString::Printf(TEXT("%s changed emitter or system bounds."), Label));
			return false;
		}
		return true;
	};

	TSharedRef<FJsonObject> BoolAxis = BaseRequest(SystemPath, TEXT("ConfigEmitter"), TEXT("GPUComputeSim"));
	TSharedRef<FJsonObject> BoolMin = MakeShared<FJsonObject>();
	TSharedRef<FJsonObject> BoolMax = MakeShared<FJsonObject>();
	BoolMin->SetBoolField(TEXT("x"), true);
	BoolMin->SetNumberField(TEXT("y"), -1.0);
	BoolMin->SetNumberField(TEXT("z"), -1.0);
	BoolMax->SetNumberField(TEXT("x"), 1.0);
	BoolMax->SetNumberField(TEXT("y"), 1.0);
	BoolMax->SetNumberField(TEXT("z"), 1.0);
	BoolAxis->SetObjectField(TEXT("min"), BoolMin);
	BoolAxis->SetObjectField(TEXT("max"), BoolMax);
	TestFalse(TEXT("boolean coordinate is refused"), Registry.ExecuteTool(TEXT("Niagara"), ToolName, BoolAxis, Result));
	TestEqual(TEXT("boolean coordinate code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));
	if (!ExpectUnchanged(TEXT("boolean coordinate")))
	{
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}

	TSharedRef<FJsonObject> MissingPair = BaseRequest(SystemPath, TEXT("ConfigEmitter"), TEXT("GPUComputeSim"));
	TSharedRef<FJsonObject> PairMin = MakeShared<FJsonObject>();
	PairMin->SetNumberField(TEXT("x"), -1.0);
	PairMin->SetNumberField(TEXT("y"), -1.0);
	PairMin->SetNumberField(TEXT("z"), -1.0);
	MissingPair->SetObjectField(TEXT("min"), PairMin);
	TestFalse(TEXT("bounds pair missing max is refused"), Registry.ExecuteTool(TEXT("Niagara"), ToolName, MissingPair, Result));
	TestEqual(TEXT("missing bounds pair code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));
	if (!ExpectUnchanged(TEXT("missing bounds pair")))
	{
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}

	TSharedRef<FJsonObject> BadSystemBounds = BaseRequest(SystemPath, TEXT("ConfigEmitter"), TEXT("CPUSim"));
	BadSystemBounds->SetNumberField(TEXT("apply_system_fixed_bounds"), 1.0);
	TestFalse(TEXT("numeric apply_system_fixed_bounds is refused"), Registry.ExecuteTool(TEXT("Niagara"), ToolName, BadSystemBounds, Result));
	TestEqual(TEXT("invalid apply_system_fixed_bounds code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));
	if (!ExpectUnchanged(TEXT("invalid apply_system_fixed_bounds")))
	{
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}

	ReleaseAsset(System);
	ReleaseAsset(Emitter);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraEmitterSimulationConfigTest,
	"VFXForge.Niagara.EmitterSimulationConfig",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraEmitterSimulationConfigTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const FString Folder = FString::Printf(TEXT("/Game/VFXForge/Tests/GpuConfig_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	FString SystemPath;
	UNiagaraSystem* System = nullptr;
	UNiagaraEmitter* Emitter = nullptr;
	if (!CreateBlankStack(*this, Folder, TEXT("NS_GpuConfig"), TEXT("NE_GpuConfig"), TEXT("ConfigEmitter"), SystemPath, System, Emitter))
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
		Add->SetStringField(TEXT("emitter_name"), TEXT("ConfigEmitter"));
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
	Renderer->SetStringField(TEXT("emitter_name"), TEXT("ConfigEmitter"));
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
	Spawn->SetStringField(TEXT("emitter_name"), TEXT("ConfigEmitter"));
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
	AcceptGate(Registry);

	FEmitterState BeforeGpu;
	if (!CaptureEmitterState(System, BeforeGpu))
	{
		AddError(TEXT("Could not snapshot the config fixture before GPU configuration."));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}
	TSharedRef<FJsonObject> Inverted = BaseRequest(SystemPath, TEXT("ConfigEmitter"), TEXT("GPUComputeSim"));
	TSharedRef<FJsonObject> InvMin = MakeShared<FJsonObject>();
	TSharedRef<FJsonObject> InvMax = MakeShared<FJsonObject>();
	InvMin->SetNumberField(TEXT("x"), 5.0);
	InvMin->SetNumberField(TEXT("y"), 0.0);
	InvMin->SetNumberField(TEXT("z"), 0.0);
	InvMax->SetNumberField(TEXT("x"), 1.0);
	InvMax->SetNumberField(TEXT("y"), 1.0);
	InvMax->SetNumberField(TEXT("z"), 1.0);
	Inverted->SetObjectField(TEXT("min"), InvMin);
	Inverted->SetObjectField(TEXT("max"), InvMax);
	TSharedPtr<FJsonObject> Result;
	TestFalse(TEXT("inverted bounds do not mutate"), Registry.ExecuteTool(TEXT("Niagara"), ToolName, Inverted, Result));
	TestEqual(TEXT("still CPU before a valid write"), System->GetEmitterHandles()[0].GetEmitterData()->SimTarget, ENiagaraSimTarget::CPUSim);

	TSharedRef<FJsonObject> Gpu = BaseRequest(SystemPath, TEXT("ConfigEmitter"), TEXT("GPUComputeSim"));
	TSharedRef<FJsonObject> Min = MakeShared<FJsonObject>();
	TSharedRef<FJsonObject> Max = MakeShared<FJsonObject>();
	Min->SetNumberField(TEXT("x"), -40.0);
	Min->SetNumberField(TEXT("y"), -40.0);
	Min->SetNumberField(TEXT("z"), -40.0);
	Max->SetNumberField(TEXT("x"), 80.0);
	Max->SetNumberField(TEXT("y"), 80.0);
	Max->SetNumberField(TEXT("z"), 80.0);
	Gpu->SetObjectField(TEXT("min"), Min);
	Gpu->SetObjectField(TEXT("max"), Max);
	const bool bGpuCall = Registry.ExecuteTool(TEXT("Niagara"), ToolName, Gpu, Result);
	if (!bGpuCall || !Succeeded(Result))
	{
		AddError(FString::Printf(TEXT("GPU configuration failed: %s"), *ErrorCode(Result)));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}
	const FVersionedNiagaraEmitterData* GpuData = System->GetEmitterHandles().Num() == 1
		? System->GetEmitterHandles()[0].GetEmitterData()
		: nullptr;
	if (!GpuData)
	{
		AddError(TEXT("GPU readback emitter data is missing."));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}
	TestEqual(TEXT("readback SimTarget is GPU"), GpuData->SimTarget, ENiagaraSimTarget::GPUComputeSim);
	TestEqual(TEXT("emitter bounds mode is Fixed"), GpuData->CalculateBoundsMode, ENiagaraEmitterCalculateBoundMode::Fixed);
	TestTrue(TEXT("emitter bounds min x"), GpuData->FixedBounds.Min.X == -40.0);
	TestTrue(TEXT("emitter bounds min y"), GpuData->FixedBounds.Min.Y == -40.0);
	TestTrue(TEXT("emitter bounds min z"), GpuData->FixedBounds.Min.Z == -40.0);
	TestTrue(TEXT("emitter bounds max x"), GpuData->FixedBounds.Max.X == 80.0);
	TestTrue(TEXT("emitter bounds max y"), GpuData->FixedBounds.Max.Y == 80.0);
	TestTrue(TEXT("emitter bounds max z"), GpuData->FixedBounds.Max.Z == 80.0);
	FEmitterState AfterGpu;
	if (!CaptureEmitterState(System, AfterGpu)
		|| AfterGpu.bSystemFixed != BeforeGpu.bSystemFixed
		|| !AfterGpu.SystemMin.Equals(BeforeGpu.SystemMin, 0.0)
		|| !AfterGpu.SystemMax.Equals(BeforeGpu.SystemMax, 0.0))
	{
		AddError(TEXT("System bounds changed without apply_system_fixed_bounds."));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}

	bool bDispatch = true;
	bool bHealthy = false;
	bool bPending = true;
	bool bWaited = false;
	bool bSaved = true;
	FString ReportedTarget;
	const TSharedPtr<FJsonObject>* ReportedBounds = nullptr;
	double ReportedMinX = 0.0;
	double ReportedMinY = 0.0;
	double ReportedMinZ = 0.0;
	double ReportedMaxX = 0.0;
	double ReportedMaxY = 0.0;
	double ReportedMaxZ = 0.0;
	const TSharedPtr<FJsonObject>* GpuScript = nullptr;
	bool bPresent = false;
	bool bCanRun = false;
	bool bReady = false;
	FString Status;
	const UEnum* StatusEnum = StaticEnum<ENiagaraScriptCompileStatus>();
	const FString UpToDate = StatusEnum
		? StatusEnum->GetNameStringByValue(static_cast<int64>(ENiagaraScriptCompileStatus::NCS_UpToDate))
		: FString();
	if (UpToDate.IsEmpty()
		|| !RequireBool(Result, TEXT("gpu_dispatch"), bDispatch) || bDispatch
		|| !RequireBool(Result, TEXT("compile_healthy"), bHealthy) || !bHealthy
		|| !RequireBool(Result, TEXT("outstanding_compilation"), bPending) || bPending
		|| !RequireBool(Result, TEXT("compile_waited_including_gpu_shaders"), bWaited) || !bWaited
		|| !RequireBool(Result, TEXT("saved"), bSaved) || bSaved
		|| !RequireString(Result, TEXT("sim_target"), ReportedTarget)
		|| ReportedTarget != EnumValueName(StaticEnum<ENiagaraSimTarget>(), static_cast<int64>(ENiagaraSimTarget::GPUComputeSim))
		|| !Result->TryGetObjectField(TEXT("fixed_bounds"), ReportedBounds) || !ReportedBounds
		|| !RequireVec3(*ReportedBounds, TEXT("min"), ReportedMinX, ReportedMinY, ReportedMinZ)
		|| !RequireVec3(*ReportedBounds, TEXT("max"), ReportedMaxX, ReportedMaxY, ReportedMaxZ)
		|| ReportedMinX != -40.0 || ReportedMinY != -40.0 || ReportedMinZ != -40.0
		|| ReportedMaxX != 80.0 || ReportedMaxY != 80.0 || ReportedMaxZ != 80.0
		|| !Result->TryGetObjectField(TEXT("gpu_script"), GpuScript) || !GpuScript
		|| !RequireBool(*GpuScript, TEXT("present"), bPresent) || !bPresent
		|| !RequireBool(*GpuScript, TEXT("can_be_run_on_gpu"), bCanRun) || !bCanRun
		|| !RequireBool(*GpuScript, TEXT("is_ready_to_run"), bReady) || !bReady
		|| !RequireString(*GpuScript, TEXT("status"), Status) || Status != UpToDate)
	{
		AddError(FString::Printf(
			TEXT("GPU configuration is not shader-ready. status='%s' expected='%s' compile_healthy=%s pending=%s."),
			*Status,
			*UpToDate,
			bHealthy ? TEXT("true") : TEXT("false"),
			bPending ? TEXT("true") : TEXT("false")));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}

	Gpu->SetBoolField(TEXT("apply_system_fixed_bounds"), true);
	if (!Registry.ExecuteTool(TEXT("Niagara"), ToolName, Gpu, Result) || !Succeeded(Result))
	{
		AddError(TEXT("opt-in system bounds write failed."));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}
	const FBox SystemBounds = System->GetFixedBounds();
	bool bSystemEnabled = false;
	bool bSystemWritten = false;
	bool bOptInHealthy = false;
	bool bOptInPending = true;
	FString OptInStatus;
	const TSharedPtr<FJsonObject>* OptInGpu = nullptr;
	if (!System->bFixedBounds
		|| SystemBounds.Min.X != -40.0 || SystemBounds.Min.Y != -40.0 || SystemBounds.Min.Z != -40.0
		|| SystemBounds.Max.X != 80.0 || SystemBounds.Max.Y != 80.0 || SystemBounds.Max.Z != 80.0
		|| !RequireBool(Result, TEXT("system_fixed_bounds_enabled"), bSystemEnabled) || !bSystemEnabled
		|| !RequireBool(Result, TEXT("system_fixed_bounds_written"), bSystemWritten) || !bSystemWritten
		|| !RequireBool(Result, TEXT("compile_healthy"), bOptInHealthy) || !bOptInHealthy
		|| !RequireBool(Result, TEXT("outstanding_compilation"), bOptInPending) || bOptInPending
		|| !Result->TryGetObjectField(TEXT("gpu_script"), OptInGpu) || !OptInGpu
		|| !RequireString(*OptInGpu, TEXT("status"), OptInStatus) || OptInStatus != UpToDate)
	{
		AddError(TEXT("Opt-in system bounds were not applied on every axis."));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}

	TSharedRef<FJsonObject> Cpu = BaseRequest(SystemPath, TEXT("ConfigEmitter"), TEXT("CPUSim"));
	if (!Registry.ExecuteTool(TEXT("Niagara"), ToolName, Cpu, Result) || !Succeeded(Result))
	{
		AddError(FString::Printf(TEXT("CPU switch failed: %s"), *ErrorCode(Result)));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}
	const FVersionedNiagaraEmitterData* CpuData = System->GetEmitterHandles().Num() == 1
		? System->GetEmitterHandles()[0].GetEmitterData()
		: nullptr;
	bool bCpuHealthy = false;
	bool bCpuPending = true;
	bool bCpuDispatch = true;
	FString CpuTarget;
	double SpawnRate = 0.0;
	if (!CpuData
		|| CpuData->SimTarget != ENiagaraSimTarget::CPUSim
		|| !RequireBool(Result, TEXT("compile_healthy"), bCpuHealthy) || !bCpuHealthy
		|| !RequireBool(Result, TEXT("outstanding_compilation"), bCpuPending) || bCpuPending
		|| !RequireBool(Result, TEXT("gpu_dispatch"), bCpuDispatch) || bCpuDispatch
		|| !RequireString(Result, TEXT("sim_target"), CpuTarget)
		|| CpuTarget != EnumValueName(StaticEnum<ENiagaraSimTarget>(), static_cast<int64>(ENiagaraSimTarget::CPUSim))
		|| !ReadSpawnRate(SystemPath, SpawnRate)
		|| SpawnRate != 17.5)
	{
		AddError(FString::Printf(TEXT("CPU return did not preserve SpawnRate 17.5 with a clean compile. spawn=%f"), SpawnRate));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}

	ReleaseAsset(System);
	ReleaseAsset(Emitter);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraEmitterLocalSpaceRefusalTest,
	"VFXForge.Niagara.EmitterLocalSpaceRefusal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraEmitterLocalSpaceRefusalTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FVFXForgeNiagaraToolset Toolset;
	FVFXForgeToolRegistry Registry;
	Toolset.RegisterTools(Registry);

	const TSharedRef<FJsonObject> Describe = Registry.DescribeToolset(TEXT("Niagara"));
	const TSharedPtr<FJsonObject>* Entry = FindTool(Describe, LocalSpaceToolName);
	if (!Entry)
	{
		AddError(TEXT("set_niagara_emitter_local_space is not registered."));
		return false;
	}
	// Schema property declarations
	TestEqual(TEXT("asset_path declared string property"), SchemaPropType(Entry, TEXT("asset_path")), FString(TEXT("string")));
	TestEqual(TEXT("system_path declared string property (legacy alias)"), SchemaPropType(Entry, TEXT("system_path")), FString(TEXT("string")));
	TestEqual(TEXT("emitter_name declared string property"), SchemaPropType(Entry, TEXT("emitter_name")), FString(TEXT("string")));
	TestEqual(TEXT("local_space declared boolean property"), SchemaPropType(Entry, TEXT("local_space")), FString(TEXT("boolean")));
	TestEqual(TEXT("save_asset declared boolean property"), SchemaPropType(Entry, TEXT("save_asset")), FString(TEXT("boolean")));

	// Required array membership: asset_path and system_path are excluded due to mutual alias support in NSchema
	TestFalse(TEXT("asset_path excluded from required array due to alias mechanism"), SchemaRequires(Entry, TEXT("asset_path")));
	TestFalse(TEXT("system_path excluded from required array due to alias mechanism"), SchemaRequires(Entry, TEXT("system_path")));
	TestTrue(TEXT("emitter_name is required in schema"), SchemaRequires(Entry, TEXT("emitter_name")));
	TestTrue(TEXT("local_space is required in schema"), SchemaRequires(Entry, TEXT("local_space")));
	TestFalse(TEXT("save_asset defaults and is not required in schema"), SchemaRequires(Entry, TEXT("save_asset")));

	TSharedPtr<FJsonObject> Result;

	// Public registry dispatch negative tests:
	// 1. Missing BOTH paths (must include valid emitter_name and local_space so failure tests path requirement, not bool)
	TSharedRef<FJsonObject> MissingBothPaths = MakeShared<FJsonObject>();
	MissingBothPaths->SetStringField(TEXT("emitter_name"), TEXT("Emitter"));
	MissingBothPaths->SetBoolField(TEXT("local_space"), true);
	TestFalse(TEXT("missing both asset_path and system_path is refused"), Registry.ExecuteTool(TEXT("Niagara"), LocalSpaceToolName, MissingBothPaths, Result));
	TestEqual(TEXT("missing both paths code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	// 2. Conflicting nonempty paths (asset_path != system_path) with valid emitter_name and local_space
	TSharedRef<FJsonObject> ConflictingPaths = MakeShared<FJsonObject>();
	ConflictingPaths->SetStringField(TEXT("asset_path"), TEXT("/Game/VFXForge/Tests/PathA.PathA"));
	ConflictingPaths->SetStringField(TEXT("system_path"), TEXT("/Game/VFXForge/Tests/PathB.PathB"));
	ConflictingPaths->SetStringField(TEXT("emitter_name"), TEXT("Emitter"));
	ConflictingPaths->SetBoolField(TEXT("local_space"), true);
	TestFalse(TEXT("conflicting asset_path and system_path is refused"), Registry.ExecuteTool(TEXT("Niagara"), LocalSpaceToolName, ConflictingPaths, Result));
	TestEqual(TEXT("conflicting paths code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	// 3. Canonical nonexistent asset_path only
	TSharedRef<FJsonObject> NonExistentCanonical = BaseLocalSpaceRequest(TEXT("/Game/VFXForge/Tests/DoesNotExist.DoesNotExist"), TEXT("Emitter"), true);
	TestFalse(TEXT("canonical nonexistent asset_path is refused"), Registry.ExecuteTool(TEXT("Niagara"), LocalSpaceToolName, NonExistentCanonical, Result));
	TestEqual(TEXT("canonical nonexistent code"), ErrorCode(Result), FString(TEXT("ASSET_NOT_FOUND")));

	// 4. Legacy alias-only nonexistent system_path
	TSharedRef<FJsonObject> NonExistentAliasOnly = MakeShared<FJsonObject>();
	NonExistentAliasOnly->SetStringField(TEXT("system_path"), TEXT("/Game/VFXForge/Tests/DoesNotExistAlias.DoesNotExistAlias"));
	NonExistentAliasOnly->SetStringField(TEXT("emitter_name"), TEXT("Emitter"));
	NonExistentAliasOnly->SetBoolField(TEXT("local_space"), true);
	TestFalse(TEXT("alias-only nonexistent system_path is normalized and refused"), Registry.ExecuteTool(TEXT("Niagara"), LocalSpaceToolName, NonExistentAliasOnly, Result));
	TestEqual(TEXT("alias-only nonexistent code"), ErrorCode(Result), FString(TEXT("ASSET_NOT_FOUND")));

	// NOTE: Positive alias execution (running a full mutation or no-op using system_path alias) is verified structurally via alias normalization above; dedicated positive execution fixture deferred.

	// Missing local_space
	TSharedRef<FJsonObject> MissingLocalSpace = MakeShared<FJsonObject>();
	MissingLocalSpace->SetStringField(TEXT("asset_path"), TEXT("/Game/VFXForge/Tests/DoesNotExist.DoesNotExist"));
	MissingLocalSpace->SetStringField(TEXT("emitter_name"), TEXT("Emitter"));
	TestFalse(TEXT("missing local_space is refused"), Registry.ExecuteTool(TEXT("Niagara"), LocalSpaceToolName, MissingLocalSpace, Result));
	TestEqual(TEXT("missing local_space code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	// Null local_space
	TSharedRef<FJsonObject> NullLocalSpace = MakeShared<FJsonObject>();
	NullLocalSpace->SetStringField(TEXT("asset_path"), TEXT("/Game/VFXForge/Tests/DoesNotExist.DoesNotExist"));
	NullLocalSpace->SetStringField(TEXT("emitter_name"), TEXT("Emitter"));
	NullLocalSpace->SetField(TEXT("local_space"), MakeShared<FJsonValueNull>());
	TestFalse(TEXT("null local_space is refused"), Registry.ExecuteTool(TEXT("Niagara"), LocalSpaceToolName, NullLocalSpace, Result));
	TestEqual(TEXT("null local_space code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	// Numeric local_space
	TSharedRef<FJsonObject> NumericLocalSpace = BaseLocalSpaceRequest(TEXT("/Game/VFXForge/Tests/DoesNotExist.DoesNotExist"), TEXT("Emitter"), true);
	NumericLocalSpace->SetNumberField(TEXT("local_space"), 1.0);
	TestFalse(TEXT("numeric local_space is refused"), Registry.ExecuteTool(TEXT("Niagara"), LocalSpaceToolName, NumericLocalSpace, Result));
	TestEqual(TEXT("numeric local_space code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	// String local_space
	TSharedRef<FJsonObject> StringLocalSpace = BaseLocalSpaceRequest(TEXT("/Game/VFXForge/Tests/DoesNotExist.DoesNotExist"), TEXT("Emitter"), true);
	StringLocalSpace->SetStringField(TEXT("local_space"), TEXT("true"));
	TestFalse(TEXT("string local_space is refused"), Registry.ExecuteTool(TEXT("Niagara"), LocalSpaceToolName, StringLocalSpace, Result));
	TestEqual(TEXT("string local_space code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	// Numeric save_asset
	TSharedRef<FJsonObject> NumericSaveAsset = BaseLocalSpaceRequest(TEXT("/Game/VFXForge/Tests/DoesNotExist.DoesNotExist"), TEXT("Emitter"), true);
	NumericSaveAsset->SetNumberField(TEXT("save_asset"), 1.0);
	TestFalse(TEXT("numeric save_asset is refused"), Registry.ExecuteTool(TEXT("Niagara"), LocalSpaceToolName, NumericSaveAsset, Result));
	TestEqual(TEXT("numeric save_asset code"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	// Non-project asset path
	TSharedRef<FJsonObject> NonProject = BaseLocalSpaceRequest(TEXT("/Engine/VFXForge/Tests/EngineSystem.EngineSystem"), TEXT("Emitter"), true);
	TestFalse(TEXT("non-project asset is refused"), Registry.ExecuteTool(TEXT("Niagara"), LocalSpaceToolName, NonProject, Result));
	TestEqual(TEXT("non-project asset code"), ErrorCode(Result), FString(TEXT("TARGET_NOT_PROJECT_ASSET")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraEmitterLocalSpaceExecutionTest,
	"VFXForge.Niagara.EmitterLocalSpaceExecution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraEmitterLocalSpaceExecutionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const FString Folder = FString::Printf(TEXT("/Game/VFXForge/Tests/LocalSpace_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	FString SystemPath;
	UNiagaraSystem* System = nullptr;
	UNiagaraEmitter* Emitter = nullptr;
	if (!CreateBlankStack(*this, Folder, TEXT("NS_LocalSpace"), TEXT("NE_LocalSpace"), TEXT("LocalSpaceEmitter"), SystemPath, System, Emitter))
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
		Add->SetStringField(TEXT("emitter_name"), TEXT("LocalSpaceEmitter"));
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
	Renderer->SetStringField(TEXT("emitter_name"), TEXT("LocalSpaceEmitter"));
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
	Spawn->SetStringField(TEXT("emitter_name"), TEXT("LocalSpaceEmitter"));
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

	// Fixture normal sequence: EnsureFullyLoaded -> RequestCompile/Wait -> refetch -> readiness/compile audit
	System->EnsureFullyLoaded();
	System->RequestCompile(false, nullptr, nullptr);
	System->WaitForCompilationComplete(false, false);
	const FVersionedNiagaraEmitterData* InitialData = System->GetEmitterHandles()[0].GetEmitterData();
	if (!InitialData)
	{
		AddError(TEXT("Initial emitter data missing."));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}
	if (!System->IsReadyToRun())
	{
		AddError(TEXT("Authored CPU fixture is not ready to run after initial compile."));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}

	TSharedPtr<FJsonObject> Result;

	// Test unknown emitter guard
	TSharedRef<FJsonObject> GhostReq = BaseLocalSpaceRequest(SystemPath, TEXT("GhostEmitter"), true);
	TestFalse(TEXT("unknown emitter is refused"), Registry.ExecuteTool(TEXT("Niagara"), LocalSpaceToolName, GhostReq, Result));
	TestEqual(TEXT("unknown emitter error code"), ErrorCode(Result), FString(TEXT("EMITTER_NOT_FOUND")));

	// Test stateless refusal via native SetEmitterMode API
	System->GetEmitterHandles()[0].SetEmitterMode(*System, ENiagaraEmitterMode::Stateless);
	TSharedRef<FJsonObject> StatelessReq = BaseLocalSpaceRequest(SystemPath, TEXT("LocalSpaceEmitter"), true);
	TestFalse(TEXT("stateless emitter is refused"), Registry.ExecuteTool(TEXT("Niagara"), LocalSpaceToolName, StatelessReq, Result));
	TestEqual(TEXT("stateless emitter error code"), ErrorCode(Result), FString(TEXT("STATELESS_EMITTER_UNSUPPORTED")));

	// Mode restore: SetEmitterMode back to Standard retains StatelessEmitter pointer
	System->GetEmitterHandles()[0].SetEmitterMode(*System, ENiagaraEmitterMode::Standard);
	System->EnsureFullyLoaded();
	System->RequestCompile(false, nullptr, nullptr);
	System->WaitForCompilationComplete(false, false);

	const FVersionedNiagaraEmitterData* RestoredData = System->GetEmitterHandles()[0].GetEmitterData();
	if (!RestoredData || !System->IsReadyToRun())
	{
		AddError(TEXT("System is not ready to run after restoring mode to Standard."));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}

	TestEqual(TEXT("emitter mode restored to Standard"), System->GetEmitterHandles()[0].GetEmitterMode(), ENiagaraEmitterMode::Standard);
	TestNotNull(TEXT("stateless emitter pointer retained after mode restore"), System->GetEmitterHandles()[0].GetStatelessEmitter());

	// Assert Standard + retained stateless pointer is accepted with no-op after restore
	TSharedRef<FJsonObject> RetainedStatelessNoOpReq = BaseLocalSpaceRequest(SystemPath, TEXT("LocalSpaceEmitter"), false);
	RetainedStatelessNoOpReq->SetBoolField(TEXT("save_asset"), false);
	TestTrue(TEXT("no-op accepted with retained stateless emitter pointer"), Registry.ExecuteTool(TEXT("Niagara"), LocalSpaceToolName, RetainedStatelessNoOpReq, Result));
	TestTrue(TEXT("no-op succeeded with retained stateless pointer"), Succeeded(Result));
	bool bRetainedNoOp = false;
	TestTrue(TEXT("no-op reports true with retained stateless pointer"), Result.IsValid() && Result->TryGetBoolField(TEXT("no_op"), bRetainedNoOp) && bRetainedNoOp);

	// Verify SpawnRate baseline again after mode restore
	double SpawnRateAfterRestore = 0.0;
	TestTrue(TEXT("SpawnRate baseline 17.5 verified after mode restore"), ReadSpawnRate(SystemPath, SpawnRateAfterRestore, TEXT("LocalSpaceEmitter")) && SpawnRateAfterRestore == 17.5);

	// NOTE: Ambiguous emitter refusal test (AMBIGUOUS_EMITTER) is deferred:
	// UNiagaraSystem does not allow authoring multiple emitter handles with duplicate names through
	// standard editor operations without violating Niagara system integrity invariants.
	// NOTE: Parent standalone emitter protection test (PARENT_ASSET_PROTECTED) is deferred:
	// Creating an emitter instance with an outer different from the owning UNiagaraSystem requires cross-package
	// artificial mutation or invalid mock objects that risk editor memory corruption.

	// Capture baseline counts, bounds, and settings before writes
	const FVersionedNiagaraEmitterData* ActiveData = System->GetEmitterHandles()[0].GetEmitterData();
	if (!ActiveData)
	{
		AddError(TEXT("Active emitter data missing after mode restore."));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}
	TestFalse(TEXT("active emitter local_space is false"), ActiveData->bLocalSpace);

	const ENiagaraSimTarget BaselineSimTarget = ActiveData->SimTarget;
	const ENiagaraEmitterCalculateBoundMode BaselineBoundsMode = ActiveData->CalculateBoundsMode;
	const FBox BaselineEmitterBounds = ActiveData->FixedBounds;
	const bool bBaselineSystemFixed = System->bFixedBounds;
	const FBox BaselineSystemBounds = System->GetFixedBounds();

	// Snapshot renderer stable identities as ordered class/name paths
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
	TestTrue(TEXT("baseline has 1 renderer"), BaselineRendererIdentities.Num() == 1);

	// Snapshot parent standalone emitter asset baseline bool and clean package dirty state
	UPackage* ParentPackage = Emitter ? Emitter->GetOutermost() : nullptr;
	if (ParentPackage)
	{
		ParentPackage->SetDirtyFlag(false);
	}
	const FVersionedNiagaraEmitterData* ParentInitialData = Emitter ? Emitter->GetLatestEmitterData() : nullptr;
	const bool BaselineParentLocalSpace = ParentInitialData ? ParentInitialData->bLocalSpace : false;
	const bool bBaselineParentDirty = ParentPackage ? ParentPackage->IsDirty() : false;
	TestFalse(TEXT("parent package established clean"), bBaselineParentDirty);

	// Establish clean package baseline for target system after fixture compilation and mode restoration
	System->GetOutermost()->SetDirtyFlag(false);
	TestFalse(TEXT("established clean system package baseline"), System->GetOutermost()->IsDirty());

	// Test No-op save refusal: bLocalSpace already false, save_asset = true must be refused
	TSharedRef<FJsonObject> NoOpSaveRefusedReq = BaseLocalSpaceRequest(SystemPath, TEXT("LocalSpaceEmitter"), false);
	NoOpSaveRefusedReq->SetBoolField(TEXT("save_asset"), true);
	TestFalse(TEXT("no-op save_asset is refused"), Registry.ExecuteTool(TEXT("Niagara"), LocalSpaceToolName, NoOpSaveRefusedReq, Result));
	TestEqual(TEXT("no-op save_asset error code"), ErrorCode(Result), FString(TEXT("NO_OP_SAVE_REFUSED")));

	// Test No-op clean success: bLocalSpace already false, save_asset = false
	TSharedRef<FJsonObject> NoOpCleanReq = BaseLocalSpaceRequest(SystemPath, TEXT("LocalSpaceEmitter"), false);
	NoOpCleanReq->SetBoolField(TEXT("save_asset"), false);
	TestTrue(TEXT("no-op clean call succeeds"), Registry.ExecuteTool(TEXT("Niagara"), LocalSpaceToolName, NoOpCleanReq, Result));
	bool bNoOp = false;
	TestTrue(TEXT("no-op clean reports no_op true"), Result.IsValid() && Result->TryGetBoolField(TEXT("no_op"), bNoOp) && bNoOp);
	bool bNoOpPending = true;
	TestTrue(TEXT("no-op reports outstanding_compilation false"), Result.IsValid() && Result->TryGetBoolField(TEXT("outstanding_compilation"), bNoOpPending) && !bNoOpPending);
	bool bNoOpWaited = true;
	TestTrue(TEXT("no-op reports compile_waited false"), Result.IsValid() && Result->TryGetBoolField(TEXT("compile_waited_including_gpu_shaders"), bNoOpWaited) && !bNoOpWaited);
	TestFalse(TEXT("no-op clean leaves package clean"), System->GetOutermost()->IsDirty());

	// Test Preexisting dirty preservation as a separate case: when package was already dirty, no-op does not clear dirty
	System->GetOutermost()->SetDirtyFlag(true);
	TestTrue(TEXT("preexisting dirty no-op call succeeds"), Registry.ExecuteTool(TEXT("Niagara"), LocalSpaceToolName, NoOpCleanReq, Result));
	TestTrue(TEXT("preexisting dirty is preserved on no-op"), System->GetOutermost()->IsDirty());
	System->GetOutermost()->SetDirtyFlag(false);

	// False -> True Transition (Mutation)
	TSharedRef<FJsonObject> MakeLocalReq = BaseLocalSpaceRequest(SystemPath, TEXT("LocalSpaceEmitter"), true);
	MakeLocalReq->SetBoolField(TEXT("save_asset"), false);
	if (!Registry.ExecuteTool(TEXT("Niagara"), LocalSpaceToolName, MakeLocalReq, Result) || !Succeeded(Result))
	{
		AddError(FString::Printf(TEXT("Failed setting local_space true: %s"), *ErrorCode(Result)));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}

	bool bReportedLocal = false;
	bool bReportedNoOp = true;
	bool bReportedHealthy = false;
	TestTrue(TEXT("result reports local_space true"), Result->TryGetBoolField(TEXT("local_space"), bReportedLocal) && bReportedLocal);
	TestTrue(TEXT("result reports no_op false on change"), Result->TryGetBoolField(TEXT("no_op"), bReportedNoOp) && !bReportedNoOp);
	TestTrue(TEXT("result reports compile_healthy true"), Result->TryGetBoolField(TEXT("compile_healthy"), bReportedHealthy) && bReportedHealthy);

	const FVersionedNiagaraEmitterData* LocalData = System->GetEmitterHandles()[0].GetEmitterData();
	TestNotNull(TEXT("LocalData valid"), LocalData);
	if (LocalData)
	{
		TestTrue(TEXT("native bLocalSpace is true"), LocalData->bLocalSpace);
		TestEqual(TEXT("SimTarget preserved as CPUSim"), LocalData->SimTarget, BaselineSimTarget);
		TestEqual(TEXT("CalculateBoundsMode preserved"), LocalData->CalculateBoundsMode, BaselineBoundsMode);
		TestTrue(TEXT("emitter fixed bounds preserved"), LocalData->FixedBounds.Min.Equals(BaselineEmitterBounds.Min, 0.0) && LocalData->FixedBounds.Max.Equals(BaselineEmitterBounds.Max, 0.0));
		TestEqual(TEXT("system fixed bounds enabled preserved"), System->bFixedBounds, bBaselineSystemFixed);
		TestTrue(TEXT("system fixed bounds min preserved"), System->GetFixedBounds().Min.Equals(BaselineSystemBounds.Min, 0.0));
		TestTrue(TEXT("system fixed bounds max preserved"), System->GetFixedBounds().Max.Equals(BaselineSystemBounds.Max, 0.0));
		TestEqual(TEXT("renderer identities preserved"), GetRendererIdentities(LocalData), BaselineRendererIdentities);
	}

	// Verify Parent standalone emitter asset preservation after true transition
	const FVersionedNiagaraEmitterData* ParentAfterTrue = Emitter ? Emitter->GetLatestEmitterData() : nullptr;
	TestTrue(TEXT("parent local_space preserved after true transition"), ParentAfterTrue && ParentAfterTrue->bLocalSpace == BaselineParentLocalSpace);
	TestTrue(TEXT("parent package dirty state preserved after true transition"), ParentPackage && ParentPackage->IsDirty() == bBaselineParentDirty);

	// Public Inspection Verification
	bool bInspectedLocal = false;
	TestTrue(TEXT("inspection reads local_space true"), ReadInspectedLocalSpace(SystemPath, TEXT("LocalSpaceEmitter"), bInspectedLocal) && bInspectedLocal);

	// Module Input Preservation (explicitly passing LocalSpaceEmitter)
	double PreservedSpawnRate = 0.0;
	TestTrue(TEXT("SpawnRate 17.5 preserved after local_space change"), ReadSpawnRate(SystemPath, PreservedSpawnRate, TEXT("LocalSpaceEmitter")) && PreservedSpawnRate == 17.5);

	// True -> False Transition (Roundtrip)
	TSharedRef<FJsonObject> MakeWorldReq = BaseLocalSpaceRequest(SystemPath, TEXT("LocalSpaceEmitter"), false);
	MakeWorldReq->SetBoolField(TEXT("save_asset"), false);
	if (!Registry.ExecuteTool(TEXT("Niagara"), LocalSpaceToolName, MakeWorldReq, Result) || !Succeeded(Result))
	{
		AddError(FString::Printf(TEXT("Failed setting local_space false: %s"), *ErrorCode(Result)));
		ReleaseAsset(System);
		ReleaseAsset(Emitter);
		return false;
	}

	TestTrue(TEXT("result reports local_space false"), Result->TryGetBoolField(TEXT("local_space"), bReportedLocal) && !bReportedLocal);
	TestTrue(TEXT("result reports no_op false on second change"), Result->TryGetBoolField(TEXT("no_op"), bReportedNoOp) && !bReportedNoOp);

	const FVersionedNiagaraEmitterData* WorldData = System->GetEmitterHandles()[0].GetEmitterData();
	TestNotNull(TEXT("WorldData valid"), WorldData);
	if (WorldData)
	{
		TestFalse(TEXT("native bLocalSpace restored to false"), WorldData->bLocalSpace);
		TestEqual(TEXT("SimTarget preserved as CPUSim on roundtrip"), WorldData->SimTarget, BaselineSimTarget);
		TestEqual(TEXT("CalculateBoundsMode preserved on roundtrip"), WorldData->CalculateBoundsMode, BaselineBoundsMode);
		TestTrue(TEXT("emitter fixed bounds preserved on roundtrip"), WorldData->FixedBounds.Min.Equals(BaselineEmitterBounds.Min, 0.0) && WorldData->FixedBounds.Max.Equals(BaselineEmitterBounds.Max, 0.0));
		TestEqual(TEXT("system fixed bounds enabled preserved on roundtrip"), System->bFixedBounds, bBaselineSystemFixed);
		TestTrue(TEXT("system fixed bounds min preserved on roundtrip"), System->GetFixedBounds().Min.Equals(BaselineSystemBounds.Min, 0.0));
		TestTrue(TEXT("system fixed bounds max preserved on roundtrip"), System->GetFixedBounds().Max.Equals(BaselineSystemBounds.Max, 0.0));
		TestEqual(TEXT("renderer identities preserved on roundtrip"), GetRendererIdentities(WorldData), BaselineRendererIdentities);
	}

	// Verify Parent standalone emitter asset preservation after false transition
	const FVersionedNiagaraEmitterData* ParentAfterFalse = Emitter ? Emitter->GetLatestEmitterData() : nullptr;
	TestTrue(TEXT("parent local_space preserved after false transition"), ParentAfterFalse && ParentAfterFalse->bLocalSpace == BaselineParentLocalSpace);
	TestTrue(TEXT("parent package dirty state preserved after false transition"), ParentPackage && ParentPackage->IsDirty() == bBaselineParentDirty);

	bool bInspectedWorld = true;
	TestTrue(TEXT("inspection reads local_space false"), ReadInspectedLocalSpace(SystemPath, TEXT("LocalSpaceEmitter"), bInspectedWorld) && !bInspectedWorld);

	double FinalSpawnRate = 0.0;
	TestTrue(TEXT("SpawnRate 17.5 preserved on roundtrip"), ReadSpawnRate(SystemPath, FinalSpawnRate, TEXT("LocalSpaceEmitter")) && FinalSpawnRate == 17.5);

	ReleaseAsset(System);
	ReleaseAsset(Emitter);
	return true;
}

#endif
