#include "VFXForgeReviewLabBridge.h"
#include "VFXForgeReviewGate.h"
#include "VFXForgeCaptureNaming.h"
#include "VFXForgeReviewLabLauncher.h"
#include "VFXForgeMcpServer.h"
#include "VFXForgeMcpSettings.h"
#include "HTTPModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "SourceArt/VFXForgeSourceArtGate.h"
#include "VFXForgeNiagaraStackAudit.h"
#include "NiagaraSystem.h"
#include "VFXForgeReviewPackageCheckpoint.h"
#include "VFXForgeReviewPreservationPlan.h"
#include "VFXForgeReviewBaselineBinding.h"
#include "VFXForgeReviewFrameIdentity.h"
#include "VFXForgeReviewPreservationGate.h"

namespace VFXForgeReviewLabBridge
{
static bool Fail(TSharedPtr<FJsonObject>& Out,const FString& Code,const FString& Message)
{
 Out=MakeShared<FJsonObject>();Out->SetBoolField(TEXT("success"),false);Out->SetStringField(TEXT("error_code"),Code);Out->SetStringField(TEXT("error_message"),Message);return false;
}
FString JobAccessError(const FString& OwnerScope,const FString& RequestScope,double Now,double LastActivity,bool Completed)
{
 if(RequestScope.IsEmpty())return TEXT("REVIEW_SCOPE_REQUIRED");
 if(OwnerScope.IsEmpty()||OwnerScope!=RequestScope)return TEXT("REVIEW_JOB_WRONG_SESSION");
 if(!FMath::IsFinite(Now)||!FMath::IsFinite(LastActivity)||Now<LastActivity||(Completed&&Now-LastActivity>=600))return TEXT("REVIEW_JOB_EXPIRED");
 return FString();
}
void AnnotateFailedWrite(const TSharedPtr<FJsonObject>& Result,bool MarkUpdate,bool Uncertain,const FString& ImportedSequenceId)
{
 if(!Result)return;
 Result->SetBoolField(TEXT("write_outcome_uncertain"),Uncertain);
 Result->SetStringField(MarkUpdate?TEXT("mark_write_status"):TEXT("attachment_status"),Uncertain?TEXT("unknown"):TEXT("refused"));
 Result->RemoveField(TEXT("orphan_sequence_id"));
 if(!ImportedSequenceId.IsEmpty())Result->SetStringField(MarkUpdate?TEXT("sequence_id"):Uncertain?TEXT("imported_sequence_id"):TEXT("orphan_sequence_id"),ImportedSequenceId);
}
bool CheckPreservationFiles(const TArray<VFXForgeSourceArt::FDependency>& Files,bool Written,const FString& MarkId,const FString& SequenceId,double Revision,TSharedPtr<FJsonObject>& Result)
{
 VFXForgeSourceArt::FFailure Error;if(VFXForgeSourceArt::VerifySnapshot(Files,Error))return true;
 Fail(Result,TEXT("REVIEW_PRESERVATION_STALE"),Written?TEXT("Mark write verified, but comparison PNG bytes changed before readback. Inspect; no automatic rollback/retry."):TEXT("Comparison PNG bytes changed before POST; no mark write issued."));
 Result->SetBoolField(TEXT("workspace_written"),Written);Result->SetStringField(TEXT("mark_write_status"),Written?TEXT("verified"):TEXT("not_issued"));Result->SetBoolField(TEXT("write_outcome_uncertain"),false);Result->SetBoolField(TEXT("comparison_bytes_still_current"),false);Result->SetBoolField(TEXT("visual_approval_granted"),false);Result->SetStringField(TEXT("mark_id"),MarkId);Result->SetStringField(TEXT("sequence_id"),SequenceId);Result->SetNumberField(TEXT("revision"),Revision);Result->SetStringField(TEXT("file_check_detail"),Error.Detail);return false;
}
bool SelectMarks(const TSharedPtr<FJsonObject>& Workspace,const FString& EffectId,bool Reviewed,int32 Offset,int32 Limit,TSharedPtr<FJsonObject>& Out,bool IncludePreservationPlan,double CandidateOnsetSeconds)
{
 double Revision=0;const TSharedPtr<FJsonObject>* Data=nullptr;const TArray<TSharedPtr<FJsonValue>>* Effects=nullptr;
 if(!Workspace||!Workspace->TryGetNumberField(TEXT("revision"),Revision)||!FMath::IsFinite(Revision)||Revision<1||Revision>9007199254740991.0||Revision!=FMath::FloorToDouble(Revision)||!Workspace->TryGetObjectField(TEXT("data"),Data)||!(*Data)->TryGetArrayField(TEXT("effects"),Effects))return Fail(Out,TEXT("REVIEW_WORKSPACE_INVALID"),TEXT("Expected a versioned Review Lab workspace."));
 if(Offset<0||Limit<1||Limit>100)return Fail(Out,TEXT("INVALID_ARGUMENT"),TEXT("offset must be nonnegative; limit must be1..100."));
 TSharedPtr<FJsonObject> Effect;
 for(const auto& Value:*Effects){const auto E=Value->AsObject();FString Id;if(E&&E->TryGetStringField(TEXT("id"),Id)&&Id==EffectId){if(Effect)return Fail(Out,TEXT("REVIEW_EFFECT_AMBIGUOUS"),EffectId);Effect=E;}}
 if(!Effect)return Fail(Out,TEXT("REVIEW_EFFECT_NOT_FOUND"),EffectId);
 const TArray<TSharedPtr<FJsonValue>>* Marks=nullptr;TArray<TSharedPtr<FJsonValue>> Filtered,Page;
 if(Effect->HasField(TEXT("marks"))&&!Effect->TryGetArrayField(TEXT("marks"),Marks))return Fail(Out,TEXT("REVIEW_MARKS_INVALID"),TEXT("marks must be an array."));
 if(Marks){if(Marks->Num()>2000)return Fail(Out,TEXT("REVIEW_MARK_LIMIT"),TEXT("More than2000 marks; no records silently dropped."));
  for(const auto& V:*Marks){const auto M=V->AsObject();FString Status;if(!M||!M->TryGetStringField(TEXT("status"),Status)||(Status!=TEXT("open")&&Status!=TEXT("fixed")&&Status!=TEXT("accepted")))return Fail(Out,TEXT("REVIEW_MARKS_INVALID"),TEXT("Unknown mark status."));if(Reviewed||Status==TEXT("open"))Filtered.Add(V);}}
 TSharedPtr<FJsonObject> Preservation;
 if(IncludePreservationPlan){FString Error;if(!VFXForgeReviewPreservationPlan::Build(Effect,CandidateOnsetSeconds,Offset,Limit,Preservation,Error))return Fail(Out,TEXT("REVIEW_PRESERVATION_PLAN_INVALID"),Error);Preservation->SetNumberField(TEXT("workspace_revision"),Revision);}
 for(int32 I=Offset;I<Filtered.Num()&&Page.Num()<Limit;++I)Page.Add(Filtered[I]);
 Out=MakeShared<FJsonObject>();Out->SetBoolField(TEXT("success"),true);Out->SetNumberField(TEXT("revision"),Revision);Out->SetStringField(TEXT("effect_id"),EffectId);Out->SetArrayField(TEXT("marks"),Page);Out->SetNumberField(TEXT("total_matching"),Filtered.Num());Out->SetNumberField(TEXT("offset"),Offset);Out->SetBoolField(TEXT("has_more"),Offset+Page.Num()<Filtered.Num());Out->SetBoolField(TEXT("workspace_written"),false);Out->SetBoolField(TEXT("visual_approval_granted"),false);if(Preservation)Out->SetObjectField(TEXT("preservation_plan"),Preservation);return true;
}
struct FJob
{
 FString Id,Scope,Url,Directory,Effect;bool Reviewed=false,Preservation=false;int32 Offset=0,Limit=32;double Touched=0,CandidateOnset=0;
 bool Push=false,Fix=false;double ExpectedRevision=0;FString Token,SequenceDirectory,SequenceName,CaptureId,MarkId,FixNote,AssetPath,AssetRevision;
 TSharedPtr<FJsonObject> Capture,Workspace,Imported,Attachment,BaselineCheckpoint;
 FString BaselineCheckpointId;
 TArray<VFXForgeSourceArt::FDependency> Files;
 TArray<VFXForgeSourceArt::FDependency> ImportedFiles;
 TArray<VFXForgeSourceArt::FDependency> PreservationFiles;TSharedPtr<FJsonObject> PreservationEvidence;
 TSharedPtr<IHttpRequest,ESPMode::ThreadSafe> Request;TSharedPtr<FJsonObject> Result;
};
struct FCapture { FString Scope,Directory;double Touched=0;bool ImportAttempted=false;TSharedPtr<FJsonObject> Report;TArray<VFXForgeSourceArt::FDependency> Files; };
static TMap<FString,FCapture> Captures;
static TSharedPtr<FJsonObject> Clone(const TSharedPtr<FJsonObject>& Object)
{
 FString Text;TSharedPtr<FJsonObject> Copy;if(Object&&FJsonSerializer::Serialize(Object.ToSharedRef(),TJsonWriterFactory<>::Create(&Text)))FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Copy);return Copy;
}
bool RememberCapture(const TSharedPtr<FJsonObject>& Capture,const FString& Directory,FString& Reason)
{
 const FString Scope=FVFXForgeMcpServer::GetCurrentRequestScope();if(Scope.IsEmpty()){Reason=TEXT("No authenticated MCP scope; capture is not registered for push.");return false;}
 const double Now=FPlatformTime::Seconds();for(auto It=Captures.CreateIterator();It;++It)if(Now-It.Value().Touched>600)It.RemoveCurrent();
 if(Captures.Num()>=8){Reason=TEXT("Eight capture snapshots retained; no existing capture replaced. Retry capture after expiry.");return false;}
 FString Id;if(!Capture||!Capture->TryGetStringField(TEXT("capture_id"),Id)||Captures.Contains(Id)){Reason=TEXT("Invalid/duplicate capture identity.");return false;}
 const TArray<TSharedPtr<FJsonValue>>* Frames=nullptr;if(!Capture->TryGetArrayField(TEXT("frames"),Frames)||!Frames||Frames->Num()<3||Frames->Num()>30){Reason=TEXT("Expected3..30 capture frames.");return false;}
 FString CanonicalDirectory;
 if(!VFXForgeCaptureNaming::CanonicalCaptureDirectory(Directory,CanonicalDirectory)){Reason=TEXT("Capture directory not within canonical legacy review root or Forge/Effects/<Effect>/Captures/NN_Name layout.");return false;}
 FCapture Record;Record.Scope=Scope;Record.Directory=CanonicalDirectory;Record.Touched=Now;Record.Report=Clone(Capture);
 int64 Total=0;
 for(const auto& Value:*Frames)
 {
  FString Path,Canonical;const auto Frame=Value->AsObject();VFXForgeSourceArt::FFailure Error;VFXForgeSourceArt::FDependency File;
  if(!Frame||!Frame->TryGetStringField(TEXT("file_path"),Path)||!VFXForgeSourceArt::CanonicalPath(Path,Canonical)||!FPaths::IsUnderDirectory(Canonical,CanonicalDirectory)){Reason=TEXT("Frame escapes capture directory or is missing.");return false;}
  File.Requested=Path;File.Canonical=Canonical;File.Bytes=IFileManager::Get().FileSize(*Canonical);Total+=File.Bytes;
  if(File.Bytes<=0||Total>128*1024*1024||!VFXForgeSourceArt::HashFile(Canonical,File.SHA256,Error)){Reason=TEXT("Frame hash unavailable or total exceeds128MiB; no push snapshot registered.");return false;}
  if(!VFXForgeReviewFrameIdentity::HashMatches(Frame,File.SHA256,Reason))return false;
  Record.Files.Add(File);
 }
 Captures.Add(Id,MoveTemp(Record));Reason=TEXT("Session-owned snapshot expires after ten minutes. Not a durable asset checkpoint.");return true;
}
bool AttachCapture(const TSharedPtr<FJsonObject>& Workspace,const FString& EffectId,double ExpectedRevision,const TSharedPtr<FJsonObject>& Capture,const TSharedPtr<FJsonObject>& Imported,TSharedPtr<FJsonObject>& Out)
{
 TSharedPtr<FJsonObject> Marks;if(!SelectMarks(Workspace,EffectId,true,0,100,Marks)){Out=Marks;return false;}
 if(!FMath::IsFinite(ExpectedRevision)||ExpectedRevision<1||ExpectedRevision!=FMath::FloorToDouble(ExpectedRevision)||Marks->GetNumberField(TEXT("revision"))!=ExpectedRevision)return Fail(Out,TEXT("REVIEW_REVISION_CONFLICT"),TEXT("Workspace revision changed; no automatic retry."));
 bool Fixed=false,Seed=false,Unchanged=false;FString Revision;const TArray<TSharedPtr<FJsonValue>> *Frames=nullptr,*ImportedFrames=nullptr;FString Id,Name;FGuid ParsedId;
 if(!Capture||!Capture->TryGetBoolField(TEXT("exposure_fixed"),Fixed)||!Fixed||!Capture->TryGetBoolField(TEXT("random_seed_offset_locked"),Seed)||!Seed||!Capture->TryGetBoolField(TEXT("source_revision_unchanged"),Unchanged)||!Unchanged||!Capture->TryGetStringField(TEXT("source_revision"),Revision)||Revision.IsEmpty()||!Capture->TryGetArrayField(TEXT("frames"),Frames)||!Frames||!Imported||!Imported->TryGetArrayField(TEXT("frames"),ImportedFrames)||!ImportedFrames||Frames->Num()!=ImportedFrames->Num()||Frames->Num()<3||!Imported->TryGetStringField(TEXT("id"),Id)||!FGuid::Parse(Id,ParsedId)||!Imported->TryGetStringField(TEXT("name"),Name)||Name.TrimStartAndEnd().IsEmpty())return Fail(Out,TEXT("REVIEW_CAPTURE_INVALID"),TEXT("Locked source-proven capture and matching imported sequence required."));
 for(int32 I=0;I<Frames->Num();++I){double A=0,B=0;const auto F=(*Frames)[I]->AsObject(),G=(*ImportedFrames)[I]->AsObject();if(!F||!G||!F->TryGetNumberField(TEXT("simulation_age"),A)||!G->TryGetNumberField(TEXT("t"),B)||!FMath::IsFinite(A)||!FMath::IsFinite(B)||!FMath::IsNearlyEqual(A,B,1.e-6))return Fail(Out,TEXT("REVIEW_TIMING_MISMATCH"),TEXT("Imported frame timing differs from capture; no attachment."));}
 Out=Clone(Workspace);if(!Out)return Fail(Out,TEXT("REVIEW_WORKSPACE_INVALID"),TEXT("Could not snapshot workspace."));
 TArray<TSharedPtr<FJsonValue>> FrameIdentities;FString IdentityError;if(!VFXForgeReviewFrameIdentity::Describe(Capture,Imported,FrameIdentities,IdentityError))return Fail(Out,TEXT("REVIEW_FRAME_IDENTITY_INVALID"),IdentityError);
 for(const auto& Value:Out->GetObjectField(TEXT("data"))->GetArrayField(TEXT("effects")))
 {
  const auto Effect=Value->AsObject();if(Effect->GetStringField(TEXT("id"))!=EffectId)continue;
  TArray<TSharedPtr<FJsonValue>> Sequences;const TArray<TSharedPtr<FJsonValue>>* Existing=nullptr;if(Effect->HasField(TEXT("sequences"))){if(!Effect->TryGetArrayField(TEXT("sequences"),Existing)||!Existing)return Fail(Out,TEXT("REVIEW_SEQUENCES_INVALID"),TEXT("sequences must be an array."));Sequences=*Existing;}
  if(Sequences.Num()>=200)return Fail(Out,TEXT("REVIEW_SEQUENCE_LIMIT"),TEXT("Effect already has200 sequences."));
  for(const auto& V:Sequences){const auto S=V->AsObject();FString ExistingId;if(!S||!S->TryGetStringField(TEXT("id"),ExistingId))return Fail(Out,TEXT("REVIEW_SEQUENCES_INVALID"),TEXT("Sequence identity missing."));if(ExistingId==Id)return Fail(Out,TEXT("REVIEW_SEQUENCE_DUPLICATE"),TEXT("Sequence already attached; no duplicate write."));}
  auto Sequence=MakeShared<FJsonObject>();Sequence->SetStringField(TEXT("id"),Id);Sequence->SetStringField(TEXT("name"),Name);Sequence->SetStringField(TEXT("role"),TEXT("render"));Sequence->SetNumberField(TEXT("onset"),0);Sequence->SetStringField(TEXT("note"),TEXT("Forge capture provenance attached. Source revision is identity evidence, not a rollback backup or visual acceptance."));
  auto Provenance=Clone(Capture);Provenance->RemoveField(TEXT("frames"));Provenance->SetArrayField(TEXT("frame_identity"),FrameIdentities);Provenance->SetStringField(TEXT("frame_identity_status"),FrameIdentities.IsEmpty()?TEXT("legacy_hashes_unavailable"):TEXT("declared_capture_hashes"));Sequence->SetObjectField(TEXT("forgeCapture"),Provenance);Sequences.Add(MakeShared<FJsonValueObject>(Sequence));Effect->SetArrayField(TEXT("sequences"),Sequences);break;
 }
 return true;
}
static TMap<FString,TSharedPtr<FJob>> Jobs;
bool HasActiveJobs(){for(const auto& Pair:Jobs)if(!Pair.Value->Result)return true;return false;}
void InvalidateCachedCaptures(){Captures.Reset();}
#if WITH_DEV_AUTOMATION_TESTS
FString SeedCompletedJobForTest()
{
 const FString Scope=FVFXForgeMcpServer::GetCurrentRequestScope();if(Scope.IsEmpty())return FString();
 auto Job=MakeShared<FJob>();Job->Id=FGuid::NewGuid().ToString();Job->Scope=Scope;Job->Touched=FPlatformTime::Seconds();Job->Result=MakeShared<FJsonObject>();Job->Result->SetBoolField(TEXT("success"),true);Job->Result->SetStringField(TEXT("fixture_secret"),TEXT("owner-only synthetic result"));Jobs.Add(Job->Id,Job);return Job->Id;
}
#endif
bool ValidateCheckpointLink(const TSharedPtr<FJsonObject>& Checkpoint,const TSharedPtr<FJsonObject>& Capture,TSharedPtr<FJsonObject>& Out)
{
 FString Id,Path,SourcePath,Hash,Created,Captured,State;bool Verified=false;FGuid Guid;FDateTime CreatedTime,CapturedTime;
 if(!Checkpoint||!Capture||!Checkpoint->TryGetStringField(TEXT("checkpoint_id"),Id)||!FGuid::ParseExact(Id,EGuidFormats::Digits,Guid)||!Guid.IsValid()
  ||!Checkpoint->TryGetStringField(TEXT("state"),State)||State!=TEXT("ready")||!Checkpoint->TryGetBoolField(TEXT("backup_hash_verified"),Verified)||!Verified
  ||!Checkpoint->TryGetStringField(TEXT("asset_path"),Path)||!Capture->TryGetStringField(TEXT("system_path"),SourcePath)||Path!=SourcePath
  ||!Checkpoint->TryGetStringField(TEXT("baseline_sha256"),Hash)||Hash.Len()!=64
  ||!Checkpoint->TryGetStringField(TEXT("created_at_utc"),Created)||!FDateTime::ParseIso8601(*Created,CreatedTime)
  ||!Capture->TryGetStringField(TEXT("captured_at_utc"),Captured)||!FDateTime::ParseIso8601(*Captured,CapturedTime)||CreatedTime>CapturedTime)
  return Fail(Out,TEXT("REVIEW_BASELINE_CHECKPOINT_MISMATCH"),TEXT("Verified ready checkpoint must match the captured asset and predate the candidate capture."));
 for(TCHAR C:Hash)if(!((C>=TEXT('0')&&C<=TEXT('9'))||(C>=TEXT('a')&&C<=TEXT('f'))||(C>=TEXT('A')&&C<=TEXT('F'))))return Fail(Out,TEXT("REVIEW_BASELINE_CHECKPOINT_MISMATCH"),TEXT("Baseline SHA256 is not hexadecimal."));
 Out=MakeShared<FJsonObject>();Out->SetStringField(TEXT("checkpoint_id"),Id);Out->SetStringField(TEXT("asset_path"),Path);Out->SetStringField(TEXT("baseline_sha256"),Hash);Out->SetStringField(TEXT("created_at_utc"),Created);Out->SetStringField(TEXT("state"),TEXT("ready"));Out->SetBoolField(TEXT("backup_hash_verified"),true);
 Out->SetStringField(TEXT("scope"),TEXT("Last-saved single Niagara package; not dirty RAM, external dependencies or visual approval."));Out->SetBoolField(TEXT("restore_requires_unloaded_package"),true);return true;
}
bool MarkFixed(const TSharedPtr<FJsonObject>& Workspace,const FString& EffectId,const FString& MarkId,const FString& SequenceId,double ExpectedRevision,const FString& AssetPath,const FString& AssetRevision,const FString& FixNote,const FString& UpdatedUtc,TSharedPtr<FJsonObject>& Out,const TSharedPtr<FJsonObject>& BaselineCheckpoint)
{
 TSharedPtr<FJsonObject> Checked;if(!SelectMarks(Workspace,EffectId,true,0,100,Checked)){Out=Checked;return false;}
 if(Checked->GetNumberField(TEXT("revision"))!=ExpectedRevision)return Fail(Out,TEXT("REVIEW_REVISION_CONFLICT"),TEXT("Workspace changed; no automatic mark retry."));
 if(MarkId.IsEmpty()||SequenceId.IsEmpty()||AssetPath.IsEmpty()||AssetRevision.IsEmpty()||FixNote.TrimStartAndEnd().IsEmpty()||FixNote.Len()>4000||UpdatedUtc.IsEmpty())return Fail(Out,TEXT("INVALID_ARGUMENT"),TEXT("Mark, sequence, asset identity/revision, UTC and1..4000-character fix note required."));
 auto Copy=Clone(Workspace);if(!Copy)return Fail(Out,TEXT("REVIEW_WORKSPACE_INVALID"),TEXT("Could not copy workspace."));
 TSharedPtr<FJsonObject> Effect;
 for(const auto& V:Copy->GetObjectField(TEXT("data"))->GetArrayField(TEXT("effects"))){const auto E=V->AsObject();FString Id;if(E&&E->TryGetStringField(TEXT("id"),Id)&&Id==EffectId)Effect=E;}
 const TArray<TSharedPtr<FJsonValue>>* Sequences=nullptr;if(!Effect||!Effect->TryGetArrayField(TEXT("sequences"),Sequences)||!Sequences)return Fail(Out,TEXT("REVIEW_SEQUENCE_NOT_FOUND"),TEXT("Effect has no sequence list."));
 TSharedPtr<FJsonObject> Sequence;
 for(const auto& V:*Sequences){const auto S=V->AsObject();FString Id;if(S&&S->TryGetStringField(TEXT("id"),Id)&&Id==SequenceId){if(Sequence)return Fail(Out,TEXT("REVIEW_SEQUENCE_DUPLICATE"),TEXT("Sequence ID is ambiguous."));Sequence=S;}}
 const TSharedPtr<FJsonObject>* Provenance=nullptr;FString Role,Path,Revision;bool Exposure=false,Seed=false;
 if(!Sequence||!Sequence->TryGetStringField(TEXT("role"),Role)||Role!=TEXT("render")||!Sequence->TryGetObjectField(TEXT("forgeCapture"),Provenance)||!(*Provenance)->TryGetStringField(TEXT("system_path"),Path)||Path!=AssetPath||!(*Provenance)->TryGetStringField(TEXT("source_revision"),Revision)||Revision!=AssetRevision||!(*Provenance)->TryGetBoolField(TEXT("exposure_fixed"),Exposure)||!Exposure||!(*Provenance)->TryGetBoolField(TEXT("random_seed_offset_locked"),Seed)||!Seed)return Fail(Out,TEXT("REVIEW_FIX_EVIDENCE_MISMATCH"),TEXT("Candidate sequence must match the verified asset revision and locked capture."));
 TSharedPtr<FJsonObject> CheckpointEvidence;if(BaselineCheckpoint&&!ValidateCheckpointLink(BaselineCheckpoint,*Provenance,CheckpointEvidence)){Out=CheckpointEvidence;return false;}
 const TArray<TSharedPtr<FJsonValue>>* Marks=nullptr;if(!Effect->TryGetArrayField(TEXT("marks"),Marks)||!Marks)return Fail(Out,TEXT("REVIEW_MARK_NOT_FOUND"),TEXT("No marks in effect."));
 TSharedPtr<FJsonObject> Mark;
 for(const auto& V:*Marks){const auto M=V->AsObject();FString Id;if(M&&M->TryGetStringField(TEXT("id"),Id)&&Id==MarkId){if(Mark)return Fail(Out,TEXT("REVIEW_MARK_AMBIGUOUS"),TEXT("Mark ID is duplicated."));Mark=M;}}
 FString Status,Baseline;if(!Mark)return Fail(Out,TEXT("REVIEW_MARK_NOT_FOUND"),MarkId);
 if(!Mark->TryGetStringField(TEXT("status"),Status)||Status!=TEXT("open"))return Fail(Out,TEXT("REVIEW_MARK_NOT_OPEN"),TEXT("Only open marks may become fixed. Accepted/fixed marks are never overwritten."));
 if(!Mark->TryGetStringField(TEXT("sequenceId"),Baseline)||Baseline==SequenceId)return Fail(Out,TEXT("REVIEW_FIX_REQUIRES_NEW_SEQUENCE"),TEXT("A different candidate sequence is required, not the marked baseline."));
 Mark->SetStringField(TEXT("status"),TEXT("fixed"));Mark->SetStringField(TEXT("fixedSequenceId"),SequenceId);Mark->SetStringField(TEXT("fixNote"),FixNote);Mark->SetStringField(TEXT("updatedAt"),UpdatedUtc);
 auto Evidence=MakeShared<FJsonObject>();Evidence->SetStringField(TEXT("asset_path"),AssetPath);Evidence->SetStringField(TEXT("source_revision"),AssetRevision);Evidence->SetStringField(TEXT("sequence_id"),SequenceId);Evidence->SetStringField(TEXT("scope"),TEXT("Source identity checked before write; not a rollback backup or visual approval."));Evidence->SetBoolField(TEXT("visual_approval_granted"),false);Evidence->SetBoolField(TEXT("durable_checkpoint_linked"),CheckpointEvidence.IsValid());if(CheckpointEvidence)Evidence->SetObjectField(TEXT("baseline_checkpoint"),CheckpointEvidence);Mark->SetObjectField(TEXT("forgeFixEvidence"),Evidence);Out=Copy;return true;
}
bool CheckFixSource(const FString& AssetPath,const FString& ExpectedRevision,bool MarkWriteVerified,TSharedPtr<FJsonObject>& Result)
{
 auto* Asset=FindObject<UNiagaraSystem>(nullptr,*AssetPath);FString Current;
 if(Asset&&!ExpectedRevision.IsEmpty()&&VFXForgeNiagaraStackAudit::CaptureSourceRevision(*Asset,Current)&&Current==ExpectedRevision)return true;
 Fail(Result,TEXT("REVIEW_FIX_ASSET_STALE"),MarkWriteVerified
  ?TEXT("Mark write was verified, but loaded source no longer matches the capture. Inspect the fixed mark and recapture; no automatic rollback or retry.")
  :TEXT("Loaded source does not match candidate capture revision; no mark POST issued."));
 Result->SetBoolField(TEXT("workspace_written"),MarkWriteVerified);Result->SetBoolField(TEXT("write_outcome_uncertain"),false);
 Result->SetStringField(TEXT("mark_write_status"),MarkWriteVerified?TEXT("verified"):TEXT("not_issued"));
 Result->SetBoolField(TEXT("asset_revision_still_current"),false);Result->SetStringField(TEXT("asset_path"),AssetPath);
 Result->SetStringField(TEXT("captured_source_revision"),ExpectedRevision);
 if(!Current.IsEmpty())Result->SetStringField(TEXT("current_source_revision"),Current);
 Result->SetBoolField(TEXT("visual_approval_granted"),false);return false;
}
static bool CheckFixAsset(const TSharedPtr<FJob>& J){return CheckFixSource(J->AssetPath,J->AssetRevision,false,J->Result);}
static bool CheckFixCheckpoint(const TSharedPtr<FJob>& J,bool Written=false)
{
 if(J->BaselineCheckpointId.IsEmpty())return true;
 TSharedPtr<FJsonObject> Snapshot,Proof;
 const bool Available=VFXForgeReviewPackageCheckpoint::Inspect(J->BaselineCheckpointId,Snapshot);
 bool Valid=Available&&ValidateCheckpointLink(Snapshot,J->Capture,Proof);
 if(Valid&&J->BaselineCheckpoint)for(const TCHAR* Field:{TEXT("checkpoint_id"),TEXT("asset_path"),TEXT("baseline_sha256"),TEXT("created_at_utc")})if(Proof->GetStringField(Field)!=J->BaselineCheckpoint->GetStringField(Field))Valid=false;
 if(!Valid)
 {
  Fail(J->Result,TEXT("REVIEW_BASELINE_CHECKPOINT_CHANGED"),Written?TEXT("Mark write verified but its baseline checkpoint no longer verifies; inspect the mark/backup, no automatic retry or rollback."):TEXT("Baseline checkpoint missing, changed, wrong asset or newer than capture; no mark POST issued."));
  J->Result->SetBoolField(TEXT("workspace_written"),Written);J->Result->SetStringField(TEXT("mark_write_status"),Written?TEXT("verified"):TEXT("not_issued"));J->Result->SetBoolField(TEXT("write_outcome_uncertain"),false);J->Result->SetStringField(TEXT("baseline_checkpoint_id"),J->BaselineCheckpointId);return false;
 }
 J->BaselineCheckpoint=Proof;return true;
}
static void Fetch(const TSharedPtr<FJob>& Job,int32 Stage)
{
 if(Stage==3&&Job->Fix&&(!CheckFixAsset(Job)||!CheckFixCheckpoint(Job)))return;
 if(Stage==3&&Job->Fix&&!CheckPreservationFiles(Job->PreservationFiles,false,Job->MarkId,Job->Imported->GetStringField(TEXT("id")),Job->ExpectedRevision,Job->Result))return;
 if(Stage==3&&Job->Push&&!Job->Fix){VFXForgeSourceArt::FFailure Error;if(!VFXForgeSourceArt::VerifySnapshot(Job->Files,Error)||!VFXForgeSourceArt::VerifySnapshot(Job->ImportedFiles,Error)){Fail(Job->Result,TEXT("REVIEW_FRAME_BYTES_CHANGED"),Error.Detail);Job->Result->SetBoolField(TEXT("workspace_written"),false);Job->Result->SetStringField(TEXT("orphan_sequence_id"),Job->Imported->GetStringField(TEXT("id")));return;}}
 const bool Post=Stage==2||Stage==3;auto Request=FHttpModule::Get().CreateRequest();Job->Request=Request;Request->SetURL(Job->Url+(Stage==0?TEXT("/api/config"):Stage==2?TEXT("/api/sequences/import"):TEXT("/api/workspace")));Request->SetVerb(Post?TEXT("POST"):TEXT("GET"));Request->SetTimeout(5.f);
 if(Post){Request->SetHeader(TEXT("X-Review-Token"),Job->Token);Request->SetHeader(TEXT("Content-Type"),TEXT("application/json"));auto Body=Job->Attachment;if(Stage==2){Body=MakeShared<FJsonObject>();Body->SetStringField(TEXT("name"),Job->SequenceName);Body->SetArrayField(TEXT("folders"),{MakeShared<FJsonValueString>(Job->SequenceDirectory)});}FString Text;FJsonSerializer::Serialize(Body.ToSharedRef(),TJsonWriterFactory<>::Create(&Text));Request->SetContentAsString(Text);}
 Request->OnProcessRequestComplete().BindLambda([Weak=TWeakPtr<FJob>(Job),Stage](FHttpRequestPtr,FHttpResponsePtr Response,bool Connected)
 {
  const auto J=Weak.Pin();if(!J)return;J->Request.Reset();
  FString ImportedId;if(J->Imported)J->Imported->TryGetStringField(TEXT("id"),ImportedId);
  if(!Connected||!Response||(Response->GetResponseCode()!=200&&!(Stage==2&&Response->GetResponseCode()==201))){Fail(J->Result,Response&&Response->GetResponseCode()==409?TEXT("REVIEW_REVISION_CONFLICT"):TEXT("REVIEW_HTTP_FAILED"),Stage>=2?TEXT("Review Lab write failed or response unavailable; side effects may exist. Do not retry blindly."):TEXT("Review Lab GET failed; workspace unchanged."));if(Stage>=2){const int32 Status=Response?Response->GetResponseCode():0;const bool RefusalKnown=Status==400||Status==403||Status==404||Status==405||Status==409||Status==413;AnnotateFailedWrite(J->Result,J->Fix,Stage==4||!Connected||!Response||!RefusalKnown,ImportedId);}return;}
  if(Response->GetContent().Num()>1024*1024){Fail(J->Result,TEXT("REVIEW_RESPONSE_LIMIT"),TEXT("Response exceeds1MiB; not truncated. After a POST, inspect server state before retry."));if(Stage>=2)AnnotateFailedWrite(J->Result,J->Fix,true,ImportedId);return;}
  TSharedPtr<FJsonObject> Json;if(!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Response->GetContentAsString()),Json)){Fail(J->Result,TEXT("REVIEW_JSON_INVALID"),TEXT("Invalid Review Lab JSON. After a POST, inspect server state before retry."));if(Stage>=2)AnnotateFailedWrite(J->Result,J->Fix,true,ImportedId);return;}
  if(Stage==0)
  {
   FString Error,Project;if(!VFXForgeReviewLab::ValidateConfig(Response->GetContentAsString(),J->Directory,Error)){Fail(J->Result,TEXT("REVIEW_WORKSPACE_MISMATCH"),Error);return;}
   if(!Json->TryGetStringField(TEXT("projectRoot"),Project)){Fail(J->Result,TEXT("REVIEW_PROJECT_MISMATCH"),TEXT("Server projectRoot missing."));return;}
   Project=FPaths::ConvertRelativePathToFull(Project);FPaths::NormalizeDirectoryName(Project);FString Expected=FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());FPaths::NormalizeDirectoryName(Expected);
   if(!Project.Equals(Expected,ESearchCase::IgnoreCase)){Fail(J->Result,TEXT("REVIEW_PROJECT_MISMATCH"),TEXT("Review Lab belongs to a different project."));return;}
   if(J->Push&&!Json->TryGetStringField(TEXT("token"),J->Token)){Fail(J->Result,TEXT("REVIEW_TOKEN_MISSING"),TEXT("No write token; no POST issued."));return;}
   Fetch(J,1);
  }
  else if(!J->Push){if(SelectMarks(Json,J->Effect,J->Reviewed,J->Offset,J->Limit,J->Result,J->Preservation,J->CandidateOnset)&&J->Preservation)VFXForgeReviewBaselineBinding::Bind(J->Directory,J->Result->GetObjectField(TEXT("preservation_plan")));}
  else if(Stage==1)
  {
   TSharedPtr<FJsonObject> Checked;if(!SelectMarks(Json,J->Effect,true,0,100,Checked)){J->Result=Checked;return;}
   if(Checked->GetNumberField(TEXT("revision"))!=J->ExpectedRevision){Fail(J->Result,TEXT("REVIEW_REVISION_CONFLICT"),TEXT("Revision changed before write; no POST issued."));return;}
   if(J->Fix){if(!CheckFixAsset(J)||!CheckFixCheckpoint(J))return;TSharedPtr<FJsonObject> Effect;for(const auto& V:Json->GetObjectField(TEXT("data"))->GetArrayField(TEXT("effects"))){auto E=V->AsObject();if(E->GetStringField(TEXT("id"))==J->Effect)Effect=E;}FString PreservationError;if(!VFXForgeReviewPreservationGate::Compare(J->Directory,Effect,J->Imported->GetStringField(TEXT("id")),J->PreservationEvidence,J->PreservationFiles,PreservationError)){Fail(J->Result,TEXT("REVIEW_PRESERVATION_REQUIRED"),PreservationError);J->Result->SetBoolField(TEXT("workspace_written"),false);if(J->PreservationEvidence)J->Result->SetObjectField(TEXT("preservation_evidence"),J->PreservationEvidence);return;}if(!MarkFixed(Json,J->Effect,J->MarkId,J->Imported->GetStringField(TEXT("id")),J->ExpectedRevision,J->AssetPath,J->AssetRevision,J->FixNote,FDateTime::UtcNow().ToIso8601(),J->Attachment,J->BaselineCheckpoint)){J->Result=J->Attachment;return;}for(const auto& V:J->Attachment->GetObjectField(TEXT("data"))->GetArrayField(TEXT("effects"))){auto E=V->AsObject();if(E->GetStringField(TEXT("id"))!=J->Effect)continue;for(const auto& M:E->GetArrayField(TEXT("marks"))){auto Mark=M->AsObject();if(Mark->GetStringField(TEXT("id"))==J->MarkId)Mark->GetObjectField(TEXT("forgeFixEvidence"))->SetObjectField(TEXT("accepted_frame_comparisons"),J->PreservationEvidence);}}Fetch(J,3);return;}
   for(const auto& Value:Json->GetObjectField(TEXT("data"))->GetArrayField(TEXT("effects")))
   {const auto E=Value->AsObject();FString Id;if(E&&E->TryGetStringField(TEXT("id"),Id)&&Id==J->Effect){const TArray<TSharedPtr<FJsonValue>>* Existing=nullptr;if(E->HasField(TEXT("sequences"))&&(!E->TryGetArrayField(TEXT("sequences"),Existing)||!Existing||Existing->Num()>=200)){Fail(J->Result,TEXT("REVIEW_SEQUENCE_LIMIT"),TEXT("Invalid sequences or200 entries; no import POST issued."));return;}}}
   VFXForgeSourceArt::FFailure Error;if(!VFXForgeSourceArt::VerifySnapshot(J->Files,Error)){Fail(J->Result,TEXT("REVIEW_CAPTURE_CHANGED"),Error.Detail);return;}
   J->Workspace=Json;Fetch(J,2);
  }
  else if(Stage==2)
  {
   J->Imported=Json;FString IdentityError;if(!VFXForgeReviewFrameIdentity::VerifyImported(J->Directory,J->Capture,Json,J->ImportedFiles,IdentityError)){Fail(J->Result,TEXT("REVIEW_IMPORTED_BYTES_MISMATCH"),IdentityError);FString Id;if(Json->TryGetStringField(TEXT("id"),Id))J->Result->SetStringField(TEXT("orphan_sequence_id"),Id);J->Result->SetBoolField(TEXT("workspace_written"),false);return;}
   if(!AttachCapture(J->Workspace,J->Effect,J->ExpectedRevision,J->Capture,Json,J->Attachment)){J->Result=J->Attachment;FString UnattachedId;if(Json->TryGetStringField(TEXT("id"),UnattachedId))J->Result->SetStringField(TEXT("orphan_sequence_id"),UnattachedId);return;}
   for(const auto& V:J->Attachment->GetObjectField(TEXT("data"))->GetArrayField(TEXT("effects"))){auto E=V->AsObject();if(E->GetStringField(TEXT("id"))!=J->Effect)continue;for(const auto& S:E->GetArrayField(TEXT("sequences"))){auto Sequence=S->AsObject();if(Sequence->GetStringField(TEXT("id"))==Json->GetStringField(TEXT("id")))Sequence->GetObjectField(TEXT("forgeCapture"))->SetStringField(TEXT("frame_identity_status"),TEXT("capture_and_import_bytes_verified"));}}
   VFXForgeSourceArt::FFailure Error;if(!VFXForgeSourceArt::VerifySnapshot(J->Files,Error)){Fail(J->Result,TEXT("REVIEW_CAPTURE_CHANGED"),Error.Detail);J->Result->SetStringField(TEXT("orphan_sequence_id"),Json->GetStringField(TEXT("id")));return;}
   Fetch(J,3);
  }
  else if(Stage==3)Fetch(J,4);
  else
  {
   FString Expected,Actual;const TSharedPtr<FJsonObject>* Data=nullptr;double Revision=0;
   FJsonSerializer::Serialize(J->Attachment->GetObjectField(TEXT("data")).ToSharedRef(),TJsonWriterFactory<>::Create(&Expected));
   if(!Json->TryGetNumberField(TEXT("revision"),Revision)||Revision!=J->ExpectedRevision+1||!Json->TryGetObjectField(TEXT("data"),Data)||!FJsonSerializer::Serialize(Data->ToSharedRef(),TJsonWriterFactory<>::Create(&Actual))||Actual!=Expected){Fail(J->Result,TEXT("REVIEW_READBACK_MISMATCH"),TEXT("Attachment may be saved but readback differs; inspect before retry."));AnnotateFailedWrite(J->Result,J->Fix,true,J->Imported->GetStringField(TEXT("id")));return;}
   if(J->Push&&!J->Fix){VFXForgeSourceArt::FFailure Error;if(!VFXForgeSourceArt::VerifySnapshot(J->ImportedFiles,Error)){Fail(J->Result,TEXT("REVIEW_FRAME_BYTES_CHANGED"),TEXT("Workspace attachment write verified, but imported PNG changed before readback completed. Inspect; no rollback or blind retry."));J->Result->SetBoolField(TEXT("workspace_written"),true);J->Result->SetStringField(TEXT("attachment_status"),TEXT("verified"));J->Result->SetStringField(TEXT("sequence_id"),J->Imported->GetStringField(TEXT("id")));J->Result->SetBoolField(TEXT("imported_bytes_still_match"),false);return;}}
   if(J->Fix&&(!CheckFixSource(J->AssetPath,J->AssetRevision,true,J->Result)||!CheckFixCheckpoint(J,true)))
   {J->Result->SetStringField(TEXT("mark_id"),J->MarkId);J->Result->SetStringField(TEXT("sequence_id"),J->Imported->GetStringField(TEXT("id")));J->Result->SetNumberField(TEXT("revision"),Revision);return;}
   if(J->Fix&&!CheckPreservationFiles(J->PreservationFiles,true,J->MarkId,J->Imported->GetStringField(TEXT("id")),Revision,J->Result))return;
   J->Result=MakeShared<FJsonObject>();J->Result->SetBoolField(TEXT("success"),true);J->Result->SetStringField(TEXT("sequence_id"),J->Imported->GetStringField(TEXT("id")));J->Result->SetNumberField(TEXT("revision"),Revision);J->Result->SetBoolField(TEXT("workspace_written"),true);J->Result->SetBoolField(TEXT("visual_approval_granted"),false);if(J->Fix){J->Result->SetStringField(TEXT("mark_id"),J->MarkId);J->Result->SetStringField(TEXT("mark_status"),TEXT("fixed"));J->Result->SetStringField(TEXT("asset_path"),J->AssetPath);J->Result->SetStringField(TEXT("source_revision"),J->AssetRevision);}
  }
 });
 if(Stage==2){if(auto* C=Captures.Find(Job->CaptureId))C->ImportAttempted=true;}
 if(!Request->ProcessRequest()){Job->Request.Reset();Fail(Job->Result,TEXT("REVIEW_HTTP_START_FAILED"),TEXT("Could not start asynchronous request."));if(Stage>=2){FString Id;if(Job->Imported)Job->Imported->TryGetStringField(TEXT("id"),Id);AnnotateFailedWrite(Job->Result,Job->Fix,true,Id);}}
}
void Shutdown(){for(auto& Pair:Jobs)if(Pair.Value->Request){Pair.Value->Request->OnProcessRequestComplete().Unbind();Pair.Value->Request->CancelRequest();}Jobs.Reset();Captures.Reset();}
void RegisterTools(FVFXForgeToolRegistry& Registry)
{
 VFXForgeReviewPackageCheckpoint::RegisterTools(Registry);
 auto String=[](){auto P=MakeShared<FJsonObject>();P->SetStringField(TEXT("type"),TEXT("string"));return P;};
 auto Props=MakeShared<FJsonObject>();Props->SetObjectField(TEXT("effect_id"),String());auto Boolean=MakeShared<FJsonObject>();Boolean->SetStringField(TEXT("type"),TEXT("boolean"));Props->SetObjectField(TEXT("include_reviewed"),Boolean);
 Props->SetObjectField(TEXT("include_preservation_plan"),Boolean);auto Onset=MakeShared<FJsonObject>();Onset->SetStringField(TEXT("type"),TEXT("number"));Onset->SetNumberField(TEXT("minimum"),0);Onset->SetNumberField(TEXT("maximum"),60);Onset->SetStringField(TEXT("description"),TEXT("Required with include_preservation_plan:true; candidate sequence onset for converting relative mark time to requested capture age."));Props->SetObjectField(TEXT("candidate_onset_seconds"),Onset);
 for(const TCHAR* Name:{TEXT("offset"),TEXT("limit")}){auto P=MakeShared<FJsonObject>();P->SetStringField(TEXT("type"),TEXT("integer"));P->SetNumberField(TEXT("minimum"),Name==FString(TEXT("offset"))?0:1);P->SetNumberField(TEXT("maximum"),Name==FString(TEXT("offset"))?2000:100);Props->SetObjectField(Name,P);}
 auto Add=[&](const TCHAR* Name,const TCHAR* Description,const TSharedPtr<FJsonObject>& Properties,const TCHAR* Required,FVFXForgeToolExecute Handler)
 {FVFXForgeToolDefinition D;D.ToolsetName=TEXT("VFXReview");D.Name=Name;D.Description=Description;D.InputSchema=MakeShared<FJsonObject>();D.InputSchema->SetStringField(TEXT("type"),TEXT("object"));D.InputSchema->SetBoolField(TEXT("additionalProperties"),false);D.InputSchema->SetObjectField(TEXT("properties"),Properties);D.InputSchema->SetArrayField(TEXT("required"),{MakeShared<FJsonValueString>(Required)});D.Execute=Handler;FString Error;Registry.RegisterTool(D,Error);};
 Add(TEXT("get_review_lab_marks"),TEXT("Start a session-owned asynchronous read of frame marks from the configured same-project Review Lab. Never approves, archives or writes."),Props,TEXT("effect_id"),FVFXForgeToolExecute::CreateLambda([](const TSharedPtr<FJsonObject>& In,TSharedPtr<FJsonObject>& Out)
 {
  const FString Scope=FVFXForgeMcpServer::GetCurrentRequestScope();if(Scope.IsEmpty())return Fail(Out,TEXT("REVIEW_SCOPE_REQUIRED"),TEXT("Authenticated session required."));
  const double Now=FPlatformTime::Seconds();for(auto It=Jobs.CreateIterator();It;++It)if(It.Value()->Result&&Now-It.Value()->Touched>=600)It.RemoveCurrent();if(Jobs.Num()>=8)return Fail(Out,TEXT("REVIEW_JOB_LIMIT"),TEXT("Eight retained jobs; poll existing IDs or wait for expiry."));
  auto J=MakeShared<FJob>();J->Scope=Scope;J->Id=FGuid::NewGuid().ToString();J->Touched=Now;J->Effect=In->GetStringField(TEXT("effect_id"));In->TryGetBoolField(TEXT("include_reviewed"),J->Reviewed);
  In->TryGetBoolField(TEXT("include_preservation_plan"),J->Preservation);
  if(J->Preservation){if(!In->TryGetNumberField(TEXT("candidate_onset_seconds"),J->CandidateOnset)||!FMath::IsFinite(J->CandidateOnset)||J->CandidateOnset<0||J->CandidateOnset>60)return Fail(Out,TEXT("INVALID_ARGUMENT"),TEXT("Preservation plan requires explicit candidate_onset_seconds0..60."));}
  else if(In->HasField(TEXT("candidate_onset_seconds")))return Fail(Out,TEXT("INVALID_ARGUMENT"),TEXT("candidate_onset_seconds requires include_preservation_plan:true."));
  for(const TCHAR* Field:{TEXT("offset"),TEXT("limit")})if(In->HasField(Field))
  {double Value=0;const bool IsOffset=FString(Field)==TEXT("offset");if(!In->TryGetNumberField(Field,Value)||!FMath::IsFinite(Value)||Value!=FMath::FloorToDouble(Value)||Value<(IsOffset?0:1)||Value>(IsOffset?2000:100))return Fail(Out,TEXT("INVALID_ARGUMENT"),TEXT("offset must be an integer0..2000 and limit an integer1..100; no job started."));if(IsOffset)J->Offset=int32(Value);else J->Limit=int32(Value);}
  const auto* S=GetDefault<UVFXForgeMcpSettings>();FString Error;if(!VFXForgeReviewLab::ResolveWorkspace(S->ReviewLabPort,S->ReviewLabDataDirectory,J->Directory,Error))return Fail(Out,TEXT("REVIEW_CONFIGURATION_INVALID"),Error);
  J->Url=FString::Printf(TEXT("http://127.0.0.1:%d"),S->ReviewLabPort);Jobs.Add(J->Id,J);Fetch(J,0);Out=MakeShared<FJsonObject>();Out->SetBoolField(TEXT("success"),true);Out->SetStringField(TEXT("job_id"),J->Id);Out->SetStringField(TEXT("state"),TEXT("pending"));return true;
 }));
 auto PushProps=MakeShared<FJsonObject>();for(const TCHAR* Name:{TEXT("effect_id"),TEXT("capture_id"),TEXT("sequence_name")})PushProps->SetObjectField(Name,String());auto Revision=MakeShared<FJsonObject>();Revision->SetStringField(TEXT("type"),TEXT("integer"));Revision->SetNumberField(TEXT("minimum"),1);PushProps->SetObjectField(TEXT("expected_revision"),Revision);
 FVFXForgeToolDefinition Push;Push.ToolsetName=TEXT("VFXReview");Push.Name=TEXT("push_review_lab_capture");Push.Description=TEXT("Queue import and revision-checked attachment of one same-session locked capture to the existing Review Lab API. Poll get_review_lab_job. Never marks accepted or archives. Partial writes are reported, not rolled back invisibly.");Push.InputSchema=MakeShared<FJsonObject>();Push.InputSchema->SetStringField(TEXT("type"),TEXT("object"));Push.InputSchema->SetBoolField(TEXT("additionalProperties"),false);Push.InputSchema->SetObjectField(TEXT("properties"),PushProps);Push.InputSchema->SetArrayField(TEXT("required"),{MakeShared<FJsonValueString>(TEXT("effect_id")),MakeShared<FJsonValueString>(TEXT("capture_id")),MakeShared<FJsonValueString>(TEXT("sequence_name")),MakeShared<FJsonValueString>(TEXT("expected_revision"))});
 Push.Execute=FVFXForgeToolExecute::CreateLambda([](const TSharedPtr<FJsonObject>& In,TSharedPtr<FJsonObject>& Out)
 {
  bool Allow=false;if(!In->TryGetBoolField(TEXT("allow_http_publish"),Allow)||!Allow)return Fail(Out,TEXT("REVIEW_HTTP_APPROVAL_REQUIRED"),TEXT("User authorization required: set allow_http_publish=true only after user permits HTTP publication."));
  const FString Scope=FVFXForgeMcpServer::GetCurrentRequestScope();if(Scope.IsEmpty())return Fail(Out,TEXT("REVIEW_SCOPE_REQUIRED"),TEXT("Authenticated session required."));
  const auto* C=Captures.Find(In->GetStringField(TEXT("capture_id")));if(!C||FPlatformTime::Seconds()-C->Touched>600)return Fail(Out,TEXT("REVIEW_CAPTURE_UNKNOWN"),TEXT("Capture snapshot missing/expired; recapture, not a user-supplied file path."));if(C->Scope!=Scope)return Fail(Out,TEXT("REVIEW_CAPTURE_WRONG_SESSION"),TEXT("Capture belongs to another MCP session."));if(C->ImportAttempted)return Fail(Out,TEXT("REVIEW_CAPTURE_ALREADY_SUBMITTED"),TEXT("Import was already attempted. Inspect its job/server state; no duplicate POST or blind retry."));
  bool Exposure=false,Seed=false;if(!C->Report->TryGetBoolField(TEXT("exposure_fixed"),Exposure)||!Exposure||!C->Report->TryGetBoolField(TEXT("random_seed_offset_locked"),Seed)||!Seed)return Fail(Out,TEXT("REVIEW_CAPTURE_UNLOCKED"),TEXT("Both fixed exposure and seed lock are required for this comparison bridge."));
  TSharedPtr<FJsonObject> Gate;if(!VFXForgeReviewGate::Check(C->Report->GetStringField(TEXT("system_path")),Gate)){Out=Gate;return false;}
  for(const auto& Pair:Gate->Values)C->Report->SetField(Pair.Key,Pair.Value);
  if(!VFXForgeCaptureNaming::SaveJson(C->Directory/TEXT("capture.json"),C->Report.ToSharedRef()))return Fail(Out,TEXT("CAPTURE_MANIFEST_FAILED"),TEXT("Cannot persist pre-push stack evidence; no HTTP started."));
  const double R=In->GetNumberField(TEXT("expected_revision"));const FString Name=In->GetStringField(TEXT("sequence_name")).TrimStartAndEnd();if(R<1||R>9007199254740991.0||!FMath::IsFinite(R)||R!=FMath::FloorToDouble(R)||Name.IsEmpty()||Name.Len()>200)return Fail(Out,TEXT("INVALID_ARGUMENT"),TEXT("Safe integer revision and1..200-character sequence name required."));
  const double Now=FPlatformTime::Seconds();for(auto It=Jobs.CreateIterator();It;++It)if(It.Value()->Result&&Now-It.Value()->Touched>=600)It.RemoveCurrent();if(Jobs.Num()>=8)return Fail(Out,TEXT("REVIEW_JOB_LIMIT"),TEXT("Eight jobs retained; no silent replacement."));for(const auto& Pair:Jobs)if(Pair.Value->Push&&!Pair.Value->Result)return Fail(Out,TEXT("REVIEW_WRITE_BUSY"),TEXT("One Review Lab write is pending; poll it first."));
  auto J=MakeShared<FJob>();J->Push=true;J->Scope=Scope;J->Id=FGuid::NewGuid().ToString();J->Touched=Now;J->Effect=In->GetStringField(TEXT("effect_id"));J->ExpectedRevision=R;J->SequenceName=Name;J->CaptureId=In->GetStringField(TEXT("capture_id"));J->Capture=Clone(C->Report);J->SequenceDirectory=C->Directory;J->Files=C->Files;
  const auto* S=GetDefault<UVFXForgeMcpSettings>();FString Error;if(!VFXForgeReviewLab::ResolveWorkspace(S->ReviewLabPort,S->ReviewLabDataDirectory,J->Directory,Error))return Fail(Out,TEXT("REVIEW_CONFIGURATION_INVALID"),Error);J->Url=FString::Printf(TEXT("http://127.0.0.1:%d"),S->ReviewLabPort);Jobs.Add(J->Id,J);Fetch(J,0);Out=MakeShared<FJsonObject>();Out->SetBoolField(TEXT("success"),true);Out->SetStringField(TEXT("job_id"),J->Id);Out->SetStringField(TEXT("state"),TEXT("pending"));return true;
 });auto HttpApproval=MakeShared<FJsonObject>();HttpApproval->SetStringField(TEXT("type"),TEXT("boolean"));HttpApproval->SetStringField(TEXT("description"),TEXT("Default false. True only with explicit user authorization to publish through HTTP."));PushProps->SetObjectField(TEXT("allow_http_publish"),HttpApproval);FString PushError;Registry.RegisterTool(Push,PushError);
 auto FixProps=MakeShared<FJsonObject>();for(const TCHAR* Name:{TEXT("effect_id"),TEXT("mark_id"),TEXT("push_job_id"),TEXT("fix_note"),TEXT("baseline_checkpoint_id")})FixProps->SetObjectField(Name,String());FixProps->SetObjectField(TEXT("expected_revision"),Revision);
 FVFXForgeToolDefinition Fix;Fix.ToolsetName=TEXT("VFXReview");Fix.Name=TEXT("mark_review_lab_fix");Fix.Description=TEXT("Queue open-to-fixed mark update backed by a successful same-session push job and matching loaded asset revision. Never accepts/reopens marks or archives. Poll get_review_lab_job; fixed is an agent claim awaiting human review.");Fix.InputSchema=MakeShared<FJsonObject>();Fix.InputSchema->SetStringField(TEXT("type"),TEXT("object"));Fix.InputSchema->SetBoolField(TEXT("additionalProperties"),false);Fix.InputSchema->SetObjectField(TEXT("properties"),FixProps);Fix.InputSchema->SetArrayField(TEXT("required"),{MakeShared<FJsonValueString>(TEXT("effect_id")),MakeShared<FJsonValueString>(TEXT("mark_id")),MakeShared<FJsonValueString>(TEXT("push_job_id")),MakeShared<FJsonValueString>(TEXT("fix_note")),MakeShared<FJsonValueString>(TEXT("expected_revision"))});
 Fix.Execute=FVFXForgeToolExecute::CreateLambda([](const TSharedPtr<FJsonObject>& In,TSharedPtr<FJsonObject>& Out)
 {
  const FString Scope=FVFXForgeMcpServer::GetCurrentRequestScope();if(Scope.IsEmpty())return Fail(Out,TEXT("REVIEW_SCOPE_REQUIRED"),TEXT("Authenticated session required."));
  const double Now=FPlatformTime::Seconds();const auto* P=Jobs.Find(In->GetStringField(TEXT("push_job_id")));if(!P)return Fail(Out,TEXT("REVIEW_JOB_UNKNOWN"),TEXT("Push job missing."));const auto Proven=*P;
  const FString Access=JobAccessError(Proven->Scope,Scope,Now,Proven->Touched,Proven->Result.IsValid());if(!Access.IsEmpty())return Fail(Out,Access,TEXT("Push job belongs to another session or has expired; no mark write started."));
  if(!Proven->Push||Proven->Fix||!Proven->Result||!Proven->Result->GetBoolField(TEXT("success"))||!Proven->Capture||Proven->Effect!=In->GetStringField(TEXT("effect_id")))return Fail(Out,TEXT("REVIEW_FIX_REQUIRES_PUSH"),TEXT("Successful capture push for this effect required."));
  const double R=In->GetNumberField(TEXT("expected_revision"));const FString Note=In->GetStringField(TEXT("fix_note")).TrimStartAndEnd();if(!FMath::IsFinite(R)||R<1||R>9007199254740991.0||R!=FMath::FloorToDouble(R)||Note.IsEmpty()||Note.Len()>4000||In->GetStringField(TEXT("mark_id")).IsEmpty())return Fail(Out,TEXT("INVALID_ARGUMENT"),TEXT("Safe positive revision, mark ID and1..4000-character fix note required."));
  for(auto It=Jobs.CreateIterator();It;++It)if(It.Value()->Result&&Now-It.Value()->Touched>=600)It.RemoveCurrent();if(Jobs.Num()>=8)return Fail(Out,TEXT("REVIEW_JOB_LIMIT"),TEXT("Eight retained jobs; no replacement."));for(const auto& Pair:Jobs)if(Pair.Value->Push&&!Pair.Value->Result)return Fail(Out,TEXT("REVIEW_WRITE_BUSY"),TEXT("A write is pending; poll before another mark update."));
  auto J=MakeShared<FJob>();J->Push=true;J->Fix=true;J->Scope=Scope;J->Id=FGuid::NewGuid().ToString();J->Touched=Now;J->Effect=Proven->Effect;J->ExpectedRevision=R;J->MarkId=In->GetStringField(TEXT("mark_id"));J->FixNote=Note;J->AssetPath=Proven->Capture->GetStringField(TEXT("system_path"));J->AssetRevision=Proven->Capture->GetStringField(TEXT("source_revision"));J->Imported=Clone(Proven->Imported);J->Directory=Proven->Directory;J->Url=Proven->Url;
  J->Capture=Clone(Proven->Capture);if(In->HasField(TEXT("baseline_checkpoint_id"))){J->BaselineCheckpointId=In->GetStringField(TEXT("baseline_checkpoint_id"));if(J->BaselineCheckpointId.IsEmpty())return Fail(Out,TEXT("INVALID_ARGUMENT"),TEXT("Supplied baseline_checkpoint_id cannot be empty."));}
  if(!CheckFixAsset(J)||!CheckFixCheckpoint(J)){Out=J->Result;return false;}Jobs.Add(J->Id,J);Fetch(J,0);Out=MakeShared<FJsonObject>();Out->SetBoolField(TEXT("success"),true);Out->SetStringField(TEXT("job_id"),J->Id);Out->SetStringField(TEXT("state"),TEXT("pending"));return true;
 });FString FixError;Registry.RegisterTool(Fix,FixError);
 auto PollProps=MakeShared<FJsonObject>();PollProps->SetObjectField(TEXT("job_id"),String());Add(TEXT("get_review_lab_job"),TEXT("Read a retained same-session Review Lab job result. No writes or visual approval."),PollProps,TEXT("job_id"),FVFXForgeToolExecute::CreateLambda([](const TSharedPtr<FJsonObject>& In,TSharedPtr<FJsonObject>& Out)
 {const FString Id=In->GetStringField(TEXT("job_id"));const auto* J=Jobs.Find(Id);if(!J)return Fail(Out,TEXT("REVIEW_JOB_UNKNOWN"),TEXT("Job not found."));const double Now=FPlatformTime::Seconds();const FString Access=JobAccessError((*J)->Scope,FVFXForgeMcpServer::GetCurrentRequestScope(),Now,(*J)->Touched,(*J)->Result.IsValid());if(!Access.IsEmpty()){if(Access==TEXT("REVIEW_JOB_EXPIRED"))Jobs.Remove(Id);return Fail(Out,Access,TEXT("Job belongs to another session or has expired; polling did not renew it."));}(*J)->Touched=Now;Out=MakeShared<FJsonObject>();Out->SetBoolField(TEXT("success"),true);Out->SetStringField(TEXT("job_id"),(*J)->Id);Out->SetStringField(TEXT("state"),!(*J)->Result?TEXT("pending"):(*J)->Result->GetBoolField(TEXT("success"))?TEXT("succeeded"):TEXT("failed"));if((*J)->Result)Out->SetObjectField(TEXT("result"),(*J)->Result);return true;}));
}
}
