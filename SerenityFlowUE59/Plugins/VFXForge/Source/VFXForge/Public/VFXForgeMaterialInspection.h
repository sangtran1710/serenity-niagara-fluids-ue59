#pragma once

#include "CoreMinimal.h"

class FJsonObject;
class UMaterial;
enum EMaterialProperty : int;

class VFXFORGE_API FVFXForgeMaterialInspection
{
public:
	static constexpr int32 DefaultMaxNodes = 100;
	static constexpr int32 HardMaxNodes = 250;

	/**
	 * True when a Material output pin has its inline constant (set from the Material Editor) switched
	 * on; the compiler then uses that constant and ignores any expression wired into the pin.
	 */
	static bool IsOutputInlineConstant(UMaterial& Material, EMaterialProperty Property);

	static UMaterial* LoadMaterial(
		const FString& AssetPath,
		FString& OutErrorCode,
		FString& OutErrorMessage);

	struct FInspectOptions
	{
		int32 MaxNodes = DefaultMaxNodes;
		// Index into the material's expression list where the returned window starts.
		// Ignored when NodeHandles is non-empty.
		int32 Offset = 0;
		// When non-empty, return only these expressions (graph order), e.g. handles
		// collected from inspect_material_region or trace_material_flow.
		TArray<FString> NodeHandles;
	};

	static bool Inspect(
		const FString& AssetPath,
		int32 RequestedMaxNodes,
		TSharedPtr<FJsonObject>& OutResult);

	// Over the response budget, trailing expressions are dropped before per-node
	// recipe_properties, so every returned node keeps its inline values and the
	// caller pages with next_offset (or requests exact node_handles).
	static bool Inspect(
		const FString& AssetPath,
		const FInspectOptions& Options,
		TSharedPtr<FJsonObject>& OutResult);

	/**
	 * Compiles the Material or Material Instance for the editor's shader platform (synchronously, as the
	 * Material Editor stats panel does) and reports instruction/sampler counts, compile errors and the
	 * import settings and memory of every texture it samples. Read-only: nothing is modified or saved.
	 */
	static bool GetShaderStats(const FString& AssetPath, TSharedPtr<FJsonObject>& OutResult);

	// Loaded objects only. Never loads a package, submits compile jobs or waits for an
	// incomplete shader map. Intended for default read-only budget queries.
	static bool GetCachedShaderStats(const FString& AssetPath, TSharedPtr<FJsonObject>& OutResult);

	// Game-thread-only deterministic graph fingerprint used for edit conflict detection.
	static FString BuildGraphFingerprint(UMaterial& Material);

	// Handle strings ("material-expression:<guid>") that resolve to more than one
	// expression or comment in this material, because those nodes share a
	// MaterialExpressionGuid. A handle in this set is ambiguous: it is not stable,
	// a keyed lookup would silently pick one node, and it must be refused as a
	// mutation target. Scans the whole material, not a truncated view.
	static TSet<FString> CollectDuplicateHandles(UMaterial& Material);
private:
	static bool ReadShaderStats(const FString& AssetPath, TSharedPtr<FJsonObject>& OutResult, bool bCachedOnly);
};
