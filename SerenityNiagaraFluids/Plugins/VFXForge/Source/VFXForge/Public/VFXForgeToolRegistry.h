#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

DECLARE_DELEGATE_RetVal_TwoParams(
	bool,
	FVFXForgeToolExecute,
	const TSharedPtr<FJsonObject>&,
	TSharedPtr<FJsonObject>&);

DECLARE_DELEGATE_RetVal_FourParams(
	bool,
	FVFXForgeKnowledgeGateValidator,
	const FString&,
	const FString&,
	const FString&,
	TSharedPtr<FJsonObject>&);

enum class EVFXForgeToolSideEffect : uint8
{
	ReadOnly,
	Preview,
	Mutate,
	Destructive
};

struct FVFXForgeToolDefinition
{
	FString ToolsetName;
	FString Name;
	FString Description;
	TSharedPtr<FJsonObject> InputSchema;
	FVFXForgeToolExecute Execute;
	bool bRequiresKnowledgeGate = false;
	EVFXForgeToolSideEffect SideEffect = EVFXForgeToolSideEffect::Mutate;
	bool bExplicitSideEffect = false;
};

class VFXFORGE_API FVFXForgeToolRegistry
{
public:
	static const TCHAR* SideEffectToString(EVFXForgeToolSideEffect SideEffect);
	static EVFXForgeToolSideEffect ClassifyDefaultSideEffect(const FString& ToolsetName, const FString& ToolName, bool bRequiresKnowledgeGate);

	bool RegisterTool(const FVFXForgeToolDefinition& Definition, FString& OutError);
	void SetKnowledgeGateValidator(const FVFXForgeKnowledgeGateValidator& InValidator);
	bool HasKnowledgeGateValidator() const { return KnowledgeGateValidator.IsBound(); }

	TSharedRef<FJsonObject> ListToolsets() const;
	TSharedRef<FJsonObject> DescribeToolset(const FString& ToolsetName, const FString& FilterQuery = FString()) const;
	TSharedRef<FJsonObject> GetFullManifest() const;
	bool ExecuteTool(
		const FString& ToolsetName,
		const FString& ToolName,
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult) const;

private:
	static bool ShouldRequireKnowledgeGate(const FString& ToolsetName, const FString& ToolName);
	static void AddKnowledgeGateToSchema(TSharedPtr<FJsonObject>& Schema);

	using FToolMap = TMap<FString, FVFXForgeToolDefinition>;
	TMap<FString, FToolMap> Toolsets;
	FVFXForgeKnowledgeGateValidator KnowledgeGateValidator;
};
