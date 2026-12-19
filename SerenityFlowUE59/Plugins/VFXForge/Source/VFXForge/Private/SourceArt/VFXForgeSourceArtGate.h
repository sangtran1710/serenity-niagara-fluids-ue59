#pragma once
#include "CoreMinimal.h"

namespace VFXForgeSourceArt
{
/** Existing path only; resolves reparse points, rejects UNC. */
bool CanonicalPath(const FString& Path,FString& Out);
struct FFailure { FString Code, Detail; };
struct FDependency { FString Requested, Canonical, SHA256; int64 Bytes=0; };
struct FProfile { FString Cooker, Renderer, StandardPackages; };
struct FWarningApproval
{
 FString Id, Phase, ExactLine, Reason, Reviewer, ReviewedUtc;
 FString Normalization=TEXT("none");
};
struct FProcessReceipt
{
 FString Executable, Arguments, Stdout, Stderr;
 int32 NativeExit=-1;
 uint32 ProcessId=0;
 bool ProcessStopped=false;
 double Seconds=0;
 bool TimedOut=false;
};
struct FImageContract { int32 Width=256,Height=256; bool RGBA=false; };
struct FExportReceipt
{
 FString RunId, StartedUtc, Source, StagedImage;
 TArray<FDependency> Dependencies;
 FProcessReceipt Cooker, Renderer;
 TArray<FString> Rejected;
 FFailure Failure;
 bool Validated=false;
 bool Published=false;
 FString PublishedImage,ManifestSHA256,PublishedSHA256;
};
bool LoadProfile(const FString& File,FProfile& Profile,FFailure& Failure);
bool HashFile(const FString& File,FString& SHA256,FFailure& Failure);
bool Snapshot(const FString& Source,const FString& Root,const FProfile& Profile,TArray<FDependency>& Files,FFailure& Failure,bool RequirePortableProjectReferences=false);
bool VerifySnapshot(const TArray<FDependency>& Files,FFailure& Failure);
bool AcceptDiagnostics(const FString& Phase,const FProcessReceipt& Process,const TArray<FWarningApproval>& Approved,TArray<FString>& Rejected,FFailure& Failure);
FString NormalizeDiagnostic(const FString& Block,const FString& Policy);
bool ReadAllowlist(const FString& ProjectConfigFile,TArray<FWarningApproval>& Rules,FFailure& Failure);
/** Internal persistence for explicit human UI approval; never registered as MCP. */
bool AppendReviewedWarning(const FString& ProjectRoot,const FWarningApproval& Rule,FString& ConfigFile,FString& BackupFile,FFailure& Failure);
bool DecodePNG(const FString& File,const FImageContract& Contract,FFailure& Failure);
/** Worker-only. No UObject, GUI, Python, shell or Designer bridge operation. */
bool RunCLI(const FString& Executable,const FString& Arguments,const FString& WorkingDirectory,double Timeout,FProcessReceipt& Receipt,FFailure& Failure);
/** Validate into a new staging directory only. Does not publish/import or approve warnings. */
bool StageExport(const FString& Source,const FString& Root,const FProfile& Profile,const FString& AllowlistFile,const FString& NewStagingDirectory,const FImageContract& Contract,double Timeout,FExportReceipt& Receipt);
bool SaveExportReceipt(const FString& File,const FExportReceipt& Receipt,FFailure& Failure);
}
