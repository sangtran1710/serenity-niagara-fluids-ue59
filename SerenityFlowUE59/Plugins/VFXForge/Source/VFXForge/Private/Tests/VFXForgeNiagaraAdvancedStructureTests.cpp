#if WITH_DEV_AUTOMATION_TESTS

#include "AssetRegistry/AssetRegistryModule.h"
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraScript.h"
#include "NiagaraScriptSource.h"
#include "NiagaraSimulationStageBase.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "UObject/Package.h"
#include "VFXForgeNiagaraAdvancedStructureOperations.h"
#include "VFXForgeNiagaraInputSourceOperations.h"
#include "VFXForgeNiagaraInspection.h"
#include "VFXForgeNiagaraModuleInputOperations.h"
#include "VFXForgeNiagaraStackAccess.h"
#include "VFXForgeNiagaraStructureOperations.h"
#include "VFXForgeNiagaraToolset.h"
#include "VFXForgeToolRegistry.h"

namespace VFXForgeNiagaraAdvancedStructureTest
{
const TCHAR* ShapeLocationPath = TEXT("/Niagara/Modules/Spawn/Location/V2/ShapeLocation.ShapeLocation");

bool Success(const TSharedPtr<FJsonObject>& Result)
{
	bool bSuccess = false;
	return Result.IsValid() && Result->TryGetBoolField(TEXT("success"), bSuccess) && bSuccess;
}

FString ErrorCode(const TSharedPtr<FJsonObject>& Result)
{
	FString Code;
	if (Result.IsValid()) Result->TryGetStringField(TEXT("error_code"), Code);
	return Code;
}

TSharedRef<FJsonObject> BaseInput(UNiagaraSystem& System, const TCHAR* EmitterName)
{
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), System.GetPathName());
	Input->SetStringField(TEXT("emitter_name"), EmitterName);
	Input->SetBoolField(TEXT("save_asset"), false);
	return Input;
}

struct FFixture
{
	FString Folder;
	TArray<TObjectPtr<UObject>> Assets;
	UNiagaraSystem* System = nullptr;

	FFixture()
	{
		Folder = FString::Printf(TEXT("/Game/VFXForge/Tests/AdvancedScratch_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
		UPackage* SystemPackage = CreatePackage(*(Folder / TEXT("NS_Advanced")));
		System = SystemPackage
			? NewObject<UNiagaraSystem>(SystemPackage, TEXT("NS_Advanced"), RF_Public | RF_Standalone | RF_Transactional)
			: nullptr;
		if (!System)
		{
			return;
		}
		Assets.Add(System);
		UNiagaraSystemFactoryNew::InitializeSystem(System, true);
		CreateAndAttachEmitter(TEXT("NE_CPU"), TEXT("CPU"), ENiagaraSimTarget::CPUSim);
		CreateAndAttachEmitter(TEXT("NE_GPU"), TEXT("GPU"), ENiagaraSimTarget::GPUComputeSim);
		System->RequestCompile(false, nullptr, nullptr);
		System->WaitForCompilationComplete(false, false);
	}

	void CreateAndAttachEmitter(const TCHAR* AssetName, const TCHAR* HandleName, const ENiagaraSimTarget SimTarget)
	{
		UPackage* Package = CreatePackage(*(Folder / AssetName));
		UNiagaraEmitter* Emitter = Package
			? NewObject<UNiagaraEmitter>(Package, AssetName, RF_Public | RF_Standalone | RF_Transactional)
			: nullptr;
		if (!Emitter)
		{
			return;
		}
		Assets.Add(Emitter);
		UNiagaraEmitterFactoryNew::InitializeEmitter(Emitter, false);
		const FGuid Version = Emitter->GetExposedVersion().VersionGuid;
		if (FVersionedNiagaraEmitterData* Data = Emitter->GetEmitterData(Version))
		{
			Data->SimTarget = SimTarget;
		}
		const FGuid HandleId = FNiagaraEditorUtilities::AddEmitterToSystem(*System, *Emitter, Version, true);
		if (FNiagaraEmitterHandle* Handle = System->GetEmitterHandles().FindByPredicate(
			[&HandleId](const FNiagaraEmitterHandle& Candidate) { return Candidate.GetId() == HandleId; }))
		{
			Handle->SetName(FName(HandleName), *System);
		}
	}

	~FFixture()
	{
		for (int32 Index = Assets.Num() - 1; Index >= 0; --Index)
		{
			UObject* Asset = Assets[Index].Get();
			if (!Asset) continue;
			if (UPackage* Package = Asset->GetOutermost()) Package->SetDirtyFlag(false);
			FAssetRegistryModule::AssetDeleted(Asset);
			Asset->ClearFlags(RF_Public | RF_Standalone);
			Asset->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
			Asset->MarkAsGarbage();
		}
		Assets.Reset();
		CollectGarbage(RF_NoFlags);
		FString Directory;
		if (FPackageName::TryConvertLongPackageNameToFilename(Folder / TEXT(""), Directory)
			&& IFileManager::Get().DirectoryExists(*Directory))
		{
			IFileManager::Get().DeleteDirectory(*Directory, false, true);
		}
	}

	FVersionedNiagaraEmitterData* Data(const TCHAR* HandleName) const
	{
		for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
		{
			if (Handle.GetName() == FName(HandleName))
			{
				const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
				return Instance.Emitter ? Instance.GetEmitterData() : nullptr;
			}
		}
		return nullptr;
	}

	UNiagaraGraph* Graph(const TCHAR* HandleName) const
	{
		FVersionedNiagaraEmitterData* EmitterData = Data(HandleName);
		return EmitterData ? VFXForgeNiagaraStackAccess::GetGraphForSource(EmitterData->GraphSource) : nullptr;
	}
};

bool FindShapeLiteralInput(
	const TSharedPtr<FJsonObject>& Result,
	FString& OutModuleName,
	FString& OutInputName,
	TSharedPtr<FJsonValue>& OutValue)
{
	const TArray<TSharedPtr<FJsonValue>>* Emitters = nullptr;
	if (!Result.IsValid() || !Result->TryGetArrayField(TEXT("emitters"), Emitters) || !Emitters)
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& EmitterValue : *Emitters)
	{
		const TSharedPtr<FJsonObject>* Emitter = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* Stages = nullptr;
		if (!EmitterValue.IsValid() || !EmitterValue->TryGetObject(Emitter) || !Emitter
			|| !(*Emitter)->TryGetArrayField(TEXT("stages"), Stages) || !Stages) continue;
		for (const TSharedPtr<FJsonValue>& StageValue : *Stages)
		{
			const TSharedPtr<FJsonObject>* Stage = nullptr;
			const TArray<TSharedPtr<FJsonValue>>* Modules = nullptr;
			if (!StageValue->TryGetObject(Stage) || !Stage
				|| !(*Stage)->TryGetArrayField(TEXT("modules"), Modules) || !Modules) continue;
			for (const TSharedPtr<FJsonValue>& ModuleValue : *Modules)
			{
				const TSharedPtr<FJsonObject>* Module = nullptr;
				const TArray<TSharedPtr<FJsonValue>>* Inputs = nullptr;
				if (!ModuleValue->TryGetObject(Module) || !Module
					|| !(*Module)->TryGetStringField(TEXT("function_name"), OutModuleName)
					|| !(*Module)->TryGetArrayField(TEXT("inputs"), Inputs) || !Inputs) continue;
				for (const TSharedPtr<FJsonValue>& InputValue : *Inputs)
				{
					const TSharedPtr<FJsonObject>* InputObject = nullptr;
					FString Type;
					bool bModuleInput = false;
					if (!InputValue->TryGetObject(InputObject) || !InputObject
						|| !(*InputObject)->TryGetBoolField(TEXT("is_module_input"), bModuleInput) || !bModuleInput
						|| !(*InputObject)->TryGetStringField(TEXT("name"), OutInputName)
						|| !(*InputObject)->TryGetStringField(TEXT("type"), Type)) continue;
					if (Type.Equals(TEXT("float"), ESearchCase::IgnoreCase))
					{
						OutValue = MakeShared<FJsonValueNumber>(64.0);
						return true;
					}
					if (Type.Contains(TEXT("Vector"), ESearchCase::IgnoreCase) && !Type.Contains(TEXT("2")))
					{
						TSharedRef<FJsonObject> Vector = MakeShared<FJsonObject>();
						Vector->SetNumberField(TEXT("x"), 64.0);
						Vector->SetNumberField(TEXT("y"), 64.0);
						Vector->SetNumberField(TEXT("z"), 32.0);
						OutValue = MakeShared<FJsonValueObject>(Vector);
						return true;
					}
				}
			}
		}
	}
	return false;
}

bool FindShapeEnumInput(
	const TSharedPtr<FJsonObject>& Result,
	FString& OutModuleName,
	FString& OutInputName,
	FString& OutEntryName,
	FString& OutSource)
{
	const TArray<TSharedPtr<FJsonValue>>* Emitters = nullptr;
	if (!Result.IsValid() || !Result->TryGetArrayField(TEXT("emitters"), Emitters) || !Emitters)
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& EmitterValue : *Emitters)
	{
		const TSharedPtr<FJsonObject>* Emitter = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* Stages = nullptr;
		if (!EmitterValue.IsValid() || !EmitterValue->TryGetObject(Emitter) || !Emitter
			|| !(*Emitter)->TryGetArrayField(TEXT("stages"), Stages) || !Stages) continue;
		for (const TSharedPtr<FJsonValue>& StageValue : *Stages)
		{
			const TSharedPtr<FJsonObject>* Stage = nullptr;
			const TArray<TSharedPtr<FJsonValue>>* Modules = nullptr;
			if (!StageValue->TryGetObject(Stage) || !Stage
				|| !(*Stage)->TryGetArrayField(TEXT("modules"), Modules) || !Modules) continue;
			for (const TSharedPtr<FJsonValue>& ModuleValue : *Modules)
			{
				const TSharedPtr<FJsonObject>* Module = nullptr;
				const TArray<TSharedPtr<FJsonValue>>* Inputs = nullptr;
				if (!ModuleValue->TryGetObject(Module) || !Module
					|| !(*Module)->TryGetStringField(TEXT("function_name"), OutModuleName)
					|| !(*Module)->TryGetArrayField(TEXT("inputs"), Inputs) || !Inputs) continue;
				for (const TSharedPtr<FJsonValue>& InputValue : *Inputs)
				{
					const TSharedPtr<FJsonObject>* InputObject = nullptr;
					FString Type;
					FString WriteType;
					if (!InputValue->TryGetObject(InputObject) || !InputObject
						|| !(*InputObject)->TryGetStringField(TEXT("name"), OutInputName)
						|| !(*InputObject)->TryGetStringField(TEXT("type"), Type)
						|| !(*InputObject)->TryGetStringField(TEXT("write_type"), WriteType)
						|| WriteType != TEXT("enum")
						|| !Type.Contains(TEXT("ENiagara_LocationShapes"))) continue;

					(*InputObject)->TryGetStringField(TEXT("source"), OutSource);
					const TSharedPtr<FJsonValue> Value = (*InputObject)->TryGetField(TEXT("value"));
					const TSharedPtr<FJsonObject>* ValueObject = nullptr;
					if (!Value.IsValid() || !Value->TryGetObject(ValueObject) || !ValueObject)
					{
						return false;
					}
					return (*ValueObject)->TryGetStringField(TEXT("display_name"), OutEntryName)
						|| (*ValueObject)->TryGetStringField(TEXT("name"), OutEntryName);
				}
			}
		}
	}
	return false;
}

const TSharedPtr<FJsonObject>* FindInspectedEmitter(
	const TSharedPtr<FJsonObject>& Result,
	const FString& Name)
{
	const TArray<TSharedPtr<FJsonValue>>* Emitters = nullptr;
	if (!Result.IsValid() || !Result->TryGetArrayField(TEXT("emitters"), Emitters) || !Emitters)
	{
		return nullptr;
	}
	for (const TSharedPtr<FJsonValue>& Value : *Emitters)
	{
		const TSharedPtr<FJsonObject>* Emitter = nullptr;
		FString Candidate;
		if (Value.IsValid() && Value->TryGetObject(Emitter) && Emitter
			&& (*Emitter)->TryGetStringField(TEXT("name"), Candidate) && Candidate == Name)
		{
			return Emitter;
		}
	}
	return nullptr;
}
} // namespace VFXForgeNiagaraAdvancedStructureTest

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraShapeLocationModuleTest,
	"VFXForge.Niagara.ShapeLocationModule",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraShapeLocationModuleTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraAdvancedStructureTest;
	FFixture Fixture;
	if (!TestNotNull(TEXT("Advanced fixture System exists"), Fixture.System)) return false;

	TSharedRef<FJsonObject> Add = BaseInput(*Fixture.System, TEXT("CPU"));
	Add->SetStringField(TEXT("stage"), TEXT("ParticleSpawn"));
	Add->SetStringField(TEXT("module_script_path"), ShapeLocationPath);
	TSharedPtr<FJsonObject> Result;
	TestTrue(TEXT("Shape Location is added as a ParticleSpawn module"), FVFXForgeNiagaraStructureOperations::AddModule(Add, Result));
	TestTrue(TEXT("Shape Location add reports success"), Success(Result));

	FVFXForgeNiagaraInspection::FModuleInputQuery Query;
	Query.AssetPath = Fixture.System->GetPathName();
	Query.EmitterName = TEXT("CPU");
	Query.StageLabel = TEXT("ParticleSpawn");
	Query.MaxModules = 16;
	Query.MaxInputsPerModule = 128;
	Result.Reset();
	TestTrue(TEXT("Shape Location inputs are inspectable"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Result));
	FString ModuleName;
	FString InputName;
	TSharedPtr<FJsonValue> LiteralValue;
	if (!TestTrue(TEXT("A real writable Shape Location pin was discovered"), FindShapeLiteralInput(Result, ModuleName, InputName, LiteralValue)))
	{
		return false;
	}

	TSharedRef<FJsonObject> Source = MakeShared<FJsonObject>();
	Source->SetStringField(TEXT("kind"), TEXT("literal"));
	Source->SetField(TEXT("value"), LiteralValue);
	TSharedRef<FJsonObject> Set = BaseInput(*Fixture.System, TEXT("CPU"));
	Set->SetStringField(TEXT("stage"), TEXT("ParticleSpawn"));
	Set->SetStringField(TEXT("module_name"), ModuleName);
	Set->SetStringField(TEXT("input_name"), InputName);
	Set->SetObjectField(TEXT("source"), Source);
	Result.Reset();
	TestTrue(TEXT("A discovered Shape Location pin is configured by the input writer"), FVFXForgeNiagaraInputSourceOperations::SetModuleInputSource(Set, Result));
	TestTrue(TEXT("Shape Location configuration compiles"), Success(Result));

	Query.MaxInputsPerModule = 256;
	Result.Reset();
	TestTrue(TEXT("Shape Location can be re-inspected before setting its enum"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Result));
	FString EnumModuleName;
	FString EnumInputName;
	FString PreviousEnumEntry;
	FString PreviousEnumSource;
	if (!TestTrue(
		TEXT("The Shape Primitive static enum is reported with write_type enum"),
		FindShapeEnumInput(Result, EnumModuleName, EnumInputName, PreviousEnumEntry, PreviousEnumSource)))
	{
		return false;
	}

	TSharedRef<FJsonObject> SetEnum = BaseInput(*Fixture.System, TEXT("CPU"));
	SetEnum->SetStringField(TEXT("stage"), TEXT("ParticleSpawn"));
	SetEnum->SetStringField(TEXT("module_name"), EnumModuleName);
	SetEnum->SetStringField(TEXT("input_name"), EnumInputName);
	SetEnum->SetStringField(TEXT("input_type"), TEXT("enum"));
	SetEnum->SetStringField(TEXT("value"), TEXT("Torus"));
	Result.Reset();
	const bool bEnumSet = FVFXForgeNiagaraModuleInputOperations::SetModuleInput(SetEnum, Result);
	if (!bEnumSet && Result.IsValid())
	{
		AddInfo(FString::Printf(
			TEXT("Static enum writer result: %s - %s"),
			*Result->GetStringField(TEXT("error_code")),
			*Result->GetStringField(TEXT("error_message"))));
	}
	TestTrue(
		TEXT("Shape Primitive is changed to Torus through the static-switch writer"),
		bEnumSet);
	TestTrue(TEXT("Static enum write reports success"), Success(Result));

	Result.Reset();
	TestTrue(TEXT("Shape Location can be inspected after the enum edit"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Result));
	FString AppliedModule;
	FString AppliedInput;
	FString AppliedEntry;
	FString AppliedSource;
	TestTrue(
		TEXT("The static enum remains readable after compile"),
		FindShapeEnumInput(Result, AppliedModule, AppliedInput, AppliedEntry, AppliedSource));
	TestEqual(TEXT("The selected Shape Primitive is Torus"), AppliedEntry, FString(TEXT("Torus")));
	TestEqual(TEXT("The enum value comes from the static switch pin"), AppliedSource, FString(TEXT("static_switch_pin")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraEventAndSimulationStageLifecycleTest,
	"VFXForge.Niagara.EventAndSimulationStageLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraEventAndSimulationStageLifecycleTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraAdvancedStructureTest;
	FFixture Fixture;
	if (!TestNotNull(TEXT("Advanced fixture System exists"), Fixture.System)) return false;
	FVersionedNiagaraEmitterData* CpuData = Fixture.Data(TEXT("CPU"));
	FVersionedNiagaraEmitterData* GpuData = Fixture.Data(TEXT("GPU"));
	if (!TestNotNull(TEXT("CPU emitter data exists"), CpuData)
		|| !TestNotNull(TEXT("GPU emitter data exists"), GpuData)) return false;

	TSharedRef<FJsonObject> AddEvent = BaseInput(*Fixture.System, TEXT("CPU"));
	AddEvent->SetStringField(TEXT("source_emitter"), TEXT("self"));
	AddEvent->SetStringField(TEXT("source_event"), TEXT("Collision"));
	AddEvent->SetStringField(TEXT("execution_mode"), TEXT("EveryParticle"));
	AddEvent->SetNumberField(TEXT("max_events_per_frame"), 32);
	TSharedPtr<FJsonObject> Result;
	if (!TestTrue(TEXT("Event handler add succeeds"), FVFXForgeNiagaraAdvancedStructureOperations::AddEventHandler(AddEvent, Result)))
	{
		if (Result.IsValid()) AddError(Result->GetStringField(TEXT("error_message")));
		return false;
	}
	TestEqual(TEXT("One event handler exists"), CpuData->GetEventHandlers().Num(), 1);
	const UNiagaraScript* EventScript = CpuData->GetEventHandlers()[0].Script;
	if (!TestNotNull(TEXT("Event handler owns a real script"), EventScript)) return false;
	const FGuid EventUsageId = EventScript->GetUsageId();
	TestEqual(TEXT("Event script has ParticleEvent usage"), EventScript->GetUsage(), ENiagaraScriptUsage::ParticleEventScript);
	TestNotNull(TEXT("Event stage owns a graph output"), Fixture.Graph(TEXT("CPU"))->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleEventScript, EventUsageId));

	TSharedRef<FJsonObject> CpuSimRefusal = BaseInput(*Fixture.System, TEXT("CPU"));
	CpuSimRefusal->SetStringField(TEXT("stage_name"), TEXT("MustRefuse"));
	CpuSimRefusal->SetStringField(TEXT("iteration_source"), TEXT("Particles"));
	CpuSimRefusal->SetNumberField(TEXT("num_iterations"), 1);
	CpuSimRefusal->SetStringField(TEXT("execute_behavior"), TEXT("Always"));
	Result.Reset();
	TestFalse(TEXT("Simulation stage is refused on a CPU emitter"), FVFXForgeNiagaraAdvancedStructureOperations::AddSimulationStage(CpuSimRefusal, Result));
	TestEqual(TEXT("CPU refusal is explicit"), ErrorCode(Result), FString(TEXT("GPU_SIM_REQUIRED")));

	auto AddStage = [&Fixture, this](const TCHAR* Name, const int32 Iterations, FGuid& OutUsageId)
	{
		TSharedRef<FJsonObject> Input = BaseInput(*Fixture.System, TEXT("GPU"));
		Input->SetStringField(TEXT("stage_name"), Name);
		Input->SetStringField(TEXT("iteration_source"), TEXT("Particles"));
		Input->SetNumberField(TEXT("num_iterations"), Iterations);
		Input->SetStringField(TEXT("execute_behavior"), TEXT("Always"));
		TSharedPtr<FJsonObject> LocalResult;
		if (!TestTrue(*FString::Printf(TEXT("Add simulation stage %s"), Name), FVFXForgeNiagaraAdvancedStructureOperations::AddSimulationStage(Input, LocalResult)))
		{
			if (LocalResult.IsValid()) AddError(LocalResult->GetStringField(TEXT("error_message")));
			return false;
		}
		return FGuid::Parse(LocalResult->GetStringField(TEXT("usage_id")), OutUsageId);
	};
	FGuid StageAId;
	FGuid StageBId;
	if (!AddStage(TEXT("StageA"), 2, StageAId) || !AddStage(TEXT("StageB"), 3, StageBId)) return false;
	TestEqual(TEXT("Two simulation stages exist"), GpuData->GetSimulationStages().Num(), 2);
	TestNotNull(TEXT("First stage has a graph output"), Fixture.Graph(TEXT("GPU"))->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleSimulationStageScript, StageAId));
	TestNotNull(TEXT("Second stage has a graph output"), Fixture.Graph(TEXT("GPU"))->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleSimulationStageScript, StageBId));

	Result.Reset();
	TestTrue(TEXT("Advanced stage metadata is inspectable"), FVFXForgeNiagaraInspection::Inspect(
		Fixture.System->GetPathName(), 8, 128, Result));
	const TSharedPtr<FJsonObject>* CpuInspection = FindInspectedEmitter(Result, TEXT("CPU"));
	const TSharedPtr<FJsonObject>* GpuInspection = FindInspectedEmitter(Result, TEXT("GPU"));
	if (!TestNotNull(TEXT("CPU emitter appears in inspection"), CpuInspection)
		|| !TestNotNull(TEXT("GPU emitter appears in inspection"), GpuInspection)) return false;
	double InspectedCount = 0.0;
	TestTrue(TEXT("Inspector reports one event handler"), (*CpuInspection)->TryGetNumberField(TEXT("event_handler_count"), InspectedCount) && InspectedCount == 1.0);
	TestTrue(TEXT("Inspector reports two simulation stages"), (*GpuInspection)->TryGetNumberField(TEXT("simulation_stage_count"), InspectedCount) && InspectedCount == 2.0);
	const TArray<TSharedPtr<FJsonValue>>* InspectedStages = nullptr;
	TestTrue(TEXT("Inspector exposes simulation stage details"), (*GpuInspection)->TryGetArrayField(TEXT("simulation_stages"), InspectedStages) && InspectedStages && InspectedStages->Num() == 2);

	TSharedRef<FJsonObject> StaleMove = BaseInput(*Fixture.System, TEXT("GPU"));
	StaleMove->SetNumberField(TEXT("simulation_stage_index"), 1);
	StaleMove->SetNumberField(TEXT("target_index"), 0);
	StaleMove->SetStringField(TEXT("expected_stage_name"), TEXT("StageA"));
	StaleMove->SetStringField(TEXT("expected_usage_id"), StageBId.ToString());
	Result.Reset();
	TestFalse(TEXT("Stale simulation-stage name is refused"), FVFXForgeNiagaraAdvancedStructureOperations::MoveSimulationStage(StaleMove, Result));
	TestEqual(TEXT("Stale guard error"), ErrorCode(Result), FString(TEXT("STALE_PRECONDITION")));

	TSharedRef<FJsonObject> Move = BaseInput(*Fixture.System, TEXT("GPU"));
	Move->SetNumberField(TEXT("simulation_stage_index"), 1);
	Move->SetNumberField(TEXT("target_index"), 0);
	Move->SetStringField(TEXT("expected_stage_name"), TEXT("StageB"));
	Move->SetStringField(TEXT("expected_usage_id"), StageBId.ToString());
	Result.Reset();
	TestTrue(TEXT("Guarded simulation-stage move succeeds"), FVFXForgeNiagaraAdvancedStructureOperations::MoveSimulationStage(Move, Result));
	TestEqual(TEXT("StageB moved to index zero"), GpuData->GetSimulationStages()[0]->SimulationStageName, FName(TEXT("StageB")));

	TSharedRef<FJsonObject> RemoveStage = BaseInput(*Fixture.System, TEXT("GPU"));
	RemoveStage->SetNumberField(TEXT("simulation_stage_index"), 1);
	RemoveStage->SetStringField(TEXT("expected_stage_name"), TEXT("StageA"));
	RemoveStage->SetStringField(TEXT("expected_usage_id"), StageAId.ToString());
	Result.Reset();
	TestTrue(TEXT("Guarded simulation-stage remove succeeds"), FVFXForgeNiagaraAdvancedStructureOperations::RemoveSimulationStage(RemoveStage, Result));
	TestEqual(TEXT("Only one simulation stage remains"), GpuData->GetSimulationStages().Num(), 1);
	TestNull(TEXT("Removed stage graph output is gone"), Fixture.Graph(TEXT("GPU"))->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleSimulationStageScript, StageAId));

	TSharedRef<FJsonObject> RemoveEvent = BaseInput(*Fixture.System, TEXT("CPU"));
	RemoveEvent->SetNumberField(TEXT("event_handler_index"), 0);
	RemoveEvent->SetStringField(TEXT("expected_usage_id"), EventUsageId.ToString());
	Result.Reset();
	TestTrue(TEXT("Guarded event handler remove succeeds"), FVFXForgeNiagaraAdvancedStructureOperations::RemoveEventHandler(RemoveEvent, Result));
	TestEqual(TEXT("Event handler list is empty"), CpuData->GetEventHandlers().Num(), 0);
	TestNull(TEXT("Removed event graph output is gone"), Fixture.Graph(TEXT("CPU"))->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleEventScript, EventUsageId));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraAdvancedStructureRegistrationTest,
	"VFXForge.Niagara.AdvancedStructureRegistration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraAdvancedStructureRegistrationTest::RunTest(const FString& Parameters)
{
	FVFXForgeNiagaraToolset Toolset;
	FVFXForgeToolRegistry Registry;
	Toolset.RegisterTools(Registry);
	const TSharedRef<FJsonObject> Describe = Registry.DescribeToolset(TEXT("Niagara"));
	const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
	if (!TestTrue(TEXT("Niagara tool list exists"), Describe->TryGetArrayField(TEXT("tools"), Tools) && Tools)) return false;
	for (const FString Expected : {
		FString(TEXT("add_niagara_event_handler")), FString(TEXT("remove_niagara_event_handler")),
		FString(TEXT("add_niagara_simulation_stage")), FString(TEXT("remove_niagara_simulation_stage")),
		FString(TEXT("move_niagara_simulation_stage")) })
	{
		bool bFound = false;
		for (const TSharedPtr<FJsonValue>& Value : *Tools)
		{
			const TSharedPtr<FJsonObject>* Tool = nullptr;
			FString Name;
			bool bGated = false;
			if (Value->TryGetObject(Tool) && Tool && (*Tool)->TryGetStringField(TEXT("name"), Name) && Name == Expected)
			{
				bFound = true;
				(*Tool)->TryGetBoolField(TEXT("requires_knowledge_gate"), bGated);
				TestTrue(*FString::Printf(TEXT("%s is knowledge gated"), *Expected), bGated);
				break;
			}
		}
		TestTrue(*FString::Printf(TEXT("%s is registered"), *Expected), bFound);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
