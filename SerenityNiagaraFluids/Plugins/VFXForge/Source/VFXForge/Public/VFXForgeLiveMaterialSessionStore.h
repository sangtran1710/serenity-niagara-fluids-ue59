#pragma once

#include "CoreMinimal.h"

class AActor;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UPrimitiveComponent;
class UWorld;

struct FVFXForgeLiveMaterialSession
{
	FString Id;
	FString TargetKey;
	FString WorldContext;
	int32 MaterialSlotIndex = INDEX_NONE;
	TWeakObjectPtr<AActor> Actor;
	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<UPrimitiveComponent> Component;
	TWeakObjectPtr<UMaterialInterface> OriginalMaterial;
	TWeakObjectPtr<UMaterialInstanceDynamic> DynamicMaterial;

	// Phase 3E: Iteration Metadata
	int32 IterationIndex = 0;
	FString LastHash;
	double LastLuminance = 0.0;
	FString LastArtifactPath;
	FString LastTimestamp;
};

class FVFXForgeLiveMaterialSessionStore final
{
public:
	static constexpr int32 MaxSessions = 64;

	bool Add(FVFXForgeLiveMaterialSession&& Session, FString& OutErrorCode);
	FVFXForgeLiveMaterialSession* Find(const FString& SessionId);
	bool Remove(const FString& SessionId, FVFXForgeLiveMaterialSession& OutSession);
	void PruneStale();
	void RestoreAndRemoveForWorld(UWorld& World);
	void RestoreAndReset();

private:
	void RestoreIfExactMid(FVFXForgeLiveMaterialSession& Session, UWorld* ExpectedWorld);
	void RemoveSession(const FString& SessionId);

	TMap<FString, FVFXForgeLiveMaterialSession> Sessions;
	TMap<FString, FString> TargetToSessionId;
};
