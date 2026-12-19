#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

class UNiagaraComponent;

/**
 * Static helpers for Niagara system operations.
 * All public methods must be called on the game thread.
 */
class VFXFORGE_API FVFXForgeNiagaraOperations
{
public:
	/** Spawn a NiagaraActor in the editor level from an asset path. */
	static bool SpawnNiagaraSystem(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);

	/** Set a named user-exposed parameter on a live NiagaraActor in the level. */
	static bool SetNiagaraParameter(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);

	/** Clear an instance-level float parameter override on a live NiagaraActor in the level. */
	static bool ClearNiagaraParameterOverride(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);

	/**
	 * Core helper to clear a float parameter override directly on a NiagaraComponent.
	 * Can be tested directly on transient/preview components.
	 */
	static bool ClearComponentFloatOverride(UNiagaraComponent* Component, FName ParamName, TSharedPtr<FJsonObject>& OutResult);

	/** Get the value of a named user-exposed parameter. */
	static bool GetNiagaraParameter(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);

	/** Activate or deactivate a NiagaraActor. */
	static bool ActivateSystem(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);

	/** List all user-exposed parameters on a Niagara System asset. */
	static bool ListUserParameters(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);

	/** Force-restart a NiagaraActor's component (reset simulation). */
	static bool RestartSystem(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);

private:
	static TSharedRef<FJsonObject> MakeError(const FString& Code, const FString& Message);
	static UWorld* GetEditorWorld(TSharedPtr<FJsonObject>& OutError);
};
