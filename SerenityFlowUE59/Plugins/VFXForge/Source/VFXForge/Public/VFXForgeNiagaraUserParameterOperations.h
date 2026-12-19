#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

/**
 * Asset-level edit of one existing user parameter default on an existing UNiagaraSystem.
 *
 * This is the only Niagara path that writes a pre-existing asset. Every other Niagara mutation tool
 * either targets a live component in the level (so nothing is persisted) or is create-only.
 *
 * The safety model is taken from FVFXForgeMaterialEditCommitter: validate the target, snapshot the
 * bytes that are about to change, apply inside an FScopedTransaction, compile, save, and restore the
 * snapshot on every failure path. The distinction that matters against the create-only recipe's
 * FCreatedAssetLedger is that this rollback restores a prior value rather than discarding a new
 * asset, so a failed compile or save leaves the parameter exactly as it was found.
 *
 * Module inputs, renderer properties, and retyping existing parameters are deliberately separate.
 * Adding, removing, and editing defaults are distinct operations so none can silently perform a
 * different interface edit than the caller requested.
 */
class VFXFORGE_API FVFXForgeNiagaraUserParameterOperations
{
public:
	/** Parameter type names accepted by param_type, in schema order. */
	static const TArray<FString>& GetSupportedParameterTypes();

	/** Adds one new user parameter with an initial default, then compiles and optionally saves. */
	static bool AddUserParameter(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult,
		TFunction<bool(FString& OutErrorCode, FString& OutErrorMessage)>* OutPostCompileVerify = nullptr);

	/** Removes exactly one existing user parameter after an exact name/type stale-state check. */
	static bool RemoveUserParameter(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	/**
	 * Sets the stored default of one existing user parameter, then compiles and optionally saves.
	 *
	 * Requires asset_path, param_name, param_type and save_asset. Must run on the game thread.
	 */
	static bool SetUserParameterDefault(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult,
		TFunction<bool(FString& OutErrorCode, FString& OutErrorMessage)>* OutPostCompileVerify = nullptr);

	/**
	 * Reads the stored defaults of user parameters, so a caller can see a value before changing it.
	 *
	 * Requires asset_path. With param_name it reports that one parameter, otherwise every exposed
	 * parameter. Types outside GetSupportedParameterTypes are still listed, with value_supported false
	 * and a null value, so the response describes the whole interface rather than a filtered subset.
	 *
	 * Strictly read-only: it loads the asset, reads the exposed parameter store and never marks the
	 * package dirty, compiles or saves. Consequently it carries no Knowledge Gate.
	 */
	static bool GetUserParameterDefaults(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);
};
