#pragma once

#include "CoreMinimal.h"
#include "NiagaraTypes.h"
#include "VFXForgeNiagaraStackAccess.h"

class UEdGraphPin;
class UNiagaraNodeFunctionCall;
class UNiagaraScript;
class UNiagaraSystem;
class UPackage;
class FJsonObject;

/**
 * Target resolution shared by the Niagara module input writers.
 *
 * Every tool that edits a module input has to answer the same questions before it can touch anything:
 * does the asset load, is it a project asset, is it writable, which emitter and stage and module did the
 * caller mean, and does the named input exist at the named type. set_niagara_module_input answered all of
 * them in its own translation unit; when the curve writer needed the identical answers, the choice was to
 * duplicate roughly two hundred lines or to lift them here. Duplicating would have been worse than
 * verbose: the two tools address a target with the same six arguments, so a divergence in how they
 * resolve it would mean the same arguments naming different modules depending on which tool was called.
 *
 * The error codes are part of the contract and are produced here rather than by each caller, so both
 * tools refuse an unresolvable target in the same words.
 *
 * Deliberately NOT included here: the ShouldUseRapidIterationParameters check. That one is specific to
 * writing rapid iteration constants, and a curve lives in the graph instead, so a system that bakes out
 * rapid iteration parameters during edit can still take a curve. Applying it to every caller would
 * refuse the curve writer on systems it works perfectly well on.
 */
namespace VFXForgeNiagaraModuleTarget
{
using VFXForgeNiagaraStackAccess::FStageRequest;

/** Builds the error object shape both writers return: success=false plus a code and a message. */
// Named MakeErrorObject rather than MakeError because Core's ValueOrError.h declares a global MakeError
// template that unqualified calls in this namespace would otherwise resolve to.
TSharedRef<FJsonObject> MakeErrorObject(const FString& Code, const FString& Message);

/** Case-insensitive name comparison, matching how the readers report names. */
bool NamesEqual(const FString& A, const FString& B);

/** Conservative writer guard; never focuses/closes an editor or blocks read-only inspection. */
bool CheckSystemEditorClosed(UNiagaraSystem& System, TSharedPtr<FJsonObject>& OutResult);

/** Opt-in live edits only when the native SystemAsset view model owns this exact system. */
bool CheckSystemEditorAccess(UNiagaraSystem& System, bool AllowLive, bool SaveAsset, TSharedPtr<FJsonObject>& OutResult);
void RefreshLiveSystem(UNiagaraSystem& System);


/**
 * The asset an edit will run against, once it is known to be loadable, in /Game/ and writable.
 */
struct FResolvedSystem
{
	UNiagaraSystem* System = nullptr;
	UPackage* Package = nullptr;
};

/**
 * Loads the system named by asset_path and confirms it may be edited.
 *
 * Refuses with TARGET_NOT_PROJECT_ASSET outside /Game/, ASSET_NOT_FOUND when the path does not resolve,
 * and TARGET_READ_ONLY when the package file is read-only - the last checked up front, because finding
 * out at save time would mean rolling back work that never needed to start.
 *
 * Also puts the system into the edit-compile mode the Niagara editor uses when an artist opens the asset.
 * bCompileForEdit is transient and defaults off outside the editor UI, and leaving it off makes an asset
 * that is perfectly editable in the editor compile as though it were being cooked. It is deliberately not
 * restored: the flag is transient rather than serialized, so setting it changes nothing on disk, whereas
 * clearing it again would invalidate the compiled data the caller is about to produce and verify.
 */
bool ResolveSystemForEdit(
	const FString& AssetPath,
	FResolvedSystem& OutResolved,
	TSharedPtr<FJsonObject>& OutResult, bool AllowLive = false, bool SaveAsset = false);

/** The target one call resolves to: which module, in which stage, of which emitter. */
struct FResolvedModule
{
	/** The emitter owning the stage, unset for the system stacks. */
	FVersionedNiagaraEmitter Emitter;

	/** Empty for the system stages, which name their constants without an emitter. */
	FString EmitterUniqueName;

	FString EmitterDisplayName;
	FStageRequest Stage;
	UNiagaraNodeFunctionCall* ModuleNode = nullptr;

	/**
	 * Every script whose rapid iteration store holds this stage's inputs.
	 *
	 * Usually one. An interpolated-spawn emitter compiles its particle spawn stage twice, and the stack
	 * keeps the constant in each, so writing only the first would leave the two disagreeing. The curve
	 * writer does not write this store, but it still uses the list to report which scripts were compiled.
	 */
	TArray<UNiagaraScript*> Scripts;
};

/**
 * Resolves emitter_name, stage and module_name to exactly one module node.
 *
 * Every part is required and none is guessed: a partially specified target can match more than one
 * module, and choosing one on the caller's behalf would edit an asset they did not name. Pass System as
 * EmitterName for the system spawn/update stacks.
 *
 * Refuses with EMITTER_NOT_FOUND, STAGE_NOT_FOUND, MODULE_NOT_FOUND, TARGET_AMBIGUOUS when more than one
 * module in the stage carries the name, or STAGE_SCRIPT_UNAVAILABLE when the stage has no script.
 */
bool ResolveModule(
	UNiagaraSystem& System,
	const FString& EmitterName,
	const FString& StageLabel,
	const FString& ModuleName,
	FResolvedModule& OutTarget,
	TSharedPtr<FJsonObject>& OutResult);

/**
 * Finds the input named InputName on the resolved module, at the type ExpectedType.
 *
 * Refuses with INPUT_NOT_FOUND when the module declares no such input, INPUT_TYPE_MISMATCH when it
 * declares one at another type, and INPUT_NOT_WRITABLE when the input is outside the Module namespace
 * (something the module reads rather than owns, like Emitter.Age) or is a static, compile-time input.
 *
 * ExpectedTypeName appears in the mismatch message as the caller's own spelling of the type.
 */
bool FindWritableModuleInput(
	UNiagaraSystem& System,
	const FResolvedModule& Target,
	const FString& InputName,
	const FNiagaraTypeDefinition& ExpectedType,
	const FString& ExpectedTypeName,
	FNiagaraVariable& OutInputVariable,
	TSharedPtr<FJsonObject>& OutResult);

/**
 * The script variable id of one module input, or an invalid guid when the called graph has no metadata
 * for it.
 *
 * An override pin has to carry this id, which is how the stack follows an input through a rename.
 */
FGuid FindInputScriptVariableId(
	const UNiagaraNodeFunctionCall& ModuleNode,
	const FNiagaraVariable& InputVariable);

/**
 * Describes what already overrides an input: dynamic_input, linked_parameter, or override_pin when the
 * pin holds a local value with nothing linked to it. OutDetail carries the function or parameter name.
 */
FString ClassifyOverride(const UEdGraphPin& OverridePin, FString& OutDetail);

/** True only when the script genuinely failed to compile, appending the failing script to OutDetail. */
bool ScriptCompileFailed(const UNiagaraScript* Script, FString& OutDetail);

/**
 * True when any of the system scripts or the target's stage scripts reports a compile error.
 *
 * Compile status is read from the scripts rather than from UNiagaraSystem::IsValid, which answers "can
 * this be instanced" - false for a system with no emitters even when every script compiled cleanly.
 */
bool AnyCompileFailed(
	UNiagaraSystem& System,
	const TArray<UNiagaraScript*>& Scripts,
	FString& OutDetail);
}
