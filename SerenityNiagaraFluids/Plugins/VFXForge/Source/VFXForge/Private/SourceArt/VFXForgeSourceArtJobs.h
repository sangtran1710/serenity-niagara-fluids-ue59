#pragma once
#include "SourceArt/VFXForgeSourceArtGate.h"
#include "SourceArt/VFXForgeSourceArtFlipbook.h"
class UForgeSourceLink;
class UEditorLoadingSavingSettings;
namespace VFXForgeSourceArt
{
struct FJob
{
 FGuid Id;
 FString Manifest,Source,Application,CreationTarget,Format;
 FImageContract Image;
 bool SRGB=false,GenerateMips=true;
 FString Compression=TEXT("grayscale"),TextureGroup=TEXT("Effects"),Channels=TEXT("R=mask");
 bool IsFlipbook=false;
 FFlipbookContract Flipbook;
};
struct FCreatePlan
{
 FString Token,Scope,Project,Folder,Name,Placement,SeparateRoot,ManifestRelative,WorkRelative,ShortcutPackage,Template,TemplateMD5;
 FGuid Id;
 FImageContract Image;
 bool SRGB=false,GenerateMips=true;
 double Expires=0;
};
struct FCreateReceipt
{
 FString File,Status,ShortcutPath;
 TArray<FString> CreatedFiles;
 FFailure Failure;
};
bool PlanCreate(const FString& Scope,const FString& Folder,const FString& Name,const FString& Format,int32 Size,bool SRGB,bool Mips,FCreatePlan& Plan,FFailure& Error);
bool ApplyCreate(const FString& Scope,const FString& Token,FCreateReceipt& Receipt);
/** Owner-only cancellation of an in-memory plan; never deletes created files. */
void DiscardCreatePlan(const FString& Scope,const FString& Token);
bool ValidateProjectWritePath(const FString& Root,const FString& File,FFailure& Error);
struct FImportPlan
{
 FString Token,Scope,LinkPath,ReceiptFile,ReceiptHash,Image,ImageHash,ManifestHash,TargetPath,TargetFingerprint,DiskHash;
 FJob Job;
 TArray<FString> Diff;
 TArray<FString> RenderWarnings;
 double Expires=0;
 bool Update=false,Approved=false,NeedsWrite=true,Reimport=true;
 bool OutputChanged=false,SettingsDrift=false,TargetMoved=false,ImportPathChanged=false;
};
struct FImportReceipt
{
 FString Status,AssetPath,ReceiptFile,BackupFile;
 bool MemoryRestored=false,DiskRestored=false;
 FFailure Failure;
};
void RegisterTextureJobTags();
void UnregisterTextureJobTags();
bool PreviewImport(const FString& Scope,const UForgeSourceLink* Link,const FString& ExportReceipt,const FProfile& Profile,FImportPlan& Plan,FFailure& Error,bool RegisterPlan=true);
struct FJobStateReport
{
 FString PrimaryState,ReceiptFile,TargetPath;
 TArray<FString> States,Limitations;
 bool VerifiedCurrent=false;
};
/** Read-only comparison; creates no import token, saves nothing and never reimports. */
bool InspectJobState(const UForgeSourceLink* Link,const FProfile* Profile,FJobStateReport& Report,FFailure& Error);
bool ApproveImport(const FString& Scope,const FString& Token,FFailure& Error);
/** Explicit automation approval binds to the preview the caller actually reviewed. */
bool ApproveReviewedImport(const FString& Scope,const FString& Token,const FString& Target,const FString& ImageHash,const FString& ManifestHash,bool AcknowledgeWarnings,FFailure& Error);
bool ApplyImport(const FString& Scope,const FString& Token,const FProfile& Profile,FImportReceipt& Receipt);
struct FExportJobStatus
{
 FString Id,State,ReceiptFile;
 FExportReceipt Receipt;
};
bool StartExportJob(const FString& Scope,const UForgeSourceLink* Link,const FProfile& Profile,double Timeout,FExportJobStatus& Status,FFailure& Error);
bool PollExportJob(const FString& Scope,const FString& Id,FExportJobStatus& Status,FFailure& Error);
void ShutdownExportJobs();
/** Pure placement preview. No directories created; /Game paths only. */
bool PreviewPlacement(const FString& Project,const FString& AssetFolder,const FString& JobName,const FString& Mode,const FString& SeparateRoot,FString& RelativeManifest,FString& RelativeWork,FFailure& Error);
bool ReadManifest(const FString& Project,const FString& File,FJob& Job,FFailure& Error);
/** Bounded scan, no cached index, no symlink traversal. Invalid manifests fail closed. */
bool ScanJobs(const FString& Project,const FString& SeparateRoot,TArray<FJob>& Jobs,FFailure& Error);
bool ResolveLink(const UForgeSourceLink* Link,FJob& Job,FString& State,FFailure& Error);
struct FRelocationPreview
{
 FGuid JobId;
 FString SourceFolder,TargetFolder;
 TArray<FDependency> Files;
 TArray<FDependency> ConsumerSnapshot;
 TArray<FString> TargetFiles,Warnings;
};
/** Read-only candidate file map, NOT an approval token or a move operation. */
bool PreviewSourceRelocation(const UForgeSourceLink* Link,const FProfile& Profile,FRelocationPreview& Preview,FFailure& Error);
struct FRelocationPlan
{
 FString Token,Scope,LinkPath;
 FProfile Profile;
 FRelocationPreview Preview;
 double Expires=0;
 bool Approved=false;
};
struct FRelocationReceipt
{
 FString File,BackupFolder,Status;
 TArray<int32> MovedFiles;
 bool RecoveryVerified=false;
 FFailure Failure;
};
bool PlanSourceRelocation(const FString& Scope,const UForgeSourceLink* Link,const FProfile& Profile,FRelocationPlan& Plan,FFailure& Error);
/** Internal explicit human/test-owner approval; never an MCP approval endpoint. */
bool ApproveSourceRelocation(const FString& Scope,const FString& Token,bool SourceClosedAndExternalConsumersReviewed,FFailure& Error);
bool ApplySourceRelocation(const FString& Scope,const FString& Token,FRelocationReceipt& Receipt);
void DiscardSourceRelocation(const FString& Scope,const FString& Token);
/** Read-only report; never changes Editor Preferences. */
TArray<FString> AutoReimportWarnings(const FString& SourceFolder);
/** Read-only native mapping diagnostic; injectable settings avoid changing Preferences in tests. */
TArray<FString> AutoReimportWarningsForSettings(const FString& SourceFolder,const UEditorLoadingSavingSettings& Settings);
}
