#include "VFXForgeFrameReview.h"
#include "VFXForgeFrameFeedback.h"
#include "SVFXForgeFrameReviewBook.h"
#include "VFXForgeReviewStyle.h"
#include "VFXForgeToolRegistry.h"
#include "VFXForgeQuickCapture.h"
#include "VFXForgeCaptureNaming.h"
#include "VFXForgeNiagaraStackAudit.h"
#include "VFXForgeReviewSweep.h"
#include "VFXForgeCacheCleanup.h"
#include "Misc/Crc.h"
#include "Editor.h"
#include "Engine/Selection.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraSystemInstance.h"
#include "NiagaraSystemInstanceController.h"
#include "TickableEditorObject.h"
#include "LevelEditorViewport.h"
#include "RenderingThread.h"
#include "UObject/ObjectSaveContext.h"
#include "UObject/UnrealType.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
struct FReview final : FTickableEditorObject
{
    TWeakObjectPtr<UNiagaraComponent> Component;
    TWeakObjectPtr<UNiagaraSystem> Asset;
    FNiagaraSystemInstanceControllerPtr Controller;
    FString Id, Message = TEXT("Select one level Niagara actor, then Bind & Restart.");
    bool OriginalSolo=false, OriginalPaused=false, OriginalActive=false, OriginalTick=false;
    bool Playing=false, ReplayAllowed=false;
    int32 Frame=0, Target=0;
    float Step=1.f/60, Accumulator=0;
    int32 ObservedTicks=0;
    double ObservedAge=0;
    uint64 ChangedAt=0;
    FDelegateHandle SaveHandle, PieHandle, MapHandle;
    FLevelEditorViewportClient* View=nullptr;
    FExposureSettings OldExposure;
    bool OldMotionBlur=false;
    bool OldSelectionOutline=false;
    FReview()
    {
        SaveHandle=FEditorDelegates::PreSaveWorldWithContext.AddLambda([](UWorld*, FObjectPreSaveContext){VFXForgeFrameReview::End(TEXT("Ended before world save"));});
        PieHandle=FEditorDelegates::PreBeginPIE.AddLambda([](bool){VFXForgeFrameReview::End(TEXT("Ended before PIE"));});
        MapHandle=FEditorDelegates::MapChange.AddLambda([](uint32){VFXForgeFrameReview::End(TEXT("Ended on map change"));});
    }
    ~FReview()
    {
        FEditorDelegates::PreSaveWorldWithContext.Remove(SaveHandle);
        FEditorDelegates::PreBeginPIE.Remove(PieHandle);
        FEditorDelegates::MapChange.Remove(MapHandle);
    }
    virtual void Tick(float DeltaSeconds) override { VFXForgeFrameReview::Tick(DeltaSeconds); }
    virtual bool IsTickable() const override {return !Id.IsEmpty();}
    virtual TStatId GetStatId() const override {RETURN_QUICK_DECLARE_CYCLE_STAT(ForgeFrameReview,STATGROUP_Tickables);}
};
TUniquePtr<FReview> Review;
FReview& R(){if(!Review) Review=MakeUnique<FReview>();return *Review;}
bool Fail(TSharedPtr<FJsonObject>& Out,const FString& Message)
{
    Out=MakeShared<FJsonObject>();Out->SetBoolField(TEXT("success"),false);Out->SetStringField(TEXT("error_message"),Message);return false;
}
bool Validate(FString& Error)
{
    auto& S=R();auto* C=S.Component.Get();
    if(!C||!GEditor||GEditor->PlayWorld||C->GetWorld()!=GEditor->GetEditorWorldContext().World()||!C->IsRegistered()||!C->GetAsset()||!S.Asset.IsValid()||C->GetAsset()!=S.Asset.Get())
        Error=TEXT("Target was removed/reconstructed, world changed, or PIE started.");
    else if(C->GetAsset()->HasOutstandingCompilationRequests()) Error=TEXT("Asset compilation invalidated review.");
    else if(C->GetSystemInstanceController()!=S.Controller||!S.Controller||!S.Controller->IsSolo()) Error=TEXT("Simulation controller changed; bind again after compile/reconstruction.");
    else
    {
        S.Controller->WaitForConcurrentTickAndFinalize();
        auto* Instance=S.Controller->GetSoloSystemInstance();
        if(!Instance||Instance->GetTickCount()!=S.ObservedTicks||!FMath::IsNearlyEqual(double(Instance->GetAge()),S.ObservedAge,0.00001))
            Error=TEXT("Another controller advanced/reset this component. Review ended.");
        else if(C->IsPaused()||C->IsComponentTickEnabled()) Error=TEXT("Playback ownership changed externally. Review ended.");
    }
    if(!Error.IsEmpty()){VFXForgeFrameReview::End(Error);return false;}return true;
}
bool Restart(FString& Error)
{
    auto& S=R();auto* C=S.Component.Get();
    if(!C){Error=TEXT("Bind a component first.");return false;}
    C->Activate(true);C->SetPaused(false);C->SetComponentTickEnabled(false);
    S.Controller=C->GetSystemInstanceController();
    if(!S.Controller||!S.Controller->IsSolo()){Error=TEXT("Component could not initialize a solo simulation (compile/culling/PSO readiness).");return false;}
    S.Controller->WaitForConcurrentTickAndFinalize();
    auto* I=S.Controller->GetSoloSystemInstance();
    S.Frame=S.Target=0;S.ObservedTicks=I->GetTickCount();S.ObservedAge=I->GetAge();S.Accumulator=0;S.ChangedAt=GFrameCounter;
    if(S.ObservedTicks!=0||!FMath::IsNearlyZero(S.ObservedAge,0.00001)){Error=TEXT("Warmup or activation advanced frame zero; unsupported in MVP.");return false;}
    C->MarkRenderDynamicDataDirty();return true;
}
bool Advance(FString& Error)
{
    auto& S=R();auto* C=S.Component.Get();
    if(C->IsComplete()){S.Playing=false;S.Target=S.Frame;S.Message=TEXT("Effect completed; Restart to review again.");return true;}
    C->AdvanceSimulation(1,S.Step);
    if(!C->GetSystemInstanceController()||C->GetSystemInstanceController()!=S.Controller){Error=TEXT("Simulation disappeared during step.");return false;}
    S.Controller->WaitForConcurrentTickAndFinalize();
    auto* I=S.Controller->GetSoloSystemInstance();const int32 Count=I->GetTickCount();
    if(Count!=S.ObservedTicks+1){Error=TEXT("Expected exactly one native tick; simulation was blocked or reset.");return false;}
    S.ObservedTicks=Count;S.ObservedAge=I->GetAge();++S.Frame;S.ChangedAt=GFrameCounter;
    C->SetComponentTickEnabled(false);C->MarkRenderDynamicDataDirty();
    for(auto* V:GEditor->GetLevelViewportClients())if(V&&V->GetWorld()==C->GetWorld())V->Invalidate();
    return true;
}
UNiagaraComponent* Selected()
{
    TSet<UNiagaraComponent*> Found;
    for(FSelectionIterator It(*GEditor->GetSelectedComponents());It;++It)if(auto* C=Cast<UNiagaraComponent>(*It))Found.Add(C);
    if(Found.IsEmpty())for(FSelectionIterator It(*GEditor->GetSelectedActors());It;++It)
        if(auto* A=Cast<AActor>(*It)){TArray<UNiagaraComponent*> Cs;A->GetComponents(Cs);for(auto* C:Cs)Found.Add(C);}
    return Found.Num()==1?*Found.CreateConstIterator():nullptr;
}
}

bool VFXForgeFrameReview::Begin(UNiagaraComponent* C,int32 Fps,bool AllowReplay,FString& Error,float ExposureEV100)
{
    if(!IsInGameThread()||!GEditor||GEditor->PlayWorld||!C||!C->IsRegistered()||C->GetWorld()!=GEditor->GetEditorWorldContext().World()||!C->GetAsset())
    {Error=TEXT("Select exactly one registered Niagara component in the editor level (PIE unsupported).");return false;}
    if(VFXForgeReviewSweep::IsRunning()||VFXForgeCacheCleanup::IsRunning()){Error=TEXT("Wait for review sweep/cache cleanup to finish before binding.");return false;}
    if(!FMath::IsFinite(ExposureEV100)||ExposureEV100<-16||ExposureEV100>32){Error=TEXT("Exposure EV100 must be finite in -16..32.");return false;}
    if(R().Component.IsValid()){Error=TEXT("A review is already active. End it before binding another target.");return false;}
    auto* System=C->GetAsset();
    const auto* AutoDestroy=FindFProperty<FBoolProperty>(C->GetClass(),TEXT("bAutoDestroy"));
    if((AutoDestroy&&AutoDestroy->GetPropertyValue_InContainer(C))||C->bAutoManageAttachment||C->GetSimCache()||C->GetAgeUpdateMode()!=ENiagaraAgeUpdateMode::TickDeltaTime||!FMath::IsNearlyEqual(C->GetCustomTimeDilation(),1.f))
    {Error=TEXT("Auto-destroy/auto-attachment, SimCache, custom time dilation and externally controlled age modes are unsupported. No settings changed.");return false;}
    if(System->HasOutstandingCompilationRequests()||System->GetWarmupTickCount()>0)
    {Error=TEXT("Wait for compile; systems with authored warmup are unsupported in MVP.");return false;}
    for(const auto& H:System->GetEmitterHandles())if(H.GetIsEnabled())
    {
        const auto V=H.GetInstance();const auto* D=V.Emitter?V.Emitter->GetEmitterData(V.Version):nullptr;
        if(!D||D->SimTarget!=ENiagaraSimTarget::CPUSim)
        {Error=TEXT("MVP supports stateful CPU emitters only; GPU/stateless readback is not verified. No settings changed.");return false;}
    }
    const auto* OverrideWarmup=FindFProperty<FBoolProperty>(C->GetClass(),TEXT("bOverrideWarmupSettings"));
    const auto* WarmupCount=FindFProperty<FIntProperty>(C->GetClass(),TEXT("WarmupTickCount"));
    if(OverrideWarmup&&WarmupCount&&OverrideWarmup->GetPropertyValue_InContainer(C)&&WarmupCount->GetPropertyValue_InContainer(C)>0)
    {Error=TEXT("Component warmup is unsupported in MVP.");return false;}
    if(Fps!=30&&Fps!=60){Error=TEXT("Review FPS must be 30 or 60.");return false;}
    auto& S=R();S.Step=System->HasFixedTickDelta()?System->GetFixedTickDeltaTime():1.f/Fps;
    if(!FMath::IsFinite(S.Step)||S.Step<1.f/240||S.Step>1.f/15){Error=TEXT("Authored fixed tick delta is outside supported range.");return false;}
    S.OriginalSolo=C->GetForceSolo();S.OriginalPaused=C->IsPaused();S.OriginalActive=C->IsActive();S.OriginalTick=C->IsComponentTickEnabled();
    S.Component=C;S.Asset=System;S.Id=FGuid::NewGuid().ToString(EGuidFormats::Digits);S.ReplayAllowed=AllowReplay;S.Playing=false;
    S.View=nullptr;
    auto Matches=[C](FLevelEditorViewportClient* V){return V&&V->Viewport&&V->IsPerspective()&&V->GetWorld()==C->GetWorld();};
    if(Matches(GCurrentLevelEditingViewportClient))S.View=GCurrentLevelEditingViewportClient;
    else for(auto* V:GEditor->GetLevelViewportClients())if(Matches(V)){if(S.View){S.View=nullptr;break;}S.View=V;}
    if(S.View){S.OldExposure=S.View->ExposureSettings;S.OldMotionBlur=S.View->EngineShowFlags.MotionBlur;S.OldSelectionOutline=S.View->EngineShowFlags.SelectionOutline;
        S.View->ExposureSettings.bFixed=true;S.View->ExposureSettings.FixedEV100=ExposureEV100;S.View->EngineShowFlags.SetMotionBlur(false);S.View->EngineShowFlags.SetSelectionOutline(false);S.View->Invalidate();}
    C->SetForceSolo(true);
    if(!Restart(Error)){End(Error);return false;}
    S.Message=TEXT("Ready.");return true;
}

void VFXForgeFrameReview::End(const FString& Reason)
{
    if(!Review)return;auto& S=*Review;S.Playing=false;
    if(GEditor&&S.View&&GEditor->GetLevelViewportClients().Contains(S.View)){S.View->ExposureSettings=S.OldExposure;S.View->EngineShowFlags.SetMotionBlur(S.OldMotionBlur);S.View->EngineShowFlags.SetSelectionOutline(S.OldSelectionOutline);S.View->Invalidate();}S.View=nullptr;
    if(auto* C=S.Component.Get())
    {
        // Restore only runtime playback flags. Never touch overrides, seeds, transform, scalability or dirty flags.
        if(S.OriginalActive){if(!C->IsActive())C->Activate(true);}
        else C->DeactivateImmediate();
        C->SetPaused(S.OriginalPaused);C->SetForceSolo(S.OriginalSolo);C->SetComponentTickEnabled(S.OriginalTick);
    }
    S.Component.Reset();S.Asset.Reset();S.Controller.Reset();S.Id.Reset();S.Message=Reason+TEXT(". Playback settings restored; previous particle population is not restored.");
}

void VFXForgeFrameReview::Tick(float Dt)
{
    if(!Review||!Review->Component.IsValid())
    {if(Review&&!Review->Id.IsEmpty())End(TEXT("Component destroyed"));return;}
    FString Error;if(!Validate(Error))return;auto& S=R();
    if(S.Playing)
    {
        S.Accumulator+=FMath::Clamp(Dt,0.f,.1f);
        if(S.Accumulator>=S.Step){S.Accumulator=FMath::Fmod(S.Accumulator,S.Step);S.Target=S.Frame+1;}
    }
    // One integration tick per editor frame: async world traces can return between steps.
    if(S.Frame<S.Target&&!Advance(Error))End(Error);
    if(S.Frame>=18000){S.Playing=false;S.Target=S.Frame;S.Message=TEXT("Review limit reached (18000 ticks).");}
}

TSharedRef<FJsonObject> VFXForgeFrameReview::Status()
{
    auto& S=R();auto O=MakeShared<FJsonObject>();O->SetBoolField(TEXT("success"),true);O->SetBoolField(TEXT("active"),S.Component.IsValid());
    O->SetStringField(TEXT("session_id"),S.Id);O->SetStringField(TEXT("message"),S.Message);O->SetNumberField(TEXT("frame"),S.Frame);O->SetNumberField(TEXT("target_frame"),S.Target);
    O->SetNumberField(TEXT("simulation_step_seconds"),S.Step);O->SetNumberField(TEXT("observed_age_seconds"),S.ObservedAge);O->SetNumberField(TEXT("native_tick_count"),S.ObservedTicks);
    O->SetBoolField(TEXT("playing"),S.Playing);O->SetBoolField(TEXT("busy"),S.Frame!=S.Target);O->SetBoolField(TEXT("approximate_replay_enabled"),S.ReplayAllowed);
    O->SetStringField(TEXT("frame_convention"),TEXT("frame 0 = reset before first integration tick; system age, not particle age"));
    O->SetStringField(TEXT("replay_fidelity"),TEXT("unverified: world time, traces, external data and nondeterministic emitters are not rewound"));
    if(auto* C=S.Component.Get()){O->SetStringField(TEXT("component_path"),C->GetPathName());O->SetStringField(TEXT("asset_path"),GetPathNameSafe(C->GetAsset()));O->SetNumberField(TEXT("random_seed_offset"),C->GetRandomSeedOffset());}
    return O;
}
bool VFXForgeFrameReview::IsActive(){return Review&&Review->Component.IsValid();}

bool VFXForgeFrameReview::Execute(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& Out)
{
    if(!IsInGameThread()||!GEditor||!Input)return Fail(Out,TEXT("Editor game thread required."));
    FString Action;Input->TryGetStringField(TEXT("action"),Action);
    if(Action==TEXT("status")){Out=Status();return true;}
    auto& S=R();FString Error;
    if(Action==TEXT("begin"))
    {
        FString Path,World;Input->TryGetStringField(TEXT("component_path"),Path);Input->TryGetStringField(TEXT("expected_world_package"),World);
        if(World.IsEmpty()||!GEditor->GetEditorWorldContext().World()||World!=GEditor->GetEditorWorldContext().World()->GetOutermost()->GetName())return Fail(Out,TEXT("Exact expected_world_package required; current level did not match."));
        double Fps=60;if(Input->HasField(TEXT("fps"))&&!Input->TryGetNumberField(TEXT("fps"),Fps))return Fail(Out,TEXT("fps must be 30 or 60."));
        bool Replay=false;if(Input->HasField(TEXT("allow_approximate_replay"))&&!Input->TryGetBoolField(TEXT("allow_approximate_replay"),Replay))return Fail(Out,TEXT("Replay flag must be boolean."));
        double EV=0;if(Input->HasField(TEXT("manual_exposure_ev100"))&&!Input->TryGetNumberField(TEXT("manual_exposure_ev100"),EV))return Fail(Out,TEXT("Exposure must be numeric."));
        if(Fps!=30&&Fps!=60)return Fail(Out,TEXT("fps must be 30 or 60."));
        auto* C=Path.IsEmpty()?Selected():FindObject<UNiagaraComponent>(nullptr,*Path);
        if(!Begin(C,int32(Fps),Replay,Error,float(EV)))return Fail(Out,Error);
    }
    else
    {
        FString Id;Input->TryGetStringField(TEXT("session_id"),Id);
        if(Id.IsEmpty()||Id!=S.Id)return Fail(Out,TEXT("Current session_id required; stale/unowned request refused."));
        if(Action==TEXT("end")){End();Out=Status();return true;}
        if(!Validate(Error))return Fail(Out,Error);
        if(Action==TEXT("pause")){S.Playing=false;S.Target=S.Frame;}
        else if(Action==TEXT("play")){S.Playing=true;S.Accumulator=0;}
        else if(Action==TEXT("restart")||Action==TEXT("reload"))
        {
            S.Playing=false;if(!Restart(Error)){End(Error);return Fail(Out,Error);}
            // Reload stays held at frame zero so Next is immediately available.
        }
        else if(Action==TEXT("capture"))
        {
            if(S.Playing||S.Target!=S.Frame||GFrameCounter<S.ChangedAt+2)return Fail(Out,TEXT("Pause and wait for the ready frame before capture."));
            if(!S.View||!GEditor->GetLevelViewportClients().Contains(S.View)||S.View!=GCurrentLevelEditingViewportClient)return Fail(Out,TEXT("Capture requires the perspective viewport bound at session start; activate it or rebind."));
            auto Args=MakeShared<FJsonObject>();auto* C=S.Component.Get();Args->SetStringField(TEXT("asset_path"),C->GetAsset()->GetPathName());Args->SetStringField(TEXT("source"),TEXT("level"));Args->SetStringField(TEXT("component_path"),C->GetPathName());Args->SetStringField(TEXT("expected_world_package"),C->GetWorld()->GetOutermost()->GetName());Args->SetStringField(TEXT("capture_name"),TEXT("FrameReview"));Args->SetBoolField(TEXT("return_image"),true);
            // Draw while the simulation is held, then drain render commands before reading pixels.
            for(auto* V:GEditor->GetLevelViewportClients())if(V&&V->IsPerspective()&&V->GetWorld()==C->GetWorld()&&V->Viewport){V->Viewport->Draw();}
            FlushRenderingCommands();
            if(!VFXForgeQuickCapture::Capture(Args,Out))return false;
            if(!Validate(Error)){Out->SetBoolField(TEXT("success"),false);Out->SetStringField(TEXT("error_message"),Error);return false;}
            Out->SetObjectField(TEXT("frame_review"),Status());Out->SetStringField(TEXT("age_note"),TEXT("Native age/tick held during framebuffer read; GPU/temporal correspondence requires marker validation."));
            Out->SetStringField(TEXT("render_correspondence"),TEXT("unverified"));
            FString Revision;if(VFXForgeNiagaraStackAudit::CaptureSourceRevision(*C->GetAsset(),Revision))Out->SetStringField(TEXT("source_revision"),Revision);
            Out->SetStringField(TEXT("component_transform"),C->GetComponentTransform().ToString());
            Out->SetStringField(TEXT("attachment_path"),GetPathNameSafe(C->GetAttachParent()));
            Out->SetBoolField(TEXT("world_dirty"),C->GetWorld()->GetOutermost()->IsDirty());
            const auto& Bytes=C->GetOverrideParameters().GetParameterDataArray();
            Out->SetStringField(TEXT("override_value_bytes_crc32"),FString::Printf(TEXT("%08x"),FCrc::MemCrc32(Bytes.GetData(),Bytes.Num())));
            Out->SetStringField(TEXT("override_fingerprint_scope"),TEXT("raw value bytes only; object and DI internal state are not fingerprinted"));
            if(GCurrentLevelEditingViewportClient)
            {
                const auto* V=GCurrentLevelEditingViewportClient;Out->SetBoolField(TEXT("exposure_fixed"),V->ExposureSettings.bFixed);Out->SetNumberField(TEXT("exposure_ev100"),V->ExposureSettings.FixedEV100);
                Out->SetBoolField(TEXT("motion_blur_enabled"),V->EngineShowFlags.MotionBlur);Out->SetBoolField(TEXT("temporal_aa_enabled"),V->EngineShowFlags.TemporalAA);
                Out->SetBoolField(TEXT("selection_outline_enabled"),V->EngineShowFlags.SelectionOutline);
            }
            const FString Manifest=FPaths::GetPath(Out->GetStringField(TEXT("capture_path")))/TEXT("capture.json");
            if(!VFXForgeCaptureNaming::SaveJson(Manifest,Out.ToSharedRef())){Out->SetBoolField(TEXT("success"),false);Out->SetStringField(TEXT("error_message"),TEXT("PNG written; Frame Review metadata write failed."));return false;}return true;
        }
        else if(Action==TEXT("next")||Action==TEXT("previous")||Action==TEXT("seek"))
        {
            if(S.Playing||S.Frame!=S.Target)return Fail(Out,TEXT("Pause and wait for seek to finish first."));
            double Target=Action==TEXT("previous")?FMath::Max(0,S.Frame-1):S.Frame+1;
            if(Action==TEXT("seek")&&!Input->TryGetNumberField(TEXT("frame"),Target))return Fail(Out,TEXT("seek requires integer frame."));
            if(!FMath::IsFinite(Target)||Target<0||Target>18000||Target!=FMath::FloorToDouble(Target))return Fail(Out,TEXT("frame must be integer 0..18000."));
            if(Target<S.Frame)
            {
                if(!S.ReplayAllowed)return Fail(Out,TEXT("Previous requires explicit allow_approximate_replay at begin. This is reset/replay, not exact rewind."));
                if(!Restart(Error)){End(Error);return Fail(Out,Error);}S.Message=TEXT("Restart/replay: particles may differ; world and external inputs are not rewound.");
            }
            S.Target=int32(Target);
        }
        else return Fail(Out,TEXT("Unknown Frame Review action."));
    }
    Out=Status();return true;
}

void VFXForgeFrameReview::Register(FVFXForgeToolRegistry& Registry)
{
    FVFXForgeToolDefinition D;D.ToolsetName=TEXT("VFXReview");D.Name=TEXT("frame_review");
    D.Description=TEXT("Control one real level Niagara component: begin (restarts), status, play, pause, next, previous, seek, restart (reset paused), reload (reset paused), capture, end. Each step is one native tick; frame zero is reset. No assets saved. Previous is opt-in approximate reset/replay. End restores playback flags, not original particle population. One shared UI/MCP session; active session_id required after begin. CPU editor MVP; temporal/GPU capture fidelity unverified.");
    D.InputSchema=MakeShared<FJsonObject>();D.InputSchema->SetStringField(TEXT("type"),TEXT("object"));auto Props=MakeShared<FJsonObject>();
    for(const TCHAR* K:{TEXT("action"),TEXT("session_id"),TEXT("component_path"),TEXT("expected_world_package")}){auto P=MakeShared<FJsonObject>();P->SetStringField(TEXT("type"),TEXT("string"));Props->SetObjectField(K,P);}
    for(const TCHAR* K:{TEXT("fps"),TEXT("frame")}){auto P=MakeShared<FJsonObject>();P->SetStringField(TEXT("type"),TEXT("integer"));Props->SetObjectField(K,P);}
    auto EV=MakeShared<FJsonObject>();EV->SetStringField(TEXT("type"),TEXT("number"));EV->SetStringField(TEXT("description"),TEXT("Fixed viewport EV100 during review, default0, -16..32. Motion blur off. Both restored at End."));Props->SetObjectField(TEXT("manual_exposure_ev100"),EV);
    auto B=MakeShared<FJsonObject>();B->SetStringField(TEXT("type"),TEXT("boolean"));Props->SetObjectField(TEXT("allow_approximate_replay"),B);D.InputSchema->SetObjectField(TEXT("properties"),Props);D.InputSchema->SetArrayField(TEXT("required"),{MakeShared<FJsonValueString>(TEXT("action"))});
    D.Execute.BindStatic(&Execute);FString Error;if(!Registry.RegisterTool(D,Error))UE_LOG(LogTemp,Error,TEXT("Frame Review registration: %s"),*Error);
}
void VFXForgeFrameReview::Shutdown(){End(TEXT("Plugin shutdown"));Review.Reset();}

namespace
{
class SFrameReview final : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SFrameReview):_ShowContextTitle(true){} SLATE_ARGUMENT(bool,ShowContextTitle) SLATE_END_ARGS()
    int32 SeekFrame=0;bool AllowReplay=false;
    FString Note;
    bool NoteDirty=false;
    double NoteSaveAt=0;
    virtual void Tick(const FGeometry& Geometry,const double CurrentTime,const float DeltaTime) override
    {
        SCompoundWidget::Tick(Geometry,CurrentTime,DeltaTime);
        if(NoteDirty&&LastCapture&&NoteSaveAt>0&&FPlatformTime::Seconds()>=NoteSaveAt){NoteSaveAt=0;SaveNote();}
    }
    TSharedPtr<FJsonObject> LastCapture;
    TSharedPtr<SVFXForgeFrameReviewBook> Bookmarks;
    bool SaveNote()
    {
        if(!LastCapture||!NoteDirty)return true;FString Error;
        if(!VFXForgeFrameFeedback::Save(LastCapture,Note,Error)){R().Message=Error;return false;}
        if(Bookmarks&&!Bookmarks->UpdateNote(LastCapture,Note,Error)){R().Message=Error;return false;}
        NoteDirty=false;return true;
    }
    ~SFrameReview(){if(!SaveNote())UE_LOG(LogTemp,Warning,TEXT("Frame Review note could not be saved: %s"),*R().Message);FString E;if(Bookmarks&&!Bookmarks->Flush(E))UE_LOG(LogTemp,Warning,TEXT("Frame Review annotations: %s"),*E);VFXForgeFrameReview::End(TEXT("Panel closed"));}
    FReply CopyImage()
    {
        FString Error;R().Message=VFXForgeFrameFeedback::CopyImage(LastCapture,Error)?TEXT("Image copied — paste into chat first."):Error;return FReply::Handled();
    }
    FReply CopyFeedback()
    {
        if(!SaveNote())return FReply::Handled();
        FString Error;if(VFXForgeFrameFeedback::CopyFeedback(LastCapture,Note,Error)){NoteDirty=false;R().Message=TEXT("Feedback copied.");}
        else R().Message=Error;return FReply::Handled();
    }
    FReply Command(FString Action)
    {
        if(Action==TEXT("toggle_play"))Action=R().Playing?TEXT("pause"):TEXT("play");
        if(Action==TEXT("capture")&&!SaveNote())return FReply::Handled();
        auto I=MakeShared<FJsonObject>();I->SetStringField(TEXT("action"),Action);I->SetStringField(TEXT("session_id"),R().Id);I->SetNumberField(TEXT("frame"),SeekFrame);
        TSharedPtr<FJsonObject> O;if(!VFXForgeFrameReview::Execute(I,O))R().Message=O->GetStringField(TEXT("error_message"));
        else if(Action==TEXT("capture"))
        {
            const bool HadCapture=LastCapture.IsValid();LastCapture=O;if(HadCapture)Note.Reset();NoteDirty=true;
            if(SaveNote())
            {
                FString E;if(Bookmarks&&!Bookmarks->Add(LastCapture,Note,E))R().Message=TEXT("PNG saved, bookmark failed: ")+E;
                else CopyImage();
            }
        }
        else if(Action==TEXT("end"))SaveNote();
        return FReply::Handled();
    }
    void Construct(const FArguments& Args)
    {
        auto Controls=SNew(SHorizontalBox);
        for(const auto& Pair:TArray<TPair<FString,FString>>{{TEXT("Reload"),TEXT("reload")},{TEXT("Play / Pause"),TEXT("toggle_play")},{TEXT("Next"),TEXT("next")}})
            Controls->AddSlot().FillWidth(1).Padding(2)[SNew(SButton).ButtonStyle(&VFXForgeReviewStyle::Button()).HAlign(HAlign_Center).ContentPadding(FMargin(4,7))
                .ToolTipText(FText::FromString(Pair.Value==TEXT("reload")?TEXT("Reset to frame 0 and pause. Use Next to step or Play to run."):TEXT("")))
                .IsEnabled_Lambda([A=Pair.Value]{auto& S=R();if(!S.Component.IsValid())return false;
                    if(A==TEXT("previous"))return S.ReplayAllowed&&!S.Playing&&S.Frame==S.Target;
                    if(A==TEXT("next"))return !S.Playing&&S.Frame==S.Target;
                    if(A==TEXT("capture")||A==TEXT("mark"))return !S.Playing&&S.Frame==S.Target&&GFrameCounter>=S.ChangedAt+2;
                    return true;}).OnClicked_Lambda([this,A=Pair.Value]{return Command(A);})
                [VFXForgeReviewStyle::Content(TAttribute<FText>::CreateLambda([A=Pair.Value,L=Pair.Key]{return FText::FromString(A==TEXT("toggle_play")?(R().Playing?TEXT("Pause"):TEXT("Play")):*L);}),
                    TAttribute<const FSlateBrush*>::CreateLambda([A=Pair.Value]{return FAppStyle::GetBrush(A==TEXT("reload")?TEXT("Icons.Refresh"):(A==TEXT("next")?TEXT("Icons.Next"):(R().Playing?TEXT("PlayWorld.PausePlaySession.Small"):TEXT("Icons.Play"))));}))]];
        auto Playback=SNew(SVerticalBox)
            +SVerticalBox::Slot().AutoHeight().Padding(0,6)[SNew(SHorizontalBox)
                +SHorizontalBox::Slot().FillWidth(1).Padding(2)[SNew(SButton).ButtonStyle(&VFXForgeReviewStyle::Button()).HAlign(HAlign_Center).ContentPadding(FMargin(4,7)).IsEnabled_Lambda([]{return !R().Component.IsValid();}).ToolTipText(FText::FromString(TEXT("Bind the selected CPU Niagara component and restart it at frame 0."))).OnClicked_Lambda([this]{FString E;if(!VFXForgeFrameReview::Begin(Selected(),60,AllowReplay,E))R().Message=E;return FReply::Handled();})[VFXForgeReviewStyle::Content(FText::FromString(TEXT("Bind")),FAppStyle::GetBrush("Icons.Link"))]]
                +SHorizontalBox::Slot().FillWidth(1).Padding(2)[SNew(SButton).ButtonStyle(&VFXForgeReviewStyle::Button()).HAlign(HAlign_Center).ContentPadding(FMargin(4,7)).IsEnabled_Lambda([]{return R().Component.IsValid();}).OnClicked_Lambda([this]{return Command(TEXT("end"));})[VFXForgeReviewStyle::Content(FText::FromString(TEXT("End")),FAppStyle::GetBrush("PlayWorld.StopPlaySession.Small"))]]]
            +SVerticalBox::Slot().AutoHeight()[Controls]


            +SVerticalBox::Slot().AutoHeight().Padding(0,6)[SNew(STextBlock).AutoWrapText(true).Text_Lambda([]{auto& S=R();return FText::FromString(FString::Printf(TEXT("Frame %d   ·   %.3fs   ·   %s"),S.Frame,S.ObservedAge,S.Playing?TEXT("Playing"):(S.Frame!=S.Target?TEXT("Seeking"):TEXT("Paused"))));})]
            +SVerticalBox::Slot().AutoHeight().Padding(2,4)[SNew(SBox).HeightOverride(38)[SNew(SButton).ButtonStyle(&VFXForgeReviewStyle::Button(true)).HAlign(HAlign_Center).ContentPadding(FMargin(6,4)).ToolTipText(FText::FromString(TEXT("Save this frame and copy its image. Paste into chat."))).IsEnabled_Lambda([]{auto& S=R();return S.Component.IsValid()&&!S.Playing&&S.Frame==S.Target&&GFrameCounter>=S.ChangedAt+2;}).OnClicked_Lambda([this]{return Command(TEXT("capture"));})
                [VFXForgeReviewStyle::Content(FText::FromString(TEXT("Capture")),FAppStyle::GetBrush("ClassIcon.CameraComponent"),true)]]];
        auto Feedback=SNew(SVerticalBox)
            +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,6)[SNew(STextBlock).ColorAndOpacity(FSlateColor::UseSubduedForeground()).Text_Lambda([this]{return FText::FromString(LastCapture?FString::Printf(TEXT("Captured frame %.0f · autosave"),LastCapture->GetObjectField(TEXT("frame_review"))->GetNumberField(TEXT("frame"))):TEXT("Capture a frame to attach feedback"));}).AutoWrapText(true)]
            +SVerticalBox::Slot().AutoHeight()[SNew(SBox).HeightOverride(88)[SNew(SMultiLineEditableTextBox).HintText(FText::FromString(TEXT("What needs changing?"))).ToolTipText(FText::FromString(TEXT("Notes belong to the selected captured image, not the live playhead."))).Text_Lambda([this]{return FText::FromString(Note);}).OnTextChanged_Lambda([this](const FText& Value){Note=Value.ToString().Left(8192);NoteDirty=true;NoteSaveAt=FPlatformTime::Seconds()+0.6;})]]
            +SVerticalBox::Slot().AutoHeight().Padding(0,6,0,0)[SNew(SBox).HeightOverride(VFXForgeReviewStyle::ControlHeight)[SNew(SButton).ButtonStyle(&VFXForgeReviewStyle::Button()).HAlign(HAlign_Center).ContentPadding(FMargin(6,4)).ToolTipText(FText::FromString(TEXT("Copy the note and captured-frame context. Paste the image first."))).IsEnabled_Lambda([this]{return LastCapture.IsValid();}).OnClicked_Lambda([this]{return CopyFeedback();})[VFXForgeReviewStyle::Content(FText::FromString(TEXT("Copy feedback")),FAppStyle::GetBrush("GenericCommands.Copy"))]]];
        ChildSlot[SNew(SBox).Padding(12)[SNew(SScrollBox)+SScrollBox::Slot()[SNew(SVerticalBox)
            +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,8)[SNew(STextBlock).Visibility(Args._ShowContextTitle?EVisibility::Visible:EVisibility::Collapsed).Font(FAppStyle::GetFontStyle("BoldFont")).Text_Lambda([]{auto* C=VFXForgeFrameReview::ContextComponent();return FText::FromString(C?GetNameSafe(C->GetAsset()):TEXT("Select a Niagara actor"));}).AutoWrapText(true)]
            +SVerticalBox::Slot().AutoHeight()[VFXForgeReviewStyle::Section(TEXT("Playback"),Playback)]
            +SVerticalBox::Slot().AutoHeight().Padding(0,8)[VFXForgeReviewStyle::Section(TEXT("Feedback"),Feedback)]
            +SVerticalBox::Slot().AutoHeight().Padding(0,8)[SAssignNew(Bookmarks,SVFXForgeFrameReviewBook)
                .OnSelect(TFunction<bool(const TSharedPtr<FJsonObject>&,const FString&)>([this](const TSharedPtr<FJsonObject>& C,const FString& N){if(!SaveNote())return false;LastCapture=C;Note=N;NoteDirty=false;return true;}))
                .OnStatus(TFunction<void(const FString&)>([](const FString& Message){R().Message=Message;}))]
            +SVerticalBox::Slot().AutoHeight().Padding(0,4)[SNew(SBox).Visibility_Lambda([]{return R().Message==TEXT("Ready.")?EVisibility::Collapsed:EVisibility::Visible;}).MaxDesiredHeight(44)[SNew(SScrollBox)+SScrollBox::Slot()[SNew(STextBlock).AutoWrapText(true).Text_Lambda([]{return FText::FromString(R().Message);})]]]
            ]]];
    }
};
}
TSharedRef<SWidget> VFXForgeFrameReview::MakePanel(bool ShowContextTitle){return SNew(SFrameReview).ShowContextTitle(ShowContextTitle);}
UNiagaraComponent* VFXForgeFrameReview::ContextComponent(){return R().Component.IsValid()?R().Component.Get():Selected();}
