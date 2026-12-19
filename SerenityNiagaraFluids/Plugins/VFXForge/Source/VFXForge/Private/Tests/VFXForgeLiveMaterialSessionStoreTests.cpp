#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MaterialDomain.h"
#include "VFXForgeLiveMaterialSessionStore.h"

namespace
{
struct FTestTarget
{
	UWorld* World = nullptr;
	AActor* Actor = nullptr;
	UStaticMeshComponent* Component = nullptr;
	UMaterialInterface* Original = nullptr;
	UMaterialInstanceDynamic* Dynamic = nullptr;
	FString SessionId;
};

FTestTarget MakeTestTarget(const FString& Name)
{
	FTestTarget Target;
	Target.World = UWorld::CreateWorld(EWorldType::EditorPreview, false, FName(*FString::Printf(TEXT("VFXForgeLifecycle_%s"), *Name)), GetTransientPackage(), false);
	Target.Actor = NewObject<AActor>(Target.World, *FString::Printf(TEXT("Actor_%s"), *Name), RF_Transient);
	Target.Component = NewObject<UStaticMeshComponent>(Target.World, *FString::Printf(TEXT("Component_%s"), *Name), RF_Transient);
	Target.Component->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	Target.Original = UMaterial::GetDefaultMaterial(MD_Surface);
	Target.Component->SetMaterial(0, Target.Original);
	Target.Dynamic = UMaterialInstanceDynamic::Create(Target.Original, Target.Component);
	Target.Dynamic->SetFlags(RF_Transient);
	Target.Component->SetMaterial(0, Target.Dynamic);
	Target.SessionId = FString::Printf(TEXT("session-%s"), *Name);
	return Target;
}

void AddTestSession(FVFXForgeLiveMaterialSessionStore& Store, const FTestTarget& Target, FAutomationTestBase& Test)
{
	FVFXForgeLiveMaterialSession Session;
	Session.Id = Target.SessionId;
	Session.TargetKey = Target.Component->GetPathName() + TEXT("|0");
	Session.WorldContext = TEXT("editor");
	Session.MaterialSlotIndex = 0;
	Session.Actor = Target.Actor;
	Session.World = Target.World;
	Session.Component = Target.Component;
	Session.OriginalMaterial = Target.Original;
	Session.DynamicMaterial = Target.Dynamic;
	FString Error;
	Test.TestTrue(TEXT("Session added"), Store.Add(MoveTemp(Session), Error));
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeLiveMaterialSessionStoreLifecycleTest, "VFXForge.MaterialRuntime.LifecycleStore", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeLiveMaterialSessionStoreLifecycleTest::RunTest(const FString& Parameters)
{
	FVFXForgeLiveMaterialSessionStore Store;
	FTestTarget TargetA = MakeTestTarget(TEXT("A"));
	FTestTarget TargetB = MakeTestTarget(TEXT("B"));
	AddTestSession(Store, TargetA, *this);
	AddTestSession(Store, TargetB, *this);
	const bool bDirtyBeforeA = TargetA.Component->GetOutermost()->IsDirty();

	Store.RestoreAndRemoveForWorld(*TargetA.World);
	TestEqual(TEXT("World A exact MID is restored"), TargetA.Component->GetMaterial(0), TargetA.Original);
	TestNull(TEXT("World A session is removed"), Store.Find(TargetA.SessionId));
	TestNotNull(TEXT("World B session remains"), Store.Find(TargetB.SessionId));
	TestEqual(TEXT("World A package dirty state is preserved"), TargetA.Component->GetOutermost()->IsDirty(), bDirtyBeforeA);
	Store.RestoreAndRemoveForWorld(*TargetA.World);
	TestNull(TEXT("Repeated world A cleanup remains idempotent"), Store.Find(TargetA.SessionId));

	UMaterialInstanceDynamic* ExternalReplacement = UMaterialInstanceDynamic::Create(TargetB.Original, TargetB.Component);
	ExternalReplacement->SetFlags(RF_Transient);
	TargetB.Component->SetMaterial(0, ExternalReplacement);
	Store.RestoreAndRemoveForWorld(*TargetB.World);
	TestEqual(TEXT("External material replacement is preserved"), TargetB.Component->GetMaterial(0), static_cast<UMaterialInterface*>(ExternalReplacement));
	TestNull(TEXT("World B session is removed"), Store.Find(TargetB.SessionId));
	Store.RestoreAndRemoveForWorld(*TargetB.World);
	TestNull(TEXT("Repeated world B cleanup remains idempotent"), Store.Find(TargetB.SessionId));

	TargetA.World->DestroyWorld(false);
	TargetB.World->DestroyWorld(false);
	return true;
}

#endif
