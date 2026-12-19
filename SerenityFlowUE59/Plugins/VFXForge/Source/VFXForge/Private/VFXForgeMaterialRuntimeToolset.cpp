#include "VFXForgeMaterialRuntimeToolset.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "VFXForgeLiveMaterialSessionStore.h"
#include "VFXForgeMaterialRuntimeOperations.h"
#include "VFXForgeMaterialVisualIterationOperations.h"
#include "VFXForgeToolRegistry.h"
#include "VFXForgeVisualProbeOperations.h"

namespace
{
constexpr TCHAR MaterialRuntimeToolsetName[] = TEXT("MaterialRuntime");

TSharedRef<FJsonObject> MRStringProperty(const FString& Description)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("string"));
	Property->SetStringField(TEXT("description"), Description);
	Property->SetNumberField(TEXT("maxLength"), 1024);
	return Property;
}

TSharedRef<FJsonObject> MRNumberProperty(const FString& Description)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("number"));
	Property->SetStringField(TEXT("description"), Description);
	return Property;
}

TSharedRef<FJsonObject> MRIntegerProperty(const FString& Description, int32 Minimum, int32 Maximum)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("integer"));
	Property->SetStringField(TEXT("description"), Description);
	Property->SetNumberField(TEXT("minimum"), Minimum);
	Property->SetNumberField(TEXT("maximum"), Maximum);
	return Property;
}

TSharedRef<FJsonObject> MRFilenameStemProperty()
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("string"));
	Property->SetStringField(TEXT("description"), TEXT("Optional safe PNG filename stem."));
	Property->SetNumberField(TEXT("minLength"), 1);
	Property->SetNumberField(TEXT("maxLength"), 64);
	Property->SetStringField(TEXT("pattern"), TEXT("^[A-Za-z0-9_-]+$"));
	return Property;
}

TSharedRef<FJsonObject> MRBooleanProperty(const FString& Description)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("boolean"));
	Property->SetStringField(TEXT("description"), Description);
	return Property;
}

TSharedRef<FJsonObject> MRSchema(const TMap<FString, TSharedPtr<FJsonObject>>& Properties, const TArray<FString>& Required)
{
	TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
	Schema->SetStringField(TEXT("type"), TEXT("object"));
	Schema->SetBoolField(TEXT("additionalProperties"), false);
	TSharedRef<FJsonObject> PropertyObject = MakeShared<FJsonObject>();
	for (const TPair<FString, TSharedPtr<FJsonObject>>& Pair : Properties) PropertyObject->SetObjectField(Pair.Key, Pair.Value);
	Schema->SetObjectField(TEXT("properties"), PropertyObject);
	TArray<TSharedPtr<FJsonValue>> RequiredValues;
	for (const FString& Name : Required) RequiredValues.Add(MakeShared<FJsonValueString>(Name));
	Schema->SetArrayField(TEXT("required"), RequiredValues);
	return Schema;
}

TSharedRef<FJsonObject> MRArrayProperty(const TSharedRef<FJsonObject>& ItemSchema, const FString& Description)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("array"));
	Property->SetObjectField(TEXT("items"), ItemSchema);
	Property->SetNumberField(TEXT("maxItems"), 128);
	Property->SetStringField(TEXT("description"), Description);
	return Property;
}

TSharedRef<FJsonObject> MRWorldContextProperty()
{
	TSharedRef<FJsonObject> Property = MRStringProperty(TEXT("World source: editor or pie."));
	TArray<TSharedPtr<FJsonValue>> Values;
	Values.Add(MakeShared<FJsonValueString>(TEXT("editor")));
	Values.Add(MakeShared<FJsonValueString>(TEXT("pie")));
	Property->SetArrayField(TEXT("enum"), Values);
	return Property;
}

TSharedRef<FJsonObject> MRColorSchema()
{
	return MRSchema({ { TEXT("r"), MRNumberProperty(TEXT("Red.")) }, { TEXT("g"), MRNumberProperty(TEXT("Green.")) }, { TEXT("b"), MRNumberProperty(TEXT("Blue.")) }, { TEXT("a"), MRNumberProperty(TEXT("Alpha; defaults to 1.")) } }, { TEXT("r"), TEXT("g"), TEXT("b") });
}
}

FVFXForgeMaterialRuntimeToolset::FVFXForgeMaterialRuntimeToolset(FVFXForgeLiveMaterialSessionStore& InSessionStore)
	: SessionStore(InSessionStore)
{
}

void FVFXForgeMaterialRuntimeToolset::RegisterTools(FVFXForgeToolRegistry& Registry)
{
	const TSharedRef<FJsonObject> InspectSchema = MRSchema({ { TEXT("actor_path"), MRStringProperty(TEXT("Exact actor object path, not an actor label.")) }, { TEXT("world_context"), MRWorldContextProperty() } }, { TEXT("actor_path"), TEXT("world_context") });
	const TSharedRef<FJsonObject> BeginSchema = MRSchema(
		{ { TEXT("actor_path"), MRStringProperty(TEXT("Exact actor object path, not an actor label.")) }, { TEXT("component_path"), MRStringProperty(TEXT("Exact PrimitiveComponent object path; preferred over component_name.")) }, { TEXT("component_name"), MRStringProperty(TEXT("Exact PrimitiveComponent name; rejected if ambiguous.")) }, { TEXT("material_slot_index"), MRIntegerProperty(TEXT("Non-negative material slot index."), 0, MAX_int32) }, { TEXT("world_context"), MRWorldContextProperty() } },
		{ TEXT("actor_path"), TEXT("material_slot_index"), TEXT("world_context") });
	const TSharedRef<FJsonObject> ScalarItem = MRSchema({ { TEXT("name"), MRStringProperty(TEXT("Existing scalar parameter name.")) }, { TEXT("value"), MRNumberProperty(TEXT("Finite scalar value.")) } }, { TEXT("name"), TEXT("value") });
	const TSharedRef<FJsonObject> VectorItem = MRSchema({ { TEXT("name"), MRStringProperty(TEXT("Existing vector parameter name.")) }, { TEXT("value"), MRColorSchema() } }, { TEXT("name"), TEXT("value") });
	const TSharedRef<FJsonObject> TextureItem = MRSchema({ { TEXT("name"), MRStringProperty(TEXT("Existing texture parameter name.")) }, { TEXT("texture_path"), MRStringProperty(TEXT("UTexture object path.")) } }, { TEXT("name"), TEXT("texture_path") });
	const TSharedRef<FJsonObject> SetSchema = MRSchema(
		{ { TEXT("live_session_id"), MRStringProperty(TEXT("Opaque live Material Runtime session id.")) }, { TEXT("scalar_parameters"), MRArrayProperty(ScalarItem, TEXT("Optional scalar batch.")) }, { TEXT("vector_parameters"), MRArrayProperty(VectorItem, TEXT("Optional vector batch.")) }, { TEXT("texture_parameters"), MRArrayProperty(TextureItem, TEXT("Optional texture batch.")) } },
		{ TEXT("live_session_id") });
	const TSharedRef<FJsonObject> EndSchema = MRSchema({ { TEXT("live_session_id"), MRStringProperty(TEXT("Opaque live Material Runtime session id.")) }, { TEXT("restore_original"), MRBooleanProperty(TEXT("Restore the exact original material before closing.")) } }, { TEXT("live_session_id"), TEXT("restore_original") });

	TArray<FVFXForgeToolDefinition> Definitions;
	Definitions.Reserve(6);
	const TSharedRef<FJsonObject> CaptureProbeSchema = MRSchema(
		{ { TEXT("live_session_id"), MRStringProperty(TEXT("Opaque live Material Runtime session id.")) }, { TEXT("image_size"), MRIntegerProperty(TEXT("Capture size in pixels (square); default 512."), 128, 1024) }, { TEXT("filename_stem"), MRFilenameStemProperty() } },
		{ TEXT("live_session_id") });

	const TSharedRef<FJsonObject> CaptureObjectSchema = MRSchema(
		{ { TEXT("image_size"), MRIntegerProperty(TEXT("Capture size in pixels (square); default 256."), 128, 1024) }, { TEXT("filename_stem"), MRFilenameStemProperty() } },
		{ });

	const TSharedRef<FJsonObject> IterateSchema = MRSchema(
		{
			{ TEXT("live_session_id"), MRStringProperty(TEXT("Opaque live Material Runtime session id.")) },
			{ TEXT("scalar_parameters"), MRArrayProperty(ScalarItem, TEXT("Optional scalar batch.")) },
			{ TEXT("vector_parameters"), MRArrayProperty(VectorItem, TEXT("Optional vector batch.")) },
			{ TEXT("texture_parameters"), MRArrayProperty(TextureItem, TEXT("Optional texture batch.")) },
			{ TEXT("capture"), CaptureObjectSchema },
			{ TEXT("expected_previous_hash"), MRStringProperty(TEXT("Optional 32-character hex hash to ensure the baseline matches.")) },
			{ TEXT("require_visual_change"), MRBooleanProperty(TEXT("Optional. If true, rollback if capture hash equals expected_previous_hash.")) }
		},
		{ TEXT("live_session_id") });

	FVFXForgeToolDefinition Inspect; Inspect.ToolsetName = MaterialRuntimeToolsetName; Inspect.Name = TEXT("inspect_actor_material_slots"); Inspect.Description = TEXT("Reads deterministic PrimitiveComponent material slots in an editor or PIE world without mutation."); Inspect.InputSchema = InspectSchema; Inspect.Execute.BindRaw(this, &FVFXForgeMaterialRuntimeToolset::InspectActorMaterialSlots); Definitions.Add(MoveTemp(Inspect));
	FVFXForgeToolDefinition Begin; Begin.ToolsetName = MaterialRuntimeToolsetName; Begin.Name = TEXT("begin_live_material_session"); Begin.Description = TEXT("Attaches a transient Material Instance Dynamic to one actor component slot without saving or compiling assets."); Begin.InputSchema = BeginSchema; Begin.Execute.BindRaw(this, &FVFXForgeMaterialRuntimeToolset::BeginLiveMaterialSession); Definitions.Add(MoveTemp(Begin));
	FVFXForgeToolDefinition Set; Set.ToolsetName = MaterialRuntimeToolsetName; Set.Name = TEXT("set_live_material_parameters"); Set.Description = TEXT("Applies validated scalar, vector, and texture runtime setters to a live MID; this does not verify a rendered frame."); Set.InputSchema = SetSchema; Set.Execute.BindRaw(this, &FVFXForgeMaterialRuntimeToolset::SetLiveMaterialParameters); Definitions.Add(MoveTemp(Set));
	FVFXForgeToolDefinition End; End.ToolsetName = MaterialRuntimeToolsetName; End.Name = TEXT("end_live_material_session"); End.Description = TEXT("Closes a live MID session and optionally restores the exact original material."); End.InputSchema = EndSchema; End.Execute.BindRaw(this, &FVFXForgeMaterialRuntimeToolset::EndLiveMaterialSession); Definitions.Add(MoveTemp(End));
	FVFXForgeToolDefinition CaptureProbe; CaptureProbe.ToolsetName = MaterialRuntimeToolsetName; CaptureProbe.Name = TEXT("capture_live_material_probe"); CaptureProbe.Description = TEXT("Renders an offscreen deterministic thumbnail of the session's static mesh, replacing the active slot with the session's MID. Saves to Project/Saved/VFXForge/MaterialProbes and returns structured validation metrics."); CaptureProbe.InputSchema = CaptureProbeSchema; CaptureProbe.Execute.BindRaw(this, &FVFXForgeMaterialRuntimeToolset::CaptureLiveMaterialProbe); Definitions.Add(MoveTemp(CaptureProbe));
	FVFXForgeToolDefinition Iterate; Iterate.ToolsetName = MaterialRuntimeToolsetName; Iterate.Name = TEXT("iterate_live_material_visual"); Iterate.Description = TEXT("Executes an atomic iteration: validates and applies material parameter changes, captures an offscreen probe, and evaluates the visual result. Supports baseline hash verification and automatic rollback on failure or lack of visual change."); Iterate.InputSchema = IterateSchema; Iterate.Execute.BindRaw(this, &FVFXForgeMaterialRuntimeToolset::IterateLiveMaterialVisual); Definitions.Add(MoveTemp(Iterate));
	for (const FVFXForgeToolDefinition& Definition : Definitions)
	{
		FString Error;
		if (!Registry.RegisterTool(Definition, Error)) UE_LOG(LogTemp, Error, TEXT("Forge failed to register MaterialRuntime.%s: %s"), *Definition.Name, *Error);
	}
}

bool FVFXForgeMaterialRuntimeToolset::InspectActorMaterialSlots(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	return FVFXForgeMaterialRuntimeOperations::InspectActorMaterialSlots(Input, OutResult);
}

bool FVFXForgeMaterialRuntimeToolset::BeginLiveMaterialSession(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	return FVFXForgeMaterialRuntimeOperations::BeginLiveMaterialSession(SessionStore, Input, OutResult);
}

bool FVFXForgeMaterialRuntimeToolset::SetLiveMaterialParameters(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	return FVFXForgeMaterialRuntimeOperations::SetLiveMaterialParameters(SessionStore, Input, OutResult);
}

bool FVFXForgeMaterialRuntimeToolset::EndLiveMaterialSession(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	return FVFXForgeMaterialRuntimeOperations::EndLiveMaterialSession(SessionStore, Input, OutResult);
}

bool FVFXForgeMaterialRuntimeToolset::CaptureLiveMaterialProbe(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	return FVFXForgeVisualProbeOperations::ProbeLiveMaterialSession(SessionStore, Input, OutResult);
}

bool FVFXForgeMaterialRuntimeToolset::IterateLiveMaterialVisual(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	return FVFXForgeMaterialVisualIterationOperations::IterateLiveMaterialVisual(SessionStore, Input, OutResult);
}
