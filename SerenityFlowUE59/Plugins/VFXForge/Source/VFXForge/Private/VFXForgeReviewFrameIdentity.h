#pragma once
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/Paths.h"
#include "VFXForgeMaterialExtractionJournal.h"
#include "SourceArt/VFXForgeSourceArtGate.h"
#include "VFXForgeReviewPng.h"
namespace VFXForgeReviewFrameIdentity
{
inline bool HashMatches(const TSharedPtr<FJsonObject>& Frame,const FString& Actual,FString& Error)
{
 Error.Reset();FString Recorded;if(!Frame||!Frame->TryGetStringField(TEXT("png_sha256"),Recorded)||Recorded.Len()!=64||Actual.Len()!=64){Error=TEXT("Capture frame SHA256 missing; hashless capture is not eligible for verified push.");return false;}
 for(TCHAR C:Recorded)if(!FChar::IsHexDigit(C)){Error=TEXT("Capture frame SHA256 is not hexadecimal.");return false;}
 if(!Recorded.Equals(Actual,ESearchCase::IgnoreCase)){Error=TEXT("PNG changed since capture's recorded hash; no snapshot/push accepted.");return false;}return true;
}
inline bool MatchesRetained(const TSharedPtr<FJsonObject>& Provenance,int32 Index,const FString& Name,double Age,const FString& Actual,FString& Error,int32 MetadataFrameCount=-1,FString* ExpectedSHA=nullptr)
{
 Error.Reset();if(ExpectedSHA)ExpectedSHA->Reset();FString Status;const TArray<TSharedPtr<FJsonValue>>* Identities=nullptr;
 if(!Provenance||!Provenance->TryGetStringField(TEXT("frame_identity_status"),Status)||Status!=TEXT("capture_and_import_bytes_verified")||!Provenance->TryGetArrayField(TEXT("frame_identity"),Identities)||!Identities||Identities->Num()<3||Identities->Num()>30){Error=TEXT("retained_import_identity_missing_or_unverified");return false;}
 if(MetadataFrameCount>=0&&Identities->Num()!=MetadataFrameCount){Error=TEXT("retained_import_frame_count_mismatch");return false;}
 TSet<FString> Names;double Previous=-1;bool Selected=false;
 for(int32 I=0;I<Identities->Num();++I)
 {
  const auto F=(*Identities)[I].IsValid()&&(*Identities)[I]->Type==EJson::Object?(*Identities)[I]->AsObject():nullptr;double Ordinal=0,Time=0;FString File,Hash,HashError;
  if(!F||!F->TryGetNumberField(TEXT("frame_index"),Ordinal)||Ordinal!=I||!F->TryGetNumberField(TEXT("simulation_age"),Time)||!FMath::IsFinite(Time)||Time<0||Time>60||Time<=Previous||!F->TryGetStringField(TEXT("imported_file"),File)||File!=FPaths::GetCleanFilename(File)||!FPaths::GetExtension(File).Equals(TEXT("png"),ESearchCase::IgnoreCase)||Names.Contains(File.ToLower())||!F->TryGetStringField(TEXT("png_sha256"),Hash)||!HashMatches(F,Hash,HashError)){Error=TEXT("retained_import_identity_contract_invalid");return false;}Names.Add(File.ToLower());Previous=Time;
  if(I==Index){Selected=true;if(File!=Name||!FMath::IsNearlyEqual(Time,Age,1.e-6)){Error=TEXT("retained_import_frame_name_or_time_mismatch");return false;}if(ExpectedSHA)*ExpectedSHA=Hash.ToLower();if(!Hash.Equals(Actual,ESearchCase::IgnoreCase)){Error=TEXT("baseline_png_changed_since_retained_import");return false;}}
 }
 if(!Selected){Error=TEXT("retained_import_frame_index_missing");return false;}return true;
}
inline bool Describe(const TSharedPtr<FJsonObject>& Capture,const TSharedPtr<FJsonObject>& Imported,TArray<TSharedPtr<FJsonValue>>& Identities,FString& Error)
{
 Error.Reset();Identities.Reset();const TArray<TSharedPtr<FJsonValue>> *Frames=nullptr,*Copies=nullptr;
 if(!Capture||!Imported||!Capture->TryGetArrayField(TEXT("frames"),Frames)||!Frames||!Imported->TryGetArrayField(TEXT("frames"),Copies)||!Copies||Frames->Num()<3||Frames->Num()>30||Frames->Num()!=Copies->Num()){Error=TEXT("Frame identity count mismatch.");return false;}
 bool HasHashes=false;for(const auto& V:*Frames){const auto F=V.IsValid()&&V->Type==EJson::Object?V->AsObject():nullptr;if(F&&F->HasField(TEXT("png_sha256")))HasHashes=true;}
 // Legacy pure attachment remains compatible but never acquires hash proof.
 if(!HasHashes)return true;
 TSet<FString> Names;double Previous=-1;
 for(int32 I=0;I<Frames->Num();++I)
 {
  const auto F=(*Frames)[I].IsValid()&&(*Frames)[I]->Type==EJson::Object?(*Frames)[I]->AsObject():nullptr,G=(*Copies)[I].IsValid()&&(*Copies)[I]->Type==EJson::Object?(*Copies)[I]->AsObject():nullptr;FString Hash,Name;double A=0,B=0;
  if(!F||!G||!F->TryGetStringField(TEXT("png_sha256"),Hash)||!HashMatches(F,Hash,Error)||!F->TryGetNumberField(TEXT("simulation_age"),A)||!G->TryGetNumberField(TEXT("t"),B)||!FMath::IsFinite(A)||!FMath::IsFinite(B)||A<0||A>60||A<=Previous||!FMath::IsNearlyEqual(A,B,1.e-6)||!G->TryGetStringField(TEXT("file"),Name)||Name!=FPaths::GetCleanFilename(Name)||!FPaths::GetExtension(Name).Equals(TEXT("png"),ESearchCase::IgnoreCase)||Names.Contains(Name.ToLower())){Error=TEXT("Incomplete/invalid capture hash or imported frame identity/timing/path.");Identities.Reset();return false;}
  Previous=A;Names.Add(Name.ToLower());auto Row=MakeShared<FJsonObject>();Row->SetNumberField(TEXT("frame_index"),I);Row->SetNumberField(TEXT("simulation_age"),A);Row->SetStringField(TEXT("imported_file"),Name);Row->SetStringField(TEXT("png_sha256"),Hash.ToLower());Identities.Add(MakeShared<FJsonValueObject>(Row));
 }
 return true;
}
inline bool VerifyImported(const FString& Workspace,const TSharedPtr<FJsonObject>& Capture,const TSharedPtr<FJsonObject>& Imported,TArray<VFXForgeSourceArt::FDependency>& Files,FString& Error)
{
 Files.Reset();TArray<TSharedPtr<FJsonValue>> Identities;if(!Describe(Capture,Imported,Identities,Error)||Identities.IsEmpty()){if(Error.IsEmpty())Error=TEXT("Imported-byte verification requires recorded capture hashes.");return false;}
 FString Id,Root,Saved;FGuid Guid;
 if(!Imported->TryGetStringField(TEXT("id"),Id)||!FGuid::ParseExact(Id,EGuidFormats::DigitsWithHyphens,Guid)||!Guid.IsValid()||!VFXForgeSourceArt::CanonicalPath(Workspace,Root)||!VFXForgeSourceArt::CanonicalPath(FPaths::ProjectSavedDir(),Saved)||!FPaths::IsUnderDirectory(Root,Saved)){Error=TEXT("Imported sequence/workspace identity invalid or outside project Saved.");return false;}
 int64 Total=0;
 double Width=0,Height=0;if(!Imported->TryGetNumberField(TEXT("width"),Width)||!Imported->TryGetNumberField(TEXT("height"),Height)||!FMath::IsFinite(Width)||!FMath::IsFinite(Height)||Width<1||Height<1||Width>16777216||Height>16777216||Width*Height>16777216||FMath::FloorToDouble(Width)!=Width||FMath::FloorToDouble(Height)!=Height){Error=TEXT("Imported dimensions invalid.");return false;}
 for(const auto& V:Identities)
 {
  const auto Row=V->AsObject();const FString Path=Workspace/TEXT("sequences")/Id/Row->GetStringField(TEXT("imported_file"));FString Canonical;
  if(!FVFXForgeMaterialExtractionJournal::ValidateDiskPath(Path)||!VFXForgeSourceArt::CanonicalPath(Path,Canonical)||!FPaths::IsUnderDirectory(Canonical,Root)){Error=TEXT("Imported PNG missing or unsafe.");return false;}
  const int64 Size=IFileManager::Get().FileSize(*Canonical);if(Size<=0||Size>64*1024*1024||Total+Size>128*1024*1024){Error=TEXT("Imported PNG byte budget exceeded.");return false;}
  VFXForgeReviewPng::FDecoded Decoded;bool Limit=false;if(!VFXForgeReviewPng::Decode(Canonical,Decoded,Limit)){Error=TEXT("Imported PNG decode failed or exceeded budget.");return false;}Total+=Decoded.EncodedBytes;
  if(Total>128*1024*1024||Decoded.Width!=Width||Decoded.Height!=Height||!Decoded.EncodedSHA256.Equals(Row->GetStringField(TEXT("png_sha256")),ESearchCase::IgnoreCase)){Error=TEXT("Imported PNG differs from recorded capture bytes/dimensions or exceeds page budget.");return false;}
  VFXForgeSourceArt::FDependency File;File.Requested=Path;File.Canonical=Canonical;File.SHA256=Decoded.EncodedSHA256;File.Bytes=Decoded.EncodedBytes;Files.Add(File);
 }
 return true;
}
}
