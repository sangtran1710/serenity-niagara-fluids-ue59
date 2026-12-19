#include "VFXForgeSourceArtUI.h"
#include "VFXForgeSourceArtJobs.h"
#include "VFXForgeSourceArtDesigner.h"
#include "VFXForgeHoudiniSource.h"
#include "ForgeSourceLink.h"
#include "VFXForgeMcpSettings.h"
#include "AssetTypeActions_Base.h"
#include "AssetToolsModule.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "ToolMenuSection.h"
#include "ToolMenus.h"
#include "ContentBrowserMenuContexts.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SWindow.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Layout/SGridPanel.h"
#include "Widgets/Layout/SBorder.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateStyleRegistry.h"
#include "Brushes/SlateImageBrush.h"
#include "Interfaces/IPluginManager.h"
#include "DesktopPlatformModule.h"
#include "IDesktopPlatform.h"
#include "HAL/PlatformApplicationMisc.h"
#include "HAL/PlatformProcess.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/MessageDialog.h"
#include "Containers/Ticker.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"

namespace VFXForgeSourceArt
{
static TSharedPtr<IAssetTypeActions> SourceActions;
static TSharedPtr<FSlateStyleSet> SourceStyle;
static FDelegateHandle SourceRemovedHandle;
static TArray<FTSTicker::FDelegateHandle> ExportPollers;
static int SourceMenuOwner;
static FDelegateHandle SourceMenuStartup;
static TArray<TWeakPtr<SWindow>> CreateWindows;
static void Notice(const FString& Message)
{
 FNotificationInfo Info(FText::FromString(Message));Info.ExpireDuration=8;FSlateNotificationManager::Get().AddNotification(Info);
}
static void FailureNotice(const FFailure& Error){Notice(Error.Code+TEXT(": ")+Error.Detail);}
struct FCreateWindowState
{
 FString Scope=TEXT("source-art-create-ui-")+FGuid::NewGuid().ToString(),Name,Preview=TEXT("Preview the source, manifest and shortcut paths before creating. No files have been created.");
 TArray<TSharedPtr<FString>> Formats{MakeShared<FString>(TEXT("Grayscale · single mask (G8)")),MakeShared<FString>(TEXT("RGBA · four mask channels"))};
 TArray<TSharedPtr<int32>> Sizes{MakeShared<int32>(16),MakeShared<int32>(32),MakeShared<int32>(64),MakeShared<int32>(128),MakeShared<int32>(256),MakeShared<int32>(512),MakeShared<int32>(1024),MakeShared<int32>(2048),MakeShared<int32>(4096),MakeShared<int32>(8192)};
 int32 Size=256;bool RGBA=false,Ready=false;FCreatePlan Plan;FString Status=TEXT("1. Enter job details");TWeakPtr<SEditableTextBox> NameField;
 void Invalidate(){DiscardCreatePlan(Scope,Plan.Token);Ready=false;if(auto Field=NameField.Pin())Field->SetError(FText::GetEmpty());Status=TEXT("Preview required before creating");Preview=TEXT("Inputs changed. Preview again before creating.");}
 ~FCreateWindowState(){DiscardCreatePlan(Scope,Plan.Token);}
};
static void PreviewCreate(const TSharedPtr<FCreateWindowState>& State,const FString& Folder)
{
 State->Invalidate();FFailure Error;
 if(!PlanCreate(State->Scope,Folder,State->Name,State->RGBA?TEXT("rgba8"):TEXT("grayscale8"),State->Size,false,true,State->Plan,Error)){if(auto Field=State->NameField.Pin())Field->SetError(FText::FromString(Error.Detail));State->Status=TEXT("Check job details");State->Preview=Error.Code+TEXT(": ")+Error.Detail;return;}
 State->Ready=true;State->Status=TEXT("2. Review paths, then Create Source");State->Preview=TEXT("Source: ")+FPaths::GetPath(State->Plan.ManifestRelative)/(State->Plan.Name+TEXT(".sbs"))+TEXT("\nManifest: ")+State->Plan.ManifestRelative+TEXT("\nShortcut: ")+State->Plan.ShortcutPackage+TEXT("\nGenerated data: ")+State->Plan.WorkRelative+TEXT("\n\nNo overwrite. Designer will not be opened.");
 const auto Warnings=AutoReimportWarnings(FPaths::GetPath(FPaths::ProjectDir()/State->Plan.ManifestRelative));for(const auto& Warning:Warnings)State->Preview+=TEXT("\n")+Warning;
 if(!Warnings.IsEmpty())State->Status=TEXT("2. Review paths and Auto Reimport warnings below");
}
static void HumanCreate(const FString& Folder,const FString& TestState=FString())
{
 CreateWindows.RemoveAll([](const TWeakPtr<SWindow>& Window){return !Window.IsValid();});
 if(CreateWindows.Num()>=8){Notice(TEXT("Close an existing source creation window first (limit8)"));return;}
 auto State=MakeShared<FCreateWindowState>();auto Window=SNew(SWindow).Title(FText::FromString(TEXT("Create Substance Designer Source"))).ClientSize(FVector2D(640,390)).SupportsMinimize(false).SupportsMaximize(false);
 if(!TestState.IsEmpty())State->Name=TestState==TEXT("error")?TEXT("Invalid/Name"):TEXT("UI_Preview_")+FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8);
 TWeakPtr<SWindow> WeakWindow=Window;
 TSharedPtr<SEditableTextBox> NameField;
 Window->SetContent(SNew(SVerticalBox)
  +SVerticalBox::Slot().AutoHeight().Padding(16,12,16,4)[SNew(STextBlock).Font(FAppStyle::GetFontStyle(TEXT("NormalFontBold"))).Text(FText::FromString(TEXT("Substance Designer source")))]
  +SVerticalBox::Slot().AutoHeight().Padding(16,0,16,10)[SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(TEXT("Create an editable SBS and source shortcut. Export and import are separate steps.")))]
  +SVerticalBox::Slot().AutoHeight().Padding(16,0,16,8)[SNew(SGridPanel).FillColumn(1,1.f)
   +SGridPanel::Slot(0,0).VAlign(VAlign_Center).Padding(0,4,16,4)[SNew(STextBlock).Text(FText::FromString(TEXT("Asset folder")))]
   +SGridPanel::Slot(1,0).Padding(0,4)[SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(Folder)).ToolTipText(FText::FromString(Folder))]
   +SGridPanel::Slot(0,1).VAlign(VAlign_Center).Padding(0,4,16,4)[SNew(STextBlock).Text(FText::FromString(TEXT("Job name")))]
   +SGridPanel::Slot(1,1).Padding(0,4)[SAssignNew(NameField,SEditableTextBox).Text(FText::FromString(State->Name)).HintText(FText::FromString(TEXT("e.g. SparkMask"))).ToolTipText(FText::FromString(TEXT("Letters, digits and underscores. Existing files and assets are never overwritten."))).OnTextChanged_Lambda([State](const FText& Value){State->Name=Value.ToString();State->Invalidate();})]
   +SGridPanel::Slot(0,2).VAlign(VAlign_Center).Padding(0,4,16,4)[SNew(STextBlock).Text(FText::FromString(TEXT("Output format")))]
   +SGridPanel::Slot(1,2).Padding(0,4)[SNew(SComboBox<TSharedPtr<FString>>).OptionsSource(&State->Formats).InitiallySelectedItem(State->Formats[0]).OnGenerateWidget_Lambda([](TSharedPtr<FString> Value){return SNew(STextBlock).Text(FText::FromString(*Value));}).OnSelectionChanged_Lambda([State](TSharedPtr<FString> Value,ESelectInfo::Type){if(Value){State->RGBA=Value==State->Formats[1];State->Invalidate();}})[SNew(STextBlock).Text_Lambda([State]{return FText::FromString(*State->Formats[State->RGBA?1:0]);})]]
   +SGridPanel::Slot(0,3).VAlign(VAlign_Center).Padding(0,4,16,4)[SNew(STextBlock).Text(FText::FromString(TEXT("Resolution")))]
   +SGridPanel::Slot(1,3).Padding(0,4)[SNew(SComboBox<TSharedPtr<int32>>).OptionsSource(&State->Sizes).InitiallySelectedItem(State->Sizes[4]).OnGenerateWidget_Lambda([](TSharedPtr<int32> Value){return SNew(STextBlock).Text(FText::FromString(FString::Printf(TEXT("%d × %d px"),*Value,*Value)));}).OnSelectionChanged_Lambda([State](TSharedPtr<int32> Value,ESelectInfo::Type){if(Value){State->Size=*Value;State->Invalidate();}})[SNew(STextBlock).Text_Lambda([State]{return FText::FromString(FString::Printf(TEXT("%d × %d px"),State->Size,State->Size));})]]
  ]
  +SVerticalBox::Slot().AutoHeight().Padding(16,0,16,10)[SNew(STextBlock).Text(FText::FromString(TEXT("Linear masks · Effects texture group · Mipmaps enabled")))]
  +SVerticalBox::Slot().AutoHeight().Padding(16,0,16,6)[SNew(STextBlock).Font(FAppStyle::GetFontStyle(TEXT("NormalFontBold"))).AutoWrapText(true).Text_Lambda([State]{return FText::FromString(State->Status);})]
  +SVerticalBox::Slot().FillHeight(1).Padding(16,0,16,10)[SNew(SBorder).BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder"))).Padding(10)[SNew(SScrollBox)+SScrollBox::Slot()[SNew(STextBlock).AutoWrapText(true).Text_Lambda([State]{return FText::FromString(State->Preview);})]]]
  +SVerticalBox::Slot().AutoHeight().Padding(16,0,16,12)[SNew(SHorizontalBox)
   +SHorizontalBox::Slot().AutoWidth()[SNew(SButton).Text(FText::FromString(TEXT("Cancel"))).OnClicked_Lambda([WeakWindow]{if(auto Pinned=WeakWindow.Pin())Pinned->RequestDestroyWindow();return FReply::Handled();})]
   +SHorizontalBox::Slot().FillWidth(1)[SNullWidget::NullWidget]
   +SHorizontalBox::Slot().AutoWidth().Padding(8,0)[SNew(SButton).Text(FText::FromString(TEXT("Preview Paths"))).IsEnabled_Lambda([State]{return !State->Name.TrimStartAndEnd().IsEmpty();}).OnClicked_Lambda([State,Folder,WeakWindow]
   {
    PreviewCreate(State,Folder);if(State->Ready)if(auto Pinned=WeakWindow.Pin())Pinned->Resize(FVector2D(640,510));
    return FReply::Handled();
   })]
   +SHorizontalBox::Slot().AutoWidth()[SNew(SButton).ButtonStyle(&FAppStyle::Get().GetWidgetStyle<FButtonStyle>(TEXT("PrimaryButton"))).Text(FText::FromString(TEXT("Create Source"))).ToolTipText(FText::FromString(TEXT("Create only the paths shown in the current preview. Designer will not be opened."))).IsEnabled_Lambda([State]{return State->Ready;}).OnClicked_Lambda([State,WeakWindow]
   {
    FCreateReceipt Receipt;State->Ready=false;
    if(!ApplyCreate(State->Scope,State->Plan.Token,Receipt)){State->Preview=Receipt.Failure.Code+TEXT(": ")+Receipt.Failure.Detail+TEXT("\nStatus: ")+Receipt.Status+TEXT("\nReceipt: ")+Receipt.File;for(const auto& File:Receipt.CreatedFiles)State->Preview+=TEXT("\nCreated: ")+File;return FReply::Handled();}
    Notice(TEXT("Source created: ")+Receipt.ShortcutPath+TEXT("\nReceipt: ")+Receipt.File);if(auto Pinned=WeakWindow.Pin())Pinned->RequestDestroyWindow();return FReply::Handled();
   })]
  ]);
 State->NameField=NameField;
 if(!TestState.IsEmpty()){PreviewCreate(State,Folder);if(State->Ready)Window->Resize(FVector2D(640,510));}
 FSlateApplication::Get().AddWindow(Window);
 CreateWindows.Add(Window);
}
#if WITH_DEV_AUTOMATION_TESTS
TSharedPtr<SWindow> CreateWindowForRenderTest()
{
 if(!FParse::Param(FCommandLine::Get(),TEXT("ForgeSourceArtCreateUIPreview"))||!FParse::Param(FCommandLine::Get(),TEXT("unattended"))||!IFileManager::Get().FileExists(*(FPaths::ProjectDir()/TEXT(".vfxforge-isolated-upgrade"))))return nullptr;
 FString State;FParse::Value(FCommandLine::Get(),TEXT("ForgeSourceArtCreateUIState="),State);if(!State.IsEmpty()&&State!=TEXT("preview")&&State!=TEXT("error"))return nullptr;
 HumanCreate(TEXT("/Game/ForgeSourceArtUI/Acceptance_20261014"),State);return CreateWindows.IsEmpty()?nullptr:CreateWindows.Last().Pin();
}
#endif
static void RegisterSourceMenus()
{
 FToolMenuOwnerScoped Owner(&SourceMenuOwner);
 UToolMenus::Get()->ExtendMenu(TEXT("ContentBrowser.FolderContextMenu"))->AddDynamicSection(TEXT("ForgeSourceCreate"),FNewToolMenuDelegate::CreateLambda([](UToolMenu* Menu)
 {
  const auto* Context=Menu->FindContext<UContentBrowserFolderContext>();
  if(!Context||!Context->bCanBeModified||Context->SelectedPackagePaths.Num()!=1)return;
  const FString Folder=Context->SelectedPackagePaths[0];if(!Folder.StartsWith(TEXT("/Game/")))return;
  Menu->AddSection(TEXT("ForgeSourceArt"),FText::FromString(TEXT("Source Art"))).AddSubMenu(TEXT("ForgeCreateSource"),FText::FromString(TEXT("Create Source")),FText::FromString(TEXT("Preview source and shortcut paths before creating")),FNewToolMenuDelegate::CreateLambda([Folder](UToolMenu* SubMenu)
  {
   SubMenu->AddSection(TEXT("Applications")).AddMenuEntry(TEXT("ForgeCreateDesignerSource"),FText::FromString(TEXT("Substance Designer")),FText::FromString(TEXT("Create an editable SBS and a source shortcut in this folder. Preview paths first; Designer will not open automatically.")),SourceStyle?FSlateIcon(SourceStyle->GetStyleSetName(),TEXT("ClassIcon.ForgeSourceLink")):FSlateIcon(),FUIAction(FExecuteAction::CreateLambda([Folder]{HumanCreate(Folder);})));
   VFXForgeHoudiniSource::AddCreateMenu(SubMenu->FindOrAddSection(TEXT("Applications")),Folder);
  }));
 }));
}
static bool SourceJob(TWeakObjectPtr<UForgeSourceLink> Link,FJob& Job)
{
 FString State;FFailure Error;
 if(!Link.IsValid()||!ResolveLink(Link.Get(),Job,State,Error)){FailureNotice(Error.Code.IsEmpty()?FFailure{TEXT("SOURCE_LINK_MISSING"),TEXT("The selected shortcut is no longer available")}:Error);return false;}
 return true;
}
static bool LocalProfile(FProfile& Profile)
{
 FFailure Error;const FString File=GetDefault<UVFXForgeMcpSettings>()->SourceArtToolchainProfile;
 if(!LoadProfile(FPaths::IsRelative(File)?FPaths::ProjectDir()/File:File,Profile,Error)){FailureNotice(Error);return false;}return true;
}
struct FWarningReviewState
{
 FJob Job;FString Receipt,ReceiptHash,Reason,Reviewer,Message;TArray<FWarningApproval> Candidates;int32 Index=1;bool Normalize=false;
};
static bool LoadWarningReview(FWarningReviewState& State,FFailure& Error)
{
 auto Reject=[&](const TCHAR* Code,const FString& Detail){Error={Code,Detail};return false;};
 FString Runs,File;const FString Expected=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("ForgeSourceArt")/State.Job.Id.ToString(EGuidFormats::DigitsWithHyphensLower)/TEXT("runs"));
 if(!CanonicalPath(Expected,Runs)||!CanonicalPath(State.Receipt,File)||!File.StartsWith(Runs+TEXT("/"),ESearchCase::IgnoreCase))return Reject(TEXT("WARNING_RECEIPT_OUTSIDE_JOB"),State.Receipt);
 FString Text;TSharedPtr<FJsonObject> Json;FString Code,Source,ManifestHash,Current;
 if(!FFileHelper::LoadFileToString(Text,*File)||Text.Len()>8*1024*1024||!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Json)||!Json||!Json->TryGetStringField(TEXT("failure_code"),Code)||Code!=TEXT("CLI_DIAGNOSTIC_REJECTED")||!Json->TryGetStringField(TEXT("source"),Source)||!Source.Equals(State.Job.Source,ESearchCase::IgnoreCase))return Reject(TEXT("WARNING_RECEIPT_INVALID"),TEXT("Choose a diagnostic-rejected receipt for this source"));
 if(!Json->TryGetStringField(TEXT("manifest_sha256"),ManifestHash)||!HashFile(State.Job.Manifest,Current,Error)||Current!=ManifestHash)return Reject(TEXT("WARNING_REVIEW_STALE"),TEXT("Manifest changed since export"));
 FProfile Profile;if(!LocalProfile(Profile))return Reject(TEXT("PROFILE_INVALID"),TEXT("Local toolchain profile required to verify dependencies"));
 FString Project,Library;if(!CanonicalPath(FPaths::ProjectDir(),Project)||!CanonicalPath(Profile.StandardPackages,Library))return Reject(TEXT("WARNING_ROOT_UNAVAILABLE"),TEXT("Project/library missing"));
 const TArray<TSharedPtr<FJsonValue>>* Dependencies=nullptr;TArray<FDependency> Files;bool FoundSource=false;
 if(!Json->TryGetArrayField(TEXT("dependencies"),Dependencies)||Dependencies->IsEmpty()||Dependencies->Num()>256)return Reject(TEXT("WARNING_RECEIPT_INVALID"),TEXT("Dependency snapshot required"));
 for(const auto& Value:*Dependencies)
 {
  if(!Value.IsValid()||Value->Type!=EJson::Object)return Reject(TEXT("WARNING_RECEIPT_INVALID"),TEXT("Malformed dependency"));
  auto Object=Value->AsObject();FDependency Dependency;
  if(!Object->TryGetStringField(TEXT("requested"),Dependency.Requested)||!Object->TryGetStringField(TEXT("canonical"),Dependency.Canonical)||!Object->TryGetStringField(TEXT("sha256"),Dependency.SHA256)||(!Dependency.Canonical.StartsWith(Project+TEXT("/"),ESearchCase::IgnoreCase)&&!Dependency.Canonical.StartsWith(Library+TEXT("/"),ESearchCase::IgnoreCase)))return Reject(TEXT("WARNING_DEPENDENCY_UNSAFE"),TEXT("Dependency outside verified project/library"));
  FoundSource|=Dependency.Requested.Equals(State.Job.Source,ESearchCase::IgnoreCase);Files.Add(Dependency);
 }
 if(!FoundSource||!VerifySnapshot(Files,Error))return Reject(TEXT("WARNING_REVIEW_STALE"),TEXT("Source/dependency changed since export"));
 State.Candidates.Reset();
 for(const TCHAR* Phase:{TEXT("cooker"),TEXT("renderer")})
 {
  const TSharedPtr<FJsonObject>* Object=nullptr;if(!Json->TryGetObjectField(Phase,Object)||!Object||!Object->IsValid())continue;
  FProcessReceipt Process;double Exit=0;
  if(!(*Object)->TryGetNumberField(TEXT("exit_code"),Exit)||Exit!=0||!(*Object)->TryGetStringField(TEXT("stdout"),Process.Stdout)||!(*Object)->TryGetStringField(TEXT("stderr"),Process.Stderr)||!(*Object)->TryGetBoolField(TEXT("timed_out"),Process.TimedOut)||Process.TimedOut)continue;Process.NativeExit=0;
  TArray<FString> Blocks;FFailure Diagnostic;AcceptDiagnostics(Phase,Process,{},Blocks,Diagnostic);
  for(const auto& Block:Blocks)if(Block.Contains(TEXT("[WARNING]"),ESearchCase::IgnoreCase)&&!Block.Contains(TEXT("[ERROR]"),ESearchCase::IgnoreCase)&&Block.Len()<=8192){FWarningApproval Candidate;Candidate.Phase=Phase;Candidate.ExactLine=Block;State.Candidates.Add(Candidate);}
 }
 if(State.Candidates.IsEmpty())return Reject(TEXT("NO_REVIEWABLE_WARNINGS"),TEXT("Errors, failed processes and oversized diagnostics cannot be approved"));
 return HashFile(File,State.ReceiptHash,Error);
}
static void HumanReviewWarnings(TWeakObjectPtr<UForgeSourceLink> Link)
{
 auto State=MakeShared<FWarningReviewState>();if(!SourceJob(Link,State->Job))return;
 auto* Desktop=FDesktopPlatformModule::Get();if(!Desktop){Notice(TEXT("Native file dialog unavailable"));return;}
 const FString Runs=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("ForgeSourceArt")/State->Job.Id.ToString(EGuidFormats::DigitsWithHyphensLower)/TEXT("runs"));TArray<FString> Files;
 if(!Desktop->OpenFileDialog(nullptr,TEXT("Choose a rejected export receipt"),Runs,TEXT(""),TEXT("Export receipts (*.receipt.json)|*.receipt.json"),0,Files)||Files.Num()!=1)return;
 State->Receipt=Files[0];FFailure Error;if(!LoadWarningReview(*State,Error)){FailureNotice(Error);return;}
 CreateWindows.RemoveAll([](const TWeakPtr<SWindow>& Window){return !Window.IsValid();});if(CreateWindows.Num()>=8){Notice(TEXT("Close an existing source-art window first"));return;}
 auto Window=SNew(SWindow).Title(FText::FromString(TEXT("Review an exact export warning"))).ClientSize(FVector2D(760,600));TWeakPtr<SWindow> WeakWindow=Window;
 Window->SetContent(SNew(SVerticalBox)
  +SVerticalBox::Slot().AutoHeight().Padding(10)[SNew(STextBlock).Text(FText::FromString(TEXT("Select one warning. This approval is project-wide, not an art or license certification."))).AutoWrapText(true)]
  +SVerticalBox::Slot().AutoHeight().Padding(10)[SNew(SNumericEntryBox<int32>).MinValue(1).MaxValue(State->Candidates.Num()).Value_Lambda([State]()->TOptional<int32>{return State->Index;}).OnValueChanged_Lambda([State](int32 Value){State->Index=FMath::Clamp(Value,1,State->Candidates.Num());})]
  +SVerticalBox::Slot().FillHeight(1).Padding(10)[SNew(SScrollBox)+SScrollBox::Slot()[SNew(STextBlock).AutoWrapText(true).Text_Lambda([State]
  {
   const auto& Candidate=State->Candidates[State->Index-1];FString Text=TEXT("Source: ")+Candidate.Phase+TEXT("\nRaw diagnostic:\n")+Candidate.ExactLine;
   if(State->Normalize)Text+=TEXT("\n\nExact pattern after named UID normalization:\n")+NormalizeDiagnostic(Candidate.ExactLine,TEXT("native_package_uid_v1"));return FText::FromString(Text);
  })]]
  +SVerticalBox::Slot().AutoHeight().Padding(10)[SNew(SCheckBox).OnCheckStateChanged_Lambda([State](ECheckBoxState Value){State->Normalize=Value==ECheckBoxState::Checked;})[SNew(STextBlock).Text(FText::FromString(TEXT("Normalize native package UID only; parameter/graph text must still match exactly."))).AutoWrapText(true)]]
  +SVerticalBox::Slot().AutoHeight().Padding(10)[SNew(SEditableTextBox).HintText(FText::FromString(TEXT("Reason this specific warning is safe"))).OnTextChanged_Lambda([State](const FText& Value){State->Reason=Value.ToString();})]
  +SVerticalBox::Slot().AutoHeight().Padding(10)[SNew(SEditableTextBox).HintText(FText::FromString(TEXT("Human reviewer name"))).OnTextChanged_Lambda([State](const FText& Value){State->Reviewer=Value.ToString();})]
  +SVerticalBox::Slot().AutoHeight().Padding(10)[SNew(STextBlock).AutoWrapText(true).Text_Lambda([State]{return FText::FromString(State->Message);})]
  +SVerticalBox::Slot().AutoHeight().Padding(10)[SNew(SButton).Text(FText::FromString(TEXT("Approve this exact warning"))).IsEnabled_Lambda([State]{return !State->Reason.TrimStartAndEnd().IsEmpty()&&!State->Reviewer.TrimStartAndEnd().IsEmpty();}).OnClicked_Lambda([State,WeakWindow]
  {
   FWarningReviewState Current;Current.Job=State->Job;Current.Receipt=State->Receipt;FFailure Error;
   const auto Candidate=State->Candidates[State->Index-1];
   if(!LoadWarningReview(Current,Error)||Current.ReceiptHash!=State->ReceiptHash||!Current.Candidates.ContainsByPredicate([&](const FWarningApproval& Item){return Item.Phase==Candidate.Phase&&Item.ExactLine==Candidate.ExactLine;})){State->Message=TEXT("Review is stale. Reopen the receipt; nothing was approved.");return FReply::Handled();}
   auto Rule=Candidate;Rule.Id=FGuid::NewGuid().ToString();Rule.Reason=State->Reason;Rule.Reviewer=State->Reviewer;Rule.ReviewedUtc=FDateTime::UtcNow().ToIso8601();Rule.Normalization=State->Normalize?TEXT("native_package_uid_v1"):TEXT("none");Rule.ExactLine=NormalizeDiagnostic(Candidate.ExactLine,Rule.Normalization);
   FString Config,Backup;if(!AppendReviewedWarning(FPaths::ProjectDir(),Rule,Config,Backup,Error)){State->Message=Error.Code+TEXT(": ")+Error.Detail;return FReply::Handled();}
   Notice(TEXT("Exact warning approved: ")+Rule.Id+TEXT("\nConfig: ")+Config+TEXT("\nBackup: ")+Backup+TEXT("\nExport again explicitly; other warnings remain blocked."));if(auto Pinned=WeakWindow.Pin())Pinned->RequestDestroyWindow();return FReply::Handled();
  })]);
 FSlateApplication::Get().AddWindow(Window);CreateWindows.Add(Window);
}
static void HumanExport(TWeakObjectPtr<UForgeSourceLink> Link)
{
 FProfile Profile;if(!LocalProfile(Profile))return;
 const FString Scope=TEXT("source-art-ui-")+FGuid::NewGuid().ToString();FExportJobStatus Job;FFailure Error;
 if(!Link.IsValid()||!StartExportJob(Scope,Link.Get(),Profile,120,Job,Error)){FailureNotice(Error);return;}
 Notice(TEXT("Headless export started: ")+Job.Id);
 ExportPollers.Add(FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Scope,Id=Job.Id](float)
 {
  FExportJobStatus Status;FFailure PollError;
  if(!PollExportJob(Scope,Id,Status,PollError)){FailureNotice(PollError);return false;}
  if(Status.State==TEXT("running"))return true;
  if(Status.State==TEXT("succeeded"))Notice(TEXT("Export validated and published. Receipt: ")+Status.ReceiptFile);
  else
  {
   // Preserve complete raw diagnostic blocks for human inspection. This does
   // not approve them; the allowlist editor is a separate pending UI action.
   FString Detail=Status.Receipt.Failure.Code+TEXT(": ")+Status.Receipt.Failure.Detail;
   for(const auto& Block:Status.Receipt.Rejected)Detail+=TEXT("\n\n")+Block;
   Detail+=TEXT("\nReceipt: ")+Status.ReceiptFile;
   FMessageDialog::Open(EAppMsgType::Ok,FText::FromString(Detail));
  }
  return false;
 }),0.5f));
}
static void HumanImport(TWeakObjectPtr<UForgeSourceLink> Link)
{
 FJob Job;if(!SourceJob(Link,Job))return;
 FProfile Profile;if(!LocalProfile(Profile))return;
 auto* Desktop=FDesktopPlatformModule::Get();if(!Desktop){Notice(TEXT("Native file dialog is unavailable; no import was performed"));return;}
 TArray<FString> Files;const FString Runs=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("ForgeSourceArt")/Job.Id.ToString(EGuidFormats::DigitsWithHyphensLower)/TEXT("runs"));
 if(!Desktop->OpenFileDialog(nullptr,TEXT("Choose a verified source-art export receipt"),Runs,TEXT(""),TEXT("Export receipts (*.receipt.json)|*.receipt.json"),0,Files)||Files.Num()!=1)return;
 const FString Scope=TEXT("source-art-ui-")+FGuid::NewGuid().ToString();FImportPlan Plan;FFailure Error;
 if(!PreviewImport(Scope,Link.Get(),Files[0],Profile,Plan,Error)){FailureNotice(Error);return;}
 FString Diff=TEXT("Target: ")+Plan.TargetPath+TEXT("\nImage SHA256: ")+Plan.ImageHash+TEXT("\n\n");
 for(const auto& Item:Plan.Diff)Diff+=Item+TEXT("\n");
 for(const auto& Warning:Plan.RenderWarnings)Diff+=TEXT("\nRender warning: ")+Warning+TEXT("\n");
 Diff+=Plan.NeedsWrite?TEXT("\nApply this diff? Existing assets are backed up before update. Source or target changes invalidate approval."):TEXT("\nNo asset write is needed.");
 if(!Plan.NeedsWrite){FMessageDialog::Open(EAppMsgType::Ok,FText::FromString(Diff));return;}
 if(FMessageDialog::Open(EAppMsgType::YesNo,FText::FromString(Diff))!=EAppReturnType::Yes)return;
 FImportReceipt Receipt;
 if(!ApproveImport(Scope,Plan.Token,Error)){FailureNotice(Error);return;}
 if(!ApplyImport(Scope,Plan.Token,Profile,Receipt))
 {
  FMessageDialog::Open(EAppMsgType::Ok,FText::FromString(Receipt.Failure.Code+TEXT(": ")+Receipt.Failure.Detail+TEXT("\nMemory restored: ")+(Receipt.MemoryRestored?TEXT("yes"):TEXT("not verified"))+TEXT("\nDisk restored: ")+(Receipt.DiskRestored?TEXT("yes"):TEXT("not verified"))+TEXT("\nReceipt: ")+Receipt.ReceiptFile+TEXT("\nBackup: ")+Receipt.BackupFile));return;
 }
 Notice(Receipt.Status+TEXT(": ")+Receipt.AssetPath+TEXT("\nReceipt: ")+Receipt.ReceiptFile);
}
class FSourceLinkActions final:public FAssetTypeActions_Base
{
public:
 FText GetName() const override{return FText::FromString(TEXT("Substance Designer Source"));}
 FColor GetTypeColor() const override{return FColor(70,170,90);}
 UClass* GetSupportedClass() const override{return UForgeSourceLink::StaticClass();}
 uint32 GetCategories() override{return EAssetTypeCategories::Misc;}
 const FSlateBrush* GetIconBrush(const FAssetData&,const FName) const override{return SourceStyle?SourceStyle->GetBrush(TEXT("ClassIcon.ForgeSourceLink")):nullptr;}
 const FSlateBrush* GetThumbnailBrush(const FAssetData&,const FName) const override{return SourceStyle?SourceStyle->GetBrush(TEXT("ClassThumbnail.ForgeSourceLink")):nullptr;}
 void OpenAssetEditor(const TArray<UObject*>& Objects,TSharedPtr<IToolkitHost> Host) override
 {
  if(Objects.Num()!=1)return;FJob Job;if(SourceJob(Cast<UForgeSourceLink>(Objects[0]),Job))HumanOpenDesigner(Job.Source);
 }
 void GetActions(const TArray<UObject*>& Objects,FToolMenuSection& Section) override
 {
  if(Objects.Num()!=1)return;TWeakObjectPtr<UForgeSourceLink> Link(Cast<UForgeSourceLink>(Objects[0]));if(!Link.IsValid())return;
  auto Add=[&](const TCHAR* Id,const TCHAR* Label,const TCHAR* Help,FExecuteAction Action){Section.AddMenuEntry(Id,FText::FromString(Label),FText::FromString(Help),FSlateIcon(),FUIAction(Action));};
  Add(TEXT("ForgeSourceOpen"),TEXT("Open in Designer"),TEXT("Human-only launch with process/repeat-open safeguards; no bridge or mailbox"),FExecuteAction::CreateLambda([Link]{FJob Job;if(SourceJob(Link,Job))HumanOpenDesigner(Job.Source);}));
  Add(TEXT("ForgeSourceShowFolder"),TEXT("Show Source Folder"),TEXT("Resolve the source by Job ID; no file is moved"),FExecuteAction::CreateLambda([Link]{FJob Job;if(SourceJob(Link,Job))FPlatformProcess::ExploreFolder(*FPaths::GetPath(Job.Source));}));
  Add(TEXT("ForgeSourceCopyPath"),TEXT("Copy Source Path"),TEXT("Copy the resolved SBS path without launching Designer"),FExecuteAction::CreateLambda([Link]{FJob Job;if(SourceJob(Link,Job))FPlatformApplicationMisc::ClipboardCopy(*Job.Source);}));
  Add(TEXT("ForgeSourceStatus"),TEXT("Inspect Source Status"),TEXT("Read-only source/export/texture comparison; no import plan or asset write"),FExecuteAction::CreateLambda([Link]
  {
   FProfile Profile;if(!LocalProfile(Profile))return;FJobStateReport Report;FFailure Error;
   if(!InspectJobState(Link.Get(),&Profile,Report,Error)){FailureNotice(Error);return;}
   FString Text=FString::Join(Report.States,TEXT("\n"))+TEXT("\nTarget: ")+Report.TargetPath+TEXT("\nReceipt: ")+Report.ReceiptFile;
   for(const auto& Limit:Report.Limitations)Text+=TEXT("\nLimitation: ")+Limit;FMessageDialog::Open(EAppMsgType::Ok,FText::FromString(Text));
  }));
  Add(TEXT("ForgeSourceRelocationPreview"),TEXT("Preview Source Relocation"),TEXT("Read-only file/dependency map next to this shortcut; does not move source or approve a move"),FExecuteAction::CreateLambda([Link]
  {
   FProfile Profile;if(!LocalProfile(Profile))return;FRelocationPreview Preview;FFailure Error;
   if(!PreviewSourceRelocation(Link.Get(),Profile,Preview,Error)){FailureNotice(Error);return;}
   FString Text=TEXT("Preview only — no files moved.\nFrom: ")+Preview.SourceFolder+TEXT("\nTo: ")+Preview.TargetFolder;
   for(int32 I=0;I<Preview.Files.Num();++I)Text+=TEXT("\n\n")+Preview.Files[I].Canonical+TEXT("\n -> ")+Preview.TargetFiles[I]+TEXT("\nSHA256: ")+Preview.Files[I].SHA256;
   for(const auto& Warning:Preview.Warnings)Text+=TEXT("\n\nWarning: ")+Warning;FMessageDialog::Open(EAppMsgType::Ok,FText::FromString(Text));
  }));
  Add(TEXT("ForgeSourceRelocate"),TEXT("Move Source Next to Shortcut..."),TEXT("Human preview/approval, checkpoint and explicit recovery receipt; never automatic on asset move"),FExecuteAction::CreateLambda([Link]
  {
   FProfile Profile;if(!LocalProfile(Profile))return;FRelocationPlan Plan;FFailure Error;const FString Scope=TEXT("relocation-ui-")+FGuid::NewGuid().ToString();
   if(!PlanSourceRelocation(Scope,Link.Get(),Profile,Plan,Error)){FailureNotice(Error);return;}
   FString Text=TEXT("From: ")+Plan.Preview.SourceFolder+TEXT("\nTo: ")+Plan.Preview.TargetFolder;
   for(int32 I=0;I<Plan.Preview.Files.Num();++I)Text+=TEXT("\n\n")+Plan.Preview.Files[I].Canonical+TEXT("\n -> ")+Plan.Preview.TargetFiles[I]+TEXT("\nSHA256: ")+Plan.Preview.Files[I].SHA256;
   for(const auto& Warning:Plan.Preview.Warnings)Text+=TEXT("\n\nWarning: ")+Warning;
   Text+=TEXT("\n\nConfirm: the source is saved and CLOSED in Designer, and any undeclared external consumers have been reviewed. Move these exact files with checkpoint backups? No overwrite; no crash atomicity. Export again afterward. Choose No if unsure.");
   if(FMessageDialog::Open(EAppMsgType::YesNo,FText::FromString(Text))!=EAppReturnType::Yes){DiscardSourceRelocation(Scope,Plan.Token);return;}
   FRelocationReceipt Receipt;if(!ApproveSourceRelocation(Scope,Plan.Token,true,Error)){DiscardSourceRelocation(Scope,Plan.Token);FailureNotice(Error);return;}
   if(!ApplySourceRelocation(Scope,Plan.Token,Receipt)){FMessageDialog::Open(EAppMsgType::Ok,FText::FromString(Receipt.Failure.Code+TEXT(": ")+Receipt.Failure.Detail+TEXT("\nStatus: ")+Receipt.Status+TEXT("\nRecovery verified: ")+(Receipt.RecoveryVerified?TEXT("yes"):TEXT("not verified"))+TEXT("\nReceipt: ")+Receipt.File+TEXT("\nBackup: ")+Receipt.BackupFolder));return;}
   Notice(TEXT("Source relocated by Job ID. Export again explicitly.\nReceipt: ")+Receipt.File);
  }));
  Add(TEXT("ForgeSourceExport"),TEXT("Export Headless"),TEXT("Run the same validated export service used by MCP"),FExecuteAction::CreateLambda([Link]{HumanExport(Link);}));
  Add(TEXT("ForgeSourceReviewWarnings"),TEXT("Review Export Warnings"),TEXT("Human-only exact project allowlist approval; errors cannot be approved"),FExecuteAction::CreateLambda([Link]{HumanReviewWarnings(Link);}));
  Add(TEXT("ForgeSourceImport"),TEXT("Import/Update Outputs"),TEXT("Choose receipt, review diff, approve, backup, then apply using the shared service"),FExecuteAction::CreateLambda([Link]{HumanImport(Link);}));
 }
};
void RegisterSourceArtActions()
{
 VFXForgeHoudiniSource::RegisterActions();
 if(SourceActions)return;
 if(auto Plugin=IPluginManager::Get().FindPlugin(TEXT("VFXForge")))
 {
  const FString Icon=Plugin->GetBaseDir()/TEXT("Resources/SourceArt/DesignerSource.svg");SourceStyle=MakeShared<FSlateStyleSet>(TEXT("VFXForgeSourceArtStyle"));
  SourceStyle->Set(TEXT("ClassIcon.ForgeSourceLink"),new FSlateVectorImageBrush(Icon,FVector2D(16,16)));
  SourceStyle->Set(TEXT("ClassThumbnail.ForgeSourceLink"),new FSlateVectorImageBrush(Icon,FVector2D(128,128)));FSlateStyleRegistry::RegisterSlateStyle(*SourceStyle);
 }
 SourceActions=MakeShared<FSourceLinkActions>();FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get().RegisterAssetTypeActions(SourceActions.ToSharedRef());
 SourceRemovedHandle=FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get().OnAssetRemoved().AddLambda([](const FAssetData& Asset)
 {
  if(Asset.AssetClassPath!=UForgeSourceLink::StaticClass()->GetClassPathName())return;
  FString Id;FGuid JobId;if(!Asset.GetTagValue(TEXT("ForgeSource.JobId"),Id)||!FGuid::Parse(Id,JobId))return;
  TArray<FJob> Jobs;FFailure Error;TArray<FString> Sources;
  if(ScanJobs(FPaths::ProjectDir(),GetDefault<UVFXForgeMcpSettings>()->SourceArtRoot,Jobs,Error))for(const auto& Job:Jobs)if(Job.Id==JobId)Sources.Add(Job.Source);
  const FString Location=Sources.IsEmpty()?TEXT("Source location could not be resolved; search manifests for Job ID ")+Id:FString::Join(Sources,TEXT("\n"));
  Notice(TEXT("Source shortcut removed from the registry. Forge did not delete SBS/manifest files.\n")+Location);
 });
 SourceMenuStartup=UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateStatic(&RegisterSourceMenus));
}
void UnregisterSourceArtActions()
{
 VFXForgeHoudiniSource::UnregisterActions();
 if(auto* Registry=FModuleManager::GetModulePtr<FAssetRegistryModule>(TEXT("AssetRegistry")))Registry->Get().OnAssetRemoved().Remove(SourceRemovedHandle);SourceRemovedHandle.Reset();
 UToolMenus::UnRegisterStartupCallback(SourceMenuStartup);SourceMenuStartup.Reset();UToolMenus::UnregisterOwner(&SourceMenuOwner);
 for(auto WeakWindow:CreateWindows)if(auto Window=WeakWindow.Pin()){Window->SetContent(SNullWidget::NullWidget);Window->RequestDestroyWindow();}CreateWindows.Reset();
 ResetDesignerOpenRecords();
 for(auto Handle:ExportPollers)FTSTicker::GetCoreTicker().RemoveTicker(Handle);ExportPollers.Reset();
 if(auto* Module=FModuleManager::GetModulePtr<FAssetToolsModule>(TEXT("AssetTools"));Module&&SourceActions)Module->Get().UnregisterAssetTypeActions(SourceActions.ToSharedRef());SourceActions.Reset();
 if(SourceStyle){FSlateStyleRegistry::UnRegisterSlateStyle(*SourceStyle);SourceStyle.Reset();}
}
}
