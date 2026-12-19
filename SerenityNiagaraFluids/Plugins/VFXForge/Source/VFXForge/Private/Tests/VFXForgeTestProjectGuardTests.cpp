#if WITH_DEV_AUTOMATION_TESTS
#include "VFXForgeTestProjectGuard.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeTestProjectGuardTest,
	"VFXForge.Safety.ProjectNeutralSandboxIdentity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeTestProjectGuardTest::RunTest(const FString& Parameters)
{
	const FString Actual = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	TestFalse(TEXT("Missing target refuses"), VFXForgeTestProjectGuard::Matches(Actual, TEXT("")));
	TestFalse(TEXT("Relative target refuses"), VFXForgeTestProjectGuard::Matches(Actual, TEXT("Saved")));
	TestFalse(TEXT("Other absolute project refuses"), VFXForgeTestProjectGuard::Matches(Actual, Actual / TEXT("AnotherProject")));
	TestTrue(TEXT("Explicit matching project accepts"), VFXForgeTestProjectGuard::Matches(Actual, Actual));
	TestTrue(TEXT("Equivalent slash normalization accepts"), VFXForgeTestProjectGuard::Matches(Actual, Actual.Replace(TEXT("/"), TEXT("\\"))));
	return true;
}
#endif
