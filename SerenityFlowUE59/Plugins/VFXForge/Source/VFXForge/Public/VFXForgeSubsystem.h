#pragma once

#include "CoreMinimal.h"
#include "EditorSubsystem.h"
#include "VFXForgeMaterialEditSessionStore.h"
#include "VFXForgeMaterialPlanStore.h"
#include "VFXForgeMaterialAnalysisToolset.h"
#include "VFXForgeMaterialInstanceToolset.h"
#include "VFXForgeLiveMaterialSessionStore.h"
#include "VFXForgeKnowledgeGateway.h"
#include "VFXForgeMaterialRuntimeToolset.h"
#include "VFXForgeMaterialToolset.h"
#include "VFXForgeMcpServer.h"
#include "VFXForgeAssetRegistryToolset.h"
#include "VFXForgeBlueprintToolset.h"
#include "VFXForgeNiagaraToolset.h"
#include "VFXForgePythonToolset.h"
#include "VFXForgeSceneToolset.h"
#include "VFXForgeToolRegistry.h"
#include "VFXForgeVFXAssetsToolset.h"
#include "VFXForgeVFXReviewToolset.h"
#include "VFXForgeSubsystem.generated.h"

class UWorld;

UCLASS()
class VFXFORGE_API UVFXForgeSubsystem final : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	FVFXForgeToolRegistry& GetToolRegistry();
	const FVFXForgeToolRegistry& GetToolRegistry() const;

	bool StartMcpServer();
	void StopMcpServer();
	bool IsMcpServerRunning() const;

private:
	void RegisterBuiltInTools();
	void RegisterLiveMaterialLifecycleDelegates();
	void UnregisterLiveMaterialLifecycleDelegates();
	void HandlePrePIEEnded(bool bIsSimulating);
	void HandleWorldCleanup(UWorld* World, bool bSessionEnded, bool bCleanupResources);

	TUniquePtr<FVFXForgeToolRegistry> ToolRegistry;
	TUniquePtr<FVFXForgeKnowledgeGateway> KnowledgeGateway;
	TUniquePtr<FVFXForgeMaterialEditSessionStore> MaterialEditSessionStore;
	TUniquePtr<FVFXForgeMaterialPlanStore> MaterialPlanStore;
	TUniquePtr<FVFXForgeMaterialAnalysisToolset> MaterialAnalysisToolset;
	TUniquePtr<FVFXForgeMaterialToolset> MaterialToolset;
	TUniquePtr<FVFXForgeMaterialInstanceToolset> MaterialInstanceToolset;
	TUniquePtr<FVFXForgeLiveMaterialSessionStore> LiveMaterialSessionStore;
	TUniquePtr<FVFXForgeMaterialRuntimeToolset> MaterialRuntimeToolset;
	TUniquePtr<FVFXForgeAssetRegistryToolset> AssetRegistryToolset;
	TUniquePtr<FVFXForgeBlueprintToolset> BlueprintToolset;
	TUniquePtr<FVFXForgeSceneToolset> SceneToolset;
	TUniquePtr<FVFXForgePythonToolset> PythonToolset;
	TUniquePtr<FVFXForgeNiagaraToolset> NiagaraToolset;
	TUniquePtr<FVFXForgeVFXAssetsToolset> VFXAssetsToolset;
	TUniquePtr<FVFXForgeVFXReviewToolset> VFXReviewToolset;
	TSharedPtr<FVFXForgeMcpServer> McpServer;
	FDelegateHandle PrePIEEndedDelegateHandle;
	FDelegateHandle WorldCleanupDelegateHandle;
};
