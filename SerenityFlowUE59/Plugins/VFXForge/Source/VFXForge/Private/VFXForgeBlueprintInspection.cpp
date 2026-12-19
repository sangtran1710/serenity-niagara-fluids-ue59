#include "VFXForgeBlueprintGraphOperations.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/Blueprint.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "EdGraph/EdGraph.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Modules/ModuleManager.h"

namespace
{
constexpr int32 ListLimit = 256;
FString ObjectPath(const UObject* Object) { return Object ? Object->GetPathName() : FString(); }
TSharedRef<FJsonObject> TypeJson(const FEdGraphPinType& Type)
{
	TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetStringField(TEXT("category"), Type.PinCategory.ToString());
	Json->SetStringField(TEXT("sub_category"), Type.PinSubCategory.ToString());
	Json->SetStringField(TEXT("type_object_path"), ObjectPath(Type.PinSubCategoryObject.Get()));
	Json->SetStringField(TEXT("container"), Type.ContainerType == EPinContainerType::Array ? TEXT("array") : Type.ContainerType == EPinContainerType::Set ? TEXT("set") : Type.ContainerType == EPinContainerType::Map ? TEXT("map") : TEXT("none"));
	Json->SetBoolField(TEXT("is_reference"), Type.bIsReference);
	Json->SetBoolField(TEXT("is_const"), Type.bIsConst);
	Json->SetStringField(TEXT("map_value_category"), Type.PinValueType.TerminalCategory.ToString());
	Json->SetStringField(TEXT("map_value_sub_category"), Type.PinValueType.TerminalSubCategory.ToString());
	Json->SetStringField(TEXT("map_value_object_path"), ObjectPath(Type.PinValueType.TerminalSubCategoryObject.Get()));
	return Json;
}

} // namespace

bool VFXForgeBlueprintGraphOperations::InspectCachedDefaults(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), false);
	const TArray<TSharedPtr<FJsonValue>>* Names = nullptr;
	FString AssetPath;
	if (!Input.IsValid() || !Input->HasTypedField<EJson::String>(TEXT("asset_path")) || !Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty()
		|| !Input->TryGetArrayField(TEXT("property_names"), Names) || !Names || Names->Num() == 0 || Names->Num() > 64)
	{
		OutResult->SetStringField(TEXT("error_code"), TEXT("INVALID_ARGUMENT"));
		return false;
	}
	TSet<FName> UniqueNames;
	for (const auto& Name : *Names)
	{
		if (!Name.IsValid() || Name->Type != EJson::String || Name->AsString().IsEmpty() || Name->AsString().Len() >= NAME_SIZE)
		{
			OutResult->SetStringField(TEXT("error_code"), TEXT("INVALID_ARGUMENT"));
			return false;
		}
		const FName PropertyName(*Name->AsString());
		if (UniqueNames.Contains(PropertyName)) { OutResult->SetStringField(TEXT("error_code"), TEXT("INVALID_ARGUMENT")); return false; }
		UniqueNames.Add(PropertyName);
	}
	if (!IsInGameThread()) { OutResult->SetStringField(TEXT("error_code"), TEXT("GAME_THREAD_REQUIRED")); return false; }
	UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, *AssetPath);
	if (!Blueprint) { OutResult->SetStringField(TEXT("error_code"), TEXT("BLUEPRINT_NOT_FOUND")); return false; }
	UClass* Class = Blueprint->GeneratedClass;
	// Never call the default overload: it can construct the CDO.
	const UObject* CDO = Class ? Class->GetDefaultObject(false) : nullptr;
	OutResult->SetStringField(TEXT("asset_path"), Blueprint->GetPathName());
	OutResult->SetStringField(TEXT("generated_class_path"), ObjectPath(Class));
	OutResult->SetStringField(TEXT("cdo_path"), ObjectPath(CDO));
	OutResult->SetStringField(TEXT("value_source"), TEXT("existing_generated_class_cdo_not_runtime_instance"));
	OutResult->SetNumberField(TEXT("compile_status_value"), static_cast<int32>(Blueprint->Status));
	OutResult->SetBoolField(TEXT("fresh_compile_verified"), false);
	OutResult->SetBoolField(TEXT("explicit_cdo_creation_requested"), false);
	OutResult->SetBoolField(TEXT("read_only"), true);
	if (!CDO) { OutResult->SetStringField(TEXT("error_code"), Class ? TEXT("CACHED_CDO_UNAVAILABLE") : TEXT("GENERATED_CLASS_UNAVAILABLE")); return false; }
	const bool bDirtyBefore = Blueprint->GetOutermost()->IsDirty();
	TArray<TSharedPtr<FJsonValue>> Values;
	bool bComplete = true;
	for (const auto& Name : *Names)
	{
		TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), Name->AsString());
		const FProperty* Property = FindFProperty<FProperty>(Class, *Name->AsString());
		FString Value;
		bool bSupported = Property && Property->ArrayDim == 1;
		if (Property)
		{
			Json->SetStringField(TEXT("declaring_owner_path"), Property->GetOwnerStruct()->GetPathName());
			Json->SetStringField(TEXT("cpp_type"), Property->GetCPPType());
			const void* Address = Property->ContainerPtrToValuePtr<void>(CDO);
			if (!bSupported) {}
			else if (const FBoolProperty* Bool = CastField<FBoolProperty>(Property)) Value = Bool->GetPropertyValue(Address) ? TEXT("true") : TEXT("false");
			else if (const FNumericProperty* Number = CastField<FNumericProperty>(Property)) Value = Number->GetNumericPropertyValueToString(Address);
			else if (const FEnumProperty* Enum = CastField<FEnumProperty>(Property)) Value = Enum->GetUnderlyingProperty()->GetNumericPropertyValueToString(Address);
			else if (const FNameProperty* Named = CastField<FNameProperty>(Property)) Value = Named->GetPropertyValue(Address).ToString();
			else if (const FStrProperty* String = CastField<FStrProperty>(Property)) Value = String->GetPropertyValue(Address).Left(4097);
			else bSupported = false;
		}
		Json->SetStringField(TEXT("status"), !Property ? TEXT("property_not_found") : bSupported ? TEXT("available") : TEXT("unsupported_type"));
		Json->SetBoolField(TEXT("value_truncated"), bSupported && Value.Len() > 4096);
		if (bSupported) Json->SetStringField(TEXT("value_text"), Value.Left(4096));
		bComplete &= bSupported && Value.Len() <= 4096;
		Values.Add(MakeShared<FJsonValueObject>(Json));
	}
	OutResult->SetArrayField(TEXT("properties"), Values);
	OutResult->SetBoolField(TEXT("all_requested_values_available"), bComplete);
	OutResult->SetBoolField(TEXT("package_dirty_before"), bDirtyBefore);
	OutResult->SetBoolField(TEXT("package_dirty_after"), Blueprint->GetOutermost()->IsDirty());
	OutResult->SetBoolField(TEXT("success"), true);
	return true;
}

bool VFXForgeBlueprintGraphOperations::InspectDependencies(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	// Reuse the structure reader's asset/thread validation and loading semantics.
	if (!InspectBlueprint(Input, OutResult)) return false;
	UBlueprint* Blueprint = FindObject<UBlueprint>(nullptr, *OutResult->GetStringField(TEXT("asset_path")));
	if (!Blueprint) { OutResult->SetBoolField(TEXT("success"), false); OutResult->SetStringField(TEXT("error_code"), TEXT("BLUEPRINT_NOT_FOUND")); return false; }
	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	TArray<FAssetDependency> Dependencies;
	const bool bOnDiskAssetIndexed = Registry.GetAssetByObjectPath(FSoftObjectPath(Blueprint->GetPathName()), true).IsValid();
	const bool bQuerySucceeded = bOnDiskAssetIndexed && Registry.GetDependencies(FAssetIdentifier(Blueprint->GetOutermost()->GetFName()), Dependencies, UE::AssetRegistry::EDependencyCategory::Package);
	Dependencies.Sort([](const FAssetDependency& A, const FAssetDependency& B) { return A.AssetId.ToString() == B.AssetId.ToString() ? static_cast<uint32>(A.Properties) < static_cast<uint32>(B.Properties) : A.AssetId.ToString() < B.AssetId.ToString(); });
	TArray<TSharedPtr<FJsonValue>> Values;
	for (const FAssetDependency& Dependency : Dependencies)
	{
		if (Values.Num() >= ListLimit) break;
		TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("identifier"), Dependency.AssetId.ToString());
		Json->SetNumberField(TEXT("native_property_flags"), static_cast<uint32>(Dependency.Properties));
		Values.Add(MakeShared<FJsonValueObject>(Json));
	}
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetBoolField(TEXT("read_only"), true);
	OutResult->SetStringField(TEXT("asset_path"), Blueprint->GetPathName());
	OutResult->SetStringField(TEXT("package_path"), Blueprint->GetOutermost()->GetName());
	OutResult->SetStringField(TEXT("source"), TEXT("asset_registry_cached_on_disk_direct_package_dependencies"));
	OutResult->SetStringField(TEXT("captured_utc"), FDateTime::UtcNow().ToIso8601());
	OutResult->SetBoolField(TEXT("registry_loading"), Registry.IsLoadingAssets());
	OutResult->SetBoolField(TEXT("query_succeeded"), bQuerySucceeded);
	OutResult->SetBoolField(TEXT("on_disk_asset_indexed"), bOnDiskAssetIndexed);
	OutResult->SetStringField(TEXT("status"), !bOnDiskAssetIndexed ? TEXT("not_indexed_on_disk") : Registry.IsLoadingAssets() ? TEXT("registry_loading") : bQuerySucceeded ? TEXT("available") : TEXT("not_available"));
	OutResult->SetBoolField(TEXT("includes_unsaved_edits"), false);
	OutResult->SetBoolField(TEXT("package_dirty"), Blueprint->GetOutermost()->IsDirty());
	OutResult->SetBoolField(TEXT("truncated"), Dependencies.Num() > ListLimit);
	OutResult->SetNumberField(TEXT("total_matches"), Dependencies.Num());
	OutResult->SetArrayField(TEXT("dependencies"), Values);
	return true;
}
namespace
{
TSharedRef<FJsonObject> VariableJson(const FBPVariableDescription& Variable)
{
	TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetStringField(TEXT("name"), Variable.VarName.ToString());
	Json->SetStringField(TEXT("guid"), Variable.VarGuid.ToString(EGuidFormats::DigitsWithHyphens));
	Json->SetStringField(TEXT("category"), Variable.Category.ToString());
	Json->SetStringField(TEXT("declared_default"), Variable.DefaultValue);
	Json->SetObjectField(TEXT("type"), TypeJson(Variable.VarType));
	return Json;
}
}

bool VFXForgeBlueprintGraphOperations::InspectBlueprint(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), false);
	FString AssetPath;
	if (!Input.IsValid() || !Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty())
	{
		OutResult->SetStringField(TEXT("error_code"), TEXT("INVALID_ARGUMENT"));
		return false;
	}
	if (!IsInGameThread())
	{
		OutResult->SetStringField(TEXT("error_code"), TEXT("GAME_THREAD_REQUIRED"));
		return false;
	}
	bool bIncludeInherited = false;
	if (Input->HasField(TEXT("include_inherited_blueprint_variables")) && (!Input->HasTypedField<EJson::Boolean>(TEXT("include_inherited_blueprint_variables")) || !Input->TryGetBoolField(TEXT("include_inherited_blueprint_variables"), bIncludeInherited)))
	{
		OutResult->SetStringField(TEXT("error_code"), TEXT("INVALID_ARGUMENT"));
		return false;
	}
	UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, *AssetPath);
	if (!Blueprint)
	{
		OutResult->SetStringField(TEXT("error_code"), TEXT("BLUEPRINT_NOT_FOUND"));
		return false;
	}
	const bool bDirtyBefore = Blueprint->GetOutermost()->IsDirty();
	OutResult->SetStringField(TEXT("asset_path"), Blueprint->GetPathName());
	OutResult->SetStringField(TEXT("parent_class_path"), ObjectPath(Blueprint->ParentClass));
	OutResult->SetStringField(TEXT("generated_class_path"), ObjectPath(Blueprint->GeneratedClass));
	OutResult->SetStringField(TEXT("skeleton_class_path"), ObjectPath(Blueprint->SkeletonGeneratedClass));
	OutResult->SetNumberField(TEXT("compile_status_value"), static_cast<int32>(Blueprint->Status));
	OutResult->SetBoolField(TEXT("read_only"), true);
	OutResult->SetBoolField(TEXT("inherited_members_expanded"), false);
	OutResult->SetBoolField(TEXT("runtime_components_expanded"), false);
	TArray<TSharedPtr<FJsonValue>> Variables, Graphs, Interfaces, Components;
	for (const FBPVariableDescription& Variable : Blueprint->NewVariables)
	{
		if (Variables.Num() >= ListLimit) break;
		TSharedRef<FJsonObject> Json = VariableJson(Variable);
		Variables.Add(MakeShared<FJsonValueObject>(Json));
	}
	TArray<TSharedPtr<FJsonValue>> InheritedVariables, Ancestors;
	bool bInheritedTruncated = false, bAncestryTruncated = false;
	if (bIncludeInherited)
	{
		constexpr int32 AncestryLimit = 64;
		TSet<const UClass*> Visited;
		const UClass* Parent = Blueprint->ParentClass;
		while (Parent && Ancestors.Num() < AncestryLimit && !Visited.Contains(Parent))
		{
			Visited.Add(Parent);
			const UBlueprint* Owner = UBlueprint::GetBlueprintFromClass(Parent);
			TSharedRef<FJsonObject> Ancestor = MakeShared<FJsonObject>();
			Ancestor->SetStringField(TEXT("class_path"), ObjectPath(Parent));
			Ancestor->SetStringField(TEXT("blueprint_path"), ObjectPath(Owner));
			Ancestors.Add(MakeShared<FJsonValueObject>(Ancestor));
			if (Owner) for (const FBPVariableDescription& Variable : Owner->NewVariables)
			{
				if (InheritedVariables.Num() >= ListLimit) { bInheritedTruncated = true; break; }
				TSharedRef<FJsonObject> Json = VariableJson(Variable);
				Json->SetStringField(TEXT("declaring_blueprint_path"), Owner->GetPathName());
				Json->SetStringField(TEXT("declaring_class_path"), Parent->GetPathName());
				Json->SetStringField(TEXT("value_source"), TEXT("ancestor_declaration_not_effective_default"));
				InheritedVariables.Add(MakeShared<FJsonValueObject>(Json));
			}
			Parent = Parent->GetSuperClass();
		}
		bAncestryTruncated = Parent != nullptr;
	}
	OutResult->SetArrayField(TEXT("inherited_blueprint_variables"), InheritedVariables);
	OutResult->SetArrayField(TEXT("ancestor_classes"), Ancestors);
	OutResult->SetBoolField(TEXT("inherited_blueprint_variables_requested"), bIncludeInherited);
	OutResult->SetBoolField(TEXT("inherited_blueprint_variables_truncated"), bInheritedTruncated);
	OutResult->SetBoolField(TEXT("ancestry_truncated"), bAncestryTruncated);
	OutResult->SetBoolField(TEXT("native_members_expanded"), false);
	OutResult->SetBoolField(TEXT("effective_defaults_evaluated"), false);
	TArray<UEdGraph*> AllGraphs;
	Blueprint->GetAllGraphs(AllGraphs);
	for (UEdGraph* Graph : AllGraphs)
	{
		if (Graphs.Num() >= ListLimit) break;
		if (!Graph) continue;
		TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), Graph->GetName());
		Json->SetStringField(TEXT("path"), Graph->GetPathName());
		Json->SetStringField(TEXT("guid"), Graph->GraphGuid.ToString(EGuidFormats::DigitsWithHyphens));
		Json->SetStringField(TEXT("kind"), Blueprint->FunctionGraphs.Contains(Graph) ? TEXT("function") : Blueprint->MacroGraphs.Contains(Graph) ? TEXT("macro") : Blueprint->UbergraphPages.Contains(Graph) ? TEXT("event") : TEXT("other"));
		Json->SetNumberField(TEXT("node_count"), Graph->Nodes.Num());
		Graphs.Add(MakeShared<FJsonValueObject>(Json));
	}
	for (const FBPInterfaceDescription& Interface : Blueprint->ImplementedInterfaces)
	{
		if (Interfaces.Num() >= ListLimit) break;
		Interfaces.Add(MakeShared<FJsonValueString>(ObjectPath(Interface.Interface)));
	}
	const TArray<USCS_Node*> LocalNodes = Blueprint->SimpleConstructionScript ? Blueprint->SimpleConstructionScript->GetAllNodes() : TArray<USCS_Node*>();
	for (USCS_Node* Node : LocalNodes)
	{
		if (Components.Num() >= ListLimit) break;
		if (!Node) continue;
		TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("variable_name"), Node->GetVariableName().ToString());
		Json->SetStringField(TEXT("class_path"), ObjectPath(Node->ComponentClass));
		TArray<TSharedPtr<FJsonValue>> Children;
		for (USCS_Node* Child : Node->GetChildNodes())
		{
			if (Children.Num() >= ListLimit) break;
			if (Child) Children.Add(MakeShared<FJsonValueString>(Child->GetVariableName().ToString()));
		}
		Json->SetArrayField(TEXT("local_children"), Children);
		Json->SetBoolField(TEXT("children_truncated"), Node->GetChildNodes().Num() > ListLimit);
		Components.Add(MakeShared<FJsonValueObject>(Json));
	}
	OutResult->SetArrayField(TEXT("variables"), Variables);
	OutResult->SetArrayField(TEXT("graphs"), Graphs);
	OutResult->SetArrayField(TEXT("declared_interfaces"), Interfaces);
	OutResult->SetArrayField(TEXT("local_components"), Components);
	OutResult->SetNumberField(TEXT("list_limit"), ListLimit);
	OutResult->SetBoolField(TEXT("variables_truncated"), Blueprint->NewVariables.Num() > ListLimit);
	OutResult->SetBoolField(TEXT("graphs_truncated"), AllGraphs.Num() > ListLimit);
	OutResult->SetBoolField(TEXT("interfaces_truncated"), Blueprint->ImplementedInterfaces.Num() > ListLimit);
	OutResult->SetBoolField(TEXT("components_truncated"), LocalNodes.Num() > ListLimit);
	OutResult->SetBoolField(TEXT("package_dirty_before"), bDirtyBefore);
	OutResult->SetBoolField(TEXT("package_dirty_after"), Blueprint->GetOutermost()->IsDirty());
	OutResult->SetBoolField(TEXT("success"), true);
	return true;
}
