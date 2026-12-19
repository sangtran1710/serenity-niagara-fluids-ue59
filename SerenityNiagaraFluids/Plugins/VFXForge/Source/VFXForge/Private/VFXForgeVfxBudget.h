#pragma once

#include "CoreMinimal.h"

class FJsonObject;
class FVFXForgeToolRegistry;

namespace VFXForgeVfxBudget
{
	void Register(FVFXForgeToolRegistry& Registry);
	bool Audit(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result);
	bool Poll(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result);
	void ShutdownJobs();
#if WITH_DEV_AUTOMATION_TESTS
	void ExpireJobForTest(const FString& Id);
	void ExhaustDeadlineForTest(const FString& Id);
	void RunJobsForTest();
#endif
	// Aggregate receipts from the existing material collector, not new engine counters.
	TSharedRef<FJsonObject> AggregateMaterials(const TArray<TSharedPtr<FJsonObject>>& Receipts);
	TSharedRef<FJsonObject> AggregateNiagara(const TSharedPtr<FJsonObject>& Inspection,
		const TSharedPtr<FJsonObject>& Simulation);
	// Brief-owned limits only. Missing metrics produce unknown, never a pass.
	bool EvaluateThresholds(const TSharedPtr<FJsonObject>& Metrics, const TSharedPtr<FJsonObject>& Thresholds,
		TSharedPtr<FJsonObject>& Result);
}
