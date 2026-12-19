#pragma once

#include "CoreMinimal.h"

class FVFXForgeLiveMaterialSessionStore;
class FJsonObject;

class FVFXForgeMaterialVisualIterationOperations final
{
public:
	static bool IterateLiveMaterialVisual(
		FVFXForgeLiveMaterialSessionStore& SessionStore,
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);
};
