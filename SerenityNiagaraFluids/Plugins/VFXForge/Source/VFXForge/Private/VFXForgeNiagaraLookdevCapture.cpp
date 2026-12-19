#include "VFXForgeNiagaraLookdevCapture.h"

#include "AssetCompilingManager.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/CameraTypes.h"
#include "Components/SceneCaptureComponent2D.h"
#include "ContentStreaming.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "Engine/Scene.h"
#include "Engine/StreamableRenderAsset.h"
#include "Engine/Texture.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "IPlatformCrypto.h"
#include "ImageUtils.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Misc/App.h"
#include "Misc/DateTime.h"
#include "Misc/EngineVersion.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraComponent.h"
#include "NiagaraDataInterfaceTexture.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraGpuComputeDispatchInterface.h"
#include "NiagaraRendererProperties.h"
#include "NiagaraScript.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraSystem.h"
#include "Stateless/NiagaraStatelessEmitter.h"
#include "NiagaraSystemInstanceController.h"
#include "NiagaraTypes.h"
#include "NiagaraUserRedirectionParameterStore.h"
#include "PreviewScene.h"
#include "RHI.h"
#include "RHIGlobals.h"
#include "RenderingThread.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "TextureResource.h"
#include "UObject/Package.h"

namespace
{
TSharedRef<FJsonObject> MakeLookdevError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
	Obj->SetBoolField(TEXT("success"), false);
	Obj->SetStringField(TEXT("error_code"), Code);
	Obj->SetStringField(TEXT("error_message"), Message);
	return Obj;
}

uint8 LinearToSRGBByteFast(float Lin)
{
	const float C = FMath::Clamp(Lin, 0.0f, 1.0f);
	const float S = (C <= 0.0031308f) ? (12.92f * C) : (1.055f * FMath::Pow(C, 1.0f / 2.4f) - 0.055f);
	return static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(S * 255.0f), 0, 255));
}

FString Sha256BytesHex(const TArrayView<const uint8>& Data)
{
	TUniquePtr<FEncryptionContext> Ctx = IPlatformCrypto::Get().CreateContext();
	if (!Ctx.IsValid())
	{
		return FString();
	}
	TArray<uint8> Digest;
	if (!Ctx->CalcSHA256(Data, Digest) || Digest.Num() != 32)
	{
		return FString();
	}
	return BytesToHex(Digest.GetData(), Digest.Num()).ToLower();
}

bool SaveLinearFrameAsPng(
	const TArray<FLinearColor>& Pixels,
	int32 Width,
	int32 Height,
	const FString& FilePath,
	FString& OutSha256,
	int64& OutBytes)
{
	if (Pixels.Num() < Width * Height || Width <= 0 || Height <= 0)
	{
		return false;
	}
	TArray<uint8> BGRA;
	BGRA.SetNumUninitialized(Width * Height * 4);
	for (int32 i = 0; i < Width * Height; ++i)
	{
		const FLinearColor& C = Pixels[i];
		BGRA[i * 4 + 0] = LinearToSRGBByteFast(C.B);
		BGRA[i * 4 + 1] = LinearToSRGBByteFast(C.G);
		BGRA[i * 4 + 2] = LinearToSRGBByteFast(C.R);
		BGRA[i * 4 + 3] = 255;
	}

	IImageWrapperModule& ImgMod = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	TSharedPtr<IImageWrapper> Wrapper = ImgMod.CreateImageWrapper(EImageFormat::PNG);
	if (!Wrapper.IsValid() || !Wrapper->SetRaw(BGRA.GetData(), BGRA.Num(), Width, Height, ERGBFormat::BGRA, 8))
	{
		return false;
	}
	const TArray64<uint8>& Compressed = Wrapper->GetCompressed(0);
	if (Compressed.Num() <= 0)
	{
		return false;
	}
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(FilePath), true);
	if (!FFileHelper::SaveArrayToFile(Compressed, *FilePath))
	{
		return false;
	}
	OutBytes = Compressed.Num();
	OutSha256 = Sha256BytesHex(TArrayView<const uint8>(Compressed.GetData(), static_cast<int32>(Compressed.Num())));
	return true;
}

void DrawSmallLabel(TArray<FColor>& Canvas, int32 CanvasW, int32 CanvasH, int32 StartX, int32 StartY, const FString& Text, FColor Color = FColor(232, 236, 242, 255))
{
	static const TCHAR* Alphabet = TEXT("0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ.-_/:=() ");
	static const char* Glyphs[] = {
		"111101101101111","010110010010111","111001111100111","111001111001111","101101111001001",
		"111100111001111","111100111101111","111001010010010","111101111101111","111101111001111",
		"010101111101101","110101110101110","111100100100111","110101101101110","111100110100111",
		"111100110100100","111100101101111","101101111101101","111010010010111","001001001101111",
		"101101110101101","100100100100111","101111111101101","101111111111101","111101101101111",
		"111101111100100","111101101111001","110101110101101","111100111001111","111010010010010",
		"101101101101111","101101101101010","101101111111101","101101010101101","101101010010010",
		"111001010100111","000000000000010","000000111000000","000000000000111","001001010100100",
		"000010000010000","000111000111000","010100100100010","010001001001010","000000000000000"
	};
	int32 X = StartX;
	for (TCHAR RawCh : Text.ToUpper())
	{
		const TCHAR* Found = FCString::Strchr(Alphabet, RawCh);
		if (Found)
		{
			const char* G = Glyphs[Found - Alphabet];
			for (int32 Gy = 0; Gy < 5; ++Gy)
			{
				for (int32 Gx = 0; Gx < 3; ++Gx)
				{
					if (G[Gy * 3 + Gx] == '1')
					{
						for (int32 Sy = 0; Sy < 2; ++Sy)
						{
							for (int32 Sx = 0; Sx < 2; ++Sx)
							{
								const int32 Px = X + Gx * 2 + Sx;
								const int32 Py = StartY + Gy * 2 + Sy;
								if (Px >= 0 && Px < CanvasW && Py >= 0 && Py < CanvasH)
								{
									Canvas[Py * CanvasW + Px] = Color;
								}
							}
						}
					}
				}
			}
		}
		X += 8;
	}
}

struct FFrameMetrics
{
	double MeanLuma = 0.0;
	double P95Luma = 0.0;
	double P99RGB = 0.0;
	double MaxRGB = 0.0;
	double ActiveCoverage = 0.0;
	double EdgeTopTouch = 0.0;
	double EdgeBottomTouch = 0.0;
	double EdgeLeftTouch = 0.0;
	double EdgeRightTouch = 0.0;
	double MaxEdgeTouch = 0.0;
	double CentroidU = 0.5;
	double CentroidV = 0.5;
	double MeanAbsFrameDelta = 0.0;
	double OpticalSpeedP50PxPerSec = 0.0;
};

/**
 * Fast 2D Horn-Schunck / Lucas-Kanade local gradient optical speed estimator on downsampled 384x216 BT.709 luma
 * so lookdev captures and parameter sweeps report real screen-space motion speed in < 3 ms per frame pair.
 */
double EstimateOpticalSpeedP50PxPerSec(
	const TArray<float>& PrevLuma,
	const TArray<float>& CurrLuma,
	int32 Width,
	int32 Height,
	double DtSeconds)
{
	if (PrevLuma.Num() != Width * Height || CurrLuma.Num() != Width * Height || Width < 16 || Height < 16 || DtSeconds <= 1e-6)
	{
		return 0.0;
	}

	const int32 GridW = FMath::Min(Width, 192);
	const int32 GridH = FMath::Max(16, (Height * GridW) / FMath::Max(1, Width));
	auto SampleDown = [&](const TArray<float>& Src) -> TArray<float>
	{
		TArray<float> Out;
		Out.SetNumZeroed(GridW * GridH);
		for (int32 gy = 0; gy < GridH; ++gy)
		{
			const int32 y0 = (gy * Height) / GridH;
			const int32 y1 = FMath::Max(y0 + 1, ((gy + 1) * Height) / GridH);
			for (int32 gx = 0; gx < GridW; ++gx)
			{
				const int32 x0 = (gx * Width) / GridW;
				const int32 x1 = FMath::Max(x0 + 1, ((gx + 1) * Width) / GridW);
				double Sum = 0.0;
				int32 Cnt = 0;
				for (int32 y = y0; y < y1 && y < Height; ++y)
				{
					for (int32 x = x0; x < x1 && x < Width; ++x)
					{
						Sum += Src[y * Width + x];
						++Cnt;
					}
				}
				Out[gy * GridW + gx] = Cnt > 0 ? static_cast<float>(Sum / Cnt) : 0.0f;
			}
		}
		return Out;
	};

	const TArray<float> L0 = SampleDown(PrevLuma);
	const TArray<float> L1 = SampleDown(CurrLuma);
	const double ScaleToFullPx = static_cast<double>(Width) / static_cast<double>(GridW);

	TArray<double> Speeds;
	Speeds.Reserve((GridW / 4) * (GridH / 4));

	// 5x5 Lucas-Kanade window on active textured blocks
	for (int32 cy = 3; cy < GridH - 3; cy += 2)
	{
		for (int32 cx = 3; cx < GridW - 3; cx += 2)
		{
			if (L0[cy * GridW + cx] < 0.015f && L1[cy * GridW + cx] < 0.015f)
			{
				continue;
			}
			double Sxx = 0.0, Syy = 0.0, Sxy = 0.0, Sxt = 0.0, Syt = 0.0;
			for (int32 wy = -2; wy <= 2; ++wy)
			{
				for (int32 wx = -2; wx <= 2; ++wx)
				{
					const int32 x = cx + wx;
					const int32 y = cy + wy;
					const double Ix = 0.5 * (static_cast<double>(L0[y * GridW + x + 1] - L0[y * GridW + x - 1])
						+ static_cast<double>(L1[y * GridW + x + 1] - L1[y * GridW + x - 1])) * 0.5;
					const double Iy = 0.5 * (static_cast<double>(L0[(y + 1) * GridW + x] - L0[(y - 1) * GridW + x])
						+ static_cast<double>(L1[(y + 1) * GridW + x] - L1[(y - 1) * GridW + x])) * 0.5;
					const double It = static_cast<double>(L1[y * GridW + x] - L0[y * GridW + x]);
					Sxx += Ix * Ix;
					Syy += Iy * Iy;
					Sxy += Ix * Iy;
					Sxt += Ix * It;
					Syt += Iy * It;
				}
			}
			const double Trace = Sxx + Syy;
			const double Det = Sxx * Syy - Sxy * Sxy;
			// Reject aperture-ambiguous / textureless blocks (Harris eigenvalue check)
			if (Trace < 1e-5 || Det < 1e-9 || (Det / (Trace * Trace)) < 0.015)
			{
				continue;
			}
			const double Vx = (-Syy * Sxt + Sxy * Syt) / Det;
			const double Vy = (Sxy * Sxt - Sxx * Syt) / Det;
			const double DispGrid = FMath::Sqrt(Vx * Vx + Vy * Vy);
			if (FMath::IsFinite(DispGrid) && DispGrid <= 12.0)
			{
				Speeds.Add((DispGrid * ScaleToFullPx) / DtSeconds);
			}
		}
	}

	if (Speeds.Num() < 8)
	{
		return 0.0;
	}
	Speeds.Sort();
	return Speeds[Speeds.Num() / 2];
}

FFrameMetrics ComputeFrameMetrics(
	const TArray<FLinearColor>& Pixels,
	int32 Width,
	int32 Height,
	double ActiveThreshold,
	int32 EdgeBandPx,
	const TArray<float>* OptionalPrevLuma,
	TArray<float>& OutCurrLuma,
	double FrameIntervalSeconds)
{
	FFrameMetrics M;
	const int32 Total = Width * Height;
	if (Pixels.Num() < Total || Width <= 0 || Height <= 0)
	{
		return M;
	}

	OutCurrLuma.SetNumUninitialized(Total);
	constexpr int32 HistBins = 1024;
	constexpr double HistMax = 4.0;
	int32 LumaHist[HistBins] = { 0 };
	int32 RgbHist[HistBins] = { 0 };

	double SumLuma = 0.0;
	double WeightedU = 0.0;
	double WeightedV = 0.0;
	int64 ActiveCount = 0;
	int64 TopActive = 0, TopTotal = 0;
	int64 BottomActive = 0, BottomTotal = 0;
	int64 LeftActive = 0, LeftTotal = 0;
	int64 RightActive = 0, RightTotal = 0;
	const int32 Band = FMath::Clamp(EdgeBandPx, 1, FMath::Max(1, FMath::Min(Width, Height) / 10));

	for (int32 Y = 0; Y < Height; ++Y)
	{
		const bool bTop = (Y < Band);
		const bool bBottom = (Y >= Height - Band);
		const double V = (static_cast<double>(Y) + 0.5) / static_cast<double>(Height);
		for (int32 X = 0; X < Width; ++X)
		{
			const int32 Idx = Y * Width + X;
			const FLinearColor& C = Pixels[Idx];
			const double R = FMath::Max(0.0, static_cast<double>(C.R));
			const double G = FMath::Max(0.0, static_cast<double>(C.G));
			const double B = FMath::Max(0.0, static_cast<double>(C.B));
			const double Luma = 0.2126 * R + 0.7152 * G + 0.0722 * B;
			const double Peak = FMath::Max3(R, G, B);
			OutCurrLuma[Idx] = static_cast<float>(Luma);

			SumLuma += Luma;
			if (Peak > M.MaxRGB)
			{
				M.MaxRGB = Peak;
			}
			const int32 LBin = FMath::Clamp(static_cast<int32>((Luma / HistMax) * (HistBins - 1)), 0, HistBins - 1);
			const int32 PBin = FMath::Clamp(static_cast<int32>((Peak / HistMax) * (HistBins - 1)), 0, HistBins - 1);
			++LumaHist[LBin];
			++RgbHist[PBin];

			const bool bActive = (Luma > ActiveThreshold || Peak > ActiveThreshold * 1.25);
			if (bActive)
			{
				++ActiveCount;
				const double U = (static_cast<double>(X) + 0.5) / static_cast<double>(Width);
				WeightedU += U * Luma;
				WeightedV += V * Luma;
			}
			if (bTop) { ++TopTotal; if (bActive) ++TopActive; }
			if (bBottom) { ++BottomTotal; if (bActive) ++BottomActive; }
			if (X < Band) { ++LeftTotal; if (bActive) ++LeftActive; }
			if (X >= Width - Band) { ++RightTotal; if (bActive) ++RightActive; }
		}
	}

	M.MeanLuma = SumLuma / static_cast<double>(Total);
	M.ActiveCoverage = static_cast<double>(ActiveCount) / static_cast<double>(Total);
	if (SumLuma > 1e-6 && ActiveCount > 0)
	{
		// Recompute normalized centroid over active energy
		double ActiveEnergy = 0.0;
		for (int32 Idx = 0; Idx < Total; ++Idx)
		{
			if (OutCurrLuma[Idx] > ActiveThreshold)
			{
				ActiveEnergy += OutCurrLuma[Idx];
			}
		}
		if (ActiveEnergy > 1e-6)
		{
			M.CentroidU = FMath::Clamp(WeightedU / ActiveEnergy, 0.0, 1.0);
			M.CentroidV = FMath::Clamp(WeightedV / ActiveEnergy, 0.0, 1.0);
		}
	}

	auto PercentileFromHist = [&](const int32* Hist, double Pct) -> double
	{
		const int64 Target = FMath::Clamp<int64>(FMath::RoundToInt64(Pct * Total), 0, Total - 1);
		int64 Acc = 0;
		for (int32 b = 0; b < HistBins; ++b)
		{
			Acc += Hist[b];
			if (Acc > Target)
			{
				return (static_cast<double>(b) + 0.5) / static_cast<double>(HistBins - 1) * HistMax;
			}
		}
		return M.MaxRGB;
	};
	M.P95Luma = PercentileFromHist(LumaHist, 0.95);
	M.P99RGB = PercentileFromHist(RgbHist, 0.99);

	M.EdgeTopTouch = TopTotal > 0 ? static_cast<double>(TopActive) / static_cast<double>(TopTotal) : 0.0;
	M.EdgeBottomTouch = BottomTotal > 0 ? static_cast<double>(BottomActive) / static_cast<double>(BottomTotal) : 0.0;
	M.EdgeLeftTouch = LeftTotal > 0 ? static_cast<double>(LeftActive) / static_cast<double>(LeftTotal) : 0.0;
	M.EdgeRightTouch = RightTotal > 0 ? static_cast<double>(RightActive) / static_cast<double>(RightTotal) : 0.0;
	M.MaxEdgeTouch = FMath::Max(FMath::Max(M.EdgeTopTouch, M.EdgeBottomTouch), FMath::Max(M.EdgeLeftTouch, M.EdgeRightTouch));

	if (OptionalPrevLuma && OptionalPrevLuma->Num() == Total)
	{
		double DiffSum = 0.0;
		for (int32 Idx = 0; Idx < Total; ++Idx)
		{
			DiffSum += FMath::Abs(static_cast<double>(OutCurrLuma[Idx]) - static_cast<double>((*OptionalPrevLuma)[Idx]));
		}
		M.MeanAbsFrameDelta = DiffSum / static_cast<double>(Total);
		M.OpticalSpeedP50PxPerSec = EstimateOpticalSpeedP50PxPerSec(*OptionalPrevLuma, OutCurrLuma, Width, Height, FrameIntervalSeconds);
	}
	return M;
}

TSharedRef<FJsonObject> FrameMetricsToJson(const FFrameMetrics& M, int32 FrameIndex, int32 SimTick, double SimTimeSec)
{
	TSharedRef<FJsonObject> J = MakeShared<FJsonObject>();
	J->SetNumberField(TEXT("frame_index"), FrameIndex);
	J->SetNumberField(TEXT("sim_tick"), SimTick);
	J->SetNumberField(TEXT("sim_time_seconds"), SimTimeSec);
	J->SetNumberField(TEXT("mean_luma"), M.MeanLuma);
	J->SetNumberField(TEXT("p95_luma"), M.P95Luma);
	J->SetNumberField(TEXT("p99_rgb"), M.P99RGB);
	J->SetNumberField(TEXT("max_rgb"), M.MaxRGB);
	J->SetNumberField(TEXT("active_coverage"), M.ActiveCoverage);
	J->SetNumberField(TEXT("edge_top_touch_ratio"), M.EdgeTopTouch);
	J->SetNumberField(TEXT("edge_bottom_touch_ratio"), M.EdgeBottomTouch);
	J->SetNumberField(TEXT("edge_left_touch_ratio"), M.EdgeLeftTouch);
	J->SetNumberField(TEXT("edge_right_touch_ratio"), M.EdgeRightTouch);
	J->SetNumberField(TEXT("max_edge_touch_ratio"), M.MaxEdgeTouch);
	J->SetNumberField(TEXT("centroid_u"), M.CentroidU);
	J->SetNumberField(TEXT("centroid_v"), M.CentroidV);
	J->SetNumberField(TEXT("mean_abs_frame_delta"), M.MeanAbsFrameDelta);
	J->SetNumberField(TEXT("optical_speed_p50_px_per_sec"), M.OpticalSpeedP50PxPerSec);
	return J;
}

bool ParseJsonVec(const TSharedPtr<FJsonValue>& Val, TArray<double>& OutNums, int32 MinComponents, int32 MaxComponents)
{
	OutNums.Reset();
	if (!Val.IsValid())
	{
		return false;
	}
	if (Val->Type == EJson::Array)
	{
		const TArray<TSharedPtr<FJsonValue>>& Arr = Val->AsArray();
		if (Arr.Num() < MinComponents || Arr.Num() > MaxComponents)
		{
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Elem : Arr)
		{
			double V = 0.0;
			if (!Elem.IsValid() || !Elem->TryGetNumber(V) || !FMath::IsFinite(V))
			{
				return false;
			}
			OutNums.Add(V);
		}
		return true;
	}
	if (Val->Type == EJson::Object)
	{
		const TSharedPtr<FJsonObject> Obj = Val->AsObject();
		if (!Obj.IsValid())
		{
			return false;
		}
		const TCHAR* XYZW[] = { TEXT("x"), TEXT("y"), TEXT("z"), TEXT("w") };
		const TCHAR* RGBA[] = { TEXT("r"), TEXT("g"), TEXT("b"), TEXT("a") };
		const bool bUseColor = Obj->HasField(TEXT("r")) || Obj->HasField(TEXT("g")) || Obj->HasField(TEXT("b"));
		const TCHAR* const* Keys = bUseColor ? RGBA : XYZW;
		for (int32 i = 0; i < MaxComponents; ++i)
		{
			if (!Obj->HasField(Keys[i]))
			{
				if (i >= MinComponents)
				{
					break;
				}
				return false;
			}
			double V = 0.0;
			if (!Obj->TryGetNumberField(Keys[i], V) || !FMath::IsFinite(V))
			{
				return false;
			}
			OutNums.Add(V);
		}
		return OutNums.Num() >= MinComponents && OutNums.Num() <= MaxComponents;
	}
	return false;
}

bool ConfigureCaptureCamera(
	const TSharedPtr<FJsonObject>& Input,
	UWorld* ActiveWorld,
	const FVector& DefaultTargetOrigin,
	USceneCaptureComponent2D& CaptureComp,
	TSharedRef<FJsonObject> OutCameraMeta,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	FString TonemapMode = TEXT("aces_tonemapped");
	if (Input->HasField(TEXT("tonemap_mode")))
	{
		Input->TryGetStringField(TEXT("tonemap_mode"), TonemapMode);
	}
	const bool bAces = !TonemapMode.Equals(TEXT("linear_hdr"), ESearchCase::IgnoreCase);

	CaptureComp.ProjectionType = ECameraProjectionMode::Perspective;
	CaptureComp.bCaptureEveryFrame = false;
	CaptureComp.bCaptureOnMovement = false;
	CaptureComp.bAlwaysPersistRenderingState = true;
	CaptureComp.CaptureSource = bAces ? ESceneCaptureSource::SCS_FinalToneCurveHDR : ESceneCaptureSource::SCS_SceneColorHDR;
	CaptureComp.ShowFlags.SetMotionBlur(false);
	CaptureComp.ShowFlags.SetTemporalAA(false);
	CaptureComp.ShowFlags.SetAntiAliasing(false);
	CaptureComp.ShowFlags.SetTonemapper(bAces);
	CaptureComp.ShowFlags.SetPostProcessing(bAces);

	bool bResolvedCameraActor = false;
	FString CameraLabel, CameraObjectPath;
	Input->TryGetStringField(TEXT("camera_actor_label"), CameraLabel);
	Input->TryGetStringField(TEXT("camera_object_path"), CameraObjectPath);

	if (!CameraLabel.IsEmpty() || !CameraObjectPath.IsEmpty())
	{
		AActor* CamActor = nullptr;
		if (!CameraObjectPath.IsEmpty())
		{
			CamActor = Cast<AActor>(StaticFindObject(AActor::StaticClass(), nullptr, *CameraObjectPath));
		}
		else if (ActiveWorld)
		{
			for (TActorIterator<AActor> It(ActiveWorld); It; ++It)
			{
				if (It->GetActorLabel().Equals(CameraLabel, ESearchCase::IgnoreCase) || It->GetName().Equals(CameraLabel, ESearchCase::IgnoreCase))
				{
					CamActor = *It;
					break;
				}
			}
		}
		if (!CamActor)
		{
			OutErrorCode = TEXT("CAMERA_ACTOR_NOT_FOUND");
			OutErrorMessage = FString::Printf(TEXT("Could not resolve camera actor '%s%s'."), *CameraLabel, *CameraObjectPath);
			return false;
		}
		UCameraComponent* CamComp = CamActor->FindComponentByClass<UCameraComponent>();
		if (CamComp)
		{
			FMinimalViewInfo ViewInfo;
			CamComp->GetCameraView(0.0f, ViewInfo);
			CaptureComp.SetWorldLocationAndRotation(ViewInfo.Location, ViewInfo.Rotation);
			CaptureComp.FOVAngle = ViewInfo.FOV;
			if (bAces)
			{
				CaptureComp.PostProcessSettings = ViewInfo.PostProcessSettings;
				CaptureComp.PostProcessBlendWeight = ViewInfo.PostProcessBlendWeight;
			}
		}
		else
		{
			CaptureComp.SetWorldLocationAndRotation(CamActor->GetActorLocation(), CamActor->GetActorRotation());
			CaptureComp.FOVAngle = 60.0f;
		}
		bResolvedCameraActor = true;
		OutCameraMeta->SetStringField(TEXT("source"), TEXT("camera_actor"));
		OutCameraMeta->SetStringField(TEXT("camera_actor"), CamActor->GetPathName());
	}
	else
	{
		FVector CamLoc = DefaultTargetOrigin + FVector(-450.0, 0.0, 140.0);
		if (Input->HasField(TEXT("camera_location")))
		{
			TArray<double> Coords;
			if (!ParseJsonVec(Input->TryGetField(TEXT("camera_location")), Coords, 3, 3))
			{
				OutErrorCode = TEXT("INVALID_ARGUMENT");
				OutErrorMessage = TEXT("camera_location must be {x,y,z} or [x,y,z].");
				return false;
			}
			CamLoc = FVector(Coords[0], Coords[1], Coords[2]);
		}

		FRotator CamRot = (DefaultTargetOrigin - CamLoc).Rotation();
		if (Input->HasField(TEXT("camera_rotation")))
		{
			const TSharedPtr<FJsonObject>* RotObj = nullptr;
			if (Input->TryGetObjectField(TEXT("camera_rotation"), RotObj) && RotObj && RotObj->IsValid())
			{
				double Pitch = 0.0, Yaw = 0.0, Roll = 0.0;
				(*RotObj)->TryGetNumberField(TEXT("pitch"), Pitch);
				(*RotObj)->TryGetNumberField(TEXT("yaw"), Yaw);
				(*RotObj)->TryGetNumberField(TEXT("roll"), Roll);
				CamRot = FRotator(Pitch, Yaw, Roll);
			}
			else
			{
				TArray<double> Angles;
				if (!ParseJsonVec(Input->TryGetField(TEXT("camera_rotation")), Angles, 3, 3))
				{
					OutErrorCode = TEXT("INVALID_ARGUMENT");
					OutErrorMessage = TEXT("camera_rotation must be {pitch,yaw,roll} or [pitch,yaw,roll].");
					return false;
				}
				CamRot = FRotator(Angles[0], Angles[1], Angles[2]);
			}
		}
		else if (Input->HasField(TEXT("look_at_location")))
		{
			TArray<double> Target;
			if (!ParseJsonVec(Input->TryGetField(TEXT("look_at_location")), Target, 3, 3))
			{
				OutErrorCode = TEXT("INVALID_ARGUMENT");
				OutErrorMessage = TEXT("look_at_location must be {x,y,z} or [x,y,z].");
				return false;
			}
			CamRot = (FVector(Target[0], Target[1], Target[2]) - CamLoc).Rotation();
		}

		double FovDeg = 60.0;
		if (Input->HasField(TEXT("fov_degrees")))
		{
			if (!Input->TryGetNumberField(TEXT("fov_degrees"), FovDeg) || !FMath::IsFinite(FovDeg) || FovDeg < 10.0 || FovDeg > 150.0)
			{
				OutErrorCode = TEXT("INVALID_ARGUMENT");
				OutErrorMessage = TEXT("fov_degrees must be in [10, 150].");
				return false;
			}
		}
		CaptureComp.SetWorldLocationAndRotation(CamLoc, CamRot);
		CaptureComp.FOVAngle = static_cast<float>(FovDeg);
		OutCameraMeta->SetStringField(TEXT("source"), TEXT("explicit_transform"));
	}

	// Deterministic exposure lock for ACES tonemapping so auto-exposure never drifts across sweep variants
	bool bLockExposure = true;
	if (Input->HasField(TEXT("lock_manual_exposure")))
	{
		Input->TryGetBoolField(TEXT("lock_manual_exposure"), bLockExposure);
	}
	if (bAces && (bLockExposure || Input->HasField(TEXT("manual_exposure_ev100")) || !bResolvedCameraActor))
	{
		double Ev100 = 0.0;
		if (Input->HasField(TEXT("manual_exposure_ev100")))
		{
			if (!Input->TryGetNumberField(TEXT("manual_exposure_ev100"), Ev100) || !FMath::IsFinite(Ev100) || Ev100 < -16.0 || Ev100 > 16.0)
			{
				OutErrorCode = TEXT("INVALID_ARGUMENT");
				OutErrorMessage = TEXT("manual_exposure_ev100 must be in [-16, 16].");
				return false;
			}
		}
		CaptureComp.PostProcessBlendWeight = 1.0f;
		CaptureComp.PostProcessSettings.bOverride_AutoExposureMethod = true;
		CaptureComp.PostProcessSettings.AutoExposureMethod = EAutoExposureMethod::AEM_Manual;
		CaptureComp.PostProcessSettings.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
		CaptureComp.PostProcessSettings.AutoExposureApplyPhysicalCameraExposure = false;
		CaptureComp.PostProcessSettings.bOverride_AutoExposureBias = true;
		CaptureComp.PostProcessSettings.AutoExposureBias = static_cast<float>(Ev100);
		CaptureComp.ShowFlags.SetEyeAdaptation(true);
		OutCameraMeta->SetNumberField(TEXT("manual_exposure_ev100"), Ev100);
	}

	OutCameraMeta->SetStringField(TEXT("tonemap_mode"), bAces ? TEXT("aces_tonemapped") : TEXT("linear_hdr"));
	OutCameraMeta->SetStringField(TEXT("location"), CaptureComp.GetComponentLocation().ToString());
	OutCameraMeta->SetStringField(TEXT("rotation"), CaptureComp.GetComponentRotation().ToString());
	OutCameraMeta->SetNumberField(TEXT("fov_degrees"), CaptureComp.FOVAngle);
	return true;
}

bool ValidateSystemReadyToSimulate(UNiagaraSystem& System, FString& OutErrorCode, FString& OutErrorMessage)
{
	if (System.HasOutstandingCompilationRequests(true))
	{
		System.WaitForCompilationComplete(true, false);
	}
	if (System.HasOutstandingCompilationRequests(true))
	{
		OutErrorCode = TEXT("COMPILE_PENDING");
		OutErrorMessage = TEXT("Niagara System still has outstanding shader/VM compilation requests.");
		return false;
	}
	if (!System.GetSystemSpawnScript() || !System.GetSystemUpdateScript())
	{
		OutErrorCode = TEXT("HYDRATION_REQUIRED");
		OutErrorMessage = TEXT("System spawn/update scripts are missing.");
		return false;
	}
	if (System.GetSystemSpawnScript()->GetLastCompileStatus() == ENiagaraScriptCompileStatus::NCS_Error
		|| System.GetSystemUpdateScript()->GetLastCompileStatus() == ENiagaraScriptCompileStatus::NCS_Error)
	{
		OutErrorCode = TEXT("COMPILE_ERRORS");
		OutErrorMessage = TEXT("Niagara System spawn/update script has compile errors.");
		return false;
	}
	for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
	{
		if (!Handle.GetIsEnabled())
		{
			continue;
		}
		const FVersionedNiagaraEmitterData* Data = Handle.GetEmitterData();
		if (!Data)
		{
			continue;
		}
		if (Data->SimTarget == ENiagaraSimTarget::GPUComputeSim)
		{
			const UNiagaraScript* GpuScript = Data->GetGPUComputeScript();
			if (!GpuScript || GpuScript->GetLastCompileStatus() == ENiagaraScriptCompileStatus::NCS_Error)
			{
				OutErrorCode = TEXT("COMPILE_ERRORS");
				OutErrorMessage = FString::Printf(TEXT("GPU emitter '%s' has compile errors or uncompiled GPU compute script."), *Handle.GetName().ToString());
				return false;
			}
		}
	}
	return true;
}
} // namespace

UTexture2D* FVFXForgeNiagaraLookdevCapture::CreateSolidColorTransientTexture(uint8 R, uint8 G, uint8 B, uint8 A, int32 Size)
{
	const int32 ClampedSize = FMath::Clamp(Size, 4, 256);
	UTexture2D* Tex = UTexture2D::CreateTransient(ClampedSize, ClampedSize, PF_B8G8R8A8);
	if (!Tex || !Tex->GetPlatformData() || Tex->GetPlatformData()->Mips.IsEmpty())
	{
		return nullptr;
	}
	Tex->SRGB = false;
	Tex->CompressionSettings = TC_VectorDisplacementmap;
	Tex->Filter = TF_Nearest;
	Tex->NeverStream = true;

	FTexture2DMipMap& Mip = Tex->GetPlatformData()->Mips[0];
	void* RawData = Mip.BulkData.Lock(LOCK_READ_WRITE);
	if (!RawData)
	{
		Mip.BulkData.Unlock();
		return nullptr;
	}
	uint8* Bytes = static_cast<uint8*>(RawData);
	const int32 PixelCount = ClampedSize * ClampedSize;
	for (int32 i = 0; i < PixelCount; ++i)
	{
		Bytes[i * 4 + 0] = B;
		Bytes[i * 4 + 1] = G;
		Bytes[i * 4 + 2] = R;
		Bytes[i * 4 + 3] = A;
	}
	Mip.BulkData.Unlock();
	Tex->UpdateResource();
	FlushRenderingCommands();
	return Tex;
}

bool FVFXForgeNiagaraLookdevCapture::ApplyUserParameterOverrides(
	UNiagaraSystem& System,
	UNiagaraComponent& Component,
	const TSharedPtr<FJsonObject>& UserParameters,
	TArray<TStrongObjectPtr<UTexture2D>>& OutTransientTextures,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	if (!UserParameters.IsValid() || UserParameters->Values.IsEmpty())
	{
		return true;
	}

	TArray<FNiagaraVariable> ExposedVars;
	System.GetExposedParameters().GetUserParameters(ExposedVars);

	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : UserParameters->Values)
	{
		FNiagaraVariableBase Wanted(FNiagaraTypeDefinition::GetFloatDef(), FName(*Pair.Key));
		FNiagaraUserRedirectionParameterStore::MakeUserVariable(Wanted);

		const FNiagaraVariable* MatchedVar = nullptr;
		TArray<FString> AvailableNames;
		for (const FNiagaraVariable& Candidate : ExposedVars)
		{
			FNiagaraVariableBase Qualified = Candidate;
			FNiagaraUserRedirectionParameterStore::MakeUserVariable(Qualified);
			AvailableNames.Add(Qualified.GetName().ToString());
			if (Qualified.GetName().ToString().Equals(Wanted.GetName().ToString(), ESearchCase::IgnoreCase))
			{
				MatchedVar = &Candidate;
			}
		}
		if (!MatchedVar)
		{
			OutErrorCode = TEXT("USER_PARAMETER_NOT_FOUND");
			OutErrorMessage = FString::Printf(
				TEXT("User parameter '%s' does not exist on %s. Exposed parameters: [%s]"),
				*Pair.Key,
				*System.GetPathName(),
				*FString::Join(AvailableNames, TEXT(", ")));
			return false;
		}

		FNiagaraVariableBase QualifiedTarget = *MatchedVar;
		FNiagaraUserRedirectionParameterStore::MakeUserVariable(QualifiedTarget);
		const FName QualifiedFName = QualifiedTarget.GetName();
		const FNiagaraTypeDefinition& TypeDef = MatchedVar->GetType();
		UClass* TypeClass = TypeDef.GetClass();
		const TSharedPtr<FJsonValue>& Val = Pair.Value;

		if (TypeClass && (TypeClass->IsChildOf(UNiagaraDataInterfaceTexture::StaticClass()) || TypeClass->IsChildOf(UTexture::StaticClass())))
		{
			FString TexToken;
			if (!Val.IsValid() || !Val->TryGetString(TexToken) || TexToken.IsEmpty())
			{
				OutErrorCode = TEXT("PARAMETER_TYPE_MISMATCH");
				OutErrorMessage = FString::Printf(TEXT("Texture parameter '%s' requires a non-empty asset path or '__SOLID_BLACK__' / '__SOLID_WHITE__'."), *Pair.Key);
				return false;
			}
			UTexture* ResolvedTex = nullptr;
			if (TexToken.Equals(TEXT("__SOLID_BLACK__"), ESearchCase::IgnoreCase))
			{
				UTexture2D* Solid = CreateSolidColorTransientTexture(0, 0, 0, 255, 32);
				if (Solid)
				{
					OutTransientTextures.Emplace(Solid);
					ResolvedTex = Solid;
				}
			}
			else if (TexToken.Equals(TEXT("__SOLID_WHITE__"), ESearchCase::IgnoreCase))
			{
				UTexture2D* Solid = CreateSolidColorTransientTexture(255, 255, 255, 255, 32);
				if (Solid)
				{
					OutTransientTextures.Emplace(Solid);
					ResolvedTex = Solid;
				}
			}
			else
			{
				ResolvedTex = LoadObject<UTexture>(nullptr, *TexToken);
			}

			if (!ResolvedTex)
			{
				OutErrorCode = TEXT("TEXTURE_NOT_FOUND");
				OutErrorMessage = FString::Printf(TEXT("Could not load texture '%s' for parameter '%s'."), *TexToken, *Pair.Key);
				return false;
			}

			if (TypeClass->IsChildOf(UNiagaraDataInterfaceTexture::StaticClass()))
			{
				const FNiagaraVariable DIVar(FNiagaraTypeDefinition(UNiagaraDataInterfaceTexture::StaticClass()), QualifiedFName);
				if (Component.GetOverrideParameters().IndexOf(DIVar) == INDEX_NONE)
				{
					System.GetExposedParameters().CopyParametersTo(
						Component.GetOverrideParameters(),
						false,
						FNiagaraParameterStore::EDataInterfaceCopyMethod::Value);
				}
				UNiagaraFunctionLibrary::SetTextureObject(&Component, QualifiedFName.ToString(), ResolvedTex);
			}
			else
			{
				Component.SetVariableTexture(QualifiedFName, ResolvedTex);
			}
			continue;
		}

		if (TypeDef == FNiagaraTypeDefinition::GetFloatDef())
		{
			double Num = 0.0;
			if (!Val.IsValid() || Val->Type == EJson::Boolean || !Val->TryGetNumber(Num) || !FMath::IsFinite(Num))
			{
				OutErrorCode = TEXT("PARAMETER_TYPE_MISMATCH");
				OutErrorMessage = FString::Printf(TEXT("Float parameter '%s' requires a finite number."), *Pair.Key);
				return false;
			}
			Component.SetVariableFloat(QualifiedFName, static_cast<float>(Num));
		}
		else if (TypeDef == FNiagaraTypeDefinition::GetIntDef())
		{
			double Num = 0.0;
			if (!Val.IsValid() || Val->Type == EJson::Boolean || !Val->TryGetNumber(Num) || !FMath::IsFinite(Num) || FMath::FloorToDouble(Num) != Num)
			{
				OutErrorCode = TEXT("PARAMETER_TYPE_MISMATCH");
				OutErrorMessage = FString::Printf(TEXT("Int parameter '%s' requires a whole number."), *Pair.Key);
				return false;
			}
			Component.SetVariableInt(QualifiedFName, static_cast<int32>(Num));
		}
		else if (TypeDef == FNiagaraTypeDefinition::GetBoolDef())
		{
			bool bVal = false;
			if (!Val.IsValid() || !Val->TryGetBool(bVal))
			{
				OutErrorCode = TEXT("PARAMETER_TYPE_MISMATCH");
				OutErrorMessage = FString::Printf(TEXT("Bool parameter '%s' requires a boolean."), *Pair.Key);
				return false;
			}
			Component.SetVariableBool(QualifiedFName, bVal);
		}
		else if (TypeDef == FNiagaraTypeDefinition::GetVec2Def())
		{
			TArray<double> Nums;
			if (!ParseJsonVec(Val, Nums, 2, 2))
			{
				OutErrorCode = TEXT("PARAMETER_TYPE_MISMATCH");
				OutErrorMessage = FString::Printf(TEXT("Vec2 parameter '%s' requires {x,y} or [x,y]."), *Pair.Key);
				return false;
			}
			Component.SetVariableVec2(QualifiedFName, FVector2D(Nums[0], Nums[1]));
		}
		else if (TypeDef == FNiagaraTypeDefinition::GetVec3Def())
		{
			TArray<double> Nums;
			if (!ParseJsonVec(Val, Nums, 3, 3))
			{
				OutErrorCode = TEXT("PARAMETER_TYPE_MISMATCH");
				OutErrorMessage = FString::Printf(TEXT("Vec3 parameter '%s' requires {x,y,z} or [x,y,z]."), *Pair.Key);
				return false;
			}
			Component.SetVariableVec3(QualifiedFName, FVector(Nums[0], Nums[1], Nums[2]));
		}
		else if (TypeDef == FNiagaraTypeDefinition::GetPositionDef())
		{
			TArray<double> Nums;
			if (!ParseJsonVec(Val, Nums, 3, 3))
			{
				OutErrorCode = TEXT("PARAMETER_TYPE_MISMATCH");
				OutErrorMessage = FString::Printf(TEXT("Position parameter '%s' requires {x,y,z} or [x,y,z]."), *Pair.Key);
				return false;
			}
			Component.SetVariablePosition(QualifiedFName, FVector(Nums[0], Nums[1], Nums[2]));
		}
		else if (TypeDef == FNiagaraTypeDefinition::GetVec4Def())
		{
			TArray<double> Nums;
			if (!ParseJsonVec(Val, Nums, 4, 4))
			{
				OutErrorCode = TEXT("PARAMETER_TYPE_MISMATCH");
				OutErrorMessage = FString::Printf(TEXT("Vec4 parameter '%s' requires {x,y,z,w} or [x,y,z,w]."), *Pair.Key);
				return false;
			}
			Component.SetVariableVec4(QualifiedFName, FVector4(Nums[0], Nums[1], Nums[2], Nums[3]));
		}
		else if (TypeDef == FNiagaraTypeDefinition::GetColorDef())
		{
			TArray<double> Nums;
			if (!ParseJsonVec(Val, Nums, 3, 4))
			{
				OutErrorCode = TEXT("PARAMETER_TYPE_MISMATCH");
				OutErrorMessage = FString::Printf(TEXT("LinearColor parameter '%s' requires {r,g,b,a?} or [r,g,b,a?]."), *Pair.Key);
				return false;
			}
			const float Alpha = Nums.Num() >= 4 ? static_cast<float>(Nums[3]) : 1.0f;
			Component.SetVariableLinearColor(QualifiedFName, FLinearColor(static_cast<float>(Nums[0]), static_cast<float>(Nums[1]), static_cast<float>(Nums[2]), Alpha));
		}
		else
		{
			OutErrorCode = TEXT("UNSUPPORTED_PARAMETER_TYPE");
			OutErrorMessage = FString::Printf(TEXT("User parameter '%s' has unsupported runtime override type '%s'."), *Pair.Key, *TypeDef.GetName());
			return false;
		}
	}
	return true;
}

static void EnsureRenderAssetResidency(
	UNiagaraSystem& System,
	UNiagaraComponent& Component,
	TArray<TSharedPtr<FJsonValue>>& OutResidencyJson,
	TArray<TSharedPtr<FJsonValue>>& OutWarningsJson,
	bool& bOutAllResident)
{
	OutResidencyJson.Reset();
	OutWarningsJson.Reset();
	bOutAllResident = true;

	FAssetCompilingManager::Get().FinishAllCompilation();

	TSet<UStreamableRenderAsset*> Assets;
	auto AddMaterialTextures = [&Assets](const UMaterialInterface* Material)
	{
		if (!Material)
		{
			return;
		}
		TArray<UTexture*> UsedTextures;
		Material->GetUsedTextures(UsedTextures);
		for (UTexture* Tex : UsedTextures)
		{
			if (Tex)
			{
				Assets.Add(Tex);
			}
		}
	};

	TArray<UMaterialInterface*> ComponentMaterials;
	Component.GetUsedMaterials(ComponentMaterials);
	for (const UMaterialInterface* Mat : ComponentMaterials)
	{
		AddMaterialTextures(Mat);
	}

	auto CollectFromRenderer = [&](const UNiagaraRendererProperties* Renderer)
	{
		if (!Renderer)
		{
			return;
		}
		TArray<UMaterialInterface*> RendererMaterials;
		Renderer->GetUsedMaterials(nullptr, RendererMaterials);
		for (const UMaterialInterface* Mat : RendererMaterials)
		{
			AddMaterialTextures(Mat);
		}
		TArray<UObject*> UsedMeshes;
		Renderer->GetUsedMeshes(nullptr, UsedMeshes);
		for (UObject* Mesh : UsedMeshes)
		{
			if (UStreamableRenderAsset* StreamableMesh = Cast<UStreamableRenderAsset>(Mesh))
			{
				Assets.Add(StreamableMesh);
			}
		}
		if (const UNiagaraSpriteRendererProperties* Sprite = Cast<UNiagaraSpriteRendererProperties>(Renderer))
		{
			if (Sprite->CutoutTexture)
			{
				Assets.Add(Sprite->CutoutTexture);
			}
		}
	};

	for (const FNiagaraEmitterHandle& EmitterHandle : System.GetEmitterHandles())
	{
		if (EmitterHandle.GetEmitterMode() == ENiagaraEmitterMode::Stateless)
		{
			if (const UNiagaraStatelessEmitter* Stateless = EmitterHandle.GetStatelessEmitter())
			{
				for (const UNiagaraRendererProperties* Renderer : Stateless->GetRenderers())
				{
					CollectFromRenderer(Renderer);
				}
			}
			continue;
		}
		if (const FVersionedNiagaraEmitterData* EmitterData = EmitterHandle.GetEmitterData())
		{
			for (const UNiagaraRendererProperties* Renderer : EmitterData->GetRenderers())
			{
				CollectFromRenderer(Renderer);
			}
		}
	}

	auto CollectStoreTextureDIs = [&Assets](const FNiagaraParameterStore& Store)
	{
		for (UNiagaraDataInterface* DI : Store.GetDataInterfaces())
		{
			if (const UNiagaraDataInterfaceTexture* TexDI = Cast<UNiagaraDataInterfaceTexture>(DI))
			{
				if (TexDI->Texture)
				{
					Assets.Add(TexDI->Texture);
				}
			}
		}
	};
	CollectStoreTextureDIs(System.GetExposedParameters());
	CollectStoreTextureDIs(Component.GetOverrideParameters());
	Assets.Remove(nullptr);

	constexpr float ForceResidentSeconds = 60.0f;
	constexpr float StreamAllResourcesSeconds = 15.0f;
	for (UStreamableRenderAsset* Asset : Assets)
	{
		Asset->SetForceMipLevelsToBeResident(ForceResidentSeconds);
		Asset->WaitForStreaming();
	}
	IStreamingManager::Get().StreamAllResources(StreamAllResourcesSeconds);
	FlushRenderingCommands();

	TArray<UStreamableRenderAsset*> SortedAssets = Assets.Array();
	SortedAssets.Sort([](const UStreamableRenderAsset& A, const UStreamableRenderAsset& B)
	{
		return A.GetPathName() < B.GetPathName();
	});

	for (const UStreamableRenderAsset* Asset : SortedAssets)
	{
		const FStreamableRenderResourceState State = Asset->GetStreamableResourceState();
		const bool bFullyResident = !State.bSupportsStreaming || (State.NumResidentLODs >= State.MaxNumLODs);
		if (!bFullyResident)
		{
			bOutAllResident = false;
			OutWarningsJson.Add(MakeShared<FJsonValueString>(FString::Printf(
				TEXT("'%s' has only %d of %d streaming levels resident; offscreen capture may appear coarser than runtime."),
				*Asset->GetPathName(),
				static_cast<int32>(State.NumResidentLODs),
				static_cast<int32>(State.MaxNumLODs))));
		}

		TSharedRef<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("asset_name"), Asset->GetName());
		Row->SetStringField(TEXT("asset_path"), Asset->GetPathName());
		Row->SetStringField(TEXT("asset_class"), Asset->GetClass()->GetName());
		Row->SetBoolField(TEXT("supports_streaming"), State.bSupportsStreaming != 0);
		Row->SetNumberField(TEXT("resident_levels"), static_cast<int32>(State.NumResidentLODs));
		Row->SetNumberField(TEXT("total_levels"), static_cast<int32>(State.MaxNumLODs));
		Row->SetBoolField(TEXT("fully_resident"), bFullyResident);
		OutResidencyJson.Add(MakeShared<FJsonValueObject>(Row));
	}
}

bool FVFXForgeNiagaraLookdevCapture::StepComponentDeterministic(
	UWorld* World,
	UNiagaraComponent& Component,
	int32 TickCount,
	double Dt,
	double DeadlineSeconds,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	if (TickCount <= 0)
	{
		return true;
	}
	FNiagaraGpuComputeDispatchInterface* Dispatch = World ? FNiagaraGpuComputeDispatchInterface::Get(World) : nullptr;
	const float StepDt = static_cast<float>(Dt);

	for (int32 Step = 0; Step < TickCount; ++Step)
	{
		if (FPlatformTime::Seconds() > DeadlineSeconds)
		{
			OutErrorCode = TEXT("SIMULATION_STEP_TIMEOUT");
			OutErrorMessage = FString::Printf(TEXT("Deterministic simulation exceeded deadline after %d / %d ticks."), Step, TickCount);
			return false;
		}
		Component.AdvanceSimulation(1, StepDt);
		const FNiagaraSystemInstanceControllerPtr Controller = Component.GetSystemInstanceController();
		if (!Controller.IsValid())
		{
			OutErrorCode = TEXT("SYSTEM_INSTANCE_LOST");
			OutErrorMessage = TEXT("Niagara system instance controller became invalid during simulation stepping.");
			return false;
		}
		Controller->WaitForConcurrentTickAndFinalize();
		if (Dispatch)
		{
			FlushRenderingCommands();
			Dispatch->FlushAndWait_GameThread();
		}
	}
	Component.MarkRenderStateDirty();
	if (World)
	{
		World->SendAllEndOfFrameUpdates();
	}
	FlushRenderingCommands();
	return true;
}

bool FVFXForgeNiagaraLookdevCapture::DeterministicCapture(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = MakeLookdevError(TEXT("GAME_THREAD_REQUIRED"), TEXT("niagara_deterministic_capture must execute on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = MakeLookdevError(TEXT("INVALID_ARGUMENT"), TEXT("Input JSON object is required."));
		return false;
	}
	if (!FApp::CanEverRender() || !GDynamicRHI || FString(GDynamicRHI->GetName()).Contains(TEXT("Null"), ESearchCase::IgnoreCase))
	{
		OutResult = MakeLookdevError(TEXT("RHI_REQUIRED"), TEXT("Hardware RHI is required (run inside UnrealEditor or with -RenderOffscreen -D3D12)."));
		return false;
	}

	FString AssetPath;
	if ((!Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty())
		&& (!Input->TryGetStringField(TEXT("system_path"), AssetPath) || AssetPath.IsEmpty()))
	{
		OutResult = MakeLookdevError(TEXT("INVALID_ARGUMENT"), TEXT("asset_path is required."));
		return false;
	}
	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *AssetPath);
	if (!System)
	{
		OutResult = MakeLookdevError(TEXT("ASSET_NOT_FOUND"), FString::Printf(TEXT("Could not load UNiagaraSystem at '%s'."), *AssetPath));
		return false;
	}

	FString ErrCode, ErrMsg;
	if (!ValidateSystemReadyToSimulate(*System, ErrCode, ErrMsg))
	{
		OutResult = MakeLookdevError(ErrCode, ErrMsg);
		return false;
	}

	const bool bDirtyBefore = System->GetOutermost()->IsDirty();
	const double StartedAt = FPlatformTime::Seconds();

	int32 Width = 1920;
	int32 Height = 1080;
	int32 WarmupTicks = 60;
	int32 FrameCount = 30;
	int32 CaptureEveryNTicks = 1;
	int32 RandomSeedOffset = 0;
	double Dt = 1.0 / 60.0;
	double ActiveThreshold = 0.012;
	int32 EdgeBandPx = 4;
	bool bIsolatedPreview = false;
	bool bSaveFrames = false;
	bool bCleanupTempFiles = true;

	auto ReadIntOpt = [&](const TCHAR* Key, int32& OutVal, int32 MinV, int32 MaxV) -> bool
	{
		if (!Input->HasField(Key)) return true;
		double Raw = 0.0;
		if (!Input->TryGetNumberField(Key, Raw) || !FMath::IsFinite(Raw) || FMath::FloorToDouble(Raw) != Raw || Raw < MinV || Raw > MaxV)
		{
			OutResult = MakeLookdevError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s must be a whole number in [%d, %d]."), Key, MinV, MaxV));
			return false;
		}
		OutVal = static_cast<int32>(Raw);
		return true;
	};
	if (!ReadIntOpt(TEXT("resolution_x"), Width, 64, 3840)
		|| !ReadIntOpt(TEXT("resolution_y"), Height, 64, 2160)
		|| !ReadIntOpt(TEXT("warmup_ticks"), WarmupTicks, 0, 3600)
		|| !ReadIntOpt(TEXT("frame_count"), FrameCount, 1, 300)
		|| !ReadIntOpt(TEXT("capture_every_n_ticks"), CaptureEveryNTicks, 1, 120)
		|| !ReadIntOpt(TEXT("random_seed_offset"), RandomSeedOffset, MIN_int32, MAX_int32)
		|| !ReadIntOpt(TEXT("edge_band_px"), EdgeBandPx, 1, 64))
	{
		return false;
	}
	if (Input->HasField(TEXT("dt")))
	{
		if (!Input->TryGetNumberField(TEXT("dt"), Dt) || !FMath::IsFinite(Dt) || Dt < 1.0 / 240.0 || Dt > 1.0 / 15.0)
		{
			OutResult = MakeLookdevError(TEXT("INVALID_ARGUMENT"), TEXT("dt must be in [1/240, 1/15] seconds."));
			return false;
		}
	}
	if (Input->HasField(TEXT("active_luma_threshold")))
	{
		if (!Input->TryGetNumberField(TEXT("active_luma_threshold"), ActiveThreshold) || !FMath::IsFinite(ActiveThreshold) || ActiveThreshold < 0.0 || ActiveThreshold > 1.0)
		{
			OutResult = MakeLookdevError(TEXT("INVALID_ARGUMENT"), TEXT("active_luma_threshold must be in [0, 1]."));
			return false;
		}
	}
	Input->TryGetBoolField(TEXT("isolated_preview"), bIsolatedPreview);
	Input->TryGetBoolField(TEXT("save_frames"), bSaveFrames);
	if (Input->HasField(TEXT("cleanup_temp_files")))
	{
		Input->TryGetBoolField(TEXT("cleanup_temp_files"), bCleanupTempFiles);
	}
	else
	{
		bCleanupTempFiles = !bSaveFrames;
	}

	const int32 TotalTicks = WarmupTicks + FrameCount * CaptureEveryNTicks;
	if (TotalTicks > 7200)
	{
		OutResult = MakeLookdevError(TEXT("WORK_BUDGET_EXCEEDED"), TEXT("warmup_ticks + frame_count * capture_every_n_ticks exceeds 7200 ticks (120s @ 60fps)."));
		return false;
	}

	UWorld* EditorWorld = (GEditor && !bIsolatedPreview) ? GEditor->GetEditorWorldContext().World() : nullptr;
	TUniquePtr<FPreviewScene> OwnedPreview;
	UWorld* CaptureWorld = EditorWorld;
	if (!CaptureWorld)
	{
		FPreviewScene::ConstructionValues CVs;
		CVs.bDefaultLighting = false;
		CVs.bAllowAudioPlayback = false;
		CVs.bForceMipsResident = true;
		CVs.bCreatePhysicsScene = false;
		OwnedPreview = MakeUnique<FPreviewScene>(CVs);
		CaptureWorld = OwnedPreview->GetWorld();
		bIsolatedPreview = true;
	}
	if (!CaptureWorld)
	{
		OutResult = MakeLookdevError(TEXT("NO_CAPTURE_WORLD"), TEXT("Could not acquire editor world or isolated preview world."));
		return false;
	}
	if (!CaptureWorld->FXSystem)
	{
		CaptureWorld->CreateFXSystem();
	}

	// Optional existing actor/component source to mirror transform + baseline overrides without mutating user actors
	UNiagaraComponent* SourceComponent = nullptr;
	FTransform TargetTransform = FTransform::Identity;
	FString ActorLabel, ComponentPath;
	Input->TryGetStringField(TEXT("actor_label"), ActorLabel);
	Input->TryGetStringField(TEXT("component_path"), ComponentPath);

	if (!ComponentPath.IsEmpty())
	{
		SourceComponent = FindObject<UNiagaraComponent>(nullptr, *ComponentPath);
		if (!SourceComponent)
		{
			OutResult = MakeLookdevError(TEXT("COMPONENT_NOT_FOUND"), FString::Printf(TEXT("component_path not found: %s"), *ComponentPath));
			return false;
		}
		TargetTransform = SourceComponent->GetComponentTransform();
	}
	else if (!ActorLabel.IsEmpty() && EditorWorld && !bIsolatedPreview)
	{
		for (TActorIterator<AActor> It(EditorWorld); It; ++It)
		{
			if (It->GetActorLabel().Equals(ActorLabel, ESearchCase::IgnoreCase) || It->GetName().Equals(ActorLabel, ESearchCase::IgnoreCase))
			{
				SourceComponent = It->FindComponentByClass<UNiagaraComponent>();
				TargetTransform = SourceComponent ? SourceComponent->GetComponentTransform() : It->GetActorTransform();
				break;
			}
		}
		if (!SourceComponent)
		{
			OutResult = MakeLookdevError(TEXT("ACTOR_NOT_FOUND"), FString::Printf(TEXT("No Niagara actor found with label '%s'."), *ActorLabel));
			return false;
		}
	}
	if (Input->HasField(TEXT("spawn_location")))
	{
		TArray<double> Loc;
		if (!ParseJsonVec(Input->TryGetField(TEXT("spawn_location")), Loc, 3, 3))
		{
			OutResult = MakeLookdevError(TEXT("INVALID_ARGUMENT"), TEXT("spawn_location must be {x,y,z} or [x,y,z]."));
			return false;
		}
		TargetTransform.SetLocation(FVector(Loc[0], Loc[1], Loc[2]));
	}

	const bool bSourceWasVisible = SourceComponent ? SourceComponent->IsVisible() : false;
	if (SourceComponent && !bIsolatedPreview)
	{
		SourceComponent->SetVisibility(false);
	}

	TStrongObjectPtr<UTextureRenderTarget2D> RT(UKismetRenderingLibrary::CreateRenderTarget2D(
		CaptureWorld, Width, Height, RTF_RGBA16f, FLinearColor(0.0f, 0.0f, 0.0f, 1.0f), false));
	TStrongObjectPtr<UNiagaraComponent> SimComp(NewObject<UNiagaraComponent>(CaptureWorld, NAME_None, RF_Transient));
	TStrongObjectPtr<USceneCaptureComponent2D> CaptureComp(NewObject<USceneCaptureComponent2D>(CaptureWorld, NAME_None, RF_Transient));
	TArray<TStrongObjectPtr<UTexture2D>> TransientTextures;

	if (!RT.IsValid() || !SimComp.IsValid() || !CaptureComp.IsValid())
	{
		if (SourceComponent && !bIsolatedPreview) SourceComponent->SetVisibility(bSourceWasVisible);
		OutResult = MakeLookdevError(TEXT("RESOURCE_ALLOC_FAILED"), TEXT("Failed to allocate RenderTarget2D or transient capture components."));
		return false;
	}

	bool bRegisteredInWorld = false;
	auto Teardown = [&]()
	{
		if (SimComp.IsValid())
		{
			SimComp->DeactivateImmediate();
			SimComp->DestroyInstance();
			if (OwnedPreview.IsValid())
			{
				OwnedPreview->RemoveComponent(SimComp.Get());
			}
			else if (bRegisteredInWorld)
			{
				SimComp->UnregisterComponent();
			}
		}
		if (CaptureComp.IsValid())
		{
			CaptureComp->TextureTarget = nullptr;
			if (OwnedPreview.IsValid())
			{
				OwnedPreview->RemoveComponent(CaptureComp.Get());
			}
			else if (bRegisteredInWorld)
			{
				CaptureComp->UnregisterComponent();
			}
		}
		if (SourceComponent && !bIsolatedPreview)
		{
			SourceComponent->SetVisibility(bSourceWasVisible);
		}
		if (CaptureWorld)
		{
			CaptureWorld->SendAllEndOfFrameUpdates();
		}
		FlushRenderingCommands();
	};
	ON_SCOPE_EXIT { Teardown(); };

	SimComp->SetAsset(System);
	SimComp->SetForceSolo(true);
	SimComp->SetAutoActivate(false);
	SimComp->SetCastShadow(false);
	SimComp->SetRandomSeedOffset(SourceComponent && !Input->HasField(TEXT("random_seed_offset")) ? SourceComponent->GetRandomSeedOffset() : RandomSeedOffset);

	if (SourceComponent)
	{
		SourceComponent->GetOverrideParameters().CopyParametersTo(
			SimComp->GetOverrideParameters(),
			false,
			FNiagaraParameterStore::EDataInterfaceCopyMethod::Value);
	}

	if (Input->HasField(TEXT("user_parameters")))
	{
		const TSharedPtr<FJsonObject>* UserParamsObj = nullptr;
		if (!Input->TryGetObjectField(TEXT("user_parameters"), UserParamsObj) || !UserParamsObj || !UserParamsObj->IsValid())
		{
			OutResult = MakeLookdevError(TEXT("INVALID_ARGUMENT"), TEXT("user_parameters must be a JSON object mapping User.* names to values."));
			return false;
		}
		if (!ApplyUserParameterOverrides(*System, *SimComp.Get(), *UserParamsObj, TransientTextures, ErrCode, ErrMsg))
		{
			OutResult = MakeLookdevError(ErrCode, ErrMsg);
			return false;
		}
	}

	CaptureComp->TextureTarget = RT.Get();
	TSharedRef<FJsonObject> CameraMeta = MakeShared<FJsonObject>();
	if (!ConfigureCaptureCamera(Input, CaptureWorld, TargetTransform.GetLocation(), *CaptureComp.Get(), CameraMeta, ErrCode, ErrMsg))
	{
		OutResult = MakeLookdevError(ErrCode, ErrMsg);
		return false;
	}

	if (OwnedPreview.IsValid())
	{
		OwnedPreview->AddComponent(SimComp.Get(), TargetTransform);
		OwnedPreview->AddComponent(CaptureComp.Get(), CaptureComp->GetComponentTransform());
	}
	else
	{
		SimComp->SetWorldTransform(TargetTransform);
		SimComp->RegisterComponentWithWorld(CaptureWorld);
		CaptureComp->RegisterComponentWithWorld(CaptureWorld);
		bRegisteredInWorld = true;
	}

	CaptureWorld->SendAllEndOfFrameUpdates();
	SimComp->Activate(true);
	if (!SimComp->GetSystemInstanceController().IsValid())
	{
		OutResult = MakeLookdevError(TEXT("ACTIVATION_FAILED"), TEXT("UNiagaraComponent failed to create a system instance controller on Activate()."));
		return false;
	}

	TArray<TSharedPtr<FJsonValue>> AssetResidencyJson;
	TArray<TSharedPtr<FJsonValue>> AssetResidencyWarningsJson;
	bool bAllAssetsFullyResident = true;
	EnsureRenderAssetResidency(*System, *SimComp.Get(), AssetResidencyJson, AssetResidencyWarningsJson, bAllAssetsFullyResident);

	const double Deadline = StartedAt + 180.0;
	if (WarmupTicks > 0)
	{
		if (!StepComponentDeterministic(CaptureWorld, *SimComp.Get(), WarmupTicks, Dt, Deadline, ErrCode, ErrMsg))
		{
			OutResult = MakeLookdevError(ErrCode, ErrMsg);
			return false;
		}
	}

	FString OutputDir;
	Input->TryGetStringField(TEXT("output_dir"), OutputDir);
	const bool bGeneratedTempDir = OutputDir.IsEmpty();
	if (bGeneratedTempDir)
	{
		OutputDir = FPaths::ConvertRelativePathToFull(
			FPaths::ProjectSavedDir() / TEXT("Forge/DeterministicCapture") / (System->GetName() + TEXT("_") + FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8)));
	}
	else
	{
		OutputDir = FPaths::ConvertRelativePathToFull(OutputDir);
	}

	TArray<TSharedPtr<FJsonValue>> FrameEntries;
	TArray<float> PrevLuma;
	TArray<float> CurrLuma;
	TArray<FLinearColor> LinearPixels;

	double MeanLumaSum = 0.0;
	double MaxRgbOverall = 0.0;
	double MeanCoverageSum = 0.0;
	double MaxEdgeTouchOverall = 0.0;
	TArray<double> OpticalSpeeds;
	int32 CurrentTick = WarmupTicks;

	for (int32 FrameIdx = 0; FrameIdx < FrameCount; ++FrameIdx)
	{
		if (FrameIdx > 0 || WarmupTicks == 0)
		{
			const int32 StepTicks = (FrameIdx == 0 && WarmupTicks == 0) ? 1 : CaptureEveryNTicks;
			if (!StepComponentDeterministic(CaptureWorld, *SimComp.Get(), StepTicks, Dt, Deadline, ErrCode, ErrMsg))
			{
				OutResult = MakeLookdevError(ErrCode, ErrMsg);
				return false;
			}
			CurrentTick += StepTicks;
		}

		CaptureComp->CaptureScene();
		FlushRenderingCommands();

		FTextureRenderTargetResource* Res = RT->GameThread_GetRenderTargetResource();
		if (!Res || !Res->ReadLinearColorPixels(LinearPixels) || LinearPixels.Num() < Width * Height)
		{
			OutResult = MakeLookdevError(TEXT("RENDER_READBACK_FAILED"), FString::Printf(TEXT("Failed reading linear pixels at frame %d."), FrameIdx));
			return false;
		}

		const double IntervalSec = static_cast<double>(CaptureEveryNTicks) * Dt;
		const FFrameMetrics Metrics = ComputeFrameMetrics(
			LinearPixels,
			Width,
			Height,
			ActiveThreshold,
			EdgeBandPx,
			FrameIdx > 0 ? &PrevLuma : nullptr,
			CurrLuma,
			IntervalSec);
		PrevLuma = CurrLuma;

		MeanLumaSum += Metrics.MeanLuma;
		MeanCoverageSum += Metrics.ActiveCoverage;
		MaxRgbOverall = FMath::Max(MaxRgbOverall, Metrics.MaxRGB);
		MaxEdgeTouchOverall = FMath::Max(MaxEdgeTouchOverall, Metrics.MaxEdgeTouch);
		if (FrameIdx > 0)
		{
			OpticalSpeeds.Add(Metrics.OpticalSpeedP50PxPerSec);
		}

		const double SimTimeSec = static_cast<double>(CurrentTick) * Dt;
		TSharedRef<FJsonObject> Entry = FrameMetricsToJson(Metrics, FrameIdx, CurrentTick, SimTimeSec);

		if (bSaveFrames)
		{
			const FString FramePath = OutputDir / FString::Printf(TEXT("frame_%04d.png"), FrameIdx);
			FString Sha;
			int64 Bytes = 0;
			if (!SaveLinearFrameAsPng(LinearPixels, Width, Height, FramePath, Sha, Bytes))
			{
				OutResult = MakeLookdevError(TEXT("PNG_WRITE_FAILED"), FString::Printf(TEXT("Could not write PNG frame: %s"), *FramePath));
				return false;
			}
			Entry->SetStringField(TEXT("file_path"), FramePath);
			Entry->SetStringField(TEXT("sha256"), Sha);
			Entry->SetNumberField(TEXT("file_size_bytes"), Bytes);
			Entry->SetNumberField(TEXT("world_time_seconds"), SimTimeSec);
			Entry->SetNumberField(TEXT("timestamp_s"), SimTimeSec);
		}
		FrameEntries.Add(MakeShared<FJsonValueObject>(Entry));
	}

	FString ManifestPath;
	if (bSaveFrames && !bCleanupTempFiles)
	{
		TSharedRef<FJsonObject> CaptureManifest = MakeShared<FJsonObject>();
		CaptureManifest->SetStringField(TEXT("schema"), TEXT("vfx_capture_manifest/v1.0"));
		CaptureManifest->SetStringField(TEXT("asset_path"), System->GetPathName());
		CaptureManifest->SetNumberField(TEXT("seed"), SimComp->GetRandomSeedOffset());
		CaptureManifest->SetNumberField(TEXT("width"), Width);
		CaptureManifest->SetNumberField(TEXT("height"), Height);
		CaptureManifest->SetNumberField(TEXT("dt"), Dt);
		CaptureManifest->SetNumberField(TEXT("warmup_ticks"), WarmupTicks);
		CaptureManifest->SetBoolField(TEXT("all_assets_fully_resident"), bAllAssetsFullyResident);
		CaptureManifest->SetArrayField(TEXT("asset_residency"), AssetResidencyJson);
		CaptureManifest->SetObjectField(TEXT("camera"), CameraMeta);
		CaptureManifest->SetArrayField(TEXT("frames"), FrameEntries);

		FString ManifestText;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&ManifestText);
		FJsonSerializer::Serialize(CaptureManifest, Writer);
		ManifestPath = OutputDir / TEXT("CaptureManifest.json");
		FFileHelper::SaveStringToFile(ManifestText, *ManifestPath);
	}
	else if (bCleanupTempFiles && IFileManager::Get().DirectoryExists(*OutputDir) && bGeneratedTempDir)
	{
		IFileManager::Get().DeleteDirectory(*OutputDir, false, true);
	}

	OpticalSpeeds.Sort();
	const double MedianOpticalSpeed = OpticalSpeeds.IsEmpty() ? 0.0 : OpticalSpeeds[OpticalSpeeds.Num() / 2];

	if (System->GetOutermost()->IsDirty() != bDirtyBefore)
	{
		System->GetOutermost()->SetDirtyFlag(bDirtyBefore);
	}

	TSharedRef<FJsonObject> Summary = MakeShared<FJsonObject>();
	Summary->SetNumberField(TEXT("mean_luma"), MeanLumaSum / FMath::Max(1, FrameCount));
	Summary->SetNumberField(TEXT("max_rgb"), MaxRgbOverall);
	Summary->SetNumberField(TEXT("mean_active_coverage"), MeanCoverageSum / FMath::Max(1, FrameCount));
	Summary->SetNumberField(TEXT("max_edge_touch_ratio"), MaxEdgeTouchOverall);
	Summary->SetBoolField(TEXT("four_edge_clean"), MaxEdgeTouchOverall <= 0.002);
	Summary->SetNumberField(TEXT("median_optical_speed_px_per_sec"), MedianOpticalSpeed);

	TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
	Out->SetBoolField(TEXT("success"), true);
	Out->SetNumberField(TEXT("editor_restart_seconds"), 0.0);
	Out->SetNumberField(TEXT("elapsed_seconds"), FPlatformTime::Seconds() - StartedAt);
	Out->SetStringField(TEXT("asset_path"), System->GetPathName());
	Out->SetStringField(TEXT("capture_mode"), bIsolatedPreview ? TEXT("isolated_preview") : TEXT("active_editor_world"));
	Out->SetNumberField(TEXT("width"), Width);
	Out->SetNumberField(TEXT("height"), Height);
	Out->SetNumberField(TEXT("dt"), Dt);
	Out->SetNumberField(TEXT("warmup_ticks"), WarmupTicks);
	Out->SetNumberField(TEXT("frame_count"), FrameCount);
	Out->SetNumberField(TEXT("capture_every_n_ticks"), CaptureEveryNTicks);
	Out->SetNumberField(TEXT("seed"), SimComp->GetRandomSeedOffset());
	Out->SetBoolField(TEXT("frames_saved"), bSaveFrames && !bCleanupTempFiles);
	Out->SetBoolField(TEXT("temp_files_cleaned"), bCleanupTempFiles);
	if (bSaveFrames && !bCleanupTempFiles)
	{
		Out->SetStringField(TEXT("output_dir"), OutputDir);
		Out->SetStringField(TEXT("capture_manifest_path"), ManifestPath);
	}
	Out->SetObjectField(TEXT("camera"), CameraMeta);
	Out->SetBoolField(TEXT("all_assets_fully_resident"), bAllAssetsFullyResident);
	Out->SetArrayField(TEXT("asset_residency"), AssetResidencyJson);
	if (!AssetResidencyWarningsJson.IsEmpty())
	{
		Out->SetArrayField(TEXT("asset_residency_warnings"), AssetResidencyWarningsJson);
	}
	Out->SetObjectField(TEXT("summary_metrics"), Summary);
	Out->SetArrayField(TEXT("frames"), FrameEntries);
	Out->SetBoolField(TEXT("package_dirty_preserved"), System->GetOutermost()->IsDirty() == bDirtyBefore);
	OutResult = Out;
	return true;
}

bool FVFXForgeNiagaraLookdevCapture::ParameterSweep(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = MakeLookdevError(TEXT("GAME_THREAD_REQUIRED"), TEXT("niagara_parameter_sweep must execute on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = MakeLookdevError(TEXT("INVALID_ARGUMENT"), TEXT("Input JSON object is required."));
		return false;
	}
	if (!FApp::CanEverRender() || !GDynamicRHI || FString(GDynamicRHI->GetName()).Contains(TEXT("Null"), ESearchCase::IgnoreCase))
	{
		OutResult = MakeLookdevError(TEXT("RHI_REQUIRED"), TEXT("Hardware RHI is required for niagara_parameter_sweep."));
		return false;
	}

	FString AssetPath;
	if ((!Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty())
		&& (!Input->TryGetStringField(TEXT("system_path"), AssetPath) || AssetPath.IsEmpty()))
	{
		OutResult = MakeLookdevError(TEXT("INVALID_ARGUMENT"), TEXT("asset_path is required."));
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* VariantsArr = nullptr;
	if (!Input->TryGetArrayField(TEXT("variants"), VariantsArr) || !VariantsArr || VariantsArr->IsEmpty() || VariantsArr->Num() > 24)
	{
		OutResult = MakeLookdevError(TEXT("INVALID_ARGUMENT"), TEXT("variants must be a non-empty array of 1..24 parameter combinations."));
		return false;
	}

	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *AssetPath);
	if (!System)
	{
		OutResult = MakeLookdevError(TEXT("ASSET_NOT_FOUND"), FString::Printf(TEXT("Could not load UNiagaraSystem at '%s'."), *AssetPath));
		return false;
	}
	FString ErrCode, ErrMsg;
	if (!ValidateSystemReadyToSimulate(*System, ErrCode, ErrMsg))
	{
		OutResult = MakeLookdevError(ErrCode, ErrMsg);
		return false;
	}

	const bool bDirtyBefore = System->GetOutermost()->IsDirty();
	const double StartedAt = FPlatformTime::Seconds();

	int32 Width = 1280;
	int32 Height = 720;
	int32 WarmupTicks = 60;
	int32 SampleFrames = 4;
	int32 SampleStrideTicks = 6;
	int32 RandomSeedOffset = 42;
	double Dt = 1.0 / 60.0;
	double ActiveThreshold = 0.012;
	bool bIsolatedPreview = false;

	auto ReadIntOpt = [&](const TCHAR* Key, int32& OutVal, int32 MinV, int32 MaxV) -> bool
	{
		if (!Input->HasField(Key)) return true;
		double Raw = 0.0;
		if (!Input->TryGetNumberField(Key, Raw) || !FMath::IsFinite(Raw) || FMath::FloorToDouble(Raw) != Raw || Raw < MinV || Raw > MaxV)
		{
			OutResult = MakeLookdevError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s must be a whole number in [%d, %d]."), Key, MinV, MaxV));
			return false;
		}
		OutVal = static_cast<int32>(Raw);
		return true;
	};
	if (!ReadIntOpt(TEXT("resolution_x"), Width, 64, 1920)
		|| !ReadIntOpt(TEXT("resolution_y"), Height, 64, 1080)
		|| !ReadIntOpt(TEXT("warmup_ticks"), WarmupTicks, 0, 1200)
		|| !ReadIntOpt(TEXT("sample_frames"), SampleFrames, 1, 16)
		|| !ReadIntOpt(TEXT("sample_stride_ticks"), SampleStrideTicks, 1, 60)
		|| !ReadIntOpt(TEXT("random_seed_offset"), RandomSeedOffset, MIN_int32, MAX_int32))
	{
		return false;
	}
	if (Input->HasField(TEXT("dt")))
	{
		if (!Input->TryGetNumberField(TEXT("dt"), Dt) || !FMath::IsFinite(Dt) || Dt < 1.0 / 240.0 || Dt > 1.0 / 15.0)
		{
			OutResult = MakeLookdevError(TEXT("INVALID_ARGUMENT"), TEXT("dt must be in [1/240, 1/15] seconds."));
			return false;
		}
	}
	if (Input->HasField(TEXT("active_luma_threshold")))
	{
		Input->TryGetNumberField(TEXT("active_luma_threshold"), ActiveThreshold);
	}
	Input->TryGetBoolField(TEXT("isolated_preview"), bIsolatedPreview);

	const int32 TotalTicksAllVariants = VariantsArr->Num() * (WarmupTicks + SampleFrames * SampleStrideTicks);
	if (TotalTicksAllVariants > 28800)
	{
		OutResult = MakeLookdevError(TEXT("WORK_BUDGET_EXCEEDED"), TEXT("Total sweep ticks across all variants exceeds 28800; reduce warmup_ticks, sample_frames, or variant count."));
		return false;
	}

	// Optional acceptance constraints so the sweep auto-identifies feasible Pareto winners in 1 round
	double MinCoverage = 0.0, MaxCoverage = 1.0, MaxEdgeTouch = 1.0, MaxP99Rgb = 1e6, MinOpticalSpeed = 0.0;
	double TargetMeanLuma = -1.0;
	if (Input->HasField(TEXT("constraints")))
	{
		const TSharedPtr<FJsonObject>* C = nullptr;
		if (Input->TryGetObjectField(TEXT("constraints"), C) && C && C->IsValid())
		{
			(*C)->TryGetNumberField(TEXT("min_active_coverage"), MinCoverage);
			(*C)->TryGetNumberField(TEXT("max_active_coverage"), MaxCoverage);
			(*C)->TryGetNumberField(TEXT("max_edge_touch_ratio"), MaxEdgeTouch);
			(*C)->TryGetNumberField(TEXT("max_p99_rgb"), MaxP99Rgb);
			(*C)->TryGetNumberField(TEXT("min_optical_speed_px_per_sec"), MinOpticalSpeed);
			(*C)->TryGetNumberField(TEXT("target_mean_luma"), TargetMeanLuma);
		}
	}

	UWorld* EditorWorld = (GEditor && !bIsolatedPreview) ? GEditor->GetEditorWorldContext().World() : nullptr;
	TUniquePtr<FPreviewScene> OwnedPreview;
	UWorld* CaptureWorld = EditorWorld;
	if (!CaptureWorld)
	{
		FPreviewScene::ConstructionValues CVs;
		CVs.bDefaultLighting = false;
		CVs.bAllowAudioPlayback = false;
		CVs.bForceMipsResident = true;
		CVs.bCreatePhysicsScene = false;
		OwnedPreview = MakeUnique<FPreviewScene>(CVs);
		CaptureWorld = OwnedPreview->GetWorld();
		bIsolatedPreview = true;
	}
	if (!CaptureWorld)
	{
		OutResult = MakeLookdevError(TEXT("NO_CAPTURE_WORLD"), TEXT("Could not acquire capture world."));
		return false;
	}
	if (!CaptureWorld->FXSystem)
	{
		CaptureWorld->CreateFXSystem();
	}

	UNiagaraComponent* SourceComponent = nullptr;
	FTransform TargetTransform = FTransform::Identity;
	FString ActorLabel, ComponentPath;
	Input->TryGetStringField(TEXT("actor_label"), ActorLabel);
	Input->TryGetStringField(TEXT("component_path"), ComponentPath);
	if (!ComponentPath.IsEmpty())
	{
		SourceComponent = FindObject<UNiagaraComponent>(nullptr, *ComponentPath);
		if (SourceComponent) TargetTransform = SourceComponent->GetComponentTransform();
	}
	else if (!ActorLabel.IsEmpty() && EditorWorld && !bIsolatedPreview)
	{
		for (TActorIterator<AActor> It(EditorWorld); It; ++It)
		{
			if (It->GetActorLabel().Equals(ActorLabel, ESearchCase::IgnoreCase) || It->GetName().Equals(ActorLabel, ESearchCase::IgnoreCase))
			{
				SourceComponent = It->FindComponentByClass<UNiagaraComponent>();
				TargetTransform = SourceComponent ? SourceComponent->GetComponentTransform() : It->GetActorTransform();
				break;
			}
		}
	}
	if (Input->HasField(TEXT("spawn_location")))
	{
		TArray<double> Loc;
		if (ParseJsonVec(Input->TryGetField(TEXT("spawn_location")), Loc, 3, 3))
		{
			TargetTransform.SetLocation(FVector(Loc[0], Loc[1], Loc[2]));
		}
	}

	const bool bSourceWasVisible = SourceComponent ? SourceComponent->IsVisible() : false;
	if (SourceComponent && !bIsolatedPreview)
	{
		SourceComponent->SetVisibility(false);
	}

	TStrongObjectPtr<UTextureRenderTarget2D> RT(UKismetRenderingLibrary::CreateRenderTarget2D(
		CaptureWorld, Width, Height, RTF_RGBA16f, FLinearColor(0.0f, 0.0f, 0.0f, 1.0f), false));
	TStrongObjectPtr<UNiagaraComponent> SimComp(NewObject<UNiagaraComponent>(CaptureWorld, NAME_None, RF_Transient));
	TStrongObjectPtr<USceneCaptureComponent2D> CaptureComp(NewObject<USceneCaptureComponent2D>(CaptureWorld, NAME_None, RF_Transient));
	TArray<TStrongObjectPtr<UTexture2D>> TransientTextures;

	if (!RT.IsValid() || !SimComp.IsValid() || !CaptureComp.IsValid())
	{
		if (SourceComponent && !bIsolatedPreview) SourceComponent->SetVisibility(bSourceWasVisible);
		OutResult = MakeLookdevError(TEXT("RESOURCE_ALLOC_FAILED"), TEXT("Failed allocating sweep RenderTarget2D or components."));
		return false;
	}

	bool bRegisteredInWorld = false;
	auto Teardown = [&]()
	{
		if (SimComp.IsValid())
		{
			SimComp->DeactivateImmediate();
			SimComp->DestroyInstance();
			if (OwnedPreview.IsValid()) OwnedPreview->RemoveComponent(SimComp.Get());
			else if (bRegisteredInWorld) SimComp->UnregisterComponent();
		}
		if (CaptureComp.IsValid())
		{
			CaptureComp->TextureTarget = nullptr;
			if (OwnedPreview.IsValid()) OwnedPreview->RemoveComponent(CaptureComp.Get());
			else if (bRegisteredInWorld) CaptureComp->UnregisterComponent();
		}
		if (SourceComponent && !bIsolatedPreview)
		{
			SourceComponent->SetVisibility(bSourceWasVisible);
		}
		if (CaptureWorld) CaptureWorld->SendAllEndOfFrameUpdates();
		FlushRenderingCommands();
	};
	ON_SCOPE_EXIT { Teardown(); };

	SimComp->SetAsset(System);
	SimComp->SetForceSolo(true);
	SimComp->SetAutoActivate(false);
	SimComp->SetCastShadow(false);

	CaptureComp->TextureTarget = RT.Get();
	TSharedRef<FJsonObject> CameraMeta = MakeShared<FJsonObject>();
	if (!ConfigureCaptureCamera(Input, CaptureWorld, TargetTransform.GetLocation(), *CaptureComp.Get(), CameraMeta, ErrCode, ErrMsg))
	{
		OutResult = MakeLookdevError(ErrCode, ErrMsg);
		return false;
	}

	if (OwnedPreview.IsValid())
	{
		OwnedPreview->AddComponent(SimComp.Get(), TargetTransform);
		OwnedPreview->AddComponent(CaptureComp.Get(), CaptureComp->GetComponentTransform());
	}
	else
	{
		SimComp->SetWorldTransform(TargetTransform);
		SimComp->RegisterComponentWithWorld(CaptureWorld);
		CaptureComp->RegisterComponentWithWorld(CaptureWorld);
		bRegisteredInWorld = true;
	}

	// Contact sheet layout: 1 row per variant, SampleFrames columns + left header label
	constexpr int32 TileW = 384;
	constexpr int32 TileH = 216;
	constexpr int32 LeftW = 168;
	constexpr int32 TopH = 36;
	constexpr int32 Gap = 4;
	const int32 NumVariants = VariantsArr->Num();
	const int32 SheetW = LeftW + SampleFrames * (TileW + Gap) + Gap;
	const int32 SheetH = TopH + NumVariants * (TileH + Gap) + Gap;
	TArray<FColor> SheetPixels;
	SheetPixels.Init(FColor(18, 20, 24, 255), SheetW * SheetH);

	DrawSmallLabel(SheetPixels, SheetW, SheetH, 10, 12, TEXT("VARIANT / METRICS"));
	for (int32 s = 0; s < SampleFrames; ++s)
	{
		const int32 TickAtSample = WarmupTicks + s * SampleStrideTicks;
		DrawSmallLabel(SheetPixels, SheetW, SheetH, LeftW + s * (TileW + Gap) + 8, 12, FString::Printf(TEXT("T=%.3fs (%d)"), TickAtSample * Dt, TickAtSample));
	}

	TArray<TSharedPtr<FJsonValue>> MatrixRows;
	TArray<FString> PassingLabels;
	FString BestLabel;
	double BestScore = -1e18;
	const double Deadline = StartedAt + 240.0;

	TArray<FLinearColor> LinearPixels;
	TArray<float> PrevLuma;
	TArray<float> CurrLuma;
	TArray<TSharedPtr<FJsonValue>> SweepAssetResidencyJson;
	TArray<TSharedPtr<FJsonValue>> SweepResidencyWarningsJson;
	bool bSweepAllAssetsFullyResident = true;

	for (int32 VarIdx = 0; VarIdx < NumVariants; ++VarIdx)
	{
		const TSharedPtr<FJsonObject> VarObj = (*VariantsArr)[VarIdx].IsValid() ? (*VariantsArr)[VarIdx]->AsObject() : nullptr;
		if (!VarObj.IsValid())
		{
			OutResult = MakeLookdevError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("variants[%d] must be an object with 'label' and 'user_parameters'."), VarIdx));
			return false;
		}
		FString Label;
		if (!VarObj->TryGetStringField(TEXT("label"), Label) || Label.IsEmpty())
		{
			Label = FString::Printf(TEXT("V%02d"), VarIdx);
		}
		const TSharedPtr<FJsonObject>* VarParams = nullptr;
		if (!VarObj->TryGetObjectField(TEXT("user_parameters"), VarParams) || !VarParams || !VarParams->IsValid())
		{
			OutResult = MakeLookdevError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("variants[%d] ('%s') is missing 'user_parameters' object."), VarIdx, *Label));
			return false;
		}

		// Reset component parameter store to system/source baseline without HLSL recompile!
		SimComp->DeactivateImmediate();
		SimComp->GetOverrideParameters().Empty();
		if (SourceComponent)
		{
			SourceComponent->GetOverrideParameters().CopyParametersTo(
				SimComp->GetOverrideParameters(),
				false,
				FNiagaraParameterStore::EDataInterfaceCopyMethod::Value);
		}
		else
		{
			System->GetExposedParameters().CopyParametersTo(
				SimComp->GetOverrideParameters(),
				false,
				FNiagaraParameterStore::EDataInterfaceCopyMethod::Value);
		}

		if (!ApplyUserParameterOverrides(*System, *SimComp.Get(), *VarParams, TransientTextures, ErrCode, ErrMsg))
		{
			OutResult = MakeLookdevError(ErrCode, FString::Printf(TEXT("Variant '%s': %s"), *Label, *ErrMsg));
			return false;
		}

		SimComp->SetRandomSeedOffset(RandomSeedOffset);
		SimComp->Activate(true);
		SimComp->ReinitializeSystem();

		{
			TArray<TSharedPtr<FJsonValue>> VarResJson;
			TArray<TSharedPtr<FJsonValue>> VarWarnJson;
			bool bVarAllResident = true;
			EnsureRenderAssetResidency(*System, *SimComp.Get(), VarResJson, VarWarnJson, bVarAllResident);
			if (VarIdx == 0 || VarResJson.Num() > SweepAssetResidencyJson.Num())
			{
				SweepAssetResidencyJson = MoveTemp(VarResJson);
			}
			bSweepAllAssetsFullyResident = bSweepAllAssetsFullyResident && bVarAllResident;
			for (const TSharedPtr<FJsonValue>& W : VarWarnJson)
			{
				SweepResidencyWarningsJson.Add(W);
			}
		}

		if (WarmupTicks > 0)
		{
			if (!StepComponentDeterministic(CaptureWorld, *SimComp.Get(), WarmupTicks, Dt, Deadline, ErrCode, ErrMsg))
			{
				OutResult = MakeLookdevError(ErrCode, FString::Printf(TEXT("Variant '%s' warmup: %s"), *Label, *ErrMsg));
				return false;
			}
		}

		double LumaSum = 0.0;
		double P99Max = 0.0;
		double MaxRgb = 0.0;
		double CoverageSum = 0.0;
		double MaxEdge = 0.0;
		TArray<double> Speeds;
		TArray<TSharedPtr<FJsonValue>> SampleJsonArr;
		PrevLuma.Reset();

		for (int32 s = 0; s < SampleFrames; ++s)
		{
			if (s > 0 || WarmupTicks == 0)
			{
				const int32 StepTicks = (s == 0 && WarmupTicks == 0) ? 1 : SampleStrideTicks;
				if (!StepComponentDeterministic(CaptureWorld, *SimComp.Get(), StepTicks, Dt, Deadline, ErrCode, ErrMsg))
				{
					OutResult = MakeLookdevError(ErrCode, FString::Printf(TEXT("Variant '%s' sample %d: %s"), *Label, s, *ErrMsg));
					return false;
				}
			}

			CaptureComp->CaptureScene();
			FlushRenderingCommands();

			FTextureRenderTargetResource* Res = RT->GameThread_GetRenderTargetResource();
			if (!Res || !Res->ReadLinearColorPixels(LinearPixels) || LinearPixels.Num() < Width * Height)
			{
				OutResult = MakeLookdevError(TEXT("RENDER_READBACK_FAILED"), FString::Printf(TEXT("Failed reading pixels for variant '%s' sample %d."), *Label, s));
				return false;
			}

			const FFrameMetrics M = ComputeFrameMetrics(
				LinearPixels,
				Width,
				Height,
				ActiveThreshold,
				4,
				s > 0 ? &PrevLuma : nullptr,
				CurrLuma,
				SampleStrideTicks * Dt);
			PrevLuma = CurrLuma;

			LumaSum += M.MeanLuma;
			CoverageSum += M.ActiveCoverage;
			P99Max = FMath::Max(P99Max, M.P99RGB);
			MaxRgb = FMath::Max(MaxRgb, M.MaxRGB);
			MaxEdge = FMath::Max(MaxEdge, M.MaxEdgeTouch);
			if (s > 0)
			{
				Speeds.Add(M.OpticalSpeedP50PxPerSec);
			}

			const int32 SimTick = WarmupTicks + s * SampleStrideTicks;
			SampleJsonArr.Add(MakeShared<FJsonValueObject>(FrameMetricsToJson(M, s, SimTick, SimTick * Dt)));

			// Blit tile into ContactSheet
			const int32 DstX = LeftW + s * (TileW + Gap);
			const int32 DstY = TopH + VarIdx * (TileH + Gap);
			for (int32 ty = 0; ty < TileH; ++ty)
			{
				const int32 sy = FMath::Clamp((ty * Height) / TileH, 0, Height - 1);
				for (int32 tx = 0; tx < TileW; ++tx)
				{
					const int32 sx = FMath::Clamp((tx * Width) / TileW, 0, Width - 1);
					const FLinearColor& C = LinearPixels[sy * Width + sx];
					SheetPixels[(DstY + ty) * SheetW + (DstX + tx)] = FColor(
						LinearToSRGBByteFast(C.R),
						LinearToSRGBByteFast(C.G),
						LinearToSRGBByteFast(C.B),
						255);
				}
			}
		}

		Speeds.Sort();
		const double MeanLuma = LumaSum / FMath::Max(1, SampleFrames);
		const double MeanCoverage = CoverageSum / FMath::Max(1, SampleFrames);
		const double MedianSpeed = Speeds.IsEmpty() ? 0.0 : Speeds[Speeds.Num() / 2];

		const bool bPassesConstraints =
			(MeanCoverage >= MinCoverage)
			&& (MeanCoverage <= MaxCoverage)
			&& (MaxEdge <= MaxEdgeTouch)
			&& (P99Max <= MaxP99Rgb)
			&& (MedianSpeed >= MinOpticalSpeed);

		if (bPassesConstraints)
		{
			PassingLabels.Add(Label);
		}

		// Multi-objective score favoring constraint satisfaction, target luma closeness, clean borders, and steady motion
		double Score = bPassesConstraints ? 100.0 : 0.0;
		Score -= FMath::Max(0.0, MaxEdge - MaxEdgeTouch) * 150.0;
		Score -= FMath::Max(0.0, P99Max - MaxP99Rgb) * 25.0;
		Score -= FMath::Max(0.0, MinCoverage - MeanCoverage) * 80.0;
		if (TargetMeanLuma >= 0.0)
		{
			Score -= FMath::Abs(MeanLuma - TargetMeanLuma) * 50.0;
		}
		else
		{
			Score += FMath::Clamp(MeanLuma, 0.0, 0.5) * 10.0;
		}
		Score += FMath::Min(MedianSpeed, 250.0) * 0.02;

		if (Score > BestScore)
		{
			BestScore = Score;
			BestLabel = Label;
		}

		const FColor LabelCol = bPassesConstraints ? FColor(110, 235, 145, 255) : FColor(245, 130, 120, 255);
		const int32 RowY = TopH + VarIdx * (TileH + Gap);
		DrawSmallLabel(SheetPixels, SheetW, SheetH, 10, RowY + 14, Label.Left(18), LabelCol);
		DrawSmallLabel(SheetPixels, SheetW, SheetH, 10, RowY + 34, FString::Printf(TEXT("COV:%.2f EDGE:%.3f"), MeanCoverage, MaxEdge));
		DrawSmallLabel(SheetPixels, SheetW, SheetH, 10, RowY + 52, FString::Printf(TEXT("LUM:%.3f P99:%.2f"), MeanLuma, P99Max));
		DrawSmallLabel(SheetPixels, SheetW, SheetH, 10, RowY + 70, FString::Printf(TEXT("FLOW:%.1f PX/S"), MedianSpeed));
		DrawSmallLabel(SheetPixels, SheetW, SheetH, 10, RowY + 90, bPassesConstraints ? TEXT("GATE: PASS") : TEXT("GATE: FAIL"), LabelCol);

		TSharedRef<FJsonObject> RowJson = MakeShared<FJsonObject>();
		RowJson->SetStringField(TEXT("label"), Label);
		RowJson->SetObjectField(TEXT("user_parameters"), *VarParams);
		RowJson->SetBoolField(TEXT("passes_constraints"), bPassesConstraints);
		RowJson->SetNumberField(TEXT("rank_score"), Score);
		RowJson->SetNumberField(TEXT("mean_luma"), MeanLuma);
		RowJson->SetNumberField(TEXT("mean_active_coverage"), MeanCoverage);
		RowJson->SetNumberField(TEXT("max_p99_rgb"), P99Max);
		RowJson->SetNumberField(TEXT("max_rgb"), MaxRgb);
		RowJson->SetNumberField(TEXT("max_edge_touch_ratio"), MaxEdge);
		RowJson->SetNumberField(TEXT("median_optical_speed_px_per_sec"), MedianSpeed);
		RowJson->SetArrayField(TEXT("samples"), SampleJsonArr);
		MatrixRows.Add(MakeShared<FJsonValueObject>(RowJson));
	}

	FString ContactSheetPath;
	Input->TryGetStringField(TEXT("contact_sheet_path"), ContactSheetPath);
	if (ContactSheetPath.IsEmpty())
	{
		ContactSheetPath = FPaths::ConvertRelativePathToFull(
			FPaths::ProjectSavedDir() / TEXT("Forge/Sweeps") / (System->GetName() + TEXT("_Sweep_") + FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8) + TEXT(".png")));
	}
	else
	{
		ContactSheetPath = FPaths::ConvertRelativePathToFull(ContactSheetPath);
	}
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(ContactSheetPath), true);
	TArray64<uint8> SheetPng;
	FImageUtils::PNGCompressImageArray(SheetW, SheetH, SheetPixels, SheetPng);
	if (!FFileHelper::SaveArrayToFile(SheetPng, *ContactSheetPath))
	{
		OutResult = MakeLookdevError(TEXT("CONTACT_SHEET_SAVE_FAILED"), FString::Printf(TEXT("Failed writing contact sheet to '%s'."), *ContactSheetPath));
		return false;
	}
	const FString SheetSha = Sha256BytesHex(TArrayView<const uint8>(SheetPng.GetData(), static_cast<int32>(SheetPng.Num())));

	if (System->GetOutermost()->IsDirty() != bDirtyBefore)
	{
		System->GetOutermost()->SetDirtyFlag(bDirtyBefore);
	}

	TArray<TSharedPtr<FJsonValue>> PassingJson;
	for (const FString& L : PassingLabels)
	{
		PassingJson.Add(MakeShared<FJsonValueString>(L));
	}

	TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
	Out->SetBoolField(TEXT("success"), true);
	Out->SetNumberField(TEXT("hlsl_recompiles"), 0);
	Out->SetNumberField(TEXT("editor_restart_seconds"), 0.0);
	Out->SetNumberField(TEXT("elapsed_seconds"), FPlatformTime::Seconds() - StartedAt);
	Out->SetStringField(TEXT("asset_path"), System->GetPathName());
	Out->SetNumberField(TEXT("variant_count"), NumVariants);
	Out->SetNumberField(TEXT("passing_variant_count"), PassingLabels.Num());
	Out->SetArrayField(TEXT("passing_variants"), PassingJson);
	Out->SetStringField(TEXT("recommended_variant"), BestLabel);
	Out->SetStringField(TEXT("contact_sheet_path"), ContactSheetPath);
	Out->SetStringField(TEXT("contact_sheet_sha256"), SheetSha);
	Out->SetNumberField(TEXT("contact_sheet_width"), SheetW);
	Out->SetNumberField(TEXT("contact_sheet_height"), SheetH);
	Out->SetObjectField(TEXT("camera"), CameraMeta);
	Out->SetBoolField(TEXT("all_assets_fully_resident"), bSweepAllAssetsFullyResident);
	Out->SetArrayField(TEXT("asset_residency"), SweepAssetResidencyJson);
	if (!SweepResidencyWarningsJson.IsEmpty())
	{
		Out->SetArrayField(TEXT("asset_residency_warnings"), SweepResidencyWarningsJson);
	}
	Out->SetArrayField(TEXT("matrix"), MatrixRows);
	Out->SetBoolField(TEXT("package_dirty_preserved"), System->GetOutermost()->IsDirty() == bDirtyBefore);
	OutResult = Out;
	return true;
}
