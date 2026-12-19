#pragma once

#include "CoreMinimal.h"

class FJsonObject;
class UMaterialInterface;
class FVFXForgeLiveMaterialSessionStore;

/**
 * Phase 3D & Material Instance: Deterministic offscreen static mesh probe.
 *
 * Uses FStaticMeshThumbnailScene to render an offscreen thumbnail of a static mesh
 * with material overrides. Saves a PNG artifact without modifying the editor world
 * or saving assets.
 */
class VFXFORGE_API FVFXForgeVisualProbeOperations final
{
public:
    // Owned candidates only: same native mesh/camera render path, pixel differences plus PNG evidence.
    static bool CompareOwnedMaterialPreviews(UMaterialInterface& Before, UMaterialInterface& After,
        TSharedPtr<FJsonObject>& OutResult);
	static bool ProbeLiveMaterialSession(
		FVFXForgeLiveMaterialSessionStore& SessionStore,
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	static bool ProbeMaterialAsset(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);
};
