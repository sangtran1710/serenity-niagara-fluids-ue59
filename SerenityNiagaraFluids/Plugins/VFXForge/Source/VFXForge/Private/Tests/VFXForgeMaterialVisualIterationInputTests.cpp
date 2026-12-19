#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "VFXForgeLiveMaterialSessionStore.h"
#include "VFXForgeMaterialVisualIterationOperations.h"
#include "Dom/JsonObject.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include <limits>
#if WITH_EDITOR
#include "Editor.h"
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeVisualIterationInputTest, "VFXForge.MaterialVisualIteration.InputValidation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeVisualIterationInputTest::RunTest(const FString& Parameters)
{
	FVFXForgeLiveMaterialSessionStore Store;

	UWorld* World = nullptr;
#if WITH_EDITOR
	if (GEditor)
	{
		for (const FWorldContext& Context : GEditor->GetWorldContexts())
		{
			if (Context.WorldType == EWorldType::Editor)
			{
				World = Context.World();
				break;
			}
		}
	}
#endif
	if (!TestNotNull(TEXT("Editor world is available"), World))
	{
		return false;
	}

	AActor* Actor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("Fixture actor was created"), Actor))
	{
		return false;
	}
	UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(Actor);
	Actor->AddInstanceComponent(Comp);
	Actor->SetRootComponent(Comp);
	UStaticMesh* CubeMesh = Cast<UStaticMesh>(StaticLoadObject(UStaticMesh::StaticClass(), nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	if (!TestNotNull(TEXT("Fixture cube mesh loaded"), CubeMesh))
	{
		Actor->Destroy();
		return false;
	}
	Comp->SetStaticMesh(CubeMesh);
	Comp->RegisterComponent();
	
	UMaterialInterface* BaseMat = Cast<UMaterialInterface>(StaticLoadObject(UMaterialInterface::StaticClass(), nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial")));
	if (!TestNotNull(TEXT("Fixture material loaded"), BaseMat))
	{
		Actor->Destroy();
		return false;
	}
	
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BaseMat, Comp);
	if (!TestNotNull(TEXT("Fixture MID was created"), MID))
	{
		Actor->Destroy();
		return false;
	}
	Comp->SetMaterial(0, MID);

	auto SetupStore = [&]() {
		TSharedPtr<FVFXForgeLiveMaterialSessionStore> SharedStore = MakeShared<FVFXForgeLiveMaterialSessionStore>();
		FVFXForgeLiveMaterialSession FakeSession;
		FakeSession.Id = TEXT("test-session");
		FakeSession.TargetKey = TEXT("target");
		FakeSession.Component = Comp;
		FakeSession.OriginalMaterial = BaseMat;
		FakeSession.DynamicMaterial = MID;
		FakeSession.Actor = Actor;
		FakeSession.World = World;
		FakeSession.WorldContext = TEXT("editor"); 
		FakeSession.MaterialSlotIndex = 0;
		FString ErrOut;
		TestTrue(TEXT("Fixture session was added"), SharedStore->Add(MoveTemp(FakeSession), ErrOut));
		return SharedStore;
	};

	auto TestFail = [&](const FString& Name, const TSharedPtr<FJsonObject>& Input, const FString& ExpectedError) {
		auto SharedStore = SetupStore();
		TSharedPtr<FJsonObject> Result;
		bool bSuccess = FVFXForgeMaterialVisualIterationOperations::IterateLiveMaterialVisual(*SharedStore, Input, Result);
		TestFalse(Name, bSuccess);
		if (TestTrue(Name + TEXT(" returns a structured result"), Result.IsValid())) {
			FString Code;
			Result->TryGetStringField(TEXT("error_code"), Code);
			TestEqual(Name + TEXT(" Error Code"), Code, ExpectedError);
		}
	};

	auto MakeInput = []() {
		TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetStringField(TEXT("live_session_id"), TEXT("test-session"));
		return Obj;
	};

	// 1. missing live_session_id
	TSharedRef<FJsonObject> MissingId = MakeShared<FJsonObject>();
	TestFail(TEXT("missing live_session_id"), MissingId, TEXT("VISUAL_ITERATION_INVALID_ARGUMENT"));

	// 2. empty batch
	TestFail(TEXT("empty batch"), MakeInput(), TEXT("VISUAL_ITERATION_EMPTY_BATCH"));

	// 3. invalid expected_previous_hash length
	TSharedRef<FJsonObject> InvalidHash = MakeInput();
	InvalidHash->SetStringField(TEXT("expected_previous_hash"), TEXT("short"));
	TestFail(TEXT("expected_previous_hash sai length"), InvalidHash, TEXT("VISUAL_ITERATION_INVALID_ARGUMENT"));

	// 4. non-hex hash
	TSharedRef<FJsonObject> NonHexHash = MakeInput();
	NonHexHash->SetStringField(TEXT("expected_previous_hash"), TEXT("123456789012345678901234567890xx"));
	TestFail(TEXT("expected_previous_hash non-hex"), NonHexHash, TEXT("VISUAL_ITERATION_INVALID_ARGUMENT"));

	// 5. unknown session
	TSharedRef<FJsonObject> UnknownSession = MakeInput();
	UnknownSession->SetStringField(TEXT("live_session_id"), TEXT("unknown"));
	TestFail(TEXT("unknown session"), UnknownSession, TEXT("VISUAL_ITERATION_SESSION_NOT_FOUND"));

	// 6. Unknown field
	TSharedRef<FJsonObject> UnknownField = MakeInput();
	UnknownField->SetStringField(TEXT("fake_field"), TEXT("abc"));
	TestFail(TEXT("unknown field"), UnknownField, TEXT("VISUAL_ITERATION_INVALID_ARGUMENT"));

	// 7. duplicate scalar parameter
	TSharedRef<FJsonObject> DuplicateScalar = MakeInput();
	TArray<TSharedPtr<FJsonValue>> Arr;
	TSharedRef<FJsonObject> S1 = MakeShared<FJsonObject>(); S1->SetStringField(TEXT("name"), TEXT("Color")); S1->SetNumberField(TEXT("value"), 1);
	TSharedRef<FJsonObject> S2 = MakeShared<FJsonObject>(); S2->SetStringField(TEXT("name"), TEXT("Color")); S2->SetNumberField(TEXT("value"), 2);
	Arr.Add(MakeShared<FJsonValueObject>(S1));
	Arr.Add(MakeShared<FJsonValueObject>(S2));
	DuplicateScalar->SetArrayField(TEXT("scalar_parameters"), Arr);
	TestFail(TEXT("duplicate scalar"), DuplicateScalar, TEXT("DUPLICATE_PARAMETER"));

	// 8. non-finite scalar
	TSharedRef<FJsonObject> NonFiniteScalar = MakeInput();
	TArray<TSharedPtr<FJsonValue>> Arr2;
	TSharedRef<FJsonObject> S3 = MakeShared<FJsonObject>(); S3->SetStringField(TEXT("name"), TEXT("Roughness")); S3->SetNumberField(TEXT("value"), std::numeric_limits<double>::quiet_NaN());
	Arr2.Add(MakeShared<FJsonValueObject>(S3));
	NonFiniteScalar->SetArrayField(TEXT("scalar_parameters"), Arr2);
	TestFail(TEXT("non-finite scalar"), NonFiniteScalar, TEXT("INVALID_ARGUMENT"));

	// 9. malformed color
	TSharedRef<FJsonObject> MalformedColor = MakeInput();
	TArray<TSharedPtr<FJsonValue>> Arr3;
	TSharedRef<FJsonObject> S4 = MakeShared<FJsonObject>(); S4->SetStringField(TEXT("name"), TEXT("Color")); 
	TSharedRef<FJsonObject> Col = MakeShared<FJsonObject>(); Col->SetNumberField(TEXT("r"), 1); // missing g, b
	S4->SetObjectField(TEXT("value"), Col);
	Arr3.Add(MakeShared<FJsonValueObject>(S4));
	MalformedColor->SetArrayField(TEXT("vector_parameters"), Arr3);
	TestFail(TEXT("malformed color"), MalformedColor, TEXT("INVALID_ARGUMENT"));

	// 10. unknown texture type
	TSharedRef<FJsonObject> InvalidTexture = MakeInput();
	TArray<TSharedPtr<FJsonValue>> Arr4;
	TSharedRef<FJsonObject> S5 = MakeShared<FJsonObject>(); S5->SetStringField(TEXT("name"), TEXT("Color")); S5->SetStringField(TEXT("texture_path"), TEXT("/Engine/BasicShapes/BasicShapeMaterial"));
	Arr4.Add(MakeShared<FJsonValueObject>(S5));
	InvalidTexture->SetArrayField(TEXT("texture_parameters"), Arr4);
	TestFail(TEXT("invalid texture"), InvalidTexture, TEXT("PARAMETER_TYPE_MISMATCH"));

	// 11. capture boundaries < 128
	TSharedRef<FJsonObject> CaptureLow = MakeInput();
	TArray<TSharedPtr<FJsonValue>> Arr5;
	TSharedRef<FJsonObject> SRough = MakeShared<FJsonObject>(); SRough->SetStringField(TEXT("name"), TEXT("Roughness")); SRough->SetNumberField(TEXT("value"), 1);
	Arr5.Add(MakeShared<FJsonValueObject>(SRough));
	CaptureLow->SetArrayField(TEXT("scalar_parameters"), Arr5); 
	TSharedRef<FJsonObject> Cap1 = MakeShared<FJsonObject>(); Cap1->SetNumberField(TEXT("image_size"), 127);
	CaptureLow->SetObjectField(TEXT("capture"), Cap1);
	TestFail(TEXT("capture < 128"), CaptureLow, TEXT("VISUAL_ITERATION_INVALID_ARGUMENT"));

	// 12. capture boundaries > 1024
	TSharedRef<FJsonObject> CaptureHigh = MakeInput();
	CaptureHigh->SetArrayField(TEXT("scalar_parameters"), Arr5);
	TSharedRef<FJsonObject> Cap2 = MakeShared<FJsonObject>(); Cap2->SetNumberField(TEXT("image_size"), 1025);
	CaptureHigh->SetObjectField(TEXT("capture"), Cap2);
	TestFail(TEXT("capture > 1024"), CaptureHigh, TEXT("VISUAL_ITERATION_INVALID_ARGUMENT"));

	// 13. capture filename invalid
	TSharedRef<FJsonObject> CaptureFile = MakeInput();
	CaptureFile->SetArrayField(TEXT("scalar_parameters"), Arr5);
	TSharedRef<FJsonObject> Cap3 = MakeShared<FJsonObject>(); Cap3->SetStringField(TEXT("filename_stem"), TEXT("../invalid"));
	CaptureFile->SetObjectField(TEXT("capture"), Cap3);
	TestFail(TEXT("capture filename invalid"), CaptureFile, TEXT("VISUAL_ITERATION_INVALID_ARGUMENT"));

	// 14. baseline hash mismatch
	TSharedRef<FJsonObject> BaselineMismatch = MakeInput();
	BaselineMismatch->SetArrayField(TEXT("scalar_parameters"), Arr5);
	BaselineMismatch->SetStringField(TEXT("expected_previous_hash"), TEXT("12345678901234567890123456789012")); 
	TestFail(TEXT("baseline hash mismatch"), BaselineMismatch, TEXT("VISUAL_ITERATION_BASELINE_MISMATCH"));

	Actor->Destroy();

	return true;
}

