#pragma once
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
class FVFXForgeToolRegistry;
namespace VFXForgeExperiment
{
void Register(FVFXForgeToolRegistry& Registry);
// Persists bounded review experiments only. Never executes proposed changes or approves art.
bool Run(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& Out);
}
