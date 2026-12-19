#pragma once

#include "CoreMinimal.h"
#include "VFXForgeToolRegistry.h"

/** Registers narrowly-scoped Blueprint K2 graph authoring tools. */
class VFXFORGE_API FVFXForgeBlueprintToolset
{
public:
	void RegisterTools(FVFXForgeToolRegistry& Registry);

private:
	bool EnsureFunctionGraph(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool AddMemberVariable(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool AddFunctionInput(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool EnsureBeginPlayEvent(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool ConfigureRuntimeInput(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool AddK2Node(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool SetPinDefault(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool ConnectPins(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool DisconnectPins(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool AddRerouteNode(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool RemoveRerouteAndReconnect(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool DeleteUnlinkedNode(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool UpsertCommentBox(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool SaveBlueprint(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool InspectGraph(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool ArrangeGraphs(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool CompileBlueprint(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
};
