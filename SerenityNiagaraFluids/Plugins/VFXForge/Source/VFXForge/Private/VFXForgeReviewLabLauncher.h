#pragma once
#include "CoreMinimal.h"

namespace VFXForgeReviewLab
{
void Open();
void Shutdown();
bool ResolveWorkspace(int32 Port, const FString& Directory, FString& OutDirectory, FString& Error);
bool ValidateConfig(const FString& Json, const FString& ExpectedDirectory, FString& Error);
#if WITH_DEV_AUTOMATION_TESTS
struct FTestResult { bool Finished = false; bool StartedServer = false; bool OpenedBrowser = false; FString Error; };
FTestResult GetTestResult();
#endif
}

