#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

class UAnimSequence;
class UMaterialInterface;
class UNiagaraSystem;
class USkeletalMesh;
class UStaticMesh;

/** One 3D static or skeletal instance rendered in Capture3DMultiMeshSceneD3D12 (Spatial/Composite visualizations). */
struct VFXFORGE_API FVFXSceneMeshItem
{
	UStaticMesh* StaticMesh = nullptr;
	USkeletalMesh* SkeletalMesh = nullptr;
	UAnimSequence* AnimSequence = nullptr;
	float AnimTimeSec = 0.0f;
	UMaterialInterface* Material = nullptr;
	TMap<FName, float> Scalars;
	FTransform Transform = FTransform::Identity;
	float BoundsScale = 2.0f;
};

/** Options for CPU Independent VAT 3.0 Rigid Decoder & Three-Way Truth Oracles. */
struct VFXFORGE_API FVFXRigidVATTruthOptions
{
	/** True = Accurate Multi-RPF Angular-Velocity-Assisted Slerp; False = Basic Short-Path Slerp (NC9!). */
	bool bUseAngularVelocitySlerp = true;
	/** Optional negative-control pivot offset injection (cm) to test VAT_PIVOT_RECONSTRUCTION_ERROR (NC5!). */
	FVector3d InjectedPivotOffsetCm = FVector3d::ZeroVector;
	/** Optional negative-control piece ID swap to test RBD_PIECE_ID_MISMATCH (NC4!). */
	bool bInjectPieceIdSwap = false;
	/** Tolerances per Gate E Phase 1 Spec Section 4.A */
	double MaxVertexPosP95Cm = 0.15;
	double MaxVertexPosWorstCm = 0.60;
	double MaxPivotP95Cm = 0.05;
	double MaxRotationP95Deg = 0.50;
	double MaxEdgeStrainPct = 0.10;
	double MaxScreenPxP95 = 0.50;
};

/**
 * Track E4: Three-Way Geometry Truth Verifier:
 *   (1) Houdini Raw Pre-VAT SOP Ground Truth (*_houdini_ground_truth.json)
 *   (2) Independent C++ CPU VAT 3.0 Rigid Decoder (raw RGBAF32 EXR + UStaticMesh LOD0 UVs)
 *   (3) Live D3D12 USceneCaptureComponent2D (RTF_RGBA32f) Post-WPO WorldPosition & WorldNormal Readback!
 */
class VFXFORGE_API FVFXForgeGeometryTruthVerifier
{
public:
	/**
	 * Runs Independent CPU VAT 3.0 Rigid Decoder against Houdini pre-VAT ground truth across integer
	 * frames AND fractional subframes (f + 0.25, 0.50, 0.75) evaluating Oracles A, B, C, D.
	 */
	static bool VerifyRigidVATCpuVsHoudiniTruth(
		UStaticMesh* VatMesh,
		const FString& PosExrPath,
		const FString& RotExrPath,
		const FString& GroundTruthJsonPath,
		const FVFXRigidVATTruthOptions& Options,
		TSharedPtr<FJsonObject>& OutResult);

	/**
	 * Captures a live D3D12 3D scene (UStaticMeshComponent + optional 2nd instance + optional UNiagaraComponent)
	 * via USceneCaptureComponent2D into RTF_RGBA32f.
	 */
	static bool Capture3DStaticMeshD3D12(
		UStaticMesh* Mesh,
		UMaterialInterface* Material,
		const TMap<FName, float>& Scalars,
		const FTransform& ActorTransform,
		const FVector& CameraLocation,
		const FVector& LookAtTarget,
		float FovDeg,
		int32 TileSize,
		TArray<FLinearColor>& OutPixels,
		float BoundsScaleOverride = 1.0f,
		UStaticMesh* OptionalSecondMesh = nullptr,
		UMaterialInterface* OptionalSecondMat = nullptr,
		const TMap<FName, float>* OptionalSecondScalars = nullptr,
		const FTransform* OptionalSecondTransform = nullptr);

	/**
	 * Verifies Live D3D12 GPU Post-WPO WorldPosition (DiagnosticMode=1) & WorldNormal (DiagnosticMode=2)
	 * directly against Houdini pre-VAT ground truth triangles at integer & fractional frames + Yaw=90!
	 * Also outputs a 50x-amplified GPU-vs-Houdini position error heatmap tile for the contact sheet.
	 */
	static bool VerifyRigidVATGpuPostWpoVsHoudiniTruth(
		UStaticMesh* VatMesh,
		UMaterialInterface* VatMaterial,
		const FString& GroundTruthJsonPath,
		float TestFrame,
		const FTransform& ActorTransform,
		const FVector& CameraLocation,
		const FVector& LookAtTarget,
		float FovDeg,
		int32 CaptureSize,
		float BoundsScaleOverride,
		TArray<FLinearColor>& OutPosVisTile,
		TArray<FLinearColor>& OutNormalVisTile,
		TArray<FLinearColor>& OutHeatmapTile,
		TSharedPtr<FJsonObject>& OutResult);

	/** Creates a transient Unlit VertexColor+Directional-Sheen preview material for H00 / H04A D3D12 captures. */
	static UMaterialInterface* CreatePreviewShadedMaterial(const FLinearColor& Tint, bool bUseVertexColor, bool bCheckerUV = false);

	/** Creates a transient SkeletalMesh-enabled diagnostic material (DiagnosticMode 0=Beauty, 1=WorldPosEnc, 2=WorldNormal). */
	static UMaterialInterface* CreateSkeletalDiagnosticMaterial(const FLinearColor& Tint, bool bUseVertexColor);

	/**
	 * Phase 2: Verifies Live D3D12 GPU Post-WPO WorldPosition & WorldNormal for Soft VAT (H02) or Dynamic Remeshing VAT (H03)
	 * directly against Houdini pre-VAT surface triangle soup ground truth!
	 */
	static bool VerifySoftOrRemeshVATGpuPostWpoVsHoudiniTruth(
		UStaticMesh* VatMesh,
		UMaterialInterface* VatMaterial,
		const FString& GroundTruthJsonPath,
		float TestFrame,
		const FTransform& ActorTransform,
		const FVector& CameraLocation,
		const FVector& LookAtTarget,
		float FovDeg,
		int32 CaptureSize,
		float BoundsScaleOverride,
		double MaxPosP95Cm,
		double MaxNormalP95Deg,
		TArray<FLinearColor>& OutPosVisTile,
		TArray<FLinearColor>& OutNormalVisTile,
		TArray<FLinearColor>& OutHeatmapTile,
		TSharedPtr<FJsonObject>& OutResult);

	/** Phase 2: Captures a live D3D12 USkeletalMeshComponent posed at AnimTimeSec into RTF_RGBA32f. */
	static bool Capture3DSkeletalMeshD3D12(
		USkeletalMesh* SkelMesh,
		UAnimSequence* AnimSeq,
		float AnimTimeSec,
		UMaterialInterface* Material,
		const TMap<FName, float>& Scalars,
		const FTransform& ActorTransform,
		const FVector& CameraLocation,
		const FVector& LookAtTarget,
		float FovDeg,
		int32 TileSize,
		TArray<FLinearColor>& OutPixels);

	/**
	 * Phase 2: Verifies Live D3D12 GPU Post-Skinning WorldPosition & WorldNormal of H04B Skeletal Rigid Debris
	 * directly against Houdini pre-FBX ground truth!
	 */
	static bool VerifySkeletalDebrisGpuVsHoudiniTruth(
		USkeletalMesh* SkelMesh,
		UAnimSequence* AnimSeq,
		UMaterialInterface* DiagnosticMat,
		const FString& GroundTruthJsonPath,
		int32 TestFrame,
		float Fps,
		const FTransform& ActorTransform,
		const FVector& CameraLocation,
		const FVector& LookAtTarget,
		float FovDeg,
		int32 CaptureSize,
		TArray<FLinearColor>& OutBeautyTile,
		TArray<FLinearColor>& OutHeatmapTile,
		TSharedPtr<FJsonObject>& OutResult);

	/** Phase 2: Captures an arbitrary multi-carrier live D3D12 3D scene (H05A/B/C & Composite Scene). */
	static bool Capture3DMultiMeshSceneD3D12(
		const TArray<FVFXSceneMeshItem>& Items,
		const FVector& CameraLocation,
		const FVector& LookAtTarget,
		float FovDeg,
		int32 TileSize,
		TArray<FLinearColor>& OutPixels);

	/** Phase 2 L5 Gate: Audits saved packages for zero RF_Transient outer refs & valid SP_PCD3D_SM6 shader maps. */
	static bool AuditCookReadinessPackageDependencies(
		const TArray<FString>& AssetObjectPaths,
		TSharedPtr<FJsonObject>& OutReport);
};
