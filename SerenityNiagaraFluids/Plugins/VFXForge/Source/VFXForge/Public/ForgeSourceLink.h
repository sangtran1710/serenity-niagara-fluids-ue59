#pragma once
#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "ForgeSourceLink.generated.h"

/** Editor-only pointer. Output contracts belong exclusively to the manifest. */
UCLASS(NotBlueprintable)
class VFXFORGE_API UForgeSourceLink final : public UObject
{
 GENERATED_BODY()
public:
 UPROPERTY(VisibleAnywhere, Category="Source Art")
 FGuid JobId;
 /** Project-relative hint; job discovery must still validate unique Job ID. */
 UPROPERTY(VisibleAnywhere, Category="Source Art")
 FString ManifestHint;
 virtual bool IsEditorOnly() const override { return true; }
 virtual void GetAssetRegistryTags(FAssetRegistryTagsContext Context) const override;
};
