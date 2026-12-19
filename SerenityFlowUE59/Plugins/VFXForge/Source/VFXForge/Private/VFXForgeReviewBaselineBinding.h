#pragma once
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/Paths.h"
#include "VFXForgeMaterialExtractionJournal.h"
#include "SourceArt/VFXForgeSourceArtGate.h"
#include "VFXForgeReviewPng.h"
#include "VFXForgeReviewFrameIdentity.h"
#include "Algo/AllOf.h"
namespace VFXForgeReviewBaselineBinding
{
inline void Bind(const FString& WorkspaceRoot,const TSharedPtr<FJsonObject>& Plan)
{
 if(!Plan)return;FString Root,Saved;const bool RootSafe=VFXForgeSourceArt::CanonicalPath(WorkspaceRoot,Root)&&VFXForgeSourceArt::CanonicalPath(FPaths::ProjectSavedDir(),Saved)&&FPaths::IsUnderDirectory(Root,Saved);
 TMap<FString,TSharedPtr<FJsonObject>> Metadata,Images;int64 MetadataBytes=0,ImageBytes=0;int32 Unresolved=0;
 auto Safe=[&](const FString& Path,FString& Canonical){return RootSafe&&FVFXForgeMaterialExtractionJournal::ValidateDiskPath(Path)&&VFXForgeSourceArt::CanonicalPath(Path,Canonical)&&FPaths::IsUnderDirectory(Canonical,Root);};
 for(const auto& V:Plan->GetArrayField(TEXT("obligations")))
 {
  auto Row=V->AsObject();TArray<TSharedPtr<FJsonValue>> Issues;auto Issue=[&](const TCHAR* Text){Issues.Add(MakeShared<FJsonValueString>(Text));};Row->SetBoolField(TEXT("baseline_png_verified"),false);Row->SetBoolField(TEXT("baseline_matches_retained_import_identity"),false);
  FString Id=Row->GetStringField(TEXT("baseline_sequence_id"));FGuid Guid;TSharedPtr<FJsonObject> Meta;const TArray<TSharedPtr<FJsonValue>>* Frames=nullptr;int32 Match=-1;
  if(!Row->GetBoolField(TEXT("timing_and_region_resolved")))Issue(TEXT("timing_and_region_unresolved"));
  else if(!RootSafe)Issue(TEXT("workspace_not_within_canonical_project_saved"));
  else if(!FGuid::ParseExact(Id,EGuidFormats::DigitsWithHyphens,Guid)||!Guid.IsValid())Issue(TEXT("baseline_sequence_guid_invalid"));
  else
  {
   const FString Directory=WorkspaceRoot/TEXT("sequences")/Id,File=Directory/TEXT("seq.json");FString Canonical;
   if(!Safe(File,Canonical))Issue(TEXT("sequence_metadata_missing_or_unsafe"));
   else
   {
    if(const auto* Cached=Metadata.Find(Canonical))Meta=*Cached;
    else
    {
     TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*Canonical));const int64 Size=Reader?Reader->TotalSize():0;
     if(Size<=0||Size>1024*1024||MetadataBytes+Size>8*1024*1024)Issue(TEXT("sequence_metadata_read_or_page_budget"));
     else{MetadataBytes+=Size;TArray<uint8> Bytes;Bytes.SetNumUninitialized(int32(Size)+1);Reader->Serialize(Bytes.GetData(),Size);Bytes[int32(Size)]=0;if(Reader->IsError()||!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(FString(UTF8_TO_TCHAR(reinterpret_cast<const char*>(Bytes.GetData())))),Meta))Issue(TEXT("sequence_metadata_json_invalid"));else Metadata.Add(Canonical,Meta);}
    }
    FString ActualId;double Width=0,Height=0;
    if(Meta&&(!Meta->TryGetStringField(TEXT("id"),ActualId)||ActualId!=Id||!Meta->TryGetArrayField(TEXT("frames"),Frames)||!Frames||Frames->Num()<1||Frames->Num()>2000||!Meta->TryGetNumberField(TEXT("width"),Width)||!Meta->TryGetNumberField(TEXT("height"),Height)||!FMath::IsFinite(Width)||!FMath::IsFinite(Height)||Width<1||Height<1||Width>16777216||Height>16777216||Width*Height>16777216||FMath::FloorToDouble(Width)!=Width||FMath::FloorToDouble(Height)!=Height))Issue(TEXT("sequence_metadata_contract_invalid"));
    if(Issues.IsEmpty()&&Meta&&Frames)
    {
     const double Age=Row->GetNumberField(TEXT("baseline_sample_age_seconds"));double Previous=-1;bool Valid=true;TSet<FString> Names;
     for(int32 I=0;I<Frames->Num();++I)
     {
      const auto F=(*Frames)[I].IsValid()&&(*Frames)[I]->Type==EJson::Object?(*Frames)[I]->AsObject():nullptr;double Time=0;FString Name;
      if(!F||!F->TryGetNumberField(TEXT("t"),Time)||!FMath::IsFinite(Time)||Time<0||Time>86400||Time<=Previous||!F->TryGetStringField(TEXT("file"),Name)||Name!=FPaths::GetCleanFilename(Name)||!FPaths::GetExtension(Name).Equals(TEXT("png"),ESearchCase::IgnoreCase)||Names.Contains(Name.ToLower())){Valid=false;break;}Names.Add(Name.ToLower());Previous=Time;
      if(FMath::IsNearlyEqual(Time,Age,1.e-6)){if(Match!=-1){Valid=false;break;}Match=I;}
     }
     if(!Valid)Issue(TEXT("sequence_frames_order_path_or_identity_invalid"));
     else if(Match<0)Issue(TEXT("exact_baseline_time_missing_no_nearest_substitution"));
     else if(Row->GetStringField(TEXT("baseline_choice"))==TEXT("accepted_original")&&Match!=int32(Row->GetNumberField(TEXT("original_mark_frame"))))Issue(TEXT("original_mark_index_time_mismatch"));
     else
     {
      const FString Image=Directory/(*Frames)[Match]->AsObject()->GetStringField(TEXT("file"));FString Physical;TSharedPtr<FJsonObject> Proof;
      if(!Safe(Image,Physical))Issue(TEXT("baseline_png_missing_or_unsafe"));
      else if(const auto* Cached=Images.Find(Physical))Proof=*Cached;
      else
      {
       const int64 Size=IFileManager::Get().FileSize(*Physical);
       if(Size<=0||Size>64*1024*1024||ImageBytes+Size>128*1024*1024)Issue(TEXT("baseline_png_read_or_page_budget"));
       else{VFXForgeReviewPng::FDecoded Decoded;bool Limit=false;const bool DecodedOK=VFXForgeReviewPng::Decode(Physical,Decoded,Limit);ImageBytes+=Decoded.EncodedBytes;if(ImageBytes>128*1024*1024)Issue(TEXT("baseline_png_page_budget_after_read"));else if(!DecodedOK)Issue(Limit?TEXT("baseline_png_decode_budget"):TEXT("baseline_png_decode_failed"));else{Proof=MakeShared<FJsonObject>();Proof->SetStringField(TEXT("path"),Physical);Proof->SetStringField(TEXT("sha256"),Decoded.EncodedSHA256);Proof->SetNumberField(TEXT("width"),Decoded.Width);Proof->SetNumberField(TEXT("height"),Decoded.Height);Images.Add(Physical,Proof);}}
      }
      if(Proof){if(Proof->GetNumberField(TEXT("width"))!=Width||Proof->GetNumberField(TEXT("height"))!=Height)Issue(TEXT("baseline_png_dimensions_disagree"));else{Row->SetObjectField(TEXT("baseline_png"),Proof);Row->SetNumberField(TEXT("baseline_frame_index"),Match);Row->SetNumberField(TEXT("baseline_frame_time_seconds"),(*Frames)[Match]->AsObject()->GetNumberField(TEXT("t")));Row->SetBoolField(TEXT("baseline_png_verified"),true);}}
     }
    }
   }
  }
  if(!Row->GetBoolField(TEXT("baseline_png_verified"))&&Issues.IsEmpty())Issue(TEXT("baseline_binding_unresolved"));
  if(Row->GetBoolField(TEXT("baseline_png_verified")))
  {
   const TSharedPtr<FJsonObject>* Retained=nullptr;Row->TryGetObjectField(TEXT("retained_import_identity"),Retained);FString IdentityError,Expected;
   const bool Matches=VFXForgeReviewFrameIdentity::MatchesRetained(Retained?*Retained:nullptr,int32(Row->GetNumberField(TEXT("baseline_frame_index"))),(*Frames)[Match]->AsObject()->GetStringField(TEXT("file")),Row->GetNumberField(TEXT("baseline_frame_time_seconds")),Row->GetObjectField(TEXT("baseline_png"))->GetStringField(TEXT("sha256")),IdentityError,Frames->Num(),&Expected);
   if(!Expected.IsEmpty())Row->SetStringField(TEXT("retained_import_sha256"),Expected);
   Row->SetBoolField(TEXT("baseline_matches_retained_import_identity"),Matches);if(!Matches)Issues.Add(MakeShared<FJsonValueString>(IdentityError));
  }
  Row->RemoveField(TEXT("retained_import_identity")); // Internal full-sequence hashes must not inflate each output row.
  if(!Issues.IsEmpty())++Unresolved;Row->SetArrayField(TEXT("baseline_binding_issues"),Issues);Row->SetBoolField(TEXT("preservation_verified"),false);
 }
 Plan->SetBoolField(TEXT("page_baseline_hashes_match_retained_import"),!Plan->GetArrayField(TEXT("obligations")).IsEmpty()&&Algo::AllOf(Plan->GetArrayField(TEXT("obligations")),[](const auto& R){return R->AsObject()->GetBoolField(TEXT("baseline_matches_retained_import_identity"));}));
 Plan->SetNumberField(TEXT("page_baseline_unresolved"),Unresolved);Plan->SetBoolField(TEXT("page_baseline_pngs_verified"),!Plan->GetArrayField(TEXT("obligations")).IsEmpty()&&Algo::AllOf(Plan->GetArrayField(TEXT("obligations")),[](const auto& R){return R->AsObject()->GetBoolField(TEXT("baseline_png_verified"));}));Plan->SetNumberField(TEXT("time_match_tolerance_seconds"),1.e-6);Plan->SetBoolField(TEXT("workspace_revision_rechecked_after_binding"),false);Plan->SetStringField(TEXT("baseline_binding_scope"),TEXT("Current local imported PNG bytes/decoded dimensions/exact metadata time within1microsecond only; not approval-time hashes, authenticated reviewer, current workspace revision, source controls, pixel preservation or art. Other pages require their own binding."));
}
}
