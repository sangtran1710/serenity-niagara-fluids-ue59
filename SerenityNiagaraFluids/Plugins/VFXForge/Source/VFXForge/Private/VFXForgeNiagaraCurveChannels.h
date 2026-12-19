#pragma once
#include "CoreMinimal.h"
#include "Curves/RichCurve.h"
class UNiagaraDataInterfaceCurveBase;
class FJsonObject;
namespace VFXForgeNiagaraCurveChannels
{
struct FChannel { FString Name; FRichCurve* Curve = nullptr; };
bool Get(UNiagaraDataInterfaceCurveBase& Data, TArray<FChannel>& Out);
TSharedRef<FJsonObject> Summarize(UNiagaraDataInterfaceCurveBase& Data, const TArray<float>& Samples);
}
