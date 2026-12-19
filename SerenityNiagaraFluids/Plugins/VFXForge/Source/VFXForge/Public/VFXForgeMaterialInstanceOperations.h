#pragma once

#include "CoreMinimal.h"

class FJsonObject;

class VFXFORGE_API FVFXForgeMaterialInstanceOperations
{
public:
	static bool Inspect(const FString& AssetPath, TSharedPtr<FJsonObject>& OutResult);
	static bool Create(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	static bool SetParameters(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
};
