#pragma once
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

namespace VFXForgeArtReview
{
// Checks evidence coverage, never aesthetic truth or reviewer authorship.
bool Evaluate(const TSharedPtr<FJsonObject>& Input, const TArray<TSharedPtr<FJsonObject>>& Captures,
    bool TechnicalPassed, TSharedPtr<FJsonObject>& Out);
bool Record(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Out, bool WriteReport=true);
}
