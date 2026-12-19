#pragma once

#include "CoreMinimal.h"
#include "Editor/EditorPerformanceSettings.h"
#include "Misc/App.h"

/**
 * Temporarily drives the engine clock at a fixed step and/or keeps the editor from throttling
 * while it is in the background, for one capture. Every change is in memory only (never
 * SaveConfig) and is undone by Restore() or the destructor, whichever comes first, so a capture
 * that is cancelled, fails, or is destroyed mid-PIE still returns the editor to its prior state.
 *
 * Fixed step means each engine tick advances world time by exactly 1/Fps regardless of wall
 * time: a slow or throttled editor produces the same simulation, only later. While active it
 * applies to the whole editor (Slate animation, audio), not only the PIE world.
 */
class FVFXForgeScopedCaptureClock
{
public:
	FVFXForgeScopedCaptureClock(const double FixedFps, const bool bDisableBackgroundThrottle)
	{
		bPreviousFixedStep = FApp::UseFixedTimeStep();
		PreviousFixedDelta = FApp::GetFixedDeltaTime();
		if (FixedFps > 0.0)
		{
			FApp::SetFixedDeltaTime(1.0 / FixedFps);
			FApp::SetUseFixedTimeStep(true);
			bFixedApplied = true;
		}
		if (bDisableBackgroundThrottle)
		{
			if (UEditorPerformanceSettings* Settings = GetMutableDefault<UEditorPerformanceSettings>())
			{
				bPreviousThrottle = Settings->bThrottleCPUWhenNotForeground != 0;
				Settings->bThrottleCPUWhenNotForeground = false;
				bThrottleApplied = true;
			}
		}
	}

	~FVFXForgeScopedCaptureClock() { Restore(); }

	FVFXForgeScopedCaptureClock(const FVFXForgeScopedCaptureClock&) = delete;
	FVFXForgeScopedCaptureClock& operator=(const FVFXForgeScopedCaptureClock&) = delete;

	void Restore()
	{
		if (bFixedApplied)
		{
			FApp::SetUseFixedTimeStep(bPreviousFixedStep);
			FApp::SetFixedDeltaTime(PreviousFixedDelta);
			bFixedApplied = false;
		}
		if (bThrottleApplied)
		{
			if (UEditorPerformanceSettings* Settings = GetMutableDefault<UEditorPerformanceSettings>())
			{
				Settings->bThrottleCPUWhenNotForeground = bPreviousThrottle;
			}
			bThrottleApplied = false;
		}
	}

	bool IsFixedStepApplied() const { return bFixedApplied; }
	bool IsThrottleBypassed() const { return bThrottleApplied; }
	bool WasThrottleEnabled() const { return bPreviousThrottle; }

private:
	bool bPreviousFixedStep = false;
	double PreviousFixedDelta = 1.0 / 30.0;
	bool bPreviousThrottle = false;
	bool bFixedApplied = false;
	bool bThrottleApplied = false;
};
