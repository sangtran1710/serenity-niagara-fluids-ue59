#pragma once
#include "CoreMinimal.h"
#include "VFXForgeNiagaraInspection.h"
class FJsonObject;
namespace VFXForgeNiagaraInputResolver
{
bool Read(const TSharedPtr<FJsonObject>& Input, FVFXForgeNiagaraInspection::FModuleInputQuery Query, TSharedPtr<FJsonObject>& Out);
}
