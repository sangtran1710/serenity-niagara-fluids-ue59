#pragma once

#include "CoreMinimal.h"

class FJsonObject;

namespace VFXForgeNiagaraLiveComponentInspection
{
/** Read only runtime inspection for Niagara components owned by one live actor. */
bool Inspect(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
}
