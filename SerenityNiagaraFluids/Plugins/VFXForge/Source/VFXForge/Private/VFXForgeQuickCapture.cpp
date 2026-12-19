#include "VFXForgeQuickCapture.h"
#include "VFXForgeReviewGate.h"
#include "VFXForgeToolRegistry.h"
#include "VFXForgeCaptureNaming.h"
#include "VFXForgeViewportImageUtils.h"
#include "VFXForgeNiagaraInspection.h"
#include "NiagaraSystem.h"
#include "NiagaraComponent.h"
#include "NiagaraEditorModule.h"
#include "ViewModels/NiagaraSystemViewModel.h"
#include "Editor.h"
#include "EditorViewportClient.h"
#include "LevelEditorViewport.h"
#include "SEditorViewport.h"
#include "Slate/SceneViewport.h"
#include "Widgets/SViewport.h"
#include "Widgets/SWindow.h"
#include "Framework/Application/SlateApplication.h"
#include "Layout/WidgetPath.h"
#include "Engine/World.h"
#include "UObject/UObjectIterator.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/FileHelper.h"
#include "Misc/Base64.h"
#include "HAL/PlatformProcess.h"

namespace
{
bool Fail(TSharedPtr<FJsonObject>& Out,const FString& Code,const FString& Message)
{Out=MakeShared<FJsonObject>();Out->SetBoolField(TEXT("success"),false);Out->SetBoolField(TEXT("file_written"),false);Out->SetStringField(TEXT("error_code"),Code);Out->SetStringField(TEXT("error_message"),Message);return false;}
FString String(const TSharedPtr<FJsonObject>& O,const TCHAR* K){FString S;if(O)O->TryGetStringField(K,S);return S;}
bool Visible(const TSharedPtr<SWidget>& Widget)
{
    if(!Widget||!FSlateApplication::IsInitialized())return false;
    FWidgetPath Path;
    const auto Window=FSlateApplication::Get().FindWidgetWindow(Widget.ToSharedRef());
    return Window&&Window->IsVisible()&&!Window->IsWindowMinimized()&&FSlateApplication::Get().GeneratePathToWidgetUnchecked(Widget.ToSharedRef(),Path,EVisibility::Visible);
}
}

bool VFXForgeQuickCapture::Capture(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& Out)
{
    if(!IsInGameThread()||!GEditor||!Input)return Fail(Out,TEXT("EDITOR_GAME_THREAD_REQUIRED"),TEXT("A live editor game thread is required."));
    if(!FSlateApplication::IsInitialized())return Fail(Out,TEXT("SLATE_NOT_INITIALIZED"),TEXT("No visible editor viewport is available."));
    if(FSlateApplication::Get().GetActiveModalWindow())return Fail(Out,TEXT("EDITOR_MODAL_ACTIVE"),TEXT("A modal editor dialog obstructs capture."));
    for(const TCHAR* K:{TEXT("asset_path"),TEXT("source"),TEXT("component_path"),TEXT("expected_world_package"),TEXT("capture_name"),TEXT("mode")})
    {FString Value;if(Input->HasField(K)&&!Input->TryGetStringField(K,Value))return Fail(Out,TEXT("INVALID_ARGUMENT"),FString(K)+TEXT(" must be a string."));}
    FString Asset=String(Input,TEXT("asset_path")),Source=String(Input,TEXT("source")),Name=String(Input,TEXT("capture_name"));
    if(Source.IsEmpty())Source=TEXT("auto");if(Name.IsEmpty())Name=TEXT("QuickFrame");
    if(Source!=TEXT("auto")&&Source!=TEXT("niagara_preview")&&Source!=TEXT("level"))return Fail(Out,TEXT("INVALID_ARGUMENT"),TEXT("source must be auto, niagara_preview or level."));
    if(Input->HasField(TEXT("mode"))&&String(Input,TEXT("mode"))!=TEXT("current_frame"))return Fail(Out,TEXT("INVALID_ARGUMENT"),TEXT("Only mode=current_frame is supported; use the controlled sequence tool for seeking."));
    bool ReturnImage=true;if(Input->HasField(TEXT("return_image"))&&!Input->TryGetBoolField(TEXT("return_image"),ReturnImage))return Fail(Out,TEXT("INVALID_ARGUMENT"),TEXT("return_image must be boolean."));
    if(!VFXForgeCaptureNaming::ValidName(Name))return Fail(Out,TEXT("INVALID_ARGUMENT"),TEXT("capture_name must be a readable letters/digits/underscore label."));
    FString Code,Message;auto* System=FVFXForgeNiagaraInspection::LoadSystem(Asset,Code,Message);
    if(!System)return Fail(Out,Code,Message);
    TSharedPtr<FJsonObject> StackGate;if(!VFXForgeReviewGate::Check(System->GetPathName(),StackGate)){Out=StackGate;return false;}
    if(System->HasOutstandingCompilationRequests())return Fail(Out,TEXT("COMPILE_PENDING"),TEXT("Wait for the target system compile to finish."));
    const bool Dirty=System->GetOutermost()->IsDirty();
    UNiagaraComponent* Component=nullptr;FEditorViewportClient* Client=nullptr;TSharedPtr<SViewport> PreviewWidget;
    FString Used,Fallback;
    const FString ComponentPath=String(Input,TEXT("component_path"));
    // An explicit level component is authoritative; auto never ignores it in
    // favor of an unrelated preview instance of the same system.
    if(Source!=TEXT("level")&&ComponentPath.IsEmpty())
    {
        auto VM=FModuleManager::LoadModuleChecked<FNiagaraEditorModule>(TEXT("NiagaraEditor")).GetExistingViewModelForSystem(System);
        auto* Preview=VM?VM->GetPreviewComponent():nullptr;
        TArray<TPair<FEditorViewportClient*,TSharedPtr<SViewport>>> Matches;
        if(Preview&&Preview->GetAsset()==System)for(auto* C:GEditor->GetAllViewportClients())
        {
            if(!C||C->GetWorld()!=Preview->GetWorld())continue;
            auto EditorWidget=C->GetEditorViewportWidget();auto Scene=EditorWidget?EditorWidget->GetSceneViewport():nullptr;
            auto W=Scene?Scene->GetViewportWidget().Pin():nullptr;
            if(Scene&&C->Viewport==Scene.Get()&&Visible(W))Matches.Add({C,W});
        }
        if(Matches.Num()>1)return Fail(Out,TEXT("AMBIGUOUS_NIAGARA_PREVIEW"),TEXT("More than one visible viewport matches the target native preview world."));
        if(Matches.Num()==1){Component=Preview;Client=Matches[0].Key;PreviewWidget=Matches[0].Value;Used=TEXT("niagara_preview");}
        else Fallback=TEXT("no_matching_visible_niagara_preview");
    }
    else if(Source==TEXT("niagara_preview"))return Fail(Out,TEXT("INVALID_ARGUMENT"),TEXT("component_path selects a level component; use source=level or auto."));
    if(!Client&&Source==TEXT("niagara_preview"))return Fail(Out,TEXT("NO_MATCHING_VISIBLE_NIAGARA_PREVIEW"),TEXT("No visible viewport is bound to the target's native preview world; no fallback was selected."));
    if(!Client)
    {
        UWorld* World=GEditor->GetEditorWorldContext().World();
        if(!World)return Fail(Out,TEXT("NO_EDITOR_WORLD"),TEXT("No active editor world exists."));
        TArray<UNiagaraComponent*> Candidates;
        for(TObjectIterator<UNiagaraComponent> It;It;++It)
            if(!It->HasAnyFlags(RF_ClassDefaultObject)&&It->GetAsset()==System&&It->GetWorld()==World&&It->GetOwner())
                if(ComponentPath.IsEmpty()||It->GetPathName()==ComponentPath)Candidates.Add(*It);
        if(Candidates.Num()!=1)return Fail(Out,Candidates.IsEmpty()?TEXT("COMPONENT_CONTEXT_NOT_FOUND"):TEXT("COMPONENT_CONTEXT_AMBIGUOUS"),TEXT("Select one exact component_path of the requested system in the active editor world."));
        Component=Candidates[0];
        auto Match=[&](FLevelEditorViewportClient* C){return C&&C->Viewport&&C->IsPerspective()&&C->GetWorld()==World;};
        if(Match(GCurrentLevelEditingViewportClient))Client=GCurrentLevelEditingViewportClient;
        else
        {
            TArray<FLevelEditorViewportClient*> LevelClients;
            for(auto* C:GEditor->GetLevelViewportClients())if(Match(C)){auto W=C->GetEditorViewportWidget();auto Scene=W?W->GetSceneViewport():nullptr;if(Scene&&Visible(Scene->GetViewportWidget().Pin()))LevelClients.Add(C);}
            if(LevelClients.Num()==1)Client=LevelClients[0];
        }
        if(!Client)return Fail(Out,TEXT("LEVEL_VIEWPORT_UNAVAILABLE_OR_AMBIGUOUS"),TEXT("No unique visible Perspective viewport matches the active editor world."));
        auto W=Client->GetEditorViewportWidget();if(!W||!W->GetSceneViewport()||!Visible(W->GetSceneViewport()->GetViewportWidget().Pin()))return Fail(Out,TEXT("VIEWPORT_NOT_VISIBLE"),TEXT("The selected viewport is not visible."));
        Used=TEXT("level");
    }
    const FString Expected=String(Input,TEXT("expected_world_package"));
    if(!Expected.IsEmpty()&&Component->GetWorld()->GetOutermost()->GetName()!=Expected)return Fail(Out,TEXT("WORLD_PACKAGE_MISMATCH"),TEXT("Target world differs from expected_world_package."));
    TArray<FColor> Pixels;FIntPoint Size;
    // No Draw, simulation step, realtime toggle, camera/show-flag change, or
    // actor selection change: this captures the currently displayed frame.
    if(PreviewWidget)
    {
        FIntVector SlateSize;
        if(!FSlateApplication::Get().TakeScreenshot(PreviewWidget.ToSharedRef(),Pixels,SlateSize))return Fail(Out,TEXT("CAPTURE_FAILED"),TEXT("Slate could not read the bound Preview viewport."));
        Size=FIntPoint(SlateSize.X,SlateSize.Y);
    }
    else
    {
        Size=Client->Viewport->GetSizeXY();
        if(Size.X<16||Size.Y<16||Size.X>8192||Size.Y>8192||int64(Size.X)*Size.Y>16777216)return Fail(Out,TEXT("CAPTURE_SIZE_UNSUPPORTED"),TEXT("Viewport bitmap is outside capture limits."));
        if(!Client->Viewport->ReadPixels(Pixels))return Fail(Out,TEXT("CAPTURE_FAILED"),TEXT("Level viewport pixels could not be read."));
    }
    if(Size.X<16||Size.Y<16||Size.X>8192||Size.Y>8192||int64(Size.X)*Size.Y>16777216)return Fail(Out,TEXT("CAPTURE_SIZE_UNSUPPORTED"),TEXT("Viewport bitmap is outside capture limits."));
    FString Effect=System->GetName();Effect.RemoveFromStart(TEXT("NS_"));if(!VFXForgeCaptureNaming::ValidName(Effect))Effect=TEXT("NiagaraEffect");
    VFXForgeCaptureNaming::FReservation Reservation;
    if(!Reservation.Acquire(FPaths::ProjectSavedDir()/TEXT("Forge/Effects"),Effect,Name))return Fail(Out,TEXT("CAPTURE_RESERVATION_FAILED"),Reservation.Error);
    const FString Path=FPaths::ConvertRelativePathToFull(Reservation.Directory/TEXT("frame.png"));int64 Bytes=0;FString WriteError;
    if(!VFXForgeViewportImage::WriteOpaquePng(Pixels,Size,Path,Bytes,WriteError))return Fail(Out,TEXT("CAPTURE_WRITE_FAILED"),WriteError);
    FString Hash;VFXForgeSourceArt::FFailure Failure;
    if(!VFXForgeSourceArt::HashFile(Path,Hash,Failure)){Fail(Out,TEXT("CAPTURE_HASH_FAILED"),TEXT("Written PNG could not be hashed."));Out->SetBoolField(TEXT("file_written"),true);Out->SetStringField(TEXT("capture_path"),Path);return false;}
    Out=MakeShared<FJsonObject>();Out->SetBoolField(TEXT("success"),true);Out->SetBoolField(TEXT("file_written"),true);
    Out->SetStringField(TEXT("capture_id"),Reservation.CaptureId);Out->SetStringField(TEXT("capture_path"),Path);Out->SetStringField(TEXT("image_sha256"),Hash);
    Out->SetStringField(TEXT("source_used"),Used);if(!Fallback.IsEmpty())Out->SetStringField(TEXT("fallback_reason"),Fallback);
    Out->SetStringField(TEXT("asset_path"),System->GetPathName());Out->SetStringField(TEXT("component_path"),Component->GetPathName());
    Out->SetStringField(TEXT("world_package"),Component->GetWorld()->GetOutermost()->GetName());Out->SetStringField(TEXT("project_dir"),FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()));
    Out->SetNumberField(TEXT("process_id"),FPlatformProcess::GetCurrentProcessId());Out->SetStringField(TEXT("viewport_identity"),FString::Printf(TEXT("viewport_%p"),Client->Viewport));
    Out->SetNumberField(TEXT("width"),Size.X);Out->SetNumberField(TEXT("height"),Size.Y);Out->SetNumberField(TEXT("file_size_bytes"),Bytes);
    Out->SetStringField(TEXT("captured_at_utc"),FDateTime::UtcNow().ToIso8601());Out->SetStringField(TEXT("mode"),TEXT("current_frame"));
    Out->SetStringField(TEXT("effect_visibility"),TEXT("unknown"));Out->SetStringField(TEXT("review_status"),TEXT("requires_image_inspection"));
    Out->SetStringField(TEXT("target_in_frame"),TEXT("not_measured"));Out->SetBoolField(TEXT("simulation_advanced"),false);Out->SetBoolField(TEXT("state_restored"),true);
    Out->SetBoolField(TEXT("realtime"),Client->IsRealtime());Out->SetBoolField(TEXT("paused"),Component->IsPaused());Out->SetNumberField(TEXT("random_seed_offset"),Component->GetRandomSeedOffset());
    auto Camera=MakeShared<FJsonObject>();Camera->SetStringField(TEXT("location"),Client->GetViewLocation().ToString());Camera->SetStringField(TEXT("rotation"),Client->GetViewRotation().ToString());Camera->SetNumberField(TEXT("fov"),Client->ViewFOV);Out->SetObjectField(TEXT("camera"),Camera);
    Out->SetStringField(TEXT("age_note"),TEXT("current framebuffer; no exact simulation age certificate"));Out->SetBoolField(TEXT("return_image"),ReturnImage);
    Out->SetStringField(TEXT("exposure_note"),TEXT("current viewport exposure retained; no measured exposure certificate"));
    if(System->GetOutermost()->IsDirty()!=Dirty){Out->SetBoolField(TEXT("success"),false);Out->SetBoolField(TEXT("state_restored"),false);Out->SetStringField(TEXT("error_code"),TEXT("CAPTURE_DIRTY_STATE_CHANGED"));return false;}
    for(const auto& Pair:StackGate->Values)Out->SetField(Pair.Key,Pair.Value);
    Out->SetStringField(TEXT("view_coverage"),TEXT("single_view"));
    if(!VFXForgeCaptureNaming::SaveJson(Reservation.Directory/TEXT("capture.json"),Out.ToSharedRef())||!Reservation.Finish(TEXT("complete"),TEXT("capture.json")))
    {Out->SetBoolField(TEXT("success"),false);Out->SetStringField(TEXT("error_code"),TEXT("CAPTURE_MANIFEST_FAILED"));return false;}
    return true;
}

bool VFXForgeQuickCapture::AppendImage(const TSharedPtr<FJsonObject>& Result,TArray<TSharedPtr<FJsonValue>>& Content,FString& Error)
{
    bool Return=false,Written=false;
    if(!Result||!Result->TryGetBoolField(TEXT("return_image"),Return)||!Return)return true;
    if(!Result->TryGetBoolField(TEXT("file_written"),Written)||!Written){Error=TEXT("No written capture artifact.");return false;}
    FString Path=String(Result,TEXT("capture_path")),Canonical,Root;
    if(!VFXForgeSourceArt::CanonicalPath(Path,Canonical)||!VFXForgeSourceArt::CanonicalPath(FPaths::ProjectSavedDir()/TEXT("Forge/Effects"),Root)||!FPaths::IsUnderDirectory(Canonical,Root)||FPaths::GetCleanFilename(Canonical)!=TEXT("frame.png"))
    {Error=TEXT("Image artifact is outside the canonical capture root.");return false;}
    FString Hash;VFXForgeSourceArt::FFailure Failure;
    if(!VFXForgeSourceArt::HashFile(Canonical,Hash,Failure)||Hash!=String(Result,TEXT("image_sha256"))){Error=TEXT("Image artifact identity changed.");return false;}
    TArray<uint8> Bytes;
    if(IFileManager::Get().FileSize(*Canonical)>8*1024*1024){Error=TEXT("PNG exceeds the 8 MiB inline limit; use the full-resolution artifact path.");return false;}
    if(!FFileHelper::LoadFileToArray(Bytes,*Canonical)||Bytes.Num()<8||Bytes[0]!=137||Bytes[1]!=80||Bytes[2]!=78||Bytes[3]!=71){Error=TEXT("Image artifact is not a readable PNG.");return false;}
    auto Image=MakeShared<FJsonObject>();Image->SetStringField(TEXT("type"),TEXT("image"));Image->SetStringField(TEXT("mimeType"),TEXT("image/png"));Image->SetStringField(TEXT("data"),FBase64::Encode(Bytes));Content.Add(MakeShared<FJsonValueObject>(Image));return true;
}

void VFXForgeQuickCapture::Register(FVFXForgeToolRegistry& Registry)
{
    FVFXForgeToolDefinition Tool;Tool.ToolsetName=TEXT("VFXReview");Tool.Name=TEXT("capture_vfx_frame");
    Tool.Description=TEXT("Capture one current frame from an identity-matched native Niagara Preview or Level viewport. Auto falls back explicitly; component_path selects an exact level instance. Returns PNG + metadata and optional MCP image. Does not advance simulation, move camera, start PIE or change editor state. file_written does not certify effect visibility.");
    Tool.InputSchema=MakeShared<FJsonObject>();Tool.InputSchema->SetStringField(TEXT("type"),TEXT("object"));Tool.InputSchema->SetBoolField(TEXT("additionalProperties"),false);
    auto P=MakeShared<FJsonObject>();
    for(const TCHAR* K:{TEXT("asset_path"),TEXT("source"),TEXT("component_path"),TEXT("expected_world_package"),TEXT("capture_name"),TEXT("mode")}){auto V=MakeShared<FJsonObject>();V->SetStringField(TEXT("type"),TEXT("string"));P->SetObjectField(K,V);}
    auto B=MakeShared<FJsonObject>();B->SetStringField(TEXT("type"),TEXT("boolean"));P->SetObjectField(TEXT("return_image"),B);
    P->GetObjectField(TEXT("source"))->SetArrayField(TEXT("enum"),{MakeShared<FJsonValueString>(TEXT("auto")),MakeShared<FJsonValueString>(TEXT("niagara_preview")),MakeShared<FJsonValueString>(TEXT("level"))});
    Tool.InputSchema->SetObjectField(TEXT("properties"),P);Tool.InputSchema->SetArrayField(TEXT("required"),{MakeShared<FJsonValueString>(TEXT("asset_path"))});
    Tool.Execute=FVFXForgeToolExecute::CreateStatic(&Capture);FString Error;Registry.RegisterTool(Tool,Error);
}
