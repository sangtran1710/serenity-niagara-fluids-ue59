#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"

class FJsonObject;

/**
 * VFXForge v1.2 — UE 5.9 Native Niagara Boost (with Dual-Engine 5.8 + 5.9 compatibility):
 *  1. Niagara.add_stateless_emitter (and apply_niagara_batch Phase 1 op "add_stateless_emitter")
 *  2. Niagara.inspect_simulation_stage_stack & Niagara.edit_simulation_stage_stack (UE 5.9+ FNiagaraExt_StackItemReference::SimulationStage + FNiagaraExt_EnumEntry)
 *  3. Niagara.apply_stack_issue_fix (list & execute programmatic Fix-style delegates via UNiagaraExternalEditUtilities::GetStackIssues / ApplyStackIssueFix)
 */
struct FVFXForgeNiagara59Features
{
	static bool AddStatelessEmitter(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult,
		TFunction<bool(FString& OutCode, FString& OutMessage)>* OutPostCompileVerify = nullptr);

	static bool InspectSimulationStageStack(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	static bool EditSimulationStageStack(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	static bool ApplyStackIssueFix(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);
};
