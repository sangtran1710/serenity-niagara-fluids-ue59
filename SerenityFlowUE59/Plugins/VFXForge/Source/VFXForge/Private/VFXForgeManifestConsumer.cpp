#include "VFXForgeManifestConsumer.h"

#include "VFXForgeGeometryArtifactConsumer.h"
#include "VFXForgeManifestIR.h"
#include "VFXForgeNiagaraBatchOperations.h"
#include "VFXForgeNiagaraStackAccess.h"
#include "VFXForgeNiagaraSystemAssembler.h"
#include "VFXForgeRenderVerifier.h"
#include "VFXForgeSpatialCacheConsumer.h"
#include "VFXForgeTextureArtifactConsumer.h"
#include "VFXForgeTextureFidelityVerifier.h"
#include "VFXForgeTextureMaterialCompiler.h"
#include "VFXForgeVATArtifactConsumer.h"

#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "AssetImportTask.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "IAssetTools.h"
#include "Materials/MaterialExpressionSparseVolumeTextureSample.h"
#include "OpenVDBImportOptions.h"
#include "SparseVolumeTexture/SparseVolumeTexture.h"
#include "SparseVolumeTextureFactory.h"
#include "VectorField/VectorFieldStatic.h"
#include "Materials/MaterialFunction.h"
#include "Factories/MaterialFactoryNew.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionAppendVector.h"
#include "Materials/MaterialExpressionClamp.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionDDX.h"
#include "Materials/MaterialExpressionDDY.h"
#include "Materials/MaterialExpressionDivide.h"
#include "Materials/MaterialExpressionFloor.h"
#include "Materials/MaterialExpressionFmod.h"
#include "Materials/MaterialExpressionFrac.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionMax.h"
#include "Materials/MaterialExpressionMin.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionNormalize.h"
#include "Materials/MaterialExpressionParticleColor.h"
#include "Materials/MaterialExpressionParticleSubUVProperties.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSubtract.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "Materials/MaterialExpressionTransform.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "UObject/MetaData.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

namespace
{
constexpr TCHAR DefaultMasterFolder[] = TEXT("/Game/VFXForge/MasterMaterials");
constexpr TCHAR SubUVAnimationModulePath[] = TEXT("/Niagara/Modules/Update/SubUV/SubUVAnimation.SubUVAnimation");
constexpr TCHAR MasterShaderSchemaV2[] = TEXT("v1.6_explicit_uv_v2");

TSharedRef<FJsonObject> MakeConsumerError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
	Obj->SetBoolField(TEXT("success"), false);
	Obj->SetStringField(TEXT("error_code"), Code);
	Obj->SetStringField(TEXT("error_message"), Message);
	return Obj;
}

FString CanonicalMasterMaterialNameV2(const FString& FamilyName)
{
	if (FamilyName.Equals(TEXT("MF_Fire_EmissiveOnly"), ESearchCase::IgnoreCase))
	{
		return TEXT("M_VFX_Flipbook_EmissiveOnly_V2");
	}
	if (FamilyName.Equals(TEXT("MF_Smoke_6Point"), ESearchCase::IgnoreCase))
	{
		return TEXT("M_VFX_Flipbook_Smoke6Point_V2");
	}
	return TEXT("M_VFX_Flipbook_FireSmokeComposite_V2");
}

EBlendMode CanonicalBlendModeForFamilyV2(const FString& FamilyName)
{
	if (FamilyName.Equals(TEXT("MF_Fire_EmissiveOnly"), ESearchCase::IgnoreCase))
	{
		return BLEND_Additive;
	}
	if (FamilyName.Equals(TEXT("MF_Smoke_6Point"), ESearchCase::IgnoreCase))
	{
		return BLEND_Translucent;
	}
	return BLEND_AlphaComposite;
}

/** Outputs of the shared explicit-UV Flipbook Sampling Core (Gate A.1). */
struct FExplicitFlipbookCoreOutputs
{
	UMaterialExpression* WarpedAtlasUV_A = nullptr;
	UMaterialExpression* WarpedAtlasUV_B = nullptr;
	UMaterialExpression* SmoothDDX = nullptr;
	UMaterialExpression* SmoothDDY = nullptr;
	UMaterialExpression* FrameFrac = nullptr;
	UMaterialExpression* BeautyRGB = nullptr;
	UMaterialExpression* BeautyAlpha = nullptr;
};

/**
 * Builds the shared explicit-UV Flipbook Sampling Core directly inside Material using pure UE5 expressions:
 *  - Verified against UE 5.8 NiagaraSpriteVertexFactory.ush:
 *    ParticleSubUVProperties(0/1) returns atlas UVs already divided by SubImageSize=(Cols,Rows);
 *    multiplying by (Cols,Rows) recovers exact CellA/CellB + LocalUV without UV double-division,
 *    keeping full BVC_EightVertices CutoutGeometry alignment!
 *  - When UseTestFrameOverride=1 (2D DrawMaterialToRenderTarget / FVFXRenderVerifier), TexCoord[0] is [0..1]
 *    and TestFrameOverride drives FrameA/FrameB directly (respecting LoopPlayback wrap vs clamp).
 *  - Applies MipSafeUVInset and bidirectional MotionVector warp strictly inside cell_local_uv [0..1]^2
 *    before mapping back to AtlasUV, sampling with TMVM_Derivative (smooth DDX/DDY).
 */
bool BuildExplicitFlipbookSamplingCore(
	UMaterial* Material,
	UTexture2D* DefaultBeautyTex,
	UTexture2D* DefaultMVTex,
	FExplicitFlipbookCoreOutputs& Out)
{
	auto NewExpr = [Material](UClass* Class, int32 X, int32 Y)
	{
		return UMaterialEditingLibrary::CreateMaterialExpression(Material, Class, X, Y);
	};
	auto MakeScalar = [&](const TCHAR* Name, float Val, int32 X, int32 Y)
	{
		UMaterialExpressionScalarParameter* N = Cast<UMaterialExpressionScalarParameter>(NewExpr(UMaterialExpressionScalarParameter::StaticClass(), X, Y));
		if (N) { N->ParameterName = FName(Name); N->DefaultValue = Val; N->ExpressionGUID = FGuid::NewGuid(); }
		return N;
	};
	auto MakeConst = [&](float Val, int32 X, int32 Y)
	{
		UMaterialExpressionConstant* C = Cast<UMaterialExpressionConstant>(NewExpr(UMaterialExpressionConstant::StaticClass(), X, Y));
		if (C) C->R = Val;
		return C;
	};
	auto MakeTexObj = [&](const TCHAR* Name, UTexture* Tex, EMaterialSamplerType SamplerType, int32 X, int32 Y)
	{
		UMaterialExpressionTextureObjectParameter* N = Cast<UMaterialExpressionTextureObjectParameter>(NewExpr(UMaterialExpressionTextureObjectParameter::StaticClass(), X, Y));
		if (N)
		{
			N->ParameterName = FName(Name);
			N->ExpressionGUID = FGuid::NewGuid();
			if (Tex)
			{
				N->Texture = Tex;
				N->SamplerType = (Tex->SRGB && SamplerType == SAMPLERTYPE_LinearColor) ? SAMPLERTYPE_Color : SamplerType;
			}
			else
			{
				N->SamplerType = SamplerType;
			}
		}
		return N;
	};
	auto MakeDerivSample = [&](UMaterialExpressionTextureObjectParameter* Obj, UMaterialExpression* UV, UMaterialExpression* DX, UMaterialExpression* DY, int32 X, int32 Y)
	{
		UMaterialExpressionTextureSample* S = Cast<UMaterialExpressionTextureSample>(NewExpr(UMaterialExpressionTextureSample::StaticClass(), X, Y));
		if (S && Obj)
		{
			S->TextureObject.Connect(0, Obj);
			S->SamplerType = Obj->SamplerType;
			S->MipValueMode = TMVM_Derivative;
			S->Coordinates.Connect(0, UV);
			S->CoordinatesDX.Connect(0, DX);
			S->CoordinatesDY.Connect(0, DY);
		}
		return S;
	};

	// Core parameters
	UMaterialExpressionScalarParameter* SubUVCols = MakeScalar(TEXT("SubUV_Cols"), 4.0f, -2600, -400);
	UMaterialExpressionScalarParameter* SubUVRows = MakeScalar(TEXT("SubUV_Rows"), 4.0f, -2600, -320);
	UMaterialExpressionScalarParameter* ValidFrames = MakeScalar(TEXT("ValidFrames"), 16.0f, -2600, -240);
	UMaterialExpressionScalarParameter* LoopPlayback = MakeScalar(TEXT("LoopPlayback"), 1.0f, -2600, -160);
	UMaterialExpressionScalarParameter* MipSafeUVInset = MakeScalar(TEXT("MipSafeUVInset"), 0.0078125f, -2600, -40);
	UMaterialExpressionScalarParameter* MipSafeUVInsetAspectV = MakeScalar(TEXT("MipSafeUVInsetAspectV"), 1.0f, -2600, 10);
	UMaterialExpressionScalarParameter* MotionVectorScale = MakeScalar(TEXT("MotionVectorScale"), 0.0f, -2600, 60);
	UMaterialExpressionScalarParameter* MotionVectorYSign = MakeScalar(TEXT("MotionVectorYSign"), -1.0f, -2600, 140);
	UMaterialExpressionScalarParameter* UseTestFrameOverride = MakeScalar(TEXT("UseTestFrameOverride"), 0.0f, -2600, 260);
	UMaterialExpressionScalarParameter* TestFrameOverride = MakeScalar(TEXT("TestFrameOverride"), 0.0f, -2600, 340);

	UMaterialExpressionParticleSubUVProperties* SubUVProps =
		Cast<UMaterialExpressionParticleSubUVProperties>(NewExpr(UMaterialExpressionParticleSubUVProperties::StaticClass(), -2600, -640));
	UMaterialExpressionTextureCoordinate* TexCoord0 =
		Cast<UMaterialExpressionTextureCoordinate>(NewExpr(UMaterialExpressionTextureCoordinate::StaticClass(), -2600, 480));

	UMaterialExpressionTextureObjectParameter* BeautyObj = MakeTexObj(TEXT("BeautyTexture"), DefaultBeautyTex, SAMPLERTYPE_Color, -1200, -520);
	UMaterialExpressionTextureObjectParameter* MVObj = MakeTexObj(TEXT("MotionVectorsTexture"), DefaultMVTex, SAMPLERTYPE_LinearColor, -1800, 380);

	if (!SubUVCols || !SubUVRows || !ValidFrames || !LoopPlayback || !MipSafeUVInset || !MipSafeUVInsetAspectV || !MotionVectorScale
		|| !MotionVectorYSign || !UseTestFrameOverride || !TestFrameOverride || !SubUVProps || !TexCoord0
		|| !BeautyObj || !MVObj)
	{
		return false;
	}

	// SubUVDims = float2(SubUV_Cols, SubUV_Rows)
	UMaterialExpressionAppendVector* SubUVDims = Cast<UMaterialExpressionAppendVector>(NewExpr(UMaterialExpressionAppendVector::StaticClass(), -2400, -360));
	SubUVDims->A.Connect(0, SubUVCols);
	SubUVDims->B.Connect(0, SubUVRows);

	UMaterialExpressionConstant* OneC = MakeConst(1.0f, -2400, -100);
	UMaterialExpressionConstant* EpsC = MakeConst(0.0005f, -2400, -20);
	UMaterialExpressionConstant* ZeroC = MakeConst(0.0f, -2400, 60);
	UMaterialExpressionConstant* NeutralMVC = MakeConst(128.0f / 255.0f, -2000, 440);
	UMaterialExpressionConstant* TwoC = MakeConst(2.0f, -1900, 440);

	UMaterialExpressionAppendVector* ZeroVec2 = Cast<UMaterialExpressionAppendVector>(NewExpr(UMaterialExpressionAppendVector::StaticClass(), -2240, 60));
	ZeroVec2->A.Connect(0, ZeroC);
	ZeroVec2->B.Connect(0, ZeroC);

	// ---- Path 1: Niagara Sprite (SubUVProps 0/1 already atlased by SubImageSize) ----
	UMaterialExpressionSubtract* DimsMinusEps = Cast<UMaterialExpressionSubtract>(NewExpr(UMaterialExpressionSubtract::StaticClass(), -2240, -380));
	DimsMinusEps->A.Connect(0, SubUVDims);
	DimsMinusEps->B.Connect(0, EpsC);

	UMaterialExpressionMultiply* Scaled0 = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), -2240, -640));
	Scaled0->A.Connect(0, SubUVProps); // Pin 0: TextureCoordinate0
	Scaled0->B.Connect(0, SubUVDims);

	UMaterialExpressionClamp* Scaled0Safe = Cast<UMaterialExpressionClamp>(NewExpr(UMaterialExpressionClamp::StaticClass(), -2100, -640));
	Scaled0Safe->Input.Connect(0, Scaled0);
	Scaled0Safe->Min.Connect(0, ZeroVec2);
	Scaled0Safe->Max.Connect(0, DimsMinusEps);

	UMaterialExpressionFloor* CellA_N = Cast<UMaterialExpressionFloor>(NewExpr(UMaterialExpressionFloor::StaticClass(), -1960, -640));
	CellA_N->Input.Connect(0, Scaled0Safe);

	UMaterialExpressionSubtract* LocalUV_N_Raw = Cast<UMaterialExpressionSubtract>(NewExpr(UMaterialExpressionSubtract::StaticClass(), -1820, -560));
	LocalUV_N_Raw->A.Connect(0, Scaled0);
	LocalUV_N_Raw->B.Connect(0, CellA_N);
	UMaterialExpressionClamp* LocalUV_N = Cast<UMaterialExpressionClamp>(NewExpr(UMaterialExpressionClamp::StaticClass(), -1680, -560));
	LocalUV_N->MinDefault = 0.0f;
	LocalUV_N->MaxDefault = 1.0f;
	LocalUV_N->Input.Connect(0, LocalUV_N_Raw);

	UMaterialExpressionMultiply* Scaled1 = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), -2240, -500));
	Scaled1->A.Connect(1, SubUVProps); // Pin 1: TextureCoordinate1
	Scaled1->B.Connect(0, SubUVDims);

	UMaterialExpressionClamp* Scaled1Safe = Cast<UMaterialExpressionClamp>(NewExpr(UMaterialExpressionClamp::StaticClass(), -2100, -500));
	Scaled1Safe->Input.Connect(0, Scaled1);
	Scaled1Safe->Min.Connect(0, ZeroVec2);
	Scaled1Safe->Max.Connect(0, DimsMinusEps);

	UMaterialExpressionFloor* CellB_N = Cast<UMaterialExpressionFloor>(NewExpr(UMaterialExpressionFloor::StaticClass(), -1960, -500));
	CellB_N->Input.Connect(0, Scaled1Safe);

	// ---- Path 2: Override Frame Mode (2D DrawMaterialToRenderTarget / Scrubber) ----
	UMaterialExpressionSubtract* MaxFrame = Cast<UMaterialExpressionSubtract>(NewExpr(UMaterialExpressionSubtract::StaticClass(), -2380, 260));
	MaxFrame->A.Connect(0, ValidFrames);
	MaxFrame->B.Connect(0, EpsC);

	UMaterialExpressionClamp* SafeTestFrame = Cast<UMaterialExpressionClamp>(NewExpr(UMaterialExpressionClamp::StaticClass(), -2240, 320));
	SafeTestFrame->Input.Connect(0, TestFrameOverride);
	SafeTestFrame->Min.Connect(0, ZeroC);
	SafeTestFrame->Max.Connect(0, MaxFrame);

	UMaterialExpressionFloor* FrameA_O = Cast<UMaterialExpressionFloor>(NewExpr(UMaterialExpressionFloor::StaticClass(), -2100, 260));
	FrameA_O->Input.Connect(0, SafeTestFrame);
	UMaterialExpressionFrac* Frac_O = Cast<UMaterialExpressionFrac>(NewExpr(UMaterialExpressionFrac::StaticClass(), -2100, 380));
	Frac_O->Input.Connect(0, SafeTestFrame);

	UMaterialExpressionAdd* FrameAPlus1 = Cast<UMaterialExpressionAdd>(NewExpr(UMaterialExpressionAdd::StaticClass(), -1960, 220));
	FrameAPlus1->A.Connect(0, FrameA_O);
	FrameAPlus1->B.Connect(0, OneC);

	UMaterialExpressionSubtract* LastValidIdx = Cast<UMaterialExpressionSubtract>(NewExpr(UMaterialExpressionSubtract::StaticClass(), -2100, 140));
	LastValidIdx->A.Connect(0, ValidFrames);
	LastValidIdx->B.Connect(0, OneC);

	UMaterialExpressionFmod* FrameB_Wrap = Cast<UMaterialExpressionFmod>(NewExpr(UMaterialExpressionFmod::StaticClass(), -1820, 180));
	FrameB_Wrap->A.Connect(0, FrameAPlus1);
	FrameB_Wrap->B.Connect(0, ValidFrames);

	UMaterialExpressionMin* FrameB_Clamp = Cast<UMaterialExpressionMin>(NewExpr(UMaterialExpressionMin::StaticClass(), -1820, 280));
	FrameB_Clamp->A.Connect(0, FrameAPlus1);
	FrameB_Clamp->B.Connect(0, LastValidIdx);

	UMaterialExpressionLinearInterpolate* FrameB_O = Cast<UMaterialExpressionLinearInterpolate>(NewExpr(UMaterialExpressionLinearInterpolate::StaticClass(), -1680, 220));
	FrameB_O->A.Connect(0, FrameB_Clamp);
	FrameB_O->B.Connect(0, FrameB_Wrap);
	FrameB_O->Alpha.Connect(0, LoopPlayback);

	// Convert FrameA_O / FrameB_O -> (Col, Row)
	auto FrameToCell = [&](UMaterialExpression* FrameIdx, int32 BaseX, int32 BaseY) -> UMaterialExpression*
	{
		UMaterialExpressionFmod* Col = Cast<UMaterialExpressionFmod>(NewExpr(UMaterialExpressionFmod::StaticClass(), BaseX, BaseY));
		Col->A.Connect(0, FrameIdx);
		Col->B.Connect(0, SubUVCols);
		UMaterialExpressionDivide* DivRow = Cast<UMaterialExpressionDivide>(NewExpr(UMaterialExpressionDivide::StaticClass(), BaseX, BaseY + 80));
		DivRow->A.Connect(0, FrameIdx);
		DivRow->B.Connect(0, SubUVCols);
		UMaterialExpressionFloor* Row = Cast<UMaterialExpressionFloor>(NewExpr(UMaterialExpressionFloor::StaticClass(), BaseX + 120, BaseY + 80));
		Row->Input.Connect(0, DivRow);
		UMaterialExpressionAppendVector* Cell = Cast<UMaterialExpressionAppendVector>(NewExpr(UMaterialExpressionAppendVector::StaticClass(), BaseX + 240, BaseY + 30));
		Cell->A.Connect(0, Col);
		Cell->B.Connect(0, Row);
		return Cell;
	};
	UMaterialExpression* CellA_O = FrameToCell(FrameA_O, -1680, 0);
	UMaterialExpression* CellB_O = FrameToCell(FrameB_O, -1520, 160);

	// ---- Unified Selection via UseTestFrameOverride ----
	UMaterialExpressionLinearInterpolate* CellA = Cast<UMaterialExpressionLinearInterpolate>(NewExpr(UMaterialExpressionLinearInterpolate::StaticClass(), -1380, -340));
	CellA->A.Connect(0, CellA_N);
	CellA->B.Connect(0, CellA_O);
	CellA->Alpha.Connect(0, UseTestFrameOverride);

	UMaterialExpressionLinearInterpolate* CellB = Cast<UMaterialExpressionLinearInterpolate>(NewExpr(UMaterialExpressionLinearInterpolate::StaticClass(), -1380, -200));
	CellB->A.Connect(0, CellB_N);
	CellB->B.Connect(0, CellB_O);
	CellB->Alpha.Connect(0, UseTestFrameOverride);

	UMaterialExpressionLinearInterpolate* RawLocalUV = Cast<UMaterialExpressionLinearInterpolate>(NewExpr(UMaterialExpressionLinearInterpolate::StaticClass(), -1380, -60));
	RawLocalUV->A.Connect(0, LocalUV_N);
	RawLocalUV->B.Connect(0, TexCoord0);
	RawLocalUV->Alpha.Connect(0, UseTestFrameOverride);

	UMaterialExpressionLinearInterpolate* FrameFrac = Cast<UMaterialExpressionLinearInterpolate>(NewExpr(UMaterialExpressionLinearInterpolate::StaticClass(), -1380, 80));
	FrameFrac->A.Connect(2, SubUVProps); // Pin 2: Blend
	FrameFrac->B.Connect(0, Frac_O);
	FrameFrac->Alpha.Connect(0, UseTestFrameOverride);

	// ---- Smooth Continuous Mip Derivatives (TMVM_Derivative) ----
	UMaterialExpressionDivide* OverrideSmoothUV = Cast<UMaterialExpressionDivide>(NewExpr(UMaterialExpressionDivide::StaticClass(), -1600, 480));
	OverrideSmoothUV->A.Connect(0, TexCoord0);
	OverrideSmoothUV->B.Connect(0, SubUVDims);

	UMaterialExpressionLinearInterpolate* SmoothUV = Cast<UMaterialExpressionLinearInterpolate>(NewExpr(UMaterialExpressionLinearInterpolate::StaticClass(), -1440, 480));
	SmoothUV->A.Connect(0, SubUVProps);
	SmoothUV->B.Connect(0, OverrideSmoothUV);
	SmoothUV->Alpha.Connect(0, UseTestFrameOverride);

	UMaterialExpressionDDX* SmoothDDX = Cast<UMaterialExpressionDDX>(NewExpr(UMaterialExpressionDDX::StaticClass(), -1280, 440));
	SmoothDDX->Value.Connect(0, SmoothUV);
	UMaterialExpressionDDY* SmoothDDY = Cast<UMaterialExpressionDDY>(NewExpr(UMaterialExpressionDDY::StaticClass(), -1280, 520));
	SmoothDDY->Value.Connect(0, SmoothUV);

	// ---- Cell-Local 2D Rectangular MipSafeUVInset (Gate A.1 + v1.3 8x4/4x8 [u,v] support) ----
	// Explicit 2D affine inset: InsetVec2 = float2(MipSafeUVInset, MipSafeUVInset * MipSafeUVInsetAspectV),
	// InsetUV = RawLocalUV * (1 - 2 * InsetVec2) + InsetVec2.
	// Preserves scalar MipSafeUVInset for FVFXRenderVerifier parameter-influence audits while scaling V independently!
	UMaterialExpressionMultiply* InsetV = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), -1460, -80));
	InsetV->A.Connect(0, MipSafeUVInset);
	InsetV->B.Connect(0, MipSafeUVInsetAspectV);

	UMaterialExpressionAppendVector* InsetMinVec2 = Cast<UMaterialExpressionAppendVector>(NewExpr(UMaterialExpressionAppendVector::StaticClass(), -1340, -160));
	InsetMinVec2->A.Connect(0, MipSafeUVInset);
	InsetMinVec2->B.Connect(0, InsetV);

	UMaterialExpressionAppendVector* OneVec2 = Cast<UMaterialExpressionAppendVector>(NewExpr(UMaterialExpressionAppendVector::StaticClass(), -1340, -260));
	OneVec2->A.Connect(0, OneC);
	OneVec2->B.Connect(0, OneC);

	UMaterialExpressionSubtract* InsetMaxVec2 = Cast<UMaterialExpressionSubtract>(NewExpr(UMaterialExpressionSubtract::StaticClass(), -1180, -260));
	InsetMaxVec2->A.Connect(0, OneVec2);
	InsetMaxVec2->B.Connect(0, InsetMinVec2);

	UMaterialExpressionMultiply* TwoInset = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), -1220, -40));
	TwoInset->A.Connect(0, TwoC);
	TwoInset->B.Connect(0, InsetMinVec2);

	UMaterialExpressionSubtract* InsetSpan = Cast<UMaterialExpressionSubtract>(NewExpr(UMaterialExpressionSubtract::StaticClass(), -1100, -40));
	InsetSpan->A.Connect(0, OneVec2);
	InsetSpan->B.Connect(0, TwoInset);

	UMaterialExpressionMultiply* ScaledLocalUV = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), -1080, -120));
	ScaledLocalUV->A.Connect(0, RawLocalUV);
	ScaledLocalUV->B.Connect(0, InsetSpan);

	UMaterialExpressionAdd* InsetUV = Cast<UMaterialExpressionAdd>(NewExpr(UMaterialExpressionAdd::StaticClass(), -960, -120));
	InsetUV->A.Connect(0, ScaledLocalUV);
	InsetUV->B.Connect(0, InsetMinVec2);

	// BaseAtlasUV_A / B (for sampling Motion Vectors)
	auto CellToAtlas = [&](UMaterialExpression* Cell, UMaterialExpression* LocalUV, int32 X, int32 Y) -> UMaterialExpression*
	{
		UMaterialExpressionAdd* Sum = Cast<UMaterialExpressionAdd>(NewExpr(UMaterialExpressionAdd::StaticClass(), X, Y));
		Sum->A.Connect(0, Cell);
		Sum->B.Connect(0, LocalUV);
		UMaterialExpressionDivide* Div = Cast<UMaterialExpressionDivide>(NewExpr(UMaterialExpressionDivide::StaticClass(), X + 120, Y));
		Div->A.Connect(0, Sum);
		Div->B.Connect(0, SubUVDims);
		return Div;
	};

	UMaterialExpression* BaseAtlasUV_A = CellToAtlas(CellA, InsetUV, -940, 120);
	UMaterialExpression* BaseAtlasUV_B = CellToAtlas(CellB, InsetUV, -940, 240);

	// ---- Bidirectional Motion-Vector Warp in cell_local_uv (Gate A.1 / P0.2) ----
	UMaterialExpressionAppendVector* YSignVec = Cast<UMaterialExpressionAppendVector>(NewExpr(UMaterialExpressionAppendVector::StaticClass(), -1100, 360));
	YSignVec->A.Connect(0, OneC);
	YSignVec->B.Connect(0, MotionVectorYSign);

	auto DecodeMV = [&](UMaterialExpression* BaseUV, int32 X, int32 Y) -> UMaterialExpression*
	{
		UMaterialExpressionTextureSample* MvS = MakeDerivSample(MVObj, BaseUV, SmoothDDX, SmoothDDY, X, Y);
		UMaterialExpressionComponentMask* RG = Cast<UMaterialExpressionComponentMask>(NewExpr(UMaterialExpressionComponentMask::StaticClass(), X + 160, Y));
		RG->R = 1; RG->G = 1; RG->B = 0; RG->A = 0;
		RG->Input.Connect(0, MvS);
		UMaterialExpressionSubtract* Sub = Cast<UMaterialExpressionSubtract>(NewExpr(UMaterialExpressionSubtract::StaticClass(), X + 280, Y));
		Sub->A.Connect(0, RG);
		Sub->B.Connect(0, NeutralMVC);
		UMaterialExpressionMultiply* Mul2 = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), X + 400, Y));
		Mul2->A.Connect(0, Sub);
		Mul2->B.Connect(0, TwoC);
		UMaterialExpressionMultiply* Signed = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), X + 520, Y));
		Signed->A.Connect(0, Mul2);
		Signed->B.Connect(0, YSignVec);
		return Signed;
	};

	UMaterialExpression* MV_A = DecodeMV(BaseAtlasUV_A, -740, 120);
	UMaterialExpression* MV_B = DecodeMV(BaseAtlasUV_B, -740, 260);

	UMaterialExpressionSubtract* OneMinusFrac = Cast<UMaterialExpressionSubtract>(NewExpr(UMaterialExpressionSubtract::StaticClass(), -1100, 100));
	OneMinusFrac->A.Connect(0, OneC);
	OneMinusFrac->B.Connect(0, FrameFrac);

	UMaterialExpressionMultiply* ScaleA = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), -140, 80));
	ScaleA->A.Connect(0, FrameFrac);
	ScaleA->B.Connect(0, MotionVectorScale);
	UMaterialExpressionMultiply* OffA = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), -20, 120));
	OffA->A.Connect(0, MV_A);
	OffA->B.Connect(0, ScaleA);
	UMaterialExpressionSubtract* UnclampedUV_A = Cast<UMaterialExpressionSubtract>(NewExpr(UMaterialExpressionSubtract::StaticClass(), 100, 80));
	UnclampedUV_A->A.Connect(0, InsetUV);
	UnclampedUV_A->B.Connect(0, OffA);
	UMaterialExpressionClamp* CellUV_A = Cast<UMaterialExpressionClamp>(NewExpr(UMaterialExpressionClamp::StaticClass(), 220, 80));
	CellUV_A->Input.Connect(0, UnclampedUV_A);
	CellUV_A->Min.Connect(0, InsetMinVec2);
	CellUV_A->Max.Connect(0, InsetMaxVec2);

	UMaterialExpressionMultiply* ScaleB = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), -140, 220));
	ScaleB->A.Connect(0, OneMinusFrac);
	ScaleB->B.Connect(0, MotionVectorScale);
	UMaterialExpressionMultiply* OffB = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), -20, 260));
	OffB->A.Connect(0, MV_B);
	OffB->B.Connect(0, ScaleB);
	UMaterialExpressionAdd* UnclampedUV_B = Cast<UMaterialExpressionAdd>(NewExpr(UMaterialExpressionAdd::StaticClass(), 100, 220));
	UnclampedUV_B->A.Connect(0, InsetUV);
	UnclampedUV_B->B.Connect(0, OffB);
	UMaterialExpressionClamp* CellUV_B = Cast<UMaterialExpressionClamp>(NewExpr(UMaterialExpressionClamp::StaticClass(), 220, 220));
	CellUV_B->Input.Connect(0, UnclampedUV_B);
	CellUV_B->Min.Connect(0, InsetMinVec2);
	CellUV_B->Max.Connect(0, InsetMaxVec2);

	// Final Warped Atlas UVs
	UMaterialExpression* WarpedAtlasUV_A = CellToAtlas(CellA, CellUV_A, 380, 60);
	UMaterialExpression* WarpedAtlasUV_B = CellToAtlas(CellB, CellUV_B, 380, 220);

	// Sample BeautyTexture at WarpedAtlasUV_A / B and blend RGB & A by FrameFrac
	UMaterialExpressionTextureSample* BeautyA = MakeDerivSample(BeautyObj, WarpedAtlasUV_A, SmoothDDX, SmoothDDY, 640, -140);
	UMaterialExpressionTextureSample* BeautyB = MakeDerivSample(BeautyObj, WarpedAtlasUV_B, SmoothDDX, SmoothDDY, 640, 80);

	UMaterialExpressionLinearInterpolate* BeautyRGB = Cast<UMaterialExpressionLinearInterpolate>(NewExpr(UMaterialExpressionLinearInterpolate::StaticClass(), 880, -80));
	BeautyRGB->A.Connect(0, BeautyA);
	BeautyRGB->B.Connect(0, BeautyB);
	BeautyRGB->Alpha.Connect(0, FrameFrac);

	UMaterialExpressionLinearInterpolate* BeautyAlpha = Cast<UMaterialExpressionLinearInterpolate>(NewExpr(UMaterialExpressionLinearInterpolate::StaticClass(), 880, 60));
	BeautyAlpha->A.Connect(4, BeautyA);
	BeautyAlpha->B.Connect(4, BeautyB);
	BeautyAlpha->Alpha.Connect(0, FrameFrac);

	Out.WarpedAtlasUV_A = WarpedAtlasUV_A;
	Out.WarpedAtlasUV_B = WarpedAtlasUV_B;
	Out.SmoothDDX = SmoothDDX;
	Out.SmoothDDY = SmoothDDY;
	Out.FrameFrac = FrameFrac;
	Out.BeautyRGB = BeautyRGB;
	Out.BeautyAlpha = BeautyAlpha;
	return true;
}

/**
 * Builds Camera/Sprite-Basis Projected Six-Point Irradiance with squared weights (Lx^2 + Ly^2 + Lz^2 = 1.0)
 * preserving Lead/QC's exact EmberGen 6-axis mapping:
 *   TLR: R=Top(+Y), G=Left(-X), B=Right(+X)
 *   BBF: R=Bottom(-Y), G=Back(-Z), B=Front(+Z)
 */
UMaterialExpression* BuildSixPointIrradianceSubgraph(
	UMaterial* Material,
	const FExplicitFlipbookCoreOutputs& Core,
	UTexture2D* DefaultLinearTex)
{
	auto NewExpr = [Material](UClass* Class, int32 X, int32 Y)
	{
		return UMaterialEditingLibrary::CreateMaterialExpression(Material, Class, X, Y);
	};
	auto MakeScalar = [&](const TCHAR* Name, float Val, int32 X, int32 Y)
	{
		UMaterialExpressionScalarParameter* N = Cast<UMaterialExpressionScalarParameter>(NewExpr(UMaterialExpressionScalarParameter::StaticClass(), X, Y));
		if (N) { N->ParameterName = FName(Name); N->DefaultValue = Val; N->ExpressionGUID = FGuid::NewGuid(); }
		return N;
	};
	auto MakeTexObj = [&](const TCHAR* Name, UTexture* Tex, int32 X, int32 Y)
	{
		UMaterialExpressionTextureObjectParameter* N = Cast<UMaterialExpressionTextureObjectParameter>(NewExpr(UMaterialExpressionTextureObjectParameter::StaticClass(), X, Y));
		if (N)
		{
			N->ParameterName = FName(Name);
			N->ExpressionGUID = FGuid::NewGuid();
			if (Tex)
			{
				N->Texture = Tex;
				N->SamplerType = Tex->SRGB ? SAMPLERTYPE_Color : SAMPLERTYPE_LinearColor;
			}
			else
			{
				N->SamplerType = SAMPLERTYPE_LinearColor;
			}
		}
		return N;
	};
	auto MakeDerivSample = [&](UMaterialExpressionTextureObjectParameter* Obj, UMaterialExpression* UV, int32 X, int32 Y)
	{
		UMaterialExpressionTextureSample* S = Cast<UMaterialExpressionTextureSample>(NewExpr(UMaterialExpressionTextureSample::StaticClass(), X, Y));
		if (S && Obj)
		{
			S->TextureObject.Connect(0, Obj);
			S->SamplerType = Obj->SamplerType;
			S->MipValueMode = TMVM_Derivative;
			S->Coordinates.Connect(0, UV);
			S->CoordinatesDX.Connect(0, Core.SmoothDDX);
			S->CoordinatesDY.Connect(0, Core.SmoothDDY);
		}
		return S;
	};
	auto MakeChannelMask = [&](UMaterialExpression* Src, bool bR, bool bG, bool bB, int32 X, int32 Y)
	{
		UMaterialExpressionComponentMask* M = Cast<UMaterialExpressionComponentMask>(NewExpr(UMaterialExpressionComponentMask::StaticClass(), X, Y));
		if (M && Src)
		{
			M->R = bR ? 1 : 0; M->G = bG ? 1 : 0; M->B = bB ? 1 : 0; M->A = 0;
			M->Input.Connect(0, Src);
		}
		return M;
	};

	UMaterialExpressionTextureObjectParameter* TlrObj = MakeTexObj(TEXT("SixPointTLR"), DefaultLinearTex, 560, -680);
	UMaterialExpressionTextureObjectParameter* BbfObj = MakeTexObj(TEXT("SixPointBBF"), DefaultLinearTex, 560, -440);
	UMaterialExpressionVectorParameter* LightDir = Cast<UMaterialExpressionVectorParameter>(NewExpr(UMaterialExpressionVectorParameter::StaticClass(), 560, -920));
	LightDir->ParameterName = TEXT("LightDirection");
	LightDir->DefaultValue = FLinearColor(0.577f, 0.577f, 0.577f, 1.0f);
	LightDir->ExpressionGUID = FGuid::NewGuid();

	UMaterialExpressionScalarParameter* LightIsCamLocal = MakeScalar(TEXT("LightDirectionIsCameraLocal"), 0.0f, 560, -820);
	UMaterialExpressionScalarParameter* AlphaWeighted = MakeScalar(TEXT("AlphaWeighted"), 1.0f, 560, -1040);

	// Project World-Space LightDirection into Camera Space (X=Right, Y=Up, Z=Forward) unless LightDirectionIsCameraLocal=1
	UMaterialExpressionTransform* LightWStoCam = Cast<UMaterialExpressionTransform>(NewExpr(UMaterialExpressionTransform::StaticClass(), 760, -920));
	LightWStoCam->TransformSourceType = TRANSFORMSOURCE_World;
	LightWStoCam->TransformType = TRANSFORM_Camera;
	LightWStoCam->Input.Connect(0, LightDir);

	UMaterialExpressionLinearInterpolate* RawEffLight = Cast<UMaterialExpressionLinearInterpolate>(NewExpr(UMaterialExpressionLinearInterpolate::StaticClass(), 920, -880));
	RawEffLight->A.Connect(0, LightWStoCam);
	RawEffLight->B.Connect(0, LightDir);
	RawEffLight->Alpha.Connect(0, LightIsCamLocal);

	UMaterialExpressionNormalize* EffLight = Cast<UMaterialExpressionNormalize>(NewExpr(UMaterialExpressionNormalize::StaticClass(), 1060, -880));
	EffLight->VectorInput.Connect(0, RawEffLight);

	// Squared weights: Lx^2 + Ly^2 + Lz^2 = 1.0 (eliminates diagonal 1.732x blowout!)
	UMaterialExpressionConstant* ZeroC = Cast<UMaterialExpressionConstant>(NewExpr(UMaterialExpressionConstant::StaticClass(), 1060, -760));
	ZeroC->R = 0.0f;
	UMaterialExpressionConstant* NegOneC = Cast<UMaterialExpressionConstant>(NewExpr(UMaterialExpressionConstant::StaticClass(), 1060, -700));
	NegOneC->R = -1.0f;

	UMaterialExpressionMax* PosL = Cast<UMaterialExpressionMax>(NewExpr(UMaterialExpressionMax::StaticClass(), 1200, -900));
	PosL->A.Connect(0, EffLight);
	PosL->B.Connect(0, ZeroC);
	UMaterialExpressionMultiply* WPos = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), 1320, -900));
	WPos->A.Connect(0, PosL);
	WPos->B.Connect(0, PosL);

	UMaterialExpressionMultiply* InvL = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), 1180, -740));
	InvL->A.Connect(0, EffLight);
	InvL->B.Connect(0, NegOneC);
	UMaterialExpressionMax* NegL = Cast<UMaterialExpressionMax>(NewExpr(UMaterialExpressionMax::StaticClass(), 1300, -740));
	NegL->A.Connect(0, InvL);
	NegL->B.Connect(0, ZeroC);
	UMaterialExpressionMultiply* WNeg = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), 1420, -740));
	WNeg->A.Connect(0, NegL);
	WNeg->B.Connect(0, NegL);

	// Sample SixPointTLR & SixPointBBF at the same warped atlas UVs and blend by FrameFrac
	UMaterialExpressionTextureSample* TlrA = MakeDerivSample(TlrObj, Core.WarpedAtlasUV_A, 780, -680);
	UMaterialExpressionTextureSample* TlrB = MakeDerivSample(TlrObj, Core.WarpedAtlasUV_B, 780, -560);
	UMaterialExpressionLinearInterpolate* TlrBlend = Cast<UMaterialExpressionLinearInterpolate>(NewExpr(UMaterialExpressionLinearInterpolate::StaticClass(), 1020, -620));
	TlrBlend->A.Connect(0, TlrA);
	TlrBlend->B.Connect(0, TlrB);
	TlrBlend->Alpha.Connect(0, Core.FrameFrac);

	UMaterialExpressionTextureSample* BbfA = MakeDerivSample(BbfObj, Core.WarpedAtlasUV_A, 780, -440);
	UMaterialExpressionTextureSample* BbfB = MakeDerivSample(BbfObj, Core.WarpedAtlasUV_B, 780, -320);
	UMaterialExpressionLinearInterpolate* BbfBlend = Cast<UMaterialExpressionLinearInterpolate>(NewExpr(UMaterialExpressionLinearInterpolate::StaticClass(), 1020, -380));
	BbfBlend->A.Connect(0, BbfA);
	BbfBlend->B.Connect(0, BbfB);
	BbfBlend->Alpha.Connect(0, Core.FrameFrac);

	// Extract channels & squared weights explicitly
	UMaterialExpressionComponentMask* TlrTop    = MakeChannelMask(TlrBlend, true, false, false, 1240, -640); // R = Top (+Y)
	UMaterialExpressionComponentMask* TlrLeft   = MakeChannelMask(TlrBlend, false, true, false, 1240, -560); // G = Left (-X)
	UMaterialExpressionComponentMask* TlrRight  = MakeChannelMask(TlrBlend, false, false, true, 1240, -480); // B = Right (+X)
	UMaterialExpressionComponentMask* BbfBottom = MakeChannelMask(BbfBlend, true, false, false, 1240, -400); // R = Bottom (-Y)
	UMaterialExpressionComponentMask* BbfBack   = MakeChannelMask(BbfBlend, false, true, false, 1240, -320); // G = Back (-Z)
	UMaterialExpressionComponentMask* BbfFront  = MakeChannelMask(BbfBlend, false, false, true, 1240, -240); // B = Front (+Z)

	UMaterialExpressionComponentMask* PosX = MakeChannelMask(WPos, true, false, false, 1520, -940); // +X Right
	UMaterialExpressionComponentMask* PosY = MakeChannelMask(WPos, false, true, false, 1520, -860); // +Y Top
	UMaterialExpressionComponentMask* PosZ = MakeChannelMask(WPos, false, false, true, 1520, -780); // +Z Front
	UMaterialExpressionComponentMask* NegX = MakeChannelMask(WNeg, true, false, false, 1520, -700); // -X Left
	UMaterialExpressionComponentMask* NegY = MakeChannelMask(WNeg, false, true, false, 1520, -620); // -Y Bottom
	UMaterialExpressionComponentMask* NegZ = MakeChannelMask(WNeg, false, false, true, 1520, -540); // -Z Back

	auto MulPair = [&](UMaterialExpression* A, UMaterialExpression* B, int32 X, int32 Y)
	{
		UMaterialExpressionMultiply* M = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), X, Y));
		M->A.Connect(0, A);
		M->B.Connect(0, B);
		return M;
	};
	auto AddPair = [&](UMaterialExpression* A, UMaterialExpression* B, int32 X, int32 Y)
	{
		UMaterialExpressionAdd* Ad = Cast<UMaterialExpressionAdd>(NewExpr(UMaterialExpressionAdd::StaticClass(), X, Y));
		Ad->A.Connect(0, A);
		Ad->B.Connect(0, B);
		return Ad;
	};

	UMaterialExpressionMultiply* MRight  = MulPair(TlrRight, PosX, 1700, -860);
	UMaterialExpressionMultiply* MLeft   = MulPair(TlrLeft, NegX, 1700, -760);
	UMaterialExpressionMultiply* MTop    = MulPair(TlrTop, PosY, 1700, -660);
	UMaterialExpressionMultiply* MBottom = MulPair(BbfBottom, NegY, 1700, -560);
	UMaterialExpressionMultiply* MFront  = MulPair(BbfFront, PosZ, 1700, -460);
	UMaterialExpressionMultiply* MBack   = MulPair(BbfBack, NegZ, 1700, -360);

	UMaterialExpressionAdd* SumX   = AddPair(MRight, MLeft, 1860, -800);
	UMaterialExpressionAdd* SumY   = AddPair(MTop, MBottom, 1860, -600);
	UMaterialExpressionAdd* SumZ   = AddPair(MFront, MBack, 1860, -400);
	UMaterialExpressionAdd* SumXY  = AddPair(SumX, SumY, 2000, -700);
	UMaterialExpressionAdd* SumSix = AddPair(SumXY, SumZ, 2120, -560);

	// AlphaWeighted normalization compensation when AlphaWeighted == 0 (unweighted linear lightmap)
	UMaterialExpressionConstant* OneC = Cast<UMaterialExpressionConstant>(NewExpr(UMaterialExpressionConstant::StaticClass(), 1980, -320));
	OneC->R = 1.0f;
	UMaterialExpressionConstant* MinAlphaC = Cast<UMaterialExpressionConstant>(NewExpr(UMaterialExpressionConstant::StaticClass(), 1980, -240));
	MinAlphaC->R = 0.2f;
	UMaterialExpressionMax* SafeA = Cast<UMaterialExpressionMax>(NewExpr(UMaterialExpressionMax::StaticClass(), 2100, -260));
	SafeA->A.Connect(0, Core.BeautyAlpha);
	SafeA->B.Connect(0, MinAlphaC);
	UMaterialExpressionDivide* UnweightedScale = Cast<UMaterialExpressionDivide>(NewExpr(UMaterialExpressionDivide::StaticClass(), 2220, -260));
	UnweightedScale->A.Connect(0, OneC);
	UnweightedScale->B.Connect(0, SafeA);
	UMaterialExpressionLinearInterpolate* WeightFactor = Cast<UMaterialExpressionLinearInterpolate>(NewExpr(UMaterialExpressionLinearInterpolate::StaticClass(), 2340, -320));
	WeightFactor->A.Connect(0, UnweightedScale);
	WeightFactor->B.Connect(0, OneC);
	WeightFactor->Alpha.Connect(0, AlphaWeighted);

	return MulPair(SumSix, WeightFactor, 2460, -480);
}

UMaterial* EnsureCanonicalMasterMaterialV2(
	const FString& FamilyName,
	const FString& MasterFolder,
	UTexture2D* DefaultBeautyTex,
	UTexture2D* DefaultLinearTex,
	UTexture2D* DefaultMVTex,
	FVFXSagaJournal& Journal,
	bool& bOutCreatedNew,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	bOutCreatedNew = false;
	const FString MasterName = CanonicalMasterMaterialNameV2(FamilyName);
	const FString PackageName = MasterFolder / MasterName;
	const FString ObjectPath = PackageName + TEXT(".") + MasterName;

	// Immutable versioned Master Material (P1.8): NEVER mutate in-place once committed with matching schema!
	UMaterial* Existing = FindObject<UMaterial>(nullptr, *ObjectPath);
	if (!Existing && FPackageName::DoesPackageExist(PackageName))
	{
		Existing = LoadObject<UMaterial>(nullptr, *ObjectPath);
	}
	if (Existing)
	{
		FString SchemaVer;
		if (UPackage* ExPkg = Existing->GetOutermost())
		{
			SchemaVer = ExPkg->GetMetaData().GetValue(Existing, TEXT("VFXForge.MasterShaderSchema"));
		}
		bool bHasAspectParam = false;
		for (UMaterialExpression* Expr : Existing->GetExpressions())
		{
			if (const UMaterialExpressionScalarParameter* SP = Cast<UMaterialExpressionScalarParameter>(Expr))
			{
				if (SP->ParameterName == TEXT("MipSafeUVInsetAspectV"))
				{
					bHasAspectParam = true;
					break;
				}
			}
		}
		if (SchemaVer.Equals(MasterShaderSchemaV2, ESearchCase::CaseSensitive) && bHasAspectParam)
		{
			Journal.ReusedAssets.Add(Existing->GetPathName());
			return Existing;
		}
		// Only rebuild if an older incompatible schema tag somehow occupied the _V2 path
		Existing->Modify();
		UMaterialEditingLibrary::DeleteAllMaterialExpressions(Existing);
	}

	UPackage* Package = Existing ? Existing->GetOutermost() : CreatePackage(*PackageName);
	if (!Package)
	{
		OutErrorCode = TEXT("MASTER_MATERIAL_PACKAGE_FAILED");
		OutErrorMessage = FString::Printf(TEXT("Could not create package for master material %s."), *PackageName);
		return nullptr;
	}
	Package->MarkAsFullyLoaded();

	UMaterial* Material = Existing;
	if (!Material)
	{
		UMaterialFactoryNew* Factory = NewObject<UMaterialFactoryNew>();
		Material = Cast<UMaterial>(Factory->FactoryCreateNew(
			UMaterial::StaticClass(),
			Package,
			FName(*MasterName),
			RF_Public | RF_Standalone | RF_Transactional,
			nullptr,
			GWarn));
		if (!Material)
		{
			OutErrorCode = TEXT("MASTER_MATERIAL_CREATE_FAILED");
			OutErrorMessage = FString::Printf(TEXT("Could not create master material %s."), *MasterName);
			return nullptr;
		}
	}

	const EBlendMode TargetBlend = CanonicalBlendModeForFamilyV2(FamilyName);
	Material->MaterialDomain = MD_Surface;
	Material->BlendMode = TargetBlend;
	Material->SetShadingModel(MSM_Unlit);
	Material->SetUsageByFlag(MATUSAGE_NiagaraSprites, true);
	Material->SetUsageByFlag(MATUSAGE_ParticleSprites, true);

	auto NewExpr = [Material](UClass* Class, int32 X, int32 Y)
	{
		return UMaterialEditingLibrary::CreateMaterialExpression(Material, Class, X, Y);
	};
	auto MakeScalar = [&](const TCHAR* Name, float Val, int32 X, int32 Y)
	{
		UMaterialExpressionScalarParameter* N = Cast<UMaterialExpressionScalarParameter>(NewExpr(UMaterialExpressionScalarParameter::StaticClass(), X, Y));
		if (N) { N->ParameterName = FName(Name); N->DefaultValue = Val; N->ExpressionGUID = FGuid::NewGuid(); }
		return N;
	};

	FExplicitFlipbookCoreOutputs Core;
	if (!BuildExplicitFlipbookSamplingCore(Material, DefaultBeautyTex, DefaultMVTex, Core))
	{
		if (!Existing) FVFXForgeManifestIR::DetachAndGarbageAsset(*Material);
		OutErrorCode = TEXT("MASTER_MATERIAL_CORE_FAILED");
		OutErrorMessage = FString::Printf(TEXT("Failed to build explicit-UV sampling core for %s."), *MasterName);
		return nullptr;
	}

	UMaterialExpressionParticleColor* ParticleColor =
		Cast<UMaterialExpressionParticleColor>(NewExpr(UMaterialExpressionParticleColor::StaticClass(), 1080, 260));
	bool bWiredOk = false;

	if (TargetBlend == BLEND_Additive)
	{
		// M_VFX_Flipbook_EmissiveOnly_V2: Zero Six-Point samplers! Pure Additive Unlit emissive fire.
		UMaterialExpressionScalarParameter* EmissiveIntensity = MakeScalar(TEXT("EmissiveIntensity"), 1.0f, 1080, 120);
		UMaterialExpressionMultiply* MulColor = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), 1260, 0));
		UMaterialExpressionMultiply* MulIntensity = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), 1420, 40));
		UMaterialExpressionMultiply* MulAlpha = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), 1580, 80));

		MulColor->A.Connect(0, Core.BeautyRGB);
		MulColor->B.Connect(0, ParticleColor);
		MulIntensity->A.Connect(0, MulColor);
		MulIntensity->B.Connect(0, EmissiveIntensity);
		MulAlpha->A.Connect(0, MulIntensity);
		MulAlpha->B.Connect(4, ParticleColor);
		bWiredOk = UMaterialEditingLibrary::ConnectMaterialProperty(MulAlpha, TEXT(""), MP_EmissiveColor);
	}
	else if (TargetBlend == BLEND_Translucent)
	{
		// M_VFX_Flipbook_Smoke6Point_V2: Camera/Sprite-projected squared-weight Six-Point relighting.
		UTexture2D* LinearFallback = DefaultLinearTex ? DefaultLinearTex : DefaultMVTex;
		UMaterialExpression* SixPtIrr = BuildSixPointIrradianceSubgraph(Material, Core, LinearFallback);
		UMaterialExpressionScalarParameter* AmbientBoost = MakeScalar(TEXT("AmbientBoost"), 0.15f, 2460, -320);
		UMaterialExpressionScalarParameter* OpacityScale = MakeScalar(TEXT("OpacityScale"), 1.0f, 1280, 320);
		UMaterialExpressionScalarParameter* EmissiveIntensity = MakeScalar(TEXT("EmissiveIntensity"), 1.0f, 2580, -160);

		UMaterialExpressionAdd* WithAmb = Cast<UMaterialExpressionAdd>(NewExpr(UMaterialExpressionAdd::StaticClass(), 2620, -420));
		WithAmb->A.Connect(0, SixPtIrr);
		WithAmb->B.Connect(0, AmbientBoost);
		UMaterialExpressionClamp* ClampedLit = Cast<UMaterialExpressionClamp>(NewExpr(UMaterialExpressionClamp::StaticClass(), 2760, -420));
		ClampedLit->MinDefault = 0.0f;
		ClampedLit->MaxDefault = 2.0f;
		ClampedLit->Input.Connect(0, WithAmb);

		UMaterialExpressionMultiply* BaseTint = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), 1320, -40));
		BaseTint->A.Connect(0, Core.BeautyRGB);
		BaseTint->B.Connect(0, ParticleColor);

		UMaterialExpressionMultiply* LitBase = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), 2920, -160));
		LitBase->A.Connect(0, BaseTint);
		LitBase->B.Connect(0, ClampedLit);

		UMaterialExpressionMultiply* FinalEmissive = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), 3080, -120));
		FinalEmissive->A.Connect(0, LitBase);
		FinalEmissive->B.Connect(0, EmissiveIntensity);

		UMaterialExpressionMultiply* AlphaMul = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), 1440, 200));
		AlphaMul->A.Connect(0, Core.BeautyAlpha);
		AlphaMul->B.Connect(4, ParticleColor);
		UMaterialExpressionMultiply* FinalOpacity = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), 1600, 220));
		FinalOpacity->A.Connect(0, AlphaMul);
		FinalOpacity->B.Connect(0, OpacityScale);

		bWiredOk = UMaterialEditingLibrary::ConnectMaterialProperty(FinalEmissive, TEXT(""), MP_EmissiveColor)
			&& UMaterialEditingLibrary::ConnectMaterialProperty(FinalOpacity, TEXT(""), MP_Opacity);
	}
	else
	{
		// M_VFX_Flipbook_FireSmokeComposite_V2: BLEND_AlphaComposite (Premultiplied Alpha).
		// Gate A.3: Preserves glowing self-luminous fire core while allowing Six-Point relighting of dark smoke!
		// NEVER double-premultiplies Beauty.RGB by Beauty.A; ParticleColor.A fades BOTH EmissiveColor and Opacity!
		UTexture2D* LinearFallback = DefaultLinearTex ? DefaultLinearTex : DefaultMVTex;
		UMaterialExpression* SixPtIrr = BuildSixPointIrradianceSubgraph(Material, Core, LinearFallback);

		UMaterialExpressionScalarParameter* EmissiveBoost = MakeScalar(TEXT("EmissiveBoost"), 1.0f, 2460, 120);
		UMaterialExpressionScalarParameter* AmbientBoost = MakeScalar(TEXT("AmbientBoost"), 0.15f, 2460, -320);
		UMaterialExpressionScalarParameter* UseSixPointRelight = MakeScalar(TEXT("UseSixPointRelight"), 0.0f, 2600, -240);

		UMaterialExpressionConstant* HalfC = Cast<UMaterialExpressionConstant>(NewExpr(UMaterialExpressionConstant::StaticClass(), 1120, -20));
		HalfC->R = 0.5f;
		UMaterialExpressionConstant* ZeroC = Cast<UMaterialExpressionConstant>(NewExpr(UMaterialExpressionConstant::StaticClass(), 1260, 120));
		ZeroC->R = 0.0f;
		UMaterialExpressionConstant* OneC = Cast<UMaterialExpressionConstant>(NewExpr(UMaterialExpressionConstant::StaticClass(), 2620, -320));
		OneC->R = 1.0f;

		// Split premultiplied BeautyRGB into SmokeBase (<= 0.5*A) and EmissiveFire (excess radiance above smoke)
		UMaterialExpressionMultiply* SmokeCap = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), 1260, -20));
		SmokeCap->A.Connect(0, Core.BeautyAlpha);
		SmokeCap->B.Connect(0, HalfC);

		UMaterialExpressionMin* SmokeBase = Cast<UMaterialExpressionMin>(NewExpr(UMaterialExpressionMin::StaticClass(), 1420, -80));
		SmokeBase->A.Connect(0, Core.BeautyRGB);
		SmokeBase->B.Connect(0, SmokeCap);

		UMaterialExpressionSubtract* FireExcessRaw = Cast<UMaterialExpressionSubtract>(NewExpr(UMaterialExpressionSubtract::StaticClass(), 1420, 40));
		FireExcessRaw->A.Connect(0, Core.BeautyRGB);
		FireExcessRaw->B.Connect(0, SmokeCap);
		UMaterialExpressionMax* EmissiveFire = Cast<UMaterialExpressionMax>(NewExpr(UMaterialExpressionMax::StaticClass(), 1560, 40));
		EmissiveFire->A.Connect(0, FireExcessRaw);
		EmissiveFire->B.Connect(0, ZeroC);

		// Relight smoke only when UseSixPointRelight > 0.5
		UMaterialExpressionAdd* WithAmb = Cast<UMaterialExpressionAdd>(NewExpr(UMaterialExpressionAdd::StaticClass(), 2620, -420));
		WithAmb->A.Connect(0, SixPtIrr);
		WithAmb->B.Connect(0, AmbientBoost);
		UMaterialExpressionClamp* ClampedLit = Cast<UMaterialExpressionClamp>(NewExpr(UMaterialExpressionClamp::StaticClass(), 2760, -420));
		ClampedLit->MinDefault = 0.0f;
		ClampedLit->MaxDefault = 2.0f;
		ClampedLit->Input.Connect(0, WithAmb);

		UMaterialExpressionLinearInterpolate* SmokeLightMult = Cast<UMaterialExpressionLinearInterpolate>(NewExpr(UMaterialExpressionLinearInterpolate::StaticClass(), 2900, -340));
		SmokeLightMult->A.Connect(0, OneC);
		SmokeLightMult->B.Connect(0, ClampedLit);
		SmokeLightMult->Alpha.Connect(0, UseSixPointRelight);

		UMaterialExpressionMultiply* LitSmoke = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), 3040, -140));
		LitSmoke->A.Connect(0, SmokeBase);
		LitSmoke->B.Connect(0, SmokeLightMult);

		UMaterialExpressionMultiply* BoostedFire = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), 2900, 60));
		BoostedFire->A.Connect(0, EmissiveFire);
		BoostedFire->B.Connect(0, EmissiveBoost);

		UMaterialExpressionAdd* Recombined = Cast<UMaterialExpressionAdd>(NewExpr(UMaterialExpressionAdd::StaticClass(), 3180, -40));
		Recombined->A.Connect(0, LitSmoke);
		Recombined->B.Connect(0, BoostedFire);

		UMaterialExpressionMultiply* Tinted = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), 3320, -40));
		Tinted->A.Connect(0, Recombined);
		Tinted->B.Connect(0, ParticleColor);

		UMaterialExpressionMultiply* FinalEmissive = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), 3460, -40));
		FinalEmissive->A.Connect(0, Tinted);
		FinalEmissive->B.Connect(4, ParticleColor); // Simultaneous alpha fade on Emissive!

		UMaterialExpressionMultiply* FinalOpacity = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), 3320, 220));
		FinalOpacity->A.Connect(0, Core.BeautyAlpha);
		FinalOpacity->B.Connect(4, ParticleColor); // Simultaneous alpha fade on Opacity!

		bWiredOk = UMaterialEditingLibrary::ConnectMaterialProperty(FinalEmissive, TEXT(""), MP_EmissiveColor)
			&& UMaterialEditingLibrary::ConnectMaterialProperty(FinalOpacity, TEXT(""), MP_Opacity);
	}

	if (!bWiredOk)
	{
		if (!Existing) FVFXForgeManifestIR::DetachAndGarbageAsset(*Material);
		OutErrorCode = TEXT("MASTER_MATERIAL_WIRE_FAILED");
		OutErrorMessage = FString::Printf(TEXT("Failed to wire material properties for %s."), *MasterName);
		return nullptr;
	}

	Material->PostEditChange();
	UMaterialEditingLibrary::RecompileMaterial(Material);
	Material->EnsureIsComplete();
	const FMaterialResource* MatRes = Material->GetMaterialResource(GMaxRHIShaderPlatform);
	TArray<FString> CompileErrs = MatRes ? MatRes->GetCompileErrors() : TArray<FString>();
	const bool bHadErr = Material->IsCompilingOrHadCompileError(GMaxRHIShaderPlatform);
	if (!CompileErrs.IsEmpty() || (bHadErr && FApp::CanEverRender()))
	{
		const FString JoinedErrs = CompileErrs.IsEmpty() ? TEXT("(no error strings; still compiling or null resource)") : FString::Join(CompileErrs, TEXT(" | "));
		if (!Existing) FVFXForgeManifestIR::DetachAndGarbageAsset(*Material);
		OutErrorCode = TEXT("MASTER_MATERIAL_COMPILE_FAILED");
		OutErrorMessage = FString::Printf(TEXT("Master material %s failed shader compilation: %s"), *MasterName, *JoinedErrs);
		return nullptr;
	}

	Package->GetMetaData().SetValue(Material, TEXT("VFXForge.MasterShaderSchema"), MasterShaderSchemaV2);
	if (!Existing)
	{
		FAssetRegistryModule::AssetCreated(Material);
		Journal.TrackCreated(Material, /*bIsSharedMaster=*/true);
		bOutCreatedNew = true;
	}
	else
	{
		Journal.ReusedAssets.Add(Material->GetPathName());
	}
	Package->MarkPackageDirty();
	return Material;
}

bool HasScalarParamOnParent(UMaterialInstanceConstant* MI, FName ParamName)
{
	TArray<FMaterialParameterInfo> Infos;
	TArray<FGuid> Ids;
	MI->GetAllScalarParameterInfo(Infos, Ids);
	return Infos.ContainsByPredicate([ParamName](const FMaterialParameterInfo& I) { return I.Name == ParamName; });
}

bool HasTextureParamOnParent(UMaterialInstanceConstant* MI, FName ParamName)
{
	TArray<FMaterialParameterInfo> Infos;
	TArray<FGuid> Ids;
	MI->GetAllTextureParameterInfo(Infos, Ids);
	return Infos.ContainsByPredicate([ParamName](const FMaterialParameterInfo& I) { return I.Name == ParamName; });
}

bool FindSubUVAnimationModule(
	UNiagaraSystem* System,
	const FString& EmitterName,
	int32& OutModuleIndex,
	FString& OutScriptPath,
	FString& OutModuleName)
{
	OutModuleIndex = INDEX_NONE;
	OutScriptPath.Reset();
	OutModuleName.Reset();
	if (!System) return false;
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		if (!Handle.GetName().ToString().Equals(EmitterName, ESearchCase::IgnoreCase)) continue;
		const FVersionedNiagaraEmitterData* Data = Handle.GetEmitterData();
		if (!Data) continue;
		UNiagaraGraph* Graph = VFXForgeNiagaraStackAccess::GetGraphForSource(Data->GraphSource);
		if (!Graph) continue;
		UNiagaraNodeOutput* OutNode = Graph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleUpdateScript, FGuid());
		if (!OutNode) continue;
		const TArray<UNiagaraNodeFunctionCall*> ModNodes = VFXForgeNiagaraStackAccess::ReadOrderedModuleNodes(*OutNode);
		for (int32 Idx = 0; Idx < ModNodes.Num(); ++Idx)
		{
			UNiagaraNodeFunctionCall* ModNode = ModNodes[Idx];
			if (ModNode && ModNode->GetFunctionName().Contains(TEXT("SubUVAnimation"), ESearchCase::IgnoreCase))
			{
				OutModuleIndex = Idx;
				OutScriptPath = ModNode->FunctionScript ? ModNode->FunctionScript->GetPathName() : FString(SubUVAnimationModulePath);
				OutModuleName = ModNode->GetFunctionName();
				return true;
			}
		}
	}
	return false;
}

/** Collects active writable float/int input names for a named module from Phase 1 resolved_touched_modules. */
void CollectResolvedModuleInputNames(
	const TSharedPtr<FJsonObject>& Phase1Res,
	const FString& ModuleSubstr,
	TMap<FString, FString>& OutNameToType)
{
	if (!Phase1Res.IsValid() || !Phase1Res->HasTypedField<EJson::Array>(TEXT("resolved_touched_modules"))) return;
	for (const TSharedPtr<FJsonValue>& ModVal : Phase1Res->GetArrayField(TEXT("resolved_touched_modules")))
	{
		if (!ModVal.IsValid() || ModVal->Type != EJson::Object) continue;
		const TSharedPtr<FJsonObject> ModObj = ModVal->AsObject();
		FString ModName;
		if (!ModObj->TryGetStringField(TEXT("module_name"), ModName) || !ModName.Contains(ModuleSubstr, ESearchCase::IgnoreCase)) continue;
		if (!ModObj->HasTypedField<EJson::Array>(TEXT("active_inputs"))) continue;
		for (const TSharedPtr<FJsonValue>& InVal : ModObj->GetArrayField(TEXT("active_inputs")))
		{
			if (!InVal.IsValid() || InVal->Type != EJson::Object) continue;
			const TSharedPtr<FJsonObject> InObj = InVal->AsObject();
			FString InName, InType;
			if (InObj->TryGetStringField(TEXT("name"), InName) && InObj->TryGetStringField(TEXT("type"), InType))
			{
				OutNameToType.Add(InName, InType);
			}
		}
	}
}

TSharedRef<FJsonObject> MakeVec3FieldJson(const FVector& V)
{
	TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
	Obj->SetNumberField(TEXT("x"), V.X);
	Obj->SetNumberField(TEXT("y"), V.Y);
	Obj->SetNumberField(TEXT("z"), V.Z);
	return Obj;
}

/**
 * Helper to assemble a playable UNiagaraSystem (NS_<AssetName>) for non-flipbook v1.6 carriers
 * (geometry/VAT, point_cache, spline, vector_field) via FVFXForgeNiagaraSystemAssembler in 1 compile.
 */
UNiagaraSystem* AssemblePlayableCarrierSystem(
	const FString& TargetFolder,
	const FString& AssetName,
	const FString& EmitterName,
	const TArray<TSharedPtr<FJsonValue>>& UserParams,
	UStaticMesh* MeshRendererAsset,
	UMaterialInterface* MeshOverrideMat,
	const bool bHasBounds,
	const FVector& MinBoundCm,
	const FVector& MaxBoundCm,
	const bool bAllowReuse,
	FVFXSagaJournal& Journal,
	TArray<UPackage*>& InOutPackagesToSave,
	FString& OutErrCode,
	FString& OutErrMsg)
{
	const FString NSName = FString::Printf(TEXT("NS_%s"), *AssetName);
	const FString NSPackageName = TargetFolder / NSName;

	TSharedRef<FJsonObject> Spec = MakeShared<FJsonObject>();
	Spec->SetStringField(TEXT("asset_path"), NSPackageName);
	Spec->SetBoolField(TEXT("overwrite_existing"), bAllowReuse);
	Spec->SetBoolField(TEXT("save_asset"), false);
	if (bHasBounds && MinBoundCm.X < MaxBoundCm.X && MinBoundCm.Y < MaxBoundCm.Y && MinBoundCm.Z < MaxBoundCm.Z)
	{
		TSharedRef<FJsonObject> BoundsObj = MakeShared<FJsonObject>();
		BoundsObj->SetObjectField(TEXT("min"), MakeVec3FieldJson(MinBoundCm));
		BoundsObj->SetObjectField(TEXT("max"), MakeVec3FieldJson(MaxBoundCm));
		Spec->SetObjectField(TEXT("fixed_bounds"), BoundsObj);
	}
	if (!UserParams.IsEmpty())
	{
		Spec->SetArrayField(TEXT("user_parameters"), UserParams);
	}

	TSharedRef<FJsonObject> Em = MakeShared<FJsonObject>();
	Em->SetStringField(TEXT("emitter_name"), EmitterName.IsEmpty() ? TEXT("MainEmitter") : EmitterName);
	Em->SetStringField(TEXT("kind"), TEXT("standard"));
	Em->SetBoolField(TEXT("local_space"), false);
	Em->SetBoolField(TEXT("determinism"), true);
	Em->SetNumberField(TEXT("random_seed"), 42);

	if (MeshRendererAsset)
	{
		Em->SetBoolField(TEXT("clear_default_renderers"), true);
		TSharedRef<FJsonObject> MeshRend = MakeShared<FJsonObject>();
		MeshRend->SetStringField(TEXT("renderer_type"), TEXT("mesh"));
		MeshRend->SetStringField(TEXT("mesh_path"), MeshRendererAsset->GetPathName());
		if (MeshOverrideMat)
		{
			MeshRend->SetStringField(TEXT("material_path"), MeshOverrideMat->GetPathName());
		}
		TArray<TSharedPtr<FJsonValue>> Rends;
		Rends.Add(MakeShared<FJsonValueObject>(MeshRend));
		Em->SetArrayField(TEXT("renderers"), Rends);
	}

	TArray<TSharedPtr<FJsonValue>> Emitters;
	Emitters.Add(MakeShared<FJsonValueObject>(Em));
	Spec->SetArrayField(TEXT("emitters"), Emitters);

	TSharedPtr<FJsonObject> AsmRes;
	if (!FVFXForgeNiagaraSystemAssembler::AssembleSystemFromSpec(Spec, AsmRes))
	{
		OutErrCode = AsmRes.IsValid() ? AsmRes->GetStringField(TEXT("error_code")) : TEXT("NIAGARA_CARRIER_ASSEMBLY_FAILED");
		OutErrMsg = AsmRes.IsValid() ? AsmRes->GetStringField(TEXT("error_message")) : TEXT("Failed to assemble playable carrier UNiagaraSystem.");
		return nullptr;
	}

	const FString CreatedPath = AsmRes->GetStringField(TEXT("asset_path"));
	UNiagaraSystem* NS = LoadObject<UNiagaraSystem>(nullptr, *CreatedPath);
	if (!NS)
	{
		OutErrCode = TEXT("NIAGARA_CARRIER_LOAD_FAILED");
		OutErrMsg = FString::Printf(TEXT("Assembled UNiagaraSystem could not be resolved at '%s'."), *CreatedPath);
		return nullptr;
	}

	bool bCreatedNew = true;
	AsmRes->TryGetBoolField(TEXT("created_new_system"), bCreatedNew);
	if (bCreatedNew)
	{
		Journal.TrackCreated(NS, /*bIsSharedMaster=*/false);
	}
	else
	{
		Journal.ReusedAssets.Add(NS->GetPathName());
	}
	NS->GetOutermost()->MarkPackageDirty();
	InOutPackagesToSave.AddUnique(NS->GetOutermost());
	return NS;
}

UMaterial* EnsureCanonicalSvtVolumeMasterMaterial(
	const FString& MasterFolder,
	USparseVolumeTexture* DefaultSVT,
	FVFXSagaJournal& Journal,
	bool& bOutCreatedNew,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	bOutCreatedNew = false;
	const FString MasterName = TEXT("M_VFX_SVT_Volume_V1");
	const FString PackageName = MasterFolder / MasterName;
	const FString ObjectPath = PackageName + TEXT(".") + MasterName;

	UMaterial* Existing = FindObject<UMaterial>(nullptr, *ObjectPath);
	if (!Existing && FPackageName::DoesPackageExist(PackageName))
	{
		Existing = LoadObject<UMaterial>(nullptr, *ObjectPath);
	}
	if (Existing && Existing->MaterialDomain == MD_Volume)
	{
		Journal.ReusedAssets.Add(Existing->GetPathName());
		return Existing;
	}

	UPackage* Package = Existing ? Existing->GetOutermost() : CreatePackage(*PackageName);
	if (!Package)
	{
		OutErrorCode = TEXT("SVT_MASTER_PACKAGE_FAILED");
		OutErrorMessage = FString::Printf(TEXT("Could not create package %s."), *PackageName);
		return nullptr;
	}
	Package->MarkAsFullyLoaded();

	UMaterial* Material = Existing;
	if (!Material)
	{
		UMaterialFactoryNew* Factory = NewObject<UMaterialFactoryNew>();
		Material = Cast<UMaterial>(Factory->FactoryCreateNew(
			UMaterial::StaticClass(), Package, FName(*MasterName), RF_Public | RF_Standalone | RF_Transactional, nullptr, GWarn));
		if (!Material)
		{
			OutErrorCode = TEXT("SVT_MASTER_CREATE_FAILED");
			OutErrorMessage = TEXT("Could not create M_VFX_SVT_Volume_V1.");
			return nullptr;
		}
	}
	else
	{
		Material->Modify();
		UMaterialEditingLibrary::DeleteAllMaterialExpressions(Material);
	}

	Material->MaterialDomain = MD_Volume;
	Material->BlendMode = BLEND_Additive;
	Material->SetUsageByFlag(MATUSAGE_HeterogeneousVolumes, true);

	auto NewExpr = [Material](UClass* Class, int32 X, int32 Y)
	{
		return UMaterialEditingLibrary::CreateMaterialExpression(Material, Class, X, Y);
	};
	UMaterialExpressionSparseVolumeTextureSampleParameter* Sample = Cast<UMaterialExpressionSparseVolumeTextureSampleParameter>(NewExpr(UMaterialExpressionSparseVolumeTextureSampleParameter::StaticClass(), -900, 0));
	UMaterialExpressionComponentMask* Density = Cast<UMaterialExpressionComponentMask>(NewExpr(UMaterialExpressionComponentMask::StaticClass(), -650, 0));
	UMaterialExpressionScalarParameter* DensityScale = Cast<UMaterialExpressionScalarParameter>(NewExpr(UMaterialExpressionScalarParameter::StaticClass(), -650, 180));
	UMaterialExpressionMultiply* Extinction = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), -380, 40));
	UMaterialExpressionVectorParameter* Tint = Cast<UMaterialExpressionVectorParameter>(NewExpr(UMaterialExpressionVectorParameter::StaticClass(), -380, 260));
	UMaterialExpressionScalarParameter* EmissiveScale = Cast<UMaterialExpressionScalarParameter>(NewExpr(UMaterialExpressionScalarParameter::StaticClass(), -380, 400));
	UMaterialExpressionMultiply* TintIntensity = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), -100, 300));
	UMaterialExpressionMultiply* Emissive = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), 150, 190));

	if (!Sample || !Density || !DensityScale || !Extinction || !Tint || !EmissiveScale || !TintIntensity || !Emissive)
	{
		if (!Existing) FVFXForgeManifestIR::DetachAndGarbageAsset(*Material);
		OutErrorCode = TEXT("SVT_MASTER_EXPR_FAILED");
		OutErrorMessage = TEXT("Failed to allocate SparseVolumeTexture Volume material expressions.");
		return nullptr;
	}

	Sample->SparseVolumeTexture = DefaultSVT;
	Sample->ParameterName = TEXT("SparseVolumeTexture");
	Sample->ExpressionGUID = FGuid::NewGuid();
	Density->R = true; Density->G = false; Density->B = false; Density->A = false;
	Density->Input.Connect(0, Sample);
	DensityScale->ParameterName = TEXT("DensityScale");
	DensityScale->DefaultValue = 1.0f;
	DensityScale->ExpressionGUID = FGuid::NewGuid();
	Extinction->A.Connect(0, Density);
	Extinction->B.Connect(0, DensityScale);
	Tint->ParameterName = TEXT("EmissiveTint");
	Tint->DefaultValue = FLinearColor(1.0f, 0.28f, 0.04f, 1.0f);
	Tint->ExpressionGUID = FGuid::NewGuid();
	EmissiveScale->ParameterName = TEXT("EmissiveIntensity");
	EmissiveScale->DefaultValue = 2.0f;
	EmissiveScale->ExpressionGUID = FGuid::NewGuid();
	TintIntensity->A.Connect(0, Tint);
	TintIntensity->B.Connect(0, EmissiveScale);
	Emissive->A.Connect(0, TintIntensity);
	Emissive->B.Connect(0, Extinction);

	if (!UMaterialEditingLibrary::ConnectMaterialProperty(Extinction, TEXT(""), MP_Opacity)
		|| !UMaterialEditingLibrary::ConnectMaterialProperty(Emissive, TEXT(""), MP_EmissiveColor))
	{
		if (!Existing) FVFXForgeManifestIR::DetachAndGarbageAsset(*Material);
		OutErrorCode = TEXT("SVT_MASTER_WIRE_FAILED");
		OutErrorMessage = TEXT("Failed to wire Volume material outputs.");
		return nullptr;
	}

	Material->PostEditChange();
	UMaterialEditingLibrary::RecompileMaterial(Material);
	Material->EnsureIsComplete();
	if (Material->IsCompiling() || (Material->IsCompilingOrHadCompileError(GMaxRHIShaderPlatform) && FApp::CanEverRender()))
	{
		if (!Existing) FVFXForgeManifestIR::DetachAndGarbageAsset(*Material);
		OutErrorCode = TEXT("SVT_MASTER_COMPILE_FAILED");
		OutErrorMessage = TEXT("Volume Master Material M_VFX_SVT_Volume_V1 failed shader compilation.");
		return nullptr;
	}

	if (!Existing)
	{
		FAssetRegistryModule::AssetCreated(Material);
		Journal.TrackCreated(Material, /*bIsSharedMaster=*/true);
		bOutCreatedNew = true;
	}
	else
	{
		Journal.ReusedAssets.Add(Material->GetPathName());
	}
	Package->MarkPackageDirty();
	return Material;
}
} // namespace

bool FVFXForgeManifestConsumer::ConsumeManifest(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = MakeConsumerError(TEXT("WRONG_THREAD"), TEXT("consume_vfx_asset_manifest must run on the Unreal game thread."));
		return false;
	}

	FString ManifestPath;
	FString TargetFolderRaw;
	if (!Input.IsValid()
		|| !Input->TryGetStringField(TEXT("manifest_path"), ManifestPath) || ManifestPath.IsEmpty()
		|| !Input->TryGetStringField(TEXT("target_folder"), TargetFolderRaw) || TargetFolderRaw.IsEmpty())
	{
		OutResult = MakeConsumerError(TEXT("INVALID_ARGUMENT"), TEXT("manifest_path and target_folder are required non-empty strings."));
		return false;
	}

	const FString TargetFolder = FVFXForgeManifestIR::TrimTrailingSlash(TargetFolderRaw);
	if (!TargetFolder.StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive) || !FPackageName::IsValidLongPackageName(TargetFolder))
	{
		OutResult = MakeConsumerError(TEXT("INVALID_TARGET_FOLDER"), TEXT("target_folder must be a valid /Game/... folder path."));
		return false;
	}

	FString MasterFolder = DefaultMasterFolder;
	if (Input->TryGetStringField(TEXT("master_material_folder"), MasterFolder) && !MasterFolder.IsEmpty())
	{
		MasterFolder = FVFXForgeManifestIR::TrimTrailingSlash(MasterFolder);
		if (!MasterFolder.StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive) || !FPackageName::IsValidLongPackageName(MasterFolder))
		{
			OutResult = MakeConsumerError(TEXT("INVALID_MASTER_FOLDER"), TEXT("master_material_folder must be a valid /Game/... folder path."));
			return false;
		}
	}
	else
	{
		MasterFolder = DefaultMasterFolder;
	}

	FString ExistingNiagaraPath;
	Input->TryGetStringField(TEXT("niagara_system_path"), ExistingNiagaraPath);

	FString EmitterName = TEXT("MainEmitter");
	if (Input->HasField(TEXT("emitter_name")))
	{
		FString Tmp;
		if (Input->TryGetStringField(TEXT("emitter_name"), Tmp) && !Tmp.IsEmpty())
		{
			EmitterName = Tmp;
		}
	}

	int32 RendererIndex = 0;
	double RendererIndexNum = 0.0;
	if (Input->TryGetNumberField(TEXT("renderer_index"), RendererIndexNum) && FMath::IsFinite(RendererIndexNum) && RendererIndexNum >= 0.0)
	{
		RendererIndex = static_cast<int32>(RendererIndexNum);
	}

	bool bSaveAssets = true;
	Input->TryGetBoolField(TEXT("save_assets"), bSaveAssets);

	bool bAllowReuse = true;
	Input->TryGetBoolField(TEXT("allow_reuse_existing"), bAllowReuse);

	bool bAssembleNiagaraSystem = true;
	Input->TryGetBoolField(TEXT("assemble_niagara_system"), bAssembleNiagaraSystem);

	bool bInjectPhase2Failure = false;
	Input->TryGetBoolField(TEXT("inject_phase2_failure"), bInjectPhase2Failure);

	// 1. Parse & Normalize Manifest into Canonical Asset IR (supports v1.5 legacy & v1.6 typed extensions)
	FVFXCanonicalAssetIR IR;
	FString ParseErrCode, ParseErrMsg;
	if (!FVFXForgeManifestIR::ParseAndNormalize(ManifestPath, IR, ParseErrCode, ParseErrMsg))
	{
		OutResult = MakeConsumerError(ParseErrCode, ParseErrMsg);
		return false;
	}

	// Start persistent Saga transaction journal
	FVFXSagaJournal Journal;
	Journal.Init(ManifestPath, IR.AssetName, TargetFolder);
	Journal.SkippedPasses = IR.SkippedPasses;

	auto FailWithSagaRollback = [&](const FString& Code, const FString& Msg) -> bool
	{
		Journal.Compensate(Code, Msg);
		OutResult = MakeConsumerError(Code, Msg);
		OutResult->SetStringField(TEXT("tx_id"), Journal.TxId);
		OutResult->SetStringField(TEXT("journal_path"), Journal.JournalPath);
		OutResult->SetStringField(TEXT("saga_status"), Journal.Status);
		OutResult->SetBoolField(TEXT("compensated"), Journal.bCompensated);
		OutResult->SetObjectField(TEXT("saga_journal"), Journal.ToJson());
		return false;
	};

	// =========================================================================
	// Branch C: geometry_ext v1.0 (+ optional vat_ext v1.0) — Houdini Pillar #3
	// =========================================================================
	if (IR.GeometryExt.bPresent && !IR.FlipbookExt.bPresent && !IR.TextureExt.bPresent)
	{
		TArray<UPackage*> GeoPackagesToSave;
		TSharedRef<FJsonObject> ImportedMeshesJson = MakeShared<FJsonObject>();
		TSharedRef<FJsonObject> ImportedVatTexturesJson = MakeShared<FJsonObject>();
		TMap<FString, UStaticMesh*> MeshesById;

		// 1. Validate SideFX_Labs decoder ABI, timeline boundary, two-pass transaction & VAT EXR role distributions FIRST!
		UMaterialFunction* LabsVatFunc = nullptr;
		FString ActualDecoderSha;
		TSharedPtr<FJsonObject> VatRoleReport;
		TSharedPtr<FJsonObject> VatLookupReport;
		FString PosDisk, RotDisk, LookupDisk;
		FString PosSha, RotSha, LookupSha;
		if (IR.VatExt.bPresent)
		{
			FString AbiErrCode, AbiErrMsg;
			if (!FVFXForgeVATArtifactConsumer::VerifyDecoderABI(IR.VatExt, LabsVatFunc, ActualDecoderSha, AbiErrCode, AbiErrMsg))
			{
				return FailWithSagaRollback(AbiErrCode, AbiErrMsg);
			}
			for (const FVFXCanonicalPassIR& P : IR.ActivePasses)
			{
				if (P.RoleKey == TEXT("vat_position")) { PosDisk = P.DiskPath; PosSha = P.ComputedSha256; }
				else if (P.RoleKey == TEXT("vat_rotation")) { RotDisk = P.DiskPath; RotSha = P.ComputedSha256; }
				else if (P.RoleKey == TEXT("vat_lookup")) { LookupDisk = P.DiskPath; LookupSha = P.ComputedSha256; }
			}
			if (PosDisk.IsEmpty() || RotDisk.IsEmpty())
			{
				return FailWithSagaRollback(TEXT("VAT_ARTIFACT_ROLE_MISMATCH"), TEXT("VAT manifest requires both vat_position and vat_rotation EXR passes."));
			}
			FString TlErrCode, TlErrMsg;
			if (!FVFXForgeVATArtifactConsumer::VerifyVATTimelineBoundary(IR.VatExt, PosDisk, TlErrCode, TlErrMsg))
			{
				return FailWithSagaRollback(TlErrCode, TlErrMsg);
			}
			if (IR.VatExt.Mode.Equals(TEXT("dynamic_remesh"), ESearchCase::IgnoreCase))
			{
				if (LookupDisk.IsEmpty())
				{
					return FailWithSagaRollback(TEXT("VAT_LOOKUP_INTEGRITY_FAILED"), TEXT("Dynamic remeshing VAT requires vat_lookup EXR pass."));
				}
				FString TpErrCode, TpErrMsg;
				if (!FVFXForgeVATArtifactConsumer::VerifyTwoPassTransaction(IR.VatExt, LookupSha, PosSha, RotSha, TpErrCode, TpErrMsg))
				{
					return FailWithSagaRollback(TpErrCode, TpErrMsg);
				}
			}
			FString RoleErrCode, RoleErrMsg;
			if (!FVFXForgeVATArtifactConsumer::VerifyVATRoleDistributions(PosDisk, RotDisk, VatRoleReport, RoleErrCode, RoleErrMsg))
			{
				return FailWithSagaRollback(RoleErrCode, RoleErrMsg);
			}
		}

		// 2. Import all StaticMesh or SkeletalMesh artifacts synchronously via UFbxFactory::ImportObject
		for (const FVFXGeometryMeshIR& MeshSpec : IR.GeometryExt.Meshes)
		{
			bool bMeshReused = false;
			TSharedPtr<FJsonObject> IntegrityRep;
			FString ErrCode, ErrMsg;
			if (MeshSpec.Role.Equals(TEXT("skeletal_debris_mesh"), ESearchCase::IgnoreCase))
			{
				USkeleton* Skel = nullptr;
				UAnimSequence* AnimSeq = nullptr;
				USkeletalMesh* SkelMesh = FVFXForgeGeometryArtifactConsumer::ImportOrReuseSkeletalMesh(
					MeshSpec, TargetFolder, IR.AssetName, bAllowReuse, Journal, GeoPackagesToSave,
					Skel, AnimSeq, bMeshReused, IntegrityRep, ErrCode, ErrMsg);
				if (!SkelMesh)
				{
					return FailWithSagaRollback(ErrCode, ErrMsg);
				}
				TSharedRef<FJsonObject> MInfo = MakeShared<FJsonObject>();
				MInfo->SetStringField(TEXT("asset_path"), SkelMesh->GetPathName());
				MInfo->SetStringField(TEXT("skeleton_path"), Skel ? Skel->GetPathName() : FString());
				MInfo->SetStringField(TEXT("anim_sequence_path"), AnimSeq ? AnimSeq->GetPathName() : FString());
				MInfo->SetStringField(TEXT("role"), MeshSpec.Role);
				MInfo->SetStringField(TEXT("sha256"), MeshSpec.ComputedSha256);
				MInfo->SetBoolField(TEXT("reused"), bMeshReused);
				if (IntegrityRep.IsValid())
				{
					MInfo->SetObjectField(TEXT("integrity"), IntegrityRep.ToSharedRef());
				}
				ImportedMeshesJson->SetObjectField(MeshSpec.Id, MInfo);
			}
			else
			{
				UStaticMesh* Mesh = FVFXForgeGeometryArtifactConsumer::ImportOrReuseStaticMesh(
					MeshSpec, TargetFolder, IR.AssetName, bAllowReuse, Journal, bMeshReused, IntegrityRep, ErrCode, ErrMsg);
				if (!Mesh)
				{
					return FailWithSagaRollback(ErrCode, ErrMsg);
				}
				MeshesById.Add(MeshSpec.Id, Mesh);
				if (!bMeshReused)
				{
					GeoPackagesToSave.AddUnique(Mesh->GetOutermost());
				}
				TSharedRef<FJsonObject> MInfo = MakeShared<FJsonObject>();
				MInfo->SetStringField(TEXT("asset_path"), Mesh->GetPathName());
				MInfo->SetStringField(TEXT("role"), MeshSpec.Role);
				MInfo->SetStringField(TEXT("sha256"), MeshSpec.ComputedSha256);
				MInfo->SetBoolField(TEXT("reused"), bMeshReused);
				if (IntegrityRep.IsValid())
				{
					MInfo->SetObjectField(TEXT("integrity"), IntegrityRep.ToSharedRef());
				}
				ImportedMeshesJson->SetObjectField(MeshSpec.Id, MInfo);
			}
		}
		Journal.MarkStep(TEXT("meshes_imported"), TEXT("meshes_imported"));

		// 3. If vat_ext present, import HDR EXRs strictly as TC_HDR_F32/NoMipmaps/Nearest/NeverStream & compile mode-specific Master Material!
		UMaterial* VatMasterMat = nullptr;
		UMaterialInstanceConstant* VatMI = nullptr;
		bool bVatMasterCreated = false, bVatMICreated = false;
		TSharedPtr<FJsonObject> VatFuncPinReport;
		if (IR.VatExt.bPresent)
		{
			UTexture2D* PosTex = nullptr;
			UTexture2D* RotTex = nullptr;
			UTexture2D* LookupTex = nullptr;
			for (const FVFXCanonicalPassIR& PassSpec : IR.ActivePasses)
			{
				bool bTexReused = false;
				FString ErrCode, ErrMsg;
				UTexture2D* Tex = FVFXForgeVATArtifactConsumer::ImportOrReuseVATExrTexture(
					PassSpec, TargetFolder, IR.AssetName, bAllowReuse, Journal, bTexReused, ErrCode, ErrMsg);
				if (!Tex)
				{
					return FailWithSagaRollback(ErrCode, ErrMsg);
				}
				if (!bTexReused)
				{
					GeoPackagesToSave.AddUnique(Tex->GetOutermost());
				}
				if (PassSpec.RoleKey == TEXT("vat_position")) PosTex = Tex;
				else if (PassSpec.RoleKey == TEXT("vat_rotation")) RotTex = Tex;
				else if (PassSpec.RoleKey == TEXT("vat_lookup")) LookupTex = Tex;

				TSharedRef<FJsonObject> TInfo = MakeShared<FJsonObject>();
				TInfo->SetStringField(TEXT("asset_path"), Tex->GetPathName());
				TInfo->SetStringField(TEXT("compression_settings"), FVFXForgeManifestIR::DescribeCompression(Tex->CompressionSettings));
				TInfo->SetBoolField(TEXT("srgb"), Tex->SRGB != 0);
				TInfo->SetBoolField(TEXT("never_stream"), Tex->NeverStream != 0);
				TInfo->SetStringField(TEXT("filter"), Tex->Filter == TF_Nearest ? TEXT("TF_Nearest") : TEXT("Other"));
				TInfo->SetStringField(TEXT("sha256"), PassSpec.ComputedSha256);
				TInfo->SetBoolField(TEXT("reused"), bTexReused);
				ImportedVatTexturesJson->SetObjectField(PassSpec.RoleKey, TInfo);
			}
			Journal.MarkStep(TEXT("vat_textures_imported"), TEXT("vat_textures_imported"));

			FString MatErrCode, MatErrMsg;
			bool bMatOk = false;
			if (IR.VatExt.Mode.Equals(TEXT("dynamic_remesh"), ESearchCase::IgnoreCase))
			{
				FString LookupErrCode, LookupErrMsg;
				if (!FVFXForgeVATArtifactConsumer::VerifyLookupTextureIntegrity(LookupTex, LookupDisk, VatLookupReport, LookupErrCode, LookupErrMsg))
				{
					return FailWithSagaRollback(LookupErrCode, LookupErrMsg);
				}
				bMatOk = FVFXForgeVATArtifactConsumer::CompileDynamicRemeshVATMaterial(
					IR, LabsVatFunc, PosTex, RotTex, LookupTex, TargetFolder, MasterFolder, Journal, GeoPackagesToSave,
					VatMasterMat, VatMI, bVatMasterCreated, bVatMICreated, VatFuncPinReport, MatErrCode, MatErrMsg);
			}
			else if (IR.VatExt.Mode.Equals(TEXT("soft"), ESearchCase::IgnoreCase))
			{
				bMatOk = FVFXForgeVATArtifactConsumer::CompileSoftVATMaterial(
					IR, LabsVatFunc, PosTex, RotTex, TargetFolder, MasterFolder, Journal, GeoPackagesToSave,
					VatMasterMat, VatMI, bVatMasterCreated, bVatMICreated, VatFuncPinReport, MatErrCode, MatErrMsg);
			}
			else
			{
				bMatOk = FVFXForgeVATArtifactConsumer::CompileRigidVATMaterial(
					IR, LabsVatFunc, PosTex, RotTex, TargetFolder, MasterFolder, Journal, GeoPackagesToSave,
					VatMasterMat, VatMI, bVatMasterCreated, bVatMICreated, VatFuncPinReport, MatErrCode, MatErrMsg);
			}
			if (!bMatOk)
			{
				return FailWithSagaRollback(MatErrCode, MatErrMsg);
			}
			Journal.MarkStep(TEXT("vat_materials_ready"), TEXT("vat_materials_ready"));
		}

		// 4. Optional v1.3 playable UNiagaraSystem (NS_<AssetName>) bound to carrier UStaticMesh (+ VatMI override when vat_ext present)
		UNiagaraSystem* GeoNiagaraSys = nullptr;
		if (bAssembleNiagaraSystem && !MeshesById.IsEmpty())
		{
			UStaticMesh* CarrierMesh = nullptr;
			if (IR.VatExt.bPresent && !IR.VatExt.MeshRef.IsEmpty())
			{
				CarrierMesh = MeshesById.FindRef(IR.VatExt.MeshRef);
			}
			if (!CarrierMesh)
			{
				for (const TPair<FString, UStaticMesh*>& Pair : MeshesById)
				{
					CarrierMesh = Pair.Value;
					break;
				}
			}
			if (CarrierMesh)
			{
				TArray<TSharedPtr<FJsonValue>> VatUserParams;
				if (IR.VatExt.bPresent)
				{
					TSharedRef<FJsonObject> FpsParam = MakeShared<FJsonObject>();
					FpsParam->SetStringField(TEXT("param_name"), TEXT("User.VAT_SampleFps"));
					FpsParam->SetStringField(TEXT("param_type"), TEXT("float"));
					FpsParam->SetNumberField(TEXT("default_value"), IR.VatExt.SampleFps);
					VatUserParams.Add(MakeShared<FJsonValueObject>(FpsParam));

					TSharedRef<FJsonObject> FramesParam = MakeShared<FJsonObject>();
					FramesParam->SetStringField(TEXT("param_name"), TEXT("User.VAT_SampleCount"));
					FramesParam->SetStringField(TEXT("param_type"), TEXT("int"));
					FramesParam->SetNumberField(TEXT("default_value"), IR.VatExt.SampleCount);
					VatUserParams.Add(MakeShared<FJsonValueObject>(FramesParam));
				}
				FString NsErrCode, NsErrMsg;
				GeoNiagaraSys = AssemblePlayableCarrierSystem(
					TargetFolder,
					IR.AssetName,
					EmitterName,
					VatUserParams,
					CarrierMesh,
					VatMI,
					IR.VatExt.bPresent,
					FVector(IR.VatExt.BoundMinCm),
					FVector(IR.VatExt.BoundMaxCm),
					bAllowReuse,
					Journal,
					GeoPackagesToSave,
					NsErrCode,
					NsErrMsg);
				if (!GeoNiagaraSys)
				{
					return FailWithSagaRollback(NsErrCode, NsErrMsg);
				}
			}
		}

		bool bSavedOk = false;
		if (bSaveAssets && !GeoPackagesToSave.IsEmpty())
		{
			bSavedOk = UEditorLoadingAndSavingUtils::SavePackages(GeoPackagesToSave, false);
			if (!bSavedOk)
			{
				return FailWithSagaRollback(TEXT("SAVE_PACKAGES_FAILED"), TEXT("Failed to save geometry_ext/vat_ext packages to disk."));
			}
			for (FVFXSagaCreatedEntry& E : Journal.CreatedEntries) E.bSavedToDisk = true;
		}
		Journal.MarkStep(TEXT("committed"), TEXT("committed"));

		OutResult = MakeShared<FJsonObject>();
		OutResult->SetBoolField(TEXT("success"), true);
		OutResult->SetStringField(TEXT("schema"), IR.SourceSchema);
		OutResult->SetStringField(TEXT("manifest_path"), IR.ManifestPath);
		OutResult->SetStringField(TEXT("manifest_sha256"), IR.ManifestSha256);
		OutResult->SetStringField(TEXT("consumer_route"), IR.VatExt.bPresent ? TEXT("geometry_ext+vat_ext/v1.0") : TEXT("geometry_ext/v1.0"));
		OutResult->SetStringField(TEXT("tx_id"), Journal.TxId);
		OutResult->SetStringField(TEXT("journal_path"), Journal.JournalPath);
		OutResult->SetStringField(TEXT("saga_status"), Journal.Status);
		OutResult->SetStringField(TEXT("asset_name"), IR.AssetName);
		OutResult->SetObjectField(TEXT("imported_meshes"), ImportedMeshesJson);
		if (IR.VatExt.bPresent)
		{
			OutResult->SetObjectField(TEXT("imported_textures"), ImportedVatTexturesJson);
			OutResult->SetStringField(TEXT("master_material_path"), VatMasterMat ? VatMasterMat->GetPathName() : FString());
			OutResult->SetStringField(TEXT("material_instance_path"), VatMI ? VatMI->GetPathName() : FString());
			OutResult->SetStringField(TEXT("decoder_runtime_sha256"), ActualDecoderSha);
			if (VatRoleReport.IsValid()) OutResult->SetObjectField(TEXT("vat_role_audit"), VatRoleReport.ToSharedRef());
			if (VatFuncPinReport.IsValid()) OutResult->SetObjectField(TEXT("vat_function_pins"), VatFuncPinReport.ToSharedRef());
		}
		if (GeoNiagaraSys)
		{
			OutResult->SetStringField(TEXT("niagara_system_path"), GeoNiagaraSys->GetPathName());
			OutResult->SetBoolField(TEXT("niagara_assembled"), true);
		}
		OutResult->SetBoolField(TEXT("saved"), bSavedOk);
		OutResult->SetStringField(TEXT("evidence_level"), bSavedOk ? TEXT("L4_UE_GEOMETRY_VAT_SAVED") : TEXT("L3_UE_GEOMETRY_IMPORTED"));

		// Write separate consumer receipt next to manifest (NEVER touch producer vfx_asset.manifest.json!)
		const FString ConsumerReceiptPath = FPaths::GetPath(IR.ManifestPath) / FString::Printf(TEXT("%s_ue58_consumer_receipt.json"), *IR.AssetName);
		FString ReceiptText;
		const TSharedRef<TJsonWriter<>> RecWriter = TJsonWriterFactory<>::Create(&ReceiptText);
		FJsonSerializer::Serialize(OutResult.ToSharedRef(), RecWriter);
		RecWriter->Close();
		if (FFileHelper::SaveStringToFile(ReceiptText, *ConsumerReceiptPath))
		{
			OutResult->SetStringField(TEXT("consumer_receipt_path"), ConsumerReceiptPath);
		}
		return true;
	}

	// =========================================================================
	// Branch D: point_cache_ext v1.0 — Persistent-ID RGBA32F EXR Point Cache
	// =========================================================================
	if (IR.PointCacheExt.bPresent)
	{
		FString OwnErrCode, OwnErrMsg;
		if (!FVFXForgeSpatialCacheConsumer::ValidatePointCacheOwnership(IR.PointCacheExt, OwnErrCode, OwnErrMsg))
		{
			return FailWithSagaRollback(OwnErrCode, OwnErrMsg);
		}

		TArray<UPackage*> PcPackagesToSave;
		TSharedRef<FJsonObject> ImportedPcTexJson = MakeShared<FJsonObject>();
		FString PosLifeDisk, VelScaleDisk, OrientDisk;
		UTexture2D* PosLifeTex = nullptr;
		UTexture2D* VelScaleTex = nullptr;
		UTexture2D* OrientTex = nullptr;

		for (const FVFXCanonicalPassIR& PassSpec : IR.ActivePasses)
		{
			bool bTexReused = false;
			FString ErrCode, ErrMsg;
			UTexture2D* Tex = FVFXForgeVATArtifactConsumer::ImportOrReuseVATExrTexture(
				PassSpec, TargetFolder, IR.AssetName, bAllowReuse, Journal, bTexReused, ErrCode, ErrMsg);
			if (!Tex)
			{
				return FailWithSagaRollback(ErrCode, ErrMsg);
			}
			if (!bTexReused)
			{
				PcPackagesToSave.AddUnique(Tex->GetOutermost());
			}
			if (PassSpec.RoleKey == TEXT("point_cache_pos_life")) { PosLifeDisk = PassSpec.DiskPath; PosLifeTex = Tex; }
			else if (PassSpec.RoleKey == TEXT("point_cache_vel_scale")) { VelScaleDisk = PassSpec.DiskPath; VelScaleTex = Tex; }
			else if (PassSpec.RoleKey == TEXT("point_cache_orient")) { OrientDisk = PassSpec.DiskPath; OrientTex = Tex; }

			TSharedRef<FJsonObject> TInfo = MakeShared<FJsonObject>();
			TInfo->SetStringField(TEXT("asset_path"), Tex->GetPathName());
			TInfo->SetStringField(TEXT("compression_settings"), FVFXForgeManifestIR::DescribeCompression(Tex->CompressionSettings));
			TInfo->SetBoolField(TEXT("srgb"), Tex->SRGB != 0);
			TInfo->SetBoolField(TEXT("never_stream"), Tex->NeverStream != 0);
			TInfo->SetStringField(TEXT("filter"), Tex->Filter == TF_Nearest ? TEXT("TF_Nearest") : TEXT("Other"));
			TInfo->SetStringField(TEXT("sha256"), PassSpec.ComputedSha256);
			TInfo->SetBoolField(TEXT("reused"), bTexReused);
			ImportedPcTexJson->SetObjectField(PassSpec.RoleKey, TInfo);
		}
		Journal.MarkStep(TEXT("point_cache_textures_imported"), TEXT("point_cache_textures_imported"));

		FVFXPointCacheDecodedTable Table;
		FString DecErrCode, DecErrMsg;
		if (!FVFXForgeSpatialCacheConsumer::LoadPointCacheDecodedTable(
			IR.PointCacheExt, PosLifeDisk, VelScaleDisk, OrientDisk, Table, DecErrCode, DecErrMsg))
		{
			return FailWithSagaRollback(DecErrCode, DecErrMsg);
		}
		TSharedPtr<FJsonObject> TemporalRep;
		FString TmpErrCode, TmpErrMsg;
		if (!FVFXForgeSpatialCacheConsumer::VerifyPointCacheTemporalSemantics(
			Table, IR.PointCacheExt.GroundTruthJsonPath, TemporalRep, TmpErrCode, TmpErrMsg))
		{
			return FailWithSagaRollback(TmpErrCode, TmpErrMsg);
		}

		UNiagaraSystem* PcNiagaraSys = nullptr;
		if (bAssembleNiagaraSystem)
		{
			TArray<TSharedPtr<FJsonValue>> PcUserParams;
			auto AddTexParam = [&](const TCHAR* Name, UTexture2D* Tex)
			{
				if (!Tex) return;
				TSharedRef<FJsonObject> P = MakeShared<FJsonObject>();
				P->SetStringField(TEXT("param_name"), Name);
				P->SetStringField(TEXT("param_type"), TEXT("Texture"));
				P->SetStringField(TEXT("default_asset_path"), Tex->GetPathName());
				PcUserParams.Add(MakeShared<FJsonValueObject>(P));
			};
			AddTexParam(TEXT("User.PosLifeTexture"), PosLifeTex);
			AddTexParam(TEXT("User.VelScaleTexture"), VelScaleTex);
			AddTexParam(TEXT("User.OrientTexture"), OrientTex);

			auto AddNumParam = [&](const TCHAR* Name, const TCHAR* Type, double Val)
			{
				TSharedRef<FJsonObject> P = MakeShared<FJsonObject>();
				P->SetStringField(TEXT("param_name"), Name);
				P->SetStringField(TEXT("param_type"), Type);
				P->SetNumberField(TEXT("default_value"), Val);
				PcUserParams.Add(MakeShared<FJsonValueObject>(P));
			};
			AddNumParam(TEXT("User.UniqueParticleCount"), TEXT("int"), IR.PointCacheExt.UniqueParticleCount);
			AddNumParam(TEXT("User.CacheFrameCount"), TEXT("int"), IR.PointCacheExt.FrameCount);
			AddNumParam(TEXT("User.CacheFps"), TEXT("float"), IR.PointCacheExt.Fps);

			FString NsErrCode, NsErrMsg;
			PcNiagaraSys = AssemblePlayableCarrierSystem(
				TargetFolder, IR.AssetName, EmitterName, PcUserParams,
				nullptr, nullptr, false, FVector::ZeroVector, FVector::ZeroVector,
				bAllowReuse, Journal, PcPackagesToSave, NsErrCode, NsErrMsg);
			if (!PcNiagaraSys)
			{
				return FailWithSagaRollback(NsErrCode, NsErrMsg);
			}
		}

		bool bSavedOk = false;
		if (bSaveAssets && !PcPackagesToSave.IsEmpty())
		{
			bSavedOk = UEditorLoadingAndSavingUtils::SavePackages(PcPackagesToSave, false);
			if (!bSavedOk)
			{
				return FailWithSagaRollback(TEXT("SAVE_PACKAGES_FAILED"), TEXT("Failed to save point_cache_ext packages."));
			}
			for (FVFXSagaCreatedEntry& E : Journal.CreatedEntries) E.bSavedToDisk = true;
		}
		Journal.MarkStep(TEXT("committed"), TEXT("committed"));

		OutResult = MakeShared<FJsonObject>();
		OutResult->SetBoolField(TEXT("success"), true);
		OutResult->SetStringField(TEXT("schema"), IR.SourceSchema);
		OutResult->SetStringField(TEXT("manifest_path"), IR.ManifestPath);
		OutResult->SetStringField(TEXT("manifest_sha256"), IR.ManifestSha256);
		OutResult->SetStringField(TEXT("consumer_route"), TEXT("point_cache_ext/v1.0"));
		OutResult->SetStringField(TEXT("tx_id"), Journal.TxId);
		OutResult->SetStringField(TEXT("journal_path"), Journal.JournalPath);
		OutResult->SetStringField(TEXT("saga_status"), Journal.Status);
		OutResult->SetStringField(TEXT("asset_name"), IR.AssetName);
		OutResult->SetObjectField(TEXT("imported_textures"), ImportedPcTexJson);
		if (TemporalRep.IsValid()) OutResult->SetObjectField(TEXT("temporal_audit"), TemporalRep.ToSharedRef());
		if (PcNiagaraSys)
		{
			OutResult->SetStringField(TEXT("niagara_system_path"), PcNiagaraSys->GetPathName());
			OutResult->SetBoolField(TEXT("niagara_assembled"), true);
		}
		OutResult->SetBoolField(TEXT("saved"), bSavedOk);
		OutResult->SetStringField(TEXT("evidence_level"), bSavedOk ? TEXT("L4_UE_POINT_CACHE_SAVED") : TEXT("L3_UE_POINT_CACHE_VERIFIED"));

		const FString ConsumerReceiptPath = FPaths::GetPath(IR.ManifestPath) / FString::Printf(TEXT("%s_ue58_consumer_receipt.json"), *IR.AssetName);
		FString ReceiptText;
		const TSharedRef<TJsonWriter<>> RecWriter = TJsonWriterFactory<>::Create(&ReceiptText);
		FJsonSerializer::Serialize(OutResult.ToSharedRef(), RecWriter);
		RecWriter->Close();
		if (FFileHelper::SaveStringToFile(ReceiptText, *ConsumerReceiptPath))
		{
			OutResult->SetStringField(TEXT("consumer_receipt_path"), ConsumerReceiptPath);
		}
		return true;
	}

	// =========================================================================
	// Branch E: spline_ext v1.0 — Arc-Length + Parallel Transport Splines
	// =========================================================================
	if (IR.SplineExt.bPresent)
	{
		if (!IR.SplineExt.Parameterization.Equals(TEXT("arc_length"), ESearchCase::IgnoreCase))
		{
			return FailWithSagaRollback(TEXT("SPLINE_ARCLENGTH_PARITY_FAILED"),
				FString::Printf(TEXT("spline_ext requires parameterization='arc_length', got '%s'."), *IR.SplineExt.Parameterization));
		}

		TArray<UPackage*> SpPackagesToSave;
		UNiagaraSystem* SpNiagaraSys = nullptr;
		if (bAssembleNiagaraSystem)
		{
			TArray<TSharedPtr<FJsonValue>> SpUserParams;
			{
				TSharedRef<FJsonObject> P = MakeShared<FJsonObject>();
				P->SetStringField(TEXT("param_name"), TEXT("User.GuideSpline"));
				P->SetStringField(TEXT("param_type"), TEXT("Spline"));
				SpUserParams.Add(MakeShared<FJsonValueObject>(P));
			}
			{
				TSharedRef<FJsonObject> P = MakeShared<FJsonObject>();
				P->SetStringField(TEXT("param_name"), TEXT("User.SplineCurveCount"));
				P->SetStringField(TEXT("param_type"), TEXT("int"));
				P->SetNumberField(TEXT("default_value"), IR.SplineExt.Curves.Num());
				SpUserParams.Add(MakeShared<FJsonValueObject>(P));
			}
			{
				const double PrimaryLen = IR.SplineExt.Curves.Num() > 0 ? IR.SplineExt.Curves[0].TotalArcLengthCm : 100.0;
				TSharedRef<FJsonObject> P = MakeShared<FJsonObject>();
				P->SetStringField(TEXT("param_name"), TEXT("User.PrimaryArcLengthCm"));
				P->SetStringField(TEXT("param_type"), TEXT("float"));
				P->SetNumberField(TEXT("default_value"), PrimaryLen);
				SpUserParams.Add(MakeShared<FJsonValueObject>(P));
			}

			FString NsErrCode, NsErrMsg;
			SpNiagaraSys = AssemblePlayableCarrierSystem(
				TargetFolder, IR.AssetName, EmitterName, SpUserParams,
				nullptr, nullptr, false, FVector::ZeroVector, FVector::ZeroVector,
				bAllowReuse, Journal, SpPackagesToSave, NsErrCode, NsErrMsg);
			if (!SpNiagaraSys)
			{
				return FailWithSagaRollback(NsErrCode, NsErrMsg);
			}
		}

		if (bSaveAssets && !SpPackagesToSave.IsEmpty())
		{
			if (!UEditorLoadingAndSavingUtils::SavePackages(SpPackagesToSave, false))
			{
				return FailWithSagaRollback(TEXT("SAVE_PACKAGES_FAILED"), TEXT("Failed to save spline_ext Niagara System package."));
			}
			for (FVFXSagaCreatedEntry& E : Journal.CreatedEntries) E.bSavedToDisk = true;
		}
		Journal.MarkStep(TEXT("committed"), TEXT("committed"));

		OutResult = MakeShared<FJsonObject>();
		OutResult->SetBoolField(TEXT("success"), true);
		OutResult->SetStringField(TEXT("schema"), IR.SourceSchema);
		OutResult->SetStringField(TEXT("manifest_path"), IR.ManifestPath);
		OutResult->SetStringField(TEXT("manifest_sha256"), IR.ManifestSha256);
		OutResult->SetStringField(TEXT("consumer_route"), TEXT("spline_ext/v1.0"));
		OutResult->SetStringField(TEXT("tx_id"), Journal.TxId);
		OutResult->SetStringField(TEXT("journal_path"), Journal.JournalPath);
		OutResult->SetStringField(TEXT("saga_status"), Journal.Status);
		OutResult->SetStringField(TEXT("asset_name"), IR.AssetName);
		OutResult->SetNumberField(TEXT("curve_count"), IR.SplineExt.Curves.Num());
		OutResult->SetStringField(TEXT("parameterization"), IR.SplineExt.Parameterization);
		OutResult->SetStringField(TEXT("orientation_frame"), IR.SplineExt.OrientationFrame);
		if (SpNiagaraSys)
		{
			OutResult->SetStringField(TEXT("niagara_system_path"), SpNiagaraSys->GetPathName());
			OutResult->SetBoolField(TEXT("niagara_assembled"), true);
		}
		OutResult->SetBoolField(TEXT("saved"), true);
		OutResult->SetStringField(TEXT("evidence_level"), TEXT("L4_UE_SPLINE_PARSED"));

		const FString ConsumerReceiptPath = FPaths::GetPath(IR.ManifestPath) / FString::Printf(TEXT("%s_ue58_consumer_receipt.json"), *IR.AssetName);
		FString ReceiptText;
		const TSharedRef<TJsonWriter<>> RecWriter = TJsonWriterFactory<>::Create(&ReceiptText);
		FJsonSerializer::Serialize(OutResult.ToSharedRef(), RecWriter);
		RecWriter->Close();
		if (FFileHelper::SaveStringToFile(ReceiptText, *ConsumerReceiptPath))
		{
			OutResult->SetStringField(TEXT("consumer_receipt_path"), ConsumerReceiptPath);
		}
		return true;
	}

	// =========================================================================
	// Branch F: vector_field_ext v1.0 — Signed Velocity UE .fga -> UVectorFieldStatic
	// =========================================================================
	if (IR.VectorFieldExt.bPresent)
	{
		bool bVfReused = false;
		TSharedPtr<FJsonObject> VfRep;
		FString VfErrCode, VfErrMsg;
		UVectorFieldStatic* VF = FVFXForgeSpatialCacheConsumer::ImportOrReuseVectorFieldStatic(
			IR.VectorFieldExt, TargetFolder, IR.AssetName, bAllowReuse, Journal, bVfReused, VfRep, VfErrCode, VfErrMsg);
		if (!VF)
		{
			return FailWithSagaRollback(VfErrCode, VfErrMsg);
		}
		TArray<UPackage*> VfPackagesToSave;
		if (!bVfReused) VfPackagesToSave.AddUnique(VF->GetOutermost());

		UNiagaraSystem* VfNiagaraSys = nullptr;
		if (bAssembleNiagaraSystem)
		{
			TArray<TSharedPtr<FJsonValue>> VfUserParams;
			{
				TSharedRef<FJsonObject> P = MakeShared<FJsonObject>();
				P->SetStringField(TEXT("param_name"), TEXT("User.VelocityField"));
				P->SetStringField(TEXT("param_type"), TEXT("VectorField"));
				P->SetStringField(TEXT("default_asset_path"), VF->GetPathName());
				VfUserParams.Add(MakeShared<FJsonValueObject>(P));
			}
			{
				TSharedRef<FJsonObject> P = MakeShared<FJsonObject>();
				P->SetStringField(TEXT("param_name"), TEXT("User.FieldMinBoundsCm"));
				P->SetStringField(TEXT("param_type"), TEXT("vec3"));
				P->SetObjectField(TEXT("default_value"), MakeVec3FieldJson(IR.VectorFieldExt.BoundsMinUeCm));
				VfUserParams.Add(MakeShared<FJsonValueObject>(P));
			}
			{
				TSharedRef<FJsonObject> P = MakeShared<FJsonObject>();
				P->SetStringField(TEXT("param_name"), TEXT("User.FieldMaxBoundsCm"));
				P->SetStringField(TEXT("param_type"), TEXT("vec3"));
				P->SetObjectField(TEXT("default_value"), MakeVec3FieldJson(IR.VectorFieldExt.BoundsMaxUeCm));
				VfUserParams.Add(MakeShared<FJsonValueObject>(P));
			}

			FString NsErrCode, NsErrMsg;
			VfNiagaraSys = AssemblePlayableCarrierSystem(
				TargetFolder, IR.AssetName, EmitterName, VfUserParams,
				nullptr, nullptr, true, IR.VectorFieldExt.BoundsMinUeCm, IR.VectorFieldExt.BoundsMaxUeCm,
				bAllowReuse, Journal, VfPackagesToSave, NsErrCode, NsErrMsg);
			if (!VfNiagaraSys)
			{
				return FailWithSagaRollback(NsErrCode, NsErrMsg);
			}
		}

		bool bSavedOk = false;
		if (bSaveAssets && !VfPackagesToSave.IsEmpty())
		{
			bSavedOk = UEditorLoadingAndSavingUtils::SavePackages(VfPackagesToSave, false);
			if (!bSavedOk)
			{
				return FailWithSagaRollback(TEXT("SAVE_PACKAGES_FAILED"), TEXT("Failed to save UVectorFieldStatic package."));
			}
			for (FVFXSagaCreatedEntry& E : Journal.CreatedEntries) E.bSavedToDisk = true;
		}
		Journal.MarkStep(TEXT("committed"), TEXT("committed"));

		OutResult = MakeShared<FJsonObject>();
		OutResult->SetBoolField(TEXT("success"), true);
		OutResult->SetStringField(TEXT("schema"), IR.SourceSchema);
		OutResult->SetStringField(TEXT("manifest_path"), IR.ManifestPath);
		OutResult->SetStringField(TEXT("manifest_sha256"), IR.ManifestSha256);
		OutResult->SetStringField(TEXT("consumer_route"), TEXT("vector_field_ext/v1.0"));
		OutResult->SetStringField(TEXT("tx_id"), Journal.TxId);
		OutResult->SetStringField(TEXT("journal_path"), Journal.JournalPath);
		OutResult->SetStringField(TEXT("saga_status"), Journal.Status);
		OutResult->SetStringField(TEXT("asset_name"), IR.AssetName);
		OutResult->SetStringField(TEXT("vector_field_path"), VF->GetPathName());
		OutResult->SetBoolField(TEXT("reused"), bVfReused);
		if (VfRep.IsValid()) OutResult->SetObjectField(TEXT("vector_field_audit"), VfRep.ToSharedRef());
		if (VfNiagaraSys)
		{
			OutResult->SetStringField(TEXT("niagara_system_path"), VfNiagaraSys->GetPathName());
			OutResult->SetBoolField(TEXT("niagara_assembled"), true);
		}
		OutResult->SetBoolField(TEXT("saved"), bSavedOk);
		OutResult->SetStringField(TEXT("evidence_level"), bSavedOk ? TEXT("L4_UE_VECTOR_FIELD_SAVED") : TEXT("L3_UE_VECTOR_FIELD_IMPORTED"));

		const FString ConsumerReceiptPath = FPaths::GetPath(IR.ManifestPath) / FString::Printf(TEXT("%s_ue58_consumer_receipt.json"), *IR.AssetName);
		FString ReceiptText;
		const TSharedRef<TJsonWriter<>> RecWriter = TJsonWriterFactory<>::Create(&ReceiptText);
		FJsonSerializer::Serialize(OutResult.ToSharedRef(), RecWriter);
		RecWriter->Close();
		if (FFileHelper::SaveStringToFile(ReceiptText, *ConsumerReceiptPath))
		{
			OutResult->SetStringField(TEXT("consumer_receipt_path"), ConsumerReceiptPath);
		}
		return true;
	}

	// =========================================================================
	// Branch G: vdb_ext v1.0 — OpenVDB -> USparseVolumeTexture + Volume Material + MI
	// =========================================================================
	if (IR.VdbExt.bPresent)
	{
		FOpenVDBPreviewData VdbPreview;
		if (!LoadOpenVDBPreviewData(IR.VdbExt.VdbDiskPath, &VdbPreview) || VdbPreview.GridInfo.IsEmpty())
		{
			return FailWithSagaRollback(TEXT("VDB_INSPECTION_FAILED"),
				FString::Printf(TEXT("UE OpenVDB reader found no importable grids in '%s'."), *IR.VdbExt.VdbDiskPath));
		}

		TArray<UPackage*> VdbPackagesToSave;
		const FString SvtName = FString::Printf(TEXT("SVT_%s"), *IR.AssetName);
		const FString SvtPkgName = TargetFolder / SvtName;
		const FString SvtObjPath = SvtPkgName + TEXT(".") + SvtName;

		USparseVolumeTexture* SVT = nullptr;
		bool bSvtReused = false;
		if (bAllowReuse)
		{
			SVT = FindObject<USparseVolumeTexture>(nullptr, *SvtObjPath);
			if (!SVT && FPackageName::DoesPackageExist(SvtPkgName))
			{
				SVT = LoadObject<USparseVolumeTexture>(nullptr, *SvtObjPath);
			}
			if (SVT && SVT->GetNumFrames() > 0)
			{
				bSvtReused = true;
				Journal.ReusedAssets.Add(SVT->GetPathName());
			}
		}

		if (!SVT)
		{
			USparseVolumeTextureFactory* SvtFactory = NewObject<USparseVolumeTextureFactory>();
			UAssetImportTask* ImportTask = NewObject<UAssetImportTask>();
			ImportTask->Filename = IR.VdbExt.VdbDiskPath;
			ImportTask->DestinationPath = TargetFolder;
			ImportTask->DestinationName = SvtName;
			ImportTask->bReplaceExisting = bAllowReuse;
			ImportTask->bAutomated = true;
			ImportTask->bSave = false;
			ImportTask->bAsync = false;
			ImportTask->Factory = SvtFactory;
			FAssetToolsModule::GetModule().Get().ImportAssetTasks({ ImportTask });
			SVT = ImportTask->GetObjects().Num() == 1 ? Cast<USparseVolumeTexture>(ImportTask->GetObjects()[0]) : nullptr;
			if (!SVT)
			{
				return FailWithSagaRollback(TEXT("SVT_IMPORT_FAILED"), TEXT("USparseVolumeTextureFactory did not produce a valid SparseVolumeTexture asset."));
			}
			SVT->PostEditChange();
			SVT->GetOutermost()->MarkPackageDirty();
			Journal.TrackCreated(SVT, /*bIsSharedMaster=*/false);
			VdbPackagesToSave.AddUnique(SVT->GetOutermost());
		}

		bool bCreatedSvtMaster = false;
		FString SvtMatErrCode, SvtMatErrMsg;
		UMaterial* SvtMaster = EnsureCanonicalSvtVolumeMasterMaterial(
			MasterFolder, SVT, Journal, bCreatedSvtMaster, SvtMatErrCode, SvtMatErrMsg);
		if (!SvtMaster)
		{
			return FailWithSagaRollback(SvtMatErrCode, SvtMatErrMsg);
		}
		if (bCreatedSvtMaster)
		{
			VdbPackagesToSave.AddUnique(SvtMaster->GetOutermost());
		}

		const FString SvtMIName = FString::Printf(TEXT("MI_SVT_%s"), *IR.AssetName);
		const FString SvtMIPkgName = TargetFolder / SvtMIName;
		const FString SvtMIObjPath = SvtMIPkgName + TEXT(".") + SvtMIName;
		UMaterialInstanceConstant* SvtMI = FindObject<UMaterialInstanceConstant>(nullptr, *SvtMIObjPath);
		if (!SvtMI && FPackageName::DoesPackageExist(SvtMIPkgName))
		{
			SvtMI = LoadObject<UMaterialInstanceConstant>(nullptr, *SvtMIObjPath);
		}
		const bool bCreatedSvtMI = (SvtMI == nullptr);
		if (!SvtMI)
		{
			UPackage* MIPkg = CreatePackage(*SvtMIPkgName);
			if (!MIPkg)
			{
				return FailWithSagaRollback(TEXT("SVT_MI_PACKAGE_FAILED"), FString::Printf(TEXT("Could not create package %s."), *SvtMIPkgName));
			}
			MIPkg->MarkAsFullyLoaded();
			SvtMI = NewObject<UMaterialInstanceConstant>(MIPkg, *SvtMIName, RF_Public | RF_Standalone | RF_Transactional);
			if (!SvtMI)
			{
				return FailWithSagaRollback(TEXT("SVT_MI_CREATE_FAILED"), TEXT("Could not create SVT UMaterialInstanceConstant."));
			}
			FAssetRegistryModule::AssetCreated(SvtMI);
			Journal.TrackCreated(SvtMI, /*bIsSharedMaster=*/false);
		}
		else
		{
			Journal.ReusedAssets.Add(SvtMI->GetPathName());
		}

		// Rule 10 & Rule 11 compliant per-asset MI wiring
		SvtMI->Modify();
		UMaterialEditingLibrary::SetMaterialInstanceParent(SvtMI, SvtMaster);
		UMaterialEditingLibrary::SetMaterialInstanceSparseVolumeTextureParameterValue(SvtMI, TEXT("SparseVolumeTexture"), SVT);
		UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(SvtMI, TEXT("DensityScale"), IR.VdbExt.DensityScale);
		UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(SvtMI, TEXT("EmissiveIntensity"), IR.VdbExt.EmissiveIntensity);
		UMaterialEditingLibrary::SetMaterialInstanceVectorParameterValue(SvtMI, TEXT("EmissiveTint"), IR.VdbExt.EmissiveTint);
		UMaterialEditingLibrary::UpdateMaterialInstance(SvtMI);
		SvtMI->PostEditChange();
		SvtMI->GetOutermost()->MarkPackageDirty();
		VdbPackagesToSave.AddUnique(SvtMI->GetOutermost());

		bool bSavedOk = false;
		if (bSaveAssets && !VdbPackagesToSave.IsEmpty())
		{
			bSavedOk = UEditorLoadingAndSavingUtils::SavePackages(VdbPackagesToSave, false);
			if (!bSavedOk)
			{
				return FailWithSagaRollback(TEXT("SAVE_PACKAGES_FAILED"), TEXT("Failed to save SparseVolumeTexture and Volume Material packages."));
			}
			for (FVFXSagaCreatedEntry& E : Journal.CreatedEntries) E.bSavedToDisk = true;
		}
		Journal.MarkStep(TEXT("committed"), TEXT("committed"));

		OutResult = MakeShared<FJsonObject>();
		OutResult->SetBoolField(TEXT("success"), true);
		OutResult->SetStringField(TEXT("schema"), IR.SourceSchema);
		OutResult->SetStringField(TEXT("manifest_path"), IR.ManifestPath);
		OutResult->SetStringField(TEXT("manifest_sha256"), IR.ManifestSha256);
		OutResult->SetStringField(TEXT("consumer_route"), TEXT("vdb_ext/v1.0"));
		OutResult->SetStringField(TEXT("tx_id"), Journal.TxId);
		OutResult->SetStringField(TEXT("journal_path"), Journal.JournalPath);
		OutResult->SetStringField(TEXT("saga_status"), Journal.Status);
		OutResult->SetStringField(TEXT("asset_name"), IR.AssetName);
		OutResult->SetStringField(TEXT("svt_asset_path"), SVT->GetPathName());
		OutResult->SetStringField(TEXT("master_material_path"), SvtMaster->GetPathName());
		OutResult->SetStringField(TEXT("material_instance_path"), SvtMI->GetPathName());
		OutResult->SetNumberField(TEXT("frame_count"), SVT->GetNumFrames());
		OutResult->SetStringField(TEXT("volume_resolution"), SVT->GetVolumeResolution().ToString());
		OutResult->SetBoolField(TEXT("reused"), bSvtReused);
		OutResult->SetBoolField(TEXT("saved"), bSavedOk);
		OutResult->SetStringField(TEXT("evidence_level"), bSavedOk ? TEXT("L4_UE_SVT_VOLUME_SAVED") : TEXT("L3_UE_SVT_VOLUME_IMPORTED"));

		const FString ConsumerReceiptPath = FPaths::GetPath(IR.ManifestPath) / FString::Printf(TEXT("%s_ue58_consumer_receipt.json"), *IR.AssetName);
		FString ReceiptText;
		const TSharedRef<TJsonWriter<>> RecWriter = TJsonWriterFactory<>::Create(&ReceiptText);
		FJsonSerializer::Serialize(OutResult.ToSharedRef(), RecWriter);
		RecWriter->Close();
		if (FFileHelper::SaveStringToFile(ReceiptText, *ConsumerReceiptPath))
		{
			OutResult->SetStringField(TEXT("consumer_receipt_path"), ConsumerReceiptPath);
		}
		return true;
	}

	// 2. Import all active texture artifacts via shared VFXForgeTextureArtifactConsumer
	TMap<FString, UTexture2D*> ImportedByRole;
	TSharedRef<FJsonObject> ImportedTexturesJson = MakeShared<FJsonObject>();
	TArray<UPackage*> PackagesToSave;

	for (const FVFXCanonicalPassIR& Spec : IR.ActivePasses)
	{
		bool bReused = false;
		FString ErrCode, ErrMsg;
		UTexture2D* Tex = FVFXForgeTextureArtifactConsumer::ImportOrReusePassTexture(
			Spec, TargetFolder, IR.AssetName, bAllowReuse, Journal, bReused, ErrCode, ErrMsg);
		if (!Tex)
		{
			return FailWithSagaRollback(ErrCode, ErrMsg);
		}
		ImportedByRole.Add(Spec.RoleKey, Tex);
		if (!bReused)
		{
			PackagesToSave.AddUnique(Tex->GetOutermost());
		}

		TSharedRef<FJsonObject> TexInfo = MakeShared<FJsonObject>();
		TexInfo->SetStringField(TEXT("asset_path"), Tex->GetPathName());
		TexInfo->SetStringField(TEXT("pass_name"), Spec.PassName);
		TexInfo->SetStringField(TEXT("compression_settings"), FVFXForgeManifestIR::DescribeCompression(Tex->CompressionSettings));
		TexInfo->SetBoolField(TEXT("srgb"), Tex->SRGB != 0);
		TexInfo->SetBoolField(TEXT("seamless_wrap"), Tex->AddressX == TA_Wrap && Tex->AddressY == TA_Wrap);
		TexInfo->SetBoolField(TEXT("flip_green_channel"), Tex->bFlipGreenChannel != 0);
		TexInfo->SetStringField(TEXT("sha256"), Spec.ComputedSha256);
		TexInfo->SetBoolField(TEXT("reused"), bReused);
		ImportedTexturesJson->SetObjectField(Spec.RoleKey, TexInfo);
	}

	Journal.MarkStep(TEXT("textures_imported"), TEXT("textures_imported"));

	// =========================================================================
	// TYPED MANIFEST CONSUMER REGISTRY DISPATCH (Gate C):
	//   Branch A: texture_ext v1.0 (IlluGen / Substance procedural texture pack)
	//   Branch B: flipbook_ext v1.0 (v1.5 legacy & v1.6 flipbooks -> _V2 + Niagara)
	// =========================================================================
	if (IR.TextureExt.bPresent && !IR.FlipbookExt.bPresent)
	{
		// Track D1: Adaptive Precision-Budget Format Optimization on Flowmaps (Linear-compatible TC_BC7 vs TC_HDR)
		TSharedPtr<FJsonObject> AdaptiveOptJson;
		FString RHIName, AdapterName;
		if (IR.TextureExt.PrecisionPolicy.Equals(TEXT("adaptive"), ESearchCase::IgnoreCase)
			&& FVFXForgeRenderVerifier::IsLiveHardwareRHIAvailable(RHIName, AdapterName))
		{
			if (UTexture2D* FlowTex = ImportedByRole.FindRef(TEXT("flowmap")))
			{
				FString FlowDiskPath;
				for (const FVFXCanonicalPassIR& P : IR.ActivePasses)
				{
					if (P.RoleKey == TEXT("flowmap")) { FlowDiskPath = P.DiskPath; break; }
				}
				if (!FlowDiskPath.IsEmpty())
				{
					FVFXAdaptiveFormatOptions Opts;
					Opts.CandidateFormats = { TEXT("TC_BC7"), TEXT("TC_HDR") };
					Opts.MaxDistortionStrength = IR.TextureExt.MaxDistortionStrength;
					Opts.bApplySelectedFormat = true;
					FVFXForgeTextureFidelityVerifier::EvaluateAdaptiveFormatCandidates(FlowTex, FlowDiskPath, Opts, AdaptiveOptJson);
					if (AdaptiveOptJson.IsValid() && AdaptiveOptJson->GetBoolField(TEXT("success")))
					{
						FlowTex->GetOutermost()->MarkPackageDirty();
						PackagesToSave.AddUnique(FlowTex->GetOutermost());
						if (ImportedTexturesJson->HasTypedField<EJson::Object>(TEXT("flowmap")))
						{
							const TSharedPtr<FJsonObject> FlowInfo = ImportedTexturesJson->GetObjectField(TEXT("flowmap"));
							FlowInfo->SetStringField(TEXT("compression_settings"), FVFXForgeManifestIR::DescribeCompression(FlowTex->CompressionSettings));
							FlowInfo->SetStringField(TEXT("actual_platform_format"), AdaptiveOptJson->GetStringField(TEXT("selected_platform_format")));
						}
					}
				}
			}
		}

		UMaterial* MasterMat = nullptr;
		UMaterialInstanceConstant* MI = nullptr;
		bool bCreatedMaster = false, bCreatedMI = false;
		FString ErrCode, ErrMsg;
		if (!FVFXForgeTextureMaterialCompiler::CompileTextureArtifact(
			IR, ImportedByRole, TargetFolder, MasterFolder, Journal, PackagesToSave,
			MasterMat, MI, bCreatedMaster, bCreatedMI, ErrCode, ErrMsg))
		{
			return FailWithSagaRollback(ErrCode, ErrMsg);
		}

		Journal.MarkStep(TEXT("materials_ready"), TEXT("materials_ready"));

		// Optional combined geometry_ext + texture_ext (e.g. Blender multi-UV carrier FBX + Cycles-baked maps or IlluGen ribbon mesh + texture pack)
		TSharedRef<FJsonObject> ImportedGeoTexMeshesJson = MakeShared<FJsonObject>();
		UNiagaraSystem* GeoTexNiagaraSys = nullptr;
		if (IR.GeometryExt.bPresent)
		{
			UStaticMesh* PrimaryStaticMesh = nullptr;
			for (const FVFXGeometryMeshIR& MeshSpec : IR.GeometryExt.Meshes)
			{
				bool bMeshReused = false;
				TSharedPtr<FJsonObject> IntegrityRep;
				FString MeshErrCode, MeshErrMsg;
				if (MeshSpec.Role.Equals(TEXT("skeletal_debris_mesh"), ESearchCase::IgnoreCase))
				{
					USkeleton* Skel = nullptr;
					UAnimSequence* AnimSeq = nullptr;
					USkeletalMesh* SkelMesh = FVFXForgeGeometryArtifactConsumer::ImportOrReuseSkeletalMesh(
						MeshSpec, TargetFolder, IR.AssetName, bAllowReuse, Journal, PackagesToSave,
						Skel, AnimSeq, bMeshReused, IntegrityRep, MeshErrCode, MeshErrMsg);
					if (!SkelMesh)
					{
						return FailWithSagaRollback(MeshErrCode, MeshErrMsg);
					}
					TSharedRef<FJsonObject> MInfo = MakeShared<FJsonObject>();
					MInfo->SetStringField(TEXT("asset_path"), SkelMesh->GetPathName());
					MInfo->SetStringField(TEXT("role"), MeshSpec.Role);
					MInfo->SetStringField(TEXT("sha256"), MeshSpec.ComputedSha256);
					MInfo->SetBoolField(TEXT("reused"), bMeshReused);
					ImportedGeoTexMeshesJson->SetObjectField(MeshSpec.Id, MInfo);
				}
				else
				{
					UStaticMesh* Mesh = FVFXForgeGeometryArtifactConsumer::ImportOrReuseStaticMesh(
						MeshSpec, TargetFolder, IR.AssetName, bAllowReuse, Journal, bMeshReused, IntegrityRep, MeshErrCode, MeshErrMsg);
					if (!Mesh)
					{
						return FailWithSagaRollback(MeshErrCode, MeshErrMsg);
					}
					if (!PrimaryStaticMesh) PrimaryStaticMesh = Mesh;
					if (!bMeshReused) PackagesToSave.AddUnique(Mesh->GetOutermost());
					TSharedRef<FJsonObject> MInfo = MakeShared<FJsonObject>();
					MInfo->SetStringField(TEXT("asset_path"), Mesh->GetPathName());
					MInfo->SetStringField(TEXT("role"), MeshSpec.Role);
					MInfo->SetStringField(TEXT("sha256"), MeshSpec.ComputedSha256);
					MInfo->SetBoolField(TEXT("reused"), bMeshReused);
					ImportedGeoTexMeshesJson->SetObjectField(MeshSpec.Id, MInfo);
				}
			}

			if (bAssembleNiagaraSystem && PrimaryStaticMesh)
			{
				FString NsErrCode, NsErrMsg;
				GeoTexNiagaraSys = AssemblePlayableCarrierSystem(
					TargetFolder, IR.AssetName, EmitterName, {},
					PrimaryStaticMesh, MI, false, FVector::ZeroVector, FVector::ZeroVector,
					bAllowReuse, Journal, PackagesToSave, NsErrCode, NsErrMsg);
				if (!GeoTexNiagaraSys)
				{
					return FailWithSagaRollback(NsErrCode, NsErrMsg);
				}
			}
		}

		bool bSavedOk = false;
		if (bSaveAssets && !PackagesToSave.IsEmpty())
		{
			bSavedOk = UEditorLoadingAndSavingUtils::SavePackages(PackagesToSave, false);
			if (!bSavedOk)
			{
				return FailWithSagaRollback(TEXT("SAVE_PACKAGES_FAILED"), TEXT("Failed to save texture_ext packages to disk."));
			}
			for (FVFXSagaCreatedEntry& E : Journal.CreatedEntries) E.bSavedToDisk = true;
		}
		Journal.MarkStep(TEXT("committed"), TEXT("committed"));

		OutResult = MakeShared<FJsonObject>();
		OutResult->SetBoolField(TEXT("success"), true);
		OutResult->SetStringField(TEXT("schema"), IR.SourceSchema);
		OutResult->SetStringField(TEXT("manifest_path"), IR.ManifestPath);
		OutResult->SetStringField(TEXT("manifest_sha256"), IR.ManifestSha256);
		OutResult->SetStringField(TEXT("consumer_route"), IR.GeometryExt.bPresent ? TEXT("geometry_ext+texture_ext/v1.0") : TEXT("texture_ext/v1.0"));
		OutResult->SetStringField(TEXT("material_recipe"), IR.TextureExt.MaterialRecipe);
		OutResult->SetStringField(TEXT("tx_id"), Journal.TxId);
		OutResult->SetStringField(TEXT("journal_path"), Journal.JournalPath);
		OutResult->SetStringField(TEXT("saga_status"), Journal.Status);
		OutResult->SetStringField(TEXT("asset_name"), IR.AssetName);
		OutResult->SetStringField(TEXT("master_material_path"), MasterMat->GetPathName());
		OutResult->SetStringField(TEXT("material_instance_path"), MI->GetPathName());
		OutResult->SetBoolField(TEXT("has_pixel_animation"), MasterMat->bHasPixelAnimation != 0);
		OutResult->SetObjectField(TEXT("imported_textures"), ImportedTexturesJson);
		if (IR.GeometryExt.bPresent)
		{
			OutResult->SetObjectField(TEXT("imported_meshes"), ImportedGeoTexMeshesJson);
		}
		if (GeoTexNiagaraSys)
		{
			OutResult->SetStringField(TEXT("niagara_system_path"), GeoTexNiagaraSys->GetPathName());
			OutResult->SetBoolField(TEXT("niagara_assembled"), true);
		}
		if (AdaptiveOptJson.IsValid())
		{
			OutResult->SetObjectField(TEXT("adaptive_format_optimization"), AdaptiveOptJson.ToSharedRef());
		}
		OutResult->SetArrayField(TEXT("skipped_passes"), Journal.SkippedPasses);
		TArray<TSharedPtr<FJsonValue>> IgnoredExtJson;
		for (const FString& Ext : IR.IgnoredOptionalExtensions) IgnoredExtJson.Add(MakeShared<FJsonValueString>(Ext));
		OutResult->SetArrayField(TEXT("ignored_optional_extensions"), IgnoredExtJson);
		OutResult->SetBoolField(TEXT("saved"), bSavedOk);
		OutResult->SetStringField(TEXT("evidence_level"), bSavedOk ? TEXT("L4_UE_TEXTURE_EXT_SAVED") : TEXT("L3_UE_IMPORT_SHADER"));
		OutResult->SetBoolField(TEXT("master_material_created"), bCreatedMaster);
		OutResult->SetBoolField(TEXT("material_instance_created"), bCreatedMI);

		// Immutability Contract: Write separate consumer receipt next to manifest (NEVER touch producer manifest!)
		const FString ConsumerReceiptPath = FPaths::GetPath(IR.ManifestPath) / FString::Printf(TEXT("%s_ue58_consumer_receipt.json"), *IR.AssetName);
		FString ReceiptText;
		const TSharedRef<TJsonWriter<>> RecWriter = TJsonWriterFactory<>::Create(&ReceiptText);
		FJsonSerializer::Serialize(OutResult.ToSharedRef(), RecWriter);
		RecWriter->Close();
		if (FFileHelper::SaveStringToFile(ReceiptText, *ConsumerReceiptPath))
		{
			OutResult->SetStringField(TEXT("consumer_receipt_path"), ConsumerReceiptPath);
		}
		return true;
	}

	// ---- Branch B: flipbook_ext v1.0 (Explicit-UV _V2 Master Materials + Niagara SubUV) ----
	const FVFXFlipbookExtIR& Fb = IR.FlipbookExt;
	UTexture2D* BeautyTex = ImportedByRole.FindRef(TEXT("beauty"));
	if (!BeautyTex)
	{
		for (const TPair<FString, UTexture2D*>& Pair : ImportedByRole) { BeautyTex = Pair.Value; break; }
	}
	UTexture2D* SixPointTlrTex = ImportedByRole.FindRef(TEXT("six_point_tlr"));
	UTexture2D* SixPointBbfTex = ImportedByRole.FindRef(TEXT("six_point_bbf"));
	UTexture2D* MotionVecTex = ImportedByRole.FindRef(TEXT("motion_vectors"));
	UTexture2D* CutoutMaskTex = ImportedByRole.FindRef(TEXT("cutout_mask"));

	// Ensure shared neutral 4x4 MotionVector fallback texture exists so MotionVectorsTexture is never null (e.g. G04)
	bool bCreatedNeutralMV = false;
	FString NmvErrCode, NmvErrMsg;
	UTexture2D* NeutralMVTex = FVFXForgeTextureArtifactConsumer::EnsureNeutralMotionVectorTexture(
		MasterFolder, Journal, bCreatedNeutralMV, NmvErrCode, NmvErrMsg);
	if (!NeutralMVTex)
	{
		return FailWithSagaRollback(NmvErrCode, NmvErrMsg);
	}
	if (bCreatedNeutralMV)
	{
		PackagesToSave.AddUnique(NeutralMVTex->GetOutermost());
	}

	bool bCreatedMaster = false;
	FString MatErrCode, MatErrMsg;
	UTexture2D* DefaultLinear = SixPointTlrTex ? SixPointTlrTex : (MotionVecTex ? MotionVecTex : NeutralMVTex);
	UMaterial* MasterMaterial = EnsureCanonicalMasterMaterialV2(
		Fb.MaterialFamily,
		MasterFolder,
		BeautyTex,
		DefaultLinear,
		NeutralMVTex,
		Journal,
		bCreatedMaster,
		MatErrCode,
		MatErrMsg);
	if (!MasterMaterial)
	{
		return FailWithSagaRollback(MatErrCode, MatErrMsg);
	}
	if (bCreatedMaster)
	{
		PackagesToSave.AddUnique(MasterMaterial->GetOutermost());
	}

	const FString MIName = FString::Printf(TEXT("MI_%s"), *IR.AssetName);
	const FString MIPackageName = TargetFolder / MIName;
	const FString MIObjectPath = MIPackageName + TEXT(".") + MIName;

	UMaterialInstanceConstant* MI = FindObject<UMaterialInstanceConstant>(nullptr, *MIObjectPath);
	if (!MI && FPackageName::DoesPackageExist(MIPackageName))
	{
		MI = LoadObject<UMaterialInstanceConstant>(nullptr, *MIObjectPath);
	}
	const bool bMICreatedNew = (MI == nullptr);
	if (!MI)
	{
		UPackage* MIPkg = CreatePackage(*MIPackageName);
		if (!MIPkg)
		{
			return FailWithSagaRollback(TEXT("MI_PACKAGE_FAILED"), FString::Printf(TEXT("Could not create package %s."), *MIPackageName));
		}
		MIPkg->MarkAsFullyLoaded();
		MI = NewObject<UMaterialInstanceConstant>(MIPkg, *MIName, RF_Public | RF_Standalone | RF_Transactional);
		if (!MI)
		{
			return FailWithSagaRollback(TEXT("MI_CREATE_FAILED"), TEXT("Could not create UMaterialInstanceConstant."));
		}
		FAssetRegistryModule::AssetCreated(MI);
		Journal.TrackCreated(MI, /*bIsSharedMaster=*/false);
	}
	else
	{
		Journal.ReusedAssets.Add(MI->GetPathName());
	}

	// Rule 11 compliant MI wiring (explicit-UV _V2 parameters)
	MI->Modify();
	UMaterialEditingLibrary::SetMaterialInstanceParent(MI, MasterMaterial);
	if (BeautyTex && HasTextureParamOnParent(MI, TEXT("BeautyTexture")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceTextureParameterValue(MI, TEXT("BeautyTexture"), BeautyTex);
	}
	if (HasTextureParamOnParent(MI, TEXT("MotionVectorsTexture")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceTextureParameterValue(MI, TEXT("MotionVectorsTexture"), MotionVecTex ? MotionVecTex : NeutralMVTex);
	}
	if (SixPointTlrTex && HasTextureParamOnParent(MI, TEXT("SixPointTLR")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceTextureParameterValue(MI, TEXT("SixPointTLR"), SixPointTlrTex);
	}
	if (SixPointBbfTex && HasTextureParamOnParent(MI, TEXT("SixPointBBF")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceTextureParameterValue(MI, TEXT("SixPointBBF"), SixPointBbfTex);
	}
	const float InsetU = Fb.MipSafeUVInsetUV.X;
	const float InsetV = Fb.MipSafeUVInsetUV.Y;
	const float InsetAspectV = (InsetU > 1e-6f) ? (InsetV / InsetU) : 1.0f;
	if (HasScalarParamOnParent(MI, TEXT("MipSafeUVInset")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(MI, TEXT("MipSafeUVInset"), InsetU);
	}
	if (HasScalarParamOnParent(MI, TEXT("MipSafeUVInsetAspectV")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(MI, TEXT("MipSafeUVInsetAspectV"), InsetAspectV);
	}
	if (HasScalarParamOnParent(MI, TEXT("SubUV_Cols")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(MI, TEXT("SubUV_Cols"), static_cast<float>(Fb.Cols));
	}
	if (HasScalarParamOnParent(MI, TEXT("SubUV_Rows")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(MI, TEXT("SubUV_Rows"), static_cast<float>(Fb.Rows));
	}
	if (HasScalarParamOnParent(MI, TEXT("ValidFrames")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(MI, TEXT("ValidFrames"), static_cast<float>(Fb.ValidFrames));
	}
	if (HasScalarParamOnParent(MI, TEXT("LoopPlayback")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(MI, TEXT("LoopPlayback"), Fb.bLoopPlayback ? 1.0f : 0.0f);
	}
	if (HasScalarParamOnParent(MI, TEXT("MotionVectorScale")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(MI, TEXT("MotionVectorScale"), MotionVecTex ? Fb.MotionVectorScale : 0.0f);
	}
	if (HasScalarParamOnParent(MI, TEXT("MotionVectorYSign")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(MI, TEXT("MotionVectorYSign"), Fb.MotionVectorYSign);
	}
	if (HasScalarParamOnParent(MI, TEXT("AlphaWeighted")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(MI, TEXT("AlphaWeighted"), Fb.bSixPointAlphaWeighted ? 1.0f : 0.0f);
	}
	if (HasScalarParamOnParent(MI, TEXT("UseSixPointRelight")))
	{
		const bool bEnableSixPt = (SixPointTlrTex != nullptr && SixPointBbfTex != nullptr);
		UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(MI, TEXT("UseSixPointRelight"), bEnableSixPt ? 1.0f : 0.0f);
	}
	UMaterialEditingLibrary::UpdateMaterialInstance(MI);
	MI->PostEditChange();
	MI->GetOutermost()->MarkPackageDirty();
	PackagesToSave.AddUnique(MI->GetOutermost());

	Journal.MarkStep(TEXT("materials_ready"), TEXT("materials_ready"));

	// 5. Resolve or create UNiagaraSystem
	UNiagaraSystem* NiagaraSystem = nullptr;
	bool bNSCreatedNew = false;
	if (!ExistingNiagaraPath.IsEmpty())
	{
		NiagaraSystem = LoadObject<UNiagaraSystem>(nullptr, *ExistingNiagaraPath);
		if (!NiagaraSystem)
		{
			return FailWithSagaRollback(TEXT("NIAGARA_SYSTEM_NOT_FOUND"), FString::Printf(TEXT("Could not load UNiagaraSystem at %s."), *ExistingNiagaraPath));
		}
		Journal.ReusedAssets.Add(NiagaraSystem->GetPathName());
	}
	else
	{
		const FString NSName = FString::Printf(TEXT("NS_%s"), *IR.AssetName);
		const FString NSPackageName = TargetFolder / NSName;
		const FString NSObjectPath = NSPackageName + TEXT(".") + NSName;
		NiagaraSystem = FindObject<UNiagaraSystem>(nullptr, *NSObjectPath);
		if (!NiagaraSystem && FPackageName::DoesPackageExist(NSPackageName))
		{
			NiagaraSystem = LoadObject<UNiagaraSystem>(nullptr, *NSObjectPath);
		}
		if (!NiagaraSystem)
		{
			UPackage* NSPkg = CreatePackage(*NSPackageName);
			if (!NSPkg)
			{
				return FailWithSagaRollback(TEXT("NIAGARA_PACKAGE_FAILED"), FString::Printf(TEXT("Could not create Niagara package %s."), *NSPackageName));
			}
			NSPkg->MarkAsFullyLoaded();
			NiagaraSystem = NewObject<UNiagaraSystem>(NSPkg, *NSName, RF_Public | RF_Standalone | RF_Transactional);
			if (!NiagaraSystem)
			{
				return FailWithSagaRollback(TEXT("NIAGARA_CREATE_FAILED"), TEXT("Could not allocate UNiagaraSystem."));
			}
			UNiagaraSystemFactoryNew::InitializeSystem(NiagaraSystem, /*bCreateDefaultNodes=*/true);

			UNiagaraEmitter* SrcEmitter = NewObject<UNiagaraEmitter>(
				GetTransientPackage(),
				*FString::Printf(TEXT("NE_ManifestSrc_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)),
				RF_Transactional);
			UNiagaraEmitterFactoryNew::InitializeEmitter(SrcEmitter, /*bAddDefaultModulesAndRenderers=*/true);

			const FGuid HandleId = FNiagaraEditorUtilities::AddEmitterToSystem(
				*NiagaraSystem, *SrcEmitter, SrcEmitter->GetExposedVersion().VersionGuid, /*bCreateCopy=*/true);
			if (FNiagaraEmitterHandle* Handle = NiagaraSystem->GetEmitterHandles().FindByPredicate(
				[&HandleId](const FNiagaraEmitterHandle& Candidate) { return Candidate.GetId() == HandleId; }))
			{
				Handle->SetName(FName(*EmitterName), *NiagaraSystem);
			}

			NiagaraSystem->RequestCompile(false, nullptr, nullptr);
			NiagaraSystem->WaitForCompilationComplete(false, false);
			FAssetRegistryModule::AssetCreated(NiagaraSystem);
			NSPkg->MarkPackageDirty();
			Journal.TrackCreated(NiagaraSystem, /*bIsSharedMaster=*/false);
			bNSCreatedNew = true;
		}
		else
		{
			Journal.ReusedAssets.Add(NiagaraSystem->GetPathName());
		}
	}

	if (NiagaraSystem->GetEmitterHandles().Num() > 0)
	{
		const bool bHasNamed = NiagaraSystem->GetEmitterHandles().ContainsByPredicate(
			[&EmitterName](const FNiagaraEmitterHandle& H) { return H.GetName().ToString().Equals(EmitterName, ESearchCase::IgnoreCase); });
		if (!bHasNamed)
		{
			EmitterName = NiagaraSystem->GetEmitterHandles()[0].GetName().ToString();
		}
	}
	else
	{
		return FailWithSagaRollback(TEXT("NO_EMITTER_HANDLES"), TEXT("Target UNiagaraSystem has zero emitter handles."));
	}

	// 6. Niagara Batch Phase 1: structure_and_switches + resolve SubUVAnimation active pins
	TSharedPtr<FJsonObject> Res1;
	{
		TArray<TSharedPtr<FJsonValue>> Phase1Ops;
		{
			TSharedRef<FJsonObject> OpLocal = MakeShared<FJsonObject>();
			OpLocal->SetStringField(TEXT("op"), TEXT("set_emitter_local_space"));
			OpLocal->SetStringField(TEXT("emitter_name"), EmitterName);
			OpLocal->SetBoolField(TEXT("local_space"), false);
			Phase1Ops.Add(MakeShared<FJsonValueObject>(OpLocal));

			int32 ExistingSubUVIdx = INDEX_NONE;
			FString ExistingSubUVScriptPath;
			FString ExistingSubUVName;
			if (!FindSubUVAnimationModule(NiagaraSystem, EmitterName, ExistingSubUVIdx, ExistingSubUVScriptPath, ExistingSubUVName))
			{
				TSharedRef<FJsonObject> OpSubUV = MakeShared<FJsonObject>();
				OpSubUV->SetStringField(TEXT("op"), TEXT("add_module"));
				OpSubUV->SetStringField(TEXT("emitter_name"), EmitterName);
				OpSubUV->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
				OpSubUV->SetStringField(TEXT("module_script_path"), SubUVAnimationModulePath);
				OpSubUV->SetNumberField(TEXT("target_index"), 0);
				Phase1Ops.Add(MakeShared<FJsonValueObject>(OpSubUV));
			}
			else
			{
				TSharedRef<FJsonObject> OpEnableSubUV = MakeShared<FJsonObject>();
				OpEnableSubUV->SetStringField(TEXT("op"), TEXT("set_module_enabled"));
				OpEnableSubUV->SetStringField(TEXT("emitter_name"), EmitterName);
				OpEnableSubUV->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
				OpEnableSubUV->SetNumberField(TEXT("module_index"), ExistingSubUVIdx);
				OpEnableSubUV->SetStringField(TEXT("expected_module_script_path"), ExistingSubUVScriptPath);
				OpEnableSubUV->SetStringField(TEXT("module_name"), ExistingSubUVName);
				OpEnableSubUV->SetBoolField(TEXT("enabled"), true);
				Phase1Ops.Add(MakeShared<FJsonValueObject>(OpEnableSubUV));
			}
		}

		TSharedRef<FJsonObject> Req1 = MakeShared<FJsonObject>();
		Req1->SetStringField(TEXT("asset_path"), NiagaraSystem->GetPathName());
		Req1->SetStringField(TEXT("phase"), TEXT("structure_and_switches"));
		Req1->SetArrayField(TEXT("operations"), Phase1Ops);
		Req1->SetBoolField(TEXT("include_resolved_inputs"), true);
		Req1->SetBoolField(TEXT("save_asset"), false);

		if (!FVFXForgeNiagaraBatchOperations::ApplyBatch(Req1, Res1))
		{
			const FString ErrCode = Res1.IsValid() ? Res1->GetStringField(TEXT("error_code")) : TEXT("NIAGARA_PHASE1_FAILED");
			const FString ErrMsg = Res1.IsValid() ? Res1->GetStringField(TEXT("error_message")) : TEXT("Niagara Phase 1 batch failed.");
			return FailWithSagaRollback(ErrCode, ErrMsg);
		}
	}

	Journal.MarkStep(TEXT("niagara_phase1_done"), TEXT("niagara_phase1_done"));

	// 7. Niagara Batch Phase 2: parameters_and_renderers (locks SubUVAnimation range + SpriteRenderer + Cutout)
	FString WiredCutoutPath;
	FString WiredBoundingMode = Fb.RecommendedBoundingMode;
	bool bSubUVInputsLocked = false;
	{
		TArray<TSharedPtr<FJsonValue>> Phase2Ops;

		auto AddRendererProp = [&](const TCHAR* PropName, const TSharedRef<FJsonValue>& Val)
		{
			TSharedRef<FJsonObject> Op = MakeShared<FJsonObject>();
			Op->SetStringField(TEXT("op"), TEXT("set_renderer_property"));
			Op->SetStringField(TEXT("emitter_name"), EmitterName);
			Op->SetNumberField(TEXT("renderer_index"), RendererIndex);
			Op->SetStringField(TEXT("property_name"), PropName);
			Op->SetField(TEXT("value"), Val);
			Phase2Ops.Add(MakeShared<FJsonValueObject>(Op));
		};

		// Lock active SubUVAnimation inputs discovered in Phase 1 resolved_touched_modules (zero blind pin guessing!)
		TMap<FString, FString> SubUVActivePins;
		CollectResolvedModuleInputNames(Res1, TEXT("SubUVAnimation"), SubUVActivePins);
		for (const TPair<FString, FString>& Pin : SubUVActivePins)
		{
			const FString& PinName = Pin.Key;
			const FString& PinType = Pin.Value;
			if (!PinType.Equals(TEXT("float"), ESearchCase::IgnoreCase) && !PinType.Equals(TEXT("int"), ESearchCase::IgnoreCase))
			{
				continue;
			}
			const bool bIsFloat = PinType.Equals(TEXT("float"), ESearchCase::IgnoreCase);
			if (PinName.Contains(TEXT("StartFrame"), ESearchCase::IgnoreCase))
			{
				TSharedRef<FJsonObject> Op = MakeShared<FJsonObject>();
				Op->SetStringField(TEXT("op"), TEXT("set_module_input"));
				Op->SetStringField(TEXT("emitter_name"), EmitterName);
				Op->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
				Op->SetStringField(TEXT("module_name"), TEXT("SubUVAnimation"));
				Op->SetStringField(TEXT("input_name"), PinName);
				Op->SetStringField(TEXT("input_type"), bIsFloat ? TEXT("float") : TEXT("int"));
				Op->SetNumberField(TEXT("value"), 0.0);
				Phase2Ops.Add(MakeShared<FJsonValueObject>(Op));
				bSubUVInputsLocked = true;
			}
			else if (PinName.Contains(TEXT("EndFrame"), ESearchCase::IgnoreCase))
			{
				TSharedRef<FJsonObject> Op = MakeShared<FJsonObject>();
				Op->SetStringField(TEXT("op"), TEXT("set_module_input"));
				Op->SetStringField(TEXT("emitter_name"), EmitterName);
				Op->SetStringField(TEXT("stage"), TEXT("ParticleUpdate"));
				Op->SetStringField(TEXT("module_name"), TEXT("SubUVAnimation"));
				Op->SetStringField(TEXT("input_name"), PinName);
				Op->SetStringField(TEXT("input_type"), bIsFloat ? TEXT("float") : TEXT("int"));
				Op->SetNumberField(TEXT("value"), static_cast<double>(FMath::Max(0, Fb.ValidFrames - 1)));
				Phase2Ops.Add(MakeShared<FJsonValueObject>(Op));
				bSubUVInputsLocked = true;
			}
		}

		// Material
		AddRendererProp(TEXT("Material"), MakeShared<FJsonValueString>(MI->GetPathName()));

		// SubImageSize {x: cols, y: rows} (required for per-cell CutoutGeometry + ParticleSubUVProperties)
		TSharedRef<FJsonObject> SubImgObj = MakeShared<FJsonObject>();
		SubImgObj->SetNumberField(TEXT("x"), static_cast<double>(Fb.Cols));
		SubImgObj->SetNumberField(TEXT("y"), static_cast<double>(Fb.Rows));
		AddRendererProp(TEXT("SubImageSize"), MakeShared<FJsonValueObject>(SubImgObj));

		// bSubImageBlend
		AddRendererProp(TEXT("bSubImageBlend"), MakeShared<FJsonValueBoolean>(true));

		// SortMode
		AddRendererProp(TEXT("SortMode"), MakeShared<FJsonValueString>(Fb.SortMode));

		// Deterministic randomness for repeatable A/B review
		{
			TSharedRef<FJsonObject> OpRand = MakeShared<FJsonObject>();
			OpRand->SetStringField(TEXT("op"), TEXT("set_emitter_randomness"));
			OpRand->SetStringField(TEXT("emitter_name"), EmitterName);
			OpRand->SetBoolField(TEXT("determinism"), true);
			OpRand->SetNumberField(TEXT("random_seed"), 42);
			Phase2Ops.Add(MakeShared<FJsonValueObject>(OpRand));
		}

		// Zero-Alpha Cutout Safety Wiring (P0.1 & Gate A.4; reflection-guarded for UE 5.9 where bUseMaterialCutoutTexture was replaced by CutoutMode)
		if (const FBoolProperty* UseMatCutoutProp = FindFProperty<FBoolProperty>(UNiagaraSpriteRendererProperties::StaticClass(), TEXT("bUseMaterialCutoutTexture")))
		{
			if (!UseMatCutoutProp->HasAnyPropertyFlags(CPF_Deprecated))
			{
				AddRendererProp(TEXT("bUseMaterialCutoutTexture"), MakeShared<FJsonValueBoolean>(false));
			}
		}
		const bool bHasCutoutModeEnum = (UNiagaraSpriteRendererProperties::StaticClass()->FindPropertyByName(TEXT("CutoutMode")) != nullptr);
		if (Fb.bDisableCutout)
		{
			WiredCutoutPath = FString();
			WiredBoundingMode = TEXT("BVC_FourVertices");
			if (bHasCutoutModeEnum)
			{
				AddRendererProp(TEXT("CutoutMode"), MakeShared<FJsonValueString>(TEXT("None")));
			}
			AddRendererProp(TEXT("CutoutTexture"), MakeShared<FJsonValueString>(TEXT("")));
			AddRendererProp(TEXT("BoundingMode"), MakeShared<FJsonValueString>(TEXT("BVC_FourVertices")));
		}
		else if (CutoutMaskTex)
		{
			WiredCutoutPath = CutoutMaskTex->GetPathName();
			WiredBoundingMode = Fb.RecommendedBoundingMode.IsEmpty() ? TEXT("BVC_EightVertices") : Fb.RecommendedBoundingMode;
			if (bHasCutoutModeEnum)
			{
				AddRendererProp(TEXT("CutoutMode"), MakeShared<FJsonValueString>(TEXT("Texture")));
			}
			AddRendererProp(TEXT("CutoutTexture"), MakeShared<FJsonValueString>(WiredCutoutPath));
			AddRendererProp(TEXT("BoundingMode"), MakeShared<FJsonValueString>(WiredBoundingMode));
			AddRendererProp(TEXT("AlphaThreshold"), MakeShared<FJsonValueNumber>(Fb.AlphaThreshold));
		}
		else if (Fb.RecommendedBoundingMode.Equals(TEXT("BVC_EightVertices"), ESearchCase::IgnoreCase)
			&& !Fb.MaterialFamily.Equals(TEXT("MF_Fire_EmissiveOnly"), ESearchCase::IgnoreCase)
			&& BeautyTex)
		{
			WiredCutoutPath = BeautyTex->GetPathName();
			WiredBoundingMode = TEXT("BVC_EightVertices");
			if (bHasCutoutModeEnum)
			{
				AddRendererProp(TEXT("CutoutMode"), MakeShared<FJsonValueString>(TEXT("Texture")));
			}
			AddRendererProp(TEXT("CutoutTexture"), MakeShared<FJsonValueString>(WiredCutoutPath));
			AddRendererProp(TEXT("BoundingMode"), MakeShared<FJsonValueString>(WiredBoundingMode));
			AddRendererProp(TEXT("AlphaThreshold"), MakeShared<FJsonValueNumber>(Fb.AlphaThreshold));
		}
		else
		{
			WiredCutoutPath = FString();
			WiredBoundingMode = TEXT("BVC_FourVertices");
			if (bHasCutoutModeEnum)
			{
				AddRendererProp(TEXT("CutoutMode"), MakeShared<FJsonValueString>(TEXT("None")));
			}
			AddRendererProp(TEXT("CutoutTexture"), MakeShared<FJsonValueString>(TEXT("")));
			AddRendererProp(TEXT("BoundingMode"), MakeShared<FJsonValueString>(TEXT("BVC_FourVertices")));
		}

		if (bInjectPhase2Failure)
		{
			AddRendererProp(TEXT("InjectedInvalidPropForSagaRollbackTest"), MakeShared<FJsonValueNumber>(999.0));
		}

		TSharedRef<FJsonObject> Req2 = MakeShared<FJsonObject>();
		Req2->SetStringField(TEXT("asset_path"), NiagaraSystem->GetPathName());
		Req2->SetStringField(TEXT("phase"), TEXT("parameters_and_renderers"));
		Req2->SetArrayField(TEXT("operations"), Phase2Ops);
		Req2->SetBoolField(TEXT("save_asset"), false);

		TSharedPtr<FJsonObject> Res2;
		if (!FVFXForgeNiagaraBatchOperations::ApplyBatch(Req2, Res2))
		{
			const FString ErrCode = Res2.IsValid() ? Res2->GetStringField(TEXT("error_code")) : TEXT("NIAGARA_PHASE2_FAILED");
			const FString ErrMsg = Res2.IsValid() ? Res2->GetStringField(TEXT("error_message")) : TEXT("Niagara Phase 2 batch failed.");
			return FailWithSagaRollback(ErrCode, ErrMsg);
		}
	}

	// Build SubUV cutout bounding geometry table immediately via CacheDerivedData() (Lead/QC fix preserved!)
	int32 CutoutVertexCount = 0;
	for (const FNiagaraEmitterHandle& Handle : NiagaraSystem->GetEmitterHandles())
	{
		if (!Handle.GetName().ToString().Equals(EmitterName, ESearchCase::IgnoreCase)) continue;
		const FVersionedNiagaraEmitterData* Data = Handle.GetEmitterData();
		if (Data && Data->GetRenderers().IsValidIndex(RendererIndex))
		{
			if (UNiagaraSpriteRendererProperties* Sprite = Cast<UNiagaraSpriteRendererProperties>(Data->GetRenderers()[RendererIndex]))
			{
				Sprite->UpdateCutoutTexture();
				Sprite->CacheDerivedData();
				CutoutVertexCount = Sprite->GetCutoutData().Num();
			}
		}
	}

	NiagaraSystem->GetOutermost()->MarkPackageDirty();
	PackagesToSave.AddUnique(NiagaraSystem->GetOutermost());
	Journal.MarkStep(TEXT("niagara_phase2_done"), TEXT("niagara_phase2_done"));

	// 8. Save all created/modified packages cleanly
	bool bSavedOk = false;
	if (bSaveAssets && !PackagesToSave.IsEmpty())
	{
		bSavedOk = UEditorLoadingAndSavingUtils::SavePackages(PackagesToSave, false);
		if (!bSavedOk)
		{
			return FailWithSagaRollback(TEXT("SAVE_PACKAGES_FAILED"), TEXT("Failed to save consumed manifest packages to disk."));
		}
		for (FVFXSagaCreatedEntry& E : Journal.CreatedEntries)
		{
			E.bSavedToDisk = true;
		}
	}

	Journal.MarkStep(TEXT("committed"), TEXT("committed"));

	// Build structured receipt
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("schema"), IR.SourceSchema);
	OutResult->SetStringField(TEXT("consumer_route"), TEXT("flipbook_ext/v1.0"));
	OutResult->SetStringField(TEXT("tx_id"), Journal.TxId);
	OutResult->SetStringField(TEXT("journal_path"), Journal.JournalPath);
	OutResult->SetStringField(TEXT("saga_status"), Journal.Status);
	OutResult->SetStringField(TEXT("asset_name"), IR.AssetName);
	OutResult->SetStringField(TEXT("material_family"), Fb.MaterialFamily);
	OutResult->SetStringField(TEXT("master_material_path"), MasterMaterial->GetPathName());
	OutResult->SetStringField(TEXT("master_shader_schema"), MasterShaderSchemaV2);
	OutResult->SetStringField(TEXT("master_blend_mode"),
		MasterMaterial->BlendMode == BLEND_Additive ? TEXT("BLEND_Additive")
		: (MasterMaterial->BlendMode == BLEND_Translucent ? TEXT("BLEND_Translucent") : TEXT("BLEND_AlphaComposite")));
	OutResult->SetStringField(TEXT("material_instance_path"), MI->GetPathName());
	OutResult->SetStringField(TEXT("niagara_system_path"), NiagaraSystem->GetPathName());
	OutResult->SetStringField(TEXT("emitter_name"), EmitterName);
	OutResult->SetNumberField(TEXT("renderer_index"), RendererIndex);
	OutResult->SetObjectField(TEXT("imported_textures"), ImportedTexturesJson);
	OutResult->SetArrayField(TEXT("skipped_passes"), Journal.SkippedPasses);
	TArray<TSharedPtr<FJsonValue>> IgnoredExtJson;
	for (const FString& Ext : IR.IgnoredOptionalExtensions) IgnoredExtJson.Add(MakeShared<FJsonValueString>(Ext));
	OutResult->SetArrayField(TEXT("ignored_optional_extensions"), IgnoredExtJson);
	OutResult->SetStringField(TEXT("wired_cutout_texture"), WiredCutoutPath);
	OutResult->SetStringField(TEXT("wired_bounding_mode"), WiredBoundingMode);
	OutResult->SetNumberField(TEXT("cutout_vertex_count"), CutoutVertexCount);
	OutResult->SetNumberField(TEXT("subuv_cols"), Fb.Cols);
	OutResult->SetNumberField(TEXT("subuv_rows"), Fb.Rows);
	OutResult->SetNumberField(TEXT("valid_frames"), Fb.ValidFrames);
	OutResult->SetBoolField(TEXT("loop_playback"), Fb.bLoopPlayback);
	OutResult->SetNumberField(TEXT("playback_cycle_seconds"), Fb.PlaybackCycleSeconds);
	OutResult->SetNumberField(TEXT("mip_safe_uv_inset"), Fb.MipSafeUVInset);
	{
		TArray<TSharedPtr<FJsonValue>> InsetUvArr;
		InsetUvArr.Add(MakeShared<FJsonValueNumber>(Fb.MipSafeUVInsetUV.X));
		InsetUvArr.Add(MakeShared<FJsonValueNumber>(Fb.MipSafeUVInsetUV.Y));
		OutResult->SetArrayField(TEXT("mip_safe_uv_inset_uv"), InsetUvArr);
	}
	OutResult->SetNumberField(TEXT("motion_vector_scale"), MotionVecTex ? Fb.MotionVectorScale : 0.0f);
	OutResult->SetBoolField(TEXT("subuv_inputs_locked"), bSubUVInputsLocked);
	OutResult->SetBoolField(TEXT("saved"), bSavedOk);
	OutResult->SetStringField(TEXT("evidence_level"), bSavedOk ? TEXT("L4_UE_NIAGARA_BOUND_SAVED") : TEXT("L3_UE_IMPORT_SHADER"));
	OutResult->SetBoolField(TEXT("master_material_created"), bCreatedMaster);
	OutResult->SetBoolField(TEXT("material_instance_created"), bMICreatedNew);
	OutResult->SetBoolField(TEXT("niagara_system_created"), bNSCreatedNew);
	return true;
}
