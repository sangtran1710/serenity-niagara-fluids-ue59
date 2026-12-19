#pragma once

#include "CoreMinimal.h"
#include "VFXForgeToolRegistry.h"

/** Controlled import and validation for externally authored VFX textures and OpenVDB sequences. */
class VFXFORGE_API FVFXForgeVFXAssetsToolset
{
public:
	void RegisterTools(FVFXForgeToolRegistry& Registry);

private:
	bool ApproveSourceArtImport(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& OutResult) const;
	bool ApplySourceArtImport(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& OutResult) const;
	bool PreviewSourceArtImport(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& OutResult) const;
	bool ExportSourceArtJob(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& OutResult) const;
	bool PollSourceArtExport(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& OutResult) const;
	bool PlanSourceArtJob(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& OutResult) const;
	bool CreateSourceArtJob(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& OutResult) const;
	bool PreviewSourceArtJob(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool InspectSourceArtLink(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool PreviewSourceArtRelocation(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool InspectSource(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool ImportFlipbook(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool ValidateFlipbook(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool ImportVdbSequence(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool ValidateVdbAsset(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool CreateVdbMaterial(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool ConsumeVfxAssetManifest(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool VerifyManifestRenderTruth(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool VerifyMaterialParameterInfluence(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool VerifyTextureGpuFidelity(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
};
