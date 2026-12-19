#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

/**
 * Asset-level edit of one renderer property on an existing UNiagaraSystem.
 *
 * The write half of get_niagara_renderer_properties. Renderer properties are ordinary reflected UPROPERTYs
 * rather than Niagara parameter bytes, so this writes the object field directly and then routes the change
 * through UNiagaraRendererProperties::PostEditChangeProperty - the same entry point the details panel uses,
 * which is what updates the renderer's derived state and notifies whatever is listening. The renderer's own
 * change notification (OnPropertiesChangedDelegate) is protected and UNiagaraEmitter::RendererChanged() is
 * private, so PostEditChangeProperty is the reachable path, not a shortcut around a nicer one.
 *
 * Safety model follows FVFXForgeNiagaraModuleInputOperations: validate the target, snapshot the property,
 * apply inside an FScopedTransaction, compile, save, and restore the snapshot on every failure path. The
 * snapshot is the property's raw value rather than its JSON form, so restoring is exact even for a type the
 * codec reports but cannot perfectly round-trip through a double.
 *
 * The applied value is read back after compiling and compared against what was written, because
 * PostEditChangeProperty is allowed to adjust or reset a property - a source-mode change can rewrite
 * bindings - and a silently adjusted value reported as success would be a lie about what the asset holds.
 *
 * Deliberately out of scope: adding or removing renderers, and any property whose type the codec cannot
 * represent (attribute bindings, platform sets, material parameter arrays, containers). Those are reported
 * by get_niagara_renderer_properties with writable false and refused here rather than guessed at.
 */
class VFXFORGE_API FVFXForgeNiagaraRendererOperations
{
public:
	static bool GetLightRendererBindings(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	static bool SetLightRendererBinding(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	/** Sets a validated particle binding on SpriteFacingBinding or DynamicMaterial[0-3]Binding. */
	static bool SetSpriteRendererBinding(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	/** Adds a Sprite, Mesh, Ribbon or Light renderer to one emitter. */
	static bool AddRenderer(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult,
		TFunction<bool(FString& OutErrorCode, FString& OutErrorMessage)>* OutPostCompileVerify = nullptr);

	/** Removes the renderer at an exact index after its class matches the caller's precondition. */
	static bool RemoveRenderer(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	/** Moves the renderer at an exact index after its class matches the caller's precondition. */
	static bool MoveRenderer(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	/**
	 * Sets one renderer property to a literal value, then compiles and optionally saves.
	 *
	 * Requires asset_path, emitter_name, renderer_index, property_name, value and save_asset. Renderers
	 * carry no name, so renderer_index addresses them exactly as get_niagara_renderer_properties reports
	 * it; it is required rather than defaulted to 0, because an emitter with a sprite and a light renderer
	 * would otherwise be edited on whichever happens to be first.
	 *
	 * Must run on the game thread.
	 */
	static bool SetRendererProperty(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult,
		TFunction<bool(FString& OutErrorCode, FString& OutErrorMessage)>* OutPostCompileVerify = nullptr,
		TFunction<void()>* OutRevertAction = nullptr);

	/**
	 * Reads RibbonLinkOrderBinding and NiagaraFloat candidates from the emitter's compiled particle
	 * attributes. Does not compile, flush, or modify the asset. Incomplete executable data is an error
	 * rather than an empty candidate list.
	 */
	static bool GetRibbonLinkOrderBinding(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	/**
	 * Binds RibbonLinkOrderBinding to one compiled Particles NiagaraFloat attribute.
	 * Refuses missing, non-particle, wrong-type, and ambiguous names before Modify.
	 */
	static bool SetRibbonLinkOrderBinding(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);
};
