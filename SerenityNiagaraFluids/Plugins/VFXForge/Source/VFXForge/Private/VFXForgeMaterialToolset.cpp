#include "VFXForgeMaterialToolset.h"
#include "VFXForgeDisplayText.h"
#include "VFXForgeTextureArtifactReview.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "FileHelpers.h"
#include "Editor.h"
#include "IMaterialEditor.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionCustomOutput.h"
#include "Materials/MaterialExpressionFunctionInput.h"
#include "Materials/MaterialExpressionFunctionOutput.h"
#include "Materials/MaterialFunction.h"
#include "Materials/MaterialExpressionMaterialFunctionCall.h"
#include "Materials/MaterialFunctionInterface.h"
#include "Misc/PackageName.h"
#include "Math/UnrealMathUtility.h"
#include "VFXForgeMaterialEditCommitter.h"
#include "VFXForgeMaterialExtractionCommit.h"
#include "VFXForgeMaterialEditValidator.h"
#include "VFXForgeMaterialEditSessionStore.h"
#include "VFXForgeMaterialInspection.h"
#include "VFXForgeMaterialLayout.h"
#include "VFXForgeMaterialGraphCleanup.h"
#include "VFXForgeMaterialMentorOperations.h"
#include "VFXForgeMaterialOperationModel.h"
#include "VFXForgeMaterialPlanStore.h"
#include "VFXForgeToolRegistry.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonSerializer.h"
#include "Policies/CondensedJsonPrintPolicy.h"

namespace
{
constexpr TCHAR MaterialToolsetName[] = TEXT("Material");

TSharedRef<FJsonObject> MakeMaterialToolError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), false);
	Result->SetStringField(TEXT("error_code"), Code);
	Result->SetStringField(TEXT("error_message"), Message);
	return Result;
}

TSharedRef<FJsonObject> MakeBatchToolError(
	const FString& Code,
	const FString& Message,
	const FString& ArrayName = FString(),
	const int32 ItemIndex = INDEX_NONE,
	const FString& Ref = FString(),
	const FString& Pin = FString())
{
	TSharedRef<FJsonObject> Result = MakeMaterialToolError(Code, Message);
	if (!ArrayName.IsEmpty())
	{
		Result->SetStringField(TEXT("array"), ArrayName);
	}
	if (ItemIndex != INDEX_NONE)
	{
		Result->SetNumberField(TEXT("item_index"), ItemIndex);
	}
	if (!Ref.IsEmpty())
	{
		Result->SetStringField(TEXT("ref"), Ref);
	}
	if (!Pin.IsEmpty())
	{
		Result->SetStringField(TEXT("pin"), Pin);
	}
	return Result;
}

TSharedRef<FJsonObject> MakeSchema(
	const TArray<FString>& RequiredFields,
	const TMap<FString, TSharedPtr<FJsonObject>>& Properties)
{
	TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
	Schema->SetStringField(TEXT("type"), TEXT("object"));
	Schema->SetBoolField(TEXT("additionalProperties"), false);

	TSharedRef<FJsonObject> PropertyObject = MakeShared<FJsonObject>();
	for (const TPair<FString, TSharedPtr<FJsonObject>>& Property : Properties)
	{
		PropertyObject->SetObjectField(Property.Key, Property.Value);
	}
	Schema->SetObjectField(TEXT("properties"), PropertyObject);

	TArray<TSharedPtr<FJsonValue>> Required;
	for (const FString& RequiredField : RequiredFields)
	{
		Required.Add(MakeShared<FJsonValueString>(RequiredField));
	}
	Schema->SetArrayField(TEXT("required"), Required);
	return Schema;
}

TSharedRef<FJsonObject> MakeStringProperty(const FString& Description)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("string"));
	Property->SetStringField(TEXT("description"), Description);
	return Property;
}

TSharedRef<FJsonObject> MakeEnumStringProperty(const FString& Description, const TArray<FString>& Values)
{
	TSharedRef<FJsonObject> Property = MakeStringProperty(Description);
	TArray<TSharedPtr<FJsonValue>> EnumValues;
	EnumValues.Reserve(Values.Num());
	for (const FString& Value : Values)
	{
		EnumValues.Add(MakeShared<FJsonValueString>(Value));
	}
	Property->SetArrayField(TEXT("enum"), EnumValues);
	return Property;
}

TSharedRef<FJsonObject> MakeMaxNodesProperty()
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("integer"));
	Property->SetNumberField(TEXT("minimum"), 1);
	Property->SetNumberField(TEXT("maximum"), FVFXForgeMaterialInspection::HardMaxNodes);
	Property->SetNumberField(TEXT("default"), FVFXForgeMaterialInspection::DefaultMaxNodes);
	Property->SetStringField(TEXT("description"), TEXT("Maximum expressions returned. Values above the hard limit are clamped."));
	return Property;
}

TSharedRef<FJsonObject> MakeIntegerProperty(const FString& Description, const int32 Minimum)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("integer"));
	Property->SetNumberField(TEXT("minimum"), Minimum);
	Property->SetStringField(TEXT("description"), Description);
	return Property;
}

TSharedRef<FJsonObject> MakeStringArrayProperty(const FString& Description, const int32 MaxItems)
{
	TSharedRef<FJsonObject> Items = MakeShared<FJsonObject>();
	Items->SetStringField(TEXT("type"), TEXT("string"));
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("array"));
	Property->SetObjectField(TEXT("items"), Items);
	Property->SetNumberField(TEXT("maxItems"), MaxItems);
	Property->SetStringField(TEXT("description"), Description);
	return Property;
}

TSharedRef<FJsonObject> MakeBoundedPositiveIntegerProperty(
	const FString& Description,
	const int32 DefaultValue,
	const int32 Maximum)
{
	TSharedRef<FJsonObject> Property = MakeIntegerProperty(Description, 1);
	Property->SetNumberField(TEXT("maximum"), Maximum);
	Property->SetNumberField(TEXT("default"), DefaultValue);
	return Property;
}

TSharedRef<FJsonObject> MakeObjectProperty(const FString& Description)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("object"));
	Property->SetStringField(TEXT("description"), Description);
	return Property;
}

TSharedRef<FJsonObject> MakeBooleanProperty(const FString& Description)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("boolean"));
	Property->SetStringField(TEXT("description"), Description);
	return Property;
}

TSharedRef<FJsonObject> MakeUnitNumberProperty(const FString& Description)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("number"));
	Property->SetNumberField(TEXT("minimum"), 0);
	Property->SetNumberField(TEXT("maximum"), 1);
	Property->SetStringField(TEXT("description"), Description);
	return Property;
}

bool EnsureGameThread(TSharedPtr<FJsonObject>& OutResult)
{
	if (IsInGameThread())
	{
		return true;
	}
	OutResult = MakeMaterialToolError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Material tools must execute on the Unreal game thread."));
	return false;
}

bool ReadRequiredString(
	const TSharedPtr<FJsonObject>& Input,
	const FString& FieldName,
	FString& OutValue,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!Input.IsValid() || !Input->TryGetStringField(FieldName, OutValue) || OutValue.IsEmpty())
	{
		OutResult = MakeMaterialToolError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(TEXT("%s must be a non-empty string."), *FieldName));
		return false;
	}
	return true;
}

bool ReadRequiredInt32(
	const TSharedPtr<FJsonObject>& Input,
	const FString& FieldName,
	int32& OutValue,
	TSharedPtr<FJsonObject>& OutResult,
	const bool bNonNegative = false)
{
	double Value = 0.0;
	if (!Input.IsValid() || !Input->TryGetNumberField(FieldName, Value)
		|| !FMath::IsFinite(Value)
		|| FMath::FloorToDouble(Value) != Value
		|| Value < static_cast<double>(TNumericLimits<int32>::Lowest())
		|| Value > static_cast<double>(TNumericLimits<int32>::Max())
		|| (bNonNegative && Value < 0.0))
	{
		OutResult = MakeMaterialToolError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(TEXT("%s must be %sa valid int32."), *FieldName, bNonNegative ? TEXT("a non-negative ") : TEXT("")));
		return false;
	}
	OutValue = static_cast<int32>(Value);
	return true;
}

bool ReadStrictBatchString(
	const TSharedPtr<FJsonObject>& Object,
	const FString& FieldName,
	FString& OutValue)
{
	if (!Object.IsValid())
	{
		return false;
	}
	const TSharedPtr<FJsonValue> FieldVal = Object->TryGetField(FieldName);
	if (!FieldVal.IsValid() || FieldVal->Type != EJson::String)
	{
		return false;
	}
	OutValue = FieldVal->AsString();
	return !OutValue.IsEmpty();
}

bool ReadStrictBatchInt32(
	const TSharedPtr<FJsonObject>& Object,
	const FString& FieldName,
	int32& OutValue,
	const bool bNonNegative = false)
{
	if (!Object.IsValid())
	{
		return false;
	}
	const TSharedPtr<FJsonValue> FieldVal = Object->TryGetField(FieldName);
	if (!FieldVal.IsValid() || FieldVal->Type != EJson::Number)
	{
		return false;
	}
	const double DoubleVal = FieldVal->AsNumber();
	if (!FMath::IsFinite(DoubleVal)
		|| FMath::FloorToDouble(DoubleVal) != DoubleVal
		|| DoubleVal < static_cast<double>(TNumericLimits<int32>::Lowest())
		|| DoubleVal > static_cast<double>(TNumericLimits<int32>::Max())
		|| (bNonNegative && DoubleVal < 0.0))
	{
		return false;
	}
	OutValue = static_cast<int32>(DoubleVal);
	return true;
}

bool ReadStrictBatchObject(
	const TSharedPtr<FJsonObject>& Object,
	const FString& FieldName,
	TSharedPtr<FJsonObject>& OutValue)
{
	if (!Object.IsValid())
	{
		return false;
	}
	const TSharedPtr<FJsonValue> FieldVal = Object->TryGetField(FieldName);
	if (!FieldVal.IsValid() || FieldVal->Type != EJson::Object)
	{
		return false;
	}
	OutValue = FieldVal->AsObject();
	return OutValue.IsValid();
}

bool ReadOptionalBoundedPositiveInt32(
	const TSharedPtr<FJsonObject>& Input,
	const FString& FieldName,
	const int32 DefaultValue,
	const int32 HardMaximum,
	int32& OutValue,
	TSharedPtr<FJsonObject>& OutResult)
{
	OutValue = DefaultValue;
	if (!Input.IsValid() || !Input->HasField(FieldName))
	{
		return true;
	}

	double Value = 0.0;
	if (!Input->TryGetNumberField(FieldName, Value)
		|| !FMath::IsFinite(Value)
		|| Value < 1.0
		|| FMath::FloorToDouble(Value) != Value)
	{
		OutResult = MakeMaterialToolError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(TEXT("%s must be a positive integer."), *FieldName));
		return false;
	}
	OutValue = Value >= static_cast<double>(HardMaximum) ? HardMaximum : FMath::FloorToInt(Value);
	return true;
}

bool ReadRequiredObject(
	const TSharedPtr<FJsonObject>& Input,
	const FString& FieldName,
	TSharedPtr<FJsonObject>& OutValue,
	TSharedPtr<FJsonObject>& OutResult)
{
	const TSharedPtr<FJsonObject>* ObjectValue = nullptr;
	if (!Input.IsValid() || !Input->TryGetObjectField(FieldName, ObjectValue) || !ObjectValue || !ObjectValue->IsValid())
	{
		OutResult = MakeMaterialToolError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s must be an object."), *FieldName));
		return false;
	}
	OutValue = *ObjectValue;
	return true;
}

bool GetExistingSession(
	FVFXForgeMaterialEditSessionStore& Store,
	const TSharedPtr<FJsonObject>& Input,
	FVFXForgeMaterialEditSession& OutSession,
	TSharedPtr<FJsonObject>& OutResult)
{
	FString SessionId;
	if (!ReadRequiredString(Input, TEXT("edit_session_id"), SessionId, OutResult))
	{
		return false;
	}
	if (!Store.Get(SessionId, OutSession))
	{
		OutResult = MakeMaterialToolError(TEXT("EDIT_SESSION_NOT_FOUND"), TEXT("The edit session is unknown, stale, or has been cancelled."));
		return false;
	}
	return true;
}

TSharedRef<FJsonObject> MakeSessionObject(const FVFXForgeMaterialEditSession& Session)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), true);
	Result->SetStringField(TEXT("edit_session_id"), Session.Id);
	Result->SetStringField(TEXT("target_asset_path"), Session.TargetAssetPath);
	Result->SetStringField(TEXT("created_at_utc"), Session.CreatedAtUtc);
	Result->SetStringField(TEXT("baseline_fingerprint"), Session.BaselineFingerprint);
	TArray<TSharedPtr<FJsonValue>> Operations;
	Operations.Reserve(Session.StagedOperations.Num());
	for (const FVFXForgeMaterialStagedOperation& Operation : Session.StagedOperations)
	{
		Operations.Add(MakeShared<FJsonValueObject>(FVFXForgeMaterialOperationModel::ToJson(Operation)));
	}
	Result->SetArrayField(TEXT("staged_operations"), Operations);
	Result->SetNumberField(TEXT("staged_operation_count"), Session.StagedOperations.Num());
	Result->SetBoolField(TEXT("cleanup_session_locked"), Session.bGraphCleanup);
	if (Session.CleanupReport.IsValid()) Result->SetObjectField(TEXT("cleanup_plan"), Session.CleanupReport);
    Result->SetBoolField(TEXT("extraction_session_locked"), Session.ExtractionPlan.IsValid());
    if (Session.ExtractionPreview.IsValid() && Session.ExtractionPreview->Report.IsValid())
        Result->SetObjectField(TEXT("extraction_preview"), Session.ExtractionPreview->Report);
	return Result;
}
}

FVFXForgeMaterialToolset::FVFXForgeMaterialToolset(
	FVFXForgeMaterialEditSessionStore& InSessionStore,
	FVFXForgeMaterialPlanStore& InPlanStore)
	: SessionStore(InSessionStore)
	, PlanStore(InPlanStore)
{
}

void FVFXForgeMaterialToolset::RegisterTools(FVFXForgeToolRegistry& Registry)
{
    RegisteredRegistry = &Registry;
	const TSharedRef<FJsonObject> InspectSchema = MakeSchema(
		{ TEXT("asset_path") },
		{
			{ TEXT("asset_path"), MakeStringProperty(TEXT("Unreal object path for a UMaterial asset.")) },
			{ TEXT("max_nodes"), MakeMaxNodesProperty() },
			{ TEXT("offset"), MakeIntegerProperty(TEXT("Expression index to start from. Use the next_offset returned by a previous call to page through a large graph. Ignored when node_handles is given."), 0) },
			{ TEXT("node_handles"), MakeStringArrayProperty(TEXT("Optional. Return only these material-expression handles (for example from inspect_material_region or trace_material_flow), each with its inline values."), FVFXForgeMaterialInspection::HardMaxNodes) },
		});
	const TSharedRef<FJsonObject> EditorContextSchema = MakeSchema(
		{},
		{ { TEXT("asset_path"), MakeStringProperty(TEXT("Optional Unreal object path filter. Omit to list all currently open Material Editors.")) } });
	const TSharedRef<FJsonObject> RegionSchema = MakeSchema(
		{ TEXT("asset_path"), TEXT("comment_handle") },
		{
			{ TEXT("asset_path"), MakeStringProperty(TEXT("Unreal object path for a UMaterial asset.")) },
			{ TEXT("comment_handle"), MakeStringProperty(TEXT("Stable comment_handle returned by inspect_material for this Material.")) },
			{ TEXT("max_nodes"), MakeBoundedPositiveIntegerProperty(TEXT("Maximum expressions returned from the comment rectangle."), FVFXForgeMaterialMentorOperations::DefaultMaxNodes, FVFXForgeMaterialMentorOperations::HardMaxNodes) },
		});
	const TSharedRef<FJsonObject> TraceSchema = MakeSchema(
		{ TEXT("asset_path"), TEXT("start_ref"), TEXT("direction") },
		{
			{ TEXT("asset_path"), MakeStringProperty(TEXT("Unreal object path for a UMaterial asset.")) },
			{ TEXT("start_ref"), MakeStringProperty(TEXT("Stable material-expression:<GUID> handle, or material_output:<name> for an upstream trace.")) },
			{ TEXT("direction"), MakeEnumStringProperty(TEXT("Traversal direction."), { TEXT("upstream"), TEXT("downstream"), TEXT("both") }) },
			{ TEXT("max_depth"), MakeBoundedPositiveIntegerProperty(TEXT("Maximum graph hops returned per direction."), FVFXForgeMaterialMentorOperations::DefaultMaxDepth, FVFXForgeMaterialMentorOperations::HardMaxDepth) },
			{ TEXT("max_nodes"), MakeBoundedPositiveIntegerProperty(TEXT("Maximum expressions returned per direction."), FVFXForgeMaterialMentorOperations::DefaultMaxNodes, FVFXForgeMaterialMentorOperations::HardMaxNodes) },
		});
	const TSharedRef<FJsonObject> AssetPathSchema = MakeSchema(
		{ TEXT("asset_path") },
		{ { TEXT("asset_path"), MakeStringProperty(TEXT("Unreal object path for a UMaterial asset.")) } });
	const TSharedRef<FJsonObject> SessionIdSchema = MakeSchema(
		{ TEXT("edit_session_id") },
		{ { TEXT("edit_session_id"), MakeStringProperty(TEXT("Opaque material edit session ID.")) } });
	const TSharedRef<FJsonObject> CommitSchema = MakeSchema(
		{ TEXT("edit_session_id"), TEXT("save_asset"), TEXT("material_plan_id") },
		{
			{ TEXT("edit_session_id"), MakeStringProperty(TEXT("Opaque material edit session ID.")) },
			{ TEXT("save_asset"), MakeBooleanProperty(TEXT("Required. Save ordinary Material edits when true. Extraction requires true and stages/publishes Material and a new Function with a recovery journal; not a two-file atomic save.")) },
			{ TEXT("material_plan_id"), MakeStringProperty(TEXT("Required approved MaterialAnalysis plan id. Commit is rejected without an approved visual contract.")) },
		});

	const TSharedRef<FJsonObject> StageAddSchema = MakeSchema(
		{ TEXT("edit_session_id"), TEXT("node_alias"), TEXT("expression_type"), TEXT("editor_x"), TEXT("editor_y"), TEXT("properties") },
		{
			{ TEXT("edit_session_id"), MakeStringProperty(TEXT("Opaque material edit session ID.")) },
			{ TEXT("node_alias"), MakeStringProperty(TEXT("Unique alias matching [A-Za-z_][A-Za-z0-9_]{0,63}.")) },
			{ TEXT("expression_type"), MakeEnumStringProperty(TEXT("Supported semantic expression type."), FVFXForgeMaterialOperationModel::GetSupportedExpressionTypes()) },
			{ TEXT("editor_x"), MakeIntegerProperty(TEXT("Staged editor X position. Prefer Left-to-Right layout: negative X roughly -3000..-300, increasing toward the Main Material Root on the far right."), TNumericLimits<int32>::Lowest()) },
			{ TEXT("editor_y"), MakeIntegerProperty(TEXT("Staged editor Y position."), TNumericLimits<int32>::Lowest()) },
			{ TEXT("properties"), MakeObjectProperty(TEXT("Optional description writes Unreal Material Expression Desc (one line, max 120 characters). Explain meaningful formula steps and shared Named Reroute Declarations at their source, e.g. Radius cubed darkens the core. Skip obvious nodes and repeated usages. After cleanup, verify Desc through inspect_material. Empty clears the note. Shader properties: ScalarParameter {parameter_name, default_value}; VectorParameter {parameter_name, default_value:{r,g,b,a?}}; TextureCoordinate {coordinate_index,u_tiling,v_tiling}; TextureSample {texture_path, sampler_type?, const_coordinate?}; ParticleSubUV {texture_path, sampler_type?, blend?}; DynamicParameter {parameter_index?, channel_names?[4], default_value?}; ParticleColor/ParticleRelativeTime/ParticleRandom/OneMinus/AppendVector/Multiply/Add {}; Time {ignore_pause}; Sine {period}; Fresnel {exponent,base_reflect_fraction}; Panner {speed_x,speed_y}; Noise {scale,detail_levels}; Lerp {const_a?,const_b?,const_alpha?}; Clamp {min_default?,max_default?,clamp_mode?:Clamp|Min|Max}; Power {const_exponent?}; ComponentMask {r,g,b,a (at least one true)}; DepthFade {opacity_default?,fade_distance_default?}; NamedRerouteDeclaration {name (unique, case-insensitive), node_color?:{r,g,b,a?}}; NamedRerouteUsage {declaration_ref: alias:<decl> | material-expression:<GUID>} or {declaration_name}; Multiply/Add/Min/Max {const_a?,const_b?}; Step {const_x?,const_y?}; SmoothStep {const_min?,const_max?,const_value?}; Cosine {period}; Constant {value}; Constant2Vector/Constant3Vector/Constant4Vector {value:{r,g[,b[,a]]}}; Floor/Ceil/Round/Saturate/Dot/Fmod/Modulo/Sign/Truncate {}; Time {ignore_pause?, period? (wraps time)}; VectorNoise {noise_function?: Cellnoise|Perlin3D|PerlinGradient|PerlinCurl|Voronoi, quality?, tiling?, tile_size?}; VertexNormalWS/ObjectPositionWS/WorldPosition/CameraPositionWS/PixelDepth {}; BumpOffset {height_ratio?,reference_plane?,const_coordinate?}; Normalize {VectorInput}; SceneTexture {scene_texture_id 0..39 excluding reserved/unsupported IDs, filtered?}; PixelDepthOffset is an allowed material output. MaterialFunctionCall {function_path under /Engine/Functions/ or /Game/} (use describe_material_function for its pins); ScalarParameter/VectorParameter also accept group and sort_priority.")) },
		});
	const TSharedRef<FJsonObject> StageConnectSchema = MakeSchema(
		{ TEXT("edit_session_id"), TEXT("source_ref"), TEXT("output_index"), TEXT("target_ref"), TEXT("target_input_name") },
		{
			{ TEXT("edit_session_id"), MakeStringProperty(TEXT("Opaque material edit session ID.")) },
			{ TEXT("source_ref"), MakeStringProperty(TEXT("alias:<name> or material-expression:<GUID>.")) },
			{ TEXT("output_index"), MakeIntegerProperty(TEXT("Source expression output index."), 0) },
			{ TEXT("target_ref"), MakeStringProperty(TEXT("alias:<name> or material-expression:<GUID>.")) },
			{ TEXT("target_input_name"), MakeStringProperty(TEXT("Target pin: Sine/OneMinus/ComponentMask Input; Reroute Input; Multiply/Add/AppendVector A or B; Lerp A/B/Alpha; Clamp Input/Min/Max; Power Base/Exponent; DepthFade Opacity/FadeDistance; Fresnel ExponentIn/BaseReflectFractionIn/Normal; Panner Coordinate/Time/Speed; Noise Position/FilterWidth; TextureSample Coordinates; NamedRerouteDeclaration Input (NamedRerouteUsage has no inputs); Floor/Ceil/Round/Saturate/Cosine Input; Step X/Y; SmoothStep Min/Max/Value; Min/Max/Dot/Fmod/Modulo A or B; Sign/Truncate Input; VectorNoise Position; MaterialFunctionCall its function input names (describe_material_function), output_index = function output index. Existing GUID nodes use their UE pin names. Connecting to an input that is already wired replaces that wire.")) },
		});
	const TSharedRef<FJsonObject> StageOutputSchema = MakeSchema(
		{ TEXT("edit_session_id"), TEXT("source_ref"), TEXT("output_index"), TEXT("material_input") },
		{
			{ TEXT("edit_session_id"), MakeStringProperty(TEXT("Opaque material edit session ID.")) },
			{ TEXT("source_ref"), MakeStringProperty(TEXT("alias:<name> or material-expression:<GUID>.")) },
			{ TEXT("output_index"), MakeIntegerProperty(TEXT("Source expression output index."), 0) },
			{ TEXT("material_input"), MakeEnumStringProperty(TEXT("Supported UMaterial output input name."), FVFXForgeMaterialOperationModel::GetAllowedMaterialInputs()) },
		});

	const TSharedRef<FJsonObject> StageTargetSchema = MakeSchema(
		{ TEXT("edit_session_id"), TEXT("target_ref") },
		{
			{ TEXT("edit_session_id"), MakeStringProperty(TEXT("Opaque material edit session ID.")) },
			{ TEXT("target_ref"), MakeStringProperty(TEXT("material-expression:<GUID> of an existing node or comment box.")) },
		});
	const TSharedRef<FJsonObject> StageDisconnectSchema = MakeSchema(
		{ TEXT("edit_session_id") },
		{
			{ TEXT("edit_session_id"), MakeStringProperty(TEXT("Opaque material edit session ID.")) },
			{ TEXT("target_ref"), MakeStringProperty(TEXT("material-expression:<GUID> of an existing node whose pin is unwired. Give with target_input_name, or give material_input instead.")) },
			{ TEXT("target_input_name"), MakeStringProperty(TEXT("Pin name on target_ref, as in stage_connect_expressions.")) },
			{ TEXT("material_input"), MakeEnumStringProperty(TEXT("Material output to unwire, instead of a node pin."), FVFXForgeMaterialOperationModel::GetAllowedMaterialInputs()) },
		});
	const TSharedRef<FJsonObject> StageSetPropertiesSchema = MakeSchema(
		{ TEXT("edit_session_id"), TEXT("target_ref"), TEXT("properties") },
		{
			{ TEXT("edit_session_id"), MakeStringProperty(TEXT("Opaque material edit session ID.")) },
			{ TEXT("target_ref"), MakeStringProperty(TEXT("material-expression:<GUID> of an existing allowlisted node.")) },
			{ TEXT("properties"), MakeObjectProperty(TEXT("Same property names as stage_add_expression for the node's type; any subset. Omitted properties keep their current values.")) },
		});
	const TSharedRef<FJsonObject> StageMoveSchema = MakeSchema(
		{ TEXT("edit_session_id"), TEXT("target_ref"), TEXT("editor_x"), TEXT("editor_y") },
		{
			{ TEXT("edit_session_id"), MakeStringProperty(TEXT("Opaque material edit session ID.")) },
			{ TEXT("target_ref"), MakeStringProperty(TEXT("material-expression:<GUID> of an existing node or comment, or alias:<name> of a staged node.")) },
			{ TEXT("editor_x"), MakeIntegerProperty(TEXT("New editor X position."), TNumericLimits<int32>::Lowest()) },
			{ TEXT("editor_y"), MakeIntegerProperty(TEXT("New editor Y position."), TNumericLimits<int32>::Lowest()) },
			{ TEXT("size_x"), MakeIntegerProperty(TEXT("Optional new width; comment boxes only."), 1) },
			{ TEXT("size_y"), MakeIntegerProperty(TEXT("Optional new height; comment boxes only."), 1) },
			{ TEXT("collapse_preview"), MakeBooleanProperty(TEXT("Optional; nodes only. Hide (true) or show (false) the node's preview thumbnail.")) },
		});

	const TSharedRef<FJsonObject> StageMaterialPropertiesSchema = MakeSchema(
		{ TEXT("edit_session_id") },
		{
			{ TEXT("edit_session_id"), MakeStringProperty(TEXT("Opaque material edit session ID.")) },
			{ TEXT("blend_mode"), MakeEnumStringProperty(TEXT("Optional new blend mode. Must match the approved material plan's blend_mode at commit."), FVFXForgeMaterialOperationModel::GetSupportedBlendModes()) },
			{ TEXT("shading_model"), MakeEnumStringProperty(TEXT("Optional new shading model."), FVFXForgeMaterialOperationModel::GetSupportedShadingModels()) },
			{ TEXT("two_sided"), MakeBooleanProperty(TEXT("Optional. Render back faces.")) },
			{ TEXT("opacity_mask_clip_value"), MakeUnitNumberProperty(TEXT("Optional Masked clip threshold in [0, 1]; pixels whose OpacityMask is below it are discarded.")) },
			{ TEXT("move_opacity_pin"), MakeBooleanProperty(TEXT("Default true. When the blend mode change moves coverage between Opacity (translucent family) and OpacityMask (Masked), rewire the existing coverage expression to the pin the new mode reads, unless that pin is already wired.")) },
		});

	const TSharedRef<FJsonObject> StageCommentSchema = MakeSchema(
		{ TEXT("edit_session_id"), TEXT("node_alias"), TEXT("editor_x"), TEXT("editor_y"), TEXT("size_x"), TEXT("size_y"), TEXT("text") },
		{
			{ TEXT("edit_session_id"), MakeStringProperty(TEXT("Opaque material edit session ID.")) },
			{ TEXT("node_alias"), MakeStringProperty(TEXT("Unique alias for the comment box within the session.")) },
			{ TEXT("editor_x"), MakeIntegerProperty(TEXT("Top-left X."), TNumericLimits<int32>::Lowest()) },
			{ TEXT("editor_y"), MakeIntegerProperty(TEXT("Top-left Y."), TNumericLimits<int32>::Lowest()) },
			{ TEXT("size_x"), MakeIntegerProperty(TEXT("Width."), 1) },
			{ TEXT("size_y"), MakeIntegerProperty(TEXT("Height."), 1) },
			{ TEXT("text"), MakeStringProperty(TEXT("Comment title, 1-1024 characters.")) },
			{ TEXT("color"), MakeObjectProperty(TEXT("Optional {r,g,b,a?} comment colour.")) },
			{ TEXT("font_size"), MakeIntegerProperty(TEXT("Optional title font size."), 1) },
		});

	auto MakeBatchItemSchema = [](const TSharedRef<FJsonObject>& SourceSchema) -> TSharedRef<FJsonObject>
	{
		TSharedRef<FJsonObject> ItemSchema = MakeShared<FJsonObject>();
		FJsonObject::Duplicate(SourceSchema, ItemSchema);

		const TSharedPtr<FJsonObject>* PropertiesPtr = nullptr;
		if (ItemSchema->TryGetObjectField(TEXT("properties"), PropertiesPtr) && PropertiesPtr && PropertiesPtr->IsValid())
		{
			TSharedRef<FJsonObject> ClonedProperties = MakeShared<FJsonObject>();
			FJsonObject::Duplicate(*PropertiesPtr, ClonedProperties);
			ClonedProperties->RemoveField(TEXT("edit_session_id"));
			ItemSchema->SetObjectField(TEXT("properties"), ClonedProperties);
		}

		const TArray<TSharedPtr<FJsonValue>>* RequiredArrayPtr = nullptr;
		if (ItemSchema->TryGetArrayField(TEXT("required"), RequiredArrayPtr) && RequiredArrayPtr)
		{
			TArray<TSharedPtr<FJsonValue>> NewRequired;
			for (const TSharedPtr<FJsonValue>& Req : *RequiredArrayPtr)
			{
				if (Req.IsValid() && Req->AsString() != TEXT("edit_session_id"))
				{
					NewRequired.Add(Req);
				}
			}
			ItemSchema->SetArrayField(TEXT("required"), NewRequired);
		}

		return ItemSchema;
	};

	auto MakeTypedArrayProperty = [](const FString& Description, const int32 MaxItems, const TSharedRef<FJsonObject>& ItemSchema) -> TSharedRef<FJsonObject>
	{
		TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
		Property->SetStringField(TEXT("type"), TEXT("array"));
		Property->SetObjectField(TEXT("items"), ItemSchema);
		Property->SetNumberField(TEXT("maxItems"), MaxItems);
		Property->SetStringField(TEXT("description"), Description);
		return Property;
	};

	const TSharedRef<FJsonObject> BatchExpressionItemSchema = MakeBatchItemSchema(StageAddSchema);
	const TSharedRef<FJsonObject> BatchConnectionItemSchema = MakeBatchItemSchema(StageConnectSchema);
	const TSharedRef<FJsonObject> BatchOutputItemSchema = MakeBatchItemSchema(StageOutputSchema);
	const TSharedRef<FJsonObject> BatchCommentItemSchema = MakeBatchItemSchema(StageCommentSchema);

	const TSharedRef<FJsonObject> BatchSchema = MakeSchema(
		{ TEXT("edit_session_id") },
		{
			{ TEXT("edit_session_id"), MakeStringProperty(TEXT("Opaque material edit session ID.")) },
			{ TEXT("expressions"), MakeTypedArrayProperty(TEXT("Array of expression objects to stage (at most 128)."), 128, BatchExpressionItemSchema) },
			{ TEXT("connections"), MakeTypedArrayProperty(TEXT("Array of connection objects to stage (at most 256)."), 256, BatchConnectionItemSchema) },
			{ TEXT("material_outputs"), MakeTypedArrayProperty(TEXT("Array of material output connection objects to stage (at most 32)."), 32, BatchOutputItemSchema) },
			{ TEXT("comments"), MakeTypedArrayProperty(TEXT("Array of comment box objects to stage (at most 32)."), 32, BatchCommentItemSchema) },
		});

	TArray<FVFXForgeToolDefinition> Definitions;
	Definitions.Reserve(22);

	// ---- create_material ----
	// save_asset is required, matching every other mutation tool in the plugin: whether a new asset
	// lands on disk is the caller's decision to state, not something to infer from a default.
	const TSharedRef<FJsonObject> CreateMaterialSchema = MakeSchema(
		{ TEXT("asset_path"), TEXT("save_asset") },
		{
			{ TEXT("asset_path"), MakeStringProperty(TEXT("Destination /Game/ long package path, e.g. /Game/VFX/M_Water. No .uasset extension. Asset name is derived from the final path segment.")) },
			{ TEXT("save_asset"), MakeBooleanProperty(TEXT("Required. Save the newly-created Material exactly once after creation. When false the Material exists in memory only.")) },
			{ TEXT("blend_mode"), MakeEnumStringProperty(TEXT("Optional. UMaterial blend mode. Defaults to Opaque if omitted."), FVFXForgeMaterialOperationModel::GetSupportedBlendModes()) },
			{ TEXT("shading_model"), MakeEnumStringProperty(TEXT("Optional. UMaterial shading model. Defaults to DefaultLit if omitted."), FVFXForgeMaterialOperationModel::GetSupportedShadingModels()) },
			{ TEXT("two_sided"), MakeBooleanProperty(TEXT("Optional. Whether the material is two-sided. Defaults to false if omitted.")) },
			{ TEXT("used_with_niagara_sprites"), MakeBooleanProperty(TEXT("Optional. Compile the material for Niagara sprite renderers. Defaults to false.")) },
			{ TEXT("used_with_niagara_ribbons"), MakeBooleanProperty(TEXT("Optional. Compile the material for Niagara ribbon renderers. Defaults to false.")) },
			{ TEXT("used_with_niagara_mesh_particles"), MakeBooleanProperty(TEXT("Optional. Compile the material for Niagara mesh renderers. Defaults to false.")) },
		});

	FVFXForgeToolDefinition CreateMaterialTool;
	CreateMaterialTool.ToolsetName = MaterialToolsetName;
	CreateMaterialTool.Name = TEXT("create_material");
	CreateMaterialTool.Description = TEXT("Creates a new, empty /Game/ UMaterial asset with optional blend_mode, shading_model, two_sided and Niagara renderer usage configuration, then opens a staging edit session on it. Use this instead of duplicating when you need a clean starting point for VFX.");
	CreateMaterialTool.InputSchema = CreateMaterialSchema;
	CreateMaterialTool.Execute.BindRaw(this, &FVFXForgeMaterialToolset::CreateMaterial);
	Definitions.Add(MoveTemp(CreateMaterialTool));

	FVFXForgeToolDefinition InspectTool;
	InspectTool.ToolsetName = MaterialToolsetName;
	InspectTool.Name = TEXT("inspect_material");
	InspectTool.Description = TEXT("Reads compact Material or MaterialFunctionInterface graph, connections, and comments without modifying the asset or opening an editor. Function instances resolve to their base graph; overrides are not baked into node defaults. Unapplied editor preview changes are not included. Large graphs are paged: each returned node keeps its inline values (recipe_properties); continue with offset=next_offset, or fetch exact nodes with node_handles.");
	InspectTool.InputSchema = InspectSchema;
	InspectTool.Execute.BindRaw(this, &FVFXForgeMaterialToolset::InspectMaterial);
	Definitions.Add(MoveTemp(InspectTool));

	FVFXForgeToolDefinition EditorContextTool;
	EditorContextTool.ToolsetName = MaterialToolsetName;
	EditorContextTool.Name = TEXT("get_material_editor_context");
	EditorContextTool.Description = TEXT("Read-only: lists open Material Editor tabs and their currently selected graph nodes. If more than one tab is open, use asset_path to disambiguate; this does not infer keyboard focus.");
	EditorContextTool.InputSchema = EditorContextSchema;
	EditorContextTool.Execute.BindRaw(this, &FVFXForgeMaterialToolset::GetMaterialEditorContext);
	Definitions.Add(MoveTemp(EditorContextTool));

	FVFXForgeToolDefinition RefreshEditorTool;
	RefreshEditorTool.ToolsetName = MaterialToolsetName;
	RefreshEditorTool.Name = TEXT("refresh_material_editor_from_asset");
	RefreshEditorTool.Description = TEXT("Synchronizes existing Custom HLSL node Code fields from asset to its owning Material Editor by expression GUID, then rebuilds preview. Code-only: no topology, inputs, parameter or setting synchronization. Requires discard_editor_changes=true to replace unapplied Custom code. Does not save or create assets. Reports verified code equality, not visual equivalence.");
	RefreshEditorTool.bRequiresKnowledgeGate = true;
	RefreshEditorTool.InputSchema = MakeSchema(
		{ TEXT("asset_path"), TEXT("discard_editor_changes") },
		{
			{ TEXT("asset_path"), MakeStringProperty(TEXT("Existing /Game/ Material asset, not a transient preview path.")) },
			{ TEXT("discard_editor_changes"), MakeBooleanProperty(TEXT("Must be explicitly true to replace unapplied editor state with asset state.")) },
		});
	RefreshEditorTool.Execute.BindLambda([](const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
	{
		FString Path;
		bool bDiscard = false;
		if (!Input.IsValid() || !Input->TryGetStringField(TEXT("asset_path"), Path) ||
			!Path.StartsWith(TEXT("/Game/")) || !Input->TryGetBoolField(TEXT("discard_editor_changes"), bDiscard) || !bDiscard)
		{
			OutResult = MakeMaterialToolError(TEXT("EDITOR_RELOAD_NOT_AUTHORIZED"), TEXT("Use an explicit /Game/ asset and discard_editor_changes=true after preserving any wanted tab edits."));
			return false;
		}
		UMaterial* Material = LoadObject<UMaterial>(nullptr, *Path);
		UAssetEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
		IAssetEditorInstance* Instance = Material && Subsystem ? Subsystem->FindEditorForAsset(Material, false) : nullptr;
		if (!Instance || Instance->GetEditorName() != TEXT("MaterialEditor"))
		{
			OutResult = MakeMaterialToolError(TEXT("MATERIAL_EDITOR_NOT_OPEN"), TEXT("No Material Editor owns this asset; no transient-name fallback is permitted."));
			return false;
		}
		IMaterialEditor* Editor = static_cast<IMaterialEditor*>(Instance);
		UMaterial* Live = Cast<UMaterial>(Editor->GetMaterialInterface());
		if (!Live)
		{
			OutResult = MakeMaterialToolError(TEXT("LIVE_MATERIAL_UNAVAILABLE"), TEXT("The owning editor did not expose a base material preview."));
			return false;
		}
		TArray<TPair<UMaterialExpressionCustom*, UMaterialExpressionCustom*>> Pairs;
		for (UMaterialExpression* Expression : Material->GetExpressionCollection().Expressions)
		{
			UMaterialExpressionCustom* Source = Cast<UMaterialExpressionCustom>(Expression);
			if (!Source) continue;
			UMaterialExpressionCustom* Target = nullptr;
			int32 Matches = 0;
			for (UMaterialExpression* Candidate : Live->GetExpressionCollection().Expressions)
			{
				if (Source->MaterialExpressionGuid.IsValid() && Candidate && Candidate->MaterialExpressionGuid == Source->MaterialExpressionGuid)
				{
					Target = Cast<UMaterialExpressionCustom>(Candidate);
					++Matches;
				}
			}
			if (Matches != 1 || !Target || Source->Inputs.Num() != Target->Inputs.Num() || Source->OutputType != Target->OutputType)
			{
				OutResult = MakeMaterialToolError(TEXT("CUSTOM_GRAPH_MISMATCH"), TEXT("Custom node GUID or interface differs; code-only synchronization was not applied."));
				return false;
			}
			Pairs.Emplace(Source, Target);
		}
		if (Pairs.IsEmpty())
		{
			OutResult = MakeMaterialToolError(TEXT("NO_CUSTOM_NODES"), TEXT("This synchronization path supports existing Custom HLSL code only."));
			return false;
		}
		for (const auto& Pair : Pairs)
		{
			Pair.Value->Modify();
			Pair.Value->Code = Pair.Key->Code;
		}
		Editor->MarkMaterialDirty();
		Editor->UpdateMaterialAfterGraphChange();
		Editor->ForceRefreshExpressionPreviews();
		Editor->RefreshStatsMaterials();
		Editor->UpdateDetailView();
		OutResult = MakeShared<FJsonObject>();
		OutResult->SetBoolField(TEXT("success"), true);
		OutResult->SetStringField(TEXT("asset_path"), Material->GetPathName());
		bool bMatches = true;
		for (const auto& Pair : Pairs) bMatches &= Pair.Key->Code == Pair.Value->Code;
		OutResult->SetBoolField(TEXT("success"), bMatches);
		OutResult->SetBoolField(TEXT("custom_code_matches"), bMatches);
		OutResult->SetNumberField(TEXT("custom_nodes_synced"), Pairs.Num());
		OutResult->SetStringField(TEXT("live_material_path"), Live->GetPathName());
		OutResult->SetStringField(TEXT("status"), TEXT("custom_code_only; graph rebuild requested; visual review still required"));
		return bMatches;
	});
	Definitions.Add(MoveTemp(RefreshEditorTool));

	FVFXForgeToolDefinition RegionTool;
	RegionTool.ToolsetName = MaterialToolsetName;
	RegionTool.Name = TEXT("inspect_material_region");
	RegionTool.Description = TEXT("Read-only: returns the expressions whose editor origins lie within an inspect_material comment_handle, plus their internal, incoming, and outgoing graph connections.");
	RegionTool.InputSchema = RegionSchema;
	RegionTool.Execute.BindRaw(this, &FVFXForgeMaterialToolset::InspectMaterialRegion);
	Definitions.Add(MoveTemp(RegionTool));

	FVFXForgeToolDefinition TraceTool;
	TraceTool.ToolsetName = MaterialToolsetName;
	TraceTool.Name = TEXT("trace_material_flow");
	TraceTool.Description = TEXT("Read-only: follows bounded upstream, downstream, or both directions from a stable expression handle. Use material_output:<name> only with upstream to explain a Material output.");
	TraceTool.InputSchema = TraceSchema;
	TraceTool.Execute.BindRaw(this, &FVFXForgeMaterialToolset::TraceMaterialFlow);
	Definitions.Add(MoveTemp(TraceTool));

	FVFXForgeToolDefinition BeginTool;
	BeginTool.ToolsetName = MaterialToolsetName;
	BeginTool.Name = TEXT("begin_material_edit");
	BeginTool.Description = TEXT("Creates an in-memory staging session for a validated UMaterial and records its graph baseline.");
	BeginTool.InputSchema = AssetPathSchema;
	BeginTool.Execute.BindRaw(this, &FVFXForgeMaterialToolset::BeginMaterialEdit);
	Definitions.Add(MoveTemp(BeginTool));

	FVFXForgeToolDefinition GetTool;
	GetTool.ToolsetName = MaterialToolsetName;
	GetTool.Name = TEXT("get_material_edit");
	GetTool.Description = TEXT("Gets metadata and the typed staged-operation plan for a material edit session.");
	GetTool.InputSchema = SessionIdSchema;
	GetTool.Execute.BindRaw(this, &FVFXForgeMaterialToolset::GetMaterialEdit);
	Definitions.Add(MoveTemp(GetTool));

	FVFXForgeToolDefinition CancelTool;
	CancelTool.ToolsetName = MaterialToolsetName;
	CancelTool.Name = TEXT("cancel_material_edit");
	CancelTool.Description = TEXT("Discards an in-memory material edit session without modifying its UMaterial.");
	CancelTool.InputSchema = SessionIdSchema;
	CancelTool.Execute.BindRaw(this, &FVFXForgeMaterialToolset::CancelMaterialEdit);
	Definitions.Add(MoveTemp(CancelTool));

	FVFXForgeToolDefinition StageAddTool;
	StageAddTool.ToolsetName = MaterialToolsetName;
	StageAddTool.Name = TEXT("stage_add_expression");
	StageAddTool.Description = TEXT("Stages an allowlisted semantic Material expression without creating any UObject. Use Left-to-Right editor_x coordinates (negative -3000..-300 toward the Main Material Root), Group and SortPriority for parameter organization, direct formula wires, and named reroutes. Reroute uses the Input pin; reroutes cost no instructions and are excluded from the expression budget.");
	StageAddTool.InputSchema = StageAddSchema;
	StageAddTool.Execute.BindRaw(this, &FVFXForgeMaterialToolset::StageAddExpression);
	Definitions.Add(MoveTemp(StageAddTool));

	FVFXForgeToolDefinition StageConnectTool;
	StageConnectTool.ToolsetName = MaterialToolsetName;
	StageConnectTool.Name = TEXT("stage_connect_expressions");
	StageConnectTool.Description = TEXT("Stages a connection between aliases or stable MaterialExpressionGuid handles. Reroute targets use the Input pin; keep graph flow Left-to-Right toward the Main Material Root.");
	StageConnectTool.InputSchema = StageConnectSchema;
	StageConnectTool.Execute.BindRaw(this, &FVFXForgeMaterialToolset::StageConnectExpressions);
	Definitions.Add(MoveTemp(StageConnectTool));

	FVFXForgeToolDefinition StageOutputTool;
	StageOutputTool.ToolsetName = MaterialToolsetName;
	StageOutputTool.Name = TEXT("stage_connect_material_output");
	StageOutputTool.Description = TEXT("Stages a connection from an expression to an allowlisted Material output.");
	StageOutputTool.InputSchema = StageOutputSchema;
	StageOutputTool.Execute.BindRaw(this, &FVFXForgeMaterialToolset::StageConnectMaterialOutput);
	Definitions.Add(MoveTemp(StageOutputTool));

	FVFXForgeToolDefinition StageDeleteTool;
	StageDeleteTool.ToolsetName = MaterialToolsetName;
	StageDeleteTool.Name = TEXT("stage_delete_expression");
	StageDeleteTool.Description = TEXT("Stages removal of an existing node or comment box. Every wire and Material output it feeds is unwired at commit. A Named Reroute Declaration can only be deleted together with its usages. Rolled back with the rest of the commit on failure.");
	StageDeleteTool.InputSchema = StageTargetSchema;
	StageDeleteTool.Execute.BindRaw(this, &FVFXForgeMaterialToolset::StageDeleteExpression);
	Definitions.Add(MoveTemp(StageDeleteTool));

	FVFXForgeToolDefinition StageDisconnectTool;
	StageDisconnectTool.ToolsetName = MaterialToolsetName;
	StageDisconnectTool.Name = TEXT("stage_disconnect_input");
	StageDisconnectTool.Description = TEXT("Stages unwiring one existing node pin (target_ref + target_input_name) or one Material output (material_input). To rewire a pin, stage_connect_expressions alone is enough: it replaces the old wire.");
	StageDisconnectTool.InputSchema = StageDisconnectSchema;
	StageDisconnectTool.Execute.BindRaw(this, &FVFXForgeMaterialToolset::StageDisconnectInput);
	Definitions.Add(MoveTemp(StageDisconnectTool));

	FVFXForgeToolDefinition StageSetPropertiesTool;
	StageSetPropertiesTool.ToolsetName = MaterialToolsetName;
	StageSetPropertiesTool.Name = TEXT("stage_set_expression_properties");
	StageSetPropertiesTool.Description = TEXT("Stages a partial edit of an existing allowlisted node's values (constants, parameter names/defaults, texture, declaration name...). Uses the stage_add_expression property names; omitted properties are unchanged. Material Function calls and Named Reroute usages support description-only edits.");
	StageSetPropertiesTool.InputSchema = StageSetPropertiesSchema;
	StageSetPropertiesTool.Execute.BindRaw(this, &FVFXForgeMaterialToolset::StageSetExpressionProperties);
	Definitions.Add(MoveTemp(StageSetPropertiesTool));

	FVFXForgeToolDefinition StageMoveTool;
	StageMoveTool.ToolsetName = MaterialToolsetName;
	StageMoveTool.Name = TEXT("stage_move_expression");
	StageMoveTool.Description = TEXT("Stages a new editor position for a node or comment box (existing, or staged by alias), and optionally a new comment size. Layout only: no effect on the compiled shader.");
	StageMoveTool.InputSchema = StageMoveSchema;
	StageMoveTool.Execute.BindRaw(this, &FVFXForgeMaterialToolset::StageMoveExpression);
	Definitions.Add(MoveTemp(StageMoveTool));

	FVFXForgeToolDefinition StageCommentTool;
	StageCommentTool.ToolsetName = MaterialToolsetName;
	StageCommentTool.Name = TEXT("stage_add_comment");
	StageCommentTool.Description = TEXT("Stages a titled, coloured comment box. Nodes whose editor position lies inside it move with it in the editor. Layout only.");
	StageCommentTool.InputSchema = StageCommentSchema;
	StageCommentTool.Execute.BindRaw(this, &FVFXForgeMaterialToolset::StageAddComment);
	Definitions.Add(MoveTemp(StageCommentTool));

	FVFXForgeToolDefinition BatchTool;
	BatchTool.ToolsetName = MaterialToolsetName;
	BatchTool.Name = TEXT("stage_batch_material_graph");
	BatchTool.Description = TEXT("Atomically stages a batch of expressions, connections, material outputs and comments into an edit session without saving or compiling. Prefer Left-to-Right editor_x coordinates (negative -3000..-300 toward the Main Material Root), use Group and SortPriority on parameters, and connect Reroute through its Input pin. Relaxed output check during staging allows incomplete subgraphs; cycles and invalid pins/aliases are rejected atomically.");
	BatchTool.InputSchema = BatchSchema;
	BatchTool.Execute.BindRaw(this, &FVFXForgeMaterialToolset::StageBatchMaterialGraph);
	Definitions.Add(MoveTemp(BatchTool));

	FVFXForgeToolDefinition StageMaterialPropertiesTool;
	StageMaterialPropertiesTool.ToolsetName = MaterialToolsetName;
	StageMaterialPropertiesTool.Name = TEXT("stage_set_material_properties");
	StageMaterialPropertiesTool.Description = TEXT("Stages Material-level settings on an existing Material: blend_mode, shading_model, two_sided, opacity_mask_clip_value. Committed and rolled back with the rest of the session. Switching between the translucent family (reads Opacity) and Masked (reads OpacityMask) moves the coverage wire to the pin the new mode reads. validate_material_edit reports material_settings_after and warns when the coverage pin the new mode needs is unwired or a wired coverage pin will be ignored. Use this instead of editing blend mode through Python.");
	StageMaterialPropertiesTool.InputSchema = StageMaterialPropertiesSchema;
	StageMaterialPropertiesTool.Execute.BindRaw(this, &FVFXForgeMaterialToolset::StageSetMaterialProperties);
	Definitions.Add(MoveTemp(StageMaterialPropertiesTool));

	FVFXForgeToolDefinition AuditLayoutTool;
	AuditLayoutTool.ToolsetName = MaterialToolsetName;
	AuditLayoutTool.Name = TEXT("audit_material_layout");
	AuditLayoutTool.Description = TEXT("Read-only numeric layout audit: estimated overlaps, backward wires, independent crossings, wires through unrelated nodes, total/max wire length, bounds and measurement completeness. layout_checks_passed uses explicit expression-geometry checks; comments are optional. clean is legacy geometry only, not quality acceptance. No screenshots required. Material root output and implicit named-reroute links are outside the measured scope.");
	AuditLayoutTool.InputSchema = MakeSchema({ TEXT("asset_path") }, { { TEXT("asset_path"), MakeStringProperty(TEXT("Unreal object path for a UMaterial asset.")) } });
	AuditLayoutTool.Execute.BindRaw(this, &FVFXForgeMaterialToolset::AuditMaterialLayout);
	Definitions.Add(MoveTemp(AuditLayoutTool));

	FVFXForgeToolDefinition CleanTool;
	CleanTool.ToolsetName = MaterialToolsetName;
	CleanTool.Name = TEXT("stage_clean_material_graph");
	CleanTool.Description = TEXT("DEFAULT for requests 'clean graph', 'organize graph', 'xep graph', 'don graph'. In a fresh edit session, automatically plans bounded branch blocks, preserves authored comment membership and labels, retains unused nodes, prefers direct formula wires inside blocks, places named signals between blocks, and reroutes local fan-out if needed to avoid backward or obstructed wires, and orders dependency groups left-to-right with the Material output on the far right. Parallel branches may stack; mutually dependent existing groups stay together. Generated labels use actual source/pin captions with collision suffixes only, no tool branding or internal sequence/output-index codes. Recognizable previous generated labels migrate transactionally. No shader operators or parameter values are changed. Refuses ambiguous ownership, shader cycles, unsafe channel masks, incomplete plans or failed organization checks; staging is atomic and locks out mixed content edits. No graph screenshot is needed. Validate and commit through the normal approved Material plan; commit independently rechecks original connections and organization before compile/save. This is an explicit organization preset, not universal artistic certification.");
	CleanTool.InputSchema = MakeSchema({ TEXT("edit_session_id") }, { { TEXT("edit_session_id"), MakeStringProperty(TEXT("Fresh Material edit session; no spacing or node-by-node instructions required.")) } });
	CleanTool.Execute.BindRaw(this, &FVFXForgeMaterialToolset::StageCleanMaterialGraph);
	Definitions.Add(MoveTemp(CleanTool));

	FVFXForgeToolDefinition ArrangeTool;
    FVFXForgeToolDefinition ExtractTool;
    ExtractTool.ToolsetName = MaterialToolsetName;
    ExtractTool.Name = TEXT("stage_extract_material_function");
    ExtractTool.Description = TEXT("Stage a bounded GUID/comment-selected region as an owned transient Function and replacement Material in a fresh edit session. Resolves actual selection, preserves source parameters/defaults/masks and applies numeric layout gates. No compilation or save. Extraction commit is unavailable until visual and two-package recovery gates are verified.");
    ExtractTool.InputSchema = MakeSchema({ TEXT("edit_session_id"), TEXT("destination_package") }, {
        { TEXT("edit_session_id"), MakeStringProperty(TEXT("Fresh material edit session.")) },
        { TEXT("destination_package"), MakeStringProperty(TEXT("New /Game/ long package name without object suffix; overwrite refused.")) },
        { TEXT("node_guids"), MakeStringArrayProperty(TEXT("Exact expression GUIDs, at most128; mutually exclusive with comment_guid."), 128) },
        { TEXT("comment_guid"), MakeStringProperty(TEXT("Exact comment GUID; actual resolved nodes are returned. Overlap is refused.")) }
    });
    ExtractTool.Execute.BindRaw(this, &FVFXForgeMaterialToolset::StageExtractMaterialFunction);
    Definitions.Add(MoveTemp(ExtractTool));
    FVFXForgeToolDefinition PreviewExtractTool;
    PreviewExtractTool.ToolsetName = MaterialToolsetName;
    PreviewExtractTool.Name = TEXT("preview_extract_material_function");
    PreviewExtractTool.Description = TEXT("Explicitly compile owned baseline/replacement candidates and compare native offscreen sphere pixels, returning before/after PNG evidence. Surface domain only; unsupported render contexts are refused. Rechecks source/candidate checkpoints. Scoped appearance equivalence is not art acceptance or commit approval. Never saves source or candidates.");
    PreviewExtractTool.InputSchema = SessionIdSchema;
    PreviewExtractTool.Execute.BindRaw(this, &FVFXForgeMaterialToolset::PreviewExtractMaterialFunction);
    Definitions.Add(MoveTemp(PreviewExtractTool));
    FVFXForgeToolDefinition ApproveExtractTool;
    ApproveExtractTool.ToolsetName = MaterialToolsetName;
    ApproveExtractTool.Name = TEXT("approve_extract_material_function");
    ApproveExtractTool.Description = TEXT("Approve the exact resolved selection and measured transient candidate with an approved matching MaterialAnalysis plan. Rechecks source/candidate checkpoints and PNG evidence hashes. This is technical candidate approval, not art approval or disk-commit readiness.");
    ApproveExtractTool.InputSchema = MakeSchema({TEXT("edit_session_id"), TEXT("material_plan_id"), TEXT("expected_candidate_fingerprint"), TEXT("confirmed_node_guids")}, {
        {TEXT("edit_session_id"), MakeStringProperty(TEXT("Session containing the measured extraction candidate."))},
        {TEXT("material_plan_id"), MakeStringProperty(TEXT("Approved matching MaterialAnalysis plan."))},
        {TEXT("expected_candidate_fingerprint"), MakeStringProperty(TEXT("Exact current candidate fingerprint returned by preview."))},
        {TEXT("confirmed_node_guids"), MakeStringArrayProperty(TEXT("Exact actual selection returned by staging, including source-owned parameters; no duplicates."),128)}
    });
    ApproveExtractTool.Execute.BindRaw(this, &FVFXForgeMaterialToolset::ApproveExtractMaterialFunction);
    Definitions.Add(MoveTemp(ApproveExtractTool));
    FVFXForgeToolDefinition InspectExtractionTool;
    InspectExtractionTool.ToolsetName = MaterialToolsetName;
    InspectExtractionTool.Name = TEXT("inspect_material_function_extraction");
    InspectExtractionTool.Description = TEXT("Read a durable two-asset journal in this project's Saved folder without loading assets. Returns package identities, current hashes, publication state and loaded-package flags. This does not recover or save anything.");
    InspectExtractionTool.InputSchema = MakeSchema({TEXT("journal_id")},{{TEXT("journal_id"),MakeStringProperty(TEXT("Exact 32-digit journal GUID returned in the commit receipt."))}});
    InspectExtractionTool.Execute.BindRaw(this,&FVFXForgeMaterialToolset::InspectMaterialFunctionExtraction);
    Definitions.Add(MoveTemp(InspectExtractionTool));
    FVFXForgeToolDefinition RecoverExtractionTool;
    RecoverExtractionTool.ToolsetName = MaterialToolsetName;
    RecoverExtractionTool.Name = TEXT("recover_material_function_extraction");
    RecoverExtractionTool.Description = TEXT("Recover a pending publication journal only after inspecting and confirming its exact package/state/hash checkpoint. Requires Knowledge and an approved matching MaterialAnalysis plan; refuses loaded packages, completed extraction journals, external changes and invalid backups. Holds the cooperative project write lease through recovery. Reports actual disk restoration, not two-file atomicity.");
    RecoverExtractionTool.InputSchema = MakeSchema({TEXT("journal_id"),TEXT("material_plan_id"),TEXT("confirm_restore_baseline"),TEXT("expected_material_package"),TEXT("expected_function_package"),TEXT("expected_state"),TEXT("expected_current_material_hash"),TEXT("expected_current_function_hash")},{
        {TEXT("journal_id"),MakeStringProperty(TEXT("Exact GUID from inspection."))},
        {TEXT("material_plan_id"),MakeStringProperty(TEXT("Approved matching MaterialAnalysis recovery plan."))},
        {TEXT("confirm_restore_baseline"),MakeBooleanProperty(TEXT("Must explicitly be true to restore the pending journal baseline."))},
        {TEXT("expected_material_package"),MakeStringProperty(TEXT("Exact material_package from fresh inspection."))},
        {TEXT("expected_function_package"),MakeStringProperty(TEXT("Exact function_package from fresh inspection."))},
        {TEXT("expected_state"),MakeStringProperty(TEXT("Exact pending state from fresh inspection."))},
        {TEXT("expected_current_material_hash"),MakeStringProperty(TEXT("Exact current_material_hash; empty if absent."))},
        {TEXT("expected_current_function_hash"),MakeStringProperty(TEXT("Exact current_function_hash; empty if absent."))}
    });
    RecoverExtractionTool.Execute.BindRaw(this,&FVFXForgeMaterialToolset::RecoverMaterialFunctionExtraction);
    Definitions.Add(MoveTemp(RecoverExtractionTool));
	ArrangeTool.ToolsetName = MaterialToolsetName;
	ArrangeTool.Name = TEXT("stage_arrange_material_graph");
	ArrangeTool.Description = TEXT("LEGACY position-only arrangement; NOT the default for 'clean graph'. Prefer stage_clean_material_graph for organized branches and named shared signals. This tool only computes moves, preserves comment lanes, compares bounded geometric candidates and reports residual crossings. Does not create groups/reroutes or move the Material root. Use only when the user explicitly wants unchanged topology and positional spacing.");
	ArrangeTool.InputSchema = MakeSchema(
		{ TEXT("edit_session_id") },
		{
			{ TEXT("edit_session_id"), MakeStringProperty(TEXT("Opaque material edit session ID; the session's Material is arranged as currently committed.")) },
			{ TEXT("collapse_previews"), MakeBooleanProperty(TEXT("Hide preview thumbnails and colour swatches so large nodes shrink. Default true.")) },
			{ TEXT("column_gap"), MakeIntegerProperty(TEXT("Horizontal gap between columns. Default 90."), 0) },
			{ TEXT("row_gap"), MakeIntegerProperty(TEXT("Vertical gap between nodes in a column. Default 36."), 0) },
			{ TEXT("lane_gap"), MakeIntegerProperty(TEXT("Gap between comment lanes. Default 120."), 0) },
		});
	ArrangeTool.Execute.BindRaw(this, &FVFXForgeMaterialToolset::StageArrangeMaterialGraph);
	Definitions.Add(MoveTemp(ArrangeTool));

	FVFXForgeToolDefinition DescribeFunctionTool;
	DescribeFunctionTool.ToolsetName = MaterialToolsetName;
	DescribeFunctionTool.Name = TEXT("describe_material_function");
	DescribeFunctionTool.Description = TEXT("Read-only: lists a Material Function's input pins (target_input_name for stage_connect_expressions) and output pins (output_index), with the function description, so it can be staged as a MaterialFunctionCall.");
	DescribeFunctionTool.InputSchema = MakeSchema(
		{ TEXT("function_path") },
		{ { TEXT("function_path"), MakeStringProperty(TEXT("Material Function object path under /Engine/Functions/ or /Game/.")) } });
	DescribeFunctionTool.Execute.BindRaw(this, &FVFXForgeMaterialToolset::DescribeMaterialFunction);
	Definitions.Add(MoveTemp(DescribeFunctionTool));

	FVFXForgeToolDefinition ShaderStatsTool;
	ShaderStatsTool.ToolsetName = MaterialToolsetName;
	ShaderStatsTool.Name = TEXT("get_material_shader_stats");
	ShaderStatsTool.Description = TEXT("Read-only: compiles a Material or Material Instance for the editor shader platform and reports pixel/vertex instruction counts, samplers, texture samples, interpolators, compile errors, and each sampled texture's compression, filter, sRGB, mips, address mode, size and resident memory. Instruction counts are the Material Editor Stats proxy, not a GPU timing.");
	ShaderStatsTool.InputSchema = MakeSchema(
		{ TEXT("asset_path") },
		{ { TEXT("asset_path"), MakeStringProperty(TEXT("Unreal object path of a UMaterial or UMaterialInstance.")) } });
	ShaderStatsTool.Execute.BindRaw(this, &FVFXForgeMaterialToolset::GetMaterialShaderStats);
	Definitions.Add(MoveTemp(ShaderStatsTool));

	FVFXForgeToolDefinition ValidateTool;
	ValidateTool.ToolsetName = MaterialToolsetName;
	ValidateTool.Name = TEXT("validate_material_edit");
	ValidateTool.Description = TEXT("Validates a staged Material edit plan without modifying, compiling, or saving the asset.");
	ValidateTool.InputSchema = SessionIdSchema;
	ValidateTool.Execute.BindRaw(this, &FVFXForgeMaterialToolset::ValidateMaterialEdit);
	Definitions.Add(MoveTemp(ValidateTool));

	FVFXForgeToolDefinition CommitTool;
	CommitTool.ToolsetName = MaterialToolsetName;
	CommitTool.Name = TEXT("commit_material_edit");
	CommitTool.Description = TEXT("Transactionally applies a valid allowlisted Material edit plan to writable /Game/ UMaterial. Content edits trigger branch-aware arrangement; non-overlapping layout-only coordinates are preserved. Unresolved estimated overlaps and visible cycles refuse with rollback. Inspect layout_gate.layout_checks_passed and after_audit numeric metrics before accepting layout; success/clean do not certify readability or appearance. screenshot_required=false. Success requires a connected output and completed compile; failures roll back.");
	CommitTool.InputSchema = CommitSchema;
	CommitTool.Execute.BindRaw(this, &FVFXForgeMaterialToolset::CommitMaterialEdit);
	Definitions.Add(MoveTemp(CommitTool));

	// Bind and register all tools
	for (const FVFXForgeToolDefinition& Definition : Definitions)
	{
		FString Error;
		if (!Registry.RegisterTool(Definition, Error))
		{
			UE_LOG(LogTemp, Error, TEXT("Forge failed to register Material.%s: %s"), *Definition.Name, *Error);
		}
	}
}

bool FVFXForgeMaterialToolset::CreateMaterial(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureGameThread(OutResult))
	{
		return false;
	}

	FString DestinationPath;
	if (!ReadRequiredString(Input, TEXT("asset_path"), DestinationPath, OutResult))
	{
		return false;
	}

	// Resolve package name and asset name from the supplied path.
	// Accept both "/Game/VFX/M_Water" and "/Game/VFX/M_Water.M_Water".
	FString PackageName;
	FString AssetName;
	int32 ObjectDelimiter = INDEX_NONE;
	if (DestinationPath.FindLastChar(TCHAR('.'), ObjectDelimiter))
	{
		PackageName = DestinationPath.Left(ObjectDelimiter);
		AssetName   = DestinationPath.Mid(ObjectDelimiter + 1);
		if (AssetName != FPackageName::GetLongPackageAssetName(PackageName))
		{
			OutResult = MakeMaterialToolError(
				TEXT("INVALID_ARGUMENT"),
				TEXT("asset_path object name must match its long package asset name."));
			return false;
		}
	}
	else
	{
		PackageName = DestinationPath;
		AssetName   = FPackageName::GetLongPackageAssetName(PackageName);
	}

	if (!PackageName.StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive)
		|| !FPackageName::IsValidLongPackageName(PackageName)
		|| AssetName.IsEmpty()
		|| !FName::IsValidXName(AssetName, FString(INVALID_OBJECTNAME_CHARACTERS)))
	{
		OutResult = MakeMaterialToolError(
			TEXT("TARGET_NOT_PROJECT_ASSET"),
			TEXT("asset_path must be a valid /Game/ long package path."));
		return false;
	}

	const FString AssetObjectPath = FString::Printf(TEXT("%s.%s"), *PackageName, *AssetName);

	// Reject if the package already exists — avoids silently overwriting work.
	UPackage* ExistingPackage = FindPackage(nullptr, *PackageName);
	if (FPackageName::DoesPackageExist(PackageName)
		|| (ExistingPackage && FindObject<UObject>(ExistingPackage, *AssetName)))
	{
		OutResult = MakeMaterialToolError(
			TEXT("ASSET_ALREADY_EXISTS"),
			FString::Printf(TEXT("Destination package already exists: %s. Use begin_material_edit to edit it, or choose a different path."), *PackageName));
		return false;
	}

	bool bSaveAsset = false;
	if (!Input.IsValid() || !Input->TryGetBoolField(TEXT("save_asset"), bSaveAsset))
	{
		OutResult = MakeMaterialToolError(TEXT("INVALID_ARGUMENT"), TEXT("save_asset must be a required boolean."));
		return false;
	}

	// Create the UMaterial with a clean, empty expression collection.
	UPackage* Package = CreatePackage(*PackageName);
	const bool bPackageWasDirty = Package->IsDirty();
	UMaterial* Material = NewObject<UMaterial>(Package, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
	if (!Material)
	{
		OutResult = MakeMaterialToolError(TEXT("CREATE_FAILED"), TEXT("UMaterial could not be created."));
		return false;
	}

	Material->Modify();

	// Every failure path after NewObject() must leave the package slot clean, otherwise a
	// half-created Material lingers in memory under the requested name and the next
	// create_material call on the same path is refused with ASSET_ALREADY_EXISTS.
	// MarkAsGarbage() alone leaves the object parented to the package, so FindObject() still
	// resolves the name. Rename it into the transient package first to actually vacate the slot.
	auto DiscardCreatedMaterial = [Material, Package, bPackageWasDirty]()
	{
		FAssetRegistryModule::AssetDeleted(Material);
		Material->ClearFlags(RF_Public | RF_Standalone);
		Material->Rename(nullptr, GetTransientPackage(),
			REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
		Material->MarkAsGarbage();
		Package->SetDirtyFlag(bPackageWasDirty);
	};

	// Apply optional material base properties so VFX materials can be fully
	// configured at creation time without needing Python.
	FString BlendModeStr;
	if (Input.IsValid() && Input->TryGetStringField(TEXT("blend_mode"), BlendModeStr) && !BlendModeStr.IsEmpty())
	{
		EBlendMode FoundBlendMode = BLEND_Opaque;
		if (!FVFXForgeMaterialOperationModel::ResolveBlendMode(BlendModeStr, FoundBlendMode))
		{
			OutResult = MakeMaterialToolError(TEXT("INVALID_ARGUMENT"),
				FString::Printf(TEXT("Unknown blend_mode: %s."), *BlendModeStr));
			DiscardCreatedMaterial();
			return false;
		}
		Material->BlendMode = FoundBlendMode;
	}

	FString ShadingModelStr;
	if (Input.IsValid() && Input->TryGetStringField(TEXT("shading_model"), ShadingModelStr) && !ShadingModelStr.IsEmpty())
	{
		EMaterialShadingModel FoundShadingModel = MSM_DefaultLit;
		if (!FVFXForgeMaterialOperationModel::ResolveShadingModel(ShadingModelStr, FoundShadingModel))
		{
			OutResult = MakeMaterialToolError(TEXT("INVALID_ARGUMENT"),
				FString::Printf(TEXT("Unknown shading_model: %s."), *ShadingModelStr));
			DiscardCreatedMaterial();
			return false;
		}
		Material->SetShadingModel(FoundShadingModel);
	}

	bool bTwoSided = false;
	if (Input.IsValid() && Input->HasField(TEXT("two_sided")))
	{
		if (!Input->TryGetBoolField(TEXT("two_sided"), bTwoSided))
		{
			OutResult = MakeMaterialToolError(TEXT("INVALID_ARGUMENT"), TEXT("two_sided must be a boolean."));
			DiscardCreatedMaterial();
			return false;
		}
		Material->TwoSided = bTwoSided ? 1 : 0;
	}

	auto ReadOptionalUsageFlag = [&Input, &OutResult](const TCHAR* FieldName, bool& OutValue)
	{
		OutValue = false;
		if (!Input.IsValid() || !Input->HasField(FieldName))
		{
			return true;
		}
		const TSharedPtr<FJsonValue> FieldValue = Input->TryGetField(FieldName);
		if (!FieldValue.IsValid() || FieldValue->Type != EJson::Boolean
			|| !FieldValue->TryGetBool(OutValue))
		{
			OutResult = MakeMaterialToolError(
				TEXT("INVALID_ARGUMENT"),
				FString::Printf(TEXT("%s must be a boolean."), FieldName));
			return false;
		}
		return true;
	};

	bool bUsedWithNiagaraSprites = false;
	bool bUsedWithNiagaraRibbons = false;
	bool bUsedWithNiagaraMeshParticles = false;
	if (!ReadOptionalUsageFlag(TEXT("used_with_niagara_sprites"), bUsedWithNiagaraSprites)
		|| !ReadOptionalUsageFlag(TEXT("used_with_niagara_ribbons"), bUsedWithNiagaraRibbons)
		|| !ReadOptionalUsageFlag(TEXT("used_with_niagara_mesh_particles"), bUsedWithNiagaraMeshParticles))
	{
		DiscardCreatedMaterial();
		return false;
	}
	Material->SetUsageByFlag(MATUSAGE_NiagaraSprites, bUsedWithNiagaraSprites);
	Material->SetUsageByFlag(MATUSAGE_NiagaraRibbons, bUsedWithNiagaraRibbons);
	Material->SetUsageByFlag(MATUSAGE_NiagaraMeshParticles, bUsedWithNiagaraMeshParticles);

	Material->PostEditChange();
	FAssetRegistryModule::AssetCreated(Material);

	bool bSaved = false;
	if (bSaveAsset)
	{
		bSaved = UEditorLoadingAndSavingUtils::SavePackages({ Package }, false);
		if (!bSaved)
		{
			// Roll back the asset creation so the package slot remains clean.
			DiscardCreatedMaterial();
			OutResult = MakeMaterialToolError(
				TEXT("SAVE_FAILED"),
				TEXT("Material creation was rolled back because its package could not be saved."));
			return false;
		}
	}

	// Immediately open a staging edit session so the caller can begin staging
	// expressions in the same workflow step without a second round-trip.
	// A session failure past this point deliberately keeps the Material: it is already valid, so the
	// caller is told to open a session manually. Report the path and save state on those errors too,
	// otherwise the suggested recovery has no asset to name.
	auto SessionError = [&OutResult, &AssetObjectPath, bSaved](const FString& Code, const FString& Message)
	{
		OutResult = MakeMaterialToolError(Code, Message);
		OutResult->SetStringField(TEXT("asset_path"), AssetObjectPath);
		OutResult->SetBoolField(TEXT("material_created"), true);
		OutResult->SetBoolField(TEXT("saved"), bSaved);
	};

	FString SessionId;
	const FString BaselineFingerprint = FVFXForgeMaterialInspection::BuildGraphFingerprint(*Material);
	if (BaselineFingerprint.IsEmpty())
	{
		SessionError(
			TEXT("EDIT_SESSION_CREATE_FAILED"),
			TEXT("Material was created but its graph baseline could not be captured. Use begin_material_edit to open a session manually."));
		return false;
	}
	if (!SessionStore.Create(Material->GetPathName(), BaselineFingerprint, SessionId))
	{
		SessionError(
			TEXT("EDIT_SESSION_LIMIT_REACHED"),
			FString::Printf(
				TEXT("Material was created but no edit session could be opened (at most %d active). Cancel an existing session and call begin_material_edit."),
				FVFXForgeMaterialEditSessionStore::MaxSessions));
		return false;
	}
	FVFXForgeMaterialEditSession Session;
	if (!ensure(SessionStore.Get(SessionId, Session)))
	{
		SessionError(
			TEXT("EDIT_SESSION_CREATE_FAILED"),
			TEXT("Material was created but the staging session could not be retrieved."));
		return false;
	}

	// Return both the asset identity and the session handle.
	OutResult = MakeSessionObject(Session);
	OutResult->SetStringField(TEXT("asset_path"), AssetObjectPath);
	OutResult->SetStringField(TEXT("blend_mode"), BlendModeStr.IsEmpty() ? TEXT("Opaque") : BlendModeStr);
	OutResult->SetStringField(TEXT("shading_model"), ShadingModelStr.IsEmpty() ? TEXT("DefaultLit") : ShadingModelStr);
	OutResult->SetBoolField(TEXT("two_sided"), bTwoSided);
	OutResult->SetBoolField(TEXT("used_with_niagara_sprites"), bUsedWithNiagaraSprites);
	OutResult->SetBoolField(TEXT("used_with_niagara_ribbons"), bUsedWithNiagaraRibbons);
	OutResult->SetBoolField(TEXT("used_with_niagara_mesh_particles"), bUsedWithNiagaraMeshParticles);
	OutResult->SetBoolField(TEXT("saved"), bSaved);
	OutResult->SetBoolField(TEXT("package_dirty"), Package->IsDirty());
	return true;
}

bool FVFXForgeMaterialToolset::InspectMaterial(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureGameThread(OutResult))
	{
		return false;
	}

	FString AssetPath;
	if (!ReadRequiredString(Input, TEXT("asset_path"), AssetPath, OutResult))
	{
		return false;
	}

	int32 MaxNodes = FVFXForgeMaterialInspection::DefaultMaxNodes;
	if (Input->HasField(TEXT("max_nodes")))
	{
		double RequestedMaxNodes = 0.0;
		if (!Input->TryGetNumberField(TEXT("max_nodes"), RequestedMaxNodes)
			|| !FMath::IsFinite(RequestedMaxNodes)
			|| RequestedMaxNodes < 1.0
			|| FMath::FloorToDouble(RequestedMaxNodes) != RequestedMaxNodes)
		{
			OutResult = MakeMaterialToolError(TEXT("INVALID_ARGUMENT"), TEXT("max_nodes must be a positive integer."));
			return false;
		}
		MaxNodes = RequestedMaxNodes >= static_cast<double>(FVFXForgeMaterialInspection::HardMaxNodes)
			? FVFXForgeMaterialInspection::HardMaxNodes
			: FMath::FloorToInt(RequestedMaxNodes);
	}

	FVFXForgeMaterialInspection::FInspectOptions Options;
	Options.MaxNodes = MaxNodes;
	if (Input->HasField(TEXT("offset"))
		&& !ReadRequiredInt32(Input, TEXT("offset"), Options.Offset, OutResult, /*bNonNegative=*/true))
	{
		return false;
	}
	if (Input->HasField(TEXT("node_handles")))
	{
		const TArray<TSharedPtr<FJsonValue>>* HandleValues = nullptr;
		if (!Input->TryGetArrayField(TEXT("node_handles"), HandleValues) || !HandleValues
			|| HandleValues->Num() > FVFXForgeMaterialInspection::HardMaxNodes)
		{
			OutResult = MakeMaterialToolError(
				TEXT("INVALID_ARGUMENT"),
				FString::Printf(TEXT("node_handles must be an array of at most %d strings."), FVFXForgeMaterialInspection::HardMaxNodes));
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Value : *HandleValues)
		{
			FString Handle;
			if (!Value.IsValid() || !Value->TryGetString(Handle) || Handle.IsEmpty())
			{
				OutResult = MakeMaterialToolError(TEXT("INVALID_ARGUMENT"), TEXT("node_handles entries must be non-empty strings."));
				return false;
			}
			Options.NodeHandles.AddUnique(Handle);
		}
	}

	return FVFXForgeMaterialInspection::Inspect(AssetPath, Options, OutResult);
}

bool FVFXForgeMaterialToolset::GetMaterialEditorContext(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureGameThread(OutResult))
	{
		return false;
	}

	FString AssetPathFilter;
	if (Input.IsValid() && Input->HasField(TEXT("asset_path"))
		&& !ReadRequiredString(Input, TEXT("asset_path"), AssetPathFilter, OutResult))
	{
		return false;
	}
	return FVFXForgeMaterialMentorOperations::GetEditorContext(AssetPathFilter, OutResult);
}

bool FVFXForgeMaterialToolset::InspectMaterialRegion(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureGameThread(OutResult))
	{
		return false;
	}

	FString AssetPath;
	FString CommentHandle;
	if (!ReadRequiredString(Input, TEXT("asset_path"), AssetPath, OutResult)
		|| !ReadRequiredString(Input, TEXT("comment_handle"), CommentHandle, OutResult))
	{
		return false;
	}

	int32 MaxNodes = FVFXForgeMaterialMentorOperations::DefaultMaxNodes;
	if (!ReadOptionalBoundedPositiveInt32(
		Input,
		TEXT("max_nodes"),
		FVFXForgeMaterialMentorOperations::DefaultMaxNodes,
		FVFXForgeMaterialMentorOperations::HardMaxNodes,
		MaxNodes,
		OutResult))
	{
		return false;
	}
	return FVFXForgeMaterialMentorOperations::InspectRegion(AssetPath, CommentHandle, MaxNodes, OutResult);
}

bool FVFXForgeMaterialToolset::TraceMaterialFlow(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureGameThread(OutResult))
	{
		return false;
	}

	FString AssetPath;
	FString StartRef;
	FString Direction;
	if (!ReadRequiredString(Input, TEXT("asset_path"), AssetPath, OutResult)
		|| !ReadRequiredString(Input, TEXT("start_ref"), StartRef, OutResult)
		|| !ReadRequiredString(Input, TEXT("direction"), Direction, OutResult))
	{
		return false;
	}

	int32 MaxDepth = FVFXForgeMaterialMentorOperations::DefaultMaxDepth;
	int32 MaxNodes = FVFXForgeMaterialMentorOperations::DefaultMaxNodes;
	if (!ReadOptionalBoundedPositiveInt32(
		Input,
		TEXT("max_depth"),
		FVFXForgeMaterialMentorOperations::DefaultMaxDepth,
		FVFXForgeMaterialMentorOperations::HardMaxDepth,
		MaxDepth,
		OutResult)
		|| !ReadOptionalBoundedPositiveInt32(
			Input,
			TEXT("max_nodes"),
			FVFXForgeMaterialMentorOperations::DefaultMaxNodes,
			FVFXForgeMaterialMentorOperations::HardMaxNodes,
			MaxNodes,
			OutResult))
	{
		return false;
	}
	return FVFXForgeMaterialMentorOperations::TraceFlow(AssetPath, StartRef, Direction, MaxDepth, MaxNodes, OutResult);
}

bool FVFXForgeMaterialToolset::BeginMaterialEdit(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureGameThread(OutResult))
	{
		return false;
	}

	FString AssetPath;
	if (!ReadRequiredString(Input, TEXT("asset_path"), AssetPath, OutResult))
	{
		return false;
	}

	FString ErrorCode;
	FString ErrorMessage;
	UMaterial* Material = FVFXForgeMaterialInspection::LoadMaterial(AssetPath, ErrorCode, ErrorMessage);
	if (!Material)
	{
		OutResult = MakeMaterialToolError(ErrorCode, ErrorMessage);
		return false;
	}

	FString SessionId;
	const FString BaselineFingerprint = FVFXForgeMaterialInspection::BuildGraphFingerprint(*Material);
	if (BaselineFingerprint.IsEmpty())
	{
		OutResult = MakeMaterialToolError(TEXT("EDIT_SESSION_CREATE_FAILED"), TEXT("The Material graph baseline could not be captured on the game thread."));
		return false;
	}
	if (!SessionStore.Create(Material->GetPathName(), BaselineFingerprint, SessionId))
	{
		OutResult = MakeMaterialToolError(
			TEXT("EDIT_SESSION_LIMIT_REACHED"),
			FString::Printf(
				TEXT("At most %d material edit sessions may be active. Cancel an existing session before creating another."),
				FVFXForgeMaterialEditSessionStore::MaxSessions));
		return false;
	}
	FVFXForgeMaterialEditSession Session;
	if (!ensure(SessionStore.Get(SessionId, Session)))
	{
		OutResult = MakeMaterialToolError(TEXT("EDIT_SESSION_CREATE_FAILED"), TEXT("The material edit session could not be retrieved after creation."));
		return false;
	}
	OutResult = MakeSessionObject(Session);
	return true;
}

bool FVFXForgeMaterialToolset::GetMaterialEdit(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureGameThread(OutResult))
	{
		return false;
	}

	FString SessionId;
	if (!ReadRequiredString(Input, TEXT("edit_session_id"), SessionId, OutResult))
	{
		return false;
	}

	FVFXForgeMaterialEditSession Session;
	if (!SessionStore.Get(SessionId, Session))
	{
		OutResult = MakeMaterialToolError(TEXT("EDIT_SESSION_NOT_FOUND"), TEXT("The edit session is unknown, stale, or has been cancelled."));
		return false;
	}

	OutResult = MakeSessionObject(Session);
	return true;
}

bool FVFXForgeMaterialToolset::CancelMaterialEdit(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureGameThread(OutResult))
	{
		return false;
	}

	FString SessionId;
	if (!ReadRequiredString(Input, TEXT("edit_session_id"), SessionId, OutResult))
	{
		return false;
	}

	FVFXForgeMaterialEditSession Session;
	if (!SessionStore.Cancel(SessionId, Session))
	{
		OutResult = MakeMaterialToolError(TEXT("EDIT_SESSION_NOT_FOUND"), TEXT("The edit session is unknown, stale, or has already been cancelled."));
		return false;
	}

	OutResult = MakeSessionObject(Session);
	OutResult->SetBoolField(TEXT("cancelled"), true);
	return true;
}

bool FVFXForgeMaterialToolset::StageAddExpression(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureGameThread(OutResult))
	{
		return false;
	}

	FVFXForgeMaterialEditSession Session;
	if (!GetExistingSession(SessionStore, Input, Session, OutResult))
	{
		return false;
	}

	FVFXForgeMaterialStagedOperation Operation;
	Operation.Type = EVFXForgeMaterialStagedOperationType::AddExpression;
	if (!ReadRequiredString(Input, TEXT("node_alias"), Operation.NodeAlias, OutResult)
		|| !ReadRequiredString(Input, TEXT("expression_type"), Operation.ExpressionType, OutResult)
		|| !ReadRequiredInt32(Input, TEXT("editor_x"), Operation.EditorX, OutResult)
		|| !ReadRequiredInt32(Input, TEXT("editor_y"), Operation.EditorY, OutResult)
		|| !ReadRequiredObject(Input, TEXT("properties"), Operation.Properties, OutResult))
	{
		return false;
	}
	if (!FVFXForgeMaterialOperationModel::IsValidNodeAlias(Operation.NodeAlias))
	{
		OutResult = MakeMaterialToolError(TEXT("INVALID_NODE_ALIAS"), TEXT("node_alias must match [A-Za-z_][A-Za-z0-9_]{0,63}."));
		return false;
	}
	for (const FVFXForgeMaterialStagedOperation& ExistingOperation : Session.StagedOperations)
	{
		if (ExistingOperation.Type == EVFXForgeMaterialStagedOperationType::AddExpression && ExistingOperation.NodeAlias == Operation.NodeAlias)
		{
			OutResult = MakeMaterialToolError(TEXT("DUPLICATE_NODE_ALIAS"), TEXT("node_alias must be unique in an edit session."));
			return false;
		}
	}
	FString PropertyError;
	if (!FVFXForgeMaterialOperationModel::ValidateExpressionProperties(Operation.ExpressionType, Operation.Properties, PropertyError))
	{
		OutResult = MakeMaterialToolError(TEXT("INVALID_EXPRESSION_PROPERTIES"), PropertyError);
		return false;
	}

	FString StoreError;
	if (!SessionStore.AddOperation(Session.Id, Operation, StoreError))
	{
		OutResult = MakeMaterialToolError(
			StoreError,
			StoreError == TEXT("OPERATION_LIMIT_REACHED")
				? FString::Printf(TEXT("A material edit session may contain at most %d staged operations."), FVFXForgeMaterialEditSessionStore::MaxOperationsPerSession)
				: TEXT("The edit session is unknown, stale, or has been cancelled."));
		return false;
	}

	SessionStore.Get(Session.Id, Session);
	OutResult = MakeSessionObject(Session);
	return true;
}

bool FVFXForgeMaterialToolset::StageConnectExpressions(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureGameThread(OutResult))
	{
		return false;
	}

	FVFXForgeMaterialEditSession Session;
	if (!GetExistingSession(SessionStore, Input, Session, OutResult))
	{
		return false;
	}

	FVFXForgeMaterialStagedOperation Operation;
	Operation.Type = EVFXForgeMaterialStagedOperationType::ConnectExpressions;
	if (!ReadRequiredString(Input, TEXT("source_ref"), Operation.SourceRef, OutResult)
		|| !ReadRequiredInt32(Input, TEXT("output_index"), Operation.OutputIndex, OutResult, true)
		|| !ReadRequiredString(Input, TEXT("target_ref"), Operation.TargetRef, OutResult)
		|| !ReadRequiredString(Input, TEXT("target_input_name"), Operation.TargetInputName, OutResult))
	{
		return false;
	}
	if (!FVFXForgeMaterialOperationModel::IsValidExpressionRef(Operation.SourceRef)
		|| !FVFXForgeMaterialOperationModel::IsValidExpressionRef(Operation.TargetRef))
	{
		OutResult = MakeMaterialToolError(TEXT("INVALID_EXPRESSION_REF"), TEXT("source_ref and target_ref must be alias:<name> or material-expression:<GUID>."));
		return false;
	}

	FString StoreError;
	if (!SessionStore.AddOperation(Session.Id, Operation, StoreError))
	{
		OutResult = MakeMaterialToolError(StoreError, TEXT("The edit session cannot accept another staged operation."));
		return false;
	}
	SessionStore.Get(Session.Id, Session);
	OutResult = MakeSessionObject(Session);
	return true;
}

bool FVFXForgeMaterialToolset::AppendStagedOperation(
	const FVFXForgeMaterialEditSession& Session,
	const FVFXForgeMaterialStagedOperation& Operation,
	TSharedPtr<FJsonObject>& OutResult) const
{
	FString StoreError;
	if (!SessionStore.AddOperation(Session.Id, Operation, StoreError))
	{
		OutResult = MakeMaterialToolError(StoreError, TEXT("The edit session cannot accept another staged operation."));
		return false;
	}
	FVFXForgeMaterialEditSession Updated;
	SessionStore.Get(Session.Id, Updated);
	OutResult = MakeSessionObject(Updated);
	return true;
}

bool FVFXForgeMaterialToolset::StageDeleteExpression(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	FVFXForgeMaterialEditSession Session;
	if (!EnsureGameThread(OutResult) || !GetExistingSession(SessionStore, Input, Session, OutResult))
	{
		return false;
	}
	FVFXForgeMaterialStagedOperation Operation;
	Operation.Type = EVFXForgeMaterialStagedOperationType::DeleteExpression;
	if (!ReadRequiredString(Input, TEXT("target_ref"), Operation.TargetRef, OutResult))
	{
		return false;
	}
	if (!Operation.TargetRef.StartsWith(TEXT("material-expression:")) || !FVFXForgeMaterialOperationModel::IsValidExpressionRef(Operation.TargetRef))
	{
		OutResult = MakeMaterialToolError(TEXT("INVALID_EXPRESSION_REF"), TEXT("target_ref must be the material-expression:<GUID> of an existing node or comment."));
		return false;
	}
	return AppendStagedOperation(Session, Operation, OutResult);
}

bool FVFXForgeMaterialToolset::StageDisconnectInput(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	FVFXForgeMaterialEditSession Session;
	if (!EnsureGameThread(OutResult) || !GetExistingSession(SessionStore, Input, Session, OutResult))
	{
		return false;
	}
	FVFXForgeMaterialStagedOperation Operation;
	Operation.Type = EVFXForgeMaterialStagedOperationType::DisconnectInput;
	Input->TryGetStringField(TEXT("target_ref"), Operation.TargetRef);
	Input->TryGetStringField(TEXT("target_input_name"), Operation.TargetInputName);
	Input->TryGetStringField(TEXT("material_input"), Operation.MaterialInput);
	const bool bPin = !Operation.TargetRef.IsEmpty() || !Operation.TargetInputName.IsEmpty();
	const bool bOutput = !Operation.MaterialInput.IsEmpty();
	if (bPin == bOutput || (bPin && (Operation.TargetRef.IsEmpty() || Operation.TargetInputName.IsEmpty())))
	{
		OutResult = MakeMaterialToolError(TEXT("INVALID_ARGUMENT"), TEXT("Give either target_ref with target_input_name, or material_input."));
		return false;
	}
	if (bOutput && !FVFXForgeMaterialOperationModel::IsAllowedMaterialInput(Operation.MaterialInput))
	{
		OutResult = MakeMaterialToolError(TEXT("INVALID_MATERIAL_INPUT"), FString::Printf(TEXT("material_input must be one of: %s."), *FString::Join(FVFXForgeMaterialOperationModel::GetAllowedMaterialInputs(), TEXT(", "))));
		return false;
	}
	if (bPin && !FVFXForgeMaterialOperationModel::IsValidExpressionRef(Operation.TargetRef))
	{
		OutResult = MakeMaterialToolError(TEXT("INVALID_EXPRESSION_REF"), TEXT("target_ref must be material-expression:<GUID>."));
		return false;
	}
	return AppendStagedOperation(Session, Operation, OutResult);
}

bool FVFXForgeMaterialToolset::StageSetExpressionProperties(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	FVFXForgeMaterialEditSession Session;
	if (!EnsureGameThread(OutResult) || !GetExistingSession(SessionStore, Input, Session, OutResult))
	{
		return false;
	}
	FVFXForgeMaterialStagedOperation Operation;
	Operation.Type = EVFXForgeMaterialStagedOperationType::SetExpressionProperties;
	if (!ReadRequiredString(Input, TEXT("target_ref"), Operation.TargetRef, OutResult)
		|| !ReadRequiredObject(Input, TEXT("properties"), Operation.Properties, OutResult))
	{
		return false;
	}
	if (!Operation.TargetRef.StartsWith(TEXT("material-expression:")) || !FVFXForgeMaterialOperationModel::IsValidExpressionRef(Operation.TargetRef))
	{
		OutResult = MakeMaterialToolError(TEXT("INVALID_EXPRESSION_REF"), TEXT("target_ref must be the material-expression:<GUID> of an existing node; set a staged node's values in stage_add_expression."));
		return false;
	}
	// The property shape depends on the node's class, which only validate_material_edit can resolve
	// against the live graph; staging accepts any object and validation reports precise errors.
	return AppendStagedOperation(Session, Operation, OutResult);
}

bool FVFXForgeMaterialToolset::StageSetMaterialProperties(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	FVFXForgeMaterialEditSession Session;
	if (!EnsureGameThread(OutResult) || !GetExistingSession(SessionStore, Input, Session, OutResult))
	{
		return false;
	}
	for (const FVFXForgeMaterialStagedOperation& Existing : Session.StagedOperations)
	{
		if (Existing.Type == EVFXForgeMaterialStagedOperationType::SetMaterialProperties)
		{
			OutResult = MakeMaterialToolError(TEXT("DUPLICATE_MATERIAL_PROPERTIES"), TEXT("This session already stages Material settings; cancel and restage them together in one call."));
			return false;
		}
	}
	FVFXForgeMaterialStagedOperation Operation;
	Operation.Type = EVFXForgeMaterialStagedOperationType::SetMaterialProperties;
	Operation.Properties = MakeShared<FJsonObject>();
	for (const TCHAR* Field : { TEXT("blend_mode"), TEXT("shading_model"), TEXT("two_sided"), TEXT("opacity_mask_clip_value"), TEXT("move_opacity_pin") })
	{
		if (const TSharedPtr<FJsonValue> Value = Input->TryGetField(Field))
		{
			Operation.Properties->SetField(Field, Value);
		}
	}
	FString Error;
	if (!FVFXForgeMaterialOperationModel::ValidateMaterialProperties(Operation.Properties, Error))
	{
		OutResult = MakeMaterialToolError(TEXT("INVALID_MATERIAL_PROPERTIES"), Error);
		return false;
	}
	return AppendStagedOperation(Session, Operation, OutResult);
}

bool FVFXForgeMaterialToolset::StageMoveExpression(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	FVFXForgeMaterialEditSession Session;
	if (!EnsureGameThread(OutResult) || !GetExistingSession(SessionStore, Input, Session, OutResult))
	{
		return false;
	}
	FVFXForgeMaterialStagedOperation Operation;
	Operation.Type = EVFXForgeMaterialStagedOperationType::MoveExpression;
	if (!ReadRequiredString(Input, TEXT("target_ref"), Operation.TargetRef, OutResult)
		|| !ReadRequiredInt32(Input, TEXT("editor_x"), Operation.EditorX, OutResult)
		|| !ReadRequiredInt32(Input, TEXT("editor_y"), Operation.EditorY, OutResult))
	{
		return false;
	}
	if ((Input->HasField(TEXT("size_x")) && !ReadRequiredInt32(Input, TEXT("size_x"), Operation.SizeX, OutResult, true))
		|| (Input->HasField(TEXT("size_y")) && !ReadRequiredInt32(Input, TEXT("size_y"), Operation.SizeY, OutResult, true)))
	{
		return false;
	}
	if (!FVFXForgeMaterialOperationModel::IsValidExpressionRef(Operation.TargetRef))
	{
		OutResult = MakeMaterialToolError(TEXT("INVALID_EXPRESSION_REF"), TEXT("target_ref must be alias:<name> or material-expression:<GUID>."));
		return false;
	}
	bool bCollapse = false;
	if (Input->TryGetBoolField(TEXT("collapse_preview"), bCollapse))
	{
		Operation.CollapsePreview = bCollapse ? 1 : 0;
	}
	return AppendStagedOperation(Session, Operation, OutResult);
}

bool FVFXForgeMaterialToolset::AuditMaterialLayout(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	FString AssetPath;
	if (!EnsureGameThread(OutResult) || !ReadRequiredString(Input, TEXT("asset_path"), AssetPath, OutResult))
	{
		return false;
	}
	return FVFXForgeMaterialLayout::Audit(AssetPath, OutResult);
}

bool FVFXForgeMaterialToolset::StageCleanMaterialGraph(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	FVFXForgeMaterialEditSession Session;
	if (!EnsureGameThread(OutResult) || !GetExistingSession(SessionStore, Input, Session, OutResult)) return false;
	if (Session.bGraphCleanup || !Session.StagedOperations.IsEmpty())
	{
		OutResult = MakeMaterialToolError(TEXT("CLEANUP_REQUIRES_FRESH_SESSION"), TEXT("Finish or cancel content edits first; cleanup needs a fresh session.")); return false;
	}
	FString Code, Message;
	UMaterial* Material = FVFXForgeMaterialInspection::LoadMaterial(Session.TargetAssetPath, Code, Message);
	if (!Material) { OutResult = MakeMaterialToolError(Code, Message); return false; }
	if (FVFXForgeMaterialInspection::BuildGraphFingerprint(*Material) != Session.BaselineFingerprint)
	{
		OutResult = MakeMaterialToolError(TEXT("EDIT_CONFLICT"), TEXT("Material changed after the session began; no cleanup was staged.")); return false;
	}
	FVFXForgeMaterialCleanupPlan Plan;
	if (!FVFXForgeMaterialGraphCleanup::Plan(*Material, Plan, Message))
	{
		OutResult = MakeMaterialToolError(TEXT("CLEANUP_PLAN_REFUSED"), Message);
		if (Plan.Report.IsValid()) OutResult->SetObjectField(TEXT("cleanup_plan"), Plan.Report);
		return false;
	}
	FVFXForgeMaterialEditSession Candidate = Session;
	Candidate.StagedOperations = Plan.Operations;
	TSharedPtr<FJsonObject> Validation;
	if (!FVFXForgeMaterialEditValidator::Validate(Candidate, Validation) || !Validation->GetBoolField(TEXT("valid")))
	{
		OutResult = MakeMaterialToolError(TEXT("CLEANUP_VALIDATION_FAILED"), TEXT("Generated cleanup operations failed the normal Material edit validator; nothing was staged."));
		if (Validation.IsValid()) OutResult->SetObjectField(TEXT("validation"), Validation);
		return false;
	}
	if (!SessionStore.SetCleanupPlan(Session.Id, Plan, Code)) { OutResult = MakeMaterialToolError(Code, TEXT("Cleanup could not be staged atomically.")); return false; }
	SessionStore.Get(Session.Id, Session);
	OutResult = MakeSessionObject(Session);
	return true;
}

bool FVFXForgeMaterialToolset::StageArrangeMaterialGraph(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	FVFXForgeMaterialEditSession Session;
	if (!EnsureGameThread(OutResult) || !GetExistingSession(SessionStore, Input, Session, OutResult))
	{
		return false;
	}
	FString Code, Message;
	UMaterial* Material = FVFXForgeMaterialInspection::LoadMaterial(Session.TargetAssetPath, Code, Message);
	if (!Material)
	{
		OutResult = MakeMaterialToolError(Code, Message);
		return false;
	}
	FVFXForgeLayoutOptions Options;
	Input->TryGetBoolField(TEXT("collapse_previews"), Options.bCollapsePreviews);
	double Number = 0.0;
	if (Input->TryGetNumberField(TEXT("column_gap"), Number)) Options.ColumnGap = FMath::Clamp(static_cast<int32>(Number), 0, 2000);
	if (Input->TryGetNumberField(TEXT("row_gap"), Number)) Options.RowGap = FMath::Clamp(static_cast<int32>(Number), 0, 2000);
	if (Input->TryGetNumberField(TEXT("lane_gap"), Number)) Options.LaneGap = FMath::Clamp(static_cast<int32>(Number), 0, 4000);

	TArray<FVFXForgeLayoutMove> Moves;
	TSharedPtr<FJsonObject> Report;
	FVFXForgeMaterialLayout::ComputeArrangement(*Material, Options, Moves, Report);
	if (Report->GetNumberField(TEXT("cycle_blocked_nodes")) > 0)
	{
		OutResult = MakeMaterialToolError(TEXT("LAYOUT_CYCLE_UNSUPPORTED"), TEXT("Visible expression cycle prevents safe topological layout; no moves were staged."));
		OutResult->SetObjectField(TEXT("arrangement"), Report);
		return false;
	}
	const TSet<FString> Ambiguous = FVFXForgeMaterialInspection::CollectDuplicateHandles(*Material);
	// Validate the complete arrangement before staging any move; partial predictions are misleading.
	for (const FVFXForgeLayoutMove& Move : Moves)
	{
		if (!Move.Handle.StartsWith(TEXT("material-expression:")) || Ambiguous.Contains(Move.Handle))
		{
			OutResult = MakeMaterialToolError(TEXT("LAYOUT_AMBIGUOUS_HANDLE"), TEXT("Every layout node must have a unique persistent handle; no moves were staged."));
			return false;
		}
	}
	int32 Skipped = 0;
	for (const FVFXForgeLayoutMove& Move : Moves)
	{
		// Nodes without a unique GUID cannot be addressed by a staged move; they keep their position.
		if (!Move.Handle.StartsWith(TEXT("material-expression:")) || Ambiguous.Contains(Move.Handle))
		{
			++Skipped;
			continue;
		}
		FVFXForgeMaterialStagedOperation Operation;
		Operation.Type = EVFXForgeMaterialStagedOperationType::MoveExpression;
		Operation.TargetRef = Move.Handle;
		Operation.EditorX = Move.Position.X;
		Operation.EditorY = Move.Position.Y;
		Operation.SizeX = Move.Size.X;
		Operation.SizeY = Move.Size.Y;
		Operation.CollapsePreview = Move.CollapsePreview;
		FString StoreError;
		if (!SessionStore.AddOperation(Session.Id, Operation, StoreError))
		{
			OutResult = MakeMaterialToolError(StoreError, TEXT("The edit session cannot hold the arrangement; start a fresh session for layout."));
			return false;
		}
	}
	FVFXForgeMaterialEditSession Updated;
	SessionStore.Get(Session.Id, Updated);
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("edit_session_id"), Updated.Id);
	OutResult->SetNumberField(TEXT("staged_moves"), Moves.Num() - Skipped);
	OutResult->SetNumberField(TEXT("skipped_unaddressable_nodes"), Skipped);
	OutResult->SetNumberField(TEXT("staged_operation_count"), Updated.StagedOperations.Num());
	OutResult->SetObjectField(TEXT("arrangement"), Report);
	return true;
}

bool FVFXForgeMaterialToolset::StageAddComment(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	FVFXForgeMaterialEditSession Session;
	if (!EnsureGameThread(OutResult) || !GetExistingSession(SessionStore, Input, Session, OutResult))
	{
		return false;
	}
	FVFXForgeMaterialStagedOperation Operation;
	Operation.Type = EVFXForgeMaterialStagedOperationType::AddComment;
	FString Text;
	if (!ReadRequiredString(Input, TEXT("node_alias"), Operation.NodeAlias, OutResult)
		|| !ReadRequiredInt32(Input, TEXT("editor_x"), Operation.EditorX, OutResult)
		|| !ReadRequiredInt32(Input, TEXT("editor_y"), Operation.EditorY, OutResult)
		|| !ReadRequiredInt32(Input, TEXT("size_x"), Operation.SizeX, OutResult, true)
		|| !ReadRequiredInt32(Input, TEXT("size_y"), Operation.SizeY, OutResult, true)
		|| !ReadRequiredString(Input, TEXT("text"), Text, OutResult))
	{
		return false;
	}
	if (!FVFXForgeMaterialOperationModel::IsValidNodeAlias(Operation.NodeAlias))
	{
		OutResult = MakeMaterialToolError(TEXT("INVALID_NODE_ALIAS"), TEXT("node_alias must match [A-Za-z_][A-Za-z0-9_]{0,63}."));
		return false;
	}
	Operation.Properties = MakeShared<FJsonObject>();
	if (VFXForgeDisplayText::LooksCorrupted(Text))
	{
		OutResult = MakeMaterialToolError(TEXT("INVALID_DISPLAY_TEXT"), TEXT("Comment text contains corrupted Unicode. Resend the original Unicode text."));
		return false;
	}
	Operation.Properties->SetStringField(TEXT("text"), Text);
	const TSharedPtr<FJsonObject>* Color = nullptr;
	if (Input->TryGetObjectField(TEXT("color"), Color) && Color && Color->IsValid())
	{
		Operation.Properties->SetObjectField(TEXT("color"), *Color);
	}
	double FontSize = 0.0;
	if (Input->TryGetNumberField(TEXT("font_size"), FontSize))
	{
		Operation.Properties->SetNumberField(TEXT("font_size"), FontSize);
	}
	return AppendStagedOperation(Session, Operation, OutResult);
}

bool FVFXForgeMaterialToolset::StageBatchMaterialGraph(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureGameThread(OutResult))
	{
		return false;
	}

	if (!Input.IsValid())
	{
		OutResult = MakeMaterialToolError(TEXT("INVALID_ARGUMENT"), TEXT("Input must be a valid JSON object."));
		return false;
	}

	// 1. Measure canonical compact UTF-8 payload size (at most 512 KiB = 524288 bytes)
	FString CompactJson;
	TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&CompactJson);
	FJsonSerializer::Serialize(Input.ToSharedRef(), Writer);
	FTCHARToUTF8 Utf8Converter(*CompactJson);
	constexpr int32 MaxPayloadBytes = 512 * 1024;
	if (Utf8Converter.Length() > MaxPayloadBytes)
	{
		OutResult = MakeBatchToolError(
			TEXT("PAYLOAD_SIZE_LIMIT_EXCEEDED"),
			FString::Printf(
				TEXT("Batch tool body size of %d bytes exceeds the 512 KiB canonical compact UTF-8 limit (%d bytes)."),
				Utf8Converter.Length(),
				MaxPayloadBytes));
		return false;
	}

	// 2. Locate existing session
	FVFXForgeMaterialEditSession Session;
	if (!GetExistingSession(SessionStore, Input, Session, OutResult))
	{
		return false;
	}

	// 3. Check batch array caps
	constexpr int32 MaxExpressionsInBatch = 128;
	constexpr int32 MaxConnectionsInBatch = 256;
	constexpr int32 MaxOutputsInBatch = 32;
	constexpr int32 MaxCommentsInBatch = 32;

	const TArray<TSharedPtr<FJsonValue>>* ExpressionsArray = nullptr;
	if (Input->HasField(TEXT("expressions")))
	{
		if (!Input->TryGetArrayField(TEXT("expressions"), ExpressionsArray) || !ExpressionsArray)
		{
			OutResult = MakeBatchToolError(TEXT("INVALID_ARGUMENT"), TEXT("expressions must be an array of objects."), TEXT("expressions"));
			return false;
		}
		if (ExpressionsArray->Num() > MaxExpressionsInBatch)
		{
			OutResult = MakeBatchToolError(
				TEXT("EXPRESSION_LIMIT_EXCEEDED"),
				FString::Printf(TEXT("expressions array has %d items, exceeding batch limit of %d."), ExpressionsArray->Num(), MaxExpressionsInBatch),
				TEXT("expressions"));
			return false;
		}
	}

	const TArray<TSharedPtr<FJsonValue>>* ConnectionsArray = nullptr;
	if (Input->HasField(TEXT("connections")))
	{
		if (!Input->TryGetArrayField(TEXT("connections"), ConnectionsArray) || !ConnectionsArray)
		{
			OutResult = MakeBatchToolError(TEXT("INVALID_ARGUMENT"), TEXT("connections must be an array of objects."), TEXT("connections"));
			return false;
		}
		if (ConnectionsArray->Num() > MaxConnectionsInBatch)
		{
			OutResult = MakeBatchToolError(
				TEXT("CONNECTION_LIMIT_EXCEEDED"),
				FString::Printf(TEXT("connections array has %d items, exceeding batch limit of %d."), ConnectionsArray->Num(), MaxConnectionsInBatch),
				TEXT("connections"));
			return false;
		}
	}

	const TArray<TSharedPtr<FJsonValue>>* OutputsArray = nullptr;
	if (Input->HasField(TEXT("material_outputs")))
	{
		if (!Input->TryGetArrayField(TEXT("material_outputs"), OutputsArray) || !OutputsArray)
		{
			OutResult = MakeBatchToolError(TEXT("INVALID_ARGUMENT"), TEXT("material_outputs must be an array of objects."), TEXT("material_outputs"));
			return false;
		}
		if (OutputsArray->Num() > MaxOutputsInBatch)
		{
			OutResult = MakeBatchToolError(
				TEXT("MATERIAL_OUTPUT_LIMIT_EXCEEDED"),
				FString::Printf(TEXT("material_outputs array has %d items, exceeding batch limit of %d."), OutputsArray->Num(), MaxOutputsInBatch),
				TEXT("material_outputs"));
			return false;
		}
	}

	const TArray<TSharedPtr<FJsonValue>>* CommentsArray = nullptr;
	if (Input->HasField(TEXT("comments")))
	{
		if (!Input->TryGetArrayField(TEXT("comments"), CommentsArray) || !CommentsArray)
		{
			OutResult = MakeBatchToolError(TEXT("INVALID_ARGUMENT"), TEXT("comments must be an array of objects."), TEXT("comments"));
			return false;
		}
		if (CommentsArray->Num() > MaxCommentsInBatch)
		{
			OutResult = MakeBatchToolError(
				TEXT("COMMENT_LIMIT_EXCEEDED"),
				FString::Printf(TEXT("comments array has %d items, exceeding batch limit of %d."), CommentsArray->Num(), MaxCommentsInBatch),
				TEXT("comments"));
			return false;
		}
	}

	const int32 NumExpressions = ExpressionsArray ? ExpressionsArray->Num() : 0;
	const int32 NumConnections = ConnectionsArray ? ConnectionsArray->Num() : 0;
	const int32 NumOutputs = OutputsArray ? OutputsArray->Num() : 0;
	const int32 NumComments = CommentsArray ? CommentsArray->Num() : 0;
	const int32 CandidateTotal = NumExpressions + NumConnections + NumOutputs + NumComments;

	// 4. Hard aggregate session cap check (1024 operations)
	if (Session.StagedOperations.Num() + CandidateTotal > FVFXForgeMaterialEditSessionStore::MaxOperationsPerSession)
	{
		OutResult = MakeBatchToolError(
			TEXT("OPERATION_LIMIT_REACHED"),
			FString::Printf(
				TEXT("Batch operations (%d) + existing staged operations (%d) would exceed session limit (%d)."),
				CandidateTotal,
				Session.StagedOperations.Num(),
				FVFXForgeMaterialEditSessionStore::MaxOperationsPerSession));
		return false;
	}

	TArray<FVFXForgeMaterialStagedOperation> CandidateOperations;
	CandidateOperations.Reserve(CandidateTotal);

	TSet<FString> UsedAliasesInSession;
	for (const FVFXForgeMaterialStagedOperation& Op : Session.StagedOperations)
	{
		if (!Op.NodeAlias.IsEmpty())
		{
			UsedAliasesInSession.Add(Op.NodeAlias);
		}
	}

	// 5. Parse expressions
	if (ExpressionsArray)
	{
		for (int32 Index = 0; Index < ExpressionsArray->Num(); ++Index)
		{
			const TSharedPtr<FJsonValue>& ItemValue = (*ExpressionsArray)[Index];
			const TSharedPtr<FJsonObject>* ItemObj = nullptr;
			if (!ItemValue.IsValid() || !ItemValue->TryGetObject(ItemObj) || !ItemObj || !ItemObj->IsValid())
			{
				OutResult = MakeBatchToolError(
					TEXT("INVALID_ARGUMENT"),
					FString::Printf(TEXT("Item at index %d in expressions must be an object."), Index),
					TEXT("expressions"),
					Index);
				return false;
			}
			const TSharedPtr<FJsonObject>& ExprObj = *ItemObj;

			FVFXForgeMaterialStagedOperation Op;
			Op.Type = EVFXForgeMaterialStagedOperationType::AddExpression;

			if (!ReadStrictBatchString(ExprObj, TEXT("node_alias"), Op.NodeAlias))
			{
				OutResult = MakeBatchToolError(
					TEXT("INVALID_ARGUMENT"),
					FString::Printf(TEXT("Item at index %d in expressions: node_alias must be a non-empty string."), Index),
					TEXT("expressions"),
					Index);
				return false;
			}
			if (!FVFXForgeMaterialOperationModel::IsValidNodeAlias(Op.NodeAlias))
			{
				OutResult = MakeBatchToolError(
					TEXT("INVALID_NODE_ALIAS"),
					FString::Printf(TEXT("Item at index %d in expressions: node_alias '%s' must match [A-Za-z_][A-Za-z0-9_]{0,63}."), Index, *Op.NodeAlias),
					TEXT("expressions"),
					Index,
					FString::Printf(TEXT("alias:%s"), *Op.NodeAlias));
				return false;
			}
			if (UsedAliasesInSession.Contains(Op.NodeAlias))
			{
				OutResult = MakeBatchToolError(
					TEXT("DUPLICATE_NODE_ALIAS"),
					FString::Printf(TEXT("Item at index %d in expressions: node_alias '%s' is already used in this session or batch."), Index, *Op.NodeAlias),
					TEXT("expressions"),
					Index,
					FString::Printf(TEXT("alias:%s"), *Op.NodeAlias));
				return false;
			}
			UsedAliasesInSession.Add(Op.NodeAlias);

			if (!ReadStrictBatchString(ExprObj, TEXT("expression_type"), Op.ExpressionType))
			{
				OutResult = MakeBatchToolError(
					TEXT("INVALID_ARGUMENT"),
					FString::Printf(TEXT("Item at index %d in expressions: expression_type must be a non-empty string."), Index),
					TEXT("expressions"),
					Index,
					FString::Printf(TEXT("alias:%s"), *Op.NodeAlias));
				return false;
			}
			if (!FVFXForgeMaterialOperationModel::IsSupportedExpressionType(Op.ExpressionType))
			{
				OutResult = MakeBatchToolError(
					TEXT("INVALID_EXPRESSION_TYPE"),
					FString::Printf(TEXT("Item at index %d in expressions: unsupported expression_type '%s'."), Index, *Op.ExpressionType),
					TEXT("expressions"),
					Index,
					FString::Printf(TEXT("alias:%s"), *Op.NodeAlias));
				return false;
			}

			if (!ReadStrictBatchInt32(ExprObj, TEXT("editor_x"), Op.EditorX))
			{
				OutResult = MakeBatchToolError(
					TEXT("INVALID_ARGUMENT"),
					FString::Printf(TEXT("Item at index %d in expressions: editor_x must be a valid int32."), Index),
					TEXT("expressions"),
					Index,
					FString::Printf(TEXT("alias:%s"), *Op.NodeAlias));
				return false;
			}

			if (!ReadStrictBatchInt32(ExprObj, TEXT("editor_y"), Op.EditorY))
			{
				OutResult = MakeBatchToolError(
					TEXT("INVALID_ARGUMENT"),
					FString::Printf(TEXT("Item at index %d in expressions: editor_y must be a valid int32."), Index),
					TEXT("expressions"),
					Index,
					FString::Printf(TEXT("alias:%s"), *Op.NodeAlias));
				return false;
			}

			TSharedPtr<FJsonObject> RawProperties;
			if (!ReadStrictBatchObject(ExprObj, TEXT("properties"), RawProperties))
			{
				OutResult = MakeBatchToolError(
					TEXT("INVALID_ARGUMENT"),
					FString::Printf(TEXT("Item at index %d in expressions: properties must be an object."), Index),
					TEXT("expressions"),
					Index,
					FString::Printf(TEXT("alias:%s"), *Op.NodeAlias));
				return false;
			}

			// Deep-own properties to avoid mutation aliasing
			Op.Properties = MakeShared<FJsonObject>();
			FJsonObject::Duplicate(RawProperties, Op.Properties);

			FString PropertyError;
			if (!FVFXForgeMaterialOperationModel::ValidateExpressionProperties(Op.ExpressionType, Op.Properties, PropertyError))
			{
				OutResult = MakeBatchToolError(
					TEXT("INVALID_EXPRESSION_PROPERTIES"),
					FString::Printf(TEXT("Item at index %d in expressions (%s): %s"), Index, *Op.NodeAlias, *PropertyError),
					TEXT("expressions"),
					Index,
					FString::Printf(TEXT("alias:%s"), *Op.NodeAlias));
				return false;
			}

			CandidateOperations.Add(MoveTemp(Op));
		}
	}

	// 6. Parse connections
	if (ConnectionsArray)
	{
		for (int32 Index = 0; Index < ConnectionsArray->Num(); ++Index)
		{
			const TSharedPtr<FJsonValue>& ItemValue = (*ConnectionsArray)[Index];
			const TSharedPtr<FJsonObject>* ItemObj = nullptr;
			if (!ItemValue.IsValid() || !ItemValue->TryGetObject(ItemObj) || !ItemObj || !ItemObj->IsValid())
			{
				OutResult = MakeBatchToolError(
					TEXT("INVALID_ARGUMENT"),
					FString::Printf(TEXT("Item at index %d in connections must be an object."), Index),
					TEXT("connections"),
					Index);
				return false;
			}
			const TSharedPtr<FJsonObject>& ConnObj = *ItemObj;

			FVFXForgeMaterialStagedOperation Op;
			Op.Type = EVFXForgeMaterialStagedOperationType::ConnectExpressions;

			if (!ReadStrictBatchString(ConnObj, TEXT("source_ref"), Op.SourceRef))
			{
				OutResult = MakeBatchToolError(
					TEXT("INVALID_ARGUMENT"),
					FString::Printf(TEXT("Item at index %d in connections: source_ref must be a non-empty string."), Index),
					TEXT("connections"),
					Index);
				return false;
			}
			if (!FVFXForgeMaterialOperationModel::IsValidExpressionRef(Op.SourceRef))
			{
				OutResult = MakeBatchToolError(
					TEXT("INVALID_EXPRESSION_REF"),
					FString::Printf(TEXT("Item at index %d in connections: source_ref '%s' must be alias:<name> or material-expression:<GUID>."), Index, *Op.SourceRef),
					TEXT("connections"),
					Index,
					Op.SourceRef);
				return false;
			}

			if (!ReadStrictBatchInt32(ConnObj, TEXT("output_index"), Op.OutputIndex, true))
			{
				OutResult = MakeBatchToolError(
					TEXT("INVALID_ARGUMENT"),
					FString::Printf(TEXT("Item at index %d in connections: output_index must be a non-negative int32."), Index),
					TEXT("connections"),
					Index,
					Op.SourceRef);
				return false;
			}

			if (!ReadStrictBatchString(ConnObj, TEXT("target_ref"), Op.TargetRef))
			{
				OutResult = MakeBatchToolError(
					TEXT("INVALID_ARGUMENT"),
					FString::Printf(TEXT("Item at index %d in connections: target_ref must be a non-empty string."), Index),
					TEXT("connections"),
					Index,
					Op.SourceRef);
				return false;
			}
			if (!FVFXForgeMaterialOperationModel::IsValidExpressionRef(Op.TargetRef))
			{
				OutResult = MakeBatchToolError(
					TEXT("INVALID_EXPRESSION_REF"),
					FString::Printf(TEXT("Item at index %d in connections: target_ref '%s' must be alias:<name> or material-expression:<GUID>."), Index, *Op.TargetRef),
					TEXT("connections"),
					Index,
					Op.TargetRef);
				return false;
			}

			if (!ReadStrictBatchString(ConnObj, TEXT("target_input_name"), Op.TargetInputName))
			{
				OutResult = MakeBatchToolError(
					TEXT("INVALID_ARGUMENT"),
					FString::Printf(TEXT("Item at index %d in connections: target_input_name must be a non-empty string."), Index),
					TEXT("connections"),
					Index,
					Op.TargetRef);
				return false;
			}

			CandidateOperations.Add(MoveTemp(Op));
		}
	}

	// 7. Parse material outputs
	if (OutputsArray)
	{
		for (int32 Index = 0; Index < OutputsArray->Num(); ++Index)
		{
			const TSharedPtr<FJsonValue>& ItemValue = (*OutputsArray)[Index];
			const TSharedPtr<FJsonObject>* ItemObj = nullptr;
			if (!ItemValue.IsValid() || !ItemValue->TryGetObject(ItemObj) || !ItemObj || !ItemObj->IsValid())
			{
				OutResult = MakeBatchToolError(
					TEXT("INVALID_ARGUMENT"),
					FString::Printf(TEXT("Item at index %d in material_outputs must be an object."), Index),
					TEXT("material_outputs"),
					Index);
				return false;
			}
			const TSharedPtr<FJsonObject>& OutputObj = *ItemObj;

			FVFXForgeMaterialStagedOperation Op;
			Op.Type = EVFXForgeMaterialStagedOperationType::ConnectMaterialOutput;

			if (!ReadStrictBatchString(OutputObj, TEXT("source_ref"), Op.SourceRef))
			{
				OutResult = MakeBatchToolError(
					TEXT("INVALID_ARGUMENT"),
					FString::Printf(TEXT("Item at index %d in material_outputs: source_ref must be a non-empty string."), Index),
					TEXT("material_outputs"),
					Index);
				return false;
			}
			if (!FVFXForgeMaterialOperationModel::IsValidExpressionRef(Op.SourceRef))
			{
				OutResult = MakeBatchToolError(
					TEXT("INVALID_EXPRESSION_REF"),
					FString::Printf(TEXT("Item at index %d in material_outputs: source_ref '%s' must be alias:<name> or material-expression:<GUID>."), Index, *Op.SourceRef),
					TEXT("material_outputs"),
					Index,
					Op.SourceRef);
				return false;
			}

			if (!ReadStrictBatchInt32(OutputObj, TEXT("output_index"), Op.OutputIndex, true))
			{
				OutResult = MakeBatchToolError(
					TEXT("INVALID_ARGUMENT"),
					FString::Printf(TEXT("Item at index %d in material_outputs: output_index must be a non-negative int32."), Index),
					TEXT("material_outputs"),
					Index,
					Op.SourceRef);
				return false;
			}

			if (!ReadStrictBatchString(OutputObj, TEXT("material_input"), Op.MaterialInput))
			{
				OutResult = MakeBatchToolError(
					TEXT("INVALID_ARGUMENT"),
					FString::Printf(TEXT("Item at index %d in material_outputs: material_input must be a non-empty string."), Index),
					TEXT("material_outputs"),
					Index,
					Op.SourceRef);
				return false;
			}
			if (!FVFXForgeMaterialOperationModel::IsAllowedMaterialInput(Op.MaterialInput))
			{
				OutResult = MakeBatchToolError(
					TEXT("INVALID_MATERIAL_INPUT"),
					FString::Printf(TEXT("Item at index %d in material_outputs: material_input '%s' is not allowed."), Index, *Op.MaterialInput),
					TEXT("material_outputs"),
					Index,
					Op.SourceRef,
					Op.MaterialInput);
				return false;
			}

			CandidateOperations.Add(MoveTemp(Op));
		}
	}

	// 8. Parse comments
	if (CommentsArray)
	{
		for (int32 Index = 0; Index < CommentsArray->Num(); ++Index)
		{
			const TSharedPtr<FJsonValue>& ItemValue = (*CommentsArray)[Index];
			const TSharedPtr<FJsonObject>* ItemObj = nullptr;
			if (!ItemValue.IsValid() || !ItemValue->TryGetObject(ItemObj) || !ItemObj || !ItemObj->IsValid())
			{
				OutResult = MakeBatchToolError(
					TEXT("INVALID_ARGUMENT"),
					FString::Printf(TEXT("Item at index %d in comments must be an object."), Index),
					TEXT("comments"),
					Index);
				return false;
			}
			const TSharedPtr<FJsonObject>& CommentObj = *ItemObj;

			FVFXForgeMaterialStagedOperation Op;
			Op.Type = EVFXForgeMaterialStagedOperationType::AddComment;

			if (!ReadStrictBatchString(CommentObj, TEXT("node_alias"), Op.NodeAlias))
			{
				OutResult = MakeBatchToolError(
					TEXT("INVALID_ARGUMENT"),
					FString::Printf(TEXT("Item at index %d in comments: node_alias must be a non-empty string."), Index),
					TEXT("comments"),
					Index);
				return false;
			}
			if (!FVFXForgeMaterialOperationModel::IsValidNodeAlias(Op.NodeAlias))
			{
				OutResult = MakeBatchToolError(
					TEXT("INVALID_NODE_ALIAS"),
					FString::Printf(TEXT("Item at index %d in comments: node_alias '%s' must match [A-Za-z_][A-Za-z0-9_]{0,63}."), Index, *Op.NodeAlias),
					TEXT("comments"),
					Index,
					FString::Printf(TEXT("alias:%s"), *Op.NodeAlias));
				return false;
			}
			if (UsedAliasesInSession.Contains(Op.NodeAlias))
			{
				OutResult = MakeBatchToolError(
					TEXT("DUPLICATE_NODE_ALIAS"),
					FString::Printf(TEXT("Item at index %d in comments: node_alias '%s' is already used in this session or batch."), Index, *Op.NodeAlias),
					TEXT("comments"),
					Index,
					FString::Printf(TEXT("alias:%s"), *Op.NodeAlias));
				return false;
			}
			UsedAliasesInSession.Add(Op.NodeAlias);

			if (!ReadStrictBatchInt32(CommentObj, TEXT("editor_x"), Op.EditorX))
			{
				OutResult = MakeBatchToolError(
					TEXT("INVALID_ARGUMENT"),
					FString::Printf(TEXT("Item at index %d in comments: editor_x must be a valid int32."), Index),
					TEXT("comments"),
					Index,
					FString::Printf(TEXT("alias:%s"), *Op.NodeAlias));
				return false;
			}

			if (!ReadStrictBatchInt32(CommentObj, TEXT("editor_y"), Op.EditorY))
			{
				OutResult = MakeBatchToolError(
					TEXT("INVALID_ARGUMENT"),
					FString::Printf(TEXT("Item at index %d in comments: editor_y must be a valid int32."), Index),
					TEXT("comments"),
					Index,
					FString::Printf(TEXT("alias:%s"), *Op.NodeAlias));
				return false;
			}

			if (!ReadStrictBatchInt32(CommentObj, TEXT("size_x"), Op.SizeX, true))
			{
				OutResult = MakeBatchToolError(
					TEXT("INVALID_ARGUMENT"),
					FString::Printf(TEXT("Item at index %d in comments: size_x must be a non-negative int32."), Index),
					TEXT("comments"),
					Index,
					FString::Printf(TEXT("alias:%s"), *Op.NodeAlias));
				return false;
			}

			if (!ReadStrictBatchInt32(CommentObj, TEXT("size_y"), Op.SizeY, true))
			{
				OutResult = MakeBatchToolError(
					TEXT("INVALID_ARGUMENT"),
					FString::Printf(TEXT("Item at index %d in comments: size_y must be a non-negative int32."), Index),
					TEXT("comments"),
					Index,
					FString::Printf(TEXT("alias:%s"), *Op.NodeAlias));
				return false;
			}

			FString Text;
			if (!ReadStrictBatchString(CommentObj, TEXT("text"), Text))
			{
				OutResult = MakeBatchToolError(
					TEXT("INVALID_ARGUMENT"),
					FString::Printf(TEXT("Item at index %d in comments: text must be a non-empty string."), Index),
					TEXT("comments"),
					Index,
					FString::Printf(TEXT("alias:%s"), *Op.NodeAlias));
				return false;
			}

			if (VFXForgeDisplayText::LooksCorrupted(Text))
			{
				OutResult = MakeBatchToolError(TEXT("INVALID_DISPLAY_TEXT"),
					TEXT("Comment text contains corrupted Unicode. Resend the original Unicode text."),
					TEXT("comments"), Index, TEXT("alias:") + Op.NodeAlias);
				return false;
			}
			Op.Properties = MakeShared<FJsonObject>();
			Op.Properties->SetStringField(TEXT("text"), Text);

			if (CommentObj->HasField(TEXT("color")))
			{
				const TSharedPtr<FJsonValue> ColorVal = CommentObj->TryGetField(TEXT("color"));
				if (!ColorVal.IsValid() || ColorVal->Type != EJson::Object || !ColorVal->AsObject().IsValid())
				{
					OutResult = MakeBatchToolError(
						TEXT("INVALID_ARGUMENT"),
						FString::Printf(TEXT("Item at index %d in comments: color must be an object with {r, g, b, a?} numeric channels."), Index),
						TEXT("comments"),
						Index,
						FString::Printf(TEXT("alias:%s"), *Op.NodeAlias));
					return false;
				}
				const TSharedPtr<FJsonObject> ColorObj = ColorVal->AsObject();
				for (const auto& Pair : ColorObj->Values)
				{
					if (Pair.Key != TEXT("r") && Pair.Key != TEXT("g") && Pair.Key != TEXT("b") && Pair.Key != TEXT("a"))
					{
						OutResult = MakeBatchToolError(
							TEXT("INVALID_ARGUMENT"),
							FString::Printf(TEXT("Item at index %d in comments: color contains unexpected field '%s'."), Index, *Pair.Key),
							TEXT("comments"),
							Index,
							FString::Printf(TEXT("alias:%s"), *Op.NodeAlias));
						return false;
					}
				}
				for (const FString& Channel : { TEXT("r"), TEXT("g"), TEXT("b") })
				{
					const TSharedPtr<FJsonValue> ChanVal = ColorObj->TryGetField(Channel);
					if (!ChanVal.IsValid() || ChanVal->Type != EJson::Number || !FMath::IsFinite(ChanVal->AsNumber()))
					{
						OutResult = MakeBatchToolError(
							TEXT("INVALID_ARGUMENT"),
							FString::Printf(TEXT("Item at index %d in comments: color.%s must be a finite number."), Index, *Channel),
							TEXT("comments"),
							Index,
							FString::Printf(TEXT("alias:%s"), *Op.NodeAlias));
						return false;
					}
				}
				if (ColorObj->HasField(TEXT("a")))
				{
					const TSharedPtr<FJsonValue> ChanVal = ColorObj->TryGetField(TEXT("a"));
					if (!ChanVal.IsValid() || ChanVal->Type != EJson::Number || !FMath::IsFinite(ChanVal->AsNumber()))
					{
						OutResult = MakeBatchToolError(
							TEXT("INVALID_ARGUMENT"),
							FString::Printf(TEXT("Item at index %d in comments: color.a must be a finite number."), Index),
							TEXT("comments"),
							Index,
							FString::Printf(TEXT("alias:%s"), *Op.NodeAlias));
						return false;
					}
				}
				TSharedPtr<FJsonObject> ClonedColor = MakeShared<FJsonObject>();
				FJsonObject::Duplicate(ColorObj, ClonedColor);
				Op.Properties->SetObjectField(TEXT("color"), ClonedColor);
			}

			if (CommentObj->HasField(TEXT("font_size")))
			{
				const TSharedPtr<FJsonValue> FontVal = CommentObj->TryGetField(TEXT("font_size"));
				if (!FontVal.IsValid() || FontVal->Type != EJson::Number)
				{
					OutResult = MakeBatchToolError(
						TEXT("INVALID_ARGUMENT"),
						FString::Printf(TEXT("Item at index %d in comments: font_size must be a positive int32."), Index),
						TEXT("comments"),
						Index,
						FString::Printf(TEXT("alias:%s"), *Op.NodeAlias));
					return false;
				}
				const double FontSizeNum = FontVal->AsNumber();
				if (!FMath::IsFinite(FontSizeNum)
					|| FMath::FloorToDouble(FontSizeNum) != FontSizeNum
					|| FontSizeNum < 1.0
					|| FontSizeNum > static_cast<double>(TNumericLimits<int32>::Max()))
				{
					OutResult = MakeBatchToolError(
						TEXT("INVALID_ARGUMENT"),
						FString::Printf(TEXT("Item at index %d in comments: font_size must be a positive int32."), Index),
						TEXT("comments"),
						Index,
						FString::Printf(TEXT("alias:%s"), *Op.NodeAlias));
					return false;
				}
				Op.Properties->SetNumberField(TEXT("font_size"), static_cast<int32>(FontSizeNum));
			}

			CandidateOperations.Add(MoveTemp(Op));
		}
	}

	// 9. Candidate Validation against provisional session state
	FVFXForgeMaterialEditSession ProvisionalSession = Session;
	ProvisionalSession.StagedOperations.Append(CandidateOperations);

	TSharedPtr<FJsonObject> ValidationResult;
	if (!FVFXForgeMaterialEditValidator::Validate(ProvisionalSession, ValidationResult, /*bRequireMaterialOutput=*/false)
		|| !ValidationResult.IsValid()
		|| !ValidationResult->GetBoolField(TEXT("valid")))
	{
		const TArray<TSharedPtr<FJsonValue>>* ValidationErrors = nullptr;
		FString ErrorCode = TEXT("BATCH_VALIDATION_FAILED");
		FString ErrorMsg = TEXT("Batch candidate validation failed.");
		int32 FailedOpIndex = INDEX_NONE;

		if (ValidationResult.IsValid() && ValidationResult->TryGetArrayField(TEXT("errors"), ValidationErrors) && ValidationErrors && ValidationErrors->Num() > 0)
		{
			const TSharedPtr<FJsonObject>* FirstErrObj = nullptr;
			if ((*ValidationErrors)[0]->TryGetObject(FirstErrObj) && FirstErrObj && FirstErrObj->IsValid())
			{
				(*FirstErrObj)->TryGetStringField(TEXT("code"), ErrorCode);
				(*FirstErrObj)->TryGetStringField(TEXT("message"), ErrorMsg);
				(*FirstErrObj)->TryGetNumberField(TEXT("operation_index"), FailedOpIndex);
			}
		}

		FString ErrorArrayName;
		int32 ErrorItemIndex = INDEX_NONE;
		FString ErrorRef;
		FString ErrorPin;

		if (FailedOpIndex != INDEX_NONE)
		{
			const int32 CandidateIdx = FailedOpIndex - Session.StagedOperations.Num();
			if (CandidateIdx >= 0 && CandidateIdx < CandidateOperations.Num())
			{
				if (CandidateIdx < NumExpressions)
				{
					ErrorArrayName = TEXT("expressions");
					ErrorItemIndex = CandidateIdx;
					ErrorRef = FString::Printf(TEXT("alias:%s"), *CandidateOperations[CandidateIdx].NodeAlias);
				}
				else if (CandidateIdx < NumExpressions + NumConnections)
				{
					ErrorArrayName = TEXT("connections");
					ErrorItemIndex = CandidateIdx - NumExpressions;
					if (ErrorCode == TEXT("UNRESOLVED_SOURCE_REF") || ErrorCode == TEXT("INVALID_OUTPUT_INDEX"))
					{
						ErrorRef = CandidateOperations[CandidateIdx].SourceRef;
					}
					else
					{
						ErrorRef = CandidateOperations[CandidateIdx].TargetRef;
					}
					ErrorPin = CandidateOperations[CandidateIdx].TargetInputName;
				}
				else if (CandidateIdx < NumExpressions + NumConnections + NumOutputs)
				{
					ErrorArrayName = TEXT("material_outputs");
					ErrorItemIndex = CandidateIdx - NumExpressions - NumConnections;
					ErrorRef = CandidateOperations[CandidateIdx].SourceRef;
					ErrorPin = CandidateOperations[CandidateIdx].MaterialInput;
				}
				else
				{
					ErrorArrayName = TEXT("comments");
					ErrorItemIndex = CandidateIdx - NumExpressions - NumConnections - NumOutputs;
					ErrorRef = FString::Printf(TEXT("alias:%s"), *CandidateOperations[CandidateIdx].NodeAlias);
				}
			}
		}

		OutResult = MakeBatchToolError(ErrorCode, ErrorMsg, ErrorArrayName, ErrorItemIndex, ErrorRef, ErrorPin);
		if (ValidationErrors)
		{
			OutResult->SetArrayField(TEXT("errors"), *ValidationErrors);
			if (!ValidationErrors->IsEmpty())
			{
				const TSharedPtr<FJsonObject> FirstIssue = (*ValidationErrors)[0]->AsObject();
				for (const TCHAR* Field : {TEXT("valid_candidates"), TEXT("suggested_next_tool"), TEXT("object_context")})
				{
					if (const TSharedPtr<FJsonValue> Value = FirstIssue->TryGetField(Field)) OutResult->SetField(Field, Value);
				}
			}
		}
		return false;
	}

	// 10. Single atomic append to SessionStore
	FString StoreError;
	if (!SessionStore.AddOperations(Session.Id, CandidateOperations, StoreError))
	{
		OutResult = MakeBatchToolError(
			StoreError,
			StoreError == TEXT("OPERATION_LIMIT_REACHED")
				? FString::Printf(TEXT("A material edit session may contain at most %d staged operations."), FVFXForgeMaterialEditSessionStore::MaxOperationsPerSession)
				: TEXT("The edit session is unknown, stale, or has been cancelled."));
		return false;
	}

	SessionStore.Get(Session.Id, Session);
	OutResult = MakeSessionObject(Session);
	OutResult->SetNumberField(TEXT("staged_operations_added"), CandidateOperations.Num());
	OutResult->SetNumberField(TEXT("batch_expression_count"), NumExpressions);
	OutResult->SetNumberField(TEXT("batch_connection_count"), NumConnections);
	OutResult->SetNumberField(TEXT("batch_material_output_count"), NumOutputs);
	OutResult->SetNumberField(TEXT("batch_comment_count"), NumComments);
	return true;
}

bool FVFXForgeMaterialToolset::DescribeMaterialFunction(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	FString FunctionPath;
	if (!EnsureGameThread(OutResult) || !ReadRequiredString(Input, TEXT("function_path"), FunctionPath, OutResult))
	{
		return false;
	}
	UMaterialFunctionInterface* Function = nullptr;
	FString Error;
	if (!FVFXForgeMaterialOperationModel::ResolveMaterialFunction(FunctionPath, Function, Error))
	{
		OutResult = MakeMaterialToolError(TEXT("FUNCTION_NOT_FOUND"), Error);
		return false;
	}
	TArray<FFunctionExpressionInput> Inputs;
	TArray<FFunctionExpressionOutput> Outputs;
	Function->GetInputsAndOutputs(Inputs, Outputs);
	const UEnum* InputTypeEnum = StaticEnum<EFunctionInputType>();
	TArray<TSharedPtr<FJsonValue>> InputValues;
	for (int32 Index = 0; Index < Inputs.Num(); ++Index)
	{
		const UMaterialExpressionFunctionInput* Pin = Inputs[Index].ExpressionInput;
		TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetNumberField(TEXT("index"), Index);
		Entry->SetStringField(TEXT("name"), Pin ? Pin->InputName.ToString() : FString());
		if (Pin)
		{
			Entry->SetStringField(TEXT("type"), InputTypeEnum ? InputTypeEnum->GetNameStringByValue(Pin->InputType) : FString::FromInt(Pin->InputType));
			Entry->SetStringField(TEXT("description"), Pin->Description);
			Entry->SetBoolField(TEXT("uses_preview_value_as_default"), Pin->bUsePreviewValueAsDefault != 0);
		}
		InputValues.Add(MakeShared<FJsonValueObject>(Entry));
	}
	TArray<TSharedPtr<FJsonValue>> OutputValues;
	for (int32 Index = 0; Index < Outputs.Num(); ++Index)
	{
		TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetNumberField(TEXT("output_index"), Index);
		Entry->SetStringField(TEXT("name"), Outputs[Index].ExpressionOutput ? Outputs[Index].ExpressionOutput->OutputName.ToString() : FString());
		OutputValues.Add(MakeShared<FJsonValueObject>(Entry));
	}
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("function_path"), Function->GetPathName());
	if (const UMaterialFunction* Base = Cast<UMaterialFunction>(Function->GetBaseFunction()))
	{
		OutResult->SetStringField(TEXT("description"), Base->Description);
	}
	OutResult->SetArrayField(TEXT("inputs"), InputValues);
	OutResult->SetArrayField(TEXT("outputs"), OutputValues);
	return true;
}

bool FVFXForgeMaterialToolset::GetMaterialShaderStats(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	FString AssetPath;
	if (!EnsureGameThread(OutResult) || !ReadRequiredString(Input, TEXT("asset_path"), AssetPath, OutResult))
	{
		return false;
	}
	return FVFXForgeMaterialInspection::GetShaderStats(AssetPath, OutResult);
}

bool FVFXForgeMaterialToolset::StageConnectMaterialOutput(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureGameThread(OutResult))
	{
		return false;
	}

	FVFXForgeMaterialEditSession Session;
	if (!GetExistingSession(SessionStore, Input, Session, OutResult))
	{
		return false;
	}

	FVFXForgeMaterialStagedOperation Operation;
	Operation.Type = EVFXForgeMaterialStagedOperationType::ConnectMaterialOutput;
	if (!ReadRequiredString(Input, TEXT("source_ref"), Operation.SourceRef, OutResult)
		|| !ReadRequiredInt32(Input, TEXT("output_index"), Operation.OutputIndex, OutResult, true)
		|| !ReadRequiredString(Input, TEXT("material_input"), Operation.MaterialInput, OutResult))
	{
		return false;
	}
	if (!FVFXForgeMaterialOperationModel::IsValidExpressionRef(Operation.SourceRef))
	{
		OutResult = MakeMaterialToolError(TEXT("INVALID_EXPRESSION_REF"), TEXT("source_ref must be alias:<name> or material-expression:<GUID>."));
		return false;
	}
	// Reject an unsupported material_input here rather than only at validate time. The validator does
	// catch it (INVALID_MATERIAL_INPUT), so nothing invalid could ever reach the graph, but every other
	// argument on this tool and on stage_add_expression is refused at staging. Staging a name the schema
	// does not advertise and only hearing about it several calls later is the kind of late failure that
	// costs an agent a whole plan approval to discover.
	if (!FVFXForgeMaterialOperationModel::IsAllowedMaterialInput(Operation.MaterialInput))
	{
		OutResult = MakeMaterialToolError(
			TEXT("INVALID_MATERIAL_INPUT"),
			FString::Printf(
				TEXT("material_input %s is not supported. Allowed values: %s."),
				*Operation.MaterialInput,
				*FString::Join(FVFXForgeMaterialOperationModel::GetAllowedMaterialInputs(), TEXT(", "))));
		return false;
	}
	FString StoreError;
	if (!SessionStore.AddOperation(Session.Id, Operation, StoreError))
	{
		OutResult = MakeMaterialToolError(StoreError, TEXT("The edit session cannot accept another staged operation."));
		return false;
	}
	SessionStore.Get(Session.Id, Session);
	OutResult = MakeSessionObject(Session);
	return true;
}

bool FVFXForgeMaterialToolset::ValidateMaterialEdit(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureGameThread(OutResult))
	{
		return false;
	}

	FVFXForgeMaterialEditSession Session;
	if (!GetExistingSession(SessionStore, Input, Session, OutResult))
	{
		return false;
	}
	return FVFXForgeMaterialEditValidator::Validate(Session, OutResult);
}

bool FVFXForgeMaterialToolset::CommitMaterialEdit(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureGameThread(OutResult))
	{
		return false;
	}

	FVFXForgeMaterialEditSession Session;
	if (!GetExistingSession(SessionStore, Input, Session, OutResult))
	{
		return false;
	}
	bool bSaveAsset = false;
	if (!Input->TryGetBoolField(TEXT("save_asset"), bSaveAsset))
	{
		OutResult = MakeMaterialToolError(TEXT("INVALID_ARGUMENT"), TEXT("save_asset must be a required boolean."));
		return false;
	}
	FString MaterialPlanId;
	if (!Input->TryGetStringField(TEXT("material_plan_id"), MaterialPlanId) || MaterialPlanId.IsEmpty())
	{
		OutResult = MakeMaterialToolError(TEXT("MATERIAL_PLAN_REQUIRED"), TEXT("material_plan_id is required. Analyze and approve a MaterialAnalysis plan before commit."));
		return false;
	}
	if (!PlanStore.ValidateCommit(MaterialPlanId, Session, OutResult))
	{
		return false;
	}
    if (Session.ExtractionPlan.IsValid())
    {
        if (!RegisteredRegistry || !RegisteredRegistry->HasKnowledgeGateValidator())
        { OutResult = MakeMaterialToolError(TEXT("EDIT_GATE_UNAVAILABLE"), TEXT("Extraction commit requires a bound Knowledge authoring validator.")); return false; }
        if (!bSaveAsset)
        { OutResult = MakeMaterialToolError(TEXT("EXTRACTION_SAVE_REQUIRED"), TEXT("Extraction publishes two assets; save_asset must be true.")); return false; }
        if (!Session.ExtractionPreview.IsValid())
        { OutResult = MakeMaterialToolError(TEXT("EXTRACTION_PREVIEW_MISSING"), TEXT("Stage, measure and approve the exact extraction candidate first.")); return false; }
        FString Code, Message;
        UMaterial* Source = FVFXForgeMaterialInspection::LoadMaterial(Session.TargetAssetPath, Code, Message);
        if (!Source) { OutResult = MakeMaterialToolError(Code, Message); return false; }
        if (!FVFXForgeMaterialExtractionCommit::Commit(*Source, *Session.ExtractionPlan, *Session.ExtractionPreview, MaterialPlanId, OutResult)) return false;
    }
    else if (!FVFXForgeMaterialEditCommitter::Commit(Session, bSaveAsset, OutResult)) return false;
	FVFXForgeMaterialEditSession RemovedSession;
	if (!SessionStore.Cancel(Session.Id, RemovedSession))
	{
		OutResult = MakeMaterialToolError(TEXT("EDIT_SESSION_REMOVE_FAILED"), TEXT("The Material was committed but its edit session could not be removed."));
		return false;
	}
	OutResult->SetBoolField(TEXT("edit_session_closed"), true);
	if (!Session.bGraphCleanup)
	{
		OutResult->SetObjectField(TEXT("texture_artifact_review"), VFXForgeTextureArtifactReview::MakeContract());
	}
	return true;
}

bool FVFXForgeMaterialToolset::StageExtractMaterialFunction(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
    FVFXForgeMaterialEditSession Session;
    if (!EnsureGameThread(OutResult) || !GetExistingSession(SessionStore, Input, Session, OutResult)) return false;
    if (Session.bGraphCleanup || Session.ExtractionPlan.IsValid() || !Session.StagedOperations.IsEmpty())
    { OutResult = MakeMaterialToolError(TEXT("EXTRACTION_REQUIRES_FRESH_SESSION"), TEXT("Extraction cannot mix with existing staged edits or cleanup.")); return false; }
    FString Destination;
    if (!ReadRequiredString(Input, TEXT("destination_package"), Destination, OutResult)) return false;
    TArray<FGuid> Guids; FGuid Comment;
    const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
    if (Input->HasField(TEXT("node_guids")))
    {
        if (!Input->TryGetArrayField(TEXT("node_guids"), Values) || !Values || Values->Num() < 1 || Values->Num() > 128)
        { OutResult = MakeMaterialToolError(TEXT("EXTRACTION_INVALID_SELECTION"), TEXT("node_guids must be a nonempty array of at most128 GUID strings.")); return false; }
        for (const auto& Value : *Values)
        {
            FString Text; FGuid Guid;
            if (!Value.IsValid() || !Value->TryGetString(Text) || !FGuid::Parse(Text, Guid) || !Guid.IsValid())
            { OutResult = MakeMaterialToolError(TEXT("EXTRACTION_INVALID_SELECTION"), TEXT("Every selection entry must be an exact valid GUID.")); return false; }
            Guids.Add(Guid);
        }
    }
    if (Input->HasField(TEXT("comment_guid")))
    {
        FString Text;
        if (!Input->TryGetStringField(TEXT("comment_guid"), Text) || !FGuid::Parse(Text, Comment) || !Comment.IsValid())
        { OutResult = MakeMaterialToolError(TEXT("EXTRACTION_INVALID_SELECTION"), TEXT("comment_guid must be a valid GUID.")); return false; }
    }
    FString Code, Message;
    UMaterial* Material = FVFXForgeMaterialInspection::LoadMaterial(Session.TargetAssetPath, Code, Message);
    if (!Material) { OutResult = MakeMaterialToolError(Code, Message); return false; }
    if (FVFXForgeMaterialInspection::BuildGraphFingerprint(*Material) != Session.BaselineFingerprint)
    { OutResult = MakeMaterialToolError(TEXT("EDIT_CONFLICT"), TEXT("Material changed since the edit session began.")); return false; }
    FVFXForgeFunctionExtractionPlan Plan;
    if (Session.ExtractionBaselineCheckpoint.IsEmpty()
        || FVFXForgeMaterialFunctionExtraction::BuildCheckpoint(*Material) != Session.ExtractionBaselineCheckpoint)
    { OutResult = MakeMaterialToolError(TEXT("EDIT_CONFLICT"), TEXT("Material values/defaults changed since the session began, or the full baseline is unavailable. Begin a new session.")); return false; }
    if (!FVFXForgeMaterialFunctionExtraction::Analyze(*Material, Guids, Comment, Destination, Plan, Code, Message))
    { OutResult = MakeMaterialToolError(Code, Message); return false; }
    auto Preview = MakeShared<FVFXForgeFunctionExtractionPreview>();
    if (!FVFXForgeMaterialFunctionExtraction::BuildPreview(*Material, Plan, *Preview, Code, Message))
    { OutResult = MakeMaterialToolError(Code, Message); return false; }
    TArray<TSharedPtr<FJsonValue>> Selected, Parameters;
    for (const FGuid& Guid : Plan.SelectedNodes) Selected.Add(MakeShared<FJsonValueString>(Guid.ToString()));
    for (const FGuid& Guid : Plan.SourceOwnedParameters) Parameters.Add(MakeShared<FJsonValueString>(Guid.ToString()));
    Preview->Report->SetArrayField(TEXT("selected_node_guids"), Selected);
    Preview->Report->SetArrayField(TEXT("source_owned_parameter_guids"), Parameters);
    Preview->Report->SetStringField(TEXT("destination_package"), Destination);
    Preview->Report->SetBoolField(TEXT("commit_ready"), false);
    if (!SessionStore.SetExtractionPlan(Session.Id, Plan, Preview, Code))
    { OutResult = MakeMaterialToolError(Code, TEXT("Extraction could not be staged atomically in the fresh session.")); return false; }
    SessionStore.Get(Session.Id, Session);
    OutResult = MakeSessionObject(Session);
    return true;
}

bool FVFXForgeMaterialToolset::PreviewExtractMaterialFunction(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
    FVFXForgeMaterialEditSession Session;
    if (!EnsureGameThread(OutResult) || !GetExistingSession(SessionStore, Input, Session, OutResult)) return false;
    if (!Session.ExtractionPlan.IsValid() || !Session.ExtractionPreview.IsValid())
    { OutResult = MakeMaterialToolError(TEXT("EXTRACTION_PREVIEW_MISSING"), TEXT("Stage extraction in this session first.")); return false; }
    FString Code, Message;
    UMaterial* Source = FVFXForgeMaterialInspection::LoadMaterial(Session.TargetAssetPath, Code, Message);
    if (!Source || !FVFXForgeMaterialFunctionExtraction::ValidatePreviewAppearance(*Source, *Session.ExtractionPreview, Code, Message))
    { OutResult = MakeMaterialToolError(Code, Message); return false; }
    OutResult = MakeSessionObject(Session);
    return true;
}

bool FVFXForgeMaterialToolset::ApproveExtractMaterialFunction(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
    FVFXForgeMaterialEditSession Session;
    if (!EnsureGameThread(OutResult) || !GetExistingSession(SessionStore, Input, Session, OutResult)) return false;
    if (!Session.ExtractionPlan.IsValid() || !Session.ExtractionPreview.IsValid())
    { OutResult = MakeMaterialToolError(TEXT("EXTRACTION_PREVIEW_MISSING"), TEXT("Stage and measure an extraction candidate first.")); return false; }
    FString PlanId, Fingerprint;
    if (!ReadRequiredString(Input,TEXT("material_plan_id"),PlanId,OutResult)
        || !ReadRequiredString(Input,TEXT("expected_candidate_fingerprint"),Fingerprint,OutResult)) return false;
    if (!PlanStore.ValidateCommit(PlanId,Session,OutResult)) return false;
    const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
    if (!Input->TryGetArrayField(TEXT("confirmed_node_guids"),Values) || !Values || Values->Num()<1 || Values->Num()>128)
    { OutResult = MakeMaterialToolError(TEXT("EXTRACTION_INVALID_SELECTION"),TEXT("Confirm 1–128 exact selected GUIDs.")); return false; }
    TArray<FGuid> Confirmed;
    for(const auto& Value:*Values)
    {
        FString Text; FGuid Guid;
        if(!Value.IsValid() || !Value->TryGetString(Text) || !FGuid::Parse(Text,Guid) || !Guid.IsValid())
        { OutResult=MakeMaterialToolError(TEXT("EXTRACTION_INVALID_SELECTION"),TEXT("Confirmed selection must contain valid GUID strings.")); return false; }
        Confirmed.Add(Guid);
    }
    FString Code,Message;
    UMaterial* Source=FVFXForgeMaterialInspection::LoadMaterial(Session.TargetAssetPath,Code,Message);
    if(!Source || !FVFXForgeMaterialFunctionExtraction::ApprovePreview(*Source,*Session.ExtractionPlan,*Session.ExtractionPreview,Fingerprint,Confirmed,PlanId,Code,Message))
    { OutResult=MakeMaterialToolError(Code,Message); return false; }
    OutResult=MakeSessionObject(Session);
    return true;
}
