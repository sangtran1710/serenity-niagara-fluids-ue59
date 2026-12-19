#include "VFXForgeNiagaraModuleTarget.h"
#include "NiagaraEditorModule.h"
#include "ViewModels/NiagaraSystemViewModel.h"
#include "ViewModels/NiagaraEmitterHandleViewModel.h"
#include "ViewModels/Stack/NiagaraStackViewModel.h"
#include "ViewModels/Stack/NiagaraStackEntry.h"
#include "Editor.h"
#include "Subsystems/AssetEditorSubsystem.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "NiagaraCommon.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraParameterMapHistory.h"
#include "NiagaraScript.h"
#include "NiagaraSystem.h"
#include "NiagaraVariableMetaData.h"
#include "UObject/Package.h"
#include "ViewModels/Stack/NiagaraParameterHandle.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"

namespace VFXForgeNiagaraModuleTarget
{
using VFXForgeNiagaraStackAccess::BuildEmitterStages;
using VFXForgeNiagaraStackAccess::GetGraphForSource;
using VFXForgeNiagaraStackAccess::ReadOrderedModuleNodes;

namespace
{
/** The label the system stacks answer to, matching get_niagara_module_inputs. */
const TCHAR* SystemScopeName = TEXT("System");

/**
 * Collects the scripts whose rapid iteration store holds the constants of one stage.
 *
 * FVersionedNiagaraEmitterData::GetScript returns the single script registered for a usage, but an
 * interpolated-spawn emitter also carries ParticleSpawnScriptInterpolated for the same stack, so that
 * variant is added when the emitter uses interpolated spawning.
 */
void GatherStageScripts(
	const FVersionedNiagaraEmitterData& EmitterData,
	const FStageRequest& Stage,
	TArray<UNiagaraScript*>& OutScripts)
{
	if (UNiagaraScript* Script = EmitterData.GetScript(Stage.Usage, Stage.UsageId))
	{
		OutScripts.AddUnique(Script);
	}
	if (Stage.Usage == ENiagaraScriptUsage::ParticleSpawnScript && EmitterData.UsesInterpolatedSpawning())
	{
		if (UNiagaraScript* Interpolated = EmitterData.GetScript(
			ENiagaraScriptUsage::ParticleSpawnScriptInterpolated,
			Stage.UsageId))
		{
			OutScripts.AddUnique(Interpolated);
		}
	}
}

/** Finds the single module named ModuleName in one stage, or reports how many candidates there were. */
UNiagaraNodeFunctionCall* FindModuleInStage(
	UNiagaraGraph& Graph,
	const FStageRequest& Stage,
	const FString& ModuleName,
	int32& OutMatchCount)
{
	OutMatchCount = 0;
	UNiagaraNodeOutput* OutputNode = Graph.FindEquivalentOutputNode(Stage.Usage, Stage.UsageId);
	if (!OutputNode)
	{
		return nullptr;
	}

	UNiagaraNodeFunctionCall* Found = nullptr;
	for (UNiagaraNodeFunctionCall* ModuleNode : ReadOrderedModuleNodes(*OutputNode))
	{
		if (ModuleNode && NamesEqual(ModuleName, ModuleNode->GetFunctionName()))
		{
			++OutMatchCount;
			if (!Found)
			{
				Found = ModuleNode;
			}
		}
	}
	return Found;
}
} // namespace

TSharedRef<FJsonObject> MakeErrorObject(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> E = MakeShared<FJsonObject>();
	E->SetBoolField(TEXT("success"), false);
	E->SetStringField(TEXT("error_code"), Code);
	E->SetStringField(TEXT("error_message"), Message);
	return E;
}

bool NamesEqual(const FString& A, const FString& B)
{
	return A.Equals(B, ESearchCase::IgnoreCase);
}

bool ResolveSystemForEdit(
	const FString& AssetPath,
	FResolvedSystem& OutResolved,
	TSharedPtr<FJsonObject>& OutResult, bool AllowLive, bool SaveAsset)
{
	// Case-sensitive: /game/ is not the mount point, and accepting it would let a path that no other
	// engine API resolves through this check.
	if (!AssetPath.StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive))
	{
		OutResult = MakeErrorObject(
			TEXT("TARGET_NOT_PROJECT_ASSET"),
			TEXT("Only /Game/ project assets may be edited; /Engine/ and non-project paths are rejected."));
		return false;
	}

	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *AssetPath);
	if (!System)
	{
		OutResult = MakeErrorObject(
			TEXT("ASSET_NOT_FOUND"),
			FString::Printf(TEXT("Could not load UNiagaraSystem at: %s"), *AssetPath));
		return false;
	}

	UPackage* Package = System->GetOutermost();
	if (!CheckSystemEditorAccess(*System, AllowLive, SaveAsset, OutResult)) return false;
	if (!Package)
	{
		OutResult = MakeErrorObject(TEXT("ASSET_NOT_FOUND"), TEXT("The Niagara System has no package."));
		return false;
	}

	// Checked before the edit, not after: discovering a read-only file at save time would mean rolling
	// back work that never needed to start.
	FString Filename;
	if (FPackageName::DoesPackageExist(Package->GetName(), &Filename)
		&& !Filename.IsEmpty()
		&& IFileManager::Get().IsReadOnly(*Filename))
	{
		OutResult = MakeErrorObject(
			TEXT("TARGET_READ_ONLY"),
			TEXT("The target Niagara System package is read-only and cannot be edited."));
		return false;
	}

	// See the header: transient, deliberately not restored.
	if (!System->GetCompileForEdit())
	{
		System->SetCompileForEdit(true);
	}

	OutResolved.System = System;
	OutResolved.Package = Package;
	return true;
}

bool CheckSystemEditorAccess(UNiagaraSystem& System, bool AllowLive, bool SaveAsset, TSharedPtr<FJsonObject>& OutResult)
{
    auto* Editors = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
    if (!Editors || !Editors->FindEditorForAsset(&System, false)) return true;
    if (!AllowLive) return CheckSystemEditorClosed(System, OutResult);
    auto VM = FModuleManager::LoadModuleChecked<FNiagaraEditorModule>(TEXT("NiagaraEditor")).GetExistingViewModelForSystem(&System);
    if (!VM || &VM->GetSystem() != &System || VM->GetEditMode() != ENiagaraSystemViewModelEditMode::SystemAsset)
    {
        OutResult = MakeErrorObject(TEXT("LIVE_VIEW_MODEL_UNAVAILABLE"), TEXT("The open editor does not expose the exact SystemAsset view model; no edit was made.")); return false;
    }
    if (GEditor->IsTransactionActive() || System.HasOutstandingCompilationRequests())
    {
        OutResult = MakeErrorObject(TEXT("LIVE_EDITOR_BUSY"), TEXT("Wait for the artist transaction or Niagara compilation to finish.")); return false;
    }
    if (SaveAsset && System.GetOutermost()->IsDirty())
    {
        OutResult = MakeErrorObject(TEXT("LIVE_EDITOR_DIRTY_SAVE"), TEXT("Use save_asset=false to preserve the artist's unsaved work; saving would include their other changes.")); return false;
    }
    return true;
}

void RefreshLiveSystem(UNiagaraSystem& System)
{
    auto VM = FModuleManager::LoadModuleChecked<FNiagaraEditorModule>(TEXT("NiagaraEditor")).GetExistingViewModelForSystem(&System);
    if (!VM || &VM->GetSystem() != &System) return;
    // Refresh the existing stack entries, not RefreshAll (which starts another compile).
    if (auto* Stack = VM->GetSystemStackViewModel()) if (auto* Root = Stack->GetRootEntry()) Root->RefreshChildren();
    for (const auto& Handle : VM->GetEmitterHandleViewModels())
        if (auto* Stack = Handle->GetEmitterStackViewModel()) if (auto* Root = Stack->GetRootEntry()) Root->RefreshChildren();
}

bool CheckSystemEditorClosed(UNiagaraSystem& System, TSharedPtr<FJsonObject>& OutResult)
{
	auto* Editors = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	if (Editors && Editors->FindEditorForAsset(&System, false))
	{
		OutResult = MakeErrorObject(TEXT("NIAGARA_EDITOR_OPEN"),
			TEXT("This asset writer requires the target Niagara editor tab to be closed. Close it yourself after saving or keeping your work; Forge will not focus, close or discard it. Inspection and capture remain available."));
		OutResult->SetStringField(TEXT("asset_path"), System.GetPathName());
		OutResult->SetBoolField(TEXT("source_written"), false);
		OutResult->SetBoolField(TEXT("editor_closed"), false);
		return false;
	}
	return true;
}

bool ResolveModule(
	UNiagaraSystem& System,
	const FString& EmitterName,
	const FString& StageLabel,
	const FString& ModuleName,
	FResolvedModule& OutTarget,
	TSharedPtr<FJsonObject>& OutResult)
{
	bool bEmitterFound = false;
	bool bStageFound = false;
	int32 ModuleMatchCount = 0;
	UNiagaraGraph* SelectedGraph = nullptr;
	auto AddModuleHints = [&]()
	{
		TArray<TSharedPtr<FJsonValue>> Candidates;
		if (SelectedGraph)
		{
			if (auto* Output = SelectedGraph->FindEquivalentOutputNode(OutTarget.Stage.Usage, OutTarget.Stage.UsageId))
			{
				for (auto* Module : ReadOrderedModuleNodes(*Output))
				{
					if (!Module || !Module->NodeGuid.IsValid()) continue;
					if (Candidates.Num() == 10) break;
					auto Row = MakeShared<FJsonObject>();
					Row->SetStringField(TEXT("module_name"), Module->GetFunctionName());
					Row->SetStringField(TEXT("module_guid"), Module->NodeGuid.ToString(EGuidFormats::DigitsWithHyphens));
					Candidates.Add(MakeShared<FJsonValueObject>(Row));
				}
			}
		}
		auto Context = MakeShared<FJsonObject>();
		Context->SetStringField(TEXT("asset_path"), System.GetPathName());
		Context->SetStringField(TEXT("emitter_name"), EmitterName);
		Context->SetStringField(TEXT("stage"), StageLabel);
		Context->SetStringField(TEXT("requested_module"), ModuleName);
		OutResult->SetObjectField(TEXT("object_context"), Context);
		OutResult->SetArrayField(TEXT("valid_candidates"), Candidates);
		OutResult->SetStringField(TEXT("suggested_next_tool"), TEXT("get_niagara_module_inputs"));
	};

	if (NamesEqual(EmitterName, SystemScopeName))
	{
		UNiagaraScript* SystemSpawnScript = System.GetSystemSpawnScript();
		UNiagaraGraph* SystemGraph = SystemSpawnScript
			? GetGraphForSource(SystemSpawnScript->GetLatestSource())
			: nullptr;
		if (SystemGraph)
		{
			bEmitterFound = true;
			OutTarget.EmitterDisplayName = SystemScopeName;
			const TArray<FStageRequest> SystemStages =
			{
				{ TEXT("SystemSpawn"), ENiagaraScriptUsage::SystemSpawnScript, FGuid() },
				{ TEXT("SystemUpdate"), ENiagaraScriptUsage::SystemUpdateScript, FGuid() },
			};
			for (const FStageRequest& Stage : SystemStages)
			{
				if (!NamesEqual(StageLabel, Stage.Label))
				{
					continue;
				}
				bStageFound = true;
				OutTarget.Stage = Stage;
				SelectedGraph = SystemGraph;
				OutTarget.ModuleNode = FindModuleInStage(*SystemGraph, Stage, ModuleName, ModuleMatchCount);
				if (UNiagaraScript* StageScript = Stage.Usage == ENiagaraScriptUsage::SystemSpawnScript
					? SystemSpawnScript
					: System.GetSystemUpdateScript())
				{
					OutTarget.Scripts.AddUnique(StageScript);
				}
				break;
			}
		}
	}
	else
	{
		for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
		{
			const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
			const FString HandleName = Handle.GetName().ToString();
			const FString UniqueName = Instance.Emitter ? Instance.Emitter->GetUniqueEmitterName() : FString();

			// Either name identifies an emitter: the handle name is what the stack shows, the unique name
			// is what rapid iteration constants are keyed by, and a renamed emitter has two different ones.
			if (!NamesEqual(EmitterName, HandleName)
				&& !(!UniqueName.IsEmpty() && NamesEqual(EmitterName, UniqueName)))
			{
				continue;
			}
			bEmitterFound = true;

			const FVersionedNiagaraEmitterData* EmitterData = Instance.Emitter ? Instance.GetEmitterData() : nullptr;
			UNiagaraGraph* EmitterGraph = EmitterData ? GetGraphForSource(EmitterData->GraphSource) : nullptr;
			if (!EmitterGraph)
			{
				break;
			}

			OutTarget.Emitter = Instance;
			OutTarget.EmitterUniqueName = UniqueName;
			OutTarget.EmitterDisplayName = HandleName;
			for (const FStageRequest& Stage : BuildEmitterStages(*EmitterData))
			{
				if (!NamesEqual(StageLabel, Stage.Label))
				{
					continue;
				}
				bStageFound = true;
				OutTarget.Stage = Stage;
				SelectedGraph = EmitterGraph;
				OutTarget.ModuleNode = FindModuleInStage(*EmitterGraph, Stage, ModuleName, ModuleMatchCount);
				GatherStageScripts(*EmitterData, Stage, OutTarget.Scripts);
				break;
			}
			break;
		}
	}

	if (!bEmitterFound)
	{
		OutResult = MakeErrorObject(
			TEXT("EMITTER_NOT_FOUND"),
			FString::Printf(
				TEXT("No emitter named %s in %s. Use the handle name, the unique emitter name, or System ")
				TEXT("for the system stages."),
				*EmitterName, *System.GetPathName()));
		return false;
	}
	if (!bStageFound)
	{
		OutResult = MakeErrorObject(
			TEXT("STAGE_NOT_FOUND"),
			FString::Printf(
				TEXT("No stage named %s on %s. Stage labels match get_niagara_module_inputs, e.g. ")
				TEXT("EmitterSpawn, EmitterUpdate, ParticleSpawn, ParticleUpdate, SystemSpawn, SystemUpdate."),
				*StageLabel, *EmitterName));
		return false;
	}
	if (!OutTarget.ModuleNode)
	{
		OutResult = MakeErrorObject(
			TEXT("MODULE_NOT_FOUND"),
			FString::Printf(
				TEXT("Module %s was not found in %s.%s. Read exact names using get_niagara_module_inputs."),
				*ModuleName, *EmitterName, *StageLabel));
		AddModuleHints();
		return false;
	}
	if (ModuleMatchCount > 1)
	{
		OutResult = MakeErrorObject(
			TEXT("TARGET_AMBIGUOUS"),
			FString::Printf(
				TEXT("There are %d modules in %s.%s named %s. Resolve their identities before editing."),
				ModuleMatchCount, *EmitterName, *StageLabel, *ModuleName));
		AddModuleHints();
		return false;
	}
	if (OutTarget.Scripts.Num() == 0)
	{
		OutResult = MakeErrorObject(
			TEXT("STAGE_SCRIPT_UNAVAILABLE"),
			FString::Printf(
				TEXT("Stage %s of %s has no script to hold the value."),
				*StageLabel, *EmitterName));
		return false;
	}
	if (const FVersionedNiagaraEmitterData* EmitterData = OutTarget.Emitter.GetEmitterData())
	{
		// Follow UNiagaraSystem::PrepareRapidIterationParametersForCompilation dependencies.
		// Unlike the UI's broad affected set, these stores must retain the constant after compile;
		// constants added to unrelated system stages are pruned. Keep the owner first for readback.
		if (OutTarget.Stage.Usage == ENiagaraScriptUsage::EmitterSpawnScript)
		{
			if (UNiagaraScript* Script = System.GetSystemSpawnScript()) OutTarget.Scripts.AddUnique(Script);
		}
		if (OutTarget.Stage.Usage == ENiagaraScriptUsage::EmitterUpdateScript)
		{
			if (UNiagaraScript* Script = System.GetSystemUpdateScript()) OutTarget.Scripts.AddUnique(Script);
		}
		TArray<UNiagaraScript*> EmitterScripts;
		EmitterData->GetScripts(EmitterScripts, false);
		for (UNiagaraScript* Script : EmitterScripts)
		{
			if (Script && Script->ContainsUsage(OutTarget.Stage.Usage)) OutTarget.Scripts.AddUnique(Script);
		}
	}
	return true;
}

bool FindWritableModuleInput(
	UNiagaraSystem& System,
	const FResolvedModule& Target,
	const FString& InputName,
	const FNiagaraTypeDefinition& ExpectedType,
	const FString& ExpectedTypeName,
	FNiagaraVariable& OutInputVariable,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!Target.ModuleNode)
	{
		OutResult = MakeErrorObject(TEXT("MODULE_NOT_FOUND"), TEXT("The target module was not resolved."));
		return false;
	}

	// The input must be one this module actually declares, at the type the caller declared. Editing a name
	// the module does not read would leave dead data in the asset and no visible effect, which reads as a
	// tool that silently does nothing.
	TArray<FNiagaraVariable> InputVariables;
	TSet<FNiagaraVariable> HiddenVariables;
	const FCompileConstantResolver Resolver = Target.Emitter.Emitter
		? FCompileConstantResolver(Target.Emitter, Target.Stage.Usage)
		: FCompileConstantResolver(&System, Target.Stage.Usage);
	FNiagaraStackGraphUtilities::GetStackFunctionInputs(
		*Target.ModuleNode,
		InputVariables,
		HiddenVariables,
		Resolver,
		FNiagaraStackGraphUtilities::ENiagaraGetStackFunctionInputPinsOptions::AllInputs,
		/*bIgnoreDisabled=*/true);

	const FNiagaraVariable* InputVariable = nullptr;
	auto AddInputHints = [&]()
	{
		TArray<FNiagaraVariable> Sorted = InputVariables;
		Sorted.Sort([](const FNiagaraVariable& A, const FNiagaraVariable& B)
		{
			const FString NameA = A.GetName().ToString(), NameB = B.GetName().ToString();
			return NameA == NameB ? A.GetType().GetName() < B.GetType().GetName() : NameA < NameB;
		});
		TArray<TSharedPtr<FJsonValue>> Candidates;
		for (const auto& Candidate : Sorted)
		{
			const FGuid Id = FindInputScriptVariableId(*Target.ModuleNode, Candidate);
			if (!Id.IsValid()) continue;
			if (Candidates.Num() == 10) break;
			auto Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("input_name"), Candidate.GetName().ToString());
			Row->SetStringField(TEXT("input_type"), Candidate.GetType().GetName());
			Row->SetStringField(TEXT("variable_guid"), Id.ToString(EGuidFormats::DigitsWithHyphens));
			Row->SetBoolField(TEXT("hidden"), HiddenVariables.Contains(Candidate));
			Candidates.Add(MakeShared<FJsonValueObject>(Row));
		}
		auto Context = MakeShared<FJsonObject>();
		Context->SetStringField(TEXT("asset_path"), System.GetPathName());
		Context->SetStringField(TEXT("module_guid"), Target.ModuleNode->NodeGuid.ToString(EGuidFormats::DigitsWithHyphens));
		Context->SetStringField(TEXT("module_name"), Target.ModuleNode->GetFunctionName());
		Context->SetStringField(TEXT("requested_input"), InputName);
		OutResult->SetArrayField(TEXT("valid_candidates"), Candidates);
		OutResult->SetObjectField(TEXT("object_context"), Context);
		OutResult->SetStringField(TEXT("suggested_next_tool"), TEXT("get_niagara_module_inputs"));
	};
	FString MismatchedTypeName;
	for (const FNiagaraVariable& Candidate : InputVariables)
	{
		if (!NamesEqual(InputName, Candidate.GetName().ToString()))
		{
			continue;
		}
		if (Candidate.GetType() == ExpectedType)
		{
			InputVariable = &Candidate;
			break;
		}
		MismatchedTypeName = Candidate.GetType().GetName();
	}

	if (!InputVariable)
	{
		if (!MismatchedTypeName.IsEmpty())
		{
			OutResult = MakeErrorObject(
				TEXT("INPUT_TYPE_MISMATCH"),
				FString::Printf(
					TEXT("Input %s on %s is of Niagara type '%s', which input_type '%s' does not match. ")
					TEXT("The type reported by get_niagara_module_inputs is authoritative."),
					*InputName,
					*Target.ModuleNode->GetFunctionName(),
					*MismatchedTypeName,
					*ExpectedTypeName));
			AddInputHints();
			return false;
		}
		OutResult = MakeErrorObject(
			TEXT("INPUT_NOT_FOUND"),
			FString::Printf(
				TEXT("Module %s declares no input named %s. Input names match the name field of ")
				TEXT("get_niagara_module_inputs, e.g. Module.SpawnRate."),
				*Target.ModuleNode->GetFunctionName(), *InputName));
		AddInputHints();
		return false;
	}

	// Only inputs in the Module namespace are settable values. GetStackFunctionInputs also reports what the
	// module reads from elsewhere - Emitter.Age, Particles.Position, Engine.DeltaTime - and those are reads
	// of somebody else's parameter, not a value this module owns.
	const FNiagaraParameterHandle InputHandle(InputVariable->GetName());
	if (!InputHandle.IsModuleHandle())
	{
		OutResult = MakeErrorObject(
			TEXT("INPUT_NOT_WRITABLE"),
			FString::Printf(
				TEXT("Input %s is in the %s namespace, which this module reads rather than owns; only ")
				TEXT("Module.* inputs hold a value that can be set. Change the parameter it reads from, or ")
				TEXT("set a Module.* input on this module instead."),
				*InputName,
				*InputHandle.GetNamespace().ToString()));
		OutResult->SetStringField(TEXT("input_namespace"), InputHandle.GetNamespace().ToString());
		return false;
	}

	// A static (compile-time) input is resolved by the compiler rather than held as a value, so neither a
	// constant nor a curve can drive it.
	if (InputVariable->GetType().IsStatic())
	{
		OutResult = MakeErrorObject(
			TEXT("INPUT_NOT_WRITABLE"),
			FString::Printf(
				TEXT("Input %s is a static input, which is resolved at compile time rather than held as a ")
				TEXT("value that can be driven."),
				*InputName));
		return false;
	}

	OutInputVariable = *InputVariable;
	return true;
}

FGuid FindInputScriptVariableId(
	const UNiagaraNodeFunctionCall& ModuleNode,
	const FNiagaraVariable& InputVariable)
{
	if (const UNiagaraGraph* CalledGraph = ModuleNode.GetCalledGraph())
	{
		if (const TOptional<FNiagaraVariableMetaData> MetaData = CalledGraph->GetMetaData(InputVariable))
		{
			return MetaData->GetVariableGuid();
		}
	}
	return FGuid();
}

FString ClassifyOverride(const UEdGraphPin& OverridePin, FString& OutDetail)
{
	OutDetail.Reset();
	const UEdGraphPin* LinkedPin = OverridePin.LinkedTo.Num() == 1 ? OverridePin.LinkedTo[0] : nullptr;
	UEdGraphNode* LinkedNode = LinkedPin ? LinkedPin->GetOwningNode() : nullptr;

	if (const UNiagaraNodeFunctionCall* LinkedFunction = Cast<UNiagaraNodeFunctionCall>(LinkedNode))
	{
		OutDetail = LinkedFunction->GetFunctionName();
		return TEXT("dynamic_input");
	}
	if (LinkedNode)
	{
		OutDetail = LinkedPin->PinName.ToString();
		return TEXT("linked_parameter");
	}
	return TEXT("override_pin");
}

bool ScriptCompileFailed(const UNiagaraScript* Script, FString& OutDetail)
{
	if (!Script || Script->GetLastCompileStatus() != ENiagaraScriptCompileStatus::NCS_Error)
	{
		return false;
	}
	OutDetail = Script->GetPathName();
	return true;
}

bool AnyCompileFailed(
	UNiagaraSystem& System,
	const TArray<UNiagaraScript*>& Scripts,
	FString& OutDetail)
{
	bool bFailed = ScriptCompileFailed(System.GetSystemSpawnScript(), OutDetail)
		|| ScriptCompileFailed(System.GetSystemUpdateScript(), OutDetail);
	for (const UNiagaraScript* Script : Scripts)
	{
		bFailed = bFailed || ScriptCompileFailed(Script, OutDetail);
	}
	return bFailed;
}
} // namespace VFXForgeNiagaraModuleTarget
