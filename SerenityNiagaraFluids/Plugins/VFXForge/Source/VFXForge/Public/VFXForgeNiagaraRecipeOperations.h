#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

/**
 * Constrained Niagara authoring for the magic-circle tutorial recipe.
 *
 * This is deliberately a recipe rather than a general graph editor: it builds one fixed
 * topology (two flat ground plane-mesh layers plus one finite-lifetime spark layer) from
 * engine-shipped module scripts, so the surface an agent can reach stays auditable.
 *
 * The glyph layer is a procedural placeholder, not tutorial parity. It draws an analytic disc,
 * not an authored glyph texture, and every asset it creates is named *GlyphPlaceholder with
 * placeholder_glyph=true and tutorial_parity=false in the result, so a caller cannot mistake it
 * for the finished look. Replacing it with an artist-authored texture is a later step.
 *
 * Essential structure is not best-effort. Each emitter has a narrow set of modules and module
 * inputs without which the intended layer does not exist at all; if any of those cannot be
 * placed or bound the whole call fails with ESSENTIAL_MODULE_MISSING or
 * ESSENTIAL_MODULE_INPUT_UNSET and rolls back. Only cosmetic extras degrade into the
 * skipped_modules / unset_module_inputs report on an otherwise successful call.
 *
 * Safety model, enforced in AuthorMagicCircleSystem before anything is created:
 *   - every destination must sit under the allowed folder prefix;
 *   - every destination must not already exist (create-only, no overwrite);
 *   - overwrite_existing is a typed boolean defaulting to false. Even when explicitly set true
 *     the call still refuses and reports OVERWRITE_NOT_SUPPORTED, because replacing assets the
 *     open editor already has loaded has no safe in-editor path here. Nothing is modified either
 *     way, so the flag can only ever make the operation more conservative, never less;
 *   - no pre-existing asset is ever modified, renamed, moved or deleted;
 *   - save_assets is likewise a typed boolean defaulting to false, so a call leaves the on-disk
 *     project untouched unless writing is explicitly requested;
 *   - on any failure, assets created by this call are rolled back.
 * The Knowledge analysis_id gate is applied by FVFXForgeToolRegistry, which requires it
 * for every Niagara tool that is not explicitly read-only.
 *
 * All public methods must be called on the game thread.
 */
class VFXFORGE_API FVFXForgeNiagaraRecipeOperations
{
public:
	/** The only folder prefix this operation may write to. */
	static const TCHAR* GetAllowedPathPrefix();

	/**
	 * Builds the magic-circle system, its two ground materials and their instances.
	 * Reports created asset paths and compiler diagnostics.
	 */
	static bool AuthorMagicCircleSystem(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	/**
	 * Validates the destination folder and asset-name inputs without touching the editor.
	 * Exposed so automation tests can cover path and collision rules directly.
	 * Returns false and fills OutResult when the request must be rejected.
	 */
	static bool ValidateRecipeRequest(
		const TSharedPtr<FJsonObject>& Input,
		FString& OutFolderPath,
		FString& OutSystemName,
		TSharedPtr<FJsonObject>& OutResult);

private:
	static TSharedRef<FJsonObject> MakeError(const FString& Code, const FString& Message);
};
