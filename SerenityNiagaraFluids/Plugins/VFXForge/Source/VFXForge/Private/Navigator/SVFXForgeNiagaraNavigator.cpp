#include "Navigator/SVFXForgeNiagaraNavigator.h"

#include "Editor.h"
#include "NiagaraSystem.h"
#include "NiagaraEmitter.h"
#include "NiagaraComponent.h"
#include "NiagaraSystemInstance.h"
#include "NiagaraSystemInstanceController.h"
#include "NiagaraEmitterInstance.h"
#include "EditorViewportClient.h"
#include "VFXForgeNiagaraValueCodec.h"
#include "NiagaraDataInterfaceCurveBase.h"
#include "NiagaraEditorModule.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraScript.h"
#include "ViewModels/NiagaraSystemViewModel.h"
#include "ViewModels/NiagaraEmitterHandleViewModel.h"
#include "ViewModels/NiagaraSystemSelectionViewModel.h"
#include "ViewModels/Stack/NiagaraStackViewModel.h"
#include "ViewModels/Stack/NiagaraStackEntry.h"
#include "ViewModels/Stack/NiagaraStackModuleItem.h"
#include "ViewModels/Stack/NiagaraStackFunctionInput.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/StructOnScope.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Styling/AppStyle.h"
#include "Brushes/SlateColorBrush.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STreeView.h"
#include "Widgets/Views/STableRow.h"
#include "Widgets/Views/SExpanderArrow.h"

namespace
{
UNiagaraSystem* ActiveSystem()
{
	UAssetEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	if (!Subsystem) return nullptr;
	IAssetEditorInstance* Last = nullptr;
	for (UObject* Asset : Subsystem->GetAllEditedAssets())
	{
		IAssetEditorInstance* Editor = Subsystem->FindEditorForAsset(Asset, false);
		if (Editor && (!Last || Editor->GetLastActivationTime() > Last->GetLastActivationTime())) Last = Editor;
	}
	for (UObject* Asset : Subsystem->GetAllEditedAssets())
	{
		if (UNiagaraSystem* System = Cast<UNiagaraSystem>(Asset))
			if (Last && Subsystem->FindEditorForAsset(System, false) == Last) return System;
	}
	return nullptr;
}

bool Live(const FVFXForgeNiagaraNavItem& Item)
{
	return Item.Entry.IsValid() && !Item.Entry->IsFinalized() && Item.Stack.IsValid();
}

const FTableRowStyle& RowStyleForKind(const FString& Kind)
{
	auto MakeStyle = [](const FLinearColor& Selected, const FLinearColor& Background)
	{
		FTableRowStyle Style = FAppStyle::Get().GetWidgetStyle<FTableRowStyle>(TEXT("TableView.Row"));
		Style.SetActiveBrush(FSlateColorBrush(Selected));
		Style.SetActiveHoveredBrush(FSlateColorBrush(Selected * 1.25f));
		Style.SetInactiveBrush(FSlateColorBrush(Selected * 0.75f));
		Style.SetInactiveHoveredBrush(FSlateColorBrush(Selected));
		Style.SetEvenRowBackgroundBrush(FSlateColorBrush(Background));
		Style.SetOddRowBackgroundBrush(FSlateColorBrush(Background));
		Style.SetEvenRowBackgroundHoveredBrush(FSlateColorBrush(Background * 1.4f));
		Style.SetOddRowBackgroundHoveredBrush(FSlateColorBrush(Background * 1.4f));
		return Style;
	};
	static const FTableRowStyle SystemStyle = MakeStyle(FLinearColor(0.10f, 0.20f, 0.32f), FLinearColor(0.035f, 0.075f, 0.12f));
	static const FTableRowStyle RootStyle = MakeStyle(FLinearColor(0.05f, 0.31f, 0.32f), FLinearColor(0.024f, 0.08f, 0.085f));
	static const FTableRowStyle StageStyle = MakeStyle(FLinearColor(0.12f, 0.12f, 0.12f), FLinearColor::Transparent);
	static const FTableRowStyle ModuleStyle = MakeStyle(FLinearColor(0.12f, 0.12f, 0.12f), FLinearColor::Transparent);
	static const FTableRowStyle ChildStyle = MakeStyle(FLinearColor(0.12f, 0.12f, 0.12f), FLinearColor::Transparent);
	if (Kind == TEXT("System")) return SystemStyle;
	if (Kind == TEXT("Emitter")) return RootStyle;
	if (Kind == TEXT("Stage")) return StageStyle;
	if (Kind == TEXT("Module") || Kind == TEXT("Renderer")) return ModuleStyle;
	return ChildStyle;
}

FLinearColor AccentForKind(const FString& Kind)
{
	if (Kind == TEXT("System")) return FLinearColor(0.54f, 0.72f, 0.96f);
	if (Kind == TEXT("Emitter")) return FLinearColor(0.35f, 0.76f, 0.76f);
	if (Kind == TEXT("Stage")) return FLinearColor(0.87f, 0.64f, 0.29f);
	if (Kind == TEXT("Module") || Kind == TEXT("Renderer")) return FLinearColor(0.79f, 0.82f, 0.86f);
	return FLinearColor(0.77f, 0.77f, 0.77f);
}
}

void SVFXForgeNiagaraNavigator::Construct(const FArguments& Args)
{
	ChildSlot
	[
		SNew(SBorder).Padding(6)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0,0,0,6)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
				[ SAssignNew(Context, STextBlock).Text(FText::FromString(TEXT("Open a Niagara System"))).Font(FCoreStyle::GetDefaultFontStyle("Bold",10)).OverflowPolicy(ETextOverflowPolicy::Ellipsis) ]
				+ SHorizontalBox::Slot().AutoWidth().Padding(4,0)
				[
					SNew(SComboButton).HasDownArrow(false).ToolTipText(FText::FromString(TEXT("Refresh, reference and visibility options")))
					.ButtonContent()[ SNew(STextBlock).Text(FText::FromString(TEXT("..."))) ]
					.MenuContent()
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight().Padding(6)
						[ SNew(SButton).Text(FText::FromString(TEXT("Refresh stack"))).OnClicked(this, &SVFXForgeNiagaraNavigator::Refresh) ]
						+ SVerticalBox::Slot().AutoHeight().Padding(6)
						[ SNew(SButton).Text(FText::FromString(TEXT("Copy System reference"))).OnClicked(this, &SVFXForgeNiagaraNavigator::CopyReference) ]
						+ SVerticalBox::Slot().AutoHeight().Padding(6)
						[
							SNew(SCheckBox).IsChecked_Lambda([this]() { return bShowHidden ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
							.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { bShowHidden = State == ECheckBoxState::Checked; Rebuild(); })
							[ SNew(STextBlock).Text(FText::FromString(TEXT("Show hidden inputs (inspection only)"))) ]
						]
					]
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0,0,0,6)
			[
				SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(4,4))
				.Visibility_Lambda([this]() { return HasSoloEmitter() ? EVisibility::Visible : EVisibility::Collapsed; })
				+ SWrapBox::Slot()[ SNew(SButton).Text(FText::FromString(TEXT("Clear Solo")))
					.Visibility_Lambda([this]() { return HasSoloEmitter() ? EVisibility::Visible : EVisibility::Collapsed; })
					.ToolTipText(FText::FromString(TEXT("Clear preview isolation without changing emitter enable states")))
					.OnClicked(this, &SVFXForgeNiagaraNavigator::ClearSolo) ]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0,0,0,6)
			[
				SAssignNew(Search, SEditableTextBox).HintText(FText::FromString(TEXT("Find emitter, module or input...")))
				.OnTextChanged_Lambda([this](const FText&) { if (Tree.IsValid()) Filter(); })
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0,0,0,6)
			[
				SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(FLinearColor(0.4f,0.8f,1.f))
				.Text_Lambda([this]() { return FText::FromString(Selected.IsValid()
					? (Selected->EmitterId.IsEmpty() ? TEXT("SYSTEM | ") : TEXT("EMITTER | ")) + Selected->Trail
					: TEXT("Select a System or emitter entry")); })
			]
			+ SVerticalBox::Slot().FillHeight(1)
			[
				SAssignNew(Tree, STreeView<TSharedPtr<FVFXForgeNiagaraNavItem>>).TreeItemsSource(&VisibleRoots)
				.SelectionMode(ESelectionMode::Multi)
				.OnGenerateRow(this, &SVFXForgeNiagaraNavigator::Row)
				.OnGetChildren(this, &SVFXForgeNiagaraNavigator::GetItemChildren)
				.OnSelectionChanged(this, &SVFXForgeNiagaraNavigator::Select)
				.OnContextMenuOpening(this, &SVFXForgeNiagaraNavigator::ContextMenu)
				.OnMouseButtonDoubleClick(this, &SVFXForgeNiagaraNavigator::HandleDoubleClick)
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0,6,0,0)
			[ SAssignNew(Status, STextBlock).Text(FText::FromString(TEXT("Double-click branches to expand; emitters also frame Preview"))).AutoWrapText(true) ]
		]
	];
	RegisterActiveTimer(0.6f, FWidgetActiveTimerDelegate::CreateSP(this, &SVFXForgeNiagaraNavigator::Poll));
}

EActiveTimerReturnType SVFXForgeNiagaraNavigator::Poll(double Time, float Delta)
{
	if (!bAutoSync) return EActiveTimerReturnType::Continue;
	UNiagaraSystem* Active = ActiveSystem();
	if (System.Get() != Active || (Active && !ViewModel.IsValid()))
	{
		System = Active;
		ViewModel = Active ? FModuleManager::LoadModuleChecked<FNiagaraEditorModule>(TEXT("NiagaraEditor")).GetExistingViewModelForSystem(Active) : nullptr;
		Rebuild();
	}
	if (Selected.IsValid() && !Live(*Selected))
	{
		Selected.Reset();
		Tree->ClearSelection();
	}
	if (auto VM = ViewModel.Pin())
	{
		TArray<UNiagaraStackEntry*> Entries;
		VM->GetSelectionViewModel()->GetSelectedEntries(Entries);
		TArray<FString> Keys;
		for (auto* Entry : Entries) if (Entry && !Entry->IsFinalized()) Keys.Add(Entry->GetPathName());
		Keys.Sort();
		const FString Key = FString::Join(Keys, TEXT("|"));
		if (Key != LastNativeSelection)
		{
			LastNativeSelection = Key;
			if (!bRoutingFocus) { bPreferTreeSelection = false; SyncNativeSelection(Entries); }
		}
	}
	return EActiveTimerReturnType::Continue;
}

void SVFXForgeNiagaraNavigator::SyncNativeSelection(const TArray<UNiagaraStackEntry*>& Entries)
{
	Tree->ClearSelection();
	Selected.Reset();
	TSharedPtr<FVFXForgeNiagaraNavItem> FirstMatch;
	TFunction<bool(const TSharedPtr<FVFXForgeNiagaraNavItem>&)> Visit = [&](const auto& Item)
	{
		if (!Item->bMatches || Item->bHidden) return false;
		bool bFound = Live(*Item) && Entries.Contains(Item->Entry.Get());
		if (bFound)
		{
			Tree->SetItemSelection(Item, true, ESelectInfo::Direct);
			if (!FirstMatch) FirstMatch = Item;
		}
		bool bChildFound = false;
		for (const auto& Child : Item->Children) bChildFound |= Visit(Child);
		if (bChildFound) Tree->SetItemExpansion(Item, true);
		return bFound || bChildFound;
	};
	for (const auto& Root : Roots) Visit(Root);
	if (FirstMatch) { Selected = FirstMatch; Tree->RequestScrollIntoView(FirstMatch); }
}

void SVFXForgeNiagaraNavigator::CollapseBranches(const FString& KeepEmitterId)
{
	TFunction<void(const TSharedPtr<FVFXForgeNiagaraNavItem>&)> Visit = [&](const auto& Item)
	{
		if (!KeepEmitterId.IsEmpty() && Item->EmitterId == KeepEmitterId) return;
		Tree->SetItemExpansion(Item, false);
		for (const auto& Child : Item->Children) Visit(Child);
	};
	for (const auto& Root : Roots) Visit(Root);
}

FReply SVFXForgeNiagaraNavigator::Refresh()
{
	Poll(0,0);
	Rebuild();
	return FReply::Handled();
}

void SVFXForgeNiagaraNavigator::Rebuild()
{
	Roots.Reset(); Visited.Reset(); Selected.Reset(); Count = 0; bTruncated = false;
	Tree->ClearSelection();
	const auto VM = ViewModel.Pin();
	if (VM.IsValid() && System.IsValid())
	{
		Context->SetText(FText::FromString(System->GetName()));
		Context->SetToolTipText(FText::FromString(System->GetPathName()));
		auto AddRoot = [this](UNiagaraStackViewModel* Stack, const FString& Name, const FString& Id)
		{
			if (!Stack || !Stack->GetRootEntry() || Stack->GetRootEntry()->IsFinalized()) return;
			auto Root = MakeShared<FVFXForgeNiagaraNavItem>();
			Root->Name = Name; Root->Kind = Id.IsEmpty() ? TEXT("System") : TEXT("Emitter");
			Root->Trail = Name; Root->EmitterId = Id; Root->Stack = Stack; Root->Entry = Stack->GetRootEntry();
			Roots.Add(Root);
			TArray<UNiagaraStackEntry*> Children;
			Stack->GetRootEntry()->GetUnfilteredChildren(Children);
			for (auto* Child : Children) Collect(Child, Root, 0);
		};
		AddRoot(VM->GetSystemStackViewModel(), TEXT("System"), FString());
		for (const auto& Emitter : VM->GetEmitterHandleViewModels())
			AddRoot(Emitter->GetEmitterStackViewModel(), Emitter->GetName().ToString(), Emitter->GetId().ToString());
	}
	else
	{
		Context->SetText(FText::FromString(TEXT("Activate a Niagara System editor, then Refresh")));
		Context->SetToolTipText(FText::GetEmpty());
	}
	Filter();
	for (const auto& Root : Roots) Tree->SetItemExpansion(Root, !Root->EmitterId.IsEmpty());
	Status->SetText(FText::FromString(FString::Printf(TEXT("%d stack entries%s · Double-click branches; emitters frame Preview"), Count,
		bTruncated ? TEXT(" (scan limit reached)") : TEXT(""))));
}

void SVFXForgeNiagaraNavigator::Collect(UNiagaraStackEntry* Entry, const TSharedPtr<FVFXForgeNiagaraNavItem>& Parent, int32 Depth, bool bHidden)
{
	if (!Entry || Entry->IsFinalized() || Visited.Contains(Entry)) return;
	if (auto* Input = Cast<UNiagaraStackFunctionInput>(Entry))
		bHidden |= !Input->GetShouldPassFilterForVisibleCondition() || !Input->GetShouldShowInStack();
	if (bHidden && !bShowHidden) return;
	if (Visited.Num() >= 4096 || Depth >= 32) { bTruncated = true; return; }
	Visited.Add(Entry);
	const FString Class = Entry->GetClass()->GetName();
	const bool bModule = Entry->IsA<UNiagaraStackModuleItem>();
	const bool bInput = Entry->IsA<UNiagaraStackFunctionInput>();
	const bool bGroup = Class.Contains(TEXT("ScriptItemGroup")) || Class.Contains(TEXT("RenderItemGroup")) || Class.Contains(TEXT("ParameterStoreItem"));
	const bool bParameter = Class.Contains(TEXT("ParameterStoreEntry"));
	auto Container = Parent;
	if (bModule || bInput || bGroup || bParameter || Class.Contains(TEXT("RendererItem")))
	{
		auto Item = MakeShared<FVFXForgeNiagaraNavItem>();
		Item->bHidden = bHidden;
		Item->Name = Entry->GetDisplayName().ToString();
		Item->Kind = bModule ? TEXT("Module") : bInput ? TEXT("Input") : bParameter ? TEXT("Parameter") : bGroup ? TEXT("Stage") : TEXT("Renderer");
		Item->Entry = Entry; Item->Stack = Parent->Stack; Item->EmitterId = Parent->EmitterId;
		Item->Stage = Parent->Stage; Item->ModuleId = Parent->ModuleId;
		if (bGroup) Item->Stage = Entry->GetExecutionCategoryName().ToString() + Entry->GetExecutionSubcategoryName().ToString();
		if (auto* Module = Cast<UNiagaraStackModuleItem>(Entry))
		{
			Item->ModuleId = Module->GetModuleNode().NodeGuid.ToString();
			Item->Order = 1;
			for (const auto& Sibling : Parent->Children) if (Sibling->Kind == TEXT("Module")) ++Item->Order;
		}
		Item->Trail = Parent->Trail + TEXT(" > ") + Item->Name;
		Parent->Children.Add(Item); Container = Item; ++Count;
	}
	TArray<UNiagaraStackEntry*> Children;
	Entry->GetUnfilteredChildren(Children);
	TArray<UNiagaraStackEntry*> VisibleChildren;
	Entry->GetFilteredChildren(VisibleChildren);
	for (auto* Child : Children) Collect(Child, Container, Depth + 1, bHidden || !VisibleChildren.Contains(Child));
}

bool SVFXForgeNiagaraNavigator::FilterItem(const TSharedPtr<FVFXForgeNiagaraNavItem>& Item, const FString& Query)
{
	Item->bMatches = Query.IsEmpty() || Item->Trail.Contains(Query) || Item->Kind.Contains(Query);
	for (const auto& Child : Item->Children) Item->bMatches = FilterItem(Child, Query) || Item->bMatches;
	if (!Query.IsEmpty() && Item->bMatches) Tree->SetItemExpansion(Item, true);
	return Item->bMatches;
}

void SVFXForgeNiagaraNavigator::Filter()
{
	VisibleRoots.Reset();
	const FString Query = Search->GetText().ToString().TrimStartAndEnd();
	for (const auto& Root : Roots) if (FilterItem(Root, Query)) VisibleRoots.Add(Root);
	Tree->RequestTreeRefresh();
	if (VisibleRoots.IsEmpty()) Status->SetText(FText::FromString(TEXT("No matching entries. Clear search or activate a Niagara System.")));
	else Status->SetText(FText::FromString(FString::Printf(TEXT("%d stack entries%s · Double-click branches; emitters frame Preview"), Count,
		bTruncated ? TEXT(" (scan limit reached)") : TEXT(""))));
}

void SVFXForgeNiagaraNavigator::GetItemChildren(TSharedPtr<FVFXForgeNiagaraNavItem> Item, TArray<TSharedPtr<FVFXForgeNiagaraNavItem>>& Out) const
{
	if (Item) for (const auto& Child : Item->Children) if (Child->bMatches) Out.Add(Child);
}

TSharedRef<ITableRow> SVFXForgeNiagaraNavigator::Row(TSharedPtr<FVFXForgeNiagaraNavItem> Item, const TSharedRef<STableViewBase>& Owner)
{
	auto TableRow = SNew(STableRow<TSharedPtr<FVFXForgeNiagaraNavItem>>, Owner).Style(&RowStyleForKind(Item->Kind)).Padding(FMargin(2,5)).ToolTipText(FText::FromString(Item->Trail));
	TableRow->SetContent(SNew(SBorder).BorderImage(FAppStyle::GetBrush(TEXT("NoBrush"))).Padding(0)
		.ColorAndOpacity_Lambda([this, Item]() { return FLinearColor(1.f,1.f,1.f,SoloRowOpacity(Item->EmitterId)); })
		[ SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1).Padding(5,0,0,0)
		[
			SNew(STextBlock).ColorAndOpacity(AccentForKind(Item->Kind)).Text_Lambda([Item]()
			{
				const FString Prefix = Item->Order == INDEX_NONE ? FString() : FString::Printf(TEXT("%02d  "), Item->Order);
				const bool bOff = Live(*Item) && (!Item->Entry->GetIsEnabled() || !Item->Entry->GetOwnerIsEnabled());
				return FText::FromString(Prefix + Item->Name + (Item->bHidden ? TEXT(" [hidden]") : TEXT("")) + (bOff ? TEXT(" [off]") : TEXT("")));
			}).OverflowPolicy(ETextOverflowPolicy::Ellipsis).HighlightText_Lambda([this]() { return Search->GetText(); })
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(6,0)
		[ SNew(SBorder).BorderImage(FAppStyle::GetBrush(TEXT("WhiteBrush")))
			.BorderBackgroundColor(FLinearColor(0.05f,0.32f,0.22f)).Padding(FMargin(5,1))
			.Visibility_Lambda([this, Item]() { return Item->Kind == TEXT("Emitter") && IsEmitterSoloed(Item->EmitterId) ? EVisibility::Visible : EVisibility::Collapsed; })
			[ SNew(STextBlock).Text(FText::FromString(TEXT("SOLO"))).ColorAndOpacity(FLinearColor(0.65f,1.f,0.75f)) ] ]
		+ SHorizontalBox::Slot().AutoWidth().Padding(8,0)
		[ SNew(STextBlock).Text(FText::FromString(Item->Kind)).ColorAndOpacity(AccentForKind(Item->Kind)) ] ]);
	return TableRow;
}

TSharedPtr<SWidget> SVFXForgeNiagaraNavigator::ContextMenu()
{
	if (!Tree.IsValid()) return nullptr;
	const auto Selection = Tree->GetSelectedItems();
	TWeakPtr<SVFXForgeNiagaraNavigator> WeakNavigator = SharedThis(this);
	FMenuBuilder Menu(true, nullptr);
	Menu.AddMenuEntry(FText::FromString(TEXT("Collapse All")), FText::FromString(TEXT("Collapse every FX Nia Pro branch")), FSlateIcon(),
		FUIAction(FExecuteAction::CreateLambda([WeakNavigator]() { if (auto Panel = WeakNavigator.Pin()) Panel->CollapseBranches(); })));
	if (Selection.Num() == 1 && !Selection[0]->EmitterId.IsEmpty())
	{
		const FString KeepId = Selection[0]->EmitterId;
		Menu.AddMenuEntry(FText::FromString(TEXT("Collapse Others")), FText::FromString(TEXT("Keep this emitter's branch; collapse the others")), FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([WeakNavigator, KeepId]() { if (auto Panel = WeakNavigator.Pin()) Panel->CollapseBranches(KeepId); })));
	}
	if (Selection.IsEmpty()) return Menu.MakeWidget();
	Menu.AddMenuSeparator();
	if (Selection.Num() == 1 && Selection[0]->Kind == TEXT("Emitter") && Live(*Selection[0]))
	{
		const auto EmitterItem = Selection[0];
		const bool bSoloed = IsEmitterSoloed(EmitterItem->EmitterId);
		Menu.AddMenuEntry(FText::FromString(bSoloed ? TEXT("Unsolo (Show All Emitters)") : TEXT("Solo Emitter")),
			FText::FromString(bSoloed ? TEXT("Restore the full system preview") : TEXT("Preview only this emitter")), FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([WeakNavigator, EmitterItem]()
			{
				if (auto Panel = WeakNavigator.Pin()) Panel->ToggleEmitterSolo(EmitterItem);
			})));
		Menu.AddMenuSeparator();
	}
	Menu.AddMenuEntry(FText::FromString(TEXT("Copy Context")), FText::FromString(TEXT("Copy selected Niagara entries")), FSlateIcon(),
		FUIAction(FExecuteAction::CreateLambda([WeakNavigator]() { if (auto Panel = WeakNavigator.Pin()) Panel->CopyContext(); })));
	Menu.AddMenuEntry(FText::FromString(TEXT("Copy System Reference")), FText::FromString(TEXT("Copy the Niagara System asset path")), FSlateIcon(),
		FUIAction(FExecuteAction::CreateLambda([WeakNavigator]() { if (auto Panel = WeakNavigator.Pin()) Panel->CopyReference(); })));
	return Menu.MakeWidget();
}

bool SVFXForgeNiagaraNavigator::HasSoloEmitter() const
{
	if (auto VM = ViewModel.Pin())
		for (const auto& Emitter : VM->GetEmitterHandleViewModels())
			if (Emitter->GetIsIsolated()) return true;
	return false;
}

float SVFXForgeNiagaraNavigator::SoloRowOpacity(const FString& EmitterId) const
{
	return !EmitterId.IsEmpty() && HasSoloEmitter() && !IsEmitterSoloed(EmitterId) ? 0.4f : 1.f;
}

FReply SVFXForgeNiagaraNavigator::ClearSolo()
{
	if (bAutoSync && ActiveSystem() != System.Get()) return FReply::Handled();
	if (auto VM = ViewModel.Pin())
	{
		VM->IsolateEmitters(TArray<FGuid>());
		Status->SetText(FText::FromString(TEXT("Solo off: preview isolation cleared; emitter enable states unchanged.")));
	}
	return FReply::Handled();
}

bool SVFXForgeNiagaraNavigator::IsEmitterSoloed(const FString& EmitterId) const
{
	if (auto VM = ViewModel.Pin())
		for (const auto& Emitter : VM->GetEmitterHandleViewModels())
			if (Emitter->GetId().ToString() == EmitterId) return Emitter->GetIsIsolated();
	return false;
}

void SVFXForgeNiagaraNavigator::ToggleEmitterSolo(const TSharedPtr<FVFXForgeNiagaraNavItem>& Item)
{
	if (!Item.IsValid() || Item->Kind != TEXT("Emitter") || !Live(*Item) || (bAutoSync && ActiveSystem() != System.Get())) return;
	if (auto VM = ViewModel.Pin())
		for (const auto& Emitter : VM->GetEmitterHandleViewModels())
			if (Emitter->GetId().ToString() == Item->EmitterId)
			{
				const bool bWasSoloed = Emitter->GetIsIsolated();
				TArray<FGuid> SoloIds;
				if (!bWasSoloed) SoloIds.Add(Emitter->GetId());
				VM->IsolateEmitters(SoloIds);
				Status->SetText(FText::FromString(bWasSoloed ? TEXT("Solo off: all emitters visible.") : TEXT("Solo on: previewing selected emitter.")));
				return;
			}
}

void SVFXForgeNiagaraNavigator::FocusEmitterPreview(const TSharedPtr<FVFXForgeNiagaraNavItem>& Item)
{
	if (!Item.IsValid() || Item->Kind != TEXT("Emitter") || (bAutoSync && ActiveSystem() != System.Get())) return;
	const auto VM = ViewModel.Pin();
	UNiagaraComponent* Preview = VM.IsValid() ? VM->GetPreviewComponent() : nullptr;
	const auto Controller = Preview ? Preview->GetSystemInstanceController() : nullptr;
	FNiagaraSystemInstance* SystemInstance = Controller.IsValid() && Controller->IsSolo() ? Controller->GetSoloSystemInstance() : nullptr;
	if (!SystemInstance)
	{
		Status->SetText(FText::FromString(TEXT("Preview is not simulating; emitter bounds are unavailable.")));
		return;
	}
	for (const auto& Emitter : SystemInstance->GetEmitters())
	{
		if (Emitter->GetEmitterHandle().GetId().ToString() != Item->EmitterId) continue;
		FBox Bounds = Emitter->GetBounds();
		if (!Bounds.IsValid) Bounds = Controller->GetEmitterFixedBounds(Emitter->GetEmitterHandle().GetName());
		if (!Bounds.IsValid)
		{
			Status->SetText(FText::FromString(TEXT("This emitter has no valid bounds to frame yet.")));
			return;
		}
		if (Emitter->IsLocalSpace()) Bounds = Bounds.TransformBy(Preview->GetComponentTransform());
		for (FEditorViewportClient* Client : GEditor->GetAllViewportClients())
			if (Client && Client->GetWorld() == Preview->GetWorld())
			{
				Client->FocusViewportOnBox(Bounds.ExpandBy(20.0f));
				Status->SetText(FText::FromString(TEXT("Preview camera framed selected emitter.")));
				return;
			}
		Status->SetText(FText::FromString(TEXT("Niagara Preview viewport is not available.")));
		return;
	}
	Status->SetText(FText::FromString(TEXT("Emitter is not present in the current preview simulation.")));
}

void SVFXForgeNiagaraNavigator::HandleDoubleClick(TSharedPtr<FVFXForgeNiagaraNavItem> Item)
{
	if (!Item.IsValid()) return;
	Selected = Item;
	const bool bBranch = Item->Kind == TEXT("System") || Item->Kind == TEXT("Emitter") || Item->Kind == TEXT("Stage") || Item->Kind == TEXT("Module");
	if (bBranch && !Item->Children.IsEmpty()) Tree->SetItemExpansion(Item, !Tree->IsItemExpanded(Item));
	if (Item->Kind == TEXT("Emitter")) FocusEmitterPreview(Item);
}

FString SVFXForgeNiagaraNavigator::DescribeCurve(UNiagaraDataInterfaceCurveBase* Curve)
{
	if (!Curve) return TEXT("Data interface (object properties not expanded)");
	TArray<UNiagaraDataInterfaceCurveBase::FCurveData> Channels;
	Curve->GetCurveData(Channels);
	FString Text = TEXT("Curve authored keys (not sampled runtime values)");
	for (int32 Channel = 0; Channel < FMath::Min(Channels.Num(), 4); ++Channel)
	{
		const auto& Data = Channels[Channel];
		if (!Data.Curve) continue;
		const auto& Keys = Data.Curve->GetConstRefOfKeys();
		Text += FString::Printf(TEXT("\n%s [%d keys; pre=%d post=%d]:"), *Data.Name.ToString(), Keys.Num(), int32(Data.Curve->PreInfinityExtrap), int32(Data.Curve->PostInfinityExtrap));
		for (int32 Index = 0; Index < FMath::Min(Keys.Num(), 4); ++Index)
		{
			const auto& Key = Keys[Index];
			const TCHAR* Interp = Key.InterpMode == RCIM_Linear ? TEXT("linear") : Key.InterpMode == RCIM_Constant ? TEXT("constant") : Key.InterpMode == RCIM_Cubic ? TEXT("cubic") : TEXT("none");
			Text += FString::Printf(TEXT(" (%g,%g,%s"), Key.Time, Key.Value, Interp);
			if (Key.InterpMode == RCIM_Cubic) Text += FString::Printf(TEXT(",in=%g,out=%g,weightMode=%d,inWeight=%g,outWeight=%g"), Key.ArriveTangent, Key.LeaveTangent, int32(Key.TangentWeightMode), Key.ArriveTangentWeight, Key.LeaveTangentWeight);
			Text += TEXT(")");
		}
		if (Keys.Num() > 4) Text += TEXT(" [keys truncated]");
	}
	if (Channels.Num() > 4) Text += TEXT(" [channels truncated]");
	return Text;
}

FString SVFXForgeNiagaraNavigator::DescribeInput(UNiagaraStackEntry* Entry)
{
	auto* Input = Cast<UNiagaraStackFunctionInput>(Entry);
	if (!Input || Input->IsFinalized()) return FString();
	using Mode = UNiagaraStackFunctionInput::EValueMode;
	FString Source, Value;
	switch (Input->GetValueMode())
	{
	case Mode::Local:
		Source = TEXT("Local value");
		if (auto Struct = Input->GetLocalValueStruct(); Struct.IsValid() && Struct->GetStruct())
		{
			if (Input->GetInputType().IsEnum())
			{
				const int32 EnumValue = *reinterpret_cast<const int32*>(Struct->GetStructMemory());
				Value = Input->GetInputType().GetEnum()->GetDisplayNameTextByValue(EnumValue).ToString() + FString::Printf(TEXT(" (%d)"), EnumValue);
			}
			else
			if (const auto* Type = Cast<UScriptStruct>(Struct->GetStruct()))
				Type->ExportText(Value, Struct->GetStructMemory(), nullptr, nullptr, PPF_None, nullptr);
		}
		break;
	case Mode::Linked:
		Source = TEXT("Linked parameter"); Value = Input->GetLinkedParameterValue().GetName().ToString();
		if (Value.StartsWith(TEXT("User.")))
		{
			bool bSupported = false;
			if (auto VM = Input->GetSystemViewModelPtr())
			{
				const auto Default = VFXForgeNiagaraValueCodec::ReadAssetDefault(VM->GetSystem().GetExposedParameters(), FNiagaraVariableBase(Input->GetInputType(), FName(*Value)), bSupported);
				if (bSupported)
				{
					FString Json;
					FJsonSerializer::Serialize(Default, TEXT(""), TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json));
					Value += TEXT(" = ") + Json + TEXT(" (asset default; runtime may override)");
				}
			}
			if (!bSupported) Value += TEXT(" (asset default unavailable)");
		}
		break;
	case Mode::Dynamic: Source = TEXT("Dynamic input"); if (auto* Node = Input->GetDynamicInputNode()) Value = Node->GetFunctionName(); break;
	case Mode::Data: Source = DescribeCurve(Cast<UNiagaraDataInterfaceCurveBase>(Input->GetDataValueObject())); break;
	case Mode::ObjectAsset: Source = TEXT("Object asset"); if (auto* Asset = Input->GetObjectAssetValue()) Value = Asset->GetPathName(); break;
	case Mode::Expression: Source = TEXT("Expression"); Value = Input->GetCustomExpressionText().ToString(); break;
	case Mode::DefaultFunction: Source = TEXT("Default function"); break;
	case Mode::InvalidOverride: Source = TEXT("Invalid override"); break;
	case Mode::UnsupportedDefault: Source = TEXT("Unsupported default (not evaluated)"); break;
	default: Source = TEXT("No readable value"); break;
	}
	return FString::Printf(TEXT("%s | %s%s\nType: %s%s"), *Source, *Value,
		Value.IsEmpty() ? TEXT("[inspect in Niagara]") : TEXT(""), *Input->GetInputType().GetName(),
		Input->IsStaticParameter() ? TEXT(" | Static switch") : TEXT(""));
}

FString SVFXForgeNiagaraNavigator::DescribeEmitter(const FVFXForgeNiagaraNavItem& Item)
{
	if (!Live(Item)) return FString();
	auto VM = Item.Entry->GetSystemViewModelPtr();
	if (!VM) return FString();
	for (const FNiagaraEmitterHandle& Handle : VM->GetSystem().GetEmitterHandles())
	{
		if (Handle.GetId().ToString() != Item.EmitterId) continue;
		if (const FVersionedNiagaraEmitterData* Data = Handle.GetInstance().GetEmitterData())
			return FString::Printf(TEXT("%s | SimTarget=%s | EmitterBounds=%s | SystemFixedBounds=%s"), *Handle.GetName().ToString(),
				*StaticEnum<ENiagaraSimTarget>()->GetNameStringByValue(int64(Data->SimTarget)),
				*StaticEnum<ENiagaraEmitterCalculateBoundMode>()->GetNameStringByValue(int64(Data->CalculateBoundsMode)), VM->GetSystem().bFixedBounds ? TEXT("true") : TEXT("false"));
		return Handle.GetName().ToString() + TEXT(" | emitter simulation metadata unavailable");
	}
	return FString();
}

TSharedPtr<FJsonObject> SVFXForgeNiagaraNavigator::DescribeItem(const FVFXForgeNiagaraNavItem& Item)
{
	auto Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("name"), Item.Name);
	Result->SetStringField(TEXT("kind"), Item.Kind);
	Result->SetStringField(TEXT("path"), Item.Trail);
	Result->SetStringField(TEXT("emitter_handle_id"), Item.EmitterId);
	Result->SetStringField(TEXT("emitter_summary"), DescribeEmitter(Item));
	Result->SetStringField(TEXT("stage"), Item.Stage);
	Result->SetStringField(TEXT("module_guid"), Item.ModuleId);
	if (Item.Order != INDEX_NONE) Result->SetNumberField(TEXT("stack_order_1_based"), Item.Order);
	Result->SetBoolField(TEXT("live"), Live(Item));
	Result->SetBoolField(TEXT("hidden_in_stack"), Item.bHidden);
	if (Live(Item))
	{
		Result->SetStringField(TEXT("entry_key"), Item.Entry->GetStackEditorDataKey());
		Result->SetBoolField(TEXT("enabled"), Item.Entry->GetIsEnabled());
		Result->SetBoolField(TEXT("owner_enabled"), Item.Entry->GetOwnerIsEnabled());
		Result->SetStringField(TEXT("description"), Item.Entry->GetTooltipText().ToString());
		const FString Input = DescribeInput(Item.Entry.Get());
		if (!Input.IsEmpty()) Result->SetStringField(TEXT("input_value_source"), Input);
		if (auto* FunctionInput = Cast<UNiagaraStackFunctionInput>(Item.Entry.Get()))
		{
			if (FunctionInput->GetHasVisibleCondition())
				Result->SetBoolField(TEXT("visible_condition"), FunctionInput->GetVisibleConditionEnabled());
			if (FunctionInput->GetHasEditCondition())
				Result->SetBoolField(TEXT("edit_condition"), FunctionInput->GetEditConditionEnabled());
		}
		if (UObject* Asset = Item.Entry->GetExternalAsset()) Result->SetStringField(TEXT("script_or_asset"), Asset->GetPathName());
	}
	return Result;
}

void SVFXForgeNiagaraNavigator::Select(TSharedPtr<FVFXForgeNiagaraNavItem> Item, ESelectInfo::Type Info)
{
	if (Info != ESelectInfo::Direct)
	{
		Poll(0,0);
		bPreferTreeSelection = true;
	}
	Selected = Item;
	if (Info != ESelectInfo::Direct && Item.IsValid() && Item->Kind == TEXT("Input"))
	{
		Status->SetText(FText::FromString(TEXT("Input selected. Right-click for context.")));
		return;
	}
	if (Info != ESelectInfo::Direct && Item.IsValid() && !Item->bHidden)
	{
		Focus();
		// Keep multi-selection copy owned by the Navigator after our own native selection update.
		Poll(0,0);
		bPreferTreeSelection = true;
	}
}

FReply SVFXForgeNiagaraNavigator::Focus()
{
	TGuardValue<bool> RoutingGuard(bRoutingFocus, true);
	if (ActiveSystem() != System.Get() || !Selected.IsValid() || !Live(*Selected) || !ViewModel.IsValid())
	{
		Status->SetText(FText::FromString(TEXT("Select a current entry in the active Niagara System. Refresh after stack changes.")));
		return FReply::Handled();
	}
	auto VM = ViewModel.Pin();
	if (Selected->bHidden)
	{
		Status->SetText(FText::FromString(TEXT("Hidden entry: inspection only. Select its visible parent module to focus.")));
		return FReply::Handled();
	}
	// Select the owning module so Details shows its complete input layout, not an orphan input.
	UNiagaraStackEntry* Target = Selected->Entry.Get();
	if (Selected->Kind == TEXT("Input"))
	{
		TFunction<void(const TSharedPtr<FVFXForgeNiagaraNavItem>&)> FindModule = [&](const auto& Item)
		{
			if (Item->Kind == TEXT("Module") && Item->EmitterId == Selected->EmitterId && Item->ModuleId == Selected->ModuleId && Live(*Item)) Target = Item->Entry.Get();
			for (const auto& Child : Item->Children) FindModule(Child);
		};
		for (const auto& Root : Roots) FindModule(Root);
	}
	VM->GetSelectionViewModel()->UpdateSelectedEntries({ Target }, {}, true);
	FNiagaraStackEntrySelectionConfig Config;
	Config.bScrollToAndExpand = true; Config.bSelectRow = true; Config.bPulse = true;
	Selected->Stack->SelectStackEntry(Target, Config);
	VM->GetSelectionViewModel()->GetSelectionStackViewModel()->SelectStackEntry(Selected->Entry.Get(), Config);
	Status->SetText(FText::FromString(TEXT("Focus requested in Niagara stack.")));
	Poll(0,0); // Consume our native selection change without replacing the Navigator's input/multi-selection.
	return FReply::Handled();
}

FReply SVFXForgeNiagaraNavigator::CopyReference()
{
	Poll(0,0);
	if (System.IsValid())
	{
		FPlatformApplicationMisc::ClipboardCopy(*FString::Printf(TEXT("NiagaraSystem'%s'"), *System->GetPathName()));
		Status->SetText(FText::FromString(TEXT("Niagara System reference copied.")));
	}
	return FReply::Handled();
}

FReply SVFXForgeNiagaraNavigator::CopyContext()
{
	Poll(0,0);
	TArray<TSharedPtr<FVFXForgeNiagaraNavItem>> Selection;
	TArray<UNiagaraStackEntry*> NativeSelection;
	if (auto VM = ViewModel.Pin()) VM->GetSelectionViewModel()->GetSelectedEntries(NativeSelection);
	if (bPreferTreeSelection) Selection = Tree->GetSelectedItems();
	else
	{
		TFunction<void(const TSharedPtr<FVFXForgeNiagaraNavItem>&)> Find = [&](const auto& Item)
		{
			if (NativeSelection.Contains(Item->Entry.Get())) Selection.Add(Item);
			for (const auto& Child : Item->Children) Find(Child);
		};
		for (const auto& Root : Roots) Find(Root);
		if (NativeSelection.IsEmpty()) Selection = Tree->GetSelectedItems();
	}
	Selection.RemoveAll([](const auto& Item) { return !Item || !Live(*Item); });
	if (!System.IsValid() || Selection.IsEmpty())
	{
		Status->SetText(FText::FromString(TEXT("Select current entries in Niagara or this tree; Refresh if selection is unavailable.")));
		return FReply::Handled();
	}
	FString Text = FString::Printf(TEXT("Forge | Niagara | %s (%d selected)\nAsset: %s\nScope: selected entries/region; interpret my accompanying question. Editor snapshot, not runtime values or change history.\n"),
		Selection.Num() > 1 ? TEXT("region") : TEXT("entry"), Selection.Num(), *System->GetPathName());
	int32 InputCount = 0;
	bool bLimited = Selection.Num() > 64 || bTruncated;
	TSet<UNiagaraStackEntry*> CopiedInputs;
	TFunction<void(const TSharedPtr<FVFXForgeNiagaraNavItem>&)> Inputs = [&](const auto& Item)
	{
		if (Item->Kind == TEXT("Input") && Live(*Item) && !CopiedInputs.Contains(Item->Entry.Get()))
		{
			if (InputCount >= 24) { bLimited = true; return; }
			CopiedInputs.Add(Item->Entry.Get()); ++InputCount;
			FString Value = DescribeInput(Item->Entry.Get()); Value.ReplaceInline(TEXT("\n"), TEXT(" | "));
			if (auto* Input = Cast<UNiagaraStackFunctionInput>(Item->Entry.Get()))
			{
				if (Input->GetHasVisibleCondition() && !Input->GetVisibleConditionEnabled()) Value += TEXT(" | hidden by condition");
				if (Input->GetHasEditCondition() && !Input->GetEditConditionEnabled()) Value += TEXT(" | disabled by condition");
			}
			const int32 Limit = Cast<UNiagaraStackFunctionInput>(Item->Entry.Get())->GetValueMode() == UNiagaraStackFunctionInput::EValueMode::Data ? 1200 : 240;
			Text += TEXT("  ") + Item->Trail + (Item->bHidden ? TEXT(" [hidden in stack]") : TEXT("")) + TEXT(": ") + Value.Left(Limit) + (Value.Len() > Limit ? TEXT(" [truncated]") : TEXT("")) + TEXT("\n");
		}
		for (const auto& Child : Item->Children) Inputs(Child);
	};
	for (int32 Index = 0; Index < FMath::Min(Selection.Num(),64); ++Index)
	{
		const auto& Item = Selection[Index];
		Text += FString::Printf(TEXT("- %s | %s | %s\n  emitter=%s; module=%s; key=%s\n"), *Item->Trail, *Item->Kind,
			Item->Entry->GetIsEnabled() && Item->Entry->GetOwnerIsEnabled() ? TEXT("enabled") : TEXT("off"),
			*Item->EmitterId, *Item->ModuleId, *Item->Entry->GetStackEditorDataKey());
		const FString EmitterSummary = DescribeEmitter(*Item);
		if (!EmitterSummary.IsEmpty()) Text += TEXT("  ") + EmitterSummary + TEXT("\n");
		if (Item->Order != INDEX_NONE) Text += FString::Printf(TEXT("  stage=%s; order=%d\n"), *Item->Stage, Item->Order);
		// Whole emitter/stage selection stays compact; the agent can inspect it by identity.
		if (Item->Kind == TEXT("Module") || Item->Kind == TEXT("Input")) Inputs(Item);
	}
	if (bLimited) Text += TEXT("[Limited: 64 selected entries / 24 input previews. Inspect live asset for full details.]\n");
	if (!bPreferTreeSelection && NativeSelection.Num() > Selection.Num()) Text += TEXT("[Some native selections are not represented; Refresh or select specific stack entries.]\n");
	FPlatformApplicationMisc::ClipboardCopy(*Text);
	Status->SetText(FText::FromString(FString::Printf(TEXT("Copied %d selected entries. Add your question when pasting."), Selection.Num())));
	return FReply::Handled();
}
