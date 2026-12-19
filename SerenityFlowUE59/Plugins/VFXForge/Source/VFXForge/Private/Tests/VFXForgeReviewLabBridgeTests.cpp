#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "VFXForgeReviewLabBridge.h"
#include "VFXForgeReviewPreservationPlan.h"
#include "VFXForgeReviewPreservationGate.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/StrongObjectPtr.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraSystem.h"
#include "VFXForgeNiagaraStackAudit.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReviewLabMarksTest,"VFXForge.ReviewLab.MarksReadContract",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReviewLabMarksTest::RunTest(const FString&)
{
 TSharedPtr<FJsonObject> Workspace,Out;
 const FString Text=TEXT("{\"revision\":3,\"data\":{\"effects\":[{\"id\":\"effect\",\"marks\":[{\"id\":\"a\",\"status\":\"open\"},{\"id\":\"b\",\"status\":\"fixed\"},{\"id\":\"c\",\"status\":\"accepted\"}]}]}}");
 if(!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Workspace))return false;
 FString Before;FJsonSerializer::Serialize(Workspace.ToSharedRef(),TJsonWriterFactory<>::Create(&Before));
 TestTrue(TEXT("Open marks selected"),VFXForgeReviewLabBridge::SelectMarks(Workspace,TEXT("effect"),false,0,32,Out));
 TestEqual(TEXT("Only open by default"),Out->GetArrayField(TEXT("marks")).Num(),1);
 TestFalse(TEXT("No workspace mutation"),Out->GetBoolField(TEXT("workspace_written")));
 TestFalse(TEXT("No visual approval"),Out->GetBoolField(TEXT("visual_approval_granted")));
 TestTrue(TEXT("Reviewed included only explicitly"),VFXForgeReviewLabBridge::SelectMarks(Workspace,TEXT("effect"),true,1,1,Out));
 TestEqual(TEXT("One exact page"),Out->GetArrayField(TEXT("marks")).Num(),1);
 TestEqual(TEXT("Page preserves fixed identity"),Out->GetArrayField(TEXT("marks"))[0]->AsObject()->GetStringField(TEXT("id")),FString(TEXT("b")));
 TestTrue(TEXT("More records not an analysis limitation"),Out->GetBoolField(TEXT("has_more")));
 TestFalse(TEXT("Missing effect refused"),VFXForgeReviewLabBridge::SelectMarks(Workspace,TEXT("missing"),false,0,32,Out));
 TestFalse(TEXT("Oversized page refused"),VFXForgeReviewLabBridge::SelectMarks(Workspace,TEXT("effect"),false,0,101,Out));
 TestFalse(TEXT("Negative offset refused"),VFXForgeReviewLabBridge::SelectMarks(Workspace,TEXT("effect"),false,-1,32,Out));
 FString After;FJsonSerializer::Serialize(Workspace.ToSharedRef(),TJsonWriterFactory<>::Create(&After));TestEqual(TEXT("Whole workspace preserved"),After,Before);
 Workspace->SetNumberField(TEXT("revision"),1.5);TestFalse(TEXT("Fractional revision not a checkpoint"),VFXForgeReviewLabBridge::SelectMarks(Workspace,TEXT("effect"),false,0,32,Out));
 FVFXForgeToolRegistry Registry;VFXForgeReviewLabBridge::RegisterTools(Registry);
 const auto Description=Registry.DescribeToolset(TEXT("VFXReview"));
 for(const auto& V:Description->GetArrayField(TEXT("tools"))){const auto Tool=V->AsObject();const auto Name=Tool->GetStringField(TEXT("name"));TestEqual(TEXT("Push/fix/checkpoint writes remain gated"),Tool->GetBoolField(TEXT("requires_knowledge_gate")),Name==TEXT("push_review_lab_capture")||Name==TEXT("mark_review_lab_fix")||Name==TEXT("create_review_asset_checkpoint")||Name==TEXT("restore_review_asset_checkpoint"));}
 auto Input=MakeShared<FJsonObject>();Input->SetStringField(TEXT("effect_id"),TEXT("effect"));
 TestFalse(TEXT("Unauthenticated native invocation refused"),Registry.ExecuteTool(TEXT("VFXReview"),TEXT("get_review_lab_marks"),Input,Out));
 TestEqual(TEXT("Scope refusal before any HTTP"),Out->GetStringField(TEXT("error_code")),FString(TEXT("REVIEW_SCOPE_REQUIRED")));
 VFXForgeReviewLabBridge::Shutdown();
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReviewLabAttachTest,"VFXForge.ReviewLab.CaptureAttachmentContract",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReviewLabAttachTest::RunTest(const FString&)
{
 TSharedPtr<FJsonObject> Workspace,Capture,Imported,Out;
 FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(TEXT("{\"revision\":3,\"data\":{\"effects\":[{\"id\":\"effect\",\"sequences\":[],\"marks\":[{\"id\":\"open\",\"status\":\"open\"},{\"id\":\"accepted\",\"status\":\"accepted\"}]}]}}")),Workspace);
 FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(TEXT("{\"exposure_fixed\":true,\"random_seed_offset_locked\":true,\"source_revision_unchanged\":true,\"source_revision\":\"fixture-revision\",\"camera_location\":{\"x\":10},\"random_seed_offset\":17,\"frames\":[{\"simulation_age\":0.1},{\"simulation_age\":0.2},{\"simulation_age\":0.3}]}")),Capture);
 FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(TEXT("{\"id\":\"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee\",\"name\":\"Native contract fixture\",\"frames\":[{\"t\":0.1},{\"t\":0.2},{\"t\":0.3}]}")),Imported);
 FString Before;FJsonSerializer::Serialize(Workspace.ToSharedRef(),TJsonWriterFactory<>::Create(&Before));
 TestTrue(TEXT("Source-proven locked capture attached"),VFXForgeReviewLabBridge::AttachCapture(Workspace,TEXT("effect"),3,Capture,Imported,Out));
 const auto Effect=Out->GetObjectField(TEXT("data"))->GetArrayField(TEXT("effects"))[0]->AsObject();
 TestEqual(TEXT("One render sequence"),Effect->GetArrayField(TEXT("sequences")).Num(),1);
 const auto Provenance=Effect->GetArrayField(TEXT("sequences"))[0]->AsObject()->GetObjectField(TEXT("forgeCapture"));
 TestEqual(TEXT("Camera retained"),Provenance->GetObjectField(TEXT("camera_location"))->GetNumberField(TEXT("x")),10.0);
 TestEqual(TEXT("Seed retained"),Provenance->GetNumberField(TEXT("random_seed_offset")),17.0);
 TestFalse(TEXT("Raw frame paths not duplicated into workspace"),Provenance->HasField(TEXT("frames")));
 TestEqual(TEXT("Open mark untouched"),Effect->GetArrayField(TEXT("marks"))[0]->AsObject()->GetStringField(TEXT("status")),FString(TEXT("open")));
 TestEqual(TEXT("Accepted mark untouched"),Effect->GetArrayField(TEXT("marks"))[1]->AsObject()->GetStringField(TEXT("status")),FString(TEXT("accepted")));
 FString After;FJsonSerializer::Serialize(Workspace.ToSharedRef(),TJsonWriterFactory<>::Create(&After));TestEqual(TEXT("Caller snapshot never mutated"),After,Before);
 auto Attached=Out;
 TestEqual(TEXT("Legacy attachment never manufactures hash proof"),Provenance->GetStringField(TEXT("frame_identity_status")),FString(TEXT("legacy_hashes_unavailable")));
 for(int32 I=0;I<3;++I){Capture->GetArrayField(TEXT("frames"))[I]->AsObject()->SetStringField(TEXT("png_sha256"),FString::ChrN(64,TEXT('a')));Imported->GetArrayField(TEXT("frames"))[I]->AsObject()->SetStringField(TEXT("file"),FString::Printf(TEXT("%06d.png"),I));}
 TestTrue(TEXT("Attachment retains sanitized declared hashes"),VFXForgeReviewLabBridge::AttachCapture(Workspace,TEXT("effect"),3,Capture,Imported,Out));const auto NewProof=Out->GetObjectField(TEXT("data"))->GetArrayField(TEXT("effects"))[0]->AsObject()->GetArrayField(TEXT("sequences"))[0]->AsObject()->GetObjectField(TEXT("forgeCapture"));TestEqual(TEXT("Three preserved identities"),NewProof->GetArrayField(TEXT("frame_identity")).Num(),3);TestEqual(TEXT("Pure JSON does not certify actual import bytes"),NewProof->GetStringField(TEXT("frame_identity_status")),FString(TEXT("declared_capture_hashes")));
 for(const auto& Frame:Capture->GetArrayField(TEXT("frames")))Frame->AsObject()->RemoveField(TEXT("png_sha256"));
 TestFalse(TEXT("Duplicate sequence refused"),VFXForgeReviewLabBridge::AttachCapture(Attached,TEXT("effect"),3,Capture,Imported,Out));
 TestFalse(TEXT("Stale revision refused"),VFXForgeReviewLabBridge::AttachCapture(Workspace,TEXT("effect"),2,Capture,Imported,Out));
 Imported->GetArrayField(TEXT("frames"))[1]->AsObject()->SetNumberField(TEXT("t"),0.21);
 TestFalse(TEXT("Timing mismatch refused"),VFXForgeReviewLabBridge::AttachCapture(Workspace,TEXT("effect"),3,Capture,Imported,Out));
 Imported->GetArrayField(TEXT("frames"))[1]->AsObject()->SetNumberField(TEXT("t"),0.2);
 Capture->SetBoolField(TEXT("exposure_fixed"),false);
 TestFalse(TEXT("Auto exposure refused"),VFXForgeReviewLabBridge::AttachCapture(Workspace,TEXT("effect"),3,Capture,Imported,Out));
 Capture->SetBoolField(TEXT("exposure_fixed"),true);Capture->SetBoolField(TEXT("random_seed_offset_locked"),false);
 TestFalse(TEXT("Unlocked seed refused"),VFXForgeReviewLabBridge::AttachCapture(Workspace,TEXT("effect"),3,Capture,Imported,Out));
 Capture->SetBoolField(TEXT("random_seed_offset_locked"),true);
 const auto OriginalEffect=Workspace->GetObjectField(TEXT("data"))->GetArrayField(TEXT("effects"))[0]->AsObject();
 OriginalEffect->SetStringField(TEXT("sequences"),TEXT("invalid"));
 TestFalse(TEXT("Malformed sequences fail closed"),VFXForgeReviewLabBridge::AttachCapture(Workspace,TEXT("effect"),3,Capture,Imported,Out));
 OriginalEffect->SetArrayField(TEXT("sequences"),{MakeShared<FJsonValueObject>(MakeShared<FJsonObject>())});
 TestFalse(TEXT("Missing sequence identity fails closed"),VFXForgeReviewLabBridge::AttachCapture(Workspace,TEXT("effect"),3,Capture,Imported,Out));
 TArray<TSharedPtr<FJsonValue>> Full;
 for(int32 I=0;I<200;++I){auto S=MakeShared<FJsonObject>();S->SetStringField(TEXT("id"),FGuid::NewGuid().ToString());Full.Add(MakeShared<FJsonValueObject>(S));}
 OriginalEffect->SetArrayField(TEXT("sequences"),Full);
 TestFalse(TEXT("200-sequence cap preserved"),VFXForgeReviewLabBridge::AttachCapture(Workspace,TEXT("effect"),3,Capture,Imported,Out));
 FString Reason;TestFalse(TEXT("Native fixture cannot fabricate MCP capture ownership"),VFXForgeReviewLabBridge::RememberCapture(Capture,TEXT("unused"),Reason));
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReviewLabFixTest,"VFXForge.ReviewLab.MarkFixedContract",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReviewLabFixTest::RunTest(const FString&)
{
 TSharedPtr<FJsonObject> W,Out;
 FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(TEXT("{\"revision\":3,\"data\":{\"effects\":[{\"id\":\"effect\",\"sequences\":[{\"id\":\"candidate\",\"role\":\"render\",\"forgeCapture\":{\"system_path\":\"/Game/Fixture.Fixture\",\"source_revision\":\"r1\",\"exposure_fixed\":true,\"random_seed_offset_locked\":true}}],\"marks\":[{\"id\":\"open\",\"sequenceId\":\"baseline\",\"status\":\"open\",\"text\":\"keep observation\",\"reviewNote\":\"keep reviewer note\"},{\"id\":\"accepted\",\"sequenceId\":\"baseline\",\"status\":\"accepted\"}]}]}}")),W);
 FString Before;FJsonSerializer::Serialize(W.ToSharedRef(),TJsonWriterFactory<>::Create(&Before));
 auto Apply=[&](const FString& Mark,const FString& Revision,double Expected=3){return VFXForgeReviewLabBridge::MarkFixed(W,TEXT("effect"),Mark,TEXT("candidate"),Expected,TEXT("/Game/Fixture.Fixture"),Revision,TEXT("Changed causal group; needs human review"),TEXT("2026-10-14T00:00:00Z"),Out);};
 TestTrue(TEXT("Open mark becomes fixed"),Apply(TEXT("open"),TEXT("r1")));
 const auto Marks=Out->GetObjectField(TEXT("data"))->GetArrayField(TEXT("effects"))[0]->AsObject()->GetArrayField(TEXT("marks"));
 const auto Fixed=Marks[0]->AsObject();TestEqual(TEXT("Fixed, never accepted"),Fixed->GetStringField(TEXT("status")),FString(TEXT("fixed")));
 TestEqual(TEXT("Candidate linked"),Fixed->GetStringField(TEXT("fixedSequenceId")),FString(TEXT("candidate")));
 TestEqual(TEXT("Original observation retained"),Fixed->GetStringField(TEXT("text")),FString(TEXT("keep observation")));
 TestEqual(TEXT("Reviewer note untouched"),Fixed->GetStringField(TEXT("reviewNote")),FString(TEXT("keep reviewer note")));
 TestEqual(TEXT("Accepted mark untouched"),Marks[1]->AsObject()->GetStringField(TEXT("status")),FString(TEXT("accepted")));
 TestFalse(TEXT("No visual approval"),Fixed->GetObjectField(TEXT("forgeFixEvidence"))->GetBoolField(TEXT("visual_approval_granted")));
 FString After;FJsonSerializer::Serialize(W.ToSharedRef(),TJsonWriterFactory<>::Create(&After));TestEqual(TEXT("Input snapshot unchanged"),After,Before);
 TestFalse(TEXT("Accepted mark cannot be overwritten"),Apply(TEXT("accepted"),TEXT("r1")));
 TestFalse(TEXT("Missing mark refused"),Apply(TEXT("missing"),TEXT("r1")));
 TestFalse(TEXT("Stale workspace refused"),Apply(TEXT("open"),TEXT("r1"),2));
 TestFalse(TEXT("Asset revision mismatch refused"),Apply(TEXT("open"),TEXT("r2")));
 const auto E=W->GetObjectField(TEXT("data"))->GetArrayField(TEXT("effects"))[0]->AsObject();
 const auto M=E->GetArrayField(TEXT("marks"))[0]->AsObject();M->SetStringField(TEXT("sequenceId"),TEXT("candidate"));
 TestFalse(TEXT("Baseline cannot be its own fix"),Apply(TEXT("open"),TEXT("r1")));
 M->SetStringField(TEXT("sequenceId"),TEXT("baseline"));M->SetStringField(TEXT("status"),TEXT("fixed"));
 TestFalse(TEXT("Existing fixed mark cannot be replaced"),Apply(TEXT("open"),TEXT("r1")));
 M->SetStringField(TEXT("status"),TEXT("open"));E->SetArrayField(TEXT("marks"),{MakeShared<FJsonValueObject>(M),MakeShared<FJsonValueObject>(M)});
 TestFalse(TEXT("Duplicate mark identity refused"),Apply(TEXT("open"),TEXT("r1")));
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReviewLabPartialReceiptTest,"VFXForge.ReviewLab.PartialWriteReceiptContract",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReviewLabPartialReceiptTest::RunTest(const FString&)
{
 auto R=MakeShared<FJsonObject>();R->SetBoolField(TEXT("success"),false);R->SetStringField(TEXT("error_code"),TEXT("REVIEW_HTTP_FAILED"));R->SetStringField(TEXT("orphan_sequence_id"),TEXT("old-misleading-label"));
 VFXForgeReviewLabBridge::AnnotateFailedWrite(R,false,true,TEXT("imported"));
 TestTrue(TEXT("Lost response remains uncertain"),R->GetBoolField(TEXT("write_outcome_uncertain")));
 TestEqual(TEXT("Attachment is unknown, not orphan"),R->GetStringField(TEXT("attachment_status")),FString(TEXT("unknown")));
 TestFalse(TEXT("No orphan claim when commit may have happened"),R->HasField(TEXT("orphan_sequence_id")));
 TestEqual(TEXT("Imported identity retained"),R->GetStringField(TEXT("imported_sequence_id")),FString(TEXT("imported")));
 TestFalse(TEXT("No success after partial write"),R->GetBoolField(TEXT("success")));
 TestEqual(TEXT("Original error code preserved"),R->GetStringField(TEXT("error_code")),FString(TEXT("REVIEW_HTTP_FAILED")));
 auto Known=MakeShared<FJsonObject>();VFXForgeReviewLabBridge::AnnotateFailedWrite(Known,false,false,TEXT("orphan"));
 TestFalse(TEXT("Confirmed refusal not unknown"),Known->GetBoolField(TEXT("write_outcome_uncertain")));
 TestEqual(TEXT("Confirmed unattached import is orphan"),Known->GetStringField(TEXT("orphan_sequence_id")),FString(TEXT("orphan")));
 auto Mark=MakeShared<FJsonObject>();VFXForgeReviewLabBridge::AnnotateFailedWrite(Mark,true,true,TEXT("existing"));
 TestFalse(TEXT("Mark update never makes existing sequence an orphan"),Mark->HasField(TEXT("orphan_sequence_id")));
 TestEqual(TEXT("Mark uncertainty explicit"),Mark->GetStringField(TEXT("mark_write_status")),FString(TEXT("unknown")));
 TestEqual(TEXT("Existing candidate identity retained"),Mark->GetStringField(TEXT("sequence_id")),FString(TEXT("existing")));
 auto NoId=MakeShared<FJsonObject>();VFXForgeReviewLabBridge::AnnotateFailedWrite(NoId,false,true,TEXT(""));
 TestFalse(TEXT("Missing imported identity not fabricated"),NoId->HasField(TEXT("imported_sequence_id")));
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReviewLabJobAccessTest,"VFXForge.ReviewLab.JobAccessContract",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReviewLabJobAccessTest::RunTest(const FString&)
{
 using namespace VFXForgeReviewLabBridge;
 TestEqual(TEXT("Unauthenticated caller refused"),JobAccessError(TEXT("owner"),TEXT(""),100,90,true),FString(TEXT("REVIEW_SCOPE_REQUIRED")));
 TestEqual(TEXT("Different client refused"),JobAccessError(TEXT("server:client1"),TEXT("server:client2"),100,90,true),FString(TEXT("REVIEW_JOB_WRONG_SESSION")));
 TestEqual(TEXT("Different server generation refused"),JobAccessError(TEXT("old:client1"),TEXT("new:client1"),100,90,true),FString(TEXT("REVIEW_JOB_WRONG_SESSION")));
 TestTrue(TEXT("Before exact expiry valid"),JobAccessError(TEXT("owner"),TEXT("owner"),699.999,100,true).IsEmpty());
 TestEqual(TEXT("Exact600 seconds expired before renewal"),JobAccessError(TEXT("owner"),TEXT("owner"),700,100,true),FString(TEXT("REVIEW_JOB_EXPIRED")));
 TestEqual(TEXT("Late poll cannot revive"),JobAccessError(TEXT("owner"),TEXT("owner"),701,100,true),FString(TEXT("REVIEW_JOB_EXPIRED")));
 TestTrue(TEXT("Previously valid activity extends retention"),JobAccessError(TEXT("owner"),TEXT("owner"),700,650,true).IsEmpty());
 TestTrue(TEXT("Pending job not silently deleted as completed"),JobAccessError(TEXT("owner"),TEXT("owner"),701,100,false).IsEmpty());
 TestEqual(TEXT("Clock regression fails closed"),JobAccessError(TEXT("owner"),TEXT("owner"),99,100,true),FString(TEXT("REVIEW_JOB_EXPIRED")));
 TestEqual(TEXT("Empty owner never valid"),JobAccessError(TEXT(""),TEXT("owner"),100,90,true),FString(TEXT("REVIEW_JOB_WRONG_SESSION")));
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReviewLabFixSourceTest,"VFXForge.ReviewLab.FixSourceRevisionContract",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReviewLabFixSourceTest::RunTest(const FString&)
{
 using namespace VFXForgeReviewLabBridge;
 TStrongObjectPtr<UPackage> Package(CreatePackage(*(TEXT("/Game/ReviewFixSource_")+FGuid::NewGuid().ToString(EGuidFormats::Digits))));
 TStrongObjectPtr<UNiagaraSystem> System(NewObject<UNiagaraSystem>(Package.Get(),TEXT("Fixture"),RF_Public|RF_Standalone));
 UNiagaraSystemFactoryNew::InitializeSystem(System.Get(),true);
 const FNiagaraVariable Variable(FNiagaraTypeDefinition::GetFloatDef(),TEXT("User.RevisionProbe"));auto& Store=System->GetExposedParameters();Store.AddParameter(Variable);float Original=1;Store.SetParameterData(reinterpret_cast<uint8*>(&Original),Variable,false);
 System->RequestCompile(false);System->WaitForCompilationComplete(false,false);Package->SetDirtyFlag(false);
 FString Before;TSharedPtr<FJsonObject> Result;
 if(!TestTrue(TEXT("Actual native source fingerprint"),VFXForgeNiagaraStackAudit::CaptureSourceRevision(*System.Get(),Before)))return false;
 TestTrue(TEXT("Unchanged source before POST accepted"),CheckFixSource(System->GetPathName(),Before,false,Result));
 TestTrue(TEXT("Unchanged source after verified write accepted"),CheckFixSource(System->GetPathName(),Before,true,Result));
 float Changed=99;Store.SetParameterData(reinterpret_cast<uint8*>(&Changed),Variable,false);Package->SetDirtyFlag(true);
 TestFalse(TEXT("Actual native default change refuses before POST"),CheckFixSource(System->GetPathName(),Before,false,Result));
 TestEqual(TEXT("Existing stale-source code retained"),Result->GetStringField(TEXT("error_code")),FString(TEXT("REVIEW_FIX_ASSET_STALE")));
 TestEqual(TEXT("No write issued receipt"),Result->GetStringField(TEXT("mark_write_status")),FString(TEXT("not_issued")));
 TestFalse(TEXT("Prewrite not claimed persisted"),Result->GetBoolField(TEXT("workspace_written")));
 TestFalse(TEXT("Actual source change after verified write refuses successful fix"),CheckFixSource(System->GetPathName(),Before,true,Result));
 TestTrue(TEXT("Already verified write not falsely undone"),Result->GetBoolField(TEXT("workspace_written")));
 TestEqual(TEXT("Verified mark write distinguished from unknown"),Result->GetStringField(TEXT("mark_write_status")),FString(TEXT("verified")));
 TestFalse(TEXT("Known write is not uncertain"),Result->GetBoolField(TEXT("write_outcome_uncertain")));
 TestFalse(TEXT("Stale source explicit"),Result->GetBoolField(TEXT("asset_revision_still_current")));
 TestFalse(TEXT("No visual approval"),Result->GetBoolField(TEXT("visual_approval_granted")));
 TestNotEqual(TEXT("Observed new fingerprint differs"),Result->GetStringField(TEXT("current_source_revision")),Before);
 const uint8* Data=Store.GetParameterData(Variable);TestTrue(TEXT("Guard does not restore or overwrite intervening user edit"),Data&&FMemory::Memcmp(Data,&Changed,sizeof(Changed))==0);TestTrue(TEXT("Guard preserves dirty state"),Package->IsDirty());
 TestFalse(TEXT("Missing loaded source refuses"),CheckFixSource(TEXT("/Game/MissingReviewFixture.Fixture"),Before,false,Result));
 TestFalse(TEXT("Empty expected fingerprint refuses"),CheckFixSource(System->GetPathName(),TEXT(""),false,Result));
 System->ClearFlags(RF_Public|RF_Standalone);AddInfo(TEXT("Native source/receipt contract; no HTTP race injection or live MCP acceptance claimed."));return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReviewLabCheckpointLinkTest,"VFXForge.ReviewLab.MarkCheckpointLinkContract",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReviewLabCheckpointLinkTest::RunTest(const FString&)
{
 using namespace VFXForgeReviewLabBridge;
 auto Checkpoint=MakeShared<FJsonObject>();const FString Id=FGuid::NewGuid().ToString(EGuidFormats::Digits);
 Checkpoint->SetStringField(TEXT("checkpoint_id"),Id);Checkpoint->SetStringField(TEXT("state"),TEXT("ready"));Checkpoint->SetBoolField(TEXT("backup_hash_verified"),true);Checkpoint->SetStringField(TEXT("asset_path"),TEXT("/Game/Fixture.Fixture"));Checkpoint->SetStringField(TEXT("baseline_sha256"),FString::ChrN(64,TEXT('a')));Checkpoint->SetStringField(TEXT("created_at_utc"),TEXT("2026-10-14T00:00:00Z"));
 TSharedPtr<FJsonObject> W,Out;FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(TEXT("{\"revision\":3,\"data\":{\"effects\":[{\"id\":\"effect\",\"sequences\":[{\"id\":\"candidate\",\"role\":\"render\",\"forgeCapture\":{\"system_path\":\"/Game/Fixture.Fixture\",\"source_revision\":\"r1\",\"exposure_fixed\":true,\"random_seed_offset_locked\":true,\"captured_at_utc\":\"2026-10-14T00:01:00Z\"}}],\"marks\":[{\"id\":\"open\",\"sequenceId\":\"baseline\",\"status\":\"open\",\"text\":\"keep user observation\"}]}]}}")),W);
 auto Apply=[&](const TSharedPtr<FJsonObject>& CP){return MarkFixed(W,TEXT("effect"),TEXT("open"),TEXT("candidate"),3,TEXT("/Game/Fixture.Fixture"),TEXT("r1"),TEXT("Synthetic checkpoint transport test, not user approval"),TEXT("2026-10-14T00:02:00Z"),Out,CP);};
 TestTrue(TEXT("Legacy call remains compatible"),Apply(nullptr));
 auto Evidence=Out->GetObjectField(TEXT("data"))->GetArrayField(TEXT("effects"))[0]->AsObject()->GetArrayField(TEXT("marks"))[0]->AsObject()->GetObjectField(TEXT("forgeFixEvidence"));TestFalse(TEXT("Legacy source hash is not a backup"),Evidence->GetBoolField(TEXT("durable_checkpoint_linked")));
 TestTrue(TEXT("Verified baseline links to fixed receipt"),Apply(Checkpoint));
 const auto Mark=Out->GetObjectField(TEXT("data"))->GetArrayField(TEXT("effects"))[0]->AsObject()->GetArrayField(TEXT("marks"))[0]->AsObject();Evidence=Mark->GetObjectField(TEXT("forgeFixEvidence"));
 TestEqual(TEXT("Agent only marks fixed"),Mark->GetStringField(TEXT("status")),FString(TEXT("fixed")));TestTrue(TEXT("Durable link explicit"),Evidence->GetBoolField(TEXT("durable_checkpoint_linked")));TestEqual(TEXT("Actual baseline identity carried"),Evidence->GetObjectField(TEXT("baseline_checkpoint"))->GetStringField(TEXT("checkpoint_id")),Id);TestTrue(TEXT("Restoration requires unloaded target"),Evidence->GetObjectField(TEXT("baseline_checkpoint"))->GetBoolField(TEXT("restore_requires_unloaded_package")));TestFalse(TEXT("No art approval"),Evidence->GetBoolField(TEXT("visual_approval_granted")));
 Checkpoint->SetStringField(TEXT("asset_path"),TEXT("/Game/Other.Other"));TestFalse(TEXT("Wrong asset checkpoint refused"),Apply(Checkpoint));Checkpoint->SetStringField(TEXT("asset_path"),TEXT("/Game/Fixture.Fixture"));
 Checkpoint->SetBoolField(TEXT("backup_hash_verified"),false);TestFalse(TEXT("Unverified backup refused"),Apply(Checkpoint));Checkpoint->SetBoolField(TEXT("backup_hash_verified"),true);
 Checkpoint->SetStringField(TEXT("state"),TEXT("preparing"));TestFalse(TEXT("Incomplete baseline refused"),Apply(Checkpoint));Checkpoint->SetStringField(TEXT("state"),TEXT("ready"));
 Checkpoint->SetStringField(TEXT("created_at_utc"),TEXT("2026-10-14T00:03:00Z"));TestFalse(TEXT("Checkpoint after capture cannot masquerade as earlier baseline"),Apply(Checkpoint));Checkpoint->SetStringField(TEXT("created_at_utc"),TEXT("bad time"));TestFalse(TEXT("Unparseable chronology refused"),Apply(Checkpoint));Checkpoint->SetStringField(TEXT("created_at_utc"),TEXT("2026-10-14T00:00:00Z"));
 Checkpoint->SetStringField(TEXT("baseline_sha256"),FString::ChrN(64,TEXT('z')));TestFalse(TEXT("Nonhex hash refused"),Apply(Checkpoint));
 TestEqual(TEXT("Input workspace open mark retained"),W->GetObjectField(TEXT("data"))->GetArrayField(TEXT("effects"))[0]->AsObject()->GetArrayField(TEXT("marks"))[0]->AsObject()->GetStringField(TEXT("status")),FString(TEXT("open")));
 AddInfo(TEXT("Pure metadata contract only; native disk reinspection and actual MCP mark-write linkage require separate integration evidence."));return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReviewPreservationPlanTest,"VFXForge.ReviewLab.PreservationPlanContract",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReviewPreservationPlanTest::RunTest(const FString&)
{
 TSharedPtr<FJsonObject> W,Out;FString Error;
 FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(TEXT("{\"revision\":9,\"data\":{\"effects\":[{\"id\":\"fx\",\"sequences\":[{\"id\":\"original\",\"role\":\"render\",\"onset\":0.1},{\"id\":\"fix\",\"role\":\"render\",\"onset\":0.2}],\"marks\":[{\"id\":\"open\",\"status\":\"open\"},{\"id\":\"accepted1\",\"status\":\"accepted\",\"sequenceId\":\"original\",\"fixedSequenceId\":\"fix\",\"frame\":4,\"t\":0.3,\"region\":{\"x\":0.1,\"y\":0.2,\"w\":0.3,\"h\":0.4}},{\"id\":\"accepted2\",\"status\":\"accepted\",\"sequenceId\":\"original\",\"fixedSequenceId\":null,\"frame\":5,\"t\":0.7,\"region\":null}]}]}}")),W);
 FString Before,After;FJsonSerializer::Serialize(W.ToSharedRef(),TJsonWriterFactory<>::Create(&Before));
 if(!TestTrue(TEXT("Existing marks reader builds optional independent plan"),VFXForgeReviewLabBridge::SelectMarks(W,TEXT("fx"),false,0,1,Out,true,0.4)))return false;
 TestEqual(TEXT("Legacy open page still one"),Out->GetArrayField(TEXT("marks")).Num(),1);auto P=Out->GetObjectField(TEXT("preservation_plan"));TestEqual(TEXT("All accepted counted, not open page"),P->GetNumberField(TEXT("total_accepted")),2.0);TestTrue(TEXT("Plan has own next page"),P->GetBoolField(TEXT("has_more")));TestEqual(TEXT("Revision bound"),P->GetNumberField(TEXT("workspace_revision")),9.0);auto R=P->GetArrayField(TEXT("obligations"))[0]->AsObject();TestEqual(TEXT("Approved fix render chosen, not original"),R->GetStringField(TEXT("baseline_sequence_id")),FString(TEXT("fix")));TestTrue(TEXT("Baseline t+onset0.5"),FMath::IsNearlyEqual(R->GetNumberField(TEXT("baseline_sample_age_seconds")),0.5,1.e-9));TestTrue(TEXT("Candidate t+explicit onset0.7"),FMath::IsNearlyEqual(R->GetNumberField(TEXT("candidate_sample_age_seconds")),0.7,1.e-9));TestFalse(TEXT("No preservation certificate"),P->GetBoolField(TEXT("preservation_verified")));TestFalse(TEXT("No invented baseline PNG proof"),R->GetBoolField(TEXT("baseline_png_verified")));TestEqual(TEXT("ROI retained normalized"),R->GetObjectField(TEXT("normalized_region"))->GetNumberField(TEXT("w")),0.3);
 TestTrue(TEXT("Second page"),VFXForgeReviewLabBridge::SelectMarks(W,TEXT("fx"),false,1,1,Out,true,0));P=Out->GetObjectField(TEXT("preservation_plan"));R=P->GetArrayField(TEXT("obligations"))[0]->AsObject();TestEqual(TEXT("Accepted original chosen when no fix"),R->GetStringField(TEXT("baseline_sequence_id")),FString(TEXT("original")));TestTrue(TEXT("Null ROI is full frame, not missing"),R->GetField<EJson::Null>(TEXT("normalized_region")).IsValid());TestFalse(TEXT("No next page"),P->GetBoolField(TEXT("has_more")));TestEqual(TEXT("Open page empty does not hide approved obligations"),Out->GetArrayField(TEXT("marks")).Num(),0);
 FJsonSerializer::Serialize(W.ToSharedRef(),TJsonWriterFactory<>::Create(&After));TestEqual(TEXT("Workspace preserved"),After,Before);
 auto E=W->GetObjectField(TEXT("data"))->GetArrayField(TEXT("effects"))[0]->AsObject();auto A=E->GetArrayField(TEXT("marks"))[1]->AsObject();A->SetStringField(TEXT("fixedSequenceId"),TEXT("missing"));TestTrue(TEXT("Missing baseline remains explicit unresolved row"),VFXForgeReviewLabBridge::SelectMarks(W,TEXT("fx"),false,0,1,Out,true,0));P=Out->GetObjectField(TEXT("preservation_plan"));TestEqual(TEXT("Global unresolved across all marks"),P->GetNumberField(TEXT("total_unresolved")),1.0);TestFalse(TEXT("No global timing certificate"),P->GetBoolField(TEXT("all_timing_and_regions_resolved")));
 A->SetStringField(TEXT("fixedSequenceId"),TEXT("fix"));A->GetObjectField(TEXT("region"))->SetNumberField(TEXT("w"),2);VFXForgeReviewLabBridge::SelectMarks(W,TEXT("fx"),false,1,1,Out,true,0);TestEqual(TEXT("Unresolved outside current page still counted"),Out->GetObjectField(TEXT("preservation_plan"))->GetNumberField(TEXT("total_unresolved")),1.0);
 A->SetStringField(TEXT("region"),TEXT("wrong-type"));TestTrue(TEXT("Wrong region type reports unresolved without native JSON ensure"),VFXForgeReviewLabBridge::SelectMarks(W,TEXT("fx"),false,0,32,Out,true,0));TestEqual(TEXT("Wrong region counted"),Out->GetObjectField(TEXT("preservation_plan"))->GetNumberField(TEXT("total_unresolved")),1.0);
 A->SetStringField(TEXT("id"),TEXT("open"));TestFalse(TEXT("Duplicate ID not silently chosen"),VFXForgeReviewLabBridge::SelectMarks(W,TEXT("fx"),false,0,32,Out,true,0));A->SetStringField(TEXT("id"),TEXT("accepted1"));TestFalse(TEXT("Invalid candidate onset"),VFXForgeReviewLabBridge::SelectMarks(W,TEXT("fx"),false,0,32,Out,true,-1));return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReviewPreservationGateTest,"VFXForge.ReviewLab.PreservationFixGateContract",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReviewPreservationGateTest::RunTest(const FString&)
{
 TSharedPtr<FJsonObject> Effect,Evidence;FString Error;TArray<VFXForgeSourceArt::FDependency> Files;
 FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(TEXT("{\"sequences\":[{\"id\":\"candidate\",\"role\":\"render\",\"onset\":0}],\"marks\":[]}")),Effect);
 TestTrue(TEXT("No accepted obligations means explicit empty computed set"),VFXForgeReviewPreservationGate::Compare(TEXT("unused"),Effect,TEXT("candidate"),Evidence,Files,Error));TestEqual(TEXT("Zero comparisons, not a visual pass"),Evidence->GetArrayField(TEXT("comparisons")).Num(),0);TestFalse(TEXT("Never declares art preserved"),Evidence->GetBoolField(TEXT("art_preserved")));
 auto Candidate=Effect->GetArrayField(TEXT("sequences"))[0]->AsObject();Candidate->SetStringField(TEXT("role"),TEXT("reference"));TestFalse(TEXT("Reference never used as writable candidate even with empty approvals"),VFXForgeReviewPreservationGate::Compare(TEXT("unused"),Effect,TEXT("candidate"),Evidence,Files,Error));Candidate->SetStringField(TEXT("role"),TEXT("render"));
 auto Mark=MakeShared<FJsonObject>();Mark->SetStringField(TEXT("id"),TEXT("approved"));Mark->SetStringField(TEXT("status"),TEXT("accepted"));Mark->SetStringField(TEXT("sequenceId"),TEXT("missing"));Mark->SetField(TEXT("fixedSequenceId"),MakeShared<FJsonValueNull>());Mark->SetNumberField(TEXT("frame"),1);Mark->SetNumberField(TEXT("t"),0.825);Mark->SetField(TEXT("region"),MakeShared<FJsonValueNull>());Effect->SetArrayField(TEXT("marks"),{MakeShared<FJsonValueObject>(Mark)});
 TestFalse(TEXT("Accepted unresolved baseline prevents fixed writer"),VFXForgeReviewPreservationGate::Compare(TEXT("unused"),Effect,TEXT("candidate"),Evidence,Files,Error));TestTrue(TEXT("Explicit refusal reason"),!Error.IsEmpty());TestFalse(TEXT("Missing candidate refused"),VFXForgeReviewPreservationGate::Compare(TEXT("unused"),Effect,TEXT("other"),Evidence,Files,Error));return true;
}
#endif
