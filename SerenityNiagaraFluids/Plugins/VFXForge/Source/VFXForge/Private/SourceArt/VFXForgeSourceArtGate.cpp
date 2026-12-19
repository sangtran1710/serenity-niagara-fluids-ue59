#include "VFXForgeSourceArtGate.h"
#include "VFXForgeSourceArtJobs.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "IPlatformCrypto.h"
#include "XmlFile.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Modules/ModuleManager.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace VFXForgeSourceArt
{
static bool Fail(FFailure& Out,const TCHAR* Code,const FString& Detail) {Out={Code,Detail};return false;}
bool CanonicalPath(const FString& Path,FString& Out)
{
#if PLATFORM_WINDOWS
 const FString Absolute=FPaths::ConvertRelativePathToFull(Path);
 HANDLE Handle=CreateFileW(*Absolute,0,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr);
 if(Handle==INVALID_HANDLE_VALUE)return false;
 TArray<TCHAR> Buffer;Buffer.SetNumUninitialized(32768);
 const DWORD Count=GetFinalPathNameByHandleW(Handle,Buffer.GetData(),Buffer.Num(),FILE_NAME_NORMALIZED);
 CloseHandle(Handle);
 if(!Count||Count>=DWORD(Buffer.Num()))return false;
 Out=FString(Count,Buffer.GetData());
 if(Out.StartsWith(TEXT("\\\\?\\UNC\\")))return false;
 Out.RemoveFromStart(TEXT("\\\\?\\"));
 FPaths::NormalizeFilename(Out);return true;
#else
 return false;
#endif
}
static bool Canonical(const FString& Path,FString& Out) { return CanonicalPath(Path,Out); }
static bool Within(const FString& Path,const FString& Root)
{
 return Path.Equals(Root,ESearchCase::IgnoreCase)||Path.StartsWith(Root+TEXT("/"),ESearchCase::IgnoreCase);
}
static bool Digest(const FString& Path,FString& Hash,int64& Size,FFailure& Failure)
{
 Size=IFileManager::Get().FileSize(*Path);
 if(Size<0)return Fail(Failure,TEXT("DEPENDENCY_MISSING"),Path);
 if(Size>64*1024*1024)return Fail(Failure,TEXT("DEPENDENCY_LIMIT"),TEXT("File exceeds64MiB: ")+Path);
 TArray<uint8> Bytes;
 if(!FFileHelper::LoadFileToArray(Bytes,*Path))return Fail(Failure,TEXT("DEPENDENCY_UNREADABLE"),Path);
 TArray<uint8> Result;
 auto Crypto=IPlatformCrypto::Get().CreateContext();
 if(!Crypto||!Crypto->CalcSHA256(MakeArrayView(Bytes),Result)||Result.Num()!=32)return Fail(Failure,TEXT("HASH_FAILED"),Path);
 Hash=BytesToHex(Result.GetData(),Result.Num()).ToLower();return true;
}
bool HashFile(const FString& File,FString& Hash,FFailure& Failure){Failure={};int64 Bytes=0;return Digest(File,Hash,Bytes,Failure);}
bool LoadProfile(const FString& File,FProfile& Profile,FFailure& Failure)
{
 Failure={};
 FString Text;TSharedPtr<FJsonObject> Json;
 if(!FFileHelper::LoadFileToString(Text,*File)||Text.Len()>65536||!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Json)||!Json)
  return Fail(Failure,TEXT("PROFILE_INVALID"),File);
 if(!Json->TryGetStringField(TEXT("cooker"),Profile.Cooker)||!Json->TryGetStringField(TEXT("renderer"),Profile.Renderer)||!Json->TryGetStringField(TEXT("standard_packages"),Profile.StandardPackages))
  return Fail(Failure,TEXT("PROFILE_INVALID"),TEXT("cooker, renderer, standard_packages required"));
 for(const FString* Path:{&Profile.Cooker,&Profile.Renderer,&Profile.StandardPackages})
  if(FPaths::IsRelative(*Path)||Path->Contains(TEXT("\""))||Path->Contains(TEXT("\n"))||Path->Contains(TEXT("\r")))
   return Fail(Failure,TEXT("PROFILE_INVALID"),TEXT("Absolute, safely quoted local paths required"));
 return true;
}
bool Snapshot(const FString& Source,const FString& Root,const FProfile& Profile,TArray<FDependency>& Files,FFailure& Failure,bool RequirePortableProjectReferences)
{
 Failure={};
 Files.Reset();FString SourceRoot,LibraryRoot;
 if(!Canonical(Root,SourceRoot)||!Canonical(Profile.StandardPackages,LibraryRoot))return Fail(Failure,TEXT("ROOT_UNAVAILABLE"),TEXT("Source or library root is missing"));
 TSet<FString> Packages,Requested;int64 Total=0;
 TFunction<bool(const FString&,bool,int32)> Visit;
 Visit=[&](const FString& Input,bool Package,int32 Depth)
 {
  if(Depth>64)return Fail(Failure,TEXT("DEPENDENCY_LIMIT"),TEXT("Package depth exceeds64"));
  FDependency File;File.Requested=FPaths::ConvertRelativePathToFull(Input);FPaths::NormalizeFilename(File.Requested);
  if(!Canonical(File.Requested,File.Canonical))return Fail(Failure,TEXT("DEPENDENCY_MISSING"),File.Requested);
  if(!Within(File.Canonical,SourceRoot)&&!Within(File.Canonical,LibraryRoot))return Fail(Failure,TEXT("DEPENDENCY_OUTSIDE_ROOT"),File.Requested);
  if(!Requested.Contains(File.Requested))
  {
   if(Files.Num()>=256)return Fail(Failure,TEXT("DEPENDENCY_LIMIT"),TEXT("More than256files"));
   if(!Digest(File.Requested,File.SHA256,File.Bytes,Failure))return false;
   Total+=File.Bytes;if(Total>128*1024*1024)return Fail(Failure,TEXT("DEPENDENCY_LIMIT"),TEXT("Total exceeds128MiB"));
   Requested.Add(File.Requested);Files.Add(File);
  }
  if(!Package||Packages.Contains(File.Canonical))return true;
  Packages.Add(File.Canonical);
  FString Text;if(!FFileHelper::LoadFileToString(Text,*File.Requested))return Fail(Failure,TEXT("INVALID_SBS_XML"),File.Requested);
  if(Text.Contains(TEXT("<!DOCTYPE"),ESearchCase::IgnoreCase)||Text.Contains(TEXT("<!ENTITY"),ESearchCase::IgnoreCase))return Fail(Failure,TEXT("UNSUPPORTED_XML"),TEXT("DTD/entities refused"));
  // XML declarations allow single quotes; UE's lightweight tokenizer only
  // understands double quotes. Strip only the leading declaration, not data.
  Text.TrimStartInline();
  if(Text.StartsWith(TEXT("<?xml ")))
  {
   const int32 End=Text.Find(TEXT("?>"));
   if(End==INDEX_NONE)return Fail(Failure,TEXT("INVALID_SBS_XML"),TEXT("Unterminated XML declaration: ")+File.Requested);
   Text.RightChopInline(End+2);
  }
  FXmlFile XML(Text,EConstructMethod::ConstructFromBuffer);
  const FXmlNode* Node=XML.GetRootNode();
  if(!XML.IsValid()||!Node||Node->GetTag()!=TEXT("package"))return Fail(Failure,TEXT("INVALID_SBS_XML"),File.Requested+TEXT(": ")+XML.GetLastError());
  int32 Count=0;TArray<const FXmlNode*> Pending={Node};
  while(Pending.Num())
  {
   const auto* Current=Pending.Pop(EAllowShrinking::No);
   if(++Count>200000)return Fail(Failure,TEXT("DEPENDENCY_LIMIT"),TEXT("XML node limit"));
   for(const auto* Child:Current->GetChildrenNodes())Pending.Add(Child);
  }
  auto Resolve=[&](const FString& Value,bool IsPackage)
  {
   if(Value==TEXT("?himself"))return true;
   // Relocation must preserve relative references. Normal export deliberately
   // keeps its existing absolute-path behavior; do not silently rewrite XML.
   if(RequirePortableProjectReferences&&Within(File.Canonical,SourceRoot)&&!Within(File.Canonical,LibraryRoot)&&!Value.StartsWith(TEXT("sbs://"))&&(!FPaths::IsRelative(Value)||Value.StartsWith(TEXT("file:///"))))return Fail(Failure,TEXT("SOURCE_RELOCATION_ABSOLUTE_REFERENCE"),File.Canonical+TEXT(": ")+Value);
   FString Path;
   if(Value.StartsWith(TEXT("sbs://")))Path=Profile.StandardPackages/Value.RightChop(6);
   else if(Value.StartsWith(TEXT("file:///")))Path=Value.RightChop(8);
   else if(Value.Contains(TEXT("://")))return Fail(Failure,TEXT("UNRESOLVED_ALIAS"),Value);
   else Path=FPaths::IsRelative(Value)?FPaths::GetPath(File.Canonical)/Value:Value;
   if(Value.IsEmpty()||Value.Contains(TEXT("%")))return Fail(Failure,TEXT("UNSUPPORTED_RESOURCE"),TEXT("Empty/encoded resource path: ")+Value);
   return Visit(Path,IsPackage,Depth+1);
  };
  if(const auto* Dependencies=Node->FindChildNode(TEXT("dependencies")))
   for(const auto* Dependency:Dependencies->GetChildrenNodes())
   {
    const auto* Filename=Dependency->FindChildNode(TEXT("filename"));
    if(!Filename)return Fail(Failure,TEXT("UNRESOLVED_RESOURCE"),TEXT("Dependency filename missing"));
    if(!Resolve(Filename->GetAttribute(TEXT("v")),true))return false;
   }
  if(const auto* Content=Node->FindChildNode(TEXT("content")))
   for(const auto* Resource:Content->GetChildrenNodes())
    if(Resource->GetTag()==TEXT("resource"))
    {
     const auto* Filename=Resource->FindChildNode(TEXT("filepath"));
     if(!Filename)return Fail(Failure,TEXT("UNSUPPORTED_RESOURCE"),TEXT("Resource without verified filepath adapter"));
     if(!Resolve(Filename->GetAttribute(TEXT("v")),false))return false;
    }
  return true;
 };
 return Visit(Source,true,0);
}
bool VerifySnapshot(const TArray<FDependency>& Files,FFailure& Failure)
{
 Failure={};
 for(const auto& File:Files)
 {
  FString Path,Hash;int64 Size=0;
  if(!Canonical(File.Requested,Path)||!Path.Equals(File.Canonical,ESearchCase::IgnoreCase)||!Digest(File.Requested,Hash,Size,Failure)||Hash!=File.SHA256)
   return Fail(Failure,TEXT("SOURCE_CHANGED"),File.Requested);
 }
 return true;
}
FString NormalizeDiagnostic(const FString& Block,const FString& Policy)
{
 if(Policy!=TEXT("native_package_uid_v1"))return Block;
 TArray<FString> Lines;Block.ParseIntoArrayLines(Lines,false);
 for(FString& Line:Lines)
  if(Line.StartsWith(TEXT("IN_GRAPH: pkg:///")))
  {
   const int32 At=Line.Find(TEXT("?dependency="));
   if(At==INDEX_NONE)continue;
   const int32 Start=At+12;int32 End=Start;
   while(End<Line.Len()&&Line[End]>=TEXT('0')&&Line[End]<=TEXT('9'))++End;
   if(End==Start||End-Start>10)continue;
   const FString Tail=Line.Mid(End);
   if(!Tail.IsEmpty()&&Tail!=TEXT(" [1]"))continue;
   Line=Line.Left(Start)+TEXT("<native_package_uid>")+Tail;
  }
 return FString::Join(Lines,TEXT("\n"));
}
bool AcceptDiagnostics(const FString& Phase,const FProcessReceipt& Process,const TArray<FWarningApproval>& Approved,TArray<FString>& Rejected,FFailure& Failure)
{
 Failure={};
 Rejected.Reset();
 if(Phase!=TEXT("cooker")&&Phase!=TEXT("renderer"))return Fail(Failure,TEXT("DIAGNOSTIC_PHASE_INVALID"),Phase);
 if(Process.TimedOut)return Fail(Failure,TEXT("CLI_TIMEOUT"),Phase);
 if(Process.NativeExit!=0)return Fail(Failure,TEXT("CLI_FAILED"),FString::FromInt(Process.NativeExit));
 TArray<FString> Blocks;
 for(const FString* Stream:{&Process.Stderr,&Process.Stdout})
 {
  TArray<FString> Lines;Stream->ParseIntoArrayLines(Lines,false);FString Block;
  for(const FString& Line:Lines)
  {
   const bool Tagged=Line.Contains(TEXT("[WARNING]"),ESearchCase::IgnoreCase)||Line.Contains(TEXT("[ERROR]"),ESearchCase::IgnoreCase);
   if(Tagged||Line.TrimStart().StartsWith(TEXT("[")))
   {
    if(!Block.IsEmpty()){Blocks.Add(Block);Block.Reset();}
    if(Tagged)Block=Line;
   }
   else if(!Block.IsEmpty())Block+=TEXT("\n")+Line;
  }
  if(!Block.IsEmpty())Blocks.Add(Block);
 }
 for(const FString& Line:Blocks)
 {
  const bool Error=Line.Contains(TEXT("[ERROR]"),ESearchCase::IgnoreCase),Warning=Line.Contains(TEXT("[WARNING]"),ESearchCase::IgnoreCase);
  if(!Error&&!Warning)continue;
  bool Allowed=false;
  if(!Error)
   for(const auto& Rule:Approved)
    if(Rule.Phase==Phase&&Rule.ExactLine==NormalizeDiagnostic(Line,Rule.Normalization)&&!Rule.Id.IsEmpty()&&!Rule.Reason.IsEmpty()&&!Rule.Reviewer.IsEmpty()&&!Rule.ReviewedUtc.IsEmpty()){Allowed=true;break;}
  if(!Allowed)Rejected.Add(Line);
 }
 return Rejected.IsEmpty()?true:Fail(Failure,TEXT("CLI_DIAGNOSTIC_REJECTED"),FString::Join(Rejected,TEXT("\n")));
}
bool ReadAllowlist(const FString& File,TArray<FWarningApproval>& Rules,FFailure& Failure)
{
 Failure={};
 Rules.Reset();if(!IFileManager::Get().FileExists(*File))return true;
 FString Text;TSharedPtr<FJsonObject> Json;const TArray<TSharedPtr<FJsonValue>>* Entries=nullptr;
 if(!FFileHelper::LoadFileToString(Text,*File)||Text.Len()>65536||!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Json)||!Json)
  return Fail(Failure,TEXT("ALLOWLIST_INVALID"),File);
 double Version=0;
 for(const auto& Field:Json->Values)if(Field.Key!=TEXT("schema_version")&&Field.Key!=TEXT("rules"))return Fail(Failure,TEXT("ALLOWLIST_INVALID"),TEXT("Unknown root field; refusing to rewrite it"));
 if(!Json->TryGetNumberField(TEXT("schema_version"),Version)||Version!=1||!Json->TryGetArrayField(TEXT("rules"),Entries)||Entries->Num()>64)
  return Fail(Failure,TEXT("ALLOWLIST_INVALID"),TEXT("Expected schema1 and <=64rules"));
 TSet<FString> Ids;
 for(const auto& Entry:*Entries)
 {
  if(!Entry.IsValid()||Entry->Type!=EJson::Object)return Fail(Failure,TEXT("ALLOWLIST_INVALID"),TEXT("Rule must be an object"));
  const auto Obj=Entry->AsObject();FWarningApproval Rule;FString Match;
  for(const auto& Field:Obj->Values)if(Field.Key!=TEXT("id")&&Field.Key!=TEXT("source")&&Field.Key!=TEXT("match")&&Field.Key!=TEXT("exact_line")&&Field.Key!=TEXT("reason")&&Field.Key!=TEXT("reviewer")&&Field.Key!=TEXT("reviewed_utc")&&Field.Key!=TEXT("normalization"))return Fail(Failure,TEXT("ALLOWLIST_INVALID"),TEXT("Unknown rule field; refusing to rewrite it"));
  for(const TCHAR* Key:{TEXT("id"),TEXT("source"),TEXT("exact_line"),TEXT("reason"),TEXT("reviewer"),TEXT("reviewed_utc"),TEXT("match")})
   if(!Obj->HasTypedField<EJson::String>(Key))return Fail(Failure,TEXT("ALLOWLIST_INVALID"),TEXT("Rule fields must have string JSON type"));
  if(!Obj||!Obj->TryGetStringField(TEXT("id"),Rule.Id)||!Obj->TryGetStringField(TEXT("source"),Rule.Phase)||!Obj->TryGetStringField(TEXT("exact_line"),Rule.ExactLine)
   ||!Obj->TryGetStringField(TEXT("reason"),Rule.Reason)||!Obj->TryGetStringField(TEXT("reviewer"),Rule.Reviewer)||!Obj->TryGetStringField(TEXT("reviewed_utc"),Rule.ReviewedUtc)
   ||!Obj->TryGetStringField(TEXT("match"),Match)||Match!=TEXT("exact")||Rule.ExactLine.Len()>8192||Rule.ExactLine.Contains(TEXT("\r"))
   ||!Rule.ExactLine.Contains(TEXT("[WARNING]"),ESearchCase::IgnoreCase)||Rule.ExactLine.Contains(TEXT("[ERROR]"),ESearchCase::IgnoreCase)
   ||Rule.Id.TrimStartAndEnd().IsEmpty()||Rule.Reason.TrimStartAndEnd().IsEmpty()||Rule.Reviewer.TrimStartAndEnd().IsEmpty()||Ids.Contains(Rule.Id)
   ||(Rule.Phase!=TEXT("cooker")&&Rule.Phase!=TEXT("renderer")))
   return Fail(Failure,TEXT("ALLOWLIST_INVALID"),TEXT("Only named exact reviewed warnings accepted"));
  FDateTime At;if(!FDateTime::ParseIso8601(*Rule.ReviewedUtc,At))return Fail(Failure,TEXT("ALLOWLIST_INVALID"),TEXT("ISO8601 review time required"));
  if(Obj->HasField(TEXT("normalization"))&&!Obj->HasTypedField<EJson::String>(TEXT("normalization")))return Fail(Failure,TEXT("ALLOWLIST_INVALID"),TEXT("normalization must be a string"));
  Obj->TryGetStringField(TEXT("normalization"),Rule.Normalization);
  if(Rule.Normalization!=TEXT("none")&&Rule.Normalization!=TEXT("native_package_uid_v1"))
   return Fail(Failure,TEXT("ALLOWLIST_INVALID"),TEXT("Unknown normalization policy"));
  Ids.Add(Rule.Id);Rules.Add(Rule);
 }
 return true;
}
bool AppendReviewedWarning(const FString& ProjectRoot,const FWarningApproval& Rule,FString& ConfigFile,FString& BackupFile,FFailure& Failure)
{
 Failure={};ConfigFile.Reset();BackupFile.Reset();
 if(!IsInGameThread())return Fail(Failure,TEXT("HUMAN_REVIEW_THREAD_REQUIRED"),TEXT("Human editor action required"));
 FString Root,EditorRoot;if(!CanonicalPath(ProjectRoot,Root)||!CanonicalPath(FPaths::ProjectDir(),EditorRoot)||(Root!=EditorRoot&&!Root.StartsWith(EditorRoot+TEXT("/"),ESearchCase::IgnoreCase)))return Fail(Failure,TEXT("ALLOWLIST_ROOT_UNSAFE"),ProjectRoot);
 const FString Config=Root/TEXT("Config/ForgeSourceArtWarnings.json"),LockPath=Root/TEXT("Config/.ForgeSourceArtWarnings.lock");
 const FString Work=Root/TEXT("Saved/ForgeSourceArt/WarningReviews")/FGuid::NewGuid().ToString();
 if(!ValidateProjectWritePath(Root,Config,Failure)||!ValidateProjectWritePath(Root,LockPath,Failure)||!ValidateProjectWritePath(Root,Work/TEXT("candidate.json"),Failure))return false;
 if(!IFileManager::Get().MakeDirectory(*FPaths::GetPath(Config),true)||!IFileManager::Get().MakeDirectory(*Work,true))return Fail(Failure,TEXT("ALLOWLIST_DIRECTORY_FAILED"),Root);
 HANDLE Lock=CreateFileW(*LockPath,GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,nullptr);
 if(Lock==INVALID_HANDLE_VALUE)return Fail(Failure,TEXT("ALLOWLIST_BUSY"),TEXT("Another warning review writer is active"));
 struct FClose{HANDLE Value;~FClose(){CloseHandle(Value);}} Guard{Lock};
 TArray<FWarningApproval> Rules;if(!ReadAllowlist(Config,Rules,Failure))return false;
 if(Rules.Num()>=64)return Fail(Failure,TEXT("ALLOWLIST_LIMIT"),TEXT("At most64 reviewed warnings"));
 for(const auto& Existing:Rules)if(Existing.Id==Rule.Id||(Existing.Phase==Rule.Phase&&Existing.Normalization==Rule.Normalization&&Existing.ExactLine==Rule.ExactLine))return Fail(Failure,TEXT("ALLOWLIST_RULE_EXISTS"),Existing.Id);
 FString BeforeHash;const bool Existing=IFileManager::Get().FileExists(*Config);if(Existing&&!HashFile(Config,BeforeHash,Failure))return false;
 Rules.Add(Rule);auto Json=MakeShared<FJsonObject>();Json->SetNumberField(TEXT("schema_version"),1);TArray<TSharedPtr<FJsonValue>> Entries;
 for(const auto& Item:Rules)
 {
  auto Entry=MakeShared<FJsonObject>();Entry->SetStringField(TEXT("id"),Item.Id);Entry->SetStringField(TEXT("source"),Item.Phase);Entry->SetStringField(TEXT("match"),TEXT("exact"));Entry->SetStringField(TEXT("exact_line"),Item.ExactLine);Entry->SetStringField(TEXT("normalization"),Item.Normalization);Entry->SetStringField(TEXT("reason"),Item.Reason);Entry->SetStringField(TEXT("reviewer"),Item.Reviewer);Entry->SetStringField(TEXT("reviewed_utc"),Item.ReviewedUtc);Entries.Add(MakeShared<FJsonValueObject>(Entry));
 }
 Json->SetArrayField(TEXT("rules"),Entries);FString Text;
 if(!FJsonSerializer::Serialize(Json,TJsonWriterFactory<>::Create(&Text))||Text.Len()>65536)return Fail(Failure,TEXT("ALLOWLIST_LIMIT"),TEXT("Serialized rules exceed64KiB"));
 const FString Candidate=Work/TEXT("candidate.json");TArray<FWarningApproval> Verified;
 if(!FFileHelper::SaveStringToFile(Text,*Candidate,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)||!ReadAllowlist(Candidate,Verified,Failure))return false;
 if(Existing)
 {
  BackupFile=Work/TEXT("before.json");FString BackupHash;
  if(IFileManager::Get().Copy(*BackupFile,*Config,false,false)!=COPY_OK||!HashFile(BackupFile,BackupHash,Failure)||BackupHash!=BeforeHash)return Fail(Failure,TEXT("ALLOWLIST_BACKUP_FAILED"),BackupFile);
 }
 const FString Pending=Config+TEXT(".")+FGuid::NewGuid().ToString()+TEXT(".pending");
 if(!ValidateProjectWritePath(Root,Pending,Failure)||IFileManager::Get().Copy(*Pending,*Candidate,false,false)!=COPY_OK)return Fail(Failure,TEXT("ALLOWLIST_STAGE_FAILED"),Pending);
 FString CurrentHash;if(Existing?(!HashFile(Config,CurrentHash,Failure)||CurrentHash!=BeforeHash):IFileManager::Get().FileExists(*Config))return Fail(Failure,TEXT("ALLOWLIST_CHANGED"),TEXT("Configuration changed while preparing review"));
 if(!MoveFileExW(*Pending,*Config,(Existing?MOVEFILE_REPLACE_EXISTING:0)|MOVEFILE_WRITE_THROUGH))return Fail(Failure,TEXT("ALLOWLIST_SAVE_FAILED"),TEXT("Not published; inspect candidate and backup at ")+Work);
 ConfigFile=Config;
 // candidate/before files are a bounded single-file recovery record, not a
 // multi-file atomic journal. No automatic export/reimport follows approval.
 return true;
}
bool DecodePNG(const FString& File,const FImageContract& Contract,FFailure& Failure)
{
 Failure={};
 // Keep the existing8192-square contract, but never allocate an unbounded CLI file.
 if(Contract.Width<1||Contract.Height<1||Contract.Width>8192||Contract.Height>8192)return Fail(Failure,TEXT("OUTPUT_CONTRACT_FAILED"),TEXT("PNG contract requires dimensions1..8192"));
 TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*File));if(!Reader)return Fail(Failure,TEXT("OUTPUT_MISSING"),File);
 const int64 EncodedSize=Reader->TotalSize();if(EncodedSize>int64(512)*1024*1024)return Fail(Failure,TEXT("OUTPUT_LIMIT_REJECTED"),TEXT("PNG exceeds512MiB encoded-input budget; no file buffer allocated"));
 if(EncodedSize<33)return Fail(Failure,TEXT("OUTPUT_MISSING"),File);
 TArray<uint8> Bytes;Bytes.SetNumUninitialized(int32(EncodedSize));Reader->Serialize(Bytes.GetData(),EncodedSize);if(Reader->IsError())return Fail(Failure,TEXT("OUTPUT_DECODE_FAILED"),TEXT("PNG bounded input read failed"));Reader.Reset();
 static const uint8 Magic[]={137,80,78,71,13,10,26,10};
 if(FMemory::Memcmp(Bytes.GetData(),Magic,8)||Bytes[24]!=8||Bytes[25]!=(Contract.RGBA?6:0))return Fail(Failure,TEXT("OUTPUT_CONTRACT_FAILED"),TEXT("Expected PNG8 G/RGBA exact channels"));
 auto& Module=FModuleManager::GetModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
 auto Image=Module.CreateImageWrapper(EImageFormat::PNG);
 if(!Image||!Image->SetCompressed(Bytes.GetData(),Bytes.Num())||Image->GetWidth()!=Contract.Width||Image->GetHeight()!=Contract.Height)
  return Fail(Failure,TEXT("OUTPUT_CONTRACT_FAILED"),TEXT("PNG dimensions/decode header"));
 TArray64<uint8> Pixels;
 const int64 ExpectedBytes=int64(Contract.Width)*Contract.Height*(Contract.RGBA?4:1);
 if(!Image->GetRaw(Pixels)||Pixels.Num()!=ExpectedBytes)return Fail(Failure,TEXT("OUTPUT_DECODE_FAILED"),TEXT("PNG decoded byte count does not match contract"));
 return true;
}
bool RunCLI(const FString& Executable,const FString& Arguments,const FString& Cwd,double Timeout,FProcessReceipt& Receipt,FFailure& Failure)
{
 Failure={};
 Receipt={};Receipt.Executable=Executable;Receipt.Arguments=Arguments;
 if(IsInGameThread())return Fail(Failure,TEXT("EXPORT_WORKER_REQUIRED"),TEXT("CLI wait cannot run on editor thread"));
 if(!FMath::IsFinite(Timeout)||Timeout<=0||Timeout>120)return Fail(Failure,TEXT("CLI_TIMEOUT_INVALID"),TEXT("Deadline must be finite, greater than0 and at most120s"));
 void *OutRead=nullptr,*OutWrite=nullptr,*ErrRead=nullptr,*ErrWrite=nullptr;
 if(!FPlatformProcess::CreatePipe(OutRead,OutWrite)||!FPlatformProcess::CreatePipe(ErrRead,ErrWrite))
 {FPlatformProcess::ClosePipe(OutRead,OutWrite);FPlatformProcess::ClosePipe(ErrRead,ErrWrite);return Fail(Failure,TEXT("CLI_START_FAILED"),TEXT("Pipe creation"));}
 const double Start=FPlatformTime::Seconds();
 auto Process=FPlatformProcess::CreateProc(*Executable,*Arguments,true,true,true,&Receipt.ProcessId,0,*Cwd,OutWrite,nullptr,ErrWrite);
 if(!Process.IsValid())
 {FPlatformProcess::ClosePipe(OutRead,OutWrite);FPlatformProcess::ClosePipe(ErrRead,ErrWrite);return Fail(Failure,TEXT("CLI_START_FAILED"),Executable);}
 int64 OutputBytes=0;
 auto Drain=[&](){for(const auto& Pair:{TPair<void*,FString*>(OutRead,&Receipt.Stdout),TPair<void*,FString*>(ErrRead,&Receipt.Stderr)}){const FString Chunk=FPlatformProcess::ReadPipe(Pair.Key);OutputBytes+=FTCHARToUTF8(*Chunk).Length();*Pair.Value+=Chunk;}};
 while(FPlatformProcess::IsProcRunning(Process))
 {
  Drain();
  if(OutputBytes>2*1024*1024)
  {FPlatformProcess::TerminateProc(Process,true);Failure={TEXT("CLI_OUTPUT_LIMIT"),TEXT("Output exceeds2MiB; not accepted")};break;}
  if(FPlatformTime::Seconds()-Start>Timeout)
  {Receipt.TimedOut=true;FPlatformProcess::TerminateProc(Process,true);break;}
  FPlatformProcess::Sleep(0.01f);
 }
 // TerminateProc requests termination; observe the owned handle before claiming
 // exit. This bounded worker wait never blocks the editor thread.
 const double StopDeadline=FPlatformTime::Seconds()+2.0;
 while(FPlatformProcess::IsProcRunning(Process)&&FPlatformTime::Seconds()<StopDeadline)FPlatformProcess::Sleep(0.01f);
 Receipt.ProcessStopped=!FPlatformProcess::IsProcRunning(Process);
 if(!Receipt.ProcessStopped)Failure={TEXT("CLI_TERMINATION_UNVERIFIED"),TEXT("Owned process has not stopped after termination request; inspect PID ")+LexToString(Receipt.ProcessId)};
 else FPlatformProcess::GetProcReturnCode(Process,&Receipt.NativeExit);
 Drain();Receipt.Seconds=FPlatformTime::Seconds()-Start;
 if(Receipt.ProcessStopped&&OutputBytes>2*1024*1024)
  Failure={TEXT("CLI_OUTPUT_LIMIT"),TEXT("Output exceeds2MiB; not accepted")};
 FPlatformProcess::CloseProc(Process);FPlatformProcess::ClosePipe(OutRead,OutWrite);FPlatformProcess::ClosePipe(ErrRead,ErrWrite);
 return Failure.Code.IsEmpty();
}
bool StageExport(const FString& Source,const FString& Root,const FProfile& Profile,const FString& AllowlistFile,const FString& Staging,const FImageContract& Contract,double Timeout,FExportReceipt& Receipt)
{
 Receipt={};Receipt.RunId=FGuid::NewGuid().ToString();Receipt.StartedUtc=FDateTime::UtcNow().ToIso8601();Receipt.Source=Source;
 auto& Failure=Receipt.Failure;
 if(IsInGameThread())return Fail(Failure,TEXT("EXPORT_WORKER_REQUIRED"),TEXT("Export must run on worker"));
 for(const FString* Path:{&Source,&Staging,&Profile.StandardPackages})
  if(Path->Contains(TEXT("\""))||Path->Contains(TEXT("\n"))||Path->Contains(TEXT("\r")))return Fail(Failure,TEXT("EXPORT_PATH_INVALID"),TEXT("Unsafe CLI argument path"));
 if(!Snapshot(Source,Root,Profile,Receipt.Dependencies,Failure))return false;
 TArray<FWarningApproval> Rules;
 if(!ReadAllowlist(AllowlistFile,Rules,Failure))return false;
 // The caller reserves a unique new path; never reuse a directory containing
 // an old output. Resolve the existing parent to prevent reparse-point escape.
 FString ActualRoot,ActualParent;
 if(!Canonical(Root,ActualRoot)||!Canonical(FPaths::GetPath(Staging),ActualParent)||!Within(ActualParent,ActualRoot))
  return Fail(Failure,TEXT("STAGING_OUTSIDE_ROOT"),Staging);
 if(IFileManager::Get().DirectoryExists(*Staging)||IFileManager::Get().FileExists(*Staging))return Fail(Failure,TEXT("STAGING_EXISTS"),Staging);
 if(!IFileManager::Get().MakeDirectory(*Staging,false))return Fail(Failure,TEXT("STAGING_CREATE_FAILED"),Staging);
 FString ActualStage;
 if(!Canonical(Staging,ActualStage)||!Within(ActualStage,ActualRoot))return Fail(Failure,TEXT("STAGING_OUTSIDE_ROOT"),Staging);
 if(Contract.Width<=0||Contract.Height<=0||Contract.Width>8192||Contract.Height>8192)return Fail(Failure,TEXT("OUTPUT_CONTRACT_FAILED"),TEXT("Dimensions must be1..8192"));
 const FString CookArgs=TEXT("--inputs \"")+Source+TEXT("\" --alias \"sbs://")+Profile.StandardPackages+TEXT("\" --output-path \"")+ActualStage+TEXT("\" --size-limit ")+FString::FromInt(FMath::CeilLogTwo(FMath::Max(Contract.Width,Contract.Height)));
 if(!RunCLI(Profile.Cooker,CookArgs,ActualStage,Timeout,Receipt.Cooker,Failure)||!AcceptDiagnostics(TEXT("cooker"),Receipt.Cooker,Rules,Receipt.Rejected,Failure))return false;
 if(!VerifySnapshot(Receipt.Dependencies,Failure))return false;
 const FString Archive=ActualStage/(FPaths::GetBaseFilename(Source)+TEXT(".sbsar"));
 if(!IFileManager::Get().FileExists(*Archive))return Fail(Failure,TEXT("COOK_OUTPUT_MISSING"),Archive);
 const FString RenderArgs=TEXT("render --inputs \"")+Archive+TEXT("\" --output-path \"")+ActualStage+TEXT("\" --output-name mask --output-format png --output-bit-depth 8 --no-report");
 if(!RunCLI(Profile.Renderer,RenderArgs,ActualStage,Timeout,Receipt.Renderer,Failure)||!AcceptDiagnostics(TEXT("renderer"),Receipt.Renderer,Rules,Receipt.Rejected,Failure))return false;
 Receipt.StagedImage=ActualStage/TEXT("mask.png");
 if(!DecodePNG(Receipt.StagedImage,Contract,Failure)||!VerifySnapshot(Receipt.Dependencies,Failure))return false;
 Receipt.Validated=true;return true;
}
bool SaveExportReceipt(const FString& File,const FExportReceipt& Receipt,FFailure& Failure)
{
 Failure={};
 if(IFileManager::Get().FileExists(*File))return Fail(Failure,TEXT("RECEIPT_EXISTS"),File);
 auto Json=MakeShared<FJsonObject>();Json->SetNumberField(TEXT("schema_version"),1);
 Json->SetStringField(TEXT("run_id"),Receipt.RunId);Json->SetStringField(TEXT("started_utc"),Receipt.StartedUtc);Json->SetStringField(TEXT("source"),Receipt.Source);
 Json->SetBoolField(TEXT("validated"),Receipt.Validated);Json->SetBoolField(TEXT("published"),Receipt.Published);
 Json->SetStringField(TEXT("published_image"),Receipt.PublishedImage);Json->SetStringField(TEXT("manifest_sha256"),Receipt.ManifestSHA256);
 Json->SetStringField(TEXT("published_sha256"),Receipt.PublishedSHA256);
 Json->SetStringField(TEXT("staged_image"),Receipt.StagedImage);Json->SetStringField(TEXT("failure_code"),Receipt.Failure.Code);Json->SetStringField(TEXT("failure_detail"),Receipt.Failure.Detail);
 auto ProcessJson=[](const FProcessReceipt& Process)
 {
  auto Out=MakeShared<FJsonObject>();Out->SetStringField(TEXT("executable"),Process.Executable);Out->SetStringField(TEXT("arguments"),Process.Arguments);
  Out->SetStringField(TEXT("stdout"),Process.Stdout);Out->SetStringField(TEXT("stderr"),Process.Stderr);Out->SetNumberField(TEXT("exit_code"),Process.NativeExit);
  Out->SetNumberField(TEXT("seconds"),Process.Seconds);Out->SetBoolField(TEXT("timed_out"),Process.TimedOut);Out->SetNumberField(TEXT("process_id"),Process.ProcessId);Out->SetBoolField(TEXT("process_stopped"),Process.ProcessStopped);return Out;
 };
 Json->SetObjectField(TEXT("cooker"),ProcessJson(Receipt.Cooker));Json->SetObjectField(TEXT("renderer"),ProcessJson(Receipt.Renderer));
 TArray<TSharedPtr<FJsonValue>> Blocks;for(const auto& Block:Receipt.Rejected)Blocks.Add(MakeShared<FJsonValueString>(Block));Json->SetArrayField(TEXT("rejected_diagnostics"),Blocks);
 TArray<TSharedPtr<FJsonValue>> Files;for(const auto& Dependency:Receipt.Dependencies)
 {
  auto Item=MakeShared<FJsonObject>();Item->SetStringField(TEXT("requested"),Dependency.Requested);Item->SetStringField(TEXT("canonical"),Dependency.Canonical);Item->SetStringField(TEXT("sha256"),Dependency.SHA256);Item->SetNumberField(TEXT("bytes"),Dependency.Bytes);Files.Add(MakeShared<FJsonValueObject>(Item));
 }
 Json->SetArrayField(TEXT("dependencies"),Files);FString Text;
 if(!FJsonSerializer::Serialize(Json,TJsonWriterFactory<>::Create(&Text))||!FFileHelper::SaveStringToFile(Text,*File,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,&IFileManager::Get(),FILEWRITE_NoReplaceExisting))return Fail(Failure,TEXT("RECEIPT_SAVE_FAILED"),File);
 return true;
}
}
