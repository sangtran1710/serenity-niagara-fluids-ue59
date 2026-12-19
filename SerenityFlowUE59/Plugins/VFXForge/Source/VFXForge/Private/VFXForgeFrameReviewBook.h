#pragma once
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

namespace VFXForgeFrameReviewBook
{
enum class EShape : uint8 {Arrow,Box,Ellipse};
struct FMark {EShape Shape=EShape::Arrow;FVector2D A=FVector2D::ZeroVector,B=FVector2D::ZeroVector;};
struct FEntry {TSharedPtr<FJsonObject> Capture;FString Note;TArray<FMark> Marks;};
struct FBook {FString Path;TArray<FEntry> Entries;};
struct FExport {FString Directory,Sheet,SheetHash,Text;TMap<FString,FString> FileHashes;};
bool Add(FBook& Book,const TSharedPtr<FJsonObject>& Capture,const FString& Note,FString& Error);
bool Remove(FBook& Book,int32 Index,FString& Error);
bool Save(const FBook& Book,FString& Error);
bool Load(const FString& Path,FBook& Book,FString& Error);
bool Annotate(const FEntry& Entry,FString& Path,FString& Hash,FString& Error);
bool Export(const FBook& Book,FExport& Out,FString& Error);
// Shared geometry in source pixels for both Slate preview and exported PNG.
void Lines(const FMark& Mark,const FVector2D& Size,TArray<FVector2D>& Segments);
}
