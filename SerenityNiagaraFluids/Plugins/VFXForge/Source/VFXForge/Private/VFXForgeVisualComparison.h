#pragma once
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "VFXForgeReviewPng.h"

namespace VFXForgeVisualComparison
{
TSharedRef<FJsonObject> Schema();
struct FSample
{
 double Width=0,Height=0,Aspect=0,Occupancy=0,Energy=0,MeanValue=0,ClippedFraction=0;
 FVector3d Chroma=FVector3d::ZeroVector;
 bool Empty=true,TouchesBorder=false;
};
// Display PNGs interpreted as sRGB; absolute RGB difference from matched clean plate.
bool Sample(const VFXForgeReviewPng::FDecoded& Image,const VFXForgeReviewPng::FDecoded& Background,
 const FIntRect& Roi,double Threshold,FSample& Out);
// Missing contract is unknown, malformed evidence refuses. No caller-authored metric/status is trusted.
bool Measure(const TSharedPtr<FJsonObject>& Input,const TArray<TSharedPtr<FJsonObject>>& Captures,TSharedPtr<FJsonObject>& Out);
// Cannot promote an incomplete legacy art review; only completes its measured-comparison requirement.
void Apply(const TSharedPtr<FJsonObject>& Comparison,TSharedPtr<FJsonObject>& Art);
}
