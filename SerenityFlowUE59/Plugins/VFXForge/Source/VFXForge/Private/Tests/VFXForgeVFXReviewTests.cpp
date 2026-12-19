#if WITH_DEV_AUTOMATION_TESTS

#include "AssetRegistry/AssetRegistryModule.h"
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Editor.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "UObject/Package.h"
#include "VFXForgeToolRegistry.h"
#include "VFXForgeVFXReviewToolset.h"

namespace VFXForgeVFXReviewTests
{
bool Success(const TSharedPtr<FJsonObject>& Result)
{
	bool bSuccess = false;
	return Result.IsValid() && Result->TryGetBoolField(TEXT("success"), bSuccess) && bSuccess;
}

FString ErrorCode(const TSharedPtr<FJsonObject>& Result)
{
	FString Code;
	if (Result.IsValid()) Result->TryGetStringField(TEXT("error_code"), Code);
	return Code;
}

TSharedRef<FJsonObject> FindTool(const TSharedRef<FJsonObject>& Manifest, const FString& ToolName)
{
	const TArray<TSharedPtr<FJsonValue>>* Toolsets = nullptr;
	if (!Manifest->TryGetArrayField(TEXT("toolsets"), Toolsets) || !Toolsets) return MakeShared<FJsonObject>();
	for (const TSharedPtr<FJsonValue>& ToolsetValue : *Toolsets)
	{
		const TSharedPtr<FJsonObject>* Toolset = nullptr;
		if (!ToolsetValue.IsValid() || !ToolsetValue->TryGetObject(Toolset) || !Toolset || !Toolset->IsValid()) continue;
		FString Name;
		if (!(*Toolset)->TryGetStringField(TEXT("name"), Name) || Name != TEXT("VFXReview")) continue;
		const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
		if (!(*Toolset)->TryGetArrayField(TEXT("tools"), Tools) || !Tools) continue;
		for (const TSharedPtr<FJsonValue>& ToolValue : *Tools)
		{
			const TSharedPtr<FJsonObject>* Tool = nullptr;
			if (!ToolValue.IsValid() || !ToolValue->TryGetObject(Tool) || !Tool || !Tool->IsValid()) continue;
			FString Candidate;
			if ((*Tool)->TryGetStringField(TEXT("name"), Candidate) && Candidate == ToolName) return (*Tool).ToSharedRef();
		}
	}
	return MakeShared<FJsonObject>();
}

struct FSystemFixture
{
	FString Folder;
	UNiagaraSystem* System = nullptr;

	FSystemFixture()
	{
		Folder = FString::Printf(TEXT("/Game/VFXForge/Tests/ReviewScratch_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
		UPackage* Package = CreatePackage(*(Folder / TEXT("NS_Review")));
		System = Package ? NewObject<UNiagaraSystem>(Package, TEXT("NS_Review"), RF_Public | RF_Standalone | RF_Transactional) : nullptr;
		if (System) UNiagaraSystemFactoryNew::InitializeSystem(System, true);
	}

	~FSystemFixture()
	{
		if (System)
		{
			UPackage* Package = System->GetOutermost();
			if (Package) Package->SetDirtyFlag(false);
			FAssetRegistryModule::AssetDeleted(System);
			System->ClearFlags(RF_Public | RF_Standalone);
			System->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
			System->MarkAsGarbage();
		}
		CollectGarbage(RF_NoFlags);
		FString Directory;
		if (FPackageName::TryConvertLongPackageNameToFilename(Folder, Directory)) IFileManager::Get().DeleteDirectory(*Directory, false, true);
	}
};
} // namespace VFXForgeVFXReviewTests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeVFXReviewRegistrationTest,
	"VFXForge.VFXReview.RegistrationAndKnowledgeGate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeVFXReviewRegistrationTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeVFXReviewTests;
	FVFXForgeToolRegistry Registry;
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>&) { return true; }));
	FVFXForgeVFXReviewToolset Toolset;
	Toolset.RegisterTools(Registry);
	const TSharedRef<FJsonObject> Manifest = Registry.GetFullManifest();
	for (const FString& Name : { TEXT("get_niagara_editor_context"), TEXT("capture_niagara_editor_preview"), TEXT("compare_niagara_preview_images"), TEXT("get_niagara_compile_diagnostics"), TEXT("profile_niagara_editor_preview"), TEXT("begin_niagara_preview_tuning"), TEXT("restore_niagara_preview_tuning"), TEXT("end_niagara_preview_tuning"), TEXT("profile_vfx_review"), TEXT("analyze_niagara_bounds"), TEXT("end_vfx_review_session") })
	{
		const TSharedRef<FJsonObject> Tool = FindTool(Manifest, Name);
		TestTrue(*FString::Printf(TEXT("%s registered"), *Name), Tool->HasField(TEXT("name")));
		TestFalse(*FString::Printf(TEXT("%s gate exempt"), *Name), Tool->GetBoolField(TEXT("requires_knowledge_gate")));
	}
	for (const FString& Name : { TEXT("control_niagara_editor_preview"), TEXT("set_niagara_editor_preview_parameters"), TEXT("capture_niagara_editor_preview_sequence"), TEXT("apply_niagara_preview_preset"), TEXT("commit_niagara_preview_tuning"), TEXT("begin_vfx_review_session"), TEXT("capture_vfx_review_set"), TEXT("capture_vfx_review_sequence"), TEXT("record_vfx_art_review"), TEXT("set_niagara_fixed_bounds") })
	{
		const TSharedRef<FJsonObject> Tool = FindTool(Manifest, Name);
		TestTrue(*FString::Printf(TEXT("%s registered"), *Name), Tool->HasField(TEXT("name")));
		TestTrue(*FString::Printf(TEXT("%s knowledge-gated"), *Name), Tool->GetBoolField(TEXT("requires_knowledge_gate")));
	}
	const TSharedRef<FJsonObject> CaptureTool = FindTool(Manifest, TEXT("capture_vfx_review_set"));
	const TSharedPtr<FJsonObject>* CaptureSchema = nullptr;
	const TSharedPtr<FJsonObject>* CaptureProperties = nullptr;
	TestTrue(TEXT("capture schema exists"), CaptureTool->TryGetObjectField(TEXT("input_schema"), CaptureSchema) && CaptureSchema && CaptureSchema->IsValid());
	TestTrue(TEXT("capture properties exist"), CaptureSchema && (*CaptureSchema)->TryGetObjectField(TEXT("properties"), CaptureProperties) && CaptureProperties && CaptureProperties->IsValid());
	if (CaptureProperties && CaptureProperties->IsValid())
	{
		TestTrue(TEXT("exact timestamps are exposed"), (*CaptureProperties)->HasField(TEXT("timestamps_seconds")));
		TestTrue(TEXT("solo emitter is exposed"), (*CaptureProperties)->HasField(TEXT("solo_emitter")));
		TestTrue(TEXT("explicit framing scale is exposed"), (*CaptureProperties)->HasField(TEXT("framing_scale")));
	}
	const TSharedRef<FJsonObject> SequenceTool = FindTool(Manifest, TEXT("capture_vfx_review_sequence"));
	const TSharedPtr<FJsonObject>* SequenceSchema = nullptr;
	const TSharedPtr<FJsonObject>* SequenceProperties = nullptr;
	TestTrue(TEXT("sequence schema exists"), SequenceTool->TryGetObjectField(TEXT("input_schema"), SequenceSchema) && SequenceSchema && SequenceSchema->IsValid());
	TestTrue(TEXT("sequence properties exist"), SequenceSchema && (*SequenceSchema)->TryGetObjectField(TEXT("properties"), SequenceProperties) && SequenceProperties && SequenceProperties->IsValid());
	if(SequenceProperties&&SequenceProperties->IsValid()) TestTrue(TEXT("Continuous mode exposed"),(*SequenceProperties)->HasField(TEXT("continuous_simulation")));
	const TArray<TSharedPtr<FJsonValue>>* SequenceRequired = nullptr;
	TestTrue(TEXT("sequence required list exists"), SequenceSchema && (*SequenceSchema)->TryGetArrayField(TEXT("required"), SequenceRequired) && SequenceRequired);
	if (SequenceRequired)
	{
		TSet<FString> RequiredNames;
		for (const TSharedPtr<FJsonValue>& Entry : *SequenceRequired)
		{
			FString Name;
			if (Entry.IsValid() && Entry->TryGetString(Name)) RequiredNames.Add(Name);
		}
		TestTrue(TEXT("review session remains required"), RequiredNames.Contains(TEXT("review_session_id")));
		TestFalse(TEXT("explicit camera location remains optional"), RequiredNames.Contains(TEXT("camera_location")));
		TestFalse(TEXT("explicit look-at location remains optional"), RequiredNames.Contains(TEXT("look_at_location")));
		TestFalse(TEXT("explicit horizontal FOV remains optional"), RequiredNames.Contains(TEXT("horizontal_fov_degrees")));
		TestFalse(TEXT("solo emitter remains optional"), RequiredNames.Contains(TEXT("solo_emitter")));
		TestFalse(TEXT("framing scale remains optional"), RequiredNames.Contains(TEXT("framing_scale")));
	}
	if (SequenceProperties && SequenceProperties->IsValid())
	{
		TestTrue(TEXT("explicit camera location is exposed"), (*SequenceProperties)->HasField(TEXT("camera_location")));
		TestTrue(TEXT("explicit look-at location is exposed"), (*SequenceProperties)->HasField(TEXT("look_at_location")));
		TestTrue(TEXT("explicit horizontal FOV is exposed"), (*SequenceProperties)->HasField(TEXT("horizontal_fov_degrees")));
		TestTrue(TEXT("simulation integration step is exposed"), (*SequenceProperties)->HasField(TEXT("simulation_step_seconds")));
		TestTrue(TEXT("bounded CPU particle samples are exposed"), (*SequenceProperties)->HasField(TEXT("sample_cpu_particles")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeVFXReviewLifecycleTest,
	"VFXForge.VFXReview.TransientLifecycleProfileAndCleanup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeVFXReviewLifecycleTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeVFXReviewTests;
	FSystemFixture Fixture;
	TestNotNull(TEXT("Niagara fixture exists"), Fixture.System);
	if (!Fixture.System || !GEditor || !GEditor->GetEditorWorldContext().World()) return false;
	UWorld* World = GEditor->GetEditorWorldContext().World();
	const bool bDirtyBefore = World->GetOutermost()->IsDirty();

	FVFXForgeToolRegistry Registry;
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>&) { return true; }));
	FVFXForgeVFXReviewToolset Toolset;
	Toolset.RegisterTools(Registry);
	TSharedPtr<FJsonObject> Result;
	TSharedRef<FJsonObject> Begin = MakeShared<FJsonObject>();
	Begin->SetStringField(TEXT("system_path"), Fixture.System->GetPathName());
	Begin->SetStringField(TEXT("placement_mode"), TEXT("world"));
	TestTrue(TEXT("begin executes"), Registry.ExecuteTool(TEXT("VFXReview"), TEXT("begin_vfx_review_session"), Begin, Result));
	TestTrue(TEXT("begin succeeds"), Success(Result));
	if (!Success(Result)) return false;
	const FString SessionId = Result->GetStringField(TEXT("review_session_id"));
	const FString ActorPath = Result->GetStringField(TEXT("actor_path"));
	const FString ReviewDirectory = Result->GetStringField(TEXT("review_directory"));
	AActor* ReviewActor = FindObject<AActor>(nullptr, *ActorPath);
	TestNotNull(TEXT("transient review actor resolves"), ReviewActor);
	if (ReviewActor) TestTrue(TEXT("review actor is RF_Transient"), ReviewActor->HasAnyFlags(RF_Transient));
	TestFalse(TEXT("no Blueprint was created"), Result->GetBoolField(TEXT("blueprint_created")));

	TSharedRef<FJsonObject> Profile = MakeShared<FJsonObject>();
	Profile->SetStringField(TEXT("review_session_id"), SessionId);
	TestTrue(TEXT("profile executes"), Registry.ExecuteTool(TEXT("VFXReview"), TEXT("profile_vfx_review"), Profile, Result));
	TestTrue(TEXT("profile succeeds"), Success(Result));
	if (Success(Result))
	{
		TestTrue(TEXT("profile separates measured data"), Result->HasField(TEXT("measured")));
		TestTrue(TEXT("profile separates proxies"), Result->HasField(TEXT("proxies")));
		const TSharedPtr<FJsonObject>* Measured = nullptr;
		TestTrue(TEXT("measured object resolves"), Result->TryGetObjectField(TEXT("measured"), Measured) && Measured && Measured->IsValid());
		if (Measured && Measured->IsValid()) TestTrue(TEXT("per-emitter diagnostics are present"), (*Measured)->HasField(TEXT("per_emitter")));
	}

	TSharedRef<FJsonObject> End = MakeShared<FJsonObject>();
	End->SetStringField(TEXT("review_session_id"), SessionId);
	TestTrue(TEXT("end executes"), Registry.ExecuteTool(TEXT("VFXReview"), TEXT("end_vfx_review_session"), End, Result));
	TestTrue(TEXT("end succeeds"), Success(Result));
	TestTrue(TEXT("temporary state reports clean"), Result->GetBoolField(TEXT("temporary_state_cleaned")));
	TestFalse(TEXT("review actor is no longer valid in the world"), IsValid(FindObject<AActor>(nullptr, *ActorPath)));
	TestEqual(TEXT("map dirty state restored"), World->GetOutermost()->IsDirty(), bDirtyBefore);

	TestFalse(TEXT("ending the same session twice is refused"), Registry.ExecuteTool(TEXT("VFXReview"), TEXT("end_vfx_review_session"), End, Result));
	TestEqual(TEXT("second end is SESSION_NOT_FOUND"), ErrorCode(Result), FString(TEXT("SESSION_NOT_FOUND")));
	IFileManager::Get().DeleteDirectory(*ReviewDirectory, false, true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeVFXReviewFixedBoundsTest,
	"VFXForge.VFXReview.FixedBoundsCompileReadBack",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeVFXReviewFixedBoundsTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeVFXReviewTests;
	FSystemFixture Fixture;
	if (!Fixture.System) return false;
	const bool bPackageDirtyBefore = Fixture.System->GetOutermost()->IsDirty();
	FVFXForgeToolRegistry Registry;
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>&) { return true; }));
	FVFXForgeVFXReviewToolset Toolset;
	Toolset.RegisterTools(Registry);
	TSharedPtr<FJsonObject> Result;
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), Fixture.System->GetPathName());
	TSharedRef<FJsonObject> Min = MakeShared<FJsonObject>();
	Min->SetNumberField(TEXT("x"), -120.0); Min->SetNumberField(TEXT("y"), -80.0); Min->SetNumberField(TEXT("z"), -20.0);
	TSharedRef<FJsonObject> Max = MakeShared<FJsonObject>();
	Max->SetNumberField(TEXT("x"), 140.0); Max->SetNumberField(TEXT("y"), 90.0); Max->SetNumberField(TEXT("z"), 260.0);
	Input->SetObjectField(TEXT("min"), Min);
	Input->SetObjectField(TEXT("max"), Max);
	Input->SetBoolField(TEXT("save_asset"), false);
	TestTrue(TEXT("fixed bounds write executes"), Registry.ExecuteTool(TEXT("VFXReview"), TEXT("set_niagara_fixed_bounds"), Input, Result));
	TestTrue(TEXT("fixed bounds write succeeds"), Success(Result));
	TestTrue(TEXT("fixed bounds enabled"), Fixture.System->bFixedBounds != 0);
	TestTrue(TEXT("fixed bounds min round-trips"), Fixture.System->GetFixedBounds().Min.Equals(FVector(-120.0, -80.0, -20.0)));
	TestTrue(TEXT("fixed bounds max round-trips"), Fixture.System->GetFixedBounds().Max.Equals(FVector(140.0, 90.0, 260.0)));
	TestEqual(TEXT("save=false preserves the package dirty state"), Fixture.System->GetOutermost()->IsDirty(), bPackageDirtyBefore);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
