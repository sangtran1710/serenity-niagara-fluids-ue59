#include "VFXForgeNiagaraToolset.h"
#include "VFXForgeNiagaraInputResolver.h"
#include "VFXForgeNiagaraBaker.h"
#include "VFXForgeNiagaraCompileMessages.h"
#include "VFXForgeNiagaraStackAudit.h"
#include "VFXForgeNiagaraStackIssues.h"
#include "VFXForgeNiagaraModuleTarget.h"
#include "VFXForgeNiagaraSimulationAudit.h"
#include "VFXForgeNiagaraInputGuard.h"
#include "VFXForgeNiagaraGpuSimCache.h"
#include "VFXForgeEffectTypeTools.h"
#include "VFXForgeNiagaraAssetTools.h"
#include "VFXForgeNiagaraBatchOperations.h"
#include "VFXForgeNiagaraLookdevCapture.h"
#include "VFXForgeNiagaraHlslPhysicsLinter.h"
#include "VFXForgeNiagaraSimCacheProbe.h"
#include "VFXForgeNiagaraRuntimeContracts.h"
#include "VFXForgeNiagara59Features.h"
#include "VFXForgeNiagaraSystemAssembler.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "VFXForgeNiagaraCurveInputOperations.h"
#include "VFXForgeNiagaraAdvancedStructureOperations.h"
#include "VFXForgeNiagaraInspection.h"
#include "VFXForgeNiagaraLiveComponentInspection.h"
#include "VFXForgeNiagaraInputSourceOperations.h"
#include "VFXForgeNiagaraModuleInputOperations.h"
#include "VFXForgeNiagaraOperations.h"
#include "VFXForgeNiagaraRecipeOperations.h"
#include "VFXForgeNiagaraRecipeInspection.h"
#include "VFXForgeNiagaraRendererOperations.h"
#include "VFXForgeNiagaraStructureOperations.h"
#include "VFXForgeNiagaraTextureUserParameterOperations.h"
#include "VFXForgeNiagaraUserParameterOperations.h"
#include "VFXForgeNiagaraUserParameterInterfaceOperations.h"
#include "VFXForgeToolRegistry.h"

#include "Editor.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "NiagaraComponent.h"
#include "NiagaraCommon.h"
#include "NiagaraEditorModule.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraScript.h"
#include "NiagaraScriptSourceBase.h"
#include "NiagaraSystem.h"
#include "ScopedTransaction.h"
#include "ViewModels/NiagaraSystemViewModel.h"

namespace
{
constexpr TCHAR NiagaraToolsetName[] = TEXT("Niagara");

TSharedRef<FJsonObject> NStrProp(const FString& D)
{
	TSharedRef<FJsonObject> P = MakeShared<FJsonObject>();
	P->SetStringField(TEXT("type"), TEXT("string"));
	P->SetStringField(TEXT("description"), D);
	return P;
}
TSharedRef<FJsonObject> NBoolProp(const FString& D)
{
	TSharedRef<FJsonObject> P = MakeShared<FJsonObject>();
	P->SetStringField(TEXT("type"), TEXT("boolean"));
	P->SetStringField(TEXT("description"), D);
	return P;
}
TSharedRef<FJsonObject> NNumProp(const FString& D)
{
	TSharedRef<FJsonObject> P = MakeShared<FJsonObject>();
	P->SetStringField(TEXT("type"), TEXT("number"));
	P->SetStringField(TEXT("description"), D);
	return P;
}
TSharedRef<FJsonObject> NArrProp(const FString& D)
{
	TSharedRef<FJsonObject> P = MakeShared<FJsonObject>();
	P->SetStringField(TEXT("type"), TEXT("array"));
	P->SetStringField(TEXT("description"), D);
	return P;
}
TSharedRef<FJsonObject> NInputSourceProp(int32 Depth = 0)
{
	TSharedRef<FJsonObject> P = MakeShared<FJsonObject>();
	P->SetStringField(TEXT("type"), TEXT("object"));
	P->SetBoolField(TEXT("additionalProperties"), false);
	auto Fields = MakeShared<FJsonObject>();
	for (const TCHAR* Name : { TEXT("kind"), TEXT("parameter_name"), TEXT("script_path"), TEXT("interface"), TEXT("asset_path") })
		Fields->SetObjectField(Name, NStrProp(TEXT("Source identifier; validated against the exact input by the source writer.")));
	Fields->SetObjectField(TEXT("value"), MakeShared<FJsonObject>());
	auto Properties = MakeShared<FJsonObject>(); Properties->SetStringField(TEXT("type"), TEXT("object"));
	Fields->SetObjectField(TEXT("properties"), Properties); // Explicit dynamic property map; per-class allowlist is enforced by the writer.
	auto Keys = MakeShared<FJsonObject>(); Keys->SetStringField(TEXT("type"), TEXT("array"));
	auto Key = MakeShared<FJsonObject>(); Key->SetStringField(TEXT("type"), TEXT("object")); Key->SetBoolField(TEXT("additionalProperties"), false);
	auto KeyFields = MakeShared<FJsonObject>(); KeyFields->SetObjectField(TEXT("time"), NNumProp(TEXT("Key time.")));
	KeyFields->SetObjectField(TEXT("value"), NNumProp(TEXT("Float value."))); KeyFields->SetObjectField(TEXT("interp"), NStrProp(TEXT("Interpolation.")));
	Key->SetObjectField(TEXT("properties"), KeyFields); Keys->SetObjectField(TEXT("items"), Key); Fields->SetObjectField(TEXT("keys"), Keys);
	if (Depth < FVFXForgeNiagaraInputSourceOperations::MaxDepth)
	{
		auto Inputs = MakeShared<FJsonObject>(); Inputs->SetStringField(TEXT("type"), TEXT("array"));
		auto Entry = MakeShared<FJsonObject>(); Entry->SetStringField(TEXT("type"), TEXT("object")); Entry->SetBoolField(TEXT("additionalProperties"), false);
		auto EntryFields = MakeShared<FJsonObject>(); EntryFields->SetObjectField(TEXT("input_name"), NStrProp(TEXT("Exact child input name.")));
		EntryFields->SetObjectField(TEXT("source"), NInputSourceProp(Depth + 1)); Entry->SetObjectField(TEXT("properties"), EntryFields);
		Inputs->SetObjectField(TEXT("items"), Entry); Fields->SetObjectField(TEXT("inputs"), Inputs);
	}
	P->SetObjectField(TEXT("properties"), Fields);
	P->SetStringField(
		TEXT("description"),
		TEXT("Bounded source tree (max depth 10, max 64 nodes). kind=literal uses value; linked_parameter uses parameter_name; dynamic_input uses script_path and optional inputs:[{input_name,source}]; data_interface uses interface=curve|texture|static_mesh|skeletal_mesh|curl_noise plus optional asset_path and allowlisted properties."));
	return P;
}

TSharedRef<FJsonObject> NUserParameterCategoriesProp()
{
	TSharedRef<FJsonObject> ParameterProperties = MakeShared<FJsonObject>();
	ParameterProperties->SetObjectField(TEXT("name"), NStrProp(TEXT("Existing user parameter name, friendly or User.-qualified.")));
	ParameterProperties->SetObjectField(TEXT("description"), NStrProp(TEXT("Optional editor tooltip. Omit to preserve the current tooltip.")));
	ParameterProperties->SetObjectField(TEXT("advanced"), NBoolProp(TEXT("Optional. Hide this control under advanced display until expanded.")));
	ParameterProperties->SetObjectField(TEXT("ui_min"), NNumProp(TEXT("Optional slider minimum; does not clamp runtime values.")));
	ParameterProperties->SetObjectField(TEXT("ui_max"), NNumProp(TEXT("Optional slider maximum; does not clamp runtime values.")));
	ParameterProperties->SetObjectField(TEXT("clamp_min"), NNumProp(TEXT("Optional editable-value minimum.")));
	ParameterProperties->SetObjectField(TEXT("clamp_max"), NNumProp(TEXT("Optional editable-value maximum.")));

	TSharedRef<FJsonObject> ParameterItem = MakeShared<FJsonObject>();
	ParameterItem->SetStringField(TEXT("type"), TEXT("object"));
	ParameterItem->SetBoolField(TEXT("additionalProperties"), false);
	ParameterItem->SetObjectField(TEXT("properties"), ParameterProperties);
	ParameterItem->SetArrayField(TEXT("required"), { MakeShared<FJsonValueString>(TEXT("name")) });

	TSharedRef<FJsonObject> ParametersArray = MakeShared<FJsonObject>();
	ParametersArray->SetStringField(TEXT("type"), TEXT("array"));
	ParametersArray->SetNumberField(TEXT("minItems"), 1);
	ParametersArray->SetNumberField(TEXT("maxItems"), 64);
	ParametersArray->SetObjectField(TEXT("items"), ParameterItem);

	TSharedRef<FJsonObject> CategoryProperties = MakeShared<FJsonObject>();
	CategoryProperties->SetObjectField(TEXT("name"), NStrProp(TEXT("Visible category label and sort position.")));
	CategoryProperties->SetObjectField(TEXT("parameters"), ParametersArray);

	TSharedRef<FJsonObject> CategoryItem = MakeShared<FJsonObject>();
	CategoryItem->SetStringField(TEXT("type"), TEXT("object"));
	CategoryItem->SetBoolField(TEXT("additionalProperties"), false);
	CategoryItem->SetObjectField(TEXT("properties"), CategoryProperties);
	CategoryItem->SetArrayField(
		TEXT("required"),
		{ MakeShared<FJsonValueString>(TEXT("name")), MakeShared<FJsonValueString>(TEXT("parameters")) });

	TSharedRef<FJsonObject> CategoriesArray = MakeShared<FJsonObject>();
	CategoriesArray->SetStringField(TEXT("type"), TEXT("array"));
	CategoriesArray->SetStringField(
		TEXT("description"),
		TEXT("Complete ordered user-parameter interface. Every exposed parameter must appear exactly once."));
	CategoriesArray->SetNumberField(TEXT("minItems"), 1);
	CategoriesArray->SetNumberField(TEXT("maxItems"), 16);
	CategoriesArray->SetObjectField(TEXT("items"), CategoryItem);
	return CategoriesArray;
}
/**
 * Schema for the curve key array. Spelled out rather than left as a free-form object like the value field
 * of set_niagara_module_input, because a caller that guesses the key shape wrong gets a refusal instead of
 * a curve, and the shape is small enough to describe exactly.
 */
TSharedRef<FJsonObject> NCurveKeysProp()
{
	TSharedRef<FJsonObject> KeyProps = MakeShared<FJsonObject>();
	KeyProps->SetObjectField(TEXT("time"), NNumProp(
		TEXT("Position on the curve's X axis. The dynamic input samples normalised age, so 0 to 1 spans the lifetime. Must be finite and strictly greater than the previous key's time.")));
	TSharedRef<FJsonObject> CurveValue = MakeShared<FJsonObject>();
	CurveValue->SetStringField(
		TEXT("description"),
		TEXT("Finite value matching input_type: number for float; {x,y}, {x,y,z}, {x,y,z,w}, or {r,g,b,a?}."));
	KeyProps->SetObjectField(TEXT("value"), CurveValue);
	KeyProps->SetObjectField(TEXT("interp"), NStrProp(
		TEXT("Optional interpolation leaving this key: linear, cubic or constant. Defaults to cubic, whose tangents are set automatically.")));

	TSharedRef<FJsonObject> KeyItem = MakeShared<FJsonObject>();
	KeyItem->SetStringField(TEXT("type"), TEXT("object"));
	KeyItem->SetBoolField(TEXT("additionalProperties"), false);
	KeyItem->SetObjectField(TEXT("properties"), KeyProps);
	TArray<TSharedPtr<FJsonValue>> KeyRequired;
	KeyRequired.Add(MakeShared<FJsonValueString>(TEXT("time")));
	KeyRequired.Add(MakeShared<FJsonValueString>(TEXT("value")));
	KeyItem->SetArrayField(TEXT("required"), KeyRequired);

	TSharedRef<FJsonObject> P = MakeShared<FJsonObject>();
	P->SetStringField(TEXT("type"), TEXT("array"));
	P->SetStringField(TEXT("description"), FString::Printf(
		TEXT("Required. Curve keys in increasing time order, at least 2 and at most %d."),
		FVFXForgeNiagaraCurveInputOperations::GetMaxKeyCount()));
	P->SetNumberField(TEXT("minItems"), 2);
	P->SetNumberField(TEXT("maxItems"), FVFXForgeNiagaraCurveInputOperations::GetMaxKeyCount());
	P->SetObjectField(TEXT("items"), KeyItem);
	return P;
}

TSharedRef<FJsonObject> NSchema(const TMap<FString, TSharedRef<FJsonObject>>& Props, const TArray<FString>& Req)
{
	TSharedRef<FJsonObject> S = MakeShared<FJsonObject>();
	S->SetStringField(TEXT("type"), TEXT("object"));
	S->SetBoolField(TEXT("additionalProperties"), false);
	TSharedRef<FJsonObject> PO = MakeShared<FJsonObject>();
	for (const auto& P : Props) PO->SetObjectField(P.Key, P.Value);
	const bool bHasAssetPath = Props.Contains(TEXT("asset_path"));
	if (bHasAssetPath && !Props.Contains(TEXT("system_path")))
	{
		PO->SetObjectField(TEXT("system_path"), NStrProp(TEXT("Legacy alias for canonical asset_path.")));
	}
	S->SetObjectField(TEXT("properties"), PO);
	TArray<TSharedPtr<FJsonValue>> RArr;
	for (const auto& R : Req)
	{
		if (bHasAssetPath && R == TEXT("asset_path")) continue;
		RArr.Add(MakeShared<FJsonValueString>(R));
	}
	S->SetArrayField(TEXT("required"), RArr);
	return S;
}

TSharedRef<FJsonObject> NError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> E = MakeShared<FJsonObject>();
	E->SetBoolField(TEXT("success"), false);
	E->SetStringField(TEXT("error_code"), Code);
	E->SetStringField(TEXT("error_message"), Message);
	return E;
}

bool EnsureGT(TSharedPtr<FJsonObject>& Out)
{
	if (IsInGameThread()) return true;
	Out = NError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara tools must execute on the game thread."));
	return false;
}

/**
 * Reads an optional positive-integer cap, rejecting values that are not whole numbers.
 *
 * A fractional or negative limit is a caller mistake, not something to silently round: reporting it
 * is more useful than quietly inspecting a different amount than was asked for. Values above the
 * hard cap are clamped by the inspection layer rather than rejected here.
 */
bool NReadLimit(
	const TSharedPtr<FJsonObject>& In,
	const FString& Field,
	const int32 Fallback,
	int32& OutValue,
	TSharedPtr<FJsonObject>& Out)
{
	OutValue = Fallback;
	if (!In.IsValid() || !In->HasField(Field))
	{
		return true;
	}

	double Requested = 0.0;
	if (!In->TryGetNumberField(Field, Requested)
		|| !FMath::IsFinite(Requested)
		|| Requested < 1.0
		|| FMath::FloorToDouble(Requested) != Requested)
	{
		Out = NError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(TEXT("%s must be a positive integer."), *Field));
		return false;
	}

	OutValue = Requested >= static_cast<double>(MAX_int32)
		? MAX_int32
		: FMath::FloorToInt(Requested);
	return true;
}

void CollectLinkedParameters(const TSharedPtr<FJsonObject>& Source, TArray<FString>& OutNames)
{
	if (!Source.IsValid()) return;
	FString Kind;
	Source->TryGetStringField(TEXT("kind"), Kind);
	if (Kind.Equals(TEXT("linked_parameter"), ESearchCase::IgnoreCase))
	{
		FString ParameterName;
		if (Source->TryGetStringField(TEXT("parameter_name"), ParameterName) && !ParameterName.IsEmpty()) OutNames.AddUnique(ParameterName);
	}
	const TArray<TSharedPtr<FJsonValue>>* Inputs = nullptr;
	if (Source->TryGetArrayField(TEXT("inputs"), Inputs) && Inputs)
	{
		for (const TSharedPtr<FJsonValue>& Input : *Inputs)
		{
			const TSharedPtr<FJsonObject>* InputObject = nullptr;
			const TSharedPtr<FJsonObject>* NestedSource = nullptr;
			if (Input.IsValid() && Input->TryGetObject(InputObject) && InputObject && *InputObject
				&& (*InputObject)->TryGetObjectField(TEXT("source"), NestedSource) && NestedSource && *NestedSource)
			{
				CollectLinkedParameters(*NestedSource, OutNames);
			}
		}
	}
}

void AppendDirectKillWarning(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Out)
{
	if (!Out.IsValid() || !Out->GetBoolField(TEXT("success"))) return;
	FString ModuleName;
	FString InputName;
	const TSharedPtr<FJsonObject>* Source = nullptr;
	if (!Input.IsValid() || !Input->TryGetStringField(TEXT("module_name"), ModuleName)
		|| !ModuleName.Contains(TEXT("kill"), ESearchCase::IgnoreCase)
		|| !Input->TryGetStringField(TEXT("input_name"), InputName)
		|| !Input->TryGetObjectField(TEXT("source"), Source) || !Source || !*Source) return;
	TArray<FString> LinkedParameters;
	CollectLinkedParameters(*Source, LinkedParameters);
	if (LinkedParameters.IsEmpty()) return;
	TArray<TSharedPtr<FJsonValue>> Warnings;
	const TArray<TSharedPtr<FJsonValue>>* ExistingWarnings = nullptr;
	if (Out->TryGetArrayField(TEXT("warnings"), ExistingWarnings) && ExistingWarnings) Warnings = *ExistingWarnings;
	for (const FString& Parameter : LinkedParameters)
	{
		TSharedRef<FJsonObject> Warning = MakeShared<FJsonObject>();
		Warning->SetStringField(TEXT("code"), TEXT("PARAMETER_FEEDS_KILL_CONDITION"));
		Warning->SetStringField(TEXT("module"), ModuleName);
		Warning->SetStringField(TEXT("path"), FString::Printf(TEXT("%s -> %s.%s"), *Parameter, *ModuleName, *InputName));
		Warning->SetStringField(TEXT("message"), TEXT("This edit links a parameter into a kill condition; verify the comparison and resulting live particle count."));
		Warnings.Add(MakeShared<FJsonValueObject>(Warning));
	}
	Out->SetArrayField(TEXT("warnings"), Warnings);
}
} // namespace

void FVFXForgeNiagaraToolset::RegisterTools(FVFXForgeToolRegistry& Registry)
{
	VFXForgeNiagaraBaker::Register(Registry);
	VFXForgeNiagaraStackAudit::Register(Registry);
	VFXForgeNiagaraStackIssues::Register(Registry);
	FVFXForgeNiagaraCurveInputOperations::RegisterCurveHelpers(Registry);
	VFXForgeNiagaraSimulationAudit::Register(Registry);
	VFXForgeNiagaraInputGuard::Register(Registry);
	VFXForgeEffectTypeTools::Register(Registry);
	VFXForgeNiagaraAssetTools::Register(Registry);
	TSharedRef<FJsonObject> XYZProp = MakeShared<FJsonObject>();
	{
		XYZProp->SetStringField(TEXT("type"), TEXT("object"));
		TSharedRef<FJsonObject> P = MakeShared<FJsonObject>();
		P->SetObjectField(TEXT("x"), NNumProp(TEXT("X")));
		P->SetObjectField(TEXT("y"), NNumProp(TEXT("Y")));
		P->SetObjectField(TEXT("z"), NNumProp(TEXT("Z")));
		XYZProp->SetObjectField(TEXT("properties"), P);
	}

	struct FEntry
	{
		FString Name;
		FString Desc;
		TSharedRef<FJsonObject> Schema;
		bool (FVFXForgeNiagaraToolset::*Method)(const TSharedPtr<FJsonObject>&, TSharedPtr<FJsonObject>&) const;
	};

	TArray<FEntry> Entries =
	{
		{
			TEXT("spawn_niagara_system"),
			TEXT("Spawn a NiagaraActor in the editor level from a Niagara System asset path."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the UNiagaraSystem asset.")) },
			          { TEXT("label"), NStrProp(TEXT("Optional Outliner label.")) },
			          { TEXT("location"), XYZProp } },
			        { TEXT("asset_path") }),
			&FVFXForgeNiagaraToolset::SpawnNiagaraSystem
		},
		{
			TEXT("set_niagara_parameter"),
			TEXT("Set a named user-exposed parameter on a live NiagaraActor. param_type: float | int | bool | vec3 | color."),
			NSchema({ { TEXT("label"), NStrProp(TEXT("Actor label.")) },
			          { TEXT("param_name"), NStrProp(TEXT("Exact parameter name.")) },
			          { TEXT("param_type"), NStrProp(TEXT("float | int | bool | vec3 | color")) },
			          { TEXT("value"), MakeShared<FJsonObject>() } },
			        { TEXT("label"), TEXT("param_name"), TEXT("param_type"), TEXT("value") }),
			&FVFXForgeNiagaraToolset::SetNiagaraParameter
		},
		{
			TEXT("clear_niagara_parameter_override"),
			TEXT("Clear an instance float override on one NiagaraActor and restore the System default. Float only. Resets simulation if active, preserves pause, and does not save. Duplicate labels are refused; absent overrides are a no-op."),
			NSchema({ { TEXT("label"), NStrProp(TEXT("Actor label.")) },
			          { TEXT("param_name"), NStrProp(TEXT("Exact parameter name.")) },
			          { TEXT("param_type"), NStrProp(TEXT("float")) } },
			        { TEXT("label"), TEXT("param_name"), TEXT("param_type") }),
			&FVFXForgeNiagaraToolset::ClearNiagaraParameterOverride
		},
		{
			TEXT("get_niagara_parameter"),
			TEXT("Query metadata of a named user parameter on a NiagaraActor."),
			NSchema({ { TEXT("label"), NStrProp(TEXT("Actor label.")) },
			          { TEXT("param_name"), NStrProp(TEXT("Parameter name.")) },
			          { TEXT("param_type"), NStrProp(TEXT("Parameter type hint.")) } },
			        { TEXT("label"), TEXT("param_name"), TEXT("param_type") }),
			&FVFXForgeNiagaraToolset::GetNiagaraParameter
		},
		{
			TEXT("activate_system"),
			TEXT("Activate or deactivate a NiagaraActor."),
			NSchema({ { TEXT("label"), NStrProp(TEXT("Actor label.")) },
			          { TEXT("activate"), NBoolProp(TEXT("true to activate, false to deactivate.")) } },
			        { TEXT("label") }),
			&FVFXForgeNiagaraToolset::ActivateSystem
		},
		{
			TEXT("list_user_parameters"),
			TEXT("List all user-exposed parameters defined on a Niagara System asset."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the UNiagaraSystem asset.")) } },
			        { TEXT("asset_path") }),
			&FVFXForgeNiagaraToolset::ListUserParameters
		},
		{
			TEXT("restart_system"),
			TEXT("Force-restart a NiagaraActor's simulation (reset to initial state)."),
			NSchema({ { TEXT("label"), NStrProp(TEXT("Actor label.")) } },
			        { TEXT("label") }),
			&FVFXForgeNiagaraToolset::RestartSystem
		},
		{
			TEXT("compile_niagara_system"),
			TEXT("Request compilation and report compile-only script statuses. Does not validate stack/DI bindings, save the asset or guarantee GPU shader compilation has finished. Follow with VFXReview.get_niagara_compile_diagnostics for combined compile plus stack validation."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to an existing UNiagaraSystem asset.")) },
			          { TEXT("force"), NBoolProp(TEXT("Force a compile even when the asset appears up to date; default false.")) } },
			        { TEXT("asset_path") }),
			&FVFXForgeNiagaraToolset::CompileNiagaraSystem
		},
		{
			TEXT("set_niagara_preview_simulation"),
			TEXT("Pause, play, or reset the preview NiagaraComponent in an already-open Niagara System editor. Does not control the Sequencer timeline or a level actor."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the Niagara System open in a Niagara editor.")) },
			          { TEXT("playing"), NBoolProp(TEXT("Optional: true to unpause, false to pause the preview component.")) },
			          { TEXT("reset"), NBoolProp(TEXT("Optional: true to reinitialize the preview simulation.")) } },
			        { TEXT("asset_path") }),
			&FVFXForgeNiagaraToolset::SetNiagaraPreviewSimulation
		},
		{
			TEXT("inspect_niagara_components"),
			TEXT("Read live NiagaraComponents owned by one loaded level actor. Reports component state, transforms, bounds, instance user-parameter values, and per-emitter live particle counts without opening a review session or Niagara editor tab."),
			NSchema({ { TEXT("actor_label"), NStrProp(TEXT("Exact actor label. Provide this or actor_object_path.")) },
			          { TEXT("actor_object_path"), NStrProp(TEXT("Exact loaded actor object path, including PersistentLevel path. Provide this or actor_label.")) },
			          { TEXT("component_name"), NStrProp(TEXT("Optional exact NiagaraComponent name filter.")) } },
		        {}),
			&FVFXForgeNiagaraToolset::InspectNiagaraComponents
		},
		{
			TEXT("author_magic_circle_system"),
			FString::Printf(
				TEXT("Create the magic-circle Niagara System: two flat plane-mesh ground layers ")
				TEXT("(glyph and ring) with additive unlit emissive materials, plus one spark fountain layer. ")
				TEXT("Not tutorial parity: the glyph layer is a procedural placeholder disc, not authored glyph ")
				TEXT("artwork, its assets are named *GlyphPlaceholder, and the result reports ")
				TEXT("placeholder_glyph=true with tutorial_parity=false. ")
				TEXT("Create-only: destinations must not already exist, and no pre-existing asset is modified. ")
				TEXT("Writes only under %s."),
				FVFXForgeNiagaraRecipeOperations::GetAllowedPathPrefix()),
			NSchema({ { TEXT("folder_path"), NStrProp(FString::Printf(
			                TEXT("Destination folder. Must be %s or a folder beneath it."),
			                FVFXForgeNiagaraRecipeOperations::GetAllowedPathPrefix())) },
			          { TEXT("system_name"), NStrProp(TEXT("Bare asset name for the Niagara System. No path separators or dots. Derived material, instance and emitter names are prefixed from it.")) },
			          { TEXT("save_assets"), NBoolProp(TEXT("Save the newly created packages to disk. Default false; when false the assets exist in memory only.")) },
			          { TEXT("overwrite_existing"), NBoolProp(TEXT("Default false. Create-only is enforced regardless: when a destination already exists the call reports the collisions and modifies nothing, even if this is true.")) } },
			        { TEXT("folder_path"), TEXT("system_name") }),
			&FVFXForgeNiagaraToolset::AuthorMagicCircleSystem
		},
		{
			TEXT("add_niagara_user_parameter"),
			FString::Printf(
				TEXT("Add one new exposed user parameter to an existing Niagara System, set its initial default, compile, and optionally save. Supported param_type: %s. This is add-only: any existing parameter with the same name is refused even when its type differs. Writes only /Game/ assets and removes the new parameter again if compile or save fails."),
				*FString::Join(FVFXForgeNiagaraUserParameterOperations::GetSupportedParameterTypes(), TEXT(" | "))),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("param_name"), NStrProp(TEXT("New user parameter name, friendly or User.-qualified.")) },
			          { TEXT("param_type"), NStrProp(FString::Printf(
			                TEXT("New parameter type: %s."),
			                *FString::Join(FVFXForgeNiagaraUserParameterOperations::GetSupportedParameterTypes(), TEXT(" | ")))) },
			          { TEXT("value"), MakeShared<FJsonObject>() },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save after a successful compile; false keeps the new parameter in memory only.")) } },
			        { TEXT("asset_path"), TEXT("param_name"), TEXT("param_type"), TEXT("value"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::AddUserParameter
		},
		{
			TEXT("remove_niagara_user_parameter"),
			TEXT("Remove exactly one exposed user parameter from an existing Niagara System, then compile the full system and optionally save. The caller must provide the exact current Unreal type name returned by get_niagara_user_parameter_defaults (for example NiagaraFloat, LinearColor or StaticMesh); a stale name or type removes nothing. Supports any stored parameter type, writes only /Game/ assets, and restores the complete exposed-parameter store if compile or save fails."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("param_name"), NStrProp(TEXT("Existing user parameter name, friendly or User.-qualified.")) },
			          { TEXT("expected_type_name"), NStrProp(TEXT("Exact current Unreal type name reported by get_niagara_user_parameter_defaults, such as NiagaraFloat, LinearColor or StaticMesh.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save after a successful full-system compile; false keeps the removal in memory only.")) } },
			        { TEXT("asset_path"), TEXT("param_name"), TEXT("expected_type_name"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::RemoveUserParameter
		},
		{
			TEXT("set_niagara_user_parameter_default"),
			FString::Printf(
				TEXT("Change the stored default of one user parameter that already exists on an existing ")
				TEXT("Niagara System asset, then compile and optionally save. Supported param_type: %s. ")
				TEXT("Unlike set_niagara_parameter, which only affects a live actor for the current ")
				TEXT("session, this writes the asset so the value survives a restart. ")
				TEXT("Edits existing parameters only: the parameter must already be present with the ")
				TEXT("declared type, and none is added, removed or retyped. Module inputs and renderer ")
				TEXT("properties are out of scope. Writes only /Game/ assets. The previous value is ")
				TEXT("snapshotted first, so a failed compile or save restores it and the asset is left ")
				TEXT("as it was found."),
				*FString::Join(FVFXForgeNiagaraUserParameterOperations::GetSupportedParameterTypes(), TEXT(" | "))),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("param_name"), NStrProp(TEXT("Existing user parameter name, either the friendly form or the fully qualified User. form.")) },
			          { TEXT("param_type"), NStrProp(FString::Printf(
			                TEXT("Declared type of the existing parameter: %s. Must match the parameter's actual type."),
			                *FString::Join(FVFXForgeNiagaraUserParameterOperations::GetSupportedParameterTypes(), TEXT(" | ")))) },
			          { TEXT("value"), MakeShared<FJsonObject>() },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save the Niagara System package after a successful compile. When false the new default exists in memory only.")) } },
			        { TEXT("asset_path"), TEXT("param_name"), TEXT("param_type"), TEXT("value"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::SetUserParameterDefault
		},
		{
			TEXT("get_niagara_user_parameter_defaults"),
			FString::Printf(
				TEXT("Read the stored default values of the user parameters on an existing Niagara System ")
				TEXT("asset, so a value can be seen before it is changed. Call this before ")
				TEXT("set_niagara_user_parameter_default: the param_type returned here is the same string ")
				TEXT("that tool expects, and the value shows what the edit would replace. Unlike ")
				TEXT("list_user_parameters, which reports names and types only, this decodes values for ")
				TEXT("param_type %s; parameters of other types are still listed, with value_supported false ")
				TEXT("and a null value, so the response describes the whole interface. Omit param_name to ")
				TEXT("read every parameter. Reads the asset default, not a live actor's current value; use ")
				TEXT("get_niagara_parameter for that. Module inputs and renderer properties are out of ")
				TEXT("scope. Read-only: nothing is modified, so no analysis_id is needed."),
				*FString::Join(FVFXForgeNiagaraUserParameterOperations::GetSupportedParameterTypes(), TEXT(" | "))),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("param_name"), NStrProp(TEXT("Optional. Report just this user parameter, either the friendly form or the fully qualified User. form. Omit to report every exposed parameter.")) } },
			        { TEXT("asset_path") }),
			&FVFXForgeNiagaraToolset::GetUserParameterDefaults
		},
		{
			TEXT("add_niagara_texture_user_parameter"),
			TEXT("Create one exposed NiagaraDataInterfaceTexture User parameter on an existing /Game/ Niagara System, optionally bind a default UTexture, compile, read back its exact DI class/path, and optionally save. This is narrowly typed: it cannot create arbitrary data interfaces."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("Canonical /Game/ object path of the existing UNiagaraSystem. Runtime also accepts legacy system_path. Niagara dispatch rewrites a lone system_path into asset_path before the tool runs, so HTTP sends asset_path only. When both fields are present they must be the same nonempty path. NSchema keeps asset_path off the required list and adds system_path as the legacy alias property.")) },
			          { TEXT("parameter_name"), NStrProp(TEXT("New or existing texture user parameter name; an optional User. prefix is normalized.")) },
			          { TEXT("default_texture_path"), NStrProp(TEXT("Optional UTexture default asset path. Omit to preserve an existing Texture-DI default or create an unbound one.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Optional, default false. Save only after compile and exact Texture-DI readback succeed.")) } },
		        { TEXT("asset_path"), TEXT("parameter_name") }),
			&FVFXForgeNiagaraToolset::AddTextureUserParameter
		},
		{
			TEXT("get_niagara_texture_user_parameter"),
			TEXT("Read the UTexture asset bound to an existing NiagaraDataInterfaceTexture user parameter on a Niagara System asset. Read-only and reports the exact stored asset path."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("Path to an existing UNiagaraSystem asset.")) },
			          { TEXT("param_name"), NStrProp(TEXT("Existing texture data-interface user parameter, friendly or User.-qualified.")) } },
			        { TEXT("asset_path"), TEXT("param_name") }),
			&FVFXForgeNiagaraToolset::GetTextureUserParameter
		},
		{
			TEXT("set_niagara_texture_user_parameter"),
			TEXT("Bind a UTexture asset to an existing NiagaraDataInterfaceTexture user parameter on an existing /Game/ Niagara System, compile, verify exact readback, and optionally save. The previous texture is restored on compile, readback, or save failure."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("param_name"), NStrProp(TEXT("Existing texture data-interface user parameter, friendly or User.-qualified.")) },
			          { TEXT("texture_path"), NStrProp(TEXT("Asset path to the UTexture to bind.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save after successful compile and readback; false keeps the binding in memory only.")) } },
			        { TEXT("asset_path"), TEXT("param_name"), TEXT("texture_path"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::SetTextureUserParameter
		},
		{
			TEXT("configure_niagara_user_parameter_interface"),
			TEXT("Replace the editor-facing hierarchy of an existing Niagara System's exposed user parameters using UE 5.7 categories and explicit order. Every current parameter must appear exactly once. Optional per-parameter tooltip, advanced-display flag, slider range and clamp metadata are applied in the same transaction. Parameter names, types, defaults, bindings and runtime values are never changed. The previous hierarchy and metadata are restored if compile or save fails."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("categories"), NUserParameterCategoriesProp() },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save the hierarchy and metadata after a successful compile.")) } },
			        { TEXT("asset_path"), TEXT("categories"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::ConfigureUserParameterInterface
		},
		{
			TEXT("inspect_niagara_system"),
			FString::Printf(
				TEXT("Read the structure of a Niagara System asset: emitter handles with their ")
				TEXT("simulation settings, the ordered module stack of every stage (system spawn/update, ")
				TEXT("emitter spawn/update, particle spawn/update, event handlers, simulation stages), ")
				TEXT("renderers with the materials and meshes they resolve to, exposed user parameters with asset defaults (not runtime overrides), system fixed bounds, ")
				TEXT("and the editor overview graph node counts. Read-only: nothing is modified, so no ")
				TEXT("analysis_id is needed. Results are capped at %d emitters and %d module entries in ")
				TEXT("total across all stages; raise max_emitters / max_modules up to %d / %d if the ")
				TEXT("response reports truncation."),
				FVFXForgeNiagaraInspection::DefaultMaxEmitters,
				FVFXForgeNiagaraInspection::DefaultMaxModules,
				FVFXForgeNiagaraInspection::HardMaxEmitters,
				FVFXForgeNiagaraInspection::HardMaxModules),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the UNiagaraSystem asset.")) },
			          { TEXT("max_emitters"), NNumProp(FString::Printf(
			                TEXT("Max emitters to report. Default %d, clamped to %d."),
			                FVFXForgeNiagaraInspection::DefaultMaxEmitters,
			                FVFXForgeNiagaraInspection::HardMaxEmitters)) },
			          { TEXT("max_modules"), NNumProp(FString::Printf(
			                TEXT("Max module entries to report across all emitters and stages combined. Default %d, clamped to %d."),
			                FVFXForgeNiagaraInspection::DefaultMaxModules,
			                FVFXForgeNiagaraInspection::HardMaxModules)) } },
			        { TEXT("asset_path") }),
			&FVFXForgeNiagaraToolset::InspectNiagaraSystem
		},
		{
			TEXT("inspect_niagara_script_graph"),
			FString::Printf(
				TEXT("Read a Niagara module, Dynamic Input or scratch-pad script graph down to nodes, pins, links, defaults, called scripts, Data Interfaces and Custom HLSL. The result includes graph and HLSL fingerprints and compile state. Read-only. Defaults: %d nodes and %d pins per node; hard caps %d and %d."),
				FVFXForgeNiagaraInspection::DefaultMaxScriptNodes,
				FVFXForgeNiagaraInspection::DefaultMaxPinsPerNode,
				FVFXForgeNiagaraInspection::HardMaxScriptNodes,
				FVFXForgeNiagaraInspection::HardMaxPinsPerNode),
			NSchema({ { TEXT("script_path"), NStrProp(TEXT("UNiagaraScript object path reported by inspect_niagara_system or get_niagara_module_inputs; embedded scratch-pad paths are accepted.")) },
			          { TEXT("max_nodes"), NNumProp(TEXT("Optional positive node cap.")) },
			          { TEXT("max_pins_per_node"), NNumProp(TEXT("Optional positive per-node pin cap.")) } },
			        { TEXT("script_path") }),
			&FVFXForgeNiagaraToolset::InspectNiagaraScriptGraph
		},
		{
			TEXT("export_niagara_recipe"),
			FString::Printf(
				TEXT("Export a disk-backed, read-only reconstruction recipe for a Niagara System. Aggregates complete system/emitter structure, effective module inputs and nested source trees, curve/Data Interface data, all renderer properties and bindings, project Scratch Module graphs and Custom HLSL, material-instance parent chains and base material graphs, plus recursive Asset Registry dependencies. Writes only a JSON report under Saved/VFXForge/Recipes and never saves or mutates the asset. Engine/plugin module graphs are referenced by path unless include_engine_script_graphs is true. Dependency cap defaults to %d and is hard-capped at %d; coverage reports every omission or truncation."),
				FVFXForgeNiagaraRecipeInspection::DefaultMaxDependencies,
				FVFXForgeNiagaraRecipeInspection::HardMaxDependencies),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the UNiagaraSystem asset.")) },
			          { TEXT("include_engine_script_graphs"), NBoolProp(TEXT("When true, also serializes referenced /Engine and plugin Niagara module graphs; defaults to false.")) },
			          { TEXT("max_dependencies"), NNumProp(TEXT("Optional positive cap for recursively visited packages.")) } },
			        { TEXT("asset_path") }),
			&FVFXForgeNiagaraToolset::ExportNiagaraRecipe
		},
		{
			TEXT("get_niagara_module_inputs"),
			FString::Printf(
				TEXT("Read the current input values of the modules in a Niagara System asset, so an emitter, ")
				TEXT("stage, module and value are all understood before anything is changed. Where ")
				TEXT("inspect_niagara_system reports which modules a stack contains, this reports what each ")
				TEXT("module's inputs are set to and, just as importantly, where each value comes from: ")
				TEXT("source is rapid_iteration for a plain local value, override_pin for a value held on the ")
				TEXT("module's override pin, linked_parameter when the input reads another parameter, ")
				TEXT("dynamic_input or custom_expression when it is computed at run time, object_value for a ")
				TEXT("data interface or asset, and script_default when the input has never been touched. ")
				TEXT("Visibility: legacy is_hidden is graph_input_filter_only, NOT UI visibility or runtime activity. ")
				TEXT("Use is_hidden_in_stack for native editor visibility: true/false from an existing live stack, ")
				TEXT("null when no matching live entry is available (including traversal limits). Never interpret null as visible. ")
				TEXT("Values are decoded for float, int32, bool, enum, Vector2/3/4, Position, Quat and ")
				TEXT("LinearColor; other types are still listed with value_supported false and a null value, ")
				TEXT("as are the sources that hold no stored value. Narrow the walk with emitter_name, ")
				TEXT("stage_label and module_name, which match the names inspect_niagara_system reports; pass ")
				TEXT("System as emitter_name for the system spawn/update stacks. A filter that matches nothing ")
				TEXT("is an error, not an empty result. Read-only: nothing is modified, so no analysis_id is ")
				TEXT("needed. Call this before set_niagara_module_input, which edits one of these inputs and ")
				TEXT("expects the emitter, stage, module, input and type names reported here. Capped at %d module ")
				TEXT("entries and %d inputs per module; raise max_modules / max_inputs_per_module up to ")
				TEXT("%d / %d if the response reports truncation."),
				FVFXForgeNiagaraInspection::DefaultMaxModules,
				FVFXForgeNiagaraInspection::DefaultMaxInputsPerModule,
				FVFXForgeNiagaraInspection::HardMaxModules,
				FVFXForgeNiagaraInspection::HardMaxInputsPerModule),
			NSchema({ { TEXT("view"), NStrProp(TEXT("raw (default, backward compatible) or resolved: one-stop constants, configured random bounds and independent curve channel summaries. Never labels configuration as observed particle state.")) },
                      { TEXT("resolution_context"), [](){auto P=MakeShared<FJsonObject>();P->SetStringField(TEXT("type"),TEXT("object"));P->SetBoolField(TEXT("additionalProperties"),false);auto Props=MakeShared<FJsonObject>();Props->SetObjectField(TEXT("scope"),NStrProp(TEXT("asset (default), component or niagara_preview. A failed requested context never silently becomes asset context.")));Props->SetObjectField(TEXT("component_path"),NStrProp(TEXT("Exact loaded NiagaraComponent object path; required for component context.")));Props->SetObjectField(TEXT("expected_world_package"),NStrProp(TEXT("Optional exact expected world package.")));P->SetObjectField(TEXT("properties"),Props);return P;}() },
                      { TEXT("include_source_tree"), NBoolProp(TEXT("Resolved view only: include original source trees; default false.")) },
                      { TEXT("include_renderers"), NBoolProp(TEXT("Resolved view only: include emitter renderer inspection in the same response.")) },
                      { TEXT("curve_samples"), [](){auto P=MakeShared<FJsonObject>();P->SetStringField(TEXT("type"),TEXT("array"));auto N=MakeShared<FJsonObject>();N->SetStringField(TEXT("type"),TEXT("number"));P->SetObjectField(TEXT("items"),N);P->SetNumberField(TEXT("maxItems"),32);P->SetStringField(TEXT("description"),TEXT("Explicit curve-domain coordinates, not automatically seconds."));return P;}() },
                      { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the UNiagaraSystem asset.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Optional. Emitter handle name or unique emitter name, or System for the system spawn/update stacks. Omit to read every emitter and the system stages.")) },
			          { TEXT("stage_label"), NStrProp(TEXT("Optional. Stage label as reported by inspect_niagara_system, e.g. ParticleUpdate. Omit to read every stage.")) },
			          { TEXT("module_name"), NStrProp(TEXT("Optional. Module function name as reported by inspect_niagara_system. Omit to read every module.")) },
			          { TEXT("max_modules"), NNumProp(FString::Printf(
			                TEXT("Max module entries to report across all emitters and stages combined. Default %d, clamped to %d."),
			                FVFXForgeNiagaraInspection::DefaultMaxModules,
			                FVFXForgeNiagaraInspection::HardMaxModules)) },
			          { TEXT("max_inputs_per_module"), NNumProp(FString::Printf(
			                TEXT("Max inputs to report for each module. Default %d, clamped to %d."),
			                FVFXForgeNiagaraInspection::DefaultMaxInputsPerModule,
			                FVFXForgeNiagaraInspection::HardMaxInputsPerModule)) },
			          { TEXT("max_source_depth"), NNumProp(FString::Printf(
			                TEXT("Maximum nested Dynamic Input depth. Default %d, clamped to %d."),
			                FVFXForgeNiagaraInspection::DefaultMaxSourceDepth,
			                FVFXForgeNiagaraInspection::HardMaxSourceDepth)) },
			          { TEXT("max_source_nodes_per_input"), NNumProp(FString::Printf(
			                TEXT("Maximum source-tree nodes per module input. Default %d, clamped to %d."),
			                FVFXForgeNiagaraInspection::DefaultMaxSourceNodesPerInput,
			                FVFXForgeNiagaraInspection::HardMaxSourceNodesPerInput)) } },
			        { TEXT("asset_path") }),
			&FVFXForgeNiagaraToolset::GetModuleInputs
		},
		{
			TEXT("set_niagara_module_input"),
			FString::Printf(
				TEXT("Change the value of one module input on an existing Niagara System asset, then compile ")
				TEXT("and optionally save. This is the tool that makes an emitter's behaviour editable: spawn ")
				TEXT("rate, lifetime, velocity, colour and size all live on module inputs rather than on user ")
				TEXT("parameters. Call get_niagara_module_inputs first and use the emitter, stage, module and ")
				TEXT("input names it reports; all four are required, because a partially named target could ")
				TEXT("match more than one module. Runtime values must be Module.* inputs; a direct compile-time ")
				TEXT("switch is also writable when inspection marks is_static_switch_input=true. Inspection ")
				TEXT("also lists what a module reads from elsewhere, such as Emitter.Age or Particles.Position, ")
				TEXT("and those belong to whatever writes them rather than to this module. Supported ")
				TEXT("input_type: %s. Use the write_type reported for that input. Enum values are sent by entry ")
				TEXT("name, for example Torus, never by integer. Runtime values are written as the stage ")
				TEXT("script's rapid iteration constant, and the constant is created when the input has none ")
				TEXT("yet, so an input still sitting on its module default can be set. Refuses rather than ")
				TEXT("rewrites when get_niagara_module_inputs reports a source other than rapid_iteration or ")
				TEXT("script_default: a dynamic input, linked parameter, custom expression or local override ")
				TEXT("pin is graph an artist built, and this tool will not delete it. Adding or removing ")
				TEXT("modules, emitters and renderers is out of scope, as are data interface and object ")
				TEXT("inputs. Static enum selectors and boolean checkbox switches are written to their exact ")
				TEXT("function-call static-switch pin and ")
				TEXT("compiled immediately. Writes only /Game/ assets. The previous state is snapshotted first, so a failed ")
				TEXT("compile or save restores it, and a constant this call created is removed again."),
				*FString::Join(FVFXForgeNiagaraModuleInputOperations::GetSupportedInputTypes(), TEXT(" | "))),
			NSchema({ { TEXT("allow_live_editor"), NBoolProp(TEXT("Optional false by default. Allow writing through the exact active SystemAsset view model and refresh the existing stack. Refuses active transactions/compiles; use save_asset=false if artist changes are dirty.")) }, { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Required. Emitter handle name or unique emitter name, or System for the system spawn/update stacks.")) },
			          { TEXT("stage"), NStrProp(TEXT("Required. Stage label as reported by get_niagara_module_inputs, e.g. ParticleUpdate, EmitterSpawn, SystemUpdate.")) },
			          { TEXT("module_name"), NStrProp(TEXT("Required. Module function name as reported by get_niagara_module_inputs.")) },
			          { TEXT("input_name"), NStrProp(TEXT("Required. Input name as reported by get_niagara_module_inputs, e.g. Module.SpawnRate.")) },
			          { TEXT("input_type"), NStrProp(FString::Printf(
			                TEXT("Writer alias from get_niagara_module_inputs.write_type: %s."),
			                *FString::Join(FVFXForgeNiagaraModuleInputOperations::GetSupportedInputTypes(), TEXT(" | ")))) },
			          { TEXT("lock_unmodified_inputs"), NBoolProp(TEXT("Optional numeric rapid-iteration literal guard. Requires a fresh capture_niagara_input_guard token and save_asset=false; protects other targeted-stage RI bytes and inspected graph fields, not the entire system.")) },
			          { TEXT("input_guard_token"), NStrProp(TEXT("One-use token returned by capture_niagara_input_guard; requires lock_unmodified_inputs=true.")) },
			          { TEXT("value"), MakeShared<FJsonObject>() },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save the Niagara System package after a successful compile. When false the new value exists in memory only.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("stage"), TEXT("module_name"),
			          TEXT("input_name"), TEXT("input_type"), TEXT("value"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::SetModuleInput
		},
		{
			TEXT("set_niagara_module_input_source"),
			TEXT("Set one module input from a bounded source tree: literal, linked user parameter, nested Dynamic Input, or an allowlisted Data Interface. Existing source graph on that exact input is replaced inside a transaction. Trees are capped at 10 levels and 64 source nodes. Data Interfaces are limited to curve, texture, static mesh, skeletal mesh and curl noise with per-class property allowlists. A scalar curve Data Interface may include keys:[{time,value,interp}] to author its FRichCurve directly. Compile/save failure restores the previous graph."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Emitter handle or unique name, or System.")) },
			          { TEXT("stage"), NStrProp(TEXT("Exact stage label reported by get_niagara_module_inputs.")) },
			          { TEXT("module_name"), NStrProp(TEXT("Exact module function name reported by get_niagara_module_inputs.")) },
			          { TEXT("input_name"), NStrProp(TEXT("Exact or unqualified module input name.")) },
			          { TEXT("expected_input_type"), NStrProp(TEXT("Optional type precondition, e.g. float, Vector2D, LinearColor or a Data Interface class name.")) },
			          { TEXT("source"), NInputSourceProp() },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save after successful compile; false keeps the graph edit in memory.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("stage"), TEXT("module_name"), TEXT("input_name"), TEXT("source"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::SetModuleInputSource
		},
		{
			TEXT("set_niagara_module_input_random_range"),
			TEXT("Convenience wrapper that attaches the UE 5.7 native uniform Random Range Dynamic Input and writes Minimum/Maximum. Supports float, int, vec2, vec3, vec4 and color; internally uses set_niagara_module_input_source and the same transaction, compile, save and rollback behavior."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Emitter handle or unique name, or System.")) },
			          { TEXT("stage"), NStrProp(TEXT("Exact stage label.")) },
			          { TEXT("module_name"), NStrProp(TEXT("Exact module function name.")) },
			          { TEXT("input_name"), NStrProp(TEXT("Exact or unqualified module input name.")) },
			          { TEXT("range_type"), NStrProp(TEXT("float | int | vec2 | vec3 | vec4 | color")) },
			          { TEXT("minimum"), MakeShared<FJsonObject>() },
			          { TEXT("maximum"), MakeShared<FJsonObject>() },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save after successful compile; false keeps the graph edit in memory.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("stage"), TEXT("module_name"), TEXT("input_name"), TEXT("range_type"), TEXT("minimum"), TEXT("maximum"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::SetModuleInputRandomRange
		},
		{
			TEXT("set_niagara_module_child_literal"),
			TEXT("Surgically set one child input literal nested inside a dynamic input function call, preserving sibling inputs and parent dynamic input structure. Operates on existing rapid iteration literals only; does not promote defaults or overwrite graph overrides."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Emitter handle or unique name, or System.")) },
			          { TEXT("stage"), NStrProp(TEXT("Exact stage label reported by get_niagara_module_inputs.")) },
			          { TEXT("module_name"), NStrProp(TEXT("Exact module function name.")) },
			          { TEXT("parent_input_name"), NStrProp(TEXT("Exact or unqualified parent module input name (e.g. Module.Spawn Count).")) },
			          { TEXT("child_input_name"), NStrProp(TEXT("Exact or unqualified child input name (e.g. Module.Minimum).")) },
			          { TEXT("expected_dynamic_script"), NStrProp(TEXT("Exact asset/object path of the dynamic input script (e.g. /Niagara/DynamicInputs/UniformRange/V2/RandomRangeInt.RandomRangeInt).")) },
			          { TEXT("expected_dynamic_function_name"), NStrProp(TEXT("Exact function name of the dynamic input node (e.g. RandomRangeInt).")) },
			          { TEXT("input_type"), NStrProp(FString::Printf(
			                TEXT("Writer alias: %s."),
			                *FString::Join(FVFXForgeNiagaraModuleInputOperations::GetSupportedInputTypes(), TEXT(" | ")))) },
			          { TEXT("value"), MakeShared<FJsonObject>() },
			          { TEXT("dry_run"), NBoolProp(TEXT("Optional. Validates without writing or compiling; default true. Set false explicitly to edit.")) },
			          { TEXT("compile"), NBoolProp(TEXT("Optional. Compile after applying value; default true.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save after successful compile; false keeps the edit in memory.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("stage"), TEXT("module_name"),
			          TEXT("parent_input_name"), TEXT("child_input_name"),
			          TEXT("expected_dynamic_script"), TEXT("expected_dynamic_function_name"),
			          TEXT("input_type"), TEXT("value"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::SetModuleChildLiteral
		},
		{
			TEXT("set_niagara_module_input_curve"),
			FString::Printf(
				TEXT("Animate one float, vector or color module input from a curve instead of holding it at a constant, then ")
				TEXT("compile and optionally save. This is what set_niagara_module_input cannot do: a constant ")
				TEXT("spawn rate, size or drag stays the same for the whole run, while a curve lets the value ")
				TEXT("change over the emitter's or particle's normalised age, which is how fades, growth, ")
				TEXT("bursts and ease-outs are actually built. Call get_niagara_module_inputs first and use the ")
				TEXT("emitter, stage, module and input names it reports; all four are required because a ")
				TEXT("partially named target could match more than one module. Supported input_type: %s; omit it only for legacy float calls. The input must be one the module declares. keys is an ")
				TEXT("array of at least 2 and at most %d points, each { time, value, interp }, with strictly ")
				TEXT("increasing time; interp is linear, cubic or constant and defaults to cubic. Time is the ")
				TEXT("curve's own X axis: the engine dynamic input this attaches samples normalised age, so 0 ")
				TEXT("to 1 covers the lifetime, and tangents for cubic keys are set automatically. Calling this ")
				TEXT("again on an input that already carries a curve from this tool rewrites that curve's keys ")
				TEXT("in place rather than stacking a second one. Refuses when the input already has any other ")
				TEXT("kind of override, because a linked parameter, custom expression, local override pin or a ")
				TEXT("different dynamic input is graph an artist built and this tool will not delete it; ")
				TEXT("removing a curve to return an input to a constant is likewise out of scope. Writes only ")
				TEXT("/Game/ assets. The edit runs in one transaction, so a failed compile or save is undone."),
				*FString::Join(FVFXForgeNiagaraCurveInputOperations::GetSupportedInputTypes(), TEXT(" | ")),
				FVFXForgeNiagaraCurveInputOperations::GetMaxKeyCount()),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Required. Emitter handle name or unique emitter name, or System for the system spawn/update stacks.")) },
			          { TEXT("stage"), NStrProp(TEXT("Required. Stage label as reported by get_niagara_module_inputs, e.g. ParticleUpdate, EmitterSpawn, SystemUpdate.")) },
			          { TEXT("module_name"), NStrProp(TEXT("Required. Module function name as reported by get_niagara_module_inputs.")) },
			          { TEXT("input_name"), NStrProp(TEXT("Required. Input name as reported by get_niagara_module_inputs, e.g. Module.SpawnRate.")) },
			          { TEXT("input_type"), NStrProp(FString::Printf(
			                TEXT("Optional for backward compatibility; defaults to float. Supported: %s."),
			                *FString::Join(FVFXForgeNiagaraCurveInputOperations::GetSupportedInputTypes(), TEXT(" | ")))) },
			          { TEXT("keys"), NCurveKeysProp() },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save the Niagara System package after a successful compile. When false the curve exists in memory only.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("stage"), TEXT("module_name"),
			          TEXT("input_name"), TEXT("keys"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::SetModuleInputCurve
		},
		{
			TEXT("set_niagara_module_curve"),
			TEXT("Convenience alias for set_niagara_module_input_curve. Writes the supplied normalized-age curve to one Niagara module input, with the same validation, transaction, compile and save behavior."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Emitter handle or unique emitter name, or System.")) },
			          { TEXT("stage"), NStrProp(TEXT("Exact stage label reported by get_niagara_module_inputs.")) },
			          { TEXT("module_name"), NStrProp(TEXT("Exact module function name.")) },
			          { TEXT("input_name"), NStrProp(TEXT("Exact module input name.")) },
			          { TEXT("input_type"), NStrProp(TEXT("Optional: float | vec2 | vec3 | vec4 | color.")) },
			          { TEXT("keys"), NCurveKeysProp() },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save after successful compile; false keeps the curve in memory.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("stage"), TEXT("module_name"), TEXT("input_name"), TEXT("keys"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::SetModuleInputCurve
		},
		{
			TEXT("get_niagara_module_input_curve"),
			TEXT("Read the keys of one float, vector or color curve dynamic input without modifying the asset. Returns each channel independently and also returns a combined keys array when channel times and interpolation are aligned. Call get_niagara_module_inputs first and supply the authoritative target names and input_type."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("Path to the existing UNiagaraSystem asset.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Emitter handle or unique name, or System for system stages.")) },
			          { TEXT("stage"), NStrProp(TEXT("Stage label reported by get_niagara_module_inputs.")) },
			          { TEXT("module_name"), NStrProp(TEXT("Module name reported by get_niagara_module_inputs.")) },
			          { TEXT("input_name"), NStrProp(TEXT("Module input name reported by get_niagara_module_inputs.")) },
			          { TEXT("input_type"), NStrProp(FString::Printf(
			                TEXT("Expected curve input type: %s."),
			                *FString::Join(FVFXForgeNiagaraCurveInputOperations::GetSupportedInputTypes(), TEXT(" | ")))) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("stage"), TEXT("module_name"),
			          TEXT("input_name"), TEXT("input_type") }),
			&FVFXForgeNiagaraToolset::GetModuleInputCurve
		},
		{
			TEXT("get_niagara_renderer_properties"),
			FString::Printf(
				TEXT("Read the renderer properties of a Niagara System asset: every editable property a ")
				TEXT("renderer declares, with its current value, type, details-panel category and whether ")
				TEXT("set_niagara_renderer_property can write it. Where inspect_niagara_system reports which ")
				TEXT("renderers an emitter has and what materials they resolve to, this reports how each ")
				TEXT("renderer is configured: sub-image layout, alignment and facing mode, sort order, size ")
				TEXT("and colour bindings, mesh and ribbon settings. Properties are discovered by reflection, ")
				TEXT("so whatever the renderer class declares is listed, including classes and engine ")
				TEXT("versions this tool predates. Values are decoded for float, int, bool, enum, string, ")
				TEXT("Vector2/3/4, LinearColor and asset references; a property whose type has no ")
				TEXT("representation is still listed with value_supported false, writable false and a ")
				TEXT("write_refusal_reason, as are read-only and transient properties. Renderers have no ")
				TEXT("names, so each is addressed by its index within its emitter, counted from 0 in stack ")
				TEXT("order. Narrow the walk with emitter_name, renderer_index and property_name; a filter ")
				TEXT("that matches nothing is an error, not an empty result. Read-only: nothing is modified, ")
				TEXT("so no analysis_id is needed. Call this before set_niagara_renderer_property, which ")
				TEXT("expects the emitter name, renderer index and property name reported here. Capped at %d ")
				TEXT("properties per renderer; raise max_properties_per_renderer up to %d if the response ")
				TEXT("reports truncation."),
				FVFXForgeNiagaraInspection::DefaultMaxPropertiesPerRenderer,
				FVFXForgeNiagaraInspection::HardMaxPropertiesPerRenderer),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the UNiagaraSystem asset.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Optional. Emitter handle name or unique emitter name. Omit to read every emitter. Renderers belong to emitters, so there is no System scope here.")) },
			          { TEXT("renderer_index"), NNumProp(TEXT("Optional. Zero-based renderer index within its emitter. Omit to read every renderer.")) },
			          { TEXT("property_name"), NStrProp(TEXT("Optional. Reflected property name, e.g. SubImageSize or SortOrderHint. Omit to read every property.")) },
			          { TEXT("max_properties_per_renderer"), NNumProp(FString::Printf(
			                TEXT("Max properties to report for each renderer. Default %d, clamped to %d."),
			                FVFXForgeNiagaraInspection::DefaultMaxPropertiesPerRenderer,
			                FVFXForgeNiagaraInspection::HardMaxPropertiesPerRenderer)) } },
			        { TEXT("asset_path") }),
			&FVFXForgeNiagaraToolset::GetRendererProperties
		},
		{
			TEXT("add_niagara_renderer"),
			TEXT("Add a native Sprite, Mesh, Ribbon or Light Renderer to one emitter, compile and optionally save. Sprite and Ribbon use Niagara defaults when material_path is omitted. Mesh requires mesh_path and accepts an optional material override. Light rejects material_path and mesh_path. target_index defaults to append."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Emitter handle or unique emitter name.")) },
			          { TEXT("renderer_type"), NStrProp(TEXT("sprite | mesh | ribbon | light")) },
			          { TEXT("target_index"), NNumProp(TEXT("Optional zero-based insertion index; omit to append.")) },
			          { TEXT("material_path"), NStrProp(TEXT("Optional material object path. Omit for the native Sprite/Ribbon default. Optional override for Mesh. Rejected for Light.")) },
			          { TEXT("mesh_path"), NStrProp(TEXT("Required static-mesh object path for Mesh; rejected for other renderer types.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save after successful compile; false keeps the edit in memory.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("renderer_type"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::AddRenderer
		},
		{
			TEXT("remove_niagara_renderer"),
			TEXT("Remove one renderer by exact emitter-local index. expected_renderer_class is a mandatory optimistic-concurrency guard; the call refuses if the stack changed since inspection. The previous renderer is restored if compile or save fails."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Emitter handle or unique emitter name.")) },
			          { TEXT("renderer_index"), NNumProp(TEXT("Required zero-based index from inspection.")) },
			          { TEXT("expected_renderer_class"), NStrProp(TEXT("Required exact renderer class from inspection, e.g. NiagaraSpriteRendererProperties.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save after successful compile; false keeps the edit in memory.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("renderer_index"), TEXT("expected_renderer_class"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::RemoveRenderer
		},
		{
			TEXT("move_niagara_renderer"),
			TEXT("Move one renderer to another emitter-local index. expected_renderer_class is required so a stale index cannot reorder the wrong renderer. The old order is restored if compile or save fails."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Emitter handle or unique emitter name.")) },
			          { TEXT("renderer_index"), NNumProp(TEXT("Required current zero-based index from inspection.")) },
			          { TEXT("target_index"), NNumProp(TEXT("Required existing zero-based destination index.")) },
			          { TEXT("expected_renderer_class"), NStrProp(TEXT("Required exact renderer class from inspection.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save after successful compile; false keeps the edit in memory.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("renderer_index"), TEXT("target_index"), TEXT("expected_renderer_class"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::MoveRenderer
		},
		{
			TEXT("set_niagara_renderer_property"),
			TEXT("Change one renderer property on an existing Niagara System asset, then compile and ")
			TEXT("optionally save. This is the tool for how particles look rather than how they behave: ")
			TEXT("sub-image layout, alignment and facing mode, sort order and sort mode, the mesh a mesh ")
			TEXT("renderer draws, ribbon width mode, and any other editable property the renderer class ")
			TEXT("declares. Call get_niagara_renderer_properties first and use the emitter_name, ")
			TEXT("renderer_index and property_name it reports; renderer_index is required rather than ")
			TEXT("assumed to be 0, because an emitter carrying both a sprite and a light renderer would ")
			TEXT("otherwise be edited on whichever happens to be first. The value must match the type that ")
			TEXT("reader reports: an enum is set by its entry name, a vector or colour needs every ")
			TEXT("component, and an asset reference is set by its /Game/ path or cleared with an empty ")
			TEXT("string. Refuses rather than guesses when the value does not fit the property, and refuses ")
			TEXT("any property the reader marks writable false, which covers read-only and transient ")
			TEXT("properties and types with no JSON representation such as platform sets, attribute ")
			TEXT("bindings and material parameter arrays. Adding or removing renderers, emitters and ")
			TEXT("modules is out of scope. Writes only /Game/ assets. The property's previous value is ")
			TEXT("snapshotted first, so a failed compile or save restores it, as does a property the ")
			TEXT("renderer adjusts or resets after the write."),
			NSchema({ { TEXT("allow_live_editor"), NBoolProp(TEXT("Optional false by default. Allow writing through the exact active SystemAsset view model and refresh the existing stack. Refuses active transactions/compiles; use save_asset=false if artist changes are dirty.")) }, { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Required. Emitter handle name or unique emitter name, as reported by get_niagara_renderer_properties.")) },
			          { TEXT("renderer_index"), NNumProp(TEXT("Required. Zero-based renderer index within its emitter, as reported by get_niagara_renderer_properties.")) },
			          { TEXT("property_name"), NStrProp(TEXT("Required. Reflected property name as reported by get_niagara_renderer_properties, e.g. SubImageSize.")) },
			          { TEXT("value"), MakeShared<FJsonObject>() },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save the Niagara System package after a successful compile. When false the new value exists in memory only.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("renderer_index"),
			          TEXT("property_name"), TEXT("value"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::SetRendererProperty
		},
		{
			TEXT("get_niagara_ribbon_link_order_binding"),
			TEXT("Read RibbonLinkOrderBinding on one ribbon renderer, plus NiagaraFloat particle attributes ")
			TEXT("present in the emitter's compiled particle dataset. Candidate names are Particles.<dataset key>. ")
			TEXT("dataset_member and exists_on_source are separate: exists_on_source is the spawn-script flag from ")
			TEXT("CacheValues and can be false for an update-only attribute. This does not compile or modify the ")
			TEXT("asset. Incomplete executable data is an error. Dataset membership is not ribbon output. ")
			TEXT("set_niagara_renderer_property still cannot write this struct."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the UNiagaraSystem asset.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Emitter handle name or unique emitter name.")) },
			          { TEXT("renderer_index"), NNumProp(TEXT("Required zero-based ribbon renderer index.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("renderer_index") }),
			&FVFXForgeNiagaraToolset::GetRibbonLinkOrderBinding
		},
		{
			TEXT("set_niagara_ribbon_link_order_binding"),
			TEXT("Bind RibbonLinkOrderBinding to one compiled Particles NiagaraFloat attribute, then compile and ")
			TEXT("optionally save. attribute_name must be a JSON string Particles.<Name> whose dataset key and ")
			TEXT("NiagaraFloat type are in GatherCompiledParticleAttributes. Refuses absent, non-particle, ")
			TEXT("wrong-type, and ambiguous names before Modify. There is no property_name argument. This does ")
			TEXT("not select the ribbon float accessor or produce a rendered ribbon. The generic renderer ")
			TEXT("property writer still refuses the binding struct."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Emitter handle name or unique emitter name.")) },
			          { TEXT("renderer_index"), NNumProp(TEXT("Required zero-based ribbon renderer index.")) },
			          { TEXT("attribute_name"), NStrProp(TEXT("Required Particles.<Name> JSON string. The dataset key must be a compiled NiagaraFloat particle attribute.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save after a successful compile. False keeps the edit in memory.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("renderer_index"), TEXT("attribute_name"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::SetRibbonLinkOrderBinding
		},
		{
			TEXT("get_niagara_light_renderer_bindings"),
			TEXT("Read ColorBinding, RadiusBinding, LightExponentBinding and matching compiled particle attributes on a CPU particle Light renderer. Read-only; no compile. Intensity is derived from Color and optionally alpha, not an IntensityBinding."),
			NSchema({ {TEXT("asset_path"), NStrProp(TEXT("System /Game/ path."))}, {TEXT("emitter_name"), NStrProp(TEXT("Exact emitter name."))}, {TEXT("renderer_index"), NNumProp(TEXT("Exact Light renderer index."))} }, {TEXT("asset_path"), TEXT("emitter_name"), TEXT("renderer_index")}),
			&FVFXForgeNiagaraToolset::GetLightRendererBindings
		},
		{
			TEXT("set_niagara_light_renderer_binding"),
			TEXT("Write one typed compiled particle binding on a CPU Light renderer, compile/read back, optionally save. binding_name: ColorBinding, RadiusBinding or LightExponentBinding. Scalar settings use set_niagara_renderer_property. Refuses open Niagara editor tabs."),
			NSchema({ {TEXT("asset_path"), NStrProp(TEXT("System /Game/ path."))}, {TEXT("emitter_name"), NStrProp(TEXT("Exact emitter name."))}, {TEXT("renderer_index"), NNumProp(TEXT("Exact Light renderer index."))}, {TEXT("binding_name"), NStrProp(TEXT("ColorBinding, RadiusBinding or LightExponentBinding."))}, {TEXT("attribute_name"), NStrProp(TEXT("Compiled Particles.<Name> of the binding's exact type."))}, {TEXT("save_asset"), NBoolProp(TEXT("Save after verification."))} }, {TEXT("asset_path"), TEXT("emitter_name"), TEXT("renderer_index"), TEXT("binding_name"), TEXT("attribute_name"), TEXT("save_asset")}),
			&FVFXForgeNiagaraToolset::SetLightRendererBinding
		},
		{
			TEXT("set_niagara_renderer_binding"),
			TEXT("Set a validated compiled particle binding on a Sprite renderer. binding_name is SpriteFacingBinding or DynamicMaterialBinding/DynamicMaterial1Binding/DynamicMaterial2Binding/DynamicMaterial3Binding. Refuses missing or wrong-type Particles attributes before mutation and rolls back on compile/save failure."),
			NSchema({{TEXT("asset_path"), NStrProp(TEXT("System /Game/ path."))},{TEXT("emitter_name"), NStrProp(TEXT("Exact emitter name."))},{TEXT("renderer_index"), NNumProp(TEXT("Exact Sprite renderer index."))},{TEXT("binding_name"), NStrProp(TEXT("SpriteFacingBinding or DynamicMaterial[0-3]Binding."))},{TEXT("attribute_name"), NStrProp(TEXT("Compiled Particles.<Name> attribute."))},{TEXT("save_asset"), NBoolProp(TEXT("Save after verification."))}}, {TEXT("asset_path"),TEXT("emitter_name"),TEXT("renderer_index"),TEXT("binding_name"),TEXT("attribute_name"),TEXT("save_asset")}),
			&FVFXForgeNiagaraToolset::SetSpriteRendererBinding
		},
		{
			TEXT("create_niagara_system"),
			TEXT("Create a new empty Niagara System at a /Game/ path with valid default System Spawn and System Update graph nodes. The destination must not already exist. The result contains no emitters; create or reuse an emitter and call add_niagara_emitter next. Compilation is completed before success is reported. save_asset=false keeps the asset in memory for scratch workflows."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("Destination /Game/ long package path, e.g. /Game/VFX/NS_Embers. The final path segment becomes the asset name; an object path with the same object name is also accepted.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save the new Niagara System package; false keeps it in memory only.")) } },
			        { TEXT("asset_path"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::CreateSystem
		},
		{
			TEXT("create_niagara_emitter"),
			TEXT("Create a new standalone Niagara Emitter at a /Game/ path. Set add_default_modules_and_renderer=true for the engine's production-ready starter sprite stack, or false for an empty graph skeleton intended for manual assembly. The destination must not already exist. Standalone emitters compile when attached to a System; call add_niagara_emitter next, which compiles the assembled System. save_asset=false keeps the asset in memory for scratch workflows."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("Destination /Game/ long package path, e.g. /Game/VFX/NE_Embers. The final path segment becomes the asset name; an object path with the same object name is also accepted.")) },
			          { TEXT("add_default_modules_and_renderer"), NBoolProp(TEXT("Required. true creates the engine's default sprite modules and renderer; false creates only editable stage graph skeletons.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save the new Niagara Emitter package; false keeps it in memory only.")) } },
			        { TEXT("asset_path"), TEXT("add_default_modules_and_renderer"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::CreateEmitter
		},
		{
			TEXT("add_niagara_emitter"),
			TEXT("Add a copy of an existing Niagara Emitter asset to an existing Niagara System, give the ")
			TEXT("new handle an explicit name, compile, and optionally save. This is add-only: existing ")
			TEXT("emitters are not replaced or removed. Writes only to /Game/ System assets."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("source_emitter_path"), NStrProp(TEXT("Object path to the UNiagaraEmitter asset to copy into the System.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Required unique handle name for the new emitter.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save the System package after a successful compile; false keeps the edit in memory only.")) } },
			        { TEXT("asset_path"), TEXT("source_emitter_path"), TEXT("emitter_name"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::AddEmitter
		},
		{
			TEXT("clone_niagara_emitter_instance"),
			TEXT("Clone one fully authored emitter instance already inside a Niagara System. Unlike add_niagara_emitter, this copies the instance graph, renderers and per-instance overrides rather than returning to the standalone source asset. The source display name and handle GUID are both required stale-state guards."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("source_emitter_name"), NStrProp(TEXT("Exact source emitter display name reported by inspect_niagara_system.")) },
			          { TEXT("expected_source_emitter_handle_id"), NStrProp(TEXT("Exact source handle_id GUID reported by inspect_niagara_system.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Required unique display name for the cloned emitter.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save after successful compile; false keeps the clone in memory.")) } },
			        { TEXT("asset_path"), TEXT("source_emitter_name"), TEXT("expected_source_emitter_handle_id"), TEXT("emitter_name"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::CloneEmitterInstance
		},
		{
			TEXT("copy_niagara_emitter_instance_between_systems"),
			TEXT("Copy one fully authored embedded emitter instance from a source Niagara System into a different destination System. The source name and handle GUID are required stale-state guards; the destination receives a fresh handle and source assets are never edited."),
			NSchema({ { TEXT("source_asset_path"), NStrProp(TEXT("Existing /Game/ source UNiagaraSystem asset path.")) },
			          { TEXT("source_emitter_name"), NStrProp(TEXT("Exact source emitter display name reported by inspect_niagara_system.")) },
			          { TEXT("expected_source_emitter_handle_id"), NStrProp(TEXT("Exact source handle GUID reported by inspect_niagara_system.")) },
			          { TEXT("destination_asset_path"), NStrProp(TEXT("Existing /Game/ destination UNiagaraSystem asset path.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Required unique destination display name.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save only the destination System after a successful compile; false keeps the copy in memory.")) } },
		        { TEXT("source_asset_path"), TEXT("source_emitter_name"), TEXT("expected_source_emitter_handle_id"),
		          TEXT("destination_asset_path"), TEXT("emitter_name"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::CopyEmitterInstanceBetweenSystems
		},
		{
			TEXT("remove_niagara_emitter"),
			TEXT("Remove exactly one Niagara emitter handle after its display name and handle id match the latest inspection. The System Overview graph is synchronized, and compile/save failure restores the emitter."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Required exact emitter display name reported by inspect_niagara_system.")) },
			          { TEXT("expected_emitter_handle_id"), NStrProp(TEXT("Required exact handle_id GUID reported by inspect_niagara_system. This guards against stale or renamed handles.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save after successful compile; false keeps the edit in memory.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("expected_emitter_handle_id"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::RemoveEmitter
		},
		{
			TEXT("add_niagara_module"),
			TEXT("Add an existing Niagara module script to one stack stage of an existing System, compile, ")
			TEXT("and optionally save. Use inspect_niagara_system for emitter and stage names. This is ")
			TEXT("add-only: existing modules are not replaced or removed."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Emitter handle or unique name, or System for SystemSpawn/SystemUpdate.")) },
			          { TEXT("stage"), NStrProp(TEXT("Stage label such as EmitterUpdate, ParticleSpawn, ParticleUpdate, SystemSpawn or SystemUpdate.")) },
			          { TEXT("module_script_path"), NStrProp(TEXT("Object path to an existing Niagara module script.")) },
			          { TEXT("target_index"), NNumProp(TEXT("Optional zero-based insertion index; omit to append.")) },
			          { TEXT("suggested_name"), NStrProp(TEXT("Optional function name suggestion for the added module.")) },
			          { TEXT("allow_deprecated"), NBoolProp(TEXT("Optional (default false). Refuses deprecated modules with DEPRECATED_NIAGARA_MODULE unless explicitly set to true.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save the System package after a successful compile; false keeps the edit in memory only.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("stage"), TEXT("module_script_path"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::AddModule
		},
		{
			TEXT("create_niagara_scratch_pad_module"),
			TEXT("Create a System-local, editor-editable Niagara Scratch Pad module and insert it into one stack stage. Optionally populate a minimal Add node writing Particles.VFXForgeDemoValue for a graph-authoring demo; this tool does not author HLSL."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to an existing Niagara System.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Emitter handle/unique name, or System for system stages.")) },
			          { TEXT("stage"), NStrProp(TEXT("Stage label such as ParticleUpdate or SystemUpdate.")) },
			          { TEXT("module_name"), NStrProp(TEXT("Unique name for the new System-local Scratch Pad module.")) },
			          { TEXT("target_index"), NNumProp(TEXT("Optional zero-based insertion index; omit to append.")) },
		          { TEXT("sample_add_graph"), NBoolProp(TEXT("Optional demo: connect a Numeric Add node (1 + 2) to Particles.VFXForgeDemoValue.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save after successful compilation; false keeps the edit in memory.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("stage"), TEXT("module_name"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::CreateScratchPadModule
		},
		{
			TEXT("expose_niagara_scratch_pad_add_inputs"),
			TEXT("Expose float Module.A and Module.B on an existing single-Add Scratch Pad demo and connect Map Get to Add. Close its System asset editor first. Refuses other graph shapes and existing input links; preserves the output connection. Compile and optionally save."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ Niagara System path.")) },
			          { TEXT("module_name"), NStrProp(TEXT("System-local Scratch Pad script name.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save after successful compilation.")) } },
			        { TEXT("asset_path"), TEXT("module_name"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::ExposeScratchPadAddInputs
		},
		{
			TEXT("layout_niagara_scratch_pad_graph"),
			TEXT("Arrange native Scratch Pad math with measured widget sizes, packed dependency columns and a horizontal map trunk. Simple single-reader graphs preserve exact links, types and defaults. Spring uses six local Map Gets, pin-row alignment and bounded reroutes. Repeatable and transactional; requires a closed System editor. Other multiple-reader graphs are refused before mutation. Not an arbitrary function/custom graph formatter."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ Niagara System path.")) },
			          { TEXT("module_name"), NStrProp(TEXT("System-local Scratch Pad name.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Save after successful compile.")) } },
			        { TEXT("asset_path"), TEXT("module_name"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::LayoutScratchPadGraph
		},
		{
			TEXT("build_niagara_scratch_pad_example"),
			TEXT("Populate a blank System-local Scratch Pad with multiply_clamp, pulse_size, vector_scale, color_lerp, spring_home (Spawn Position -> HomePosition) or spring_attraction (Update additive Transient.PhysicsForce BEFORE solver; requires saved HomePosition). spring_solver_force migrates only the legacy 23-op demo force namespace. layout_only preserves math and inputs while spacing nodes. pulse_simulation_time migrates an existing six-op pulse from Engine.Time to System.Age for timeline seeking. Close the System asset editor first. Typed native nodes, exposed stack inputs, compile/save; refuses overwriting authored graphs."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ Niagara System path.")) },
			          { TEXT("module_name"), NStrProp(TEXT("Existing System-local Scratch Pad name.")) },
			          { TEXT("recipe"), NStrProp(TEXT("multiply_clamp | pulse_size | vector_scale | color_lerp | spring_home | spring_attraction | spring_solver_force | layout_only | pulse_simulation_time")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save after successful compile.")) } },
			        { TEXT("asset_path"), TEXT("module_name"), TEXT("recipe"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::BuildScratchPadExample
		},
		{
			TEXT("build_niagara_scratch_pad_graph"),
			TEXT("Populate a blank System-local Scratch Pad from declarative JSON using 100% pure native Epic Niagara nodes (0% Custom HLSL): MapGet inputs (Module.* exposed with defaults, Particles.*, System.*, Transient.*), native op nodes (UNiagaraNodeOp with LWC-safe Position/Vec3/Float pin typing and literal defaults), break_vec3/make_vec3 (UNiagaraNodeConvert), position_to_vec3 or function_call (/Niagara/Functions/... or /Niagara/DynamicInputs/... via UNiagaraNodeFunctionCall), explicit links, MapSet outputs, automatic left-to-right dependency layout, compile and optional save. Close the System asset editor first; refuses overwriting authored graphs."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ Niagara System path.")) },
			          { TEXT("module_name"), NStrProp(TEXT("Existing blank System-local Scratch Pad script name.")) },
			          { TEXT("inputs"), NArrProp(TEXT("Optional array of MapGet reads: { name, type (float|vec2|vec3|vec4|color|position|int|bool), default?, exposed? }.")) },
			          { TEXT("nodes"), NArrProp(TEXT("Optional array of native nodes: { id, kind (op|break_vec3|make_vec3|position_to_vec3|function_call), op?, script_path?, pin_types?, defaults?, comment? }.")) },
			          { TEXT("links"), NArrProp(TEXT("Optional array of connections: { from_node ('map_get'|node.id), from_pin, to_node (node.id|'map_set'), to_pin }.")) },
			          { TEXT("outputs"), NArrProp(TEXT("Optional array of MapSet writes: { name, type (float|vec2|vec3|vec4|color|position|int|bool) }.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save after successful compile; false keeps the edit in memory.")) } },
			        { TEXT("asset_path"), TEXT("module_name"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::BuildScratchPadGraph
		},
		{
			TEXT("set_niagara_scratch_pad_custom_hlsl"),
			TEXT("Create or update a UNiagaraNodeCustomHlsl with typed input/output pins and HLSL code inside an existing System-local Scratch Pad module, optionally wiring pins to Map Get/Set parameters. Guarded by Editor Preferences bAllowCustomHlslFromMcp=true. Close the System asset editor first. Transactional with compile/save rollback."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ Niagara System path.")) },
			          { TEXT("module_name"), NStrProp(TEXT("Existing System-local Scratch Pad script name.")) },
			          { TEXT("node_name"), NStrProp(TEXT("Optional HLSL identifier for the CustomHlsl node (default CustomHlsl).")) },
			          { TEXT("hlsl_code"), NStrProp(TEXT("HLSL body referencing the declared input/output pin names.")) },
			          { TEXT("inputs"), NArrProp(TEXT("Optional array of { name, type (float|int|bool|vec2|vec3|vec4|color|position|quat|matrix), source_parameter?, default_value? }.")) },
			          { TEXT("outputs"), NArrProp(TEXT("Optional array of { name, type, target_parameter? }.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save after successful compile.")) } },
			        { TEXT("asset_path"), TEXT("module_name"), TEXT("hlsl_code"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::SetScratchPadCustomHlsl
		},
		{
			TEXT("remove_niagara_module"),
			TEXT("Remove one Niagara module by exact stack index. expected_module_script_path is required and must match the script at that index, preventing a stale inspection from deleting the wrong module. Compile/save failure restores the previous graph."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Emitter handle or unique name, or System for system stages.")) },
			          { TEXT("stage"), NStrProp(TEXT("Exact stage label reported by inspection.")) },
			          { TEXT("module_index"), NNumProp(TEXT("Required zero-based module index in that stage.")) },
			          { TEXT("expected_module_script_path"), NStrProp(TEXT("Required exact Niagara module script object path reported by inspection.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save after successful compile; false keeps the edit in memory.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("stage"), TEXT("module_index"), TEXT("expected_module_script_path"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::RemoveModule
		},
		{
			TEXT("replace_niagara_module"),
			TEXT("Replace one Niagara module at an exact stack index in a single guarded transaction. expected_module_script_path must match the inspected module, preventing stale automation from replacing the wrong node. The replacement keeps the same stack index; compile or save failure restores the old graph."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Emitter handle or unique name, or System for system stages.")) },
			          { TEXT("stage"), NStrProp(TEXT("Exact stage label reported by inspection.")) },
			          { TEXT("module_index"), NNumProp(TEXT("Required zero-based module index in that stage.")) },
			          { TEXT("expected_module_script_path"), NStrProp(TEXT("Required exact current module script path reported by inspection.")) },
			          { TEXT("new_module_script_path"), NStrProp(TEXT("Required object path of the Niagara module script to insert.")) },
			          { TEXT("suggested_name"), NStrProp(TEXT("Optional function name suggestion for the replacement module.")) },
			          { TEXT("allow_deprecated"), NBoolProp(TEXT("Optional (default false). Refuses deprecated replacement modules with DEPRECATED_NIAGARA_MODULE unless explicitly set to true.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save after successful compile; false keeps the edit in memory.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("stage"), TEXT("module_index"),
			          TEXT("expected_module_script_path"), TEXT("new_module_script_path"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::ReplaceModule
		},
		{
			TEXT("move_niagara_module"),
			TEXT("Move one Niagara module within its current stack stage. The exact current index and expected_module_script_path are mandatory concurrency guards. Compile/save failure restores the old order."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Emitter handle or unique name, or System for system stages.")) },
			          { TEXT("stage"), NStrProp(TEXT("Exact stage label reported by inspection.")) },
			          { TEXT("module_index"), NNumProp(TEXT("Required current zero-based module index.")) },
			          { TEXT("target_index"), NNumProp(TEXT("Required zero-based destination index within the same stage.")) },
			          { TEXT("expected_module_script_path"), NStrProp(TEXT("Required exact Niagara module script object path reported by inspection.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save after successful compile; false keeps the edit in memory.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("stage"), TEXT("module_index"), TEXT("target_index"), TEXT("expected_module_script_path"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::MoveModule
		},
		{
			TEXT("set_niagara_module_enabled"),
			TEXT("Enable or disable one Niagara module by exact stack index. expected_module_script_path is required and must match the script at that index, preventing a stale inspection from toggling the wrong module. Idempotent no-op returns success without compiling or dirtying the package."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Emitter handle or unique name, or System for system stages.")) },
			          { TEXT("stage"), NStrProp(TEXT("Exact stage label reported by inspection.")) },
			          { TEXT("module_index"), NNumProp(TEXT("Required zero-based module index in that stage.")) },
			          { TEXT("expected_module_script_path"), NStrProp(TEXT("Required exact Niagara module script object path reported by inspection.")) },
			          { TEXT("enabled"), NBoolProp(TEXT("Required. true to enable the module, false to disable.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save after successful compile; false keeps the edit in memory.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("stage"), TEXT("module_index"), TEXT("expected_module_script_path"), TEXT("enabled"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::SetModuleEnabled
		},
		{
			TEXT("add_niagara_event_handler"),
			TEXT("Add a real Niagara event-handler stage with its own ParticleEvent script and graph output. Supports a self or named source emitter, source event, EveryParticle or SpawnedParticles execution, bounded spawn range and max events per frame. The edit is transactional, compiled, optionally saved and rolled back on failure."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing Niagara System.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Emitter which will own the event handler.")) },
			          { TEXT("source_emitter"), NStrProp(TEXT("self, or a source emitter handle/unique name in the same System.")) },
			          { TEXT("source_event"), NStrProp(TEXT("Generated event name, for example Collision.")) },
			          { TEXT("execution_mode"), NStrProp(TEXT("EveryParticle | SpawnedParticles")) },
			          { TEXT("spawn_min"), NNumProp(TEXT("Optional. Minimum random spawn count; zero for EveryParticle.")) },
			          { TEXT("spawn_max"), NNumProp(TEXT("Optional. Maximum spawn count; at least one for SpawnedParticles.")) },
			          { TEXT("max_events_per_frame"), NNumProp(TEXT("Optional event-consumption limit, default 64.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save after a successful compile.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("source_emitter"), TEXT("source_event"), TEXT("execution_mode"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::AddEventHandler
		},
		{
			TEXT("remove_niagara_event_handler"),
			TEXT("Remove one Niagara event handler and its exclusive graph branch. The required index and expected usage GUID form a stale-order precondition; inspect again if they no longer match."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing Niagara System.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Emitter which owns the event handler.")) },
			          { TEXT("event_handler_index"), NNumProp(TEXT("Current zero-based event-handler index.")) },
			          { TEXT("expected_usage_id"), NStrProp(TEXT("Exact event script usage GUID from inspection.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save after a successful compile.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("event_handler_index"), TEXT("expected_usage_id"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::RemoveEventHandler
		},
		{
			TEXT("add_niagara_simulation_stage"),
			TEXT("Add a real generic GPU Niagara Simulation Stage with its own script and graph output. Supports particle or existing RW Data Interface iteration, iteration count and execute behavior. CPU emitters are refused instead of producing a non-running stage."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing Niagara System.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("GPU emitter which will own the stage.")) },
			          { TEXT("stage_name"), NStrProp(TEXT("Unique stage name.")) },
			          { TEXT("iteration_source"), NStrProp(TEXT("Particles | DataInterface")) },
			          { TEXT("num_iterations"), NNumProp(TEXT("Required whole number from 1 to 1024.")) },
			          { TEXT("execute_behavior"), NStrProp(TEXT("Always | OnSimulationReset | NotOnSimulationReset")) },
			          { TEXT("data_interface_parameter"), NStrProp(TEXT("Required for DataInterface iteration: exact existing graph variable name.")) },
			          { TEXT("data_interface_class"), NStrProp(TEXT("Required for DataInterface iteration: UNiagaraDataInterfaceRWBase subclass path.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save after a successful compile.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("stage_name"), TEXT("iteration_source"), TEXT("num_iterations"), TEXT("execute_behavior"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::AddSimulationStage
		},
		{
			TEXT("remove_niagara_simulation_stage"),
			TEXT("Remove one Simulation Stage and its exclusive graph branch after index, name and usage-GUID preconditions all match."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing Niagara System.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Emitter which owns the stage.")) },
			          { TEXT("simulation_stage_index"), NNumProp(TEXT("Current zero-based stage index.")) },
			          { TEXT("expected_stage_name"), NStrProp(TEXT("Exact current stage name.")) },
			          { TEXT("expected_usage_id"), NStrProp(TEXT("Exact stage script usage GUID.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save after a successful compile.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("simulation_stage_index"), TEXT("expected_stage_name"), TEXT("expected_usage_id"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::RemoveSimulationStage
		},
		{
			TEXT("get_niagara_data_interface_binding"),
			TEXT("Read the exact authored emitter binding and revision of a ParticleRead, Grid3DCollectionReader or NeighborGrid3D module input."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ Niagara System object path.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Emitter handle name.")) },
			          { TEXT("emitter_handle_id"), NStrProp(TEXT("Exact emitter handle GUID.")) },
			          { TEXT("emitter_version"), NStrProp(TEXT("Exact emitter version GUID.")) },
			          { TEXT("stage"), NStrProp(TEXT("Exact stage label from inspection.")) },
			          { TEXT("usage_id"), NStrProp(TEXT("Exact stage usage GUID, including the zero GUID when applicable.")) },
			          { TEXT("module_guid"), NStrProp(TEXT("Exact module node GUID.")) },
			          { TEXT("input_name"), NStrProp(TEXT("Exact fully qualified Module input name.")) },
			          { TEXT("data_interface_class"), NStrProp(TEXT("Exact /Script/Niagara class path.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("emitter_handle_id"), TEXT("emitter_version"), TEXT("stage"),
			          TEXT("usage_id"), TEXT("module_guid"), TEXT("input_name"), TEXT("data_interface_class") }),
			&FVFXForgeNiagaraToolset::GetDataInterfaceBinding
		},
		{
			TEXT("set_niagara_data_interface_binding"),
			TEXT("Author a local ParticleRead or Grid3DCollectionReader binding, or wire a NeighborGrid3D input to an existing shared Emitter parameter. Requires the read revision."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ Niagara System object path.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Emitter handle name.")) },
			          { TEXT("emitter_handle_id"), NStrProp(TEXT("Exact emitter handle GUID.")) },
			          { TEXT("emitter_version"), NStrProp(TEXT("Exact emitter version GUID.")) },
			          { TEXT("stage"), NStrProp(TEXT("Exact stage label from inspection.")) },
			          { TEXT("usage_id"), NStrProp(TEXT("Exact stage usage GUID, including the zero GUID when applicable.")) },
			          { TEXT("module_guid"), NStrProp(TEXT("Exact module node GUID.")) },
			          { TEXT("input_name"), NStrProp(TEXT("Exact fully qualified Module input name.")) },
			          { TEXT("data_interface_class"), NStrProp(TEXT("Exact /Script/Niagara class path.")) },
			          { TEXT("expected_revision"), NStrProp(TEXT("Revision from get_niagara_data_interface_binding.")) },
			          { TEXT("binding_mode"), NStrProp(TEXT("ParticleRead only. Self | Other.")) },
			          { TEXT("source_emitter"), NStrProp(TEXT("Exact GPU emitter unique name for Other or Grid3DCollectionReader.")) },
			          { TEXT("grid_name"), NStrProp(TEXT("Grid3DCollectionReader source name without the Emitter prefix.")) },
			          { TEXT("parameter_name"), NStrProp(TEXT("NeighborGrid3D shared Emitter parameter name.")) },
			          { TEXT("required_particle_attributes"), NArrProp(TEXT("Optional array of source GPU particle attribute names to verify.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Save after successful compile and readback.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("emitter_handle_id"), TEXT("emitter_version"), TEXT("stage"),
			          TEXT("usage_id"), TEXT("module_guid"), TEXT("input_name"), TEXT("data_interface_class"), TEXT("expected_revision"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::SetDataInterfaceBinding
		},
		{
			TEXT("set_niagara_simulation_stage_enabled"),
			TEXT("Set a GPU simulation stage on this system instance's enabled flag after matching its emitter identity, index, name, usage GUID and previous enabled value."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing Niagara System.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Emitter which owns the stage.")) },
			          { TEXT("emitter_handle_id"), NStrProp(TEXT("Exact emitter handle GUID.")) },
			          { TEXT("emitter_version"), NStrProp(TEXT("Exact emitter version GUID.")) },
			          { TEXT("simulation_stage_index"), NNumProp(TEXT("Current zero-based stage index.")) },
			          { TEXT("expected_stage_name"), NStrProp(TEXT("Exact current stage name.")) },
			          { TEXT("expected_usage_id"), NStrProp(TEXT("Exact stage script usage GUID.")) },
			          { TEXT("expected_enabled"), NBoolProp(TEXT("Current enabled state from inspection.")) },
			          { TEXT("enabled"), NBoolProp(TEXT("Desired enabled state.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Save after a successful compile and readback.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("emitter_handle_id"), TEXT("emitter_version"), TEXT("simulation_stage_index"),
			          TEXT("expected_stage_name"), TEXT("expected_usage_id"), TEXT("expected_enabled"), TEXT("enabled"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::SetSimulationStageEnabled
		},
		{
			TEXT("move_niagara_simulation_stage"),
			TEXT("Reorder one Simulation Stage after index, name and usage-GUID preconditions all match; compile/save failure rolls the order back."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing Niagara System.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Emitter which owns the stage.")) },
			          { TEXT("simulation_stage_index"), NNumProp(TEXT("Current zero-based stage index.")) },
			          { TEXT("target_index"), NNumProp(TEXT("Current zero-based destination slot.")) },
			          { TEXT("expected_stage_name"), NStrProp(TEXT("Exact current stage name.")) },
			          { TEXT("expected_usage_id"), NStrProp(TEXT("Exact stage script usage GUID.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save after a successful compile.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("simulation_stage_index"), TEXT("target_index"), TEXT("expected_stage_name"), TEXT("expected_usage_id"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::MoveSimulationStage
		},
		{
			TEXT("set_niagara_emitter_simulation"),
			TEXT("Set one emitter's SimTarget to CPUSim or GPUComputeSim and, when requested, its fixed bounds. ")
			TEXT("GPUComputeSim requires finite min/max with each axis min < max. System-level fixed bounds change ")
			TEXT("only when apply_system_fixed_bounds is true. save_asset defaults false. Does not dispatch or ")
			TEXT("read particles. compile_healthy is a separate strict NCS_UpToDate report, not proof of dispatch."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Exact handle name or unique emitter name. Ambiguous matches are refused.")) },
			          { TEXT("sim_target"), NStrProp(TEXT("CPUSim or GPUComputeSim.")) },
			          { TEXT("min"), XYZProp },
			          { TEXT("max"), XYZProp },
			          { TEXT("apply_system_fixed_bounds"), NBoolProp(TEXT("Optional. Default false. When true, also writes the same box as the System fixed bounds.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Optional. Default false. Save only after a strict clean compile.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("sim_target") }),
			&FVFXForgeNiagaraToolset::SetEmitterSimulation
		},
		{
			TEXT("set_niagara_emitter_local_space"),
			TEXT("Set one emitter's bLocalSpace flag (true for local space particles, false for world space particles). ")
			TEXT("Requires local_space as a strict boolean. Preserves simulation target, bounds, inputs, and renderers. ")
			TEXT("No-op is accepted when save_asset is false (returns no_op=true without compilation, transaction, or dirtying). ")
			TEXT("No-op is refused with NO_OP_SAVE_REFUSED when save_asset is true to protect unsaved editor drafts. ")
			TEXT("save_asset defaults false. Strict NCS_UpToDate compilation is required for all changed operations."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Exact handle name or unique emitter name. Ambiguous matches are refused.")) },
			          { TEXT("local_space"), NBoolProp(TEXT("Required strict boolean. true for Local Space, false for World Space.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Optional. Default false. Save only after a strict clean compile of actual changes.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("local_space") }),
			&FVFXForgeNiagaraToolset::SetEmitterLocalSpace
		},
		{
			TEXT("set_niagara_emitter_randomness"),
			TEXT("Set one emitter's determinism flag and/or random seed. determinism and random_seed are optional, ")
			TEXT("but at least one must be provided. Omitted fields preserve their current values; null is rejected. ")
			TEXT("random_seed must be a finite whole number in the signed 32-bit integer range. Preserves simulation target, ")
			TEXT("bounds, local space, inputs, and renderers. No-op is accepted when save_asset is false (returns no_op=true ")
			TEXT("without compilation or dirtying) and reports the current compile health. No-op is refused with ")
			TEXT("NO_OP_SAVE_REFUSED when save_asset is true. save_asset defaults false. A determinism change keeps ")
			TEXT("the existing compile branch. A seed-only change does not compile: it requires an already healthy ")
			TEXT("baseline, exactly one emitter version, and a resolved RandomSeed property, then calls ")
			TEXT("PostEditChangeVersionedProperty for that version. Changed success requires strict NCS_UpToDate scripts."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Exact handle name or unique emitter name. Ambiguous matches are refused.")) },
			          { TEXT("determinism"), NBoolProp(TEXT("Optional. Enable or disable deterministic simulation mode. If omitted, preserves current value.")) },
			          { TEXT("random_seed"), NNumProp(TEXT("Optional. Exact signed 32-bit random seed [-2147483648, 2147483647]. If omitted, preserves current value.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Optional. Default false. Save only after successful validation and compilation.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name") }),
			&FVFXForgeNiagaraToolset::SetEmitterRandomness
		},
		{
			TEXT("set_niagara_emitter_persistent_ids"),
			TEXT("Set persistent IDs on the selected system-owned CPU or GPU emitter. Requires the Niagara editor tab closed, the exact version and current source checkpoint, and compilation without errors or an increase in warnings. Edits in memory and rolls back on failure."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("Project Niagara system path.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Exact emitter name.")) },
			          { TEXT("expected_revision"), NStrProp(TEXT("Fresh validator summary source_checkpoint, NOT source_revision.")) },
			          { TEXT("expected_version_guid"), NStrProp(TEXT("Exact selected emitter version GUID.")) },
			          { TEXT("requires_persistent_ids"), NBoolProp(TEXT("Required strict boolean.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Only false supported; save separately after acceptance.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("expected_revision"), TEXT("expected_version_guid"), TEXT("requires_persistent_ids") }),
			&FVFXForgeNiagaraToolset::SetEmitterPersistentIds
		},
		{
			TEXT("remove_niagara_emitter_parent"),
			TEXT("Detach the selected system-owned emitter from its parent using Niagara's native Remove Parent operation. Requires the target Niagara editor tab closed, then compiles and verifies the detach before optionally saving."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("Project Niagara system path.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Exact emitter handle name.")) },
			          { TEXT("emitter_handle_id"), NStrProp(TEXT("Exact emitter handle GUID.")) },
			          { TEXT("emitter_version"), NStrProp(TEXT("Exact selected emitter version GUID; zero is accepted for unversioned emitters.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save after verified compilation; false keeps the change in memory.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("emitter_handle_id"), TEXT("emitter_version"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::RemoveEmitterParent
		},
		{
			TEXT("read_niagara_gpu_sim_cache"),
			TEXT("Read one GPU SimCache frame from a private preview scene. Requires an already ready ")
			TEXT("GPUComputeSim emitter. Does not compile, wait on shaders, save, or change sim target or bounds. ")
			TEXT("dt must be a finite number > 0 and <= 1/15. step_count is a whole number 1..240. ")
			TEXT("step_count * dt must be <= 8 seconds. max_rows defaults to 64 and is capped at 512. ")
			TEXT("Returns full-population summary_stats (total_particles, bbox_min, bbox_max, z_percentiles, ")
			TEXT("speed_percentiles, calm_speed_fraction_lt_5cms, calm_speed_fraction_lt_15cms) alongside prefix rows."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Exact handle name or unique emitter name. Ambiguous matches are refused.")) },
			          { TEXT("dt"), NNumProp(TEXT("Required finite seconds per step, > 0 and <= 1/15.")) },
			          { TEXT("step_count"), NNumProp(TEXT("Required whole number of steps from 1 to 240. Product with dt must be <= 8 seconds.")) },
			          { TEXT("max_rows"), NNumProp(TEXT("Optional whole number of prefix rows from 1 to 512. Default 64.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("dt"), TEXT("step_count") }),
			&FVFXForgeNiagaraToolset::ReadGpuSimCache
		},
		{
			TEXT("begin_niagara_gpu_sim_cache"),
			TEXT("Queue one GPU SimCache capture. success means the job is pending, not that a frame was read. ")
			TEXT("The same dt, step_count (1..240, step_count*dt <= 8s), max_rows (1..512, default 64), asset_path, and emitter_name limits as read_niagara_gpu_sim_cache apply. ")
			TEXT("Does not accept save_asset, owner, or session_id. One queued or running job at a time."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Exact handle name or unique emitter name. Ambiguous matches are refused.")) },
			          { TEXT("dt"), NNumProp(TEXT("Required finite seconds per step, > 0 and <= 1/15.")) },
			          { TEXT("step_count"), NNumProp(TEXT("Required whole number of steps from 1 to 240. Product with dt must be <= 8 seconds.")) },
			          { TEXT("max_rows"), NNumProp(TEXT("Optional whole number of prefix rows from 1 to 512. Default 64.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("dt"), TEXT("step_count") }),
			&FVFXForgeNiagaraToolset::BeginGpuSimCache
		},
		{
			TEXT("poll_niagara_gpu_sim_cache"),
			TEXT("Retrieve one queued GPU SimCache job by its process-local job_id. success means the token was found. ")
			TEXT("status is pending, succeeded, or failed. capture_result is present only after capture returns, and its success field is the capture outcome."),
			NSchema({ { TEXT("job_id"), NStrProp(TEXT("job_id returned by begin_niagara_gpu_sim_cache.")) } },
			        { TEXT("job_id") }),
			&FVFXForgeNiagaraToolset::PollGpuSimCache
		},
		{
			TEXT("apply_niagara_batch"),
			FString::Printf(
				TEXT("Execute 1 to %d Niagara authoring operations inside ONE atomic transaction with ONE shared ")
				TEXT("Niagara compilation at the end and full post-compile invariant verification (including ")
				TEXT("Dead-Input static-switch lint DEAD_INPUT_HIDDEN_BY_SWITCH, pruned VALUE_NOT_PERSISTED detection, ")
				TEXT("curve key-count retention, static-switch retention, and renderer PostEditChangeProperty retention). ")
				TEXT("Recommended 2-Phase Workflow for zero hallucination and 10x-30x speed: ")
				TEXT("(1) Phase 1 (phase='structure_and_switches', include_resolved_inputs=true): batch add_module, ")
				TEXT("set_module_enabled, set_static_switch, add_renderer, add_user_parameter, set_emitter_local_space, ")
				TEXT("set_emitter_simulation -> compiles ONCE and returns resolved_touched_modules listing the exact ")
				TEXT("active writable pins unlocked by static switches plus stack_diagnostics. ")
				TEXT("(2) Phase 2 (phase='parameters_and_renderers'): batch set_module_input, set_module_input_curve, ")
				TEXT("set_module_input_source, set_module_input_random_range, set_renderer_property, ")
				TEXT("set_user_parameter_default, set_emitter_randomness -> compiles ONCE, verifies every constant ")
				TEXT("survived compilation without pruning, and optionally saves ONCE. ")
				TEXT("phase='auto' (default) allows independent ops while refusing blind runtime writes onto a module ")
				TEXT("whose topology/static-switch changed earlier in the same batch; pass phase='mixed' only when ")
				TEXT("exact post-switch V2 pin names are already known. Close the Niagara System editor tab first. ")
				TEXT("Any pre-compile, compile, post-compile VALUE_NOT_PERSISTED, or save failure pinpoints ")
				TEXT("failed_op_index and rolls back the entire batch atomically."),
				FVFXForgeNiagaraBatchOperations::MaxBatchOperations),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("phase"), NStrProp(TEXT("Optional: auto (default) | structure_and_switches | parameters_and_renderers | mixed.")) },
			          { TEXT("operations"), []()
			            {
			                TSharedRef<FJsonObject> Arr = NArrProp(TEXT("Ordered array of 1..64 Niagara operations, each carrying an 'op' field (add_module, add_stateless_emitter, set_module_enabled, set_static_switch, set_module_input, set_module_input_curve, set_module_input_source, set_module_input_random_range, add_renderer, set_renderer_property, add_user_parameter, set_user_parameter_default, set_emitter_local_space, set_emitter_simulation, set_emitter_randomness) plus that tool's arguments (omit asset_path and save_asset per item)."));
			                Arr->SetNumberField(TEXT("minItems"), 1);
			                Arr->SetNumberField(TEXT("maxItems"), FVFXForgeNiagaraBatchOperations::MaxBatchOperations);
			                TSharedRef<FJsonObject> Item = MakeShared<FJsonObject>();
			                Item->SetStringField(TEXT("type"), TEXT("object"));
			                Arr->SetObjectField(TEXT("items"), Item);
			                return Arr;
			            }() },
			          { TEXT("include_resolved_inputs"), NBoolProp(TEXT("Optional. When true (default whenever modules or static switches are modified), appends resolved_touched_modules with exact active writable pin names and write_types post-compile.")) },
			          { TEXT("include_stack_issues"), NBoolProp(TEXT("Optional, default true. Appends stack_diagnostics summary after compilation.")) },
			          { TEXT("allow_hidden_inputs"), NBoolProp(TEXT("Optional, default false. When false, refuses any runtime Module.* write still hidden by an inactive static switch post-compile (DEAD_INPUT_HIDDEN_BY_SWITCH) and rolls back the batch.")) },
			          { TEXT("compact_receipts"), NBoolProp(TEXT("Optional, default true. Returns token-efficient per-operation receipts preserving previous_value, applied_value, warnings and status.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save the Niagara System package ONCE after compilation and all post-compile invariants succeed.")) } },
			        { TEXT("asset_path"), TEXT("operations"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::ApplyNiagaraBatch
		},
		{
			TEXT("niagara_deterministic_capture"),
			TEXT("In-Editor deterministic Niagara fixed-timestep capture & metric probe (0s Editor shutdown/restart). Warms up W ticks at fixed dt (default 1/60s), synchronizes offscreen SceneCapture2D with an active CineCameraActor/CameraActor or explicit transform + ACES tonemapping (or linear HDR) at 1920x1080, computes per-frame luma/coverage/4-edge border clipping/Lucas-Kanade optical speed in RAM, optionally saves PNG frames + CaptureManifest.json, and auto-cleans temporary files without dirtying the level or Niagara System."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the UNiagaraSystem asset.")) },
			          { TEXT("actor_label"), NStrProp(TEXT("Optional active editor world Niagara actor label to mirror transform and baseline overrides.")) },
			          { TEXT("component_path"), NStrProp(TEXT("Optional exact UNiagaraComponent object path.")) },
			          { TEXT("camera_actor_label"), NStrProp(TEXT("Optional CineCameraActor / CameraActor label in active editor world (inherits lens FOV & PostProcessSettings).")) },
			          { TEXT("camera_object_path"), NStrProp(TEXT("Optional camera actor object path.")) },
			          { TEXT("camera_location"), MakeShared<FJsonObject>() },
			          { TEXT("camera_rotation"), MakeShared<FJsonObject>() },
			          { TEXT("look_at_location"), MakeShared<FJsonObject>() },
			          { TEXT("spawn_location"), MakeShared<FJsonObject>() },
			          { TEXT("fov_degrees"), NNumProp(TEXT("Optional horizontal FOV in [10, 150], default 60.")) },
			          { TEXT("tonemap_mode"), NStrProp(TEXT("Optional: aces_tonemapped (default, SCS_FinalToneCurveHDR) | linear_hdr (SCS_SceneColorHDR).")) },
			          { TEXT("lock_manual_exposure"), NBoolProp(TEXT("Optional, default true. Locks manual exposure so ACES auto-exposure never drifts across frames.")) },
			          { TEXT("manual_exposure_ev100"), NNumProp(TEXT("Optional manual EV100 bias in [-16, 16], default 0.0.")) },
			          { TEXT("resolution_x"), NNumProp(TEXT("Optional width in [64, 3840], default 1920.")) },
			          { TEXT("resolution_y"), NNumProp(TEXT("Optional height in [64, 2160], default 1080.")) },
			          { TEXT("dt"), NNumProp(TEXT("Optional fixed simulation step seconds in [1/240, 1/15], default 1/60.")) },
			          { TEXT("warmup_ticks"), NNumProp(TEXT("Optional warmup ticks before capture [0..3600], default 60.")) },
			          { TEXT("frame_count"), NNumProp(TEXT("Optional captured frame count [1..300], default 30.")) },
			          { TEXT("capture_every_n_ticks"), NNumProp(TEXT("Optional tick stride between captured frames [1..120], default 1.")) },
			          { TEXT("random_seed_offset"), NNumProp(TEXT("Optional deterministic integer seed offset, default 0.")) },
			          { TEXT("active_luma_threshold"), NNumProp(TEXT("Optional active pixel luma threshold, default 0.012.")) },
			          { TEXT("edge_band_px"), NNumProp(TEXT("Optional border inspection width in pixels, default 4.")) },
			          { TEXT("user_parameters"), MakeShared<FJsonObject>() },
			          { TEXT("isolated_preview"), NBoolProp(TEXT("Optional, default false. When true, captures inside an isolated FPreviewScene instead of the active editor world.")) },
			          { TEXT("save_frames"), NBoolProp(TEXT("Optional, default false. Persist PNG sequence + CaptureManifest.json to output_dir.")) },
			          { TEXT("cleanup_temp_files"), NBoolProp(TEXT("Optional. Defaults to !save_frames; removes transient output directories automatically.")) },
			          { TEXT("output_dir"), NStrProp(TEXT("Optional destination folder when save_frames=true.")) } },
			        { TEXT("asset_path") }),
			&FVFXForgeNiagaraToolset::DeterministicCapture
		},
		{
			TEXT("niagara_parameter_sweep"),
			TEXT("Batch in-editor User.* parameter sweep across K (1..24, sweet spot 8..16) parameter sets in ONE MCP call without recompiling HLSL or restarting UnrealEditor. Mutates only runtime Component OverrideParameters + ReinitializeSystem(), measures K x Metrics (luma, coverage, P99 HDR, 4-edge clipping, optical flow speed), ranks variants against constraints, and outputs 1 labeled ContactSheet.png."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the UNiagaraSystem asset.")) },
			          { TEXT("variants"), NArrProp(TEXT("Required array of 1..24 objects: [{ label: 'V01', user_parameters: { 'User.CurlGain': 120.0, ... } }].")) },
			          { TEXT("constraints"), MakeShared<FJsonObject>() },
			          { TEXT("actor_label"), NStrProp(TEXT("Optional active world Niagara actor label.")) },
			          { TEXT("component_path"), NStrProp(TEXT("Optional UNiagaraComponent object path.")) },
			          { TEXT("camera_actor_label"), NStrProp(TEXT("Optional CineCameraActor / CameraActor label.")) },
			          { TEXT("camera_object_path"), NStrProp(TEXT("Optional camera actor object path.")) },
			          { TEXT("camera_location"), MakeShared<FJsonObject>() },
			          { TEXT("camera_rotation"), MakeShared<FJsonObject>() },
			          { TEXT("look_at_location"), MakeShared<FJsonObject>() },
			          { TEXT("spawn_location"), MakeShared<FJsonObject>() },
			          { TEXT("fov_degrees"), NNumProp(TEXT("Optional horizontal FOV, default 60.")) },
			          { TEXT("tonemap_mode"), NStrProp(TEXT("Optional: aces_tonemapped (default) | linear_hdr.")) },
			          { TEXT("lock_manual_exposure"), NBoolProp(TEXT("Optional, default true.")) },
			          { TEXT("manual_exposure_ev100"), NNumProp(TEXT("Optional manual EV100 bias, default 0.0.")) },
			          { TEXT("resolution_x"), NNumProp(TEXT("Optional render width [64..1920], default 1280.")) },
			          { TEXT("resolution_y"), NNumProp(TEXT("Optional render height [64..1080], default 720.")) },
			          { TEXT("dt"), NNumProp(TEXT("Optional fixed dt, default 1/60.")) },
			          { TEXT("warmup_ticks"), NNumProp(TEXT("Optional warmup ticks per variant, default 60.")) },
			          { TEXT("sample_frames"), NNumProp(TEXT("Optional sampled frames per variant [1..16], default 4.")) },
			          { TEXT("sample_stride_ticks"), NNumProp(TEXT("Optional tick stride between samples [1..60], default 6.")) },
			          { TEXT("random_seed_offset"), NNumProp(TEXT("Optional deterministic seed offset, default 42.")) },
			          { TEXT("active_luma_threshold"), NNumProp(TEXT("Optional active pixel threshold, default 0.012.")) },
			          { TEXT("isolated_preview"), NBoolProp(TEXT("Optional, default false.")) },
			          { TEXT("contact_sheet_path"), NStrProp(TEXT("Optional output PNG path for the sweep contact sheet.")) } },
			        { TEXT("asset_path"), TEXT("variants") }),
			&FVFXForgeNiagaraToolset::ParameterSweep
		},
		{
			TEXT("lint_niagara_hlsl_physics"),
			TEXT("Fast (<3s) Static + Numeric Mathematical & Physics Linter for Niagara Scratch Pad HLSL (v1.1). Accepts inline hlsl_code and/or asset_path. Catches FPS-dependent damping missing DeltaTime, discontinuous if/sign/step velocity jumps (HLSL_PHYS_002b), FP32 sin()*43758.5 hash breakdown, one-sided wall suction, unclipped Simplex curl cavitation + missing SystemAge startup ramp (HLSL_PHYS_005b), comment-vs-body constant drift (HLSL_DOC_001), vertical flux imbalance + PBD depth-shear cancellation (HLSL_PHYS_006b: z_0 <= 0.45 * H_min), dual-kernel 3D Jacobian folding (simplex_0p5_c3 & ashima_0p6_mod289), and sub-voxel force spikes (force_sigma < 0.5 * voxel_size)."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("Optional /Game/ UNiagaraSystem path to extract and lint all CustomHlsl Scratch Pad nodes.")) },
			          { TEXT("hlsl_code"), NStrProp(TEXT("Optional inline Scratch Pad HLSL code string to lint before authoring.")) },
			          { TEXT("module_name"), NStrProp(TEXT("Optional label for inline hlsl_code.")) },
			          { TEXT("simplex_kernel"), NStrProp(TEXT("Optional: simplex_0p5_c3 (default C^3 0.5 kernel) | ashima_0p6_mod289 (1:1 Ashima mod289 0.6 derivatives).")) },
			          { TEXT("voxel_size"), NNumProp(TEXT("Optional grid/measurement voxel size for sub-voxel force width verification.")) },
			          { TEXT("force_sigma"), NNumProp(TEXT("Optional force/impulse kernel width sigma (must be >= 0.5 * voxel_size).")) },
			          { TEXT("domain_warp_amplitude"), NNumProp(TEXT("Optional geometric/SDF domain-warp amplitude for 3D Simplex Jacobian det(J) <= 0 folding audit.")) },
			          { TEXT("domain_warp_frequency"), NNumProp(TEXT("Optional domain-warp spatial frequency, default 1.0.")) },
			          { TEXT("max_folding_fraction"), NNumProp(TEXT("Optional max allowed det(J) <= 0 fraction, default 0.01 (1%).")) },
			          { TEXT("curl_frequency"), NNumProp(TEXT("Optional 3D Simplex curl frequency to measure speed p99/p50 centrifugal V^2/R ratio and divergence.")) },
			          { TEXT("curl_gain"), NNumProp(TEXT("Optional curl velocity gain, default 1.0.")) },
			          { TEXT("soft_clip_vmax"), NNumProp(TEXT("Optional tanh soft-clip velocity ceiling (>0 enables soft-clipping in curl audit).")) },
			          { TEXT("vertical_flux_samples"), NArrProp(TEXT("Optional 1D array of vertical velocity feed samples w(z) across [0..H] to verify depth-integrated mass conservation and PBD depth-shear z_0 <= 0.45 * H_min.")) },
			          { TEXT("vertical_h_min_ratio"), NNumProp(TEXT("Optional shallow trough depth ratio H_min / H in (0..1], default 1.0.")) },
			          { TEXT("max_zero_crossing_ratio"), NNumProp(TEXT("Optional max return-flow zero-crossing height ratio z_0 / H_min, default 0.45.")) },
			          { TEXT("fail_on_warnings"), NBoolProp(TEXT("Optional, default false. Treat physics warnings as gate failures.")) } },
			        {}),
			&FVFXForgeNiagaraToolset::LintHlslPhysics
		},
		{
			TEXT("probe_niagara_simcache"),
			TEXT("Standardized multi-emitter NiagaraSimCache diagnostic probe (v1.1, CPU & GPU emitters) + Screen Optical Flow Aperture-Trap cross-check in 1 MCP call. Extracts alive counts, velocity p10/p50/p90/p99, 2D/3D occupancy & cavitation holes, split-threshold multi-emitter seam CIE DeltaE2000 (<= 4.5 continuous_single_medium vs <= 10.0 secondary_splash_foam + 1-line analytical UV lag hint), Directional Half-Space ROI (front suction vs rear wake), Camera-Projected Component Hierarchy & Multi-Layer Overhang Ratio (z_top - z_under > dz_hollow), multi-lag temporal autocorrelation, and Aperture-Trap detector."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the UNiagaraSystem asset.")) },
			          { TEXT("dt"), NNumProp(TEXT("Optional fixed dt in [1/240, 1/15], default 1/60.")) },
			          { TEXT("warmup_ticks"), NNumProp(TEXT("Optional warmup ticks [1..3600], default 60.")) },
			          { TEXT("random_seed_offset"), NNumProp(TEXT("Optional seed offset, default 42.")) },
			          { TEXT("user_parameters"), MakeShared<FJsonObject>() },
			          { TEXT("occupancy_plane"), NStrProp(TEXT("Optional: XY (default) | XZ | YZ.")) },
			          { TEXT("occupancy_grid_dims"), NArrProp(TEXT("Optional [nx, ny] or [nx, ny, nz] occupancy grid resolution, default [16, 16, 1].")) },
			          { TEXT("occupancy_bounds_min"), MakeShared<FJsonObject>() },
			          { TEXT("occupancy_bounds_max"), MakeShared<FJsonObject>() },
			          { TEXT("expected_flow_direction"), MakeShared<FJsonObject>() },
			          { TEXT("half_space_axis"), MakeShared<FJsonObject>() },
			          { TEXT("half_space_origin"), MakeShared<FJsonObject>() },
			          { TEXT("camera_forward"), MakeShared<FJsonObject>() },
			          { TEXT("camera_actor_name"), NStrProp(TEXT("Optional camera actor name in EditorWorld for camera-projected component hierarchy audit.")) },
			          { TEXT("overhang_dz_hollow_cm"), NNumProp(TEXT("Optional hollow vertical gap threshold dz_hollow (cm) for 2-layer overhang ratio z_top - z_under > dz_hollow.")) },
			          { TEXT("min_valid_z"), NNumProp(TEXT("Optional minimum valid world Z height before flagging fallen/leaked particles.")) },
			          { TEXT("seam_medium_mode"), NStrProp(TEXT("Optional: continuous_single_medium (default, CIE DeltaE2000 <= 4.5) | secondary_splash_foam (<= 10.0).")) },
			          { TEXT("max_allowed_seam_de2000"), NNumProp(TEXT("Optional explicit override for max P90 CIE DeltaE2000 across overlapping emitters.")) },
			          { TEXT("autocorrelation_lags_seconds"), NArrProp(TEXT("Optional array of lag times in seconds (e.g. [10, 20, 30] or [2, 4, 6]) to test non-periodic evolution.")) },
			          { TEXT("max_allowed_periodic_acf"), NNumProp(TEXT("Optional max allowed temporal autocorrelation R(tau), default 0.85.")) },
			          { TEXT("check_optical_aperture"), NBoolProp(TEXT("Optional, default true. Cross-check projected SimCache particle speed against rendered optical flow.")) },
			          { TEXT("external_optical_flow_px_per_sec"), NNumProp(TEXT("Optional externally measured Farneback optical speed (px/s) to cross-check against SimCache.")) },
			          { TEXT("previous_simcache_speed_p50_cms"), NNumProp(TEXT("Optional previous iteration SimCache p50 speed (cm/s) for cross-iteration Aperture Trap detection.")) },
			          { TEXT("previous_optical_flow_px_per_sec"), NNumProp(TEXT("Optional previous iteration optical flow speed (px/s).")) },
			          { TEXT("isolated_preview"), NBoolProp(TEXT("Optional, default true.")) } },
			        { TEXT("asset_path") }),
			&FVFXForgeNiagaraToolset::ProbeSimCache
		},
		{
			TEXT("verify_niagara_runtime_contracts"),
			TEXT("Verify delivery runtime contracts inside UnrealEditor (0s restart): (1) LiveSwap 0-Reset Continuity — mutates User.* (Texture / Float / LinearColor, including synthetic '__SOLID_BLACK__' and '__SOLID_WHITE__') on a running component without ResetSystem and verifies monotonic SystemAge + Particle UniqueID/ID/Trajectory continuity; (2) Pure Black (0,0,0) Zero-Lift Preservation — verifies pure-black (0,0,0) input yields output RGB == (0,0,0) with zero brightness-normalization gray lift while pure-white (1,1,1) produces active contrast."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the UNiagaraSystem asset.")) },
			          { TEXT("color_or_texture_parameter"), NStrProp(TEXT("Optional exposed User.* Texture or LinearColor parameter name (auto-tests LiveSwap + pure black (0,0,0) + pure white (1,1,1)).")) },
			          { TEXT("live_swap_parameters"), MakeShared<FJsonObject>() },
			          { TEXT("black_test_parameters"), MakeShared<FJsonObject>() },
			          { TEXT("white_test_parameters"), MakeShared<FJsonObject>() },
			          { TEXT("dt"), NNumProp(TEXT("Optional fixed dt, default 1/60.")) },
			          { TEXT("warmup_ticks"), NNumProp(TEXT("Optional warmup ticks before live swap, default 60.")) },
			          { TEXT("black_settle_ticks"), NNumProp(TEXT("Optional ticks to settle pure-black/white test, default 45.")) },
			          { TEXT("random_seed_offset"), NNumProp(TEXT("Optional seed offset, default 42.")) },
			          { TEXT("min_continuity_ratio"), NNumProp(TEXT("Optional minimum surviving particle continuity ratio, default 0.92.")) },
			          { TEXT("max_trajectory_error_cm"), NNumProp(TEXT("Optional max predicted trajectory deviation in cm, default 20.0.")) },
			          { TEXT("black_rgb_epsilon"), NNumProp(TEXT("Optional max allowed RGB lift on pure black (0,0,0), default 0.0001.")) },
			          { TEXT("verify_white_contrast"), NBoolProp(TEXT("Optional, default true. Confirms white (1,1,1) produces active RGB output.")) } },
			        { TEXT("asset_path") }),
			&FVFXForgeNiagaraToolset::VerifyRuntimeContracts
		},
		{
			TEXT("add_stateless_emitter"),
			TEXT("Add a native Lightweight / Stateless Niagara Emitter (ENiagaraEmitterMode::Stateless, UNiagaraStatelessEmitter) to an existing /Game/ Niagara System with reserved-namespace collision safety, default spawn info, template, SpriteRenderer, overview graph synchronization, compile, and optional save. Ideal for low-CPU/low-memory ambient dust, sparks, debris, and rain layers on UE 5.8 and UE 5.9+."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Optional base handle name (default 'Lightweight'); automatically uniquified and validated against reserved Niagara namespaces.")) },
			          { TEXT("material_path"), NStrProp(TEXT("Optional UMaterialInterface path for the default SpriteRenderer (defaults to DefaultSpriteMaterial).")) },
			          { TEXT("allow_live_editor"), NBoolProp(TEXT("Optional, default false. Refresh an open Niagara System editor view model when true.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save package after compile; false keeps the Stateless emitter in memory.")) } },
			        { TEXT("asset_path"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::AddStatelessEmitter
		},
		{
			TEXT("inspect_simulation_stage_stack"),
			TEXT("Read-only UE 5.9+ Simulation Stage External Stack inspector (FNiagaraExt_StackItemReference::SimulationStage + FNiagaraExt_EnumEntry). Reports every GPU Simulation Stage on the target emitter with its ordered modules, input values, visibility/editability, static-switch flags, HLSL-expression capability, and EnumEntries (authored Name + UI DisplayName). Never dirties the package."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the UNiagaraSystem asset.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Required GPU emitter handle or unique emitter name.")) },
			          { TEXT("stage_name"), NStrProp(TEXT("Optional Simulation Stage name filter.")) },
			          { TEXT("stage_index"), NNumProp(TEXT("Optional zero-based Simulation Stage index filter.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name") }),
			&FVFXForgeNiagaraToolset::InspectSimulationStageStack
		},
		{
			TEXT("edit_simulation_stage_stack"),
			TEXT("UE 5.9+ direct Simulation Stage External Stack editor via FNiagaraExt_StackItemReference::SimulationStage and UNiagaraExternalEditUtilities. Supports action = 'add_module' | 'remove_module' | 'set_module_enabled' | 'set_input' (value_mode = 'literal' for float/int/bool/vec2/vec3/position/vec4/color/enum-by-Name-or-DisplayName, 'linked', or 'hlsl_expression') inside an atomic transaction with compilation and optional save."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the existing UNiagaraSystem asset.")) },
			          { TEXT("emitter_name"), NStrProp(TEXT("Required GPU emitter handle or unique emitter name.")) },
			          { TEXT("stage_name"), NStrProp(TEXT("Simulation Stage name (provide stage_name or stage_index).")) },
			          { TEXT("stage_index"), NNumProp(TEXT("Zero-based Simulation Stage index (provide stage_name or stage_index).")) },
			          { TEXT("action"), NStrProp(TEXT("Required: add_module | remove_module | set_module_enabled | set_input.")) },
			          { TEXT("module_script_path"), NStrProp(TEXT("Required when action='add_module': UNiagaraScript asset path.")) },
			          { TEXT("module_name"), NStrProp(TEXT("Required for remove_module, set_module_enabled, and set_input: exact module name in the Simulation Stage stack.")) },
			          { TEXT("enabled"), NBoolProp(TEXT("Required when action='set_module_enabled'.")) },
			          { TEXT("input_name"), NStrProp(TEXT("Required when action='set_input': exact module input name.")) },
			          { TEXT("value_mode"), NStrProp(TEXT("Optional for set_input: literal (default) | linked | hlsl_expression.")) },
			          { TEXT("value"), MakeShared<FJsonObject>() },
			          { TEXT("parameter_name"), NStrProp(TEXT("Required when value_mode='linked' (e.g. 'Particles.Velocity' or 'User.GridGain').")) },
			          { TEXT("hlsl_expression"), NStrProp(TEXT("Required when value_mode='hlsl_expression'.")) },
			          { TEXT("allow_live_editor"), NBoolProp(TEXT("Optional, default false.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Required. Save package after compile; false keeps the edit in memory.")) } },
			        { TEXT("asset_path"), TEXT("emitter_name"), TEXT("action"), TEXT("save_asset") }),
			&FVFXForgeNiagaraToolset::EditSimulationStageStack
		},
		{
			TEXT("apply_stack_issue_fix"),
			TEXT("Inspect and programmatically execute Niagara Stack Issue auto-fixes (Fix-style delegates) via UNiagaraExternalEditUtilities::GetStackIssues & ApplyStackIssueFix. Pass list_only=true (or omit issue_id/fix_id/apply_all_fixes) to list all stack issues and their programmatic fix IDs without mutating the asset; pass issue_id + fix_id to execute one targeted fix, or apply_all_fixes=true to iteratively apply up to 16 programmatic fixes and re-verify."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("/Game/ path to the UNiagaraSystem asset.")) },
			          { TEXT("list_only"), NBoolProp(TEXT("Optional. When true, lists current stack issues and available Fix-style delegates without modifying or dirtying the package.")) },
			          { TEXT("issue_id"), NStrProp(TEXT("Target IssueId reported by GetStackIssues / list_only.")) },
			          { TEXT("fix_id"), NStrProp(TEXT("Target FixId reported under fixes[] with can_apply_programmatically=true.")) },
			          { TEXT("apply_all_fixes"), NBoolProp(TEXT("Optional, default false. Iteratively applies up to 16 available Fix-style delegates.")) },
			          { TEXT("allow_live_editor"), NBoolProp(TEXT("Optional, default false.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Optional, default false. Save package after applying fixes.")) } },
			        { TEXT("asset_path") }),
			&FVFXForgeNiagaraToolset::ApplyStackIssueFix
		},
		{
			TEXT("assemble_system_from_spec"),
			TEXT("Declarative Single-Compile Multi-Emitter Niagara System Assembler (v1.3). Creates or replaces an entire /Game/ UNiagaraSystem (1..16 Standard CPU/GPU and Stateless emitters, User.* scalar/vector/color/Texture/VectorField/Spline parameters, V2 modules, static switches, module inputs, curves, dynamic input sources, random ranges, renderers, renderer properties, and fixed bounds) in ONE atomic call with deferred single compilation (< 6s) and clean rollback on error."),
			NSchema({ { TEXT("asset_path"), NStrProp(TEXT("Required /Game/ path to create or replace the UNiagaraSystem asset.")) },
			          { TEXT("overwrite_existing"), NBoolProp(TEXT("Optional, default false. When true, replaces existing emitter handles on an existing UNiagaraSystem.")) },
			          { TEXT("save_asset"), NBoolProp(TEXT("Optional, default false. Save the assembled UNiagaraSystem package to disk after compilation.")) },
			          { TEXT("fixed_bounds"), MakeShared<FJsonObject>() },
			          { TEXT("user_parameters"), NArrProp(TEXT("Optional array of User.* parameter specs ({param_name, param_type, default_value | default_asset_path}). Supports float, int, bool, vec2, vec3, vec4, color, quat, Texture, VectorField, and Spline.")) },
			          { TEXT("emitters"), NArrProp(TEXT("Required array of 1..16 emitter specs ({emitter_name, kind:'standard'|'stateless', sim_target, local_space, fixed_bounds, clear_default_renderers, modules, static_switches, renderers, inputs, curves, sources, random_ranges, renderer_properties, simulation_stages}).")) },
			          { TEXT("allow_hidden_inputs"), NBoolProp(TEXT("Optional, default false. Permit runtime writes to inputs gated off by an inactive static switch.")) } },
			        { TEXT("asset_path"), TEXT("emitters") }),
			&FVFXForgeNiagaraToolset::AssembleSystemFromSpec
		},
	};

	for (const FEntry& E : Entries)
	{
		FVFXForgeToolDefinition D;
		D.ToolsetName = NiagaraToolsetName;
		D.Name = E.Name;
		D.Description = E.Desc;
		D.InputSchema = E.Schema;
		D.Execute.BindRaw(this, E.Method);
		FString Err;
		if (!Registry.RegisterTool(D, Err))
		{
			UE_LOG(LogTemp, Error, TEXT("Forge Niagara: failed to register %s: %s"), *E.Name, *Err);
		}
	}
}

bool FVFXForgeNiagaraToolset::SpawnNiagaraSystem(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraOperations::SpawnNiagaraSystem(In, Out); }
bool FVFXForgeNiagaraToolset::ApplyNiagaraBatch(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraBatchOperations::ApplyBatch(In, Out); }
bool FVFXForgeNiagaraToolset::DeterministicCapture(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraLookdevCapture::DeterministicCapture(In, Out); }
bool FVFXForgeNiagaraToolset::ParameterSweep(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraLookdevCapture::ParameterSweep(In, Out); }
bool FVFXForgeNiagaraToolset::LintHlslPhysics(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraHlslPhysicsLinter::LintPhysics(In, Out); }
bool FVFXForgeNiagaraToolset::ProbeSimCache(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraSimCacheProbe::ProbeSimCache(In, Out); }
bool FVFXForgeNiagaraToolset::VerifyRuntimeContracts(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraRuntimeContracts::VerifyRuntimeContracts(In, Out); }
bool FVFXForgeNiagaraToolset::AddStatelessEmitter(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagara59Features::AddStatelessEmitter(In, Out); }
bool FVFXForgeNiagaraToolset::InspectSimulationStageStack(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagara59Features::InspectSimulationStageStack(In, Out); }
bool FVFXForgeNiagaraToolset::EditSimulationStageStack(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagara59Features::EditSimulationStageStack(In, Out); }
bool FVFXForgeNiagaraToolset::ApplyStackIssueFix(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagara59Features::ApplyStackIssueFix(In, Out); }
bool FVFXForgeNiagaraToolset::SetNiagaraParameter(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraOperations::SetNiagaraParameter(In, Out); }
bool FVFXForgeNiagaraToolset::ClearNiagaraParameterOverride(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraOperations::ClearNiagaraParameterOverride(In, Out); }
bool FVFXForgeNiagaraToolset::GetNiagaraParameter(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraOperations::GetNiagaraParameter(In, Out); }
bool FVFXForgeNiagaraToolset::ActivateSystem(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraOperations::ActivateSystem(In, Out); }
bool FVFXForgeNiagaraToolset::ListUserParameters(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraOperations::ListUserParameters(In, Out); }
bool FVFXForgeNiagaraToolset::RestartSystem(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraOperations::RestartSystem(In, Out); }
bool FVFXForgeNiagaraToolset::CompileNiagaraSystem(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out)) return false;
	FString Path;
	if (!In.IsValid() || !(In->TryGetStringField(TEXT("asset_path"), Path) || In->TryGetStringField(TEXT("system_path"), Path)) || Path.IsEmpty())
	{
		Out = NError(TEXT("INVALID_ARGUMENT"), TEXT("asset_path (or legacy system_path) is required."));
		return false;
	}
	bool bForce = false;
	if (In->HasField(TEXT("force")) && !In->TryGetBoolField(TEXT("force"), bForce))
	{
		Out = NError(TEXT("INVALID_ARGUMENT"), TEXT("force must be boolean."));
		return false;
	}
	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *Path);
	if (!System)
	{
		Out = NError(TEXT("ASSET_NOT_FOUND"), TEXT("asset_path does not resolve to a Niagara System."));
		return false;
	}
	const bool bRequested = System->RequestCompile(bForce, nullptr, nullptr);
	System->WaitForCompilationComplete(false, false);
	const bool bPending = System->HasOutstandingCompilationRequests(true);
	bool bScriptError = false;
	bool bAllScriptsCurrent = true;
	TArray<TSharedPtr<FJsonValue>> Scripts;
	auto AddScript = [&Scripts, &bScriptError, &bAllScriptsCurrent](const UNiagaraScript* Script)
	{
		if (!Script) return;
		const ENiagaraScriptCompileStatus Status = Script->GetLastCompileStatus();
		bScriptError |= Status == ENiagaraScriptCompileStatus::NCS_Error;
		bAllScriptsCurrent &= Status == ENiagaraScriptCompileStatus::NCS_UpToDate
			|| Status == ENiagaraScriptCompileStatus::NCS_UpToDateWithWarnings
			|| Status == ENiagaraScriptCompileStatus::NCS_ComputeUpToDateWithWarnings;
		TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("path"), Script->GetPathName());
		Entry->SetStringField(TEXT("status"), StaticEnum<ENiagaraScriptCompileStatus>()->GetNameStringByValue(static_cast<int64>(Status)));
		Scripts.Add(MakeShared<FJsonValueObject>(Entry));
	};
	AddScript(System->GetSystemSpawnScript());
	AddScript(System->GetSystemUpdateScript());
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		const FVersionedNiagaraEmitterData* Data = Instance.Emitter ? Instance.GetEmitterData() : nullptr;
		if (!Data) continue;
		TArray<UNiagaraScript*> EmitterScripts;
		Data->GetScripts(EmitterScripts, true, false);
		for (const UNiagaraScript* Script : EmitterScripts) AddScript(Script);
	}
	Out = MakeShared<FJsonObject>();
	Out->SetBoolField(TEXT("success"), !bScriptError);
	Out->SetStringField(TEXT("asset_path"), System->GetPathName());
	Out->SetBoolField(TEXT("compile_requested"), bRequested);
	Out->SetBoolField(TEXT("outstanding_compilation"), bPending);
	Out->SetBoolField(TEXT("compile_healthy"), !bScriptError && !bPending && bAllScriptsCurrent);
	Out->SetStringField(TEXT("validation_scope"), TEXT("compile_only; stack warnings and required DI bindings are not validated by this tool"));
	Out->SetBoolField(TEXT("stack_validation_performed"), false);
	Out->SetStringField(TEXT("next_validation_tool"), TEXT("VFXReview.get_niagara_compile_diagnostics"));
	Out->SetArrayField(TEXT("scripts"), Scripts);
	if (bScriptError) Out->SetStringField(TEXT("error_code"), TEXT("NIAGARA_COMPILE_ERROR"));
	return !bScriptError;
}

bool FVFXForgeNiagaraToolset::SetNiagaraPreviewSimulation(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out)) return false;
	FString Path;
	if (!In.IsValid() || !(In->TryGetStringField(TEXT("asset_path"), Path) || In->TryGetStringField(TEXT("system_path"), Path)) || Path.IsEmpty())
	{
		Out = NError(TEXT("INVALID_ARGUMENT"), TEXT("asset_path (or legacy system_path) is required."));
		return false;
	}
	bool bPlaying = false;
	bool bReset = false;
	const bool bHasPlaying = In->HasField(TEXT("playing"));
	const bool bHasReset = In->HasField(TEXT("reset"));
	if ((!bHasPlaying && !bHasReset)
		|| (bHasPlaying && !In->TryGetBoolField(TEXT("playing"), bPlaying))
		|| (bHasReset && !In->TryGetBoolField(TEXT("reset"), bReset)))
	{
		Out = NError(TEXT("INVALID_ARGUMENT"), TEXT("Supply boolean playing and/or reset."));
		return false;
	}
	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *Path);
	if (!System)
	{
		Out = NError(TEXT("ASSET_NOT_FOUND"), TEXT("asset_path does not resolve to a Niagara System."));
		return false;
	}
	TSharedPtr<FNiagaraSystemViewModel> ViewModel = FModuleManager::LoadModuleChecked<FNiagaraEditorModule>(TEXT("NiagaraEditor")).GetExistingViewModelForSystem(System);
	UNiagaraComponent* Preview = ViewModel.IsValid() ? ViewModel->GetPreviewComponent() : nullptr;
	if (!Preview)
	{
		Out = NError(TEXT("PREVIEW_NOT_OPEN"), TEXT("Open this Niagara System in the editor before controlling its preview."));
		return false;
	}
	if (bReset) Preview->ReinitializeSystem();
	if (bHasPlaying) Preview->SetPaused(!bPlaying);
	Out = MakeShared<FJsonObject>();
	Out->SetBoolField(TEXT("success"), true);
	Out->SetStringField(TEXT("asset_path"), System->GetPathName());
	Out->SetBoolField(TEXT("reset"), bReset);
	Out->SetBoolField(TEXT("playing"), !Preview->IsPaused());
	Out->SetStringField(TEXT("scope"), TEXT("niagara_editor_preview_component_only"));
	return true;
}
bool FVFXForgeNiagaraToolset::InspectNiagaraComponents(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return VFXForgeNiagaraLiveComponentInspection::Inspect(In, Out); }
bool FVFXForgeNiagaraToolset::AuthorMagicCircleSystem(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraRecipeOperations::AuthorMagicCircleSystem(In, Out); }
bool FVFXForgeNiagaraToolset::AddUserParameter(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraUserParameterOperations::AddUserParameter(In, Out); }
bool FVFXForgeNiagaraToolset::RemoveUserParameter(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraUserParameterOperations::RemoveUserParameter(In, Out); }
bool FVFXForgeNiagaraToolset::SetUserParameterDefault(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraUserParameterOperations::SetUserParameterDefault(In, Out); }
bool FVFXForgeNiagaraToolset::GetUserParameterDefaults(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraUserParameterOperations::GetUserParameterDefaults(In, Out); }
bool FVFXForgeNiagaraToolset::AddTextureUserParameter(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraTextureUserParameterOperations::AddTextureUserParameter(In, Out); }
bool FVFXForgeNiagaraToolset::GetTextureUserParameter(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraTextureUserParameterOperations::GetTextureUserParameter(In, Out); }
bool FVFXForgeNiagaraToolset::SetTextureUserParameter(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraTextureUserParameterOperations::SetTextureUserParameter(In, Out); }
bool FVFXForgeNiagaraToolset::ConfigureUserParameterInterface(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraUserParameterInterfaceOperations::ConfigureInterface(In, Out); }
bool FVFXForgeNiagaraToolset::SetModuleInput(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraModuleInputOperations::SetModuleInput(In, Out); }
bool FVFXForgeNiagaraToolset::SetModuleInputSource(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out)) return false;
	const bool bSucceeded = FVFXForgeNiagaraInputSourceOperations::SetModuleInputSource(In, Out);
	if (bSucceeded) AppendDirectKillWarning(In, Out);
	return bSucceeded;
}
bool FVFXForgeNiagaraToolset::SetModuleInputRandomRange(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraInputSourceOperations::SetModuleInputRandomRange(In, Out); }
bool FVFXForgeNiagaraToolset::SetModuleChildLiteral(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraInputSourceOperations::SetModuleChildLiteral(In, Out); }
bool FVFXForgeNiagaraToolset::SetModuleInputCurve(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraCurveInputOperations::SetModuleInputCurve(In, Out); }
bool FVFXForgeNiagaraToolset::GetModuleInputCurve(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraCurveInputOperations::GetModuleInputCurve(In, Out); }
bool FVFXForgeNiagaraToolset::CreateSystem(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraStructureOperations::CreateSystem(In, Out); }
bool FVFXForgeNiagaraToolset::CreateEmitter(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraStructureOperations::CreateEmitter(In, Out); }
bool FVFXForgeNiagaraToolset::InspectNiagaraSystem(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out))
	{
		return false;
	}

	if (!In.IsValid())
	{
		Out = NError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}

	const FString AssetPath = In->GetStringField(TEXT("asset_path"));
	int32 MaxEmitters = FVFXForgeNiagaraInspection::DefaultMaxEmitters;
	int32 MaxModules = FVFXForgeNiagaraInspection::DefaultMaxModules;
	if (!NReadLimit(In, TEXT("max_emitters"), MaxEmitters, MaxEmitters, Out)
		|| !NReadLimit(In, TEXT("max_modules"), MaxModules, MaxModules, Out))
	{
		return false;
	}

	return FVFXForgeNiagaraInspection::Inspect(AssetPath, MaxEmitters, MaxModules, Out);
}

bool FVFXForgeNiagaraToolset::GetModuleInputs(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out))
	{
		return false;
	}

	if (!In.IsValid())
	{
		Out = NError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}

	FVFXForgeNiagaraInspection::FModuleInputQuery Query;
	Query.AssetPath = In->GetStringField(TEXT("asset_path"));
	In->TryGetStringField(TEXT("emitter_name"), Query.EmitterName);
	In->TryGetStringField(TEXT("stage_label"), Query.StageLabel);
	In->TryGetStringField(TEXT("module_name"), Query.ModuleName);
	if (!NReadLimit(In, TEXT("max_modules"), Query.MaxModules, Query.MaxModules, Out)
		|| !NReadLimit(In, TEXT("max_inputs_per_module"), Query.MaxInputsPerModule, Query.MaxInputsPerModule, Out)
		|| !NReadLimit(In, TEXT("max_source_depth"), Query.MaxSourceDepth, Query.MaxSourceDepth, Out)
		|| !NReadLimit(
			In,
			TEXT("max_source_nodes_per_input"),
			Query.MaxSourceNodesPerInput,
			Query.MaxSourceNodesPerInput,
			Out))
	{
		return false;
	}

	FString View=TEXT("raw");
    if(In->HasField(TEXT("view"))&&!In->TryGetStringField(TEXT("view"),View)){Out=NError(TEXT("INVALID_ARGUMENT"),TEXT("view must be raw or resolved."));return false;}
    if(View==TEXT("resolved"))return VFXForgeNiagaraInputResolver::Read(In,Query,Out);
    if(View!=TEXT("raw")){Out=NError(TEXT("INVALID_ARGUMENT"),TEXT("view must be raw or resolved."));return false;}
    return FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Out);
}

bool FVFXForgeNiagaraToolset::InspectNiagaraScriptGraph(
	const TSharedPtr<FJsonObject>& In,
	TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out))
	{
		return false;
	}
	if (!In.IsValid())
	{
		Out = NError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}
	FString ScriptPath;
	if (!In->TryGetStringField(TEXT("script_path"), ScriptPath) || ScriptPath.IsEmpty())
	{
		Out = NError(TEXT("INVALID_ARGUMENT"), TEXT("script_path must be a non-empty string."));
		return false;
	}
	int32 MaxNodes = FVFXForgeNiagaraInspection::DefaultMaxScriptNodes;
	int32 MaxPins = FVFXForgeNiagaraInspection::DefaultMaxPinsPerNode;
	if (!NReadLimit(In, TEXT("max_nodes"), MaxNodes, MaxNodes, Out)
		|| !NReadLimit(In, TEXT("max_pins_per_node"), MaxPins, MaxPins, Out))
	{
		return false;
	}
	return FVFXForgeNiagaraInspection::InspectScriptGraph(ScriptPath, MaxNodes, MaxPins, Out);
}

bool FVFXForgeNiagaraToolset::ExportNiagaraRecipe(
	const TSharedPtr<FJsonObject>& In,
	TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out))
	{
		return false;
	}
	if (!In.IsValid())
	{
		Out = NError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}
	FString AssetPath;
	if (!In->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty())
	{
		Out = NError(TEXT("INVALID_ARGUMENT"), TEXT("asset_path must be a non-empty string."));
		return false;
	}
	bool bIncludeEngineScripts = false;
	if (In->HasField(TEXT("include_engine_script_graphs"))
		&& !In->TryGetBoolField(TEXT("include_engine_script_graphs"), bIncludeEngineScripts))
	{
		Out = NError(TEXT("INVALID_ARGUMENT"), TEXT("include_engine_script_graphs must be a boolean."));
		return false;
	}
	int32 MaxDependencies = FVFXForgeNiagaraRecipeInspection::DefaultMaxDependencies;
	if (!NReadLimit(
		In,
		TEXT("max_dependencies"),
		MaxDependencies,
		MaxDependencies,
		Out))
	{
		return false;
	}
	return FVFXForgeNiagaraRecipeInspection::ExportRecipe(
		AssetPath,
		bIncludeEngineScripts,
		MaxDependencies,
		Out);
}

bool FVFXForgeNiagaraToolset::GetRendererProperties(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out))
	{
		return false;
	}

	if (!In.IsValid())
	{
		Out = NError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}

	FVFXForgeNiagaraInspection::FRendererQuery Query;
	Query.AssetPath = In->GetStringField(TEXT("asset_path"));
	In->TryGetStringField(TEXT("emitter_name"), Query.EmitterName);
	In->TryGetStringField(TEXT("property_name"), Query.PropertyName);

	// renderer_index is optional here, unlike in the writer, and 0 is a valid value - so it cannot share
	// NReadLimit, which requires 1 or more. INDEX_NONE stays the "every renderer" marker.
	if (In->HasField(TEXT("renderer_index")))
	{
		double Requested = 0.0;
		if (!In->TryGetNumberField(TEXT("renderer_index"), Requested)
			|| !FMath::IsFinite(Requested)
			|| Requested < 0.0
			|| FMath::FloorToDouble(Requested) != Requested)
		{
			Out = NError(
				TEXT("INVALID_ARGUMENT"),
				TEXT("renderer_index must be a whole number of 0 or more; omit it to read every renderer."));
			return false;
		}
		Query.RendererIndex = Requested >= static_cast<double>(MAX_int32)
			? MAX_int32
			: FMath::FloorToInt(Requested);
	}

	if (!NReadLimit(
			In,
			TEXT("max_properties_per_renderer"),
			Query.MaxPropertiesPerRenderer,
			Query.MaxPropertiesPerRenderer,
			Out))
	{
		return false;
	}

	return FVFXForgeNiagaraInspection::ReadRendererProperties(Query, Out);
}

bool FVFXForgeNiagaraToolset::AddRenderer(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out)) return false;
	return FVFXForgeNiagaraRendererOperations::AddRenderer(In, Out);
}

bool FVFXForgeNiagaraToolset::RemoveRenderer(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out)) return false;
	return FVFXForgeNiagaraRendererOperations::RemoveRenderer(In, Out);
}

bool FVFXForgeNiagaraToolset::MoveRenderer(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out)) return false;
	return FVFXForgeNiagaraRendererOperations::MoveRenderer(In, Out);
}

bool FVFXForgeNiagaraToolset::SetRendererProperty(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out))
	{
		return false;
	}

	return FVFXForgeNiagaraRendererOperations::SetRendererProperty(In, Out);
}

bool FVFXForgeNiagaraToolset::GetRibbonLinkOrderBinding(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out))
	{
		return false;
	}
	return FVFXForgeNiagaraRendererOperations::GetRibbonLinkOrderBinding(In, Out);
}

bool FVFXForgeNiagaraToolset::GetLightRendererBindings(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out)) return false;
	return FVFXForgeNiagaraRendererOperations::GetLightRendererBindings(In, Out);
}

bool FVFXForgeNiagaraToolset::SetLightRendererBinding(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out)) return false;
	return FVFXForgeNiagaraRendererOperations::SetLightRendererBinding(In, Out);
}

bool FVFXForgeNiagaraToolset::SetSpriteRendererBinding(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	return FVFXForgeNiagaraRendererOperations::SetSpriteRendererBinding(In, Out);
}

bool FVFXForgeNiagaraToolset::SetRibbonLinkOrderBinding(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out))
	{
		return false;
	}
	return FVFXForgeNiagaraRendererOperations::SetRibbonLinkOrderBinding(In, Out);
}

bool FVFXForgeNiagaraToolset::AddEventHandler(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraAdvancedStructureOperations::AddEventHandler(In, Out); }
bool FVFXForgeNiagaraToolset::RemoveEventHandler(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraAdvancedStructureOperations::RemoveEventHandler(In, Out); }
bool FVFXForgeNiagaraToolset::AddSimulationStage(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraAdvancedStructureOperations::AddSimulationStage(In, Out); }
bool FVFXForgeNiagaraToolset::RemoveSimulationStage(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraAdvancedStructureOperations::RemoveSimulationStage(In, Out); }
bool FVFXForgeNiagaraToolset::GetDataInterfaceBinding(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraAdvancedStructureOperations::GetDataInterfaceBinding(In, Out); }
bool FVFXForgeNiagaraToolset::SetDataInterfaceBinding(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraAdvancedStructureOperations::SetDataInterfaceBinding(In, Out); }
bool FVFXForgeNiagaraToolset::SetSimulationStageEnabled(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraAdvancedStructureOperations::SetSimulationStageEnabled(In, Out); }
bool FVFXForgeNiagaraToolset::MoveSimulationStage(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const { if (!EnsureGT(Out)) return false; return FVFXForgeNiagaraAdvancedStructureOperations::MoveSimulationStage(In, Out); }

bool FVFXForgeNiagaraToolset::AddEmitter(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out)) return false;
	return FVFXForgeNiagaraStructureOperations::AddEmitter(In, Out);
}

bool FVFXForgeNiagaraToolset::CloneEmitterInstance(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out)) return false;
	return FVFXForgeNiagaraStructureOperations::CloneEmitterInstance(In, Out);
}

bool FVFXForgeNiagaraToolset::CopyEmitterInstanceBetweenSystems(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out)) return false;
	return FVFXForgeNiagaraStructureOperations::CopyEmitterInstanceBetweenSystems(In, Out);
}

bool FVFXForgeNiagaraToolset::RemoveEmitter(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out)) return false;
	return FVFXForgeNiagaraStructureOperations::RemoveEmitter(In, Out);
}

bool FVFXForgeNiagaraToolset::AddModule(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out)) return false;
	return FVFXForgeNiagaraStructureOperations::AddModule(In, Out);
}
bool FVFXForgeNiagaraToolset::CreateScratchPadModule(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out)) return false;
	return FVFXForgeNiagaraStructureOperations::CreateScratchPadModule(In, Out);
}

bool FVFXForgeNiagaraToolset::ExposeScratchPadAddInputs(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out)) return false;
	return FVFXForgeNiagaraStructureOperations::ExposeScratchPadAddInputs(In, Out);
}

bool FVFXForgeNiagaraToolset::RemoveModule(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out)) return false;
	return FVFXForgeNiagaraStructureOperations::RemoveModule(In, Out);
}

bool FVFXForgeNiagaraToolset::BuildScratchPadExample(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out)) return false;
	return FVFXForgeNiagaraStructureOperations::BuildScratchPadExample(In, Out);
}

bool FVFXForgeNiagaraToolset::BuildScratchPadGraph(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out)) return false;
	return FVFXForgeNiagaraStructureOperations::BuildScratchPadGraph(In, Out);
}

bool FVFXForgeNiagaraToolset::SetScratchPadCustomHlsl(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out)) return false;
	return FVFXForgeNiagaraStructureOperations::SetScratchPadCustomHlsl(In, Out);
}

bool FVFXForgeNiagaraToolset::LayoutScratchPadGraph(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out) || !In.IsValid()) return false;
	TSharedRef<FJsonObject> Args = MakeShared<FJsonObject>();
	Args->Values = In->Values;
	Args->SetStringField(TEXT("recipe"), TEXT("compact_layout"));
	return FVFXForgeNiagaraStructureOperations::BuildScratchPadExample(Args, Out);
}

bool FVFXForgeNiagaraToolset::ReplaceModule(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out)) return false;
	return FVFXForgeNiagaraStructureOperations::ReplaceModule(In, Out);
}

bool FVFXForgeNiagaraToolset::MoveModule(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out)) return false;
	return FVFXForgeNiagaraStructureOperations::MoveModule(In, Out);
}

bool FVFXForgeNiagaraToolset::SetModuleEnabled(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out)) return false;
	return FVFXForgeNiagaraStructureOperations::SetModuleEnabled(In, Out);
}

namespace
{
bool ReadStrictBool(
	const TSharedPtr<FJsonObject>& In,
	const TCHAR* Field,
	const bool bDefault,
	bool& OutValue,
	TSharedPtr<FJsonObject>& Out)
{
	OutValue = bDefault;
	if (!In.IsValid() || !In->HasField(Field))
	{
		return true;
	}
	const TSharedPtr<FJsonValue> Value = In->TryGetField(Field);
	if (!Value.IsValid() || Value->Type != EJson::Boolean || !Value->TryGetBool(OutValue))
	{
		Out = NError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(TEXT("%s must be a JSON boolean, not a number."), Field));
		return false;
	}
	return true;
}

bool ReadStrictOptionalBool(
	const TSharedPtr<FJsonObject>& In,
	const TCHAR* Field,
	bool& bOutSupplied,
	bool& OutValue,
	TSharedPtr<FJsonObject>& Out)
{
	bOutSupplied = false;
	OutValue = false;
	if (!In.IsValid() || !In->HasField(Field))
	{
		return true;
	}
	const TSharedPtr<FJsonValue> Value = In->TryGetField(Field);
	if (!Value.IsValid() || Value->IsNull())
	{
		Out = NError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(TEXT("%s cannot be null. Omit the field to preserve the current value."), Field));
		return false;
	}
	if (Value->Type != EJson::Boolean || !Value->TryGetBool(OutValue))
	{
		Out = NError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(TEXT("%s must be a JSON boolean."), Field));
		return false;
	}
	bOutSupplied = true;
	return true;
}

bool ReadStrictRandomSeed(
	const TSharedPtr<FJsonObject>& In,
	const TCHAR* Field,
	bool& bOutSupplied,
	int32& OutValue,
	TSharedPtr<FJsonObject>& Out)
{
	bOutSupplied = false;
	OutValue = 0;
	if (!In.IsValid() || !In->HasField(Field))
	{
		return true;
	}
	const TSharedPtr<FJsonValue> Value = In->TryGetField(Field);
	if (!Value.IsValid() || Value->IsNull())
	{
		Out = NError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(TEXT("%s cannot be null. Omit the field to preserve the current value."), Field));
		return false;
	}
	if (Value->Type != EJson::Number)
	{
		Out = NError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(TEXT("%s must be a JSON number, not a boolean, string, null or object."), Field));
		return false;
	}
	double RawNum = 0.0;
	if (!Value->TryGetNumber(RawNum) || !FMath::IsFinite(RawNum))
	{
		Out = NError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(TEXT("%s must be a finite number."), Field));
		return false;
	}
	if (FMath::FloorToDouble(RawNum) != RawNum)
	{
		Out = NError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(TEXT("%s must be mathematically integral (whole number), not fractional."), Field));
		return false;
	}
	if (RawNum < static_cast<double>(MIN_int32) || RawNum > static_cast<double>(MAX_int32))
	{
		Out = NError(
			TEXT("OUT_OF_BOUNDS"),
			FString::Printf(TEXT("%s is out of range for a signed 32-bit integer [-2147483648, 2147483647]."), Field));
		return false;
	}
	OutValue = static_cast<int32>(RawNum);
	bOutSupplied = true;
	return true;
}

bool ReadFiniteAxis(const TSharedPtr<FJsonValue>& Value, const TCHAR* Label, double& OutNumber, TSharedPtr<FJsonObject>& Out)
{
	if (!Value.IsValid() || Value->Type == EJson::Boolean || Value->Type != EJson::Number || !Value->TryGetNumber(OutNumber)
		|| !FMath::IsFinite(OutNumber))
	{
		Out = NError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(TEXT("%s must be a finite number. Booleans and NaN/Inf are refused."), Label));
		return false;
	}
	return true;
}

bool ReadBoundsBox(
	const TSharedPtr<FJsonObject>& In,
	const bool bRequired,
	bool& bOutPresent,
	FVector& OutMin,
	FVector& OutMax,
	TSharedPtr<FJsonObject>& Out)
{
	bOutPresent = false;
	const bool bHasMin = In.IsValid() && In->HasField(TEXT("min"));
	const bool bHasMax = In.IsValid() && In->HasField(TEXT("max"));
	if (!bHasMin && !bHasMax)
	{
		if (bRequired)
		{
			Out = NError(TEXT("INVALID_ARGUMENT"), TEXT("GPUComputeSim requires finite min and max bounds."));
			return false;
		}
		return true;
	}
	if (bHasMin != bHasMax)
	{
		Out = NError(TEXT("INVALID_ARGUMENT"), TEXT("min and max must be supplied together."));
		return false;
	}
	const TSharedPtr<FJsonObject>* MinObj = nullptr;
	const TSharedPtr<FJsonObject>* MaxObj = nullptr;
	if (!In->TryGetObjectField(TEXT("min"), MinObj) || !MinObj || !MinObj->IsValid()
		|| !In->TryGetObjectField(TEXT("max"), MaxObj) || !MaxObj || !MaxObj->IsValid())
	{
		Out = NError(TEXT("INVALID_ARGUMENT"), TEXT("min and max must be objects with x, y and z."));
		return false;
	}
	double MinV[3];
	double MaxV[3];
	const TCHAR* Axes[] = { TEXT("x"), TEXT("y"), TEXT("z") };
	for (int32 Axis = 0; Axis < 3; ++Axis)
	{
		if (!ReadFiniteAxis((*MinObj)->TryGetField(Axes[Axis]), *FString::Printf(TEXT("min.%s"), Axes[Axis]), MinV[Axis], Out)
			|| !ReadFiniteAxis((*MaxObj)->TryGetField(Axes[Axis]), *FString::Printf(TEXT("max.%s"), Axes[Axis]), MaxV[Axis], Out))
		{
			return false;
		}
		if (!(MinV[Axis] < MaxV[Axis]))
		{
			Out = NError(
				TEXT("INVALID_ARGUMENT"),
				FString::Printf(TEXT("min.%s must be < max.%s."), Axes[Axis], Axes[Axis]));
			return false;
		}
	}
	OutMin = FVector(MinV[0], MinV[1], MinV[2]);
	OutMax = FVector(MaxV[0], MaxV[1], MaxV[2]);
	bOutPresent = true;
	return true;
}

FString EnumToken(const UEnum* Enum, const int64 Value)
{
	return Enum ? Enum->GetNameStringByValue(Value) : FString();
}

void WriteVec3(TSharedRef<FJsonObject> Target, const FVector& Value)
{
	Target->SetNumberField(TEXT("x"), Value.X);
	Target->SetNumberField(TEXT("y"), Value.Y);
	Target->SetNumberField(TEXT("z"), Value.Z);
}

struct FResolvedEmitter
{
	UNiagaraEmitter* Emitter = nullptr;
	FVersionedNiagaraEmitterData* Data = nullptr;
	FGuid HandleId;
	FString HandleName;
	FGuid Version;
};

bool ResolveUniqueEmitter(
	UNiagaraSystem& System,
	const FString& RequestedName,
	FResolvedEmitter& OutEmitter,
	TSharedPtr<FJsonObject>& Out)
{
	int32 Matches = 0;
	for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
	{
		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		UNiagaraEmitter* Emitter = Instance.Emitter.Get();
		const FString HandleName = Handle.GetName().ToString();
		const FString UniqueName = Emitter ? Emitter->GetUniqueEmitterName() : FString();
		const bool bHandleMatch = HandleName.Equals(RequestedName, ESearchCase::CaseSensitive);
		const bool bUniqueMatch = !UniqueName.IsEmpty() && UniqueName.Equals(RequestedName, ESearchCase::CaseSensitive);
		if (!bHandleMatch && !bUniqueMatch)
		{
			continue;
		}
		++Matches;
		OutEmitter.Emitter = Emitter;
		OutEmitter.Data = Emitter ? Emitter->GetEmitterData(Instance.Version) : nullptr;
		OutEmitter.HandleId = Handle.GetId();
		OutEmitter.HandleName = HandleName;
		OutEmitter.Version = Instance.Version;
	}
	if (Matches == 0)
	{
		Out = NError(
			TEXT("EMITTER_NOT_FOUND"),
			FString::Printf(TEXT("No emitter identified by %s."), *RequestedName));
		return false;
	}
	if (Matches != 1 || !OutEmitter.Emitter || !OutEmitter.Data)
	{
		Out = NError(
			TEXT("AMBIGUOUS_EMITTER"),
			FString::Printf(TEXT("Emitter identity %s matched %d emitters."), *RequestedName, Matches));
		return false;
	}
	return true;
}

FResolvedEmitter RefetchEmitter(UNiagaraSystem& System, const FGuid& HandleId)
{
	FResolvedEmitter Resolved;
	for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
	{
		if (Handle.GetId() != HandleId)
		{
			continue;
		}
		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		Resolved.Emitter = Instance.Emitter.Get();
		Resolved.Data = Resolved.Emitter ? Resolved.Emitter->GetEmitterData(Instance.Version) : nullptr;
		Resolved.HandleId = Handle.GetId();
		Resolved.HandleName = Handle.GetName().ToString();
		Resolved.Version = Instance.Version;
		break;
	}
	return Resolved;
}

bool MatchesEmitterVersion(const FResolvedEmitter& Emitter, const FGuid& Version)
{
	return Emitter.Emitter && Emitter.Data && (Version == Emitter.Version
		|| (!Emitter.Emitter->IsVersioningEnabled() && (!Version.IsValid() || Version == Emitter.Data->Version.VersionGuid)));
}

bool CollectCompileWarnings(
	UNiagaraSystem& System,
	TMap<FString, int32>& Warnings,
	const TMap<FString, int32>* WarningLimits = nullptr)
{
	if (System.HasOutstandingCompilationRequests(true) || !System.IsReadyToRun())
	{
		return false;
	}
	TSet<FString> DisabledEmitters;
	for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
	{
		if (!Handle.GetIsEnabled())
		{
			DisabledEmitters.Add(Handle.GetId().ToString(EGuidFormats::DigitsWithHyphens));
		}
	}
	const auto Evidence = VFXForgeNiagaraCompileMessages::ReadSystem(System);
	for (const auto& Value : Evidence->GetArrayField(TEXT("scripts")))
	{
		const auto Row = Value->AsObject();
		const FString Status = Row->GetStringField(TEXT("compile_status"));
		const FString Usage = Row->GetStringField(TEXT("usage"));
		const bool bMerged = Usage == TEXT("ENiagaraScriptUsage::EmitterSpawnScript") || Usage == TEXT("ENiagaraScriptUsage::EmitterUpdateScript");
		FString HandleId;
		Row->TryGetStringField(TEXT("emitter_handle_id"), HandleId);
		const bool bCompiled = Status == TEXT("ENiagaraScriptCompileStatus::NCS_UpToDate")
			|| Status == TEXT("ENiagaraScriptCompileStatus::NCS_UpToDateWithWarnings")
			|| Status == TEXT("ENiagaraScriptCompileStatus::NCS_ComputeUpToDateWithWarnings");
		if (Status == TEXT("ENiagaraScriptCompileStatus::NCS_Error")
			|| Row->GetNumberField(TEXT("error_message_count")) > 0
			|| (!bMerged && !DisabledEmitters.Contains(HandleId) && !bCompiled))
		{
			return false;
		}
		const FString ScriptPath = Row->GetStringField(TEXT("script_path"));
		const int32 WarningCount = static_cast<int32>(Row->GetNumberField(TEXT("warning_message_count")));
		if (WarningLimits && WarningCount > WarningLimits->FindRef(ScriptPath))
		{
			return false;
		}
		Warnings.Add(ScriptPath, WarningCount);
	}
	return true;
}

void InvalidateEmitterScripts(UNiagaraSystem& System, const FVersionedNiagaraEmitterData* Data)
{
	auto Invalidate = [](UNiagaraScript* Script)
	{
		if (Script)
		{
			Script->InvalidateCompileResults(TEXT("set_niagara_emitter_simulation"));
		}
	};
	Invalidate(System.GetSystemSpawnScript());
	Invalidate(System.GetSystemUpdateScript());
	if (!Data)
	{
		return;
	}
	TArray<UNiagaraScript*> Scripts;
	Data->GetScripts(Scripts, /*bCompilableOnly=*/true, /*bEnabledOnly=*/false);
	for (UNiagaraScript* Script : Scripts)
	{
		Invalidate(Script);
	}
}

bool ScriptsAreStrictlyCurrent(UNiagaraSystem& System, const FVersionedNiagaraEmitterData* Data, const bool bRequireGpuScript)
{
	auto Clean = [](const UNiagaraScript* Script) -> bool
	{
		return Script && Script->GetLastCompileStatus() == ENiagaraScriptCompileStatus::NCS_UpToDate;
	};
	if (!Clean(System.GetSystemSpawnScript()) || !Clean(System.GetSystemUpdateScript()))
	{
		return false;
	}
	if (!Data)
	{
		return false;
	}
	TArray<UNiagaraScript*> Scripts;
	Data->GetScripts(Scripts, /*bCompilableOnly=*/true, /*bEnabledOnly=*/false);
	const UNiagaraScript* GpuScriptForFilter = Data->GetGPUComputeScript();
	for (const UNiagaraScript* Script : Scripts)
	{
		if (!bRequireGpuScript && Script == GpuScriptForFilter)
		{
			continue;
		}
		if (!Clean(Script))
		{
			return false;
		}
	}
	if (!bRequireGpuScript)
	{
		return System.IsReadyToRun();
	}
	const UNiagaraScript* GpuScript = Data->GetGPUComputeScript();
	return System.IsReadyToRun()
		&& GpuScript
		&& Clean(GpuScript)
		&& GpuScript->CanBeRunOnGpu()
		&& GpuScript->IsReadyToRun(ENiagaraSimTarget::GPUComputeSim)
		&& !System.HasOutstandingCompilationRequests(true);
}

void WriteSimulationReport(
	TSharedRef<FJsonObject> Report,
	UNiagaraSystem& System,
	const FResolvedEmitter& Emitter,
	const bool bWaitedForGpuShaders,
	const bool bRequireGpuScript,
	const bool bSystemBoundsWritten,
	const bool bSaved)
{
	const FVersionedNiagaraEmitterData* Data = Emitter.Data;
	const ENiagaraSimTarget SimTarget = Data ? Data->SimTarget : ENiagaraSimTarget::CPUSim;
	Report->SetStringField(TEXT("asset_path"), System.GetPathName());
	Report->SetStringField(TEXT("emitter_name"), Emitter.HandleName);
	Report->SetStringField(TEXT("emitter_handle_id"), Emitter.HandleId.ToString(EGuidFormats::DigitsWithHyphens));
	Report->SetStringField(TEXT("sim_target"), EnumToken(StaticEnum<ENiagaraSimTarget>(), static_cast<int64>(SimTarget)));
	Report->SetStringField(
		TEXT("calculate_bounds_mode"),
		Data ? EnumToken(StaticEnum<ENiagaraEmitterCalculateBoundMode>(), static_cast<int64>(Data->CalculateBoundsMode)) : FString());
	if (Data)
	{
		TSharedRef<FJsonObject> Bounds = MakeShared<FJsonObject>();
		TSharedRef<FJsonObject> Min = MakeShared<FJsonObject>();
		TSharedRef<FJsonObject> Max = MakeShared<FJsonObject>();
		WriteVec3(Min, Data->FixedBounds.Min);
		WriteVec3(Max, Data->FixedBounds.Max);
		Bounds->SetObjectField(TEXT("min"), Min);
		Bounds->SetObjectField(TEXT("max"), Max);
		Report->SetObjectField(TEXT("fixed_bounds"), Bounds);
	}
	Report->SetBoolField(TEXT("system_fixed_bounds_written"), bSystemBoundsWritten);
	Report->SetBoolField(TEXT("system_fixed_bounds_enabled"), System.bFixedBounds);
	Report->SetBoolField(TEXT("outstanding_compilation"), System.HasOutstandingCompilationRequests(true));
	Report->SetBoolField(TEXT("compile_waited_including_gpu_shaders"), bWaitedForGpuShaders);
	const UNiagaraScript* GpuScript = Data ? Data->GetGPUComputeScript() : nullptr;
	TSharedRef<FJsonObject> Gpu = MakeShared<FJsonObject>();
	Gpu->SetBoolField(TEXT("present"), GpuScript != nullptr);
	if (GpuScript)
	{
		Gpu->SetStringField(TEXT("path"), GpuScript->GetPathName());
		Gpu->SetStringField(
			TEXT("status"),
			EnumToken(StaticEnum<ENiagaraScriptCompileStatus>(), static_cast<int64>(GpuScript->GetLastCompileStatus())));
		Gpu->SetBoolField(TEXT("can_be_run_on_gpu"), GpuScript->CanBeRunOnGpu());
		Gpu->SetBoolField(TEXT("is_ready_to_run"), GpuScript->IsReadyToRun(ENiagaraSimTarget::GPUComputeSim));
	}
	else
	{
		Gpu->SetBoolField(TEXT("can_be_run_on_gpu"), false);
		Gpu->SetBoolField(TEXT("is_ready_to_run"), false);
	}
	Report->SetObjectField(TEXT("gpu_script"), Gpu);
	Report->SetBoolField(TEXT("system_ready_to_run"), System.IsReadyToRun());
	const bool bPending = System.HasOutstandingCompilationRequests(bRequireGpuScript);
	Report->SetBoolField(
		TEXT("compile_healthy"),
		!bPending && ScriptsAreStrictlyCurrent(System, Data, bRequireGpuScript));
	Report->SetBoolField(TEXT("saved"), bSaved);
	Report->SetBoolField(TEXT("gpu_dispatch"), false);
}

void WriteLocalSpaceReport(
	TSharedRef<FJsonObject> Report,
	UNiagaraSystem& System,
	const FResolvedEmitter& Emitter,
	const bool bLocalSpace,
	const bool bSaved,
	const bool bNoOp,
	const bool bWaitedForGpuShaders)
{
	const FVersionedNiagaraEmitterData* Data = Emitter.Data;
	const ENiagaraSimTarget SimTarget = Data ? Data->SimTarget : ENiagaraSimTarget::CPUSim;
	const bool bGpu = SimTarget == ENiagaraSimTarget::GPUComputeSim;

	Report->SetStringField(TEXT("asset_path"), System.GetPathName());
	Report->SetStringField(TEXT("emitter_name"), Emitter.HandleName);
	Report->SetStringField(TEXT("emitter_handle_id"), Emitter.HandleId.ToString(EGuidFormats::DigitsWithHyphens));
	Report->SetBoolField(TEXT("local_space"), bLocalSpace);
	Report->SetStringField(TEXT("sim_target"), EnumToken(StaticEnum<ENiagaraSimTarget>(), static_cast<int64>(SimTarget)));
	Report->SetStringField(
		TEXT("calculate_bounds_mode"),
		Data ? EnumToken(StaticEnum<ENiagaraEmitterCalculateBoundMode>(), static_cast<int64>(Data->CalculateBoundsMode)) : FString());
	if (Data)
	{
		TSharedRef<FJsonObject> Bounds = MakeShared<FJsonObject>();
		TSharedRef<FJsonObject> Min = MakeShared<FJsonObject>();
		TSharedRef<FJsonObject> Max = MakeShared<FJsonObject>();
		WriteVec3(Min, Data->FixedBounds.Min);
		WriteVec3(Max, Data->FixedBounds.Max);
		Bounds->SetObjectField(TEXT("min"), Min);
		Bounds->SetObjectField(TEXT("max"), Max);
		Report->SetObjectField(TEXT("fixed_bounds"), Bounds);
	}
	Report->SetBoolField(TEXT("outstanding_compilation"), System.HasOutstandingCompilationRequests(bGpu));
	Report->SetBoolField(TEXT("compile_waited_including_gpu_shaders"), bWaitedForGpuShaders);
	const bool bPending = System.HasOutstandingCompilationRequests(bGpu);
	Report->SetBoolField(
		TEXT("compile_healthy"),
		!bPending && ScriptsAreStrictlyCurrent(System, Data, bGpu));
	Report->SetBoolField(TEXT("saved"), bSaved);
	Report->SetBoolField(TEXT("no_op"), bNoOp);
}

void WriteRandomnessReport(
	TSharedRef<FJsonObject> Report,
	UNiagaraSystem& System,
	const FResolvedEmitter& Emitter,
	const bool bDeterminism,
	const int32 RandomSeed,
	const bool bSaved,
	const bool bNoOp,
	const bool bWaitedForGpuShaders)
{
	const FVersionedNiagaraEmitterData* Data = Emitter.Data;
	const ENiagaraSimTarget SimTarget = Data ? Data->SimTarget : ENiagaraSimTarget::CPUSim;
	const bool bGpu = SimTarget == ENiagaraSimTarget::GPUComputeSim;

	Report->SetStringField(TEXT("asset_path"), System.GetPathName());
	Report->SetStringField(TEXT("emitter_name"), Emitter.HandleName);
	Report->SetStringField(TEXT("emitter_handle_id"), Emitter.HandleId.ToString(EGuidFormats::DigitsWithHyphens));
	Report->SetBoolField(TEXT("determinism"), bDeterminism);
	Report->SetNumberField(TEXT("random_seed"), RandomSeed);
	Report->SetBoolField(TEXT("local_space"), Data ? Data->bLocalSpace : false);
	Report->SetStringField(TEXT("sim_target"), EnumToken(StaticEnum<ENiagaraSimTarget>(), static_cast<int64>(SimTarget)));
	Report->SetStringField(
		TEXT("calculate_bounds_mode"),
		Data ? EnumToken(StaticEnum<ENiagaraEmitterCalculateBoundMode>(), static_cast<int64>(Data->CalculateBoundsMode)) : FString());
	if (Data)
	{
		TSharedRef<FJsonObject> Bounds = MakeShared<FJsonObject>();
		TSharedRef<FJsonObject> Min = MakeShared<FJsonObject>();
		TSharedRef<FJsonObject> Max = MakeShared<FJsonObject>();
		WriteVec3(Min, Data->FixedBounds.Min);
		WriteVec3(Max, Data->FixedBounds.Max);
		Bounds->SetObjectField(TEXT("min"), Min);
		Bounds->SetObjectField(TEXT("max"), Max);
		Report->SetObjectField(TEXT("fixed_bounds"), Bounds);
	}
	Report->SetBoolField(TEXT("outstanding_compilation"), System.HasOutstandingCompilationRequests(bGpu));
	Report->SetBoolField(TEXT("compile_waited_including_gpu_shaders"), bWaitedForGpuShaders);
	const bool bPending = System.HasOutstandingCompilationRequests(bGpu);
	Report->SetBoolField(
		TEXT("compile_healthy"),
		!bPending && ScriptsAreStrictlyCurrent(System, Data, bGpu));
	Report->SetBoolField(TEXT("saved"), bSaved);
	Report->SetBoolField(TEXT("no_op"), bNoOp);
}
} // namespace

bool FVFXForgeNiagaraToolset::ReadGpuSimCache(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out)) return false;
	return FVFXForgeNiagaraGpuSimCache::Capture(In, Out);
}

bool FVFXForgeNiagaraToolset::BeginGpuSimCache(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out)) return false;
	return FVFXForgeNiagaraGpuSimCache::Begin(In, Out);
}

bool FVFXForgeNiagaraToolset::PollGpuSimCache(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out)) return false;
	return FVFXForgeNiagaraGpuSimCache::Poll(In, Out);
}

bool FVFXForgeNiagaraToolset::SetEmitterSimulation(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out)) return false;
	if (!In.IsValid())
	{
		Out = NError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}
	FString AssetPath;
	FString EmitterName;
	FString SimTargetText;
	if (!In->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty()
		|| !In->TryGetStringField(TEXT("emitter_name"), EmitterName) || EmitterName.IsEmpty()
		|| !In->TryGetStringField(TEXT("sim_target"), SimTargetText) || SimTargetText.IsEmpty())
	{
		Out = NError(TEXT("INVALID_ARGUMENT"), TEXT("asset_path, emitter_name and sim_target are required."));
		return false;
	}
	const bool bGpu = SimTargetText.Equals(TEXT("GPUComputeSim"), ESearchCase::CaseSensitive);
	const bool bCpu = SimTargetText.Equals(TEXT("CPUSim"), ESearchCase::CaseSensitive);
	if (bGpu == bCpu)
	{
		Out = NError(TEXT("INVALID_ARGUMENT"), TEXT("sim_target must be CPUSim or GPUComputeSim."));
		return false;
	}
	bool bSaveAsset = false;
	bool bApplySystemBounds = false;
	if (!ReadStrictBool(In, TEXT("save_asset"), false, bSaveAsset, Out)
		|| !ReadStrictBool(In, TEXT("apply_system_fixed_bounds"), false, bApplySystemBounds, Out))
	{
		return false;
	}
	bool bHasBounds = false;
	FVector BoundsMin = FVector::ZeroVector;
	FVector BoundsMax = FVector::ZeroVector;
	if (!ReadBoundsBox(In, bGpu, bHasBounds, BoundsMin, BoundsMax, Out))
	{
		return false;
	}
	if (bApplySystemBounds && !bHasBounds)
	{
		Out = NError(TEXT("INVALID_ARGUMENT"), TEXT("apply_system_fixed_bounds requires min and max."));
		return false;
	}
	if (!AssetPath.StartsWith(TEXT("/Game/")))
	{
		Out = NError(TEXT("TARGET_NOT_PROJECT_ASSET"), TEXT("Only /Game/ project Niagara Systems may be edited."));
		return false;
	}
	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *AssetPath);
	if (!System)
	{
		Out = NError(TEXT("ASSET_NOT_FOUND"), FString::Printf(TEXT("Could not load UNiagaraSystem at: %s"), *AssetPath));
		return false;
	}
	UPackage* Package = System->GetOutermost();
	FString Filename;
	if (!Package)
	{
		Out = NError(TEXT("ASSET_NOT_FOUND"), TEXT("The Niagara System has no package."));
		return false;
	}
	if (FPackageName::DoesPackageExist(Package->GetName(), &Filename)
		&& !Filename.IsEmpty()
		&& IFileManager::Get().IsReadOnly(*Filename))
	{
		Out = NError(TEXT("TARGET_READ_ONLY"), TEXT("The target Niagara System package is read-only and cannot be edited."));
		return false;
	}
	if (!GEditor)
	{
		Out = NError(TEXT("TRANSACTION_UNAVAILABLE"), TEXT("Emitter simulation edits require an editor transaction."));
		return false;
	}

	// Load/merge before the emitter is identified. A parent merge can replace emitter data;
	// resolving afterwards keeps the snapshot on the object that will actually be edited.
	System->EnsureFullyLoaded();

	FResolvedEmitter Resolved;
	if (!ResolveUniqueEmitter(*System, EmitterName, Resolved, Out))
	{
		return false;
	}

	const FGuid TargetHandleId = Resolved.HandleId;
	const FString TargetHandleName = Resolved.HandleName;
	const ENiagaraSimTarget RequestedTarget = bGpu ? ENiagaraSimTarget::GPUComputeSim : ENiagaraSimTarget::CPUSim;
	const ENiagaraSimTarget PreviousTarget = Resolved.Data->SimTarget;
	const ENiagaraEmitterCalculateBoundMode PreviousMode = Resolved.Data->CalculateBoundsMode;
	const FBox PreviousBounds = Resolved.Data->FixedBounds;
	const bool bPreviousSystemFixed = System->bFixedBounds;
	const FBox PreviousSystemBounds = System->GetFixedBounds();
	const bool bPackageWasDirty = Package->IsDirty();

	auto RefetchTarget = [&]() -> FResolvedEmitter
	{
		FResolvedEmitter Current = RefetchEmitter(*System, TargetHandleId);
		Current.HandleId = TargetHandleId;
		if (Current.HandleName.IsEmpty())
		{
			Current.HandleName = TargetHandleName;
		}
		return Current;
	};

	auto RequestedSettingsMatch = [&](const FVersionedNiagaraEmitterData& Data) -> bool
	{
		if (Data.SimTarget != RequestedTarget)
		{
			return false;
		}
		if (bHasBounds
			&& (Data.CalculateBoundsMode != ENiagaraEmitterCalculateBoundMode::Fixed
				|| !Data.FixedBounds.Min.Equals(BoundsMin, 0.0)
				|| !Data.FixedBounds.Max.Equals(BoundsMax, 0.0)))
		{
			return false;
		}
		if (bApplySystemBounds)
		{
			return System->bFixedBounds
				&& System->GetFixedBounds().Min.Equals(BoundsMin, 0.0)
				&& System->GetFixedBounds().Max.Equals(BoundsMax, 0.0);
		}
		return System->bFixedBounds == bPreviousSystemFixed
			&& System->GetFixedBounds().Min.Equals(PreviousSystemBounds.Min, 0.0)
			&& System->GetFixedBounds().Max.Equals(PreviousSystemBounds.Max, 0.0);
	};

	FScopedTransaction Transaction(NSLOCTEXT("VFXForgeNiagara", "SetEmitterSimulation", "Set Niagara Emitter Simulation"));
	System->Modify();
	Resolved.Emitter->Modify();
	Resolved.Data->SimTarget = RequestedTarget;
	if (bHasBounds)
	{
		Resolved.Data->CalculateBoundsMode = ENiagaraEmitterCalculateBoundMode::Fixed;
		Resolved.Data->FixedBounds = FBox(BoundsMin, BoundsMax);
	}
	if (bApplySystemBounds)
	{
		System->bFixedBounds = true;
		System->SetFixedBounds(FBox(BoundsMin, BoundsMax));
	}

	auto RestoreSnapshot = [&]() -> bool
	{
		FResolvedEmitter Current = RefetchTarget();
		if (!Current.Emitter || !Current.Data || Current.HandleId != TargetHandleId)
		{
			return false;
		}
		Current.Emitter->Modify();
		System->Modify();
		Current.Data->SimTarget = PreviousTarget;
		Current.Data->CalculateBoundsMode = PreviousMode;
		Current.Data->FixedBounds = PreviousBounds;
		if (bApplySystemBounds)
		{
			System->bFixedBounds = bPreviousSystemFixed;
			System->SetFixedBounds(PreviousSystemBounds);
		}
		InvalidateEmitterScripts(*System, Current.Data);
		System->RequestCompile(false, nullptr, nullptr);
		System->WaitForCompilationComplete(PreviousTarget == ENiagaraSimTarget::GPUComputeSim, false);
		Current = RefetchTarget();
		if (!Current.Data || Current.HandleId != TargetHandleId)
		{
			return false;
		}
		const bool bTargetRestored = Current.Data->SimTarget == PreviousTarget
			&& Current.Data->CalculateBoundsMode == PreviousMode
			&& Current.Data->FixedBounds.Min.Equals(PreviousBounds.Min, 0.0)
			&& Current.Data->FixedBounds.Max.Equals(PreviousBounds.Max, 0.0);
		const bool bSystemRestored = !bApplySystemBounds
			|| (System->bFixedBounds == bPreviousSystemFixed
				&& System->GetFixedBounds().Min.Equals(PreviousSystemBounds.Min, 0.0)
				&& System->GetFixedBounds().Max.Equals(PreviousSystemBounds.Max, 0.0));
		if (bTargetRestored && bSystemRestored && !bPackageWasDirty)
		{
			Package->SetDirtyFlag(false);
		}
		return bTargetRestored && bSystemRestored;
	};

	auto FailAfterMutation = [&](const TCHAR* Code, const TCHAR* Message) -> bool
	{
		const bool bRestored = RestoreSnapshot();
		Out = NError(Code, Message);
		Out->SetStringField(TEXT("emitter_name"), TargetHandleName);
		Out->SetStringField(TEXT("emitter_handle_id"), TargetHandleId.ToString(EGuidFormats::DigitsWithHyphens));
		Out->SetBoolField(TEXT("rollback_attempted"), true);
		Out->SetBoolField(TEXT("rollback_matched_snapshot"), bRestored);
		Out->SetBoolField(TEXT("success"), false);
		const FResolvedEmitter After = RefetchTarget();
		if (After.Data && After.HandleId == TargetHandleId)
		{
			WriteSimulationReport(Out.ToSharedRef(), *System, After, bGpu, bGpu, false, false);
			Out->SetStringField(TEXT("emitter_name"), TargetHandleName);
			Out->SetStringField(TEXT("emitter_handle_id"), TargetHandleId.ToString(EGuidFormats::DigitsWithHyphens));
			Out->SetBoolField(TEXT("success"), false);
		}
		return false;
	};

	InvalidateEmitterScripts(*System, Resolved.Data);
	System->RequestCompile(false, nullptr, nullptr);
	System->WaitForCompilationComplete(bGpu, false);
	Resolved = RefetchTarget();
	if (!Resolved.Emitter || !Resolved.Data || Resolved.HandleId != TargetHandleId)
	{
		return FailAfterMutation(TEXT("EMITTER_NOT_FOUND"), TEXT("The target emitter could not be re-fetched after compile."));
	}

	const bool bPending = System->HasOutstandingCompilationRequests(bGpu);
	bool bScriptError = false;
	{
		auto NoteError = [&bScriptError](const UNiagaraScript* Script)
		{
			bScriptError |= Script && Script->GetLastCompileStatus() == ENiagaraScriptCompileStatus::NCS_Error;
		};
		NoteError(System->GetSystemSpawnScript());
		NoteError(System->GetSystemUpdateScript());
		TArray<UNiagaraScript*> Scripts;
		Resolved.Data->GetScripts(Scripts, true, false);
		for (const UNiagaraScript* Script : Scripts)
		{
			if (!bGpu && Script == Resolved.Data->GetGPUComputeScript())
			{
				continue;
			}
			NoteError(Script);
		}
		if (bGpu)
		{
			NoteError(Resolved.Data->GetGPUComputeScript());
		}
	}

	if (bPending || bScriptError)
	{
		return FailAfterMutation(
			bPending ? TEXT("COMPILE_PENDING") : TEXT("COMPILE_ERRORS"),
			TEXT("Compilation did not finish cleanly. Snapshot restore was attempted; this is not an undo-stack proof."));
	}
	if (!RequestedSettingsMatch(*Resolved.Data))
	{
		return FailAfterMutation(
			TEXT("SETTINGS_NOT_APPLIED"),
			TEXT("Post-compile readback did not equal the requested simulation settings. Snapshot restore was attempted; this is not an undo-stack proof."));
	}

	const bool bHealthy = ScriptsAreStrictlyCurrent(*System, Resolved.Data, bGpu);
	bool bSaved = false;
	if (bSaveAsset)
	{
		if (!bHealthy)
		{
			TSharedRef<FJsonObject> Report = MakeShared<FJsonObject>();
			Report->SetBoolField(TEXT("success"), true);
			Report->SetBoolField(TEXT("rollback_attempted"), false);
			Report->SetStringField(TEXT("save_refused"), TEXT("save_asset requires strict NCS_UpToDate compile_healthy. The emitter settings were left in place."));
			WriteSimulationReport(Report, *System, Resolved, bGpu, bGpu, bApplySystemBounds, false);
			Report->SetStringField(TEXT("emitter_name"), TargetHandleName);
			Report->SetStringField(TEXT("emitter_handle_id"), TargetHandleId.ToString(EGuidFormats::DigitsWithHyphens));
			Out = Report;
			return true;
		}
		bSaved = UEditorLoadingAndSavingUtils::SavePackages({ Package }, false);
		if (!bSaved)
		{
			return FailAfterMutation(TEXT("SAVE_FAILED"), TEXT("Save failed. Snapshot restore was attempted; this is not an undo-stack proof."));
		}
	}

	TSharedRef<FJsonObject> Report = MakeShared<FJsonObject>();
	Report->SetBoolField(TEXT("success"), true);
	Report->SetBoolField(TEXT("rollback_attempted"), false);
	WriteSimulationReport(Report, *System, Resolved, bGpu, bGpu, bApplySystemBounds, bSaved);
	Report->SetStringField(TEXT("emitter_name"), TargetHandleName);
	Report->SetStringField(TEXT("emitter_handle_id"), TargetHandleId.ToString(EGuidFormats::DigitsWithHyphens));
	Out = Report;
	return true;
}

bool FVFXForgeNiagaraToolset::SetEmitterLocalSpace(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out)) return false;
	if (!In.IsValid())
	{
		Out = NError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}
	FString AssetPath;
	FString EmitterName;
	if (!In->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty()
		|| !In->TryGetStringField(TEXT("emitter_name"), EmitterName) || EmitterName.IsEmpty())
	{
		Out = NError(TEXT("INVALID_ARGUMENT"), TEXT("asset_path and emitter_name are required strings."));
		return false;
	}
	if (!In->HasField(TEXT("local_space")))
	{
		Out = NError(TEXT("INVALID_ARGUMENT"), TEXT("local_space is required."));
		return false;
	}
	bool bRequestedLocalSpace = false;
	if (!ReadStrictBool(In, TEXT("local_space"), false, bRequestedLocalSpace, Out))
	{
		return false;
	}
	bool bSaveAsset = false;
	if (!ReadStrictBool(In, TEXT("save_asset"), false, bSaveAsset, Out))
	{
		return false;
	}
	if (!AssetPath.StartsWith(TEXT("/Game/")))
	{
		Out = NError(TEXT("TARGET_NOT_PROJECT_ASSET"), TEXT("Only /Game/ project Niagara Systems may be edited."));
		return false;
	}
	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *AssetPath);
	if (!System)
	{
		Out = NError(TEXT("ASSET_NOT_FOUND"), FString::Printf(TEXT("Could not load UNiagaraSystem at: %s"), *AssetPath));
		return false;
	}
	UPackage* Package = System->GetOutermost();
	FString Filename;
	if (!Package)
	{
		Out = NError(TEXT("ASSET_NOT_FOUND"), TEXT("The Niagara System has no package."));
		return false;
	}
	if (FPackageName::DoesPackageExist(Package->GetName(), &Filename)
		&& !Filename.IsEmpty()
		&& IFileManager::Get().IsReadOnly(*Filename))
	{
		Out = NError(TEXT("TARGET_READ_ONLY"), TEXT("The target Niagara System package is read-only and cannot be edited."));
		return false;
	}
	if (!GEditor)
	{
		Out = NError(TEXT("TRANSACTION_UNAVAILABLE"), TEXT("Emitter local space edits require an editor transaction."));
		return false;
	}

	// Load before resolving emitter.
	System->EnsureFullyLoaded();

	// Check if any matching emitter handle is a stateless emitter before resolving
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		const FString HandleName = Handle.GetName().ToString();
		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		UNiagaraEmitter* Emitter = Instance.Emitter.Get();
		const FString UniqueName = Emitter ? Emitter->GetUniqueEmitterName() : FString();
		const bool bHandleMatch = HandleName.Equals(EmitterName, ESearchCase::CaseSensitive);
		const bool bUniqueMatch = !UniqueName.IsEmpty() && UniqueName.Equals(EmitterName, ESearchCase::CaseSensitive);
		if (bHandleMatch || bUniqueMatch)
		{
			if (Handle.GetEmitterMode() != ENiagaraEmitterMode::Standard)
			{
				Out = NError(
					TEXT("STATELESS_EMITTER_UNSUPPORTED"),
					FString::Printf(TEXT("Emitter %s is currently in %s mode, which is not supported by set_niagara_emitter_local_space."),
						*EmitterName,
						*EnumToken(StaticEnum<ENiagaraEmitterMode>(), static_cast<int64>(Handle.GetEmitterMode()))));
				return false;
			}
		}
	}

	FResolvedEmitter Resolved;
	if (!ResolveUniqueEmitter(*System, EmitterName, Resolved, Out))
	{
		return false;
	}

	// Guard exact System-owned emitter to prevent mutating parent emitter assets
	if (Resolved.Emitter->GetOuter() != System)
	{
		Out = NError(
			TEXT("PARENT_ASSET_PROTECTED"),
			TEXT("The resolved emitter instance is not directly owned by the target Niagara System."));
		return false;
	}

	const FGuid TargetHandleId = Resolved.HandleId;
	const FString TargetHandleName = Resolved.HandleName;
	FGuid TargetVersionGuid;
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		if (Handle.GetId() == TargetHandleId)
		{
			TargetVersionGuid = Handle.GetInstance().Version;
			break;
		}
	}
	if (!TargetVersionGuid.IsValid())
	{
		Out = NError(TEXT("EMITTER_NOT_FOUND"), TEXT("Could not resolve valid version GUID for target emitter."));
		return false;
	}

	const bool bCurrentLocalSpace = Resolved.Data->bLocalSpace;
	const bool bIsNoOp = (bCurrentLocalSpace == bRequestedLocalSpace);

	// No-op handling: refusal on save_asset=true, clean no-op on save_asset=false
	if (bIsNoOp)
	{
		if (bSaveAsset)
		{
			Out = NError(
				TEXT("NO_OP_SAVE_REFUSED"),
				TEXT("save_asset is refused on a no-op operation to prevent saving unrelated editor drafts."));
			return false;
		}

		TSharedRef<FJsonObject> Report = MakeShared<FJsonObject>();
		Report->SetBoolField(TEXT("success"), true);
		Report->SetBoolField(TEXT("rollback_attempted"), false);
		WriteLocalSpaceReport(Report, *System, Resolved, bCurrentLocalSpace, /*bSaved=*/false, /*bNoOp=*/true, /*bWaitedForGpuShaders=*/false);
		Report->SetStringField(TEXT("emitter_name"), TargetHandleName);
		Report->SetStringField(TEXT("emitter_handle_id"), TargetHandleId.ToString(EGuidFormats::DigitsWithHyphens));
		Out = Report;
		return true;
	}

	// Snapshot preserved settings and dirty flag BEFORE any Modify()
	const bool bPackageWasDirtyBefore = Package->IsDirty();
	const bool PreviousLocalSpace = bCurrentLocalSpace;
	const ENiagaraSimTarget PreviousSimTarget = Resolved.Data->SimTarget;
	const ENiagaraEmitterCalculateBoundMode PreviousBoundsMode = Resolved.Data->CalculateBoundsMode;
	const FBox PreviousEmitterBounds = Resolved.Data->FixedBounds;
	const bool bPreviousSystemFixed = System->bFixedBounds;
	const FBox PreviousSystemBounds = System->GetFixedBounds();
	const bool bGpu = (PreviousSimTarget == ENiagaraSimTarget::GPUComputeSim);
	bool bCompilationWaitPerformed = false;

	// Localspace-specific refetch: verifies actual handle GUID, captured version GUID, and direct System ownership without synthesizing identity
	auto RefetchLocalSpaceTarget = [&]() -> FResolvedEmitter
	{
		FResolvedEmitter Current;
		for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
		{
			if (Handle.GetId() == TargetHandleId)
			{
				const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
				UNiagaraEmitter* Emitter = Instance.Emitter.Get();
				if (Emitter && Instance.Version == TargetVersionGuid && Emitter->GetOuter() == System)
				{
					Current.Emitter = Emitter;
					Current.Data = Emitter->GetEmitterData(Instance.Version);
					Current.HandleId = Handle.GetId();
					Current.HandleName = Handle.GetName().ToString();
				}
				break;
			}
		}
		return Current;
	};

	auto PreservedSettingsMatch = [&](const FResolvedEmitter& Candidate) -> bool
	{
		if (!Candidate.Data || Candidate.HandleId != TargetHandleId || !Candidate.Emitter || Candidate.Emitter->GetOuter() != System)
		{
			return false;
		}
		const bool bTargetMatch = (Candidate.Data->SimTarget == PreviousSimTarget)
			&& (Candidate.Data->CalculateBoundsMode == PreviousBoundsMode)
			&& Candidate.Data->FixedBounds.Min.Equals(PreviousEmitterBounds.Min, 0.0)
			&& Candidate.Data->FixedBounds.Max.Equals(PreviousEmitterBounds.Max, 0.0);
		const bool bSystemMatch = (System->bFixedBounds == bPreviousSystemFixed)
			&& System->GetFixedBounds().Min.Equals(PreviousSystemBounds.Min, 0.0)
			&& System->GetFixedBounds().Max.Equals(PreviousSystemBounds.Max, 0.0);
		return bTargetMatch && bSystemMatch;
	};

	FScopedTransaction Transaction(NSLOCTEXT("VFXForgeNiagara", "SetEmitterLocalSpace", "Set Niagara Emitter Local Space"));
	System->Modify();
	Resolved.Emitter->Modify();
	Resolved.Data->bLocalSpace = bRequestedLocalSpace;
	if (Resolved.Data->GraphSource != nullptr)
	{
		Resolved.Data->GraphSource->MarkNotSynchronized(TEXT("Emitter LocalSpace changed."));
	}

	struct FRollbackDiagnostics
	{
		bool bAttempted = false;
		bool bValueRestored = false;
		bool bCompileClean = false;
		bool bMatchedSnapshot = false;
	};

	auto RestoreSnapshot = [&](FRollbackDiagnostics& Diag) -> bool
	{
		Diag.bAttempted = true;
		FResolvedEmitter Current = RefetchLocalSpaceTarget();
		if (!Current.Emitter || !Current.Data || Current.HandleId != TargetHandleId)
		{
			return false;
		}
		Current.Emitter->Modify();
		System->Modify();
		Current.Data->bLocalSpace = PreviousLocalSpace;
		Current.Data->SimTarget = PreviousSimTarget;
		Current.Data->CalculateBoundsMode = PreviousBoundsMode;
		Current.Data->FixedBounds = PreviousEmitterBounds;
		System->bFixedBounds = bPreviousSystemFixed;
		System->SetFixedBounds(PreviousSystemBounds);
		if (Current.Data->GraphSource != nullptr)
		{
			Current.Data->GraphSource->MarkNotSynchronized(TEXT("Emitter LocalSpace restored."));
		}
		InvalidateEmitterScripts(*System, Current.Data);
		System->RequestCompile(false, nullptr, nullptr);
		System->WaitForCompilationComplete(bGpu, false);
		bCompilationWaitPerformed = bGpu;
		Current = RefetchLocalSpaceTarget();
		if (!Current.Emitter || !Current.Data || Current.HandleId != TargetHandleId)
		{
			return false;
		}
		Diag.bValueRestored = (Current.Data->bLocalSpace == PreviousLocalSpace);
		const bool bRestoredPending = System->HasOutstandingCompilationRequests(bGpu);
		Diag.bCompileClean = !bRestoredPending && ScriptsAreStrictlyCurrent(*System, Current.Data, bGpu);
		const bool bSettingsRestored = PreservedSettingsMatch(Current);
		Diag.bMatchedSnapshot = Diag.bValueRestored && Diag.bCompileClean && bSettingsRestored;

		if (Diag.bMatchedSnapshot && !bPackageWasDirtyBefore)
		{
			Package->SetDirtyFlag(false);
		}
		return Diag.bMatchedSnapshot;
	};

	auto FailAfterMutation = [&](const TCHAR* Code, const TCHAR* Message) -> bool
	{
		FRollbackDiagnostics Diag;
		RestoreSnapshot(Diag);
		Transaction.Cancel();
		Out = NError(Code, Message);
		Out->SetStringField(TEXT("emitter_name"), TargetHandleName);
		Out->SetStringField(TEXT("emitter_handle_id"), TargetHandleId.ToString(EGuidFormats::DigitsWithHyphens));
		Out->SetBoolField(TEXT("rollback_attempted"), Diag.bAttempted);
		Out->SetBoolField(TEXT("rollback_value_restored"), Diag.bValueRestored);
		Out->SetBoolField(TEXT("rollback_compile_clean"), Diag.bCompileClean);
		Out->SetBoolField(TEXT("rollback_matched_snapshot"), Diag.bMatchedSnapshot);
		Out->SetBoolField(TEXT("success"), false);
		const FResolvedEmitter After = RefetchLocalSpaceTarget();
		if (After.Data && After.HandleId == TargetHandleId)
		{
			WriteLocalSpaceReport(Out.ToSharedRef(), *System, After, After.Data->bLocalSpace, false, false, bCompilationWaitPerformed);
			Out->SetStringField(TEXT("emitter_name"), TargetHandleName);
			Out->SetStringField(TEXT("emitter_handle_id"), TargetHandleId.ToString(EGuidFormats::DigitsWithHyphens));
			Out->SetBoolField(TEXT("rollback_attempted"), Diag.bAttempted);
			Out->SetBoolField(TEXT("rollback_value_restored"), Diag.bValueRestored);
			Out->SetBoolField(TEXT("rollback_compile_clean"), Diag.bCompileClean);
			Out->SetBoolField(TEXT("rollback_matched_snapshot"), Diag.bMatchedSnapshot);
			Out->SetBoolField(TEXT("success"), false);
		}
		return false;
	};

	InvalidateEmitterScripts(*System, Resolved.Data);
	System->RequestCompile(false, nullptr, nullptr);
	System->WaitForCompilationComplete(bGpu, false);
	bCompilationWaitPerformed = bGpu;
	Resolved = RefetchLocalSpaceTarget();
	if (!Resolved.Emitter || !Resolved.Data || Resolved.HandleId != TargetHandleId)
	{
		return FailAfterMutation(TEXT("EMITTER_NOT_FOUND"), TEXT("The target emitter could not be re-fetched after compile with matching version and ownership."));
	}

	const bool bPending = System->HasOutstandingCompilationRequests(bGpu);
	const bool bHealthy = !bPending && ScriptsAreStrictlyCurrent(*System, Resolved.Data, bGpu);
	if (!bHealthy)
	{
		return FailAfterMutation(
			bPending ? TEXT("COMPILE_PENDING") : TEXT("COMPILE_ERRORS"),
			TEXT("Compilation did not produce strict NCS_UpToDate healthy scripts for the system and target emitter."));
	}

	if (Resolved.Data->bLocalSpace != bRequestedLocalSpace || !PreservedSettingsMatch(Resolved))
	{
		return FailAfterMutation(
			TEXT("SETTINGS_NOT_APPLIED"),
			TEXT("Post-compile readback did not equal requested local_space or altered preserved simulation/bounds settings."));
	}

	bool bSaved = false;
	if (bSaveAsset)
	{
		bSaved = UEditorLoadingAndSavingUtils::SavePackages({ Package }, false);
		if (!bSaved)
		{
			return FailAfterMutation(TEXT("SAVE_FAILED"), TEXT("Package save failed after compile."));
		}
	}

	TSharedRef<FJsonObject> Report = MakeShared<FJsonObject>();
	Report->SetBoolField(TEXT("success"), true);
	Report->SetBoolField(TEXT("rollback_attempted"), false);
	WriteLocalSpaceReport(Report, *System, Resolved, bRequestedLocalSpace, bSaved, false, bCompilationWaitPerformed);
	Report->SetStringField(TEXT("emitter_name"), TargetHandleName);
	Report->SetStringField(TEXT("emitter_handle_id"), TargetHandleId.ToString(EGuidFormats::DigitsWithHyphens));
	Out = Report;
	return true;
}

bool FVFXForgeNiagaraToolset::SetEmitterPersistentIds(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
    if (!IsInGameThread() || !GEditor) { Out = NError(TEXT("GAME_THREAD_REQUIRED"), TEXT("An editor game thread is required.")); return false; }
    FString Path, Name, ExpectedRevision, ExpectedVersion;
    bool Requested = false, Save = false;
    if (!In.IsValid() || !In->TryGetStringField(TEXT("asset_path"), Path) || !Path.StartsWith(TEXT("/Game/"))
        || !In->TryGetStringField(TEXT("emitter_name"), Name) || Name.IsEmpty()
        || !In->TryGetStringField(TEXT("expected_revision"), ExpectedRevision)
        || !In->TryGetStringField(TEXT("expected_version_guid"), ExpectedVersion)
        || !In->HasTypedField<EJson::Boolean>(TEXT("requires_persistent_ids"))
        || !ReadStrictBool(In, TEXT("requires_persistent_ids"), false, Requested, Out)
        || !ReadStrictBool(In, TEXT("save_asset"), false, Save, Out))
    { Out = NError(TEXT("INVALID_ARGUMENT"), TEXT("A project system, exact emitter, revision/version and strict requires_persistent_ids boolean are required.")); return false; }
    // Persistence remains a separate approved save. Never claim a failed disk save is atomic.
    if (Save) { Out = NError(TEXT("SAVE_NOT_SUPPORTED"), TEXT("This bounded setter edits in memory only. Save separately after acceptance.")); return false; }
    auto* System = LoadObject<UNiagaraSystem>(nullptr, *Path);
    if (!System) { Out = NError(TEXT("ASSET_NOT_FOUND"), TEXT("Niagara System not found.")); return false; }
    if (!VFXForgeNiagaraModuleTarget::CheckSystemEditorClosed(*System, Out)) return false;
    FString Filename;
    if (FPackageName::DoesPackageExist(System->GetOutermost()->GetName(), &Filename)
        && !Filename.IsEmpty() && IFileManager::Get().IsReadOnly(*Filename))
    { Out = NError(TEXT("TARGET_READ_ONLY"), TEXT("The system package is read-only.")); return false; }
    System->EnsureFullyLoaded();
    FString Revision;
    if (!VFXForgeNiagaraStackAudit::CaptureSourceRevision(*System, Revision) || Revision != ExpectedRevision)
    { Out = NError(TEXT("CHECKPOINT_STALE"), TEXT("Use a fresh validator source_checkpoint (not source_revision) before changing persistent IDs.")); return false; }
    FResolvedEmitter Target;
    if (!ResolveUniqueEmitter(*System, Name, Target, Out)) return false;
    FGuid Version;
    if (!FGuid::Parse(ExpectedVersion, Version) || !MatchesEmitterVersion(Target, Version) || Target.Emitter->GetOuter() != System)
    {
        Out = NError(TEXT("UNSUPPORTED_EMITTER_VERSION"), TEXT("The exact selected version must belong to the system-owned emitter."));
        return false;
    }
    Version = Target.Version;
    TMap<FString, int32> BaselineWarnings;
    if (!CollectCompileWarnings(*System, BaselineWarnings))
    {
        Out = NError(TEXT("BASELINE_COMPILE_UNHEALTHY"), TEXT("Compilation must be ready and free of compiler errors before changing persistent IDs."));
        Out->SetObjectField(TEXT("compile_diagnostics"), VFXForgeNiagaraCompileMessages::ReadSystem(*System));
        return false;
    }
    auto* Property = FindFProperty<FProperty>(FVersionedNiagaraEmitterData::StaticStruct(), GET_MEMBER_NAME_CHECKED(FVersionedNiagaraEmitterData, bRequiresPersistentIDs));
    if (!Property) { Out = NError(TEXT("NOTIFICATION_PREREQUISITE_FAILED"), TEXT("Native versioned persistent-ID property is unavailable.")); return false; }
    const bool Before = Target.Data->bRequiresPersistentIDs;
    const bool Dirty = System->GetOutermost()->IsDirty();
    if (Before == Requested)
    {
        Out = MakeShared<FJsonObject>(); Out->SetBoolField(TEXT("success"), true); Out->SetBoolField(TEXT("no_op"), true);
        Out->SetBoolField(TEXT("requires_persistent_ids"), Before); Out->SetBoolField(TEXT("saved"), false);
        Out->SetBoolField(TEXT("compile_healthy"), true); return true;
    }
    FScopedTransaction Transaction(NSLOCTEXT("VFXForgeNiagara", "PersistentIds", "Set Niagara Persistent IDs"));
    System->Modify(); Target.Emitter->Modify();
    auto Apply = [&](bool Value) -> bool
    {
        auto Current = RefetchEmitter(*System, Target.HandleId);
        if (!Current.Data || Current.Emitter != Target.Emitter || Current.Version != Version || Current.Emitter->GetOuter() != System) return false;
        Current.Data->bRequiresPersistentIDs = Value;
        FPropertyChangedEvent Event(Property, EPropertyChangeType::ValueSet);
        Current.Emitter->PostEditChangeVersionedProperty(Event, Version);
        if (Current.Data->GraphSource) Current.Data->GraphSource->MarkNotSynchronized(TEXT("Persistent IDs changed"));
        InvalidateEmitterScripts(*System, Current.Data);
#if ENGINE_MINOR_VERSION >= 8
        System->RequestCompile(false, nullptr, nullptr);
#else
        System->RequestCompile(false);
#endif
        System->WaitForCompilationComplete(true, false);
        Current = RefetchEmitter(*System, Target.HandleId);
        TMap<FString, int32> CurrentWarnings;
        return Current.Data && Current.Emitter == Target.Emitter && Current.Version == Version
            && Current.Data->bRequiresPersistentIDs == Value && CollectCompileWarnings(*System, CurrentWarnings, &BaselineWarnings);
    };
    if (!Apply(Requested))
    {
        const auto Failed = VFXForgeNiagaraCompileMessages::ReadSystem(*System);
        Failed->SetStringField(TEXT("capture_phase"), TEXT("failed_candidate_before_rollback"));
        const bool Restored = Apply(Before);
        Transaction.Cancel();
        if (Restored) System->GetOutermost()->SetDirtyFlag(Dirty);
        Out = NError(Restored ? TEXT("COMPILE_REGRESSION") : TEXT("ROLLBACK_FAILED"), TEXT("Persistent-ID change failed compile or warning validation; inspect rollback receipt."));
        Out->SetObjectField(TEXT("compile_diagnostics"), Failed);
        Out->SetBoolField(TEXT("rollback_attempted"), true); Out->SetBoolField(TEXT("rollback_compile_clean"), Restored);
        auto Current = RefetchEmitter(*System, Target.HandleId);
        Out->SetBoolField(TEXT("rollback_value_restored"), Current.Data && Current.Data->bRequiresPersistentIDs == Before);
        Out->SetBoolField(TEXT("saved"), false); return false;
    }
    Out = MakeShared<FJsonObject>(); Out->SetBoolField(TEXT("success"), true);
    Out->SetBoolField(TEXT("requires_persistent_ids"), Requested); Out->SetBoolField(TEXT("compile_healthy"), true);
    Out->SetBoolField(TEXT("saved"), false); Out->SetBoolField(TEXT("no_op"), false);
    Out->SetStringField(TEXT("emitter_handle_id"), Target.HandleId.ToString(EGuidFormats::DigitsWithHyphens));
    Out->SetStringField(TEXT("emitter_version_guid"), Version.ToString(EGuidFormats::DigitsWithHyphens));
    Out->SetStringField(TEXT("cost_notice"), TEXT("Persistent IDs add per-particle memory and simulation work."));
    return true;
}

bool FVFXForgeNiagaraToolset::RemoveEmitterParent(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out)) return false;
	if (!GEditor)
	{
		Out = NError(TEXT("EDITOR_REQUIRED"), TEXT("Removing an emitter parent requires an editor transaction."));
		return false;
	}
	FString Path, Name, HandleText, VersionText;
	FGuid HandleId, Version;
	bool bSaveAsset = false;
	if (!In.IsValid() || !In->TryGetStringField(TEXT("asset_path"), Path) || !Path.StartsWith(TEXT("/Game/"))
		|| !In->TryGetStringField(TEXT("emitter_name"), Name) || Name.IsEmpty()
		|| !In->TryGetStringField(TEXT("emitter_handle_id"), HandleText) || !FGuid::Parse(HandleText, HandleId) || !HandleId.IsValid()
		|| !In->TryGetStringField(TEXT("emitter_version"), VersionText) || !FGuid::Parse(VersionText, Version)
		|| !In->HasTypedField<EJson::Boolean>(TEXT("save_asset")) || !ReadStrictBool(In, TEXT("save_asset"), false, bSaveAsset, Out))
	{
		Out = NError(TEXT("INVALID_ARGUMENT"), TEXT("A project system path, exact emitter name, handle and version GUIDs, and strict save_asset boolean are required."));
		return false;
	}

	auto* System = LoadObject<UNiagaraSystem>(nullptr, *Path);
	if (!System)
	{
		Out = NError(TEXT("ASSET_NOT_FOUND"), TEXT("Niagara System not found."));
		return false;
	}
	if (!VFXForgeNiagaraModuleTarget::CheckSystemEditorClosed(*System, Out)) return false;
	UPackage* Package = System->GetOutermost();
	FString Filename;
	if (FPackageName::DoesPackageExist(Package->GetName(), &Filename) && !Filename.IsEmpty() && IFileManager::Get().IsReadOnly(*Filename))
	{
		Out = NError(TEXT("TARGET_READ_ONLY"), TEXT("The system package is read-only."));
		return false;
	}
	System->EnsureFullyLoaded();
	const FResolvedEmitter Target = RefetchEmitter(*System, HandleId);
	if (!MatchesEmitterVersion(Target, Version) || Target.HandleName != Name || Target.Emitter->GetOuter() != System)
	{
		Out = NError(TEXT("EMITTER_IDENTITY_MISMATCH"), TEXT("The supplied name, handle, and version must identify a system-owned emitter."));
		return false;
	}
	const FVersionedNiagaraEmitter BeforeParent = Target.Data->GetParent();
	const FVersionedNiagaraEmitter BeforeLastMerge = Target.Data->GetParentAtLastMerge();
	if (!BeforeParent.Emitter && !BeforeLastMerge.Emitter)
	{
		Out = NError(TEXT("EMITTER_HAS_NO_PARENT"), TEXT("The selected emitter has no parent to remove."));
		return false;
	}
	if (!Target.Data->GraphSource || !Target.Data->GraphSource->IsIn(System) || GEditor->IsTransactionActive())
	{
		Out = NError(TEXT("PARENT_REMOVAL_PREREQUISITE_FAILED"), TEXT("Detaching requires an owned emitter graph and an idle editor transaction buffer."));
		return false;
	}

	const bool bDirtyBefore = Package->IsDirty();
	FScopedTransaction Transaction(NSLOCTEXT("VFXForgeNiagara", "RemoveEmitterParent", "Remove Niagara Emitter Parent"));
	if (!Transaction.IsOutstanding())
	{
		Out = NError(TEXT("TRANSACTION_UNAVAILABLE"), TEXT("Could not start the emitter detach transaction."));
		return false;
	}
	System->Modify();
	Target.Emitter->Modify();

	auto Compile = [&](const FResolvedEmitter& Emitter)
	{
		Emitter.Data->GraphSource->MarkNotSynchronized(TEXT("Emitter parent changed"));
		InvalidateEmitterScripts(*System, Emitter.Data);
#if ENGINE_MINOR_VERSION >= 8
		System->RequestCompile(false, nullptr, nullptr);
#else
		System->RequestCompile(false);
#endif
		System->WaitForCompilationComplete(true, false);
	};
	auto ReadTarget = [&]()
	{
		FResolvedEmitter Current = RefetchEmitter(*System, HandleId);
		if (!Current.Data || Current.Emitter != Target.Emitter || Current.Version != Target.Version
			|| Current.Emitter->GetOuter() != System || !Current.Data->GraphSource)
		{
			return FResolvedEmitter{};
		}
		return Current;
	};
	auto Rollback = [&](const TCHAR* FailureCode, const TCHAR* Message)
	{
		const auto Failed = VFXForgeNiagaraCompileMessages::ReadSystem(*System);
		Failed->SetStringField(TEXT("capture_phase"), TEXT("failed_candidate_before_rollback"));
		FResolvedEmitter Current = ReadTarget();
		if (Current.Data)
		{
			// Restore both links exactly. Reparent/SetParent would recreate the merge snapshot.
			Current.Data->VersionedParent = BeforeParent;
			Current.Data->VersionedParentAtLastMerge = BeforeLastMerge;
			Compile(Current);
			Current = ReadTarget();
		}
		const bool bRestored = Current.Data && Current.Data->GetParent() == BeforeParent
			&& Current.Data->GetParentAtLastMerge() == BeforeLastMerge;
		TMap<FString, int32> RestoredWarnings;
		const bool bCompileHealthy = bRestored && CollectCompileWarnings(*System, RestoredWarnings);
		Transaction.Cancel();
		if (bCompileHealthy) Package->SetDirtyFlag(bDirtyBefore);
		Out = NError(bCompileHealthy ? FailureCode : TEXT("ROLLBACK_FAILED"), Message);
		Out->SetObjectField(TEXT("compile_diagnostics"), Failed);
		Out->SetBoolField(TEXT("rollback_attempted"), true);
		Out->SetBoolField(TEXT("rollback_parent_restored"), bRestored);
		Out->SetBoolField(TEXT("rollback_compile_healthy"), bCompileHealthy);
		Out->SetBoolField(TEXT("saved"), false);
		return false;
	};

	// Same native versioned-emitter operation as the Niagara editor's Remove Parent command.
	Target.Data->RemoveParent();
	Compile(Target);
	const FResolvedEmitter Current = ReadTarget();
	TMap<FString, int32> Warnings;
	if (!Current.Data || Current.Data->GetParent().Emitter || Current.Data->GetParentAtLastMerge().Emitter
		|| !CollectCompileWarnings(*System, Warnings))
	{
		return Rollback(TEXT("COMPILE_ERRORS"), TEXT("The emitter detach failed readback or compilation."));
	}
	if (bSaveAsset && !UEditorLoadingAndSavingUtils::SavePackages({ Package }, false))
	{
		return Rollback(TEXT("SAVE_FAILED"), TEXT("Could not save the detached emitter's system package."));
	}

	Out = MakeShared<FJsonObject>();
	Out->SetBoolField(TEXT("success"), true);
	Out->SetBoolField(TEXT("compile_healthy"), true);
	Out->SetBoolField(TEXT("parent_removed"), true);
	Out->SetBoolField(TEXT("saved"), bSaveAsset);
	Out->SetStringField(TEXT("asset_path"), System->GetPathName());
	Out->SetStringField(TEXT("emitter_name"), Current.HandleName);
	Out->SetStringField(TEXT("emitter_handle_id"), HandleId.ToString(EGuidFormats::DigitsWithHyphens));
	Out->SetStringField(TEXT("emitter_version_guid"), Current.Version.ToString(EGuidFormats::DigitsWithHyphens));
	Out->SetStringField(TEXT("previous_parent_path"), BeforeParent.Emitter ? BeforeParent.Emitter->GetPathName() : FString());
	return true;
}

bool FVFXForgeNiagaraToolset::SetEmitterRandomness(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out)) return false;
	if (!In.IsValid())
	{
		Out = NError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}
	FString AssetPath;
	FString EmitterName;
	if (!In->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty()
		|| !In->TryGetStringField(TEXT("emitter_name"), EmitterName) || EmitterName.IsEmpty())
	{
		Out = NError(TEXT("INVALID_ARGUMENT"), TEXT("asset_path and emitter_name are required strings."));
		return false;
	}

	bool bSuppliedDeterminism = false;
	bool bRequestedDeterminism = false;
	if (!ReadStrictOptionalBool(In, TEXT("determinism"), bSuppliedDeterminism, bRequestedDeterminism, Out))
	{
		return false;
	}

	bool bSuppliedSeed = false;
	int32 RequestedSeed = 0;
	if (!ReadStrictRandomSeed(In, TEXT("random_seed"), bSuppliedSeed, RequestedSeed, Out))
	{
		return false;
	}

	if (!bSuppliedDeterminism && !bSuppliedSeed)
	{
		Out = NError(TEXT("AT_LEAST_ONE_FIELD_REQUIRED"), TEXT("At least one of determinism or random_seed must be supplied."));
		return false;
	}

	bool bSaveAsset = false;
	if (!ReadStrictBool(In, TEXT("save_asset"), false, bSaveAsset, Out))
	{
		return false;
	}
	if (!AssetPath.StartsWith(TEXT("/Game/")))
	{
		Out = NError(TEXT("TARGET_NOT_PROJECT_ASSET"), TEXT("Only /Game/ project Niagara Systems may be edited."));
		return false;
	}
	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *AssetPath);
	if (!System)
	{
		Out = NError(TEXT("ASSET_NOT_FOUND"), FString::Printf(TEXT("Could not load UNiagaraSystem at: %s"), *AssetPath));
		return false;
	}
	UPackage* Package = System->GetOutermost();
	FString Filename;
	if (!Package)
	{
		Out = NError(TEXT("ASSET_NOT_FOUND"), TEXT("The Niagara System has no package."));
		return false;
	}
	if (FPackageName::DoesPackageExist(Package->GetName(), &Filename)
		&& !Filename.IsEmpty()
		&& IFileManager::Get().IsReadOnly(*Filename))
	{
		Out = NError(TEXT("TARGET_READ_ONLY"), TEXT("The target Niagara System package is read-only and cannot be edited."));
		return false;
	}
	if (!GEditor)
	{
		Out = NError(TEXT("TRANSACTION_UNAVAILABLE"), TEXT("Emitter randomness edits require an editor transaction."));
		return false;
	}

	// Load before resolving emitter.
	System->EnsureFullyLoaded();

	// Check if any matching emitter handle is a stateless emitter before resolving
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		const FString HandleName = Handle.GetName().ToString();
		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		UNiagaraEmitter* Emitter = Instance.Emitter.Get();
		const FString UniqueName = Emitter ? Emitter->GetUniqueEmitterName() : FString();
		const bool bHandleMatch = HandleName.Equals(EmitterName, ESearchCase::CaseSensitive);
		const bool bUniqueMatch = !UniqueName.IsEmpty() && UniqueName.Equals(EmitterName, ESearchCase::CaseSensitive);
		if (bHandleMatch || bUniqueMatch)
		{
			if (Handle.GetEmitterMode() != ENiagaraEmitterMode::Standard)
			{
				Out = NError(
					TEXT("STATELESS_EMITTER_UNSUPPORTED"),
					FString::Printf(TEXT("Emitter %s is currently in %s mode, which is not supported by set_niagara_emitter_randomness."),
						*EmitterName,
						*EnumToken(StaticEnum<ENiagaraEmitterMode>(), static_cast<int64>(Handle.GetEmitterMode()))));
				return false;
			}
		}
	}

	FResolvedEmitter Resolved;
	if (!ResolveUniqueEmitter(*System, EmitterName, Resolved, Out))
	{
		return false;
	}

	// Guard exact System-owned emitter to prevent mutating parent emitter assets
	if (Resolved.Emitter->GetOuter() != System)
	{
		Out = NError(
			TEXT("PARENT_ASSET_PROTECTED"),
			TEXT("The resolved emitter instance is not directly owned by the target Niagara System."));
		return false;
	}

	const FGuid TargetHandleId = Resolved.HandleId;
	const FString TargetHandleName = Resolved.HandleName;
	FGuid TargetVersionGuid;
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		if (Handle.GetId() == TargetHandleId)
		{
			TargetVersionGuid = Handle.GetInstance().Version;
			break;
		}
	}
	if (!TargetVersionGuid.IsValid())
	{
		Out = NError(TEXT("EMITTER_NOT_FOUND"), TEXT("Could not resolve valid version GUID for target emitter."));
		return false;
	}

	const bool bCurrentDeterminism = Resolved.Data->bDeterminism;
	const int32 CurrentRandomSeed = Resolved.Data->RandomSeed;

	const bool bTargetDeterminism = bSuppliedDeterminism ? bRequestedDeterminism : bCurrentDeterminism;
	const int32 TargetRandomSeed = bSuppliedSeed ? RequestedSeed : CurrentRandomSeed;

	const bool bDeterminismChanged = (bCurrentDeterminism != bTargetDeterminism);
	const bool bSeedChanged = (CurrentRandomSeed != TargetRandomSeed);
	const bool bIsNoOp = (!bDeterminismChanged && !bSeedChanged);

	// No-op handling: refusal on save_asset=true, clean no-op on save_asset=false
	if (bIsNoOp)
	{
		if (bSaveAsset)
		{
			Out = NError(
				TEXT("NO_OP_SAVE_REFUSED"),
				TEXT("save_asset is refused on a no-op operation to prevent saving unrelated editor drafts."));
			return false;
		}

		TSharedRef<FJsonObject> Report = MakeShared<FJsonObject>();
		Report->SetBoolField(TEXT("success"), true);
		Report->SetBoolField(TEXT("rollback_attempted"), false);
		WriteRandomnessReport(Report, *System, Resolved, bCurrentDeterminism, CurrentRandomSeed, /*bSaved=*/false, /*bNoOp=*/true, /*bWaitedForGpuShaders=*/false);
		Report->SetStringField(TEXT("emitter_name"), TargetHandleName);
		Report->SetStringField(TEXT("emitter_handle_id"), TargetHandleId.ToString(EGuidFormats::DigitsWithHyphens));
		Report->SetBoolField(TEXT("native_seed_notification"), false);
		Out = Report;
		return true;
	}

	const ENiagaraSimTarget PreviousSimTarget = Resolved.Data->SimTarget;
	const bool bGpu = (PreviousSimTarget == ENiagaraSimTarget::GPUComputeSim);

	// Health is measured before Modify. Seed-only never starts a compile to become healthy.
	const bool bBaselinePending = System->HasOutstandingCompilationRequests(bGpu);
	const bool bBaselineHealthy = !bBaselinePending && ScriptsAreStrictlyCurrent(*System, Resolved.Data, bGpu);
	const bool bSeedOnly = bSeedChanged && !bDeterminismChanged;
	FProperty* SeedNotificationProperty = nullptr;
	if (bSeedOnly)
	{
		if (!bBaselineHealthy)
		{
			Out = NError(
				bBaselinePending ? TEXT("COMPILE_PENDING") : TEXT("BASELINE_COMPILE_UNHEALTHY"),
				bBaselinePending
					? TEXT("Seed-only edits require a healthy baseline. Compilation is still pending, and this tool does not force a compile for a seed-only change.")
					: TEXT("Seed-only edits require strict NCS_UpToDate scripts before mutation. This tool does not force a compile for a seed-only change."));
			Out->SetBoolField(TEXT("native_seed_notification"), false);
			return false;
		}
		SeedNotificationProperty = FindFProperty<FProperty>(
			FVersionedNiagaraEmitterData::StaticStruct(),
			GET_MEMBER_NAME_CHECKED(FVersionedNiagaraEmitterData, RandomSeed));
		if (!SeedNotificationProperty)
		{
			Out = NError(
				TEXT("NOTIFICATION_PREREQUISITE_FAILED"),
				TEXT("FVersionedNiagaraEmitterData.RandomSeed could not be resolved. No emitter data was changed and no property callback was invoked."));
			Out->SetBoolField(TEXT("native_seed_notification"), false);
			return false;
		}
		if (Resolved.Emitter->GetAllAvailableVersions().Num() != 1
			|| Resolved.Emitter->GetEmitterData(TargetVersionGuid) != Resolved.Data)
		{
			Out = NError(
				TEXT("UNSUPPORTED_EMITTER_VERSION"),
				TEXT("Seed notification requires the selected version to be the emitter's only version and to resolve to the instance being edited. Native UpdateChangeId resets cached data on every version, and a missing version falls back to PostEditChangeProperty. No emitter data was changed."));
			Out->SetBoolField(TEXT("native_seed_notification"), false);
			return false;
		}
	}
	else if (bSaveAsset && !bBaselineHealthy)
	{
		Out = NError(
			bBaselinePending ? TEXT("COMPILE_PENDING") : TEXT("BASELINE_COMPILE_UNHEALTHY"),
			bBaselinePending
				? TEXT("Cannot save asset because Niagara compilation is still pending before mutation.")
				: TEXT("Cannot save asset because scripts are not strict NCS_UpToDate before mutation."));
		return false;
	}

	// Snapshot preserved settings and dirty flag BEFORE any Modify()
	const bool bPackageWasDirtyBefore = Package->IsDirty();
	const bool PreviousDeterminism = bCurrentDeterminism;
	const int32 PreviousRandomSeed = CurrentRandomSeed;
	const bool PreviousLocalSpace = Resolved.Data->bLocalSpace;
	const ENiagaraEmitterCalculateBoundMode PreviousBoundsMode = Resolved.Data->CalculateBoundsMode;
	const FBox PreviousEmitterBounds = Resolved.Data->FixedBounds;
	const bool bPreviousSystemFixed = System->bFixedBounds;
	const FBox PreviousSystemBounds = System->GetFixedBounds();
	bool bCompilationWaitPerformed = false;

	auto RefetchRandomnessTarget = [&]() -> FResolvedEmitter
	{
		FResolvedEmitter Current;
		for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
		{
			if (Handle.GetId() == TargetHandleId)
			{
				const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
				UNiagaraEmitter* Emitter = Instance.Emitter.Get();
				if (Emitter && Instance.Version == TargetVersionGuid && Emitter->GetOuter() == System)
				{
					Current.Emitter = Emitter;
					Current.Data = Emitter->GetEmitterData(Instance.Version);
					Current.HandleId = Handle.GetId();
					Current.HandleName = Handle.GetName().ToString();
				}
				break;
			}
		}
		return Current;
	};

	auto PreservedSettingsMatch = [&](const FResolvedEmitter& Candidate) -> bool
	{
		if (!Candidate.Data || Candidate.HandleId != TargetHandleId || !Candidate.Emitter || Candidate.Emitter->GetOuter() != System)
		{
			return false;
		}
		const bool bLocalSpaceMatch = (Candidate.Data->bLocalSpace == PreviousLocalSpace);
		const bool bTargetMatch = (Candidate.Data->SimTarget == PreviousSimTarget)
			&& (Candidate.Data->CalculateBoundsMode == PreviousBoundsMode)
			&& Candidate.Data->FixedBounds.Min.Equals(PreviousEmitterBounds.Min, 0.0)
			&& Candidate.Data->FixedBounds.Max.Equals(PreviousEmitterBounds.Max, 0.0);
		const bool bSystemMatch = (System->bFixedBounds == bPreviousSystemFixed)
			&& System->GetFixedBounds().Min.Equals(PreviousSystemBounds.Min, 0.0)
			&& System->GetFixedBounds().Max.Equals(PreviousSystemBounds.Max, 0.0);
		return bLocalSpaceMatch && bTargetMatch && bSystemMatch;
	};

	bool bNativeSeedNotification = false;
	bool bRollbackNativeSeedNotification = false;
	auto NotifySelectedSeed = [&](UNiagaraEmitter* Emitter, FVersionedNiagaraEmitterData* Data) -> bool
	{
		if (!SeedNotificationProperty || !Emitter || !Data)
		{
			return false;
		}
		if (Emitter->GetAllAvailableVersions().Num() != 1 || Emitter->GetEmitterData(TargetVersionGuid) != Data)
		{
			return false;
		}
		FPropertyChangedEvent PropertyChangedEvent(SeedNotificationProperty, EPropertyChangeType::ValueSet);
		Emitter->PostEditChangeVersionedProperty(PropertyChangedEvent, TargetVersionGuid);
		return true;
	};

	FScopedTransaction Transaction(NSLOCTEXT("VFXForgeNiagara", "SetEmitterRandomness", "Set Niagara Emitter Randomness"));
	System->Modify();
	Resolved.Emitter->Modify();
	Resolved.Data->bDeterminism = bTargetDeterminism;
	Resolved.Data->RandomSeed = TargetRandomSeed;

	if (bDeterminismChanged && Resolved.Data->GraphSource != nullptr)
	{
		Resolved.Data->GraphSource->MarkNotSynchronized(TEXT("Emitter Determinism changed."));
	}

	struct FRollbackDiagnostics
	{
		bool bAttempted = false;
		bool bValueRestored = false;
		bool bCompileClean = false;
		bool bMatchedSnapshot = false;
	};

	auto RestoreSnapshot = [&](FRollbackDiagnostics& Diag) -> bool
	{
		Diag.bAttempted = true;
		FResolvedEmitter Current = RefetchRandomnessTarget();
		if (!Current.Emitter || !Current.Data || Current.HandleId != TargetHandleId)
		{
			return false;
		}
		Current.Emitter->Modify();
		System->Modify();
		Current.Data->bDeterminism = PreviousDeterminism;
		Current.Data->RandomSeed = PreviousRandomSeed;
		Current.Data->bLocalSpace = PreviousLocalSpace;
		Current.Data->SimTarget = PreviousSimTarget;
		Current.Data->CalculateBoundsMode = PreviousBoundsMode;
		Current.Data->FixedBounds = PreviousEmitterBounds;
		System->bFixedBounds = bPreviousSystemFixed;
		System->SetFixedBounds(PreviousSystemBounds);
		if (bDeterminismChanged && Current.Data->GraphSource != nullptr)
		{
			Current.Data->GraphSource->MarkNotSynchronized(TEXT("Emitter Determinism restored."));
			InvalidateEmitterScripts(*System, Current.Data);
			System->RequestCompile(false, nullptr, nullptr);
			System->WaitForCompilationComplete(bGpu, false);
			bCompilationWaitPerformed = bGpu;
		}
		else if (bSeedOnly)
		{
			bRollbackNativeSeedNotification = NotifySelectedSeed(Current.Emitter, Current.Data);
		}
		Current = RefetchRandomnessTarget();
		if (!Current.Emitter || !Current.Data || Current.HandleId != TargetHandleId)
		{
			return false;
		}
		Diag.bValueRestored = (Current.Data->bDeterminism == PreviousDeterminism && Current.Data->RandomSeed == PreviousRandomSeed);
		const bool bRestoredPending = System->HasOutstandingCompilationRequests(bGpu);
		Diag.bCompileClean = !bRestoredPending && ScriptsAreStrictlyCurrent(*System, Current.Data, bGpu);
		const bool bSettingsRestored = PreservedSettingsMatch(Current);
		Diag.bMatchedSnapshot = Diag.bValueRestored && Diag.bCompileClean && bSettingsRestored;
		if (bSeedOnly && !bRollbackNativeSeedNotification)
		{
			Diag.bMatchedSnapshot = false;
		}

		if (Diag.bMatchedSnapshot && !bPackageWasDirtyBefore)
		{
			Package->SetDirtyFlag(false);
		}
		return Diag.bMatchedSnapshot;
	};

	auto FailAfterMutation = [&](const TCHAR* Code, const TCHAR* Message) -> bool
	{
		FRollbackDiagnostics Diag;
		RestoreSnapshot(Diag);
		Transaction.Cancel();
		Out = NError(Code, Message);
		Out->SetStringField(TEXT("emitter_name"), TargetHandleName);
		Out->SetStringField(TEXT("emitter_handle_id"), TargetHandleId.ToString(EGuidFormats::DigitsWithHyphens));
		Out->SetBoolField(TEXT("rollback_attempted"), Diag.bAttempted);
		Out->SetBoolField(TEXT("rollback_value_restored"), Diag.bValueRestored);
		Out->SetBoolField(TEXT("rollback_compile_clean"), Diag.bCompileClean);
		Out->SetBoolField(TEXT("rollback_matched_snapshot"), Diag.bMatchedSnapshot);
		Out->SetBoolField(TEXT("success"), false);
		const FResolvedEmitter After = RefetchRandomnessTarget();
		if (After.Data && After.HandleId == TargetHandleId)
		{
			WriteRandomnessReport(Out.ToSharedRef(), *System, After, After.Data->bDeterminism, After.Data->RandomSeed, false, false, bCompilationWaitPerformed);
			Out->SetStringField(TEXT("emitter_name"), TargetHandleName);
			Out->SetStringField(TEXT("emitter_handle_id"), TargetHandleId.ToString(EGuidFormats::DigitsWithHyphens));
			Out->SetBoolField(TEXT("rollback_attempted"), Diag.bAttempted);
			Out->SetBoolField(TEXT("rollback_value_restored"), Diag.bValueRestored);
			Out->SetBoolField(TEXT("rollback_compile_clean"), Diag.bCompileClean);
			Out->SetBoolField(TEXT("rollback_matched_snapshot"), Diag.bMatchedSnapshot);
			Out->SetBoolField(TEXT("success"), false);
		}
		Out->SetBoolField(TEXT("native_seed_notification"), false);
		Out->SetBoolField(TEXT("rollback_native_seed_notification"), bRollbackNativeSeedNotification);
		return false;
	};

	if (bDeterminismChanged)
	{
		InvalidateEmitterScripts(*System, Resolved.Data);
		System->RequestCompile(false, nullptr, nullptr);
		System->WaitForCompilationComplete(bGpu, false);
		bCompilationWaitPerformed = bGpu;
	}
	else if (bSeedOnly)
	{
		if (!NotifySelectedSeed(Resolved.Emitter, Resolved.Data))
		{
			return FailAfterMutation(
				TEXT("NOTIFICATION_PREREQUISITE_FAILED"),
				TEXT("RandomSeed notification prerequisites failed after the write. The previous values were restored and native notification is not claimed."));
		}
		bNativeSeedNotification = true;
	}

	Resolved = RefetchRandomnessTarget();
	if (!Resolved.Emitter || !Resolved.Data || Resolved.HandleId != TargetHandleId)
	{
		return FailAfterMutation(TEXT("EMITTER_NOT_FOUND"), TEXT("The target emitter could not be re-fetched after mutation with matching version and ownership."));
	}

	const bool bPending = System->HasOutstandingCompilationRequests(bGpu);
	const bool bHealthy = !bPending && ScriptsAreStrictlyCurrent(*System, Resolved.Data, bGpu);
	if (!bHealthy)
	{
		return FailAfterMutation(
			bPending ? TEXT("COMPILE_PENDING") : TEXT("COMPILE_ERRORS"),
			bDeterminismChanged
				? TEXT("Compilation did not produce strict NCS_UpToDate healthy scripts for the system and target emitter.")
				: TEXT("The system and target emitter are not strict NCS_UpToDate after the seed change. Seed-only edits do not start a compile."));
	}

	if (Resolved.Data->bDeterminism != bTargetDeterminism || Resolved.Data->RandomSeed != TargetRandomSeed || !PreservedSettingsMatch(Resolved))
	{
		return FailAfterMutation(
			TEXT("SETTINGS_NOT_APPLIED"),
			TEXT("Post-mutation readback did not equal requested randomness or altered preserved simulation/bounds settings."));
	}

	bool bSaved = false;
	if (bSaveAsset)
	{
		if (!bHealthy)
		{
			return FailAfterMutation(TEXT("SAVE_REFUSED_UNHEALTHY"), TEXT("Cannot save package because scripts are not strictly NCS_UpToDate healthy."));
		}
		bSaved = UEditorLoadingAndSavingUtils::SavePackages({ Package }, false);
		if (!bSaved)
		{
			return FailAfterMutation(TEXT("SAVE_FAILED"), TEXT("Package save failed after randomness mutation."));
		}
	}

	TSharedRef<FJsonObject> Report = MakeShared<FJsonObject>();
	Report->SetBoolField(TEXT("success"), true);
	Report->SetBoolField(TEXT("rollback_attempted"), false);
	WriteRandomnessReport(Report, *System, Resolved, bTargetDeterminism, TargetRandomSeed, bSaved, false, bCompilationWaitPerformed);
	Report->SetStringField(TEXT("emitter_name"), TargetHandleName);
	Report->SetStringField(TEXT("emitter_handle_id"), TargetHandleId.ToString(EGuidFormats::DigitsWithHyphens));
	Report->SetBoolField(TEXT("native_seed_notification"), bNativeSeedNotification);
	Out = Report;
	return true;
}

bool FVFXForgeNiagaraToolset::AssembleSystemFromSpec(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGT(Out)) return false;
	return FVFXForgeNiagaraSystemAssembler::AssembleSystemFromSpec(In, Out);
}



