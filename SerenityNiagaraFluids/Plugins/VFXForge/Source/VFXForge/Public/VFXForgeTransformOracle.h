#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

class UStaticMesh;

/**
 * Track E1: Authoritative Houdini (RH Y-up meters) -> Unreal Engine (LH Z-up centimeters)
 * basis transformation oracle & H00_GoldenAxisProbe verifier.
 *
 * Exact equations:
 *   P_UE = 100.0 * (C * P_H)
 *   N_UE = normalize(C * N_H)
 *   R_UE = C * R_H * C^T         (proper det=+1 rotation matrix even when det(C) = -1)
 *   w_UE = det(C) * (C * w_H)    (angular velocity pseudovector in rad/s — NO 100x scale!)
 */
class VFXFORGE_API FVFXForgeTransformOracle
{
public:
	/** Converts Houdini RH Y-up meters position to UE LH Z-up cm (X_ue=X_h*100, Y_ue=Z_h*100, Z_ue=Y_h*100). */
	static FVector3d PositionHoudiniToUECm(const FVector3d& PosH_Meters, bool bNegateZToY = false);

	/** Converts Houdini unit normal to UE unit normal. */
	static FVector3d NormalHoudiniToUE(const FVector3d& NormH, bool bNegateZToY = false);

	/** Converts Houdini quaternion (x,y,z,w) via R_UE = C * R_H * C^T to UE unit quaternion. */
	static FQuat4d QuatHoudiniToUE(const FQuat4d& QuatH, bool bNegateZToY = false);

	/** Converts Houdini angular velocity (rad/s) via w_UE = det(C) * (C * w_H) — NEVER scaled by 100x. */
	static FVector3d AngularVelocityHoudiniToUERadS(const FVector3d& OmegaH, bool bNegateZToY = false);

	/** Verifies self-consistency of basis conversion math and rejects double-scale / swapped-axis errors. */
	static bool VerifyBasisConversionMath(
		double UnitScale,
		bool bSwapYZ,
		TSharedPtr<FJsonObject>& OutResult);

	/**
	 * Audits imported H00_GoldenAxisProbe UStaticMesh LOD0 built render vertices & normals against
	 * H00_GoldenAxisProbe_ground_truth.json landmarks. Fails closed with COORDINATE_CONVERSION_MISMATCH
	 * on double 100x scaling, swapped axes, or inverted winding.
	 */
	static bool VerifyAxisProbeMesh(
		UStaticMesh* Mesh,
		const FString& GroundTruthJsonPath,
		double PositionTolCm,
		TSharedPtr<FJsonObject>& OutResult);
};
