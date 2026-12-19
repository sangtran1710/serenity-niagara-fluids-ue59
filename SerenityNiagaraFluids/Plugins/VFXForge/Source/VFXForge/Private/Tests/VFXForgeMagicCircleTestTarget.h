#pragma once

#include "CoreMinimal.h"

/**
 * The Magic Circle asset the authoring and render tests operate on: the delivered result.
 *
 * Kept in one place because the recipe's output changes when the recipe is fixed, and a saved asset
 * is not retroactively corrected, so proving the fix means authoring a fresh asset rather than
 * expecting an existing one to improve. Pointing these constants at a new name authors a clean asset
 * instead of overwriting anything.
 *
 * The result lives in its own Final/ subfolder so it cannot be confused with the two pre-existing
 * versions in the parent folder, which are the project's own content and are left exactly as found
 * (both have the broken emitter structure this recipe fix addresses).
 */
namespace VFXForgeMagicCircleTestTarget
{
	inline const TCHAR* const Folder = TEXT("/Game/VFXForge/Generated/MagicCircle/Tests/Final");
	inline const TCHAR* const SystemName = TEXT("NS_MagicCircle_Final");

	inline FString ObjectPath()
	{
		return FString::Printf(TEXT("%s/%s.%s"), Folder, SystemName, SystemName);
	}
}
