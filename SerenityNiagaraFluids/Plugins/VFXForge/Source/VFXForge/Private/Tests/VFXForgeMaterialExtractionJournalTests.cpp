#if WITH_DEV_AUTOMATION_TESTS
#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/SecureHash.h"
#include "HAL/FileManager.h"
#include "Dom/JsonObject.h"
#include "VFXForgeMaterialExtractionJournal.h"
#include "Misc/Parse.h"
#include "Misc/CommandLine.h"
#include "VFXForgeExtractionWriteLease.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeExtractionJournalTest,
    "VFXForge.Material.Extraction.DiskJournal",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeExtractionJournalTest::RunTest(const FString&)
{
    // Byte-publication layer only. These are NOT valid UMaterial/uasset serialization fixtures.
    if(!IFileManager::Get().FileExists(*(FPaths::ProjectDir()/TEXT(".vfxforge-isolated-upgrade"))))
    { AddError(TEXT("Isolated trial marker is required for disk fault fixtures.")); return false; }
    const FString Id=FGuid::NewGuid().ToString(EGuidFormats::Digits);
    const FString PackageRoot=TEXT("/Game/ExtractionDiskFixture_")+Id;
    const FString M=PackageRoot/TEXT("M_Probe"), F=PackageRoot/TEXT("MF_Probe");
    const FString MF=FPackageName::LongPackageNameToFilename(M,FPackageName::GetAssetPackageExtension());
    const FString FF=FPackageName::LongPackageNameToFilename(F,FPackageName::GetAssetPackageExtension());
    const FString Stage=FPaths::ProjectSavedDir()/TEXT("ExtractionDiskFixtures")/Id;
    IFileManager::Get().MakeDirectory(*FPaths::GetPath(MF),true);
    IFileManager::Get().MakeDirectory(*Stage,true);
    const FString Before=TEXT("original-material-bytes"), After=TEXT("modified-material-bytes"), Function=TEXT("new-function-bytes");
    auto Save=[&](const FString& Path,const FString& Data){ return FFileHelper::SaveStringToFile(Data,*Path,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM); };
    TestTrue(TEXT("Fixture source written"),Save(MF,Before));
    TestTrue(TEXT("Fixture staged material"),Save(Stage/TEXT("material.bin"),After));
    TestTrue(TEXT("Fixture staged function"),Save(Stage/TEXT("function.bin"),Function));
    FString Dir; TSharedPtr<FJsonObject> Result;
    if(!TestTrue(TEXT("Journal prepares backup before any publication"),FVFXForgeMaterialExtractionJournal::Prepare(M,F,Stage/TEXT("material.bin"),Stage/TEXT("function.bin"),Dir,Result)))
    { IFileManager::Get().Delete(*MF); return false; }
    TestTrue(TEXT("Prepare leaves material unchanged"),LexToString(FMD5Hash::HashFile(*MF))==LexToString(FMD5Hash::HashFile(*(Dir/TEXT("material.before")))));
    TestFalse(TEXT("Function not published by prepare"),IFileManager::Get().FileExists(*FF));
    TestTrue(TEXT("Read-only journal inspection"),FVFXForgeMaterialExtractionJournal::Inspect(Dir,Result));
    TestTrue(TEXT("Inspection verifies saved backup"),Result->GetBoolField(TEXT("baseline_backup_valid")));
    TestTrue(TEXT("Publishes function then material"),FVFXForgeMaterialExtractionJournal::Publish(Dir,Result));
    TestFalse(TEXT("Does not claim two-file atomicity"),Result->GetBoolField(TEXT("two_file_atomic")));
    FString Data; FFileHelper::LoadFileToString(Data,*MF);
    TestEqual(TEXT("Modified source bytes"),Data,After);
    TestTrue(TEXT("Unloaded entry recovers both byte fixture files"),FVFXForgeMaterialExtractionJournal::RecoverUnloaded(Dir,Result));
    FFileHelper::LoadFileToString(Data,*MF);
    TestEqual(TEXT("Source bytes restored"),Data,Before);
    TestFalse(TEXT("Owned new function removed"),IFileManager::Get().FileExists(*FF));

    FString Partial;
    if(!TestTrue(TEXT("Fresh partial-save fixture prepared"),FVFXForgeMaterialExtractionJournal::Prepare(M,F,Stage/TEXT("material.bin"),Stage/TEXT("function.bin"),Partial,Result)))
    { IFileManager::Get().Delete(*MF); return false; }
    // Exact material temp-name collision simulates publication refusal AFTER function file has been installed.
    const FString Temp=MF+TEXT(".extraction-")+FPaths::GetCleanFilename(Partial)+TEXT(".tmp");
    TestTrue(TEXT("Fault blocker written"),Save(Temp,TEXT("existing-blocker")));
    TestFalse(TEXT("Partial publication never returns success"),FVFXForgeMaterialExtractionJournal::Publish(Partial,Result));
    TestEqual(TEXT("Truthful partial code"),Result->GetStringField(TEXT("error_code")),FString(TEXT("EXTRACTION_PARTIAL_PUBLICATION")));
    TestTrue(TEXT("Function was published before failure"),IFileManager::Get().FileExists(*FF));
    TestTrue(TEXT("Recover only partial publication"),FVFXForgeMaterialExtractionJournal::Recover(Partial,Result));
    TestFalse(TEXT("Orphan function removed after source verified"),IFileManager::Get().FileExists(*FF));
    IFileManager::Get().Delete(*Temp);

    FString Changed;
    if(!TestTrue(TEXT("External edit fixture prepared"),FVFXForgeMaterialExtractionJournal::Prepare(M,F,Stage/TEXT("material.bin"),Stage/TEXT("function.bin"),Changed,Result)))
    { IFileManager::Get().Delete(*MF); return false; }
    Save(MF,TEXT("external-user-change"));
    TestFalse(TEXT("External source bytes prevent publish"),FVFXForgeMaterialExtractionJournal::Publish(Changed,Result));
    TestFalse(TEXT("External source bytes prevent recovery overwrite"),FVFXForgeMaterialExtractionJournal::Recover(Changed,Result));
    TestEqual(TEXT("External-change refusal"),Result->GetStringField(TEXT("error_code")),FString(TEXT("EXTRACTION_RECOVERY_EXTERNAL_CHANGE")));
    Save(MF,Before);
    Save(Changed/TEXT("material.before"),TEXT("corrupt-backup"));
    TestFalse(TEXT("Corrupted backup cannot recover"),FVFXForgeMaterialExtractionJournal::Recover(Changed,Result));
    TestEqual(TEXT("Backup refusal"),Result->GetStringField(TEXT("error_code")),FString(TEXT("EXTRACTION_RECOVERY_BACKUP_INVALID")));
    TestFalse(TEXT("Foreign journal path refused"),FVFXForgeMaterialExtractionJournal::Recover(Stage,Result));
    // All outputs are GUID-owned in the marked trial; never delete a production root.
    IFileManager::Get().Delete(*MF);
    IFileManager::Get().Delete(*FF);
    AddInfo(TEXT("Disk journal byte-layer evidence retained at ")+Dir+TEXT(" and ")+Partial+TEXT("; native package reopen not tested by this selector."));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeExtractionPathSafetyTest,
    "VFXForge.Material.Extraction.PathSafety",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeExtractionPathSafetyTest::RunTest(const FString&)
{
    TestTrue(TEXT("Ordinary Saved path is inspectable"),FVFXForgeMaterialExtractionJournal::ValidateDiskPath(FPaths::ProjectSavedDir()));
    TestTrue(TEXT("New descendants below ordinary Saved are inspectable"),FVFXForgeMaterialExtractionJournal::ValidateDiskPath(FPaths::ProjectSavedDir()/TEXT("UnusedFixtureFolder/new.payload")));
    TestFalse(TEXT("Empty path refused"),FVFXForgeMaterialExtractionJournal::ValidateDiskPath(TEXT("")));
    FString Package;
    if(!FParse::Value(FCommandLine::Get(),TEXT("VFXForgeExtractionJunctionFixture="),Package))
    {AddError(TEXT("Actual junction fixture argument required; do not skip physical-path refusal."));return false;}
    const FString Prefix=TEXT("/Game/ExtractionPathFixture_");FGuid FixtureId;
    if(!Package.StartsWith(Prefix)||!FGuid::ParseExact(Package.Mid(Prefix.Len()),EGuidFormats::Digits,FixtureId)
        ||!IFileManager::Get().FileExists(*(FPaths::ProjectDir()/TEXT(".vfxforge-isolated-upgrade"))))
    {AddError(TEXT("Only exact GUID-owned paths in a marked isolated trial are allowed."));return false;}
    const FString Junction=FPaths::ProjectContentDir()/FPackageName::GetLongPackageAssetName(Package);
    const FString Probe=Junction/TEXT("probe.txt");
    FString BytesBefore;FFileHelper::LoadFileToString(BytesBefore,*Probe);
    if(!TestEqual(TEXT("Known junction target bytes"),BytesBefore,FString(TEXT("owned-junction-probe"))))return false;
    TestFalse(TEXT("Existing physical junction refused"),FVFXForgeMaterialExtractionJournal::ValidateDiskPath(Junction));
    TestFalse(TEXT("Existing child through junction refused"),FVFXForgeMaterialExtractionJournal::ValidateDiskPath(Probe));
    TestFalse(TEXT("New child through junction refused"),FVFXForgeMaterialExtractionJournal::ValidateDiskPath(Junction/TEXT("new.payload")));
    FString Dir;TSharedPtr<FJsonObject> Result;
    TestFalse(TEXT("Prepare refuses publication through junction"),FVFXForgeMaterialExtractionJournal::Prepare(
        Package/TEXT("M_Probe"),Package/TEXT("MF_Probe"),FPaths::ProjectSavedDir()/TEXT("unused-m.payload"),FPaths::ProjectSavedDir()/TEXT("unused-f.payload"),Dir,Result));
    TestEqual(TEXT("Path refusal code"),Result->GetStringField(TEXT("error_code")),FString(TEXT("EXTRACTION_JOURNAL_PATH_REFUSED")));
    TestTrue(TEXT("No journal directory reserved on refusal"),Dir.IsEmpty());
    FString BytesAfter;FFileHelper::LoadFileToString(BytesAfter,*Probe);
    TestEqual(TEXT("External junction target bytes preserved"),BytesAfter,BytesBefore);
    TestFalse(TEXT("No asset written through link"),IFileManager::Get().FileExists(*(Junction/TEXT("M_Probe.uasset"))));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeExtractionLeaseTest,
    "VFXForge.Material.Extraction.WriteLease",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeExtractionLeaseTest::RunTest(const FString&)
{
    FString Code,Message;
    if(FParse::Param(FCommandLine::Get(),TEXT("VFXForgeExtractionExternalLeaseFixture")))
    {
        FVFXForgeExtractionWriteLease Lease;
        TestFalse(TEXT("Another process's OS handle excludes native writer"),Lease.Acquire(Code,Message));
        TestEqual(TEXT("External lease conflict is explicit"),Code,FString(TEXT("EXTRACTION_WRITE_BUSY")));
        TestFalse(TEXT("Failed lease owns no handle"),Lease.IsHeld());
        return true;
    }
    {
        FVFXForgeExtractionWriteLease First,Second;
        if(!TestTrue(TEXT("First native write lease acquired"),First.Acquire(Code,Message)))return false;
        TestTrue(TEXT("Lease ownership explicit"),First.IsHeld());
        TestFalse(TEXT("Second independent native lease cannot compete"),Second.Acquire(Code,Message));
        TestEqual(TEXT("Conflict code"),Code,FString(TEXT("EXTRACTION_WRITE_BUSY")));
        TestFalse(TEXT("Cannot reacquire same lease"),First.Acquire(Code,Message));
        TestEqual(TEXT("Same lease refusal"),Code,FString(TEXT("EXTRACTION_WRITE_LEASE_ALREADY_HELD")));
    }
    FVFXForgeExtractionWriteLease AfterRelease;
    TestTrue(TEXT("RAII release permits next writer"),AfterRelease.Acquire(Code,Message));
    return true;
}
#endif
