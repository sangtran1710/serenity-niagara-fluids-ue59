#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/PlatformTime.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "EdGraph/EdGraphPin.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Components/BoxComponent.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraGraph.h"
#include "NiagaraScriptSource.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraScript.h"
#include "ViewModels/Stack/NiagaraParameterHandle.h"
#include "NiagaraCommon.h"
#include "VFXForgeNiagaraStackAccess.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"
#include "VFXForgeNiagaraSimulationAudit.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonReader.h"
#include "UObject/StrongObjectPtr.h"

namespace
{
template<typename T>void Rapid(UNiagaraScript* Script,const FString& Emitter,UNiagaraNodeFunctionCall* Module,const TCHAR* Input,const FNiagaraTypeDefinition& Type,T Value)
{
 const auto Alias=FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(FName(*(FString(TEXT("Module."))+Input)),FName(*Module->GetFunctionName()));
 auto V=FNiagaraUtilities::ConvertVariableToRapidIterationConstantName(FNiagaraVariable(Type,Alias.GetParameterHandleString()),*Emitter,Script->GetUsage());V.SetValue(Value);Script->RapidIterationParameters.AddParameter(V);Script->RapidIterationParameters.SetParameterData(V.GetData(),V);
}
struct FSurfaceFixture
{
 TStrongObjectPtr<UNiagaraSystem> System;TStrongObjectPtr<UNiagaraComponent> Source;TWeakObjectPtr<UWorld> World;TArray<TWeakObjectPtr<AActor>> Geometry;
 FVector ExpectedNormal=FVector::UpVector,ReferencePoint=FVector::ZeroVector;FString Label,JobId;bool OriginalDirty=false;
 ~FSurfaceFixture(){Cleanup();}
 void Cleanup(){if(Source.IsValid()){Source->DestroyInstance();Source->UnregisterComponent();Source->DestroyComponent();Source.Reset();}if(World.IsValid()){for(auto A:Geometry)if(A.IsValid())World->DestroyActor(A.Get());World->GetPackage()->SetDirtyFlag(OriginalDirty);}Geometry.Empty();System.Reset();}
 bool Setup(FAutomationTestBase* Test,int32 Surface)
 {
  World=GEditor?GEditor->GetEditorWorldContext().World():nullptr;if(!World.IsValid())return false;OriginalDirty=World->GetPackage()->IsDirty();
  const FVector Base(100000,200000,10000);Label=Surface==0?TEXT("Floor"):Surface==1?TEXT("Wall"):Surface==2?TEXT("Slope"):Surface==3?TEXT("Stairs"):TEXT("NoGeometry");
  auto Box=[&](FVector Center,FVector Extent,FRotator Rotation=FRotator::ZeroRotator)
  {
   FActorSpawnParameters Params;Params.ObjectFlags=RF_Transient;auto* A=World->SpawnActor<AActor>(AActor::StaticClass(),Base+Center,Rotation,Params);if(!A)return false;Geometry.Add(A);auto* B=NewObject<UBoxComponent>(A,NAME_None,RF_Transient);A->SetRootComponent(B);B->InitBoxExtent(Extent);B->SetWorldLocationAndRotation(Base+Center,Rotation);B->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);B->SetCollisionObjectType(ECC_WorldStatic);B->SetCollisionResponseToAllChannels(ECR_Block);B->RegisterComponentWithWorld(World.Get());return true;
  };
  FVector Location=Base+FVector(0,0,100),Velocity(150,0,-400);
  if(Surface==0){if(!Box(FVector(0,0,-20),FVector(1000,1000,20)))return false;}
  if(Surface==1){ExpectedNormal=FVector(-1,0,0);Location=Base+FVector(-100,0,100);Velocity=FVector(400,150,0);if(!Box(FVector(20,0,100),FVector(20,1000,1000)))return false;}
  if(Surface==2){const FRotator R(25,0,0);ExpectedNormal=R.RotateVector(FVector::UpVector);Location=Base+ExpectedNormal*100;Velocity=-ExpectedNormal*400+R.RotateVector(FVector(150,0,0));if(!Box(-ExpectedNormal*20,FVector(1000,1000,20),R))return false;}
  if(Surface==3){for(int32 I=0;I<3;++I)if(!Box(FVector(I*100,0,I*20-20),FVector(50,1000,20)))return false;Location=Base+FVector(160,0,140);Velocity=FVector(150,0,-400);}
  FHitResult Reference;const bool ReferenceHit=World->LineTraceSingleByChannel(Reference,Location,Location+Velocity.GetSafeNormal()*500,ECC_WorldStatic);
  if(!Test->TestEqual(Label+TEXT(" independent WorldStatic trace fixture"),ReferenceHit,Surface!=4))return false;
  if(ReferenceHit){ReferencePoint=Reference.ImpactPoint;if(Surface!=3&&!Test->TestTrue(Label+TEXT(" geometry normal"),FVector::DotProduct(Reference.ImpactNormal,ExpectedNormal)>.99))return false;}
  const FString Folder=TEXT("/Game/VFXForge/Tests/ContactScratch_")+FGuid::NewGuid().ToString(EGuidFormats::Digits);
  System.Reset(NewObject<UNiagaraSystem>(CreatePackage(*(Folder/TEXT("NS_ContactProbe"))),TEXT("NS_ContactProbe"),RF_Public|RF_Standalone));UNiagaraSystemFactoryNew::InitializeSystem(System.Get(),true);
  auto* Parent=NewObject<UNiagaraEmitter>(GetTransientPackage());UNiagaraEmitterFactoryNew::InitializeEmitter(Parent,true);auto* D=Parent->GetLatestEmitterData();D->bRequiresPersistentIDs=true;D->bDeterminism=true;
  auto* Graph=VFXForgeNiagaraStackAccess::GetGraphForSource(D->GraphSource);auto* Update=Graph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleUpdateScript,FGuid());auto* Spawn=Graph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleSpawnScript,FGuid());auto* EUpdate=Graph->FindEquivalentOutputNode(ENiagaraScriptUsage::EmitterUpdateScript,FGuid());
  for(auto* M:VFXForgeNiagaraStackAccess::ReadOrderedModuleNodes(*Spawn))if(M->FunctionScript&&M->FunctionScript->GetPathName()==TEXT("/Niagara/Modules/Spawn/Velocity/AddVelocity.AddVelocity"))Rapid(D->SpawnScriptProps.Script,Parent->GetUniqueEmitterName(),M,TEXT("Velocity"),FNiagaraTypeDefinition::GetVec3Def(),FVector3f(Velocity));
  for(auto* M:VFXForgeNiagaraStackAccess::ReadOrderedModuleNodes(*EUpdate))if(M->FunctionScript&&M->FunctionScript->GetPathName()==TEXT("/Niagara/Modules/Emitter/SpawnRate.SpawnRate"))Rapid(D->EmitterUpdateScriptProps.Script,Parent->GetUniqueEmitterName(),M,TEXT("SpawnRate"),FNiagaraTypeDefinition::GetFloatDef(),20.0f);
  auto* Collision=LoadObject<UNiagaraScript>(nullptr,TEXT("/Niagara/Modules/Collision/Collision.Collision"));auto* Generate=LoadObject<UNiagaraScript>(nullptr,TEXT("/Niagara/Modules/Events/GenerateCollisionEvent.GenerateCollisionEvent"));if(!Collision||!Generate)return false;
  auto* C=FNiagaraStackGraphUtilities::AddScriptModuleToStack(Collision,*Update,2,FString());FNiagaraStackGraphUtilities::AddScriptModuleToStack(Generate,*Update,INDEX_NONE,FString());if(!C)return false;
  UEdGraphPin* CpuMode=nullptr;for(auto* Pin:C->Pins)if(Pin&&Pin->Direction==EGPD_Input&&Pin->PinName==TEXT("CPU Collision Type"))CpuMode=Pin;
  if(!CpuMode)return false;
  Test->AddInfo(Label+TEXT(" native CPU collision switch default: ")+CpuMode->DefaultValue);
  Rapid(D->UpdateScriptProps.Script,Parent->GetUniqueEmitterName(),C,TEXT("Restitution"),FNiagaraTypeDefinition::GetFloatDef(),.5f);Rapid(D->UpdateScriptProps.Script,Parent->GetUniqueEmitterName(),C,TEXT("Friction"),FNiagaraTypeDefinition::GetFloatDef(),.2f);Rapid(D->UpdateScriptProps.Script,Parent->GetUniqueEmitterName(),C,TEXT("Max Number Of Collisions"),FNiagaraTypeDefinition::GetIntDef(),6);
  Rapid(D->UpdateScriptProps.Script,Parent->GetUniqueEmitterName(),C,TEXT("Friction During a Bounce"),FNiagaraTypeDefinition::GetFloatDef(),.2f);
  auto* Gravity=LoadObject<UNiagaraScript>(nullptr,TEXT("/Niagara/Modules/Update/Forces/GravityForce.GravityForce"));if(!Gravity)return false;FNiagaraStackGraphUtilities::AddScriptModuleToStack(Gravity,*Update,0,FString());
  D->GraphSource->MarkNotSynchronized(TEXT("Native contact fixture"));const FGuid Id=FNiagaraEditorUtilities::AddEmitterToSystem(*System,*Parent,Parent->GetExposedVersion().VersionGuid,true);System->RequestCompile(true);System->WaitForCompilationComplete(false,false);
  if(!Test->TestTrue(Label+TEXT(" fixture compile ready"),System->IsReadyToRun()))return false;
  Source.Reset(NewObject<UNiagaraComponent>(World.Get(),NAME_None,RF_Transient));Source->bAutoActivate=false;Source->SetAsset(System.Get());Source->SetWorldLocation(Location);Source->SetVisibility(false);Source->SetRenderingEnabled(false);Source->RegisterComponentWithWorld(World.Get());Source->SetComponentTickEnabled(false);
  auto Request=MakeShared<FJsonObject>();Request->SetStringField(TEXT("asset_path"),System->GetPathName());Request->SetStringField(TEXT("emitter_name"),System->GetEmitterHandles()[0].GetName().ToString());Request->SetStringField(TEXT("expected_emitter_handle_id"),Id.ToString());auto Options=MakeShared<FJsonObject>();Options->SetNumberField(TEXT("step_count"),180);Options->SetNumberField(TEXT("step_seconds"),1.0/120);Options->SetBoolField(TEXT("native_collision_events"),true);Options->SetStringField(TEXT("component_path"),Source->GetPathName());Options->SetStringField(TEXT("expected_world_package"),World->GetPackage()->GetName());Request->SetObjectField(TEXT("motion_trace"),Options);
  TSharedPtr<FJsonObject> Receipt;if(!VFXForgeNiagaraSimulationAudit::Begin(Request,Receipt)){Test->AddError(Label+TEXT(" queue: ")+Receipt->GetStringField(TEXT("error_code")));return false;}JobId=Receipt->GetStringField(TEXT("job_id"));return true;
 }
};
class FContactSurfaceWait:public IAutomationLatentCommand
{
 FAutomationTestBase* Test;TUniquePtr<FSurfaceFixture> Fixture;int32 Surface=0;double Started=FPlatformTime::Seconds();TArray<TSharedPtr<FJsonValue>> Results;
public:
 explicit FContactSurfaceWait(FAutomationTestBase* T):Test(T){}
 bool Update()override
 {
  if(FPlatformTime::Seconds()-Started>110){Test->AddError(TEXT("Contact surface fixture timeout"));VFXForgeNiagaraSimulationAudit::ShutdownJobs();Fixture.Reset();return true;}
  if(!Fixture){Fixture=MakeUnique<FSurfaceFixture>();if(!Fixture->Setup(Test,Surface)){VFXForgeNiagaraSimulationAudit::ShutdownJobs();Fixture.Reset();return true;}return false;}
  auto Query=MakeShared<FJsonObject>();Query->SetStringField(TEXT("job_id"),Fixture->JobId);TSharedPtr<FJsonObject> Receipt;if(!VFXForgeNiagaraSimulationAudit::Poll(Query,Receipt)){Test->AddError(TEXT("Missing contact job"));Fixture.Reset();return true;}
  const FString State=Receipt->GetStringField(TEXT("state"));if(State==TEXT("queued")||State==TEXT("running")){Fixture->World->Tick(LEVELTICK_All,1.0f/120);return false;}
  const auto Result=Receipt->GetObjectField(TEXT("result"));if(!Test->TestEqual(Fixture->Label+TEXT(" async measurement finished"),State,FString(TEXT("finished")))){FString Failure;FJsonSerializer::Serialize(Result,TJsonWriterFactory<>::Create(&Failure));Test->AddError(Failure);Fixture.Reset();return true;}
  const int32 Count=Result->GetIntegerField(TEXT("distinct_contact_events"));Test->TestTrue(Fixture->Label+TEXT(" contact vs no-geometry control"),Surface==4?Count==0:Count>0);
  FString Json;TSharedPtr<FJsonObject> Data;if(!FFileHelper::LoadFileToString(Json,*Result->GetStringField(TEXT("data_path")))||!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json),Data)){Test->AddError(TEXT("Contact data unreadable"));Fixture.Reset();return true;}
  int32 Reversals=0;for(const auto& V:Data->GetArrayField(TEXT("contacts"))){const auto C=V->AsObject();const auto N=C->GetObjectField(TEXT("normal_world"));FVector Normal(N->GetNumberField(TEXT("x")),N->GetNumberField(TEXT("y")),N->GetNumberField(TEXT("z")));Test->TestTrue(Fixture->Label+TEXT(" contact normal follows actual geometry"),Surface==3?FMath::Max(FVector::DotProduct(Normal,FVector::UpVector),FMath::Abs(Normal.X))>.9:FVector::DotProduct(Normal,Fixture->ExpectedNormal)>.9);double Ratio=0;if(C->TryGetNumberField(TEXT("sampled_normal_velocity_ratio"),Ratio)&&Ratio>.1&&Ratio<.8)++Reversals;}
  if(Surface!=4)Test->TestTrue(Fixture->Label+TEXT(" same-ID before/after normal reversal measured"),Reversals>0);
  auto Row=MakeShared<FJsonObject>();Row->SetStringField(TEXT("surface"),Fixture->Label);Row->SetObjectField(TEXT("receipt"),Result);Results.Add(MakeShared<FJsonValueObject>(Row));
  Test->TestFalse(Fixture->Label+TEXT(" original source unticked"),Fixture->Source->IsComponentTickEnabled());Test->TestFalse(Fixture->Label+TEXT(" original source inactive"),Fixture->Source->IsActive());Fixture.Reset();++Surface;
  if(Surface<5)return false;
  auto Report=MakeShared<FJsonObject>();Report->SetArrayField(TEXT("surfaces"),Results);FString Out;FJsonSerializer::Serialize(Report,TJsonWriterFactory<>::Create(&Out));FFileHelper::SaveStringToFile(Out,*(FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/03_ContactAudit/05_SurfaceReceipts.json")));return true;
 }
};
class FContactCancelWait:public IAutomationLatentCommand
{
 FAutomationTestBase* Test;TUniquePtr<FSurfaceFixture> Fixture;double Started=FPlatformTime::Seconds();
public:
 explicit FContactCancelWait(FAutomationTestBase* T):Test(T){}
 bool Update()override
 {
  if(!Fixture){Fixture=MakeUnique<FSurfaceFixture>();if(!Fixture->Setup(Test,4)){Fixture.Reset();return true;}return false;}
  auto Query=MakeShared<FJsonObject>();Query->SetStringField(TEXT("job_id"),Fixture->JobId);TSharedPtr<FJsonObject> R;VFXForgeNiagaraSimulationAudit::Poll(Query,R);const FString State=R->GetStringField(TEXT("state"));
  if(State==TEXT("queued")&&FPlatformTime::Seconds()-Started<10)return false;
  Test->TestEqual(TEXT("Cancel fixture reached running state"),State,FString(TEXT("running")));
  TSharedPtr<FJsonObject> Busy;Test->TestFalse(TEXT("Second audit refuses while contact clone is owned"),VFXForgeNiagaraSimulationAudit::Begin(MakeShared<FJsonObject>(),Busy));Test->TestEqual(TEXT("Busy reason explicit"),Busy->GetStringField(TEXT("error_code")),FString(TEXT("AUDIT_JOB_BUSY")));
  VFXForgeNiagaraSimulationAudit::ShutdownJobs();VFXForgeNiagaraSimulationAudit::Poll(Query,R);Test->TestEqual(TEXT("Running cancellation retained"),R->GetStringField(TEXT("state")),FString(TEXT("failed")));Test->TestEqual(TEXT("Cancellation has no fake measurement"),R->GetObjectField(TEXT("result"))->GetStringField(TEXT("error_code")),FString(TEXT("AUDIT_CANCELLED")));
  Test->TestFalse(TEXT("Source remains unticked after cancellation"),Fixture->Source->IsComponentTickEnabled());Test->TestFalse(TEXT("Source remains inactive after cancellation"),Fixture->Source->IsActive());Fixture.Reset();return true;
 }
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactSurfacesTest,"VFXForge.Niagara.Contact.SceneSurfaces",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FContactSurfacesTest::RunTest(const FString&){ADD_LATENT_AUTOMATION_COMMAND(FContactSurfaceWait(this));return true;}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactCancelTest,"VFXForge.Niagara.Contact.RunningCancellation",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FContactCancelTest::RunTest(const FString&){ADD_LATENT_AUTOMATION_COMMAND(FContactCancelWait(this));return true;}
#endif
