#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "SourceArt/VFXForgeHoudiniSource.h"
#include "SourceArt/VFXForgeSourceArtJobs.h"
#include "ForgeHoudiniSource.h"
#include "VFXForgeSubsystem.h"
#include "VFXForgeVFXAssetsToolset.h"
#include "Editor.h"
#include "ToolMenus.h"
#include "AssetToolsModule.h"
#include "AssetTypeActions_Base.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "UObject/StrongObjectPtr.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SWindow.h"
#include "Widgets/Layout/SBox.h"
#include "ImageUtils.h"
#include "ContentBrowserModule.h"
#include "IContentBrowserSingleton.h"
#include "ContentBrowserDataSubsystem.h"
using namespace VFXForgeHoudiniSource;
class FHipBrowserScreenshot final:public IAutomationLatentCommand
{
 TSharedRef<SWindow> Window;FString File;FAutomationTestBase* Test;double Ready=FPlatformTime::Seconds()+1.0;
public:
 FHipBrowserScreenshot(TSharedRef<SWindow> W,FString F,FAutomationTestBase* T):Window(W),File(MoveTemp(F)),Test(T){}
 bool Update() override
 {
  if(FPlatformTime::Seconds()<Ready)return false;
  TArray<FColor> Pixels;FIntVector Size;
  bool HasTile=false;FString Tree;TFunction<void(const TSharedRef<SWidget>&,int)> Dump=[&](const TSharedRef<SWidget>& W,int Depth){const auto G=W->GetCachedGeometry();HasTile|=W->GetTypeAsString()==TEXT("SAssetTileItem")&&G.GetLocalSize().X>0&&G.GetLocalSize().Y>0;Tree+=FString::ChrN(Depth,TEXT(' '))+W->GetTypeAsString()+TEXT(" ")+G.GetLocalSize().ToString()+TEXT(" ")+W->GetVisibility().ToString()+TEXT("\n");auto* Children=W->GetChildren();for(int N=0;N<Children->Num();++N)Dump(Children->GetChildAt(N),Depth+1);};Dump(Window,0);FFileHelper::SaveStringToFile(Tree,*(FPaths::GetPath(File)/TEXT("19_BrowserGeometry.txt")));Test->TestTrue(TEXT("Native Content Browser contains a visible asset tile"),HasTile);
  if(Test->TestTrue(TEXT("Capture populated native asset picker"),FSlateApplication::Get().TakeScreenshot(Window,Pixels,Size))){TArray64<uint8> Png;FImageUtils::PNGCompressImageArray(Size.X,Size.Y,Pixels,Png);Test->TestTrue(TEXT("Save browser evidence"),FFileHelper::SaveArrayToFile(Png,*File));}
  FSlateApplication::Get().RequestDestroyWindow(Window);return true;
 }
};
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeHipSourceTest,"VFXForge.SourceArt.HoudiniCreate",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FForgeHipSourceTest::RunTest(const FString&)
{
 if(!FPaths::ProjectDir().Contains(TEXT("VFXForgeBlueprint_UE583_20261009"))||!IFileManager::Get().FileExists(*(FPaths::ProjectDir()/TEXT(".vfxforge-isolated-upgrade")))){AddError(TEXT("Isolated lab only"));return false;}
 const FString Name=TEXT("Hip_")+FGuid::NewGuid().ToString(EGuidFormats::Digits),Folder=TEXT("/Game/ForgeHoudiniTests")/Name;
 VFXForgeSourceArt::FFailure E;FPlan P;FString Asset,Receipt,Source;
 TestFalse(TEXT("Anonymous create planning refused"),Plan(TEXT(""),Folder,Name,P,E));
 TestFalse(TEXT("Traversal name refused"),Plan(TEXT("fixture"),Folder,TEXT("../bad"),P,E));
 TestFalse(TEXT("Engine mount refused"),Plan(TEXT("fixture"),TEXT("/Engine/Bad"),Name,P,E));
 if(!TestTrue(TEXT("Plan blank HIP"),Plan(TEXT("fixture"),Folder,Name,P,E))){AddError(E.Detail);return false;}
 TestFalse(TEXT("Plan does not write HIP"),IFileManager::Get().FileExists(*P.Source));
 TestFalse(TEXT("Wrong session cannot consume token"),Create(TEXT("other"),P.Token,Asset,Receipt,E));
 if(!TestTrue(TEXT("Create HIP manifest and shortcut"),Create(TEXT("fixture"),P.Token,Asset,Receipt,E))){AddError(E.Code+TEXT(": ")+E.Detail);return false;}
 TestTrue(TEXT("HIP exists nonempty"),IFileManager::Get().FileSize(*P.Source)>100);
 TestTrue(TEXT("Manifest exists"),IFileManager::Get().FileExists(*P.Manifest));TestTrue(TEXT("Receipt exists"),IFileManager::Get().FileExists(*Receipt));
 auto* Link=LoadObject<UForgeHoudiniSource>(nullptr,*Asset);if(!TestNotNull(TEXT("Saved shortcut"),Link))return false;
 TestTrue(TEXT("Editor-only source"),Link->IsEditorOnly());TestTrue(TEXT("Identity resolves source"),Resolve(Link,Source,E));TestEqual(TEXT("Exact HIP resolved"),Source,FPaths::ConvertRelativePathToFull(P.Source));
 TestFalse(TEXT("One-shot token"),Create(TEXT("fixture"),P.Token,Asset,Receipt,E));
 FPlan Collision;TestFalse(TEXT("Existing job cannot overwrite"),Plan(TEXT("fixture"),Folder,Name,Collision,E));
 const FString OldHint=Link->ManifestRelative;Link->ManifestRelative=TEXT("../escape.json");TestFalse(TEXT("Manifest traversal refused"),Resolve(Link,Source,E));Link->ManifestRelative=OldHint;
 const FGuid OldId=Link->JobId;Link->JobId=FGuid::NewGuid();TestFalse(TEXT("Wrong job identity refused"),Resolve(Link,Source,E));Link->JobId=OldId;
 const FString Missing=P.Source+TEXT(".missing");IFileManager::Get().Move(*Missing,*P.Source);
 TestFalse(TEXT("Missing HIP does not resolve"),Resolve(Link,Source,E));IFileManager::Get().Move(*P.Source,*Missing);
 // Pending plan must recheck destinations at application time.
 FPlan Race;TestTrue(TEXT("Race fixture plan"),Plan(TEXT("fixture"),Folder,Name+TEXT("Race"),Race,E));
 FFileHelper::SaveStringToFile(TEXT("owned by other writer"),*Race.Source);TestFalse(TEXT("Recheck refuses occupied path"),Create(TEXT("fixture"),Race.Token,Asset,Receipt,E));FString Preserved;FFileHelper::LoadFileToString(Preserved,*Race.Source);TestEqual(TEXT("Other writer file untouched"),Preserved,FString(TEXT("owned by other writer")));IFileManager::Get().Delete(*Race.Source);
 FPlan Cancel;TestTrue(TEXT("Cancellable plan"),Plan(TEXT("fixture"),Folder,Name+TEXT("Cancel"),Cancel,E));Discard(TEXT("other"),Cancel.Token);TestTrue(TEXT("Wrong-owner discard retained plan"),Cancel.Token.Len()>0);Discard(TEXT("fixture"),Cancel.Token);TestFalse(TEXT("Cancelled token refused"),Create(TEXT("fixture"),Cancel.Token,Asset,Receipt,E));
 TArray<VFXForgeSourceArt::FJob> DesignerJobs;TestTrue(TEXT("Designer scan coexists with Houdini manifest"),VFXForgeSourceArt::ScanJobs(FPaths::ProjectDir(),TEXT("SourceArt"),DesignerJobs,E));
 auto Actions=FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get().GetAssetTypeActionsForClass(UForgeHoudiniSource::StaticClass()).Pin();TestTrue(TEXT("Houdini asset action registered"),Actions.IsValid());
 auto* Menu=UToolMenus::Get()->RegisterMenu(TEXT("VFXForge.HoudiniSourceFixture"));auto& Section=Menu->AddSection(TEXT("Applications"));AddCreateMenu(Section,Folder);TestNotNull(TEXT("Houdini folder action exists"),Section.FindEntry(TEXT("ForgeCreateHoudiniSource")));
 if(Actions.IsValid()){auto& Context=Menu->AddSection(TEXT("AssetActions"));Actions->GetActions({Link},Context);TestNotNull(TEXT("Open in Houdini action"),Context.FindEntry(TEXT("ForgeHipOpen")));TestNotNull(TEXT("Copy source path action"),Context.FindEntry(TEXT("ForgeHipPath")));TestNotNull(TEXT("Show source folder action"),Context.FindEntry(TEXT("ForgeHipFolder")));}
 auto* Subsystem=GEditor->GetEditorSubsystem<UVFXForgeSubsystem>();auto Input=MakeShared<FJsonObject>();Input->SetStringField(TEXT("action"),TEXT("inspect"));Input->SetStringField(TEXT("asset_path"),Link->GetPathName());TSharedPtr<FJsonObject> Result;
 TestFalse(TEXT("Registered tool retains Knowledge gate"),Subsystem->GetToolRegistry().ExecuteTool(TEXT("VFXAssets"),TEXT("houdini_source_job"),Input,Result));
 FVFXForgeToolRegistry Registry;FVFXForgeVFXAssetsToolset Toolset;Toolset.RegisterTools(Registry);
 Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString&,const FString&,const FString&,TSharedPtr<FJsonObject>&){return true;}));
 Input->SetStringField(TEXT("analysis_id"),TEXT("fixture-reviewed"));
 TestTrue(TEXT("Registered inspect after fixture Knowledge gate"),Registry.ExecuteTool(TEXT("VFXAssets"),TEXT("houdini_source_job"),Input,Result));
 const FString Evidence=FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/08_HoudiniSource");IFileManager::Get().MakeDirectory(*Evidence,true);
 const FString Profile=Evidence/TEXT("23_LaunchFixture.json");FString Executable,Arguments;
 TestFalse(TEXT("Missing toolchain profile refuses launch"),PrepareLaunch(Link,Profile+TEXT(".missing"),Executable,Arguments,E));
 const FString Gui=TEXT("C:/Program Files/Side Effects Software/Houdini 22.0.368/bin/houdinifx.exe");
 if(IFileManager::Get().FileExists(*Gui))
 {
  auto ProfileJson=MakeShared<FJsonObject>();ProfileJson->SetStringField(TEXT("houdini"),Gui);ProfileJson->SetStringField(TEXT("designer"),TEXT("existing-designer-untouched"));FString ProfileText;FJsonSerializer::Serialize(ProfileJson,TJsonWriterFactory<>::Create(&ProfileText));FFileHelper::SaveStringToFile(ProfileText,*Profile);
  TestTrue(TEXT("Prepare actual H22 GUI command without launching"),PrepareLaunch(Link,Profile,Executable,Arguments,E));TestEqual(TEXT("HIP passed as one quoted argument"),Arguments,TEXT("\"")+FPaths::ConvertRelativePathToFull(P.Source)+TEXT("\""));
  FString After;FFileHelper::LoadFileToString(After,*Profile);TestEqual(TEXT("Read-only preparation preserves Designer/profile fields"),After,ProfileText);
  ProfileJson->SetStringField(TEXT("houdini"),TEXT("C:/Program Files/Side Effects Software/Houdini 22.0.368/bin/hython.exe"));FJsonSerializer::Serialize(ProfileJson,TJsonWriterFactory<>::Create(&ProfileText));FFileHelper::SaveStringToFile(ProfileText,*Profile);TestFalse(TEXT("Hython cannot be configured as GUI"),PrepareLaunch(Link,Profile,Executable,Arguments,E));
 }
 auto J=MakeShared<FJsonObject>();J->SetStringField(TEXT("source"),P.Source);J->SetStringField(TEXT("manifest"),P.Manifest);J->SetStringField(TEXT("asset"),Link->GetPathName());FString Text;FJsonSerializer::Serialize(J,TJsonWriterFactory<>::Create(&Text));FFileHelper::SaveStringToFile(Text,*(Evidence/TEXT("05_CreatedFixture.json")));
 auto Window=WindowForTests(Folder);if(TestTrue(TEXT("Native create window"),Window.IsValid()))
 {
  Window->SlatePrepass();FSlateApplication::Get().Tick();TArray<FColor> Pixels;FIntVector Size;
  if(TestTrue(TEXT("Capture native UI"),FSlateApplication::Get().TakeScreenshot(Window.ToSharedRef(),Pixels,Size))){TArray64<uint8> Png;FImageUtils::PNGCompressImageArray(Size.X,Size.Y,Pixels,Png);TestTrue(TEXT("Save UI evidence"),FFileHelper::SaveArrayToFile(Png,*(Evidence/TEXT("06_CreateUI.png"))));}
  FSlateApplication::Get().RequestDestroyWindow(Window.ToSharedRef());
 }
 auto* Data=GEditor->GetEditorSubsystem<UContentBrowserDataSubsystem>();FString DataReport;
 for(auto N:Data->GetAvailableDataSources())DataReport+=TEXT("available: ")+N.ToString()+TEXT("\n");
 for(auto N:Data->GetActiveDataSources())DataReport+=TEXT("active: ")+N.ToString()+TEXT("\n");
 TArray<FAssetData> Registered;FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get().GetAssetsByPackageName(*Link->GetOutermost()->GetName(),Registered);
 TestEqual(TEXT("Saved source visible to Asset Registry"),Registered.Num(),1);DataReport+=TEXT("registry: ")+FString::FromInt(Registered.Num());FFileHelper::SaveStringToFile(DataReport,*(Evidence/TEXT("20_BrowserData.txt")));
 TStringBuilder<512> VirtualFolder;Data->ConvertInternalPathToVirtual(Folder,VirtualFolder);
 FAssetPickerConfig Picker;Picker.Filter.ClassPaths.Add(UForgeHoudiniSource::StaticClass()->GetClassPathName());Picker.Filter.PackagePaths.Add(FName(VirtualFolder.ToString()));Picker.InitialAssetViewType=EAssetViewType::Tile;
 auto Browser=SNew(SWindow).Title(FText::FromString(TEXT("Houdini source · Content Browser"))).ClientSize(FVector2D(520,260)).SupportsMinimize(false).SupportsMaximize(false)
 [SNew(SBox).WidthOverride(520).HeightOverride(260)[FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser")).Get().CreateAssetPicker(Picker)]];
 FSlateApplication::Get().AddWindow(Browser);Browser->SlatePrepass();
 ADD_LATENT_AUTOMATION_COMMAND(FHipBrowserScreenshot(Browser,Evidence/TEXT("11_AssetBrowser.png"),this));
 UToolMenus::Get()->RemoveMenu(TEXT("VFXForge.HoudiniSourceFixture"));return true;
}
#endif
