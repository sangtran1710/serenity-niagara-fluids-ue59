#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

/**
 * Asset-level edit of one module input on an existing UNiagaraSystem.
 *
 * This is the write half of get_niagara_module_inputs: the reader reports where a value comes from, and
 * this writes the one source an agent is allowed to change - the stage script's rapid iteration constant,
 * which is the store the stack itself writes plain local values into. The constant is created when the
 * input does not have one yet, so an input still sitting on its module script default can be set.
 *
 * Safety model follows FVFXForgeNiagaraUserParameterOperations: validate the target, snapshot what is
 * about to change, apply inside an FScopedTransaction, compile, save, and restore the snapshot on every
 * failure path. Two differences matter here. Rollback has a second branch, because an edit that created
 * a constant has to remove it again rather than restore a prior value. And the applied value is read back
 * out of the store after compiling: a rapid iteration constant the compiler does not keep would otherwise
 * be a silent no-op, so a failed read-back is reported as VALUE_NOT_PERSISTED and rolled back.
 *
 * Deliberately refuses rather than rewrites when the input is already overridden in the stack by a
 * dynamic input, a linked parameter or a custom expression: that override is graph the artist built, and
 * deleting it to make room for a constant would discard work this tool was never asked to touch.
 *
 * Deliberately out of scope: adding or removing modules, emitters and renderers, editing override pins,
 * and data interface or object-valued inputs.
 */
class VFXFORGE_API FVFXForgeNiagaraModuleInputOperations
{
public:
	/** Input type names accepted by input_type, in schema order. */
	static const TArray<FString>& GetSupportedInputTypes();

	/**
	 * Sets one module input to a literal value, then compiles and optionally saves.
	 *
	 * Requires asset_path, emitter_name, stage, module_name, input_name, input_type, value and
	 * save_asset. The target is addressed exactly as get_niagara_module_inputs reports it, and every
	 * part of it is required: a partially specified target could match more than one module, and
	 * guessing which one the caller meant is not a decision this tool should make.
	 *
	 * Must run on the game thread.
	 */
	static bool SetModuleInput(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult,
		// Internal guarded batch only; never exposed as an MCP argument. The batch owns final compilation.
		bool bDeferCompilation = false,
		TFunction<bool(FString& OutErrorCode, FString& OutErrorMessage)>* OutPostCompileVerify = nullptr,
		bool* bOutIsStaticSwitch = nullptr);
};
