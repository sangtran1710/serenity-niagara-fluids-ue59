// Reuses the existing RAM-only authored sprite fixture; never edits artist assets.
class FReviewSweepRenderedCommand : public IAutomationLatentCommand
{
	TSharedRef<VFXForgeSpriteReviewCapture::FRunState> State;
	FString JobId, BaselineId;
	int32 Phase=0;
	double Deadline=FPlatformTime::Seconds()+180;
	AActor* SourceActor=nullptr;
	TWeakObjectPtr<UNiagaraComponent> Source;
public:
	explicit FReviewSweepRenderedCommand(TSharedRef<VFXForgeSpriteReviewCapture::FRunState> In):State(In){}
	void Cleanup()
	{
		State->Review.CleanupAll();
		if(SourceActor&&IsValid(SourceActor))SourceActor->GetWorld()->DestroyActor(SourceActor,true,true);
		const auto After=VFXForgeSpriteReviewCapture::FViewSnapshot::Capture();
		State->Test->TestTrue(TEXT("Viewport camera restored"),After.Location.Equals(State->OriginalView.Location,.001)&&After.Rotation.Equals(State->OriginalView.Rotation,.001)&&FMath::IsNearlyEqual(After.Fov,State->OriginalView.Fov));
		State->Test->TestEqual(TEXT("Viewport mode restored"),After.ViewMode,State->OriginalView.ViewMode);State->Effect.Release();
	}
	bool Update() override
	{
		using namespace VFXForgeSpriteReviewCapture;
		if(FPlatformTime::Seconds()>Deadline){State->Fail(TEXT("Review sweep rendered acceptance timed out."));Cleanup();return true;}
		TSharedPtr<FJsonObject> Result;
		auto Call=[&](const TCHAR* Tool,const TSharedRef<FJsonObject>& Input){return State->Call(ReviewTools,Tool,Input,Result);};
		if(Phase==0)
		{
			FActorSpawnParameters Params;Params.ObjectFlags=RF_Transient;UWorld* World=GEditor->GetEditorWorldContext().World();SourceActor=World->SpawnActor<AActor>(Params);
			auto* Component=NewObject<UNiagaraComponent>(SourceActor,NAME_None,RF_Transient);SourceActor->SetRootComponent(Component);SourceActor->AddInstanceComponent(Component);Component->SetAsset(State->Effect.System.Get());Component->RegisterComponent();Source=Component;
			Component->SetVariableInt(TEXT("User.ReviewCount"),2200);
			SourceActor->SetActorLocation(FVector(-3450,300,120));
			auto Bad=MakeShared<FJsonObject>();Bad->SetStringField(TEXT("asset_path"),State->Effect.ObjectPath);Bad->SetStringField(TEXT("expected_world_package"),TEXT("/WrongWorld"));
			State->Test->TestFalse(TEXT("Wrong world refused"),Call(TEXT("start_vfx_review_sweep"),Bad));
			Phase=1;
		}
		if(Phase==1||Phase==3)
		{
			auto Input=MakeShared<FJsonObject>();Input->SetStringField(TEXT("asset_path"),State->Effect.ObjectPath);Input->SetStringField(TEXT("expected_world_package"),GEditor->GetEditorWorldContext().World()->GetOutermost()->GetName());Input->SetStringField(TEXT("component_path"),Source->GetPathName());
			Input->SetBoolField(TEXT("require_seed_lock"),true);Input->SetStringField(TEXT("capture_name"),Phase==1?TEXT("Baseline"):TEXT("Candidate"));
			if(Phase==1){Input->SetArrayField(TEXT("sample_times_seconds"),{MakeShared<FJsonValueNumber>(.15),MakeShared<FJsonValueNumber>(.6),MakeShared<FJsonValueNumber>(1.45)});Input->SetArrayField(TEXT("camera_views"),{MakeShared<FJsonValueString>(TEXT("side")),MakeShared<FJsonValueString>(TEXT("combat")),MakeShared<FJsonValueString>(TEXT("top_down"))});}
			else{Input->SetStringField(TEXT("asset_path"),State->Effect.System->GetOutermost()->GetName());Input->SetStringField(TEXT("baseline_job_id"),BaselineId);Input->SetBoolField(TEXT("check_repeatability"),false);}
			if(!Call(TEXT("start_vfx_review_sweep"),Input)){State->Fail(ErrorText(Result));Cleanup();return true;}
			JobId=Result->GetStringField(TEXT("job_id"));State->Test->TestFalse(TEXT("Original component hidden during capture"),Source->IsVisible());
			auto Profile=MakeShared<FJsonObject>();Profile->SetStringField(TEXT("system_path"),State->Effect.ObjectPath);State->Test->TestFalse(TEXT("Other tools cannot interleave"),Call(TEXT("get_niagara_editor_context"),Profile));
			State->Test->TestEqual(TEXT("Busy state explicit"),Result->GetStringField(TEXT("error_code")),FString(TEXT("REVIEW_SWEEP_IN_PROGRESS")));
			++Phase;return false;
		}
		if(Phase==2||Phase==4)
		{
			auto Poll=MakeShared<FJsonObject>();Poll->SetStringField(TEXT("job_id"),JobId);Poll->SetBoolField(TEXT("return_image"),false);
			if(!Call(TEXT("poll_vfx_review_sweep"),Poll)){State->Fail(ErrorText(Result));Cleanup();return true;}
			if(Result->GetStringField(TEXT("status"))==TEXT("running"))return false;
			if(Result->GetStringField(TEXT("status"))!=TEXT("completed"))
			{
				FString Json;FJsonSerializer::Serialize(Result.ToSharedRef(),TJsonWriterFactory<>::Create(&Json));State->Fail(Json);Cleanup();return true;
			}
			State->Test->TestTrue(TEXT("Source visibility restored"),Source->IsVisible());State->Test->TestTrue(TEXT("Capture file present"),IFileManager::Get().FileExists(*Result->GetStringField(TEXT("capture_path"))));
			State->Test->TestTrue(TEXT("Restoration explicitly confirmed"),Result->GetBoolField(TEXT("state_restored")));
			State->Test->TestEqual(TEXT("Image visibility not falsely certified"),Result->GetStringField(TEXT("effect_visibility")),FString(TEXT("unknown")));
			bool FoundOverride=false;for(const auto& Value:Result->GetArrayField(TEXT("resolved_user_parameters"))){auto P=Value->AsObject();if(P->GetStringField(TEXT("name"))==TEXT("User.ReviewCount"))FoundOverride=P->GetNumberField(TEXT("value"))==2200;}
			State->Test->TestTrue(TEXT("Component override2200 captured instead of asset700"),FoundOverride);
			State->Test->TestEqual(TEXT("Asset default preserved"),State->Effect.System->GetExposedParameters().GetParameterValue<int32>(FNiagaraVariable(FNiagaraTypeDefinition::GetIntDef(),TEXT("User.ReviewCount"))),700);
			const auto& Sequences=Result->GetArrayField(TEXT("sequences"));State->Test->TestEqual(TEXT("Expected camera batches"),Sequences.Num(),Phase==2?4:3);
			const auto FirstFocus=Sequences[0]->AsObject()->GetObjectField(TEXT("look_at_location"));State->Test->TestTrue(TEXT("World-space emitter bounds translated away from world origin"),FMath::Abs(FirstFocus->GetNumberField(TEXT("x"))+3450)<500&&FMath::Abs(FirstFocus->GetNumberField(TEXT("y"))-300)<500);
			for(int32 I=0;I<3;++I){auto S=Sequences[I]->AsObject();auto Pos=S->GetObjectField(TEXT("camera_location")),Focus=S->GetObjectField(TEXT("look_at_location"));double Dz=Pos->GetNumberField(TEXT("z"))-Focus->GetNumberField(TEXT("z"));if(I==0)State->Test->TestTrue(TEXT("Side camera horizontal"),FMath::Abs(Dz)<.001);if(I==1){double Dx=Pos->GetNumberField(TEXT("x"))-Focus->GetNumberField(TEXT("x")),Dy=Pos->GetNumberField(TEXT("y"))-Focus->GetNumberField(TEXT("y"));State->Test->TestTrue(TEXT("Combat camera45 degree elevation"),FMath::Abs(Dz-FMath::Sqrt(Dx*Dx+Dy*Dy))<.001);}if(I==2)State->Test->TestTrue(TEXT("Top-down camera vertical"),FMath::Abs(Pos->GetNumberField(TEXT("x"))-Focus->GetNumberField(TEXT("x")))<.001&&Dz>0);}
			if(Phase==2){BaselineId=JobId;State->Test->TestEqual(TEXT("Repeat sampled every age"),Result->GetArrayField(TEXT("repeatability_samples")).Num(),3);Phase=3;return false;}
			State->Test->TestTrue(TEXT("Baseline camera/exposure/seed/time controls matched"),Result->GetBoolField(TEXT("baseline_recorded_controls_match")));State->Test->TestTrue(TEXT("A/B sheet exists"),IFileManager::Get().FileExists(*Result->GetStringField(TEXT("comparison_path"))));
			const FString Evidence=FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/ReviewSweep/02_RenderedEvidence");IFileManager::Get().MakeDirectory(*Evidence,true);
			FString Json;FJsonSerializer::Serialize(Result.ToSharedRef(),TJsonWriterFactory<>::Create(&Json));FFileHelper::SaveStringToFile(Json,*(Evidence/TEXT("Result.json")));
			IFileManager::Get().Copy(*(Evidence/TEXT("ContactSheet.png")),*Result->GetStringField(TEXT("capture_path")));IFileManager::Get().Copy(*(Evidence/TEXT("Comparison.png")),*Result->GetStringField(TEXT("comparison_path")));
			Phase=5;
		}
		if(Phase==5)
		{
			auto Input=MakeShared<FJsonObject>();Input->SetStringField(TEXT("asset_path"),State->Effect.ObjectPath);Input->SetStringField(TEXT("expected_world_package"),GEditor->GetEditorWorldContext().World()->GetOutermost()->GetName());Input->SetStringField(TEXT("component_path"),Source->GetPathName());
			if(!Call(TEXT("start_vfx_review_sweep"),Input)){State->Fail(ErrorText(Result));Cleanup();return true;}
			auto Cancel=MakeShared<FJsonObject>();Cancel->SetStringField(TEXT("job_id"),Result->GetStringField(TEXT("job_id")));State->Test->TestTrue(TEXT("Cancel accepted"),Call(TEXT("cancel_vfx_review_sweep"),Cancel));
			State->Test->TestEqual(TEXT("Cancellation explicit"),Result->GetStringField(TEXT("status")),FString(TEXT("cancelled")));State->Test->TestTrue(TEXT("Cancellation restores source visibility"),Source->IsVisible());
			Cleanup();return true;
		}
		return false;
	}
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReviewSweepRenderedTest,"VFXForge.ReviewSweep.RenderedLifecycleAndAB",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReviewSweepRenderedTest::RunTest(const FString&)
{
	using namespace VFXForgeSpriteReviewCapture;
	if(!FParse::Param(FCommandLine::Get(),TEXT("unattended"))||!IFileManager::Get().FileExists(*(FPaths::ProjectDir()/TEXT(".vfxforge-isolated-upgrade")))){AddError(TEXT("Requires the isolated unattended test host; no artist project used."));return false;}
	if(!GEditor||!FViewSnapshot::FindPerspectiveViewport()){AddError(TEXT("Full editor Perspective viewport required."));return false;}
	const auto State=MakeShared<FRunState>();State->Test=this;State->OriginalView=FViewSnapshot::Capture();State->Register();
	if(!State->Effect.Create(TEXT("NS_ReviewSweepFixture"),48)||!Author(*State,State->Effect)){State->Effect.Release();return false;}
	State->Effect.System->GetExposedParameters().SetParameterValue<int32>(700,FNiagaraVariable(FNiagaraTypeDefinition::GetIntDef(),TEXT("User.ReviewCount")),true);
	AddCommand(new FReviewSweepRenderedCommand(State));return true;
}
