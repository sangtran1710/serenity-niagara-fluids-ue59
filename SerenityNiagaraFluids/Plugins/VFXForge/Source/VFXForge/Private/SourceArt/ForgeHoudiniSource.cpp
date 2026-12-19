#include "ForgeHoudiniSource.h"
#include "UObject/AssetRegistryTagsContext.h"
void UForgeHoudiniSource::GetAssetRegistryTags(FAssetRegistryTagsContext Context) const
{
 Super::GetAssetRegistryTags(Context);
 Context.AddTag(FAssetRegistryTag(TEXT("ForgeSource.JobId"),JobId.ToString(EGuidFormats::DigitsWithHyphensLower),FAssetRegistryTag::TT_Alphabetical));
 Context.AddTag(FAssetRegistryTag(TEXT("ForgeSource.Application"),TEXT("houdini"),FAssetRegistryTag::TT_Alphabetical));
 Context.AddTag(FAssetRegistryTag(TEXT("ForgeSource.Manifest"),ManifestRelative,FAssetRegistryTag::TT_Hidden));
}
