#pragma once
#include "CoreMinimal.h"
class UMaterial;
class FJsonObject;
struct FVFXForgeFunctionExtractionPlan;
struct FVFXForgeFunctionExtractionPreview;

// Native two-asset committer. Public calls use the existing gated Material edit workflow.
class VFXFORGE_API FVFXForgeMaterialExtractionCommit
{
public:
#if WITH_DEV_AUTOMATION_TESTS
    // Native fixture only; not exposed through any MCP schema.
    static void SetPublicationFailureForTest(bool bEnabled);
    static void SetStagingFailureForTest(bool bEnabled);
    static void SetRecoveryFailureForTest(bool bEnabled);
    static void SetDeferredRecoveryForTest(bool bEnabled);
#endif
    static bool Commit(UMaterial& Source, const FVFXForgeFunctionExtractionPlan& Plan,
        FVFXForgeFunctionExtractionPreview& Preview, const FString& ApprovedMaterialPlanId,
        TSharedPtr<FJsonObject>& OutResult);
};
