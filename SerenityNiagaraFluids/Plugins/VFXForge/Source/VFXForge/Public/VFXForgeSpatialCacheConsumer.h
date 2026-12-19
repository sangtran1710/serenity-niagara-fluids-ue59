#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "VFXForgeManifestIR.h"

class AActor;
class UNiagaraDataInterfaceSpline;
class UNiagaraDataInterfaceVectorField;
class USplineComponent;
class UTexture2D;
class UVectorFieldStatic;
class UWorld;

/** Single evaluated particle state from dense persistent-ID Point Cache EXR at time t. */
struct VFXFORGE_API FVFXPointCacheActiveParticle
{
	int32 DenseCol = -1;
	int64 SourceId = -1;
	FVector PositionCm = FVector::ZeroVector;
	FVector VelocityCmS = FVector::ZeroVector;
	float PScaleCm = 0.0f;
	FQuat Orientation = FQuat::Identity;
};

/** Decoded RGBA32F Point Cache EXR table for deterministic CPU & Niagara temporal evaluation. */
struct VFXFORGE_API FVFXPointCacheDecodedTable
{
	int32 Width = 0;  // Unique persistent particle count
	int32 Height = 0; // Frame count
	float Fps = 24.0f;
	int32 StartFrame = 1;
	TArray<FLinearColor> PosLife;  // RGB = PositionCm, A > 0 => alive, A < 0 => unborn/dead
	TArray<FLinearColor> VelScale; // RGB = VelocityCmS, A = PScaleCm
	TArray<FLinearColor> Orient;   // XYZW = Unit Quat

	bool IsValid() const { return Width > 0 && Height > 0 && PosLife.Num() == Width * Height; }
	void EvaluateAtTime(double TimeSec, bool bLoop, TArray<FVFXPointCacheActiveParticle>& OutActive) const;
};

/**
 * Gate E Phase 2: First-Party UE 5.8 Spatial & Niagara Cache Consumers.
 *  - H05A: Persistent-ID RGBA32F EXR Point Cache (TC_HDR_F32 / TF_Nearest / NoMips) + Temporal Lifecycle Oracle
 *  - H05B: Arc-Length Spline + Parallel Transport Frames -> USplineComponent + UNiagaraDataInterfaceSpline
 *  - H05C: Asymmetric Signed Velocity UE .fga -> UVectorFieldStatic + UNiagaraDataInterfaceVectorField
 * Zero dependency on legacy UE 5.7 HoudiniNiagara.dll!
 */
class VFXFORGE_API FVFXForgeSpatialCacheConsumer
{
public:
	// ---- H05A: Persistent-ID Point Cache ----
	static bool ValidatePointCacheOwnership(
		const FVFXPointCacheExtIR& PcIR,
		FString& OutErrorCode,
		FString& OutErrorMessage);

	static bool ValidatePointCacheMonotonicTimestamps(
		const TArray<double>& FrameTimesSec,
		FString& OutErrorCode,
		FString& OutErrorMessage);

	static bool LoadPointCacheDecodedTable(
		const FVFXPointCacheExtIR& PcIR,
		const FString& PosLifeExrPath,
		const FString& VelScaleExrPath,
		const FString& OrientExrPath,
		FVFXPointCacheDecodedTable& OutTable,
		FString& OutErrorCode,
		FString& OutErrorMessage);

	/**
	 * Verifies deterministic temporal lifecycle across 24/30/60 Hz, large dt (0.25s), seek/rewind,
	 * loop wrap (0 duplicate spawns -> NC17), death retirement (0 ghosts -> NC18),
	 * and persistent ID stability vs naive ptnum compaction (NC16).
	 */
	static bool VerifyPointCacheTemporalSemantics(
		const FVFXPointCacheDecodedTable& Table,
		const FString& GroundTruthJsonPath,
		TSharedPtr<FJsonObject>& OutReport,
		FString& OutErrorCode,
		FString& OutErrorMessage);

	// ---- H05B: Arc-Length Spline + Parallel Transport ----
	static bool BuildAndVerifyArcLengthSplines(
		UWorld* World,
		const FVFXSplineExtIR& SplineIR,
		bool bUseNaiveIndexParameterization,
		TArray<AActor*>& OutSpawnedActors,
		TArray<USplineComponent*>& OutSplineComponents,
		TSharedPtr<FJsonObject>& OutReport,
		FString& OutErrorCode,
		FString& OutErrorMessage);

	// ---- H05C: Asymmetric Signed Velocity Vector Field (.fga -> UVectorFieldStatic) ----
	static UVectorFieldStatic* ImportOrReuseVectorFieldStatic(
		const FVFXVectorFieldExtIR& VfIR,
		const FString& TargetFolder,
		const FString& SanitizedAssetName,
		bool bAllowReuse,
		FVFXSagaJournal& Journal,
		bool& bOutReused,
		TSharedPtr<FJsonObject>& OutReport,
		FString& OutErrorCode,
		FString& OutErrorMessage);

	/**
	 * Verifies UVectorFieldStatic dimensions (NC22), field_semantics unit parity (NC23),
	 * signed negative velocity preservation, analytical trilinear parity, and rotated world-space transform (NC24).
	 */
	static bool VerifyVectorFieldParityAndTransform(
		UVectorFieldStatic* VectorField,
		const FVFXVectorFieldExtIR& VfIR,
		const FTransform& ActorTransform,
		bool bSimulateUntransformedLocalBug,
		TSharedPtr<FJsonObject>& OutReport,
		FString& OutErrorCode,
		FString& OutErrorMessage);
};
