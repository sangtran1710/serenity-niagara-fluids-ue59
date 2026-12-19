#include "VFXForgeMcpServer.h"
#include "VFXForgeToolRegistry.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeMcpPortFallbackTest,
    "VFXForge.MCP.PortFallback", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMcpPortFallbackTest::RunTest(const FString& Parameters)
{
    FVFXForgeToolRegistry RegistryA, RegistryB;
    const auto A = MakeShared<FVFXForgeMcpServer>(RegistryA);
    const auto B = MakeShared<FVFXForgeMcpServer>(RegistryB);
    const FString Route = TEXT("/forge-port-regression");
    if (!TestTrue(TEXT("First server binds a real listener"), A->Start(19096, Route))) return false;
    const int32 FirstPort = A->GetBoundPort();
    TestTrue(TEXT("Actual port is reported"), FirstPort > 0);
    TestTrue(TEXT("Second server falls back when route is owned"), B->Start(FirstPort, Route));
    TestTrue(TEXT("Servers use different ports"), A->GetBoundPort() != B->GetBoundPort());
    const int32 SecondPort = B->GetBoundPort();
    TestTrue(TEXT("Repeated start is idempotent"), B->Start(FirstPort, Route));
    TestEqual(TEXT("Repeated start keeps chosen port"), B->GetBoundPort(), SecondPort);
    B->Stop();
    TestFalse(TEXT("Stopped server reports disconnected"), B->IsRunning());
    TestEqual(TEXT("Stopped server clears actual port"), B->GetBoundPort(), 0);
    TestTrue(TEXT("Stopping one does not stop another"), A->IsRunning());
    TestTrue(TEXT("Released route can be reacquired"), B->Start(SecondPort, Route));
    TestEqual(TEXT("Reconnect reuses available preferred port"), B->GetBoundPort(), SecondPort);
    B->Stop();
    A->Stop();
    return true;
}
#endif
