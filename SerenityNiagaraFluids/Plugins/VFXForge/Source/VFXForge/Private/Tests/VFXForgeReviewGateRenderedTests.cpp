#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "VFXForgeVFXReviewToolset.h"
#include "VFXForgeToolRegistry.h"
#include "VFXForgeCaptureNaming.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraEmitter.h"
#include "NiagaraEditorUtilities.h"
#include "Editor.h"
#include "Engine/World.h"
#include "RHI.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Tests/AutomationCommon.h"

namespace
{
class FGateRenderedPoll : public IAutomationLatentCommand
{
public:
 FAutomationTestBase* Test;FVFXForgeToolRegistry Registry;FVFXForgeVFXReviewToolset Review;
 TStrongObjectPtr<UNiagaraSystem> System;FString Job;double Deadline=FPlatformTime::Seconds()+160;
 explicit FGateRenderedPoll(FAutomationTestBase* In):Test(In)
 {
  FVFXForgeKnowledgeGateValidator Gate;Gate.BindLambda([](const FString&,const FString&,const FString&,TSharedPtr<FJsonObject>&){return true;});Registry.SetKnowledgeGateValidator(Gate);Review.RegisterTools(Registry);
 }
 bool Update() override
 {
  if(FPlatformTime::Seconds()>Deadline){Test->AddError(TEXT("Rendered sweep timed out"));Review.CleanupAll();return true;}
  if(Job.IsEmpty())
  {
   auto* Package=CreatePackage(TEXT("/Game/BlueprintLab/Effects/ReviewGateRendered/NS_GateRendered"));
   System.Reset(NewObject<UNiagaraSystem>(Package,TEXT("NS_GateRendered"),RF_Public|RF_Standalone));UNiagaraSystemFactoryNew::InitializeSystem(System.Get(),true);
   auto* Source=LoadObject<UNiagaraEmitter>(nullptr,TEXT("/Niagara/DefaultAssets/Templates/Emitters/SingleLoopingParticle.SingleLoopingParticle"));if(!Source){Test->AddError(TEXT("Native template unavailable"));return true;}
   FNiagaraEditorUtilities::AddEmitterToSystem(*System.Get(),*Source,Source->GetExposedVersion().VersionGuid,true);
   for(auto& H:System->GetEmitterHandles())if(auto* D=H.GetInstance().GetEmitterData()){D->bDeterminism=true;D->RandomSeed=123;}
   System->RequestCompile(false);System->WaitForCompilationComplete(false,false);
   auto Input=MakeShared<FJsonObject>();Input->SetStringField(TEXT("asset_path"),System->GetPathName());Input->SetStringField(TEXT("expected_world_package"),GEditor->GetEditorWorldContext().World()->GetOutermost()->GetName());
   Input->SetStringField(TEXT("capture_name"),TEXT("ReviewGateMultiAngle"));Input->SetStringField(TEXT("analysis_id"),TEXT("native-owned-test-fixture"));Input->SetBoolField(TEXT("check_repeatability"),false);Input->SetBoolField(TEXT("require_seed_lock"),true);Input->SetNumberField(TEXT("random_seed_offset"),58);Input->SetNumberField(TEXT("manual_exposure_ev100"),0);
   Input->SetArrayField(TEXT("sample_times_seconds"),{MakeShared<FJsonValueNumber>(.05),MakeShared<FJsonValueNumber>(.15),MakeShared<FJsonValueNumber>(.35)});
   TSharedPtr<FJsonObject> Out;if(!Registry.ExecuteTool(TEXT("VFXReview"),TEXT("start_vfx_review_sweep"),Input,Out)){FString Msg;FJsonSerializer::Serialize(Out.ToSharedRef(),TJsonWriterFactory<>::Create(&Msg));Test->AddError(Msg);return true;}Job=Out->GetStringField(TEXT("job_id"));return false;
  }
  auto Input=MakeShared<FJsonObject>();Input->SetStringField(TEXT("job_id"),Job);TSharedPtr<FJsonObject> Out;
  if(!Registry.ExecuteTool(TEXT("VFXReview"),TEXT("poll_vfx_review_sweep"),Input,Out)){Test->AddError(TEXT("Cannot poll owned sweep"));return true;}
  FString Status;Out->TryGetStringField(TEXT("status"),Status);if(Status==TEXT("running"))return false;
  VFXForgeCaptureNaming::SaveJson(FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/ReviewGate/17_RenderedEvidence.json"),Out.ToSharedRef());
  Test->TestEqual(TEXT("Rendered sweep completed"),Status,FString(TEXT("completed")));
  if(Status==TEXT("completed"))
  {
   Test->TestTrue(TEXT("State restored"),Out->GetBoolField(TEXT("state_restored")));Test->TestEqual(TEXT("Three views"),Out->GetArrayField(TEXT("view_set")).Num(),3);
   const auto& Sequences=Out->GetArrayField(TEXT("sequences"));Test->TestEqual(TEXT("Three sequences"),Sequences.Num(),3);
   FString Parent;TArray<FVector> Cameras;
   for(const auto& V:Sequences)
   {
    const auto S=V->AsObject();Test->TestEqual(TEXT("Single-view evidence explicitly labelled"),S->GetStringField(TEXT("view_coverage")),FString(TEXT("single_view")));
    Test->TestTrue(TEXT("Stack inspection complete"),S->GetBoolField(TEXT("stack_inspection_complete")));Test->TestEqual(TEXT("Clean fixture has zero stack errors"),S->GetNumberField(TEXT("stack_errors")),0.0);
    Test->TestEqual(TEXT("Same seed offset"),S->GetNumberField(TEXT("random_seed_offset")),58.0);Test->TestEqual(TEXT("Same exposure"),S->GetNumberField(TEXT("exposure_ev100")),0.0);
    const FString Directory=FPaths::GetPath(S->GetStringField(TEXT("report_path"))),Group=FPaths::GetPath(Directory);if(Parent.IsEmpty())Parent=Group;Test->TestEqual(TEXT("Views share one capture folder"),Group,Parent);
    Test->TestTrue(TEXT("Per-view capture.json exists"),IFileManager::Get().FileExists(*(Directory/TEXT("capture.json"))));
    for(const auto& F:S->GetArrayField(TEXT("frames")))Test->TestTrue(TEXT("Real PNG retained"),IFileManager::Get().FileSize(*F->AsObject()->GetStringField(TEXT("file_path")))>0);
    const auto C=S->GetObjectField(TEXT("camera_location"));Cameras.Add(FVector(C->GetNumberField(TEXT("x")),C->GetNumberField(TEXT("y")),C->GetNumberField(TEXT("z"))));
   }
   if(Cameras.Num()==3)Test->TestTrue(TEXT("Distinct rendered camera positions"),!Cameras[0].Equals(Cameras[1])&&!Cameras[1].Equals(Cameras[2]));
  }
  Review.CleanupAll();System->GetOutermost()->SetDirtyFlag(false);return true;
 }
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReviewGateRenderedTest,"VFXForge.ReviewGate.RenderedMultiAngle",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReviewGateRenderedTest::RunTest(const FString&)
{
 if(GUsingNullRHI){AddWarning(TEXT("Real RHI capture unverified in NullRHI; run separate RenderOffscreen acceptance."));return true;}
 AddCommand(new FGateRenderedPoll(this));return true;
}
#endif
