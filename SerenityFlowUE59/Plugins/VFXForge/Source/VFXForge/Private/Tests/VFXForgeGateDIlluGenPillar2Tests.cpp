#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "VFXForgeManifestConsumer.h"
#include "VFXForgeManifestIR.h"
#include "VFXForgeRenderVerifier.h"
#include "VFXForgeTextureFidelityVerifier.h"
#include "VFXForgeTextureMaterialCompiler.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/Texture2D.h"
#include "Factories/MaterialFactoryNew.h"
#include "Factories/TextureFactory.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionDivide.h"
#include "Materials/MaterialExpressionFrac.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSubtract.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/AutomationTest.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace VFXForgeGateDTest
{
bool WritePng16RGBA(const FString& Path, int32 Size, TFunctionRef<void(int32 X, int32 Y, uint16& R, uint16& G, uint16& B, uint16& A)> FillFn)
{
	IImageWrapperModule& Mod = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	TSharedPtr<IImageWrapper> Wrap = Mod.CreateImageWrapper(EImageFormat::PNG);
	if (!Wrap.IsValid()) return false;

	TArray<uint16> Raw;
	Raw.SetNumUninitialized(Size * Size * 4);
	for (int32 Y = 0; Y < Size; ++Y)
	{
		for (int32 X = 0; X < Size; ++X)
		{
			uint16 R = 0, G = 0, B = 0, A = 65535;
			FillFn(X, Y, R, G, B, A);
			const int32 Idx = (Y * Size + X) * 4;
			Raw[Idx + 0] = R;
			Raw[Idx + 1] = G;
			Raw[Idx + 2] = B;
			Raw[Idx + 3] = A;
		}
	}
	if (!Wrap->SetRaw(Raw.GetData(), Raw.Num() * sizeof(uint16), Size, Size, ERGBFormat::RGBA, 16)) return false;
	const TArray64<uint8>& Png = Wrap->GetCompressed(100);
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
	return FFileHelper::SaveArrayToFile(TArrayView<const uint8>(Png.GetData(), static_cast<int32>(Png.Num())), *Path);
}

TStrongObjectPtr<UTexture2D> ImportTransientTestTexture(
	const FString& PngPath,
	TextureCompressionSettings Comp,
	bool bSrgb,
	bool bWrap,
	bool bFlipGreen)
{
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *PngPath) || Bytes.IsEmpty()) return TStrongObjectPtr<UTexture2D>();
	UTextureFactory* Factory = NewObject<UTextureFactory>();
	Factory->CompressionSettings = Comp;
	Factory->MipGenSettings = TMGS_FromTextureGroup;
	Factory->LODGroup = TEXTUREGROUP_Effects;
	Factory->NoAlpha = false;
	Factory->bDeferCompression = false;
	Factory->bFlipNormalMapGreenChannel = bFlipGreen;

	const FName TexName = MakeUniqueObjectName(GetTransientPackage(), UTexture2D::StaticClass(), TEXT("T_GateDProbe"));
	const uint8* Buf = Bytes.GetData();
	TStrongObjectPtr<UTexture2D> Tex(Cast<UTexture2D>(Factory->FactoryCreateBinary(
		UTexture2D::StaticClass(), GetTransientPackage(), TexName, RF_Transient, nullptr, TEXT("png"), Buf, Buf + Bytes.Num(), GWarn)));
	if (!Tex.IsValid()) return TStrongObjectPtr<UTexture2D>();
	Tex->SRGB = bSrgb;
	Tex->CompressionSettings = Comp;
	Tex->AddressX = bWrap ? TA_Wrap : TA_Clamp;
	Tex->AddressY = bWrap ? TA_Wrap : TA_Clamp;
	Tex->bFlipGreenChannel = bFlipGreen;
	Tex->PostEditChange();
	FVFXForgeTextureFidelityVerifier::ForceTextureResident(Tex.Get());
	return Tex;
}

TStrongObjectPtr<UMaterial> CreateTransientMat()
{
	UMaterialFactoryNew* Factory = NewObject<UMaterialFactoryNew>();
	const FName MatName = MakeUniqueObjectName(GetTransientPackage(), UMaterial::StaticClass(), TEXT("M_GateDNegCtrl"));
	TStrongObjectPtr<UMaterial> Mat(Cast<UMaterial>(Factory->FactoryCreateNew(
		UMaterial::StaticClass(), GetTransientPackage(), MatName, RF_Transient, nullptr, GWarn)));
	if (Mat.IsValid())
	{
		Mat->MaterialDomain = MD_Surface;
		Mat->BlendMode = BLEND_Opaque;
		Mat->SetShadingModel(MSM_Unlit);
	}
	return Mat;
}

bool ComputeFileSha256(const FString& Path, FString& OutHex)
{
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *Path)) return false;
	return FVFXForgeManifestIR::ComputeBytesSha256(Bytes, OutHex);
}
} // namespace VFXForgeGateDTest

// ============================================================================
// Gate D.1 + D.3: Known Vectors, Channel Isolation & All 5 Negative Controls!
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeTextureFidelityNegativeControlsTest,
	"VFXForge.TextureFidelity.KnownVectorsChannelIsolationAndNegativeControls",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeTextureFidelityNegativeControlsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FString RHIName, Adapter;
	if (!FVFXForgeRenderVerifier::IsLiveHardwareRHIAvailable(RHIName, Adapter))
	{
		AddInfo(FString::Printf(TEXT("Skipping D3D12 TextureFidelity Negative Controls under RHI='%s'."), *RHIName));
		return true;
	}

	const FString TempDir = FPaths::ProjectSavedDir() / TEXT("Forge/GateD_NegCtrl_Tmp") / FGuid::NewGuid().ToString(EGuidFormats::Digits);
	constexpr int32 Sz = 256;

	// ---- NC1: 4-Quadrant Pure RGBA Isolation + A==0 RGB Preservation ----
	{
		const FString CleanQuadPng = TempDir / TEXT("quad_clean.png");
		const FString PremulBadPng = TempDir / TEXT("quad_premul_bad.png");
		const FString CrossTalkPng = TempDir / TEXT("quad_crosstalk.png");

		VFXForgeGateDTest::WritePng16RGBA(CleanQuadPng, Sz, [&](int32 X, int32 Y, uint16& R, uint16& G, uint16& B, uint16& A)
		{
			const bool bR = X >= Sz / 2, bB = Y >= Sz / 2;
			R = (!bR && !bB) ? 55000 : 0;
			G = (bR && !bB) ? 55000 : 0;
			B = (!bR && bB) ? 55000 : 0;
			A = (bR && bB) ? 55000 : 0; // Left/Top quadrants have A == 0 with RGB > 0.8!
		});
		// Bad texture: RGB crushed to 0 where A==0 (premultiplication destruction!)
		VFXForgeGateDTest::WritePng16RGBA(PremulBadPng, Sz, [&](int32 X, int32 Y, uint16& R, uint16& G, uint16& B, uint16& A)
		{
			const bool bR = X >= Sz / 2, bB = Y >= Sz / 2;
			R = 0; G = 0; B = 0;
			A = (bR && bB) ? 55000 : 0;
		});
		// Bad texture: R leaks into G quadrant!
		VFXForgeGateDTest::WritePng16RGBA(CrossTalkPng, Sz, [&](int32 X, int32 Y, uint16& R, uint16& G, uint16& B, uint16& A)
		{
			const bool bR = X >= Sz / 2, bB = Y >= Sz / 2;
			R = (!bR && !bB) ? 55000 : (bR && !bB ? 20000 : 0);
			G = (bR && !bB) ? 55000 : 0;
			B = (!bR && bB) ? 55000 : 0;
			A = (bR && bB) ? 55000 : 0;
		});

		TStrongObjectPtr<UTexture2D> CleanTex = VFXForgeGateDTest::ImportTransientTestTexture(CleanQuadPng, TC_BC7, false, true, false);
		TSharedPtr<FJsonObject> ResClean;
		TestTrue(TEXT("Clean 4-quadrant 16-bit RGBA passes GPU Fidelity & A==0 RGB preservation"),
			FVFXForgeTextureFidelityVerifier::VerifyPackedRGBAFidelity(CleanTex.Get(), CleanQuadPng, true, ResClean));

		TStrongObjectPtr<UTexture2D> PremulTex = VFXForgeGateDTest::ImportTransientTestTexture(PremulBadPng, TC_BC7, false, true, false);
		TSharedPtr<FJsonObject> ResPremul;
		TestFalse(TEXT("Premultiplied A==0 destroyed RGB fails closed"),
			FVFXForgeTextureFidelityVerifier::VerifyPackedRGBAFidelity(PremulTex.Get(), CleanQuadPng, false, ResPremul));
		if (ResPremul.IsValid())
		{
			TestEqual(TEXT("Error code == PACKED_ALPHA_LOST"), ResPremul->GetStringField(TEXT("error_code")), FString(TEXT("PACKED_ALPHA_LOST")));
		}

		TStrongObjectPtr<UTexture2D> LeakTex = VFXForgeGateDTest::ImportTransientTestTexture(CrossTalkPng, TC_BC7, false, true, false);
		TSharedPtr<FJsonObject> ResLeak;
		TestFalse(TEXT("Cross-talked RGBA fails closed"),
			FVFXForgeTextureFidelityVerifier::VerifyPackedRGBAFidelity(LeakTex.Get(), CrossTalkPng, true, ResLeak));
		if (ResLeak.IsValid())
		{
			TestEqual(TEXT("Error code == CHANNEL_CROSS_TALK_DETECTED"), ResLeak->GetStringField(TEXT("error_code")), FString(TEXT("CHANNEL_CROSS_TALK_DETECTED")));
		}
	}

	// ---- NC2: DirectX Normal Known-Vector Parity vs Double Green-Flip ----
	{
		const FString NormPng = TempDir / TEXT("dx_normal.png");
		VFXForgeGateDTest::WritePng16RGBA(NormPng, Sz, [&](int32 X, int32 Y, uint16& R, uint16& G, uint16& B, uint16& A)
		{
			const float U = static_cast<float>(X) / static_cast<float>(Sz);
			const float V = static_cast<float>(Y) / static_cast<float>(Sz);
			const float Nx = 0.55f * FMath::Sin(U * UE_TWO_PI);
			const float Ny = -0.55f * FMath::Cos(V * UE_TWO_PI);
			const float Nz = FMath::Sqrt(FMath::Max(0.05f, 1.0f - Nx * Nx - Ny * Ny));
			R = static_cast<uint16>(FMath::Clamp((Nx * 0.5f + 0.5f) * 65535.0f, 0.0f, 65535.0f));
			G = static_cast<uint16>(FMath::Clamp((Ny * 0.5f + 0.5f) * 65535.0f, 0.0f, 65535.0f));
			B = static_cast<uint16>(FMath::Clamp((Nz * 0.5f + 0.5f) * 65535.0f, 0.0f, 65535.0f));
			A = 65535;
		});

		TStrongObjectPtr<UTexture2D> GoodNorm = VFXForgeGateDTest::ImportTransientTestTexture(NormPng, TC_Normalmap, false, true, false);
		TSharedPtr<FJsonObject> ResGood;
		TestTrue(TEXT("DirectX Normal with bFlipGreenChannel=false passes P95 <= 3.0 deg"),
			FVFXForgeTextureFidelityVerifier::VerifyNormalMapFidelity(GoodNorm.Get(), NormPng, true, ResGood));

		// Negative control: double green flip!
		TStrongObjectPtr<UTexture2D> BadNorm = VFXForgeGateDTest::ImportTransientTestTexture(NormPng, TC_Normalmap, false, true, true);
		TSharedPtr<FJsonObject> ResBad;
		TestFalse(TEXT("Double-flipped DirectX Normal fails closed"),
			FVFXForgeTextureFidelityVerifier::VerifyNormalMapFidelity(BadNorm.Get(), NormPng, true, ResBad));
		if (ResBad.IsValid())
		{
			TestEqual(TEXT("Error code == NORMAL_DECODE_PARITY_FAILED"), ResBad->GetStringField(TEXT("error_code")), FString(TEXT("NORMAL_DECODE_PARITY_FAILED")));
		}
	}

	// ---- NC3: Periodic Multi-Mip Seam Continuity vs Clamped/Seamed Negative Control ----
	{
		const FString TilePng = TempDir / TEXT("periodic_clean.png");
		const FString SeamPng = TempDir / TEXT("non_periodic_seam.png");
		VFXForgeGateDTest::WritePng16RGBA(TilePng, Sz, [&](int32 X, int32 Y, uint16& R, uint16& G, uint16& B, uint16& A)
		{
			const float U = static_cast<float>(X) / static_cast<float>(Sz);
			const float V = static_cast<float>(Y) / static_cast<float>(Sz);
			const float W = 0.5f + 0.38f * FMath::Sin(U * UE_TWO_PI * 2.0f) * FMath::Cos(V * UE_TWO_PI * 2.0f);
			R = static_cast<uint16>(W * 65535.0f);
			G = static_cast<uint16>((1.0f - W) * 65535.0f);
			B = static_cast<uint16>((0.5f + 0.35f * FMath::Cos((U + V) * UE_TWO_PI)) * 65535.0f);
			A = 65535;
		});
		VFXForgeGateDTest::WritePng16RGBA(SeamPng, Sz, [&](int32 X, int32 Y, uint16& R, uint16& G, uint16& B, uint16& A)
		{
			const float U = static_cast<float>(X) / static_cast<float>(Sz);
			R = static_cast<uint16>(FMath::Clamp(0.10f + 0.80f * U, 0.0f, 1.0f) * 65535.0f);
			G = R; B = R; A = 65535;
		});

		TStrongObjectPtr<UTexture2D> CleanTile = VFXForgeGateDTest::ImportTransientTestTexture(TilePng, TC_BC7, false, true, false);
		TSharedPtr<FJsonObject> ResClean;
		TestTrue(TEXT("Seamless TA_Wrap passes Mip 0..5 GPU periodicity"),
			FVFXForgeTextureFidelityVerifier::VerifyPeriodicMipSeamFidelity(CleanTile.Get(), 5, ResClean));

		TStrongObjectPtr<UTexture2D> SeamTile = VFXForgeGateDTest::ImportTransientTestTexture(SeamPng, TC_BC7, false, true, false);
		TSharedPtr<FJsonObject> ResSeam;
		TestFalse(TEXT("Non-periodic ramp fails closed with PERIODIC_MIP_SEAM_DETECTED"),
			FVFXForgeTextureFidelityVerifier::VerifyPeriodicMipSeamFidelity(SeamTile.Get(), 5, ResSeam));
		if (ResSeam.IsValid())
		{
			TestEqual(TEXT("Error code == PERIODIC_MIP_SEAM_DETECTED"), ResSeam->GetStringField(TEXT("error_code")), FString(TEXT("PERIODIC_MIP_SEAM_DETECTED")));
		}
	}

	// ---- NC4: Flowmap Neutral Bias + Single-Phase TEMPORAL_PHASE_RESET_POP ----
	{
		const FString NeutralRefPng = TempDir / TEXT("flow_neutral.png");
		const FString BiasedFlowPng = TempDir / TEXT("flow_biased.png");
		VFXForgeGateDTest::WritePng16RGBA(NeutralRefPng, Sz, [](int32, int32, uint16& R, uint16& G, uint16& B, uint16& A)
		{
			R = 32768; G = 32768; B = 0; A = 65535;
		});
		VFXForgeGateDTest::WritePng16RGBA(BiasedFlowPng, Sz, [](int32, int32, uint16& R, uint16& G, uint16& B, uint16& A)
		{
			R = 40500; G = 32768; B = 0; A = 65535; // Strong +0.235 bias!
		});

		TStrongObjectPtr<UTexture2D> BiasedTex = VFXForgeGateDTest::ImportTransientTestTexture(BiasedFlowPng, TC_HDR, false, true, false);
		FVFXAdaptiveFormatOptions Opts;
		Opts.CandidateFormats = { TEXT("TC_HDR") };
		Opts.MaxDistortionStrength = 0.08f;
		Opts.bApplySelectedFormat = false;
		TSharedPtr<FJsonObject> ResBias;
		TestFalse(TEXT("Biased neutral flowmap fails closed with FLOWMAP_NEUTRAL_BIAS"),
			FVFXForgeTextureFidelityVerifier::EvaluateAdaptiveFormatCandidates(BiasedTex.Get(), NeutralRefPng, Opts, ResBias));
		if (ResBias.IsValid())
		{
			TestEqual(TEXT("Error code == FLOWMAP_NEUTRAL_BIAS"), ResBias->GetStringField(TEXT("error_code")), FString(TEXT("FLOWMAP_NEUTRAL_BIAS")));
		}

		// Single-phase frac(t) flow material MUST fail with TEMPORAL_PHASE_RESET_POP at t=0.99->1.01!
		const FString PatternPng = TempDir / TEXT("pattern_stripes.png");
		VFXForgeGateDTest::WritePng16RGBA(PatternPng, Sz, [&](int32 X, int32 Y, uint16& R, uint16& G, uint16& B, uint16& A)
		{
			const float U = static_cast<float>(X) / static_cast<float>(Sz);
			const float V = static_cast<float>(Y) / static_cast<float>(Sz);
			const float S = 0.5f + 0.45f * FMath::Sin(U * UE_TWO_PI * 4.0f) * FMath::Cos(V * UE_TWO_PI * 4.0f);
			R = G = B = static_cast<uint16>(S * 65535.0f);
			A = 65535;
		});
		TStrongObjectPtr<UTexture2D> PatTex = VFXForgeGateDTest::ImportTransientTestTexture(PatternPng, TC_BC7, false, true, false);
		TStrongObjectPtr<UMaterial> SinglePhaseMat = VFXForgeGateDTest::CreateTransientMat();
		if (SinglePhaseMat.IsValid() && PatTex.IsValid())
		{
			auto NE = [&](UClass* C, int32 X, int32 Y) { return UMaterialEditingLibrary::CreateMaterialExpression(SinglePhaseMat.Get(), C, X, Y); };
			UMaterialExpressionTextureCoordinate* TC = Cast<UMaterialExpressionTextureCoordinate>(NE(UMaterialExpressionTextureCoordinate::StaticClass(), -600, 0));
			UMaterialExpressionScalarParameter* TSec = Cast<UMaterialExpressionScalarParameter>(NE(UMaterialExpressionScalarParameter::StaticClass(), -600, 120));
			TSec->ParameterName = TEXT("TestTimeSeconds"); TSec->DefaultValue = 0.0f; TSec->ExpressionGUID = FGuid::NewGuid();
			UMaterialExpressionScalarParameter* Dist = Cast<UMaterialExpressionScalarParameter>(NE(UMaterialExpressionScalarParameter::StaticClass(), -600, 220));
			Dist->ParameterName = TEXT("FlowDistortionStrength"); Dist->DefaultValue = 0.15f; Dist->ExpressionGUID = FGuid::NewGuid();
			UMaterialExpressionFrac* Phase = Cast<UMaterialExpressionFrac>(NE(UMaterialExpressionFrac::StaticClass(), -440, 120));
			Phase->Input.Connect(0, TSec);
			UMaterialExpressionMultiply* Shift = Cast<UMaterialExpressionMultiply>(NE(UMaterialExpressionMultiply::StaticClass(), -300, 140));
			Shift->A.Connect(0, Phase); Shift->B.Connect(0, Dist);
			UMaterialExpressionSubtract* ShiftedUV = Cast<UMaterialExpressionSubtract>(NE(UMaterialExpressionSubtract::StaticClass(), -180, 40));
			ShiftedUV->A.Connect(0, TC); ShiftedUV->B.Connect(0, Shift);
			UMaterialExpressionTextureObjectParameter* Obj = Cast<UMaterialExpressionTextureObjectParameter>(NE(UMaterialExpressionTextureObjectParameter::StaticClass(), -300, -140));
			Obj->ParameterName = TEXT("PatTex"); Obj->Texture = PatTex.Get(); Obj->AutoSetSampleType(); Obj->ExpressionGUID = FGuid::NewGuid();
			UMaterialExpressionTextureSample* Samp = Cast<UMaterialExpressionTextureSample>(NE(UMaterialExpressionTextureSample::StaticClass(), -20, 0));
			Samp->TextureObject.Connect(0, Obj); Samp->SamplerType = Obj->SamplerType; Samp->SamplerSource = SSM_FromTextureAsset; Samp->Coordinates.Connect(0, ShiftedUV);
			UMaterialEditingLibrary::ConnectMaterialProperty(Samp, TEXT(""), MP_EmissiveColor);
			SinglePhaseMat->PreEditChange(nullptr); SinglePhaseMat->PostEditChange(); SinglePhaseMat->EnsureIsComplete();

			FVFXSemanticOracleOptions SemOpts;
			SemOpts.bCheckTwoPhaseTemporalContinuity = true;
			SemOpts.FlowDistortionProbe = 0.15f;
			TSharedPtr<FJsonObject> ResPop;
			TestFalse(TEXT("Single-phase frac(t) flow MUST fail with TEMPORAL_PHASE_RESET_POP"),
				FVFXForgeRenderVerifier::VerifyProceduralMaterialSemantics(SinglePhaseMat.Get(), SemOpts, ResPop));
			if (ResPop.IsValid())
			{
				TestEqual(TEXT("Error code == TEMPORAL_PHASE_RESET_POP"), ResPop->GetStringField(TEXT("error_code")), FString(TEXT("TEMPORAL_PHASE_RESET_POP")));
			}
		}

		// ---- NC5: Wrong-Direction UVTiling (divides UV -> lower frequency) -> PARAMETER_RESPONSE_WRONG_DIRECTION ----
		TStrongObjectPtr<UMaterial> WrongTileMat = VFXForgeGateDTest::CreateTransientMat();
		if (WrongTileMat.IsValid() && PatTex.IsValid())
		{
			auto NE = [&](UClass* C, int32 X, int32 Y) { return UMaterialEditingLibrary::CreateMaterialExpression(WrongTileMat.Get(), C, X, Y); };
			UMaterialExpressionTextureCoordinate* TC = Cast<UMaterialExpressionTextureCoordinate>(NE(UMaterialExpressionTextureCoordinate::StaticClass(), -500, 0));
			UMaterialExpressionScalarParameter* TileP = Cast<UMaterialExpressionScalarParameter>(NE(UMaterialExpressionScalarParameter::StaticClass(), -500, 120));
			TileP->ParameterName = TEXT("UVTiling"); TileP->DefaultValue = 1.0f; TileP->ExpressionGUID = FGuid::NewGuid();
			UMaterialExpressionDivide* DivUV = Cast<UMaterialExpressionDivide>(NE(UMaterialExpressionDivide::StaticClass(), -320, 40));
			DivUV->A.Connect(0, TC); DivUV->B.Connect(0, TileP); // BUG: divides instead of multiplies!
			UMaterialExpressionTextureObjectParameter* Obj = Cast<UMaterialExpressionTextureObjectParameter>(NE(UMaterialExpressionTextureObjectParameter::StaticClass(), -320, -140));
			Obj->ParameterName = TEXT("PatTex"); Obj->Texture = PatTex.Get(); Obj->AutoSetSampleType(); Obj->ExpressionGUID = FGuid::NewGuid();
			UMaterialExpressionTextureSample* Samp = Cast<UMaterialExpressionTextureSample>(NE(UMaterialExpressionTextureSample::StaticClass(), -80, 0));
			Samp->TextureObject.Connect(0, Obj); Samp->SamplerType = Obj->SamplerType; Samp->SamplerSource = SSM_FromTextureAsset; Samp->Coordinates.Connect(0, DivUV);
			UMaterialEditingLibrary::ConnectMaterialProperty(Samp, TEXT(""), MP_EmissiveColor);
			WrongTileMat->PreEditChange(nullptr); WrongTileMat->PostEditChange(); WrongTileMat->EnsureIsComplete();

			FVFXSemanticOracleOptions SemOpts;
			SemOpts.bCheckUVTilingFrequency = true;
			TSharedPtr<FJsonObject> ResWrong;
			TestFalse(TEXT("Dividing UVTiling fails with PARAMETER_RESPONSE_WRONG_DIRECTION"),
				FVFXForgeRenderVerifier::VerifyProceduralMaterialSemantics(WrongTileMat.Get(), SemOpts, ResWrong));
			if (ResWrong.IsValid())
			{
				TestEqual(TEXT("Error code == PARAMETER_RESPONSE_WRONG_DIRECTION"), ResWrong->GetStringField(TEXT("error_code")), FString(TEXT("PARAMETER_RESPONSE_WRONG_DIRECTION")));
			}
		}

		// ---- NC5b: Cross-Coupled ChannelWeights (ignores quadrant isolation -> emits uniform color across all 4 quadrants) -> PARAMETER_UNEXPECTED_CROSS_COUPLING ----
		TStrongObjectPtr<UMaterial> CrossMat = VFXForgeGateDTest::CreateTransientMat();
		if (CrossMat.IsValid() && PatTex.IsValid())
		{
			auto NE = [&](UClass* C, int32 X, int32 Y) { return UMaterialEditingLibrary::CreateMaterialExpression(CrossMat.Get(), C, X, Y); };
			UMaterialExpressionVectorParameter* CW = Cast<UMaterialExpressionVectorParameter>(NE(UMaterialExpressionVectorParameter::StaticClass(), -300, 120));
			CW->ParameterName = TEXT("ChannelWeights"); CW->DefaultValue = FLinearColor(1, 0, 0, 0); CW->ExpressionGUID = FGuid::NewGuid();
			UMaterialExpressionTextureObjectParameter* Obj = Cast<UMaterialExpressionTextureObjectParameter>(NE(UMaterialExpressionTextureObjectParameter::StaticClass(), -300, -140));
			Obj->ParameterName = TEXT("PatTex"); Obj->Texture = PatTex.Get(); Obj->AutoSetSampleType(); Obj->ExpressionGUID = FGuid::NewGuid();
			UMaterialExpressionTextureSample* Samp = Cast<UMaterialExpressionTextureSample>(NE(UMaterialExpressionTextureSample::StaticClass(), -100, -40));
			Samp->TextureObject.Connect(0, Obj); Samp->SamplerType = Obj->SamplerType; Samp->SamplerSource = SSM_FromTextureAsset;
			UMaterialEditingLibrary::ConnectMaterialProperty(Samp, TEXT(""), MP_EmissiveColor);
			CrossMat->PreEditChange(nullptr); CrossMat->PostEditChange(); CrossMat->EnsureIsComplete();

			FVFXSemanticOracleOptions SemOpts;
			SemOpts.bCheckChannelWeightsIsolation = true;
			TSharedPtr<FJsonObject> ResCross;
			TestFalse(TEXT("Cross-coupled ChannelWeights fails with PARAMETER_UNEXPECTED_CROSS_COUPLING"),
				FVFXForgeRenderVerifier::VerifyProceduralMaterialSemantics(CrossMat.Get(), SemOpts, ResCross));
			if (ResCross.IsValid())
			{
				TestEqual(TEXT("Error code == PARAMETER_UNEXPECTED_CROSS_COUPLING"), ResCross->GetStringField(TEXT("error_code")), FString(TEXT("PARAMETER_UNEXPECTED_CROSS_COUPLING")));
			}
		}
	}

	IFileManager::Get().DeleteDirectory(*TempDir, false, true);
	return true;
}

// ============================================================================
// Gate D.1: Adaptive Precision-Budget Optimizer (Low-Distortion BC5/BC7 vs High-Distortion Float16!)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeAdaptiveFormatOptimizerTest,
	"VFXForge.TextureFidelity.AdaptiveFormatOptimizerPrecisionBudget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeAdaptiveFormatOptimizerTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FString RHIName, Adapter;
	if (!FVFXForgeRenderVerifier::IsLiveHardwareRHIAvailable(RHIName, Adapter))
	{
		AddInfo(FString::Printf(TEXT("Skipping AdaptiveFormatOptimizer under RHI='%s'."), *RHIName));
		return true;
	}

	const FString TempDir = FPaths::ProjectSavedDir() / TEXT("Forge/GateD_Adaptive_Tmp") / FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString FlowPng = TempDir / TEXT("curl_flow16.png");
	constexpr int32 Sz = 512;
	VFXForgeGateDTest::WritePng16RGBA(FlowPng, Sz, [&](int32 X, int32 Y, uint16& R, uint16& G, uint16& B, uint16& A)
	{
		const float U = static_cast<float>(X) / static_cast<float>(Sz);
		const float V = static_cast<float>(Y) / static_cast<float>(Sz);
		const float Fx = 0.65f * FMath::Sin(U * UE_TWO_PI) * FMath::Cos(V * UE_TWO_PI);
		const float Fy = -0.65f * FMath::Cos(U * UE_TWO_PI) * FMath::Sin(V * UE_TWO_PI);
		R = static_cast<uint16>(FMath::Clamp((Fx * 0.5f + 0.5f) * 65535.0f, 0.0f, 65535.0f));
		G = static_cast<uint16>(FMath::Clamp((Fy * 0.5f + 0.5f) * 65535.0f, 0.0f, 65535.0f));
		B = 0;
		A = 65535;
	});

	TStrongObjectPtr<UTexture2D> FlowTex = VFXForgeGateDTest::ImportTransientTestTexture(FlowPng, TC_HDR, false, true, false);
	if (!TestNotNull(TEXT("Flow texture imported"), FlowTex.Get())) return false;

	// Case 1: Moderate distortion (0.04) -> Optimizer picks 1-byte/px compressed format (PF_BC5 or PF_BC7), saving ~87.5% VRAM!
	{
		FVFXAdaptiveFormatOptions Opts;
		Opts.CandidateFormats = { TEXT("TC_Normalmap"), TEXT("TC_BC7"), TEXT("TC_HDR") };
		Opts.MaxDistortionStrength = 0.04f;
		Opts.bApplySelectedFormat = true;
		TSharedPtr<FJsonObject> ResLow;
		TestTrue(TEXT("Adaptive Optimizer succeeds at MaxDistortion=0.04"),
			FVFXForgeTextureFidelityVerifier::EvaluateAdaptiveFormatCandidates(FlowTex.Get(), FlowPng, Opts, ResLow));
		if (ResLow.IsValid())
		{
			const FString SelectedFmt = ResLow->GetStringField(TEXT("selected_platform_format"));
			const bool bIsCompressed = (SelectedFmt == TEXT("BC5") || SelectedFmt == TEXT("BC7"));
			TestTrue(FString::Printf(TEXT("Selected low-VRAM compressed format (got %s)"), *SelectedFmt), bIsCompressed);
			AddInfo(FString::Printf(TEXT("[ADAPTIVE_LOW] selected=%s vram=%.3f MiB p95=%.4f px"),
				*SelectedFmt, ResLow->GetNumberField(TEXT("selected_vram_mib")), ResLow->GetNumberField(TEXT("selected_p95_texel_err"))));
		}
	}

	// Case 2: Extreme precision demand (0.50 distortion -> 8-bit step = 2.0 texels > 0.5 limit) -> auto-promotes to PF_FloatRGBA!
	{
		FVFXAdaptiveFormatOptions Opts;
		Opts.CandidateFormats = { TEXT("TC_Normalmap"), TEXT("TC_BC7"), TEXT("TC_HDR") };
		Opts.MaxDistortionStrength = 0.50f;
		Opts.MaxP95TexelError = 0.50;
		Opts.bApplySelectedFormat = true;
		TSharedPtr<FJsonObject> ResHigh;
		TestTrue(TEXT("Adaptive Optimizer promotes to FloatRGBA at MaxDistortion=0.50"),
			FVFXForgeTextureFidelityVerifier::EvaluateAdaptiveFormatCandidates(FlowTex.Get(), FlowPng, Opts, ResHigh));
		if (ResHigh.IsValid())
		{
			const FString SelectedFmt = ResHigh->GetStringField(TEXT("selected_platform_format"));
			TestEqual(TEXT("Extreme precision selects FloatRGBA"), SelectedFmt, FString(TEXT("FloatRGBA")));
			AddInfo(FString::Printf(TEXT("[ADAPTIVE_HIGH] selected=%s vram=%.3f MiB p95=%.4f px"),
				*SelectedFmt, ResHigh->GetNumberField(TEXT("selected_vram_mib")), ResHigh->GetNumberField(TEXT("selected_p95_texel_err"))));
		}
	}

	IFileManager::Get().DeleteDirectory(*TempDir, false, true);
	return true;
}

// ============================================================================
// Gate D.4: Full Live IlluGen 1.2.1 Golden Pillar #2 Suite (I01..I05 on D3D12_SM6 + L5!)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeIlluGenPillar2GoldenD3D12Test,
	"VFXForge.IlluGenPillar2.GoldenFixturesI01ToI05LiveD3D12",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeIlluGenPillar2GoldenD3D12Test::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FString RHIName, Adapter;
	if (!FVFXForgeRenderVerifier::IsLiveHardwareRHIAvailable(RHIName, Adapter))
	{
		AddInfo(FString::Printf(TEXT("Skipping Live IlluGen Pillar #2 D3D12 suite under RHI='%s'."), *RHIName));
		return true;
	}

	const FString IndexPath = TEXT("D:/03_TechArt/Illugen MCP/projects/golden_pillar2_v16/golden_pillar2_manifests_index.json");
	FString IndexText;
	if (!TestTrue(TEXT("Read golden_pillar2_manifests_index.json"), FFileHelper::LoadFileToString(IndexText, *IndexPath)))
	{
		return false;
	}
	TSharedPtr<FJsonObject> IndexObj;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(IndexText);
	if (!TestTrue(TEXT("Parse Pillar 2 index JSON"), FJsonSerializer::Deserialize(Reader, IndexObj) && IndexObj.IsValid()))
	{
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* Fixtures = nullptr;
	if (!TestTrue(TEXT("Pillar 2 index has 5 fixtures"), IndexObj->TryGetArrayField(TEXT("fixtures"), Fixtures) && Fixtures && Fixtures->Num() == 5))
	{
		return false;
	}

	const FString MasterFolder = TEXT("/Game/VFXForge/IlluGenPillar2/MasterMaterials");
	const FString OutReportDir = TEXT("D:/03_TechArt/Illugen MCP/reports/golden_pillar2_v16");
	const FString OutSheetPng = OutReportDir / TEXT("UE58_D3D12_IlluGen_Pillar2_Sheet.png");
	const FString OutReceiptJson = OutReportDir / TEXT("illugen_d3d12_pillar2_receipt.json");

	constexpr int32 TileSz = 256;
	constexpr int32 SheetCols = 4;
	TArray<TArray<FLinearColor>> SheetTiles;
	TArray<bool> RowPassFlags;
	TArray<TSharedPtr<FJsonValue>> FixtureResults;
	bool bAllFixturesOk = true;

	for (int32 RowIdx = 0; RowIdx < Fixtures->Num(); ++RowIdx)
	{
		const TSharedPtr<FJsonObject> Entry = (*Fixtures)[RowIdx]->AsObject();
		const FString FixtureId = Entry->GetStringField(TEXT("fixture_id"));
		const FString ManifestPath = Entry->GetStringField(TEXT("manifest_path"));
		const FString Recipe = Entry->GetStringField(TEXT("material_recipe"));
		const FString TargetFolder = FString::Printf(TEXT("/Game/VFXForge/IlluGenPillar2/%s"), *FixtureId);

		// 1. Pre-consume producer manifest SHA-256 (immutability guard!)
		FString PreSha;
		TestTrue(FString::Printf(TEXT("[%s] Hash pre-consume manifest"), *FixtureId), VFXForgeGateDTest::ComputeFileSha256(ManifestPath, PreSha));

		// 2. Consume via VFXAssets.consume_vfx_asset_manifest
		TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
		Req->SetStringField(TEXT("manifest_path"), ManifestPath);
		Req->SetStringField(TEXT("target_folder"), TargetFolder);
		Req->SetStringField(TEXT("master_material_folder"), MasterFolder);
		Req->SetBoolField(TEXT("save_assets"), true);

		TSharedPtr<FJsonObject> ConsumeRes;
		const bool bConsumed = FVFXForgeManifestConsumer::ConsumeManifest(Req, ConsumeRes);
		TestTrue(FString::Printf(TEXT("[%s] Consumed cleanly"), *FixtureId), bConsumed);
		if (!bConsumed)
		{
			if (ConsumeRes.IsValid()) AddError(FString::Printf(TEXT("[%s] %s"), *FixtureId, *ConsumeRes->GetStringField(TEXT("error_message"))));
			bAllFixturesOk = false;
			RowPassFlags.Add(false);
			for (int32 c = 0; c < SheetCols; ++c) SheetTiles.AddDefaulted();
			continue;
		}

		// 3. Verify Producer Manifest Immutability + Consumer Receipt exists
		FString PostSha;
		VFXForgeGateDTest::ComputeFileSha256(ManifestPath, PostSha);
		const bool bImmutableOk = PreSha.Equals(PostSha, ESearchCase::IgnoreCase);
		TestTrue(FString::Printf(TEXT("[%s] Producer manifest byte-for-byte immutable"), *FixtureId), bImmutableOk);

		const FString ConsumerReceiptPath = ConsumeRes->GetStringField(TEXT("consumer_receipt_path"));
		TestTrue(FString::Printf(TEXT("[%s] Consumer receipt written"), *FixtureId), IFileManager::Get().FileExists(*ConsumerReceiptPath));

		// 4. L5 Save/Reload MI & Master Material from disk
		const FString MIPath = ConsumeRes->GetStringField(TEXT("material_instance_path"));
		const FString MasterPath = ConsumeRes->GetStringField(TEXT("master_material_path"));
		UPackage* ReloadPkg = LoadPackage(nullptr, *FPackageName::ObjectPathToPackageName(MIPath), LOAD_None);
		UMaterialInstanceConstant* MI = ReloadPkg ? LoadObject<UMaterialInstanceConstant>(nullptr, *MIPath) : nullptr;
		UMaterial* MasterMat = LoadObject<UMaterial>(nullptr, *MasterPath);
		TestNotNull(FString::Printf(TEXT("[%s] L5 Reloaded MI"), *FixtureId), MI);
		TestNotNull(FString::Printf(TEXT("[%s] L5 Reloaded Master"), *FixtureId), MasterMat);

		const TSharedPtr<FJsonObject> TexMap = ConsumeRes->GetObjectField(TEXT("imported_textures"));
		auto LoadRoleTex = [&](const FString& Role) -> UTexture2D*
		{
			if (!TexMap.IsValid() || !TexMap->HasTypedField<EJson::Object>(Role)) return nullptr;
			const FString P = TexMap->GetObjectField(Role)->GetStringField(TEXT("asset_path"));
			return LoadObject<UTexture2D>(nullptr, *P);
		};

		// 5. Run Fixture-Specific D1 GPU Fidelity & D3 Semantic Oracles + Capture 4 Contact-Sheet Tiles!
		bool bFixOk = bImmutableOk && (MI != nullptr) && (MasterMat != nullptr);
		TSharedRef<FJsonObject> FidelityRec = MakeShared<FJsonObject>();
		TSharedPtr<FJsonObject> SemanticRec;

		if (FixtureId == TEXT("I01_PackedSilkRGBA"))
		{
			UTexture2D* MaskTex = LoadRoleTex(TEXT("packed_masks"));
			const FString SrcPng = FPaths::GetPath(ManifestPath) / TEXT("I01_PackedSilkRGBA_Masks.png");
			TSharedPtr<FJsonObject> R;
			const bool bOk = FVFXForgeTextureFidelityVerifier::VerifyPackedRGBAFidelity(MaskTex, SrcPng, false, R);
			TestTrue(TEXT("[I01] Packed RGBA GPU Fidelity (P95<=0.02, A==0 RGB preserved)"), bOk);
			if (R.IsValid()) FidelityRec->SetObjectField(TEXT("packed_rgba"), R.ToSharedRef());
			if (!bOk) bFixOk = false;

			// 4 tiles: R, G, B, A channel views!
			const FLinearColor W[4] = { {1,0,0,0}, {0,1,0,0}, {0,0,1,0}, {0,0,0,1} };
			for (int32 c = 0; c < 4; ++c)
			{
				TArray<FLinearColor> Tile;
				FVFXForgeRenderVerifier::CaptureMaterialLinear2D(MI, { {TEXT("UVTiling"), 1.0f} }, { {TEXT("ChannelWeights"), W[c]} }, TileSz, Tile);
				SheetTiles.Add(MoveTemp(Tile));
			}
		}
		else if (FixtureId == TEXT("I02_DirectXWaveNormal"))
		{
			UTexture2D* NormTex = LoadRoleTex(TEXT("normal"));
			const FString SrcPng = FPaths::GetPath(ManifestPath) / TEXT("I02_DirectXWaveNormal_Normal.png");
			TSharedPtr<FJsonObject> R;
			const bool bOk = FVFXForgeTextureFidelityVerifier::VerifyNormalMapFidelity(NormTex, SrcPng, true, R);
			TestTrue(TEXT("[I02] DirectX Normal GPU Angular Parity (P95 <= 3.0 deg)"), bOk);
			if (R.IsValid()) FidelityRec->SetObjectField(TEXT("normal"), R.ToSharedRef());
			if (!bOk) bFixOk = false;

			// 4 tiles: NormalStrength = 0.0, 1.0, 2.0, 3.0
			const float Strs[4] = { 0.0f, 1.0f, 2.0f, 3.0f };
			for (int32 c = 0; c < 4; ++c)
			{
				TArray<FLinearColor> Tile;
				FVFXForgeRenderVerifier::CaptureMaterialLinear2D(MI, { {TEXT("NormalStrength"), Strs[c]} }, {}, TileSz, Tile);
				SheetTiles.Add(MoveTemp(Tile));
			}
		}
		else if (FixtureId == TEXT("I03_SeamlessPeriodicTile"))
		{
			UTexture2D* ColTex = LoadRoleTex(TEXT("base_color"));
			TSharedPtr<FJsonObject> R;
			const bool bOk = FVFXForgeTextureFidelityVerifier::VerifyPeriodicMipSeamFidelity(ColTex, 5, R);
			TestTrue(TEXT("[I03] Periodic Mip 0..5 GPU Continuity"), bOk);
			if (R.IsValid()) FidelityRec->SetObjectField(TEXT("periodic_mip"), R.ToSharedRef());
			if (!bOk) bFixOk = false;

			FVFXSemanticOracleOptions SemOpts;
			SemOpts.bCheckUVTilingFrequency = true;
			const bool bSemOk = FVFXForgeRenderVerifier::VerifyProceduralMaterialSemantics(MI, SemOpts, SemanticRec);
			TestTrue(TEXT("[I03] UVTiling 1->2 spatial frequency increase"), bSemOk);
			if (!bSemOk) bFixOk = false;

			// 4 tiles: UVTiling = 1.0, 1.5, 2.0, 3.0
			const float Tilings[4] = { 1.0f, 1.5f, 2.0f, 3.0f };
			for (int32 c = 0; c < 4; ++c)
			{
				TArray<FLinearColor> Tile;
				FVFXForgeRenderVerifier::CaptureMaterialLinear2D(MI, { {TEXT("UVTiling"), Tilings[c]} }, {}, TileSz, Tile);
				SheetTiles.Add(MoveTemp(Tile));
			}
		}
		else if (FixtureId == TEXT("I04_PrecisionFlowmap"))
		{
			TestTrue(TEXT("[I04] M_VFX_TwoPhaseFlow_V1 has bHasPixelAnimation == true"), MasterMat && MasterMat->bHasPixelAnimation != 0);
			UTexture2D* FlowTex = LoadRoleTex(TEXT("flowmap"));
			const FString SrcPng = FPaths::GetPath(ManifestPath) / TEXT("I04_PrecisionFlowmap_Flow.png");
			TSharedPtr<FJsonObject> R;
			FVFXAdaptiveFormatOptions Opts;
			Opts.CandidateFormats = { TEXT("TC_BC7"), TEXT("TC_HDR") };
			Opts.MaxDistortionStrength = 0.06f;
			Opts.bApplySelectedFormat = false;
			const bool bOk = FVFXForgeTextureFidelityVerifier::EvaluateAdaptiveFormatCandidates(FlowTex, SrcPng, Opts, R);
			TestTrue(TEXT("[I04] Adaptive Flowmap GPU Fidelity passes"), bOk);
			if (R.IsValid()) FidelityRec->SetObjectField(TEXT("flowmap_adaptive"), R.ToSharedRef());
			if (!bOk) bFixOk = false;

			FVFXSemanticOracleOptions SemOpts;
			SemOpts.bCheckUVTilingFrequency = true;
			SemOpts.bCheckFlowDistortionShift = true;
			SemOpts.bCheckTwoPhaseTemporalContinuity = true;
			SemOpts.FlowSpeed = 1.0f;
			SemOpts.FlowDistortionProbe = 0.12f;
			const bool bSemOk = FVFXForgeRenderVerifier::VerifyProceduralMaterialSemantics(MI, SemOpts, SemanticRec);
			TestTrue(TEXT("[I04] Two-Phase Flow temporal continuity & advection (0 wrap pop)"), bSemOk);
			if (!bSemOk) bFixOk = false;

			// 4 tiles: t = 0.0, 0.25, 0.49, 0.99 (showing smooth seamless cycle)
			const float Ts[4] = { 0.0f, 0.25f, 0.49f, 0.99f };
			for (int32 c = 0; c < 4; ++c)
			{
				TArray<FLinearColor> Tile;
				FVFXForgeRenderVerifier::CaptureMaterialLinear2D(
					MI,
					{ {TEXT("UseTestTimeOverride"), 1.0f}, {TEXT("TestTimeSeconds"), Ts[c]}, {TEXT("FlowSpeed"), 1.0f}, {TEXT("FlowDistortionStrength"), 0.12f} },
					{}, TileSz, Tile);
				SheetTiles.Add(MoveTemp(Tile));
			}
		}
		else // I05_ElectricObsidianFolds (Hero AAA Recipe!)
		{
			TestTrue(TEXT("[I05] M_VFX_ElectricObsidianFolds_V1 has bHasPixelAnimation == true"), MasterMat && MasterMat->bHasPixelAnimation != 0);
			// Verify <= 8 Texture Samples and 0 Custom HLSL nodes!
			int32 SampleCount = 0;
			int32 CustomHlslCount = 0;
			if (MasterMat)
			{
				for (UMaterialExpression* Expr : MasterMat->GetExpressions())
				{
					if (Cast<UMaterialExpressionTextureSample>(Expr)) SampleCount++;
					if (Cast<UMaterialExpressionCustom>(Expr)) CustomHlslCount++;
				}
			}
			TestTrue(FString::Printf(TEXT("[I05] TextureSample count (%d) <= 8"), SampleCount), SampleCount > 0 && SampleCount <= 8);
			TestEqual(TEXT("[I05] Custom HLSL node count == 0"), CustomHlslCount, 0);

			UTexture2D* MaskTex = LoadRoleTex(TEXT("packed_masks"));
			UTexture2D* NormTex = LoadRoleTex(TEXT("normal"));
			const FString MaskPng = FPaths::GetPath(ManifestPath) / TEXT("I05_ElectricObsidianFolds_Masks.png");
			const FString NormPng = FPaths::GetPath(ManifestPath) / TEXT("I05_ElectricObsidianFolds_Normal.png");
			TSharedPtr<FJsonObject> RM, RN;
			const bool bMOk = FVFXForgeTextureFidelityVerifier::VerifyPackedRGBAFidelity(MaskTex, MaskPng, false, RM);
			const bool bNOk = FVFXForgeTextureFidelityVerifier::VerifyNormalMapFidelity(NormTex, NormPng, true, RN);
			TestTrue(TEXT("[I05] Hero PackedMasks GPU Fidelity"), bMOk);
			TestTrue(TEXT("[I05] Hero DirectX WaveNormal GPU Fidelity (P95 <= 3.0 deg)"), bNOk);
			if (RM.IsValid()) FidelityRec->SetObjectField(TEXT("packed_masks"), RM.ToSharedRef());
			if (RN.IsValid()) FidelityRec->SetObjectField(TEXT("normal"), RN.ToSharedRef());
			FidelityRec->SetNumberField(TEXT("master_texture_sample_count"), SampleCount);
			FidelityRec->SetNumberField(TEXT("master_custom_hlsl_count"), CustomHlslCount);
			if (!bMOk || !bNOk || SampleCount > 8 || CustomHlslCount != 0) bFixOk = false;

			FVFXSemanticOracleOptions SemOpts;
			SemOpts.bCheckUVTilingFrequency = true;
			SemOpts.bCheckNormalStrengthDirectional = true;
			SemOpts.bCheckFlowDistortionShift = true;
			SemOpts.bCheckTwoPhaseTemporalContinuity = true;
			SemOpts.FlowSpeed = 1.0f;
			SemOpts.FlowDistortionProbe = 0.10f;
			const bool bSemOk = FVFXForgeRenderVerifier::VerifyProceduralMaterialSemantics(MI, SemOpts, SemanticRec);
			TestTrue(TEXT("[I05] Hero Semantic Oracles (UVTiling, NormalStrength, FlowAdvection, TwoPhase)"), bSemOk);
			if (!bSemOk) bFixOk = false;

			// 4 Hero Render Tiles: (0) Base Obsidian+Veins, (1) Oblique Sheen +X (NormalStr=2.5), (2) Tiling 2x + Flow t=0.35, (3) Pure Electric Veins Isolation (B=1.5)
			{
				TArray<FLinearColor> T0, T1, T2, T3;
				FVFXForgeRenderVerifier::CaptureMaterialLinear2D(MI, { {TEXT("UseTestTimeOverride"), 1.0f}, {TEXT("TestTimeSeconds"), 0.0f} }, {}, TileSz, T0);
				FVFXForgeRenderVerifier::CaptureMaterialLinear2D(MI, { {TEXT("UseTestTimeOverride"), 1.0f}, {TEXT("TestTimeSeconds"), 0.15f}, {TEXT("NormalStrength"), 2.5f} }, { {TEXT("SheenLightDir"), FLinearColor(0.8f, 0.2f, 0.55f, 0.0f)} }, TileSz, T1);
				FVFXForgeRenderVerifier::CaptureMaterialLinear2D(MI, { {TEXT("UseTestTimeOverride"), 1.0f}, {TEXT("TestTimeSeconds"), 0.35f}, {TEXT("UVTiling"), 2.0f}, {TEXT("FlowDistortionStrength"), 0.10f} }, {}, TileSz, T2);
				FVFXForgeRenderVerifier::CaptureMaterialLinear2D(MI, { {TEXT("UseTestTimeOverride"), 1.0f}, {TEXT("TestTimeSeconds"), 0.0f}, {TEXT("EmissiveIntensity"), 3.0f} }, { {TEXT("ChannelWeights"), FLinearColor(0.0f, 0.0f, 1.5f, 0.0f)} }, TileSz, T3);
				SheetTiles.Add(MoveTemp(T0));
				SheetTiles.Add(MoveTemp(T1));
				SheetTiles.Add(MoveTemp(T2));
				SheetTiles.Add(MoveTemp(T3));
			}
		}

		RowPassFlags.Add(bFixOk);
		if (!bFixOk) bAllFixturesOk = false;

		TSharedRef<FJsonObject> FRec = MakeShared<FJsonObject>();
		FRec->SetStringField(TEXT("fixture_id"), FixtureId);
		FRec->SetStringField(TEXT("material_recipe"), Recipe);
		FRec->SetBoolField(TEXT("passed"), bFixOk);
		FRec->SetBoolField(TEXT("producer_manifest_immutable"), bImmutableOk);
		FRec->SetStringField(TEXT("manifest_sha256"), PreSha);
		FRec->SetStringField(TEXT("consumer_receipt_path"), ConsumerReceiptPath);
		FRec->SetObjectField(TEXT("consume_receipt"), ConsumeRes.ToSharedRef());
		FRec->SetObjectField(TEXT("gpu_fidelity"), FidelityRec);
		if (SemanticRec.IsValid()) FRec->SetObjectField(TEXT("semantic_verification"), SemanticRec.ToSharedRef());
		FixtureResults.Add(MakeShared<FJsonValueObject>(FRec));
	}

	const bool bSheetSaved = FVFXForgeRenderVerifier::SaveContactSheetFromLinearTiles(
		OutSheetPng, SheetTiles, RowPassFlags, Fixtures->Num(), SheetCols, TileSz);
	TestTrue(TEXT("Saved UE58_D3D12_IlluGen_Pillar2_Sheet.png"), bSheetSaved);
	if (!bSheetSaved) bAllFixturesOk = false;

	TSharedRef<FJsonObject> Summary = MakeShared<FJsonObject>();
	Summary->SetBoolField(TEXT("success"), bAllFixturesOk);
	Summary->SetStringField(TEXT("evidence_level"), bAllFixturesOk ? TEXT("L4_LIVE_D3D12_PILLAR2_VERIFIED") : TEXT("L4_PILLAR2_FAILED"));
	Summary->SetStringField(TEXT("rhi_name"), RHIName);
	Summary->SetStringField(TEXT("adapter_name"), Adapter);
	Summary->SetStringField(TEXT("generated_at_utc"), FDateTime::UtcNow().ToIso8601());
	Summary->SetStringField(TEXT("render_truth_sheet_path"), OutSheetPng);
	Summary->SetBoolField(TEXT("sheet_saved"), bSheetSaved);
	Summary->SetArrayField(TEXT("fixtures"), FixtureResults);

	FString JsonStr;
	const TSharedRef<TJsonWriter<>> W = TJsonWriterFactory<>::Create(&JsonStr);
	FJsonSerializer::Serialize(Summary, W);
	W->Close();
	IFileManager::Get().MakeDirectory(*OutReportDir, true);
	FFileHelper::SaveStringToFile(JsonStr, *OutReceiptJson);

	TestTrue(TEXT("All 5 IlluGen Pillar #2 Golden Fixtures I01..I05 passed live D3D12 verification"), bAllFixturesOk);
	return bAllFixturesOk;
}

#endif // WITH_DEV_AUTOMATION_TESTS
