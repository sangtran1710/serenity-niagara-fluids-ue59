#pragma once

#include "CoreMinimal.h"
#include "Misc/EngineVersionComparison.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterInstance.h"
#include "NiagaraTypes.h"

// Read-only capture limits and fact labels shared by review and PIE captures.
// Nothing here judges art: it only bounds work and names measured state.

inline const TCHAR* VFXForgeExecutionStateName(const ENiagaraExecutionState State)
{
	switch (State)
	{
	case ENiagaraExecutionState::Active: return TEXT("active");
	case ENiagaraExecutionState::Inactive: return TEXT("inactive");
	case ENiagaraExecutionState::InactiveClear: return TEXT("inactive_clear");
	case ENiagaraExecutionState::Complete: return TEXT("complete");
	case ENiagaraExecutionState::Disabled: return TEXT("disabled");
	default: return TEXT("unknown");
	}
}

/** True for GPU compute emitters. UE 5.3 exposes the sim target only via cached emitter data. */
inline bool VFXForgeEmitterIsGpu(const FNiagaraEmitterInstance& Emitter)
{
#if UE_VERSION_OLDER_THAN(5, 8, 0)
	const FVersionedNiagaraEmitterData* Data = Emitter.GetCachedEmitterData();
	return Data && Data->SimTarget == ENiagaraSimTarget::GPUComputeSim;
#else
	return Emitter.GetSimTarget() == ENiagaraSimTarget::GPUComputeSim;
#endif
}

/** UE 5.3 declares FNiagaraEmitterInstance::GetExecutionState non-const. */
inline const TCHAR* VFXForgeEmitterStateName(FNiagaraEmitterInstance& Emitter)
{
	return VFXForgeExecutionStateName(Emitter.GetExecutionState());
}

namespace VFXForgeCaptureLimits
{
/** Review sequences up to this size keep the historical contract (art review, Lab push). */
constexpr int32 LegacySequenceFrames = 30;
/** Upper bound for one continuous review sequence or PIE clip, e.g. 8 s at 30 FPS. */
constexpr int32 MaxSequenceFrames = 240;
/** Pre-capture bounds/warm passes re-seek from age 0; they never use more ages than this. */
constexpr int32 MaxPrepassSamples = 30;

/**
 * Validates a review-sequence size. Frames beyond the legacy 30 require one continuous
 * simulation (otherwise each frame re-seeks from 0, quadratic cost) and exclude per-particle
 * CPU samples (their JSON would exceed the MCP serialization bound).
 */
inline bool ValidateSequenceFrames(const int32 FrameCount, const bool bContinuous, const bool bSampleCpuParticles, FString& OutError)
{
	if (FrameCount < 3 || FrameCount > MaxSequenceFrames)
	{
		OutError = FString::Printf(TEXT("frame_count must be 3..%d."), MaxSequenceFrames);
		return false;
	}
	if (FrameCount > LegacySequenceFrames && !bContinuous)
	{
		OutError = FString::Printf(TEXT("More than %d frames requires continuous_simulation=true; per-frame reinitialization would re-simulate from age 0 for every frame."), LegacySequenceFrames);
		return false;
	}
	if (FrameCount > LegacySequenceFrames && bSampleCpuParticles)
	{
		OutError = FString::Printf(TEXT("sample_cpu_particles is limited to %d frames; use per_emitter_particle_counts for longer clips."), LegacySequenceFrames);
		return false;
	}
	return true;
}

/** Zero-padded so lexical order equals frame order: 01..99, or 001..240 when longer. */
inline FString SequenceFrameFileName(const int32 FrameIndex, const int32 FrameCount)
{
	return FrameCount > 99
		? FString::Printf(TEXT("%03d_Frame.png"), FrameIndex + 1)
		: FString::Printf(TEXT("%02d_Frame.png"), FrameIndex + 1);
}

/** At most MaxSamples evenly spaced indices of [0, Count), always including first and last. */
inline TArray<int32> PrepassIndices(const int32 Count, const int32 MaxSamples = MaxPrepassSamples)
{
	TArray<int32> Indices;
	if (Count <= 0) return Indices;
	if (Count <= MaxSamples || MaxSamples < 2)
	{
		for (int32 Index = 0; Index < Count; ++Index) Indices.Add(Index);
		return Indices;
	}
	for (int32 Sample = 0; Sample < MaxSamples; ++Sample)
	{
		Indices.AddUnique(FMath::RoundToInt(static_cast<double>(Sample) * (Count - 1) / (MaxSamples - 1)));
	}
	return Indices;
}
} // namespace VFXForgeCaptureLimits
