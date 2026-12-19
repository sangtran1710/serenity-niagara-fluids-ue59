#include "VFXForgeVisualProbeOperations.h"

#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/App.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Misc/SecureHash.h"
#include "Modules/ModuleManager.h"
#include "RenderingThread.h"
#include "VFXForgeLiveMaterialSessionStore.h"

#include "CanvasTypes.h"
#include "RHIUtilities.h"
#include "SceneView.h"
#include "ThumbnailHelpers.h"
#include "ThumbnailRendering/SceneThumbnailInfoWithPrimitive.h"
#include "ThumbnailRendering/ThumbnailRenderer.h"

namespace
{
constexpr int32 VPDefaultDimension = 512;
constexpr int32 VPMinDimension = 128;
constexpr int32 VPMaxDimension = 1024;

// ---------------------------------------------------------------------------
// Error helpers
// ---------------------------------------------------------------------------

TSharedRef<FJsonObject> MakeVPError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> R = MakeShared<FJsonObject>();
	R->SetBoolField(TEXT("success"), false);
	R->SetStringField(TEXT("error_code"), Code);
	R->SetStringField(TEXT("error_message"), Message);
	return R;
}

bool EnsureVPGameThread(TSharedPtr<FJsonObject>& OutResult)
{
	if (IsInGameThread()) return true;
	OutResult = MakeVPError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Visual probe UObject access must run on the Unreal game thread."));
	return false;
}

bool HasOnlyVPFields(const TSharedPtr<FJsonObject>& Obj, const TSet<FString>& Allowed, TSharedPtr<FJsonObject>& OutResult)
{
	if (!Obj.IsValid())
	{
		OutResult = MakeVPError(TEXT("VISUAL_PROBE_INVALID_ARGUMENT"), TEXT("arguments must be an object."));
		return false;
	}
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Obj->Values)
	{
		if (!Allowed.Contains(Pair.Key))
		{
			OutResult = MakeVPError(TEXT("VISUAL_PROBE_INVALID_ARGUMENT"), FString::Printf(TEXT("Unknown argument field: %s."), *Pair.Key));
			return false;
		}
	}
	return true;
}

bool ReadVPRequiredString(const TSharedPtr<FJsonObject>& Obj, const FString& Field, FString& Out, TSharedPtr<FJsonObject>& OutResult)
{
	if (!Obj.IsValid() || !Obj->TryGetStringField(Field, Out) || Out.IsEmpty())
	{
		OutResult = MakeVPError(TEXT("VISUAL_PROBE_INVALID_ARGUMENT"), FString::Printf(TEXT("%s must be a non-empty string."), *Field));
		return false;
	}
	return true;
}

bool ReadVPOptionalInt(const TSharedPtr<FJsonObject>& Obj, const FString& Field, int32 Default, int32 Min, int32 Max, int32& Out, TSharedPtr<FJsonObject>& OutResult)
{
	Out = Default;
	if (!Obj.IsValid() || !Obj->HasField(Field)) return true;
	double Raw = 0.0;
	if (!Obj->TryGetNumberField(Field, Raw) || !FMath::IsFinite(static_cast<float>(Raw)) || FMath::FloorToDouble(Raw) != Raw || Raw < static_cast<double>(Min) || Raw > static_cast<double>(Max))
	{
		OutResult = MakeVPError(TEXT("VISUAL_PROBE_INVALID_ARGUMENT"), FString::Printf(TEXT("%s must be a whole-number integer in [%d, %d]."), *Field, Min, Max));
		return false;
	}
	Out = static_cast<int32>(Raw);
	return true;
}

// ---------------------------------------------------------------------------
// Validation
// ---------------------------------------------------------------------------

bool ValidateVPFilenameStem(const FString& Stem)
{
	if (Stem.IsEmpty() || Stem.Len() > 64) return false;
	for (TCHAR C : Stem)
	{
		const bool bAsciiAlphaNumeric =
			(C >= TEXT('A') && C <= TEXT('Z'))
			|| (C >= TEXT('a') && C <= TEXT('z'))
			|| (C >= TEXT('0') && C <= TEXT('9'));
		if (!(bAsciiAlphaNumeric || C == TEXT('-') || C == TEXT('_')))
		{
			return false;
		}
	}
	return true;
}

bool ValidateVPSession(FVFXForgeLiveMaterialSessionStore& Store, const FString& SessionId, FVFXForgeLiveMaterialSession*& OutSession, TSharedPtr<FJsonObject>& OutResult)
{
	OutSession = Store.Find(SessionId);
	if (!OutSession)
	{
		OutResult = MakeVPError(TEXT("VISUAL_PROBE_SESSION_NOT_FOUND"), TEXT("live_session_id is unknown or already closed."));
		return false;
	}

	UWorld* CurrentWorld = nullptr;
	if (GEditor)
	{
		if (OutSession->WorldContext == TEXT("editor")) CurrentWorld = GEditor->GetEditorWorldContext().World();
		else if (OutSession->WorldContext == TEXT("pie")) CurrentWorld = GEditor->PlayWorld;
	}

	AActor* Actor = OutSession->Actor.Get();
	UWorld* World = OutSession->World.Get();
	UPrimitiveComponent* Component = OutSession->Component.Get();
	UMaterialInstanceDynamic* Dynamic = OutSession->DynamicMaterial.Get();
	UMaterialInterface* Original = OutSession->OriginalMaterial.Get();

	const bool bStale =
		!Actor || !World || !Component || !Dynamic || !Original
		|| CurrentWorld != World
		|| Actor->GetWorld() != World
		|| Component->GetWorld() != World
		|| OutSession->MaterialSlotIndex < 0
		|| OutSession->MaterialSlotIndex >= Component->GetNumMaterials()
		|| Component->GetMaterial(OutSession->MaterialSlotIndex) != Dynamic;

	if (bStale)
	{
		FVFXForgeLiveMaterialSession Removed;
		Store.Remove(SessionId, Removed);
		OutResult = MakeVPError(TEXT("VISUAL_PROBE_STALE_SESSION"), TEXT("The live session target is stale; the session was cleaned up."));
		return false;
	}
	return true;
}

class FVFXForgeThumbnailAccess : public UThumbnailRenderer
{
public:
	static FGameTime GetThumbnailTime() { return GetTime(); }
	static void RenderThumbnailViewFamily(FCanvas* Canvas, FSceneViewFamily* ViewFamily, FSceneView* View)
	{
		RenderViewFamily(Canvas, ViewFamily, View);
	}
};

struct FRenderProbeResult
{
	FString FinalPath;
	TArray64<uint8> CompressedBytes;
	TArray<FColor> Pixels;
	int32 TargetSize = 0;
	FString ImageHash;
	double MeanLuminance = 0.0;
	double NonBlackPixelRatio = 0.0;
	double RenderLatencyMs = 0.0;
};

bool RenderStaticMeshThumbnailProbe(
	UStaticMesh* StaticMesh,
	const TArray<UMaterialInterface*>& OverrideMaterials,
	int32 ImageSize,
	const FString& FilenameStem,
	double StartTime,
	FRenderProbeResult& OutProbeResult,
	TSharedPtr<FJsonObject>& OutResult,
	TOptional<double> SampleTimeSeconds = {})
{
	if (!GEditor)
	{
		OutResult = MakeVPError(TEXT("VISUAL_PROBE_RENDER_FAILED"), TEXT("Editor context is unavailable for static mesh preview rendering."));
		return false;
	}

	const uint32 TargetSize = static_cast<uint32>(ImageSize);
	UTextureRenderTarget2D* RenderTargetTexture = GEditor->GetScratchRenderTarget(TargetSize);
	if (!RenderTargetTexture)
	{
		OutResult = MakeVPError(TEXT("VISUAL_PROBE_RENDER_FAILED"), TEXT("Failed to allocate scratch render target."));
		return false;
	}

	FTextureRenderTargetResource* RenderTargetResource = RenderTargetTexture->GameThread_GetRenderTargetResource();
	if (!RenderTargetResource)
	{
		OutResult = MakeVPError(TEXT("VISUAL_PROBE_RENDER_FAILED"), TEXT("Scratch render target has no render target resource."));
		return false;
	}

	FStaticMeshThumbnailScene ThumbnailScene;
	ThumbnailScene.SetStaticMesh(StaticMesh);
	ThumbnailScene.SetOverrideMaterials(OverrideMaterials);

	UWorld* PreviewWorld = GEditor->GetEditorWorldContext().World();
	const ERHIFeatureLevel::Type FeatureLevel = PreviewWorld ? PreviewWorld->GetFeatureLevel() : ERHIFeatureLevel::SM5;
	const FGameTime RenderTime = SampleTimeSeconds.IsSet()
		? FGameTime::CreateUndilated(SampleTimeSeconds.GetValue(), 0.0f)
		: FVFXForgeThumbnailAccess::GetThumbnailTime();
	FCanvas Canvas(RenderTargetResource, nullptr, RenderTime, FeatureLevel);
	Canvas.Clear(FLinearColor(0.20f, 0.22f, 0.25f, 1.0f));

	FSceneViewFamilyContext ViewFamily(
		FSceneViewFamily::ConstructionValues(RenderTargetResource, ThumbnailScene.GetScene(), FEngineShowFlags(ESFIM_Game))
		.SetTime(RenderTime)
		.SetAdditionalViewFamily(false));

	ViewFamily.EngineShowFlags.DisableAdvancedFeatures();
	ViewFamily.EngineShowFlags.SetSeparateTranslucency(true);
	ViewFamily.EngineShowFlags.MotionBlur = 0;
	ViewFamily.EngineShowFlags.AntiAliasing = 0;

	FVFXForgeThumbnailAccess::RenderThumbnailViewFamily(
		&Canvas,
		&ViewFamily,
		ThumbnailScene.CreateView(&ViewFamily, 0, 0, TargetSize, TargetSize));

	ThumbnailScene.SetOverrideMaterials(TArray<UMaterialInterface*>());
	ThumbnailScene.SetStaticMesh(nullptr);

	Canvas.Flush_GameThread();

	ENQUEUE_RENDER_COMMAND(UpdateProbePreviewRTCommand)(
		[RenderTargetResource](FRHICommandListImmediate& RHICmdList)
		{
			TransitionAndCopyTexture(RHICmdList, RenderTargetResource->GetRenderTargetTexture(), RenderTargetResource->TextureRHI, {});
		});

	FlushRenderingCommands();

	TArray<FColor> Pixels;
	Pixels.SetNum(TargetSize * TargetSize);
	if (!RenderTargetResource->ReadPixelsPtr(Pixels.GetData(), FReadSurfaceDataFlags(), FIntRect(0, 0, TargetSize, TargetSize)))
	{
		OutResult = MakeVPError(TEXT("VISUAL_PROBE_RENDER_FAILED"), TEXT("Failed to read static mesh preview pixels."));
		return false;
	}

	int64 SumLuminance = 0;
	int64 NonBlackCount = 0;
	for (const FColor& Pixel : Pixels)
	{
		int32 Lum = (Pixel.R * 299 + Pixel.G * 587 + Pixel.B * 114) / 1000;
		SumLuminance += Lum;
		if (Pixel.R > 0 || Pixel.G > 0 || Pixel.B > 0)
		{
			NonBlackCount++;
		}
	}
	double MeanLuminance = static_cast<double>(SumLuminance) / (static_cast<double>(Pixels.Num()) * 255.0);
	double NonBlackPixelRatio = static_cast<double>(NonBlackCount) / Pixels.Num();

	IImageWrapperModule& WrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	TSharedPtr<IImageWrapper> Wrapper = WrapperModule.CreateImageWrapper(EImageFormat::PNG);

	TArray64<uint8> Compressed;
	if (Wrapper.IsValid() && Wrapper->SetRaw(Pixels.GetData(), Pixels.Num() * sizeof(FColor), TargetSize, TargetSize, ERGBFormat::BGRA, 8))
	{
		Compressed = Wrapper->GetCompressed(100);
	}

	if (Compressed.Num() == 0)
	{
		OutResult = MakeVPError(TEXT("VISUAL_PROBE_ENCODE_FAILED"), TEXT("Failed to compress PNG image."));
		return false;
	}

	const FString ProbesDir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("VFXForge/MaterialProbes"));
	IFileManager::Get().MakeDirectory(*ProbesDir, true);

	FString FinalPath = FPaths::Combine(ProbesDir, FString::Printf(TEXT("%s_%s.png"), *FilenameStem, *FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S"))));
	int32 Suffix = 1;
	while (IFileManager::Get().FileExists(*FinalPath))
	{
		FinalPath = FPaths::Combine(ProbesDir, FString::Printf(TEXT("%s_%s_%03d.png"), *FilenameStem, *FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S")), Suffix++));
	}

	const FString TempPath = FinalPath + TEXT(".tmp");
	if (!FFileHelper::SaveArrayToFile(Compressed, *TempPath))
	{
		OutResult = MakeVPError(TEXT("VISUAL_PROBE_SAVE_FAILED"), TEXT("Failed to write temporary PNG file."));
		return false;
	}

	if (!IFileManager::Get().Move(*FinalPath, *TempPath, true))
	{
		IFileManager::Get().Delete(*TempPath);
		OutResult = MakeVPError(TEXT("VISUAL_PROBE_SAVE_FAILED"), TEXT("Failed to rename temporary PNG file."));
		return false;
	}

	FMD5 Md5Gen;
	Md5Gen.Update(Compressed.GetData(), Compressed.Num());
	uint8 Digest[16];
	Md5Gen.Final(Digest);
	FString HashStr;
	for (int32 i = 0; i < 16; i++) HashStr += FString::Printf(TEXT("%02x"), Digest[i]);

	const double RenderLatency = (FPlatformTime::Seconds() - StartTime) * 1000.0;

	OutProbeResult.FinalPath = FinalPath;
	OutProbeResult.CompressedBytes = MoveTemp(Compressed);
	OutProbeResult.Pixels = MoveTemp(Pixels);
	OutProbeResult.TargetSize = static_cast<int32>(TargetSize);
	OutProbeResult.ImageHash = HashStr;
	OutProbeResult.MeanLuminance = MeanLuminance;
	OutProbeResult.NonBlackPixelRatio = NonBlackPixelRatio;
	OutProbeResult.RenderLatencyMs = RenderLatency;

	return true;
}

} // namespace

bool FVFXForgeVisualProbeOperations::CompareOwnedMaterialPreviews(UMaterialInterface& Before,
    UMaterialInterface& After, TSharedPtr<FJsonObject>& OutResult)
{
    if (!IsInGameThread() || !FApp::CanEverRender() || GUsingNullRHI || !GEditor)
    { OutResult = MakeVPError(TEXT("EXTRACTION_RENDER_UNAVAILABLE"), TEXT("Owned comparison requires the editor game thread and rendering context.")); return false; }
    if (Before.GetOutermost() != GetTransientPackage() || After.GetOutermost() != GetTransientPackage()
        || Before.GetMaterial()->MaterialDomain != MD_Surface || After.GetMaterial()->MaterialDomain != MD_Surface)
    { OutResult = MakeVPError(TEXT("EXTRACTION_RENDER_UNSUPPORTED"), TEXT("This comparison supports only owned transient surface-domain materials.")); return false; }
    UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    if (!Mesh) { OutResult = MakeVPError(TEXT("EXTRACTION_RENDER_MESH_MISSING"), TEXT("Native sphere preview mesh unavailable.")); return false; }
    const bool MeshDirty = Mesh->GetOutermost()->IsDirty();
    const FString Stem = TEXT("extraction_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
    FRenderProbeResult A, B;
    TArray<UMaterialInterface*> MaterialsA, MaterialsB;
    MaterialsA.Init(&Before, FMath::Max(1, Mesh->GetStaticMaterials().Num()));
    MaterialsB.Init(&After, FMath::Max(1, Mesh->GetStaticMaterials().Num()));
    if (!RenderStaticMeshThumbnailProbe(Mesh, MaterialsA, 256, Stem + TEXT("_before"), FPlatformTime::Seconds(), A, OutResult)
        || !RenderStaticMeshThumbnailProbe(Mesh, MaterialsB, 256, Stem + TEXT("_after"), FPlatformTime::Seconds(), B, OutResult)) return false;
    if (Mesh->GetOutermost()->IsDirty() != MeshDirty || A.Pixels.Num() != 256*256 || A.Pixels.Num() != B.Pixels.Num())
    { OutResult = MakeVPError(TEXT("EXTRACTION_RENDER_PRESERVATION_FAILED"), TEXT("Mesh state or pixel dimensions changed unexpectedly.")); return false; }
    int32 MaxDelta = 0, Changed = 0; double TotalDelta = 0;
    for (int32 I = 0; I < A.Pixels.Num(); ++I)
    {
        const FColor X = A.Pixels[I], Y = B.Pixels[I];
        const int32 DR = FMath::Abs(int32(X.R)-Y.R), DG = FMath::Abs(int32(X.G)-Y.G), DB = FMath::Abs(int32(X.B)-Y.B);
        const int32 D = FMath::Max3(DR,DG,DB);
        MaxDelta = FMath::Max(MaxDelta,D); Changed += D > 1 ? 1 : 0; TotalDelta += DR+DG+DB;
    }
    OutResult = MakeShared<FJsonObject>();
    OutResult->SetBoolField(TEXT("success"), true);
    OutResult->SetBoolField(TEXT("equivalent"), MaxDelta <= 1);
    OutResult->SetStringField(TEXT("before_path"), FPaths::ConvertRelativePathToFull(A.FinalPath));
    OutResult->SetStringField(TEXT("after_path"), FPaths::ConvertRelativePathToFull(B.FinalPath));
    OutResult->SetStringField(TEXT("before_image_md5"), A.ImageHash); OutResult->SetStringField(TEXT("after_image_md5"), B.ImageHash);
    OutResult->SetNumberField(TEXT("max_rgb_byte_delta"), MaxDelta);
    OutResult->SetNumberField(TEXT("pixels_over_one_byte_delta"), Changed);
    OutResult->SetNumberField(TEXT("mean_rgb_byte_delta"), TotalDelta/(A.Pixels.Num()*3.0));
    OutResult->SetNumberField(TEXT("width"),256); OutResult->SetNumberField(TEXT("height"),256);
    OutResult->SetStringField(TEXT("scope"), TEXT("Native static sphere offscreen comparison, antialiasing/motion blur disabled; at most1 RGB byte delta per channel. Not every camera/platform/instance or art certification."));
    OutResult->SetBoolField(TEXT("saved_assets"), false);
    return true;
}

// ---------------------------------------------------------------------------
// ProbeLiveMaterialSession
// ---------------------------------------------------------------------------

bool FVFXForgeVisualProbeOperations::ProbeLiveMaterialSession(
	FVFXForgeLiveMaterialSessionStore& SessionStore,
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	const double StartTime = FPlatformTime::Seconds();

	static const TSet<FString> AllowedFields
	{
		TEXT("live_session_id"),
		TEXT("image_size"),
		TEXT("filename_stem"),
	};

	if (!EnsureVPGameThread(OutResult) || !HasOnlyVPFields(Input, AllowedFields, OutResult))
		return false;

	FString SessionId;
	if (!ReadVPRequiredString(Input, TEXT("live_session_id"), SessionId, OutResult)) return false;

	int32 ImageSize = VPDefaultDimension;
	if (!ReadVPOptionalInt(Input, TEXT("image_size"), VPDefaultDimension, VPMinDimension, VPMaxDimension, ImageSize, OutResult)) return false;

	FString FilenameStem;
	if (Input->HasField(TEXT("filename_stem")))
	{
		if (!Input->TryGetStringField(TEXT("filename_stem"), FilenameStem) || !ValidateVPFilenameStem(FilenameStem))
		{
			OutResult = MakeVPError(TEXT("VISUAL_PROBE_INVALID_ARGUMENT"), TEXT("filename_stem must be 1-64 chars of [A-Za-z0-9_-]."));
			return false;
		}
	}
	else
	{
		FilenameStem = TEXT("probe_") + FGuid::NewGuid().ToString(EGuidFormats::Short);
	}

	FVFXForgeLiveMaterialSession* Session = nullptr;
	if (!ValidateVPSession(SessionStore, SessionId, Session, OutResult)) return false;

	UStaticMeshComponent* StaticMeshComponent = Cast<UStaticMeshComponent>(Session->Component.Get());
	if (!StaticMeshComponent || !StaticMeshComponent->GetStaticMesh())
	{
		OutResult = MakeVPError(TEXT("VISUAL_PROBE_UNSUPPORTED_COMPONENT"), TEXT("Component is not a UStaticMeshComponent or has no valid UStaticMesh."));
		return false;
	}
	
	UStaticMesh* StaticMesh = StaticMeshComponent->GetStaticMesh();
	UMaterialInstanceDynamic* DynamicMaterial = Session->DynamicMaterial.Get();
	
	UPackage* TargetPackage = StaticMeshComponent->GetOutermost();
	const bool bPackageDirtyBefore = TargetPackage->IsDirty();

	TArray<UMaterialInterface*> OverrideMaterials;
	OverrideMaterials.SetNum(StaticMeshComponent->GetNumMaterials());
	for (int32 i = 0; i < OverrideMaterials.Num(); ++i)
	{
		if (i == Session->MaterialSlotIndex)
		{
			OverrideMaterials[i] = DynamicMaterial;
		}
		else
		{
			OverrideMaterials[i] = StaticMeshComponent->GetMaterial(i);
		}
	}

	FRenderProbeResult RenderResult;
	if (!RenderStaticMeshThumbnailProbe(StaticMesh, OverrideMaterials, ImageSize, FilenameStem, StartTime, RenderResult, OutResult))
	{
		return false;
	}

	const bool bPackageDirtyAfter = TargetPackage->IsDirty();

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("live_session_id"), SessionId);
	OutResult->SetStringField(TEXT("capture_mode"), TEXT("offscreen_static_mesh_probe"));
	OutResult->SetStringField(TEXT("artifact_path"), FPaths::ConvertRelativePathToFull(RenderResult.FinalPath));
	OutResult->SetNumberField(TEXT("width"), ImageSize);
	OutResult->SetNumberField(TEXT("height"), ImageSize);
	OutResult->SetNumberField(TEXT("file_size_bytes"), RenderResult.CompressedBytes.Num());
	OutResult->SetStringField(TEXT("hash_algorithm"), TEXT("md5"));
	OutResult->SetStringField(TEXT("image_hash"), RenderResult.ImageHash);
	OutResult->SetNumberField(TEXT("mean_luminance"), RenderResult.MeanLuminance);
	OutResult->SetNumberField(TEXT("non_black_pixel_ratio"), RenderResult.NonBlackPixelRatio);
	OutResult->SetNumberField(TEXT("render_latency_ms"), RenderResult.RenderLatencyMs);
	OutResult->SetBoolField(TEXT("package_dirty_before"), bPackageDirtyBefore);
	OutResult->SetBoolField(TEXT("package_dirty_after"), bPackageDirtyAfter);
	OutResult->SetStringField(TEXT("visual_verification_scope"), TEXT("offscreen material preview; not final in-level appearance"));

	return true;
}

// ---------------------------------------------------------------------------
// ProbeMaterialAsset
// ---------------------------------------------------------------------------

bool FVFXForgeVisualProbeOperations::ProbeMaterialAsset(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	const double StartTime = FPlatformTime::Seconds();

	static const TSet<FString> AllowedFields
	{
		TEXT("analysis_id"),
		TEXT("asset_path"),
		TEXT("preview_mesh"),
		TEXT("image_size"),
		TEXT("filename_stem"),
		TEXT("sample_time_seconds"),
	};

	if (!EnsureVPGameThread(OutResult) || !HasOnlyVPFields(Input, AllowedFields, OutResult))
		return false;

	if (!FApp::CanEverRender() || GUsingNullRHI)
	{
		OutResult = MakeVPError(TEXT("VISUAL_PROBE_RENDER_CONTEXT_UNAVAILABLE"), TEXT("Offscreen material asset probe requires an active rendering context (cannot run under NullRHI)."));
		return false;
	}

	TOptional<double> SampleTimeSeconds;
	if (Input->HasField(TEXT("sample_time_seconds")))
	{
		double Seconds = 0.0;
		if (!Input->TryGetNumberField(TEXT("sample_time_seconds"), Seconds)
			|| !FMath::IsFinite(Seconds) || Seconds < 0.0 || Seconds > 3600.0)
		{
			OutResult = MakeVPError(TEXT("INVALID_ARGUMENT"), TEXT("sample_time_seconds must be a finite number from 0 to 3600."));
			return false;
		}
		SampleTimeSeconds = Seconds;
	}

	FString AssetPath;
	if (!ReadVPRequiredString(Input, TEXT("asset_path"), AssetPath, OutResult)) return false;

	if (!AssetPath.StartsWith(TEXT("/Game/")) && !AssetPath.StartsWith(TEXT("/Engine/")))
	{
		OutResult = MakeVPError(TEXT("VISUAL_PROBE_INVALID_ARGUMENT"), TEXT("asset_path must be a path starting with /Game/ or /Engine/."));
		return false;
	}

	FString PreviewMeshPath = TEXT("/Engine/BasicShapes/Sphere.Sphere");
	if (Input->HasField(TEXT("preview_mesh")))
	{
		if (!Input->TryGetStringField(TEXT("preview_mesh"), PreviewMeshPath) || PreviewMeshPath.IsEmpty())
		{
			OutResult = MakeVPError(TEXT("VISUAL_PROBE_INVALID_ARGUMENT"), TEXT("preview_mesh must be a non-empty string."));
			return false;
		}
	}

	int32 ImageSize = 256;
	if (!ReadVPOptionalInt(Input, TEXT("image_size"), 256, VPMinDimension, VPMaxDimension, ImageSize, OutResult)) return false;

	FString FilenameStem;
	if (Input->HasField(TEXT("filename_stem")))
	{
		if (!Input->TryGetStringField(TEXT("filename_stem"), FilenameStem) || !ValidateVPFilenameStem(FilenameStem))
		{
			OutResult = MakeVPError(TEXT("VISUAL_PROBE_INVALID_ARGUMENT"), TEXT("filename_stem must be 1-64 chars of [A-Za-z0-9_-]."));
			return false;
		}
	}
	else
	{
		FilenameStem = TEXT("asset_probe_") + FGuid::NewGuid().ToString(EGuidFormats::Short);
	}

	UMaterialInterface* MaterialInterface = Cast<UMaterialInterface>(StaticLoadObject(UObject::StaticClass(), nullptr, *AssetPath));
	if (!MaterialInterface)
	{
		OutResult = MakeVPError(TEXT("MATERIAL_NOT_FOUND"), FString::Printf(TEXT("Material asset not found at %s."), *AssetPath));
		return false;
	}

	if (MaterialInterface->IsA<UMaterialInstanceDynamic>())
	{
		OutResult = MakeVPError(TEXT("UNSUPPORTED_MATERIAL_TYPE"), TEXT("Material Instance Dynamic (MID) is not supported for asset visual probe."));
		return false;
	}

	if (!MaterialInterface->IsA<UMaterial>() && !MaterialInterface->IsA<UMaterialInstanceConstant>())
	{
		OutResult = MakeVPError(TEXT("UNSUPPORTED_MATERIAL_TYPE"), TEXT("asset_path must resolve to a UMaterial or UMaterialInstanceConstant."));
		return false;
	}

	const UMaterial* BaseMaterial = MaterialInterface->GetMaterial();
	if (!BaseMaterial || BaseMaterial->MaterialDomain != EMaterialDomain::MD_Surface)
	{
		OutResult = MakeVPError(TEXT("UNSUPPORTED_MATERIAL_DOMAIN"), TEXT("Only surface domain materials (MD_Surface) are supported; post-process, UI, and other non-surface domains are rejected."));
		return false;
	}

	UStaticMesh* StaticMesh = Cast<UStaticMesh>(StaticLoadObject(UStaticMesh::StaticClass(), nullptr, *PreviewMeshPath));
	if (!StaticMesh)
	{
		OutResult = MakeVPError(TEXT("ASSET_NOT_FOUND"), FString::Printf(TEXT("preview_mesh could not be loaded: %s."), *PreviewMeshPath));
		return false;
	}

	UPackage* MaterialPackage = MaterialInterface->GetOutermost();
	UPackage* MeshPackage = StaticMesh->GetOutermost();
	const bool bMatDirtyBefore = MaterialPackage ? MaterialPackage->IsDirty() : false;
	const bool bMeshDirtyBefore = MeshPackage ? MeshPackage->IsDirty() : false;
	const bool bPackageDirtyBefore = bMatDirtyBefore || bMeshDirtyBefore;

	TArray<UMaterialInterface*> OverrideMaterials;
	const int32 NumSlots = FMath::Max(1, StaticMesh->GetStaticMaterials().Num());
	OverrideMaterials.Init(MaterialInterface, NumSlots);

	FRenderProbeResult RenderResult;
	if (!RenderStaticMeshThumbnailProbe(StaticMesh, OverrideMaterials, ImageSize, FilenameStem, StartTime, RenderResult, OutResult, SampleTimeSeconds))
	{
		return false;
	}

	const bool bMatDirtyAfter = MaterialPackage ? MaterialPackage->IsDirty() : false;
	const bool bMeshDirtyAfter = MeshPackage ? MeshPackage->IsDirty() : false;
	const bool bPackageDirtyAfter = bMatDirtyAfter || bMeshDirtyAfter;

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), MaterialInterface->GetPathName());
	OutResult->SetStringField(TEXT("preview_mesh"), StaticMesh->GetPathName());
	OutResult->SetStringField(TEXT("capture_mode"), TEXT("offscreen_static_mesh_probe"));
	OutResult->SetStringField(TEXT("artifact_path"), FPaths::ConvertRelativePathToFull(RenderResult.FinalPath));
	if (SampleTimeSeconds.IsSet())
	{
		OutResult->SetNumberField(TEXT("sample_time_seconds"), SampleTimeSeconds.GetValue());
	}
	OutResult->SetNumberField(TEXT("width"), ImageSize);
	OutResult->SetNumberField(TEXT("height"), ImageSize);
	OutResult->SetNumberField(TEXT("file_size_bytes"), RenderResult.CompressedBytes.Num());
	OutResult->SetStringField(TEXT("hash_algorithm"), TEXT("md5"));
	OutResult->SetStringField(TEXT("image_hash"), RenderResult.ImageHash);
	OutResult->SetNumberField(TEXT("mean_luminance"), RenderResult.MeanLuminance);
	OutResult->SetNumberField(TEXT("non_black_pixel_ratio"), RenderResult.NonBlackPixelRatio);
	OutResult->SetNumberField(TEXT("render_latency_ms"), RenderResult.RenderLatencyMs);
	OutResult->SetBoolField(TEXT("material_package_dirty_before"), bMatDirtyBefore);
	OutResult->SetBoolField(TEXT("material_package_dirty_after"), bMatDirtyAfter);
	OutResult->SetBoolField(TEXT("mesh_package_dirty_before"), bMeshDirtyBefore);
	OutResult->SetBoolField(TEXT("mesh_package_dirty_after"), bMeshDirtyAfter);
	OutResult->SetBoolField(TEXT("package_dirty_before"), bPackageDirtyBefore);
	OutResult->SetBoolField(TEXT("package_dirty_after"), bPackageDirtyAfter);
	OutResult->SetStringField(TEXT("visual_verification_scope"), TEXT("offscreen material preview; not final in-level appearance or GPU timing"));

	return true;
}
