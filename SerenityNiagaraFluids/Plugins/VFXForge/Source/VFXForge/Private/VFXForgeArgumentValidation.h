#pragma once
#include "CoreMinimal.h"
class FJsonObject;
namespace VFXForgeArgumentValidation
{
    // Validate declared JSON shapes before gates or delegates. Opaque maps remain
    // governed by their typed child tool; this is not an arbitrary JSON Schema engine.
    bool Validate(const TSharedPtr<FJsonObject>& Schema, const TSharedPtr<FJsonObject>& Input,
        FString& Path, FString& Reason);
}
