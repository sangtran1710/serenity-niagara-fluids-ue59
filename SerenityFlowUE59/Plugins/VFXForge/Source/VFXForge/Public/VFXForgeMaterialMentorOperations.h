#pragma once

#include "CoreMinimal.h"

class FJsonObject;

/** Read-only graph and editor-context queries intended for material-learning workflows. */
class VFXFORGE_API FVFXForgeMaterialMentorOperations
{
public:
	static constexpr int32 DefaultMaxNodes = 64;
	static constexpr int32 HardMaxNodes = 250;
	static constexpr int32 DefaultMaxDepth = 8;
	static constexpr int32 HardMaxDepth = 32;

	/** Returns every open Material Editor that matches the optional UMaterial asset path. */
	static bool GetEditorContext(const FString& AssetPathFilter, TSharedPtr<FJsonObject>& OutResult);

	/** Returns graph nodes whose editor origins lie inside one Material Editor comment box. */
	static bool InspectRegion(
		const FString& AssetPath,
		const FString& CommentHandle,
		int32 RequestedMaxNodes,
		TSharedPtr<FJsonObject>& OutResult);

	/** Traverses compact graph connections upstream, downstream, or both from one stable node/output ref. */
	static bool TraceFlow(
		const FString& AssetPath,
		const FString& StartRef,
		const FString& Direction,
		int32 RequestedMaxDepth,
		int32 RequestedMaxNodes,
		TSharedPtr<FJsonObject>& OutResult);
};
