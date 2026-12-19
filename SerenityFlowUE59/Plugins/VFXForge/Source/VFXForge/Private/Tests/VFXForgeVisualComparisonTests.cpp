#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "VFXForgeVisualComparison.h"
#include "VFXForgeArtReview.h"
#include "VFXForgeCaptureNaming.h"
#include "VFXForgeNiagaraStackAudit.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "ImageUtils.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "UObject/StrongObjectPtr.h"

namespace
{
using namespace VFXForgeVisualComparison;
// Explicit isolated smoke process only: retain one RAM fixture across external MCP calls.
TStrongObjectPtr<UNiagaraSystem> SmokeSystem;
VFXForgeReviewPng::FDecoded Tile(int32 W,int32 H,FColor Color=FColor(255,160,32),int32 X=16,int32 Y=16)
{
 VFXForgeReviewPng::FDecoded D;D.Width=64;D.Height=64;D.InputBitDepth=8;D.Bgra.SetNumZeroed(64*64*4);
 for(int32 I=3;I<D.Bgra.Num();I+=4)D.Bgra[I]=255;
 for(int32 Row=Y;Row<Y+H;++Row)for(int32 Col=X;Col<X+W;++Col){const int32 I=(Row*64+Col)*4;D.Bgra[I]=Color.B;D.Bgra[I+1]=Color.G;D.Bgra[I+2]=Color.R;}
 return D;
}
bool Save(const FString& Path,const VFXForgeReviewPng::FDecoded& D)
{
 auto& Module=FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));auto Image=Module.CreateImageWrapper(EImageFormat::PNG);
 return Image->SetRaw(D.Bgra.GetData(),D.Bgra.Num(),D.Width,D.Height,ERGBFormat::BGRA,8)&&FFileHelper::SaveArrayToFile(Image->GetCompressed(),*Path);
}
struct FFixture
{
 VFXForgeCaptureNaming::FReservation Reservation;FString Root;
 TSharedPtr<FJsonObject> Input=MakeShared<FJsonObject>(),Contract=MakeShared<FJsonObject>(),Capture=MakeShared<FJsonObject>();
 TArray<TSharedPtr<FJsonObject>> Captures;bool Valid=false;
 FFixture()
 {
  if(!Reservation.Acquire(FPaths::ProjectSavedDir()/TEXT("Forge/Effects"),TEXT("VisualComparisonFixture"),TEXT("Evidence")))return;Root=FPaths::ConvertRelativePathToFull(Reservation.Directory);
  const FString Bg=Root/TEXT("background.png");if(!Save(Bg,Tile(0,0)))return;
  auto Roi=MakeShared<FJsonObject>();Roi->SetNumberField(TEXT("x"),0);Roi->SetNumberField(TEXT("y"),0);Roi->SetNumberField(TEXT("width"),64);Roi->SetNumberField(TEXT("height"),64);
  Contract->SetObjectField(TEXT("reference_roi"),Roi);Contract->SetObjectField(TEXT("capture_roi"),Roi);
  Contract->SetNumberField(TEXT("capture_index"),0);Contract->SetNumberField(TEXT("reference_onset_seconds"),0);Contract->SetNumberField(TEXT("capture_onset_seconds"),0);
  Contract->SetNumberField(TEXT("alignment_tolerance_seconds"),.001);Contract->SetNumberField(TEXT("foreground_delta_threshold"),.01);
  auto Controls=MakeShared<FJsonObject>();Controls->SetBoolField(TEXT("matched_projection_and_scale"),true);Controls->SetBoolField(TEXT("matched_exposure_and_display_transform"),true);Contract->SetObjectField(TEXT("controls"),Controls);
  auto Thresholds=MakeShared<FJsonObject>();for(const TCHAR* Key:{TEXT("extent_error_max"),TEXT("occupancy_error_max"),TEXT("aspect_log_error_max"),TEXT("energy_profile_error_max"),TEXT("peak_time_error_seconds_max"),TEXT("chromaticity_error_max"),TEXT("luminance_error_max"),TEXT("clipped_fraction_error_max")})Thresholds->SetNumberField(Key,.01);Contract->SetObjectField(TEXT("thresholds"),Thresholds);
  const TCHAR* Phases[]={TEXT("onset"),TEXT("peak"),TEXT("travel"),TEXT("decay")};const int32 Size[]={6,12,8,4};TArray<TSharedPtr<FJsonValue>> Pairs,Frames;
  for(int32 I=0;I<4;++I)
  {
   const FString Ref=Root/FString::Printf(TEXT("%02d_Reference.png"),I+1),Cap=Root/FString::Printf(TEXT("%02d_Capture.png"),I+1);
   if(!Save(Ref,Tile(Size[I],Size[I]))||!Save(Cap,Tile(Size[I],Size[I])))return;
   auto P=MakeShared<FJsonObject>();P->SetStringField(TEXT("phase"),Phases[I]);P->SetStringField(TEXT("expected"),TEXT("Reference registered to fixed source ROI; phase target"));P->SetStringField(TEXT("observed"),TEXT("Synthetic oracle rectangle, not reviewed production art"));P->SetStringField(TEXT("interpretation"),TEXT("observed"));P->SetNumberField(TEXT("frame_index"),I);P->SetNumberField(TEXT("reference_age_seconds"),.1*I);P->SetStringField(TEXT("reference_image"),Ref);P->SetStringField(TEXT("reference_background"),Bg);P->SetStringField(TEXT("capture_background"),Bg);Pairs.Add(MakeShared<FJsonValueObject>(P));
   auto F=MakeShared<FJsonObject>();F->SetNumberField(TEXT("simulation_age"),.1*I);F->SetStringField(TEXT("file_path"),Cap);VFXForgeReviewPng::FDecoded Dec;bool Limit=false;if(!VFXForgeReviewPng::Decode(Cap,Dec,Limit))return;F->SetStringField(TEXT("png_sha256"),Dec.EncodedSHA256);Frames.Add(MakeShared<FJsonValueObject>(F));
  }
  Contract->SetArrayField(TEXT("pairs"),Pairs);Capture->SetArrayField(TEXT("frames"),Frames);Input->SetObjectField(TEXT("visual_comparison"),Contract);Captures.Add(Capture);Valid=true;
  for(const auto& V:Pairs){auto P=V->AsObject();for(const auto& Role:TArray<TPair<FString,FString>>{{TEXT("reference_image"),TEXT("reference_png_sha256")},{TEXT("reference_background"),TEXT("reference_background_sha256")},{TEXT("capture_background"),TEXT("capture_background_sha256")}}){VFXForgeReviewPng::FDecoded D;bool Limit=false;if(!VFXForgeReviewPng::Decode(P->GetStringField(Role.Key),D,Limit)){Valid=false;return;}P->SetStringField(Role.Value,D.EncodedSHA256);}}
 }
 ~FFixture(){if(Valid)Reservation.Finish(TEXT("completed"),TEXT("sequence_manifest.json"));}
 bool Change(int32 Index,const VFXForgeReviewPng::FDecoded& D)
 {auto F=Capture->GetArrayField(TEXT("frames"))[Index]->AsObject();const FString Path=F->GetStringField(TEXT("file_path"));if(!Save(Path,D))return false;VFXForgeReviewPng::FDecoded Dec;bool Limit=false;if(!VFXForgeReviewPng::Decode(Path,Dec,Limit))return false;F->SetStringField(TEXT("png_sha256"),Dec.EncodedSHA256);return true;}
 bool Run(TSharedPtr<FJsonObject>& Out){return Measure(Input,Captures,Out);}
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVisualPixels,"VFXForge.ArtReview.VisualComparison.Pixels",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FVisualPixels::RunTest(const FString&)
{
 const FIntRect R(0,0,64,64);const auto Bg=Tile(0,0);FSample S;
 TestTrue(TEXT("Known rectangle"),Sample(Tile(12,6),Bg,R,.01,S));TestEqual(TEXT("Known aspect"),S.Aspect,2.0);TestEqual(TEXT("Known width fraction"),S.Width,12.0/64);TestEqual(TEXT("Known occupancy"),S.Occupancy,72.0/4096);TestFalse(TEXT("Interior bounds"),S.TouchesBorder);
 TestTrue(TEXT("Static plate cancels"),Sample(Tile(12,6),Tile(12,6),R,.01,S));TestTrue(TEXT("Empty mask"),S.Empty);
 TestTrue(TEXT("ROI border detected"),Sample(Tile(12,6,FColor::White,0),Bg,R,.01,S));TestTrue(TEXT("Clipped not silently accepted"),S.TouchesBorder);
 auto Transparent=Bg;Transparent.Bgra[3]=0;TestFalse(TEXT("Unknown compositing refused"),Sample(Transparent,Bg,R,.01,S));TestFalse(TEXT("Out of bounds not clipped"),Sample(Bg,Bg,FIntRect(0,0,65,64),.01,S));TestFalse(TEXT("Zero threshold refused"),Sample(Bg,Bg,R,0,S));return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVisualFaults,"VFXForge.ArtReview.VisualComparison.PositiveAndFaults",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FVisualFaults::RunTest(const FString&)
{
 TSharedPtr<FJsonObject> Out;FFixture F;if(!TestTrue(TEXT("PNG fixtures created"),F.Valid))return false;
 TestTrue(TEXT("Matched phases measured"),F.Run(Out));TestTrue(TEXT("Three measured proxies complete"),Out->GetBoolField(TEXT("complete")));TestFalse(TEXT("Control claims not authenticated"),Out->GetBoolField(TEXT("caller_control_claims_verified")));
 const FString TargetHash=Out->GetStringField(TEXT("target_contract_sha256"));F.Input->SetNumberField(TEXT("repair_iteration"),1);F.Run(Out);TestFalse(TEXT("Repair needs previous target pin"),Out->GetBoolField(TEXT("complete")));F.Contract->SetStringField(TEXT("target_contract_sha256"),TargetHash);F.Run(Out);TestTrue(TEXT("Unchanged pinned target completes"),Out->GetBoolField(TEXT("complete")));F.Contract->GetObjectField(TEXT("thresholds"))->SetNumberField(TEXT("extent_error_max"),.9);F.Run(Out);TestFalse(TEXT("Widening tolerance cannot silently pass old target"),Out->GetBoolField(TEXT("repair_target_consistent")));F.Contract->GetObjectField(TEXT("thresholds"))->SetNumberField(TEXT("extent_error_max"),.01);F.Input->SetNumberField(TEXT("repair_iteration"),0);F.Contract->RemoveField(TEXT("target_contract_sha256"));
 TestTrue(TEXT("Elongation injection written"),F.Change(1,Tile(12,24)));F.Run(Out);TestEqual(TEXT("Long silhouette warns despite caller pass"),Out->GetObjectField(TEXT("silhouette"))->GetStringField(TEXT("status")),FString(TEXT("warn")));TestFalse(TEXT("Failure blocks completeness"),Out->GetBoolField(TEXT("complete")));
 F.Change(1,Tile(12,12));F.Change(2,Tile(16,16));F.Run(Out);TestEqual(TEXT("Delayed energy peak warns"),Out->GetObjectField(TEXT("timing"))->GetStringField(TEXT("status")),FString(TEXT("warn")));
 F.Change(2,Tile(8,8));F.Change(1,Tile(12,12,FColor::Blue));F.Run(Out);TestEqual(TEXT("Wrong color warns"),Out->GetObjectField(TEXT("color_contrast"))->GetStringField(TEXT("status")),FString(TEXT("warn")));
 F.Change(1,Tile(12,12));F.Contract->GetObjectField(TEXT("controls"))->SetBoolField(TEXT("matched_exposure_and_display_transform"),false);F.Run(Out);TestEqual(TEXT("Unknown reference exposure cannot pass color"),Out->GetObjectField(TEXT("color_contrast"))->GetStringField(TEXT("status")),FString(TEXT("unknown")));
 F.Contract->GetObjectField(TEXT("controls"))->SetBoolField(TEXT("matched_exposure_and_display_transform"),true);F.Change(1,Tile(12,12,FColor::White,0));F.Run(Out);TestEqual(TEXT("ROI limited silhouette remains unknown"),Out->GetObjectField(TEXT("silhouette"))->GetStringField(TEXT("status")),FString(TEXT("unknown")));
 F.Change(1,Tile(12,12));F.Contract->GetArrayField(TEXT("pairs"))[1]->AsObject()->SetNumberField(TEXT("reference_age_seconds"),.5);TestFalse(TEXT("Time warp refused"),F.Run(Out));
 F.Contract->GetArrayField(TEXT("pairs"))[1]->AsObject()->SetNumberField(TEXT("reference_age_seconds"),.1);F.Capture->GetArrayField(TEXT("frames"))[0]->AsObject()->SetStringField(TEXT("png_sha256"),TEXT("stale"));TestFalse(TEXT("Changed capture digest refused"),F.Run(Out));
 F.Change(0,Tile(6,6));F.Contract->GetArrayField(TEXT("pairs"))[0]->AsObject()->SetStringField(TEXT("reference_png_sha256"),TEXT("stale"));TestFalse(TEXT("Reference digest refused"),F.Run(Out));
 auto Missing=MakeShared<FJsonObject>();TestTrue(TEXT("Legacy request reports unknown"),Measure(Missing,F.Captures,Out));TestFalse(TEXT("Missing contract never complete"),Out->GetBoolField(TEXT("complete")));return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVisualArtClosure,"VFXForge.ArtReview.VisualComparison.RecordAndClosure",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FVisualArtClosure::RunTest(const FString&)
{
 FFixture F;if(!TestTrue(TEXT("Fixture created"),F.Valid))return false;
 auto* Factory=NewObject<UNiagaraSystemFactoryNew>();auto* System=Cast<UNiagaraSystem>(static_cast<UFactory*>(Factory)->FactoryCreateNew(UNiagaraSystem::StaticClass(),GetTransientPackage(),MakeUniqueObjectName(GetTransientPackage(),UNiagaraSystem::StaticClass(),TEXT("VisualComparisonFixture")),RF_Transient,nullptr,GWarn));if(!TestNotNull(TEXT("RAM system"),System))return false;
 System->WaitForCompilationComplete(false,false);
 FString Revision;if(!TestTrue(TEXT("Revision"),VFXForgeNiagaraStackAudit::CaptureSourceRevision(*System,Revision)))return false;
 F.Capture->SetBoolField(TEXT("success"),true);F.Capture->SetStringField(TEXT("source_revision"),Revision);F.Capture->SetStringField(TEXT("system_path"),System->GetPathName());
 F.Capture->SetBoolField(TEXT("exposure_fixed"),true);F.Capture->SetNumberField(TEXT("exposure_ev100"),0);F.Capture->SetBoolField(TEXT("random_seed_offset_locked"),true);F.Capture->SetNumberField(TEXT("random_seed_offset"),7);F.Capture->SetNumberField(TEXT("simulation_step_seconds"),1.0/60);F.Capture->SetBoolField(TEXT("continuous_simulation"),true);F.Capture->SetBoolField(TEXT("simulation_progress_verified"),true);
 const FString Manifest=F.Root/TEXT("sequence_manifest.json");VFXForgeCaptureNaming::SaveJson(Manifest,F.Capture.ToSharedRef());F.Input->SetArrayField(TEXT("capture_manifests"),{MakeShared<FJsonValueString>(Manifest)});F.Input->SetStringField(TEXT("reference_image"),F.Contract->GetArrayField(TEXT("pairs"))[0]->AsObject()->GetStringField(TEXT("reference_image")));F.Input->SetNumberField(TEXT("repair_iteration"),0);
 TArray<TSharedPtr<FJsonValue>> Rows;for(const TCHAR* Id:{TEXT("shape"),TEXT("motion"),TEXT("timing"),TEXT("color"),TEXT("integration"),TEXT("reference_match"),TEXT("preservation")}){auto R=MakeShared<FJsonObject>();R->SetStringField(TEXT("id"),Id);R->SetStringField(TEXT("status"),TEXT("pass"));R->SetStringField(TEXT("expected"),TEXT("Fixture reference"));R->SetStringField(TEXT("observed"),TEXT("Fixture, not production art"));TArray<TSharedPtr<FJsonValue>> E;for(int32 I:{0,1}){auto J=MakeShared<FJsonObject>();J->SetNumberField(TEXT("capture_index"),0);J->SetNumberField(TEXT("frame_index"),I);E.Add(MakeShared<FJsonValueObject>(J));}R->SetArrayField(TEXT("evidence"),E);Rows.Add(MakeShared<FJsonValueObject>(R));}F.Input->SetArrayField(TEXT("criteria"),Rows);
 TSharedPtr<FJsonObject> Out;if(!TestTrue(TEXT("Actual read-only record measures decoded PNGs"),VFXForgeArtReview::Record(F.Input,Out,false)))return false;TestTrue(TEXT("Measured proxy complete"),Out->GetObjectField(TEXT("visual_comparison"))->GetBoolField(TEXT("complete")));TestFalse(TEXT("Single view cannot be promoted by metric pass"),Out->GetBoolField(TEXT("handoff_ready")));TestFalse(TEXT("No sidecar in read-only closure"),Out->HasField(TEXT("report_path")));
 F.Change(1,Tile(12,24));VFXForgeCaptureNaming::SaveJson(Manifest,F.Capture.ToSharedRef());TestTrue(TEXT("Fault returns review receipt"),VFXForgeArtReview::Record(F.Input,Out,false));TestEqual(TEXT("Measured defect overrides all caller passes"),Out->GetStringField(TEXT("art_review_status")),FString(TEXT("needs_repair")));
 F.Input->SetNumberField(TEXT("repair_iteration"),3);VFXForgeArtReview::Record(F.Input,Out,false);TestTrue(TEXT("Repair cap retained"),Out->GetStringField(TEXT("next_action")).StartsWith(TEXT("Stop")));
 auto Good=MakeShared<FJsonObject>();Good->SetBoolField(TEXT("complete"),true);Good->SetBoolField(TEXT("has_failure"),false);Out->SetBoolField(TEXT("rubric_evidence_complete"),false);Apply(Good,Out);TestFalse(TEXT("Measured proxies cannot erase failed caller rubric"),Out->GetBoolField(TEXT("handoff_ready")));
 Out->SetStringField(TEXT("art_review_status"),TEXT("incomplete_evidence"));Out->SetBoolField(TEXT("rubric_evidence_complete"),true);Apply(Good,Out);TestFalse(TEXT("Missing texture review blocks handoff"),Out->GetBoolField(TEXT("handoff_ready")));
 Out->SetBoolField(TEXT("texture_artifact_evidence_complete"),true);Apply(Good,Out);TestTrue(TEXT("Complete evidence can reach human review"),Out->GetBoolField(TEXT("handoff_ready")));TestFalse(TEXT("Still no visual approval"),Out->GetBoolField(TEXT("visual_approval_granted")));
 if(FParse::Param(FCommandLine::Get(),TEXT("ForgeVisualComparisonSmoke")))
 {
  if(!IFileManager::Get().FileExists(*(FPaths::ProjectDir()/TEXT(".vfxforge-isolated-upgrade")))){AddError(TEXT("Explicit isolated lab marker required for retained smoke fixture."));return false;}
  SmokeSystem.Reset(System);F.Input->SetNumberField(TEXT("repair_iteration"),0);
  if(!TestTrue(TEXT("External smoke request exported"),VFXForgeCaptureNaming::SaveJson(F.Root/TEXT("request.json"),F.Input.ToSharedRef())))return false;
 }
 return true;
}
#endif
