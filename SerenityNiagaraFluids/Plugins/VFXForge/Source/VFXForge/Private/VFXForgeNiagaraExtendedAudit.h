#pragma once
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
class UNiagaraSystem;
class FVFXForgeToolRegistry;
namespace VFXForgeNiagaraExtendedAudit
{
void Append(UNiagaraSystem& System,FVFXForgeToolRegistry& Registry,const TSharedPtr<FJsonObject>& Input,TArray<TSharedPtr<FJsonValue>>& Checks);
// Shared classification seam: tests exercise identical evidence handling without a renderer.
void AnalyzeInputs(const TSharedPtr<FJsonObject>& Raw,const TSharedPtr<FJsonObject>& Resolved,const TArray<FString>& Parameters,double Threshold,TArray<TSharedPtr<FJsonValue>>& Checks);
}
