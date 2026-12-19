#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "VFXForgeReviewDefaultRecovery.h"
#include "UObject/StrongObjectPtr.h"
#include "NiagaraSystemFactoryNew.h"
#include "VFXForgeNiagaraUserParameterOperations.h"
#include "VFXForgeVFXReviewToolset.h"
#include "NiagaraComponent.h"
#include "Misc/Paths.h"
#include "Misc/PackageName.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "UObject/SavePackage.h"
#include "SourceArt/VFXForgeSourceArtJobs.h"
#include "Windows/WindowsHWrapper.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReviewDefaultRecoveryTest,"VFXForge.ReviewLab.DefaultRecoveryContract",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReviewDefaultRecoveryTest::RunTest(const FString&)
{
 using namespace VFXForgeReviewDefaultRecovery;
 TStrongObjectPtr<UPackage> Package(CreatePackage(*(TEXT("/Game/ReviewRecovery_")+FGuid::NewGuid().ToString(EGuidFormats::Digits))));
 TStrongObjectPtr<UNiagaraSystem> System(NewObject<UNiagaraSystem>(Package.Get(),TEXT("Fixture")));
 auto& Store=System->GetExposedParameters();TArray<FItem> Requests;
 for(int32 I=0;I<3;++I){FItem R;R.Name=FString::Printf(TEXT("User.Value%d"),I);R.Type=TEXT("float");Requests.Add(R);const FNiagaraVariable V(FNiagaraTypeDefinition::GetFloatDef(),FName(*R.Name));Store.AddParameter(V);float Value=float(I+1);Store.SetParameterData(reinterpret_cast<uint8*>(&Value),V,false);}
 Package->SetDirtyFlag(false);FCheckpoint Snapshot;FString Error;TestTrue(TEXT("Exact default snapshot"),Capture(*System.Get(),Requests,Snapshot,Error));
 auto ChangeAll=[&](){for(const auto& Item:Snapshot.Items){float Changed=99;Store.SetParameterData(reinterpret_cast<uint8*>(&Changed),Item.Variable,false);}Package->SetDirtyFlag(true);};
 int32 Calls=0;int32 FailAt=INDEX_NONE;bool Lie=false,CorruptEarlier=false;
 auto Writer=[&](const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& Receipt)
 {
  ++Calls;const FString Name=Input->GetStringField(TEXT("param_name"));Receipt=MakeShared<FJsonObject>();
  if(Calls==FailAt){Receipt->SetBoolField(TEXT("success"),false);Receipt->SetStringField(TEXT("error_code"),TEXT("INJECTED_RESTORE_FAILURE"));return false;}
  if(!Lie){TArray<uint8> Bytes;FString Detail;VFXForgeNiagaraValueCodec::EncodeValue(FNiagaraTypeDefinition::GetFloatDef(),Input->TryGetField(TEXT("value")),Bytes,Detail);Store.SetParameterData(Bytes.GetData(),FNiagaraVariableBase(FNiagaraTypeDefinition::GetFloatDef(),FName(*Name)),false);}
  if(CorruptEarlier&&Calls==3){float Bad=99;Store.SetParameterData(reinterpret_cast<uint8*>(&Bad),Snapshot.Items[2].Variable,false);}
  Receipt->SetBoolField(TEXT("success"),true);return true;
 };
 TSharedPtr<FJsonObject> Out;ChangeAll();TestTrue(TEXT("All exact bytes recovered"),Restore(*System.Get(),Snapshot,Writer,Out));TestEqual(TEXT("Every writer attempted"),Calls,3);TestFalse(TEXT("Original clean flag restored only on success"),Package->IsDirty());TestFalse(TEXT("No disk restoration claim"),Out->GetBoolField(TEXT("disk_restoration_verified")));
 ChangeAll();Calls=0;TestTrue(TEXT("Memory restored when disk outcome unknown"),Restore(*System.Get(),Snapshot,Writer,Out,true));TestTrue(TEXT("Uncertain disk save keeps package dirty despite memory recovery"),Package->IsDirty());
 ChangeAll();Calls=0;FailAt=2;TestFalse(TEXT("One writer failure refuses recovery"),Restore(*System.Get(),Snapshot,Writer,Out));TestEqual(TEXT("Failure does not skip later restoration"),Calls,3);TestTrue(TEXT("Failed recovery stays dirty"),Package->IsDirty());TestFalse(TEXT("Failure receipt not success"),Out->GetBoolField(TEXT("rollback_succeeded")));TestEqual(TEXT("All receipts retained"),Out->GetArrayField(TEXT("parameter_recovery")).Num(),3);
 ChangeAll();Calls=0;FailAt=INDEX_NONE;Lie=true;TestFalse(TEXT("Writer success without native readback is rejected"),Restore(*System.Get(),Snapshot,Writer,Out));TestTrue(TEXT("Readback mismatch stays dirty"),Package->IsDirty());Lie=false;
 ChangeAll();Calls=0;CorruptEarlier=true;TestFalse(TEXT("Later writer corrupting earlier restored value is detected"),Restore(*System.Get(),Snapshot,Writer,Out));CorruptEarlier=false;TestEqual(TEXT("Final readback covers all defaults"),Out->GetArrayField(TEXT("final_default_readback")).Num(),3);
 ChangeAll();Store.RemoveParameter(Snapshot.Items[1].Variable);Calls=0;TestFalse(TEXT("Missing exact parameter fails closed"),Restore(*System.Get(),Snapshot,Writer,Out));TestEqual(TEXT("Other existing parameters still attempted"),Calls,2);
 auto Wrong=Snapshot;Wrong.Path=TEXT("/Game/NotThisAsset.Asset");Calls=0;Package->SetDirtyFlag(false);TestFalse(TEXT("Changed asset identity refused"),Restore(*System.Get(),Wrong,Writer,Out));TestEqual(TEXT("No writes to wrong identity"),Calls,0);TestFalse(TEXT("Wrong identity does not dirty unrelated target"),Package->IsDirty());
 Requests[0].Type=TEXT("texture");FCheckpoint Unsupported;TestFalse(TEXT("Unsupported snapshot refuses before write"),Capture(*System.Get(),Requests,Unsupported,Error));
 // This fixture uses an injected writer with actual native store bytes. Production
 // SetUserParameterDefault compile/save and full commit integration remain separate.
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReviewDefaultRecoveryNativeTest,"VFXForge.ReviewLab.DefaultRecoveryNativeWriter",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReviewDefaultRecoveryNativeTest::RunTest(const FString&)
{
 using namespace VFXForgeReviewDefaultRecovery;
 TStrongObjectPtr<UPackage> Package(CreatePackage(*(TEXT("/Game/ReviewRecoveryNative_")+FGuid::NewGuid().ToString(EGuidFormats::Digits))));
 TStrongObjectPtr<UNiagaraSystem> System(NewObject<UNiagaraSystem>(Package.Get(),TEXT("Fixture"),RF_Public|RF_Standalone));
 UNiagaraSystemFactoryNew::InitializeSystem(System.Get(),true);
 const FNiagaraVariable Variable(FNiagaraTypeDefinition::GetFloatDef(),TEXT("User.RecoveryProbe"));auto& Store=System->GetExposedParameters();Store.AddParameter(Variable);float Original=3.5f;Store.SetParameterData(reinterpret_cast<uint8*>(&Original),Variable,false);
 System->RequestCompile(false);System->WaitForCompilationComplete(false,false);Package->SetDirtyFlag(false);
 FItem Request;Request.Name=TEXT("User.RecoveryProbe");Request.Type=TEXT("float");FCheckpoint Snapshot;FString Error;
 if(!TestTrue(TEXT("Capture actual system default"),Capture(*System.Get(),{Request},Snapshot,Error)))return false;
 auto Input=MakeShared<FJsonObject>();Input->SetStringField(TEXT("asset_path"),System->GetPathName());Input->SetStringField(TEXT("param_name"),Request.Name);Input->SetStringField(TEXT("param_type"),Request.Type);Input->SetNumberField(TEXT("value"),99);Input->SetBoolField(TEXT("save_asset"),false);TSharedPtr<FJsonObject> Changed;
 if(!TestTrue(TEXT("Production default writer changes RAM asset"),FVFXForgeNiagaraUserParameterOperations::SetUserParameterDefault(Input,Changed)))return false;
 TSharedPtr<FJsonObject> Recovery;
 if(!TestTrue(TEXT("Restore through production writer and compile"),Restore(*System.Get(),Snapshot,[](const TSharedPtr<FJsonObject>& RestoreInput,TSharedPtr<FJsonObject>& Receipt){return FVFXForgeNiagaraUserParameterOperations::SetUserParameterDefault(RestoreInput,Receipt);},Recovery)))return false;
 const auto* Actual=Store.GetParameterData(Variable);TestTrue(TEXT("Native original default bytes restored"),Actual&&FMemory::Memcmp(Actual,&Original,sizeof(Original))==0);TestFalse(TEXT("Original clean state restored"),Package->IsDirty());TestFalse(TEXT("Compilation no longer pending"),System->HasOutstandingCompilationRequests());
 TestFalse(TEXT("No disk/whole-asset restoration certificate"),Recovery->GetBoolField(TEXT("full_asset_state_restored")));
 System->ClearFlags(RF_Public|RF_Standalone);return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReviewPreviewCommitFaultTest,"VFXForge.ReviewLab.PreviewCommitRecoveryIntegration",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReviewPreviewCommitFaultTest::RunTest(const FString&)
{
 TStrongObjectPtr<UPackage> Package(CreatePackage(*(TEXT("/Game/ReviewCommitNative_")+FGuid::NewGuid().ToString(EGuidFormats::Digits))));
 TStrongObjectPtr<UNiagaraSystem> System(NewObject<UNiagaraSystem>(Package.Get(),TEXT("Fixture"),RF_Public|RF_Standalone));UNiagaraSystemFactoryNew::InitializeSystem(System.Get(),true);
 auto& Store=System->GetExposedParameters();const FNiagaraVariable A(FNiagaraTypeDefinition::GetFloatDef(),TEXT("User.A")),B(FNiagaraTypeDefinition::GetFloatDef(),TEXT("User.B"));Store.AddParameter(A);Store.AddParameter(B);
 auto Reset=[&](){float X=1,Y=2;Store.SetParameterData(reinterpret_cast<uint8*>(&X),A,false);Store.SetParameterData(reinterpret_cast<uint8*>(&Y),B,false);Package->SetDirtyFlag(false);};Reset();System->RequestCompile(false);System->WaitForCompilationComplete(false,false);Package->SetDirtyFlag(false);
 TStrongObjectPtr<UNiagaraComponent> Component(NewObject<UNiagaraComponent>());Component->SetAsset(System.Get());Component->SetVariableFloat(TEXT("User.A"),1);Component->SetVariableFloat(TEXT("User.B"),2);
 FVFXForgeVFXReviewToolset Review;FString Id;TSharedPtr<FJsonObject> Result;if(!TestTrue(TEXT("Native fixture session created without UI/MCP scope forging"),Review.BeginPreviewTuningForTests(*Component.Get(),Id,Result)))return false;
 Component->SetVariableFloat(TEXT("User.A"),99);Component->SetVariableFloat(TEXT("User.B"),88);
 auto Input=MakeShared<FJsonObject>();Input->SetStringField(TEXT("tuning_session_id"),Id);Input->SetBoolField(TEXT("save_asset"),false);
 auto Original=[&](){float X=0,Y=0;const uint8* PX=Store.GetParameterData(A),*PY=Store.GetParameterData(B);if(!PX||!PY)return false;FMemory::Memcpy(&X,PX,4);FMemory::Memcpy(&Y,PY,4);return X==1&&Y==2;};
 Review.InjectPreviewCommitFailureForTests(1,INDEX_NONE,false);
 TestFalse(TEXT("Second write failure refuses commit after actual first write"),Review.CommitPreviewTuningForTests(Input,Result));TestEqual(TEXT("Existing commit error code preserved"),Result->GetStringField(TEXT("error_code")),FString(TEXT("COMMIT_FAILED")));TestTrue(TEXT("Actual earlier defaults restored"),Original());TestTrue(TEXT("Recovery verified"),Result->GetBoolField(TEXT("rollback_succeeded")));TestFalse(TEXT("Original clean state restored"),Package->IsDirty());
 Reset();Review.InjectPreviewCommitFailureForTests(1,1,false);
 TestFalse(TEXT("Recovery failure never succeeds"),Review.CommitPreviewTuningForTests(Input,Result));TestFalse(TEXT("Failure explicitly reported"),Result->GetBoolField(TEXT("rollback_succeeded")));TestTrue(TEXT("Failure kept dirty"),Package->IsDirty());TestFalse(TEXT("Partially restored defaults not called fully restored"),Original());
 Reset();Review.InjectPreviewCommitFailureForTests(INDEX_NONE,INDEX_NONE,true);Input->SetBoolField(TEXT("save_asset"),true);
 TestFalse(TEXT("Injected save branch failure refuses commit"),Review.CommitPreviewTuningForTests(Input,Result));TestEqual(TEXT("Existing save error retained"),Result->GetStringField(TEXT("error_code")),FString(TEXT("SAVE_FAILED")));TestTrue(TEXT("Save failure memory restored"),Original());TestTrue(TEXT("Unknown disk state stays dirty"),Package->IsDirty());TestFalse(TEXT("No disk restoration certificate"),Result->GetBoolField(TEXT("disk_restoration_verified")));
 Reset();Review.InjectPreviewCommitFailureForTests(INDEX_NONE,INDEX_NONE,false);Input->SetBoolField(TEXT("save_asset"),false);
 TestTrue(TEXT("Normal full handler commit still works"),Review.CommitPreviewTuningForTests(Input,Result));TestFalse(TEXT("No unconditional rollback guarantee"),Result->GetBoolField(TEXT("rollback_guarantee")));
 TStrongObjectPtr<UNiagaraSystem> Other(NewObject<UNiagaraSystem>());Component->SetAsset(Other.Get());
 TestFalse(TEXT("Changed component asset refuses before source write"),Review.CommitPreviewTuningForTests(Input,Result));TestEqual(TEXT("Stale identity explicit"),Result->GetStringField(TEXT("error_code")),FString(TEXT("STALE_TUNING_SESSION")));
 System->ClearFlags(RF_Public|RF_Standalone);
 AddInfo(TEXT("Native handler fault injection with actual default writer/compile. Save failure injected before I/O; no real disk failure or MCP/UI acceptance claimed."));return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReviewPreviewCommitDiskFaultTest,"VFXForge.ReviewLab.PreviewCommitLockedPackage",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReviewPreviewCommitDiskFaultTest::RunTest(const FString&)
{
 if(!FParse::Param(FCommandLine::Get(),TEXT("ForgeReviewCommitDiskFault"))){AddInfo(TEXT("Disk fault fixture not requested; no disk-save acceptance claimed."));return true;}
 if(!IFileManager::Get().FileExists(*(FPaths::ProjectDir()/TEXT(".vfxforge-isolated-upgrade")))){AddError(TEXT("Isolated lab marker required"));return false;}
 const FString PackagePath=TEXT("/Game/VFXForge/Tests/ReviewCommitDisk_")+FGuid::NewGuid().ToString(EGuidFormats::Digits)+TEXT("/Fixture");
 TStrongObjectPtr<UPackage> Package(CreatePackage(*PackagePath));
 TStrongObjectPtr<UNiagaraSystem> System(NewObject<UNiagaraSystem>(Package.Get(),TEXT("Fixture"),RF_Public|RF_Standalone));UNiagaraSystemFactoryNew::InitializeSystem(System.Get(),true);
 const FNiagaraVariable Variable(FNiagaraTypeDefinition::GetFloatDef(),TEXT("User.DiskProbe"));auto& Store=System->GetExposedParameters();Store.AddParameter(Variable);float Original=3.5f;Store.SetParameterData(reinterpret_cast<uint8*>(&Original),Variable,false);
 System->RequestCompile(false);System->WaitForCompilationComplete(false,false);
 const FString AssetFile=FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(PackagePath,FPackageName::GetAssetPackageExtension()));
 FSavePackageArgs Args;Args.TopLevelFlags=RF_Public|RF_Standalone;Args.SaveFlags=SAVE_NoError;
 if(!TestTrue(TEXT("Fresh owned baseline saved"),UPackage::SavePackage(Package.Get(),System.Get(),*AssetFile,Args)))return false;
 FString Before;VFXForgeSourceArt::FFailure HashError;
 if(!TestTrue(TEXT("Baseline hash readable"),VFXForgeSourceArt::HashFile(AssetFile,Before,HashError)))return false;
 Package->SetDirtyFlag(false);
 TStrongObjectPtr<UNiagaraComponent> Component(NewObject<UNiagaraComponent>());Component->SetAsset(System.Get());Component->SetVariableFloat(TEXT("User.DiskProbe"),Original);
 FVFXForgeVFXReviewToolset Review;FString Id;TSharedPtr<FJsonObject> Result;
 if(!TestTrue(TEXT("Actual preview tuning snapshot"),Review.BeginPreviewTuningForTests(*Component.Get(),Id,Result)))return false;
 Component->SetVariableFloat(TEXT("User.DiskProbe"),99);
 auto Input=MakeShared<FJsonObject>();Input->SetStringField(TEXT("tuning_session_id"),Id);Input->SetBoolField(TEXT("save_asset"),true);
 // Allow reads but deny replacement of this exact newly created test package.
 HANDLE Denial=CreateFileW(*AssetFile,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
 if(Denial==INVALID_HANDLE_VALUE){AddError(TEXT("Owned package denial handle unavailable"));return false;}
 // MoveFile emits once; saving emits through LogSavePackage and EditorErrors.
 // Matching expected errors are downgraded in the raw log by Automation, so
 // consult the report too. Do not suppress retry warnings or unrelated errors.
 AddExpectedError(TEXT("Error moving file '")+AssetFile+TEXT("' to '"),EAutomationExpectedErrorFlags::Contains,1);
 AddExpectedError(TEXT("Error saving '")+AssetFile+TEXT("'"),EAutomationExpectedErrorFlags::Contains,2);
 const bool Committed=Review.CommitPreviewTuningForTests(Input,Result);
 CloseHandle(Denial);
 TestFalse(TEXT("Actual native disk denial refuses commit"),Committed);
 if(!Result.IsValid()){AddError(TEXT("Save failure receipt missing"));return false;}
 TestEqual(TEXT("Native save error code retained"),Result->GetStringField(TEXT("error_code")),FString(TEXT("SAVE_FAILED")));
 TestTrue(TEXT("Memory recovery verified"),Result->GetBoolField(TEXT("rollback_succeeded")));
 const uint8* Data=Store.GetParameterData(Variable);TestTrue(TEXT("Native original bytes restored"),Data&&FMemory::Memcmp(Data,&Original,sizeof(Original))==0);
 TestTrue(TEXT("Disk uncertainty remains dirty"),Package->IsDirty());TestFalse(TEXT("No disk restoration certificate"),Result->GetBoolField(TEXT("disk_restoration_verified")));
 FString After;TestTrue(TEXT("Disk baseline remains readable"),VFXForgeSourceArt::HashFile(AssetFile,After,HashError));TestEqual(TEXT("Denied save preserves disk SHA256"),After,Before);
 // A retry is explicit, after releasing only our own handle; not automatic recovery.
 TestTrue(TEXT("Explicit retry after unlock saves successfully"),Review.CommitPreviewTuningForTests(Input,Result));
 TestFalse(TEXT("Successful save clears dirty state"),Package->IsDirty());
 FString Saved;TestTrue(TEXT("Saved candidate hash readable"),VFXForgeSourceArt::HashFile(AssetFile,Saved,HashError));TestNotEqual(TEXT("Retry writes changed candidate"),Saved,Before);
 AddInfo(FString::Printf(TEXT("Real native save fault fixture retained: %s; baseline SHA256=%s; saved SHA256=%s. No user asset or MCP/UI acceptance."),*AssetFile,*Before,*Saved));
 return true;
}
#endif
