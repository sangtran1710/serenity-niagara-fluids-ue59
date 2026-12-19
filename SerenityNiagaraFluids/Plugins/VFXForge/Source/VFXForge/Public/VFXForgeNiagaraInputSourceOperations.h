#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

/**
 * Writes bounded, inspectable source trees onto Niagara module inputs.
 *
 * The source vocabulary is deliberately finite: literal, linked_parameter, dynamic_input and
 * data_interface. Trees are capped at 10 levels and 64 source nodes so a malformed request cannot
 * construct an unbounded graph.
 */
class VFXFORGE_API FVFXForgeNiagaraInputSourceOperations
{
public:
	static constexpr int32 MaxDepth = 10;
	static constexpr int32 MaxNodeCount = 64;

	static bool SetModuleInputSource(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult,
		TFunction<bool(FString& OutErrorCode, FString& OutErrorMessage)>* OutPostCompileVerify = nullptr);

	static bool SetModuleInputRandomRange(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult,
		TFunction<bool(FString& OutErrorCode, FString& OutErrorMessage)>* OutPostCompileVerify = nullptr);

	/**
	 * Surgically sets one existing rapid iteration child literal on a nested dynamic input.
	 * Preserves sibling inputs, parent dynamic input structure, and node GUIDs.
	 * v1 rejects default promotion, static inputs, bindings, and local override pins.
	 */
	static bool SetModuleChildLiteral(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

#if WITH_DEV_AUTOMATION_TESTS
	static bool bInjectFailurePostStoreMutation;
#endif
};

