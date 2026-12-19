#pragma once
#include "CoreMinimal.h"
class UNiagaraSystem;
class FJsonObject;
class FVFXForgeToolRegistry;
namespace VFXForgeReviewPackageCheckpoint
{
// Exact last-saved single-package bytes, not a clone of dirty RAM or dependencies.
bool Create(UNiagaraSystem& System,TSharedPtr<FJsonObject>& Result);
bool Inspect(const FString& CheckpointId,TSharedPtr<FJsonObject>& Result);
// Explicit single-package disk recovery, only before package loading.
bool Restore(const FString& CheckpointId,const FString& ExpectedCurrentHash,bool Confirm,TSharedPtr<FJsonObject>& Result,const FString& ExpectedAssetPath=FString(),const FString& ExpectedBaselineHash=FString());
void RegisterTools(FVFXForgeToolRegistry& Registry);
}
