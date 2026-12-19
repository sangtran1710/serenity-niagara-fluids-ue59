#include "SVFXForgeVfxWorkspace.h"
#include "VFXForgeFrameReview.h"
#include "VFXForgeReviewStyle.h"
#include "VFXForgeSubsystem.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "Editor.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"

using namespace VFXForgeReviewStyle;
namespace
{
FString Text(const TSharedPtr<FJsonObject>& O,const TCHAR* Key){FString S;if(O)O->TryGetStringField(Key,S);return S;}
const TArray<TSharedPtr<FJsonValue>>& Array(const TSharedPtr<FJsonObject>& O,const TCHAR* Key)
{
    static const TArray<TSharedPtr<FJsonValue>> Empty;const TArray<TSharedPtr<FJsonValue>>* Values=nullptr;
    return O&&O->TryGetArrayField(Key,Values)?*Values:Empty;
}
TSharedRef<SWidget> Label(const FString& S,bool Subdued=false)
{
    return SNew(STextBlock).Text(FText::FromString(S)).AutoWrapText(true)
        .ColorAndOpacity(Subdued?FSlateColor::UseSubduedForeground():FSlateColor::UseForeground());
}
void Row(const TSharedPtr<SVerticalBox>& Rows,const FString& Name,const FString& Value)
{
    Rows->AddSlot().AutoHeight().Padding(0,3)[SNew(SHorizontalBox)
        +SHorizontalBox::Slot().AutoWidth().Padding(0,0,10,0)[SNew(SBox).WidthOverride(88)[Label(Name,true)]]
        +SHorizontalBox::Slot().FillWidth(1)[Label(Value)]];
}
}

FString SVFXForgeVfxWorkspace::DescribeValue(const TSharedPtr<FJsonObject>& Input)
{
    if(!Input)return TEXT("Unknown");const TSharedPtr<FJsonObject>* R=nullptr;
    if(!Input->TryGetObjectField(TEXT("resolution"),R))return TEXT("Unknown");
    const FString Kind=Text(*R,TEXT("kind"));
    if(Kind==TEXT("constant"))
    {
        double N;if((*R)->TryGetNumberField(TEXT("value"),N))return FString::Printf(TEXT("%.3g"),N);
        bool B;if((*R)->TryGetBoolField(TEXT("value"),B))return B?TEXT("Yes"):TEXT("No");
    }
    if(Kind==TEXT("range"))
    {
        double Lo,Hi;if((*R)->TryGetNumberField(TEXT("min"),Lo)&&(*R)->TryGetNumberField(TEXT("max"),Hi))return FString::Printf(TEXT("%.3g – %.3g"),Lo,Hi);
    }
    if(Kind==TEXT("curve"))return TEXT("Curve");
    if(Kind==TEXT("expression"))return TEXT("Dynamic · inspect in Niagara");
    return TEXT("Unknown · runtime or unresolved");
}

void SVFXForgeVfxWorkspace::SyncContext()
{
    auto* C=VFXForgeFrameReview::ContextComponent();auto* S=C?C->GetAsset():nullptr;
    const FString Path=S?S->GetPathName():FString();
    if(ContextSystem.Get()==S&&ContextPath==Path)return;
    ContextSystem=S;ContextPath=Path;
    // Never display the previous effect's measurements under a different selection.
    if(InspectionRows)InspectionRows->ClearChildren();if(CheckRows)CheckRows->ClearChildren();
    InspectStatus=TEXT("Read authored values for this effect.");CheckStatus=TEXT("Not checked");
}
void SVFXForgeVfxWorkspace::Tick(const FGeometry& G,double Time,float Delta)
{
    SCompoundWidget::Tick(G,Time,Delta);SyncContext();
}

FReply SVFXForgeVfxWorkspace::Refresh(bool Validate)
{
    SyncContext();auto Rows=Validate?CheckRows:InspectionRows;Rows->ClearChildren();
    FString& Status=Validate?CheckStatus:InspectStatus;
    if(!ContextSystem.IsValid()){Status=TEXT("Select a level Niagara actor.");return FReply::Handled();}
    auto* Subsystem=GEditor?GEditor->GetEditorSubsystem<UVFXForgeSubsystem>():nullptr;
    if(!Subsystem){Status=TEXT("Forge tools unavailable.");return FReply::Handled();}
    auto Input=MakeShared<FJsonObject>();Input->SetStringField(TEXT("asset_path"),ContextPath);
    if(!Validate){Input->SetStringField(TEXT("view"),TEXT("resolved"));Input->SetNumberField(TEXT("max_modules"),500);Input->SetNumberField(TEXT("max_inputs_per_module"),200);}
    TSharedPtr<FJsonObject> Result;
    if(!Subsystem->GetToolRegistry().ExecuteTool(Validate?TEXT("VFXReview"):TEXT("Niagara"),Validate?TEXT("get_niagara_compile_diagnostics"):TEXT("get_niagara_module_inputs"),Input,Result))
    {
        Status=Text(Result,TEXT("error_message"));if(Status.IsEmpty())Status=TEXT("Inspection unavailable; no result inferred.");return FReply::Handled();
    }
    if(Validate)
    {
        bool Passed=false,Complete=false,Pending=false;
        Result->TryGetBoolField(TEXT("technical_validation_passed"),Passed);Result->TryGetBoolField(TEXT("stack_validation_complete"),Complete);Result->TryGetBoolField(TEXT("outstanding_compilation"),Pending);
        Status=Pending?TEXT("Compilation pending"):(Passed&&Complete?TEXT("Technical checks passed"):(Complete?TEXT("Findings need review"):TEXT("Inspection incomplete")));
        double Errors=0,Warnings=0;const bool StackCounts=Result->TryGetNumberField(TEXT("stack_error_count"),Errors)&&Result->TryGetNumberField(TEXT("stack_warning_count"),Warnings);
        Row(Rows,TEXT("Stack"),Complete&&StackCounts?FString::Printf(TEXT("%.0f errors · %.0f warnings"),Errors,Warnings):TEXT("Unknown"));
        double ScriptErrors=0,ScriptWarnings=0;const bool ScriptCounts=Result->TryGetNumberField(TEXT("error_script_count"),ScriptErrors)&&Result->TryGetNumberField(TEXT("warning_script_count"),ScriptWarnings);
        Row(Rows,TEXT("Scripts"),ScriptCounts?FString::Printf(TEXT("%.0f errors · %.0f warnings"),ScriptErrors,ScriptWarnings):TEXT("Unknown"));
        const TSharedPtr<FJsonObject>* Stack=nullptr;
        if(Result->TryGetObjectField(TEXT("stack_validation"),Stack))for(const auto& V:Array(*Stack,TEXT("issues")))
        {
            const auto Issue=V->AsObject();const FString Severity=Text(Issue,TEXT("severity"));if(Severity==TEXT("info"))continue;
            Row(Rows,Severity,Text(Issue,TEXT("emitter_name"))+TEXT(" · ")+Text(Issue,TEXT("short_text")));
        }
        Row(Rows,TEXT("Art / perf"),TEXT("Not certified by these checks"));
    }
    else
    {
        bool Truncated=false;Result->TryGetBoolField(TEXT("modules_truncated"),Truncated);
        Status=Truncated?TEXT("Partial data · open Niagara"):TEXT("Configured inputs · active paths need Niagara");
        for(const auto& V:Array(Result,TEXT("emitters")))
        {
            auto E=V->AsObject();bool Enabled=false;E->TryGetBoolField(TEXT("enabled"),Enabled);
            auto Fields=SNew(SVerticalBox);Row(Fields,TEXT("State"),Enabled?TEXT("Enabled"):TEXT("Disabled"));
            bool Found=false;TMap<FString,TArray<FString>> Values;TArray<FString> FieldOrder;
            for(const auto& StageV:Array(E,TEXT("stages")))for(const auto& ModuleV:Array(StageV->AsObject(),TEXT("modules")))
            {
                auto M=ModuleV->AsObject();bool Active=false;M->TryGetBoolField(TEXT("enabled"),Active);if(!Active)continue;
                for(const auto& IV:Array(M,TEXT("inputs")))
                {
                    auto I=IV->AsObject();bool Hidden=false;if(I->TryGetBoolField(TEXT("is_hidden_in_stack"),Hidden)&&Hidden)continue;
                    const FString Name=Text(I,TEXT("name"));FString Caption,Units;
                    if(Name==TEXT("Module.Spawn Count"))Caption=TEXT("Burst");
                    else if(Name==TEXT("Module.SpawnRate")){Caption=TEXT("Rate");Units=TEXT(" /s");}
                    else if((Name==TEXT("Module.Particles.Lifetime")||Name==TEXT("Module.Lifetime"))&&Text(StageV->AsObject(),TEXT("stage"))==TEXT("ParticleSpawn")){Caption=TEXT("Lifetime");Units=TEXT(" s");}
                    else if(Name==TEXT("Module.Velocity Speed")){Caption=TEXT("Speed");Units=TEXT(" cm/s");}
                    else continue;
                    Found=true;bool InputsTruncated=false;M->TryGetBoolField(TEXT("inputs_truncated"),InputsTruncated);if(InputsTruncated)Status=TEXT("Partial authored data · input limit reached");
                    if(!Values.Contains(Caption))FieldOrder.Add(Caption);
                    const FString Value=DescribeValue(I);Values.FindOrAdd(Caption).Add(Value+(Value.StartsWith(TEXT("Unknown"))||Value.StartsWith(TEXT("Dynamic"))||Value==TEXT("Curve")?FString():Units));
                }
            }
            for(const auto& Caption:FieldOrder)
            {
                const auto& Writers=Values[Caption];Row(Fields,Caption,Writers.Num()==1?Writers[0]:FString::Printf(TEXT("%d writers · open Niagara"),Writers.Num()));
            }
            if(!Found)Row(Fields,TEXT("Inputs"),TEXT("No supported summary · open Niagara"));
            Rows->AddSlot().AutoHeight().Padding(0,0,0,Gap)[Section(*Text(E,TEXT("name")),Fields)];
        }
    }
    return FReply::Handled();
}

TSharedRef<SWidget> SVFXForgeVfxWorkspace::DataPage(bool Validate)
{
    auto Rows=SNew(SVerticalBox);if(Validate)CheckRows=Rows;else InspectionRows=Rows;
    return SNew(SVerticalBox)
        +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,10)[SNew(SBox).HeightOverride(ControlHeight)[SNew(SButton).ButtonStyle(&VFXForgeReviewStyle::Button()).HAlign(HAlign_Center).Text(FText::FromString(Validate?TEXT("Run stack checks"):TEXT("Read emitter values"))).IsEnabled_Lambda([this]{return ContextSystem.IsValid();}).OnClicked_Lambda([this,Validate]{return Refresh(Validate);})]]
        +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,10)[SNew(STextBlock).Text_Lambda([this,Validate]{return FText::FromString(Validate?CheckStatus:InspectStatus);}).AutoWrapText(true).ColorAndOpacity(FSlateColor::UseSubduedForeground())]
        +SVerticalBox::Slot().AutoHeight()[Rows];
}
void SVFXForgeVfxWorkspace::Construct(const FArguments&)
{
    auto Tabs=SNew(SHorizontalBox);const TCHAR* Titles[]={TEXT("Review"),TEXT("Inspect"),TEXT("Validate")};
    const TCHAR* Icons[]={TEXT("Icons.Play"),TEXT("Icons.Search"),TEXT("Icons.Check")};
    for(int32 Index=0;Index<3;++Index)Tabs->AddSlot().FillWidth(1).Padding(Index?Gap:0,0,0,0)
        [SNew(SBox).HeightOverride(ControlHeight)[SNew(SBorder).Padding(0).BorderImage_Lambda([this,Index]{return Tab(ActiveSection==Index);})
        [SNew(SButton).ButtonStyle(&TabButton()).HAlign(HAlign_Center).ContentPadding(FMargin(2,4))
        .ToolTipText(FText::FromString(Titles[Index]))
        .OnClicked_Lambda([this,Index]{ActiveSection=Index;return FReply::Handled();})
        [SNew(SHorizontalBox)
            +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,6,0)
            [SNew(SBox).WidthOverride(14).HeightOverride(14).Visibility_Lambda([this]{return GetCachedGeometry().GetLocalSize().X>=480?EVisibility::Visible:EVisibility::Collapsed;})
                [SNew(SImage).Image(FAppStyle::GetBrush(Icons[Index])).ColorAndOpacity(FStyleColors::Foreground)]]
            +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(STextBlock).Font(Font(10)).Text(FText::FromString(Titles[Index]))]]]]];
    ChildSlot[SNew(SBorder).BorderImage(Background()).Padding(0)[SNew(SVerticalBox)
        +SVerticalBox::Slot().AutoHeight()[SNew(SBorder).BorderImage(Background()).Padding(12)[SNew(SVerticalBox)
            +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)[SNew(STextBlock).Text_Lambda([this]{return FText::FromString(ContextSystem.IsValid()?ContextSystem->GetName():TEXT("Select a level Niagara actor"));}).OverflowPolicy(ETextOverflowPolicy::Ellipsis).ToolTipText_Lambda([this]{return FText::FromString(ContextPath);}).Font(Font(13,true))]
            +SVerticalBox::Slot().AutoHeight()[Tabs]]]
        +SVerticalBox::Slot().FillHeight(1)[SAssignNew(Pages,SWidgetSwitcher).WidgetIndex_Lambda([this]{return ActiveSection;})
            +SWidgetSwitcher::Slot()[VFXForgeFrameReview::MakePanel(false)]
            +SWidgetSwitcher::Slot()[SNew(SScrollBox)+SScrollBox::Slot().Padding(12)[DataPage(false)]]
            +SWidgetSwitcher::Slot()[SNew(SScrollBox)+SScrollBox::Slot().Padding(12)[DataPage(true)]]]]];
    SyncContext();
}
#if WITH_DEV_AUTOMATION_TESTS
void SVFXForgeVfxWorkspace::SectionForTests(int32 Index){ActiveSection=FMath::Clamp(Index,0,2);}
#endif
