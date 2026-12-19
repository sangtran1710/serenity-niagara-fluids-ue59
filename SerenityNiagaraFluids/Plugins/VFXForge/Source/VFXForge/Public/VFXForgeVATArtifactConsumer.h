#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "VFXForgeManifestIR.h"

class UMaterial;
class UMaterialFunction;
class UMaterialInstanceConstant;
class UStaticMesh;
class UTexture2D;

/**
 * Track E1 + E2: SideFX Labs VAT 3.0 Rigid Artifact Consumer & M_VFX_VAT_Rigid_V1 Compiler.
 *
 * - Enforces SideFX_Labs runtime MaterialFunction SHA-256 ABI parity (VAT_DECODER_ABI_MISMATCH).
 * - Imports HDR 16-bit float EXR position & rotation textures as TC_HDR / TMGS_NoMipmaps / TF_Nearest / NeverStream.
 * - Guards against swapped _pos/_rot textures (VAT_ARTIFACT_ROLE_MISMATCH).
 * - Compiles M_VFX_VAT_Rigid_V1 wiring /SideFX_Labs/Materials/MaterialFunctions/Houdini_VAT_RigidBodyDynamics
 *   including all CustomizedUVs outputs and DiagnosticMode=0/1/2 for live D3D12 post-WPO readback!
 */
class VFXFORGE_API FVFXForgeVATArtifactConsumer
{
public:
	static constexpr TCHAR RigidVATMasterName[] = TEXT("M_VFX_VAT_Rigid_V1");
	static constexpr TCHAR SoftVATMasterName[] = TEXT("M_VFX_VAT_Soft_V1");
	static constexpr TCHAR DynamicRemeshVATMasterName[] = TEXT("M_VFX_VAT_DynamicRemesh_V1");

	/** Validates SideFX_Labs runtime MaterialFunction object existence & on-disk SHA-256 ABI parity. */
	static bool VerifyDecoderABI(
		const FVFXVATExtIR& VatIR,
		UMaterialFunction*& OutMaterialFunction,
		FString& OutActualSha256,
		FString& OutErrorCode,
		FString& OutErrorMessage);

	/** Validates VAT timeline sample_count vs frame range & EXR texture timeline parity (NC14: VAT_TIMELINE_BOUNDARY_ERROR). */
	static bool VerifyVATTimelineBoundary(
		const FVFXVATExtIR& VatIR,
		const FString& PosExrPath,
		FString& OutErrorCode,
		FString& OutErrorMessage);

	/** Validates Dynamic Remeshing Two-Pass Atomic Generation Transaction parity (NC13: VAT_EXPORT_GENERATION_MISMATCH). */
	static bool VerifyTwoPassTransaction(
		const FVFXVATExtIR& VatIR,
		const FString& ActualLookupSha,
		const FString& ActualPosSha,
		const FString& ActualRotSha,
		FString& OutErrorCode,
		FString& OutErrorMessage);

	/** Validates Dynamic Remeshing Lookup Table texture lossless Nearest/NoMip/Linear integrity (NC12: VAT_LOOKUP_INTEGRITY_FAILED). */
	static bool VerifyLookupTextureIntegrity(
		UTexture2D* LookupTex,
		const FString& LookupExrPath,
		TSharedPtr<FJsonObject>& OutReport,
		FString& OutErrorCode,
		FString& OutErrorMessage);

	/** Imports one VAT EXR pass strictly as TC_HDR_F32, sRGB=false, TMGS_NoMipmaps, TF_Nearest, NeverStream=true. */
	static UTexture2D* ImportOrReuseVATExrTexture(
		const FVFXCanonicalPassIR& Spec,
		const FString& TargetFolder,
		const FString& SanitizedAssetName,
		bool bAllowReuse,
		FVFXSagaJournal& Journal,
		bool& bOutReused,
		FString& OutErrorCode,
		FString& OutErrorMessage);

	/** Checks numerical signatures of _pos.exr vs _rot.exr to catch swapped roles (VAT_ARTIFACT_ROLE_MISMATCH). */
	static bool VerifyVATRoleDistributions(
		const FString& PosExrPath,
		const FString& RotExrPath,
		TSharedPtr<FJsonObject>& OutReport,
		FString& OutErrorCode,
		FString& OutErrorMessage);

	/** Compiles or reuses M_VFX_VAT_Rigid_V1 + creates/wires MI_<AssetName> safely (Rule 11). */
	static bool CompileRigidVATMaterial(
		const FVFXCanonicalAssetIR& IR,
		UMaterialFunction* LabsRigidFunc,
		UTexture2D* PosTex,
		UTexture2D* RotTex,
		const FString& TargetFolder,
		const FString& MasterFolder,
		FVFXSagaJournal& Journal,
		TArray<UPackage*>& InOutPackagesToSave,
		UMaterial*& OutMasterMaterial,
		UMaterialInstanceConstant*& OutMaterialInstance,
		bool& bOutMasterCreated,
		bool& bOutMICreated,
		TSharedPtr<FJsonObject>& OutFunctionPinReport,
		FString& OutErrorCode,
		FString& OutErrorMessage);

	/** Compiles or reuses M_VFX_VAT_Soft_V1 (Houdini_VAT_SoftBodyDeformation) + MI_<AssetName>. */
	static bool CompileSoftVATMaterial(
		const FVFXCanonicalAssetIR& IR,
		UMaterialFunction* LabsSoftFunc,
		UTexture2D* PosTex,
		UTexture2D* RotTex,
		const FString& TargetFolder,
		const FString& MasterFolder,
		FVFXSagaJournal& Journal,
		TArray<UPackage*>& InOutPackagesToSave,
		UMaterial*& OutMasterMaterial,
		UMaterialInstanceConstant*& OutMaterialInstance,
		bool& bOutMasterCreated,
		bool& bOutMICreated,
		TSharedPtr<FJsonObject>& OutFunctionPinReport,
		FString& OutErrorCode,
		FString& OutErrorMessage);

	/** Compiles or reuses M_VFX_VAT_DynamicRemesh_V1 (Houdini_VAT_DynamicRemeshing) + MI_<AssetName> incl. LookupTex. */
	static bool CompileDynamicRemeshVATMaterial(
		const FVFXCanonicalAssetIR& IR,
		UMaterialFunction* LabsRemeshFunc,
		UTexture2D* PosTex,
		UTexture2D* RotTex,
		UTexture2D* LookupTex,
		const FString& TargetFolder,
		const FString& MasterFolder,
		FVFXSagaJournal& Journal,
		TArray<UPackage*>& InOutPackagesToSave,
		UMaterial*& OutMasterMaterial,
		UMaterialInstanceConstant*& OutMaterialInstance,
		bool& bOutMasterCreated,
		bool& bOutMICreated,
		TSharedPtr<FJsonObject>& OutFunctionPinReport,
		FString& OutErrorCode,
		FString& OutErrorMessage);
};
