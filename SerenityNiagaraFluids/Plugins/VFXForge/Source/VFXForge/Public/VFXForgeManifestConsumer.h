#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

/**
 * End-to-end consumer for Universal VFX Asset Manifest v1.5 (vfx_asset.manifest/v1.5).
 *
 * Executes a Saga-journaled transaction (Saved/Forge/Transactions/<tx_id>.json) that:
 *  1. Validates manifest schema, quality_gates.all_gates_passed, pass import_to_unreal flags, and SHA-256 hashes.
 *  2. Imports active flipbook passes via TaskGraph-safe UTextureFactory::FactoryCreateBinary (supports TC_Alpha, TC_BC7, TC_VectorDisplacementmap, TC_Masks, TC_HDR, TC_Default).
 *  3. Ensures the canonical Master Material for the manifest's MaterialFamily (MF_Fire_EmissiveOnly / MF_Smoke_6Point / MF_FireSmoke_Composite) exists and creates/updates MI_<AssetName> using UMaterialEditingLibrary (UE 5.8 safe).
 *  4. Executes Two-Phase FVFXForgeNiagaraBatchOperations::ApplyBatch (Phase 1 structure_and_switches -> Phase 2 parameters_and_renderers) to wire Material, SubImageSize, bSubImageBlend, SortMode, CutoutTexture, BoundingMode, AlphaThreshold, and UpdateCutoutTexture().
 *  5. Saves all created/modified packages cleanly or executes UE 5.8-safe Saga compensation rollback on any failure.
 */
class VFXFORGE_API FVFXForgeManifestConsumer
{
public:
	static bool ConsumeManifest(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);
};
