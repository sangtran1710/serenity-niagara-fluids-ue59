#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "SourceArt/VFXForgeSourceArtFlipbook.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Modules/ModuleManager.h"
#include "Async/Async.h"
#include "SourceArt/VFXForgeSourceArtJobs.h"
#include "ForgeSourceLink.h"
#include "Engine/Texture2D.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/MetaData.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "Misc/PackageName.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "MaterialEditingLibrary.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Interfaces/IPluginManager.h"
#include "UObject/ObjectSaveContext.h"
#include "Windows/WindowsHWrapper.h"
using namespace VFXForgeSourceArt;
static FString NextProofDirectory(const FString& Parent,const TCHAR* Label)
{
 for(int32 I=1;I<100;++I){const FString Path=Parent/FString::Printf(TEXT("%02d_%s"),I,Label);if(!IFileManager::Get().DirectoryExists(*Path)&&!IFileManager::Get().FileExists(*Path))return Path;}
 return FString();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSourceArtFlipbookContractTest,"VFXForge.SourceArt.FlipbookContract",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSourceArtFlipbookContractTest::RunTest(const FString&)
{
 if(!FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()).Contains(TEXT("/VFXForgeBlueprint_UE583_20261009/")))
 {AddError(TEXT("Owned source fixture requires the explicitly authorized UE5.8 lab"));return false;}
 const FString Text=TEXT(R"JSON({"kind":"flipbook","graph":"Sparkle","color_space":"linear","channels":"R=mask","layout":{"frame_count":16,"columns":4,"rows":4,"order":"row_major_top_left","padding_pixels":2,"last_frame_black":false},"frame":{"width":64,"height":64,"bit_depth":8},"timing":{"parameter":"Time","start":0,"end":1,"sampling":"linear","power":1}})JSON");
 auto Read=[&](){TSharedPtr<FJsonObject> Json;FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Json);return Json;};
 FFlipbookContract C;FFailure Error;auto Json=Read();
 TestTrue(TEXT("Complete linear contract"),ReadFlipbookContract(*Json,C,Error));
 TestEqual(TEXT("Padded cell width"),C.CellWidth(),68);TestEqual(TEXT("Padded atlas width"),C.AtlasWidth(),272);
 TestEqual(TEXT("Inclusive first"),C.Sample(0),0.0);TestEqual(TEXT("Inclusive last"),C.Sample(15),1.0);
 TestTrue(TEXT("Out-of-range sample fails"),!FMath::IsFinite(C.Sample(16)));
 Json->GetObjectField(TEXT("timing"))->SetStringField(TEXT("sampling"),TEXT("front_loaded"));
 Json->GetObjectField(TEXT("timing"))->SetNumberField(TEXT("power"),2);
 TestTrue(TEXT("Front-loaded contract"),ReadFlipbookContract(*Json,C,Error));
 TestTrue(TEXT("Front-loaded earlier sample"),C.Sample(5)<5.0/15);
 Json=Read();Json->GetObjectField(TEXT("layout"))->SetNumberField(TEXT("columns"),3);
 TestFalse(TEXT("Wrong grid refused"),ReadFlipbookContract(*Json,C,Error));TestEqual(TEXT("Grid failure"),Error.Code,FString(TEXT("FLIPBOOK_LAYOUT_INVALID")));
 Json=Read();Json->GetObjectField(TEXT("frame"))->SetNumberField(TEXT("width"),64.5);
 TestFalse(TEXT("Fractional frame refused"),ReadFlipbookContract(*Json,C,Error));
 Json=Read();Json->GetObjectField(TEXT("frame"))->SetNumberField(TEXT("bit_depth"),16);
 TestTrue(TEXT("G16 contract represented"),ReadFlipbookContract(*Json,C,Error));
 Json=Read();Json->GetObjectField(TEXT("frame"))->SetNumberField(TEXT("bit_depth"),12);
 TestFalse(TEXT("Unsupported bit depth refused"),ReadFlipbookContract(*Json,C,Error));
 Json=Read();Json->SetStringField(TEXT("color_space"),TEXT("srgb"));
 TestFalse(TEXT("sRGB refused"),ReadFlipbookContract(*Json,C,Error));
 Json=Read();Json->GetObjectField(TEXT("timing"))->SetStringField(TEXT("parameter"),TEXT("Time\" --injected"));
 TestFalse(TEXT("CLI metacharacters refused"),ReadFlipbookContract(*Json,C,Error));
 Json=Read();Json->GetObjectField(TEXT("layout"))->SetBoolField(TEXT("last_frame_black"),true);
 TestTrue(TEXT("Optional synthetic final black"),ReadFlipbookContract(*Json,C,Error));
 TestEqual(TEXT("Final sampled endpoint before black"),C.Sample(14),1.0);
 TestTrue(TEXT("Synthetic black is not a time sample"),!FMath::IsFinite(C.Sample(15)));
 Json=Read();ReadFlipbookContract(*Json,C,Error);
 const FString Folder=FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/Overnight04/03_ContractFixture");
 IFileManager::Get().MakeDirectory(*Folder,true);
 const FString Source=Folder/TEXT("01_Parameter.sbs");
 const FString XML=TEXT("<sbspackage><content><graph><identifier v=\"Sparkle\"/><paraminputs><paraminput><identifier v=\"Time\"/><type v=\"256\"/></paraminput></paraminputs></graph></content></sbspackage>");
 TestTrue(TEXT("Owned XML fixture"),FFileHelper::SaveStringToFile(XML,*Source));
 TestTrue(TEXT("Exact exposed float"),ValidateFlipbookParameter(Source,C,Error));
 C.Parameter=TEXT("Missing");TestFalse(TEXT("Missing exposed time refused"),ValidateFlipbookParameter(Source,C,Error));
 TestEqual(TEXT("Explicit failure reason"),Error.Code,FString(TEXT("FLIPBOOK_PARAMETER_NOT_EXPOSED")));
 C.Parameter=TEXT("Time");C.Graph=TEXT("Other");TestFalse(TEXT("Wrong graph refused"),ValidateFlipbookParameter(Source,C,Error));
 // Inspect only the preserved lab copy. No production source/DCC operation.
 const FString Approved=FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/Overnight04/01_ApprovedSource/Sparkle_PolishedStatic.sbs");
 if(IFileManager::Get().FileExists(*Approved))
 {
  C.Graph=TEXT("PolishedStatic");C.Parameter=TEXT("Time");
  TestFalse(TEXT("Approved static source cannot claim time sweep"),ValidateFlipbookParameter(Approved,C,Error));
  TestEqual(TEXT("Static rejection reason"),Error.Code,FString(TEXT("FLIPBOOK_PARAMETER_NOT_EXPOSED")));
 }
 Json=Read();Json->SetStringField(TEXT("playback"),TEXT("random_static"));
 TestTrue(TEXT("Explicit static variants supported"),ReadFlipbookContract(*Json,C,Error));
 TestEqual(TEXT("Static playback preserved"),C.Playback,FString(TEXT("random_static")));
 C.Frames=4;C.Columns=2;C.Rows=2;C.FrameWidth=2;C.FrameHeight=2;C.Padding=1;C.BitDepth=8;C.LastBlack=false;
 const FString PackFolder=NextProofDirectory(Folder,TEXT("Pack"));if(PackFolder.IsEmpty())return false;
 IFileManager::Get().MakeDirectory(*PackFolder,true);
 auto& Images=FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
 TArray<FString> Frames;
 for(int32 I=0;I<4;++I)
 {
  uint8 Values[4]={uint8(10+I),uint8(20+I),uint8(30+I),uint8(40+I)};
  auto Image=Images.CreateImageWrapper(EImageFormat::PNG);Image->SetRaw(Values,4,2,2,ERGBFormat::Gray,8);
  const FString File=PackFolder/FString::Printf(TEXT("%02d_Frame.png"),I+1);FFileHelper::SaveArrayToFile(Image->GetCompressed(),*File);Frames.Add(File);
 }
 const FString Atlas=PackFolder/TEXT("05_Atlas.png");
 TestTrue(TEXT("Pack exact frames"),PackFlipbookFrames(Frames,C,Atlas,Error));
 TArray<uint8> Encoded;FFileHelper::LoadFileToArray(Encoded,*Atlas);auto Packed=Images.CreateImageWrapper(EImageFormat::PNG);TArray64<uint8> Raw;
 TestTrue(TEXT("Decode packed atlas"),Packed->SetCompressed(Encoded.GetData(),Encoded.Num())&&Packed->GetRaw(ERGBFormat::Gray,8,Raw));
 if(Raw.Num()==64)
 {
  TestEqual(TEXT("First cell extrusion"),Raw[0],uint8(10));TestEqual(TEXT("First cell inner bottom-right"),Raw[2*8+2],uint8(40));
  TestEqual(TEXT("Second cell row-major"),Raw[4],uint8(11));TestEqual(TEXT("Third cell next row"),Raw[4*8],uint8(12));
 }
 else AddError(TEXT("Expected8x8 packed pixels"));
 FString Before,After;HashFile(Atlas,Before,Error);
 TestFalse(TEXT("Overwrite refused"),PackFlipbookFrames(Frames,C,Atlas,Error));HashFile(Atlas,After,Error);TestEqual(TEXT("Existing atlas unchanged"),Before,After);
 auto Missing=Frames;Missing.Pop();TestFalse(TEXT("Missing frame count refused"),PackFlipbookFrames(Missing,C,PackFolder/TEXT("06_Missing.png"),Error));
 C.FrameWidth=3;TestFalse(TEXT("Mismatched dimensions refused"),PackFlipbookFrames(Frames,C,PackFolder/TEXT("07_Size.png"),Error));C.FrameWidth=2;
 C.LastBlack=true;Frames.Pop();TestTrue(TEXT("Synthetic black cell"),PackFlipbookFrames(Frames,C,PackFolder/TEXT("08_Black.png"),Error));
 return true;
}
class FWaitSparkleSheet : public IAutomationLatentCommand
{
 FAutomationTestBase* Test;TFuture<bool> Future;
public:
 FWaitSparkleSheet(FAutomationTestBase* InTest,TFuture<bool>&& InFuture):Test(InTest),Future(MoveTemp(InFuture)){}
 bool Update() override {if(!Future.IsReady())return false;Test->TestTrue(TEXT("Approved static source native headless sweep/atlas"),Future.Get());return true;}
};
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSourceArtSparkleSheetTest,"VFXForge.SourceArt.SparkleSheet",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSourceArtSparkleSheetTest::RunTest(const FString&)
{
 const FString Root=FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
 if(!Root.Contains(TEXT("/VFXForgeBlueprint_UE583_20261009/"))){AddError(TEXT("Lab only"));return false;}
 FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
 FProfile Profile;FFailure Error;
 if(!LoadProfile(FPaths::ProjectSavedDir()/TEXT("SourceArtPreflight_20261014/p1b/toolchain.local.json"),Profile,Error)){AddError(Error.Code);return false;}
 const FString Parent=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/Overnight04"));
 const FString Source=Parent/TEXT("01_ApprovedSource/Sparkle_PolishedStatic.sbs");
 const FString Stage=NextProofDirectory(Parent,TEXT("Sheet"));if(Stage.IsEmpty())return false;
 FFlipbookContract C;C.Frames=9;C.Columns=3;C.Rows=3;C.FrameWidth=1024;C.FrameHeight=1024;C.BitDepth=16;C.Graph=TEXT("PolishedStatic");C.Parameter=TEXT("Variant");C.Sampling=TEXT("linear");C.Start=0;C.End=8;C.Playback=TEXT("random_static");
 auto Future=Async(EAsyncExecution::ThreadPool,[Parent,Source,Root,Profile,Stage,C]()
 {
  FFlipbookExport Result;FFailure Failure;FString Before,After;
  if(!HashFile(Source,Before,Failure))return false;
  bool OK=StageFlipbookExport(Source,Root,Profile,Root/TEXT("Config/ForgeSourceArtWarnings.json"),Stage,C,120,Result,Failure);
  FString Status=TEXT("passed=")+LexToString(OK)+TEXT("\nerror=")+Failure.Code+TEXT("\n")+Failure.Detail+TEXT("\nstage=")+Stage;
  FFileHelper::SaveStringToFile(Status,*(Stage+TEXT(".result.txt")));
  if(!OK||!Result.Validated||Result.Frames.Num()!=9||!HashFile(Source,After,Failure)||Before!=After)return false;
  FFlipbookExport Refused;return !StageFlipbookExport(Source,Root,Profile,Root/TEXT("Config/ForgeSourceArtWarnings.json"),Stage,C,120,Refused,Failure)&&Failure.Code==TEXT("STAGING_EXISTS");
 });
 ADD_LATENT_AUTOMATION_COMMAND(FWaitSparkleSheet(this,MoveTemp(Future)));return true;
}
class FWaitSheetImport : public IAutomationLatentCommand
{
 FAutomationTestBase* Test;FString Id,Folder,InitialPath;FProfile Profile;
 TStrongObjectPtr<UForgeSourceLink> Link;TStrongObjectPtr<UTexture2D> Texture;TStrongObjectPtr<UMaterial> Material;
 UMaterialExpressionTextureSample* Sample=nullptr;int32 Phase=0;double Deadline=0;
public:
 FWaitSheetImport(FAutomationTestBase* T,const FString& InId,const FString& InFolder,const FProfile& P,UForgeSourceLink* L):Test(T),Id(InId),Folder(InFolder),Profile(P),Link(L),Deadline(FPlatformTime::Seconds()+1200){}
 bool Update() override
 {
  FFailure Error;FExportJobStatus Export;
  if(!PollExportJob(TEXT("sheet-roundtrip"),Id,Export,Error)){Test->AddError(Error.Code);return true;}
  if(Export.State==TEXT("running")){if(FPlatformTime::Seconds()<Deadline)return false;Test->AddError(TEXT("Owned export deadline exceeded; inspect handle"));return true;}
  if(Export.State!=TEXT("succeeded")){Test->AddError(Export.Receipt.Failure.Code+TEXT(": ")+Export.Receipt.Failure.Detail);return true;}
  FImportPlan Plan;FImportReceipt Receipt;
  if(!PreviewImport(TEXT("sheet-roundtrip"),Link.Get(),Export.ReceiptFile,Profile,Plan,Error)){Test->AddError(Error.Code+Error.Detail);return true;}
  Test->TestTrue(TEXT("Manifest flipbook survives resolve"),Plan.Job.IsFlipbook);
  Test->TestTrue(TEXT("Runtime precision warning explicit"),!Plan.RenderWarnings.IsEmpty());
  Test->TestFalse(TEXT("Automation approval rejects wrong session"),ApproveReviewedImport(TEXT("other-session"),Plan.Token,Plan.TargetPath,Plan.ImageHash,Plan.ManifestHash,true,Error));
  Test->TestEqual(TEXT("Wrong session reason"),Error.Code,FString(TEXT("IMPORT_PLAN_WRONG_SESSION")));
  Test->TestFalse(TEXT("Automation approval binds exact reviewed identity"),ApproveReviewedImport(TEXT("sheet-roundtrip"),Plan.Token,Plan.TargetPath,TEXT("wrong-image"),Plan.ManifestHash,true,Error));
  Test->TestEqual(TEXT("Wrong review reason"),Error.Code,FString(TEXT("IMPORT_REVIEW_MISMATCH")));
  Test->TestFalse(TEXT("Render warnings require acknowledgement"),ApproveReviewedImport(TEXT("sheet-roundtrip"),Plan.Token,Plan.TargetPath,Plan.ImageHash,Plan.ManifestHash,false,Error));
  Test->TestEqual(TEXT("Warning review reason"),Error.Code,FString(TEXT("IMPORT_WARNINGS_NOT_ACKNOWLEDGED")));
  Test->TestFalse(TEXT("Unapproved native apply refuses write"),ApplyImport(TEXT("sheet-roundtrip"),Plan.Token,Profile,Receipt));
  Test->TestEqual(TEXT("Unapproved apply reason"),Receipt.Failure.Code,FString(TEXT("IMPORT_NOT_APPROVED")));
  if(!ApproveReviewedImport(TEXT("sheet-roundtrip"),Plan.Token,Plan.TargetPath,Plan.ImageHash,Plan.ManifestHash,true,Error)||!ApplyImport(TEXT("sheet-roundtrip"),Plan.Token,Profile,Receipt)){Test->AddError(Error.Code+Receipt.Failure.Code+Receipt.Failure.Detail);return true;}
  FImportReceipt Replay;Test->TestFalse(TEXT("Consumed plan cannot replay"),ApplyImport(TEXT("sheet-roundtrip"),Plan.Token,Profile,Replay));
  Test->TestEqual(TEXT("Replay reason"),Replay.Failure.Code,FString(TEXT("IMPORT_PLAN_EXPIRED_OR_UNKNOWN")));
  Texture.Reset(LoadObject<UTexture2D>(nullptr,*Receipt.AssetPath));if(!Texture){Test->AddError(TEXT("Texture missing"));return true;}
  const FString Metadata=Texture->GetOutermost()->GetMetaData().GetValue(Texture.Get(),TEXT("ForgeSource.Flipbook"));
  Test->TestTrue(TEXT("Grid and static hold metadata"),Metadata.Contains(TEXT("columns=3;rows=3;frames=9"))&&Metadata.Contains(TEXT("playback=random_static")));
  Test->TestFalse(TEXT("Linear"),Texture->SRGB);Test->TestEqual(TEXT("G8 mask"),Texture->CompressionSettings.GetValue(),TC_Grayscale);
  Test->TestEqual(TEXT("No cross-cell generated mips"),Texture->MipGenSettings.GetValue(),TMGS_NoMipmaps);
  Test->TestEqual(TEXT("Actual atlas source width"),Texture->Source.GetSizeX(),int64(3072));
  TArray<uint8> Encoded;TArray64<uint8> Pixels,Raw;auto PNG=FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper")).CreateImageWrapper(EImageFormat::PNG);
  if(!FFileHelper::LoadFileToArray(Encoded,*Export.Receipt.PublishedImage)||!PNG->SetCompressed(Encoded.GetData(),Encoded.Num())||!PNG->GetRaw(ERGBFormat::Gray,8,Raw)||!Texture->Source.GetMipData(Pixels,0)){Test->AddError(TEXT("Pixel read failed"));return true;}
  Test->TestTrue(TEXT("Every imported byte equals atlas"),Pixels.Num()==Raw.Num()&&FMemory::Memcmp(Pixels.GetData(),Raw.GetData(),Raw.Num())==0);
  FSavePackageArgs Save;Save.TopLevelFlags=RF_Public|RF_Standalone;Save.SaveFlags=SAVE_NoError;
  if(Phase==0)
  {
   InitialPath=Texture->GetPathName();const FString Package=Folder/TEXT("M_SheetReference");Material.Reset(NewObject<UMaterial>(CreatePackage(*Package),TEXT("M_SheetReference"),RF_Public|RF_Standalone));
   Sample=Cast<UMaterialExpressionTextureSample>(UMaterialEditingLibrary::CreateMaterialExpression(Material.Get(),UMaterialExpressionTextureSample::StaticClass(),0,0));Sample->Texture=Texture.Get();Sample->SamplerType=SAMPLERTYPE_LinearGrayscale;
   Material->SetShadingModel(MSM_Unlit);UMaterialEditingLibrary::ConnectMaterialProperty(Sample,TEXT("R"),MP_EmissiveColor);FAssetRegistryModule::AssetCreated(Material.Get());
   if(!UPackage::SavePackage(Material->GetOutermost(),Material.Get(),*FPackageName::LongPackageNameToFilename(Package,FPackageName::GetAssetPackageExtension()),Save)){Test->AddError(TEXT("Reference save failed"));return true;}
   Texture->GetOutermost()->GetMetaData().SetValue(Texture.Get(),TEXT("ForgeSource.Flipbook"),TEXT("drift"));
   if(!UPackage::SavePackage(Texture->GetOutermost(),Texture.Get(),*FPackageName::LongPackageNameToFilename(Texture->GetOutermost()->GetName(),FPackageName::GetAssetPackageExtension()),Save)){Test->AddError(TEXT("Drift fixture save failed"));return true;}
   FExportJobStatus Next;if(!StartExportJob(TEXT("sheet-roundtrip"),Link.Get(),Profile,120,Next,Error)){Test->AddError(Error.Code);return true;}Id=Next.Id;Phase=1;Deadline=FPlatformTime::Seconds()+1200;return false;
  }
  Test->TestEqual(TEXT("Update retains object path"),Texture->GetPathName(),InitialPath);Test->TestTrue(TEXT("Material referencer preserved"),Sample&&Sample->Texture==Texture.Get());
  Test->TestTrue(TEXT("Update backup"),!Receipt.BackupFile.IsEmpty());
  // v2 metadata participates in both stale-plan protection and real rollback.
  FImportPlan Stale;
  if(!PreviewImport(TEXT("sheet-roundtrip"),Link.Get(),Export.ReceiptFile,Profile,Stale,Error)||!ApproveImport(TEXT("sheet-roundtrip"),Stale.Token,Error)){Test->AddError(Error.Code);return true;}
  Texture->GetOutermost()->GetMetaData().SetValue(Texture.Get(),TEXT("ForgeSource.Flipbook"),TEXT("changed-after-preview"));
  Test->TestFalse(TEXT("v2 metadata change invalidates approved plan"),ApplyImport(TEXT("sheet-roundtrip"),Stale.Token,Profile,Receipt));
  Test->TestEqual(TEXT("v2 stale reason"),Receipt.Failure.Code,FString(TEXT("IMPORT_PLAN_STALE")));
  const FString AssetFile=FPackageName::LongPackageNameToFilename(Texture->GetOutermost()->GetName(),FPackageName::GetAssetPackageExtension());
  if(!UPackage::SavePackage(Texture->GetOutermost(),Texture.Get(),*AssetFile,Save)){Test->AddError(TEXT("Owned drift baseline save failed"));return true;}
  FImportPlan Fault;
  if(!PreviewImport(TEXT("sheet-roundtrip"),Link.Get(),Export.ReceiptFile,Profile,Fault,Error)||!ApproveImport(TEXT("sheet-roundtrip"),Fault.Token,Error)){Test->AddError(Error.Code);return true;}
  const FString Backups=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("ForgeSourceArt")/Fault.Job.Id.ToString(EGuidFormats::DigitsWithHyphensLower)/TEXT("backups"));
  TArray<FString> Previous;IFileManager::Get().FindFilesRecursive(Previous,*Backups,TEXT("import.receipt.json"),true,false);
  HANDLE Denial=INVALID_HANDLE_VALUE;bool ChangedDisk=false;
  const FDelegateHandle Saved=UPackage::PackageSavedWithContextEvent.AddLambda([&](const FString& File,UPackage* Package,FObjectPostSaveContext)
  {
   if(Package!=Texture->GetOutermost()||Denial!=INVALID_HANDLE_VALUE)return;
   FString Hash;FFailure Why;ChangedDisk=HashFile(File,Hash,Why)&&Hash!=Fault.DiskHash;
   TArray<FString> Current;IFileManager::Get().FindFilesRecursive(Current,*Backups,TEXT("import.receipt.json"),true,false);
   for(const FString& Candidate:Current)if(!Previous.Contains(Candidate)){Denial=CreateFileW(*Candidate,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);break;}
  });
  const bool Applied=ApplyImport(TEXT("sheet-roundtrip"),Fault.Token,Profile,Receipt);
  UPackage::PackageSavedWithContextEvent.Remove(Saved);
  const bool Locked=Denial!=INVALID_HANDLE_VALUE;if(Locked)CloseHandle(Denial);
  Test->TestTrue(TEXT("v2 real receipt denial after changed disk save"),Locked&&ChangedDisk);
  Test->TestFalse(TEXT("v2 failed receipt cannot report success"),Applied);
  Test->TestEqual(TEXT("v2 original failure retained"),Receipt.Failure.Code,FString(TEXT("IMPORT_RECEIPT_FAILED")));
  Test->TestTrue(TEXT("v2 memory and disk recovery verified"),Receipt.MemoryRestored&&Receipt.DiskRestored);
  Test->TestEqual(TEXT("v2 rollback restores prior grid metadata"),FString(Texture->GetOutermost()->GetMetaData().GetValue(Texture.Get(),TEXT("ForgeSource.Flipbook"))),FString(TEXT("changed-after-preview")));
  FString RestoredHash;Test->TestTrue(TEXT("v2 rollback disk matches checkpoint"),HashFile(AssetFile,RestoredHash,Error)&&RestoredHash==Fault.DiskHash);
  Test->TestTrue(TEXT("v2 rollback preserves material reference"),Sample&&Sample->Texture==Texture.Get());
  FImportPlan Repair;
  if(!PreviewImport(TEXT("sheet-roundtrip"),Link.Get(),Export.ReceiptFile,Profile,Repair,Error)||!ApproveImport(TEXT("sheet-roundtrip"),Repair.Token,Error)||!ApplyImport(TEXT("sheet-roundtrip"),Repair.Token,Profile,Receipt)){Test->AddError(Error.Code+Receipt.Failure.Code);return true;}
  FJobStateReport State;Test->TestTrue(TEXT("Readback"),InspectJobState(Link.Get(),&Profile,State,Error));Test->TestTrue(TEXT("Verified current"),State.VerifiedCurrent);
  FFileHelper::SaveStringToFile(InitialPath+TEXT("\n")+Material->GetPathName()+TEXT("\n")+Export.Receipt.PublishedImage+TEXT("\n")+Metadata,*(FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/Overnight04/18_RoundtripAssets.txt")));
  return true;
 }
};
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSourceArtSheetImportTest,"VFXForge.SourceArt.SheetRoundtrip",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSourceArtSheetImportTest::RunTest(const FString&)
{
 if(!FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()).Contains(TEXT("/VFXForgeBlueprint_UE583_20261009/"))){AddError(TEXT("Lab only"));return false;}
 FFailure Error;FProfile Profile;
 if(!LoadProfile(FPaths::ProjectSavedDir()/TEXT("SourceArtPreflight_20261014/p1b/toolchain.local.json"),Profile,Error)){AddError(Error.Code);return false;}
 FString Name,Folder;
 for(int32 I=1;I<100;++I){Name=FString::Printf(TEXT("%02d_SparkleSheet"),I);Folder=TEXT("/Game/ForgeSourceArtTests/")+Name;if(!IFileManager::Get().DirectoryExists(*FPackageName::LongPackageNameToFilename(Folder)))break;}
 FCreatePlan Plan;FCreateReceipt Created;
 if(!PlanCreate(TEXT("sheet-roundtrip"),Folder,Name,TEXT("grayscale8"),1024,false,false,Plan,Error)||!ApplyCreate(TEXT("sheet-roundtrip"),Plan.Token,Created)){AddError(Error.Code+Created.Failure.Code);return false;}
 TStrongObjectPtr<UForgeSourceLink> Link(LoadObject<UForgeSourceLink>(nullptr,*Created.ShortcutPath));FJob Job;FString State;
 if(!ResolveLink(Link.Get(),Job,State,Error)){AddError(Error.Code);return false;}
 const FString Approved=FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/Overnight04/01_ApprovedSource/Sparkle_PolishedStatic.sbs");
 if(IFileManager::Get().Copy(*Job.Source,*Approved,true)!=COPY_OK){AddError(TEXT("Lab source copy failed"));return false;}
 FString Text;TSharedPtr<FJsonObject> Manifest;
 FFileHelper::LoadFileToString(Text,*Job.Manifest);FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Manifest);
 Manifest->SetNumberField(TEXT("schema_version"),2);auto Output=Manifest->GetArrayField(TEXT("outputs"))[0]->AsObject();
 Output->SetStringField(TEXT("kind"),TEXT("flipbook"));Output->SetStringField(TEXT("graph"),TEXT("PolishedStatic"));Output->SetStringField(TEXT("color_space"),TEXT("linear"));Output->SetStringField(TEXT("channels"),TEXT("R=mask"));Output->SetStringField(TEXT("playback"),TEXT("random_static"));Output->SetNumberField(TEXT("width"),3072);Output->SetNumberField(TEXT("height"),3072);
 auto Layout=MakeShared<FJsonObject>();Layout->SetNumberField(TEXT("frame_count"),9);Layout->SetNumberField(TEXT("columns"),3);Layout->SetNumberField(TEXT("rows"),3);Layout->SetNumberField(TEXT("padding_pixels"),0);Layout->SetBoolField(TEXT("last_frame_black"),false);Layout->SetStringField(TEXT("order"),TEXT("row_major_top_left"));Output->SetObjectField(TEXT("layout"),Layout);
 auto Frame=MakeShared<FJsonObject>();Frame->SetNumberField(TEXT("width"),1024);Frame->SetNumberField(TEXT("height"),1024);Frame->SetNumberField(TEXT("bit_depth"),8);Output->SetObjectField(TEXT("frame"),Frame);
 auto Timing=MakeShared<FJsonObject>();Timing->SetStringField(TEXT("parameter"),TEXT("Variant"));Timing->SetNumberField(TEXT("start"),0);Timing->SetNumberField(TEXT("end"),8);Timing->SetStringField(TEXT("sampling"),TEXT("linear"));Timing->SetNumberField(TEXT("power"),1);Output->SetObjectField(TEXT("timing"),Timing);
 FJsonSerializer::Serialize(Manifest,TJsonWriterFactory<>::Create(&Text));FFileHelper::SaveStringToFile(Text,*Job.Manifest);
 FExportJobStatus Export;if(!StartExportJob(TEXT("sheet-roundtrip"),Link.Get(),Profile,120,Export,Error)){AddError(Error.Code+Error.Detail);return false;}
 ADD_LATENT_AUTOMATION_COMMAND(FWaitSheetImport(this,Export.Id,Folder,Profile,Link.Get()));return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSourceArtSheetPixelTest,"VFXForge.SourceArt.ApprovedSheetPixels",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSourceArtSheetPixelTest::RunTest(const FString&)
{
 const FString Root=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/Overnight04"));FString Atlas;
 if(!FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()).Contains(TEXT("/VFXForgeBlueprint_UE583_20261009/"))||!FParse::Value(FCommandLine::Get(),TEXT("ForgeSheetAtlas="),Atlas)||!FPaths::IsUnderDirectory(FPaths::ConvertRelativePathToFull(Atlas),Root)){AddError(TEXT("Explicit lab-local G16 atlas required"));return false;}
 auto& Module=FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
 TArray64<uint8> Approved,Rebuilt;
 auto Decode=[&](const FString& File,TArray64<uint8>& Out)
 {
  TArray<uint8> Encoded;auto PNG=Module.CreateImageWrapper(EImageFormat::PNG);
  return IFileManager::Get().FileSize(*File)<=128ll*1024*1024&&FFileHelper::LoadFileToArray(Encoded,*File)&&Encoded.Num()>=33&&Encoded[24]==16&&Encoded[25]==0&&PNG->SetCompressed(Encoded.GetData(),Encoded.Num())&&PNG->GetWidth()==3072&&PNG->GetHeight()==3072&&PNG->GetRaw(ERGBFormat::Gray,16,Out);
 };
 if(!Decode(Root/TEXT("01_ApprovedSource/Atlas3x3.png"),Approved)||!Decode(Atlas,Rebuilt)||Approved.Num()!=Rebuilt.Num()){AddError(TEXT("G16 compare contract failed"));return false;}
 int64 Mismatches=0;int32 MaxError=0;
 for(int64 I=0;I<Approved.Num();I+=2)
 {
  uint16 A=0,B=0;FMemory::Memcpy(&A,Approved.GetData()+I,2);FMemory::Memcpy(&B,Rebuilt.GetData()+I,2);
  const int32 Difference=FMath::Abs(int32(A)-int32(B));Mismatches+=Difference!=0;MaxError=FMath::Max(MaxError,Difference);
 }
 auto Receipt=MakeShared<FJsonObject>();Receipt->SetStringField(TEXT("rebuilt"),Atlas);Receipt->SetNumberField(TEXT("pixel_mismatches"),double(Mismatches));Receipt->SetNumberField(TEXT("max_error_16bit"),MaxError);Receipt->SetBoolField(TEXT("exact_pixels"),Mismatches==0);
 FString Text;FJsonSerializer::Serialize(Receipt,TJsonWriterFactory<>::Create(&Text));TestTrue(TEXT("Pixel evidence saved"),FFileHelper::SaveStringToFile(Text,*(Root/TEXT("28_ApprovedPixels.json"))));
 return TestEqual(TEXT("Rebuilt sheet preserves every approved G16 pixel"),Mismatches,int64(0));
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSourceArtTimeSweepTest,"VFXForge.SourceArt.TimeSweepG16",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSourceArtTimeSweepTest::RunTest(const FString&)
{
 const FString Root=FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
 if(!Root.Contains(TEXT("/VFXForgeBlueprint_UE583_20261009/"))){AddError(TEXT("Lab only"));return false;}
 const auto Plugin=IPluginManager::Get().FindPlugin(TEXT("VFXForge"));if(!Plugin){AddError(TEXT("Plugin missing"));return false;}
 FString XML;if(!FFileHelper::LoadFileToString(XML,*(Plugin->GetBaseDir()/TEXT("Resources/SourceArt/MaskGrayscale.sbs"))))return false;
 // Own synthetic calibration graph: Time directly controls a uniform linear mask.
 XML=XML.Replace(TEXT("{FORGE_JOB_GUID}"),*FGuid::NewGuid().ToString()).Replace(TEXT("const_float1"),TEXT("get_float1")).Replace(TEXT("<constantValueFloat1 v=\"0.25\"/>"),TEXT("<constantValueString v=\"Time\"/>")).Replace(TEXT("v=\"8 8\""),TEXT("v=\"6 6\""));
 XML=XML.Replace(TEXT("<compNodes>"),TEXT("<paraminputs><paraminput><identifier v=\"Time\"/><uid v=\"600\"/><attributes><label v=\"Time\"/></attributes><type v=\"256\"/><defaultValue><constantValueFloat1 v=\"0\"/></defaultValue><defaultWidget><name v=\"slider\"/><options><option><name v=\"min\"/><value v=\"0\"/></option><option><name v=\"max\"/><value v=\"1\"/></option><option><name v=\"default\"/><value v=\"0\"/></option><option><name v=\"clamp\"/><value v=\"1\"/></option><option><name v=\"step\"/><value v=\"0.01\"/></option></options></defaultWidget></paraminput></paraminputs><compNodes>"));
 const FString Parent=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/Overnight04"));const FString Folder=NextProofDirectory(Parent,TEXT("TimeCalibration"));if(Folder.IsEmpty())return false;IFileManager::Get().MakeDirectory(*Folder,true);const FString Source=Folder/TEXT("01_TimeCalibration.sbs");
 if(!FFileHelper::SaveStringToFile(XML,*Source))return false;
 FProfile Profile;FFailure Error;if(!LoadProfile(FPaths::ProjectSavedDir()/TEXT("SourceArtPreflight_20261014/p1b/toolchain.local.json"),Profile,Error)){AddError(Error.Code);return false;}
 FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
 auto Future=Async(EAsyncExecution::ThreadPool,[Source,Folder,Root,Profile]()
 {
  FFlipbookContract C;C.Frames=4;C.Columns=2;C.Rows=2;C.FrameWidth=64;C.FrameHeight=64;C.Padding=1;C.BitDepth=16;C.Graph=TEXT("mask");C.Parameter=TEXT("Time");C.Start=0;C.End=1;C.Power=2;C.Sampling=TEXT("front_loaded");C.LastBlack=true;
  FFailure Failure;FFlipbookExport Result;const bool OK=StageFlipbookExport(Source,Root,Profile,Root/TEXT("Config/ForgeSourceArtWarnings.json"),Folder/TEXT("01_Export"),C,90,Result,Failure);
  FFileHelper::SaveStringToFile(Failure.Code+TEXT("\n")+Failure.Detail,*(Folder/TEXT("result.txt")));
  if(!OK||Result.Samples.Num()!=3||Result.Samples[0]!=0||Result.Samples[1]!=.25||Result.Samples[2]!=1)return false;
  TArray<uint8> Encoded;TArray64<uint8> Raw;auto Image=FModuleManager::GetModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper")).CreateImageWrapper(EImageFormat::PNG);
  if(!FFileHelper::LoadFileToArray(Encoded,*Result.Atlas)||!Image->SetCompressed(Encoded.GetData(),Encoded.Num())||!Image->GetRaw(ERGBFormat::Gray,16,Raw)||Raw.Num()!=132*132*2)return false;
  const int32 Expected[4]={0,16384,65535,0};int64 Errors=0;
  for(int32 Y=0;Y<132;++Y)for(int32 X=0;X<132;++X){uint16 Value=0;FMemory::Memcpy(&Value,Raw.GetData()+(Y*132+X)*2,2);const int32 Cell=(Y/66)*2+X/66;Errors+=FMath::Abs(int32(Value)-Expected[Cell])>1;}
  FFileHelper::SaveStringToFile(TEXT("g16_pixel_errors=")+LexToString(Errors)+TEXT("; samples=0,.25,1; last black; edge extrusion1px; every pixel tested"),*(Folder/TEXT("oracle.txt")));
  FFlipbookExport Refused;C.Parameter=TEXT("MissingTime");
  return Errors==0&&!StageFlipbookExport(Source,Root,Profile,Root/TEXT("Config/ForgeSourceArtWarnings.json"),Folder/TEXT("02_Refused"),C,90,Refused,Failure)&&Failure.Code==TEXT("FLIPBOOK_PARAMETER_NOT_EXPOSED")&&!IFileManager::Get().DirectoryExists(*(Folder/TEXT("02_Refused")));
 });
 ADD_LATENT_AUTOMATION_COMMAND(FWaitSparkleSheet(this,MoveTemp(Future)));return true;
}
#endif
