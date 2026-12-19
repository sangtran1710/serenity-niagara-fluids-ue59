#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "SourceArt/VFXForgeSourceArtJobs.h"
#include "ForgeSourceLink.h"
#include "VFXForgeMcpSettings.h"
#include "VFXForgeVFXAssetsToolset.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/Package.h"
#include "Misc/PackageName.h"
#include "ObjectTools.h"
#include "Settings/EditorLoadingSavingSettings.h"
#include "SourceArt/VFXForgeSourceArtUI.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SWindow.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
using namespace VFXForgeSourceArt;
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSourceArtCreateTest,"VFXForge.SourceArt.CreateJob",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSourceArtCreateTest::RunTest(const FString&)
{
 if(!FPaths::ProjectDir().Contains(TEXT("VFXForgeBlueprint_UE583_20261009"))) {AddError(TEXT("Fixture restricted to isolated lab subtree"));return false;}
 const FString Name=TEXT("Create_")+FGuid::NewGuid().ToString(EGuidFormats::Digits);
 const FString Folder=TEXT("/Game/ForgeSourceArtTests/")+Name;
 // Transient settings only: never call SaveConfig or mutate the actual CDO.
 const auto* ActualSettings=GetDefault<UEditorLoadingSavingSettings>();
 const bool ActualMonitor=ActualSettings->bMonitorContentDirectories,ActualAutoCreate=ActualSettings->bAutoCreateAssets;
 const int32 ActualMappings=ActualSettings->AutoReimportDirectorySettings.Num();
 TStrongObjectPtr<UEditorLoadingSavingSettings> WatchSettings(NewObject<UEditorLoadingSavingSettings>());
 WatchSettings->AutoReimportDirectorySettings.Reset();WatchSettings->bMonitorContentDirectories=true;WatchSettings->bAutoCreateAssets=true;
 FAutoReimportDirectoryConfig Watch;Watch.SourceDirectory=TEXT("/Game/");WatchSettings->AutoReimportDirectorySettings.Add(Watch);
 const FString OwnedSource=FPaths::ProjectContentDir()/TEXT("ForgeSourceArtTests")/Name/TEXT("_Source");
 auto WatchWarnings=AutoReimportWarningsForSettings(OwnedSource,*WatchSettings);
 TestEqual(TEXT("Native /Game mount warns for future source directory"),WatchWarnings.Num(),1);
 TestTrue(TEXT("Diagnostic reports auto-create and unresolved wildcard/factory coverage"),WatchWarnings.Num()&&WatchWarnings[0].Contains(TEXT("Auto Create Assets=true"))&&WatchWarnings[0].Contains(TEXT("not certified")));
 WatchSettings->bMonitorContentDirectories=false;
 TestEqual(TEXT("Disabled monitoring produces no warning"),AutoReimportWarningsForSettings(OwnedSource,*WatchSettings).Num(),0);
 WatchSettings->bMonitorContentDirectories=true;WatchSettings->bAutoCreateAssets=false;
 WatchWarnings=AutoReimportWarningsForSettings(OwnedSource,*WatchSettings);
 TestTrue(TEXT("Reimport risk remains when automatic creation disabled"),WatchWarnings.Num()&&WatchWarnings[0].Contains(TEXT("Auto Create Assets=false")));
 WatchSettings->AutoReimportDirectorySettings[0].SourceDirectory=FPaths::ProjectContentDir()/TEXT("Missing_")+Name;
 WatchSettings->AutoReimportDirectorySettings[0].MountPoint=TEXT("/Game/");
 WatchWarnings=AutoReimportWarningsForSettings(OwnedSource,*WatchSettings);
 TestTrue(TEXT("Invalid mapping explicitly unknown"),WatchWarnings.Num()==1&&WatchWarnings[0].Contains(TEXT("mapping unresolved")));
 const FString WatchFixture=FPaths::ProjectSavedDir()/TEXT("SourceArtWatchPolicy")/Name;
 IFileManager::Get().MakeDirectory(*(WatchFixture/TEXT("_Source/child")),true);
 WatchSettings->AutoReimportDirectorySettings[0].SourceDirectory=WatchFixture;
 WatchSettings->AutoReimportDirectorySettings[0].MountPoint.Reset();
 WatchWarnings=AutoReimportWarningsForSettings(WatchFixture/TEXT("_Source"),*WatchSettings);
 TestTrue(TEXT("Configured unmounted absolute directory cannot use runtime fallback"),WatchWarnings.Num()==1&&WatchWarnings[0].Contains(TEXT("mapping unresolved")));
 WatchSettings->AutoReimportDirectorySettings[0].SourceDirectory=WatchFixture/TEXT("_Source/child");
 WatchSettings->AutoReimportDirectorySettings[0].MountPoint=TEXT("/Game/");
 TestEqual(TEXT("Monitoring a child of source is also a risk"),AutoReimportWarningsForSettings(WatchFixture/TEXT("_Source"),*WatchSettings).Num(),1);
 WatchSettings->AutoReimportDirectorySettings[0].SourceDirectory=FPaths::ProjectContentDir();
 TestEqual(TEXT("Unrelated source outside mapped Content does not warn"),AutoReimportWarningsForSettings(WatchFixture,*WatchSettings).Num(),0);
 TestEqual(TEXT("Preferences monitor untouched"),ActualSettings->bMonitorContentDirectories,ActualMonitor);
 TestEqual(TEXT("Preferences auto-create untouched"),ActualSettings->bAutoCreateAssets,ActualAutoCreate);
 TestEqual(TEXT("Preferences mapping count untouched"),ActualSettings->AutoReimportDirectorySettings.Num(),ActualMappings);
 FCreatePlan Plan;FFailure Error;FCreateReceipt Receipt;
 TestFalse(TEXT("No request scope refused"),PlanCreate(TEXT(""),Folder,Name,TEXT("grayscale8"),256,false,true,Plan,Error));
 TestFalse(TEXT("Unsupported flipbook explicit refusal"),PlanCreate(TEXT("fixture"),Folder,Name,TEXT("flipbook"),256,false,true,Plan,Error));
 TestTrue(TEXT("Plan creates no source"),PlanCreate(TEXT("fixture"),Folder,Name,TEXT("grayscale8"),256,false,true,Plan,Error));
 TestFalse(TEXT("Plan did not write manifest"),IFileManager::Get().FileExists(*(Plan.Project/Plan.ManifestRelative)));
 TestFalse(TEXT("Another session refused"),ApplyCreate(TEXT("other-fixture"),Plan.Token,Receipt));
 TestEqual(TEXT("Wrong-session code"),Receipt.Failure.Code,FString(TEXT("CREATE_PLAN_WRONG_SESSION")));
 DiscardCreatePlan(TEXT("other-fixture"),Plan.Token); // Wrong owner cannot cancel.
 if(!TestTrue(TEXT("Create native source/manifest/proxy"),ApplyCreate(TEXT("fixture"),Plan.Token,Receipt))) {AddError(Receipt.Failure.Code+TEXT(": ")+Receipt.Failure.Detail);return false;}
 TestEqual(TEXT("Complete status"),Receipt.Status,FString(TEXT("created")));TestEqual(TEXT("Three files created"),Receipt.CreatedFiles.Num(),3);
 TestTrue(TEXT("Receipt outside Content"),Receipt.File.Contains(TEXT("/Saved/ForgeSourceArt/")));
 FJob Job;TestTrue(TEXT("Created manifest readable"),ReadManifest(Plan.Project,Plan.Project/Plan.ManifestRelative,Job,Error));
 TestEqual(TEXT("Stable Job ID"),Job.Id,Plan.Id);TestFalse(TEXT("Mask is linear"),Job.SRGB);TestTrue(TEXT("Mip contract"),Job.GenerateMips);
 TStrongObjectPtr<UForgeSourceLink> Link(LoadObject<UForgeSourceLink>(nullptr,*Receipt.ShortcutPath));
 if(!TestNotNull(TEXT("Saved proxy load"),Link.Get()))return false;
 FString State;TestTrue(TEXT("New proxy resolves"),ResolveLink(Link.Get(),Job,State,Error));TestEqual(TEXT("Source exists, export not assumed"),State,FString(TEXT("export_stale_or_unknown")));
 TestFalse(TEXT("One-use token"),ApplyCreate(TEXT("fixture"),Plan.Token,Receipt));
 TestFalse(TEXT("Duplicate name never overwrites"),PlanCreate(TEXT("fixture"),Folder,Name,TEXT("grayscale8"),256,false,true,Plan,Error));
 const FString CancelName=Name+TEXT("_Cancelled");
 TestTrue(TEXT("Preview cancellable UI plan"),PlanCreate(TEXT("fixture"),Folder,CancelName,TEXT("rgba8"),256,false,true,Plan,Error));
 const FString CancelManifest=Plan.Project/Plan.ManifestRelative;
 DiscardCreatePlan(TEXT("fixture"),Plan.Token);
 TestFalse(TEXT("Cancelled plan cannot write"),ApplyCreate(TEXT("fixture"),Plan.Token,Receipt));
 TestEqual(TEXT("Cancelled token is unavailable"),Receipt.Failure.Code,FString(TEXT("CREATE_PLAN_UNKNOWN")));
 TestFalse(TEXT("Cancelling plan leaves no manifest"),IFileManager::Get().FileExists(*CancelManifest));
 FVFXForgeToolRegistry Registry;FVFXForgeVFXAssetsToolset Toolset;Toolset.RegisterTools(Registry);auto Input=MakeShared<FJsonObject>();Input->SetStringField(TEXT("plan_token"),TEXT("none"));Input->SetStringField(TEXT("analysis_id"),TEXT("not-approved"));TSharedPtr<FJsonObject> Result;
 TestFalse(TEXT("Registered writer refuses unavailable gate"),Registry.ExecuteTool(TEXT("VFXAssets"),TEXT("create_source_art_job"),Input,Result));
 if(Result)TestEqual(TEXT("Gate refusal"),Result->GetStringField(TEXT("error_code")),FString(TEXT("EDIT_GATE_UNAVAILABLE")));
 // Native delete of this test's unique saved shortcut only, not a fabricated
 // registry removal. Authored SBS and manifest are independent source files.
 FString SourceHash,ManifestHash;TestTrue(TEXT("Source checkpoint before shortcut deletion"),HashFile(Job.Source,SourceHash,Error));TestTrue(TEXT("Manifest checkpoint before shortcut deletion"),HashFile(Job.Manifest,ManifestHash,Error));
 const FString ShortcutFile=FPackageName::LongPackageNameToFilename(Link->GetOutermost()->GetName(),FPackageName::GetAssetPackageExtension());
 TestTrue(TEXT("Shortcut package exists before deletion"),IFileManager::Get().FileExists(*ShortcutFile));
 UObject* OwnedShortcut=Link.Get();Link.Reset();
 TestEqual(TEXT("Native owned shortcut deletion"),ObjectTools::DeleteObjectsUnchecked({OwnedShortcut}),1);
 TestFalse(TEXT("Native delete removes shortcut package file"),IFileManager::Get().FileExists(*ShortcutFile));
 FString SourceAfter,ManifestAfter;TestTrue(TEXT("Source survives native shortcut deletion"),HashFile(Job.Source,SourceAfter,Error));TestTrue(TEXT("Manifest survives native shortcut deletion"),HashFile(Job.Manifest,ManifestAfter,Error));
 TestEqual(TEXT("Source bytes unchanged by deletion"),SourceAfter,SourceHash);TestEqual(TEXT("Manifest bytes unchanged by deletion"),ManifestAfter,ManifestHash);
 return true;
}
class FSourceCreateScreenshot : public IAutomationLatentCommand
{
 FAutomationTestBase* Test;TSharedPtr<SWindow> Window;uint64 FirstFrame=GFrameCounter;double Deadline=FPlatformTime::Seconds()+10;
public:
 FSourceCreateScreenshot(FAutomationTestBase* InTest,TSharedPtr<SWindow> InWindow):Test(InTest),Window(InWindow){}
 bool Update() override
 {
  if(GFrameCounter<FirstFrame+5&&FPlatformTime::Seconds()<Deadline)return false;
  TArray<FColor> Pixels;FIntVector Size;const bool Captured=FSlateApplication::Get().TakeScreenshot(Window->GetContent(),Pixels,Size);
  if(!Captured||Size.X<=0||Size.Y<=0||Pixels.Num()!=Size.X*Size.Y)Test->AddError(TEXT("Slate form screenshot unavailable; no visual pass"));
  else{const FString Dir=FPaths::ProjectSavedDir()/TEXT("SourceArtCreateUI")/FGuid::NewGuid().ToString(EGuidFormats::Digits);IFileManager::Get().MakeDirectory(*Dir,true);auto& Module=FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));auto PNG=Module.CreateImageWrapper(EImageFormat::PNG);if(!PNG->SetRaw(Pixels.GetData(),Pixels.Num()*sizeof(FColor),Size.X,Size.Y,ERGBFormat::BGRA,8)||!FFileHelper::SaveArrayToFile(PNG->GetCompressed(),*(Dir/TEXT("create-form.png"))))Test->AddError(TEXT("Form PNG save failed"));else Test->AddInfo(TEXT("Rendered production Slate form: ")+Dir/TEXT("create-form.png")+TEXT(". No click/create/approval acceptance."));}
  Window->RequestDestroyWindow();Window.Reset();return true;
 }
};
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSourceCreateUIRenderTest,"VFXForge.Rendering.SourceArtCreateForm",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSourceCreateUIRenderTest::RunTest(const FString&)
{
 auto Window=CreateWindowForRenderTest();if(!Window){AddError(TEXT("Unattended isolated lab/explicit UI fixture flag required"));return false;}AddCommand(new FSourceCreateScreenshot(this,Window));return true;
}
#endif
