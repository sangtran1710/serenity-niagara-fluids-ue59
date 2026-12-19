#pragma once
#include "CoreMinimal.h"
#include "Styling/AppStyle.h"
#include "Styling/StyleColors.h"
#include "Styling/SlateTypes.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Brushes/SlateNoResource.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/SBoxPanel.h"

namespace VFXForgeReviewStyle
{
constexpr float ControlHeight=32.f;
constexpr float Gap=6.f;
inline FSlateColor Accent(){return FStyleColors::Foreground;}
inline FSlateFontInfo Font(float Size,bool Bold=false)
{
    auto F=FAppStyle::GetFontStyle(Bold?"BoldFont":"NormalFont");F.Size=Size;return F;
}
inline const FSlateBrush* Background()
{
    return FAppStyle::GetBrush("Brushes.Panel");
}
inline const FSlateBrush* Card()
{
    static const FSlateRoundedBoxBrush Brush(FStyleColors::Panel,7.f,FStyleColors::Input,1.f);return &Brush;
}
inline const FSlateBrush* Tab(bool Selected)
{
    static const FSlateRoundedBoxBrush Normal(FStyleColors::Dropdown,5.f,FStyleColors::Input,1.f);
    static const FSlateRoundedBoxBrush Active(FStyleColors::Select,5.f,FStyleColors::Primary,1.f);
    return Selected?static_cast<const FSlateBrush*>(&Active):&Normal;
}
inline const FButtonStyle& Button(bool Primary=false)
{
    static const FButtonStyle Normal=FButtonStyle(FAppStyle::Get().GetWidgetStyle<FButtonStyle>("Button"))
        .SetNormalPadding(FMargin(4,3)).SetPressedPadding(FMargin(4,3));
    static const FButtonStyle Highlight=FButtonStyle(FAppStyle::Get().GetWidgetStyle<FButtonStyle>("PrimaryButton"))
        .SetNormalPadding(FMargin(4,3)).SetPressedPadding(FMargin(4,3));
    return Primary?Highlight:Normal;
}
inline const FButtonStyle& TabButton()
{
    static const FButtonStyle Style=FButtonStyle(Button()).SetNormal(FSlateNoResource())
        .SetHovered(FSlateRoundedBoxBrush(FStyleColors::Hover,4.f))
        .SetPressed(FSlateRoundedBoxBrush(FStyleColors::Select,4.f))
        .SetNormalPadding(FMargin(0)).SetPressedPadding(FMargin(0));return Style;
}
inline TSharedRef<SWidget> Content(TAttribute<FText> Text,TAttribute<const FSlateBrush*> Icon,bool Primary=false)
{
    return SNew(SHorizontalBox)
        +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,6,0)
            [SNew(SBox).WidthOverride(Primary?18:14).HeightOverride(Primary?18:14)[SNew(SImage).Image(Icon).ColorAndOpacity(FSlateColor::UseForeground())]]
        +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(STextBlock).Text(Text).Font(Font(Primary?12:10,Primary))];
}
inline TSharedRef<SWidget> Section(const TCHAR* Title,const TSharedRef<SWidget>& Body)
{
    const FString Name(Title);const TCHAR* Icon=Name==TEXT("Playback")?TEXT("Icons.Play"):(Name==TEXT("Feedback")?TEXT("Icons.Comment"):TEXT("Icons.Details"));
    return SNew(SBorder).BorderImage(Card()).Padding(12)
        [SNew(SVerticalBox)
        +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)[SNew(SHorizontalBox)
            +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,8,0)[SNew(SBox).WidthOverride(18).HeightOverride(18)[SNew(SImage).Image(FAppStyle::GetBrush(Icon)).ColorAndOpacity(Accent())]]
            +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(STextBlock).Text(FText::FromString(Title)).Font(Font(12,true))]
            +SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(12,0,0,0)[SNew(SSeparator).SeparatorImage(FAppStyle::GetBrush("WhiteBrush")).Thickness(1.f).ColorAndOpacity(FStyleColors::Input)]]
        +SVerticalBox::Slot().AutoHeight()[Body]];
}
}
