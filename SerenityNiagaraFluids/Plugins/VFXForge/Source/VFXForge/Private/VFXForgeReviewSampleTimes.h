#pragma once
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
namespace VFXForgeReviewSampleTimes
{
inline bool Parse(const TSharedPtr<FJsonObject>& Input,TArray<double>& Times,FString& Error)
{
 Times.Reset();Error.Reset();if(!Input||!Input->HasField(TEXT("sample_times_seconds")))return true;
 for(const TCHAR* Field:{TEXT("start_seconds"),TEXT("end_seconds"),TEXT("frame_count")})if(Input->HasField(Field)){Error=TEXT("sample_times_seconds cannot be combined with start_seconds/end_seconds/frame_count; no implicit override.");return false;}
 const TArray<TSharedPtr<FJsonValue>>* Values=nullptr;
 if(!Input->TryGetArrayField(TEXT("sample_times_seconds"),Values)||!Values||Values->Num()<3||Values->Num()>240){Error=TEXT("sample_times_seconds requires3..240 exact ages; no truncation or automatic padding.");return false;}
 for(const auto& Value:*Values)
 {
  double Age=0;if(!Value.IsValid()||Value->Type!=EJson::Number||!Value->TryGetNumber(Age)||!FMath::IsFinite(Age)||Age<0||Age>60){Times.Reset();Error=TEXT("Each sample age must be a finite numeric0..60 seconds.");return false;}
  // Niagara DesiredAge consumes float; distinguish times at the native boundary.
  if(!Times.IsEmpty()&&static_cast<float>(Age)<=static_cast<float>(Times.Last())){Times.Reset();Error=TEXT("Sample ages must be strictly increasing and distinct after native float conversion; no sorting, deduplication or nearest-frame substitution.");return false;}
  Times.Add(Age);
 }
 return true;
}
}
