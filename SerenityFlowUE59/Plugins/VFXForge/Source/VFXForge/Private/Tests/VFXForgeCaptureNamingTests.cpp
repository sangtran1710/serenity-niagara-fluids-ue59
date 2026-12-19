#if WITH_DEV_AUTOMATION_TESTS
#include "VFXForgeCaptureNaming.h"
#include "Async/Async.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeCaptureNamingTest, "VFXForge.ReviewLab.CaptureNaming", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeCaptureNamingTest::RunTest(const FString&)
{
	using namespace VFXForgeCaptureNaming;
	const FString Root = FPaths::ProjectSavedDir() / TEXT("Forge/Tools/Tests/ReviewControl/15_NamingFixture");
	TestFalse(TEXT("Traversal refused"), ValidName(TEXT("../Escape")));
	TestFalse(TEXT("Slash refused"), ValidName(TEXT("A/B")));
	TestTrue(TEXT("Unicode and spaces handled explicitly: Unicode name allowed"), ValidName(TEXT("ÁnhSáng")));
	TestFalse(TEXT("Spaces are refused, never silently rewritten"), ValidName(TEXT("Fan Width")));
	FString FirstPath, FirstId;
	{
		FReservation First;
		if (!TestTrue(TEXT("Allocate first"), First.Acquire(Root, TEXT("Naming"), TEXT("Baseline")))) { AddError(First.Error); return false; }
		FirstPath = First.Directory; FirstId = First.CaptureId;
		auto Concurrent = Async(EAsyncExecution::Thread, [&Root]() { FReservation Other; return Other.Acquire(Root, TEXT("Naming"), TEXT("Baseline")); });
		TestFalse(TEXT("Concurrent allocation refuses busy slot"), Concurrent.Get());
		TestTrue(TEXT("Finalize first"), First.Finish(TEXT("completed")));
	}
	{
		FReservation Second;
		if (!TestTrue(TEXT("Same descriptive name gets next number"), Second.Acquire(Root, TEXT("Naming"), TEXT("Baseline")))) { AddError(Second.Error); return false; }
		TestNotEqual(TEXT("Never overwrites folder"), Second.Directory, FirstPath);
		TestNotEqual(TEXT("IDs only in JSON"), Second.CaptureId, FirstId);
		TestTrue(TEXT("Two digit prefix"), FPaths::GetCleanFilename(Second.Directory)[2] == TEXT('_'));
		// Leaving without Finish records the partial result, not a success.
	}
	FString Text; TestTrue(TEXT("Index exists"), FFileHelper::LoadFileToString(Text, *(Root / TEXT("Naming/Captures/captures.json"))));
	TSharedPtr<FJsonObject> Index; TestTrue(TEXT("Index parses"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Index));
	if (Index.IsValid())
	{
		const auto& Rows = Index->GetArrayField(TEXT("captures"));
		TestEqual(TEXT("Interrupted capture not marked completed"), Rows.Last()->AsObject()->GetStringField(TEXT("status")), FString(TEXT("failed_or_interrupted")));
	}
	// Unindexed old directories still reserve their number; no migration of old evidence.
	const FString Old = Root / TEXT("Legacy/Captures/09_OldCapture");
	IFileManager::Get().MakeDirectory(*Old, true);
	FFileHelper::SaveStringToFile(TEXT("legacy evidence"), *(Old / TEXT("sequence_manifest.json")));
	{
		FReservation AfterOld;
		if (TestTrue(TEXT("Existing directory reserves number"), AfterOld.Acquire(Root, TEXT("Legacy"), TEXT("NewCapture"))))
		{
			TestTrue(TEXT("No reused legacy number"), FCString::Atoi(*FPaths::GetCleanFilename(AfterOld.Directory).Left(2)) >= 10);
			AfterOld.Finish(TEXT("completed"));
		}
	}
	FString OldText; FFileHelper::LoadFileToString(OldText, *(Old / TEXT("sequence_manifest.json")));
	TestEqual(TEXT("Legacy bytes unchanged"), OldText, FString(TEXT("legacy evidence")));
	const FString SavedFixture = Root / TEXT("PolicySaved");
	const FString Legacy = SavedFixture / TEXT("VFXForge/Reviews/Legacy/Sequences/OldCapture");
	const FString Modern = SavedFixture / TEXT("Forge/Effects/Demo/Captures/01_Baseline");
	const FString Wrong = SavedFixture / TEXT("Forge/Effects/Demo/Bakes/01_Baseline");
	for (const auto& Path : { Legacy, Modern, Wrong }) IFileManager::Get().MakeDirectory(*Path, true);
	FString Canonical;
	TestTrue(TEXT("Bridge legacy directory remains readable"), CanonicalCaptureDirectory(Legacy, Canonical, SavedFixture));
	TestTrue(TEXT("Bridge new exact capture layout allowed"), CanonicalCaptureDirectory(Modern, Canonical, SavedFixture));
	TestFalse(TEXT("Bridge rejects arbitrary new-root directories"), CanonicalCaptureDirectory(Wrong, Canonical, SavedFixture));
	TestFalse(TEXT("Bridge rejects unrelated directory"), CanonicalCaptureDirectory(Root, Canonical, SavedFixture));
	return true;
}
#endif
