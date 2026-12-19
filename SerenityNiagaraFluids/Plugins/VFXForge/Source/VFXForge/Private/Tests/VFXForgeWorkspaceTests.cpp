#include "Misc/AutomationTest.h"
#include "SVFXForgeVfxWorkspace.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeWorkspaceValues,"VFXForge.Workspace.AuthoredValuesAndUnknowns",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FVFXForgeWorkspaceValues::RunTest(const FString&)
{
    TestEqual(TEXT("Absent data never becomes zero"),SVFXForgeVfxWorkspace::DescribeValue(nullptr),FString(TEXT("Unknown")));
    auto I=MakeShared<FJsonObject>(),R=MakeShared<FJsonObject>();I->SetObjectField(TEXT("resolution"),R);
    R->SetStringField(TEXT("kind"),TEXT("constant"));R->SetNumberField(TEXT("value"),0);
    TestEqual(TEXT("Authored zero is distinct from unknown"),SVFXForgeVfxWorkspace::DescribeValue(I),FString(TEXT("0")));
    R->SetStringField(TEXT("kind"),TEXT("range"));R->SetNumberField(TEXT("min"),120);R->SetNumberField(TEXT("max"),420);
    TestTrue(TEXT("Configured range retained"),SVFXForgeVfxWorkspace::DescribeValue(I).Contains(TEXT("120"))&&SVFXForgeVfxWorkspace::DescribeValue(I).Contains(TEXT("420")));
    R->SetStringField(TEXT("kind"),TEXT("expression"));TestTrue(TEXT("Spawn group selector not invented as a single speed"),SVFXForgeVfxWorkspace::DescribeValue(I).StartsWith(TEXT("Dynamic")));
    R->SetStringField(TEXT("kind"),TEXT("unresolved"));TestTrue(TEXT("Unresolved remains explicit"),SVFXForgeVfxWorkspace::DescribeValue(I).StartsWith(TEXT("Unknown")));
    return true;
}
#endif
