#pragma once
#include "CoreMinimal.h"
#include "VFXForgeToolRegistry.h"
#include "SourceArt/VFXForgeSourceArtGate.h"
namespace VFXForgeReviewLabBridge
{
void RegisterTools(FVFXForgeToolRegistry& Registry);
void Shutdown();
bool HasActiveJobs();
void InvalidateCachedCaptures();
#if WITH_DEV_AUTOMATION_TESTS
// Seeds a completed fixture using the actual authenticated dispatcher scope; no HTTP.
FString SeedCompletedJobForTest();
#endif
FString JobAccessError(const FString& OwnerScope,const FString& RequestScope,double Now,double LastActivity,bool Completed);
void AnnotateFailedWrite(const TSharedPtr<FJsonObject>& Result,bool MarkUpdate,bool Uncertain,const FString& ImportedSequenceId);
bool CheckPreservationFiles(const TArray<VFXForgeSourceArt::FDependency>& Files,bool MarkWriteVerified,const FString& MarkId,const FString& SequenceId,double Revision,TSharedPtr<FJsonObject>& Result);
bool CheckFixSource(const FString& AssetPath,const FString& ExpectedRevision,bool MarkWriteVerified,TSharedPtr<FJsonObject>& Result);
bool ValidateCheckpointLink(const TSharedPtr<FJsonObject>& Checkpoint,const TSharedPtr<FJsonObject>& Capture,TSharedPtr<FJsonObject>& Result);
bool RememberCapture(const TSharedPtr<FJsonObject>& Capture,const FString& Directory,FString& Reason);
bool AttachCapture(const TSharedPtr<FJsonObject>& Workspace,const FString& EffectId,double ExpectedRevision,const TSharedPtr<FJsonObject>& Capture,const TSharedPtr<FJsonObject>& Imported,TSharedPtr<FJsonObject>& Result);
bool SelectMarks(const TSharedPtr<FJsonObject>& Workspace,const FString& EffectId,bool IncludeReviewed,int32 Offset,int32 Limit,TSharedPtr<FJsonObject>& Result,bool IncludePreservationPlan=false,double CandidateOnsetSeconds=0);
bool MarkFixed(const TSharedPtr<FJsonObject>& Workspace,const FString& EffectId,const FString& MarkId,const FString& SequenceId,double ExpectedRevision,const FString& AssetPath,const FString& AssetRevision,const FString& FixNote,const FString& UpdatedUtc,TSharedPtr<FJsonObject>& Result,const TSharedPtr<FJsonObject>& BaselineCheckpoint=nullptr);
}
