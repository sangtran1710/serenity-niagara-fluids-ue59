#pragma once

#include "CoreMinimal.h"

namespace VFXForgeEditorRestart
{
bool CanRestart();
void Request();
void Shutdown();
// Build a fresh launch line: never replay automation, ExecCmds or Python scripts.
FString BuildLaunchArguments(const FString& SavedMapPackage);
#if WITH_DEV_AUTOMATION_TESTS
// Intercepts the final native restart request only; no process or save bypass.
void SetRequestObserverForTests(TFunction<void(const FString&)> Observer);
bool ClearCancelledRequestForTests(const FString& OwnedProject);
void SetShutdownAcceptedForTests(bool Value);
#endif
}
