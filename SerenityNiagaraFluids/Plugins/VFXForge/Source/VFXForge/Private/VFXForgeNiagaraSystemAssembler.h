#pragma once

#include "CoreMinimal.h"
#include "Templates/SharedPointer.h"

class FJsonObject;

/**
 * VFXForge v1.3 — Declarative Single-Compile Multi-Emitter Niagara System Assembler.
 *
 * Builds or replaces an entire UNiagaraSystem (1..16 Standard CPU/GPU and Stateless emitters,
 * User.* scalar/vector/DataInterface parameters, V2 modules, static switches, module inputs,
 * curves, dynamic input sources, random ranges, renderers, renderer properties, and fixed bounds)
 * in ONE atomic call with deferred compilation (typically 1 RequestCompile total, < 6s).
 */
struct VFXFORGE_API FVFXForgeNiagaraSystemAssembler
{
	static bool AssembleSystemFromSpec(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);
};
