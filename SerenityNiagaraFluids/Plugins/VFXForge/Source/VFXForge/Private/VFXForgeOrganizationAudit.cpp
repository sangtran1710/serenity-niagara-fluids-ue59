#include "VFXForgeOrganizationAudit.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "HAL/FileManager.h"

namespace VFXForgeOrganizationAudit
{
static bool Segment(const FString& S)
{
 if(S.IsEmpty()||S.Len()>128)return false;
 for(TCHAR C:S)if(!FChar::IsAlnum(C)&&C!=TEXT('_'))return false;
 return true;
}
TSharedRef<FJsonObject> Evaluate(const TSharedPtr<FJsonObject>& Profile,const TSharedPtr<FJsonObject>& Plan,bool InspectExisting)
{
 auto Result=MakeShared<FJsonObject>();TArray<TSharedPtr<FJsonValue>> Issues;bool Violations=false;
 auto Issue=[&](const TCHAR* Code,const FString& Message,const FString& Path=FString(),const TCHAR* Status=TEXT("warn"))
 {auto J=MakeShared<FJsonObject>();J->SetStringField(TEXT("status"),Status);J->SetStringField(TEXT("code"),Code);J->SetStringField(TEXT("message"),Message);J->SetStringField(TEXT("path"),Path);Issues.Add(MakeShared<FJsonValueObject>(J));Violations|=FString(Status)==TEXT("warn");};
 FString Root,Mode=TEXT("warn");bool NSFirst=false;double Version=0;
 const TSharedPtr<FJsonObject>* Rules=nullptr;const TArray<TSharedPtr<FJsonValue>>* Parents=nullptr;
 bool ProfileOK=Profile&&Profile->TryGetNumberField(TEXT("schema_version"),Version)&&Version==1&&Profile->TryGetStringField(TEXT("effects_root"),Root)&&Root.StartsWith(TEXT("/Game/"))&&FPackageName::IsValidLongPackageName(Root)&&Profile->TryGetBoolField(TEXT("ns_first"),NSFirst)&&NSFirst&&Profile->TryGetObjectField(TEXT("asset_rules"),Rules)&&!(*Rules)->Values.IsEmpty()&&Profile->TryGetArrayField(TEXT("plugin_parent_roots"),Parents);
 if(ProfileOK&&Profile->HasField(TEXT("mode")))ProfileOK=Profile->TryGetStringField(TEXT("mode"),Mode)&&(Mode==TEXT("warn")||Mode==TEXT("enforce"));
 if(ProfileOK)
 {
  for(const auto& Pair:(*Rules)->Values)
  {
   const TSharedPtr<FJsonObject>* Rule=nullptr;FString Prefix,Folder;
   ProfileOK&=Pair.Value->TryGetObject(Rule)&&(*Rule)->TryGetStringField(TEXT("prefix"),Prefix)&&Segment(Prefix)&&(*Rule)->TryGetStringField(TEXT("folder"),Folder)&&(Folder.IsEmpty()||Segment(Folder));
  }
  for(const auto& Parent:*Parents){FString Path;ProfileOK&=Parent->TryGetString(Path)&&Path.StartsWith(TEXT("/"))&&Path.EndsWith(TEXT("/"))&&!Path.StartsWith(TEXT("/Game/"))&&FPackageName::IsValidLongPackageName(Path.LeftChop(1));}
 }
 if(!ProfileOK){Mode=TEXT("warn");Issue(TEXT("PROFILE_MISSING_OR_INVALID"),TEXT("Owner profile absent/invalid; no enforcement or inferred project naming. Forge never writes the profile."));}
 auto Finish=[&](){Result->SetStringField(TEXT("mode"),Mode);Result->SetStringField(TEXT("status"),Issues.IsEmpty()?TEXT("pass"):TEXT("warn"));Result->SetBoolField(TEXT("blocking"),ProfileOK&&Mode==TEXT("enforce")&&Violations);Result->SetBoolField(TEXT("read_only"),true);Result->SetArrayField(TEXT("issues"),Issues);return Result;};
 FString Effect;const TArray<TSharedPtr<FJsonValue>>* Assets=nullptr;const TArray<TSharedPtr<FJsonValue>>* Emitters=nullptr;
 if(!Plan){Issue(TEXT("PLAN_MISSING"),TEXT("Add organization_plan to the existing visual analysis."));return Finish();}
 if(!Plan->TryGetNumberField(TEXT("schema_version"),Version)||Version!=1||!Plan->TryGetStringField(TEXT("effect_name"),Effect)||!Segment(Effect)||!Plan->TryGetArrayField(TEXT("assets"),Assets)||Assets->IsEmpty()||Assets->Num()>256||!Plan->TryGetArrayField(TEXT("emitters"),Emitters)||Emitters->Num()>256){Issue(TEXT("PLAN_INVALID"),TEXT("Expected v1 effect_name,1..256 assets and0..256 emitters."));return Finish();}
 if(!ProfileOK)return Finish();
 const FString EffectRoot=Root/Effect;TMap<FString,FString> Planned;TSet<FString> Reusable;
 auto Check=[&](const FString& Kind,const FString& Path)
 {
  const TSharedPtr<FJsonObject>* Rule=nullptr;FString Prefix,Folder;
  if(!(*Rules)->TryGetObjectField(Kind,Rule)){Issue(TEXT("ASSET_KIND_UNKNOWN"),Kind,Path);return;}
  (*Rule)->TryGetStringField(TEXT("prefix"),Prefix);(*Rule)->TryGetStringField(TEXT("folder"),Folder);
  if(!FPackageName::GetLongPackageAssetName(Path).StartsWith(Prefix,ESearchCase::CaseSensitive))Issue(TEXT("ASSET_PREFIX"),TEXT("Expected prefix ")+Prefix,Path);
  const FString Expected=Folder.IsEmpty()?EffectRoot:EffectRoot/Folder;
  if(FPackageName::GetLongPackagePath(Path)!=Expected)Issue(TEXT("ASSET_FOLDER"),TEXT("Expected folder ")+Expected,Path);
 };
 for(const auto& Value:*Assets)
 {
  const TSharedPtr<FJsonObject>* A=nullptr;FString Kind,Path;
  if(!Value->TryGetObject(A)||!(*A)->TryGetStringField(TEXT("kind"),Kind)||!(*A)->TryGetStringField(TEXT("path"),Path)||!FPackageName::IsValidLongPackageName(Path)||!Path.StartsWith(TEXT("/Game/"))){Issue(TEXT("ASSET_INVALID"),TEXT("Expected kind and /Game/package path."));continue;}
  if(Planned.Contains(Path))Issue(TEXT("ASSET_DUPLICATE"),TEXT("Duplicate planned path."),Path);
  Planned.Add(Path,Kind);Check(Kind,Path);
 }
 bool HasSystem=false;for(const auto& Pair:Planned)HasSystem|=Pair.Value==TEXT("system");
 if(!HasSystem)Issue(TEXT("NS_FIRST"),TEXT("Plan requires at least one Niagara System; standalone emitters are optional."));
 for(const auto& Value:*Emitters)
 {
  const TSharedPtr<FJsonObject>* E=nullptr;FString Ownership,System,Parent,Reason;
  if(!Value->TryGetObject(E)||!(*E)->TryGetStringField(TEXT("ownership"),Ownership)||!(*E)->TryGetStringField(TEXT("system_path"),System)||Planned.FindRef(System)!=TEXT("system")){Issue(TEXT("EMITTER_INVALID"),TEXT("Emitter must reference a planned system."));continue;}
  if(Ownership==TEXT("embedded"))continue;
  (*E)->TryGetStringField(TEXT("parent_path"),Parent);
  if(Ownership==TEXT("plugin_parent"))
  {
   bool Allowed=false;for(const auto& P:*Parents)Allowed|=Parent.StartsWith(P->AsString(),ESearchCase::CaseSensitive);
   if(!Allowed||!FPackageName::IsValidLongPackageName(Parent))Issue(TEXT("PLUGIN_PARENT"),TEXT("Parent must be under an owner-approved plugin mount."),Parent);
  }
  else if(Ownership==TEXT("reusable_asset")&&Planned.FindRef(Parent)==TEXT("emitter")&&(*E)->TryGetStringField(TEXT("reuse_reason"),Reason)&&!Reason.TrimStartAndEnd().IsEmpty())Reusable.Add(Parent);
  else Issue(TEXT("EMITTER_OWNERSHIP"),TEXT("Use embedded, approved plugin_parent or justified reusable_asset."),Parent);
 }
 for(const auto& Pair:Planned)if(Pair.Value==TEXT("emitter")&&!Reusable.Contains(Pair.Key))Issue(TEXT("EMITTER_REUSE_REASON"),TEXT("NS-first: standalone emitter needs a reusable_asset entry with reuse_reason."),Pair.Key);
 if(InspectExisting)
 {
  auto& Registry=FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();TArray<FAssetData> Found;Registry.GetAssetsByPath(*EffectRoot,Found,true);TSet<FString> Seen;
  const TMap<FString,FString> Kinds={{TEXT("NiagaraSystem"),TEXT("system")},{TEXT("NiagaraEmitter"),TEXT("emitter")},{TEXT("Material"),TEXT("material")},{TEXT("MaterialInstanceConstant"),TEXT("material_instance")},{TEXT("Texture2D"),TEXT("texture")},{TEXT("ForgeSourceLink"),TEXT("source_link")}};
  for(const auto& A:Found){const FString Path=A.PackageName.ToString();Seen.Add(Path);if(const auto* Kind=Kinds.Find(A.AssetClassPath.GetAssetName().ToString()))Check(*Kind,Path);if(!Planned.Contains(Path))Issue(TEXT("ASSET_UNPLANNED"),TEXT("Existing asset not listed in plan; report only."),Path);}
  for(const auto& Pair:Planned)if(!Seen.Contains(Pair.Key))Issue(TEXT("ASSET_NOT_OBSERVED"),TEXT("Not observed in asset registry; creation/persistence unknown."),Pair.Key,TEXT("unknown"));
  Result->SetNumberField(TEXT("observed_asset_count"),Found.Num());Result->SetBoolField(TEXT("asset_registry_loading"),Registry.IsLoadingAssets());
 }
 return Finish();
}
TSharedRef<FJsonObject> ReadAndEvaluate(const TSharedPtr<FJsonObject>& Plan,bool InspectExisting)
{
 const FString File=FPaths::ProjectConfigDir()/TEXT("ForgeOrganization.json");TSharedPtr<FJsonObject> Profile;FString Text;
 const int64 Size=IFileManager::Get().FileSize(*File);
 if(Size>=0&&Size<=256*1024&&FFileHelper::LoadFileToString(Text,*File))FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Profile);
 auto Result=Evaluate(Profile,Plan,InspectExisting);Result->SetStringField(TEXT("profile_path"),FPaths::ConvertRelativePathToFull(File));return Result;
}
}

