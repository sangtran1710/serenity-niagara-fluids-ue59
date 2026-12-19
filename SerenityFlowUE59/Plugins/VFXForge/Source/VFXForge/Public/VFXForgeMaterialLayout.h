#pragma once

#include "CoreMinimal.h"

class FJsonObject;
class UMaterial;
class UMaterialExpression;

/** Spacing for stage_arrange_material_graph, in Material Editor graph units. */
struct FVFXForgeLayoutOptions
{
	int32 ColumnGap = 90;
	int32 RowGap = 36;
	int32 LaneGap = 120;
	int32 CommentPadding = 48;
	// Room under a comment's title so the first row never sits under the caption.
	int32 CommentTitleHeight = 80;
	// Hide texture/colour previews (bCollapsed) so large nodes shrink to their pins.
	bool bCollapsePreviews = true;
	// Branch packing is the default. False retains the layered candidate for comparison/tests.
	bool bBranchAware = true;
	// Cleanup blocks use local signal taps; legacy position-only arrangement retains right-edge declarations.
	bool bSignalTapsNearSource = false;
};

/** One computed placement. Size is non-zero for comment boxes only; CollapsePreview is -1 (keep), 0 or 1. */
struct FVFXForgeLayoutMove
{
	FString Handle;
	FIntPoint Position = FIntPoint::ZeroValue;
	FIntPoint Size = FIntPoint::ZeroValue;
	int32 CollapsePreview = -1;
};

/**
 * Deterministic layout for Material graphs. Node sizes are estimated from the node's pins, title and
 * preview state (the true Slate size exists only while a Material Editor draws the node), with margins
 * sized so estimates err on the large side. Comment boxes are treated as lanes: a node stays in the
 * comment that contains it.
 */
class VFXFORGE_API FVFXForgeMaterialLayout
{
public:
	static FIntPoint EstimateNodeSize(UMaterialExpression& Expression, bool bAssumePreviewCollapsed);

	/** Read-only: overlaps, nodes outside their comment, overlapping comments, backward wires, crossings. */
	static bool Audit(const FString& AssetPath, TSharedPtr<FJsonObject>& OutResult);

	/** Audit of the graph as it would look after OutMoves were applied. */
	static TSharedRef<FJsonObject> AuditMaterial(UMaterial& Material, const TArray<FVFXForgeLayoutMove>* Moves);

	/** Computes branch-aware, lane-preserving placements; compares bounded candidates by numeric metrics. */
	static void ComputeArrangement(UMaterial& Material, const FVFXForgeLayoutOptions& Options, TArray<FVFXForgeLayoutMove>& OutMoves, TSharedPtr<FJsonObject>& OutReport);
};
