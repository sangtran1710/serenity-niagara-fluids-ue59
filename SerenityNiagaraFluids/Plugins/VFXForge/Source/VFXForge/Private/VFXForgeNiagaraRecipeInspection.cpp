#include "VFXForgeNiagaraRecipeInspection.h"

#include "VFXForgeMaterialInspection.h"
#include "VFXForgeMaterialInstanceOperations.h"
#include "VFXForgeNiagaraInspection.h"
#include "VFXForgeNiagaraStackAccess.h"
#include "VFXForgeReflectionSnapshot.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetIdentifier.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialFunctionInterface.h"
#include "Materials/MaterialInstance.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialInterface.h"
#include "Misc/EngineVersion.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "Modules/ModuleManager.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterBase.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraRendererProperties.h"
#include "NiagaraScript.h"
#include "NiagaraSystem.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/UnrealType.h"

namespace
{
TSharedRef<FJsonObject> RecipeError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), false);
	Result->SetStringField(TEXT("error_code"), Code);
	Result->SetStringField(TEXT("error_message"), Message);
	return Result;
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

void CollectModuleScripts(
	UNiagaraGraph& Graph,
	const TArray<VFXForgeNiagaraStackAccess::FStageRequest>& Stages,
	TSet<UNiagaraScript*>& OutScripts)
{
	for (const VFXForgeNiagaraStackAccess::FStageRequest& Stage : Stages)
	{
		UNiagaraNodeOutput* Output = Graph.FindEquivalentOutputNode(Stage.Usage, Stage.UsageId);
		if (!Output)
		{
			continue;
		}
		for (UNiagaraNodeFunctionCall* Module : VFXForgeNiagaraStackAccess::ReadOrderedModuleNodes(*Output))
		{
			if (Module && Module->FunctionScript)
			{
				OutScripts.Add(Module->FunctionScript);
			}
		}
	}
}

TSharedRef<FJsonObject> MaterialRecipe(UMaterialInterface& Interface)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("asset_path"), Interface.GetPathName());
	Result->SetStringField(TEXT("class"), Interface.GetClass()->GetName());

	VFXForgeReflectionSnapshot::FOptions Options;
	Options.bEditableOnly = true;
	Options.MaxDepth = 24;
	Options.MaxContainerEntries = 10000;
	VFXForgeReflectionSnapshot::FStats Stats;
	Result->SetObjectField(
		TEXT("interface_properties"),
		VFXForgeReflectionSnapshot::SnapshotObject(Interface, Options, Stats));

	TArray<TSharedPtr<FJsonValue>> ParentChain;
	TSet<const UMaterialInterface*> Seen;
	const UMaterialInterface* Current = &Interface;
	while (Current && !Seen.Contains(Current))
	{
		Seen.Add(Current);
		TSharedRef<FJsonObject> Link = MakeShared<FJsonObject>();
		Link->SetStringField(TEXT("asset_path"), Current->GetPathName());
		Link->SetStringField(TEXT("class"), Current->GetClass()->GetName());
		ParentChain.Add(MakeShared<FJsonValueObject>(Link));
		const UMaterialInstance* Instance = Cast<UMaterialInstance>(Current);
		Current = Instance ? Instance->Parent : nullptr;
	}
	Result->SetArrayField(TEXT("parent_chain"), ParentChain);

	if (UMaterialInstanceConstant* Constant = Cast<UMaterialInstanceConstant>(&Interface))
	{
		TSharedPtr<FJsonObject> ExplicitOverrides;
		FVFXForgeMaterialInstanceOperations::Inspect(Constant->GetPathName(), ExplicitOverrides);
		if (ExplicitOverrides.IsValid())
		{
			Result->SetObjectField(TEXT("explicit_instance_overrides"), ExplicitOverrides.ToSharedRef());
		}
	}

	if (UMaterial* BaseMaterial = Interface.GetMaterial())
	{
		TSharedPtr<FJsonObject> Graph;
		FVFXForgeMaterialInspection::Inspect(
			BaseMaterial->GetPathName(),
			FVFXForgeMaterialInspection::HardMaxNodes,
			Graph);
		if (Graph.IsValid())
		{
			Result->SetObjectField(TEXT("base_material_graph"), Graph.ToSharedRef());
		}

		TArray<UMaterialFunctionInterface*> Functions;
		BaseMaterial->GetDependentFunctions(Functions);
		Functions.Sort([](const UMaterialFunctionInterface& A, const UMaterialFunctionInterface& B)
		{
			return A.GetPathName() < B.GetPathName();
		});
		TArray<TSharedPtr<FJsonValue>> FunctionValues;
		for (const UMaterialFunctionInterface* Function : Functions)
		{
			if (Function)
			{
				FunctionValues.Add(MakeShared<FJsonValueString>(Function->GetPathName()));
			}
		}
		Result->SetArrayField(TEXT("dependent_material_functions"), FunctionValues);
	}
	Result->SetObjectField(TEXT("snapshot_stats"), Stats.ToJson());
	return Result;
}

TSharedRef<FJsonObject> DependencyRecipe(
	const FName RootPackage,
	const int32 MaxDependencies,
	bool& bOutTruncated)
{
	IAssetRegistry& Registry =
		FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	TArray<FName> Queue;
	TMap<FName, int32> Depths;
	TSet<FName> Visited;
	Queue.Add(RootPackage);
	Depths.Add(RootPackage, 0);
	int32 Cursor = 0;
	bOutTruncated = false;
	TArray<TSharedPtr<FJsonValue>> Packages;

	while (Cursor < Queue.Num())
	{
		const FName Package = Queue[Cursor++];
		if (Visited.Contains(Package))
		{
			continue;
		}
		if (Visited.Num() >= MaxDependencies)
		{
			bOutTruncated = true;
			break;
		}
		Visited.Add(Package);

		TSharedRef<FJsonObject> PackageObject = MakeShared<FJsonObject>();
		PackageObject->SetStringField(TEXT("package_name"), Package.ToString());
		PackageObject->SetNumberField(TEXT("depth"), Depths.FindRef(Package));
		TArray<FAssetData> Assets;
		Registry.GetAssetsByPackageName(Package, Assets);
		Assets.Sort([](const FAssetData& A, const FAssetData& B)
		{
			return A.GetObjectPathString() < B.GetObjectPathString();
		});
		TArray<TSharedPtr<FJsonValue>> AssetValues;
		for (const FAssetData& Asset : Assets)
		{
			TSharedRef<FJsonObject> AssetObject = MakeShared<FJsonObject>();
			AssetObject->SetStringField(TEXT("object_path"), Asset.GetObjectPathString());
			AssetObject->SetStringField(TEXT("class_path"), Asset.AssetClassPath.ToString());
			AssetValues.Add(MakeShared<FJsonValueObject>(AssetObject));
		}
		PackageObject->SetArrayField(TEXT("assets"), AssetValues);

		TArray<FAssetDependency> Dependencies;
		Registry.GetDependencies(
			FAssetIdentifier(Package),
			Dependencies,
			UE::AssetRegistry::EDependencyCategory::Package,
			UE::AssetRegistry::FDependencyQuery(UE::AssetRegistry::EDependencyQuery::NoRequirements));
		Dependencies.Sort([](const FAssetDependency& A, const FAssetDependency& B)
		{
			return A.LexicalLess(B);
		});
		TArray<TSharedPtr<FJsonValue>> DependencyValues;
		for (const FAssetDependency& Dependency : Dependencies)
		{
			const FName DependencyPackage = Dependency.AssetId.PackageName;
			if (DependencyPackage.IsNone())
			{
				continue;
			}
			TSharedRef<FJsonObject> DependencyObject = MakeShared<FJsonObject>();
			DependencyObject->SetStringField(TEXT("package_name"), DependencyPackage.ToString());
			DependencyObject->SetBoolField(
				TEXT("hard"),
				EnumHasAnyFlags(
					Dependency.Properties,
					UE::AssetRegistry::EDependencyProperty::Hard));
			DependencyValues.Add(MakeShared<FJsonValueObject>(DependencyObject));
			if (!Visited.Contains(DependencyPackage) && !Depths.Contains(DependencyPackage))
			{
				Depths.Add(DependencyPackage, Depths.FindRef(Package) + 1);
				Queue.Add(DependencyPackage);
			}
		}
		PackageObject->SetArrayField(TEXT("dependencies"), DependencyValues);
		Packages.Add(MakeShared<FJsonValueObject>(PackageObject));
	}

	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("root_package"), RootPackage.ToString());
	Result->SetNumberField(TEXT("package_count"), Packages.Num());
	Result->SetNumberField(TEXT("max_packages"), MaxDependencies);
	Result->SetBoolField(TEXT("truncated"), bOutTruncated);
	Result->SetArrayField(TEXT("packages"), Packages);
	return Result;
}
} // namespace

bool FVFXForgeNiagaraRecipeInspection::ExportRecipe(
	const FString& AssetPath,
	const bool bIncludeEngineScriptGraphs,
	const int32 RequestedMaxDependencies,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = RecipeError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Recipe export must run on the Unreal game thread."));
		return false;
	}

	FString ErrorCode;
	FString ErrorMessage;
	UNiagaraSystem* System = FVFXForgeNiagaraInspection::LoadSystem(AssetPath, ErrorCode, ErrorMessage);
	if (!System)
	{
		OutResult = RecipeError(ErrorCode, ErrorMessage);
		return false;
	}
	const bool bWasDirty = System->GetOutermost()->IsDirty();

	TSharedRef<FJsonObject> Recipe = MakeShared<FJsonObject>();
	Recipe->SetNumberField(TEXT("recipe_schema_version"), 2);
	Recipe->SetStringField(TEXT("generated_utc"), FDateTime::UtcNow().ToIso8601());
	Recipe->SetStringField(TEXT("engine_version"), FEngineVersion::Current().ToString());
	Recipe->SetBoolField(TEXT("read_only"), true);
	Recipe->SetStringField(TEXT("asset_path"), System->GetPathName());
	Recipe->SetStringField(TEXT("asset_name"), System->GetName());

	TSharedPtr<FJsonObject> Structure;
	FVFXForgeNiagaraInspection::Inspect(
		System->GetPathName(),
		FVFXForgeNiagaraInspection::HardMaxEmitters,
		FVFXForgeNiagaraInspection::HardMaxModules,
		Structure);
	Recipe->SetObjectField(TEXT("system_structure"), Structure.ToSharedRef());

	FVFXForgeNiagaraInspection::FModuleInputQuery InputQuery;
	InputQuery.AssetPath = System->GetPathName();
	InputQuery.MaxModules = FVFXForgeNiagaraInspection::HardMaxModules;
	InputQuery.MaxInputsPerModule = FVFXForgeNiagaraInspection::HardMaxInputsPerModule;
	InputQuery.MaxSourceDepth = FVFXForgeNiagaraInspection::HardMaxSourceDepth;
	InputQuery.MaxSourceNodesPerInput = FVFXForgeNiagaraInspection::HardMaxSourceNodesPerInput;
	TSharedPtr<FJsonObject> ModuleInputs;
	FVFXForgeNiagaraInspection::ReadModuleInputs(InputQuery, ModuleInputs);
	Recipe->SetObjectField(TEXT("module_inputs"), ModuleInputs.ToSharedRef());

	FVFXForgeNiagaraInspection::FRendererQuery RendererQuery;
	RendererQuery.AssetPath = System->GetPathName();
	RendererQuery.MaxPropertiesPerRenderer = FVFXForgeNiagaraInspection::HardMaxPropertiesPerRenderer;
	TSharedPtr<FJsonObject> RendererProperties;
	FVFXForgeNiagaraInspection::ReadRendererProperties(RendererQuery, RendererProperties);
	Recipe->SetObjectField(TEXT("renderer_properties"), RendererProperties.ToSharedRef());

	VFXForgeReflectionSnapshot::FOptions SnapshotOptions;
	SnapshotOptions.MaxDepth = 32;
	SnapshotOptions.MaxContainerEntries = 20000;
	VFXForgeReflectionSnapshot::FStats SnapshotStats;
	Recipe->SetObjectField(
		TEXT("system_serialized_properties"),
		VFXForgeReflectionSnapshot::SnapshotObject(*System, SnapshotOptions, SnapshotStats));

	TSet<UNiagaraScript*> ModuleScripts;
	TSet<UMaterialInterface*> Materials;
	TArray<TSharedPtr<FJsonValue>> EmitterSnapshots;
	int32 StatelessEmitterCount = 0;
	int32 StatelessModuleCount = 0;
	int32 StatelessRendererCount = 0;
	int32 StatelessSpawnInfoCount = 0;
	bool bStatelessEmittersComplete = true;
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		if (Handle.GetEmitterMode() == ENiagaraEmitterMode::Stateless
			&& !Handle.GetEmitterBase())
		{
			bStatelessEmittersComplete = false;
		}
		if (Handle.GetEmitterMode() == ENiagaraEmitterMode::Stateless)
		{
			UNiagaraEmitterBase* StatelessEmitter = Handle.GetEmitterBase();
			if (!StatelessEmitter)
			{
				continue;
			}
			++StatelessEmitterCount;
			TSharedRef<FJsonObject> EmitterSnapshot = MakeShared<FJsonObject>();
			EmitterSnapshot->SetStringField(TEXT("handle_name"), Handle.GetName().ToString());
			EmitterSnapshot->SetStringField(TEXT("handle_id"), Handle.GetId().ToString());
			EmitterSnapshot->SetStringField(TEXT("emitter_mode"), TEXT("Stateless"));
			EmitterSnapshot->SetStringField(TEXT("object_path"), StatelessEmitter->GetPathName());
			EmitterSnapshot->SetStringField(
				TEXT("unique_emitter_name"), StatelessEmitter->GetUniqueEmitterName());
			if (const UObject* EmitterTemplate =
				ReadObjectProperty(*StatelessEmitter, TEXT("EmitterTemplate")))
			{
				EmitterSnapshot->SetStringField(
					TEXT("template_path"), EmitterTemplate->GetPathName());
			}
			EmitterSnapshot->SetObjectField(
				TEXT("serialized_properties"),
				VFXForgeReflectionSnapshot::SnapshotObject(
					*StatelessEmitter, SnapshotOptions, SnapshotStats));

			TArray<TSharedPtr<FJsonValue>> SpawnInfos;
			if (const FArrayProperty* SpawnArray =
				FindFProperty<FArrayProperty>(StatelessEmitter->GetClass(), TEXT("SpawnInfos")))
			{
				if (const FStructProperty* SpawnStruct = CastField<FStructProperty>(SpawnArray->Inner))
				{
					FScriptArrayHelper SpawnHelper(
						SpawnArray,
						SpawnArray->ContainerPtrToValuePtr<void>(StatelessEmitter));
					for (int32 SpawnIndex = 0; SpawnIndex < SpawnHelper.Num(); ++SpawnIndex)
					{
						++StatelessSpawnInfoCount;
						TSharedRef<FJsonObject> SpawnValue = MakeShared<FJsonObject>();
						SpawnValue->SetNumberField(TEXT("index"), SpawnIndex);
						SpawnValue->SetObjectField(
							TEXT("properties"),
							VFXForgeReflectionSnapshot::SnapshotStruct(
								*SpawnStruct->Struct,
								SpawnHelper.GetRawPtr(SpawnIndex),
								SnapshotOptions,
								SnapshotStats));
						SpawnInfos.Add(MakeShared<FJsonValueObject>(SpawnValue));
					}
				}
			}
			EmitterSnapshot->SetArrayField(TEXT("spawn_infos"), SpawnInfos);

			TArray<TSharedPtr<FJsonValue>> Modules;
			for (const UObject* Module :
				ReadInstancedObjectArray(*StatelessEmitter, TEXT("Modules")))
			{
				if (!Module)
				{
					bStatelessEmittersComplete = false;
					continue;
				}
				++StatelessModuleCount;
				TSharedRef<FJsonObject> ModuleValue = MakeShared<FJsonObject>();
				ModuleValue->SetStringField(TEXT("name"), Module->GetClass()->GetDisplayNameText().ToString());
				ModuleValue->SetStringField(TEXT("class"), Module->GetClass()->GetName());
				ModuleValue->SetStringField(TEXT("class_path"), Module->GetClass()->GetPathName());
				ModuleValue->SetStringField(TEXT("object_path"), Module->GetPathName());
				if (const FBoolProperty* EnabledProperty =
					FindFProperty<FBoolProperty>(Module->GetClass(), TEXT("bModuleEnabled")))
				{
					ModuleValue->SetBoolField(
						TEXT("enabled"), EnabledProperty->GetPropertyValue_InContainer(Module));
				}
				ModuleValue->SetObjectField(
					TEXT("properties"),
					VFXForgeReflectionSnapshot::SnapshotObject(
						*Module, SnapshotOptions, SnapshotStats));
				Modules.Add(MakeShared<FJsonValueObject>(ModuleValue));
			}
			EmitterSnapshot->SetArrayField(TEXT("modules"), Modules);

			TArray<TSharedPtr<FJsonValue>> Renderers;
			for (const UObject* RendererObject :
				ReadInstancedObjectArray(*StatelessEmitter, TEXT("RendererProperties")))
			{
				const UNiagaraRendererProperties* Renderer =
					Cast<UNiagaraRendererProperties>(RendererObject);
				if (!Renderer)
				{
					bStatelessEmittersComplete = false;
					continue;
				}
				++StatelessRendererCount;
				TSharedRef<FJsonObject> RendererValue = MakeShared<FJsonObject>();
				RendererValue->SetStringField(TEXT("class"), Renderer->GetClass()->GetName());
				RendererValue->SetStringField(TEXT("object_path"), Renderer->GetPathName());
				RendererValue->SetObjectField(
					TEXT("properties"),
					VFXForgeReflectionSnapshot::SnapshotObject(
						*Renderer, SnapshotOptions, SnapshotStats));
				Renderers.Add(MakeShared<FJsonValueObject>(RendererValue));

				TArray<UMaterialInterface*> UsedMaterials;
				Renderer->GetUsedMaterials(nullptr, UsedMaterials);
				for (UMaterialInterface* Material : UsedMaterials)
				{
					if (Material)
					{
						Materials.Add(Material);
					}
				}
			}
			EmitterSnapshot->SetArrayField(TEXT("renderers"), Renderers);
			EmitterSnapshots.Add(MakeShared<FJsonValueObject>(EmitterSnapshot));
			continue;
		}

		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		const FVersionedNiagaraEmitterData* Data = Instance.Emitter ? Instance.GetEmitterData() : nullptr;
		if (!Data)
		{
			continue;
		}
		TSharedRef<FJsonObject> EmitterSnapshot = MakeShared<FJsonObject>();
		EmitterSnapshot->SetStringField(TEXT("handle_name"), Handle.GetName().ToString());
		EmitterSnapshot->SetStringField(TEXT("handle_id"), Handle.GetId().ToString());
		EmitterSnapshot->SetObjectField(
			TEXT("serialized_properties"),
			VFXForgeReflectionSnapshot::SnapshotStruct(
				*FVersionedNiagaraEmitterData::StaticStruct(), Data, SnapshotOptions, SnapshotStats));
		EmitterSnapshots.Add(MakeShared<FJsonValueObject>(EmitterSnapshot));

		if (UNiagaraGraph* Graph = VFXForgeNiagaraStackAccess::GetGraphForSource(Data->GraphSource))
		{
			CollectModuleScripts(*Graph, VFXForgeNiagaraStackAccess::BuildEmitterStages(*Data), ModuleScripts);
		}
		for (const UNiagaraRendererProperties* Renderer : Data->GetRenderers())
		{
			if (!Renderer)
			{
				continue;
			}
			TArray<UMaterialInterface*> UsedMaterials;
			Renderer->GetUsedMaterials(nullptr, UsedMaterials);
			for (UMaterialInterface* Material : UsedMaterials)
			{
				if (Material)
				{
					Materials.Add(Material);
				}
			}
		}
	}
	Recipe->SetArrayField(TEXT("emitter_serialized_properties"), EmitterSnapshots);
	Recipe->SetNumberField(TEXT("stateless_emitter_count"), StatelessEmitterCount);
	Recipe->SetNumberField(TEXT("stateless_module_count"), StatelessModuleCount);
	Recipe->SetNumberField(TEXT("stateless_renderer_count"), StatelessRendererCount);
	Recipe->SetNumberField(TEXT("stateless_spawn_info_count"), StatelessSpawnInfoCount);

	if (UNiagaraScript* SystemSpawn = System->GetSystemSpawnScript())
	{
		if (UNiagaraGraph* Graph = VFXForgeNiagaraStackAccess::GetGraphForSource(SystemSpawn->GetLatestSource()))
		{
			CollectModuleScripts(
				*Graph,
				{
					{ TEXT("SystemSpawn"), ENiagaraScriptUsage::SystemSpawnScript, FGuid() },
					{ TEXT("SystemUpdate"), ENiagaraScriptUsage::SystemUpdateScript, FGuid() }
				},
				ModuleScripts);
		}
	}

	TArray<UNiagaraScript*> SortedScripts = ModuleScripts.Array();
	SortedScripts.Sort([](const UNiagaraScript& A, const UNiagaraScript& B)
	{
		return A.GetPathName() < B.GetPathName();
	});
	TArray<TSharedPtr<FJsonValue>> ScriptGraphs;
	int32 SkippedEngineScripts = 0;
	int32 ScriptGraphFailures = 0;
	for (UNiagaraScript* Script : SortedScripts)
	{
		if (!Script)
		{
			continue;
		}
		const FString Path = Script->GetPathName();
		if (!bIncludeEngineScriptGraphs && !Path.StartsWith(TEXT("/Game/")))
		{
			++SkippedEngineScripts;
			continue;
		}
		TSharedPtr<FJsonObject> Graph;
		if (!FVFXForgeNiagaraInspection::InspectScriptGraph(
			Path,
			FVFXForgeNiagaraInspection::HardMaxScriptNodes,
			FVFXForgeNiagaraInspection::HardMaxPinsPerNode,
			Graph))
		{
			++ScriptGraphFailures;
		}
		if (Graph.IsValid())
		{
			ScriptGraphs.Add(MakeShared<FJsonValueObject>(Graph.ToSharedRef()));
		}
	}
	Recipe->SetArrayField(TEXT("module_script_graphs"), ScriptGraphs);

	TArray<UMaterialInterface*> SortedMaterials = Materials.Array();
	SortedMaterials.Sort([](const UMaterialInterface& A, const UMaterialInterface& B)
	{
		return A.GetPathName() < B.GetPathName();
	});
	TArray<TSharedPtr<FJsonValue>> MaterialValues;
	for (UMaterialInterface* Material : SortedMaterials)
	{
		if (Material)
		{
			MaterialValues.Add(MakeShared<FJsonValueObject>(MaterialRecipe(*Material)));
		}
	}
	Recipe->SetArrayField(TEXT("materials"), MaterialValues);

	const int32 MaxDependencies =
		FMath::Clamp(RequestedMaxDependencies, 1, HardMaxDependencies);
	bool bDependenciesTruncated = false;
	Recipe->SetObjectField(
		TEXT("recursive_dependencies"),
		DependencyRecipe(System->GetOutermost()->GetFName(), MaxDependencies, bDependenciesTruncated));

	TSharedRef<FJsonObject> Coverage = MakeShared<FJsonObject>();
	Coverage->SetBoolField(TEXT("structure_truncated"), Structure->GetBoolField(TEXT("modules_truncated")));
	Coverage->SetBoolField(TEXT("module_inputs_truncated"), ModuleInputs->GetBoolField(TEXT("modules_truncated")));
	Coverage->SetBoolField(TEXT("renderer_properties_truncated"), RendererProperties->GetBoolField(TEXT("properties_truncated")));
	Coverage->SetBoolField(TEXT("reflection_truncated"), SnapshotStats.TruncatedValues > 0);
	Coverage->SetBoolField(TEXT("dependencies_truncated"), bDependenciesTruncated);
	Coverage->SetBoolField(TEXT("stateless_emitters_complete"), bStatelessEmittersComplete);
	Coverage->SetNumberField(TEXT("stateless_emitter_count"), StatelessEmitterCount);
	Coverage->SetNumberField(TEXT("stateless_module_count"), StatelessModuleCount);
	Coverage->SetNumberField(TEXT("stateless_renderer_count"), StatelessRendererCount);
	Coverage->SetNumberField(TEXT("stateless_spawn_info_count"), StatelessSpawnInfoCount);
	Coverage->SetNumberField(TEXT("script_graph_failures"), ScriptGraphFailures);
	Coverage->SetNumberField(TEXT("engine_script_graphs_skipped"), SkippedEngineScripts);
	Coverage->SetBoolField(
		TEXT("complete_for_requested_scope"),
		!Structure->GetBoolField(TEXT("modules_truncated"))
		&& !ModuleInputs->GetBoolField(TEXT("modules_truncated"))
		&& !RendererProperties->GetBoolField(TEXT("properties_truncated"))
		&& SnapshotStats.TruncatedValues == 0
		&& !bDependenciesTruncated
		&& bStatelessEmittersComplete
		&& ScriptGraphFailures == 0);
	Coverage->SetStringField(
		TEXT("scope_note"),
		bIncludeEngineScriptGraphs
			? TEXT("All referenced module script graphs were requested.")
			: TEXT("Project and embedded scratch script graphs are included; native Engine/Plugin module graphs remain referenced by path."));
	Coverage->SetObjectField(TEXT("reflection_stats"), SnapshotStats.ToJson());
	Recipe->SetObjectField(TEXT("coverage"), Coverage);

	const FString Directory = FPaths::ProjectSavedDir() / TEXT("VFXForge/Recipes");
	IFileManager::Get().MakeDirectory(*Directory, true);
	const FString Filename = FString::Printf(
		TEXT("%s_%s.recipe.json"),
		*FPaths::MakeValidFileName(System->GetName()),
		*FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S")));
	const FString ReportPath = FPaths::ConvertRelativePathToFull(Directory / Filename);
	FString Json;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Json);
	if (!FJsonSerializer::Serialize(Recipe, Writer)
		|| !FFileHelper::SaveStringToFile(
			Json,
			*ReportPath,
			FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		OutResult = RecipeError(
			TEXT("REPORT_WRITE_FAILED"),
			FString::Printf(TEXT("Could not write recipe report to %s."), *ReportPath));
		return false;
	}

	const bool bDirtyChanged = System->GetOutermost()->IsDirty() != bWasDirty;
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), System->GetPathName());
	OutResult->SetStringField(TEXT("report_path"), ReportPath);
	OutResult->SetStringField(TEXT("report_md5"), FMD5::HashAnsiString(*Json));
	OutResult->SetNumberField(TEXT("report_character_count"), Json.Len());
	OutResult->SetNumberField(TEXT("emitter_count"), System->GetEmitterHandles().Num());
	OutResult->SetNumberField(TEXT("material_count"), MaterialValues.Num());
	OutResult->SetNumberField(TEXT("module_script_graph_count"), ScriptGraphs.Num());
	OutResult->SetNumberField(TEXT("engine_script_graphs_skipped"), SkippedEngineScripts);
	OutResult->SetBoolField(TEXT("asset_dirty_state_changed"), bDirtyChanged);
	OutResult->SetObjectField(TEXT("coverage"), Coverage);
	if (bDirtyChanged)
	{
		OutResult->SetStringField(
			TEXT("warning"),
			TEXT("The asset package dirty state changed during read-only export; investigate before trusting the session."));
	}
	return true;
}
