#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "VFXForgeManifestConsumer.h"
#include "VFXForgeNiagaraPropertyCodec.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/Texture2D.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Materials/Material.h"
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
#include "UObject/UnrealType.h"

namespace VFXForgeManifestConsumerTest
{
bool WriteSyntheticPng(const FString& FilePath, int32 Size, uint8 R, uint8 G, uint8 B, uint8 A, bool bGrayscale = false)
{
	IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	TSharedPtr<IImageWrapper> Wrapper = ImageWrapperModule.CreateImageWrapper(EImageFormat::PNG);
	if (!Wrapper.IsValid())
	{
		return false;
	}

	if (bGrayscale)
	{
		TArray<uint8> Pixels;
		Pixels.SetNumUninitialized(Size * Size);
		for (int32 Y = 0; Y < Size; ++Y)
		{
			for (int32 X = 0; X < Size; ++X)
			{
				const bool bInside = (X >= Size / 4 && X < (3 * Size) / 4 && Y >= Size / 4 && Y < (3 * Size) / 4);
				Pixels[Y * Size + X] = bInside ? 255 : 0;
			}
		}
		if (!Wrapper->SetRaw(Pixels.GetData(), Pixels.Num(), Size, Size, ERGBFormat::Gray, 8))
		{
			return false;
		}
	}
	else
	{
		TArray<uint8> Pixels;
		Pixels.SetNumUninitialized(Size * Size * 4);
		for (int32 Y = 0; Y < Size; ++Y)
		{
			for (int32 X = 0; X < Size; ++X)
			{
				const int32 Idx = (Y * Size + X) * 4;
				const bool bInside = (X >= Size / 4 && X < (3 * Size) / 4 && Y >= Size / 4 && Y < (3 * Size) / 4);
				Pixels[Idx + 0] = bInside ? B : 0;
				Pixels[Idx + 1] = bInside ? G : 0;
				Pixels[Idx + 2] = bInside ? R : 0;
				Pixels[Idx + 3] = bInside ? A : 0;
			}
		}
		if (!Wrapper->SetRaw(Pixels.GetData(), Pixels.Num(), Size, Size, ERGBFormat::BGRA, 8))
		{
			return false;
		}
	}

	const TArray64<uint8>& PngBytes = Wrapper->GetCompressed(100);
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(FilePath), true);
	return FFileHelper::SaveArrayToFile(TArrayView<const uint8>(PngBytes.GetData(), static_cast<int32>(PngBytes.Num())), *FilePath);
}

bool WriteJsonFile(const FString& FilePath, const TSharedRef<FJsonObject>& Obj)
{
	FString Out;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
	FJsonSerializer::Serialize(Obj, Writer);
	Writer->Close();
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(FilePath), true);
	return FFileHelper::SaveStringToFile(Out, *FilePath);
}

TSharedRef<FJsonObject> MakePassJson(
	const FString& PassName,
	int32 SrcType,
	const FString& DiskPath,
	const FString& Compression,
	bool bSrgb,
	bool bImportToUnreal = true)
{
	TSharedRef<FJsonObject> P = MakeShared<FJsonObject>();
	P->SetStringField(TEXT("pass_name"), PassName);
	P->SetStringField(TEXT("dst_name"), PassName);
	P->SetNumberField(TEXT("src_type"), SrcType);
	P->SetStringField(TEXT("path"), DiskPath);
	P->SetStringField(TEXT("unreal_compression"), Compression);
	P->SetBoolField(TEXT("srgb"), bSrgb);
	P->SetBoolField(TEXT("import_to_unreal"), bImportToUnreal);
	return P;
}

TSharedRef<FJsonObject> BuildSyntheticManifest(
	const FString& AssetName,
	const FString& MaterialFamily,
	const FString& BoundingMode,
	const TArray<TSharedPtr<FJsonValue>>& Passes)
{
	TSharedRef<FJsonObject> M = MakeShared<FJsonObject>();
	M->SetStringField(TEXT("schema"), TEXT("vfx_asset.manifest/v1.5"));
	M->SetStringField(TEXT("schema_version"), TEXT("1.5.0"));
	M->SetStringField(TEXT("asset_name"), AssetName);
	M->SetStringField(TEXT("carrier"), TEXT("flipbook"));

	TSharedRef<FJsonObject> Gates = MakeShared<FJsonObject>();
	Gates->SetBoolField(TEXT("all_gates_passed"), true);
	M->SetObjectField(TEXT("quality_gates"), Gates);

	TSharedRef<FJsonObject> Grid = MakeShared<FJsonObject>();
	Grid->SetNumberField(TEXT("cols"), 4);
	Grid->SetNumberField(TEXT("rows"), 4);
	Grid->SetNumberField(TEXT("valid_frames"), 16);
	M->SetObjectField(TEXT("grid"), Grid);

	TSharedRef<FJsonObject> Fam = MakeShared<FJsonObject>();
	Fam->SetStringField(TEXT("material_family"), MaterialFamily);
	M->SetObjectField(TEXT("material_family_recommendation"), Fam);

	TSharedRef<FJsonObject> Inset = MakeShared<FJsonObject>();
	Inset->SetNumberField(TEXT("pixels"), 4);
	Inset->SetStringField(TEXT("coordinate_space"), TEXT("cell_local_uv"));
	Inset->SetNumberField(TEXT("cell_uv_inset"), 0.0078125);
	M->SetObjectField(TEXT("mip_safe_inset"), Inset);

	TSharedRef<FJsonObject> SixMap = MakeShared<FJsonObject>();
	SixMap->SetBoolField(TEXT("alpha_weighted"), true);
	SixMap->SetStringField(TEXT("direction_space"), TEXT("camera_local"));
	M->SetObjectField(TEXT("six_point_channel_map"), SixMap);

	TSharedRef<FJsonObject> SpriteObj = MakeShared<FJsonObject>();
	SpriteObj->SetStringField(TEXT("BoundingMode"), BoundingMode);
	SpriteObj->SetStringField(TEXT("SortMode"), TEXT("ViewDepth"));
	SpriteObj->SetNumberField(TEXT("AlphaThreshold"), 0.05);

	TSharedRef<FJsonObject> P2Obj = MakeShared<FJsonObject>();
	P2Obj->SetObjectField(TEXT("SpriteRenderer"), SpriteObj);

	TSharedRef<FJsonObject> BatchContract = MakeShared<FJsonObject>();
	BatchContract->SetObjectField(TEXT("phase_2_parameters_and_renderers"), P2Obj);

	TSharedRef<FJsonObject> Handoff = MakeShared<FJsonObject>();
	Handoff->SetObjectField(TEXT("niagara_apply_batch_template"), BatchContract);
	M->SetObjectField(TEXT("vfxforge_handoff"), Handoff);

	M->SetArrayField(TEXT("passes"), Passes);
	return M;
}

void CleanupContentFolder(const FString& GameFolder)
{
	FString DiskDir;
	if (!GameFolder.IsEmpty()
		&& FPackageName::TryConvertLongPackageNameToFilename(GameFolder / TEXT(""), DiskDir)
		&& IFileManager::Get().DirectoryExists(*DiskDir))
	{
		IFileManager::Get().DeleteDirectory(*DiskDir, /*RequireExists=*/false, /*Tree=*/true);
	}
}
} // namespace VFXForgeManifestConsumerTest

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeManifestConsumerZeroAlphaTest,
	"VFXForge.ManifestConsumer.ZeroAlphaCutoutAndEmissiveOnly",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeManifestConsumerZeroAlphaTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeManifestConsumerTest;

	const FString Unique = FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(10);
	const FString TempDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Forge/Tests/ManifestZeroAlpha_") + Unique);
	const FString TargetFolder = TEXT("/Game/VFXForge/Tests/ManifestZeroAlpha_") + Unique;
	const FString MasterFolder = TEXT("/Game/VFXForge/Tests/Masters_") + Unique;

	const FString BeautyPng = TempDir / TEXT("G01_beauty.png");
	const FString CutoutPng = TempDir / TEXT("G01_cutout_mask.png");
	const FString SixTlrPng = TempDir / TEXT("G01_six_point_tlr.png");
	const FString ManifestPath = TempDir / TEXT("vfx_asset.manifest.json");

	TestTrue(TEXT("Write beauty PNG (zero alpha additive flame)"), WriteSyntheticPng(BeautyPng, 64, 255, 140, 30, 0, false));
	TestTrue(TEXT("Write cutout mask PNG (8-bit gray)"), WriteSyntheticPng(CutoutPng, 64, 255, 255, 255, 255, true));
	TestTrue(TEXT("Write zero-smoke six_point_tlr PNG"), WriteSyntheticPng(SixTlrPng, 64, 0, 0, 0, 0, false));

	TArray<TSharedPtr<FJsonValue>> Passes;
	Passes.Add(MakeShared<FJsonValueObject>(MakePassJson(TEXT("beauty"), 0, BeautyPng, TEXT("TC_BC7"), true, true)));
	Passes.Add(MakeShared<FJsonValueObject>(MakePassJson(TEXT("cutout_mask"), -100, CutoutPng, TEXT("TC_Alpha"), false, true)));
	Passes.Add(MakeShared<FJsonValueObject>(MakePassJson(TEXT("six_point_tlr"), 11, SixTlrPng, TEXT("TC_BC7"), false, false)));

	TestTrue(TEXT("Write synthetic manifest"), WriteJsonFile(
		ManifestPath,
		BuildSyntheticManifest(TEXT("ZeroAlphaFlame"), TEXT("MF_Fire_EmissiveOnly"), TEXT("BVC_EightVertices"), Passes)));

	TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
	Req->SetStringField(TEXT("manifest_path"), ManifestPath);
	Req->SetStringField(TEXT("target_folder"), TargetFolder);
	Req->SetStringField(TEXT("master_material_folder"), MasterFolder);
	Req->SetBoolField(TEXT("save_assets"), false);

	TSharedPtr<FJsonObject> Res;
	if (!TestTrue(TEXT("ConsumeManifest succeeded for zero-alpha flame"), FVFXForgeManifestConsumer::ConsumeManifest(Req, Res)))
	{
		if (Res.IsValid()) AddError(Res->GetStringField(TEXT("error_message")));
		IFileManager::Get().DeleteDirectory(*TempDir, false, true);
		return false;
	}

	TestEqual(TEXT("Saga status committed"), Res->GetStringField(TEXT("saga_status")), FString(TEXT("committed")));
	TestEqual(TEXT("Master blend mode BLEND_Additive"), Res->GetStringField(TEXT("master_blend_mode")), FString(TEXT("BLEND_Additive")));
	TestEqual(TEXT("Skipped passes == 1 (ZERO_SMOKE six_point_tlr skipped)"), Res->GetArrayField(TEXT("skipped_passes")).Num(), 1);
	TestEqual(TEXT("Wired bounding mode == BVC_EightVertices"), Res->GetStringField(TEXT("wired_bounding_mode")), FString(TEXT("BVC_EightVertices")));

	const TSharedPtr<FJsonObject> Imported = Res->GetObjectField(TEXT("imported_textures"));
	TestTrue(TEXT("CutoutMask imported"), Imported.IsValid() && Imported->HasField(TEXT("cutout_mask")));
	TestFalse(TEXT("SixPointTLR NOT imported"), Imported.IsValid() && Imported->HasField(TEXT("six_point_tlr")));

	if (Imported.IsValid() && Imported->HasField(TEXT("cutout_mask")))
	{
		const TSharedPtr<FJsonObject> CmObj = Imported->GetObjectField(TEXT("cutout_mask"));
		TestEqual(TEXT("CutoutMask compression == TC_Alpha"), CmObj->GetStringField(TEXT("compression_settings")), FString(TEXT("TC_Alpha")));
		TestFalse(TEXT("CutoutMask sRGB == false"), CmObj->GetBoolField(TEXT("srgb")));
	}

	UNiagaraSystem* NS = LoadObject<UNiagaraSystem>(nullptr, *Res->GetStringField(TEXT("niagara_system_path")));
	if (TestNotNull(TEXT("Loaded UNiagaraSystem"), NS) && NS->GetEmitterHandles().Num() > 0)
	{
		const FVersionedNiagaraEmitterData* Data = NS->GetEmitterHandles()[0].GetEmitterData();
		const UNiagaraSpriteRendererProperties* Sprite = Data && Data->GetRenderers().Num() > 0
			? Cast<UNiagaraSpriteRendererProperties>(Data->GetRenderers()[0])
			: nullptr;
		if (TestNotNull(TEXT("Sprite renderer present"), Sprite))
		{
			TestNotNull(TEXT("Sprite->CutoutTexture wired"), Sprite->CutoutTexture.Get());
			if (const FBoolProperty* UseMatCutoutProp = FindFProperty<FBoolProperty>(UNiagaraSpriteRendererProperties::StaticClass(), TEXT("bUseMaterialCutoutTexture")))
			{
				if (!UseMatCutoutProp->HasAnyPropertyFlags(CPF_Deprecated))
				{
					TestFalse(TEXT("Sprite->bUseMaterialCutoutTexture == false"), UseMatCutoutProp->GetPropertyValue_InContainer(Sprite));
				}
			}
			if (const FProperty* CutoutModeProp = UNiagaraSpriteRendererProperties::StaticClass()->FindPropertyByName(TEXT("CutoutMode")))
			{
				bool bSupported = false;
				const TSharedRef<FJsonValue> ModeVal = VFXForgeNiagaraPropertyCodec::ExportValue(*CutoutModeProp, Sprite, bSupported);
				TestTrue(TEXT("Sprite->CutoutMode exported"), bSupported);
				TestEqual(TEXT("Sprite->CutoutMode == Texture"), ModeVal->AsString(), FString(TEXT("Texture")));
			}
			TestEqual(TEXT("Sprite->BoundingMode == BVC_EightVertices"), static_cast<int32>(Sprite->BoundingMode.GetValue()), static_cast<int32>(BVC_EightVertices));
			TestEqual(TEXT("SubImageSize.X == 4"), static_cast<double>(Sprite->SubImageSize.X), 4.0);
			TestEqual(TEXT("SubImageSize.Y == 4"), static_cast<double>(Sprite->SubImageSize.Y), 4.0);
			TestTrue(TEXT("bSubImageBlend == true"), Sprite->bSubImageBlend != 0);
			const TArray<FVector2f>& CutoutVerts = Sprite->GetCutoutData();
			TestEqual(TEXT("Derived SubUV Cutout geometry built (4x4 * 8 = 128 vertices)"), CutoutVerts.Num(), 16 * 8);
			bool bHasNonZeroVert = false;
			for (const FVector2f& V : CutoutVerts)
			{
				if (V.X > 0.01f || V.Y > 0.01f)
				{
					bHasNonZeroVert = true;
					break;
				}
			}
			TestTrue(TEXT("Cutout geometry vertices are non-degenerate (not collapsed to 0,0)"), bHasNonZeroVert);
		}
	}

	// Verify Saga journal file exists on disk with status=="committed"
	const FString JournalPath = Res->GetStringField(TEXT("journal_path"));
	TestTrue(TEXT("Saga journal exists on disk"), IFileManager::Get().FileExists(*JournalPath));

	IFileManager::Get().DeleteDirectory(*TempDir, false, true);
	CleanupContentFolder(TargetFolder);
	CleanupContentFolder(MasterFolder);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeManifestConsumerSmokeAndHybridTest,
	"VFXForge.ManifestConsumer.Smoke6PointAndHybridComposite",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeManifestConsumerSmokeAndHybridTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeManifestConsumerTest;

	const FString Unique = FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(10);
	const FString TempDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Forge/Tests/ManifestFamilies_") + Unique);
	const FString TargetFolder = TEXT("/Game/VFXForge/Tests/ManifestFamilies_") + Unique;
	const FString MasterFolder = TEXT("/Game/VFXForge/Tests/MastersFam_") + Unique;

	const FString BeautyPng = TempDir / TEXT("smoke_beauty.png");
	const FString TlrPng = TempDir / TEXT("smoke_tlr.png");
	const FString BbfPng = TempDir / TEXT("smoke_bbf.png");
	const FString MvPng = TempDir / TEXT("smoke_mv.png");

	TestTrue(TEXT("Write smoke beauty"), WriteSyntheticPng(BeautyPng, 64, 180, 180, 185, 220, false));
	TestTrue(TEXT("Write smoke TLR"), WriteSyntheticPng(TlrPng, 64, 210, 140, 100, 255, false));
	TestTrue(TEXT("Write smoke BBF"), WriteSyntheticPng(BbfPng, 64, 90, 120, 160, 255, false));
	TestTrue(TEXT("Write smoke MV"), WriteSyntheticPng(MvPng, 64, 128, 134, 0, 255, false));

	// 1. MF_Smoke_6Point (BLEND_Translucent)
	{
		const FString ManifestPath = TempDir / TEXT("smoke6pt.manifest.json");
		TArray<TSharedPtr<FJsonValue>> Passes;
		Passes.Add(MakeShared<FJsonValueObject>(MakePassJson(TEXT("beauty"), 0, BeautyPng, TEXT("TC_BC7"), true, true)));
		Passes.Add(MakeShared<FJsonValueObject>(MakePassJson(TEXT("six_point_tlr"), 11, TlrPng, TEXT("TC_BC7"), false, true)));
		Passes.Add(MakeShared<FJsonValueObject>(MakePassJson(TEXT("six_point_bbf"), 12, BbfPng, TEXT("TC_BC7"), false, true)));
		Passes.Add(MakeShared<FJsonValueObject>(MakePassJson(TEXT("motion_vectors"), 10, MvPng, TEXT("TC_VectorDisplacementmap"), false, true)));
		TestTrue(TEXT("Write smoke manifest"), WriteJsonFile(
			ManifestPath,
			BuildSyntheticManifest(TEXT("PureSmoke6Pt"), TEXT("MF_Smoke_6Point"), TEXT("BVC_EightVertices"), Passes)));

		TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
		Req->SetStringField(TEXT("manifest_path"), ManifestPath);
		Req->SetStringField(TEXT("target_folder"), TargetFolder / TEXT("Smoke"));
		Req->SetStringField(TEXT("master_material_folder"), MasterFolder);
		Req->SetBoolField(TEXT("save_assets"), false);

		TSharedPtr<FJsonObject> Res;
		if (!TestTrue(TEXT("MF_Smoke_6Point consumed"), FVFXForgeManifestConsumer::ConsumeManifest(Req, Res)))
		{
			if (Res.IsValid()) AddError(Res->GetStringField(TEXT("error_message")));
			return false;
		}
		TestEqual(TEXT("Smoke blend mode BLEND_Translucent"), Res->GetStringField(TEXT("master_blend_mode")), FString(TEXT("BLEND_Translucent")));
		const TSharedPtr<FJsonObject> Imported = Res->GetObjectField(TEXT("imported_textures"));
		TestTrue(TEXT("SixPointTLR imported"), Imported.IsValid() && Imported->HasField(TEXT("six_point_tlr")));
		TestTrue(TEXT("SixPointBBF imported"), Imported.IsValid() && Imported->HasField(TEXT("six_point_bbf")));
		TestTrue(TEXT("MotionVectors imported"), Imported.IsValid() && Imported->HasField(TEXT("motion_vectors")));
		if (Imported.IsValid() && Imported->HasField(TEXT("motion_vectors")))
		{
			TestEqual(TEXT("MV compression == TC_VectorDisplacementmap"),
				Imported->GetObjectField(TEXT("motion_vectors"))->GetStringField(TEXT("compression_settings")),
				FString(TEXT("TC_VectorDisplacementmap")));
		}
	}

	// 2. MF_FireSmoke_Composite (BLEND_AlphaComposite)
	{
		const FString ManifestPath = TempDir / TEXT("hybrid.manifest.json");
		TArray<TSharedPtr<FJsonValue>> Passes;
		Passes.Add(MakeShared<FJsonValueObject>(MakePassJson(TEXT("beauty"), 0, BeautyPng, TEXT("TC_BC7"), true, true)));
		TestTrue(TEXT("Write hybrid manifest"), WriteJsonFile(
			ManifestPath,
			BuildSyntheticManifest(TEXT("FireSmokeHybrid"), TEXT("MF_FireSmoke_Composite"), TEXT("BVC_EightVertices"), Passes)));

		TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
		Req->SetStringField(TEXT("manifest_path"), ManifestPath);
		Req->SetStringField(TEXT("target_folder"), TargetFolder / TEXT("Hybrid"));
		Req->SetStringField(TEXT("master_material_folder"), MasterFolder);
		Req->SetBoolField(TEXT("save_assets"), false);

		TSharedPtr<FJsonObject> Res;
		if (!TestTrue(TEXT("MF_FireSmoke_Composite consumed"), FVFXForgeManifestConsumer::ConsumeManifest(Req, Res)))
		{
			if (Res.IsValid()) AddError(Res->GetStringField(TEXT("error_message")));
			return false;
		}
		TestEqual(TEXT("Hybrid blend mode BLEND_AlphaComposite"), Res->GetStringField(TEXT("master_blend_mode")), FString(TEXT("BLEND_AlphaComposite")));
	}

	IFileManager::Get().DeleteDirectory(*TempDir, false, true);
	CleanupContentFolder(TargetFolder);
	CleanupContentFolder(MasterFolder);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeManifestConsumerSagaRollbackTest,
	"VFXForge.ManifestConsumer.SagaRollbackOnInjectedPhase2Failure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeManifestConsumerSagaRollbackTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeManifestConsumerTest;

	const FString Unique = FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(10);
	const FString TempDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Forge/Tests/SagaRollback_") + Unique);
	const FString TargetFolder = TEXT("/Game/VFXForge/Tests/SagaRollback_") + Unique;
	const FString MasterFolder = TEXT("/Game/VFXForge/Tests/SagaMasters_") + Unique;

	const FString BeautyPng = TempDir / TEXT("fail_beauty.png");
	const FString ManifestPath = TempDir / TEXT("fail.manifest.json");

	TestTrue(TEXT("Write beauty PNG"), WriteSyntheticPng(BeautyPng, 64, 240, 120, 40, 200, false));
	TArray<TSharedPtr<FJsonValue>> Passes;
	Passes.Add(MakeShared<FJsonValueObject>(MakePassJson(TEXT("beauty"), 0, BeautyPng, TEXT("TC_BC7"), true, true)));
	TestTrue(TEXT("Write manifest"), WriteJsonFile(
		ManifestPath,
		BuildSyntheticManifest(TEXT("SagaRollbackAsset"), TEXT("MF_FireSmoke_Composite"), TEXT("BVC_EightVertices"), Passes)));

	TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
	Req->SetStringField(TEXT("manifest_path"), ManifestPath);
	Req->SetStringField(TEXT("target_folder"), TargetFolder);
	Req->SetStringField(TEXT("master_material_folder"), MasterFolder);
	Req->SetBoolField(TEXT("save_assets"), true);
	Req->SetBoolField(TEXT("inject_phase2_failure"), true);

	TSharedPtr<FJsonObject> Res;
	TestFalse(TEXT("ConsumeManifest fails on injected Phase 2 error"), FVFXForgeManifestConsumer::ConsumeManifest(Req, Res));
	if (!TestTrue(TEXT("Failure response valid"), Res.IsValid()))
	{
		return false;
	}
	TestEqual(TEXT("Saga status == rolled_back"), Res->GetStringField(TEXT("saga_status")), FString(TEXT("rolled_back")));
	TestTrue(TEXT("Saga compensated == true"), Res->GetBoolField(TEXT("compensated")));

	// Verify Saga journal written on disk records rolled_back + compensated==true
	const FString JournalPath = Res->GetStringField(TEXT("journal_path"));
	TestTrue(TEXT("Rollback Saga journal exists on disk"), IFileManager::Get().FileExists(*JournalPath));
	FString JournalText;
	if (TestTrue(TEXT("Read rollback journal"), FFileHelper::LoadFileToString(JournalText, *JournalPath)))
	{
		TSharedPtr<FJsonObject> JObj;
		const TSharedRef<TJsonReader<>> Rdr = TJsonReaderFactory<>::Create(JournalText);
		if (TestTrue(TEXT("Parse rollback journal JSON"), FJsonSerializer::Deserialize(Rdr, JObj) && JObj.IsValid()))
		{
			TestEqual(TEXT("Journal status == rolled_back"), JObj->GetStringField(TEXT("status")), FString(TEXT("rolled_back")));
			TestTrue(TEXT("Journal compensation.compensated == true"),
				JObj->GetObjectField(TEXT("compensation"))->GetBoolField(TEXT("compensated")));
			const TArray<TSharedPtr<FJsonValue>>& Steps = JObj->GetArrayField(TEXT("steps_completed"));
			TestTrue(TEXT("Saga reached Phase 1 before Phase 2 rollback (>= 3 steps)"), Steps.Num() >= 3);
			TestTrue(TEXT("Saga removed created assets during compensation (>= 3 objects)"),
				JObj->GetObjectField(TEXT("compensation"))->GetArrayField(TEXT("removed_objects")).Num() >= 3);
		}
	}

	// Verify ZERO orphaned .uasset files on disk under TargetFolder!
	FString TargetDiskDir;
	FPackageName::TryConvertLongPackageNameToFilename(TargetFolder / TEXT(""), TargetDiskDir);
	TArray<FString> LeftoverFiles;
	if (IFileManager::Get().DirectoryExists(*TargetDiskDir))
	{
		IFileManager::Get().FindFilesRecursive(LeftoverFiles, *TargetDiskDir, TEXT("*.uasset"), true, false);
	}
	TestEqual(TEXT("Zero orphaned .uasset files left after Saga rollback"), LeftoverFiles.Num(), 0);

	// Verify objects detached from TargetFolder packages
	TestNull(TEXT("Orphaned Beauty texture detached"),
		FindObject<UTexture2D>(nullptr, *(TargetFolder / TEXT("T_SagaRollbackAsset_Beauty.T_SagaRollbackAsset_Beauty"))));
	TestNull(TEXT("Orphaned MI detached"),
		FindObject<UMaterialInstanceConstant>(nullptr, *(TargetFolder / TEXT("MI_SagaRollbackAsset.MI_SagaRollbackAsset"))));
	TestNull(TEXT("Orphaned NS detached"),
		FindObject<UNiagaraSystem>(nullptr, *(TargetFolder / TEXT("NS_SagaRollbackAsset.NS_SagaRollbackAsset"))));

	IFileManager::Get().DeleteDirectory(*TempDir, false, true);
	CleanupContentFolder(TargetFolder);
	CleanupContentFolder(MasterFolder);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeManifestConsumerSaveReloadL5Test,
	"VFXForge.ManifestConsumer.SaveReloadPersistenceL5",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeManifestConsumerSaveReloadL5Test::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeManifestConsumerTest;

	const FString Unique = FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(10);
	const FString TempDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Forge/Tests/L5Reload_") + Unique);
	const FString TargetFolder = TEXT("/Game/VFXForge/Tests/L5Reload_") + Unique;
	const FString MasterFolder = TEXT("/Game/VFXForge/Tests/L5Masters_") + Unique;

	const FString BeautyPng = TempDir / TEXT("l5_beauty.png");
	const FString CutoutPng = TempDir / TEXT("l5_cutout.png");
	const FString ManifestPath = TempDir / TEXT("l5.manifest.json");

	TestTrue(TEXT("Write L5 beauty"), WriteSyntheticPng(BeautyPng, 64, 255, 160, 40, 0, false));
	TestTrue(TEXT("Write L5 cutout"), WriteSyntheticPng(CutoutPng, 64, 255, 255, 255, 255, true));

	TArray<TSharedPtr<FJsonValue>> Passes;
	Passes.Add(MakeShared<FJsonValueObject>(MakePassJson(TEXT("beauty"), 0, BeautyPng, TEXT("TC_BC7"), true, true)));
	Passes.Add(MakeShared<FJsonValueObject>(MakePassJson(TEXT("cutout_mask"), -100, CutoutPng, TEXT("TC_Alpha"), false, true)));
	TestTrue(TEXT("Write L5 manifest"), WriteJsonFile(
		ManifestPath,
		BuildSyntheticManifest(TEXT("L5PersistFlame"), TEXT("MF_Fire_EmissiveOnly"), TEXT("BVC_EightVertices"), Passes)));

	TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
	Req->SetStringField(TEXT("manifest_path"), ManifestPath);
	Req->SetStringField(TEXT("target_folder"), TargetFolder);
	Req->SetStringField(TEXT("master_material_folder"), MasterFolder);
	Req->SetBoolField(TEXT("save_assets"), true);

	TSharedPtr<FJsonObject> Res;
	if (!TestTrue(TEXT("L5 ConsumeManifest + SavePackages succeeded"), FVFXForgeManifestConsumer::ConsumeManifest(Req, Res)))
	{
		if (Res.IsValid()) AddError(Res->GetStringField(TEXT("error_message")));
		return false;
	}
	TestTrue(TEXT("Saved flag == true"), Res->GetBoolField(TEXT("saved")));

	const FString NSPath = Res->GetStringField(TEXT("niagara_system_path"));
	const FString MIPath = Res->GetStringField(TEXT("material_instance_path"));
	const FString CutoutPath = Res->GetStringField(TEXT("wired_cutout_texture"));

	// Verify physical .uasset files exist on disk!
	for (const FString& ObjPath : { NSPath, MIPath, CutoutPath })
	{
		const FString PkgName = FPackageName::ObjectPathToPackageName(ObjPath);
		FString DiskFile;
		TestTrue(FString::Printf(TEXT("Disk package resolves for %s"), *PkgName),
			FPackageName::TryConvertLongPackageNameToFilename(PkgName, DiskFile, FPackageName::GetAssetPackageExtension()));
		TestTrue(FString::Printf(TEXT("Physical .uasset exists on disk: %s"), *DiskFile),
			IFileManager::Get().FileExists(*DiskFile));
	}

	// Reload from disk via LoadPackage and assert all L5 invariants survive!
	UPackage* ReloadedNSPkg = LoadPackage(nullptr, *FPackageName::ObjectPathToPackageName(NSPath), LOAD_None);
	UNiagaraSystem* ReloadedNS = ReloadedNSPkg ? LoadObject<UNiagaraSystem>(nullptr, *NSPath) : nullptr;
	if (TestNotNull(TEXT("Reloaded UNiagaraSystem from disk"), ReloadedNS) && ReloadedNS->GetEmitterHandles().Num() > 0)
	{
		const FVersionedNiagaraEmitterData* Data = ReloadedNS->GetEmitterHandles()[0].GetEmitterData();
		const UNiagaraSpriteRendererProperties* Sprite = Data && Data->GetRenderers().Num() > 0
			? Cast<UNiagaraSpriteRendererProperties>(Data->GetRenderers()[0])
			: nullptr;
		if (TestNotNull(TEXT("Reloaded SpriteRenderer valid"), Sprite))
		{
			TestNotNull(TEXT("L5 Material survives reload"), Sprite->Material.Get());
			TestNotNull(TEXT("L5 CutoutTexture survives reload"), Sprite->CutoutTexture.Get());
			TestEqual(TEXT("L5 BoundingMode == BVC_EightVertices"), static_cast<int32>(Sprite->BoundingMode.GetValue()), static_cast<int32>(BVC_EightVertices));
			TestEqual(TEXT("L5 SubImageSize.X == 4"), static_cast<double>(Sprite->SubImageSize.X), 4.0);
			TestTrue(TEXT("L5 bSubImageBlend == true"), Sprite->bSubImageBlend != 0);
			if (Sprite->CutoutTexture)
			{
				TestEqual(TEXT("L5 CutoutTexture compression == TC_Alpha"), static_cast<int32>(Sprite->CutoutTexture->CompressionSettings.GetValue()), static_cast<int32>(TC_Alpha));
				TestFalse(TEXT("L5 CutoutTexture sRGB == false"), Sprite->CutoutTexture->SRGB != 0);
			}
		}
	}

	IFileManager::Get().DeleteDirectory(*TempDir, false, true);
	CleanupContentFolder(TargetFolder);
	CleanupContentFolder(MasterFolder);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeManifestConsumerGoldenFixturesBatchTest,
	"VFXForge.ManifestConsumer.GoldenFixturesBatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeManifestConsumerGoldenFixturesBatchTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace VFXForgeManifestConsumerTest;

	const FString IndexPath = TEXT("D:/03_TechArt/EmberGen_MCP/artifacts/golden_slice_v151/golden_manifests_index.json");
	if (!IFileManager::Get().FileExists(*IndexPath))
	{
		AddInfo(FString::Printf(TEXT("Golden manifests index not yet present at %s; skipping live Golden Fixtures batch until Step 6."), *IndexPath));
		return true;
	}

	FString IndexText;
	if (!TestTrue(TEXT("Read golden_manifests_index.json"), FFileHelper::LoadFileToString(IndexText, *IndexPath)))
	{
		return false;
	}
	TSharedPtr<FJsonObject> IndexObj;
	const TSharedRef<TJsonReader<>> Rdr = TJsonReaderFactory<>::Create(IndexText);
	if (!TestTrue(TEXT("Parse golden_manifests_index.json"), FJsonSerializer::Deserialize(Rdr, IndexObj) && IndexObj.IsValid()))
	{
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* Fixtures = nullptr;
	if (!TestTrue(TEXT("Index has fixtures array"), IndexObj->TryGetArrayField(TEXT("fixtures"), Fixtures) && Fixtures && !Fixtures->IsEmpty()))
	{
		return false;
	}

	TArray<TSharedPtr<FJsonValue>> ReceiptList;
	bool bAllPassed = true;

	for (const TSharedPtr<FJsonValue>& ItemVal : *Fixtures)
	{
		if (!ItemVal.IsValid() || ItemVal->Type != EJson::Object) continue;
		const TSharedPtr<FJsonObject> Item = ItemVal->AsObject();
		const FString FixtureId = Item->GetStringField(TEXT("fixture_id"));
		const FString ManifestPath = Item->GetStringField(TEXT("manifest_path"));
		const FString TargetFolder = FString::Printf(TEXT("/Game/VFXForge/GoldenSlice/%s"), *FixtureId);

		TSharedRef<FJsonObject> Req = MakeShared<FJsonObject>();
		Req->SetStringField(TEXT("manifest_path"), ManifestPath);
		Req->SetStringField(TEXT("target_folder"), TargetFolder);
		Req->SetStringField(TEXT("master_material_folder"), TEXT("/Game/VFXForge/GoldenSlice/MasterMaterials"));
		Req->SetBoolField(TEXT("save_assets"), true);
		Req->SetBoolField(TEXT("allow_reuse_existing"), false);

		TSharedPtr<FJsonObject> Res;
		const bool bOk = FVFXForgeManifestConsumer::ConsumeManifest(Req, Res);
		TestTrue(FString::Printf(TEXT("Golden fixture %s consumed into UE 5.8.3"), *FixtureId), bOk);
		if (!bOk || !Res.IsValid())
		{
			bAllPassed = false;
			if (Res.IsValid()) AddError(FString::Printf(TEXT("%s failed: %s"), *FixtureId, *Res->GetStringField(TEXT("error_message"))));
			continue;
		}

		// Verify L5 disk persistence & reload invariants
		const FString NSPath = Res->GetStringField(TEXT("niagara_system_path"));
		const FString NSPkgName = FPackageName::ObjectPathToPackageName(NSPath);
		FString NSDisk;
		const bool bNSDiskExists = FPackageName::TryConvertLongPackageNameToFilename(NSPkgName, NSDisk, FPackageName::GetAssetPackageExtension())
			&& IFileManager::Get().FileExists(*NSDisk);
		TestTrue(FString::Printf(TEXT("%s NS .uasset exists on disk"), *FixtureId), bNSDiskExists);

		UPackage* ReloadPkg = LoadPackage(nullptr, *NSPkgName, LOAD_None);
		UNiagaraSystem* ReloadNS = ReloadPkg ? LoadObject<UNiagaraSystem>(nullptr, *NSPath) : nullptr;
		bool bL5Verified = false;
		if (ReloadNS && ReloadNS->GetEmitterHandles().Num() > 0)
		{
			const FVersionedNiagaraEmitterData* Data = ReloadNS->GetEmitterHandles()[0].GetEmitterData();
			const UNiagaraSpriteRendererProperties* Sprite = Data && Data->GetRenderers().Num() > 0
				? Cast<UNiagaraSpriteRendererProperties>(Data->GetRenderers()[0])
				: nullptr;
			if (Sprite && Sprite->Material != nullptr && Sprite->bSubImageBlend != 0)
			{
				bL5Verified = true;
			}
		}
		TestTrue(FString::Printf(TEXT("%s L5 Save/Reload verified"), *FixtureId), bL5Verified);
		Res->SetStringField(TEXT("fixture_id"), FixtureId);
		Res->SetBoolField(TEXT("l5_save_reload_verified"), bL5Verified);
		Res->SetStringField(TEXT("evidence_level"), bL5Verified ? TEXT("L5_SAVE_RELOAD_PRODUCTION") : TEXT("L4_UE_NIAGARA_BOUND_SAVED"));
		ReceiptList.Add(MakeShared<FJsonValueObject>(Res.ToSharedRef()));
	}

	TSharedRef<FJsonObject> Summary = MakeShared<FJsonObject>();
	Summary->SetBoolField(TEXT("all_fixtures_passed"), bAllPassed);
	Summary->SetNumberField(TEXT("fixture_count"), ReceiptList.Num());
	Summary->SetArrayField(TEXT("receipts"), ReceiptList);

	const FString ReceiptOut = TEXT("D:/03_TechArt/EmberGen_MCP/artifacts/golden_slice_v151/ue58_receipts/golden_ue58_l5_receipt.json");
	TestTrue(TEXT("Write golden_ue58_l5_receipt.json"), WriteJsonFile(ReceiptOut, Summary));
	return bAllPassed;
}

#endif // WITH_DEV_AUTOMATION_TESTS
