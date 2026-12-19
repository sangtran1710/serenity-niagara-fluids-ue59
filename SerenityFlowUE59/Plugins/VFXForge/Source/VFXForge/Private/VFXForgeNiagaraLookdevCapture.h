#pragma once

#include "CoreMinimal.h"
#include "UObject/StrongObjectPtr.h"

class FJsonObject;
class UNiagaraComponent;
class UNiagaraSystem;
class UTexture2D;
class UWorld;

/**
 * Bookmark 1 — In-Editor Deterministic Niagara Capture & Batch Parameter Sweep (0s Editor cold-boot).
 * Also exposes shared User.* live override & fixed-step GPU/CPU simulation helpers reused by Bookmarks 3 & 4.
 */
struct FVFXForgeNiagaraLookdevCapture
{
	/** Niagara.niagara_deterministic_capture */
	static bool DeterministicCapture(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);

	/** Niagara.niagara_parameter_sweep */
	static bool ParameterSweep(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);

	/**
	 * Applies a JSON map of User.* overrides onto a live or pre-activated UNiagaraComponent
	 * without recompiling HLSL or dirtying the UNiagaraSystem asset.
	 * Supports float, int, bool, vec2, vec3, position, vec4, LinearColor, UTexture, and UNiagaraDataInterfaceTexture
	 * (including special synthetic tokens "__SOLID_BLACK__" and "__SOLID_WHITE__" for runtime contract verification).
	 */
	static bool ApplyUserParameterOverrides(
		UNiagaraSystem& System,
		UNiagaraComponent& Component,
		const TSharedPtr<FJsonObject>& UserParameters,
		TArray<TStrongObjectPtr<UTexture2D>>& OutTransientTextures,
		FString& OutErrorCode,
		FString& OutErrorMessage);

	/** Creates a transient uncompressed RGBA8 solid-color UTexture2D (e.g. pure black (0,0,0) or pure white (1,1,1)). */
	static UTexture2D* CreateSolidColorTransientTexture(uint8 R, uint8 G, uint8 B, uint8 A, int32 Size = 32);

	/** Steps a UNiagaraComponent deterministically by TickCount ticks at Dt, flushing both CPU concurrent tasks and GPU compute dispatches. */
	static bool StepComponentDeterministic(
		UWorld* World,
		UNiagaraComponent& Component,
		int32 TickCount,
		double Dt,
		double DeadlineSeconds,
		FString& OutErrorCode,
		FString& OutErrorMessage);
};
