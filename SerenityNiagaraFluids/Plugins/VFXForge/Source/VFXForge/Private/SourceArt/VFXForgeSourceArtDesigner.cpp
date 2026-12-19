#include "VFXForgeSourceArtDesigner.h"
#include "VFXForgeMcpSettings.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/MessageDialog.h"
#include "Serialization/JsonSerializer.h"
#include "HAL/PlatformProcess.h"
#include "Windows/WindowsHWrapper.h"
#include <tlhelp32.h>

namespace VFXForgeSourceArt
{
static TArray<FDesignerOpenRecord> OpenRecords;
static FString NormalSource(FString Source){FPaths::NormalizeFilename(Source);return Source;}
static bool SameProcess(const FDesignerProcess& A,const FDesignerProcess& B){return A.PID==B.PID&&A.Birth==B.Birth;}
FDesignerOpenDecision DecideDesignerOpen(const FString& Source,const TArray<FDesignerProcess>& Live,bool Complete,TArray<FDesignerOpenRecord>& Records)
{
 if(!Complete)return {EDesignerOpenAction::ManualOnly,0,TEXT("Designer process identity could not be verified. Use Copy Source Path / Show Source Folder.")};
 Records.RemoveAll([&](const FDesignerOpenRecord& Record){return !Live.ContainsByPredicate([&](const FDesignerProcess& Process){return SameProcess(Process,Record.Process);});});
 if(Live.Num()>=2)return {EDesignerOpenAction::ManualOnly,0,TEXT("Multiple Designer processes are running. Use Copy Source Path / Show Source Folder; no automatic routing.")};
 if(Live.IsEmpty())return {EDesignerOpenAction::Launch,0,TEXT("No Designer process is running")};
 const FString Path=NormalSource(Source);
 if(Records.ContainsByPredicate([&](const FDesignerOpenRecord& Record){return SameProcess(Record.Process,Live[0])&&NormalSource(Record.Source).Equals(Path,ESearchCase::IgnoreCase);}))return {EDesignerOpenAction::SwitchWindow,Live[0].PID,TEXT("This file may already be open. Switch to Designer; if you Still Open and Designer asks to discard changes, choose No.")};
 return {EDesignerOpenAction::Launch,Live[0].PID,TEXT("One Designer process; this editor has not recorded opening this file in that process")};
}
static uint64 BirthTime(HANDLE Process)
{
 FILETIME Created,Exit,Kernel,User;if(!GetProcessTimes(Process,&Created,&Exit,&Kernel,&User))return 0;
 return (uint64(Created.dwHighDateTime)<<32)|Created.dwLowDateTime;
}
bool InspectDesignerProcesses(const FString& Executable,TArray<FDesignerProcess>& Processes,FFailure& Error)
{
 Processes.Reset();Error={};FString Expected;if(!CanonicalPath(Executable,Expected)){Error={TEXT("DESIGNER_EXECUTABLE_MISSING"),Executable};return false;}
 HANDLE Snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);if(Snapshot==INVALID_HANDLE_VALUE){Error={TEXT("DESIGNER_PROCESS_ENUMERATION_FAILED"),TEXT("Unable to enumerate processes")};return false;}
 PROCESSENTRY32W Entry{};Entry.dwSize=sizeof(Entry);bool Complete=true;
 for(BOOL Found=Process32FirstW(Snapshot,&Entry);Found;Found=Process32NextW(Snapshot,&Entry))
 {
  if(!FPaths::GetCleanFilename(Expected).Equals(Entry.szExeFile,ESearchCase::IgnoreCase))continue;
  HANDLE Process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,false,Entry.th32ProcessID);
  if(!Process){Complete=false;continue;}
  WCHAR Buffer[32768];DWORD Length=UE_ARRAY_COUNT(Buffer);FString Actual;
  const bool Resolved=QueryFullProcessImageNameW(Process,0,Buffer,&Length)&&CanonicalPath(FString(Length,Buffer),Actual);
  const uint64 Birth=BirthTime(Process);CloseHandle(Process);
  if(!Resolved||!Birth){Complete=false;continue;}
  if(Actual.Equals(Expected,ESearchCase::IgnoreCase))Processes.Add({Entry.th32ProcessID,Birth});
 }
 const DWORD LastError=GetLastError();CloseHandle(Snapshot);
 if(LastError!=ERROR_NO_MORE_FILES)Complete=false;
 if(!Complete)Error={TEXT("DESIGNER_PROCESS_IDENTITY_UNKNOWN"),TEXT("Some matching processes could not be identified; no automatic open")};return Complete;
}
static bool ReadDesignerExecutable(FString& Executable)
{
 const FString Profile=GetDefault<UVFXForgeMcpSettings>()->SourceArtToolchainProfile;FString Text;TSharedPtr<FJsonObject> Json;
 return FFileHelper::LoadFileToString(Text,*(FPaths::IsRelative(Profile)?FPaths::ProjectDir()/Profile:Profile))&&Text.Len()<=65536&&FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Json)&&Json&&Json->HasTypedField<EJson::String>(TEXT("designer"))&&Json->TryGetStringField(TEXT("designer"),Executable)&&!FPaths::IsRelative(Executable)&&!Executable.Contains(TEXT("\""));
}
FDesignerOpenDecision ProposeDesignerOpen(const FString& Source)
{
 FString Executable,Path;
 if(!CanonicalPath(Source,Path))return {EDesignerOpenAction::ManualOnly,0,TEXT("Source is missing; no open request is permitted")};
 if(!ReadDesignerExecutable(Executable))return {EDesignerOpenAction::ManualOnly,0,TEXT("Set the absolute designer executable in the local toolchain profile; no installation path is guessed")};
 TArray<FDesignerProcess> Live;FFailure Error;const bool Complete=InspectDesignerProcesses(Executable,Live,Error);
 return DecideDesignerOpen(Path,Live,Complete,OpenRecords);
}
void HumanOpenDesigner(const FString& Source)
{
 auto Show=[](const FString& Text){FMessageDialog::Open(EAppMsgType::Ok,FText::FromString(Text));};
 FString SourcePath;if(!CanonicalPath(Source,SourcePath)||!SourcePath.EndsWith(TEXT(".sbs"))||SourcePath.Contains(TEXT("\""))){Show(TEXT("SBS source is missing or unsafe to quote"));return;}
 FString Executable;
 if(!ReadDesignerExecutable(Executable)){Show(TEXT("Set the absolute Designer executable in the local toolchain profile field designer. Forge does not guess an installation path."));return;}
 TArray<FDesignerProcess> Live;FFailure Error;const bool Complete=InspectDesignerProcesses(Executable,Live,Error);const auto Decision=DecideDesignerOpen(SourcePath,Live,Complete,OpenRecords);
 if(Decision.Action==EDesignerOpenAction::ManualOnly){Show(Decision.Reason+TEXT("\n")+SourcePath);return;}
 if(Decision.Action==EDesignerOpenAction::SwitchWindow)
 {
  const FString Warning=FString::Printf(TEXT("File may be open in Designer PID %u. Please switch windows.\n\nStill Open? If Designer asks to discard changes, choose No.\n%s"),Decision.PID,*SourcePath);
  if(FMessageDialog::Open(EAppMsgType::YesNo,FText::FromString(Warning))!=EAppReturnType::Yes)return;
 }
 if(OpenRecords.Num()>=256){Show(TEXT("Designer open-history limit reached; use Copy Source Path / Show Source Folder."));return;}
 // Recheck process identity after any modal wait; don't route using a stale PID.
 TArray<FDesignerProcess> Current;if(!InspectDesignerProcesses(Executable,Current,Error)||Current.Num()!=Live.Num()||(Live.Num()==1&&!SameProcess(Current[0],Live[0]))){Show(TEXT("Designer processes changed during confirmation. Retry the action; no file was opened."));return;}
 uint32 LaunchedPID=0;const FString Arguments=TEXT("\"")+SourcePath+TEXT("\"");
 auto Handle=FPlatformProcess::CreateProc(*Executable,*Arguments,true,false,false,&LaunchedPID,0,nullptr,nullptr);
 if(!Handle.IsValid()){Show(TEXT("Designer launch failed; no bridge or mailbox fallback was attempted"));return;}
 FDesignerProcess Target=Live.Num()==1?Live[0]:FDesignerProcess{LaunchedPID,0};
 if(!Target.Birth){HANDLE Process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,false,LaunchedPID);if(Process){Target.Birth=BirthTime(Process);CloseHandle(Process);}}
 FPlatformProcess::CloseProc(Handle); // Never stop the GUI process.
 if(Target.Birth)OpenRecords.Add({SourcePath,Target,FDateTime::UtcNow()});
 else Show(TEXT("Open request sent but PID identity could not be recorded. No package state was inspected or changed by Forge."));
}
void ResetDesignerOpenRecords(){OpenRecords.Reset();}
}
