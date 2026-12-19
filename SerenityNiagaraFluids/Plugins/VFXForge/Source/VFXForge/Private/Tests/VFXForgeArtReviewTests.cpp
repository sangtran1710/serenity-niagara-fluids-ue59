#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "VFXForgeArtReview.h"
#include "VFXForgeTextureArtifactReview.h"
#include "VFXForgeVFXReviewToolset.h"
#include "VFXForgeToolRegistry.h"
#include "VFXForgeCaptureNaming.h"
#include "VFXForgeNiagaraStackAudit.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "Misc/Base64.h"
#include "VFXForgeReviewReadiness.h"
namespace {
struct FArtFixture {
 TSharedPtr<FJsonObject> Input=MakeShared<FJsonObject>();
 TArray<TSharedPtr<FJsonObject>> Captures;
 FArtFixture(){
  TArray<TSharedPtr<FJsonValue>> Rows;
  for(const TCHAR* Id:{TEXT("shape"),TEXT("motion"),TEXT("timing"),TEXT("color"),TEXT("integration"),TEXT("reference_match"),TEXT("preservation")}){
   auto R=MakeShared<FJsonObject>();R->SetStringField(TEXT("id"),Id);R->SetStringField(TEXT("status"),TEXT("pass"));R->SetStringField(TEXT("expected"),TEXT("Agreed brief"));R->SetStringField(TEXT("observed"),TEXT("Inspected frame evidence"));
   auto E=MakeShared<FJsonObject>();E->SetNumberField(TEXT("capture_index"),0);E->SetNumberField(TEXT("frame_index"),1);auto E2=MakeShared<FJsonObject>();E2->SetNumberField(TEXT("capture_index"),0);E2->SetNumberField(TEXT("frame_index"),2);R->SetArrayField(TEXT("evidence"),{MakeShared<FJsonValueObject>(E),MakeShared<FJsonValueObject>(E2)});Rows.Add(MakeShared<FJsonValueObject>(R));}
  Input->SetArrayField(TEXT("criteria"),Rows);Input->SetNumberField(TEXT("repair_iteration"),0);
  for(const TCHAR* View:{TEXT("front"),TEXT("side"),TEXT("top_down")}){
   auto C=MakeShared<FJsonObject>();C->SetStringField(TEXT("source_revision"),TEXT("revision"));C->SetStringField(TEXT("system_path"),TEXT("/Game/Fixture"));C->SetStringField(TEXT("camera_view"),View);C->SetStringField(TEXT("camera_mode"),TEXT("bounds"));C->SetNumberField(TEXT("camera_yaw_offset_degrees"),0);
   auto Camera=MakeShared<FJsonObject>();Camera->SetNumberField(TEXT("x"),FString(View)==TEXT("side")?-100:0);Camera->SetNumberField(TEXT("y"),FString(View)==TEXT("front")?-100:0);Camera->SetNumberField(TEXT("z"),FString(View)==TEXT("top_down")?100:0);
   auto Focus=MakeShared<FJsonObject>();Focus->SetNumberField(TEXT("x"),0);Focus->SetNumberField(TEXT("y"),0);Focus->SetNumberField(TEXT("z"),0);
   C->SetObjectField(TEXT("camera_location"),Camera);C->SetObjectField(TEXT("look_at_location"),Focus);
   C->SetNumberField(TEXT("simulation_step_seconds"),1.0/60.0);
   C->SetBoolField(TEXT("continuous_simulation"),true);C->SetBoolField(TEXT("simulation_progress_verified"),true);C->SetBoolField(TEXT("exposure_fixed"),true);C->SetBoolField(TEXT("random_seed_offset_locked"),true);C->SetNumberField(TEXT("exposure_ev100"),0);C->SetNumberField(TEXT("random_seed_offset"),7);
   TArray<TSharedPtr<FJsonValue>> Frames;for(double Age:{0.0,.1,.2}){auto F=MakeShared<FJsonObject>();F->SetNumberField(TEXT("simulation_age"),Age);Frames.Add(MakeShared<FJsonValueObject>(F));}C->SetArrayField(TEXT("frames"),Frames);Captures.Add(C);}
 }
 TSharedPtr<FJsonObject> Row(){return Input->GetArrayField(TEXT("criteria"))[0]->AsObject();}
};}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTextureArtifactCoverageTest, "VFXForge.ArtReview.TextureArtifactCoverage", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTextureArtifactCoverageTest::RunTest(const FString&)
{
    FArtFixture Fixture;
    TSharedPtr<FJsonObject> Out;
    if (!TestTrue(TEXT("Existing review can still be recorded"), VFXForgeArtReview::Evaluate(Fixture.Input, Fixture.Captures, true, Out))) return false;
    TestFalse(TEXT("Missing texture review stays incomplete"), Out->GetBoolField(TEXT("texture_artifact_evidence_complete")));

    const auto Frame = [](int32 Capture, int32 Index)
    {
        auto Ref = MakeShared<FJsonObject>();
        Ref->SetNumberField(TEXT("capture_index"), Capture);
        Ref->SetNumberField(TEXT("frame_index"), Index);
        return MakeShared<FJsonValueObject>(Ref);
    };
    TArray<TSharedPtr<FJsonValue>> Rows;
    TSharedPtr<FJsonObject> Swimming, Mip, Repetition;
    for (const auto& Check : VFXForgeTextureArtifactReview::Checks)
    {
        auto Row = MakeShared<FJsonObject>();
        Row->SetStringField(TEXT("id"), Check.Id);
        Row->SetStringField(TEXT("status"), TEXT("pass"));
        Row->SetStringField(TEXT("observed"), TEXT("Synthetic reviewer evidence."));
        Row->SetArrayField(TEXT("evidence"), {Frame(0, 0), Frame(0, 1), Frame(1, 0)});
        Rows.Add(MakeShared<FJsonValueObject>(Row));
        if (FString(Check.Id) == TEXT("texture_swimming")) Swimming = Row;
        if (FString(Check.Id) == TEXT("mipmap_shimmering")) Mip = Row;
        if (FString(Check.Id) == TEXT("visible_texture_repetition")) Repetition = Row;
    }
    Fixture.Input->SetArrayField(TEXT("texture_artifact_checks"), Rows);
    TestFalse(TEXT("Equal camera distances do not cover mip shimmer"), VFXForgeArtReview::Evaluate(Fixture.Input, Fixture.Captures, true, Out));
    Fixture.Captures[1]->GetObjectField(TEXT("camera_location"))->SetNumberField(TEXT("x"), -200);
    Swimming->SetArrayField(TEXT("evidence"), {Frame(0, 0), Frame(1, 1)});
    TestFalse(TEXT("Separate stills do not cover swimming"), VFXForgeArtReview::Evaluate(Fixture.Input, Fixture.Captures, true, Out));
    Swimming->SetArrayField(TEXT("evidence"), {Frame(0, 0), Frame(0, 1)});
    if (!TestTrue(TEXT("Ten cited checks accepted"), VFXForgeArtReview::Evaluate(Fixture.Input, Fixture.Captures, true, Out))) return false;
    TestTrue(TEXT("Texture evidence complete"), Out->GetBoolField(TEXT("texture_artifact_evidence_complete")));

    Mip->SetStringField(TEXT("status"), TEXT("unknown"));
    if (!TestTrue(TEXT("Unknown is recordable"), VFXForgeArtReview::Evaluate(Fixture.Input, Fixture.Captures, true, Out))) return false;
    TestFalse(TEXT("Unknown leaves texture evidence incomplete"), Out->GetBoolField(TEXT("texture_artifact_evidence_complete")));
    Repetition->SetStringField(TEXT("status"), TEXT("fail"));
    if (!TestTrue(TEXT("Observed artifact is recordable"), VFXForgeArtReview::Evaluate(Fixture.Input, Fixture.Captures, true, Out))) return false;
    TestEqual(TEXT("Artifact failure calls for repair"), Out->GetStringField(TEXT("art_review_status")), FString(TEXT("needs_repair")));
    Repetition->SetArrayField(TEXT("evidence"), {Frame(0, 99)});
    TestFalse(TEXT("Invalid frame is rejected"), VFXForgeArtReview::Evaluate(Fixture.Input, Fixture.Captures, true, Out));
    Repetition->SetStringField(TEXT("status"), TEXT("not_applicable"));
    Repetition->SetStringField(TEXT("observed"), TEXT("Single non-repeated texture."));
    Repetition->RemoveField(TEXT("evidence"));
    Mip->SetStringField(TEXT("status"), TEXT("pass"));
    if (!TestTrue(TEXT("Reasoned N/A is accepted"), VFXForgeArtReview::Evaluate(Fixture.Input, Fixture.Captures, true, Out))) return false;
    TestTrue(TEXT("N/A closes a check"), Out->GetBoolField(TEXT("texture_artifact_evidence_complete")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArtCoverageTest,"VFXForge.ArtReview.EvidenceCoverage",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FArtCoverageTest::RunTest(const FString&){
 TSharedPtr<FJsonObject> Out;FArtFixture F;
 TestTrue(TEXT("Complete rubric records"),VFXForgeArtReview::Evaluate(F.Input,F.Captures,true,Out));TestTrue(TEXT("Rubric coverage retained"),Out->GetBoolField(TEXT("rubric_evidence_complete")));TestFalse(TEXT("Self-reported pass without measured comparison not ready"),Out->GetBoolField(TEXT("handoff_ready")));TestFalse(TEXT("No machine approval"),Out->GetBoolField(TEXT("visual_approval_granted")));
 F.Row()->SetStringField(TEXT("status"),TEXT("fail"));VFXForgeArtReview::Evaluate(F.Input,F.Captures,true,Out);TestEqual(TEXT("Visible art defect needs repair"),Out->GetStringField(TEXT("art_review_status")),FString(TEXT("needs_repair")));
 F.Input->SetNumberField(TEXT("repair_iteration"),3);VFXForgeArtReview::Evaluate(F.Input,F.Captures,true,Out);TestTrue(TEXT("Repair budget stops"),Out->GetStringField(TEXT("next_action")).StartsWith(TEXT("Stop")));
 F.Row()->SetStringField(TEXT("status"),TEXT("unknown"));VFXForgeArtReview::Evaluate(F.Input,F.Captures,true,Out);TestFalse(TEXT("Unknown never passes"),Out->GetBoolField(TEXT("rubric_evidence_complete")));
 F.Row()->SetStringField(TEXT("status"),TEXT("pass"));VFXForgeArtReview::Evaluate(F.Input,F.Captures,false,Out);TestFalse(TEXT("Technical failure never passes"),Out->GetBoolField(TEXT("rubric_evidence_complete")));
 F.Captures[0]->SetBoolField(TEXT("continuous_simulation"),false);VFXForgeArtReview::Evaluate(F.Input,F.Captures,true,Out);TestFalse(TEXT("Independent samples not temporal acceptance"),Out->GetBoolField(TEXT("rubric_evidence_complete")));
 F.Captures[0]->SetBoolField(TEXT("continuous_simulation"),true);F.Captures[1]->SetNumberField(TEXT("random_seed_offset"),8);VFXForgeArtReview::Evaluate(F.Input,F.Captures,true,Out);TestFalse(TEXT("Different seed blocked"),Out->GetBoolField(TEXT("rubric_evidence_complete")));
 F.Captures[1]->SetNumberField(TEXT("random_seed_offset"),7);F.Captures[1]->SetNumberField(TEXT("exposure_ev100"),1);VFXForgeArtReview::Evaluate(F.Input,F.Captures,true,Out);TestFalse(TEXT("Different exposure blocked"),Out->GetBoolField(TEXT("rubric_evidence_complete")));
 F.Captures[1]->SetNumberField(TEXT("exposure_ev100"),0);F.Captures[1]->SetStringField(TEXT("camera_mode"),TEXT("explicit"));VFXForgeArtReview::Evaluate(F.Input,F.Captures,true,Out);TestFalse(TEXT("Explicit camera cannot masquerade as preset"),Out->GetBoolField(TEXT("rubric_evidence_complete")));
 F.Captures[1]->SetStringField(TEXT("camera_mode"),TEXT("bounds"));F.Captures.Pop();VFXForgeArtReview::Evaluate(F.Input,F.Captures,true,Out);TestFalse(TEXT("Missing angle blocked"),Out->GetBoolField(TEXT("rubric_evidence_complete")));
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArtInvalidTest,"VFXForge.ArtReview.InvalidAndStaleEvidence",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FArtInvalidTest::RunTest(const FString&){
 TSharedPtr<FJsonObject> Out;FArtFixture F;
 F.Captures[1]->SetStringField(TEXT("source_revision"),TEXT("changed"));TestFalse(TEXT("Mixed revisions rejected"),VFXForgeArtReview::Evaluate(F.Input,F.Captures,true,Out));F.Captures[1]->SetStringField(TEXT("source_revision"),TEXT("revision"));
 F.Row()->SetArrayField(TEXT("evidence"),{});TestFalse(TEXT("No cited frames rejected"),VFXForgeArtReview::Evaluate(F.Input,F.Captures,true,Out));
 FArtFixture G;G.Row()->GetArrayField(TEXT("evidence"))[0]->AsObject()->SetNumberField(TEXT("frame_index"),999);TestFalse(TEXT("Invented frame rejected"),VFXForgeArtReview::Evaluate(G.Input,G.Captures,true,Out));
 FArtFixture H;H.Row()->SetStringField(TEXT("status"),TEXT("not_applicable"));TestFalse(TEXT("Cannot skip shape"),VFXForgeArtReview::Evaluate(H.Input,H.Captures,true,Out));
 FArtFixture I;I.Input->SetNumberField(TEXT("repair_iteration"),4);TestFalse(TEXT("Budget overflow rejected"),VFXForgeArtReview::Evaluate(I.Input,I.Captures,true,Out));
 auto Bad=MakeShared<FJsonObject>();Bad->SetArrayField(TEXT("capture_manifests"),{MakeShared<FJsonValueString>(TEXT("C:/unowned/sequence_manifest.json"))});Bad->SetStringField(TEXT("reference_image"),TEXT("C:/missing.png"));TestFalse(TEXT("Missing local evidence rejected"),VFXForgeArtReview::Record(Bad,Out));
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArtRecordTest,"VFXForge.ArtReview.RecordHashesAndAppendOnly",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FArtRecordTest::RunTest(const FString&){
 auto* Factory=NewObject<UNiagaraSystemFactoryNew>();
 auto* System=Cast<UNiagaraSystem>(static_cast<UFactory*>(Factory)->FactoryCreateNew(UNiagaraSystem::StaticClass(),GetTransientPackage(),MakeUniqueObjectName(GetTransientPackage(),UNiagaraSystem::StaticClass(),TEXT("ArtReviewFixture")),RF_Transient,nullptr,GWarn));
 if(!TestNotNull(TEXT("RAM fixture"),System))return false;
 FString Revision;if(!TestTrue(TEXT("Source revision available"),VFXForgeNiagaraStackAudit::CaptureSourceRevision(*System,Revision)))return false;
 VFXForgeCaptureNaming::FReservation Reservation;
 if(!TestTrue(TEXT("Own numbered evidence directory"),Reservation.Acquire(FPaths::ProjectSavedDir()/TEXT("Forge/Effects"),TEXT("ArtReviewFixture"),TEXT("Evidence"))))return false;
 // Reservation directory is publicly available in the existing naming API.
 const FString Root=Reservation.Directory;
 const FString Png=Root/TEXT("01_Frame.png"),Manifest=Root/TEXT("sequence_manifest.json");
 TArray<uint8> Bytes;FBase64::Decode(TEXT("iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAIAAACQd1PeAAAADElEQVR4nGP4//8/AAX+Av4N70a4AAAAAElFTkSuQmCC"),Bytes);
 FFileHelper::SaveArrayToFile(Bytes,*Png);FString Hash;VFXForgeSourceArt::FFailure Failure;VFXForgeSourceArt::HashFile(Png,Hash,Failure);
 FArtFixture F;auto Cap=F.Captures[0];Cap->SetBoolField(TEXT("success"),true);Cap->SetStringField(TEXT("source_revision"),Revision);Cap->SetStringField(TEXT("system_path"),System->GetPathName());
 for(const auto& Frame:Cap->GetArrayField(TEXT("frames"))){Frame->AsObject()->SetStringField(TEXT("file_path"),Png);Frame->AsObject()->SetStringField(TEXT("png_sha256"),Hash);}
 VFXForgeCaptureNaming::SaveJson(Manifest,Cap.ToSharedRef());F.Input->SetArrayField(TEXT("capture_manifests"),{MakeShared<FJsonValueString>(Manifest)});F.Input->SetStringField(TEXT("reference_image"),Png);
 TSharedPtr<FJsonObject> Out;
 TestTrue(TEXT("Validation-only art check"),VFXForgeArtReview::Record(F.Input,Out,false));TestFalse(TEXT("Read-only check creates no sidecar receipt"),Out->HasField(TEXT("report_path")));
 if(!TestTrue(TEXT("Valid evidence records even when incomplete coverage"),VFXForgeArtReview::Record(F.Input,Out)))return false;
 TestFalse(TEXT("Single-view review not ready"),Out->GetBoolField(TEXT("handoff_ready")));const FString First=Out->GetStringField(TEXT("report_path"));
 TestTrue(TEXT("Append second critique"),VFXForgeArtReview::Record(F.Input,Out));TestTrue(TEXT("First retained"),IFileManager::Get().FileExists(*First));TestNotEqual(TEXT("Different sidecar"),Out->GetStringField(TEXT("report_path")),First);
 Cap->SetStringField(TEXT("source_revision"),TEXT("stale"));VFXForgeCaptureNaming::SaveJson(Manifest,Cap.ToSharedRef());TestFalse(TEXT("Stale source rejected"),VFXForgeArtReview::Record(F.Input,Out));
 Cap->SetStringField(TEXT("source_revision"),Revision);Cap->GetArrayField(TEXT("frames"))[0]->AsObject()->SetStringField(TEXT("png_sha256"),TEXT("changed"));VFXForgeCaptureNaming::SaveJson(Manifest,Cap.ToSharedRef());TestFalse(TEXT("Changed image digest rejected"),VFXForgeArtReview::Record(F.Input,Out));
 Reservation.Finish(TEXT("completed"),TEXT("sequence_manifest.json"));return true;
}
#endif
