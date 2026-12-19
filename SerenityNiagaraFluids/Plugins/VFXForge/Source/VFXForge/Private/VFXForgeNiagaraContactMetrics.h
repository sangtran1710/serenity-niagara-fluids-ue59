#pragma once
#include "VFXForgeNiagaraMotionMetrics.h"
namespace VFXForgeNiagaraContact
{
struct FContact
{
 double Time=0; int32 Index=-1,AcquireTag=-1,Ordinal=0;
 FVector Position=FVector::ZeroVector,Normal=FVector::UpVector,Incoming=FVector::ZeroVector,Outgoing=FVector::ZeroVector;
};
bool Reduce(const TArray<VFXForgeNiagaraMotion::FMotionFrame>& Frames,const TArray<FContact>& Events,TSharedPtr<FJsonObject>& Result);
}
