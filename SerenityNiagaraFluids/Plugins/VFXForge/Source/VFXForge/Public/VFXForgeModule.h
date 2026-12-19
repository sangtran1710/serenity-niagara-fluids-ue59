#pragma once

#include "Modules/ModuleManager.h"

class FVFXForgeModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	void ExtendMaterialAsset(UObject* Asset);
	FDelegateHandle AssetOpenedHandle;
	TArray<TWeakPtr<class FTabManager>> MaterialTabManagers;
	TSharedRef<class SDockTab> SpawnNavigatorTab(const class FSpawnTabArgs& Args);
	TSharedRef<class SDockTab> SpawnNiagaraNavigatorTab(const class FSpawnTabArgs& Args);
	void RegisterMenus();
};
