#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

/**
 * Phase-aware transactional batch authoring for Niagara Systems (apply_niagara_batch).
 *
 * Executes 1..MaxBatchOperations structure, static-switch, module-input, curve, random-range,
 * source-tree, user-parameter, emitter-setting, and renderer edits in memory inside one outer
 * FScopedTransaction, performs ONE shared RequestCompile + WaitForCompilationComplete at the end,
 * verifies every single operation's post-compile survival invariant (including pruned Dead-Input
 * detection via VALUE_NOT_PERSISTED), optionally returns post-switch resolved module input catalogs
 * and stack-issue summaries, and executes a 4-layer whole-system atomic rollback on any failure.
 */
class VFXFORGE_API FVFXForgeNiagaraBatchOperations
{
public:
	static constexpr int32 MaxBatchOperations = 64;

	static bool ApplyBatch(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);
};
