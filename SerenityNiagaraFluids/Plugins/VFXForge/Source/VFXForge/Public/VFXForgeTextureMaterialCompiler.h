#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "VFXForgeManifestIR.h"

class UTexture2D;
class UMaterial;
class UMaterialInstanceConstant;
class UPackage;

/**
 * Modular Recipe-Based Material Compiler for texture_ext v1.0 (IlluGen / Substance).
 * Provisions immutable versioned Master Materials per recipe (no monolithic switch explosion):
 *   - "procedural_decode_v1"   -> M_VFX_ProceduralTexture_V1
 *   - "two_phase_flow_v1"      -> M_VFX_TwoPhaseFlow_V1 (bHasPixelAnimation = true)
 *   - "electric_obsidian_folds"-> M_VFX_ElectricObsidianFolds_V1 (<= 8 samples, 0 Custom HLSL, bHasPixelAnimation = true)
 */
class VFXFORGE_API FVFXForgeTextureMaterialCompiler
{
public:
	static constexpr TCHAR MasterMaterialName[] = TEXT("M_VFX_ProceduralTexture_V1");
	static constexpr TCHAR TwoPhaseFlowMasterName[] = TEXT("M_VFX_TwoPhaseFlow_V1");
	static constexpr TCHAR ObsidianFoldsMasterName[] = TEXT("M_VFX_ElectricObsidianFolds_V1");

	static FString ResolveRecipeMasterName(const FString& MaterialRecipe);

	static bool CompileTextureArtifact(
		const FVFXCanonicalAssetIR& IR,
		const TMap<FString, UTexture2D*>& ImportedByRole,
		const FString& TargetFolder,
		const FString& MasterFolder,
		FVFXSagaJournal& Journal,
		TArray<UPackage*>& InOutPackagesToSave,
		UMaterial*& OutMasterMaterial,
		UMaterialInstanceConstant*& OutMaterialInstance,
		bool& bOutMasterCreated,
		bool& bOutMICreated,
		FString& OutErrorCode,
		FString& OutErrorMessage);
};
