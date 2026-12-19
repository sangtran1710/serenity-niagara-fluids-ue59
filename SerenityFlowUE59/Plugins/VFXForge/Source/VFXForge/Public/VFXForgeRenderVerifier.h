#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

class UMaterialInterface;
class UNiagaraSystem;

/** Parameter intervention specification for black-box D3D12 GPU shader behavioral verification. */
struct VFXFORGE_API FVFXParamInterventionSpec
{
	FString ParameterName;
	bool bIsVector = false;
	float ScalarA = 0.0f;
	float ScalarB = 1.0f;
	FLinearColor VectorA = FLinearColor::Black;
	FLinearColor VectorB = FLinearColor::White;
	float MinExpectedMAE = 0.001f;
	float MinEnergyRatio = 0.0f; // > 0 enforces MeanEnergy(B)/MeanEnergy(A) >= MinEnergyRatio
	bool bCheckCentroidShiftLeft = false; // True asserts CentroidX(A) > CentroidX(B) (+X to -X)
	bool bCheckOrangeFirePreserved = false; // True asserts R > B + 0.05 pixels survive on B
};

/** Semantic behavioral oracle options for Track D3 procedural material verification. */
struct VFXFORGE_API FVFXSemanticOracleOptions
{
	bool bCheckUVTilingFrequency = false;
	bool bCheckChannelWeightsIsolation = false;
	bool bCheckNormalStrengthDirectional = false;
	bool bCheckPositiveXSlopeBrighter = false;
	bool bCheckFlowDistortionShift = false;
	bool bCheckTwoPhaseTemporalContinuity = false;
	float FlowSpeed = 1.0f;
	float FlowDistortionProbe = 0.10f;
	TMap<FName, float> BaseScalars;
	TMap<FName, FLinearColor> BaseVectors;
};

/**
 * Live Hardware D3D12 Render Truth Verifier (Gate B + Gate D Track D3):
 *  1. Fail-closed RHI guard (refuses to fake passes under -NullRHI).
 *  2. Black-box Material parameter influence verifier catching PARAMETER_NO_OBSERVABLE_RENDER_EFFECT.
 *  3. Semantic Oracles (UVTiling spatial frequency, ChannelWeights quadrant isolation, NormalStrength
 *     directional sheen, FlowDistortion spatial shift, Two-Phase temporal continuity catching TEMPORAL_PHASE_RESET_POP).
 *  4. Isolated 3D PreviewScene D3D12 world captures + contact sheet generation.
 */
class VFXFORGE_API FVFXForgeRenderVerifier
{
public:
	static bool IsLiveHardwareRHIAvailable(FString& OutRHIName, FString& OutAdapterName);

	static bool VerifyMaterialParameterInfluence(
		UMaterialInterface* Material,
		const TMap<FName, float>& BaseScalars,
		const TMap<FName, FLinearColor>& BaseVectors,
		const TArray<FVFXParamInterventionSpec>& Interventions,
		TSharedPtr<FJsonObject>& OutResult);

	/** Track D3 Semantic Behavioral Verifier for procedural VFX materials. */
	static bool VerifyProceduralMaterialSemantics(
		UMaterialInterface* Material,
		const FVFXSemanticOracleOptions& Options,
		TSharedPtr<FJsonObject>& OutResult);

	/** Renders a material with scalar/vector overrides to a linear 256x256 buffer (used for contact sheets). */
	static bool CaptureMaterialLinear2D(
		UMaterialInterface* Material,
		const TMap<FName, float>& Scalars,
		const TMap<FName, FLinearColor>& Vectors,
		int32 TileSize,
		TArray<FLinearColor>& OutPixels);

	/** Writes a composed multi-row x multi-col contact sheet from linear tiles with PASS/FAIL borders. */
	static bool SaveContactSheetFromLinearTiles(
		const FString& OutPngPath,
		const TArray<TArray<FLinearColor>>& RowMajorTiles,
		const TArray<bool>& RowPassedFlags,
		int32 Rows,
		int32 Cols,
		int32 TileSize);

	/** MCP-callable wrapper for VerifyMaterialParameterInfluence. */
	static bool VerifyMaterialParameterInfluenceJson(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	/**
	 * Executes the full Gate B D3D12 Golden Slice Render Matrix across G01..G05 (black-box shader
	 * checks + 3D world Niagara captures + Cutout A/B + 90-deg rotation + loop wrap) and writes
	 * UE58_D3D12_RenderTruth_Sheet.png and d3d12_render_truth_receipt.json.
	 */
	static bool RunGoldenSliceD3D12RenderTruth(
		const FString& GoldenReceiptJsonPath,
		const FString& OutSheetPngPath,
		const FString& OutReceiptJsonPath,
		TSharedPtr<FJsonObject>& OutResult);

	/** MCP-callable wrapper for RunGoldenSliceD3D12RenderTruth. */
	static bool VerifyManifestRenderTruthJson(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);
};
