#pragma once
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

class FVFXForgeToolRegistry;
class UNiagaraComponent;
class SWidget;

/** One game-thread owner shared by the level panel and MCP. No asset authoring. */
namespace VFXForgeFrameReview
{
void Register(FVFXForgeToolRegistry& Registry);
void Shutdown();
bool Execute(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Out);
TSharedRef<SWidget> MakePanel(bool ShowContextTitle = true);
// Bound review component takes precedence over editor selection. Read-only.
UNiagaraComponent* ContextComponent();
// Used by native editor automation as well as the selected-component UI path.
bool Begin(UNiagaraComponent* Component, int32 Fps, bool AllowApproximateReplay, FString& Error, float ExposureEV100 = 0);
bool IsActive();
void End(const FString& Reason = TEXT("Ended"));
void Tick(float DeltaSeconds);
TSharedRef<FJsonObject> Status();
}
