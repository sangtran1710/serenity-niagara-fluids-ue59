#include "Navigator/SVFXForgeNavigatorPanel.h"

#include "HAL/PlatformApplicationMisc.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Materials/Material.h"
#include "Editor.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "SVFXForgeNavigatorPanel"

void SVFXForgeNavigatorPanel::Construct(const FArguments& InArgs)
{
	BoundAsset = InArgs._ContextAsset;
	bBoundContext = InArgs._ContextAsset != nullptr;
	CollapsedCategories = { TEXT("Math & Blend"), TEXT("Reroutes"), TEXT("Comments"), TEXT("Graph Nodes") };
	ChildSlot
	[
		SNew(SBorder)
		.Padding(10.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("Title", "FX Mat Pro"))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
				[
					SAssignNew(ContextText, STextBlock)
					.Text(LOCTEXT("AutoContext", "Waiting for a Material / MF Graph"))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
					.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
					.ToolTipText_Lambda([this]() { return FText::FromString(LastMaterialPath); })
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(6, 0)
				[
					SNew(SButton).Text(LOCTEXT("CopyAsset", "Copy Reference"))
					.IsEnabled_Lambda([this]() { return !LastMaterialPath.IsEmpty(); })
					.ToolTipText(LOCTEXT("CopyAssetTip", "Copy the Material asset reference to the clipboard."))
					.OnClicked(this, &SVFXForgeNavigatorPanel::CopyAssetReference)
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SButton).Text(LOCTEXT("Refresh", "Refresh"))
					.ToolTipText(LOCTEXT("RefreshTip", "Refresh nodes from the open Material Graph."))
					.OnClicked(this, &SVFXForgeNavigatorPanel::UseOpenMaterial)
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0, 0, 4, 0)
				[
					SNew(SButton).Text(LOCTEXT("NavigateMode", "Navigate")).OnClicked(this, &SVFXForgeNavigatorPanel::SetMode, 0)
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0, 0, 4, 0)
				[
					SNew(SButton).Text(LOCTEXT("LensMode", "Lens")).OnClicked(this, &SVFXForgeNavigatorPanel::SetMode, 1)
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
			[
				SNew(SExpandableArea).InitiallyCollapsed(true)
				.HeaderContent()[ SNew(STextBlock).Text(LOCTEXT("AssetDetails", "Asset path")) ]
				.BodyContent()
				[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0, 0, 6, 0)
				[
					SAssignNew(AssetPathBox, SEditableTextBox)
					.HintText(LOCTEXT("AssetPathHint", "/Game/.../M_Material.M_Material"))
					.IsReadOnly(bBoundContext)
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SButton)
					.Text(LOCTEXT("UseOpen", "Use Open"))
					.ToolTipText(LOCTEXT("UseOpenTooltip", "Inspect the foreground Material / Material Function Graph. Other editor types are rejected."))
					.OnClicked(this, &SVFXForgeNavigatorPanel::UseOpenMaterial)
				]
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0, 0, 6, 0)
				[
					SAssignNew(QueryBox, SEditableTextBox)
					.HintText(LOCTEXT("QueryHint", "Search nodes, parameters, textures..."))
					.OnTextChanged_Lambda([this](const FText&) { if (TargetList.IsValid()) FindTargets(); })
					.OnTextCommitted_Lambda([this](const FText&, ETextCommit::Type CommitType)
					{
						if (CommitType == ETextCommit::OnEnter)
						{
							FindTargets();
						}
					})
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SButton)
					.Text(LOCTEXT("Find", "Find"))
					.OnClicked(this, &SVFXForgeNavigatorPanel::FindTargets)
				]
			]
			+ SVerticalBox::Slot().FillHeight(1.0f)
			[
				SAssignNew(ModeSwitcher, SWidgetSwitcher)
				.WidgetIndex(0)
				+ SWidgetSwitcher::Slot()
				[
					SAssignNew(TargetList, SListView<TSharedPtr<FVFXForgeNavigatorListItem>>)
					.ListItemsSource(&GroupedTargets)
					.SelectionMode(ESelectionMode::Single)
					.OnGenerateRow(this, &SVFXForgeNavigatorPanel::MakeTargetRow)
					.OnSelectionChanged(this, &SVFXForgeNavigatorPanel::OnTargetSelected)
					.OnContextMenuOpening(this, &SVFXForgeNavigatorPanel::ContextMenu)
					.OnMouseButtonDoubleClick(this, &SVFXForgeNavigatorPanel::OnTargetDoubleClicked)
				]
				+ SWidgetSwitcher::Slot()
				[
					SNew(SBorder).Padding(12)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
						[
							SAssignNew(LensTitleText, STextBlock).Text(LOCTEXT("LensEmpty", "No node selected")).Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
						]
						+ SVerticalBox::Slot().FillHeight(1.0f)
						[
							SNew(SScrollBox)
							+ SScrollBox::Slot()
							[
							SAssignNew(LensDetailsText, STextBlock).Text(LOCTEXT("LensHint", "Select a Material node to inspect its identity and graph location.")).AutoWrapText(true)
							]
						]
					]
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 6)
			[
				SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(4, 4))
				+ SWrapBox::Slot()
				[
					SNew(SButton).Text(LOCTEXT("Back", "Back")).IsEnabled_Lambda([this]() { return HistoryIndex > 0; }).OnClicked(this, &SVFXForgeNavigatorPanel::NavigateBack)
				]
				+ SWrapBox::Slot()
				[
					SNew(SButton).Text(LOCTEXT("Forward", "Forward")).IsEnabled_Lambda([this]() { return History.IsValidIndex(HistoryIndex + 1); }).OnClicked(this, &SVFXForgeNavigatorPanel::NavigateForward)
				]
				+ SWrapBox::Slot()
				[
					SNew(SButton).Text(LOCTEXT("Navigate", "Focus Node")).IsEnabled_Lambda([this]() { return SelectedTarget.IsValid(); }).OnClicked(this, &SVFXForgeNavigatorPanel::NavigateSelected)
				]
				+ SWrapBox::Slot()
				[
					SNew(SButton)
					.Text(LOCTEXT("ArrangeSelection", "Arrange Selection"))
					.ToolTipText(LOCTEXT("ArrangeSelectionTip", "Arrange selected Material Graph nodes from inputs to outputs without changing connections."))
					.OnClicked(this, &SVFXForgeNavigatorPanel::ArrangeSelection)
				]
				+ SWrapBox::Slot()
				[
					SNew(SButton).Text(LOCTEXT("CopyContext", "Copy Context")).ToolTipText(LOCTEXT("CopyContextTip", "Copy a structured handoff packet for Forge / Codex.")).OnClicked(this, &SVFXForgeNavigatorPanel::CopyContext)
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
			[
				SNew(STextBlock).Text(this, &SVFXForgeNavigatorPanel::GetSummary)
				.ColorAndOpacity(FLinearColor(0.6f, 0.65f, 0.7f)).AutoWrapText(true)
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SAssignNew(StatusText, STextBlock)
				.Text(LOCTEXT("Ready", "Ready. Activate a Material / Material Function Graph, then use the open Material."))
				.AutoWrapText(true)
			]
		]
	];

	RegisterActiveTimer(0.35f, FWidgetActiveTimerDelegate::CreateSP(this, &SVFXForgeNavigatorPanel::PollEditorContext));
}

FReply SVFXForgeNavigatorPanel::UseOpenMaterial()
{
	FString Error;
	if (UObject* Material = GetContextAsset(Error))
	{
		AssetPathBox->SetText(FText::FromString(Material->GetPathName()));
		SetStatus(FString::Printf(TEXT("Context: %s"), *Material->GetPathName()));
		return FindTargets();
	}
	SetStatus(Error, FLinearColor(1.0f, 0.35f, 0.2f));
	return FReply::Handled();
}

UObject* SVFXForgeNavigatorPanel::GetContextAsset(FString& Error) const
{
	if (!bBoundContext) return FVFXForgeMaterialNavigator::GetForegroundMaterial(Error);
	UObject* Asset = BoundAsset.Get();
	auto* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	if (Asset && Subsystem && Subsystem->FindEditorForAsset(Asset, false)) return Asset;
	Error = TEXT("The owning Material / Material Function editor is closed.");
	return nullptr;
}

FReply SVFXForgeNavigatorPanel::FindTargets()
{
	ClearSelection();
	FString Error;
	UObject* Material = bBoundContext ? GetContextAsset(Error) : FVFXForgeMaterialNavigator::LoadMaterial(AssetPathBox->GetText().ToString(), Error);
	if (!Material)
	{
		LastMaterialPath.Reset();
		ContextText->SetText(LOCTEXT("InvalidMaterial", "No valid Material"));
		Targets.Reset();
		GroupedTargets.Reset();
		TargetList->RequestListRefresh();
		SetStatus(Error, FLinearColor(1.0f, 0.35f, 0.2f));
		return FReply::Handled();
	}
	AssetPathBox->SetText(FText::FromString(Material->GetPathName()));
	LastMaterialPath = Material->GetPathName();
	ContextText->SetText(FText::FromString(Material->GetName()));
	FVFXForgeMaterialNavigator::FindTargets(*Material, QueryBox->GetText().ToString(), Targets);
	RebuildGroupedTargets();
	TargetList->RequestListRefresh();
	SetStatus(FString::Printf(TEXT("Found %d target(s) in %s."), Targets.Num(), *Material->GetName()), FLinearColor(0.35f, 0.8f, 1.0f));
	return FReply::Handled();
}

FReply SVFXForgeNavigatorPanel::NavigateSelected()
{
	NavigateTo(SelectedTarget, true);
	return FReply::Handled();
}

FReply SVFXForgeNavigatorPanel::ArrangeSelection()
{
	FString Error;
	int32 MovedCount = 0;
	UObject* Material = FVFXForgeMaterialNavigator::LoadMaterial(AssetPathBox->GetText().ToString(), Error);
	if (!Material || !FVFXForgeMaterialNavigator::ArrangeSelectedNodes(*Material, Error, MovedCount))
	{
		SetStatus(Error, FLinearColor(1.0f, 0.35f, 0.2f));
		return FReply::Handled();
	}

	LastGraphSelectionKey.Reset();
	SetStatus(FString::Printf(TEXT("Arranged %d selected node(s)."), MovedCount), FLinearColor(0.35f, 1.0f, 0.45f));
	return FReply::Handled();
}

void SVFXForgeNavigatorPanel::NavigateTo(const TSharedPtr<FVFXForgeNavigatorTarget>& Target, const bool bRecordHistory)
{
	if (!Target.IsValid())
	{
		SetStatus(TEXT("Select a target first."), FLinearColor(1.0f, 0.65f, 0.2f));
		return;
	}
	FString Error;
	UObject* Material = FVFXForgeMaterialNavigator::LoadMaterial(Target->AssetPath, Error);
	if (!Material || !FVFXForgeMaterialNavigator::FocusTarget(*Material, *Target, Error))
	{
		SetStatus(Error, FLinearColor(1.0f, 0.35f, 0.2f));
		return;
	}
	if (bRecordHistory)
	{
		if (HistoryIndex + 1 < History.Num())
		{
			History.SetNum(HistoryIndex + 1);
		}
		History.Add(Target);
		HistoryIndex = History.Num() - 1;
	}
	SetStatus(FString::Printf(TEXT("Focused: %s"), *Target->Label), FLinearColor(0.35f, 1.0f, 0.45f));
}

FReply SVFXForgeNavigatorPanel::NavigateBack()
{
	if (HistoryIndex > 0)
	{
		--HistoryIndex;
		SelectedTarget = History[HistoryIndex];
		NavigateTo(SelectedTarget, false);
		RefreshLens();
	}
	return FReply::Handled();
}

FReply SVFXForgeNavigatorPanel::NavigateForward()
{
	if (History.IsValidIndex(HistoryIndex + 1))
	{
		++HistoryIndex;
		SelectedTarget = History[HistoryIndex];
		NavigateTo(SelectedTarget, false);
		RefreshLens();
	}
	return FReply::Handled();
}

void SVFXForgeNavigatorPanel::OnTargetSelected(TSharedPtr<FVFXForgeNavigatorListItem> Item, ESelectInfo::Type SelectInfo)
{
	if (!Item.IsValid() || Item->bIsHeader || !Item->Target.IsValid())
	{
		return;
	}
	SelectedTarget = Item->Target;
	RefreshLens();
	if (SelectedTarget.IsValid() && SelectInfo != ESelectInfo::Direct)
	{
		FString Error;
		UObject* Material = FVFXForgeMaterialNavigator::LoadMaterial(SelectedTarget->AssetPath, Error);
		if (!Material || !FVFXForgeMaterialNavigator::SelectTarget(*Material, *SelectedTarget, Error))
		{
			SetStatus(Error, FLinearColor(1.0f, 0.65f, 0.2f));
		}
		else
		{
			LastGraphSelectionKey = SelectedTarget->ObjectPath;
			SetStatus(TEXT("Selected. Double-click or use Focus Node to frame it."));
		}
	}
}

void SVFXForgeNavigatorPanel::OnTargetDoubleClicked(TSharedPtr<FVFXForgeNavigatorListItem> Item)
{
	if (!Item.IsValid() || Item->bIsHeader || !Item->Target.IsValid())
	{
		return;
	}

	SelectedTarget = Item->Target;
	RefreshLens();
	NavigateTo(SelectedTarget, true);
}

TSharedPtr<SWidget> SVFXForgeNavigatorPanel::ContextMenu()
{
	TWeakPtr<SVFXForgeNavigatorPanel> WeakPanel = SharedThis(this);
	const auto Rows = TargetList->GetSelectedItems();
	const auto Row = Rows.Num() == 1 ? Rows[0] : nullptr;
	const auto Target = Row && !Row->bIsHeader ? Row->Target : nullptr;
	FMenuBuilder Menu(true, nullptr);
	if (Target)
	{
		Menu.AddMenuEntry(LOCTEXT("QuickFocus", "Focus Node"), LOCTEXT("QuickFocusTip", "Frame this node in the Material Graph."), FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([WeakPanel, Target]() { if (auto Panel = WeakPanel.Pin()) Panel->NavigateTo(Target, true); })));
		Menu.AddMenuEntry(LOCTEXT("QuickCopy", "Copy Node Context"), LOCTEXT("QuickCopyTip", "Copy context for this row, not an unrelated graph selection."), FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([WeakPanel, Target]()
			{
				if (auto Panel = WeakPanel.Pin())
				{
					FString Error;
					if (UObject* Asset = FVFXForgeMaterialNavigator::LoadMaterial(Target->AssetPath, Error))
					{
						FPlatformApplicationMisc::ClipboardCopy(*FVFXForgeMaterialNavigator::BuildCompactContext(*Asset, {Target}));
						Panel->SetStatus(TEXT("Copied node context."));
					}
					else Panel->SetStatus(Error);
				}
			})));
		Menu.AddMenuEntry(LOCTEXT("QuickName", "Copy Node Name"), FText(), FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([WeakPanel, Target]() { if (auto Panel = WeakPanel.Pin()) FPlatformApplicationMisc::ClipboardCopy(*Panel->GetDisplayName(*Target)); })));
		Menu.AddMenuSeparator();
	}
	Menu.AddMenuEntry(LOCTEXT("QuickReference", "Copy Asset Reference"), FText(), FSlateIcon(),
		FUIAction(FExecuteAction::CreateLambda([WeakPanel]() { if (auto Panel = WeakPanel.Pin()) Panel->CopyAssetReference(); })));
	if (Row && QueryBox->GetText().IsEmpty())
	{
		const FString Category = Row->Category;
		Menu.AddMenuEntry(FText::FromString(CollapsedCategories.Contains(Category) ? TEXT("Expand Category") : TEXT("Collapse Category")), FText(), FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([WeakPanel, Category]() { if (auto Panel = WeakPanel.Pin()) Panel->ToggleCategory(Category); })));
	}
	Menu.AddMenuEntry(LOCTEXT("QuickRefresh", "Refresh Results"), FText(), FSlateIcon(),
		FUIAction(FExecuteAction::CreateLambda([WeakPanel]() { if (auto Panel = WeakPanel.Pin()) Panel->FindTargets(); })));
	return Menu.MakeWidget();
}

FReply SVFXForgeNavigatorPanel::CopyContext()
{
	FString Error;
	UObject* Material = GetContextAsset(Error);
	TArray<TSharedPtr<FVFXForgeNavigatorTarget>> Selection;
	if (!Material || !FVFXForgeMaterialNavigator::GetSelectedTargets(*Material, Selection, Error))
	{
		SetStatus(TEXT("Select one or more nodes in the active Material Graph first."), FLinearColor(1.0f, 0.65f, 0.2f));
		return FReply::Handled();
	}
	const FString Reference = FVFXForgeMaterialNavigator::BuildCompactContext(*Material, Selection);
	FPlatformApplicationMisc::ClipboardCopy(*Reference);
	SetStatus(FString::Printf(TEXT("Copied %d selected node(s). Add your question when pasting."), Selection.Num()), FLinearColor(0.35f, 1.0f, 0.45f));
	return FReply::Handled();
}

TSharedRef<ITableRow> SVFXForgeNavigatorPanel::MakeTargetRow(TSharedPtr<FVFXForgeNavigatorListItem> Item, const TSharedRef<STableViewBase>& OwnerTable)
{
	const bool bHeader = Item.IsValid() && Item->bIsHeader;
	if (bHeader)
	{
		return SNew(STableRow<TSharedPtr<FVFXForgeNavigatorListItem>>, OwnerTable)
		.ShowSelection(false)
		[
			SNew(SButton).ContentPadding(FMargin(8, 7))
			.Text(FText::FromString(FString::Printf(TEXT("%s  %s  ·  %d"),
				CollapsedCategories.Contains(Item->Category) && QueryBox->GetText().IsEmpty() ? TEXT("+") : TEXT("-"), *Item->Category, Item->Count)))
			.OnClicked(this, &SVFXForgeNavigatorPanel::ToggleCategory, Item->Category)
		];
	}
	const auto Target = Item.IsValid() ? Item->Target : nullptr;
	FString Type = Target.IsValid() ? Target->ExpressionClass : FString();
	Type.RemoveFromStart(TEXT("MaterialExpression"));
	Type.RemoveFromEnd(TEXT("Parameter"));
	const FString Tooltip = Target.IsValid() ? FString::Printf(TEXT("%s\n%s\n%s\nPosition: %d, %d\n\nClick to select · Double-click to focus"),
		*GetDisplayName(*Target), *Target->ExpressionClass, *Target->ObjectPath, Target->EditorX, Target->EditorY) : FString();
	return SNew(STableRow<TSharedPtr<FVFXForgeNavigatorListItem>>, OwnerTable)
	.Padding(FMargin(10, 6))
	.ToolTipText(FText::FromString(Tooltip))
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
		[
			SNew(STextBlock).Text(FText::FromString(Target.IsValid() ? GetDisplayName(*Target) : TEXT("Unavailable")))
			.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
			.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
			.HighlightText_Lambda([this]() { return QueryBox->GetText(); })
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(12, 0, 0, 0).VAlign(VAlign_Center)
		[
			SNew(SBox).MaxDesiredWidth(105)
			[
			SNew(STextBlock).Text(FText::FromString(Type))
			.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
			.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
			.ColorAndOpacity(FLinearColor(0.55f, 0.65f, 0.72f))
			]
		]
	];
}

FString SVFXForgeNavigatorPanel::GetDisplayName(const FVFXForgeNavigatorTarget& Target) const
{
	if (!Target.ParameterName.IsEmpty()) return Target.ParameterName;
	FString Name = Target.Label;
	const int32 ClassSuffix = Name.Find(TEXT("  [MaterialExpression"));
	if (ClassSuffix != INDEX_NONE)
	{
		Name = Name.Left(ClassSuffix).TrimEnd();
	}
	Name.RemoveFromStart(TEXT("Comment: "));
	return Name;
}

FReply SVFXForgeNavigatorPanel::ToggleCategory(FString Category)
{
	// Search results stay expanded; collapse state resumes when the query is cleared.
	if (!QueryBox->GetText().IsEmpty()) return FReply::Handled();
	if (CollapsedCategories.Contains(Category)) CollapsedCategories.Remove(Category);
	else CollapsedCategories.Add(Category);
	RebuildGroupedTargets();
	TargetList->RequestListRefresh();
	return FReply::Handled();
}

FReply SVFXForgeNavigatorPanel::CopyAssetReference()
{
	PollEditorContext(0, 0);
	if (!LastMaterialPath.IsEmpty())
	{
		FString Error;
		UObject* Asset = FVFXForgeMaterialNavigator::LoadMaterial(LastMaterialPath, Error);
		if (!Asset) return FReply::Handled();
		FPlatformApplicationMisc::ClipboardCopy(*FString::Printf(TEXT("%s'%s'"), *Asset->GetClass()->GetName(), *LastMaterialPath));
		SetStatus(TEXT("Material reference copied."), FLinearColor(0.35f, 1.0f, 0.45f));
	}
	return FReply::Handled();
}

FText SVFXForgeNavigatorPanel::GetSummary() const
{
	if (LastMaterialPath.IsEmpty()) return LOCTEXT("NoContextSummary", "Open a Material / Material Function Graph to begin.");
	int32 Parameters = 0;
	for (const auto& Target : Targets) if (Target.IsValid() && GetCategory(*Target) == TEXT("Parameters")) ++Parameters;
	return FText::FromString(FString::Printf(TEXT("%d %s · %d parameters · Double-click to focus"), Targets.Num(),
		QueryBox->GetText().IsEmpty() ? TEXT("nodes") : TEXT("matches"), Parameters));
}

FReply SVFXForgeNavigatorPanel::SetMode(const int32 ModeIndex)
{
	if (ModeSwitcher.IsValid())
	{
		ModeSwitcher->SetActiveWidgetIndex(FMath::Clamp(ModeIndex, 0, 1));
	}
	return FReply::Handled();
}

EActiveTimerReturnType SVFXForgeNavigatorPanel::PollEditorContext(double CurrentTime, float DeltaTime)
{
	(void)CurrentTime;
	(void)DeltaTime;
	if (!bAutoSync || !AssetPathBox.IsValid())
	{
		return EActiveTimerReturnType::Continue;
	}

	FString Error;
	UObject* Material = GetContextAsset(Error);
	if (!Material)
	{
		ClearSelection();
		LastMaterialPath.Reset();
		Targets.Reset();
		GroupedTargets.Reset();
		TargetList->RequestListRefresh();
		ContextText->SetText(LOCTEXT("NoMaterialContext", "No active Material Graph"));
		return EActiveTimerReturnType::Continue;
	}

	const FString MaterialPath = Material->GetPathName();
	if (MaterialPath != LastMaterialPath)
	{
		ClearSelection();
		LastMaterialPath = MaterialPath;
		LastGraphSelectionKey.Reset();
		AssetPathBox->SetText(FText::FromString(MaterialPath));
		FVFXForgeMaterialNavigator::FindTargets(*Material, QueryBox->GetText().ToString(), Targets);
		RebuildGroupedTargets();
		TargetList->RequestListRefresh();
		ContextText->SetText(FText::FromString(Material->GetName()));
		SetStatus(FString::Printf(TEXT("Context synced: %s"), *Material->GetName()), FLinearColor(0.35f, 0.8f, 1.0f));
	}

	SyncGraphSelection();
	return EActiveTimerReturnType::Continue;
}

FString SVFXForgeNavigatorPanel::GetCategory(const FVFXForgeNavigatorTarget& Target) const
{
	if (Target.bIsComment) return TEXT("Comments");
	if (Target.ExpressionClass.Contains(TEXT("Parameter"))) return TEXT("Parameters");
	if (Target.ExpressionClass.Contains(TEXT("Texture"))) return TEXT("Textures & UVs");
	if (Target.ExpressionClass.Contains(TEXT("Function"))) return TEXT("Functions");
	if (Target.ExpressionClass.Contains(TEXT("Reroute"))) return TEXT("Reroutes");
	if (Target.ExpressionClass.Contains(TEXT("Add")) || Target.ExpressionClass.Contains(TEXT("Multiply"))
		|| Target.ExpressionClass.Contains(TEXT("Subtract")) || Target.ExpressionClass.Contains(TEXT("Divide"))
		|| Target.ExpressionClass.Contains(TEXT("Power")) || Target.ExpressionClass.Contains(TEXT("Clamp"))
		|| Target.ExpressionClass.Contains(TEXT("Saturate")) || Target.ExpressionClass.Contains(TEXT("LinearInterpolate")))
	{
		return TEXT("Math & Blend");
	}
	return TEXT("Graph Nodes");
}

void SVFXForgeNavigatorPanel::RebuildGroupedTargets()
{
	GroupedTargets.Reset();
	const TArray<FString> CategoryOrder = {
		TEXT("Parameters"), TEXT("Textures & UVs"), TEXT("Functions"), TEXT("Math & Blend"),
		TEXT("Reroutes"), TEXT("Comments"), TEXT("Graph Nodes") };
	for (const FString& Category : CategoryOrder)
	{
		TArray<TSharedPtr<FVFXForgeNavigatorTarget>> CategoryTargets;
		for (const TSharedPtr<FVFXForgeNavigatorTarget>& Target : Targets)
		{
			if (Target.IsValid() && GetCategory(*Target) == Category)
			{
				CategoryTargets.Add(Target);
			}
		}
		if (CategoryTargets.IsEmpty())
		{
			continue;
		}
		TSharedPtr<FVFXForgeNavigatorListItem> Header = MakeShared<FVFXForgeNavigatorListItem>();
		Header->Category = Category;
		Header->Count = CategoryTargets.Num();
		Header->bIsHeader = true;
		GroupedTargets.Add(Header);
		if (CollapsedCategories.Contains(Category) && QueryBox->GetText().IsEmpty()) continue;
		for (const TSharedPtr<FVFXForgeNavigatorTarget>& Target : CategoryTargets)
		{
			TSharedPtr<FVFXForgeNavigatorListItem> Item = MakeShared<FVFXForgeNavigatorListItem>();
			Item->Category = Category;
			Item->Target = Target;
			GroupedTargets.Add(Item);
		}
	}
}

void SVFXForgeNavigatorPanel::SyncGraphSelection()
{
	FString Error;
	UObject* Material = GetContextAsset(Error);
	TSharedPtr<FVFXForgeNavigatorTarget> GraphTarget;
	if (!Material || !FVFXForgeMaterialNavigator::GetSelectedTarget(*Material, GraphTarget, Error))
	{
		ClearSelection();
		return;
	}

	const FString SelectionKey = GraphTarget->ObjectPath;
	if (SelectionKey == LastGraphSelectionKey)
	{
		// Connections and positions can change without changing selection.
		SelectedTarget = GraphTarget;
		RefreshLens();
		return;
	}
	LastGraphSelectionKey = SelectionKey;

	auto IsMatch = [&GraphTarget](const TSharedPtr<FVFXForgeNavigatorTarget>& Candidate)
	{
		return Candidate.IsValid()
			&& Candidate->Expression == GraphTarget->Expression;
	};

	TSharedPtr<FVFXForgeNavigatorTarget> MatchingTarget;
	for (const TSharedPtr<FVFXForgeNavigatorTarget>& Target : Targets)
	{
		if (IsMatch(Target))
		{
			MatchingTarget = Target;
			break;
		}
	}
	if (!MatchingTarget.IsValid())
	{
		TargetList->ClearSelection();
		SelectedTarget = GraphTarget;
		RefreshLens();
		return;
	}
	if (CollapsedCategories.Remove(GetCategory(*MatchingTarget)) > 0) RebuildGroupedTargets();
	TargetList->RequestListRefresh();
	if (!MatchingTarget.IsValid())
	{
		return;
	}

	for (const TSharedPtr<FVFXForgeNavigatorListItem>& Item : GroupedTargets)
	{
		if (Item.IsValid() && Item->Target == MatchingTarget)
		{
			TargetList->SetSelection(Item, ESelectInfo::Direct);
			TargetList->RequestScrollIntoView(Item);
			break;
		}
	}
	SelectedTarget = GraphTarget;
	RefreshLens();
}

void SVFXForgeNavigatorPanel::ClearSelection()
{
	SelectedTarget.Reset();
	LastGraphSelectionKey.Reset();
	if (TargetList.IsValid()) TargetList->ClearSelection();
	RefreshLens();
}

void SVFXForgeNavigatorPanel::RefreshLens()
{
	if (!LensTitleText.IsValid() || !LensDetailsText.IsValid())
	{
		return;
	}
	if (!SelectedTarget.IsValid())
	{
		LensTitleText->SetText(LOCTEXT("LensNoSelection", "No node selected"));
		LensDetailsText->SetText(LOCTEXT("LensNoSelectionDetails", "Select a result or a node in the Material Graph. Auto Context will keep this lens synchronized."));
		return;
	}
	LensTitleText->SetText(FText::FromString(GetDisplayName(*SelectedTarget)));
	FString ConnectionSummary = TEXT("Connections\nMaterial context is unavailable.");
	FString Error;
	if (UObject* Material = FVFXForgeMaterialNavigator::LoadMaterial(SelectedTarget->AssetPath, Error))
	{
		ConnectionSummary = FVFXForgeMaterialNavigator::DescribeConnections(*Material, *SelectedTarget);
	}
	LensDetailsText->SetText(FText::FromString(FString::Printf(
		TEXT("Category\n%s\n\nExpression class\n%s\n\nGraph position\nX %d  ·  Y %d\n\n%s\n\nObject\n%s"),
		*GetCategory(*SelectedTarget), *SelectedTarget->ExpressionClass,
		SelectedTarget->EditorX, SelectedTarget->EditorY, *ConnectionSummary, *SelectedTarget->ObjectPath)));
}

void SVFXForgeNavigatorPanel::SetStatus(const FString& Text, const FLinearColor& Color)
{
	StatusText->SetText(FText::FromString(Text));
	StatusText->SetColorAndOpacity(Color);
}

#undef LOCTEXT_NAMESPACE
