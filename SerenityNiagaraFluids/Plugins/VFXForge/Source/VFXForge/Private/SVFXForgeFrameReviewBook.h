#pragma once
#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "VFXForgeFrameReviewBook.h"

class SVFXForgeFrameReviewBook final : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SVFXForgeFrameReviewBook){}
        SLATE_ARGUMENT(TFunction<bool(const TSharedPtr<FJsonObject>&,const FString&)>,OnSelect)
        SLATE_ARGUMENT(TFunction<void(const FString&)>,OnStatus)
    SLATE_END_ARGS()
    void Construct(const FArguments& Args);
    ~SVFXForgeFrameReviewBook();
    bool Add(const TSharedPtr<FJsonObject>& Capture,const FString& Note,FString& Error);
    bool UpdateNote(const TSharedPtr<FJsonObject>& Capture,const FString& Note,FString& Error);
    bool Flush(FString& Error);
#if WITH_DEV_AUTOMATION_TESTS
    bool PreviewForTests(const VFXForgeFrameReviewBook::FBook& Input,int32 Index);
    bool PointerStrokeForTests();
    TSharedPtr<class SWindow> AnnotationWindowForTests()const{return AnnotationWindow;}
#endif
private:
    VFXForgeFrameReviewBook::FBook Book;
    VFXForgeFrameReviewBook::FExport CachedExport;
    uint64 Revision=0,ExportRevision=MAX_uint64;
    int32 Selected=INDEX_NONE,Editing=INDEX_NONE;
    TSharedPtr<class SHorizontalBox> Thumbs;
    TArray<TSharedPtr<struct FSlateDynamicImageBrush>> Brushes;
    TSharedPtr<class SWindow> AnnotationWindow;
    TSharedPtr<class SForgeAnnotationCanvas> Canvas;
    TFunction<bool(const TSharedPtr<FJsonObject>&,const FString&)> OnSelect;
    TFunction<void(const FString&)> OnStatus;
    void Rebuild();
    FReply Select(int32 Index);
    FReply Annotate();
    FReply Export(bool Image);
    FReply DeleteSelected();
};
