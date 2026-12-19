#pragma once

#include "CoreMinimal.h"

class FVFXForgeMaterialEditSessionStore;
struct FVFXForgeMaterialEditSession;
struct FVFXForgeMaterialStagedOperation;
class FVFXForgeMaterialPlanStore;
class FVFXForgeToolRegistry;

class VFXFORGE_API FVFXForgeMaterialToolset
{
public:
	explicit FVFXForgeMaterialToolset(
		FVFXForgeMaterialEditSessionStore& InSessionStore,
		FVFXForgeMaterialPlanStore& InPlanStore);

	void RegisterTools(FVFXForgeToolRegistry& Registry);

private:
	/** Creates a new, empty /Game/ UMaterial asset and immediately begins an edit session on it. */
	bool CreateMaterial(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
	bool InspectMaterial(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
	bool GetMaterialEditorContext(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
	bool InspectMaterialRegion(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
	bool TraceMaterialFlow(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
	bool BeginMaterialEdit(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
	bool GetMaterialEdit(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
	bool CancelMaterialEdit(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
	bool StageAddExpression(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
	bool StageConnectExpressions(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
	bool StageConnectMaterialOutput(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
	bool StageDeleteExpression(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
	bool StageDisconnectInput(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
	bool StageSetExpressionProperties(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
	bool StageMoveExpression(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
	bool StageSetMaterialProperties(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
	bool AuditMaterialLayout(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
	bool StageArrangeMaterialGraph(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
	bool StageCleanMaterialGraph(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
    bool StageExtractMaterialFunction(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
    bool PreviewExtractMaterialFunction(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
    bool ApproveExtractMaterialFunction(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
    bool InspectMaterialFunctionExtraction(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
    bool RecoverMaterialFunctionExtraction(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
	bool StageAddComment(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
	bool StageBatchMaterialGraph(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
	bool DescribeMaterialFunction(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
	bool GetMaterialShaderStats(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
	/** Appends a validated operation to the session and returns the updated session object. */
	bool AppendStagedOperation(const FVFXForgeMaterialEditSession& Session, const FVFXForgeMaterialStagedOperation& Operation, TSharedPtr<class FJsonObject>& OutResult) const;
	bool ValidateMaterialEdit(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;
	bool CommitMaterialEdit(const TSharedPtr<class FJsonObject>& Input, TSharedPtr<class FJsonObject>& OutResult) const;

	FVFXForgeMaterialEditSessionStore& SessionStore;
	FVFXForgeMaterialPlanStore& PlanStore;
	FVFXForgeToolRegistry* RegisteredRegistry = nullptr;
};
