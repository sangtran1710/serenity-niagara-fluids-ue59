#include "VFXForgeReviewPackageCheckpoint.h"
#include "VFXForgeMaterialExtractionJournal.h"
#include "VFXForgeNiagaraStackAudit.h"
#include "VFXForgeExtractionWriteLease.h"
#include "VFXForgeToolRegistry.h"
#include "VFXForgeMcpServer.h"
#include "SourceArt/VFXForgeSourceArtGate.h"
#include "NiagaraSystem.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Misc/PackageName.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonSerializer.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace VFXForgeReviewPackageCheckpoint
{
namespace
{
FString Root(){return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("VFXForge/ReviewCheckpoints"));}
bool Fail(TSharedPtr<FJsonObject>& Out,const TCHAR* Code,const FString& Why)
{Out=MakeShared<FJsonObject>();Out->SetBoolField(TEXT("success"),false);Out->SetStringField(TEXT("error_code"),Code);Out->SetStringField(TEXT("error_message"),Why);return false;}
bool Safe(const FString& Path,const FString& Parent)
{return FPaths::IsUnderDirectory(Path,Parent)&&FVFXForgeMaterialExtractionJournal::ValidateDiskPath(Path)&&FVFXForgeMaterialExtractionJournal::ValidateDiskPath(Parent);}
bool PackageFile(const FString& Package,FString& File)
{
 if(!Package.StartsWith(TEXT("/Game/"))||!FPackageName::IsValidLongPackageName(Package)||Package.Contains(TEXT(".")))return false;
 File=FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(Package,FPackageName::GetAssetPackageExtension()));
 return Safe(File,FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir()));
}
bool HasSidecar(const FString& File)
{for(const TCHAR* Ext:{TEXT("uexp"),TEXT("ubulk"),TEXT("uptnl")})if(IFileManager::Get().FileExists(*FPaths::ChangeExtension(File,Ext)))return true;return false;}
bool Hash(const FString& File,FString& Out)
{VFXForgeSourceArt::FFailure Error;return VFXForgeSourceArt::HashFile(File,Out,Error);}
bool WriteReceipt(const FString& Directory,const TSharedPtr<FJsonObject>& Receipt)
{
 FString Text;if(!FJsonSerializer::Serialize(Receipt.ToSharedRef(),TJsonWriterFactory<>::Create(&Text)))return false;
 const FString Temp=Directory/TEXT("receipt.json.tmp"),File=Directory/TEXT("receipt.json");
 return FFileHelper::SaveStringToFile(Text,*Temp,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)&&IFileManager::Get().Move(*File,*Temp,true,false);
}
}
bool Create(UNiagaraSystem& System,TSharedPtr<FJsonObject>& Out)
{
 if(!IsInGameThread())return Fail(Out,TEXT("GAME_THREAD_REQUIRED"),TEXT("Checkpoint requires the editor game thread."));
 const FString Package=System.GetOutermost()->GetName();FString File;
 if(!PackageFile(Package,File))return Fail(Out,TEXT("REVIEW_CHECKPOINT_PATH_REFUSED"),TEXT("Only safe /Game package paths inside this project's Content are accepted."));
 if(System.GetOutermost()->IsDirty())return Fail(Out,TEXT("REVIEW_CHECKPOINT_DIRTY"),TEXT("Unsaved source is not a disk baseline. Save deliberately before starting the repair; Forge will not auto-save."));
 if(System.HasOutstandingCompilationRequests())return Fail(Out,TEXT("REVIEW_CHECKPOINT_COMPILE_PENDING"),TEXT("Compilation pending; checkpoint source identity unavailable."));
 if(!IFileManager::Get().FileExists(*File))return Fail(Out,TEXT("REVIEW_CHECKPOINT_SOURCE_MISSING"),TEXT("Source package has no saved file."));
 if(HasSidecar(File))return Fail(Out,TEXT("REVIEW_CHECKPOINT_SIDECAR_UNSUPPORTED"),TEXT("Sidecar package files need a multi-file recovery adapter; no partial backup claimed."));
 FString Before,Revision;if(!Hash(File,Before)||!VFXForgeNiagaraStackAudit::CaptureSourceRevision(System,Revision))return Fail(Out,TEXT("REVIEW_CHECKPOINT_SOURCE_UNAVAILABLE"),TEXT("Disk hash or loaded source fingerprint unavailable."));
 const FString Id=FGuid::NewGuid().ToString(EGuidFormats::Digits),Directory=Root()/Id;
 if(!Safe(Directory,Root()))return Fail(Out,TEXT("REVIEW_CHECKPOINT_PATH_REFUSED"),TEXT("Checkpoint directory has an unsafe ancestor."));
 if(IFileManager::Get().DirectoryExists(*Directory)||!IFileManager::Get().MakeDirectory(*Directory,true))return Fail(Out,TEXT("REVIEW_CHECKPOINT_CREATE_FAILED"),TEXT("New checkpoint directory unavailable; nothing overwritten."));
 auto Receipt=MakeShared<FJsonObject>();Receipt->SetNumberField(TEXT("schema_version"),1);Receipt->SetStringField(TEXT("checkpoint_id"),Id);Receipt->SetStringField(TEXT("project_dir"),FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()));
 Receipt->SetStringField(TEXT("asset_path"),System.GetPathName());Receipt->SetStringField(TEXT("package_name"),Package);Receipt->SetStringField(TEXT("baseline_sha256"),Before);Receipt->SetStringField(TEXT("loaded_source_revision"),Revision);Receipt->SetStringField(TEXT("created_at_utc"),FDateTime::UtcNow().ToIso8601());Receipt->SetStringField(TEXT("state"),TEXT("preparing"));
 Receipt->SetStringField(TEXT("scope"),TEXT("Last-saved single Niagara package only; dirty RAM and external dependency packages are not checkpointed."));Receipt->SetBoolField(TEXT("restore_available"),true);Receipt->SetBoolField(TEXT("restore_requires_unloaded_package"),true);
 if(!WriteReceipt(Directory,Receipt)){Fail(Out,TEXT("REVIEW_CHECKPOINT_RECEIPT_FAILED"),TEXT("Initial receipt write failed; owned partial directory retained."));Out->SetStringField(TEXT("checkpoint_directory"),Directory);return false;}
 const FString Backup=Directory/TEXT("package.before");FString BackupHash,After,AfterRevision;
 const bool Copied=IFileManager::Get().Copy(*Backup,*File,false)==COPY_OK;
 const bool Verified=Copied&&Hash(Backup,BackupHash)&&BackupHash==Before&&Hash(File,After)&&After==Before
  &&!System.GetOutermost()->IsDirty()&&!HasSidecar(File)&&VFXForgeNiagaraStackAudit::CaptureSourceRevision(System,AfterRevision)&&AfterRevision==Revision;
 Receipt->SetStringField(TEXT("state"),Verified?TEXT("ready"):TEXT("failed"));const bool ReceiptSaved=WriteReceipt(Directory,Receipt);
 if(!Verified||!ReceiptSaved){Fail(Out,TEXT("REVIEW_CHECKPOINT_VERIFY_FAILED"),TEXT("Backup/source verification or receipt finalization failed; inspect retained directory, do not assume a ready checkpoint."));Out->SetStringField(TEXT("checkpoint_id"),Id);Out->SetStringField(TEXT("checkpoint_directory"),Directory);return false;}
 Out=Receipt;Out->SetBoolField(TEXT("success"),true);Out->SetStringField(TEXT("checkpoint_directory"),Directory);Out->SetBoolField(TEXT("source_written"),false);return true;
}
bool Inspect(const FString& Id,TSharedPtr<FJsonObject>& Out)
{
 if(!IsInGameThread())return Fail(Out,TEXT("GAME_THREAD_REQUIRED"),TEXT("Checkpoint inspection requires the editor game thread."));
 FGuid Guid;if(!FGuid::ParseExact(Id,EGuidFormats::Digits,Guid)||!Guid.IsValid())return Fail(Out,TEXT("REVIEW_CHECKPOINT_ID_INVALID"),TEXT("Exact 32-digit checkpoint GUID required, not a path."));
 const FString Directory=Root()/Id;if(!Safe(Directory,Root()))return Fail(Out,TEXT("REVIEW_CHECKPOINT_PATH_REFUSED"),TEXT("Unsafe checkpoint directory."));
 FString Text;TSharedPtr<FJsonObject> Receipt;
 if(!FFileHelper::LoadFileToString(Text,*(Directory/TEXT("receipt.json")))||!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Receipt))return Fail(Out,TEXT("REVIEW_CHECKPOINT_RECEIPT_INVALID"),TEXT("Receipt missing or invalid."));
 double Version=0;FString Project,RecordedId,Package,AssetPath,Expected,State,File;
 if(!Receipt->TryGetNumberField(TEXT("schema_version"),Version)||Version!=1
  ||!Receipt->TryGetStringField(TEXT("project_dir"),Project)||!FPaths::IsSamePath(Project,FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()))
  ||!Receipt->TryGetStringField(TEXT("checkpoint_id"),RecordedId)||RecordedId!=Id
  ||!Receipt->TryGetStringField(TEXT("package_name"),Package)||!PackageFile(Package,File)
  ||!Receipt->TryGetStringField(TEXT("asset_path"),AssetPath)||FPackageName::ObjectPathToPackageName(AssetPath)!=Package
  ||!Receipt->TryGetStringField(TEXT("baseline_sha256"),Expected)||Expected.Len()!=64
  ||!Receipt->TryGetStringField(TEXT("state"),State)||State!=TEXT("ready"))return Fail(Out,TEXT("REVIEW_CHECKPOINT_RECEIPT_INVALID"),TEXT("Schema/project/package identity or ready state not verified."));
 const FString Backup=Directory/TEXT("package.before");FString BackupHash;
 if(!Safe(Backup,Root())||!Hash(Backup,BackupHash)||BackupHash!=Expected)return Fail(Out,TEXT("REVIEW_CHECKPOINT_BACKUP_CHANGED"),TEXT("Backup missing or hash differs; not recoverable evidence."));
 FString Current;const bool CurrentExists=IFileManager::Get().FileExists(*File);
 if(CurrentExists&&!Hash(File,Current))return Fail(Out,TEXT("REVIEW_CHECKPOINT_SOURCE_UNAVAILABLE"),TEXT("Current package could not be hashed."));
 Out=Receipt;Out->SetBoolField(TEXT("success"),true);Out->SetBoolField(TEXT("backup_hash_verified"),true);Out->SetBoolField(TEXT("source_exists"),CurrentExists);Out->SetStringField(TEXT("current_sha256"),Current);Out->SetBoolField(TEXT("disk_matches_baseline"),CurrentExists&&Current==Expected);Out->SetBoolField(TEXT("package_loaded"),FindPackage(nullptr,*Package)!=nullptr);Out->SetBoolField(TEXT("source_written"),false);Out->SetBoolField(TEXT("restore_available"),true);Out->SetBoolField(TEXT("restore_requires_unloaded_package"),true);return true;
}
bool Restore(const FString& Id,const FString& ExpectedCurrent,bool Confirm,TSharedPtr<FJsonObject>& Out,const FString& ExpectedAssetPath,const FString& ExpectedBaselineHash)
{
#if !PLATFORM_WINDOWS
 return Fail(Out,TEXT("REVIEW_CHECKPOINT_PLATFORM_UNSUPPORTED"),TEXT("Verified same-volume Windows replacement required; no portable delete/move fallback."));
#else
 if(!IsInGameThread())return Fail(Out,TEXT("GAME_THREAD_REQUIRED"),TEXT("Checkpoint restore requires the editor game thread."));
 if(!Confirm)return Fail(Out,TEXT("REVIEW_CHECKPOINT_CONFIRMATION_REQUIRED"),TEXT("Inspect first, then explicitly confirm restoring the saved package baseline."));
 FVFXForgeExtractionWriteLease Lease;FString Code,Message;if(!Lease.Acquire(Code,Message))return Fail(Out,*Code,Message);
 TSharedPtr<FJsonObject> Snapshot;if(!Inspect(Id,Snapshot)){Out=Snapshot;return false;}
 if((!ExpectedAssetPath.IsEmpty()||!ExpectedBaselineHash.IsEmpty())
  &&(Snapshot->GetStringField(TEXT("asset_path"))!=ExpectedAssetPath||Snapshot->GetStringField(TEXT("baseline_sha256"))!=ExpectedBaselineHash))
  return Fail(Out,TEXT("REVIEW_CHECKPOINT_IDENTITY_CHANGED"),TEXT("Inspected asset/baseline identity changed; no package replacement issued."));
 const FString Package=Snapshot->GetStringField(TEXT("package_name")),Baseline=Snapshot->GetStringField(TEXT("baseline_sha256"));FString File;
 if(!PackageFile(Package,File)||HasSidecar(File))return Fail(Out,TEXT("REVIEW_CHECKPOINT_SIDECAR_UNSUPPORTED"),TEXT("Current package path/sidecars are outside the accepted single-file contract."));
 if(Snapshot->GetBoolField(TEXT("package_loaded")))return Fail(Out,TEXT("REVIEW_CHECKPOINT_PACKAGE_LOADED"),TEXT("Recover before opening this asset in a fresh owning Editor. Loaded packages are never replaced underneath memory."));
 if(Snapshot->GetStringField(TEXT("current_sha256"))!=ExpectedCurrent)return Fail(Out,TEXT("REVIEW_CHECKPOINT_CHANGED"),TEXT("Current disk hash differs from the inspected checkpoint; no write issued."));
 const FString Directory=Root()/Id,Attempt=FGuid::NewGuid().ToString(EGuidFormats::Digits),Recovery=Directory/(TEXT("Recovery_")+Attempt);
 if(!Safe(Recovery,Root())||!IFileManager::Get().MakeDirectory(*Recovery,true))return Fail(Out,TEXT("REVIEW_CHECKPOINT_RECOVERY_CREATE_FAILED"),TEXT("Recovery journal directory unavailable; source untouched."));
 auto Journal=MakeShared<FJsonObject>();Journal->SetStringField(TEXT("checkpoint_id"),Id);Journal->SetStringField(TEXT("attempt_id"),Attempt);Journal->SetStringField(TEXT("package_name"),Package);Journal->SetStringField(TEXT("baseline_sha256"),Baseline);Journal->SetStringField(TEXT("prior_sha256"),ExpectedCurrent);Journal->SetStringField(TEXT("state"),TEXT("preparing"));Journal->SetStringField(TEXT("started_at_utc"),FDateTime::UtcNow().ToIso8601());
 auto Failed=[&](const TCHAR* Error,const FString& Why)
 {
  FString Current;const bool Read=Hash(File,Current);Journal->SetStringField(TEXT("state"),TEXT("failed"));Journal->SetStringField(TEXT("error_code"),Error);Journal->SetStringField(TEXT("error_message"),Why);Journal->SetStringField(TEXT("observed_sha256"),Current);const bool Recorded=WriteReceipt(Recovery,Journal);
  Fail(Out,Error,Why);Out->SetStringField(TEXT("recovery_directory"),Recovery);Out->SetBoolField(TEXT("recovery_receipt_saved"),Recorded);Out->SetBoolField(TEXT("disk_baseline_verified"),Read&&Current==Baseline);Out->SetBoolField(TEXT("disk_outcome_uncertain"),!Read);Out->SetStringField(TEXT("current_sha256"),Current);return false;
 };
 if(!WriteReceipt(Recovery,Journal))return Failed(TEXT("REVIEW_CHECKPOINT_RECEIPT_FAILED"),TEXT("Prewrite journal unavailable; source untouched."));
 if(!ExpectedCurrent.IsEmpty())
 {
  const FString Prior=Recovery/TEXT("package.prior");FString PriorHash;
  if(IFileManager::Get().Copy(*Prior,*File,false)!=COPY_OK||!Hash(Prior,PriorHash)||PriorHash!=ExpectedCurrent)return Failed(TEXT("REVIEW_CHECKPOINT_PRIOR_BACKUP_FAILED"),TEXT("Current package backup failed or changed; source not replaced."));
 }
 const FString Temp=File+TEXT(".forge-review-")+Attempt+TEXT(".tmp");FString TempHash,Current;
 if(!Safe(Temp,FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir()))||IFileManager::Get().FileExists(*Temp))return Failed(TEXT("REVIEW_CHECKPOINT_STAGING_REFUSED"),TEXT("Unsafe/existing staging file; nothing overwritten."));
 if(IFileManager::Get().Copy(*Temp,*(Directory/TEXT("package.before")),false)!=COPY_OK||!Hash(Temp,TempHash)||TempHash!=Baseline)return Failed(TEXT("REVIEW_CHECKPOINT_STAGING_FAILED"),TEXT("Verified baseline staging failed; source not replaced. Staging retained for inspection."));
 const bool Exists=IFileManager::Get().FileExists(*File);
 if((Exists&&!Hash(File,Current))||Current!=ExpectedCurrent||FindPackage(nullptr,*Package)||HasSidecar(File))return Failed(TEXT("REVIEW_CHECKPOINT_CHANGED"),TEXT("Disk/package state changed before replacement; source not replaced."));
 Journal->SetStringField(TEXT("state"),TEXT("publishing"));if(!WriteReceipt(Recovery,Journal))return Failed(TEXT("REVIEW_CHECKPOINT_RECEIPT_FAILED"),TEXT("Publication journal failed; source not replaced."));
 // Both files are in the same target directory/volume. Unlike IFileManager's
 // delete-then-move path, a locked destination must not be deleted first.
 if(!MoveFileExW(*Temp,*File,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
 {
  const DWORD NativeError=GetLastError();Journal->SetNumberField(TEXT("native_error_code"),NativeError);Failed(TEXT("REVIEW_CHECKPOINT_RESTORE_FAILED"),TEXT("Windows replacement failed; inspect source/prior/staging and receipt before any retry."));Out->SetNumberField(TEXT("native_error_code"),NativeError);return false;
 }
 if(!Hash(File,Current)||Current!=Baseline)return Failed(TEXT("REVIEW_CHECKPOINT_RESTORE_FAILED"),TEXT("Replaced package hash verification failed; inspect prior/staging and receipt before any retry."));
 Journal->SetStringField(TEXT("state"),TEXT("restored"));Journal->SetStringField(TEXT("observed_sha256"),Current);
 if(!WriteReceipt(Recovery,Journal))return Failed(TEXT("REVIEW_CHECKPOINT_RECEIPT_FAILED"),TEXT("Baseline bytes restored but final receipt could not be saved; do not report full success."));
 Out=Journal;Out->SetBoolField(TEXT("success"),true);Out->SetStringField(TEXT("recovery_directory"),Recovery);Out->SetBoolField(TEXT("disk_baseline_verified"),true);Out->SetBoolField(TEXT("compile_verified"),false);Out->SetBoolField(TEXT("dependencies_restored"),false);Out->SetBoolField(TEXT("memory_restored"),false);return true;
#endif
}
void RegisterTools(FVFXForgeToolRegistry& Registry)
{
 auto String=[](){auto P=MakeShared<FJsonObject>();P->SetStringField(TEXT("type"),TEXT("string"));return P;};
 auto Register=[&](const TCHAR* Name,const TCHAR* Description,const TArray<FString>& Required,bool Write,FVFXForgeToolExecute Handler)
 {
  auto Properties=MakeShared<FJsonObject>();TArray<TSharedPtr<FJsonValue>> Fields;
  for(const FString& Field:Required)
  {
   auto Property=Field==TEXT("confirm_restore_baseline")?MakeShared<FJsonObject>():String();
   if(Field==TEXT("confirm_restore_baseline"))Property->SetStringField(TEXT("type"),TEXT("boolean"));
   Properties->SetObjectField(Field,Property);Fields.Add(MakeShared<FJsonValueString>(Field));
  }
  FVFXForgeToolDefinition D;D.ToolsetName=TEXT("VFXReview");D.Name=Name;D.Description=Description;D.bRequiresKnowledgeGate=Write;
  D.InputSchema=MakeShared<FJsonObject>();D.InputSchema->SetStringField(TEXT("type"),TEXT("object"));D.InputSchema->SetBoolField(TEXT("additionalProperties"),false);D.InputSchema->SetObjectField(TEXT("properties"),Properties);D.InputSchema->SetArrayField(TEXT("required"),Fields);
  D.Execute=FVFXForgeToolExecute::CreateLambda([&Registry,Write,Handler](const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& Out)
  {
   if(Write&&!Registry.HasKnowledgeGateValidator())return Fail(Out,TEXT("EDIT_GATE_UNAVAILABLE"),TEXT("A bound Knowledge validator is required; checkpoint writes are not an alternate ungated path."));
   if(FVFXForgeMcpServer::GetCurrentRequestScope().IsEmpty())return Fail(Out,TEXT("REVIEW_SCOPE_REQUIRED"),TEXT("Authenticated current project/server session required."));
   return Handler.Execute(Input,Out);
  });FString Error;Registry.RegisterTool(D,Error);
 };
 Register(TEXT("create_review_asset_checkpoint"),TEXT("Back up last-saved single Niagara /Game package outside Content. Refuses dirty/unsaved source and sidecars, never auto-saves. Returns durable checkpoint ID; not dependency or dirty-RAM backup."),{TEXT("system_path")},true,
 FVFXForgeToolExecute::CreateLambda([](const TSharedPtr<FJsonObject>& In,TSharedPtr<FJsonObject>& Out)
 {
  const FString Path=In->GetStringField(TEXT("system_path"));FString File;
  if(Path.IsEmpty()||!PackageFile(FPackageName::ObjectPathToPackageName(Path),File))return Fail(Out,TEXT("REVIEW_CHECKPOINT_PATH_REFUSED"),TEXT("Safe /Game Niagara asset path required."));
  UNiagaraSystem* Asset=LoadObject<UNiagaraSystem>(nullptr,*Path);
  if(!Asset||Asset->GetPathName()!=Path)return Fail(Out,TEXT("REVIEW_CHECKPOINT_ASSET_INVALID"),TEXT("Exact Niagara object identity required; redirect/alias not silently selected."));
  return Create(*Asset,Out);
 }));
 Register(TEXT("inspect_review_asset_checkpoint"),TEXT("Read durable project checkpoint by ID; verify backup hash and report current disk hash/loaded state. Does not load, save or restore source."),{TEXT("checkpoint_id")},false,
 FVFXForgeToolExecute::CreateLambda([](const TSharedPtr<FJsonObject>& In,TSharedPtr<FJsonObject>& Out){return Inspect(In->GetStringField(TEXT("checkpoint_id")),Out);}));
 Register(TEXT("restore_review_asset_checkpoint"),TEXT("Explicit last-saved single-package disk restore with inspected asset/baseline/current hashes. Target must be unloaded; never closes/restarts Editor. Prior candidate/journal retained. Reload/compile/render remain separate."),
 {TEXT("checkpoint_id"),TEXT("expected_asset_path"),TEXT("expected_baseline_sha256"),TEXT("expected_current_sha256"),TEXT("confirm_restore_baseline")},true,
 FVFXForgeToolExecute::CreateLambda([](const TSharedPtr<FJsonObject>& In,TSharedPtr<FJsonObject>& Out)
 {
  const FString Path=In->GetStringField(TEXT("expected_asset_path")),Baseline=In->GetStringField(TEXT("expected_baseline_sha256"));
  if(Path.IsEmpty()||Baseline.Len()!=64)return Fail(Out,TEXT("INVALID_ARGUMENT"),TEXT("Inspected exact asset path and baseline SHA256 required."));
  return Restore(In->GetStringField(TEXT("checkpoint_id")),In->GetStringField(TEXT("expected_current_sha256")),In->GetBoolField(TEXT("confirm_restore_baseline")),Out,Path,Baseline);
 }));
}
}
