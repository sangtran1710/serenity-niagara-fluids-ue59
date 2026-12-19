#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

/**
 * Creates and assembles Niagara building blocks without relying on a hard-coded effect recipe.
 *
 * Destructive operations require exact identity preconditions and keep Niagara editor graphs synchronized.
 */
class VFXFORGE_API FVFXForgeNiagaraStructureOperations
{
public:
	/** Creates a new Niagara System with valid default System spawn/update graph nodes. */
	static bool CreateSystem(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	/** Creates a new standalone Niagara Emitter, optionally with the engine's default sprite stack. */
	static bool CreateEmitter(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	/** Adds a copy of an existing emitter asset to a System, then compiles and optionally saves. */
	static bool AddEmitter(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	/** Clones one authored emitter instance already inside a System. */
	static bool CloneEmitterInstance(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	/** Copies one authored emitter instance from a different System into a destination System. */
	static bool CopyEmitterInstanceBetweenSystems(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	/** Removes one emitter after its handle id and display name match the caller's preconditions. */
	static bool RemoveEmitter(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	/** Adds an existing Niagara module script to one System or emitter stack stage. */
	static bool AddModule(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult,
		TFunction<bool(FString& OutErrorCode, FString& OutErrorMessage)>* OutPostCompileVerify = nullptr);

	/** Creates a System-local Scratch Pad module and inserts it into one stack stage. */
	static bool CreateScratchPadModule(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	/** Exposes Module.A/B on an existing single-Add Scratch Pad demo. */
	static bool ExposeScratchPadAddInputs(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	/** Author bounded educational recipes on a blank local graph, or polish its layout. */
	static bool BuildScratchPadExample(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);

	/** Build a blank System-local Scratch Pad graph from declarative JSON using pure native Epic Niagara nodes (0% Custom HLSL). */
	static bool BuildScratchPadGraph(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);

	/** Create or update a UNiagaraNodeCustomHlsl with typed pins inside a System-local Scratch Pad (guarded by bAllowCustomHlslFromMcp). */
	static bool SetScratchPadCustomHlsl(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);

	/** Removes an indexed module after its script path matches the caller's precondition. */
	static bool RemoveModule(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	/** Atomically replaces an indexed module after its current script path matches the precondition. */
	static bool ReplaceModule(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	/** Reorders an indexed module after its script path matches the caller's precondition. */
	static bool MoveModule(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	/** Enables or disables an indexed module after its script path matches the caller's precondition. */
	static bool SetModuleEnabled(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult,
		TFunction<bool(FString& OutErrorCode, FString& OutErrorMessage)>* OutPostCompileVerify = nullptr);
};
