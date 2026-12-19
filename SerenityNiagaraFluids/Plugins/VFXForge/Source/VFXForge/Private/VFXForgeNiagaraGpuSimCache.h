#pragma once

#include "CoreMinimal.h"

class FJsonObject;

/**
 * One GPU SimCache frame from a privately owned preview scene.
 * Does not author, compile, save, or touch the editor world.
 */
struct FVFXForgeNiagaraGpuSimCache
{
	static bool Capture(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);

	/** Validates the same capture inputs and queues one job. success means queued, not captured. */
	static bool Begin(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);

	/** Retrieves one process-local job. success means the token was found, not that capture succeeded. */
	static bool Poll(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);

	/** Cancels a not-yet-running job and drops the core-ticker registration. Safe to call more than once. */
	static void ShutdownJobs();
};
