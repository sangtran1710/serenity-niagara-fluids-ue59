#include "VFXForgeRenderVerifier.h"

#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "ContentStreaming.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Factories/MaterialFactoryNew.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "NiagaraComponent.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraSystem.h"
#include "PreviewScene.h"
#include "RHI.h"
#include "RHIGlobals.h"
#include "RenderingThread.h"
#include "Runtime/Launch/Resources/Version.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#if WITH_EDITOR
#include "TextureCompiler.h"
#endif
#include "TextureResource.h"
#include "UObject/StrongObjectPtr.h"

namespace
{
TSharedRef<FJsonObject> MakeRVError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
	Obj->SetBoolField(TEXT("success"), false);
	Obj->SetStringField(TEXT("error_code"), Code);
	Obj->SetStringField(TEXT("error_message"), Message);
	return Obj;
}

bool RenderMIDToLinearPixels(
	UWorld* WorldCtx,
	UTextureRenderTarget2D* RT,
	UMaterialInstanceDynamic* MID,
	TArray<FLinearColor>& OutPixels)
{
	if (!WorldCtx || !RT || !MID) return false;
	UKismetRenderingLibrary::ClearRenderTarget2D(WorldCtx, RT, FLinearColor(0.0f, 0.0f, 0.0f, 0.0f));
	UKismetRenderingLibrary::DrawMaterialToRenderTarget(WorldCtx, RT, MID);
	FlushRenderingCommands();

	FTextureRenderTargetResource* Res = RT->GameThread_GetRenderTargetResource();
	if (!Res) return false;
	OutPixels.Reset();
	return Res->ReadLinearColorPixels(OutPixels);
}

struct FLinearImageStats
{
	double MeanLuma = 0.0;
	double MeanRGB = 0.0;
	double MinLuma = 1e9;
	double MaxRGB = 0.0;
	double MaxRed = 0.0;
	double CentroidX = 0.5;
	int32 OrangeFirePixels = 0;
	int32 ActivePixels = 0;
};

FLinearImageStats ComputeImageStats(const TArray<FLinearColor>& Pixels, int32 Width, int32 Height, double BgLuma = 0.0)
{
	FLinearImageStats S;
	if (Pixels.Num() < Width * Height || Width <= 0 || Height <= 0) return S;

	double SumLuma = 0.0;
	double SumRGB = 0.0;
	double WeightedX = 0.0;
	double WeightSum = 0.0;

	for (int32 Y = 0; Y < Height; ++Y)
	{
		for (int32 X = 0; X < Width; ++X)
		{
			const FLinearColor& C = Pixels[Y * Width + X];
			const double R = FMath::Max(0.0, static_cast<double>(C.R));
			const double G = FMath::Max(0.0, static_cast<double>(C.G));
			const double B = FMath::Max(0.0, static_cast<double>(C.B));
			const double Luma = 0.2126 * R + 0.7152 * G + 0.0722 * B;
			const double MaxC = FMath::Max3(R, G, B);
			SumLuma += Luma;
			SumRGB += (R + G + B) / 3.0;
			if (Luma < S.MinLuma) S.MinLuma = Luma;
			if (MaxC > S.MaxRGB) S.MaxRGB = MaxC;
			if (R > S.MaxRed) S.MaxRed = R;
			if (R > B + 0.05 && R > 0.15) ++S.OrangeFirePixels;
			if (FMath::Abs(Luma - BgLuma) > 0.01 || MaxC > BgLuma + 0.015)
			{
				++S.ActivePixels;
			}
			const double NX = (static_cast<double>(X) + 0.5) / static_cast<double>(Width);
			WeightedX += NX * Luma;
			WeightSum += Luma;
		}
	}
	const double Count = static_cast<double>(Width * Height);
	S.MeanLuma = SumLuma / Count;
	S.MeanRGB = SumRGB / Count;
	if (WeightSum > 1e-6) S.CentroidX = WeightedX / WeightSum;
	return S;
}

double ComputeLinearMAE(const TArray<FLinearColor>& A, const TArray<FLinearColor>& B, double& OutMaxAbs)
{
	OutMaxAbs = 0.0;
	const int32 N = FMath::Min(A.Num(), B.Num());
	if (N <= 0) return 0.0;
	double Sum = 0.0;
	for (int32 i = 0; i < N; ++i)
	{
		const double dR = FMath::Abs(static_cast<double>(A[i].R) - static_cast<double>(B[i].R));
		const double dG = FMath::Abs(static_cast<double>(A[i].G) - static_cast<double>(B[i].G));
		const double dB = FMath::Abs(static_cast<double>(A[i].B) - static_cast<double>(B[i].B));
		const double d = (dR + dG + dB) / 3.0;
		Sum += d;
		const double mx = FMath::Max3(dR, dG, dB);
		if (mx > OutMaxAbs) OutMaxAbs = mx;
	}
	return Sum / static_cast<double>(N);
}

uint8 LinearToSRGBByte(float Lin)
{
	const float C = FMath::Clamp(Lin, 0.0f, 1.0f);
	const float S = (C <= 0.0031308f) ? (12.92f * C) : (1.055f * FMath::Pow(C, 1.0f / 2.4f) - 0.055f);
	return static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(S * 255.0f), 0, 255));
}

/** Downsamples or copies a WxH linear pixel tile into a BGRA8 contact sheet at (DstX, DstY) of TileSize x TileSize. */
void BlitLinearTileToSheet(
	const TArray<FLinearColor>& SrcPixels,
	int32 SrcW, int32 SrcH,
	TArray<uint8>& SheetBGRA,
	int32 SheetW, int32 SheetH,
	int32 DstX, int32 DstY,
	int32 TileSize,
	FColor BorderColor)
{
	if (SrcPixels.Num() < SrcW * SrcH || SrcW <= 0 || SrcH <= 0) return;

	for (int32 ty = 0; ty < TileSize; ++ty)
	{
		const int32 sy = FMath::Clamp((ty * SrcH) / TileSize, 0, SrcH - 1);
		const int32 py = DstY + ty;
		if (py < 0 || py >= SheetH) continue;
		for (int32 tx = 0; tx < TileSize; ++tx)
		{
			const int32 sx = FMath::Clamp((tx * SrcW) / TileSize, 0, SrcW - 1);
			const int32 px = DstX + tx;
			if (px < 0 || px >= SheetW) continue;

			const int32 OutIdx = (py * SheetW + px) * 4;
			const bool bBorder = (tx < 3 || ty < 3 || tx >= TileSize - 3 || ty >= TileSize - 3);
			if (bBorder)
			{
				SheetBGRA[OutIdx + 0] = BorderColor.B;
				SheetBGRA[OutIdx + 1] = BorderColor.G;
				SheetBGRA[OutIdx + 2] = BorderColor.R;
				SheetBGRA[OutIdx + 3] = 255;
			}
			else
			{
				const FLinearColor& C = SrcPixels[sy * SrcW + sx];
				SheetBGRA[OutIdx + 0] = LinearToSRGBByte(C.B);
				SheetBGRA[OutIdx + 1] = LinearToSRGBByte(C.G);
				SheetBGRA[OutIdx + 2] = LinearToSRGBByte(C.R);
				SheetBGRA[OutIdx + 3] = 255;
			}
		}
	}
}

bool SaveBGRA8Png(const FString& FilePath, const TArray<uint8>& BGRA, int32 Width, int32 Height)
{
	IImageWrapperModule& ImgMod = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	TSharedPtr<IImageWrapper> Wrapper = ImgMod.CreateImageWrapper(EImageFormat::PNG);
	if (!Wrapper.IsValid()) return false;
	if (!Wrapper->SetRaw(BGRA.GetData(), BGRA.Num(), Width, Height, ERGBFormat::BGRA, 8)) return false;
	const TArray64<uint8>& Png = Wrapper->GetCompressed(100);
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(FilePath), true);
	return FFileHelper::SaveArrayToFile(TArrayView<const uint8>(Png.GetData(), static_cast<int32>(Png.Num())), *FilePath);
}

/** Forces all UTexture2D assets used by Material to stream full Mip 0 into D3D12 VRAM under -RenderOffscreen. */
void ForceMaterialTexturesResident(UMaterialInterface* Material)
{
	if (!Material) return;
	TArray<UTexture*> UsedTextures;
	Material->GetUsedTextures(UsedTextures);
#if WITH_EDITOR
	if (!UsedTextures.IsEmpty())
	{
		FTextureCompilingManager::Get().FinishCompilation(UsedTextures);
	}
#endif
	for (UTexture* Tex : UsedTextures)
	{
		if (UTexture2D* Tex2D = Cast<UTexture2D>(Tex))
		{
			Tex2D->SetForceMipLevelsToBeResident(60.0f);
			Tex2D->WaitForStreaming();
		}
	}
	IStreamingManager::Get().StreamAllResources(2.0f);
	FlushRenderingCommands();
}

/** Creates a transient Unlit Opaque backdrop material with VectorParameter "BackdropColor". */
TStrongObjectPtr<UMaterial> CreateTransientBackdropMaterial()
{
	UMaterialFactoryNew* Factory = NewObject<UMaterialFactoryNew>();
	const FName MatName = MakeUniqueObjectName(GetTransientPackage(), UMaterial::StaticClass(), TEXT("M_VFXForgeBackdrop"));
	TStrongObjectPtr<UMaterial> Mat(Cast<UMaterial>(Factory->FactoryCreateNew(
		UMaterial::StaticClass(), GetTransientPackage(), MatName, RF_Transient, nullptr, GWarn)));
	if (!Mat.IsValid()) return TStrongObjectPtr<UMaterial>();
	Mat->MaterialDomain = MD_Surface;
	Mat->BlendMode = BLEND_Opaque;
	Mat->SetShadingModel(MSM_Unlit);
	Mat->TwoSided = true;

	UMaterialExpressionVectorParameter* Col = Cast<UMaterialExpressionVectorParameter>(
		UMaterialEditingLibrary::CreateMaterialExpression(Mat.Get(), UMaterialExpressionVectorParameter::StaticClass(), -200, 0));
	Col->ParameterName = TEXT("BackdropColor");
	Col->DefaultValue = FLinearColor(0.0f, 0.0f, 0.0f, 1.0f);
	Col->ExpressionGUID = FGuid::NewGuid();
	UMaterialEditingLibrary::ConnectMaterialProperty(Col, TEXT(""), MP_EmissiveColor);
	// Compile directly without UMaterialEditingLibrary::RecompileMaterial (which invokes BuildTextureStreamingData -> CollectGarbage mid-call!).
	Mat->PreEditChange(nullptr);
	Mat->PostEditChange();
	Mat->EnsureIsComplete();
	return Mat;
}

/**
 * Renders a 3D World Niagara System or Material-mapped Sprite billboard inside an isolated FPreviewScene
 * via real D3D12 USceneCaptureComponent2D (SCS_SceneColorHDR -> exact linear radiance, zero ACES distortion!).
 */
struct FWorldD3D12Studio
{
	TUniquePtr<FPreviewScene> Scene;
	UStaticMeshComponent* BackdropMesh = nullptr;
	UStaticMeshComponent* SpritePlaneMesh = nullptr;
	UNiagaraComponent* NiagaraComp = nullptr;
	USceneCaptureComponent2D* CaptureComp = nullptr;
	TStrongObjectPtr<UMaterial> BackdropMaster;
	TStrongObjectPtr<UMaterialInstanceDynamic> BackdropMID;
	TStrongObjectPtr<UTextureRenderTarget2D> RT;
	int32 CaptureSize = 256;

	bool Init(int32 InCaptureSize = 256)
	{
		CaptureSize = InCaptureSize;
		FPreviewScene::ConstructionValues CVs;
		CVs.bDefaultLighting = false;
		CVs.bAllowAudioPlayback = false;
		CVs.bForceMipsResident = true;
		CVs.bCreatePhysicsScene = false;
		CVs.bShouldSimulatePhysics = false;
		Scene = MakeUnique<FPreviewScene>(CVs);
		UWorld* World = Scene->GetWorld();
		if (!World) return false;

		RT = TStrongObjectPtr<UTextureRenderTarget2D>(UKismetRenderingLibrary::CreateRenderTarget2D(
			World, CaptureSize, CaptureSize, RTF_RGBA16f, FLinearColor::Black, false));
		if (!RT.IsValid()) return false;

		BackdropMaster = CreateTransientBackdropMaterial();
		if (!BackdropMaster.IsValid()) return false;
		BackdropMID = TStrongObjectPtr<UMaterialInstanceDynamic>(UMaterialInstanceDynamic::Create(BackdropMaster.Get(), World));
		if (!BackdropMID.IsValid()) return false;

		UStaticMesh* PlaneMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
		if (!PlaneMesh) return false;

		// Backdrop plane at X = +300 facing -X (towards camera at X = -280)
		BackdropMesh = NewObject<UStaticMeshComponent>(World);
		BackdropMesh->SetStaticMesh(PlaneMesh);
		BackdropMesh->SetMaterial(0, BackdropMID.Get());
		BackdropMesh->SetCastShadow(false);
		Scene->AddComponent(BackdropMesh, FTransform(FRotator(90.0f, 0.0f, 0.0f), FVector(300.0f, 0.0f, 0.0f), FVector(12.0f, 12.0f, 1.0f)));

		// Centered 3D VFX Billboard Plane at X = 0 facing -X (for exact material+world-rotation+backdrop compositing)
		SpritePlaneMesh = NewObject<UStaticMeshComponent>(World);
		SpritePlaneMesh->SetStaticMesh(PlaneMesh);
		SpritePlaneMesh->SetCastShadow(false);
		SpritePlaneMesh->SetVisibility(false);
		Scene->AddComponent(SpritePlaneMesh, FTransform(FRotator(90.0f, 0.0f, 0.0f), FVector(0.0f, 0.0f, 0.0f), FVector(2.0f, 2.0f, 1.0f)));

		// Real UNiagaraComponent at origin (0, 0, 0)
		NiagaraComp = NewObject<UNiagaraComponent>(World);
		NiagaraComp->SetForceSolo(true);
		NiagaraComp->SetAutoActivate(false);
		NiagaraComp->SetCastShadow(false);
		Scene->AddComponent(NiagaraComp, FTransform::Identity);

		// Orthographic-like linear HDR SceneCaptureComponent2D at X = -280 looking at +X
		CaptureComp = NewObject<USceneCaptureComponent2D>(World);
		CaptureComp->TextureTarget = RT.Get();
		CaptureComp->ProjectionType = ECameraProjectionMode::Perspective;
		CaptureComp->FOVAngle = 45.0f;
		CaptureComp->CaptureSource = ESceneCaptureSource::SCS_SceneColorHDR;
		CaptureComp->bCaptureEveryFrame = false;
		CaptureComp->bCaptureOnMovement = false;
		CaptureComp->ShowFlags.SetAtmosphere(false);
		CaptureComp->ShowFlags.SetFog(false);
		CaptureComp->ShowFlags.SetBloom(false);
		CaptureComp->ShowFlags.SetEyeAdaptation(false);
		CaptureComp->ShowFlags.SetMotionBlur(false);
		CaptureComp->ShowFlags.SetTemporalAA(false);
		CaptureComp->ShowFlags.SetAntiAliasing(false);
		Scene->AddComponent(CaptureComp, FTransform(FRotator(0.0f, 0.0f, 0.0f), FVector(-280.0f, 0.0f, 0.0f)));

		World->SendAllEndOfFrameUpdates();
		return true;
	}

	void SetBackdropValue(float LinearGray)
	{
		if (BackdropMID.IsValid())
		{
			BackdropMID->SetVectorParameterValue(TEXT("BackdropColor"), FLinearColor(LinearGray, LinearGray, LinearGray, 1.0f));
		}
	}

	void SetCameraOrbitYaw(float YawDeg, float Distance = 280.0f)
	{
		if (!CaptureComp || !BackdropMesh) return;
		const float Rad = FMath::DegreesToRadians(YawDeg);
		const FVector CamPos(-Distance * FMath::Cos(Rad), -Distance * FMath::Sin(Rad), 0.0f);
		const FRotator CamRot = (FVector::ZeroVector - CamPos).Rotation();
		CaptureComp->SetWorldLocationAndRotation(CamPos, CamRot);

		// Place backdrop directly behind origin relative to camera
		const FVector BgPos(300.0f * FMath::Cos(Rad), 300.0f * FMath::Sin(Rad), 0.0f);
		const FRotator BgRot = FRotator(90.0f, YawDeg, 0.0f);
		BackdropMesh->SetWorldLocationAndRotation(BgPos, BgRot);
	}

	bool CaptureNiagaraAtTime(UNiagaraSystem* System, float SimSeconds, TArray<FLinearColor>& OutPixels, float CameraYawDeg = 0.0f)
	{
		if (!Scene.IsValid() || !NiagaraComp || !CaptureComp || !System) return false;
		SpritePlaneMesh->SetVisibility(false);
		NiagaraComp->SetVisibility(true);
		SetCameraOrbitYaw(CameraYawDeg, 120.0f);

		NiagaraComp->DeactivateImmediate();
		NiagaraComp->SetAsset(System);
		NiagaraComp->SetForceSolo(true);
		NiagaraComp->SetAgeUpdateMode(ENiagaraAgeUpdateMode::DesiredAge);
		NiagaraComp->SetDesiredAge(0.0f);
		NiagaraComp->Activate(true);

		const int32 Steps = FMath::Max(2, FMath::RoundToInt(SimSeconds * 60.0f));
		NiagaraComp->AdvanceSimulation(Steps, 1.0f / 60.0f);
		NiagaraComp->MarkRenderStateDirty();
		Scene->GetWorld()->SendAllEndOfFrameUpdates();

		CaptureComp->CaptureScene();
		FlushRenderingCommands();

		FTextureRenderTargetResource* Res = RT->GameThread_GetRenderTargetResource();
		if (!Res) return false;
		OutPixels.Reset();
		return Res->ReadLinearColorPixels(OutPixels);
	}

	bool CaptureBillboardMID(UMaterialInterface* Mat, TArray<FLinearColor>& OutPixels, float CameraYawDeg = 0.0f)
	{
		if (!Scene.IsValid() || !SpritePlaneMesh || !CaptureComp || !Mat) return false;
		NiagaraComp->DeactivateImmediate();
		NiagaraComp->SetVisibility(false);
		SetCameraOrbitYaw(CameraYawDeg);

		// Face billboard upright toward camera:
		// Plane local +X (U: 0->1) = CamRight, local +Y (V: 0->1) = -WorldUp (top-to-bottom), local +Z (normal) = -CamForward
		const float Rad = FMath::DegreesToRadians(CameraYawDeg);
		const FVector CamForward(FMath::Cos(Rad), FMath::Sin(Rad), 0.0f);
		const FVector CamRight(-FMath::Sin(Rad), FMath::Cos(Rad), 0.0f);
		const FRotator BillRot = FRotationMatrix::MakeFromXZ(CamRight, -CamForward).Rotator();
		SpritePlaneMesh->SetWorldLocationAndRotation(FVector::ZeroVector, BillRot);
		SpritePlaneMesh->SetMaterial(0, Mat);
		SpritePlaneMesh->SetVisibility(true);
		SpritePlaneMesh->MarkRenderStateDirty();
		Scene->GetWorld()->SendAllEndOfFrameUpdates();

		CaptureComp->CaptureScene();
		FlushRenderingCommands();

		FTextureRenderTargetResource* Res = RT->GameThread_GetRenderTargetResource();
		if (!Res) return false;
		OutPixels.Reset();
		return Res->ReadLinearColorPixels(OutPixels);
	}
};
} // namespace

bool FVFXForgeRenderVerifier::IsLiveHardwareRHIAvailable(FString& OutRHIName, FString& OutAdapterName)
{
	OutRHIName = GDynamicRHI ? FString(GDynamicRHI->GetName()) : TEXT("None");
	OutAdapterName = GRHIAdapterName;
	if (!FApp::CanEverRender() || !GDynamicRHI)
	{
		return false;
	}
	if (OutRHIName.Equals(TEXT("Null"), ESearchCase::IgnoreCase) || OutRHIName.Equals(TEXT("NullDrv"), ESearchCase::IgnoreCase))
	{
		return false;
	}
	return true;
}

bool FVFXForgeRenderVerifier::VerifyMaterialParameterInfluence(
	UMaterialInterface* Material,
	const TMap<FName, float>& BaseScalars,
	const TMap<FName, FLinearColor>& BaseVectors,
	const TArray<FVFXParamInterventionSpec>& Interventions,
	TSharedPtr<FJsonObject>& OutResult)
{
	FString RHIName, AdapterName;
	if (!IsLiveHardwareRHIAvailable(RHIName, AdapterName))
	{
		OutResult = MakeRVError(
			TEXT("RHI_REQUIRED_FOR_RENDER_TRUTH"),
			FString::Printf(TEXT("Live hardware RHI required (current RHI='%s'). Re-run with -RenderOffscreen -D3D12."), *RHIName));
		OutResult->SetStringField(TEXT("status"), TEXT("SKIPPED_NULL_RHI"));
		OutResult->SetStringField(TEXT("rhi_name"), RHIName);
		return false;
	}

	if (!Material)
	{
		OutResult = MakeRVError(TEXT("INVALID_MATERIAL"), TEXT("Material pointer is null."));
		return false;
	}
	ForceMaterialTexturesResident(Material);

	FPreviewScene::ConstructionValues CVs;
	CVs.bDefaultLighting = false;
	CVs.bCreatePhysicsScene = false;
	FPreviewScene Preview(CVs);
	UWorld* World = Preview.GetWorld();
	constexpr int32 RTSize = 256;
	TStrongObjectPtr<UTextureRenderTarget2D> RT(UKismetRenderingLibrary::CreateRenderTarget2D(
		World, RTSize, RTSize, RTF_RGBA16f, FLinearColor::Black, false));
	TStrongObjectPtr<UMaterialInstanceDynamic> MID(UMaterialInstanceDynamic::Create(Material, World));
	if (!World || !RT.IsValid() || !MID.IsValid())
	{
		OutResult = MakeRVError(TEXT("RT_ALLOC_FAILED"), TEXT("Failed to allocate D3D12 RenderTarget2D or MID."));
		return false;
	}

	auto ResetBaseParams = [&]()
	{
		MID->ClearParameterValues();
		for (const TPair<FName, float>& Pair : BaseScalars)
		{
			MID->SetScalarParameterValue(Pair.Key, Pair.Value);
		}
		for (const TPair<FName, FLinearColor>& Pair : BaseVectors)
		{
			MID->SetVectorParameterValue(Pair.Key, Pair.Value);
		}
	};

	TArray<TSharedPtr<FJsonValue>> ProbeResults;
	bool bAllPassed = true;
	FString FirstFailCode;
	FString FirstFailMsg;

	for (const FVFXParamInterventionSpec& Spec : Interventions)
	{
		ResetBaseParams();
		if (Spec.bIsVector) MID->SetVectorParameterValue(FName(*Spec.ParameterName), Spec.VectorA);
		else MID->SetScalarParameterValue(FName(*Spec.ParameterName), Spec.ScalarA);

		TArray<FLinearColor> PixA;
		if (!RenderMIDToLinearPixels(World, RT.Get(), MID.Get(), PixA))
		{
			OutResult = MakeRVError(TEXT("RENDER_READBACK_FAILED"), FString::Printf(TEXT("Failed to readback D3D12 pixels for %s (A)."), *Spec.ParameterName));
			return false;
		}

		if (Spec.bIsVector) MID->SetVectorParameterValue(FName(*Spec.ParameterName), Spec.VectorB);
		else MID->SetScalarParameterValue(FName(*Spec.ParameterName), Spec.ScalarB);

		TArray<FLinearColor> PixB;
		if (!RenderMIDToLinearPixels(World, RT.Get(), MID.Get(), PixB))
		{
			OutResult = MakeRVError(TEXT("RENDER_READBACK_FAILED"), FString::Printf(TEXT("Failed to readback D3D12 pixels for %s (B)."), *Spec.ParameterName));
			return false;
		}

		double MaxAbs = 0.0;
		const double MAE = ComputeLinearMAE(PixA, PixB, MaxAbs);
		const FLinearImageStats StatsA = ComputeImageStats(PixA, RTSize, RTSize);
		const FLinearImageStats StatsB = ComputeImageStats(PixB, RTSize, RTSize);
		const double EnergyRatio = StatsB.MeanRGB / FMath::Max(StatsA.MeanRGB, 1e-6);

		bool bPassed = (MAE > static_cast<double>(Spec.MinExpectedMAE));
		FString Reason;
		if (!bPassed)
		{
			Reason = FString::Printf(TEXT("MAE %.6f <= threshold %.6f (no observable GPU render effect)"), MAE, Spec.MinExpectedMAE);
		}
		if (bPassed && Spec.MinEnergyRatio > 0.0f && EnergyRatio < static_cast<double>(Spec.MinEnergyRatio))
		{
			bPassed = false;
			Reason = FString::Printf(TEXT("EnergyRatio %.3f < min %.3f"), EnergyRatio, Spec.MinEnergyRatio);
		}
		if (bPassed && Spec.bCheckCentroidShiftLeft && !(StatsA.CentroidX > StatsB.CentroidX + 0.002))
		{
			bPassed = false;
			Reason = FString::Printf(TEXT("CentroidX did not shift right->left (+X=%.4f vs -X=%.4f)"), StatsA.CentroidX, StatsB.CentroidX);
		}
		if (bPassed && Spec.bCheckOrangeFirePreserved && StatsB.OrangeFirePixels < 10)
		{
			bPassed = false;
			Reason = FString::Printf(TEXT("Orange fire pixels (R>B+0.05) lost under relighting: count=%d"), StatsB.OrangeFirePixels);
		}

		if (!bPassed && bAllPassed)
		{
			bAllPassed = false;
			FirstFailCode = (MAE <= static_cast<double>(Spec.MinExpectedMAE))
				? TEXT("PARAMETER_NO_OBSERVABLE_RENDER_EFFECT")
				: TEXT("PARAMETER_BEHAVIOR_MISMATCH");
			FirstFailMsg = FString::Printf(TEXT("Parameter '%s' failed D3D12 verification: %s"), *Spec.ParameterName, *Reason);
		}

		TSharedRef<FJsonObject> Item = MakeShared<FJsonObject>();
		Item->SetStringField(TEXT("parameter_name"), Spec.ParameterName);
		Item->SetBoolField(TEXT("passed"), bPassed);
		Item->SetNumberField(TEXT("mae"), MAE);
		Item->SetNumberField(TEXT("max_abs_diff"), MaxAbs);
		Item->SetNumberField(TEXT("mean_rgb_a"), StatsA.MeanRGB);
		Item->SetNumberField(TEXT("mean_rgb_b"), StatsB.MeanRGB);
		Item->SetNumberField(TEXT("energy_ratio"), EnergyRatio);
		Item->SetNumberField(TEXT("centroid_x_a"), StatsA.CentroidX);
		Item->SetNumberField(TEXT("centroid_x_b"), StatsB.CentroidX);
		Item->SetNumberField(TEXT("orange_fire_pixels_b"), StatsB.OrangeFirePixels);
		if (!Reason.IsEmpty()) Item->SetStringField(TEXT("failure_reason"), Reason);
		ProbeResults.Add(MakeShared<FJsonValueObject>(Item));
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), bAllPassed);
	if (!bAllPassed)
	{
		OutResult->SetStringField(TEXT("error_code"), FirstFailCode);
		OutResult->SetStringField(TEXT("error_message"), FirstFailMsg);
	}
	OutResult->SetStringField(TEXT("rhi_name"), RHIName);
	OutResult->SetStringField(TEXT("adapter_name"), AdapterName);
	OutResult->SetStringField(TEXT("material_path"), Material->GetPathName());
	OutResult->SetArrayField(TEXT("probes"), ProbeResults);
	return bAllPassed;
}

bool FVFXForgeRenderVerifier::VerifyMaterialParameterInfluenceJson(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = MakeRVError(TEXT("WRONG_THREAD"), TEXT("verify_material_parameter_influence must run on game thread."));
		return false;
	}
	FString MatPath;
	if (!Input.IsValid() || !Input->TryGetStringField(TEXT("material_path"), MatPath) || MatPath.IsEmpty())
	{
		OutResult = MakeRVError(TEXT("INVALID_ARGUMENT"), TEXT("material_path is required."));
		return false;
	}
	UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, *MatPath);
	if (!Mat)
	{
		OutResult = MakeRVError(TEXT("ASSET_NOT_FOUND"), FString::Printf(TEXT("Could not load material %s."), *MatPath));
		return false;
	}

	TMap<FName, float> BaseScalars;
	const TSharedPtr<FJsonObject>* BaseScPtr = nullptr;
	if (Input->TryGetObjectField(TEXT("base_scalars"), BaseScPtr) && BaseScPtr && BaseScPtr->IsValid())
	{
		for (const auto& Pair : (*BaseScPtr)->Values)
		{
			if (Pair.Value.IsValid() && Pair.Value->Type == EJson::Number)
			{
				BaseScalars.Add(FName(*Pair.Key), static_cast<float>(Pair.Value->AsNumber()));
			}
		}
	}

	TArray<FVFXParamInterventionSpec> Specs;
	const TArray<TSharedPtr<FJsonValue>>* ProbesArr = nullptr;
	if (Input->TryGetArrayField(TEXT("interventions"), ProbesArr) && ProbesArr)
	{
		for (const TSharedPtr<FJsonValue>& V : *ProbesArr)
		{
			if (!V.IsValid() || V->Type != EJson::Object) continue;
			const TSharedPtr<FJsonObject> O = V->AsObject();
			FVFXParamInterventionSpec S;
			O->TryGetStringField(TEXT("parameter_name"), S.ParameterName);
			double A = 0.0, B = 1.0, MinMae = 0.001;
			O->TryGetNumberField(TEXT("value_a"), A);
			O->TryGetNumberField(TEXT("value_b"), B);
			O->TryGetNumberField(TEXT("min_mae"), MinMae);
			S.ScalarA = static_cast<float>(A);
			S.ScalarB = static_cast<float>(B);
			S.MinExpectedMAE = static_cast<float>(MinMae);
			Specs.Add(S);
		}
	}
	return VerifyMaterialParameterInfluence(Mat, BaseScalars, {}, Specs, OutResult);
}

bool FVFXForgeRenderVerifier::RunGoldenSliceD3D12RenderTruth(
	const FString& GoldenReceiptJsonPath,
	const FString& OutSheetPngPath,
	const FString& OutReceiptJsonPath,
	TSharedPtr<FJsonObject>& OutResult)
{
	FString RHIName, AdapterName;
	if (!IsLiveHardwareRHIAvailable(RHIName, AdapterName))
	{
		OutResult = MakeRVError(
			TEXT("RHI_REQUIRED_FOR_RENDER_TRUTH"),
			FString::Printf(TEXT("Live D3D12 RHI required (current RHI='%s')."), *RHIName));
		OutResult->SetStringField(TEXT("status"), TEXT("SKIPPED_NULL_RHI"));
		return false;
	}

	FString ReceiptText;
	if (!FFileHelper::LoadFileToString(ReceiptText, *GoldenReceiptJsonPath))
	{
		OutResult = MakeRVError(TEXT("RECEIPT_NOT_FOUND"), FString::Printf(TEXT("Could not read %s."), *GoldenReceiptJsonPath));
		return false;
	}
	TSharedPtr<FJsonObject> ReceiptObj;
	const TSharedRef<TJsonReader<>> Rdr = TJsonReaderFactory<>::Create(ReceiptText);
	if (!FJsonSerializer::Deserialize(Rdr, ReceiptObj) || !ReceiptObj.IsValid())
	{
		OutResult = MakeRVError(TEXT("RECEIPT_PARSE_FAILED"), TEXT("Invalid golden_ue58_l5_receipt.json."));
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Receipts = nullptr;
	if (!ReceiptObj->TryGetArrayField(TEXT("receipts"), Receipts) || !Receipts || Receipts->IsEmpty())
	{
		OutResult = MakeRVError(TEXT("RECEIPTS_EMPTY"), TEXT("No golden fixture receipts found."));
		return false;
	}

	FWorldD3D12Studio Studio;
	if (!Studio.Init(256))
	{
		OutResult = MakeRVError(TEXT("STUDIO_INIT_FAILED"), TEXT("Failed to initialize D3D12 FPreviewScene capture studio."));
		return false;
	}

	// Compose a 5 rows (G01..G05) x 4 cols contact sheet (each tile 256x256 -> 1024x1280 PNG!)
	constexpr int32 TileSz = 256;
	constexpr int32 SheetCols = 4;
	const int32 SheetRows = FMath::Max(1, Receipts->Num());
	const int32 SheetW = SheetCols * TileSz;
	const int32 SheetH = SheetRows * TileSz;
	TArray<uint8> SheetBGRA;
	SheetBGRA.Init(18, SheetW * SheetH * 4);
	for (int32 i = 0; i < SheetW * SheetH; ++i) SheetBGRA[i * 4 + 3] = 255;

	TArray<TSharedPtr<FJsonValue>> FixtureTruths;
	bool bAllPassed = true;

	for (int32 RowIdx = 0; RowIdx < Receipts->Num(); ++RowIdx)
	{
		const TSharedPtr<FJsonObject> Entry = (*Receipts)[RowIdx]->AsObject();
		if (!Entry.IsValid()) continue;

		const FString FixtureId = Entry->GetStringField(TEXT("fixture_id"));
		const FString MIPath = Entry->GetStringField(TEXT("material_instance_path"));
		const FString NSPath = Entry->GetStringField(TEXT("niagara_system_path"));
		const FString MatFamily = Entry->GetStringField(TEXT("material_family"));
		const bool bHasMV = Entry->GetObjectField(TEXT("imported_textures"))->HasField(TEXT("motion_vectors"));
		const bool bHasSixPt = Entry->GetObjectField(TEXT("imported_textures"))->HasField(TEXT("six_point_tlr"));

		UMaterialInterface* MI = LoadObject<UMaterialInterface>(nullptr, *MIPath);
		UNiagaraSystem* NS = LoadObject<UNiagaraSystem>(nullptr, *NSPath);
		if (!MI || !NS)
		{
			bAllPassed = false;
			continue;
		}

		// 1. Black-Box Shader Behavioral Interventions (PARAMETER_NO_OBSERVABLE_RENDER_EFFECT)
		TMap<FName, float> BaseScalars;
		BaseScalars.Add(TEXT("UseTestFrameOverride"), 1.0f);
		BaseScalars.Add(TEXT("TestFrameOverride"), 6.5f);
		BaseScalars.Add(TEXT("LightDirectionIsCameraLocal"), 1.0f);
		if (bHasSixPt)
		{
			BaseScalars.Add(TEXT("UseSixPointRelight"), 1.0f);
		}
		TMap<FName, FLinearColor> BaseVectors;
		BaseVectors.Add(TEXT("LightDirection"), FLinearColor(0.577f, 0.577f, 0.577f, 1.0f));

		TArray<FVFXParamInterventionSpec> Interventions;
		{
			FVFXParamInterventionSpec F;
			F.ParameterName = TEXT("TestFrameOverride");
			F.ScalarA = 0.0f; F.ScalarB = 7.0f; F.MinExpectedMAE = 0.005f;
			Interventions.Add(F);
		}
		{
			FVFXParamInterventionSpec M;
			M.ParameterName = TEXT("MipSafeUVInset");
			M.ScalarA = 0.0f; M.ScalarB = 0.06f; M.MinExpectedMAE = 0.001f;
			Interventions.Add(M);
		}
		if (bHasMV)
		{
			FVFXParamInterventionSpec MV;
			MV.ParameterName = TEXT("MotionVectorScale");
			MV.ScalarA = 0.0f; MV.ScalarB = 0.05f; MV.MinExpectedMAE = 0.0005f;
			Interventions.Add(MV);
		}
		if (MatFamily.Equals(TEXT("MF_Fire_EmissiveOnly"), ESearchCase::IgnoreCase)
			|| MatFamily.Equals(TEXT("MF_Smoke_6Point"), ESearchCase::IgnoreCase))
		{
			FVFXParamInterventionSpec E;
			E.ParameterName = TEXT("EmissiveIntensity");
			E.ScalarA = 1.0f; E.ScalarB = 2.0f; E.MinExpectedMAE = 0.005f; E.MinEnergyRatio = 1.5f;
			Interventions.Add(E);
		}
		else
		{
			FVFXParamInterventionSpec E;
			E.ParameterName = TEXT("EmissiveBoost");
			E.ScalarA = 1.0f; E.ScalarB = 2.5f; E.MinExpectedMAE = 0.002f;
			Interventions.Add(E);
		}
		if (bHasSixPt)
		{
			FVFXParamInterventionSpec L;
			L.ParameterName = TEXT("LightDirection");
			L.bIsVector = true;
			L.VectorA = FLinearColor(1.0f, 0.0f, 0.0f, 1.0f);
			L.VectorB = FLinearColor(-1.0f, 0.0f, 0.0f, 1.0f);
			// Hybrid composite deliberately preserves unlit fire core while relighting smoke envelope -> slightly lower full-tile MAE floor
			L.MinExpectedMAE = MatFamily.Equals(TEXT("MF_FireSmoke_Composite"), ESearchCase::IgnoreCase) ? 0.003f : 0.008f;
			L.bCheckCentroidShiftLeft = MatFamily.Equals(TEXT("MF_Smoke_6Point"), ESearchCase::IgnoreCase);
			L.bCheckOrangeFirePreserved = MatFamily.Equals(TEXT("MF_FireSmoke_Composite"), ESearchCase::IgnoreCase);
			Interventions.Add(L);
		}

		TSharedPtr<FJsonObject> ShaderRes;
		const bool bShaderOk = VerifyMaterialParameterInfluence(MI, BaseScalars, BaseVectors, Interventions, ShaderRes);
		if (!bShaderOk) bAllPassed = false;

		// 2. Live D3D12 3D World Captures across Black (0.0), Bright (0.35), Gray (0.50), plus Fixture-Specific Matrix!
		UMaterialInstanceDynamic* WorldMID = UMaterialInstanceDynamic::Create(MI, Studio.Scene->GetWorld());
		WorldMID->SetScalarParameterValue(TEXT("UseTestFrameOverride"), 1.0f);
		WorldMID->SetScalarParameterValue(TEXT("TestFrameOverride"), 7.5f);
		WorldMID->SetScalarParameterValue(TEXT("LightDirectionIsCameraLocal"), 0.0f);
		if (bHasSixPt) WorldMID->SetScalarParameterValue(TEXT("UseSixPointRelight"), 1.0f);

		TArray<FLinearColor> Tile0_Black, Tile1_Bright035, Tile2_Gray050, Tile3_Special;

		Studio.SetBackdropValue(0.0f);
		Studio.CaptureBillboardMID(WorldMID, Tile0_Black, 0.0f);

		Studio.SetBackdropValue(0.35f);
		Studio.CaptureBillboardMID(WorldMID, Tile1_Bright035, 0.0f);

		Studio.SetBackdropValue(0.50f);
		Studio.CaptureBillboardMID(WorldMID, Tile2_Gray050, 0.0f);

		// Also run real 3D UNiagaraComponent capture & fixture-specific quantitative truths!
		TSharedRef<FJsonObject> MatrixChecks = MakeShared<FJsonObject>();
		bool bFixtureMatrixOk = true;

		const FLinearImageStats BrightStats = ComputeImageStats(Tile1_Bright035, 256, 256, 0.35);
		const FLinearImageStats BlackStats = ComputeImageStats(Tile0_Black, 256, 256, 0.0);
		MatrixChecks->SetNumberField(TEXT("black_max_rgb"), BlackStats.MaxRGB);
		MatrixChecks->SetNumberField(TEXT("bright035_min_luma"), BrightStats.MinLuma);
		MatrixChecks->SetNumberField(TEXT("bright035_max_rgb"), BrightStats.MaxRGB);
		MatrixChecks->SetNumberField(TEXT("bright035_max_red"), BrightStats.MaxRed);

		if (FixtureId == TEXT("G01_PureEmissiveFlame"))
		{
			// Additive over 0.35: fire pixels > 0.36 and NEVER darken below 0.345!
			const bool bAdditiveOk = (BrightStats.MaxRGB > 0.36) && (BrightStats.MinLuma >= 0.34);
			MatrixChecks->SetBoolField(TEXT("additive_bright_bg_no_darken"), bAdditiveOk);
			if (!bAdditiveOk) bFixtureMatrixOk = false;

			// Real 3D Niagara Cutout 8v vs Full Quad A/B MAE < 0.005!
			Studio.SetBackdropValue(0.0f);
			TArray<FLinearColor> NiagaraCutout8v, NiagaraFullQuad;
			Studio.CaptureNiagaraAtTime(NS, 0.25f, NiagaraCutout8v, 0.0f);
			Tile3_Special = NiagaraCutout8v;

			// Swap temporarily to Full Quad (4v, no cutout), capture, then restore cleanly!
			UNiagaraSpriteRendererProperties* Sprite = nullptr;
			TObjectPtr<UTexture2D> SavedCutoutTex = nullptr;
			TEnumAsByte<ESubUVBoundingVertexCount> SavedMode = BVC_EightVertices;
			if (NS->GetEmitterHandles().Num() > 0)
			{
				const FVersionedNiagaraEmitterData* Data = NS->GetEmitterHandles()[0].GetEmitterData();
				if (Data && Data->GetRenderers().Num() > 0)
				{
					Sprite = Cast<UNiagaraSpriteRendererProperties>(Data->GetRenderers()[0]);
				}
			}
			double CutoutVsFullMAE = 0.0;
			if (Sprite)
			{
				SavedCutoutTex = Sprite->CutoutTexture;
				SavedMode = Sprite->BoundingMode;
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 9
				const ENiagaraSpriteCutoutMode SavedCutoutMode = Sprite->CutoutMode;
				Sprite->CutoutMode = ENiagaraSpriteCutoutMode::None;
#endif
				Sprite->CutoutTexture = nullptr;
				Sprite->BoundingMode = BVC_FourVertices;
				Sprite->CacheDerivedData();
				Studio.CaptureNiagaraAtTime(NS, 0.25f, NiagaraFullQuad, 0.0f);
				// Restore
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 9
				Sprite->CutoutMode = SavedCutoutMode;
#endif
				Sprite->CutoutTexture = SavedCutoutTex;
				Sprite->BoundingMode = SavedMode;
				Sprite->CacheDerivedData();

				double MaxD = 0.0;
				CutoutVsFullMAE = ComputeLinearMAE(NiagaraCutout8v, NiagaraFullQuad, MaxD);
			}
			const bool bCutoutSafe = (CutoutVsFullMAE < 0.005);
			MatrixChecks->SetNumberField(TEXT("cutout_8v_vs_full_quad_mae"), CutoutVsFullMAE);
			MatrixChecks->SetBoolField(TEXT("cutout_zero_clip_verified"), bCutoutSafe);
			if (!bCutoutSafe) bFixtureMatrixOk = false;
		}
		else if (FixtureId == TEXT("G02_PureSixPointSmoke"))
		{
			// World-space light + 90-deg camera orbit + diagonal (0.577,0.577,0.577) no 1.73x blowout!
			Studio.SetBackdropValue(0.35f);
			WorldMID->SetScalarParameterValue(TEXT("LightDirectionIsCameraLocal"), 0.0f);
			WorldMID->SetVectorParameterValue(TEXT("LightDirection"), FLinearColor(0.577f, 0.577f, 0.577f, 1.0f));
			TArray<FLinearColor> Yaw0, Yaw90;
			Studio.CaptureBillboardMID(WorldMID, Yaw0, 0.0f);
			Studio.CaptureBillboardMID(WorldMID, Yaw90, 90.0f);
			Tile3_Special = Yaw90;

			double MaxD = 0.0;
			const double OrbitDelta = ComputeLinearMAE(Yaw0, Yaw90, MaxD);
			const FLinearImageStats DiagStats = ComputeImageStats(Yaw0, 256, 256, 0.35);
			const bool bNoBlowout = (DiagStats.MaxRGB < 1.35);
			const bool bOrbitDistinct = (OrbitDelta > 0.002);
			MatrixChecks->SetNumberField(TEXT("yaw0_vs_yaw90_mae"), OrbitDelta);
			MatrixChecks->SetNumberField(TEXT("diagonal_max_rgb"), DiagStats.MaxRGB);
			MatrixChecks->SetBoolField(TEXT("diagonal_no_blowout"), bNoBlowout);
			MatrixChecks->SetBoolField(TEXT("world_orbit_90deg_relight_active"), bOrbitDistinct);
			if (!bNoBlowout || !bOrbitDistinct) bFixtureMatrixOk = false;
		}
		else if (FixtureId == TEXT("G03_FireSmokeHybrid"))
		{
			// Over 0.35 bright BG: BOTH dark smoke occlusion (< 0.32) AND glowing orange fire (> 0.40)!
			const bool bHybridDual = (BrightStats.MinLuma < 0.32) && (BrightStats.MaxRed > 0.40);
			MatrixChecks->SetBoolField(TEXT("hybrid_simultaneous_smoke_occlusion_and_fire_glow"), bHybridDual);
			if (!bHybridDual) bFixtureMatrixOk = false;

			// Tile 3: relit with LightDirection (-1, 0, 0) camera-local to visually verify fire preservation!
			Studio.SetBackdropValue(0.35f);
			WorldMID->SetScalarParameterValue(TEXT("LightDirectionIsCameraLocal"), 1.0f);
			WorldMID->SetVectorParameterValue(TEXT("LightDirection"), FLinearColor(-1.0f, 0.0f, 0.0f, 1.0f));
			Studio.CaptureBillboardMID(WorldMID, Tile3_Special, 0.0f);
		}
		else if (FixtureId == TEXT("G04_OneShotExplosion"))
		{
			// One-shot frame progression grows monotonically from ignition (F1) -> peak (F14) without early wrap
			Studio.SetBackdropValue(0.0f);
			WorldMID->SetScalarParameterValue(TEXT("TestFrameOverride"), 1.0f);
			TArray<FLinearColor> EarlyF, PeakF;
			Studio.CaptureBillboardMID(WorldMID, EarlyF, 0.0f);
			WorldMID->SetScalarParameterValue(TEXT("TestFrameOverride"), 14.0f);
			Studio.CaptureBillboardMID(WorldMID, PeakF, 0.0f);
			Tile3_Special = PeakF;

			const FLinearImageStats EarlySt = ComputeImageStats(EarlyF, 256, 256, 0.0);
			const FLinearImageStats PeakSt = ComputeImageStats(PeakF, 256, 256, 0.0);
			const bool bGrows = (PeakSt.ActivePixels > EarlySt.ActivePixels) && (PeakSt.MeanLuma > EarlySt.MeanLuma);
			MatrixChecks->SetNumberField(TEXT("early_active_pixels"), EarlySt.ActivePixels);
			MatrixChecks->SetNumberField(TEXT("peak_active_pixels"), PeakSt.ActivePixels);
			MatrixChecks->SetBoolField(TEXT("oneshot_monotonic_growth"), bGrows);
			if (!bGrows) bFixtureMatrixOk = false;
		}
		else
		{
			// G05_ContinuousLoopMV: Wrap boundary Frame 63.5 (63 -> 0) renders non-black seamlessly with MV warp!
			Studio.SetBackdropValue(0.0f);
			WorldMID->SetScalarParameterValue(TEXT("TestFrameOverride"), 63.5f);
			WorldMID->SetScalarParameterValue(TEXT("MotionVectorScale"), 0.008047f);
			Studio.CaptureBillboardMID(WorldMID, Tile3_Special, 0.0f);

			const FLinearImageStats WrapSt = ComputeImageStats(Tile3_Special, 256, 256, 0.0);
			const bool bWrapOk = (WrapSt.MaxRGB > 0.15) && (WrapSt.ActivePixels > 100);
			MatrixChecks->SetNumberField(TEXT("loop_wrap_f63_5_max_rgb"), WrapSt.MaxRGB);
			MatrixChecks->SetNumberField(TEXT("loop_wrap_f63_5_active_pixels"), WrapSt.ActivePixels);
			MatrixChecks->SetBoolField(TEXT("loop_wrap_no_black_drop"), bWrapOk);
			if (!bWrapOk) bFixtureMatrixOk = false;
		}

		if (!bFixtureMatrixOk) bAllPassed = false;

		const FColor BorderCol = (bShaderOk && bFixtureMatrixOk) ? FColor(40, 210, 95) : FColor(235, 55, 55);
		BlitLinearTileToSheet(Tile0_Black, 256, 256, SheetBGRA, SheetW, SheetH, 0 * TileSz, RowIdx * TileSz, TileSz, BorderCol);
		BlitLinearTileToSheet(Tile1_Bright035, 256, 256, SheetBGRA, SheetW, SheetH, 1 * TileSz, RowIdx * TileSz, TileSz, BorderCol);
		BlitLinearTileToSheet(Tile2_Gray050, 256, 256, SheetBGRA, SheetW, SheetH, 2 * TileSz, RowIdx * TileSz, TileSz, BorderCol);
		BlitLinearTileToSheet(Tile3_Special, 256, 256, SheetBGRA, SheetW, SheetH, 3 * TileSz, RowIdx * TileSz, TileSz, BorderCol);

		TSharedRef<FJsonObject> FixRec = MakeShared<FJsonObject>();
		FixRec->SetStringField(TEXT("fixture_id"), FixtureId);
		FixRec->SetStringField(TEXT("material_family"), MatFamily);
		FixRec->SetBoolField(TEXT("shader_behavioral_passed"), bShaderOk);
		FixRec->SetBoolField(TEXT("world_matrix_passed"), bFixtureMatrixOk);
		FixRec->SetObjectField(TEXT("shader_probes"), ShaderRes.IsValid() ? ShaderRes.ToSharedRef() : MakeShared<FJsonObject>());
		FixRec->SetObjectField(TEXT("world_matrix"), MatrixChecks);
		FixtureTruths.Add(MakeShared<FJsonValueObject>(FixRec));
	}

	const bool bPngSaved = SaveBGRA8Png(OutSheetPngPath, SheetBGRA, SheetW, SheetH);
	if (!bPngSaved) bAllPassed = false;

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), bAllPassed);
	OutResult->SetStringField(TEXT("evidence_level"), bAllPassed ? TEXT("L4_LIVE_D3D12_RENDER_VERIFIED") : TEXT("L4_RENDER_TRUTH_FAILED"));
	OutResult->SetStringField(TEXT("rhi_name"), RHIName);
	OutResult->SetStringField(TEXT("adapter_name"), AdapterName);
	OutResult->SetStringField(TEXT("generated_at_utc"), FDateTime::UtcNow().ToIso8601());
	OutResult->SetStringField(TEXT("render_truth_sheet_path"), OutSheetPngPath);
	OutResult->SetBoolField(TEXT("sheet_saved"), bPngSaved);
	OutResult->SetNumberField(TEXT("sheet_width"), SheetW);
	OutResult->SetNumberField(TEXT("sheet_height"), SheetH);
	OutResult->SetArrayField(TEXT("fixtures"), FixtureTruths);

	FString JsonOut;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&JsonOut);
	FJsonSerializer::Serialize(OutResult.ToSharedRef(), Writer);
	Writer->Close();
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(OutReceiptJsonPath), true);
	FFileHelper::SaveStringToFile(JsonOut, *OutReceiptJsonPath);

	return bAllPassed;
}

bool FVFXForgeRenderVerifier::VerifyManifestRenderTruthJson(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = MakeRVError(TEXT("WRONG_THREAD"), TEXT("verify_manifest_render_truth must run on game thread."));
		return false;
	}
	FString ReceiptPath = TEXT("D:/03_TechArt/EmberGen_MCP/artifacts/golden_slice_v151/ue58_receipts/golden_ue58_l5_receipt.json");
	FString SheetOut = TEXT("D:/03_TechArt/EmberGen_MCP/artifacts/golden_slice_v151/ue58_receipts/UE58_D3D12_RenderTruth_Sheet.png");
	FString JsonOut = TEXT("D:/03_TechArt/EmberGen_MCP/artifacts/golden_slice_v151/ue58_receipts/d3d12_render_truth_receipt.json");
	if (Input.IsValid())
	{
		Input->TryGetStringField(TEXT("golden_receipt_path"), ReceiptPath);
		Input->TryGetStringField(TEXT("out_sheet_png_path"), SheetOut);
		Input->TryGetStringField(TEXT("out_receipt_json_path"), JsonOut);
	}
	return RunGoldenSliceD3D12RenderTruth(ReceiptPath, SheetOut, JsonOut, OutResult);
}

namespace
{
double ComputeSpatialGradientEnergy(const TArray<FLinearColor>& Pix, int32 W, int32 H)
{
	if (Pix.Num() < W * H || W < 4 || H < 4) return 0.0;
	double Sum = 0.0;
	int32 Count = 0;
	for (int32 Y = 1; Y < H - 1; ++Y)
	{
		for (int32 X = 1; X < W - 1; ++X)
		{
			const FLinearColor& C = Pix[Y * W + X];
			const FLinearColor& CX = Pix[Y * W + (X + 1)];
			const FLinearColor& CY = Pix[(Y + 1) * W + X];
			const double DX = (FMath::Abs(CX.R - C.R) + FMath::Abs(CX.G - C.G) + FMath::Abs(CX.B - C.B)) / 3.0;
			const double DY = (FMath::Abs(CY.R - C.R) + FMath::Abs(CY.G - C.G) + FMath::Abs(CY.B - C.B)) / 3.0;
			Sum += DX + DY;
			Count++;
		}
	}
	return Count > 0 ? Sum / static_cast<double>(Count) : 0.0;
}

double ComputeLumaStdDev(const TArray<FLinearColor>& Pix, int32 W, int32 H)
{
	if (Pix.Num() < W * H) return 0.0;
	double Mean = 0.0;
	for (const FLinearColor& C : Pix)
	{
		Mean += 0.2126 * C.R + 0.7152 * C.G + 0.0722 * C.B;
	}
	Mean /= static_cast<double>(FMath::Max(1, Pix.Num()));
	double Var = 0.0;
	for (const FLinearColor& C : Pix)
	{
		const double L = 0.2126 * C.R + 0.7152 * C.G + 0.0722 * C.B;
		const double D = L - Mean;
		Var += D * D;
	}
	return FMath::Sqrt(Var / static_cast<double>(FMath::Max(1, Pix.Num())));
}
} // namespace

bool FVFXForgeRenderVerifier::CaptureMaterialLinear2D(
	UMaterialInterface* Material,
	const TMap<FName, float>& Scalars,
	const TMap<FName, FLinearColor>& Vectors,
	int32 TileSize,
	TArray<FLinearColor>& OutPixels)
{
	FString RHIName, Adapter;
	if (!Material || !IsLiveHardwareRHIAvailable(RHIName, Adapter)) return false;
	ForceMaterialTexturesResident(Material);

	FPreviewScene::ConstructionValues CVs;
	CVs.bDefaultLighting = false;
	CVs.bCreatePhysicsScene = false;
	FPreviewScene Preview(CVs);
	UWorld* World = Preview.GetWorld();
	TStrongObjectPtr<UTextureRenderTarget2D> RT(UKismetRenderingLibrary::CreateRenderTarget2D(
		World, TileSize, TileSize, RTF_RGBA16f, FLinearColor::Black, false));
	TStrongObjectPtr<UMaterialInstanceDynamic> MID(UMaterialInstanceDynamic::Create(Material, World));
	if (!World || !RT.IsValid() || !MID.IsValid()) return false;

	for (const TPair<FName, float>& P : Scalars) MID->SetScalarParameterValue(P.Key, P.Value);
	for (const TPair<FName, FLinearColor>& P : Vectors) MID->SetVectorParameterValue(P.Key, P.Value);

	return RenderMIDToLinearPixels(World, RT.Get(), MID.Get(), OutPixels);
}

bool FVFXForgeRenderVerifier::SaveContactSheetFromLinearTiles(
	const FString& OutPngPath,
	const TArray<TArray<FLinearColor>>& RowMajorTiles,
	const TArray<bool>& RowPassedFlags,
	int32 Rows,
	int32 Cols,
	int32 TileSize)
{
	if (Rows <= 0 || Cols <= 0 || TileSize <= 0 || RowMajorTiles.Num() < Rows * Cols) return false;
	const int32 SheetW = Cols * TileSize;
	const int32 SheetH = Rows * TileSize;
	TArray<uint8> SheetBGRA;
	SheetBGRA.Init(18, SheetW * SheetH * 4);
	for (int32 i = 0; i < SheetW * SheetH; ++i) SheetBGRA[i * 4 + 3] = 255;

	for (int32 R = 0; R < Rows; ++R)
	{
		const bool bRowOk = RowPassedFlags.IsValidIndex(R) ? RowPassedFlags[R] : true;
		const FColor Border = bRowOk ? FColor(40, 210, 95) : FColor(235, 55, 55);
		for (int32 C = 0; C < Cols; ++C)
		{
			const TArray<FLinearColor>& Tile = RowMajorTiles[R * Cols + C];
			BlitLinearTileToSheet(Tile, TileSize, TileSize, SheetBGRA, SheetW, SheetH, C * TileSize, R * TileSize, TileSize, Border);
		}
	}
	return SaveBGRA8Png(OutPngPath, SheetBGRA, SheetW, SheetH);
}

bool FVFXForgeRenderVerifier::VerifyProceduralMaterialSemantics(
	UMaterialInterface* Material,
	const FVFXSemanticOracleOptions& Options,
	TSharedPtr<FJsonObject>& OutResult)
{
	FString RHIName, AdapterName;
	if (!IsLiveHardwareRHIAvailable(RHIName, AdapterName))
	{
		OutResult = MakeRVError(TEXT("RHI_REQUIRED_FOR_RENDER_TRUTH"), TEXT("Live hardware D3D12 RHI required."));
		return false;
	}
	if (!Material)
	{
		OutResult = MakeRVError(TEXT("INVALID_MATERIAL"), TEXT("Material pointer is null."));
		return false;
	}
	ForceMaterialTexturesResident(Material);

	FPreviewScene::ConstructionValues CVs;
	CVs.bDefaultLighting = false;
	CVs.bCreatePhysicsScene = false;
	FPreviewScene Preview(CVs);
	UWorld* World = Preview.GetWorld();
	constexpr int32 RTSize = 256;
	TStrongObjectPtr<UTextureRenderTarget2D> RT(UKismetRenderingLibrary::CreateRenderTarget2D(
		World, RTSize, RTSize, RTF_RGBA16f, FLinearColor::Black, false));
	TStrongObjectPtr<UMaterialInstanceDynamic> MID(UMaterialInstanceDynamic::Create(Material, World));
	if (!World || !RT.IsValid() || !MID.IsValid())
	{
		OutResult = MakeRVError(TEXT("RT_ALLOC_FAILED"), TEXT("Failed to allocate D3D12 RT/MID."));
		return false;
	}

	auto ResetBase = [&]()
	{
		MID->ClearParameterValues();
		for (const TPair<FName, float>& P : Options.BaseScalars) MID->SetScalarParameterValue(P.Key, P.Value);
		for (const TPair<FName, FLinearColor>& P : Options.BaseVectors) MID->SetVectorParameterValue(P.Key, P.Value);
	};

	TSharedRef<FJsonObject> Checks = MakeShared<FJsonObject>();
	bool bAllOk = true;
	FString FailCode, FailMsg;
	auto RecordFail = [&](const FString& Code, const FString& Msg)
	{
		if (bAllOk)
		{
			bAllOk = false;
			FailCode = Code;
			FailMsg = Msg;
		}
	};

	// 1. UVTiling spatial frequency doubling oracle
	if (Options.bCheckUVTilingFrequency)
	{
		ResetBase();
		MID->SetScalarParameterValue(TEXT("UVTiling"), 1.0f);
		TArray<FLinearColor> Pix1;
		RenderMIDToLinearPixels(World, RT.Get(), MID.Get(), Pix1);
		MID->SetScalarParameterValue(TEXT("UVTiling"), 2.0f);
		TArray<FLinearColor> Pix2;
		RenderMIDToLinearPixels(World, RT.Get(), MID.Get(), Pix2);

		const double Grad1 = ComputeSpatialGradientEnergy(Pix1, RTSize, RTSize);
		const double Grad2 = ComputeSpatialGradientEnergy(Pix2, RTSize, RTSize);
		const double FreqRatio = Grad2 / FMath::Max(Grad1, 1e-6);
		const bool bOk = (FreqRatio >= 1.35);

		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetNumberField(TEXT("grad_energy_tiling1"), Grad1);
		O->SetNumberField(TEXT("grad_energy_tiling2"), Grad2);
		O->SetNumberField(TEXT("frequency_ratio"), FreqRatio);
		O->SetBoolField(TEXT("passed"), bOk);
		Checks->SetObjectField(TEXT("uv_tiling_frequency"), O);
		if (!bOk) RecordFail(TEXT("PARAMETER_RESPONSE_WRONG_DIRECTION"),
			FString::Printf(TEXT("UVTiling 1->2 spatial gradient ratio %.3f < 1.35 (expected frequency increase)."), FreqRatio));
	}

	// 2. ChannelWeights quadrant isolation oracle (expects 4-quadrant pure R/G/B/A probe texture)
	if (Options.bCheckChannelWeightsIsolation)
	{
		const FLinearColor Weights[4] = {
			FLinearColor(1, 0, 0, 0),
			FLinearColor(0, 1, 0, 0),
			FLinearColor(0, 0, 1, 0),
			FLinearColor(0, 0, 0, 1),
		};
		double WorstInQuadShare = 1.0;
		double WorstOutLeak = 0.0;
		bool bAllChOk = true;

		for (int32 K = 0; K < 4; ++K)
		{
			ResetBase();
			MID->SetScalarParameterValue(TEXT("UVTiling"), 1.0f);
			MID->SetScalarParameterValue(TEXT("FlowDistortionStrength"), 0.0f);
			MID->SetVectorParameterValue(TEXT("ChannelWeights"), Weights[K]);
			TArray<FLinearColor> Pix;
			RenderMIDToLinearPixels(World, RT.Get(), MID.Get(), Pix);

			double QuadEnergy[4] = { 0, 0, 0, 0 };
			for (int32 Y = 8; Y < RTSize - 8; ++Y)
			{
				if (FMath::Abs(Y - RTSize / 2) < 8) continue;
				for (int32 X = 8; X < RTSize - 8; ++X)
				{
					if (FMath::Abs(X - RTSize / 2) < 8) continue;
					const int32 Q = (Y >= RTSize / 2 ? 2 : 0) + (X >= RTSize / 2 ? 1 : 0);
					const FLinearColor& C = Pix[Y * RTSize + X];
					QuadEnergy[Q] += (C.R + C.G + C.B) / 3.0;
				}
			}
			const double TotalE = QuadEnergy[0] + QuadEnergy[1] + QuadEnergy[2] + QuadEnergy[3];
			const double TargetShare = TotalE > 1e-6 ? (QuadEnergy[K] / TotalE) : 0.0;
			const double NonTargetShare = 1.0 - TargetShare;
			WorstInQuadShare = FMath::Min(WorstInQuadShare, TargetShare);
			WorstOutLeak = FMath::Max(WorstOutLeak, NonTargetShare);
			if (TargetShare < 0.95 || NonTargetShare > 0.02)
			{
				bAllChOk = false;
			}
		}

		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetNumberField(TEXT("min_target_quadrant_share"), WorstInQuadShare);
		O->SetNumberField(TEXT("max_non_target_leakage"), WorstOutLeak);
		O->SetBoolField(TEXT("passed"), bAllChOk);
		Checks->SetObjectField(TEXT("channel_weights_isolation"), O);
		if (!bAllChOk) RecordFail(TEXT("PARAMETER_UNEXPECTED_CROSS_COUPLING"),
			FString::Printf(TEXT("ChannelWeights isolation failed: min_share=%.4f [<0.95], max_leak=%.4f [>0.02]."), WorstInQuadShare, WorstOutLeak));
	}

	// 3. NormalStrength directional highlight contrast oracle (0.0 -> 1.0 -> 2.0 under oblique +X light)
	if (Options.bCheckNormalStrengthDirectional)
	{
		ResetBase();
		MID->SetVectorParameterValue(TEXT("SheenLightDir"), FLinearColor(0.7f, 0.0f, 0.7f, 0.0f));
		MID->SetVectorParameterValue(TEXT("ChannelWeights"), FLinearColor(1.0f, 0.0f, 0.0f, 0.0f));
		MID->SetScalarParameterValue(TEXT("FlowDistortionStrength"), 0.0f);

		TArray<FLinearColor> P0, P1, P2;
		MID->SetScalarParameterValue(TEXT("NormalStrength"), 0.0f);
		RenderMIDToLinearPixels(World, RT.Get(), MID.Get(), P0);
		MID->SetScalarParameterValue(TEXT("NormalStrength"), 1.0f);
		RenderMIDToLinearPixels(World, RT.Get(), MID.Get(), P1);
		MID->SetScalarParameterValue(TEXT("NormalStrength"), 2.0f);
		RenderMIDToLinearPixels(World, RT.Get(), MID.Get(), P2);

		double Max01 = 0.0, Max12 = 0.0;
		const double MAE01 = ComputeLinearMAE(P0, P1, Max01);
		const double MAE12 = ComputeLinearMAE(P1, P2, Max12);
		const double Std0 = ComputeLumaStdDev(P0, RTSize, RTSize);
		const double Std1 = ComputeLumaStdDev(P1, RTSize, RTSize);
		const double Std2 = ComputeLumaStdDev(P2, RTSize, RTSize);

		bool bDirOk = (MAE01 > 0.002 && MAE12 > 0.002 && Std1 > Std0 + 0.0005 && Std2 > Std1 + 0.0005);
		double LeftMean = 0.0, RightMean = 0.0;
		if (Options.bCheckPositiveXSlopeBrighter)
		{
			// Synthetic slope probe: left half has +X normal slope (faces +X light -> brighter!), right half has -X normal slope
			int32 LC = 0, RC = 0;
			for (int32 Y = 8; Y < RTSize - 8; ++Y)
			{
				for (int32 X = 8; X < RTSize - 8; ++X)
				{
					const FLinearColor& C = P2[Y * RTSize + X];
					const double L = 0.2126 * C.R + 0.7152 * C.G + 0.0722 * C.B;
					if (X < RTSize / 2 - 8) { LeftMean += L; LC++; }
					else if (X > RTSize / 2 + 8) { RightMean += L; RC++; }
				}
			}
			LeftMean /= static_cast<double>(FMath::Max(1, LC));
			RightMean /= static_cast<double>(FMath::Max(1, RC));
			if (!(LeftMean > RightMean + 0.02)) bDirOk = false;
		}

		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetNumberField(TEXT("mae_0_to_1"), MAE01);
		O->SetNumberField(TEXT("mae_1_to_2"), MAE12);
		O->SetNumberField(TEXT("luma_std_0"), Std0);
		O->SetNumberField(TEXT("luma_std_1"), Std1);
		O->SetNumberField(TEXT("luma_std_2"), Std2);
		if (Options.bCheckPositiveXSlopeBrighter)
		{
			O->SetNumberField(TEXT("pos_x_slope_mean"), LeftMean);
			O->SetNumberField(TEXT("neg_x_slope_mean"), RightMean);
		}
		O->SetBoolField(TEXT("passed"), bDirOk);
		Checks->SetObjectField(TEXT("normal_strength_directional"), O);
		if (!bDirOk) RecordFail(TEXT("PARAMETER_RESPONSE_WRONG_DIRECTION"),
			FString::Printf(TEXT("NormalStrength directional contrast failed (std 0->1->2: %.5f -> %.5f -> %.5f, posX=%.4f vs negX=%.4f)."),
				Std0, Std1, Std2, LeftMean, RightMean));
	}

	// 4. FlowDistortionStrength spatial advection oracle (advects features rather than scaling brightness)
	if (Options.bCheckFlowDistortionShift)
	{
		ResetBase();
		MID->SetScalarParameterValue(TEXT("UseTestTimeOverride"), 1.0f);
		MID->SetScalarParameterValue(TEXT("TestTimeSeconds"), 0.25f);
		MID->SetScalarParameterValue(TEXT("FlowSpeed"), Options.FlowSpeed);

		MID->SetScalarParameterValue(TEXT("FlowDistortionStrength"), 0.0f);
		TArray<FLinearColor> F0;
		RenderMIDToLinearPixels(World, RT.Get(), MID.Get(), F0);

		MID->SetScalarParameterValue(TEXT("FlowDistortionStrength"), Options.FlowDistortionProbe);
		TArray<FLinearColor> F1;
		RenderMIDToLinearPixels(World, RT.Get(), MID.Get(), F1);

		double MaxDiff = 0.0;
		const double MAE = ComputeLinearMAE(F0, F1, MaxDiff);
		const FLinearImageStats S0 = ComputeImageStats(F0, RTSize, RTSize);
		const FLinearImageStats S1 = ComputeImageStats(F1, RTSize, RTSize);
		const double MeanRelDrift = FMath::Abs(S1.MeanRGB / FMath::Max(S0.MeanRGB, 1e-5) - 1.0);
		const bool bOk = (MAE > 0.004 && MeanRelDrift < 0.25);

		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetNumberField(TEXT("mae"), MAE);
		O->SetNumberField(TEXT("max_abs_diff"), MaxDiff);
		O->SetNumberField(TEXT("mean_brightness_rel_drift"), MeanRelDrift);
		O->SetBoolField(TEXT("passed"), bOk);
		Checks->SetObjectField(TEXT("flow_distortion_advection"), O);
		if (!bOk) RecordFail(TEXT("PARAMETER_RESPONSE_WRONG_DIRECTION"),
			FString::Printf(TEXT("FlowDistortionStrength spatial advection failed (MAE=%.5f, mean_drift=%.4f)."), MAE, MeanRelDrift));
	}

	// 5. Two-Phase Temporal Continuity Oracle (catches TEMPORAL_PHASE_RESET_POP at t=0.49->0.51 & t=0.99->1.01!)
	if (Options.bCheckTwoPhaseTemporalContinuity)
	{
		ResetBase();
		MID->SetScalarParameterValue(TEXT("UseTestTimeOverride"), 1.0f);
		MID->SetScalarParameterValue(TEXT("FlowSpeed"), 1.0f);
		MID->SetScalarParameterValue(TEXT("FlowDistortionStrength"), Options.FlowDistortionProbe);

		auto CaptureAtT = [&](float T, TArray<FLinearColor>& Out)
		{
			MID->SetScalarParameterValue(TEXT("TestTimeSeconds"), T);
			RenderMIDToLinearPixels(World, RT.Get(), MID.Get(), Out);
		};

		TArray<FLinearColor> T20, T22, T49, T51, T99, T101;
		CaptureAtT(0.20f, T20);
		CaptureAtT(0.22f, T22);
		CaptureAtT(0.49f, T49);
		CaptureAtT(0.51f, T51);
		CaptureAtT(0.99f, T99);
		CaptureAtT(1.01f, T101);

		double MaxInt = 0.0, MaxHalf = 0.0, MaxWrap = 0.0;
		const double InteriorStepMAE = ComputeLinearMAE(T20, T22, MaxInt);
		const double HalfBoundaryMAE = ComputeLinearMAE(T49, T51, MaxHalf);
		const double FullWrapBoundaryMAE = ComputeLinearMAE(T99, T101, MaxWrap);
		const double WorstBoundaryMAE = FMath::Max(HalfBoundaryMAE, FullWrapBoundaryMAE);
		const double BoundaryToInteriorRatio = WorstBoundaryMAE / FMath::Max(InteriorStepMAE, 1e-5);

		const bool bOk = (WorstBoundaryMAE <= FMath::Max(InteriorStepMAE * 2.5, 0.005));

		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetNumberField(TEXT("interior_step_mae_020_022"), InteriorStepMAE);
		O->SetNumberField(TEXT("half_cycle_mae_049_051"), HalfBoundaryMAE);
		O->SetNumberField(TEXT("full_wrap_mae_099_101"), FullWrapBoundaryMAE);
		O->SetNumberField(TEXT("boundary_to_interior_ratio"), BoundaryToInteriorRatio);
		O->SetBoolField(TEXT("passed"), bOk);
		Checks->SetObjectField(TEXT("two_phase_temporal_continuity"), O);
		if (!bOk) RecordFail(TEXT("TEMPORAL_PHASE_RESET_POP"),
			FString::Printf(TEXT("Phase reset pop detected: boundary MAE=%.5f vs interior step MAE=%.5f (ratio=%.2fx)."),
				WorstBoundaryMAE, InteriorStepMAE, BoundaryToInteriorRatio));
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), bAllOk);
	if (!bAllOk)
	{
		OutResult->SetStringField(TEXT("error_code"), FailCode);
		OutResult->SetStringField(TEXT("error_message"), FailMsg);
	}
	OutResult->SetStringField(TEXT("rhi_name"), RHIName);
	OutResult->SetStringField(TEXT("adapter_name"), AdapterName);
	OutResult->SetStringField(TEXT("material_path"), Material->GetPathName());
	OutResult->SetObjectField(TEXT("semantic_checks"), Checks);
	return bAllOk;
}
