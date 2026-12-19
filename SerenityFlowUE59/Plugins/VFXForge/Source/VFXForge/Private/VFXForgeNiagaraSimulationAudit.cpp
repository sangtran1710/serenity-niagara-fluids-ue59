#include "VFXForgeNiagaraSimulationAudit.h"
#include "VFXForgeNiagaraGpuSimCache.h"
#include "VFXForgeToolRegistry.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/PlatformTime.h"
#include "NiagaraSystem.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraEmitter.h"
#include "Async/TaskGraphInterfaces.h"
#include "Containers/Ticker.h"
#include "Misc/CoreDelegates.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

namespace
{
bool AuditError(TSharedPtr<FJsonObject>& Result, const TCHAR* Code)
{
	Result = MakeShared<FJsonObject>(); Result->SetBoolField(TEXT("success"), false); Result->SetStringField(TEXT("error_code"), Code); return false;
}
TSharedRef<FJsonObject> Vector(const FVector& Value)
{
	TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetNumberField(TEXT("x"), Value.X); Json->SetNumberField(TEXT("y"), Value.Y); Json->SetNumberField(TEXT("z"), Value.Z); return Json;
}
}
bool VFXForgeNiagaraSimulationAudit::Summarize(const TArray<FVector>& Positions, const TArray<FVector>& Velocities, TSharedPtr<FJsonObject>& Result)
{
	if (Positions.Num() != Velocities.Num()) return AuditError(Result, TEXT("ATTRIBUTE_COUNT_MISMATCH"));
	if (Positions.Num() > 1000000) return AuditError(Result, TEXT("POPULATION_METRICS_BUDGET_EXCEEDED"));
	FBox Box(ForceInit);
	FVector MeanVelocity = FVector::ZeroVector;
	double MeanSpeed = 0, MaxSpeed = 0;
	for (int32 Index = 0; Index < Positions.Num(); ++Index)
	{
		const auto& P = Positions[Index]; const auto& V = Velocities[Index];
		if (!FMath::IsFinite(P.X) || !FMath::IsFinite(P.Y) || !FMath::IsFinite(P.Z)
			|| !FMath::IsFinite(V.X) || !FMath::IsFinite(V.Y) || !FMath::IsFinite(V.Z)) return AuditError(Result, TEXT("PARTICLE_NON_FINITE"));
		const double Speed = V.Size();
		if (!FMath::IsFinite(Speed)) return AuditError(Result, TEXT("METRIC_NUMERIC_OVERFLOW"));
		// Online means avoid a large sum and are computed over every row, not the
		// response's sampled/truncated row prefix. Mean speed != mean velocity size.
		MeanSpeed += (Speed - MeanSpeed) / (Index + 1.0);
		MeanVelocity += (V - MeanVelocity) / (Index + 1.0);
		MaxSpeed = FMath::Max(MaxSpeed, Speed); Box += P;
	}
	if (!FMath::IsFinite(MeanSpeed) || MeanVelocity.ContainsNaN() || !FMath::IsFinite(MeanVelocity.X) || !FMath::IsFinite(MeanVelocity.Y) || !FMath::IsFinite(MeanVelocity.Z))
		return AuditError(Result, TEXT("METRIC_NUMERIC_OVERFLOW"));
	Result = MakeShared<FJsonObject>(); Result->SetBoolField(TEXT("success"), true);
	Result->SetNumberField(TEXT("population_count"), Positions.Num()); Result->SetBoolField(TEXT("full_population_measured"), true);
	Result->SetBoolField(TEXT("empty_population"), Positions.IsEmpty());
	Result->SetStringField(TEXT("coordinate_space"), TEXT("native_simcache_position_reader_without_local_to_world"));
	Result->SetStringField(TEXT("velocity_space"), TEXT("native_velocity_attribute_not_transformed"));
	Result->SetStringField(TEXT("speed_units"), TEXT("simulation_units_per_second"));
	Result->SetBoolField(TEXT("particle_centers_only"), true); Result->SetBoolField(TEXT("rendered_coverage_measured"), false);
	if (Positions.IsEmpty())
	{
		for (const TCHAR* Field : { TEXT("particle_center_bounds"), TEXT("mean_velocity"), TEXT("mean_speed"), TEXT("max_speed") }) Result->SetField(Field, MakeShared<FJsonValueNull>());
	}
	else
	{
		const FVector Extent = Box.GetExtent();
		if (!FMath::IsFinite(Extent.X) || !FMath::IsFinite(Extent.Y) || !FMath::IsFinite(Extent.Z)) return AuditError(Result, TEXT("METRIC_NUMERIC_OVERFLOW"));
		TSharedRef<FJsonObject> Bounds = MakeShared<FJsonObject>();
		Bounds->SetObjectField(TEXT("min"), Vector(Box.Min)); Bounds->SetObjectField(TEXT("max"), Vector(Box.Max)); Bounds->SetObjectField(TEXT("extent"), Vector(Extent));
		Result->SetObjectField(TEXT("particle_center_bounds"), Bounds); Result->SetObjectField(TEXT("mean_velocity"), Vector(MeanVelocity));
		Result->SetNumberField(TEXT("mean_speed"), MeanSpeed); Result->SetNumberField(TEXT("max_speed"), MaxSpeed);
	}
	return true;
}

void VFXForgeNiagaraSimulationAudit::Register(FVFXForgeToolRegistry& Registry)
{
	FVFXForgeToolDefinition Tool; Tool.ToolsetName = TEXT("Niagara"); Tool.Name = TEXT("audit_niagara_simulation");
	Tool.Description = TEXT("Queue a private-preview audit; success means queued, not measured. Poll with poll_niagara_simulation_audit. Native CPU emitters use a continuous private preview; GPU samples independently restart previews. Default manual times 0.5/1.0 s. CPU step zero is supported, GPU step zero refuses. Full-population center bounds/speeds and actual controller age; no compile/save/live-actor reset, coverage or art certificate. Existing non-interruptible tick/flush limits apply.");
	Tool.InputSchema = MakeShared<FJsonObject>(); Tool.InputSchema->SetStringField(TEXT("type"), TEXT("object")); Tool.InputSchema->SetBoolField(TEXT("additionalProperties"), false);
	TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>();
	for (const TCHAR* Name : { TEXT("asset_path"), TEXT("emitter_name"), TEXT("expected_emitter_handle_id") })
	{
		TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>(); Property->SetStringField(TEXT("type"), TEXT("string")); Properties->SetObjectField(Name, Property);
	}
	TSharedRef<FJsonObject> Steps = MakeShared<FJsonObject>(), Item = MakeShared<FJsonObject>();
	Item->SetStringField(TEXT("type"), TEXT("integer")); Item->SetNumberField(TEXT("minimum"), 0); Item->SetNumberField(TEXT("maximum"), 30);
	Steps->SetStringField(TEXT("type"), TEXT("array")); Steps->SetObjectField(TEXT("items"), Item); Steps->SetNumberField(TEXT("minItems"), 1); Steps->SetNumberField(TEXT("maxItems"), 3); Properties->SetObjectField(TEXT("sample_steps"), Steps);
	TSharedRef<FJsonObject> ThresholdSchema=MakeShared<FJsonObject>(), ThresholdProps=MakeShared<FJsonObject>();
	ThresholdSchema->SetStringField(TEXT("type"),TEXT("object")); ThresholdSchema->SetBoolField(TEXT("additionalProperties"),false);
	TSharedRef<FJsonObject> Space=MakeShared<FJsonObject>(); Space->SetStringField(TEXT("type"),TEXT("string"));
	Space->SetArrayField(TEXT("enum"),{MakeShared<FJsonValueString>(TEXT("private_preview_world")),MakeShared<FJsonValueString>(TEXT("native_simulation"))});
	ThresholdProps->SetObjectField(TEXT("metric_space"),Space);
	for(const TCHAR* Key:{TEXT("population_min"),TEXT("population_max"),TEXT("mean_speed_max"),TEXT("max_speed_max"),TEXT("center_extent_max")})
	{
		TSharedRef<FJsonObject> Number=MakeShared<FJsonObject>(); Number->SetStringField(TEXT("type"),TEXT("number")); Number->SetNumberField(TEXT("minimum"),0);
		ThresholdProps->SetObjectField(Key,Number);
	}
	ThresholdSchema->SetObjectField(TEXT("properties"),ThresholdProps); ThresholdSchema->SetArrayField(TEXT("required"),{MakeShared<FJsonValueString>(TEXT("metric_space"))});
	ThresholdSchema->SetStringField(TEXT("description"),TEXT("Optional explicit brief thresholds, applied at every requested sample. CPU private_preview_world uses cm and cm/s; GPU native_simulation uses simulation units. center_extent_max limits the largest center-AABB half extent, not rendered geometry. Missing metrics remain unknown. Not art approval."));
	Properties->SetObjectField(TEXT("thresholds"),ThresholdSchema);
	auto EventPair = MakeShared<FJsonObject>(); auto EventProps = MakeShared<FJsonObject>();
	EventPair->SetStringField(TEXT("type"), TEXT("object")); EventPair->SetBoolField(TEXT("additionalProperties"), false);
	TArray<TSharedPtr<FJsonValue>> EventRequired;
	for (const TCHAR* Key : { TEXT("child_emitter_handle_id"), TEXT("event_name"), TEXT("event_position_attribute"), TEXT("event_parent_id_attribute") })
	{
		auto Field = MakeShared<FJsonObject>(); Field->SetStringField(TEXT("type"), TEXT("string")); EventProps->SetObjectField(Key, Field); EventRequired.Add(MakeShared<FJsonValueString>(Key));
	}
	auto Count = MakeShared<FJsonObject>(); Count->SetStringField(TEXT("type"), TEXT("integer")); Count->SetNumberField(TEXT("minimum"), 1); Count->SetNumberField(TEXT("maximum"), 240);
	EventProps->SetObjectField(TEXT("step_count"), Count); EventRequired.Add(MakeShared<FJsonValueString>(TEXT("step_count")));
	EventPair->SetObjectField(TEXT("properties"), EventProps); EventPair->SetArrayField(TEXT("required"), EventRequired);
	EventPair->SetStringField(TEXT("description"), TEXT("Optional CPU event-origin measurement at 1/240s for up to 1s. Source is emitter_name; child must have one one-to-one SpawnedParticles handler and no regular births. Explicit payload field names from cached_update_event_generators; unsupported/missing mapping refuses. Cannot combine with sample_steps or thresholds."));
	Properties->SetObjectField(TEXT("event_origins"), EventPair);
	auto Motion = MakeShared<FJsonObject>(); auto MotionProps = MakeShared<FJsonObject>();
	Motion->SetStringField(TEXT("type"), TEXT("object")); Motion->SetBoolField(TEXT("additionalProperties"), false);
	auto MotionSteps = MakeShared<FJsonObject>(); MotionSteps->SetStringField(TEXT("type"), TEXT("integer")); MotionSteps->SetNumberField(TEXT("minimum"), 1); MotionSteps->SetNumberField(TEXT("maximum"), 240);
	MotionProps->SetObjectField(TEXT("step_count"), MotionSteps);
	auto Contact = MakeShared<FJsonObject>(); Contact->SetStringField(TEXT("type"), TEXT("boolean")); Contact->SetStringField(TEXT("description"), TEXT("Opt-in native CollisionEvent correlation, one step in world post-actor-tick phase. Requires async queue/poll and a ticking source world. Uses native payload plus adjacent-ID samples; no inferred friction coefficient.")); MotionProps->SetObjectField(TEXT("native_collision_events"),Contact);
	auto Dt = MakeShared<FJsonObject>(); Dt->SetStringField(TEXT("type"), TEXT("number")); Dt->SetNumberField(TEXT("minimum"), 1.0/240); Dt->SetNumberField(TEXT("maximum"), 1.0/30); MotionProps->SetObjectField(TEXT("step_seconds"), Dt);
	for (const TCHAR* Key : {TEXT("component_path"), TEXT("expected_world_package")}) { auto S = MakeShared<FJsonObject>(); S->SetStringField(TEXT("type"), TEXT("string")); MotionProps->SetObjectField(Key, S); }
	Motion->SetObjectField(TEXT("properties"), MotionProps); Motion->SetArrayField(TEXT("required"), {MakeShared<FJsonValueString>(TEXT("step_count")),MakeShared<FJsonValueString>(TEXT("step_seconds"))});
	Motion->SetStringField(TEXT("description"), TEXT("CPU persistent-ID trajectory audit, bounded continuous simulation. Optional exact editor component/world pair clones transform and overrides; never ticks/resets source. Requires authored IDs. Full data saved locally; compact response. Incompatible with sample_steps, thresholds, event_origins. No collision causality, art or GPU-time certificate."));
	Properties->SetObjectField(TEXT("motion_trace"), Motion);
	Tool.InputSchema->SetObjectField(TEXT("properties"), Properties);
	Tool.InputSchema->SetArrayField(TEXT("required"), { MakeShared<FJsonValueString>(TEXT("asset_path")), MakeShared<FJsonValueString>(TEXT("emitter_name")), MakeShared<FJsonValueString>(TEXT("expected_emitter_handle_id")) });
	Tool.Execute = FVFXForgeToolExecute::CreateStatic(&Begin);
	FString Message; if (!Registry.RegisterTool(Tool, Message)) UE_LOG(LogTemp, Error, TEXT("Simulation audit registration: %s"), *Message);
	FVFXForgeToolDefinition Query; Query.ToolsetName = TEXT("Niagara"); Query.Name = TEXT("poll_niagara_simulation_audit");
	Query.Description = TEXT("Retrieve one process-local simulation audit token. success means found, not a passed audit; check state and result.status/all_samples_captured. Polling never advances or resets live actors.");
	Query.InputSchema = MakeShared<FJsonObject>(); Query.InputSchema->SetStringField(TEXT("type"), TEXT("object")); Query.InputSchema->SetBoolField(TEXT("additionalProperties"), false);
	TSharedRef<FJsonObject> QueryProperties = MakeShared<FJsonObject>(), Token = MakeShared<FJsonObject>(); Token->SetStringField(TEXT("type"), TEXT("string")); QueryProperties->SetObjectField(TEXT("job_id"), Token);
	Query.InputSchema->SetObjectField(TEXT("properties"), QueryProperties); Query.InputSchema->SetArrayField(TEXT("required"), { MakeShared<FJsonValueString>(TEXT("job_id")) });
	Query.Execute = FVFXForgeToolExecute::CreateStatic(&Poll);
	if (!Registry.RegisterTool(Query, Message)) UE_LOG(LogTemp, Error, TEXT("Simulation audit poll registration: %s"), *Message);
}

static bool RunSimulationAudit(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result, bool bValidateOnly)
{
	if (!IsInGameThread()) return AuditError(Result, TEXT("GAME_THREAD_REQUIRED"));
	if (!Input.IsValid()) return AuditError(Result, TEXT("INVALID_ARGUMENT"));
	for (const auto& Pair : Input->Values)
		if (Pair.Key != TEXT("asset_path") && Pair.Key != TEXT("emitter_name") && Pair.Key != TEXT("expected_emitter_handle_id") && Pair.Key != TEXT("sample_steps") && Pair.Key != TEXT("thresholds") && Pair.Key != TEXT("event_origins") && Pair.Key != TEXT("motion_trace")) return AuditError(Result, TEXT("INVALID_ARGUMENT"));
	TSharedPtr<FJsonObject> Motion;
	if (Input->HasField(TEXT("motion_trace")))
	{
		const TSharedPtr<FJsonObject>* Raw = nullptr;
		if (Input->HasField(TEXT("sample_steps")) || Input->HasField(TEXT("thresholds")) || Input->HasField(TEXT("event_origins")) || !Input->TryGetObjectField(TEXT("motion_trace"), Raw)) return AuditError(Result, TEXT("INVALID_MOTION_TRACE"));
		Motion = MakeShared<FJsonObject>(); double CountValue = 0, StepValue = 0;
		if (!(*Raw)->TryGetNumberField(TEXT("step_count"), CountValue) || !FMath::IsFinite(CountValue) || CountValue != FMath::FloorToDouble(CountValue) || CountValue < 1 || CountValue > 240
			|| !(*Raw)->TryGetNumberField(TEXT("step_seconds"), StepValue) || !FMath::IsFinite(StepValue) || StepValue < 1.0/240 || StepValue > 1.0/30) return AuditError(Result, TEXT("INVALID_MOTION_TRACE"));
		Motion->SetNumberField(TEXT("step_count"), CountValue); Motion->SetNumberField(TEXT("step_seconds"), StepValue);
		for (const auto& Entry : (*Raw)->Values)
		{
			if (Entry.Key == TEXT("step_count") || Entry.Key == TEXT("step_seconds")) continue;
			if (Entry.Key == TEXT("native_collision_events")) { if(Entry.Value->Type!=EJson::Boolean)return AuditError(Result,TEXT("INVALID_MOTION_TRACE"));Motion->SetBoolField(Entry.Key,Entry.Value->AsBool());continue; }
			if (Entry.Key != TEXT("component_path") && Entry.Key != TEXT("expected_world_package")) return AuditError(Result, TEXT("INVALID_MOTION_TRACE"));
			FString Value; if (!Entry.Value->TryGetString(Value) || Value.IsEmpty() || Value.Len() > 2048) return AuditError(Result, TEXT("INVALID_MOTION_TRACE")); Motion->SetStringField(Entry.Key, Value);
		}
		if (Motion->HasField(TEXT("component_path")) != Motion->HasField(TEXT("expected_world_package"))) return AuditError(Result, TEXT("INVALID_MOTION_TRACE"));
	}
	TSharedPtr<FJsonObject> EventPair;
	if (Input->HasField(TEXT("event_origins")))
	{
		const TSharedPtr<FJsonObject>* Raw = nullptr;
		if (Input->HasField(TEXT("sample_steps")) || Input->HasField(TEXT("thresholds")) || !Input->TryGetObjectField(TEXT("event_origins"), Raw) || !Raw || (*Raw)->Values.Num() != 5) return AuditError(Result, TEXT("INVALID_EVENT_PAIR"));
		EventPair = MakeShared<FJsonObject>();
		for (const TCHAR* Key : { TEXT("child_emitter_handle_id"), TEXT("event_name"), TEXT("event_position_attribute"), TEXT("event_parent_id_attribute") })
		{
			FString Value; if (!(*Raw)->TryGetStringField(Key, Value) || Value.IsEmpty() || Value.Len() > 256) return AuditError(Result, TEXT("INVALID_EVENT_PAIR"));
			EventPair->SetStringField(Key, Value);
		}
		FGuid Child; double Count = 0;
		if (!FGuid::Parse(EventPair->GetStringField(TEXT("child_emitter_handle_id")), Child) || !Child.IsValid()
			|| !(*Raw)->TryGetNumberField(TEXT("step_count"), Count) || !FMath::IsFinite(Count) || Count != FMath::FloorToDouble(Count) || Count < 1 || Count > 240) return AuditError(Result, TEXT("INVALID_EVENT_PAIR"));
		EventPair->SetNumberField(TEXT("step_count"), Count);
	}
	TSharedPtr<FJsonObject> Thresholds;
	if(Input->HasField(TEXT("thresholds")))
	{
		const TSharedPtr<FJsonObject>* Value=nullptr;
		if(!Input->TryGetObjectField(TEXT("thresholds"),Value) || !Value || !(*Value)->HasTypedField<EJson::String>(TEXT("metric_space")) || (*Value)->Values.Num()<2) return AuditError(Result,TEXT("INVALID_THRESHOLDS"));
		Thresholds=MakeShared<FJsonObject>(); Thresholds->SetStringField(TEXT("metric_space"),(*Value)->GetStringField(TEXT("metric_space")));
		const FString MetricSpace=Thresholds->GetStringField(TEXT("metric_space"));
		if(MetricSpace!=TEXT("private_preview_world") && MetricSpace!=TEXT("native_simulation")) return AuditError(Result,TEXT("INVALID_THRESHOLDS"));
		for(const auto& Pair:(*Value)->Values)
		{
			const FString Key(*Pair.Key); if(Key==TEXT("metric_space")) continue;
			if(Key!=TEXT("population_min") && Key!=TEXT("population_max") && Key!=TEXT("mean_speed_max") && Key!=TEXT("max_speed_max") && Key!=TEXT("center_extent_max")) return AuditError(Result,TEXT("INVALID_THRESHOLDS"));
			double Number=0;
			if(Pair.Value->Type!=EJson::Number || !Pair.Value->TryGetNumber(Number) || !FMath::IsFinite(Number) || Number<0) return AuditError(Result,TEXT("INVALID_THRESHOLDS"));
			if(Key.StartsWith(TEXT("population_")) && (Number!=FMath::FloorToDouble(Number) || Number>1000000)) return AuditError(Result,TEXT("INVALID_THRESHOLDS"));
			Thresholds->SetNumberField(Key,Number);
		}
		double Minimum=0,Maximum=0;
		if(Thresholds->TryGetNumberField(TEXT("population_min"),Minimum) && Thresholds->TryGetNumberField(TEXT("population_max"),Maximum) && Minimum>Maximum) return AuditError(Result,TEXT("INVALID_THRESHOLDS"));
	}
	FString Asset, Emitter, Expected;
	for (const TCHAR* Field : { TEXT("asset_path"), TEXT("emitter_name"), TEXT("expected_emitter_handle_id") })
		if (!Input->HasTypedField<EJson::String>(Field) || Input->GetStringField(Field).IsEmpty() || Input->GetStringField(Field).Len() > 2048) return AuditError(Result, TEXT("INVALID_ARGUMENT"));
	Asset = Input->GetStringField(TEXT("asset_path")); Emitter = Input->GetStringField(TEXT("emitter_name")); Expected = Input->GetStringField(TEXT("expected_emitter_handle_id"));
	FGuid ExpectedId; if (!FGuid::Parse(Expected, ExpectedId) || !ExpectedId.IsValid()) return AuditError(Result, TEXT("INVALID_EMITTER_HANDLE_ID"));
	TArray<int32> Steps = { 15, 30 };
	if (Input->HasField(TEXT("sample_steps")))
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Input->TryGetArrayField(TEXT("sample_steps"), Values) || !Values || Values->IsEmpty() || Values->Num() > 3) return AuditError(Result, TEXT("INVALID_ARGUMENT"));
		Steps.Empty();
		for (const auto& Value : *Values)
		{
			double Number = 0;
			if (!Value.IsValid() || Value->Type != EJson::Number || !Value->TryGetNumber(Number) || !FMath::IsFinite(Number) || Number != FMath::FloorToDouble(Number) || Number < 0 || Number > 30 || (!Steps.IsEmpty() && Number <= Steps.Last())) return AuditError(Result, TEXT("INVALID_ARGUMENT"));
			Steps.Add(static_cast<int32>(Number));
		}
	}
	if (!Asset.StartsWith(TEXT("/Game/"))) return AuditError(Result, TEXT("INVALID_ASSET_PATH"));
	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *Asset);
	if (!System || System->GetPathName() != Asset) return AuditError(Result, TEXT("SYSTEM_IDENTITY_UNAVAILABLE"));
	int32 Matches = 0; bool Cpu=false;
	for (const auto& Handle : System->GetEmitterHandles())
		if (Handle.GetName().ToString() == Emitter)
		{
			++Matches;
			if (Handle.GetId() != ExpectedId) return AuditError(Result, TEXT("EMITTER_IDENTITY_CHANGED"));
			const auto Versioned=Handle.GetInstance(); auto* NativeEmitter=Versioned.Emitter.Get();
			const auto* Data=NativeEmitter?NativeEmitter->GetEmitterData(Versioned.Version):nullptr;
			if(!Data) return AuditError(Result,TEXT("HYDRATION_REQUIRED"));
			Cpu=Data->SimTarget==ENiagaraSimTarget::CPUSim;
		}
	if (Matches != 1) return AuditError(Result, TEXT("EMITTER_IDENTITY_UNAVAILABLE"));
	if (Motion.IsValid() && !Cpu) return AuditError(Result, TEXT("CPU_MOTION_TRACE_REQUIRED"));
	if (EventPair.IsValid() && !Cpu) return AuditError(Result, TEXT("CPU_EVENT_AUDIT_REQUIRED"));
	if(!Cpu && Steps[0]==0) return AuditError(Result,TEXT("GPU_ZERO_STEP_UNSUPPORTED"));
	if(Thresholds.IsValid() && Thresholds->GetStringField(TEXT("metric_space"))!=(Cpu?TEXT("private_preview_world"):TEXT("native_simulation"))) return AuditError(Result,TEXT("THRESHOLD_SPACE_MISMATCH"));
	if (bValidateOnly)
	{
		Result = MakeShared<FJsonObject>(); Result->SetStringField(TEXT("asset_path"), Asset); Result->SetStringField(TEXT("emitter_name"), Emitter);
		Result->SetStringField(TEXT("expected_emitter_handle_id"), ExpectedId.ToString(EGuidFormats::DigitsWithHyphens));
		if (Motion.IsValid()) Result->SetObjectField(TEXT("motion_trace"), Motion);
		else if (EventPair.IsValid()) Result->SetObjectField(TEXT("event_origins"), EventPair);
		else { TArray<TSharedPtr<FJsonValue>> Values; for (int32 Step : Steps) Values.Add(MakeShared<FJsonValueNumber>(Step)); Result->SetArrayField(TEXT("sample_steps"), Values); }
		if(Thresholds.IsValid()) Result->SetObjectField(TEXT("thresholds"),Thresholds); return true;
	}
	if(Cpu)
	{
		bool Contact=false;if(Motion.IsValid()&&Motion->TryGetBoolField(TEXT("native_collision_events"),Contact)&&Contact)return AuditError(Result,TEXT("CONTACT_TRACE_REQUIRES_ASYNC_QUEUE"));
		if (Motion.IsValid()) return VFXForgeNiagaraSimulationAudit::CpuMotionTrace(*System, ExpectedId, Motion, Result);
		if (EventPair.IsValid()) return VFXForgeNiagaraSimulationAudit::CpuEventOrigins(*System, ExpectedId, EventPair, Result);
		const bool Produced=VFXForgeNiagaraSimulationAudit::CpuTimeline(*System,ExpectedId,Steps,Result);
		if(Produced) VFXForgeNiagaraSimulationAudit::EvaluateThresholds(Result,Thresholds); return Produced;
	}
	TArray<TSharedPtr<FJsonValue>> Samples;
	const double Started = FPlatformTime::Seconds(); bool Complete = true, AgesAligned = true;
	for (int32 Step : Steps)
	{
		if (FPlatformTime::Seconds() - Started > 60) { Complete = false; break; }
		TSharedRef<FJsonObject> Request = MakeShared<FJsonObject>();
		Request->SetStringField(TEXT("asset_path"), Asset); Request->SetStringField(TEXT("emitter_name"), Emitter);
		Request->SetNumberField(TEXT("dt"), 1.0 / 30.0); Request->SetNumberField(TEXT("step_count"), Step); Request->SetNumberField(TEXT("max_rows"), 1);
		TSharedPtr<FJsonObject> Frame;
		const bool Captured = FVFXForgeNiagaraGpuSimCache::Capture(Request, Frame);
		if (!Frame.IsValid()) { AuditError(Frame, TEXT("CAPTURE_RECEIPT_MISSING")); }
		Frame->SetNumberField(TEXT("requested_manual_time"), Step / 30.0);
		Frame->RemoveField(TEXT("rows")); Samples.Add(MakeShared<FJsonValueObject>(Frame));
		FString Id; FGuid ObservedId;
		if (!Captured || !Frame->TryGetStringField(TEXT("emitter_handle_id"), Id) || !FGuid::Parse(Id, ObservedId) || ObservedId != ExpectedId)
		{
			Complete = false;
			if (Captured) { Frame->SetBoolField(TEXT("success"), false); Frame->SetStringField(TEXT("error_code"), TEXT("EMITTER_IDENTITY_CHANGED")); }
			break;
		}
		const TSharedPtr<FJsonObject>* Metrics = nullptr;
		if (!Frame->TryGetObjectField(TEXT("population_metrics"), Metrics) || !Metrics || !Metrics->IsValid()
			|| !(*Metrics)->GetBoolField(TEXT("full_population_measured")))
		{
			Complete = false; Frame->SetBoolField(TEXT("success"), false); Frame->SetStringField(TEXT("error_code"), TEXT("POPULATION_METRICS_UNAVAILABLE")); break;
		}
		double Age = 0;
		const bool Aligned = Frame->TryGetNumberField(TEXT("actual_system_age"), Age) && FMath::IsFinite(Age) && FMath::Abs(Age - Step / 30.0) <= 1e-3;
		Frame->SetBoolField(TEXT("system_age_matches_requested_time"), Aligned); AgesAligned &= Aligned;
	}
	const double Elapsed = FPlatformTime::Seconds() - Started;
	if (Elapsed > 60) Complete = false;
	Result = MakeShared<FJsonObject>(); Result->SetBoolField(TEXT("success"), true);
	Result->SetStringField(TEXT("asset_path"), Asset); Result->SetStringField(TEXT("emitter_name"), Emitter); Result->SetStringField(TEXT("expected_emitter_handle_id"), Expected);
	Result->SetStringField(TEXT("status"), !Complete ? TEXT("incomplete") : !AgesAligned ? TEXT("age_alignment_unverified") : TEXT("measured_gpu_preview_samples"));
	Result->SetStringField(TEXT("sampling_mode"), TEXT("independent_private_preview_restarts_not_continuous_timeline"));
	Result->SetBoolField(TEXT("all_samples_captured"), Complete && Samples.Num() == Steps.Num()); Result->SetBoolField(TEXT("requested_ages_verified"), Complete && AgesAligned);
	Result->SetBoolField(TEXT("same_particle_cohort"), false); Result->SetBoolField(TEXT("screen_coverage_measured"), false); Result->SetBoolField(TEXT("art_accepted"), false);
	Result->SetBoolField(TEXT("thresholds_evaluated"), false); Result->SetBoolField(TEXT("saved"), false);
	Result->SetBoolField(TEXT("flush_interruptible"), false); Result->SetBoolField(TEXT("deadline_exceeded"), Elapsed > 60);
	Result->SetNumberField(TEXT("elapsed_seconds"), Elapsed); Result->SetNumberField(TEXT("requested_sample_count"), Steps.Num());
	Result->SetArrayField(TEXT("samples"), Samples);
	VFXForgeNiagaraSimulationAudit::EvaluateThresholds(Result,Thresholds);
	return true;
}

void VFXForgeNiagaraSimulationAudit::EvaluateThresholds(const TSharedPtr<FJsonObject>& Result,const TSharedPtr<FJsonObject>& Thresholds)
{
	Result->SetBoolField(TEXT("thresholds_evaluated"),Thresholds.IsValid());
	if(!Thresholds.IsValid()){Result->SetStringField(TEXT("threshold_status"),TEXT("not_requested"));return;}
	TArray<TSharedPtr<FJsonValue>> Checks; bool Failed=false,Unknown=false;
	const TArray<TSharedPtr<FJsonValue>>* Samples=nullptr;
	if(!Result->TryGetArrayField(TEXT("samples"),Samples) || !Samples || Samples->IsEmpty()) Unknown=true;
	if(Samples) for(int32 Index=0;Index<Samples->Num();++Index)
	{
		const auto Sample=(*Samples)[Index]->AsObject(); const TSharedPtr<FJsonObject>* Metrics=nullptr;
		Sample->TryGetObjectField(TEXT("population_metrics"),Metrics);
		for(const auto& Pair:Thresholds->Values)
		{
			const FString Key(*Pair.Key); if(Key==TEXT("metric_space")) continue;
			double Observed=0; bool Available=false;
			if(Metrics && (*Metrics)->GetBoolField(TEXT("full_population_measured")))
			{
				const TCHAR* Metric=Key.StartsWith(TEXT("population_"))?TEXT("population_count"):Key==TEXT("mean_speed_max")?TEXT("mean_speed"):TEXT("max_speed");
				Available=(*Metrics)->TryGetNumberField(Metric,Observed);
				if(Key==TEXT("center_extent_max"))
				{
					const TSharedPtr<FJsonObject>* Bounds=nullptr; const TSharedPtr<FJsonObject>* Extent=nullptr; double X=0,Y=0,Z=0;
					Available=(*Metrics)->TryGetObjectField(TEXT("particle_center_bounds"),Bounds) && Bounds && (*Bounds)->TryGetObjectField(TEXT("extent"),Extent) && Extent
						&& (*Extent)->TryGetNumberField(TEXT("x"),X) && (*Extent)->TryGetNumberField(TEXT("y"),Y) && (*Extent)->TryGetNumberField(TEXT("z"),Z);
					Observed=FMath::Max3(X,Y,Z);
				}
			}
			Available &= FMath::IsFinite(Observed);
			const double Limit=Pair.Value->AsNumber(); const bool Pass=Available && (Key==TEXT("population_min")?Observed>=Limit:Observed<=Limit);
			Failed |= Available && !Pass; Unknown |= !Available;
			TSharedRef<FJsonObject> Check=MakeShared<FJsonObject>(); Check->SetNumberField(TEXT("sample_index"),Index); Check->SetStringField(TEXT("criterion"),Key);
			Check->SetNumberField(TEXT("limit"),Limit); Check->SetStringField(TEXT("status"),!Available?TEXT("unknown"):Pass?TEXT("passed"):TEXT("failed"));
			if(Available) Check->SetNumberField(TEXT("observed"),Observed); else Check->SetField(TEXT("observed"),MakeShared<FJsonValueNull>());
			Checks.Add(MakeShared<FJsonValueObject>(Check));
		}
	}
	bool Complete=false,Aligned=false; Result->TryGetBoolField(TEXT("all_samples_captured"),Complete); Result->TryGetBoolField(TEXT("requested_ages_verified"),Aligned);
	Unknown |= !Complete || !Aligned;
	Result->SetStringField(TEXT("threshold_status"),Failed?TEXT("failed"):Unknown?TEXT("unknown"):TEXT("passed"));
	Result->SetObjectField(TEXT("threshold_contract"),Thresholds); Result->SetArrayField(TEXT("threshold_checks"),Checks);
}

namespace
{
struct FAuditJob
{
	FGuid Id; FString State; double QueuedAt = 0; int32 Callbacks = 0;
	TSharedPtr<FJsonObject> Input, Result;
	FTSTicker::FDelegateHandle Ticker; FDelegateHandle ExitHook;
	bool InsideCallback = false, ShutdownRequested = false;
};
FAuditJob Job;
struct FRetainedAuditJob { FString State; TSharedPtr<FJsonObject> Result; };
TMap<FGuid, FRetainedAuditJob> RetainedJobs;
const FGuid AuditSessionId = FGuid::NewGuid(); // Process-local; never shared across Editor/server processes.
constexpr int32 MaxRetainedJobs = 32;
bool RunAuditTicker(float)
{
	Job.InsideCallback = true;
	const bool Unsafe = !IsInGameThread() || FTaskGraphInterface::Get().IsThreadProcessingTasks(ENamedThreads::GameThread);
	++Job.Callbacks;
	if (Unsafe && !Job.ShutdownRequested && Job.Callbacks <= 60 && FPlatformTime::Seconds() - Job.QueuedAt <= 30)
	{
		Job.InsideCallback = false; return true;
	}
	if (Job.ShutdownRequested || Unsafe || FPlatformTime::Seconds() - Job.QueuedAt > 30)
	{
		AuditError(Job.Result, Job.ShutdownRequested ? TEXT("AUDIT_CANCELLED") : TEXT("AUDIT_QUEUE_DEADLINE")); Job.State = TEXT("failed");
	}
	else
	{
		const TSharedPtr<FJsonObject>* Motion=nullptr;bool Contact=false;
		if(Job.Input->TryGetObjectField(TEXT("motion_trace"),Motion))(*Motion)->TryGetBoolField(TEXT("native_collision_events"),Contact);
		if(Contact)
		{
			if(Job.State==TEXT("queued"))
			{
				if(VFXForgeNiagaraSimulationAudit::StartContactTrace(Job.Input,Job.Result)){Job.State=TEXT("running");Job.InsideCallback=false;return true;}
				Job.State=TEXT("failed");
			}
			else if(VFXForgeNiagaraSimulationAudit::TickContactTrace(Job.Result)){Job.InsideCallback=false;return true;}
			else Job.State=Job.Result.IsValid()&&Job.Result->GetBoolField(TEXT("success"))?TEXT("finished"):TEXT("failed");
		}
		else
		{
			Job.State = TEXT("running");
			const bool Produced = RunSimulationAudit(Job.Input, Job.Result, false);
			Job.State = Produced ? TEXT("finished") : TEXT("failed");
		}
	}
	VFXForgeNiagaraSimulationAudit::CancelContactTrace();
	Job.Input.Reset(); Job.Ticker.Reset(); Job.InsideCallback = false;
	if (Job.ShutdownRequested && Job.ExitHook.IsValid()) { FCoreDelegates::OnEnginePreExit.Remove(Job.ExitHook); Job.ExitHook.Reset(); }
	return false;
}
void JobReceipt(TSharedPtr<FJsonObject>& Result, const FGuid& Id, const FString& State, const TSharedPtr<FJsonObject>& Payload)
{
	Result = MakeShared<FJsonObject>(); Result->SetBoolField(TEXT("success"), true); Result->SetStringField(TEXT("job_id"), Id.ToString(EGuidFormats::DigitsWithHyphens));
	Result->SetStringField(TEXT("state"), State); Result->SetBoolField(TEXT("saved"), false);
	Result->SetStringField(TEXT("audit_session_id"), AuditSessionId.ToString(EGuidFormats::Digits));
	Result->SetNumberField(TEXT("retained_job_capacity"), MaxRetainedJobs);
	Result->SetStringField(TEXT("retention"), TEXT("Completed jobs retained for this Editor process; no silent eviction. New jobs refuse when capacity is full."));
	if (Payload.IsValid()) Result->SetObjectField(TEXT("result"), Payload);
}
}

bool VFXForgeNiagaraSimulationAudit::Audit(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result)
{
	return RunSimulationAudit(Input, Result, false);
}
bool VFXForgeNiagaraSimulationAudit::Begin(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result)
{
	if (!IsInGameThread()) return AuditError(Result, TEXT("GAME_THREAD_REQUIRED"));
	if (Job.State == TEXT("queued") || Job.State == TEXT("running"))
	{
		AuditError(Result, TEXT("AUDIT_JOB_BUSY"));
		Result->SetStringField(TEXT("active_job_id"), Job.Id.ToString(EGuidFormats::DigitsWithHyphens));
		Result->SetStringField(TEXT("active_state"), Job.State);
		return false;
	}
	if (RetainedJobs.Num() >= MaxRetainedJobs) return AuditError(Result, TEXT("AUDIT_JOB_CAPACITY_FULL"));
	TSharedPtr<FJsonObject> Normalized;
	if (!RunSimulationAudit(Input, Normalized, true)) { Result = Normalized; return false; }
	if (Job.Id.IsValid()) RetainedJobs.Add(Job.Id, { Job.State, Job.Result });
	Job.Id = FGuid::NewGuid(); Job.State = TEXT("queued"); Job.Input = Normalized; Job.Result.Reset();
	Job.QueuedAt = FPlatformTime::Seconds(); Job.Callbacks = 0; Job.ShutdownRequested = false;
	if (!Job.ExitHook.IsValid()) Job.ExitHook = FCoreDelegates::OnEnginePreExit.AddStatic(&ShutdownJobs);
	Job.Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&RunAuditTicker));
	JobReceipt(Result, Job.Id, Job.State, Job.Result); return true;
}
bool VFXForgeNiagaraSimulationAudit::Poll(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result)
{
	if (!IsInGameThread()) return AuditError(Result, TEXT("GAME_THREAD_REQUIRED"));
	FString Id; FGuid Parsed;
	if (!Input.IsValid() || Input->Values.Num() != 1 || !Input->HasTypedField<EJson::String>(TEXT("job_id")) || !Input->TryGetStringField(TEXT("job_id"), Id) || !FGuid::Parse(Id, Parsed)) return AuditError(Result, TEXT("INVALID_ARGUMENT"));
	if (!Parsed.IsValid()) return AuditError(Result, TEXT("AUDIT_JOB_NOT_FOUND"));
	if (Parsed == Job.Id) { JobReceipt(Result, Job.Id, Job.State, Job.Result); return true; }
	if (const auto* Retained = RetainedJobs.Find(Parsed)) { JobReceipt(Result, Parsed, Retained->State, Retained->Result); return true; }
	AuditError(Result, TEXT("AUDIT_JOB_NOT_FOUND"));
	Result->SetStringField(TEXT("audit_session_id"), AuditSessionId.ToString(EGuidFormats::Digits));
	Result->SetStringField(TEXT("reason"), TEXT("Unknown job in this Editor process; jobs from another session/restart are not accepted."));
	return false;
}
void VFXForgeNiagaraSimulationAudit::ShutdownJobs()
{
	if (Job.InsideCallback) { Job.ShutdownRequested = true; return; }
	CancelContactTrace();
	if (Job.Ticker.IsValid()) { FTSTicker::GetCoreTicker().RemoveTicker(Job.Ticker); Job.Ticker.Reset(); }
	if (Job.State == TEXT("queued") || Job.State==TEXT("running")) { Job.State = TEXT("failed"); AuditError(Job.Result, TEXT("AUDIT_CANCELLED")); }
	Job.Input.Reset();
	if (Job.ExitHook.IsValid()) { FCoreDelegates::OnEnginePreExit.Remove(Job.ExitHook); Job.ExitHook.Reset(); }
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeRetainedAuditTest, "VFXForge.Observation.JobRetention", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeRetainedAuditTest::RunTest(const FString& Parameters)
{
    if (Job.State == TEXT("queued") || Job.State == TEXT("running")) { AddError(TEXT("Fixture must not replace a live job")); return false; }
    const FAuditJob Previous = Job;
    const auto PreviousRetained = RetainedJobs;
    RetainedJobs.Empty();
    const FGuid First = FGuid::NewGuid(), Second = FGuid::NewGuid();
    auto Payload = MakeShared<FJsonObject>(); Payload->SetNumberField(TEXT("fixture_marker"), 42);
    RetainedJobs.Add(First, { TEXT("finished"), Payload });
    Job.Id = Second; Job.State = TEXT("queued");
    auto Query = MakeShared<FJsonObject>(); Query->SetStringField(TEXT("job_id"), First.ToString());
    TSharedPtr<FJsonObject> Result;
    TestTrue(TEXT("Previous result remains queryable while another job is queued"), VFXForgeNiagaraSimulationAudit::Poll(Query, Result));
    TestEqual(TEXT("Previous payload retained exactly"), Result->GetObjectField(TEXT("result"))->GetNumberField(TEXT("fixture_marker")), 42.0);
    TestFalse(TEXT("Busy is explicit, does not overwrite a running slot"), VFXForgeNiagaraSimulationAudit::Begin(MakeShared<FJsonObject>(), Result));
    TestEqual(TEXT("Busy code retained"), Result->GetStringField(TEXT("error_code")), FString(TEXT("AUDIT_JOB_BUSY")));
    Query->SetStringField(TEXT("job_id"), FGuid::NewGuid().ToString());
    TestFalse(TEXT("Foreign/unknown job refused"), VFXForgeNiagaraSimulationAudit::Poll(Query, Result));
    TestTrue(TEXT("Unknown ID reports process session"), Result->HasField(TEXT("audit_session_id")));
    Job.State = TEXT("finished");
    for (int32 Index = RetainedJobs.Num(); Index < MaxRetainedJobs; ++Index) RetainedJobs.Add(FGuid::NewGuid(), { TEXT("finished"), Payload });
    TestFalse(TEXT("Full retention capacity refuses rather than evicts"), VFXForgeNiagaraSimulationAudit::Begin(MakeShared<FJsonObject>(), Result));
    TestEqual(TEXT("Capacity error explicit"), Result->GetStringField(TEXT("error_code")), FString(TEXT("AUDIT_JOB_CAPACITY_FULL")));
    TestTrue(TEXT("First result still retained when full"), RetainedJobs.Contains(First));
    Job = Previous; RetainedJobs = PreviousRetained;
    return true;
}
#endif
