#pragma once
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
namespace VFXForgeReviewReadiness
{
// Caller-declared intent is not authenticated user approval.
bool ValidateContract(const TSharedPtr<FJsonObject>& Contract,FString& Error);
bool CameraCoverage(const TSharedPtr<FJsonObject>& Input,const TArray<TSharedPtr<FJsonObject>>& Captures);
bool Evaluate(const TSharedPtr<FJsonObject>& Analysis,const TSharedPtr<FJsonObject>& Inventory,
    const TSharedPtr<FJsonObject>& Diagnostics,const TSharedPtr<FJsonObject>& Art,bool Enforced,TSharedPtr<FJsonObject>& Out);
bool Enforce(const FString& File=FString());
}

