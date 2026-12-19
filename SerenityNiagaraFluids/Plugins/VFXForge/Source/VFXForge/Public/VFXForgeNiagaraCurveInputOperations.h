#pragma once

#include "CoreMinimal.h"

class FJsonObject;
class FVFXForgeToolRegistry;

/**
 * Drives a scalar, vector or color module input from a curve instead of a constant.
 *
 * set_niagara_module_input writes a value that stays the same for the life of the effect. This one writes
 * the shape of an animation: a size that grows over a particle's lifetime, an intensity that pulses, a
 * spawn rate that ramps. That is the one thing an artist reaches for constantly and the constant writer
 * cannot express at all.
 *
 * How a curve actually reaches a float input
 * ------------------------------------------
 * Not as a curve data interface on the input pin. Niagara type-checks pins, so a data interface cannot sit
 * on a float pin. What the stack does instead - and what this tool reproduces - is a three-step graph edit:
 *
 *   1. Create an override pin for the input (GetOrCreateStackFunctionInputOverridePin). Unlike a constant,
 *      which lives in UNiagaraScript::RapidIterationParameters and touches no node, an override lives on a
 *      parameter map set node inserted upstream of the module.
 *   2. Put the engine's FloatFromCurve dynamic input script on that pin (SetDynamicInputForFunctionInput).
 *      The script samples a curve and returns a float, so the pin stays type-correct.
 *   3. Give that dynamic input its own curve data interface (SetDataInterfaceValueForFunctionInput) and
 *      write the keys into it.
 *
 * Step 3 is not optional bookkeeping. Without it the only curve in reach is the default sitting on
 * /Niagara/DynamicInputs/ValueFromCurve/FloatFromCurve, an engine asset shared by every system on the
 * machine; writing keys there would edit an /Engine asset and change unrelated effects. The data interface
 * this creates is owned by the caller's own system.
 *
 * The curve input is found by its Niagara data-interface class rather than by hardcoding a parameter name
 * that an engine content update could rename underneath us.
 *
 * Existing overrides
 * ------------------
 * If the input already has a curve from this same dynamic input, the keys on that curve are rewritten -
 * re-applying a curve is how an artist iterates, and refusing would make the tool usable exactly once per
 * input. Any other override refuses with INPUT_HAS_OVERRIDE and leaves the graph untouched: a linked
 * parameter, a custom expression or another dynamic input is authored intent, and quietly replacing it
 * would discard work this tool cannot put back.
 *
 * Safety
 * ------
 * This edits the graph, so the byte-snapshot rollback the constant writer uses does not apply. Instead the
 * edit runs inside a transaction and a compile or save failure undoes it, the same way add-emitter and
 * add-module do. Compile errors, a pending compile and a failed save each roll back and report whether the
 * rollback itself succeeded.
 *
 */
class VFXFORGE_API FVFXForgeNiagaraCurveInputOperations
{
public:
    static void RegisterCurveHelpers(FVFXForgeToolRegistry& Registry);
    static bool GetCurveData(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Out);
    static bool SetCurveKeys(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Out);
	/** Curve-capable module input types accepted by input_type. */
	static const TArray<FString>& GetSupportedInputTypes();

	/** The engine dynamic input this tool attaches; also what identifies a curve already on an input. */
	static const TCHAR* GetFloatCurveDynamicInputPath();

	/** Upper bound on keys per curve, so a malformed request cannot bloat the asset. */
	static int32 GetMaxKeyCount();

	/**
	 * Drives one float module input from a curve.
	 *
	 * Input: asset_path, emitter_name, stage, module_name, input_name, keys, save_asset. keys is an array of
	 * { time, value, interp? } where interp is linear, cubic or constant and defaults to cubic; at least two
	 * keys are required, times must strictly increase, and every number must be finite.
	 *
	 * Returns false with OutResult carrying an error code on every failure path, and leaves the asset as it
	 * was found.
	 */
	static bool SetModuleInputCurve(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult,
		TFunction<bool(FString& OutErrorCode, FString& OutErrorMessage)>* OutPostCompileVerify = nullptr,
		bool* bOutRequiresForceCompile = nullptr);

	/** Reads the channel keys of one supported curve dynamic input without modifying the asset. */
	static bool GetModuleInputCurve(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);
};
