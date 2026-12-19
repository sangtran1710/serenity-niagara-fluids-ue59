#pragma once

#include "CoreMinimal.h"

class FVFXForgeLiveMaterialSessionStore;

class FVFXForgeMaterialRuntimeOperations final
{
public:
	static bool InspectActorMaterialSlots(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	static bool BeginLiveMaterialSession(FVFXForgeLiveMaterialSessionStore& SessionStore, const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	static bool SetLiveMaterialParameters(FVFXForgeLiveMaterialSessionStore& SessionStore, const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	static bool EndLiveMaterialSession(FVFXForgeLiveMaterialSessionStore& SessionStore, const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
};
