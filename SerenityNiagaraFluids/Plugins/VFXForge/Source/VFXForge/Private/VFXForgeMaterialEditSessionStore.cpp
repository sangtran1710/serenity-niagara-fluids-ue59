#include "VFXForgeMaterialEditSessionStore.h"
#include "VFXForgeMaterialGraphCleanup.h"

#include "Misc/Guid.h"
#include "Materials/Material.h"
#include "UObject/UObjectGlobals.h"

bool FVFXForgeMaterialEditSessionStore::Create(const FString& TargetAssetPath, const FString& BaselineFingerprint, FString& OutSessionId)
{
	OutSessionId.Reset();
	if (Sessions.Num() >= MaxSessions)
	{
		return false;
	}

	FVFXForgeMaterialEditSession Session;
	Session.Id = FString::Printf(TEXT("material-edit:%s"), *FGuid::NewGuid().ToString());
	Session.TargetAssetPath = TargetAssetPath;
	Session.CreatedAtUtc = FDateTime::UtcNow().ToIso8601();
	Session.BaselineFingerprint = BaselineFingerprint;
    if (UMaterial* Material = FindObject<UMaterial>(nullptr, *TargetAssetPath))
        Session.ExtractionBaselineCheckpoint = FVFXForgeMaterialFunctionExtraction::BuildCheckpoint(*Material);
	Sessions.Add(Session.Id, Session);
	OutSessionId = Session.Id;
	return true;
}

bool FVFXForgeMaterialEditSessionStore::Get(const FString& SessionId, FVFXForgeMaterialEditSession& OutSession) const
{
	const FVFXForgeMaterialEditSession* Session = Sessions.Find(SessionId);
	if (!Session)
	{
		return false;
	}

	OutSession = *Session;
	return true;
}

bool FVFXForgeMaterialEditSessionStore::Cancel(const FString& SessionId, FVFXForgeMaterialEditSession& OutSession)
{
	FVFXForgeMaterialEditSession* Session = Sessions.Find(SessionId);
	if (!Session)
	{
		return false;
	}

	OutSession = *Session;
	Sessions.Remove(SessionId);
	return true;
}

bool FVFXForgeMaterialEditSessionStore::AddOperation(
	const FString& SessionId,
	const FVFXForgeMaterialStagedOperation& Operation,
	FString& OutErrorCode)
{
	OutErrorCode.Reset();
	FVFXForgeMaterialEditSession* Session = Sessions.Find(SessionId);
	if (!Session)
	{
		OutErrorCode = TEXT("EDIT_SESSION_NOT_FOUND");
		return false;
	}
	if (Session->bGraphCleanup || Session->ExtractionPlan.IsValid())
	{
		OutErrorCode = Session->ExtractionPlan.IsValid() ? TEXT("EXTRACTION_SESSION_LOCKED") : TEXT("CLEANUP_SESSION_LOCKED");
		return false;
	}
	if (Session->StagedOperations.Num() >= MaxOperationsPerSession)
	{
		OutErrorCode = TEXT("OPERATION_LIMIT_REACHED");
		return false;
	}

	Session->StagedOperations.Add(Operation);
	return true;
}

bool FVFXForgeMaterialEditSessionStore::AddOperations(
	const FString& SessionId,
	const TArray<FVFXForgeMaterialStagedOperation>& NewOperations,
	FString& OutErrorCode)
{
	OutErrorCode.Reset();
	FVFXForgeMaterialEditSession* Session = Sessions.Find(SessionId);
	if (!Session)
	{
		OutErrorCode = TEXT("EDIT_SESSION_NOT_FOUND");
		return false;
	}
	if (Session->bGraphCleanup || Session->ExtractionPlan.IsValid())
	{
		OutErrorCode = Session->ExtractionPlan.IsValid() ? TEXT("EXTRACTION_SESSION_LOCKED") : TEXT("CLEANUP_SESSION_LOCKED");
		return false;
	}
	if (Session->StagedOperations.Num() + NewOperations.Num() > MaxOperationsPerSession)
	{
		OutErrorCode = TEXT("OPERATION_LIMIT_REACHED");
		return false;
	}

	Session->StagedOperations.Append(NewOperations);
	return true;
}

bool FVFXForgeMaterialEditSessionStore::SetCleanupPlan(const FString& SessionId, const FVFXForgeMaterialCleanupPlan& Plan, FString& OutErrorCode)
{
	OutErrorCode.Reset();
	FVFXForgeMaterialEditSession* Session = Sessions.Find(SessionId);
	if (!Session) { OutErrorCode = TEXT("EDIT_SESSION_NOT_FOUND"); return false; }
	if (Session->bGraphCleanup || Session->ExtractionPlan.IsValid() || !Session->StagedOperations.IsEmpty()) { OutErrorCode = TEXT("CLEANUP_REQUIRES_FRESH_SESSION"); return false; }
	if (Plan.Operations.Num() + Plan.PresentationLabels.Num() > MaxOperationsPerSession) { OutErrorCode = TEXT("OPERATION_LIMIT_REACHED"); return false; }
	Session->StagedOperations = Plan.Operations;
	Session->bGraphCleanup = true;
	Session->CleanupRootPosition = Plan.RootPosition;
	Session->CleanupReport = Plan.Report;
	Session->CleanupBaselineSignature = Plan.BaselineSignature;
	Session->CleanupPresentationLabels = Plan.PresentationLabels;
	return true;
}

void FVFXForgeMaterialEditSessionStore::Reset()
{
	Sessions.Reset();
}

bool FVFXForgeMaterialEditSessionStore::SetExtractionPlan(const FString& SessionId,
    const FVFXForgeFunctionExtractionPlan& Plan, TSharedPtr<FVFXForgeFunctionExtractionPreview> Preview, FString& Code)
{
    Code.Reset();
    auto* Session = Sessions.Find(SessionId);
    if (!Session) { Code = TEXT("EDIT_SESSION_NOT_FOUND"); return false; }
    if (Session->bGraphCleanup || Session->ExtractionPlan.IsValid() || !Session->StagedOperations.IsEmpty())
    { Code = TEXT("EXTRACTION_REQUIRES_FRESH_SESSION"); return false; }
    if (!Preview.IsValid() || !Preview->Material.IsValid() || !Preview->Function.IsValid()
        || Preview->SourceFingerprint != Plan.BaselineFingerprint)
    { Code = TEXT("EXTRACTION_PREVIEW_MISSING"); return false; }
    for(const auto& Pair:Sessions)
    {
        if(Pair.Key!=SessionId && Pair.Value.ExtractionPlan.IsValid()
            && Pair.Value.ExtractionPlan->DestinationPackage.Equals(Plan.DestinationPackage,ESearchCase::IgnoreCase))
        { Code=TEXT("EXTRACTION_DESTINATION_RESERVED");return false; }
    }
    Session->ExtractionPlan = MakeShared<FVFXForgeFunctionExtractionPlan>(Plan);
    Session->ExtractionPreview = MoveTemp(Preview);
    return true;
}
