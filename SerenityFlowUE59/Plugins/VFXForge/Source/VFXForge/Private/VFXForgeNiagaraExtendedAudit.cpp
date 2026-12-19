#include "VFXForgeNiagaraExtendedAudit.h"
#include "VFXForgeNiagaraInspection.h"
#include "VFXForgeNiagaraInputResolver.h"
#include "VFXForgeToolRegistry.h"
#include "NiagaraSystem.h"
#include "NiagaraComponent.h"
#include "NiagaraEmitterInstance.h"
#include "NiagaraDataSetAccessor.h"
#include "NiagaraSystemInstance.h"
#include "NiagaraSystemInstanceController.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraRendererProperties.h"
#include "VFXForgeNiagaraStackIssues.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/ARFilter.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"

namespace VFXForgeNiagaraExtendedAudit
{
namespace
{
using O=TSharedPtr<FJsonObject>;using A=TArray<TSharedPtr<FJsonValue>>;
FString S(const O& J,const TCHAR* Key){FString V;if(J)J->TryGetStringField(Key,V);return V;}
bool B(const O& J,const TCHAR* Key){bool V=false;if(J)J->TryGetBoolField(Key,V);return V;}
O Obj(const O& J,const TCHAR* Key){const O* V=nullptr;return J&&J->TryGetObjectField(Key,V)?*V:nullptr;}
A Arr(const O& J,const TCHAR* Key){const A* V=nullptr;return J&&J->TryGetArrayField(Key,V)?*V:A();}
O Add(A& Checks,const TCHAR* Check,const TCHAR* Status,const FString& Reason,const FString& Emitter=FString())
{auto J=MakeShared<FJsonObject>();J->SetStringField(TEXT("check"),Check);J->SetStringField(TEXT("status"),Status);J->SetStringField(TEXT("reason"),Reason);J->SetStringField(TEXT("emitter"),Emitter);Checks.Add(MakeShared<FJsonValueObject>(J));return J;}
void Links(const TSharedPtr<FJsonValue>& V,TSet<FString>& Active,TSet<FString>& Dead,bool Inactive,int32 Depth,bool& Complete)
{
 if(!V)return;if(Depth>64){Complete=false;return;}
 if(V->Type==EJson::String){const FString Name=V->AsString();if(Name.StartsWith(TEXT("User.")))(Inactive?Dead:Active).Add(Name);return;}
 if(V->Type==EJson::Array){for(const auto& E:V->AsArray())Links(E,Active,Dead,Inactive,Depth+1,Complete);return;}
 if(V->Type!=EJson::Object)return;
 const auto J=V->AsObject();if(B(J,TEXT("truncated")))Complete=false;
 for(const auto& P:J->Values)Links(P.Value,Active,Dead,Inactive||P.Key==TEXT("hidden_inputs")||B(J,TEXT("is_hidden")),Depth+1,Complete);
}
bool Vec(const TSharedPtr<FJsonValue>& V,FVector& Out)
{
 if(!V||V->Type!=EJson::Object)return false;const auto J=V->AsObject();double X,Y,Z;
 if(!J->TryGetNumberField(TEXT("x"),X)||!J->TryGetNumberField(TEXT("y"),Y)||!J->TryGetNumberField(TEXT("z"),Z))return false;
 Out=FVector(X,Y,Z);return !Out.ContainsNaN();
}
void Spread(A& Checks,const FString& Name,const FVector& Span,double Threshold,const TCHAR* Method)
{
 const double Max=Span.GetMax(),Ratio=Max>SMALL_NUMBER?Span.GetMin()/Max:0;
 auto J=Add(Checks,TEXT("spread_anisotropy"),Max<=SMALL_NUMBER?TEXT("unknown"):Ratio<Threshold?TEXT("warn"):TEXT("pass"),
  Max<=SMALL_NUMBER?TEXT("Zero spread; axis ratio undefined."):Ratio<Threshold?TEXT("Phan bo phang / flat distribution; measurement only, not an art judgment."):TEXT("Axis spread ratio above configured threshold; not an art judgment."),Name);
 J->SetNumberField(TEXT("threshold"),Threshold);J->SetNumberField(TEXT("axis_ratio"),Ratio);J->SetStringField(TEXT("method"),Method);
 auto Ext=MakeShared<FJsonObject>();Ext->SetNumberField(TEXT("x"),Span.X);Ext->SetNumberField(TEXT("y"),Span.Y);Ext->SetNumberField(TEXT("z"),Span.Z);J->SetObjectField(TEXT("axis_spans"),Ext);
}
}
void AnalyzeInputs(const O& Raw,const O& Resolved,const TArray<FString>& Parameters,double Threshold,A& Checks)
{
 bool Complete=Raw.IsValid()&&B(Raw,TEXT("success"))&&!B(Raw,TEXT("modules_truncated"));TSet<FString> Active,Dead;int32 AuthoredDead=0;
 auto Stage=[&](const O& Stage,const FString& Emitter,bool Enabled)
 {
  for(const auto& MV:Arr(Stage,TEXT("modules")))
  {
   const auto M=MV->AsObject();const bool ModuleActive=Enabled&&B(M,TEXT("enabled"));if(B(M,TEXT("inputs_truncated")))Complete=false;
   for(const auto& IV:Arr(M,TEXT("inputs")))
   {
    const auto I=IV->AsObject();const bool Hidden=B(I,TEXT("is_hidden"));const bool IsModule=B(I,TEXT("is_module_input"));
    const bool Authored=B(I,TEXT("has_override_pin"))||B(I,TEXT("rapid_iteration_present"));
    if(ModuleActive&&Hidden&&IsModule&&Authored)
    {++AuthoredDead;auto J=Add(Checks,TEXT("dead_authored_input"),TEXT("warn"),TEXT("Authored override/rapid-iteration value or curve excluded by current graph static-switch/mode input filter; collapse is not treated as dead."),Emitter);J->SetStringField(TEXT("module"),S(M,TEXT("function_name")));J->SetStringField(TEXT("input"),S(I,TEXT("name")));J->SetField(TEXT("authored_source"),MakeShared<FJsonValueObject>(I));}
    // Graph dependencies outside Module namespace are not independent live consumers.
    if(!IsModule&&!B(I,TEXT("is_static_switch_input")))continue;
    Links(I->TryGetField(TEXT("source_tree")),Active,Dead,!ModuleActive||Hidden,0,Complete);
    const FString Binding=S(I,TEXT("script_default_binding"));if(!B(I,TEXT("has_override_pin"))&&(S(I,TEXT("source"))==TEXT("script_default")||S(I,TEXT("source"))==TEXT("script_default_binding"))&&Binding.StartsWith(TEXT("User.")))(!ModuleActive||Hidden?Dead:Active).Add(Binding);
   }
  }
 };
 for(const auto& E:Arr(Raw,TEXT("emitters"))){const auto J=E->AsObject();for(const auto& ST:Arr(J,TEXT("stages")))Stage(ST->AsObject(),S(J,TEXT("name")),B(J,TEXT("enabled")));}
 for(const auto& ST:Arr(Raw,TEXT("system_stages")))Stage(ST->AsObject(),TEXT("System"),true);
 if(!AuthoredDead)Add(Checks,TEXT("dead_authored_input"),Complete?TEXT("pass"):TEXT("unknown"),Complete?TEXT("No authored controls excluded by graph input filters found."):TEXT("Input traversal incomplete; absence cannot establish pass."));
 for(const auto& P:Parameters)
 {
  const TCHAR* Status=Active.Contains(P)?TEXT("pass"):!Complete?TEXT("unknown"):TEXT("warn");
  auto J=Add(Checks,TEXT("dead_user_parameter"),Status,Active.Contains(P)?TEXT("At least one active module-input consumer found; renderer/custom graph usage is not exhaustively certified."):!Complete?TEXT("Input traversal incomplete; unused status unknown."):Dead.Contains(P)?TEXT("Only inactive/static-hidden module-input consumers found."):TEXT("No module-input consumer found; direct renderer/DI/custom script usage needs separate coverage."));
  J->SetStringField(TEXT("parameter"),P);J->SetBoolField(TEXT("connected_to_dead_input"),Dead.Contains(P));
 }
 if(Parameters.IsEmpty())Add(Checks,TEXT("dead_user_parameter"),TEXT("not_applicable"),TEXT("No User parameters."));
 // Resolved random vector intervals in velocity modules. Never confuse absolute speed with spread.
 for(const auto& EV:Arr(Resolved,TEXT("emitters")))
 {
  const auto E=EV->AsObject();const FString Name=S(E,TEXT("name"));bool Found=false;
  for(const auto& ST:Arr(E,TEXT("stages")))for(const auto& MV:Arr(ST->AsObject(),TEXT("modules")))
  {
   const auto M=MV->AsObject();if(!B(E,TEXT("enabled"))||!B(M,TEXT("enabled"))||!S(M,TEXT("script_path")).Contains(TEXT("Velocity")))continue;
   for(const auto& IV:Arr(M,TEXT("inputs")))
   {
    const auto I=IV->AsObject();const auto R=Obj(I,TEXT("resolution"));FVector Min,Max;
    bool Hidden=false;
    for(const auto& RE:Arr(Raw,TEXT("emitters")))if(S(RE->AsObject(),TEXT("name"))==Name)
     for(const auto& RS:Arr(RE->AsObject(),TEXT("stages")))if(S(RS->AsObject(),TEXT("stage"))==S(ST->AsObject(),TEXT("stage")))
      for(const auto& RM:Arr(RS->AsObject(),TEXT("modules")))if(S(RM->AsObject(),TEXT("function_name"))==S(M,TEXT("function_name")))
       for(const auto& RI:Arr(RM->AsObject(),TEXT("inputs")))if(S(RI->AsObject(),TEXT("name"))==S(I,TEXT("name")))Hidden=B(RI->AsObject(),TEXT("is_hidden"));
    if(Hidden)continue;
    if(S(R,TEXT("kind"))==TEXT("range"))
    {if(Vec(R->TryGetField(TEXT("min")),Min)&&Vec(R->TryGetField(TEXT("max")),Max)){Spread(Checks,Name,(Max-Min).GetAbs(),Threshold,TEXT("resolved_velocity_interval_axis_span_cm_per_second"));Found=true;}}
   }
  }
  if(!Found)Add(Checks,TEXT("spread_anisotropy"),TEXT("unknown"),TEXT("No resolved active vector velocity interval; cone/expressions and runtime spread are not inferred from speed or bounds."),Name);
 }
}
void Append(UNiagaraSystem& System,FVFXForgeToolRegistry& Registry,const O& Input,A& Checks)
{
 const bool Dirty=System.GetOutermost()->IsDirty();
 double Threshold=.15;Input->TryGetNumberField(TEXT("anisotropy_threshold"),Threshold);
 FString EffectRoot=FPackageName::GetLongPackagePath(System.GetOutermost()->GetName());Input->TryGetStringField(TEXT("effect_root"),EffectRoot);
 FVFXForgeNiagaraInspection::FModuleInputQuery Q;Q.AssetPath=System.GetPathName();Q.MaxModules=500;Q.MaxInputsPerModule=200;
 O Raw,Resolved;FVFXForgeNiagaraInspection::ReadModuleInputs(Q,Raw);
 auto ResolveRequest=MakeShared<FJsonObject>();ResolveRequest->SetBoolField(TEXT("include_renderers"),false);VFXForgeNiagaraInputResolver::Read(ResolveRequest,Q,Resolved);
 TArray<FString> Parameters;for(const auto& V:System.GetExposedParameters().ReadParameterVariables())if(V.GetName().ToString().StartsWith(TEXT("User.")))Parameters.Add(V.GetName().ToString());
 AnalyzeInputs(Raw,Resolved,Parameters,Threshold,Checks);
 // Renderer attributes are independent active consumers, not module controls.
 TSet<FString> RendererUsers;
 for(const auto& H:System.GetEmitterHandles())if(H.GetIsEnabled())if(const auto* D=H.GetInstance().GetEmitterData())for(const auto* R:D->GetRenderers())if(R&&R->GetIsEnabled())
  for(const auto& Binding:R->GetBoundAttributes())if(Binding.GetName().ToString().StartsWith(TEXT("User.")))RendererUsers.Add(Binding.GetName().ToString());
 for(const auto& Value:Checks){const auto J=Value->AsObject();if(S(J,TEXT("check"))==TEXT("dead_user_parameter")&&RendererUsers.Contains(S(J,TEXT("parameter")))){J->SetStringField(TEXT("status"),TEXT("pass"));J->SetStringField(TEXT("reason"),TEXT("Active native renderer attribute binding consumes this User parameter."));}}
 auto StackRequest=MakeShared<FJsonObject>();StackRequest->SetStringField(TEXT("asset_path"),System.GetPathName());O NativeStack;const bool StackRead=VFXForgeNiagaraStackIssues::Read(StackRequest,NativeStack);
 FString ComponentPath;Input->TryGetStringField(TEXT("runtime_component_path"),ComponentPath);
 if(!ComponentPath.IsEmpty())
 {
  const auto* Component=FindObject<UNiagaraComponent>(nullptr,*ComponentPath);bool Measured=false;
  if(Component&&Component->GetAsset()==&System)
   if(const auto Controller=Component->GetSystemInstanceController();Controller&&Controller->IsValid()&&Controller->IsSolo())
    if(const auto* Instance=Controller->GetSoloSystemInstance())for(const auto& E:Instance->GetEmitters())
    {
     if(E->GetSimTarget()!=ENiagaraSimTarget::CPUSim||E->GetNumParticles()<2)continue;
     const auto Positions=FNiagaraDataSetAccessor<FNiagaraPosition>::CreateReader(E->GetParticleData(),TEXT("Position"));if(!Positions.IsValid())continue;
     FBox Box(ForceInit);const int32 Count=FMath::Min(4096,E->GetNumParticles());
     for(int32 I=0;I<Count;++I){const FVector P(Positions.Get(I));if(!P.ContainsNaN())Box+=P;}
     if(!Box.IsValid)continue;Spread(Checks,E->GetEmitterHandle().GetName().ToString(),Box.Max-Box.Min,Threshold,TEXT("observed_CPU_simulation_space_position_AABB_first_4096_current_buffer"));
     const auto J=Checks.Last()->AsObject();J->SetNumberField(TEXT("sample_count"),Count);J->SetNumberField(TEXT("particle_count"),E->GetNumParticles());J->SetStringField(TEXT("component_path"),ComponentPath);J->SetStringField(TEXT("observed_at_utc"),FDateTime::UtcNow().ToIso8601());Measured=true;
    }
  if(!Measured)Add(Checks,TEXT("spread_anisotropy"),TEXT("unknown"),TEXT("Requested runtime component unavailable/mismatched, not solo CPU, fewer than two positions or GPU readback unsupported; no tick/seek performed."));
 }
 for(const auto& H:System.GetEmitterHandles())
 {
  const auto* D=H.GetInstance().GetEmitterData();const FString Name=H.GetName().ToString();
  if(!H.GetIsEnabled()){Add(Checks,TEXT("silent_emitter"),TEXT("not_applicable"),TEXT("Emitter disabled."),Name);continue;}
  if(!D){Add(Checks,TEXT("silent_emitter"),TEXT("unknown"),TEXT("Stateless/unavailable emitter spawn coverage."),Name);continue;}
  if(StackRead)for(const auto& Issue:Arr(NativeStack,TEXT("issues")))
  {const auto J=Issue->AsObject();const FString Detail=S(J,TEXT("short_text"))+TEXT(" ")+S(J,TEXT("long_text"));
   if(S(J,TEXT("emitter_name"))==Name&&S(J,TEXT("severity"))==TEXT("error")&&Detail.Contains(TEXT("Spawn")))
   {auto Row=Add(Checks,TEXT("silent_emitter"),TEXT("warn"),TEXT("Native stack reports a spawn/dependency error; active module presence does not prove emission."),Name);Row->SetObjectField(TEXT("native_issue"),J);}}
  bool Spawn=false,Unrecognized=false;
  for(const auto& E:Arr(Raw,TEXT("emitters")))if(S(E->AsObject(),TEXT("name"))==Name)
   for(const auto& ST:Arr(E->AsObject(),TEXT("stages")))for(const auto& MV:Arr(ST->AsObject(),TEXT("modules")))
   {const auto M=MV->AsObject();if(!B(M,TEXT("enabled")))continue;const FString Path=S(M,TEXT("script_path"));if(Path.Contains(TEXT("SpawnRate"))||Path.Contains(TEXT("SpawnBurst"))||Path.Contains(TEXT("SpawnPerUnit"))||Path.Contains(TEXT("SpawnFromOtherEmitter")))Spawn=true;else if(S(ST->AsObject(),TEXT("stage"))==TEXT("EmitterUpdate")&&!Path.Contains(TEXT("EmitterState")))Unrecognized=true;}
  bool DisabledSource=false;
  for(const auto& Event:D->GetEventHandlers())if(Event.ExecutionMode==EScriptExecutionMode::SpawnedParticles&&Event.SpawnNumber>0)
  {
   bool SourceEnabled=!Event.SourceEmitterID.IsValid()?H.GetIsEnabled():false;
   for(const auto& Source:System.GetEmitterHandles())if(Source.GetId()==Event.SourceEmitterID)SourceEnabled=Source.GetIsEnabled();
   if(SourceEnabled)Spawn=true;else DisabledSource=true;
  }
  if(DisabledSource)Add(Checks,TEXT("silent_emitter"),TEXT("warn"),TEXT("Spawning event handler depends on a disabled or absent source emitter."),Name);
  Add(Checks,TEXT("silent_emitter"),Spawn?TEXT("pass"):Unrecognized?TEXT("unknown"):TEXT("warn"),Spawn?TEXT("Active spawn candidate/event handler found; runtime emission still requires observation."):Unrecognized?TEXT("No known spawn module; custom emitter-update scripts may write spawn info."):TEXT("Enabled emitter has no active known spawn module or spawning event handler."),Name);
  int32 Renderers=0;for(const auto* R:D->GetRenderers()){++Renderers;if(R&&!R->GetIsEnabled()){auto J=Add(Checks,TEXT("silent_emitter"),TEXT("warn"),TEXT("Renderer disabled in enabled emitter."),Name);J->SetStringField(TEXT("renderer"),R->GetClass()->GetName());}}
  if(!Renderers)Add(Checks,TEXT("silent_emitter"),TEXT("warn"),TEXT("Enabled emitter has no renderer; event-only intent is not judged."),Name);
 }
 auto DependencyRequest=MakeShared<FJsonObject>();DependencyRequest->SetStringField(TEXT("asset_path"),System.GetPathName());
 DependencyRequest->SetArrayField(TEXT("allowed_roots"),{MakeShared<FJsonValueString>(EffectRoot),MakeShared<FJsonValueString>(TEXT("/Script")),MakeShared<FJsonValueString>(TEXT("/Engine"))});DependencyRequest->SetNumberField(TEXT("max_results"),1000);
 O Dependencies;const bool Closure=Registry.ExecuteTool(TEXT("AssetRegistry"),TEXT("audit_asset_dependency_closure"),DependencyRequest,Dependencies);
 const A External=Arr(Dependencies,TEXT("violations"));auto Dep=Add(Checks,TEXT("external_dependency"),!Closure||B(Dependencies,TEXT("truncated"))||B(Dependencies,TEXT("depth_limited"))?TEXT("unknown"):External.IsEmpty()?TEXT("pass"):TEXT("warn"),TEXT("Recursive dependency closure outside effect folder (Engine/Script excluded); listing only, not a correctness judgment."));
 Dep->SetStringField(TEXT("effect_root"),EffectRoot);Dep->SetArrayField(TEXT("dependencies"),External);if(Dependencies)Dep->SetObjectField(TEXT("closure_audit"),Dependencies);
 auto& AR=FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
 if(AR.IsLoadingAssets()){Add(Checks,TEXT("orphan_effect_asset"),TEXT("unknown"),TEXT("Asset Registry discovery incomplete."));}
 else
 {
  FARFilter Filter;Filter.PackagePaths.Add(*EffectRoot);Filter.bRecursivePaths=true;TArray<FAssetData> Assets;AR.GetAssets(Filter,Assets);int32 Orphans=0;
  for(const auto& Asset:Assets){TArray<FName> Referencers;AR.GetReferencers(Asset.PackageName,Referencers,UE::AssetRegistry::EDependencyCategory::Package);Referencers.Remove(Asset.PackageName);if(Referencers.IsEmpty()){++Orphans;auto J=Add(Checks,TEXT("orphan_effect_asset"),TEXT("warn"),TEXT("No Asset Registry package referencer; runtime string loads/external projects are not covered. Report only; never delete/move."));J->SetStringField(TEXT("asset_path"),Asset.GetObjectPathString());}}
  if(!Orphans)Add(Checks,TEXT("orphan_effect_asset"),TEXT("pass"),TEXT("No zero-package-referencer asset found in effect folder; runtime usage not certified."));
 }
 if(System.GetOutermost()->IsDirty()!=Dirty)Add(Checks,TEXT("read_only_integrity"),TEXT("warn"),TEXT("Package dirty state changed during inspection; investigate before claiming a read-only result."));
}
}
