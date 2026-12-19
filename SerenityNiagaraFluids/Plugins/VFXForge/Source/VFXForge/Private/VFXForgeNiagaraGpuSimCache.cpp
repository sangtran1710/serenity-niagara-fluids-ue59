#include "VFXForgeNiagaraGpuSimCache.h"
#include "VFXForgeNiagaraSimulationAudit.h"

#include "Async/TaskGraphInterfaces.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "Misc/CoreDelegates.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "NiagaraComponent.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraGpuComputeDispatchInterface.h"
#include "NiagaraScript.h"
#include "NiagaraSimCache.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemInstanceController.h"
#include "PreviewScene.h"
#include "RHI.h"
#include "RenderingThread.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace
{
constexpr int32 MinSteps = 1;
constexpr int32 MaxSteps = 240;
constexpr int32 DefaultMaxRows = 64;
constexpr int32 MaxRowsCap = 512;
constexpr double MaxDt = 1.0 / 15.0;
constexpr double MaxDurationSeconds = 8.0;
// Checked before each AdvanceSimulation. FlushAndWait_GameThread itself cannot be cancelled.
constexpr double StepDeadlineSeconds = 90.0;

TSharedRef<FJsonObject> Fail(const TCHAR* Code, const TCHAR* Message)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), false);
	Result->SetStringField(TEXT("error_code"), Code);
	Result->SetStringField(TEXT("error_message"), Message);
	Result->SetBoolField(TEXT("saved"), false);
	Result->SetBoolField(TEXT("gpu_dispatch"), false);
	Result->SetBoolField(TEXT("flush_interruptible"), false);
	return Result;
}

bool ReadFiniteNumber(const TSharedPtr<FJsonObject>& In, const TCHAR* Field, double& OutNumber, TSharedPtr<FJsonObject>& Out)
{
	const TSharedPtr<FJsonValue> Value = In.IsValid() ? In->TryGetField(Field) : nullptr;
	if (!Value.IsValid() || Value->Type == EJson::Boolean || Value->Type != EJson::Number
		|| !Value->TryGetNumber(OutNumber) || !FMath::IsFinite(OutNumber))
	{
		Out = Fail(TEXT("INVALID_ARGUMENT"), TEXT("dt and step_count must be finite JSON numbers, not booleans."));
		return false;
	}
	return true;
}

bool ReadWholeNumber(const TSharedPtr<FJsonObject>& In, const TCHAR* Field, bool bRequired, int32 DefaultValue, int32& OutNumber, TSharedPtr<FJsonObject>& Out)
{
	OutNumber = DefaultValue;
	if (!In.IsValid() || !In->HasField(Field))
	{
		if (!bRequired)
		{
			return true;
		}
		Out = Fail(TEXT("INVALID_ARGUMENT"), TEXT("step_count is required."));
		return false;
	}
	double Raw = 0.0;
	if (!ReadFiniteNumber(In, Field, Raw, Out) || FMath::FloorToDouble(Raw) != Raw || Raw < static_cast<double>(MIN_int32) || Raw > static_cast<double>(MAX_int32))
	{
		Out = Fail(TEXT("INVALID_ARGUMENT"), *FString::Printf(TEXT("%s must be a whole number."), Field));
		return false;
	}
	OutNumber = static_cast<int32>(Raw);
	return true;
}

struct FResolvedEmitter
{
	FVersionedNiagaraEmitterData* Data = nullptr;
	FGuid HandleId;
	FString HandleName;
	bool bLocalSpace = false;
};

bool ResolveUniqueEmitter(UNiagaraSystem& System, const FString& RequestedName, FResolvedEmitter& OutEmitter, TSharedPtr<FJsonObject>& Out)
{
	int32 Matches = 0;
	for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
	{
		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		UNiagaraEmitter* Emitter = Instance.Emitter.Get();
		const FString HandleName = Handle.GetName().ToString();
		const FString UniqueName = Emitter ? Emitter->GetUniqueEmitterName() : FString();
		if (!HandleName.Equals(RequestedName, ESearchCase::CaseSensitive)
			&& (UniqueName.IsEmpty() || !UniqueName.Equals(RequestedName, ESearchCase::CaseSensitive)))
		{
			continue;
		}
		++Matches;
		OutEmitter.Data = Emitter ? Emitter->GetEmitterData(Instance.Version) : nullptr;
		OutEmitter.HandleId = Handle.GetId();
		OutEmitter.HandleName = HandleName;
		OutEmitter.bLocalSpace = OutEmitter.Data && OutEmitter.Data->bLocalSpace;
	}
	if (Matches == 0)
	{
		Out = Fail(TEXT("EMITTER_NOT_FOUND"), *FString::Printf(TEXT("No emitter identified by %s."), *RequestedName));
		return false;
	}
	if (Matches != 1 || !OutEmitter.Data)
	{
		Out = Fail(TEXT("AMBIGUOUS_EMITTER"), *FString::Printf(TEXT("Emitter identity %s matched %d emitters."), *RequestedName, Matches));
		return false;
	}
	return true;
}

FResolvedEmitter Refetch(UNiagaraSystem& System, const FGuid& HandleId)
{
	FResolvedEmitter Resolved;
	for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
	{
		if (Handle.GetId() != HandleId)
		{
			continue;
		}
		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		UNiagaraEmitter* Emitter = Instance.Emitter.Get();
		Resolved.Data = Emitter ? Emitter->GetEmitterData(Instance.Version) : nullptr;
		Resolved.HandleId = Handle.GetId();
		Resolved.HandleName = Handle.GetName().ToString();
		Resolved.bLocalSpace = Resolved.Data && Resolved.Data->bLocalSpace;
		break;
	}
	return Resolved;
}

struct FAssetSnapshot
{
	ENiagaraSimTarget SimTarget = ENiagaraSimTarget::CPUSim;
	ENiagaraEmitterCalculateBoundMode BoundsMode{};
	FBox EmitterBounds = FBox(EForceInit::ForceInit);
	bool bSystemFixed = false;
	FBox SystemBounds = FBox(EForceInit::ForceInit);
	bool bDirty = false;
};

FAssetSnapshot TakeSnapshot(UNiagaraSystem& System, const FVersionedNiagaraEmitterData& Data, UPackage* Package)
{
	FAssetSnapshot Snapshot;
	Snapshot.SimTarget = Data.SimTarget;
	Snapshot.BoundsMode = Data.CalculateBoundsMode;
	Snapshot.EmitterBounds = Data.FixedBounds;
	Snapshot.bSystemFixed = System.bFixedBounds;
	Snapshot.SystemBounds = System.GetFixedBounds();
	Snapshot.bDirty = Package && Package->IsDirty();
	return Snapshot;
}

bool SameSnapshot(const FAssetSnapshot& Before, const FAssetSnapshot& After)
{
	return Before.SimTarget == After.SimTarget
		&& Before.BoundsMode == After.BoundsMode
		&& Before.bSystemFixed == After.bSystemFixed
		&& Before.bDirty == After.bDirty
		&& Before.EmitterBounds.Min.Equals(After.EmitterBounds.Min, 0.0)
		&& Before.EmitterBounds.Max.Equals(After.EmitterBounds.Max, 0.0)
		&& Before.SystemBounds.Min.Equals(After.SystemBounds.Min, 0.0)
		&& Before.SystemBounds.Max.Equals(After.SystemBounds.Max, 0.0);
}

void WriteVec3(TSharedRef<FJsonObject> Target, const FVector& Value)
{
	Target->SetNumberField(TEXT("x"), Value.X);
	Target->SetNumberField(TEXT("y"), Value.Y);
	Target->SetNumberField(TEXT("z"), Value.Z);
}

bool FiniteVec(const FVector& Value)
{
	return FMath::IsFinite(Value.X) && FMath::IsFinite(Value.Y) && FMath::IsFinite(Value.Z);
}

FString EnumToken(const UEnum* Enum, int64 Value)
{
	return Enum ? Enum->GetNameStringByValue(Value) : FString();
}

struct FCaptureRequest
{
	FString AssetPath;
	FString EmitterName;
	double Dt = 0.0;
	int32 StepCount = 0;
	int32 MaxRows = DefaultMaxRows;
};

bool ResolveCaptureRequest(const TSharedPtr<FJsonObject>& In, FCaptureRequest& Request, TSharedPtr<FJsonObject>& Out)
{
	if (!In.IsValid())
	{
		Out = Fail(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}
	if (In->HasField(TEXT("save_asset")))
	{
		Out = Fail(TEXT("INVALID_ARGUMENT"), TEXT("read_niagara_gpu_sim_cache does not accept save_asset."));
		return false;
	}
	if (!In->TryGetStringField(TEXT("asset_path"), Request.AssetPath) || Request.AssetPath.IsEmpty()
		|| !In->TryGetStringField(TEXT("emitter_name"), Request.EmitterName) || Request.EmitterName.IsEmpty())
	{
		Out = Fail(TEXT("INVALID_ARGUMENT"), TEXT("asset_path and emitter_name are required."));
		return false;
	}
	if (!ReadFiniteNumber(In, TEXT("dt"), Request.Dt, Out))
	{
		return false;
	}
	if (!ReadWholeNumber(In, TEXT("step_count"), true, 0, Request.StepCount, Out)
		|| !ReadWholeNumber(In, TEXT("max_rows"), false, DefaultMaxRows, Request.MaxRows, Out))
	{
		return false;
	}
	if (!(Request.Dt > 0.0) || Request.Dt > MaxDt || Request.StepCount < MinSteps || Request.StepCount > MaxSteps
		|| static_cast<double>(Request.StepCount) * Request.Dt > MaxDurationSeconds + 1e-9
		|| Request.MaxRows < 1 || Request.MaxRows > MaxRowsCap)
	{
		Out = Fail(
			TEXT("INVALID_ARGUMENT"),
			TEXT("dt must be > 0 and <= 1/15, step_count a whole number 1..240, their product <= 8 seconds, and max_rows a whole number 1..512."));
		return false;
	}
	if (!Request.AssetPath.StartsWith(TEXT("/Game/")))
	{
		Out = Fail(TEXT("TARGET_NOT_PROJECT_ASSET"), TEXT("Only /Game/ project Niagara Systems may be read."));
		return false;
	}
	return true;
}
} // namespace

bool FVFXForgeNiagaraGpuSimCache::Capture(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out)
{
	if (!IsInGameThread())
	{
		Out = Fail(TEXT("GAME_THREAD_REQUIRED"), TEXT("GPU SimCache capture must run on the game thread."));
		return false;
	}
	FCaptureRequest Request;
	if (!ResolveCaptureRequest(In, Request, Out))
	{
		return false;
	}
	const FString& AssetPath = Request.AssetPath;
	const FString& EmitterName = Request.EmitterName;
	const double Dt = Request.Dt;
	const int32 StepCount = Request.StepCount;
	const int32 MaxRows = Request.MaxRows;
	// HTTP runs this call inside AsyncTask(GameThread). UWorld::Tick from that pump re-enters
	// ProcessTasksUntilIdle and asserts. Refuse before load, readiness, or FPreviewScene.
	// ENamedThreads::GameThread is the main queue, the same identity ScheduleRequestProcessing uses.
	if (FTaskGraphInterface::Get().IsThreadProcessingTasks(ENamedThreads::GameThread))
	{
		Out = Fail(
			TEXT("UNSAFE_TASKGRAPH_CONTEXT"),
			TEXT("Synchronous preview cleanup cannot run inside a GameThread task."));
		return false;
	}

	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *AssetPath);
	if (!System)
	{
		Out = Fail(TEXT("ASSET_NOT_FOUND"), *FString::Printf(TEXT("Could not load UNiagaraSystem at: %s"), *AssetPath));
		return false;
	}
	UPackage* Package = System->GetOutermost();
	FResolvedEmitter Resolved;
	if (!ResolveUniqueEmitter(*System, EmitterName, Resolved, Out))
	{
		return false;
	}
	const FGuid TargetHandleId = Resolved.HandleId;
	const FString TargetHandleName = Resolved.HandleName;
	const FAssetSnapshot Before = TakeSnapshot(*System, *Resolved.Data, Package);

	if (!Resolved.Data)
	{
		Out = Fail(TEXT("HYDRATION_REQUIRED"), TEXT("Emitter data is not loaded. This sampler does not call EnsureFullyLoaded."));
		return false;
	}
	if (Resolved.Data->SimTarget != ENiagaraSimTarget::GPUComputeSim)
	{
		Out = Fail(TEXT("NOT_GPU"), TEXT("The emitter SimTarget is not GPUComputeSim. This read does not change it."));
		return false;
	}
	if (!System->GetSystemSpawnScript() || !System->GetSystemUpdateScript())
	{
		Out = Fail(TEXT("HYDRATION_REQUIRED"), TEXT("System scripts are not loaded. This sampler does not call EnsureFullyLoaded."));
		return false;
	}
	const UNiagaraScript* GpuScript = Resolved.Data->GetGPUComputeScript();
	if (!GpuScript || !GpuScript->CanBeRunOnGpu()
		|| GpuScript->GetLastCompileStatus() != ENiagaraScriptCompileStatus::NCS_UpToDate
		|| !GpuScript->IsReadyToRun(ENiagaraSimTarget::GPUComputeSim)
		|| !System->IsReadyToRun()
		|| System->HasOutstandingCompilationRequests(true))
	{
		Out = Fail(TEXT("COMPILE_NOT_READY"), TEXT("GPU shader is not NCS_UpToDate, runnable, and ready with no pending compile. This sampler does not wait."));
		return false;
	}
	if (!FApp::CanEverRender() || GDynamicRHI == nullptr || GMaxRHIFeatureLevel < ERHIFeatureLevel::SM5)
	{
		Out = Fail(TEXT("UNSUPPORTED_RHI"), TEXT("GPU capture requires a real RHI at feature level SM5 or higher."));
		return false;
	}

	const double StartedAt = FPlatformTime::Seconds();
	FPreviewScene PreviewScene;
	UWorld* World = PreviewScene.GetWorld();
	if (!World)
	{
		Out = Fail(TEXT("UNSUPPORTED_RHI"), TEXT("The private preview scene has no world."));
		return false;
	}
	if (!World->FXSystem)
	{
		World->CreateFXSystem();
	}
	FNiagaraGpuComputeDispatchInterface* Dispatch = FNiagaraGpuComputeDispatchInterface::Get(World);
	if (!Dispatch)
	{
		Out = Fail(TEXT("UNSUPPORTED_RHI"), TEXT("The preview world has no Niagara GPU compute dispatch interface."));
		return false;
	}

	TStrongObjectPtr<UNiagaraComponent> Comp(NewObject<UNiagaraComponent>(World));
	bool bHasComponent = Comp.IsValid();
	bool bCleaned = false;
	bool bCleanupOk = true;
	auto Cleanup = [&]()
	{
		if (bCleaned || !bHasComponent || !Comp.IsValid())
		{
			return;
		}
		bCleaned = true;
		Comp->DeactivateImmediate();
		Comp->DestroyInstance();
		if (Comp->GetSystemInstanceController().IsValid())
		{
			bCleanupOk = false;
		}
		PreviewScene.RemoveComponent(Comp.Get());
		World->Tick(LEVELTICK_All, 0.0f);
		FlushRenderingCommands();
	};
	ON_SCOPE_EXIT
	{
		Cleanup();
	};

	Comp->SetAsset(System);
	Comp->SetForceSolo(true);
	Comp->bAutoActivate = false;
	PreviewScene.AddComponent(Comp.Get(), FTransform::Identity);
	Comp->Activate(true);
	if (!Comp->GetSystemInstanceController().IsValid())
	{
		Cleanup();
		Out = Fail(TEXT("ACTIVATION_FAILED"), TEXT("The preview component did not create a system instance controller."));
		Out->SetBoolField(TEXT("cleanup_ok"), bCleanupOk);
		if (!bCleanupOk)
		{
			Out->SetStringField(TEXT("error_code"), TEXT("TEARDOWN_FAILED"));
			Out->SetBoolField(TEXT("success"), false);
		}
		return false;
	}

	int32 StepsFlushed = 0;
	for (int32 Step = 0; Step < StepCount; ++Step)
	{
		const double Elapsed = FPlatformTime::Seconds() - StartedAt;
		if (Elapsed > StepDeadlineSeconds)
		{
			Cleanup();
			Out = Fail(TEXT("SAMPLER_TIMEOUT"), TEXT("The step deadline elapsed before the next simulation step. An in-flight GPU flush cannot be interrupted."));
			Out->SetNumberField(TEXT("elapsed_seconds"), Elapsed);
			Out->SetNumberField(TEXT("step_deadline_seconds"), StepDeadlineSeconds);
			Out->SetNumberField(TEXT("steps_completed"), StepsFlushed);
			Out->SetBoolField(TEXT("cleanup_ok"), bCleanupOk);
			if (!bCleanupOk)
			{
				Out->SetStringField(TEXT("error_code"), TEXT("TEARDOWN_FAILED"));
				Out->SetBoolField(TEXT("success"), false);
			}
			return false;
		}
		Comp->AdvanceSimulation(1, static_cast<float>(Dt));
		const auto Controller = Comp->GetSystemInstanceController();
		if (!Controller.IsValid())
		{
			Cleanup();
			Out = Fail(TEXT("ACTIVATION_FAILED"), TEXT("The system instance controller was lost during simulation."));
			Out->SetBoolField(TEXT("cleanup_ok"), bCleanupOk);
			if (!bCleanupOk)
			{
				Out->SetStringField(TEXT("error_code"), TEXT("TEARDOWN_FAILED"));
				Out->SetBoolField(TEXT("success"), false);
			}
			return false;
		}
		Controller->WaitForConcurrentTickAndFinalize();
		FlushRenderingCommands();
		Dispatch->FlushAndWait_GameThread();
		++StepsFlushed;
	}

	TStrongObjectPtr<UNiagaraSimCache> SimCache(NewObject<UNiagaraSimCache>(GetTransientPackage()));
	const FNiagaraSimCacheCreateParameters CacheParams = FNiagaraSimCacheCreateParameters::CreateForDebugging();
	const bool bBeginOk = SimCache->BeginWrite(CacheParams, Comp.Get());
	bool bWriteOk = false;
	bool bEndOk = false;
	if (bBeginOk)
	{
		bWriteOk = SimCache->WriteFrame(Comp.Get());
		bEndOk = SimCache->EndWrite();
	}
	const auto AgeController = Comp->GetSystemInstanceController();
	const double ActualSystemAge = AgeController.IsValid() && AgeController->IsValid() ? static_cast<double>(AgeController->GetAge()) : -1.0;
	Cleanup();
	const double Elapsed = FPlatformTime::Seconds() - StartedAt;
	if (!bCleanupOk)
	{
		Out = Fail(TEXT("TEARDOWN_FAILED"), TEXT("DestroyInstance left the system instance controller valid. Capture is not success."));
		Out->SetBoolField(TEXT("cleanup_ok"), false);
		Out->SetNumberField(TEXT("elapsed_seconds"), Elapsed);
		return false;
	}
	if (!bBeginOk || !bWriteOk || !bEndOk)
	{
		Out = Fail(TEXT("CACHE_WRITE_FAILED"), TEXT("UNiagaraSimCache BeginWrite, WriteFrame, or EndWrite failed."));
		Out->SetBoolField(TEXT("cleanup_ok"), true);
		Out->SetNumberField(TEXT("elapsed_seconds"), Elapsed);
		return false;
	}
	if (SimCache->GetNumFrames() != 1)
	{
		Out = Fail(TEXT("CACHE_FRAME_MISMATCH"), TEXT("The cache does not contain exactly one frame."));
		Out->SetNumberField(TEXT("num_frames"), SimCache->GetNumFrames());
		Out->SetBoolField(TEXT("cleanup_ok"), true);
		return false;
	}

	const FName EmitterFName(*TargetHandleName);
	const int32 EmitterIndex = SimCache->GetEmitterIndex(EmitterFName);
	if (EmitterIndex == INDEX_NONE)
	{
		Out = Fail(TEXT("EMITTER_NOT_IN_CACHE"), TEXT("The resolved emitter handle was not present in the cache."));
		Out->SetBoolField(TEXT("cleanup_ok"), true);
		return false;
	}
	const int32 InstanceCount = SimCache->GetEmitterNumInstances(EmitterIndex, 0);
	if (InstanceCount <= 0)
	{
		Out = Fail(TEXT("EMPTY_CAPTURE"), TEXT("The cache frame has no particle instances."));
		Out->SetNumberField(TEXT("instance_count"), InstanceCount);
		Out->SetNumberField(TEXT("frame_index"), 0);
		Out->SetNumberField(TEXT("num_frames"), 1);
		Out->SetBoolField(TEXT("cleanup_ok"), true);
		return false;
	}

	TArray<FVector> Positions;
	TArray<FVector> Velocities;
	TArray<float> Ages;
	TArray<float> Lifetimes;
	SimCache->ReadPositionAttribute(Positions, FName(TEXT("Position")), EmitterFName, /*bLocalSpaceToWorld=*/false, /*FrameIndex=*/0);
	SimCache->ReadVectorAttribute(Velocities, FName(TEXT("Velocity")), EmitterFName, 0);
	SimCache->ReadFloatAttribute(Ages, FName(TEXT("Age")), EmitterFName, 0);
	SimCache->ReadFloatAttribute(Lifetimes, FName(TEXT("Lifetime")), EmitterFName, 0);
	if (Positions.Num() != InstanceCount || Velocities.Num() != InstanceCount
		|| Ages.Num() != InstanceCount || Lifetimes.Num() != InstanceCount)
	{
		Out = Fail(TEXT("ATTRIBUTE_MISSING"), TEXT("Position, Velocity, Age, or Lifetime is absent or does not match the cache instance count. Values were not fabricated."));
		Out->SetNumberField(TEXT("instance_count"), InstanceCount);
		Out->SetNumberField(TEXT("position_count"), Positions.Num());
		Out->SetNumberField(TEXT("velocity_count"), Velocities.Num());
		Out->SetNumberField(TEXT("age_count"), Ages.Num());
		Out->SetNumberField(TEXT("lifetime_count"), Lifetimes.Num());
		Out->SetBoolField(TEXT("cleanup_ok"), true);
		return false;
	}
	for (int32 Index = 0; Index < InstanceCount; ++Index)
	{
		if (!FiniteVec(Positions[Index]) || !FiniteVec(Velocities[Index])
			|| !FMath::IsFinite(Ages[Index]) || !FMath::IsFinite(Lifetimes[Index]))
		{
			Out = Fail(TEXT("PARTICLE_NON_FINITE"), TEXT("A cached Position, Velocity, Age, or Lifetime component is not finite. Non-finite rows were not dropped."));
			Out->SetNumberField(TEXT("instance_count"), InstanceCount);
			Out->SetNumberField(TEXT("first_non_finite_index"), Index);
			Out->SetBoolField(TEXT("cleanup_ok"), true);
			return false;
		}
	}

	const FResolvedEmitter AfterEmitter = Refetch(*System, TargetHandleId);
	if (!AfterEmitter.Data)
	{
		Out = Fail(TEXT("ASSET_MUTATED"), TEXT("The target emitter could not be re-read after capture."));
		Out->SetBoolField(TEXT("cleanup_ok"), true);
		return false;
	}
	const FAssetSnapshot After = TakeSnapshot(*System, *AfterEmitter.Data, Package);
	if (!SameSnapshot(Before, After))
	{
		Out = Fail(TEXT("ASSET_MUTATED"), TEXT("Sim target, bounds, or the package dirty flag changed during the read. Nothing was saved."));
		Out->SetBoolField(TEXT("cleanup_ok"), true);
		return false;
	}

	const int32 RowsReturned = FMath::Min(InstanceCount, MaxRows);
	TSharedRef<FJsonObject> Report = MakeShared<FJsonObject>();
	Report->SetBoolField(TEXT("success"), true);
	Report->SetStringField(TEXT("asset_path"), System->GetPathName());
	Report->SetStringField(TEXT("emitter_name"), TargetHandleName);
	Report->SetStringField(TEXT("emitter_handle_id"), TargetHandleId.ToString(EGuidFormats::DigitsWithHyphens));
	Report->SetNumberField(TEXT("frame_index"), 0);
	Report->SetNumberField(TEXT("num_frames"), 1);
	Report->SetNumberField(TEXT("dt"), Dt);
	Report->SetNumberField(TEXT("step_count"), StepCount);
	Report->SetNumberField(TEXT("steps_completed"), StepsFlushed);
	Report->SetNumberField(TEXT("simulated_time"), static_cast<double>(StepsFlushed) * Dt);
	if (ActualSystemAge >= 0 && FMath::IsFinite(ActualSystemAge)) Report->SetNumberField(TEXT("actual_system_age"), ActualSystemAge);
	else Report->SetField(TEXT("actual_system_age"), MakeShared<FJsonValueNull>());
	Report->SetNumberField(TEXT("instance_count"), InstanceCount);
	Report->SetNumberField(TEXT("rows_returned"), RowsReturned);
	Report->SetNumberField(TEXT("max_rows"), MaxRows);
	Report->SetBoolField(TEXT("truncated"), RowsReturned < InstanceCount);
	Report->SetBoolField(TEXT("full_population"), RowsReturned == InstanceCount);
	Report->SetBoolField(TEXT("row_index_is_persistent_id"), false);
	Report->SetBoolField(TEXT("position_local_to_world_applied"), false);
	Report->SetBoolField(TEXT("local_space"), AfterEmitter.bLocalSpace);
	Report->SetStringField(TEXT("sim_target"), EnumToken(StaticEnum<ENiagaraSimTarget>(), static_cast<int64>(After.SimTarget)));
	Report->SetBoolField(TEXT("target_preserved"), true);
	Report->SetBoolField(TEXT("bounds_preserved"), true);
	Report->SetBoolField(TEXT("system_bounds_preserved"), true);
	Report->SetBoolField(TEXT("package_dirty_before"), Before.bDirty);
	Report->SetBoolField(TEXT("package_dirty_after"), After.bDirty);
	Report->SetBoolField(TEXT("package_dirty_unchanged"), true);
	Report->SetBoolField(TEXT("saved"), false);
	Report->SetBoolField(TEXT("gpu_dispatch"), StepsFlushed == StepCount);
	Report->SetBoolField(TEXT("cleanup_ok"), true);
	Report->SetBoolField(TEXT("flush_interruptible"), false);
	Report->SetNumberField(TEXT("elapsed_seconds"), Elapsed);
	Report->SetNumberField(TEXT("step_deadline_seconds"), StepDeadlineSeconds);
	Report->SetStringField(TEXT("scope"), TEXT("NONEMPTY_FINITE_GPU_FRAME"));
	TSharedPtr<FJsonObject> Metrics;
	const bool bMetricsMeasured = VFXForgeNiagaraSimulationAudit::Summarize(Positions, Velocities, Metrics);
	Report->SetBoolField(TEXT("population_metrics_measured"), bMetricsMeasured);
	if (bMetricsMeasured) Report->SetObjectField(TEXT("population_metrics"), Metrics);
	else
	{
		Report->SetField(TEXT("population_metrics"), MakeShared<FJsonValueNull>());
		Report->SetStringField(TEXT("population_metrics_error_code"), Metrics->GetStringField(TEXT("error_code")));
	}

	// Full-population summary_stats computed across all live particles (not truncated to max_rows).
	TSharedRef<FJsonObject> SummaryStats = MakeShared<FJsonObject>();
	SummaryStats->SetNumberField(TEXT("total_particles"), InstanceCount);
	auto ComputePercentile = [](const TArray<double>& Sorted, double P) -> double
	{
		if (Sorted.IsEmpty()) return 0.0;
		const double Pos = FMath::Clamp(P, 0.0, 1.0) * static_cast<double>(Sorted.Num() - 1);
		const int32 Lo = FMath::FloorToInt(Pos);
		const int32 Hi = FMath::Min(Lo + 1, Sorted.Num() - 1);
		const double Alpha = Pos - static_cast<double>(Lo);
		return FMath::Lerp(Sorted[Lo], Sorted[Hi], Alpha);
	};
	if (Positions.Num() == InstanceCount && InstanceCount > 0)
	{
		FVector BBoxMin = Positions[0];
		FVector BBoxMax = Positions[0];
		TArray<double> ZValues;
		ZValues.Reserve(InstanceCount);
		for (int32 Index = 0; Index < InstanceCount; ++Index)
		{
			const FVector& P = Positions[Index];
			BBoxMin.X = FMath::Min(BBoxMin.X, P.X);
			BBoxMin.Y = FMath::Min(BBoxMin.Y, P.Y);
			BBoxMin.Z = FMath::Min(BBoxMin.Z, P.Z);
			BBoxMax.X = FMath::Max(BBoxMax.X, P.X);
			BBoxMax.Y = FMath::Max(BBoxMax.Y, P.Y);
			BBoxMax.Z = FMath::Max(BBoxMax.Z, P.Z);
			ZValues.Add(P.Z);
		}
		ZValues.Sort();
		TSharedRef<FJsonObject> MinObj = MakeShared<FJsonObject>();
		TSharedRef<FJsonObject> MaxObj = MakeShared<FJsonObject>();
		WriteVec3(MinObj, BBoxMin);
		WriteVec3(MaxObj, BBoxMax);
		SummaryStats->SetObjectField(TEXT("bbox_min"), MinObj);
		SummaryStats->SetObjectField(TEXT("bbox_max"), MaxObj);

		TSharedRef<FJsonObject> ZPct = MakeShared<FJsonObject>();
		ZPct->SetNumberField(TEXT("p10"), ComputePercentile(ZValues, 0.10));
		ZPct->SetNumberField(TEXT("p50"), ComputePercentile(ZValues, 0.50));
		ZPct->SetNumberField(TEXT("p90"), ComputePercentile(ZValues, 0.90));
		ZPct->SetNumberField(TEXT("p95"), ComputePercentile(ZValues, 0.95));
		SummaryStats->SetObjectField(TEXT("z_percentiles"), ZPct);
	}
	if (Velocities.Num() == InstanceCount && InstanceCount > 0)
	{
		TArray<double> Speeds;
		Speeds.Reserve(InstanceCount);
		int32 CalmLt5 = 0;
		int32 CalmLt15 = 0;
		for (int32 Index = 0; Index < InstanceCount; ++Index)
		{
			const double Speed = Velocities[Index].Size();
			Speeds.Add(Speed);
			if (Speed < 5.0) ++CalmLt5;
			if (Speed < 15.0) ++CalmLt15;
		}
		Speeds.Sort();
		TSharedRef<FJsonObject> SpeedPct = MakeShared<FJsonObject>();
		SpeedPct->SetNumberField(TEXT("p10"), ComputePercentile(Speeds, 0.10));
		SpeedPct->SetNumberField(TEXT("p50"), ComputePercentile(Speeds, 0.50));
		SpeedPct->SetNumberField(TEXT("p90"), ComputePercentile(Speeds, 0.90));
		SummaryStats->SetObjectField(TEXT("speed_percentiles"), SpeedPct);
		SummaryStats->SetNumberField(TEXT("calm_speed_fraction_lt_5cms"), static_cast<double>(CalmLt5) / static_cast<double>(InstanceCount));
		SummaryStats->SetNumberField(TEXT("calm_speed_fraction_lt_15cms"), static_cast<double>(CalmLt15) / static_cast<double>(InstanceCount));
	}
	Report->SetObjectField(TEXT("summary_stats"), SummaryStats);

	TArray<TSharedPtr<FJsonValue>> Rows;
	Rows.Reserve(RowsReturned);
	for (int32 Index = 0; Index < RowsReturned; ++Index)
	{
		TSharedRef<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("row_index"), Index);
		TSharedRef<FJsonObject> Position = MakeShared<FJsonObject>();
		TSharedRef<FJsonObject> Velocity = MakeShared<FJsonObject>();
		WriteVec3(Position, Positions[Index]);
		WriteVec3(Velocity, Velocities[Index]);
		Row->SetObjectField(TEXT("position"), Position);
		Row->SetObjectField(TEXT("velocity"), Velocity);
		Row->SetNumberField(TEXT("age"), Ages[Index]);
		Row->SetNumberField(TEXT("lifetime"), Lifetimes[Index]);
		Rows.Add(MakeShared<FJsonValueObject>(Row));
	}
	Report->SetArrayField(TEXT("rows"), Rows);
	Out = Report;
	return true;
}

namespace
{
// Queue start bound only. It does not cancel FlushAndWait_GameThread or the 20s pre-step check.
constexpr double QueuedWaitSeconds = 30.0;
constexpr int32 MaxQueueCallbacks = 60;

enum class EGpuJobState : uint8
{
	Empty,
	Queued,
	Running,
	Succeeded,
	Failed
};

struct FGpuJobSlot
{
	EGpuJobState State = EGpuJobState::Empty;
	FGuid Id;
	FCaptureRequest Request;
	double QueuedAtSeconds = 0.0;
	int32 CallbackCount = 0;
	TSharedPtr<FJsonObject> CaptureResult;
	FString ErrorCode;
	FString ErrorMessage;
	FTSTicker::FDelegateHandle Ticker;
	FDelegateHandle ExitHook;
	bool bInsideCallback = false;
	bool bShutdownRequested = false;
};

FGpuJobSlot& GpuJob()
{
	static FGpuJobSlot Slot;
	return Slot;
}

bool QueuedTooLong(const FGpuJobSlot& Slot)
{
	return Slot.CallbackCount > MaxQueueCallbacks
		|| (FPlatformTime::Seconds() - Slot.QueuedAtSeconds) > QueuedWaitSeconds;
}

void MarkFailed(FGpuJobSlot& Slot, const TCHAR* Code, const TCHAR* Message)
{
	Slot.State = EGpuJobState::Failed;
	Slot.ErrorCode = Code;
	Slot.ErrorMessage = Message;
	Slot.CaptureResult.Reset();
}

FString JobIdText(const FGuid& Id)
{
	return Id.ToString(EGuidFormats::DigitsWithHyphens);
}

TSharedRef<FJsonObject> Retrieval(const TCHAR* Status, const FGuid& Id)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), true);
	Result->SetStringField(TEXT("status"), Status);
	Result->SetStringField(TEXT("job_id"), JobIdText(Id));
	Result->SetBoolField(TEXT("saved"), false);
	Result->SetBoolField(TEXT("gpu_dispatch"), false);
	return Result;
}

void EnsureExitHook(FGpuJobSlot& Slot)
{
	if (Slot.ExitHook.IsValid())
	{
		return;
	}
	Slot.ExitHook = FCoreDelegates::OnEnginePreExit.AddStatic(&FVFXForgeNiagaraGpuSimCache::ShutdownJobs);
}

void DropTickerOutsideCallback(FGpuJobSlot& Slot)
{
	if (!Slot.Ticker.IsValid() || Slot.bInsideCallback)
	{
		return;
	}
	// Ticker.cpp 49–55: RemoveTicker yield-waits only when another thread is inside Fire.
	FTSTicker::GetCoreTicker().RemoveTicker(Slot.Ticker);
	Slot.Ticker.Reset();
}

bool FinishCallback(FGpuJobSlot& Slot, bool bReschedule)
{
	if (!bReschedule)
	{
		// Weak-handle reset only. Do not call RemoveTicker while Fire is on this thread.
		Slot.Ticker.Reset();
	}
	if (Slot.bShutdownRequested && Slot.ExitHook.IsValid())
	{
		FCoreDelegates::OnEnginePreExit.Remove(Slot.ExitHook);
		Slot.ExitHook.Reset();
		Slot.bShutdownRequested = false;
	}
	return bReschedule;
}

bool OnCoreTicker(float)
{
	FGpuJobSlot& Slot = GpuJob();
	Slot.bInsideCallback = true;
	ON_SCOPE_EXIT
	{
		Slot.bInsideCallback = false;
	};
	if (Slot.State != EGpuJobState::Queued)
	{
		return FinishCallback(Slot, false);
	}
	++Slot.CallbackCount;
	// LaunchEngineLoop.cpp:6103 pumps this ticker after the engine tick, on the game thread.
	// A callback can still be unsafe if something else ticks the core ticker from a named task.
	const bool bUnsafe = !IsInGameThread()
		|| FTaskGraphInterface::Get().IsThreadProcessingTasks(ENamedThreads::GameThread);
	if (Slot.bShutdownRequested)
	{
		const FString Id = JobIdText(Slot.Id);
		MarkFailed(Slot, TEXT("JOB_CANCELLED"), TEXT("The queued GPU SimCache job was cancelled before capture."));
		UE_LOG(LogTemp, Log, TEXT("VFXForge GPU job %s cancelled inside the core-ticker callback."), *Id);
		return FinishCallback(Slot, false);
	}
	if (bUnsafe)
	{
		if (QueuedTooLong(Slot))
		{
			MarkFailed(
				Slot,
				TEXT("UNSAFE_TASKGRAPH_CONTEXT"),
				TEXT("Synchronous preview cleanup cannot run inside a GameThread task."));
			return FinishCallback(Slot, false);
		}
		return FinishCallback(Slot, true);
	}
	if (QueuedTooLong(Slot))
	{
		MarkFailed(Slot, TEXT("JOB_EXPIRED"), TEXT("The queued GPU SimCache job was not started within the queue bound."));
		return FinishCallback(Slot, false);
	}

	Slot.State = EGpuJobState::Running;
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), Slot.Request.AssetPath);
	Input->SetStringField(TEXT("emitter_name"), Slot.Request.EmitterName);
	Input->SetNumberField(TEXT("dt"), Slot.Request.Dt);
	Input->SetNumberField(TEXT("step_count"), Slot.Request.StepCount);
	Input->SetNumberField(TEXT("max_rows"), Slot.Request.MaxRows);
	TSharedPtr<FJsonObject> CaptureOut;
	const bool bCaptured = FVFXForgeNiagaraGpuSimCache::Capture(Input, CaptureOut);
	Slot.CaptureResult = CaptureOut;
	bool bCaptureSuccess = false;
	if (bCaptured && CaptureOut.IsValid() && CaptureOut->TryGetBoolField(TEXT("success"), bCaptureSuccess) && bCaptureSuccess)
	{
		Slot.State = EGpuJobState::Succeeded;
		Slot.ErrorCode.Reset();
		Slot.ErrorMessage.Reset();
	}
	else
	{
		Slot.State = EGpuJobState::Failed;
		Slot.ErrorCode.Reset();
		Slot.ErrorMessage.Reset();
		if (CaptureOut.IsValid())
		{
			CaptureOut->TryGetStringField(TEXT("error_code"), Slot.ErrorCode);
			CaptureOut->TryGetStringField(TEXT("error_message"), Slot.ErrorMessage);
		}
		if (Slot.ErrorCode.IsEmpty())
		{
			Slot.ErrorCode = TEXT("CAPTURE_FAILED");
			Slot.ErrorMessage = TEXT("GPU SimCache capture failed.");
		}
	}
	return FinishCallback(Slot, false);
}

void ArmTicker(FGpuJobSlot& Slot)
{
	if (Slot.Ticker.IsValid())
	{
		return;
	}
	Slot.Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&OnCoreTicker), 0.0f);
}
} // namespace

void FVFXForgeNiagaraGpuSimCache::ShutdownJobs()
{
	FGpuJobSlot& Slot = GpuJob();
	if (Slot.bInsideCallback)
	{
		// Ticker.cpp 120–135 drops the element when Fire returns false. Do not RemoveTicker here.
		Slot.bShutdownRequested = true;
		return;
	}
	DropTickerOutsideCallback(Slot);
	if (Slot.State == EGpuJobState::Queued || Slot.State == EGpuJobState::Running)
	{
		const FString Id = JobIdText(Slot.Id);
		MarkFailed(Slot, TEXT("JOB_CANCELLED"), TEXT("The queued GPU SimCache job was cancelled before capture."));
		UE_LOG(LogTemp, Log, TEXT("VFXForge GPU job %s cancelled by ShutdownJobs."), *Id);
	}
	Slot.bShutdownRequested = false;
	if (Slot.ExitHook.IsValid())
	{
		FCoreDelegates::OnEnginePreExit.Remove(Slot.ExitHook);
		Slot.ExitHook.Reset();
	}
}

bool FVFXForgeNiagaraGpuSimCache::Begin(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out)
{
	if (!IsInGameThread())
	{
		Out = Fail(TEXT("GAME_THREAD_REQUIRED"), TEXT("GPU SimCache capture must run on the game thread."));
		return false;
	}
	FCaptureRequest Request;
	if (!ResolveCaptureRequest(In, Request, Out))
	{
		return false;
	}
	if (In->HasField(TEXT("owner")) || In->HasField(TEXT("session_id")))
	{
		Out = Fail(TEXT("INVALID_ARGUMENT"), TEXT("owner and session_id are not accepted. The job id is a process-local token."));
		return false;
	}

	FGpuJobSlot& Slot = GpuJob();
	if (Slot.State == EGpuJobState::Queued && QueuedTooLong(Slot))
	{
		DropTickerOutsideCallback(Slot);
		MarkFailed(Slot, TEXT("JOB_EXPIRED"), TEXT("The queued GPU SimCache job was not started within the queue bound."));
	}
	if (Slot.State == EGpuJobState::Queued || Slot.State == EGpuJobState::Running)
	{
		Out = Fail(TEXT("JOB_BUSY"), TEXT("A GPU SimCache job is already queued or running."));
		return false;
	}

	Slot.CaptureResult.Reset();
	Slot.ErrorCode.Reset();
	Slot.ErrorMessage.Reset();
	FGuid Id = FGuid::NewGuid();
	if (!Id.IsValid())
	{
		Id = FGuid::NewGuid();
	}
	if (!Id.IsValid())
	{
		Slot.State = EGpuJobState::Empty;
		Out = Fail(TEXT("JOB_ID_FAILED"), TEXT("Could not mint a job id."));
		return false;
	}
	Slot.Id = Id;
	Slot.Request = Request;
	Slot.QueuedAtSeconds = FPlatformTime::Seconds();
	Slot.CallbackCount = 0;
	Slot.State = EGpuJobState::Queued;
	Slot.bShutdownRequested = false;
	EnsureExitHook(Slot);
	ArmTicker(Slot);
	Out = Retrieval(TEXT("pending"), Id);
	return true;
}

bool FVFXForgeNiagaraGpuSimCache::Poll(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out)
{
	if (!IsInGameThread())
	{
		Out = Fail(TEXT("GAME_THREAD_REQUIRED"), TEXT("GPU SimCache capture must run on the game thread."));
		return false;
	}
	FString Token;
	if (!In.IsValid() || !In->TryGetStringField(TEXT("job_id"), Token))
	{
		Out = Fail(TEXT("INVALID_ARGUMENT"), TEXT("job_id is required."));
		return false;
	}
	FGuid Id;
	if (!FGuid::Parse(Token, Id) || !Id.IsValid())
	{
		Out = Fail(TEXT("INVALID_ARGUMENT"), TEXT("job_id must be a non-zero GUID."));
		return false;
	}

	FGpuJobSlot& Slot = GpuJob();
	if (Slot.State == EGpuJobState::Empty || Slot.Id != Id)
	{
		Out = Fail(TEXT("JOB_NOT_FOUND"), TEXT("No GPU SimCache job matches that job_id."));
		return false;
	}
	if (Slot.State == EGpuJobState::Queued && QueuedTooLong(Slot))
	{
		DropTickerOutsideCallback(Slot);
		MarkFailed(Slot, TEXT("JOB_EXPIRED"), TEXT("The queued GPU SimCache job was not started within the queue bound."));
	}
	if (Slot.State == EGpuJobState::Queued || Slot.State == EGpuJobState::Running)
	{
		Out = Retrieval(TEXT("pending"), Slot.Id);
		return true;
	}

	const TCHAR* Status = Slot.State == EGpuJobState::Succeeded ? TEXT("succeeded") : TEXT("failed");
	TSharedRef<FJsonObject> Result = Retrieval(Status, Slot.Id);
	if (Slot.CaptureResult.IsValid())
	{
		Result->SetObjectField(TEXT("capture_result"), Slot.CaptureResult);
	}
	else if (Slot.State == EGpuJobState::Failed)
	{
		Result->SetStringField(TEXT("error_code"), Slot.ErrorCode);
		Result->SetStringField(TEXT("error_message"), Slot.ErrorMessage);
	}
	Out = Result;
	return true;
}
