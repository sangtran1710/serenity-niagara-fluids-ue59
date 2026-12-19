#include "VFXForgeHoudiniSource.h"
#include "ForgeHoudiniSource.h"
#include "VFXForgeMcpSettings.h"
#include "VFXForgeSourceArtJobs.h"
#include "AssetTypeActions_Base.h"
#include "AssetToolsModule.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateStyleRegistry.h"
#include "Brushes/SlateImageBrush.h"
#include "Interfaces/IPluginManager.h"
#include "ToolMenuSection.h"
#include "ToolMenus.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SWindow.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/MessageDialog.h"
#include "Serialization/JsonSerializer.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformApplicationMisc.h"
#include "VFXForgeReviewStyle.h"

namespace VFXForgeHoudiniSource
{
static TSharedPtr<IAssetTypeActions> Actions;
static TSharedPtr<FSlateStyleSet> Style;
static TArray<TWeakPtr<SWindow>> Windows;
static void ShowError(const VFXForgeSourceArt::FFailure& E){FMessageDialog::Open(EAppMsgType::Ok,FText::FromString(E.Code+TEXT(": ")+E.Detail));}
struct FCreateState
{
 FString Scope=TEXT("houdini-create-ui-")+FGuid::NewGuid().ToString(),Name,Status=TEXT("Blank H22 scene · 24 FPS · frames 1–120 · meters / Y up");
 FPlan Pending;bool Ready=false;
 void Invalidate(){Discard(Scope,Pending.Token);Ready=false;Status=TEXT("Preview paths before creating.");}
 ~FCreateState(){Discard(Scope,Pending.Token);}
};
static TSharedPtr<SWindow> HumanCreate(const FString& Folder)
{
 Windows.RemoveAll([](const auto& W){return !W.IsValid();});if(Windows.Num()>=8)return nullptr;
 auto State=MakeShared<FCreateState>();auto Window=SNew(SWindow).Title(FText::FromString(TEXT("Create Houdini Source"))).ClientSize(FVector2D(550,340)).SupportsMinimize(false).SupportsMaximize(false);TWeakPtr<SWindow> Weak=Window;
 Window->SetContent(SNew(SBorder).Padding(16)[SNew(SVerticalBox)
  +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,10)[SNew(STextBlock).Font(VFXForgeReviewStyle::Font(14,true)).Text(FText::FromString(TEXT("Houdini source")))]
  +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,6)[SNew(STextBlock).Text(FText::FromString(Folder)).AutoWrapText(true)]
  +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)[SNew(SEditableTextBox).HintText(FText::FromString(TEXT("Source name, e.g. LandingSparks"))).OnTextChanged_Lambda([State](const FText& T){State->Name=T.ToString();State->Invalidate();})]
  +SVerticalBox::Slot().FillHeight(1).Padding(0,0,0,12)[SNew(SScrollBox)+SScrollBox::Slot()[SNew(STextBlock).AutoWrapText(true).Text_Lambda([State]{return FText::FromString(State->Status);})]]
  +SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
   +SHorizontalBox::Slot().FillWidth(1).Padding(0,0,6,0)[SNew(SButton).ButtonStyle(&VFXForgeReviewStyle::Button()).HAlign(HAlign_Center).Text(FText::FromString(TEXT("Preview"))).OnClicked_Lambda([State,Folder]
   {
    State->Invalidate();VFXForgeSourceArt::FFailure E;if(!Plan(State->Scope,Folder,State->Name,State->Pending,E)){State->Status=E.Code+TEXT(": ")+E.Detail;return FReply::Handled();}
    State->Ready=true;State->Status=TEXT("HIP: ")+State->Pending.Source+TEXT("\n\nLink: ")+State->Pending.Package+TEXT("\nManifest: ")+State->Pending.Manifest+TEXT("\n\nBlank H22 Commercial template · 24 FPS · 1–120\nNo overwrite. Houdini will not open automatically.");
    for(const auto& W:VFXForgeSourceArt::AutoReimportWarnings(FPaths::GetPath(State->Pending.Source)))State->Status+=TEXT("\n")+W;return FReply::Handled();
   })]
   +SHorizontalBox::Slot().FillWidth(1)[SNew(SButton).ButtonStyle(&VFXForgeReviewStyle::Button(true)).HAlign(HAlign_Center).Text(FText::FromString(TEXT("Create Source"))).IsEnabled_Lambda([State]{return State->Ready;}).OnClicked_Lambda([State,Weak]
   {
    FString Asset,Receipt;VFXForgeSourceArt::FFailure E;State->Ready=false;if(!Create(State->Scope,State->Pending.Token,Asset,Receipt,E)){State->Status=E.Code+TEXT(": ")+E.Detail;return FReply::Handled();}
    if(auto W=Weak.Pin())W->RequestDestroyWindow();return FReply::Handled();
   })]]]);
 FSlateApplication::Get().AddWindow(Window);Windows.Add(Window);return Window;
}
static void Open(UForgeHoudiniSource* Link)
{
 FString Source;VFXForgeSourceArt::FFailure E;if(!Resolve(Link,Source,E)){ShowError(E);return;}
 const FString Profile=GetDefault<UVFXForgeMcpSettings>()->SourceArtToolchainProfile;FString Executable,Arguments;
 if(!PrepareLaunch(Link,FPaths::IsRelative(Profile)?FPaths::ProjectDir()/Profile:Profile,Executable,Arguments,E)){ShowError(E);return;}
 static TMap<FString,double> LastOpen;const double Now=FPlatformTime::Seconds();if(Now-LastOpen.FindRef(Source)<3)return;
 auto Handle=FPlatformProcess::CreateProc(*Executable,*Arguments,true,false,false,nullptr,0,nullptr,nullptr);
 if(!Handle.IsValid()){ShowError({TEXT("HOUDINI_LAUNCH_FAILED"),Source});return;}FPlatformProcess::CloseProc(Handle);LastOpen.Add(Source,Now);
}
class FActions final:public FAssetTypeActions_Base
{
public:
 FText GetName() const override{return FText::FromString(TEXT("Houdini Source"));}
 FColor GetTypeColor() const override{return FColor(255,152,64);}
 UClass* GetSupportedClass() const override{return UForgeHoudiniSource::StaticClass();}
 uint32 GetCategories() override{return EAssetTypeCategories::Misc;}
 const FSlateBrush* GetIconBrush(const FAssetData&,const FName) const override{return Style?Style->GetBrush(TEXT("ClassIcon.ForgeHoudiniSource")):nullptr;}
 const FSlateBrush* GetThumbnailBrush(const FAssetData&,const FName) const override{return Style?Style->GetBrush(TEXT("ClassThumbnail.ForgeHoudiniSource")):nullptr;}
 void OpenAssetEditor(const TArray<UObject*>& Objects,TSharedPtr<IToolkitHost>) override{if(Objects.Num()==1)Open(Cast<UForgeHoudiniSource>(Objects[0]));}
 void GetActions(const TArray<UObject*>& Objects,FToolMenuSection& Section) override
 {
  if(Objects.Num()!=1)return;TWeakObjectPtr<UForgeHoudiniSource> Link(Cast<UForgeHoudiniSource>(Objects[0]));if(!Link.IsValid())return;
  Section.AddMenuEntry(TEXT("ForgeHipOpen"),FText::FromString(TEXT("Open in Houdini")),FText::FromString(TEXT("Launch the configured H22 GUI with this HIP; does not control an existing scene.")),FSlateIcon(),FUIAction(FExecuteAction::CreateLambda([Link]{if(Link.IsValid())Open(Link.Get());})));
  for(bool Folder:{false,true})Section.AddMenuEntry(Folder?TEXT("ForgeHipFolder"):TEXT("ForgeHipPath"),FText::FromString(Folder?TEXT("Show Source Folder"):TEXT("Copy Source Path")),FText(),FSlateIcon(),FUIAction(FExecuteAction::CreateLambda([Link,Folder]{FString Source;VFXForgeSourceArt::FFailure E;if(!Resolve(Link.Get(),Source,E)){ShowError(E);return;}if(Folder)FPlatformProcess::ExploreFolder(*FPaths::GetPath(Source));else FPlatformApplicationMisc::ClipboardCopy(*Source);})));
 }
};
void RegisterActions()
{
 if(Actions)return;auto Plugin=IPluginManager::Get().FindPlugin(TEXT("VFXForge"));if(!Plugin)return;
 Style=MakeShared<FSlateStyleSet>(TEXT("VFXForgeHoudiniSourceStyle"));const FString Icon=Plugin->GetBaseDir()/TEXT("Resources/SourceArt/HoudiniSource.svg");
 Style->Set(TEXT("ClassIcon.ForgeHoudiniSource"),new FSlateVectorImageBrush(Icon,FVector2D(16,16)));Style->Set(TEXT("ClassThumbnail.ForgeHoudiniSource"),new FSlateVectorImageBrush(Icon,FVector2D(128,128)));FSlateStyleRegistry::RegisterSlateStyle(*Style);
 Actions=MakeShared<FActions>();FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get().RegisterAssetTypeActions(Actions.ToSharedRef());
}
void UnregisterActions()
{
 for(auto Weak:Windows)if(auto W=Weak.Pin()){W->SetContent(SNullWidget::NullWidget);W->RequestDestroyWindow();}Windows.Reset();
 if(auto* Module=FModuleManager::GetModulePtr<FAssetToolsModule>(TEXT("AssetTools"));Module&&Actions)Module->Get().UnregisterAssetTypeActions(Actions.ToSharedRef());Actions.Reset();
 if(Style){FSlateStyleRegistry::UnRegisterSlateStyle(*Style);Style.Reset();}
}
void AddCreateMenu(FToolMenuSection& Section,const FString& Folder)
{
 Section.AddMenuEntry(TEXT("ForgeCreateHoudiniSource"),FText::FromString(TEXT("Houdini")),FText::FromString(TEXT("Create an editable HIP and source shortcut. Preview paths first.")),Style?FSlateIcon(Style->GetStyleSetName(),TEXT("ClassIcon.ForgeHoudiniSource")):FSlateIcon(),FUIAction(FExecuteAction::CreateLambda([Folder]{HumanCreate(Folder);})));
}
#if WITH_DEV_AUTOMATION_TESTS
TSharedPtr<SWindow> WindowForTests(const FString& Folder){return HumanCreate(Folder);}
#endif
}
