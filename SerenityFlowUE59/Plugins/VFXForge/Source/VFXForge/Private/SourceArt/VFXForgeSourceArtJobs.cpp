#include "VFXForgeSourceArtJobs.h"
#include "ForgeSourceLink.h"
#include "VFXForgeMcpSettings.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Settings/EditorLoadingSavingSettings.h"
#include "HAL/PlatformFileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/SecureHash.h"
#include "UObject/SavePackage.h"
#include "UObject/StrongObjectPtr.h"
#include "Windows/WindowsHWrapper.h"

namespace VFXForgeSourceArt
{
static TMap<FString,FCreatePlan> CreatePlans;
void DiscardCreatePlan(const FString& Scope,const FString& Token)
{
 if(!IsInGameThread())return;
 const auto* Plan=CreatePlans.Find(Token);if(Plan&&Plan->Scope==Scope)CreatePlans.Remove(Token);
}
static bool Reject(FFailure& Error,const TCHAR* Code,const FString& Detail) { Error={Code,Detail};return false; }
static bool Inside(const FString& Path,const FString& Root) {return Path.Equals(Root,ESearchCase::IgnoreCase)||Path.StartsWith(Root+TEXT("/"),ESearchCase::IgnoreCase);}
static bool RelativeSafe(const FString& Path)
{
 if(Path.IsEmpty()||!FPaths::IsRelative(Path)||Path.Contains(TEXT(":"))||Path.Contains(TEXT("\\")))return false;
 TArray<FString> Parts;Path.ParseIntoArray(Parts,TEXT("/"),false);
 for(const auto& Part:Parts)if(Part.IsEmpty()||Part==TEXT(".")||Part==TEXT(".."))return false;
 return true;
}
bool PreviewPlacement(const FString& Project,const FString& Folder,const FString& Name,const FString& Mode,const FString& Separate,FString& Manifest,FString& Work,FFailure& Error)
{
 Error={};Manifest.Reset();Work.Reset();
 if(Name.IsEmpty()||Name.Len()>64)return Reject(Error,TEXT("INVALID_JOB_NAME"),Name);
 for(TCHAR C:Name)if(!((C>=TEXT('a')&&C<=TEXT('z'))||(C>=TEXT('A')&&C<=TEXT('Z'))||(C>=TEXT('0')&&C<=TEXT('9'))||C==TEXT('_')))return Reject(Error,TEXT("INVALID_JOB_NAME"),TEXT("Use letters, digits or underscore"));
 if(!Folder.StartsWith(TEXT("/Game/"))||!FPackageName::IsValidLongPackageName(Folder))return Reject(Error,TEXT("INVALID_ASSET_FOLDER"),Folder);
 const FString Sub=Folder.RightChop(6);
 if(!RelativeSafe(Sub))return Reject(Error,TEXT("INVALID_ASSET_FOLDER"),Folder);
 if(Mode==TEXT("next_to_assets"))Manifest=TEXT("Content/")+Sub/TEXT("_Source")/(Name+TEXT(".forge.json"));
 else if(Mode==TEXT("separate_root")&&RelativeSafe(Separate)&&!Separate.StartsWith(TEXT("Content/"),ESearchCase::IgnoreCase)&&Separate!=TEXT("Content"))Manifest=Separate/Name/(Name+TEXT(".forge.json"));
 else return Reject(Error,TEXT("INVALID_SOURCE_PLACEMENT"),Mode);
 // The actual job ID is substituted when a creation plan is approved.
 Work=TEXT("Saved/ForgeSourceArt/<JobID>");return true;
}
bool ReadManifest(const FString& Project,const FString& File,FJob& Job,FFailure& Error)
{
 Error={};Job={};FString Root,Actual;
 if(!CanonicalPath(Project,Root)||!CanonicalPath(File,Actual)||!Inside(Actual,Root))return Reject(Error,TEXT("MANIFEST_OUTSIDE_PROJECT"),File);
 if(IFileManager::Get().FileSize(*File)>65536)return Reject(Error,TEXT("MANIFEST_LIMIT"),File);
 FString Text;TSharedPtr<FJsonObject> Json;
 if(!FFileHelper::LoadFileToString(Text,*File)||!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Json)||!Json)return Reject(Error,TEXT("MANIFEST_INVALID"),File);
 double Version=0;FString Id,RelativeSource;
 if(!Json->TryGetNumberField(TEXT("schema_version"),Version)||(Version!=1&&Version!=2))return Reject(Error,TEXT("MANIFEST_SCHEMA_UNSUPPORTED"),File);
 if(!Json->TryGetStringField(TEXT("job_id"),Id)||!FGuid::ParseExact(Id,EGuidFormats::DigitsWithHyphens,Job.Id)||!Job.Id.IsValid()
  ||!Json->TryGetStringField(TEXT("application"),Job.Application)||Job.Application!=TEXT("substance_designer")
  ||!Json->TryGetStringField(TEXT("source"),RelativeSource)||!RelativeSafe(RelativeSource)||FPaths::GetExtension(RelativeSource)!=TEXT("sbs"))return Reject(Error,TEXT("MANIFEST_INVALID"),File);
 const TArray<TSharedPtr<FJsonValue>>* Outputs=nullptr;
 if(!Json->TryGetArrayField(TEXT("outputs"),Outputs)||Outputs->Num()!=1)return Reject(Error,TEXT("OUTPUT_COUNT_UNSUPPORTED"),TEXT("v1 requires exactly one output"));
 if(!(*Outputs)[0].IsValid()||(*Outputs)[0]->Type!=EJson::Object)return Reject(Error,TEXT("OUTPUT_CONTRACT_INVALID"),TEXT("Output must be an object"));
 auto Output=(*Outputs)[0]->AsObject();FString Kind;double Width=0,Height=0;
 if(!Output||!Output->TryGetStringField(TEXT("kind"),Kind)||!((Version==1&&Kind==TEXT("texture"))||(Version==2&&Kind==TEXT("flipbook"))))return Reject(Error,TEXT("OUTPUT_KIND_UNSUPPORTED"),TEXT("v1 texture or v2 flipbook"));
 Job.IsFlipbook=Kind==TEXT("flipbook");
 if(Job.IsFlipbook&&!ReadFlipbookContract(*Output,Job.Flipbook,Error))return false;
 if(!Output->TryGetStringField(TEXT("format"),Job.Format)||(Job.Format!=TEXT("grayscale8")&&Job.Format!=TEXT("rgba8"))
  ||!Output->TryGetNumberField(TEXT("width"),Width)||!Output->TryGetNumberField(TEXT("height"),Height)||Width<1||Height<1||Width>8192||Height>8192||Width!=FMath::FloorToDouble(Width)||Height!=FMath::FloorToDouble(Height)
  ||!Output->TryGetStringField(TEXT("creation_target"),Job.CreationTarget)||!Job.CreationTarget.StartsWith(TEXT("/Game/"))||!FPackageName::IsValidLongPackageName(Job.CreationTarget))return Reject(Error,TEXT("OUTPUT_CONTRACT_INVALID"),File);
 Job.Image={int32(Width),int32(Height),Job.Format==TEXT("rgba8")};Job.Manifest=Actual;
 if(Job.IsFlipbook&&(Job.Format!=TEXT("grayscale8")||Job.Flipbook.BitDepth!=8||Job.Flipbook.AtlasWidth()!=Job.Image.Width||Job.Flipbook.AtlasHeight()!=Job.Image.Height))return Reject(Error,TEXT("FLIPBOOK_RUNTIME_FORMAT"),TEXT("Native runtime adapter requires explicit G8 export; preserve approved G16 bake separately. Atlas dimensions must match padded grid."));
 if(Output->HasField(TEXT("srgb"))&&!Output->TryGetBoolField(TEXT("srgb"),Job.SRGB))return Reject(Error,TEXT("OUTPUT_CONTRACT_INVALID"),TEXT("srgb must be boolean"));
 if(Output->HasField(TEXT("generate_mips"))&&!Output->TryGetBoolField(TEXT("generate_mips"),Job.GenerateMips))return Reject(Error,TEXT("OUTPUT_CONTRACT_INVALID"),TEXT("generate_mips must be boolean"));
 if(Job.IsFlipbook&&Job.GenerateMips)return Reject(Error,TEXT("FLIPBOOK_MIPS_UNVERIFIED"),TEXT("Explicit no-mips runtime contract until per-cell mip generation is verified; padding alone is insufficient"));
 Job.Compression=Job.Format==TEXT("grayscale8")?TEXT("grayscale"):TEXT("masks");
 if(Output->HasField(TEXT("compression"))&&!Output->TryGetStringField(TEXT("compression"),Job.Compression))return Reject(Error,TEXT("OUTPUT_CONTRACT_INVALID"),TEXT("compression must be string"));
 if(Job.SRGB||(Job.Format==TEXT("grayscale8")&&Job.Compression!=TEXT("grayscale"))||(Job.Format==TEXT("rgba8")&&Job.Compression!=TEXT("masks")&&Job.Compression!=TEXT("rgba8_uncompressed")))return Reject(Error,TEXT("OUTPUT_CONTRACT_INVALID"),TEXT("Adapters support linear grayscale/G8 or RGBA8 masks / explicitly uncompressed RGBA8"));
 if(Output->HasField(TEXT("texture_group"))&&(!Output->TryGetStringField(TEXT("texture_group"),Job.TextureGroup)||Job.TextureGroup!=TEXT("Effects")))return Reject(Error,TEXT("OUTPUT_CONTRACT_UNSUPPORTED"),TEXT("Initial texture group adapter supports Effects only"));
 Job.Channels=Job.Image.RGBA?TEXT("RGBA=mask channels, alpha=coverage"):TEXT("R=mask");
 if(Output->HasField(TEXT("channel_semantics"))&&(!Output->HasTypedField<EJson::String>(TEXT("channel_semantics"))||!Output->TryGetStringField(TEXT("channel_semantics"),Job.Channels)||Job.Channels.TrimStartAndEnd().IsEmpty()||Job.Channels.Len()>512))return Reject(Error,TEXT("OUTPUT_CONTRACT_INVALID"),TEXT("channel_semantics must be a nonempty description up to512characters"));
 FString Identifier=TEXT("mask"),UpdateRule=TEXT("explicit_preview_approval_same_asset");
 if(Output->HasField(TEXT("identifier"))&&(!Output->TryGetStringField(TEXT("identifier"),Identifier)||Identifier!=TEXT("mask")))return Reject(Error,TEXT("OUTPUT_CONTRACT_UNSUPPORTED"),TEXT("Initial headless export adapter supports the mask output identifier only"));
 if(Output->HasField(TEXT("update_rule"))&&(!Output->TryGetStringField(TEXT("update_rule"),UpdateRule)||UpdateRule!=TEXT("explicit_preview_approval_same_asset")))return Reject(Error,TEXT("OUTPUT_CONTRACT_UNSUPPORTED"),TEXT("Only explicit preview/approval updating the same asset is supported"));
 Job.Source=FPaths::GetPath(Actual)/RelativeSource;
 // Missing sources remain discoverable so they can report source_missing.
 if(IFileManager::Get().FileExists(*Job.Source))
 {
  FString CanonicalSource;if(!CanonicalPath(Job.Source,CanonicalSource)||!Inside(CanonicalSource,FPaths::GetPath(Actual)))return Reject(Error,TEXT("SOURCE_OUTSIDE_JOB"),Job.Source);
 }
 return true;
}
bool ScanJobs(const FString& Project,const FString& Separate,TArray<FJob>& Jobs,FFailure& Error)
{
 Error={};Jobs.Reset();FString Root;
 if(!CanonicalPath(Project,Root)||!RelativeSafe(Separate))return Reject(Error,TEXT("SOURCE_ROOT_INVALID"),Project);
 TArray<FString> Pending={Root/TEXT("Content"),Root/Separate};TSet<FString> Seen;int32 Count=0;
 auto& Platform=FPlatformFileManager::Get().GetPlatformFile();
 while(Pending.Num())
 {
  FString Directory=Pending.Pop(EAllowShrinking::No);FPaths::NormalizeFilename(Directory);Directory.RemoveFromEnd(TEXT("/"));
  if(!IFileManager::Get().DirectoryExists(*Directory))continue;
  FString Actual;if(!CanonicalPath(Directory,Actual)||!Inside(Actual,Root)||!Actual.Equals(Directory,ESearchCase::IgnoreCase))return Reject(Error,TEXT("SOURCE_SCAN_REPARSE_REFUSED"),Directory);
  if(Seen.Contains(Actual))continue;Seen.Add(Actual);
  if(++Count>8192)return Reject(Error,TEXT("SOURCE_SCAN_LIMIT"),TEXT("More than8192directories"));
  bool OK=true;
  Platform.IterateDirectory(*Directory,[&](const TCHAR* Path,bool IsDirectory)
  {
   if(IsDirectory){Pending.Add(Path);return true;}
   if(FString(Path).EndsWith(TEXT(".forge.json")))
   {
    FJob Job;if(Jobs.Num()>=256){OK=Reject(Error,TEXT("SOURCE_SCAN_LIMIT"),TEXT("More than256manifests"));return false;}
    if(!ReadManifest(Root,Path,Job,Error)){OK=false;return false;}Jobs.Add(Job);
   }
   return true;
  });
  if(!OK)return false;
 }
 Jobs.Sort([](const FJob& A,const FJob& B){return A.Manifest<B.Manifest;});return true;
}
bool ResolveLink(const UForgeSourceLink* Link,FJob& Job,FString& State,FFailure& Error)
{
 State.Reset();if(!Link||!Link->JobId.IsValid())return Reject(Error,TEXT("SOURCE_LINK_INVALID"),TEXT("Missing job identity"));
 auto& Registry=FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
 FARFilter Filter;Filter.ClassPaths.Add(UForgeSourceLink::StaticClass()->GetClassPathName());Filter.TagsAndValues.Add(TEXT("ForgeSource.JobId"),Link->JobId.ToString(EGuidFormats::DigitsWithHyphensLower));
 TArray<FAssetData> Links;Registry.GetAssets(Filter,Links);
 if(Links.Num()!=1){State=TEXT("ambiguous_binding");return Reject(Error,TEXT("AMBIGUOUS_BINDING"),TEXT("Expected exactly one shortcut for this Job ID"));}
 TArray<FJob> Jobs;if(!ScanJobs(FPaths::ProjectDir(),GetDefault<UVFXForgeMcpSettings>()->SourceArtRoot,Jobs,Error))return false;
 TArray<FJob> Matches;for(const auto& Candidate:Jobs)if(Candidate.Id==Link->JobId)Matches.Add(Candidate);
 if(Matches.Num()>1){State=TEXT("ambiguous_binding");return Reject(Error,TEXT("AMBIGUOUS_BINDING"),TEXT("Multiple manifests have this Job ID"));}
 if(Matches.IsEmpty()){State=TEXT("source_missing");return Reject(Error,TEXT("SOURCE_MISSING"),TEXT("No manifest found; hint is not authoritative: ")+Link->ManifestHint);}
 Job=Matches[0];
 if(!IFileManager::Get().FileExists(*Job.Source)){State=TEXT("source_missing");return true;}
 const FString AssetDirectory=FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(FPackageName::GetLongPackagePath(Link->GetOutermost()->GetName())));
 FString Expected=AssetDirectory/TEXT("_Source"),Actual=FPaths::GetPath(Job.Manifest);FPaths::NormalizeFilename(Expected);FPaths::NormalizeFilename(Actual);
 if(GetDefault<UVFXForgeMcpSettings>()->SourceArtPlacement==TEXT("next_to_assets")&&!Expected.Equals(Actual,ESearchCase::IgnoreCase))State=TEXT("source_not_with_assets");
 else State=TEXT("export_stale_or_unknown");
 return true;
}
TArray<FString> AutoReimportWarnings(const FString& SourceFolder)
{
 return AutoReimportWarningsForSettings(SourceFolder,*GetDefault<UEditorLoadingSavingSettings>());
}
TArray<FString> AutoReimportWarningsForSettings(const FString& SourceFolder,const UEditorLoadingSavingSettings& Settings)
{
 TArray<FString> Warnings;
 if(!Settings.bMonitorContentDirectories)return Warnings;
 FString Source=FPaths::ConvertRelativePathToFull(SourceFolder);FPaths::NormalizeFilename(Source);FPaths::CollapseRelativeDirectories(Source);Source.RemoveFromEnd(TEXT("/"));
 const FAutoReimportDirectoryConfig::FParseContext Context(false);
 for(const auto& Entry:Settings.AutoReimportDirectorySettings)
 {
  FString Directory=Entry.SourceDirectory,Mount=Entry.MountPoint;
  const bool Parsed=FAutoReimportDirectoryConfig::ParseSourceDirectoryAndMountPoint(Directory,Mount,Context);
  // Configured entries do NOT get the empty-mount fallback reserved by UE
  // for RuntimeMonitoredDirectories. This report examines Preferences only.
  if(!Parsed)
  {
   Warnings.Add(FString::Printf(TEXT("Auto Reimport mapping unresolved: source='%s', mount='%s'. Source monitoring cannot be certified from this setting; Forge did not change Preferences."),*Entry.SourceDirectory,*Entry.MountPoint));
   continue;
  }
  Directory=FPaths::ConvertRelativePathToFull(Directory);FPaths::NormalizeFilename(Directory);FPaths::CollapseRelativeDirectories(Directory);Directory.RemoveFromEnd(TEXT("/"));
  if(Inside(Source,Directory)||Inside(Directory,Source))Warnings.Add(FString::Printf(TEXT("Auto Reimport may monitor source files: configured='%s', resolved='%s', mount='%s' (Auto Create Assets=%s). Review an exclude wildcard for _Source/* and */_Source/* relative to the monitored root. Existing wildcards and enabled import factories are not certified by this diagnostic; Forge did not change Preferences."),*Entry.SourceDirectory,*Directory,*Mount,Settings.bAutoCreateAssets?TEXT("true"):TEXT("false")));
 }
 return Warnings;
}

static bool SafeFuturePath(const FString& Root,const FString& File,FFailure& Error)
{
 FString ActualRoot;if(!CanonicalPath(Root,ActualRoot))return Reject(Error,TEXT("PROJECT_ROOT_UNAVAILABLE"),Root);
 FString Full=FPaths::ConvertRelativePathToFull(File);FPaths::NormalizeFilename(Full);FPaths::CollapseRelativeDirectories(Full);
 if(!Inside(Full,ActualRoot))return Reject(Error,TEXT("PATH_OUTSIDE_PROJECT"),File);
 FString Parent=FPaths::GetPath(Full);
 while(!IFileManager::Get().DirectoryExists(*Parent))
 {
  const FString Next=FPaths::GetPath(Parent);if(Next==Parent||Next.IsEmpty())return Reject(Error,TEXT("PATH_PARENT_UNAVAILABLE"),File);Parent=Next;
 }
 FString ActualParent;if(!CanonicalPath(Parent,ActualParent)||!Inside(ActualParent,ActualRoot)||!ActualParent.Equals(Parent,ESearchCase::IgnoreCase))return Reject(Error,TEXT("PATH_REPARSE_REFUSED"),File);
 return true;
}
bool ValidateProjectWritePath(const FString& Root,const FString& File,FFailure& Error){return SafeFuturePath(Root,File,Error);}
bool PreviewSourceRelocation(const UForgeSourceLink* Link,const FProfile& Profile,FRelocationPreview& Preview,FFailure& Error)
{
 Preview={};Error={};if(!IsInGameThread())return Reject(Error,TEXT("SOURCE_ART_THREAD_REQUIRED"),TEXT("Editor inspection required"));
 FJob Job;FString State;if(!ResolveLink(Link,Job,State,Error))return false;
 if(State!=TEXT("source_not_with_assets"))return Reject(Error,TEXT("SOURCE_RELOCATION_NOT_REQUIRED"),State);
 if(Link->GetOutermost()->IsDirty())return Reject(Error,TEXT("SOURCE_LINK_HAS_UNSAVED_CHANGES"),Link->GetPathName());
 FString Root;if(!CanonicalPath(FPaths::ProjectDir(),Root)||!CanonicalPath(FPaths::GetPath(Job.Manifest),Preview.SourceFolder))return Reject(Error,TEXT("SOURCE_FOLDER_UNAVAILABLE"),Job.Manifest);
 Preview.TargetFolder=FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(FPackageName::GetLongPackagePath(Link->GetOutermost()->GetName())))/TEXT("_Source");FPaths::NormalizeFilename(Preview.TargetFolder);Preview.JobId=Job.Id;
 if(Inside(Preview.TargetFolder,Preview.SourceFolder)||Inside(Preview.SourceFolder,Preview.TargetFolder))return Reject(Error,TEXT("SOURCE_RELOCATION_OVERLAP"),TEXT("Source/destination folders overlap"));
 if(!ValidateProjectWritePath(Root,Preview.TargetFolder/TEXT(".preflight"),Error))return false;
 TArray<FDependency> Dependencies;if(!Snapshot(Job.Source,Root,Profile,Dependencies,Error,true))return false;
 FDependency Manifest;Manifest.Requested=Job.Manifest;if(!CanonicalPath(Job.Manifest,Manifest.Canonical)||!HashFile(Job.Manifest,Manifest.SHA256,Error))return false;Manifest.Bytes=IFileManager::Get().FileSize(*Job.Manifest);Preview.Files.Add(Manifest);
 FString Library;if(!CanonicalPath(Profile.StandardPackages,Library))return Reject(Error,TEXT("LIBRARY_ROOT_UNAVAILABLE"),Profile.StandardPackages);
 for(const auto& Dependency:Dependencies)
 {
  if(Inside(Dependency.Canonical,Preview.SourceFolder))Preview.Files.Add(Dependency);
  else if(Inside(Dependency.Canonical,Library))Preview.Warnings.Add(TEXT("Standard-library dependency stays in the local toolchain: ")+Dependency.Canonical);
  else return Reject(Error,TEXT("SOURCE_RELOCATION_EXTERNAL_DEPENDENCY"),TEXT("Dependency outside source folder requires an explicit path-remapping design: ")+Dependency.Canonical);
 }
 Preview.Files.Sort([](const FDependency& A,const FDependency& B){return A.Canonical<B.Canonical;});
 TSet<FString> Sources,Targets;
 for(const auto& File:Preview.Files)
 {
  const FString Relative=File.Canonical.RightChop(Preview.SourceFolder.Len()+1);
  if(!RelativeSafe(Relative)||Sources.Contains(File.Canonical.ToLower()))return Reject(Error,TEXT("SOURCE_RELOCATION_AMBIGUOUS_FILE"),File.Canonical);Sources.Add(File.Canonical.ToLower());
  const FString Target=Preview.TargetFolder/Relative;
  if(!ValidateProjectWritePath(Root,Target,Error))return false;
  if(Targets.Contains(Target.ToLower())||IFileManager::Get().FileExists(*Target)||IFileManager::Get().DirectoryExists(*Target))return Reject(Error,TEXT("SOURCE_RELOCATION_TARGET_EXISTS"),Target);Targets.Add(Target.ToLower());Preview.TargetFiles.Add(Target);
 }
 // Check actual incoming references, not folder proximity. Unreadable consumers
 // are unknown, not proof that no other job uses a file about to be moved.
 TArray<FJob> Jobs;if(!ScanJobs(Root,GetDefault<UVFXForgeMcpSettings>()->SourceArtRoot,Jobs,Error))return false;
 TSet<FString> ConsumerFiles;int64 ConsumerBytes=0;
 auto RecordConsumer=[&](const FDependency& File)
 {
  if(ConsumerFiles.Contains(File.Canonical.ToLower()))return true;
  ConsumerFiles.Add(File.Canonical.ToLower());ConsumerBytes+=File.Bytes;
  if(ConsumerFiles.Num()>4096||ConsumerBytes>128*1024*1024)return Reject(Error,TEXT("SOURCE_RELOCATION_CONSUMER_LIMIT"),TEXT("Consumer analysis exceeds4096unique files/128MiB; no ownership clearance"));
  Preview.ConsumerSnapshot.Add(File);return true;
 };
 for(const auto& Other:Jobs)if(Other.Id!=Job.Id)
 {
  TArray<FDependency> Reads;FFailure ConsumerError;
  if(!Snapshot(Other.Source,Root,Profile,Reads,ConsumerError))return Reject(Error,TEXT("SOURCE_RELOCATION_CONSUMER_UNRESOLVED"),Other.Manifest+TEXT(": ")+ConsumerError.Code+TEXT(" ")+ConsumerError.Detail);
  FDependency OtherManifest;OtherManifest.Requested=Other.Manifest;
  if(!CanonicalPath(Other.Manifest,OtherManifest.Canonical)||!HashFile(Other.Manifest,OtherManifest.SHA256,ConsumerError))return Reject(Error,TEXT("SOURCE_RELOCATION_CONSUMER_UNRESOLVED"),Other.Manifest);
  OtherManifest.Bytes=IFileManager::Get().FileSize(*Other.Manifest);if(!RecordConsumer(OtherManifest))return false;
  for(const auto& Read:Reads)
  {
   if(Sources.Contains(Read.Canonical.ToLower()))return Reject(Error,TEXT("SOURCE_RELOCATION_SHARED_DEPENDENCY"),TEXT("Job ")+Other.Id.ToString(EGuidFormats::DigitsWithHyphensLower)+TEXT(" reads ")+Read.Canonical+TEXT("; manifest: ")+Other.Manifest);
   if(!RecordConsumer(Read))return false;
  }
 }
 if(!VerifySnapshot(Preview.ConsumerSnapshot,Error))return false;
 if(!VerifySnapshot(Preview.Files,Error))return false;
 Preview.Warnings.Append(AutoReimportWarnings(Preview.TargetFolder));
 Preview.Warnings.Add(TEXT("Preview only. No source moved, no approval granted. Registered manifest consumers were checked; undeclared external consumers and Designer open-file state are not certified. Recheck job inventory and snapshots before applying; export again after an approved relocation."));
 return true;
}
static TMap<FString,FRelocationPlan> RelocationPlans;
void DiscardSourceRelocation(const FString& Scope,const FString& Token)
{
 if(!IsInGameThread())return;const auto* Plan=RelocationPlans.Find(Token);if(Plan&&Plan->Scope==Scope)RelocationPlans.Remove(Token);
}
bool PlanSourceRelocation(const FString& Scope,const UForgeSourceLink* Link,const FProfile& Profile,FRelocationPlan& Plan,FFailure& Error)
{
 Plan={};if(!IsInGameThread()||Scope.IsEmpty())return Reject(Error,TEXT("SOURCE_ART_SCOPE_REQUIRED"),TEXT("Explicit editor action required"));
 if(!PreviewSourceRelocation(Link,Profile,Plan.Preview,Error))return false;
 const double Now=FPlatformTime::Seconds();for(auto It=RelocationPlans.CreateIterator();It;++It)if(It.Value().Expires<Now)It.RemoveCurrent();
 if(RelocationPlans.Num()>=8)return Reject(Error,TEXT("RELOCATION_PLAN_LIMIT"),TEXT("Eight active plans; close/expire previous plans"));
 Plan.Token=FGuid::NewGuid().ToString();Plan.Scope=Scope;Plan.LinkPath=Link->GetPathName();Plan.Profile=Profile;Plan.Expires=Now+600;RelocationPlans.Add(Plan.Token,Plan);return true;
}
bool ApproveSourceRelocation(const FString& Scope,const FString& Token,bool Reviewed,FFailure& Error)
{
 Error={};if(!IsInGameThread()||Scope.IsEmpty())return Reject(Error,TEXT("SOURCE_ART_SCOPE_REQUIRED"),TEXT("Explicit editor action required"));
 auto* Plan=RelocationPlans.Find(Token);if(!Plan||Plan->Expires<FPlatformTime::Seconds())return Reject(Error,TEXT("RELOCATION_PLAN_EXPIRED_OR_UNKNOWN"),Token);
 if(Plan->Scope!=Scope)return Reject(Error,TEXT("RELOCATION_WRONG_SESSION"),Token);
 if(!Reviewed)return Reject(Error,TEXT("RELOCATION_SOURCE_REVIEW_REQUIRED"),TEXT("Confirm source is saved/closed and undeclared external consumers have been reviewed"));
 Plan->Approved=true;return true;
}
static bool WriteRelocationReceipt(const FRelocationPlan& Plan,const FRelocationReceipt& Receipt)
{
 auto Json=MakeShared<FJsonObject>();Json->SetNumberField(TEXT("schema_version"),1);Json->SetStringField(TEXT("job_id"),Plan.Preview.JobId.ToString(EGuidFormats::DigitsWithHyphensLower));Json->SetStringField(TEXT("status"),Receipt.Status);Json->SetStringField(TEXT("backup_folder"),Receipt.BackupFolder);Json->SetBoolField(TEXT("recovery_verified"),Receipt.RecoveryVerified);Json->SetStringField(TEXT("error_code"),Receipt.Failure.Code);Json->SetStringField(TEXT("error_detail"),Receipt.Failure.Detail);Json->SetStringField(TEXT("recovery"),TEXT("Stop on failure. Inspect actual paths and verified checkpoint files. No crash atomicity or automatic restart recovery is claimed."));
 TArray<TSharedPtr<FJsonValue>> Files;for(int32 I=0;I<Plan.Preview.Files.Num();++I){auto File=MakeShared<FJsonObject>();File->SetStringField(TEXT("source"),Plan.Preview.Files[I].Canonical);File->SetStringField(TEXT("target"),Plan.Preview.TargetFiles[I]);File->SetStringField(TEXT("sha256"),Plan.Preview.Files[I].SHA256);File->SetStringField(TEXT("backup"),Receipt.BackupFolder/TEXT("files")/FString::FromInt(I));File->SetBoolField(TEXT("move_recorded"),Receipt.MovedFiles.Contains(I));Files.Add(MakeShared<FJsonValueObject>(File));}Json->SetArrayField(TEXT("files"),Files);
 FString Text;return FJsonSerializer::Serialize(Json,TJsonWriterFactory<>::Create(&Text))&&FFileHelper::SaveStringToFile(Text,*Receipt.File,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}
bool ApplySourceRelocation(const FString& Scope,const FString& Token,FRelocationReceipt& Receipt)
{
 Receipt={};auto& Error=Receipt.Failure;
 if(!IsInGameThread()||Scope.IsEmpty())return Reject(Error,TEXT("SOURCE_ART_SCOPE_REQUIRED"),TEXT("Explicit editor action required"));
 auto* Found=RelocationPlans.Find(Token);if(!Found||Found->Expires<FPlatformTime::Seconds())return Reject(Error,TEXT("RELOCATION_PLAN_EXPIRED_OR_UNKNOWN"),Token);
 if(Found->Scope!=Scope)return Reject(Error,TEXT("RELOCATION_WRONG_SESSION"),Token);
 if(!Found->Approved)return Reject(Error,TEXT("RELOCATION_NOT_APPROVED"),Token);
 const FRelocationPlan Plan=*Found;RelocationPlans.Remove(Token);
 const FString Root=FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()),Work=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("ForgeSourceArt"));
 if(!ValidateProjectWritePath(Root,Work/TEXT(".writer.lock"),Error)||!IFileManager::Get().MakeDirectory(*Work,true))return false;
 HANDLE Lock=CreateFileW(*(Work/TEXT(".writer.lock")),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,nullptr);
 if(Lock==INVALID_HANDLE_VALUE)return Reject(Error,TEXT("SOURCE_ART_BUSY"),TEXT("Project source writer busy"));struct FClose{HANDLE Value;~FClose(){CloseHandle(Value);}} ProjectGuard{Lock};
 const FString JobWork=Work/Plan.Preview.JobId.ToString(EGuidFormats::DigitsWithHyphensLower);
 if(!ValidateProjectWritePath(Root,JobWork/TEXT(".export.lock"),Error)||!IFileManager::Get().MakeDirectory(*JobWork,true))return false;
 HANDLE JobLock=CreateFileW(*(JobWork/TEXT(".export.lock")),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,nullptr);
 if(JobLock==INVALID_HANDLE_VALUE)return Reject(Error,TEXT("SOURCE_ART_BUSY"),TEXT("Export/import of job busy"));FClose JobGuard{JobLock};
 auto* Link=LoadObject<UForgeSourceLink>(nullptr,*Plan.LinkPath);FRelocationPreview Current;
 if(!Link||!PreviewSourceRelocation(Link,Plan.Profile,Current,Error))return false;
 auto Same=[](const TArray<FDependency>& A,const TArray<FDependency>& B){return A.Num()==B.Num()&&!A.ContainsByPredicate([&](const FDependency& X){return !B.ContainsByPredicate([&](const FDependency& Y){return X.Canonical==Y.Canonical&&X.Requested==Y.Requested&&X.SHA256==Y.SHA256;});});};
 if(Current.JobId!=Plan.Preview.JobId||Current.SourceFolder!=Plan.Preview.SourceFolder||Current.TargetFolder!=Plan.Preview.TargetFolder||Current.TargetFiles!=Plan.Preview.TargetFiles||!Same(Current.Files,Plan.Preview.Files)||!Same(Current.ConsumerSnapshot,Plan.Preview.ConsumerSnapshot))return Reject(Error,TEXT("RELOCATION_PLAN_STALE"),TEXT("Source/consumer inventory/shortcut changed since preview"));
 Receipt.BackupFolder=JobWork/TEXT("relocation")/FGuid::NewGuid().ToString();Receipt.File=Receipt.BackupFolder/TEXT("relocation.receipt.json");
 if(!ValidateProjectWritePath(Root,Receipt.File,Error)||!IFileManager::Get().MakeDirectory(*(Receipt.BackupFolder/TEXT("files")),true))return Reject(Error,TEXT("RELOCATION_BACKUP_FAILED"),Receipt.BackupFolder);
 Receipt.Status=TEXT("prepared");if(!WriteRelocationReceipt(Plan,Receipt))return Reject(Error,TEXT("RELOCATION_RECEIPT_FAILED"),Receipt.File);
 for(int32 I=0;I<Current.Files.Num();++I){FString Hash;const FString Backup=Receipt.BackupFolder/TEXT("files")/FString::FromInt(I);if(IFileManager::Get().Copy(*Backup,*Current.Files[I].Canonical,false,false)!=COPY_OK||!HashFile(Backup,Hash,Error)||Hash!=Current.Files[I].SHA256)return Reject(Error,TEXT("RELOCATION_BACKUP_FAILED"),Backup);}
 Receipt.Status=TEXT("checkpointed");if(!WriteRelocationReceipt(Plan,Receipt))return Reject(Error,TEXT("RELOCATION_RECEIPT_FAILED"),Receipt.File);
 auto FailMove=[&](const TCHAR* Code,const FString& Detail)
 {
  Receipt.Status=TEXT("failed_after_move");Receipt.RecoveryVerified=true;
  for(int32 N=Receipt.MovedFiles.Num()-1;N>=0;--N){int32 I=Receipt.MovedFiles[N];FString Hash;Receipt.RecoveryVerified&=bool(MoveFileExW(*Current.TargetFiles[I],*Current.Files[I].Canonical,MOVEFILE_WRITE_THROUGH))&&HashFile(Current.Files[I].Canonical,Hash,Error)&&Hash==Current.Files[I].SHA256;}
  Receipt.RecoveryVerified&=VerifySnapshot(Current.Files,Error);Error={Code,Detail};if(!Receipt.RecoveryVerified)Error.Detail+=TEXT("; recovery not fully verified");if(!WriteRelocationReceipt(Plan,Receipt))Error.Detail+=TEXT("; failure receipt save failed");return false;
 };
 // Manifest last: do not advertise a new job source until its dependencies move.
 TArray<int32> Order;for(int32 I=0;I<Current.Files.Num();++I)if(!Current.Files[I].Canonical.EndsWith(TEXT(".forge.json")))Order.Add(I);for(int32 I=0;I<Current.Files.Num();++I)if(Current.Files[I].Canonical.EndsWith(TEXT(".forge.json")))Order.Add(I);
 if(!VerifySnapshot(Current.Files,Error)||!VerifySnapshot(Current.ConsumerSnapshot,Error))return false;
 for(int32 I:Order)
 {
  if(!ValidateProjectWritePath(Root,Current.TargetFiles[I],Error)||!IFileManager::Get().MakeDirectory(*FPaths::GetPath(Current.TargetFiles[I]),true))return FailMove(TEXT("RELOCATION_DESTINATION_FAILED"),Current.TargetFiles[I]);
  if(!MoveFileExW(*Current.Files[I].Canonical,*Current.TargetFiles[I],MOVEFILE_WRITE_THROUGH))return FailMove(TEXT("RELOCATION_MOVE_FAILED"),Current.Files[I].Canonical);
  Receipt.MovedFiles.Add(I);FString Hash;if(!HashFile(Current.TargetFiles[I],Hash,Error)||Hash!=Current.Files[I].SHA256)return FailMove(TEXT("RELOCATION_HASH_FAILED"),Current.TargetFiles[I]);
  Receipt.Status=TEXT("moving");if(!WriteRelocationReceipt(Plan,Receipt))return FailMove(TEXT("RELOCATION_RECEIPT_FAILED"),Receipt.File);
 }
 FJob Moved;FString State;if(!ResolveLink(Link,Moved,State,Error)||State==TEXT("source_not_with_assets")||!Moved.Source.StartsWith(Current.TargetFolder+TEXT("/"))||!VerifySnapshot(Current.ConsumerSnapshot,Error))return FailMove(TEXT("RELOCATION_POSTCONDITION_FAILED"),TEXT("Job resolution or consumer changed"));
 Receipt.Status=TEXT("applied");if(!WriteRelocationReceipt(Plan,Receipt))return FailMove(TEXT("RELOCATION_RECEIPT_FAILED"),Receipt.File);return true;
}
bool PlanCreate(const FString& Scope,const FString& Folder,const FString& Name,const FString& Format,int32 Size,bool SRGB,bool Mips,FCreatePlan& Plan,FFailure& Error)
{
 Error={};Plan={};if(!IsInGameThread()||Scope.IsEmpty())return Reject(Error,TEXT("SOURCE_ART_SCOPE_REQUIRED"),TEXT("Authenticated request or explicit editor action required"));
 if((Format!=TEXT("grayscale8")&&Format!=TEXT("rgba8"))||Size<16||Size>8192||!FMath::IsPowerOfTwo(Size)||SRGB)return Reject(Error,TEXT("OUTPUT_CONTRACT_UNSUPPORTED"),TEXT("Initial create supports linear mask grayscale8/RGBA8, power-of-two16..8192"));
 const auto* Settings=GetDefault<UVFXForgeMcpSettings>();Plan.Project=FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());Plan.Folder=Folder;Plan.Name=Name;
 Plan.Placement=Settings->SourceArtPlacement;Plan.SeparateRoot=Settings->SourceArtRoot;
 if(!PreviewPlacement(Plan.Project,Folder,Name,Plan.Placement,Plan.SeparateRoot,Plan.ManifestRelative,Plan.WorkRelative,Error))return false;
 Plan.Id=FGuid::NewGuid();Plan.WorkRelative=TEXT("Saved/ForgeSourceArt")/Plan.Id.ToString(EGuidFormats::DigitsWithHyphensLower);
 Plan.ShortcutPackage=Folder/(TEXT("SRC_")+Name);Plan.Image={Size,Size,Format==TEXT("rgba8")};Plan.SRGB=SRGB;Plan.GenerateMips=Mips;
 auto Plugin=IPluginManager::Get().FindPlugin(TEXT("VFXForge"));if(!Plugin)return Reject(Error,TEXT("TEMPLATE_UNAVAILABLE"),TEXT("Forge plugin unavailable"));
 Plan.Template=Plugin->GetBaseDir()/TEXT("Resources/SourceArt")/(Plan.Image.RGBA?TEXT("MaskRGBA.sbs"):TEXT("MaskGrayscale.sbs"));
 if(!IFileManager::Get().FileExists(*Plan.Template))return Reject(Error,TEXT("TEMPLATE_UNAVAILABLE"),Plan.Template);
 Plan.TemplateMD5=LexToString(FMD5Hash::HashFile(*Plan.Template));
 const FString Source=FPaths::GetPath(Plan.Project/Plan.ManifestRelative)/(Name+TEXT(".sbs"));
 if(!SafeFuturePath(Plan.Project,Source,Error)||!SafeFuturePath(Plan.Project,Plan.Project/Plan.WorkRelative/TEXT("create.receipt.json"),Error))return false;
 if(IFileManager::Get().FileExists(*(Plan.Project/Plan.ManifestRelative))||IFileManager::Get().FileExists(*Source)||FPackageName::DoesPackageExist(Plan.ShortcutPackage)||FindObject<UPackage>(nullptr,*Plan.ShortcutPackage))return Reject(Error,TEXT("SOURCE_JOB_DESTINATION_EXISTS"),TEXT("Source, manifest or shortcut already exists; no overwrite"));
 TArray<FJob> Existing;if(!ScanJobs(Plan.Project,Plan.SeparateRoot,Existing,Error))return false;
 for(const auto& Job:Existing)if(Job.Id==Plan.Id)return Reject(Error,TEXT("DUPLICATE_JOB_ID"),Job.Manifest);
 const double Now=FPlatformTime::Seconds();for(auto It=CreatePlans.CreateIterator();It;++It)if(It.Value().Expires<Now)It.RemoveCurrent();
 if(CreatePlans.Num()>=8)return Reject(Error,TEXT("CREATE_PLAN_LIMIT"),TEXT("Eight active create plans; wait for expiry"));
 Plan.Scope=Scope;Plan.Token=FGuid::NewGuid().ToString();Plan.Expires=Now+600;CreatePlans.Add(Plan.Token,Plan);return true;
}
static bool WriteCreationReceipt(FCreateReceipt& Receipt,const FCreatePlan& Plan)
{
 auto Json=MakeShared<FJsonObject>();Json->SetNumberField(TEXT("schema_version"),1);Json->SetStringField(TEXT("job_id"),Plan.Id.ToString(EGuidFormats::DigitsWithHyphensLower));
 Json->SetStringField(TEXT("status"),Receipt.Status);Json->SetStringField(TEXT("source_relative"),FPaths::GetPath(Plan.ManifestRelative)/(Plan.Name+TEXT(".sbs")));Json->SetStringField(TEXT("manifest_relative"),Plan.ManifestRelative);
 Json->SetStringField(TEXT("shortcut_path"),Receipt.ShortcutPath);Json->SetStringField(TEXT("error_code"),Receipt.Failure.Code);Json->SetStringField(TEXT("error_detail"),Receipt.Failure.Detail);Json->SetStringField(TEXT("updated_utc"),FDateTime::UtcNow().ToIso8601());
 Json->SetStringField(TEXT("recovery"),TEXT("Inspect listed files and shortcut. Never retry over them; source files are retained on partial failure. Remove only reviewed incomplete outputs or choose a new name."));
 TArray<TSharedPtr<FJsonValue>> Files;for(const auto& File:Receipt.CreatedFiles)Files.Add(MakeShared<FJsonValueString>(File));Json->SetArrayField(TEXT("created_files"),Files);
 FString Text;return FJsonSerializer::Serialize(Json,TJsonWriterFactory<>::Create(&Text))&&FFileHelper::SaveStringToFile(Text,*Receipt.File,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}
bool ApplyCreate(const FString& Scope,const FString& Token,FCreateReceipt& Receipt)
{
 Receipt={};auto& Error=Receipt.Failure;
 if(!IsInGameThread()||Scope.IsEmpty())return Reject(Error,TEXT("SOURCE_ART_SCOPE_REQUIRED"),TEXT("Authenticated request or editor action required"));
 const auto* Found=CreatePlans.Find(Token);if(!Found)return Reject(Error,TEXT("CREATE_PLAN_UNKNOWN"),Token);
 if(Found->Scope!=Scope)return Reject(Error,TEXT("CREATE_PLAN_WRONG_SESSION"),TEXT("Plan belongs to another session"));
 FCreatePlan Plan=*Found;CreatePlans.Remove(Token);
 const auto* Settings=GetDefault<UVFXForgeMcpSettings>();
 if(Plan.Expires<FPlatformTime::Seconds()||Plan.Project!=FPaths::ConvertRelativePathToFull(FPaths::ProjectDir())||Plan.Placement!=Settings->SourceArtPlacement||Plan.SeparateRoot!=Settings->SourceArtRoot||!IFileManager::Get().FileExists(*Plan.Template)||Plan.TemplateMD5!=LexToString(FMD5Hash::HashFile(*Plan.Template)))return Reject(Error,TEXT("CREATE_PLAN_STALE"),TEXT("Project, settings, template or expiry changed"));
 // Cross-process lock is held only for this synchronous create operation. A
 // crash releases it; the per-job receipt/source files remain for recovery.
 const FString LockDir=Plan.Project/TEXT("Saved/ForgeSourceArt");
 if(!SafeFuturePath(Plan.Project,LockDir/TEXT(".writer.lock"),Error))return false;
 IFileManager::Get().MakeDirectory(*LockDir,true);
 HANDLE Lock=CreateFileW(*(LockDir/TEXT(".writer.lock")),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,nullptr);
 if(Lock==INVALID_HANDLE_VALUE)return Reject(Error,TEXT("SOURCE_ART_BUSY"),TEXT("Project source-art writer lock unavailable"));
 struct FCloseLock {HANDLE Value;~FCloseLock(){CloseHandle(Value);}} Guard{Lock};
 const FString ManifestFile=Plan.Project/Plan.ManifestRelative,Source=FPaths::GetPath(ManifestFile)/(Plan.Name+TEXT(".sbs"));
 if(!SafeFuturePath(Plan.Project,Source,Error)||!SafeFuturePath(Plan.Project,FPackageName::LongPackageNameToFilename(Plan.ShortcutPackage,FPackageName::GetAssetPackageExtension()),Error))return false;
 if(IFileManager::Get().FileExists(*ManifestFile)||IFileManager::Get().FileExists(*Source)||FPackageName::DoesPackageExist(Plan.ShortcutPackage)||FindObject<UPackage>(nullptr,*Plan.ShortcutPackage))return Reject(Error,TEXT("SOURCE_JOB_DESTINATION_EXISTS"),TEXT("Destination changed after preview"));
 TArray<FJob> Existing;if(!ScanJobs(Plan.Project,Plan.SeparateRoot,Existing,Error))return false;
 for(const auto& Job:Existing)if(Job.Id==Plan.Id)return Reject(Error,TEXT("DUPLICATE_JOB_ID"),Job.Manifest);
 const FString Work=Plan.Project/Plan.WorkRelative;
 if(IFileManager::Get().DirectoryExists(*Work)||!IFileManager::Get().MakeDirectory(*Work,true))return Reject(Error,TEXT("CREATE_WORK_DIRECTORY_FAILED"),Work);
 Receipt.File=Work/TEXT("create.receipt.json");Receipt.Status=TEXT("prepared");
 if(!WriteCreationReceipt(Receipt,Plan))return Reject(Error,TEXT("CREATE_RECEIPT_FAILED"),Receipt.File);
 auto FailPartial=[&](const TCHAR* Code,const FString& Detail)
 {
  Error={Code,Detail};Receipt.Status=TEXT("partial_failure");if(!WriteCreationReceipt(Receipt,Plan))Error.Detail+=TEXT("; receipt update also failed");return false;
 };
 if(!IFileManager::Get().MakeDirectory(*FPaths::GetPath(ManifestFile),true))return FailPartial(TEXT("SOURCE_DIRECTORY_CREATE_FAILED"),ManifestFile);
 FString ActualDirectory;if(!CanonicalPath(FPaths::GetPath(Source),ActualDirectory))return FailPartial(TEXT("SOURCE_DIRECTORY_UNAVAILABLE"),Source);
 FString ProjectRoot;CanonicalPath(Plan.Project,ProjectRoot);if(!Inside(ActualDirectory,ProjectRoot))return FailPartial(TEXT("SOURCE_OUTSIDE_PROJECT"),Source);
 FString SourceText;if(!FFileHelper::LoadFileToString(SourceText,*Plan.Template))return FailPartial(TEXT("TEMPLATE_UNAVAILABLE"),Plan.Template);
 SourceText=SourceText.Replace(TEXT("FORGE_JOB_GUID"),*Plan.Id.ToString(EGuidFormats::DigitsWithHyphensLower));
 SourceText=SourceText.Replace(TEXT("8 8"),*(FString::FromInt(FMath::FloorLog2(Plan.Image.Width))+TEXT(" ")+FString::FromInt(FMath::FloorLog2(Plan.Image.Height))));
 SourceText=SourceText.Replace(TEXT("8x8"),*(FString::FromInt(FMath::FloorLog2(Plan.Image.Width))+TEXT("x")+FString::FromInt(FMath::FloorLog2(Plan.Image.Height))));
 if(!FFileHelper::SaveStringToFile(SourceText,*Source,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,&IFileManager::Get(),FILEWRITE_NoReplaceExisting))return FailPartial(TEXT("SOURCE_CREATE_FAILED"),Source);
 Receipt.CreatedFiles.Add(Source);Receipt.Status=TEXT("source_created");if(!WriteCreationReceipt(Receipt,Plan))return FailPartial(TEXT("CREATE_RECEIPT_FAILED"),Receipt.File);
 auto Json=MakeShared<FJsonObject>();Json->SetNumberField(TEXT("schema_version"),1);Json->SetStringField(TEXT("job_id"),Plan.Id.ToString(EGuidFormats::DigitsWithHyphensLower));Json->SetStringField(TEXT("application"),TEXT("substance_designer"));Json->SetStringField(TEXT("source"),Plan.Name+TEXT(".sbs"));Json->SetStringField(TEXT("template_version"),TEXT("native_mask_v1"));
 auto Output=MakeShared<FJsonObject>();Output->SetStringField(TEXT("kind"),TEXT("texture"));Output->SetStringField(TEXT("identifier"),TEXT("mask"));Output->SetStringField(TEXT("format"),Plan.Image.RGBA?TEXT("rgba8"):TEXT("grayscale8"));Output->SetNumberField(TEXT("width"),Plan.Image.Width);Output->SetNumberField(TEXT("height"),Plan.Image.Height);
 Output->SetStringField(TEXT("creation_target"),Plan.Folder/(TEXT("T_")+Plan.Name));Output->SetBoolField(TEXT("srgb"),Plan.SRGB);Output->SetBoolField(TEXT("generate_mips"),Plan.GenerateMips);Output->SetStringField(TEXT("compression"),Plan.Image.RGBA?TEXT("masks"):TEXT("grayscale"));Output->SetStringField(TEXT("texture_group"),TEXT("Effects"));Output->SetStringField(TEXT("channel_semantics"),Plan.Image.RGBA?TEXT("RGBA=mask channels, alpha=coverage"):TEXT("R=mask"));Output->SetStringField(TEXT("update_rule"),TEXT("explicit_preview_approval_same_asset"));
 Json->SetArrayField(TEXT("outputs"),{MakeShared<FJsonValueObject>(Output)});FString Text;FJsonSerializer::Serialize(Json,TJsonWriterFactory<>::Create(&Text));
 if(!FFileHelper::SaveStringToFile(Text,*ManifestFile,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,&IFileManager::Get(),FILEWRITE_NoReplaceExisting))return FailPartial(TEXT("MANIFEST_CREATE_FAILED"),ManifestFile);
 Receipt.CreatedFiles.Add(ManifestFile);Receipt.Status=TEXT("manifest_created");if(!WriteCreationReceipt(Receipt,Plan))return FailPartial(TEXT("CREATE_RECEIPT_FAILED"),Receipt.File);
 auto* Package=CreatePackage(*Plan.ShortcutPackage);
 TStrongObjectPtr<UForgeSourceLink> Link(NewObject<UForgeSourceLink>(Package,*FPackageName::GetLongPackageAssetName(Plan.ShortcutPackage),RF_Public|RF_Standalone));
 Link->JobId=Plan.Id;Link->ManifestHint=Plan.ManifestRelative;Package->MarkPackageDirty();FAssetRegistryModule::AssetCreated(Link.Get());Receipt.ShortcutPath=Link->GetPathName();
 FSavePackageArgs Args;Args.TopLevelFlags=RF_Public|RF_Standalone;Args.SaveFlags=SAVE_NoError;
 const FString AssetFile=FPackageName::LongPackageNameToFilename(Plan.ShortcutPackage,FPackageName::GetAssetPackageExtension());
 if(!UPackage::SavePackage(Package,Link.Get(),*AssetFile,Args))return FailPartial(TEXT("SOURCE_LINK_SAVE_FAILED"),AssetFile);
 Receipt.CreatedFiles.Add(AssetFile);Receipt.Status=TEXT("created");
 if(!WriteCreationReceipt(Receipt,Plan))return FailPartial(TEXT("CREATE_RECEIPT_FAILED"),Receipt.File);
 return true;
}
}
