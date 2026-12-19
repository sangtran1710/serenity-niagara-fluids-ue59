#pragma once
#include "CoreMinimal.h"

namespace VFXForgeCacheCleanup
{
struct FResult
{
    int64 DeletedFiles=0;
    int64 DeletedBytes=0;
    int64 Skipped=0;
    TArray<FString> Issues;
};
// Known generated cache roots only. Does not follow reparse points or touch
// source, assets, reports, deployments, backups or engine-wide caches.
FResult CleanProject(const FString& ProjectDirectory);
void Start();
void Shutdown();
bool IsRunning();
#if WITH_DEV_AUTOMATION_TESTS
void StartForTestProject(const FString& ProjectDirectory);
#endif
}
