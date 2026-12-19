#pragma once
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Serialization/JsonSerializer.h"
#include "VFXForgeMaterialExtractionJournal.h"
namespace VFXForgeReviewCaptureContext
{
inline bool ReadBound(const FString& Image,const FString& SHA,TSharedPtr<FJsonObject>& Out,FString& Error)
{
 Out.Reset();const FString File=FPaths::GetPath(Image)/TEXT("sequence_manifest.json");
 if(!FVFXForgeMaterialExtractionJournal::ValidateDiskPath(File)){Error=TEXT("Unsafe manifest path.");return false;}
 TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*File));if(!Reader){Error=TEXT("Sibling sequence_manifest.json missing; bare PNG is not capture evidence.");return false;}
 const int64 Size=Reader->TotalSize();if(Size<=0||Size>1024*1024){Error=TEXT("Manifest exceeds1MiB or is empty; not truncated.");return false;}
 TArray<uint8> Bytes;Bytes.SetNumUninitialized(int32(Size)+1);Reader->Serialize(Bytes.GetData(),Size);if(Reader->IsError()){Error=TEXT("Manifest read failed.");return false;}Bytes[int32(Size)]=0;
 TSharedPtr<FJsonObject> Manifest;if(!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(FString(UTF8_TO_TCHAR(reinterpret_cast<const char*>(Bytes.GetData())))),Manifest)){Error=TEXT("Invalid manifest JSON.");return false;}
 FString Project;bool Success=false,Unchanged=false;const TArray<TSharedPtr<FJsonValue>>* Frames=nullptr;
 if(!Manifest->TryGetBoolField(TEXT("success"),Success)||!Success||!Manifest->TryGetBoolField(TEXT("source_revision_unchanged"),Unchanged)||!Unchanged
  ||!Manifest->TryGetStringField(TEXT("project_dir"),Project)||!FPaths::IsSamePath(Project,FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()))
  ||!Manifest->TryGetArrayField(TEXT("frames"),Frames)||!Frames||Frames->Num()<1||Frames->Num()>30){Error=TEXT("Manifest project/success/source/frame scope invalid.");return false;}
 int32 Matches=0;double Age=0;
 for(const auto& Value:*Frames)
 {
  const TSharedPtr<FJsonObject>* Frame=nullptr;FString Path,Hash;
  if(!Value.IsValid()||!Value->TryGetObject(Frame)||!Frame||!(*Frame)->TryGetStringField(TEXT("file_path"),Path))continue;
  if(FPaths::IsRelative(Path)||!FPaths::IsSamePath(Path,Image))continue;++Matches;
  if(!(*Frame)->TryGetStringField(TEXT("png_sha256"),Hash)||Hash!=SHA||!(*Frame)->TryGetNumberField(TEXT("simulation_age"),Age)||!FMath::IsFinite(Age)||Age<0||Age>60){Error=TEXT("Frame hash/age missing or stale; old hashless manifests are not certified.");return false;}
 }
 if(Matches!=1){Error=TEXT("PNG must bind to exactly one manifest frame.");return false;}
 Out=Manifest;Out->SetNumberField(TEXT("selected_frame_age"),Age);Out->SetStringField(TEXT("selected_frame_sha256"),SHA);Out->SetStringField(TEXT("manifest_path"),File);return true;
}
inline bool Match(const TSharedPtr<FJsonObject>& A,const TSharedPtr<FJsonObject>& B,TSharedPtr<FJsonObject>& Out)
{
 Out=MakeShared<FJsonObject>();TArray<TSharedPtr<FJsonValue>> Issues;
 auto Issue=[&](const FString& Field){Issues.Add(MakeShared<FJsonValueString>(Field));};
 if(!A||!B)Issue(TEXT("bound_capture_manifest"));
 else
 {
  for(const TCHAR* Field:{TEXT("engine_version"),TEXT("project_dir")}){FString Left,Right;if(!A->TryGetStringField(Field,Left)||!B->TryGetStringField(Field,Right)||Left!=Right)Issue(Field);}
  for(const TCHAR* Field:{TEXT("camera_fixed"),TEXT("exposure_fixed"),TEXT("random_seed_offset_locked")}){bool Left=false,Right=false;if(!A->TryGetBoolField(Field,Left)||!B->TryGetBoolField(Field,Right)||!Left||!Right)Issue(Field);}
  for(const TCHAR* Field:{TEXT("selected_frame_age"),TEXT("horizontal_fov_degrees"),TEXT("exposure_ev100"),TEXT("simulation_step_seconds"),TEXT("random_seed_offset")})
  {double Left=0,Right=0;auto Valid=[&](double V){const FString Key(Field);if(Key==TEXT("selected_frame_age"))return V>=0&&V<=60;if(Key==TEXT("horizontal_fov_degrees"))return V>=20&&V<=140;if(Key==TEXT("exposure_ev100"))return V>=-16&&V<=32;if(Key==TEXT("simulation_step_seconds"))return V>=1.0/240&&V<=1.0/15;return V>=MIN_int32&&V<=MAX_int32&&FMath::FloorToDouble(V)==V;};if(!A->TryGetNumberField(Field,Left)||!B->TryGetNumberField(Field,Right)||!FMath::IsFinite(Left)||!FMath::IsFinite(Right)||!Valid(Left)||!Valid(Right)||!FMath::IsNearlyEqual(Left,Right,1e-6))Issue(Field);}
  for(const TCHAR* Field:{TEXT("camera_location"),TEXT("look_at_location")})
  {
   const TSharedPtr<FJsonObject>* Left=nullptr,*Right=nullptr;
   if(!A->TryGetObjectField(Field,Left)||!Left||!B->TryGetObjectField(Field,Right)||!Right){Issue(Field);continue;}
   for(const TCHAR* Axis:{TEXT("x"),TEXT("y"),TEXT("z")}){double L=0,R=0;if(!(*Left)->TryGetNumberField(Axis,L)||!(*Right)->TryGetNumberField(Axis,R)||!FMath::IsFinite(L)||!FMath::IsFinite(R)||!FMath::IsNearlyEqual(L,R,1e-6))Issue(FString(Field)+TEXT(".")+Axis);}
  }
 }
 Out->SetBoolField(TEXT("recorded_controls_match"),Issues.IsEmpty());Out->SetArrayField(TEXT("missing_or_mismatched_fields"),Issues);Out->SetBoolField(TEXT("capture_comparability_verified"),false);Out->SetBoolField(TEXT("world_environment_verified"),false);Out->SetBoolField(TEXT("random_population_repeatability_verified"),false);
 Out->SetStringField(TEXT("scope"),TEXT("Recorded camera/FOV/exposure/component seed/age/integration controls only. Not authenticated manifests, emitter RNG population, world state, external data or art acceptance."));return Issues.IsEmpty();
}
}
