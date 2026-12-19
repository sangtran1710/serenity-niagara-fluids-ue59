#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "VFXForgeManifestConsumer.h"
#include "VFXForgeRenderVerifier.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/Texture2D.h"
#include "Factories/MaterialFactoryNew.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraSystem.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace VFXForgeGateABCTest
{
bool WriteGradientPatternPng(const FString& Path, int32 Size, int32 Kind)
{
	IImageWrapperModule& Mod = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	TSharedPtr<IImageWrapper> Wrap = Mod.CreateImageWrapper(EImageFormat::PNG);
	if (!Wrap.IsValid()) return false;

	TArray<uint8> Pixels;
	Pixels.SetNumUninitialized(Size * Size * 4);
	for (int32 Y = 0; Y < Size; ++Y)
	{
		const float V = static_cast<float>(Y) / static_cast<float>(Size);
		for (int32 X = 0; X < Size; ++X)
		{
			const float U = static_cast<float>(X) / static_cast<float>(Size);
			const int32 Idx = (Y * Size + X) * 4;
			uint8 R = 128, G = 128, B = 128, A = 255;
			if (Kind == 0) // BaseColor seamless wave
			{
				const float W = 0.5f + 0.5f * FMath::Sin(U * UE_TWO_PI * 2.0f) * FMath::Cos(V * UE_TWO_PI * 2.0f);
				R = static_cast<uint8>(FMath::Clamp(W * 240.0f, 15.0f, 250.0f));
				G = static_cast<uint8>(FMath::Clamp((1.0f - W) * 180.0f + 40.0f, 20.0f, 240.0f));
				B = static_cast<uint8>(FMath::Clamp(U * 200.0f + 30.0f, 20.0f, 240.0f));
				A = 230;
			}
			else if (Kind == 1) // Packed RGBA masks
			{
				R = static_cast<uint8>(FMath::Clamp((0.5f + 0.5f * FMath::Sin(U * UE_TWO_PI)) * 255.0f, 0.0f, 255.0f));
				G = static_cast<uint8>(FMath::Clamp((0.5f + 0.5f * FMath::Cos(V * UE_TWO_PI)) * 255.0f, 0.0f, 255.0f));
				B = static_cast<uint8>(FMath::Clamp(((X ^ Y) & 31) * 8, 0, 255));
				A = 255;
			}
			else if (Kind == 2) // DirectX Tangent Normal Map with strong slopes
			{
				const float Nx = 0.7f * FMath::Sin(U * UE_TWO_PI * 3.0f);
				const float Ny = 0.7f * FMath::Cos(V * UE_TWO_PI * 3.0f);
				const float Nz = FMath::Sqrt(FMath::Max(0.05f, 1.0f - Nx * Nx - Ny * Ny));
				R = static_cast<uint8>(FMath::Clamp((Nx * 0.5f + 0.5f) * 255.0f, 0.0f, 255.0f));
				G = static_cast<uint8>(FMath::Clamp((Ny * 0.5f + 0.5f) * 255.0f, 0.0f, 255.0f));
				B = static_cast<uint8>(FMath::Clamp((Nz * 0.5f + 0.5f) * 255.0f, 0.0f, 255.0f));
				A = 255;
			}
			else if (Kind == 3) // Directional FlowMap (strong non-neutral offset)
			{
				const float Fx = 0.5f + 0.4f * FMath::Sin(V * UE_TWO_PI * 2.0f);
				const float Fy = 0.5f + 0.4f * FMath::Cos(U * UE_TWO_PI * 2.0f);
				R = static_cast<uint8>(FMath::Clamp(Fx * 255.0f, 0.0f, 255.0f));
				G = static_cast<uint8>(FMath::Clamp(Fy * 255.0f, 0.0f, 255.0f));
				B = 0;
				A = 255;
			}
			Pixels[Idx + 0] = B;
			Pixels[Idx + 1] = G;
			Pixels[Idx + 2] = R;
			Pixels[Idx + 3] = A;
		}
	}

	if (!Wrap->SetRaw(Pixels.GetData(), Pixels.Num(), Size, Size, ERGBFormat::BGRA, 8)) return false;
	const TArray64<uint8>& Png = Wrap->GetCompressed(100);
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
	return FFileHelper::SaveArrayToFile(TArrayView<const uint8>(Png.GetData(), static_cast<int32>(Png.Num())), *Path);
}

bool WriteCutoutBoxPng(const FString& Path, int32 Size, int32 BoxMin, int32 BoxMax)
{
	IImageWrapperModule& Mod = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	TSharedPtr<IImageWrapper> Wrap = Mod.CreateImageWrapper(EImageFormat::PNG);
	if (!Wrap.IsValid()) return false;

	TArray<uint8> Pixels;
	Pixels.SetNumUninitialized(Size * Size);
	for (int32 Y = 0; Y < Size; ++Y)
	{
		for (int32 X = 0; X < Size; ++X)
		{
			const int32 CX = X % (Size / 2);
			const int32 CY = Y % (Size / 2);
			const bool bIn = (CX >= BoxMin && CX < BoxMax && CY >= BoxMin && CY < BoxMax);
			Pixels[Y * Size + X] = bIn ? 255 : 0;
		}
	}
	if (!Wrap->SetRaw(Pixels.GetData(), Pixels.Num(), Size, Size, ERGBFormat::Gray, 8)) return false;
	const TArray64<uint8>& Png = Wrap->GetCompressed(100);
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
	return FFileHelper::SaveArrayToFile(TArrayView<const uint8>(Png.GetData(), static_cast<int32>(Png.Num())), *Path);
}

bool WriteJson(const FString& Path, const TSharedRef<FJsonObject>& Obj)
{
	FString Out;
	const TSharedRef<TJsonWriter<>> W = TJsonWriterFactory<>::Create(&Out);
	FJsonSerializer::Serialize(Obj, W);
	W->Close();
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
	return FFileHelper::SaveStringToFile(Out, *Path);
}

void CleanupFolder(const FString& GameFolder)
{
	FString DiskDir;
	if (!GameFolder.IsEmpty()
		&& FPackageName::TryConvertLongPackageNameToFilename(GameFolder / TEXT(""), DiskDir)
		&& IFileManager::Get().DirectoryExists(*DiskDir))
	{
		IFileManager::Get().DeleteDirectory(*DiskDir, false, true);
	}
}
} // namespace VFXForgeGateABCTest

// ============================================================================
// Gate A.4: DDC Cutout Invalidation Test
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeDDCCutoutInvalidationTest,
	"VFXForge.ManifestConsumer.DDCCutoutInvalidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeDDCCutoutInvalidationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeGateABCTest;

	const FString Unique = FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(10);
	const FString TempDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Forge/Tests/DDC_") + Unique);
	const FString TargetFolder = TEXT("/Game/VFXForge/Tests/DDC_") + Unique;
	const FString MasterFolder = TEXT("/Game/VFXForge/Tests/DDCMasters_") + Unique;

	const FString BeautyPng = TempDir / TEXT("beauty.png");
	const FString CutoutPng = TempDir / TEXT("cutout.png");
	const FString ManifestPath = TempDir / TEXT("vfx_asset.manifest.json");

	TestTrue(TEXT("Write beauty PNG"), WriteGradientPatternPng(BeautyPng, 128, 0));
	TestTrue(TEXT("Write SMALL cutout box PNG"), WriteCutoutBoxPng(CutoutPng, 128, 22, 42));

	auto BuildManifest = [&]()
	{
		TSharedRef<FJsonObject> M = MakeShared<FJsonObject>();
		M->SetStringField(TEXT("schema"), TEXT("vfx_asset.manifest/v1.5"));
		M->SetStringField(TEXT("asset_name"), TEXT("DDCCutoutProbe"));
		M->SetStringField(TEXT("carrier"), TEXT("flipbook"));
		TSharedRef<FJsonObject> Gates = MakeShared<FJsonObject>();
		Gates->SetBoolField(TEXT("all_gates_passed"), true);
		M->SetObjectField(TEXT("quality_gates"), Gates);
		TSharedRef<FJsonObject> Grid = MakeShared<FJsonObject>();
		Grid->SetNumberField(TEXT("cols"), 2);
		Grid->SetNumberField(TEXT("rows"), 2);
		Grid->SetNumberField(TEXT("valid_frames"), 4);
		M->SetObjectField(TEXT("grid"), Grid);
		TSharedRef<FJsonObject> Fam = MakeShared<FJsonObject>();
		Fam->SetStringField(TEXT("material_family"), TEXT("MF_Fire_EmissiveOnly"));
		M->SetObjectField(TEXT("material_family_recommendation"), Fam);

		TArray<TSharedPtr<FJsonValue>> Passes;
		{
			TSharedRef<FJsonObject> P0 = MakeShared<FJsonObject>();
			P0->SetStringField(TEXT("pass_name"), TEXT("beauty"));
			P0->SetNumberField(TEXT("src_type"), 0);
			P0->SetStringField(TEXT("path"), BeautyPng);
			P0->SetStringField(TEXT("unreal_compression"), TEXT("TC_BC7"));
			P0->SetBoolField(TEXT("srgb"), true);
			Passes.Add(MakeShared<FJsonValueObject>(P0));
		}
		{
			TSharedRef<FJsonObject> P1 = MakeShared<FJsonObject>();
			P1->SetStringField(TEXT("pass_name"), TEXT("cutout_mask"));
			P1->SetNumberField(TEXT("src_type"), -100);
			P1->SetStringField(TEXT("path"), CutoutPng);
			P1->SetStringField(TEXT("unreal_compression"), TEXT("TC_Alpha"));
			P1->SetBoolField(TEXT("srgb"), false);
			Passes.Add(MakeShared<FJsonValueObject>(P1));
		}
		M->SetArrayField(TEXT("passes"), Passes);
		return M;
	};
	TestTrue(TEXT("Write manifest"), WriteJson(ManifestPath, BuildManifest()));

	TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
	Req->SetStringField(TEXT("manifest_path"), ManifestPath);
	Req->SetStringField(TEXT("target_folder"), TargetFolder);
	Req->SetStringField(TEXT("master_material_folder"), MasterFolder);
	Req->SetBoolField(TEXT("save_assets"), false);
	Req->SetBoolField(TEXT("allow_reuse_existing"), false);

	TSharedPtr<FJsonObject> ResSmall;
	if (!TestTrue(TEXT("First consume (small cutout box)"), FVFXForgeManifestConsumer::ConsumeManifest(Req, ResSmall)))
	{
		if (ResSmall.IsValid()) AddError(ResSmall->GetStringField(TEXT("error_message")));
		return false;
	}

	auto ReadCutoutSpread = [&](const FString& NSPath, TArray<FVector2f>& OutVerts) -> float
	{
		UNiagaraSystem* NS = LoadObject<UNiagaraSystem>(nullptr, *NSPath);
		if (!NS || NS->GetEmitterHandles().Num() == 0) return 0.0f;
		const FVersionedNiagaraEmitterData* Data = NS->GetEmitterHandles()[0].GetEmitterData();
		const UNiagaraSpriteRendererProperties* Sprite = Data && Data->GetRenderers().Num() > 0
			? Cast<UNiagaraSpriteRendererProperties>(Data->GetRenderers()[0]) : nullptr;
		if (!Sprite) return 0.0f;
		const TArray<FVector2f>& Cut = Sprite->GetCutoutData();
		OutVerts = Cut;
		if (Cut.IsEmpty()) return 0.0f;
		float MinX = 1.0f, MaxX = 0.0f;
		for (const FVector2f& V : Cut)
		{
			MinX = FMath::Min(MinX, V.X);
			MaxX = FMath::Max(MaxX, V.X);
		}
		return MaxX - MinX;
	};

	const FString NSPath = ResSmall->GetStringField(TEXT("niagara_system_path"));
	TArray<FVector2f> SmallVerts;
	const float SmallSpan = ReadCutoutSpread(NSPath, SmallVerts);
	TestTrue(TEXT("Small cutout generated vertices (>0)"), SmallVerts.Num() > 0);

	// Overwrite cutout PNG with MUCH LARGER foreground box (4..60) and re-consume into SAME package!
	TestTrue(TEXT("Overwrite LARGE cutout box PNG"), WriteCutoutBoxPng(CutoutPng, 128, 4, 60));
	TSharedPtr<FJsonObject> ResLarge;
	if (!TestTrue(TEXT("Second consume (large cutout box)"), FVFXForgeManifestConsumer::ConsumeManifest(Req, ResLarge)))
	{
		if (ResLarge.IsValid()) AddError(ResLarge->GetStringField(TEXT("error_message")));
		return false;
	}

	TArray<FVector2f> LargeVerts;
	const float LargeSpan = ReadCutoutSpread(NSPath, LargeVerts);
	TestTrue(TEXT("Large cutout generated vertices (>0)"), LargeVerts.Num() > 0);
	TestTrue(FString::Printf(TEXT("DDC Cutout invalidated & expanded measurably (SmallSpan=%.3f -> LargeSpan=%.3f)"), SmallSpan, LargeSpan),
		LargeSpan > SmallSpan + 0.15f);

	IFileManager::Get().DeleteDirectory(*TempDir, false, true);
	CleanupFolder(TargetFolder);
	CleanupFolder(MasterFolder);
	return true;
}

// ============================================================================
// Gate C: v1.6 Typed texture_ext + Unknown Required Extension Fail-Closed
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeV16TextureExtTest,
	"VFXForge.ManifestConsumer.V16TypedTextureExtAndUnknownRequiredFailClosed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeV16TextureExtTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeGateABCTest;

	const FString Unique = FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(10);
	const FString TempDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Forge/Tests/V16TexExt_") + Unique);
	const FString TargetFolder = TEXT("/Game/VFXForge/Tests/V16TexExt_") + Unique;
	const FString MasterFolder = TEXT("/Game/VFXForge/Tests/V16Masters_") + Unique;

	const FString ColorPng = TempDir / TEXT("illugen_color.png");
	const FString MasksPng = TempDir / TEXT("illugen_masks.png");
	const FString NormPng  = TempDir / TEXT("illugen_normal_dx.png");
	const FString FlowPng  = TempDir / TEXT("illugen_flow.png");

	TestTrue(TEXT("Write BaseColor PNG"), WriteGradientPatternPng(ColorPng, 128, 0));
	TestTrue(TEXT("Write PackedMasks PNG"), WriteGradientPatternPng(MasksPng, 128, 1));
	TestTrue(TEXT("Write DirectX Normal PNG"), WriteGradientPatternPng(NormPng, 128, 2));
	TestTrue(TEXT("Write FlowMap PNG"), WriteGradientPatternPng(FlowPng, 128, 3));

	auto BuildBaseV16 = [&](bool bUnknownRequired)
	{
		TSharedRef<FJsonObject> M = MakeShared<FJsonObject>();
		M->SetStringField(TEXT("schema"), TEXT("vfx_asset.manifest/v1.6"));

		TSharedRef<FJsonObject> Core = MakeShared<FJsonObject>();
		Core->SetStringField(TEXT("asset_name"), TEXT("IlluGenSilkPack"));
		Core->SetStringField(TEXT("source_tool"), TEXT("illugen"));
		Core->SetStringField(TEXT("carrier"), TEXT("texture_pack"));
		M->SetObjectField(TEXT("core"), Core);

		TSharedRef<FJsonObject> Gates = MakeShared<FJsonObject>();
		Gates->SetBoolField(TEXT("all_gates_passed"), true);
		M->SetObjectField(TEXT("quality_gates"), Gates);

		TSharedRef<FJsonObject> Exts = MakeShared<FJsonObject>();
		{
			TSharedRef<FJsonObject> TexExt = MakeShared<FJsonObject>();
			TexExt->SetStringField(TEXT("version"), TEXT("1.0"));
			TexExt->SetBoolField(TEXT("required"), true);
			TexExt->SetBoolField(TEXT("seamless"), true);
			TexExt->SetBoolField(TEXT("directx_normal"), true);
			TexExt->SetBoolField(TEXT("invert_green"), false);
			TexExt->SetNumberField(TEXT("uv_tiling"), 1.0);
			TexExt->SetNumberField(TEXT("normal_strength"), 1.0);
			TexExt->SetNumberField(TEXT("flow_distortion_strength"), 0.02);
			Exts->SetObjectField(TEXT("texture_ext"), TexExt);
		}
		{
			TSharedRef<FJsonObject> Extra = MakeShared<FJsonObject>();
			Extra->SetStringField(TEXT("version"), TEXT("1.0"));
			Extra->SetBoolField(TEXT("required"), bUnknownRequired);
			Exts->SetObjectField(bUnknownRequired ? TEXT("future_mesh_vat_ext") : TEXT("optional_dcc_note_ext"), Extra);
		}
		M->SetObjectField(TEXT("extensions"), Exts);

		TArray<TSharedPtr<FJsonValue>> Passes;
		auto AddP = [&](const TCHAR* Name, const TCHAR* Role, const FString& Path, const TCHAR* Comp, bool bSrgb)
		{
			TSharedRef<FJsonObject> P = MakeShared<FJsonObject>();
			P->SetStringField(TEXT("pass_name"), Name);
			P->SetStringField(TEXT("role"), Role);
			P->SetStringField(TEXT("path"), Path);
			P->SetStringField(TEXT("unreal_compression"), Comp);
			P->SetBoolField(TEXT("srgb"), bSrgb);
			P->SetBoolField(TEXT("seamless"), true);
			Passes.Add(MakeShared<FJsonValueObject>(P));
		};
		AddP(TEXT("base_color"), TEXT("base_color"), ColorPng, TEXT("TC_BC7"), true);
		AddP(TEXT("packed_masks"), TEXT("packed_masks"), MasksPng, TEXT("TC_Masks"), false);
		AddP(TEXT("normal_dx"), TEXT("normal"), NormPng, TEXT("TC_Normalmap"), false);
		AddP(TEXT("flowmap"), TEXT("flowmap"), FlowPng, TEXT("TC_VectorDisplacementmap"), false);
		M->SetArrayField(TEXT("passes"), Passes);
		return M;
	};

	// 1. Unknown required:true extension MUST FAIL CLOSED with UNSUPPORTED_REQUIRED_EXTENSION
	{
		const FString BadPath = TempDir / TEXT("bad_required_ext.json");
		TestTrue(TEXT("Write bad v1.6 manifest"), WriteJson(BadPath, BuildBaseV16(true)));

		TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
		Req->SetStringField(TEXT("manifest_path"), BadPath);
		Req->SetStringField(TEXT("target_folder"), TargetFolder / TEXT("FailCase"));
		Req->SetStringField(TEXT("master_material_folder"), MasterFolder);
		Req->SetBoolField(TEXT("save_assets"), false);

		TSharedPtr<FJsonObject> Res;
		TestFalse(TEXT("Unknown required:true extension rejected"), FVFXForgeManifestConsumer::ConsumeManifest(Req, Res));
		if (TestTrue(TEXT("Failure JSON present"), Res.IsValid()))
		{
			TestEqual(TEXT("Error code == UNSUPPORTED_REQUIRED_EXTENSION"),
				Res->GetStringField(TEXT("error_code")), FString(TEXT("UNSUPPORTED_REQUIRED_EXTENSION")));
		}
	}

	// 2. Valid v1.6 texture_ext + unknown optional (required:false) succeeds, sets TA_Wrap + DirectX Normal, passes D3D12 RenderVerifier & L5!
	{
		const FString GoodPath = TempDir / TEXT("good_texture_ext.json");
		TestTrue(TEXT("Write good v1.6 texture_ext manifest"), WriteJson(GoodPath, BuildBaseV16(false)));

		TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
		Req->SetStringField(TEXT("manifest_path"), GoodPath);
		Req->SetStringField(TEXT("target_folder"), TargetFolder);
		Req->SetStringField(TEXT("master_material_folder"), MasterFolder);
		Req->SetBoolField(TEXT("save_assets"), true);

		TSharedPtr<FJsonObject> Res;
		if (!TestTrue(TEXT("v1.6 texture_ext consumed cleanly"), FVFXForgeManifestConsumer::ConsumeManifest(Req, Res)))
		{
			if (Res.IsValid()) AddError(Res->GetStringField(TEXT("error_message")));
			return false;
		}
		TestEqual(TEXT("Consumer route == texture_ext/v1.0"), Res->GetStringField(TEXT("consumer_route")), FString(TEXT("texture_ext/v1.0")));
		TestEqual(TEXT("Ignored optional extensions == 1"), Res->GetArrayField(TEXT("ignored_optional_extensions")).Num(), 1);
		TestTrue(TEXT("Saved == true"), Res->GetBoolField(TEXT("saved")));

		const TSharedPtr<FJsonObject> Texs = Res->GetObjectField(TEXT("imported_textures"));
		TestTrue(TEXT("Normal imported as TC_Normalmap"),
			Texs->GetObjectField(TEXT("normal"))->GetStringField(TEXT("compression_settings")) == TEXT("TC_Normalmap"));
		TestTrue(TEXT("Seamless TA_Wrap applied"),
			Texs->GetObjectField(TEXT("base_color"))->GetBoolField(TEXT("seamless_wrap")));
		TestFalse(TEXT("DirectX normal bFlipGreenChannel == false"),
			Texs->GetObjectField(TEXT("normal"))->GetBoolField(TEXT("flip_green_channel")));

		// Reload MI from disk (L5) and verify with live D3D12 FVFXRenderVerifier when hardware RHI active!
		const FString MIPath = Res->GetStringField(TEXT("material_instance_path"));
		UPackage* ReloadPkg = LoadPackage(nullptr, *FPackageName::ObjectPathToPackageName(MIPath), LOAD_None);
		UMaterialInstanceConstant* MI = ReloadPkg ? LoadObject<UMaterialInstanceConstant>(nullptr, *MIPath) : nullptr;
		TestNotNull(TEXT("L5 Reloaded texture_ext MI"), MI);

		FString RHIName, Adapter;
		if (MI && FVFXForgeRenderVerifier::IsLiveHardwareRHIAvailable(RHIName, Adapter))
		{
			TArray<FVFXParamInterventionSpec> Probes;
			{
				FVFXParamInterventionSpec P; P.ParameterName = TEXT("UVTiling"); P.ScalarA = 1.0f; P.ScalarB = 3.0f; P.MinExpectedMAE = 0.005f;
				Probes.Add(P);
			}
			{
				FVFXParamInterventionSpec P; P.ParameterName = TEXT("NormalStrength"); P.ScalarA = 0.0f; P.ScalarB = 2.0f; P.MinExpectedMAE = 0.003f;
				Probes.Add(P);
			}
			{
				FVFXParamInterventionSpec P; P.ParameterName = TEXT("FlowDistortionStrength"); P.ScalarA = 0.0f; P.ScalarB = 0.15f; P.MinExpectedMAE = 0.003f;
				Probes.Add(P);
			}
			TSharedPtr<FJsonObject> VerRes;
			TestTrue(TEXT("D3D12 FVFXRenderVerifier passed on M_VFX_ProceduralTexture_V1"),
				FVFXForgeRenderVerifier::VerifyMaterialParameterInfluence(MI, {}, {}, Probes, VerRes));
			if (VerRes.IsValid() && !VerRes->GetBoolField(TEXT("success")))
			{
				AddError(VerRes->GetStringField(TEXT("error_message")));
			}
		}
	}

	IFileManager::Get().DeleteDirectory(*TempDir, false, true);
	CleanupFolder(TargetFolder);
	CleanupFolder(MasterFolder);
	return true;
}

// ============================================================================
// Gate B: Negative Control Test — Dead Disconnected Scalar Parameter Caught!
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeRenderVerifierNegativeControlTest,
	"VFXForge.RenderVerifier.NegativeControlDeadParameter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeRenderVerifierNegativeControlTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// Build a transient material with an active color AND a completely disconnected DeadScalarParam!
	UMaterialFactoryNew* Factory = NewObject<UMaterialFactoryNew>();
	const FName MatName = MakeUniqueObjectName(GetTransientPackage(), UMaterial::StaticClass(), TEXT("M_VFXForgeDeadParamProbe"));
	TStrongObjectPtr<UMaterial> Mat(Cast<UMaterial>(Factory->FactoryCreateNew(
		UMaterial::StaticClass(), GetTransientPackage(), MatName, RF_Transient, nullptr, GWarn)));
	if (!TestNotNull(TEXT("Transient probe material allocated"), Mat.Get())) return false;
	Mat->MaterialDomain = MD_Surface;
	Mat->BlendMode = BLEND_Opaque;
	Mat->SetShadingModel(MSM_Unlit);

	UMaterialExpressionVectorParameter* ActiveCol = Cast<UMaterialExpressionVectorParameter>(
		UMaterialEditingLibrary::CreateMaterialExpression(Mat.Get(), UMaterialExpressionVectorParameter::StaticClass(), -200, 0));
	ActiveCol->ParameterName = TEXT("ActiveColor");
	ActiveCol->DefaultValue = FLinearColor(0.25f, 0.5f, 0.75f, 1.0f);
	ActiveCol->ExpressionGUID = FGuid::NewGuid();
	UMaterialEditingLibrary::ConnectMaterialProperty(ActiveCol, TEXT(""), MP_EmissiveColor);

	// Disconnected dead scalar parameter (no-op!)
	UMaterialExpressionScalarParameter* DeadParam = Cast<UMaterialExpressionScalarParameter>(
		UMaterialEditingLibrary::CreateMaterialExpression(Mat.Get(), UMaterialExpressionScalarParameter::StaticClass(), -200, 200));
	DeadParam->ParameterName = TEXT("DeadScalarParam");
	DeadParam->DefaultValue = 1.0f;
	DeadParam->ExpressionGUID = FGuid::NewGuid();

	Mat->PreEditChange(nullptr);
	Mat->PostEditChange();
	Mat->EnsureIsComplete();

	FVFXParamInterventionSpec DeadSpec;
	DeadSpec.ParameterName = TEXT("DeadScalarParam");
	DeadSpec.ScalarA = 0.0f;
	DeadSpec.ScalarB = 10.0f;
	DeadSpec.MinExpectedMAE = 0.0005f;

	TSharedPtr<FJsonObject> Res;
	const bool bOk = FVFXForgeRenderVerifier::VerifyMaterialParameterInfluence(Mat.Get(), {}, {}, { DeadSpec }, Res);
	TestFalse(TEXT("DeadScalarParam MUST fail RenderVerifier"), bOk);

	FString RHIName, Adapter;
	if (FVFXForgeRenderVerifier::IsLiveHardwareRHIAvailable(RHIName, Adapter))
	{
		TestEqual(TEXT("Live D3D12 catches PARAMETER_NO_OBSERVABLE_RENDER_EFFECT"),
			Res->GetStringField(TEXT("error_code")), FString(TEXT("PARAMETER_NO_OBSERVABLE_RENDER_EFFECT")));
	}
	else
	{
		TestEqual(TEXT("NullRHI fails closed with RHI_REQUIRED_FOR_RENDER_TRUTH"),
			Res->GetStringField(TEXT("error_code")), FString(TEXT("RHI_REQUIRED_FOR_RENDER_TRUTH")));
	}
	return true;
}

// ============================================================================
// Gate B + Gate C: Full Live D3D12 Render Truth Matrix across Golden G01..G05!
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeGoldenSliceD3D12RenderTruthTest,
	"VFXForge.RenderVerifier.GoldenSliceD3D12RenderTruth",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeGoldenSliceD3D12RenderTruthTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FString RHIName, Adapter;
	if (!FVFXForgeRenderVerifier::IsLiveHardwareRHIAvailable(RHIName, Adapter))
	{
		AddInfo(FString::Printf(TEXT("Skipping live D3D12 RenderTruth under RHI='%s'. Re-run with -RenderOffscreen -D3D12."), *RHIName));
		return true;
	}

	const FString ReceiptPath = TEXT("D:/03_TechArt/EmberGen_MCP/artifacts/golden_slice_v151/ue58_receipts/golden_ue58_l5_receipt.json");
	const FString OutSheet = TEXT("D:/03_TechArt/EmberGen_MCP/artifacts/golden_slice_v151/ue58_receipts/UE58_D3D12_RenderTruth_Sheet.png");
	const FString OutReceipt = TEXT("D:/03_TechArt/EmberGen_MCP/artifacts/golden_slice_v151/ue58_receipts/d3d12_render_truth_receipt.json");

	if (!IFileManager::Get().FileExists(*ReceiptPath))
	{
		AddError(FString::Printf(TEXT("golden_ue58_l5_receipt.json missing at %s — run GoldenFixturesBatch first!"), *ReceiptPath));
		return false;
	}

	TSharedPtr<FJsonObject> Res;
	const bool bOk = FVFXForgeRenderVerifier::RunGoldenSliceD3D12RenderTruth(ReceiptPath, OutSheet, OutReceipt, Res);
	if (!bOk && Res.IsValid())
	{
		FString Dump;
		const TSharedRef<TJsonWriter<>> W = TJsonWriterFactory<>::Create(&Dump);
		FJsonSerializer::Serialize(Res.ToSharedRef(), W);
		W->Close();
		AddError(FString::Printf(TEXT("D3D12 RenderTruth failed: %s"), *Dump.Left(1500)));
	}
	TestTrue(TEXT("All 5 Golden Fixtures G01..G05 passed live D3D12 Render Truth"), bOk);
	TestTrue(TEXT("UE58_D3D12_RenderTruth_Sheet.png exists on disk"), IFileManager::Get().FileExists(*OutSheet));
	TestTrue(TEXT("d3d12_render_truth_receipt.json exists on disk"), IFileManager::Get().FileExists(*OutReceipt));
	if (Res.IsValid())
	{
		TestEqual(TEXT("Evidence level == L4_LIVE_D3D12_RENDER_VERIFIED"),
			Res->GetStringField(TEXT("evidence_level")), FString(TEXT("L4_LIVE_D3D12_RENDER_VERIFIED")));
		TestEqual(TEXT("Hardware RHI == D3D12"), Res->GetStringField(TEXT("rhi_name")), FString(TEXT("D3D12")));
	}
	return bOk;
}

#endif // WITH_DEV_AUTOMATION_TESTS
