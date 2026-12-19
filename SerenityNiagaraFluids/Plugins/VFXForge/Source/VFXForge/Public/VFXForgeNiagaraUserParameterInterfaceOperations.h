#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

/**
 * Configures the editor-facing interface of an existing Niagara System's user parameters.
 *
 * UE 5.7 replaced the deprecated category/sort metadata with
 * UNiagaraSystemEditorData::UserParameterHierarchy. This operation writes that hierarchy and the
 * supported presentation metadata atomically, without changing parameter names, types, defaults,
 * module bindings, or runtime values.
 */
class VFXFORGE_API FVFXForgeNiagaraUserParameterInterfaceOperations
{
public:
	static bool ConfigureInterface(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);
};
