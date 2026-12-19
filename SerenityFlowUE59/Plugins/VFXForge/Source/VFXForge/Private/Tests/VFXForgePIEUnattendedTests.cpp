#if WITH_DEV_AUTOMATION_TESTS
#include "CoreMinimal.h"
#include "CoreGlobals.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/AutomationTest.h"
#include "IOutOfDateAssetCompilation.h"
#include "Engine/Blueprint.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgePIEModalTest, "VFXForge.Scene.PIEUnattendedDialog", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgePIEModalTest::RunTest(const FString&)
{
    const bool Before = GIsRunningUnattendedScript;
    auto* Broken = NewObject<UBlueprint>(); Broken->Status = BS_Error;
    TArray<UObject*> Assets{Broken}; bool Opened = false;
    bool AppWasAttended = false, Returned = false;
    {
        // The automation runner itself makes FApp::IsUnattended() true.
        // Disable only that runner flag during this isolated native call so
        // GIsRunningUnattendedScript is the actual reason the modal is skipped.
        TGuardValue<bool> RunnerFlag(GIsAutomationTesting, false);
        AppWasAttended = !FApp::IsUnattended();
        TGuardValue<bool> Guard(GIsRunningUnattendedScript, true);
        Returned = UE::PIE::IOutOfDateAssetCompilation::ShowCompilationErrorsDialog(
            Assets, FText::FromString(TEXT("Blueprint")), [&](const TWeakObjectPtr<UObject>&) { Opened = true; });
    }
    if (FParse::Param(FCommandLine::Get(), TEXT("ForgeVerifyAttendedGuard")))
        TestTrue(TEXT("App itself is attended; only script guard suppresses modal"), AppWasAttended);
    TestTrue(TEXT("Native BP dialog returns without Slate modal"), Returned);
    TestFalse(TEXT("No asset editor opened"), Opened);
    return TestEqual(TEXT("Unattended state restored"), GIsRunningUnattendedScript, Before);
}
#endif
