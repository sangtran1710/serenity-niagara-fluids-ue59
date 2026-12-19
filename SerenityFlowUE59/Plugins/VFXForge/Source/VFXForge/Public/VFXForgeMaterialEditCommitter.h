#pragma once

#include "CoreMinimal.h"

struct FVFXForgeMaterialEditSession;
class FJsonObject;

class VFXFORGE_API FVFXForgeMaterialEditCommitter
{
public:
	// Game-thread-only. Applies a previously validated semantic edit plan.
	static bool Commit(
		const FVFXForgeMaterialEditSession& Session,
		bool bSaveAsset,
		TSharedPtr<FJsonObject>& OutResult);
};
