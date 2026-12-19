// Included after the review toolset's native capture implementation and private state.
namespace
{
FVector SweepOffset(const FString& View)
{
	return VFXForgeReviewSweep::ViewDirection(View);
}
bool SweepRows(const TArray<TSharedPtr<FJsonValue>>& Sequences, int32 Count, const FString& Prefix,
	TArray<VFXForgeReviewSweep::FRow>& Rows, FString& Error)
{
	for (int32 I = 0; I < Count; ++I)
	{
		const auto Sequence = Sequences[I]->AsObject();
		VFXForgeReviewSweep::FRow Row; Row.Label = Prefix + Sequence->GetStringField(TEXT("camera_view"));
		for (const auto& Value : Sequence->GetArrayField(TEXT("frames")))
		{
			const auto Frame = Value->AsObject(); const FString Path = Frame->GetStringField(TEXT("file_path"));
			FString Hash; VFXForgeSourceArt::FFailure Failure;
			if (!VFXForgeSourceArt::HashFile(Path, Hash, Failure) || Hash.ToLower() != Frame->GetStringField(TEXT("png_sha256")))
			{ Error = TEXT("Retained frame is missing or its hash changed (possibly cleaned cache)."); return false; }
			Row.Images.Add(Path);
		}
		Rows.Add(MoveTemp(Row));
	}
	return true;
}
}

bool FVFXForgeVFXReviewToolset::StartReviewSweep(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureReviewContext(OutResult)) return false;
	if (VFXForgeReviewSweep::IsRunning() || !State->Sessions.IsEmpty())
	{ OutResult = ReviewError(TEXT("REVIEW_BUSY"), TEXT("Finish the active review session/sweep before starting another.")); return false; }
	if (State->ReviewSweeps.Num() >= 8)
	{ OutResult = ReviewError(TEXT("REVIEW_JOB_CAPACITY"), TEXT("Eight retained sweep jobs per editor session; restart editor after retaining needed evidence.")); return false; }
	FString AssetPath, WorldPackage;
	if (!RequiredString(Input, TEXT("asset_path"), AssetPath, OutResult) || !RequiredString(Input, TEXT("expected_world_package"), WorldPackage, OutResult)) return false;
	UWorld* World = GEditor->GetEditorWorldContext().World();
	if (World->GetOutermost()->GetName() != WorldPackage)
	{ OutResult = ReviewError(TEXT("WORLD_MISMATCH"), TEXT("The current editor world does not match expected_world_package.")); return false; }
	VFXForgeReviewSweep::FPlan Plan; FString Error;
	if (!VFXForgeReviewSweep::Parse(Input, Plan, Error)) { OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), Error); return false; }
	FString CaptureName = TEXT("ReviewSweep"), BaselineId, ComponentPath;
	Input->TryGetStringField(TEXT("capture_name"), CaptureName); Input->TryGetStringField(TEXT("baseline_job_id"), BaselineId); Input->TryGetStringField(TEXT("component_path"), ComponentPath);
	if (!VFXForgeCaptureNaming::ValidName(CaptureName) || CaptureName.Len() > 48)
	{ OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("capture_name must be a descriptive filesystem name of at most 48 characters.")); return false; }
	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *AssetPath);
	if (!System) { OutResult = ReviewError(TEXT("ASSET_NOT_FOUND"), TEXT("asset_path is not a Niagara System.")); return false; }
	TSharedPtr<FJsonObject> StackGate;
	if (!VFXForgeReviewGate::Check(System->GetPathName(), StackGate)) { OutResult=StackGate; return false; }
	TSharedPtr<FState::FReviewSweep> Baseline;
	if (!BaselineId.IsEmpty())
	{
		Baseline = State->ReviewSweeps.FindRef(BaselineId);
		if (!Baseline || Baseline->Report->GetStringField(TEXT("status")) != TEXT("completed") || Baseline->SystemPath != System->GetPathName() || Baseline->WorldPackage != WorldPackage)
		{ OutResult = ReviewError(TEXT("BASELINE_UNAVAILABLE"), TEXT("Baseline must be a completed same-session job for this asset and world.")); return false; }
		const auto& B = Baseline->Plan;
		if ((Input->HasField(TEXT("sample_times_seconds")) || Input->HasField(TEXT("focus_time_seconds"))) && Plan.Times != B.Times
			|| Input->HasField(TEXT("camera_views")) && Plan.Views != B.Views
			|| Input->HasField(TEXT("simulation_step_seconds")) && Plan.Step != B.Step
			|| Input->HasField(TEXT("manual_exposure_ev100")) && Plan.EV100 != B.EV100
			|| Input->HasField(TEXT("horizontal_fov_degrees")) && Plan.Fov != B.Fov
			|| Input->HasField(TEXT("camera_yaw_offset_degrees")) && Plan.Yaw != B.Yaw
			|| Input->HasField(TEXT("framing_scale")) && Plan.Framing != B.Framing
			|| Input->HasField(TEXT("random_seed_offset")) && Plan.Seed != B.Seed)
		{ OutResult = ReviewError(TEXT("BASELINE_CONTROLS_MISMATCH"), TEXT("A/B must reuse the baseline time, camera, exposure, integration and seed controls. Omit conflicting controls.")); return false; }
		Plan.Times = B.Times; Plan.Views = B.Views; Plan.Step = B.Step; Plan.EV100 = B.EV100; Plan.Fov = B.Fov; Plan.Seed = B.Seed;
		Plan.Yaw = B.Yaw; Plan.Framing = B.Framing;
		TArray<VFXForgeReviewSweep::FRow> Verified;
		if (!SweepRows(Baseline->Sequences, B.Views.Num(), TEXT("A "), Verified, Error))
		{ OutResult = ReviewError(TEXT("BASELINE_ARTIFACT_CHANGED"), Error); return false; }
	}
	double EstimatedSteps = 0; for (double Age : Plan.Times) EstimatedSteps += FMath::CeilToDouble(Age / Plan.Step);
	if (EstimatedSteps * 3 * (Plan.Views.Num() + (Plan.Repeat ? 1 : 0)) > 24000)
	{ OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("Inherited baseline controls exceed the requested sweep work budget.")); return false; }
	UNiagaraComponent* Source = ComponentPath.IsEmpty() ? nullptr : FindObject<UNiagaraComponent>(nullptr, *ComponentPath);
	if (!ComponentPath.IsEmpty() && (!Source || Source->GetWorld() != World || Source->GetAsset() != System || Input->HasField(TEXT("transform"))))
	{ OutResult = ReviewError(TEXT("COMPONENT_MISMATCH"), TEXT("component_path must match asset/world and cannot combine with transform.")); return false; }
	TArray<TSharedPtr<FJsonValue>> SeedEvidence;
	const bool SeedLocked = VFXForgeCaptureLocks::ValidateSeeds(*System, FString(), SeedEvidence, Error);
	if (Plan.RequireSeed && !SeedLocked) { OutResult = ReviewError(TEXT("SEED_LOCK_UNSUPPORTED"), Error); return false; }
	FString Revision; TSharedPtr<FJsonObject> Diagnostics;
	if (!VFXForgeNiagaraStackAudit::CaptureSourceRevision(*System, Revision, nullptr, &Diagnostics))
	{ OutResult = ReviewError(TEXT("SOURCE_REVISION_UNAVAILABLE"), TEXT("Cannot fingerprint review source.")); return false; }
	auto Reservation=MakeShared<VFXForgeCaptureNaming::FReservation>();
	FString EffectName=System->GetName();EffectName.RemoveFromStart(TEXT("NS_"));
	if(!Reservation->Acquire(FPaths::ProjectSavedDir()/TEXT("Forge/Effects"),EffectName,CaptureName)){OutResult=ReviewError(TEXT("CAPTURE_ALLOCATION_FAILED"),Reservation->Error);return false;}
	Reservation->SetViews(Plan.Views);
	auto BeginInput = MakeShared<FJsonObject>(); BeginInput->SetStringField(TEXT("system_path"), AssetPath); BeginInput->SetStringField(TEXT("placement_mode"), TEXT("world"));
	if (Input->HasField(TEXT("transform"))) BeginInput->SetObjectField(TEXT("transform"), Input->GetObjectField(TEXT("transform")));
	TSharedPtr<FJsonObject> Begin;
	if (!BeginSession(BeginInput, Begin)) { OutResult = Begin; return false; }
	auto Job = MakeShared<FState::FReviewSweep>(); Job->Id = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	Job->SessionId = Begin->GetStringField(TEXT("review_session_id")); Job->Plan = Plan; Job->Baseline = Baseline ? Baseline->Report : nullptr;
	Job->CaptureName = CaptureName; Job->SourceRevision = Revision; Job->WorldPackage = WorldPackage; Job->SystemPath = System->GetPathName();
	Job->Reservation=Reservation;Job->Directory=Reservation->Directory;
	Job->SeedLocked = SeedLocked; Job->Deadline = FPlatformTime::Seconds() + 300;
	auto& Session = State->Sessions.FindChecked(Job->SessionId); UNiagaraComponent* Component = Session.Component.Get();
	if (Source)
	{
		Session.Actor->SetActorTransform(Source->GetComponentTransform());
		Source->GetOverrideParameters().CopyParametersTo(Component->GetOverrideParameters(), false, FNiagaraParameterStore::EDataInterfaceCopyMethod::Value);
		Component->SetRandomSeedOffset(Source->GetRandomSeedOffset()); Component->ReinitializeSystem();
		Job->OriginalComponent = Source; Job->OriginalVisible = Source->IsVisible(); Source->SetVisibility(false);
	}
	Job->Report = MakeShared<FJsonObject>();
	Job->Report->SetStringField(TEXT("job_id"), Job->Id); Job->Report->SetStringField(TEXT("status"), TEXT("running"));
	Job->Report->SetNumberField(TEXT("completed_batches"), 0); Job->Report->SetNumberField(TEXT("total_batches"), Plan.Views.Num() + (Plan.Repeat ? 1 : 0));
	Job->Report->SetStringField(TEXT("system_path"), Job->SystemPath); Job->Report->SetStringField(TEXT("project_dir"), FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()));
	Job->Report->SetStringField(TEXT("world_package"), WorldPackage); Job->Report->SetStringField(TEXT("component_path"), ComponentPath);
	Job->Report->SetStringField(TEXT("parameter_context"), Source ? TEXT("component_override_copy") : TEXT("asset_defaults"));
	Job->Report->SetStringField(TEXT("source_revision"), Revision); Job->Report->SetStringField(TEXT("engine_version"), FEngineVersion::Current().ToString());
	Job->Report->SetStringField(TEXT("component_transform"), Component->GetComponentTransform().ToString());
	Job->Report->SetBoolField(TEXT("seed_lock_supported"), SeedLocked); Job->Report->SetArrayField(TEXT("seed_emitter_evidence"), SeedEvidence);
	if (!SeedLocked) Job->Report->SetStringField(TEXT("seed_lock_warning"), Error);
	Job->Report->SetBoolField(TEXT("external_data_state_verified"), false);
	for(const auto& Pair:StackGate->Values)Job->Report->SetField(Pair.Key,Pair.Value);
	TArray<TSharedPtr<FJsonValue>> ViewSet;for(const auto& View:Plan.Views)ViewSet.Add(MakeShared<FJsonValueString>(View));
	Job->Report->SetArrayField(TEXT("view_set"),ViewSet);Job->Report->SetStringField(TEXT("view_coverage"),Plan.Views.Num()>1?TEXT("multi_view"):TEXT("single_view"));
	TArray<TSharedPtr<FJsonValue>> Parameters;
	for (const auto& Stored : System->GetExposedParameters().ReadParameterVariables())
	{
		const FString Type = PreviewTypeName(Stored.GetType()); if (Type.IsEmpty()) continue;
		FNiagaraVariableBase Variable(Stored.GetType(), Stored.GetName()); FNiagaraUserRedirectionParameterStore::MakeUserVariable(Variable);
		FPreviewParameterValue Value; FString ParameterError;
		if (ReadPreviewComponentValue(*Component, Variable, Type, Value, ParameterError)) Parameters.Add(MakeShared<FJsonValueObject>(PreviewParameterJson(Value)));
	}
	Job->Report->SetArrayField(TEXT("resolved_user_parameters"), Parameters);
	Job->Report->SetStringField(TEXT("parameter_snapshot_scope"), TEXT("Supported scalar/vector/color values. Data interfaces were copied but external object/world state is not frozen or certified."));
	if (Baseline)
	{
		if (Baseline->Report->GetStringField(TEXT("component_transform")) != Component->GetComponentTransform().ToString())
		{
			if (Source) Source->SetVisibility(Job->OriginalVisible);
			DestroySession(Session); State->Sessions.Remove(Job->SessionId);
			OutResult = ReviewError(TEXT("BASELINE_PLACEMENT_MISMATCH"), TEXT("A/B component world transform differs from baseline.")); return false;
		}
		Job->Focus = Baseline->Focus; Job->Distance = Baseline->Distance; Job->CameraLocked = true;
		Job->Report->SetStringField(TEXT("baseline_job_id"), BaselineId);
	}
	State->ReviewSweeps.Add(Job->Id, Job); State->ActiveSweep = Job->Id; VFXForgeReviewSweep::SetRunning(true);
	State->SweepTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FVFXForgeVFXReviewToolset::TickReviewSweep), 0.1f);
	OutResult = MakeShared<FJsonObject>(); OutResult->SetBoolField(TEXT("success"), true); OutResult->SetStringField(TEXT("job_id"), Job->Id);
	OutResult->SetStringField(TEXT("status"), TEXT("running")); OutResult->SetStringField(TEXT("next_tool"), TEXT("poll_vfx_review_sweep"));
	return true;
}

void FVFXForgeVFXReviewToolset::FinishReviewSweep(const FString& Status, const TSharedPtr<FJsonObject>& Failure) const
{
	auto Job = State->ReviewSweeps.FindRef(State->ActiveSweep); if (!Job) return;
	if (auto* Source = Job->OriginalComponent.Get()) Source->SetVisibility(Job->OriginalVisible);
	const bool SourceRestored = Job->Report->GetStringField(TEXT("component_path")).IsEmpty()
		|| (Job->OriginalComponent.IsValid() && Job->OriginalComponent->IsVisible() == Job->OriginalVisible);
	bool ViewportRestored = false;
	if (auto* Session = State->Sessions.Find(Job->SessionId)) ViewportRestored = Session->bViewportCaptured && IsLiveLevelViewportClient(Session->ViewportClient);
	if (auto* Session = State->Sessions.Find(Job->SessionId)) { DestroySession(*Session); State->Sessions.Remove(Job->SessionId); }
	Job->Report->SetStringField(TEXT("status"), Status); Job->Report->SetBoolField(TEXT("success"), Status == TEXT("completed"));
	Job->Report->SetBoolField(TEXT("state_restored"), SourceRestored && ViewportRestored); Job->Report->SetStringField(TEXT("effect_visibility"), TEXT("unknown"));
	Job->Report->SetArrayField(TEXT("sequences"), Job->Sequences);
	if (Failure) Job->Report->SetObjectField(TEXT("failure"), Failure);
	if (!Job->Directory.IsEmpty())
	{
		const FString Manifest = Job->Directory / TEXT("sweep_manifest.json");
		Job->Report->SetStringField(TEXT("manifest_path"), Manifest);
		if (WriteJson(Manifest, Job->Report.ToSharedRef()).IsEmpty())
		{ Job->Report->SetStringField(TEXT("status"), TEXT("failed")); Job->Report->SetBoolField(TEXT("success"), false); Job->Report->SetStringField(TEXT("manifest_error"), TEXT("Could not persist sweep manifest.")); }
		if(WriteJson(Job->Directory/TEXT("capture.json"),Job->Report.ToSharedRef()).IsEmpty()||!Job->Reservation->Finish(Job->Report->GetStringField(TEXT("status")),TEXT("capture.json")))
		{Job->Report->SetBoolField(TEXT("success"),false);Job->Report->SetStringField(TEXT("manifest_error"),TEXT("Group capture/index persistence failed."));}
		Job->Reservation.Reset();
	}
	State->ActiveSweep.Reset(); VFXForgeReviewSweep::SetRunning(false);
}

bool FVFXForgeVFXReviewToolset::TickReviewSweep(float) const
{
	auto Job = State->ReviewSweeps.FindRef(State->ActiveSweep); if (!Job) return false;
	auto* Session = State->Sessions.Find(Job->SessionId);
	TSharedPtr<FJsonObject> Error;
	if (FPlatformTime::Seconds() > Job->Deadline || !EnsureReviewContext(Error) || !Session || !Session->World.IsValid() || !Session->Component.IsValid() || !Session->System.IsValid()
		|| GEditor->GetEditorWorldContext().World() != Session->World.Get())
	{ FinishReviewSweep(TEXT("failed"), Error ? Error : ReviewError(TEXT("REVIEW_CONTEXT_LOST"), TEXT("Review expired or world/component changed."))); return false; }
	if (FSlateApplication::IsInitialized() && FSlateApplication::Get().GetActiveModalWindow().IsValid()) return true;
	FString Revision;
	if (!VFXForgeNiagaraStackAudit::CaptureSourceRevision(*Session->System.Get(), Revision) || Revision != Job->SourceRevision)
	{ FinishReviewSweep(TEXT("failed"), ReviewError(TEXT("SOURCE_CHANGED"), TEXT("Source changed during review; partial images are retained without acceptance."))); return false; }
	const int32 ViewCount = Job->Plan.Views.Num(), Total = ViewCount + (Job->Plan.Repeat ? 1 : 0);
	if (Job->Index < Total)
	{
		const FString View = Job->Plan.Views[Job->Index < ViewCount ? Job->Index : 0];
		auto Request = MakeShared<FJsonObject>(); Request->SetStringField(TEXT("review_session_id"), Job->SessionId);
		TArray<TSharedPtr<FJsonValue>> Times; for (double Age : Job->Plan.Times) Times.Add(MakeShared<FJsonValueNumber>(Age));
		Request->SetArrayField(TEXT("sample_times_seconds"), Times); Request->SetStringField(TEXT("camera_view"), View);
		Request->SetStringField(TEXT("_view_directory"),Job->Directory/(Job->Index<ViewCount?View:TEXT("repeat")));
		Request->SetStringField(TEXT("capture_name"), Job->CaptureName + TEXT("_") + (Job->Index < ViewCount ? View : TEXT("Repeat")));
		Request->SetNumberField(TEXT("manual_exposure_ev100"), Job->Plan.EV100); Request->SetNumberField(TEXT("simulation_step_seconds"), Job->Plan.Step);
		Request->SetNumberField(TEXT("horizontal_fov_degrees"), Job->Plan.Fov); Request->SetBoolField(TEXT("sample_cpu_particles"), true);
		Request->SetNumberField(TEXT("camera_yaw_offset_degrees"), Job->Plan.Yaw);Request->SetNumberField(TEXT("framing_scale"),Job->Plan.Framing);
		if (Job->SeedLocked) Request->SetNumberField(TEXT("random_seed_offset"), Job->Plan.Seed);
		if (Job->CameraLocked)
		{
			Request->SetObjectField(TEXT("camera_location"), VectorJson(Job->Focus + SweepOffset(View).RotateAngleAxis(Job->Plan.Yaw, FVector::UpVector) * Job->Distance));
			Request->SetObjectField(TEXT("look_at_location"), VectorJson(Job->Focus));
		}
		TSharedPtr<FJsonObject> Sequence;
		if (!CaptureSequence(Request, Sequence))
		{
			FString Code; if (Sequence) Sequence->TryGetStringField(TEXT("error_code"), Code);
			if (Code == TEXT("RENDER_WARMUP_REQUIRED") && Job->WarmupRetries++ == 0) return true;
			FinishReviewSweep(TEXT("failed"), Sequence); return false;
		}
		Job->WarmupRetries = 0;
		for (const auto& Frame : Sequence->GetArrayField(TEXT("frames")))
			if (!Frame->AsObject()->GetBoolField(TEXT("seek_age_within_step")) && !Frame->AsObject()->GetBoolField(TEXT("system_completed_before_sample")))
			{ FinishReviewSweep(TEXT("failed"), ReviewError(TEXT("SEEK_AGE_UNVERIFIED"), TEXT("Observed native system age did not reach the requested sample. Retained sequence is not accepted as the requested time."))); return false; }
		if (!Job->CameraLocked)
		{
			FVector Camera; if (!ReadRequiredVector(Sequence, TEXT("camera_location"), Camera, Error) || !ReadRequiredVector(Sequence, TEXT("look_at_location"), Job->Focus, Error))
			{ FinishReviewSweep(TEXT("failed"), Error); return false; }
			Job->Distance = FVector::Distance(Camera, Job->Focus); Job->CameraLocked = true;
		}
		if (Job->Directory.IsEmpty()) Job->Directory = FPaths::GetPath(Sequence->GetStringField(TEXT("report_path")));
		Job->Sequences.Add(MakeShared<FJsonValueObject>(Sequence)); ++Job->Index;
		Job->Report->SetNumberField(TEXT("completed_batches"), Job->Index); Job->Report->SetNumberField(TEXT("total_batches"), Total);
		return true;
	}
	TArray<VFXForgeReviewSweep::FRow> Rows; FString Failure;
	if (!SweepRows(Job->Sequences, ViewCount, FString(), Rows, Failure) || !VFXForgeReviewSweep::ContactSheet(Rows, Job->Plan.Times, Job->Directory / TEXT("frame.png"), Failure))
	{ FinishReviewSweep(TEXT("failed"), ReviewError(TEXT("CONTACT_SHEET_FAILED"), Failure)); return false; }
	Job->Report->SetStringField(TEXT("capture_path"), FPaths::ConvertRelativePathToFull(Job->Directory / TEXT("frame.png")));
	FString Hash; VFXForgeSourceArt::FFailure HashFailure;
	if (!VFXForgeSourceArt::HashFile(Job->Directory / TEXT("frame.png"), Hash, HashFailure))
	{ FinishReviewSweep(TEXT("failed"), ReviewError(TEXT("CONTACT_HASH_FAILED"), HashFailure.Detail)); return false; }
	Job->Report->SetStringField(TEXT("image_sha256"), Hash.ToLower()); Job->Report->SetBoolField(TEXT("file_written"), true);
	TArray<TSharedPtr<FJsonValue>> RepeatMetrics; bool Exact = true;
	if (Job->Plan.Repeat)
	{
		const auto& First = Job->Sequences[0]->AsObject()->GetArrayField(TEXT("frames"));
		const auto& Repeat = Job->Sequences.Last()->AsObject()->GetArrayField(TEXT("frames"));
		for (int32 I = 0; I < First.Num(); ++I)
		{
			TSharedPtr<FJsonObject> Metric;
			if (!VFXForgeReviewSweep::Compare(First[I]->AsObject()->GetStringField(TEXT("file_path")), Repeat[I]->AsObject()->GetStringField(TEXT("file_path")), Metric, Failure))
			{ FinishReviewSweep(TEXT("failed"), ReviewError(TEXT("REPEAT_COMPARISON_FAILED"), Failure)); return false; }
			Metric->SetNumberField(TEXT("system_age_seconds"), Job->Plan.Times[I]); RepeatMetrics.Add(MakeShared<FJsonValueObject>(Metric)); Exact &= Metric->GetBoolField(TEXT("rgb_exact_match"));
		}
	}
	Job->Report->SetArrayField(TEXT("repeatability_samples"), RepeatMetrics);
	Job->Report->SetStringField(TEXT("repeatability_status"), !Job->Plan.Repeat ? TEXT("not_checked") : Exact ? TEXT("sampled_rgb_exact") : TEXT("sampled_rgb_differs"));
	Job->Report->SetBoolField(TEXT("global_determinism_verified"), false);
	if (Job->Baseline)
	{
		TArray<VFXForgeReviewSweep::FRow> ABRows; const auto& BaselineSequences = Job->Baseline->GetArrayField(TEXT("sequences"));
		if (!SweepRows(BaselineSequences, ViewCount, TEXT("A "), ABRows, Failure) || !SweepRows(Job->Sequences, ViewCount, TEXT("B "), ABRows, Failure)
			|| !VFXForgeReviewSweep::ContactSheet(ABRows, Job->Plan.Times, Job->Directory / TEXT("comparison.png"), Failure))
		{ FinishReviewSweep(TEXT("failed"), ReviewError(TEXT("BASELINE_ARTIFACT_CHANGED"), Failure)); return false; }
		TArray<TSharedPtr<FJsonValue>> Comparisons; bool Match = true;
		for (int32 V = 0; V < ViewCount; ++V) for (int32 T = 0; T < Job->Plan.Times.Num(); ++T)
		{
			auto A = BaselineSequences[V]->AsObject(), B = Job->Sequences[V]->AsObject();
			auto AC = MakeShared<FJsonObject>(*A), BC = MakeShared<FJsonObject>(*B);
			AC->SetNumberField(TEXT("selected_frame_age"), Job->Plan.Times[T]); BC->SetNumberField(TEXT("selected_frame_age"), Job->Plan.Times[T]);
			TSharedPtr<FJsonObject> Controls; const bool ControlsMatch = VFXForgeReviewCaptureContext::Match(AC, BC, Controls); Match &= ControlsMatch;
			TSharedPtr<FJsonObject> Metric;
			if (!VFXForgeReviewSweep::Compare(A->GetArrayField(TEXT("frames"))[T]->AsObject()->GetStringField(TEXT("file_path")), B->GetArrayField(TEXT("frames"))[T]->AsObject()->GetStringField(TEXT("file_path")), Metric, Failure))
			{ FinishReviewSweep(TEXT("failed"), ReviewError(TEXT("BASELINE_COMPARISON_FAILED"), Failure)); return false; }
			Metric->SetStringField(TEXT("camera_view"), Job->Plan.Views[V]); Metric->SetNumberField(TEXT("system_age_seconds"), Job->Plan.Times[T]); Metric->SetObjectField(TEXT("controls"), Controls);
			Comparisons.Add(MakeShared<FJsonValueObject>(Metric));
		}
		Job->Report->SetArrayField(TEXT("baseline_comparisons"), Comparisons); Job->Report->SetBoolField(TEXT("baseline_recorded_controls_match"), Match);
		Job->Report->SetStringField(TEXT("comparison_path"), FPaths::ConvertRelativePathToFull(Job->Directory / TEXT("comparison.png")));
	}
	Job->Report->SetStringField(TEXT("age_scope"), TEXT("System age since activation, not individual particle age or display timestamp. Images need visual review; sparse samples cannot certify acceleration, drag or collision."));
	FinishReviewSweep(TEXT("completed")); return false;
}

bool FVFXForgeVFXReviewToolset::PollReviewSweep(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	FString Id; if (!RequiredString(Input, TEXT("job_id"), Id, OutResult)) return false;
	auto Job = State->ReviewSweeps.FindRef(Id);
	if (!Job) { OutResult = ReviewError(TEXT("REVIEW_JOB_NOT_FOUND"), TEXT("Unknown sweep job in this editor session.")); return false; }
	OutResult = MakeShared<FJsonObject>(*Job->Report);
	// Keep CPU buffer details on disk; polling returns concise per-emitter counts.
	// This bounds MCP output for dense effects without discarding the source evidence.
	TArray<TSharedPtr<FJsonValue>> Summaries;
	for (const auto& Value : Job->Sequences)
	{
		auto Sequence = MakeShared<FJsonObject>(*Value->AsObject()); TArray<TSharedPtr<FJsonValue>> Frames;
		for (const auto& FrameValue : Sequence->GetArrayField(TEXT("frames")))
		{
			auto Frame = MakeShared<FJsonObject>(*FrameValue->AsObject()); TArray<TSharedPtr<FJsonValue>> Counts;
			const TArray<TSharedPtr<FJsonValue>>* Samples = nullptr;
			if (Frame->TryGetArrayField(TEXT("cpu_particle_samples"), Samples))
				for (const auto& Sample : *Samples)
				{ auto Count = MakeShared<FJsonObject>(); Count->SetStringField(TEXT("emitter_name"), Sample->AsObject()->GetStringField(TEXT("emitter_name")));Count->SetNumberField(TEXT("particle_count"),Sample->AsObject()->GetNumberField(TEXT("particle_count")));Counts.Add(MakeShared<FJsonValueObject>(Count)); }
			Frame->RemoveField(TEXT("cpu_particle_samples"));Frame->SetArrayField(TEXT("nonempty_cpu_emitter_counts"),Counts);Frames.Add(MakeShared<FJsonValueObject>(Frame));
		}
		Sequence->SetArrayField(TEXT("frames"),Frames);Summaries.Add(MakeShared<FJsonValueObject>(Sequence));
	}
	OutResult->SetArrayField(TEXT("sequences"),Summaries);
	bool ReturnImage = true;
	if (Input->HasField(TEXT("return_image")) && !Input->TryGetBoolField(TEXT("return_image"), ReturnImage))
	{ OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("return_image must be boolean.")); return false; }
	OutResult->SetBoolField(TEXT("return_image"), ReturnImage && Job->Report->GetStringField(TEXT("status")) == TEXT("completed"));
	OutResult->SetBoolField(TEXT("success"), true); // Poll succeeded; job outcome is separate.
	OutResult->SetBoolField(TEXT("job_succeeded"), Job->Report->GetStringField(TEXT("status")) == TEXT("completed"));
	return true;
}

bool FVFXForgeVFXReviewToolset::CancelReviewSweep(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	FString Id; if (!RequiredString(Input, TEXT("job_id"), Id, OutResult)) return false;
	if (!State->ReviewSweeps.Contains(Id)) { OutResult = ReviewError(TEXT("REVIEW_JOB_NOT_FOUND"), TEXT("Unknown sweep job in this editor session.")); return false; }
	if (State->ActiveSweep == Id) { FTSTicker::GetCoreTicker().RemoveTicker(State->SweepTicker); FinishReviewSweep(TEXT("cancelled")); }
	return PollReviewSweep(Input, OutResult);
}
