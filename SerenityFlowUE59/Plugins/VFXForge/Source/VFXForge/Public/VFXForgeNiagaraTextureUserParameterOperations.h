#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

/** Reads or changes the texture stored by an existing NiagaraDataInterfaceTexture user parameter. */
class VFXFORGE_API FVFXForgeNiagaraTextureUserParameterOperations
{
public:
	/** Add or idempotently update a narrowly typed NiagaraDataInterfaceTexture User parameter. */
	static bool AddTextureUserParameter(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	static bool GetTextureUserParameter(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	static bool SetTextureUserParameter(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);
};
