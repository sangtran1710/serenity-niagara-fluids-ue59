#pragma once
#include "CoreMinimal.h"
#include "VFXForgeNiagaraModuleTarget.h"
class FVFXForgeToolRegistry;
struct FNiagaraVariable;
namespace VFXForgeNiagaraInputGuard
{
	struct FState;
	void Register(FVFXForgeToolRegistry& Registry);
	void Shutdown();
	bool Capture(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result);
	bool Begin(const TSharedPtr<FJsonObject>& Input, UNiagaraSystem& System, const VFXForgeNiagaraModuleTarget::FResolvedModule& Target,
		const FNiagaraVariable& ChangedVariable, TSharedPtr<FState>& State, TSharedPtr<FJsonObject>& Error);
	bool Verify(const TSharedPtr<FState>& State, bool bBefore, TSharedPtr<FJsonObject>& Error);
	bool RestoreStores(const TSharedPtr<FState>& State);
#if WITH_DEV_AUTOMATION_TESTS
	void InjectFailureForTests(bool Enabled);
	void InjectBatchFailureForTests(int32 Index, bool RecoveryFails);
	bool ExpireBatchForTests(const FString& PlanId);
	void ApplyTestFault(const TSharedPtr<FState>& State);
#endif
}
