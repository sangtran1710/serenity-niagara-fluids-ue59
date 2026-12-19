#include "VFXForgeKnowledgeGateway.h"
#include "VFXForgeReviewReadiness.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "VFXForgeToolRegistry.h"
#include "VFXForgeOrganizationAudit.h"

static TSharedRef<FJsonObject> RefreshOrganization(const TSharedPtr<FJsonObject>& Analysis,bool InspectExisting=false)
{
 const TSharedPtr<FJsonObject>* Plan=nullptr;Analysis->TryGetObjectField(TEXT("organization_plan"),Plan);
 auto Audit=VFXForgeOrganizationAudit::ReadAndEvaluate(Plan?*Plan:nullptr,InspectExisting);
 Analysis->SetObjectField(TEXT("organization_audit"),Audit);return Audit;
}

namespace
{
constexpr TCHAR KnowledgeToolsetName[] = TEXT("Knowledge");
constexpr int32 MaxSearchResults = 20;
constexpr int32 MaxExcerptCharacters = 1600;
constexpr int32 MaxContextCharacters = 24000;
constexpr int32 MaxIndexedDocuments = 12000;
constexpr int64 MaxIndexedFileBytes = 512 * 1024;
constexpr int32 MinHypotheses = 2;
constexpr int32 MaxHypotheses = 3;

/**
 * Effect-agnostic visual structure vocabulary. These describe how any effect is
 * built (shape, layout, motion, value/colour, layering, budget), never a single
 * effect recipe.
 */
const TCHAR* const VisualStructureStringFields[] = {
	TEXT("silhouette"),
	TEXT("topology"),
	TEXT("spatial_organization"),
	TEXT("motion_model"),
	TEXT("value_structure"),
	TEXT("color_structure")
};

const TCHAR* const VisualStructureArrayFields[] = {
	TEXT("layer_decomposition"),
	TEXT("representation_constraints"),
	TEXT("performance_constraints")
};

/** id is read separately so it can label the other field errors. */
const TCHAR* const HypothesisStringFields[] = {
	TEXT("representation"),
	TEXT("rationale")
};

const TCHAR* const HypothesisArrayFields[] = {
	TEXT("implementation_steps"),
	TEXT("expected_strengths"),
	TEXT("failure_risks")
};

TSharedRef<FJsonObject> StringProperty(const FString& Description)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("string"));
	Property->SetStringField(TEXT("description"), Description);
	return Property;
}

TSharedRef<FJsonObject> IntegerProperty(const FString& Description, int32 Minimum, int32 Maximum)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("integer"));
	Property->SetNumberField(TEXT("minimum"), Minimum);
	Property->SetNumberField(TEXT("maximum"), Maximum);
	Property->SetStringField(TEXT("description"), Description);
	return Property;
}

TSharedRef<FJsonObject> StringArrayProperty(const FString& Description, int32 MaxItems, int32 MinItems = 0)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("array"));
	Property->SetNumberField(TEXT("maxItems"), MaxItems);
	if (MinItems > 0)
	{
		Property->SetNumberField(TEXT("minItems"), MinItems);
	}
	Property->SetStringField(TEXT("description"), Description);
	TSharedRef<FJsonObject> Items = MakeShared<FJsonObject>();
	Items->SetStringField(TEXT("type"), TEXT("string"));
	Property->SetObjectField(TEXT("items"), Items);
	return Property;
}

TSharedRef<FJsonObject> ObjectArrayProperty(
	const FString& Description,
	int32 MaxItems,
	int32 MinItems = 0,
	TSharedPtr<FJsonObject> ItemSchema = nullptr)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("array"));
	Property->SetNumberField(TEXT("maxItems"), MaxItems);
	if (MinItems > 0)
	{
		Property->SetNumberField(TEXT("minItems"), MinItems);
	}
	Property->SetStringField(TEXT("description"), Description);
	if (ItemSchema.IsValid())
	{
		Property->SetObjectField(TEXT("items"), ItemSchema);
	}
	else
	{
		TSharedRef<FJsonObject> Items = MakeShared<FJsonObject>();
		Items->SetStringField(TEXT("type"), TEXT("object"));
		Property->SetObjectField(TEXT("items"), Items);
	}
	return Property;
}

TSharedRef<FJsonObject> Schema(
	const TArray<FString>& Required,
	const TMap<FString, TSharedRef<FJsonObject>>& Properties)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("type"), TEXT("object"));
	Result->SetBoolField(TEXT("additionalProperties"), false);

	TSharedRef<FJsonObject> PropertyObject = MakeShared<FJsonObject>();
	for (const TPair<FString, TSharedRef<FJsonObject>>& Pair : Properties)
	{
		PropertyObject->SetObjectField(Pair.Key, Pair.Value);
	}
	Result->SetObjectField(TEXT("properties"), PropertyObject);

	TArray<TSharedPtr<FJsonValue>> RequiredValues;
	for (const FString& Field : Required)
	{
		RequiredValues.Add(MakeShared<FJsonValueString>(Field));
	}
	Result->SetArrayField(TEXT("required"), RequiredValues);
	return Result;
}

bool IsSupportedKnowledgeFile(const FString& Path)
{
	const FString Extension = FPaths::GetExtension(Path, true).ToLower();
	if (Extension != TEXT(".md")
		&& Extension != TEXT(".json")
		&& Extension != TEXT(".txt"))
	{
		return false;
	}

	FString Normalized = Path;
	FPaths::NormalizeFilename(Normalized);
	if (Normalized.Contains(TEXT("/Evidence/Raw/"), ESearchCase::IgnoreCase)
		|| Normalized.EndsWith(TEXT("/RECIPE_CARDS.min.json"), ESearchCase::IgnoreCase))
	{
		return false;
	}

	const int64 FileBytes = IFileManager::Get().FileSize(*Path);
	return FileBytes > 0 && FileBytes <= MaxIndexedFileBytes;
}

FString NormalizeScope(const FString& PathOrRoot)
{
	FString Lower = PathOrRoot;
	FPaths::NormalizeFilename(Lower);
	Lower.ToLowerInline();
	if (Lower.Contains(TEXT("archive"))
		|| Lower.Contains(TEXT("offline source"))
		|| Lower.Contains(TEXT("unverified legacy")))
	{
		return TEXT("archive");
	}
	if (Lower.Contains(TEXT("/playbook/")) || Lower.EndsWith(TEXT("/playbook")))
	{
		return TEXT("curated");
	}
	if (Lower.Contains(TEXT("vfxagent")) || Lower.Contains(TEXT("vfxforge")))
	{
		return TEXT("plugin");
	}
	return TEXT("curated");
}
}

void FVFXForgeKnowledgeGateway::ConfigureRoots(const TArray<FString>& InConfiguredRoots)
{
	ConfiguredRoots.Reset();
	for (const FString& Root : InConfiguredRoots)
	{
		const FString ResolvedRoot = FPaths::IsRelative(Root)
			? FPaths::Combine(FPaths::ProjectDir(), Root)
			: Root;
		FString FullRoot = FPaths::ConvertRelativePathToFull(ResolvedRoot);
		FPaths::NormalizeDirectoryName(FullRoot);
		if (FPaths::DirectoryExists(FullRoot))
		{
			ConfiguredRoots.AddUnique(FullRoot);
		}
	}

	TArray<FString> DefaultRoots = {
		FPaths::Combine(FPaths::ProjectDir(), TEXT("Plugins/VFXAgent/Knowledge")),
		FPaths::Combine(FPaths::ProjectDir(), TEXT("Plugins/VFXAgent/Docs")),
		FPaths::Combine(FPaths::ProjectDir(), TEXT("Plugins/VFXAgent/Process")),
		FPaths::Combine(FPaths::ProjectDir(), TEXT("Plugins/VFXForge/Knowledge")),
		FPaths::Combine(FPaths::ProjectDir(), TEXT("Plugins/VFXForge/Docs")),
		FPaths::Combine(FPaths::ProjectDir(), TEXT("Plugins/VFXForge/Process"))
	};

	// Resolve the plugin's real install directory instead of only guessing
	// <Project>/Plugins/VFXForge. This finds the packaged Docs regardless of where the
	// plugin was installed (project, engine, or a renamed folder) and does not depend on
	// any source-tree path.
	// Auto-discover VFXForge-Suite playbook via VFXFORGE_SUITE_ROOT env var or relative monorepo layout
	// (<SuiteRoot>/ue-plugin/VFXForge -> ../../playbook) so zero client .ini edits are required.
	FString SuiteRootEnv = FPlatformMisc::GetEnvironmentVariable(TEXT("VFXFORGE_SUITE_ROOT"));
	SuiteRootEnv.TrimStartAndEndInline();
	if (!SuiteRootEnv.IsEmpty())
	{
		DefaultRoots.Add(FPaths::Combine(SuiteRootEnv, TEXT("playbook")));
	}

	if (const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("VFXForge")))
	{
		const FString BaseDir = Plugin->GetBaseDir();
		DefaultRoots.Add(FPaths::Combine(BaseDir, TEXT("Docs")));
		DefaultRoots.Add(FPaths::Combine(BaseDir, TEXT("Knowledge")));
		DefaultRoots.Add(FPaths::Combine(BaseDir, TEXT("Process")));

		FString MonorepoPlaybook = FPaths::ConvertRelativePathToFull(FPaths::Combine(BaseDir, TEXT("../../playbook")));
		FPaths::CollapseRelativeDirectories(MonorepoPlaybook);
		DefaultRoots.Add(MonorepoPlaybook);
	}

	for (const FString& Root : DefaultRoots)
	{
		if (FPaths::DirectoryExists(Root))
		{
			FString FullRoot = FPaths::ConvertRelativePathToFull(Root);
			FPaths::NormalizeDirectoryName(FullRoot);
			ConfiguredRoots.AddUnique(FullRoot);
		}
	}

	bIndexBuilt = false;
	Documents.Reset();

	// The index is rebuilt from different roots, so prior reads no longer prove anything.
	ReadSourceIds.Reset();
}

void FVFXForgeKnowledgeGateway::RegisterTools(FVFXForgeToolRegistry& Registry)
{
	const TSharedRef<FJsonObject> SearchSchema = Schema(
		{ TEXT("query") },
		{
			{ TEXT("query"), StringProperty(TEXT("Knowledge query. Prefer concrete Unreal/VFX terms, e.g. polar coordinates, erosion, ribbon, shader instruction budget.")) },
			{ TEXT("scope"), StringProperty(TEXT("Optional: curated, plugin, archive, or all. Defaults to curated and plugin.")) },
			{ TEXT("max_results"), IntegerProperty(TEXT("Maximum ranked documents to return."), 1, MaxSearchResults) }
		});

	const TSharedRef<FJsonObject> ContextSchema = Schema(
		{ TEXT("source_ids") },
		{
			{ TEXT("source_ids"), StringArrayProperty(TEXT("Source IDs returned by search_playbook. Only sources read here may later be cited in create_visual_analysis."), 8) },
			{ TEXT("max_characters"), IntegerProperty(TEXT("Total context character budget."), 1000, MaxContextCharacters) }
		});

	const TSharedRef<FJsonObject> VisualStructureSchema = Schema(
		{
			TEXT("silhouette"), TEXT("topology"), TEXT("spatial_organization"),
			TEXT("motion_model"), TEXT("value_structure"), TEXT("color_structure"),
			TEXT("layer_decomposition"), TEXT("representation_constraints"), TEXT("performance_constraints")
		},
		{
			{ TEXT("silhouette"), StringProperty(TEXT("Overall outline/shape family read from the reference, independent of effect type.")) },
			{ TEXT("topology"), StringProperty(TEXT("How the form is organised: surface, shell, volume, ribbon, sprite sheet, point cloud, and so on.")) },
			{ TEXT("spatial_organization"), StringProperty(TEXT("How elements are distributed in space: radial, linear, layered, scattered, hierarchical.")) },
			{ TEXT("motion_model"), StringProperty(TEXT("How the effect changes over time: static, panning, scrolling, pulsing, spawn/lifetime driven, simulated.")) },
			{ TEXT("value_structure"), StringProperty(TEXT("Luminance structure: where the brightest core, midtones, and falloff sit.")) },
			{ TEXT("color_structure"), StringProperty(TEXT("Colour relationships: ramps, gradients, hue shifts, tint sources.")) },
			{ TEXT("layer_decomposition"), StringArrayProperty(TEXT("Separable visual layers to be built independently, coarse to fine."), 24, 1) },
			{ TEXT("representation_constraints"), StringArrayProperty(TEXT("What the representation may not do, e.g. no world position offset, camera-facing only, no extra meshes."), 24, 1) },
			{ TEXT("performance_constraints"), StringArrayProperty(TEXT("Budget limits such as instruction count, overdraw, particle count, or texture memory."), 24, 1) }
		});

	const TSharedRef<FJsonObject> HypothesisSchema = Schema(
		{
			TEXT("id"), TEXT("representation"), TEXT("rationale"),
			TEXT("implementation_steps"), TEXT("expected_strengths"), TEXT("failure_risks")
		},
		{
			{ TEXT("id"), StringProperty(TEXT("Unique hypothesis ID within this analysis.")) },
			{ TEXT("representation"), StringProperty(TEXT("Representation this hypothesis commits to, e.g. mesh surface, camera-facing plane, GPU sim, flipbook.")) },
			{ TEXT("rationale"), StringProperty(TEXT("Why the observed visual structure and playbook context support this representation.")) },
			{ TEXT("implementation_steps"), StringArrayProperty(TEXT("Ordered build steps for this hypothesis."), 32, 1) },
			{ TEXT("expected_strengths"), StringArrayProperty(TEXT("What this hypothesis is expected to reproduce well."), 24, 1) },
			{ TEXT("failure_risks"), StringArrayProperty(TEXT("Concrete ways this hypothesis is expected to fail or become expensive."), 24, 1) }
		});

	const TSharedRef<FJsonObject> AnalysisSchema = Schema(
		{
			TEXT("domain"), TEXT("request_summary"), TEXT("observations"), TEXT("knowledge_refs"),
			TEXT("visual_structure"), TEXT("hypotheses"), TEXT("rejection_criteria")
		},
		{
			{ TEXT("domain"), StringProperty(TEXT("Task domain: material, niagara, scene, animation, rendering, or other.")) },
			{ TEXT("request_summary"), StringProperty(TEXT("User intent in one concise sentence.")) },
			{ TEXT("observations"), StringArrayProperty(TEXT("Visual or task observations grounded in the reference/input."), 32, 1) },
			{ TEXT("constraints"), StringArrayProperty(TEXT("Explicit constraints such as no WPO, low instruction budget, or material-only scope."), 32) },
			{ TEXT("knowledge_refs"), StringArrayProperty(TEXT("Source IDs previously returned by read_playbook_context in this editor session."), 16, 1) },
			{ TEXT("visual_structure"), VisualStructureSchema },
			{ TEXT("hypotheses"), ObjectArrayProperty(TEXT("Exactly 2 or 3 competing implementation hypotheses with unique ids."), MaxHypotheses, MinHypotheses, HypothesisSchema) },
			{ TEXT("rejection_criteria"), StringArrayProperty(TEXT("Observable conditions that must stop implementation and return to analysis instead of endless parameter tuning."), 24, 1) },
			{ TEXT("target_asset_path"), StringProperty(TEXT("Optional /Game/ asset path.")) },
			{ TEXT("layer_contract"), [&](){auto P=MakeShared<FJsonObject>();P->SetStringField(TEXT("type"),TEXT("object"));P->SetStringField(TEXT("description"),TEXT("Optional v1 {schema_version:1,unlisted_light_emitters:forbid|unknown,layers:[{role_id,emitter_handle_id,renderer_type:light|sprite|mesh|ribbon|any,provenance:user_stated|inferred|unresolved,birth_trigger:onset|collision|death|continuous|unspecified,allow_light,expected,position:{space,parameter_owner,expected},evidence_refs,forbidden_changes?,protected_choices?,phase_expectations?}]}. Event layers also need source_emitter_handle_id and source_event. Caller provenance is not authenticated user approval."));return P;}() },
			{ TEXT("organization_plan"), [&](){auto P=MakeShared<FJsonObject>();P->SetStringField(TEXT("type"),TEXT("object"));P->SetStringField(TEXT("description"),TEXT("Optional v1 effect_name/assets[{kind,path}]/emitters[{ownership,system_path,parent_path,reuse_reason}]. Owner profile Config/ForgeOrganization.json controls naming. Warn by default; see Docs/OrganizationGate.md."));return P;}() }
		});

	const TSharedRef<FJsonObject> AnalysisIdSchema = Schema(
		{ TEXT("analysis_id") },
		{ { TEXT("analysis_id"), StringProperty(TEXT("Opaque visual analysis ID.")) } });

	const TSharedRef<FJsonObject> ApproveSchema = Schema(
		{ TEXT("analysis_id"), TEXT("selected_hypothesis_id") },
		{
			{ TEXT("analysis_id"), StringProperty(TEXT("Opaque visual analysis ID.")) },
			{ TEXT("selected_hypothesis_id"), StringProperty(TEXT("Hypothesis ID selected after comparing evidence, cost, and constraints.")) }
		});

	struct FEntry
	{
		const TCHAR* Name;
		const TCHAR* Description;
		TSharedRef<FJsonObject> InputSchema;
		FVFXForgeToolExecute Execute;
	};

	TArray<FEntry> Entries;
	Entries.Add({ TEXT("search_playbook"), TEXT("Searches the configured Unreal/VFX playbook and plugin knowledge sources without modifying Unreal."), SearchSchema, FVFXForgeToolExecute::CreateRaw(this, &FVFXForgeKnowledgeGateway::SearchPlaybook) });
	Entries.Add({ TEXT("read_playbook_context"), TEXT("Reads bounded excerpts for selected playbook sources. Required before those sources may be cited in create_visual_analysis."), ContextSchema, FVFXForgeToolExecute::CreateRaw(this, &FVFXForgeKnowledgeGateway::ReadPlaybookContext) });
	Entries.Add({ TEXT("create_visual_analysis"), TEXT("Creates a draft evidence-backed visual/task analysis. Requires read playbook sources, an effect-agnostic visual_structure, 2-3 competing hypotheses, and rejection criteria. This is the required planning gate before editor mutation."), AnalysisSchema, FVFXForgeToolExecute::CreateRaw(this, &FVFXForgeKnowledgeGateway::CreateVisualAnalysis) });
	Entries.Add({ TEXT("get_visual_analysis"), TEXT("Reads a visual analysis and its hypotheses without modifying Unreal."), AnalysisIdSchema, FVFXForgeToolExecute::CreateRaw(this, &FVFXForgeKnowledgeGateway::GetVisualAnalysis) });
	Entries.Add({ TEXT("approve_visual_analysis"), TEXT("Approves one hypothesis after evidence and constraints are recorded. Approved analysis unlocks mutation tools."), ApproveSchema, FVFXForgeToolExecute::CreateRaw(this, &FVFXForgeKnowledgeGateway::ApproveVisualAnalysis) });
	Entries.Add({ TEXT("audit_organization_plan"), TEXT("Read-only end-of-turn plan/profile and existing asset naming audit. Never moves, renames or writes profile/assets."), AnalysisIdSchema, FVFXForgeToolExecute::CreateRaw(this, &FVFXForgeKnowledgeGateway::AuditOrganizationPlan) });

	for (const FEntry& Entry : Entries)
	{
		FVFXForgeToolDefinition Definition;
		Definition.ToolsetName = KnowledgeToolsetName;
		Definition.Name = Entry.Name;
		Definition.Description = Entry.Description;
		Definition.InputSchema = Entry.InputSchema;
		Definition.Execute = Entry.Execute;

		FString Error;
		if (!Registry.RegisterTool(Definition, Error))
		{
			UE_LOG(LogTemp, Error, TEXT("Forge failed to register Knowledge.%s: %s"), Entry.Name, *Error);
		}
	}
}

bool FVFXForgeKnowledgeGateway::SearchPlaybook(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	FString Query;
	FString ErrorMessage;
	if (!ReadRequiredString(Input, TEXT("query"), Query, ErrorMessage))
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), ErrorMessage);
		return false;
	}

	BuildDocumentIndex();

	FString Scope;
	Input->TryGetStringField(TEXT("scope"), Scope);
	Scope = Scope.ToLower();
	int32 MaxResults = 8;
	double MaxResultsNumber = 0.0;
	if (Input->TryGetNumberField(TEXT("max_results"), MaxResultsNumber))
	{
		MaxResults = FMath::Clamp(FMath::RoundToInt(MaxResultsNumber), 1, MaxSearchResults);
	}

	TArray<FString> QueryTerms;
	Query.ParseIntoArrayWS(QueryTerms);
	for (FString& Term : QueryTerms)
	{
		Term = Term.ToLower();
	}

	struct FMatch
	{
		const FKnowledgeDocument* Document = nullptr;
		int32 Score = 0;
		FString Excerpt;
		TArray<FString> MatchedTerms;
	};

	TArray<FMatch> Matches;
	for (const FKnowledgeDocument& Document : Documents)
	{
		if (Scope == TEXT("curated") && Document.Scope != TEXT("curated"))
		{
			continue;
		}
		if (Scope == TEXT("plugin") && Document.Scope != TEXT("plugin"))
		{
			continue;
		}
		if (Scope == TEXT("archive") && Document.Scope != TEXT("archive"))
		{
			continue;
		}
		if (Scope.IsEmpty() && Document.Scope == TEXT("archive"))
		{
			continue;
		}

		FString Content;
		if (!LoadDocumentContent(Document, Content))
		{
			continue;
		}
		const FString Searchable = (Document.Title + TEXT(" ") + Content).ToLower();

		FMatch Match;
		Match.Document = &Document;
		for (const FString& Term : QueryTerms)
		{
			if (Term.Len() < 2 || !Searchable.Contains(Term))
			{
				continue;
			}
			Match.Score += Document.Title.ToLower().Contains(Term) ? 5 : 2;
			Match.MatchedTerms.AddUnique(Term);
		}
		if (Match.Score <= 0)
		{
			continue;
		}

		int32 MatchPosition = INDEX_NONE;
		for (const FString& Term : Match.MatchedTerms)
		{
			MatchPosition = Searchable.Find(*Term, ESearchCase::IgnoreCase);
			if (MatchPosition != INDEX_NONE)
			{
				break;
			}
		}
		const int32 ExcerptStart = FMath::Max(0, MatchPosition - 260);
		Match.Excerpt = Content.Mid(ExcerptStart, MaxExcerptCharacters);
		Matches.Add(MoveTemp(Match));
	}

	Matches.Sort([](const FMatch& A, const FMatch& B)
	{
		return A.Score > B.Score;
	});

	TArray<TSharedPtr<FJsonValue>> ResultValues;
	const int32 ResultCount = FMath::Min(MaxResults, Matches.Num());
	for (int32 Index = 0; Index < ResultCount; ++Index)
	{
		const FMatch& Match = Matches[Index];
		TSharedRef<FJsonObject> Item = MakeShared<FJsonObject>();
		Item->SetStringField(TEXT("source_id"), Match.Document->SourceId);
		Item->SetStringField(TEXT("path"), Match.Document->AbsolutePath);
		Item->SetStringField(TEXT("title"), Match.Document->Title);
		Item->SetStringField(TEXT("scope"), Match.Document->Scope);
		Item->SetNumberField(TEXT("score"), Match.Score);
		Item->SetArrayField(TEXT("matched_terms"), StringArrayToJson(Match.MatchedTerms));
		Item->SetStringField(TEXT("excerpt"), Match.Excerpt);
		ResultValues.Add(MakeShared<FJsonValueObject>(Item));
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("query"), Query);
	OutResult->SetNumberField(TEXT("indexed_document_count"), Documents.Num());
	OutResult->SetArrayField(TEXT("results"), ResultValues);
	return true;
}

bool FVFXForgeKnowledgeGateway::ReadPlaybookContext(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	BuildDocumentIndex();
	const TArray<TSharedPtr<FJsonValue>>* SourceValues = nullptr;
	if (!Input.IsValid() || !Input->TryGetArrayField(TEXT("source_ids"), SourceValues) || !SourceValues)
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("source_ids must be an array of source IDs."));
		return false;
	}

	int32 MaxCharacters = MaxContextCharacters;
	double MaxCharactersNumber = 0.0;
	if (Input->TryGetNumberField(TEXT("max_characters"), MaxCharactersNumber))
	{
		MaxCharacters = FMath::Clamp(FMath::RoundToInt(MaxCharactersNumber), 1000, MaxContextCharacters);
	}

	TArray<TSharedPtr<FJsonValue>> DocumentsJson, SourceResults;
	int32 CharactersUsed = 0;
	for (const TSharedPtr<FJsonValue>& SourceValue : *SourceValues)
	{
		auto Status = MakeShared<FJsonObject>();
		Status->SetNumberField(TEXT("request_index"), SourceResults.Num());
		Status->SetStringField(TEXT("status"), TEXT("skipped"));
		Status->SetBoolField(TEXT("counted_as_read"), false);
		Status->SetNumberField(TEXT("returned_characters"), 0);
		SourceResults.Add(MakeShared<FJsonValueObject>(Status));
		FString SourceId;
		if (!SourceValue.IsValid() || !SourceValue->TryGetString(SourceId))
		{
			Status->SetStringField(TEXT("reason"), TEXT("invalid_source_id"));
			continue;
		}
		Status->SetStringField(TEXT("source_id"), SourceId);

		FKnowledgeDocument Document;
		FString Content;
		if (!FindDocumentBySourceId(SourceId, Document) || !LoadDocumentContent(Document, Content))
		{
			Status->SetStringField(TEXT("reason"), TEXT("source_not_found_or_unreadable"));
			continue;
		}
		Status->SetNumberField(TEXT("original_characters"), Content.Len());

		const int32 Remaining = MaxCharacters - CharactersUsed;
		if (Remaining <= 0)
		{
			Status->SetStringField(TEXT("reason"), TEXT("character_budget_exhausted"));
			continue;
		}
		if (Content.IsEmpty())
		{
			Status->SetStringField(TEXT("reason"), TEXT("empty_source"));
			continue;
		}
		const bool Truncated = Content.Len() > Remaining;

		Content.LeftInline(Remaining);
		TSharedRef<FJsonObject> Item = MakeShared<FJsonObject>();
		Item->SetStringField(TEXT("source_id"), Document.SourceId);
		Item->SetStringField(TEXT("path"), Document.AbsolutePath);
		Item->SetStringField(TEXT("title"), Document.Title);
		Item->SetStringField(TEXT("scope"), Document.Scope);
		Item->SetStringField(TEXT("content"), Content);
		DocumentsJson.Add(MakeShared<FJsonValueObject>(Item));
		CharactersUsed += Content.Len();
		Status->SetStringField(TEXT("status"), Truncated ? TEXT("truncated") : TEXT("returned"));
		Status->SetBoolField(TEXT("counted_as_read"), true);
		Status->SetNumberField(TEXT("returned_characters"), Content.Len());
		Status->SetStringField(TEXT("reason"), Truncated ? TEXT("character_budget") : TEXT("complete"));

		// Only content actually returned to the caller counts as read.
		ReadSourceIds.Add(Document.SourceId);
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetNumberField(TEXT("characters_used"), CharactersUsed);
	OutResult->SetArrayField(TEXT("documents"), DocumentsJson);
	OutResult->SetArrayField(TEXT("source_results"), SourceResults);
	OutResult->SetNumberField(TEXT("max_characters"), MaxCharacters);
	OutResult->SetStringField(TEXT("read_contract"), TEXT("Only a nonempty excerpt returned by this call is counted as read; truncated means excerpt coverage, not full-document coverage."));
	return true;
}

bool FVFXForgeKnowledgeGateway::CreateVisualAnalysis(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	FString Domain;
	FString RequestSummary;
	FString ErrorMessage;
	if (!ReadRequiredString(Input, TEXT("domain"), Domain, ErrorMessage)
		|| !ReadRequiredString(Input, TEXT("request_summary"), RequestSummary, ErrorMessage))
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), ErrorMessage);
		return false;
	}

	TArray<FString> Observations;
	TArray<FString> KnowledgeRefs;
	if (!ReadStringArray(Input, TEXT("observations"), Observations, ErrorMessage, true)
		|| !ReadStringArray(Input, TEXT("knowledge_refs"), KnowledgeRefs, ErrorMessage, true))
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), ErrorMessage);
		return false;
	}
	TArray<FString> RejectionCriteria;
	if (!ReadStringArray(Input, TEXT("rejection_criteria"), RejectionCriteria, ErrorMessage, true))
	{
		OutResult = MakeError(
			TEXT("ANALYSIS_REJECTION_CRITERIA_REQUIRED"),
			FString::Printf(
				TEXT("%s State observable conditions that stop implementation and return to analysis instead of endless parameter tuning."),
				*ErrorMessage));
		return false;
	}

	BuildDocumentIndex();
	for (const FString& KnowledgeRef : KnowledgeRefs)
	{
		FKnowledgeDocument ReferencedDocument;
		if (!FindDocumentBySourceId(KnowledgeRef, ReferencedDocument))
		{
			OutResult = MakeError(
				TEXT("KNOWLEDGE_REFERENCE_NOT_FOUND"),
				FString::Printf(TEXT("knowledge_refs contains an unknown source_id: %s"), *KnowledgeRef));
			return false;
		}
		if (!ReadSourceIds.Contains(KnowledgeRef))
		{
			OutResult = MakeError(
				TEXT("KNOWLEDGE_REFERENCE_NOT_READ"),
				FString::Printf(
					TEXT("knowledge_refs cites %s but read_playbook_context has not returned it in this editor session. search_playbook alone is not proof of reading."),
					*KnowledgeRef));
			return false;
		}
	}

	TSharedPtr<FJsonObject> VisualStructure;
	if (!ValidateVisualStructure(Input, VisualStructure, ErrorMessage))
	{
		OutResult = MakeError(TEXT("ANALYSIS_VISUAL_STRUCTURE_INVALID"), ErrorMessage);
		return false;
	}

	TArray<TSharedPtr<FJsonObject>> Hypotheses;
	if (!ReadObjectArray(Input, TEXT("hypotheses"), Hypotheses, ErrorMessage))
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), ErrorMessage);
		return false;
	}
	if (Hypotheses.Num() < MinHypotheses || Hypotheses.Num() > MaxHypotheses)
	{
		OutResult = MakeError(
			TEXT("ANALYSIS_HYPOTHESIS_COUNT_INVALID"),
			FString::Printf(
				TEXT("hypotheses must contain exactly %d or %d competing hypotheses, got %d."),
				MinHypotheses,
				MaxHypotheses,
				Hypotheses.Num()));
		return false;
	}

	TArray<FString> HypothesisIds;
	for (const TSharedPtr<FJsonObject>& Hypothesis : Hypotheses)
	{
		if (!ValidateHypothesis(Hypothesis, ErrorMessage))
		{
			OutResult = MakeError(TEXT("ANALYSIS_HYPOTHESIS_INVALID"), ErrorMessage);
			return false;
		}

		FString HypothesisId;
		Hypothesis->TryGetStringField(TEXT("id"), HypothesisId);
		if (HypothesisIds.Contains(HypothesisId))
		{
			OutResult = MakeError(
				TEXT("ANALYSIS_HYPOTHESIS_ID_DUPLICATE"),
				FString::Printf(TEXT("Hypothesis id %s is used more than once."), *HypothesisId));
			return false;
		}
		HypothesisIds.Add(HypothesisId);
	}

	const FString AnalysisId = FString::Printf(TEXT("analysis-%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	const TSharedPtr<FJsonObject>* LayerContract=nullptr;
	if(Input->HasField(TEXT("layer_contract"))&&(!Input->TryGetObjectField(TEXT("layer_contract"),LayerContract)||!VFXForgeReviewReadiness::ValidateContract(*LayerContract,ErrorMessage)))
	{OutResult=MakeError(TEXT("LAYER_CONTRACT_INVALID"),ErrorMessage.IsEmpty()?TEXT("layer_contract must be an object."):ErrorMessage);return false;}
	TSharedRef<FJsonObject> Analysis = MakeShared<FJsonObject>();
	Analysis->SetStringField(TEXT("analysis_id"), AnalysisId);
	Analysis->SetStringField(TEXT("status"), TEXT("draft"));
	Analysis->SetStringField(TEXT("domain"), Domain);
	Analysis->SetStringField(TEXT("request_summary"), RequestSummary);
	if(LayerContract)Analysis->SetObjectField(TEXT("layer_contract"),*LayerContract);
	Analysis->SetArrayField(TEXT("observations"), StringArrayToJson(Observations));
	Analysis->SetArrayField(TEXT("knowledge_refs"), StringArrayToJson(KnowledgeRefs));
	Analysis->SetObjectField(TEXT("visual_structure"), VisualStructure);
	Analysis->SetArrayField(TEXT("rejection_criteria"), StringArrayToJson(RejectionCriteria));
	Analysis->SetArrayField(TEXT("hypotheses"), [&Hypotheses]()
	{
		TArray<TSharedPtr<FJsonValue>> Values;
		for (const TSharedPtr<FJsonObject>& Hypothesis : Hypotheses)
		{
			Values.Add(MakeShared<FJsonValueObject>(Hypothesis.ToSharedRef()));
		}
		return Values;
	}());

	TArray<FString> Constraints;
	ReadStringArray(Input, TEXT("constraints"), Constraints, ErrorMessage, false);
	Analysis->SetArrayField(TEXT("constraints"), StringArrayToJson(Constraints));

	FString TargetAssetPath;
	if (Input->TryGetStringField(TEXT("target_asset_path"), TargetAssetPath) && !TargetAssetPath.IsEmpty())
	{
		Analysis->SetStringField(TEXT("target_asset_path"), TargetAssetPath);
	}

	const TSharedPtr<FJsonObject>* OrganizationPlan=nullptr;
	if(Input->TryGetObjectField(TEXT("organization_plan"),OrganizationPlan))Analysis->SetObjectField(TEXT("organization_plan"),*OrganizationPlan);
	RefreshOrganization(Analysis);
	Analyses.Add(AnalysisId, Analysis);
	OutResult = Analysis;
	return true;
}

bool FVFXForgeKnowledgeGateway::GetVisualAnalysis(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult) const
{
	FString AnalysisId;
	FString ErrorMessage;
	if (!ReadRequiredString(Input, TEXT("analysis_id"), AnalysisId, ErrorMessage))
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), ErrorMessage);
		return false;
	}

	const TSharedPtr<FJsonObject>* Analysis = Analyses.Find(AnalysisId);
	if (!Analysis || !Analysis->IsValid())
	{
		OutResult = MakeError(TEXT("ANALYSIS_NOT_FOUND"), TEXT("The visual analysis ID is unknown or stale."));
		return false;
	}
	RefreshOrganization(*Analysis);
	OutResult = *Analysis;
	return true;
}

bool FVFXForgeKnowledgeGateway::AuditOrganizationPlan(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& OutResult) const
{
 if(!GetVisualAnalysis(Input,OutResult))return false;
 OutResult=RefreshOrganization(OutResult,true);return true;
}

bool FVFXForgeKnowledgeGateway::ApproveVisualAnalysis(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	FString AnalysisId;
	FString SelectedHypothesisId;
	FString ErrorMessage;
	if (!ReadRequiredString(Input, TEXT("analysis_id"), AnalysisId, ErrorMessage)
		|| !ReadRequiredString(Input, TEXT("selected_hypothesis_id"), SelectedHypothesisId, ErrorMessage))
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), ErrorMessage);
		return false;
	}

	const TSharedPtr<FJsonObject>* Analysis = Analyses.Find(AnalysisId);
	if (!Analysis || !Analysis->IsValid())
	{
		OutResult = MakeError(TEXT("ANALYSIS_NOT_FOUND"), TEXT("The visual analysis ID is unknown or stale."));
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* Hypotheses = nullptr;
	if (!(*Analysis)->TryGetArrayField(TEXT("hypotheses"), Hypotheses) || !Hypotheses)
	{
		OutResult = MakeError(TEXT("ANALYSIS_INVALID"), TEXT("The analysis has no hypotheses."));
		return false;
	}

	bool bFound = false;
	for (const TSharedPtr<FJsonValue>& Value : *Hypotheses)
	{
		const TSharedPtr<FJsonObject>* Hypothesis = nullptr;
		if (Value.IsValid() && Value->TryGetObject(Hypothesis) && Hypothesis && Hypothesis->IsValid())
		{
			FString HypothesisId;
			(*Hypothesis)->TryGetStringField(TEXT("id"), HypothesisId);
			bFound = bFound || HypothesisId == SelectedHypothesisId;
		}
	}
	if (!bFound)
	{
		OutResult = MakeError(TEXT("HYPOTHESIS_NOT_FOUND"), TEXT("selected_hypothesis_id is not present in the analysis."));
		return false;
	}

	auto Organization=RefreshOrganization(*Analysis);
	if(Organization->GetBoolField(TEXT("blocking"))){OutResult=MakeError(TEXT("ORGANIZATION_PLAN_BLOCKED"),TEXT("Owner profile explicitly enforces organization rules."));OutResult->SetObjectField(TEXT("organization_audit"),Organization);return false;}
	(*Analysis)->SetStringField(TEXT("status"), TEXT("approved"));
	(*Analysis)->SetStringField(TEXT("approved_hypothesis_id"), SelectedHypothesisId);
	OutResult = *Analysis;
	return true;
}

bool FVFXForgeKnowledgeGateway::ValidateApprovedAnalysis(
	const FString& AnalysisId,
	const FString& ToolsetName,
	const FString& ToolName,
	TSharedPtr<FJsonObject>& OutResult) const
{
	if (AnalysisId.IsEmpty())
	{
		OutResult = MakeError(
			TEXT("KNOWLEDGE_GATE_REQUIRED"),
			FString::Printf(TEXT("%s.%s requires an approved analysis_id from Knowledge.create_visual_analysis and Knowledge.approve_visual_analysis."), *ToolsetName, *ToolName));
		return false;
	}

	const TSharedPtr<FJsonObject>* Analysis = Analyses.Find(AnalysisId);
	FString Status;
	if (!Analysis || !Analysis->IsValid() || !(*Analysis)->TryGetStringField(TEXT("status"), Status) || Status != TEXT("approved"))
	{
		OutResult = MakeError(
			TEXT("KNOWLEDGE_ANALYSIS_NOT_APPROVED"),
			TEXT("The supplied analysis_id is missing, stale, or still a draft."));
		return false;
	}
	auto Organization=RefreshOrganization(*Analysis);
	if(Organization->GetBoolField(TEXT("blocking"))){OutResult=MakeError(TEXT("ORGANIZATION_PLAN_BLOCKED"),TEXT("Owner profile explicitly enforces organization rules."));OutResult->SetObjectField(TEXT("organization_audit"),Organization);return false;}
	return true;
}

void FVFXForgeKnowledgeGateway::BuildDocumentIndex() const
{
	if (bIndexBuilt)
	{
		return;
	}

	Documents.Reset();
	for (const FString& Root : ConfiguredRoots)
	{
		TArray<FString> Files;
		IFileManager::Get().FindFilesRecursive(Files, *Root, TEXT("*.*"), true, false);
		for (const FString& File : Files)
		{
			if (!IsSupportedKnowledgeFile(File) || Documents.Num() >= MaxIndexedDocuments)
			{
				continue;
			}

			FKnowledgeDocument Document;
			Document.AbsolutePath = FPaths::ConvertRelativePathToFull(File);
			FPaths::NormalizeFilename(Document.AbsolutePath);
			Document.SourceId = MakeSourceId(Document.AbsolutePath);
			Document.Scope = NormalizeScope(Document.AbsolutePath);
			Document.Title = FPaths::GetBaseFilename(Document.AbsolutePath);
			Documents.Add(MoveTemp(Document));
		}
	}
	bIndexBuilt = true;
}

bool FVFXForgeKnowledgeGateway::LoadDocumentContent(
	const FKnowledgeDocument& Document,
	FString& OutContent) const
{
	return FFileHelper::LoadFileToString(OutContent, *Document.AbsolutePath);
}

bool FVFXForgeKnowledgeGateway::FindDocumentBySourceId(
	const FString& SourceId,
	FKnowledgeDocument& OutDocument) const
{
	for (const FKnowledgeDocument& Document : Documents)
	{
		if (Document.SourceId == SourceId)
		{
			OutDocument = Document;
			return true;
		}
	}
	return false;
}

TSharedRef<FJsonObject> FVFXForgeKnowledgeGateway::MakeError(
	const FString& Code,
	const FString& Message)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), false);
	Result->SetStringField(TEXT("error_code"), Code);
	Result->SetStringField(TEXT("error_message"), Message);
	return Result;
}

FString FVFXForgeKnowledgeGateway::MakeSourceId(const FString& AbsolutePath)
{
	FString Normalized = AbsolutePath;
	FPaths::NormalizeFilename(Normalized);
	return TEXT("knowledge://") + Normalized;
}

FString FVFXForgeKnowledgeGateway::ExtractTitle(
	const FString& AbsolutePath,
	const FString& Content)
{
	(void)Content;
	return FPaths::GetBaseFilename(AbsolutePath);
}

bool FVFXForgeKnowledgeGateway::ReadRequiredString(
	const TSharedPtr<FJsonObject>& Input,
	const TCHAR* FieldName,
	FString& OutValue,
	FString& OutErrorMessage)
{
	if (!Input.IsValid() || !Input->TryGetStringField(FieldName, OutValue) || OutValue.IsEmpty())
	{
		OutErrorMessage = FString::Printf(TEXT("%s must be a non-empty string."), FieldName);
		return false;
	}
	return true;
}

bool FVFXForgeKnowledgeGateway::ReadStringArray(
	const TSharedPtr<FJsonObject>& Input,
	const TCHAR* FieldName,
	TArray<FString>& OutValues,
	FString& OutErrorMessage,
	bool bRequired)
{
	OutValues.Reset();
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (!Input.IsValid() || !Input->TryGetArrayField(FieldName, Values) || !Values)
	{
		if (!bRequired)
		{
			return true;
		}
		OutErrorMessage = FString::Printf(TEXT("%s must be an array of strings."), FieldName);
		return false;
	}

	for (const TSharedPtr<FJsonValue>& Value : *Values)
	{
		FString StringValue;
		if (!Value.IsValid() || !Value->TryGetString(StringValue) || StringValue.IsEmpty())
		{
			OutErrorMessage = FString::Printf(TEXT("%s must contain only non-empty strings."), FieldName);
			return false;
		}
		OutValues.AddUnique(StringValue);
	}
	if (bRequired && OutValues.Num() == 0)
	{
		OutErrorMessage = FString::Printf(TEXT("%s must not be empty."), FieldName);
		return false;
	}
	return true;
}

bool FVFXForgeKnowledgeGateway::ValidateVisualStructure(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutVisualStructure,
	FString& OutErrorMessage)
{
	const TSharedPtr<FJsonObject>* Structure = nullptr;
	if (!Input.IsValid() || !Input->TryGetObjectField(TEXT("visual_structure"), Structure) || !Structure || !Structure->IsValid())
	{
		OutErrorMessage = TEXT("visual_structure must be an object describing silhouette, topology, spatial_organization, motion_model, value_structure, color_structure, layer_decomposition, representation_constraints, and performance_constraints.");
		return false;
	}

	TSharedRef<FJsonObject> Validated = MakeShared<FJsonObject>();
	for (const TCHAR* FieldName : VisualStructureStringFields)
	{
		FString Value;
		if (!ReadRequiredString(*Structure, FieldName, Value, OutErrorMessage))
		{
			OutErrorMessage = FString::Printf(TEXT("visual_structure.%s"), *OutErrorMessage);
			return false;
		}
		Validated->SetStringField(FieldName, Value);
	}

	for (const TCHAR* FieldName : VisualStructureArrayFields)
	{
		TArray<FString> Values;
		if (!ReadStringArray(*Structure, FieldName, Values, OutErrorMessage, true))
		{
			OutErrorMessage = FString::Printf(TEXT("visual_structure.%s"), *OutErrorMessage);
			return false;
		}
		Validated->SetArrayField(FieldName, StringArrayToJson(Values));
	}

	OutVisualStructure = Validated;
	return true;
}

bool FVFXForgeKnowledgeGateway::ValidateHypothesis(
	const TSharedPtr<FJsonObject>& Hypothesis,
	FString& OutErrorMessage)
{
	FString HypothesisId;
	if (!ReadRequiredString(Hypothesis, TEXT("id"), HypothesisId, OutErrorMessage))
	{
		OutErrorMessage = FString::Printf(TEXT("Invalid hypothesis: %s"), *OutErrorMessage);
		return false;
	}

	for (const TCHAR* FieldName : HypothesisStringFields)
	{
		FString Value;
		if (!ReadRequiredString(Hypothesis, FieldName, Value, OutErrorMessage))
		{
			OutErrorMessage = FString::Printf(TEXT("Hypothesis %s: %s"), *HypothesisId, *OutErrorMessage);
			return false;
		}
	}

	for (const TCHAR* FieldName : HypothesisArrayFields)
	{
		TArray<FString> Values;
		if (!ReadStringArray(Hypothesis, FieldName, Values, OutErrorMessage, true))
		{
			OutErrorMessage = FString::Printf(TEXT("Hypothesis %s: %s"), *HypothesisId, *OutErrorMessage);
			return false;
		}
	}
	return true;
}

bool FVFXForgeKnowledgeGateway::ReadObjectArray(
	const TSharedPtr<FJsonObject>& Input,
	const TCHAR* FieldName,
	TArray<TSharedPtr<FJsonObject>>& OutValues,
	FString& OutErrorMessage)
{
	OutValues.Reset();
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (!Input.IsValid() || !Input->TryGetArrayField(FieldName, Values) || !Values)
	{
		OutErrorMessage = FString::Printf(TEXT("%s must be an array of objects."), FieldName);
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : *Values)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(Object) || !Object || !Object->IsValid())
		{
			OutErrorMessage = FString::Printf(TEXT("%s must contain only objects."), FieldName);
			return false;
		}
		OutValues.Add(*Object);
	}
	return true;
}

TArray<TSharedPtr<FJsonValue>> FVFXForgeKnowledgeGateway::StringArrayToJson(
	const TArray<FString>& Values)
{
	TArray<TSharedPtr<FJsonValue>> Result;
	Result.Reserve(Values.Num());
	for (const FString& Value : Values)
	{
		Result.Add(MakeShared<FJsonValueString>(Value));
	}
	return Result;
}

void FVFXForgeKnowledgeGateway::Reset()
{
	Analyses.Reset();
	Documents.Reset();
	ReadSourceIds.Reset();
	bIndexBuilt = false;
}

