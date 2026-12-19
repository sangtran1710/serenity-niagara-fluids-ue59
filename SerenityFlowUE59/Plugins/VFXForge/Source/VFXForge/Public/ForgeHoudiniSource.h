#pragma once
#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "ForgeHoudiniSource.generated.h"

/** Editor-only link to an editable HIP. No Houdini Engine runtime dependency. */
UCLASS(NotBlueprintable)
class VFXFORGE_API UForgeHoudiniSource final : public UObject
{
 GENERATED_BODY()
public:
 UPROPERTY(VisibleAnywhere,Category="Source Art") FGuid JobId;
 UPROPERTY(VisibleAnywhere,Category="Source Art") FString ManifestRelative;
 virtual bool IsEditorOnly() const override{return true;}
 virtual void GetAssetRegistryTags(FAssetRegistryTagsContext Context) const override;
};
