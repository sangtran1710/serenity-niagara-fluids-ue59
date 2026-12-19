#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Engine/Texture.h"

/** One texture/image pass normalized into the engine-agnostic Canonical Asset IR. */
struct VFXFORGE_API FVFXCanonicalPassIR
{
	FString PassName;
	FString RoleKey; // "beauty", "six_point_tlr", "six_point_bbf", "motion_vectors", "cutout_mask", "packed_masks", "normal", "flowmap", "base_color"
	int32 SrcType = -1;
	FString DiskPath;
	FString ExpectedSha256;
	FString ComputedSha256;
	FString CompressionName = TEXT("TC_BC7");
	TextureCompressionSettings Compression = TC_BC7;
	bool bSrgb = true;
	bool bGenerateMips = true;
	bool bImportToUnreal = true;
	bool bSeamless = false;
	bool bFlipGreenChannel = false; // True for OpenGL normals needing DirectX green flip, or explicit invert_green=true
	bool bNeverStream = false;
	TextureFilter FilterMode = TF_Default;
	FString VectorSemantics; // "uv_displacement", "world_position_cm", "unit_quaternion", "tangent_normal"
	TArray<uint8> Bytes;
};

/** Extension IR for flipbook_ext v1.0 (normalized from both v1.5 legacy and v1.6 manifests). */
struct VFXFORGE_API FVFXFlipbookExtIR
{
	bool bPresent = false;
	FString Version = TEXT("1.0");
	int32 Cols = 4;
	int32 Rows = 4;
	int32 ValidFrames = 16;
	FString MaterialFamily = TEXT("MF_FireSmoke_Composite");
	FString AlphaMode = TEXT("premultiplied");
	float MipSafeUVInset = 0.0078125f;
	FVector2f MipSafeUVInsetUV = FVector2f(0.0078125f, 0.0078125f);
	float PlaybackCycleSeconds = 0.533333f;
	float SampleSpanSeconds = 0.5f;
	float SampleFps = 30.0f;
	bool bLoopPlayback = true;
	int32 LoopPeriodFrames = 0;
	bool bSixPointAlphaWeighted = true;
	bool bSixPointPresent = false;
	float MotionVectorScale = 0.008047f;
	float MotionVectorYSign = -1.0f;
	FString RecommendedBoundingMode = TEXT("BVC_EightVertices");
	double AlphaThreshold = 0.05;
	FString SortMode = TEXT("ViewDepth");
	bool bHasExplicitCutoutTex = false;
	bool bDisableCutout = false;
};

/** Extension IR for texture_ext v1.0 (IlluGen / Substance procedural 2D/normal/flowmap/mask packs). */
struct VFXFORGE_API FVFXTextureExtIR
{
	bool bPresent = false;
	FString Version = TEXT("1.0");
	FString Representation = TEXT("procedural_texture_pack");
	FString MaterialRecipe = TEXT("procedural_decode_v1");
	FString PrecisionPolicy = TEXT("fixed");
	TArray<FString> CandidateFormats;
	float MaxDistortionStrength = 0.08f;
	bool bSeamless = true;
	bool bDirectXNormal = true;
	bool bInvertGreenChannel = false;
	float DefaultUVTiling = 1.0f;
	float DefaultNormalStrength = 1.0f;
	float DefaultFlowDistortionStrength = 0.0f;
	float DefaultFlowSpeed = 0.5f;
	float SheenExponent = 6.0f;
	float SheenIntensity = 0.85f;
	float VeinSharpness = 3.0f;
	float EmissiveIntensity = 2.2f;
	FLinearColor DefaultChannelWeights = FLinearColor(1.0f, 0.0f, 0.0f, 0.0f);
	FLinearColor DefaultEmissiveTint = FLinearColor(1.0f, 1.0f, 1.0f, 1.0f);
};

/** One mesh artifact descriptor inside geometry_ext v1.0 (multi-mesh array with stable id). */
struct VFXFORGE_API FVFXGeometryMeshIR
{
	FString Id;
	FString Role = TEXT("static_debris_piece"); // "vat_carrier_mesh" | "static_debris_piece" | "axis_probe_mesh"
	FString DiskPath;
	FString ExpectedSha256;
	FString ComputedSha256;
	FString Format = TEXT("fbx");
	int32 ExpectedTriangles = 0;
	int32 ExpectedMaterialSlots = 1;
	int32 MinUVChannels = 1;
	bool bFullPrecisionUVs = false;
	bool bHighPrecisionTangents = true;
	bool bNanite = false;
	bool bGenerateLightmapUVs = false;
	bool bRemoveDegenerates = false;
	bool bPivotCenteredLocal = false;
	FString BoundsEncoding = TEXT("standard"); // "sidefx_embedded" | "standard"
	bool bAllowAutomaticBoundsMutation = false;
	FVector ExpectedOriginCm = FVector::ZeroVector;
	FVector ExpectedExtentCm = FVector(100.0, 100.0, 100.0);
	FString CoordOwner = TEXT("fbx_ue_adapter"); // "fbx_ue_adapter" | "sidefx_vat_decoder"
	bool bAdditionalConversion = false;
	int32 ExpectedBoneCount = 0;
	int32 ExpectedAnimFrames = 0;
};

/** Extension IR for geometry_ext v1.0 (Houdini Pillar #3 static / carrier meshes). */
struct VFXFORGE_API FVFXGeometryExtIR
{
	bool bPresent = false;
	FString Version = TEXT("1.0");
	TArray<FVFXGeometryMeshIR> Meshes;
};

/** Extension IR for vat_ext v1.0 (SideFX Labs VAT 3.0 Rigid-Body Dynamics). */
struct VFXFORGE_API FVFXVATExtIR
{
	bool bPresent = false;
	FString Version = TEXT("1.0");
	FString Id;
	FString Mode = TEXT("rigid");
	FString MeshRef;
	FString PositionRef;
	FString RotationRef;
	FString LookupRef;
	FString RealtimeDataJsonPath;
	FString GroundTruthJsonPath;
	FString PivotAccuracy = TEXT("maximum");
	bool bSupportInstancing = false;
	FString DecoderProvider = TEXT("sidefx_labs");
	FString ExporterVersion = TEXT("3.0");
	FString LabsVersion = TEXT("21.0.848");
	FString HdaSha256;
	FString RuntimeFunctionPath = TEXT("/SideFX_Labs/Materials/MaterialFunctions/Houdini_VAT_RigidBodyDynamics.Houdini_VAT_RigidBodyDynamics");
	FString RuntimeFunctionSha256;
	int32 SourceStartFrame = 1;
	int32 SourceEndFrame = 24;
	int32 SampleCount = 24;
	float SampleFps = 24.0f;
	FString PlaybackMode = TEXT("oneshot_clamp");
	FString RotationInterpolation = TEXT("angular_velocity_assisted");
	bool bHasRealtimeBounds = false;
	FVector BoundMinCm = FVector::ZeroVector;
	FVector BoundMaxCm = FVector::ZeroVector;
	// Dynamic Remeshing Two-Pass Atomic Generation Transaction metadata (Phase 2)
	bool bHasTwoPassTransaction = false;
	FString Pass1GenerationId;
	FString Pass2GenerationId;
	FString SimCacheSha256;
	FString SettingsSha256;
	FString LookupSha256;
	FString PosSha256;
	FString RotSha256;
};

/** Extension IR for point_cache_ext v1.0 (Persistent-ID RGBA32F EXR Niagara Point Cache). */
struct VFXFORGE_API FVFXPointCacheExtIR
{
	bool bPresent = false;
	FString Version = TEXT("1.0");
	FString Id;
	FString Encoding = TEXT("dense_persistent_id_exr_rgba32f");
	int32 UniqueParticleCount = 0;
	int32 FrameCount = 0;
	float Fps = 24.0f;
	int32 StartFrame = 1;
	int32 EndFrame = 24;
	int64 MaxSparseSourceId = 0;
	bool bDenseIdRemapApplied = true;
	FString PlaybackOwnership = TEXT("cache_position_authoritative");
	bool bAuthoritativePositionWrite = true;
	bool bVelocitySolverIntegration = false;
	FString PosLifeRef = TEXT("point_cache_pos_life");
	FString VelScaleRef = TEXT("point_cache_vel_scale");
	FString OrientRef = TEXT("point_cache_orient");
	FString GroundTruthJsonPath;
};

/** One curve descriptor inside spline_ext v1.0 (Arc-Length + Parallel Transport frames). */
struct VFXFORGE_API FVFXSplineCurveIR
{
	FString Name;
	bool bClosed = false;
	int32 ControlPointCount = 0;
	double TotalArcLengthCm = 0.0;
	double SegmentLengthRatioMaxToMin = 1.0;
	TArray<FVector> ControlPointsUeCm;
	TArray<FVector> TangentsUe;
	TArray<FVector> NormalsUe;
	TArray<FVector> BinormalsUe;
};

/** Extension IR for spline_ext v1.0 (Houdini Pillar #3 Arc-Length Splines). */
struct VFXFORGE_API FVFXSplineExtIR
{
	bool bPresent = false;
	FString Version = TEXT("1.0");
	FString Id;
	FString Parameterization = TEXT("arc_length");
	FString OrientationFrame = TEXT("parallel_transport");
	FString GroundTruthJsonPath;
	TArray<FVFXSplineCurveIR> Curves;
};

/** Extension IR for vector_field_ext v1.0 (Houdini Pillar #3 Signed Velocity UE .fga). */
struct VFXFORGE_API FVFXVectorFieldExtIR
{
	bool bPresent = false;
	FString Version = TEXT("1.0");
	FString Id;
	FString Format = TEXT("fga");
	FString DiskPath;
	FString ExpectedSha256;
	FString ComputedSha256;
	FIntVector DimensionsXYZ = FIntVector::ZeroValue;
	FVector BoundsMinUeCm = FVector::ZeroVector;
	FVector BoundsMaxUeCm = FVector::ZeroVector;
	FString FieldSemantics = TEXT("velocity_cm_s");
	FString Space = TEXT("local_to_actor_transform");
	bool bHasSignedNegativeVectors = false;
	FString GroundTruthJsonPath;
};

/** Extension IR for vdb_ext v1.0 (OpenVDB -> USparseVolumeTexture + Volume-Domain Heterogeneous Material). */
struct VFXFORGE_API FVFXVdbExtIR
{
	bool bPresent = false;
	FString Version = TEXT("1.0");
	FString Id;
	FString VdbDiskPath;
	FString ExpectedSha256;
	FString ComputedSha256;
	FString DensityGrid = TEXT("density");
	FString TemperatureGrid = TEXT("temperature");
	int32 ExpectedFrames = 0;
	float SampleFps = 24.0f;
	float DensityScale = 1.0f;
	float EmissiveIntensity = 2.0f;
	FLinearColor EmissiveTint = FLinearColor(1.0f, 0.28f, 0.04f, 1.0f);
};

/** Normalized, DCC-agnostic Canonical Asset IR decoupling Source Semantics from UE Execution Plan. */
struct VFXFORGE_API FVFXCanonicalAssetIR
{
	FString SourceSchema; // "vfx_asset.manifest/v1.5" or "vfx_asset.manifest/v1.6"
	FString ManifestPath;
	FString ManifestSha256;
	FString SourceTool;   // "embergen", "illugen", "substance", "houdini", etc.
	FString RawAssetName;
	FString AssetName;    // Sanitized UE token
	FString Carrier;      // "flipbook", "exr_sequence", "texture_pack", "procedural_texture", "static_geometry", "rigid_vat"
	FString GroundTruthJsonPath;
	bool bQualityGatesPassed = false;
	TArray<FVFXCanonicalPassIR> ActivePasses;
	TArray<TSharedPtr<FJsonValue>> SkippedPasses;
	TArray<FString> IgnoredOptionalExtensions;
	FVFXFlipbookExtIR FlipbookExt;
	FVFXTextureExtIR TextureExt;
	FVFXGeometryExtIR GeometryExt;
	FVFXVATExtIR VatExt;
	FVFXPointCacheExtIR PointCacheExt;
	FVFXSplineExtIR SplineExt;
	FVFXVectorFieldExtIR VectorFieldExt;
	FVFXVdbExtIR VdbExt;
};

/** Tracked asset created within a Saga transaction for deterministic UE 5.8-safe compensation. */
struct VFXFORGE_API FVFXSagaCreatedEntry
{
	TWeakObjectPtr<UObject> Object;
	FString AssetPath;
	FString PackageName;
	FString AssetClass;
	bool bSavedToDisk = false;
	bool bIsSharedMasterMaterial = false;
};

/** Persistent Saga transaction journal written to Saved/Forge/Transactions/<tx_id>.json. */
struct VFXFORGE_API FVFXSagaJournal
{
	FString TxId;
	FString JournalPath;
	FString ManifestPath;
	FString AssetName;
	FString TargetFolder;
	FString StartedAtUtc;
	FString Status = TEXT("started");
	TArray<FString> StepsCompleted;
	TArray<FVFXSagaCreatedEntry> CreatedEntries;
	TArray<FString> ReusedAssets;
	TArray<TSharedPtr<FJsonValue>> SkippedPasses;
	bool bCompensationTriggered = false;
	bool bCompensated = false;
	TArray<FString> RemovedObjects;
	TArray<FString> RemovedFiles;
	FString ErrorCode;
	FString ErrorMessage;

	void Init(const FString& InManifestPath, const FString& InAssetName, const FString& InTargetFolder);
	void TrackCreated(UObject* Obj, bool bIsSharedMaster = false);
	void MarkStep(const FString& StepName, const FString& NewStatus);
	void Compensate(const FString& InErrorCode, const FString& InErrorMessage);
	TSharedRef<FJsonObject> ToJson() const;
	void Flush() const;
};

/** Parser & normalizer supporting vfx_asset.manifest/v1.5 (legacy) and vfx_asset.manifest/v1.6 (typed extensions). */
class VFXFORGE_API FVFXForgeManifestIR
{
public:
	static constexpr TCHAR SchemaV15[] = TEXT("vfx_asset.manifest/v1.5");
	static constexpr TCHAR SchemaV16[] = TEXT("vfx_asset.manifest/v1.6");

	static FString SanitizeAssetToken(const FString& Raw);
	static FString TrimTrailingSlash(FString Path);
	static bool ParseCompressionName(
		const FString& RawName,
		TextureCompressionSettings& OutCompression,
		bool& bOutRequiresLinear,
		FString& OutCanonicalName);
	static FString DescribeCompression(TextureCompressionSettings Setting);
	static bool ComputeBytesSha256(const TArray<uint8>& Bytes, FString& OutHex);
	static void DetachAndGarbageAsset(UObject& Asset);

	static bool ParseAndNormalize(
		const FString& ManifestPath,
		FVFXCanonicalAssetIR& OutIR,
		FString& OutErrorCode,
		FString& OutErrorMessage);
};
