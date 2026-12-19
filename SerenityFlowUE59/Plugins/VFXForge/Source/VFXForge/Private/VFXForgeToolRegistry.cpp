#include "VFXForgeToolRegistry.h"
#include "VFXForgeCacheCleanup.h"
#include "VFXForgeReviewSweep.h"
#include "VFXForgeFrameReview.h"
#include "VFXForgeArgumentValidation.h"

#include "Dom/JsonValue.h"

namespace
{
TSharedRef<FJsonObject> MakeRegistryError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), false);
	Result->SetStringField(TEXT("error_code"), Code);
	Result->SetStringField(TEXT("error_message"), Message);
	return Result;
}
}

const TCHAR* FVFXForgeToolRegistry::SideEffectToString(const EVFXForgeToolSideEffect SideEffect)
{
	switch (SideEffect)
	{
	case EVFXForgeToolSideEffect::ReadOnly:
		return TEXT("read_only");
	case EVFXForgeToolSideEffect::Preview:
		return TEXT("preview");
	case EVFXForgeToolSideEffect::Destructive:
		return TEXT("destructive");
	case EVFXForgeToolSideEffect::Mutate:
	default:
		return TEXT("mutate");
	}
}

EVFXForgeToolSideEffect FVFXForgeToolRegistry::ClassifyDefaultSideEffect(
	const FString& ToolsetName,
	const FString& ToolName,
	const bool bRequiresKnowledgeGate)
{
	if (!bRequiresKnowledgeGate)
	{
		if (ToolsetName == TEXT("MaterialAnalysis")
			|| (ToolsetName == TEXT("Knowledge") && (ToolName == TEXT("create_visual_analysis") || ToolName == TEXT("approve_visual_analysis")))
			|| ToolName.StartsWith(TEXT("preview_"))
			|| ToolName.StartsWith(TEXT("plan_"))
			|| ToolName == TEXT("set_niagara_preview_simulation")
			|| ToolName == TEXT("begin_niagara_preview_tuning")
			|| ToolName == TEXT("restore_niagara_preview_tuning")
			|| ToolName == TEXT("end_niagara_preview_tuning")
			|| ToolName == TEXT("set_viewport_camera")
			|| ToolName == TEXT("vfx_experiment")
			|| ToolName == TEXT("niagara_deterministic_capture")
			|| ToolName == TEXT("niagara_parameter_sweep"))
		{
			return EVFXForgeToolSideEffect::Preview;
		}
		return EVFXForgeToolSideEffect::ReadOnly;
	}

	if (ToolsetName == TEXT("Python")
		|| ToolName.StartsWith(TEXT("remove_"))
		|| ToolName.StartsWith(TEXT("delete_")))
	{
		return EVFXForgeToolSideEffect::Destructive;
	}
	return EVFXForgeToolSideEffect::Mutate;
}

bool FVFXForgeToolRegistry::RegisterTool(
	const FVFXForgeToolDefinition& Definition,
	FString& OutError)
{
	if (Definition.ToolsetName.IsEmpty() || Definition.Name.IsEmpty())
	{
		OutError = TEXT("ToolsetName and Name are required.");
		return false;
	}

	if (!Definition.Execute.IsBound())
	{
		OutError = FString::Printf(
			TEXT("Tool %s.%s has no execute delegate."),
			*Definition.ToolsetName,
			*Definition.Name);
		return false;
	}

	FVFXForgeToolDefinition RegisteredDefinition = Definition;
	RegisteredDefinition.bRequiresKnowledgeGate =
		RegisteredDefinition.bRequiresKnowledgeGate
		|| ShouldRequireKnowledgeGate(RegisteredDefinition.ToolsetName, RegisteredDefinition.Name);
	if (!RegisteredDefinition.bExplicitSideEffect)
	{
		RegisteredDefinition.SideEffect = ClassifyDefaultSideEffect(
			RegisteredDefinition.ToolsetName,
			RegisteredDefinition.Name,
			RegisteredDefinition.bRequiresKnowledgeGate);
	}
	if (RegisteredDefinition.bRequiresKnowledgeGate)
	{
		AddKnowledgeGateToSchema(RegisteredDefinition.InputSchema);
	}

	FToolMap& Tools = Toolsets.FindOrAdd(RegisteredDefinition.ToolsetName);
	if (Tools.Contains(RegisteredDefinition.Name))
	{
		OutError = FString::Printf(
			TEXT("Tool %s.%s is already registered."),
			*RegisteredDefinition.ToolsetName,
			*RegisteredDefinition.Name);
		return false;
	}

	Tools.Add(RegisteredDefinition.Name, MoveTemp(RegisteredDefinition));
	return true;
}

void FVFXForgeToolRegistry::SetKnowledgeGateValidator(
	const FVFXForgeKnowledgeGateValidator& InValidator)
{
	KnowledgeGateValidator = InValidator;
}

TSharedRef<FJsonObject> FVFXForgeToolRegistry::ListToolsets() const
{
	TArray<FString> ToolsetNames;
	Toolsets.GenerateKeyArray(ToolsetNames);
	ToolsetNames.Sort();

	TArray<TSharedPtr<FJsonValue>> ToolsetValues;
	for (const FString& ToolsetName : ToolsetNames)
	{
		const FToolMap* Tools = Toolsets.Find(ToolsetName);
		TSharedRef<FJsonObject> ToolsetObject = MakeShared<FJsonObject>();
		ToolsetObject->SetStringField(TEXT("name"), ToolsetName);
		ToolsetObject->SetNumberField(TEXT("tool_count"), Tools ? Tools->Num() : 0);
		ToolsetValues.Add(MakeShared<FJsonValueObject>(ToolsetObject));
	}

	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), true);
	Result->SetArrayField(TEXT("toolsets"), ToolsetValues);
	return Result;
}

TSharedRef<FJsonObject> FVFXForgeToolRegistry::DescribeToolset(const FString& ToolsetName, const FString& FilterQuery) const
{
	const FToolMap* Tools = Toolsets.Find(ToolsetName);
	if (!Tools)
	{
		const auto Error = MakeRegistryError(
			TEXT("TOOLSET_NOT_FOUND"),
			FString::Printf(TEXT("Toolset not found: %s."), *ToolsetName));
		TArray<FString> Names; Toolsets.GenerateKeyArray(Names); Names.Sort();
		TArray<TSharedPtr<FJsonValue>> Candidates;
		for (int32 Index = 0; Index < FMath::Min(Names.Num(), 10); ++Index)
			Candidates.Add(MakeShared<FJsonValueString>(Names[Index]));
		Error->SetArrayField(TEXT("valid_candidates"), Candidates);
		Error->SetStringField(TEXT("suggested_next_tool"), TEXT("list_toolsets"));
		auto Context = MakeShared<FJsonObject>(); Context->SetStringField(TEXT("toolset_name"), ToolsetName);
		Error->SetObjectField(TEXT("object_context"), Context);
		return Error;
	}

	const FString TrimmedFilter = FilterQuery.TrimStartAndEnd();
	TArray<FString> FilterTokens;
	if (!TrimmedFilter.IsEmpty())
	{
		TrimmedFilter.ParseIntoArrayWS(FilterTokens);
	}

	TArray<FString> ToolNames;
	Tools->GenerateKeyArray(ToolNames);
	ToolNames.Sort();

	TArray<TSharedPtr<FJsonValue>> ToolValues;
	for (const FString& ToolName : ToolNames)
	{
		const FVFXForgeToolDefinition& Definition = Tools->FindChecked(ToolName);
		if (!FilterTokens.IsEmpty())
		{
			bool bAllTokensMatch = true;
			for (const FString& Token : FilterTokens)
			{
				if (!Definition.Name.Contains(Token, ESearchCase::IgnoreCase)
					&& !Definition.Description.Contains(Token, ESearchCase::IgnoreCase))
				{
					bAllTokensMatch = false;
					break;
				}
			}
			if (!bAllTokensMatch)
			{
				continue;
			}
		}

		TSharedRef<FJsonObject> ToolObject = MakeShared<FJsonObject>();
		ToolObject->SetStringField(TEXT("name"), Definition.Name);
		ToolObject->SetStringField(TEXT("description"), Definition.Description);
		ToolObject->SetBoolField(TEXT("requires_knowledge_gate"), Definition.bRequiresKnowledgeGate);
		ToolObject->SetStringField(TEXT("side_effect"), SideEffectToString(Definition.SideEffect));
		ToolObject->SetObjectField(
			TEXT("input_schema"),
			Definition.InputSchema.IsValid()
				? Definition.InputSchema
				: MakeShared<FJsonObject>());
		ToolValues.Add(MakeShared<FJsonValueObject>(ToolObject));
	}

	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), true);
	Result->SetStringField(TEXT("toolset_name"), ToolsetName);
	Result->SetNumberField(TEXT("total_tools_in_toolset"), ToolNames.Num());
	Result->SetNumberField(TEXT("matched_tool_count"), ToolValues.Num());
	if (!TrimmedFilter.IsEmpty())
	{
		Result->SetStringField(TEXT("filter"), TrimmedFilter);
	}
	Result->SetArrayField(TEXT("tools"), ToolValues);
	return Result;
}

bool FVFXForgeToolRegistry::ExecuteTool(
	const FString& ToolsetName,
	const FString& ToolName,
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult) const
{
	if (!IsInGameThread())
	{
		OutResult = MakeRegistryError(
			TEXT("GAME_THREAD_REQUIRED"),
			TEXT("Forge tools must execute on the Unreal game thread."));
		return false;
	}

	const FToolMap* Tools = Toolsets.Find(ToolsetName);
	const FVFXForgeToolDefinition* Tool = Tools ? Tools->Find(ToolName) : nullptr;
    if(VFXForgeCacheCleanup::IsRunning())
    {OutResult=MakeRegistryError(TEXT("CACHE_CLEANUP_IN_PROGRESS"),TEXT("Forge cache cleanup is running. Retry the tool after the cleanup notification completes."));return false;}
	if (!Tool)
	{
		OutResult = MakeRegistryError(
			TEXT("TOOL_NOT_FOUND"),
			FString::Printf(TEXT("Tool not found: %s.%s. Select an identifier from the registered candidates."), *ToolsetName, *ToolName));
		TArray<FString> Names;
		if (Tools) Tools->GenerateKeyArray(Names); else Toolsets.GenerateKeyArray(Names);
		Names.Sort();
		TArray<TSharedPtr<FJsonValue>> Candidates;
		for (int32 Index = 0; Index < FMath::Min(Names.Num(), 10); ++Index)
		{
			auto Candidate = MakeShared<FJsonObject>();
			Candidate->SetStringField(TEXT("toolset_name"), Tools ? ToolsetName : Names[Index]);
			if (Tools) Candidate->SetStringField(TEXT("tool_name"), Names[Index]);
			Candidates.Add(MakeShared<FJsonValueObject>(Candidate));
		}
		OutResult->SetArrayField(TEXT("valid_candidates"), Candidates);
		OutResult->SetStringField(TEXT("suggested_next_tool"), Tools ? TEXT("describe_toolset") : TEXT("list_toolsets"));
		auto Context = MakeShared<FJsonObject>();
		Context->SetStringField(TEXT("toolset_name"), ToolsetName); Context->SetStringField(TEXT("tool_name"), ToolName);
		OutResult->SetObjectField(TEXT("object_context"), Context);
		return false;
	}

	const TSharedPtr<FJsonObject> SafeInput = Input.IsValid()
		? Input
		: MakeShared<FJsonObject>();
	if (ToolsetName == TEXT("Niagara") || ToolsetName == TEXT("VFXReview"))
	{
        // VFXReview contains both legacy system_path tools and newer canonical
        // asset_path tools. Select the declared contract before validation.
        const TSharedPtr<FJsonObject>* Properties=nullptr;
        const bool HasProperties=Tool->InputSchema.IsValid()&&Tool->InputSchema->TryGetObjectField(TEXT("properties"),Properties);
        const bool UseAssetPath=ToolsetName==TEXT("Niagara")||(HasProperties&&(*Properties)->HasField(TEXT("asset_path"))&&!(*Properties)->HasField(TEXT("system_path")));
		FString AssetPath;
		FString SystemPath;
		const bool bHasAssetPath = SafeInput->TryGetStringField(TEXT("asset_path"), AssetPath) && !AssetPath.IsEmpty();
		const bool bHasSystemPath = SafeInput->TryGetStringField(TEXT("system_path"), SystemPath) && !SystemPath.IsEmpty();
		if (bHasAssetPath && bHasSystemPath && AssetPath != SystemPath)
		{
			OutResult = MakeRegistryError(TEXT("INVALID_ARGUMENT"), TEXT("asset_path and system_path must match when both are provided."));
			return false;
		}
		if (UseAssetPath && bHasSystemPath && !bHasAssetPath)
		{
			SafeInput->SetStringField(TEXT("asset_path"), SystemPath);
			SafeInput->RemoveField(TEXT("system_path"));
		}
		else if (UseAssetPath && bHasAssetPath && bHasSystemPath)
		{
			SafeInput->RemoveField(TEXT("system_path"));
		}
		else if (!UseAssetPath && bHasAssetPath && !bHasSystemPath)
		{
			SafeInput->SetStringField(TEXT("system_path"), AssetPath);
			SafeInput->RemoveField(TEXT("asset_path"));
		}
		else if (!UseAssetPath && bHasAssetPath && bHasSystemPath)
		{
			SafeInput->RemoveField(TEXT("asset_path"));
		}
	}

    if (VFXForgeReviewSweep::IsRunning() && ToolsetName != TEXT("Knowledge")
        && !(ToolsetName == TEXT("VFXReview") && (ToolName == TEXT("poll_vfx_review_sweep") || ToolName == TEXT("cancel_vfx_review_sweep"))))
    {
        OutResult = MakeRegistryError(TEXT("REVIEW_SWEEP_IN_PROGRESS"), TEXT("A review sweep owns the viewport and transient capture state. Poll or cancel it before other tools."));
        return false;
    }
    if(VFXForgeFrameReview::IsActive()&&ToolsetName==TEXT("VFXReview")&&ToolName!=TEXT("frame_review")&&ToolName!=TEXT("get_niagara_compile_diagnostics")&&ToolName!=TEXT("check_vfx_review_ready")&&ToolName!=TEXT("vfx_experiment"))
    {
        OutResult=MakeRegistryError(TEXT("FRAME_REVIEW_IN_PROGRESS"),TEXT("Frame Review owns component playback and viewport exposure. End it before another review/capture tool."));return false;
    }
    FString InvalidPath, InvalidReason;
    if (!VFXForgeArgumentValidation::Validate(Tool->InputSchema, SafeInput, InvalidPath, InvalidReason))
    {
        OutResult = MakeRegistryError(TEXT("INVALID_ARGUMENT"), InvalidReason);
        OutResult->SetStringField(TEXT("argument_path"), InvalidPath);
        OutResult->SetStringField(TEXT("suggested_next_tool"), TEXT("describe_toolset"));
        auto Context = MakeShared<FJsonObject>();
        Context->SetStringField(TEXT("toolset_name"), ToolsetName);
        Context->SetStringField(TEXT("tool_name"), ToolName);
        OutResult->SetObjectField(TEXT("object_context"), Context);
        return false;
    }
	if (Tool->bRequiresKnowledgeGate)
	{
		if (!KnowledgeGateValidator.IsBound())
		{
			OutResult = MakeRegistryError(
				TEXT("EDIT_GATE_UNAVAILABLE"),
				FString::Printf(TEXT("%s.%s requires a bound Knowledge authoring validator."), *ToolsetName, *ToolName));
			return false;
		}
		FString AnalysisId;
		SafeInput->TryGetStringField(TEXT("analysis_id"), AnalysisId);
		if (!KnowledgeGateValidator.Execute(AnalysisId, ToolsetName, ToolName, OutResult))
		{
			return false;
		}
	}
	return Tool->Execute.Execute(SafeInput, OutResult);
}

bool FVFXForgeToolRegistry::ShouldRequireKnowledgeGate(
	const FString& ToolsetName,
	const FString& ToolName)
{
	if (ToolsetName == TEXT("Knowledge")
		|| ToolsetName == TEXT("MaterialAnalysis")
		|| ToolsetName == TEXT("AssetRegistry")
		|| ToolsetName == TEXT("System"))
	{
		return false;
	}

	if (ToolsetName == TEXT("Material"))
	{
		return ToolName != TEXT("inspect_material")
			&& ToolName != TEXT("get_material_edit")
			&& ToolName != TEXT("validate_material_edit")
			// These mentor queries are strictly read-only.  Requiring an approved
			// analysis here would prevent their intended use while studying a graph.
			&& ToolName != TEXT("get_material_editor_context")
			&& ToolName != TEXT("inspect_material_region")
			&& ToolName != TEXT("trace_material_flow")
			&& ToolName != TEXT("get_material_shader_stats")
			&& ToolName != TEXT("describe_material_function")
			&& ToolName != TEXT("inspect_material_function_extraction")
			&& ToolName != TEXT("audit_material_layout");
	}
	if (ToolsetName == TEXT("MaterialInstance"))
	{
		return ToolName != TEXT("inspect_material_instance");
	}
	if (ToolsetName == TEXT("MaterialRuntime"))
	{
		return ToolName != TEXT("inspect_actor_material_slots");
	}
	if (ToolsetName == TEXT("Niagara"))
	{
		return ToolName != TEXT("get_niagara_parameter")
			&& ToolName != TEXT("validate_niagara_stack")
			&& ToolName != TEXT("validate_niagara_system_dependencies")
			&& ToolName != TEXT("capture_niagara_input_guard")
			&& ToolName != TEXT("audit_niagara_simulation")
			&& ToolName != TEXT("audit_niagara_system_checklist")
			&& ToolName != TEXT("poll_niagara_simulation_audit")
			// These operate on compilation/preview state, not authored graph data.
			&& ToolName != TEXT("compile_niagara_system")
			&& ToolName != TEXT("set_niagara_preview_simulation")
			// Preview-scene GPU SimCache read. It does not author the graph, compile, or save.
			&& ToolName != TEXT("read_niagara_gpu_sim_cache")
			&& ToolName != TEXT("begin_niagara_gpu_sim_cache")
			&& ToolName != TEXT("poll_niagara_gpu_sim_cache")
			&& ToolName != TEXT("niagara_deterministic_capture")
			&& ToolName != TEXT("niagara_parameter_sweep")
			&& ToolName != TEXT("lint_niagara_hlsl_physics")
			&& ToolName != TEXT("probe_niagara_simcache")
			&& ToolName != TEXT("verify_niagara_runtime_contracts")
			&& ToolName != TEXT("list_user_parameters")
			&& ToolName != TEXT("inspect_niagara_system")
			&& ToolName != TEXT("inspect_niagara_effect_type")
			&& ToolName != TEXT("inspect_niagara_asset")
			&& ToolName != TEXT("get_niagara_user_parameter_defaults")
			&& ToolName != TEXT("get_niagara_texture_user_parameter")
			&& ToolName != TEXT("get_niagara_module_inputs")
			&& ToolName != TEXT("get_niagara_module_input_curve")
			&& ToolName != TEXT("get_niagara_curve_data")
			&& ToolName != TEXT("inspect_niagara_script_graph")
			&& ToolName != TEXT("inspect_niagara_components")
			&& ToolName != TEXT("export_niagara_recipe")
			&& ToolName != TEXT("get_niagara_renderer_properties")
			&& ToolName != TEXT("get_niagara_stack_issues")
			&& ToolName != TEXT("inspect_simulation_stage_stack")
			&& ToolName != TEXT("get_niagara_ribbon_link_order_binding")
			&& ToolName != TEXT("get_niagara_light_renderer_bindings")
			&& ToolName != TEXT("get_niagara_baker_settings")
			&& ToolName != TEXT("get_niagara_small_bake_job");
	}
	if (ToolsetName == TEXT("VFXAssets"))
	{
		return ToolName != TEXT("inspect_vfx_source")
			&& ToolName != TEXT("preview_source_art_job")
			&& ToolName != TEXT("preview_source_art_relocation")
			&& ToolName != TEXT("inspect_source_art_link")
			&& ToolName != TEXT("poll_source_art_export")
			&& ToolName != TEXT("preview_source_art_import")
			&& ToolName != TEXT("validate_vfx_flipbook")
			&& ToolName != TEXT("validate_vdb_asset");
	}
	if (ToolsetName == TEXT("VFXReview"))
	{
		return ToolName != TEXT("audit_vfx_budget")
			// Bounded experiment metadata only; never authors FX or executes harness edits.
			&& ToolName != TEXT("vfx_experiment")
			&& ToolName != TEXT("poll_vfx_review_sweep")
			&& ToolName != TEXT("cancel_vfx_review_sweep")
			&& ToolName != TEXT("poll_vfx_budget_audit")
			&& ToolName != TEXT("get_niagara_editor_context")
			// These bridge entries only issue GETs; all existing write gates stay intact.
			&& ToolName != TEXT("get_review_lab_marks")
			&& ToolName != TEXT("get_review_lab_job")
			&& ToolName != TEXT("inspect_review_asset_checkpoint")
			&& ToolName != TEXT("capture_niagara_editor_preview")
            && ToolName != TEXT("capture_vfx_frame")
			&& ToolName != TEXT("compare_niagara_preview_images")
			&& ToolName != TEXT("get_niagara_compile_diagnostics")
			&& ToolName != TEXT("check_vfx_review_ready")
			&& ToolName != TEXT("profile_niagara_editor_preview")
			&& ToolName != TEXT("begin_niagara_preview_tuning")
			&& ToolName != TEXT("restore_niagara_preview_tuning")
			&& ToolName != TEXT("end_niagara_preview_tuning")
			&& ToolName != TEXT("profile_vfx_review")
			&& ToolName != TEXT("analyze_niagara_bounds")
			&& ToolName != TEXT("end_vfx_review_session");
	}
	if (ToolsetName == TEXT("Scene"))
	{
		return ToolName != TEXT("find_actors")
			&& ToolName != TEXT("get_transform")
			&& ToolName != TEXT("set_viewport_camera")
			&& ToolName != TEXT("take_viewport_screenshot")
			// Observation only, like the single screenshot: temporary viewport state is restored afterwards.
			&& ToolName != TEXT("start_realtime_viewport_capture_sequence")
			&& ToolName != TEXT("get_realtime_viewport_capture_sequence");
	}
	if (ToolsetName == TEXT("Blueprint"))
	{
		return ToolName != TEXT("inspect_blueprint_graph")
			&& ToolName != TEXT("plan_blueprint_graph_edit")
			&& ToolName != TEXT("inspect_blueprint_structure")
			&& ToolName != TEXT("inspect_blueprint_cached_defaults")
			&& ToolName != TEXT("inspect_blueprint_dependencies")
			&& ToolName != TEXT("inspect_camera_shake_blueprint");
	}
	if (ToolsetName == TEXT("Python"))
	{
		return true;
	}
	return false;
}

void FVFXForgeToolRegistry::AddKnowledgeGateToSchema(
	TSharedPtr<FJsonObject>& Schema)
{
	if (!Schema.IsValid())
	{
		Schema = MakeShared<FJsonObject>();
	}

	TSharedPtr<FJsonObject> Properties;
	const TSharedPtr<FJsonObject>* ExistingProperties = nullptr;
	if (Schema->TryGetObjectField(TEXT("properties"), ExistingProperties)
		&& ExistingProperties
		&& ExistingProperties->IsValid())
	{
		Properties = *ExistingProperties;
	}
	else
	{
		Properties = MakeShared<FJsonObject>();
		Schema->SetObjectField(TEXT("properties"), Properties);
	}

	if (!Properties->HasField(TEXT("analysis_id")))
	{
		TSharedRef<FJsonObject> AnalysisProperty = MakeShared<FJsonObject>();
		AnalysisProperty->SetStringField(TEXT("type"), TEXT("string"));
		AnalysisProperty->SetStringField(
			TEXT("description"),
			TEXT("Required approved Knowledge visual analysis ID. Create and approve it before editor mutation."));
		Properties->SetObjectField(TEXT("analysis_id"), AnalysisProperty);
	}

	TArray<TSharedPtr<FJsonValue>> Required;
	const TArray<TSharedPtr<FJsonValue>>* ExistingRequired = nullptr;
	if (Schema->TryGetArrayField(TEXT("required"), ExistingRequired) && ExistingRequired)
	{
		Required = *ExistingRequired;
	}
	bool bAlreadyRequired = false;
	for (const TSharedPtr<FJsonValue>& Value : Required)
	{
		FString Field;
		if (Value.IsValid() && Value->TryGetString(Field) && Field == TEXT("analysis_id"))
		{
			bAlreadyRequired = true;
			break;
		}
	}
	if (!bAlreadyRequired)
	{
		Required.Add(MakeShared<FJsonValueString>(TEXT("analysis_id")));
		Schema->SetArrayField(TEXT("required"), Required);
	}
}

TSharedRef<FJsonObject> FVFXForgeToolRegistry::GetFullManifest() const
{
	TArray<FString> ToolsetNames;
	Toolsets.GenerateKeyArray(ToolsetNames);
	ToolsetNames.Sort();

	TArray<TSharedPtr<FJsonValue>> ToolsetValues;
	for (const FString& ToolsetName : ToolsetNames)
	{
		const FToolMap* Tools = Toolsets.Find(ToolsetName);
		TArray<FString> ToolNames;
		if (Tools) { Tools->GenerateKeyArray(ToolNames); ToolNames.Sort(); }

		TArray<TSharedPtr<FJsonValue>> ToolValues;
		for (const FString& ToolName : ToolNames)
		{
			const FVFXForgeToolDefinition& Def = Tools->FindChecked(ToolName);
			TSharedRef<FJsonObject> ToolObj = MakeShared<FJsonObject>();
			ToolObj->SetStringField(TEXT("name"), Def.Name);
			ToolObj->SetStringField(TEXT("description"), Def.Description);
			ToolObj->SetBoolField(TEXT("requires_knowledge_gate"), Def.bRequiresKnowledgeGate);
			ToolObj->SetStringField(TEXT("side_effect"), SideEffectToString(Def.SideEffect));
			ToolObj->SetObjectField(TEXT("input_schema"), Def.InputSchema.IsValid() ? Def.InputSchema : MakeShared<FJsonObject>());
			ToolValues.Add(MakeShared<FJsonValueObject>(ToolObj));
		}

		TSharedRef<FJsonObject> ToolsetObj = MakeShared<FJsonObject>();
		ToolsetObj->SetStringField(TEXT("name"), ToolsetName);
		ToolsetObj->SetArrayField(TEXT("tools"), ToolValues);
		ToolsetValues.Add(MakeShared<FJsonValueObject>(ToolsetObj));
	}

	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), true);
	Result->SetArrayField(TEXT("toolsets"), ToolsetValues);
	return Result;
}
