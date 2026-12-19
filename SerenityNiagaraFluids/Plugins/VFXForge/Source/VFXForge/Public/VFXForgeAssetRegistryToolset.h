#pragma once

#include "CoreMinimal.h"
#include "VFXForgeToolRegistry.h"

/**
 * Bounded Asset Registry queries do not load assets.
 * inspect_static_mesh_sampling is the exception: it loads one requested StaticMesh for metadata and does not mutate it.
 */
class VFXFORGE_API FVFXForgeAssetRegistryToolset
{
public:
	void RegisterTools(FVFXForgeToolRegistry& Registry);

private:
	bool ListAssetsUnderPath(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool FindAssetsByClass(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool InspectAssetDependencies(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool AuditAssetDependencyClosure(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool InspectAssetReferencers(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool InspectStaticMeshSampling(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
};
