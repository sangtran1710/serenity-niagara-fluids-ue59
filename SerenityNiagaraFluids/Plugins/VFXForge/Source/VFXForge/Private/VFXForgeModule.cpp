#include "VFXForgeModule.h"
#include "VFXForgeCacheCleanup.h"
#include "VFXForgeEditorRestart.h"
#include "VFXForgeFrameReview.h"
#include "SVFXForgeVfxWorkspace.h"

#include "Editor.h"
#include "IMaterialEditor.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Materials/Material.h"
#include "Materials/MaterialFunction.h"
#include "Framework/Docking/TabManager.h"
#include "Interfaces/IPluginManager.h"
#include "Modules/ModuleManager.h"
#include "Navigator/SVFXForgeNavigatorPanel.h"
#include "Navigator/SVFXForgeNiagaraNavigator.h"
#include "NiagaraEditorStyle.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateStyleRegistry.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/AppStyle.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"
#include "ToolMenus.h"
#include "VFXForgeSubsystem.h"
#include "VFXForgeReviewLabLauncher.h"
#include "VFXForgeNiagaraGpuSimCache.h"
#include "VFXForgeNiagaraSimulationAudit.h"
#include "VFXForgeNiagaraInputGuard.h"
#include "SourceArt/VFXForgeSourceArtJobs.h"
#include "SourceArt/VFXForgeSourceArtUI.h"

#define LOCTEXT_NAMESPACE "FVFXForgeModule"

namespace
{
const FName VFXForgeNavigatorTabName(TEXT("VFXForgeNavigator"));
const FName VFXForgeNiagaraNavigatorTabName(TEXT("VFXForgeNiagaraNavigator"));
const FName VFXForgeFrameReviewTabName(TEXT("VFXForgeFrameReview"));
const FName VFXForgeLocalMaterialTabName(TEXT("VFXForgeLocalMaterialNavigator"));
TSharedPtr<FSlateStyleSet> VFXForgeEditorStyle;

void RegisterVFXForgeEditorStyle()
{
	if (VFXForgeEditorStyle.IsValid())
	{
		return;
	}
	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("VFXForge"));
	if (!Plugin.IsValid())
	{
		return;
	}
	VFXForgeEditorStyle = MakeShared<FSlateStyleSet>(TEXT("VFXForgeEditorStyle"));
	VFXForgeEditorStyle->SetContentRoot(Plugin->GetBaseDir() / TEXT("Resources"));
	VFXForgeEditorStyle->Set(
		TEXT("VFXForge.Navigator"),
		new FSlateImageBrush(
			VFXForgeEditorStyle->RootToContentDir(TEXT("VFXForgeNavigator_64"), TEXT(".png")),
			FVector2D(16.0f, 16.0f)));
	FSlateStyleRegistry::RegisterSlateStyle(*VFXForgeEditorStyle);
}

void UnregisterVFXForgeEditorStyle()
{
	if (VFXForgeEditorStyle.IsValid())
	{
		FSlateStyleRegistry::UnRegisterSlateStyle(*VFXForgeEditorStyle);
		VFXForgeEditorStyle.Reset();
	}
}

FSlateIcon GetMaterialNavigatorIcon()
{
	return VFXForgeEditorStyle.IsValid()
		? FSlateIcon(VFXForgeEditorStyle->GetStyleSetName(), TEXT("VFXForge.Navigator"))
		: FSlateIcon();
}

FSlateIcon GetNiagaraNavigatorIcon()
{
	return FSlateIcon(FNiagaraEditorStyle::Get().GetStyleSetName(), TEXT("ClassIcon.NiagaraSystem"));
}

UVFXForgeSubsystem* GetVFXForgeSubsystem()
{
	return GEditor ? GEditor->GetEditorSubsystem<UVFXForgeSubsystem>() : nullptr;
}

// One shared leading column: Connect uses a checkbox, other rows use an icon.
// Keep the registered actions so menu, toolbar and tests share the same behavior.
TSharedRef<SWidget> MakeForgeMenuRow(const FToolMenuEntry& Action, bool IsConnect)
{
	TSharedRef<SWidget> Leading = IsConnect
		? StaticCastSharedRef<SWidget>(SNew(SCheckBox)
			.IsFocusable(false)
			.Visibility(EVisibility::HitTestInvisible)
			.IsChecked_Lambda([Action] { return Action.GetCheckState(FToolMenuContext()); }))
		: StaticCastSharedRef<SWidget>(SNew(SScaleBox).Stretch(EStretch::ScaleToFit)
			[SNew(SImage).Image(Action.Icon.Get().GetIcon()).ColorAndOpacity(FSlateColor::UseForeground())]);
	return SNew(SBox).MinDesiredWidth(184.0f).MinDesiredHeight(22.0f).Padding(FMargin(4.0f, 0.0f))
	[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[SNew(SBox).WidthOverride(18.0f).HeightOverride(18.0f).HAlign(HAlign_Center).VAlign(VAlign_Center)
				[SNew(SBox).WidthOverride(14.0f).HeightOverride(14.0f)[Leading]]]
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(8.0f, 0.0f, 4.0f, 0.0f)
			[SNew(STextBlock).Text(Action.Label).Font(FAppStyle::GetFontStyle("NormalFont"))]
	];
}

FAutoConsoleCommand StartVFXForgeMcpServerCommand(
	TEXT("VFXForge.StartServer"),
	TEXT("Starts the Forge MCP server using the configured port and path."),
	FConsoleCommandDelegate::CreateLambda([]()
	{
		if (UVFXForgeSubsystem* Subsystem = GetVFXForgeSubsystem())
		{
			Subsystem->StartMcpServer();
		}
	}));

FAutoConsoleCommand StopVFXForgeMcpServerCommand(
	TEXT("VFXForge.StopServer"),
	TEXT("Stops the Forge MCP server."),
	FConsoleCommandDelegate::CreateLambda([]()
	{
		if (UVFXForgeSubsystem* Subsystem = GetVFXForgeSubsystem())
		{
			Subsystem->StopMcpServer();
		}
	}));
}

void FVFXForgeModule::StartupModule()
{
	FGlobalTabmanager::Get()->RegisterNomadTabSpawner(VFXForgeFrameReviewTabName,
		FOnSpawnTab::CreateLambda([](const FSpawnTabArgs&){return SNew(SDockTab).TabRole(ETabRole::NomadTab)[SNew(SVFXForgeVfxWorkspace)];}))
		.SetDisplayName(LOCTEXT("FrameReviewTab", "VFX Review"))
		.SetGroup(WorkspaceMenu::GetMenuStructure().GetToolsCategory());
	VFXForgeSourceArt::RegisterTextureJobTags();
	VFXForgeSourceArt::RegisterSourceArtActions();
	RegisterVFXForgeEditorStyle();
	if (GEditor) AssetOpenedHandle = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OnAssetEditorOpened().AddRaw(this, &FVFXForgeModule::ExtendMaterialAsset);
	FGlobalTabmanager::Get()->RegisterNomadTabSpawner(
		VFXForgeNavigatorTabName,
		FOnSpawnTab::CreateRaw(this, &FVFXForgeModule::SpawnNavigatorTab))
		.SetDisplayName(LOCTEXT("VFXForgeNavigatorTab", "FX Mat Pro"))
		.SetTooltipText(LOCTEXT("VFXForgeNavigatorTabTooltip", "Find and focus graph targets with production findings attached."))
		.SetIcon(GetMaterialNavigatorIcon())
		.SetGroup(WorkspaceMenu::GetMenuStructure().GetToolsCategory())
		.SetMenuType(ETabSpawnerMenuType::Enabled);

	UToolMenus::RegisterStartupCallback(
		FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FVFXForgeModule::RegisterMenus));
	UE_LOG(LogTemp, Log, TEXT("Forge module started."));
	FGlobalTabmanager::Get()->RegisterNomadTabSpawner(VFXForgeNiagaraNavigatorTabName,
		FOnSpawnTab::CreateRaw(this, &FVFXForgeModule::SpawnNiagaraNavigatorTab))
		.SetDisplayName(LOCTEXT("NiagaraNavigatorTab", "FX Nia Pro"))
		.SetTooltipText(LOCTEXT("NiagaraNavigatorTooltip", "Forge: inspect Niagara modules and copy context."))
		.SetIcon(GetNiagaraNavigatorIcon())
		.SetGroup(WorkspaceMenu::GetMenuStructure().GetToolsCategory())
		.SetMenuType(ETabSpawnerMenuType::Enabled);
}

void FVFXForgeModule::ShutdownModule()
{
	if(auto Tab=FGlobalTabmanager::Get()->FindExistingLiveTab(VFXForgeFrameReviewTabName))Tab->RequestCloseTab();
	VFXForgeFrameReview::Shutdown();
	FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(VFXForgeFrameReviewTabName);
	VFXForgeEditorRestart::Shutdown();
    VFXForgeCacheCleanup::Shutdown();
	VFXForgeSourceArt::UnregisterSourceArtActions();
	VFXForgeSourceArt::ShutdownExportJobs();
	VFXForgeSourceArt::UnregisterTextureJobTags();
	VFXForgeReviewLab::Shutdown();
	FVFXForgeNiagaraGpuSimCache::ShutdownJobs();
	VFXForgeNiagaraSimulationAudit::ShutdownJobs();
	VFXForgeNiagaraInputGuard::Shutdown();
	if (GEditor) GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OnAssetEditorOpened().Remove(AssetOpenedHandle);
	for (auto& WeakManager : MaterialTabManagers)
		if (auto Manager = WeakManager.Pin()) Manager->UnregisterTabSpawner(VFXForgeLocalMaterialTabName);
	MaterialTabManagers.Reset();
	FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(VFXForgeNavigatorTabName);
	FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(VFXForgeNiagaraNavigatorTabName);
	UToolMenus::UnRegisterStartupCallback(this);
	UToolMenus::UnregisterOwner(this);
	UnregisterVFXForgeEditorStyle();
	UE_LOG(LogTemp, Log, TEXT("Forge module stopped."));
}

TSharedRef<SDockTab> FVFXForgeModule::SpawnNavigatorTab(const FSpawnTabArgs& Args)
{
	return SNew(SDockTab).TabRole(ETabRole::NomadTab)[ SNew(SVFXForgeNavigatorPanel) ];
}

void FVFXForgeModule::ExtendMaterialAsset(UObject* Asset)
{
	if (!Asset || (!Asset->IsA<UMaterial>() && !Asset->IsA<UMaterialFunction>())) return;
	auto* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	auto* Editor = Subsystem ? Subsystem->FindEditorForAsset(Asset, false) : nullptr;
	if (!Editor || Editor->GetEditorName() != TEXT("MaterialEditor")) return;
	auto Manager = Editor->GetAssociatedTabManager();
	if (!Manager || Manager->HasTabSpawner(VFXForgeLocalMaterialTabName)) return;
	TWeakObjectPtr<UObject> WeakAsset(Asset);
	Manager->RegisterTabSpawner(VFXForgeLocalMaterialTabName, FOnSpawnTab::CreateLambda([WeakAsset](const FSpawnTabArgs&)
	{
		return SNew(SDockTab).TabRole(ETabRole::PanelTab)[ SNew(SVFXForgeNavigatorPanel).ContextAsset(WeakAsset.Get()) ];
	})).SetDisplayName(LOCTEXT("LocalMaterialNavigator", "FX Mat Pro")).SetIcon(GetMaterialNavigatorIcon());
	MaterialTabManagers.Add(Manager);
}

TSharedRef<SDockTab> FVFXForgeModule::SpawnNiagaraNavigatorTab(const FSpawnTabArgs& Args)
{
	return SNew(SDockTab).TabRole(ETabRole::NomadTab)[ SNew(SVFXForgeNiagaraNavigator) ];
}

void FVFXForgeModule::RegisterMenus()
{
	FToolMenuOwnerScoped OwnerScoped(this);
	UToolMenu* ToolsMenu = UToolMenus::Get()->ExtendMenu(TEXT("LevelEditor.MainMenu.Tools"));
	FToolMenuSection& Section = ToolsMenu->FindOrAddSection(TEXT("VFXForge"), LOCTEXT("VFXForgeSection", "Forge"));
	Section.AddMenuEntry(
		TEXT("VFXForgeConnect"),
		LOCTEXT("VFXForgeConnectLabel", "Forge: Connect"),
		LOCTEXT("VFXForgeConnectTooltip", "Starts or stops the local Forge MCP endpoint. A check mark means this Unreal Editor is connected."),
		FSlateIcon(),
		[]()
		{
			FToolUIAction Action;
			Action.ExecuteAction = FToolMenuExecuteAction::CreateLambda([](const FToolMenuContext&)
			{
				if (UVFXForgeSubsystem* Subsystem = GetVFXForgeSubsystem())
				{
					if (Subsystem->IsMcpServerRunning())
					{
						Subsystem->StopMcpServer();
					}
					else
					{
						Subsystem->StartMcpServer();
					}
				}
			});
			Action.GetActionCheckState = FToolMenuGetActionCheckState::CreateLambda([](const FToolMenuContext&)
			{
				const UVFXForgeSubsystem* Subsystem = GetVFXForgeSubsystem();
				return Subsystem && Subsystem->IsMcpServerRunning() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
			});
			return Action;
		}(),
		EUserInterfaceActionType::ToggleButton);

	Section.AddMenuEntry(
		TEXT("VFXForgeNavigator"),
		LOCTEXT("VFXForgeNavigatorLabel", "FX Mat Pro"),
		LOCTEXT("VFXForgeNavigatorTooltip", "Open FX Mat Pro to explore materials."),
		GetMaterialNavigatorIcon(),
		FUIAction(FExecuteAction::CreateLambda([]()
		{
			FGlobalTabmanager::Get()->TryInvokeTab(VFXForgeNavigatorTabName);
		})));
	Section.AddMenuEntry(TEXT("VFXForgeNiagaraNavigator"),
		LOCTEXT("NiagaraNavigatorLabel", "FX Nia Pro"),
		LOCTEXT("OpenNiagaraNavigator", "Open FX Nia Pro to explore Niagara systems."), GetNiagaraNavigatorIcon(),
		FUIAction(FExecuteAction::CreateLambda([]() { FGlobalTabmanager::Get()->TryInvokeTab(VFXForgeNiagaraNavigatorTabName); })));
	Section.AddMenuEntry(TEXT("VFXForgeFrameReview"), LOCTEXT("FrameReview", "VFX Review"),
		LOCTEXT("FrameReviewTooltip", "Hold and step the selected Niagara component in the level."),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("Icons.Play")),
		FUIAction(FExecuteAction::CreateLambda([]{FGlobalTabmanager::Get()->TryInvokeTab(VFXForgeFrameReviewTabName);})));

    Section.AddMenuEntry(TEXT("VFXForgeCleanCache"),LOCTEXT("CleanCache", "Clean Cache"),
        LOCTEXT("CleanCacheTooltip", "Permanently delete all generated Forge capture, preview and temporary cache in this project immediately. No age filter. Assets, source, backups and reports are kept."),
        FSlateIcon(FAppStyle::GetAppStyleSetName(),TEXT("Icons.Delete")),FUIAction(FExecuteAction::CreateStatic(&VFXForgeCacheCleanup::Start),FCanExecuteAction::CreateLambda([]{return !VFXForgeCacheCleanup::IsRunning();})));
	Section.AddMenuEntry(TEXT("VFXForgeRestartEditor"), LOCTEXT("RestartEditor", "Restart Editor..."),
		LOCTEXT("RestartEditorTooltip", "Restart this Unreal Editor and reopen the project and saved map. If packages have unsaved changes, choose Save Selected, Don't Save, or Cancel in Unreal's native dialog."),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("Icons.Refresh")),
		FUIAction(FExecuteAction::CreateStatic(&VFXForgeEditorRestart::Request), FCanExecuteAction::CreateStatic(&VFXForgeEditorRestart::CanRestart)));

	// Copy the existing actions, including their checked state; no second Connect command.
	auto* Dropdown = UToolMenus::Get()->RegisterMenu(TEXT("VFXForge.ToolbarMenu"));
	auto& ConnectionSection = Dropdown->AddSection(TEXT("VFXForge"), LOCTEXT("ForgeConnectionSection", "Connection & Review"));
	auto& ToolSection = Dropdown->AddSection(TEXT("VFXForgeTools"), LOCTEXT("ForgeToolsSection", "Tools"));
	for (const FName EntryName : {FName(TEXT("VFXForgeConnect")),
		FName(TEXT("VFXForgeFrameReview")), FName(TEXT("VFXForgeNavigator")), FName(TEXT("VFXForgeNiagaraNavigator")), FName(TEXT("VFXForgeCleanCache")), FName(TEXT("VFXForgeRestartEditor"))})
	{
		if (const auto* Entry = Section.FindEntry(EntryName))
		{
			auto Copy = *Entry;
			if (EntryName == TEXT("VFXForgeConnect"))
			{
				Copy.Label = LOCTEXT("ForgeDropdownConnect", "Connect");
				Copy.Icon = FSlateIcon();
			}
			const bool IsConnection = EntryName == TEXT("VFXForgeConnect") || EntryName == TEXT("VFXForgeFrameReview");
			const FToolMenuEntry Action = Copy;
			const bool IsConnect = EntryName == TEXT("VFXForgeConnect");
			// The native row still owns execution, keyboard focus and enabled state.
			// Its default checkbox gutter is replaced by the shared leading column.
			Copy.UserInterfaceActionType = EUserInterfaceActionType::Button;
			Copy.bShouldCloseWindowAfterMenuSelection = !IsConnect;
			Copy.MakeCustomWidget = FNewToolMenuCustomWidget::CreateLambda([Action, IsConnect](const FToolMenuContext&, const FToolMenuCustomWidgetContext&)
			{
				return MakeForgeMenuRow(Action, IsConnect);
			});
			(IsConnection ? ConnectionSection : ToolSection).AddEntry(Copy);
		}
	}
	auto* Toolbar = UToolMenus::Get()->ExtendMenu(TEXT("LevelEditor.LevelEditorToolBar.PlayToolBar"));
	auto& ToolbarSection = Toolbar->AddSection(TEXT("VFXForge"), FText(), FToolMenuInsert(TEXT("Play"), EToolMenuInsertType::After));
	// Slim toolbar styles hide standard combo labels. Keep the word Forge visible
	// without changing the global Play toolbar style or adding a second entry.
	auto Button = FToolMenuEntry::InitWidget(TEXT("VFXForgeToolbar"),
		SNew(SComboButton).ContentPadding(FMargin(8.0f, 3.0f))
		.ToolTipText_Lambda([]()
		{
			const auto* Subsystem = GetVFXForgeSubsystem();
			return Subsystem && Subsystem->IsMcpServerRunning()
				? LOCTEXT("ForgeToolbarRunning", "Forge — MCP endpoint running")
				: LOCTEXT("ForgeToolbarStopped", "Forge — MCP endpoint stopped. Use Connect to start it.");
		})
		.OnGetMenuContent(FOnGetContent::CreateLambda([]() { return UToolMenus::Get()->GenerateWidget(TEXT("VFXForge.ToolbarMenu"), FToolMenuContext()); }))
		.ButtonContent()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(20.0f).HeightOverride(20.0f)
				[SNew(SOverlay)
				+ SOverlay::Slot().Padding(2)[SNew(SScaleBox).Stretch(EStretch::ScaleToFit)[SNew(SImage).Image(GetMaterialNavigatorIcon().GetIcon())]]
				+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom)
				[
					SNew(SBox).WidthOverride(7.0f).HeightOverride(7.0f)
					[
						SNew(SImage).Tag(TEXT("VFXForgeConnectionStatus"))
						.Image([]() -> const FSlateBrush* { static const FSlateRoundedBoxBrush Dot(FLinearColor::White, 3.5f); return &Dot; }())
						.ColorAndOpacity_Lambda([]()
						{
							const auto* Subsystem = GetVFXForgeSubsystem();
							return Subsystem && Subsystem->IsMcpServerRunning()
								? FSlateColor(FLinearColor(0.12f, 0.8f, 0.25f))
								: FSlateColor(FLinearColor(0.35f, 0.35f, 0.35f));
						})
					]
				]]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(6.0f, 0.0f)
			[SNew(STextBlock).Text(LOCTEXT("ForgeToolbarLabel", "Forge"))]
		],
		LOCTEXT("ForgeToolbarLabel", "Forge"), true, false, true);
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 5
	Button.ToolBarData.ResizeParams.AllowClipping = false;
	Button.ToolBarData.ResizeParams.VisibleInOverflow = true;
#endif
	ToolbarSection.AddEntry(Button);
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FVFXForgeModule, VFXForge)
