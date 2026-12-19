#include "SVFXForgeFrameReviewBook.h"
#include "VFXForgeFrameFeedback.h"
#include "VFXForgeReviewPng.h"
#include "VFXForgeReviewStyle.h"
#include "SourceArt/VFXForgeSourceArtGate.h"
#include "Brushes/SlateDynamicImageBrush.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Styling/AppStyle.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/SWindow.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Text/STextBlock.h"
#include "HAL/PlatformApplicationMisc.h"

using namespace VFXForgeFrameReviewBook;
namespace
{
TSharedPtr<FSlateDynamicImageBrush> Brush(const FString& Path,const FIntPoint& Max,FVector2D& Size,const FString& Hash)
{
    VFXForgeReviewPng::FDecoded I;bool Limit=false;if(!VFXForgeReviewPng::Decode(Path,I,Limit)||I.EncodedSHA256!=Hash)return nullptr;
    const double S=FMath::Min(1.,FMath::Min(double(Max.X)/I.Width,double(Max.Y)/I.Height));int32 W=FMath::Max(1,int32(I.Width*S)),H=FMath::Max(1,int32(I.Height*S));
    TArray<uint8> P;P.SetNumUninitialized(W*H*4);for(int32 y=0;y<H;++y)for(int32 x=0;x<W;++x){const int64 At=(int64(FMath::Min(I.Height-1,int32(y/S)))*I.Width+FMath::Min(I.Width-1,int32(x/S)))*4;FMemory::Memcpy(P.GetData()+(y*W+x)*4,I.Bgra.GetData()+At,4);}
    Size=FVector2D(I.Width,I.Height);return FSlateDynamicImageBrush::CreateWithImageData(FName(*FGuid::NewGuid().ToString()),FVector2D(W,H),P);
}
}

class SForgeAnnotationCanvas final : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SForgeAnnotationCanvas){} SLATE_ARGUMENT(FString,Path) SLATE_ARGUMENT(FString,Hash) SLATE_ARGUMENT(TArray<FMark>,Marks) SLATE_END_ARGS()
    TArray<FMark> Marks;EShape Tool=EShape::Arrow;
    void Construct(const FArguments& A){Marks=A._Marks;Image=Brush(A._Path,FIntPoint(2048,2048),Size,A._Hash);}
    bool Ready()const{return Image.IsValid();}
    void Undo(){if(!Marks.IsEmpty())Marks.Pop();Invalidate(EInvalidateWidgetReason::Paint);}
    void Clear(){Marks.Reset();Invalidate(EInvalidateWidgetReason::Paint);}
#if WITH_DEV_AUTOMATION_TESTS
    bool PointerStrokeForTests()
    {
        const auto G=FGeometry::MakeRoot(FVector2D(800,800),FSlateLayoutTransform(1.5f,FVector2D(50,80)));
        const double Scale=FMath::Min(800./Size.X,800./Size.Y);const auto Draw=Size*Scale,Offset=(FVector2D(800,800)-Draw)*.5;
        const FVector2D A(.2,.3),B(.7,.8);auto Start=G.LocalToAbsolute(Offset+A*Draw),End=G.LocalToAbsolute(Offset+B*Draw);
        TSet<FKey> Pressed;Pressed.Add(EKeys::LeftMouseButton);const auto Count=Marks.Num();Tool=EShape::Arrow;
        OnMouseButtonDown(G,FPointerEvent(0,Start,Start,Pressed,EKeys::LeftMouseButton,0,FModifierKeysState()));
        OnMouseMove(G,FPointerEvent(0,End,Start,Pressed,EKeys::Invalid,0,FModifierKeysState()));
        OnMouseButtonUp(G,FPointerEvent(0,End,End,{},EKeys::LeftMouseButton,0,FModifierKeysState()));
        return Marks.Num()==Count+1&&Marks.Last().A.Equals(A,1e-5)&&Marks.Last().B.Equals(B,1e-5);
    }
#endif
    virtual FVector2D ComputeDesiredSize(float)const override{return FVector2D(780,480);}
    virtual int32 OnPaint(const FPaintArgs&,const FGeometry& G,const FSlateRect&,FSlateWindowElementList& Out,int32 Layer,const FWidgetStyle&,bool)const override
    {
        if(!Image)return Layer;FVector2D Offset,Draw;Fit(G,Offset,Draw);
        FSlateDrawElement::MakeBox(Out,Layer,G.ToPaintGeometry(Draw,FSlateLayoutTransform(Offset)),Image.Get());
        TArray<FMark> All=Marks;if(Dragging)All.Add(Draft);
        for(int32 n=0;n<All.Num();++n)
        {
            TArray<FVector2D> Segments;Lines(All[n],Size,Segments);
            for(int32 s=0;s<Segments.Num();s+=2){TArray<FVector2D> Points={Offset+Segments[s]*Draw/Size,Offset+Segments[s+1]*Draw/Size};FSlateDrawElement::MakeLines(Out,Layer+1,G.ToPaintGeometry(),Points,ESlateDrawEffect::None,FLinearColor(0,.86f,1),true,2);}
            const auto Label=Offset+All[n].A*Draw;FSlateDrawElement::MakeText(Out,Layer+2,G.ToPaintGeometry(FVector2D(40,20),FSlateLayoutTransform(Label)),FString::FromInt(n+1),FAppStyle::GetFontStyle(TEXT("NormalFont")),ESlateDrawEffect::None,FLinearColor::White);
        }
        return Layer+2;
    }
    virtual FReply OnMouseButtonDown(const FGeometry& G,const FPointerEvent& E)override
    {
        if(!Image||E.GetEffectingButton()!=EKeys::LeftMouseButton||Marks.Num()>=32)return FReply::Unhandled();
        FVector2D Offset,Draw;Fit(G,Offset,Draw);const auto P=G.AbsoluteToLocal(E.GetScreenSpacePosition());if(P.X<Offset.X||P.Y<Offset.Y||P.X>Offset.X+Draw.X||P.Y>Offset.Y+Draw.Y)return FReply::Unhandled();
        Draft={};Draft.Shape=Tool;Draft.A=Draft.B=Point(G,E);Dragging=true;return FReply::Handled().CaptureMouse(SharedThis(this));
    }
    virtual FReply OnMouseMove(const FGeometry& G,const FPointerEvent& E)override{if(!Dragging)return FReply::Unhandled();Draft.B=Point(G,E);Invalidate(EInvalidateWidgetReason::Paint);return FReply::Handled();}
    virtual FReply OnMouseButtonUp(const FGeometry& G,const FPointerEvent& E)override
    {
        if(!Dragging||E.GetEffectingButton()!=EKeys::LeftMouseButton)return FReply::Unhandled();Draft.B=Point(G,E);if(((Draft.B-Draft.A)*Size).Size()>3)Marks.Add(Draft);Dragging=false;Invalidate(EInvalidateWidgetReason::Paint);return FReply::Handled().ReleaseMouseCapture();
    }
    virtual void OnMouseCaptureLost(const FCaptureLostEvent&)override{Dragging=false;}
private:
    TSharedPtr<FSlateDynamicImageBrush> Image;FVector2D Size=FVector2D(1,1);bool Dragging=false;FMark Draft;
    void Fit(const FGeometry& G,FVector2D& Offset,FVector2D& Draw)const{const auto A=G.GetLocalSize();const double S=FMath::Max(.0001,FMath::Min(A.X/Size.X,A.Y/Size.Y));Draw=Size*S;Offset=(A-Draw)*.5;}
    FVector2D Point(const FGeometry& G,const FPointerEvent& E)const{FVector2D O,D;Fit(G,O,D);auto P=(G.AbsoluteToLocal(E.GetScreenSpacePosition())-O)/D;return FVector2D(FMath::Clamp(P.X,0.,1.),FMath::Clamp(P.Y,0.,1.));}
};

SVFXForgeFrameReviewBook::~SVFXForgeFrameReviewBook(){FString Error;if(!Flush(Error))UE_LOG(LogTemp,Warning,TEXT("Frame Review annotations: %s"),*Error);}
#if WITH_DEV_AUTOMATION_TESTS
bool SVFXForgeFrameReviewBook::PreviewForTests(const FBook& Input,int32 Index){Book=Input;Selected=Index;Rebuild();Annotate();return Canvas.IsValid()&&Canvas->Ready()&&AnnotationWindow.IsValid();}
bool SVFXForgeFrameReviewBook::PointerStrokeForTests(){return Canvas&&Canvas->PointerStrokeForTests();}
#endif
bool SVFXForgeFrameReviewBook::Flush(FString& Error)
{
    if(Canvas&&Book.Entries.IsValidIndex(Editing))
    {
        const auto& Old=Book.Entries[Editing].Marks;bool Changed=Old.Num()!=Canvas->Marks.Num();
        if(!Changed)for(int32 i=0;i<Old.Num();++i)if(Old[i].Shape!=Canvas->Marks[i].Shape||Old[i].A!=Canvas->Marks[i].A||Old[i].B!=Canvas->Marks[i].B){Changed=true;break;}
        if(Changed){Book.Entries[Editing].Marks=Canvas->Marks;if(!VFXForgeFrameReviewBook::Save(Book,Error))return false;++Revision;FString P,H;if(!VFXForgeFrameReviewBook::Annotate(Book.Entries[Editing],P,H,Error))return false;}
    }
    Canvas.Reset();Editing=INDEX_NONE;auto Window=AnnotationWindow;AnnotationWindow.Reset();if(Window)Window->RequestDestroyWindow();return true;
}
bool SVFXForgeFrameReviewBook::Add(const TSharedPtr<FJsonObject>& Capture,const FString& Note,FString& Error)
{
    if(!Flush(Error)||!VFXForgeFrameReviewBook::Add(Book,Capture,Note,Error))return false;++Revision;Selected=Book.Entries.Num()-1;Rebuild();return true;
}
bool SVFXForgeFrameReviewBook::UpdateNote(const TSharedPtr<FJsonObject>& Capture,const FString& Note,FString& Error)
{
    if(!Capture)return true;for(auto& E:Book.Entries)if(E.Capture->GetStringField(TEXT("capture_path"))==Capture->GetStringField(TEXT("capture_path")))
    {const auto Old=E.Note;if(Old==Note)return true;E.Note=Note;if(!VFXForgeFrameReviewBook::Save(Book,Error)){E.Note=Old;return false;}++Revision;return true;}return true;
}
void SVFXForgeFrameReviewBook::Rebuild()
{
    Thumbs->ClearChildren();Brushes.Reset();
    for(int32 i=0;i<Book.Entries.Num();++i)
    {
        FVector2D Size;auto B=Brush(Book.Entries[i].Capture->GetStringField(TEXT("capture_path")),FIntPoint(100,64),Size,Book.Entries[i].Capture->GetStringField(TEXT("image_sha256")));Brushes.Add(B);
        Thumbs->AddSlot().AutoWidth().Padding(2)[SNew(SButton).ButtonColorAndOpacity_Lambda([this,i]{return Selected==i?FLinearColor(.25f,.65f,.55f):FLinearColor::White;}).OnClicked_Lambda([this,i]{return Select(i);})
            [SNew(SVerticalBox)+SVerticalBox::Slot().AutoHeight()[SNew(SBox).WidthOverride(100).HeightOverride(64)[SNew(SScaleBox).Stretch(EStretch::ScaleToFit)[SNew(SImage).Image(B.Get())]]]
            +SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(FString::Printf(TEXT("%02d | f%.0f"),i+1,Book.Entries[i].Capture->GetObjectField(TEXT("frame_review"))->GetNumberField(TEXT("frame")))))]]];
    }
}
FReply SVFXForgeFrameReviewBook::Select(int32 Index)
{
    FString Error;if(!Flush(Error)){OnStatus(Error);return FReply::Handled();}
    if(Book.Entries.IsValidIndex(Index)&&(!OnSelect||OnSelect(Book.Entries[Index].Capture,Book.Entries[Index].Note)))Selected=Index;return FReply::Handled();
}
FReply SVFXForgeFrameReviewBook::Annotate()
{
    FString Error;if(!Flush(Error)||!Book.Entries.IsValidIndex(Selected)){OnStatus(Error.IsEmpty()?TEXT("Select a bookmark first."):Error);return FReply::Handled();}
    // Selection callback flushes any note still being edited in the parent panel.
    if(OnSelect&&!OnSelect(Book.Entries[Selected].Capture,Book.Entries[Selected].Note))return FReply::Handled();
    FString Text;if(!VFXForgeFrameFeedback::BuildText(Book.Entries[Selected].Capture,Book.Entries[Selected].Note,Text,Error)){OnStatus(Error);return FReply::Handled();}
    SAssignNew(Canvas,SForgeAnnotationCanvas).Cursor(EMouseCursor::Crosshairs).Path(Book.Entries[Selected].Capture->GetStringField(TEXT("capture_path"))).Hash(Book.Entries[Selected].Capture->GetStringField(TEXT("image_sha256"))).Marks(Book.Entries[Selected].Marks);
    if(!Canvas->Ready()){OnStatus(TEXT("Could not load annotation image."));Canvas.Reset();return FReply::Handled();}Editing=Selected;
    auto ErrorText=MakeShared<FString>();
    auto Shapes=SNew(SHorizontalBox);
    for(const auto& Pair:TArray<TPair<FString,EShape>>{{TEXT("Arrow"),EShape::Arrow},{TEXT("Box"),EShape::Box},{TEXT("Ellipse"),EShape::Ellipse}})
        Shapes->AddSlot().FillWidth(1).Padding(3,0)[SNew(SBox).HeightOverride(VFXForgeReviewStyle::ControlHeight)[SNew(SButton).ButtonStyle(&VFXForgeReviewStyle::Button()).HAlign(HAlign_Center).NormalPaddingOverride(FMargin(0)).PressedPaddingOverride(FMargin(0)).ContentPadding(FMargin(6,4))
            .ButtonColorAndOpacity_Lambda([this,S=Pair.Value]{return Canvas&&Canvas->Tool==S?FStyleColors::Primary:FSlateColor(FLinearColor::White);})
            .ToolTipText(FText::FromString(Pair.Value==EShape::Arrow?TEXT("Drag from tail to arrow tip."):TEXT("Drag across the area to mark.")))
            .Text(FText::FromString(Pair.Key)).OnClicked_Lambda([this,S=Pair.Value]{if(Canvas)Canvas->Tool=S;return FReply::Handled();})]];
    auto Actions=SNew(SHorizontalBox);
    Actions->AddSlot().FillWidth(1).Padding(3,0)[SNew(SBox).HeightOverride(VFXForgeReviewStyle::ControlHeight)[SNew(SButton).ButtonStyle(&VFXForgeReviewStyle::Button()).HAlign(HAlign_Center).NormalPaddingOverride(FMargin(0)).PressedPaddingOverride(FMargin(0)).ContentPadding(FMargin(6,4)).Text(FText::FromString(TEXT("Undo"))).ToolTipText(FText::FromString(TEXT("Remove the last mark."))).IsEnabled_Lambda([this]{return Canvas&&!Canvas->Marks.IsEmpty();}).OnClicked_Lambda([this]{if(Canvas)Canvas->Undo();return FReply::Handled();})]];
    Actions->AddSlot().FillWidth(1).Padding(3,0)[SNew(SBox).HeightOverride(VFXForgeReviewStyle::ControlHeight)[SNew(SButton).ButtonStyle(&VFXForgeReviewStyle::Button()).HAlign(HAlign_Center).NormalPaddingOverride(FMargin(0)).PressedPaddingOverride(FMargin(0)).ContentPadding(FMargin(6,4)).Text(FText::FromString(TEXT("Clear"))).ToolTipText(FText::FromString(TEXT("Remove all marks on this image."))).IsEnabled_Lambda([this]{return Canvas&&!Canvas->Marks.IsEmpty();}).OnClicked_Lambda([this]{if(Canvas)Canvas->Clear();return FReply::Handled();})]];
    Actions->AddSlot().FillWidth(1).Padding(3,0)[SNew(SBox).HeightOverride(VFXForgeReviewStyle::ControlHeight)[SNew(SButton).ButtonStyle(&VFXForgeReviewStyle::Button()).HAlign(HAlign_Center).NormalPaddingOverride(FMargin(0)).PressedPaddingOverride(FMargin(0)).ContentPadding(FMargin(6,4)).ButtonStyle(&VFXForgeReviewStyle::Button(true)).Text(FText::FromString(TEXT("Save & close"))).ToolTipText(FText::FromString(TEXT("Save marks and close. The original PNG is kept."))).OnClicked_Lambda([this,ErrorText]{FString E;if(!Flush(E)){*ErrorText=E;OnStatus(E);}else OnStatus(TEXT("Annotations saved."));return FReply::Handled();})]];
    auto Bar=SNew(SVerticalBox)+SVerticalBox::Slot().AutoHeight()[Shapes]+SVerticalBox::Slot().AutoHeight().Padding(0,6,0,0)[Actions];
    SAssignNew(AnnotationWindow,SWindow).Title(FText::FromString(FString::Printf(TEXT("Annotate · Frame %.0f"),Book.Entries[Selected].Capture->GetObjectField(TEXT("frame_review"))->GetNumberField(TEXT("frame"))))).ClientSize(FVector2D(900,600)).MinWidth(560).MinHeight(360)
        [SNew(SVerticalBox)
            +SVerticalBox::Slot().AutoHeight()[SNew(SBorder).BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder"))).Padding(6)[Bar]]
            +SVerticalBox::Slot().FillHeight(1).Padding(6)[SNew(SBorder).BorderImage(FAppStyle::GetBrush(TEXT("WhiteBrush"))).BorderBackgroundColor(FLinearColor(.015f,.015f,.015f)).Padding(6)[Canvas.ToSharedRef()]]
            +SVerticalBox::Slot().AutoHeight().Padding(10,2,10,6)[SNew(SHorizontalBox)
                +SHorizontalBox::Slot().FillWidth(1)[SNew(STextBlock).AutoWrapText(true).ColorAndOpacity_Lambda([ErrorText]{return ErrorText->IsEmpty()?FSlateColor::UseSubduedForeground():FSlateColor(FLinearColor(1,.3f,.2f));}).Text_Lambda([ErrorText]{return FText::FromString(ErrorText->IsEmpty()?TEXT("Drag to draw"):**ErrorText);})]
                +SHorizontalBox::Slot().AutoWidth().Padding(8,0)[SNew(STextBlock).ColorAndOpacity(FSlateColor::UseSubduedForeground()).Text_Lambda([this]{return FText::FromString(FString::Printf(TEXT("%d / 32"),Canvas?Canvas->Marks.Num():0));})]]];
    TWeakPtr<SVFXForgeFrameReviewBook> Weak=SharedThis(this);AnnotationWindow->SetOnWindowClosed(FOnWindowClosed::CreateLambda([Weak](const TSharedRef<SWindow>&){if(auto P=Weak.Pin()){FString E;if(!P->Flush(E))P->OnStatus(E);}}));
    FSlateApplication::Get().AddWindow(AnnotationWindow.ToSharedRef());return FReply::Handled();
}
FReply SVFXForgeFrameReviewBook::Export(bool Image)
{
    FString Error;if(!Flush(Error)||!Book.Entries.IsValidIndex(Selected)){OnStatus(Error.IsEmpty()?TEXT("Mark at least one frame first."):Error);return FReply::Handled();}
    if(OnSelect&&!OnSelect(Book.Entries[Selected].Capture,Book.Entries[Selected].Note))return FReply::Handled();
    bool Fresh=ExportRevision==Revision&&!CachedExport.Directory.IsEmpty();
    if(Fresh)for(const auto& Pair:CachedExport.FileHashes){FString H;VFXForgeSourceArt::FFailure Failure;if(!VFXForgeSourceArt::HashFile(Pair.Key,H,Failure)||H!=Pair.Value){Fresh=false;break;}}
    if(!Fresh){if(!VFXForgeFrameReviewBook::Export(Book,CachedExport,Error)){CachedExport={};ExportRevision=MAX_uint64;OnStatus(Error);return FReply::Handled();}ExportRevision=Revision;}
    const auto& Out=CachedExport;
    if(Image){if(!VFXForgeFrameFeedback::CopyPng(Out.Sheet,Out.SheetHash,Error)){OnStatus(TEXT("Review exported: ")+Out.Directory+TEXT(". ")+Error);return FReply::Handled();}}
    else{FPlatformApplicationMisc::ClipboardCopy(*Out.Text);FString Actual;FPlatformApplicationMisc::ClipboardPaste(Actual);if(Actual!=Out.Text){OnStatus(TEXT("Review exported; clipboard text failed: ")+Out.Directory);return FReply::Handled();}}
    OnStatus(TEXT("Review exported: ")+Out.Directory+(Image?TEXT(". Contact sheet copied; paste image first, then Copy Review Feedback."):TEXT(". All bookmark notes copied as text.")));return FReply::Handled();
}
FReply SVFXForgeFrameReviewBook::DeleteSelected()
{
    FString Error;if(!Flush(Error)){OnStatus(Error);return FReply::Handled();}
    if(!Book.Entries.IsValidIndex(Selected))return FReply::Handled();
    if(OnSelect&&!OnSelect(Book.Entries[Selected].Capture,Book.Entries[Selected].Note))return FReply::Handled();
    if(!VFXForgeFrameReviewBook::Remove(Book,Selected,Error)){OnStatus(Error);return FReply::Handled();}
    ++Revision;Selected=Book.Entries.IsEmpty()?INDEX_NONE:FMath::Min(Selected,Book.Entries.Num()-1);Rebuild();
    if(OnSelect){if(Selected==INDEX_NONE)OnSelect(nullptr,TEXT(""));else OnSelect(Book.Entries[Selected].Capture,Book.Entries[Selected].Note);}
    OnStatus(TEXT("Removed from review. PNG kept."));return FReply::Handled();
}
void SVFXForgeFrameReviewBook::Construct(const FArguments& A)
{
    OnSelect=A._OnSelect;OnStatus=A._OnStatus;
    ChildSlot[SNew(SVerticalBox).Visibility_Lambda([this]{return Book.Entries.IsEmpty()?EVisibility::Collapsed:EVisibility::Visible;})
        +SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text_Lambda([this]{return FText::FromString(FString::Printf(TEXT("Images · %d/12"),Book.Entries.Num()));}).AutoWrapText(true)]
        +SVerticalBox::Slot().AutoHeight()[SNew(SScrollBox).Orientation(Orient_Horizontal)+SScrollBox::Slot()[SAssignNew(Thumbs,SHorizontalBox)]]
        +SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
            +SHorizontalBox::Slot().FillWidth(1).Padding(2)[SNew(SButton).ButtonStyle(&VFXForgeReviewStyle::Button()).HAlign(HAlign_Center).ContentPadding(FMargin(6,4)).Text(FText::FromString(TEXT("Annotate"))).ToolTipText(FText::FromString(TEXT("Preview the stored image and draw numbered annotations."))).IsEnabled_Lambda([this]{return Book.Entries.IsValidIndex(Selected);}).OnClicked(this,&SVFXForgeFrameReviewBook::Annotate)]
            +SHorizontalBox::Slot().FillWidth(1).Padding(2)[SNew(SButton).ButtonStyle(&VFXForgeReviewStyle::Button()).HAlign(HAlign_Center).ContentPadding(FMargin(6,4)).Text(FText::FromString(TEXT("Delete"))).ToolTipText(FText::FromString(TEXT("Remove the selected image from this review. Saved PNG files are kept."))).IsEnabled_Lambda([this]{return Book.Entries.IsValidIndex(Selected);}).OnClicked(this,&SVFXForgeFrameReviewBook::DeleteSelected)]
            +SHorizontalBox::Slot().FillWidth(1).Padding(2)[SNew(SButton).ButtonStyle(&VFXForgeReviewStyle::Button()).HAlign(HAlign_Center).ContentPadding(FMargin(6,4)).Text(FText::FromString(TEXT("Copy all notes"))).IsEnabled_Lambda([this]{return !Book.Entries.IsEmpty();}).OnClicked_Lambda([this]{return Export(false);})]]];
}
