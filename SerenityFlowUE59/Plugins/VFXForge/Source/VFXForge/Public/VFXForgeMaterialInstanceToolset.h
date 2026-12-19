#pragma once

#include "CoreMinimal.h"

class FVFXForgeToolRegistry;

class VFXFORGE_API FVFXForgeMaterialInstanceToolset
{
public:
	void RegisterTools(FVFXForgeToolRegistry& Registry);

private:
	bool InspectMaterialInstance(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
	bool CreateMaterialInstance(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
	bool SetMaterialInstanceParameters(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
	bool CaptureMaterialProbe(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
};
