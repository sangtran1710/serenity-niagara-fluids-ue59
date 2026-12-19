#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/AutomationTest.h"
#include "VFXForgeNiagaraToolset.h"
#include "VFXForgeSceneOperations.h"
#include "VFXForgeSceneToolset.h"
#include "VFXForgeToolRegistry.h"

namespace VFXForgeObservabilityContractTests
{
TSharedPtr<FJsonObject> FindTool(const TSharedRef<FJsonObject>& Manifest, const FString& ToolsetName, const FString& ToolName)
{
	const TArray<TSharedPtr<FJsonValue>>* Toolsets = nullptr;
	if (!Manifest->TryGetArrayField(TEXT("toolsets"), Toolsets) || !Toolsets) return nullptr;
	for (const TSharedPtr<FJsonValue>& ToolsetValue : *Toolsets)
	{
		const TSharedPtr<FJsonObject>* Toolset = nullptr;
		if (!ToolsetValue.IsValid() || !ToolsetValue->TryGetObject(Toolset) || !Toolset || !Toolset->IsValid()) continue;
		FString CandidateToolset;
		if (!(*Toolset)->TryGetStringField(TEXT("name"), CandidateToolset) || CandidateToolset != ToolsetName) continue;
		const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
		if (!(*Toolset)->TryGetArrayField(TEXT("tools"), Tools) || !Tools) continue;
		for (const TSharedPtr<FJsonValue>& ToolValue : *Tools)
		{
			const TSharedPtr<FJsonObject>* Tool = nullptr;
			if (!ToolValue.IsValid() || !ToolValue->TryGetObject(Tool) || !Tool || !Tool->IsValid()) continue;
			FString CandidateTool;
			if ((*Tool)->TryGetStringField(TEXT("name"), CandidateTool) && CandidateTool == ToolName) return *Tool;
		}
	}
	return nullptr;
}

bool HasSchemaProperty(const TSharedPtr<FJsonObject>& Tool, const TCHAR* PropertyName)
{
	const TSharedPtr<FJsonObject>* Schema = nullptr;
	const TSharedPtr<FJsonObject>* Properties = nullptr;
	return Tool.IsValid()
		&& Tool->TryGetObjectField(TEXT("input_schema"), Schema) && Schema && Schema->IsValid()
		&& (*Schema)->TryGetObjectField(TEXT("properties"), Properties) && Properties && Properties->IsValid()
		&& (*Properties)->HasField(PropertyName);
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeLiveNiagaraComponentInspectionContractTest,
	"VFXForge.Observability.P1.LiveNiagaraComponentInspectionContract",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeLiveNiagaraComponentInspectionContractTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeObservabilityContractTests;
	FVFXForgeToolRegistry Registry;
	FVFXForgeNiagaraToolset Niagara;
	Niagara.RegisterTools(Registry);
	const TSharedPtr<FJsonObject> Tool = FindTool(Registry.GetFullManifest(), TEXT("Niagara"), TEXT("inspect_niagara_components"));
	TestNotNull(TEXT("P1 tool is registered"), Tool.Get());
	if (!Tool.IsValid()) return false;
	TestFalse(TEXT("P1 inspection remains read-only and knowledge-gate exempt"), Tool->GetBoolField(TEXT("requires_knowledge_gate")));
	TestTrue(TEXT("P1 accepts actor label"), HasSchemaProperty(Tool, TEXT("actor_label")));
	TestTrue(TEXT("P1 accepts PersistentLevel object path"), HasSchemaProperty(Tool, TEXT("actor_object_path")));
	TestTrue(TEXT("P1 supports component filter"), HasSchemaProperty(Tool, TEXT("component_name")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeViewportCaptureValidityContractTest,
	"VFXForge.Observability.P2.ViewportCaptureValidityContract",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeViewportCaptureValidityContractTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeObservabilityContractTests;
	FVFXForgeToolRegistry Registry;
	FVFXForgeSceneToolset Scene;
	Scene.RegisterTools(Registry);
	const TSharedPtr<FJsonObject> Screenshot = FindTool(Registry.GetFullManifest(), TEXT("Scene"), TEXT("take_viewport_screenshot"));
	const TSharedPtr<FJsonObject> Sequence = FindTool(Registry.GetFullManifest(), TEXT("Scene"), TEXT("start_realtime_viewport_capture_sequence"));
	const TSharedPtr<FJsonObject> Camera = FindTool(Registry.GetFullManifest(), TEXT("Scene"), TEXT("set_viewport_camera"));
	TestNotNull(TEXT("P2 screenshot tool is registered"), Screenshot.Get());
	TestNotNull(TEXT("P2 realtime sequence tool is registered"), Sequence.Get());
	TestNotNull(TEXT("P3 viewport camera tool is registered"), Camera.Get());
	TestTrue(TEXT("screenshot accepts target evidence"), HasSchemaProperty(Screenshot, TEXT("target_actor_label")));
	TestTrue(TEXT("sequence accepts Blueprint target actor"), HasSchemaProperty(Sequence, TEXT("target_actor_label")));
	TestTrue(TEXT("camera accepts look-at"), HasSchemaProperty(Camera, TEXT("look_at")));
	TestTrue(TEXT("camera accepts explicit rotation"), HasSchemaProperty(Camera, TEXT("rotation")));
	if (Sequence.IsValid())
	{
		TestFalse(TEXT("capture sequence is observation-only and knowledge-gate exempt"), Sequence->GetBoolField(TEXT("requires_knowledge_gate")));
	}
	for (const TCHAR* Field : { TEXT("frame_count"), TEXT("seconds_between_captures"), TEXT("camera_location"), TEXT("camera_look_at"), TEXT("crop_to_target") })
	{
		TestTrue(FString::Printf(TEXT("sequence accepts %s"), Field), HasSchemaProperty(Sequence, Field));
	}
	return Screenshot.IsValid() && Sequence.IsValid() && Camera.IsValid();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeCaptureSequenceInputTest,
	"VFXForge.Observability.P2.CaptureSequenceInputValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeCaptureSequenceInputTest::RunTest(const FString& Parameters)
{
	FVFXForgeSceneOperations::CancelCaptureSequences();
	auto Rejects = [this](const TCHAR* What, const TFunction<void(FJsonObject&)>& Fill)
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Fill(*Input);
		TSharedPtr<FJsonObject> Result;
		const bool bStarted = FVFXForgeSceneOperations::StartRealtimeViewportCaptureSequence(Input, Result);
		FVFXForgeSceneOperations::CancelCaptureSequences();
		// Arguments are checked before the viewport lookup, so this holds in headless runs too.
		FString Code;
		if (Result.IsValid()) Result->TryGetStringField(TEXT("error_code"), Code);
		TestFalse(What, bStarted);
		TestEqual(FString::Printf(TEXT("%s: error code"), What), Code, FString(TEXT("INVALID_ARGUMENT")));
	};
	Rejects(TEXT("frame_count above 24 is rejected"), [](FJsonObject& In) { In.SetNumberField(TEXT("frame_count"), 40); });
	Rejects(TEXT("frame_count below 2 is rejected"), [](FJsonObject& In) { In.SetNumberField(TEXT("frame_count"), 1); });
	Rejects(TEXT("tiny seconds_between_captures is rejected"), [](FJsonObject& In) { In.SetNumberField(TEXT("seconds_between_captures"), 0.001); });
	Rejects(TEXT("camera_location without camera_look_at is rejected"), [](FJsonObject& In)
	{
		TSharedRef<FJsonObject> Location = MakeShared<FJsonObject>();
		Location->SetNumberField(TEXT("x"), 0); Location->SetNumberField(TEXT("y"), 0); Location->SetNumberField(TEXT("z"), 0);
		In.SetObjectField(TEXT("camera_location"), Location);
	});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeKillConditionWarningContractTest,
	"VFXForge.Observability.P6.KillConditionWarningContract",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeKillConditionWarningContractTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeObservabilityContractTests;
	FVFXForgeToolRegistry Registry;
	FVFXForgeNiagaraToolset Niagara;
	Niagara.RegisterTools(Registry);
	const TSharedPtr<FJsonObject> Tool = FindTool(Registry.GetFullManifest(), TEXT("Niagara"), TEXT("set_niagara_module_input_source"));
	TestNotNull(TEXT("P6 source writer is registered"), Tool.Get());
	if (!Tool.IsValid()) return false;
	TestTrue(TEXT("P6 remains knowledge-gated because it mutates a Niagara asset"), Tool->GetBoolField(TEXT("requires_knowledge_gate")));
	TestTrue(TEXT("P6 source writer exposes the source tree needed to trace linked parameters"), HasSchemaProperty(Tool, TEXT("source")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
