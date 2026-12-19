#include "VFXForgeMaterialInstanceToolset.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "VFXForgeMaterialInstanceOperations.h"
#include "VFXForgeVisualProbeOperations.h"
#include "VFXForgeToolRegistry.h"

namespace
{
constexpr TCHAR MaterialInstanceToolsetName[] = TEXT("MaterialInstance");

TSharedRef<FJsonObject> MakeMIToolError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), false);
	Result->SetStringField(TEXT("error_code"), Code);
	Result->SetStringField(TEXT("error_message"), Message);
	return Result;
}

TSharedRef<FJsonObject> StringProperty(const FString& Description)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("string"));
	Property->SetStringField(TEXT("description"), Description);
	return Property;
}

TSharedRef<FJsonObject> BooleanProperty(const FString& Description)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("boolean"));
	Property->SetStringField(TEXT("description"), Description);
	return Property;
}

TSharedRef<FJsonObject> NumberProperty(const FString& Description)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("number"));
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

TSharedRef<FJsonObject> ObjectSchema(const TMap<FString, TSharedPtr<FJsonObject>>& Properties, const TArray<FString>& Required)
{
	TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
	Schema->SetStringField(TEXT("type"), TEXT("object"));
	Schema->SetBoolField(TEXT("additionalProperties"), false);
	TSharedRef<FJsonObject> PropertyObject = MakeShared<FJsonObject>();
	for (const TPair<FString, TSharedPtr<FJsonObject>>& Pair : Properties)
	{
		PropertyObject->SetObjectField(Pair.Key, Pair.Value);
	}
	Schema->SetObjectField(TEXT("properties"), PropertyObject);
	TArray<TSharedPtr<FJsonValue>> RequiredValues;
	for (const FString& Name : Required)
	{
		RequiredValues.Add(MakeShared<FJsonValueString>(Name));
	}
	Schema->SetArrayField(TEXT("required"), RequiredValues);
	return Schema;
}

TSharedRef<FJsonObject> ArrayProperty(const TSharedRef<FJsonObject>& ItemSchema, const FString& Description)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("array"));
	Property->SetObjectField(TEXT("items"), ItemSchema);
	Property->SetNumberField(TEXT("maxItems"), 128);
	Property->SetStringField(TEXT("description"), Description);
	return Property;
}

bool EnsureMIToolGameThread(TSharedPtr<FJsonObject>& OutResult)
{
	if (IsInGameThread())
	{
		return true;
	}
	OutResult = MakeMIToolError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Material Instance tools must execute on the Unreal game thread."));
	return false;
}
}

void FVFXForgeMaterialInstanceToolset::RegisterTools(FVFXForgeToolRegistry& Registry)
{
	const TSharedRef<FJsonObject> InspectSchema = ObjectSchema(
		{ { TEXT("asset_path"), StringProperty(TEXT("/Game/ object path of a UMaterialInstanceConstant.")) } },
		{ TEXT("asset_path") });
	const TSharedRef<FJsonObject> CreateSchema = ObjectSchema(
		{
			{ TEXT("asset_path"), StringProperty(TEXT("Destination /Game/ long package path, e.g. /Game/VFX/MI_Glow or /Game/VFX/MI_Glow.MI_Glow. Alternative to package_path plus asset_name.")) },
			{ TEXT("package_path"), StringProperty(TEXT("Destination /Game/ folder path when asset_path is omitted.")) },
			{ TEXT("asset_name"), StringProperty(TEXT("Destination asset name when asset_path is omitted.")) },
			{ TEXT("parent_material_path"), StringProperty(TEXT("UMaterialInterface parent object path. /Engine/ parents are allowed.")) },
			{ TEXT("save_asset"), BooleanProperty(TEXT("Save the newly-created instance exactly once when true.")) },
		},
		{ TEXT("parent_material_path"), TEXT("save_asset") });

	const TSharedRef<FJsonObject> ScalarItem = ObjectSchema(
		{ { TEXT("name"), StringProperty(TEXT("Existing scalar parameter name.")) }, { TEXT("value"), NumberProperty(TEXT("Finite scalar value.")) } },
		{ TEXT("name"), TEXT("value") });
	const TSharedRef<FJsonObject> ColorItem = ObjectSchema(
		{ { TEXT("r"), NumberProperty(TEXT("Red.")) }, { TEXT("g"), NumberProperty(TEXT("Green.")) }, { TEXT("b"), NumberProperty(TEXT("Blue.")) }, { TEXT("a"), NumberProperty(TEXT("Alpha; defaults to 1.")) } },
		{ TEXT("r"), TEXT("g"), TEXT("b") });
	const TSharedRef<FJsonObject> VectorItem = ObjectSchema(
		{ { TEXT("name"), StringProperty(TEXT("Existing vector parameter name.")) }, { TEXT("value"), ColorItem } },
		{ TEXT("name"), TEXT("value") });
	const TSharedRef<FJsonObject> TextureItem = ObjectSchema(
		{ { TEXT("name"), StringProperty(TEXT("Existing texture parameter name.")) }, { TEXT("texture_path"), StringProperty(TEXT("UTexture object path; /Engine/ values are allowed.")) } },
		{ TEXT("name"), TEXT("texture_path") });
	const TSharedRef<FJsonObject> StaticSwitchItem = ObjectSchema(
		{ { TEXT("name"), StringProperty(TEXT("Existing static switch parameter name.")) }, { TEXT("value"), BooleanProperty(TEXT("Static switch override value.")) } },
		{ TEXT("name"), TEXT("value") });
	const TSharedRef<FJsonObject> ResetItem = ObjectSchema(
		{
			{ TEXT("name"), StringProperty(TEXT("Existing global parameter name to reset.")) },
			{ TEXT("type"), StringProperty(TEXT("Parameter type: scalar, vector, or texture.")) }
		},
		{ TEXT("name"), TEXT("type") });
	const TSharedRef<FJsonObject> SetSchema = ObjectSchema(
		{
			{ TEXT("asset_path"), StringProperty(TEXT("/Game/ object path of a UMaterialInstanceConstant.")) },
			{ TEXT("scalar_parameters"), ArrayProperty(ScalarItem, TEXT("Optional scalar override batch.")) },
			{ TEXT("vector_parameters"), ArrayProperty(VectorItem, TEXT("Optional vector override batch.")) },
			{ TEXT("texture_parameters"), ArrayProperty(TextureItem, TEXT("Optional texture override batch.")) },
			{ TEXT("static_switch_parameters"), ArrayProperty(StaticSwitchItem, TEXT("Optional static switch override batch; updates the MIC shader permutation.")) },
			{ TEXT("reset_parameters"), ArrayProperty(ResetItem, TEXT("Optional parameter reset batch; removes local scalar, vector, or texture overrides to restore parent inheritance.")) },
			{ TEXT("save_asset"), BooleanProperty(TEXT("Save once after the batch when true.")) },
		},
		{ TEXT("asset_path"), TEXT("save_asset") });

	const TSharedRef<FJsonObject> CaptureProbeSchema = ObjectSchema(
		{
			{ TEXT("asset_path"), StringProperty(TEXT("Long package path or object path of a UMaterial or UMaterialInstanceConstant.")) },
			{ TEXT("preview_mesh"), StringProperty(TEXT("Optional StaticMesh path. Defaults to /Engine/BasicShapes/Sphere.Sphere.")) },
			{ TEXT("image_size"), IntegerProperty(TEXT("Optional square capture size in pixels [128, 1024]. Defaults to 256."), 128, 1024) },
			{ TEXT("filename_stem"), StringProperty(TEXT("Optional base name for the captured image (alphanumeric, underscore, hyphen).")) },
			{ TEXT("sample_time_seconds"), NumberProperty(TEXT("Optional fixed material Time in seconds [0, 3600]. Reuse for matched probe comparisons.")) }
		},
		{ TEXT("asset_path") });

	TArray<FVFXForgeToolDefinition> Definitions;
	Definitions.Reserve(4);
	FVFXForgeToolDefinition InspectTool;
	InspectTool.ToolsetName = MaterialInstanceToolsetName;
	InspectTool.Name = TEXT("inspect_material_instance");
	InspectTool.Description = TEXT("Reads explicit scalar, vector, texture, and static switch overrides and discovers active parent parameters with effective values from a /Game/ Material Instance Constant.");
	InspectTool.InputSchema = InspectSchema;
	InspectTool.Execute.BindRaw(this, &FVFXForgeMaterialInstanceToolset::InspectMaterialInstance);
	Definitions.Add(MoveTemp(InspectTool));
	FVFXForgeToolDefinition CreateTool;
	CreateTool.ToolsetName = MaterialInstanceToolsetName;
	CreateTool.Name = TEXT("create_material_instance");
	CreateTool.Description = TEXT("Creates a writable /Game/ Material Instance Constant with an existing Material Interface parent.");
	CreateTool.InputSchema = CreateSchema;
	CreateTool.Execute.BindRaw(this, &FVFXForgeMaterialInstanceToolset::CreateMaterialInstance);
	Definitions.Add(MoveTemp(CreateTool));
	FVFXForgeToolDefinition SetTool;
	SetTool.ToolsetName = MaterialInstanceToolsetName;
	SetTool.Name = TEXT("set_material_instance_parameters");
	SetTool.Description = TEXT("Atomically validates and applies scalar, vector, texture, and static switch overrides, and resets local overrides to restore parent inheritance.");
	SetTool.InputSchema = SetSchema;
	SetTool.Execute.BindRaw(this, &FVFXForgeMaterialInstanceToolset::SetMaterialInstanceParameters);
	Definitions.Add(MoveTemp(SetTool));
	FVFXForgeToolDefinition CaptureProbeTool;
	CaptureProbeTool.ToolsetName = MaterialInstanceToolsetName;
	CaptureProbeTool.Name = TEXT("capture_material_probe");
	CaptureProbeTool.Description = TEXT("Renders an offscreen thumbnail probe of a UMaterial or UMaterialInstanceConstant asset on a preview mesh, saving PNG to Saved/VFXForge/MaterialProbes and returning image stats.");
	CaptureProbeTool.InputSchema = CaptureProbeSchema;
	CaptureProbeTool.Execute.BindRaw(this, &FVFXForgeMaterialInstanceToolset::CaptureMaterialProbe);
	Definitions.Add(MoveTemp(CaptureProbeTool));

	for (const FVFXForgeToolDefinition& Definition : Definitions)
	{
		FString Error;
		if (!Registry.RegisterTool(Definition, Error))
		{
			UE_LOG(LogTemp, Error, TEXT("Forge failed to register MaterialInstance.%s: %s"), *Definition.Name, *Error);
		}
	}
}

bool FVFXForgeMaterialInstanceToolset::InspectMaterialInstance(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureMIToolGameThread(OutResult)) return false;
	FString AssetPath;
	if (!Input.IsValid() || !Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty())
	{
		OutResult = MakeMIToolError(TEXT("INVALID_ARGUMENT"), TEXT("asset_path must be a non-empty string."));
		return false;
	}
	return FVFXForgeMaterialInstanceOperations::Inspect(AssetPath, OutResult);
}

bool FVFXForgeMaterialInstanceToolset::CreateMaterialInstance(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureMIToolGameThread(OutResult)) return false;
	return FVFXForgeMaterialInstanceOperations::Create(Input, OutResult);
}

bool FVFXForgeMaterialInstanceToolset::SetMaterialInstanceParameters(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureMIToolGameThread(OutResult)) return false;
	return FVFXForgeMaterialInstanceOperations::SetParameters(Input, OutResult);
}

bool FVFXForgeMaterialInstanceToolset::CaptureMaterialProbe(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureMIToolGameThread(OutResult)) return false;
	return FVFXForgeVisualProbeOperations::ProbeMaterialAsset(Input, OutResult);
}
