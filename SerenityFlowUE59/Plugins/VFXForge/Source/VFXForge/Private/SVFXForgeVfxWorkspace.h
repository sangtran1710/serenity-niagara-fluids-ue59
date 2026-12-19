#pragma once
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Widgets/SCompoundWidget.h"

class FVFXForgeToolRegistry;
class UNiagaraSystem;

/** Artist workspace. Read-only tools are explicit; playback stays owned by Frame Review. */
class SVFXForgeVfxWorkspace final : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SVFXForgeVfxWorkspace){} SLATE_END_ARGS()
    void Construct(const FArguments&);
    virtual void Tick(const FGeometry&,double,float) override;
    static FString DescribeValue(const TSharedPtr<FJsonObject>& Input);
#if WITH_DEV_AUTOMATION_TESTS
    void SectionForTests(int32 Index);
    void RefreshForTests(bool Validate){Refresh(Validate);}
    int32 ActiveSectionForTests()const{return ActiveSection;}
    FString ContextForTests()const{return ContextPath;}
    FString CheckStatusForTests()const{return CheckStatus;}
#endif
private:
    int32 ActiveSection=0;
    FString ContextPath;
    FString InspectStatus=TEXT("Select a level Niagara actor."),CheckStatus=TEXT("Not checked");
    TSharedPtr<class SWidgetSwitcher> Pages;
    TSharedPtr<class SVerticalBox> InspectionRows,CheckRows;
    TWeakObjectPtr<UNiagaraSystem> ContextSystem;
    void SyncContext();
    FReply Refresh(bool Validate);
    TSharedRef<SWidget> DataPage(bool Validate);
};
