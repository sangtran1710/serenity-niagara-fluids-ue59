#pragma once

#include "CoreMinimal.h"

class FJsonObject;

/**
 * Bookmark 2 — Fast (< 3s) Static + Numeric Physics & Mathematical Linter for Niagara Scratch Pad HLSL.
 * Catches domain-warp Jacobian folding (det(J) <= 0), FPS-dependent per-tick damping lacking DeltaTime,
 * unclipped Simplex curl cavitation, one-sided wall suction, discontinuous velocity steps, FP32 sin-hash breakdown,
 * unbalanced vertical flux integrals, and sub-voxel force spikes (sigma < 0.5 * voxel_size) before burning GPU cycles.
 */
struct FVFXForgeNiagaraHlslPhysicsLinter
{
	/** Niagara.lint_niagara_hlsl_physics */
	static bool LintPhysics(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
};
