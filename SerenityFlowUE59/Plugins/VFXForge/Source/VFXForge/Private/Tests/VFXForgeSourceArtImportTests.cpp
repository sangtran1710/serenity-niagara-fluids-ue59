#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "SourceArt/VFXForgeSourceArtJobs.h"
#include "ForgeSourceLink.h"
#include "Engine/Texture2D.h"
#include "EditorFramework/AssetImportData.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/ObjectSaveContext.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "MaterialEditingLibrary.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "Windows/WindowsHWrapper.h"
#include "IImageWrapperModule.h"
#include "IImageWrapper.h"
#include "ImageCore.h"
#include "Engine/TextureRenderTarget2D.h"
#include "CanvasTypes.h"
#include "CanvasItem.h"
#include "RenderingThread.h"
#include "RHI.h"
#include "Misc/App.h"
#include "TextureCompiler.h"
#include "DeviceProfiles/DeviceProfile.h"
#include "DeviceProfiles/DeviceProfileManager.h"
using namespace VFXForgeSourceArt;
class FImportSourceArtLoop : public IAutomationLatentCommand
{
 FAutomationTestBase* Test;FString Scope,ExportId,Folder,Source;FProfile Profile;double Deadline;int32 Phase=0;bool RGBA=false;
 TStrongObjectPtr<UForgeSourceLink> Link;TStrongObjectPtr<UTexture2D> Texture;TStrongObjectPtr<UMaterial> Material;
 UMaterialExpressionTextureSample* Sample=nullptr;FString InitialPath;
public:
 FImportSourceArtLoop(FAutomationTestBase* InTest,const FString& InScope,const FString& InId,const FString& InFolder,const FString& InSource,const FProfile& InProfile,UForgeSourceLink* InLink,bool InRGBA)
 :Test(InTest),Scope(InScope),ExportId(InId),Folder(InFolder),Source(InSource),Profile(InProfile),Deadline(FPlatformTime::Seconds()+200),RGBA(InRGBA),Link(InLink){}
 bool Update() override
 {
  FExportJobStatus Export;FFailure Error;
  if(!PollExportJob(Scope,ExportId,Export,Error)){Test->AddError(Error.Code);return true;}
  if(Export.State==TEXT("running")){if(FPlatformTime::Seconds()<Deadline)return false;Test->AddError(TEXT("Confirmed export handle exceeded fixture observation deadline; do not restart"));return true;}
  if(Export.State!=TEXT("succeeded")){Test->AddError(Export.Receipt.Failure.Code+Export.Receipt.Failure.Detail);return true;}
  FImportPlan Plan;FImportReceipt Receipt;
  FJobStateReport Before;Test->TestTrue(TEXT("State before import is readable"),InspectJobState(Link.Get(),&Profile,Before,Error));Test->TestTrue(TEXT("Unimported or changed output detected"),Before.States.Contains(TEXT("output_changed")));
  if(!PreviewImport(Scope,Link.Get(),Export.ReceiptFile,Profile,Plan,Error)){Test->AddError(Error.Code+TEXT(": ")+Error.Detail);return true;}
  Test->TestEqual(TEXT("RGBA preview exposes lossy render warning, G8 does not"),Plan.RenderWarnings.Num(),RGBA?1:0);
  Test->TestFalse(TEXT("Apply without explicit approval refused"),ApplyImport(Scope,Plan.Token,Profile,Receipt));
  Test->TestEqual(TEXT("Approval refusal"),Receipt.Failure.Code,FString(TEXT("IMPORT_NOT_APPROVED")));
  Test->TestFalse(TEXT("Wrong session cannot approve"),ApproveImport(TEXT("another-fixture"),Plan.Token,Error));
  if(!ApproveImport(Scope,Plan.Token,Error)||!ApplyImport(Scope,Plan.Token,Profile,Receipt)){Test->AddError(Error.Code+Receipt.Failure.Code+Receipt.Failure.Detail);return true;}
  Test->TestEqual(TEXT("Explicit import applied"),Receipt.Status,FString(TEXT("applied")));
  Texture.Reset(LoadObject<UTexture2D>(nullptr,*Receipt.AssetPath));if(!Test->TestNotNull(TEXT("Imported texture"),Texture.Get()))return true;
  Test->TestEqual(TEXT("Native source format"),Texture->Source.GetFormat(),RGBA?TSF_BGRA8:TSF_G8);Test->TestFalse(TEXT("Linear mask"),Texture->SRGB);
  Test->TestEqual(TEXT("Compression"),Texture->CompressionSettings.GetValue(),RGBA?TC_Masks:TC_Grayscale);Test->TestEqual(TEXT("Group"),Texture->LODGroup.GetValue(),TEXTUREGROUP_Effects);Test->TestEqual(TEXT("Mip policy"),Texture->MipGenSettings.GetValue(),TMGS_FromTextureGroup);
  Test->TestTrue(TEXT("Native import data exists"),Texture->AssetImportData!=nullptr);
  const bool DirtyBefore=Texture->GetOutermost()->IsDirty();const FString IdentityBefore=Texture->Source.GetIdString();
  for(int32 Query=0;Query<12;++Query)
  {
   FJobStateReport StateReport;Test->TestTrue(TEXT("Repeated state query succeeds without registering plans"),InspectJobState(Link.Get(),&Profile,StateReport,Error));Test->TestTrue(TEXT("Imported current output is up to date"),StateReport.States.Contains(TEXT("up_to_date")));Test->TestTrue(TEXT("State comparison actually verified"),StateReport.VerifiedCurrent);
  }
  Test->TestEqual(TEXT("State reads preserve dirty flag"),Texture->GetOutermost()->IsDirty(),DirtyBefore);Test->TestEqual(TEXT("State reads preserve pixel identity"),Texture->Source.GetIdString(),IdentityBefore);
  TArray64<uint8> Pixels;Test->TestTrue(TEXT("Source pixels readable"),Texture->Source.GetMipData(Pixels,0));
  Test->TestEqual(TEXT("Exact source byte count"),Pixels.Num(),int64(256*256*(RGBA?4:1)));
  if(!RGBA&&!Pixels.IsEmpty())Test->TestEqual(TEXT("Changed source byte"),Pixels[0],uint8(Phase?191:64));
  if(RGBA&&Pixels.Num()>=4)
  {
   // The imported source must match every decoded exported byte, including
   // alpha. Decimal SBS constants alone cannot prescribe a CLI rounding mode.
   TArray<uint8> PNG;FImage Decoded;
   auto& ImageModule=FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
   if(!FFileHelper::LoadFileToArray(PNG,*Export.Receipt.PublishedImage)||!ImageModule.DecompressImage(PNG.GetData(),PNG.Num(),Decoded)){Test->AddError(TEXT("RGBA export evidence decode failed"));return true;}
   Test->TestEqual(TEXT("Export evidence native BGRA8"),Decoded.Format,ERawImageFormat::BGRA8);
   Test->TestTrue(TEXT("All imported bytes equal export, including alpha"),Decoded.RawData.Num()==Pixels.Num()&&FMemory::Memcmp(Decoded.RawData.GetData(),Pixels.GetData(),Pixels.Num())==0);
   Test->AddInfo(FString::Printf(TEXT("Decoded/imported BGRA phase %d: %u %u %u %u"),Phase,Pixels[0],Pixels[1],Pixels[2],Pixels[3]));
   const uint8 Expected[4]={uint8(Phase?32:191),uint8(Phase?64:128),uint8(Phase?191:64),uint8(Phase?32:128)};
   for(int32 Channel=0;Channel<4;++Channel)Test->TestTrue(FString::Printf(TEXT("BGRA constant quantization channel %d phase %d"),Channel,Phase),FMath::Abs(int32(Pixels[Channel])-int32(Expected[Channel]))<=1);
  }
  if(Phase==0)
  {
   FImportPlan CompressionCheckpoint;
   if(!PreviewImport(Scope,Link.Get(),Export.ReceiptFile,Profile,CompressionCheckpoint,Error)||!ApproveImport(Scope,CompressionCheckpoint.Token,Error)){Test->AddError(Error.Code+Error.Detail);return true;}
   const bool SavedCompressionNone=Texture->CompressionNone;
   // A raw field edit intentionally leaves dirty/source identity unchanged:
   // these cannot substitute for complete settings checkpoint validation.
   Texture->CompressionNone=!SavedCompressionNone;
   Test->TestFalse(TEXT("CompressionNone edit invalidates approved import checkpoint"),ApplyImport(Scope,CompressionCheckpoint.Token,Profile,Receipt));
   Test->TestEqual(TEXT("Compression override stale refusal"),Receipt.Failure.Code,FString(TEXT("IMPORT_PLAN_STALE")));
   Test->TestEqual(TEXT("Stale plan leaves intervening compression change alone"),bool(Texture->CompressionNone),!SavedCompressionNone);
   Texture->CompressionNone=SavedCompressionNone;
   InitialPath=Texture->GetPathName();
   const FString MaterialPackage=Folder/TEXT("M_Reference");Material.Reset(NewObject<UMaterial>(CreatePackage(*MaterialPackage),TEXT("M_Reference"),RF_Public|RF_Standalone));
   Sample=Cast<UMaterialExpressionTextureSample>(UMaterialEditingLibrary::CreateMaterialExpression(Material.Get(),UMaterialExpressionTextureSample::StaticClass(),0,0));if(!Sample){Test->AddError(TEXT("Reference sample unavailable"));return true;}
   Sample->Texture=Texture.Get();Sample->SamplerType=RGBA?SAMPLERTYPE_Masks:SAMPLERTYPE_LinearGrayscale;Material->SetShadingModel(MSM_Unlit);UMaterialEditingLibrary::ConnectMaterialProperty(Sample,TEXT("RGB"),MP_EmissiveColor);FAssetRegistryModule::AssetCreated(Material.Get());
   FSavePackageArgs Args;Args.TopLevelFlags=RF_Public|RF_Standalone;Args.SaveFlags=SAVE_NoError;
   Test->TestTrue(TEXT("Material reference saved"),UPackage::SavePackage(Material->GetOutermost(),Material.Get(),*FPackageName::LongPackageNameToFilename(MaterialPackage,FPackageName::GetAssetPackageExtension()),Args));
   FImportPlan Stale;Test->TestTrue(TEXT("Preview older source"),PreviewImport(Scope,Link.Get(),Export.ReceiptFile,Profile,Stale,Error));Test->TestTrue(TEXT("Approve older source"),ApproveImport(Scope,Stale.Token,Error));
   FString Text;if(!FFileHelper::LoadFileToString(Text,*Source)||!FFileHelper::SaveStringToFile(RGBA?Text.Replace(TEXT("0.25 0.5 0.75 0.5"),TEXT("0.75 0.25 0.125 0.125")):Text.Replace(TEXT("0.25"),TEXT("0.75")),*Source)){Test->AddError(TEXT("Owned source update failed"));return true;}
   FJobStateReport StaleState;Test->TestTrue(TEXT("Changed source inspection returns a limitation"),InspectJobState(Link.Get(),&Profile,StaleState,Error));Test->TestTrue(TEXT("Changed source cannot claim current"),StaleState.States.Contains(TEXT("export_stale_or_unknown"))&&!StaleState.VerifiedCurrent);
   Test->TestFalse(TEXT("Source changed invalidates old approval"),ApplyImport(Scope,Stale.Token,Profile,Receipt));Test->TestEqual(TEXT("Stale refusal"),Receipt.Failure.Code,FString(TEXT("IMPORT_PLAN_STALE")));
   FExportJobStatus Next;if(!StartExportJob(Scope,Link.Get(),Profile,90,Next,Error)){Test->AddError(Error.Code);return true;}ExportId=Next.Id;Phase=1;Deadline=FPlatformTime::Seconds()+200;return false;
  }
  Test->TestEqual(TEXT("Update keeps same texture path"),Texture->GetPathName(),InitialPath);Test->TestTrue(TEXT("Material pointer survives reimport"),Sample&&Sample->Texture==Texture.Get());Test->TestTrue(TEXT("Asset backup outside Content"),Receipt.BackupFile.Contains(TEXT("/Saved/ForgeSourceArt/")));
  // Real filesystem denial, not a simulated success/failure flag. The handle
  // permits checkpoint reads but prevents native save and disk replacement.
  Texture->Modify();Texture->PreEditChange(nullptr);Texture->MipGenSettings=TMGS_NoMipmaps;Texture->PostEditChange();
  const FString AssetFile=FPackageName::LongPackageNameToFilename(Texture->GetOutermost()->GetName(),FPackageName::GetAssetPackageExtension());
  FSavePackageArgs BaselineArgs;BaselineArgs.TopLevelFlags=RF_Public|RF_Standalone;BaselineArgs.SaveFlags=SAVE_NoError;
  if(!UPackage::SavePackage(Texture->GetOutermost(),Texture.Get(),*AssetFile,BaselineArgs)){Test->AddError(TEXT("Fault fixture baseline save failed"));return true;}
  FJobStateReport Drift;Test->TestTrue(TEXT("Saved settings drift inspect"),InspectJobState(Link.Get(),&Profile,Drift,Error));Test->TestTrue(TEXT("Mip drift detected independently of pixel data"),Drift.States.Contains(TEXT("settings_drift"))&&!Drift.States.Contains(TEXT("output_changed")));
  FImportPlan DeniedPlan;
  if(!PreviewImport(Scope,Link.Get(),Export.ReceiptFile,Profile,DeniedPlan,Error)||!ApproveImport(Scope,DeniedPlan.Token,Error)){Test->AddError(Error.Code+Error.Detail);return true;}
  Test->TestTrue(TEXT("Fault plan has explicit settings diff"),DeniedPlan.NeedsWrite&&!DeniedPlan.Reimport);
  const FString BaselineIdentity=Texture->Source.GetIdString();
  HANDLE Denial=CreateFileW(*AssetFile,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
  if(Denial==INVALID_HANDLE_VALUE){Test->AddError(TEXT("Unable to acquire owned fixture denial handle"));return true;}
  // Exactly one engine error for this unique locked fixture path is expected.
  // All receipt/state/hash assertions and unrelated errors remain failures.
  Test->AddExpectedError(TEXT("Error moving file '")+AssetFile+TEXT("' to '"),EAutomationExpectedErrorFlags::Contains,1);
  const bool Applied=ApplyImport(Scope,DeniedPlan.Token,Profile,Receipt);
  CloseHandle(Denial);
  Test->TestFalse(TEXT("Save denial never reports success"),Applied);
  Test->TestEqual(TEXT("Save denial retains native failure"),Receipt.Failure.Code,FString(TEXT("TEXTURE_SAVE_FAILED")));
  Test->TestEqual(TEXT("Failure state is explicit"),Receipt.Status,FString(TEXT("failed_after_write")));
  Test->TestTrue(TEXT("Settings and import snapshot restored in memory"),Receipt.MemoryRestored);
  Test->TestFalse(TEXT("Blocked disk replacement is not reported restored"),Receipt.DiskRestored);
  Test->TestTrue(TEXT("Recovery limitation present"),Receipt.Failure.Detail.Contains(TEXT("recovery not fully verified")));
  Test->TestEqual(TEXT("Fault restores original mip setting"),Texture->MipGenSettings.GetValue(),TMGS_NoMipmaps);
  Test->TestEqual(TEXT("Fault preserves source identity"),Texture->Source.GetIdString(),BaselineIdentity);
  Test->TestTrue(TEXT("Fault preserves material reference"),Sample&&Sample->Texture==Texture.Get());
  FString DiskAfter;Test->TestTrue(TEXT("Original file readable after failed save"),HashFile(AssetFile,DiskAfter,Error));Test->TestEqual(TEXT("Denied save left original disk bytes unchanged"),DiskAfter,DeniedPlan.DiskHash);
  Test->TestTrue(TEXT("Failure receipt persisted"),IFileManager::Get().FileExists(*Receipt.ReceiptFile));
  // A real post-save receipt denial: asset disk bytes must change before the
  // receipt is locked, otherwise this is not evidence of partial-write recovery.
  for(bool BlockRecovery:{false,true})
  {
  FImportPlan Partial;
  if(!PreviewImport(Scope,Link.Get(),Export.ReceiptFile,Profile,Partial,Error)||!ApproveImport(Scope,Partial.Token,Error)){Test->AddError(Error.Code+Error.Detail);return true;}
  const FString Backups=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("ForgeSourceArt")/Partial.Job.Id.ToString(EGuidFormats::DigitsWithHyphensLower)/TEXT("backups"));
  TArray<FString> OldReceipts;IFileManager::Get().FindFilesRecursive(OldReceipts,*Backups,TEXT("import.receipt.json"),true,false);
  HANDLE ReceiptDenial=INVALID_HANDLE_VALUE,RecoveryDenial=INVALID_HANDLE_VALUE;bool SavedChanged=false;FString LockedReceipt;
  const FDelegateHandle SavedHandle=UPackage::PackageSavedWithContextEvent.AddLambda([&](const FString& File,UPackage* Package,FObjectPostSaveContext)
  {
   if(Package!=Texture->GetOutermost()||ReceiptDenial!=INVALID_HANDLE_VALUE)return;
   FString WrittenHash;FFailure HashError;SavedChanged=HashFile(File,WrittenHash,HashError)&&WrittenHash!=Partial.DiskHash;
   TArray<FString> CurrentReceipts;IFileManager::Get().FindFilesRecursive(CurrentReceipts,*Backups,TEXT("import.receipt.json"),true,false);
   for(const FString& Candidate:CurrentReceipts)if(!OldReceipts.Contains(Candidate))
   {
    if(!LockedReceipt.IsEmpty()){Test->AddError(TEXT("Ambiguous newly created receipt in owned fault fixture"));return;}
    LockedReceipt=Candidate;
   }
   if(!LockedReceipt.IsEmpty())ReceiptDenial=CreateFileW(*LockedReceipt,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
   if(BlockRecovery)RecoveryDenial=CreateFileW(*File,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
  });
  const bool PartialApplied=ApplyImport(Scope,Partial.Token,Profile,Receipt);
  UPackage::PackageSavedWithContextEvent.Remove(SavedHandle);
  const bool Acquired=ReceiptDenial!=INVALID_HANDLE_VALUE;if(Acquired)CloseHandle(ReceiptDenial);
  const bool RecoveryAcquired=RecoveryDenial!=INVALID_HANDLE_VALUE;if(RecoveryAcquired)CloseHandle(RecoveryDenial);
  Test->TestTrue(TEXT("Fault triggered after actual changed asset disk save"),SavedChanged);
  Test->TestTrue(TEXT("New receipt acquired real write-denial handle"),Acquired);
  Test->TestFalse(TEXT("Post-save receipt failure never reports applied success"),PartialApplied);
  Test->TestEqual(TEXT("Post-save original failure retained"),Receipt.Failure.Code,FString(TEXT("IMPORT_RECEIPT_FAILED")));
  Test->TestEqual(TEXT("Partial write has failed status"),Receipt.Status,FString(TEXT("failed_after_write")));
  Test->TestTrue(TEXT("Partial write restored memory snapshot"),Receipt.MemoryRestored);
  Test->TestEqual(TEXT("Partial write reports actual disk recovery outcome"),Receipt.DiskRestored,!BlockRecovery);
  Test->TestTrue(TEXT("Failed receipt persistence disclosed"),Receipt.Failure.Detail.Contains(TEXT("failure receipt save failed")));
  FString PartialDisk;Test->TestTrue(TEXT("Post-recovery asset readable"),HashFile(AssetFile,PartialDisk,Error));
  if(BlockRecovery)
  {
   Test->TestTrue(TEXT("Post-save recovery-denial handle really acquired"),RecoveryAcquired);
   Test->TestTrue(TEXT("Failed disk recovery explicitly disclosed"),Receipt.Failure.Detail.Contains(TEXT("recovery not fully verified")));
   Test->TestTrue(TEXT("Failed recovery leaves actual changed disk bytes"),PartialDisk!=Partial.DiskHash);
   // Explicit test-owner recovery after releasing locks, using only this
   // unique fixture's verified backup. Never a production auto-recovery path.
   FString BackupHash;const FString Repair=FPaths::GetPath(Receipt.BackupFile)/TEXT("fixture-owner-restore.pending");
   if(!HashFile(Receipt.BackupFile,BackupHash,Error)||BackupHash!=Partial.DiskHash||IFileManager::Get().Copy(*Repair,*Receipt.BackupFile,false,false)!=COPY_OK||!MoveFileExW(*Repair,*AssetFile,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)||!HashFile(AssetFile,PartialDisk,Error)||PartialDisk!=Partial.DiskHash){Test->AddError(TEXT("Owned fixture manual disk recovery failed; stop, preserve exact backup: ")+Receipt.BackupFile);return true;}
   Test->AddInfo(TEXT("Owned fixture disk restored manually after recovery-denial handles released; original returned disk_restored=false was not changed"));
  }
  Test->TestEqual(TEXT("Final fixture disk SHA equals checkpoint"),PartialDisk,Partial.DiskHash);
  Test->TestEqual(TEXT("Restored memory mip setting"),Texture->MipGenSettings.GetValue(),TMGS_NoMipmaps);Test->TestEqual(TEXT("Restored source identity"),Texture->Source.GetIdString(),BaselineIdentity);Test->TestTrue(TEXT("Restored reference points to same object"),Sample&&Sample->Texture==Texture.Get());
  // The durable receipt is necessarily still checkpointed, not silently a
  // truthful failure receipt. Persist the returned diagnostic as test evidence.
  FString Durable;Test->TestTrue(TEXT("Locked receipt remains readable after release"),FFileHelper::LoadFileToString(Durable,*LockedReceipt));Test->TestTrue(TEXT("Unwritable receipt is not falsely applied"),Durable.Contains(TEXT("checkpointed"))&&!Durable.Contains(TEXT("\"status\": \"applied\"")));
  Test->AddInfo(FString::Printf(TEXT("Post-save receipt fault block_recovery=%d returned memory_restored=%d disk_restored=%d; unwritable durable receipt: %s; %s"),BlockRecovery,Receipt.MemoryRestored,Receipt.DiskRestored,*LockedReceipt,*Receipt.Failure.Detail));
  }
  // A fresh reviewed plan, not reuse of the consumed failure token.
  FImportPlan Retry;
  if(!PreviewImport(Scope,Link.Get(),Export.ReceiptFile,Profile,Retry,Error)||!ApproveImport(Scope,Retry.Token,Error)||!ApplyImport(Scope,Retry.Token,Profile,Receipt)){Test->AddError(Error.Code+Receipt.Failure.Code+Receipt.Failure.Detail);return true;}
  Test->TestEqual(TEXT("Fresh plan after releasing lock applies"),Receipt.Status,FString(TEXT("applied")));
  auto& Tools=FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
  const FString Moved=Folder/TEXT("Moved");Test->TestTrue(TEXT("Native texture move/rename"),Tools.RenameAssets({FAssetRenameData(TWeakObjectPtr<UObject>(Texture.Get()),Moved,TEXT("T_Renamed"))}));
  FImportPlan MovedPlan;if(!PreviewImport(Scope,Link.Get(),Export.ReceiptFile,Profile,MovedPlan,Error)){Test->AddError(Error.Code+Error.Detail);return true;}
  Test->TestEqual(TEXT("Job ID finds moved texture"),MovedPlan.TargetPath,Texture->GetPathName());
  for(const auto& Item:MovedPlan.Diff)Test->AddInfo(TEXT("Moved diff: ")+Item);
  // A native package move can rebase AssetImportData's relative filename. An
  // explicitly previewed path repair is allowed, but pixel reimport is not.
  Test->TestFalse(TEXT("Move alone is not a reimport"),MovedPlan.Reimport);
  if(MovedPlan.NeedsWrite)
   Test->TestTrue(TEXT("Only native source path repair justifies a write"),MovedPlan.Diff.Num()==2&&MovedPlan.Diff[1].StartsWith(TEXT("native import source path changes")));
  const FString SourceIdentity=Texture->Source.GetIdString();
  Test->TestTrue(TEXT("Approve moved plan"),ApproveImport(Scope,MovedPlan.Token,Error));Test->TestTrue(TEXT("Apply moved plan"),ApplyImport(Scope,MovedPlan.Token,Profile,Receipt));Test->TestEqual(TEXT("Moved plan status"),Receipt.Status,FString(MovedPlan.NeedsWrite?TEXT("applied"):TEXT("unchanged")));
  Test->TestEqual(TEXT("Move/path repair preserves pixel source identity"),Texture->Source.GetIdString(),SourceIdentity);
  FString ActualImport,ExpectedImport;
  Test->TestTrue(TEXT("Moved native import filename exists"),CanonicalPath(Texture->AssetImportData->GetFirstFilename(),ActualImport));Test->TestTrue(TEXT("Export exists"),CanonicalPath(Export.Receipt.PublishedImage,ExpectedImport));Test->TestEqual(TEXT("Native import path repaired to current export"),ActualImport,ExpectedImport);
  Test->TestTrue(TEXT("Material pointer survives rename"),Sample&&Sample->Texture==Texture.Get());
  FJobStateReport MovedState;Test->TestTrue(TEXT("Moved target state readable"),InspectJobState(Link.Get(),&Profile,MovedState,Error));Test->TestTrue(TEXT("Movement is reported separately from output change"),MovedState.States.Contains(TEXT("target_moved"))&&!MovedState.States.Contains(TEXT("output_changed")));
  // Temporarily hide only files created by this unique fixture, then restore
  // exact names immediately. No user file or recursive cleanup is involved.
  const FString ImageFile=Export.Receipt.PublishedImage,HiddenImage=ImageFile+TEXT(".fixture-hidden");
  if(!MoveFileExW(*ImageFile,*HiddenImage,0)){Test->AddError(TEXT("Owned image hide failed"));return true;}
  FJobStateReport MissingOutput;const bool OutputRead=InspectJobState(Link.Get(),&Profile,MissingOutput,Error);
  const bool ImageRestored=MoveFileExW(*HiddenImage,*ImageFile,0)!=0;
  Test->TestTrue(TEXT("Hidden export restored"),ImageRestored);Test->TestTrue(TEXT("Missing output reported, not current"),OutputRead&&MissingOutput.States.Contains(TEXT("output_missing"))&&!MissingOutput.VerifiedCurrent);
  if(!ImageRestored)return true;
  const FString HiddenSource=Source+TEXT(".fixture-hidden");
  if(!MoveFileExW(*Source,*HiddenSource,0)){Test->AddError(TEXT("Owned source hide failed"));return true;}
  FJobStateReport MissingSource;const bool SourceRead=InspectJobState(Link.Get(),&Profile,MissingSource,Error);
  const bool SourceRestored=MoveFileExW(*HiddenSource,*Source,0)!=0;
  Test->TestTrue(TEXT("Hidden source restored"),SourceRestored);Test->TestTrue(TEXT("Missing source reported, not current"),SourceRead&&MissingSource.States.Contains(TEXT("source_missing"))&&!MissingSource.VerifiedCurrent);
  return true;
 }
};
static bool RunImportFixture(FAutomationTestBase* Test,bool RGBA)
{
 if(!FPaths::ProjectDir().Contains(TEXT("VFXForgeBlueprint_UE583_20261009"))){Test->AddError(TEXT("Fixture restricted to lab subtree"));return false;}
 const FString Scope=RGBA?TEXT("import-rgba-fixture"):TEXT("import-fixture"),Name=TEXT("Import_")+FGuid::NewGuid().ToString(EGuidFormats::Digits),Folder=TEXT("/Game/ForgeSourceArtTests/")+Name;
 FCreatePlan Plan;FCreateReceipt Receipt;FFailure Error;
 if(!PlanCreate(Scope,Folder,Name,RGBA?TEXT("rgba8"):TEXT("grayscale8"),256,false,true,Plan,Error)||!ApplyCreate(Scope,Plan.Token,Receipt)){Test->AddError(Error.Code+Receipt.Failure.Code);return false;}
 TStrongObjectPtr<UForgeSourceLink> Link(LoadObject<UForgeSourceLink>(nullptr,*Receipt.ShortcutPath));FProfile Profile;FExportJobStatus Export;
 FJob Job;FString State;if(!Link||!ResolveLink(Link.Get(),Job,State,Error)){Test->AddError(Error.Code);return false;}
 if(RGBA)
 {
  FString Text;if(!FFileHelper::LoadFileToString(Text,*Job.Source)||!FFileHelper::SaveStringToFile(Text.Replace(TEXT("0.25 0.25 0.25 0.5"),TEXT("0.25 0.5 0.75 0.5")),*Job.Source)){Test->AddError(TEXT("RGBA fixture source setup failed"));return false;}
 }
 if(!LoadProfile(FPaths::ProjectSavedDir()/TEXT("SourceArtPreflight_20261014/p1b/toolchain.local.json"),Profile,Error)||!StartExportJob(Scope,Link.Get(),Profile,90,Export,Error)){Test->AddError(Error.Code+Error.Detail);return false;}
 ADD_LATENT_AUTOMATION_COMMAND(FImportSourceArtLoop(Test,Scope,Export.Id,Folder,Job.Source,Profile,Link.Get(),RGBA));return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSourceArtImportTest,"VFXForge.SourceArt.ImportUpdate",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSourceArtImportTest::RunTest(const FString&){return RunImportFixture(this,false);}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSourceArtImportRGBATest,"VFXForge.SourceArt.ImportUpdateRGBA",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSourceArtImportRGBATest::RunTest(const FString&){return RunImportFixture(this,true);}
class FReexportReopenedSource:public IAutomationLatentCommand
{
 FAutomationTestBase* Test;FString ExportId,OriginalTarget,OriginalPixels;FProfile Profile;double Deadline;bool ExpectedTargetMoved,OriginalCompressionNone;
 TStrongObjectPtr<UForgeSourceLink> Link;TStrongObjectPtr<UTexture2D> Texture;TStrongObjectPtr<UMaterial> Material;
public:
 FReexportReopenedSource(FAutomationTestBase* InTest,const FString& Id,const FProfile& InProfile,UForgeSourceLink* InLink,UTexture2D* InTexture,UMaterial* InMaterial,bool InExpectedTargetMoved=true):Test(InTest),ExportId(Id),OriginalTarget(InTexture->GetPathName()),OriginalPixels(InTexture->Source.GetIdString()),Profile(InProfile),Deadline(FPlatformTime::Seconds()+200),ExpectedTargetMoved(InExpectedTargetMoved),OriginalCompressionNone(InTexture->CompressionNone),Link(InLink),Texture(InTexture),Material(InMaterial){}
 bool Update() override
 {
  FExportJobStatus Status;FFailure Error;
  if(!PollExportJob(TEXT("reopen-export-fixture"),ExportId,Status,Error)){Test->AddError(Error.Code+Error.Detail);return true;}
  if(Status.State==TEXT("running")){if(FPlatformTime::Seconds()<Deadline)return false;Test->AddError(TEXT("Confirmed owned export exceeded observation deadline; inspect, do not restart"));return true;}
  if(Status.State!=TEXT("succeeded")){Test->AddError(Status.Receipt.Failure.Code+Status.Receipt.Failure.Detail);return true;}
  Test->TestTrue(TEXT("Re-export output belongs to current project"),Status.Receipt.PublishedImage.StartsWith(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir())));
  FImportPlan Plan;FImportReceipt Receipt;
  if(!PreviewImport(TEXT("reopen-export-fixture"),Link.Get(),Status.ReceiptFile,Profile,Plan,Error)){Test->AddError(Error.Code+Error.Detail);return true;}
  Test->TestEqual(TEXT("Target identity retained in copied project"),Plan.TargetPath,OriginalTarget);Test->TestEqual(TEXT("Target movement follows actual asset location, not project root"),Plan.TargetMoved,ExpectedTargetMoved);Test->TestFalse(TEXT("Same output needs no pixel reimport after clone"),Plan.Reimport);
  if(!ApproveImport(TEXT("reopen-export-fixture"),Plan.Token,Error)||!ApplyImport(TEXT("reopen-export-fixture"),Plan.Token,Profile,Receipt)){Test->AddError(Error.Code+Receipt.Failure.Code+Receipt.Failure.Detail);return true;}
  Test->TestEqual(TEXT("Pixel source identity retained"),Texture->Source.GetIdString(),OriginalPixels);
  Test->TestEqual(TEXT("Clone metadata update retains declared compression override"),bool(Texture->CompressionNone),OriginalCompressionNone);
  FString Actual,Expected;Test->TestTrue(TEXT("Current native import path resolves"),CanonicalPath(Texture->AssetImportData->GetFirstFilename(),Actual));Test->TestTrue(TEXT("Current export exists"),CanonicalPath(Status.Receipt.PublishedImage,Expected));Test->TestEqual(TEXT("Native import path now belongs to current project output"),Actual,Expected);
  for(const auto& Expression:Material->GetExpressions())if(auto* Sample=Cast<UMaterialExpressionTextureSample>(Expression.Get()))Test->TestTrue(TEXT("Copied material reference survives metadata update"),Sample->Texture==Texture.Get());
  FJobStateReport Current;const TArray<FString> ExpectedStates={ExpectedTargetMoved?TEXT("target_moved"):TEXT("up_to_date")};
  Test->TestTrue(TEXT("Clone output verified current with exact actual-location state after metadata repair"),InspectJobState(Link.Get(),&Profile,Current,Error)&&Current.VerifiedCurrent&&Current.States==ExpectedStates);
  return true;
 }
};
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSourceArtReopenTest,"VFXForge.Persistence.SourceArtReopen",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSourceArtReopenTest::RunTest(const FString&)
{
 if(!FPaths::ProjectDir().Contains(TEXT("VFXForgeBlueprint_UE583_20261009"))){AddError(TEXT("Read-only reopen fixture restricted to lab subtree"));return false;}
 FString Name;if(!FParse::Value(FCommandLine::Get(),TEXT("ForgeSourceReopenFixture="),Name)||!Name.StartsWith(TEXT("Import_"))||Name.Len()!=39){AddError(TEXT("Explicit unique Import_GUID fixture is required; not skipped"));return false;}
 FGuid Id;if(!FGuid::ParseExact(Name.RightChop(7),EGuidFormats::Digits,Id)){AddError(TEXT("Invalid fixture identity"));return false;}
 const FString Folder=TEXT("/Game/ForgeSourceArtTests/")+Name;
 TStrongObjectPtr<UForgeSourceLink> Link(LoadObject<UForgeSourceLink>(nullptr,*(Folder/(TEXT("SRC_")+Name)+TEXT(".")+TEXT("SRC_")+Name)));
 if(!TestNotNull(TEXT("Saved source shortcut reopened"),Link.Get()))return false;
 FJob Job;FFailure Error;FString State;if(!ResolveLink(Link.Get(),Job,State,Error)){AddError(Error.Code+Error.Detail);return false;}
 TestTrue(TEXT("Relative manifest source exists after reopen"),IFileManager::Get().FileExists(*Job.Source));
 TStrongObjectPtr<UTexture2D> Texture(LoadObject<UTexture2D>(nullptr,*(Folder/TEXT("Moved/T_Renamed.T_Renamed"))));
 TStrongObjectPtr<UMaterial> Material(LoadObject<UMaterial>(nullptr,*(Folder/TEXT("M_Reference.M_Reference"))));
 if(!TestNotNull(TEXT("Moved texture reopened"),Texture.Get())||!TestNotNull(TEXT("Reference material reopened"),Material.Get()))return false;
 bool Found=false;for(const auto& Expression:Material->GetExpressions())if(auto* Sample=Cast<UMaterialExpressionTextureSample>(Expression.Get())){Found=true;TestTrue(TEXT("Persisted material points to moved texture after restart"),Sample->Texture==Texture.Get());}
 TestTrue(TEXT("Persisted material contains the sample"),Found);
 auto& Registry=FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();FARFilter Filter;Filter.ClassPaths.Add(UTexture2D::StaticClass()->GetClassPathName());Filter.TagsAndValues.Add(TEXT("ForgeSource.JobId"),Job.Id.ToString(EGuidFormats::DigitsWithHyphensLower));TArray<FAssetData> Matches;Registry.GetAssets(Filter,Matches);
 TestEqual(TEXT("Reopened texture registry Job ID unique"),Matches.Num(),1);if(Matches.Num()==1)TestEqual(TEXT("Registry finds moved target"),Matches[0].GetObjectPathString(),Texture->GetPathName());
 TestFalse(TEXT("Reopen preserves linear contract"),Texture->SRGB);TestEqual(TEXT("Reopen preserves compression"),Texture->CompressionSettings.GetValue(),Job.Image.RGBA?TC_Masks:TC_Grayscale);TestEqual(TEXT("Reopen preserves group"),Texture->LODGroup.GetValue(),TEXTUREGROUP_Effects);
 const bool Reexport=FParse::Param(FCommandLine::Get(),TEXT("ForgeSourceReexportOnReopen"));
 FString SourcePath;const bool OldImportResolves=Texture->AssetImportData&&CanonicalPath(Texture->AssetImportData->GetFirstFilename(),SourcePath);
 if(!Reexport)TestTrue(TEXT("Same-project reopened native import filename resolves"),OldImportResolves);
 else AddInfo(OldImportResolves?TEXT("Old import path is still accessible; clone must nevertheless bind new local export"):TEXT("Old import path does not resolve after clone; explicit local re-export/update must repair it"));
 TestFalse(TEXT("Read-only shortcut remains clean"),Link->GetOutermost()->IsDirty());TestFalse(TEXT("Read-only texture remains clean"),Texture->GetOutermost()->IsDirty());TestFalse(TEXT("Read-only material remains clean"),Material->GetOutermost()->IsDirty());
 if(Reexport)
 {
  // This mode is only accepted in a newly copied, explicitly marked fixture.
  if(!IFileManager::Get().FileExists(*(FPaths::ProjectDir()/TEXT(".forge-source-clone-fixture")))){AddError(TEXT("Clone fixture marker required before export/update"));return false;}
  FProfile Profile;FExportJobStatus Export;
  const FString ProfilePath=FPaths::ProjectDir()/TEXT("toolchain.local.json");
  if(!LoadProfile(ProfilePath,Profile,Error)||!StartExportJob(TEXT("reopen-export-fixture"),Link.Get(),Profile,90,Export,Error)){AddError(Error.Code+Error.Detail);return false;}
  ADD_LATENT_AUTOMATION_COMMAND(FReexportReopenedSource(this,Export.Id,Profile,Link.Get(),Texture.Get(),Material.Get()));
 }
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSourceArtMaterialRenderTest,"VFXForge.Rendering.SourceArtImportedMask",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSourceArtMaterialRenderTest::RunTest(const FString&)
{
 // Explicit persisted fixture, not a substitute transient texture. This test
 // measures the GPU sampler/material path, independently of import byte checks.
 if(!FPaths::ProjectDir().Contains(TEXT("VFXForgeBlueprint_UE583_20261009"))||!FApp::CanEverRender()||GUsingNullRHI){AddError(TEXT("Owned lab and a real rendering RHI required"));return false;}
 FString Name;FGuid Id;
 if(!FParse::Value(FCommandLine::Get(),TEXT("ForgeSourceRenderFixture="),Name)||!Name.StartsWith(TEXT("Import_"))||Name.Len()!=39||!FGuid::ParseExact(Name.RightChop(7),EGuidFormats::Digits,Id)){AddError(TEXT("Explicit persisted Import_GUID fixture required"));return false;}
 const FString Path=TEXT("/Game/ForgeSourceArtTests/")+Name+TEXT("/Moved/T_Renamed.T_Renamed");
 TStrongObjectPtr<UTexture2D> Texture(LoadObject<UTexture2D>(nullptr,*Path));
 if(!TestNotNull(TEXT("Persisted imported texture for GPU test"),Texture.Get()))return false;
 const bool Dirty=Texture->GetOutermost()->IsDirty();const FString Identity=Texture->Source.GetIdString();
 const bool RGBA=Texture->Source.GetFormat()==TSF_BGRA8;
 if(!RGBA&&Texture->Source.GetFormat()!=TSF_G8){AddError(TEXT("Only G8/BGRA8 contracts supported by this test"));return false;}
 TestFalse(TEXT("Imported masks must be linear"),Texture->SRGB);
 TArray64<uint8> Source;if(!Texture->Source.GetMipData(Source,0)||Source.IsEmpty()){AddError(TEXT("Native imported mip missing"));return false;}
 const int32 Stride=RGBA?4:1;
 // Constant fixtures isolate gamma/channel preservation at every mip/edge;
 // nonconstant real-graph filtering/edge acceptance remains a separate test.
 for(int64 I=Stride;I<Source.Num();++I)if(Source[I]!=Source[I%Stride]){AddError(TEXT("This sampler calibration requires the owned constant fixture; nonconstant imagery is not silently averaged"));return false;}
 const FLinearColor Expected=RGBA?FLinearColor(Source[2]/255.f,Source[1]/255.f,Source[0]/255.f,Source[3]/255.f):FLinearColor(Source[0]/255.f,Source[0]/255.f,Source[0]/255.f,1);
 Texture->SetForceMipLevelsToBeResident(30);Texture->WaitForStreaming();FlushRenderingCommands();
 const FString Output=FPaths::ProjectSavedDir()/TEXT("ForgeSourceArtRender")/FGuid::NewGuid().ToString(EGuidFormats::Digits);
 IFileManager::Get().MakeDirectory(*Output,true);
 for(int32 Pass=0;Pass<(RGBA?2:1);++Pass)
 {
  TStrongObjectPtr<UMaterial> Material(NewObject<UMaterial>(GetTransientPackage()));Material->SetShadingModel(MSM_Unlit);
  auto* Sample=Cast<UMaterialExpressionTextureSample>(UMaterialEditingLibrary::CreateMaterialExpression(Material.Get(),UMaterialExpressionTextureSample::StaticClass(),0,0));
  if(!Sample){AddError(TEXT("Transient material sampler unavailable"));return false;}
  Sample->Texture=Texture.Get();Sample->SamplerType=RGBA?SAMPLERTYPE_Masks:SAMPLERTYPE_LinearGrayscale;
  UMaterialEditingLibrary::ConnectMaterialProperty(Sample,Pass?TEXT("A"):TEXT("RGB"),MP_EmissiveColor);
  UMaterialEditingLibrary::RecompileMaterial(Material.Get());Material->EnsureIsComplete();
  const FLinearColor Wanted=Pass?FLinearColor(Expected.A,Expected.A,Expected.A,1):Expected;
  for(int32 Size:{256,32,1})
  {
   TStrongObjectPtr<UTextureRenderTarget2D> Target(NewObject<UTextureRenderTarget2D>(GetTransientPackage()));Target->ClearColor=FLinearColor::Black;Target->InitCustomFormat(Size,Size,PF_FloatRGBA,true);Target->UpdateResourceImmediate(true);
   auto* Resource=Target->GameThread_GetRenderTargetResource();
   FCanvas Canvas(Resource,nullptr,static_cast<UWorld*>(nullptr),GMaxRHIFeatureLevel);
   FCanvasTileItem Tile(FVector2D::ZeroVector,Material->GetRenderProxy(),FVector2D(Size,Size));Tile.BlendMode=SE_BLEND_Opaque;Canvas.DrawItem(Tile);Canvas.Flush_GameThread();FlushRenderingCommands();
   TArray<FLinearColor> Pixels;FReadSurfaceDataFlags Flags(RCM_MinMax);Flags.SetLinearToGamma(false);
   if(!Resource->ReadLinearColorPixels(Pixels,Flags)||Pixels.Num()!=Size*Size){AddError(TEXT("GPU render readback failed"));return false;}
   float MaximumError=0;TArray<FColor> Preview;Preview.Reserve(Pixels.Num());
   for(const auto& Pixel:Pixels){MaximumError=FMath::Max(MaximumError,FMath::Max3(FMath::Abs(Pixel.R-Wanted.R),FMath::Abs(Pixel.G-Wanted.G),FMath::Abs(Pixel.B-Wanted.B)));Preview.Add(Pixel.ToFColor(false));}
   TestTrue(TEXT("Every rendered pixel, including border and minified sample, matches linear native source within 2/255"),MaximumError<=2.f/255.f);
   AddInfo(FString::Printf(TEXT("GPU imported %s pass=%s size=%d max_linear_error=%g"),RGBA?TEXT("RGBA8"):TEXT("G8"),Pass?TEXT("alpha_as_emissive"):TEXT("RGB"),Size,MaximumError));
   auto Wrapper=FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper")).CreateImageWrapper(EImageFormat::PNG);
   const FString File=Output/FString::Printf(TEXT("%s_%d.png"),Pass?TEXT("Alpha"):TEXT("RGB"),Size);
   if(!Wrapper||!Wrapper->SetRaw(Preview.GetData(),Preview.Num()*sizeof(FColor),Size,Size,ERGBFormat::BGRA,8)||!FFileHelper::SaveArrayToFile(Wrapper->GetCompressed(),*File)){AddError(TEXT("GPU preview evidence could not be saved"));return false;}
  }
 }
 TestEqual(TEXT("Rendering preserves asset pixel identity"),Texture->Source.GetIdString(),Identity);TestEqual(TEXT("Rendering preserves asset dirty state"),Texture->GetOutermost()->IsDirty(),Dirty);
 AddInfo(TEXT("GPU readback previews (linear byte display, no exposure/tonemapping): ")+Output);
 return true;
}
// Real library-graph acceptance, separate from the constant sampler calibration.
static bool RenderSourceArtLibraryGraph(FAutomationTestBase* Test,UTexture2D* Texture,bool RGBA,bool UncompressedControl=false)
{
 if(!FApp::CanEverRender()||GUsingNullRHI){Test->AddError(TEXT("Real rendering RHI required"));return false;}
 // GetNumMips/GetResource use the default fallback while async texture build is
 // pending. A shader compilation barrier alone cannot validate this control.
 UTexture* Pending[]={Texture};FTextureCompilingManager::Get().FinishCompilation(Pending);
 TArray64<uint8> Source;if(!Texture->Source.GetMipData(Source,0)||Source.Num()!=256*256*(RGBA?4:1)){Test->AddError(TEXT("Library fixture source dimensions/format changed"));return false;}
 const bool Dirty=Texture->GetOutermost()->IsDirty();const FString Identity=Texture->Source.GetIdString();
 auto ColorAt=[&](int32 Index){return RGBA?FLinearColor(Source[Index*4+2]/255.f,Source[Index*4+1]/255.f,Source[Index*4]/255.f,Source[Index*4+3]/255.f):FLinearColor(Source[Index]/255.f,Source[Index]/255.f,Source[Index]/255.f,1);};
 const bool MipReference=!RGBA||UncompressedControl;
 if(MipReference)
 {
  const auto* Profile=UDeviceProfileManager::Get().GetActiveProfile();const auto* Settings=Profile?Profile->GetTextureLODSettings():nullptr;
  if(!Settings){Test->AddError(TEXT("Effective device-profile mip settings unavailable; no reference claim"));return false;}
  TextureMipGenSettings Mode;float Sharpen=0;uint32 Kernel=0;bool Average=false,NoColorShift=false,BlackBorder=false;
  Settings->GetMipGenSettings(*Texture,Mode,Sharpen,Kernel,Average,NoColorShift,BlackBorder);
  if(Mode!=TMGS_SimpleAverage||Kernel!=2||Sharpen!=0||!Average||BlackBorder||Texture->SRGB||Texture->bPreserveBorder){Test->AddError(TEXT("Independent mip oracle supports linear SimpleAverage 2x2, no preserved/black border only; effective settings differ"));return false;}
 }
 auto SourceReferenceAt=[&](int32 Index,int32 Mip)
 {
  if(Mip==0)return ColorAt(Index);
  const int32 Factor=1<<Mip,Size=256>>Mip,X=(Index%Size)*Factor,Y=(Index/Size)*Factor;FLinearColor Sum(0,0,0,0);
  for(int32 DY=0;DY<Factor;++DY)for(int32 DX=0;DX<Factor;++DX)Sum+=ColorAt((Y+DY)*256+X+DX);
  return Sum/float(Factor*Factor);
 };
 float Minimum=1,Maximum=0,AlphaMin=1,AlphaMax=0;
 for(int32 I=0;I<256*256;++I){auto Color=ColorAt(I);Minimum=FMath::Min(Minimum,Color.R);Maximum=FMath::Max(Maximum,Color.R);AlphaMin=FMath::Min(AlphaMin,Color.A);AlphaMax=FMath::Max(AlphaMax,Color.A);}
 Test->TestTrue(TEXT("Library-graph pixels are not constant"),Maximum-Minimum>0.25f);
 if(RGBA)Test->TestTrue(TEXT("Library-graph alpha genuinely varies"),AlphaMax-AlphaMin>0.2f);
 Texture->SetForceMipLevelsToBeResident(30);Texture->WaitForStreaming();FlushRenderingCommands();
 Test->TestTrue(TEXT("Native texture built real mip chain"),Texture->GetNumMips()>=3);
 const FString Output=FPaths::ProjectSavedDir()/TEXT("ForgeSourceArtRender")/FGuid::NewGuid().ToString(EGuidFormats::Digits);IFileManager::Get().MakeDirectory(*Output,true);
 // RGB/alpha sampling at mip0 and explicit mip2; then actual straight-alpha
 // blending over black/white. No tonemapping, exposure or preview grading.
 for(int32 Pass=0;Pass<(RGBA?6:2);++Pass)
 {
  const bool Alpha=RGBA&&(Pass==1||Pass==3),Blend=RGBA&&Pass>=4;
  const int32 Mip=RGBA?(Pass==2||Pass==3?2:0):(Pass==1?2:0),Size=256>>Mip;
  const FLinearColor Background=Pass==5?FLinearColor::White:FLinearColor::Black;
  TStrongObjectPtr<UMaterial> Material(NewObject<UMaterial>(GetTransientPackage()));Material->SetShadingModel(MSM_Unlit);Material->BlendMode=Blend?BLEND_Translucent:BLEND_Opaque;
  auto* Sample=Cast<UMaterialExpressionTextureSample>(UMaterialEditingLibrary::CreateMaterialExpression(Material.Get(),UMaterialExpressionTextureSample::StaticClass(),0,0));
  if(!Sample){Test->AddError(TEXT("Library render sample missing"));return false;}
  Sample->Texture=Texture;Sample->SamplerType=RGBA?SAMPLERTYPE_Masks:SAMPLERTYPE_LinearGrayscale;Sample->MipValueMode=TMVM_MipLevel;Sample->ConstMipValue=Mip;Sample->AutomaticViewMipBias=false;
  UMaterialEditingLibrary::ConnectMaterialProperty(Sample,Alpha?TEXT("A"):TEXT("RGB"),MP_EmissiveColor);
  if(Blend)UMaterialEditingLibrary::ConnectMaterialProperty(Sample,TEXT("A"),MP_Opacity);
  UMaterialEditingLibrary::RecompileMaterial(Material.Get());Material->EnsureIsComplete();
  TStrongObjectPtr<UTextureRenderTarget2D> Target(NewObject<UTextureRenderTarget2D>(GetTransientPackage()));Target->ClearColor=Background;Target->InitCustomFormat(Size,Size,PF_FloatRGBA,true);Target->UpdateResourceImmediate(true);
  auto* Resource=Target->GameThread_GetRenderTargetResource();FCanvas Canvas(Resource,nullptr,static_cast<UWorld*>(nullptr),GMaxRHIFeatureLevel);
  FCanvasTileItem Tile(FVector2D::ZeroVector,Material->GetRenderProxy(),FVector2D(Size,Size));Tile.BlendMode=Blend?SE_BLEND_Translucent:SE_BLEND_Opaque;Canvas.DrawItem(Tile);Canvas.Flush_GameThread();FlushRenderingCommands();
  TArray<FLinearColor> Pixels;FReadSurfaceDataFlags Flags(RCM_MinMax);Flags.SetLinearToGamma(false);
  if(!Resource->ReadLinearColorPixels(Pixels,Flags)||Pixels.Num()!=Size*Size){Test->AddError(TEXT("Library GPU readback missing"));return false;}
  double SquaredError=0;float MaxError=0,EdgeError=0,Low=1,High=0;TArray<FColor> Preview;
  for(int32 I=0;I<Pixels.Num();++I)
  {
   const auto Pixel=Pixels[I];if(!FMath::IsFinite(Pixel.R)||!FMath::IsFinite(Pixel.G)||!FMath::IsFinite(Pixel.B)||Pixel.R<-.001f||Pixel.R>1.001f||Pixel.G<-.001f||Pixel.G>1.001f||Pixel.B<-.001f||Pixel.B>1.001f){Test->AddError(TEXT("Nonfinite/out-of-contract linear GPU sample"));return false;}
   Low=FMath::Min(Low,Pixel.R);High=FMath::Max(High,Pixel.R);Preview.Add(Pixel.ToFColor(false));
   if(Mip==0||MipReference)
   {
    auto Wanted=SourceReferenceAt(I,Mip);if(Alpha)Wanted=FLinearColor(Wanted.A,Wanted.A,Wanted.A,1);else if(Blend)Wanted=Wanted*Wanted.A+Background*(1-Wanted.A);
    const float R=FMath::Abs(Pixel.R-Wanted.R),G=FMath::Abs(Pixel.G-Wanted.G),B=FMath::Abs(Pixel.B-Wanted.B),Error=FMath::Max3(R,G,B);MaxError=FMath::Max(MaxError,Error);SquaredError+=R*R+G*G+B*B;
    const int32 X=I%Size,Y=I/Size;if(X==0||Y==0||X==Size-1||Y==Size-1)EdgeError=FMath::Max(EdgeError,Error);
   }
  }
  Test->TestTrue(TEXT("Rendered library mask retains nonconstant range"),High-Low>0.1f);
  const double RMSE=FMath::Sqrt(SquaredError/(Pixels.Num()*3));
  if(Mip==0)
  {
   // G8 is uncompressed. Masks may use lossy native block compression; exact
   // PNG/source bytes are tested separately, so report this rendering budget.
   Test->TestTrue(TEXT("GPU base-level RMSE within declared compression budget"),RMSE<=(RGBA&&!UncompressedControl?3.:1.)/255);
   Test->TestTrue(TEXT("GPU base/edge maximum within declared compression budget"),MaxError<=(RGBA&&!UncompressedControl?16.f:2.f)/255);
  }
  else if(MipReference)
  {
   Test->TestTrue(TEXT("GPU mip2 RMSE against independent source average within 1/255"),RMSE<=1./255);
   Test->TestTrue(TEXT("GPU mip2 including edges against independent source average within 2/255"),MaxError<=2.f/255);
  }
  const FString Label=FString::Printf(TEXT("%s_mip%d_%s"),Alpha?TEXT("Alpha"):TEXT("RGB"),Mip,Blend?(Pass==5?TEXT("over_white"):TEXT("over_black")):TEXT("opaque"));
  if(Mip==0||MipReference)Test->AddInfo(FString::Printf(TEXT("Library GPU control=%d %s range=%g..%g max=%g edge=%g rmse=%g reference=%s"),UncompressedControl,*Label,Low,High,MaxError,EdgeError,RMSE,Mip?TEXT("independent_source_simple_average"):TEXT("source_pixels")));
  else Test->AddInfo(FString::Printf(TEXT("Library GPU control=%d %s range=%g..%g reference_error=not_measured; native mip filtering, not a zero-error claim"),UncompressedControl,*Label,Low,High));
  auto Wrapper=FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper")).CreateImageWrapper(EImageFormat::PNG);
  if(!Wrapper||!Wrapper->SetRaw(Preview.GetData(),Preview.Num()*sizeof(FColor),Size,Size,ERGBFormat::BGRA,8)||!FFileHelper::SaveArrayToFile(Wrapper->GetCompressed(),*(Output/(Label+TEXT(".png"))))){Test->AddError(TEXT("Library render PNG evidence save failed"));return false;}
 }
 Test->TestEqual(TEXT("Render does not modify source identity"),Texture->Source.GetIdString(),Identity);Test->TestEqual(TEXT("Render does not modify dirty state"),Texture->GetOutermost()->IsDirty(),Dirty);
 Test->AddInfo(TEXT("Library graph GPU evidence: ")+Output);
 if(RGBA&&!UncompressedControl)
 {
  // Diagnostic control only. Never change the imported asset's settings or
  // claim the compressed contract passed because its uncompressed copy did.
  TStrongObjectPtr<UTexture2D> Control(DuplicateObject<UTexture2D>(Texture,GetTransientPackage()));
  if(!Control){Test->AddError(TEXT("Uncompressed diagnostic control unavailable"));return false;}
  Control->Modify();Control->PreEditChange(nullptr);Control->CompressionNone=true;Control->PostEditChange();
  Test->AddInfo(TEXT("Rendering a transient uncompressed control; original Masks acceptance is unchanged"));
  RenderSourceArtLibraryGraph(Test,Control.Get(),true,true);
  Test->TestFalse(TEXT("Imported texture compression was not silently disabled"),Texture->CompressionNone);
  Test->TestEqual(TEXT("Control leaves imported source identity unchanged"),Texture->Source.GetIdString(),Identity);Test->TestEqual(TEXT("Control leaves imported dirty state unchanged"),Texture->GetOutermost()->IsDirty(),Dirty);
 }
 return true;
}
class FSourceArtLibraryLoop:public IAutomationLatentCommand
{
 FAutomationTestBase* Test;FString Scope,Id,Target,Source,Identity;FProfile Profile;bool RGBA,Relocation,Uncompressed;int32 Phase=0;double Deadline;
 TStrongObjectPtr<UForgeSourceLink> Link;TStrongObjectPtr<UTexture2D> Texture;TStrongObjectPtr<UMaterial> Reference;UMaterialExpressionTextureSample* Sample=nullptr;
public:
 FSourceArtLibraryLoop(FAutomationTestBase* InTest,const FString& InScope,const FString& InId,const FString& InSource,const FProfile& InProfile,UForgeSourceLink* InLink,bool InRGBA,bool InRelocation=false,bool InUncompressed=false):Test(InTest),Scope(InScope),Id(InId),Source(InSource),Profile(InProfile),RGBA(InRGBA),Relocation(InRelocation),Uncompressed(InUncompressed),Deadline(FPlatformTime::Seconds()+200),Link(InLink){}
 bool Update() override
 {
  FExportJobStatus Export;FFailure Error;if(!PollExportJob(Scope,Id,Export,Error)){Test->AddError(Error.Code+Error.Detail);return true;}
  if(Export.State==TEXT("running")){if(FPlatformTime::Seconds()<Deadline)return false;Test->AddError(TEXT("Owned library export exceeded observation deadline; inspect job, do not restart"));return true;}
  if(Export.State!=TEXT("succeeded")){Test->AddError(Export.Receipt.Failure.Code+Export.Receipt.Failure.Detail);return true;}
  Test->TestTrue(TEXT("Library export snapshots real dependencies"),Export.Receipt.Dependencies.Num()>=6);
  FImportPlan Plan;FImportReceipt Receipt;
  if(!PreviewImport(Scope,Link.Get(),Export.ReceiptFile,Profile,Plan,Error)||!ApproveImport(Scope,Plan.Token,Error)||!ApplyImport(Scope,Plan.Token,Profile,Receipt)){Test->AddError(Error.Code+Error.Detail+Receipt.Failure.Code+Receipt.Failure.Detail);return true;}
  Texture.Reset(LoadObject<UTexture2D>(nullptr,*Receipt.AssetPath));if(!Texture){Test->AddError(TEXT("Native library image import missing"));return true;}
  Test->TestEqual(TEXT("Native compression flag follows explicit manifest on import and update"),bool(Texture->CompressionNone),Uncompressed);
  TArray<uint8> PNG;FImage Decoded;TArray64<uint8> Imported;
  if(!FFileHelper::LoadFileToArray(PNG,*Export.Receipt.PublishedImage)||!FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper")).DecompressImage(PNG.GetData(),PNG.Num(),Decoded)||!Texture->Source.GetMipData(Imported,0)){Test->AddError(TEXT("Library import evidence decode failed"));return true;}
  Test->TestTrue(TEXT("Every imported library byte equals exported image, including alpha"),Imported.Num()==Decoded.RawData.Num()&&FMemory::Memcmp(Imported.GetData(),Decoded.RawData.GetData(),Imported.Num())==0);
  if(Phase==0)
  {
   Target=Texture->GetPathName();Identity=Texture->Source.GetIdString();
   UObject* ReferenceOuter=Relocation?static_cast<UObject*>(CreatePackage(*(FPackageName::GetLongPackagePath(Texture->GetOutermost()->GetName())/TEXT("M_RelocationReference")))):GetTransientPackage();
   Reference.Reset(NewObject<UMaterial>(ReferenceOuter,Relocation?FName(TEXT("M_RelocationReference")):NAME_None,Relocation?RF_Public|RF_Standalone:RF_NoFlags));Sample=Cast<UMaterialExpressionTextureSample>(UMaterialEditingLibrary::CreateMaterialExpression(Reference.Get(),UMaterialExpressionTextureSample::StaticClass(),0,0));if(!Sample){Test->AddError(TEXT("Library reference sample missing"));return true;}Sample->Texture=Texture.Get();
   if(Relocation){Reference->SetShadingModel(MSM_Unlit);Sample->SamplerType=RGBA?SAMPLERTYPE_Masks:SAMPLERTYPE_LinearGrayscale;UMaterialEditingLibrary::ConnectMaterialProperty(Sample,TEXT("RGB"),MP_EmissiveColor);FAssetRegistryModule::AssetCreated(Reference.Get());}
  }
  else{Test->TestEqual(TEXT("Library update keeps same object path"),Texture->GetPathName(),Target);Test->TestTrue(TEXT("Library material reference survives update"),Sample->Texture==Texture.Get());Test->TestTrue(TEXT("Library update changes pixel identity"),Identity!=Texture->Source.GetIdString());Test->TestTrue(TEXT("Library update keeps backup"),IFileManager::Get().FileExists(*Receipt.BackupFile));}
  if(!Relocation&&!RenderSourceArtLibraryGraph(Test,Texture.Get(),RGBA,Uncompressed))return true;
  if(Relocation&&Phase==0)
  {
   const FString OriginalSource=Source,OriginalBitmap=FPaths::GetPath(Source)/TEXT("input.png");FString SourceHash,BitmapHash;
   if(!HashFile(Source,SourceHash,Error)||!HashFile(OriginalBitmap,BitmapHash,Error)){Test->AddError(Error.Code);return true;}
   const FString MovedFolder=FPackageName::GetLongPackagePath(Link->GetOutermost()->GetName())/TEXT("Relocated");
   auto& Tools=FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
   if(!Tools.RenameAssets({FAssetRenameData(TWeakObjectPtr<UObject>(Link.Get()),MovedFolder,TEXT("SRC_Relocated"))})){Test->AddError(TEXT("Owned library shortcut move failed"));return true;}
   FRelocationPlan RelocationPlan;FRelocationReceipt RelocationReceipt;
   if(!PlanSourceRelocation(Scope,Link.Get(),Profile,RelocationPlan,Error)||!ApproveSourceRelocation(Scope,RelocationPlan.Token,true,Error)||!ApplySourceRelocation(Scope,RelocationPlan.Token,RelocationReceipt)){Test->AddError(Error.Code+Error.Detail+RelocationReceipt.Failure.Code+RelocationReceipt.Failure.Detail);return true;}
   Test->TestEqual(TEXT("Real relocation includes bitmap/SBS/manifest"),RelocationPlan.Preview.Files.Num(),3);
   FJob Moved;FString State;if(!ResolveLink(Link.Get(),Moved,State,Error)){Test->AddError(Error.Code+Error.Detail);return true;}Source=Moved.Source;
   Test->TestTrue(TEXT("Real source now beside moved shortcut"),Source.StartsWith(RelocationPlan.Preview.TargetFolder+TEXT("/")));
   Test->TestFalse(TEXT("Old SBS no longer present"),IFileManager::Get().FileExists(*OriginalSource));Test->TestFalse(TEXT("Old bitmap no longer present"),IFileManager::Get().FileExists(*OriginalBitmap));
   FString CurrentHash;HashFile(Source,CurrentHash,Error);Test->TestEqual(TEXT("SBS unchanged by relocation"),CurrentHash,SourceHash);HashFile(FPaths::GetPath(Source)/TEXT("input.png"),CurrentHash,Error);Test->TestEqual(TEXT("Bitmap unchanged by relocation"),CurrentHash,BitmapHash);
   FImportPlan Old;Test->TestFalse(TEXT("Pre-relocation export receipt cannot update asset"),PreviewImport(Scope,Link.Get(),Export.ReceiptFile,Profile,Old,Error));Test->TestEqual(TEXT("Old receipt source mismatch explicit"),Error.Code,FString(TEXT("EXPORT_RECEIPT_UNVERIFIABLE")));
   Test->TestEqual(TEXT("Relocation does not move imported texture"),Texture->GetPathName(),Target);Test->TestTrue(TEXT("Relocation retains material texture pointer"),Sample->Texture==Texture.Get());
   Test->AddInfo(TEXT("Actual library source relocation receipt: ")+RelocationReceipt.File+TEXT("; redirectors may need user-reviewed Fix Up, not performed"));
  }
  if(Phase==1)
  {
   if(Relocation)
   {
    FSavePackageArgs Args;Args.TopLevelFlags=RF_Public|RF_Standalone;Args.SaveFlags=SAVE_NoError;
    const FString File=FPackageName::LongPackageNameToFilename(Reference->GetOutermost()->GetName(),FPackageName::GetAssetPackageExtension());
    if(!UPackage::SavePackage(Reference->GetOutermost(),Reference.Get(),*File,Args)){Test->AddError(TEXT("Owned relocated library material save failed"));return true;}
    Test->AddInfo(TEXT("Saved library relocation fixture for fresh-editor reopen: ")+FPackageName::GetLongPackageAssetName(Texture->GetOutermost()->GetName()).RightChop(2));
   }
   return true;
  }
  FString Text;if(!FFileHelper::LoadFileToString(Text,*Source)||!Text.Contains(TEXT("<constantValueFloat1 v=\"0.5\""))){Test->AddError(TEXT("Known library parameter edit unavailable"));return true;}
  // This owned test graph's blend/blur parameters change; no production source.
  Text=Text.Replace(TEXT("<constantValueFloat1 v=\"0.5\""),TEXT("<constantValueFloat1 v=\"0.75\""));
  if(!FFileHelper::SaveStringToFile(Text,*Source)){Test->AddError(TEXT("Owned library source edit failed"));return true;}
  FExportJobStatus Next;if(!StartExportJob(Scope,Link.Get(),Profile,90,Next,Error)){Test->AddError(Error.Code+Error.Detail);return true;}Id=Next.Id;Phase=1;Deadline=FPlatformTime::Seconds()+200;return false;
 }
};
static bool RunSourceArtLibraryFixture(FAutomationTestBase* Test,bool RGBA,bool Relocation=false,bool Uncompressed=false)
{
 if(!FPaths::ProjectDir().Contains(TEXT("VFXForgeBlueprint_UE583_20261009"))){Test->AddError(TEXT("Library fixture restricted to lab subtree"));return false;}
 const FString Name=TEXT("Library_")+FGuid::NewGuid().ToString(EGuidFormats::Digits),Folder=TEXT("/Game/ForgeSourceArtTests/")+Name,Scope=Name;
 FCreatePlan Plan;FCreateReceipt Receipt;FFailure Error;
 if(!PlanCreate(Scope,Folder,Name,RGBA?TEXT("rgba8"):TEXT("grayscale8"),256,false,true,Plan,Error)||!ApplyCreate(Scope,Plan.Token,Receipt)){Test->AddError(Error.Code+Receipt.Failure.Code);return false;}
 TStrongObjectPtr<UForgeSourceLink> Link(LoadObject<UForgeSourceLink>(nullptr,*Receipt.ShortcutPath));FJob Job;FString State;
 if(!Link||!ResolveLink(Link.Get(),Job,State,Error)){Test->AddError(Error.Code);return false;}
 if(Uncompressed)
 {
  if(!RGBA){Test->AddError(TEXT("Uncompressed RGBA contract cannot be used for grayscale"));return false;}
  FString Manifest;if(!FFileHelper::LoadFileToString(Manifest,*Job.Manifest)||!Manifest.Contains(TEXT("\"masks\""))){Test->AddError(TEXT("Owned masks contract unavailable"));return false;}
  if(!FFileHelper::SaveStringToFile(Manifest.Replace(TEXT("\"masks\""),TEXT("\"rgba8_uncompressed\"")),*Job.Manifest)||!ResolveLink(Link.Get(),Job,State,Error)){Test->AddError(TEXT("Explicit owned uncompressed manifest update failed"));return false;}
  Test->TestEqual(TEXT("Manifest names opt-in compression"),Job.Compression,FString(TEXT("rgba8_uncompressed")));
 }
 const FString Fixture=FPaths::ProjectSavedDir()/TEXT("SourceArtPreflight_20261014/p1b");
 if(IFileManager::Get().Copy(*Job.Source,*(Fixture/(RGBA?TEXT("rgba"):TEXT("gray"))/TEXT("mask.sbs")),true)!=COPY_OK||IFileManager::Get().Copy(*(FPaths::GetPath(Job.Source)/TEXT("input.png")),*(Fixture/(RGBA?TEXT("rgba"):TEXT("gray"))/TEXT("input.png")),false)!=COPY_OK){Test->AddError(TEXT("Owned source graph/relative bitmap copy failed"));return false;}
 FProfile Profile;FExportJobStatus Export;if(!LoadProfile(Fixture/TEXT("toolchain.local.json"),Profile,Error)||!StartExportJob(Scope,Link.Get(),Profile,90,Export,Error)){Test->AddError(Error.Code+Error.Detail);return false;}
 ADD_LATENT_AUTOMATION_COMMAND(FSourceArtLibraryLoop(Test,Scope,Export.Id,Job.Source,Profile,Link.Get(),RGBA,Relocation,Uncompressed));return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSourceArtLibraryGrayTest,"VFXForge.Rendering.SourceArtLibraryGray",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSourceArtLibraryGrayTest::RunTest(const FString&){return RunSourceArtLibraryFixture(this,false);}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSourceArtLibraryRGBATest,"VFXForge.Rendering.SourceArtLibraryRGBA",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSourceArtLibraryRGBATest::RunTest(const FString&){return RunSourceArtLibraryFixture(this,true);}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSourceArtLibraryRGBAUncompressedTest,"VFXForge.Rendering.SourceArtLibraryRGBAUncompressed",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSourceArtLibraryRGBAUncompressedTest::RunTest(const FString&){AddInfo(TEXT("Explicit uncompressed native import/update and real GPU test; retained Masks failure is a separate result"));return RunSourceArtLibraryFixture(this,true,false,true);}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSourceArtLibraryRelocationGrayTest,"VFXForge.Persistence.SourceArtLibraryRelocationGray",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSourceArtLibraryRelocationGrayTest::RunTest(const FString&){AddInfo(TEXT("Technical relocation/export/import test only; independent of GPU quality acceptance"));return RunSourceArtLibraryFixture(this,false,true);}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSourceArtLibraryRelocationRGBATest,"VFXForge.Persistence.SourceArtLibraryRelocationRGBA",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSourceArtLibraryRelocationRGBATest::RunTest(const FString&){AddInfo(TEXT("Technical relocation/export/import test only; retained Masks visual budget failure is not replaced"));return RunSourceArtLibraryFixture(this,true,true);}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSourceArtLibraryRelocationRGBAUncompressedTest,"VFXForge.Persistence.SourceArtLibraryRelocationRGBAUncompressed",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSourceArtLibraryRelocationRGBAUncompressedTest::RunTest(const FString&){AddInfo(TEXT("Opt-in uncompressed RGBA real source relocation/export/update and saved material fixture, separate from render acceptance"));return RunSourceArtLibraryFixture(this,true,true,true);}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSourceArtLibraryReopenTest,"VFXForge.Persistence.SourceArtLibraryReopen",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSourceArtLibraryReopenTest::RunTest(const FString&)
{
 if(!FPaths::ProjectDir().Contains(TEXT("VFXForgeBlueprint_UE583_20261009"))){AddError(TEXT("Reopen restricted to owned lab subtree"));return false;}
 FString Name;FGuid Id;if(!FParse::Value(FCommandLine::Get(),TEXT("ForgeSourceLibraryReopenFixture="),Name)||!Name.StartsWith(TEXT("Library_"))||Name.Len()!=40||!FGuid::ParseExact(Name.RightChop(8),EGuidFormats::Digits,Id)){AddError(TEXT("Explicit Library_GUID fixture required, not silently skipped"));return false;}
 const FString Folder=TEXT("/Game/ForgeSourceArtTests/")+Name;
 TStrongObjectPtr<UForgeSourceLink> Link(LoadObject<UForgeSourceLink>(nullptr,*(Folder/TEXT("Relocated/SRC_Relocated.SRC_Relocated"))));
 TStrongObjectPtr<UTexture2D> Texture(LoadObject<UTexture2D>(nullptr,*(Folder/(TEXT("T_")+Name+TEXT(".T_")+Name))));
 TStrongObjectPtr<UMaterial> Material(LoadObject<UMaterial>(nullptr,*(Folder/TEXT("M_RelocationReference.M_RelocationReference"))));
 if(!TestNotNull(TEXT("Persisted moved shortcut"),Link.Get())||!TestNotNull(TEXT("Persisted original texture"),Texture.Get())||!TestNotNull(TEXT("Persisted material referencer"),Material.Get()))return false;
 FJob Job;FFailure Error;FString State;if(!ResolveLink(Link.Get(),Job,State,Error)){AddError(Error.Code+Error.Detail);return false;}
 TestFalse(TEXT("Reopened source is not displaced"),State==TEXT("source_not_with_assets"));TestEqual(TEXT("Reopened manifest retains shortcut identity"),Job.Id,Link->JobId);
 bool Found=false;for(const auto& Expression:Material->GetExpressions())if(auto* Sample=Cast<UMaterialExpressionTextureSample>(Expression.Get())){Found=true;TestTrue(TEXT("Material reference persisted after editor exit"),Sample->Texture==Texture.Get());}TestTrue(TEXT("Persisted texture sample exists"),Found);
 TestFalse(TEXT("Reopened mask is linear"),Texture->SRGB);TestEqual(TEXT("Reopened compression"),Texture->CompressionSettings.GetValue(),Job.Image.RGBA?TC_Masks:TC_Grayscale);TestEqual(TEXT("Reopened group"),Texture->LODGroup.GetValue(),TEXTUREGROUP_Effects);TestEqual(TEXT("Reopened mip contract"),Texture->MipGenSettings.GetValue(),TMGS_FromTextureGroup);
 TestEqual(TEXT("Reopened compression override follows explicit manifest, not inferred from source channels"),bool(Texture->CompressionNone),Job.Image.RGBA&&Job.Compression==TEXT("rgba8_uncompressed"));
 const bool Reexport=FParse::Param(FCommandLine::Get(),TEXT("ForgeSourceReexportOnReopen"));
 const bool CloneFixture=IFileManager::Get().FileExists(*(FPaths::ProjectDir()/TEXT(".forge-source-clone-fixture")));
 if(Reexport&&!CloneFixture){AddError(TEXT("Clone marker required; no export/update in ordinary reopen"));return false;}
 FProfile Profile;const FString ProfilePath=CloneFixture?FPaths::ProjectDir()/TEXT("toolchain.local.json"):FPaths::ProjectSavedDir()/TEXT("SourceArtPreflight_20261014/p1b/toolchain.local.json");
 if(!LoadProfile(ProfilePath,Profile,Error)){AddError(Error.Code);return false;}
 TArray<FDependency> Dependencies;TestTrue(TEXT("Reopened library/relative bitmap resolves natively"),Snapshot(Job.Source,FPaths::ProjectDir(),Profile,Dependencies,Error));TestTrue(TEXT("Reopened graph retains library dependency evidence"),Dependencies.Num()>=6);
 FJobStateReport Report;TestTrue(TEXT("Reopened current job inspect"),InspectJobState(Link.Get(),&Profile,Report,Error));
 if(Reexport)TestTrue(TEXT("Clone without export receipts is explicitly unknown before re-export"),!Report.VerifiedCurrent&&Report.States.Contains(TEXT("export_stale_or_unknown")));
 else TestTrue(TEXT("Reopened output actually verified current"),Report.VerifiedCurrent&&Report.States.Contains(TEXT("up_to_date")));
 FString NativeFile;if(!Reexport)TestTrue(TEXT("Reopened native import filename resolves"),Texture->AssetImportData&&CanonicalPath(Texture->AssetImportData->GetFirstFilename(),NativeFile));
 if(FParse::Param(FCommandLine::Get(),TEXT("ForgeSourceReceiptSelectionFixture")))
 {
  // Synthetic newest receipt is test-only evidence, never an export success.
  // Historical real receipts are retained verbatim and no asset is written.
  const FString Probe=FPaths::GetPath(Report.ReceiptFile)/(FGuid::NewGuid().ToString()+TEXT(".receipt.json"));
  FString Text;TSharedPtr<FJsonObject> Json;
  if(!FFileHelper::LoadFileToString(Text,*Report.ReceiptFile)||!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Json)||!Json){AddError(TEXT("Receipt selection baseline missing"));return false;}
  Json->SetStringField(TEXT("source"),Job.Source+TEXT(".wrong-source"));Json->SetStringField(TEXT("started_utc"),(FDateTime::UtcNow()+FTimespan::FromDays(1)).ToIso8601());
  if(!FJsonSerializer::Serialize(Json,TJsonWriterFactory<>::Create(&Text))||!FFileHelper::SaveStringToFile(Text,*Probe)){AddError(TEXT("Owned newest-receipt fixture could not be written"));return false;}
  FJobStateReport Wrong;const bool Read=InspectJobState(Link.Get(),&Profile,Wrong,Error);
  const bool Removed=IFileManager::Get().Delete(*Probe);TestTrue(TEXT("Only synthetic receipt removed"),Removed);
  TestTrue(TEXT("Latest wrong source is unknown, never old success fallback"),Read&&!Wrong.VerifiedCurrent&&Wrong.States.Contains(TEXT("export_stale_or_unknown"))&&Wrong.Limitations.ContainsByPredicate([](const FString& Why){return Why.Contains(TEXT("Latest export source differs"));}));
  if(!Removed){AddError(TEXT("Synthetic receipt remains at: ")+Probe);return false;}
  FJobStateReport Restored;TestTrue(TEXT("Real latest current receipt still verified after test"),InspectJobState(Link.Get(),&Profile,Restored,Error)&&Restored.VerifiedCurrent&&Restored.States.Contains(TEXT("up_to_date")));
 }
 TestFalse(TEXT("Read-only shortcut clean"),Link->GetOutermost()->IsDirty());TestFalse(TEXT("Read-only texture clean"),Texture->GetOutermost()->IsDirty());TestFalse(TEXT("Read-only material clean"),Material->GetOutermost()->IsDirty());
 if(Reexport)
 {
  TestFalse(TEXT("Generated job data not copied to clone"),IFileManager::Get().DirectoryExists(*(FPaths::ProjectSavedDir()/TEXT("ForgeSourceArt"))));
  FExportJobStatus Export;if(!StartExportJob(TEXT("reopen-export-fixture"),Link.Get(),Profile,90,Export,Error)){AddError(Error.Code+Error.Detail);return false;}
  ADD_LATENT_AUTOMATION_COMMAND(FReexportReopenedSource(this,Export.Id,Profile,Link.Get(),Texture.Get(),Material.Get(),false));
 }
 AddInfo(TEXT("Read-only fresh-editor library relocation persistence checked; not render/UI acceptance"));return true;
}
#endif
