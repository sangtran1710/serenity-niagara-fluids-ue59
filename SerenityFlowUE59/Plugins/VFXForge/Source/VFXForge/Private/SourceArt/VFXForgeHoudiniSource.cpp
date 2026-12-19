#include "VFXForgeHoudiniSource.h"
#include "ForgeHoudiniSource.h"
#include "VFXForgeSourceArtJobs.h"
#include "VFXForgeMcpSettings.h"
#include "VFXForgeMcpServer.h"
#include "VFXForgeToolRegistry.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/StrongObjectPtr.h"
#include "Serialization/JsonSerializer.h"
#include "HAL/FileManager.h"
#include "Windows/WindowsHWrapper.h"

using VFXForgeSourceArt::FFailure;
namespace VFXForgeHoudiniSource
{
static TMap<FString,FPlan> Plans;
static bool Fail(FFailure& E,const TCHAR* Code,const FString& Detail){E={Code,Detail};return false;}
static bool SaveJson(const TSharedRef<FJsonObject>& J,const FString& File,bool NoReplace=false)
{
 FString T;FJsonSerializer::Serialize(J,TJsonWriterFactory<>::Create(&T));return FFileHelper::SaveStringToFile(T,*File,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,&IFileManager::Get(),NoReplace?FILEWRITE_NoReplaceExisting:0);
}
static bool FreeDestinations(const FPlan& P,FFailure& E)
{
 for(const auto& File:{P.Source,P.Manifest,FPackageName::LongPackageNameToFilename(P.Package,FPackageName::GetAssetPackageExtension())})
 {
  if(!VFXForgeSourceArt::ValidateProjectWritePath(P.Project,File,E))return false;
  if(IFileManager::Get().FileExists(*File)||IFileManager::Get().DirectoryExists(*File))return Fail(E,TEXT("HOUDINI_DESTINATION_EXISTS"),File);
 }
 if(FindObject<UPackage>(nullptr,*P.Package))return Fail(E,TEXT("HOUDINI_DESTINATION_EXISTS"),P.Package);
 return true;
}
void Discard(const FString& Scope,const FString& Token){const auto* P=Plans.Find(Token);if(P&&P->Scope==Scope)Plans.Remove(Token);}
bool Plan(const FString& Scope,const FString& Folder,const FString& Name,FPlan& Out,FFailure& E)
{
 Out={};E={};if(!IsInGameThread()||Scope.IsEmpty())return Fail(E,TEXT("HOUDINI_SCOPE_REQUIRED"),TEXT("Authenticated request or editor action required"));
 const auto* Settings=GetDefault<UVFXForgeMcpSettings>();FString Relative,Work;
 Out.Project=FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
 if(!VFXForgeSourceArt::PreviewPlacement(Out.Project,Folder,Name,Settings->SourceArtPlacement,Settings->SourceArtRoot,Relative,Work,E))return false;
 Relative.RemoveFromEnd(TEXT(".forge.json"));Relative+=TEXT(".houdini-source.json");
 Out.Manifest=Out.Project/Relative;Out.Source=FPaths::GetPath(Out.Manifest)/(Name+TEXT(".hip"));Out.Package=Folder/(TEXT("SRC_")+Name);Out.Id=FGuid::NewGuid();
 auto Plugin=IPluginManager::Get().FindPlugin(TEXT("VFXForge"));if(!Plugin)return Fail(E,TEXT("HOUDINI_TEMPLATE_MISSING"),TEXT("Plugin unavailable"));
 Out.Template=Plugin->GetBaseDir()/TEXT("Resources/SourceArt/HoudiniBlank_22_0_368.hip");
 if(!VFXForgeSourceArt::HashFile(Out.Template,Out.TemplateHash,E)||!FreeDestinations(Out,E))return false;
 const double Now=FPlatformTime::Seconds();for(auto It=Plans.CreateIterator();It;++It)if(It.Value().Expires<Now)It.RemoveCurrent();
 if(Plans.Num()>=8)return Fail(E,TEXT("HOUDINI_PLAN_LIMIT"),TEXT("Close previous creation windows or wait for plan expiry"));
 Out.Token=FGuid::NewGuid().ToString();Out.Scope=Scope;Out.Expires=Now+600;Plans.Add(Out.Token,Out);return true;
}
bool Create(const FString& Scope,const FString& Token,FString& AssetPath,FString& Receipt,FFailure& E)
{
 AssetPath.Reset();Receipt.Reset();E={};if(!IsInGameThread()||Scope.IsEmpty())return Fail(E,TEXT("HOUDINI_SCOPE_REQUIRED"),TEXT("Game-thread owner required"));
 const auto* Found=Plans.Find(Token);if(!Found||Found->Expires<FPlatformTime::Seconds())return Fail(E,TEXT("HOUDINI_PLAN_EXPIRED"),Token);
 if(Found->Scope!=Scope)return Fail(E,TEXT("HOUDINI_WRONG_SESSION"),Token);
 const FPlan P=*Found;Plans.Remove(Token);FString CurrentHash;
 if(P.Project!=FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()))return Fail(E,TEXT("HOUDINI_PROJECT_CHANGED"),P.Project);
 const FString LockDir=P.Project/TEXT("Saved/ForgeSourceArt");
 if(!VFXForgeSourceArt::ValidateProjectWritePath(P.Project,LockDir/TEXT(".writer.lock"),E)||!IFileManager::Get().MakeDirectory(*LockDir,true))return false;
 HANDLE Lock=CreateFileW(*(LockDir/TEXT(".writer.lock")),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,nullptr);
 if(Lock==INVALID_HANDLE_VALUE)return Fail(E,TEXT("SOURCE_ART_BUSY"),TEXT("Source-art writer lock unavailable"));
 struct FLockGuard{HANDLE Value;~FLockGuard(){CloseHandle(Value);}} Guard{Lock};
 if(!FreeDestinations(P,E)||!VFXForgeSourceArt::HashFile(P.Template,CurrentHash,E))return false;
 if(CurrentHash!=P.TemplateHash)return Fail(E,TEXT("HOUDINI_TEMPLATE_CHANGED"),P.Template);
 Receipt=P.Project/TEXT("Saved/ForgeSourceArt")/P.Id.ToString(EGuidFormats::DigitsWithHyphensLower)/TEXT("create.houdini.receipt.json");
 if(!VFXForgeSourceArt::ValidateProjectWritePath(P.Project,Receipt,E)||!IFileManager::Get().MakeDirectory(*FPaths::GetPath(Receipt),true))return Fail(E,TEXT("HOUDINI_RECEIPT_FAILED"),Receipt);
 auto J=MakeShared<FJsonObject>();J->SetStringField(TEXT("job_id"),P.Id.ToString(EGuidFormats::DigitsWithHyphensLower));J->SetStringField(TEXT("source"),P.Source);J->SetStringField(TEXT("manifest"),P.Manifest);J->SetStringField(TEXT("package"),P.Package);J->SetStringField(TEXT("status"),TEXT("prepared"));
 if(!SaveJson(J,Receipt,true))return Fail(E,TEXT("HOUDINI_RECEIPT_FAILED"),Receipt);
 auto Partial=[&](const TCHAR* Code,const FString& Detail){J->SetStringField(TEXT("status"),TEXT("partial_failure"));J->SetStringField(TEXT("error"),Detail);SaveJson(J,Receipt);return Fail(E,Code,Detail+TEXT("; inspect receipt: ")+Receipt);};
 if(!IFileManager::Get().MakeDirectory(*FPaths::GetPath(P.Source),true)||!FreeDestinations(P,E))return Partial(TEXT("HOUDINI_SOURCE_DIRECTORY_FAILED"),E.Detail);
 TArray<uint8> Bytes;if(!FFileHelper::LoadFileToArray(Bytes,*P.Template)||!FFileHelper::SaveArrayToFile(Bytes,*P.Source,&IFileManager::Get(),FILEWRITE_NoReplaceExisting))return Partial(TEXT("HOUDINI_SOURCE_CREATE_FAILED"),P.Source);
 auto M=MakeShared<FJsonObject>();M->SetNumberField(TEXT("schema_version"),1);M->SetStringField(TEXT("application"),TEXT("houdini"));M->SetStringField(TEXT("job_id"),P.Id.ToString(EGuidFormats::DigitsWithHyphensLower));M->SetStringField(TEXT("source"),FPaths::GetCleanFilename(P.Source));M->SetStringField(TEXT("template_version"),TEXT("blank_22.0.368_commercial_v1"));M->SetStringField(TEXT("template_sha256"),P.TemplateHash);M->SetNumberField(TEXT("fps"),24);M->SetNumberField(TEXT("start_frame"),1);M->SetNumberField(TEXT("end_frame"),120);M->SetStringField(TEXT("units"),TEXT("meters"));M->SetStringField(TEXT("up_axis"),TEXT("Y"));M->SetStringField(TEXT("outputs"),TEXT("none; author/export explicitly in Houdini"));
 if(!SaveJson(M,P.Manifest,true))return Partial(TEXT("HOUDINI_MANIFEST_CREATE_FAILED"),P.Manifest);
 auto* Package=CreatePackage(*P.Package);TStrongObjectPtr<UForgeHoudiniSource> Link(NewObject<UForgeHoudiniSource>(Package,*FPackageName::GetLongPackageAssetName(P.Package),RF_Public|RF_Standalone));
 Link->JobId=P.Id;Link->ManifestRelative=P.Manifest;FPaths::MakePathRelativeTo(Link->ManifestRelative,*(P.Project+TEXT("/")));Package->MarkPackageDirty();FAssetRegistryModule::AssetCreated(Link.Get());
 FSavePackageArgs Args;Args.TopLevelFlags=RF_Public|RF_Standalone;Args.SaveFlags=SAVE_NoError;
 if(!UPackage::SavePackage(Package,Link.Get(),*FPackageName::LongPackageNameToFilename(P.Package,FPackageName::GetAssetPackageExtension()),Args))return Partial(TEXT("HOUDINI_LINK_SAVE_FAILED"),P.Package);
 AssetPath=Link->GetPathName();J->SetStringField(TEXT("asset_path"),AssetPath);J->SetStringField(TEXT("status"),TEXT("created"));
 if(!SaveJson(J,Receipt))return Fail(E,TEXT("HOUDINI_RECEIPT_FAILED"),Receipt);return true;
}
bool Resolve(const UForgeHoudiniSource* Link,FString& Source,FFailure& E)
{
 Source.Reset();E={};if(!Link||!Link->JobId.IsValid()||!FPaths::IsRelative(Link->ManifestRelative))return Fail(E,TEXT("HOUDINI_LINK_INVALID"),TEXT("Missing project-relative manifest identity"));
 const FString Root=FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()),File=Root/Link->ManifestRelative;
 if(!VFXForgeSourceArt::ValidateProjectWritePath(Root,File,E))return false;
 FString ActualManifest,ExpectedManifest=FPaths::ConvertRelativePathToFull(File);FPaths::NormalizeFilename(ExpectedManifest);FPaths::CollapseRelativeDirectories(ExpectedManifest);
 if(!VFXForgeSourceArt::CanonicalPath(File,ActualManifest)||!ActualManifest.Equals(ExpectedManifest,ESearchCase::IgnoreCase))return Fail(E,TEXT("HOUDINI_MANIFEST_MISSING_OR_REPARSE"),File);
 FString Text;TSharedPtr<FJsonObject> J;
 if(IFileManager::Get().FileSize(*File)>65536||!FFileHelper::LoadFileToString(Text,*File)||!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),J)||!J)return Fail(E,TEXT("HOUDINI_MANIFEST_INVALID"),File);
 FString Id,App,Name;double Version=0;
 if(!J->TryGetNumberField(TEXT("schema_version"),Version)||Version!=1||!J->TryGetStringField(TEXT("application"),App)||App!=TEXT("houdini")||!J->TryGetStringField(TEXT("job_id"),Id)||Id!=Link->JobId.ToString(EGuidFormats::DigitsWithHyphensLower)||!J->TryGetStringField(TEXT("source"),Name)||Name!=FPaths::GetCleanFilename(Name)||!Name.EndsWith(TEXT(".hip")))return Fail(E,TEXT("HOUDINI_MANIFEST_INVALID"),File);
 const FString Candidate=FPaths::GetPath(File)/Name;if(!VFXForgeSourceArt::ValidateProjectWritePath(Root,Candidate,E))return false;
 if(!VFXForgeSourceArt::CanonicalPath(Candidate,Source))return Fail(E,TEXT("HOUDINI_SOURCE_MISSING"),Candidate);
 FString ExpectedSource=FPaths::ConvertRelativePathToFull(Candidate);FPaths::NormalizeFilename(ExpectedSource);FPaths::CollapseRelativeDirectories(ExpectedSource);
 if(!Source.Equals(ExpectedSource,ESearchCase::IgnoreCase)){Source.Reset();return Fail(E,TEXT("HOUDINI_SOURCE_REPARSE_REFUSED"),Candidate);}
 return true;
}
bool PrepareLaunch(const UForgeHoudiniSource* Link,const FString& ProfileFile,FString& Executable,FString& Arguments,FFailure& E)
{
 Executable.Reset();Arguments.Reset();FString Source;if(!Resolve(Link,Source,E))return false;
 FString Text,Requested;TSharedPtr<FJsonObject> J;
 if(IFileManager::Get().FileSize(*ProfileFile)>65536||!FFileHelper::LoadFileToString(Text,*ProfileFile)||!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),J)||!J||!J->TryGetStringField(TEXT("houdini"),Requested))return Fail(E,TEXT("HOUDINI_EXECUTABLE_REQUIRED"),TEXT("Set field houdini in the local Source Art toolchain profile to an absolute H22 GUI executable"));
 if(FPaths::IsRelative(Requested)||Requested.Contains(TEXT("\""))||Source.Contains(TEXT("\""))||!VFXForgeSourceArt::CanonicalPath(Requested,Executable))return Fail(E,TEXT("HOUDINI_EXECUTABLE_INVALID"),Requested);
 const FString Name=FPaths::GetCleanFilename(Executable).ToLower();
 if(Name!=TEXT("houdini.exe")&&Name!=TEXT("houdinifx.exe")&&Name!=TEXT("houdinicore.exe")){Executable.Reset();return Fail(E,TEXT("HOUDINI_EXECUTABLE_INVALID"),TEXT("Select the Houdini GUI executable, not hython, a shell or a script"));}
 Arguments=TEXT("\"")+Source+TEXT("\"");return true;
}
void RegisterTools(FVFXForgeToolRegistry& Registry)
{
 FVFXForgeToolDefinition D;D.ToolsetName=TEXT("VFXAssets");D.Name=TEXT("houdini_source_job");D.Description=TEXT("Plan/create an editable blank H22 HIP and editor-only SRC shortcut, or inspect a link. Create requires the same authenticated session's plan token. Never opens Houdini or exports.");
 D.InputSchema=MakeShared<FJsonObject>();D.InputSchema->SetStringField(TEXT("type"),TEXT("object"));auto Props=MakeShared<FJsonObject>();
 for(const TCHAR* Key:{TEXT("action"),TEXT("asset_folder"),TEXT("job_name"),TEXT("plan_token"),TEXT("asset_path")}){auto Prop=MakeShared<FJsonObject>();Prop->SetStringField(TEXT("type"),TEXT("string"));Props->SetObjectField(Key,Prop);}D.InputSchema->SetObjectField(TEXT("properties"),Props);D.InputSchema->SetArrayField(TEXT("required"),{MakeShared<FJsonValueString>(TEXT("action"))});
 D.Execute=FVFXForgeToolExecute::CreateLambda([](const TSharedPtr<FJsonObject>& I,TSharedPtr<FJsonObject>& O)
 {
  O=MakeShared<FJsonObject>();FFailure E;FString A,Folder,Name,Token,Asset,Receipt;bool OK=false;const FString Scope=FVFXForgeMcpServer::GetCurrentRequestScope();
  if(!I||!I->TryGetStringField(TEXT("action"),A)||!IsInGameThread())E={TEXT("INVALID_ARGUMENT"),TEXT("Game-thread action required")};
  else if(A==TEXT("plan")&&I->TryGetStringField(TEXT("asset_folder"),Folder)&&I->TryGetStringField(TEXT("job_name"),Name))
  {FPlan P;OK=Plan(Scope,Folder,Name,P,E);if(OK){O->SetStringField(TEXT("plan_token"),P.Token);O->SetStringField(TEXT("source_path"),P.Source);O->SetStringField(TEXT("manifest_path"),P.Manifest);O->SetStringField(TEXT("shortcut_package"),P.Package);O->SetNumberField(TEXT("expires_in_seconds"),600);}}
  else if(A==TEXT("create")&&I->TryGetStringField(TEXT("plan_token"),Token)){OK=Create(Scope,Token,Asset,Receipt,E);O->SetStringField(TEXT("asset_path"),Asset);O->SetStringField(TEXT("receipt_path"),Receipt);}
  else if(A==TEXT("inspect")&&I->TryGetStringField(TEXT("asset_path"),Asset)){FString Source;OK=Resolve(LoadObject<UForgeHoudiniSource>(nullptr,*Asset),Source,E);O->SetStringField(TEXT("source_path"),Source);}
  else E={TEXT("INVALID_ARGUMENT"),TEXT("Use plan(asset_folder,job_name), create(plan_token), or inspect(asset_path)")};
  O->SetBoolField(TEXT("success"),OK);O->SetBoolField(TEXT("houdini_launched"),false);if(!OK){O->SetStringField(TEXT("error_code"),E.Code);O->SetStringField(TEXT("error_message"),E.Detail);}return OK;
 });FString Error;Registry.RegisterTool(D,Error);
}
}
