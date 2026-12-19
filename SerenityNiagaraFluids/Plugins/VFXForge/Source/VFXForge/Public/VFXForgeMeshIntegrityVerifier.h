#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "VFXForgeManifestIR.h"

class UStaticMesh;

/**
 * Track E1: Synchronous UE 5.8 Post-Build StaticMesh Integrity Verifier.
 *
 * Forces FStaticMeshCompilingManager::Get().FinishCompilation({StaticMesh}) before inspecting
 * compiled LODResources[0]. Enforces FullPrecisionUVs, Nanite=OFF, LightmapUV=OFF, embedded
 * VAT 3.0 bounds immutability, local centroid alignment, and zero NaN/Inf.
 */
class VFXFORGE_API FVFXForgeMeshIntegrityVerifier
{
public:
	static void ForceStaticMeshCompiled(UStaticMesh* Mesh);

	static bool VerifyStaticMeshIntegrity(
		UStaticMesh* Mesh,
		const FVFXGeometryMeshIR& Spec,
		TSharedPtr<FJsonObject>& OutResult);

	/**
	 * Dedicated embedded VAT 3.0 bounds immutability check (fails closed with
	 * VAT_EMBEDDED_METADATA_CORRUPTED if bounds were mutated after import).
	 */
	static bool VerifyEmbeddedVATBoundsImmutable(
		UStaticMesh* Mesh,
		const FVector& ExpectedOriginCm,
		const FVector& ExpectedExtentCm,
		double TolCm,
		TSharedPtr<FJsonObject>& OutResult);
};
