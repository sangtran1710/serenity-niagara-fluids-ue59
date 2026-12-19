#include "VFXForgeEditorRestart.h"
#include "VFXForgeCacheCleanup.h"
#include "VFXForgeReviewSweep.h"
#include "VFXForgeReviewLabBridge.h"
#include "VFXForgeSceneOperations.h"
#include "Editor.h"
#include "Engine/World.h"
#include "UnrealEdMisc.h"
#include "Misc/Paths.h"
#include "Misc/PackageName.h"
#include "HAL/IConsoleManager.h"
#include "Containers/Ticker.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"

namespace VFXForgeEditorRestart
{
namespace
{
FTSTicker::FDelegateHandle CancellationTicker;
FDelegateHandle ShutdownAcceptedHandle;
bool RestartPending = false;
bool ShutdownAccepted = false;
void Notify(const FText& Message);
bool ClearCancelledRequest(const FString& OwnedProject)
{
	if (IsEngineExitRequested() || ShutdownAccepted) return false;
	if (FSlateApplication::Get().GetActiveModalWindow().IsValid() || GIsSlowTask
		|| (GEngine && GEngine->DeferredCommands.Contains(TEXT("CLOSE_SLATE_MAINFRAME")))) return true;
	// The deferred native close attempt returned to an interactive editor. It was
	// cancelled/vetoed; do not leave a restart pending for an unrelated later exit.
	if (FUnrealEdMisc::Get().GetPendingProjectName() == OwnedProject)
	{
		FUnrealEdMisc::Get().ClearPendingProjectName();
		Notify(NSLOCTEXT("VFXForge", "RestartCancelled", "Restart cancelled or blocked. The editor is still open."));
		UE_LOG(LogTemp, Display, TEXT("Forge Restart Editor: native close was cancelled or blocked; pending restart cleared."));
	}
	RestartPending = false;
	FEditorDelegates::OnShutdownPostPackagesSaved.Remove(ShutdownAcceptedHandle);
	return false;
}
#if WITH_DEV_AUTOMATION_TESTS
TFunction<void(const FString&)> RequestObserver;
#endif
void Notify(const FText& Message)
{
	FNotificationInfo Info(Message); Info.ExpireDuration = 6.0f;
	FSlateNotificationManager::Get().AddNotification(Info);
}
FAutoConsoleCommand RestartCommand(TEXT("VFXForge.RestartEditor"),
	TEXT("Restart this editor through Unreal's normal close/save workflow. Unsaved packages prompt Save Selected / Don't Save / Cancel. Never invoke during an unattended script with unsaved work."),
	FConsoleCommandDelegate::CreateStatic(&Request));
}

bool CanRestart()
{
	return IsInGameThread() && GEditor && !GEditor->PlayWorld && !GIsSlowTask && !IsEngineExitRequested() && !RestartPending
		&& FPaths::IsProjectFilePathSet() && FPaths::FileExists(FPaths::GetProjectFilePath())
		&& !VFXForgeCacheCleanup::IsRunning() && !VFXForgeReviewSweep::IsRunning()
		&& !FVFXForgeSceneOperations::HasActiveCacheCapture() && !VFXForgeReviewLabBridge::HasActiveJobs()
		&& FSlateApplication::IsInitialized() && !FSlateApplication::Get().GetActiveModalWindow().IsValid();
}

FString BuildLaunchArguments(const FString& SavedMapPackage)
{
	// Only a real saved map is a valid startup target. Untitled maps use normal
	// startup behavior; choosing Save As in the native dialog still saves the map.
	if (FPackageName::IsValidLongPackageName(SavedMapPackage) && !SavedMapPackage.StartsWith(TEXT("/Temp/"))
		&& FPackageName::DoesPackageExist(SavedMapPackage) && !SavedMapPackage.Contains(TEXT("\"")))
		return FString::Printf(TEXT("\"%s\""), *SavedMapPackage);
	// Keep the native Unreal startup splash; do not replay this process's flags.
	return FString();
}

void Request()
{
	if (!CanRestart())
	{
		Notify(NSLOCTEXT("VFXForge", "RestartBusy", "Finish Play, capture/cleanup jobs and open dialogs before restarting the editor."));
		return;
	}
	// Unreal's unattended close path skips the save prompt. Never let this UI
	// convenience accidentally turn an automated call into silent data loss.
#if WITH_DEV_AUTOMATION_TESTS
	const bool ObservedTest = bool(RequestObserver);
#else
	const bool ObservedTest = false;
#endif
	if ((FApp::IsUnattended() || GIsRunningUnattendedScript) && !ObservedTest)
	{
		UE_LOG(LogTemp, Warning, TEXT("Forge Restart Editor refused: an interactive editor is required for native unsaved-package choices."));
		return;
	}
	UWorld* World = GEditor->GetEditorWorldContext().World();
	const FString Map = World ? World->GetOutermost()->GetName() : FString();
	const FString Arguments = BuildLaunchArguments(Map);
#if WITH_DEV_AUTOMATION_TESTS
	if (RequestObserver) { RequestObserver(Arguments); return; }
#endif
	UE_LOG(LogTemp, Display, TEXT("Forge Restart Editor: requesting native restart of %s; launch arguments: %s. Dirty package choices remain owned by Unreal."), *FPaths::GetProjectFilePath(), *Arguments);
	// MainFrame owns the Save Selected / Don't Save / Cancel dialog and checks
	// failed/cancelled saves, tab/plugin vetoes and lighting/import activity.
	// Do not clear package dirty flags, suppress dialogs or spawn a second process.
	Notify(NSLOCTEXT("VFXForge", "RestartRequested", "Restart requested. Save changes if prompted. Unreal startup progress will appear; loading time varies by project."));
	ShutdownAccepted = false;
	FEditorDelegates::OnShutdownPostPackagesSaved.Remove(ShutdownAcceptedHandle);
	ShutdownAcceptedHandle = FEditorDelegates::OnShutdownPostPackagesSaved.AddLambda([] { ShutdownAccepted = true; });
	FUnrealEdMisc::Get().RestartEditor(false, Arguments);
	const FString OwnedProject = FUnrealEdMisc::Get().GetPendingProjectName();
	if (!OwnedProject.IsEmpty())
	{
		RestartPending = true;
		CancellationTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([OwnedProject](float)
		{
			return ClearCancelledRequest(OwnedProject);
		}), 0.5f);
	}
	else
	{
		FEditorDelegates::OnShutdownPostPackagesSaved.Remove(ShutdownAcceptedHandle);
		Notify(NSLOCTEXT("VFXForge", "RestartNotStarted", "Restart did not start. Finish any blocking editor task and try again."));
	}
}

void Shutdown()
{
	FTSTicker::GetCoreTicker().RemoveTicker(CancellationTicker);
	FEditorDelegates::OnShutdownPostPackagesSaved.Remove(ShutdownAcceptedHandle);
	RestartPending = false;
}

#if WITH_DEV_AUTOMATION_TESTS
void SetRequestObserverForTests(TFunction<void(const FString&)> Observer) { RequestObserver = MoveTemp(Observer); }
bool ClearCancelledRequestForTests(const FString& OwnedProject) { return ClearCancelledRequest(OwnedProject); }
void SetShutdownAcceptedForTests(bool Value) { ShutdownAccepted = Value; }
#endif
}
