#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "VFXForgeExperiment.h"
#include "VFXForgeToolRegistry.h"
#include "VFXForgeCaptureNaming.h"
#include "Misc/Base64.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "VFXForgeNiagaraStackAudit.h"

namespace
{
using J=TSharedPtr<FJsonObject>;using V=TSharedPtr<FJsonValue>;
J Object(){return MakeShared<FJsonObject>();}
V Value(const J& O){return MakeShared<FJsonValueObject>(O);}
struct FExperimentFixture
{
 FString Directory,Path,Pin;int32 Revision=0;J Result,Controls=Object();TArray<V> Artifacts;J Target=Object();
 FExperimentFixture()
 {
  VFXForgeCaptureNaming::FReservation R;R.Acquire(FPaths::ProjectSavedDir()/TEXT("Forge/Effects"),TEXT("HarnessFixture"),TEXT("Evidence"));Directory=R.Directory;
  TArray<uint8> Bytes;FBase64::Decode(TEXT("iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAIAAACQd1PeAAAADElEQVR4nGP4//8/AAX+Av4N70a4AAAAAElFTkSuQmCC"),Bytes);
  for(const TCHAR* Phase:{TEXT("onset"),TEXT("peak"),TEXT("decay")}){const FString P=Directory/(FString(Phase)+TEXT(".png"));FFileHelper::SaveArrayToFile(Bytes,*P);auto A=Object();A->SetStringField(TEXT("path"),P);A->SetStringField(TEXT("phase"),Phase);Artifacts.Add(Value(A));}
  R.Finish(TEXT("synthetic_experiment_fixture"));Controls->SetNumberField(TEXT("seed"),7);Controls->SetNumberField(TEXT("exposure"),0);
  Target->SetStringField(TEXT("brief"),TEXT("Synthetic protocol oracle; not actual VFX acceptance."));Target->SetStringField(TEXT("domain"),TEXT("source_art"));Target->SetObjectField(TEXT("controls"),Controls);Target->SetArrayField(TEXT("reference_files"),{Artifacts[0]});auto C=Object();C->SetStringField(TEXT("id"),TEXT("shape"));C->SetStringField(TEXT("expected"),TEXT("Retain glint and avoid graphic symmetry."));Target->SetArrayField(TEXT("criteria"),{Value(C)});
 }
 bool Begin(){auto I=Object();I->SetStringField(TEXT("action"),TEXT("begin"));I->SetStringField(TEXT("effect_name"),TEXT("HarnessFixture"));I->SetStringField(TEXT("name"),TEXT("Protocol"));I->SetObjectField(TEXT("target"),Target);const bool OK=VFXForgeExperiment::Run(I,Result);if(OK){Path=Result->GetStringField(TEXT("experiment_path"));Pin=Result->GetStringField(TEXT("target_hash"));Revision=Result->GetIntegerField(TEXT("revision"));}return OK;}
 J Input(const TCHAR* Action,const FString& Id=TEXT("baseline")){auto I=Object();I->SetStringField(TEXT("action"),Action);I->SetStringField(TEXT("experiment_path"),Path);I->SetStringField(TEXT("target_hash"),Pin);I->SetNumberField(TEXT("expected_revision"),Revision);I->SetStringField(TEXT("run_id"),Id);return I;}
 bool Call(const J& I){const bool OK=VFXForgeExperiment::Run(I,Result);if(OK)Revision=Result->GetIntegerField(TEXT("revision"));return OK;}
 J Probe(const FString& Id=TEXT("baseline"),const TCHAR* Status=TEXT("pass")){
  auto I=Input(TEXT("probe"),Id);I->SetObjectField(TEXT("capture_controls"),Controls);I->SetArrayField(TEXT("artifacts"),Artifacts);auto Row=Object();Row->SetStringField(TEXT("criterion_id"),TEXT("shape"));Row->SetStringField(TEXT("status"),Status);Row->SetStringField(TEXT("observed"),TEXT("Observed synthetic evidence; caller opinion only."));Row->SetArrayField(TEXT("evidence_indices"),{MakeShared<FJsonValueNumber>(1)});I->SetArrayField(TEXT("observations"),{Value(Row)});auto M=Object();M->SetNumberField(TEXT("elapsed_seconds"),10);M->SetNumberField(TEXT("correction_cycles"),0);M->SetNumberField(TEXT("user_steering_count"),0);I->SetObjectField(TEXT("metrics"),M);return I;
 }
 bool Propose(){auto I=Input(TEXT("propose"));I->SetStringField(TEXT("scope"),TEXT("workflow"));I->SetStringField(TEXT("hypothesis"),TEXT("Compare onset and decay instead of compile-only checks."));I->SetStringField(TEXT("change_summary"),TEXT("Add explicit phase review before handoff."));return Call(I);}
 J Compare(const FString& Id=TEXT("candidate_1"),const TCHAR* Outcome=TEXT("improved")){
  auto I=Input(TEXT("compare"),Id);auto C=Object();C->SetStringField(TEXT("criterion_id"),TEXT("shape"));C->SetStringField(TEXT("outcome"),Outcome);C->SetStringField(TEXT("reason"),TEXT("Comparison cites both runs; no automated artistic verdict."));C->SetArrayField(TEXT("baseline_evidence"),{MakeShared<FJsonValueNumber>(1)});C->SetArrayField(TEXT("candidate_evidence"),{MakeShared<FJsonValueNumber>(1)});I->SetArrayField(TEXT("comparison"),{Value(C)});return I;
 }
 J Decide(const TCHAR* Choice=TEXT("candidate_1")){auto I=Input(TEXT("decide"));I->SetStringField(TEXT("choice"),Choice);I->SetStringField(TEXT("reason"),TEXT("Protocol recommendation, pending actual human art review."));return I;}
 bool Ready(const TCHAR* Status=TEXT("pass"),const TCHAR* Outcome=TEXT("improved")){return Begin()&&Call(Probe())&&Propose()&&Call(Probe(TEXT("candidate_1"),Status))&&Call(Compare(TEXT("candidate_1"),Outcome));}
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExperimentPinTest,"VFXForge.Experiment.TargetAndControls",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FExperimentPinTest::RunTest(const FString&)
{
 FExperimentFixture F;TestTrue(TEXT("Begin locked target"),F.Begin());const FString Path=F.Path;auto I=F.Probe();I->SetStringField(TEXT("target_hash"),TEXT("invented"));TestFalse(TEXT("Wrong target pin refused"),F.Call(I));
 I=F.Probe();I->SetNumberField(TEXT("expected_revision"),0);TestFalse(TEXT("Stale revision refused"),F.Call(I));
 I=F.Probe();auto Changed=Object();Changed->SetNumberField(TEXT("seed"),8);I->SetObjectField(TEXT("capture_controls"),Changed);TestFalse(TEXT("Different capture controls refused"),F.Call(I));
 I=F.Probe();I->GetArrayField(TEXT("observations"))[0]->AsObject()->SetStringField(TEXT("criterion_id"),TEXT("new_target"));TestFalse(TEXT("Cannot replace criterion"),F.Call(I));
 I=F.Probe();I->GetArrayField(TEXT("observations"))[0]->AsObject()->SetArrayField(TEXT("evidence_indices"),{MakeShared<FJsonValueNumber>(99)});TestFalse(TEXT("Invented evidence refused"),F.Call(I));
 I=F.Probe();I->GetObjectField(TEXT("metrics"))->SetStringField(TEXT("elapsed_seconds"),TEXT("unavailable"));TestFalse(TEXT("Non-numeric metric refused"),F.Call(I));
 I=F.Probe();for(const TCHAR* K:{TEXT("elapsed_seconds"),TEXT("correction_cycles"),TEXT("user_steering_count")})I->GetObjectField(TEXT("metrics"))->SetField(K,MakeShared<FJsonValueNull>());
 TestTrue(TEXT("Explicit unknown metrics accepted without inventing numbers"),F.Call(I));TestEqual(TEXT("Only successful mutation increments revision"),F.Revision,2);
 auto Read=F.Input(TEXT("read"));TestTrue(TEXT("Reload from disk"),F.Call(Read));TestEqual(TEXT("Same target pin"),F.Result->GetStringField(TEXT("target_hash")),F.Pin);
 J Locked=Object();FString Raw;FFileHelper::LoadFileToString(Raw,*(FPaths::GetPath(Path)/TEXT("Target.json")));FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Raw),Locked);Locked->SetStringField(TEXT("brief"),TEXT("Loosen target"));VFXForgeCaptureNaming::SaveJson(FPaths::GetPath(Path)/TEXT("Target.json"),Locked.ToSharedRef());TestFalse(TEXT("Changed persisted target refused"),F.Call(Read));return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExperimentBudgetTest,"VFXForge.Experiment.BudgetAndRevision",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FExperimentBudgetTest::RunTest(const FString&)
{
 FExperimentFixture F;TestTrue(TEXT("Begin"),F.Begin());TestFalse(TEXT("No candidate before baseline"),F.Propose());TestTrue(TEXT("Baseline"),F.Call(F.Probe()));TestFalse(TEXT("Baseline cannot be overwritten"),F.Call(F.Probe()));TestTrue(TEXT("First candidate"),F.Propose());TestTrue(TEXT("Second candidate"),F.Propose());TestFalse(TEXT("Third candidate refused across calls"),F.Propose());
 TestFalse(TEXT("Cannot decide while candidates unprobed"),F.Call(F.Decide(TEXT("retain_baseline"))));TestTrue(TEXT("Candidate 1 probe"),F.Call(F.Probe(TEXT("candidate_1"))));TestFalse(TEXT("Candidate cannot retry under same slot"),F.Call(F.Probe(TEXT("candidate_1"))));TestTrue(TEXT("Candidate 1 compare"),F.Call(F.Compare()));TestFalse(TEXT("Cannot overwrite comparison"),F.Call(F.Compare()));TestTrue(TEXT("Candidate 2 probe"),F.Call(F.Probe(TEXT("candidate_2"),TEXT("unknown"))));TestTrue(TEXT("Candidate 2 compare"),F.Call(F.Compare(TEXT("candidate_2"),TEXT("unknown"))));TestTrue(TEXT("Recommend eligible candidate"),F.Call(F.Decide()));TestFalse(TEXT("Cannot spawn after decision"),F.Propose());return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExperimentSelectTest,"VFXForge.Experiment.SelectionAndFeedback",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FExperimentSelectTest::RunTest(const FString&)
{
 for(const TCHAR* Outcome:{TEXT("regressed"),TEXT("unknown"),TEXT("same")}){FExperimentFixture F;TestTrue(TEXT("Prepare comparison"),F.Ready(TEXT("pass"),Outcome));TestFalse(TEXT("Regression/unknown/no improvement not selectable"),F.Call(F.Decide()));TestTrue(TEXT("Retain baseline explicitly"),F.Call(F.Decide(TEXT("retain_baseline"))));}
 FExperimentFixture U;TestTrue(TEXT("Unknown art observations"),U.Ready(TEXT("unknown")));TestFalse(TEXT("Unknown cannot become selected"),U.Call(U.Decide()));TestTrue(TEXT("Both can be unacceptable"),U.Call(U.Decide(TEXT("no_acceptable_candidate"))));
 FExperimentFixture F;TestTrue(TEXT("Eligible"),F.Ready());TestTrue(TEXT("Recommend"),F.Call(F.Decide()));TestFalse(TEXT("Not art approval"),F.Result->GetBoolField(TEXT("visual_approval_granted")));
 auto I=F.Input(TEXT("feedback"),TEXT("candidate_1"));I->SetStringField(TEXT("verdict"),TEXT("rejected"));I->SetStringField(TEXT("note"),TEXT("New sparkle lost glint and became a round point with horizontal line."));TestTrue(TEXT("Record rejection"),F.Call(I));TestTrue(TEXT("Recommendation invalidated"),F.Result->GetObjectField(TEXT("decision"))->GetBoolField(TEXT("invalidated_by_rejection")));
 I=F.Input(TEXT("reflect"));TestTrue(TEXT("Keep rejected experience"),F.Call(I));TestEqual(TEXT("Rejected lesson never promoted"),F.Result->GetArrayField(TEXT("lessons"))[0]->AsObject()->GetStringField(TEXT("knowledge_status")),FString(TEXT("rejected")));TestFalse(TEXT("No automatic reuse as success"),F.Result->GetArrayField(TEXT("lessons"))[0]->AsObject()->GetBoolField(TEXT("automatically_reusable_as_success")));
 I=F.Input(TEXT("feedback"),TEXT("candidate_1"));I->SetStringField(TEXT("verdict"),TEXT("accepted"));I->SetStringField(TEXT("note"),TEXT("Caller says accepted; not authenticated."));TestTrue(TEXT("Report acceptance without forging approval"),F.Call(I));TestFalse(TEXT("Caller cannot grant verified human approval"),F.Result->GetBoolField(TEXT("human_approval_verified")));return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExperimentPacketTest,"VFXForge.Experiment.PacketAndReflection",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FExperimentPacketTest::RunTest(const FString&)
{
 FExperimentFixture F;TestTrue(TEXT("Prepare"),F.Ready());TestTrue(TEXT("Masked review packet"),F.Call(F.Input(TEXT("packet"))));TestFalse(TEXT("No named runs in packet"),F.Result->HasField(TEXT("runs")));TestFalse(TEXT("No alias map in packet"),F.Result->HasField(TEXT("aliases")));TestEqual(TEXT("Two views"),F.Result->GetArrayField(TEXT("views")).Num(),2);TestTrue(TEXT("Blindness limits explicit"),F.Result->GetStringField(TEXT("blindness_scope")).Contains(TEXT("Label masking only")));TestFalse(TEXT("Cannot reflect before decision"),F.Call(F.Input(TEXT("reflect"))));TestTrue(TEXT("Decision"),F.Call(F.Decide()));TestTrue(TEXT("Reflection"),F.Call(F.Input(TEXT("reflect"))));const FString First=F.Result->GetStringField(TEXT("experience_path"));TestTrue(TEXT("Persisted experience"),IFileManager::Get().FileExists(*First));TestFalse(TEXT("No duplicate overwrite"),F.Call(F.Input(TEXT("reflect"))));return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExperimentDiskTest,"VFXForge.Experiment.PersistenceAndStaleEvidence",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FExperimentDiskTest::RunTest(const FString&)
{
 FExperimentFixture F;TestTrue(TEXT("Prepare"),F.Ready());const FString Lock=FPaths::GetPath(F.Path)/TEXT(".write.lock");FFileHelper::SaveStringToFile(TEXT("retained owner"),*Lock);TestFalse(TEXT("Retained lock blocks"),F.Call(F.Input(TEXT("read"))));FString S;FFileHelper::LoadFileToString(S,*Lock);TestEqual(TEXT("Lock content not truncated"),S,FString(TEXT("retained owner")));IFileManager::Get().Delete(*Lock);
 const FString P=F.Artifacts[1]->AsObject()->GetStringField(TEXT("path"));TArray<uint8> Bytes;FFileHelper::LoadFileToArray(Bytes,*P);Bytes.Add(0);FFileHelper::SaveArrayToFile(Bytes,*P);TestFalse(TEXT("Changed bytes cannot be selected"),F.Call(F.Decide()));
 auto I=F.Input(TEXT("read"));I->SetStringField(TEXT("experiment_path"),FPaths::ProjectDir()/TEXT("experiment.json"));TestFalse(TEXT("Unowned path refused"),F.Call(I));return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExperimentRegistryTest,"VFXForge.Experiment.RegistryAndNativeGate",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FExperimentRegistryTest::RunTest(const FString&)
{
 FVFXForgeToolRegistry Registry;VFXForgeExperiment::Register(Registry);J I=Object(),Out;I->SetStringField(TEXT("action"),TEXT("read"));TestFalse(TEXT("Registered tool validates owned path"),Registry.ExecuteTool(TEXT("VFXReview"),TEXT("vfx_experiment"),I,Out));TestEqual(TEXT("Ledger metadata needs no asset authoring approval"),Out->GetStringField(TEXT("error_code")),FString(TEXT("EXPERIMENT_REFUSED")));
 FExperimentFixture F;F.Target->SetStringField(TEXT("domain"),TEXT("niagara"));TestTrue(TEXT("Niagara protocol begin"),F.Begin());TestFalse(TEXT("Niagara probe cannot skip native art review"),F.Call(F.Probe()));
 FExperimentFixture G;G.Target->GetArrayField(TEXT("criteria"))[0]->AsObject()->SetStringField(TEXT("expected"),TEXT(""));TestFalse(TEXT("Empty target cannot allocate valid experiment"),G.Begin());return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExperimentNativeBindingTest,"VFXForge.Experiment.NativeEvidenceBinding",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FExperimentNativeBindingTest::RunTest(const FString&)
{
 FExperimentFixture F;
 auto* Factory=NewObject<UNiagaraSystemFactoryNew>();auto* System=Cast<UNiagaraSystem>(static_cast<UFactory*>(Factory)->FactoryCreateNew(UNiagaraSystem::StaticClass(),GetTransientPackage(),MakeUniqueObjectName(GetTransientPackage(),UNiagaraSystem::StaticClass(),TEXT("HarnessNativeFixture")),RF_Transient,nullptr,GWarn));
 if(!TestNotNull(TEXT("Native system fixture"),System))return false;FString Source;TestTrue(TEXT("Actual source revision"),VFXForgeNiagaraStackAudit::CaptureSourceRevision(*System,Source));
 auto Cap=Object();Cap->SetBoolField(TEXT("success"),true);Cap->SetStringField(TEXT("source_revision"),Source);Cap->SetStringField(TEXT("system_path"),System->GetPathName());Cap->SetStringField(TEXT("camera_view"),TEXT("front"));Cap->SetStringField(TEXT("camera_mode"),TEXT("bounds"));
 auto Camera=Object();Camera->SetNumberField(TEXT("x"),0);Camera->SetNumberField(TEXT("y"),-10);Camera->SetNumberField(TEXT("z"),0);auto Focus=Object();Focus->SetNumberField(TEXT("x"),0);Focus->SetNumberField(TEXT("y"),0);Focus->SetNumberField(TEXT("z"),0);Cap->SetObjectField(TEXT("camera_location"),Camera);Cap->SetObjectField(TEXT("look_at_location"),Focus);Cap->SetNumberField(TEXT("exposure_ev100"),0);Cap->SetNumberField(TEXT("random_seed_offset"),7);Cap->SetNumberField(TEXT("simulation_step_seconds"),1.0/60.0);for(const TCHAR* K:{TEXT("continuous_simulation"),TEXT("simulation_progress_verified"),TEXT("exposure_fixed"),TEXT("random_seed_offset_locked")})Cap->SetBoolField(K,true);
 TArray<V> Frames,Ages;for(int32 N=0;N<3;++N){auto Frame=Object();const FString P=F.Artifacts[N]->AsObject()->GetStringField(TEXT("path"));FString Digest;VFXForgeSourceArt::FFailure Failure;VFXForgeSourceArt::HashFile(P,Digest,Failure);Frame->SetStringField(TEXT("file_path"),P);Frame->SetStringField(TEXT("png_sha256"),Digest);Frame->SetNumberField(TEXT("simulation_age"),N*.1);Frames.Add(Value(Frame));Ages.Add(MakeShared<FJsonValueNumber>(N*.1));}Cap->SetArrayField(TEXT("frames"),Frames);
 const FString Manifest=F.Directory/TEXT("sequence_manifest.json");VFXForgeCaptureNaming::SaveJson(Manifest,Cap.ToSharedRef());
 auto NativeControls=Object();for(const TCHAR* K:{TEXT("camera_view"),TEXT("camera_mode"),TEXT("camera_location"),TEXT("look_at_location"),TEXT("exposure_ev100"),TEXT("random_seed_offset"),TEXT("simulation_step_seconds")})NativeControls->SetField(K,Cap->TryGetField(K));NativeControls->SetArrayField(TEXT("sample_times_seconds"),Ages);F.Controls=Object();F.Controls->SetArrayField(TEXT("views"),{Value(NativeControls)});F.Target->SetObjectField(TEXT("controls"),F.Controls);F.Target->SetStringField(TEXT("domain"),TEXT("niagara"));TestTrue(TEXT("Begin native experiment"),F.Begin());
 auto Art=Object();Art->SetArrayField(TEXT("capture_manifests"),{MakeShared<FJsonValueString>(Manifest)});Art->SetStringField(TEXT("reference_image"),F.Artifacts[0]->AsObject()->GetStringField(TEXT("path")));Art->SetNumberField(TEXT("repair_iteration"),0);TArray<V> Criteria;
 for(const TCHAR* Id:{TEXT("shape"),TEXT("motion"),TEXT("timing"),TEXT("color"),TEXT("integration"),TEXT("reference_match"),TEXT("preservation")}){auto Row=Object();Row->SetStringField(TEXT("id"),Id);Row->SetStringField(TEXT("status"),TEXT("pass"));Row->SetStringField(TEXT("expected"),TEXT("Fixture expectation"));Row->SetStringField(TEXT("observed"),TEXT("Fixture observation, not real art."));TArray<V> E;for(int32 N=0;N<2;++N){auto Ref=Object();Ref->SetNumberField(TEXT("capture_index"),0);Ref->SetNumberField(TEXT("frame_index"),N);E.Add(Value(Ref));}Row->SetArrayField(TEXT("evidence"),E);Criteria.Add(Value(Row));}Art->SetArrayField(TEXT("criteria"),Criteria);
 auto Probe=F.Probe();Probe->SetObjectField(TEXT("art_review"),Art);if(!TestTrue(TEXT("Native review reused for valid incomplete baseline"),F.Call(Probe)))return false;TestFalse(TEXT("Incomplete native evidence cannot approve art"),F.Result->GetObjectField(TEXT("runs"))->GetObjectField(TEXT("baseline"))->GetObjectField(TEXT("probe"))->GetObjectField(TEXT("native_review"))->GetBoolField(TEXT("handoff_ready")));
 TestTrue(TEXT("Propose native candidate"),F.Propose());Probe=F.Probe(TEXT("candidate_1"));Probe->SetObjectField(TEXT("art_review"),Art);Cap->SetNumberField(TEXT("exposure_ev100"),1);VFXForgeCaptureNaming::SaveJson(Manifest,Cap.ToSharedRef());TestFalse(TEXT("Changed native evidence blocked even with matching caller declarations"),F.Call(Probe));return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExperimentLookupTest,"VFXForge.Experiment.ExperienceLookup",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FExperimentLookupTest::RunTest(const FString&)
{
 FExperimentFixture F;TestTrue(TEXT("Prepare"),F.Ready());TestTrue(TEXT("Decision"),F.Call(F.Decide()));TestTrue(TEXT("Persist reflection"),F.Call(F.Input(TEXT("reflect"))));const FString P=F.Result->GetStringField(TEXT("experience_path"));TestTrue(TEXT("Readable Markdown retained"),IFileManager::Get().FileExists(*FPaths::ChangeExtension(P,TEXT("md"))));
 auto I=Object();I->SetStringField(TEXT("action"),TEXT("find_experiences"));I->SetStringField(TEXT("effect_name"),TEXT("HarnessFixture"));J Out;TestTrue(TEXT("Existing effects retrieve history"),VFXForgeExperiment::Run(I,Out));TestTrue(TEXT("History bounded and nonempty"),Out->GetArrayField(TEXT("experiences")).Num()>0&&Out->GetArrayField(TEXT("experiences")).Num()<=5);TestFalse(TEXT("No claimed art completion"),Out->GetBoolField(TEXT("can_claim_art_complete")));TestEqual(TEXT("History not silently treated fresh"),Out->GetArrayField(TEXT("experiences"))[0]->AsObject()->GetStringField(TEXT("retrieval_status")),FString(TEXT("historical_report_not_revalidated_for_current_task")));
 I->SetStringField(TEXT("effect_name"),TEXT("../OtherProject"));TestFalse(TEXT("Lookup cannot escape effect root"),VFXForgeExperiment::Run(I,Out));return true;
}
#endif
