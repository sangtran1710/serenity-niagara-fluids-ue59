#pragma once

#include "CoreMinimal.h"
#include "VFXForgeMaterialOperationModel.h"
#include "VFXForgeMaterialFunctionExtraction.h"

struct FVFXForgeMaterialEditSession
{
	FString Id;
	FString TargetAssetPath;
	FString CreatedAtUtc;
	FString BaselineFingerprint;
    FString ExtractionBaselineCheckpoint;
	TArray<FVFXForgeMaterialStagedOperation> StagedOperations;
	// Set only by the deterministic cleanup planner, in a fresh session. Locked against mixed edits.
	bool bGraphCleanup = false;
	FIntPoint CleanupRootPosition = FIntPoint::ZeroValue;
	TSharedPtr<FJsonObject> CleanupReport;
	FString CleanupBaselineSignature;
	TMap<FGuid, FString> CleanupPresentationLabels;
    TSharedPtr<FVFXForgeFunctionExtractionPlan> ExtractionPlan;
    TSharedPtr<FVFXForgeFunctionExtractionPreview> ExtractionPreview;
};

class VFXFORGE_API FVFXForgeMaterialEditSessionStore
{
public:
	static constexpr int32 MaxSessions = 64;
	// Layout passes stage one move per node and comment, so large graphs need room beyond edits.
	static constexpr int32 MaxOperationsPerSession = 1024;

	bool Create(const FString& TargetAssetPath, const FString& BaselineFingerprint, FString& OutSessionId);
	bool Get(const FString& SessionId, FVFXForgeMaterialEditSession& OutSession) const;
	bool Cancel(const FString& SessionId, FVFXForgeMaterialEditSession& OutSession);
	bool AddOperation(const FString& SessionId, const FVFXForgeMaterialStagedOperation& Operation, FString& OutErrorCode);
	bool AddOperations(const FString& SessionId, const TArray<FVFXForgeMaterialStagedOperation>& Operations, FString& OutErrorCode);
	bool SetCleanupPlan(const FString& SessionId, const struct FVFXForgeMaterialCleanupPlan& Plan, FString& OutErrorCode);
	void Reset();
    bool SetExtractionPlan(const FString& SessionId, const FVFXForgeFunctionExtractionPlan& Plan,
        TSharedPtr<FVFXForgeFunctionExtractionPreview> Preview, FString& OutErrorCode);

private:
	TMap<FString, FVFXForgeMaterialEditSession> Sessions;
};
