#include "VFXForgeMaterialPlanStore.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/Guid.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpression.h"
#include "VFXForgeMaterialEditSessionStore.h"
#include "VFXForgeMaterialInspection.h"
#include "VFXForgeMaterialOperationModel.h"
#include "VFXForgeMcpSettings.h"

namespace
{
TSharedRef<FJsonObject> PlanError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), false);
	Result->SetStringField(TEXT("error_code"), Code);
	Result->SetStringField(TEXT("error_message"), Message);
	return Result;
}

bool ReadRequiredString(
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

bool ReadOptionalString(
	const TSharedPtr<FJsonObject>& Input,
	const TCHAR* FieldName,
	FString& OutValue,
	FString& OutErrorMessage)
{
	if (!Input->HasField(FieldName))
	{
		return true;
	}

	FString Value;
	if (!Input->TryGetStringField(FieldName, Value) || Value.IsEmpty())
	{
		OutErrorMessage = FString::Printf(TEXT("%s must be a non-empty string when provided."), FieldName);
		return false;
	}
	OutValue = Value;
	return true;
}

bool ReadOptionalBool(
	const TSharedPtr<FJsonObject>& Input,
	const TCHAR* FieldName,
	bool& OutValue,
	FString& OutErrorMessage)
{
	if (Input->HasField(FieldName) && !Input->TryGetBoolField(FieldName, OutValue))
	{
		OutErrorMessage = FString::Printf(TEXT("%s must be a boolean."), FieldName);
		return false;
	}
	return true;
}

bool ReadOptionalInt(
	const TSharedPtr<FJsonObject>& Input,
	const TCHAR* FieldName,
	int32& OutValue,
	const int32 MinValue,
	const int32 MaxValue,
	FString& OutErrorMessage)
{
	if (!Input->HasField(FieldName))
	{
		return true;
	}

	double Number = 0.0;
	if (!Input->TryGetNumberField(FieldName, Number)
		|| !FMath::IsFinite(Number)
		|| FMath::FloorToDouble(Number) != Number
		|| Number < MinValue
		|| Number > MaxValue)
	{
		OutErrorMessage = FString::Printf(
			TEXT("%s must be an integer in [%d, %d]."),
			FieldName,
			MinValue,
			MaxValue);
		return false;
	}
	OutValue = FMath::RoundToInt(Number);
	return true;
}

bool ReadStrictBudgetInt(
	const TSharedPtr<FJsonObject>& Input,
	const TCHAR* FieldName,
	int32& OutValue,
	const int32 MinValue,
	const int32 MaxValue,
	FString& OutErrorMessage)
{
	if (!Input->HasField(FieldName))
	{
		return true;
	}

	const TSharedPtr<FJsonValue> FieldVal = Input->TryGetField(FieldName);
	if (!FieldVal.IsValid() || FieldVal->Type != EJson::Number)
	{
		OutErrorMessage = FString::Printf(
			TEXT("%s must be an integer in [%d, %d]."),
			FieldName,
			MinValue,
			MaxValue);
		return false;
	}

	const double Number = FieldVal->AsNumber();
	if (!FMath::IsFinite(Number)
		|| FMath::FloorToDouble(Number) != Number
		|| Number < MinValue
		|| Number > MaxValue)
	{
		OutErrorMessage = FString::Printf(
			TEXT("%s must be an integer in [%d, %d]."),
			FieldName,
			MinValue,
			MaxValue);
		return false;
	}
	OutValue = FMath::RoundToInt(Number);
	return true;
}

TArray<TSharedPtr<FJsonValue>> StringArrayToJson(const TArray<FString>& Values)
{
	TArray<TSharedPtr<FJsonValue>> JsonValues;
	JsonValues.Reserve(Values.Num());
	for (const FString& Value : Values)
	{
		JsonValues.Add(MakeShared<FJsonValueString>(Value));
	}
	return JsonValues;
}
}

const TArray<FString>& FVFXForgeMaterialPlanStore::GetKnownRecipes()
{
	static const TArray<FString> Recipes = {
		TEXT("ElectricRadialRing2D"),
		TEXT("ElectricArc2D"),
		TEXT("FlowEnergySurface"),
		TEXT("GenericMaterial")
	};
	return Recipes;
}

const TArray<FString>& FVFXForgeMaterialPlanStore::GetKnownImplementationModes()
{
	static const TArray<FString> Modes = {
		TEXT("native_graph"),
		TEXT("texture_assisted"),
		TEXT("custom_hlsl")
	};
	return Modes;
}

bool FVFXForgeMaterialPlanStore::ReadStringArray(
	const TSharedPtr<FJsonObject>& Input,
	const TCHAR* FieldName,
	TArray<FString>& OutValues,
	FString& OutErrorMessage)
{
	OutValues.Reset();
	if (!Input->HasField(FieldName))
	{
		return true;
	}

	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (!Input->TryGetArrayField(FieldName, Values) || !Values)
	{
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
	return true;
}

bool FVFXForgeMaterialPlanStore::ParsePlan(
	const TSharedPtr<FJsonObject>& Input,
	FVFXForgeMaterialPlan& OutPlan,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	OutPlan = FVFXForgeMaterialPlan();
	OutErrorCode = TEXT("MATERIAL_PLAN_INVALID");

	if (!ReadRequiredString(Input, TEXT("target_asset_path"), OutPlan.TargetAssetPath, OutErrorMessage)
		|| !ReadRequiredString(Input, TEXT("recipe"), OutPlan.Recipe, OutErrorMessage)
		|| !ReadRequiredString(Input, TEXT("visual_class"), OutPlan.VisualClass, OutErrorMessage)
		|| !ReadRequiredString(Input, TEXT("representation"), OutPlan.Representation, OutErrorMessage)
		|| !ReadRequiredString(Input, TEXT("uv_space"), OutPlan.UVSpace, OutErrorMessage)
		|| !ReadRequiredString(Input, TEXT("topology"), OutPlan.Topology, OutErrorMessage)
		|| !ReadRequiredString(Input, TEXT("motion_model"), OutPlan.MotionModel, OutErrorMessage)
		|| !ReadRequiredString(Input, TEXT("blend_mode"), OutPlan.BlendMode, OutErrorMessage))
	{
		return false;
	}

	// implementation_mode is optional and defaults to native_graph for backward compatibility.
	if (!ReadOptionalString(Input, TEXT("implementation_mode"), OutPlan.ImplementationMode, OutErrorMessage))
	{
		return false;
	}
	if (!GetKnownImplementationModes().Contains(OutPlan.ImplementationMode))
	{
		OutErrorMessage = TEXT("implementation_mode must be native_graph, texture_assisted, or custom_hlsl.");
		return false;
	}
	if (OutPlan.ImplementationMode == TEXT("custom_hlsl")
		&& !UVFXForgeMcpSettings::IsCustomHlslFromMcpAllowed())
	{
		OutErrorCode = TEXT("CUSTOM_HLSL_NOT_ALLOWED");
		OutErrorMessage = FString::Printf(
			TEXT("implementation_mode=custom_hlsl is disabled for MCP automation. A human must enable it manually at: %s. No MCP tool can change this setting."),
			UVFXForgeMcpSettings::GetCustomHlslOptInLocation());
		return false;
	}

	if (!OutPlan.TargetAssetPath.StartsWith(TEXT("/Game/")))
	{
		OutErrorMessage = TEXT("target_asset_path must point to a /Game/ project asset.");
		return false;
	}
	if (!GetKnownRecipes().Contains(OutPlan.Recipe))
	{
		OutErrorMessage = FString::Printf(TEXT("Unknown recipe: %s."), *OutPlan.Recipe);
		return false;
	}

	static const TArray<FString> Representations = {
		TEXT("camera_facing_plane"),
		TEXT("sprite"),
		TEXT("ribbon"),
		TEXT("mesh_surface"),
		TEXT("volume"),
		TEXT("postprocess")
	};
	if (!Representations.Contains(OutPlan.Representation))
	{
		OutErrorMessage = TEXT("representation is not a supported visual representation.");
		return false;
	}

	const bool bRequiresAnimationProvided = Input->HasField(TEXT("requires_animation"));
	if (!ReadOptionalBool(Input, TEXT("world_position_offset_allowed"), OutPlan.bWorldPositionOffsetAllowed, OutErrorMessage)
		|| !ReadOptionalBool(Input, TEXT("requires_animation"), OutPlan.bRequiresAnimation, OutErrorMessage))
	{
		return false;
	}

	const bool bHasInstructionBudget = Input->HasField(TEXT("instruction_budget"));
	const bool bHasMaxStagedOperations = Input->HasField(TEXT("max_staged_operations"));

	int32 LegacyBudget = 120;
	int32 NewBudget = 120;
	if (bHasInstructionBudget && !ReadStrictBudgetInt(Input, TEXT("instruction_budget"), LegacyBudget, 1, 2000, OutErrorMessage))
	{
		return false;
	}
	if (bHasMaxStagedOperations && !ReadStrictBudgetInt(Input, TEXT("max_staged_operations"), NewBudget, 1, 2000, OutErrorMessage))
	{
		return false;
	}

	if (bHasInstructionBudget && bHasMaxStagedOperations)
	{
		if (LegacyBudget != NewBudget)
		{
			OutErrorCode = TEXT("BUDGET_FIELD_CONFLICT");
			OutErrorMessage = FString::Printf(
				TEXT("Conflicting budget values: instruction_budget=%d but max_staged_operations=%d. Provide either or use equal values."),
				LegacyBudget,
				NewBudget);
			return false;
		}
		OutPlan.InstructionBudget = LegacyBudget;
	}
	else if (bHasMaxStagedOperations)
	{
		OutPlan.InstructionBudget = NewBudget;
	}
	else if (bHasInstructionBudget)
	{
		OutPlan.InstructionBudget = LegacyBudget;
	}
	else
	{
		OutPlan.InstructionBudget = 120;
	}

	if (!ReadOptionalInt(Input, TEXT("texture_sample_budget"), OutPlan.TextureSampleBudget, 0, 32, OutErrorMessage)
		|| !ReadStringArray(Input, TEXT("forbidden_material_inputs"), OutPlan.ForbiddenMaterialInputs, OutErrorMessage)
		|| !ReadStringArray(Input, TEXT("forbidden_expression_types"), OutPlan.ForbiddenExpressionTypes, OutErrorMessage)
		|| !ReadStringArray(Input, TEXT("evidence"), OutPlan.Evidence, OutErrorMessage))
	{
		return false;
	}

	if (OutPlan.Representation == TEXT("camera_facing_plane") && OutPlan.bWorldPositionOffsetAllowed)
	{
		OutErrorMessage = TEXT("camera_facing_plane plans cannot allow WorldPositionOffset in Phase 1.");
		return false;
	}
	if (OutPlan.Recipe == TEXT("ElectricRadialRing2D"))
	{
		if (OutPlan.Representation != TEXT("camera_facing_plane") && OutPlan.Representation != TEXT("sprite"))
		{
			OutErrorMessage = TEXT("ElectricRadialRing2D requires a camera_facing_plane or sprite representation.");
			return false;
		}
		if (OutPlan.UVSpace != TEXT("centered_polar"))
		{
			OutErrorMessage = TEXT("ElectricRadialRing2D requires centered_polar UV space.");
			return false;
		}
		if (OutPlan.MotionModel != TEXT("polar_uv_flow") && OutPlan.MotionModel != TEXT("uv_panner"))
		{
			OutErrorMessage = TEXT("ElectricRadialRing2D requires polar_uv_flow or uv_panner motion.");
			return false;
		}
		OutPlan.bWorldPositionOffsetAllowed = false;
		OutPlan.ForbiddenMaterialInputs.AddUnique(TEXT("WorldPositionOffset"));
		OutPlan.ForbiddenExpressionTypes.AddUnique(TEXT("Noise"));
		if (OutPlan.InstructionBudget > 120)
		{
			OutPlan.InstructionBudget = 120;
		}
	}
	if (!bRequiresAnimationProvided)
	{
		OutPlan.bRequiresAnimation = OutPlan.MotionModel != TEXT("static");
	}
	OutPlan.Status = TEXT("draft");
	return true;
}

TSharedRef<FJsonObject> FVFXForgeMaterialPlanStore::ToJson(const FVFXForgeMaterialPlan& Plan)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), true);
	Result->SetStringField(TEXT("plan_id"), Plan.Id);
	Result->SetStringField(TEXT("status"), Plan.Status);
	Result->SetStringField(TEXT("target_asset_path"), Plan.TargetAssetPath);
	Result->SetStringField(TEXT("recipe"), Plan.Recipe);
	Result->SetStringField(TEXT("visual_class"), Plan.VisualClass);
	Result->SetStringField(TEXT("representation"), Plan.Representation);
	Result->SetStringField(TEXT("uv_space"), Plan.UVSpace);
	Result->SetStringField(TEXT("topology"), Plan.Topology);
	Result->SetStringField(TEXT("motion_model"), Plan.MotionModel);
	Result->SetStringField(TEXT("blend_mode"), Plan.BlendMode);
	Result->SetStringField(TEXT("implementation_mode"), Plan.ImplementationMode);
	Result->SetBoolField(TEXT("world_position_offset_allowed"), Plan.bWorldPositionOffsetAllowed);
	Result->SetBoolField(TEXT("requires_animation"), Plan.bRequiresAnimation);
	Result->SetNumberField(TEXT("instruction_budget"), Plan.InstructionBudget);
	Result->SetNumberField(TEXT("max_staged_operations"), Plan.InstructionBudget);
	Result->SetNumberField(TEXT("texture_sample_budget"), Plan.TextureSampleBudget);
	Result->SetArrayField(TEXT("forbidden_material_inputs"), StringArrayToJson(Plan.ForbiddenMaterialInputs));
	Result->SetArrayField(TEXT("forbidden_expression_types"), StringArrayToJson(Plan.ForbiddenExpressionTypes));
	Result->SetArrayField(TEXT("evidence"), StringArrayToJson(Plan.Evidence));
	return Result;
}

bool FVFXForgeMaterialPlanStore::CreatePlan(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	FVFXForgeMaterialPlan Plan;
	FString ErrorCode;
	FString ErrorMessage;
	if (!ParsePlan(Input, Plan, ErrorCode, ErrorMessage))
	{
		OutResult = PlanError(ErrorCode, ErrorMessage);
		return false;
	}

	Plan.Id = FString::Printf(TEXT("material-plan:%s"), *FGuid::NewGuid().ToString());
	Plans.Add(Plan.Id, Plan);
	OutResult = ToJson(Plan);
	return true;
}

bool FVFXForgeMaterialPlanStore::GetPlan(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult) const
{
	FString PlanId;
	FString ErrorMessage;
	if (!ReadRequiredString(Input, TEXT("plan_id"), PlanId, ErrorMessage))
	{
		OutResult = PlanError(TEXT("MATERIAL_PLAN_INVALID"), TEXT("plan_id must be a non-empty string."));
		return false;
	}
	const FVFXForgeMaterialPlan* Plan = Plans.Find(PlanId);
	if (!Plan)
	{
		OutResult = PlanError(TEXT("MATERIAL_PLAN_NOT_FOUND"), TEXT("plan_id is unknown or expired."));
		return false;
	}
	OutResult = ToJson(*Plan);
	return true;
}

bool FVFXForgeMaterialPlanStore::ApprovePlan(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	FString PlanId;
	if (!Input.IsValid() || !Input->TryGetStringField(TEXT("plan_id"), PlanId) || PlanId.IsEmpty())
	{
		OutResult = PlanError(TEXT("MATERIAL_PLAN_INVALID"), TEXT("plan_id must be a non-empty string."));
		return false;
	}
	FVFXForgeMaterialPlan* Plan = Plans.Find(PlanId);
	if (!Plan)
	{
		OutResult = PlanError(TEXT("MATERIAL_PLAN_NOT_FOUND"), TEXT("plan_id is unknown or expired."));
		return false;
	}
	if (Plan->Status != TEXT("draft"))
	{
		OutResult = PlanError(TEXT("MATERIAL_PLAN_NOT_DRAFT"), TEXT("Only draft plans can be approved."));
		return false;
	}
	Plan->Status = TEXT("approved");
	OutResult = ToJson(*Plan);
	return true;
}

bool FVFXForgeMaterialPlanStore::GetPlanById(
	const FString& PlanId,
	FVFXForgeMaterialPlan& OutPlan) const
{
	const FVFXForgeMaterialPlan* Plan = Plans.Find(PlanId);
	if (!Plan)
	{
		return false;
	}
	OutPlan = *Plan;
	return true;
}

bool FVFXForgeMaterialPlanStore::IsApprovedPlan(const FString& PlanId) const
{
	const FVFXForgeMaterialPlan* Plan = Plans.Find(PlanId);
	return Plan && Plan->Status == TEXT("approved");
}

bool FVFXForgeMaterialPlanStore::ValidateCommit(
	const FString& PlanId,
	const FVFXForgeMaterialEditSession& Session,
	TSharedPtr<FJsonObject>& OutResult) const
{
	const FVFXForgeMaterialPlan* Plan = Plans.Find(PlanId);
	if (!Plan)
	{
		OutResult = PlanError(TEXT("MATERIAL_PLAN_NOT_FOUND"), TEXT("material_plan_id is unknown or expired."));
		return false;
	}
	if (Plan->Status != TEXT("approved"))
	{
		OutResult = PlanError(TEXT("MATERIAL_PLAN_NOT_APPROVED"), TEXT("The material plan must be approved before commit."));
		return false;
	}
	// "/Game/X/M" and "/Game/X/M.M" name the same asset; compare package names.
	auto PackageOf = [](const FString& Path)
	{
		int32 Dot = INDEX_NONE;
		return Path.FindLastChar(TEXT('.'), Dot) ? Path.Left(Dot) : Path;
	};
	if (PackageOf(Plan->TargetAssetPath) != PackageOf(Session.TargetAssetPath))
	{
		OutResult = PlanError(TEXT("MATERIAL_PLAN_TARGET_MISMATCH"), TEXT("The approved plan target does not match the edit session target."));
		return false;
	}

	TArray<TSharedPtr<FJsonValue>> Issues;
	bool bHasAnimationSource = false;
	for (int32 Index = 0; Index < Session.StagedOperations.Num(); ++Index)
	{
		const FVFXForgeMaterialStagedOperation& Operation = Session.StagedOperations[Index];
		if (Operation.Type == EVFXForgeMaterialStagedOperationType::AddExpression)
		{
			bHasAnimationSource = bHasAnimationSource
				|| Operation.ExpressionType == TEXT("Time")
				|| Operation.ExpressionType == TEXT("Panner")
				|| Operation.ExpressionType == TEXT("ParticleSubUV")
				|| Operation.ExpressionType == TEXT("ParticleRelativeTime");
			if (Plan->ForbiddenExpressionTypes.Contains(Operation.ExpressionType))
			{
				TSharedRef<FJsonObject> Issue = MakeShared<FJsonObject>();
				Issue->SetNumberField(TEXT("operation_index"), Index);
				Issue->SetStringField(TEXT("code"), TEXT("FORBIDDEN_EXPRESSION_TYPE"));
				Issue->SetStringField(TEXT("message"), FString::Printf(TEXT("Expression type %s is forbidden by the approved plan."), *Operation.ExpressionType));
				Issues.Add(MakeShared<FJsonValueObject>(Issue));
			}
		}
		const bool bWorldPositionOffsetForbidden =
			Operation.MaterialInput == TEXT("WorldPositionOffset")
			&& !Plan->bWorldPositionOffsetAllowed;
		if (Operation.Type == EVFXForgeMaterialStagedOperationType::ConnectMaterialOutput
			&& (bWorldPositionOffsetForbidden || Plan->ForbiddenMaterialInputs.Contains(Operation.MaterialInput)))
		{
			TSharedRef<FJsonObject> Issue = MakeShared<FJsonObject>();
			Issue->SetNumberField(TEXT("operation_index"), Index);
			Issue->SetStringField(TEXT("code"), TEXT("FORBIDDEN_MATERIAL_OUTPUT"));
			Issue->SetStringField(TEXT("message"), FString::Printf(TEXT("Material output %s is forbidden by the approved plan."), *Operation.MaterialInput));
			Issues.Add(MakeShared<FJsonValueObject>(Issue));
		}
		// A blend mode change is a visual decision the plan records; it must match what was approved.
		FString StagedBlendMode;
		if (Operation.Type == EVFXForgeMaterialStagedOperationType::SetMaterialProperties
			&& Operation.Properties.IsValid() && Operation.Properties->TryGetStringField(TEXT("blend_mode"), StagedBlendMode))
		{
			auto Normalize = [](FString Value)
			{
				Value.ReplaceInline(TEXT("_"), TEXT(""));
				Value.ReplaceInline(TEXT(" "), TEXT(""));
				return Value.ToLower();
			};
			if (Normalize(StagedBlendMode) != Normalize(Plan->BlendMode))
			{
				TSharedRef<FJsonObject> Issue = MakeShared<FJsonObject>();
				Issue->SetNumberField(TEXT("operation_index"), Index);
				Issue->SetStringField(TEXT("code"), TEXT("BLEND_MODE_NOT_IN_PLAN"));
				Issue->SetStringField(TEXT("message"), FString::Printf(TEXT("The session sets blend_mode %s but the approved plan's blend_mode is %s; create and approve a plan for the new blend mode."), *StagedBlendMode, *Plan->BlendMode));
				Issues.Add(MakeShared<FJsonValueObject>(Issue));
			}
		}
	}

	// An animation source already committed to the graph (e.g. by an earlier layer) satisfies the plan too.
	if (Plan->bRequiresAnimation && !bHasAnimationSource)
	{
		FString ErrorCode, ErrorMessage;
		if (UMaterial* Existing = FVFXForgeMaterialInspection::LoadMaterial(Session.TargetAssetPath, ErrorCode, ErrorMessage))
		{
			for (UMaterialExpression* Expression : Existing->GetExpressionCollection().Expressions)
			{
				const FString ClassName = Expression ? Expression->GetClass()->GetName() : FString();
				bHasAnimationSource = bHasAnimationSource
					|| ClassName == TEXT("MaterialExpressionTime") || ClassName == TEXT("MaterialExpressionPanner")
					|| ClassName == TEXT("MaterialExpressionParticleSubUV") || ClassName == TEXT("MaterialExpressionParticleRelativeTime");
			}
		}
	}
	if (Plan->bRequiresAnimation && !bHasAnimationSource)
	{
		TSharedRef<FJsonObject> Issue = MakeShared<FJsonObject>();
		Issue->SetNumberField(TEXT("operation_index"), -1);
		Issue->SetStringField(TEXT("code"), TEXT("ANIMATION_SOURCE_REQUIRED"));
		Issue->SetStringField(TEXT("message"), TEXT("The approved plan requires animation but the staged graph adds no Time, Panner, ParticleSubUV or ParticleRelativeTime expression."));
		Issues.Add(MakeShared<FJsonValueObject>(Issue));
	}
	// Moves and comments only change layout; they do not count against the graph budget.
	const int32 GraphOperationCount = Session.StagedOperations.FilterByPredicate([](const FVFXForgeMaterialStagedOperation& Op)
	{
		return Op.Type != EVFXForgeMaterialStagedOperationType::MoveExpression && Op.Type != EVFXForgeMaterialStagedOperationType::AddComment;
	}).Num();
	if (GraphOperationCount > Plan->InstructionBudget)
	{
		TSharedRef<FJsonObject> Issue = MakeShared<FJsonObject>();
		Issue->SetNumberField(TEXT("operation_index"), -1);
		Issue->SetStringField(TEXT("code"), TEXT("STAGED_OPERATION_BUDGET_EXCEEDED"));
		Issue->SetStringField(TEXT("message"), TEXT("The staged operation count exceeds the plan instruction budget."));
		Issues.Add(MakeShared<FJsonValueObject>(Issue));
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), Issues.IsEmpty());
	OutResult->SetBoolField(TEXT("valid"), Issues.IsEmpty());
	OutResult->SetStringField(TEXT("error_code"), Issues.IsEmpty() ? TEXT("") : TEXT("MATERIAL_PLAN_REJECTED"));
	OutResult->SetStringField(TEXT("material_plan_id"), PlanId);
	OutResult->SetArrayField(TEXT("issues"), Issues);
	if (!Issues.IsEmpty())
	{
		OutResult->SetStringField(TEXT("error_message"), TEXT("The staged material edit violates the approved visual plan."));
	}
	return Issues.IsEmpty();
}

void FVFXForgeMaterialPlanStore::Reset()
{
	Plans.Reset();
}
