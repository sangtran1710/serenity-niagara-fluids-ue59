#include "VFXForgeToolRegistry.h"
#include "Dom/JsonValue.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeRegistryErrorHintsTest,
    "VFXForge.API.RegistryErrorHints", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeRegistryErrorHintsTest::RunTest(const FString& Parameters)
{
    FVFXForgeToolRegistry Registry;
    int32 Executions = 0;
    for (int32 Index = 0; Index < 12; ++Index)
    {
        FVFXForgeToolDefinition Tool;
        Tool.ToolsetName = TEXT("HintFixture");
        Tool.Name = FString::Printf(TEXT("tool_%02d"), Index);
        Tool.InputSchema = MakeShared<FJsonObject>();
        Tool.Execute = FVFXForgeToolExecute::CreateLambda([&Executions](const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result)
        {
            ++Executions; Result = MakeShared<FJsonObject>(); Result->SetBoolField(TEXT("success"), true); return true;
        });
        FString Error;
        if (!TestTrue(TEXT("Fixture registration succeeds"), Registry.RegisterTool(Tool, Error))) return false;
    }
    TSharedPtr<FJsonObject> Result;
    TestFalse(TEXT("Typo is refused rather than auto-executed"), Registry.ExecuteTool(TEXT("HintFixture"), TEXT("tool_00_typo"), {}, Result));
    TestEqual(TEXT("Existing error code is retained"), Result->GetStringField(TEXT("error_code")), FString(TEXT("TOOL_NOT_FOUND")));
    TestEqual(TEXT("Suggestions are bounded"), Result->GetArrayField(TEXT("valid_candidates")).Num(), 10);
    TestEqual(TEXT("Next tool describes the verified toolset"), Result->GetStringField(TEXT("suggested_next_tool")), FString(TEXT("describe_toolset")));
    const auto Context = Result->GetObjectField(TEXT("object_context"));
    TestEqual(TEXT("Requested identity is retained"), Context->GetStringField(TEXT("tool_name")), FString(TEXT("tool_00_typo")));
    for (int32 Index = 0; Index < Result->GetArrayField(TEXT("valid_candidates")).Num(); ++Index)
    {
        const auto Candidate = Result->GetArrayField(TEXT("valid_candidates"))[Index]->AsObject();
        TestEqual(TEXT("Candidate toolset is verified"), Candidate->GetStringField(TEXT("toolset_name")), FString(TEXT("HintFixture")));
        TestEqual(TEXT("Stable candidate order"), Candidate->GetStringField(TEXT("tool_name")), FString::Printf(TEXT("tool_%02d"), Index));
    }
    TestFalse(TEXT("Unknown toolset remains refused"), Registry.ExecuteTool(TEXT("MissingFixture"), TEXT("tool_00"), {}, Result));
    TestEqual(TEXT("Unknown toolset preserves ExecuteTool code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("TOOL_NOT_FOUND")));
    TestEqual(TEXT("Unknown toolset directs discovery"), Result->GetStringField(TEXT("suggested_next_tool")), FString(TEXT("list_toolsets")));
    const auto Description = Registry.DescribeToolset(TEXT("MissingFixture"));
    TestEqual(TEXT("Describe error code retained"), Description->GetStringField(TEXT("error_code")), FString(TEXT("TOOLSET_NOT_FOUND")));
    TestEqual(TEXT("Describe suggestions verified"), Description->GetArrayField(TEXT("valid_candidates"))[0]->AsString(), FString(TEXT("HintFixture")));
    TestEqual(TEXT("Hints never execute a candidate"), Executions, 0);
    TestTrue(TEXT("Exact caller-selected tool still works"), Registry.ExecuteTool(TEXT("HintFixture"), TEXT("tool_00"), {}, Result));
    TestEqual(TEXT("Exactly one explicit execution"), Executions, 1);
    return true;
}
#endif
