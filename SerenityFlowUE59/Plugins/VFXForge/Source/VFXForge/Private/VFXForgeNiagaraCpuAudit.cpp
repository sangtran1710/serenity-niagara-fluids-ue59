#include "VFXForgeNiagaraSimulationAudit.h"
#include "VFXForgeNiagaraStackAudit.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Misc/ScopeExit.h"
#include "NiagaraComponent.h"
#include "NiagaraDataSet.h"
#include "NiagaraDataSetAccessor.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraEmitterInstance.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemInstance.h"
#include "NiagaraSystemInstanceController.h"
#include "NiagaraScript.h"
#include "PreviewScene.h"
#include "RenderingThread.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

bool VFXForgeNiagaraSimulationAudit::CpuEventOrigins(UNiagaraSystem& System, const FGuid& SourceId,
	const TSharedPtr<FJsonObject>& Pair, TSharedPtr<FJsonObject>& Result)
{
	Result = MakeShared<FJsonObject>(); Result->SetBoolField(TEXT("success"), false); Result->SetBoolField(TEXT("saved"), false);
	auto Fail = [&](const TCHAR* Code) { Result->SetStringField(TEXT("error_code"), Code); return false; };
	if (!IsInGameThread()) return Fail(TEXT("GAME_THREAD_REQUIRED"));
	if (System.HasOutstandingCompilationRequests() || !System.IsReadyToRun()) return Fail(TEXT("COMPILE_NOT_READY"));
	FGuid ChildId; FGuid::Parse(Pair->GetStringField(TEXT("child_emitter_handle_id")), ChildId);
	const FName EventName(*Pair->GetStringField(TEXT("event_name")));
	const FName PositionName(*Pair->GetStringField(TEXT("event_position_attribute")));
	const FName IdName(*Pair->GetStringField(TEXT("event_parent_id_attribute")));
	const FNiagaraEmitterHandle* Source = nullptr; const FNiagaraEmitterHandle* Child = nullptr;
	for (const auto& Handle : System.GetEmitterHandles())
	{
		const auto* Data = Handle.GetInstance().GetEmitterData();
		if (Handle.GetIsEnabled() && (!Data || Data->SimTarget != ENiagaraSimTarget::CPUSim)) return Fail(TEXT("CPU_AUDIT_REQUIRES_CPU_ONLY_SYSTEM"));
		if (Handle.GetId() == SourceId) Source = &Handle;
		if (Handle.GetId() == ChildId) Child = &Handle;
	}
	if (!Source || !Child || Source == Child || !Source->GetIsEnabled() || !Child->GetIsEnabled()) return Fail(TEXT("EVENT_PAIR_IDENTITY_UNAVAILABLE"));
	const auto* SourceData = Source->GetInstance().GetEmitterData(); const auto* ChildData = Child->GetInstance().GetEmitterData();
	if (!SourceData->bRequiresPersistentIDs || SourceData->bLocalSpace != ChildData->bLocalSpace) return Fail(TEXT("EVENT_PAIR_CONTRACT_UNSUPPORTED"));
	const auto& Handlers = ChildData->GetEventHandlers();
	if (Handlers.Num() != 1 || Handlers[0].SourceEmitterID != SourceId || Handlers[0].SourceEventName != EventName
		|| Handlers[0].ExecutionMode != EScriptExecutionMode::SpawnedParticles || Handlers[0].bRandomSpawnNumber || Handlers[0].SpawnNumber != 1)
		return Fail(TEXT("EVENT_PAIR_REQUIRES_SINGLE_ONE_TO_ONE_HANDLER"));
	const auto* Generator = SourceData->UpdateScriptProps.EventGenerators.FindByPredicate([&](const FNiagaraEventGeneratorProperties& Item) { return Item.ID == EventName; });
	if (!Generator) return Fail(TEXT("EVENT_GENERATOR_UNAVAILABLE"));
	const auto& Variables = Generator->DataSetCompiledData.Variables;
	const auto* PositionVariable = Variables.FindByPredicate([&](const FNiagaraVariable& Item) { return Item.GetName() == PositionName; });
	const auto* IdVariable = Variables.FindByPredicate([&](const FNiagaraVariable& Item) { return Item.GetName() == IdName; });
	if (!PositionVariable || !IdVariable || IdVariable->GetType() != FNiagaraTypeDefinition::GetIDDef()
		|| (PositionVariable->GetType() != FNiagaraTypeDefinition::GetPositionDef() && PositionVariable->GetType() != FNiagaraTypeDefinition::GetVec3Def())) return Fail(TEXT("EVENT_PAYLOAD_TYPE_UNSUPPORTED"));
	const bool Dirty = System.GetOutermost()->IsDirty(); const double Started = FPlatformTime::Seconds();
	FString BeforeCheckpoint;
	if (!VFXForgeNiagaraStackAudit::CaptureSourceRevision(System, BeforeCheckpoint)) return Fail(TEXT("SOURCE_CHECKPOINT_UNAVAILABLE"));
	FPreviewScene Scene; UWorld* World = Scene.GetWorld(); if (!World) return Fail(TEXT("PREVIEW_WORLD_UNAVAILABLE"));
	if (!World->FXSystem) World->CreateFXSystem();
	TStrongObjectPtr<UNiagaraComponent> Component(NewObject<UNiagaraComponent>(World)); bool Added = false, Cleaned = false;
	auto Cleanup = [&]()
	{
		if (Cleaned) return; Cleaned = true; Component->DeactivateImmediate(); Component->DestroyInstance();
		if (Added) Scene.RemoveComponent(Component.Get()); World->Tick(LEVELTICK_All, 0); FlushRenderingCommands();
		Result->SetBoolField(TEXT("cleanup_ok"), !Component->GetSystemInstanceController().IsValid());
	};
	ON_SCOPE_EXIT { Cleanup(); };
	Component->SetAsset(&System); Component->SetForceSolo(true); Component->bAutoActivate = false;
	Scene.AddComponent(Component.Get(), FTransform::Identity); Added = true; Component->Activate(true);
	int32 PreviousSpawns = 0, Matched = 0, PeakSourceParticles = 0, SourceTotalSpawns = 0; double MaximumError = 0; TArray<TSharedPtr<FJsonValue>> Rows;
	const int32 Steps = static_cast<int32>(Pair->GetNumberField(TEXT("step_count"))); const float Dt = 1.0f / 240.0f;
	for (int32 Step = 0; Step < Steps; ++Step)
	{
		if (FPlatformTime::Seconds() - Started > 20) return Fail(TEXT("SAMPLER_TIMEOUT"));
		Component->AdvanceSimulation(1, Dt); const auto Controller = Component->GetSystemInstanceController();
		if (!Controller.IsValid()) return Fail(TEXT("SYSTEM_INSTANCE_UNAVAILABLE")); Controller->WaitForConcurrentTickAndFinalize();
		auto* Instance = Controller->GetSystemInstance_Unsafe(); if (!Instance) return Fail(TEXT("SYSTEM_INSTANCE_UNAVAILABLE"));
		FNiagaraEmitterInstance* ChildInstance = nullptr;
		for (const auto& Emitter : Instance->GetEmitters())
		{
			if (Emitter->GetEmitterHandle().GetId() == ChildId) ChildInstance = &Emitter.Get();
			if (Emitter->GetEmitterHandle().GetId() == SourceId)
			{
				PeakSourceParticles = FMath::Max(PeakSourceParticles, Emitter->GetNumParticles());
				SourceTotalSpawns = Emitter->GetTotalSpawnedParticles();
			}
		}
		Result->SetNumberField(TEXT("observed_source_peak_particles"), PeakSourceParticles);
		Result->SetNumberField(TEXT("observed_source_total_spawns"), SourceTotalSpawns);
		Result->SetNumberField(TEXT("actual_system_age_seconds"), Controller->GetAge());
		if (!ChildInstance) return Fail(TEXT("EMITTER_INSTANCE_UNAVAILABLE"));
		// Native regular spawn requests must all be zero, not merely have a matching total count.
		for (const auto& Spawn : ChildInstance->GetSpawnInfo()) if (Spawn.Count != 0) return Fail(TEXT("EVENT_PAIR_HAS_REGULAR_SPAWNS"));
		const int32 Total = ChildInstance->GetTotalSpawnedParticles(); const int32 Born = Total - PreviousSpawns; PreviousSpawns = Total;
		if (Born < 0) return Fail(TEXT("EVENT_PAIR_EMITTER_RESET"));
		auto* Events = Instance->GetEventDataSet(Source->GetIdName(), EventName);
		const int32 EventCount = Events && Events->GetCurrentData() ? Events->GetCurrentData()->GetNumInstances() : 0;
		Result->SetNumberField(TEXT("last_event_count"), EventCount);
		Result->SetNumberField(TEXT("last_child_birth_count"), Born);
		if (EventCount > 100000 || Matched + EventCount > 100000) return Fail(TEXT("EVENT_PAIR_POPULATION_BUDGET"));
		if (EventCount != Born || (Handlers[0].MaxEventsPerFrame != 0 && EventCount > static_cast<int32>(Handlers[0].MaxEventsPerFrame))) return Fail(TEXT("EVENT_PAIR_BIRTH_MAPPING_UNRESOLVED"));
		if (!Born) continue;
#if ENGINE_MINOR_VERSION < 4
		const auto& Particles = ChildInstance->GetData();
#else
		const auto& Particles = ChildInstance->GetParticleData();
#endif
		const int32 Count = ChildInstance->GetNumParticles(); if (Count < Born) return Fail(TEXT("EVENT_PAIR_CHILDREN_KILLED_AT_BIRTH"));
		const auto ChildPosition = FNiagaraDataSetAccessor<FNiagaraPosition>::CreateReader(Particles, TEXT("Position"));
		const auto EventPosition = FNiagaraDataSetAccessor<FNiagaraPosition>::CreateReader(*Events, PositionName);
		const auto EventVector = FNiagaraDataSetAccessor<FVector3f>::CreateReader(*Events, PositionName);
		const auto ParentId = FNiagaraDataSetAccessor<FNiagaraID>::CreateReader(*Events, IdName);
		const bool IsPosition = PositionVariable->GetType() == FNiagaraTypeDefinition::GetPositionDef();
		if (!ChildPosition.IsValid() || !ParentId.IsValid() || (IsPosition ? !EventPosition.IsValid() : !EventVector.IsValid())) return Fail(TEXT("EVENT_PAIR_ATTRIBUTE_MISSING"));
		const FTransform SimToWorld = Instance->GetLWCSimToWorld(SourceData->bLocalSpace);
		for (int32 Index = 0; Index < Born; ++Index)
		{
			// Native one-to-one SpawnedParticles handler processes event rows in order;
			// with no regular births the newly appended tail is that exact event cohort.
			const FVector Origin = SimToWorld.TransformPosition(IsPosition ? FVector(EventPosition.Get(Index)) : FVector(EventVector.Get(Index)));
			const FVector Pop = SimToWorld.TransformPosition(FVector(ChildPosition.Get(Count - Born + Index)));
			const FNiagaraID Parent = ParentId.Get(Index); const double Error = FVector::Distance(Origin, Pop);
			if (Origin.ContainsNaN() || Pop.ContainsNaN() || !FMath::IsFinite(Error) || Parent.Index < 0 || Parent.AcquireTag < 0) return Fail(TEXT("EVENT_PAIR_INVALID_PAYLOAD"));
			MaximumError = FMath::Max(MaximumError, Error); ++Matched;
			if (Rows.Num() < 64)
			{
				auto Row = MakeShared<FJsonObject>(); Row->SetNumberField(TEXT("step"), Step + 1); Row->SetNumberField(TEXT("event_row"), Index);
				Row->SetNumberField(TEXT("parent_id_index"), Parent.Index); Row->SetNumberField(TEXT("parent_id_acquire_tag"), Parent.AcquireTag);
				Row->SetStringField(TEXT("event_origin_cm"), Origin.ToString()); Row->SetStringField(TEXT("child_birth_position_cm"), Pop.ToString());
				Row->SetNumberField(TEXT("error_cm"), Error); Rows.Add(MakeShared<FJsonValueObject>(Row));
			}
		}
	}
	Cleanup();
	FString AfterCheckpoint;
	const bool SourcePreserved = VFXForgeNiagaraStackAudit::CaptureSourceRevision(System, AfterCheckpoint) && BeforeCheckpoint == AfterCheckpoint;
	Result->SetBoolField(TEXT("source_checkpoint_preserved"), SourcePreserved);
	Result->SetStringField(TEXT("source_checkpoint"), BeforeCheckpoint);
	if (!Result->GetBoolField(TEXT("cleanup_ok")) || System.GetOutermost()->IsDirty() != Dirty || !SourcePreserved) return Fail(TEXT("ASSET_INVARIANT_OR_TEARDOWN_FAILED"));
	if (!Matched) return Fail(TEXT("EVENT_PAIR_NO_OBSERVED_BIRTHS"));
	Result->SetBoolField(TEXT("success"), true); Result->SetStringField(TEXT("asset_path"), System.GetPathName());
	Result->SetStringField(TEXT("status"), TEXT("measured_cpu_event_origins")); Result->SetNumberField(TEXT("matched_birth_count"), Matched);
	Result->SetNumberField(TEXT("max_error_cm"), MaximumError); Result->SetNumberField(TEXT("step_seconds"), Dt);
	Result->SetNumberField(TEXT("sample_interval_seconds"), Steps * Dt); Result->SetArrayField(TEXT("pair_rows"), Rows);
	Result->SetBoolField(TEXT("pair_rows_truncated"), Matched > Rows.Num()); Result->SetBoolField(TEXT("all_observed_births_measured"), true);
	Result->SetStringField(TEXT("pairing_basis"), TEXT("native_event_row_order_single_one_to_one_handler_no_regular_births"));
	Result->SetStringField(TEXT("reference_position"), TEXT("native_parent_event_payload_at_emission_not_last_live_parent_frame"));
	Result->SetBoolField(TEXT("art_accepted"), false); Result->SetNumberField(TEXT("elapsed_seconds"), FPlatformTime::Seconds() - Started);
	return true;
}

bool VFXForgeNiagaraSimulationAudit::CpuTimeline(UNiagaraSystem& System, const FGuid& EmitterId,
	const TArray<int32>& Steps, TSharedPtr<FJsonObject>& Result)
{
	Result=MakeShared<FJsonObject>(); Result->SetBoolField(TEXT("success"),false); Result->SetBoolField(TEXT("saved"),false);
	auto Fail=[&](const TCHAR* Code){Result->SetStringField(TEXT("error_code"),Code);return false;};
	if(!IsInGameThread()) return Fail(TEXT("GAME_THREAD_REQUIRED"));
	if(Steps.IsEmpty() || Steps.Num()>3) return Fail(TEXT("INVALID_ARGUMENT"));
	for(int32 Index=0;Index<Steps.Num();++Index) if(Steps[Index]<0 || Steps[Index]>30 || (Index>0 && Steps[Index]<=Steps[Index-1])) return Fail(TEXT("INVALID_ARGUMENT"));
	if(System.HasOutstandingCompilationRequests() || !System.IsReadyToRun()) return Fail(TEXT("COMPILE_NOT_READY"));
	const FNiagaraEmitterHandle* Target=nullptr;
	for(const auto& Handle:System.GetEmitterHandles())
	{
		const auto Versioned=Handle.GetInstance(); auto* Emitter=Versioned.Emitter.Get();
		const auto* Data=Emitter?Emitter->GetEmitterData(Versioned.Version):nullptr;
		if(Handle.GetId()==EmitterId) Target=&Handle;
		if(Handle.GetIsEnabled() && (!Data || Data->SimTarget!=ENiagaraSimTarget::CPUSim)) return Fail(TEXT("CPU_AUDIT_REQUIRES_CPU_ONLY_SYSTEM"));
	}
	if(!Target || !Target->GetIsEnabled()) return Fail(TEXT("EMITTER_IDENTITY_UNAVAILABLE"));
	const auto Versioned=Target->GetInstance();
	const auto* Data=Versioned.Emitter->GetEmitterData(Versioned.Version);
	if(!Data) return Fail(TEXT("HYDRATION_REQUIRED"));
	const bool LocalSpace=Data->bLocalSpace, Dirty=System.GetOutermost()->IsDirty();
	const double Started=FPlatformTime::Seconds();
	FPreviewScene Scene; UWorld* World=Scene.GetWorld();
	if(!World) return Fail(TEXT("PREVIEW_WORLD_UNAVAILABLE"));
	if(!World->FXSystem) World->CreateFXSystem();
	TStrongObjectPtr<UNiagaraComponent> Component(NewObject<UNiagaraComponent>(World));
	bool Added=false, Cleaned=false;
	auto Cleanup=[&]()
	{
		if(Cleaned) return; Cleaned=true;
		Component->DeactivateImmediate(); Component->DestroyInstance();
		if(Added) Scene.RemoveComponent(Component.Get());
		World->Tick(LEVELTICK_All,0); FlushRenderingCommands();
		Result->SetBoolField(TEXT("cleanup_ok"),!Component->GetSystemInstanceController().IsValid());
	};
	ON_SCOPE_EXIT {Cleanup();};
	Component->SetAsset(&System); Component->SetForceSolo(true); Component->bAutoActivate=false;
	Scene.AddComponent(Component.Get(),FTransform::Identity); Added=true; Component->Activate(true);
	TArray<TSharedPtr<FJsonValue>> Samples; int32 Advanced=0; bool Aligned=true;
	for(int32 Requested:Steps)
	{
		while(Advanced<Requested)
		{
			if(FPlatformTime::Seconds()-Started>20) return Fail(TEXT("SAMPLER_TIMEOUT"));
			Component->AdvanceSimulation(1,1.0f/30.0f); ++Advanced;
			const auto Controller=Component->GetSystemInstanceController();
			if(!Controller.IsValid()) return Fail(TEXT("SYSTEM_INSTANCE_UNAVAILABLE"));
			Controller->WaitForConcurrentTickAndFinalize();
		}
		const auto Controller=Component->GetSystemInstanceController();
		if(!Controller.IsValid()) return Fail(TEXT("SYSTEM_INSTANCE_UNAVAILABLE"));
		Controller->WaitForConcurrentTickAndFinalize();
		auto* Instance=Controller->GetSystemInstance_Unsafe();
		if(!Instance) return Fail(TEXT("SYSTEM_INSTANCE_UNAVAILABLE"));
		TArray<FVector> Positions,Velocities; int32 Count=-1; bool Found=false;
		for(const auto& Emitter:Instance->GetEmitters())
		{
			if(Emitter->GetEmitterHandle().GetId()!=EmitterId) continue;
			Found=true; Count=Emitter->GetNumParticles();
			if(Count<0 || Count>1000000) return Fail(TEXT("POPULATION_METRICS_BUDGET_EXCEEDED"));
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION < 4
			const auto& Particles=Emitter->GetData();
#else
			const auto& Particles=Emitter->GetParticleData();
#endif
			const auto Position=FNiagaraDataSetAccessor<FNiagaraPosition>::CreateReader(Particles,TEXT("Position"));
			const auto Velocity=FNiagaraDataSetAccessor<FVector3f>::CreateReader(Particles,TEXT("Velocity"));
			if(Count>0 && (!Position.IsValid() || !Velocity.IsValid())) return Fail(TEXT("ATTRIBUTE_MISSING"));
			const FTransform SimToWorld=Instance->GetLWCSimToWorld(LocalSpace);
			Positions.Reserve(Count); Velocities.Reserve(Count);
			for(int32 Index=0;Index<Count;++Index)
			{
				Positions.Add(SimToWorld.TransformPosition(FVector(Position.Get(Index))));
				Velocities.Add(SimToWorld.TransformVector(FVector(Velocity.Get(Index))));
			}
			break;
		}
		if(!Found) return Fail(TEXT("EMITTER_INSTANCE_UNAVAILABLE"));
		TSharedPtr<FJsonObject> Metrics;
		if(!Summarize(Positions,Velocities,Metrics)){Result=Metrics;return false;}
		Metrics->SetStringField(TEXT("coordinate_space"),TEXT("private_preview_world_native_lwc_sim_to_world"));
		Metrics->SetStringField(TEXT("velocity_space"),TEXT("private_preview_world_sim_to_world_vector"));
		Metrics->SetStringField(TEXT("speed_units"),TEXT("unreal_centimeters_per_second"));
		TSharedRef<FJsonObject> Sample=MakeShared<FJsonObject>();
		const double Age=Controller->GetAge();
		if(!FMath::IsFinite(Age)) return Fail(TEXT("SYSTEM_AGE_NON_FINITE"));
		const bool Match=FMath::Abs(Age-Requested/30.0)<=1e-3; Aligned &= Match;
		Sample->SetNumberField(TEXT("requested_manual_time"),Requested/30.0); Sample->SetNumberField(TEXT("actual_system_age"),Age);
		Sample->SetBoolField(TEXT("system_age_matches_requested_time"),Match); Sample->SetObjectField(TEXT("population_metrics"),Metrics);
		Sample->SetBoolField(TEXT("success"),true); Samples.Add(MakeShared<FJsonValueObject>(Sample));
	}
	Cleanup();
	const bool Preserved=System.GetOutermost()->IsDirty()==Dirty && Data->bLocalSpace==LocalSpace && Data->SimTarget==ENiagaraSimTarget::CPUSim;
	if(!Result->GetBoolField(TEXT("cleanup_ok"))) return Fail(TEXT("TEARDOWN_FAILED"));
	if(!Preserved) return Fail(TEXT("ASSET_INVARIANT_CHANGED"));
	Result->SetBoolField(TEXT("success"),true); Result->SetStringField(TEXT("status"),Aligned?TEXT("measured_cpu_preview_timeline"):TEXT("age_alignment_unverified"));
	Result->SetStringField(TEXT("sampling_mode"),TEXT("continuous_single_private_preview"));
	Result->SetStringField(TEXT("asset_path"),System.GetPathName()); Result->SetStringField(TEXT("emitter_name"),Target->GetName().ToString());
	Result->SetStringField(TEXT("expected_emitter_handle_id"),EmitterId.ToString(EGuidFormats::DigitsWithHyphens));
	Result->SetBoolField(TEXT("all_samples_captured"),true); Result->SetBoolField(TEXT("requested_ages_verified"),Aligned);
	Result->SetBoolField(TEXT("same_particle_cohort"),false); Result->SetStringField(TEXT("cohort_status"),TEXT("births_deaths_and_persistent_ids_not_tracked"));
	Result->SetBoolField(TEXT("asset_observations_preserved"),Preserved); Result->SetBoolField(TEXT("screen_coverage_measured"),false);
	Result->SetBoolField(TEXT("thresholds_evaluated"),false); Result->SetBoolField(TEXT("art_accepted"),false);
	Result->SetNumberField(TEXT("elapsed_seconds"),FPlatformTime::Seconds()-Started); Result->SetArrayField(TEXT("samples"),Samples);
	return true;
}
