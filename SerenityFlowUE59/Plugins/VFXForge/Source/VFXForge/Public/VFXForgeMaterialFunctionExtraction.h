#pragma once
#include "CoreMinimal.h"
#include "UObject/StrongObjectPtr.h"
class UMaterial;
class UMaterialExpression;
class UMaterialFunction;
class FJsonObject;

// Read-only preflight. This does not certify copied semantics, compilation or disk commit.
struct FVFXForgeFunctionBoundary
{
    FGuid SourceGuid;
    FGuid TargetGuid; // Invalid for a material-property consumer.
    int32 TargetInputIndex = INDEX_NONE;
    int32 MaterialProperty = INDEX_NONE;
    int32 OutputIndex = 0;
    int32 Mask = 0, MaskR = 0, MaskG = 0, MaskB = 0, MaskA = 0;
    uint32 NativeOutputTypeHint = 0; // Native declaration, not resolved contextual width.
};
struct FVFXForgeFunctionExtractionPlan
{
    FString BaselineFingerprint;
    FString BaselineDiskHash;
    FString DestinationPackage;
    TArray<FGuid> SelectedNodes;
    TArray<FGuid> SourceOwnedParameters;
    TArray<FGuid> InternalNodes;
    TArray<FVFXForgeFunctionBoundary> Incoming;
    TArray<FVFXForgeFunctionBoundary> Outgoing;
    bool bBoundaryTypesResolved = false;
    bool bCopyAdaptersVerified = false;
};
struct FVFXForgeFunctionExtractionPreview
{
    TStrongObjectPtr<UMaterial> Material;
    TStrongObjectPtr<UMaterial> BaselineMaterial;
    TStrongObjectPtr<UMaterialFunction> Function;
    TStrongObjectPtr<UMaterial> FunctionLayoutGraph; // Stable identity for the existing Material layout/checkpoint adapter.
    TSharedPtr<FJsonObject> Report;
    FString SourceFingerprint;
    FString CandidateFingerprint;
    FString ApprovedCheckpoint;
    FString ApprovedMaterialPlanId;
    FString BeforeEvidencePath;
    FString AfterEvidencePath;
    FString BeforeEvidenceHash;
    FString AfterEvidenceHash;
    bool bNativeCompileVerified = false;
    bool bNativeAppearanceVerified = false;
    void Reset();
};
class VFXFORGE_API FVFXForgeMaterialFunctionExtraction
{
public:
    static constexpr int32 MaxGraphNodes = 512;
    static constexpr int32 MaxSelectedNodes = 128;
    static FString BuildCheckpoint(UMaterial& Material);
    static bool Analyze(UMaterial& Material, const TArray<FGuid>& NodeGuids,
        const FGuid& CommentGuid, const FString& DestinationPackage,
        FVFXForgeFunctionExtractionPlan& OutPlan, FString& OutCode, FString& OutMessage);
    // Re-analyzes selection and checkpoint before building owned transient copies. No compile/save.
    static bool BuildPreview(UMaterial& Material, const FVFXForgeFunctionExtractionPlan& Plan,
        FVFXForgeFunctionExtractionPreview& OutPreview, FString& OutCode, FString& OutMessage);
    static FString BuildPreviewCheckpoint(FVFXForgeFunctionExtractionPreview& Preview);
    // Explicitly compiles only the owned transient candidate. Never compiles or saves the source.
    static bool ValidatePreviewCompilation(UMaterial& Source, FVFXForgeFunctionExtractionPreview& Preview,
        FString& OutCode, FString& OutMessage);
    static bool ValidatePreviewAppearance(UMaterial& Source, FVFXForgeFunctionExtractionPreview& Preview,
        FString& OutCode, FString& OutMessage);
    static bool ApprovePreview(UMaterial& Source, const FVFXForgeFunctionExtractionPlan& Plan,
        FVFXForgeFunctionExtractionPreview& Preview, const FString& ExpectedCandidate,
        const TArray<FGuid>& ConfirmedSelection, const FString& ApprovedMaterialPlanId,
        FString& OutCode, FString& OutMessage);
    static bool ValidateApproval(UMaterial& Source, const FVFXForgeFunctionExtractionPlan& Plan,
        FVFXForgeFunctionExtractionPreview& Preview, const FString& MaterialPlanId,
        FString& OutCode, FString& OutMessage);
};
