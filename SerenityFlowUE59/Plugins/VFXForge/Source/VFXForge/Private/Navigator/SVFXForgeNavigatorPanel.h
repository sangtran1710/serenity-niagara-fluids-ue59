#pragma once

#include "CoreMinimal.h"
#include "Navigator/VFXForgeMaterialNavigator.h"
#include "Widgets/SCompoundWidget.h"

class SEditableTextBox;
class ITableRow;
class SListViewBase;
class STableViewBase;
class STextBlock;
class SWidgetSwitcher;
template <typename ItemType> class SListView;

struct FVFXForgeNavigatorListItem
{
	FString Category;
	int32 Count = 0;
	bool bIsHeader = false;
	TSharedPtr<FVFXForgeNavigatorTarget> Target;
};

class SVFXForgeNavigatorPanel final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVFXForgeNavigatorPanel) : _ContextAsset(nullptr) {}
		SLATE_ARGUMENT(UObject*, ContextAsset)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	UObject* GetContextAsset(FString& Error) const;
	TWeakObjectPtr<UObject> BoundAsset;
	bool bBoundContext = false;
	friend class FVFXForgeNavigatorPanelStateTest;
	friend class FVFXForgeMaterialFunctionNavigatorTest;
	friend class FVFXForgeNavigatorLayoutCaptureTest;
	FReply UseOpenMaterial();
	FReply FindTargets();
	FReply NavigateSelected();
	FReply NavigateBack();
	FReply NavigateForward();
	FReply ArrangeSelection();
	FReply CopyContext();
	FReply CopyAssetReference();
	TSharedPtr<SWidget> ContextMenu();
	FReply ToggleCategory(FString Category);
	FString GetDisplayName(const FVFXForgeNavigatorTarget& Target) const;
	FText GetSummary() const;
	FReply SetMode(int32 ModeIndex);
	void NavigateTo(const TSharedPtr<FVFXForgeNavigatorTarget>& Target, bool bRecordHistory);
	void OnTargetSelected(TSharedPtr<FVFXForgeNavigatorListItem> Item, ESelectInfo::Type SelectInfo);
	void OnTargetDoubleClicked(TSharedPtr<FVFXForgeNavigatorListItem> Item);
	TSharedRef<ITableRow> MakeTargetRow(TSharedPtr<FVFXForgeNavigatorListItem> Item, const TSharedRef<STableViewBase>& OwnerTable);
	EActiveTimerReturnType PollEditorContext(double CurrentTime, float DeltaTime);
	void RebuildGroupedTargets();
	void SyncGraphSelection();
	void ClearSelection();
	void RefreshLens();
	FString GetCategory(const FVFXForgeNavigatorTarget& Target) const;
	void SetStatus(const FString& Text, const FLinearColor& Color = FLinearColor::White);

	TSharedPtr<SEditableTextBox> AssetPathBox;
	TSharedPtr<SEditableTextBox> QueryBox;
	TSharedPtr<SListView<TSharedPtr<FVFXForgeNavigatorListItem>>> TargetList;
	TSharedPtr<STextBlock> StatusText;
	TSharedPtr<STextBlock> ContextText;
	TSharedPtr<STextBlock> LensTitleText;
	TSharedPtr<STextBlock> LensDetailsText;
	TSharedPtr<SWidgetSwitcher> ModeSwitcher;
	TArray<TSharedPtr<FVFXForgeNavigatorTarget>> Targets;
	TArray<TSharedPtr<FVFXForgeNavigatorListItem>> GroupedTargets;
	TSharedPtr<FVFXForgeNavigatorTarget> SelectedTarget;
	TArray<TSharedPtr<FVFXForgeNavigatorTarget>> History;
	int32 HistoryIndex = INDEX_NONE;
	FString LastMaterialPath;
	FString LastGraphSelectionKey;
	bool bAutoSync = true;
	TSet<FString> CollapsedCategories;
};
