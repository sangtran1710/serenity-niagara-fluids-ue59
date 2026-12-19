#include "VFXForgeSourceArtJobs.h"
#include "ForgeSourceLink.h"
#include "Async/Async.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "IImageWrapperModule.h"
#include "Modules/ModuleManager.h"
#include "Windows/WindowsHWrapper.h"

namespace VFXForgeSourceArt
{
struct FExportEntry
{
 FString Scope;FGuid JobId;FExportJobStatus Result;TFuture<FExportJobStatus> Future;bool Collected=false;double LastPoll=0;
};
static TMap<FString,TUniquePtr<FExportEntry>> ExportJobs;
static bool RejectExport(FFailure& Error,const TCHAR* Code,const FString& Detail){Error={Code,Detail};return false;}
bool StartExportJob(const FString& Scope,const UForgeSourceLink* Link,const FProfile& Profile,double Timeout,FExportJobStatus& Status,FFailure& Error)
{
 Error={};Status={};
 if(!IsInGameThread()||Scope.IsEmpty())return RejectExport(Error,TEXT("SOURCE_ART_SCOPE_REQUIRED"),TEXT("Authenticated request or editor action required"));
 if(Timeout<=0||Timeout>120)return RejectExport(Error,TEXT("CLI_TIMEOUT_INVALID"),TEXT("Deadline must be0..120s per CLI"));
 FJob Job;FString State;if(!ResolveLink(Link,Job,State,Error))return false;
 if(State==TEXT("source_missing"))return RejectExport(Error,TEXT("SOURCE_MISSING"),Job.Source);
 const double Now=FPlatformTime::Seconds();
 for(auto It=ExportJobs.CreateIterator();It;++It)if(It.Value()->Collected&&Now-It.Value()->LastPoll>600)It.RemoveCurrent();
 for(const auto& Pair:ExportJobs)if(Pair.Value->JobId==Job.Id&&!Pair.Value->Collected&&!Pair.Value->Future.IsReady())return RejectExport(Error,TEXT("SOURCE_ART_BUSY"),TEXT("An export of this job is still running; poll its existing job ID"));
 if(ExportJobs.Num()>=8)return RejectExport(Error,TEXT("EXPORT_JOB_LIMIT"),TEXT("Eight retained jobs; completed results expire after10minutes"));
 const FString Project=FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
 const FString Work=Project/TEXT("Saved/ForgeSourceArt")/Job.Id.ToString(EGuidFormats::DigitsWithHyphensLower);
 FString ActualRoot,ActualParent;FString Parent=Work;
 while(!IFileManager::Get().DirectoryExists(*Parent))
 {
  const FString Next=FPaths::GetPath(Parent);if(Next.IsEmpty()||Next==Parent)return RejectExport(Error,TEXT("EXPORT_ROOT_UNSAFE"),Work);Parent=Next;
 }
 FPaths::NormalizeFilename(Parent);Parent.RemoveFromEnd(TEXT("/"));
 if(!CanonicalPath(Project,ActualRoot)||!CanonicalPath(Parent,ActualParent)||(!ActualParent.StartsWith(ActualRoot+TEXT("/"),ESearchCase::IgnoreCase)&&ActualParent!=ActualRoot)||!ActualParent.Equals(Parent,ESearchCase::IgnoreCase))return RejectExport(Error,TEXT("EXPORT_ROOT_UNSAFE"),Work);
 FString ExpectedManifest,ExpectedSource;
 if(!HashFile(Job.Manifest,ExpectedManifest,Error)||!HashFile(Job.Source,ExpectedSource,Error))return false;
 FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
 const FString Id=FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower);
 auto Entry=MakeUnique<FExportEntry>();Entry->Scope=Scope;Entry->JobId=Job.Id;Entry->LastPoll=Now;Entry->Result.Id=Id;Entry->Result.State=TEXT("running");
 const FString Allowlist=Project/TEXT("Config/ForgeSourceArtWarnings.json");
 Entry->Future=Async(EAsyncExecution::ThreadPool,[Job,Profile,Project,Work,Id,Allowlist,Timeout,ExpectedManifest,ExpectedSource]()
 {
  FExportJobStatus Result;Result.Id=Id;Result.State=TEXT("failed");auto& Error=Result.Receipt.Failure;
  if(!IFileManager::Get().MakeDirectory(*Work,true)){Error={TEXT("EXPORT_WORK_CREATE_FAILED"),Work};return Result;}
  HANDLE Lock=CreateFileW(*(Work/TEXT(".export.lock")),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,nullptr);
  if(Lock==INVALID_HANDLE_VALUE){Error={TEXT("SOURCE_ART_BUSY"),TEXT("Export writer lock unavailable")};return Result;}
  struct FClose{HANDLE Value;~FClose(){CloseHandle(Value);}} Guard{Lock};
  const FString Runs=Work/TEXT("runs"),Exports=Work/TEXT("exports");
  IFileManager::Get().MakeDirectory(*Runs,true);IFileManager::Get().MakeDirectory(*Exports,true);
  FString ActualRuns,ActualExports;
  if(!CanonicalPath(Runs,ActualRuns)||!CanonicalPath(Exports,ActualExports)||!ActualRuns.Equals(Runs,ESearchCase::IgnoreCase)||!ActualExports.Equals(Exports,ESearchCase::IgnoreCase)){Error={TEXT("EXPORT_ROOT_UNSAFE"),TEXT("Reparse-point export directory refused")};return Result;}
  FString ManifestHash;FFailure HashError;
  if(!HashFile(Job.Manifest,ManifestHash,HashError)){Error=HashError;return Result;}
  FString SourceHash;
  if(ManifestHash!=ExpectedManifest||!HashFile(Job.Source,SourceHash,HashError)||SourceHash!=ExpectedSource){Error={TEXT("EXPORT_SOURCE_CHANGED"),TEXT("Source or manifest changed before worker start")};return Result;}
  const FString Stage=Runs/Id;
  bool Valid=false;
  if(Job.IsFlipbook)
  {
   FFlipbookExport Sheet;FFailure SheetError;
   Valid=StageFlipbookExport(Job.Source,Project,Profile,Allowlist,Stage,Job.Flipbook,Timeout,Sheet,SheetError);
   Result.Receipt=Sheet.Cook;Result.Receipt.Validated=Valid;Result.Receipt.StagedImage=Sheet.Atlas;Result.Receipt.Failure=SheetError;
  }
  else Valid=StageExport(Job.Source,Project,Profile,Allowlist,Stage,Job.Image,Timeout,Result.Receipt);
  Result.Receipt.ManifestSHA256=ManifestHash;
  Result.Receipt.RunId=Id;
  if(Valid)
  {
   FString CurrentHash;
   if(!HashFile(Job.Manifest,CurrentHash,HashError)||CurrentHash!=ManifestHash)Error={TEXT("EXPORT_MANIFEST_CHANGED"),Job.Manifest};
   else
   {
    const FString Published=Exports/(Id+TEXT(".png"));
    // Copy/decode privately first; same-volume native move makes the public
    // PNG visible only as a complete file, and never replaces an existing path.
    const FString Pending=Stage/TEXT("publish.png.pending");
    FFailure DecodeError;
    if(IFileManager::Get().Copy(*Pending,*Result.Receipt.StagedImage,false,false)!=COPY_OK||!DecodePNG(Pending,Job.Image,DecodeError)||!HashFile(Pending,Result.Receipt.PublishedSHA256,DecodeError)||!MoveFileExW(*Pending,*Published,MOVEFILE_WRITE_THROUGH))Error={TEXT("EXPORT_PUBLISH_FAILED"),Published+TEXT("; ")+DecodeError.Detail};
    else {Result.Receipt.Published=true;Result.Receipt.PublishedImage=Published;Result.State=TEXT("succeeded");}
   }
  }
  Result.ReceiptFile=Runs/(Id+TEXT(".receipt.json"));FFailure ReceiptError;
  if(!SaveExportReceipt(Result.ReceiptFile,Result.Receipt,ReceiptError))
  {
   Result.State=TEXT("failed");Error={TEXT("EXPORT_RECEIPT_SAVE_FAILED"),ReceiptError.Detail+TEXT("; published=")+(Result.Receipt.Published?TEXT("true"):TEXT("false"))+TEXT("; do not import without a verifiable receipt")};
  }
  return Result;
 });
 Status=Entry->Result;ExportJobs.Add(Id,MoveTemp(Entry));return true;
}
bool PollExportJob(const FString& Scope,const FString& Id,FExportJobStatus& Status,FFailure& Error)
{
 Error={};Status={};if(!IsInGameThread()||Scope.IsEmpty())return RejectExport(Error,TEXT("SOURCE_ART_SCOPE_REQUIRED"),TEXT("Request scope required"));
 auto* Entry=ExportJobs.Find(Id);if(!Entry)return RejectExport(Error,TEXT("EXPORT_JOB_UNKNOWN"),Id);
 if((*Entry)->Scope!=Scope)return RejectExport(Error,TEXT("EXPORT_JOB_WRONG_SESSION"),TEXT("Job belongs to another session"));
 if(!(*Entry)->Collected&&(*Entry)->Future.IsReady()){(*Entry)->Result=(*Entry)->Future.Get();(*Entry)->Collected=true;}
 (*Entry)->LastPoll=FPlatformTime::Seconds();Status=(*Entry)->Result;return true;
}
void ShutdownExportJobs()
{
 // Prevent a module unload while its owned worker is executing. Each process
 // has a bounded native deadline; no artist/Designer GUI process is touched.
 for(auto& Pair:ExportJobs)if(!Pair.Value->Collected&&Pair.Value->Future.IsValid())Pair.Value->Future.Wait();
 ExportJobs.Reset();
}
}
