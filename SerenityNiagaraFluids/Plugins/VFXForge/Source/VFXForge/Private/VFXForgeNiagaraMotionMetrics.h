#pragma once
#include "CoreMinimal.h"
class FJsonObject;
namespace VFXForgeNiagaraMotion
{
struct FParticle
{
 int32 Index = -1, AcquireTag = -1;
 FVector Position = FVector::ZeroVector, Velocity = FVector::ZeroVector;
 double Age = 0;
 FVector2D SpriteSize = FVector2D::ZeroVector;
 bool HasAge = false, HasSpriteSize = false;
};
struct FMotionFrame { double Time = 0; TArray<FParticle> Particles; };
// Identity includes AcquireTag: reused Niagara ID indices are different particles.
bool Reduce(const TArray<FMotionFrame>& Frames, TSharedPtr<FJsonObject>& Result);
}
