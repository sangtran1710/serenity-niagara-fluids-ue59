#pragma once
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

namespace VFXForgeFrameFeedback
{
// Receipts describe the last captured frame, never the currently scrubbed frame.
bool BuildText(const TSharedPtr<FJsonObject>& Capture,const FString& Note,FString& Text,FString& Error);
bool Save(const TSharedPtr<FJsonObject>& Capture,const FString& Note,FString& Error);
bool CopyImage(const TSharedPtr<FJsonObject>& Capture,FString& Error);
bool CopyPng(const FString& Path,const FString& ExpectedSHA256,FString& Error);
bool CopyFeedback(const TSharedPtr<FJsonObject>& Capture,const FString& Note,FString& Error);
// Real Windows clipboard payload builder, also exercised without changing the user's clipboard.
bool BuildImagePayload(const TSharedPtr<FJsonObject>& Capture,TArray<uint8>& Png,TArray<uint8>& Dib,FString& Error);
}
