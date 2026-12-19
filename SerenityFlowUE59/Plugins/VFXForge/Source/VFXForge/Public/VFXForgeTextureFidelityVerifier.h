#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Engine/Texture.h"

class UTexture2D;

/** Options for Flowmap / Vector GPU fidelity & Adaptive Precision-Budget Optimization. */
struct VFXFORGE_API FVFXAdaptiveFormatOptions
{
	TArray<FString> CandidateFormats = { TEXT("TC_BC7"), TEXT("TC_HDR") };
	FString RoleKey = TEXT("flowmap");
	FString VectorSemantics = TEXT("uv_displacement"); // uv_displacement | world_position_cm | unit_quaternion
	float MaxDistortionStrength = 0.08f;
	double MaxP95TexelError = 0.50;
	double MaxWorstTexelError = 2.00;
	double MaxNeutralDriftTexels = 0.12;
	bool bCheckQuadrantDirectionSigns = false;
	bool bApplySelectedFormat = true;
};

/**
 * Track D1: Hardware D3D12 Float32 (RTF_RGBA32f) Texture Numerical Truth Verifier
 * and Adaptive Precision-Budget Optimizer.
 */
class VFXFORGE_API FVFXForgeTextureFidelityVerifier
{
public:
	/** Decodes a disk PNG (16-bit uint16 or 8-bit uint8) to unpremultiplied linear float [0..1] RGBA. */
	static bool DecodeSourcePngUnpremultiplied(
		const FString& DiskPngPath,
		int32& OutWidth,
		int32& OutHeight,
		int32& OutBitDepth,
		TArray<FLinearColor>& OutPixels,
		FString& OutError);

	/** Forces full Mip-0 VRAM residency on Texture under -RenderOffscreen. */
	static void ForceTextureResident(UTexture2D* Texture);

	/** Verifies 6-layer platform build metadata + Float32 GPU channel isolation on packed RGBA masks (I01). */
	static bool VerifyPackedRGBAFidelity(
		UTexture2D* Texture,
		const FString& SourcePngPath,
		bool bCheckQuadrantIsolation,
		TSharedPtr<FJsonObject>& OutResult);

	/** Verifies DirectX/OpenGL normal decode angular parity on RTF_RGBA32f (P95 <= 3.0 deg) (I02). */
	static bool VerifyNormalMapFidelity(
		UTexture2D* Texture,
		const FString& SourcePngPath,
		bool bSourceIsDirectX,
		TSharedPtr<FJsonObject>& OutResult);

	/** Verifies wrapped periodic UV [-0.25..1.25] across Mip 0..5 on D3D12 GPU (I03). */
	static bool VerifyPeriodicMipSeamFidelity(
		UTexture2D* Texture,
		int32 MaxMipLevel,
		TSharedPtr<FJsonObject>& OutResult);

	/**
	 * Evaluates candidate UE compression formats in ascending VRAM order on D3D12 RTF_RGBA32f,
	 * enforces neutral bias + P95/Max texel displacement tolerances, and selects the lowest-VRAM winner (I04).
	 */
	static bool EvaluateAdaptiveFormatCandidates(
		UTexture2D* Texture,
		const FString& SourcePngPath,
		const FVFXAdaptiveFormatOptions& Options,
		TSharedPtr<FJsonObject>& OutResult);

	/** Unified MCP entrypoint (`VFXAssets.verify_texture_gpu_fidelity`). */
	static bool VerifyTextureGpuFidelityFromJson(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);
};
