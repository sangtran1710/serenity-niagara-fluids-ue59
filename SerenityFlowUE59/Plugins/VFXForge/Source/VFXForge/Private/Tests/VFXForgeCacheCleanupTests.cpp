#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "VFXForgeCacheCleanup.h"
#include "VFXForgeTestProjectGuard.h"
#include "VFXForgeCaptureNaming.h"
#include "VFXForgeToolRegistry.h"
#include "ToolMenus.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

class FWaitForgeCacheCleanup : public IAutomationLatentCommand
{
public:
    FAutomationTestBase* Test;FString File;double Deadline=FPlatformTime::Seconds()+20;
    FWaitForgeCacheCleanup(FAutomationTestBase* InTest,const FString& InFile):Test(InTest),File(InFile){}
    bool Update() override
    {
        if(VFXForgeCacheCleanup::IsRunning()){if(FPlatformTime::Seconds()<Deadline)return false;Test->AddError(TEXT("Cleanup worker did not finish."));return true;}
        Test->TestFalse(TEXT("Background deletion finished in the synthetic project"),IFileManager::Get().FileExists(*File));return true;
    }
};
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeCacheCleanupAsyncTest,"VFXForge.CacheCleanup.Async",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FForgeCacheCleanupAsyncTest::RunTest(const FString&)
{
    if(!VFXForgeTestProjectGuard::RequireApprovedSandbox(*this))return false;
    const FString Root=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/CacheCleanup/04_AsyncFixture"));
    const FString File=Root/TEXT("Saved/VFXForge/Screenshots/current.png");IFileManager::Get().MakeDirectory(*FPaths::GetPath(File),true);
    FFileHelper::SaveStringToFile(TEXT("{}"),*(Root/TEXT("Fixture.uproject")));FFileHelper::SaveStringToFile(TEXT("synthetic cache"),*File);
    VFXForgeCacheCleanup::StartForTestProject(Root);TestTrue(TEXT("One-click worker starts immediately"),VFXForgeCacheCleanup::IsRunning());
    FVFXForgeToolRegistry Registry;TSharedPtr<FJsonObject> Out;
    TestFalse(TEXT("MCP calls pause while deleting"),Registry.ExecuteTool(TEXT("Fixture"),TEXT("WouldWriteCache"),MakeShared<FJsonObject>(),Out));
    TestEqual(TEXT("Explicit busy reason"),Out->GetStringField(TEXT("error_code")),FString(TEXT("CACHE_CLEANUP_IN_PROGRESS")));
    AddCommand(new FWaitForgeCacheCleanup(this,File));return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeCacheCleanupTest,"VFXForge.CacheCleanup.AllAgesAndProtection",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FForgeCacheCleanupTest::RunTest(const FString&)
{
    if(!VFXForgeTestProjectGuard::RequireApprovedSandbox(*this))return false;
    const FString Root=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/CacheCleanup/01_Fixture"));
    auto Write=[&](const FString& Relative,const FString& Text=TEXT("fixture")){const FString Path=Root/Relative;IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path),true);return FFileHelper::SaveStringToFile(Text,*Path);};
    Write(TEXT("Fixture.uproject"),TEXT("{}"));
    const FString Capture=TEXT("Saved/Forge/Effects/Example/Captures");
    Write(Capture/TEXT("01_Fresh/frame.png"));Write(Capture/TEXT("01_Fresh/capture.json"));
    Write(Capture/TEXT("02_Old/frame.png"));IFileManager::Get().SetTimeStamp(*(Root/Capture/TEXT("02_Old/frame.png")),FDateTime(2020,1,1));
    Write(Capture/TEXT("captures.json"),TEXT("{\"schema_version\":1,\"captures\":[{\"number\":1,\"directory\":\"01_Fresh\"},{\"number\":2,\"directory\":\"02_Old\"}]}"));
    Write(TEXT("Saved/VFXForge/Reviews/Run/frame.png"));Write(TEXT("Saved/VFXForge/Reviews/Run/capture.json"));Write(TEXT("Saved/VFXForge/PythonTemp/temp.py"));
    Write(TEXT("Saved/Forge/Effects/Busy/Captures/.allocation.lock"));Write(TEXT("Saved/Forge/Effects/Busy/Captures/01_Active/frame.png"));
    const TArray<FString> Protected={TEXT("Content/Test.uasset"),TEXT("Source/Test.cpp"),TEXT("Saved/Forge/Tools/Deployments/Backup.json"),TEXT("Saved/Forge/Effects/Example/SourceArt/Test.sbs"),TEXT("Saved/Forge/Effects/Example/Reviews/Accepted.json"),TEXT("Saved/VFXForge/ReviewCheckpoints/Test.json"),TEXT("Saved/VFXForge/Reviews/Backups/Checkpoint.json")};
    for(const auto& Path:Protected)Write(Path);
    const auto Result=VFXForgeCacheCleanup::CleanProject(Root);
    TestEqual(TEXT("Deletes all six cache files regardless of age"),Result.DeletedFiles,int64(6));TestTrue(TEXT("Reports freed bytes"),Result.DeletedBytes>0);
    TestFalse(TEXT("Fresh capture deleted without retention filter"),IFileManager::Get().FileExists(*(Root/Capture/TEXT("01_Fresh/frame.png"))));
    TestFalse(TEXT("Old capture deleted"),IFileManager::Get().FileExists(*(Root/Capture/TEXT("02_Old/frame.png"))));
    for(const auto& Path:Protected)TestTrue(TEXT("Source/assets/backups/reports remain"),IFileManager::Get().FileExists(*(Root/Path)));
    TestTrue(TEXT("Locked capture remains"),IFileManager::Get().FileExists(*(Root/TEXT("Saved/Forge/Effects/Busy/Captures/01_Active/frame.png"))));
    FString IndexText;TSharedPtr<FJsonObject> Index;FFileHelper::LoadFileToString(IndexText,*(Root/Capture/TEXT("captures.json")));FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(IndexText),Index);
    if(!TestNotNull(TEXT("Index survives media deletion"),Index.Get()))return false;
    TestEqual(TEXT("Index keeps high-water number"),Index->GetArrayField(TEXT("captures"))[1]->AsObject()->GetNumberField(TEXT("number")),2.0);
    TestEqual(TEXT("Index marks deleted media explicitly"),Index->GetArrayField(TEXT("captures"))[0]->AsObject()->GetStringField(TEXT("status")),FString(TEXT("cache_deleted")));
    const auto Again=VFXForgeCacheCleanup::CleanProject(Root);TestEqual(TEXT("Repeated cleanup does not delete protected/control files"),Again.DeletedFiles,int64(0));
    TestTrue(TEXT("Relative project refuses"),VFXForgeCacheCleanup::CleanProject(TEXT("../Outside")).Skipped>0);
    // Keep this tiny protected sentinel fixture as test evidence; never invoke
    // the user-facing action against the host project's real cache.
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeCacheCleanupMenuTest,"VFXForge.CacheCleanup.Menu",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FForgeCacheCleanupMenuTest::RunTest(const FString&)
{
    auto* Menu=UToolMenus::Get()->FindMenu(TEXT("VFXForge.ToolbarMenu"));if(!TestNotNull(TEXT("Forge dropdown exists"),Menu))return false;
    auto* Section=Menu->FindSection(TEXT("VFXForgeTools"));if(!TestNotNull(TEXT("Tools section"),Section))return false;
    auto* Entry=Section->FindEntry(TEXT("VFXForgeCleanCache"));if(!TestNotNull(TEXT("One-click action registered"),Entry))return false;
    TestEqual(TEXT("Immediate action label has no dialog ellipsis"),Entry->Label.Get().ToString(),FString(TEXT("Clean Cache")));return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeCacheCleanupLinkTest,"VFXForge.CacheCleanup.ReparseEscape",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FForgeCacheCleanupLinkTest::RunTest(const FString&)
{
    if(!VFXForgeTestProjectGuard::RequireApprovedSandbox(*this))return false;
    FString Root;if(!FParse::Value(FCommandLine::Get(),TEXT("ForgeCacheLinkFixture="),Root)){AddError(TEXT("Preseeded junction fixture required; no deletion attempted."));return false;}
    const FString Allowed=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/CacheCleanup"));
    if(!FPaths::IsUnderDirectory(Root,Allowed)){AddError(TEXT("Fixture escapes owned test root."));return false;}
    const auto Result=VFXForgeCacheCleanup::CleanProject(Root);
    TestTrue(TEXT("Linked root refuses traversal"),Result.Skipped>0);
    TestTrue(TEXT("Outside sentinel not deleted through junction"),IFileManager::Get().FileExists(*(Allowed/TEXT("03_Outside/sentinel.png"))));return true;
}
#endif
