#pragma once

#include "CoreMinimal.h"

class FJsonObject;
class FVFXForgeToolRegistry;

/**
 * Read-only knowledge retrieval plus an explicit visual-analysis approval gate.
 *
 * The gateway deliberately does not interpret images or invent effect recipes.
 * The calling agent supplies observations and hypotheses after consulting the
 * returned playbook context. The gateway validates that the analysis is
 * evidence-backed and approved before editor mutations are allowed.
 */
class VFXFORGE_API FVFXForgeKnowledgeGateway
{
public:
	void ConfigureRoots(const TArray<FString>& InConfiguredRoots);
	void RegisterTools(FVFXForgeToolRegistry& Registry);

	bool ValidateApprovedAnalysis(
		const FString& AnalysisId,
		const FString& ToolsetName,
		const FString& ToolName,
		TSharedPtr<FJsonObject>& OutResult) const;

	void Reset();

private:
	bool AuditOrganizationPlan(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& OutResult) const;
	struct FKnowledgeDocument
	{
		FString SourceId;
		FString AbsolutePath;
		FString Title;
		FString Scope;
	};

	bool SearchPlaybook(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);
	bool ReadPlaybookContext(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);
	bool CreateVisualAnalysis(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);
	bool GetVisualAnalysis(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult) const;
	bool ApproveVisualAnalysis(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	void BuildDocumentIndex() const;
	bool LoadDocumentContent(
		const FKnowledgeDocument& Document,
		FString& OutContent) const;
	bool FindDocumentBySourceId(
		const FString& SourceId,
		FKnowledgeDocument& OutDocument) const;

	static TSharedRef<FJsonObject> MakeError(
		const FString& Code,
		const FString& Message);
	static FString MakeSourceId(const FString& AbsolutePath);
	static FString ExtractTitle(
		const FString& AbsolutePath,
		const FString& Content);
	static bool ReadRequiredString(
		const TSharedPtr<FJsonObject>& Input,
		const TCHAR* FieldName,
		FString& OutValue,
		FString& OutErrorMessage);
	static bool ReadStringArray(
		const TSharedPtr<FJsonObject>& Input,
		const TCHAR* FieldName,
		TArray<FString>& OutValues,
		FString& OutErrorMessage,
		bool bRequired);
	static bool ReadObjectArray(
		const TSharedPtr<FJsonObject>& Input,
		const TCHAR* FieldName,
		TArray<TSharedPtr<FJsonObject>>& OutValues,
		FString& OutErrorMessage);
	/** Validates the effect-agnostic visual_structure block and returns a normalized copy. */
	static bool ValidateVisualStructure(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutVisualStructure,
		FString& OutErrorMessage);
	static bool ValidateHypothesis(
		const TSharedPtr<FJsonObject>& Hypothesis,
		FString& OutErrorMessage);
	static TArray<TSharedPtr<FJsonValue>> StringArrayToJson(
		const TArray<FString>& Values);

	TArray<FString> ConfiguredRoots;
	mutable bool bIndexBuilt = false;
	mutable TArray<FKnowledgeDocument> Documents;
	TMap<FString, TSharedPtr<FJsonObject>> Analyses;
	/** Source IDs whose content read_playbook_context actually returned this editor session. */
	TSet<FString> ReadSourceIds;
};
