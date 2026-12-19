#pragma once
#include "CoreMinimal.h"
class FVFXForgeToolRegistry;
class FJsonObject;
class UNiagaraDataInterface;
class UNiagaraSystem;
class FJsonValue;
namespace VFXForgeNiagaraStackIssues
{
    void Register(FVFXForgeToolRegistry& Registry);
    bool Read(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result);
    // Call only on owned inspection objects: native DI feedback may refresh caches.
    TArray<TSharedPtr<FJsonValue>> ReadDataInterfaceFeedback(UNiagaraDataInterface& Interface, UNiagaraSystem* System);
    void AppendValidationSummary(FJsonObject& CompileReport, const TSharedPtr<FJsonObject>& StackReport, bool StackReadSucceeded);
    bool DismissReviewedInfo(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result);
}
