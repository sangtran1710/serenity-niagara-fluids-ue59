#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "SourceArt/VFXForgeSourceArtJobs.h"
#include "SourceArt/VFXForgeSourceArtDesigner.h"
#include "ForgeSourceLink.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/Package.h"
#include "Misc/PackageName.h"
#include "UObject/SavePackage.h"
#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "IAssetTypeActions.h"
#include "ToolMenuSection.h"
#include "ToolMenus.h"
#include "ContentBrowserMenuContexts.h"
#include "ContentBrowserDataMenuContexts.h"
#include "VFXForgeVFXAssetsToolset.h"
#include "Interfaces/IPluginManager.h"
#include "Windows/WindowsHWrapper.h"
#include "VFXForgeMcpSettings.h"
using namespace VFXForgeSourceArt;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSourceArtLinkIdentityTest,"VFXForge.SourceArt.LinkIdentity",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSourceArtLinkIdentityTest::RunTest(const FString&)
{
 // Registry handlers read the settings object, while the direct service below
 // receives a profile explicitly. Give both the same fixture-local profile;
 // restore the in-memory field on exit and never save user/project settings.
 TGuardValue<FString> ProfileOverride(GetMutableDefault<UVFXForgeMcpSettings>()->SourceArtToolchainProfile,FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("SourceArtPreflight_20261014/p1b/toolchain.local.json")));
 auto HasCreateMenu=[](const TArray<FString>& Paths,bool Modifiable)
 {
  TStrongObjectPtr<UContentBrowserFolderContext> Context(NewObject<UContentBrowserFolderContext>());Context->bCanBeModified=Modifiable;Context->SelectedPackagePaths=Paths;
  // Native SContentBrowser supplies BOTH legacy folder and data folder context.
  // PluginBrowser dereferences the data context even for non-plugin folders.
  TStrongObjectPtr<UContentBrowserDataMenuContext_FolderMenu> DataContext(NewObject<UContentBrowserDataMenuContext_FolderMenu>());DataContext->bCanBeModified=Modifiable;
  FToolMenuContext MenuContext;MenuContext.AddObject(Context.Get());MenuContext.AddObject(DataContext.Get());
  auto* Menu=UToolMenus::Get()->GenerateMenu(TEXT("ContentBrowser.FolderContextMenu"),MenuContext);
  auto* Section=Menu?Menu->FindSection(TEXT("ForgeSourceArt")):nullptr;return Section&&Section->FindEntry(TEXT("ForgeCreateSource"));
 };
 TestTrue(TEXT("Create Source submenu on one writable Game folder"),HasCreateMenu({TEXT("/Game/ForgeSourceArtTests")},true));
 TestFalse(TEXT("No create action on read-only folder"),HasCreateMenu({TEXT("/Game/ForgeSourceArtTests")},false));
 TestFalse(TEXT("No ambiguous multi-folder create action"),HasCreateMenu({TEXT("/Game/A"),TEXT("/Game/B")},true));
 TestFalse(TEXT("No source job creation in engine content"),HasCreateMenu({TEXT("/Engine/Effects")},true));
 FString Manifest,Work;FFailure Error;
 TestTrue(TEXT("Default adjacent placement preview"),PreviewPlacement(FPaths::ProjectDir(),TEXT("/Game/Effects/Sparks"),TEXT("Mask"),TEXT("next_to_assets"),TEXT("SourceArt"),Manifest,Work,Error));
 TestEqual(TEXT("Sources adjacent"),Manifest,FString(TEXT("Content/Effects/Sparks/_Source/Mask.forge.json")));
 TestTrue(TEXT("Work outside Content"),Work.StartsWith(TEXT("Saved/ForgeSourceArt/")));
 TestTrue(TEXT("Separate root retained"),PreviewPlacement(FPaths::ProjectDir(),TEXT("/Game/Effects/Sparks"),TEXT("Mask"),TEXT("separate_root"),TEXT("SourceArt"),Manifest,Work,Error));
 TestFalse(TEXT("Traversal refused"),PreviewPlacement(FPaths::ProjectDir(),TEXT("/Game/../Elsewhere"),TEXT("Mask"),TEXT("next_to_assets"),TEXT("SourceArt"),Manifest,Work,Error));
 TestFalse(TEXT("Separate root cannot be Content"),PreviewPlacement(FPaths::ProjectDir(),TEXT("/Game/Effects/Sparks"),TEXT("Mask"),TEXT("separate_root"),TEXT("Content"),Manifest,Work,Error));
 FVFXForgeToolRegistry ToolRegistry;FVFXForgeVFXAssetsToolset Toolset;Toolset.RegisterTools(ToolRegistry);
 ToolRegistry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString&,const FString&,const FString&,TSharedPtr<FJsonObject>&){return false;}));
 auto Arguments=MakeShared<FJsonObject>();Arguments->SetStringField(TEXT("asset_folder"),TEXT("/Game/Effects/Sparks"));Arguments->SetStringField(TEXT("job_name"),TEXT("Mask"));TSharedPtr<FJsonObject> Response;
 TestTrue(TEXT("Registered preview API"),ToolRegistry.ExecuteTool(TEXT("VFXAssets"),TEXT("preview_source_art_job"),Arguments,Response));
 if(Response){TestTrue(TEXT("No mutation preview"),Response->GetBoolField(TEXT("preview_only")));TestFalse(TEXT("Preferences unchanged"),Response->GetBoolField(TEXT("preferences_changed")));TestEqual(TEXT("Status describes this operation, not stale whole integration"),Response->GetStringField(TEXT("implementation_status")),FString(TEXT("read_only_placement_preview")));TestFalse(TEXT("Preview writes no asset"),Response->GetBoolField(TEXT("asset_written")));TestFalse(TEXT("Preview launches no Designer"),Response->GetBoolField(TEXT("designer_launched")));TestTrue(TEXT("Scope excludes human approval certification"),Response->GetStringField(TEXT("scope")).Contains(TEXT("no human approval")));}
 const FString Directory=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("SourceArtLinkTests")/FGuid::NewGuid().ToString());
 IFileManager::Get().MakeDirectory(*Directory,true);
 const FString Id=FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower);
 const FString Json=TEXT("{\"schema_version\":1,\"job_id\":\"")+Id+TEXT("\",\"application\":\"substance_designer\",\"source\":\"Mask.sbs\",\"outputs\":[{\"kind\":\"texture\",\"format\":\"grayscale8\",\"width\":256,\"height\":256,\"creation_target\":\"/Game/Effects/T_Mask\"}]}");
 const FString File=Directory/TEXT("Mask.forge.json");FFileHelper::SaveStringToFile(Json,*File);
 FJob Job;TestTrue(TEXT("Manifest readable even when source is missing"),ReadManifest(FPaths::ProjectDir(),File,Job,Error));
 TestEqual(TEXT("Format retained"),Job.Format,FString(TEXT("grayscale8")));
 TestEqual(TEXT("Source is manifest relative"),Job.Source,Directory/TEXT("Mask.sbs"));
 auto WithOutputField=[&](const FString& Field){const FString Replacement=TEXT("\"kind\":\"texture\",")+Field;return Json.Replace(TEXT("\"kind\":\"texture\""),*Replacement);};
 FFileHelper::SaveStringToFile(WithOutputField(TEXT("\"texture_group\":\"World\"")),*File);
 TestFalse(TEXT("Unsupported texture group is not silently overridden"),ReadManifest(FPaths::ProjectDir(),File,Job,Error));
 TestEqual(TEXT("Texture group refusal"),Error.Code,FString(TEXT("OUTPUT_CONTRACT_UNSUPPORTED")));
 FFileHelper::SaveStringToFile(WithOutputField(TEXT("\"identifier\":\"basecolor\"")),*File);
 TestFalse(TEXT("Unimplemented export output selection refused"),ReadManifest(FPaths::ProjectDir(),File,Job,Error));
 FFileHelper::SaveStringToFile(WithOutputField(TEXT("\"update_rule\":\"automatic\"")),*File);
 TestFalse(TEXT("Automatic update contract refused"),ReadManifest(FPaths::ProjectDir(),File,Job,Error));
 FFileHelper::SaveStringToFile(WithOutputField(TEXT("\"channel_semantics\":42")),*File);
 TestFalse(TEXT("Malformed channel semantics refused"),ReadManifest(FPaths::ProjectDir(),File,Job,Error));
 FFileHelper::SaveStringToFile(WithOutputField(TEXT("\"channel_semantics\":\"R=coverage\",\"texture_group\":\"Effects\"")),*File);
 TestTrue(TEXT("Supported semantic description retained"),ReadManifest(FPaths::ProjectDir(),File,Job,Error));
 TestEqual(TEXT("Semantic text roundtrip"),Job.Channels,FString(TEXT("R=coverage")));
 const FString RGBAJson=WithOutputField(TEXT("\"srgb\":true,\"compression\":\"masks\"")).Replace(TEXT("grayscale8"),TEXT("rgba8"));
 FFileHelper::SaveStringToFile(RGBAJson,*File);
 TestFalse(TEXT("RGBA mask sRGB drift refused rather than interpreted as linear"),ReadManifest(FPaths::ProjectDir(),File,Job,Error));
 FFileHelper::SaveStringToFile(Json.Replace(TEXT("Mask.sbs"),TEXT("../Mask.sbs")),*File);
 TestFalse(TEXT("Manifest traversal refused"),ReadManifest(FPaths::ProjectDir(),File,Job,Error));
 FFileHelper::SaveStringToFile(Json.Replace(TEXT("\"texture\""),TEXT("\"mesh\"")),*File);
 TestFalse(TEXT("Unsupported output kind refused"),ReadManifest(FPaths::ProjectDir(),File,Job,Error));
 TestEqual(TEXT("Explicit kind error"),Error.Code,FString(TEXT("OUTPUT_KIND_UNSUPPORTED")));
 FFileHelper::SaveStringToFile(Json.Replace(TEXT("\"schema_version\":1"),TEXT("\"schema_version\":2")),*File);
 TestFalse(TEXT("Future schema refused"),ReadManifest(FPaths::ProjectDir(),File,Job,Error));
 FFileHelper::SaveStringToFile(Json,*File);
 const FString PackagePath=TEXT("/Game/ForgeSourceArtTests/SRC_")+FGuid::NewGuid().ToString(EGuidFormats::Digits);
 auto* Package=CreatePackage(*PackagePath);
 TStrongObjectPtr<UForgeSourceLink> Link(NewObject<UForgeSourceLink>(Package,*FPackageName::GetLongPackageAssetName(PackagePath),RF_Public|RF_Standalone));
 FGuid::Parse(Id,Link->JobId);Link->ManifestHint=TEXT("relative/hint.forge.json");
 TestTrue(TEXT("Shortcut is editor-only"),Link->IsEditorOnly());
 FAssetRegistryModule::AssetCreated(Link.Get());
 FSavePackageArgs Args;Args.TopLevelFlags=RF_Public|RF_Standalone;Args.SaveFlags=SAVE_NoError;
 const FString AssetFile=FPackageName::LongPackageNameToFilename(PackagePath,FPackageName::GetAssetPackageExtension());
 IFileManager::Get().MakeDirectory(*FPaths::GetPath(AssetFile),true);
 TestTrue(TEXT("Shortcut native save"),UPackage::SavePackage(Package,Link.Get(),*AssetFile,Args));
 FAssetData Data(Link.Get());FString Tag;
 auto Actions=FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get().GetAssetTypeActionsForClass(UForgeSourceLink::StaticClass()).Pin();
 if(TestTrue(TEXT("Source shortcut actions registered"),Actions.IsValid()))
 {
  FToolMenuSection Section;Actions->GetActions({Link.Get()},Section);
  for(const TCHAR* Name:{TEXT("ForgeSourceOpen"),TEXT("ForgeSourceShowFolder"),TEXT("ForgeSourceCopyPath"),TEXT("ForgeSourceRelocationPreview"),TEXT("ForgeSourceRelocate"),TEXT("ForgeSourceExport"),TEXT("ForgeSourceReviewWarnings"),TEXT("ForgeSourceImport")})TestNotNull(FString(TEXT("Registered human entry "))+Name,Section.FindEntry(Name));
  TestNotNull(TEXT("Source application icon registered"),Actions->GetIconBrush(Data,UForgeSourceLink::StaticClass()->GetFName()));
  TestNotNull(TEXT("Source application thumbnail registered"),Actions->GetThumbnailBrush(Data,UForgeSourceLink::StaticClass()->GetFName()));
 }
 TestTrue(TEXT("Job ID registry tag present"),Data.GetTagValue(TEXT("ForgeSource.JobId"),Tag));
 TestEqual(TEXT("Registry identity"),Tag,Id);
 TestFalse(TEXT("No output contract stored on shortcut"),Data.TagsAndValues.Contains(TEXT("ForgeSource.OutputContract")));
 // Preserve native source files: proxy operations do not own their lifetime.
 TestTrue(TEXT("Manifest unchanged by shortcut save"),IFileManager::Get().FileExists(*File));
 const FString SourceDirectory=FPaths::GetPath(AssetFile)/TEXT("_Source");
 IFileManager::Get().MakeDirectory(*SourceDirectory,true);
 const FString ActualManifest=SourceDirectory/TEXT("Mask.forge.json");
 const FString ActualSource=SourceDirectory/TEXT("Mask.sbs");
 FFileHelper::SaveStringToFile(Json,*ActualManifest);FFileHelper::SaveStringToFile(TEXT("source fixture, not export input"),*ActualSource);
 FString State;
 TestTrue(TEXT("Resolve by Job ID not incorrect hint"),ResolveLink(Link.Get(),Job,State,Error));
 TestEqual(TEXT("Initial placement state"),State,FString(TEXT("export_stale_or_unknown")));
 auto InspectArguments=MakeShared<FJsonObject>();InspectArguments->SetStringField(TEXT("asset_path"),Link->GetPathName());
 TestTrue(TEXT("MCP source inspector only proposes Designer open"),ToolRegistry.ExecuteTool(TEXT("VFXAssets"),TEXT("inspect_source_art_link"),InspectArguments,Response));
 if(Response)
 {
  TestTrue(TEXT("Designer proposal is human-only"),Response->GetBoolField(TEXT("designer_open_human_only")));
  TestFalse(TEXT("MCP did not launch Designer"),Response->GetBoolField(TEXT("designer_launched")));
  TestTrue(TEXT("Proposal has a reason"),!Response->GetStringField(TEXT("designer_open_reason")).IsEmpty());
 }
 const FString MovedFolder=TEXT("/Game/ForgeSourceArtTests/Moved_")+FGuid::NewGuid().ToString(EGuidFormats::Digits);
 auto& Tools=FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
 TestTrue(TEXT("Move shortcut with native asset tools"),Tools.RenameAssets({FAssetRenameData(TWeakObjectPtr<UObject>(Link.Get()),MovedFolder,TEXT("SRC_Renamed"))}));
 TestTrue(TEXT("Resolve after move"),ResolveLink(Link.Get(),Job,State,Error));
 TestEqual(TEXT("Move does not relocate source"),State,FString(TEXT("source_not_with_assets")));
 TestTrue(TEXT("Source remains at original location"),IFileManager::Get().FileExists(*ActualSource));
 FProfile Profile;FRelocationPreview Relocation;
 if(!LoadProfile(FPaths::ProjectSavedDir()/TEXT("SourceArtPreflight_20261014/p1b/toolchain.local.json"),Profile,Error)){AddError(Error.Code);return false;}
 TestFalse(TEXT("Malformed source cannot produce a relocation map"),PreviewSourceRelocation(Link.Get(),Profile,Relocation,Error));
 const auto Plugin=IPluginManager::Get().FindPlugin(TEXT("VFXForge"));
 if(!Plugin||IFileManager::Get().Copy(*ActualSource,*(Plugin->GetBaseDir()/TEXT("Resources/SourceArt/MaskGrayscale.sbs")),true)!=COPY_OK){AddError(TEXT("Owned relocation source fixture setup failed"));return false;}
 FString BeforeSource,BeforeManifest;HashFile(ActualSource,BeforeSource,Error);HashFile(ActualManifest,BeforeManifest,Error);const bool BeforeDirty=Link->GetOutermost()->IsDirty();
 TestTrue(TEXT("Moved shortcut has read-only relocation preview"),PreviewSourceRelocation(Link.Get(),Profile,Relocation,Error));
 TestEqual(TEXT("Starter preview includes exact SBS and manifest"),Relocation.Files.Num(),2);TestEqual(TEXT("Targets align one to one"),Relocation.TargetFiles.Num(),2);
 TestTrue(TEXT("Target beside moved shortcut"),Relocation.TargetFolder.EndsWith(FPaths::GetCleanFilename(MovedFolder)+TEXT("/_Source")));
 TestFalse(TEXT("Preview never creates destination folder"),IFileManager::Get().DirectoryExists(*Relocation.TargetFolder));
 FString AfterSource,AfterManifest;HashFile(ActualSource,AfterSource,Error);HashFile(ActualManifest,AfterManifest,Error);TestEqual(TEXT("Preview source hash preserved"),AfterSource,BeforeSource);TestEqual(TEXT("Preview manifest hash preserved"),AfterManifest,BeforeManifest);TestEqual(TEXT("Preview shortcut dirty state preserved"),Link->GetOutermost()->IsDirty(),BeforeDirty);
 if(Relocation.TargetFiles.Num()!=2){AddError(TEXT("Relocation map unavailable; no collision fixture created"));return false;}
 auto RelocationArguments=MakeShared<FJsonObject>();RelocationArguments->SetStringField(TEXT("asset_path"),Link->GetPathName());
 TestTrue(TEXT("Registered relocation preview passes without a mutation approval gate"),ToolRegistry.ExecuteTool(TEXT("VFXAssets"),TEXT("preview_source_art_relocation"),RelocationArguments,Response));
 if(Response&&Response->HasField(TEXT("files")))
 {
  TestTrue(TEXT("MCP relocation is preview only"),Response->GetBoolField(TEXT("preview_only")));
  TestFalse(TEXT("MCP relocation cannot approve"),Response->GetBoolField(TEXT("approved")));TestFalse(TEXT("MCP relocation moves no files"),Response->GetBoolField(TEXT("files_moved")));
  TestFalse(TEXT("MCP relocation does not launch Designer"),Response->GetBoolField(TEXT("designer_launched")));TestFalse(TEXT("External consumers not certified"),Response->GetBoolField(TEXT("external_consumers_verified")));
  const auto& Map=Response->GetArrayField(TEXT("files"));TestEqual(TEXT("MCP and menu service same file count"),Map.Num(),Relocation.Files.Num());
  for(int32 I=0;I<FMath::Min(Map.Num(),Relocation.Files.Num());++I){const auto Entry=Map[I]->AsObject();TestEqual(TEXT("Exact source map"),Entry->GetStringField(TEXT("source")),Relocation.Files[I].Canonical);TestEqual(TEXT("Exact target map"),Entry->GetStringField(TEXT("target")),Relocation.TargetFiles[I]);TestEqual(TEXT("Exact source hash"),Entry->GetStringField(TEXT("sha256")),Relocation.Files[I].SHA256);}
  TestFalse(TEXT("Read-only preview has no approval token"),Response->HasField(TEXT("plan_token")));
 }
 HashFile(ActualSource,AfterSource,Error);HashFile(ActualManifest,AfterManifest,Error);TestEqual(TEXT("MCP source bytes untouched"),AfterSource,BeforeSource);TestEqual(TEXT("MCP manifest bytes untouched"),AfterManifest,BeforeManifest);TestEqual(TEXT("MCP dirty flag untouched"),Link->GetOutermost()->IsDirty(),BeforeDirty);
 TestFalse(TEXT("MCP preview creates no target folder"),IFileManager::Get().DirectoryExists(*Relocation.TargetFolder));
 RelocationArguments->SetBoolField(TEXT("approve"),true);TestFalse(TEXT("MCP relocation rejects undeclared human approval"),ToolRegistry.ExecuteTool(TEXT("VFXAssets"),TEXT("preview_source_art_relocation"),RelocationArguments,Response));RelocationArguments->RemoveField(TEXT("approve"));
 const auto* SourceTarget=Relocation.TargetFiles.FindByPredicate([](const FString& Path){return Path.EndsWith(TEXT(".sbs"));});
 if(!SourceTarget){AddError(TEXT("SBS collision target absent"));return false;}
 const FString Collision=*SourceTarget;IFileManager::Get().MakeDirectory(*FPaths::GetPath(Collision),true);FFileHelper::SaveStringToFile(TEXT("Owned destination collision, must not overwrite"),*Collision);
 TestFalse(TEXT("Existing destination file refuses preview"),PreviewSourceRelocation(Link.Get(),Profile,Relocation,Error));TestEqual(TEXT("Explicit collision reason"),Error.Code,FString(TEXT("SOURCE_RELOCATION_TARGET_EXISTS")));
 TestFalse(TEXT("Registered API propagates destination collision"),ToolRegistry.ExecuteTool(TEXT("VFXAssets"),TEXT("preview_source_art_relocation"),RelocationArguments,Response));if(Response)TestEqual(TEXT("MCP collision code preserved"),Response->GetStringField(TEXT("error_code")),FString(TEXT("SOURCE_RELOCATION_TARGET_EXISTS")));
 // Only the single newly created collision file is removed; folder retained.
 TestTrue(TEXT("Owned collision file removed"),IFileManager::Get().Delete(*Collision));
 TestTrue(TEXT("Destination folder without collisions is inspectable"),PreviewSourceRelocation(Link.Get(),Profile,Relocation,Error));
 FString Starter;if(!FFileHelper::LoadFileToString(Starter,*ActualSource)){AddError(TEXT("Owned starter snapshot unreadable"));return false;}
 const FString LibraryFixture=FPaths::ProjectSavedDir()/TEXT("SourceArtPreflight_20261014/p1b/gray");
 const FString Bitmap=SourceDirectory/TEXT("input.png");
 if(IFileManager::Get().Copy(*ActualSource,*(LibraryFixture/TEXT("mask.sbs")),true)!=COPY_OK||IFileManager::Get().Copy(*Bitmap,*(LibraryFixture/TEXT("input.png")),false)!=COPY_OK){AddError(TEXT("Owned relative library fixture copy failed"));return false;}
 TestTrue(TEXT("Real library graph with relative bitmap has relocation map"),PreviewSourceRelocation(Link.Get(),Profile,Relocation,Error));
 TestEqual(TEXT("Map includes SBS manifest and bitmap, not library packages"),Relocation.Files.Num(),3);
 TestTrue(TEXT("Library packages remain explicit warnings"),Relocation.Warnings.ContainsByPredicate([](const FString& Item){return Item.StartsWith(TEXT("Standard-library dependency"));}));
 FString LibraryText;if(!FFileHelper::LoadFileToString(LibraryText,*ActualSource)){AddError(TEXT("Owned library source unreadable"));return false;}
 if(!FFileHelper::SaveStringToFile(LibraryText+TEXT("\n"),*ActualSource)){AddError(TEXT("Owned mutation failed"));return false;}
 TestFalse(TEXT("Source changed after preview invalidates its snapshot"),VerifySnapshot(Relocation.Files,Error));TestEqual(TEXT("Stale relocation snapshot error"),Error.Code,FString(TEXT("SOURCE_CHANGED")));
 const FString Absolute=LibraryText.Replace(TEXT("<filepath v=\"input.png\""),*(TEXT("<filepath v=\"")+Bitmap+TEXT("\"")));
 TestTrue(TEXT("Fixture actually substituted absolute bitmap reference"),Absolute!=LibraryText);
 FFileHelper::SaveStringToFile(Absolute,*ActualSource);
 TestFalse(TEXT("Absolute project bitmap reference refuses relocation"),PreviewSourceRelocation(Link.Get(),Profile,Relocation,Error));TestEqual(TEXT("Absolute reference has specific reason"),Error.Code,FString(TEXT("SOURCE_RELOCATION_ABSOLUTE_REFERENCE")));
 TArray<FDependency> ExportSnapshot;TestTrue(TEXT("Normal export snapshot retains existing absolute-reference support"),Snapshot(ActualSource,FPaths::ProjectDir(),Profile,ExportSnapshot,Error));
 FFileHelper::SaveStringToFile(LibraryText,*ActualSource);
 const FString OtherId=FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower),OtherManifest=SourceDirectory/TEXT("Other.forge.json"),OtherSource=SourceDirectory/TEXT("Other.sbs");
 const FString OtherJson=Json.Replace(*Id,*OtherId).Replace(TEXT("Mask.sbs"),TEXT("Other.sbs"));
 FFileHelper::SaveStringToFile(OtherJson,*OtherManifest);FFileHelper::SaveStringToFile(Starter,*OtherSource);
 TestTrue(TEXT("Unrelated job in same folder is not treated as shared data"),PreviewSourceRelocation(Link.Get(),Profile,Relocation,Error));
 TestTrue(TEXT("Incoming consumer snapshot actually collected"),!Relocation.ConsumerSnapshot.IsEmpty());
 FFileHelper::SaveStringToFile(LibraryText,*OtherSource);
 TestFalse(TEXT("Same-folder shared bitmap refuses relocation"),PreviewSourceRelocation(Link.Get(),Profile,Relocation,Error));TestEqual(TEXT("Shared bitmap reason identifies real dependency"),Error.Code,FString(TEXT("SOURCE_RELOCATION_SHARED_DEPENDENCY")));
 const FString Remote=FPaths::GetPath(SourceDirectory)/(TEXT("Consumer_")+FGuid::NewGuid().ToString(EGuidFormats::Digits));IFileManager::Get().MakeDirectory(*Remote,true);
 const FString RemoteManifest=Remote/TEXT("Other.forge.json"),RemoteSource=Remote/TEXT("Other.sbs");
 if(!IFileManager::Get().Move(*RemoteManifest,*OtherManifest,false)||!IFileManager::Get().Move(*RemoteSource,*OtherSource,false)){AddError(TEXT("Owned consumer fixture move failed"));return false;}
 FFileHelper::SaveStringToFile(Absolute,*RemoteSource);
 TestFalse(TEXT("Cross-folder incoming bitmap reference also refuses relocation"),PreviewSourceRelocation(Link.Get(),Profile,Relocation,Error));TestEqual(TEXT("Cross-folder dependency identified"),Error.Code,FString(TEXT("SOURCE_RELOCATION_SHARED_DEPENDENCY")));
 FFileHelper::SaveStringToFile(TEXT("invalid owned consumer XML"),*RemoteSource);
 TestFalse(TEXT("Unresolved consumer is not absence of ownership"),PreviewSourceRelocation(Link.Get(),Profile,Relocation,Error));TestEqual(TEXT("Unresolved consumer has explicit reason"),Error.Code,FString(TEXT("SOURCE_RELOCATION_CONSUMER_UNRESOLVED")));
 TestTrue(TEXT("Owned consumer manifest removed"),IFileManager::Get().Delete(*RemoteManifest));TestTrue(TEXT("Owned consumer SBS removed"),IFileManager::Get().Delete(*RemoteSource));
 TestTrue(TEXT("Owned source restored to starter"),FFileHelper::SaveStringToFile(Starter,*ActualSource));
 TestTrue(TEXT("Only newly copied test bitmap removed"),IFileManager::Get().Delete(*Bitmap));
 TStrongObjectPtr<UObject> Duplicate(Tools.DuplicateAsset(TEXT("SRC_Copy"),MovedFolder,Link.Get()));
 if(TestNotNull(TEXT("Duplicate shortcut"),Duplicate.Get()))
 {
  TestFalse(TEXT("Duplicate refuses resolution"),ResolveLink(Link.Get(),Job,State,Error));
  TestEqual(TEXT("Duplicate state"),State,FString(TEXT("ambiguous_binding")));
  TestFalse(TEXT("Duplicate also refuses relocation preview"),PreviewSourceRelocation(Link.Get(),Profile,Relocation,Error));
 // This is registry visibility only, NOT acceptance of native asset deletion.
  FAssetRegistryModule::AssetDeleted(Duplicate.Get());Duplicate->ClearFlags(RF_Public|RF_Standalone);
 }
 TestTrue(TEXT("Original resolves after duplicate removed"),ResolveLink(Link.Get(),Job,State,Error));
 const FString RelocationScope=TEXT("relocation-fixture-")+FGuid::NewGuid().ToString();FRelocationPlan MovePlan;FRelocationReceipt MoveReceipt;
 if(!PlanSourceRelocation(RelocationScope,Link.Get(),Profile,MovePlan,Error)){AddError(Error.Code+Error.Detail);return false;}
 TestFalse(TEXT("Relocation without approval refuses"),ApplySourceRelocation(RelocationScope,MovePlan.Token,MoveReceipt));TestEqual(TEXT("Approval gate code"),MoveReceipt.Failure.Code,FString(TEXT("RELOCATION_NOT_APPROVED")));
 TestFalse(TEXT("Another session cannot approve relocation"),ApproveSourceRelocation(TEXT("wrong-session"),MovePlan.Token,true,Error));
 TestFalse(TEXT("No source/external-consumer acknowledgement refuses approval"),ApproveSourceRelocation(RelocationScope,MovePlan.Token,false,Error));
 if(!ApproveSourceRelocation(RelocationScope,MovePlan.Token,true,Error)){AddError(Error.Code);return false;}
 HANDLE ManifestLock=CreateFileW(*ActualManifest,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
 if(ManifestLock==INVALID_HANDLE_VALUE){AddError(TEXT("Owned manifest denial handle failed"));return false;}
 const bool MovedWhileLocked=ApplySourceRelocation(RelocationScope,MovePlan.Token,MoveReceipt);CloseHandle(ManifestLock);
 TestFalse(TEXT("Manifest failure after moving SBS never reports success"),MovedWhileLocked);TestEqual(TEXT("Native failed move code"),MoveReceipt.Failure.Code,FString(TEXT("RELOCATION_MOVE_FAILED")));TestTrue(TEXT("Fault actually moved at least one file before rollback"),MoveReceipt.MovedFiles.Num()>0);TestTrue(TEXT("Partial source move rollback verified"),MoveReceipt.RecoveryVerified);
 TestTrue(TEXT("Original source and manifest remain after rollback"),IFileManager::Get().FileExists(*ActualSource)&&IFileManager::Get().FileExists(*ActualManifest));
 TestTrue(TEXT("Failed relocation receipt retained"),IFileManager::Get().FileExists(*MoveReceipt.File));
 if(!PlanSourceRelocation(RelocationScope,Link.Get(),Profile,MovePlan,Error)||!ApproveSourceRelocation(RelocationScope,MovePlan.Token,true,Error)){AddError(Error.Code+Error.Detail);return false;}
 FFileHelper::SaveStringToFile(Starter+TEXT("\n"),*ActualSource);
 TestFalse(TEXT("Changed source refuses approved relocation"),ApplySourceRelocation(RelocationScope,MovePlan.Token,MoveReceipt));TestEqual(TEXT("Stale relocation reason"),MoveReceipt.Failure.Code,FString(TEXT("RELOCATION_PLAN_STALE")));FFileHelper::SaveStringToFile(Starter,*ActualSource);
 if(!PlanSourceRelocation(RelocationScope,Link.Get(),Profile,MovePlan,Error)||!ApproveSourceRelocation(RelocationScope,MovePlan.Token,true,Error)||!ApplySourceRelocation(RelocationScope,MovePlan.Token,MoveReceipt)){AddError(Error.Code+Error.Detail+MoveReceipt.Failure.Code+MoveReceipt.Failure.Detail);return false;}
 TestEqual(TEXT("Approved relocation applied"),MoveReceipt.Status,FString(TEXT("applied")));TestFalse(TEXT("Consumed relocation plan cannot run twice"),ApplySourceRelocation(RelocationScope,MovePlan.Token,MoveReceipt));
 TestTrue(TEXT("Same Job ID resolves relocated source"),ResolveLink(Link.Get(),Job,State,Error));TestFalse(TEXT("Relocated job no longer displaced"),State==TEXT("source_not_with_assets"));TestEqual(TEXT("Relocation preserves Job ID"),Job.Id,Link->JobId);
 TestFalse(TEXT("Original manifest removed by actual move"),IFileManager::Get().FileExists(*ActualManifest));TestFalse(TEXT("Original source removed by actual move"),IFileManager::Get().FileExists(*ActualSource));
 HashFile(Job.Source,AfterSource,Error);HashFile(Job.Manifest,AfterManifest,Error);TestEqual(TEXT("Moved source retains original SHA"),AfterSource,BeforeSource);TestEqual(TEXT("Moved manifest retains original SHA"),AfterManifest,BeforeManifest);
 FAssetRegistryModule::AssetDeleted(Link.Get());Link->ClearFlags(RF_Public|RF_Standalone);
 TestTrue(TEXT("Deleting proxy visibility never deletes relocated source"),IFileManager::Get().FileExists(*Job.Source)&&IFileManager::Get().FileExists(*Job.Manifest));
 // Persist a separate owned, displaced shortcut for fresh live-MCP read-only
 // acceptance. No move token/approval is kept and no source is relocated here.
 const FString PreviewName=TEXT("RelocationPreview_")+FGuid::NewGuid().ToString(EGuidFormats::Digits);
 const FString PreviewFolder=TEXT("/Game/ForgeSourceArtTests/")+PreviewName;
 FCreatePlan PreviewCreate;FCreateReceipt PreviewReceipt;
 if(!PlanCreate(TEXT("relocation-preview-fixture"),PreviewFolder,PreviewName,TEXT("grayscale8"),256,false,true,PreviewCreate,Error)||!ApplyCreate(TEXT("relocation-preview-fixture"),PreviewCreate.Token,PreviewReceipt)){AddError(Error.Code+PreviewReceipt.Failure.Code);return false;}
 TStrongObjectPtr<UForgeSourceLink> PreviewLink(LoadObject<UForgeSourceLink>(nullptr,*PreviewReceipt.ShortcutPath));if(!TestNotNull(TEXT("Persisted read-only MCP preview fixture"),PreviewLink.Get()))return false;
 if(!Tools.RenameAssets({FAssetRenameData(TWeakObjectPtr<UObject>(PreviewLink.Get()),PreviewFolder/TEXT("Moved"),TEXT("SRC_Displaced"))})){AddError(TEXT("Owned preview fixture rename failed"));return false;}
 if(!PreviewSourceRelocation(PreviewLink.Get(),Profile,Relocation,Error)){AddError(Error.Code+Error.Detail);return false;}
 TestFalse(TEXT("Persisted preview fixture does not move source"),IFileManager::Get().DirectoryExists(*Relocation.TargetFolder));
 AddInfo(TEXT("Fresh live-MCP relocation preview fixture: ")+PreviewLink->GetPathName());
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSourceArtDesignerPolicyTest,"VFXForge.SourceArt.DesignerOpenPolicy",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSourceArtDesignerPolicyTest::RunTest(const FString&)
{
 const FString Source=TEXT("D:/Project with spaces/Textures/_Source/Mặt nạ.sbs");TArray<FDesignerOpenRecord> Records;
 const FDesignerProcess A{10,100},B{20,200};
 TestTrue(TEXT("No process allows human launch"),DecideDesignerOpen(Source,{},true,Records).Action==EDesignerOpenAction::Launch);
 TestTrue(TEXT("One unrecorded process allows human launch"),DecideDesignerOpen(Source,{A},true,Records).Action==EDesignerOpenAction::Launch);
 Records.Add({Source,A,FDateTime::UtcNow()});
 auto Repeat=DecideDesignerOpen(TEXT("D:\\Project with spaces\\Textures\\_Source\\Mặt nạ.sbs"),{A},true,Records);
 TestTrue(TEXT("Recorded path with Unicode/slashes warns, no repeat launch"),Repeat.Action==EDesignerOpenAction::SwitchWindow);TestEqual(TEXT("Repeat identifies same PID"),Repeat.PID,uint32(10));
 TestTrue(TEXT("Two simulated processes require manual routing"),DecideDesignerOpen(Source,{A,B},true,Records).Action==EDesignerOpenAction::ManualOnly);
 TestTrue(TEXT("Incomplete enumeration fails closed"),DecideDesignerOpen(Source,{A},false,Records).Action==EDesignerOpenAction::ManualOnly);
 TestTrue(TEXT("Exited PID expires record"),DecideDesignerOpen(Source,{},true,Records).Action==EDesignerOpenAction::Launch);TestEqual(TEXT("Dead records removed"),Records.Num(),0);
 Records.Add({Source,A,FDateTime::UtcNow()});
 TestTrue(TEXT("Reused PID with new process birth is not an old recorded session"),DecideDesignerOpen(Source,{{10,101}},true,Records).Action==EDesignerOpenAction::Launch);TestEqual(TEXT("Old PID identity removed"),Records.Num(),0);
 TestTrue(TEXT("A different file is not a repeat"),DecideDesignerOpen(Source+TEXT(".new"),{A},true,Records).Action==EDesignerOpenAction::Launch);
 AddInfo(TEXT("Policy-only fixture: no Designer launched, no GUI/package state changed; actual two-session routing is not certified"));return true;
}
#endif
