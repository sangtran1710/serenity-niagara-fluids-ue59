#include "VFXForgeFrameReview.h"
#include "VFXForgeFrameFeedback.h"
#include "VFXForgeFrameReviewBook.h"
#include "SVFXForgeFrameReviewBook.h"
#include "NiagaraSystemInstance.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/Docking/SDockTab.h"
#include "VFXForgeViewportImageUtils.h"
#include "UObject/ObjectSaveContext.h"
#include "Widgets/SWindow.h"
#include "SVFXForgeVfxWorkspace.h"

// Native RAM fixture, never a user system/map. Reuse the existing independently authored sprite lifecycle.
class FFrameReviewCommand final : public IAutomationLatentCommand
{
    TSharedRef<VFXForgeSpriteReviewCapture::FRunState> State;
    TWeakObjectPtr<UNiagaraComponent> Component;
    AActor* Actor=nullptr;
    int32 Phase=0, HoldFrames=0;
    FString Id;
    double Deadline=FPlatformTime::Seconds()+180;
    VFXForgeSpriteReviewCapture::FPixels Empty, Active;
    bool OriginalSolo=false,OriginalTick=false,OriginalActive=false,OriginalPaused=false;
    FExposureSettings Exposure;
    bool OriginalOutline=false;
    TSharedPtr<SWindow> PanelWindow;
    TSharedPtr<SVFXForgeVfxWorkspace> Workspace;
    int32 WorkspaceShot=0;
    VFXForgeFrameReviewBook::FBook ReviewBook;
    TSharedPtr<SVFXForgeFrameReviewBook> BookPanel;
    TSharedPtr<SWindow> BookWindow;
    bool Call(const TCHAR* Action,TSharedPtr<FJsonObject>& Out,int32 Frame=0)
    {
        auto I=MakeShared<FJsonObject>();I->SetStringField(TEXT("action"),Action);I->SetStringField(TEXT("session_id"),Id);I->SetNumberField(TEXT("frame"),Frame);
        return VFXForgeFrameReview::Execute(I,Out);
    }
    void Cleanup()
    {
        if(BookPanel){FString Error;BookPanel->Flush(Error);}if(BookWindow)BookWindow->RequestDestroyWindow();BookWindow.Reset();BookPanel.Reset();
        VFXForgeFrameReview::End();
        if(auto* V=VFXForgeSpriteReviewCapture::FViewSnapshot::FindPerspectiveViewport())
        {V->SetViewLocation(State->OriginalView.Location);V->SetViewRotation(State->OriginalView.Rotation);V->ViewFOV=State->OriginalView.Fov;V->SetViewMode(State->OriginalView.ViewMode);V->ExposureSettings=Exposure;V->EngineShowFlags.SetSelectionOutline(OriginalOutline);}
        if(Actor&&IsValid(Actor))Actor->GetWorld()->DestroyActor(Actor,true,true);
        State->Effect.Release();
    }
    bool Capture(VFXForgeSpriteReviewCapture::FPixels& Pixels)
    {
        TSharedPtr<FJsonObject> O;if(!Call(TEXT("capture"),O)){State->Fail(VFXForgeSpriteReviewCapture::ErrorText(O));return false;}
        FString E;State->Test->TestTrue(TEXT("Written PNG decodes"),VFXForgeSpriteReviewCapture::DecodePng(O->GetStringField(TEXT("capture_path")),Pixels,E));
        State->Test->TestEqual(TEXT("Held frame metadata"),O->GetObjectField(TEXT("frame_review"))->GetNumberField(TEXT("frame")),double(Phase==1?0:1));
        State->Test->TestEqual(TEXT("No false render certificate"),O->GetStringField(TEXT("render_correspondence")),FString(TEXT("unverified")));
        FString FeedbackText,FeedbackError;const FString Note=TEXT("Hạt quá dài\nCần thu ngắn sau va chạm.");
        State->Test->TestTrue(TEXT("Feedback contains captured context"),VFXForgeFrameFeedback::BuildText(O,Note,FeedbackText,FeedbackError));
        State->Test->TestTrue(TEXT("Unicode multiline art note retained"),FeedbackText.Contains(Note));
        State->Test->TestTrue(TEXT("Image path included for local agent"),FeedbackText.Contains(O->GetStringField(TEXT("capture_path"))));
        State->Test->TestTrue(TEXT("Note sidecars saved"),VFXForgeFrameFeedback::Save(O,Note,FeedbackError));
        FString SavedText;FFileHelper::LoadFileToString(SavedText,*(FPaths::GetPath(O->GetStringField(TEXT("capture_path")))/TEXT("feedback.txt")));
        State->Test->TestEqual(TEXT("Saved feedback text matches Unicode payload"),SavedText,FeedbackText);
        TArray<uint8> ClipboardPng,ClipboardDib;
        State->Test->TestTrue(TEXT("Native PNG/DIB clipboard payloads built without altering clipboard"),VFXForgeFrameFeedback::BuildImagePayload(O,ClipboardPng,ClipboardDib,FeedbackError));
        if(ClipboardDib.Num()>=40)
        {
            int32 Width=0,Height=0;FMemory::Memcpy(&Width,ClipboardDib.GetData()+4,4);FMemory::Memcpy(&Height,ClipboardDib.GetData()+8,4);
            State->Test->TestEqual(TEXT("Clipboard bitmap width"),Width,Pixels.Width);State->Test->TestEqual(TEXT("Clipboard bitmap top-down height"),Height,-Pixels.Height);
            State->Test->TestEqual(TEXT("DIB has exact decoded PNG pixel bytes"),ClipboardDib.Num(),40+Pixels.Bgra.Num());
            State->Test->TestTrue(TEXT("Clipboard pixels match actual PNG, not current viewport"),ClipboardDib.Num()==40+Pixels.Bgra.Num()&&FMemory::Memcmp(ClipboardDib.GetData()+40,Pixels.Bgra.GetData(),Pixels.Bgra.Num())==0);
        }
        auto HashValue=O->TryGetField(TEXT("image_sha256"));O->SetStringField(TEXT("image_sha256"),TEXT("stale"));
        State->Test->TestFalse(TEXT("Changed image cannot be shared as old capture"),VFXForgeFrameFeedback::BuildText(O,Note,FeedbackText,FeedbackError));O->SetField(TEXT("image_sha256"),HashValue);
        if(!State->Test->TestTrue(TEXT("Captured frame added to persisted review"),VFXForgeFrameReviewBook::Add(ReviewBook,O,Note+FString::Printf(TEXT(" Frame %d"),Phase==1?0:1),FeedbackError))){State->Fail(FeedbackError);return false;}
        State->Test->AddInfo(TEXT("Frame Review PNG: ")+O->GetStringField(TEXT("capture_path")));return true;
    }
public:
    explicit FFrameReviewCommand(TSharedRef<VFXForgeSpriteReviewCapture::FRunState> In):State(In){}
    bool Update() override
    {
        using namespace VFXForgeSpriteReviewCapture;
        if(FPlatformTime::Seconds()>Deadline){State->Fail(TEXT("Frame Review fixture deadline"));Cleanup();return true;}
        TSharedPtr<FJsonObject> O;
        if(Phase==0)
        {
            auto* World=GEditor->GetEditorWorldContext().World();
            Actor=World->SpawnActor<AActor>();auto* C=NewObject<UNiagaraComponent>(Actor);Actor->AddInstanceComponent(C);Actor->SetRootComponent(C);C->SetAsset(State->Effect.System.Get());C->RegisterComponent();Component=C;
            C->SetVariableInt(TEXT("User.ReviewCount"),17);Actor->SetActorLocation(FVector(0,0,100));C->SetPaused(true);
            OriginalSolo=C->GetForceSolo();OriginalTick=C->IsComponentTickEnabled();OriginalActive=C->IsActive();OriginalPaused=C->IsPaused();
            auto* V=FViewSnapshot::FindPerspectiveViewport();if(!V){State->Fail(TEXT("Perspective viewport missing"));Cleanup();return true;}
            Exposure=V->ExposureSettings;OriginalOutline=V->EngineShowFlags.SelectionOutline;V->EngineShowFlags.SetSelectionOutline(true);
            GEditor->SelectActor(Actor,true,false);
            V->ExposureSettings.bFixed=true;V->ExposureSettings.FixedEV100=0;V->SetViewLocation(FVector(-400,0,100));V->SetViewRotation(FRotator::ZeroRotator);V->ViewFOV=60;V->SetViewMode(VMI_Unlit);
            FString E;
            C->SetAutoDestroy(true);State->Test->TestFalse(TEXT("Auto destroy refused before mutation"),VFXForgeFrameReview::Begin(C,60,false,E));C->SetAutoDestroy(false);E.Reset();
            C->SetAgeUpdateMode(ENiagaraAgeUpdateMode::DesiredAgeNoSeek);State->Test->TestFalse(TEXT("Sequencer age mode refused"),VFXForgeFrameReview::Begin(C,60,false,E));C->SetAgeUpdateMode(ENiagaraAgeUpdateMode::TickDeltaTime);E.Reset();
            auto VEmitter=C->GetAsset()->GetEmitterHandles()[0].GetInstance();auto* D=VEmitter.Emitter->GetEmitterData(VEmitter.Version);D->SimTarget=ENiagaraSimTarget::GPUComputeSim;
            State->Test->TestFalse(TEXT("Unverified GPU refused before mutation"),VFXForgeFrameReview::Begin(C,60,false,E));D->SimTarget=ENiagaraSimTarget::CPUSim;E.Reset();
            if(!State->Test->TestTrue(TEXT("Bind paused real component"),VFXForgeFrameReview::Begin(C,60,false,E))){State->Fail(E);Cleanup();return true;}
            State->Test->TestFalse(TEXT("Art review hides selection outline"),V->EngineShowFlags.SelectionOutline);
            State->Test->TestTrue(TEXT("Actor stays selected for artist context"),Actor->IsSelected());
            Id=VFXForgeFrameReview::Status()->GetStringField(TEXT("session_id"));
            auto Bad=MakeShared<FJsonObject>();Bad->SetStringField(TEXT("action"),TEXT("restart"));Bad->SetStringField(TEXT("session_id"),TEXT("stale"));
            State->Test->TestFalse(TEXT("Stale agent cannot restart"),VFXForgeFrameReview::Execute(Bad,O));
            auto Conflicting=MakeShared<FJsonObject>();Conflicting->SetStringField(TEXT("asset_path"),State->Effect.ObjectPath);
            State->Test->TestFalse(TEXT("Registry blocks competing review capture"),State->Registry.ExecuteTool(TEXT("VFXReview"),TEXT("capture_vfx_frame"),Conflicting,O));
            State->Test->TestEqual(TEXT("Shared UI/MCP ownership explicit"),O->GetStringField(TEXT("error_code")),FString(TEXT("FRAME_REVIEW_IN_PROGRESS")));
            State->Test->TestTrue(TEXT("Frame zero native count"),VFXForgeFrameReview::Status()->GetNumberField(TEXT("native_tick_count"))==0);
            Phase=1;return false;
        }
        if(Phase==1)
        {
            // 300 editor frames held: native simulation must never tick even when viewport redraws.
            if(++HoldFrames<300)return false;
            State->Test->TestEqual(TEXT("300 held frames add no ticks"),VFXForgeFrameReview::Status()->GetNumberField(TEXT("native_tick_count")),0.0);
            if(!Capture(Empty)){Cleanup();return true;}
            auto Controller=Component->GetSystemInstanceController();
            State->Test->TestTrue(TEXT("Next accepted"),Call(TEXT("next"),O));VFXForgeFrameReview::Tick(0);
            State->Test->TestEqual(TEXT("Exactly one native integration tick"),VFXForgeFrameReview::Status()->GetNumberField(TEXT("native_tick_count")),1.0);
            State->Test->TestTrue(TEXT("Next did not recreate controller"),Controller==Component->GetSystemInstanceController());
            State->Test->TestFalse(TEXT("Unconsented previous blocked"),Call(TEXT("previous"),O));
            Phase=2;HoldFrames=0;return false;
        }
        if(Phase==2)
        {
            if(++HoldFrames<8)return false;
            if(!Capture(Active)){Cleanup();return true;}
            {
                using namespace VFXForgeFrameReviewBook;FString E,P,H;
                if(!State->Test->TestEqual(TEXT("Two captures required before annotation fixture"),ReviewBook.Entries.Num(),2)){Cleanup();return true;}
                FMark Arrow;Arrow.A=FVector2D(.15,.15);Arrow.B=FVector2D(.4,.4);ReviewBook.Entries[0].Marks.Add(Arrow);
                FMark Box;Box.Shape=EShape::Box;Box.A=FVector2D(.4,.4);Box.B=FVector2D(.6,.6);ReviewBook.Entries[1].Marks.Add(Box);
                FMark Ellipse;Ellipse.Shape=EShape::Ellipse;Ellipse.A=FVector2D(.1,.1);Ellipse.B=FVector2D(.3,.3);ReviewBook.Entries[1].Marks.Add(Ellipse);
                State->Test->TestTrue(TEXT("Bookmark notes/normalized annotations save"),Save(ReviewBook,E));
                FBook Loaded;State->Test->TestTrue(TEXT("Review reloads after panel restart"),Load(ReviewBook.Path,Loaded,E));
                State->Test->TestEqual(TEXT("Both frames retained"),Loaded.Entries.Num(),2);
                if(Loaded.Entries.Num()==2){State->Test->TestEqual(TEXT("Unicode note survives reload"),Loaded.Entries[1].Note,ReviewBook.Entries[1].Note);State->Test->TestEqual(TEXT("Both annotation shapes survive reload"),Loaded.Entries[1].Marks.Num(),2);}
                State->Test->TestTrue(TEXT("Annotated PNG rendered"),Annotate(ReviewBook.Entries[1],P,H,E));
                FPixels Annotated;State->Test->TestTrue(TEXT("Annotated PNG decodes"),DecodePng(P,Annotated,E));
                State->Test->TestTrue(TEXT("Overlay changes derived image"),Annotated.Width==Active.Width&&Annotated.Height==Active.Height&&MeanAbsoluteChannel(Active,Annotated,false)>0);
                FString OriginalHash;VFXForgeSourceArt::FFailure Failure;VFXForgeSourceArt::HashFile(ReviewBook.Entries[1].Capture->GetStringField(TEXT("capture_path")),OriginalHash,Failure);
                State->Test->TestEqual(TEXT("Original PNG never edited"),OriginalHash,ReviewBook.Entries[1].Capture->GetStringField(TEXT("image_sha256")));
                FExport Bundle;State->Test->TestTrue(TEXT("Review package exports contact sheet and all notes"),Export(ReviewBook,Bundle,E));
                State->Test->AddInfo(TEXT("Review book contact sheet: ")+Bundle.Sheet);FPixels Sheet;State->Test->TestTrue(TEXT("Contact sheet decodes"),DecodePng(Bundle.Sheet,Sheet,E));State->Test->TestEqual(TEXT("Two aspect-fitted tiles"),Sheet.Width,984);
                State->Test->TestTrue(TEXT("Exported human review is outside generated capture cache"),Bundle.Directory.Contains(TEXT("/Reviews/")));
                State->Test->TestTrue(TEXT("Export text includes both captured frames and notes"),Bundle.Text.Contains(TEXT("BOOKMARK 01"))&&Bundle.Text.Contains(TEXT("BOOKMARK 02"))&&Bundle.Text.Contains(ReviewBook.Entries[1].Note));
                for(const auto& Pair:Bundle.FileHashes){FString Actual;VFXForgeSourceArt::HashFile(Pair.Key,Actual,Failure);State->Test->TestEqual(TEXT("Exported artifact matches recorded hash"),Actual,Pair.Value);}
                FBook FromExport;State->Test->TestTrue(TEXT("Export reload is self-contained"),Load(Bundle.Directory/TEXT("review.json"),FromExport,E));
                State->Test->TestTrue(TEXT("Editing export creates separate working review"),FromExport.Path!=Bundle.Directory/TEXT("review.json"));
                if(!FromExport.Entries.IsEmpty())State->Test->TestTrue(TEXT("Loaded export references copied original"),FPaths::IsUnderDirectory(FromExport.Entries[0].Capture->GetStringField(TEXT("capture_path")),Bundle.Directory));
                FBook Invalid=ReviewBook;Invalid.Entries[0].Marks[0].A.X=-.1;State->Test->TestFalse(TEXT("Out-of-image coordinates rejected"),Save(Invalid,E));
                Invalid=ReviewBook;Invalid.Entries[0].Marks.Init(Arrow,33);State->Test->TestFalse(TEXT("Annotation work bounded"),Save(Invalid,E));
                Invalid=ReviewBook;Invalid.Entries.SetNum(12);State->Test->TestFalse(TEXT("Bookmark count bounded"),Add(Invalid,ReviewBook.Entries[0].Capture,TEXT("overflow"),E));
                FBook Outside;State->Test->TestFalse(TEXT("Foreign review path refused"),Load(TEXT("C:/Windows/review.json"),Outside,E));
                FBook Removed=ReviewBook;
                State->Test->TestFalse(TEXT("Delete invalid image rejected"),Remove(Removed,-1,E));
                State->Test->TestTrue(TEXT("Delete selected image persists"),Remove(Removed,0,E));
                FBook Remaining;State->Test->TestTrue(TEXT("Reload after deletion"),Load(Removed.Path,Remaining,E));
                State->Test->TestEqual(TEXT("Only selected image removed"),Remaining.Entries.Num(),1);
                State->Test->TestTrue(TEXT("Delete final image"),Remove(Removed,0,E));
                State->Test->TestTrue(TEXT("Reload empty review after deletion"),Load(Removed.Path,Remaining,E));
                State->Test->TestEqual(TEXT("Final image remains removed"),Remaining.Entries.Num(),0);
                FString KeptHash;VFXForgeSourceArt::HashFile(ReviewBook.Entries[1].Capture->GetStringField(TEXT("capture_path")),KeptHash,Failure);
                State->Test->TestEqual(TEXT("Deleting review entries keeps original PNG"),KeptHash,OriginalHash);
                State->Test->TestTrue(TEXT("Restore fixture review after deletion tests"),Save(ReviewBook,E));
                FBook EmptyBook;State->Test->TestFalse(TEXT("No fabricated empty contact sheet"),Export(EmptyBook,Bundle,E));
            }
            if(Empty.Width==Active.Width&&Empty.Height==Active.Height)State->Test->TestTrue(TEXT("Frame-zero/one spawn marker appears in requested capture"),MeanAbsoluteChannel(Empty,Active,true)>.002);
            else State->Fail(TEXT("Marker captures changed dimensions"));
            State->Test->TestEqual(TEXT("Capture did not advance"),VFXForgeFrameReview::Status()->GetNumberField(TEXT("native_tick_count")),1.0);
            State->Test->TestTrue(TEXT("Play accepted"),Call(TEXT("play"),O));Phase=3;HoldFrames=0;return false;
        }
        if(Phase==3)
        {
            if(++HoldFrames<20)return false;
            State->Test->TestTrue(TEXT("Play advances beyond one step"),VFXForgeFrameReview::Status()->GetNumberField(TEXT("native_tick_count"))>2);
            Call(TEXT("pause"),O);bool ValidOverride=false;State->Test->TestEqual(TEXT("Instance override preserved"),Component->GetVariableInt(TEXT("User.ReviewCount"),ValidOverride),17);State->Test->TestTrue(TEXT("Override still exists"),ValidOverride);
            State->Test->TestTrue(TEXT("Transform preserved"),Actor->GetActorLocation().Equals(FVector(0,0,100)));
            State->Test->TestTrue(TEXT("Reload paused effect accepted"),Call(TEXT("reload"),O));
            State->Test->TestEqual(TEXT("Reload resets native ticks"),O->GetNumberField(TEXT("native_tick_count")),0.0);
            State->Test->TestEqual(TEXT("Reload resets system age"),O->GetNumberField(TEXT("observed_age_seconds")),0.0);
            State->Test->TestFalse(TEXT("Reload stays paused"),O->GetBoolField(TEXT("playing")));
            VFXForgeFrameReview::Tick(1.f/60);
            State->Test->TestEqual(TEXT("Reload does not advance while user waits"),VFXForgeFrameReview::Status()->GetNumberField(TEXT("native_tick_count")),0.0);
            State->Test->TestTrue(TEXT("Next immediately after reload accepted without rebind"),Call(TEXT("next"),O));
            VFXForgeFrameReview::Tick(0);
            State->Test->TestEqual(TEXT("Next after reload advances exactly one tick"),VFXForgeFrameReview::Status()->GetNumberField(TEXT("native_tick_count")),1.0);
            State->Test->TestFalse(TEXT("Next after reload stays paused"),VFXForgeFrameReview::Status()->GetBoolField(TEXT("playing")));
            State->Test->TestTrue(TEXT("Play after stepping accepted"),Call(TEXT("play"),O));
            VFXForgeFrameReview::Tick(1.f/60);
            State->Test->TestTrue(TEXT("Explicit Play advances"),VFXForgeFrameReview::Status()->GetNumberField(TEXT("native_tick_count"))>1);
            State->Test->TestTrue(TEXT("Reload while playing accepted"),Call(TEXT("reload"),O));
            State->Test->TestEqual(TEXT("Playing reload returns to frame zero"),O->GetNumberField(TEXT("native_tick_count")),0.0);
            State->Test->TestFalse(TEXT("Playing reload pauses playback"),O->GetBoolField(TEXT("playing")));
            State->Test->TestTrue(TEXT("Next after playing reload accepted"),Call(TEXT("next"),O));VFXForgeFrameReview::Tick(0);
            State->Test->TestEqual(TEXT("Playing reload can step exactly once"),VFXForgeFrameReview::Status()->GetNumberField(TEXT("native_tick_count")),1.0);
            State->Test->TestEqual(TEXT("Reload keeps bound session"),O->GetStringField(TEXT("session_id")),Id);
            Call(TEXT("restart"),O);State->Test->TestEqual(TEXT("Explicit reset restores frame zero"),VFXForgeFrameReview::Status()->GetNumberField(TEXT("native_tick_count")),0.0);
            State->Test->TestFalse(TEXT("Legacy restart remains paused"),VFXForgeFrameReview::Status()->GetBoolField(TEXT("playing")));
            Call(TEXT("end"),O);auto* C=Component.Get();
            auto* V=FViewSnapshot::FindPerspectiveViewport();State->Test->TestTrue(TEXT("End restores previously enabled outline"),V->EngineShowFlags.SelectionOutline);
            V->EngineShowFlags.SetSelectionOutline(false);
            State->Test->TestEqual(TEXT("Solo flag restored"),C->GetForceSolo(),OriginalSolo);State->Test->TestEqual(TEXT("Tick flag restored"),C->IsComponentTickEnabled(),OriginalTick);
            State->Test->TestEqual(TEXT("Paused flag restored"),C->IsPaused(),OriginalPaused);State->Test->TestEqual(TEXT("Active flag restored"),C->IsActive(),OriginalActive);
            FString E;State->Test->TestTrue(TEXT("Replay opt-in bind"),VFXForgeFrameReview::Begin(C,30,true,E));Id=VFXForgeFrameReview::Status()->GetStringField(TEXT("session_id"));
            Call(TEXT("seek"),O,3);Phase=4;return false;
        }
        if(Phase==4)
        {
            if(VFXForgeFrameReview::Status()->GetBoolField(TEXT("busy")))return false;
            State->Test->TestEqual(TEXT("30fps actual age"),VFXForgeFrameReview::Status()->GetNumberField(TEXT("observed_age_seconds")),double(Component->GetSystemInstanceController()->GetAge()));
            State->Test->TestTrue(TEXT("Previous replay accepted explicitly"),Call(TEXT("previous"),O));Phase=5;return false;
        }
        if(Phase==5)
        {
            if(VFXForgeFrameReview::Status()->GetBoolField(TEXT("busy")))return false;
            State->Test->TestEqual(TEXT("Previous reconstructed requested frame"),VFXForgeFrameReview::Status()->GetNumberField(TEXT("native_tick_count")),2.0);
            // World-save gate ends runtime ownership before save; no package is actually written.
            FObjectSaveContextData SaveContext;FEditorDelegates::PreSaveWorldWithContext.Broadcast(Component->GetWorld(),FObjectPreSaveContext(SaveContext));
            State->Test->TestFalse(TEXT("Save ends review"),VFXForgeFrameReview::Status()->GetBoolField(TEXT("active")));
            State->Test->TestFalse(TEXT("Save preserves originally disabled outline"),FViewSnapshot::FindPerspectiveViewport()->EngineShowFlags.SelectionOutline);
            FString E;State->Test->TestTrue(TEXT("Bind for completion restart"),VFXForgeFrameReview::Begin(Component.Get(),60,false,E));Id=VFXForgeFrameReview::Status()->GetStringField(TEXT("session_id"));
            Call(TEXT("seek"),O,400);Phase=6;return false;
        }
        if(Phase==6)
        {
            if(VFXForgeFrameReview::Status()->GetBoolField(TEXT("busy")))return false;
            // The fixture system can keep looping after its finite emitter; exercise native completion explicitly.
            Component->DeactivateImmediate();State->Test->TestTrue(TEXT("Native immediate completion established"),Component->IsComplete());
            State->Test->TestTrue(TEXT("Restart completed system"),Call(TEXT("restart"),O));
            State->Test->TestEqual(TEXT("Completed restart returns tick zero"),VFXForgeFrameReview::Status()->GetNumberField(TEXT("native_tick_count")),0.0);
            State->Test->TestTrue(TEXT("Next after complete restart"),Call(TEXT("next"),O));VFXForgeFrameReview::Tick(0);
            State->Test->TestEqual(TEXT("Completed restart can tick again"),VFXForgeFrameReview::Status()->GetNumberField(TEXT("native_tick_count")),1.0);
            SAssignNew(Workspace,SVFXForgeVfxWorkspace);
            State->Test->TestEqual(TEXT("Workspace opens Review by default"),Workspace->ActiveSectionForTests(),0);
            Workspace->RefreshForTests(false);Workspace->RefreshForTests(true);
            State->Test->TestEqual(TEXT("Validate reads actual native diagnostics"),Workspace->CheckStatusForTests(),FString(TEXT("Technical checks passed")));
            State->Test->TestEqual(TEXT("Workspace reads bound component, not an inferred asset"),Workspace->ContextForTests(),Component->GetAsset()->GetPathName());
            PanelWindow=SNew(SWindow).Title(FText::FromString(TEXT("VFX Review QA"))).ClientSize(FVector2D(360,640)).SupportsMinimize(false).SupportsMaximize(false)[Workspace.ToSharedRef()];
            FSlateApplication::Get().AddWindow(PanelWindow.ToSharedRef(),true);Phase=7;HoldFrames=0;return false;
        }
        if(Phase==7)
        {
            if(++HoldFrames<8)return false;
            TArray<FColor> Pixels;FIntVector Size;
            State->Test->TestTrue(TEXT("Panel renders in isolated offscreen editor"),FSlateApplication::Get().TakeScreenshot(PanelWindow.ToSharedRef(),Pixels,Size));
            int64 Bytes=0;FString Error;State->Test->TestTrue(TEXT("Panel screenshot written"),VFXForgeViewportImage::WriteOpaquePng(Pixels,FIntPoint(Size.X,Size.Y),FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/FrameReview/06_Panel.png"),Bytes,Error));
            const FString Folder=FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/05_VfxWorkspace/02_UI");IFileManager::Get().MakeDirectory(*Folder,true);
            State->Test->TestTrue(TEXT("Workspace screenshot written"),VFXForgeViewportImage::WriteOpaquePng(Pixels,FIntPoint(Size.X,Size.Y),Folder/FString::Printf(TEXT("%02d_Section%d.png"),WorkspaceShot+1,Workspace->ActiveSectionForTests()),Bytes,Error));
            State->Test->TestEqual(TEXT("Switching sections does not advance the held simulation"),VFXForgeFrameReview::Status()->GetNumberField(TEXT("native_tick_count")),1.0);
            if(++WorkspaceShot<6)
            {
                Workspace->SectionForTests(WorkspaceShot%3);PanelWindow->Resize(FVector2D(WorkspaceShot<3?360:640,640));HoldFrames=0;return false;
            }
            VFXForgeFrameReview::End();GEditor->SelectNone(false,true);
            Workspace->RefreshForTests(false);
            State->Test->TestTrue(TEXT("Selection loss clears stale asset context"),Workspace->ContextForTests().IsEmpty());
            Workspace->RefreshForTests(true);
            State->Test->TestEqual(TEXT("No selection cannot report technical pass"),Workspace->CheckStatusForTests(),FString(TEXT("Select a level Niagara actor.")));
            Workspace->SectionForTests(0);PanelWindow->RequestDestroyWindow();PanelWindow.Reset();Workspace.Reset();
            VFXForgeFrameReview::End();FString E;State->Test->TestTrue(TEXT("Bind for external tick detection"),VFXForgeFrameReview::Begin(Component.Get(),60,false,E));
            Component->AdvanceSimulation(1,1.f/60);VFXForgeFrameReview::Tick(0);
            State->Test->TestFalse(TEXT("External simulation writer invalidates session"),VFXForgeFrameReview::Status()->GetBoolField(TEXT("active")));
            SAssignNew(BookPanel,SVFXForgeFrameReviewBook).OnStatus(TFunction<void(const FString&)>([this](const FString& Message){State->Test->AddInfo(Message);}));
            BookWindow=SNew(SWindow).Title(FText::FromString(TEXT("Bookmark QA"))).ClientSize(FVector2D(360,230))[BookPanel.ToSharedRef()];FSlateApplication::Get().AddWindow(BookWindow.ToSharedRef(),true);
            State->Test->TestTrue(TEXT("Stored bookmark annotation preview opens"),BookPanel->PreviewForTests(ReviewBook,1));
            State->Test->TestTrue(TEXT("Mouse drag maps through DPI and letterboxing to normalized original pixels"),BookPanel->PointerStrokeForTests());
            Phase=8;HoldFrames=0;return false;
        }
        if(Phase==8)
        {
            if(++HoldFrames<8)return false;
            TArray<FColor> Pixels;FIntVector Size;int64 Bytes=0;FString Error;
            State->Test->TestTrue(TEXT("Bookmark thumbnails render"),FSlateApplication::Get().TakeScreenshot(BookWindow.ToSharedRef(),Pixels,Size));
            State->Test->TestTrue(TEXT("Bookmark UI screenshot saved"),VFXForgeViewportImage::WriteOpaquePng(Pixels,FIntPoint(Size.X,Size.Y),FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/FrameReviewBook/06_Bookmarks.png"),Bytes,Error));
            if(auto W=BookPanel->AnnotationWindowForTests())
            {
                State->Test->TestTrue(TEXT("Annotation editor renders source and shapes"),FSlateApplication::Get().TakeScreenshot(W.ToSharedRef(),Pixels,Size));
                State->Test->TestTrue(TEXT("Annotation UI screenshot saved"),VFXForgeViewportImage::WriteOpaquePng(Pixels,FIntPoint(Size.X,Size.Y),FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/FrameReviewBook/07_Annotations.png"),Bytes,Error));
            }
            if(auto W=BookPanel->AnnotationWindowForTests())W->Resize(FVector2D(560,360));
            Phase=9;HoldFrames=0;return false;
        }
        if(Phase==9)
        {
            if(++HoldFrames<8)return false;
            FString Error;TArray<FColor> Pixels;FIntVector Size;int64 Bytes=0;
            if(auto W=BookPanel->AnnotationWindowForTests())
            {
                State->Test->TestTrue(TEXT("Compact annotation editor renders"),FSlateApplication::Get().TakeScreenshot(W.ToSharedRef(),Pixels,Size));
                State->Test->TestTrue(TEXT("Compact annotation screenshot saved"),VFXForgeViewportImage::WriteOpaquePng(Pixels,FIntPoint(Size.X,Size.Y),FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/FrameReviewBook/08_AnnotationsCompact.png"),Bytes,Error));
            }
            State->Test->TestTrue(TEXT("Annotation close persists drawn vectors and PNG"),BookPanel->Flush(Error));
            Cleanup();return true;
        }
        return false;
    }
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFrameReviewNativeTest,"VFXForge.FrameReview.NativeLifecycleAndCapture",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FFrameReviewNativeTest::RunTest(const FString&)
{
    using namespace VFXForgeSpriteReviewCapture;
    if(!FParse::Param(FCommandLine::Get(),TEXT("ForgeFrameReviewTests"))||!IFileManager::Get().FileExists(*(FPaths::ProjectDir()/TEXT(".vfxforge-isolated-upgrade")))){AddError(TEXT("Requires explicit ForgeFrameReviewTests and isolated lab marker."));return false;}
    auto State=MakeShared<FRunState>();State->Test=this;State->OriginalView=FViewSnapshot::Capture();State->Register();
    if(!State->Effect.Create(TEXT("NS_FrameReviewFixture"),48)||!Author(*State,State->Effect)){AddError(TEXT("RAM fixture author failed"));State->Effect.Release();return false;}
    AddCommand(new FFrameReviewCommand(State));return true;
}
