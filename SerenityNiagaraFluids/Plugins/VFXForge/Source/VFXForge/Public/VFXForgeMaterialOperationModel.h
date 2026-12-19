#pragma once

#include "CoreMinimal.h"

class FJsonObject;
class UTexture;
class UMaterialFunctionInterface;

// Forward-declared the same way the engine's own MaterialExpressionTextureBase.h does it, so this
// header stays free of Engine includes while still exposing a typed sampler-type resolver.
// Both are opaque-enum declarations with a fixed underlying type, so they are complete types and
// may be used as template arguments below without pulling in SceneTypes.h / EngineTypes.h.
enum EMaterialSamplerType : int;
enum EMaterialProperty : int;
enum EBlendMode : int;
enum EMaterialShadingModel : int;

enum class EVFXForgeMaterialStagedOperationType : uint8
{
	AddExpression,
	ConnectExpressions,
	ConnectMaterialOutput,
	// Edits to nodes that already exist in the Material. Commit applies them before any staged
	// addition or connection, so a connect staged onto an input replaces what was there.
	DeleteExpression,
	DisconnectInput,
	SetExpressionProperties,
	MoveExpression,
	// A comment box: node_alias, editor_x/y, size_x/size_y, properties {text, color?, font_size?}.
	AddComment,
	// Material-level settings: properties {blend_mode?, shading_model?, two_sided?,
	// opacity_mask_clip_value?, move_opacity_pin?}. At most one per session.
	SetMaterialProperties,
};

struct FVFXForgeMaterialStagedOperation
{
	EVFXForgeMaterialStagedOperationType Type = EVFXForgeMaterialStagedOperationType::AddExpression;

	FString NodeAlias;
	FString ExpressionType;
	int32 EditorX = 0;
	int32 EditorY = 0;
	TSharedPtr<FJsonObject> Properties;

	FString SourceRef;
	int32 OutputIndex = 0;
	FString TargetRef;
	FString TargetInputName;
	FString MaterialInput;

	// MoveExpression on a comment box may also resize it; 0 leaves that dimension unchanged.
	int32 SizeX = 0;
	int32 SizeY = 0;
	// MoveExpression on a node: -1 keep, 0 show, 1 hide its preview thumbnail (bCollapsed).
	int32 CollapsePreview = -1;
};

class VFXFORGE_API FVFXForgeMaterialOperationModel
{
public:
	static const TArray<FString>& GetSupportedExpressionTypes();
	static int32 GetSemanticOutputCount(const FString& ExpressionType);
	static bool IsSupportedExpressionType(const FString& ExpressionType);

	/**
	 * The material outputs this toolset is allowed to drive, paired with their engine property.
	 * Single source of truth: the schema enum, the validator's "is anything connected" sweep, the
	 * commit-time name-to-property lookup, the committer's connected-output report and the inspection
	 * fingerprint all read this one table. Those five used to each carry their own copy of the list,
	 * which meant adding an output required five edits that silently still compiled if you missed one.
	 */
	static const TArray<TPair<FString, EMaterialProperty>>& GetAllowedMaterialOutputTable();

	/** Output names only, in table order. Used for schema enums and error messages. */
	static const TArray<FString>& GetAllowedMaterialInputs();

	/** Maps an allowlisted output name onto its engine property. False if the name is not allowlisted. */
	static bool ResolveMaterialProperty(const FString& MaterialInput, EMaterialProperty& OutProperty);

	/**
	 * Maps a semantic expression type name onto its UMaterialExpression subclass. This is the single
	 * source of truth for the allowlist: both the commit-time node factory and the output-count table
	 * are derived from it, so adding a node type means touching one list instead of several.
	 */
	static UClass* ResolveExpressionClass(const FString& ExpressionType);

	/** Sampler type names accepted by TextureSample's optional sampler_type property. */
	static const TArray<FString>& GetSupportedSamplerTypes();
	static bool ResolveSamplerType(const FString& SamplerTypeName, EMaterialSamplerType& OutSamplerType);

	/**
	 * Loads the UTexture referenced by a staged TextureSample. Shared by the validator and the
	 * committer so a missing or mistyped texture is reported identically at both stages.
	 */
	static bool ResolveTexture(const FString& TexturePath, UTexture*& OutTexture, FString& OutError);
	static bool IsValidNodeAlias(const FString& NodeAlias);

	/** Semantic type names of the two Named Reroute node kinds. */
	static const FString NamedRerouteDeclarationType;
	static const FString NamedRerouteUsageType;

	/**
	 * A Named Reroute Declaration name: 1-64 characters, no leading/trailing whitespace, no control
	 * characters. The engine compares names as FNames (case-insensitive), so callers must too.
	 */
	static bool IsValidNamedRerouteName(const FString& Name);
	static bool IsValidExpressionRef(const FString& ExpressionRef);
	static bool IsAllowedMaterialInput(const FString& MaterialInput);
	static FString ToOperationTypeString(EVFXForgeMaterialStagedOperationType Type);
	static TSharedRef<FJsonObject> ToJson(const FVFXForgeMaterialStagedOperation& Operation);

	/**
	 * Shape-checks properties for ExpressionType. With bPartialUpdate (SetExpressionProperties on an
	 * existing node) fields that are required when creating a node may be omitted, since the node
	 * already has values for them; every field that is present is still validated.
	 */
	static bool ValidateExpressionProperties(
		const FString& ExpressionType,
		const TSharedPtr<FJsonObject>& Properties,
		FString& OutError,
		bool bPartialUpdate = false);

	/**
	 * The semantic type name whose class is exactly ExpressionClass, or empty when the class is not
	 * allowlisted or is shared by several semantic types (MaterialFunctionCall), in which case its
	 * properties cannot be edited through this model.
	 */
	static FString ResolveSemanticTypeForClass(const UClass* ExpressionClass);

	/** Semantic type of a call to any allowlisted Material Function (function_path property). */
	static const FString MaterialFunctionCallType;

	/** Material Functions may be called from /Engine/Functions/ (Epic's library) or the project (/Game/). */
	static bool IsAllowedFunctionPath(const FString& FunctionPath);

	/** Loads an allowlisted Material Function. Shared by validator, committer and describe tool. */
	static bool ResolveMaterialFunction(const FString& FunctionPath, UMaterialFunctionInterface*& OutFunction, FString& OutError);

	/**
	 * The pin names of a Material Function call, in pin order: inputs are target_input_name values,
	 * outputs are addressed by their index (output_index).
	 */
	static bool GetFunctionPins(UMaterialFunctionInterface& Function, TArray<FString>& OutInputs, TArray<FString>& OutOutputs);

	/** Blend mode and shading model names shared by create_material and stage_set_material_properties. */
	static const TArray<FString>& GetSupportedBlendModes();
	static bool ResolveBlendMode(const FString& Name, EBlendMode& OutBlendMode);
	static FString BlendModeName(EBlendMode BlendMode);
	static const TArray<FString>& GetSupportedShadingModels();
	static bool ResolveShadingModel(const FString& Name, EMaterialShadingModel& OutShadingModel);

	/** Which output pin carries coverage for a blend mode: Opacity (translucent family), OpacityMask (Masked), or neither. */
	static bool BlendModeReadsOpacity(EBlendMode BlendMode);
	static bool BlendModeReadsOpacityMask(EBlendMode BlendMode);

	/**
	 * Shape-checks stage_set_material_properties: blend_mode, shading_model, two_sided,
	 * opacity_mask_clip_value in [0, 1] and move_opacity_pin; at least one setting is required.
	 */
	static bool ValidateMaterialProperties(const TSharedPtr<FJsonObject>& Properties, FString& OutError);
};
