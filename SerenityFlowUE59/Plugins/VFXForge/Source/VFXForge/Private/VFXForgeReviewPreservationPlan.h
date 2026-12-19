#pragma once
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
namespace VFXForgeReviewPreservationPlan
{
// Reads all accepted records, independently of the open-mark output page.
inline bool Build(const TSharedPtr<FJsonObject>& Effect,double CandidateOnset,int32 Offset,int32 Limit,TSharedPtr<FJsonObject>& Out,FString& Error)
{
 Out.Reset();Error.Reset();if(!Effect||!FMath::IsFinite(CandidateOnset)||CandidateOnset<0||CandidateOnset>60||Offset<0||Limit<1||Limit>100){Error=TEXT("Invalid effect, candidate onset0..60 or page bounds.");return false;}
 const TArray<TSharedPtr<FJsonValue>> *Marks=nullptr,*Sequences=nullptr;
 if(Effect->HasField(TEXT("marks"))&&!Effect->TryGetArrayField(TEXT("marks"),Marks)){Error=TEXT("Invalid marks array.");return false;}
 if(Effect->HasField(TEXT("sequences"))&&!Effect->TryGetArrayField(TEXT("sequences"),Sequences)){Error=TEXT("Invalid sequences array.");return false;}
 if((Marks&&Marks->Num()>2000)||(Sequences&&Sequences->Num()>200)){Error=TEXT("Mark/sequence analysis limit exceeded; no records skipped.");return false;}
 TMap<FString,TSharedPtr<FJsonObject>> ById;TSet<FString> MarkIds;
 if(Sequences)for(const auto& V:*Sequences){FString Id;auto S=V.IsValid()&&V->Type==EJson::Object?V->AsObject():nullptr;if(!S||!S->TryGetStringField(TEXT("id"),Id)||Id.IsEmpty()||ById.Contains(Id)){Error=TEXT("Missing/duplicate sequence identity.");return false;}ById.Add(Id,S);}
 TArray<TSharedPtr<FJsonValue>> All,Page,Ages;TArray<double> PageAges;int32 Unresolved=0;
 if(Marks)for(const auto& V:*Marks)
 {
  auto M=V.IsValid()&&V->Type==EJson::Object?V->AsObject():nullptr;FString Status,Id;
  if(!M||!M->TryGetStringField(TEXT("status"),Status)||!M->TryGetStringField(TEXT("id"),Id)||Id.IsEmpty()||MarkIds.Contains(Id)){Error=TEXT("Missing/duplicate mark identity or status.");return false;}MarkIds.Add(Id);
  if(Status!=TEXT("open")&&Status!=TEXT("fixed")&&Status!=TEXT("accepted")){Error=TEXT("Unknown mark status.");return false;}
  if(Status!=TEXT("accepted"))continue;
  auto Row=MakeShared<FJsonObject>();Row->SetStringField(TEXT("mark_id"),Id);Row->SetStringField(TEXT("recorded_status"),TEXT("accepted"));TArray<TSharedPtr<FJsonValue>> Issues;
  auto Issue=[&](const TCHAR* Reason){Issues.Add(MakeShared<FJsonValueString>(Reason));};
  FString Original,Fixed,Baseline;M->TryGetStringField(TEXT("sequenceId"),Original);
  if(Original.IsEmpty()||!ById.Contains(Original))Issue(TEXT("original_mark_sequence_missing"));
  if(M->HasField(TEXT("fixedSequenceId"))&&M->TryGetField(TEXT("fixedSequenceId"))->Type!=EJson::Null&&!M->TryGetStringField(TEXT("fixedSequenceId"),Fixed))Issue(TEXT("invalid_fixed_sequence_identity"));
  Baseline=Fixed.IsEmpty()?Original:Fixed;Row->SetStringField(TEXT("baseline_sequence_id"),Baseline);Row->SetStringField(TEXT("original_mark_sequence_id"),Original);Row->SetStringField(TEXT("baseline_choice"),Fixed.IsEmpty()?TEXT("accepted_original"):TEXT("accepted_fix_render"));
  const auto* Found=ById.Find(Baseline);const auto S=Found?*Found:nullptr;FString Role;double Onset=0,Relative=0,Frame=0;
  const TSharedPtr<FJsonObject>* Capture=nullptr;
  if(S&&S->TryGetObjectField(TEXT("forgeCapture"),Capture)&&Capture){auto Identity=MakeShared<FJsonObject>();FString IdentityStatus;const TArray<TSharedPtr<FJsonValue>>* Entries=nullptr;(*Capture)->TryGetStringField(TEXT("frame_identity_status"),IdentityStatus);Identity->SetStringField(TEXT("frame_identity_status"),IdentityStatus);if((*Capture)->TryGetArrayField(TEXT("frame_identity"),Entries)&&Entries&&Entries->Num()<=30)Identity->SetArrayField(TEXT("frame_identity"),*Entries);Row->SetObjectField(TEXT("retained_import_identity"),Identity);}
  if(!S)Issue(TEXT("baseline_sequence_missing"));
  else if(!S->TryGetStringField(TEXT("role"),Role)||Role!=TEXT("render"))Issue(TEXT("baseline_is_not_render"));
  if(!S||!S->TryGetNumberField(TEXT("onset"),Onset)||!FMath::IsFinite(Onset)||Onset<0||Onset>86400)Issue(TEXT("baseline_onset_invalid"));
  if(!M->TryGetNumberField(TEXT("t"),Relative)||!FMath::IsFinite(Relative)||FMath::Abs(Relative)>86400)Issue(TEXT("relative_mark_time_invalid"));
  if(!M->TryGetNumberField(TEXT("frame"),Frame)||!FMath::IsFinite(Frame)||Frame<0||Frame>MAX_int32||FMath::FloorToDouble(Frame)!=Frame)Issue(TEXT("original_frame_index_invalid"));
  auto Number=[&](const TCHAR* Key,double Value){if(FMath::IsFinite(Value))Row->SetNumberField(Key,Value);else Row->SetField(Key,MakeShared<FJsonValueNull>());};
  Number(TEXT("original_mark_frame"),Frame);Number(TEXT("relative_time_seconds"),Relative);Number(TEXT("baseline_onset_seconds"),Onset);
  const double BaselineAge=Relative+Onset,CandidateAge=Relative+CandidateOnset;
  Number(TEXT("baseline_sample_age_seconds"),BaselineAge);Number(TEXT("candidate_sample_age_seconds"),CandidateAge);
  if(BaselineAge<0||BaselineAge>60||CandidateAge<0||CandidateAge>60)Issue(TEXT("sample_age_outside_capture_range"));
  const auto Region=M->TryGetField(TEXT("region"));
  if(!Region.IsValid())Issue(TEXT("region_missing"));
  else if(Region->Type==EJson::Null)Row->SetField(TEXT("normalized_region"),MakeShared<FJsonValueNull>());
  else
  {
   auto R=Region->Type==EJson::Object?Region->AsObject():nullptr;double X=0,Y=0,W=0,H=0;
   if(!R||!R->TryGetNumberField(TEXT("x"),X)||!R->TryGetNumberField(TEXT("y"),Y)||!R->TryGetNumberField(TEXT("w"),W)||!R->TryGetNumberField(TEXT("h"),H)||!FMath::IsFinite(X)||!FMath::IsFinite(Y)||!FMath::IsFinite(W)||!FMath::IsFinite(H)||X<0||Y<0||W<=0||H<=0||X+W>1||Y+H>1)Issue(TEXT("normalized_region_invalid"));
   else Row->SetObjectField(TEXT("normalized_region"),R);
  }
  Row->SetBoolField(TEXT("timing_and_region_resolved"),Issues.IsEmpty());Row->SetArrayField(TEXT("unresolved_reasons"),Issues);Row->SetBoolField(TEXT("baseline_png_verified"),false);Row->SetBoolField(TEXT("preservation_verified"),false);
  if(!Issues.IsEmpty())++Unresolved;All.Add(MakeShared<FJsonValueObject>(Row));
 }
 for(int32 I=Offset;I<All.Num()&&Page.Num()<Limit;++I){Page.Add(All[I]);auto Row=All[I]->AsObject();if(Row->GetBoolField(TEXT("timing_and_region_resolved")))PageAges.AddUnique(Row->GetNumberField(TEXT("candidate_sample_age_seconds")));}
 PageAges.Sort();for(double Age:PageAges)Ages.Add(MakeShared<FJsonValueNumber>(Age));
 Out=MakeShared<FJsonObject>();Out->SetArrayField(TEXT("obligations"),Page);Out->SetArrayField(TEXT("candidate_ages_on_this_page"),Ages);Out->SetNumberField(TEXT("total_accepted"),All.Num());Out->SetNumberField(TEXT("total_unresolved"),Unresolved);Out->SetNumberField(TEXT("offset"),Offset);Out->SetBoolField(TEXT("has_more"),Offset+Page.Num()<All.Num());Out->SetBoolField(TEXT("has_accepted_marks"),!All.IsEmpty());Out->SetBoolField(TEXT("all_timing_and_regions_resolved"),Unresolved==0);Out->SetNumberField(TEXT("candidate_onset_seconds"),CandidateOnset);Out->SetBoolField(TEXT("preservation_verified"),false);Out->SetBoolField(TEXT("approval_provenance_verified"),false);
 Out->SetStringField(TEXT("scope"),TEXT("Read-only obligations from recorded accepted status, not proof of human authorship. Fetch every page at the same workspace revision; bind actual approved PNG/time/hash/controls and compare before any preservation claim. No nearest-frame choice, automatic approval or capture padding."));return true;
}
}
