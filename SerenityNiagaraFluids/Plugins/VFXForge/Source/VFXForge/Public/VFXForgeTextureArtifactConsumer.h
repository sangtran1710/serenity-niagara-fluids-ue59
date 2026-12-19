#pragma once

#include "CoreMinimal.h"
#include "VFXForgeManifestIR.h"

class UTexture2D;
class UPackage;

/**
 * Shared TaskGraph-safe texture importer for all manifest carriers (flipbook_ext & texture_ext).
 * Supports 8-bit/16-bit PNG/EXR, TC_BC7/TC_Masks/TC_Normalmap(bFlipGreenChannel)/TC_VectorDisplacementmap/TC_Alpha/TC_HDR,
 * TA_Wrap (seamless) vs TA_Clamp (atlases/decals), SHA-256 idempotent reuse, and Saga tracking.
 */
class VFXFORGE_API FVFXForgeTextureArtifactConsumer
{
public:
	static FString RoleToAssetSuffix(const FString& RoleKey);

	static UTexture2D* ImportOrReusePassTexture(
		const FVFXCanonicalPassIR& Spec,
		const FString& TargetFolder,
		const FString& SanitizedAssetName,
		bool bAllowReuse,
		FVFXSagaJournal& Journal,
		bool& bOutReused,
		FString& OutErrorCode,
		FString& OutErrorMessage);

	/**
	 * Provisions/reuses a tiny 4x4 linear neutral (0.5, 0.5, 0.0, 1.0) TC_VectorDisplacementmap texture
	 * used as the default MotionVectorsTexture / FlowMapTexture when an asset has no motion/flow pass.
	 */
	static UTexture2D* EnsureNeutralMotionVectorTexture(
		const FString& SharedMasterFolder,
		FVFXSagaJournal& Journal,
		bool& bOutCreatedNew,
		FString& OutErrorCode,
		FString& OutErrorMessage);

	/**
	 * Provisions/reuses a tiny 4x4 flat tangent normal (128, 128, 255, 255) TC_Normalmap texture
	 * used as fallback NormalTexture on M_VFX_ProceduralTexture_V1.
	 */
	static UTexture2D* EnsureFlatNormalTexture(
		const FString& SharedMasterFolder,
		FVFXSagaJournal& Journal,
		bool& bOutCreatedNew,
		FString& OutErrorCode,
		FString& OutErrorMessage);
};
