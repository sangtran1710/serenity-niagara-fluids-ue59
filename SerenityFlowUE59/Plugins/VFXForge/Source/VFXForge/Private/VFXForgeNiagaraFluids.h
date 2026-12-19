#pragma once
#include "CoreMinimal.h"

namespace VFXForgeNiagaraFluids
{
inline FLinearColor Pack(float Emissive,float Occlusion,float Opacity)
{ return FLinearColor(FMath::Clamp(Emissive,0.f,1.f),FMath::Clamp(Occlusion,0.f,1.f),0,FMath::Clamp(Opacity,0.f,1.f)); }
// Cell-constant weight transcribed from inspected M_CrossFadeSpriteLoop (even row-major grid).
inline float LoopWeight(int32 Index,int32 Count)
{
 const float Q=float(Index)/Count,Step=1.f/Count;
 const float T=FMath::Clamp(Q/.5f,0.f,1.f)-FMath::Clamp((Q-(.5f-Step))/.5f,0.f,1.f);
 return T*T*(3.f-2.f*T);
}
inline FLinearColor NormalizeEncoded(const FLinearColor& C)
{
 FVector3f N((C.R-.5f)*2,(C.G-.5f)*2,(C.B-.5f)*2);if(!N.Normalize())N=FVector3f(0,0,1);
 return FLinearColor(N.X*.5f+.5f,N.Y*.5f+.5f,N.Z*.5f+.5f,1);
}
}
