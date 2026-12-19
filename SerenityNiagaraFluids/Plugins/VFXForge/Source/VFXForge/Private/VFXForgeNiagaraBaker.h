#pragma once
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
class FVFXForgeToolRegistry;
class UNiagaraSystem;
class UNiagaraBakerSettings;
namespace VFXForgeNiagaraBaker
{
inline bool HasSpatialSignal(const TArray<FFloat16Color>& Pixels)
{
 if(Pixels.IsEmpty())return false;const auto First=Pixels[0].GetFloats();
 for(const auto& Pixel:Pixels){const auto C=Pixel.GetFloats();if(FMath::Abs(C.R-First.R)>.00001f||FMath::Abs(C.G-First.G)>.00001f||FMath::Abs(C.B-First.B)>.00001f||FMath::Abs(C.A-First.A)>.00001f)return true;}return false;
}
void Register(FVFXForgeToolRegistry& Registry);
bool ReadSettings(UNiagaraSystem& System, TSharedPtr<FJsonObject>& Out);
TSharedRef<FJsonObject> Timing(const UNiagaraBakerSettings& Settings);
bool BeginSmallBake(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Out);
bool PollSmallBake(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Out);
bool AllocateBakeFolder(const FString& Effect,const FString& Name,FString& Folder);
bool WriteBakeFileCreateOnly(const FString& File,const TArray64<uint8>& Bytes);
bool PublishTextureCreateOnly(const FString& Package,const FString& Folder,int32 Width,int32 Height,const TArray<FFloat16Color>& Pixels,bool NormalMap,bool Wrap,TSharedPtr<FJsonObject>& Out);
void RegisterFluids(FVFXForgeToolRegistry& Registry);
}
