#include "VFXForgeLiveMaterialSessionStore.h"

#include "Components/PrimitiveComponent.h"
#include "Materials/MaterialInterface.h"

bool FVFXForgeLiveMaterialSessionStore::Add(FVFXForgeLiveMaterialSession&& Session, FString& OutErrorCode)
{
	PruneStale();
	if (Sessions.Num() >= MaxSessions)
	{
		OutErrorCode = TEXT("LIVE_SESSION_LIMIT_REACHED");
		return false;
	}
	if (TargetToSessionId.Contains(Session.TargetKey))
	{
		OutErrorCode = TEXT("LIVE_TARGET_ALREADY_BOUND");
		return false;
	}
	TargetToSessionId.Add(Session.TargetKey, Session.Id);
	Sessions.Add(Session.Id, MoveTemp(Session));
	return true;
}

FVFXForgeLiveMaterialSession* FVFXForgeLiveMaterialSessionStore::Find(const FString& SessionId)
{
	return Sessions.Find(SessionId);
}

bool FVFXForgeLiveMaterialSessionStore::Remove(const FString& SessionId, FVFXForgeLiveMaterialSession& OutSession)
{
	if (FVFXForgeLiveMaterialSession* Session = Sessions.Find(SessionId))
	{
		OutSession = *Session;
		RemoveSession(SessionId);
		return true;
	}
	return false;
}

void FVFXForgeLiveMaterialSessionStore::PruneStale()
{
	check(IsInGameThread());
	TArray<FString> StaleIds;
	for (const TPair<FString, FVFXForgeLiveMaterialSession>& Pair : Sessions)
	{
		const FVFXForgeLiveMaterialSession& Session = Pair.Value;
		if (!Session.Actor.IsValid() || !Session.World.IsValid() || !Session.Component.IsValid() || !Session.DynamicMaterial.IsValid() || !Session.OriginalMaterial.IsValid())
		{
			StaleIds.Add(Pair.Key);
		}
	}
	for (const FString& Id : StaleIds)
	{
		RemoveSession(Id);
	}
}

void FVFXForgeLiveMaterialSessionStore::RestoreAndReset()
{
	check(IsInGameThread());
	for (TPair<FString, FVFXForgeLiveMaterialSession>& Pair : Sessions)
	{
		if (UWorld* World = Pair.Value.World.Get())
		{
			RestoreIfExactMid(Pair.Value, World);
		}
	}
	Sessions.Reset();
	TargetToSessionId.Reset();
}

void FVFXForgeLiveMaterialSessionStore::RestoreAndRemoveForWorld(UWorld& World)
{
	check(IsInGameThread());
	TArray<FString> SessionIds;
	for (const TPair<FString, FVFXForgeLiveMaterialSession>& Pair : Sessions)
	{
		if (Pair.Value.World.Get() == &World)
		{
			SessionIds.Add(Pair.Key);
		}
	}
	for (const FString& SessionId : SessionIds)
	{
		if (FVFXForgeLiveMaterialSession* Session = Sessions.Find(SessionId))
		{
			RestoreIfExactMid(*Session, &World);
		}
		RemoveSession(SessionId);
	}
}

void FVFXForgeLiveMaterialSessionStore::RestoreIfExactMid(FVFXForgeLiveMaterialSession& Session, UWorld* ExpectedWorld)
{
	UPrimitiveComponent* Component = Session.Component.Get();
	UMaterialInterface* Original = Session.OriginalMaterial.Get();
	UMaterialInstanceDynamic* Dynamic = Session.DynamicMaterial.Get();
	if (!Component || !Original || !Dynamic || (ExpectedWorld && (Session.World.Get() != ExpectedWorld || Component->GetWorld() != ExpectedWorld)))
	{
		return;
	}
	if (Session.MaterialSlotIndex < 0 || Session.MaterialSlotIndex >= Component->GetNumMaterials() || Component->GetMaterial(Session.MaterialSlotIndex) != Dynamic)
	{
		return;
	}
	const bool bPackageWasDirty = Component->GetOutermost()->IsDirty();
	Component->SetMaterial(Session.MaterialSlotIndex, Original);
	Component->GetOutermost()->SetDirtyFlag(bPackageWasDirty);
}

void FVFXForgeLiveMaterialSessionStore::RemoveSession(const FString& SessionId)
{
	if (const FVFXForgeLiveMaterialSession* Session = Sessions.Find(SessionId))
	{
		TargetToSessionId.Remove(Session->TargetKey);
	}
	Sessions.Remove(SessionId);
}
