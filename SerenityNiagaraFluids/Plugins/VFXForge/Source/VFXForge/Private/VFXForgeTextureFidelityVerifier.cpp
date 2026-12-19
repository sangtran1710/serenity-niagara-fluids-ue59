#include "VFXForgeTextureFidelityVerifier.h"

#include "VFXForgeManifestIR.h"
#include "VFXForgeRenderVerifier.h"

#include "ContentStreaming.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Factories/MaterialFactoryNew.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Modules/ModuleManager.h"
#include "PixelFormat.h"
#include "PreviewScene.h"
#include "RenderingThread.h"
#if WITH_EDITOR
#include "TextureCompiler.h"
#endif
#include "TextureResource.h"
#include "UObject/StrongObjectPtr.h"

namespace
{
enum class EDiagSampleMode : uint8
{
	RGB_Direct,
	Alpha_To_R,
	SignedNormal_Biased,
};

TSharedRef<FJsonObject> MakeTFError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
	Obj->SetBoolField(TEXT("success"), false);
	Obj->SetStringField(TEXT("error_code"), Code);
	Obj->SetStringField(TEXT("error_message"), Message);
	return Obj;
}

double PercentileSorted(TArray<double>& Values, double Pct)
{
	if (Values.IsEmpty()) return 0.0;
	Values.Sort();
	const double IdxD = FMath::Clamp(Pct / 100.0, 0.0, 1.0) * static_cast<double>(Values.Num() - 1);
	const int32 Idx = FMath::Clamp(FMath::RoundToInt(IdxD), 0, Values.Num() - 1);
	return Values[Idx];
}

double EstimateVramMiB(int32 Width, int32 Height, EPixelFormat Format, bool bHasMips)
{
	double BytesPerPx = 4.0;
	switch (Format)
	{
	case PF_DXT1:
	case PF_BC4:
		BytesPerPx = 0.5;
		break;
	case PF_DXT5:
	case PF_BC5:
	case PF_BC7:
	case PF_BC6H:
		BytesPerPx = 1.0;
		break;
	case PF_G16:
	case PF_R16F:
		BytesPerPx = 2.0;
		break;
	case PF_B8G8R8A8:
	case PF_R8G8B8A8:
	case PF_G16R16:
	case PF_G16R16F:
	case PF_R32_FLOAT:
		BytesPerPx = 4.0;
		break;
	case PF_FloatRGBA:
	case PF_A16B16G16R16:
		BytesPerPx = 8.0;
		break;
	case PF_A32B32G32R32F:
		BytesPerPx = 16.0;
		break;
	default:
		BytesPerPx = 4.0;
		break;
	}
	const double BaseBytes = static_cast<double>(FMath::Max(1, Width)) * static_cast<double>(FMath::Max(1, Height)) * BytesPerPx;
	const double TotalBytes = bHasMips ? BaseBytes * (4.0 / 3.0) : BaseBytes;
	return TotalBytes / (1024.0 * 1024.0);
}

FString DescribeSourceFormat(ETextureSourceFormat Fmt)
{
	switch (Fmt)
	{
	case TSF_G8: return TEXT("TSF_G8");
	case TSF_BGRA8: return TEXT("TSF_BGRA8");
	case TSF_BGRE8: return TEXT("TSF_BGRE8");
	case TSF_RGBA16: return TEXT("TSF_RGBA16");
	case TSF_RGBA16F: return TEXT("TSF_RGBA16F");
	case TSF_G16: return TEXT("TSF_G16");
	case TSF_RGBA32F: return TEXT("TSF_RGBA32F");
	case TSF_R16F: return TEXT("TSF_R16F");
	case TSF_R32F: return TEXT("TSF_R32F");
	default: return FString::Printf(TEXT("TSF(%d)"), static_cast<int32>(Fmt));
	}
}

TSharedRef<FJsonObject> BuildTexturePlatformReport(UTexture2D* Tex, int32 SourceBitDepth)
{
	TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
	const EPixelFormat PF = Tex->GetPixelFormat();
	const FString PFName(GPixelFormats[PF].Name);
	const int32 W = Tex->GetSizeX();
	const int32 H = Tex->GetSizeY();
	const bool bMips = (Tex->MipGenSettings != TMGS_NoMipmaps);

	Obj->SetStringField(TEXT("texture_path"), Tex->GetPathName());
	Obj->SetNumberField(TEXT("width"), W);
	Obj->SetNumberField(TEXT("height"), H);
	Obj->SetNumberField(TEXT("source_bit_depth"), SourceBitDepth);
	Obj->SetStringField(TEXT("ue_source_format"), DescribeSourceFormat(Tex->Source.GetFormat()));
	Obj->SetStringField(TEXT("requested_compression"), FVFXForgeManifestIR::DescribeCompression(Tex->CompressionSettings));
	Obj->SetStringField(TEXT("actual_platform_format"), PFName);
	Obj->SetBoolField(TEXT("srgb"), Tex->SRGB != 0);
	Obj->SetBoolField(TEXT("flip_green_channel"), Tex->bFlipGreenChannel != 0);
	Obj->SetStringField(TEXT("address_x"), Tex->AddressX == TA_Wrap ? TEXT("TA_Wrap") : TEXT("TA_Clamp"));
	Obj->SetStringField(TEXT("address_y"), Tex->AddressY == TA_Wrap ? TEXT("TA_Wrap") : TEXT("TA_Clamp"));
	Obj->SetNumberField(TEXT("estimated_vram_mib"), EstimateVramMiB(W, H, PF, bMips));
	return Obj;
}

/** Builds a transient Unlit diagnostic material sampling Texture at explicit MipLevel & UVScale/UVOffset into RTF_RGBA32f. */
TStrongObjectPtr<UMaterial> CreateDiagnosticSamplerMaterial(UTexture2D* Texture, EDiagSampleMode Mode)
{
	UMaterialFactoryNew* Factory = NewObject<UMaterialFactoryNew>();
	const FName MatName = MakeUniqueObjectName(GetTransientPackage(), UMaterial::StaticClass(), TEXT("M_VFXForgeTexDiag"));
	TStrongObjectPtr<UMaterial> Mat(Cast<UMaterial>(Factory->FactoryCreateNew(
		UMaterial::StaticClass(), GetTransientPackage(), MatName, RF_Transient, nullptr, GWarn)));
	if (!Mat.IsValid()) return TStrongObjectPtr<UMaterial>();

	Mat->MaterialDomain = MD_Surface;
	Mat->BlendMode = BLEND_Opaque;
	Mat->SetShadingModel(MSM_Unlit);
	Mat->TwoSided = true;

	auto NewExpr = [&Mat](UClass* Cls, int32 X, int32 Y)
	{
		return UMaterialEditingLibrary::CreateMaterialExpression(Mat.Get(), Cls, X, Y);
	};

	UMaterialExpressionTextureCoordinate* TC0 = Cast<UMaterialExpressionTextureCoordinate>(NewExpr(UMaterialExpressionTextureCoordinate::StaticClass(), -700, 0));
	UMaterialExpressionScalarParameter* UVScale = Cast<UMaterialExpressionScalarParameter>(NewExpr(UMaterialExpressionScalarParameter::StaticClass(), -700, 120));
	UVScale->ParameterName = TEXT("UVScale");
	UVScale->DefaultValue = 1.0f;
	UVScale->ExpressionGUID = FGuid::NewGuid();

	UMaterialExpressionScalarParameter* UVOffset = Cast<UMaterialExpressionScalarParameter>(NewExpr(UMaterialExpressionScalarParameter::StaticClass(), -700, 220));
	UVOffset->ParameterName = TEXT("UVOffset");
	UVOffset->DefaultValue = 0.0f;
	UVOffset->ExpressionGUID = FGuid::NewGuid();

	UMaterialExpressionScalarParameter* MipParam = Cast<UMaterialExpressionScalarParameter>(NewExpr(UMaterialExpressionScalarParameter::StaticClass(), -480, 260));
	MipParam->ParameterName = TEXT("MipLevel");
	MipParam->DefaultValue = 0.0f;
	MipParam->ExpressionGUID = FGuid::NewGuid();

	UMaterialExpressionMultiply* ScaledUV = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), -520, 40));
	ScaledUV->A.Connect(0, TC0);
	ScaledUV->B.Connect(0, UVScale);

	UMaterialExpressionAdd* FinalUV = Cast<UMaterialExpressionAdd>(NewExpr(UMaterialExpressionAdd::StaticClass(), -380, 80));
	FinalUV->A.Connect(0, ScaledUV);
	FinalUV->B.Connect(0, UVOffset);

	UMaterialExpressionTextureObjectParameter* TexObj = Cast<UMaterialExpressionTextureObjectParameter>(NewExpr(UMaterialExpressionTextureObjectParameter::StaticClass(), -420, -140));
	TexObj->ParameterName = TEXT("TargetTexture");
	TexObj->Texture = Texture;
	TexObj->AutoSetSampleType();
	TexObj->ExpressionGUID = FGuid::NewGuid();

	UMaterialExpressionTextureSample* Sample = Cast<UMaterialExpressionTextureSample>(NewExpr(UMaterialExpressionTextureSample::StaticClass(), -180, 0));
	Sample->TextureObject.Connect(0, TexObj);
	Sample->SamplerType = TexObj->SamplerType;
	Sample->SamplerSource = SSM_FromTextureAsset;
	Sample->MipValueMode = TMVM_MipLevel;
	Sample->Coordinates.Connect(0, FinalUV);
	Sample->MipValue.Connect(0, MipParam);

	if (Mode == EDiagSampleMode::RGB_Direct)
	{
		UMaterialEditingLibrary::ConnectMaterialProperty(Sample, TEXT(""), MP_EmissiveColor);
	}
	else if (Mode == EDiagSampleMode::Alpha_To_R)
	{
		// Output Alpha channel (pin 4) through EmissiveColor so BLEND_Opaque RT alpha write mask never hides it!
		UMaterialEditingLibrary::ConnectMaterialProperty(Sample, TEXT("A"), MP_EmissiveColor);
	}
	else // SignedNormal_Biased: encode Value * 0.5 + 0.5 so negative X/Y values are never clamped to 0!
	{
		UMaterialExpressionConstant* HalfC = Cast<UMaterialExpressionConstant>(NewExpr(UMaterialExpressionConstant::StaticClass(), -40, 140));
		HalfC->R = 0.5f;
		UMaterialExpressionMultiply* MulHalf = Cast<UMaterialExpressionMultiply>(NewExpr(UMaterialExpressionMultiply::StaticClass(), 40, 0));
		MulHalf->A.Connect(0, Sample);
		MulHalf->B.Connect(0, HalfC);
		UMaterialExpressionAdd* AddHalf = Cast<UMaterialExpressionAdd>(NewExpr(UMaterialExpressionAdd::StaticClass(), 180, 0));
		AddHalf->A.Connect(0, MulHalf);
		AddHalf->B.Connect(0, HalfC);
		UMaterialEditingLibrary::ConnectMaterialProperty(AddHalf, TEXT(""), MP_EmissiveColor);
	}

	Mat->PreEditChange(nullptr);
	Mat->PostEditChange();
	Mat->EnsureIsComplete();
	return Mat;
}

/** Samples Texture on live D3D12 GPU into RTF_RGBA32f at exact texel centers. */
bool RenderTextureDiagnosticGpu(
	UTexture2D* Texture,
	EDiagSampleMode Mode,
	int32 SampleW,
	int32 SampleH,
	float MipLevel,
	float UVScale,
	float UVOffset,
	TArray<FLinearColor>& OutPixels)
{
	if (!Texture || SampleW <= 0 || SampleH <= 0) return false;
	FVFXForgeTextureFidelityVerifier::ForceTextureResident(Texture);

	TStrongObjectPtr<UMaterial> DiagMat = CreateDiagnosticSamplerMaterial(Texture, Mode);
	if (!DiagMat.IsValid()) return false;

	FPreviewScene::ConstructionValues CVs;
	CVs.bDefaultLighting = false;
	CVs.bCreatePhysicsScene = false;
	FPreviewScene Preview(CVs);
	UWorld* World = Preview.GetWorld();
	if (!World) return false;

	TStrongObjectPtr<UTextureRenderTarget2D> RT(UKismetRenderingLibrary::CreateRenderTarget2D(
		World, SampleW, SampleH, RTF_RGBA32f, FLinearColor::Black, false));
	TStrongObjectPtr<UMaterialInstanceDynamic> MID(UMaterialInstanceDynamic::Create(DiagMat.Get(), World));
	if (!RT.IsValid() || !MID.IsValid()) return false;

	MID->SetTextureParameterValue(TEXT("TargetTexture"), Texture);
	MID->SetScalarParameterValue(TEXT("MipLevel"), MipLevel);
	MID->SetScalarParameterValue(TEXT("UVScale"), UVScale);
	MID->SetScalarParameterValue(TEXT("UVOffset"), UVOffset);

	UKismetRenderingLibrary::ClearRenderTarget2D(World, RT.Get(), FLinearColor::Black);
	UKismetRenderingLibrary::DrawMaterialToRenderTarget(World, RT.Get(), MID.Get());
	FlushRenderingCommands();

	FTextureRenderTargetResource* Res = RT->GameThread_GetRenderTargetResource();
	if (!Res) return false;
	OutPixels.Reset();
	return Res->ReadLinearColorPixels(OutPixels) && OutPixels.Num() == SampleW * SampleH;
}

/** Samples bilinearly at exact texel center from a source linear array when SampleW != SrcW. */
FLinearColor SampleSourceNearestOrBox(const TArray<FLinearColor>& Src, int32 SrcW, int32 SrcH, int32 X, int32 Y, int32 OutW, int32 OutH)
{
	if (SrcW == OutW && SrcH == OutH)
	{
		return Src[Y * SrcW + X];
	}
	const float U = (static_cast<float>(X) + 0.5f) / static_cast<float>(OutW);
	const float V = (static_cast<float>(Y) + 0.5f) / static_cast<float>(OutH);
	const float SX = U * static_cast<float>(SrcW) - 0.5f;
	const float SY = V * static_cast<float>(SrcH) - 0.5f;
	const int32 X0 = FMath::Clamp(FMath::FloorToInt(SX), 0, SrcW - 1);
	const int32 Y0 = FMath::Clamp(FMath::FloorToInt(SY), 0, SrcH - 1);
	const int32 X1 = FMath::Clamp(X0 + 1, 0, SrcW - 1);
	const int32 Y1 = FMath::Clamp(Y0 + 1, 0, SrcH - 1);
	const float FX = FMath::Clamp(SX - static_cast<float>(X0), 0.0f, 1.0f);
	const float FY = FMath::Clamp(SY - static_cast<float>(Y0), 0.0f, 1.0f);
	const FLinearColor C00 = Src[Y0 * SrcW + X0];
	const FLinearColor C10 = Src[Y0 * SrcW + X1];
	const FLinearColor C01 = Src[Y1 * SrcW + X0];
	const FLinearColor C11 = Src[Y1 * SrcW + X1];
	const FLinearColor Top = FMath::Lerp(C00, C10, FX);
	const FLinearColor Bot = FMath::Lerp(C01, C11, FX);
	return FMath::Lerp(Top, Bot, FY);
}
} // namespace

void FVFXForgeTextureFidelityVerifier::ForceTextureResident(UTexture2D* Texture)
{
	if (!Texture) return;
#if WITH_EDITOR
	UTexture* TexPtr = Texture;
	FTextureCompilingManager::Get().FinishCompilation(MakeArrayView(&TexPtr, 1));
#endif
	Texture->SetForceMipLevelsToBeResident(60.0f);
	Texture->WaitForStreaming();
	IStreamingManager::Get().StreamAllResources(2.0f);
	FlushRenderingCommands();
}

bool FVFXForgeTextureFidelityVerifier::DecodeSourcePngUnpremultiplied(
	const FString& DiskPngPath,
	int32& OutWidth,
	int32& OutHeight,
	int32& OutBitDepth,
	TArray<FLinearColor>& OutPixels,
	FString& OutError)
{
	OutWidth = 0;
	OutHeight = 0;
	OutBitDepth = 0;
	OutPixels.Reset();

	TArray<uint8> FileBytes;
	if (!FFileHelper::LoadFileToArray(FileBytes, *DiskPngPath) || FileBytes.IsEmpty())
	{
		OutError = FString::Printf(TEXT("Could not read PNG file: %s"), *DiskPngPath);
		return false;
	}

	IImageWrapperModule& ImgMod = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	TSharedPtr<IImageWrapper> Wrapper = ImgMod.CreateImageWrapper(EImageFormat::PNG);
	if (!Wrapper.IsValid() || !Wrapper->SetCompressed(FileBytes.GetData(), FileBytes.Num()))
	{
		OutError = FString::Printf(TEXT("Failed to parse PNG header: %s"), *DiskPngPath);
		return false;
	}

	OutWidth = Wrapper->GetWidth();
	OutHeight = Wrapper->GetHeight();
	OutBitDepth = Wrapper->GetBitDepth();
	const int32 NumPx = OutWidth * OutHeight;
	if (NumPx <= 0)
	{
		OutError = TEXT("Invalid zero-dimension PNG.");
		return false;
	}

	OutPixels.SetNumUninitialized(NumPx);
	if (OutBitDepth == 16)
	{
		TArray<uint8> Raw;
		if (!Wrapper->GetRaw(ERGBFormat::RGBA, 16, Raw) || Raw.Num() < NumPx * 8)
		{
			OutError = TEXT("Failed to decode 16-bit RGBA PNG.");
			return false;
		}
		const uint16* U16 = reinterpret_cast<const uint16*>(Raw.GetData());
		constexpr float Inv65535 = 1.0f / 65535.0f;
		for (int32 i = 0; i < NumPx; ++i)
		{
			OutPixels[i] = FLinearColor(
				static_cast<float>(U16[i * 4 + 0]) * Inv65535,
				static_cast<float>(U16[i * 4 + 1]) * Inv65535,
				static_cast<float>(U16[i * 4 + 2]) * Inv65535,
				static_cast<float>(U16[i * 4 + 3]) * Inv65535);
		}
		return true;
	}

	TArray<uint8> Raw;
	if (!Wrapper->GetRaw(ERGBFormat::RGBA, 8, Raw) || Raw.Num() < NumPx * 4)
	{
		OutError = TEXT("Failed to decode 8-bit RGBA PNG.");
		return false;
	}
	constexpr float Inv255 = 1.0f / 255.0f;
	for (int32 i = 0; i < NumPx; ++i)
	{
		OutPixels[i] = FLinearColor(
			static_cast<float>(Raw[i * 4 + 0]) * Inv255,
			static_cast<float>(Raw[i * 4 + 1]) * Inv255,
			static_cast<float>(Raw[i * 4 + 2]) * Inv255,
			static_cast<float>(Raw[i * 4 + 3]) * Inv255);
	}
	return true;
}

bool FVFXForgeTextureFidelityVerifier::VerifyPackedRGBAFidelity(
	UTexture2D* Texture,
	const FString& SourcePngPath,
	bool bCheckQuadrantIsolation,
	TSharedPtr<FJsonObject>& OutResult)
{
	FString RHIName, Adapter;
	if (!FVFXForgeRenderVerifier::IsLiveHardwareRHIAvailable(RHIName, Adapter))
	{
		OutResult = MakeTFError(TEXT("RHI_REQUIRED_FOR_RENDER_TRUTH"), TEXT("Live hardware D3D12 RHI required."));
		return false;
	}
	if (!Texture)
	{
		OutResult = MakeTFError(TEXT("INVALID_TEXTURE"), TEXT("Texture pointer is null."));
		return false;
	}
	if (Texture->SRGB != 0)
	{
		OutResult = MakeTFError(TEXT("TEXTURE_RUNTIME_FORMAT_MISMATCH"), TEXT("Packed RGBA mask texture must have sRGB=false."));
		return false;
	}

	int32 SrcW = 0, SrcH = 0, BitDepth = 0;
	TArray<FLinearColor> SrcPx;
	FString DecErr;
	if (!DecodeSourcePngUnpremultiplied(SourcePngPath, SrcW, SrcH, BitDepth, SrcPx, DecErr))
	{
		OutResult = MakeTFError(TEXT("SOURCE_PNG_DECODE_FAILED"), DecErr);
		return false;
	}

	const int32 SampleW = FMath::Min(SrcW, 512);
	const int32 SampleH = FMath::Min(SrcH, 512);
	TArray<FLinearColor> GpuRGB, GpuAlpha;
	if (!RenderTextureDiagnosticGpu(Texture, EDiagSampleMode::RGB_Direct, SampleW, SampleH, 0.0f, 1.0f, 0.0f, GpuRGB)
		|| !RenderTextureDiagnosticGpu(Texture, EDiagSampleMode::Alpha_To_R, SampleW, SampleH, 0.0f, 1.0f, 0.0f, GpuAlpha))
	{
		OutResult = MakeTFError(TEXT("GPU_READBACK_FAILED"), TEXT("Failed RTF_RGBA32f readback for packed RGBA texture."));
		return false;
	}

	TArray<double> ErrR, ErrG, ErrB, ErrA;
	ErrR.Reserve(SampleW * SampleH);
	ErrG.Reserve(SampleW * SampleH);
	ErrB.Reserve(SampleW * SampleH);
	ErrA.Reserve(SampleW * SampleH);

	double MaxR = 0.0, MaxG = 0.0, MaxB = 0.0, MaxA = 0.0;
	int32 AlphaZeroCount = 0;
	double AlphaZeroSrcRgbSum = 0.0;
	double AlphaZeroGpuRgbSum = 0.0;
	double CrossTalkMax = 0.0;

	for (int32 Y = 0; Y < SampleH; ++Y)
	{
		for (int32 X = 0; X < SampleW; ++X)
		{
			const int32 Idx = Y * SampleW + X;
			const FLinearColor S = SampleSourceNearestOrBox(SrcPx, SrcW, SrcH, X, Y, SampleW, SampleH);
			const double GR = static_cast<double>(GpuRGB[Idx].R);
			const double GG = static_cast<double>(GpuRGB[Idx].G);
			const double GB = static_cast<double>(GpuRGB[Idx].B);
			const double GA = static_cast<double>(GpuAlpha[Idx].R);

			const double DR = FMath::Abs(GR - static_cast<double>(S.R));
			const double DG = FMath::Abs(GG - static_cast<double>(S.G));
			const double DB = FMath::Abs(GB - static_cast<double>(S.B));
			const double DA = FMath::Abs(GA - static_cast<double>(S.A));

			ErrR.Add(DR); ErrG.Add(DG); ErrB.Add(DB); ErrA.Add(DA);
			MaxR = FMath::Max(MaxR, DR); MaxG = FMath::Max(MaxG, DG);
			MaxB = FMath::Max(MaxB, DB); MaxA = FMath::Max(MaxA, DA);

			const double SrcRgbMax = FMath::Max3(static_cast<double>(S.R), static_cast<double>(S.G), static_cast<double>(S.B));
			if (S.A <= 0.005f && SrcRgbMax > 0.10)
			{
				AlphaZeroCount++;
				AlphaZeroSrcRgbSum += (static_cast<double>(S.R) + static_cast<double>(S.G) + static_cast<double>(S.B)) / 3.0;
				AlphaZeroGpuRgbSum += (GR + GG + GB) / 3.0;
			}

			if (bCheckQuadrantIsolation)
			{
				// Avoid 4px BC7 block boundary straddling quadrant midlines
				const bool bMarginX = (X > 6 && X < SampleW / 2 - 6) || (X > SampleW / 2 + 6 && X < SampleW - 6);
				const bool bMarginY = (Y > 6 && Y < SampleH / 2 - 6) || (Y > SampleH / 2 + 6 && Y < SampleH - 6);
				if (bMarginX && bMarginY)
				{
					const bool bRight = X >= SampleW / 2;
					const bool bBot = Y >= SampleH / 2;
					if (!bRight && !bBot) CrossTalkMax = FMath::Max(CrossTalkMax, FMath::Max3(GG, GB, GA));
					else if (bRight && !bBot) CrossTalkMax = FMath::Max(CrossTalkMax, FMath::Max3(GR, GB, GA));
					else if (!bRight && bBot) CrossTalkMax = FMath::Max(CrossTalkMax, FMath::Max3(GR, GG, GA));
					else CrossTalkMax = FMath::Max(CrossTalkMax, FMath::Max3(GR, GG, GB));
				}
			}
		}
	}

	const double P95R = PercentileSorted(ErrR, 95.0);
	const double P95G = PercentileSorted(ErrG, 95.0);
	const double P95B = PercentileSorted(ErrB, 95.0);
	const double P95A = PercentileSorted(ErrA, 95.0);
	const double WorstP95 = FMath::Max(FMath::Max(P95R, P95G), FMath::Max(P95B, P95A));
	const double WorstMax = FMath::Max(FMath::Max(MaxR, MaxG), FMath::Max(MaxB, MaxA));

	const double AlphaZeroRetention = (AlphaZeroCount > 0 && AlphaZeroSrcRgbSum > 1e-5)
		? (AlphaZeroGpuRgbSum / AlphaZeroSrcRgbSum) : 1.0;

	FString FailCode;
	FString FailMsg;
	if (AlphaZeroCount > 0 && AlphaZeroRetention < 0.70)
	{
		FailCode = TEXT("PACKED_ALPHA_LOST");
		FailMsg = FString::Printf(TEXT("RGB destroyed where A==0 (retention=%.4f across %d px -> UNEXPECTED_PREMULTIPLICATION)."), AlphaZeroRetention, AlphaZeroCount);
	}
	else if (bCheckQuadrantIsolation && CrossTalkMax > 0.005)
	{
		FailCode = TEXT("CHANNEL_CROSS_TALK_DETECTED");
		FailMsg = FString::Printf(TEXT("Quadrant channel cross-talk %.5f > 0.005."), CrossTalkMax);
	}
	else if (WorstP95 > 0.02 || WorstMax > 0.08)
	{
		FailCode = TEXT("PACKED_RGBA_FIDELITY_EXCEEDED");
		FailMsg = FString::Printf(TEXT("RGBA GPU fidelity exceeded tolerance (worst P95=%.5f [<=0.02], worst Max=%.5f [<=0.08])."), WorstP95, WorstMax);
	}

	TSharedRef<FJsonObject> Res = MakeShared<FJsonObject>();
	Res->SetBoolField(TEXT("success"), FailCode.IsEmpty());
	if (!FailCode.IsEmpty())
	{
		Res->SetStringField(TEXT("error_code"), FailCode);
		Res->SetStringField(TEXT("error_message"), FailMsg);
	}
	Res->SetStringField(TEXT("rhi_name"), RHIName);
	Res->SetObjectField(TEXT("platform_texture"), BuildTexturePlatformReport(Texture, BitDepth));
	Res->SetNumberField(TEXT("p95_err_r"), P95R);
	Res->SetNumberField(TEXT("p95_err_g"), P95G);
	Res->SetNumberField(TEXT("p95_err_b"), P95B);
	Res->SetNumberField(TEXT("p95_err_a"), P95A);
	Res->SetNumberField(TEXT("max_err_r"), MaxR);
	Res->SetNumberField(TEXT("max_err_g"), MaxG);
	Res->SetNumberField(TEXT("max_err_b"), MaxB);
	Res->SetNumberField(TEXT("max_err_a"), MaxA);
	Res->SetNumberField(TEXT("alpha_zero_pixel_count"), AlphaZeroCount);
	Res->SetNumberField(TEXT("alpha_zero_rgb_retention"), AlphaZeroRetention);
	if (bCheckQuadrantIsolation)
	{
		Res->SetNumberField(TEXT("quadrant_cross_talk_max"), CrossTalkMax);
	}
	OutResult = Res;
	return FailCode.IsEmpty();
}

bool FVFXForgeTextureFidelityVerifier::VerifyNormalMapFidelity(
	UTexture2D* Texture,
	const FString& SourcePngPath,
	bool bSourceIsDirectX,
	TSharedPtr<FJsonObject>& OutResult)
{
	FString RHIName, Adapter;
	if (!FVFXForgeRenderVerifier::IsLiveHardwareRHIAvailable(RHIName, Adapter))
	{
		OutResult = MakeTFError(TEXT("RHI_REQUIRED_FOR_RENDER_TRUTH"), TEXT("Live hardware D3D12 RHI required."));
		return false;
	}
	if (!Texture)
	{
		OutResult = MakeTFError(TEXT("INVALID_TEXTURE"), TEXT("Texture pointer is null."));
		return false;
	}
	if (Texture->SRGB != 0 || Texture->CompressionSettings != TC_Normalmap)
	{
		OutResult = MakeTFError(TEXT("TEXTURE_RUNTIME_FORMAT_MISMATCH"), TEXT("Normal map must use TC_Normalmap and sRGB=false."));
		return false;
	}

	int32 SrcW = 0, SrcH = 0, BitDepth = 0;
	TArray<FLinearColor> SrcPx;
	FString DecErr;
	if (!DecodeSourcePngUnpremultiplied(SourcePngPath, SrcW, SrcH, BitDepth, SrcPx, DecErr))
	{
		OutResult = MakeTFError(TEXT("SOURCE_PNG_DECODE_FAILED"), DecErr);
		return false;
	}

	const int32 SampleW = FMath::Min(SrcW, 512);
	const int32 SampleH = FMath::Min(SrcH, 512);
	TArray<FLinearColor> GpuBiased;
	if (!RenderTextureDiagnosticGpu(Texture, EDiagSampleMode::SignedNormal_Biased, SampleW, SampleH, 0.0f, 1.0f, 0.0f, GpuBiased))
	{
		OutResult = MakeTFError(TEXT("GPU_READBACK_FAILED"), TEXT("Failed RTF_RGBA32f readback for Normal map."));
		return false;
	}

	TArray<double> AnglesDeg;
	AnglesDeg.Reserve(SampleW * SampleH);
	double MaxAngleDeg = 0.0;
	double MeanLenErr = 0.0;

	for (int32 Y = 0; Y < SampleH; ++Y)
	{
		for (int32 X = 0; X < SampleW; ++X)
		{
			const int32 Idx = Y * SampleW + X;
			const FLinearColor S = SampleSourceNearestOrBox(SrcPx, SrcW, SrcH, X, Y, SampleW, SampleH);
			// UE5 tangent normal reference is DirectX (-Y green). If source is OpenGL (+Y), flip Y in reference so UE5 bFlipGreenChannel=true matches!
			const double RefX = static_cast<double>(S.R) * 2.0 - 1.0;
			const double RefYRaw = static_cast<double>(S.G) * 2.0 - 1.0;
			const double RefY = bSourceIsDirectX ? RefYRaw : -RefYRaw;
			const double RefZ = FMath::Sqrt(FMath::Max(0.0, 1.0 - RefX * RefX - RefY * RefY));
			const FVector3d NRef = FVector3d(RefX, RefY, RefZ).GetSafeNormal();

			// Unpack biased [0..1] RTF_RGBA32f readback back to [-1..+1] with zero negative clamp!
			const FVector3d NGpuRaw(
				static_cast<double>(GpuBiased[Idx].R) * 2.0 - 1.0,
				static_cast<double>(GpuBiased[Idx].G) * 2.0 - 1.0,
				static_cast<double>(GpuBiased[Idx].B) * 2.0 - 1.0);
			MeanLenErr += FMath::Abs(1.0 - NGpuRaw.Length());
			const FVector3d NGpu = NGpuRaw.GetSafeNormal();

			const double Dot = FMath::Clamp(FVector3d::DotProduct(NRef, NGpu), -1.0, 1.0);
			const double Angle = FMath::RadiansToDegrees(FMath::Acos(Dot));
			AnglesDeg.Add(Angle);
			MaxAngleDeg = FMath::Max(MaxAngleDeg, Angle);
		}
	}

	const double P95Deg = PercentileSorted(AnglesDeg, 95.0);
	const double MeanDeg = [&]()
	{
		double Sum = 0.0;
		for (double A : AnglesDeg) Sum += A;
		return AnglesDeg.IsEmpty() ? 0.0 : Sum / static_cast<double>(AnglesDeg.Num());
	}();
	MeanLenErr /= static_cast<double>(FMath::Max(1, SampleW * SampleH));

	const bool bPassed = (P95Deg <= 3.0);
	TSharedRef<FJsonObject> Res = MakeShared<FJsonObject>();
	Res->SetBoolField(TEXT("success"), bPassed);
	if (!bPassed)
	{
		Res->SetStringField(TEXT("error_code"), TEXT("NORMAL_DECODE_PARITY_FAILED"));
		Res->SetStringField(TEXT("error_message"), FString::Printf(TEXT("GPU Normal angular error P95=%.3f deg > 3.0 deg (mean=%.3f, max=%.3f)."), P95Deg, MeanDeg, MaxAngleDeg));
	}
	Res->SetStringField(TEXT("rhi_name"), RHIName);
	Res->SetObjectField(TEXT("platform_texture"), BuildTexturePlatformReport(Texture, BitDepth));
	Res->SetBoolField(TEXT("source_is_directx"), bSourceIsDirectX);
	Res->SetNumberField(TEXT("angular_error_mean_deg"), MeanDeg);
	Res->SetNumberField(TEXT("angular_error_p95_deg"), P95Deg);
	Res->SetNumberField(TEXT("angular_error_max_deg"), MaxAngleDeg);
	Res->SetNumberField(TEXT("mean_unit_length_error"), MeanLenErr);
	OutResult = Res;
	return bPassed;
}

bool FVFXForgeTextureFidelityVerifier::VerifyPeriodicMipSeamFidelity(
	UTexture2D* Texture,
	int32 MaxMipLevel,
	TSharedPtr<FJsonObject>& OutResult)
{
	FString RHIName, Adapter;
	if (!FVFXForgeRenderVerifier::IsLiveHardwareRHIAvailable(RHIName, Adapter))
	{
		OutResult = MakeTFError(TEXT("RHI_REQUIRED_FOR_RENDER_TRUTH"), TEXT("Live hardware D3D12 RHI required."));
		return false;
	}
	if (!Texture)
	{
		OutResult = MakeTFError(TEXT("INVALID_TEXTURE"), TEXT("Texture pointer is null."));
		return false;
	}

	const int32 ClampedMaxMip = FMath::Clamp(MaxMipLevel, 0, 5);
	const bool bIsNormal = (Texture->CompressionSettings == TC_Normalmap);
	const EDiagSampleMode Mode = bIsNormal ? EDiagSampleMode::SignedNormal_Biased : EDiagSampleMode::RGB_Direct;

	TArray<TSharedPtr<FJsonValue>> MipReports;
	bool bAllPassed = true;
	FString FailReason;
	double WorstWrapIdentityMAE = 0.0;
	double WorstSeamRatio = 0.0;

	for (int32 Mip = 0; Mip <= ClampedMaxMip; ++Mip)
	{
		// Sample wrapped UV domain [-0.25 .. 1.25] (UVScale = 1.5, UVOffset = -0.25) at mip-appropriate resolution
		const int32 BaseDim = FMath::Max(32, FMath::Min(256, Texture->GetSizeX() >> Mip));
		const int32 GridDim = FMath::Max(48, (BaseDim * 3) / 2); // divisible by 3 -> exact U=0.0 at X=GridDim/6 and U=1.0 at X=5*GridDim/6
		TArray<FLinearColor> Pix;
		if (!RenderTextureDiagnosticGpu(Texture, Mode, GridDim, GridDim, static_cast<float>(Mip), 1.5f, -0.25f, Pix))
		{
			OutResult = MakeTFError(TEXT("GPU_READBACK_FAILED"), FString::Printf(TEXT("Failed RTF_RGBA32f wrapped readback at Mip %d."), Mip));
			return false;
		}

		// 1. Wrap identity check: UV = -0.10 vs UV = +0.90 (exact 1.0 period shift = (2/3)*GridDim pixels!)
		const int32 ShiftPx = (GridDim * 2) / 3;
		const int32 ColNeg = FMath::Clamp(FMath::RoundToInt((0.15 / 1.5) * GridDim), 1, GridDim - ShiftPx - 1); // U = -0.25 + 0.15 = -0.10
		const int32 ColPos = ColNeg + ShiftPx;                                                                 // U = +0.90
		double WrapDiffSum = 0.0;
		for (int32 Y = 0; Y < GridDim; ++Y)
		{
			const FLinearColor& A = Pix[Y * GridDim + ColNeg];
			const FLinearColor& B = Pix[Y * GridDim + ColPos];
			WrapDiffSum += (FMath::Abs(A.R - B.R) + FMath::Abs(A.G - B.G) + FMath::Abs(A.B - B.B)) / 3.0;
		}
		const double WrapIdentityMAE = WrapDiffSum / static_cast<double>(GridDim);
		WorstWrapIdentityMAE = FMath::Max(WorstWrapIdentityMAE, WrapIdentityMAE);

		// 2. Seam gradient check across U = 0.0 (X = GridDim/6) and V = 0.0 (Y = GridDim/6) vs interior step
		const int32 SeamIdx = GridDim / 6;
		double SeamJumpX = 0.0, SeamJumpY = 0.0;
		double IntStepX = 0.0, IntStepY = 0.0;
		int32 IntCount = 0;
		for (int32 i = 2; i < GridDim - 2; ++i)
		{
			// Seam across X = SeamIdx
			const FLinearColor& L = Pix[i * GridDim + (SeamIdx - 1)];
			const FLinearColor& R = Pix[i * GridDim + SeamIdx];
			SeamJumpX += (FMath::Abs(L.R - R.R) + FMath::Abs(L.G - R.G) + FMath::Abs(L.B - R.B)) / 3.0;

			// Seam across Y = SeamIdx
			const FLinearColor& T = Pix[(SeamIdx - 1) * GridDim + i];
			const FLinearColor& B = Pix[SeamIdx * GridDim + i];
			SeamJumpY += (FMath::Abs(T.R - B.R) + FMath::Abs(T.G - B.G) + FMath::Abs(T.B - B.B)) / 3.0;
		}
		SeamJumpX /= static_cast<double>(GridDim - 4);
		SeamJumpY /= static_cast<double>(GridDim - 4);

		// Interior step away from both seams (U in [0.15..0.85])
		const int32 IntStart = GridDim / 3;
		const int32 IntEnd = (GridDim * 2) / 3;
		for (int32 Y = IntStart; Y < IntEnd; ++Y)
		{
			for (int32 X = IntStart; X < IntEnd; ++X)
			{
				const FLinearColor& C = Pix[Y * GridDim + X];
				const FLinearColor& CX = Pix[Y * GridDim + (X + 1)];
				const FLinearColor& CY = Pix[(Y + 1) * GridDim + X];
				IntStepX += (FMath::Abs(C.R - CX.R) + FMath::Abs(C.G - CX.G) + FMath::Abs(C.B - CX.B)) / 3.0;
				IntStepY += (FMath::Abs(C.R - CY.R) + FMath::Abs(C.G - CY.G) + FMath::Abs(C.B - CY.B)) / 3.0;
				IntCount++;
			}
		}
		IntStepX /= static_cast<double>(FMath::Max(1, IntCount));
		IntStepY /= static_cast<double>(FMath::Max(1, IntCount));

		const double RatioX = SeamJumpX / FMath::Max(IntStepX, 1e-4);
		const double RatioY = SeamJumpY / FMath::Max(IntStepY, 1e-4);
		const double MaxRatio = FMath::Max(RatioX, RatioY);
		const double MaxJump = FMath::Max(SeamJumpX, SeamJumpY);
		WorstSeamRatio = FMath::Max(WorstSeamRatio, MaxRatio);

		const bool bWrapOk = (WrapIdentityMAE < 0.015);
		const bool bSeamOk = !(MaxRatio > 2.5 && MaxJump > 0.015);
		const bool bMipOk = bWrapOk && bSeamOk;
		if (!bMipOk && bAllPassed)
		{
			bAllPassed = false;
			FailReason = FString::Printf(
				TEXT("Mip %d periodic check failed: wrap_identity_mae=%.5f (limit 0.015), seam_ratio=%.3f, seam_jump=%.5f."),
				Mip, WrapIdentityMAE, MaxRatio, MaxJump);
		}

		TSharedRef<FJsonObject> MObj = MakeShared<FJsonObject>();
		MObj->SetNumberField(TEXT("mip"), Mip);
		MObj->SetNumberField(TEXT("grid_dim"), GridDim);
		MObj->SetNumberField(TEXT("wrap_identity_mae"), WrapIdentityMAE);
		MObj->SetNumberField(TEXT("seam_jump_x"), SeamJumpX);
		MObj->SetNumberField(TEXT("seam_jump_y"), SeamJumpY);
		MObj->SetNumberField(TEXT("seam_ratio_x"), RatioX);
		MObj->SetNumberField(TEXT("seam_ratio_y"), RatioY);
		MObj->SetBoolField(TEXT("passed"), bMipOk);
		MipReports.Add(MakeShared<FJsonValueObject>(MObj));
	}

	TSharedRef<FJsonObject> Res = MakeShared<FJsonObject>();
	Res->SetBoolField(TEXT("success"), bAllPassed);
	if (!bAllPassed)
	{
		Res->SetStringField(TEXT("error_code"), TEXT("PERIODIC_MIP_SEAM_DETECTED"));
		Res->SetStringField(TEXT("error_message"), FailReason);
	}
	Res->SetStringField(TEXT("rhi_name"), RHIName);
	Res->SetObjectField(TEXT("platform_texture"), BuildTexturePlatformReport(Texture, 16));
	Res->SetNumberField(TEXT("worst_wrap_identity_mae"), WorstWrapIdentityMAE);
	Res->SetNumberField(TEXT("worst_seam_ratio"), WorstSeamRatio);
	Res->SetArrayField(TEXT("mip_levels"), MipReports);
	OutResult = Res;
	return bAllPassed;
}

bool FVFXForgeTextureFidelityVerifier::EvaluateAdaptiveFormatCandidates(
	UTexture2D* Texture,
	const FString& SourcePngPath,
	const FVFXAdaptiveFormatOptions& Options,
	TSharedPtr<FJsonObject>& OutResult)
{
	FString RHIName, Adapter;
	if (!FVFXForgeRenderVerifier::IsLiveHardwareRHIAvailable(RHIName, Adapter))
	{
		OutResult = MakeTFError(TEXT("RHI_REQUIRED_FOR_RENDER_TRUTH"), TEXT("Live hardware D3D12 RHI required."));
		return false;
	}
	if (!Texture)
	{
		OutResult = MakeTFError(TEXT("INVALID_TEXTURE"), TEXT("Texture pointer is null."));
		return false;
	}

	int32 SrcW = 0, SrcH = 0, BitDepth = 0;
	TArray<FLinearColor> SrcPx;
	FString DecErr;
	if (!DecodeSourcePngUnpremultiplied(SourcePngPath, SrcW, SrcH, BitDepth, SrcPx, DecErr))
	{
		OutResult = MakeTFError(TEXT("SOURCE_PNG_DECODE_FAILED"), DecErr);
		return false;
	}

	const TextureCompressionSettings OrigComp = Texture->CompressionSettings;
	const uint8 OrigSrgb = Texture->SRGB;
	const uint8 OrigFlipG = Texture->bFlipGreenChannel;

	struct FCandidateEval
	{
		FString Name;
		TextureCompressionSettings Comp = TC_BC7;
		FString PlatformFormat;
		double VramMiB = 0.0;
		double P95TexelErr = 0.0;
		double MaxTexelErr = 0.0;
		double NeutralDriftTexels = 0.0;
		bool bQuadrantSignOk = true;
		bool bPassed = false;
		FString FailCode;
		FString FailMsg;
	};

	TArray<FString> Candidates = Options.CandidateFormats;
	if (Candidates.IsEmpty())
	{
		Candidates = { TEXT("TC_BC7"), TEXT("TC_HDR") };
	}

	const bool bIsNonNormalVectorRole =
		Options.RoleKey.Equals(TEXT("flowmap"), ESearchCase::IgnoreCase)
		|| Options.RoleKey.Equals(TEXT("vat_position"), ESearchCase::IgnoreCase)
		|| Options.RoleKey.Equals(TEXT("vat_rotation"), ESearchCase::IgnoreCase)
		|| Options.RoleKey.Equals(TEXT("vat_lookup"), ESearchCase::IgnoreCase)
		|| !Options.VectorSemantics.Equals(TEXT("tangent_normal"), ESearchCase::IgnoreCase);

	const int32 SampleW = FMath::Min(SrcW, 512);
	const int32 SampleH = FMath::Min(SrcH, 512);
	const double TexelScale = static_cast<double>(Options.MaxDistortionStrength) * static_cast<double>(FMath::Max(SrcW, SrcH));

	TArray<FCandidateEval> Evals;
	for (const FString& CandRaw : Candidates)
	{
		TextureCompressionSettings Comp = TC_BC7;
		bool bReqLin = false;
		FString Canon;
		if (!FVFXForgeManifestIR::ParseCompressionName(CandRaw, Comp, bReqLin, Canon))
		{
			continue;
		}
		// Gate D P0 Carryover Guard: NEVER evaluate/select TC_Normalmap (BC5 tangent-normal Z-reconstruction)
		// for non-normal vector roles (flowmap, vat_position, vat_rotation, vat_lookup)!
		if (bIsNonNormalVectorRole && Comp == TC_Normalmap)
		{
			continue;
		}

		Texture->Modify();
		Texture->CompressionSettings = Comp;
		Texture->SRGB = false;
		Texture->bFlipGreenChannel = false; // Never negate flowmap Y during BC5 import!
		Texture->PostEditChange();
		ForceTextureResident(Texture);

		const EDiagSampleMode Mode = (Comp == TC_Normalmap) ? EDiagSampleMode::SignedNormal_Biased : EDiagSampleMode::RGB_Direct;
		TArray<FLinearColor> GpuPx;
		FCandidateEval Ev;
		Ev.Name = Canon;
		Ev.Comp = Comp;
		Ev.PlatformFormat = FString(GPixelFormats[Texture->GetPixelFormat()].Name);
		Ev.VramMiB = EstimateVramMiB(Texture->GetSizeX(), Texture->GetSizeY(), Texture->GetPixelFormat(), Texture->MipGenSettings != TMGS_NoMipmaps);

		if (!RenderTextureDiagnosticGpu(Texture, Mode, SampleW, SampleH, 0.0f, 1.0f, 0.0f, GpuPx))
		{
			Ev.FailCode = TEXT("GPU_READBACK_FAILED");
			Ev.FailMsg = TEXT("Failed RTF_RGBA32f flowmap readback.");
			Evals.Add(MoveTemp(Ev));
			continue;
		}

		TArray<double> TexelErrs;
		TexelErrs.Reserve(SampleW * SampleH);
		double MaxErr = 0.0;
		double NeutralDiffU = 0.0, NeutralDiffV = 0.0;
		int32 NeutralCnt = 0;

		// Optional quadrant sign check (+U, -U, +V, -V)
		double QSumX[4] = { 0, 0, 0, 0 };
		double QSumY[4] = { 0, 0, 0, 0 };
		int32 QCnt[4] = { 0, 0, 0, 0 };

		for (int32 Y = 0; Y < SampleH; ++Y)
		{
			for (int32 X = 0; X < SampleW; ++X)
			{
				const int32 Idx = Y * SampleW + X;
				const FLinearColor S = SampleSourceNearestOrBox(SrcPx, SrcW, SrcH, X, Y, SampleW, SampleH);
				const double RefU = static_cast<double>(S.R) * 2.0 - 1.0;
				const double RefV = static_cast<double>(S.G) * 2.0 - 1.0;
				const double GpuU = static_cast<double>(GpuPx[Idx].R) * 2.0 - 1.0;
				const double GpuV = static_cast<double>(GpuPx[Idx].G) * 2.0 - 1.0;

				const double ErrPx = FMath::Sqrt((GpuU - RefU) * (GpuU - RefU) + (GpuV - RefV) * (GpuV - RefV)) * TexelScale;
				TexelErrs.Add(ErrPx);
				MaxErr = FMath::Max(MaxErr, ErrPx);

				if (FMath::Abs(RefU) < 0.02 && FMath::Abs(RefV) < 0.02)
				{
					NeutralDiffU += (GpuU - RefU);
					NeutralDiffV += (GpuV - RefV);
					NeutralCnt++;
				}

				if (Options.bCheckQuadrantDirectionSigns)
				{
					const bool bMarginX = (X > 6 && X < SampleW / 2 - 6) || (X > SampleW / 2 + 6 && X < SampleW - 6);
					const bool bMarginY = (Y > 6 && Y < SampleH / 2 - 6) || (Y > SampleH / 2 + 6 && Y < SampleH - 6);
					if (bMarginX && bMarginY)
					{
						const int32 Q = (Y >= SampleH / 2 ? 2 : 0) + (X >= SampleW / 2 ? 1 : 0);
						QSumX[Q] += GpuU;
						QSumY[Q] += GpuV;
						QCnt[Q]++;
					}
				}
			}
		}

		Ev.P95TexelErr = PercentileSorted(TexelErrs, 95.0);
		Ev.MaxTexelErr = MaxErr;
		if (NeutralCnt > 0)
		{
			const double MeanDU = NeutralDiffU / static_cast<double>(NeutralCnt);
			const double MeanDV = NeutralDiffV / static_cast<double>(NeutralCnt);
			Ev.NeutralDriftTexels = FMath::Sqrt(MeanDU * MeanDU + MeanDV * MeanDV) * TexelScale;
		}
		else
		{
			// Fallback global mean drift vs source mean
			double GpuMeanU = 0.0, GpuMeanV = 0.0, RefMeanU = 0.0, RefMeanV = 0.0;
			for (int32 i = 0; i < SampleW * SampleH; ++i)
			{
				const FLinearColor S = SampleSourceNearestOrBox(SrcPx, SrcW, SrcH, i % SampleW, i / SampleW, SampleW, SampleH);
				RefMeanU += static_cast<double>(S.R) * 2.0 - 1.0;
				RefMeanV += static_cast<double>(S.G) * 2.0 - 1.0;
				GpuMeanU += static_cast<double>(GpuPx[i].R) * 2.0 - 1.0;
				GpuMeanV += static_cast<double>(GpuPx[i].G) * 2.0 - 1.0;
			}
			const double N = static_cast<double>(FMath::Max(1, SampleW * SampleH));
			const double DU = (GpuMeanU - RefMeanU) / N;
			const double DV = (GpuMeanV - RefMeanV) / N;
			Ev.NeutralDriftTexels = FMath::Sqrt(DU * DU + DV * DV) * TexelScale;
		}

		if (Options.bCheckQuadrantDirectionSigns)
		{
			// Expected quadrants: Q0=(+U,0), Q1=(-U,0), Q2=(0,+V), Q3=(0,-V)
			const double M0U = QCnt[0] ? QSumX[0] / QCnt[0] : 0.0;
			const double M1U = QCnt[1] ? QSumX[1] / QCnt[1] : 0.0;
			const double M2V = QCnt[2] ? QSumY[2] / QCnt[2] : 0.0;
			const double M3V = QCnt[3] ? QSumY[3] / QCnt[3] : 0.0;
			Ev.bQuadrantSignOk = (M0U > 0.25 && M1U < -0.25 && M2V > 0.25 && M3V < -0.25);
		}

		if (!Ev.bQuadrantSignOk)
		{
			Ev.FailCode = TEXT("FLOWMAP_VECTOR_CONVENTION_MISMATCH");
			Ev.FailMsg = TEXT("Flowmap quadrant vector signs violated expected (+U, -U, +V, -V) convention.");
		}
		else if (Ev.NeutralDriftTexels > Options.MaxNeutralDriftTexels)
		{
			Ev.FailCode = TEXT("FLOWMAP_NEUTRAL_BIAS");
			Ev.FailMsg = FString::Printf(TEXT("Neutral drift %.4f texels > limit %.4f."), Ev.NeutralDriftTexels, Options.MaxNeutralDriftTexels);
		}
		else if (Ev.P95TexelErr > Options.MaxP95TexelError || Ev.MaxTexelErr > Options.MaxWorstTexelError)
		{
			Ev.FailCode = TEXT("FLOWMAP_QUANTIZATION_EXCEEDED");
			Ev.FailMsg = FString::Printf(TEXT("Texel error P95=%.4f [<=%.2f], Max=%.4f [<=%.2f]."),
				Ev.P95TexelErr, Options.MaxP95TexelError, Ev.MaxTexelErr, Options.MaxWorstTexelError);
		}
		else
		{
			Ev.bPassed = true;
		}

		Evals.Add(MoveTemp(Ev));
	}

	// Select lowest-VRAM passing candidate (tie-break: lowest P95TexelErr)
	int32 BestIdx = INDEX_NONE;
	for (int32 i = 0; i < Evals.Num(); ++i)
	{
		if (!Evals[i].bPassed) continue;
		if (BestIdx == INDEX_NONE
			|| Evals[i].VramMiB < Evals[BestIdx].VramMiB - 1e-4
			|| (FMath::Abs(Evals[i].VramMiB - Evals[BestIdx].VramMiB) <= 1e-4 && Evals[i].P95TexelErr < Evals[BestIdx].P95TexelErr))
		{
			BestIdx = i;
		}
	}

	if (BestIdx != INDEX_NONE && Options.bApplySelectedFormat)
	{
		Texture->Modify();
		Texture->CompressionSettings = Evals[BestIdx].Comp;
		Texture->SRGB = false;
		Texture->bFlipGreenChannel = false;
		Texture->PostEditChange();
		ForceTextureResident(Texture);
	}
	else
	{
		Texture->Modify();
		Texture->CompressionSettings = OrigComp;
		Texture->SRGB = OrigSrgb;
		Texture->bFlipGreenChannel = OrigFlipG;
		Texture->PostEditChange();
		ForceTextureResident(Texture);
	}

	TArray<TSharedPtr<FJsonValue>> CandArr;
	for (int32 i = 0; i < Evals.Num(); ++i)
	{
		const FCandidateEval& E = Evals[i];
		TSharedRef<FJsonObject> CObj = MakeShared<FJsonObject>();
		CObj->SetStringField(TEXT("compression"), E.Name);
		CObj->SetStringField(TEXT("actual_platform_format"), E.PlatformFormat);
		CObj->SetNumberField(TEXT("vram_mib"), E.VramMiB);
		CObj->SetNumberField(TEXT("p95_texel_err"), E.P95TexelErr);
		CObj->SetNumberField(TEXT("max_texel_err"), E.MaxTexelErr);
		CObj->SetNumberField(TEXT("neutral_drift_texels"), E.NeutralDriftTexels);
		CObj->SetBoolField(TEXT("passed"), E.bPassed);
		CObj->SetBoolField(TEXT("selected"), i == BestIdx);
		if (!E.FailCode.IsEmpty())
		{
			CObj->SetStringField(TEXT("fail_code"), E.FailCode);
			CObj->SetStringField(TEXT("fail_message"), E.FailMsg);
		}
		CandArr.Add(MakeShared<FJsonValueObject>(CObj));
	}

	const bool bAnyPassed = (BestIdx != INDEX_NONE);
	TSharedRef<FJsonObject> Res = MakeShared<FJsonObject>();
	Res->SetBoolField(TEXT("success"), bAnyPassed);
	if (bAnyPassed)
	{
		Res->SetStringField(TEXT("selected_compression"), Evals[BestIdx].Name);
		Res->SetStringField(TEXT("selected_platform_format"), Evals[BestIdx].PlatformFormat);
		Res->SetNumberField(TEXT("selected_vram_mib"), Evals[BestIdx].VramMiB);
		Res->SetNumberField(TEXT("selected_p95_texel_err"), Evals[BestIdx].P95TexelErr);
	}
	else
	{
		const FString Code = !Evals.IsEmpty() && !Evals[0].FailCode.IsEmpty() ? Evals[0].FailCode : TEXT("ADAPTIVE_FORMAT_NO_PASSING_CANDIDATE");
		const FString Msg = !Evals.IsEmpty() && !Evals[0].FailMsg.IsEmpty() ? Evals[0].FailMsg : TEXT("No candidate texture format passed flowmap precision tolerances.");
		Res->SetStringField(TEXT("error_code"), Code);
		Res->SetStringField(TEXT("error_message"), Msg);
	}
	Res->SetStringField(TEXT("rhi_name"), RHIName);
	Res->SetStringField(TEXT("role"), Options.RoleKey);
	Res->SetStringField(TEXT("vector_semantics"), Options.VectorSemantics);
	Res->SetNumberField(TEXT("max_distortion_strength"), Options.MaxDistortionStrength);
	Res->SetArrayField(TEXT("candidates"), CandArr);
	OutResult = Res;
	return bAnyPassed;
}

bool FVFXForgeTextureFidelityVerifier::VerifyTextureGpuFidelityFromJson(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!Input.IsValid())
	{
		OutResult = MakeTFError(TEXT("INVALID_INPUT"), TEXT("Expected JSON object input."));
		return false;
	}
	FString TexPath, Mode, SourcePng;
	if (!Input->TryGetStringField(TEXT("texture_path"), TexPath) || TexPath.IsEmpty())
	{
		OutResult = MakeTFError(TEXT("MISSING_TEXTURE_PATH"), TEXT("texture_path is required."));
		return false;
	}
	UTexture2D* Tex = LoadObject<UTexture2D>(nullptr, *TexPath);
	if (!Tex)
	{
		OutResult = MakeTFError(TEXT("TEXTURE_NOT_FOUND"), FString::Printf(TEXT("Could not load UTexture2D: %s"), *TexPath));
		return false;
	}
	Input->TryGetStringField(TEXT("mode"), Mode);
	Input->TryGetStringField(TEXT("source_png_path"), SourcePng);

	if (Mode.Equals(TEXT("packed_rgba"), ESearchCase::IgnoreCase))
	{
		bool bQuad = false;
		Input->TryGetBoolField(TEXT("check_quadrant_isolation"), bQuad);
		return VerifyPackedRGBAFidelity(Tex, SourcePng, bQuad, OutResult);
	}
	if (Mode.Equals(TEXT("normal"), ESearchCase::IgnoreCase))
	{
		bool bDx = true;
		Input->TryGetBoolField(TEXT("source_is_directx"), bDx);
		return VerifyNormalMapFidelity(Tex, SourcePng, bDx, OutResult);
	}
	if (Mode.Equals(TEXT("periodic_mip"), ESearchCase::IgnoreCase))
	{
		double MaxM = 5.0;
		Input->TryGetNumberField(TEXT("max_mip_level"), MaxM);
		return VerifyPeriodicMipSeamFidelity(Tex, static_cast<int32>(MaxM), OutResult);
	}
	if (Mode.Equals(TEXT("flowmap_adaptive"), ESearchCase::IgnoreCase))
	{
		FVFXAdaptiveFormatOptions Opts;
		double MaxD = 0.08;
		if (Input->TryGetNumberField(TEXT("max_distortion_strength"), MaxD)) Opts.MaxDistortionStrength = static_cast<float>(MaxD);
		Input->TryGetBoolField(TEXT("apply_selected_format"), Opts.bApplySelectedFormat);
		const TArray<TSharedPtr<FJsonValue>>* Cands = nullptr;
		if (Input->TryGetArrayField(TEXT("candidate_formats"), Cands) && Cands && !Cands->IsEmpty())
		{
			Opts.CandidateFormats.Reset();
			for (const TSharedPtr<FJsonValue>& V : *Cands)
			{
				if (V.IsValid() && V->Type == EJson::String) Opts.CandidateFormats.Add(V->AsString());
			}
		}
		return EvaluateAdaptiveFormatCandidates(Tex, SourcePng, Opts, OutResult);
	}

	OutResult = MakeTFError(TEXT("INVALID_MODE"), TEXT("mode must be one of: packed_rgba, normal, periodic_mip, flowmap_adaptive."));
	return false;
}
