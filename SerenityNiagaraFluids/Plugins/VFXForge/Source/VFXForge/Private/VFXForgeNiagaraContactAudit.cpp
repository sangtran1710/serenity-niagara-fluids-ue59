#include "VFXForgeNiagaraSimulationAudit.h"
#include "VFXForgeNiagaraContactMetrics.h"
#include "VFXForgeNiagaraStackAccess.h"
#include "VFXForgeNiagaraStackAudit.h"
#include "VFXForgeNiagaraInspection.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "NiagaraComponent.h"
#include "NiagaraDataSet.h"
#include "NiagaraDataSetAccessor.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraEmitterInstance.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemInstance.h"
#include "NiagaraSystemInstanceController.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraScript.h"
#include "PreviewScene.h"
#include "RenderingThread.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace
{
struct FContactJob
{
 TStrongObjectPtr<UNiagaraSystem> System;
 TStrongObjectPtr<UNiagaraComponent> Clone;
 TWeakObjectPtr<UNiagaraComponent> Source;
 TWeakObjectPtr<UWorld> World;
 TUniquePtr<FPreviewScene> Preview;
 FGuid EmitterId;FName EmitterIdName;FTransform Transform;
 FName PositionField,NormalField,IncomingField,OutgoingField,IdField,CountField;
 bool PositionType=false,Local=false,Dirty=false,WorldDirty=false,SourceActive=false,SourceTick=false,SourceVisible=false,HasSource=false;
 int32 SeedOffset=0,Steps=0,Advanced=0;double Step=0,Started=0;
 FString Revision,SourcePath,WorldPath,EmitterName;TArray<uint8> ParameterBytes;
 FDelegateHandle WorldTickHook;TSharedPtr<FJsonObject> FinishedResult;
 TArray<VFXForgeNiagaraMotion::FMotionFrame> Frames;TArray<VFXForgeNiagaraContact::FContact> Events;int64 Rows=0;
 ~FContactJob(){if(WorldTickHook.IsValid())FWorldDelegates::OnWorldPostActorTick.Remove(WorldTickHook);if(Clone.IsValid()){Clone->DeactivateImmediate();Clone->DestroyInstance();Clone->UnregisterComponent();Clone->DestroyComponent();FlushRenderingCommands();}}
};
TUniquePtr<FContactJob> ContactJob;
bool AdvanceContactStep(TSharedPtr<FJsonObject>& Result);
bool ContactError(TSharedPtr<FJsonObject>& R,const TCHAR* Code){R=MakeShared<FJsonObject>();R->SetBoolField(TEXT("success"),false);R->SetBoolField(TEXT("saved"),false);R->SetStringField(TEXT("error_code"),Code);return false;}
bool SourceUnchanged(const FContactJob& J)
{
 if(!J.World.IsValid()||J.World->GetPackage()->GetName()!=J.WorldPath||J.World->GetPackage()->IsDirty()!=J.WorldDirty||J.System->GetOutermost()->IsDirty()!=J.Dirty)return false;
 if(!J.HasSource)return true;auto* S=J.Source.Get();
 return S&&S->GetAsset()==J.System.Get()&&S->GetWorld()==J.World.Get()&&S->GetComponentTransform().Equals(J.Transform)&&S->IsActive()==J.SourceActive&&S->IsComponentTickEnabled()==J.SourceTick&&S->IsVisible()==J.SourceVisible&&S->GetRandomSeedOffset()==J.SeedOffset&&S->GetOverrideParameters().GetParameterDataArray()==J.ParameterBytes;
}
bool WriteResult(FContactJob& J,TSharedPtr<FJsonObject>& R)
{
 TSharedPtr<FJsonObject> Data;if(!VFXForgeNiagaraContact::Reduce(J.Frames,J.Events,Data)){R=Data;return false;}
 FString After;if(!SourceUnchanged(J)||!VFXForgeNiagaraStackAudit::CaptureSourceRevision(*J.System,After)||After!=J.Revision)return ContactError(R,TEXT("CONTACT_SOURCE_CHANGED"));
 J.Clone->DeactivateImmediate();J.Clone->DestroyInstance();J.Clone->UnregisterComponent();J.Clone->DestroyComponent();FlushRenderingCommands();
 if(J.Clone->GetSystemInstanceController().IsValid()||J.Clone->IsRegistered())return ContactError(R,TEXT("CONTACT_CLEANUP_FAILED"));
 Data->SetStringField(TEXT("asset_path"),J.System->GetPathName());Data->SetStringField(TEXT("source_revision"),J.Revision);Data->SetStringField(TEXT("emitter_handle_id"),J.EmitterId.ToString());Data->SetStringField(TEXT("world_package"),J.WorldPath);Data->SetStringField(TEXT("component_path"),J.SourcePath);Data->SetStringField(TEXT("sampling_context"),J.HasSource?TEXT("editor_world_clone_world_post_actor_tick"):TEXT("owned_preview_world_post_actor_tick"));
 auto Fields=MakeShared<FJsonObject>();Fields->SetStringField(TEXT("position"),J.PositionField.ToString());Fields->SetStringField(TEXT("normal"),J.NormalField.ToString());Fields->SetStringField(TEXT("incoming"),J.IncomingField.ToString());Fields->SetStringField(TEXT("outgoing"),J.OutgoingField.ToString());Fields->SetStringField(TEXT("particle_id"),J.IdField.ToString());Fields->SetStringField(TEXT("collision_ordinal"),J.CountField.ToString());Data->SetObjectField(TEXT("native_payload_fields"),Fields);
 Data->SetStringField(TEXT("event_semantics"),TEXT("UE5.8 standard GenerateCollisionEvent payload; enabled Collision then SolveForcesAndVelocity then GenerateCollisionEvent verified. Unsupported/custom payloads refuse."));
 Data->SetField(TEXT("configured_restitution"),MakeShared<FJsonValueNull>());Data->SetField(TEXT("configured_friction"),MakeShared<FJsonValueNull>());Data->SetStringField(TEXT("configured_coefficient_scope"),TEXT("Not inferred from velocity ratios. Inspect active collision module inputs separately at matching source revision."));
 FVFXForgeNiagaraInspection::FModuleInputQuery Query;Query.AssetPath=J.System->GetPathName();Query.EmitterName=J.EmitterName;Query.StageLabel=TEXT("ParticleUpdate");Query.ModuleName=TEXT("Collision");Query.MaxInputsPerModule=200;
 TSharedPtr<FJsonObject> Inputs;TArray<TSharedPtr<FJsonValue>> Config;
 if(FVFXForgeNiagaraInspection::ReadModuleInputs(Query,Inputs))
 {
  for(const auto& E:Inputs->GetArrayField(TEXT("emitters")))for(const auto& S:E->AsObject()->GetArrayField(TEXT("stages")))for(const auto& M:S->AsObject()->GetArrayField(TEXT("modules")))for(const auto& I:M->AsObject()->GetArrayField(TEXT("inputs")))
  {const FString Name=I->AsObject()->GetStringField(TEXT("name"));if(Name==TEXT("Module.Restitution")||Name==TEXT("Module.Friction")||Name==TEXT("Module.Friction During a Bounce")||Name==TEXT("Module.Enable Rest State")||Name==TEXT("Module.Max Number Of Collisions")||Name==TEXT("CPU Collision Type")||Name==TEXT("Simple Friction"))Config.Add(I);}
 }
 Data->SetArrayField(TEXT("authored_collision_input_sources"),Config);Data->SetStringField(TEXT("authored_input_scope"),TEXT("Separate asset-stored sources, not measured coefficients or resolved live User Parameter values. Hidden/activity-null inputs are not certified active."));
 if(!SourceUnchanged(J)||!VFXForgeNiagaraStackAudit::CaptureSourceRevision(*J.System,After)||After!=J.Revision)return ContactError(R,TEXT("CONTACT_FINAL_SOURCE_CHANGED"));
 Data->SetNumberField(TEXT("step_seconds"),J.Step);Data->SetNumberField(TEXT("world_actor_tick_steps"),J.Advanced);Data->SetBoolField(TEXT("source_preserved"),true);Data->SetBoolField(TEXT("cleanup_ok"),true);
 Data->SetStringField(TEXT("world_fidelity"),TEXT("One manual clone step per world post-actor tick permits native async query processing; owner/world time not rewound. Dynamic scene repeatability and gameplay physics not certified."));
 const FString Root=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/ContactAudit"));FString Folder;
 for(int32 I=1;I<=99;++I){const FString Candidate=Root/FString::Printf(TEXT("%02d_CpuContact"),I);if(!IFileManager::Get().DirectoryExists(*Candidate)){Folder=Candidate;break;}}
 if(Folder.IsEmpty()||!IFileManager::Get().MakeDirectory(*Folder,true))return ContactError(R,TEXT("CONTACT_OUTPUT_CAPACITY_OR_IO"));
 const FString Path=Folder/TEXT("contacts.json");FString Json;FJsonSerializer::Serialize(Data.ToSharedRef(),TJsonWriterFactory<>::Create(&Json));
 if(!FFileHelper::SaveStringToFile(Json,*Path,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))return ContactError(R,TEXT("CONTACT_OUTPUT_IO"));
 R=MakeShared<FJsonObject>();R->SetBoolField(TEXT("success"),true);R->SetBoolField(TEXT("saved"),false);R->SetBoolField(TEXT("source_preserved"),true);R->SetBoolField(TEXT("cleanup_ok"),true);R->SetBoolField(TEXT("art_accepted"),false);R->SetStringField(TEXT("status"),J.Events.IsEmpty()?TEXT("measured_no_native_contacts"):TEXT("measured_native_cpu_contacts"));R->SetStringField(TEXT("data_path"),Path);R->SetStringField(TEXT("source_revision"),J.Revision);R->SetNumberField(TEXT("observed_frame_count"),J.Frames.Num());R->SetNumberField(TEXT("distinct_contact_events"),Data->GetNumberField(TEXT("distinct_contact_events")));R->SetNumberField(TEXT("contacts_matched_live_id"),Data->GetNumberField(TEXT("contacts_matched_live_id")));R->SetStringField(TEXT("collision_bounce_friction"),Data->GetStringField(TEXT("collision_bounce_friction")));
 const auto& Contacts=Data->GetArrayField(TEXT("contacts"));TArray<TSharedPtr<FJsonValue>> Summary;
 for(int32 I=0;I<FMath::Min(3,Contacts.Num());++I){auto Example=MakeShared<FJsonObject>();Example->Values=Contacts[I]->AsObject()->Values;const auto& Follow=Example->GetArrayField(TEXT("post_contact_samples"));TArray<TSharedPtr<FJsonValue>> Samples;for(int32 N=0;N<Follow.Num();++N)if(N==0||N==Follow.Num()/2||N==Follow.Num()-1)Samples.Add(Follow[N]);Example->SetArrayField(TEXT("post_contact_samples"),Samples);Example->SetBoolField(TEXT("transport_followup_sampled"),true);Summary.Add(MakeShared<FJsonValueObject>(Example));}
 R->SetArrayField(TEXT("contact_examples"),Summary);R->SetNumberField(TEXT("elapsed_wall_seconds"),FPlatformTime::Seconds()-J.Started);return true;
}
}

bool VFXForgeNiagaraSimulationAudit::StartContactTrace(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& Result)
{
 CancelContactTrace();auto J=MakeUnique<FContactJob>();
 J->System.Reset(LoadObject<UNiagaraSystem>(nullptr,*Input->GetStringField(TEXT("asset_path"))));if(!J->System.IsValid()||J->System->HasOutstandingCompilationRequests()||!J->System->IsReadyToRun())return ContactError(Result,TEXT("COMPILE_NOT_READY"));
 FGuid::Parse(Input->GetStringField(TEXT("expected_emitter_handle_id")),J->EmitterId);J->EmitterName=Input->GetStringField(TEXT("emitter_name"));
 const FNiagaraEmitterHandle* Target=nullptr;for(const auto& H:J->System->GetEmitterHandles()){const auto* D=H.GetInstance().GetEmitterData();if(H.GetIsEnabled()&&(!D||D->SimTarget!=ENiagaraSimTarget::CPUSim))return ContactError(Result,TEXT("CPU_AUDIT_REQUIRES_CPU_ONLY_SYSTEM"));if(H.GetId()==J->EmitterId)Target=&H;}
 if(!Target||!Target->GetIsEnabled())return ContactError(Result,TEXT("EMITTER_IDENTITY_UNAVAILABLE"));const auto* D=Target->GetInstance().GetEmitterData();if(!D->bRequiresPersistentIDs)return ContactError(Result,TEXT("MOTION_REQUIRES_AUTHORED_PERSISTENT_IDS"));J->Local=D->bLocalSpace;J->EmitterIdName=Target->GetIdName();
 auto* Graph=VFXForgeNiagaraStackAccess::GetGraphForSource(D->GraphSource);auto* Output=Graph?Graph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleUpdateScript,FGuid()):nullptr;
 int32 Collision=-1,Solve=-1,Generate=-1,Position=0,NativeCount=0;
 if(Output)for(const auto* M:VFXForgeNiagaraStackAccess::ReadOrderedModuleNodes(*Output)){if(M->IsNodeEnabled()&&M->FunctionScript){const FString P=M->FunctionScript->GetPathName();if(P==TEXT("/Niagara/Modules/Collision/Collision.Collision")){Collision=Position;++NativeCount;}if(P==TEXT("/Niagara/Modules/Solvers/SolveForcesAndVelocity.SolveForcesAndVelocity")){Solve=Position;++NativeCount;}if(P==TEXT("/Niagara/Modules/Events/GenerateCollisionEvent.GenerateCollisionEvent")){Generate=Position;++NativeCount;}}++Position;}
 if(NativeCount!=3||Collision<0||Solve<=Collision||Generate<=Solve)return ContactError(Result,TEXT("CONTACT_NATIVE_MODULE_ORDER_UNSUPPORTED"));
 const auto* Generator=D->UpdateScriptProps.EventGenerators.FindByPredicate([](const FNiagaraEventGeneratorProperties& G){return G.ID==TEXT("CollisionEvent");});if(!Generator)return ContactError(Result,TEXT("CONTACT_NATIVE_EVENT_UNAVAILABLE"));
 auto Field=[&](const TCHAR* Prefix,FName& Out,const FNiagaraTypeDefinition& Type,bool AllowPosition=false){int32 Count=0;for(const auto& V:Generator->DataSetCompiledData.Variables)if(V.GetName().ToString().StartsWith(Prefix)&&(V.GetType()==Type||(AllowPosition&&V.GetType()==FNiagaraTypeDefinition::GetPositionDef()))){Out=V.GetName();if(AllowPosition)J->PositionType=V.GetType()==FNiagaraTypeDefinition::GetPositionDef();++Count;}return Count==1;};
 if(!Field(TEXT("Vector1Position_"),J->PositionField,FNiagaraTypeDefinition::GetVec3Def(),true)||!Field(TEXT("Vector2Velocity_"),J->OutgoingField,FNiagaraTypeDefinition::GetVec3Def())||!Field(TEXT("Vector3CollisionNormal_"),J->NormalField,FNiagaraTypeDefinition::GetVec3Def())||!Field(TEXT("Vector4IncomingVelocity_"),J->IncomingField,FNiagaraTypeDefinition::GetVec3Def())||!Field(TEXT("NiagaraIDParticleID_"),J->IdField,FNiagaraTypeDefinition::GetIDDef())||!Field(TEXT("IntegerNumberofCollisions_"),J->CountField,FNiagaraTypeDefinition::GetIntDef()))return ContactError(Result,TEXT("CONTACT_PAYLOAD_SCHEMA_UNSUPPORTED"));
 const auto Options=Input->GetObjectField(TEXT("motion_trace"));J->Step=Options->GetNumberField(TEXT("step_seconds"));J->Steps=Options->GetIntegerField(TEXT("step_count"));J->HasSource=Options->TryGetStringField(TEXT("component_path"),J->SourcePath);
 if(J->HasSource)
 {
  auto* S=FindObject<UNiagaraComponent>(nullptr,*J->SourcePath);auto* W=S?S->GetWorld():nullptr;
  if(!S||S->GetAsset()!=J->System.Get()||!W||W->WorldType!=EWorldType::Editor||W->GetPackage()->GetName()!=Options->GetStringField(TEXT("expected_world_package"))||!GEditor||GEditor->PlayWorld||GEditor->GetEditorWorldContext().World()!=W||S->GetSimCache())return ContactError(Result,TEXT("MOTION_COMPONENT_WORLD_MISMATCH"));
  J->Source=S;J->World=W;J->Transform=S->GetComponentTransform();J->SourceActive=S->IsActive();J->SourceTick=S->IsComponentTickEnabled();J->SourceVisible=S->IsVisible();J->ParameterBytes=S->GetOverrideParameters().GetParameterDataArray();J->SeedOffset=S->GetRandomSeedOffset();
 }
 else {J->Preview=MakeUnique<FPreviewScene>();J->World=J->Preview->GetWorld();J->Transform=FTransform::Identity;}
 if(!J->World.IsValid())return ContactError(Result,TEXT("PREVIEW_WORLD_UNAVAILABLE"));if(J->Local&&!J->Transform.GetScale3D().Equals(FVector::OneVector))return ContactError(Result,TEXT("CONTACT_LOCAL_SCALE_UNSUPPORTED"));
 J->WorldPath=J->World->GetPackage()->GetName();J->Dirty=J->System->GetOutermost()->IsDirty();J->WorldDirty=J->World->GetPackage()->IsDirty();if(!VFXForgeNiagaraStackAudit::CaptureSourceRevision(*J->System,J->Revision))return ContactError(Result,TEXT("SOURCE_CHECKPOINT_UNAVAILABLE"));
 if(!J->World->FXSystem)J->World->CreateFXSystem();J->Clone.Reset(NewObject<UNiagaraComponent>(J->World.Get(),NAME_None,RF_Transient));auto* C=J->Clone.Get();C->bAutoActivate=false;C->SetAsset(J->System.Get());C->SetForceSolo(true);C->SetWorldTransform(J->Transform);C->SetRandomSeedOffset(J->SeedOffset);C->SetVisibility(false);C->SetRenderingEnabled(false);
 if(J->Source.IsValid())J->Source->GetOverrideParameters().CopyParametersTo(C->GetOverrideParameters(),false,FNiagaraParameterStore::EDataInterfaceCopyMethod::Value);
 C->RegisterComponentWithWorld(J->World.Get());C->Activate(true);C->SetComponentTickEnabled(false);J->Started=FPlatformTime::Seconds();ContactJob=MoveTemp(J);
 ContactJob->WorldTickHook=FWorldDelegates::OnWorldPostActorTick.AddLambda([](UWorld* W,ELevelTick,float){if(ContactJob&&W==ContactJob->World.Get()&&!ContactJob->FinishedResult.IsValid()){TSharedPtr<FJsonObject> Out;if(!AdvanceContactStep(Out))ContactJob->FinishedResult=Out;}});
 Result.Reset();return true;
}

namespace
{
bool AdvanceContactStep(TSharedPtr<FJsonObject>& Result)
{
 if(!ContactJob)return ContactError(Result,TEXT("CONTACT_JOB_UNAVAILABLE"));auto& J=*ContactJob;
 if(!SourceUnchanged(J))return ContactError(Result,TEXT("CONTACT_SOURCE_CONTEXT_CHANGED"));
 if(FPlatformTime::Seconds()-J.Started>25)return ContactError(Result,TEXT("CONTACT_TIMEOUT"));
 J.Clone->AdvanceSimulation(1,float(J.Step));++J.Advanced;auto Controller=J.Clone->GetSystemInstanceController();if(!Controller.IsValid())return ContactError(Result,TEXT("SYSTEM_INSTANCE_UNAVAILABLE"));Controller->WaitForConcurrentTickAndFinalize();
 const double Age=Controller->GetAge();if(!FMath::IsFinite(Age)||FMath::Abs(Age-J.Advanced*J.Step)>FMath::Max(1e-4,J.Step*.1))return ContactError(Result,TEXT("MOTION_NATIVE_AGE_MISMATCH"));
 auto* Instance=Controller->GetSystemInstance_Unsafe();if(!Instance)return ContactError(Result,TEXT("SYSTEM_INSTANCE_UNAVAILABLE"));FNiagaraEmitterInstance* Target=nullptr;for(const auto& E:Instance->GetEmitters())if(E->GetEmitterHandle().GetId()==J.EmitterId)Target=&E.Get();if(!Target)return ContactError(Result,TEXT("EMITTER_INSTANCE_UNAVAILABLE"));
 const int32 Count=Target->GetNumParticles();J.Rows+=Count;if(Count>10000||J.Rows>200000)return ContactError(Result,TEXT("MOTION_POPULATION_BUDGET"));
 const auto& Particles=Target->GetParticleData();const auto Id=FNiagaraDataSetAccessor<FNiagaraID>::CreateReader(Particles,TEXT("ID"));const auto P=FNiagaraDataSetAccessor<FNiagaraPosition>::CreateReader(Particles,TEXT("Position"));const auto V=FNiagaraDataSetAccessor<FVector3f>::CreateReader(Particles,TEXT("Velocity"));const auto A=FNiagaraDataSetAccessor<float>::CreateReader(Particles,TEXT("Age"));const auto S=FNiagaraDataSetAccessor<FVector2f>::CreateReader(Particles,TEXT("SpriteSize"));
 if(Count>0&&(!Id.IsValid()||!P.IsValid()||!V.IsValid()))return ContactError(Result,TEXT("MOTION_REQUIRED_ATTRIBUTE_MISSING"));
 const FTransform ToWorld=Instance->GetLWCSimToWorld(J.Local);VFXForgeNiagaraMotion::FMotionFrame Frame;Frame.Time=Age;
 for(int32 I=0;I<Count;++I){VFXForgeNiagaraMotion::FParticle Q;const auto K=Id.Get(I);Q.Index=K.Index;Q.AcquireTag=K.AcquireTag;Q.Position=ToWorld.TransformPosition(FVector(P.Get(I)));Q.Velocity=ToWorld.TransformVector(FVector(V.Get(I)));Q.HasAge=A.IsValid();if(Q.HasAge)Q.Age=A.Get(I);Q.HasSpriteSize=S.IsValid();if(Q.HasSpriteSize)Q.SpriteSize=FVector2D(S.Get(I));Frame.Particles.Add(Q);}J.Frames.Add(MoveTemp(Frame));
 auto* Events=Instance->GetEventDataSet(J.EmitterIdName,TEXT("CollisionEvent"));const int32 EventCount=Events&&Events->GetCurrentData()?Events->GetCurrentData()->GetNumInstances():0;
 if(EventCount>512||J.Events.Num()+EventCount>512)return ContactError(Result,TEXT("CONTACT_EVENT_BUDGET"));
 if(EventCount)
 {
  const auto Pos=FNiagaraDataSetAccessor<FNiagaraPosition>::CreateReader(*Events,J.PositionField);const auto PosV=FNiagaraDataSetAccessor<FVector3f>::CreateReader(*Events,J.PositionField);const auto N=FNiagaraDataSetAccessor<FVector3f>::CreateReader(*Events,J.NormalField);const auto In=FNiagaraDataSetAccessor<FVector3f>::CreateReader(*Events,J.IncomingField);const auto Out=FNiagaraDataSetAccessor<FVector3f>::CreateReader(*Events,J.OutgoingField);const auto K=FNiagaraDataSetAccessor<FNiagaraID>::CreateReader(*Events,J.IdField);const auto O=FNiagaraDataSetAccessor<int32>::CreateReader(*Events,J.CountField);
  if((J.PositionType?!Pos.IsValid():!PosV.IsValid())||!N.IsValid()||!In.IsValid()||!Out.IsValid()||!K.IsValid()||!O.IsValid())return ContactError(Result,TEXT("CONTACT_EVENT_ATTRIBUTE_MISSING"));
  for(int32 I=0;I<EventCount;++I){VFXForgeNiagaraContact::FContact E;E.Time=Age;const auto IdValue=K.Get(I);E.Index=IdValue.Index;E.AcquireTag=IdValue.AcquireTag;E.Ordinal=O.Get(I);E.Position=ToWorld.TransformPosition(J.PositionType?FVector(Pos.Get(I)):FVector(PosV.Get(I)));E.Normal=ToWorld.TransformVectorNoScale(FVector(N.Get(I)));E.Incoming=ToWorld.TransformVector(FVector(In.Get(I)));E.Outgoing=ToWorld.TransformVector(FVector(Out.Get(I)));J.Events.Add(E);}
 }
 if(J.Advanced<J.Steps)return true;WriteResult(J,Result);return false;
}
}
bool VFXForgeNiagaraSimulationAudit::TickContactTrace(TSharedPtr<FJsonObject>& Result)
{
 if(!ContactJob)return ContactError(Result,TEXT("CONTACT_JOB_UNAVAILABLE"));
 // Only an owned private world may be pumped. Live editor worlds must provide their own actor ticks.
 if(ContactJob->Preview&&!ContactJob->FinishedResult.IsValid())ContactJob->World->Tick(LEVELTICK_All,float(ContactJob->Step));
 if(ContactJob->FinishedResult.IsValid()){Result=ContactJob->FinishedResult;return false;}
 if(FPlatformTime::Seconds()-ContactJob->Started>25)return ContactError(Result,ContactJob->Advanced==0?TEXT("CONTACT_WORLD_NOT_TICKING"):TEXT("CONTACT_TIMEOUT"));
 return true;
}
void VFXForgeNiagaraSimulationAudit::CancelContactTrace(){ContactJob.Reset();}
