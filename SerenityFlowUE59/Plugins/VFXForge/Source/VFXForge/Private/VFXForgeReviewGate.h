#pragma once
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
namespace VFXForgeReviewGate
{
// Owner config only. Missing/malformed profile is warn, never implicit enforcement.
bool Enforce(const FString& ConfigFile = FString());
bool Evaluate(const TSharedPtr<FJsonObject>& Stack, bool ReadSucceeded, bool Enforced, FJsonObject& Out);
bool Check(const FString& AssetPath, TSharedPtr<FJsonObject>& Out);
}
