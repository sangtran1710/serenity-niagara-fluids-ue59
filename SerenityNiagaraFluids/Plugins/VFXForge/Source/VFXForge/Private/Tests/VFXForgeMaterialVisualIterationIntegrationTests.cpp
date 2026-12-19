#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "RenderingThread.h"
#include "VFXForgeLiveMaterialSessionStore.h"
#include "VFXForgeMaterialVisualIterationOperations.h"

#if WITH_EDITOR
#include "Editor.h"
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialVisualIterationCommitRollbackTest,
	"VFXForge.MaterialVisualIteration.CommitAndRollback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialVisualIterationCommitRollbackTest::RunTest(const FString& Parameters)
{
#if !WITH_EDITOR
	AddError(TEXT("The visual iteration integration test requires an editor build."));
	return false;
#else
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!TestNotNull(TEXT("Editor world is available"), World)) return false;

	AActor* Actor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("Fixture actor was created"), Actor)) return false;

	UStaticMeshComponent* Component = nullptr;
	auto CleanupActor = [&]()
	{
		if (Component && Component->IsRegistered())
		{
			Component->UnregisterComponent();
		}
		if (Actor)
		{
			Actor->Destroy();
		}
		FlushRenderingCommands();
	};

	Component = NewObject<UStaticMeshComponent>(Actor);
	Actor->AddInstanceComponent(Component);
	Actor->SetRootComponent(Component);
	UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UMaterialInterface* BaseMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial"));
	if (!TestNotNull(TEXT("Fixture cube mesh loaded"), Mesh)
		|| !TestNotNull(TEXT("Fixture material loaded"), BaseMaterial))
	{
		CleanupActor();
		return false;
	}

	Component->SetStaticMesh(Mesh);
	Component->RegisterComponent();
	UMaterialInstanceDynamic* DynamicMaterial = UMaterialInstanceDynamic::Create(BaseMaterial, Component);
	if (!TestNotNull(TEXT("Fixture MID was created"), DynamicMaterial))
	{
		CleanupActor();
		return false;
	}
	Component->SetMaterial(0, DynamicMaterial);

	FVFXForgeLiveMaterialSessionStore Store;
	FVFXForgeLiveMaterialSession Session;
	Session.Id = TEXT("visual-iteration-integration");
	Session.TargetKey = Component->GetPathName() + TEXT("|0");
	Session.WorldContext = TEXT("editor");
	Session.MaterialSlotIndex = 0;
	Session.Actor = Actor;
	Session.World = World;
	Session.Component = Component;
	Session.OriginalMaterial = BaseMaterial;
	Session.DynamicMaterial = DynamicMaterial;
	FString AddErrorCode;
	if (!TestTrue(TEXT("Fixture session was added"), Store.Add(MoveTemp(Session), AddErrorCode)))
	{
		CleanupActor();
		return false;
	}

	auto MakeIterationInput = [](double Roughness, bool bRequireVisualChange, const FString& ExpectedHash)
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("live_session_id"), TEXT("visual-iteration-integration"));
		TSharedRef<FJsonObject> Scalar = MakeShared<FJsonObject>();
		Scalar->SetStringField(TEXT("name"), TEXT("Roughness"));
		Scalar->SetNumberField(TEXT("value"), Roughness);
		Input->SetArrayField(TEXT("scalar_parameters"), { MakeShared<FJsonValueObject>(Scalar) });
		TSharedRef<FJsonObject> Capture = MakeShared<FJsonObject>();
		Capture->SetNumberField(TEXT("image_size"), 128);
		Capture->SetStringField(TEXT("filename_stem"), TEXT("automation_visual_iteration"));
		Input->SetObjectField(TEXT("capture"), Capture);
		if (!ExpectedHash.IsEmpty()) Input->SetStringField(TEXT("expected_previous_hash"), ExpectedHash);
		if (bRequireVisualChange) Input->SetBoolField(TEXT("require_visual_change"), true);
		return Input;
	};

	TArray<FString> ArtifactsToDelete;
	TSharedPtr<FJsonObject> FirstResult;
	const bool bFirstSuccess = FVFXForgeMaterialVisualIterationOperations::IterateLiveMaterialVisual(
		Store, MakeIterationInput(0.35, false, FString()), FirstResult);
	TestTrue(TEXT("First iteration succeeds"), bFirstSuccess);
	if (!TestTrue(TEXT("First iteration returns a structured result"), FirstResult.IsValid()) || !bFirstSuccess)
	{
		CleanupActor();
		return false;
	}

	const TSharedPtr<FJsonObject>* FirstCapture = nullptr;
	if (FirstResult->TryGetObjectField(TEXT("capture"), FirstCapture) && FirstCapture && FirstCapture->IsValid())
	{
		ArtifactsToDelete.Add((*FirstCapture)->GetStringField(TEXT("artifact_path")));
	}
	const FString FirstHash = Store.Find(TEXT("visual-iteration-integration"))->LastHash;
	TestEqual(TEXT("Successful iteration commits metadata"), Store.Find(TEXT("visual-iteration-integration"))->IterationIndex, 1);
	TestEqual(TEXT("Committed hash is a 32-character MD5"), FirstHash.Len(), 32);

	TSharedPtr<FJsonObject> SecondResult;
	const bool bSecondSuccess = FVFXForgeMaterialVisualIterationOperations::IterateLiveMaterialVisual(
		Store, MakeIterationInput(0.35, true, FirstHash), SecondResult);
	TestFalse(TEXT("Identical visual iteration is rejected"), bSecondSuccess);
	if (TestTrue(TEXT("Rejected iteration returns a structured result"), SecondResult.IsValid()))
	{
		TestEqual(
			TEXT("Identical visual iteration reports the stable error code"),
			SecondResult->GetStringField(TEXT("error_code")),
			FString(TEXT("VISUAL_ITERATION_NO_VISUAL_CHANGE")));
		const TSharedPtr<FJsonObject>* Diagnostics = nullptr;
		if (SecondResult->TryGetObjectField(TEXT("capture_diagnostics"), Diagnostics) && Diagnostics && Diagnostics->IsValid())
		{
			ArtifactsToDelete.Add((*Diagnostics)->GetStringField(TEXT("artifact_path")));
		}
	}
	TestEqual(TEXT("Rejected iteration does not advance metadata"), Store.Find(TEXT("visual-iteration-integration"))->IterationIndex, 1);
	TestEqual(TEXT("Rejected iteration preserves the committed hash"), Store.Find(TEXT("visual-iteration-integration"))->LastHash, FirstHash);

	for (const FString& Artifact : ArtifactsToDelete)
	{
		if (!Artifact.IsEmpty()) IFileManager::Get().Delete(*Artifact, false, true);
	}
	CleanupActor();
	return true;
#endif
}
