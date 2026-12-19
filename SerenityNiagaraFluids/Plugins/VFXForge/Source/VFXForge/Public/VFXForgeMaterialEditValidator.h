#pragma once

#include "CoreMinimal.h"

class FJsonObject;
struct FVFXForgeMaterialEditSession;

class VFXFORGE_API FVFXForgeMaterialEditValidator
{
public:
	static bool Validate(const FVFXForgeMaterialEditSession& Session, TSharedPtr<FJsonObject>& OutResult, bool bRequireMaterialOutput = true);
};
