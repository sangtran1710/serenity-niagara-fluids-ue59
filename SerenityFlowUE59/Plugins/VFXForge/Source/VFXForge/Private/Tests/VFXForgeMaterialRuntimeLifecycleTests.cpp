#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "VFXForgeLiveMaterialSessionStore.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeIterationLifecycleTest, "VFXForge.MaterialVisualIteration.LifecycleMetadata", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeIterationLifecycleTest::RunTest(const FString& Parameters)
{
	FVFXForgeLiveMaterialSessionStore Store;

	// 1. Initial metadata is empty
	FVFXForgeLiveMaterialSession Session;
	Session.Id = TEXT("session-1");
	Session.TargetKey = TEXT("target-1");
	FString Error;
	TestTrue(TEXT("Add Session"), Store.Add(MoveTemp(Session), Error));

	FVFXForgeLiveMaterialSession* Stored = Store.Find(TEXT("session-1"));
	TestNotNull(TEXT("Session found"), Stored);
	TestEqual(TEXT("IterationIndex defaults to 0"), Stored->IterationIndex, 0);
	TestTrue(TEXT("LastHash defaults to empty"), Stored->LastHash.IsEmpty());

	// 2. Metadata update increases iteration
	Stored->IterationIndex++;
	Stored->LastHash = TEXT("abcdef1234567890abcdef1234567890");
	Stored->LastLuminance = 0.5;

	FVFXForgeLiveMaterialSession* Stored2 = Store.Find(TEXT("session-1"));
	TestEqual(TEXT("IterationIndex updated"), Stored2->IterationIndex, 1);
	TestEqual(TEXT("LastHash updated"), Stored2->LastHash, TEXT("abcdef1234567890abcdef1234567890"));

	// 3. Removing session removes metadata
	FVFXForgeLiveMaterialSession Removed;
	TestTrue(TEXT("Remove Session"), Store.Remove(TEXT("session-1"), Removed));
	TestNull(TEXT("Session no longer found"), Store.Find(TEXT("session-1")));

	return true;
}
