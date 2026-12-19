#pragma once

#include "CoreMinimal.h"

class FVFXForgeLiveMaterialSessionStore;
class FVFXForgeToolRegistry;

class FVFXForgeMaterialRuntimeToolset final
{
public:
	explicit FVFXForgeMaterialRuntimeToolset(FVFXForgeLiveMaterialSessionStore& InSessionStore);
	void RegisterTools(FVFXForgeToolRegistry& Registry);

private:
	bool InspectActorMaterialSlots(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool BeginLiveMaterialSession(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool SetLiveMaterialParameters(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool EndLiveMaterialSession(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool CaptureLiveMaterialProbe(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool IterateLiveMaterialVisual(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;

	FVFXForgeLiveMaterialSessionStore& SessionStore;
};
