#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/AutomationTest.h"
#include "VFXForgeNiagaraToolset.h"
#include "VFXForgeToolRegistry.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeNiagaraControlToolsTest,
	"VFXForge.Niagara.ControlTools.RegistrationAndErrors",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraControlToolsTest::RunTest(const FString& Parameters)
{
	FVFXForgeNiagaraToolset Toolset;
	FVFXForgeToolRegistry Registry;
	Toolset.RegisterTools(Registry);

	const TSharedRef<FJsonObject> Description = Registry.DescribeToolset(TEXT("Niagara"));
	const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
	if (!TestTrue(TEXT("Niagara toolset describes tools"), Description->TryGetArrayField(TEXT("tools"), Tools) && Tools)) return false;
	for (const TCHAR* ToolName : { TEXT("compile_niagara_system"), TEXT("set_niagara_preview_simulation") })
	{
		bool bFound = false;
		for (const TSharedPtr<FJsonValue>& Value : *Tools)
		{
			const TSharedPtr<FJsonObject>* Tool = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(Tool) || !Tool || !Tool->IsValid()) continue;
			FString Name;
			if ((*Tool)->TryGetStringField(TEXT("name"), Name) && Name == ToolName)
			{
				bFound = true;
				TestFalse(TEXT("Control tool does not require a knowledge analysis"), (*Tool)->GetBoolField(TEXT("requires_knowledge_gate")));
				break;
			}
		}
		TestTrue(*FString::Printf(TEXT("%s registered"), ToolName), bFound);
	}

	TSharedRef<FJsonObject> MissingAsset = MakeShared<FJsonObject>();
	MissingAsset->SetStringField(TEXT("asset_path"), TEXT("/Game/VFXForge/Tests/DefinitelyMissingControlProbe"));
	TSharedPtr<FJsonObject> Result;
	TestFalse(TEXT("Compile refuses absent system"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("compile_niagara_system"), MissingAsset, Result));
	TestTrue(TEXT("Compile reports missing asset"), Result.IsValid() && Result->GetStringField(TEXT("error_code")) == TEXT("ASSET_NOT_FOUND"));

	Result.Reset();
	TestFalse(TEXT("Preview refuses absent system"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("set_niagara_preview_simulation"), MissingAsset, Result));
	TestTrue(TEXT("Preview requires an action"), Result.IsValid() && Result->GetStringField(TEXT("error_code")) == TEXT("INVALID_ARGUMENT"));

	MissingAsset->SetBoolField(TEXT("reset"), true);
	Result.Reset();
	TestFalse(TEXT("Preview refuses absent system after valid action"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("set_niagara_preview_simulation"), MissingAsset, Result));
	TestTrue(TEXT("Preview reports missing asset"), Result.IsValid() && Result->GetStringField(TEXT("error_code")) == TEXT("ASSET_NOT_FOUND"));
	return true;
}

#endif
