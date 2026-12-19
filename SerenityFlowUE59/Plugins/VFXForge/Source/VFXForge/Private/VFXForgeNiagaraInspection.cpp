#include "VFXForgeNiagaraInspection.h"

#include "VFXForgeNiagaraPropertyCodec.h"
#include "VFXForgeNiagaraRendererAccess.h"
#include "VFXForgeNiagaraStackAccess.h"
#include "VFXForgeNiagaraValueCodec.h"
#include "VFXForgeReflectionSnapshot.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_Niagara.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Misc/SecureHash.h"
#include "NiagaraCommon.h"
#include "NiagaraEffectType.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterBase.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraGraph.h"
#include "NiagaraMeshRendererProperties.h"
#include "NiagaraNode.h"
#include "NiagaraNodeCustomHlsl.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraNodeInput.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraOverviewNode.h"
#include "NiagaraParameterMapHistory.h"
#include "NiagaraParameterStore.h"
#include "NiagaraRendererProperties.h"
#include "NiagaraScript.h"
#include "NiagaraScriptSource.h"
#include "NiagaraScriptVariable.h"
#include "NiagaraSimulationStageBase.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraSystem.h"
#include "NiagaraEditorModule.h"
#include "ViewModels/NiagaraSystemViewModel.h"
#include "ViewModels/NiagaraEmitterHandleViewModel.h"
#include "ViewModels/Stack/NiagaraStackViewModel.h"
#include "ViewModels/Stack/NiagaraStackFunctionInput.h"
#include "NiagaraSystemEditorData.h"
#include "NiagaraTypes.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"
#include "ViewModels/Stack/NiagaraParameterHandle.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"

namespace
{
TSharedRef<FJsonObject> MakeNiagaraInspectionError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), false);
	Result->SetStringField(TEXT("error_code"), Code);
	Result->SetStringField(TEXT("error_message"), Message);
	return Result;
}

template <typename EnumType>
FString EnumToName(const EnumType Value)
{
	const UEnum* Enum = StaticEnum<EnumType>();
	return Enum
		? Enum->GetNameStringByValue(static_cast<int64>(Value))
		: FString::FromInt(static_cast<int32>(Value));
}

FString ObjectPathOrEmpty(const UObject* Object)
{
	return Object ? Object->GetPathName() : FString();
}

void SetOptionalObjectPath(FJsonObject& Target, const FString& Field, const UObject* Object)
{
	if (Object)
	{
		Target.SetStringField(Field, Object->GetPathName());
	}
}

TSharedRef<FJsonObject> MakeVectorObject(const FVector& Vector)
{
	TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
	Object->SetNumberField(TEXT("x"), Vector.X);
	Object->SetNumberField(TEXT("y"), Vector.Y);
	Object->SetNumberField(TEXT("z"), Vector.Z);
	return Object;
}

// Stack traversal is shared with the module-input writer, so it lives in VFXForgeNiagaraStackAccess.h:
// reader and writer have to resolve the same emitter, stage, module and override pin or the value one
// reports is not the value the other edits.
using VFXForgeNiagaraStackAccess::BuildEmitterStages;
using VFXForgeNiagaraStackAccess::FindParameterMapInputPin;
using VFXForgeNiagaraStackAccess::FindStackFunctionInputOverridePin;
using VFXForgeNiagaraStackAccess::FStageRequest;
using VFXForgeNiagaraStackAccess::GetGraphForSource;
using VFXForgeNiagaraStackAccess::ReadOrderedModuleNodes;

/**
 * Reads the module stack of one stage into JSON.
 *
 * Returns false only when the module budget ran out mid-stage, so the caller can stop and report the
 * result as truncated instead of implying the remaining stages are empty.
 */
bool AppendStageModules(
	UNiagaraGraph& Graph,
	const FStageRequest& Stage,
	const int32 MaxModules,
	int32& InOutModuleCount,
	TArray<TSharedPtr<FJsonValue>>& OutStages)
{
	UNiagaraNodeOutput* OutputNode = Graph.FindEquivalentOutputNode(Stage.Usage, Stage.UsageId);
	if (!OutputNode)
	{
		return true;
	}

	const TArray<UNiagaraNodeFunctionCall*> ModuleNodes = ReadOrderedModuleNodes(*OutputNode);

	bool bBudgetExhausted = false;
	TArray<TSharedPtr<FJsonValue>> ModuleValues;
	for (const UNiagaraNodeFunctionCall* ModuleNode : ModuleNodes)
	{
		if (!ModuleNode)
		{
			continue;
		}
		if (InOutModuleCount >= MaxModules)
		{
			bBudgetExhausted = true;
			break;
		}
		++InOutModuleCount;

		TSharedRef<FJsonObject> ModuleObject = MakeShared<FJsonObject>();
		ModuleObject->SetStringField(TEXT("function_name"), ModuleNode->GetFunctionName());
		ModuleObject->SetBoolField(TEXT("enabled"), ModuleNode->IsNodeEnabled());
		SetOptionalObjectPath(*ModuleObject, TEXT("script_path"), ModuleNode->FunctionScript);
		ModuleValues.Add(MakeShared<FJsonValueObject>(ModuleObject));
	}

	TSharedRef<FJsonObject> StageObject = MakeShared<FJsonObject>();
	StageObject->SetStringField(TEXT("stage"), Stage.Label);
	StageObject->SetStringField(TEXT("usage"), EnumToName(Stage.Usage));
	StageObject->SetNumberField(TEXT("module_count"), ModuleNodes.Num());
	StageObject->SetNumberField(TEXT("returned_module_count"), ModuleValues.Num());
	StageObject->SetArrayField(TEXT("modules"), ModuleValues);
	OutStages.Add(MakeShared<FJsonValueObject>(StageObject));

	return !bBudgetExhausted;
}

TSharedRef<FJsonObject> ReadRenderer(const UNiagaraRendererProperties& Renderer)
{
	TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
	Object->SetStringField(TEXT("class"), Renderer.GetClass()->GetName());
	Object->SetBoolField(TEXT("enabled"), Renderer.GetIsEnabled());
	Object->SetBoolField(TEXT("active"), Renderer.GetIsActive());
	Object->SetNumberField(TEXT("sort_order_hint"), Renderer.SortOrderHint);
	Object->SetStringField(TEXT("source_mode"), EnumToName(Renderer.GetCurrentSourceMode()));

	// Passing a null emitter instance is deliberate: every shipped GetUsedMaterials override falls
	// back to its authored material properties when there is no live instance, which is exactly the
	// asset-time assignment this tool is meant to report.
	TArray<UMaterialInterface*> UsedMaterials;
	Renderer.GetUsedMaterials(nullptr, UsedMaterials);
	TArray<TSharedPtr<FJsonValue>> MaterialValues;
	for (const UMaterialInterface* Material : UsedMaterials)
	{
		MaterialValues.Add(MakeShared<FJsonValueString>(ObjectPathOrEmpty(Material)));
	}
	Object->SetArrayField(TEXT("resolved_materials"), MaterialValues);

	if (const UNiagaraMeshRendererProperties* MeshRenderer = Cast<UNiagaraMeshRendererProperties>(&Renderer))
	{
		Object->SetStringField(TEXT("facing_mode"), EnumToName(MeshRenderer->FacingMode));
		Object->SetBoolField(TEXT("override_materials"), MeshRenderer->bOverrideMaterials != 0);

		TArray<TSharedPtr<FJsonValue>> MeshValues;
		for (const FNiagaraMeshRendererMeshProperties& Mesh : MeshRenderer->Meshes)
		{
			TSharedRef<FJsonObject> MeshObject = MakeShared<FJsonObject>();
			SetOptionalObjectPath(*MeshObject, TEXT("mesh_path"), Mesh.Mesh);
			MeshObject->SetObjectField(TEXT("scale"), MakeVectorObject(Mesh.Scale));
			MeshObject->SetObjectField(TEXT("pivot_offset"), MakeVectorObject(Mesh.PivotOffset));
			MeshObject->SetStringField(TEXT("rotation"), Mesh.Rotation.ToCompactString());
			MeshValues.Add(MakeShared<FJsonValueObject>(MeshObject));
		}
		Object->SetArrayField(TEXT("meshes"), MeshValues);

		TArray<TSharedPtr<FJsonValue>> OverrideValues;
		for (const FNiagaraMeshMaterialOverride& Override : MeshRenderer->OverrideMaterials)
		{
			OverrideValues.Add(MakeShared<FJsonValueString>(ObjectPathOrEmpty(Override.ExplicitMat)));
		}
		Object->SetArrayField(TEXT("explicit_material_overrides"), OverrideValues);
	}
	else if (const UNiagaraSpriteRendererProperties* SpriteRenderer = Cast<UNiagaraSpriteRendererProperties>(&Renderer))
	{
		SetOptionalObjectPath(*Object, TEXT("material_path"), SpriteRenderer->Material);
		Object->SetStringField(TEXT("alignment"), EnumToName(SpriteRenderer->Alignment));
		Object->SetStringField(TEXT("facing_mode"), EnumToName(SpriteRenderer->FacingMode));
		TSharedRef<FJsonObject> SubImage = MakeShared<FJsonObject>();
		SubImage->SetNumberField(TEXT("x"), SpriteRenderer->SubImageSize.X);
		SubImage->SetNumberField(TEXT("y"), SpriteRenderer->SubImageSize.Y);
		Object->SetObjectField(TEXT("sub_image_size"), SubImage);
	}

	return Object;
}

TArray<UObject*> ReadInstancedObjectArray(const UObject& Owner, const FName PropertyName)
{
	TArray<UObject*> Values;
	const FArrayProperty* ArrayProperty =
		FindFProperty<FArrayProperty>(Owner.GetClass(), PropertyName);
	const FObjectPropertyBase* InnerProperty = ArrayProperty
		? CastField<FObjectPropertyBase>(ArrayProperty->Inner)
		: nullptr;
	if (!ArrayProperty || !InnerProperty)
	{
		return Values;
	}

	FScriptArrayHelper Helper(
		ArrayProperty,
		ArrayProperty->ContainerPtrToValuePtr<void>(&Owner));
	Values.Reserve(Helper.Num());
	for (int32 Index = 0; Index < Helper.Num(); ++Index)
	{
		Values.Add(InnerProperty->GetObjectPropertyValue(Helper.GetRawPtr(Index)));
	}
	return Values;
}

const UObject* ReadObjectProperty(const UObject& Owner, const FName PropertyName)
{
	const FObjectPropertyBase* Property =
		FindFProperty<FObjectPropertyBase>(Owner.GetClass(), PropertyName);
	return Property
		? Property->GetObjectPropertyValue_InContainer(&Owner)
		: nullptr;
}

TSharedRef<FJsonObject> ReadStatelessModule(const UObject& Module)
{
	TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
	const FString DisplayName = Module.GetClass()->GetDisplayNameText().ToString();
	Object->SetStringField(TEXT("name"), DisplayName);
	Object->SetStringField(TEXT("function_name"), DisplayName);
	Object->SetStringField(TEXT("class"), Module.GetClass()->GetName());
	Object->SetStringField(TEXT("class_path"), Module.GetClass()->GetPathName());
	Object->SetStringField(TEXT("object_path"), Module.GetPathName());
	if (const FBoolProperty* EnabledProperty =
		FindFProperty<FBoolProperty>(Module.GetClass(), TEXT("bModuleEnabled")))
	{
		Object->SetBoolField(
			TEXT("enabled"), EnabledProperty->GetPropertyValue_InContainer(&Module));
	}

	VFXForgeReflectionSnapshot::FOptions Options;
	Options.MaxDepth = 32;
	Options.MaxContainerEntries = 20000;
	VFXForgeReflectionSnapshot::FStats Stats;
	Object->SetObjectField(
		TEXT("recipe_properties"),
		VFXForgeReflectionSnapshot::SnapshotObject(Module, Options, Stats));
	Object->SetObjectField(TEXT("recipe_snapshot_stats"), Stats.ToJson());
	return Object;
}

TSharedRef<FJsonObject> ReadStatelessModuleWithInputs(
	const UObject& Module,
	const int32 MaxInputs,
	int32& InOutInputTotal)
{
	TSharedRef<FJsonObject> Object = ReadStatelessModule(Module);
	TArray<TSharedPtr<FJsonValue>> Inputs;
	int32 InputCount = 0;
	for (TFieldIterator<FProperty> It(Module.GetClass(), EFieldIterationFlags::IncludeSuper); It; ++It)
	{
		const FProperty* Property = *It;
		if (!Property
			|| !Property->HasAnyPropertyFlags(CPF_Edit)
			|| Property->HasAnyPropertyFlags(CPF_Transient | CPF_Deprecated))
		{
			continue;
		}
		++InputCount;
		if (Inputs.Num() >= MaxInputs)
		{
			continue;
		}

		VFXForgeReflectionSnapshot::FOptions Options;
		Options.MaxDepth = 24;
		Options.MaxContainerEntries = 10000;
		VFXForgeReflectionSnapshot::FStats Stats;
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("name"), Property->GetName());
		Input->SetStringField(TEXT("display_name"), Property->GetDisplayNameText().ToString());
		Input->SetStringField(TEXT("type"), Property->GetCPPType());
		Input->SetStringField(TEXT("source"), TEXT("stateless_property"));
		Input->SetField(
			TEXT("value"),
			VFXForgeReflectionSnapshot::SnapshotProperty(
				*Property, &Module, Options, Stats));
		Input->SetObjectField(TEXT("value_snapshot_stats"), Stats.ToJson());
		Inputs.Add(MakeShared<FJsonValueObject>(Input));
		++InOutInputTotal;
	}
	Object->SetNumberField(TEXT("input_count"), InputCount);
	Object->SetNumberField(TEXT("returned_input_count"), Inputs.Num());
	Object->SetBoolField(TEXT("inputs_truncated"), Inputs.Num() < InputCount);
	Object->SetArrayField(TEXT("inputs"), Inputs);
	return Object;
}

TSharedRef<FJsonObject> ReadStatelessSpawnInfo(
	const UScriptStruct& SpawnInfoStruct,
	const void* SpawnInfo,
	const int32 Index)
{
	TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
	Object->SetNumberField(TEXT("index"), Index);
	Object->SetStringField(TEXT("struct_type"), SpawnInfoStruct.GetName());

	VFXForgeReflectionSnapshot::FOptions Options;
	Options.MaxDepth = 24;
	Options.MaxContainerEntries = 10000;
	VFXForgeReflectionSnapshot::FStats Stats;
	Object->SetObjectField(
		TEXT("recipe_properties"),
		VFXForgeReflectionSnapshot::SnapshotStruct(
			SpawnInfoStruct, SpawnInfo, Options, Stats));
	Object->SetObjectField(TEXT("recipe_snapshot_stats"), Stats.ToJson());
	return Object;
}

TSharedRef<FJsonObject> ReadScriptCompileStatus(
	const FString& StageLabel,
	const UNiagaraScript* Script)
{
	TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
	Object->SetStringField(TEXT("stage"), StageLabel);
	Object->SetBoolField(TEXT("script_resolved"), Script != nullptr);
	if (!Script)
	{
		return Object;
	}
	Object->SetStringField(TEXT("script_path"), Script->GetPathName());
	Object->SetStringField(TEXT("usage"), EnumToName(Script->GetUsage()));
	Object->SetStringField(TEXT("usage_id"), Script->GetUsageId().ToString());
	Object->SetStringField(TEXT("last_compile_status"), EnumToName(Script->GetLastCompileStatus()));
	Object->SetBoolField(TEXT("vm_executable_valid"), Script->GetVMExecutableData().IsValid());
	return Object;
}

// Byte decoding lives in the shared codec because set_niagara_module_input has to encode the same
// layouts: a value this tool reports and the writer then stores has to round-trip unchanged.
using VFXForgeNiagaraValueCodec::DecodeValue;

struct FInputStackVisibility { bool Hidden = false; bool Collapsed = false; };
struct FStackVisibility
{
    bool HasLiveModel = false;
    bool Complete = true;
    TMap<const UNiagaraNodeFunctionCall*, TMap<FName, FInputStackVisibility>> Inputs;
};

// Use the actual open editor model; do not create an inspection model and call it UI state.
FStackVisibility ReadStackVisibility(UNiagaraSystem* System)
{
    FStackVisibility Result;
    auto VM = FModuleManager::LoadModuleChecked<FNiagaraEditorModule>(TEXT("NiagaraEditor")).GetExistingViewModelForSystem(System);
    if (!VM || &VM->GetSystem() != System) return Result;
    Result.HasLiveModel = true;
    TSet<UNiagaraStackEntry*> Visited;
    TFunction<void(UNiagaraStackEntry*, bool, bool, int32)> Visit = [&](UNiagaraStackEntry* Entry, bool Hidden, bool Collapsed, int32 Depth)
    {
        if (!Entry || Entry->IsFinalized() || Visited.Contains(Entry)) return;
        if (Depth >= 64 || Visited.Num() >= 16384) { Result.Complete = false; return; }
        Visited.Add(Entry);
        if (auto* Input = Cast<UNiagaraStackFunctionInput>(Entry))
        {
            Hidden |= !Input->GetShouldPassFilterForVisibleCondition() || !Input->GetShouldShowInStack();
            auto& Inputs = Result.Inputs.FindOrAdd(&Input->GetInputFunctionCallNode());
            const FName Handle = Input->GetInputParameterHandle().GetParameterHandleString();
            Inputs.Add(Handle, {Hidden, Collapsed});
            const auto Alias = FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(
                Handle, FName(*Input->GetInputFunctionCallNode().GetFunctionName()));
            Inputs.Add(Alias.GetParameterHandleString(), {Hidden, Collapsed});
        }
        TArray<UNiagaraStackEntry*> All, Visible;
        Entry->GetUnfilteredChildren(All); Entry->GetFilteredChildren(Visible);
        const bool ChildCollapsed = Collapsed || (Entry->GetShouldShowInStack() && !Entry->GetIsExpanded());
        for (auto* Child : All) Visit(Child, Hidden || !Visible.Contains(Child), ChildCollapsed, Depth + 1);
    };
    if (auto* Stack = VM->GetSystemStackViewModel()) Visit(Stack->GetRootEntry(), false, false, 0);
    for (const auto& Emitter : VM->GetEmitterHandleViewModels())
        if (auto* Stack = Emitter->GetEmitterStackViewModel()) Visit(Stack->GetRootEntry(), false, false, 0);
    return Result;
}

void SetVisibilityFields(FJsonObject& Object, const UNiagaraNodeFunctionCall& Node, FName Input, bool GraphHidden, const FStackVisibility* Visibility)
{
    Object.SetBoolField(TEXT("is_hidden"), GraphHidden);
    Object.SetStringField(TEXT("is_hidden_scope"), TEXT("graph_input_filter_only"));
    const auto* Inputs = Visibility ? Visibility->Inputs.Find(&Node) : nullptr;
    const auto* State = Inputs ? Inputs->Find(Input) : nullptr;
    Object.SetField(TEXT("is_hidden_in_stack"), State ? TSharedPtr<FJsonValue>(MakeShared<FJsonValueBoolean>(State->Hidden)) : TSharedPtr<FJsonValue>(MakeShared<FJsonValueNull>()));
    Object.SetField(TEXT("is_collapsed_in_stack"), State ? TSharedPtr<FJsonValue>(MakeShared<FJsonValueBoolean>(State->Collapsed)) : TSharedPtr<FJsonValue>(MakeShared<FJsonValueNull>()));
    Object.SetStringField(TEXT("stack_visibility_source"), State ? TEXT("live_editor_stack_filters") :
        (!Visibility || !Visibility->HasLiveModel ? TEXT("unavailable_no_live_editor_model") :
         !Visibility->Complete ? TEXT("unavailable_traversal_limit") : TEXT("unavailable_input_not_materialized_in_live_stack")));
}

/** Everything needed to resolve values for the modules of one stage. */
struct FStageValueContext
{
	const FStackVisibility* Visibility = nullptr;
    bool bResolutionMetadata = false;
	UNiagaraScript* StageScript = nullptr;
	FCompileConstantResolver Resolver;

	/** Empty for the system stages, which name their rapid iteration constants without an emitter. */
	FString EmitterUniqueName;

	ENiagaraScriptUsage Usage = ENiagaraScriptUsage::Function;
	int32 MaxSourceDepth = FVFXForgeNiagaraInspection::DefaultMaxSourceDepth;
	int32 MaxSourceNodesPerInput = FVFXForgeNiagaraInspection::DefaultMaxSourceNodesPerInput;
};

TSharedRef<FJsonObject> DescribeDataInterface(const UNiagaraDataInterface& DataInterface)
{
	VFXForgeReflectionSnapshot::FOptions Options;
	Options.bEditableOnly = true;
	Options.MaxDepth = 24;
	Options.MaxContainerEntries = 10000;
	VFXForgeReflectionSnapshot::FStats Stats;
	TSharedRef<FJsonObject> Snapshot =
		VFXForgeReflectionSnapshot::SnapshotObject(DataInterface, Options, Stats);
	Snapshot->SetObjectField(TEXT("snapshot_stats"), Stats.ToJson());
	return Snapshot;
}

const UNiagaraDataInterface* FindScriptDefaultDataInterface(
	const UNiagaraNodeFunctionCall& Function,
	const FNiagaraVariable& Input)
{
	const UNiagaraGraph* CalledGraph = Function.GetCalledGraph();
	if (!CalledGraph)
	{
		return nullptr;
	}
	for (const UEdGraphNode* Node : CalledGraph->Nodes)
	{
		const UNiagaraNodeInput* InputNode = Cast<UNiagaraNodeInput>(Node);
		if (!InputNode || InputNode->Input.GetName() != Input.GetName())
		{
			continue;
		}
		if (const UNiagaraDataInterface* DataInterface =
			VFXForgeNiagaraStackAccess::FindInputNodeDataInterface(*InputNode))
		{
			return DataInterface;
		}
	}
	return nullptr;
}

TSharedRef<FJsonObject> DescribeFunctionInputDefault(
	const UNiagaraNodeFunctionCall& Function,
	const FNiagaraVariable& Input)
{
	TSharedRef<FJsonObject> Source = MakeShared<FJsonObject>();
	Source->SetStringField(TEXT("kind"), TEXT("script_default"));
	if (const UNiagaraGraph* CalledGraph = Function.GetCalledGraph())
	{
		if (const UNiagaraScriptVariable* ScriptVariable = CalledGraph->GetScriptVariable(Input.GetName()))
		{
			Source->SetStringField(TEXT("default_mode"), EnumToName(ScriptVariable->DefaultMode));
			if (ScriptVariable->DefaultBinding.IsValid())
			{
				Source->SetStringField(TEXT("default_binding"), ScriptVariable->DefaultBinding.GetName().ToString());
			}
			if (const uint8* DefaultData = ScriptVariable->GetDefaultValueData())
			{
				bool bSupported = false;
				Source->SetField(
					TEXT("value"),
					DecodeValue(
						Input.GetType(),
						DefaultData,
						ScriptVariable->Variable.GetSizeInBytes(),
						bSupported));
				Source->SetBoolField(TEXT("value_supported"), bSupported);
			}
		}
	}
	if (const UNiagaraDataInterface* DataInterface = FindScriptDefaultDataInterface(Function, Input))
	{
		Source->SetStringField(TEXT("kind"), TEXT("data_interface_default"));
		Source->SetObjectField(TEXT("data_interface"), DescribeDataInterface(*DataInterface));
	}
	return Source;
}

TSharedRef<FJsonObject> DescribeInputSourceTree(
	const UEdGraphPin& OverridePin,
	const FStageValueContext& Context,
	const int32 Depth,
	int32& InOutNodeCount)
{
	TSharedRef<FJsonObject> Source = MakeShared<FJsonObject>();
	++InOutNodeCount;
	if (Depth > Context.MaxSourceDepth || InOutNodeCount > Context.MaxSourceNodesPerInput)
	{
		Source->SetStringField(TEXT("kind"), TEXT("truncated"));
		Source->SetBoolField(TEXT("truncated"), true);
		Source->SetStringField(
			TEXT("reason"),
			Depth > Context.MaxSourceDepth ? TEXT("source_depth_budget") : TEXT("source_node_budget"));
		return Source;
	}

	const UEdGraphPin* LinkedPin = OverridePin.LinkedTo.Num() == 1 ? OverridePin.LinkedTo[0] : nullptr;
	UEdGraphNode* LinkedNode = LinkedPin ? LinkedPin->GetOwningNode() : nullptr;
	if (const UNiagaraNodeFunctionCall* LinkedFunction = Cast<UNiagaraNodeFunctionCall>(LinkedNode))
	{
		Source->SetStringField(
			TEXT("kind"),
			LinkedNode->IsA<UNiagaraNodeCustomHlsl>() ? TEXT("custom_expression") : TEXT("dynamic_input"));
		Source->SetStringField(TEXT("function_name"), LinkedFunction->GetFunctionName());
		SetOptionalObjectPath(*Source, TEXT("script_path"), LinkedFunction->FunctionScript);
        if (Context.bResolutionMetadata)
        {
            Source->SetStringField(TEXT("script_version"),LinkedFunction->SelectedScriptVersion.ToString());
            Source->SetBoolField(TEXT("script_version_current"),LinkedFunction->FunctionScript && (!LinkedFunction->SelectedScriptVersion.IsValid() || LinkedFunction->SelectedScriptVersion==LinkedFunction->FunctionScript->GetExposedVersion().VersionGuid));
        }

		TArray<FNiagaraVariable> Inputs;
		TSet<FNiagaraVariable> Hidden;
		FNiagaraStackGraphUtilities::GetStackFunctionInputs(
			*LinkedFunction,
			Inputs,
			Hidden,
			Context.Resolver,
			FNiagaraStackGraphUtilities::ENiagaraGetStackFunctionInputPinsOptions::AllInputs,
			/*bIgnoreDisabled=*/true);
		TArray<TSharedPtr<FJsonValue>> Children;
		TArray<TSharedPtr<FJsonValue>> DefaultChildren;
		TArray<TSharedPtr<FJsonValue>> HiddenChildren;
		for (const FNiagaraVariable& Input : Inputs)
		{
			if (InOutNodeCount >= Context.MaxSourceNodesPerInput)
			{
				Source->SetBoolField(TEXT("truncated"), true);
				Source->SetStringField(TEXT("reason"), TEXT("source_node_budget"));
				break;
			}
			const FNiagaraParameterHandle Aliased =
				FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(
					Input.GetName(), FName(*LinkedFunction->GetFunctionName()));
			UEdGraphPin* ChildPin = FindStackFunctionInputOverridePin(
				*LinkedFunction, Aliased.GetParameterHandleString());
			TSharedRef<FJsonObject> Child = MakeShared<FJsonObject>();
			Child->SetStringField(TEXT("input_name"), Input.GetName().ToString());
			Child->SetStringField(TEXT("input_type"), Input.GetType().GetName());
			SetVisibilityFields(*Child, *LinkedFunction, Input.GetName(), Hidden.Contains(Input), Context.Visibility);
			if (ChildPin)
			{
				Child->SetObjectField(
					TEXT("source"),
					DescribeInputSourceTree(*ChildPin, Context, Depth + 1, InOutNodeCount));
				Children.Add(MakeShared<FJsonValueObject>(Child));
			}
			else
			{
				++InOutNodeCount;
				
				bool bFoundRI = false;
				if (!Input.GetType().IsStatic() && Context.StageScript)
				{
					const FNiagaraVariable RapidIterationVariable = FNiagaraUtilities::ConvertVariableToRapidIterationConstantName(
						FNiagaraVariable(Input.GetType(), Aliased.GetParameterHandleString()),
						Context.EmitterUniqueName.IsEmpty() ? nullptr : *Context.EmitterUniqueName,
						Context.Usage);
						
					if (const uint8* RapidIterationData = Context.StageScript->RapidIterationParameters.GetParameterData(RapidIterationVariable))
					{
						TSharedRef<FJsonObject> ChildSource = MakeShared<FJsonObject>();
						ChildSource->SetStringField(TEXT("kind"), TEXT("rapid_iteration"));
						bool bValueSupported = false;
						ChildSource->SetField(
							TEXT("value"),
							DecodeValue(Input.GetType(), RapidIterationData, Input.GetType().GetSize(), bValueSupported));
						ChildSource->SetBoolField(TEXT("value_supported"), bValueSupported);
						Child->SetObjectField(TEXT("source"), ChildSource);
						Children.Add(MakeShared<FJsonValueObject>(Child));
						bFoundRI = true;
					}
				}
				
				if (!bFoundRI)
				{
					Child->SetObjectField(TEXT("source"), DescribeFunctionInputDefault(*LinkedFunction, Input));
					(Hidden.Contains(Input) ? HiddenChildren : DefaultChildren).Add(
						MakeShared<FJsonValueObject>(Child));
				}
			}
		}
		Source->SetArrayField(TEXT("inputs"), Children);
		Source->SetArrayField(TEXT("default_inputs"), DefaultChildren);
		Source->SetArrayField(TEXT("hidden_inputs"), HiddenChildren);
		return Source;
	}
	if (const UNiagaraNodeInput* InputNode = Cast<UNiagaraNodeInput>(LinkedNode))
	{
		if (const UNiagaraDataInterface* DataInterface =
			VFXForgeNiagaraStackAccess::FindInputNodeDataInterface(*InputNode))
		{
			Source->SetStringField(TEXT("kind"), TEXT("data_interface"));
			Source->SetStringField(TEXT("class"), DataInterface->GetClass()->GetName());
			Source->SetStringField(TEXT("object_path"), DataInterface->GetPathName());
			Source->SetObjectField(TEXT("data_interface"), DescribeDataInterface(*DataInterface));
		}
		else
		{
			Source->SetStringField(TEXT("kind"), TEXT("object_value"));
			Source->SetStringField(TEXT("type"), InputNode->Input.GetType().GetName());
		}
		return Source;
	}
	if (LinkedPin)
	{
		Source->SetStringField(TEXT("kind"), TEXT("linked_parameter"));
		Source->SetStringField(TEXT("parameter_name"), LinkedPin->PinName.ToString());
		return Source;
	}

	const FNiagaraVariable PinVariable =
		UEdGraphSchema_Niagara::PinToNiagaraVariable(&OverridePin, /*bNeedsValue=*/true);
	Source->SetStringField(TEXT("kind"), TEXT("literal"));
	bool bSupported = false;
	Source->SetField(
		TEXT("value"),
		PinVariable.IsDataAllocated()
			? DecodeValue(
				PinVariable.GetType(), PinVariable.GetData(), PinVariable.GetSizeInBytes(), bSupported)
			: MakeShared<FJsonValueNull>());
	Source->SetBoolField(TEXT("value_supported"), bSupported);
	return Source;
}

/**
 * Describes where one module input's current value comes from and what that value is.
 *
 * The stack resolves an input in the same order FNiagaraStackFunctionInputBinder holds its members
 * (NiagaraStackFunctionInputBinder.h:113-117): an override pin wins, then the stage script's rapid
 * iteration constant, then the module script's own default. The binder's own accessors are unexported,
 * so the three sources are read directly and all of them are reported, not just the winner: an agent
 * about to edit a value needs to know whether it is editing a local value or replacing a link.
 */
void AppendModuleInput(
	const UNiagaraNodeFunctionCall& ModuleNode,
	const FStageValueContext& Context,
	const FNiagaraVariable& InputVariable,
	const bool bIsHidden,
	TArray<TSharedPtr<FJsonValue>>& OutInputs)
{
	const FNiagaraTypeDefinition& Type = InputVariable.GetType();
	const FNiagaraParameterHandle Handle(InputVariable.GetName());

	TSharedRef<FJsonObject> InputObject = MakeShared<FJsonObject>();
	InputObject->SetStringField(TEXT("name"), InputVariable.GetName().ToString());
	InputObject->SetStringField(TEXT("display_name"), Handle.GetName().ToString());
	InputObject->SetStringField(TEXT("namespace"), Handle.GetNamespace().ToString());
	InputObject->SetStringField(TEXT("type"), Type.GetName());
	FString WriteType = VFXForgeNiagaraValueCodec::GetWritableTypeName(Type);
	InputObject->SetStringField(TEXT("write_type"), WriteType);
	SetVisibilityFields(*InputObject, ModuleNode, InputVariable.GetName(), bIsHidden, Context.Visibility);
	InputObject->SetBoolField(TEXT("is_module_input"), Handle.IsModuleHandle());

	const FNiagaraParameterHandle AliasedHandle = FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(
		InputVariable.GetName(),
		FName(*ModuleNode.GetFunctionName()));
	InputObject->SetStringField(TEXT("aliased_name"), AliasedHandle.GetParameterHandleString().ToString());

	// Rapid iteration constant: the store the stack writes plain local values into.
	FString Source = TEXT("unresolved");
	bool bValueSupported = false;
	TSharedPtr<FJsonValue> Value = MakeShared<FJsonValueNull>();

	// Static switches live directly on the function-call node. They are compile-time choices, so there is
	// no rapid-iteration constant or parameter-map override to inspect. Reporting the pin value here is
	// what lets set_niagara_module_input round-trip enum selectors such as a shape primitive.
	FCompileConstantResolver StaticResolver = Context.Resolver;
	UEdGraphPin* StaticSwitchPin = Type.IsStatic()
		? VFXForgeNiagaraStackAccess::FindStaticSwitchInputPin(
			ModuleNode,
			InputVariable,
			StaticResolver)
		: nullptr;
	FNiagaraVariable StaticPinVariable;
	bool bBooleanStaticSwitch = false;
	if (StaticSwitchPin)
	{
		StaticPinVariable = UEdGraphSchema_Niagara::PinToNiagaraVariable(
			StaticSwitchPin,
			/*bNeedsValue=*/true);
		const FNiagaraTypeDefinition StorageType = Type.RemoveStaticDef();
		if (StorageType == FNiagaraTypeDefinition::GetBoolDef())
		{
			bBooleanStaticSwitch = true;
		}
		else if (StorageType == FNiagaraTypeDefinition::GetIntDef()
			&& StaticPinVariable.IsDataAllocated()
			&& StaticPinVariable.GetSizeInBytes() >= sizeof(int32))
		{
			int32 CurrentValue = 0;
			FMemory::Memcpy(&CurrentValue, StaticPinVariable.GetData(), sizeof(CurrentValue));
			bBooleanStaticSwitch = CurrentValue == 0 || CurrentValue == 1;
		}
		if (bBooleanStaticSwitch && WriteType.IsEmpty())
		{
			WriteType = TEXT("bool");
			InputObject->SetStringField(TEXT("write_type"), WriteType);
		}
	}
	const FNiagaraTypeDefinition StorageTypeDef = Type.IsStatic() ? Type.RemoveStaticDef() : Type;
	const UEnum* InputEnum = Type.GetEnum() ? Type.GetEnum() : StorageTypeDef.GetEnum();
	if (InputEnum && WriteType.IsEmpty())
	{
		WriteType = TEXT("enum");
		InputObject->SetStringField(TEXT("write_type"), WriteType);
	}
	if (InputEnum)
	{
		InputObject->SetStringField(TEXT("enum_path"), InputEnum->GetPathName());
		TArray<TSharedPtr<FJsonValue>> EnumChoices;
		for (int32 Index = 0; Index < InputEnum->NumEnums(); ++Index)
		{
			if (InputEnum->HasMetaData(TEXT("Hidden"), Index))
			{
				continue;
			}
			const FString EntryName = InputEnum->GetNameStringByIndex(Index);
			// Exclude the trailing engine-generated _MAX sentinel from discovery choices.
			// Note: This is an intentional nonsentinel discovery subset, not an exhaustive enumeration
			// of all strings the writer codec might accept; writer compatibility remains unchanged.
			if (Index == InputEnum->NumEnums() - 1 && EntryName.EndsWith(TEXT("_MAX")))
			{
				continue;
			}
			const int64 EntryValue = InputEnum->GetValueByIndex(Index);
			if (EntryValue == INDEX_NONE
				|| EntryValue < static_cast<int64>(MIN_int32)
				|| EntryValue > static_cast<int64>(MAX_int32))
			{
				continue;
			}
			const FString EntryDisplayName = InputEnum->GetDisplayNameTextByIndex(Index).ToString();

			TSharedRef<FJsonObject> ChoiceObject = MakeShared<FJsonObject>();
			ChoiceObject->SetStringField(TEXT("name"), EntryName);
			ChoiceObject->SetStringField(TEXT("display_name"), EntryDisplayName);
			ChoiceObject->SetNumberField(TEXT("value"), EntryValue);
			EnumChoices.Add(MakeShared<FJsonValueObject>(ChoiceObject));
		}
		InputObject->SetArrayField(TEXT("enum_choices"), EnumChoices);
	}

	InputObject->SetBoolField(TEXT("has_static_switch_pin"), StaticSwitchPin != nullptr);
	InputObject->SetBoolField(TEXT("is_static_switch_input"), StaticSwitchPin != nullptr);
    if (!Handle.IsModuleHandle() && !StaticSwitchPin)
    {
        InputObject->SetBoolField(TEXT("is_hidden_in_stack"), true);
        InputObject->SetStringField(TEXT("stack_visibility_source"), TEXT("graph_dependency_not_stack_input"));
    }
	InputObject->SetBoolField(
		TEXT("literal_writable"),
		!WriteType.IsEmpty() && (Handle.IsModuleHandle() || StaticSwitchPin != nullptr));
	if (StaticSwitchPin)
	{
		Source = TEXT("static_switch_pin");
		if (bBooleanStaticSwitch && StaticPinVariable.IsDataAllocated())
		{
			const FNiagaraTypeDefinition StorageType = Type.RemoveStaticDef();
			if (StorageType == FNiagaraTypeDefinition::GetBoolDef()
				&& StaticPinVariable.GetSizeInBytes() >= sizeof(FNiagaraBool))
			{
				FNiagaraBool CurrentValue;
				FMemory::Memcpy(&CurrentValue, StaticPinVariable.GetData(), sizeof(CurrentValue));
				bValueSupported = true;
				Value = MakeShared<FJsonValueBoolean>(CurrentValue.GetValue());
			}
			else if (StorageType == FNiagaraTypeDefinition::GetIntDef()
				&& StaticPinVariable.GetSizeInBytes() >= sizeof(int32))
			{
				int32 CurrentValue = 0;
				FMemory::Memcpy(&CurrentValue, StaticPinVariable.GetData(), sizeof(CurrentValue));
				bValueSupported = CurrentValue == 0 || CurrentValue == 1;
				if (bValueSupported)
				{
					Value = MakeShared<FJsonValueBoolean>(CurrentValue != 0);
				}
				else
				{
					Value = MakeShared<FJsonValueNull>();
				}
			}
		}
		else
		{
			const FNiagaraTypeDefinition DecodedType = Type.IsStatic() ? Type.RemoveStaticDef() : Type;
			Value = StaticPinVariable.IsDataAllocated()
				? DecodeValue(DecodedType, StaticPinVariable.GetData(), StaticPinVariable.GetSizeInBytes(), bValueSupported)
				: MakeShared<FJsonValueNull>();
		}
	}

	const FNiagaraVariable AliasedVariable(Type, AliasedHandle.GetParameterHandleString());
	const FNiagaraVariable RapidIterationVariable = FNiagaraUtilities::ConvertVariableToRapidIterationConstantName(
		AliasedVariable,
		Context.EmitterUniqueName.IsEmpty() ? nullptr : *Context.EmitterUniqueName,
		Context.Usage);
	InputObject->SetStringField(TEXT("rapid_iteration_name"), RapidIterationVariable.GetName().ToString());

	const uint8* RapidIterationData = Context.StageScript
		? Context.StageScript->RapidIterationParameters.GetParameterData(RapidIterationVariable)
		: nullptr;
	InputObject->SetBoolField(TEXT("rapid_iteration_present"), RapidIterationData != nullptr);
	if (!Type.IsStatic() && RapidIterationData)
	{
		Source = TEXT("rapid_iteration");
		Value = DecodeValue(Type, RapidIterationData, Type.GetSize(), bValueSupported);
	}

	// Override pin: present only while the input is actively overridden in the stack.
	UEdGraphPin* OverridePin = Type.IsStatic()
		? nullptr
		: FindStackFunctionInputOverridePin(ModuleNode, AliasedHandle.GetParameterHandleString());
	InputObject->SetBoolField(TEXT("has_override_pin"), OverridePin != nullptr);
	if (OverridePin)
	{
		int32 SourceNodeCount = 0;
		InputObject->SetObjectField(
			TEXT("source_tree"),
			DescribeInputSourceTree(*OverridePin, Context, 1, SourceNodeCount));
		InputObject->SetNumberField(TEXT("source_tree_node_count"), SourceNodeCount);
		const UEdGraphPin* LinkedPin = OverridePin->LinkedTo.Num() == 1 ? OverridePin->LinkedTo[0] : nullptr;
		UEdGraphNode* LinkedNode = LinkedPin ? LinkedPin->GetOwningNode() : nullptr;
		if (const UNiagaraNodeFunctionCall* LinkedFunction = Cast<UNiagaraNodeFunctionCall>(LinkedNode))
		{
			// A dynamic input (or a custom HLSL expression, which is a function call subclass) computes
			// the value at run time, so there is no stored value to report.
			Source = LinkedNode->IsA<UNiagaraNodeCustomHlsl>() ? TEXT("custom_expression") : TEXT("dynamic_input");
			bValueSupported = false;
			Value = MakeShared<FJsonValueNull>();
			InputObject->SetStringField(TEXT("dynamic_input_function_name"), LinkedFunction->GetFunctionName());
			SetOptionalObjectPath(*InputObject, TEXT("dynamic_input_script_path"), LinkedFunction->FunctionScript);
		}
		else if (const UNiagaraNodeInput* LinkedInputNode = Cast<UNiagaraNodeInput>(LinkedNode))
		{
			// Data interfaces and object assets are held on an input node rather than as bytes.
			Source = TEXT("object_value");
			bValueSupported = false;
			Value = MakeShared<FJsonValueNull>();
			InputObject->SetStringField(TEXT("object_value_type"), LinkedInputNode->Input.GetType().GetName());
		}
		else if (LinkedPin)
		{
			Source = TEXT("linked_parameter");
			bValueSupported = false;
			Value = MakeShared<FJsonValueNull>();
			InputObject->SetStringField(TEXT("linked_parameter"), LinkedPin->PinName.ToString());
		}
		else
		{
			// An unlinked override pin holds the value in its own default string.
			const FNiagaraVariable PinVariable = UEdGraphSchema_Niagara::PinToNiagaraVariable(
				OverridePin,
				/*bNeedsValue=*/true);
			Source = TEXT("override_pin");
			Value = PinVariable.IsDataAllocated()
				? DecodeValue(Type, PinVariable.GetData(), PinVariable.GetSizeInBytes(), bValueSupported)
				: MakeShared<FJsonValueNull>();
			if (!PinVariable.IsDataAllocated())
			{
				bValueSupported = false;
			}
		}
	}

	// Module script default: what the stack shows when the input has never been touched.
	bool bHasDefaultBinding = false;
	if (const UNiagaraGraph* CalledGraph = ModuleNode.GetCalledGraph())
	{
		if (const UNiagaraScriptVariable* ScriptVariable = CalledGraph->GetScriptVariable(InputVariable.GetName()))
		{
			InputObject->SetStringField(TEXT("script_default_mode"), EnumToName(ScriptVariable->DefaultMode));
			if (ScriptVariable->DefaultBinding.IsValid())
			{
				bHasDefaultBinding = true;
				InputObject->SetStringField(
					TEXT("script_default_binding"),
					ScriptVariable->DefaultBinding.GetName().ToString());
			}
			// An untouched input whose module default is a binding (e.g. Particles.Age) or a
			// default sub-graph is computed at run time. Its stored default bytes are unused, so
			// reporting them as the value would read as a constant (often 0) that never applies.
			if (Source == TEXT("unresolved") && ScriptVariable->DefaultMode == ENiagaraDefaultMode::Binding && bHasDefaultBinding)
			{
				Source = TEXT("script_default_binding");
				bValueSupported = false;
				Value = MakeShared<FJsonValueNull>();
				InputObject->SetStringField(TEXT("value_scope"), TEXT("Bound at run time to script_default_binding; no stored literal applies."));
			}
			else if (Source == TEXT("unresolved") && ScriptVariable->DefaultMode == ENiagaraDefaultMode::Custom)
			{
				Source = TEXT("script_default_custom");
				bValueSupported = false;
				Value = MakeShared<FJsonValueNull>();
				InputObject->SetStringField(TEXT("value_scope"), TEXT("Computed at run time by the module's custom default sub-graph; no stored literal applies."));
			}
			if (Source == TEXT("unresolved"))
			{
				if (const uint8* DefaultData = ScriptVariable->GetDefaultValueData())
				{
					Source = TEXT("script_default");
					Value = DecodeValue(
						Type,
						DefaultData,
						ScriptVariable->Variable.GetSizeInBytes(),
						bValueSupported);
				}
			}
		}
	}

	// A data interface or object input that nothing overrode holds its value as an object on the module
	// script's own default, not as bytes anywhere reachable from here. Saying so beats reporting it as
	// unresolved, which would read as a failure to find a value that was never bytes to begin with.
	if (Source == TEXT("unresolved") && (Type.IsDataInterface() || Type.IsUObject()))
	{
		Source = TEXT("script_default_object");
		InputObject->SetObjectField(
			TEXT("source_tree"),
			DescribeFunctionInputDefault(ModuleNode, InputVariable));
		InputObject->SetNumberField(TEXT("source_tree_node_count"), 1);
	}

	InputObject->SetStringField(TEXT("source"), Source);
	InputObject->SetBoolField(TEXT("value_supported"), bValueSupported);
	InputObject->SetField(TEXT("value"), Value);

	// Structural hints for choosing a literal writer; mutation validation remains authoritative.
	FString LiteralWriteTool = TEXT("none");
	FString LiteralWriteMode = TEXT("none");

	const bool bHasStaticSwitchPin = StaticSwitchPin != nullptr;
	const bool bStaticPinLinked = bHasStaticSwitchPin && StaticSwitchPin->LinkedTo.Num() > 0;
	const bool bIsStaticWithoutPin = Type.IsStatic() && !bHasStaticSwitchPin;
	const bool bIsObjectOrDI = Type.IsDataInterface() || Type.IsUObject();
	const bool bValidHandleTarget = Handle.IsModuleHandle() || bHasStaticSwitchPin;

	if (!WriteType.IsEmpty()
		&& !bIsObjectOrDI
		&& !bIsStaticWithoutPin
		&& !bStaticPinLinked
		&& Source != TEXT("unresolved")
		&& (bHasStaticSwitchPin || OverridePin != nullptr || RapidIterationData != nullptr || !bHasDefaultBinding)
		&& bValidHandleTarget)
	{
		if (bHasStaticSwitchPin)
		{
			LiteralWriteTool = TEXT("set_niagara_module_input");
			LiteralWriteMode = TEXT("static_switch");
		}
		else if (OverridePin != nullptr)
		{
			// Existing override: source writer replaces existing override pin with a literal node
			LiteralWriteTool = TEXT("set_niagara_module_input_source");
			LiteralWriteMode = TEXT("replace_source_literal");
		}
		else
		{
			// No override pin
			const bool bIsNonStaticEnumOrBool = !Type.IsStatic() && (Type.IsEnum() || Type == FNiagaraTypeDefinition::GetBoolDef());
			if (bIsNonStaticEnumOrBool)
			{
				LiteralWriteTool = TEXT("set_niagara_module_input_source");
				LiteralWriteMode = TEXT("replace_source_literal");
			}
			else
			{
				// Numeric / vector / color / quat supported types
				// Conservative none for unresolved source or default binding unless existing RI established
				const bool bHasEstablishedRI = (RapidIterationData != nullptr);
				if (Source != TEXT("unresolved") && (bHasEstablishedRI || !bHasDefaultBinding))
				{
					LiteralWriteTool = TEXT("set_niagara_module_input");
					LiteralWriteMode = TEXT("rapid_iteration");
				}
			}
		}
	}

	InputObject->SetStringField(TEXT("literal_write_tool"), LiteralWriteTool);
	InputObject->SetStringField(TEXT("literal_write_mode"), LiteralWriteMode);

	OutInputs.Add(MakeShared<FJsonValueObject>(InputObject));
}

/** Reads one module: its identity plus every declared input, capped per module. */
TSharedRef<FJsonObject> ReadModuleWithInputs(
	const UNiagaraNodeFunctionCall& ModuleNode,
	const FStageValueContext& Context,
	const int32 MaxInputsPerModule,
	int32& InOutInputTotal)
{
	TSharedRef<FJsonObject> ModuleObject = MakeShared<FJsonObject>();
	ModuleObject->SetStringField(TEXT("function_name"), ModuleNode.GetFunctionName());
	ModuleObject->SetBoolField(TEXT("enabled"), ModuleNode.IsNodeEnabled());
	SetOptionalObjectPath(*ModuleObject, TEXT("script_path"), ModuleNode.FunctionScript);

	TArray<FNiagaraVariable> InputVariables;
	TSet<FNiagaraVariable> HiddenVariables;
	FNiagaraStackGraphUtilities::GetStackFunctionInputs(
		ModuleNode,
		InputVariables,
		HiddenVariables,
		Context.Resolver,
		FNiagaraStackGraphUtilities::ENiagaraGetStackFunctionInputPinsOptions::AllInputs,
		/*bIgnoreDisabled=*/true);
	FCompileConstantResolver StaticResolver = Context.Resolver;
	VFXForgeNiagaraStackAccess::AppendStaticSwitchInputVariables(
		ModuleNode,
		StaticResolver,
		InputVariables,
		HiddenVariables);

	TArray<TSharedPtr<FJsonValue>> InputValues;
	for (const FNiagaraVariable& InputVariable : InputVariables)
	{
		if (InputValues.Num() >= MaxInputsPerModule)
		{
			break;
		}
		AppendModuleInput(ModuleNode, Context, InputVariable, HiddenVariables.Contains(InputVariable), InputValues);
	}
	InOutInputTotal += InputValues.Num();

	ModuleObject->SetNumberField(TEXT("input_count"), InputVariables.Num());
	ModuleObject->SetNumberField(TEXT("returned_input_count"), InputValues.Num());
	ModuleObject->SetBoolField(TEXT("inputs_truncated"), InputVariables.Num() > InputValues.Num());
	ModuleObject->SetArrayField(TEXT("inputs"), InputValues);
	return ModuleObject;
}

bool NamesMatch(const FString& Filter, const FString& Candidate)
{
	return Filter.IsEmpty() || Filter.Equals(Candidate, ESearchCase::IgnoreCase);
}

/** Accumulated state of one ReadModuleInputs traversal, including what the filters actually matched. */
struct FModuleInputScan
{
	int32 ModuleTotal = 0;
	int32 InputTotal = 0;
	bool bModulesTruncated = false;
	bool bEmitterMatched = false;
	bool bStageMatched = false;
	bool bModuleMatched = false;
};

/**
 * Reads the modules of one stage into JSON, honouring the module-name filter.
 *
 * Returns false only when the module budget ran out, so the caller stops rather than reporting the
 * remaining stages as empty.
 */
bool AppendStageModuleInputs(
	UNiagaraGraph& Graph,
	const FStageRequest& Stage,
	const FStageValueContext& Context,
	const FVFXForgeNiagaraInspection::FModuleInputQuery& Query,
	FModuleInputScan& Scan,
	TArray<TSharedPtr<FJsonValue>>& OutStages)
{
	UNiagaraNodeOutput* OutputNode = Graph.FindEquivalentOutputNode(Stage.Usage, Stage.UsageId);
	if (!OutputNode)
	{
		return true;
	}
	Scan.bStageMatched = true;

	const TArray<UNiagaraNodeFunctionCall*> ModuleNodes = ReadOrderedModuleNodes(*OutputNode);

	bool bBudgetExhausted = false;
	int32 MatchedModuleCount = 0;
	TArray<TSharedPtr<FJsonValue>> ModuleValues;
	for (const UNiagaraNodeFunctionCall* ModuleNode : ModuleNodes)
	{
		if (!ModuleNode || !NamesMatch(Query.ModuleName, ModuleNode->GetFunctionName()))
		{
			continue;
		}
		++MatchedModuleCount;
		Scan.bModuleMatched = true;
		if (Scan.ModuleTotal >= Query.MaxModules)
		{
			bBudgetExhausted = true;
			break;
		}
		++Scan.ModuleTotal;
		ModuleValues.Add(MakeShared<FJsonValueObject>(
			ReadModuleWithInputs(*ModuleNode, Context, Query.MaxInputsPerModule, Scan.InputTotal)));
	}

	TSharedRef<FJsonObject> StageObject = MakeShared<FJsonObject>();
	StageObject->SetStringField(TEXT("stage"), Stage.Label);
	StageObject->SetStringField(TEXT("usage"), EnumToName(Stage.Usage));
	StageObject->SetBoolField(TEXT("stage_script_resolved"), Context.StageScript != nullptr);
	StageObject->SetNumberField(TEXT("module_count"), ModuleNodes.Num());
	StageObject->SetNumberField(TEXT("matched_module_count"), MatchedModuleCount);
	StageObject->SetNumberField(TEXT("returned_module_count"), ModuleValues.Num());
	StageObject->SetArrayField(TEXT("modules"), ModuleValues);
	OutStages.Add(MakeShared<FJsonValueObject>(StageObject));

	return !bBudgetExhausted;
}

/** The label the system stages answer to when the emitter filter is used. */
const TCHAR* SystemScopeName = TEXT("System");

/** What one ReadRendererProperties traversal accumulated, including what the filters matched. */
struct FRendererScan
{
	int32 RendererTotal = 0;
	int32 PropertyTotal = 0;
	bool bPropertiesTruncated = false;
	bool bEmitterMatched = false;
	bool bRendererMatched = false;
	bool bPropertyMatched = false;
};

/** Reports one reflected renderer property with its current value. */
TSharedRef<FJsonObject> ReadRendererProperty(
	const VFXForgeNiagaraRendererAccess::FPropertyReport& Report,
	const UNiagaraRendererProperties& Renderer)
{
	TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
	Object->SetStringField(TEXT("name"), Report.Name);
	Object->SetStringField(TEXT("type"), Report.TypeName);
	Object->SetStringField(TEXT("category"), Report.Category);
	Object->SetStringField(TEXT("cpp_type"), Report.Property->GetCPPType());
	Object->SetBoolField(TEXT("writable"), Report.bWritable);
	if (!Report.WriteRefusalReason.IsEmpty())
	{
		Object->SetStringField(TEXT("write_refusal_reason"), Report.WriteRefusalReason);
	}

	bool bSupported = false;
	Object->SetField(
		TEXT("value"),
		VFXForgeNiagaraPropertyCodec::ExportValue(*Report.Property, &Renderer, bSupported));
	Object->SetBoolField(TEXT("value_supported"), bSupported);

	VFXForgeReflectionSnapshot::FOptions RecipeOptions;
	RecipeOptions.MaxDepth = 24;
	RecipeOptions.MaxContainerEntries = 10000;
	VFXForgeReflectionSnapshot::FStats RecipeStats;
	Object->SetField(
		TEXT("recipe_value"),
		VFXForgeReflectionSnapshot::SnapshotProperty(
			*Report.Property,
			&Renderer,
			RecipeOptions,
			RecipeStats));
	Object->SetObjectField(TEXT("recipe_value_stats"), RecipeStats.ToJson());

	// Enum entries and the required asset class are reported alongside the value, because those are the two
	// cases where a caller cannot construct a valid write from the type name alone.
	if (const TSharedPtr<FJsonObject> Constraints =
		VFXForgeNiagaraPropertyCodec::DescribeConstraints(*Report.Property))
	{
		Object->SetObjectField(TEXT("constraints"), Constraints);
	}

	return Object;
}

/**
 * Reports one renderer and the properties matching the filter.
 *
 * Returns false when the per-renderer property budget ran out, so the caller reports the result as
 * truncated rather than as a renderer with fewer properties than it has.
 */
TSharedRef<FJsonObject> ReadRendererWithProperties(
	const UNiagaraRendererProperties& Renderer,
	const int32 RendererIndex,
	const FVFXForgeNiagaraInspection::FRendererQuery& Query,
	FRendererScan& Scan)
{
	TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
	Object->SetNumberField(TEXT("index"), RendererIndex);
	Object->SetStringField(TEXT("class"), Renderer.GetClass()->GetName());
#if WITH_EDITORONLY_DATA
	Object->SetStringField(TEXT("display_name"), Renderer.GetWidgetDisplayName().ToString());
#endif
	Object->SetBoolField(TEXT("enabled"), Renderer.GetIsEnabled());
	Object->SetBoolField(TEXT("active"), Renderer.GetIsActive());
	Object->SetStringField(TEXT("source_mode"), EnumToName(Renderer.GetCurrentSourceMode()));

	// Same rationale as ReadRenderer above: a null emitter instance yields the asset-time assignment.
	TArray<UMaterialInterface*> UsedMaterials;
	Renderer.GetUsedMaterials(nullptr, UsedMaterials);
	TArray<TSharedPtr<FJsonValue>> MaterialValues;
	for (const UMaterialInterface* Material : UsedMaterials)
	{
		MaterialValues.Add(MakeShared<FJsonValueString>(ObjectPathOrEmpty(Material)));
	}
	Object->SetArrayField(TEXT("resolved_materials"), MaterialValues);

	TArray<VFXForgeNiagaraRendererAccess::FPropertyReport> Reports;
	VFXForgeNiagaraRendererAccess::CollectProperties(Renderer, Reports);

	int32 MatchedCount = 0;
	TArray<TSharedPtr<FJsonValue>> PropertyValues;
	for (const VFXForgeNiagaraRendererAccess::FPropertyReport& Report : Reports)
	{
		if (!NamesMatch(Query.PropertyName, Report.Name))
		{
			continue;
		}
		++MatchedCount;
		Scan.bPropertyMatched = true;
		if (PropertyValues.Num() >= Query.MaxPropertiesPerRenderer)
		{
			Scan.bPropertiesTruncated = true;
			continue;
		}
		++Scan.PropertyTotal;
		PropertyValues.Add(MakeShared<FJsonValueObject>(ReadRendererProperty(Report, Renderer)));
	}

	Object->SetNumberField(TEXT("property_count"), Reports.Num());
	Object->SetNumberField(TEXT("matched_property_count"), MatchedCount);
	Object->SetNumberField(TEXT("returned_property_count"), PropertyValues.Num());
	Object->SetArrayField(TEXT("properties"), PropertyValues);
	return Object;
}
}

UNiagaraSystem* FVFXForgeNiagaraInspection::LoadSystem(
	const FString& AssetPath,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	if (!IsInGameThread())
	{
		OutErrorCode = TEXT("GAME_THREAD_REQUIRED");
		OutErrorMessage = TEXT("Niagara UObject access must run on the Unreal game thread.");
		return nullptr;
	}
	if (AssetPath.IsEmpty())
	{
		OutErrorCode = TEXT("INVALID_ASSET_PATH");
		OutErrorMessage = TEXT("asset_path must be a non-empty Unreal asset path.");
		return nullptr;
	}

	UObject* Asset = StaticLoadObject(UObject::StaticClass(), nullptr, *AssetPath);
	if (!Asset)
	{
		OutErrorCode = TEXT("ASSET_NOT_FOUND");
		OutErrorMessage = FString::Printf(TEXT("No asset could be loaded at %s."), *AssetPath);
		return nullptr;
	}

	UNiagaraSystem* System = Cast<UNiagaraSystem>(Asset);
	if (!System)
	{
		OutErrorCode = TEXT("ASSET_TYPE_MISMATCH");
		OutErrorMessage = FString::Printf(
			TEXT("Asset %s is %s, not UNiagaraSystem."),
			*AssetPath,
			*Asset->GetClass()->GetName());
		return nullptr;
	}

	return System;
}

bool FVFXForgeNiagaraInspection::Inspect(
	const FString& AssetPath,
	const int32 RequestedMaxEmitters,
	const int32 RequestedMaxModules,
	TSharedPtr<FJsonObject>& OutResult)
{
	FString ErrorCode;
	FString ErrorMessage;
	UNiagaraSystem* System = LoadSystem(AssetPath, ErrorCode, ErrorMessage);
	if (!System)
	{
		OutResult = MakeNiagaraInspectionError(ErrorCode, ErrorMessage);
		return false;
	}

	const int32 MaxEmitters = FMath::Clamp(RequestedMaxEmitters, 1, HardMaxEmitters);
	const int32 MaxModules = FMath::Clamp(RequestedMaxModules, 1, HardMaxModules);

	const TArray<FNiagaraEmitterHandle>& Handles = System->GetEmitterHandles();
	const int32 ReturnedHandleCount = FMath::Min(Handles.Num(), MaxEmitters);

	// Emitter objects living in the system's package fall into three groups: the instances the
	// handles point at, the ParentAtLastMerge inheritance snapshots Niagara nests inside each
	// instance, and anything left over. The first two are expected; a system whose emitters inherit
	// from a standalone NE_ asset legitimately holds two emitter objects per handle. An unattributed
	// copy is the one that signals a botched author or duplicate step, so it is reported separately
	// rather than folded into a raw count that carries no signal.
	TSet<const UObject*> HandleInstances;
	TSet<const UObject*> MergeSnapshots;
	for (const FNiagaraEmitterHandle& Handle : Handles)
	{
		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		if (!Instance.Emitter)
		{
			continue;
		}
		HandleInstances.Add(Instance.Emitter);
		if (const FVersionedNiagaraEmitterData* Data = Instance.GetEmitterData())
		{
			if (const UNiagaraEmitter* Snapshot = Data->GetParentAtLastMerge().Emitter)
			{
				MergeSnapshots.Add(Snapshot);
			}
		}
	}

	int32 ModuleCount = 0;
	bool bModulesTruncated = false;

	TArray<TSharedPtr<FJsonValue>> EmitterValues;
	EmitterValues.Reserve(ReturnedHandleCount);
	for (int32 HandleIndex = 0; HandleIndex < ReturnedHandleCount; ++HandleIndex)
	{
		const FNiagaraEmitterHandle& Handle = Handles[HandleIndex];

		TSharedRef<FJsonObject> EmitterObject = MakeShared<FJsonObject>();
		EmitterObject->SetStringField(TEXT("name"), Handle.GetName().ToString());
		EmitterObject->SetStringField(TEXT("handle_id"), Handle.GetId().ToString());
		EmitterObject->SetBoolField(TEXT("enabled"), Handle.GetIsEnabled());
		EmitterObject->SetStringField(TEXT("emitter_mode"), EnumToName(Handle.GetEmitterMode()));

		if (Handle.GetEmitterMode() == ENiagaraEmitterMode::Stateless)
		{
			UNiagaraEmitterBase* StatelessEmitter = Handle.GetEmitterBase();
			if (!StatelessEmitter)
			{
				EmitterObject->SetBoolField(TEXT("instance_resolved"), false);
				EmitterObject->SetBoolField(TEXT("stateless_recipe_complete"), false);
				EmitterValues.Add(MakeShared<FJsonValueObject>(EmitterObject));
				continue;
			}
			EmitterObject->SetBoolField(TEXT("instance_resolved"), true);
			EmitterObject->SetStringField(
				TEXT("unique_emitter_name"), StatelessEmitter->GetUniqueEmitterName());
			EmitterObject->SetStringField(TEXT("instance_path"), StatelessEmitter->GetPathName());
			SetOptionalObjectPath(
				*EmitterObject,
				TEXT("stateless_template_path"),
				ReadObjectProperty(*StatelessEmitter, TEXT("EmitterTemplate")));

			VFXForgeReflectionSnapshot::FOptions EmitterOptions;
			EmitterOptions.MaxDepth = 32;
			EmitterOptions.MaxContainerEntries = 20000;
			VFXForgeReflectionSnapshot::FStats EmitterStats;
			EmitterObject->SetObjectField(
				TEXT("stateless_emitter_properties"),
				VFXForgeReflectionSnapshot::SnapshotObject(
					*StatelessEmitter, EmitterOptions, EmitterStats));
			EmitterObject->SetObjectField(TEXT("stateless_emitter_snapshot_stats"), EmitterStats.ToJson());

			TArray<TSharedPtr<FJsonValue>> SpawnInfoValues;
			int32 SpawnInfoCount = 0;
			if (const FArrayProperty* SpawnArray =
				FindFProperty<FArrayProperty>(StatelessEmitter->GetClass(), TEXT("SpawnInfos")))
			{
				if (const FStructProperty* SpawnStruct = CastField<FStructProperty>(SpawnArray->Inner))
				{
					FScriptArrayHelper SpawnHelper(
						SpawnArray,
						SpawnArray->ContainerPtrToValuePtr<void>(StatelessEmitter));
					SpawnInfoCount = SpawnHelper.Num();
					for (int32 SpawnIndex = 0; SpawnIndex < SpawnHelper.Num(); ++SpawnIndex)
					{
						SpawnInfoValues.Add(MakeShared<FJsonValueObject>(
							ReadStatelessSpawnInfo(
								*SpawnStruct->Struct,
								SpawnHelper.GetRawPtr(SpawnIndex),
								SpawnIndex)));
					}
				}
			}
			EmitterObject->SetNumberField(TEXT("stateless_spawn_info_count"), SpawnInfoCount);
			EmitterObject->SetArrayField(TEXT("stateless_spawn_infos"), SpawnInfoValues);

			const TArray<UObject*> StatelessModules =
				ReadInstancedObjectArray(*StatelessEmitter, TEXT("Modules"));
			TArray<TSharedPtr<FJsonValue>> StatelessModuleValues;
			for (const UObject* Module : StatelessModules)
			{
				if (!Module)
				{
					continue;
				}
				if (ModuleCount >= MaxModules)
				{
					bModulesTruncated = true;
					break;
				}
				++ModuleCount;
				StatelessModuleValues.Add(MakeShared<FJsonValueObject>(ReadStatelessModule(*Module)));
			}
			EmitterObject->SetNumberField(TEXT("stateless_module_count"), StatelessModules.Num());
			EmitterObject->SetNumberField(
				TEXT("returned_stateless_module_count"), StatelessModuleValues.Num());
			EmitterObject->SetBoolField(
				TEXT("stateless_modules_truncated"),
				StatelessModuleValues.Num() < StatelessModules.Num());
			EmitterObject->SetArrayField(TEXT("stateless_modules"), StatelessModuleValues);

			TSharedRef<FJsonObject> StatelessStage = MakeShared<FJsonObject>();
			StatelessStage->SetStringField(TEXT("stage"), TEXT("StatelessSimulate"));
			StatelessStage->SetStringField(TEXT("usage"), TEXT("Stateless"));
			StatelessStage->SetNumberField(TEXT("module_count"), StatelessModules.Num());
			StatelessStage->SetNumberField(
				TEXT("returned_module_count"), StatelessModuleValues.Num());
			StatelessStage->SetArrayField(TEXT("modules"), StatelessModuleValues);
			EmitterObject->SetArrayField(
				TEXT("stages"), { MakeShared<FJsonValueObject>(StatelessStage) });

			const TArray<UObject*> StatelessRenderers =
				ReadInstancedObjectArray(*StatelessEmitter, TEXT("RendererProperties"));
			TArray<TSharedPtr<FJsonValue>> RendererValues;
			for (const UObject* RendererObject : StatelessRenderers)
			{
				if (const UNiagaraRendererProperties* Renderer =
					Cast<UNiagaraRendererProperties>(RendererObject))
				{
					RendererValues.Add(MakeShared<FJsonValueObject>(ReadRenderer(*Renderer)));
				}
			}
			EmitterObject->SetArrayField(TEXT("renderers"), RendererValues);
			EmitterObject->SetNumberField(TEXT("event_handler_count"), 0);
			EmitterObject->SetArrayField(TEXT("event_handlers"), {});
			EmitterObject->SetNumberField(TEXT("simulation_stage_count"), 0);
			EmitterObject->SetArrayField(TEXT("simulation_stages"), {});
			EmitterObject->SetArrayField(TEXT("script_compile_statuses"), {});
			EmitterObject->SetBoolField(
				TEXT("stateless_recipe_complete"),
				StatelessModuleValues.Num() == StatelessModules.Num()
				&& RendererValues.Num() == StatelessRenderers.Num()
				&& SpawnInfoValues.Num() == SpawnInfoCount);
			EmitterValues.Add(MakeShared<FJsonValueObject>(EmitterObject));
			continue;
		}

		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		if (!Instance.Emitter)
		{
			EmitterObject->SetBoolField(TEXT("instance_resolved"), false);
			EmitterValues.Add(MakeShared<FJsonValueObject>(EmitterObject));
			continue;
		}

		EmitterObject->SetBoolField(TEXT("instance_resolved"), true);
		EmitterObject->SetStringField(TEXT("unique_emitter_name"), Instance.Emitter->GetUniqueEmitterName());
		EmitterObject->SetStringField(TEXT("instance_path"), Instance.Emitter->GetPathName());

		const FVersionedNiagaraEmitterData* EmitterData = Instance.GetEmitterData();
		if (!EmitterData)
		{
			EmitterValues.Add(MakeShared<FJsonValueObject>(EmitterObject));
			continue;
		}

		EmitterObject->SetBoolField(TEXT("local_space"), EmitterData->bLocalSpace);
		EmitterObject->SetStringField(TEXT("emitter_version_guid"), Instance.Version.ToString(EGuidFormats::DigitsWithHyphens));
		EmitterObject->SetBoolField(TEXT("requires_persistent_ids"), EmitterData->bRequiresPersistentIDs);
		EmitterObject->SetBoolField(TEXT("determinism"), EmitterData->bDeterminism);
		EmitterObject->SetNumberField(TEXT("random_seed"), EmitterData->RandomSeed);
		EmitterObject->SetStringField(TEXT("sim_target"), EnumToName(EmitterData->SimTarget));
		EmitterObject->SetStringField(TEXT("interpolated_spawn_mode"), EnumToName(EmitterData->InterpolatedSpawnMode));
		EmitterObject->SetStringField(TEXT("calculate_bounds_mode"), EnumToName(EmitterData->CalculateBoundsMode));
		SetOptionalObjectPath(*EmitterObject, TEXT("parent_path"), EmitterData->GetParent().Emitter);
		SetOptionalObjectPath(
			*EmitterObject,
			TEXT("parent_at_last_merge_path"),
			EmitterData->GetParentAtLastMerge().Emitter);

		TArray<TSharedPtr<FJsonValue>> EmitterCompileStatuses;
		for (const FStageRequest& Stage : BuildEmitterStages(*EmitterData))
		{
			EmitterCompileStatuses.Add(MakeShared<FJsonValueObject>(
				ReadScriptCompileStatus(Stage.Label, EmitterData->GetScript(Stage.Usage, Stage.UsageId))));
		}
		EmitterObject->SetArrayField(TEXT("script_compile_statuses"), EmitterCompileStatuses);

		TArray<TSharedPtr<FJsonValue>> RendererValues;
		for (const UNiagaraRendererProperties* Renderer : EmitterData->GetRenderers())
		{
			if (Renderer)
			{
				RendererValues.Add(MakeShared<FJsonValueObject>(ReadRenderer(*Renderer)));
			}
		}
		EmitterObject->SetArrayField(TEXT("renderers"), RendererValues);

		TArray<TSharedPtr<FJsonValue>> EventHandlerValues;
		TArray<TSharedPtr<FJsonValue>> GeneratorValues;
		for (const auto& Generator : EmitterData->UpdateScriptProps.EventGenerators)
		{
			auto Row = MakeShared<FJsonObject>(); Row->SetStringField(TEXT("event_name"), Generator.ID.ToString());
			TArray<TSharedPtr<FJsonValue>> Fields;
			for (const auto& Variable : Generator.DataSetCompiledData.Variables)
			{
				auto Field = MakeShared<FJsonObject>(); Field->SetStringField(TEXT("name"), Variable.GetName().ToString());
				Field->SetStringField(TEXT("type"), Variable.GetType().GetName()); Fields.Add(MakeShared<FJsonValueObject>(Field));
			}
			Row->SetArrayField(TEXT("fields"), Fields); GeneratorValues.Add(MakeShared<FJsonValueObject>(Row));
		}
		EmitterObject->SetArrayField(TEXT("cached_update_event_generators"), GeneratorValues);
		const TArray<FNiagaraEventScriptProperties>& EventHandlers = EmitterData->GetEventHandlers();
		for (int32 EventIndex = 0; EventIndex < EventHandlers.Num(); ++EventIndex)
		{
			const FNiagaraEventScriptProperties& Event = EventHandlers[EventIndex];
			TSharedRef<FJsonObject> EventObject = MakeShared<FJsonObject>();
			EventObject->SetNumberField(TEXT("index"), EventIndex);
			EventObject->SetStringField(TEXT("usage_id"), Event.Script ? Event.Script->GetUsageId().ToString() : FString());
			EventObject->SetStringField(TEXT("source_emitter_id"), Event.SourceEmitterID.ToString());
			FString SourceEmitterName = TEXT("self");
			if (Event.SourceEmitterID.IsValid())
			{
				SourceEmitterName = TEXT("unresolved");
				for (const FNiagaraEmitterHandle& SourceHandle : Handles)
				{
					if (SourceHandle.GetId() == Event.SourceEmitterID)
					{
						SourceEmitterName = SourceHandle.GetName().ToString();
						break;
					}
				}
			}
			EventObject->SetStringField(TEXT("source_emitter"), SourceEmitterName);
			EventObject->SetStringField(TEXT("source_event"), Event.SourceEventName.ToString());
			EventObject->SetStringField(TEXT("execution_mode"), EnumToName(Event.ExecutionMode));
			EventObject->SetNumberField(TEXT("spawn_min"), Event.MinSpawnNumber);
			EventObject->SetNumberField(TEXT("spawn_max"), Event.SpawnNumber);
			EventObject->SetBoolField(TEXT("random_spawn_number"), Event.bRandomSpawnNumber);
			EventObject->SetNumberField(TEXT("max_events_per_frame"), Event.MaxEventsPerFrame);
			VFXForgeReflectionSnapshot::FOptions EventOptions;
			EventOptions.MaxDepth = 24;
			VFXForgeReflectionSnapshot::FStats EventStats;
			EventObject->SetObjectField(
				TEXT("recipe_properties"),
				VFXForgeReflectionSnapshot::SnapshotStruct(
					*FNiagaraEventScriptProperties::StaticStruct(), &Event, EventOptions, EventStats));
			EventObject->SetObjectField(TEXT("recipe_snapshot_stats"), EventStats.ToJson());
			EventHandlerValues.Add(MakeShared<FJsonValueObject>(EventObject));
		}
		EmitterObject->SetNumberField(TEXT("event_handler_count"), EventHandlers.Num());
		EmitterObject->SetArrayField(TEXT("event_handlers"), EventHandlerValues);

		TArray<TSharedPtr<FJsonValue>> SimulationStageValues;
		const TArray<UNiagaraSimulationStageBase*>& SimulationStages = EmitterData->GetSimulationStages();
		for (int32 SimulationIndex = 0; SimulationIndex < SimulationStages.Num(); ++SimulationIndex)
		{
			const UNiagaraSimulationStageBase* Stage = SimulationStages[SimulationIndex];
			if (!Stage)
			{
				continue;
			}
			TSharedRef<FJsonObject> StageObject = MakeShared<FJsonObject>();
			StageObject->SetNumberField(TEXT("index"), SimulationIndex);
			StageObject->SetStringField(TEXT("stage_name"), Stage->SimulationStageName.ToString());
			StageObject->SetStringField(TEXT("usage_id"), Stage->Script ? Stage->Script->GetUsageId().ToString() : FString());
			StageObject->SetBoolField(TEXT("enabled"), Stage->bEnabled != 0);
			VFXForgeReflectionSnapshot::FOptions StageOptions;
			StageOptions.MaxDepth = 24;
			VFXForgeReflectionSnapshot::FStats StageStats;
			StageObject->SetObjectField(
				TEXT("recipe_properties"),
				VFXForgeReflectionSnapshot::SnapshotObject(*Stage, StageOptions, StageStats));
			StageObject->SetObjectField(TEXT("recipe_snapshot_stats"), StageStats.ToJson());
			if (const UNiagaraSimulationStageGeneric* Generic = Cast<UNiagaraSimulationStageGeneric>(Stage))
			{
				StageObject->SetStringField(TEXT("iteration_source"), EnumToName(Generic->IterationSource));
				const TCHAR* ExecuteBehaviorName = TEXT("Unknown");
				switch (Generic->ExecuteBehavior)
				{
				case ENiagaraSimStageExecuteBehavior::Always: ExecuteBehaviorName = TEXT("Always"); break;
				case ENiagaraSimStageExecuteBehavior::OnSimulationReset: ExecuteBehaviorName = TEXT("OnSimulationReset"); break;
				case ENiagaraSimStageExecuteBehavior::NotOnSimulationReset: ExecuteBehaviorName = TEXT("NotOnSimulationReset"); break;
				default: break;
				}
				StageObject->SetStringField(TEXT("execute_behavior"), ExecuteBehaviorName);
				const TConstArrayView<uint8> IterationBytes = Generic->NumIterations.GetDefaultValueArray();
				if (IterationBytes.Num() == sizeof(int32))
				{
					int32 Iterations = 0;
					FMemory::Memcpy(&Iterations, IterationBytes.GetData(), sizeof(int32));
					StageObject->SetNumberField(TEXT("num_iterations"), Iterations);
				}
				else
				{
					StageObject->SetField(TEXT("num_iterations"), MakeShared<FJsonValueNull>());
				}
				StageObject->SetStringField(TEXT("data_interface_parameter"), Generic->DataInterface.BoundVariable.GetName().ToString());
				StageObject->SetStringField(TEXT("data_interface_type"), Generic->DataInterface.BoundVariable.GetType().GetName());
			}
			SimulationStageValues.Add(MakeShared<FJsonValueObject>(StageObject));
		}
		EmitterObject->SetNumberField(TEXT("simulation_stage_count"), SimulationStages.Num());
		EmitterObject->SetArrayField(TEXT("simulation_stages"), SimulationStageValues);

		TArray<TSharedPtr<FJsonValue>> StageValues;
		if (UNiagaraGraph* EmitterGraph = GetGraphForSource(EmitterData->GraphSource))
		{
			for (const FStageRequest& Stage : BuildEmitterStages(*EmitterData))
			{
				if (!AppendStageModules(*EmitterGraph, Stage, MaxModules, ModuleCount, StageValues))
				{
					bModulesTruncated = true;
					break;
				}
			}
		}
		else
		{
			EmitterObject->SetBoolField(TEXT("graph_unavailable"), true);
		}
		EmitterObject->SetArrayField(TEXT("stages"), StageValues);

		EmitterValues.Add(MakeShared<FJsonValueObject>(EmitterObject));
	}

	// System spawn and update stacks live in the system's own graph, not in any emitter's.
	TArray<TSharedPtr<FJsonValue>> SystemStageValues;
	if (UNiagaraScript* SystemSpawnScript = System->GetSystemSpawnScript())
	{
		if (UNiagaraGraph* SystemGraph = GetGraphForSource(SystemSpawnScript->GetLatestSource()))
		{
			const TArray<FStageRequest> SystemStages =
			{
				{ TEXT("SystemSpawn"), ENiagaraScriptUsage::SystemSpawnScript, FGuid() },
				{ TEXT("SystemUpdate"), ENiagaraScriptUsage::SystemUpdateScript, FGuid() },
			};
			for (const FStageRequest& Stage : SystemStages)
			{
				if (!AppendStageModules(*SystemGraph, Stage, MaxModules, ModuleCount, SystemStageValues))
				{
					bModulesTruncated = true;
					break;
				}
			}
		}
	}

	TArray<TSharedPtr<FJsonValue>> ParameterValues;
	for (const FNiagaraVariableBase& Variable : System->GetExposedParameters().ReadParameterVariables())
	{
		TSharedRef<FJsonObject> ParameterObject = MakeShared<FJsonObject>();
		ParameterObject->SetStringField(TEXT("name"), Variable.GetName().ToString());
		ParameterObject->SetStringField(TEXT("type"), Variable.GetType().GetName());
		bool bDefaultSupported = false;
		ParameterObject->SetField(TEXT("default_value"), VFXForgeNiagaraValueCodec::ReadAssetDefault(System->GetExposedParameters(), Variable, bDefaultSupported));
		ParameterObject->SetBoolField(TEXT("default_value_supported"), bDefaultSupported);
		ParameterObject->SetStringField(TEXT("value_scope"), TEXT("asset_default; component/Blueprint/runtime overrides not evaluated"));
		ParameterValues.Add(MakeShared<FJsonValueObject>(ParameterObject));
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), System->GetPathName());
	OutResult->SetStringField(TEXT("asset_name"), System->GetName());
	OutResult->SetBoolField(TEXT("system_fixed_bounds_enabled"), System->bFixedBounds);
	OutResult->SetStringField(TEXT("system_fixed_bounds"), System->GetFixedBounds().ToString());
	OutResult->SetBoolField(TEXT("compile_outstanding"), System->HasOutstandingCompilationRequests());
	SetOptionalObjectPath(*OutResult, TEXT("effect_type_path"), System->GetEffectType());
	OutResult->SetNumberField(TEXT("emitter_handle_count"), Handles.Num());
	OutResult->SetNumberField(TEXT("returned_emitter_count"), EmitterValues.Num());
	OutResult->SetNumberField(TEXT("max_emitters"), MaxEmitters);
	OutResult->SetNumberField(TEXT("hard_max_emitters"), HardMaxEmitters);
	OutResult->SetBoolField(TEXT("emitters_truncated"), Handles.Num() > ReturnedHandleCount);
	OutResult->SetArrayField(TEXT("emitters"), EmitterValues);
	OutResult->SetArrayField(TEXT("system_stages"), SystemStageValues);
	OutResult->SetNumberField(TEXT("returned_module_total"), ModuleCount);
	OutResult->SetNumberField(TEXT("max_modules"), MaxModules);
	OutResult->SetNumberField(TEXT("hard_max_modules"), HardMaxModules);
	OutResult->SetBoolField(TEXT("modules_truncated"), bModulesTruncated);
	OutResult->SetNumberField(TEXT("exposed_parameter_count"), ParameterValues.Num());
	OutResult->SetArrayField(TEXT("exposed_parameters"), ParameterValues);

	TArray<TSharedPtr<FJsonValue>> SystemCompileStatuses;
	SystemCompileStatuses.Add(MakeShared<FJsonValueObject>(
		ReadScriptCompileStatus(TEXT("SystemSpawn"), System->GetSystemSpawnScript())));
	SystemCompileStatuses.Add(MakeShared<FJsonValueObject>(
		ReadScriptCompileStatus(TEXT("SystemUpdate"), System->GetSystemUpdateScript())));
	OutResult->SetArrayField(TEXT("system_script_compile_statuses"), SystemCompileStatuses);

	// Overview-graph node counts caught a real defect before: a system can hold correct emitter
	// handles while its editor overview graph is missing the matching nodes, which opens as an empty
	// System Overview even though the emitters are there.
	const UNiagaraSystemEditorData* EditorData = Cast<UNiagaraSystemEditorData>(System->GetEditorData());
	OutResult->SetBoolField(TEXT("has_editor_data"), EditorData != nullptr);
	int32 OverviewSystemNodes = 0;
	TArray<TSharedPtr<FJsonValue>> UnresolvedOverviewGuids;
	TSet<FGuid> HandleIds;
	for (const FNiagaraEmitterHandle& Handle : Handles)
	{
		HandleIds.Add(Handle.GetId());
	}
	int32 OverviewEmitterNodes = 0;
	bool bHasOverviewGraph = false;
	if (EditorData)
	{
		if (const UEdGraph* OverviewGraph = EditorData->GetSystemOverviewGraph())
		{
			bHasOverviewGraph = true;
			for (const UEdGraphNode* Node : OverviewGraph->Nodes)
			{
				const UNiagaraOverviewNode* OverviewNode = Cast<UNiagaraOverviewNode>(Node);
				if (!OverviewNode)
				{
					continue;
				}
				// The system node carries no emitter handle guid; every other node is an emitter node.
				const FGuid HandleGuid = OverviewNode->GetEmitterHandleGuid();
				if (!HandleGuid.IsValid())
				{
					++OverviewSystemNodes;
					continue;
				}
				++OverviewEmitterNodes;
				if (!HandleIds.Contains(HandleGuid))
				{
					UnresolvedOverviewGuids.Add(MakeShared<FJsonValueString>(HandleGuid.ToString()));
				}
			}
		}
	}
	OutResult->SetBoolField(TEXT("has_overview_graph"), bHasOverviewGraph);
	OutResult->SetNumberField(TEXT("overview_system_nodes"), OverviewSystemNodes);
	OutResult->SetNumberField(TEXT("overview_emitter_nodes"), OverviewEmitterNodes);
	OutResult->SetArrayField(TEXT("overview_nodes_without_handle"), UnresolvedOverviewGuids);

	TArray<TSharedPtr<FJsonValue>> UnattributedEmitterPaths;
	int32 OwnedEmitterCount = 0;
	TArray<UObject*> PackageContents;
	GetObjectsWithOuter(System->GetOutermost(), PackageContents, EGetObjectsFlags::IncludeNestedObjects);
	for (const UObject* Object : PackageContents)
	{
		if (!Object || !Object->IsA<UNiagaraEmitter>())
		{
			continue;
		}
		++OwnedEmitterCount;
		if (!HandleInstances.Contains(Object) && !MergeSnapshots.Contains(Object))
		{
			UnattributedEmitterPaths.Add(MakeShared<FJsonValueString>(Object->GetPathName()));
		}
	}
	OutResult->SetNumberField(TEXT("owned_emitter_object_count"), OwnedEmitterCount);
	OutResult->SetNumberField(TEXT("handle_instance_emitter_count"), HandleInstances.Num());
	OutResult->SetNumberField(TEXT("merge_snapshot_emitter_count"), MergeSnapshots.Num());
	OutResult->SetArrayField(TEXT("unattributed_emitter_paths"), UnattributedEmitterPaths);

	return true;
}

bool FVFXForgeNiagaraInspection::ReadModuleInputs(
	const FModuleInputQuery& Query,
	TSharedPtr<FJsonObject>& OutResult)
{
	FString ErrorCode;
	FString ErrorMessage;
	UNiagaraSystem* System = LoadSystem(Query.AssetPath, ErrorCode, ErrorMessage);
	if (!System)
	{
		OutResult = MakeNiagaraInspectionError(ErrorCode, ErrorMessage);
		return false;
	}

	FModuleInputQuery Clamped = Query;
	const FStackVisibility Visibility = ReadStackVisibility(System);
	Clamped.MaxModules = FMath::Clamp(Query.MaxModules, 1, HardMaxModules);
	Clamped.MaxInputsPerModule = FMath::Clamp(Query.MaxInputsPerModule, 1, HardMaxInputsPerModule);
	Clamped.MaxSourceDepth = FMath::Clamp(Query.MaxSourceDepth, 1, HardMaxSourceDepth);
	Clamped.MaxSourceNodesPerInput =
		FMath::Clamp(Query.MaxSourceNodesPerInput, 1, HardMaxSourceNodesPerInput);

	FModuleInputScan Scan;

	TArray<TSharedPtr<FJsonValue>> EmitterValues;
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		UNiagaraEmitterBase* StatelessEmitter =
			Handle.GetEmitterMode() == ENiagaraEmitterMode::Stateless
				? Handle.GetEmitterBase()
				: nullptr;
		const FString HandleName = Handle.GetName().ToString();
		const FString UniqueName = StatelessEmitter
			? StatelessEmitter->GetUniqueEmitterName()
			: (Instance.Emitter ? Instance.Emitter->GetUniqueEmitterName() : FString());

		// Either name identifies an emitter: the handle name is what the stack shows, the unique name is
		// what rapid iteration constants are keyed by, and a renamed emitter has two different ones.
		if (!NamesMatch(Clamped.EmitterName, HandleName)
			&& !(!UniqueName.IsEmpty() && NamesMatch(Clamped.EmitterName, UniqueName)))
		{
			continue;
		}
		Scan.bEmitterMatched = true;

		TSharedRef<FJsonObject> EmitterObject = MakeShared<FJsonObject>();
		EmitterObject->SetStringField(TEXT("name"), HandleName);
		EmitterObject->SetStringField(TEXT("unique_emitter_name"), UniqueName);
		EmitterObject->SetBoolField(TEXT("enabled"), Handle.GetIsEnabled());
		EmitterObject->SetStringField(TEXT("emitter_mode"), EnumToName(Handle.GetEmitterMode()));

		if (StatelessEmitter)
		{
			EmitterObject->SetBoolField(TEXT("instance_resolved"), true);
			TArray<TSharedPtr<FJsonValue>> StageValues;
			if (NamesMatch(Clamped.StageLabel, TEXT("StatelessSimulate")))
			{
				Scan.bStageMatched = true;
				const TArray<UObject*> Modules =
					ReadInstancedObjectArray(*StatelessEmitter, TEXT("Modules"));
				TArray<TSharedPtr<FJsonValue>> ModuleValues;
				int32 MatchedModuleCount = 0;
				for (const UObject* Module : Modules)
				{
					if (!Module)
					{
						continue;
					}
					const FString ModuleName = Module->GetClass()->GetDisplayNameText().ToString();
					if (!NamesMatch(Clamped.ModuleName, ModuleName)
						&& !NamesMatch(Clamped.ModuleName, Module->GetClass()->GetName()))
					{
						continue;
					}
					++MatchedModuleCount;
					Scan.bModuleMatched = true;
					if (Scan.ModuleTotal >= Clamped.MaxModules)
					{
						Scan.bModulesTruncated = true;
						break;
					}
					++Scan.ModuleTotal;
					ModuleValues.Add(MakeShared<FJsonValueObject>(
						ReadStatelessModuleWithInputs(
							*Module, Clamped.MaxInputsPerModule, Scan.InputTotal)));
				}
				TSharedRef<FJsonObject> Stage = MakeShared<FJsonObject>();
				Stage->SetStringField(TEXT("stage"), TEXT("StatelessSimulate"));
				Stage->SetStringField(TEXT("usage"), TEXT("Stateless"));
				Stage->SetBoolField(TEXT("stage_script_resolved"), false);
				Stage->SetNumberField(TEXT("module_count"), Modules.Num());
				Stage->SetNumberField(TEXT("matched_module_count"), MatchedModuleCount);
				Stage->SetNumberField(TEXT("returned_module_count"), ModuleValues.Num());
				Stage->SetArrayField(TEXT("modules"), ModuleValues);
				StageValues.Add(MakeShared<FJsonValueObject>(Stage));
			}
			EmitterObject->SetArrayField(TEXT("stages"), StageValues);
			EmitterValues.Add(MakeShared<FJsonValueObject>(EmitterObject));
			continue;
		}

		const FVersionedNiagaraEmitterData* EmitterData = Instance.Emitter ? Instance.GetEmitterData() : nullptr;
		UNiagaraGraph* EmitterGraph = EmitterData ? GetGraphForSource(EmitterData->GraphSource) : nullptr;
		if (!EmitterGraph)
		{
			EmitterObject->SetBoolField(TEXT("graph_unavailable"), true);
			EmitterObject->SetArrayField(TEXT("stages"), TArray<TSharedPtr<FJsonValue>>());
			EmitterValues.Add(MakeShared<FJsonValueObject>(EmitterObject));
			continue;
		}

		TArray<TSharedPtr<FJsonValue>> StageValues;
		for (const FStageRequest& Stage : BuildEmitterStages(*EmitterData))
		{
			if (!NamesMatch(Clamped.StageLabel, Stage.Label))
			{
				continue;
			}

			FStageValueContext Context;
			Context.StageScript = EmitterData->GetScript(Stage.Usage, Stage.UsageId);
			Context.Visibility = &Visibility;
        Context.bResolutionMetadata = Query.bResolutionMetadata;
			Context.Resolver = FCompileConstantResolver(Instance, Stage.Usage);
			Context.EmitterUniqueName = UniqueName;
			Context.Usage = Stage.Usage;
			Context.MaxSourceDepth = Clamped.MaxSourceDepth;
			Context.MaxSourceNodesPerInput = Clamped.MaxSourceNodesPerInput;

			if (!AppendStageModuleInputs(*EmitterGraph, Stage, Context, Clamped, Scan, StageValues))
			{
				Scan.bModulesTruncated = true;
				break;
			}
		}
		EmitterObject->SetArrayField(TEXT("stages"), StageValues);
		EmitterValues.Add(MakeShared<FJsonValueObject>(EmitterObject));

		if (Scan.bModulesTruncated)
		{
			break;
		}
	}

	// The system spawn and update stacks are addressed as the emitter named "System".
	TArray<TSharedPtr<FJsonValue>> SystemStageValues;
	if (!Scan.bModulesTruncated && NamesMatch(Clamped.EmitterName, SystemScopeName))
	{
		if (UNiagaraScript* SystemSpawnScript = System->GetSystemSpawnScript())
		{
			if (UNiagaraGraph* SystemGraph = GetGraphForSource(SystemSpawnScript->GetLatestSource()))
			{
				Scan.bEmitterMatched = true;
				const TArray<FStageRequest> SystemStages =
				{
					{ TEXT("SystemSpawn"), ENiagaraScriptUsage::SystemSpawnScript, FGuid() },
					{ TEXT("SystemUpdate"), ENiagaraScriptUsage::SystemUpdateScript, FGuid() },
				};
				for (const FStageRequest& Stage : SystemStages)
				{
					if (!NamesMatch(Clamped.StageLabel, Stage.Label))
					{
						continue;
					}

					FStageValueContext Context;
					Context.StageScript = Stage.Usage == ENiagaraScriptUsage::SystemSpawnScript
						? SystemSpawnScript
						: System->GetSystemUpdateScript();
					Context.Resolver = FCompileConstantResolver(System, Stage.Usage);
					Context.Visibility = &Visibility;
        Context.bResolutionMetadata = Query.bResolutionMetadata;
					Context.Usage = Stage.Usage;
					Context.MaxSourceDepth = Clamped.MaxSourceDepth;
					Context.MaxSourceNodesPerInput = Clamped.MaxSourceNodesPerInput;

					if (!AppendStageModuleInputs(*SystemGraph, Stage, Context, Clamped, Scan, SystemStageValues))
					{
						Scan.bModulesTruncated = true;
						break;
					}
				}
			}
		}
	}

	// A filter that matched nothing is an error, not an empty result: a mistyped emitter or module name
	// would otherwise look identical to a module that genuinely has no inputs, which is exactly the
	// wrong thing to hand an agent that is about to edit a value.
	if (!Clamped.EmitterName.IsEmpty() && !Scan.bEmitterMatched)
	{
		OutResult = MakeNiagaraInspectionError(
			TEXT("EMITTER_NOT_FOUND"),
			FString::Printf(
				TEXT("No emitter named %s in %s. Use the handle name, the unique emitter name, or System ")
				TEXT("for the system stages."),
				*Clamped.EmitterName,
				*System->GetPathName()));
		return false;
	}
	if (!Clamped.StageLabel.IsEmpty() && !Scan.bStageMatched)
	{
		OutResult = MakeNiagaraInspectionError(
			TEXT("STAGE_NOT_FOUND"),
			FString::Printf(
				TEXT("No stage named %s was found. Stage labels match inspect_niagara_system, ")
				TEXT("e.g. EmitterSpawn, EmitterUpdate, ParticleSpawn, ParticleUpdate, SystemSpawn, ")
				TEXT("SystemUpdate."),
				*Clamped.StageLabel));
		return false;
	}
	if (!Clamped.ModuleName.IsEmpty() && !Scan.bModuleMatched)
	{
		OutResult = MakeNiagaraInspectionError(
			TEXT("MODULE_NOT_FOUND"),
			FString::Printf(
				TEXT("No module named %s was found in the stages searched. Module names match the ")
				TEXT("function_name reported by inspect_niagara_system."),
				*Clamped.ModuleName));
		return false;
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), System->GetPathName());
	OutResult->SetStringField(TEXT("asset_name"), System->GetName());
	OutResult->SetBoolField(TEXT("compile_outstanding"), System->HasOutstandingCompilationRequests());
	OutResult->SetStringField(TEXT("emitter_filter"), Clamped.EmitterName);
	OutResult->SetStringField(TEXT("stage_filter"), Clamped.StageLabel);
	OutResult->SetStringField(TEXT("module_filter"), Clamped.ModuleName);
	OutResult->SetArrayField(TEXT("emitters"), EmitterValues);
	OutResult->SetArrayField(TEXT("system_stages"), SystemStageValues);
	OutResult->SetNumberField(TEXT("returned_module_total"), Scan.ModuleTotal);
	OutResult->SetNumberField(TEXT("returned_input_total"), Scan.InputTotal);
	OutResult->SetNumberField(TEXT("max_modules"), Clamped.MaxModules);
	OutResult->SetNumberField(TEXT("hard_max_modules"), HardMaxModules);
	OutResult->SetBoolField(TEXT("modules_truncated"), Scan.bModulesTruncated);
	OutResult->SetNumberField(TEXT("max_inputs_per_module"), Clamped.MaxInputsPerModule);
	OutResult->SetNumberField(TEXT("hard_max_inputs_per_module"), HardMaxInputsPerModule);
	OutResult->SetNumberField(TEXT("max_source_depth"), Clamped.MaxSourceDepth);
	OutResult->SetNumberField(TEXT("hard_max_source_depth"), HardMaxSourceDepth);
	OutResult->SetNumberField(TEXT("max_source_nodes_per_input"), Clamped.MaxSourceNodesPerInput);
	OutResult->SetNumberField(TEXT("hard_max_source_nodes_per_input"), HardMaxSourceNodesPerInput);
    OutResult->SetBoolField(TEXT("live_stack_available"), Visibility.HasLiveModel);
    OutResult->SetBoolField(TEXT("live_stack_traversal_complete"), Visibility.Complete);

	return true;
}

bool FVFXForgeNiagaraInspection::ReadRendererProperties(
	const FRendererQuery& Query,
	TSharedPtr<FJsonObject>& OutResult)
{
	FString ErrorCode;
	FString ErrorMessage;
	UNiagaraSystem* System = LoadSystem(Query.AssetPath, ErrorCode, ErrorMessage);
	if (!System)
	{
		OutResult = MakeNiagaraInspectionError(ErrorCode, ErrorMessage);
		return false;
	}

	FRendererQuery Clamped = Query;
	Clamped.MaxPropertiesPerRenderer =
		FMath::Clamp(Query.MaxPropertiesPerRenderer, 1, HardMaxPropertiesPerRenderer);

	FRendererScan Scan;

	TArray<TSharedPtr<FJsonValue>> EmitterValues;
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		UNiagaraEmitterBase* StatelessEmitter =
			Handle.GetEmitterMode() == ENiagaraEmitterMode::Stateless
				? Handle.GetEmitterBase()
				: nullptr;
		const FString HandleName = Handle.GetName().ToString();
		const FString UniqueName = StatelessEmitter
			? StatelessEmitter->GetUniqueEmitterName()
			: (Instance.Emitter ? Instance.Emitter->GetUniqueEmitterName() : FString());

		if (!NamesMatch(Clamped.EmitterName, HandleName)
			&& !(!UniqueName.IsEmpty() && NamesMatch(Clamped.EmitterName, UniqueName)))
		{
			continue;
		}
		Scan.bEmitterMatched = true;

		TSharedRef<FJsonObject> EmitterObject = MakeShared<FJsonObject>();
		EmitterObject->SetStringField(TEXT("name"), HandleName);
		EmitterObject->SetStringField(TEXT("unique_emitter_name"), UniqueName);
		EmitterObject->SetBoolField(TEXT("enabled"), Handle.GetIsEnabled());
		EmitterObject->SetStringField(TEXT("emitter_mode"), EnumToName(Handle.GetEmitterMode()));

		const FVersionedNiagaraEmitterData* EmitterData = Instance.Emitter ? Instance.GetEmitterData() : nullptr;
		TArray<UNiagaraRendererProperties*> StatelessRenderers;
		if (StatelessEmitter)
		{
			for (UObject* Renderer :
				ReadInstancedObjectArray(*StatelessEmitter, TEXT("RendererProperties")))
			{
				StatelessRenderers.Add(Cast<UNiagaraRendererProperties>(Renderer));
			}
		}
		const TArray<UNiagaraRendererProperties*>* Renderers = StatelessEmitter
			? &StatelessRenderers
			: (EmitterData ? &EmitterData->GetRenderers() : nullptr);
		if (!Renderers)
		{
			EmitterObject->SetBoolField(TEXT("instance_resolved"), false);
			EmitterObject->SetArrayField(TEXT("renderers"), TArray<TSharedPtr<FJsonValue>>());
			EmitterValues.Add(MakeShared<FJsonValueObject>(EmitterObject));
			continue;
		}
		EmitterObject->SetBoolField(TEXT("instance_resolved"), true);

		TArray<TSharedPtr<FJsonValue>> RendererValues;
		for (int32 Index = 0; Index < Renderers->Num(); ++Index)
		{
			// The index is the address: renderers have no name, and the index reported here is the one
			// set_niagara_renderer_property takes. Null entries still consume an index, because skipping
			// one would shift every later renderer's address and send an edit to the wrong one.
			if (Clamped.RendererIndex != INDEX_NONE && Clamped.RendererIndex != Index)
			{
				continue;
			}
			const UNiagaraRendererProperties* Renderer = (*Renderers)[Index];
			if (!Renderer)
			{
				continue;
			}
			Scan.bRendererMatched = true;
			++Scan.RendererTotal;
			RendererValues.Add(MakeShared<FJsonValueObject>(
				ReadRendererWithProperties(*Renderer, Index, Clamped, Scan)));
		}

		EmitterObject->SetNumberField(TEXT("renderer_count"), Renderers->Num());
		EmitterObject->SetArrayField(TEXT("renderers"), RendererValues);
		EmitterValues.Add(MakeShared<FJsonValueObject>(EmitterObject));
	}

	// A filter that matched nothing is an error, for the same reason it is in ReadModuleInputs: an empty
	// result would read as "this renderer has no such property" when the truth is a mistyped name.
	if (!Clamped.EmitterName.IsEmpty() && !Scan.bEmitterMatched)
	{
		OutResult = MakeNiagaraInspectionError(
			TEXT("EMITTER_NOT_FOUND"),
			FString::Printf(
				TEXT("No emitter named %s in %s. Use the handle name or the unique emitter name; renderers ")
				TEXT("belong to emitters, so there is no System scope here."),
				*Clamped.EmitterName,
				*System->GetPathName()));
		return false;
	}
	if (Clamped.RendererIndex != INDEX_NONE && !Scan.bRendererMatched)
	{
		OutResult = MakeNiagaraInspectionError(
			TEXT("RENDERER_NOT_FOUND"),
			FString::Printf(
				TEXT("No renderer at index %d on the emitters searched. Renderer indices are reported by ")
				TEXT("this tool and by inspect_niagara_system, counted from 0 within each emitter."),
				Clamped.RendererIndex));
		return false;
	}
	if (!Clamped.PropertyName.IsEmpty() && !Scan.bPropertyMatched)
	{
		OutResult = MakeNiagaraInspectionError(
			TEXT("PROPERTY_NOT_FOUND"),
			FString::Printf(
				TEXT("No renderer property named %s was found. Property names are the reflected field names ")
				TEXT("this tool reports, e.g. SubImageSize, Alignment, SortOrderHint."),
				*Clamped.PropertyName));
		return false;
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), System->GetPathName());
	OutResult->SetStringField(TEXT("asset_name"), System->GetName());
	OutResult->SetStringField(TEXT("emitter_filter"), Clamped.EmitterName);
	OutResult->SetNumberField(TEXT("renderer_index_filter"), Clamped.RendererIndex);
	OutResult->SetStringField(TEXT("property_filter"), Clamped.PropertyName);
	OutResult->SetArrayField(TEXT("emitters"), EmitterValues);
	OutResult->SetNumberField(TEXT("returned_renderer_total"), Scan.RendererTotal);
	OutResult->SetNumberField(TEXT("returned_property_total"), Scan.PropertyTotal);
	OutResult->SetNumberField(TEXT("max_properties_per_renderer"), Clamped.MaxPropertiesPerRenderer);
	OutResult->SetNumberField(TEXT("hard_max_properties_per_renderer"), HardMaxPropertiesPerRenderer);
	OutResult->SetBoolField(TEXT("properties_truncated"), Scan.bPropertiesTruncated);

	return true;
}

bool FVFXForgeNiagaraInspection::InspectScriptGraph(
	const FString& ScriptPath,
	const int32 RequestedMaxNodes,
	const int32 RequestedMaxPinsPerNode,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = MakeNiagaraInspectionError(
			TEXT("GAME_THREAD_REQUIRED"),
			TEXT("Niagara script graph inspection must run on the Unreal game thread."));
		return false;
	}
	if (ScriptPath.IsEmpty())
	{
		OutResult = MakeNiagaraInspectionError(TEXT("INVALID_SCRIPT_PATH"), TEXT("script_path is required."));
		return false;
	}

	UNiagaraScript* Script = LoadObject<UNiagaraScript>(nullptr, *ScriptPath);
	if (!Script)
	{
		OutResult = MakeNiagaraInspectionError(
			TEXT("SCRIPT_NOT_FOUND"),
			FString::Printf(TEXT("Could not load UNiagaraScript at %s."), *ScriptPath));
		return false;
	}
	UNiagaraGraph* Graph = GetGraphForSource(Script->GetLatestSource());
	if (!Graph)
	{
		OutResult = MakeNiagaraInspectionError(
			TEXT("SCRIPT_GRAPH_UNAVAILABLE"),
			FString::Printf(TEXT("Niagara script %s has no editable graph source."), *Script->GetPathName()));
		return false;
	}

	const int32 MaxNodes = FMath::Clamp(RequestedMaxNodes, 1, HardMaxScriptNodes);
	const int32 MaxPinsPerNode =
		FMath::Clamp(RequestedMaxPinsPerNode, 1, HardMaxPinsPerNode);
	const int32 ReturnedNodeCount = FMath::Min(Graph->Nodes.Num(), MaxNodes);
	int32 ReturnedPinTotal = 0;
	int32 CustomHlslNodeCount = 0;
	TSet<FString> CalledScripts;
	FString FingerprintSource;
	TArray<TSharedPtr<FJsonValue>> Nodes;
	Nodes.Reserve(ReturnedNodeCount);

	for (int32 NodeIndex = 0; NodeIndex < ReturnedNodeCount; ++NodeIndex)
	{
		const UEdGraphNode* Node = Graph->Nodes[NodeIndex];
		if (!Node)
		{
			continue;
		}
		TSharedRef<FJsonObject> NodeObject = MakeShared<FJsonObject>();
		NodeObject->SetNumberField(TEXT("index"), NodeIndex);
		NodeObject->SetStringField(TEXT("node_guid"), Node->NodeGuid.ToString());
		NodeObject->SetStringField(TEXT("class"), Node->GetClass()->GetName());
		NodeObject->SetStringField(TEXT("title"), Node->GetNodeTitle(ENodeTitleType::ListView).ToString());
		NodeObject->SetNumberField(TEXT("editor_x"), Node->NodePosX);
		NodeObject->SetNumberField(TEXT("editor_y"), Node->NodePosY);
		NodeObject->SetStringField(TEXT("comment"), Node->NodeComment);
		NodeObject->SetBoolField(TEXT("comment_bubble_visible"), Node->bCommentBubbleVisible);
		if (const UNiagaraNode* NiagaraNode = Cast<UNiagaraNode>(Node))
		{
			NodeObject->SetBoolField(TEXT("enabled"), NiagaraNode->IsNodeEnabled());
		}
		if (const UNiagaraNodeFunctionCall* Function = Cast<UNiagaraNodeFunctionCall>(Node))
		{
			NodeObject->SetStringField(TEXT("function_name"), Function->GetFunctionName());
			if (Function->FunctionScript)
			{
				const FString CalledPath = Function->FunctionScript->GetPathName();
				NodeObject->SetStringField(TEXT("function_script_path"), CalledPath);
				CalledScripts.Add(CalledPath);
			}
		}
		if (const UNiagaraNodeCustomHlsl* CustomHlsl = Cast<UNiagaraNodeCustomHlsl>(Node))
		{
			++CustomHlslNodeCount;
			FString Code;
			if (const FStrProperty* HlslProperty = CastField<FStrProperty>(
				CustomHlsl->GetClass()->FindPropertyByName(TEXT("CustomHlsl"))))
			{
				Code = HlslProperty->GetPropertyValue_InContainer(CustomHlsl);
			}
			NodeObject->SetStringField(TEXT("custom_hlsl"), Code);
			NodeObject->SetStringField(TEXT("custom_hlsl_md5"), FMD5::HashAnsiString(*Code));
			NodeObject->SetStringField(TEXT("script_usage"), EnumToName(CustomHlsl->ScriptUsage));
		}
		if (const UNiagaraNodeInput* InputNode = Cast<UNiagaraNodeInput>(Node))
		{
			NodeObject->SetStringField(TEXT("input_variable_name"), InputNode->Input.GetName().ToString());
			NodeObject->SetStringField(TEXT("input_variable_type"), InputNode->Input.GetType().GetName());
			if (const UNiagaraDataInterface* DataInterface =
				VFXForgeNiagaraStackAccess::FindInputNodeDataInterface(*InputNode))
			{
				NodeObject->SetObjectField(TEXT("data_interface"), DescribeDataInterface(*DataInterface));
			}
		}
		if (const UNiagaraNodeOutput* OutputNode = Cast<UNiagaraNodeOutput>(Node))
		{
			NodeObject->SetStringField(TEXT("output_usage"), EnumToName(OutputNode->GetUsage()));
			NodeObject->SetStringField(TEXT("output_usage_id"), OutputNode->GetUsageId().ToString());
		}

		const int32 ReturnedPins = FMath::Min(Node->Pins.Num(), MaxPinsPerNode);
		TArray<TSharedPtr<FJsonValue>> Pins;
		Pins.Reserve(ReturnedPins);
		for (int32 PinIndex = 0; PinIndex < ReturnedPins; ++PinIndex)
		{
			const UEdGraphPin* Pin = Node->Pins[PinIndex];
			if (!Pin)
			{
				continue;
			}
			TSharedRef<FJsonObject> PinObject = MakeShared<FJsonObject>();
			PinObject->SetNumberField(TEXT("index"), PinIndex);
			PinObject->SetStringField(TEXT("pin_id"), Pin->PinId.ToString());
			PinObject->SetStringField(TEXT("name"), Pin->PinName.ToString());
			PinObject->SetStringField(TEXT("friendly_name"), Pin->PinFriendlyName.ToString());
			PinObject->SetStringField(TEXT("direction"), Pin->Direction == EGPD_Input ? TEXT("input") : TEXT("output"));
			const FNiagaraTypeDefinition PinType = UEdGraphSchema_Niagara::PinToTypeDefinition(Pin);
			PinObject->SetStringField(TEXT("niagara_type"), PinType.IsValid() ? PinType.GetName() : FString());
			PinObject->SetStringField(TEXT("default_value"), Pin->DefaultValue);
			PinObject->SetStringField(TEXT("default_text_value"), Pin->DefaultTextValue.ToString());
			PinObject->SetStringField(TEXT("default_object_path"), ObjectPathOrEmpty(Pin->DefaultObject));
			PinObject->SetBoolField(TEXT("orphaned"), Pin->bOrphanedPin);
			PinObject->SetBoolField(TEXT("hidden"), Pin->bHidden);

			TArray<TSharedPtr<FJsonValue>> Links;
			for (const UEdGraphPin* LinkedPin : Pin->LinkedTo)
			{
				if (!LinkedPin || !LinkedPin->GetOwningNode())
				{
					continue;
				}
				TSharedRef<FJsonObject> Link = MakeShared<FJsonObject>();
				Link->SetStringField(TEXT("node_guid"), LinkedPin->GetOwningNode()->NodeGuid.ToString());
				Link->SetStringField(TEXT("pin_id"), LinkedPin->PinId.ToString());
				Link->SetStringField(TEXT("pin_name"), LinkedPin->PinName.ToString());
				Links.Add(MakeShared<FJsonValueObject>(Link));
			}
			PinObject->SetArrayField(TEXT("links"), Links);
			Pins.Add(MakeShared<FJsonValueObject>(PinObject));
			FingerprintSource += Node->NodeGuid.ToString() + TEXT("|") + Pin->PinId.ToString()
				+ TEXT("|") + Pin->PinName.ToString() + TEXT("|") + Pin->DefaultValue + TEXT(";");
		}
		ReturnedPinTotal += Pins.Num();
		NodeObject->SetNumberField(TEXT("pin_count"), Node->Pins.Num());
		NodeObject->SetNumberField(TEXT("returned_pin_count"), Pins.Num());
		NodeObject->SetBoolField(TEXT("pins_truncated"), Node->Pins.Num() > ReturnedPins);
		NodeObject->SetArrayField(TEXT("pins"), Pins);
		Nodes.Add(MakeShared<FJsonValueObject>(NodeObject));
		FingerprintSource += Node->NodeGuid.ToString() + TEXT("|") + Node->GetClass()->GetName() + TEXT("\n");
	}

	TArray<FString> SortedCalledScripts = CalledScripts.Array();
	SortedCalledScripts.Sort();
	TArray<TSharedPtr<FJsonValue>> CalledScriptValues;
	for (const FString& CalledPath : SortedCalledScripts)
	{
		CalledScriptValues.Add(MakeShared<FJsonValueString>(CalledPath));
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("script_path"), Script->GetPathName());
	OutResult->SetStringField(TEXT("script_name"), Script->GetName());
	OutResult->SetStringField(TEXT("usage"), EnumToName(Script->GetUsage()));
	OutResult->SetStringField(TEXT("usage_id"), Script->GetUsageId().ToString());
	OutResult->SetStringField(TEXT("last_compile_status"), EnumToName(Script->GetLastCompileStatus()));
	OutResult->SetBoolField(TEXT("vm_executable_valid"), Script->GetVMExecutableData().IsValid());
	OutResult->SetStringField(TEXT("graph_fingerprint_md5"), FMD5::HashAnsiString(*FingerprintSource));
	OutResult->SetNumberField(TEXT("node_count"), Graph->Nodes.Num());
	OutResult->SetNumberField(TEXT("returned_node_count"), Nodes.Num());
	OutResult->SetNumberField(TEXT("returned_pin_total"), ReturnedPinTotal);
	OutResult->SetNumberField(TEXT("custom_hlsl_node_count"), CustomHlslNodeCount);
	OutResult->SetNumberField(TEXT("max_nodes"), MaxNodes);
	OutResult->SetNumberField(TEXT("max_pins_per_node"), MaxPinsPerNode);
	OutResult->SetBoolField(TEXT("nodes_truncated"), Graph->Nodes.Num() > ReturnedNodeCount);
	OutResult->SetArrayField(TEXT("called_scripts"), CalledScriptValues);
	OutResult->SetArrayField(TEXT("nodes"), Nodes);
	return true;
}
