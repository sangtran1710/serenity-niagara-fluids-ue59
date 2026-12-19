#pragma once

#include "CoreMinimal.h"
#include "VFXForgeToolRegistry.h"

/** Registers scene / actor tools into the VFX Forge tool registry. */
class VFXFORGE_API FVFXForgeSceneToolset
{
public:
	void RegisterTools(FVFXForgeToolRegistry& Registry);

private:
	bool SpawnActor(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool DestroyActors(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool FindActors(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool SetTransform(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool GetTransform(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool SetActorLabel(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool SetViewportCamera(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool TakeViewportScreenshot(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool StartRealtimeViewportCaptureSequence(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool GetRealtimeViewportCaptureSequence(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool StartPIEViewportCaptureSequence(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool GetPIEViewportCaptureSequence(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
};
