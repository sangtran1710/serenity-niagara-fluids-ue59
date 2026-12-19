#include "VFXForgeNiagaraPolicyTools.h"
#include "VFXForgeNiagaraExtendedAudit.h"
#include "VFXForgeToolRegistry.h"
#include "VFXForgeNiagaraStackAccess.h"
#include "Dom/JsonObject.h"
#include "NiagaraSystem.h"
#include "NiagaraEffectType.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraScript.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeFunctionCall.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Misc/SecureHash.h"
#include "HAL/FileManager.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace VFXForgeNiagaraPolicyTools
{
using FObject=TSharedPtr<FJsonObject>;
static bool Fail(FObject& Out,const TCHAR* Code,const FString& Reason){Out=MakeShared<FJsonObject>();Out->SetBoolField(TEXT("success"),false);Out->SetStringField(TEXT("error_code"),Code);Out->SetStringField(TEXT("message"),Reason);return false;}
static FString Path(const UObject* Object){return Object?Object->GetPathName():FString();}
static bool Compiled(UNiagaraSystem* System)
{
 if(System->HasOutstandingCompilationRequests(false))return false;
 TArray<UNiagaraScript*> Scripts={System->GetSystemSpawnScript(),System->GetSystemUpdateScript()};
 for(const auto& H:System->GetEmitterHandles())if(auto* D=H.GetInstance().GetEmitterData())D->GetScripts(Scripts);
 for(const auto* Script:Scripts)if(!Script||(Script->GetLastCompileStatus()!=ENiagaraScriptCompileStatus::NCS_UpToDate&&Script->GetLastCompileStatus()!=ENiagaraScriptCompileStatus::NCS_UpToDateWithWarnings))return false;
 return !Scripts.IsEmpty();
}
static bool Assign(const FObject& Input,FObject& Out)
{
 if(!IsInGameThread())return Fail(Out,TEXT("GAME_THREAD_REQUIRED"),TEXT("Unreal object mutation requires game thread."));
 FString Asset,TypePath,Expected;bool Save=false;
 Input->TryGetStringField(TEXT("asset_path"),Asset);Input->TryGetStringField(TEXT("effect_type_path"),TypePath);Input->TryGetStringField(TEXT("expected_effect_type_path"),Expected);Input->TryGetBoolField(TEXT("save_asset"),Save);
 const FString Package=FPackageName::ObjectPathToPackageName(Asset);
 if(!Package.StartsWith(TEXT("/Game/"))||!FPackageName::IsValidLongPackageName(Package))return Fail(Out,TEXT("TARGET_NOT_PROJECT_ASSET"),TEXT("Only an existing /Game/ Niagara System can be assigned."));
 auto* System=LoadObject<UNiagaraSystem>(nullptr,*Asset);auto* Type=LoadObject<UNiagaraEffectType>(nullptr,*TypePath);
 if(!System||!Type)return Fail(Out,TEXT("ASSET_NOT_FOUND"),TEXT("Existing Niagara System and Effect Type required; assignment never creates a policy."));
 auto* Old=System->GetEffectType();
 const FString ExpectedCanonical=Expected.IsEmpty()?FString():FPackageName::ExportTextPathToObjectPath(Expected);
 if(Path(Old)!=ExpectedCanonical)return Fail(Out,TEXT("EFFECT_TYPE_STALE"),TEXT("Expected current Effect Type object path differs. Inspect and retry deliberately."));
 if(System->GetOutermost()->IsDirty())return Fail(Out,TEXT("TARGET_DIRTY"),TEXT("Save/review existing edits before assignment; this tool never saves unrelated dirty work."));
 if(System->HasOutstandingCompilationRequests(false))return Fail(Out,TEXT("COMPILE_PENDING"),TEXT("Finish current compile before assignment."));
 const FString File=FPackageName::LongPackageNameToFilename(Package,FPackageName::GetAssetPackageExtension());FString Backup;
 if(Save)
 {
  if(!IFileManager::Get().FileExists(*File))return Fail(Out,TEXT("CHECKPOINT_REQUIRED"),TEXT("Save a baseline of the system before persisted assignment."));
  for(const TCHAR* Extension:{TEXT(".uexp"),TEXT(".ubulk"),TEXT(".upayload")})if(IFileManager::Get().FileExists(*FPaths::ChangeExtension(File,Extension)))return Fail(Out,TEXT("CHECKPOINT_SIDECAR_UNSUPPORTED"),TEXT("Separate sidecar backup not supported by this assignment adapter."));
  const FString Root=FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Checkpoints");
  for(int32 I=1;I<100;++I){const FString Folder=Root/FString::Printf(TEXT("%02d_EffectType"),I);if(!IFileManager::Get().DirectoryExists(*Folder)){IFileManager::Get().MakeDirectory(*Folder,true);Backup=Folder/TEXT("NS_Before.uasset");break;}}
  if(Backup.IsEmpty()||IFileManager::Get().Copy(*Backup,*File,false,false)!=COPY_OK||FMD5Hash::HashFile(*Backup)!=FMD5Hash::HashFile(*File))return Fail(Out,TEXT("CHECKPOINT_FAILED"),Backup);
 }
 FScopedTransaction Transaction(NSLOCTEXT("VFXForge","AssignEffectType","Forge Assign Niagara Effect Type"));System->SetEffectType(Type);System->RequestCompile(false);System->WaitForCompilationComplete(true,false);
 auto Rollback=[&](const TCHAR* Code)
 {
  Transaction.Cancel();System->SetEffectType(Old);System->RequestCompile(false);System->WaitForCompilationComplete(true,false);
  const bool Memory=System->GetEffectType()==Old&&Compiled(System);bool Disk=!Save;
  if(Save)Disk=IFileManager::Get().Copy(*File,*Backup,true,false)==COPY_OK&&FMD5Hash::HashFile(*File)==FMD5Hash::HashFile(*Backup);
  System->GetOutermost()->SetDirtyFlag(!Memory||!Disk);Fail(Out,Code,TEXT("Assignment failed; inspect reported recovery outcome before retrying."));Out->SetBoolField(TEXT("memory_restored"),Memory);Out->SetBoolField(TEXT("disk_restored"),Disk);Out->SetStringField(TEXT("backup_file"),Backup);return false;
 };
 if(!Compiled(System)||System->GetEffectType()!=Type)return Rollback(TEXT("ASSIGNMENT_COMPILE_FAILED"));
 if(Save)
 {
  FSavePackageArgs Args;Args.TopLevelFlags=RF_Public|RF_Standalone;Args.SaveFlags=SAVE_NoError;
  if(!UPackage::SavePackage(System->GetOutermost(),System,*File,Args))return Rollback(TEXT("SAVE_FAILED"));
 }
 Out=MakeShared<FJsonObject>();Out->SetBoolField(TEXT("success"),true);Out->SetStringField(TEXT("asset_path"),System->GetPathName());Out->SetStringField(TEXT("effect_type_path"),Path(System->GetEffectType()));Out->SetStringField(TEXT("previous_effect_type_path"),Path(Old));Out->SetBoolField(TEXT("compiled"),true);Out->SetBoolField(TEXT("saved"),Save);Out->SetStringField(TEXT("backup_file"),Backup);return true;
}
static bool Audit(FVFXForgeToolRegistry& Registry,const FObject& Input,FObject& Out)
{
 if(!IsInGameThread())return Fail(Out,TEXT("GAME_THREAD_REQUIRED"),TEXT("Read Niagara state on game thread."));
 FString Asset;Input->TryGetStringField(TEXT("asset_path"),Asset);auto* System=LoadObject<UNiagaraSystem>(nullptr,*Asset);
 if(!System)return Fail(Out,TEXT("ASSET_NOT_FOUND"),TEXT("Niagara System required."));
 Out=MakeShared<FJsonObject>();Out->SetBoolField(TEXT("success"),true);Out->SetBoolField(TEXT("read_only"),true);Out->SetStringField(TEXT("asset_path"),System->GetPathName());TArray<TSharedPtr<FJsonValue>> Checks;
 auto Add=[&](const TCHAR* Check,const TCHAR* Status,const FString& Reason,const FString& Emitter=FString())
 {auto J=MakeShared<FJsonObject>();J->SetStringField(TEXT("check"),Check);J->SetStringField(TEXT("status"),Status);J->SetStringField(TEXT("reason"),Reason);J->SetStringField(TEXT("emitter"),Emitter);Checks.Add(MakeShared<FJsonValueObject>(J));};
 Add(TEXT("effect_type"),System->GetEffectType()?TEXT("pass"):TEXT("warn"),System->GetEffectType()?Path(System->GetEffectType()):TEXT("No Effect Type assigned."));
 const auto Bounds=System->GetFixedBounds();const bool Fixed=System->bFixedBounds&&Bounds.IsValid&&Bounds.GetExtent().GetMin()>0&&!Bounds.Min.ContainsNaN()&&!Bounds.Max.ContainsNaN();
 Add(TEXT("bounds"),Fixed?TEXT("pass"):TEXT("unknown"),Fixed?TEXT("Nonzero system fixed bounds configured; rendered containment over lifetime is unmeasured."):TEXT("No valid nonzero system fixed bounds; emitter/dynamic/component bounds and runtime containment require observation."));
 int32 Count=0;for(const auto& V:System->GetExposedParameters().ReadParameterVariables())if(V.GetName().ToString().StartsWith(TEXT("User.")))++Count;
 Out->SetNumberField(TEXT("user_parameter_count"),Count);Add(TEXT("user_parameters"),TEXT("pass"),FString::Printf(TEXT("Observed %d User parameters. Count only; no arbitrary budget inferred."),Count));
 Add(TEXT("prefix"),System->GetName().StartsWith(TEXT("NS_"))?TEXT("pass"):TEXT("warn"),TEXT("Expected Epic NS_ system prefix; project folder policy is audited in Knowledge."));
 const TSharedPtr<FJsonObject>* Roles=nullptr;Input->TryGetObjectField(TEXT("expected_sim_targets"),Roles);
 TArray<UNiagaraGraph*> Graphs;bool UnknownScripts=false;
 for(auto* Script:{System->GetSystemSpawnScript(),System->GetSystemUpdateScript()})if(Script){if(auto* G=VFXForgeNiagaraStackAccess::GetGraphForSource(Script->GetLatestSource()))Graphs.AddUnique(G);else UnknownScripts=true;}
 if(System->GetEmitterHandles().IsEmpty()){Add(TEXT("sim_target"),TEXT("not_applicable"),TEXT("No emitters."));Add(TEXT("persistent_ids_events"),TEXT("not_applicable"),TEXT("No emitters/events."));}
 for(const auto& H:System->GetEmitterHandles())
 {
  const FString Name=H.GetName().ToString();const auto* D=H.GetInstance().GetEmitterData();
  if(!D){Add(TEXT("sim_target"),TEXT("unknown"),TEXT("No standard emitter data (possibly stateless)."),Name);Add(TEXT("persistent_ids_events"),TEXT("unknown"),TEXT("No standard emitter data."),Name);UnknownScripts=true;continue;}
  const FString Actual=D->SimTarget==ENiagaraSimTarget::CPUSim?TEXT("CPU"):TEXT("GPUCompute");FString Expected;
  const bool Declared=Roles&&(*Roles)->TryGetStringField(Name,Expected)&&(Expected==TEXT("CPU")||Expected==TEXT("GPUCompute"));
  Add(TEXT("sim_target"),!Declared?TEXT("unknown"):Actual==Expected?TEXT("pass"):TEXT("warn"),Declared?TEXT("Declared role target ")+Expected+TEXT("; actual ")+Actual:TEXT("Actual ")+Actual+TEXT("; role expectation not supplied, suitability unknown."),Name);
  TArray<UNiagaraScript*> Scripts;D->GetScripts(Scripts);bool Requires=false,Current=!System->HasOutstandingCompilationRequests(false);
  for(const auto* S:Scripts){if(!S){Current=false;continue;}Requires|=S->GetVMExecutableDataCompilationId().bRequiresPersistentIDs;Current&=S->GetLastCompileStatus()==ENiagaraScriptCompileStatus::NCS_UpToDate||S->GetLastCompileStatus()==ENiagaraScriptCompileStatus::NCS_UpToDateWithWarnings;}
  const int32 Events=D->GetEventHandlers().Num();const TCHAR* IDStatus=!Current?TEXT("unknown"):Requires?(D->bRequiresPersistentIDs?TEXT("pass"):TEXT("warn")):Events?TEXT("unknown"):TEXT("not_applicable");
  Add(TEXT("persistent_ids_events"),IDStatus,FString::Printf(TEXT("event_handlers=%d; persistent_ids=%d; compiled_requires_ids=%d; compiled_current=%d. Event payload/source routing not proven by flags alone."),Events,int32(D->bRequiresPersistentIDs),int32(Requires),int32(Current)),Name);
  if(auto* G=VFXForgeNiagaraStackAccess::GetGraphForSource(D->GraphSource))Graphs.AddUnique(G);else UnknownScripts=true;
 }
 TSet<UNiagaraGraph*> Seen;int32 Deprecated=0,Calls=0;
 while(!Graphs.IsEmpty())
 {
  auto* G=Graphs.Pop(EAllowShrinking::No);if(Seen.Contains(G))continue;Seen.Add(G);if(Seen.Num()>512){UnknownScripts=true;break;}
  for(const auto& Node:G->Nodes)if(auto* Call=Cast<UNiagaraNodeFunctionCall>(Node.Get());Call&&Call->FunctionScript)
  {
   if(++Calls>10000){UnknownScripts=true;Graphs.Reset();break;}
   auto* Script=Call->FunctionScript.Get();
   if(Script->IsVersioningEnabled()&&(!Call->SelectedScriptVersion.IsValid()||!Script->FindVersionData(Call->SelectedScriptVersion))){UnknownScripts=true;continue;}
   const auto* Data=Script->GetScriptData(Call->SelectedScriptVersion);if(!Data){UnknownScripts=true;continue;}
   if(Data->bDeprecated){++Deprecated;Add(TEXT("deprecated_module"),TEXT("warn"),Script->GetPathName());}
   if(auto* Called=Call->GetCalledGraph())Graphs.Add(Called);else UnknownScripts=true;
  }
 }
 Add(TEXT("deprecated_modules"),Deprecated?TEXT("warn"):UnknownScripts?TEXT("unknown"):Calls?TEXT("pass"):TEXT("not_applicable"),FString::Printf(TEXT("%d deprecated of %d script-backed calls inspected recursively (including disabled calls). Missing versions/graphs or traversal limits yield unknown; no compile or fix performed."),Deprecated,Calls));
 double Threshold=.15;if(Input->HasField(TEXT("anisotropy_threshold"))&&(!Input->TryGetNumberField(TEXT("anisotropy_threshold"),Threshold)||!FMath::IsFinite(Threshold)||Threshold<=0||Threshold>1))return Fail(Out,TEXT("INVALID_ARGUMENT"),TEXT("anisotropy_threshold must be finite in (0,1]."));
 FString Root;if(Input->HasField(TEXT("effect_root"))&&(!Input->TryGetStringField(TEXT("effect_root"),Root)||!Root.StartsWith(TEXT("/Game/"))||!FPackageName::IsValidLongPackageName(Root)))return Fail(Out,TEXT("INVALID_ARGUMENT"),TEXT("effect_root must be a /Game package folder."));
 VFXForgeNiagaraExtendedAudit::Append(*System,Registry,Input,Checks);
 Out->SetArrayField(TEXT("checks"),Checks);return true;
}
void Register(FVFXForgeToolRegistry& Registry)
{
 for(bool Write:{false,true})
 {
  auto Properties=MakeShared<FJsonObject>();auto P=[](const TCHAR* Type){auto J=MakeShared<FJsonObject>();J->SetStringField(TEXT("type"),Type);return J;};Properties->SetObjectField(TEXT("asset_path"),P(TEXT("string")));TArray<TSharedPtr<FJsonValue>> Required={MakeShared<FJsonValueString>(TEXT("asset_path"))};
  if(Write){for(const TCHAR* Key:{TEXT("effect_type_path"),TEXT("expected_effect_type_path")}){Properties->SetObjectField(Key,P(TEXT("string")));Required.Add(MakeShared<FJsonValueString>(Key));}Properties->SetObjectField(TEXT("save_asset"),P(TEXT("boolean")));Required.Add(MakeShared<FJsonValueString>(TEXT("save_asset")));}
  else {Properties->SetObjectField(TEXT("expected_sim_targets"),P(TEXT("object")));Properties->SetObjectField(TEXT("effect_root"),P(TEXT("string")));Properties->SetObjectField(TEXT("anisotropy_threshold"),P(TEXT("number")));Properties->SetObjectField(TEXT("runtime_component_path"),P(TEXT("string")));}
  auto Schema=P(TEXT("object"));Schema->SetBoolField(TEXT("additionalProperties"),false);Schema->SetObjectField(TEXT("properties"),Properties);Schema->SetArrayField(TEXT("required"),Required);
  FVFXForgeToolDefinition Tool;Tool.ToolsetName=TEXT("Niagara");Tool.Name=Write?TEXT("assign_niagara_effect_type"):TEXT("audit_niagara_system_checklist");Tool.Description=Write?TEXT("Assign existing Effect Type to clean /Game/ system, guarded expected current object path (empty for none), compile/readback and optional checkpointed save. Requires bound Knowledge gate."):TEXT("Read-only per-check pass/warn/unknown/not_applicable; no score or fixes. expected_sim_targets maps emitter names to CPU/GPUCompute role expectations. Bounds/flags alone do not prove runtime suitability.");Tool.InputSchema=Schema;Tool.bRequiresKnowledgeGate=Write;
  Tool.Execute.BindLambda([Write,&Registry](const FObject& Input,FObject& Out){if(Write&&!Registry.HasKnowledgeGateValidator())return Fail(Out,TEXT("EDIT_GATE_UNAVAILABLE"),TEXT("Assignment requires a bound Knowledge validator."));return Write?Assign(Input,Out):Audit(Registry,Input,Out);});FString Error;Registry.RegisterTool(Tool,Error);
 }
}
}
