#include "VFXForgeManifestIR.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "HAL/FileManager.h"
#include "IPlatformCrypto.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

namespace
{
FString UtcIsoNowIR()
{
	return FDateTime::UtcNow().ToIso8601();
}

FString ClassifyPassRoleIR(const FString& PassName, int32 SrcType, const FString& ExplicitRole)
{
	if (!ExplicitRole.IsEmpty())
	{
		const FString Lower = ExplicitRole.ToLower();
		if (Lower == TEXT("beauty") || Lower == TEXT("albedo") || Lower == TEXT("emissive")) return TEXT("beauty");
		if (Lower == TEXT("base_color") || Lower == TEXT("basecolor") || Lower == TEXT("color")) return TEXT("base_color");
		if (Lower == TEXT("packed_masks") || Lower == TEXT("masks") || Lower == TEXT("rgba_masks")) return TEXT("packed_masks");
		if (Lower == TEXT("normal") || Lower == TEXT("normal_map") || Lower == TEXT("normalmap")) return TEXT("normal");
		if (Lower == TEXT("flow") || Lower == TEXT("flowmap") || Lower == TEXT("flow_map")) return TEXT("flowmap");
		if (Lower == TEXT("cutout_mask") || Lower == TEXT("cutout")) return TEXT("cutout_mask");
		if (Lower == TEXT("six_point_tlr") || Lower == TEXT("tlr")) return TEXT("six_point_tlr");
		if (Lower == TEXT("six_point_bbf") || Lower == TEXT("bbf")) return TEXT("six_point_bbf");
		if (Lower == TEXT("motion_vectors") || Lower == TEXT("motion_vector")) return TEXT("motion_vectors");
		if (Lower == TEXT("vat_position") || Lower == TEXT("vat_pos")) return TEXT("vat_position");
		if (Lower == TEXT("vat_rotation") || Lower == TEXT("vat_rot")) return TEXT("vat_rotation");
		if (Lower == TEXT("vat_lookup")) return TEXT("vat_lookup");
		if (Lower == TEXT("point_cache_pos_life")) return TEXT("point_cache_pos_life");
		if (Lower == TEXT("point_cache_vel_scale")) return TEXT("point_cache_vel_scale");
		if (Lower == TEXT("point_cache_orient")) return TEXT("point_cache_orient");
	}
	if (SrcType == -100 || PassName.Equals(TEXT("cutout_mask"), ESearchCase::IgnoreCase))
	{
		return TEXT("cutout_mask");
	}
	if (SrcType == 11 || PassName.Contains(TEXT("six_point_tlr"), ESearchCase::IgnoreCase) || PassName.Contains(TEXT("tlr"), ESearchCase::IgnoreCase))
	{
		return TEXT("six_point_tlr");
	}
	if (SrcType == 12 || PassName.Contains(TEXT("six_point_bbf"), ESearchCase::IgnoreCase) || PassName.Contains(TEXT("bbf"), ESearchCase::IgnoreCase))
	{
		return TEXT("six_point_bbf");
	}
	if (SrcType == 10 || PassName.Contains(TEXT("motion"), ESearchCase::IgnoreCase))
	{
		return TEXT("motion_vectors");
	}
	if (PassName.Contains(TEXT("flow"), ESearchCase::IgnoreCase))
	{
		return TEXT("flowmap");
	}
	if (PassName.Contains(TEXT("normal"), ESearchCase::IgnoreCase))
	{
		return TEXT("normal");
	}
	if (PassName.Contains(TEXT("mask"), ESearchCase::IgnoreCase) && !PassName.Contains(TEXT("cutout"), ESearchCase::IgnoreCase))
	{
		return TEXT("packed_masks");
	}
	if ((SrcType >= 0 && SrcType <= 7) || SrcType == 15
		|| PassName.Equals(TEXT("beauty"), ESearchCase::IgnoreCase)
		|| PassName.Contains(TEXT("render_all"), ESearchCase::IgnoreCase)
		|| PassName.Contains(TEXT("fire"), ESearchCase::IgnoreCase)
		|| PassName.Contains(TEXT("smoke"), ESearchCase::IgnoreCase))
	{
		return TEXT("beauty");
	}
	if (PassName.Contains(TEXT("base_color"), ESearchCase::IgnoreCase) || PassName.Contains(TEXT("color"), ESearchCase::IgnoreCase))
	{
		return TEXT("base_color");
	}
	return FVFXForgeManifestIR::SanitizeAssetToken(PassName);
}

bool ParsePassesArray(
	const TArray<TSharedPtr<FJsonValue>>& PassesArray,
	const FString& ManifestDir,
	bool bDefaultSeamless,
	bool bDefaultFlipGreen,
	FVFXCanonicalAssetIR& OutIR,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	for (const TSharedPtr<FJsonValue>& PassVal : PassesArray)
	{
		if (!PassVal.IsValid() || PassVal->Type != EJson::Object) continue;
		const TSharedPtr<FJsonObject> PassObj = PassVal->AsObject();

		FVFXCanonicalPassIR Spec;
		PassObj->TryGetStringField(TEXT("pass_name"), Spec.PassName);
		if (Spec.PassName.IsEmpty())
		{
			PassObj->TryGetStringField(TEXT("name"), Spec.PassName);
		}
		if (Spec.PassName.IsEmpty())
		{
			PassObj->TryGetStringField(TEXT("dst_name"), Spec.PassName);
		}

		double SrcTypeNum = -1.0;
		if (PassObj->TryGetNumberField(TEXT("src_type"), SrcTypeNum))
		{
			Spec.SrcType = static_cast<int32>(SrcTypeNum);
		}

		FString ExplicitRole;
		PassObj->TryGetStringField(TEXT("role"), ExplicitRole);
		Spec.RoleKey = ClassifyPassRoleIR(Spec.PassName, Spec.SrcType, ExplicitRole);

		bool bImport = true;
		if (PassObj->TryGetBoolField(TEXT("import_to_unreal"), bImport))
		{
			Spec.bImportToUnreal = bImport;
		}
		if (!Spec.bImportToUnreal)
		{
			TSharedRef<FJsonObject> Skipped = MakeShared<FJsonObject>();
			Skipped->SetStringField(TEXT("pass_name"), Spec.PassName);
			Skipped->SetStringField(TEXT("role"), Spec.RoleKey);
			Skipped->SetStringField(TEXT("reason"), TEXT("import_to_unreal=false"));
			OutIR.SkippedPasses.Add(MakeShared<FJsonValueObject>(Skipped));
			continue;
		}

		FString RawPath;
		PassObj->TryGetStringField(TEXT("path"), RawPath);
		if (RawPath.IsEmpty())
		{
			OutErrorCode = TEXT("PASS_PATH_MISSING");
			OutErrorMessage = FString::Printf(TEXT("Pass '%s' has no disk path."), *Spec.PassName);
			return false;
		}
		if (IFileManager::Get().FileExists(*RawPath))
		{
			Spec.DiskPath = FPaths::ConvertRelativePathToFull(RawPath);
		}
		else
		{
			Spec.DiskPath = FPaths::IsRelative(RawPath) ? FPaths::ConvertRelativePathToFull(ManifestDir / RawPath) : RawPath;
		}
		FPaths::NormalizeFilename(Spec.DiskPath);
		if (!IFileManager::Get().FileExists(*Spec.DiskPath))
		{
			OutErrorCode = TEXT("PASS_FILE_NOT_FOUND");
			OutErrorMessage = FString::Printf(TEXT("Pass '%s' file not found: %s"), *Spec.PassName, *Spec.DiskPath);
			return false;
		}

		if (!FFileHelper::LoadFileToArray(Spec.Bytes, *Spec.DiskPath) || Spec.Bytes.IsEmpty())
		{
			OutErrorCode = TEXT("PASS_FILE_READ_FAILED");
			OutErrorMessage = FString::Printf(TEXT("Failed to read pass '%s': %s"), *Spec.PassName, *Spec.DiskPath);
			return false;
		}
		if (!FVFXForgeManifestIR::ComputeBytesSha256(Spec.Bytes, Spec.ComputedSha256))
		{
			OutErrorCode = TEXT("SHA256_FAILED");
			OutErrorMessage = FString::Printf(TEXT("Failed to compute SHA-256 for pass '%s'."), *Spec.PassName);
			return false;
		}
		if (PassObj->TryGetStringField(TEXT("sha256"), Spec.ExpectedSha256) && !Spec.ExpectedSha256.IsEmpty())
		{
			if (!Spec.ExpectedSha256.Equals(Spec.ComputedSha256, ESearchCase::IgnoreCase))
			{
				OutErrorCode = TEXT("CHECKSUM_MISMATCH");
				OutErrorMessage = FString::Printf(
					TEXT("Pass '%s' SHA-256 mismatch: expected %s, actual %s."),
					*Spec.PassName, *Spec.ExpectedSha256, *Spec.ComputedSha256);
				return false;
			}
		}

		FString CompRaw = TEXT("TC_BC7");
		if (!PassObj->TryGetStringField(TEXT("unreal_compression"), CompRaw) || CompRaw.IsEmpty())
		{
			if (!PassObj->TryGetStringField(TEXT("compression_settings"), CompRaw) || CompRaw.IsEmpty())
			{
				PassObj->TryGetStringField(TEXT("compression"), CompRaw);
			}
		}
		bool bRequiresLinear = false;
		if (!FVFXForgeManifestIR::ParseCompressionName(CompRaw, Spec.Compression, bRequiresLinear, Spec.CompressionName))
		{
			OutErrorCode = TEXT("INVALID_COMPRESSION_SETTING");
			OutErrorMessage = FString::Printf(TEXT("Unsupported compression '%s' on pass '%s'."), *CompRaw, *Spec.PassName);
			return false;
		}

		Spec.bSrgb = !bRequiresLinear;
		PassObj->TryGetBoolField(TEXT("srgb"), Spec.bSrgb);
		if (bRequiresLinear && Spec.bSrgb)
		{
			OutErrorCode = TEXT("COLOR_SPACE_CONFLICT");
			OutErrorMessage = FString::Printf(
				TEXT("Pass '%s' declares linear compression '%s' with srgb=true."),
				*Spec.PassName, *Spec.CompressionName);
			return false;
		}

		Spec.bSeamless = bDefaultSeamless;
		PassObj->TryGetBoolField(TEXT("seamless"), Spec.bSeamless);
		Spec.bFlipGreenChannel = (Spec.Compression == TC_Normalmap) ? bDefaultFlipGreen : false;
		bool bExplicitFlip = false;
		if (PassObj->TryGetBoolField(TEXT("invert_green"), bExplicitFlip) || PassObj->TryGetBoolField(TEXT("flip_green_channel"), bExplicitFlip))
		{
			Spec.bFlipGreenChannel = bExplicitFlip;
		}
		else if (Spec.Compression == TC_Normalmap)
		{
			FString NormConv;
			if (PassObj->TryGetStringField(TEXT("normal_convention"), NormConv))
			{
				// UE5 expects DirectX (-Y green) natively; OpenGL (+Y) needs bFlipGreenChannel = true.
				// If a producer marks directx_normal=true with invert_green=false, keep bFlipGreenChannel = false.
				Spec.bFlipGreenChannel = NormConv.Equals(TEXT("OpenGL"), ESearchCase::IgnoreCase);
			}
		}

		PassObj->TryGetBoolField(TEXT("generate_mips"), Spec.bGenerateMips);
		FString MipGenStr;
		if (PassObj->TryGetStringField(TEXT("mip_gen_settings"), MipGenStr) && MipGenStr.Equals(TEXT("TMGS_NoMipmaps"), ESearchCase::IgnoreCase))
		{
			Spec.bGenerateMips = false;
		}
		PassObj->TryGetBoolField(TEXT("never_stream"), Spec.bNeverStream);
		FString FilterStr;
		if (PassObj->TryGetStringField(TEXT("filter"), FilterStr))
		{
			if (FilterStr.Equals(TEXT("TF_Nearest"), ESearchCase::IgnoreCase)) Spec.FilterMode = TF_Nearest;
			else if (FilterStr.Equals(TEXT("TF_Bilinear"), ESearchCase::IgnoreCase)) Spec.FilterMode = TF_Bilinear;
			else if (FilterStr.Equals(TEXT("TF_Trilinear"), ESearchCase::IgnoreCase)) Spec.FilterMode = TF_Trilinear;
		}
		PassObj->TryGetStringField(TEXT("vector_semantics"), Spec.VectorSemantics);

		OutIR.ActivePasses.Add(MoveTemp(Spec));
	}
	return true;
}
} // namespace

FString FVFXForgeManifestIR::SanitizeAssetToken(const FString& Raw)
{
	FString Out;
	Out.Reserve(Raw.Len());
	for (TCHAR Ch : Raw)
	{
		if (FChar::IsAlnum(Ch) || Ch == TEXT('_'))
		{
			Out.AppendChar(Ch);
		}
		else
		{
			Out.AppendChar(TEXT('_'));
		}
	}
	while (Out.Contains(TEXT("__")))
	{
		Out.ReplaceInline(TEXT("__"), TEXT("_"));
	}
	Out.TrimCharInline(TEXT('_'), nullptr);
	return Out.IsEmpty() ? TEXT("VFXAsset") : Out;
}

FString FVFXForgeManifestIR::TrimTrailingSlash(FString Path)
{
	while (Path.EndsWith(TEXT("/")))
	{
		Path.LeftChopInline(1);
	}
	return Path;
}

bool FVFXForgeManifestIR::ParseCompressionName(
	const FString& RawName,
	TextureCompressionSettings& OutCompression,
	bool& bOutRequiresLinear,
	FString& OutCanonicalName)
{
	const FString Key = RawName.TrimStartAndEnd();
	if (Key.IsEmpty() || Key.Equals(TEXT("TC_Default"), ESearchCase::IgnoreCase) || Key.Equals(TEXT("Default"), ESearchCase::IgnoreCase))
	{
		OutCompression = TC_Default;
		bOutRequiresLinear = false;
		OutCanonicalName = TEXT("TC_Default");
		return true;
	}
	if (Key.Equals(TEXT("TC_BC7"), ESearchCase::IgnoreCase) || Key.Equals(TEXT("BC7"), ESearchCase::IgnoreCase))
	{
		OutCompression = TC_BC7;
		bOutRequiresLinear = false;
		OutCanonicalName = TEXT("TC_BC7");
		return true;
	}
	if (Key.Equals(TEXT("TC_HDR"), ESearchCase::IgnoreCase) || Key.Equals(TEXT("HDR"), ESearchCase::IgnoreCase))
	{
		OutCompression = TC_HDR;
		bOutRequiresLinear = true;
		OutCanonicalName = TEXT("TC_HDR");
		return true;
	}
	if (Key.Equals(TEXT("TC_HDR_F32"), ESearchCase::IgnoreCase) || Key.Equals(TEXT("HDR_F32"), ESearchCase::IgnoreCase))
	{
		OutCompression = TC_HDR_F32;
		bOutRequiresLinear = true;
		OutCanonicalName = TEXT("TC_HDR_F32");
		return true;
	}
	if (Key.Equals(TEXT("TC_HDR_Compressed"), ESearchCase::IgnoreCase) || Key.Equals(TEXT("BC6H"), ESearchCase::IgnoreCase))
	{
		OutCompression = TC_HDR_Compressed;
		bOutRequiresLinear = true;
		OutCanonicalName = TEXT("TC_HDR_Compressed");
		return true;
	}
	if (Key.Equals(TEXT("TC_VectorDisplacementmap"), ESearchCase::IgnoreCase) || Key.Equals(TEXT("VectorDisplacementmap"), ESearchCase::IgnoreCase))
	{
		OutCompression = TC_VectorDisplacementmap;
		bOutRequiresLinear = true;
		OutCanonicalName = TEXT("TC_VectorDisplacementmap");
		return true;
	}
	if (Key.Equals(TEXT("TC_Masks"), ESearchCase::IgnoreCase) || Key.Equals(TEXT("Masks"), ESearchCase::IgnoreCase))
	{
		OutCompression = TC_Masks;
		bOutRequiresLinear = true;
		OutCanonicalName = TEXT("TC_Masks");
		return true;
	}
	if (Key.Equals(TEXT("TC_Normalmap"), ESearchCase::IgnoreCase) || Key.Equals(TEXT("Normalmap"), ESearchCase::IgnoreCase))
	{
		OutCompression = TC_Normalmap;
		bOutRequiresLinear = true;
		OutCanonicalName = TEXT("TC_Normalmap");
		return true;
	}
	if (Key.Equals(TEXT("TC_Grayscale"), ESearchCase::IgnoreCase) || Key.Equals(TEXT("Grayscale"), ESearchCase::IgnoreCase))
	{
		OutCompression = TC_Grayscale;
		bOutRequiresLinear = false;
		OutCanonicalName = TEXT("TC_Grayscale");
		return true;
	}
	if (Key.Equals(TEXT("TC_Alpha"), ESearchCase::IgnoreCase) || Key.Equals(TEXT("Alpha"), ESearchCase::IgnoreCase))
	{
		OutCompression = TC_Alpha;
		bOutRequiresLinear = true;
		OutCanonicalName = TEXT("TC_Alpha");
		return true;
	}
	return false;
}

FString FVFXForgeManifestIR::DescribeCompression(TextureCompressionSettings Setting)
{
	switch (Setting)
	{
	case TC_Default: return TEXT("TC_Default");
	case TC_BC7: return TEXT("TC_BC7");
	case TC_HDR: return TEXT("TC_HDR");
	case TC_HDR_F32: return TEXT("TC_HDR_F32");
	case TC_HDR_Compressed: return TEXT("TC_HDR_Compressed");
	case TC_VectorDisplacementmap: return TEXT("TC_VectorDisplacementmap");
	case TC_Masks: return TEXT("TC_Masks");
	case TC_Normalmap: return TEXT("TC_Normalmap");
	case TC_Grayscale: return TEXT("TC_Grayscale");
	case TC_Alpha: return TEXT("TC_Alpha");
	default: return FString::Printf(TEXT("Unsupported(%d)"), static_cast<int32>(Setting));
	}
}

bool FVFXForgeManifestIR::ComputeBytesSha256(const TArray<uint8>& Bytes, FString& OutHex)
{
	TUniquePtr<FEncryptionContext> Crypto = IPlatformCrypto::Get().CreateContext();
	TArray<uint8> Digest;
	if (!Crypto.IsValid() || !Crypto->CalcSHA256(MakeArrayView(Bytes), Digest) || Digest.Num() != 32)
	{
		return false;
	}
	OutHex = BytesToHex(Digest.GetData(), Digest.Num()).ToLower();
	return true;
}

void FVFXForgeManifestIR::DetachAndGarbageAsset(UObject& Asset)
{
	UPackage* Package = Asset.GetOutermost();
	FAssetRegistryModule::AssetDeleted(&Asset);
	Asset.ClearFlags(RF_Public | RF_Standalone);
	Asset.Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
	Asset.MarkAsGarbage();
	if (Package)
	{
		Package->SetDirtyFlag(false);
		Package->ClearFlags(RF_Public | RF_Standalone);
	}
}

void FVFXSagaJournal::Init(const FString& InManifestPath, const FString& InAssetName, const FString& InTargetFolder)
{
	TxId = FString::Printf(TEXT("tx_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	const FString TxDir = FPaths::ProjectSavedDir() / TEXT("Forge/Transactions");
	IFileManager::Get().MakeDirectory(*TxDir, true);
	JournalPath = FPaths::ConvertRelativePathToFull(TxDir / FString::Printf(TEXT("%s.json"), *TxId));
	FPaths::NormalizeFilename(JournalPath);
	ManifestPath = InManifestPath;
	AssetName = InAssetName;
	TargetFolder = InTargetFolder;
	StartedAtUtc = UtcIsoNowIR();
	Status = TEXT("started");
	Flush();
}

void FVFXSagaJournal::TrackCreated(UObject* Obj, bool bIsSharedMaster)
{
	if (!Obj) return;
	FVFXSagaCreatedEntry Entry;
	Entry.Object = Obj;
	Entry.AssetPath = Obj->GetPathName();
	Entry.PackageName = Obj->GetOutermost() ? Obj->GetOutermost()->GetName() : FString();
	Entry.AssetClass = Obj->GetClass()->GetName();
	Entry.bIsSharedMasterMaterial = bIsSharedMaster;
	CreatedEntries.Add(MoveTemp(Entry));
}

void FVFXSagaJournal::MarkStep(const FString& StepName, const FString& NewStatus)
{
	StepsCompleted.Add(StepName);
	Status = NewStatus;
	Flush();
}

void FVFXSagaJournal::Compensate(const FString& InErrorCode, const FString& InErrorMessage)
{
	bCompensationTriggered = true;
	ErrorCode = InErrorCode;
	ErrorMessage = InErrorMessage;
	bool bAllClean = true;

	// Roll back newly created assets in reverse creation order (NS -> MI -> Textures -> brand-new MasterMat).
	// Rule 11 safe: NEVER call EditorAssetLibrary::DeleteAsset on loaded RAM UObjects!
	// Immutable Master Material Safety (P1.8): Existing shared Master Materials are in ReusedAssets and never touched;
	// only brand-new Master Materials created in this transaction are removed here.
	for (int32 i = CreatedEntries.Num() - 1; i >= 0; --i)
	{
		FVFXSagaCreatedEntry& Entry = CreatedEntries[i];
		if (UObject* Obj = Entry.Object.Get())
		{
			FVFXForgeManifestIR::DetachAndGarbageAsset(*Obj);
			RemovedObjects.Add(Entry.AssetPath);
		}
		if (!Entry.PackageName.IsEmpty())
		{
			FString DiskFile;
			if (FPackageName::TryConvertLongPackageNameToFilename(Entry.PackageName, DiskFile, FPackageName::GetAssetPackageExtension())
				&& IFileManager::Get().FileExists(*DiskFile))
			{
				if (IFileManager::Get().Delete(*DiskFile, /*RequireExists=*/false, /*EvenReadOnly=*/true, /*Quiet=*/true))
				{
					RemovedFiles.Add(DiskFile);
				}
				else
				{
					bAllClean = false;
				}
			}
		}
	}

	bCompensated = bAllClean;
	Status = TEXT("rolled_back");
	Flush();
}

TSharedRef<FJsonObject> FVFXSagaJournal::ToJson() const
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("tx_id"), TxId);
	Root->SetStringField(TEXT("journal_path"), JournalPath);
	Root->SetStringField(TEXT("manifest_path"), ManifestPath);
	Root->SetStringField(TEXT("asset_name"), AssetName);
	Root->SetStringField(TEXT("target_folder"), TargetFolder);
	Root->SetStringField(TEXT("started_at_utc"), StartedAtUtc);
	Root->SetStringField(TEXT("updated_at_utc"), UtcIsoNowIR());
	Root->SetStringField(TEXT("status"), Status);

	TArray<TSharedPtr<FJsonValue>> StepsArr;
	for (const FString& S : StepsCompleted) StepsArr.Add(MakeShared<FJsonValueString>(S));
	Root->SetArrayField(TEXT("steps_completed"), StepsArr);

	TArray<TSharedPtr<FJsonValue>> CreatedArr;
	for (const FVFXSagaCreatedEntry& E : CreatedEntries)
	{
		TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetStringField(TEXT("asset_path"), E.AssetPath);
		Obj->SetStringField(TEXT("package_name"), E.PackageName);
		Obj->SetStringField(TEXT("asset_class"), E.AssetClass);
		Obj->SetBoolField(TEXT("saved_to_disk"), E.bSavedToDisk);
		Obj->SetBoolField(TEXT("shared_master_material"), E.bIsSharedMasterMaterial);
		CreatedArr.Add(MakeShared<FJsonValueObject>(Obj));
	}
	Root->SetArrayField(TEXT("created_assets"), CreatedArr);

	TArray<TSharedPtr<FJsonValue>> ReusedArr;
	for (const FString& R : ReusedAssets) ReusedArr.Add(MakeShared<FJsonValueString>(R));
	Root->SetArrayField(TEXT("reused_assets"), ReusedArr);

	Root->SetArrayField(TEXT("skipped_passes"), SkippedPasses);

	TSharedRef<FJsonObject> Comp = MakeShared<FJsonObject>();
	Comp->SetBoolField(TEXT("triggered"), bCompensationTriggered);
	Comp->SetBoolField(TEXT("compensated"), bCompensated);
	TArray<TSharedPtr<FJsonValue>> RemObjs;
	for (const FString& O : RemovedObjects) RemObjs.Add(MakeShared<FJsonValueString>(O));
	Comp->SetArrayField(TEXT("removed_objects"), RemObjs);
	TArray<TSharedPtr<FJsonValue>> RemFiles;
	for (const FString& F : RemovedFiles) RemFiles.Add(MakeShared<FJsonValueString>(F));
	Comp->SetArrayField(TEXT("removed_files"), RemFiles);
	if (!ErrorCode.IsEmpty()) Comp->SetStringField(TEXT("error_code"), ErrorCode);
	if (!ErrorMessage.IsEmpty()) Comp->SetStringField(TEXT("error_message"), ErrorMessage);
	Root->SetObjectField(TEXT("compensation"), Comp);

	return Root;
}

void FVFXSagaJournal::Flush() const
{
	if (JournalPath.IsEmpty()) return;
	FString Text;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
	FJsonSerializer::Serialize(ToJson(), Writer);
	Writer->Close();
	FFileHelper::SaveStringToFile(Text, *JournalPath);
}

bool FVFXForgeManifestIR::ParseAndNormalize(
	const FString& ManifestPath,
	FVFXCanonicalAssetIR& OutIR,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	OutIR = FVFXCanonicalAssetIR();
	OutIR.ManifestPath = ManifestPath;

	TArray<uint8> ManifestBytes;
	if (!FFileHelper::LoadFileToArray(ManifestBytes, *ManifestPath) || ManifestBytes.IsEmpty())
	{
		OutErrorCode = TEXT("MANIFEST_NOT_FOUND");
		OutErrorMessage = FString::Printf(TEXT("Could not read manifest file: %s"), *ManifestPath);
		return false;
	}
	ComputeBytesSha256(ManifestBytes, OutIR.ManifestSha256);

	FString ManifestText;
	FFileHelper::BufferToString(ManifestText, ManifestBytes.GetData(), ManifestBytes.Num());

	TSharedPtr<FJsonObject> ManifestObj;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ManifestText);
	if (!FJsonSerializer::Deserialize(Reader, ManifestObj) || !ManifestObj.IsValid())
	{
		OutErrorCode = TEXT("MANIFEST_PARSE_FAILED");
		OutErrorMessage = TEXT("Manifest file is not valid JSON.");
		return false;
	}

	FString Schema;
	ManifestObj->TryGetStringField(TEXT("schema"), Schema);
	const bool bIsV15 = Schema.Equals(SchemaV15, ESearchCase::CaseSensitive);
	const bool bIsV16 = Schema.Equals(SchemaV16, ESearchCase::CaseSensitive);
	if (!bIsV15 && !bIsV16)
	{
		OutErrorCode = TEXT("UNSUPPORTED_MANIFEST_SCHEMA");
		OutErrorMessage = FString::Printf(
			TEXT("Expected schema '%s' or '%s', got '%s'."), SchemaV15, SchemaV16, *Schema);
		return false;
	}
	OutIR.SourceSchema = Schema;

	// Quality gate enforcement (required on both v1.5 and v1.6)
	const TSharedPtr<FJsonObject>* QualityGatesPtr = nullptr;
	bool bAllGatesPassed = false;
	if (!ManifestObj->TryGetObjectField(TEXT("quality_gates"), QualityGatesPtr)
		|| !QualityGatesPtr || !QualityGatesPtr->IsValid()
		|| !(*QualityGatesPtr)->TryGetBoolField(TEXT("all_gates_passed"), bAllGatesPassed)
		|| !bAllGatesPassed)
	{
		OutErrorCode = TEXT("QUALITY_GATES_FAILED");
		OutErrorMessage = TEXT("Manifest quality_gates.all_gates_passed must be true before Unreal consumption.");
		return false;
	}
	OutIR.bQualityGatesPassed = true;

	// Core asset identity (v1.6 may nest under "core" or sit at root)
	TSharedPtr<FJsonObject> CoreObj = ManifestObj;
	const TSharedPtr<FJsonObject>* CorePtr = nullptr;
	if (bIsV16 && ManifestObj->TryGetObjectField(TEXT("core"), CorePtr) && CorePtr && CorePtr->IsValid())
	{
		CoreObj = *CorePtr;
	}

	if (!CoreObj->TryGetStringField(TEXT("asset_name"), OutIR.RawAssetName) || OutIR.RawAssetName.IsEmpty())
	{
		ManifestObj->TryGetStringField(TEXT("asset_name"), OutIR.RawAssetName);
	}
	if (OutIR.RawAssetName.IsEmpty())
	{
		OutErrorCode = TEXT("INVALID_MANIFEST");
		OutErrorMessage = TEXT("Manifest asset_name is missing or empty.");
		return false;
	}
	OutIR.AssetName = SanitizeAssetToken(OutIR.RawAssetName);
	if (!CoreObj->TryGetStringField(TEXT("source_tool"), OutIR.SourceTool))
	{
		OutIR.SourceTool = bIsV15 ? TEXT("embergen") : TEXT("unknown");
	}
	if (!CoreObj->TryGetStringField(TEXT("carrier"), OutIR.Carrier) || OutIR.Carrier.IsEmpty())
	{
		ManifestObj->TryGetStringField(TEXT("carrier"), OutIR.Carrier);
	}
	if (OutIR.Carrier.IsEmpty())
	{
		OutIR.Carrier = bIsV15 ? TEXT("flipbook") : TEXT("texture_pack");
	}

	const FString ManifestDir = FPaths::GetPath(ManifestPath);

	// Helper to populate FlipbookExt from either v1.5 root or v1.6 flipbook_ext payload
	auto PopulateFlipbookExt = [&](const TSharedPtr<FJsonObject>& FbObj, const TSharedPtr<FJsonObject>& RootObj)
	{
		FVFXFlipbookExtIR& Fb = OutIR.FlipbookExt;
		Fb.bPresent = true;
		FbObj->TryGetStringField(TEXT("version"), Fb.Version);

		const TSharedPtr<FJsonObject>* GridPtr = nullptr;
		if ((FbObj->TryGetObjectField(TEXT("grid"), GridPtr) || RootObj->TryGetObjectField(TEXT("grid"), GridPtr))
			&& GridPtr && GridPtr->IsValid())
		{
			double DCols = 4.0, DRows = 4.0, DFrames = 16.0;
			if ((*GridPtr)->TryGetNumberField(TEXT("cols"), DCols) && DCols >= 1.0) Fb.Cols = static_cast<int32>(DCols);
			if ((*GridPtr)->TryGetNumberField(TEXT("rows"), DRows) && DRows >= 1.0) Fb.Rows = static_cast<int32>(DRows);
			if ((*GridPtr)->TryGetNumberField(TEXT("valid_frames"), DFrames) && DFrames >= 1.0) Fb.ValidFrames = static_cast<int32>(DFrames);
		}
		else
		{
			double DCols = 0.0, DRows = 0.0, DFrames = 0.0;
			if ((FbObj->TryGetNumberField(TEXT("cols"), DCols) || RootObj->TryGetNumberField(TEXT("cols"), DCols)) && DCols >= 1.0)
			{
				Fb.Cols = static_cast<int32>(DCols);
			}
			if ((FbObj->TryGetNumberField(TEXT("rows"), DRows) || RootObj->TryGetNumberField(TEXT("rows"), DRows)) && DRows >= 1.0)
			{
				Fb.Rows = static_cast<int32>(DRows);
			}
			if ((FbObj->TryGetNumberField(TEXT("valid_frames"), DFrames) || RootObj->TryGetNumberField(TEXT("valid_frames"), DFrames)) && DFrames >= 1.0)
			{
				Fb.ValidFrames = static_cast<int32>(DFrames);
			}
			else if (DCols >= 1.0 && DRows >= 1.0)
			{
				Fb.ValidFrames = Fb.Cols * Fb.Rows;
			}
		}

		// Timing & loop semantics
		const TSharedPtr<FJsonObject>* TimingPtr = nullptr;
		if ((FbObj->TryGetObjectField(TEXT("timing"), TimingPtr) || RootObj->TryGetObjectField(TEXT("timing"), TimingPtr))
			&& TimingPtr && TimingPtr->IsValid())
		{
			double Val = 0.0;
			if ((*TimingPtr)->TryGetNumberField(TEXT("playback_cycle_seconds"), Val) && Val > 0.0) Fb.PlaybackCycleSeconds = static_cast<float>(Val);
			if ((*TimingPtr)->TryGetNumberField(TEXT("sample_span_seconds"), Val) && Val > 0.0) Fb.SampleSpanSeconds = static_cast<float>(Val);
			if ((*TimingPtr)->TryGetNumberField(TEXT("sample_fps"), Val) && Val > 0.0) Fb.SampleFps = static_cast<float>(Val);
			if ((*TimingPtr)->HasField(TEXT("loop_period_frames")))
			{
				const TSharedPtr<FJsonValue> LoopVal = (*TimingPtr)->TryGetField(TEXT("loop_period_frames"));
				if (!LoopVal.IsValid() || LoopVal->IsNull())
				{
					Fb.bLoopPlayback = false;
					Fb.LoopPeriodFrames = 0;
				}
				else if (LoopVal->Type == EJson::Number && LoopVal->AsNumber() > 0.0)
				{
					Fb.bLoopPlayback = true;
					Fb.LoopPeriodFrames = static_cast<int32>(LoopVal->AsNumber());
				}
			}
		}
		bool bExplicitLoop = false;
		if (FbObj->TryGetBoolField(TEXT("loop_playback"), bExplicitLoop))
		{
			Fb.bLoopPlayback = bExplicitLoop;
		}

		FString AlphaMode;
		if (FbObj->TryGetStringField(TEXT("alpha_mode"), AlphaMode) || RootObj->TryGetStringField(TEXT("alpha_mode"), AlphaMode))
		{
			if (!AlphaMode.IsEmpty()) Fb.AlphaMode = AlphaMode;
		}

		const TSharedPtr<FJsonObject>* FamPtr = nullptr;
		if ((FbObj->TryGetObjectField(TEXT("material_family_recommendation"), FamPtr) || RootObj->TryGetObjectField(TEXT("material_family_recommendation"), FamPtr))
			&& FamPtr && FamPtr->IsValid())
		{
			FString Tmp;
			if ((*FamPtr)->TryGetStringField(TEXT("material_family"), Tmp) && !Tmp.IsEmpty()) Fb.MaterialFamily = Tmp;
		}
		else
		{
			FString DirectFam;
			if (FbObj->TryGetStringField(TEXT("material_family"), DirectFam) && !DirectFam.IsEmpty()) Fb.MaterialFamily = DirectFam;
		}

		double InsetVal = 0.0;
		const TSharedPtr<FJsonObject>* MipInsetObjPtr = nullptr;
		if ((FbObj->TryGetObjectField(TEXT("mip_safe_inset"), MipInsetObjPtr) || RootObj->TryGetObjectField(TEXT("mip_safe_inset"), MipInsetObjPtr))
			&& MipInsetObjPtr && MipInsetObjPtr->IsValid())
		{
			if ((*MipInsetObjPtr)->TryGetNumberField(TEXT("cell_uv_inset"), InsetVal) && FMath::IsFinite(InsetVal))
			{
				Fb.MipSafeUVInset = static_cast<float>(InsetVal);
				Fb.MipSafeUVInsetUV = FVector2f(Fb.MipSafeUVInset, Fb.MipSafeUVInset);
			}
		}
		else if ((FbObj->TryGetNumberField(TEXT("mip_safe_uv_inset"), InsetVal) || RootObj->TryGetNumberField(TEXT("mip_safe_uv_inset"), InsetVal))
			&& FMath::IsFinite(InsetVal))
		{
			Fb.MipSafeUVInset = static_cast<float>(InsetVal);
			Fb.MipSafeUVInsetUV = FVector2f(Fb.MipSafeUVInset, Fb.MipSafeUVInset);
		}

		// Rectangular 2D per-axis cell UV inset [u, v] (v1.3: supports 8x4 / 4x8 non-square flipbook cells!)
		auto TryReadInsetVec2 = [&](const TSharedPtr<FJsonObject>& Obj, const TCHAR* FieldName) -> bool
		{
			if (!Obj.IsValid()) return false;
			const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
			if (!Obj->TryGetArrayField(FieldName, Arr) || !Arr || Arr->Num() < 2) return false;
			double U = 0.0, V = 0.0;
			if (!(*Arr)[0].IsValid() || !(*Arr)[1].IsValid()
				|| !(*Arr)[0]->TryGetNumber(U) || !(*Arr)[1]->TryGetNumber(V)
				|| !FMath::IsFinite(U) || !FMath::IsFinite(V)
				|| U < 0.0 || U >= 0.45 || V < 0.0 || V >= 0.45)
			{
				return false;
			}
			Fb.MipSafeUVInsetUV = FVector2f(static_cast<float>(U), static_cast<float>(V));
			Fb.MipSafeUVInset = static_cast<float>(U);
			return true;
		};
		if (!(MipInsetObjPtr && MipInsetObjPtr->IsValid() && (TryReadInsetVec2(*MipInsetObjPtr, TEXT("cell_uv_inset_xy")) || TryReadInsetVec2(*MipInsetObjPtr, TEXT("inset_cell_uv")))))
		{
			if (!TryReadInsetVec2(FbObj, TEXT("cell_uv_inset_xy")) && !TryReadInsetVec2(FbObj, TEXT("inset_cell_uv")) && !TryReadInsetVec2(FbObj, TEXT("mip_safe_uv_inset_xy")))
			{
				TryReadInsetVec2(RootObj, TEXT("cell_uv_inset_xy"));
			}
		}

		// Six-point alpha_weighted (prefer measured truth when present!)
		const TSharedPtr<FJsonObject>* SixMapPtr = nullptr;
		if ((FbObj->TryGetObjectField(TEXT("six_point_channel_map"), SixMapPtr) || RootObj->TryGetObjectField(TEXT("six_point_channel_map"), SixMapPtr))
			&& SixMapPtr && SixMapPtr->IsValid())
		{
			Fb.bSixPointPresent = true;
			if (!(*SixMapPtr)->TryGetBoolField(TEXT("alpha_weighted_measured"), Fb.bSixPointAlphaWeighted))
			{
				(*SixMapPtr)->TryGetBoolField(TEXT("alpha_weighted"), Fb.bSixPointAlphaWeighted);
			}
		}
		const TSharedPtr<FJsonObject>* MpQcPtr = nullptr;
		if (RootObj->TryGetObjectField(TEXT("multipass_qc"), MpQcPtr) && MpQcPtr && MpQcPtr->IsValid())
		{
			bool bMeasured = true;
			if ((*MpQcPtr)->TryGetBoolField(TEXT("six_point_alpha_weighted_measured"), bMeasured))
			{
				Fb.bSixPointAlphaWeighted = bMeasured;
			}
		}

		// Motion Vector calibration
		double MvScale = 0.008047;
		if (FbObj->TryGetNumberField(TEXT("motion_vector_scale"), MvScale) && FMath::IsFinite(MvScale))
		{
			Fb.MotionVectorScale = static_cast<float>(MvScale);
		}
		double MvYSign = -1.0;
		if (FbObj->TryGetNumberField(TEXT("motion_vector_y_sign"), MvYSign) && FMath::IsFinite(MvYSign))
		{
			Fb.MotionVectorYSign = static_cast<float>(MvYSign);
		}

		// Cutout & SpriteRenderer handoff (preserving Lead/QC's niagara_apply_batch_template + legacy fallback!)
		const TSharedPtr<FJsonObject>* CutoutSavingPtr = nullptr;
		if (RootObj->TryGetObjectField(TEXT("cutout_4v_vs_8v_overdraw_saving"), CutoutSavingPtr) && CutoutSavingPtr && CutoutSavingPtr->IsValid())
		{
			FString TmpMode;
			if ((*CutoutSavingPtr)->TryGetStringField(TEXT("recommended_bounding_mode"), TmpMode) && !TmpMode.IsEmpty())
			{
				Fb.RecommendedBoundingMode = TmpMode;
			}
		}
		const TSharedPtr<FJsonObject>* HandoffPtr = nullptr;
		if (RootObj->TryGetObjectField(TEXT("vfxforge_handoff"), HandoffPtr) && HandoffPtr && HandoffPtr->IsValid())
		{
			const TSharedPtr<FJsonObject>* BatchContractPtr = nullptr;
			const bool bFoundTemplate = (*HandoffPtr)->TryGetObjectField(TEXT("niagara_apply_batch_template"), BatchContractPtr) && BatchContractPtr && BatchContractPtr->IsValid();
			const bool bFoundLegacy = !bFoundTemplate && (*HandoffPtr)->TryGetObjectField(TEXT("niagara_batch_contract"), BatchContractPtr) && BatchContractPtr && BatchContractPtr->IsValid();
			if (bFoundTemplate || bFoundLegacy)
			{
				const TSharedPtr<FJsonObject>* P2Ptr = nullptr;
				if ((*BatchContractPtr)->TryGetObjectField(TEXT("phase_2_parameters_and_renderers"), P2Ptr) && P2Ptr && P2Ptr->IsValid())
				{
					const TSharedPtr<FJsonObject>* SpritePtr = nullptr;
					if ((*P2Ptr)->TryGetObjectField(TEXT("SpriteRenderer"), SpritePtr) && SpritePtr && SpritePtr->IsValid())
					{
						FString Tmp;
						if ((*SpritePtr)->TryGetStringField(TEXT("BoundingMode"), Tmp) && !Tmp.IsEmpty()) Fb.RecommendedBoundingMode = Tmp;
						if ((*SpritePtr)->TryGetStringField(TEXT("SortMode"), Tmp) && !Tmp.IsEmpty()) Fb.SortMode = Tmp;
						double Th = 0.05;
						if ((*SpritePtr)->TryGetNumberField(TEXT("AlphaThreshold"), Th) && FMath::IsFinite(Th)) Fb.AlphaThreshold = Th;
						if ((*SpritePtr)->TryGetStringField(TEXT("CutoutTexture"), Tmp) && !Tmp.IsEmpty()) Fb.bHasExplicitCutoutTex = true;
					}
				}
			}
		}
		bool bDisableCutout = false;
		if (FbObj->TryGetBoolField(TEXT("disable_cutout"), bDisableCutout))
		{
			Fb.bDisableCutout = bDisableCutout;
		}
	};

	// Helper to populate TextureExt from v1.6 texture_ext payload (supports both flat Gate C and structured Gate D delivery/sampling/normal_encoding)
	auto PopulateTextureExt = [&](const TSharedPtr<FJsonObject>& TexObj)
	{
		FVFXTextureExtIR& Tex = OutIR.TextureExt;
		Tex.bPresent = true;
		TexObj->TryGetStringField(TEXT("version"), Tex.Version);
		TexObj->TryGetStringField(TEXT("representation"), Tex.Representation);
		TexObj->TryGetBoolField(TEXT("seamless"), Tex.bSeamless);
		TexObj->TryGetBoolField(TEXT("directx_normal"), Tex.bDirectXNormal);
		TexObj->TryGetBoolField(TEXT("invert_green"), Tex.bInvertGreenChannel);

		const TSharedPtr<FJsonObject>* SamplingPtr = nullptr;
		if (TexObj->TryGetObjectField(TEXT("sampling"), SamplingPtr) && SamplingPtr && SamplingPtr->IsValid())
		{
			(*SamplingPtr)->TryGetBoolField(TEXT("periodic"), Tex.bSeamless);
			FString AddrU;
			if ((*SamplingPtr)->TryGetStringField(TEXT("address_u"), AddrU) && AddrU.Equals(TEXT("clamp"), ESearchCase::IgnoreCase))
			{
				Tex.bSeamless = false;
			}
		}

		const TSharedPtr<FJsonObject>* NormEncPtr = nullptr;
		if (TexObj->TryGetObjectField(TEXT("normal_encoding"), NormEncPtr) && NormEncPtr && NormEncPtr->IsValid())
		{
			FString Conv;
			if ((*NormEncPtr)->TryGetStringField(TEXT("convention"), Conv))
			{
				Tex.bDirectXNormal = Conv.Equals(TEXT("DirectX"), ESearchCase::IgnoreCase);
			}
			if (!(*NormEncPtr)->TryGetBoolField(TEXT("ue5_flip_green_channel"), Tex.bInvertGreenChannel))
			{
				Tex.bInvertGreenChannel = !Tex.bDirectXNormal;
			}
		}
		else if (!Tex.bDirectXNormal && !TexObj->HasField(TEXT("invert_green")))
		{
			Tex.bInvertGreenChannel = true; // OpenGL normal -> flip green for UE5
		}

		double Val = 1.0;
		if (TexObj->TryGetNumberField(TEXT("uv_tiling"), Val) && FMath::IsFinite(Val)) Tex.DefaultUVTiling = static_cast<float>(Val);
		if (TexObj->TryGetNumberField(TEXT("normal_strength"), Val) && FMath::IsFinite(Val)) Tex.DefaultNormalStrength = static_cast<float>(Val);
		if (TexObj->TryGetNumberField(TEXT("flow_distortion_strength"), Val) && FMath::IsFinite(Val)) Tex.DefaultFlowDistortionStrength = static_cast<float>(Val);
		if (TexObj->TryGetNumberField(TEXT("flow_speed"), Val) && FMath::IsFinite(Val)) Tex.DefaultFlowSpeed = static_cast<float>(Val);

		const TSharedPtr<FJsonObject>* DeliveryPtr = nullptr;
		if (TexObj->TryGetObjectField(TEXT("delivery"), DeliveryPtr) && DeliveryPtr && DeliveryPtr->IsValid())
		{
			(*DeliveryPtr)->TryGetStringField(TEXT("material_recipe"), Tex.MaterialRecipe);
			(*DeliveryPtr)->TryGetStringField(TEXT("precision_policy"), Tex.PrecisionPolicy);
			if ((*DeliveryPtr)->TryGetNumberField(TEXT("max_distortion_strength"), Val) && FMath::IsFinite(Val)) Tex.MaxDistortionStrength = static_cast<float>(Val);
			if ((*DeliveryPtr)->TryGetNumberField(TEXT("flow_speed"), Val) && FMath::IsFinite(Val)) Tex.DefaultFlowSpeed = static_cast<float>(Val);
			if ((*DeliveryPtr)->TryGetNumberField(TEXT("sheen_exponent"), Val) && FMath::IsFinite(Val)) Tex.SheenExponent = static_cast<float>(Val);
			if ((*DeliveryPtr)->TryGetNumberField(TEXT("sheen_intensity"), Val) && FMath::IsFinite(Val)) Tex.SheenIntensity = static_cast<float>(Val);
			if ((*DeliveryPtr)->TryGetNumberField(TEXT("vein_sharpness"), Val) && FMath::IsFinite(Val)) Tex.VeinSharpness = static_cast<float>(Val);
			if ((*DeliveryPtr)->TryGetNumberField(TEXT("emissive_intensity"), Val) && FMath::IsFinite(Val)) Tex.EmissiveIntensity = static_cast<float>(Val);
			const TArray<TSharedPtr<FJsonValue>>* CandsPtr = nullptr;
			if ((*DeliveryPtr)->TryGetArrayField(TEXT("candidate_formats"), CandsPtr) && CandsPtr)
			{
				Tex.CandidateFormats.Reset();
				for (const TSharedPtr<FJsonValue>& V : *CandsPtr)
				{
					if (V.IsValid() && V->Type == EJson::String) Tex.CandidateFormats.Add(V->AsString());
				}
			}
		}

		const TSharedPtr<FJsonObject>* ChObj = nullptr;
		if (TexObj->TryGetObjectField(TEXT("channel_weights"), ChObj) && ChObj && ChObj->IsValid())
		{
			double R = 1.0, G = 0.0, B = 0.0, A = 0.0;
			(*ChObj)->TryGetNumberField(TEXT("r"), R);
			(*ChObj)->TryGetNumberField(TEXT("g"), G);
			(*ChObj)->TryGetNumberField(TEXT("b"), B);
			(*ChObj)->TryGetNumberField(TEXT("a"), A);
			Tex.DefaultChannelWeights = FLinearColor(static_cast<float>(R), static_cast<float>(G), static_cast<float>(B), static_cast<float>(A));
		}
		const TSharedPtr<FJsonObject>* TintObj = nullptr;
		if (TexObj->TryGetObjectField(TEXT("emissive_tint"), TintObj) && TintObj && TintObj->IsValid())
		{
			double R = 1.0, G = 1.0, B = 1.0, A = 1.0;
			(*TintObj)->TryGetNumberField(TEXT("r"), R);
			(*TintObj)->TryGetNumberField(TEXT("g"), G);
			(*TintObj)->TryGetNumberField(TEXT("b"), B);
			(*TintObj)->TryGetNumberField(TEXT("a"), A);
			Tex.DefaultEmissiveTint = FLinearColor(static_cast<float>(R), static_cast<float>(G), static_cast<float>(B), static_cast<float>(A));
		}
	};

	auto ResolveManifestRelPath = [&ManifestDir](const FString& RawPath) -> FString
	{
		if (RawPath.IsEmpty()) return FString();
		FString Full = IFileManager::Get().FileExists(*RawPath)
			? FPaths::ConvertRelativePathToFull(RawPath)
			: (FPaths::IsRelative(RawPath) ? FPaths::ConvertRelativePathToFull(ManifestDir / RawPath) : RawPath);
		FPaths::NormalizeFilename(Full);
		return Full;
	};

	const TSharedPtr<FJsonObject>* RootGtPtr = nullptr;
	if (ManifestObj->TryGetObjectField(TEXT("ground_truth"), RootGtPtr) && RootGtPtr && RootGtPtr->IsValid())
	{
		FString GtRel;
		if ((*RootGtPtr)->TryGetStringField(TEXT("path"), GtRel) && !GtRel.IsEmpty())
		{
			OutIR.GroundTruthJsonPath = ResolveManifestRelPath(GtRel);
		}
	}

	auto ReadVec3Field = [](const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key, FVector& OutV) -> bool
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!Obj.IsValid() || !Obj->TryGetArrayField(Key, Arr) || !Arr || Arr->Num() < 3) return false;
		OutV = FVector((*Arr)[0]->AsNumber(), (*Arr)[1]->AsNumber(), (*Arr)[2]->AsNumber());
		return true;
	};

	auto PopulateGeometryExt = [&](const TSharedPtr<FJsonObject>& GeoObj) -> bool
	{
		FVFXGeometryExtIR& Geo = OutIR.GeometryExt;
		Geo.bPresent = true;
		GeoObj->TryGetStringField(TEXT("version"), Geo.Version);
		const TArray<TSharedPtr<FJsonValue>>* MeshArr = nullptr;
		if (!GeoObj->TryGetArrayField(TEXT("meshes"), MeshArr) || !MeshArr || MeshArr->IsEmpty())
		{
			OutErrorCode = TEXT("GEOMETRY_EXT_EMPTY");
			OutErrorMessage = TEXT("geometry_ext.meshes array is missing or empty.");
			return false;
		}
		for (const TSharedPtr<FJsonValue>& MVal : *MeshArr)
		{
			if (!MVal.IsValid() || MVal->Type != EJson::Object) continue;
			const TSharedPtr<FJsonObject> MObj = MVal->AsObject();
			FVFXGeometryMeshIR M;
			MObj->TryGetStringField(TEXT("id"), M.Id);
			MObj->TryGetStringField(TEXT("role"), M.Role);
			MObj->TryGetStringField(TEXT("format"), M.Format);
			FString RawMeshPath;
			MObj->TryGetStringField(TEXT("path"), RawMeshPath);
			M.DiskPath = ResolveManifestRelPath(RawMeshPath);
			if (M.DiskPath.IsEmpty() || !IFileManager::Get().FileExists(*M.DiskPath))
			{
				OutErrorCode = TEXT("MESH_FILE_NOT_FOUND");
				OutErrorMessage = FString::Printf(TEXT("Mesh '%s' file not found: %s"), *M.Id, *M.DiskPath);
				return false;
			}
			TArray<uint8> MeshBytes;
			if (!FFileHelper::LoadFileToArray(MeshBytes, *M.DiskPath) || MeshBytes.IsEmpty()
				|| !ComputeBytesSha256(MeshBytes, M.ComputedSha256))
			{
				OutErrorCode = TEXT("MESH_FILE_READ_FAILED");
				OutErrorMessage = FString::Printf(TEXT("Could not read/hash mesh '%s': %s"), *M.Id, *M.DiskPath);
				return false;
			}
			if (MObj->TryGetStringField(TEXT("sha256"), M.ExpectedSha256) && !M.ExpectedSha256.IsEmpty()
				&& !M.ExpectedSha256.Equals(M.ComputedSha256, ESearchCase::IgnoreCase))
			{
				OutErrorCode = TEXT("CHECKSUM_MISMATCH");
				OutErrorMessage = FString::Printf(TEXT("Mesh '%s' SHA-256 mismatch."), *M.Id);
				return false;
			}
			double Num = 0.0;
			if (MObj->TryGetNumberField(TEXT("expected_triangles"), Num)) M.ExpectedTriangles = static_cast<int32>(Num);
			if (MObj->TryGetNumberField(TEXT("expected_material_slots"), Num)) M.ExpectedMaterialSlots = static_cast<int32>(Num);
			if (MObj->TryGetNumberField(TEXT("min_uv_channels"), Num)) M.MinUVChannels = static_cast<int32>(Num);
			if (MObj->TryGetNumberField(TEXT("expected_bone_count"), Num)) M.ExpectedBoneCount = static_cast<int32>(Num);
			if (MObj->TryGetNumberField(TEXT("expected_anim_frames"), Num)) M.ExpectedAnimFrames = static_cast<int32>(Num);

			const TSharedPtr<FJsonObject>* ReqPtr = nullptr;
			if (MObj->TryGetObjectField(TEXT("mesh_requirements"), ReqPtr) && ReqPtr && ReqPtr->IsValid())
			{
				(*ReqPtr)->TryGetBoolField(TEXT("full_precision_uvs"), M.bFullPrecisionUVs);
				(*ReqPtr)->TryGetBoolField(TEXT("high_precision_tangents"), M.bHighPrecisionTangents);
				(*ReqPtr)->TryGetBoolField(TEXT("nanite"), M.bNanite);
				(*ReqPtr)->TryGetBoolField(TEXT("generate_lightmap_uvs"), M.bGenerateLightmapUVs);
				(*ReqPtr)->TryGetBoolField(TEXT("remove_degenerates"), M.bRemoveDegenerates);
				(*ReqPtr)->TryGetBoolField(TEXT("pivot_centered_local"), M.bPivotCenteredLocal);
			}
			const TSharedPtr<FJsonObject>* BndPtr = nullptr;
			if (MObj->TryGetObjectField(TEXT("bounds"), BndPtr) && BndPtr && BndPtr->IsValid())
			{
				(*BndPtr)->TryGetStringField(TEXT("encoding"), M.BoundsEncoding);
				(*BndPtr)->TryGetBoolField(TEXT("allow_automatic_mutation"), M.bAllowAutomaticBoundsMutation);
				ReadVec3Field(*BndPtr, TEXT("expected_origin_cm"), M.ExpectedOriginCm);
				ReadVec3Field(*BndPtr, TEXT("expected_extent_cm"), M.ExpectedExtentCm);
			}
			const TSharedPtr<FJsonObject>* CoordPtr = nullptr;
			if (MObj->TryGetObjectField(TEXT("coordinate_conversion"), CoordPtr) && CoordPtr && CoordPtr->IsValid())
			{
				(*CoordPtr)->TryGetStringField(TEXT("owner"), M.CoordOwner);
				(*CoordPtr)->TryGetBoolField(TEXT("additional_conversion"), M.bAdditionalConversion);
			}
			Geo.Meshes.Add(MoveTemp(M));
		}
		return !Geo.Meshes.IsEmpty();
	};

	auto PopulateVatExt = [&](const TSharedPtr<FJsonObject>& VatObj)
	{
		FVFXVATExtIR& Vat = OutIR.VatExt;
		Vat.bPresent = true;
		VatObj->TryGetStringField(TEXT("version"), Vat.Version);
		VatObj->TryGetStringField(TEXT("id"), Vat.Id);
		VatObj->TryGetStringField(TEXT("mode"), Vat.Mode);
		VatObj->TryGetStringField(TEXT("mesh_ref"), Vat.MeshRef);
		VatObj->TryGetStringField(TEXT("position_ref"), Vat.PositionRef);
		VatObj->TryGetStringField(TEXT("rotation_ref"), Vat.RotationRef);
		VatObj->TryGetStringField(TEXT("lookup_ref"), Vat.LookupRef);
		VatObj->TryGetStringField(TEXT("pivot_accuracy"), Vat.PivotAccuracy);
		VatObj->TryGetBoolField(TEXT("support_real_time_instancing"), Vat.bSupportInstancing);

		const TSharedPtr<FJsonObject>* TwoPassPtr = nullptr;
		if (VatObj->TryGetObjectField(TEXT("two_pass_transaction"), TwoPassPtr) && TwoPassPtr && TwoPassPtr->IsValid())
		{
			Vat.bHasTwoPassTransaction = true;
			(*TwoPassPtr)->TryGetStringField(TEXT("pass1_generation_id"), Vat.Pass1GenerationId);
			(*TwoPassPtr)->TryGetStringField(TEXT("pass2_generation_id"), Vat.Pass2GenerationId);
			(*TwoPassPtr)->TryGetStringField(TEXT("sim_cache_sha256"), Vat.SimCacheSha256);
			(*TwoPassPtr)->TryGetStringField(TEXT("settings_sha256"), Vat.SettingsSha256);
			(*TwoPassPtr)->TryGetStringField(TEXT("lookup_sha256"), Vat.LookupSha256);
			(*TwoPassPtr)->TryGetStringField(TEXT("pos_sha256"), Vat.PosSha256);
			(*TwoPassPtr)->TryGetStringField(TEXT("rot_sha256"), Vat.RotSha256);
		}

		FString RtRel, GtRel;
		if (VatObj->TryGetStringField(TEXT("realtime_data_json"), RtRel) && !RtRel.IsEmpty())
		{
			Vat.RealtimeDataJsonPath = ResolveManifestRelPath(RtRel);
		}
		if (VatObj->TryGetStringField(TEXT("ground_truth_json"), GtRel) && !GtRel.IsEmpty())
		{
			Vat.GroundTruthJsonPath = ResolveManifestRelPath(GtRel);
			if (OutIR.GroundTruthJsonPath.IsEmpty()) OutIR.GroundTruthJsonPath = Vat.GroundTruthJsonPath;
		}
		const TSharedPtr<FJsonObject>* DecPtr = nullptr;
		if (VatObj->TryGetObjectField(TEXT("decoder"), DecPtr) && DecPtr && DecPtr->IsValid())
		{
			(*DecPtr)->TryGetStringField(TEXT("provider"), Vat.DecoderProvider);
			(*DecPtr)->TryGetStringField(TEXT("exporter_version"), Vat.ExporterVersion);
			(*DecPtr)->TryGetStringField(TEXT("labs_version"), Vat.LabsVersion);
			(*DecPtr)->TryGetStringField(TEXT("hda_sha256"), Vat.HdaSha256);
			(*DecPtr)->TryGetStringField(TEXT("runtime_function_path"), Vat.RuntimeFunctionPath);
			(*DecPtr)->TryGetStringField(TEXT("runtime_function_sha256"), Vat.RuntimeFunctionSha256);
		}
		const TSharedPtr<FJsonObject>* TlPtr = nullptr;
		if (VatObj->TryGetObjectField(TEXT("timeline"), TlPtr) && TlPtr && TlPtr->IsValid())
		{
			double V = 0.0;
			if ((*TlPtr)->TryGetNumberField(TEXT("source_start_frame"), V)) Vat.SourceStartFrame = static_cast<int32>(V);
			if ((*TlPtr)->TryGetNumberField(TEXT("source_end_frame"), V)) Vat.SourceEndFrame = static_cast<int32>(V);
			if ((*TlPtr)->TryGetNumberField(TEXT("sample_count"), V)) Vat.SampleCount = static_cast<int32>(V);
			if ((*TlPtr)->TryGetNumberField(TEXT("sample_fps"), V) && V > 0.0) Vat.SampleFps = static_cast<float>(V);
			(*TlPtr)->TryGetStringField(TEXT("playback_mode"), Vat.PlaybackMode);
		}
		const TSharedPtr<FJsonObject>* IntPtr = nullptr;
		if (VatObj->TryGetObjectField(TEXT("interpolation"), IntPtr) && IntPtr && IntPtr->IsValid())
		{
			(*IntPtr)->TryGetStringField(TEXT("rotation"), Vat.RotationInterpolation);
		}
		// Parse SideFX Labs realtime_data bounds if present
		const TArray<TSharedPtr<FJsonValue>>* RtArr = nullptr;
		if (VatObj->TryGetArrayField(TEXT("realtime_data"), RtArr) && RtArr && !RtArr->IsEmpty()
			&& (*RtArr)[0].IsValid() && (*RtArr)[0]->Type == EJson::Object)
		{
			const TSharedPtr<FJsonObject> RObj = (*RtArr)[0]->AsObject();
			double MinX = 0, MinY = 0, MinZ = 0, MaxX = 0, MaxY = 0, MaxZ = 0;
			if (RObj->TryGetNumberField(TEXT("Bound Min X"), MinX) && RObj->TryGetNumberField(TEXT("Bound Max X"), MaxX)
				&& RObj->TryGetNumberField(TEXT("Bound Min Y"), MinY) && RObj->TryGetNumberField(TEXT("Bound Max Y"), MaxY)
				&& RObj->TryGetNumberField(TEXT("Bound Min Z"), MinZ) && RObj->TryGetNumberField(TEXT("Bound Max Z"), MaxZ))
			{
				Vat.BoundMinCm = FVector(MinX, MinY, MinZ);
				Vat.BoundMaxCm = FVector(MaxX, MaxY, MaxZ);
				Vat.bHasRealtimeBounds = true;
			}
		}
	};

	auto PopulatePointCacheExt = [&](const TSharedPtr<FJsonObject>& PcObj)
	{
		FVFXPointCacheExtIR& Pc = OutIR.PointCacheExt;
		Pc.bPresent = true;
		PcObj->TryGetStringField(TEXT("version"), Pc.Version);
		PcObj->TryGetStringField(TEXT("id"), Pc.Id);
		PcObj->TryGetStringField(TEXT("encoding"), Pc.Encoding);
		double V = 0.0;
		if (PcObj->TryGetNumberField(TEXT("unique_particle_count"), V)) Pc.UniqueParticleCount = static_cast<int32>(V);
		if (PcObj->TryGetNumberField(TEXT("frame_count"), V)) Pc.FrameCount = static_cast<int32>(V);
		if (PcObj->TryGetNumberField(TEXT("fps"), V) && V > 0.0) Pc.Fps = static_cast<float>(V);
		if (PcObj->TryGetNumberField(TEXT("start_frame"), V)) Pc.StartFrame = static_cast<int32>(V);
		if (PcObj->TryGetNumberField(TEXT("end_frame"), V)) Pc.EndFrame = static_cast<int32>(V);
		if (PcObj->TryGetNumberField(TEXT("max_sparse_source_id"), V)) Pc.MaxSparseSourceId = static_cast<int64>(V);
		PcObj->TryGetBoolField(TEXT("dense_id_remap_applied"), Pc.bDenseIdRemapApplied);
		PcObj->TryGetStringField(TEXT("playback_ownership"), Pc.PlaybackOwnership);
		PcObj->TryGetBoolField(TEXT("authoritative_position_write"), Pc.bAuthoritativePositionWrite);
		PcObj->TryGetBoolField(TEXT("velocity_solver_integration"), Pc.bVelocitySolverIntegration);
		PcObj->TryGetStringField(TEXT("pos_life_ref"), Pc.PosLifeRef);
		PcObj->TryGetStringField(TEXT("vel_scale_ref"), Pc.VelScaleRef);
		PcObj->TryGetStringField(TEXT("orient_ref"), Pc.OrientRef);
		FString GtRel;
		if (PcObj->TryGetStringField(TEXT("ground_truth_json"), GtRel) && !GtRel.IsEmpty())
		{
			Pc.GroundTruthJsonPath = ResolveManifestRelPath(GtRel);
			if (OutIR.GroundTruthJsonPath.IsEmpty()) OutIR.GroundTruthJsonPath = Pc.GroundTruthJsonPath;
		}
	};

	auto ReadVec3Array = [](const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key, TArray<FVector>& OutVecs)
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!Obj.IsValid() || !Obj->TryGetArrayField(Key, Arr) || !Arr) return;
		OutVecs.Reserve(Arr->Num());
		for (const TSharedPtr<FJsonValue>& Val : *Arr)
		{
			if (Val.IsValid() && Val->Type == EJson::Array)
			{
				const TArray<TSharedPtr<FJsonValue>>& Inner = Val->AsArray();
				if (Inner.Num() >= 3)
				{
					OutVecs.Add(FVector(Inner[0]->AsNumber(), Inner[1]->AsNumber(), Inner[2]->AsNumber()));
				}
			}
		}
	};

	auto PopulateSplineExt = [&](const TSharedPtr<FJsonObject>& SpObj) -> bool
	{
		FVFXSplineExtIR& Sp = OutIR.SplineExt;
		Sp.bPresent = true;
		SpObj->TryGetStringField(TEXT("version"), Sp.Version);
		SpObj->TryGetStringField(TEXT("id"), Sp.Id);
		SpObj->TryGetStringField(TEXT("parameterization"), Sp.Parameterization);
		SpObj->TryGetStringField(TEXT("orientation_frame"), Sp.OrientationFrame);
		FString GtRel;
		if (SpObj->TryGetStringField(TEXT("ground_truth_json"), GtRel) && !GtRel.IsEmpty())
		{
			Sp.GroundTruthJsonPath = ResolveManifestRelPath(GtRel);
			if (OutIR.GroundTruthJsonPath.IsEmpty()) OutIR.GroundTruthJsonPath = Sp.GroundTruthJsonPath;
		}
		const TArray<TSharedPtr<FJsonValue>>* CurveArr = nullptr;
		if (!SpObj->TryGetArrayField(TEXT("curves"), CurveArr) || !CurveArr || CurveArr->IsEmpty())
		{
			OutErrorCode = TEXT("SPLINE_EXT_EMPTY");
			OutErrorMessage = TEXT("spline_ext.curves array is missing or empty.");
			return false;
		}
		for (const TSharedPtr<FJsonValue>& CVal : *CurveArr)
		{
			if (!CVal.IsValid() || CVal->Type != EJson::Object) continue;
			const TSharedPtr<FJsonObject> CObj = CVal->AsObject();
			FVFXSplineCurveIR C;
			CObj->TryGetStringField(TEXT("name"), C.Name);
			CObj->TryGetBoolField(TEXT("closed"), C.bClosed);
			double V = 0.0;
			if (CObj->TryGetNumberField(TEXT("control_point_count"), V)) C.ControlPointCount = static_cast<int32>(V);
			if (CObj->TryGetNumberField(TEXT("total_arc_length_cm"), V)) C.TotalArcLengthCm = V;
			if (CObj->TryGetNumberField(TEXT("segment_length_ratio_max_to_min"), V)) C.SegmentLengthRatioMaxToMin = V;
			ReadVec3Array(CObj, TEXT("control_points_ue_cm"), C.ControlPointsUeCm);
			ReadVec3Array(CObj, TEXT("tangents_ue"), C.TangentsUe);
			ReadVec3Array(CObj, TEXT("normals_ue"), C.NormalsUe);
			ReadVec3Array(CObj, TEXT("binormals_ue"), C.BinormalsUe);
			if (C.ControlPointCount <= 0) C.ControlPointCount = C.ControlPointsUeCm.Num();
			Sp.Curves.Add(MoveTemp(C));
		}
		return !Sp.Curves.IsEmpty();
	};

	auto PopulateVectorFieldExt = [&](const TSharedPtr<FJsonObject>& VfObj) -> bool
	{
		FVFXVectorFieldExtIR& Vf = OutIR.VectorFieldExt;
		Vf.bPresent = true;
		VfObj->TryGetStringField(TEXT("version"), Vf.Version);
		VfObj->TryGetStringField(TEXT("id"), Vf.Id);
		VfObj->TryGetStringField(TEXT("format"), Vf.Format);
		VfObj->TryGetStringField(TEXT("field_semantics"), Vf.FieldSemantics);
		VfObj->TryGetStringField(TEXT("space"), Vf.Space);
		VfObj->TryGetBoolField(TEXT("has_signed_negative_vectors"), Vf.bHasSignedNegativeVectors);

		FString RawPath;
		VfObj->TryGetStringField(TEXT("path"), RawPath);
		Vf.DiskPath = ResolveManifestRelPath(RawPath);
		if (Vf.DiskPath.IsEmpty() || !IFileManager::Get().FileExists(*Vf.DiskPath))
		{
			OutErrorCode = TEXT("VECTOR_FIELD_FILE_NOT_FOUND");
			OutErrorMessage = FString::Printf(TEXT("Vector field file not found: %s"), *Vf.DiskPath);
			return false;
		}
		TArray<uint8> VfBytes;
		if (!FFileHelper::LoadFileToArray(VfBytes, *Vf.DiskPath) || VfBytes.IsEmpty()
			|| !ComputeBytesSha256(VfBytes, Vf.ComputedSha256))
		{
			OutErrorCode = TEXT("VECTOR_FIELD_READ_FAILED");
			OutErrorMessage = FString::Printf(TEXT("Could not read/hash vector field: %s"), *Vf.DiskPath);
			return false;
		}
		if (VfObj->TryGetStringField(TEXT("sha256"), Vf.ExpectedSha256) && !Vf.ExpectedSha256.IsEmpty()
			&& !Vf.ExpectedSha256.Equals(Vf.ComputedSha256, ESearchCase::IgnoreCase))
		{
			OutErrorCode = TEXT("CHECKSUM_MISMATCH");
			OutErrorMessage = FString::Printf(TEXT("Vector field '%s' SHA-256 mismatch."), *Vf.Id);
			return false;
		}
		const TArray<TSharedPtr<FJsonValue>>* DimsArr = nullptr;
		if (VfObj->TryGetArrayField(TEXT("dimensions_xyz"), DimsArr) && DimsArr && DimsArr->Num() >= 3)
		{
			Vf.DimensionsXYZ = FIntVector(
				static_cast<int32>((*DimsArr)[0]->AsNumber()),
				static_cast<int32>((*DimsArr)[1]->AsNumber()),
				static_cast<int32>((*DimsArr)[2]->AsNumber()));
		}
		ReadVec3Field(VfObj, TEXT("bounds_min_ue_cm"), Vf.BoundsMinUeCm);
		ReadVec3Field(VfObj, TEXT("bounds_max_ue_cm"), Vf.BoundsMaxUeCm);
		FString GtRel;
		if (VfObj->TryGetStringField(TEXT("ground_truth_json"), GtRel) && !GtRel.IsEmpty())
		{
			Vf.GroundTruthJsonPath = ResolveManifestRelPath(GtRel);
			if (OutIR.GroundTruthJsonPath.IsEmpty()) OutIR.GroundTruthJsonPath = Vf.GroundTruthJsonPath;
		}
		return true;
	};

	auto PopulateVdbExt = [&](const TSharedPtr<FJsonObject>& VdbObj) -> bool
	{
		FVFXVdbExtIR& Vdb = OutIR.VdbExt;
		Vdb.bPresent = true;
		VdbObj->TryGetStringField(TEXT("version"), Vdb.Version);
		VdbObj->TryGetStringField(TEXT("id"), Vdb.Id);
		VdbObj->TryGetStringField(TEXT("density_grid"), Vdb.DensityGrid);
		VdbObj->TryGetStringField(TEXT("temperature_grid"), Vdb.TemperatureGrid);

		FString RawPath;
		if (!VdbObj->TryGetStringField(TEXT("vdb_path"), RawPath) || RawPath.IsEmpty())
		{
			VdbObj->TryGetStringField(TEXT("path"), RawPath);
		}
		Vdb.VdbDiskPath = ResolveManifestRelPath(RawPath);
		if (Vdb.VdbDiskPath.IsEmpty() || !IFileManager::Get().FileExists(*Vdb.VdbDiskPath))
		{
			OutErrorCode = TEXT("VDB_FILE_NOT_FOUND");
			OutErrorMessage = FString::Printf(TEXT("VDB file not found: %s"), *Vdb.VdbDiskPath);
			return false;
		}
		TArray<uint8> VdbBytes;
		if (!FFileHelper::LoadFileToArray(VdbBytes, *Vdb.VdbDiskPath) || VdbBytes.IsEmpty()
			|| !ComputeBytesSha256(VdbBytes, Vdb.ComputedSha256))
		{
			OutErrorCode = TEXT("VDB_FILE_READ_FAILED");
			OutErrorMessage = FString::Printf(TEXT("Could not read/hash VDB file: %s"), *Vdb.VdbDiskPath);
			return false;
		}
		if (VdbObj->TryGetStringField(TEXT("sha256"), Vdb.ExpectedSha256) && !Vdb.ExpectedSha256.IsEmpty()
			&& !Vdb.ExpectedSha256.Equals(Vdb.ComputedSha256, ESearchCase::IgnoreCase))
		{
			OutErrorCode = TEXT("CHECKSUM_MISMATCH");
			OutErrorMessage = FString::Printf(TEXT("VDB '%s' SHA-256 mismatch."), *Vdb.VdbDiskPath);
			return false;
		}

		double Val = 0.0;
		if (VdbObj->TryGetNumberField(TEXT("expected_frames"), Val) && Val >= 1.0) Vdb.ExpectedFrames = static_cast<int32>(Val);
		if (VdbObj->TryGetNumberField(TEXT("sample_fps"), Val) && Val > 0.0) Vdb.SampleFps = static_cast<float>(Val);
		if (VdbObj->TryGetNumberField(TEXT("density_scale"), Val) && FMath::IsFinite(Val) && Val > 0.0) Vdb.DensityScale = static_cast<float>(Val);
		if (VdbObj->TryGetNumberField(TEXT("emissive_intensity"), Val) && FMath::IsFinite(Val) && Val >= 0.0) Vdb.EmissiveIntensity = static_cast<float>(Val);
		const TSharedPtr<FJsonObject>* TintObj = nullptr;
		if (VdbObj->TryGetObjectField(TEXT("emissive_tint"), TintObj) && TintObj && TintObj->IsValid())
		{
			double R = 1.0, G = 0.28, B = 0.04, A = 1.0;
			(*TintObj)->TryGetNumberField(TEXT("r"), R);
			(*TintObj)->TryGetNumberField(TEXT("g"), G);
			(*TintObj)->TryGetNumberField(TEXT("b"), B);
			(*TintObj)->TryGetNumberField(TEXT("a"), A);
			Vdb.EmissiveTint = FLinearColor(static_cast<float>(R), static_cast<float>(G), static_cast<float>(B), static_cast<float>(A));
		}
		return true;
	};

	if (bIsV15)
	{
		if (!OutIR.Carrier.Equals(TEXT("flipbook"), ESearchCase::IgnoreCase)
			&& !OutIR.Carrier.Equals(TEXT("exr_sequence"), ESearchCase::IgnoreCase))
		{
			OutErrorCode = TEXT("UNSUPPORTED_CARRIER");
			OutErrorMessage = FString::Printf(TEXT("v1.5 legacy adapter handles flipbook/exr_sequence carriers; got '%s'."), *OutIR.Carrier);
			return false;
		}
		PopulateFlipbookExt(ManifestObj, ManifestObj);
	}
	else
	{
		// v1.6 Extension Negotiation (supports "extensions" object map: { "<ext_name>": { "version": "1.0", "required": true/false, ... } })
		const TSharedPtr<FJsonObject>* ExtMapPtr = nullptr;
		if (ManifestObj->TryGetObjectField(TEXT("extensions"), ExtMapPtr) && ExtMapPtr && ExtMapPtr->IsValid())
		{
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*ExtMapPtr)->Values)
			{
				const FString& ExtName = Pair.Key;
				if (!Pair.Value.IsValid() || Pair.Value->Type != EJson::Object) continue;
				const TSharedPtr<FJsonObject> ExtObj = Pair.Value->AsObject();

				bool bRequired = true;
				ExtObj->TryGetBoolField(TEXT("required"), bRequired);
				const TSharedPtr<FJsonObject>* PayloadPtr = nullptr;
				const TSharedPtr<FJsonObject> EffectiveExtObj =
					(ExtObj->TryGetObjectField(TEXT("payload"), PayloadPtr) && PayloadPtr && PayloadPtr->IsValid())
					? *PayloadPtr
					: ExtObj;

				if (ExtName.Equals(TEXT("flipbook_ext"), ESearchCase::IgnoreCase))
				{
					PopulateFlipbookExt(EffectiveExtObj, ManifestObj);
					ExtObj->TryGetStringField(TEXT("version"), OutIR.FlipbookExt.Version);
				}
				else if (ExtName.Equals(TEXT("texture_ext"), ESearchCase::IgnoreCase))
				{
					PopulateTextureExt(EffectiveExtObj);
					ExtObj->TryGetStringField(TEXT("version"), OutIR.TextureExt.Version);
				}
				else if (ExtName.Equals(TEXT("geometry_ext"), ESearchCase::IgnoreCase))
				{
					if (!PopulateGeometryExt(EffectiveExtObj))
					{
						return false;
					}
					ExtObj->TryGetStringField(TEXT("version"), OutIR.GeometryExt.Version);
				}
				else if (ExtName.Equals(TEXT("vat_ext"), ESearchCase::IgnoreCase))
				{
					PopulateVatExt(EffectiveExtObj);
					ExtObj->TryGetStringField(TEXT("version"), OutIR.VatExt.Version);
				}
				else if (ExtName.Equals(TEXT("point_cache_ext"), ESearchCase::IgnoreCase))
				{
					PopulatePointCacheExt(EffectiveExtObj);
					ExtObj->TryGetStringField(TEXT("version"), OutIR.PointCacheExt.Version);
				}
				else if (ExtName.Equals(TEXT("spline_ext"), ESearchCase::IgnoreCase))
				{
					if (!PopulateSplineExt(EffectiveExtObj))
					{
						return false;
					}
					ExtObj->TryGetStringField(TEXT("version"), OutIR.SplineExt.Version);
				}
				else if (ExtName.Equals(TEXT("vector_field_ext"), ESearchCase::IgnoreCase))
				{
					if (!PopulateVectorFieldExt(EffectiveExtObj))
					{
						return false;
					}
					ExtObj->TryGetStringField(TEXT("version"), OutIR.VectorFieldExt.Version);
				}
				else if (ExtName.Equals(TEXT("vdb_ext"), ESearchCase::IgnoreCase))
				{
					if (!PopulateVdbExt(EffectiveExtObj))
					{
						return false;
					}
					ExtObj->TryGetStringField(TEXT("version"), OutIR.VdbExt.Version);
				}
				else
				{
					if (bRequired)
					{
						OutErrorCode = TEXT("UNSUPPORTED_REQUIRED_EXTENSION");
						OutErrorMessage = FString::Printf(
							TEXT("Manifest requires unsupported extension '%s'. Consumer supports: flipbook_ext, texture_ext, geometry_ext, vat_ext, point_cache_ext, spline_ext, vector_field_ext, vdb_ext v1.0."),
							*ExtName);
						return false;
					}
					OutIR.IgnoredOptionalExtensions.Add(ExtName);
				}
			}
		}

		// If v1.6 had no explicit extension block, infer from carrier cleanly
		if (!OutIR.FlipbookExt.bPresent && !OutIR.TextureExt.bPresent && !OutIR.GeometryExt.bPresent && !OutIR.VatExt.bPresent
			&& !OutIR.PointCacheExt.bPresent && !OutIR.SplineExt.bPresent && !OutIR.VectorFieldExt.bPresent && !OutIR.VdbExt.bPresent)
		{
			if (OutIR.Carrier.Equals(TEXT("flipbook"), ESearchCase::IgnoreCase))
			{
				PopulateFlipbookExt(ManifestObj, ManifestObj);
			}
			else
			{
				PopulateTextureExt(ManifestObj);
			}
		}
	}

	// Parse passes array (pure static/skeletal geometry, spline_ext, and vector_field_ext may legitimately have 0 texture passes)
	const TArray<TSharedPtr<FJsonValue>>* PassesArray = nullptr;
	if (!ManifestObj->TryGetArrayField(TEXT("passes"), PassesArray) || !PassesArray || PassesArray->IsEmpty())
	{
		ManifestObj->TryGetArrayField(TEXT("artifacts"), PassesArray);
	}
	const bool bPassesOptional = (OutIR.GeometryExt.bPresent && !OutIR.VatExt.bPresent && !OutIR.FlipbookExt.bPresent && !OutIR.TextureExt.bPresent)
		|| OutIR.SplineExt.bPresent
		|| OutIR.VectorFieldExt.bPresent
		|| OutIR.VdbExt.bPresent;
	if (!PassesArray || PassesArray->IsEmpty())
	{
		if (bPassesOptional)
		{
			return true;
		}
		OutErrorCode = TEXT("NO_PASSES_IN_MANIFEST");
		OutErrorMessage = TEXT("Manifest passes/artifacts array is missing or empty.");
		return false;
	}

	const bool bDefaultSeamless = OutIR.TextureExt.bPresent ? OutIR.TextureExt.bSeamless : false;
	const bool bDefaultFlipGreen = OutIR.TextureExt.bPresent ? OutIR.TextureExt.bInvertGreenChannel : false;
	if (!ParsePassesArray(*PassesArray, ManifestDir, bDefaultSeamless, bDefaultFlipGreen, OutIR, OutErrorCode, OutErrorMessage))
	{
		return false;
	}

	if (OutIR.ActivePasses.IsEmpty() && !bPassesOptional)
	{
		OutErrorCode = TEXT("NO_IMPORTABLE_PASSES");
		OutErrorMessage = TEXT("All manifest passes had import_to_unreal=false.");
		return false;
	}

	return true;
}
