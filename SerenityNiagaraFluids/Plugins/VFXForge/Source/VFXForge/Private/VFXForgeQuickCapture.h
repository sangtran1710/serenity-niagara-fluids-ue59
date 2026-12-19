#pragma once
#include "CoreMinimal.h"
class FJsonObject;
class FJsonValue;
class FVFXForgeToolRegistry;
namespace VFXForgeQuickCapture
{
void Register(FVFXForgeToolRegistry& Registry);
bool Capture(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& Out);
bool AppendImage(const TSharedPtr<FJsonObject>& Result,TArray<TSharedPtr<FJsonValue>>& Content,FString& Error);
}
