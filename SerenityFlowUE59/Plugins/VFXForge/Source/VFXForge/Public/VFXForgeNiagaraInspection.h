#pragma once

#include "CoreMinimal.h"

class FJsonObject;
class UNiagaraSystem;

/**
 * Read-only structural inspection of a UNiagaraSystem asset.
 *
 * Reports what author_magic_circle_system (or a human in the Niagara editor) actually produced:
 * emitter handles, per-stage module stacks, renderers and the materials they resolve to, exposed
 * parameters, and the editor overview graph. Nothing here mutates the asset, so the tool that wraps
 * it is exempt from the knowledge gate.
 *
 * Game thread only: every call touches editor-only UObject state.
 */
class VFXFORGE_API FVFXForgeNiagaraInspection
{
public:
	static constexpr int32 DefaultMaxEmitters = 32;
	static constexpr int32 HardMaxEmitters = 64;

	/** Total module entries returned across every emitter and stage, not per stage. */
	static constexpr int32 DefaultMaxModules = 200;
	static constexpr int32 HardMaxModules = 500;

	/** Inputs reported per module. Module stacks are wide, so this cap is per module, not a total. */
	static constexpr int32 DefaultMaxInputsPerModule = 64;
	static constexpr int32 HardMaxInputsPerModule = 200;

	/** Reader budgets are deliberately much deeper than the four-level authoring safety limit. */
	static constexpr int32 DefaultMaxSourceDepth = 16;
	static constexpr int32 HardMaxSourceDepth = 64;
	static constexpr int32 DefaultMaxSourceNodesPerInput = 1024;
	static constexpr int32 HardMaxSourceNodesPerInput = 10000;

	/**
	 * Which module stacks to read inputs from.
	 *
	 * The three name filters are optional and case-insensitive. Each one that is supplied but matches
	 * nothing is reported as an error rather than as an empty result, so a mistyped emitter or module
	 * name cannot be mistaken for a module that genuinely has no inputs.
	 */
	struct FModuleInputQuery
	{
		FString AssetPath;

		/** Emitter handle name or unique emitter name. Empty reads every emitter and the system stages. */
		FString EmitterName;

		/** Stage label as reported by inspect_niagara_system, e.g. ParticleUpdate. Empty reads every stage. */
		FString StageLabel;

		/** Module function name as reported by inspect_niagara_system. Empty reads every module. */
		FString ModuleName;

		int32 MaxModules = DefaultMaxModules;
		int32 MaxInputsPerModule = DefaultMaxInputsPerModule;
		int32 MaxSourceDepth = DefaultMaxSourceDepth;
		int32 MaxSourceNodesPerInput = DefaultMaxSourceNodesPerInput;
        bool bResolutionMetadata = false;
	};

	/** Properties reported per renderer. A sprite renderer alone declares around sixty, so this is per renderer. */
	static constexpr int32 DefaultMaxPropertiesPerRenderer = 128;
	static constexpr int32 HardMaxPropertiesPerRenderer = 512;

	/**
	 * Which renderers to read properties from.
	 *
	 * Renderers carry no name, so they are addressed by their index within an emitter - the same index
	 * set_niagara_renderer_property takes. RendererIndex of INDEX_NONE reads every renderer. As with the
	 * module-input query, a filter that is supplied but matches nothing is an error rather than an empty
	 * result.
	 */
	struct FRendererQuery
	{
		FString AssetPath;

		/** Emitter handle name or unique emitter name. Empty reads every emitter. */
		FString EmitterName;

		/** Index of the renderer within its emitter, or INDEX_NONE for every renderer. */
		int32 RendererIndex = INDEX_NONE;

		/** Reflected property name, e.g. SubImageSize. Empty reports every property. */
		FString PropertyName;

		int32 MaxPropertiesPerRenderer = DefaultMaxPropertiesPerRenderer;
	};

	static UNiagaraSystem* LoadSystem(
		const FString& AssetPath,
		FString& OutErrorCode,
		FString& OutErrorMessage);

	static bool Inspect(
		const FString& AssetPath,
		int32 RequestedMaxEmitters,
		int32 RequestedMaxModules,
		TSharedPtr<FJsonObject>& OutResult);

	/**
	 * Reads the current input values of the modules in a Niagara System's stacks.
	 *
	 * Reports, per emitter and stage, each module's declared inputs together with the value the stack
	 * would show and where that value comes from: the stage script's rapid iteration constant, an
	 * override pin on the module, a link to another parameter or dynamic input, or the module script's
	 * own default. This is the read side of a module-input edit; nothing is modified.
	 */
	static bool ReadModuleInputs(const FModuleInputQuery& Query, TSharedPtr<FJsonObject>& OutResult);

	/**
	 * Reads the properties of the renderers on a Niagara System's emitters.
	 *
	 * Where Inspect reports a fixed hand-picked summary of each renderer, this walks the renderer class by
	 * reflection and reports every editable property with its current value, type, category and whether
	 * set_niagara_renderer_property can write it. Properties whose type cannot be represented in JSON -
	 * attribute bindings, platform sets, material parameter arrays - are reported as present with a null
	 * value rather than omitted, so the response describes the whole renderer. This is the read side of a
	 * renderer edit; nothing is modified.
	 */
	static bool ReadRendererProperties(const FRendererQuery& Query, TSharedPtr<FJsonObject>& OutResult);

	static constexpr int32 DefaultMaxScriptNodes = 512;
	static constexpr int32 HardMaxScriptNodes = 10000;
	static constexpr int32 DefaultMaxPinsPerNode = 128;
	static constexpr int32 HardMaxPinsPerNode = 1024;

	/** Reads a Niagara module/dynamic-input/scratch-pad script graph, including pins and Custom HLSL. */
	static bool InspectScriptGraph(
		const FString& ScriptPath,
		int32 RequestedMaxNodes,
		int32 RequestedMaxPinsPerNode,
		TSharedPtr<FJsonObject>& OutResult);
};
