#include "VFXForgeNiagaraSimulationAudit.h"
#include "VFXForgeNiagaraMotionMetrics.h"
#include "VFXForgeNiagaraStackAudit.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "NiagaraComponent.h"
#include "NiagaraDataSet.h"
#include "NiagaraDataSetAccessor.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraEmitterInstance.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemInstance.h"
#include "NiagaraSystemInstanceController.h"
#include "PreviewScene.h"
#include "RenderingThread.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

bool VFXForgeNiagaraSimulationAudit::CpuMotionTrace(UNiagaraSystem& System,const FGuid& EmitterId,const TSharedPtr<FJsonObject>& Options,TSharedPtr<FJsonObject>& Result)
{
 using namespace VFXForgeNiagaraMotion;
 Result=MakeShared<FJsonObject>();Result->SetBoolField(TEXT("success"),false);Result->SetBoolField(TEXT("saved"),false);
 auto Fail=[&](const TCHAR* Code){Result->SetStringField(TEXT("error_code"),Code);return false;};
 if(!IsInGameThread())return Fail(TEXT("GAME_THREAD_REQUIRED"));
 if(!Options.IsValid())return Fail(TEXT("INVALID_MOTION_TRACE"));
 const double Step=Options->GetNumberField(TEXT("step_seconds"));const int32 Steps=Options->GetIntegerField(TEXT("step_count"));
 if(Steps<1||Steps>240||!FMath::IsFinite(Step)||Step<1.0/240||Step>1.0/30)return Fail(TEXT("INVALID_MOTION_TRACE"));
 if(System.HasOutstandingCompilationRequests()||!System.IsReadyToRun())return Fail(TEXT("COMPILE_NOT_READY"));
 const FNiagaraEmitterHandle* Target=nullptr;
 for(const auto& H:System.GetEmitterHandles())
 {
  const auto* D=H.GetInstance().GetEmitterData();
  if(H.GetIsEnabled()&&(!D||D->SimTarget!=ENiagaraSimTarget::CPUSim))return Fail(TEXT("CPU_AUDIT_REQUIRES_CPU_ONLY_SYSTEM"));
  if(H.GetId()==EmitterId)Target=&H;
 }
 if(!Target||!Target->GetIsEnabled())return Fail(TEXT("EMITTER_IDENTITY_UNAVAILABLE"));
 const auto* Data=Target->GetInstance().GetEmitterData();
 if(!Data->bRequiresPersistentIDs)return Fail(TEXT("MOTION_REQUIRES_AUTHORED_PERSISTENT_IDS"));
 UNiagaraComponent* Source=nullptr;UWorld* World=nullptr;TUniquePtr<FPreviewScene> Preview;
 FString SourcePath,ExpectedWorld;const bool Live=Options->TryGetStringField(TEXT("component_path"),SourcePath);
 if(Live)
 {
  if(!Options->TryGetStringField(TEXT("expected_world_package"),ExpectedWorld))return Fail(TEXT("MOTION_WORLD_REQUIRED"));
  Source=FindObject<UNiagaraComponent>(nullptr,*SourcePath);World=Source?Source->GetWorld():nullptr;
  if(!Source||Source->GetAsset()!=&System||!World||World->GetPackage()->GetName()!=ExpectedWorld||World->WorldType!=EWorldType::Editor
   ||!GEditor||GEditor->GetEditorWorldContext().World()!=World||GEditor->PlayWorld)return Fail(TEXT("MOTION_COMPONENT_WORLD_MISMATCH"));
  if(Source->GetSimCache())return Fail(TEXT("MOTION_SIMCACHE_SOURCE_UNSUPPORTED"));
 }
 else {Preview=MakeUnique<FPreviewScene>();World=Preview->GetWorld();}
 if(!World)return Fail(TEXT("PREVIEW_WORLD_UNAVAILABLE"));
 if(!World->FXSystem)World->CreateFXSystem();
 const bool Dirty=System.GetOutermost()->IsDirty(),WorldDirty=World->GetPackage()->IsDirty();
 const FTransform Transform=Source?Source->GetComponentTransform():FTransform::Identity;
 const bool SourceActive=Source?Source->IsActive():false,SourceTick=Source?Source->IsComponentTickEnabled():false,SourceVisible=Source?Source->IsVisible():false;
 const TArray<uint8> SourceBytes=Source?Source->GetOverrideParameters().GetParameterDataArray():TArray<uint8>();
 const auto SourceController=Source?Source->GetSystemInstanceController():nullptr;
 const double SourceAge=SourceController.IsValid()?SourceController->GetAge():0;
 FString Before;if(!VFXForgeNiagaraStackAudit::CaptureSourceRevision(System,Before))return Fail(TEXT("SOURCE_CHECKPOINT_UNAVAILABLE"));
 TStrongObjectPtr<UNiagaraComponent> Clone(NewObject<UNiagaraComponent>(World,NAME_None,RF_Transient));bool Cleaned=false;
 auto Cleanup=[&](){if(Cleaned)return;Cleaned=true;Clone->DeactivateImmediate();Clone->DestroyInstance();Clone->UnregisterComponent();Clone->DestroyComponent();FlushRenderingCommands();};
 ON_SCOPE_EXIT{Cleanup();};
 Clone->bAutoActivate=false;Clone->SetAsset(&System);Clone->SetForceSolo(true);Clone->SetWorldTransform(Transform);Clone->SetVisibility(false);Clone->SetRenderingEnabled(false);Clone->SetComponentTickEnabled(false);
 Clone->SetRandomSeedOffset(Source?Source->GetRandomSeedOffset():0);
 if(Source)Source->GetOverrideParameters().CopyParametersTo(Clone->GetOverrideParameters(),false,FNiagaraParameterStore::EDataInterfaceCopyMethod::Value);
 Clone->RegisterComponentWithWorld(World);Clone->Activate(true);Clone->SetComponentTickEnabled(false);
 TArray<FMotionFrame> Frames;int64 Rows=0;const double Started=FPlatformTime::Seconds();
 for(int32 Tick=1;Tick<=Steps;++Tick)
 {
  if(FPlatformTime::Seconds()-Started>15)return Fail(TEXT("MOTION_TIMEOUT"));
  Clone->AdvanceSimulation(1,float(Step));auto Controller=Clone->GetSystemInstanceController();
  if(!Controller.IsValid())return Fail(TEXT("SYSTEM_INSTANCE_UNAVAILABLE"));Controller->WaitForConcurrentTickAndFinalize();
  const double Age=Controller->GetAge();if(!FMath::IsFinite(Age)||FMath::Abs(Age-Tick*Step)>FMath::Max(1e-4,Step*.1))return Fail(TEXT("MOTION_NATIVE_AGE_MISMATCH"));
  auto* Instance=Controller->GetSystemInstance_Unsafe();if(!Instance)return Fail(TEXT("SYSTEM_INSTANCE_UNAVAILABLE"));
  FNiagaraEmitterInstance* Emitter=nullptr;for(const auto& E:Instance->GetEmitters())if(E->GetEmitterHandle().GetId()==EmitterId)Emitter=&E.Get();
  if(!Emitter)return Fail(TEXT("EMITTER_INSTANCE_UNAVAILABLE"));
  FMotionFrame Frame;Frame.Time=Age;const int32 Count=Emitter->GetNumParticles();Rows+=Count;
  if(Count>10000||Rows>200000)return Fail(TEXT("MOTION_POPULATION_BUDGET"));
#if ENGINE_MINOR_VERSION < 4
  const auto& Particles=Emitter->GetData();
#else
  const auto& Particles=Emitter->GetParticleData();
#endif
  const auto Id=FNiagaraDataSetAccessor<FNiagaraID>::CreateReader(Particles,TEXT("ID"));
  const auto Position=FNiagaraDataSetAccessor<FNiagaraPosition>::CreateReader(Particles,TEXT("Position"));
  const auto Velocity=FNiagaraDataSetAccessor<FVector3f>::CreateReader(Particles,TEXT("Velocity"));
  const auto ParticleAge=FNiagaraDataSetAccessor<float>::CreateReader(Particles,TEXT("Age"));
  const auto Size=FNiagaraDataSetAccessor<FVector2f>::CreateReader(Particles,TEXT("SpriteSize"));
  if(Count>0&&(!Id.IsValid()||!Position.IsValid()||!Velocity.IsValid()))return Fail(TEXT("MOTION_REQUIRED_ATTRIBUTE_MISSING"));
  const FTransform SimToWorld=Instance->GetLWCSimToWorld(Data->bLocalSpace);
  for(int32 I=0;I<Count;++I){FParticle P;const auto NativeId=Id.Get(I);P.Index=NativeId.Index;P.AcquireTag=NativeId.AcquireTag;P.Position=SimToWorld.TransformPosition(FVector(Position.Get(I)));P.Velocity=SimToWorld.TransformVector(FVector(Velocity.Get(I)));P.HasAge=ParticleAge.IsValid();if(P.HasAge)P.Age=ParticleAge.Get(I);P.HasSpriteSize=Size.IsValid();if(P.HasSpriteSize)P.SpriteSize=FVector2D(Size.Get(I));Frame.Particles.Add(P);}
  Frames.Add(MoveTemp(Frame));
 }
 TSharedPtr<FJsonObject> Metrics;if(!Reduce(Frames,Metrics)){Result=Metrics;return false;}
 Cleanup();FString After;const bool Preserved=VFXForgeNiagaraStackAudit::CaptureSourceRevision(System,After)&&Before==After&&System.GetOutermost()->IsDirty()==Dirty&&World->GetPackage()->IsDirty()==WorldDirty;
 const bool SourcePreserved=!Source||(Source->GetComponentTransform().Equals(Transform)&&Source->IsActive()==SourceActive&&Source->IsComponentTickEnabled()==SourceTick&&Source->IsVisible()==SourceVisible&&Source->GetOverrideParameters().GetParameterDataArray()==SourceBytes&&Source->GetSystemInstanceController()==SourceController&&(!SourceController.IsValid()||SourceController->GetAge()==SourceAge));
 if(!Preserved||!SourcePreserved||Clone->GetSystemInstanceController().IsValid()||Clone->IsRegistered())return Fail(TEXT("MOTION_PRESERVATION_FAILED"));
 Metrics->SetStringField(TEXT("asset_path"),System.GetPathName());Metrics->SetStringField(TEXT("emitter_handle_id"),EmitterId.ToString());Metrics->SetStringField(TEXT("source_revision"),Before);
 Metrics->SetStringField(TEXT("sampling_context"),Live?TEXT("transient_clone_in_editor_world"):TEXT("private_preview_world"));Metrics->SetStringField(TEXT("world_package"),World->GetPackage()->GetName());Metrics->SetStringField(TEXT("component_path"),SourcePath);
 Metrics->SetStringField(TEXT("component_transform"),Transform.ToHumanReadableString());Metrics->SetNumberField(TEXT("random_seed_offset"),Clone->GetRandomSeedOffset());Metrics->SetBoolField(TEXT("authored_determinism"),Data->bDeterminism);Metrics->SetNumberField(TEXT("authored_random_seed"),Data->RandomSeed);
 Metrics->SetStringField(TEXT("world_fidelity"),TEXT("Synchronous manually stepped clone; world/actor time not advanced. Async traces/external dependencies and gameplay behavior not certified."));
 Metrics->SetStringField(TEXT("sprite_size_scope"),TEXT("Raw SpriteSize attribute axes, not rendered streak length, alignment, material, motion blur or projected pixels"));
 Metrics->SetNumberField(TEXT("step_seconds"),Step);Metrics->SetBoolField(TEXT("source_preserved"),true);Metrics->SetBoolField(TEXT("cleanup_ok"),true);
 const FString Root=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/MotionAudit"));FString Folder;
 for(int32 I=1;I<=99;++I){const FString Candidate=Root/FString::Printf(TEXT("%02d_CpuMotion"),I);if(!IFileManager::Get().DirectoryExists(*Candidate)){Folder=Candidate;break;}}
 if(Folder.IsEmpty()||!IFileManager::Get().MakeDirectory(*Folder,true))return Fail(TEXT("MOTION_OUTPUT_CAPACITY_OR_IO"));
 const FString RawPath=Folder/TEXT("particles.json");auto Raw=MakeShared<FJsonObject>();TArray<TSharedPtr<FJsonValue>> RawFrames;
 for(const auto& F:Frames)
 {
  auto R=MakeShared<FJsonObject>();R->SetNumberField(TEXT("time"),F.Time);TArray<TSharedPtr<FJsonValue>> Points;
  for(const auto& P:F.Particles){auto J=MakeShared<FJsonObject>();J->SetNumberField(TEXT("id_index"),P.Index);J->SetNumberField(TEXT("id_acquire_tag"),P.AcquireTag);auto Vector=[](const FVector& V){auto O=MakeShared<FJsonObject>();O->SetNumberField(TEXT("x"),V.X);O->SetNumberField(TEXT("y"),V.Y);O->SetNumberField(TEXT("z"),V.Z);return O;};J->SetObjectField(TEXT("position_world_cm"),Vector(P.Position));J->SetObjectField(TEXT("velocity_world_cm_s"),Vector(P.Velocity));if(P.HasAge)J->SetNumberField(TEXT("age"),P.Age);if(P.HasSpriteSize){J->SetNumberField(TEXT("size_x"),P.SpriteSize.X);J->SetNumberField(TEXT("size_y"),P.SpriteSize.Y);}Points.Add(MakeShared<FJsonValueObject>(J));}
  R->SetArrayField(TEXT("particles"),Points);RawFrames.Add(MakeShared<FJsonValueObject>(R));
 }
 Raw->SetArrayField(TEXT("frames"),RawFrames);Raw->SetStringField(TEXT("source_revision"),Before);Raw->SetStringField(TEXT("asset_path"),System.GetPathName());Raw->SetStringField(TEXT("emitter_handle_id"),EmitterId.ToString());Raw->SetBoolField(TEXT("all_observed_rows"),true);
 FString RawJson;FJsonSerializer::Serialize(Raw,TJsonWriterFactory<>::Create(&RawJson));
 if(!FFileHelper::SaveStringToFile(RawJson,*RawPath,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))return Fail(TEXT("MOTION_OUTPUT_WRITE_FAILED"));
 Metrics->SetStringField(TEXT("raw_data_path"),RawPath);
 const FString Path=Folder/TEXT("motion.json");FString Json;FJsonSerializer::Serialize(Metrics.ToSharedRef(),TJsonWriterFactory<>::Create(&Json));
 if(!FFileHelper::SaveStringToFile(Json,*Path,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))return Fail(TEXT("MOTION_OUTPUT_WRITE_FAILED"));
 Result=MakeShared<FJsonObject>();Result->SetBoolField(TEXT("success"),true);Result->SetBoolField(TEXT("saved"),false);Result->SetBoolField(TEXT("source_preserved"),true);Result->SetBoolField(TEXT("cleanup_ok"),true);Result->SetBoolField(TEXT("art_accepted"),false);
 Result->SetStringField(TEXT("status"),TEXT("measured_cpu_persistent_id_motion"));Result->SetStringField(TEXT("data_path"),Path);Result->SetStringField(TEXT("source_revision"),Before);
 Result->SetStringField(TEXT("raw_data_path"),RawPath);
 Result->SetNumberField(TEXT("frame_count"),Frames.Num());Result->SetNumberField(TEXT("unique_observed_ids"),Metrics->GetNumberField(TEXT("unique_observed_ids")));Result->SetNumberField(TEXT("matched_transition_count"),Metrics->GetNumberField(TEXT("matched_transition_count")));
 Result->SetStringField(TEXT("sampling_context"),Metrics->GetStringField(TEXT("sampling_context")));Result->SetStringField(TEXT("collision_bounce_friction"),Metrics->GetStringField(TEXT("collision_bounce_friction")));
 TArray<TSharedPtr<FJsonValue>> Summary;const auto& Timeline=Metrics->GetArrayField(TEXT("timeline"));for(int32 I=0;I<Timeline.Num();++I)if(I==0||I==Timeline.Num()/2||I==Timeline.Num()-1)Summary.Add(Timeline[I]);Result->SetArrayField(TEXT("summary_samples"),Summary);
 Result->SetNumberField(TEXT("elapsed_seconds"),FPlatformTime::Seconds()-Started);return true;
}
