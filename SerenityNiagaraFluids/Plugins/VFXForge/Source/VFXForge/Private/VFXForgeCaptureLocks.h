#pragma once
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "EditorViewportClient.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"

namespace VFXForgeCaptureLocks
{
struct FRequest { bool Exposure=false,Seed=false;double EV100=0;int32 Offset=0; };
inline bool Parse(const TSharedPtr<FJsonObject>& Input,FRequest& Out,FString& Error)
{
 Out={};Error.Reset();if(!Input)return true;
 Out.Exposure=Input->HasField(TEXT("manual_exposure_ev100"));Out.Seed=Input->HasField(TEXT("random_seed_offset"));
 if(Out.Exposure&&(!Input->TryGetNumberField(TEXT("manual_exposure_ev100"),Out.EV100)||!FMath::IsFinite(Out.EV100)||Out.EV100<-16||Out.EV100>32)){Error=TEXT("manual_exposure_ev100 must be finite in[-16,32].");return false;}
 double Seed=0;if(Out.Seed&&(!Input->TryGetNumberField(TEXT("random_seed_offset"),Seed)||!FMath::IsFinite(Seed)||Seed!=FMath::FloorToDouble(Seed)||Seed<MIN_int32||Seed>MAX_int32)){Error=TEXT("random_seed_offset must be a signed int32 integer.");return false;}
 Out.Offset=int32(Seed);return true;
}
inline bool ValidateSeeds(const UNiagaraSystem& System,const FString& Solo,TArray<TSharedPtr<FJsonValue>>& Evidence,FString& Error)
{
 Evidence.Reset();Error.Reset();
 for(const auto& Handle:System.GetEmitterHandles())
 {
  if(!Handle.GetIsEnabled()||(!Solo.IsEmpty()&&Handle.GetName().ToString()!=Solo))continue;
  const FVersionedNiagaraEmitter Versioned=Handle.GetInstance();
  const auto* Data=Versioned.Emitter?Versioned.Emitter->GetEmitterData(Versioned.Version):nullptr;
  if(!Data||!Data->bDeterminism){Error=TEXT("Seed lock requires authored deterministic stateful emitter: ")+Handle.GetName().ToString()+TEXT(". No source flags changed; transient nondeterministic adapter is not implemented yet.");return false;}
  auto E=MakeShared<FJsonObject>();E->SetStringField(TEXT("emitter"),Handle.GetName().ToString());E->SetStringField(TEXT("version_guid"),Versioned.Version.ToString());E->SetNumberField(TEXT("authored_random_seed"),Data->RandomSeed);E->SetBoolField(TEXT("authored_determinism"),true);Evidence.Add(MakeShared<FJsonValueObject>(E));
 }
 if(Evidence.IsEmpty()){Error=TEXT("No supported enabled emitter for the requested seed lock.");return false;}
 return true;
}
class FScoped
{
 FEditorViewportClient& View;UNiagaraComponent& Component;FRequest Request;FExposureSettings PreviousExposure;int32 PreviousSeed;
public:
 FScoped(FEditorViewportClient& InView,UNiagaraComponent& InComponent,const FRequest& InRequest)
 :View(InView),Component(InComponent),Request(InRequest),PreviousExposure(InView.ExposureSettings),PreviousSeed(InComponent.GetRandomSeedOffset())
 {if(Request.Exposure){View.ExposureSettings.bFixed=true;View.ExposureSettings.FixedEV100=float(Request.EV100);}if(Request.Seed)Component.SetRandomSeedOffset(Request.Offset);}
 ~FScoped(){if(Request.Exposure)View.ExposureSettings=PreviousExposure;if(Request.Seed)Component.SetRandomSeedOffset(PreviousSeed);}
 FScoped(const FScoped&)=delete;FScoped& operator=(const FScoped&)=delete;
};
}
