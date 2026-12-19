#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class UNiagaraSystem;
class UNiagaraStackEntry;
class UNiagaraStackViewModel;
class FNiagaraSystemViewModel;
class SEditableTextBox;
class STextBlock;
class ITableRow;
class STableViewBase;
template<typename T> class STreeView;
class FJsonObject;

struct FVFXForgeNiagaraNavItem
{
	FString Name, Kind, Trail, EmitterId, Stage, ModuleId;
	int32 Order = INDEX_NONE;
	TWeakObjectPtr<UNiagaraStackEntry> Entry;
	TWeakObjectPtr<UNiagaraStackViewModel> Stack;
	TArray<TSharedPtr<FVFXForgeNiagaraNavItem>> Children;
	bool bMatches = true;
	bool bHidden = false;
};

/** Read-only learning/handoff view of the currently open Niagara System stack. */
class SVFXForgeNiagaraNavigator final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVFXForgeNiagaraNavigator) {}
	SLATE_END_ARGS()
	void Construct(const FArguments& Args);
	static FString DescribeInput(UNiagaraStackEntry* Entry);
	static FString DescribeEmitter(const FVFXForgeNiagaraNavItem& Item);
	static FString DescribeCurve(class UNiagaraDataInterfaceCurveBase* Curve);
	static TSharedPtr<FJsonObject> DescribeItem(const FVFXForgeNiagaraNavItem& Item);
private:
	friend class FVFXForgeNiagaraNavigatorTest;
	EActiveTimerReturnType Poll(double Time, float Delta);
	FReply Refresh();
	FReply Focus();
	FReply CopyContext();
	FReply CopyReference();
	TSharedPtr<SWidget> ContextMenu();
	bool IsEmitterSoloed(const FString& EmitterId) const;
	bool HasSoloEmitter() const;
	float SoloRowOpacity(const FString& EmitterId) const;
	FReply ClearSolo();
	void SyncNativeSelection(const TArray<UNiagaraStackEntry*>& Entries);
	void CollapseBranches(const FString& KeepEmitterId = FString());
	bool bRoutingFocus = false;
	void ToggleEmitterSolo(const TSharedPtr<FVFXForgeNiagaraNavItem>& Item);
	void FocusEmitterPreview(const TSharedPtr<FVFXForgeNiagaraNavItem>& Item);
	void HandleDoubleClick(TSharedPtr<FVFXForgeNiagaraNavItem> Item);
	void Rebuild();
	void Filter();
	bool FilterItem(const TSharedPtr<FVFXForgeNiagaraNavItem>& Item, const FString& Query);
	void Collect(UNiagaraStackEntry* Entry, const TSharedPtr<FVFXForgeNiagaraNavItem>& Parent, int32 Depth, bool bHidden = false);
	void Select(TSharedPtr<FVFXForgeNiagaraNavItem> Item, ESelectInfo::Type Info);
	void GetItemChildren(TSharedPtr<FVFXForgeNiagaraNavItem> Item, TArray<TSharedPtr<FVFXForgeNiagaraNavItem>>& Out) const;
	TSharedRef<ITableRow> Row(TSharedPtr<FVFXForgeNiagaraNavItem> Item, const TSharedRef<STableViewBase>& Owner);
	TWeakObjectPtr<UNiagaraSystem> System;
	TWeakPtr<FNiagaraSystemViewModel> ViewModel;
	TArray<TSharedPtr<FVFXForgeNiagaraNavItem>> Roots, VisibleRoots;
	TSharedPtr<FVFXForgeNiagaraNavItem> Selected;
	TSharedPtr<STreeView<TSharedPtr<FVFXForgeNiagaraNavItem>>> Tree;
	TSharedPtr<SEditableTextBox> Search;
	TSharedPtr<STextBlock> Context, Status;
	TSet<UNiagaraStackEntry*> Visited;
	int32 Count = 0;
	bool bTruncated = false;
	bool bAutoSync = true;
	FString LastNativeSelection;
	bool bPreferTreeSelection = false;
	bool bShowHidden = false;
};
