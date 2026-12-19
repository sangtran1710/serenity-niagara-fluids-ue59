#include "ForgeSourceLink.h"
#include "UObject/AssetRegistryTagsContext.h"
void UForgeSourceLink::GetAssetRegistryTags(FAssetRegistryTagsContext Context) const
{
 Super::GetAssetRegistryTags(Context);
 Context.AddTag(FAssetRegistryTag(TEXT("ForgeSource.JobId"),JobId.ToString(EGuidFormats::DigitsWithHyphensLower),FAssetRegistryTag::TT_Alphabetical));
 Context.AddTag(FAssetRegistryTag(TEXT("ForgeSource.ManifestHint"),ManifestHint,FAssetRegistryTag::TT_Hidden));
}
