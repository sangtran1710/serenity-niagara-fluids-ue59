#pragma once
#include "CoreMinimal.h"
class FJsonObject;
class FVFXForgeToolRegistry;
class UNiagaraSystem;
namespace VFXForgeNiagaraSimulationAudit
{
	bool Summarize(const TArray<FVector>& Positions, const TArray<FVector>& Velocities, TSharedPtr<FJsonObject>& Result);
	bool CpuTimeline(UNiagaraSystem& System, const FGuid& EmitterId, const TArray<int32>& Steps, TSharedPtr<FJsonObject>& Result);
	bool CpuMotionTrace(UNiagaraSystem& System, const FGuid& EmitterId, const TSharedPtr<FJsonObject>& Options, TSharedPtr<FJsonObject>& Result);
	bool StartContactTrace(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result);
	bool TickContactTrace(TSharedPtr<FJsonObject>& Result); // true while running; result when finished
	void CancelContactTrace();
	bool CpuEventOrigins(UNiagaraSystem& System, const FGuid& SourceId, const TSharedPtr<FJsonObject>& Pair, TSharedPtr<FJsonObject>& Result);
	void EvaluateThresholds(const TSharedPtr<FJsonObject>& Result, const TSharedPtr<FJsonObject>& Thresholds);
	bool Audit(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result);
	bool Begin(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result);
	bool Poll(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result);
	void ShutdownJobs();
	void Register(FVFXForgeToolRegistry& Registry);
}
