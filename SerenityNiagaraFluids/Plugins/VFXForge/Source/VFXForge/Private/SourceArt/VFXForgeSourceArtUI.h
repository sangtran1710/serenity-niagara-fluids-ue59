#pragma once
#include "CoreMinimal.h"
class SWindow;
namespace VFXForgeSourceArt
{
void RegisterSourceArtActions();
void UnregisterSourceArtActions();
#if WITH_DEV_AUTOMATION_TESTS
TSharedPtr<SWindow> CreateWindowForRenderTest();
#endif
}
