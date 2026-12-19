#pragma once

#include "CoreMinimal.h"

class FJsonObject;

namespace VFXForgeBlueprintGraphOperations
{
	bool PlanGraphEdit(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	bool ApplyGraphEdit(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	bool RollbackGraphEdit(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
#if WITH_DEV_AUTOMATION_TESTS
	void SetGraphEditFailureAfterForTests(int32 Count);
	void ExpireGraphEditForTests(const FString& PlanId);
#endif
	bool InspectBlueprint(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	bool InspectCachedDefaults(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	bool InspectDependencies(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	bool EnsureFunctionGraph(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	bool AddMemberVariable(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	bool AddFunctionInput(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	bool EnsureBeginPlayEvent(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	bool ConfigureRuntimeInput(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	bool AddK2Node(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	bool SetPinDefault(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	bool ConnectPins(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	bool DisconnectPins(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	bool AddRerouteNode(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	bool RemoveRerouteAndReconnect(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	bool DeleteUnlinkedNode(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	bool UpsertCommentBox(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	bool SaveBlueprint(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	bool InspectGraph(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	bool ArrangeGraphs(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	bool CompileBlueprint(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
}
