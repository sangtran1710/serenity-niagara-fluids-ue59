#pragma once

#include "CoreMinimal.h"

class FJsonObject;

/**
 * Bookmark 3 — Standardized NiagaraSimCache Diagnostic Probe & Optical-Flow "Aperture Trap" Cross-Check.
 * Extracts per-emitter alive counts, speed p10/p50/p90/p99, height/reverse-fall outliers,
 * 2D/3D spatial occupancy & interior cavitation holes, multi-emitter seam CIE DeltaE2000,
 * multi-lag temporal autocorrelation (e.g. 10s/20s/30s), and SimCache physical speed vs screen optical flow.
 */
struct FVFXForgeNiagaraSimCacheProbe
{
	/** Niagara.probe_niagara_simcache */
	static bool ProbeSimCache(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
};
