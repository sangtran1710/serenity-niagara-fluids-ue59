#include "VFXForgeTextureArtifactConsumer.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "EditorFramework/AssetImportData.h"
#include "Engine/Texture2D.h"
#include "Factories/TextureFactory.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#if WITH_EDITOR
#include "TextureCompiler.h"
#endif
#include "UObject/MetaData.h"
#include "UObject/Package.h"

namespace
{
UTexture2D* EnsureTinyConstantTexture(
	const FString& SharedMasterFolder,
	const FString& AssetName,
	uint8 R, uint8 G, uint8 B, uint8 A,
	TextureCompressionSettings Compression,
	bool bSrgb,
	FVFXSagaJournal& Journal,
	bool& bOutCreatedNew,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	bOutCreatedNew = false;
	const FString PackageName = SharedMasterFolder / AssetName;
	const FString ObjectPath = PackageName + TEXT(".") + AssetName;

	UTexture2D* Existing = FindObject<UTexture2D>(nullptr, *ObjectPath);
	if (!Existing && FPackageName::DoesPackageExist(PackageName))
	{
		Existing = LoadObject<UTexture2D>(nullptr, *ObjectPath);
	}
	if (Existing)
	{
		Journal.ReusedAssets.Add(Existing->GetPathName());
		return Existing;
	}

	IImageWrapperModule& ImgMod = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	TSharedPtr<IImageWrapper> Wrapper = ImgMod.CreateImageWrapper(EImageFormat::PNG);
	if (!Wrapper.IsValid())
	{
		OutErrorCode = TEXT("IMAGE_WRAPPER_FAILED");
		OutErrorMessage = TEXT("Could not create PNG image wrapper for shared neutral texture.");
		return nullptr;
	}
	constexpr int32 Size = 4;
	TArray<uint8> Pixels;
	Pixels.SetNumUninitialized(Size * Size * 4);
	for (int32 i = 0; i < Size * Size; ++i)
	{
		Pixels[i * 4 + 0] = B;
		Pixels[i * 4 + 1] = G;
		Pixels[i * 4 + 2] = R;
		Pixels[i * 4 + 3] = A;
	}
	if (!Wrapper->SetRaw(Pixels.GetData(), Pixels.Num(), Size, Size, ERGBFormat::BGRA, 8))
	{
		OutErrorCode = TEXT("IMAGE_ENCODE_FAILED");
		OutErrorMessage = TEXT("Failed to encode neutral texture PNG.");
		return nullptr;
	}
	const TArray64<uint8>& PngBytes = Wrapper->GetCompressed(100);

	UPackage* Package = CreatePackage(*PackageName);
	if (!Package)
	{
		OutErrorCode = TEXT("PACKAGE_CREATE_FAILED");
		OutErrorMessage = FString::Printf(TEXT("Could not create package %s."), *PackageName);
		return nullptr;
	}
	Package->MarkAsFullyLoaded();

	UTextureFactory* Factory = NewObject<UTextureFactory>();
	Factory->CompressionSettings = Compression;
	Factory->MipGenSettings = TMGS_NoMipmaps;
	Factory->LODGroup = TEXTUREGROUP_Effects;
	Factory->NoAlpha = false;
	Factory->bDeferCompression = false;

	const uint8* Buf = PngBytes.GetData();
	const uint8* BufEnd = Buf + PngBytes.Num();
	UTexture2D* Tex = Cast<UTexture2D>(Factory->FactoryCreateBinary(
		UTexture2D::StaticClass(),
		Package,
		*AssetName,
		RF_Public | RF_Standalone | RF_Transactional,
		nullptr,
		TEXT("png"),
		Buf,
		BufEnd,
		GWarn));
	if (!Tex)
	{
		Package->SetDirtyFlag(false);
		OutErrorCode = TEXT("NEUTRAL_TEXTURE_CREATE_FAILED");
		OutErrorMessage = FString::Printf(TEXT("Failed to create shared neutral texture %s."), *AssetName);
		return nullptr;
	}

	Tex->Modify();
	Tex->SRGB = bSrgb;
	Tex->CompressionSettings = Compression;
	Tex->MipGenSettings = TMGS_NoMipmaps;
	Tex->LODGroup = TEXTUREGROUP_Effects;
	Tex->AddressX = TA_Clamp;
	Tex->AddressY = TA_Clamp;
	Tex->PostEditChange();
#if WITH_EDITOR
	{
		UTexture* TexPtr = Tex;
		FTextureCompilingManager::Get().FinishCompilation(MakeArrayView(&TexPtr, 1));
	}
#endif
	FAssetRegistryModule::AssetCreated(Tex);
	Package->MarkPackageDirty();

	Journal.TrackCreated(Tex, /*bIsSharedMaster=*/true);
	bOutCreatedNew = true;
	return Tex;
}
} // namespace

FString FVFXForgeTextureArtifactConsumer::RoleToAssetSuffix(const FString& RoleKey)
{
	if (RoleKey == TEXT("beauty")) return TEXT("Beauty");
	if (RoleKey == TEXT("base_color")) return TEXT("BaseColor");
	if (RoleKey == TEXT("six_point_tlr")) return TEXT("SixPointTLR");
	if (RoleKey == TEXT("six_point_bbf")) return TEXT("SixPointBBF");
	if (RoleKey == TEXT("motion_vectors")) return TEXT("MotionVectors");
	if (RoleKey == TEXT("cutout_mask")) return TEXT("CutoutMask");
	if (RoleKey == TEXT("packed_masks")) return TEXT("PackedMasks");
	if (RoleKey == TEXT("normal")) return TEXT("Normal");
	if (RoleKey == TEXT("flowmap")) return TEXT("FlowMap");
	return FVFXForgeManifestIR::SanitizeAssetToken(RoleKey);
}

UTexture2D* FVFXForgeTextureArtifactConsumer::ImportOrReusePassTexture(
	const FVFXCanonicalPassIR& Spec,
	const FString& TargetFolder,
	const FString& SanitizedAssetName,
	bool bAllowReuse,
	FVFXSagaJournal& Journal,
	bool& bOutReused,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	bOutReused = false;
	const FString TexAssetName = FString::Printf(TEXT("T_%s_%s"), *SanitizedAssetName, *RoleToAssetSuffix(Spec.RoleKey));
	const FString PackageName = TargetFolder / TexAssetName;
	const FString ObjectPath = PackageName + TEXT(".") + TexAssetName;

	const TextureAddress DesiredAddr = Spec.bSeamless ? TA_Wrap : TA_Clamp;

	if (bAllowReuse)
	{
		UTexture2D* Existing = FindObject<UTexture2D>(nullptr, *ObjectPath);
		if (!Existing && FPackageName::DoesPackageExist(PackageName))
		{
			Existing = LoadObject<UTexture2D>(nullptr, *ObjectPath);
		}
		if (Existing)
		{
			FString ExistingSha;
			if (UPackage* Pkg = Existing->GetOutermost())
			{
				ExistingSha = Pkg->GetMetaData().GetValue(Existing, TEXT("VFXForge.SourceSHA256"));
			}
			if (!ExistingSha.IsEmpty()
				&& ExistingSha.Equals(Spec.ComputedSha256, ESearchCase::IgnoreCase)
				&& Existing->CompressionSettings == Spec.Compression
				&& (Existing->SRGB != 0) == Spec.bSrgb
				&& Existing->AddressX == DesiredAddr
				&& Existing->AddressY == DesiredAddr
				&& (Existing->bFlipGreenChannel != 0) == Spec.bFlipGreenChannel)
			{
				bOutReused = true;
				Journal.ReusedAssets.Add(Existing->GetPathName());
				return Existing;
			}
		}
	}

	UTextureFactory* Factory = NewObject<UTextureFactory>();
	Factory->CompressionSettings = Spec.Compression;
	Factory->MipGenSettings = Spec.bGenerateMips ? TMGS_FromTextureGroup : TMGS_NoMipmaps;
	Factory->LODGroup = TEXTUREGROUP_Effects;
	Factory->NoAlpha = false;
	Factory->bDeferCompression = false;
	Factory->bFlipNormalMapGreenChannel = Spec.bFlipGreenChannel;

	UPackage* Package = CreatePackage(*PackageName);
	if (!Package)
	{
		OutErrorCode = TEXT("PACKAGE_CREATE_FAILED");
		OutErrorMessage = FString::Printf(TEXT("Could not create package %s."), *PackageName);
		return nullptr;
	}
	Package->MarkAsFullyLoaded();

	const FString Extension = FPaths::GetExtension(Spec.DiskPath, false);
	const uint8* Buffer = Spec.Bytes.GetData();
	const uint8* BufferEnd = Buffer + Spec.Bytes.Num();

	// TaskGraph-safe direct FactoryCreateBinary (avoids UE 5.8 Interchange RecursionGuard crash).
	UTexture2D* Texture = Cast<UTexture2D>(Factory->FactoryCreateBinary(
		UTexture2D::StaticClass(),
		Package,
		*TexAssetName,
		RF_Public | RF_Standalone | RF_Transactional,
		nullptr,
		*Extension,
		Buffer,
		BufferEnd,
		GWarn));
	if (!Texture)
	{
		Package->SetDirtyFlag(false);
		OutErrorCode = TEXT("TEXTURE_IMPORT_FAILED");
		OutErrorMessage = FString::Printf(TEXT("UTextureFactory failed to decode %s into %s."), *Spec.DiskPath, *PackageName);
		return nullptr;
	}

	FAssetRegistryModule::AssetCreated(Texture);
	if (Texture->AssetImportData)
	{
		Texture->AssetImportData->Update(Spec.DiskPath);
	}
	Texture->Modify();
	Texture->SRGB = Spec.bSrgb;
	Texture->CompressionSettings = Spec.Compression;
	Texture->MipGenSettings = Spec.bGenerateMips ? TMGS_FromTextureGroup : TMGS_NoMipmaps;
	Texture->LODGroup = TEXTUREGROUP_Effects;
	Texture->AddressX = DesiredAddr;
	Texture->AddressY = DesiredAddr;
	Texture->bFlipGreenChannel = Spec.bFlipGreenChannel;

	FMetaData& Metadata = Package->GetMetaData();
	Metadata.SetValue(Texture, TEXT("VFXForge.SourcePath"), *Spec.DiskPath);
	Metadata.SetValue(Texture, TEXT("VFXForge.SourceSHA256"), *Spec.ComputedSha256);
	Metadata.SetValue(Texture, TEXT("VFXForge.SourceKind"), TEXT("manifest_texture_artifact"));
	Metadata.SetValue(Texture, TEXT("VFXForge.PassRole"), *Spec.RoleKey);

	Texture->PostEditChange();
#if WITH_EDITOR
	{
		UTexture* TexPtr = Texture;
		FTextureCompilingManager::Get().FinishCompilation(MakeArrayView(&TexPtr, 1));
	}
#endif
	Package->MarkPackageDirty();

	Journal.TrackCreated(Texture, /*bIsSharedMaster=*/false);
	return Texture;
}

UTexture2D* FVFXForgeTextureArtifactConsumer::EnsureNeutralMotionVectorTexture(
	const FString& SharedMasterFolder,
	FVFXSagaJournal& Journal,
	bool& bOutCreatedNew,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	// (128, 128, 0, 255) -> RG = (0.5019, 0.5019) ~ neutral zero motion vector!
	// Use 128 for exact mid-gray on 8-bit UNORM; shader decodes (RG - 128/255)*2 or (RG - 0.5)*2
	return EnsureTinyConstantTexture(
		SharedMasterFolder,
		TEXT("T_VFX_NeutralMotionVectors"),
		128, 128, 0, 255,
		TC_VectorDisplacementmap,
		false,
		Journal,
		bOutCreatedNew,
		OutErrorCode,
		OutErrorMessage);
}

UTexture2D* FVFXForgeTextureArtifactConsumer::EnsureFlatNormalTexture(
	const FString& SharedMasterFolder,
	FVFXSagaJournal& Journal,
	bool& bOutCreatedNew,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	return EnsureTinyConstantTexture(
		SharedMasterFolder,
		TEXT("T_VFX_FlatNormal"),
		128, 128, 255, 255,
		TC_Normalmap,
		false,
		Journal,
		bOutCreatedNew,
		OutErrorCode,
		OutErrorMessage);
}
