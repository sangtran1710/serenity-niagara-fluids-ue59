#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "SourceArt/VFXForgeSourceArtGate.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "Async/Async.h"
#include "Windows/WindowsHWrapper.h"
#include "IImageWrapperModule.h"
#include "IImageWrapper.h"
#include "Modules/ModuleManager.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Factories/Factory.h"
#include "AutoReimport/AutoReimportManager.h"
#include "Settings/EditorLoadingSavingSettings.h"
#include "UObject/UObjectIterator.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/EngineVersion.h"
#include "Misc/App.h"
using namespace VFXForgeSourceArt;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSourceArtNativePolicyTest,"VFXForge.SourceArt.NativePolicy",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSourceArtNativePolicyTest::RunTest(const FString&)
{
 FFailure Error;FProcessReceipt Process;Process.NativeExit=0;
 Process.Stderr=TEXT("[WARNING] Exact benign diagnostic");
 TArray<FString> Rejected;TArray<FWarningApproval> Rules;
 TestFalse(TEXT("Unknown warning refused"),AcceptDiagnostics(TEXT("cooker"),Process,Rules,Rejected,Error));
 TestEqual(TEXT("Raw warning retained"),Rejected[0],Process.Stderr);
 Rules.Add({TEXT("review-1"),TEXT("cooker"),Process.Stderr,TEXT("Controlled test reason"),TEXT("Unit fixture reviewer"),TEXT("2026-10-14T00:00:00Z")});
 TestTrue(TEXT("Exact approved warning accepted"),AcceptDiagnostics(TEXT("cooker"),Process,Rules,Rejected,Error));
 TestFalse(TEXT("Different source refused"),AcceptDiagnostics(TEXT("renderer"),Process,Rules,Rejected,Error));
 Process.Stderr+=TEXT(" different");TestFalse(TEXT("Different warning refused"),AcceptDiagnostics(TEXT("cooker"),Process,Rules,Rejected,Error));
 Process.Stderr=TEXT("[ERROR] Exact benign diagnostic");TestFalse(TEXT("Errors cannot be allowlisted"),AcceptDiagnostics(TEXT("cooker"),Process,Rules,Rejected,Error));
 Process.Stderr=TEXT("");Process.Stdout=TEXT("[WARNING] New stdout warning");
 TestFalse(TEXT("Stdout warning also refused"),AcceptDiagnostics(TEXT("cooker"),Process,{},Rejected,Error));
 Process.Stdout=TEXT("");Process.Stderr=TEXT("prefix [WARNING] New diagnostic");
 TestFalse(TEXT("Warning with arbitrary prefix refused"),AcceptDiagnostics(TEXT("cooker"),Process,{},Rejected,Error));
 Process.Stderr=TEXT("[WARNING][Cooker]ERROR_UNKNOWN_INSTANCE_PARAMETER_NAME:\nPARAM: obsolete_control\nOF_SUBGRAPH: \nIN_GRAPH: pkg:///mask?dependency=123 [1]");
 Rules={{TEXT("controlled-legacy"),TEXT("cooker"),NormalizeDiagnostic(Process.Stderr,TEXT("native_package_uid_v1")),TEXT("Explicit fixture only"),TEXT("Unit fixture"),TEXT("2026-10-14T00:00:00Z"),TEXT("native_package_uid_v1")}};
 Process.Stderr=Process.Stderr.Replace(TEXT("=123 "),TEXT("=456 "));
 TestTrue(TEXT("Named numeric package UID normalization"),AcceptDiagnostics(TEXT("cooker"),Process,Rules,Rejected,Error));
 Process.Stderr=Process.Stderr.Replace(TEXT("obsolete_control"),TEXT("other_control"));
 TestFalse(TEXT("Continuation parameter name is part of exact match"),AcceptDiagnostics(TEXT("cooker"),Process,Rules,Rejected,Error));
 FProcessReceipt Blank;
 TestFalse(TEXT("Native process cannot block game thread"),RunCLI(TEXT("not-used"),TEXT(""),TEXT(""),1,Blank,Error));
 TestEqual(TEXT("Thread refusal"),Error.Code,FString(TEXT("EXPORT_WORKER_REQUIRED")));
 const FString File=FPaths::ProjectSavedDir()/TEXT("SourceArtNativePolicy")/FGuid::NewGuid().ToString()/TEXT("allowlist.json");
 IFileManager::Get().MakeDirectory(*FPaths::GetPath(File),true);
 const FString Json=TEXT("{\"schema_version\":1,\"rules\":[{\"id\":\"review-1\",\"source\":\"cooker\",\"match\":\"exact\",\"exact_line\":\"[WARNING] Exact benign diagnostic\",\"reason\":\"Unit fixture only\",\"reviewer\":\"Fixture\",\"reviewed_utc\":\"2026-10-14T00:00:00Z\"}]}");
 FFileHelper::SaveStringToFile(Json,*File);
 TestTrue(TEXT("Reviewed exact allowlist reads"),ReadAllowlist(File,Rules,Error));
 FFileHelper::SaveStringToFile(Json.Replace(TEXT("\"exact\""),TEXT("\"wildcard\"")),*File);
 TestFalse(TEXT("Broad match mode refused"),ReadAllowlist(File,Rules,Error));
 const FString FixtureRoot=FPaths::GetPath(File)/TEXT("PersistenceFixture");IFileManager::Get().MakeDirectory(*FixtureRoot,true);
 FWarningApproval Reviewed{TEXT("fixture-only-review"),TEXT("cooker"),TEXT("[WARNING] Controlled persistence fixture"),TEXT("Unit fixture only, not a human production approval"),TEXT("Automation fixture"),FDateTime::UtcNow().ToIso8601()};
 FString Config,Backup;
 TestTrue(TEXT("Internal approval persistence on isolated fixture root"),AppendReviewedWarning(FixtureRoot,Reviewed,Config,Backup,Error));
 TestTrue(TEXT("Persisted review reads"),ReadAllowlist(Config,Rules,Error));
 TestEqual(TEXT("Reviewer retained"),Rules.Num()?Rules[0].Reviewer:FString(),Reviewed.Reviewer);
 Process={};Process.NativeExit=0;Process.Stderr=Reviewed.ExactLine;
 TestTrue(TEXT("Only saved warning accepted"),AcceptDiagnostics(TEXT("cooker"),Process,Rules,Rejected,Error));
 Process.Stderr+=TEXT(" other");TestFalse(TEXT("Different warning still blocked after persistence"),AcceptDiagnostics(TEXT("cooker"),Process,Rules,Rejected,Error));
 FString Before;TestTrue(TEXT("Checkpoint config hash"),HashFile(Config,Before,Error));
 auto Invalid=Reviewed;Invalid.Id=TEXT("invalid-error");Invalid.ExactLine=TEXT("[ERROR] Never approve");
 TestFalse(TEXT("Error cannot be persisted as an approval"),AppendReviewedWarning(FixtureRoot,Invalid,Config,Backup,Error));
 FString After;HashFile(FixtureRoot/TEXT("Config/ForgeSourceArtWarnings.json"),After,Error);TestEqual(TEXT("Invalid approval leaves config bytes unchanged"),After,Before);
 auto Second=Reviewed;Second.Id=TEXT("second-fixture");Second.Phase=TEXT("renderer");Second.ExactLine=TEXT("[WARNING] Different renderer fixture");
 TestTrue(TEXT("Second approval preserves existing rules"),AppendReviewedWarning(FixtureRoot,Second,Config,Backup,Error));
 TestTrue(TEXT("Existing config backed up outside Content"),Backup.Contains(TEXT("/Saved/ForgeSourceArt/WarningReviews/"))&&IFileManager::Get().FileExists(*Backup));
 TestTrue(TEXT("Both reviewed rules read"),ReadAllowlist(Config,Rules,Error));TestEqual(TEXT("Rules are appended"),Rules.Num(),2);
 TestFalse(TEXT("Duplicate ID or pattern refused"),AppendReviewedWarning(FixtureRoot,Second,Config,Backup,Error));
 const FString LockPath=FixtureRoot/TEXT("Config/.ForgeSourceArtWarnings.lock");
 HANDLE WriterLock=CreateFileW(*LockPath,GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,nullptr);
 if(TestTrue(TEXT("Owned fixture writer lock acquired"),WriterLock!=INVALID_HANDLE_VALUE))
 {
  FString BeforeLock;HashFile(FixtureRoot/TEXT("Config/ForgeSourceArtWarnings.json"),BeforeLock,Error);
  auto Concurrent=Reviewed;Concurrent.Id=TEXT("third-fixture");Concurrent.ExactLine=TEXT("[WARNING] Concurrent fixture");
  const bool Written=AppendReviewedWarning(FixtureRoot,Concurrent,Config,Backup,Error);CloseHandle(WriterLock);
  TestFalse(TEXT("Concurrent approval writer refused"),Written);TestEqual(TEXT("Busy approval identifies lock"),Error.Code,FString(TEXT("ALLOWLIST_BUSY")));
  FString AfterLock;HashFile(FixtureRoot/TEXT("Config/ForgeSourceArtWarnings.json"),AfterLock,Error);TestEqual(TEXT("Concurrent refusal preserves config"),BeforeLock,AfterLock);
 }
 AddInfo(TEXT("These synthetic approval files are unit fixtures under Saved, not human-approved project allowlists"));
 return true;
}

class FWaitSourceArtNativeCLI : public IAutomationLatentCommand
{
 FAutomationTestBase* Test;
 TFuture<bool> Future;
public:
 FWaitSourceArtNativeCLI(FAutomationTestBase* InTest,TFuture<bool>&& InFuture):Test(InTest),Future(MoveTemp(InFuture)){}
 bool Update() override
 {
  if(!Future.IsReady())return false;
  Test->TestTrue(TEXT("Native CLI and decode without system Python"),Future.Get());return true;
 }
};
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSourceArtNativeCLITest,"VFXForge.SourceArt.NativeCLI",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSourceArtNativeCLITest::RunTest(const FString&)
{
 FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
 const FString Fixture=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("SourceArtPreflight_20261014/p1b"));
 FProfile Profile;FFailure Error;
 if(!TestTrue(TEXT("Explicit local profile"),LoadProfile(Fixture/TEXT("toolchain.local.json"),Profile,Error)))return false;
 TArray<FDependency> Files;
 const bool SnapshotOK=Snapshot(Fixture/TEXT("gray/mask.sbs"),Fixture,Profile,Files,Error);
 TestTrue(TEXT("Native recursive library snapshot: ")+Error.Code+TEXT(" ")+Error.Detail,SnapshotOK);
 TestTrue(TEXT("Multiple dependencies hashed"),Files.Num()>=6);
 TestTrue(TEXT("Native snapshot unchanged"),VerifySnapshot(Files,Error));
 auto EmptyProfile=Profile;EmptyProfile.StandardPackages=Fixture/TEXT("empty_library");
 TArray<FDependency> Missing;
 TestFalse(TEXT("Missing library fails resolver"),Snapshot(Fixture/TEXT("gray/mask.sbs"),Fixture,EmptyProfile,Missing,Error));
 TestFalse(TEXT("Missing bitmap fails resolver"),Snapshot(Fixture/TEXT("missing_bitmap/mask.sbs"),Fixture,Profile,Missing,Error));
 TestTrue(TEXT("Native grayscale decode"),DecodePNG(Fixture/TEXT("gray/mask.png"),{256,256,false},Error));
 TestTrue(TEXT("Native RGBA decode"),DecodePNG(Fixture/TEXT("rgba/mask.png"),{256,256,true},Error));
 TestFalse(TEXT("Wrong channels refused"),DecodePNG(Fixture/TEXT("gray/mask.png"),{256,256,true},Error));
 TestFalse(TEXT("Invalid dimensions fail before file read"),DecodePNG(TEXT("missing.png"),{8193,256,false},Error));TestEqual(TEXT("Invalid contract error explicit"),Error.Code,FString(TEXT("OUTPUT_CONTRACT_FAILED")));
 const FString Output=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("SourceArtNativeCLI")/FGuid::NewGuid().ToString());
 IFileManager::Get().MakeDirectory(*Output,true);
 auto Work=Async(EAsyncExecution::ThreadPool,[Fixture,Output,Profile]()
 {
  FFailure Failure;FProcessReceipt Cook,Render;TArray<FString> Rejected;
  {auto PNG=FModuleManager::GetModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper")).CreateImageWrapper(EImageFormat::PNG);TArray<uint8> Pixels;Pixels.Init(127,3*5);const FString Odd=Output/TEXT("non-power-of-two.png");if(!PNG->SetRaw(Pixels.GetData(),Pixels.Num(),3,5,ERGBFormat::Gray,8)||!FFileHelper::SaveArrayToFile(PNG->GetCompressed(),*Odd)||!DecodePNG(Odd,{3,5,false},Failure))return false;}
  const FString Oversized=Output/TEXT("oversized-output.png");{TUniquePtr<FArchive> Writer(IFileManager::Get().CreateFileWriter(*Oversized));if(!Writer)return false;Writer->Seek(int64(512)*1024*1024);uint8 Zero=0;Writer->Serialize(&Zero,1);if(Writer->IsError())return false;Writer->Close();}
  if(DecodePNG(Oversized,{256,256,false},Failure)||Failure.Code!=TEXT("OUTPUT_LIMIT_REJECTED"))return false;
  for(const double Deadline:{0.0,-1.0,121.0,std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity()}){FProcessReceipt Invalid;if(RunCLI(Profile.Cooker,TEXT(""),Output,Deadline,Invalid,Failure)||Failure.Code!=TEXT("CLI_TIMEOUT_INVALID")||Invalid.ProcessId||Invalid.ProcessStopped)return false;}
  // Actual owned Unicode stdout producer: fewer than2M TCHARs, more than2MiB UTF8.
  const FString FloodScript=Output/TEXT("unicode-output-fixture.ps1"),PowerShell=FPlatformMisc::GetEnvironmentVariable(TEXT("SystemRoot"))/TEXT("System32/WindowsPowerShell/v1.0/powershell.exe");
  if(!FFileHelper::SaveStringToFile(TEXT("[Console]::OutputEncoding = New-Object System.Text.UTF8Encoding($false)\n[Console]::Write(([string][char]0x754C) * 800000)\n"),*FloodScript))return false;
  FProcessReceipt Flood;const FString FloodArgs=TEXT("-NoLogo -NoProfile -NonInteractive -File \"")+FloodScript+TEXT("\"");
  if(RunCLI(PowerShell,FloodArgs,Output,30,Flood,Failure)||Failure.Code!=TEXT("CLI_OUTPUT_LIMIT")||!Flood.ProcessId||!Flood.ProcessStopped||Flood.TimedOut||Flood.Stdout.Len()>=2*1024*1024||FTCHARToUTF8(*Flood.Stdout).Length()<=2*1024*1024)return false;
  FFileHelper::SaveStringToFile(TEXT("Actual Unicode producer: CLI_OUTPUT_LIMIT; owned PID observed stopped; UTF8 bytes exceeded2MiB while TCHAR count did not. Not Adobe diagnostic/GUI acceptance.\n"),*(Output/TEXT("unicode-output-result.txt")));
  const FString Args=TEXT("--inputs \"")+Fixture/TEXT("gray/mask.sbs")+TEXT("\" --alias \"sbs://")+Profile.StandardPackages+TEXT("\" --output-path \"")+Output+TEXT("\" --size-limit 8");
  if(!RunCLI(Profile.Cooker,Args,Output,90,Cook,Failure))return false;
  FFileHelper::SaveStringToFile(Cook.Stdout,* (Output/TEXT("cooker.stdout.txt")));
  FFileHelper::SaveStringToFile(Cook.Stderr,* (Output/TEXT("cooker.stderr.txt")));
  if(!AcceptDiagnostics(TEXT("cooker"),Cook,{},Rejected,Failure))return false;
  const FString RenderArgs=TEXT("render --inputs \"")+Output/TEXT("mask.sbsar")+TEXT("\" --output-path \"")+Output+TEXT("\" --output-name mask --output-format png --output-bit-depth 8 --no-report");
  if(!RunCLI(Profile.Renderer,RenderArgs,Output,90,Render,Failure))return false;
  FFileHelper::SaveStringToFile(Render.Stdout,*(Output/TEXT("renderer.stdout.txt")));
  FFileHelper::SaveStringToFile(Render.Stderr,*(Output/TEXT("renderer.stderr.txt")));
  if(!AcceptDiagnostics(TEXT("renderer"),Render,{},Rejected,Failure)||!DecodePNG(Output/TEXT("mask.png"),{256,256,false},Failure))return false;
  // Exercise the second format through the native CLI, not only a saved PNG.
  const FString ColorDir=Output/TEXT("rgba");
  IFileManager::Get().MakeDirectory(*ColorDir,true);
  const FString ColorCook=TEXT("--inputs \"")+Fixture/TEXT("rgba/mask.sbs")+TEXT("\" --alias \"sbs://")+Profile.StandardPackages+TEXT("\" --output-path \"")+ColorDir+TEXT("\" --size-limit 8");
  if(!RunCLI(Profile.Cooker,ColorCook,ColorDir,90,Cook,Failure)||!AcceptDiagnostics(TEXT("cooker"),Cook,{},Rejected,Failure))return false;
  const FString ColorRender=TEXT("render --inputs \"")+ColorDir/TEXT("mask.sbsar")+TEXT("\" --output-path \"")+ColorDir+TEXT("\" --output-name mask --output-format png --output-bit-depth 8 --no-report");
  if(!RunCLI(Profile.Renderer,ColorRender,ColorDir,90,Render,Failure)||!AcceptDiagnostics(TEXT("renderer"),Render,{},Rejected,Failure)||!DecodePNG(ColorDir/TEXT("mask.png"),{256,256,true},Failure))return false;
  // Snapshot mutation tests use only a newly created disposable source copy.
  const FString Mutable=Output/TEXT("mutable");
  IFileManager::Get().MakeDirectory(*Mutable,true);
  if(IFileManager::Get().Copy(*(Mutable/TEXT("mask.sbs")),*(Fixture/TEXT("gray/mask.sbs")))!=COPY_OK||IFileManager::Get().Copy(*(Mutable/TEXT("input.png")),*(Fixture/TEXT("gray/input.png")))!=COPY_OK)return false;
  TArray<FDependency> MutableSnapshot;
  if(!Snapshot(Mutable/TEXT("mask.sbs"),Output,Profile,MutableSnapshot,Failure))return false;
  if(!FFileHelper::SaveStringToFile(TEXT("changed source"),*(Mutable/TEXT("mask.sbs"))))return false;
  if(VerifySnapshot(MutableSnapshot,Failure)||Failure.Code!=TEXT("SOURCE_CHANGED"))return false;
  const FString WarningSource=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("SourceArtWarningProbe_20261014/unknown-instance-parameter/mask.sbs"));
  const FString WarningArgs=TEXT("--inputs \"")+WarningSource+TEXT("\" --alias \"sbs://")+Profile.StandardPackages+TEXT("\" --output-path \"")+Output+TEXT("\" --size-limit 8");
  FProcessReceipt WarningCook;
  if(!RunCLI(Profile.Cooker,WarningArgs,Output,90,WarningCook,Failure))return false;
  FFileHelper::SaveStringToFile(WarningCook.Stderr,*(Output/TEXT("real-warning.stderr.txt")));
  if(AcceptDiagnostics(TEXT("cooker"),WarningCook,{},Rejected,Failure)||Rejected.Num()!=2)return false;
  TArray<FWarningApproval> Approved;
  for(const auto& Block:Rejected)
   Approved.Add({FGuid::NewGuid().ToString(),TEXT("cooker"),NormalizeDiagnostic(Block,TEXT("native_package_uid_v1")),TEXT("Controlled obsolete parameter fixture; image equivalence measured separately"),TEXT("Automation fixture, NOT human production approval"),TEXT("2026-10-14T00:00:00Z"),TEXT("native_package_uid_v1")});
  FProcessReceipt Repeated;
  if(!RunCLI(Profile.Cooker,WarningArgs,Output,90,Repeated,Failure)||!AcceptDiagnostics(TEXT("cooker"),Repeated,Approved,Rejected,Failure))return false;
  Repeated.Stderr+=TEXT("\n[WARNING] Different diagnostic");
  if(AcceptDiagnostics(TEXT("cooker"),Repeated,Approved,Rejected,Failure))return false;
  // Shared pipeline stage emits raw receipts but cannot publish or import.
  const FString SavedRoot=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir());
  const FString AbsentAllowlist=Output/TEXT("not-approved.json");
  FExportReceipt Staged;
  if(!StageExport(Fixture/TEXT("gray/mask.sbs"),SavedRoot,Profile,AbsentAllowlist,Output/TEXT("validated-stage"),{256,256,false},90,Staged)||!Staged.Validated)return false;
  if(!SaveExportReceipt(Output/TEXT("validated.receipt.json"),Staged,Failure))return false;
  if(SaveExportReceipt(Output/TEXT("validated.receipt.json"),Staged,Failure)||Failure.Code!=TEXT("RECEIPT_EXISTS"))return false;
  if(StageExport(WarningSource,SavedRoot,Profile,AbsentAllowlist,Output/TEXT("rejected-stage"),{256,256,false},90,Staged)||Staged.Validated||Staged.Failure.Code!=TEXT("CLI_DIAGNOSTIC_REJECTED"))return false;
  if(!SaveExportReceipt(Output/TEXT("rejected.receipt.json"),Staged,Failure))return false;
  FString ReceiptText;TSharedPtr<FJsonObject> ReceiptJson;
  if(!FFileHelper::LoadFileToString(ReceiptText,*(Output/TEXT("rejected.receipt.json")))||!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(ReceiptText),ReceiptJson)||!ReceiptJson)return false;
  if(ReceiptJson->GetObjectField(TEXT("cooker"))->GetStringField(TEXT("stderr"))!=Staged.Cooker.Stderr||ReceiptJson->GetBoolField(TEXT("published")))return false;
  // Actual Adobe cooker with a tiny deadline; no GUI fallback or unrelated PID.
  FExportReceipt Timed;
  if(StageExport(Fixture/TEXT("gray/mask.sbs"),SavedRoot,Profile,AbsentAllowlist,Output/TEXT("timeout-stage"),{256,256,false},0.001,Timed))return false;
  if(Timed.Failure.Code!=TEXT("CLI_TIMEOUT")||!Timed.Cooker.TimedOut||!Timed.Cooker.ProcessId||!Timed.Cooker.ProcessStopped||Timed.Validated||Timed.Published)return false;
  if(!SaveExportReceipt(Output/TEXT("timeout.receipt.json"),Timed,Failure))return false;
  FProcessReceipt MissingProcess;
  if(RunCLI(Output/TEXT("missing-cooker.exe"),TEXT(""),Output,1,MissingProcess,Failure)||Failure.Code!=TEXT("CLI_START_FAILED")||MissingProcess.ProcessId)return false;
  return true;
 });
 ADD_LATENT_AUTOMATION_COMMAND(FWaitSourceArtNativeCLI(this,MoveTemp(Work)));
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSourceArtAutoReimportInventoryTest,"VFXForge.Persistence.SourceArtAutoReimportInventory",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSourceArtAutoReimportInventoryTest::RunTest(const FString&)
{
 if(!FPaths::ProjectDir().Contains(TEXT("VFXForgeBlueprint_UE583_20261009"))){AddError(TEXT("Runtime inventory restricted to isolated lab subtree"));return false;}
 const auto* Settings=GetDefault<UEditorLoadingSavingSettings>();auto Json=MakeShared<FJsonObject>();
 Json->SetStringField(TEXT("engine"),FEngineVersion::Current().ToString());Json->SetStringField(TEXT("project"),FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()));Json->SetStringField(TEXT("utc"),FDateTime::UtcNow().ToIso8601());
 Json->SetBoolField(TEXT("unattended"),FApp::IsUnattended());Json->SetBoolField(TEXT("monitor_content_directories"),Settings->bMonitorContentDirectories);Json->SetBoolField(TEXT("auto_create_assets"),Settings->bAutoCreateAssets);Json->SetBoolField(TEXT("preferences_changed"),false);
 TArray<TSharedPtr<FJsonValue>> Factories,Monitors,Plugins;int32 SourceFactories=0,Managers=0;
 for(TObjectIterator<UClass> It;It;++It)if(It->IsChildOf(UFactory::StaticClass())&&!It->HasAnyClassFlags(CLASS_Abstract))
 {
  const auto* Factory=Cast<UFactory>(It->GetDefaultObject());if(!Factory||!Factory->bEditorImport)continue;
  for(const FString& Format:Factory->Formats)
  {
   FString Extension,Description;if(!Format.Split(TEXT(";"),&Extension,&Description))continue;
   if(Extension.Equals(TEXT("sbs"),ESearchCase::IgnoreCase)||Extension.Equals(TEXT("sbsar"),ESearchCase::IgnoreCase)||Extension.Equals(TEXT("png"),ESearchCase::IgnoreCase))
   {
    auto Entry=MakeShared<FJsonObject>();Entry->SetStringField(TEXT("class"),It->GetPathName());Entry->SetStringField(TEXT("format"),Format);Factories.Add(MakeShared<FJsonValueObject>(Entry));
    if(!Extension.Equals(TEXT("png"),ESearchCase::IgnoreCase))++SourceFactories;
   }
  }
 }
 for(TObjectIterator<UAutoReimportManager> It;It;++It)if(!It->HasAnyFlags(RF_ClassDefaultObject))
 {
  ++Managers;for(const auto& Directory:It->GetMonitoredDirectories()){auto Entry=MakeShared<FJsonObject>();Entry->SetStringField(TEXT("manager"),It->GetPathName());Entry->SetStringField(TEXT("path"),Directory.Path);Entry->SetStringField(TEXT("mount"),Directory.MountPoint);Monitors.Add(MakeShared<FJsonValueObject>(Entry));}
 }
 for(const auto& Plugin:IPluginManager::Get().GetEnabledPlugins())if(Plugin->GetName().Contains(TEXT("Substance"),ESearchCase::IgnoreCase)){auto Entry=MakeShared<FJsonObject>();Entry->SetStringField(TEXT("name"),Plugin->GetName());Entry->SetStringField(TEXT("descriptor"),Plugin->GetDescriptorFileName());Plugins.Add(MakeShared<FJsonValueObject>(Entry));}
 Json->SetArrayField(TEXT("declared_import_formats"),Factories);Json->SetArrayField(TEXT("native_monitors"),Monitors);Json->SetNumberField(TEXT("live_manager_count"),Managers);Json->SetArrayField(TEXT("enabled_substance_plugins"),Plugins);
 Json->SetNumberField(TEXT("sbs_sbsar_factory_format_count"),SourceFactories);Json->SetBoolField(TEXT("substance_enabled_case_verified"),false);Json->SetBoolField(TEXT("no_auto_created_assets_verified"),false);
 Json->SetStringField(TEXT("scope"),TEXT("Read-only runtime declarations/monitors, not actual import eligibility, wildcard coverage or an interactive no-auto-create experiment."));
 FString Text;const FString File=FPaths::ProjectSavedDir()/TEXT("ForgeSourceArtDiagnostics")/(FGuid::NewGuid().ToString(EGuidFormats::Digits)+TEXT(".json"));
 IFileManager::Get().MakeDirectory(*FPaths::GetPath(File),true);
 if(!FJsonSerializer::Serialize(Json,TJsonWriterFactory<>::Create(&Text))||!FFileHelper::SaveStringToFile(Text,*File)){AddError(TEXT("Runtime inventory evidence save failed"));return false;}
 AddInfo(TEXT("Native Auto Reimport inventory: ")+File);
 if(!SourceFactories||Plugins.IsEmpty())AddWarning(TEXT("Substance-enabled acceptance unavailable in this runtime; inventory success is NOT that acceptance"));
 if(!Managers)AddWarning(TEXT("No live native monitor manager found; monitoring coverage unknown"));
 return true;
}
#endif
