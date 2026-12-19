#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "VFXForgeReviewPackageCheckpoint.h"
#include "SourceArt/VFXForgeSourceArtGate.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraSystem.h"
#include "NiagaraScript.h"
#include "Windows/WindowsHWrapper.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/SavePackage.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/FileHelper.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "VFXForgeToolRegistry.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReviewPackageCheckpointTest,"VFXForge.ReviewLab.PackageCheckpointContract",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReviewPackageCheckpointTest::RunTest(const FString&)
{
 using namespace VFXForgeReviewPackageCheckpoint;
 if(!FParse::Param(FCommandLine::Get(),TEXT("ForgeReviewCheckpointFixture"))){AddInfo(TEXT("Checkpoint disk fixture not requested; no checkpoint acceptance claimed."));return true;}
 if(!IFileManager::Get().FileExists(*(FPaths::ProjectDir()/TEXT(".vfxforge-isolated-upgrade")))){AddError(TEXT("Isolated lab marker required"));return false;}
 const FString PackageName=TEXT("/Game/VFXForge/Tests/ReviewCheckpoint_")+FGuid::NewGuid().ToString(EGuidFormats::Digits)+TEXT("/Fixture");
 TStrongObjectPtr<UPackage> Package(CreatePackage(*PackageName));TStrongObjectPtr<UNiagaraSystem> System(NewObject<UNiagaraSystem>(Package.Get(),TEXT("Fixture"),RF_Public|RF_Standalone));UNiagaraSystemFactoryNew::InitializeSystem(System.Get(),true);
 const FNiagaraVariable Variable(FNiagaraTypeDefinition::GetFloatDef(),TEXT("User.CheckpointProbe"));auto& Store=System->GetExposedParameters();Store.AddParameter(Variable);float Original=1;Store.SetParameterData(reinterpret_cast<uint8*>(&Original),Variable,false);
 System->RequestCompile(false);System->WaitForCompilationComplete(false,false);Package->SetDirtyFlag(false);TSharedPtr<FJsonObject> Result;
 TestFalse(TEXT("Unsaved RAM package refused"),Create(*System.Get(),Result));TestEqual(TEXT("Unsaved reason"),Result->GetStringField(TEXT("error_code")),FString(TEXT("REVIEW_CHECKPOINT_SOURCE_MISSING")));
 const FString File=FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(PackageName,FPackageName::GetAssetPackageExtension()));FSavePackageArgs Args;Args.TopLevelFlags=RF_Public|RF_Standalone;Args.SaveFlags=SAVE_NoError;
 if(!TestTrue(TEXT("Owned native baseline saved"),UPackage::SavePackage(Package.Get(),System.Get(),*File,Args)))return false;
 Package->SetDirtyFlag(true);TestFalse(TEXT("Dirty RAM not called a saved checkpoint"),Create(*System.Get(),Result));TestEqual(TEXT("Dirty reason explicit"),Result->GetStringField(TEXT("error_code")),FString(TEXT("REVIEW_CHECKPOINT_DIRTY")));Package->SetDirtyFlag(false);
 if(!TestTrue(TEXT("Native saved package checkpoint"),Create(*System.Get(),Result)))return false;
 const FString Id=Result->GetStringField(TEXT("checkpoint_id")),Directory=Result->GetStringField(TEXT("checkpoint_directory")),Baseline=Result->GetStringField(TEXT("baseline_sha256"));
 TestTrue(TEXT("Backup outside Content"),FPaths::IsUnderDirectory(Directory,FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir())));TestFalse(TEXT("No source save"),Result->GetBoolField(TEXT("source_written")));TestTrue(TEXT("Restoration requires unloaded package"),Result->GetBoolField(TEXT("restore_requires_unloaded_package")));TestFalse(TEXT("Checkpoint preserves clean state"),Package->IsDirty());
 TestTrue(TEXT("Receipt rediscovered from disk by ID"),Inspect(Id,Result));TestTrue(TEXT("Backup exact hash verified"),Result->GetBoolField(TEXT("backup_hash_verified")));TestTrue(TEXT("Initial disk matches baseline"),Result->GetBoolField(TEXT("disk_matches_baseline")));TestTrue(TEXT("Loaded target reported"),Result->GetBoolField(TEXT("package_loaded")));
 float Changed=99;Store.SetParameterData(reinterpret_cast<uint8*>(&Changed),Variable,false);Package->SetDirtyFlag(true);
 TestTrue(TEXT("Owned changed source deliberately saved"),UPackage::SavePackage(Package.Get(),System.Get(),*File,Args));
 TestTrue(TEXT("Changed disk source still inspectable"),Inspect(Id,Result));TestFalse(TEXT("Disk changed since baseline"),Result->GetBoolField(TEXT("disk_matches_baseline")));TestEqual(TEXT("Baseline stays immutable"),Result->GetStringField(TEXT("baseline_sha256")),Baseline);
 const FString Backup=Directory/TEXT("package.before");TArray<uint8> Bytes;TestTrue(TEXT("Owned backup bytes readable"),FFileHelper::LoadFileToArray(Bytes,*Backup));
 TestTrue(TEXT("Tamper owned fixture backup"),FFileHelper::SaveStringToFile(TEXT("owned checkpoint tamper"),*Backup));TestFalse(TEXT("Tampered backup refused"),Inspect(Id,Result));TestEqual(TEXT("Tamper reason"),Result->GetStringField(TEXT("error_code")),FString(TEXT("REVIEW_CHECKPOINT_BACKUP_CHANGED")));
 TestTrue(TEXT("Restore test evidence bytes only, not source"),FFileHelper::SaveArrayToFile(Bytes,*Backup));TestTrue(TEXT("Restored fixture evidence verified"),Inspect(Id,Result));
 TestFalse(TEXT("Traversal refused"),Inspect(TEXT("../not-a-checkpoint"),Result));TestFalse(TEXT("Unknown ID refused"),Inspect(FGuid::NewGuid().ToString(EGuidFormats::Digits),Result));
 FString Current;VFXForgeSourceArt::FFailure Error;TestTrue(TEXT("Current source hash readable"),VFXForgeSourceArt::HashFile(File,Current,Error));TestNotEqual(TEXT("Inspection does not restore current source"),Current,Baseline);
 TestFalse(TEXT("Restore requires confirmation"),Restore(Id,Current,false,Result));TestEqual(TEXT("Confirmation refusal"),Result->GetStringField(TEXT("error_code")),FString(TEXT("REVIEW_CHECKPOINT_CONFIRMATION_REQUIRED")));
 TestFalse(TEXT("Loaded source never overwritten by raw recovery"),Restore(Id,Current,true,Result));TestEqual(TEXT("Loaded package refusal"),Result->GetStringField(TEXT("error_code")),FString(TEXT("REVIEW_CHECKPOINT_PACKAGE_LOADED")));
 TestFalse(TEXT("Changed inspected identity refuses"),Restore(Id,Current,true,Result,TEXT("/Game/NotThisAsset.NotThisAsset"),Baseline));TestEqual(TEXT("Identity refusal explicit"),Result->GetStringField(TEXT("error_code")),FString(TEXT("REVIEW_CHECKPOINT_IDENTITY_CHANGED")));
 FString Still;TestTrue(TEXT("Loaded refusal source hash readable"),VFXForgeSourceArt::HashFile(File,Still,Error));TestEqual(TEXT("Loaded refusal preserves disk"),Still,Current);
 AddInfo(FString::Printf(TEXT("Owned checkpoint retained %s; checkpoint_id=%s; asset %s; baseline %s current %s. Loaded recovery refused; separate fresh-Editor recovery test required. No MCP/dependency claim."),*Directory,*Id,*File,*Baseline,*Current));return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReviewPackageRestoreTest,"VFXForge.ReviewLab.PackageCheckpointRestore",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReviewPackageRestoreTest::RunTest(const FString&)
{
 using namespace VFXForgeReviewPackageCheckpoint;
 FString Id;if(!FParse::Value(FCommandLine::Get(),TEXT("ForgeReviewCheckpointRestoreId="),Id)){AddInfo(TEXT("No prior owned checkpoint supplied; fresh-Editor restore not accepted by this execution."));return true;}
 if(!IFileManager::Get().FileExists(*(FPaths::ProjectDir()/TEXT(".vfxforge-isolated-upgrade")))){AddError(TEXT("Isolated lab marker required"));return false;}
 TSharedPtr<FJsonObject> Result;if(!TestTrue(TEXT("Restart rediscovery by ID"),Inspect(Id,Result)))return false;
 const FString PackageName=Result->GetStringField(TEXT("package_name")),Path=Result->GetStringField(TEXT("asset_path")),Current=Result->GetStringField(TEXT("current_sha256"));
 if(!PackageName.StartsWith(TEXT("/Game/VFXForge/Tests/ReviewCheckpoint_"))||Result->GetBoolField(TEXT("package_loaded"))){AddError(TEXT("Owned checkpoint fixture must not already be loaded; no recovery attempted."));return false;}
 TestFalse(TEXT("Stale disk checkpoint refuses before write"),Restore(Id,TEXT("wrong-current-hash"),true,Result));TestEqual(TEXT("Stale reason"),Result->GetStringField(TEXT("error_code")),FString(TEXT("REVIEW_CHECKPOINT_CHANGED")));
 const FString File=FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(PackageName,FPackageName::GetAssetPackageExtension()));
 HANDLE Denial=CreateFileW(*File,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
 if(Denial==INVALID_HANDLE_VALUE){AddError(TEXT("Owned checkpoint fixture denial handle unavailable"));return false;}
 const bool LockedRestore=Restore(Id,Current,true,Result);CloseHandle(Denial);
 TestFalse(TEXT("Actual locked native restore cannot succeed"),LockedRestore);TestEqual(TEXT("Filesystem refusal explicit"),Result->GetStringField(TEXT("error_code")),FString(TEXT("REVIEW_CHECKPOINT_RESTORE_FAILED")));
 TestTrue(TEXT("Failed recovery receipt persisted"),Result->GetBoolField(TEXT("recovery_receipt_saved")));TestFalse(TEXT("Readable unchanged disk is not unknown"),Result->GetBoolField(TEXT("disk_outcome_uncertain")));TestEqual(TEXT("Denied recovery preserves candidate bytes"),Result->GetStringField(TEXT("current_sha256")),Current);
 const double NativeError=Result->GetNumberField(TEXT("native_error_code"));
 TestTrue(TEXT("Native denied replacement captured without invented error"),NativeError==ERROR_ACCESS_DENIED||NativeError==ERROR_SHARING_VIOLATION);
 FString FailureText;TSharedPtr<FJsonObject> FailureReceipt;
 TestTrue(TEXT("Durable failure receipt readable"),FFileHelper::LoadFileToString(FailureText,*(Result->GetStringField(TEXT("recovery_directory"))/TEXT("receipt.json")))&&FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(FailureText),FailureReceipt));
 if(!FailureReceipt)return false;
 TestEqual(TEXT("Durable native failure matches returned evidence"),FailureReceipt->GetNumberField(TEXT("native_error_code")),NativeError);TestEqual(TEXT("Durable failure reason explicit"),FailureReceipt->GetStringField(TEXT("error_code")),FString(TEXT("REVIEW_CHECKPOINT_RESTORE_FAILED")));
 if(!TestTrue(TEXT("Fresh Editor explicitly restores baseline bytes"),Restore(Id,Current,true,Result)))return false;
 TestTrue(TEXT("Disk baseline hash verified"),Result->GetBoolField(TEXT("disk_baseline_verified")));TestFalse(TEXT("No compile claim from copying bytes"),Result->GetBoolField(TEXT("compile_verified")));TestFalse(TEXT("No external dependency restoration"),Result->GetBoolField(TEXT("dependencies_restored")));
 const FString Recovery=Result->GetStringField(TEXT("recovery_directory"));
 TStrongObjectPtr<UNiagaraSystem> System(LoadObject<UNiagaraSystem>(nullptr,*Path));if(!TestNotNull(TEXT("Restored package reloads as Niagara"),System.Get()))return false;
 TestEqual(TEXT("Object path preserved after restart/restore"),System->GetPathName(),Path);
 const FNiagaraVariable Variable(FNiagaraTypeDefinition::GetFloatDef(),TEXT("User.CheckpointProbe"));const uint8* Data=System->GetExposedParameters().GetParameterData(Variable);float Expected=1;
 TestTrue(TEXT("Native baseline default restored after reload"),Data&&FMemory::Memcmp(Data,&Expected,sizeof(Expected))==0);
 System->RequestCompile(false);System->WaitForCompilationComplete(false,false);TestFalse(TEXT("Native compile finished after reload"),System->HasOutstandingCompilationRequests());
 for(UNiagaraScript* Script:{System->GetSystemSpawnScript(),System->GetSystemUpdateScript()})
 {
  if(!TestNotNull(TEXT("Restored system script"),Script))return false;
  TestEqual(TEXT("Restored native script compile is up-to-date"),Script->GetLastCompileStatus(),ENiagaraScriptCompileStatus::NCS_UpToDate);
 }
 TestTrue(TEXT("Restored checkpoint remains inspectable"),Inspect(Id,Result));TestTrue(TEXT("Disk still baseline"),Result->GetBoolField(TEXT("disk_matches_baseline")));
 AddInfo(FString::Printf(TEXT("Real fresh-Editor native single-package restore/reload: %s; recovery journal %s. Not MCP, external dependency recovery, or visual acceptance."),*Path,*Recovery));return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReviewCheckpointToolTest,"VFXForge.ReviewLab.PackageCheckpointToolContract",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReviewCheckpointToolTest::RunTest(const FString&)
{
 FVFXForgeToolRegistry Registry;VFXForgeReviewPackageCheckpoint::RegisterTools(Registry);
 const auto Manifest=Registry.DescribeToolset(TEXT("VFXReview"));
 for(const auto& Value:Manifest->GetArrayField(TEXT("tools")))
 {
  const auto Tool=Value->AsObject();const FString Name=Tool->GetStringField(TEXT("name"));
  const bool Write=Name!=TEXT("inspect_review_asset_checkpoint");
  TestEqual(TEXT("Only inspect read-only; writers require Knowledge"),Tool->GetBoolField(TEXT("requires_knowledge_gate")),Write);
  const auto Schema=Tool->GetObjectField(TEXT("input_schema"));TestFalse(TEXT("Extra arguments not accepted"),Schema->GetBoolField(TEXT("additionalProperties")));
  TestEqual(TEXT("Analysis schema present only on writes"),Schema->GetObjectField(TEXT("properties"))->HasField(TEXT("analysis_id")),Write);
 }
 TSharedPtr<FJsonObject> Result;auto Input=MakeShared<FJsonObject>();Input->SetStringField(TEXT("system_path"),TEXT("/Game/MissingReviewFixture.Fixture"));Input->SetStringField(TEXT("analysis_id"),TEXT("not-approved"));
 TestFalse(TEXT("Unbound writer validator fails closed"),Registry.ExecuteTool(TEXT("VFXReview"),TEXT("create_review_asset_checkpoint"),Input,Result));TestEqual(TEXT("Missing bound gate refused"),Result->GetStringField(TEXT("error_code")),FString(TEXT("EDIT_GATE_UNAVAILABLE")));
 Input=MakeShared<FJsonObject>();Input->SetStringField(TEXT("checkpoint_id"),FGuid::NewGuid().ToString(EGuidFormats::Digits));
 TestFalse(TEXT("Native caller cannot fabricate authenticated MCP access"),Registry.ExecuteTool(TEXT("VFXReview"),TEXT("inspect_review_asset_checkpoint"),Input,Result));TestEqual(TEXT("Unauthenticated scope explicit"),Result->GetStringField(TEXT("error_code")),FString(TEXT("REVIEW_SCOPE_REQUIRED")));
 Input->SetBoolField(TEXT("confirm_restore_baseline"),true);TestFalse(TEXT("Unknown input refused on inspect"),Registry.ExecuteTool(TEXT("VFXReview"),TEXT("inspect_review_asset_checkpoint"),Input,Result));TestEqual(TEXT("Extra input server validation"),Result->GetStringField(TEXT("error_code")),FString(TEXT("INVALID_ARGUMENT")));
 return true;
}
#endif
