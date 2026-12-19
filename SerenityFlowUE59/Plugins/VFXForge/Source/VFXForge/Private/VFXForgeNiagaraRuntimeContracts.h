#pragma once

#include "CoreMinimal.h"

class FJsonObject;

/**
 * Bookmark 4.1 — Delivery Runtime Contract Verifier (In-Editor, 0s restart):
 *   1. LiveSwap 0-Reset Continuity: Mutates User.* (Texture / Float / LinearColor) on a live running simulation
 *      without ResetSystem/ReinitializeSystem and verifies monotonic SystemAge + Particle UniqueID/ID/Trajectory continuity.
 *   2. Pure Black (0,0,0) Zero-Lift Preservation: Feeds pure black (0,0,0) texture/color and verifies output RGB == (0,0,0)
 *      with zero brightness-normalization gray lift, paired with pure white (1,1,1) active response proof.
 */
struct FVFXForgeNiagaraRuntimeContracts
{
	/** Niagara.verify_niagara_runtime_contracts */
	static bool VerifyRuntimeContracts(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
};
