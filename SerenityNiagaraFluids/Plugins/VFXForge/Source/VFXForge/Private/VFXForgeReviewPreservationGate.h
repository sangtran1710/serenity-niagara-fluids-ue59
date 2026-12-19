#pragma once
#include "VFXForgeReviewPreservationPlan.h"
#include "VFXForgeReviewBaselineBinding.h"
#include "VFXForgeReviewCaptureContext.h"
#include "VFXForgeReviewImageMeasurements.h"
namespace VFXForgeReviewPreservationGate
{
inline bool Compare(const FString& Root,const TSharedPtr<FJsonObject>& Effect,const FString& CandidateId,TSharedPtr<FJsonObject>& Evidence,TArray<VFXForgeSourceArt::FDependency>& Files,FString& Error)
{
 Evidence.Reset();Files.Reset();Error.Reset();const TArray<TSharedPtr<FJsonValue>>* Sequences=nullptr;if(!Effect||!Effect->TryGetArrayField(TEXT("sequences"),Sequences)||!Sequences){Error=TEXT("Candidate sequence list missing.");return false;}
 if(Sequences->Num()>200){Error=TEXT("Sequence count exceeds200; no traversal beyond declared budget.");return false;}
 TMap<FString,TSharedPtr<FJsonObject>> ById;for(const auto& V:*Sequences){const auto S=V.IsValid()&&V->Type==EJson::Object?V->AsObject():nullptr;FString Id;if(!S||!S->TryGetStringField(TEXT("id"),Id)||Id.IsEmpty()||ById.Contains(Id)){Error=TEXT("Ambiguous sequence identity.");return false;}ById.Add(Id,S);}
 const auto* Found=ById.Find(CandidateId);double Onset=0;FString Role;if(!Found||!(*Found)->TryGetNumberField(TEXT("onset"),Onset)||!(*Found)->TryGetStringField(TEXT("role"),Role)||Role!=TEXT("render")){Error=TEXT("Candidate must be a render sequence with explicit onset.");return false;}
 TSharedPtr<FJsonObject> Plan;if(!VFXForgeReviewPreservationPlan::Build(Effect,Onset,0,32,Plan,Error))return false;
 if(Plan->GetBoolField(TEXT("has_more"))){Error=TEXT("More than32 accepted obligations exceed one fix comparison budget; no accepted mark dropped, split/review the work explicitly.");return false;}
 VFXForgeReviewBaselineBinding::Bind(Root,Plan);Evidence=Plan;TArray<TSharedPtr<FJsonValue>> Comparisons;
 const TSharedPtr<FJsonObject>* CandidateCapture=nullptr;(*Found)->TryGetObjectField(TEXT("forgeCapture"),CandidateCapture);
 int64 TotalBytes=0,TotalPixels=0;
 for(const auto& V:Plan->GetArrayField(TEXT("obligations")))
 {
  const auto Row=V->AsObject();if(!Row->GetBoolField(TEXT("timing_and_region_resolved"))||!Row->GetBoolField(TEXT("baseline_matches_retained_import_identity"))){Error=TEXT("Accepted baseline unresolved or does not match retained import; no fix write.");return false;}
  if(CandidateId==Row->GetStringField(TEXT("baseline_sequence_id"))){Error=TEXT("Candidate cannot compare against itself as an accepted baseline.");return false;}
  const double Age=Row->GetNumberField(TEXT("candidate_sample_age_seconds"));const TArray<TSharedPtr<FJsonValue>>* Identities=nullptr;
  if(!CandidateCapture||!(*CandidateCapture)->TryGetArrayField(TEXT("frame_identity"),Identities)||!Identities||Identities->Num()>30){Error=TEXT("Candidate imported frame identities unavailable.");return false;}
  int32 Match=-1;FString Name;
  for(int32 I=0;I<Identities->Num();++I){const auto F=(*Identities)[I].IsValid()&&(*Identities)[I]->Type==EJson::Object?(*Identities)[I]->AsObject():nullptr;double T=0;if(!F||!F->TryGetNumberField(TEXT("simulation_age"),T)||!FMath::IsFinite(T)){Error=TEXT("Invalid candidate frame time.");return false;}if(FMath::IsNearlyEqual(T,Age,1.e-6)){if(Match>=0){Error=TEXT("Candidate frame time ambiguous.");return false;}Match=I;F->TryGetStringField(TEXT("imported_file"),Name);}}
  if(Match<0){Error=TEXT("Candidate did not recapture accepted time; no nearest substitution.");return false;}
  FGuid Guid;if(!FGuid::ParseExact(CandidateId,EGuidFormats::DigitsWithHyphens,Guid)||Name.IsEmpty()||Name!=FPaths::GetCleanFilename(Name)){Error=TEXT("Candidate path invalid.");return false;}
  const FString Candidate=Root/TEXT("sequences")/CandidateId/Name,Baseline=Row->GetObjectField(TEXT("baseline_png"))->GetStringField(TEXT("path"));FString Physical,CanonicalRoot;
  if(!VFXForgeSourceArt::CanonicalPath(Root,CanonicalRoot)||!FVFXForgeMaterialExtractionJournal::ValidateDiskPath(Candidate)||!VFXForgeSourceArt::CanonicalPath(Candidate,Physical)||!FPaths::IsUnderDirectory(Physical,CanonicalRoot)){Error=TEXT("Candidate PNG missing or unsafe.");return false;}
  const int64 BeforePair=TotalBytes;
  for(const FString& Path:{Baseline,Physical}){const int64 Size=IFileManager::Get().FileSize(*Path);if(Size<=0||Size>64*1024*1024||TotalBytes+Size>128*1024*1024){Error=TEXT("Accepted-frame comparison128MiB byte budget exceeded; no truncated comparisons.");return false;}TotalBytes+=Size;}
  VFXForgeReviewPng::FDecoded A,B;bool Limit=false;
  for(auto* Image:{&A,&B}){if(!VFXForgeReviewPng::Decode(Image==&A?Baseline:Physical,*Image,Limit,32*1024*1024-TotalPixels)){Error=Limit?TEXT("Accepted-frame PNG or32Mpixel aggregate budget exceeded before raw decode."):TEXT("Accepted frame decode failed.");return false;}TotalPixels+=int64(Image->Width)*Image->Height;}
  if(A.Width!=B.Width||A.Height!=B.Height){Error=TEXT("Accepted frame dimension mismatch.");return false;}
  TotalBytes=BeforePair+A.EncodedBytes+B.EncodedBytes;if(TotalBytes>128*1024*1024){Error=TEXT("Accepted-frame actual decoded-input bytes exceed128MiB; pre-read file sizes were not accepted as evidence.");return false;}
  if(A.EncodedSHA256!=Row->GetStringField(TEXT("retained_import_sha256"))){Error=TEXT("Baseline changed during comparison.");return false;}if(!VFXForgeReviewFrameIdentity::MatchesRetained(*CandidateCapture,Match,Name,Age,B.EncodedSHA256,Error))return false;
  const auto* BaselineSequence=ById.Find(Row->GetStringField(TEXT("baseline_sequence_id")));const TSharedPtr<FJsonObject>* BaselineCapture=nullptr;if(!BaselineSequence||!(*BaselineSequence)->TryGetObjectField(TEXT("forgeCapture"),BaselineCapture)){Error=TEXT("Baseline recorded controls missing.");return false;}
  auto Copy=[](const TSharedPtr<FJsonObject>& In){FString Json;TSharedPtr<FJsonObject> Out;FJsonSerializer::Serialize(In.ToSharedRef(),TJsonWriterFactory<>::Create(&Json));FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json),Out);return Out;};auto AC=Copy(*BaselineCapture),BC=Copy(*CandidateCapture);AC->SetNumberField(TEXT("selected_frame_age"),Row->GetNumberField(TEXT("baseline_sample_age_seconds")));BC->SetNumberField(TEXT("selected_frame_age"),Age);TSharedPtr<FJsonObject> Controls;if(!VFXForgeReviewCaptureContext::Match(AC,BC,Controls)){Error=TEXT("Accepted baseline/candidate recorded controls differ; no fix write.");return false;}
  VFXForgeReviewImageMeasurements::FRoi Roi{0,0,A.Width,A.Height};const auto Region=Row->TryGetField(TEXT("normalized_region"));if(Region.IsValid()&&Region->Type==EJson::Object){const auto R=Region->AsObject();Roi.X=FMath::FloorToInt(R->GetNumberField(TEXT("x"))*A.Width);Roi.Y=FMath::FloorToInt(R->GetNumberField(TEXT("y"))*A.Height);Roi.Width=FMath::CeilToInt((R->GetNumberField(TEXT("x"))+R->GetNumberField(TEXT("w")))*A.Width)-Roi.X;Roi.Height=FMath::CeilToInt((R->GetNumberField(TEXT("y"))+R->GetNumberField(TEXT("h")))*A.Height)-Roi.Y;}
  TSharedPtr<FJsonObject> Pixels;if(!VFXForgeReviewImageMeasurements::Measure(B.Bgra,A.Bgra,A.Width,A.Height,Roi,8,Pixels,Error))return false;
  auto Result=MakeShared<FJsonObject>();Result->SetStringField(TEXT("mark_id"),Row->GetStringField(TEXT("mark_id")));Result->SetStringField(TEXT("baseline_sha256"),A.EncodedSHA256);Result->SetStringField(TEXT("candidate_sha256"),B.EncodedSHA256);Result->SetNumberField(TEXT("candidate_frame_index"),Match);Result->SetObjectField(TEXT("recorded_controls"),Controls);Result->SetObjectField(TEXT("difference_mask"),Pixels);auto Rect=MakeShared<FJsonObject>();Rect->SetNumberField(TEXT("x"),Roi.X);Rect->SetNumberField(TEXT("y"),Roi.Y);Rect->SetNumberField(TEXT("width"),Roi.Width);Rect->SetNumberField(TEXT("height"),Roi.Height);Result->SetObjectField(TEXT("pixel_roi"),Rect);Comparisons.Add(MakeShared<FJsonValueObject>(Result));
  for(const auto* Image:{&A,&B}){VFXForgeSourceArt::FDependency File;File.Requested=Image==&A?Baseline:Physical;File.Canonical=File.Requested;File.Bytes=Image->EncodedBytes;File.SHA256=Image->EncodedSHA256;Files.Add(File);}
 }
 Evidence->SetArrayField(TEXT("comparisons"),Comparisons);Evidence->SetBoolField(TEXT("all_required_comparisons_computed"),true);Evidence->SetBoolField(TEXT("art_preserved"),false);Evidence->SetStringField(TEXT("comparison_scope"),TEXT("Every recorded accepted ROI compared, threshold8 display RGB. Computation, NOT quality pass: human must review A-B. World/RNG and approval authentication unverified."));return true;
}
}
