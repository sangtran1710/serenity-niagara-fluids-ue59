#if WITH_DEV_AUTOMATION_TESTS
#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "VFXForgeQuickCapture.h"
#include "VFXForgeToolRegistry.h"
#include "VFXForgeCaptureNaming.h"
#include "Editor.h"
#include "LevelEditorViewport.h"
#include "EditorViewportClient.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEditorModule.h"
#include "ViewModels/NiagaraSystemViewModel.h"
#include "NiagaraEmitter.h"
#include "NiagaraComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Dom/JsonObject.h"
#include "UObject/Package.h"
#include "RHI.h"

namespace
{
class FForgeCaptureStep : public IAutomationLatentCommand
{
public:
    explicit FForgeCaptureStep(TFunction<void()> In):Action(MoveTemp(In)){}
    bool Update() override{Action();return true;}
    TFunction<void()> Action;
};
struct FCaptureFixture
{
    UNiagaraSystem* System=nullptr;
    UNiagaraComponent* Component=nullptr;
    AActor* Actor=nullptr;
    FAutomationTestBase* Test=nullptr;
    TSharedPtr<FJsonObject> Receipts=MakeShared<FJsonObject>();
    void Capture(const TCHAR* Source)
    {
        FVFXForgeToolRegistry Registry;VFXForgeQuickCapture::Register(Registry);
        auto Call=[&](const TSharedPtr<FJsonObject>& Args,TSharedPtr<FJsonObject>& Out){return Registry.ExecuteTool(TEXT("VFXReview"),TEXT("capture_vfx_frame"),Args,Out);};
        auto Input=MakeShared<FJsonObject>();Input->SetStringField(TEXT("asset_path"),System->GetPathName());Input->SetStringField(TEXT("source"),Source);Input->SetStringField(TEXT("capture_name"),FString(TEXT("Fixture_"))+Source);
        if(FString(Source)==TEXT("level"))Input->SetStringField(TEXT("component_path"),Component->GetPathName());
        FEditorViewportClient* Client=nullptr;UNiagaraComponent* Target=Component;
        if(FString(Source)==TEXT("niagara_preview"))
        {
            auto VM=FModuleManager::LoadModuleChecked<FNiagaraEditorModule>(TEXT("NiagaraEditor")).GetExistingViewModelForSystem(System);
            Target=VM?VM->GetPreviewComponent():nullptr;
            for(auto* C:GEditor->GetAllViewportClients())if(Target&&C&&C->GetWorld()==Target->GetWorld())Client=C;
        }
        else Client=GCurrentLevelEditingViewportClient;
        if(!Test->TestNotNull(TEXT("Fixture target viewport"),Client)||!Target)return;
        const auto Location=Client->GetViewLocation();const auto Rotation=Client->GetViewRotation();const auto Flags=Client->EngineShowFlags.ToString();const bool Realtime=Client->IsRealtime(),Paused=Target->IsPaused(),Dirty=System->GetOutermost()->IsDirty();const int32 Seed=Target->GetRandomSeedOffset();const int32 Selected=GEditor->GetSelectedActorCount();
        TSharedPtr<FJsonObject> Result;
        const bool Good=Call(Input,Result);
        Test->TestTrue(FString(TEXT("Rendered current frame "))+Source,Good);
        if(!Good){if(Result)Test->AddError(Result->GetStringField(TEXT("error_code")));return;}
        Test->TestTrue(TEXT("Camera preserved"),Location==Client->GetViewLocation()&&Rotation==Client->GetViewRotation());
        Test->TestTrue(TEXT("Rendering flags preserved"),Flags==Client->EngineShowFlags.ToString());
        Test->TestEqual(TEXT("Realtime preserved"),Client->IsRealtime(),Realtime);Test->TestEqual(TEXT("Paused preserved"),Target->IsPaused(),Paused);Test->TestEqual(TEXT("Seed preserved"),Target->GetRandomSeedOffset(),Seed);Test->TestEqual(TEXT("Selection preserved"),GEditor->GetSelectedActorCount(),Selected);Test->TestEqual(TEXT("Source dirty state preserved"),System->GetOutermost()->IsDirty(),Dirty);
        Test->TestEqual(TEXT("Visibility remains unclaimed"),Result->GetStringField(TEXT("effect_visibility")),FString(TEXT("unknown")));
        TArray<TSharedPtr<FJsonValue>> Content;FString Error;Test->TestTrue(TEXT("Rendered PNG becomes MCP image"),VFXForgeQuickCapture::AppendImage(Result,Content,Error));Test->TestEqual(TEXT("One image block"),Content.Num(),1);
        Receipts->SetObjectField(Source,Result);
        if(FString(Source)==TEXT("level"))
        {
            auto Missing=MakeShared<FJsonObject>();Missing->SetStringField(TEXT("asset_path"),System->GetPathName());Missing->SetStringField(TEXT("source"),TEXT("niagara_preview"));
            Test->TestFalse(TEXT("Unavailable Preview does not fall back"),Call(Missing,Result));Test->TestEqual(TEXT("No-preview code"),Result->GetStringField(TEXT("error_code")),FString(TEXT("NO_MATCHING_VISIBLE_NIAGARA_PREVIEW")));
            Input->SetStringField(TEXT("component_path"),TEXT("/Engine/Transient.ExpiredCaptureTarget"));Test->TestFalse(TEXT("Expired component refused"),Call(Input,Result));
            Input->SetStringField(TEXT("component_path"),Component->GetPathName());
            auto* Other=NewObject<UNiagaraComponent>(Actor);Other->SetAsset(System);Other->RegisterComponent();Input->RemoveField(TEXT("component_path"));
            Test->TestFalse(TEXT("Multiple components require selector"),Call(Input,Result));Test->TestEqual(TEXT("Ambiguous component code"),Result->GetStringField(TEXT("error_code")),FString(TEXT("COMPONENT_CONTEXT_AMBIGUOUS")));Other->DestroyComponent();Input->SetStringField(TEXT("component_path"),Component->GetPathName());
        }
        Input->SetStringField(TEXT("expected_world_package"),TEXT("/Game/DefinitelyWrongWorld"));
        Test->TestFalse(TEXT("Wrong world refused"),Call(Input,Result));Test->TestEqual(TEXT("Wrong-world code"),Result->GetStringField(TEXT("error_code")),FString(TEXT("WORLD_PACKAGE_MISMATCH")));
        Test->TestTrue(TEXT("Failure preserves camera and flags"),Location==Client->GetViewLocation()&&Rotation==Client->GetViewRotation()&&Flags==Client->EngineShowFlags.ToString());
    }
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeQuickCaptureRenderedTest,"VFXForge.QuickCapture.Rendered.NativeViewports",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FForgeQuickCaptureRenderedTest::RunTest(const FString&)
{
    if(GUsingNullRHI){AddWarning(TEXT("Rendered acceptance requires a separate real-RHI run; not verified by NullRHI."));return true;}
    auto F=MakeShared<FCaptureFixture>();F->Test=this;
    auto* Package=CreatePackage(TEXT("/Game/VFXForge/Tests/NS_QuickCaptureFixture"));
    F->System=NewObject<UNiagaraSystem>(Package,TEXT("NS_QuickCaptureFixture"),RF_Public|RF_Standalone);UNiagaraSystemFactoryNew::InitializeSystem(F->System,true);
    auto* Source=LoadObject<UNiagaraEmitter>(nullptr,TEXT("/Niagara/DefaultAssets/Templates/Emitters/SingleLoopingParticle.SingleLoopingParticle"));
    if(!TestNotNull(TEXT("Native sprite template"),Source))return false;
    FNiagaraEditorUtilities::AddEmitterToSystem(*F->System,*Source,Source->GetExposedVersion().VersionGuid,true);
    F->System->RequestCompile(false,nullptr,nullptr);F->System->WaitForCompilationComplete(false,false);
    F->Actor=GEditor->GetEditorWorldContext().World()->SpawnActor<AActor>();F->Actor->SetActorLocation(FVector(0,0,100));
    F->Component=NewObject<UNiagaraComponent>(F->Actor);F->Actor->SetRootComponent(F->Component);F->Component->SetAsset(F->System);F->Component->SetForceSolo(true);F->Component->RegisterComponent();F->Component->Activate(true);F->Component->SetWorldLocation(FVector(0,0,100));F->Component->AdvanceSimulation(12,1.0f/60);F->Component->SetPaused(true);
    if(auto* C=GCurrentLevelEditingViewportClient){C->SetViewLocation(FVector(200,0,100));C->SetViewRotation(FRotator(0,180,0));C->SetRealtime(true);C->Invalidate();}
    ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(4));
    AddCommand(new FForgeCaptureStep([F]{F->Capture(TEXT("level"));GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(F->System);}));
    ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(4));
    AddCommand(new FForgeCaptureStep([F]{F->Capture(TEXT("niagara_preview"));VFXForgeCaptureNaming::SaveJson(FPaths::ProjectSavedDir()/TEXT("Forge/QuickCaptureRendered.json"),F->Receipts.ToSharedRef());GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->CloseAllEditorsForAsset(F->System);F->Actor->Destroy();F->System->GetOutermost()->SetDirtyFlag(false);F->System->ClearFlags(RF_Public|RF_Standalone);}));
    return true;
}
#endif
