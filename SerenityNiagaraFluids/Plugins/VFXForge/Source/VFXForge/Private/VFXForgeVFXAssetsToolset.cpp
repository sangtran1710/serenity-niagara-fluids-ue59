#include "VFXForgeVFXAssetsToolset.h"
#include "VFXForgeManifestConsumer.h"
#include "VFXForgeRenderVerifier.h"
#include "VFXForgeTextureFidelityVerifier.h"

#include "VFXForgeMcpSettings.h"
#include "VFXForgeMcpServer.h"
#include "ForgeSourceLink.h"
#include "SourceArt/VFXForgeSourceArtJobs.h"
#include "SourceArt/VFXForgeSourceArtDesigner.h"
#include "SourceArt/VFXForgeHoudiniSource.h"

#include "AssetImportTask.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "Components/HeterogeneousVolumeComponent.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/Texture2D.h"
#include "EditorFramework/AssetImportData.h"
#include "Factories/MaterialFactoryNew.h"
#include "Factories/TextureFactory.h"
#include "FileHelpers.h"
#include "GenericPlatform/GenericPlatformMisc.h"
#include "HAL/FileManager.h"
#include "IAssetTools.h"
#include "IImageWrapperModule.h"
#include "ImageCore.h"
#include "Materials/Material.h"
#include "MaterialEditingLibrary.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionParticleSubUV.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSparseVolumeTextureSample.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialInterface.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "Modules/ModuleManager.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraSystem.h"
#include "OpenVDBImportOptions.h"
#include "PixelFormat.h"
#include "IPlatformCrypto.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "SparseVolumeTexture/SparseVolumeTexture.h"
#include "SparseVolumeTextureFactory.h"
#include "UObject/MetaData.h"
#include "UObject/Package.h"

namespace
{
constexpr TCHAR ToolsetName[] = TEXT("VFXAssets");

TSharedRef<FJsonObject> MakeVFXAssetsError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), false);
	Result->SetStringField(TEXT("error_code"), Code);
	Result->SetStringField(TEXT("error_message"), Message);
	return Result;
}

TSharedRef<FJsonObject> StringProp(const FString& Description)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("string"));
	Property->SetStringField(TEXT("description"), Description);
	return Property;
}

TSharedRef<FJsonObject> NumberProp(const FString& Description)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("number"));
	Property->SetStringField(TEXT("description"), Description);
	return Property;
}

TSharedRef<FJsonObject> BoolProp(const FString& Description)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("boolean"));
	Property->SetStringField(TEXT("description"), Description);
	return Property;
}

bool ParseVFXTextureCompression(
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

FString DescribeVFXTextureCompression(TextureCompressionSettings Setting)
{
	switch (Setting)
	{
	case TC_Default: return TEXT("TC_Default");
	case TC_BC7: return TEXT("TC_BC7");
	case TC_HDR: return TEXT("TC_HDR");
	case TC_HDR_Compressed: return TEXT("TC_HDR_Compressed");
	case TC_VectorDisplacementmap: return TEXT("TC_VectorDisplacementmap");
	case TC_Masks: return TEXT("TC_Masks");
	case TC_Normalmap: return TEXT("TC_Normalmap");
	case TC_Grayscale: return TEXT("TC_Grayscale");
	case TC_Alpha: return TEXT("TC_Alpha");
	default: return FString::Printf(TEXT("Unsupported(%d)"), static_cast<int32>(Setting));
	}
}

TSharedRef<FJsonObject> Schema(
	const TMap<FString, TSharedRef<FJsonObject>>& Properties,
	const TArray<FString>& Required)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("type"), TEXT("object"));
	Result->SetBoolField(TEXT("additionalProperties"), false);
	TSharedRef<FJsonObject> PropertyObject = MakeShared<FJsonObject>();
	for (const TPair<FString, TSharedRef<FJsonObject>>& Pair : Properties)
	{
		PropertyObject->SetObjectField(Pair.Key, Pair.Value);
	}
	Result->SetObjectField(TEXT("properties"), PropertyObject);
	TArray<TSharedPtr<FJsonValue>> RequiredValues;
	for (const FString& Name : Required) RequiredValues.Add(MakeShared<FJsonValueString>(Name));
	Result->SetArrayField(TEXT("required"), RequiredValues);
	return Result;
}

bool EnsureGameThread(TSharedPtr<FJsonObject>& OutResult)
{
	if (IsInGameThread()) return true;
	OutResult = MakeVFXAssetsError(TEXT("WRONG_THREAD"), TEXT("VFX asset operations must run on the Unreal game thread."));
	return false;
}

bool ReadString(
	const TSharedPtr<FJsonObject>& Input,
	const TCHAR* Field,
	FString& OutValue,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!Input.IsValid() || !Input->TryGetStringField(Field, OutValue) || OutValue.IsEmpty())
	{
	OutResult = MakeVFXAssetsError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s is required and must be a non-empty string."), Field));
		return false;
	}
	return true;
}

bool ReadBool(
	const TSharedPtr<FJsonObject>& Input,
	const TCHAR* Field,
	bool& OutValue,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!Input.IsValid() || !Input->TryGetBoolField(Field, OutValue))
	{
	OutResult = MakeVFXAssetsError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s is required and must be a boolean."), Field));
		return false;
	}
	return true;
}

bool ReadPositiveInteger(
	const TSharedPtr<FJsonObject>& Input,
	const TCHAR* Field,
	int32& OutValue,
	TSharedPtr<FJsonObject>& OutResult,
	const int32 MaxValue = 65536)
{
	double Value = 0.0;
	if (!Input.IsValid() || !Input->TryGetNumberField(Field, Value)
		|| !FMath::IsFinite(Value) || FMath::FloorToDouble(Value) != Value
		|| Value < 1.0 || Value > MaxValue)
	{
	OutResult = MakeVFXAssetsError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s must be a whole number from 1 to %d."), Field, MaxValue));
		return false;
	}
	OutValue = static_cast<int32>(Value);
	return true;
}

FString NormalizeAbsolute(const FString& Path)
{
	FString Full = FPaths::ConvertRelativePathToFull(Path);
	FPaths::NormalizeFilename(Full);
	FPaths::CollapseRelativeDirectories(Full);
	return Full;
}

bool IsUnderRoot(const FString& File, const FString& Root)
{
	FString NormalRoot = NormalizeAbsolute(Root);
	if (!NormalRoot.EndsWith(TEXT("/"))) NormalRoot += TEXT("/");
	return File.StartsWith(NormalRoot, ESearchCase::IgnoreCase);
}

bool ResolveAllowedSource(
	const FString& Requested,
	FString& OutSource,
	TSharedPtr<FJsonObject>& OutResult)
{
	OutSource = NormalizeAbsolute(Requested);
	TArray<FString> AllowedRoots = {
		NormalizeAbsolute(FPaths::ProjectDir() / TEXT("SourceAssets"))
	};
	for (const FString& ConfiguredRoot : GetDefault<UVFXForgeMcpSettings>()->VFXSourceRootPaths)
	{
		if (ConfiguredRoot.IsEmpty())
		{
			continue;
		}
		AllowedRoots.AddUnique(NormalizeAbsolute(
			FPaths::IsRelative(ConfiguredRoot)
				? FPaths::ProjectDir() / ConfiguredRoot
				: ConfiguredRoot));
	}
	const bool bAllowed = AllowedRoots.ContainsByPredicate(
		[&OutSource](const FString& Root)
		{
			return IsUnderRoot(OutSource, Root);
		});
	if (!bAllowed)
	{
	OutResult = MakeVFXAssetsError(
		TEXT("SOURCE_OUTSIDE_ALLOWLIST"),
		TEXT("Source must be inside the project's SourceAssets folder or a configured VFX Source Root Path."));
		return false;
	}
	if (!IFileManager::Get().FileExists(*OutSource))
	{
	OutResult = MakeVFXAssetsError(TEXT("SOURCE_NOT_FOUND"), FString::Printf(TEXT("Source file does not exist: %s"), *OutSource));
		return false;
	}
	const FString Extension = FPaths::GetExtension(OutSource, true).ToLower();
	if (Extension == TEXT(".zip") || Extension == TEXT(".rar") || Extension == TEXT(".7z"))
	{
	OutResult = MakeVFXAssetsError(TEXT("ARCHIVE_NOT_SUPPORTED"), TEXT("Archives are never extracted by Forge; pass a direct source file."));
		return false;
	}
	return true;
}

bool LoadAndHash(
	const FString& Source,
	TArray<uint8>& OutBytes,
	FString& OutSha256,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!FFileHelper::LoadFileToArray(OutBytes, *Source))
	{
	OutResult = MakeVFXAssetsError(TEXT("SOURCE_READ_FAILED"), TEXT("The source file could not be read."));
		return false;
	}
	if (OutBytes.Num() > static_cast<int64>(MAX_uint32))
	{
	OutResult = MakeVFXAssetsError(TEXT("SOURCE_TOO_LARGE"), TEXT("The source exceeds the 4 GiB hashing limit."));
		return false;
	}
	TUniquePtr<FEncryptionContext> Crypto = IPlatformCrypto::Get().CreateContext();
	TArray<uint8> Digest;
	if (!Crypto.IsValid() || !Crypto->CalcSHA256(MakeArrayView(OutBytes), Digest) || Digest.Num() != 32)
	{
	OutResult = MakeVFXAssetsError(TEXT("SOURCE_HASH_FAILED"), TEXT("SHA-256 could not be computed for the source."));
		return false;
	}
	OutSha256 = BytesToHex(Digest.GetData(), Digest.Num()).ToLower();
	return true;
}

struct FSourceImageInfo
{
	int32 Width = 0;
	int32 Height = 0;
	bool bFormatHasAlpha = false;
	bool bUsesAlpha = false;
	bool bAllZeroAlpha = false;
	FString RawFormat;
};

void InspectFImageAlpha(
	const FImage& Image,
	bool& bOutFormatHasAlpha,
	bool& bOutUsesAlpha,
	bool& bOutAllZeroAlpha)
{
	bOutFormatHasAlpha = ERawImageFormat::HasAlphaChannel(Image.Format);
	bOutUsesAlpha = false;
	bOutAllZeroAlpha = false;
	if (!bOutFormatHasAlpha)
	{
		return;
	}
	FImage Bgra;
	Image.CopyTo(Bgra, ERawImageFormat::BGRA8, EGammaSpace::Linear);
	const FColor* Pixels = reinterpret_cast<const FColor*>(Bgra.RawData.GetData());
	const int64 PixelCount = Bgra.GetNumPixels();
	if (PixelCount <= 0)
	{
		return;
	}
	uint8 MinAlpha = 255;
	uint8 MaxAlpha = 0;
	for (int64 Index = 0; Index < PixelCount; ++Index)
	{
		const uint8 A = Pixels[Index].A;
		if (A < MinAlpha) MinAlpha = A;
		if (A > MaxAlpha) MaxAlpha = A;
		if (MinAlpha < 255 && MaxAlpha > 0)
		{
			break;
		}
	}
	bOutAllZeroAlpha = (MaxAlpha == 0);
	bOutUsesAlpha = (MinAlpha < 255 && MaxAlpha > 0);
}

bool InspectImageBytes(
	const TArray<uint8>& Bytes,
	FSourceImageInfo& OutInfo,
	TSharedPtr<FJsonObject>& OutResult)
{
	IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	FImage Image;
	if (!Module.DecompressImage(Bytes.GetData(), Bytes.Num(), Image))
	{
	OutResult = MakeVFXAssetsError(TEXT("IMAGE_DECODE_FAILED"), TEXT("The source is not a supported readable image."));
		return false;
	}
	OutInfo.Width = Image.SizeX;
	OutInfo.Height = Image.SizeY;
	OutInfo.RawFormat = ERawImageFormat::GetName(Image.Format);
	InspectFImageAlpha(Image, OutInfo.bFormatHasAlpha, OutInfo.bUsesAlpha, OutInfo.bAllZeroAlpha);
	return true;
}

bool ResolveDestination(
	const FString& Requested,
	FString& OutPackage,
	FString& OutAsset,
	FString& OutObject,
	TSharedPtr<FJsonObject>& OutResult)
{
	int32 Dot = INDEX_NONE;
	if (Requested.FindLastChar(TEXT('.'), Dot))
	{
		OutPackage = Requested.Left(Dot);
		OutAsset = Requested.Mid(Dot + 1);
	}
	else
	{
		OutPackage = Requested;
		OutAsset = FPackageName::GetLongPackageAssetName(OutPackage);
	}
	if (!OutPackage.StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive)
		|| !FPackageName::IsValidLongPackageName(OutPackage)
		|| OutAsset.IsEmpty()
		|| OutAsset != FPackageName::GetLongPackageAssetName(OutPackage)
		|| !FName::IsValidXName(OutAsset, FString(INVALID_OBJECTNAME_CHARACTERS)))
	{
	OutResult = MakeVFXAssetsError(TEXT("INVALID_DESTINATION"), TEXT("destination must be a valid /Game/ asset path whose object name matches the package name."));
		return false;
	}
	OutObject = OutPackage + TEXT(".") + OutAsset;
	if (FPackageName::DoesPackageExist(OutPackage) || FindObject<UObject>(nullptr, *OutObject))
	{
	OutResult = MakeVFXAssetsError(TEXT("ASSET_ALREADY_EXISTS"), TEXT("The destination already exists; VFX asset import is create-only."));
		return false;
	}
	return true;
}

void SetProvenance(UObject& Asset, const FString& Source, const FString& Sha256, const FString& SourceKind)
{
	if (UPackage* Package = Asset.GetOutermost())
	{
		FMetaData& Metadata = Package->GetMetaData();
		Metadata.SetValue(&Asset, TEXT("VFXForge.SourcePath"), *Source);
		Metadata.SetValue(&Asset, TEXT("VFXForge.SourceSHA256"), *Sha256);
		Metadata.SetValue(&Asset, TEXT("VFXForge.SourceKind"), *SourceKind);
	}
}

FString WriteImportReport(const TSharedRef<FJsonObject>& Report, const FString& AssetName)
{
	const FString Directory = FPaths::ProjectSavedDir() / TEXT("VFXForge/Imports");
	IFileManager::Get().MakeDirectory(*Directory, true);
	const FString Stamp = FDateTime::UtcNow().ToString(TEXT("%Y%m%dT%H%M%SZ"));
	const FString Path = Directory / FString::Printf(TEXT("%s_%s.json"), *AssetName, *Stamp);
	FString Text;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
	FJsonSerializer::Serialize(Report, Writer);
	Writer->Close();
	return FFileHelper::SaveStringToFile(Text, *Path) ? NormalizeAbsolute(Path) : FString();
}

void RemoveCreatedAsset(UObject& Asset)
{
	UPackage* Package = Asset.GetOutermost();
	FAssetRegistryModule::AssetDeleted(&Asset);
	Asset.ClearFlags(RF_Public | RF_Standalone);
	Asset.Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
	Asset.MarkAsGarbage();
	if (Package) Package->SetDirtyFlag(false);
}

TSharedRef<FJsonObject> BuildImageInspection(
	const FString& Source,
	const FString& Sha256,
	const int64 SizeBytes,
	const FSourceImageInfo& Image)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), true);
	Result->SetStringField(TEXT("kind"), TEXT("image"));
	Result->SetStringField(TEXT("source_path"), Source);
	Result->SetStringField(TEXT("sha256"), Sha256);
	Result->SetNumberField(TEXT("file_size_bytes"), static_cast<double>(SizeBytes));
	Result->SetNumberField(TEXT("width"), Image.Width);
	Result->SetNumberField(TEXT("height"), Image.Height);
	Result->SetStringField(TEXT("raw_format"), Image.RawFormat);
	Result->SetBoolField(TEXT("format_has_alpha"), Image.bFormatHasAlpha);
	Result->SetBoolField(TEXT("uses_transparency"), Image.bUsesAlpha);
	Result->SetBoolField(TEXT("all_zero_alpha"), Image.bAllZeroAlpha);
	return Result;
}

TSharedRef<FJsonObject> BuildVdbInspection(
	const FString& Source,
	const FString& Sha256,
	const int64 SizeBytes,
	const FOpenVDBPreviewData& Preview)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), true);
	Result->SetStringField(TEXT("kind"), TEXT("openvdb"));
	Result->SetStringField(TEXT("source_path"), Source);
	Result->SetStringField(TEXT("sha256"), Sha256);
	Result->SetNumberField(TEXT("file_size_bytes"), static_cast<double>(SizeBytes));
	Result->SetNumberField(TEXT("grid_count"), Preview.GridInfo.Num());
	Result->SetNumberField(TEXT("sequence_file_count"), Preview.SequenceFilenames.Num());
	TArray<TSharedPtr<FJsonValue>> Grids;
	for (const FOpenVDBGridInfo& Grid : Preview.GridInfo)
	{
		TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetNumberField(TEXT("index"), Grid.Index);
		Object->SetStringField(TEXT("name"), Grid.Name);
		Object->SetNumberField(TEXT("components"), Grid.NumComponents);
		Object->SetBoolField(TEXT("world_space"), Grid.bIsInWorldSpace);
		Object->SetStringField(TEXT("dimensions"), Grid.VolumeActiveDim.ToString());
		Object->SetStringField(TEXT("bounds_min"), Grid.VolumeActiveAABBMin.ToString());
		Object->SetStringField(TEXT("bounds_max"), Grid.VolumeActiveAABBMax.ToString());
		Object->SetStringField(TEXT("transform"), Grid.Transform.ToHumanReadableString());
		Grids.Add(MakeShared<FJsonValueObject>(Object));
	}
	Result->SetArrayField(TEXT("grids"), Grids);
	return Result;
}

UMaterial* ResolveBaseMaterial(UMaterialInterface* Interface)
{
	return Interface ? Interface->GetBaseMaterial() : nullptr;
}

bool MaterialUsesParticleSubUV(UMaterialInterface* Interface)
{
	const UMaterial* Material = ResolveBaseMaterial(Interface);
	if (!Material) return false;
	for (UMaterialExpression* Expression : Material->GetExpressions())
	{
		if (Expression && Expression->IsA<UMaterialExpressionParticleSubUV>()) return true;
	}
	return false;
}

UNiagaraSpriteRendererProperties* ResolveSpriteRenderer(
	UNiagaraSystem& System,
	const FString& EmitterName,
	const int32 RendererIndex)
{
	for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
	{
		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		const FString UniqueName = Instance.Emitter ? Instance.Emitter->GetUniqueEmitterName() : FString();
		if (!Handle.GetName().ToString().Equals(EmitterName, ESearchCase::IgnoreCase)
			&& !UniqueName.Equals(EmitterName, ESearchCase::IgnoreCase)) continue;
		const FVersionedNiagaraEmitterData* Data = Instance.Emitter ? Instance.GetEmitterData() : nullptr;
		return Data && Data->GetRenderers().IsValidIndex(RendererIndex)
			? Cast<UNiagaraSpriteRendererProperties>(Data->GetRenderers()[RendererIndex])
			: nullptr;
	}
	return nullptr;
}
} // namespace

void FVFXForgeVFXAssetsToolset::RegisterTools(FVFXForgeToolRegistry& Registry)
{
 VFXForgeHoudiniSource::RegisterTools(Registry);
	struct FEntry
	{
		FString Name;
		FString Description;
		TSharedRef<FJsonObject> InputSchema;
		bool (FVFXForgeVFXAssetsToolset::*Method)(const TSharedPtr<FJsonObject>&, TSharedPtr<FJsonObject>&) const;
	};
	const TArray<FEntry> Entries =
	{
		{TEXT("approve_source_art_import"),TEXT("Explicitly approve a reviewed session-owned import preview. Echo target/image/manifest identity and acknowledge render warnings. No texture write; CLI warnings still require existing diagnostic approval. Use only within the user's authorized import task."),
		 Schema({{TEXT("plan_token"),StringProp(TEXT("Token from preview_source_art_import in this session."))},{TEXT("target_path"),StringProp(TEXT("Exact target_path from reviewed preview."))},{TEXT("image_sha256"),StringProp(TEXT("Exact image_sha256 from preview."))},{TEXT("manifest_sha256"),StringProp(TEXT("Exact manifest_sha256 from preview."))},{TEXT("acknowledge_render_warnings"),BoolProp(TEXT("True only after reviewing render_warnings; never grants CLI diagnostic approval."))}}, {TEXT("plan_token"),TEXT("target_path"),TEXT("image_sha256"),TEXT("manifest_sha256"),TEXT("acknowledge_render_warnings")}),&FVFXForgeVFXAssetsToolset::ApproveSourceArtImport},
		{TEXT("apply_source_art_import"),TEXT("Apply an explicitly approved session-owned Source Art import plan through the same native service as the human menu. Rechecks source/receipt/manifest/target, backs up updates, and reports real rollback outcomes. Consumes plan; does not open Designer or change art."),
		 Schema({{TEXT("plan_token"),StringProp(TEXT("Approved token from this session; expires after10minutes."))}}, {TEXT("plan_token")}),&FVFXForgeVFXAssetsToolset::ApplySourceArtImport},
		{TEXT("preview_source_art_import"),TEXT("Inspect a verified exported PNG and build a session-owned texture import/update diff. Resolves targets by Job ID, refuses stale source/receipt, ambiguity and unlinked collisions. No asset write or automatic approval."),
		 Schema({{TEXT("asset_path"),StringProp(TEXT("Exact source shortcut object path."))},{TEXT("export_receipt"),StringProp(TEXT("Native export receipt inside this job's external Saved runs folder."))}}, {TEXT("asset_path"),TEXT("export_receipt")}),&FVFXForgeVFXAssetsToolset::PreviewSourceArtImport},
		{TEXT("export_source_art_job"),TEXT("Start native headless export worker for one source shortcut. Checks diagnostics, source snapshots and PNG contract before publish outside Content. Does not launch Designer or import texture."),
		 Schema({{TEXT("asset_path"),StringProp(TEXT("Exact source shortcut object path."))},{TEXT("timeout_seconds"),NumberProp(TEXT("Positive native CLI deadline up to120seconds each."))}}, {TEXT("asset_path"),TEXT("timeout_seconds")}),&FVFXForgeVFXAssetsToolset::ExportSourceArtJob},
		{TEXT("poll_source_art_export"),TEXT("Read an export result by its session-owned job_id. New jobs never replace previous results. Reports published image/receipt or actual failure."),
		 Schema({{TEXT("job_id"),StringProp(TEXT("Export job ID from export_source_art_job, same session."))}}, {TEXT("job_id")}),&FVFXForgeVFXAssetsToolset::PollSourceArtExport},
		{TEXT("plan_source_art_job"),TEXT("Plan create-only SD source, manifest and editor-only shortcut. Authenticated session token expires after10minutes. Does not write files or launch Designer."),
		 Schema({{TEXT("asset_folder"),StringProp(TEXT("FX folder under /Game."))},{TEXT("job_name"),StringProp(TEXT("New job name."))},{TEXT("format"),StringProp(TEXT("grayscale8 or rgba8."))},{TEXT("size"),NumberProp(TEXT("Square power-of-two16..8192."))},{TEXT("srgb"),BoolProp(TEXT("False for current mask adapters."))},{TEXT("generate_mips"),BoolProp(TEXT("Texture mip contract."))}}, {TEXT("asset_folder"),TEXT("job_name"),TEXT("format"),TEXT("size"),TEXT("srgb"),TEXT("generate_mips")}),&FVFXForgeVFXAssetsToolset::PlanSourceArtJob},
		{TEXT("create_source_art_job"),TEXT("Apply a session-owned create plan without overwrite. Creates source SBS, manifest and source shortcut; reports partial creation with recovery receipt. Never opens Designer."),
		 Schema({{TEXT("plan_token"),StringProp(TEXT("Token from plan_source_art_job in same session."))}}, {TEXT("plan_token")}),&FVFXForgeVFXAssetsToolset::CreateSourceArtJob},
		{TEXT("preview_source_art_job"),TEXT("Read-only placement preview. No files, asset, export or Designer launch. Defaults to project source placement."),
		 Schema({{TEXT("asset_folder"),StringProp(TEXT("/Game folder for the FX."))},{TEXT("job_name"),StringProp(TEXT("Letters, digits, underscore; up to64characters."))}}, {TEXT("asset_folder"),TEXT("job_name")}),&FVFXForgeVFXAssetsToolset::PreviewSourceArtJob},
		{TEXT("inspect_source_art_link"),TEXT("Read-only Job ID resolution of an editor-only source shortcut. Reports ambiguity or displaced source; never opens Designer or moves files."),
		 Schema({{TEXT("asset_path"),StringProp(TEXT("Exact /Game source shortcut object path."))}}, {TEXT("asset_path")}),&FVFXForgeVFXAssetsToolset::InspectSourceArtLink},
		{TEXT("preview_source_art_relocation"),TEXT("Read-only source relocation file/hash map using the human menu service. No move, approval, plan token or Designer launch. Registered consumers only; human must review external consumers."),
		 Schema({{TEXT("asset_path"),StringProp(TEXT("Exact /Game source shortcut object path."))}}, {TEXT("asset_path")}),&FVFXForgeVFXAssetsToolset::PreviewSourceArtRelocation},
		{ TEXT("inspect_vfx_source"), TEXT("Read-only inspection of one direct image or OpenVDB file from project SourceAssets or a configured VFX Source Root Path. Reports SHA-256 and image/VDB structure; archives are refused and never extracted."),
			Schema({ { TEXT("source_path"), StringProp(TEXT("Absolute path to a direct source file.")) } }, { TEXT("source_path") }), &FVFXForgeVFXAssetsToolset::InspectSource },
		{ TEXT("import_vfx_flipbook"), TEXT("Create-only import of a VFX atlas texture with explicit rows, columns, frame count, sRGB, and pass-specific compression_settings (TC_Default, TC_BC7, TC_HDR, TC_HDR_Compressed, TC_VectorDisplacementmap, TC_Masks, TC_Normalmap, TC_Grayscale). Records source path/SHA-256 in asset metadata and Saved/VFXForge/Imports, then optionally saves."),
			Schema({ { TEXT("source_path"), StringProp(TEXT("Direct image file under an allowed source root.")) }, { TEXT("destination"), StringProp(TEXT("New /Game/ texture asset path.")) }, { TEXT("rows"), NumberProp(TEXT("Atlas rows.")) }, { TEXT("columns"), NumberProp(TEXT("Atlas columns.")) }, { TEXT("frame_count"), NumberProp(TEXT("Used frames, no greater than rows*columns.")) }, { TEXT("srgb"), BoolProp(TEXT("Texture sRGB flag (must be false for linear/HDR/vector/mask/normal passes).")) }, { TEXT("compression_settings"), StringProp(TEXT("Optional pass compression setting: TC_Default, TC_BC7, TC_HDR, TC_HDR_Compressed, TC_VectorDisplacementmap, TC_Masks, TC_Normalmap, TC_Grayscale.")) }, { TEXT("generate_mips"), BoolProp(TEXT("Generate mip chain when true.")) }, { TEXT("save_asset"), BoolProp(TEXT("Save the new package.")) } }, { TEXT("source_path"), TEXT("destination"), TEXT("rows"), TEXT("columns"), TEXT("frame_count"), TEXT("srgb"), TEXT("generate_mips"), TEXT("save_asset") }), &FVFXForgeVFXAssetsToolset::ImportFlipbook },
		{ TEXT("validate_vfx_flipbook"), TEXT("Read-only validation of atlas dimensions, cell layout, used alpha (optional for data/additive passes), pass compression/sRGB readback, mip count and estimated texture memory. Optionally validates a Niagara Sprite renderer SubImageSize and ParticleSubUV material."),
			Schema({ { TEXT("texture_path"), StringProp(TEXT("Imported /Game/ UTexture2D path.")) }, { TEXT("rows"), NumberProp(TEXT("Expected rows.")) }, { TEXT("columns"), NumberProp(TEXT("Expected columns.")) }, { TEXT("frame_count"), NumberProp(TEXT("Expected used frames.")) }, { TEXT("expected_compression"), StringProp(TEXT("Optional expected compression setting (e.g. TC_Default, TC_BC7, TC_HDR, TC_VectorDisplacementmap, TC_Masks, TC_Normalmap).")) }, { TEXT("expected_srgb"), BoolProp(TEXT("Optional expected sRGB flag.")) }, { TEXT("allow_opaque_alpha"), BoolProp(TEXT("Allow opaque/unused alpha for additive RGB or data passes (Motion Vector, Six-Point).")) }, { TEXT("niagara_system_path"), StringProp(TEXT("Optional Niagara System to validate binding.")) }, { TEXT("emitter_name"), StringProp(TEXT("Required with niagara_system_path.")) }, { TEXT("renderer_index"), NumberProp(TEXT("Required with niagara_system_path.")) } }, { TEXT("texture_path"), TEXT("rows"), TEXT("columns"), TEXT("frame_count") }), &FVFXForgeVFXAssetsToolset::ValidateFlipbook },
		{ TEXT("import_vdb_sequence"), TEXT("Create-only automated OpenVDB import through UE 5.7's native Sparse Volume Texture factory. Reads direct .vdb files only, records SHA-256 and preview metadata, and never enables Niagara Fluids."),
			Schema({ { TEXT("source_path"), StringProp(TEXT("First/direct .vdb file under an allowed source root.")) }, { TEXT("destination"), StringProp(TEXT("New /Game/ Sparse Volume Texture path.")) }, { TEXT("save_asset"), BoolProp(TEXT("Save the new package.")) } }, { TEXT("source_path"), TEXT("destination"), TEXT("save_asset") }), &FVFXForgeVFXAssetsToolset::ImportVdbSequence },
		{ TEXT("validate_vdb_asset"), TEXT("Read-only validation of an imported Sparse Volume Texture: frames, resolution, transform, formats, mip count, memory and optional Volume-domain material binding."),
			Schema({ { TEXT("asset_path"), StringProp(TEXT("/Game/ Sparse Volume Texture path.")) }, { TEXT("expected_frames"), NumberProp(TEXT("Optional expected frame count.")) }, { TEXT("material_path"), StringProp(TEXT("Optional Heterogeneous Volume material to validate.")) } }, { TEXT("asset_path") }), &FVFXForgeVFXAssetsToolset::ValidateVdbAsset },
		{ TEXT("create_vdb_material"), TEXT("Create a native Volume-domain material sampling an imported Sparse Volume Texture, with density, emissive tint and emissive intensity parameters. Create-only, compile checked and optionally saved."),
			Schema({ { TEXT("vdb_asset_path"), StringProp(TEXT("Imported /Game/ Sparse Volume Texture.")) }, { TEXT("destination"), StringProp(TEXT("New /Game/ Material path.")) }, { TEXT("save_asset"), BoolProp(TEXT("Save after successful compile.")) } }, { TEXT("vdb_asset_path"), TEXT("destination"), TEXT("save_asset") }), &FVFXForgeVFXAssetsToolset::CreateVdbMaterial },
		{ TEXT("consume_vfx_asset_manifest"), TEXT("End-to-end Saga-journaled consumer for vfx_asset.manifest/v1.5. Validates gates & checksums, imports active passes (skipping import_to_unreal=false passes, supporting TC_Alpha cutout masks), provisions canonical Master Material family + MI_<AssetName>, executes Two-Phase apply_niagara_batch, and saves or rolls back atomically."),
			Schema({
				{ TEXT("manifest_path"), StringProp(TEXT("Absolute path to vfx_asset.manifest.json (schema vfx_asset.manifest/v1.5).")) },
				{ TEXT("target_folder"), StringProp(TEXT("Destination /Game/... folder for textures, Material Instance, and Niagara System.")) },
				{ TEXT("master_material_folder"), StringProp(TEXT("Optional /Game/... folder for shared canonical Master Materials (default /Game/VFXForge/MasterMaterials).")) },
				{ TEXT("niagara_system_path"), StringProp(TEXT("Optional existing /Game/... UNiagaraSystem path; creates NS_<AssetName> if omitted.")) },
				{ TEXT("emitter_name"), StringProp(TEXT("Optional emitter handle name (default MainEmitter).")) },
				{ TEXT("renderer_index"), NumberProp(TEXT("Optional Sprite renderer index (default 0).")) },
				{ TEXT("save_assets"), BoolProp(TEXT("Optional flag to save packages to disk (default true).")) },
				{ TEXT("allow_reuse_existing"), BoolProp(TEXT("Optional flag to idempotently reuse matching existing assets (default true).")) },
				{ TEXT("inject_phase2_failure"), BoolProp(TEXT("Optional failure-injection switch to test Saga compensation rollback on Phase 2 failure (default false).")) }
			}, { TEXT("manifest_path"), TEXT("target_folder") }), &FVFXForgeVFXAssetsToolset::ConsumeVfxAssetManifest },
		{ TEXT("verify_manifest_render_truth"), TEXT("Execute live hardware D3D12 RHI Render Truth Gate (black-box shader behavioral checks + 3D PreviewScene multi-background captures) across consumed Golden Slice fixtures. Fails closed under -NullRHI."),
			Schema({
				{ TEXT("golden_receipt_path"), StringProp(TEXT("Optional path to golden_ue58_l5_receipt.json.")) },
				{ TEXT("out_sheet_png_path"), StringProp(TEXT("Optional output path for UE58_D3D12_RenderTruth_Sheet.png.")) },
				{ TEXT("out_receipt_json_path"), StringProp(TEXT("Optional output path for d3d12_render_truth_receipt.json.")) }
			}, {}), &FVFXForgeVFXAssetsToolset::VerifyManifestRenderTruth },
		{ TEXT("verify_material_parameter_influence"), TEXT("Black-box D3D12 GPU behavioral check catching PARAMETER_NO_OBSERVABLE_RENDER_EFFECT when scalar/vector parameter interventions produce zero pixel delta."),
			Schema({
				{ TEXT("material_path"), StringProp(TEXT("Target /Game/... UMaterialInterface path.")) }
			}, { TEXT("material_path") }), &FVFXForgeVFXAssetsToolset::VerifyMaterialParameterInfluence },
		{ TEXT("verify_texture_gpu_fidelity"), TEXT("Hardware D3D12 RTF_RGBA32f texture numerical truth verifier (packed_rgba, normal, periodic_mip, flowmap_adaptive precision-budget optimizer)."),
			Schema({
				{ TEXT("texture_path"), StringProp(TEXT("Target /Game/... UTexture2D path.")) },
				{ TEXT("mode"), StringProp(TEXT("packed_rgba | normal | periodic_mip | flowmap_adaptive.")) },
				{ TEXT("source_png_path"), StringProp(TEXT("Optional disk path to original 16-bit/8-bit PNG.")) }
			}, { TEXT("texture_path"), TEXT("mode") }), &FVFXForgeVFXAssetsToolset::VerifyTextureGpuFidelity },
	};
	for (const FEntry& Entry : Entries)
	{
		FVFXForgeToolDefinition Definition;
		Definition.ToolsetName = ToolsetName;
		Definition.Name = Entry.Name;
		Definition.Description = Entry.Description;
		Definition.InputSchema = Entry.InputSchema;
		Definition.Execute.BindRaw(this, Entry.Method);
		FString RegistrationError;
		if (!Registry.RegisterTool(Definition, RegistrationError))
		{
			UE_LOG(LogTemp, Error, TEXT("Forge VFXAssets: failed to register %s: %s"), *Entry.Name, *RegistrationError);
		}
	}
}

bool FVFXForgeVFXAssetsToolset::PreviewSourceArtJob(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& OutResult) const
{
 if(!EnsureGameThread(OutResult))return false;
 FString Folder,Name,Manifest,Work;
 if(!ReadString(Input,TEXT("asset_folder"),Folder,OutResult)||!ReadString(Input,TEXT("job_name"),Name,OutResult))return false;
 const auto* Settings=GetDefault<UVFXForgeMcpSettings>();VFXForgeSourceArt::FFailure Error;
 if(!VFXForgeSourceArt::PreviewPlacement(FPaths::ProjectDir(),Folder,Name,Settings->SourceArtPlacement,Settings->SourceArtRoot,Manifest,Work,Error)){OutResult=MakeVFXAssetsError(Error.Code,Error.Detail);return false;}
 OutResult=MakeShared<FJsonObject>();OutResult->SetBoolField(TEXT("success"),true);OutResult->SetBoolField(TEXT("preview_only"),true);
 OutResult->SetStringField(TEXT("placement"),Settings->SourceArtPlacement);OutResult->SetStringField(TEXT("manifest_relative"),Manifest);OutResult->SetStringField(TEXT("work_relative"),Work);
 TArray<TSharedPtr<FJsonValue>> Warnings;
 for(const FString& Warning:VFXForgeSourceArt::AutoReimportWarnings(FPaths::ProjectDir()/FPaths::GetPath(Manifest)))Warnings.Add(MakeShared<FJsonValueString>(Warning));
 OutResult->SetArrayField(TEXT("auto_reimport_warnings"),Warnings);OutResult->SetBoolField(TEXT("preferences_changed"),false);
 OutResult->SetStringField(TEXT("implementation_status"),TEXT("read_only_placement_preview"));
 OutResult->SetBoolField(TEXT("asset_written"),false);OutResult->SetBoolField(TEXT("designer_launched"),false);
 OutResult->SetStringField(TEXT("scope"),TEXT("This call previews placement only. Create, export and import are separate gated operations; no human approval or workflow acceptance is certified by this preview."));return true;
}
bool FVFXForgeVFXAssetsToolset::PlanSourceArtJob(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& OutResult) const
{
 if(!EnsureGameThread(OutResult))return false;
 FString Folder,Name,Format;int32 Size=0;bool SRGB=false,Mips=true;
 if(!ReadString(Input,TEXT("asset_folder"),Folder,OutResult)||!ReadString(Input,TEXT("job_name"),Name,OutResult)||!ReadString(Input,TEXT("format"),Format,OutResult)||!ReadPositiveInteger(Input,TEXT("size"),Size,OutResult,8192)||!ReadBool(Input,TEXT("srgb"),SRGB,OutResult)||!ReadBool(Input,TEXT("generate_mips"),Mips,OutResult))return false;
 VFXForgeSourceArt::FCreatePlan Plan;VFXForgeSourceArt::FFailure Error;
 if(!VFXForgeSourceArt::PlanCreate(FVFXForgeMcpServer::GetCurrentRequestScope(),Folder,Name,Format,Size,SRGB,Mips,Plan,Error)){OutResult=MakeVFXAssetsError(Error.Code,Error.Detail);return false;}
 OutResult=MakeShared<FJsonObject>();OutResult->SetBoolField(TEXT("success"),true);OutResult->SetStringField(TEXT("plan_token"),Plan.Token);OutResult->SetStringField(TEXT("job_id"),Plan.Id.ToString(EGuidFormats::DigitsWithHyphensLower));OutResult->SetStringField(TEXT("manifest_relative"),Plan.ManifestRelative);OutResult->SetStringField(TEXT("work_relative"),Plan.WorkRelative);OutResult->SetStringField(TEXT("shortcut_package"),Plan.ShortcutPackage);OutResult->SetNumberField(TEXT("expires_in_seconds"),600);
 TArray<TSharedPtr<FJsonValue>> Warnings;for(const auto& Warning:VFXForgeSourceArt::AutoReimportWarnings(Plan.Project/FPaths::GetPath(Plan.ManifestRelative)))Warnings.Add(MakeShared<FJsonValueString>(Warning));OutResult->SetArrayField(TEXT("auto_reimport_warnings"),Warnings);return true;
}
bool FVFXForgeVFXAssetsToolset::CreateSourceArtJob(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& OutResult) const
{
 if(!EnsureGameThread(OutResult))return false;FString Token;if(!ReadString(Input,TEXT("plan_token"),Token,OutResult))return false;
 VFXForgeSourceArt::FCreateReceipt Receipt;const bool OK=VFXForgeSourceArt::ApplyCreate(FVFXForgeMcpServer::GetCurrentRequestScope(),Token,Receipt);
 OutResult=OK?MakeShared<FJsonObject>():MakeVFXAssetsError(Receipt.Failure.Code,Receipt.Failure.Detail);OutResult->SetBoolField(TEXT("success"),OK);OutResult->SetStringField(TEXT("creation_status"),Receipt.Status);OutResult->SetStringField(TEXT("receipt_path"),Receipt.File);OutResult->SetStringField(TEXT("shortcut_path"),Receipt.ShortcutPath);OutResult->SetBoolField(TEXT("designer_launched"),false);
 TArray<TSharedPtr<FJsonValue>> Created;for(const auto& File:Receipt.CreatedFiles)Created.Add(MakeShared<FJsonValueString>(File));OutResult->SetArrayField(TEXT("created_files"),Created);return OK;
}
bool FVFXForgeVFXAssetsToolset::ExportSourceArtJob(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& OutResult) const
{
 if(!EnsureGameThread(OutResult))return false;FString Path;double Timeout=0;
 if(!ReadString(Input,TEXT("asset_path"),Path,OutResult))return false;
 if(!Path.StartsWith(TEXT("/Game/"))||!Input->TryGetNumberField(TEXT("timeout_seconds"),Timeout)||!FMath::IsFinite(Timeout)||Timeout<=0||Timeout>120){OutResult=MakeVFXAssetsError(TEXT("INVALID_ARGUMENT"),TEXT("Use /Game source shortcut and positive timeout up to120seconds"));return false;}
 auto* Link=LoadObject<UForgeSourceLink>(nullptr,*Path);if(!Link){OutResult=MakeVFXAssetsError(TEXT("SOURCE_LINK_NOT_FOUND"),Path);return false;}
 const auto* Settings=GetDefault<UVFXForgeMcpSettings>();const FString ProfilePath=FPaths::IsRelative(Settings->SourceArtToolchainProfile)?FPaths::ProjectDir()/Settings->SourceArtToolchainProfile:Settings->SourceArtToolchainProfile;
 VFXForgeSourceArt::FProfile Profile;VFXForgeSourceArt::FFailure Error;VFXForgeSourceArt::FExportJobStatus Status;
 if(!VFXForgeSourceArt::LoadProfile(ProfilePath,Profile,Error)||!VFXForgeSourceArt::StartExportJob(FVFXForgeMcpServer::GetCurrentRequestScope(),Link,Profile,Timeout,Status,Error)){OutResult=MakeVFXAssetsError(Error.Code,Error.Detail);return false;}
 OutResult=MakeShared<FJsonObject>();OutResult->SetBoolField(TEXT("success"),true);OutResult->SetStringField(TEXT("job_id"),Status.Id);OutResult->SetStringField(TEXT("status"),Status.State);OutResult->SetBoolField(TEXT("designer_launched"),false);OutResult->SetBoolField(TEXT("texture_imported"),false);return true;
}
bool FVFXForgeVFXAssetsToolset::PollSourceArtExport(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& OutResult) const
{
 if(!EnsureGameThread(OutResult))return false;FString Id;if(!ReadString(Input,TEXT("job_id"),Id,OutResult))return false;
 VFXForgeSourceArt::FExportJobStatus Status;VFXForgeSourceArt::FFailure Error;
 if(!VFXForgeSourceArt::PollExportJob(FVFXForgeMcpServer::GetCurrentRequestScope(),Id,Status,Error)){OutResult=MakeVFXAssetsError(Error.Code,Error.Detail);return false;}
 OutResult=MakeShared<FJsonObject>();OutResult->SetBoolField(TEXT("success"),true);OutResult->SetStringField(TEXT("job_id"),Id);OutResult->SetStringField(TEXT("status"),Status.State);OutResult->SetBoolField(TEXT("validated"),Status.Receipt.Validated);OutResult->SetBoolField(TEXT("published"),Status.Receipt.Published);OutResult->SetStringField(TEXT("published_image"),Status.Receipt.PublishedImage);OutResult->SetStringField(TEXT("receipt_path"),Status.ReceiptFile);
 OutResult->SetStringField(TEXT("export_error_code"),Status.Receipt.Failure.Code);OutResult->SetStringField(TEXT("export_error_detail"),Status.Receipt.Failure.Detail);OutResult->SetStringField(TEXT("cooker_stderr"),Status.Receipt.Cooker.Stderr);OutResult->SetStringField(TEXT("renderer_stderr"),Status.Receipt.Renderer.Stderr);return true;
}
bool FVFXForgeVFXAssetsToolset::PreviewSourceArtImport(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& OutResult) const
{
 if(!EnsureGameThread(OutResult))return false;FString Path,Receipt;
 if(!ReadString(Input,TEXT("asset_path"),Path,OutResult)||!ReadString(Input,TEXT("export_receipt"),Receipt,OutResult))return false;
 if(!Path.StartsWith(TEXT("/Game/"))){OutResult=MakeVFXAssetsError(TEXT("INVALID_ASSET_PATH"),Path);return false;}
 auto* Link=LoadObject<UForgeSourceLink>(nullptr,*Path);if(!Link){OutResult=MakeVFXAssetsError(TEXT("SOURCE_LINK_NOT_FOUND"),Path);return false;}
 const auto* Settings=GetDefault<UVFXForgeMcpSettings>();const FString ProfileFile=FPaths::IsRelative(Settings->SourceArtToolchainProfile)?FPaths::ProjectDir()/Settings->SourceArtToolchainProfile:Settings->SourceArtToolchainProfile;
 VFXForgeSourceArt::FProfile Profile;VFXForgeSourceArt::FImportPlan Plan;VFXForgeSourceArt::FFailure Error;
 if(!VFXForgeSourceArt::LoadProfile(ProfileFile,Profile,Error)||!VFXForgeSourceArt::PreviewImport(FVFXForgeMcpServer::GetCurrentRequestScope(),Link,Receipt,Profile,Plan,Error)){OutResult=MakeVFXAssetsError(Error.Code,Error.Detail);return false;}
 OutResult=MakeShared<FJsonObject>();OutResult->SetBoolField(TEXT("success"),true);OutResult->SetStringField(TEXT("plan_token"),Plan.Token);OutResult->SetStringField(TEXT("target_path"),Plan.TargetPath);OutResult->SetBoolField(TEXT("existing_texture"),Plan.Update);OutResult->SetBoolField(TEXT("needs_write"),Plan.NeedsWrite);OutResult->SetBoolField(TEXT("needs_pixel_reimport"),Plan.Reimport);OutResult->SetBoolField(TEXT("approved"),false);OutResult->SetBoolField(TEXT("asset_written"),false);OutResult->SetStringField(TEXT("image_sha256"),Plan.ImageHash);OutResult->SetStringField(TEXT("manifest_sha256"),Plan.ManifestHash);OutResult->SetNumberField(TEXT("expires_in_seconds"),600);
 TArray<TSharedPtr<FJsonValue>> Diff;for(const auto& Item:Plan.Diff)Diff.Add(MakeShared<FJsonValueString>(Item));OutResult->SetArrayField(TEXT("diff"),Diff);
 TArray<TSharedPtr<FJsonValue>> Warnings;for(const auto& Warning:Plan.RenderWarnings)Warnings.Add(MakeShared<FJsonValueString>(Warning));OutResult->SetArrayField(TEXT("render_warnings"),Warnings);OutResult->SetStringField(TEXT("render_validation"),TEXT("not_performed_by_import"));return true;
}
bool FVFXForgeVFXAssetsToolset::ApproveSourceArtImport(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& OutResult) const
{
 if(!EnsureGameThread(OutResult))return false;FString Token,Target,ImageHash,ManifestHash;bool Acknowledge=false;
 if(!ReadString(Input,TEXT("plan_token"),Token,OutResult)||!ReadString(Input,TEXT("target_path"),Target,OutResult)||!ReadString(Input,TEXT("image_sha256"),ImageHash,OutResult)||!ReadString(Input,TEXT("manifest_sha256"),ManifestHash,OutResult)||!Input->TryGetBoolField(TEXT("acknowledge_render_warnings"),Acknowledge))return false;
 VFXForgeSourceArt::FFailure Error;
 if(!VFXForgeSourceArt::ApproveReviewedImport(FVFXForgeMcpServer::GetCurrentRequestScope(),Token,Target,ImageHash,ManifestHash,Acknowledge,Error)){OutResult=MakeVFXAssetsError(Error.Code,Error.Detail);return false;}
 OutResult=MakeShared<FJsonObject>();OutResult->SetBoolField(TEXT("success"),true);OutResult->SetBoolField(TEXT("approved"),true);OutResult->SetBoolField(TEXT("asset_written"),false);OutResult->SetStringField(TEXT("plan_token"),Token);OutResult->SetStringField(TEXT("target_path"),Target);return true;
}
bool FVFXForgeVFXAssetsToolset::ApplySourceArtImport(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& OutResult) const
{
 if(!EnsureGameThread(OutResult))return false;FString Token;if(!ReadString(Input,TEXT("plan_token"),Token,OutResult))return false;
 const auto* Settings=GetDefault<UVFXForgeMcpSettings>();const FString File=FPaths::IsRelative(Settings->SourceArtToolchainProfile)?FPaths::ProjectDir()/Settings->SourceArtToolchainProfile:Settings->SourceArtToolchainProfile;
 VFXForgeSourceArt::FProfile Profile;VFXForgeSourceArt::FFailure Error;VFXForgeSourceArt::FImportReceipt Receipt;
 if(!VFXForgeSourceArt::LoadProfile(File,Profile,Error)){OutResult=MakeVFXAssetsError(Error.Code,Error.Detail);return false;}
 const bool OK=VFXForgeSourceArt::ApplyImport(FVFXForgeMcpServer::GetCurrentRequestScope(),Token,Profile,Receipt);
 OutResult=MakeShared<FJsonObject>();OutResult->SetBoolField(TEXT("success"),OK);OutResult->SetStringField(TEXT("status"),Receipt.Status);OutResult->SetStringField(TEXT("asset_path"),Receipt.AssetPath);OutResult->SetStringField(TEXT("receipt_path"),Receipt.ReceiptFile);OutResult->SetStringField(TEXT("backup_file"),Receipt.BackupFile);OutResult->SetBoolField(TEXT("memory_restored"),Receipt.MemoryRestored);OutResult->SetBoolField(TEXT("disk_restored"),Receipt.DiskRestored);OutResult->SetStringField(TEXT("error_code"),Receipt.Failure.Code);OutResult->SetStringField(TEXT("error_message"),Receipt.Failure.Detail);OutResult->SetStringField(TEXT("render_validation"),TEXT("not_performed_by_import"));return OK;
}
bool FVFXForgeVFXAssetsToolset::PreviewSourceArtRelocation(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& OutResult) const
{
 if(!EnsureGameThread(OutResult))return false;FString Path;
 if(!ReadString(Input,TEXT("asset_path"),Path,OutResult))return false;
 if(!Path.StartsWith(TEXT("/Game/"))){OutResult=MakeVFXAssetsError(TEXT("INVALID_ASSET_PATH"),TEXT("Use exact /Game shortcut object path"));return false;}
 auto* Link=LoadObject<UForgeSourceLink>(nullptr,*Path);if(!Link){OutResult=MakeVFXAssetsError(TEXT("SOURCE_LINK_NOT_FOUND"),Path);return false;}
 const FString ProfileFile=GetDefault<UVFXForgeMcpSettings>()->SourceArtToolchainProfile;
 VFXForgeSourceArt::FProfile Profile;VFXForgeSourceArt::FRelocationPreview Preview;VFXForgeSourceArt::FFailure Error;
 if(!VFXForgeSourceArt::LoadProfile(FPaths::IsRelative(ProfileFile)?FPaths::ProjectDir()/ProfileFile:ProfileFile,Profile,Error)||!VFXForgeSourceArt::PreviewSourceRelocation(Link,Profile,Preview,Error)){OutResult=MakeVFXAssetsError(Error.Code,Error.Detail);return false;}
 OutResult=MakeShared<FJsonObject>();OutResult->SetBoolField(TEXT("success"),true);OutResult->SetBoolField(TEXT("preview_only"),true);OutResult->SetBoolField(TEXT("approved"),false);OutResult->SetBoolField(TEXT("files_moved"),false);OutResult->SetBoolField(TEXT("designer_launched"),false);
 OutResult->SetStringField(TEXT("job_id"),Preview.JobId.ToString(EGuidFormats::DigitsWithHyphensLower));OutResult->SetStringField(TEXT("asset_path"),Path);OutResult->SetStringField(TEXT("source_folder"),Preview.SourceFolder);OutResult->SetStringField(TEXT("target_folder"),Preview.TargetFolder);
 TArray<TSharedPtr<FJsonValue>> Files,Warnings;
 for(int32 I=0;I<Preview.Files.Num();++I){auto File=MakeShared<FJsonObject>();File->SetStringField(TEXT("source"),Preview.Files[I].Canonical);File->SetStringField(TEXT("target"),Preview.TargetFiles[I]);File->SetStringField(TEXT("sha256"),Preview.Files[I].SHA256);File->SetNumberField(TEXT("bytes"),Preview.Files[I].Bytes);Files.Add(MakeShared<FJsonValueObject>(File));}
 for(const auto& Warning:Preview.Warnings)Warnings.Add(MakeShared<FJsonValueString>(Warning));OutResult->SetArrayField(TEXT("files"),Files);OutResult->SetArrayField(TEXT("warnings"),Warnings);
 OutResult->SetNumberField(TEXT("registered_consumer_snapshot_files"),Preview.ConsumerSnapshot.Num());OutResult->SetStringField(TEXT("ownership_scope"),TEXT("registered_project_manifests_only"));OutResult->SetBoolField(TEXT("external_consumers_verified"),false);OutResult->SetStringField(TEXT("next_action"),TEXT("Human: review file map, save/close source, review external consumers, then use Move Source Next to Shortcut...; this preview is not an approval token."));return true;
}
bool FVFXForgeVFXAssetsToolset::InspectSourceArtLink(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& OutResult) const
{
 if(!EnsureGameThread(OutResult))return false;FString Path;
 if(!ReadString(Input,TEXT("asset_path"),Path,OutResult))return false;
 if(!Path.StartsWith(TEXT("/Game/"))){OutResult=MakeVFXAssetsError(TEXT("INVALID_ASSET_PATH"),TEXT("Use exact /Game shortcut object path"));return false;}
 auto* Link=LoadObject<UForgeSourceLink>(nullptr,*Path);
 if(!Link){OutResult=MakeVFXAssetsError(TEXT("SOURCE_LINK_NOT_FOUND"),Path);return false;}
 VFXForgeSourceArt::FJob Job;VFXForgeSourceArt::FFailure Error;FString State;
 if(!VFXForgeSourceArt::ResolveLink(Link,Job,State,Error)){OutResult=MakeVFXAssetsError(Error.Code,Error.Detail);OutResult->SetStringField(TEXT("state"),State);return false;}
 VFXForgeSourceArt::FProfile Profile;VFXForgeSourceArt::FFailure ProfileError;
 const FString ProfileFile=GetDefault<UVFXForgeMcpSettings>()->SourceArtToolchainProfile;
 const bool HasProfile=VFXForgeSourceArt::LoadProfile(FPaths::IsRelative(ProfileFile)?FPaths::ProjectDir()/ProfileFile:ProfileFile,Profile,ProfileError);
 VFXForgeSourceArt::FJobStateReport Report;
 if(!VFXForgeSourceArt::InspectJobState(Link,HasProfile?&Profile:nullptr,Report,Error)){OutResult=MakeVFXAssetsError(Error.Code,Error.Detail);OutResult->SetStringField(TEXT("state"),Report.PrimaryState);return false;}
 State=Report.PrimaryState;
 OutResult=MakeShared<FJsonObject>();OutResult->SetBoolField(TEXT("success"),true);OutResult->SetStringField(TEXT("state"),State);
 TArray<TSharedPtr<FJsonValue>> States,Limits;for(const auto& Item:Report.States)States.Add(MakeShared<FJsonValueString>(Item));for(const auto& Item:Report.Limitations)Limits.Add(MakeShared<FJsonValueString>(Item));
 OutResult->SetArrayField(TEXT("states"),States);OutResult->SetArrayField(TEXT("state_limitations"),Limits);OutResult->SetBoolField(TEXT("current_comparison_verified"),Report.VerifiedCurrent);OutResult->SetStringField(TEXT("latest_export_receipt"),Report.ReceiptFile);OutResult->SetStringField(TEXT("target_path"),Report.TargetPath);
 OutResult->SetStringField(TEXT("job_id"),Link->JobId.ToString(EGuidFormats::DigitsWithHyphensLower));OutResult->SetStringField(TEXT("source_path"),Job.Source);OutResult->SetStringField(TEXT("manifest_path"),Job.Manifest);
 const auto Proposal=VFXForgeSourceArt::ProposeDesignerOpen(Job.Source);
 const TCHAR* Action=Proposal.Action==VFXForgeSourceArt::EDesignerOpenAction::Launch?TEXT("propose_open"):Proposal.Action==VFXForgeSourceArt::EDesignerOpenAction::SwitchWindow?TEXT("switch_window_or_human_override"):TEXT("copy_path_or_show_folder");
 OutResult->SetStringField(TEXT("designer_open_proposal"),Action);OutResult->SetStringField(TEXT("designer_open_reason"),Proposal.Reason);OutResult->SetNumberField(TEXT("designer_pid"),Proposal.PID);OutResult->SetBoolField(TEXT("designer_open_human_only"),true);
 OutResult->SetBoolField(TEXT("designer_launched"),false);OutResult->SetBoolField(TEXT("source_moved"),false);return true;
}

bool FVFXForgeVFXAssetsToolset::InspectSource(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureGameThread(OutResult)) return false;
	FString Requested;
	FString Source;
	if (!ReadString(Input, TEXT("source_path"), Requested, OutResult) || !ResolveAllowedSource(Requested, Source, OutResult)) return false;
	TArray<uint8> Bytes;
	FString Sha256;
	if (!LoadAndHash(Source, Bytes, Sha256, OutResult)) return false;
	if (FPaths::GetExtension(Source, false).Equals(TEXT("vdb"), ESearchCase::IgnoreCase))
	{
		FOpenVDBPreviewData Preview;
		if (!LoadOpenVDBPreviewData(Source, &Preview))
		{
	OutResult = MakeVFXAssetsError(TEXT("VDB_INSPECTION_FAILED"), TEXT("UE's OpenVDB reader could not inspect the source."));
			return false;
		}
		OutResult = BuildVdbInspection(Source, Sha256, Bytes.Num(), Preview);
		return true;
	}
	FSourceImageInfo Image;
	if (!InspectImageBytes(Bytes, Image, OutResult)) return false;
	OutResult = BuildImageInspection(Source, Sha256, Bytes.Num(), Image);
	return true;
}

bool FVFXForgeVFXAssetsToolset::ImportFlipbook(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureGameThread(OutResult)) return false;
	FString RequestedSource;
	FString Destination;
	FString Source;
	FString PackageName;
	FString AssetName;
	FString ObjectPath;
	bool bSrgb = false;
	bool bMips = false;
	bool bSave = false;
	int32 Rows = 0, Columns = 0, Frames = 0;
	if (!ReadString(Input, TEXT("source_path"), RequestedSource, OutResult)
		|| !ReadString(Input, TEXT("destination"), Destination, OutResult)
		|| !ResolveAllowedSource(RequestedSource, Source, OutResult)
		|| !ResolveDestination(Destination, PackageName, AssetName, ObjectPath, OutResult)
		|| !ReadPositiveInteger(Input, TEXT("rows"), Rows, OutResult, 256)
		|| !ReadPositiveInteger(Input, TEXT("columns"), Columns, OutResult, 256)
		|| !ReadPositiveInteger(Input, TEXT("frame_count"), Frames, OutResult, 65536)
		|| !ReadBool(Input, TEXT("srgb"), bSrgb, OutResult)
		|| !ReadBool(Input, TEXT("generate_mips"), bMips, OutResult)
		|| !ReadBool(Input, TEXT("save_asset"), bSave, OutResult)) return false;
	const int64 Capacity = static_cast<int64>(Rows) * static_cast<int64>(Columns);
	if (static_cast<int64>(Frames) > Capacity)
	{
	OutResult = MakeVFXAssetsError(TEXT("INVALID_ATLAS_LAYOUT"), TEXT("frame_count cannot exceed rows*columns."));
		return false;
	}
	TArray<uint8> Bytes;
	FString Sha256;
	FSourceImageInfo Image;
	if (!LoadAndHash(Source, Bytes, Sha256, OutResult) || !InspectImageBytes(Bytes, Image, OutResult)) return false;
	if (Image.Width % Columns != 0 || Image.Height % Rows != 0)
	{
	OutResult = MakeVFXAssetsError(TEXT("INVALID_ATLAS_LAYOUT"), TEXT("Image dimensions are not divisible by the declared columns and rows."));
		return false;
	}

	UTextureFactory* Factory = NewObject<UTextureFactory>();
	const FString Extension = FPaths::GetExtension(Source, false);
	FString RequestedCompression;
	Input->TryGetStringField(TEXT("compression_settings"), RequestedCompression);
	if (RequestedCompression.IsEmpty() && Extension.Equals(TEXT("exr"), ESearchCase::IgnoreCase) && !bSrgb)
	{
		RequestedCompression = TEXT("TC_HDR");
	}
	TextureCompressionSettings TargetCompression = TC_Default;
	bool bRequiresLinear = false;
	FString CanonicalCompression;
	if (!ParseVFXTextureCompression(RequestedCompression, TargetCompression, bRequiresLinear, CanonicalCompression))
	{
		OutResult = MakeVFXAssetsError(
			TEXT("INVALID_COMPRESSION_SETTING"),
			FString::Printf(TEXT("Unsupported compression_settings '%s'. Allowed: TC_Default, TC_BC7, TC_HDR, TC_HDR_Compressed, TC_VectorDisplacementmap, TC_Masks, TC_Normalmap, TC_Grayscale."), *RequestedCompression));
		return false;
	}
	if (bRequiresLinear && bSrgb)
	{
		OutResult = MakeVFXAssetsError(
			TEXT("COLOR_SPACE_CONFLICT"),
			FString::Printf(TEXT("compression_settings '%s' is a linear data/HDR format and requires srgb=false."), *CanonicalCompression));
		return false;
	}

	Factory->CompressionSettings = TargetCompression;
	Factory->MipGenSettings = bMips ? TMGS_FromTextureGroup : TMGS_NoMipmaps;
	Factory->LODGroup = TEXTUREGROUP_Effects;
	Factory->NoAlpha = false;
	Factory->bDeferCompression = false;
	// Do not route image imports back through AssetTools/Interchange here. VFXForge
	// tool calls already execute on the game thread; a synchronous Interchange
	// import from that request can re-enter TaskGraph processing and trip the
	// RecursionGuard assertion. The texture factory already owns the image decoder,
	// so invoke it directly with the validated source bytes.
	UPackage* Package = CreatePackage(*PackageName);
	const uint8* Buffer = Bytes.GetData();
	const uint8* BufferEnd = Buffer + Bytes.Num();
	UTexture2D* Texture = Package
		? Cast<UTexture2D>(Factory->FactoryCreateBinary(
			UTexture2D::StaticClass(),
			Package,
			*AssetName,
			RF_Public | RF_Standalone | RF_Transactional,
			nullptr,
			*Extension,
			Buffer,
			BufferEnd,
			GWarn))
		: nullptr;
	if (!Texture)
	{
		if (Package) Package->SetDirtyFlag(false);
	OutResult = MakeVFXAssetsError(TEXT("IMPORT_FAILED"), TEXT("UE did not create exactly one UTexture2D from the source."));
		return false;
	}
	FAssetRegistryModule::AssetCreated(Texture);
	if (Texture->AssetImportData)
	{
		Texture->AssetImportData->Update(Source);
	}
	Texture->Modify();
	Texture->SRGB = bSrgb;
	Texture->CompressionSettings = TargetCompression;
	Texture->MipGenSettings = bMips ? TMGS_FromTextureGroup : TMGS_NoMipmaps;
	Texture->LODGroup = TEXTUREGROUP_Effects;
	SetProvenance(*Texture, Source, Sha256, TEXT("flipbook"));
	Texture->PostEditChange();
	Texture->UpdateResource();
	if (bSave && !UEditorLoadingAndSavingUtils::SavePackages({ Texture->GetOutermost() }, false))
	{
		RemoveCreatedAsset(*Texture);
	OutResult = MakeVFXAssetsError(TEXT("SAVE_FAILED"), TEXT("The imported texture could not be saved and was removed."));
		return false;
	}

	TSharedRef<FJsonObject> Report = BuildImageInspection(Source, Sha256, Bytes.Num(), Image);
	Report->SetStringField(TEXT("asset_path"), Texture->GetPathName());
	Report->SetNumberField(TEXT("rows"), Rows);
	Report->SetNumberField(TEXT("columns"), Columns);
	Report->SetNumberField(TEXT("frame_count"), Frames);
	Report->SetNumberField(TEXT("cell_width"), Image.Width / Columns);
	Report->SetNumberField(TEXT("cell_height"), Image.Height / Rows);
	Report->SetStringField(TEXT("compression_settings"), DescribeVFXTextureCompression(Texture->CompressionSettings));
	Report->SetBoolField(TEXT("srgb"), Texture->SRGB != 0);
	Report->SetBoolField(TEXT("saved"), bSave);
	const FString ReportPath = WriteImportReport(Report, AssetName);
	OutResult = Report;
	OutResult->SetStringField(TEXT("report_path"), ReportPath);
	OutResult->SetBoolField(TEXT("report_written"), !ReportPath.IsEmpty());
	return true;
}

bool FVFXForgeVFXAssetsToolset::ValidateFlipbook(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureGameThread(OutResult)) return false;
	FString TexturePath;
	int32 Rows = 0, Columns = 0, Frames = 0;
	if (!ReadString(Input, TEXT("texture_path"), TexturePath, OutResult)
		|| !ReadPositiveInteger(Input, TEXT("rows"), Rows, OutResult, 256)
		|| !ReadPositiveInteger(Input, TEXT("columns"), Columns, OutResult, 256)
		|| !ReadPositiveInteger(Input, TEXT("frame_count"), Frames, OutResult, 65536)) return false;
	UTexture2D* Texture = LoadObject<UTexture2D>(nullptr, *TexturePath);
	if (!Texture)
	{
	OutResult = MakeVFXAssetsError(TEXT("ASSET_NOT_FOUND"), TEXT("texture_path does not resolve to UTexture2D."));
		return false;
	}
	TArray<TSharedPtr<FJsonValue>> Issues;
	auto Issue = [&Issues](const FString& Text) { Issues.Add(MakeShared<FJsonValueString>(Text)); };
	const int64 Width = Texture->Source.GetSizeX();
	const int64 Height = Texture->Source.GetSizeY();
	const int64 Capacity = static_cast<int64>(Rows) * static_cast<int64>(Columns);
	if (static_cast<int64>(Frames) > Capacity) Issue(TEXT("frame_count exceeds rows*columns"));
	if (Width <= 0 || Height <= 0) Issue(TEXT("texture source dimensions are unavailable"));
	else
	{
		if (Width % Columns != 0) Issue(TEXT("width is not divisible by columns"));
		if (Height % Rows != 0) Issue(TEXT("height is not divisible by rows"));
	}
	const FString ActualCompName = DescribeVFXTextureCompression(Texture->CompressionSettings);
	if (ActualCompName.StartsWith(TEXT("Unsupported")))
	{
		Issue(FString::Printf(TEXT("compression setting '%s' is not an admitted VFX texture format"), *ActualCompName));
	}
	FString ExpectedCompressionRaw;
	if (Input->TryGetStringField(TEXT("expected_compression"), ExpectedCompressionRaw) && !ExpectedCompressionRaw.IsEmpty())
	{
		TextureCompressionSettings ExpectedComp = TC_Default;
		bool bExpectedReqLinear = false;
		FString ExpectedCanonical;
		if (!ParseVFXTextureCompression(ExpectedCompressionRaw, ExpectedComp, bExpectedReqLinear, ExpectedCanonical))
		{
			OutResult = MakeVFXAssetsError(TEXT("INVALID_COMPRESSION_SETTING"), FString::Printf(TEXT("Invalid expected_compression '%s'."), *ExpectedCompressionRaw));
			return false;
		}
		if (Texture->CompressionSettings != ExpectedComp)
		{
			Issue(FString::Printf(TEXT("compression_settings mismatch: actual %s != expected %s"), *ActualCompName, *ExpectedCanonical));
		}
		if (bExpectedReqLinear && Texture->SRGB)
		{
			Issue(FString::Printf(TEXT("linear compression %s conflicts with Texture->SRGB=true"), *ExpectedCanonical));
		}
	}
	bool bExpectedSrgb = false;
	if (Input->TryGetBoolField(TEXT("expected_srgb"), bExpectedSrgb))
	{
		if ((Texture->SRGB != 0) != bExpectedSrgb)
		{
			Issue(FString::Printf(TEXT("srgb mismatch: actual %s != expected %s"), Texture->SRGB ? TEXT("true") : TEXT("false"), bExpectedSrgb ? TEXT("true") : TEXT("false")));
		}
	}

	bool bAllowOpaqueAlpha = (
		Texture->CompressionSettings == TC_VectorDisplacementmap
		|| Texture->CompressionSettings == TC_Normalmap
		|| Texture->CompressionSettings == TC_Masks
		|| Texture->CompressionSettings == TC_Grayscale
	);
	bool bExplicitOpaqueOpt = false;
	if (Input->TryGetBoolField(TEXT("allow_opaque_alpha"), bExplicitOpaqueOpt) && bExplicitOpaqueOpt)
	{
		bAllowOpaqueAlpha = true;
	}

	bool bUsesAlpha = false;
	bool bAllZeroAlpha = false;
	bool bAlphaInspectedFromAssetSource = false;
	if (Texture->Source.IsValid())
	{
		FImage SourceMip0;
		if (Texture->Source.GetMipImage(SourceMip0, 0))
		{
			bool bFmtAlpha = false;
			InspectFImageAlpha(SourceMip0, bFmtAlpha, bUsesAlpha, bAllZeroAlpha);
			bAlphaInspectedFromAssetSource = true;
		}
	}
	if (!bAlphaInspectedFromAssetSource)
	{
		FString SourceFilename;
		FString RecordedSha256;
#if WITH_EDITORONLY_DATA
		if (Texture->AssetImportData) SourceFilename = Texture->AssetImportData->GetFirstFilename();
		if (UPackage* Pkg = Texture->GetOutermost())
		{
			RecordedSha256 = Pkg->GetMetaData().GetValue(Texture, TEXT("VFXForge.SourceSHA256"));
		}
#endif
		if (RecordedSha256.IsEmpty())
		{
			Issue(TEXT("alpha_unverified: Texture->Source is unavailable and VFXForge.SourceSHA256 metadata is missing"));
		}
		else if (!SourceFilename.IsEmpty() && IFileManager::Get().FileExists(*SourceFilename))
		{
			TArray<uint8> Bytes;
			FString DiskSha256;
			TSharedPtr<FJsonObject> Ignore;
			if (LoadAndHash(SourceFilename, Bytes, DiskSha256, Ignore))
			{
				if (!DiskSha256.Equals(RecordedSha256, ESearchCase::IgnoreCase))
				{
					Issue(TEXT("external source file SHA-256 drifted from imported VFXForge.SourceSHA256 provenance"));
				}
				else
				{
					FSourceImageInfo Image;
					if (InspectImageBytes(Bytes, Image, Ignore))
					{
						bUsesAlpha = Image.bUsesAlpha;
						bAllZeroAlpha = Image.bAllZeroAlpha;
						bAlphaInspectedFromAssetSource = true;
					}
				}
			}
		}
		else
		{
			Issue(TEXT("alpha_unverified: Texture->Source is unavailable and verified source file is missing"));
		}
	}
	if (bAlphaInspectedFromAssetSource && !bUsesAlpha && !bAllowOpaqueAlpha)
	{
		if (bAllZeroAlpha)
		{
			Issue(TEXT("texture alpha channel is completely empty (all alpha == 0); pass allow_opaque_alpha=true only for intentional Black_To_Alpha additive fire"));
		}
		else
		{
			Issue(TEXT("texture has no used transparency (all alpha == 255 or unavailable; pass allow_opaque_alpha=true for additive RGB or data passes)"));
		}
	}

	bool bBindingChecked = false;
	bool bSubImageMatches = false;
	bool bParticleSubUV = false;
	FString SystemPath;
	if (Input->TryGetStringField(TEXT("niagara_system_path"), SystemPath) && !SystemPath.IsEmpty())
	{
		FString EmitterName;
		double RendererNumber = -1.0;
		if (!Input->TryGetStringField(TEXT("emitter_name"), EmitterName) || EmitterName.IsEmpty()
			|| !Input->TryGetNumberField(TEXT("renderer_index"), RendererNumber)
			|| RendererNumber < 0.0 || FMath::FloorToDouble(RendererNumber) != RendererNumber)
		{
	OutResult = MakeVFXAssetsError(TEXT("INVALID_ARGUMENT"), TEXT("emitter_name and a non-negative whole renderer_index are required with niagara_system_path."));
			return false;
		}
		UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *SystemPath);
		UNiagaraSpriteRendererProperties* Renderer = System
			? ResolveSpriteRenderer(*System, EmitterName, static_cast<int32>(RendererNumber))
			: nullptr;
		if (!Renderer)
		{
			Issue(TEXT("requested Niagara renderer is not a Sprite Renderer"));
		}
		else
		{
			bBindingChecked = true;
			bSubImageMatches = FMath::IsNearlyEqual(Renderer->SubImageSize.X, static_cast<float>(Columns))
				&& FMath::IsNearlyEqual(Renderer->SubImageSize.Y, static_cast<float>(Rows));
			bParticleSubUV = MaterialUsesParticleSubUV(Renderer->Material);
			if (!bSubImageMatches) Issue(TEXT("Sprite renderer SubImageSize does not match columns/rows"));
			if (!bParticleSubUV) Issue(TEXT("Sprite renderer material does not contain ParticleSubUV"));
		}
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetBoolField(TEXT("valid"), Issues.IsEmpty());
	OutResult->SetStringField(TEXT("texture_path"), Texture->GetPathName());
	OutResult->SetNumberField(TEXT("width"), Width);
	OutResult->SetNumberField(TEXT("height"), Height);
	OutResult->SetNumberField(TEXT("cell_width"), Columns > 0 ? Width / Columns : 0);
	OutResult->SetNumberField(TEXT("cell_height"), Rows > 0 ? Height / Rows : 0);
	OutResult->SetNumberField(TEXT("frame_capacity"), Rows * Columns);
	OutResult->SetNumberField(TEXT("frame_count"), Frames);
	OutResult->SetBoolField(TEXT("uses_transparency"), bUsesAlpha);
	OutResult->SetStringField(TEXT("compression"), StaticEnum<TextureCompressionSettings>()->GetNameStringByValue(Texture->CompressionSettings));
	// Runtime/platform mip data may not exist yet for a newly imported unsaved
	// texture (and is intentionally unavailable under NullRHI automation). Source
	// mip count is the deterministic editor-side validation value.
	OutResult->SetNumberField(TEXT("mip_count"), Texture->Source.GetNumMips());
	OutResult->SetNumberField(TEXT("estimated_texture_memory_bytes"), Texture->CalcTextureMemorySizeEnum(TMC_AllMips));
	OutResult->SetBoolField(TEXT("binding_checked"), bBindingChecked);
	OutResult->SetBoolField(TEXT("sub_image_size_matches"), bSubImageMatches);
	OutResult->SetBoolField(TEXT("particle_subuv_material"), bParticleSubUV);
	OutResult->SetArrayField(TEXT("issues"), Issues);
	return true;
}

bool FVFXForgeVFXAssetsToolset::ImportVdbSequence(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureGameThread(OutResult)) return false;
	FString RequestedSource, Destination, Source, PackageName, AssetName, ObjectPath;
	bool bSave = false;
	if (!ReadString(Input, TEXT("source_path"), RequestedSource, OutResult)
		|| !ReadString(Input, TEXT("destination"), Destination, OutResult)
		|| !ResolveAllowedSource(RequestedSource, Source, OutResult)
		|| !ResolveDestination(Destination, PackageName, AssetName, ObjectPath, OutResult)
		|| !ReadBool(Input, TEXT("save_asset"), bSave, OutResult)) return false;
	if (!FPaths::GetExtension(Source, false).Equals(TEXT("vdb"), ESearchCase::IgnoreCase))
	{
	OutResult = MakeVFXAssetsError(TEXT("INVALID_SOURCE_TYPE"), TEXT("import_vdb_sequence accepts direct .vdb files only."));
		return false;
	}
	TArray<uint8> Bytes;
	FString Sha256;
	FOpenVDBPreviewData Preview;
	if (!LoadAndHash(Source, Bytes, Sha256, OutResult)) return false;
	if (!LoadOpenVDBPreviewData(Source, &Preview) || Preview.GridInfo.IsEmpty())
	{
	OutResult = MakeVFXAssetsError(TEXT("VDB_INSPECTION_FAILED"), TEXT("UE's OpenVDB reader found no importable grids."));
		return false;
	}

	USparseVolumeTextureFactory* Factory = NewObject<USparseVolumeTextureFactory>();
	UAssetImportTask* Task = NewObject<UAssetImportTask>();
	Task->Filename = Source;
	Task->DestinationPath = FPackageName::GetLongPackagePath(PackageName);
	Task->DestinationName = AssetName;
	Task->bReplaceExisting = false;
	Task->bAutomated = true;
	Task->bSave = false;
	Task->bAsync = false;
	Task->Factory = Factory;
	FAssetToolsModule::GetModule().Get().ImportAssetTasks({ Task });
	USparseVolumeTexture* Asset = Task->GetObjects().Num() == 1 ? Cast<USparseVolumeTexture>(Task->GetObjects()[0]) : nullptr;
	if (!Asset)
	{
	OutResult = MakeVFXAssetsError(TEXT("IMPORT_FAILED"), TEXT("UE's native Sparse Volume Texture factory did not create exactly one asset."));
		return false;
	}
	SetProvenance(*Asset, Source, Sha256, TEXT("openvdb"));
	Asset->PostEditChange();
	if (bSave && !UEditorLoadingAndSavingUtils::SavePackages({ Asset->GetOutermost() }, false))
	{
		RemoveCreatedAsset(*Asset);
	OutResult = MakeVFXAssetsError(TEXT("SAVE_FAILED"), TEXT("The imported Sparse Volume Texture could not be saved and was removed."));
		return false;
	}
	TSharedRef<FJsonObject> Report = BuildVdbInspection(Source, Sha256, Bytes.Num(), Preview);
	Report->SetStringField(TEXT("asset_path"), Asset->GetPathName());
	Report->SetNumberField(TEXT("imported_frame_count"), Asset->GetNumFrames());
	Report->SetStringField(TEXT("volume_resolution"), Asset->GetVolumeResolution().ToString());
	Report->SetBoolField(TEXT("saved"), bSave);
	const FString ReportPath = WriteImportReport(Report, AssetName);
	OutResult = Report;
	OutResult->SetStringField(TEXT("report_path"), ReportPath);
	OutResult->SetBoolField(TEXT("report_written"), !ReportPath.IsEmpty());
	return true;
}

bool FVFXForgeVFXAssetsToolset::ValidateVdbAsset(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureGameThread(OutResult)) return false;
	FString AssetPath;
	if (!ReadString(Input, TEXT("asset_path"), AssetPath, OutResult)) return false;
	USparseVolumeTexture* Asset = LoadObject<USparseVolumeTexture>(nullptr, *AssetPath);
	if (!Asset)
	{
	OutResult = MakeVFXAssetsError(TEXT("ASSET_NOT_FOUND"), TEXT("asset_path does not resolve to a Sparse Volume Texture."));
		return false;
	}
	TArray<TSharedPtr<FJsonValue>> Issues;
	auto Issue = [&Issues](const FString& Text) { Issues.Add(MakeShared<FJsonValueString>(Text)); };
	if (Asset->GetNumFrames() < 1) Issue(TEXT("asset has no frames"));
	const FIntVector Resolution = Asset->GetVolumeResolution();
	if (Resolution.GetMin() <= 0) Issue(TEXT("volume resolution is invalid"));
	if (Asset->GetNumMipLevels() < 1) Issue(TEXT("asset has no mip levels"));
	double ExpectedFrames = 0.0;
	if (Input->TryGetNumberField(TEXT("expected_frames"), ExpectedFrames))
	{
		if (ExpectedFrames < 1.0 || FMath::FloorToDouble(ExpectedFrames) != ExpectedFrames)
		{
	OutResult = MakeVFXAssetsError(TEXT("INVALID_ARGUMENT"), TEXT("expected_frames must be a positive whole number."));
			return false;
		}
		if (Asset->GetNumFrames() != static_cast<int32>(ExpectedFrames)) Issue(TEXT("frame count does not match expected_frames"));
	}
	bool bMaterialChecked = false;
	bool bVolumeDomain = false;
	bool bSamplesAsset = false;
	FString MaterialPath;
	if (Input->TryGetStringField(TEXT("material_path"), MaterialPath) && !MaterialPath.IsEmpty())
	{
		UMaterialInterface* Interface = LoadObject<UMaterialInterface>(nullptr, *MaterialPath);
		UMaterial* Material = ResolveBaseMaterial(Interface);
		if (!Material) Issue(TEXT("material_path does not resolve to a Material"));
		else
		{
			bMaterialChecked = true;
			bVolumeDomain = Material->MaterialDomain == MD_Volume;
			for (UMaterialExpression* Expression : Material->GetExpressions())
			{
				const UMaterialExpressionSparseVolumeTextureBase* Sample = Cast<UMaterialExpressionSparseVolumeTextureBase>(Expression);
				if (Sample && Sample->SparseVolumeTexture == Asset)
				{
					bSamplesAsset = true;
					break;
				}
			}
			if (!bVolumeDomain) Issue(TEXT("material is not Volume domain"));
			if (!bSamplesAsset) Issue(TEXT("material does not sample this Sparse Volume Texture"));
		}
	}
	FResourceSizeEx ResourceSize(EResourceSizeMode::EstimatedTotal);
	Asset->GetResourceSizeEx(ResourceSize);
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetBoolField(TEXT("valid"), Issues.IsEmpty());
	OutResult->SetStringField(TEXT("asset_path"), Asset->GetPathName());
	OutResult->SetNumberField(TEXT("frame_count"), Asset->GetNumFrames());
	OutResult->SetStringField(TEXT("volume_resolution"), Resolution.ToString());
	OutResult->SetNumberField(TEXT("mip_count"), Asset->GetNumMipLevels());
	OutResult->SetStringField(TEXT("format_a"), GetPixelFormatString(Asset->GetFormat(0)));
	OutResult->SetStringField(TEXT("format_b"), GetPixelFormatString(Asset->GetFormat(1)));
	OutResult->SetStringField(TEXT("frame_transform"), Asset->GetFrameTransform().ToHumanReadableString());
	OutResult->SetNumberField(TEXT("estimated_memory_bytes"), static_cast<double>(ResourceSize.GetTotalMemoryBytes()));
	OutResult->SetBoolField(TEXT("material_checked"), bMaterialChecked);
	OutResult->SetBoolField(TEXT("material_volume_domain"), bVolumeDomain);
	OutResult->SetBoolField(TEXT("material_samples_asset"), bSamplesAsset);
	OutResult->SetArrayField(TEXT("issues"), Issues);
	return true;
}

bool FVFXForgeVFXAssetsToolset::CreateVdbMaterial(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureGameThread(OutResult)) return false;
	FString AssetPath, Destination, PackageName, AssetName, ObjectPath;
	bool bSave = false;
	if (!ReadString(Input, TEXT("vdb_asset_path"), AssetPath, OutResult)
		|| !ReadString(Input, TEXT("destination"), Destination, OutResult)
		|| !ResolveDestination(Destination, PackageName, AssetName, ObjectPath, OutResult)
		|| !ReadBool(Input, TEXT("save_asset"), bSave, OutResult)) return false;
	USparseVolumeTexture* Asset = LoadObject<USparseVolumeTexture>(nullptr, *AssetPath);
	if (!Asset)
	{
	OutResult = MakeVFXAssetsError(TEXT("ASSET_NOT_FOUND"), TEXT("vdb_asset_path does not resolve to a Sparse Volume Texture."));
		return false;
	}
	UPackage* Package = CreatePackage(*PackageName);
	UMaterialFactoryNew* Factory = NewObject<UMaterialFactoryNew>();
	UMaterial* Material = Cast<UMaterial>(Factory->FactoryCreateNew(
		UMaterial::StaticClass(), Package, FName(*AssetName), RF_Public | RF_Standalone | RF_Transactional, nullptr, GWarn));
	if (!Material)
	{
	OutResult = MakeVFXAssetsError(TEXT("CREATE_FAILED"), TEXT("Could not create the VDB Material."));
		return false;
	}
	Material->MaterialDomain = MD_Volume;
	Material->BlendMode = BLEND_Additive;
	Material->SetUsageByFlag(MATUSAGE_HeterogeneousVolumes, true);

	auto NewExpression = [Material](UClass* Class, int32 X, int32 Y)
	{
		return UMaterialEditingLibrary::CreateMaterialExpression(Material, Class, X, Y);
	};
	UMaterialExpressionSparseVolumeTextureSampleParameter* Sample = Cast<UMaterialExpressionSparseVolumeTextureSampleParameter>(NewExpression(UMaterialExpressionSparseVolumeTextureSampleParameter::StaticClass(), -900, 0));
	UMaterialExpressionComponentMask* Density = Cast<UMaterialExpressionComponentMask>(NewExpression(UMaterialExpressionComponentMask::StaticClass(), -650, 0));
	UMaterialExpressionScalarParameter* DensityScale = Cast<UMaterialExpressionScalarParameter>(NewExpression(UMaterialExpressionScalarParameter::StaticClass(), -650, 180));
	UMaterialExpressionMultiply* Extinction = Cast<UMaterialExpressionMultiply>(NewExpression(UMaterialExpressionMultiply::StaticClass(), -380, 40));
	UMaterialExpressionVectorParameter* Tint = Cast<UMaterialExpressionVectorParameter>(NewExpression(UMaterialExpressionVectorParameter::StaticClass(), -380, 260));
	UMaterialExpressionScalarParameter* EmissiveScale = Cast<UMaterialExpressionScalarParameter>(NewExpression(UMaterialExpressionScalarParameter::StaticClass(), -380, 400));
	UMaterialExpressionMultiply* TintIntensity = Cast<UMaterialExpressionMultiply>(NewExpression(UMaterialExpressionMultiply::StaticClass(), -100, 300));
	UMaterialExpressionMultiply* Emissive = Cast<UMaterialExpressionMultiply>(NewExpression(UMaterialExpressionMultiply::StaticClass(), 150, 190));
	if (!Sample || !Density || !DensityScale || !Extinction || !Tint || !EmissiveScale || !TintIntensity || !Emissive)
	{
		RemoveCreatedAsset(*Material);
	OutResult = MakeVFXAssetsError(TEXT("CREATE_FAILED"), TEXT("One or more native VDB material expressions could not be created."));
		return false;
	}
	Sample->SparseVolumeTexture = Asset;
	Sample->ParameterName = TEXT("SparseVolumeTexture");
	Sample->ExpressionGUID = FGuid::NewGuid();
	Density->R = true; Density->G = false; Density->B = false; Density->A = false;
	Density->Input.Connect(0, Sample);
	DensityScale->ParameterName = TEXT("DensityScale");
	DensityScale->DefaultValue = 1.0f;
	Extinction->A.Connect(0, Density);
	Extinction->B.Connect(0, DensityScale);
	Tint->ParameterName = TEXT("EmissiveTint");
	Tint->DefaultValue = FLinearColor(1.0f, 0.28f, 0.04f, 1.0f);
	EmissiveScale->ParameterName = TEXT("EmissiveIntensity");
	EmissiveScale->DefaultValue = 2.0f;
	TintIntensity->A.Connect(0, Tint);
	TintIntensity->B.Connect(0, EmissiveScale);
	Emissive->A.Connect(0, TintIntensity);
	Emissive->B.Connect(0, Extinction);
	const bool bOpacityConnected = UMaterialEditingLibrary::ConnectMaterialProperty(Extinction, TEXT(""), MP_Opacity);
	const bool bEmissiveConnected = UMaterialEditingLibrary::ConnectMaterialProperty(Emissive, TEXT(""), MP_EmissiveColor);
	if (!bOpacityConnected || !bEmissiveConnected)
	{
		RemoveCreatedAsset(*Material);
	OutResult = MakeVFXAssetsError(TEXT("CREATE_FAILED"), TEXT("The Volume material outputs could not be connected."));
		return false;
	}
	Material->PostEditChange();
	UMaterialEditingLibrary::RecompileMaterial(Material);
	Material->EnsureIsComplete();
	if (Material->IsCompiling() || Material->IsCompilingOrHadCompileError(GMaxRHIShaderPlatform))
	{
		RemoveCreatedAsset(*Material);
	OutResult = MakeVFXAssetsError(TEXT("COMPILE_ERRORS"), TEXT("The VDB Material did not compile and was removed."));
		return false;
	}
	FAssetRegistryModule::AssetCreated(Material);
	Package->MarkPackageDirty();
	if (bSave && !UEditorLoadingAndSavingUtils::SavePackages({ Package }, false))
	{
		RemoveCreatedAsset(*Material);
	OutResult = MakeVFXAssetsError(TEXT("SAVE_FAILED"), TEXT("The VDB Material could not be saved and was removed."));
		return false;
	}
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("material_path"), Material->GetPathName());
	OutResult->SetStringField(TEXT("vdb_asset_path"), Asset->GetPathName());
	OutResult->SetStringField(TEXT("material_domain"), TEXT("Volume"));
	OutResult->SetBoolField(TEXT("used_with_heterogeneous_volumes"), Material->GetUsageByFlag(MATUSAGE_HeterogeneousVolumes));
	OutResult->SetBoolField(TEXT("saved"), bSave);
	return true;
}

bool FVFXForgeVFXAssetsToolset::ConsumeVfxAssetManifest(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	return FVFXForgeManifestConsumer::ConsumeManifest(Input, OutResult);
}

bool FVFXForgeVFXAssetsToolset::VerifyManifestRenderTruth(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	return FVFXForgeRenderVerifier::VerifyManifestRenderTruthJson(Input, OutResult);
}

bool FVFXForgeVFXAssetsToolset::VerifyMaterialParameterInfluence(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	return FVFXForgeRenderVerifier::VerifyMaterialParameterInfluenceJson(Input, OutResult);
}

bool FVFXForgeVFXAssetsToolset::VerifyTextureGpuFidelity(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	return FVFXForgeTextureFidelityVerifier::VerifyTextureGpuFidelityFromJson(Input, OutResult);
}
