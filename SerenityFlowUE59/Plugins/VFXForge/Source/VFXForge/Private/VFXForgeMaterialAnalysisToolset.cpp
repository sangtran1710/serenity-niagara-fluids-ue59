#include "VFXForgeMaterialAnalysisToolset.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpression.h"
#include "Materials/MaterialExpressionRerouteBase.h"
#include "VFXForgeMaterialInspection.h"
#include "VFXForgeMaterialPlanStore.h"
#include "VFXForgeToolRegistry.h"

namespace
{
TSharedRef<FJsonObject> ObjectSchema(
	const TMap<FString, TSharedRef<FJsonObject>>& Properties,
	const TArray<FString>& Required)
{
	TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
	Schema->SetStringField(TEXT("type"), TEXT("object"));
	Schema->SetBoolField(TEXT("additionalProperties"), false);
	TSharedRef<FJsonObject> PropertyObject = MakeShared<FJsonObject>();
	for (const auto& Pair : Properties)
	{
		PropertyObject->SetObjectField(Pair.Key, Pair.Value);
	}
	Schema->SetObjectField(TEXT("properties"), PropertyObject);
	TArray<TSharedPtr<FJsonValue>> RequiredValues;
	for (const FString& Value : Required)
	{
		RequiredValues.Add(MakeShared<FJsonValueString>(Value));
	}
	Schema->SetArrayField(TEXT("required"), RequiredValues);
	return Schema;
}

TSharedRef<FJsonObject> StringProperty(const FString& Description)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("string"));
	Property->SetStringField(TEXT("description"), Description);
	return Property;
}

TSharedRef<FJsonObject> BoolProperty(const FString& Description)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("boolean"));
	Property->SetStringField(TEXT("description"), Description);
	return Property;
}

TSharedRef<FJsonObject> IntegerProperty(const FString& Description)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("integer"));
	Property->SetStringField(TEXT("description"), Description);
	return Property;
}

TSharedRef<FJsonObject> StringArrayProperty(const FString& Description)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("array"));
	Property->SetStringField(TEXT("description"), Description);
	TSharedRef<FJsonObject> Items = MakeShared<FJsonObject>();
	Items->SetStringField(TEXT("type"), TEXT("string"));
	Property->SetObjectField(TEXT("items"), Items);
	return Property;
}
}

FVFXForgeMaterialAnalysisToolset::FVFXForgeMaterialAnalysisToolset(FVFXForgeMaterialPlanStore& InPlanStore)
	: PlanStore(InPlanStore)
{
}

void FVFXForgeMaterialAnalysisToolset::RegisterTools(FVFXForgeToolRegistry& Registry)
{
	const TMap<FString, TSharedRef<FJsonObject>> EmptyProperties;
	const TArray<FString> EmptyRequired;
	const TSharedRef<FJsonObject> EmptySchema = ObjectSchema(EmptyProperties, EmptyRequired);
	const TSharedRef<FJsonObject> PlanIdSchema = ObjectSchema(
		{ { TEXT("plan_id"), StringProperty(TEXT("Opaque material analysis plan id.")) } },
		{ TEXT("plan_id") });
	const TSharedRef<FJsonObject> ImplementationSchema = ObjectSchema(
		{
			{ TEXT("plan_id"), StringProperty(TEXT("Approved material analysis plan id.")) },
			{ TEXT("asset_path"), StringProperty(TEXT("Material asset path to validate against the approved plan.")) },
		},
		{ TEXT("plan_id"), TEXT("asset_path") });
	const TSharedRef<FJsonObject> PlanSchema = ObjectSchema(
		{
			{ TEXT("target_asset_path"), StringProperty(TEXT("Project Material asset path under /Game/.")) },
			{ TEXT("recipe"), StringProperty(TEXT("Known recipe id from list_material_recipes.")) },
			{ TEXT("visual_class"), StringProperty(TEXT("Visual classification, for example electric_radial_ring_2d.")) },
			{ TEXT("representation"), StringProperty(TEXT("camera_facing_plane, sprite, ribbon, mesh_surface, volume, or postprocess.")) },
			{ TEXT("uv_space"), StringProperty(TEXT("centered_polar, standard_uv, object_world, or screen_space.")) },
			{ TEXT("topology"), StringProperty(TEXT("Shape topology such as hollow_radial_band.")) },
			{ TEXT("motion_model"), StringProperty(TEXT("static, polar_uv_flow, uv_panner, flow_map, vertex_deformation, or particle.")) },
			{ TEXT("blend_mode"), StringProperty(TEXT("additive, translucent, masked, opaque, or postprocess.")) },
			{ TEXT("implementation_mode"), StringProperty(TEXT("Optional. native_graph (default), texture_assisted, or custom_hlsl. custom_hlsl is rejected with CUSTOM_HLSL_NOT_ALLOWED unless a human enabled the Safety opt-in in Forge MCP editor settings; no MCP tool can change that setting.")) },
			{ TEXT("world_position_offset_allowed"), BoolProperty(TEXT("Whether the approved plan permits WorldPositionOffset.")) },
			{ TEXT("requires_animation"), BoolProperty(TEXT("Whether the visual must change across time.")) },
			{ TEXT("instruction_budget"), IntegerProperty(TEXT("Legacy alias for max_staged_operations (deprecated). Maximum staged-operation budget for this plan.")) },
			{ TEXT("max_staged_operations"), IntegerProperty(TEXT("Maximum staged-operation budget for this plan (preferred alias for instruction_budget).")) },
			{ TEXT("texture_sample_budget"), IntegerProperty(TEXT("Maximum intended texture sample count.")) },
			{ TEXT("forbidden_material_inputs"), StringArrayProperty(TEXT("Material outputs forbidden by this plan.")) },
			{ TEXT("forbidden_expression_types"), StringArrayProperty(TEXT("Expression classes forbidden by this plan.")) },
			{ TEXT("evidence"), StringArrayProperty(TEXT("Observed evidence supporting the analysis.")) },
		},
		{
			TEXT("target_asset_path"),
			TEXT("recipe"),
			TEXT("visual_class"),
			TEXT("representation"),
			TEXT("uv_space"),
			TEXT("topology"),
			TEXT("motion_model"),
			TEXT("blend_mode")
		});

	FVFXForgeToolDefinition ListTool;
	ListTool.ToolsetName = TEXT("MaterialAnalysis");
	ListTool.Name = TEXT("list_material_recipes");
	ListTool.Description = TEXT("Lists curated material recipes. Analyze and choose a recipe before building.");
	ListTool.InputSchema = EmptySchema;
	ListTool.Execute.BindRaw(this, &FVFXForgeMaterialAnalysisToolset::ListMaterialRecipes);

	FVFXForgeToolDefinition CreateTool;
	CreateTool.ToolsetName = TEXT("MaterialAnalysis");
	CreateTool.Name = TEXT("create_material_plan");
	CreateTool.Description = TEXT("Creates a draft visual contract. This is read-only planning state; approve it before commit_material_edit.");
	CreateTool.InputSchema = PlanSchema;
	CreateTool.Execute.BindRaw(this, &FVFXForgeMaterialAnalysisToolset::CreateMaterialPlan);

	FVFXForgeToolDefinition GetTool;
	GetTool.ToolsetName = TEXT("MaterialAnalysis");
	GetTool.Name = TEXT("get_material_plan");
	GetTool.Description = TEXT("Reads a visual contract and its lifecycle status.");
	GetTool.InputSchema = PlanIdSchema;
	GetTool.Execute.BindRaw(this, &FVFXForgeMaterialAnalysisToolset::GetMaterialPlan);

	FVFXForgeToolDefinition ApproveTool;
	ApproveTool.ToolsetName = TEXT("MaterialAnalysis");
	ApproveTool.Name = TEXT("approve_material_plan");
	ApproveTool.Description = TEXT("Approves a draft material plan so the Material commit gate can enforce it.");
	ApproveTool.InputSchema = PlanIdSchema;
	ApproveTool.Execute.BindRaw(this, &FVFXForgeMaterialAnalysisToolset::ApproveMaterialPlan);

	FVFXForgeToolDefinition ValidateTool;
	ValidateTool.ToolsetName = TEXT("MaterialAnalysis");
	ValidateTool.Name = TEXT("validate_material_implementation");
	ValidateTool.Description = TEXT("Checks an approved plan against a Material graph without modifying it. Reports architecture violations and an expression-count cost proxy; shader instruction stats require a compiled editor session.");
	ValidateTool.InputSchema = ImplementationSchema;
	ValidateTool.Execute.BindRaw(this, &FVFXForgeMaterialAnalysisToolset::ValidateMaterialImplementation);

	const TArray<FVFXForgeToolDefinition> Definitions = { ListTool, CreateTool, GetTool, ApproveTool, ValidateTool };
	for (const FVFXForgeToolDefinition& Definition : Definitions)
	{
		FString Error;
		if (!Registry.RegisterTool(Definition, Error))
		{
			UE_LOG(LogTemp, Error, TEXT("Forge failed to register MaterialAnalysis.%s: %s"), *Definition.Name, *Error);
		}
	}
}

bool FVFXForgeMaterialAnalysisToolset::ListMaterialRecipes(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult) const
{
	(void)Input;
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	TArray<TSharedPtr<FJsonValue>> Recipes;
	for (const FString& Recipe : FVFXForgeMaterialPlanStore::GetKnownRecipes())
	{
		TSharedRef<FJsonObject> RecipeObject = MakeShared<FJsonObject>();
		RecipeObject->SetStringField(TEXT("recipe"), Recipe);
		if (Recipe == TEXT("ElectricRadialRing2D"))
		{
			RecipeObject->SetStringField(TEXT("recommended_representation"), TEXT("camera_facing_plane"));
			RecipeObject->SetStringField(TEXT("recommended_uv_space"), TEXT("centered_polar"));
			RecipeObject->SetStringField(TEXT("recommended_motion"), TEXT("polar_uv_flow"));
			RecipeObject->SetNumberField(TEXT("recommended_instruction_budget"), 120);
			RecipeObject->SetBoolField(TEXT("world_position_offset_allowed"), false);
		}
		Recipes.Add(MakeShared<FJsonValueObject>(RecipeObject));
	}
	OutResult->SetArrayField(TEXT("recipes"), Recipes);
	return true;
}

bool FVFXForgeMaterialAnalysisToolset::CreateMaterialPlan(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult) const
{
	return PlanStore.CreatePlan(Input, OutResult);
}

bool FVFXForgeMaterialAnalysisToolset::GetMaterialPlan(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult) const
{
	return PlanStore.GetPlan(Input, OutResult);
}

bool FVFXForgeMaterialAnalysisToolset::ApproveMaterialPlan(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult) const
{
	return PlanStore.ApprovePlan(Input, OutResult);
}

bool FVFXForgeMaterialAnalysisToolset::ValidateMaterialImplementation(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult) const
{
	FString PlanId;
	FString AssetPath;
	if (!Input.IsValid()
		|| !Input->TryGetStringField(TEXT("plan_id"), PlanId)
		|| PlanId.IsEmpty()
		|| !Input->TryGetStringField(TEXT("asset_path"), AssetPath)
		|| AssetPath.IsEmpty())
	{
		OutResult = MakeShared<FJsonObject>();
		OutResult->SetBoolField(TEXT("success"), false);
		OutResult->SetStringField(TEXT("error_code"), TEXT("MATERIAL_PLAN_INVALID"));
		OutResult->SetStringField(TEXT("error_message"), TEXT("plan_id and asset_path must be non-empty strings."));
		return false;
	}

	FVFXForgeMaterialPlan Plan;
	if (!PlanStore.GetPlanById(PlanId, Plan))
	{
		OutResult = MakeShared<FJsonObject>();
		OutResult->SetBoolField(TEXT("success"), false);
		OutResult->SetStringField(TEXT("error_code"), TEXT("MATERIAL_PLAN_NOT_FOUND"));
		OutResult->SetStringField(TEXT("error_message"), TEXT("plan_id is unknown or expired."));
		return false;
	}
	if (Plan.Status != TEXT("approved"))
	{
		OutResult = MakeShared<FJsonObject>();
		OutResult->SetBoolField(TEXT("success"), false);
		OutResult->SetStringField(TEXT("error_code"), TEXT("MATERIAL_PLAN_NOT_APPROVED"));
		OutResult->SetStringField(TEXT("error_message"), TEXT("The material plan must be approved before implementation validation."));
		return false;
	}
	if (Plan.TargetAssetPath != AssetPath)
	{
		OutResult = MakeShared<FJsonObject>();
		OutResult->SetBoolField(TEXT("success"), false);
		OutResult->SetStringField(TEXT("error_code"), TEXT("MATERIAL_PLAN_TARGET_MISMATCH"));
		OutResult->SetStringField(TEXT("error_message"), TEXT("The plan target does not match asset_path."));
		return false;
	}

	FString ErrorCode;
	FString ErrorMessage;
	UMaterial* Material = FVFXForgeMaterialInspection::LoadMaterial(AssetPath, ErrorCode, ErrorMessage);
	if (!Material)
	{
		OutResult = MakeShared<FJsonObject>();
		OutResult->SetBoolField(TEXT("success"), false);
		OutResult->SetStringField(TEXT("error_code"), ErrorCode);
		OutResult->SetStringField(TEXT("error_message"), ErrorMessage);
		return false;
	}

	int32 ExpressionCount = 0;
	int32 RerouteCount = 0;
	int32 TextureSampleCount = 0;
	bool bHasAnimationSource = false;
	for (UMaterialExpression* Expression : Material->GetExpressionCollection().Expressions)
	{
		if (!Expression)
		{
			continue;
		}
		// Reroutes (plain and named) compile to nothing. Counting them against the budget would
		// penalise exactly the layout work that makes a graph readable.
		if (Expression->IsA<UMaterialExpressionRerouteBase>())
		{
			++RerouteCount;
			continue;
		}
		++ExpressionCount;
		const FString ClassName = Expression->GetClass()->GetName();
		TextureSampleCount += (ClassName.Contains(TEXT("TextureSample"))
			|| ClassName == TEXT("MaterialExpressionParticleSubUV")) ? 1 : 0;
		bHasAnimationSource = bHasAnimationSource
			|| ClassName == TEXT("MaterialExpressionTime")
			|| ClassName == TEXT("MaterialExpressionPanner")
			|| ClassName == TEXT("MaterialExpressionParticleSubUV")
			|| ClassName == TEXT("MaterialExpressionParticleRelativeTime");
	}

	const bool bHasWpo = Material->GetExpressionInputForProperty(MP_WorldPositionOffset)
		&& Material->GetExpressionInputForProperty(MP_WorldPositionOffset)->Expression;
	const bool bExpressionBudgetPass = ExpressionCount <= Plan.InstructionBudget;
	const bool bTextureBudgetPass = TextureSampleCount <= Plan.TextureSampleBudget;
	const bool bAnimationPass = !Plan.bRequiresAnimation || bHasAnimationSource;
	const bool bWpoPass = Plan.bWorldPositionOffsetAllowed || !bHasWpo;

	TArray<TSharedPtr<FJsonValue>> Issues;
	auto AddIssue = [&Issues](const TCHAR* Code, const FString& Message)
	{
		TSharedRef<FJsonObject> Issue = MakeShared<FJsonObject>();
		Issue->SetStringField(TEXT("code"), Code);
		Issue->SetStringField(TEXT("message"), Message);
		Issues.Add(MakeShared<FJsonValueObject>(Issue));
	};
	if (!bExpressionBudgetPass)
	{
		AddIssue(TEXT("EXPRESSION_BUDGET_EXCEEDED"), FString::Printf(TEXT("Material has %d expressions; plan proxy budget is %d."), ExpressionCount, Plan.InstructionBudget));
	}
	if (!bTextureBudgetPass)
	{
		AddIssue(TEXT("TEXTURE_SAMPLE_BUDGET_EXCEEDED"), FString::Printf(TEXT("Material has %d texture sample expressions; plan budget is %d."), TextureSampleCount, Plan.TextureSampleBudget));
	}
	if (!bAnimationPass)
	{
		AddIssue(TEXT("ANIMATION_SOURCE_MISSING"), TEXT("Approved plan requires animation but the graph has no Time, Panner, ParticleSubUV or ParticleRelativeTime expression."));
	}
	if (!bWpoPass)
	{
		AddIssue(TEXT("FORBIDDEN_WPO"), TEXT("Approved plan forbids WorldPositionOffset but the Material uses it."));
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetBoolField(TEXT("valid"), Issues.IsEmpty());
	OutResult->SetStringField(TEXT("plan_id"), PlanId);
	OutResult->SetStringField(TEXT("asset_path"), AssetPath);
	OutResult->SetNumberField(TEXT("expression_count"), ExpressionCount);
	OutResult->SetNumberField(TEXT("reroute_expression_count_excluded"), RerouteCount);
	OutResult->SetNumberField(TEXT("texture_sample_expression_count"), TextureSampleCount);
	OutResult->SetBoolField(TEXT("has_animation_source"), bHasAnimationSource);
	OutResult->SetBoolField(TEXT("has_world_position_offset"), bHasWpo);
	OutResult->SetStringField(TEXT("performance_measurement"), TEXT("expression_count_proxy_only"));
	OutResult->SetStringField(TEXT("performance_note"), TEXT("Shader instruction count must be read from a compiled editor material stats session; this validator intentionally does not pretend expression count equals shader instructions."));
	OutResult->SetArrayField(TEXT("issues"), Issues);
	return true;
}
