#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

namespace VFXForgeReviewSweep
{
// Game-thread ownership flag shared with tool execution and cache cleanup.
bool IsRunning();
void SetRunning(bool Value);

struct FPlan
{
	TArray<double> Times;
	TArray<FString> Views;
	double Step = 1.0 / 60.0;
	double EV100 = 0;
	double Fov = 60;
	double Yaw = 0;
	double Framing = 1;
	int32 Seed = 0;
	bool Repeat = true;
	bool RequireSeed = false;
};
bool Parse(const TSharedPtr<FJsonObject>& Input, FPlan& Out, FString& Error);
FVector ViewDirection(const FString& View);
struct FRow
{
	FString Label;
	TArray<FString> Images;
};
bool ContactSheet(const TArray<FRow>& Rows, const TArray<double>& Times, const FString& Path, FString& Error);
// Actual composited RGB differences, not effect masks, art grades or world determinism.
bool Compare(const FString& A, const FString& B, TSharedPtr<FJsonObject>& Out, FString& Error);
}
