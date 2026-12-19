#include "VFXForgeSourceArtJobs.h"
#include "ForgeSourceLink.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "EditorFramework/AssetImportData.h"
#include "Engine/Texture2D.h"
#include "Factories/TextureFactory.h"
#include "Factories/ReimportTextureFactory.h"
#include "EditorReimportHandler.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/SecureHash.h"
#include "HAL/FileManager.h"
#include "UObject/AssetRegistryTagsContext.h"
#include "UObject/MetaData.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/StrongObjectPtr.h"
#include "Serialization/JsonSerializer.h"
#include "IImageWrapperModule.h"
#include "ImageCore.h"
#include "Modules/ModuleManager.h"
#include "Windows/WindowsHWrapper.h"

namespace VFXForgeSourceArt
{
static const FName JobTag(TEXT("ForgeSource.JobId"));
static FDelegateHandle TextureTags;
static TMap<FString,FImportPlan> ImportPlans;
static bool RejectImport(FFailure& Error,const TCHAR* Code,const FString& Detail){Error={Code,Detail};return false;}
static bool DesiredCompressionNone(const FJob& Job){return Job.Image.RGBA&&Job.Compression==TEXT("rgba8_uncompressed");}
static const FName FlipbookTag(TEXT("ForgeSource.Flipbook"));
static FString FlipbookMetadata(const FJob& Job)
{
 if(!Job.IsFlipbook)return FString();
 const auto& C=Job.Flipbook;
 return FString::Printf(TEXT("columns=%d;rows=%d;frames=%d;frame_width=%d;frame_height=%d;padding=%d;order=row_major_top_left;playback=%s;parameter=%s;start=%.17g;end=%.17g;sampling=%s;power=%.17g;last_black=%d;linear=1;channels=R;runtime=G8;mips=disabled"),C.Columns,C.Rows,C.Frames,C.FrameWidth,C.FrameHeight,C.Padding,*C.Playback,*C.Parameter,C.Start,C.End,*C.Sampling,C.Power,C.LastBlack?1:0);
}
static bool InsideImport(const FString& Path,const FString& Root){return Path.Equals(Root,ESearchCase::IgnoreCase)||Path.StartsWith(Root+TEXT("/"),ESearchCase::IgnoreCase);}
void RegisterTextureJobTags()
{
 if(TextureTags.IsValid())return;
 TextureTags=UObject::FAssetRegistryTag::OnGetExtraObjectTagsWithContext.AddLambda([](FAssetRegistryTagsContext Context)
 {
  const auto* Asset=Context.GetObject();if(!Asset||!Asset->IsA<UTexture2D>())return;
  const FString Id=Asset->GetOutermost()->GetMetaData().GetValue(Asset,JobTag);
  if(!Id.IsEmpty())Context.AddTag(UObject::FAssetRegistryTag(JobTag,Id,UObject::FAssetRegistryTag::TT_Alphabetical));
 });
}
void UnregisterTextureJobTags(){UObject::FAssetRegistryTag::OnGetExtraObjectTagsWithContext.Remove(TextureTags);TextureTags.Reset();ImportPlans.Reset();}
static bool FindTexture(const FGuid& Id,FString& Path,FFailure& Error)
{
 auto& Registry=FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
 FARFilter Filter;Filter.ClassPaths.Add(UTexture2D::StaticClass()->GetClassPathName());Filter.TagsAndValues.Add(JobTag,Id.ToString(EGuidFormats::DigitsWithHyphensLower));
 TArray<FAssetData> Matches;Registry.GetAssets(Filter,Matches);
 if(Matches.Num()>1)return RejectImport(Error,TEXT("AMBIGUOUS_BINDING"),TEXT("Multiple textures share this Job ID; no automatic choice"));
 Path=Matches.Num()?Matches[0].GetObjectPathString():FString();return true;
}
static FString TextureFingerprint(const UTexture2D* Texture)
{
 FString Import=Texture->AssetImportData?Texture->AssetImportData->GetFirstFilename():TEXT("none");
 if(Texture->AssetImportData)for(const auto& File:Texture->AssetImportData->GetSourceData().SourceFiles)Import+=File.RelativeFilename+LexToString(File.FileHash)+File.Timestamp.ToIso8601();
 return FString::Printf(TEXT("%s|%s|%lld|%lld|%d|%d|%d|%d|%d|%d|%d|%d"),*Texture->GetPathName(),*Texture->Source.GetIdString(),Texture->Source.GetSizeX(),Texture->Source.GetSizeY(),int32(Texture->Source.GetFormat()),int32(Texture->SRGB),int32(Texture->CompressionSettings.GetValue()),int32(Texture->LODGroup.GetValue()),int32(Texture->MipGenSettings.GetValue()),int32(Texture->Filter.GetValue()),int32(Texture->GetOutermost()->IsDirty()),int32(Texture->CompressionNone))+TEXT("|")+Import+TEXT("|")+Texture->GetOutermost()->GetMetaData().GetValue(Texture,FlipbookTag);
}
static bool VerifyExport(const FJob& Job,const FString& File,const FProfile& Profile,FString& Image,FString& ImageHash,FString& ManifestHash,FFailure& Error)
{
 FString Root,ActualFile,Library;
 const FString ExpectedRoot=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("ForgeSourceArt")/Job.Id.ToString(EGuidFormats::DigitsWithHyphensLower)/TEXT("runs"));
 if(!CanonicalPath(ExpectedRoot,Root)||!CanonicalPath(File,ActualFile)||!InsideImport(ActualFile,Root)||!CanonicalPath(Profile.StandardPackages,Library))return RejectImport(Error,TEXT("EXPORT_RECEIPT_OUTSIDE_JOB"),File);
 if(IFileManager::Get().FileSize(*ActualFile)>8*1024*1024)return RejectImport(Error,TEXT("EXPORT_RECEIPT_LIMIT"),File);
 FString Text;TSharedPtr<FJsonObject> Json;bool Validated=false,Published=false;
 if(!FFileHelper::LoadFileToString(Text,*ActualFile)||!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Json)||!Json||!Json->TryGetBoolField(TEXT("validated"),Validated)||!Validated||!Json->TryGetBoolField(TEXT("published"),Published)||!Published)return RejectImport(Error,TEXT("EXPORT_NOT_VERIFIED"),File);
 FString Source,RecordedManifest,RecordedImage;
 if(!Json->TryGetStringField(TEXT("source"),Source)||!Source.Equals(Job.Source,ESearchCase::IgnoreCase)||!Json->TryGetStringField(TEXT("published_image"),Image)||!Json->TryGetStringField(TEXT("published_sha256"),RecordedImage)||RecordedImage.Len()!=64||!Json->TryGetStringField(TEXT("manifest_sha256"),RecordedManifest))return RejectImport(Error,TEXT("EXPORT_RECEIPT_UNVERIFIABLE"),TEXT("Missing source/manifest/image hashes; export again"));
 const FString ExportRoot=FPaths::GetPath(Root)/TEXT("exports");FString ActualImage;
 if(!CanonicalPath(Image,ActualImage)||!InsideImport(ActualImage,ExportRoot))return RejectImport(Error,TEXT("EXPORT_IMAGE_OUTSIDE_JOB"),Image);
 if(!HashFile(Image,ImageHash,Error)||ImageHash!=RecordedImage)return RejectImport(Error,TEXT("EXPORT_IMAGE_CHANGED"),Image);
 if(!HashFile(Job.Manifest,ManifestHash,Error)||ManifestHash!=RecordedManifest)return RejectImport(Error,TEXT("EXPORT_MANIFEST_CHANGED"),Job.Manifest);
 const TArray<TSharedPtr<FJsonValue>>* Dependencies=nullptr;
 if(!Json->TryGetArrayField(TEXT("dependencies"),Dependencies)||Dependencies->IsEmpty()||Dependencies->Num()>256)return RejectImport(Error,TEXT("EXPORT_RECEIPT_UNVERIFIABLE"),TEXT("Dependency snapshot required"));
 FString Project;CanonicalPath(FPaths::ProjectDir(),Project);TArray<FDependency> Files;bool FoundSource=false;
 for(const auto& Value:*Dependencies)
 {
  if(!Value.IsValid()||Value->Type!=EJson::Object)return RejectImport(Error,TEXT("EXPORT_RECEIPT_UNVERIFIABLE"),TEXT("Malformed dependency"));
  auto Item=Value->AsObject();FDependency Dependency;
  if(!Item->TryGetStringField(TEXT("requested"),Dependency.Requested)||!Item->TryGetStringField(TEXT("canonical"),Dependency.Canonical)||!Item->TryGetStringField(TEXT("sha256"),Dependency.SHA256)||Dependency.SHA256.Len()!=64||(!InsideImport(Dependency.Canonical,Project)&&!InsideImport(Dependency.Canonical,Library)))return RejectImport(Error,TEXT("EXPORT_DEPENDENCY_OUTSIDE_ROOT"),TEXT("Invalid dependency contract"));
  FoundSource|=Dependency.Requested.Equals(Job.Source,ESearchCase::IgnoreCase);Files.Add(Dependency);
 }
 if(!FoundSource||!VerifySnapshot(Files,Error))return RejectImport(Error,TEXT("EXPORT_SOURCE_CHANGED"),TEXT("Source snapshot no longer current"));
 FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));return DecodePNG(Image,Job.Image,Error);
}
bool PreviewImport(const FString& Scope,const UForgeSourceLink* Link,const FString& ExportReceipt,const FProfile& Profile,FImportPlan& Plan,FFailure& Error,bool RegisterPlan)
{
 Plan={};Error={};if(!IsInGameThread()||Scope.IsEmpty())return RejectImport(Error,TEXT("SOURCE_ART_SCOPE_REQUIRED"),TEXT("Request or editor-action scope required"));
 FString State;if(!ResolveLink(Link,Plan.Job,State,Error))return false;
 if(!VerifyExport(Plan.Job,ExportReceipt,Profile,Plan.Image,Plan.ImageHash,Plan.ManifestHash,Error))return false;
 Plan.ReceiptFile=ExportReceipt;if(!HashFile(ExportReceipt,Plan.ReceiptHash,Error)||!FindTexture(Plan.Job.Id,Plan.TargetPath,Error))return false;
 Plan.Update=!Plan.TargetPath.IsEmpty();
 if(Plan.Update)
 {
  Plan.NeedsWrite=false;Plan.Reimport=false;
  auto* Texture=LoadObject<UTexture2D>(nullptr,*Plan.TargetPath);if(!Texture)return RejectImport(Error,TEXT("BOUND_TEXTURE_MISSING"),Plan.TargetPath);
  if(Texture->GetOutermost()->IsDirty())return RejectImport(Error,TEXT("TARGET_HAS_UNSAVED_CHANGES"),Plan.TargetPath);
  if(Texture->Source.GetNumBlocks()!=1||Texture->Source.GetNumLayers()!=1||Texture->Source.GetNumSlices()!=1)return RejectImport(Error,TEXT("TEXTURE_TOPOLOGY_UNSUPPORTED"),TEXT("Initial importer supports single-block single-layer2D texture only"));
  Plan.TargetFingerprint=TextureFingerprint(Texture);
  const FString AssetFile=FPackageName::LongPackageNameToFilename(Texture->GetOutermost()->GetName(),FPackageName::GetAssetPackageExtension());
  if(!HashFile(AssetFile,Plan.DiskHash,Error))return false;
  if(Texture->Source.GetSizeX()!=Plan.Job.Image.Width||Texture->Source.GetSizeY()!=Plan.Job.Image.Height){Plan.NeedsWrite=true;Plan.Reimport=true;Plan.Diff.Add(FString::Printf(TEXT("resolution %lldx%lld -> %dx%d"),Texture->Source.GetSizeX(),Texture->Source.GetSizeY(),Plan.Job.Image.Width,Plan.Job.Image.Height));}
  if(Texture->SRGB!=Plan.Job.SRGB)Plan.Diff.Add(TEXT("sRGB setting changes"));
  if(Texture->CompressionSettings!=(Plan.Job.Image.RGBA?TC_Masks:TC_Grayscale))Plan.Diff.Add(TEXT("compression setting changes"));
  if(bool(Texture->CompressionNone)!=DesiredCompressionNone(Plan.Job))Plan.Diff.Add(FString::Printf(TEXT("CompressionNone %s -> %s (manifest compression=%s)"),Texture->CompressionNone?TEXT("true"):TEXT("false"),DesiredCompressionNone(Plan.Job)?TEXT("true"):TEXT("false"),*Plan.Job.Compression));
  if(Texture->LODGroup!=TEXTUREGROUP_Effects)Plan.Diff.Add(TEXT("texture group -> Effects"));
  if(Texture->MipGenSettings!=(Plan.Job.GenerateMips?TMGS_FromTextureGroup:TMGS_NoMipmaps))Plan.Diff.Add(TEXT("mip generation setting changes"));
  Plan.SettingsDrift=Texture->SRGB!=Plan.Job.SRGB||Texture->CompressionSettings!=(Plan.Job.Image.RGBA?TC_Masks:TC_Grayscale)||bool(Texture->CompressionNone)!=DesiredCompressionNone(Plan.Job)||Texture->LODGroup!=TEXTUREGROUP_Effects||Texture->MipGenSettings!=(Plan.Job.GenerateMips?TMGS_FromTextureGroup:TMGS_NoMipmaps);
  if(Texture->GetOutermost()->GetMetaData().GetValue(Texture,FlipbookTag)!=FlipbookMetadata(Plan.Job)){Plan.Diff.Add(TEXT("flipbook grid/playback metadata changes"));Plan.SettingsDrift=true;}
  Plan.NeedsWrite|=!Plan.Diff.IsEmpty();
  Plan.TargetMoved=Plan.TargetPath!=Plan.Job.CreationTarget+TEXT(".")+FPackageName::GetLongPackageAssetName(Plan.Job.CreationTarget);
  if(Plan.TargetMoved)Plan.Diff.Add(TEXT("target_moved: identity resolved by Job ID; movement is not a reimport reason"));
  if(!Texture->AssetImportData||Texture->AssetImportData->GetSourceData().SourceFiles.Num()!=1||Texture->AssetImportData->GetSourceData().SourceFiles[0].FileHash!=FMD5Hash::HashFile(*Plan.Image)){Plan.NeedsWrite=true;Plan.Reimport=true;Plan.Diff.Add(TEXT("output_changed: source image content differs from native import data"));}
  else
  {
   FString OriginalImage,CurrentImage;
   if(!CanonicalPath(Texture->AssetImportData->GetFirstFilename(),OriginalImage)||!CanonicalPath(Plan.Image,CurrentImage)||!OriginalImage.Equals(CurrentImage,ESearchCase::IgnoreCase))
   {Plan.NeedsWrite=true;Plan.ImportPathChanged=true;Plan.Diff.Add(TEXT("native import source path changes; identical pixels need no reimport: ")+Texture->AssetImportData->GetFirstFilename()+TEXT(" -> ")+Plan.Image);}
  }
  // ImportData is evidence of the last import, not proof that the current base
  // source pixels still match it. Compare native decoded bytes, including alpha.
  TArray<uint8> Encoded;FImage Decoded;TArray64<uint8> Pixels;
  if(!FFileHelper::LoadFileToArray(Encoded,*Plan.Image)||!FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper")).DecompressImage(Encoded.GetData(),Encoded.Num(),Decoded)||!Texture->Source.GetMipData(Pixels,0))return RejectImport(Error,TEXT("TEXTURE_SOURCE_UNVERIFIABLE"),Plan.TargetPath);
  const ERawImageFormat::Type Format=Plan.Job.Image.RGBA?ERawImageFormat::BGRA8:ERawImageFormat::G8;
  if(Decoded.Format!=Format)return RejectImport(Error,TEXT("TEXTURE_SOURCE_UNVERIFIABLE"),TEXT("Unexpected native decode format"));
  if(Texture->Source.GetFormat()!=(Plan.Job.Image.RGBA?TSF_BGRA8:TSF_G8)||Decoded.RawData.Num()!=Pixels.Num()||FMemory::Memcmp(Decoded.RawData.GetData(),Pixels.GetData(),Pixels.Num())!=0)
  {Plan.Reimport=true;Plan.NeedsWrite=true;Plan.Diff.Add(TEXT("output_changed: current texture source bytes differ from verified PNG"));}
  Plan.OutputChanged=Plan.Reimport;
 }
 else
 {
  Plan.TargetPath=Plan.Job.CreationTarget+TEXT(".")+FPackageName::GetLongPackageAssetName(Plan.Job.CreationTarget);
  if(FPackageName::DoesPackageExist(Plan.Job.CreationTarget)||FindObject<UPackage>(nullptr,*Plan.Job.CreationTarget))return RejectImport(Error,TEXT("UNLINKED_TARGET_EXISTS"),TEXT("Never overwrite an asset without this Job ID"));
  Plan.Diff.Add(TEXT("create new linked texture"));
  Plan.OutputChanged=true;
 }
 if(Plan.Job.Image.RGBA)Plan.RenderWarnings.Add(DesiredCompressionNone(Plan.Job)?TEXT("Manifest explicitly requests rgba8_uncompressed: TC_Masks with CompressionNone=true. Base storage estimate is 4 bytes per texel; a full mip chain adds approximately one third. This is not measured VRAM. Check actual platform format, mips and visual quality; existing Masks jobs are not switched automatically."):TEXT("TC_Masks uses platform-dependent lossy compression. Exact imported PNG bytes do not guarantee identical rendered RGB/alpha or mip edges. Review the material on dark and bright backgrounds; Forge will not silently disable compression."));
 if(Plan.Job.IsFlipbook)Plan.RenderWarnings.Add(TEXT("Linear G8 chosen for exact8-bit mask samples rather than lossy BC4. Authored G16 bake is preserved separately; runtime export explicitly quantizes to8-bit. No mips: avoids cross-cell bleed; minification can alias. Consumer must apply declared grid, inner-frame padding UV and random_static spawn/hold when requested. Import does not verify Niagara playback."));
 if(!RegisterPlan)return true;
 const double Now=FPlatformTime::Seconds();for(auto It=ImportPlans.CreateIterator();It;++It)if(It.Value().Expires<Now)It.RemoveCurrent();
 if(ImportPlans.Num()>=8)return RejectImport(Error,TEXT("IMPORT_PLAN_LIMIT"),TEXT("Eight active import plans"));
 Plan.Token=FGuid::NewGuid().ToString();Plan.Scope=Scope;Plan.LinkPath=Link->GetPathName();Plan.Expires=Now+600;ImportPlans.Add(Plan.Token,Plan);return true;
}
bool InspectJobState(const UForgeSourceLink* Link,const FProfile* Profile,FJobStateReport& Report,FFailure& Error)
{
 Report={};Error={};if(!IsInGameThread())return RejectImport(Error,TEXT("SOURCE_ART_THREAD_REQUIRED"),TEXT("Editor inspection required"));
 FJob Job;FString Placement;if(!ResolveLink(Link,Job,Placement,Error)){Report.PrimaryState=Placement;return false;}
 if(Placement==TEXT("source_missing")){Report.PrimaryState=Placement;Report.States.Add(Placement);return true;}
 if(Placement==TEXT("source_not_with_assets"))Report.States.Add(Placement);
 auto Unknown=[&](const FString& Why){Report.States.AddUnique(TEXT("export_stale_or_unknown"));Report.Limitations.Add(Why);Report.PrimaryState=Report.States[0];return true;};
 if(!Profile)return Unknown(TEXT("Local toolchain profile unavailable; current export cannot be verified"));
 const FString Runs=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("ForgeSourceArt")/Job.Id.ToString(EGuidFormats::DigitsWithHyphensLower)/TEXT("runs"));
 FString ActualRuns;
 if(!CanonicalPath(Runs,ActualRuns)||!ActualRuns.Equals(Runs,ESearchCase::IgnoreCase))return Unknown(TEXT("Receipt directory missing or reparse traversal refused"));
 TArray<FString> Files;IFileManager::Get().FindFiles(Files,*(Runs/TEXT("*.receipt.json")),true,false);
 if(Files.IsEmpty())return Unknown(TEXT("No export receipt"));
 if(Files.Num()>128)return Unknown(TEXT("Receipt scan limit128; no receipts silently omitted"));
 TSharedPtr<FJsonObject> Latest;FDateTime LatestAt=FDateTime::MinValue();bool Tie=false;int64 Total=0;
 for(const auto& Name:Files)
 {
  const FString File=Runs/Name;const int64 Size=IFileManager::Get().FileSize(*File);Total+=Size;
  FString ActualFile;if(!CanonicalPath(File,ActualFile)||!ActualFile.Equals(File,ESearchCase::IgnoreCase))return Unknown(TEXT("Receipt reparse traversal refused"));
  if(Size<0||Size>8*1024*1024||Total>32*1024*1024)return Unknown(TEXT("Receipt byte scan limit exceeded"));
  FString Text,Started,Source;TSharedPtr<FJsonObject> Json;FDateTime At;
  if(!FFileHelper::LoadFileToString(Text,*File)||!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Json)||!Json||!Json->TryGetStringField(TEXT("source"),Source)||Source.IsEmpty()||!Json->TryGetStringField(TEXT("started_utc"),Started)||!FDateTime::ParseIso8601(*Started,At))return Unknown(TEXT("Malformed export receipt: ")+Name);
  if(At==LatestAt)Tie=true;
  if(At>LatestAt){LatestAt=At;Latest=Json;Report.ReceiptFile=File;Tie=false;}
 }
 if(!Latest||Tie)return Unknown(TEXT("Latest export identity is ambiguous"));
 // Historical receipts may name a source's former location. They remain
 // evidence but cannot veto a newer current export after explicit relocation.
 FString LatestSource;if(!Latest->TryGetStringField(TEXT("source"),LatestSource)||!LatestSource.Equals(Job.Source,ESearchCase::IgnoreCase))return Unknown(TEXT("Latest export source differs from current location; export again"));
 bool Validated=false,Published=false;FString Image;
 if(!Latest->TryGetBoolField(TEXT("validated"),Validated)||!Validated||!Latest->TryGetBoolField(TEXT("published"),Published)||!Published)return Unknown(TEXT("Latest export is not validated/published; inspect receipt"));
 if(!Latest->TryGetStringField(TEXT("published_image"),Image))return Unknown(TEXT("Receipt has no output identity"));
 if(!IFileManager::Get().FileExists(*Image))
 {
  FString Parent,Expected;const FString Exports=FPaths::GetPath(Runs)/TEXT("exports");
  if(!CanonicalPath(Exports,Expected)||!CanonicalPath(FPaths::GetPath(Image),Parent)||Parent!=Expected)return Unknown(TEXT("Missing output location is unsafe or unavailable"));
  Report.States.Add(TEXT("output_missing"));Report.PrimaryState=Report.States[0];return true;
 }
 FImportPlan Plan;FFailure CompareError;
 if(!PreviewImport(TEXT("source-art-state-inspection"),Link,Report.ReceiptFile,*Profile,Plan,CompareError,false))
 {
  if(CompareError.Code==TEXT("AMBIGUOUS_BINDING")){Report.States.Add(TEXT("ambiguous_binding"));Report.PrimaryState=TEXT("ambiguous_binding");return true;}
  return Unknown(CompareError.Code+TEXT(": ")+CompareError.Detail);
 }
 Report.TargetPath=Plan.TargetPath;Report.VerifiedCurrent=true;
 if(Plan.OutputChanged)Report.States.Add(TEXT("output_changed"));
 if(Plan.SettingsDrift)Report.States.Add(TEXT("settings_drift"));
 if(Plan.TargetMoved)Report.States.Add(TEXT("target_moved"));
 if(Plan.ImportPathChanged){Report.States.AddUnique(TEXT("export_stale_or_unknown"));Report.Limitations.Add(TEXT("Native import filename needs explicit previewed metadata repair; not pixel reimport"));}
 if(Report.States.IsEmpty())Report.States.Add(TEXT("up_to_date"));
 Report.PrimaryState=Report.States[0];return true;
}
bool ApproveImport(const FString& Scope,const FString& Token,FFailure& Error)
{
 Error={};if(!IsInGameThread()||Scope.IsEmpty())return RejectImport(Error,TEXT("SOURCE_ART_SCOPE_REQUIRED"),TEXT("Request scope required"));
 auto* Plan=ImportPlans.Find(Token);if(!Plan||Plan->Expires<FPlatformTime::Seconds())return RejectImport(Error,TEXT("IMPORT_PLAN_EXPIRED_OR_UNKNOWN"),Token);
 if(Plan->Scope!=Scope)return RejectImport(Error,TEXT("IMPORT_PLAN_WRONG_SESSION"),Token);
 Plan->Approved=true;return true;
}
bool ApproveReviewedImport(const FString& Scope,const FString& Token,const FString& Target,const FString& ImageHash,const FString& ManifestHash,bool AcknowledgeWarnings,FFailure& Error)
{
 Error={};if(!IsInGameThread()||Scope.IsEmpty())return RejectImport(Error,TEXT("SOURCE_ART_SCOPE_REQUIRED"),TEXT("Request scope required"));
 const auto* Plan=ImportPlans.Find(Token);
 if(!Plan||Plan->Expires<FPlatformTime::Seconds())return RejectImport(Error,TEXT("IMPORT_PLAN_EXPIRED_OR_UNKNOWN"),Token);
 if(Plan->Scope!=Scope)return RejectImport(Error,TEXT("IMPORT_PLAN_WRONG_SESSION"),Token);
 if(Target!=Plan->TargetPath||ImageHash!=Plan->ImageHash||ManifestHash!=Plan->ManifestHash)return RejectImport(Error,TEXT("IMPORT_REVIEW_MISMATCH"),TEXT("Echo target_path, image_sha256 and manifest_sha256 from the reviewed preview."));
 if(!Plan->RenderWarnings.IsEmpty()&&!AcknowledgeWarnings)return RejectImport(Error,TEXT("IMPORT_WARNINGS_NOT_ACKNOWLEDGED"),TEXT("Review render_warnings before explicit acknowledgement; this does not approve CLI diagnostics."));
 return ApproveImport(Scope,Token,Error);
}
static bool SaveTexture(UTexture2D* Texture,const FString& File)
{
 FSavePackageArgs Args;Args.TopLevelFlags=RF_Public|RF_Standalone;Args.SaveFlags=SAVE_NoError;
 return UPackage::SavePackage(Texture->GetOutermost(),Texture,*File,Args);
}
static bool SaveImportReceipt(FImportReceipt& Receipt,const FImportPlan& Plan)
{
 auto Json=MakeShared<FJsonObject>();Json->SetNumberField(TEXT("schema_version"),1);Json->SetStringField(TEXT("job_id"),Plan.Job.Id.ToString(EGuidFormats::DigitsWithHyphensLower));Json->SetStringField(TEXT("asset_path"),Receipt.AssetPath);Json->SetStringField(TEXT("status"),Receipt.Status);Json->SetStringField(TEXT("backup_file"),Receipt.BackupFile);Json->SetStringField(TEXT("before_disk_sha256"),Plan.DiskHash);Json->SetStringField(TEXT("image_sha256"),Plan.ImageHash);Json->SetStringField(TEXT("error_code"),Receipt.Failure.Code);Json->SetStringField(TEXT("error_detail"),Receipt.Failure.Detail);Json->SetBoolField(TEXT("memory_restored"),Receipt.MemoryRestored);Json->SetBoolField(TEXT("disk_restored"),Receipt.DiskRestored);
 TArray<TSharedPtr<FJsonValue>> Warnings;for(const auto& Warning:Plan.RenderWarnings)Warnings.Add(MakeShared<FJsonValueString>(Warning));Json->SetArrayField(TEXT("render_warnings"),Warnings);Json->SetStringField(TEXT("render_validation"),TEXT("not_performed_by_import"));
 Json->SetStringField(TEXT("recovery"),TEXT("Stop on failure. Inspect actual asset and backup; restore only the exact asset path after reviewing receipt. No disk atomicity or automatic crash recovery is claimed."));FString Text;return FJsonSerializer::Serialize(Json,TJsonWriterFactory<>::Create(&Text))&&FFileHelper::SaveStringToFile(Text,*Receipt.ReceiptFile,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}
bool ApplyImport(const FString& Scope,const FString& Token,const FProfile& Profile,FImportReceipt& Receipt)
{
 Receipt={};auto& Error=Receipt.Failure;
 if(!IsInGameThread()||Scope.IsEmpty())return RejectImport(Error,TEXT("SOURCE_ART_SCOPE_REQUIRED"),TEXT("Request scope required"));
 auto* Found=ImportPlans.Find(Token);if(!Found||Found->Expires<FPlatformTime::Seconds())return RejectImport(Error,TEXT("IMPORT_PLAN_EXPIRED_OR_UNKNOWN"),Token);
 if(Found->Scope!=Scope)return RejectImport(Error,TEXT("IMPORT_PLAN_WRONG_SESSION"),Token);
 if(!Found->Approved)return RejectImport(Error,TEXT("IMPORT_NOT_APPROVED"),TEXT("Preview and explicit approval required"));
 FImportPlan Plan=*Found;ImportPlans.Remove(Token);Receipt.AssetPath=Plan.TargetPath;
 FJob Current;FString State;auto* Link=LoadObject<UForgeSourceLink>(nullptr,*Plan.LinkPath);if(!Link||!ResolveLink(Link,Current,State,Error))return false;
 FString Image,ImageHash,ManifestHash,ReceiptHash,Target;
 if(!VerifyExport(Current,Plan.ReceiptFile,Profile,Image,ImageHash,ManifestHash,Error)||!HashFile(Plan.ReceiptFile,ReceiptHash,Error)||ImageHash!=Plan.ImageHash||ManifestHash!=Plan.ManifestHash||ReceiptHash!=Plan.ReceiptHash)return RejectImport(Error,TEXT("IMPORT_PLAN_STALE"),TEXT("Export/manifest/source changed after preview"));
 if(!FindTexture(Current.Id,Target,Error))return false;
 if((Plan.Update&&Target!=Plan.TargetPath)||(!Plan.Update&&!Target.IsEmpty()))return RejectImport(Error,TEXT("IMPORT_PLAN_STALE"),TEXT("Job binding changed"));
 TStrongObjectPtr<UTexture2D> Texture(Plan.Update?LoadObject<UTexture2D>(nullptr,*Target):nullptr);
 if(Plan.Update&&!Texture)return RejectImport(Error,TEXT("BOUND_TEXTURE_MISSING"),Target);
 const FString PackageName=Plan.Update?Texture->GetOutermost()->GetName():Current.CreationTarget;
 const FString AssetFile=FPackageName::LongPackageNameToFilename(PackageName,FPackageName::GetAssetPackageExtension());
 if(!ValidateProjectWritePath(FPaths::ProjectDir(),AssetFile,Error))return false;
 if(Plan.Update)
 {
  FString Hash;if(TextureFingerprint(Texture.Get())!=Plan.TargetFingerprint||!HashFile(AssetFile,Hash,Error)||Hash!=Plan.DiskHash)return RejectImport(Error,TEXT("IMPORT_PLAN_STALE"),TEXT("Texture changed after preview"));
  for(const TCHAR* Extension:{TEXT(".uexp"),TEXT(".ubulk"),TEXT(".upayload")})if(IFileManager::Get().FileExists(*FPaths::ChangeExtension(AssetFile,Extension)))return RejectImport(Error,TEXT("TEXTURE_SIDECAR_UNSUPPORTED"),TEXT("Sidecar backup adapter not accepted"));
 }
 else if(FPackageName::DoesPackageExist(PackageName)||FindObject<UPackage>(nullptr,*PackageName))return RejectImport(Error,TEXT("UNLINKED_TARGET_EXISTS"),PackageName);
 if(Plan.Update&&!Plan.NeedsWrite){Receipt.Status=TEXT("unchanged");return true;}
 const FString Work=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("ForgeSourceArt")/Current.Id.ToString(EGuidFormats::DigitsWithHyphensLower));
 if(!ValidateProjectWritePath(FPaths::ProjectDir(),Work/TEXT(".export.lock"),Error))return false;
 HANDLE Lock=CreateFileW(*(Work/TEXT(".export.lock")),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,nullptr);
 if(Lock==INVALID_HANDLE_VALUE)return RejectImport(Error,TEXT("SOURCE_ART_BUSY"),TEXT("Export/import of this job is busy"));
 struct FClose{HANDLE Value;~FClose(){CloseHandle(Value);}} Guard{Lock};
 const FString Backup=Work/TEXT("backups")/FGuid::NewGuid().ToString();
 if(!ValidateProjectWritePath(FPaths::ProjectDir(),Backup/TEXT("import.receipt.json"),Error)||!IFileManager::Get().MakeDirectory(*Backup,true))return RejectImport(Error,TEXT("BACKUP_CREATE_FAILED"),Backup);
 Receipt.ReceiptFile=Backup/TEXT("import.receipt.json");Receipt.Status=TEXT("prepared");
 if(!SaveImportReceipt(Receipt,Plan))return RejectImport(Error,TEXT("IMPORT_RECEIPT_FAILED"),Receipt.ReceiptFile);
 TStrongObjectPtr<UTexture2D> Snapshot;
 const FString BeforeFlipbook=Texture?Texture->GetOutermost()->GetMetaData().GetValue(Texture.Get(),FlipbookTag):FString();
 if(Plan.Update)
 {
  Receipt.BackupFile=Backup/TEXT("target.uasset");FString BackupHash;
  if(IFileManager::Get().Copy(*Receipt.BackupFile,*AssetFile,false,false)!=COPY_OK||!HashFile(Receipt.BackupFile,BackupHash,Error)||BackupHash!=Plan.DiskHash)return RejectImport(Error,TEXT("ASSET_BACKUP_FAILED"),Receipt.BackupFile);
  Snapshot.Reset(DuplicateObject<UTexture2D>(Texture.Get(),GetTransientPackage()));
 }
 Receipt.Status=TEXT("checkpointed");if(!SaveImportReceipt(Receipt,Plan))return RejectImport(Error,TEXT("IMPORT_RECEIPT_FAILED"),Receipt.ReceiptFile);
 auto FailAfterWrite=[&](const TCHAR* Code,const FString& Detail)
 {
  Error={Code,Detail};Receipt.Status=TEXT("failed_after_write");
  if(Plan.Update&&Texture&&Snapshot)
  {
   Texture->Modify();Texture->PreEditChange(nullptr);Texture->Source=Snapshot->Source.CopyTornOff();Texture->Source.SetOwner(Texture.Get());
   Texture->SRGB=Snapshot->SRGB;Texture->CompressionSettings=Snapshot->CompressionSettings;Texture->CompressionNone=Snapshot->CompressionNone;Texture->LODGroup=Snapshot->LODGroup;Texture->MipGenSettings=Snapshot->MipGenSettings;Texture->Filter=Snapshot->Filter;
   Texture->GetOutermost()->GetMetaData().SetValue(Texture.Get(),FlipbookTag,*BeforeFlipbook);
   if(Texture->AssetImportData&&Snapshot->AssetImportData){auto Files=Snapshot->AssetImportData->GetSourceData().SourceFiles;Texture->AssetImportData->SetSourceFiles(MoveTemp(Files));}
   Texture->PostEditChange();Texture->GetOutermost()->SetDirtyFlag(false);Receipt.MemoryRestored=TextureFingerprint(Texture.Get())==Plan.TargetFingerprint;
   if(!Receipt.MemoryRestored)Texture->GetOutermost()->SetDirtyFlag(true);
   const FString Restore=Backup/TEXT("restore.uasset.pending");FString Hash;
   Receipt.DiskRestored=IFileManager::Get().Copy(*Restore,*Receipt.BackupFile,false,false)==COPY_OK&&MoveFileExW(*Restore,*AssetFile,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)&&HashFile(AssetFile,Hash,Error)&&Hash==Plan.DiskHash;
   // Restore errors must not erase the original operation failure.
   Error={Code,Detail};if(!Receipt.MemoryRestored||!Receipt.DiskRestored)Error.Detail+=TEXT("; recovery not fully verified");
  }
  if(!SaveImportReceipt(Receipt,Plan))Error.Detail+=TEXT("; failure receipt save failed");return false;
 };
 if(Plan.Update&&Plan.Reimport)
 {
  TStrongObjectPtr<UReimportTextureFactory> Factory(NewObject<UReimportTextureFactory>());
  if(!FReimportManager::Instance()->Reimport(Texture.Get(),false,false,Image,Factory.Get(),INDEX_NONE,false,true,false))return FailAfterWrite(TEXT("NATIVE_REIMPORT_FAILED"),Target);
 }
 else if(!Plan.Update)
 {
  auto* Package=CreatePackage(*PackageName);TStrongObjectPtr<UTextureFactory> Factory(NewObject<UTextureFactory>());Factory->bDeferCompression=false;bool Cancelled=false;
  Texture.Reset(Cast<UTexture2D>(Factory->ImportObject(UTexture2D::StaticClass(),Package,*FPackageName::GetLongPackageAssetName(PackageName),RF_Public|RF_Standalone,Image,nullptr,Cancelled)));
  if(!Texture)return FailAfterWrite(TEXT("NATIVE_IMPORT_FAILED"),PackageName);
 }
 else if(Texture->AssetImportData)Texture->AssetImportData->Update(Image);
 // UTexture::Modify cancels/finishes any asynchronous build before gamma or
 // source semantics change. FactoryCreateFile itself starts PostEditChange.
 Texture->Modify();Texture->PreEditChange(nullptr);
 Texture->SRGB=Current.SRGB;Texture->CompressionSettings=Current.Image.RGBA?TC_Masks:TC_Grayscale;Texture->CompressionNone=DesiredCompressionNone(Current);Texture->LODGroup=TEXTUREGROUP_Effects;Texture->MipGenSettings=Current.GenerateMips?TMGS_FromTextureGroup:TMGS_NoMipmaps;
 Texture->GetOutermost()->GetMetaData().SetValue(Texture.Get(),JobTag,*Current.Id.ToString(EGuidFormats::DigitsWithHyphensLower));Texture->PostEditChange();
 Texture->GetOutermost()->GetMetaData().SetValue(Texture.Get(),FlipbookTag,*FlipbookMetadata(Current));
 const int32 ImportCount=Texture->AssetImportData?Texture->AssetImportData->GetSourceData().SourceFiles.Num():0;
 const FString ActualImportHash=ImportCount==1?LexToString(Texture->AssetImportData->GetSourceData().SourceFiles[0].FileHash):TEXT("missing");
 const FString ExpectedImportHash=LexToString(FMD5Hash::HashFile(*Image));
 FString ActualImportPath,ExpectedImportPath;
 const bool PathMatches=Texture->AssetImportData&&CanonicalPath(Texture->AssetImportData->GetFirstFilename(),ActualImportPath)&&CanonicalPath(Image,ExpectedImportPath)&&ActualImportPath.Equals(ExpectedImportPath,ESearchCase::IgnoreCase);
 if(!PathMatches)return FailAfterWrite(TEXT("IMPORT_SOURCE_PATH_FAILED"),Texture->AssetImportData?Texture->AssetImportData->GetFirstFilename()+TEXT(" expected ")+Image:TEXT("Missing native import data"));
 if(ImportCount!=1||ActualImportHash!=ExpectedImportHash||Texture->Source.GetSizeX()!=Current.Image.Width||Texture->Source.GetSizeY()!=Current.Image.Height||Texture->Source.GetFormat()!=(Current.Image.RGBA?TSF_BGRA8:TSF_G8)||Texture->GetPathName()!=Plan.TargetPath)return FailAfterWrite(TEXT("IMPORT_POSTCONDITION_FAILED"),FString::Printf(TEXT("path=%s expected=%s; source=%lldx%lld format=%d expected=%dx%d/%d; import_count=%d hash=%s expected_hash=%s"),*Texture->GetPathName(),*Plan.TargetPath,Texture->Source.GetSizeX(),Texture->Source.GetSizeY(),int32(Texture->Source.GetFormat()),Current.Image.Width,Current.Image.Height,int32(Current.Image.RGBA?TSF_BGRA8:TSF_G8),ImportCount,*ActualImportHash,*ExpectedImportHash));
 if(!Plan.Update)FAssetRegistryModule::AssetCreated(Texture.Get());
 IFileManager::Get().MakeDirectory(*FPaths::GetPath(AssetFile),true);
 if(!SaveTexture(Texture.Get(),AssetFile))return FailAfterWrite(TEXT("TEXTURE_SAVE_FAILED"),AssetFile);
 Receipt.Status=TEXT("applied");if(!SaveImportReceipt(Receipt,Plan))return FailAfterWrite(TEXT("IMPORT_RECEIPT_FAILED"),Receipt.ReceiptFile);
 return true;
}
}
