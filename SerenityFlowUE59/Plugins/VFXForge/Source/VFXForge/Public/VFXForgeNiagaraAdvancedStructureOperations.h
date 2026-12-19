#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

/**
 * Authors the Niagara stage types which are not ordinary module-stack entries.
 *
 * Event handlers and simulation stages own independent scripts and output nodes in the emitter graph.
 * Treating either as a dynamic input or merely appending a row to editor metadata produces an asset which
 * looks named in the timeline but has no compilable stack behind it, so all lifecycle work lives here.
 */
class VFXFORGE_API FVFXForgeNiagaraAdvancedStructureOperations
{
public:
	static bool AddEventHandler(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	static bool RemoveEventHandler(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	static bool AddSimulationStage(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	static bool RemoveSimulationStage(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	static bool GetDataInterfaceBinding(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	static bool SetDataInterfaceBinding(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	static bool SetSimulationStageEnabled(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	static bool MoveSimulationStage(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);
};
