#pragma once
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "NiagaraSystem.h"
#include "NiagaraUserRedirectionParameterStore.h"
#include "UObject/Package.h"
#include "VFXForgeNiagaraValueCodec.h"

// Existing scalar/vector/color default writer only; no graph or disk checkpoint.
namespace VFXForgeReviewDefaultRecovery
{
struct FItem { FString Name,Type;FNiagaraVariableBase Variable;TArray<uint8> Bytes;TSharedPtr<FJsonValue> Value; };
struct FCheckpoint { TWeakObjectPtr<UNiagaraSystem> System;FString Path;bool Dirty=false;TArray<FItem> Items; };
inline bool Capture(UNiagaraSystem& System,const TArray<FItem>& Requested,FCheckpoint& Out,FString& Error)
{
 Out={};Error.Reset();if(Requested.IsEmpty()||Requested.Num()>64){Error=TEXT("Expected1..64 existing supported defaults.");return false;}
 Out.System=&System;Out.Path=System.GetPathName();Out.Dirty=System.GetOutermost()->IsDirty();TSet<FName> Seen;
 for(const auto& Request:Requested)
 {
  FItem Item;Item.Name=Request.Name;Item.Type=Request.Type;
  const auto* Type=VFXForgeNiagaraValueCodec::ResolveWritableType(Item.Type);
  if(!Type||!(Item.Type==TEXT("float")||Item.Type==TEXT("int")||Item.Type==TEXT("bool")||Item.Type==TEXT("vec2")||Item.Type==TEXT("vec3")||Item.Type==TEXT("vec4")||Item.Type==TEXT("color"))){Error=TEXT("Unsupported preview default type.");return false;}
  Item.Variable=FNiagaraVariableBase(*Type,FName(*Item.Name));auto& Store=System.GetExposedParameters();Store.RedirectUserVariable(Item.Variable);
  if(Store.IndexOf(Item.Variable)==INDEX_NONE)FNiagaraUserRedirectionParameterStore::MakeUserVariable(Item.Variable);
  const auto* Data=Store.GetParameterData(Item.Variable);if(!Data||Seen.Contains(Item.Variable.GetName())){Error=TEXT("Missing/duplicate exact default identity.");return false;}
  Seen.Add(Item.Variable.GetName());Item.Name=Item.Variable.GetName().ToString();Item.Bytes.Append(Data,Type->GetSize());
  bool Supported=false;Item.Value=VFXForgeNiagaraValueCodec::ReadAssetDefault(Store,Item.Variable,Supported);TArray<uint8> Encoded;
  if(!Supported||!VFXForgeNiagaraValueCodec::EncodeValue(*Type,Item.Value,Encoded,Error)||Encoded!=Item.Bytes){Error=TEXT("Default cannot roundtrip exactly; no commit started.");return false;}
  Out.Items.Add(MoveTemp(Item));
 }
 return true;
}
using FWriter=TFunctionRef<bool(const TSharedPtr<FJsonObject>&,TSharedPtr<FJsonObject>&)>;
inline bool Restore(UNiagaraSystem& System,const FCheckpoint& Snapshot,FWriter Writer,TSharedPtr<FJsonObject>& Out,bool DiskOutcomeUncertain=false)
{
 Out=MakeShared<FJsonObject>();TArray<TSharedPtr<FJsonValue>> Rows;const bool Identity=Snapshot.System.Get()==&System&&Snapshot.Path==System.GetPathName();bool All=Identity&&!Snapshot.Items.IsEmpty();
 if(All)for(int32 I=Snapshot.Items.Num()-1;I>=0;--I)
 {
  const auto& Item=Snapshot.Items[I];auto Row=MakeShared<FJsonObject>();Row->SetStringField(TEXT("param_name"),Item.Name);
  auto Input=MakeShared<FJsonObject>();Input->SetStringField(TEXT("asset_path"),Snapshot.Path);Input->SetStringField(TEXT("param_name"),Item.Name);Input->SetStringField(TEXT("param_type"),Item.Type);Input->SetField(TEXT("value"),Item.Value);Input->SetBoolField(TEXT("save_asset"),false);
  TSharedPtr<FJsonObject> Receipt;const bool Present=System.GetExposedParameters().GetParameterData(Item.Variable)!=nullptr;
  const bool Called=Present&&Writer(Input,Receipt);bool Success=false;const bool WriterVerified=Called&&Receipt&&Receipt->TryGetBoolField(TEXT("success"),Success)&&Success;
  const auto* Actual=System.GetExposedParameters().GetParameterData(Item.Variable);const bool Equal=Actual&&!Item.Bytes.IsEmpty()&&FMemory::Memcmp(Actual,Item.Bytes.GetData(),Item.Bytes.Num())==0;
  Row->SetBoolField(TEXT("writer_succeeded"),WriterVerified);Row->SetBoolField(TEXT("stored_bytes_restored"),Equal);if(Receipt)Row->SetObjectField(TEXT("writer_receipt"),Receipt);
  Rows.Add(MakeShared<FJsonValueObject>(Row));All=WriterVerified&&Equal&&All;
 }
 TArray<TSharedPtr<FJsonValue>> FinalChecks;
 if(Identity)for(const auto& Item:Snapshot.Items){const auto* Actual=System.GetExposedParameters().GetParameterData(Item.Variable);const bool Equal=Actual&&!Item.Bytes.IsEmpty()&&FMemory::Memcmp(Actual,Item.Bytes.GetData(),Item.Bytes.Num())==0;auto Check=MakeShared<FJsonObject>();Check->SetStringField(TEXT("param_name"),Item.Name);Check->SetBoolField(TEXT("stored_bytes_restored"),Equal);FinalChecks.Add(MakeShared<FJsonValueObject>(Check));All=Equal&&All;}
 // Only a verified restoration may restore the original dirty flag. Never dirty an unrelated asset.
 if(Identity){if(All)System.GetOutermost()->SetDirtyFlag(Snapshot.Dirty||DiskOutcomeUncertain);else System.GetOutermost()->SetDirtyFlag(true);}
 Out->SetArrayField(TEXT("final_default_readback"),FinalChecks);
 Out->SetBoolField(TEXT("rollback_succeeded"),All);Out->SetArrayField(TEXT("parameter_recovery"),Rows);Out->SetBoolField(TEXT("package_dirty"),System.GetOutermost()->IsDirty());Out->SetBoolField(TEXT("disk_restoration_verified"),false);Out->SetBoolField(TEXT("full_asset_state_restored"),false);return All;
}
}
