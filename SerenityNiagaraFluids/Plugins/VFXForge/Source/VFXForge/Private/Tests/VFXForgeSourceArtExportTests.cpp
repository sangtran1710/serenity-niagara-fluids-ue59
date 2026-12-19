#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "SourceArt/VFXForgeSourceArtJobs.h"
#include "ForgeSourceLink.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/Package.h"
#include "Windows/WindowsHWrapper.h"
#include "AutoReimport/AutoReimportManager.h"
#include "Settings/EditorLoadingSavingSettings.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "UObject/UObjectIterator.h"
#include "Engine/Texture2D.h"
using namespace VFXForgeSourceArt;
class FWaitSourceArtExport : public IAutomationLatentCommand
{
 FAutomationTestBase* Test;FString Scope,Id;double Deadline;
public:
 FWaitSourceArtExport(FAutomationTestBase* InTest,const FString& InScope,const FString& InId):Test(InTest),Scope(InScope),Id(InId),Deadline(FPlatformTime::Seconds()+200){}
 bool Update() override
 {
  FExportJobStatus Result;FFailure Error;
  if(!PollExportJob(Scope,Id,Result,Error)){Test->AddError(Error.Code+TEXT(": ")+Error.Detail);return true;}
  if(Result.State==TEXT("running"))
  {
   if(FPlatformTime::Seconds()<Deadline)return false;
   Test->AddError(TEXT("Owned export did not finish within200s; inspect job, do not restart blindly"));return true;
  }
  Test->TestEqual(TEXT("Native job completed"),Result.State,FString(TEXT("succeeded")));
  if(Result.State!=TEXT("succeeded")){Test->AddError(Result.Receipt.Failure.Code+TEXT(": ")+Result.Receipt.Failure.Detail);return true;}
  Test->TestTrue(TEXT("Validated before publish"),Result.Receipt.Validated);Test->TestTrue(TEXT("Publish receipt"),Result.Receipt.Published);
  Test->TestTrue(TEXT("Published image outside Content"),Result.Receipt.PublishedImage.Contains(TEXT("/Saved/ForgeSourceArt/")));
  Test->TestTrue(TEXT("Native PNG contract"),DecodePNG(Result.Receipt.PublishedImage,{256,256,false},Error));
  Test->TestTrue(TEXT("Raw receipt exists"),IFileManager::Get().FileExists(*Result.ReceiptFile));
  FExportJobStatus Again;Test->TestTrue(TEXT("Job result retained"),PollExportJob(Scope,Id,Again,Error));Test->TestEqual(TEXT("Same image on repeated poll"),Again.Receipt.PublishedImage,Result.Receipt.PublishedImage);
  return true;
 }
};
// Native exclusive file handle exercises the worker's disk gate, independently
// of its in-memory busy check. This is not a two-editor concurrency test.
class FWaitSourceArtLockedExport : public IAutomationLatentCommand
{
 FAutomationTestBase* Test;FString Scope,Id,Work;FProfile Profile;
 TStrongObjectPtr<UForgeSourceLink> Link;HANDLE Lock;double Deadline;
public:
 FWaitSourceArtLockedExport(FAutomationTestBase* InTest,const FString& InScope,const FString& InId,const FString& InWork,const FProfile& InProfile,UForgeSourceLink* InLink,HANDLE InLock)
 :Test(InTest),Scope(InScope),Id(InId),Work(InWork),Profile(InProfile),Link(InLink),Lock(InLock),Deadline(FPlatformTime::Seconds()+30){}
 ~FWaitSourceArtLockedExport(){if(Lock!=INVALID_HANDLE_VALUE)CloseHandle(Lock);}
 bool Update() override
 {
  FExportJobStatus Result;FFailure Error;
  if(!PollExportJob(Scope,Id,Result,Error)){Test->AddError(Error.Code);return true;}
  if(Result.State==TEXT("running"))
  {
   if(FPlatformTime::Seconds()<Deadline)return false;
   Test->AddError(TEXT("Locked worker did not finish within30s"));return true;
  }
  Test->TestEqual(TEXT("Disk-lock contention fails export"),Result.State,FString(TEXT("failed")));
  Test->TestEqual(TEXT("Disk-lock failure identifies busy gate"),Result.Receipt.Failure.Code,FString(TEXT("SOURCE_ART_BUSY")));
  Test->TestFalse(TEXT("Busy export does not publish"),Result.Receipt.Published);
  TArray<FString> Images;IFileManager::Get().FindFiles(Images,*(Work/TEXT("exports/*.png")),true,false);
  Test->TestEqual(TEXT("No generated image while lock held"),Images.Num(),0);
  CloseHandle(Lock);Lock=INVALID_HANDLE_VALUE;
  FExportJobStatus Retained;
  Test->TestTrue(TEXT("Busy result remains queryable after release"),PollExportJob(Scope,Id,Retained,Error));
  Test->TestEqual(TEXT("Retained result does not turn into success"),Retained.State,FString(TEXT("failed")));
  FExportJobStatus Retry;
  if(!StartExportJob(Scope,Link.Get(),Profile,90,Retry,Error)){Test->AddError(Error.Code+TEXT(": ")+Error.Detail);return true;}
  Test->TestTrue(TEXT("Retry gets independent job identity"),Retry.Id!=Id);
  FExportJobStatus Other;
  Test->TestFalse(TEXT("Second job does not replace running retry"),StartExportJob(Scope,Link.Get(),Profile,90,Other,Error));
  Test->TestEqual(TEXT("Running retry busy refusal"),Error.Code,FString(TEXT("SOURCE_ART_BUSY")));
  Test->AddCommand(new FWaitSourceArtExport(Test,Scope,Retry.Id));return true;
 }
};
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSourceArtExportTest,"VFXForge.SourceArt.ExportJob",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSourceArtExportTest::RunTest(const FString&)
{
 if(!FPaths::ProjectDir().Contains(TEXT("VFXForgeBlueprint_UE583_20261009"))){AddError(TEXT("Fixture restricted to isolated lab subtree"));return false;}
 const FString Scope=TEXT("export-fixture");FCreatePlan Plan;FCreateReceipt Receipt;FFailure Error;
 const FString Name=TEXT("Export_")+FGuid::NewGuid().ToString(EGuidFormats::Digits);
 if(!PlanCreate(Scope,TEXT("/Game/ForgeSourceArtTests/")+Name,Name,TEXT("grayscale8"),256,false,true,Plan,Error)||!ApplyCreate(Scope,Plan.Token,Receipt)){AddError(Error.Code+Receipt.Failure.Code);return false;}
 TStrongObjectPtr<UForgeSourceLink> Link(LoadObject<UForgeSourceLink>(nullptr,*Receipt.ShortcutPath));if(!TestNotNull(TEXT("Source shortcut"),Link.Get()))return false;
 FProfile Profile;if(!LoadProfile(FPaths::ProjectSavedDir()/TEXT("SourceArtPreflight_20261014/p1b/toolchain.local.json"),Profile,Error)){AddError(Error.Code);return false;}
 const FString Work=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("ForgeSourceArt")/Plan.Id.ToString(EGuidFormats::DigitsWithHyphensLower));
 IFileManager::Get().MakeDirectory(*Work,true);
 HANDLE Lock=CreateFileW(*(Work/TEXT(".export.lock")),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,nullptr);
 if(Lock==INVALID_HANDLE_VALUE){AddError(TEXT("Owned export contention handle failed"));return false;}
 FExportJobStatus Status;
 if(!StartExportJob(Scope,Link.Get(),Profile,90,Status,Error)){CloseHandle(Lock);AddError(Error.Code+TEXT(": ")+Error.Detail);return false;}
 FExportJobStatus Other;
 TestFalse(TEXT("Wrong session cannot read job"),PollExportJob(TEXT("another-fixture"),Status.Id,Other,Error));TestEqual(TEXT("Session refusal"),Error.Code,FString(TEXT("EXPORT_JOB_WRONG_SESSION")));
 ADD_LATENT_AUTOMATION_COMMAND(FWaitSourceArtLockedExport(this,Scope,Status.Id,Work,Profile,Link.Get(),Lock));return true;
}
#if WITH_EDITOR
class FObserveSourceArtAutoImport : public IAutomationLatentCommand
{
 FAutomationTestBase* Test;FString Scope,Id,Folder,Shortcut;double Deadline,QuietUntil=0;
public:
 FObserveSourceArtAutoImport(FAutomationTestBase* InTest,const FString& InScope,const FString& InId,const FString& InFolder,const FString& InShortcut)
 :Test(InTest),Scope(InScope),Id(InId),Folder(InFolder),Shortcut(InShortcut),Deadline(FPlatformTime::Seconds()+60){}
 bool Update() override
 {
  FExportJobStatus Export;FFailure Error;
  if(!PollExportJob(Scope,Id,Export,Error)){Test->AddError(Error.Code);return true;}
  if(Export.State==TEXT("running")){if(FPlatformTime::Seconds()<Deadline)return false;Test->AddError(TEXT("Owned export observation timed out"));return true;}
  if(Export.State!=TEXT("succeeded")){Test->AddError(Export.Receipt.Failure.Code);return true;}
  if(!QuietUntil)QuietUntil=FPlatformTime::Seconds()+FMath::Max(15.f,GetDefault<UEditorLoadingSavingSettings>()->AutoReimportThreshold+5.f);
  auto& Registry=FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
  TArray<FAssetData> Assets;Registry.GetAssetsByPath(FName(*Folder),Assets,true);
  bool Positive=false;
  for(const auto& Asset:Assets)
  {
   const FString Path=Asset.GetSoftObjectPath().ToString();
   if(Path==Folder+TEXT("/MonitorPositive.MonitorPositive")){Positive=Asset.GetClass()==UTexture2D::StaticClass();continue;}
   if(Path!=Shortcut){Test->AddError(TEXT("Unexpected auto-created source asset: ")+Path);return true;}
  }
  if(FPlatformTime::Seconds()<QuietUntil)return false;
  if(!Positive){if(FPlatformTime::Seconds()<Deadline)return false;Test->AddError(TEXT("PNG positive control not auto-imported: no proof watcher processed this folder; inspect native prompt/filters"));return true;}
  Test->TestTrue(TEXT("Source export published outside Content"),Export.Receipt.PublishedImage.Contains(TEXT("/Saved/ForgeSourceArt/")));
  Test->TestEqual(TEXT("Only explicit shortcut and native PNG positive control present"),Assets.Num(),2);
  Test->AddInfo(TEXT("Bounded native AutoReimport observation: PNG positive control imported; no extra asset from source SBS/manifest or headless export. No Substance-enabled claim; no Preferences changed."));return true;
 }
};
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSourceArtAutoImportTest,"VFXForge.Persistence.SourceArtAutoReimportLifecycle",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSourceArtAutoImportTest::RunTest(const FString&)
{
 if(!FPaths::ProjectDir().Contains(TEXT("VFXForgeBlueprint_UE583_20261009"))||!IFileManager::Get().FileExists(*(FPaths::ProjectDir()/TEXT(".forge-source-clone-fixture")))){AddError(TEXT("Owned isolated clone marker required"));return false;}
 const auto* Settings=GetDefault<UEditorLoadingSavingSettings>();
 if(!Settings->bMonitorContentDirectories||!Settings->bAutoCreateAssets||Settings->bPromptBeforeAutoImporting){AddError(TEXT("Existing monitor/auto-create settings do not permit unattended positive control; no Preferences changed"));return false;}
 bool Monitored=false;
 for(TObjectIterator<UAutoReimportManager> It;It;++It)if(!It->HasAnyFlags(RF_ClassDefaultObject))
  for(const auto& Directory:It->GetMonitoredDirectories())if(Directory.MountPoint==TEXT("/Game/")&&FPaths::ConvertRelativePathToFull(Directory.Path)==FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir()))Monitored=true;
 if(!Monitored){AddError(TEXT("No live native /Game Content monitor; start own clone without -unattended"));return false;}
 const FString Scope=TEXT("auto-reimport-fixture"),Name=TEXT("AutoMonitor_")+FGuid::NewGuid().ToString(EGuidFormats::Digits),Folder=TEXT("/Game/ForgeSourceArtTests/")+Name;
 FCreatePlan Plan;FCreateReceipt Receipt;FFailure Error;
 if(!PlanCreate(Scope,Folder,Name,TEXT("grayscale8"),256,false,true,Plan,Error)||!ApplyCreate(Scope,Plan.Token,Receipt)){AddError(Error.Code+Receipt.Failure.Code);return false;}
 TStrongObjectPtr<UForgeSourceLink> Link(LoadObject<UForgeSourceLink>(nullptr,*Receipt.ShortcutPath));if(!Link){AddError(TEXT("Owned shortcut unavailable"));return false;}
 FProfile Profile;const FString Preflight=FPaths::ProjectSavedDir()/TEXT("SourceArtPreflight_20261014/p1b");
 if(!LoadProfile(Preflight/TEXT("toolchain.local.json"),Profile,Error)){AddError(Error.Code);return false;}
 // Positive control is intentionally beside assets, NOT in _Source. Native
 // auto import, not this test, must create its Texture2D.
 const FString Positive=FPaths::ProjectContentDir()/TEXT("ForgeSourceArtTests")/Name/TEXT("MonitorPositive.png");
 if(IFileManager::Get().Copy(*Positive,*(Preflight/TEXT("gray/mask.png")),false,false)!=COPY_OK){AddError(TEXT("Owned positive-control PNG copy failed"));return false;}
 FExportJobStatus Export;if(!StartExportJob(Scope,Link.Get(),Profile,90,Export,Error)){AddError(Error.Code);return false;}
 ADD_LATENT_AUTOMATION_COMMAND(FObserveSourceArtAutoImport(this,Scope,Export.Id,Folder,Receipt.ShortcutPath));return true;
}
#endif
#endif
