#include "VFXForgeTextureMaterialCompiler.h"

#include "VFXForgeTextureArtifactConsumer.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/Texture2D.h"
#include "Factories/MaterialFactoryNew.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAbs.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionAppendVector.h"
#include "Materials/MaterialExpressionClamp.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionDotProduct.h"
#include "Materials/MaterialExpressionFrac.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionNormalize.h"
#include "Materials/MaterialExpressionParticleColor.h"
#include "Materials/MaterialExpressionPower.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSubtract.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "Materials/MaterialExpressionTime.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/App.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "UObject/MetaData.h"
#include "UObject/Package.h"

namespace
{
bool HasScalarParamTex(UMaterialInstanceConstant* MI, FName Name)
{
	TArray<FMaterialParameterInfo> Infos;
	TArray<FGuid> Ids;
	MI->GetAllScalarParameterInfo(Infos, Ids);
	return Infos.ContainsByPredicate([Name](const FMaterialParameterInfo& I) { return I.Name == Name; });
}

bool HasVectorParamTex(UMaterialInstanceConstant* MI, FName Name)
{
	TArray<FMaterialParameterInfo> Infos;
	TArray<FGuid> Ids;
	MI->GetAllVectorParameterInfo(Infos, Ids);
	return Infos.ContainsByPredicate([Name](const FMaterialParameterInfo& I) { return I.Name == Name; });
}

bool HasTextureParamTex(UMaterialInstanceConstant* MI, FName Name)
{
	TArray<FMaterialParameterInfo> Infos;
	TArray<FGuid> Ids;
	MI->GetAllTextureParameterInfo(Infos, Ids);
	return Infos.ContainsByPredicate([Name](const FMaterialParameterInfo& I) { return I.Name == Name; });
}

struct FMatBuilderHelper
{
	UMaterial* Material = nullptr;

	UMaterialExpression* NewExpr(UClass* Cls, int32 X, int32 Y) const
	{
		return UMaterialEditingLibrary::CreateMaterialExpression(Material, Cls, X, Y);
	}
	UMaterialExpressionScalarParameter* Scalar(const TCHAR* Name, float Val, int32 X, int32 Y) const
	{
		UMaterialExpressionScalarParameter* N = Cast<UMaterialExpressionScalarParameter>(NewExpr(UMaterialExpressionScalarParameter::StaticClass(), X, Y));
		if (N) { N->ParameterName = FName(Name); N->DefaultValue = Val; N->ExpressionGUID = FGuid::NewGuid(); }
		return N;
	}
	UMaterialExpressionVectorParameter* Vector(const TCHAR* Name, const FLinearColor& Val, int32 X, int32 Y) const
	{
		UMaterialExpressionVectorParameter* N = Cast<UMaterialExpressionVectorParameter>(NewExpr(UMaterialExpressionVectorParameter::StaticClass(), X, Y));
		if (N) { N->ParameterName = FName(Name); N->DefaultValue = Val; N->ExpressionGUID = FGuid::NewGuid(); }
		return N;
	}
	UMaterialExpressionConstant* Const(float Val, int32 X, int32 Y) const
	{
		UMaterialExpressionConstant* N = Cast<UMaterialExpressionConstant>(NewExpr(UMaterialExpressionConstant::StaticClass(), X, Y));
		if (N) { N->R = Val; }
		return N;
	}
	UMaterialExpressionTextureObjectParameter* TexObj(const TCHAR* Name, UTexture2D* Tex, EMaterialSamplerType FallbackType, int32 X, int32 Y) const
	{
		UMaterialExpressionTextureObjectParameter* N = Cast<UMaterialExpressionTextureObjectParameter>(NewExpr(UMaterialExpressionTextureObjectParameter::StaticClass(), X, Y));
		if (N)
		{
			N->ParameterName = FName(Name);
			N->ExpressionGUID = FGuid::NewGuid();
			if (Tex)
			{
				N->Texture = Tex;
				N->AutoSetSampleType();
			}
			else
			{
				N->SamplerType = FallbackType;
			}
		}
		return N;
	}
	UMaterialExpressionTextureSample* Sample(UMaterialExpressionTextureObjectParameter* Obj, UMaterialExpression* UV, int32 X, int32 Y) const
	{
		UMaterialExpressionTextureSample* S = Cast<UMaterialExpressionTextureSample>(NewExpr(UMaterialExpressionTextureSample::StaticClass(), X, Y));
		if (S && Obj)
		{
			S->TextureObject.Connect(0, Obj);
			S->SamplerType = Obj->SamplerType;
			S->SamplerSource = SSM_FromTextureAsset;
			S->Coordinates.Connect(0, UV);
		}
		return S;
	}
	UMaterialExpressionComponentMask* Mask(UMaterialExpression* In, int32 InPin, bool R, bool G, bool B, bool A, int32 X, int32 Y) const
	{
		UMaterialExpressionComponentMask* M = Cast<UMaterialExpressionComponentMask>(NewExpr(UMaterialExpressionComponentMask::StaticClass(), X, Y));
		if (M) { M->R = R ? 1 : 0; M->G = G ? 1 : 0; M->B = B ? 1 : 0; M->A = A ? 1 : 0; M->Input.Connect(InPin, In); }
		return M;
	}
};

/** Helper to reuse existing immutable Master Material or allocate a fresh package + UMaterial. */
UMaterial* BeginOrReuseMaster(
	const FString& MasterFolder,
	const FString& MasterName,
	FVFXSagaJournal& Journal,
	bool& bOutReused,
	UPackage*& OutPackage,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	bOutReused = false;
	OutPackage = nullptr;
	const FString PackageName = MasterFolder / MasterName;
	const FString ObjectPath = PackageName + TEXT(".") + MasterName;

	UMaterial* Existing = FindObject<UMaterial>(nullptr, *ObjectPath);
	if (!Existing && FPackageName::DoesPackageExist(PackageName))
	{
		Existing = LoadObject<UMaterial>(nullptr, *ObjectPath);
	}
	if (Existing)
	{
		Journal.ReusedAssets.Add(Existing->GetPathName());
		bOutReused = true;
		return Existing;
	}

	OutPackage = CreatePackage(*PackageName);
	if (!OutPackage)
	{
		OutErrorCode = TEXT("TEXTURE_MASTER_PACKAGE_FAILED");
		OutErrorMessage = FString::Printf(TEXT("Could not create package %s."), *PackageName);
		return nullptr;
	}
	OutPackage->MarkAsFullyLoaded();

	UMaterialFactoryNew* Factory = NewObject<UMaterialFactoryNew>();
	UMaterial* Material = Cast<UMaterial>(Factory->FactoryCreateNew(
		UMaterial::StaticClass(),
		OutPackage,
		FName(*MasterName),
		RF_Public | RF_Standalone | RF_Transactional,
		nullptr,
		GWarn));
	if (!Material)
	{
		OutErrorCode = TEXT("TEXTURE_MASTER_CREATE_FAILED");
		OutErrorMessage = FString::Printf(TEXT("Failed to create %s."), *MasterName);
		return nullptr;
	}
	return Material;
}

bool FinalizeCompiledMaster(
	UMaterial* Material,
	UPackage* Package,
	const TCHAR* SchemaTag,
	FVFXSagaJournal& Journal,
	bool& bOutCreatedNew,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	Material->PostEditChange();
	UMaterialEditingLibrary::RecompileMaterial(Material);
	Material->EnsureIsComplete();
	const FMaterialResource* MatRes = Material->GetMaterialResource(GMaxRHIShaderPlatform);
	const TArray<FString> CompileErrs = MatRes ? MatRes->GetCompileErrors() : TArray<FString>();
	if (!CompileErrs.IsEmpty() || (FApp::CanEverRender() && Material->IsCompilingOrHadCompileError(GMaxRHIShaderPlatform)))
	{
		FVFXForgeManifestIR::DetachAndGarbageAsset(*Material);
		OutErrorCode = TEXT("TEXTURE_MASTER_COMPILE_FAILED");
		OutErrorMessage = FString::Printf(TEXT("%s compile error: %s"), *Material->GetName(), *FString::Join(CompileErrs, TEXT(" | ")));
		return false;
	}
	Package->GetMetaData().SetValue(Material, TEXT("VFXForge.MasterShaderSchema"), SchemaTag);
	FAssetRegistryModule::AssetCreated(Material);
	Package->MarkPackageDirty();
	Journal.TrackCreated(Material, /*bIsSharedMaster=*/true);
	bOutCreatedNew = true;
	return true;
}

/** Shared Two-Phase Half-Cycle Flow UV generator (PhaseA = frac(t), PhaseB = frac(t + 0.5), Blend = abs(2*PhaseA - 1)). */
struct FTwoPhaseFlowUVs
{
	UMaterialExpression* UV_A = nullptr;
	UMaterialExpression* UV_B = nullptr;
	UMaterialExpression* BlendAlpha = nullptr;
};

FTwoPhaseFlowUVs BuildTwoPhaseFlowUVSubgraph(const FMatBuilderHelper& B, UTexture2D* DefaultFlowTex)
{
	FTwoPhaseFlowUVs Out;
	UMaterialExpressionTextureCoordinate* TC0 = Cast<UMaterialExpressionTextureCoordinate>(B.NewExpr(UMaterialExpressionTextureCoordinate::StaticClass(), -2200, -100));
	UMaterialExpressionScalarParameter* UVTiling = B.Scalar(TEXT("UVTiling"), 1.0f, -2200, 0);
	UMaterialExpressionScalarParameter* FlowDistortion = B.Scalar(TEXT("FlowDistortionStrength"), 0.06f, -2200, 100);
	UMaterialExpressionScalarParameter* FlowSpeed = B.Scalar(TEXT("FlowSpeed"), 0.5f, -2200, 200);
	UMaterialExpressionScalarParameter* UseTestTime = B.Scalar(TEXT("UseTestTimeOverride"), 0.0f, -2200, 300);
	UMaterialExpressionScalarParameter* TestTime = B.Scalar(TEXT("TestTimeSeconds"), 0.0f, -2200, 380);
	UMaterialExpressionTime* RealTime = Cast<UMaterialExpressionTime>(B.NewExpr(UMaterialExpressionTime::StaticClass(), -2200, 480));

	UMaterialExpressionConstant* HalfC = B.Const(0.5f, -1800, 400);
	UMaterialExpressionConstant* OneC = B.Const(1.0f, -1680, 400);
	UMaterialExpressionConstant* TwoC = B.Const(2.0f, -1680, 480);

	UMaterialExpressionMultiply* TiledUV = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), -1980, -80));
	TiledUV->A.Connect(0, TC0);
	TiledUV->B.Connect(0, UVTiling);

	UMaterialExpressionLinearInterpolate* EffectiveTime = Cast<UMaterialExpressionLinearInterpolate>(B.NewExpr(UMaterialExpressionLinearInterpolate::StaticClass(), -1980, 360));
	EffectiveTime->A.Connect(0, RealTime);
	EffectiveTime->B.Connect(0, TestTime);
	EffectiveTime->Alpha.Connect(0, UseTestTime);

	UMaterialExpressionMultiply* TimeScaled = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), -1820, 300));
	TimeScaled->A.Connect(0, EffectiveTime);
	TimeScaled->B.Connect(0, FlowSpeed);

	UMaterialExpressionFrac* PhaseA = Cast<UMaterialExpressionFrac>(B.NewExpr(UMaterialExpressionFrac::StaticClass(), -1660, 240));
	PhaseA->Input.Connect(0, TimeScaled);

	UMaterialExpressionAdd* TimePlusHalf = Cast<UMaterialExpressionAdd>(B.NewExpr(UMaterialExpressionAdd::StaticClass(), -1660, 340));
	TimePlusHalf->A.Connect(0, TimeScaled);
	TimePlusHalf->B.Connect(0, HalfC);

	UMaterialExpressionFrac* PhaseB = Cast<UMaterialExpressionFrac>(B.NewExpr(UMaterialExpressionFrac::StaticClass(), -1520, 340));
	PhaseB->Input.Connect(0, TimePlusHalf);

	// BlendAlpha = abs(2 * PhaseA - 1) -> 1.0 when PhaseA resets (1->0), 0.0 when PhaseB resets (PhaseA=0.5)!
	UMaterialExpressionMultiply* TwoPhaseA = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), -1520, 460));
	TwoPhaseA->A.Connect(0, PhaseA);
	TwoPhaseA->B.Connect(0, TwoC);
	UMaterialExpressionSubtract* TriSigned = Cast<UMaterialExpressionSubtract>(B.NewExpr(UMaterialExpressionSubtract::StaticClass(), -1380, 460));
	TriSigned->A.Connect(0, TwoPhaseA);
	TriSigned->B.Connect(0, OneC);
	UMaterialExpressionAbs* BlendAlpha = Cast<UMaterialExpressionAbs>(B.NewExpr(UMaterialExpressionAbs::StaticClass(), -1240, 460));
	BlendAlpha->Input.Connect(0, TriSigned);

	// Flow sample & decode (RG - 0.5) * 2.0
	UMaterialExpressionTextureObjectParameter* FlowObj = B.TexObj(TEXT("FlowMapTexture"), DefaultFlowTex, SAMPLERTYPE_LinearColor, -1840, 40);
	UMaterialExpressionTextureSample* FlowSample = B.Sample(FlowObj, TiledUV, -1660, 40);
	UMaterialExpressionComponentMask* FlowRG = B.Mask(FlowSample, 0, true, true, false, false, -1480, 40);
	UMaterialExpressionSubtract* FlowCentered = Cast<UMaterialExpressionSubtract>(B.NewExpr(UMaterialExpressionSubtract::StaticClass(), -1340, 40));
	FlowCentered->A.Connect(0, FlowRG);
	FlowCentered->B.Connect(0, HalfC);
	UMaterialExpressionMultiply* FlowVec = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), -1200, 40));
	FlowVec->A.Connect(0, FlowCentered);
	FlowVec->B.Connect(0, TwoC);

	// UV_A = TiledUV - FlowVec * (PhaseA * FlowDistortionStrength)
	UMaterialExpressionMultiply* AmpA = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), -1200, 180));
	AmpA->A.Connect(0, PhaseA);
	AmpA->B.Connect(0, FlowDistortion);
	UMaterialExpressionMultiply* OffA = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), -1040, 40));
	OffA->A.Connect(0, FlowVec);
	OffA->B.Connect(0, AmpA);
	UMaterialExpressionSubtract* UV_A = Cast<UMaterialExpressionSubtract>(B.NewExpr(UMaterialExpressionSubtract::StaticClass(), -880, -40));
	UV_A->A.Connect(0, TiledUV);
	UV_A->B.Connect(0, OffA);

	// UV_B = TiledUV - FlowVec * (PhaseB * FlowDistortionStrength)
	UMaterialExpressionMultiply* AmpB = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), -1200, 300));
	AmpB->A.Connect(0, PhaseB);
	AmpB->B.Connect(0, FlowDistortion);
	UMaterialExpressionMultiply* OffB = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), -1040, 200));
	OffB->A.Connect(0, FlowVec);
	OffB->B.Connect(0, AmpB);
	UMaterialExpressionSubtract* UV_B = Cast<UMaterialExpressionSubtract>(B.NewExpr(UMaterialExpressionSubtract::StaticClass(), -880, 140));
	UV_B->A.Connect(0, TiledUV);
	UV_B->B.Connect(0, OffB);

	Out.UV_A = UV_A;
	Out.UV_B = UV_B;
	Out.BlendAlpha = BlendAlpha;
	return Out;
}

// ============================================================================
// Recipe 1: M_VFX_ProceduralTexture_V1 ("procedural_decode_v1")
// ============================================================================
UMaterial* EnsureProceduralTextureMasterV1(
	const FString& MasterFolder,
	UTexture2D* DefaultColorTex,
	UTexture2D* DefaultMaskTex,
	UTexture2D* DefaultNormalTex,
	UTexture2D* DefaultFlowTex,
	FVFXSagaJournal& Journal,
	bool& bOutCreatedNew,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	bOutCreatedNew = false;
	bool bReused = false;
	UPackage* Package = nullptr;
	UMaterial* Material = BeginOrReuseMaster(
		MasterFolder, FVFXForgeTextureMaterialCompiler::MasterMaterialName,
		Journal, bReused, Package, OutErrorCode, OutErrorMessage);
	if (!Material || bReused) return Material;

	Material->MaterialDomain = MD_Surface;
	Material->BlendMode = BLEND_Translucent;
	Material->SetShadingModel(MSM_Unlit);
	Material->SetUsageByFlag(MATUSAGE_NiagaraSprites, true);
	Material->SetUsageByFlag(MATUSAGE_ParticleSprites, true);

	FMatBuilderHelper B{ Material };
	UMaterialExpressionTextureCoordinate* TC0 = Cast<UMaterialExpressionTextureCoordinate>(B.NewExpr(UMaterialExpressionTextureCoordinate::StaticClass(), -1400, 0));
	UMaterialExpressionScalarParameter* UVTiling = B.Scalar(TEXT("UVTiling"), 1.0f, -1400, 100);
	UMaterialExpressionScalarParameter* FlowDistortion = B.Scalar(TEXT("FlowDistortionStrength"), 0.0f, -1400, 220);
	UMaterialExpressionScalarParameter* NormalStrength = B.Scalar(TEXT("NormalStrength"), 1.0f, -900, 520);
	UMaterialExpressionScalarParameter* OpacityScale = B.Scalar(TEXT("OpacityScale"), 1.0f, 100, 420);
	UMaterialExpressionVectorParameter* ChannelWeights = B.Vector(TEXT("ChannelWeights"), FLinearColor(1.0f, 0.0f, 0.0f, 0.0f), -600, 220);
	UMaterialExpressionVectorParameter* EmissiveTint = B.Vector(TEXT("EmissiveTint"), FLinearColor(1.0f, 1.0f, 1.0f, 1.0f), 100, -240);

	UMaterialExpressionConstant* HalfC = B.Const(0.5f, -1240, 260);
	UMaterialExpressionConstant* TwoC = B.Const(2.0f, -1120, 260);

	UMaterialExpressionMultiply* TiledUV = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), -1200, 0));
	TiledUV->A.Connect(0, TC0);
	TiledUV->B.Connect(0, UVTiling);

	UMaterialExpressionTextureObjectParameter* FlowObj = B.TexObj(TEXT("FlowMapTexture"), DefaultFlowTex, SAMPLERTYPE_LinearColor, -1240, 140);
	UMaterialExpressionTextureSample* FlowSample = B.Sample(FlowObj, TiledUV, -1040, 140);
	UMaterialExpressionComponentMask* FlowRG = B.Mask(FlowSample, 0, true, true, false, false, -880, 140);
	UMaterialExpressionSubtract* FlowCentered = Cast<UMaterialExpressionSubtract>(B.NewExpr(UMaterialExpressionSubtract::StaticClass(), -760, 140));
	FlowCentered->A.Connect(0, FlowRG);
	FlowCentered->B.Connect(0, HalfC);
	UMaterialExpressionMultiply* FlowSigned = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), -640, 140));
	FlowSigned->A.Connect(0, FlowCentered);
	FlowSigned->B.Connect(0, TwoC);
	UMaterialExpressionMultiply* FlowOffset = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), -520, 140));
	FlowOffset->A.Connect(0, FlowSigned);
	FlowOffset->B.Connect(0, FlowDistortion);
	UMaterialExpressionAdd* WarpedUV = Cast<UMaterialExpressionAdd>(B.NewExpr(UMaterialExpressionAdd::StaticClass(), -860, -40));
	WarpedUV->A.Connect(0, TiledUV);
	WarpedUV->B.Connect(0, FlowOffset);

	UMaterialExpressionTextureObjectParameter* BaseObj = B.TexObj(TEXT("BaseColorTexture"), DefaultColorTex, SAMPLERTYPE_Color, -700, -240);
	UMaterialExpressionTextureSample* BaseSample = B.Sample(BaseObj, WarpedUV, -480, -200);

	UMaterialExpressionTextureObjectParameter* MaskObj = B.TexObj(TEXT("PackedMasksTexture"), DefaultMaskTex, SAMPLERTYPE_LinearColor, -700, 0);
	UMaterialExpressionTextureSample* MaskSample = B.Sample(MaskObj, WarpedUV, -480, 0);

	UMaterialExpressionDotProduct* MaskRGBDot = Cast<UMaterialExpressionDotProduct>(B.NewExpr(UMaterialExpressionDotProduct::StaticClass(), -280, 40));
	MaskRGBDot->A.Connect(0, MaskSample);
	MaskRGBDot->B.Connect(0, ChannelWeights);
	UMaterialExpressionMultiply* MaskAMul = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), -280, 160));
	MaskAMul->A.Connect(4, MaskSample);
	MaskAMul->B.Connect(4, ChannelWeights);
	UMaterialExpressionAdd* MaskWeighted = Cast<UMaterialExpressionAdd>(B.NewExpr(UMaterialExpressionAdd::StaticClass(), -140, 80));
	MaskWeighted->A.Connect(0, MaskRGBDot);
	MaskWeighted->B.Connect(0, MaskAMul);
	UMaterialExpressionClamp* MaskScalar = Cast<UMaterialExpressionClamp>(B.NewExpr(UMaterialExpressionClamp::StaticClass(), 0, 80));
	MaskScalar->MinDefault = 0.0f;
	MaskScalar->MaxDefault = 1.0f;
	MaskScalar->Input.Connect(0, MaskWeighted);

	UMaterialExpressionTextureObjectParameter* NormObj = B.TexObj(TEXT("NormalTexture"), DefaultNormalTex, SAMPLERTYPE_Normal, -700, 380);
	UMaterialExpressionTextureSample* NormSample = B.Sample(NormObj, WarpedUV, -520, 420);
	UMaterialExpressionComponentMask* NormXY = B.Mask(NormSample, 0, true, true, false, false, -420, 380);
	UMaterialExpressionComponentMask* NormZ = B.Mask(NormSample, 0, false, false, true, false, -420, 480);

	UMaterialExpressionMultiply* ScaledXY = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), -320, 420));
	ScaledXY->A.Connect(0, NormXY);
	ScaledXY->B.Connect(0, NormalStrength);
	UMaterialExpressionAppendVector* NormVec = Cast<UMaterialExpressionAppendVector>(B.NewExpr(UMaterialExpressionAppendVector::StaticClass(), -180, 440));
	NormVec->A.Connect(0, ScaledXY);
	NormVec->B.Connect(0, NormZ);
	UMaterialExpressionNormalize* NormUnit = Cast<UMaterialExpressionNormalize>(B.NewExpr(UMaterialExpressionNormalize::StaticClass(), -60, 440));
	NormUnit->VectorInput.Connect(0, NormVec);

	UMaterialExpressionConstant3Vector* KeyDir = Cast<UMaterialExpressionConstant3Vector>(B.NewExpr(UMaterialExpressionConstant3Vector::StaticClass(), -180, 560));
	KeyDir->Constant = FLinearColor(0.514f, 0.514f, 0.686f, 1.0f);
	UMaterialExpressionDotProduct* NdotL = Cast<UMaterialExpressionDotProduct>(B.NewExpr(UMaterialExpressionDotProduct::StaticClass(), 80, 460));
	NdotL->A.Connect(0, NormUnit);
	NdotL->B.Connect(0, KeyDir);
	UMaterialExpressionConstant* AmbC = B.Const(0.35f, 80, 560);
	UMaterialExpressionAdd* LitAdd = Cast<UMaterialExpressionAdd>(B.NewExpr(UMaterialExpressionAdd::StaticClass(), 200, 460));
	LitAdd->A.Connect(0, NdotL);
	LitAdd->B.Connect(0, AmbC);
	UMaterialExpressionClamp* LitFactor = Cast<UMaterialExpressionClamp>(B.NewExpr(UMaterialExpressionClamp::StaticClass(), 320, 460));
	LitFactor->MinDefault = 0.1f;
	LitFactor->MaxDefault = 1.5f;
	LitFactor->Input.Connect(0, LitAdd);

	UMaterialExpressionConstant* HalfMaskC = B.Const(0.5f, -140, 180);
	UMaterialExpressionMultiply* MaskHalf = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), -100, 100));
	MaskHalf->A.Connect(0, MaskScalar);
	MaskHalf->B.Connect(0, HalfMaskC);
	UMaterialExpressionAdd* MaskWeight = Cast<UMaterialExpressionAdd>(B.NewExpr(UMaterialExpressionAdd::StaticClass(), 20, 100));
	MaskWeight->A.Connect(0, MaskHalf);
	MaskWeight->B.Connect(0, HalfMaskC);

	UMaterialExpressionMultiply* ColorMasked = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), 160, -80));
	ColorMasked->A.Connect(0, BaseSample);
	ColorMasked->B.Connect(0, MaskWeight);
	UMaterialExpressionMultiply* ColorLit = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), 300, -40));
	ColorLit->A.Connect(0, ColorMasked);
	ColorLit->B.Connect(0, LitFactor);
	UMaterialExpressionMultiply* ColorTinted = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), 440, -40));
	ColorTinted->A.Connect(0, ColorLit);
	ColorTinted->B.Connect(0, EmissiveTint);

	UMaterialExpressionParticleColor* PCol = Cast<UMaterialExpressionParticleColor>(B.NewExpr(UMaterialExpressionParticleColor::StaticClass(), 260, -240));
	UMaterialExpressionMultiply* FinalEmissive = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), 580, -60));
	FinalEmissive->A.Connect(0, ColorTinted);
	FinalEmissive->B.Connect(0, PCol);

	UMaterialExpressionAdd* OpAdd = Cast<UMaterialExpressionAdd>(B.NewExpr(UMaterialExpressionAdd::StaticClass(), 200, 260));
	OpAdd->A.Connect(4, BaseSample);
	OpAdd->B.Connect(0, MaskScalar);
	UMaterialExpressionClamp* OpClamped = Cast<UMaterialExpressionClamp>(B.NewExpr(UMaterialExpressionClamp::StaticClass(), 340, 260));
	OpClamped->MinDefault = 0.0f;
	OpClamped->MaxDefault = 1.0f;
	OpClamped->Input.Connect(0, OpAdd);
	UMaterialExpressionMultiply* OpScaled = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), 480, 260));
	OpScaled->A.Connect(0, OpClamped);
	OpScaled->B.Connect(0, OpacityScale);
	UMaterialExpressionMultiply* FinalOpacity = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), 620, 260));
	FinalOpacity->A.Connect(0, OpScaled);
	FinalOpacity->B.Connect(4, PCol);

	const bool bWired = UMaterialEditingLibrary::ConnectMaterialProperty(FinalEmissive, TEXT(""), MP_EmissiveColor)
		&& UMaterialEditingLibrary::ConnectMaterialProperty(FinalOpacity, TEXT(""), MP_Opacity);
	if (!bWired)
	{
		FVFXForgeManifestIR::DetachAndGarbageAsset(*Material);
		OutErrorCode = TEXT("TEXTURE_MASTER_WIRE_FAILED");
		OutErrorMessage = TEXT("Failed to wire M_VFX_ProceduralTexture_V1 material outputs.");
		return nullptr;
	}
	if (!FinalizeCompiledMaster(Material, Package, TEXT("v1.6_procedural_texture_v1"), Journal, bOutCreatedNew, OutErrorCode, OutErrorMessage))
	{
		return nullptr;
	}
	return Material;
}

// ============================================================================
// Recipe 2: M_VFX_TwoPhaseFlow_V1 ("two_phase_flow_v1") — Zero Wrap Pop + TSR bHasPixelAnimation
// ============================================================================
UMaterial* EnsureTwoPhaseFlowMasterV1(
	const FString& MasterFolder,
	UTexture2D* DefaultColorTex,
	UTexture2D* DefaultFlowTex,
	FVFXSagaJournal& Journal,
	bool& bOutCreatedNew,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	bOutCreatedNew = false;
	bool bReused = false;
	UPackage* Package = nullptr;
	UMaterial* Material = BeginOrReuseMaster(
		MasterFolder, FVFXForgeTextureMaterialCompiler::TwoPhaseFlowMasterName,
		Journal, bReused, Package, OutErrorCode, OutErrorMessage);
	if (!Material || bReused) return Material;

	Material->MaterialDomain = MD_Surface;
	Material->BlendMode = BLEND_Opaque;
	Material->SetShadingModel(MSM_Unlit);
	Material->bHasPixelAnimation = true; // UE 5.8 TSR pixel-animation motion protection!
	Material->SetUsageByFlag(MATUSAGE_NiagaraSprites, true);

	FMatBuilderHelper B{ Material };
	const FTwoPhaseFlowUVs Flow = BuildTwoPhaseFlowUVSubgraph(B, DefaultFlowTex);

	UMaterialExpressionTextureObjectParameter* BaseObj = B.TexObj(TEXT("BaseColorTexture"), DefaultColorTex, SAMPLERTYPE_Color, -740, -160);
	UMaterialExpressionTextureSample* SampleA = B.Sample(BaseObj, Flow.UV_A, -520, -120);
	UMaterialExpressionTextureSample* SampleB = B.Sample(BaseObj, Flow.UV_B, -520, 120);

	UMaterialExpressionLinearInterpolate* Blended = Cast<UMaterialExpressionLinearInterpolate>(B.NewExpr(UMaterialExpressionLinearInterpolate::StaticClass(), -220, 0));
	Blended->A.Connect(0, SampleA);
	Blended->B.Connect(0, SampleB);
	Blended->Alpha.Connect(0, Flow.BlendAlpha);

	UMaterialExpressionVectorParameter* EmissiveTint = B.Vector(TEXT("EmissiveTint"), FLinearColor(1.0f, 1.0f, 1.0f, 1.0f), -220, -220);
	UMaterialExpressionMultiply* FinalOut = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), 40, 0));
	FinalOut->A.Connect(0, Blended);
	FinalOut->B.Connect(0, EmissiveTint);

	if (!UMaterialEditingLibrary::ConnectMaterialProperty(FinalOut, TEXT(""), MP_EmissiveColor))
	{
		FVFXForgeManifestIR::DetachAndGarbageAsset(*Material);
		OutErrorCode = TEXT("TEXTURE_MASTER_WIRE_FAILED");
		OutErrorMessage = TEXT("Failed to wire M_VFX_TwoPhaseFlow_V1.");
		return nullptr;
	}
	if (!FinalizeCompiledMaster(Material, Package, TEXT("v1.6_two_phase_flow_v1"), Journal, bOutCreatedNew, OutErrorCode, OutErrorMessage))
	{
		return nullptr;
	}
	return Material;
}

// ============================================================================
// Recipe 3: M_VFX_ElectricObsidianFolds_V1 ("electric_obsidian_folds") — I05 Hero AAA Recipe
//   - Exactly 5 Texture Samples (<= 8 cap), 0 Custom HLSL, bHasPixelAnimation = true
//   - Two-Phase flow advection + Satin Normal Sheen (XY * NormalStrength before Normalize!) + Electric Veins
// ============================================================================
UMaterial* EnsureElectricObsidianFoldsMasterV1(
	const FString& MasterFolder,
	UTexture2D* DefaultMaskTex,
	UTexture2D* DefaultNormalTex,
	UTexture2D* DefaultFlowTex,
	FVFXSagaJournal& Journal,
	bool& bOutCreatedNew,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	bOutCreatedNew = false;
	bool bReused = false;
	UPackage* Package = nullptr;
	UMaterial* Material = BeginOrReuseMaster(
		MasterFolder, FVFXForgeTextureMaterialCompiler::ObsidianFoldsMasterName,
		Journal, bReused, Package, OutErrorCode, OutErrorMessage);
	if (!Material || bReused) return Material;

	Material->MaterialDomain = MD_Surface;
	Material->BlendMode = BLEND_Opaque;
	Material->SetShadingModel(MSM_Unlit);
	Material->bHasPixelAnimation = true;
	Material->SetUsageByFlag(MATUSAGE_NiagaraSprites, true);

	FMatBuilderHelper B{ Material };
	const FTwoPhaseFlowUVs Flow = BuildTwoPhaseFlowUVSubgraph(B, DefaultFlowTex);

	// Parameters
	UMaterialExpressionScalarParameter* NormalStrength = B.Scalar(TEXT("NormalStrength"), 1.5f, -720, 620);
	UMaterialExpressionScalarParameter* SheenExp = B.Scalar(TEXT("SheenExponent"), 6.0f, -200, 740);
	UMaterialExpressionScalarParameter* SheenInt = B.Scalar(TEXT("SheenIntensity"), 0.95f, -60, 740);
	UMaterialExpressionScalarParameter* VeinSharp = B.Scalar(TEXT("VeinSharpness"), 2.4f, -200, 140);
	UMaterialExpressionScalarParameter* EmissiveInt = B.Scalar(TEXT("EmissiveIntensity"), 2.4f, -60, 140);
	UMaterialExpressionVectorParameter* ChannelWeights = B.Vector(TEXT("ChannelWeights"), FLinearColor(1.0f, 0.65f, 1.2f, 0.5f), -720, -400);
	UMaterialExpressionVectorParameter* EmissiveTint = B.Vector(TEXT("EmissiveTint"), FLinearColor(0.25f, 0.72f, 1.0f, 1.0f), 140, 220);
	UMaterialExpressionVectorParameter* SheenLightDir = B.Vector(TEXT("SheenLightDir"), FLinearColor(0.7f, 0.0f, 0.7f, 0.0f), -480, 740);

	// 1. Two-Phase PackedMasksTexture (samples 2 & 3)
	UMaterialExpressionTextureObjectParameter* MaskObj = B.TexObj(TEXT("PackedMasksTexture"), DefaultMaskTex, SAMPLERTYPE_LinearColor, -760, -180);
	UMaterialExpressionTextureSample* MaskA = B.Sample(MaskObj, Flow.UV_A, -560, -220);
	UMaterialExpressionTextureSample* MaskB = B.Sample(MaskObj, Flow.UV_B, -560, -40);

	UMaterialExpressionLinearInterpolate* MaskRGB = Cast<UMaterialExpressionLinearInterpolate>(B.NewExpr(UMaterialExpressionLinearInterpolate::StaticClass(), -340, -180));
	MaskRGB->A.Connect(0, MaskA);
	MaskRGB->B.Connect(0, MaskB);
	MaskRGB->Alpha.Connect(0, Flow.BlendAlpha);

	UMaterialExpressionLinearInterpolate* MaskAlpha = Cast<UMaterialExpressionLinearInterpolate>(B.NewExpr(UMaterialExpressionLinearInterpolate::StaticClass(), -340, -20));
	MaskAlpha->A.Connect(4, MaskA);
	MaskAlpha->B.Connect(4, MaskB);
	MaskAlpha->Alpha.Connect(0, Flow.BlendAlpha);

	// Split Mask R, G, B, A independently (zero cross-coupling across ChannelWeights!)
	UMaterialExpressionComponentMask* ChR = B.Mask(MaskRGB, 0, true, false, false, false, -160, -340);
	UMaterialExpressionComponentMask* ChG = B.Mask(MaskRGB, 0, false, true, false, false, -160, -240);
	UMaterialExpressionComponentMask* ChB = B.Mask(MaskRGB, 0, false, false, true, false, -160, -120);

	UMaterialExpressionComponentMask* WR = B.Mask(ChannelWeights, 0, true, false, false, false, -460, -460);
	UMaterialExpressionComponentMask* WG = B.Mask(ChannelWeights, 0, false, true, false, false, -460, -380);
	UMaterialExpressionComponentMask* WB = B.Mask(ChannelWeights, 0, false, false, true, false, -460, -300);

	// FoldBody = R * WR * 0.48 + G * WG * 0.40 + A * WA * 0.32
	UMaterialExpressionMultiply* FoldR = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), 0, -340));
	FoldR->A.Connect(0, ChR);
	FoldR->B.Connect(0, WR);
	UMaterialExpressionMultiply* FoldG = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), 0, -240));
	FoldG->A.Connect(0, ChG);
	FoldG->B.Connect(0, WG);
	UMaterialExpressionMultiply* FoldA = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), 0, -40));
	FoldA->A.Connect(0, MaskAlpha);
	FoldA->B.Connect(4, ChannelWeights); // Pin 4 = Alpha of VectorParameter!

	UMaterialExpressionConstant* WScaleR = B.Const(0.48f, 0, -420);
	UMaterialExpressionConstant* WScaleG = B.Const(0.40f, 0, -160);
	UMaterialExpressionConstant* WScaleA = B.Const(0.32f, 0, 40);

	UMaterialExpressionMultiply* FoldRS = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), 140, -340));
	FoldRS->A.Connect(0, FoldR); FoldRS->B.Connect(0, WScaleR);
	UMaterialExpressionMultiply* FoldGS = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), 140, -240));
	FoldGS->A.Connect(0, FoldG); FoldGS->B.Connect(0, WScaleG);
	UMaterialExpressionMultiply* FoldAS = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), 140, -40));
	FoldAS->A.Connect(0, FoldA); FoldAS->B.Connect(0, WScaleA);

	UMaterialExpressionAdd* FoldRG = Cast<UMaterialExpressionAdd>(B.NewExpr(UMaterialExpressionAdd::StaticClass(), 280, -280));
	FoldRG->A.Connect(0, FoldRS); FoldRG->B.Connect(0, FoldGS);
	UMaterialExpressionAdd* FoldBody = Cast<UMaterialExpressionAdd>(B.NewExpr(UMaterialExpressionAdd::StaticClass(), 400, -200));
	FoldBody->A.Connect(0, FoldRG); FoldBody->B.Connect(0, FoldAS);

	// 2. Two-Phase NormalTexture (samples 4 & 5) -> Scale XY * NormalStrength BEFORE Normalize!
	UMaterialExpressionTextureObjectParameter* NormObj = B.TexObj(TEXT("NormalTexture"), DefaultNormalTex, SAMPLERTYPE_Normal, -760, 420);
	UMaterialExpressionTextureSample* NormA = B.Sample(NormObj, Flow.UV_A, -560, 380);
	UMaterialExpressionTextureSample* NormB = B.Sample(NormObj, Flow.UV_B, -560, 540);

	UMaterialExpressionLinearInterpolate* NormBlend = Cast<UMaterialExpressionLinearInterpolate>(B.NewExpr(UMaterialExpressionLinearInterpolate::StaticClass(), -340, 460));
	NormBlend->A.Connect(0, NormA);
	NormBlend->B.Connect(0, NormB);
	NormBlend->Alpha.Connect(0, Flow.BlendAlpha);

	UMaterialExpressionComponentMask* NormXY = B.Mask(NormBlend, 0, true, true, false, false, -200, 420);
	UMaterialExpressionComponentMask* NormZ = B.Mask(NormBlend, 0, false, false, true, false, -200, 520);

	UMaterialExpressionMultiply* ScaledXY = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), -60, 420));
	ScaledXY->A.Connect(0, NormXY);
	ScaledXY->B.Connect(0, NormalStrength);

	UMaterialExpressionAppendVector* NormScaledVec = Cast<UMaterialExpressionAppendVector>(B.NewExpr(UMaterialExpressionAppendVector::StaticClass(), 80, 460));
	NormScaledVec->A.Connect(0, ScaledXY);
	NormScaledVec->B.Connect(0, NormZ);

	UMaterialExpressionNormalize* NormUnit = Cast<UMaterialExpressionNormalize>(B.NewExpr(UMaterialExpressionNormalize::StaticClass(), 220, 460));
	NormUnit->VectorInput.Connect(0, NormScaledVec);

	UMaterialExpressionComponentMask* LightRGB = B.Mask(SheenLightDir, 0, true, true, true, false, -260, 740);
	UMaterialExpressionNormalize* LightUnit = Cast<UMaterialExpressionNormalize>(B.NewExpr(UMaterialExpressionNormalize::StaticClass(), 80, 680));
	LightUnit->VectorInput.Connect(0, LightRGB);

	UMaterialExpressionDotProduct* NdotL = Cast<UMaterialExpressionDotProduct>(B.NewExpr(UMaterialExpressionDotProduct::StaticClass(), 360, 560));
	NdotL->A.Connect(0, NormUnit);
	NdotL->B.Connect(0, LightUnit);

	UMaterialExpressionClamp* NdotLSat = Cast<UMaterialExpressionClamp>(B.NewExpr(UMaterialExpressionClamp::StaticClass(), 480, 560));
	NdotLSat->MinDefault = 0.0f;
	NdotLSat->MaxDefault = 1.0f;
	NdotLSat->Input.Connect(0, NdotL);

	UMaterialExpressionPower* SheenPow = Cast<UMaterialExpressionPower>(B.NewExpr(UMaterialExpressionPower::StaticClass(), 600, 560));
	SheenPow->Base.Connect(0, NdotLSat);
	SheenPow->Exponent.Connect(0, SheenExp);

	UMaterialExpressionMultiply* SheenVal = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), 740, 560));
	SheenVal->A.Connect(0, SheenPow);
	SheenVal->B.Connect(0, SheenInt);

	// Obsidian Satin Body = FoldBody * (0.14 + SheenVal) * CoolObsidianTint
	UMaterialExpressionConstant* AmbObs = B.Const(0.14f, 600, 420);
	UMaterialExpressionAdd* SatinLit = Cast<UMaterialExpressionAdd>(B.NewExpr(UMaterialExpressionAdd::StaticClass(), 860, 480));
	SatinLit->A.Connect(0, AmbObs);
	SatinLit->B.Connect(0, SheenVal);

	UMaterialExpressionMultiply* BodyShaded = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), 980, -100));
	BodyShaded->A.Connect(0, FoldBody);
	BodyShaded->B.Connect(0, SatinLit);

	UMaterialExpressionConstant3Vector* ObsidianBaseTint = Cast<UMaterialExpressionConstant3Vector>(B.NewExpr(UMaterialExpressionConstant3Vector::StaticClass(), 860, -240));
	ObsidianBaseTint->Constant = FLinearColor(0.68f, 0.76f, 0.94f, 1.0f);
	UMaterialExpressionMultiply* ObsidianColor = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), 1120, -140));
	ObsidianColor->A.Connect(0, BodyShaded);
	ObsidianColor->B.Connect(0, ObsidianBaseTint);

	// 3. Incandescent Electric Veins = pow(saturate(B), VeinSharpness) * WB * EmissiveIntensity * EmissiveTint
	UMaterialExpressionClamp* ChBSat = Cast<UMaterialExpressionClamp>(B.NewExpr(UMaterialExpressionClamp::StaticClass(), 0, 140));
	ChBSat->MinDefault = 0.0f;
	ChBSat->MaxDefault = 1.0f;
	ChBSat->Input.Connect(0, ChB);

	UMaterialExpressionPower* VeinPow = Cast<UMaterialExpressionPower>(B.NewExpr(UMaterialExpressionPower::StaticClass(), 140, 140));
	VeinPow->Base.Connect(0, ChBSat);
	VeinPow->Exponent.Connect(0, VeinSharp);

	UMaterialExpressionMultiply* VeinWeighted = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), 280, 140));
	VeinWeighted->A.Connect(0, VeinPow);
	VeinWeighted->B.Connect(0, WB);

	UMaterialExpressionMultiply* VeinBoosted = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), 420, 140));
	VeinBoosted->A.Connect(0, VeinWeighted);
	VeinBoosted->B.Connect(0, EmissiveInt);

	UMaterialExpressionMultiply* VeinColor = Cast<UMaterialExpressionMultiply>(B.NewExpr(UMaterialExpressionMultiply::StaticClass(), 580, 180));
	VeinColor->A.Connect(0, VeinBoosted);
	VeinColor->B.Connect(0, EmissiveTint);

	UMaterialExpressionAdd* FinalEmissive = Cast<UMaterialExpressionAdd>(B.NewExpr(UMaterialExpressionAdd::StaticClass(), 1280, 20));
	FinalEmissive->A.Connect(0, ObsidianColor);
	FinalEmissive->B.Connect(0, VeinColor);

	if (!UMaterialEditingLibrary::ConnectMaterialProperty(FinalEmissive, TEXT(""), MP_EmissiveColor))
	{
		FVFXForgeManifestIR::DetachAndGarbageAsset(*Material);
		OutErrorCode = TEXT("TEXTURE_MASTER_WIRE_FAILED");
		OutErrorMessage = TEXT("Failed to wire M_VFX_ElectricObsidianFolds_V1.");
		return nullptr;
	}
	if (!FinalizeCompiledMaster(Material, Package, TEXT("v1.6_electric_obsidian_folds_v1"), Journal, bOutCreatedNew, OutErrorCode, OutErrorMessage))
	{
		return nullptr;
	}
	return Material;
}
} // namespace

FString FVFXForgeTextureMaterialCompiler::ResolveRecipeMasterName(const FString& MaterialRecipe)
{
	if (MaterialRecipe.Equals(TEXT("two_phase_flow_v1"), ESearchCase::IgnoreCase))
	{
		return TwoPhaseFlowMasterName;
	}
	if (MaterialRecipe.Equals(TEXT("electric_obsidian_folds"), ESearchCase::IgnoreCase))
	{
		return ObsidianFoldsMasterName;
	}
	return MasterMaterialName;
}

bool FVFXForgeTextureMaterialCompiler::CompileTextureArtifact(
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
	FString& OutErrorMessage)
{
	OutMasterMaterial = nullptr;
	OutMaterialInstance = nullptr;
	bOutMasterCreated = false;
	bOutMICreated = false;

	UTexture2D* BaseColorTex = ImportedByRole.FindRef(TEXT("base_color"));
	if (!BaseColorTex) BaseColorTex = ImportedByRole.FindRef(TEXT("beauty"));
	UTexture2D* PackedMasksTex = ImportedByRole.FindRef(TEXT("packed_masks"));
	UTexture2D* NormalTex = ImportedByRole.FindRef(TEXT("normal"));
	UTexture2D* FlowTex = ImportedByRole.FindRef(TEXT("flowmap"));
	if (!FlowTex) FlowTex = ImportedByRole.FindRef(TEXT("motion_vectors"));

	bool bCreatedFlowFallback = false;
	UTexture2D* DefaultFlow = FlowTex;
	if (!DefaultFlow)
	{
		DefaultFlow = FVFXForgeTextureArtifactConsumer::EnsureNeutralMotionVectorTexture(
			MasterFolder, Journal, bCreatedFlowFallback, OutErrorCode, OutErrorMessage);
		if (!DefaultFlow) return false;
		if (bCreatedFlowFallback) InOutPackagesToSave.AddUnique(DefaultFlow->GetOutermost());
	}

	bool bCreatedNormFallback = false;
	UTexture2D* DefaultNorm = NormalTex;
	if (!DefaultNorm)
	{
		DefaultNorm = FVFXForgeTextureArtifactConsumer::EnsureFlatNormalTexture(
			MasterFolder, Journal, bCreatedNormFallback, OutErrorCode, OutErrorMessage);
		if (!DefaultNorm) return false;
		if (bCreatedNormFallback) InOutPackagesToSave.AddUnique(DefaultNorm->GetOutermost());
	}

	UTexture2D* DefaultColor = BaseColorTex ? BaseColorTex : (PackedMasksTex ? PackedMasksTex : DefaultFlow);
	UTexture2D* DefaultMask = PackedMasksTex ? PackedMasksTex : DefaultFlow;

	const FString Recipe = IR.TextureExt.MaterialRecipe;
	if (Recipe.Equals(TEXT("two_phase_flow_v1"), ESearchCase::IgnoreCase))
	{
		OutMasterMaterial = EnsureTwoPhaseFlowMasterV1(
			MasterFolder, DefaultColor, DefaultFlow,
			Journal, bOutMasterCreated, OutErrorCode, OutErrorMessage);
	}
	else if (Recipe.Equals(TEXT("electric_obsidian_folds"), ESearchCase::IgnoreCase))
	{
		OutMasterMaterial = EnsureElectricObsidianFoldsMasterV1(
			MasterFolder, DefaultMask, DefaultNorm, DefaultFlow,
			Journal, bOutMasterCreated, OutErrorCode, OutErrorMessage);
	}
	else
	{
		OutMasterMaterial = EnsureProceduralTextureMasterV1(
			MasterFolder, DefaultColor, DefaultMask, DefaultNorm, DefaultFlow,
			Journal, bOutMasterCreated, OutErrorCode, OutErrorMessage);
	}

	if (!OutMasterMaterial)
	{
		return false;
	}
	if (bOutMasterCreated)
	{
		InOutPackagesToSave.AddUnique(OutMasterMaterial->GetOutermost());
	}

	const FString MIName = FString::Printf(TEXT("MI_%s"), *IR.AssetName);
	const FString MIPackageName = TargetFolder / MIName;
	const FString MIObjectPath = MIPackageName + TEXT(".") + MIName;

	UMaterialInstanceConstant* MI = FindObject<UMaterialInstanceConstant>(nullptr, *MIObjectPath);
	if (!MI && FPackageName::DoesPackageExist(MIPackageName))
	{
		MI = LoadObject<UMaterialInstanceConstant>(nullptr, *MIObjectPath);
	}
	bOutMICreated = (MI == nullptr);
	if (!MI)
	{
		UPackage* MIPkg = CreatePackage(*MIPackageName);
		if (!MIPkg)
		{
			OutErrorCode = TEXT("MI_PACKAGE_FAILED");
			OutErrorMessage = FString::Printf(TEXT("Could not create package %s."), *MIPackageName);
			return false;
		}
		MIPkg->MarkAsFullyLoaded();
		MI = NewObject<UMaterialInstanceConstant>(MIPkg, *MIName, RF_Public | RF_Standalone | RF_Transactional);
		if (!MI)
		{
			OutErrorCode = TEXT("MI_CREATE_FAILED");
			OutErrorMessage = TEXT("Could not allocate UMaterialInstanceConstant.");
			return false;
		}
		FAssetRegistryModule::AssetCreated(MI);
		Journal.TrackCreated(MI, /*bIsSharedMaster=*/false);
	}
	else
	{
		Journal.ReusedAssets.Add(MI->GetPathName());
	}

	// Rule 11 safe MI wiring
	MI->Modify();
	UMaterialEditingLibrary::SetMaterialInstanceParent(MI, OutMasterMaterial);
	if (BaseColorTex && HasTextureParamTex(MI, TEXT("BaseColorTexture")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceTextureParameterValue(MI, TEXT("BaseColorTexture"), BaseColorTex);
	}
	if (PackedMasksTex && HasTextureParamTex(MI, TEXT("PackedMasksTexture")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceTextureParameterValue(MI, TEXT("PackedMasksTexture"), PackedMasksTex);
	}
	if (NormalTex && HasTextureParamTex(MI, TEXT("NormalTexture")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceTextureParameterValue(MI, TEXT("NormalTexture"), NormalTex);
	}
	if (FlowTex && HasTextureParamTex(MI, TEXT("FlowMapTexture")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceTextureParameterValue(MI, TEXT("FlowMapTexture"), FlowTex);
	}
	if (HasScalarParamTex(MI, TEXT("UVTiling")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(MI, TEXT("UVTiling"), IR.TextureExt.DefaultUVTiling);
	}
	if (HasScalarParamTex(MI, TEXT("NormalStrength")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(MI, TEXT("NormalStrength"), IR.TextureExt.DefaultNormalStrength);
	}
	if (HasScalarParamTex(MI, TEXT("FlowDistortionStrength")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(MI, TEXT("FlowDistortionStrength"), IR.TextureExt.DefaultFlowDistortionStrength);
	}
	if (HasScalarParamTex(MI, TEXT("FlowSpeed")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(MI, TEXT("FlowSpeed"), IR.TextureExt.DefaultFlowSpeed);
	}
	if (HasScalarParamTex(MI, TEXT("SheenExponent")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(MI, TEXT("SheenExponent"), IR.TextureExt.SheenExponent);
	}
	if (HasScalarParamTex(MI, TEXT("SheenIntensity")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(MI, TEXT("SheenIntensity"), IR.TextureExt.SheenIntensity);
	}
	if (HasScalarParamTex(MI, TEXT("VeinSharpness")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(MI, TEXT("VeinSharpness"), IR.TextureExt.VeinSharpness);
	}
	if (HasScalarParamTex(MI, TEXT("EmissiveIntensity")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(MI, TEXT("EmissiveIntensity"), IR.TextureExt.EmissiveIntensity);
	}
	if (HasVectorParamTex(MI, TEXT("ChannelWeights")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceVectorParameterValue(MI, TEXT("ChannelWeights"), IR.TextureExt.DefaultChannelWeights);
	}
	if (HasVectorParamTex(MI, TEXT("EmissiveTint")))
	{
		UMaterialEditingLibrary::SetMaterialInstanceVectorParameterValue(MI, TEXT("EmissiveTint"), IR.TextureExt.DefaultEmissiveTint);
	}
	UMaterialEditingLibrary::UpdateMaterialInstance(MI);
	MI->PostEditChange();
	MI->GetOutermost()->MarkPackageDirty();
	InOutPackagesToSave.AddUnique(MI->GetOutermost());

	OutMaterialInstance = MI;
	return true;
}
