#pragma once

#include "CoreMinimal.h"

class FJsonObject;

/** Aggregates all verified read-only inspectors into a disk-backed Niagara reconstruction recipe. */
class VFXFORGE_API FVFXForgeNiagaraRecipeInspection
{
public:
	static constexpr int32 DefaultMaxDependencies = 20000;
	static constexpr int32 HardMaxDependencies = 50000;

	static bool ExportRecipe(
		const FString& AssetPath,
		bool bIncludeEngineScriptGraphs,
		int32 RequestedMaxDependencies,
		TSharedPtr<FJsonObject>& OutResult);
};
