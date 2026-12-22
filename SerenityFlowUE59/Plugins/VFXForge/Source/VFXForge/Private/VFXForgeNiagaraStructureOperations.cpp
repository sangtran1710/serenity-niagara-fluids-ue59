#include "VFXForgeNiagaraStructureOperations.h"
#include "VFXForgeNiagaraCompileMessages.h"
#include "VFXForgeMcpSettings.h"

#include "VFXForgeNiagaraStackAccess.h"
#include "VFXForgeNiagaraReadPin.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphNode_Comment.h"
#include "SGraphNode.h"
#include "SGraphPin.h"
#include "Layout/ArrangedChildren.h"
#include "NiagaraNodeReroute.h"
#include "EdGraphSchema_Niagara.h"
#include "Editor.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "NiagaraCommon.h"
#include "NiagaraEditorSettings.h"
#include "NiagaraEditorModule.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraGraph.h"
#include "NiagaraNode.h"
#include "NiagaraNodeCustomHlsl.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraNodeInput.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraNodeOp.h"
#include "NiagaraNodeParameterMapSet.h"
#include "NiagaraNodeParameterMapGet.h"
#include "NiagaraParameterStore.h"
#include "NiagaraScriptVariable.h"
#include "NiagaraScript.h"
#include "NiagaraScriptSource.h"
#include "NiagaraSimulationStageBase.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemEditorData.h"
#include "NiagaraSystemFactoryNew.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "UObject/UObjectIterator.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"
#include "ViewModels/NiagaraScratchPadScriptViewModel.h"
#include "ViewModels/NiagaraScratchPadViewModel.h"
#include "ViewModels/NiagaraSystemViewModel.h"

// Niagara 5.8's wizard header cannot be included by another module (its exported
// function template triggers C2491), so declare only the exported node factory.
namespace UE::Niagara::Wizard::Utilities
{
	NIAGARAEDITOR_API UNiagaraNodeOp* CreateOpNode(const FName& OpName, UNiagaraGraph* Graph);
}

#define LOCTEXT_NAMESPACE "VFXForgeNiagaraStructure"

namespace
{
using VFXForgeNiagaraStackAccess::BuildEmitterStages;
using VFXForgeNiagaraStackAccess::FStageRequest;
using VFXForgeNiagaraStackAccess::GetGraphForSource;
using VFXForgeNiagaraStackAccess::ReadOrderedModuleNodes;

TSharedRef<FJsonObject> StructureError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Error = MakeShared<FJsonObject>();
	Error->SetBoolField(TEXT("success"), false);
	Error->SetStringField(TEXT("error_code"), Code);
	Error->SetStringField(TEXT("error_message"), Message);
	return Error;
}

bool NamesEqual(const FString& A, const FString& B)
{
	return A.Equals(B, ESearchCase::IgnoreCase);
}

bool ReadSaveFlag(const TSharedPtr<FJsonObject>& Input, bool& OutSave, TSharedPtr<FJsonObject>& OutResult)
{
	const TSharedPtr<FJsonValue> SaveField = Input.IsValid()
		? Input->TryGetField(TEXT("save_asset"))
		: nullptr;
	if (!SaveField.IsValid() || SaveField->Type != EJson::Boolean || !SaveField->TryGetBool(OutSave))
	{
		OutResult = StructureError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("save_asset is required and must be a boolean."));
		return false;
	}
	return true;
}

bool ReadEnabledFlag(const TSharedPtr<FJsonObject>& Input, bool& OutEnabled, TSharedPtr<FJsonObject>& OutResult)
{
	const TSharedPtr<FJsonValue> EnabledField = Input.IsValid()
		? Input->TryGetField(TEXT("enabled"))
		: nullptr;
	if (!EnabledField.IsValid() || EnabledField->Type != EJson::Boolean || !EnabledField->TryGetBool(OutEnabled))
	{
		OutResult = StructureError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("enabled is required and must be a boolean."));
		return false;
	}
	return true;
}

bool ResolveCreatePath(
	const FString& RequestedPath,
	FString& OutPackageName,
	FString& OutAssetName,
	FString& OutObjectPath,
	TSharedPtr<FJsonObject>& OutResult)
{
	int32 ObjectDelimiter = INDEX_NONE;
	if (RequestedPath.FindLastChar(TCHAR('.'), ObjectDelimiter))
	{
		OutPackageName = RequestedPath.Left(ObjectDelimiter);
		OutAssetName = RequestedPath.Mid(ObjectDelimiter + 1);
		if (OutAssetName != FPackageName::GetLongPackageAssetName(OutPackageName))
		{
			OutResult = StructureError(
				TEXT("INVALID_ARGUMENT"),
				TEXT("asset_path object name must match its long package asset name."));
			return false;
		}
	}
	else
	{
		OutPackageName = RequestedPath;
		OutAssetName = FPackageName::GetLongPackageAssetName(OutPackageName);
	}

	if (!OutPackageName.StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive)
		|| !FPackageName::IsValidLongPackageName(OutPackageName)
		|| OutAssetName.IsEmpty()
		|| !FName::IsValidXName(OutAssetName, FString(INVALID_OBJECTNAME_CHARACTERS)))
	{
		OutResult = StructureError(
			TEXT("TARGET_NOT_PROJECT_ASSET"),
			TEXT("asset_path must be a valid /Game/ long package path."));
		return false;
	}

	OutObjectPath = FString::Printf(TEXT("%s.%s"), *OutPackageName, *OutAssetName);
	UPackage* ExistingPackage = FindPackage(nullptr, *OutPackageName);
	if (FPackageName::DoesPackageExist(OutPackageName)
		|| (ExistingPackage && FindObject<UObject>(ExistingPackage, *OutAssetName)))
	{
		OutResult = StructureError(
			TEXT("ASSET_ALREADY_EXISTS"),
			FString::Printf(
				TEXT("Destination package already exists: %s. Creation is add-only; choose a different path."),
				*OutPackageName));
		return false;
	}
	return true;
}

void DiscardCreatedAsset(UObject& Asset, UPackage& Package, const bool bPackageWasDirty)
{
	FAssetRegistryModule::AssetDeleted(&Asset);
	Asset.ClearFlags(RF_Public | RF_Standalone);
	Asset.Rename(
		nullptr,
		GetTransientPackage(),
		REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
	Asset.MarkAsGarbage();
	Package.SetDirtyFlag(bPackageWasDirty);
}

int32 CountEmitterModules(const FVersionedNiagaraEmitterData& Data)
{
	UNiagaraGraph* Graph = GetGraphForSource(Data.GraphSource);
	if (!Graph)
	{
		return 0;
	}

	int32 ModuleCount = 0;
	for (const FStageRequest& Stage : BuildEmitterStages(Data))
	{
		if (UNiagaraNodeOutput* Output = Graph->FindEquivalentOutputNode(Stage.Usage, Stage.UsageId))
		{
			ModuleCount += ReadOrderedModuleNodes(*Output).Num();
		}
	}
	return ModuleCount;
}

UNiagaraSystem* LoadEditableSystem(
	const FString& AssetPath,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!AssetPath.StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive))
	{
		OutResult = StructureError(
			TEXT("TARGET_NOT_PROJECT_ASSET"),
			TEXT("Only /Game/ project Niagara Systems may be edited."));
		return nullptr;
	}

	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *AssetPath);
	if (!System)
	{
		OutResult = StructureError(
			TEXT("ASSET_NOT_FOUND"),
			FString::Printf(TEXT("Could not load UNiagaraSystem at: %s"), *AssetPath));
		return nullptr;
	}

	UPackage* Package = System->GetOutermost();
	FString Filename;
	if (!Package)
	{
		OutResult = StructureError(TEXT("ASSET_NOT_FOUND"), TEXT("The Niagara System has no package."));
		return nullptr;
	}
	if (FPackageName::DoesPackageExist(Package->GetName(), &Filename)
		&& !Filename.IsEmpty()
		&& IFileManager::Get().IsReadOnly(*Filename))
	{
		OutResult = StructureError(
			TEXT("TARGET_READ_ONLY"),
			TEXT("The target Niagara System package is read-only and cannot be edited."));
		return nullptr;
	}
	return System;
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

bool SystemCompileFailed(UNiagaraSystem& System, FString& OutDetail)
{
	if (ScriptCompileFailed(System.GetSystemSpawnScript(), OutDetail)
		|| ScriptCompileFailed(System.GetSystemUpdateScript(), OutDetail))
	{
		return true;
	}

	for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
	{
		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		const FVersionedNiagaraEmitterData* Data = Instance.Emitter ? Instance.GetEmitterData() : nullptr;
		if (!Data)
		{
			continue;
		}
		TArray<UNiagaraScript*> Scripts;
		Data->GetScripts(Scripts, /*bCompilableOnly=*/true, /*bEnabledOnly=*/false);
		for (const UNiagaraScript* Script : Scripts)
		{
			if (ScriptCompileFailed(Script, OutDetail))
			{
				return true;
			}
		}
	}
	return false;
}

/**
 * Reverts the transaction just committed by this synchronous tool call.
 *
 * The exported add APIs participate in editor transactions and update editor-only graph data that their
 * runtime removal counterparts do not fully clean. Undoing the just-finished transaction is therefore the
 * exact inverse, including the overview graph for an emitter and the parameter-map links for a module.
 */
bool UndoLastEdit(UNiagaraSystem& System)
{
	if (!GEditor || !GEditor->UndoTransaction())
	{
		return false;
	}
	System.RequestCompile(false, nullptr, nullptr);
	System.WaitForCompilationComplete(false, false);
	return true;
}

void SafeBreakPinLinks(UEdGraphPin* Pin)
{
	if (!Pin || !Pin->GetOwningNodeUnchecked())
	{
		return;
	}
	const TArray<UEdGraphPin*> Snapshot = Pin->LinkedTo;
	for (UEdGraphPin* Linked : Snapshot)
	{
		if (Linked && Linked->GetOwningNodeUnchecked())
		{
			Pin->BreakLinkTo(Linked);
		}
		else
		{
			Pin->LinkedTo.Remove(Linked);
		}
	}
}

bool CompileAndMaybeSave(
	UNiagaraSystem& System,
	const bool bSaveAsset,
	const FString& FailureSubject,
	TSharedPtr<FJsonObject>& OutResult)
{
	System.RequestCompile(false, nullptr, nullptr);
	System.WaitForCompilationComplete(false, false);

	if (System.HasOutstandingCompilationRequests())
	{
		const bool bRolledBack = UndoLastEdit(System);
		OutResult = StructureError(
			TEXT("COMPILE_PENDING"),
			FString::Printf(
				TEXT("The edit of %s did not finish compiling; rollback %s."),
				*FailureSubject, bRolledBack ? TEXT("succeeded") : TEXT("failed")));
		OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
		return false;
	}

	FString CompileDetail;
	if (SystemCompileFailed(System, CompileDetail))
	{
		// Preserve the failed candidate's diagnostics before rollback recompiles the source.
		auto FailedCompile = VFXForgeNiagaraCompileMessages::ReadSystem(System);
		FailedCompile->SetStringField(TEXT("capture_phase"), TEXT("failed_candidate_before_rollback"));
		const bool bRolledBack = UndoLastEdit(System);
		OutResult = StructureError(
			TEXT("COMPILE_ERRORS"),
			FString::Printf(
				TEXT("Niagara compilation failed after editing %s (%s); rollback %s."),
				*FailureSubject, *CompileDetail, bRolledBack ? TEXT("succeeded") : TEXT("failed")));
		OutResult->SetObjectField(TEXT("compile_diagnostics"), FailedCompile);
		OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
		return false;
	}

	if (bSaveAsset
		&& !UEditorLoadingAndSavingUtils::SavePackages({ System.GetOutermost() }, /*bOnlyDirty=*/false))
	{
		const bool bRolledBack = UndoLastEdit(System);
		OutResult = StructureError(
			TEXT("SAVE_FAILED"),
			FString::Printf(
				TEXT("Saving after editing %s failed; rollback %s."),
				*FailureSubject, bRolledBack ? TEXT("succeeded") : TEXT("failed")));
		OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
		return false;
	}
	return true;
}

struct FResolvedStage
{
	UNiagaraGraph* Graph = nullptr;
	UNiagaraNodeOutput* Output = nullptr;
	UNiagaraScript* OwningScript = nullptr;
	FGuid EmitterHandleId;
	ENiagaraScriptUsage Usage = ENiagaraScriptUsage::Function;
	FGuid UsageId;
	FString EmitterDisplayName;
	FString StageLabel;
};

bool ResolveStage(
	UNiagaraSystem& System,
	const FString& EmitterName,
	const FString& StageLabel,
	FResolvedStage& OutStage,
	TSharedPtr<FJsonObject>& OutResult)
{
	bool bEmitterFound = false;
	if (NamesEqual(EmitterName, TEXT("System")))
	{
		bEmitterFound = true;
		const TArray<FStageRequest> SystemStages =
		{
			{ TEXT("SystemSpawn"), ENiagaraScriptUsage::SystemSpawnScript, FGuid() },
			{ TEXT("SystemUpdate"), ENiagaraScriptUsage::SystemUpdateScript, FGuid() },
		};
		UNiagaraScript* SpawnScript = System.GetSystemSpawnScript();
		// Assigned before the stage loop, matching the emitter branch below: leaving it null when only the
		// stage label failed to match would report STAGE_GRAPH_UNAVAILABLE for what is a bad stage name.
		OutStage.Graph = SpawnScript ? GetGraphForSource(SpawnScript->GetLatestSource()) : nullptr;
		OutStage.EmitterDisplayName = TEXT("System");
		for (const FStageRequest& Stage : SystemStages)
		{
			if (!NamesEqual(StageLabel, Stage.Label))
			{
				continue;
			}
			OutStage.Output = OutStage.Graph
				? OutStage.Graph->FindEquivalentOutputNode(Stage.Usage, Stage.UsageId)
				: nullptr;
			OutStage.OwningScript = Stage.Usage == ENiagaraScriptUsage::SystemSpawnScript
				? System.GetSystemSpawnScript()
				: System.GetSystemUpdateScript();
			OutStage.Usage = Stage.Usage;
			OutStage.UsageId = Stage.UsageId;
			OutStage.StageLabel = Stage.Label;
			break;
		}
	}
	else
	{
		for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
		{
			const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
			const FString HandleName = Handle.GetName().ToString();
			const FString UniqueName = Instance.Emitter ? Instance.Emitter->GetUniqueEmitterName() : FString();
			if (!NamesEqual(EmitterName, HandleName)
				&& !(!UniqueName.IsEmpty() && NamesEqual(EmitterName, UniqueName)))
			{
				continue;
			}

			bEmitterFound = true;
			const FVersionedNiagaraEmitterData* Data = Instance.Emitter ? Instance.GetEmitterData() : nullptr;
			UNiagaraGraph* Graph = Data ? GetGraphForSource(Data->GraphSource) : nullptr;
			OutStage.Graph = Graph;
			OutStage.EmitterHandleId = Handle.GetId();
			OutStage.EmitterDisplayName = HandleName;
			for (const FStageRequest& Stage : Data ? BuildEmitterStages(*Data) : TArray<FStageRequest>())
			{
				if (!NamesEqual(StageLabel, Stage.Label))
				{
					continue;
				}
				OutStage.Output = Graph ? Graph->FindEquivalentOutputNode(Stage.Usage, Stage.UsageId) : nullptr;
				OutStage.OwningScript = Data ? Data->GetScript(Stage.Usage, Stage.UsageId) : nullptr;
				OutStage.Usage = Stage.Usage;
				OutStage.UsageId = Stage.UsageId;
				OutStage.StageLabel = Stage.Label;
				break;
			}
			break;
		}
	}

	if (!bEmitterFound)
	{
		OutResult = StructureError(
			TEXT("EMITTER_NOT_FOUND"),
			FString::Printf(TEXT("No emitter named %s was found."), *EmitterName));
		return false;
	}
	if (!OutStage.Graph)
	{
		OutResult = StructureError(
			TEXT("STAGE_GRAPH_UNAVAILABLE"),
			FString::Printf(
				TEXT("Emitter %s does not expose an editable Niagara graph."),
				*EmitterName));
		return false;
	}
	if (!OutStage.Output)
	{
		OutResult = StructureError(
			TEXT("STAGE_NOT_FOUND"),
			FString::Printf(
				TEXT("No stage named %s was found on %s."),
				*StageLabel, *EmitterName));
		return false;
	}
	if (!OutStage.OwningScript)
	{
		OutResult = StructureError(
			TEXT("STAGE_SCRIPT_UNAVAILABLE"),
			FString::Printf(TEXT("Stage %s of %s has no owning script."), *StageLabel, *EmitterName));
		return false;
	}
	return true;
}

bool ReadRequiredModuleIndex(
	const TSharedPtr<FJsonObject>& Input,
	const TCHAR* FieldName,
	int32& OutIndex,
	TSharedPtr<FJsonObject>& OutResult)
{
	double Requested = 0.0;
	if (!Input->TryGetNumberField(FieldName, Requested)
		|| !FMath::IsFinite(Requested)
		|| Requested < 0.0
		|| FMath::FloorToDouble(Requested) != Requested
		|| Requested > static_cast<double>(MAX_int32))
	{
		OutResult = StructureError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(TEXT("%s is required and must be a whole number of 0 or more."), FieldName));
		return false;
	}
	OutIndex = FMath::FloorToInt(Requested);
	return true;
}

FString GetModuleScriptPath(const UNiagaraNodeFunctionCall& Module)
{
	if (Module.FunctionScript)
	{
		return Module.FunctionScript->GetPathName();
	}
	return Module.FunctionScriptAssetObjectPath.ToString();
}

UEdGraphPin* FindParameterMapInputPinMutable(UNiagaraNode& Node)
{
	return const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(Node));
}

UEdGraphPin* FindParameterMapOutputPinMutable(UNiagaraNode& Node)
{
	TArray<UEdGraphPin*> OutputPins;
	Node.GetOutputPins(OutputPins);
	for (UEdGraphPin* Pin : OutputPins)
	{
		if (Pin && UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == FNiagaraTypeDefinition::GetParameterMapDef())
		{
			return Pin;
		}
	}
	return nullptr;
}

struct FModuleGraphGroup
{
	TArray<UNiagaraNode*> MainChainNodes;
	TSet<UNiagaraNode*> InputCandidates;
	UEdGraphPin* PreviousOutput = nullptr;
	UEdGraphPin* StartInput = nullptr;
	UEdGraphPin* EndOutput = nullptr;
	UEdGraphPin* NextInput = nullptr;
};

void GatherInputCandidates(UNiagaraNode& Node, TSet<UNiagaraNode*>& OutCandidates)
{
	if (OutCandidates.Contains(&Node) || Node.IsA<UNiagaraNodeOutput>())
	{
		return;
	}
	OutCandidates.Add(&Node);
	for (UEdGraphPin* Pin : Node.Pins)
	{
		if (!Pin || Pin->Direction != EGPD_Input
			|| UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == FNiagaraTypeDefinition::GetParameterMapDef())
		{
			continue;
		}
		for (UEdGraphPin* Linked : Pin->LinkedTo)
		{
			if (Linked)
			{
				if (UNiagaraNode* Upstream = Cast<UNiagaraNode>(Linked->GetOwningNode()))
				{
					GatherInputCandidates(*Upstream, OutCandidates);
				}
			}
		}
	}
}

bool ResolveModuleGraphGroup(
	UNiagaraNodeFunctionCall& Module,
	FModuleGraphGroup& OutGroup,
	TSharedPtr<FJsonObject>& OutResult)
{
	UNiagaraNode* Current = &Module;
	while (Current)
	{
		OutGroup.MainChainNodes.Insert(Current, 0);
		UEdGraphPin* Input = FindParameterMapInputPinMutable(*Current);
		if (!Input || Input->LinkedTo.Num() != 1 || !Input->LinkedTo[0])
		{
			OutResult = StructureError(TEXT("STACK_GRAPH_INVALID"), TEXT("The selected module group has no single parameter-map input link."));
			return false;
		}
		UNiagaraNode* Upstream = Cast<UNiagaraNode>(Input->LinkedTo[0]->GetOwningNode());
		if (!Upstream)
		{
			OutResult = StructureError(TEXT("STACK_GRAPH_INVALID"), TEXT("The selected module group links from a non-Niagara node."));
			return false;
		}
		if (Upstream->IsA<UNiagaraNodeFunctionCall>() || Upstream->IsA<UNiagaraNodeInput>())
		{
			OutGroup.PreviousOutput = Input->LinkedTo[0];
			OutGroup.StartInput = Input;
			break;
		}
		Current = Upstream;
	}

	OutGroup.EndOutput = FindParameterMapOutputPinMutable(Module);
	if (!OutGroup.EndOutput || OutGroup.EndOutput->LinkedTo.Num() != 1 || !OutGroup.EndOutput->LinkedTo[0])
	{
		OutResult = StructureError(TEXT("STACK_GRAPH_INVALID"), TEXT("The selected module has no single parameter-map output link."));
		return false;
	}
	OutGroup.NextInput = OutGroup.EndOutput->LinkedTo[0];

	TSet<UNiagaraNode*> MainSet;
	for (UNiagaraNode* MainNode : OutGroup.MainChainNodes)
	{
		if (MainNode) MainSet.Add(MainNode);
	}
	for (UNiagaraNode* GroupNode : OutGroup.MainChainNodes)
	{
		if (!GroupNode)
		{
			continue;
		}
		for (UEdGraphPin* Pin : GroupNode->Pins)
		{
			if (!Pin || Pin->Direction != EGPD_Input
				|| UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == FNiagaraTypeDefinition::GetParameterMapDef())
			{
				continue;
			}
			for (UEdGraphPin* Linked : Pin->LinkedTo)
			{
				UNiagaraNode* Candidate = Linked ? Cast<UNiagaraNode>(Linked->GetOwningNode()) : nullptr;
				if (Candidate && !MainSet.Contains(Candidate))
				{
					GatherInputCandidates(*Candidate, OutGroup.InputCandidates);
				}
			}
		}
	}
	return true;
}

void ReconnectWithoutGroup(FModuleGraphGroup& Group)
{
	Group.PreviousOutput->BreakLinkTo(Group.StartInput);
	Group.EndOutput->BreakLinkTo(Group.NextInput);
	Group.PreviousOutput->MakeLinkTo(Group.NextInput);
}

void RestoreDetachedGroup(FModuleGraphGroup& Group)
{
	Group.PreviousOutput->BreakLinkTo(Group.NextInput);
	Group.PreviousOutput->MakeLinkTo(Group.StartInput);
	Group.EndOutput->MakeLinkTo(Group.NextInput);
}

void GatherReachableNodes(UNiagaraNode& Node, TSet<UNiagaraNode*>& OutReachable)
{
	if (OutReachable.Contains(&Node))
	{
		return;
	}
	OutReachable.Add(&Node);
	for (UEdGraphPin* Pin : Node.Pins)
	{
		if (!Pin || Pin->Direction != EGPD_Input)
		{
			continue;
		}
		for (UEdGraphPin* Linked : Pin->LinkedTo)
		{
			if (Linked)
			{
				if (UNiagaraNode* Upstream = Cast<UNiagaraNode>(Linked->GetOwningNode()))
				{
					GatherReachableNodes(*Upstream, OutReachable);
				}
			}
		}
	}
}

void DestroyRemovedModuleGroup(UNiagaraGraph& Graph, FModuleGraphGroup& Group)
{
	TSet<UNiagaraNode*> Reachable;
	for (UEdGraphNode* Node : Graph.Nodes)
	{
		if (UNiagaraNodeOutput* Output = Cast<UNiagaraNodeOutput>(Node))
		{
			GatherReachableNodes(*Output, Reachable);
		}
	}
	for (UNiagaraNode* Candidate : Group.InputCandidates)
	{
		if (Candidate && !Reachable.Contains(Candidate))
		{
			Candidate->Modify();
			Candidate->DestroyNode();
		}
	}
	for (int32 Index = Group.MainChainNodes.Num() - 1; Index >= 0; --Index)
	{
		if (UNiagaraNode* Node = Group.MainChainNodes[Index])
		{
			Node->Modify();
			Node->DestroyNode();
		}
	}
	Graph.NotifyGraphChanged();
}

bool ResolveIndexedModule(
	UNiagaraSystem& System,
	const FString& EmitterName,
	const FString& StageLabel,
	const int32 ModuleIndex,
	const FString& ExpectedScriptPath,
	FResolvedStage& OutStage,
	UNiagaraNodeFunctionCall*& OutModule,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!ResolveStage(System, EmitterName, StageLabel, OutStage, OutResult))
	{
		return false;
	}
	const TArray<UNiagaraNodeFunctionCall*> Modules = ReadOrderedModuleNodes(*OutStage.Output);
	if (!Modules.IsValidIndex(ModuleIndex) || !Modules[ModuleIndex])
	{
		OutResult = StructureError(
			TEXT("MODULE_NOT_FOUND"),
			FString::Printf(TEXT("Stage %s has %d module(s); index %d is invalid."), *StageLabel, Modules.Num(), ModuleIndex));
		return false;
	}
	OutModule = Modules[ModuleIndex];
	const FString ActualScriptPath = GetModuleScriptPath(*OutModule);
	if (!NamesEqual(ActualScriptPath, ExpectedScriptPath))
	{
		OutResult = StructureError(
			TEXT("PRECONDITION_FAILED"),
			FString::Printf(
				TEXT("Module %d uses %s, not expected %s. Re-inspect before mutating the stack."),
				ModuleIndex, *ActualScriptPath, *ExpectedScriptPath));
		return false;
	}
	return true;
}

bool CollectModuleGroupNodesLocal(
	UNiagaraNodeFunctionCall& Module,
	TArray<UNiagaraNode*>& OutGroupNodes,
	TSharedPtr<FJsonObject>& OutError)
{
	FModuleGraphGroup Group;
	if (!ResolveModuleGraphGroup(Module, Group, OutError))
	{
		return false;
	}

	TArray<UNiagaraNode*> StartNodes;
	if (Group.PreviousOutput)
	{
		for (UEdGraphPin* LinkedPin : Group.PreviousOutput->LinkedTo)
		{
			if (LinkedPin && LinkedPin->GetOwningNode())
			{
				if (UNiagaraNode* StartNode = Cast<UNiagaraNode>(LinkedPin->GetOwningNode()))
				{
					StartNodes.AddUnique(StartNode);
				}
			}
		}
	}
	if (StartNodes.IsEmpty() && Group.StartInput && Group.StartInput->GetOwningNode())
	{
		if (UNiagaraNode* StartNode = Cast<UNiagaraNode>(Group.StartInput->GetOwningNode()))
		{
			StartNodes.AddUnique(StartNode);
		}
	}
	if (StartNodes.IsEmpty())
	{
		OutError = StructureError(TEXT("STACK_GRAPH_INVALID"), TEXT("The module group has no valid start nodes."));
		return false;
	}

	TArray<UNiagaraNode*> ToVisit = StartNodes;
	TSet<UNiagaraNode*> Visited;
	bool bReachedEnd = false;
	int32 IterationCount = 0;
	const int32 MaxIterations = 128;

	while (ToVisit.Num() > 0)
	{
		if (++IterationCount > MaxIterations)
		{
			OutError = StructureError(TEXT("STACK_GRAPH_INVALID"), TEXT("Cycle or excessive depth detected in module graph group."));
			return false;
		}

		UNiagaraNode* CurrentNode = ToVisit[0];
		ToVisit.RemoveAt(0);

		if (Visited.Contains(CurrentNode))
		{
			continue;
		}
		Visited.Add(CurrentNode);
		OutGroupNodes.Add(CurrentNode);

		if (CurrentNode == &Module)
		{
			bReachedEnd = true;
		}

		const UEdGraphPin* ParameterMapInputPin = VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*CurrentNode);
		for (UEdGraphPin* Pin : CurrentNode->Pins)
		{
			if (!ParameterMapInputPin || !Pin || Pin->Direction != EGPD_Input || Pin == ParameterMapInputPin)
			{
				continue;
			}
			for (UEdGraphPin* LinkedPin : Pin->LinkedTo)
			{
				if (LinkedPin && LinkedPin->GetOwningNode())
				{
					if (UNiagaraNode* LinkedInputNode = Cast<UNiagaraNode>(LinkedPin->GetOwningNode()))
					{
						if (!Visited.Contains(LinkedInputNode) && !ToVisit.Contains(LinkedInputNode))
						{
							OutGroupNodes.AddUnique(LinkedInputNode);
							Visited.Add(LinkedInputNode);
						}
					}
				}
			}
		}

		if (CurrentNode != &Module)
		{
			for (UEdGraphPin* OutputPin : CurrentNode->Pins)
			{
				if (!OutputPin || OutputPin->Direction != EGPD_Output)
				{
					continue;
				}
				for (UEdGraphPin* LinkedPin : OutputPin->LinkedTo)
				{
					if (LinkedPin && LinkedPin->GetOwningNode())
					{
						if (UNiagaraNode* NextNode = Cast<UNiagaraNode>(LinkedPin->GetOwningNode()))
						{
							if (!Visited.Contains(NextNode) && !ToVisit.Contains(NextNode))
							{
								ToVisit.Add(NextNode);
							}
						}
					}
				}
			}
		}
	}

	if (!bReachedEnd)
	{
		OutError = StructureError(TEXT("STACK_GRAPH_INVALID"), TEXT("The module group does not reach the expected module node."));
		return false;
	}

	for (UNiagaraNode* Node : OutGroupNodes)
	{
		if (Node && Node != &Module)
		{
			for (UEdGraphPin* Pin : Node->Pins)
			{
				if (Pin && Pin->Direction == EGPD_Output && Pin != Group.EndOutput)
				{
					for (UEdGraphPin* Linked : Pin->LinkedTo)
					{
						if (Linked && Linked->GetOwningNode())
						{
							UNiagaraNode* Owning = Cast<UNiagaraNode>(Linked->GetOwningNode());
							if (Owning && !Visited.Contains(Owning))
							{
								OutError = StructureError(
									TEXT("AMBIGUOUS_MODULE_TOPOLOGY"),
									TEXT("Module group node writes to nodes outside the module stack group."));
								return false;
							}
						}
					}
				}
			}
		}
	}

	return true;
}

struct FGroupRISnapshot
{
	UNiagaraScript* Script = nullptr;
	FNiagaraVariable Variable;
	TArray<uint8> Bytes;
	bool bRequirePreservation = true;
};

void SnapshotGroupRapidIterationConstants(
	UNiagaraSystem& System,
	const FResolvedStage& Target,
	const TArray<UNiagaraNode*>& GroupNodes,
	TArray<FGroupRISnapshot>& OutSnapshots)
{
	TSet<FString> GroupFunctionNames;
	for (UNiagaraNode* Node : GroupNodes)
	{
		if (UNiagaraNodeFunctionCall* FnCall = Cast<UNiagaraNodeFunctionCall>(Node))
		{
			GroupFunctionNames.Add(FnCall->GetFunctionName());
		}
	}

	TArray<UNiagaraScript*> AffectedScripts;
	if (Target.OwningScript)
	{
		AffectedScripts.AddUnique(Target.OwningScript);
	}
	if (UNiagaraScript* SpawnScript = System.GetSystemSpawnScript())
	{
		AffectedScripts.AddUnique(SpawnScript);
	}
	if (UNiagaraScript* UpdateScript = System.GetSystemUpdateScript())
	{
		AffectedScripts.AddUnique(UpdateScript);
	}

	const UNiagaraScript* NonAuthoritativeGpuSpawnScript = nullptr;
	for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
	{
		if (Handle.GetId() == Target.EmitterHandleId)
		{
			if (const FVersionedNiagaraEmitterData* EmitterData = Handle.GetInstance().GetEmitterData())
			{
				TArray<UNiagaraScript*> EmitterScripts;
				EmitterData->GetScripts(EmitterScripts, false);
				for (UNiagaraScript* Script : EmitterScripts)
				{
					if (Script)
					{
						AffectedScripts.AddUnique(Script);
					}
				}

				// On GPU compute emitters, ParticleUpdate RI dependencies route to GPUComputeScript
				// (NiagaraSystem.cpp:3745). CleanUpOldAndInitializeNewRapidIterationParameters (NiagaraCommon.cpp:1648)
				// legitimately removes temporary ParticleUpdate copies from SpawnScript.
				// We keep the SpawnScript snapshot for rollback restoration, but classify it as non-authoritative
				// for post-compile survival verification.
				if (EmitterData->SimTarget == ENiagaraSimTarget::GPUComputeSim &&
					Target.Usage == ENiagaraScriptUsage::ParticleUpdateScript)
				{
					NonAuthoritativeGpuSpawnScript = EmitterData->SpawnScriptProps.Script;
				}
			}
			break;
		}
	}

	for (UNiagaraScript* Script : AffectedScripts)
	{
		if (!Script)
		{
			continue;
		}
		for (const FNiagaraVariableWithOffset& VarWithOffset : Script->RapidIterationParameters.ReadParameterVariables())
		{
			const FString VarName = VarWithOffset.GetName().ToString();
			bool bMatchesGroup = false;
			for (const FString& FnName : GroupFunctionNames)
			{
				if (VarName.Contains(TEXT(".") + FnName + TEXT(".")))
				{
					bMatchesGroup = true;
					break;
				}
			}
			if (bMatchesGroup)
			{
				FNiagaraVariable Var(VarWithOffset.GetType(), VarWithOffset.GetName());
				if (const uint8* Data = Script->RapidIterationParameters.GetParameterData(Var))
				{
					FGroupRISnapshot Snapshot;
					Snapshot.Script = Script;
					Snapshot.Variable = Var;
					Snapshot.Bytes.Append(Data, Var.GetType().GetSize());
					if (NonAuthoritativeGpuSpawnScript && Script == NonAuthoritativeGpuSpawnScript)
					{
						// Derived temporary copy on SpawnScript for a ParticleUpdate module in GPUComputeSim;
						// preserved for rollback restoration, but skip post-compile survival requirement.
						Snapshot.bRequirePreservation = false;
					}
					OutSnapshots.Add(MoveTemp(Snapshot));
				}
			}
		}
	}
}
} // namespace

bool FVFXForgeNiagaraStructureOperations::CreateSystem(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = StructureError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara edits must run on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}

	FString RequestedPath;
	if (!Input->TryGetStringField(TEXT("asset_path"), RequestedPath) || RequestedPath.IsEmpty())
	{
		OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("asset_path is a required non-empty string."));
		return false;
	}
	bool bSaveAsset = false;
	if (!ReadSaveFlag(Input, bSaveAsset, OutResult))
	{
		return false;
	}
	FString PackageName;
	FString AssetName;
	FString ObjectPath;
	if (!ResolveCreatePath(RequestedPath, PackageName, AssetName, ObjectPath, OutResult))
	{
		return false;
	}

	UPackage* Package = CreatePackage(*PackageName);
	if (!Package)
	{
		OutResult = StructureError(TEXT("CREATE_FAILED"), TEXT("The Niagara System package could not be created."));
		return false;
	}
	const bool bPackageWasDirty = Package->IsDirty();
	UNiagaraSystem* System = NewObject<UNiagaraSystem>(
		Package, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
	if (!System)
	{
		Package->SetDirtyFlag(bPackageWasDirty);
		OutResult = StructureError(TEXT("CREATE_FAILED"), TEXT("The UNiagaraSystem could not be created."));
		return false;
	}

	UNiagaraSystemFactoryNew::InitializeSystem(System, /*bCreateDefaultNodes=*/true);
	System->PostEditChange();
	FAssetRegistryModule::AssetCreated(System);
	System->RequestCompile(false, nullptr, nullptr);
	System->WaitForCompilationComplete(false, false);

	if (System->HasOutstandingCompilationRequests())
	{
		DiscardCreatedAsset(*System, *Package, bPackageWasDirty);
		OutResult = StructureError(
			TEXT("COMPILE_PENDING"),
			TEXT("The new Niagara System still had outstanding compilation requests and was discarded."));
		return false;
	}
	FString CompileDetail;
	if (SystemCompileFailed(*System, CompileDetail))
	{
		DiscardCreatedAsset(*System, *Package, bPackageWasDirty);
		OutResult = StructureError(
			TEXT("COMPILE_ERRORS"),
			FString::Printf(TEXT("The new Niagara System failed compilation (%s) and was discarded."), *CompileDetail));
		return false;
	}

	bool bSaved = false;
	if (bSaveAsset)
	{
		bSaved = UEditorLoadingAndSavingUtils::SavePackages({ Package }, /*bOnlyDirty=*/false);
		if (!bSaved)
		{
			DiscardCreatedAsset(*System, *Package, bPackageWasDirty);
			OutResult = StructureError(
				TEXT("SAVE_FAILED"),
				TEXT("Niagara System creation was rolled back because its package could not be saved."));
			return false;
		}
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), ObjectPath);
	OutResult->SetStringField(TEXT("asset_type"), TEXT("NiagaraSystem"));
	OutResult->SetNumberField(TEXT("emitter_count"), System->GetEmitterHandles().Num());
	OutResult->SetStringField(TEXT("compile_status"), TEXT("compiled"));
	OutResult->SetBoolField(TEXT("default_system_nodes"), true);
	OutResult->SetBoolField(TEXT("saved"), bSaved);
	OutResult->SetBoolField(TEXT("package_dirty"), Package->IsDirty());
	return true;
}

bool FVFXForgeNiagaraStructureOperations::CreateEmitter(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = StructureError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara edits must run on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}

	FString RequestedPath;
	if (!Input->TryGetStringField(TEXT("asset_path"), RequestedPath) || RequestedPath.IsEmpty())
	{
		OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("asset_path is a required non-empty string."));
		return false;
	}
	bool bSaveAsset = false;
	if (!ReadSaveFlag(Input, bSaveAsset, OutResult))
	{
		return false;
	}
	const TSharedPtr<FJsonValue> DefaultsField = Input->TryGetField(TEXT("add_default_modules_and_renderer"));
	bool bAddDefaults = false;
	if (!DefaultsField.IsValid()
		|| DefaultsField->Type != EJson::Boolean
		|| !DefaultsField->TryGetBool(bAddDefaults))
	{
		OutResult = StructureError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("add_default_modules_and_renderer is required and must be a boolean."));
		return false;
	}

	FString PackageName;
	FString AssetName;
	FString ObjectPath;
	if (!ResolveCreatePath(RequestedPath, PackageName, AssetName, ObjectPath, OutResult))
	{
		return false;
	}

	UPackage* Package = CreatePackage(*PackageName);
	if (!Package)
	{
		OutResult = StructureError(TEXT("CREATE_FAILED"), TEXT("The Niagara Emitter package could not be created."));
		return false;
	}
	const bool bPackageWasDirty = Package->IsDirty();
	UNiagaraEmitter* Emitter = NewObject<UNiagaraEmitter>(
		Package, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
	if (!Emitter)
	{
		Package->SetDirtyFlag(bPackageWasDirty);
		OutResult = StructureError(TEXT("CREATE_FAILED"), TEXT("The UNiagaraEmitter could not be created."));
		return false;
	}

	UNiagaraEmitterFactoryNew::InitializeEmitter(Emitter, bAddDefaults);
	FAssetRegistryModule::AssetCreated(Emitter);
	const FGuid VersionGuid = Emitter->GetExposedVersion().VersionGuid;
	FVersionedNiagaraEmitterData* Data = Emitter->GetEmitterData(VersionGuid);
	if (!VersionGuid.IsValid() || !Data || !GetGraphForSource(Data->GraphSource))
	{
		DiscardCreatedAsset(*Emitter, *Package, bPackageWasDirty);
		OutResult = StructureError(
			TEXT("CREATE_FAILED"),
			TEXT("The new Niagara Emitter did not expose a valid editable graph and was discarded."));
		return false;
	}

	const int32 RendererCount = Data->GetRenderers().Num();
	const int32 ModuleCount = CountEmitterModules(*Data);
	if (bAddDefaults && RendererCount == 0)
	{
		DiscardCreatedAsset(*Emitter, *Package, bPackageWasDirty);
		OutResult = StructureError(
			TEXT("DEFAULT_TEMPLATE_INVALID"),
			TEXT("The engine default emitter template created no renderer, so the incomplete emitter was discarded."));
		return false;
	}

	int32 ResolvedMaterialRendererCount = 0;
	if (bAddDefaults)
	{
		UMaterialInterface* DefaultSpriteMaterial = Cast<UMaterialInterface>(
			GetDefault<UNiagaraEditorSettings>()->DefaultSpriteRendererMaterial.TryLoad());
		if (!DefaultSpriteMaterial)
		{
			DefaultSpriteMaterial = LoadObject<UMaterialInterface>(
				nullptr,
				TEXT("/Niagara/DefaultAssets/DefaultSpriteMaterial.DefaultSpriteMaterial"));
		}

		for (UNiagaraRendererProperties* Renderer : Data->GetRenderers())
		{
			UNiagaraSpriteRendererProperties* SpriteRenderer =
				Cast<UNiagaraSpriteRendererProperties>(Renderer);
			if (!SpriteRenderer)
			{
				continue;
			}
			if (!SpriteRenderer->Material && DefaultSpriteMaterial)
			{
				SpriteRenderer->Modify();
				SpriteRenderer->Material = DefaultSpriteMaterial;
			}
			if (SpriteRenderer->Material)
			{
				++ResolvedMaterialRendererCount;
			}
		}
		if (ResolvedMaterialRendererCount == 0)
		{
			DiscardCreatedAsset(*Emitter, *Package, bPackageWasDirty);
			OutResult = StructureError(
				TEXT("DEFAULT_MATERIAL_NOT_FOUND"),
				TEXT("The default sprite emitter had no usable sprite material and was discarded."));
			return false;
		}
	}
	Emitter->PostEditChange();

	bool bSaved = false;
	if (bSaveAsset)
	{
		bSaved = UEditorLoadingAndSavingUtils::SavePackages({ Package }, /*bOnlyDirty=*/false);
		if (!bSaved)
		{
			DiscardCreatedAsset(*Emitter, *Package, bPackageWasDirty);
			OutResult = StructureError(
				TEXT("SAVE_FAILED"),
				TEXT("Niagara Emitter creation was rolled back because its package could not be saved."));
			return false;
		}
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), ObjectPath);
	OutResult->SetStringField(TEXT("asset_type"), TEXT("NiagaraEmitter"));
	OutResult->SetStringField(TEXT("template"), bAddDefaults ? TEXT("default_sprite") : TEXT("empty"));
	OutResult->SetNumberField(TEXT("module_count"), ModuleCount);
	OutResult->SetNumberField(TEXT("renderer_count"), RendererCount);
	OutResult->SetNumberField(TEXT("resolved_material_renderer_count"), ResolvedMaterialRendererCount);
	OutResult->SetStringField(TEXT("exposed_version_guid"), VersionGuid.ToString(EGuidFormats::DigitsWithHyphens));
	OutResult->SetBoolField(TEXT("saved"), bSaved);
	OutResult->SetBoolField(TEXT("package_dirty"), Package->IsDirty());
	return true;
}

bool FVFXForgeNiagaraStructureOperations::AddEmitter(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = StructureError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara edits must run on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}

	FString AssetPath;
	FString SourceEmitterPath;
	FString EmitterName;
	if (!Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty()
		|| !Input->TryGetStringField(TEXT("source_emitter_path"), SourceEmitterPath) || SourceEmitterPath.IsEmpty()
		|| !Input->TryGetStringField(TEXT("emitter_name"), EmitterName) || EmitterName.IsEmpty())
	{
		OutResult = StructureError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("asset_path, source_emitter_path and emitter_name are required non-empty strings."));
		return false;
	}
	if (EmitterName.Contains(TEXT("/")) || EmitterName.Contains(TEXT(".")) || EmitterName.Contains(TEXT(":")))
	{
		OutResult = StructureError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("emitter_name must be a plain handle name without path separators, dots or colons."));
		return false;
	}

	bool bSaveAsset = false;
	if (!ReadSaveFlag(Input, bSaveAsset, OutResult))
	{
		return false;
	}

	UNiagaraSystem* System = LoadEditableSystem(AssetPath, OutResult);
	if (!System)
	{
		return false;
	}
	UNiagaraEmitter* SourceEmitter = LoadObject<UNiagaraEmitter>(nullptr, *SourceEmitterPath);
	if (!SourceEmitter)
	{
		OutResult = StructureError(
			TEXT("SOURCE_EMITTER_NOT_FOUND"),
			FString::Printf(TEXT("Could not load UNiagaraEmitter at: %s"), *SourceEmitterPath));
		return false;
	}
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		if (NamesEqual(Handle.GetName().ToString(), EmitterName))
		{
			OutResult = StructureError(
				TEXT("EMITTER_ALREADY_EXISTS"),
				FString::Printf(TEXT("An emitter handle named %s already exists in %s."), *EmitterName, *AssetPath));
			return false;
		}
	}

	const int32 PreviousEmitterCount = System->GetEmitterHandles().Num();
	FGuid HandleId;
	{
		FScopedTransaction Transaction(LOCTEXT("AddNiagaraEmitter", "Add Niagara Emitter"));
		System->Modify();
		HandleId = FNiagaraEditorUtilities::AddEmitterToSystem(
			*System,
			*SourceEmitter,
			SourceEmitter->GetExposedVersion().VersionGuid,
			/*bCreateCopy=*/true);
		if (!HandleId.IsValid())
		{
			Transaction.Cancel();
			OutResult = StructureError(
				TEXT("EMITTER_ADD_FAILED"),
				FString::Printf(TEXT("Niagara rejected emitter %s."), *SourceEmitterPath));
			return false;
		}

		FNiagaraEmitterHandle* AddedHandle = System->GetEmitterHandles().FindByPredicate(
			[&HandleId](const FNiagaraEmitterHandle& Candidate) { return Candidate.GetId() == HandleId; });
		if (!AddedHandle)
		{
			Transaction.Cancel();
			OutResult = StructureError(
				TEXT("EMITTER_ADD_FAILED"),
				TEXT("The emitter was added but its handle could not be resolved."));
			return false;
		}
		AddedHandle->SetName(FName(*EmitterName), *System);
	}

	if (!CompileAndMaybeSave(*System, bSaveAsset, FString::Printf(TEXT("emitter %s"), *EmitterName), OutResult))
	{
		return false;
	}

	const FNiagaraEmitterHandle* AddedHandle = System->GetEmitterHandles().FindByPredicate(
		[&HandleId](const FNiagaraEmitterHandle& Candidate) { return Candidate.GetId() == HandleId; });
	if (!AddedHandle || System->GetEmitterHandles().Num() != PreviousEmitterCount + 1)
	{
		const bool bRolledBack = UndoLastEdit(*System);
		OutResult = StructureError(
			TEXT("VALUE_NOT_PERSISTED"),
			TEXT("The emitter add did not survive compile; the edit was rolled back."));
		OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
		return false;
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), AssetPath);
	OutResult->SetStringField(TEXT("source_emitter_path"), SourceEmitterPath);
	OutResult->SetStringField(TEXT("emitter_name"), AddedHandle->GetName().ToString());
	OutResult->SetStringField(TEXT("emitter_handle_id"), HandleId.ToString(EGuidFormats::DigitsWithHyphens));
	OutResult->SetNumberField(TEXT("previous_emitter_count"), PreviousEmitterCount);
	OutResult->SetNumberField(TEXT("emitter_count"), System->GetEmitterHandles().Num());
	OutResult->SetStringField(TEXT("compile_status"), TEXT("compiled"));
	OutResult->SetBoolField(TEXT("saved"), bSaveAsset);
	OutResult->SetBoolField(TEXT("package_dirty"), System->GetOutermost()->IsDirty());
	return true;
}

bool FVFXForgeNiagaraStructureOperations::CloneEmitterInstance(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = StructureError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara edits must run on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}

	FString AssetPath;
	FString SourceEmitterName;
	FString ExpectedSourceHandleIdText;
	FString EmitterName;
	bool bSaveAsset = false;
	if (!Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty()
		|| !Input->TryGetStringField(TEXT("source_emitter_name"), SourceEmitterName) || SourceEmitterName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("expected_source_emitter_handle_id"), ExpectedSourceHandleIdText) || ExpectedSourceHandleIdText.IsEmpty()
		|| !Input->TryGetStringField(TEXT("emitter_name"), EmitterName) || EmitterName.IsEmpty()
		|| !ReadSaveFlag(Input, bSaveAsset, OutResult))
	{
		if (!OutResult.IsValid())
		{
			OutResult = StructureError(
				TEXT("INVALID_ARGUMENT"),
				TEXT("asset_path, source_emitter_name, expected_source_emitter_handle_id, emitter_name and save_asset are required."));
		}
		return false;
	}
	if (EmitterName.Contains(TEXT("/")) || EmitterName.Contains(TEXT(".")) || EmitterName.Contains(TEXT(":")))
	{
		OutResult = StructureError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("emitter_name must be a plain handle name without path separators, dots or colons."));
		return false;
	}

	FGuid ExpectedSourceHandleId;
	if (!FGuid::Parse(ExpectedSourceHandleIdText, ExpectedSourceHandleId) || !ExpectedSourceHandleId.IsValid())
	{
		OutResult = StructureError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("expected_source_emitter_handle_id must be a valid non-zero GUID."));
		return false;
	}

	UNiagaraSystem* System = LoadEditableSystem(AssetPath, OutResult);
	if (!System)
	{
		return false;
	}

	const FNiagaraEmitterHandle* SourceHandle = nullptr;
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		if (NamesEqual(Handle.GetName().ToString(), EmitterName))
		{
			OutResult = StructureError(
				TEXT("EMITTER_ALREADY_EXISTS"),
				FString::Printf(TEXT("An emitter handle named %s already exists in %s."), *EmitterName, *AssetPath));
			return false;
		}
		if (NamesEqual(Handle.GetName().ToString(), SourceEmitterName))
		{
			if (SourceHandle)
			{
				OutResult = StructureError(
					TEXT("EMITTER_NAME_AMBIGUOUS"),
					FString::Printf(TEXT("More than one emitter is named %s."), *SourceEmitterName));
				return false;
			}
			SourceHandle = &Handle;
		}
	}
	if (!SourceHandle)
	{
		OutResult = StructureError(
			TEXT("EMITTER_NOT_FOUND"),
			FString::Printf(TEXT("No emitter handle named %s exists in %s."), *SourceEmitterName, *AssetPath));
		return false;
	}
	if (SourceHandle->GetId() != ExpectedSourceHandleId)
	{
		OutResult = StructureError(
			TEXT("STALE_EMITTER_HANDLE"),
			TEXT("The source emitter handle id no longer matches the inspected emitter."));
		return false;
	}
	if (SourceHandle->GetEmitterMode() != ENiagaraEmitterMode::Standard)
	{
		OutResult = StructureError(
			TEXT("UNSUPPORTED_EMITTER_MODE"),
			TEXT("Only standard Niagara emitter instances can be cloned."));
		return false;
	}

	const FVersionedNiagaraEmitter SourceInstance = SourceHandle->GetInstance();
	const FVersionedNiagaraEmitterData* SourceData = SourceInstance.Emitter ? SourceInstance.GetEmitterData() : nullptr;
	if (!SourceInstance.Emitter || !SourceInstance.Version.IsValid() || !SourceData)
	{
		OutResult = StructureError(
			TEXT("EMITTER_INSTANCE_UNAVAILABLE"),
			TEXT("The source emitter has no editable authored instance."));
		return false;
	}

	const int32 PreviousEmitterCount = System->GetEmitterHandles().Num();
	const int32 SourceModuleCount = CountEmitterModules(*SourceData);
	const int32 SourceRendererCount = SourceData->GetRenderers().Num();
	const bool bSourceEnabled = SourceHandle->GetIsEnabled();
	FGuid HandleId;
	{
		FScopedTransaction Transaction(LOCTEXT("CloneNiagaraEmitterInstance", "Clone Niagara Emitter Instance"));
		System->Modify();
		HandleId = FNiagaraEditorUtilities::AddEmitterToSystem(
			*System,
			*SourceInstance.Emitter,
			SourceInstance.Version,
			/*bCreateCopy=*/true);
		if (!HandleId.IsValid())
		{
			Transaction.Cancel();
			OutResult = StructureError(TEXT("EMITTER_CLONE_FAILED"), TEXT("Niagara rejected the emitter instance clone."));
			return false;
		}

		FNiagaraEmitterHandle* AddedHandle = System->GetEmitterHandles().FindByPredicate(
			[&HandleId](const FNiagaraEmitterHandle& Candidate) { return Candidate.GetId() == HandleId; });
		if (!AddedHandle)
		{
			Transaction.Cancel();
			OutResult = StructureError(TEXT("EMITTER_CLONE_FAILED"), TEXT("The cloned emitter handle could not be resolved."));
			return false;
		}
		AddedHandle->SetName(FName(*EmitterName), *System);
		AddedHandle->SetIsEnabled(bSourceEnabled, *System, /*bRecompileIfChanged=*/false);
	}

	if (!CompileAndMaybeSave(*System, bSaveAsset, FString::Printf(TEXT("emitter clone %s"), *EmitterName), OutResult))
	{
		return false;
	}

	const FNiagaraEmitterHandle* AddedHandle = System->GetEmitterHandles().FindByPredicate(
		[&HandleId](const FNiagaraEmitterHandle& Candidate) { return Candidate.GetId() == HandleId; });
	const FVersionedNiagaraEmitter AddedInstance = AddedHandle ? AddedHandle->GetInstance() : FVersionedNiagaraEmitter();
	const FVersionedNiagaraEmitterData* AddedData = AddedInstance.Emitter ? AddedInstance.GetEmitterData() : nullptr;
	const int32 AddedModuleCount = AddedData ? CountEmitterModules(*AddedData) : INDEX_NONE;
	const int32 AddedRendererCount = AddedData ? AddedData->GetRenderers().Num() : INDEX_NONE;
	if (!AddedHandle
		|| System->GetEmitterHandles().Num() != PreviousEmitterCount + 1
		|| AddedModuleCount != SourceModuleCount
		|| AddedRendererCount != SourceRendererCount)
	{
		const bool bRolledBack = UndoLastEdit(*System);
		OutResult = StructureError(
			TEXT("VALUE_NOT_PERSISTED"),
			TEXT("The emitter clone did not preserve the authored module and renderer structure; the edit was rolled back."));
		OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
		return false;
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), AssetPath);
	OutResult->SetStringField(TEXT("source_emitter_name"), SourceEmitterName);
	OutResult->SetStringField(TEXT("source_emitter_handle_id"), ExpectedSourceHandleId.ToString(EGuidFormats::DigitsWithHyphens));
	OutResult->SetStringField(TEXT("emitter_name"), AddedHandle->GetName().ToString());
	OutResult->SetStringField(TEXT("emitter_handle_id"), HandleId.ToString(EGuidFormats::DigitsWithHyphens));
	OutResult->SetNumberField(TEXT("module_count"), AddedModuleCount);
	OutResult->SetNumberField(TEXT("renderer_count"), AddedRendererCount);
	OutResult->SetNumberField(TEXT("previous_emitter_count"), PreviousEmitterCount);
	OutResult->SetNumberField(TEXT("emitter_count"), System->GetEmitterHandles().Num());
	OutResult->SetBoolField(TEXT("enabled"), AddedHandle->GetIsEnabled());
	OutResult->SetStringField(TEXT("compile_status"), TEXT("compiled"));
	OutResult->SetBoolField(TEXT("saved"), bSaveAsset);
	OutResult->SetBoolField(TEXT("package_dirty"), System->GetOutermost()->IsDirty());
	return true;
}

bool FVFXForgeNiagaraStructureOperations::CopyEmitterInstanceBetweenSystems(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = StructureError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara edits must run on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}

	FString SourceAssetPath;
	FString SourceEmitterName;
	FString ExpectedSourceHandleIdText;
	FString DestinationAssetPath;
	FString EmitterName;
	bool bSaveAsset = false;
	if (!Input->TryGetStringField(TEXT("source_asset_path"), SourceAssetPath) || SourceAssetPath.IsEmpty()
		|| !Input->TryGetStringField(TEXT("source_emitter_name"), SourceEmitterName) || SourceEmitterName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("expected_source_emitter_handle_id"), ExpectedSourceHandleIdText) || ExpectedSourceHandleIdText.IsEmpty()
		|| !Input->TryGetStringField(TEXT("destination_asset_path"), DestinationAssetPath) || DestinationAssetPath.IsEmpty()
		|| !Input->TryGetStringField(TEXT("emitter_name"), EmitterName) || EmitterName.IsEmpty()
		|| !ReadSaveFlag(Input, bSaveAsset, OutResult))
	{
		if (!OutResult.IsValid())
		{
			OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("source_asset_path, source_emitter_name, expected_source_emitter_handle_id, destination_asset_path, emitter_name and save_asset are required."));
		}
		return false;
	}
	if (EmitterName.Contains(TEXT("/")) || EmitterName.Contains(TEXT(".")) || EmitterName.Contains(TEXT(":")))
	{
		OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("emitter_name must be a plain handle name without path separators, dots or colons."));
		return false;
	}
	if (!SourceAssetPath.StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive))
	{
		OutResult = StructureError(TEXT("SOURCE_NOT_PROJECT_ASSET"), TEXT("source_asset_path must be a /Game/ Niagara System asset."));
		return false;
	}

	FGuid ExpectedSourceHandleId;
	if (!FGuid::Parse(ExpectedSourceHandleIdText, ExpectedSourceHandleId) || !ExpectedSourceHandleId.IsValid())
	{
		OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("expected_source_emitter_handle_id must be a valid non-zero GUID."));
		return false;
	}

	UNiagaraSystem* SourceSystem = LoadObject<UNiagaraSystem>(nullptr, *SourceAssetPath);
	if (!SourceSystem)
	{
		OutResult = StructureError(TEXT("SOURCE_ASSET_NOT_FOUND"), FString::Printf(TEXT("Could not load source UNiagaraSystem at: %s"), *SourceAssetPath));
		return false;
	}
	UNiagaraSystem* DestinationSystem = LoadEditableSystem(DestinationAssetPath, OutResult);
	if (!DestinationSystem)
	{
		return false;
	}
	if (SourceSystem == DestinationSystem)
	{
		OutResult = StructureError(TEXT("SAME_SYSTEM_UNSUPPORTED"), TEXT("Source and destination resolve to the same System; use clone_niagara_emitter_instance instead."));
		return false;
	}

	const FNiagaraEmitterHandle* SourceHandle = nullptr;
	for (const FNiagaraEmitterHandle& Handle : SourceSystem->GetEmitterHandles())
	{
		if (!NamesEqual(Handle.GetName().ToString(), SourceEmitterName))
		{
			continue;
		}
		if (SourceHandle)
		{
			OutResult = StructureError(TEXT("EMITTER_NAME_AMBIGUOUS"), FString::Printf(TEXT("More than one source emitter is named %s."), *SourceEmitterName));
			return false;
		}
		SourceHandle = &Handle;
	}
	if (!SourceHandle)
	{
		OutResult = StructureError(TEXT("EMITTER_NOT_FOUND"), FString::Printf(TEXT("No source emitter handle named %s exists in %s."), *SourceEmitterName, *SourceAssetPath));
		return false;
	}
	if (SourceHandle->GetId() != ExpectedSourceHandleId)
	{
		OutResult = StructureError(TEXT("STALE_EMITTER_HANDLE"), TEXT("The source emitter handle id no longer matches the inspected emitter."));
		return false;
	}
	if (SourceHandle->GetEmitterMode() != ENiagaraEmitterMode::Standard)
	{
		OutResult = StructureError(TEXT("UNSUPPORTED_EMITTER_MODE"), TEXT("Only standard Niagara emitter instances can be copied."));
		return false;
	}
	for (const FNiagaraEmitterHandle& Handle : DestinationSystem->GetEmitterHandles())
	{
		if (NamesEqual(Handle.GetName().ToString(), EmitterName))
		{
			OutResult = StructureError(TEXT("EMITTER_ALREADY_EXISTS"), FString::Printf(TEXT("An emitter handle named %s already exists in %s."), *EmitterName, *DestinationAssetPath));
			return false;
		}
	}

	const FVersionedNiagaraEmitter SourceInstance = SourceHandle->GetInstance();
	UNiagaraEmitter* SourceEmitter = SourceInstance.Emitter;
	FGuid SourceVersion = SourceInstance.Version;
	if (!SourceEmitter)
	{
		SourceEmitter = Cast<UNiagaraEmitter>(SourceHandle->GetEmitterBase());
	}
	if (SourceEmitter && !SourceVersion.IsValid())
	{
		SourceVersion = SourceEmitter->GetExposedVersion().VersionGuid;
	}
	const FVersionedNiagaraEmitter ResolvedSourceInstance(SourceEmitter, SourceVersion);
	const FVersionedNiagaraEmitterData* SourceData = SourceHandle->GetEmitterData();
	if (!SourceData && SourceEmitter && SourceVersion.IsValid())
	{
		SourceData = ResolvedSourceInstance.GetEmitterData();
	}
	if (!SourceEmitter || !SourceVersion.IsValid() || !SourceData)
	{
		OutResult = StructureError(TEXT("EMITTER_INSTANCE_UNAVAILABLE"), TEXT("The source emitter has no editable authored instance."));
		OutResult->SetBoolField(TEXT("instance_emitter_resolved"), SourceInstance.Emitter != nullptr);
		OutResult->SetBoolField(TEXT("instance_version_valid"), SourceInstance.Version.IsValid());
		OutResult->SetBoolField(TEXT("emitter_base_resolved"), SourceHandle->GetEmitterBase() != nullptr);
		OutResult->SetBoolField(TEXT("resolved_version_valid"), SourceVersion.IsValid());
		OutResult->SetBoolField(TEXT("emitter_data_resolved"), SourceData != nullptr);
		return false;
	}

	UPackage* SourcePackage = SourceSystem->GetOutermost();
	UPackage* DestinationPackage = DestinationSystem->GetOutermost();
	const bool bSourceWasDirty = SourcePackage && SourcePackage->IsDirty();
	const bool bDestinationWasDirty = DestinationPackage && DestinationPackage->IsDirty();
	const int32 PreviousEmitterCount = DestinationSystem->GetEmitterHandles().Num();
	const int32 SourceModuleCount = CountEmitterModules(*SourceData);
	const int32 SourceRendererCount = SourceData->GetRenderers().Num();
	const bool bSourceEnabled = SourceHandle->GetIsEnabled();
	FGuid NewHandleId;
	{
		FScopedTransaction Transaction(LOCTEXT("CopyNiagaraEmitterInstanceBetweenSystems", "Copy Niagara Emitter Instance Between Systems"));
		DestinationSystem->Modify();
		UNiagaraEmitter* LocalSourceCopy = DuplicateObject<UNiagaraEmitter>(
			SourceEmitter,
			DestinationSystem,
			MakeUniqueObjectName(DestinationSystem, UNiagaraEmitter::StaticClass(), FName(*(EmitterName + TEXT("_Source")))));
		if (!LocalSourceCopy)
		{
			Transaction.Cancel();
			OutResult = StructureError(TEXT("EMITTER_COPY_FAILED"), TEXT("The authored source emitter could not be duplicated into the destination System."));
			return false;
		}
		NewHandleId = FNiagaraEditorUtilities::AddEmitterToSystem(
			*DestinationSystem, *LocalSourceCopy, SourceVersion, /*bCreateCopy=*/true);
		if (!NewHandleId.IsValid())
		{
			Transaction.Cancel();
			OutResult = StructureError(TEXT("EMITTER_COPY_FAILED"), TEXT("Niagara rejected the cross-system emitter instance copy."));
			return false;
		}
		FNiagaraEmitterHandle* AddedHandle = DestinationSystem->GetEmitterHandles().FindByPredicate(
			[&NewHandleId](const FNiagaraEmitterHandle& Candidate) { return Candidate.GetId() == NewHandleId; });
		if (!AddedHandle)
		{
			Transaction.Cancel();
			OutResult = StructureError(TEXT("EMITTER_COPY_FAILED"), TEXT("The copied destination emitter handle could not be resolved."));
			return false;
		}
		AddedHandle->SetName(FName(*EmitterName), *DestinationSystem);
		AddedHandle->SetIsEnabled(bSourceEnabled, *DestinationSystem, /*bRecompileIfChanged=*/false);
	}

	if (!CompileAndMaybeSave(*DestinationSystem, bSaveAsset, FString::Printf(TEXT("cross-system emitter copy %s"), *EmitterName), OutResult))
	{
		if (DestinationPackage)
		{
			DestinationPackage->SetDirtyFlag(bDestinationWasDirty);
		}
		return false;
	}

	const FNiagaraEmitterHandle* AddedHandle = DestinationSystem->GetEmitterHandles().FindByPredicate(
		[&NewHandleId](const FNiagaraEmitterHandle& Candidate) { return Candidate.GetId() == NewHandleId; });
	const FVersionedNiagaraEmitter AddedInstance = AddedHandle ? AddedHandle->GetInstance() : FVersionedNiagaraEmitter();
	const FVersionedNiagaraEmitterData* AddedData = AddedInstance.Emitter ? AddedInstance.GetEmitterData() : nullptr;
	const int32 AddedModuleCount = AddedData ? CountEmitterModules(*AddedData) : INDEX_NONE;
	const int32 AddedRendererCount = AddedData ? AddedData->GetRenderers().Num() : INDEX_NONE;
	const bool bSourceDirtyUnchanged = SourcePackage && SourcePackage->IsDirty() == bSourceWasDirty;
	if (!AddedHandle || DestinationSystem->GetEmitterHandles().Num() != PreviousEmitterCount + 1
		|| AddedModuleCount != SourceModuleCount || AddedRendererCount != SourceRendererCount
		|| !bSourceDirtyUnchanged)
	{
		const bool bRolledBack = UndoLastEdit(*DestinationSystem);
		if (DestinationPackage)
		{
			DestinationPackage->SetDirtyFlag(bDestinationWasDirty);
		}
		OutResult = StructureError(TEXT("VALUE_NOT_PERSISTED"), TEXT("The cross-system emitter copy did not preserve the authored structure or source state; the destination edit was rolled back."));
		OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
		OutResult->SetBoolField(TEXT("source_dirty_unchanged"), bSourceDirtyUnchanged);
		return false;
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("source_asset_path"), SourceSystem->GetPathName());
	OutResult->SetStringField(TEXT("destination_asset_path"), DestinationSystem->GetPathName());
	OutResult->SetStringField(TEXT("source_emitter_name"), SourceEmitterName);
	OutResult->SetStringField(TEXT("source_emitter_handle_id"), ExpectedSourceHandleId.ToString(EGuidFormats::DigitsWithHyphens));
	OutResult->SetStringField(TEXT("emitter_name"), AddedHandle->GetName().ToString());
	OutResult->SetStringField(TEXT("emitter_handle_id"), NewHandleId.ToString(EGuidFormats::DigitsWithHyphens));
	OutResult->SetNumberField(TEXT("module_count"), AddedModuleCount);
	OutResult->SetNumberField(TEXT("renderer_count"), AddedRendererCount);
	OutResult->SetBoolField(TEXT("enabled"), AddedHandle->GetIsEnabled());
	OutResult->SetBoolField(TEXT("source_dirty_before"), bSourceWasDirty);
	OutResult->SetBoolField(TEXT("source_dirty_after"), SourcePackage && SourcePackage->IsDirty());
	OutResult->SetBoolField(TEXT("source_dirty_unchanged"), bSourceDirtyUnchanged);
	OutResult->SetBoolField(TEXT("destination_dirty_before"), bDestinationWasDirty);
	OutResult->SetBoolField(TEXT("destination_package_dirty"), DestinationPackage && DestinationPackage->IsDirty());
	OutResult->SetStringField(TEXT("compile_status"), TEXT("compiled"));
	OutResult->SetBoolField(TEXT("saved"), bSaveAsset);
	return true;
}

bool FVFXForgeNiagaraStructureOperations::RemoveEmitter(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = StructureError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara edits must run on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}

	FString AssetPath;
	FString EmitterName;
	FString ExpectedHandleIdText;
	bool bSaveAsset = false;
	if (!Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty()
		|| !Input->TryGetStringField(TEXT("emitter_name"), EmitterName) || EmitterName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("expected_emitter_handle_id"), ExpectedHandleIdText) || ExpectedHandleIdText.IsEmpty()
		|| !ReadSaveFlag(Input, bSaveAsset, OutResult))
	{
		if (!OutResult.IsValid())
		{
			OutResult = StructureError(
				TEXT("INVALID_ARGUMENT"),
				TEXT("asset_path, emitter_name and expected_emitter_handle_id are required."));
		}
		return false;
	}

	FGuid ExpectedHandleId;
	if (!FGuid::Parse(ExpectedHandleIdText, ExpectedHandleId) || !ExpectedHandleId.IsValid())
	{
		OutResult = StructureError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("expected_emitter_handle_id must be a valid non-zero GUID."));
		return false;
	}

	UNiagaraSystem* System = LoadEditableSystem(AssetPath, OutResult);
	if (!System)
	{
		return false;
	}

	TArray<const FNiagaraEmitterHandle*> NamedHandles;
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		if (NamesEqual(Handle.GetName().ToString(), EmitterName))
		{
			NamedHandles.Add(&Handle);
		}
	}
	if (NamedHandles.IsEmpty())
	{
		OutResult = StructureError(
			TEXT("EMITTER_NOT_FOUND"),
			FString::Printf(TEXT("No emitter handle named %s exists in %s."), *EmitterName, *AssetPath));
		return false;
	}
	if (NamedHandles.Num() != 1)
	{
		OutResult = StructureError(
			TEXT("EMITTER_AMBIGUOUS"),
			FString::Printf(TEXT("Emitter name %s resolves to %d handles; removal requires a unique name."), *EmitterName, NamedHandles.Num()));
		return false;
	}
	if (NamedHandles[0]->GetId() != ExpectedHandleId)
	{
		OutResult = StructureError(
			TEXT("STALE_EMITTER_HANDLE"),
			FString::Printf(TEXT("Emitter %s no longer has handle id %s; inspect the System again."), *EmitterName, *ExpectedHandleIdText));
		return false;
	}

	const int32 PreviousEmitterCount = System->GetEmitterHandles().Num();
	UNiagaraSystemEditorData* EditorData = Cast<UNiagaraSystemEditorData>(System->GetEditorData());
	{
		FScopedTransaction Transaction(LOCTEXT("RemoveNiagaraEmitter", "Remove Niagara Emitter"));
		System->Modify();
		if (EditorData)
		{
			EditorData->Modify();
			if (UEdGraph* OverviewGraph = EditorData->GetSystemOverviewGraph())
			{
				OverviewGraph->Modify();
			}
		}

		TSet<FGuid> HandlesToRemove;
		HandlesToRemove.Add(ExpectedHandleId);
		System->RemoveEmitterHandlesById(HandlesToRemove);
		if (EditorData)
		{
			EditorData->SynchronizeOverviewGraphWithSystem(*System);
		}
	}

	const auto HandleStillExists = [&System, &ExpectedHandleId]()
	{
		return System->GetEmitterHandles().ContainsByPredicate(
			[&ExpectedHandleId](const FNiagaraEmitterHandle& Handle) { return Handle.GetId() == ExpectedHandleId; });
	};
	if (HandleStillExists() || System->GetEmitterHandles().Num() != PreviousEmitterCount - 1)
	{
		const bool bRolledBack = UndoLastEdit(*System);
		OutResult = StructureError(
			TEXT("EMITTER_REMOVE_FAILED"),
			TEXT("Niagara did not remove exactly one emitter; the edit was rolled back."));
		OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
		return false;
	}

	if (!CompileAndMaybeSave(*System, bSaveAsset, FString::Printf(TEXT("emitter %s"), *EmitterName), OutResult))
	{
		return false;
	}
	if (HandleStillExists() || System->GetEmitterHandles().Num() != PreviousEmitterCount - 1)
	{
		const bool bRolledBack = UndoLastEdit(*System);
		OutResult = StructureError(
			TEXT("VALUE_NOT_PERSISTED"),
			TEXT("The emitter removal did not survive compile; the edit was rolled back."));
		OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
		return false;
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("operation"), TEXT("remove"));
	OutResult->SetStringField(TEXT("asset_path"), AssetPath);
	OutResult->SetStringField(TEXT("emitter_name"), EmitterName);
	OutResult->SetStringField(TEXT("emitter_handle_id"), ExpectedHandleId.ToString(EGuidFormats::DigitsWithHyphens));
	OutResult->SetNumberField(TEXT("previous_emitter_count"), PreviousEmitterCount);
	OutResult->SetNumberField(TEXT("emitter_count"), System->GetEmitterHandles().Num());
	OutResult->SetStringField(TEXT("compile_status"), TEXT("compiled"));
	OutResult->SetBoolField(TEXT("saved"), bSaveAsset);
	OutResult->SetBoolField(TEXT("package_dirty"), System->GetOutermost()->IsDirty());
	return true;
}

namespace
{
ENiagaraModuleDependencyUsage ConvertScriptUsageToDependencyUsage(ENiagaraScriptUsage ScriptUsage)
{
	if (ScriptUsage == ENiagaraScriptUsage::ParticleEventScript)
	{
		return ENiagaraModuleDependencyUsage::Event;
	}
	if (ScriptUsage == ENiagaraScriptUsage::ParticleSimulationStageScript)
	{
		return ENiagaraModuleDependencyUsage::SimulationStage;
	}
	if (ScriptUsage == ENiagaraScriptUsage::EmitterSpawnScript ||
		ScriptUsage == ENiagaraScriptUsage::SystemSpawnScript ||
		ScriptUsage == ENiagaraScriptUsage::ParticleSpawnScriptInterpolated ||
		ScriptUsage == ENiagaraScriptUsage::ParticleSpawnScript)
	{
		return ENiagaraModuleDependencyUsage::Spawn;
	}
	if (ScriptUsage == ENiagaraScriptUsage::EmitterUpdateScript ||
		ScriptUsage == ENiagaraScriptUsage::SystemUpdateScript ||
		ScriptUsage == ENiagaraScriptUsage::ParticleUpdateScript)
	{
		return ENiagaraModuleDependencyUsage::Update;
	}
	return ENiagaraModuleDependencyUsage::None;
}

bool IsUsageAllowedForDependency(ENiagaraScriptUsage StageUsage, int32 AllowedUsageBitmask)
{
	const ENiagaraModuleDependencyUsage DepUsage = ConvertScriptUsageToDependencyUsage(StageUsage);
	return (AllowedUsageBitmask & (1 << static_cast<int32>(DepUsage))) != 0;
}

struct FPreflightStageDef
{
	FString Label;
	UNiagaraNodeOutput* Output = nullptr;
};

static void CollectOrderedStagesForEmitter(
	UNiagaraSystem& System,
	const FGuid& EmitterHandleId,
	TArray<FPreflightStageDef>& OutStages)
{
	OutStages.Reset();

	// System Spawn & Update stages
	UNiagaraScript* SysSpawnScript = System.GetSystemSpawnScript();
	UNiagaraGraph* SysGraph = SysSpawnScript ? GetGraphForSource(SysSpawnScript->GetLatestSource()) : nullptr;
	if (SysGraph)
	{
		OutStages.Add({ TEXT("SystemSpawn"), SysGraph->FindEquivalentOutputNode(ENiagaraScriptUsage::SystemSpawnScript, FGuid()) });
		OutStages.Add({ TEXT("SystemUpdate"), SysGraph->FindEquivalentOutputNode(ENiagaraScriptUsage::SystemUpdateScript, FGuid()) });
	}

	if (EmitterHandleId.IsValid())
	{
		for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
		{
			if (Handle.GetId() == EmitterHandleId)
			{
				const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
				const FVersionedNiagaraEmitterData* Data = Instance.Emitter ? Instance.GetEmitterData() : nullptr;
				UNiagaraGraph* EmitterGraph = Data ? GetGraphForSource(Data->GraphSource) : nullptr;
				if (EmitterGraph && Data)
				{
					OutStages.Add({ TEXT("EmitterSpawn"), EmitterGraph->FindEquivalentOutputNode(ENiagaraScriptUsage::EmitterSpawnScript, FGuid()) });
					OutStages.Add({ TEXT("EmitterUpdate"), EmitterGraph->FindEquivalentOutputNode(ENiagaraScriptUsage::EmitterUpdateScript, FGuid()) });
					OutStages.Add({ TEXT("ParticleSpawn"), EmitterGraph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleSpawnScript, FGuid()) });
					OutStages.Add({ TEXT("ParticleUpdate"), EmitterGraph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleUpdateScript, FGuid()) });

					for (const UNiagaraSimulationStageBase* SimStage : Data->GetSimulationStages())
					{
						if (SimStage && SimStage->bEnabled && SimStage->Script)
						{
							OutStages.Add({
								FString::Printf(TEXT("SimulationStage[%s]"), *SimStage->SimulationStageName.ToString()),
								EmitterGraph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleSimulationStageScript, SimStage->Script->GetUsageId())
							});
						}
					}
				}
				break;
			}
		}
	}
}

struct FPreflightModuleInfo
{
	UNiagaraNodeFunctionCall* Node = nullptr;
	const UNiagaraNodeOutput* OutputNode = nullptr;
	int32 IndexInStage = INDEX_NONE;
	int32 GlobalOrder = INDEX_NONE;
	bool bIsCandidate = false;
	UNiagaraScript* CandidateScript = nullptr;
	FGuid CandidateVersion;
};

bool PreflightAddModule(
	UNiagaraSystem& System,
	UNiagaraScript& ModuleScript,
	const FResolvedStage& Target,
	const int32 TargetIndex,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!Target.Output)
	{
		OutResult = StructureError(
			TEXT("STAGE_OUTPUT_UNAVAILABLE"),
			TEXT("Target stage output node is null."));
		return false;
	}

	const FGuid CandidateVersionGuid = ModuleScript.IsVersioningEnabled()
		? ModuleScript.GetExposedVersion().VersionGuid
		: FGuid();
	const FVersionedNiagaraScriptData* CandidateScriptData = ModuleScript.GetScriptData(CandidateVersionGuid);
	if (!CandidateScriptData)
	{
		OutResult = StructureError(
			TEXT("MODULE_DATA_UNAVAILABLE"),
			FString::Printf(TEXT("Could not resolve script data for module %s."), *ModuleScript.GetName()));
		return false;
	}

	// 1. Stage usage check: native UNiagaraScript::IsSupportedUsageContextForBitmask
	const ENiagaraScriptUsage TargetUsage = Target.Output->GetUsage();
	const int32 ModuleUsageBitmask = CandidateScriptData->ModuleUsageBitmask;
	if (!UNiagaraScript::IsSupportedUsageContextForBitmask(ModuleUsageBitmask, TargetUsage))
	{
		OutResult = StructureError(
			TEXT("STAGE_INCOMPATIBLE"),
			FString::Printf(
				TEXT("Module %s does not support stage %s (usage %s)."),
				*ModuleScript.GetName(),
				*Target.StageLabel,
				*UEnum::GetValueAsString(TargetUsage)));
		OutResult->SetStringField(TEXT("module_script_path"), ModuleScript.GetPathName());
		OutResult->SetStringField(TEXT("stage"), Target.StageLabel);
		OutResult->SetStringField(TEXT("usage"), UEnum::GetValueAsString(TargetUsage));
		OutResult->SetNumberField(TEXT("module_usage_bitmask"), ModuleUsageBitmask);
		return false;
	}

	// Check if any required dependencies are applicable to the target stage usage
	bool bHasApplicableDependencies = false;
	for (const FNiagaraModuleDependency& ReqDep : CandidateScriptData->RequiredDependencies)
	{
		if (IsUsageAllowedForDependency(TargetUsage, ReqDep.OnlyEvaluateInScriptUsage))
		{
			bHasApplicableDependencies = true;
			break;
		}
	}

	// If candidate has no applicable requirements after OnlyEvaluate filter,
	// stage check passing is sufficient (no dependency chronology needed).
	if (!bHasApplicableDependencies)
	{
		return true;
	}

	// Candidate has applicable dependencies requiring established execution order.
	// Event handler stages are not linearly sequenced in Niagara's script order.
	if (TargetUsage == ENiagaraScriptUsage::ParticleEventScript)
	{
		OutResult = StructureError(
			TEXT("UNSUPPORTED_STAGE_TYPE"),
			FString::Printf(
				TEXT("Target stage %s (ParticleEventScript) does not have a linear execution order for dependency preflight."),
				*Target.StageLabel));
		OutResult->SetStringField(TEXT("module_script_path"), ModuleScript.GetPathName());
		OutResult->SetStringField(TEXT("stage"), Target.StageLabel);
		return false;
	}

	// Check if target is a disabled simulation stage
	if (TargetUsage == ENiagaraScriptUsage::ParticleSimulationStageScript)
	{
		for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
		{
			if (Handle.GetId() == Target.EmitterHandleId)
			{
				const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
				const FVersionedNiagaraEmitterData* Data = Instance.Emitter ? Instance.GetEmitterData() : nullptr;
				if (Data && Target.Output)
				{
					for (const UNiagaraSimulationStageBase* SimStage : Data->GetSimulationStages())
					{
						if (SimStage && SimStage->Script && SimStage->Script->GetUsageId() == Target.Output->GetUsageId())
						{
							if (!SimStage->bEnabled)
							{
								OutResult = StructureError(
									TEXT("SIMULATION_STAGE_DISABLED"),
									FString::Printf(
										TEXT("Target simulation stage '%s' is disabled and cannot establish dependency execution order. Enable the stage before adding dependent modules."),
										*Target.StageLabel));
								OutResult->SetStringField(TEXT("module_script_path"), ModuleScript.GetPathName());
								OutResult->SetStringField(TEXT("stage"), Target.StageLabel);
								return false;
							}
							break;
						}
					}
				}
				break;
			}
		}
	}

	// Collect all stages in native execution order matching FNiagaraSystemViewModel::GetOrderedScriptsForEmitter:
	// SystemSpawn -> SystemUpdate -> EmitterSpawn -> EmitterUpdate -> ParticleSpawn -> ParticleUpdate -> ONLY enabled simulation stages
	TArray<FPreflightStageDef> OrderedStages;
	CollectOrderedStagesForEmitter(
		System,
		Target.EmitterDisplayName.Equals(TEXT("System"), ESearchCase::IgnoreCase) ? FGuid() : Target.EmitterHandleId,
		OrderedStages);

	// Flatten all modules and establish global chronological ordering, including candidate module's insertion point
	const int32 ExistingTargetCount = ReadOrderedModuleNodes(*Target.Output).Num();
	const int32 CandidateIndexInStage = (TargetIndex == INDEX_NONE) ? ExistingTargetCount : TargetIndex;

	TArray<FPreflightModuleInfo> AllExistingModules;
	int32 GlobalCounter = 0;
	int32 CandidateGlobalOrder = INDEX_NONE;

	for (const FPreflightStageDef& StageDef : OrderedStages)
	{
		if (!StageDef.Output)
		{
			continue;
		}

		const TArray<UNiagaraNodeFunctionCall*> StageModules = ReadOrderedModuleNodes(*StageDef.Output);
		const bool bIsTargetStage = (StageDef.Output == Target.Output);

		for (int32 Idx = 0; Idx < StageModules.Num(); ++Idx)
		{
			if (bIsTargetStage && Idx == CandidateIndexInStage)
			{
				CandidateGlobalOrder = GlobalCounter++;
			}

			FPreflightModuleInfo ModInfo;
			ModInfo.Node = StageModules[Idx];
			ModInfo.OutputNode = StageDef.Output;
			ModInfo.IndexInStage = Idx;
			ModInfo.GlobalOrder = GlobalCounter++;
			AllExistingModules.Add(ModInfo);
		}

		if (bIsTargetStage && CandidateGlobalOrder == INDEX_NONE)
		{
			// Candidate is being appended at or beyond the current count of target stage
			CandidateGlobalOrder = GlobalCounter++;
		}
	}

	if (CandidateGlobalOrder == INDEX_NONE)
	{
		OutResult = StructureError(
			TEXT("UNSUPPORTED_TARGET_STAGE"),
			FString::Printf(TEXT("Target stage %s is not among the recognized ordered stages of the system or emitter."), *Target.StageLabel));
		return false;
	}

	// 2. Validate all required dependencies
	for (const FNiagaraModuleDependency& ReqDep : CandidateScriptData->RequiredDependencies)
	{
		if (!IsUsageAllowedForDependency(TargetUsage, ReqDep.OnlyEvaluateInScriptUsage))
		{
			continue;
		}

		bool bMatchingProviderSatisfied = false;
		bool bProviderExistsInStack = false;
		bool bWrongOrderFound = false;
		bool bDisabledFound = false;
		bool bWrongVersionFound = false;
		FString WrongOrderDetails;
		FString DisabledDetails;
		FString WrongVersionDetails;

		for (const FPreflightModuleInfo& ModuleInfo : AllExistingModules)
		{
			UNiagaraNodeFunctionCall* ProviderNode = ModuleInfo.Node;
			if (!ProviderNode || !ProviderNode->FunctionScript)
			{
				continue;
			}

			const FVersionedNiagaraScriptData* ProviderScriptData =
				ProviderNode->FunctionScript->GetScriptData(ProviderNode->SelectedScriptVersion);
			if (!ProviderScriptData || !ProviderScriptData->ProvidedDependencies.Contains(ReqDep.Id))
			{
				continue;
			}

			// Script constraint: SameScript requires same equivalent usage and same usage id
			if (ReqDep.ScriptConstraint == ENiagaraModuleDependencyScriptConstraint::SameScript)
			{
				if (!ModuleInfo.OutputNode || !Target.Output ||
					!UNiagaraScript::IsEquivalentUsage(ModuleInfo.OutputNode->GetUsage(), Target.Output->GetUsage()) ||
					ModuleInfo.OutputNode->GetUsageId() != Target.Output->GetUsageId())
				{
					continue;
				}
			}
			else if (ReqDep.ScriptConstraint != ENiagaraModuleDependencyScriptConstraint::AllScripts)
			{
				OutResult = StructureError(
					TEXT("UNSUPPORTED_SCRIPT_CONSTRAINT"),
					FString::Printf(
						TEXT("Module %s requires dependency %s with unsupported script constraint."),
						*ModuleScript.GetName(), *ReqDep.Id.ToString()));
				return false;
			}

			bProviderExistsInStack = true;

			// Ordering constraint: PreDependency requires provider before candidate;
			// PostDependency requires provider after candidate.
			bool bCorrectOrder = false;
			if (ReqDep.Type == ENiagaraModuleDependencyType::PreDependency)
			{
				bCorrectOrder = (ModuleInfo.GlobalOrder < CandidateGlobalOrder);
			}
			else if (ReqDep.Type == ENiagaraModuleDependencyType::PostDependency)
			{
				bCorrectOrder = (ModuleInfo.GlobalOrder > CandidateGlobalOrder);
			}
			else
			{
				OutResult = StructureError(
					TEXT("UNSUPPORTED_DEPENDENCY_TYPE"),
					FString::Printf(
						TEXT("Module %s requires dependency %s with unsupported dependency type."),
						*ModuleScript.GetName(), *ReqDep.Id.ToString()));
				return false;
			}

			// Enabled predicate
			const bool bEnabled = (ProviderNode->GetDesiredEnabledState() == ENodeEnabledState::Enabled);

			// Version predicate (using native NIAGARA_API bool IsVersionAllowed)
			const bool bCorrectVersion = ReqDep.IsVersionAllowed(ProviderScriptData->Version);

			if (bEnabled && bCorrectOrder && bCorrectVersion)
			{
				bMatchingProviderSatisfied = true;
				break;
			}

			if (!bCorrectOrder)
			{
				bWrongOrderFound = true;
				WrongOrderDetails = FString::Printf(
					TEXT("Provider %s is at %s %d, but %s requires %s"),
					*ProviderNode->GetFunctionName(),
					(ModuleInfo.OutputNode == Target.Output ? TEXT("stage index") : TEXT("global order")),
					(ModuleInfo.OutputNode == Target.Output ? ModuleInfo.IndexInStage : ModuleInfo.GlobalOrder),
					*ReqDep.Id.ToString(),
					(ReqDep.Type == ENiagaraModuleDependencyType::PreDependency ? TEXT("provider before candidate") : TEXT("provider after candidate")));
			}
			else if (!bEnabled)
			{
				bDisabledFound = true;
				DisabledDetails = FString::Printf(TEXT("Provider %s is disabled."), *ProviderNode->GetFunctionName());
			}
			else if (!bCorrectVersion)
			{
				bWrongVersionFound = true;
				WrongVersionDetails = FString::Printf(
					TEXT("Provider %s version %d.%d does not satisfy required version constraint '%s'."),
					*ProviderNode->GetFunctionName(),
					ProviderScriptData->Version.MajorVersion,
					ProviderScriptData->Version.MinorVersion,
					*ReqDep.RequiredVersion);
			}
		}

		if (!bMatchingProviderSatisfied)
		{
			if (bWrongOrderFound)
			{
				OutResult = StructureError(
					TEXT("DEPENDENCY_ORDER_VIOLATION"),
					FString::Printf(
						TEXT("Module %s cannot be added at target index %d: %s."),
						*ModuleScript.GetName(),
						CandidateIndexInStage,
						*WrongOrderDetails));
				OutResult->SetStringField(TEXT("dependency_id"), ReqDep.Id.ToString());
				OutResult->SetStringField(TEXT("dependency_type"),
					ReqDep.Type == ENiagaraModuleDependencyType::PreDependency ? TEXT("PreDependency") : TEXT("PostDependency"));
				OutResult->SetNumberField(TEXT("target_index"), CandidateIndexInStage);
				OutResult->SetStringField(TEXT("dependency_description"), ReqDep.Description.ToString());
				return false;
			}

			FString FailureReason;
			if (bDisabledFound)
			{
				FailureReason = FString::Printf(TEXT("Provider for dependency %s exists but is disabled (%s)"), *ReqDep.Id.ToString(), *DisabledDetails);
			}
			else if (bWrongVersionFound)
			{
				FailureReason = FString::Printf(TEXT("Provider for dependency %s exists but has incompatible version (%s)"), *ReqDep.Id.ToString(), *WrongVersionDetails);
			}
			else
			{
				FailureReason = FString::Printf(TEXT("Required provider for dependency '%s' is missing from stack"), *ReqDep.Id.ToString());
			}

			OutResult = StructureError(
				TEXT("MISSING_DEPENDENCY"),
				FString::Printf(
					TEXT("Module %s has unmet dependency: %s. %s"),
					*ModuleScript.GetName(),
					*FailureReason,
					*ReqDep.Description.ToString()));
			OutResult->SetStringField(TEXT("dependency_id"), ReqDep.Id.ToString());
			OutResult->SetStringField(TEXT("dependency_type"),
				ReqDep.Type == ENiagaraModuleDependencyType::PreDependency ? TEXT("PreDependency") : TEXT("PostDependency"));
			OutResult->SetStringField(TEXT("script_constraint"),
				ReqDep.ScriptConstraint == ENiagaraModuleDependencyScriptConstraint::SameScript ? TEXT("SameScript") : TEXT("AllScripts"));
			OutResult->SetStringField(TEXT("required_version"), ReqDep.RequiredVersion);
			OutResult->SetStringField(TEXT("dependency_description"), ReqDep.Description.ToString());
			return false;
		}
	}

	return true;
}

struct FPreflightRequirementKey
{
	FGuid ConsumerNodeGuid;
	FName DependencyId;
	int32 RequirementIndex = INDEX_NONE;

	bool operator==(const FPreflightRequirementKey& Other) const
	{
		return ConsumerNodeGuid == Other.ConsumerNodeGuid
			&& DependencyId == Other.DependencyId
			&& RequirementIndex == Other.RequirementIndex;
	}

	friend inline uint32 GetTypeHash(const FPreflightRequirementKey& Key)
	{
		return HashCombine(HashCombine(GetTypeHash(Key.ConsumerNodeGuid), GetTypeHash(Key.DependencyId)), ::GetTypeHash(Key.RequirementIndex));
	}
};

struct FPreflightRequirementDetail
{
	FPreflightRequirementKey Key;
	FString ConsumerName;
	FString DependencyIdString;
	ENiagaraModuleDependencyType DependencyType = ENiagaraModuleDependencyType::PreDependency;
	ENiagaraModuleDependencyScriptConstraint ScriptConstraint = ENiagaraModuleDependencyScriptConstraint::AllScripts;
	FString Description;
};

static void BuildBaselineOrderedModules(
	const TArray<FPreflightStageDef>& OrderedStages,
	TArray<FPreflightModuleInfo>& OutModules)
{
	OutModules.Reset();
	int32 GlobalCounter = 0;
	for (const FPreflightStageDef& StageDef : OrderedStages)
	{
		if (!StageDef.Output)
		{
			continue;
		}
		const TArray<UNiagaraNodeFunctionCall*> StageModules = ReadOrderedModuleNodes(*StageDef.Output);
		for (int32 Idx = 0; Idx < StageModules.Num(); ++Idx)
		{
			FPreflightModuleInfo Mod;
			Mod.Node = StageModules[Idx];
			Mod.OutputNode = StageDef.Output;
			Mod.IndexInStage = Idx;
			Mod.GlobalOrder = GlobalCounter++;
			OutModules.Add(Mod);
		}
	}
}

static void BuildProspectiveRemoveOrderedModules(
	const TArray<FPreflightStageDef>& OrderedStages,
	const UNiagaraNodeOutput* TargetOutput,
	const UNiagaraNodeFunctionCall* ModuleToRemove,
	TArray<FPreflightModuleInfo>& OutModules)
{
	OutModules.Reset();
	int32 GlobalCounter = 0;
	for (const FPreflightStageDef& StageDef : OrderedStages)
	{
		if (!StageDef.Output)
		{
			continue;
		}
		const bool bIsTargetStage = (StageDef.Output == TargetOutput) ||
			(StageDef.Output && TargetOutput && StageDef.Output->GetUsage() == TargetOutput->GetUsage() && StageDef.Output->GetUsageId() == TargetOutput->GetUsageId());

		const TArray<UNiagaraNodeFunctionCall*> StageModules = ReadOrderedModuleNodes(*StageDef.Output);
		int32 StageIdx = 0;
		for (int32 Idx = 0; Idx < StageModules.Num(); ++Idx)
		{
			if (bIsTargetStage && (StageModules[Idx] == ModuleToRemove || (StageModules[Idx] && ModuleToRemove && StageModules[Idx]->NodeGuid == ModuleToRemove->NodeGuid)))
			{
				continue;
			}
			FPreflightModuleInfo Mod;
			Mod.Node = StageModules[Idx];
			Mod.OutputNode = StageDef.Output;
			Mod.IndexInStage = StageIdx++;
			Mod.GlobalOrder = GlobalCounter++;
			OutModules.Add(Mod);
		}
	}
}

static void BuildProspectiveMoveOrderedModules(
	const TArray<FPreflightStageDef>& OrderedStages,
	const UNiagaraNodeOutput* TargetOutput,
	int32 SourceIndex,
	int32 DestIndex,
	TArray<FPreflightModuleInfo>& OutModules)
{
	OutModules.Reset();
	int32 GlobalCounter = 0;
	for (const FPreflightStageDef& StageDef : OrderedStages)
	{
		if (!StageDef.Output)
		{
			continue;
		}
		const bool bIsTargetStage = (StageDef.Output == TargetOutput) ||
			(StageDef.Output && TargetOutput && StageDef.Output->GetUsage() == TargetOutput->GetUsage() && StageDef.Output->GetUsageId() == TargetOutput->GetUsageId());

		TArray<UNiagaraNodeFunctionCall*> StageModules = ReadOrderedModuleNodes(*StageDef.Output);
		if (bIsTargetStage && StageModules.IsValidIndex(SourceIndex))
		{
			UNiagaraNodeFunctionCall* MovingNode = StageModules[SourceIndex];
			StageModules.RemoveAt(SourceIndex);
			const int32 InsertIdx = FMath::Clamp(DestIndex, 0, StageModules.Num());
			StageModules.Insert(MovingNode, InsertIdx);
		}

		for (int32 Idx = 0; Idx < StageModules.Num(); ++Idx)
		{
			FPreflightModuleInfo Mod;
			Mod.Node = StageModules[Idx];
			Mod.OutputNode = StageDef.Output;
			Mod.IndexInStage = Idx;
			Mod.GlobalOrder = GlobalCounter++;
			OutModules.Add(Mod);
		}
	}
}

static void BuildProspectiveReplaceOrderedModules(
	const TArray<FPreflightStageDef>& OrderedStages,
	const UNiagaraNodeOutput* TargetOutput,
	int32 ReplaceIndex,
	UNiagaraScript* CandidateScript,
	const FGuid& CandidateVersionGuid,
	TArray<FPreflightModuleInfo>& OutModules)
{
	OutModules.Reset();
	int32 GlobalCounter = 0;
	for (const FPreflightStageDef& StageDef : OrderedStages)
	{
		if (!StageDef.Output)
		{
			continue;
		}
		const bool bIsTargetStage = (StageDef.Output == TargetOutput) ||
			(StageDef.Output && TargetOutput && StageDef.Output->GetUsage() == TargetOutput->GetUsage() && StageDef.Output->GetUsageId() == TargetOutput->GetUsageId());

		const TArray<UNiagaraNodeFunctionCall*> StageModules = ReadOrderedModuleNodes(*StageDef.Output);
		for (int32 Idx = 0; Idx < StageModules.Num(); ++Idx)
		{
			if (bIsTargetStage && Idx == ReplaceIndex)
			{
				FPreflightModuleInfo CandidateInfo;
				CandidateInfo.Node = nullptr;
				CandidateInfo.OutputNode = StageDef.Output;
				CandidateInfo.IndexInStage = Idx;
				CandidateInfo.GlobalOrder = GlobalCounter++;
				CandidateInfo.bIsCandidate = true;
				CandidateInfo.CandidateScript = CandidateScript;
				CandidateInfo.CandidateVersion = CandidateVersionGuid;
				OutModules.Add(CandidateInfo);
			}
			else
			{
				FPreflightModuleInfo Mod;
				Mod.Node = StageModules[Idx];
				Mod.OutputNode = StageDef.Output;
				Mod.IndexInStage = Idx;
				Mod.GlobalOrder = GlobalCounter++;
				Mod.bIsCandidate = false;
				Mod.CandidateScript = nullptr;
				Mod.CandidateVersion = FGuid();
				OutModules.Add(Mod);
			}
		}
	}
}

static void EvaluateSatisfiedRequirements(
	const TArray<FPreflightModuleInfo>& OrderedModules,
	TMap<FPreflightRequirementKey, FPreflightRequirementDetail>& OutSatisfied)
{
	OutSatisfied.Reset();

	for (const FPreflightModuleInfo& ConsumerMod : OrderedModules)
	{
		UNiagaraNodeFunctionCall* ConsumerNode = ConsumerMod.Node;
		if (!ConsumerNode || ConsumerNode->GetDesiredEnabledState() != ENodeEnabledState::Enabled || !ConsumerNode->FunctionScript || !ConsumerMod.OutputNode)
		{
			continue;
		}

		const FVersionedNiagaraScriptData* ConsumerScriptData =
			ConsumerNode->FunctionScript->GetScriptData(ConsumerNode->SelectedScriptVersion);
		if (!ConsumerScriptData)
		{
			continue;
		}

		const ENiagaraScriptUsage ConsumerUsage = ConsumerMod.OutputNode->GetUsage();
		const FGuid ConsumerUsageId = ConsumerMod.OutputNode->GetUsageId();

		for (int32 ReqIdx = 0; ReqIdx < ConsumerScriptData->RequiredDependencies.Num(); ++ReqIdx)
		{
			const FNiagaraModuleDependency& ReqDep = ConsumerScriptData->RequiredDependencies[ReqIdx];

			if (!IsUsageAllowedForDependency(ConsumerUsage, ReqDep.OnlyEvaluateInScriptUsage))
			{
				continue;
			}

			bool bSatisfied = false;
			for (const FPreflightModuleInfo& ProviderMod : OrderedModules)
			{
				const FVersionedNiagaraScriptData* ProviderScriptData = nullptr;
				bool bProviderEnabled = false;

				if (ProviderMod.bIsCandidate)
				{
					if (!ProviderMod.CandidateScript)
					{
						continue;
					}
					ProviderScriptData = ProviderMod.CandidateScript->GetScriptData(ProviderMod.CandidateVersion);
					bProviderEnabled = true;
				}
				else
				{
					UNiagaraNodeFunctionCall* ProviderNode = ProviderMod.Node;
					if (!ProviderNode || !ProviderNode->FunctionScript || ProviderNode == ConsumerNode)
					{
						continue;
					}
					ProviderScriptData = ProviderNode->FunctionScript->GetScriptData(ProviderNode->SelectedScriptVersion);
					bProviderEnabled = (ProviderNode->GetDesiredEnabledState() == ENodeEnabledState::Enabled);
				}

				if (!ProviderScriptData || !ProviderScriptData->ProvidedDependencies.Contains(ReqDep.Id))
				{
					continue;
				}

				if (ReqDep.ScriptConstraint == ENiagaraModuleDependencyScriptConstraint::SameScript)
				{
					if (!ProviderMod.OutputNode ||
						!UNiagaraScript::IsEquivalentUsage(ProviderMod.OutputNode->GetUsage(), ConsumerUsage) ||
						ProviderMod.OutputNode->GetUsageId() != ConsumerUsageId)
					{
						continue;
					}
				}
				else if (ReqDep.ScriptConstraint != ENiagaraModuleDependencyScriptConstraint::AllScripts)
				{
					continue;
				}

				if (ReqDep.Type == ENiagaraModuleDependencyType::PreDependency)
				{
					if (ProviderMod.GlobalOrder >= ConsumerMod.GlobalOrder)
					{
						continue;
					}
				}
				else if (ReqDep.Type == ENiagaraModuleDependencyType::PostDependency)
				{
					if (ProviderMod.GlobalOrder <= ConsumerMod.GlobalOrder)
					{
						continue;
					}
				}
				else
				{
					continue;
				}

				if (!bProviderEnabled)
				{
					continue;
				}

				if (!ReqDep.IsVersionAllowed(ProviderScriptData->Version))
				{
					continue;
				}

				bSatisfied = true;
				break;
			}

			if (bSatisfied)
			{
				FPreflightRequirementKey Key;
				Key.ConsumerNodeGuid = ConsumerNode->NodeGuid;
				Key.DependencyId = ReqDep.Id;
				Key.RequirementIndex = ReqIdx;

				FPreflightRequirementDetail Detail;
				Detail.Key = Key;
				Detail.ConsumerName = ConsumerNode->GetFunctionName();
				Detail.DependencyIdString = ReqDep.Id.ToString();
				Detail.DependencyType = ReqDep.Type;
				Detail.ScriptConstraint = ReqDep.ScriptConstraint;
				Detail.Description = ReqDep.Description.ToString();

				OutSatisfied.Add(Key, Detail);
			}
		}
	}
}

static bool CheckStageContextAllowed(
	UNiagaraSystem& System,
	const FResolvedStage& Target,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!Target.Output)
	{
		OutResult = StructureError(
			TEXT("STAGE_OUTPUT_UNAVAILABLE"),
			TEXT("Target stage output node is null."));
		return false;
	}

	const ENiagaraScriptUsage TargetUsage = Target.Output->GetUsage();
	if (TargetUsage == ENiagaraScriptUsage::ParticleEventScript)
	{
		OutResult = StructureError(
			TEXT("UNSUPPORTED_STAGE_TYPE"),
			FString::Printf(
				TEXT("Target stage %s (ParticleEventScript) does not have a linear execution order for dependency preflight."),
				*Target.StageLabel));
		OutResult->SetStringField(TEXT("stage"), Target.StageLabel);
		return false;
	}

	if (TargetUsage == ENiagaraScriptUsage::ParticleSimulationStageScript)
	{
		for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
		{
			if (Handle.GetId() == Target.EmitterHandleId)
			{
				const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
				const FVersionedNiagaraEmitterData* Data = Instance.Emitter ? Instance.GetEmitterData() : nullptr;
				if (Data && Target.Output)
				{
					for (const UNiagaraSimulationStageBase* SimStage : Data->GetSimulationStages())
					{
						if (SimStage && SimStage->Script && SimStage->Script->GetUsageId() == Target.Output->GetUsageId())
						{
							if (!SimStage->bEnabled)
							{
								OutResult = StructureError(
									TEXT("SIMULATION_STAGE_DISABLED"),
									FString::Printf(
										TEXT("Target simulation stage '%s' is disabled and cannot establish dependency execution order."),
										*Target.StageLabel));
								OutResult->SetStringField(TEXT("stage"), Target.StageLabel);
								return false;
							}
							break;
						}
					}
				}
				break;
			}
		}
	}

	return true;
}

static bool PreflightRemoveModule(
	UNiagaraSystem& System,
	const FResolvedStage& Target,
	UNiagaraNodeFunctionCall& ModuleToRemove,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!CheckStageContextAllowed(System, Target, OutResult))
	{
		return false;
	}

	const bool bIsSystemTarget = Target.EmitterDisplayName.Equals(TEXT("System"), ESearchCase::IgnoreCase);

	auto ValidateClosure = [&](const TArray<FPreflightStageDef>& Stages) -> bool
	{
		TArray<FPreflightModuleInfo> BaselineModules;
		BuildBaselineOrderedModules(Stages, BaselineModules);

		TArray<FPreflightModuleInfo> ProspectiveModules;
		BuildProspectiveRemoveOrderedModules(Stages, Target.Output, &ModuleToRemove, ProspectiveModules);

		TMap<FPreflightRequirementKey, FPreflightRequirementDetail> BaselineSatisfied;
		EvaluateSatisfiedRequirements(BaselineModules, BaselineSatisfied);

		TMap<FPreflightRequirementKey, FPreflightRequirementDetail> ProspectiveSatisfied;
		EvaluateSatisfiedRequirements(ProspectiveModules, ProspectiveSatisfied);

		for (const auto& Kvp : BaselineSatisfied)
		{
			const FPreflightRequirementKey& Key = Kvp.Key;
			const FPreflightRequirementDetail& Detail = Kvp.Value;

			if (Key.ConsumerNodeGuid == ModuleToRemove.NodeGuid)
			{
				continue;
			}

			if (!ProspectiveSatisfied.Contains(Key))
			{
				OutResult = StructureError(
					TEXT("DEPENDENCY_PROVIDER_REQUIRED"),
					FString::Printf(
						TEXT("Module '%s' cannot be removed because it provides required dependency '%s' for module '%s'."),
						*ModuleToRemove.GetFunctionName(),
						*Detail.DependencyIdString,
						*Detail.ConsumerName));
				OutResult->SetStringField(TEXT("dependency_id"), Detail.DependencyIdString);
				OutResult->SetStringField(TEXT("dependency_type"),
					Detail.DependencyType == ENiagaraModuleDependencyType::PreDependency ? TEXT("PreDependency") : TEXT("PostDependency"));
				OutResult->SetStringField(TEXT("script_constraint"),
					Detail.ScriptConstraint == ENiagaraModuleDependencyScriptConstraint::SameScript ? TEXT("SameScript") : TEXT("AllScripts"));
				OutResult->SetStringField(TEXT("consumer_module_name"), Detail.ConsumerName);
				OutResult->SetStringField(TEXT("provider_module_name"), ModuleToRemove.GetFunctionName());
				OutResult->SetStringField(TEXT("dependency_description"), Detail.Description);
				return false;
			}
		}
		return true;
	};

	if (bIsSystemTarget)
	{
		TArray<FPreflightStageDef> SystemStages;
		CollectOrderedStagesForEmitter(System, FGuid(), SystemStages);
		if (!ValidateClosure(SystemStages))
		{
			return false;
		}

		for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
		{
			if (!Handle.GetInstance().Emitter)
			{
				continue;
			}
			TArray<FPreflightStageDef> EmitterStages;
			CollectOrderedStagesForEmitter(System, Handle.GetId(), EmitterStages);
			if (!ValidateClosure(EmitterStages))
			{
				return false;
			}
		}
	}
	else
	{
		TArray<FPreflightStageDef> EmitterStages;
		CollectOrderedStagesForEmitter(System, Target.EmitterHandleId, EmitterStages);
		if (!ValidateClosure(EmitterStages))
		{
			return false;
		}
	}

	return true;
}

static bool PreflightMoveModule(
	UNiagaraSystem& System,
	const FResolvedStage& Target,
	UNiagaraNodeFunctionCall& ModuleToMove,
	int32 SourceIndex,
	int32 TargetIndex,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!CheckStageContextAllowed(System, Target, OutResult))
	{
		return false;
	}

	const bool bIsSystemTarget = Target.EmitterDisplayName.Equals(TEXT("System"), ESearchCase::IgnoreCase);

	auto ValidateClosure = [&](const TArray<FPreflightStageDef>& Stages) -> bool
	{
		TArray<FPreflightModuleInfo> BaselineModules;
		BuildBaselineOrderedModules(Stages, BaselineModules);

		TArray<FPreflightModuleInfo> ProspectiveModules;
		BuildProspectiveMoveOrderedModules(Stages, Target.Output, SourceIndex, TargetIndex, ProspectiveModules);

		TMap<FPreflightRequirementKey, FPreflightRequirementDetail> BaselineSatisfied;
		EvaluateSatisfiedRequirements(BaselineModules, BaselineSatisfied);

		TMap<FPreflightRequirementKey, FPreflightRequirementDetail> ProspectiveSatisfied;
		EvaluateSatisfiedRequirements(ProspectiveModules, ProspectiveSatisfied);

		for (const auto& Kvp : BaselineSatisfied)
		{
			const FPreflightRequirementKey& Key = Kvp.Key;
			const FPreflightRequirementDetail& Detail = Kvp.Value;

			if (!ProspectiveSatisfied.Contains(Key))
			{
				OutResult = StructureError(
					TEXT("DEPENDENCY_ORDER_VIOLATION"),
					FString::Printf(
						TEXT("Module '%s' cannot be moved to target index %d because dependency '%s' for module '%s' would be violated."),
						*ModuleToMove.GetFunctionName(),
						TargetIndex,
						*Detail.DependencyIdString,
						*Detail.ConsumerName));
				OutResult->SetStringField(TEXT("dependency_id"), Detail.DependencyIdString);
				OutResult->SetStringField(TEXT("dependency_type"),
					Detail.DependencyType == ENiagaraModuleDependencyType::PreDependency ? TEXT("PreDependency") : TEXT("PostDependency"));
				OutResult->SetStringField(TEXT("script_constraint"),
					Detail.ScriptConstraint == ENiagaraModuleDependencyScriptConstraint::SameScript ? TEXT("SameScript") : TEXT("AllScripts"));
				OutResult->SetStringField(TEXT("consumer_module_name"), Detail.ConsumerName);
				OutResult->SetNumberField(TEXT("target_index"), TargetIndex);
				OutResult->SetStringField(TEXT("dependency_description"), Detail.Description);
				return false;
			}
		}
		return true;
	};

	if (bIsSystemTarget)
	{
		TArray<FPreflightStageDef> SystemStages;
		CollectOrderedStagesForEmitter(System, FGuid(), SystemStages);
		if (!ValidateClosure(SystemStages))
		{
			return false;
		}

		for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
		{
			if (!Handle.GetInstance().Emitter)
			{
				continue;
			}
			TArray<FPreflightStageDef> EmitterStages;
			CollectOrderedStagesForEmitter(System, Handle.GetId(), EmitterStages);
			if (!ValidateClosure(EmitterStages))
			{
				return false;
			}
		}
	}
	else
	{
		TArray<FPreflightStageDef> EmitterStages;
		CollectOrderedStagesForEmitter(System, Target.EmitterHandleId, EmitterStages);
		if (!ValidateClosure(EmitterStages))
		{
			return false;
		}
	}

	return true;
}

static bool PreflightReplaceModule(
	UNiagaraSystem& System,
	UNiagaraScript& NewModuleScript,
	const FResolvedStage& Target,
	int32 ModuleIndex,
	UNiagaraNodeFunctionCall& OldModule,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!CheckStageContextAllowed(System, Target, OutResult))
	{
		return false;
	}

	const FGuid CandidateVersionGuid = NewModuleScript.IsVersioningEnabled()
		? NewModuleScript.GetExposedVersion().VersionGuid
		: FGuid();
	const FVersionedNiagaraScriptData* CandidateScriptData = NewModuleScript.GetScriptData(CandidateVersionGuid);
	if (!CandidateScriptData)
	{
		OutResult = StructureError(
			TEXT("MODULE_DATA_UNAVAILABLE"),
			FString::Printf(TEXT("Could not resolve script data for module %s."), *NewModuleScript.GetName()));
		return false;
	}

	const ENiagaraScriptUsage TargetUsage = Target.Output->GetUsage();
	const int32 ModuleUsageBitmask = CandidateScriptData->ModuleUsageBitmask;
	if (!UNiagaraScript::IsSupportedUsageContextForBitmask(ModuleUsageBitmask, TargetUsage))
	{
		OutResult = StructureError(
			TEXT("STAGE_INCOMPATIBLE"),
			FString::Printf(
				TEXT("Module %s does not support stage %s (usage %s)."),
				*NewModuleScript.GetName(),
				*Target.StageLabel,
				*UEnum::GetValueAsString(TargetUsage)));
		OutResult->SetStringField(TEXT("module_script_path"), NewModuleScript.GetPathName());
		OutResult->SetStringField(TEXT("stage"), Target.StageLabel);
		OutResult->SetStringField(TEXT("usage"), UEnum::GetValueAsString(TargetUsage));
		OutResult->SetNumberField(TEXT("module_usage_bitmask"), ModuleUsageBitmask);
		return false;
	}

	const bool bIsSystemTarget = Target.EmitterDisplayName.Equals(TEXT("System"), ESearchCase::IgnoreCase);

	// Track 2: Validate candidate's own requirements against prospective stack
	TArray<FPreflightStageDef> TargetStages;
	CollectOrderedStagesForEmitter(
		System,
		bIsSystemTarget ? FGuid() : Target.EmitterHandleId,
		TargetStages);

	TArray<FPreflightModuleInfo> TargetProspectiveModules;
	BuildProspectiveReplaceOrderedModules(
		TargetStages,
		Target.Output,
		ModuleIndex,
		&NewModuleScript,
		CandidateVersionGuid,
		TargetProspectiveModules);

	int32 CandidateGlobalOrder = INDEX_NONE;
	for (const FPreflightModuleInfo& ModInfo : TargetProspectiveModules)
	{
		if (ModInfo.bIsCandidate)
		{
			CandidateGlobalOrder = ModInfo.GlobalOrder;
			break;
		}
	}

	if (CandidateGlobalOrder == INDEX_NONE)
	{
		OutResult = StructureError(
			TEXT("UNSUPPORTED_TARGET_STAGE"),
			FString::Printf(TEXT("Target stage %s is not among the recognized ordered stages of the system or emitter."), *Target.StageLabel));
		return false;
	}

	for (const FNiagaraModuleDependency& ReqDep : CandidateScriptData->RequiredDependencies)
	{
		if (!IsUsageAllowedForDependency(TargetUsage, ReqDep.OnlyEvaluateInScriptUsage))
		{
			continue;
		}

		bool bMatchingProviderSatisfied = false;
		bool bWrongOrderFound = false;
		bool bDisabledFound = false;
		bool bWrongVersionFound = false;
		FString WrongOrderDetails;
		FString DisabledDetails;
		FString WrongVersionDetails;

		for (const FPreflightModuleInfo& ModuleInfo : TargetProspectiveModules)
		{
			if (ModuleInfo.bIsCandidate)
			{
				continue; // candidate cannot satisfy itself
			}

			UNiagaraNodeFunctionCall* ProviderNode = ModuleInfo.Node;
			if (!ProviderNode || !ProviderNode->FunctionScript)
			{
				continue;
			}

			const FVersionedNiagaraScriptData* ProviderScriptData =
				ProviderNode->FunctionScript->GetScriptData(ProviderNode->SelectedScriptVersion);
			if (!ProviderScriptData || !ProviderScriptData->ProvidedDependencies.Contains(ReqDep.Id))
			{
				continue;
			}

			if (ReqDep.ScriptConstraint == ENiagaraModuleDependencyScriptConstraint::SameScript)
			{
				if (!ModuleInfo.OutputNode || !Target.Output ||
					!UNiagaraScript::IsEquivalentUsage(ModuleInfo.OutputNode->GetUsage(), Target.Output->GetUsage()) ||
					ModuleInfo.OutputNode->GetUsageId() != Target.Output->GetUsageId())
				{
					continue;
				}
			}
			else if (ReqDep.ScriptConstraint != ENiagaraModuleDependencyScriptConstraint::AllScripts)
			{
				OutResult = StructureError(
					TEXT("UNSUPPORTED_SCRIPT_CONSTRAINT"),
					FString::Printf(
						TEXT("Module %s requires dependency %s with unsupported script constraint."),
						*NewModuleScript.GetName(), *ReqDep.Id.ToString()));
				return false;
			}

			bool bCorrectOrder = false;
			if (ReqDep.Type == ENiagaraModuleDependencyType::PreDependency)
			{
				bCorrectOrder = (ModuleInfo.GlobalOrder < CandidateGlobalOrder);
			}
			else if (ReqDep.Type == ENiagaraModuleDependencyType::PostDependency)
			{
				bCorrectOrder = (ModuleInfo.GlobalOrder > CandidateGlobalOrder);
			}
			else
			{
				OutResult = StructureError(
					TEXT("UNSUPPORTED_DEPENDENCY_TYPE"),
					FString::Printf(
						TEXT("Module %s requires dependency %s with unsupported dependency type."),
						*NewModuleScript.GetName(), *ReqDep.Id.ToString()));
				return false;
			}

			const bool bEnabled = (ProviderNode->GetDesiredEnabledState() == ENodeEnabledState::Enabled);
			const bool bCorrectVersion = ReqDep.IsVersionAllowed(ProviderScriptData->Version);

			if (bEnabled && bCorrectOrder && bCorrectVersion)
			{
				bMatchingProviderSatisfied = true;
				break;
			}

			if (!bCorrectOrder)
			{
				bWrongOrderFound = true;
				WrongOrderDetails = FString::Printf(
					TEXT("Provider %s is at %s %d, but %s requires %s"),
					*ProviderNode->GetFunctionName(),
					(ModuleInfo.OutputNode == Target.Output ? TEXT("stage index") : TEXT("global order")),
					(ModuleInfo.OutputNode == Target.Output ? ModuleInfo.IndexInStage : ModuleInfo.GlobalOrder),
					*ReqDep.Id.ToString(),
					(ReqDep.Type == ENiagaraModuleDependencyType::PreDependency ? TEXT("provider before candidate") : TEXT("provider after candidate")));
			}
			else if (!bEnabled)
			{
				bDisabledFound = true;
				DisabledDetails = FString::Printf(TEXT("Provider %s is disabled."), *ProviderNode->GetFunctionName());
			}
			else if (!bCorrectVersion)
			{
				bWrongVersionFound = true;
				WrongVersionDetails = FString::Printf(
					TEXT("Provider %s version %d.%d does not satisfy required version constraint '%s'."),
					*ProviderNode->GetFunctionName(),
					ProviderScriptData->Version.MajorVersion,
					ProviderScriptData->Version.MinorVersion,
					*ReqDep.RequiredVersion);
			}
		}

		if (!bMatchingProviderSatisfied)
		{
			if (bWrongOrderFound)
			{
				OutResult = StructureError(
					TEXT("DEPENDENCY_ORDER_VIOLATION"),
					FString::Printf(
						TEXT("Module %s cannot replace module at target index %d: %s."),
						*NewModuleScript.GetName(),
						ModuleIndex,
						*WrongOrderDetails));
				OutResult->SetStringField(TEXT("dependency_id"), ReqDep.Id.ToString());
				OutResult->SetStringField(TEXT("dependency_type"),
					ReqDep.Type == ENiagaraModuleDependencyType::PreDependency ? TEXT("PreDependency") : TEXT("PostDependency"));
				OutResult->SetNumberField(TEXT("target_index"), ModuleIndex);
				OutResult->SetStringField(TEXT("dependency_description"), ReqDep.Description.ToString());
				return false;
			}

			FString FailureReason;
			if (bDisabledFound)
			{
				FailureReason = FString::Printf(TEXT("Provider for dependency %s exists but is disabled (%s)"), *ReqDep.Id.ToString(), *DisabledDetails);
			}
			else if (bWrongVersionFound)
			{
				FailureReason = FString::Printf(TEXT("Provider for dependency %s exists but has incompatible version (%s)"), *ReqDep.Id.ToString(), *WrongVersionDetails);
			}
			else
			{
				FailureReason = FString::Printf(TEXT("Required provider for dependency '%s' is missing from stack"), *ReqDep.Id.ToString());
			}

			OutResult = StructureError(
				TEXT("MISSING_DEPENDENCY"),
				FString::Printf(
					TEXT("Module %s has unmet dependency: %s. %s"),
					*NewModuleScript.GetName(),
					*FailureReason,
					*ReqDep.Description.ToString()));
			OutResult->SetStringField(TEXT("dependency_id"), ReqDep.Id.ToString());
			OutResult->SetStringField(TEXT("dependency_type"),
				ReqDep.Type == ENiagaraModuleDependencyType::PreDependency ? TEXT("PreDependency") : TEXT("PostDependency"));
			OutResult->SetStringField(TEXT("script_constraint"),
				ReqDep.ScriptConstraint == ENiagaraModuleDependencyScriptConstraint::SameScript ? TEXT("SameScript") : TEXT("AllScripts"));
			OutResult->SetStringField(TEXT("required_version"), ReqDep.RequiredVersion);
			OutResult->SetStringField(TEXT("dependency_description"), ReqDep.Description.ToString());
			return false;
		}
	}

	// Track 1: System-to-all-emitter closure for remaining existing consumers
	auto ValidateClosure = [&](const TArray<FPreflightStageDef>& Stages) -> bool
	{
		TArray<FPreflightModuleInfo> BaselineModules;
		BuildBaselineOrderedModules(Stages, BaselineModules);

		TArray<FPreflightModuleInfo> ProspectiveModules;
		BuildProspectiveReplaceOrderedModules(
			Stages,
			Target.Output,
			ModuleIndex,
			&NewModuleScript,
			CandidateVersionGuid,
			ProspectiveModules);

		TMap<FPreflightRequirementKey, FPreflightRequirementDetail> BaselineSatisfied;
		EvaluateSatisfiedRequirements(BaselineModules, BaselineSatisfied);

		TMap<FPreflightRequirementKey, FPreflightRequirementDetail> ProspectiveSatisfied;
		EvaluateSatisfiedRequirements(ProspectiveModules, ProspectiveSatisfied);

		for (const auto& Kvp : BaselineSatisfied)
		{
			const FPreflightRequirementKey& Key = Kvp.Key;
			const FPreflightRequirementDetail& Detail = Kvp.Value;

			if (Key.ConsumerNodeGuid == OldModule.NodeGuid)
			{
				continue;
			}

			if (!ProspectiveSatisfied.Contains(Key))
			{
				OutResult = StructureError(
					TEXT("DEPENDENCY_PROVIDER_REQUIRED"),
					FString::Printf(
						TEXT("Module '%s' cannot be replaced because it provides required dependency '%s' for module '%s'."),
						*OldModule.GetFunctionName(),
						*Detail.DependencyIdString,
						*Detail.ConsumerName));
				OutResult->SetStringField(TEXT("dependency_id"), Detail.DependencyIdString);
				OutResult->SetStringField(TEXT("dependency_type"),
					Detail.DependencyType == ENiagaraModuleDependencyType::PreDependency ? TEXT("PreDependency") : TEXT("PostDependency"));
				OutResult->SetStringField(TEXT("script_constraint"),
					Detail.ScriptConstraint == ENiagaraModuleDependencyScriptConstraint::SameScript ? TEXT("SameScript") : TEXT("AllScripts"));
				OutResult->SetStringField(TEXT("consumer_module_name"), Detail.ConsumerName);
				OutResult->SetStringField(TEXT("provider_module_name"), OldModule.GetFunctionName());
				OutResult->SetStringField(TEXT("dependency_description"), Detail.Description);
				return false;
			}
		}
		return true;
	};

	if (bIsSystemTarget)
	{
		TArray<FPreflightStageDef> SystemStages;
		CollectOrderedStagesForEmitter(System, FGuid(), SystemStages);
		if (!ValidateClosure(SystemStages))
		{
			return false;
		}

		for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
		{
			if (!Handle.GetInstance().Emitter)
			{
				continue;
			}
			TArray<FPreflightStageDef> EmitterStages;
			CollectOrderedStagesForEmitter(System, Handle.GetId(), EmitterStages);
			if (!ValidateClosure(EmitterStages))
			{
				return false;
			}
		}
	}
	else
	{
		TArray<FPreflightStageDef> EmitterStages;
		CollectOrderedStagesForEmitter(System, Target.EmitterHandleId, EmitterStages);
		if (!ValidateClosure(EmitterStages))
		{
			return false;
		}
	}

	return true;
}

bool ReadOptionalAllowDeprecatedFlag(
	const TSharedPtr<FJsonObject>& Input,
	bool& OutAllowDeprecated,
	TSharedPtr<FJsonObject>& OutResult)
{
	OutAllowDeprecated = false;
	if (!Input.IsValid() || !Input->HasField(TEXT("allow_deprecated")))
	{
		return true;
	}
	const TSharedPtr<FJsonValue> Field = Input->TryGetField(TEXT("allow_deprecated"));
	if (!Field.IsValid() || Field->Type != EJson::Boolean)
	{
		OutResult = StructureError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("allow_deprecated must be a boolean when provided."));
		return false;
	}
	OutAllowDeprecated = Field->AsBool();
	return true;
}

FString SuggestReplacementForDeprecatedModule(
	const UNiagaraScript& ModuleScript,
	const FVersionedNiagaraScriptData& ScriptData)
{
	if (ScriptData.DeprecationRecommendation)
	{
		return ScriptData.DeprecationRecommendation->GetPathName();
	}
	const FString PackagePath = ModuleScript.GetOutermost()->GetName();
	const int32 LastSlash = PackagePath.Find(TEXT("/"), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
	if (LastSlash != INDEX_NONE)
	{
		const FString Dir = PackagePath.Left(LastSlash);
		const FString BaseName = PackagePath.Mid(LastSlash + 1);
		const TArray<FString> Candidates = {
			FString::Printf(TEXT("%s/V2/%s.%s"), *Dir, *BaseName, *BaseName),
			FString::Printf(TEXT("%s/%sV2.%sV2"), *Dir, *BaseName, *BaseName),
			FString::Printf(TEXT("%s/%s_V2.%s_V2"), *Dir, *BaseName, *BaseName)
		};
		for (const FString& Candidate : Candidates)
		{
			if (UNiagaraScript* Found = LoadObject<UNiagaraScript>(nullptr, *Candidate))
			{
				const FGuid FoundVer = Found->IsVersioningEnabled() ? Found->GetExposedVersion().VersionGuid : FGuid();
				const FVersionedNiagaraScriptData* FoundData = Found->GetScriptData(FoundVer);
				if (Found->GetUsage() == ENiagaraScriptUsage::Module && (!FoundData || !FoundData->bDeprecated))
				{
					return Found->GetPathName();
				}
			}
		}
	}
	return FString();
}

bool CheckModuleScriptNotDeprecated(
	UNiagaraScript& ModuleScript,
	bool bAllowDeprecated,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (bAllowDeprecated)
	{
		return true;
	}
	const FGuid VersionGuid = ModuleScript.IsVersioningEnabled()
		? ModuleScript.GetExposedVersion().VersionGuid
		: FGuid();
	const FVersionedNiagaraScriptData* ScriptData = ModuleScript.GetScriptData(VersionGuid);
	if (!ScriptData || !ScriptData->bDeprecated)
	{
		return true;
	}
	const FString Recommended = SuggestReplacementForDeprecatedModule(ModuleScript, *ScriptData);
	const FString DepMsg = ScriptData->DeprecationMessage.ToString();
	FString ErrorMessage = FString::Printf(
		TEXT("Refused deprecated Niagara module %s."), *ModuleScript.GetPathName());
	if (!DepMsg.IsEmpty())
	{
		ErrorMessage += FString::Printf(TEXT(" Reason: %s."), *DepMsg);
	}
	if (!Recommended.IsEmpty())
	{
		ErrorMessage += FString::Printf(TEXT(" Use recommended V2 replacement: %s."), *Recommended);
	}
	else
	{
		ErrorMessage += TEXT(" Prefer a non-deprecated V2 module (/Niagara/Modules/.../V2/...).");
	}
	ErrorMessage += TEXT(" Pass allow_deprecated=true only if a deprecated module is explicitly required.");
	OutResult = StructureError(TEXT("DEPRECATED_NIAGARA_MODULE"), ErrorMessage);
	OutResult->SetStringField(TEXT("module_script_path"), ModuleScript.GetPathName());
	OutResult->SetBoolField(TEXT("deprecated"), true);
	if (!DepMsg.IsEmpty())
	{
		OutResult->SetStringField(TEXT("deprecation_message"), DepMsg);
	}
	if (!Recommended.IsEmpty())
	{
		OutResult->SetStringField(TEXT("recommended_replacement"), Recommended);
	}
	return false;
}
} // namespace

bool FVFXForgeNiagaraStructureOperations::AddModule(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult,
	TFunction<bool(FString& OutErrorCode, FString& OutErrorMessage)>* OutPostCompileVerify)
{
	if (!IsInGameThread())
	{
		OutResult = StructureError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara edits must run on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}

	FString AssetPath;
	FString EmitterName;
	FString StageLabel;
	FString ModuleScriptPath;
	if (!Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty()
		|| !Input->TryGetStringField(TEXT("emitter_name"), EmitterName) || EmitterName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("stage"), StageLabel) || StageLabel.IsEmpty()
		|| !Input->TryGetStringField(TEXT("module_script_path"), ModuleScriptPath) || ModuleScriptPath.IsEmpty())
	{
		OutResult = StructureError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("asset_path, emitter_name, stage and module_script_path are required non-empty strings."));
		return false;
	}

	bool bSaveAsset = false;
	if (!ReadSaveFlag(Input, bSaveAsset, OutResult))
	{
		return false;
	}

	int32 TargetIndex = INDEX_NONE;
	if (Input->HasField(TEXT("target_index")))
	{
		double Requested = 0.0;
		if (!Input->TryGetNumberField(TEXT("target_index"), Requested)
			|| !FMath::IsFinite(Requested)
			|| Requested < 0.0
			|| FMath::FloorToDouble(Requested) != Requested
			|| Requested > static_cast<double>(MAX_int32))
		{
			OutResult = StructureError(
				TEXT("INVALID_ARGUMENT"),
				TEXT("target_index must be a whole number of 0 or more; omit it to append."));
			return false;
		}
		TargetIndex = FMath::FloorToInt(Requested);
	}

	FString SuggestedName;
	Input->TryGetStringField(TEXT("suggested_name"), SuggestedName);

	bool bAllowDeprecated = false;
	if (!ReadOptionalAllowDeprecatedFlag(Input, bAllowDeprecated, OutResult))
	{
		return false;
	}

	UNiagaraSystem* System = LoadEditableSystem(AssetPath, OutResult);
	if (!System)
	{
		return false;
	}
	UNiagaraScript* ModuleScript = LoadObject<UNiagaraScript>(nullptr, *ModuleScriptPath);
	if (!ModuleScript || ModuleScript->GetUsage() != ENiagaraScriptUsage::Module)
	{
		OutResult = StructureError(
			TEXT("MODULE_SCRIPT_NOT_FOUND"),
			FString::Printf(TEXT("%s is not a Niagara module script."), *ModuleScriptPath));
		return false;
	}
	if (!CheckModuleScriptNotDeprecated(*ModuleScript, bAllowDeprecated, OutResult))
	{
		return false;
	}

	FResolvedStage Target;
	if (!ResolveStage(*System, EmitterName, StageLabel, Target, OutResult))
	{
		return false;
	}

	const int32 PreviousModuleCount = ReadOrderedModuleNodes(*Target.Output).Num();
	if (TargetIndex != INDEX_NONE && TargetIndex > PreviousModuleCount)
	{
		OutResult = StructureError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(
				TEXT("target_index %d is beyond the stage's %d module(s)."),
				TargetIndex, PreviousModuleCount));
		return false;
	}

	if (!PreflightAddModule(*System, *ModuleScript, Target, TargetIndex, OutResult))
	{
		return false;
	}

	const bool bDeferCompilation = (OutPostCompileVerify != nullptr);
	UNiagaraNodeFunctionCall* AddedNode = nullptr;
	{
		FScopedTransaction Transaction(LOCTEXT("AddNiagaraModule", "Add Niagara Module"), !bDeferCompilation);
		System->Modify();
		Target.Graph->Modify();
		Target.Output->Modify();
		AddedNode = FNiagaraStackGraphUtilities::AddScriptModuleToStack(
			ModuleScript,
			*Target.Output,
			TargetIndex,
			SuggestedName);
		if (!AddedNode)
		{
			if (!bDeferCompilation)
			{
				Transaction.Cancel();
			}
			OutResult = StructureError(
				TEXT("MODULE_ADD_FAILED"),
				FString::Printf(
					TEXT("Niagara rejected module %s for %s.%s."),
					*ModuleScriptPath, *EmitterName, *StageLabel));
			return false;
		}
	}

	if (bDeferCompilation)
	{
		TWeakObjectPtr<UNiagaraNodeOutput> WeakOutput(Target.Output);
		TWeakObjectPtr<UNiagaraNodeFunctionCall> WeakAdded(AddedNode);
		const FString AddedName = AddedNode->GetFunctionName();
		*OutPostCompileVerify = [WeakOutput, WeakAdded, AddedName](FString& OutCode, FString& OutMessage) -> bool
		{
			UNiagaraNodeOutput* OutNode = WeakOutput.Get();
			UNiagaraNodeFunctionCall* ModNode = WeakAdded.Get();
			if (!OutNode || !ModNode || ReadOrderedModuleNodes(*OutNode).IndexOfByKey(ModNode) == INDEX_NONE)
			{
				OutCode = TEXT("VALUE_NOT_PERSISTED");
				OutMessage = FString::Printf(TEXT("Added module %s did not survive batch compilation."), *AddedName);
				return false;
			}
			return true;
		};
		const TArray<UNiagaraNodeFunctionCall*> ImmediateModules = ReadOrderedModuleNodes(*Target.Output);
		const int32 ImmediateIndex = ImmediateModules.IndexOfByKey(AddedNode);
		OutResult = MakeShared<FJsonObject>();
		OutResult->SetBoolField(TEXT("success"), true);
		OutResult->SetStringField(TEXT("asset_path"), AssetPath);
		OutResult->SetStringField(TEXT("emitter_name"), Target.EmitterDisplayName);
		OutResult->SetStringField(TEXT("stage"), Target.StageLabel);
		OutResult->SetStringField(TEXT("module_script_path"), ModuleScriptPath);
		OutResult->SetStringField(TEXT("module_name"), AddedNode->GetFunctionName());
		OutResult->SetNumberField(TEXT("module_index"), ImmediateIndex);
		OutResult->SetNumberField(TEXT("previous_module_count"), PreviousModuleCount);
		OutResult->SetNumberField(TEXT("module_count"), ImmediateModules.Num());
		OutResult->SetStringField(TEXT("compile_status"), TEXT("deferred_to_batch"));
		OutResult->SetBoolField(TEXT("saved"), false);
		OutResult->SetBoolField(TEXT("package_dirty"), System->GetOutermost()->IsDirty());
		return true;
	}

	if (!CompileAndMaybeSave(*System, bSaveAsset, FString::Printf(TEXT("module %s"), *ModuleScriptPath), OutResult))
	{
		return false;
	}

	const TArray<UNiagaraNodeFunctionCall*> Modules = ReadOrderedModuleNodes(*Target.Output);
	const int32 AddedIndex = Modules.IndexOfByKey(AddedNode);
	if (AddedIndex == INDEX_NONE || Modules.Num() != PreviousModuleCount + 1)
	{
		const bool bRolledBack = UndoLastEdit(*System);
		OutResult = StructureError(
			TEXT("VALUE_NOT_PERSISTED"),
			TEXT("The module add did not survive compile; the edit was rolled back."));
		OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
		return false;
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), AssetPath);
	OutResult->SetStringField(TEXT("emitter_name"), Target.EmitterDisplayName);
	OutResult->SetStringField(TEXT("stage"), Target.StageLabel);
	OutResult->SetStringField(TEXT("module_script_path"), ModuleScriptPath);
	OutResult->SetStringField(TEXT("module_name"), AddedNode->GetFunctionName());
	OutResult->SetNumberField(TEXT("module_index"), AddedIndex);
	OutResult->SetNumberField(TEXT("previous_module_count"), PreviousModuleCount);
	OutResult->SetNumberField(TEXT("module_count"), Modules.Num());
	OutResult->SetStringField(TEXT("compile_status"), TEXT("compiled"));
	OutResult->SetBoolField(TEXT("saved"), bSaveAsset);
	OutResult->SetBoolField(TEXT("package_dirty"), System->GetOutermost()->IsDirty());
	return true;
}

bool FVFXForgeNiagaraStructureOperations::CreateScratchPadModule(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = StructureError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara edits must run on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}

	FString AssetPath, EmitterName, StageLabel, ModuleName;
	if (!Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty()
		|| !Input->TryGetStringField(TEXT("emitter_name"), EmitterName) || EmitterName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("stage"), StageLabel) || StageLabel.IsEmpty()
		|| !Input->TryGetStringField(TEXT("module_name"), ModuleName) || ModuleName.IsEmpty()
		|| !FName::IsValidXName(ModuleName, FString(INVALID_OBJECTNAME_CHARACTERS)))
	{
		OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("asset_path, emitter_name, stage and a valid module_name are required."));
		return false;
	}
	bool bSaveAsset = false;
	if (!ReadSaveFlag(Input, bSaveAsset, OutResult))
	{
		return false;
	}
	bool bSampleAddGraph = false;
	if (Input->HasField(TEXT("sample_add_graph"))
		&& !Input->TryGetBoolField(TEXT("sample_add_graph"), bSampleAddGraph))
	{
		OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("sample_add_graph must be a boolean."));
		return false;
	}
	int32 TargetIndex = INDEX_NONE;
	if (Input->HasField(TEXT("target_index")))
	{
		double Requested = 0.0;
		if (!Input->TryGetNumberField(TEXT("target_index"), Requested)
			|| !FMath::IsFinite(Requested) || Requested < 0.0
			|| FMath::FloorToDouble(Requested) != Requested
			|| Requested > static_cast<double>(MAX_int32))
		{
			OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("target_index must be a non-negative whole number."));
			return false;
		}
		TargetIndex = FMath::FloorToInt(Requested);
	}

	UNiagaraSystem* System = LoadEditableSystem(AssetPath, OutResult);
	if (!System)
	{
		return false;
	}
	if (FindObject<UObject>(System, *ModuleName))
	{
		OutResult = StructureError(TEXT("MODULE_ALREADY_EXISTS"), TEXT("A System-local Scratch Pad script already has this name."));
		return false;
	}
	FResolvedStage Target;
	if (!ResolveStage(*System, EmitterName, StageLabel, Target, OutResult))
	{
		return false;
	}
	const int32 PreviousModuleCount = ReadOrderedModuleNodes(*Target.Output).Num();
	if (TargetIndex != INDEX_NONE && TargetIndex > PreviousModuleCount)
	{
		OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("target_index is beyond the end of this stage."));
		return false;
	}

	FNiagaraEditorModule& NiagaraEditor = FModuleManager::LoadModuleChecked<FNiagaraEditorModule>(TEXT("NiagaraEditor"));
	// OwnedTemporaryModel is function-local. Its destructor, and ViewModel's when it is the only
	// owner, runs on every return and calls the exported FNiagaraSystemViewModel destructor, which
	// calls Cleanup and unregisters the model. An already open editor model is not reset.
	TSharedPtr<FNiagaraSystemViewModel> OwnedTemporaryModel;
	TSharedPtr<FNiagaraSystemViewModel> ViewModel = NiagaraEditor.GetExistingViewModelForSystem(System);
	if (!ViewModel.IsValid())
	{
		OwnedTemporaryModel = MakeShared<FNiagaraSystemViewModel>();
		FNiagaraSystemViewModelOptions Options;
		Options.bIsForDataProcessingOnly = true;
		Options.bCanAutoCompile = false;
		Options.bCanSimulate = false;
		Options.MessageLogGuid = FGuid::NewGuid();
		OwnedTemporaryModel->Initialize(*System, Options);
		ViewModel = OwnedTemporaryModel;
	}
	UNiagaraScratchPadViewModel* ScratchPad = ViewModel->GetScriptScratchPadViewModel();
	if (!ScratchPad)
	{
		OutResult = StructureError(TEXT("SCRATCH_PAD_UNAVAILABLE"), TEXT("Niagara did not provide a Scratch Pad view model."));
		return false;
	}
	if (ScratchPad->HasUnappliedChanges())
	{
		OutResult = StructureError(TEXT("UNAPPLIED_SCRATCH_PAD_CHANGES"), TEXT("Apply or discard existing Scratch Pad edits in the Niagara editor before adding a module through MCP."));
		return false;
	}

	UNiagaraNodeFunctionCall* AddedNode = nullptr;
	UNiagaraScript* NewScript = nullptr;
	{
		FScopedTransaction Transaction(LOCTEXT("CreateNiagaraScratchPadModule", "Create Niagara Scratch Pad Module"));
		System->Modify();
		Target.Graph->Modify();
		Target.Output->Modify();
		TSharedPtr<FNiagaraScratchPadScriptViewModel> ScriptViewModel = ScratchPad->CreateNewScript(
			ENiagaraScriptUsage::Module, Target.Usage, FNiagaraTypeDefinition());
		if (ScriptViewModel.IsValid())
		{
			ScriptViewModel->SetScriptName(FText::FromString(ModuleName));
			if (bSampleAddGraph)
			{
				UNiagaraScript* EditScript = ScriptViewModel->GetEditScript().Script;
				UNiagaraScriptSource* Source = EditScript
					? Cast<UNiagaraScriptSource>(EditScript->GetLatestSource()) : nullptr;
				UNiagaraGraph* Graph = Source ? Source->NodeGraph : nullptr;
				TArray<UNiagaraNodeParameterMapSet*> MapSetNodes;
				if (Graph)
				{
					Graph->GetNodesOfClass(MapSetNodes);
				}
				if (MapSetNodes.Num() == 1)
				{
					Graph->Modify();
					UNiagaraNodeParameterMapSet* MapSet = MapSetNodes[0];
					const FName OutputName(TEXT("Particles.VFXForgeDemoValue"));
					FNiagaraStackGraphUtilities::AddNewVariableToParameterMapNode(
						MapSet, true, FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), OutputName));
					UNiagaraNodeOp* AddNode = UE::Niagara::Wizard::Utilities::CreateOpNode(FName(TEXT("Numeric::Add")), Graph);
					if (AddNode)
					{
						// Conversion reallocates pins; resolve each pin again by name.
						for (const TCHAR* PinName : { TEXT("A"), TEXT("B"), TEXT("Result") })
						{
							if (UEdGraphPin* Pin = AddNode->FindPin(FName(PinName)))
							{
								AddNode->ConvertNumericPinToType(Pin, FNiagaraTypeDefinition::GetFloatDef());
							}
						}
					}
					UEdGraphPin* WritePin = MapSet->FindPin(OutputName, EGPD_Input);
					UEdGraphPin* AddOutput = AddNode ? AddNode->FindPin(FName(TEXT("Result")), EGPD_Output) : nullptr;
					const UEdGraphSchema* Schema = Graph->GetSchema();
					if (Schema && WritePin && AddOutput
						&& Schema->TryCreateConnection(AddOutput, WritePin))
					{
						AddNode->NodePosX = MapSet->NodePosX - 280;
						AddNode->NodePosY = MapSet->NodePosY + 140;
						UEdGraphPin* A = AddNode->FindPin(FName(TEXT("A")), EGPD_Input);
						UEdGraphPin* B = AddNode->FindPin(FName(TEXT("B")), EGPD_Input);
						if (A && B)
						{
							Schema->TrySetDefaultValue(*A, TEXT("1.0"));
							Schema->TrySetDefaultValue(*B, TEXT("2.0"));
							Graph->NotifyGraphChanged();
							ScriptViewModel->ApplyChanges();
						}
						else
						{
							ScriptViewModel.Reset();
						}
					}
					else
					{
						ScriptViewModel.Reset();
					}
				}
				else
				{
					ScriptViewModel.Reset();
				}
			}
			if (ScriptViewModel.IsValid())
			{
				NewScript = ScriptViewModel->GetOriginalScript();
				AddedNode = FNiagaraStackGraphUtilities::AddScriptModuleToStack(NewScript, *Target.Output, TargetIndex);
			}
		}
	}
	if (!NewScript || !AddedNode || NewScript->GetName() != ModuleName)
	{
		const bool bRolledBack = UndoLastEdit(*System);
		ScratchPad->RefreshScriptViewModels();
		OutResult = StructureError(TEXT("SCRATCH_PAD_CREATE_FAILED"), TEXT("Niagara could not create and insert the Scratch Pad module."));
		OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
		return false;
	}
	if (!CompileAndMaybeSave(*System, bSaveAsset, FString::Printf(TEXT("Scratch Pad module %s"), *ModuleName), OutResult))
	{
		ScratchPad->RefreshScriptViewModels();
		return false;
	}
	const TArray<UNiagaraNodeFunctionCall*> Modules = ReadOrderedModuleNodes(*Target.Output);
	const int32 AddedIndex = Modules.IndexOfByKey(AddedNode);
	if (AddedIndex == INDEX_NONE || Modules.Num() != PreviousModuleCount + 1
		|| !System->ScratchPadScripts.Contains(NewScript)
		|| NewScript->GetOuter() != System)
	{
		const bool bRolledBack = UndoLastEdit(*System);
		ScratchPad->RefreshScriptViewModels();
		OutResult = StructureError(TEXT("VALUE_NOT_PERSISTED"), TEXT("The local script or stack node did not survive compile; the edit was rolled back."));
		OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
		return false;
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), System->GetPathName());
	OutResult->SetStringField(TEXT("emitter_name"), Target.EmitterDisplayName);
	OutResult->SetStringField(TEXT("stage"), Target.StageLabel);
	OutResult->SetStringField(TEXT("scratch_pad_script_path"), NewScript->GetPathName());
	OutResult->SetStringField(TEXT("module_name"), AddedNode->GetFunctionName());
	OutResult->SetNumberField(TEXT("module_index"), AddedIndex);
	OutResult->SetStringField(TEXT("compile_status"), TEXT("compiled"));
	OutResult->SetBoolField(TEXT("sample_add_graph_created"), bSampleAddGraph);
	OutResult->SetBoolField(TEXT("saved"), bSaveAsset);
	OutResult->SetBoolField(TEXT("package_dirty"), System->GetOutermost()->IsDirty());
	return true;
}

bool FVFXForgeNiagaraStructureOperations::ExposeScratchPadAddInputs(
	const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	FString AssetPath, ModuleName;
	bool bSave = false;
	if (!IsInGameThread() || !Input.IsValid()
		|| !Input->TryGetStringField(TEXT("asset_path"), AssetPath)
		|| !Input->TryGetStringField(TEXT("module_name"), ModuleName) || ModuleName.IsEmpty()
		|| !ReadSaveFlag(Input, bSave, OutResult))
	{
		OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("Game thread, asset_path, module_name and save_asset are required."));
		return false;
	}
	UNiagaraSystem* System = LoadEditableSystem(AssetPath, OutResult);
	if (!System) return false;
	FNiagaraEditorModule& Editor = FModuleManager::LoadModuleChecked<FNiagaraEditorModule>(TEXT("NiagaraEditor"));
	TSharedPtr<FNiagaraSystemViewModel> VM = Editor.GetExistingViewModelForSystem(System);
	if (VM.IsValid())
	{
		OutResult = StructureError(TEXT("SYSTEM_EDITOR_MUST_BE_CLOSED"), TEXT("Close this System asset editor before exposing inputs; this edits its original graph directly."));
		return false;
	}
	UNiagaraScript* Script = nullptr;
	for (UNiagaraScript* Candidate : System->ScratchPadScripts)
	{
		if (Candidate && Candidate->GetName() == ModuleName) { Script = Candidate; break; }
	}
	UNiagaraScriptSource* Source = Script ? Cast<UNiagaraScriptSource>(Script->GetLatestSource()) : nullptr;
	UNiagaraGraph* Graph = Source ? Source->NodeGraph : nullptr;
	TArray<UNiagaraNodeParameterMapGet*> Gets;
	TArray<UNiagaraNodeOp*> Ops;
	if (Graph) { Graph->GetNodesOfClass(Gets); Graph->GetNodesOfClass(Ops); }
	if (Gets.Num() != 1 || Ops.Num() != 1 || Ops[0]->OpName != FName(TEXT("Numeric::Add")))
	{
		OutResult = StructureError(TEXT("GRAPH_PRECONDITION_FAILED"), TEXT("Expected one Map Get and one Add operation."));
		return false;
	}
	UEdGraphPin* A = Ops[0]->FindPin(FName(TEXT("A")), EGPD_Input);
	UEdGraphPin* B = Ops[0]->FindPin(FName(TEXT("B")), EGPD_Input);
	if (!A || !B || A->LinkedTo.Num() || B->LinkedTo.Num()
		|| Graph->GetScriptVariable(FName(TEXT("Module.A"))) || Graph->GetScriptVariable(FName(TEXT("Module.B"))))
	{
		OutResult = StructureError(TEXT("GRAPH_PRECONDITION_FAILED"), TEXT("Add inputs must be unlinked and Module.A/B must not already exist."));
		return false;
	}
	bool bConnected = true;
	const float DefaultValues[] = { FCString::Atof(*A->DefaultValue), FCString::Atof(*B->DefaultValue) };
	{
		FScopedTransaction Transaction(LOCTEXT("ExposeScratchAddInputs", "Expose Scratch Pad Add Inputs"));
		System->Modify(); Script->Modify(); Graph->Modify(); Gets[0]->Modify(); Ops[0]->Modify();
		const UEdGraphSchema* Schema = Graph->GetSchema();
		for (int32 Index = 0; Index < 2; ++Index)
		{
			const FName PinName(Index == 0 ? TEXT("A") : TEXT("B"));
			FNiagaraVariable Variable(FNiagaraTypeDefinition::GetFloatDef(),
				FName(*FString::Printf(TEXT("Module.%s"), *PinName.ToString())));
			Variable.SetValue(DefaultValues[Index]);
			UNiagaraScriptVariable* ScriptVar = NewObject<UNiagaraScriptVariable>();
			ScriptVar->Init(Variable, FNiagaraVariableMetaData());
			ScriptVar->DefaultMode = ENiagaraDefaultMode::Value;
			ScriptVar->SetDefaultValueData(Variable.GetData());
			FNiagaraStackGraphUtilities::AddNewVariableToParameterMapNode(Gets[0], false, ScriptVar);
			// Live graph notifications can reconstruct operation pins when parameters are added.
			UEdGraphPin* TargetPin = Ops[0]->FindPin(PinName, EGPD_Input);
			UEdGraphPin* ReadPin = Gets[0]->FindPin(Variable.GetName(), EGPD_Output);
			bConnected = Schema && ReadPin && TargetPin && Schema->TryCreateConnection(ReadPin, TargetPin) && bConnected;
		}
		if (bConnected)
		{
			Graph->NotifyGraphChanged();
			Script->MarkScriptAndSourceDesynchronized(TEXT("ExposeScratchPadAddInputs"), FGuid());
			for (TObjectIterator<UNiagaraNodeFunctionCall> It; It; ++It)
			{
				UNiagaraNodeFunctionCall* Reference = *It;
				if (Reference->FunctionScript != Script || !Reference->IsIn(System)) continue;
				Reference->Modify();
				Reference->RefreshFromExternalChanges();
				Reference->MarkNodeRequiresSynchronization(TEXT("ScratchPadInputsExposed"), true);
			}
		}
	}
	if (!bConnected)
	{
		const bool bRolledBack = UndoLastEdit(*System);
		OutResult = StructureError(TEXT("GRAPH_CONNECT_FAILED"), TEXT("Could not connect Module.A/B to Add."));
		OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
		return false;
	}
	if (!CompileAndMaybeSave(*System, bSave, TEXT("Scratch Pad Add inputs"), OutResult))
	{
		return false;
	}
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("script_path"), Script->GetPathName());
	OutResult->SetStringField(TEXT("compile_status"), TEXT("compiled"));
	OutResult->SetBoolField(TEXT("saved"), bSave);
	return true;
}

namespace
{
bool ResolveCustomHlslPinType(const FString& TypeName, FNiagaraTypeDefinition& OutType)
{
	const FString Lower = TypeName.TrimStartAndEnd().ToLower();
	if (Lower == TEXT("float") || Lower == TEXT("scalar")) { OutType = FNiagaraTypeDefinition::GetFloatDef(); return true; }
	if (Lower == TEXT("int") || Lower == TEXT("int32")) { OutType = FNiagaraTypeDefinition::GetIntDef(); return true; }
	if (Lower == TEXT("bool") || Lower == TEXT("boolean")) { OutType = FNiagaraTypeDefinition::GetBoolDef(); return true; }
	if (Lower == TEXT("vec2") || Lower == TEXT("vector2") || Lower == TEXT("float2") || Lower == TEXT("vector2d")) { OutType = FNiagaraTypeDefinition::GetVec2Def(); return true; }
	if (Lower == TEXT("vec3") || Lower == TEXT("vector") || Lower == TEXT("vector3") || Lower == TEXT("float3")) { OutType = FNiagaraTypeDefinition::GetVec3Def(); return true; }
	if (Lower == TEXT("vec4") || Lower == TEXT("vector4") || Lower == TEXT("float4")) { OutType = FNiagaraTypeDefinition::GetVec4Def(); return true; }
	if (Lower == TEXT("color") || Lower == TEXT("linearcolor")) { OutType = FNiagaraTypeDefinition::GetColorDef(); return true; }
	if (Lower == TEXT("position") || Lower == TEXT("niagaraposition")) { OutType = FNiagaraTypeDefinition::GetPositionDef(); return true; }
	if (Lower == TEXT("quat") || Lower == TEXT("quat4f") || Lower == TEXT("quaternion")) { OutType = FNiagaraTypeDefinition::GetQuatDef(); return true; }
	if (Lower == TEXT("matrix") || Lower == TEXT("matrix4") || Lower == TEXT("float4x4")) { OutType = FNiagaraTypeDefinition::GetMatrix4Def(); return true; }
	return false;
}

bool IsValidHlslIdentifier(const FString& Name)
{
	if (Name.IsEmpty() || Name.Len() > 64) return false;
	const TCHAR First = Name[0];
	if (!((First >= TCHAR('a') && First <= TCHAR('z')) || (First >= TCHAR('A') && First <= TCHAR('Z')) || First == TCHAR('_')))
	{
		return false;
	}
	for (int32 i = 1; i < Name.Len(); ++i)
	{
		const TCHAR C = Name[i];
		const bool bValid = (C >= TCHAR('a') && C <= TCHAR('z'))
			|| (C >= TCHAR('A') && C <= TCHAR('Z'))
			|| (C >= TCHAR('0') && C <= TCHAR('9'))
			|| C == TCHAR('_');
		if (!bValid) return false;
	}
	return true;
}
} // namespace

bool FVFXForgeNiagaraStructureOperations::SetScratchPadCustomHlsl(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = StructureError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara edits must run on the game thread."));
		return false;
	}
	if (!UVFXForgeMcpSettings::IsCustomHlslFromMcpAllowed())
	{
		OutResult = StructureError(
			TEXT("CUSTOM_HLSL_DISABLED"),
			FString::Printf(
				TEXT("Custom HLSL authoring from MCP is disabled by safety policy. Enable bAllowCustomHlslFromMcp at: %s"),
				UVFXForgeMcpSettings::GetCustomHlslOptInLocation()));
		return false;
	}
	FString AssetPath, ModuleName, HlslCode;
	bool bSave = false;
	if (!Input.IsValid()
		|| !Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty()
		|| !Input->TryGetStringField(TEXT("module_name"), ModuleName) || ModuleName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("hlsl_code"), HlslCode)
		|| !ReadSaveFlag(Input, bSave, OutResult))
	{
		if (!OutResult.IsValid())
		{
			OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("asset_path, module_name, hlsl_code and save_asset are required."));
		}
		return false;
	}
	if (HlslCode.Len() > 65536)
	{
		OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("hlsl_code exceeds 65536 character limit."));
		return false;
	}
	FString NodeName = TEXT("CustomHlsl");
	if (Input->HasField(TEXT("node_name")))
	{
		if (!Input->TryGetStringField(TEXT("node_name"), NodeName) || !IsValidHlslIdentifier(NodeName))
		{
			OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("node_name must be a valid HLSL identifier (letters, digits, underscore)."));
			return false;
		}
	}

	struct FHlslPinSpec
	{
		FString Name;
		FNiagaraTypeDefinition Type;
		FString ParamName;
		FString DefaultValue;
	};
	TArray<FHlslPinSpec> InputSpecs;
	TArray<FHlslPinSpec> OutputSpecs;
	TSet<FString> UsedPinNames;
	auto ParsePinArray = [&](const TCHAR* FieldName, bool bIsInput, TArray<FHlslPinSpec>& OutSpecs) -> bool
	{
		if (!Input->HasField(FieldName)) return true;
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!Input->TryGetArrayField(FieldName, Arr) || Arr->Num() > 32)
		{
			OutResult = StructureError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s must be an array of at most 32 pin specs."), FieldName));
			return false;
		}
		for (const auto& Item : *Arr)
		{
			if (!Item.IsValid() || Item->Type != EJson::Object)
			{
				OutResult = StructureError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("Each item in %s must be an object."), FieldName));
				return false;
			}
			const auto Obj = Item->AsObject();
			FString PinName, TypeStr;
			if (!Obj->TryGetStringField(TEXT("name"), PinName) || !IsValidHlslIdentifier(PinName)
				|| !Obj->TryGetStringField(TEXT("type"), TypeStr))
			{
				OutResult = StructureError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("Each pin in %s requires valid HLSL identifier 'name' and 'type'."), FieldName));
				return false;
			}
			if (UsedPinNames.Contains(PinName))
			{
				OutResult = StructureError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("Duplicate pin name '%s' across inputs/outputs."), *PinName));
				return false;
			}
			FNiagaraTypeDefinition TypeDef;
			if (!ResolveCustomHlslPinType(TypeStr, TypeDef))
			{
				OutResult = StructureError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("Unsupported Niagara type '%s'. Supported: float, int, bool, vec2, vec3, vec4, color, position, quat, matrix."), *TypeStr));
				return false;
			}
			UsedPinNames.Add(PinName);
			FHlslPinSpec Spec;
			Spec.Name = PinName;
			Spec.Type = TypeDef;
			if (bIsInput)
			{
				Obj->TryGetStringField(TEXT("source_parameter"), Spec.ParamName);
				Obj->TryGetStringField(TEXT("default_value"), Spec.DefaultValue);
			}
			else
			{
				Obj->TryGetStringField(TEXT("target_parameter"), Spec.ParamName);
			}
			OutSpecs.Add(MoveTemp(Spec));
		}
		return true;
	};
	if (!ParsePinArray(TEXT("inputs"), true, InputSpecs) || !ParsePinArray(TEXT("outputs"), false, OutputSpecs))
	{
		return false;
	}

	UNiagaraSystem* System = LoadEditableSystem(AssetPath, OutResult);
	if (!System) return false;
	if (FModuleManager::LoadModuleChecked<FNiagaraEditorModule>(TEXT("NiagaraEditor")).GetExistingViewModelForSystem(System).IsValid())
	{
		OutResult = StructureError(TEXT("SYSTEM_EDITOR_MUST_BE_CLOSED"), TEXT("Close this System asset editor before authoring its original Scratch Pad graph."));
		return false;
	}
	UNiagaraScript* Script = nullptr;
	for (UNiagaraScript* Candidate : System->ScratchPadScripts)
	{
		if (Candidate && Candidate->GetName() == ModuleName) { Script = Candidate; break; }
	}
	UNiagaraScriptSource* Source = Script ? Cast<UNiagaraScriptSource>(Script->GetLatestSource()) : nullptr;
	UNiagaraGraph* Graph = Source ? Source->NodeGraph : nullptr;
	if (!Script || !Graph)
	{
		OutResult = StructureError(TEXT("SCRATCH_PAD_NOT_FOUND"), FString::Printf(TEXT("System-local Scratch Pad '%s' was not found."), *ModuleName));
		return false;
	}
	TArray<UNiagaraNodeParameterMapGet*> Gets;
	TArray<UNiagaraNodeParameterMapSet*> Sets;
	Graph->GetNodesOfClass(Gets);
	Graph->GetNodesOfClass(Sets);
	if (Gets.IsEmpty() || Sets.IsEmpty())
	{
		OutResult = StructureError(TEXT("GRAPH_PRECONDITION_FAILED"), TEXT("Scratch Pad graph requires at least one Map Get and one Map Set node."));
		return false;
	}
	FStrProperty* CustomHlslProp = FindFProperty<FStrProperty>(UNiagaraNodeCustomHlsl::StaticClass(), TEXT("CustomHlsl"));
	if (!CustomHlslProp)
	{
		OutResult = StructureError(TEXT("CUSTOM_HLSL_PROPERTY_UNAVAILABLE"), TEXT("Could not locate UNiagaraNodeCustomHlsl::CustomHlsl property."));
		return false;
	}

	UNiagaraNodeParameterMapGet* MapGet = Gets[0];
	UNiagaraNodeParameterMapSet* MapSet = Sets[0];
	TArray<UNiagaraNodeCustomHlsl*> ExistingNodes;
	Graph->GetNodesOfClass(ExistingNodes);
	UNiagaraNodeCustomHlsl* HlslNode = nullptr;
	for (UNiagaraNodeCustomHlsl* Candidate : ExistingNodes)
	{
		if (Candidate && Candidate->GetFunctionName() == NodeName)
		{
			HlslNode = Candidate;
			break;
		}
	}
	const bool bCreatedNew = (HlslNode == nullptr);
	bool bAllWired = true;
	FString WireFailureReason;
	{
		FScopedTransaction Transaction(LOCTEXT("SetScratchPadCustomHlsl", "Set Niagara Scratch Pad Custom HLSL"));
		System->Modify();
		Script->Modify();
		Graph->Modify();
		MapGet->Modify();
		MapSet->Modify();

		if (!HlslNode)
		{
			HlslNode = NewObject<UNiagaraNodeCustomHlsl>(Graph);
			HlslNode->SetFlags(RF_Transactional);
			Graph->AddNode(HlslNode, false, false);
			HlslNode->CreateNewGuid();
			HlslNode->NodePosX = (MapGet->NodePosX + MapSet->NodePosX) / 2;
			HlslNode->NodePosY = FMath::Max(MapGet->NodePosY, MapSet->NodePosY) + 180;
		}
		else
		{
			HlslNode->Modify();
		}

		HlslNode->ScriptUsage = ENiagaraScriptUsage::Function;
		HlslNode->Signature = FNiagaraFunctionSignature();
		HlslNode->Signature.Name = FName(*NodeName);
		HlslNode->Signature.bSupportsCPU = true;
		HlslNode->Signature.bSupportsGPU = true;
		for (const FHlslPinSpec& Spec : InputSpecs)
		{
			HlslNode->Signature.Inputs.Add(FNiagaraVariable(Spec.Type, FName(*Spec.Name)));
		}
		for (const FHlslPinSpec& Spec : OutputSpecs)
		{
			HlslNode->Signature.Outputs.Add(FNiagaraVariable(Spec.Type, FName(*Spec.Name)));
		}
		HlslNode->OnRenameNode(NodeName);
		CustomHlslProp->SetPropertyValue_InContainer(HlslNode, HlslCode);
		for (UEdGraphPin* OldPin : TArray<UEdGraphPin*>(HlslNode->Pins))
		{
			if (OldPin && OldPin->GetOwningNodeUnchecked() == HlslNode)
			{
				SafeBreakPinLinks(OldPin);
				HlslNode->RemovePin(OldPin);
			}
		}
		HlslNode->AllocateDefaultPins();

		const UEdGraphSchema* Schema = Graph->GetSchema();
		if (!Schema)
		{
			bAllWired = false;
			WireFailureReason = TEXT("Niagara graph schema unavailable.");
		}
		else
		{
			for (const FHlslPinSpec& Spec : InputSpecs)
			{
				UEdGraphPin* InPin = HlslNode->FindPin(FName(*Spec.Name), EGPD_Input);
				if (!InPin)
				{
					bAllWired = false;
					WireFailureReason = FString::Printf(TEXT("CustomHlsl input pin '%s' was not allocated."), *Spec.Name);
					break;
				}
				if (!Spec.ParamName.IsEmpty())
				{
					const FName ParamFName(*Spec.ParamName);
					UEdGraphPin* ReadPin = MapGet->FindPin(ParamFName, EGPD_Output);
					if (!ReadPin)
					{
						FNiagaraStackGraphUtilities::AddNewVariableToParameterMapNode(
							MapGet, false, FNiagaraVariable(Spec.Type, ParamFName));
						ReadPin = MapGet->FindPin(ParamFName, EGPD_Output);
						InPin = HlslNode->FindPin(FName(*Spec.Name), EGPD_Input);
					}
					if (!ReadPin || !InPin || !Schema->TryCreateConnection(ReadPin, InPin))
					{
						bAllWired = false;
						WireFailureReason = FString::Printf(TEXT("Failed to connect MapGet '%s' to CustomHlsl input '%s'."), *Spec.ParamName, *Spec.Name);
						break;
					}
				}
				else if (!Spec.DefaultValue.IsEmpty())
				{
					Schema->TrySetDefaultValue(*InPin, Spec.DefaultValue);
				}
			}
			if (bAllWired)
			{
				for (const FHlslPinSpec& Spec : OutputSpecs)
				{
					UEdGraphPin* OutPin = HlslNode->FindPin(FName(*Spec.Name), EGPD_Output);
					if (!OutPin)
					{
						bAllWired = false;
						WireFailureReason = FString::Printf(TEXT("CustomHlsl output pin '%s' was not allocated."), *Spec.Name);
						break;
					}
					if (!Spec.ParamName.IsEmpty())
					{
						const FName ParamFName(*Spec.ParamName);
						UEdGraphPin* WritePin = MapSet->FindPin(ParamFName, EGPD_Input);
						if (!WritePin)
						{
							FNiagaraStackGraphUtilities::AddNewVariableToParameterMapNode(
								MapSet, true, FNiagaraVariable(Spec.Type, ParamFName));
							WritePin = MapSet->FindPin(ParamFName, EGPD_Input);
							OutPin = HlslNode->FindPin(FName(*Spec.Name), EGPD_Output);
						}
						if (WritePin)
						{
							SafeBreakPinLinks(WritePin);
						}
						if (!WritePin || !OutPin || !Schema->TryCreateConnection(OutPin, WritePin))
						{
							bAllWired = false;
							WireFailureReason = FString::Printf(TEXT("Failed to connect CustomHlsl output '%s' to MapSet '%s'."), *Spec.Name, *Spec.ParamName);
							break;
						}
					}
				}
			}
		}

		if (bAllWired)
		{
			FPropertyChangedEvent PropEvent(CustomHlslProp);
			HlslNode->PostEditChangeProperty(PropEvent);
			Graph->NotifyGraphChanged();
			Script->MarkScriptAndSourceDesynchronized(TEXT("SetScratchPadCustomHlsl"), FGuid());
			for (TObjectIterator<UNiagaraNodeFunctionCall> It; It; ++It)
			{
				UNiagaraNodeFunctionCall* Reference = *It;
				if (Reference->FunctionScript != Script || !Reference->IsIn(System)) continue;
				Reference->Modify();
				Reference->RefreshFromExternalChanges();
				Reference->MarkNodeRequiresSynchronization(TEXT("ScratchPadCustomHlslUpdated"), true);
			}
		}
	}

	if (!bAllWired)
	{
		const bool bRolledBack = UndoLastEdit(*System);
		OutResult = StructureError(TEXT("CUSTOM_HLSL_WIRE_FAILED"), WireFailureReason.IsEmpty() ? TEXT("Failed to wire Custom HLSL node.") : WireFailureReason);
		OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
		return false;
	}
	if (!CompileAndMaybeSave(*System, bSave, FString::Printf(TEXT("Scratch Pad CustomHlsl %s"), *NodeName), OutResult))
	{
		return false;
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), System->GetPathName());
	OutResult->SetStringField(TEXT("script_path"), Script->GetPathName());
	OutResult->SetStringField(TEXT("node_name"), HlslNode->GetFunctionName());
	OutResult->SetStringField(TEXT("node_guid"), HlslNode->NodeGuid.ToString(EGuidFormats::DigitsWithHyphens));
	OutResult->SetBoolField(TEXT("created_new"), bCreatedNew);
	OutResult->SetNumberField(TEXT("input_pin_count"), InputSpecs.Num());
	OutResult->SetNumberField(TEXT("output_pin_count"), OutputSpecs.Num());
	OutResult->SetStringField(TEXT("compile_status"), TEXT("compiled"));
	OutResult->SetBoolField(TEXT("saved"), bSave);
	OutResult->SetBoolField(TEXT("package_dirty"), System->GetOutermost()->IsDirty());
	return true;
}

bool FVFXForgeNiagaraStructureOperations::BuildScratchPadExample(
	const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	FString AssetPath, ModuleName, Recipe;
	bool bSave = false;
	if (!IsInGameThread() || !Input.IsValid()
		|| !Input->TryGetStringField(TEXT("asset_path"), AssetPath)
		|| !Input->TryGetStringField(TEXT("module_name"), ModuleName)
		|| !Input->TryGetStringField(TEXT("recipe"), Recipe)
		|| !ReadSaveFlag(Input, bSave, OutResult))
	{
		OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("asset_path, module_name, recipe and save_asset are required on the game thread."));
		return false;
	}
	if (Recipe != TEXT("multiply_clamp") && Recipe != TEXT("pulse_size") && Recipe != TEXT("color_lerp")
		&& Recipe != TEXT("vector_scale") && Recipe != TEXT("spring_home") && Recipe != TEXT("spring_attraction")
		&& Recipe != TEXT("layout_only") && Recipe != TEXT("compact_layout") && Recipe != TEXT("spring_solver_force") && Recipe != TEXT("pulse_simulation_time"))
	{
		OutResult = StructureError(TEXT("INVALID_RECIPE"), TEXT("Supported: multiply_clamp, pulse_size, vector_scale, color_lerp, spring_home, spring_attraction, spring_solver_force, layout_only, compact_layout, pulse_simulation_time."));
		return false;
	}
	UNiagaraSystem* System = LoadEditableSystem(AssetPath, OutResult);
	if (!System) return false;
	if (FModuleManager::LoadModuleChecked<FNiagaraEditorModule>(TEXT("NiagaraEditor")).GetExistingViewModelForSystem(System).IsValid())
	{
		OutResult = StructureError(TEXT("SYSTEM_EDITOR_MUST_BE_CLOSED"), TEXT("Close this System asset editor before authoring its original Scratch Pad graph."));
		return false;
	}
	UNiagaraScript* Script = nullptr;
	for (UNiagaraScript* Candidate : System->ScratchPadScripts)
		if (Candidate && Candidate->GetName() == ModuleName) { Script = Candidate; break; }
	UNiagaraScriptSource* Source = Script ? Cast<UNiagaraScriptSource>(Script->GetLatestSource()) : nullptr;
	UNiagaraGraph* Graph = Source ? Source->NodeGraph : nullptr;
	TArray<UNiagaraNodeParameterMapGet*> Gets;
	TArray<UNiagaraNodeParameterMapSet*> Sets;
	TArray<UNiagaraNodeOp*> Ops;
	TArray<UNiagaraNodeInput*> Inputs;
	TArray<UNiagaraNodeOutput*> Outputs;
	if (Graph)
	{
		Graph->GetNodesOfClass(Gets); Graph->GetNodesOfClass(Sets); Graph->GetNodesOfClass(Ops);
		Graph->GetNodesOfClass(Inputs); Graph->GetNodesOfClass(Outputs);
	}
	bool bBlank = Graph && Graph->Nodes.Num() == 4 && Ops.IsEmpty();
	if (Graph) for (UEdGraphNode* Node : Graph->Nodes)
	{
		if (!Node->IsA<UNiagaraNodeParameterMapGet>() && !Node->IsA<UNiagaraNodeParameterMapSet>()) continue;
		for (UEdGraphPin* Pin : Node->Pins)
			if (Pin && Pin->PinName.ToString().Contains(TEXT("."))) bBlank = false;
	}
	const bool bTimeMigration = Recipe == TEXT("pulse_simulation_time");
	const bool bForceMigration = Recipe == TEXT("spring_solver_force");
	const bool bCompact = Recipe == TEXT("compact_layout");
	bool bSupportedLayout = Graph && Ops.Num() <= 128;
	if (Graph) for (UEdGraphNode* Node : Graph->Nodes)
		if (!Node->IsA<UNiagaraNodeOp>() && !Node->IsA<UNiagaraNodeInput>() && !Node->IsA<UNiagaraNodeOutput>()
			&& !Node->IsA<UNiagaraNodeParameterMapGet>() && !Node->IsA<UNiagaraNodeParameterMapSet>()
			&& !Node->IsA<UEdGraphNode_Comment>() && !(bCompact && Node->IsA<UNiagaraNodeReroute>())) bSupportedLayout = false;
	if ((Gets.Num() != 1 && !bCompact) || Gets.IsEmpty() || Sets.Num() != 1 || Inputs.Num() != 1 || Outputs.Num() != 1
		|| ((Recipe == TEXT("layout_only") || bCompact) && !bSupportedLayout)
		|| (Recipe != TEXT("layout_only") && !bCompact && !bTimeMigration && !bForceMigration && !bBlank)
		|| (bForceMigration && (Ops.Num() != 23 || !Gets[0]->FindPin(FName(TEXT("Physics.Force")), EGPD_Output)
			|| !Sets[0]->FindPin(FName(TEXT("Physics.Force")), EGPD_Input)
			|| Graph->GetScriptVariable(FName(TEXT("Transient.PhysicsForce")))))
		|| (bTimeMigration && (Ops.Num() != 6 || !Gets[0]->FindPin(FName(TEXT("Engine.Time")), EGPD_Output)
			|| !Sets[0]->FindPin(FName(TEXT("Particles.SpriteSize")), EGPD_Input)
			|| Graph->GetScriptVariable(FName(TEXT("System.Age"))))))
	{
		OutResult = StructureError(TEXT("GRAPH_PRECONDITION_FAILED"), TEXT("Expected the four-node blank Scratch Pad scaffold. Recipes never overwrite an authored graph."));
		return false;
	}
	bool bConnected = true;
	// Multiple readers are supported only by the bounded Spring layout. Refuse
	// before changing positions rather than silently arranging only the first Get.
	if (bCompact && Gets.Num() != 1)
	{
		const TCHAR* ReadNames[] = { TEXT("LayoutRead_Anchor"), TEXT("LayoutRead_Falloff"), TEXT("LayoutRead_Attraction"), TEXT("LayoutRead_Spring"), TEXT("LayoutRead_Damping"), TEXT("LayoutRead_Force") };
		bool bKnownReaders = Gets.Num() == UE_ARRAY_COUNT(ReadNames) && Ops.Num() == 23
			&& Sets[0]->FindPin(FName(TEXT("Transient.PhysicsForce")), EGPD_Input)
			&& Gets.ContainsByPredicate([](UNiagaraNodeParameterMapGet* Get) { return Get->FindPin(FName(TEXT("Particles.HomePosition")), EGPD_Output) != nullptr; });
		for (const TCHAR* Name : ReadNames)
			bKnownReaders &= Gets.ContainsByPredicate([Name](UNiagaraNodeParameterMapGet* Get) { return Get->GetFName() == FName(Name); });
		if (!bKnownReaders)
		{
			OutResult = StructureError(TEXT("LAYOUT_UNSUPPORTED_READERS"), TEXT("Compact layout requires one Map Get or the six local readers of the Spring recipe."));
			return false;
		}
	}
	{
		FScopedTransaction Transaction(LOCTEXT("ScratchExample", "Build Scratch Pad Example"));
		System->Modify(); Script->Modify(); Graph->Modify();
		for (UEdGraphNode* Node : Graph->Nodes) Node->Modify();
		const UEdGraphSchema* Schema = Graph->GetSchema();
		const FNiagaraTypeDefinition Float = FNiagaraTypeDefinition::GetFloatDef();
		if (bTimeMigration)
		{
			bConnected = Graph->RenameParameter(FNiagaraVariable(Float, FName(TEXT("Engine.Time"))), FName(TEXT("System.Age")));
		}
		if (bForceMigration)
		{
			bConnected = Graph->RenameParameter(FNiagaraVariable(FNiagaraTypeDefinition::GetVec3Def(), FName(TEXT("Physics.Force"))), FName(TEXT("Transient.PhysicsForce")));
		}
		auto AddRead = [&](const FNiagaraVariable& Variable, bool bExposed)
		{
			if (bExposed)
			{
				UNiagaraScriptVariable* Var = NewObject<UNiagaraScriptVariable>();
				Var->Init(Variable, FNiagaraVariableMetaData());
				Var->DefaultMode = ENiagaraDefaultMode::Value;
				Var->SetDefaultValueData(Variable.GetData());
				FNiagaraStackGraphUtilities::AddNewVariableToParameterMapNode(Gets[0], false, Var);
			}
			else FNiagaraStackGraphUtilities::AddNewVariableToParameterMapNode(Gets[0], false, Variable);
		};
		auto ReadFloat = [&](const TCHAR* Name, float Value)
		{
			FNiagaraVariable Var(Float, FName(Name)); Var.SetValue(Value); AddRead(Var, true);
		};
		auto Op = [&](const TCHAR* Name, const TCHAR* Comment)
		{
			UNiagaraNodeOp* Node = UE::Niagara::Wizard::Utilities::CreateOpNode(FName(Name), Graph);
			if (!Node) { bConnected = false; return Node; }
			for (const TCHAR* NameToType : { TEXT("A"), TEXT("B"), TEXT("C"), TEXT("Angle"), TEXT("Period"), TEXT("Min"), TEXT("Max"), TEXT("Result") })
			{
				UEdGraphPin* Pin = Node->FindPin(FName(NameToType));
				if (Pin && !Pin->bOrphanedPin) Node->ConvertNumericPinToType(Pin, Float);
			}
			Node->NodeComment = Comment; Node->bCommentBubbleVisible = true;
			Ops.Add(Node); return Node;
		};
		auto Link = [&](UEdGraphNode* From, const TCHAR* FromPin, UEdGraphNode* To, const TCHAR* ToPin)
		{
			UEdGraphPin* A = From ? From->FindPin(FName(FromPin), EGPD_Output) : nullptr;
			UEdGraphPin* B = To ? To->FindPin(FName(ToPin), EGPD_Input) : nullptr;
			bConnected = Schema && A && B && Schema->TryCreateConnection(A, B) && bConnected;
		};
		FNiagaraVariable Write;
		UNiagaraNodeOp* Last = nullptr;
		if (Recipe == TEXT("multiply_clamp"))
		{
			ReadFloat(TEXT("Module.Value"), 0.8f); ReadFloat(TEXT("Module.Gain"), 2.0f);
			ReadFloat(TEXT("Module.Min"), 0.0f); ReadFloat(TEXT("Module.Max"), 1.0f);
			UNiagaraNodeOp* Mul = Op(TEXT("Numeric::Mul"), TEXT("Value x Gain"));
			Last = Op(TEXT("Numeric::Clamp"), TEXT("Limit to Min / Max"));
			Link(Gets[0], TEXT("Module.Value"), Mul, TEXT("A")); Link(Gets[0], TEXT("Module.Gain"), Mul, TEXT("B"));
			Link(Mul, TEXT("Result"), Last, TEXT("A"));
			Link(Gets[0], TEXT("Module.Min"), Last, TEXT("Min")); Link(Gets[0], TEXT("Module.Max"), Last, TEXT("Max"));
			Write = FNiagaraVariable(Float, FName(TEXT("Particles.VFXForgeClampedValue")));
		}
		else if (Recipe == TEXT("pulse_size"))
		{
			AddRead(FNiagaraVariable(Float, FName(TEXT("System.Age"))), false);
			ReadFloat(TEXT("Module.PeriodSeconds"), 1.5f); ReadFloat(TEXT("Module.Amplitude"), 0.65f);
			ReadFloat(TEXT("Module.BaseScale"), 1.0f);
			FNiagaraVariable Size(FNiagaraTypeDefinition::GetVec2Def(), FName(TEXT("Module.Size")));
			Size.SetValue(FVector2f(40, 40)); AddRead(Size, true);
			UNiagaraNodeOp* Period = Op(TEXT("Numeric::Max"), TEXT("Safe period: at least 0.01 seconds"));
			UNiagaraNodeOp* Sine = Op(TEXT("Numeric::Sine"), TEXT("Time / Period -> repeating pulse"));
			UNiagaraNodeOp* Mul = Op(TEXT("Numeric::Mul"), TEXT("Pulse amplitude"));
			UNiagaraNodeOp* Add = Op(TEXT("Numeric::Add"), TEXT("Base + pulse"));
			UNiagaraNodeOp* Positive = Op(TEXT("Numeric::Max"), TEXT("Keep size positive"));
			Last = Op(TEXT("Numeric::Mul"), TEXT("Apply to actual sprite size"));
			if (Period) Schema->TrySetDefaultValue(*Period->FindPin(FName(TEXT("B")), EGPD_Input), TEXT("0.01"));
			if (Positive) Schema->TrySetDefaultValue(*Positive->FindPin(FName(TEXT("B")), EGPD_Input), TEXT("0.05"));
			if (Last)
			{
				Last->ConvertNumericPinToType(Last->FindPin(FName(TEXT("A"))), FNiagaraTypeDefinition::GetVec2Def());
				Last->ConvertNumericPinToType(Last->FindPin(FName(TEXT("Result"))), FNiagaraTypeDefinition::GetVec2Def());
			}
			Link(Gets[0], TEXT("Module.PeriodSeconds"), Period, TEXT("A"));
			Link(Gets[0], TEXT("System.Age"), Sine, TEXT("Angle")); Link(Period, TEXT("Result"), Sine, TEXT("Period"));
			Link(Sine, TEXT("Result"), Mul, TEXT("A")); Link(Gets[0], TEXT("Module.Amplitude"), Mul, TEXT("B"));
			Link(Mul, TEXT("Result"), Add, TEXT("A")); Link(Gets[0], TEXT("Module.BaseScale"), Add, TEXT("B"));
			Link(Add, TEXT("Result"), Positive, TEXT("A"));
			Link(Gets[0], TEXT("Module.Size"), Last, TEXT("A")); Link(Positive, TEXT("Result"), Last, TEXT("B"));
			Write = FNiagaraVariable(FNiagaraTypeDefinition::GetVec2Def(), FName(TEXT("Particles.SpriteSize")));
		}
		else if (Recipe == TEXT("color_lerp"))
		{
			const FNiagaraTypeDefinition Color = FNiagaraTypeDefinition::GetColorDef();
			FNiagaraVariable ColorA(Color, FName(TEXT("Module.ColorA")));
			ColorA.SetValue(FLinearColor(1.0f, 0.03f, 0.01f, 1.0f)); AddRead(ColorA, true);
			FNiagaraVariable ColorB(Color, FName(TEXT("Module.ColorB")));
			ColorB.SetValue(FLinearColor(0.01f, 0.65f, 1.0f, 1.0f)); AddRead(ColorB, true);
			ReadFloat(TEXT("Module.Alpha"), 0.5f);
			UNiagaraNodeOp* Clamp = Op(TEXT("Numeric::Clamp"), TEXT("Alpha clamped to 0..1"));
			if (Clamp)
			{
				Schema->TrySetDefaultValue(*Clamp->FindPin(FName(TEXT("Min")), EGPD_Input), TEXT("0.0"));
				Schema->TrySetDefaultValue(*Clamp->FindPin(FName(TEXT("Max")), EGPD_Input), TEXT("1.0"));
			}
			Last = Op(TEXT("Numeric::Lerp"), TEXT("Blend RGBA in linear color space"));
			if (Last) for (const TCHAR* PinName : { TEXT("A"), TEXT("B"), TEXT("Result") })
				Last->ConvertNumericPinToType(Last->FindPin(FName(PinName)), Color);
			Link(Gets[0], TEXT("Module.Alpha"), Clamp, TEXT("A"));
			Link(Gets[0], TEXT("Module.ColorA"), Last, TEXT("A"));
			Link(Gets[0], TEXT("Module.ColorB"), Last, TEXT("B"));
			// Niagara's Lerp uses internal pin C for the UI's Alpha pin.
			Link(Clamp, TEXT("Result"), Last, TEXT("C"));
			Write = FNiagaraVariable(Color, FName(TEXT("Particles.Color")));
		}
		else if (Recipe == TEXT("spring_home"))
		{
			const FNiagaraTypeDefinition Position = FNiagaraTypeDefinition::GetPositionDef();
			AddRead(FNiagaraVariable(Position, FName(TEXT("Particles.Position"))), false);
			Write = FNiagaraVariable(Position, FName(TEXT("Particles.HomePosition")));
			FNiagaraStackGraphUtilities::AddNewVariableToParameterMapNode(Sets[0], true, Write);
			Link(Gets[0], TEXT("Particles.Position"), Sets[0], TEXT("Particles.HomePosition"));
		}
		else if (Recipe == TEXT("spring_attraction"))
		{
			const FNiagaraTypeDefinition Vec = FNiagaraTypeDefinition::GetVec3Def();
			const FNiagaraTypeDefinition Position = FNiagaraTypeDefinition::GetPositionDef();
			AddRead(FNiagaraVariable(Position, FName(TEXT("Particles.HomePosition"))), false);
			AddRead(FNiagaraVariable(Position, FName(TEXT("Particles.Position"))), false);
			AddRead(FNiagaraVariable(Vec, FName(TEXT("Particles.Velocity"))), false);
			// Value defaults are used only if the incoming map has no writer yet.
			FNiagaraVariable ExistingForce(Vec, FName(TEXT("Transient.PhysicsForce")));
			ExistingForce.SetValue(FVector3f::ZeroVector); AddRead(ExistingForce, true);
			FNiagaraVariable Mass(Float, FName(TEXT("Particles.Mass")));
			Mass.SetValue(1.0f); AddRead(Mass, true);
			AddRead(FNiagaraVariable(Float, FName(TEXT("System.Age"))), false);
			FNiagaraVariable Anchor(Position, FName(TEXT("Module.AttractorPosition")));
			Anchor.SetValue(FNiagaraPosition(100, 0, 0)); AddRead(Anchor, true);
			FNiagaraVariable Motion(Vec, FName(TEXT("Module.MotionOffset")));
			Motion.SetValue(FVector3f(0, 0, 60)); AddRead(Motion, true);
			ReadFloat(TEXT("Module.PeriodSeconds"), 3.0f);
			ReadFloat(TEXT("Module.Stiffness"), 9.0f); ReadFloat(TEXT("Module.Damping"), 6.0f);
			ReadFloat(TEXT("Module.Strength"), 18.0f); ReadFloat(TEXT("Module.Radius"), 300.0f);
			auto Type = [&](UNiagaraNodeOp* Node, const TCHAR* Pin, const FNiagaraTypeDefinition& T)
			{
				if (Node) Node->ConvertNumericPinToType(Node->FindPin(FName(Pin)), T);
			};
			auto VectorOp = [&](const TCHAR* Name, const TCHAR* Comment, bool bVectorB)
			{
				UNiagaraNodeOp* N = Op(Name, Comment); Type(N, TEXT("A"), Vec);
				if (bVectorB) Type(N, TEXT("B"), Vec);
				Type(N, TEXT("Result"), Vec); return N;
			};
			auto Difference = [&](const TCHAR* Comment)
			{
				UNiagaraNodeOp* N = VectorOp(TEXT("Numeric::Subtract"), Comment, true);
				Type(N, TEXT("A"), Position); Type(N, TEXT("B"), Position); return N;
			};
			auto Default = [&](UNiagaraNodeOp* N, const TCHAR* Pin, const TCHAR* Value)
			{
				UEdGraphPin* P = N ? N->FindPin(FName(Pin), EGPD_Input) : nullptr;
				if (P) Schema->TrySetDefaultValue(*P, Value);
				else bConnected = false;
			};
			auto Bounded = [&](const TCHAR* InputName, const TCHAR* Max)
			{
				UNiagaraNodeOp* N = Op(TEXT("Numeric::Clamp"), InputName);
				Default(N, TEXT("Min"), TEXT("0")); Default(N, TEXT("Max"), Max);
				Link(Gets[0], InputName, N, TEXT("A")); return N;
			};
			// Position +/- vector stays Position; Position - Position is a vector (LWC safe).
			UNiagaraNodeOp* Period = Op(TEXT("Numeric::Max"), TEXT("Period >= 0.1 seconds"));
			Default(Period, TEXT("B"), TEXT("0.1")); Link(Gets[0], TEXT("Module.PeriodSeconds"), Period, TEXT("A"));
			UNiagaraNodeOp* Sine = Op(TEXT("Numeric::Sine"), TEXT("Moving anchor, simulation clock"));
			Link(Gets[0], TEXT("System.Age"), Sine, TEXT("Angle")); Link(Period, TEXT("Result"), Sine, TEXT("Period"));
			UNiagaraNodeOp* Offset = VectorOp(TEXT("Numeric::Mul"), TEXT("Sinusoidal offset in simulation space"), false);
			Link(Gets[0], TEXT("Module.MotionOffset"), Offset, TEXT("A")); Link(Sine, TEXT("Result"), Offset, TEXT("B"));
			UNiagaraNodeOp* MovingAnchor = VectorOp(TEXT("Numeric::Add"), TEXT("Anchor Position + offset"), true);
			Type(MovingAnchor, TEXT("A"), Position); Type(MovingAnchor, TEXT("Result"), Position);
			Link(Gets[0], TEXT("Module.AttractorPosition"), MovingAnchor, TEXT("A")); Link(Offset, TEXT("Result"), MovingAnchor, TEXT("B"));
			UNiagaraNodeOp* HomeDelta = Difference(TEXT("Home - current Position"));
			Link(Gets[0], TEXT("Particles.HomePosition"), HomeDelta, TEXT("A")); Link(Gets[0], TEXT("Particles.Position"), HomeDelta, TEXT("B"));
			UNiagaraNodeOp* K = Bounded(TEXT("Module.Stiffness"), TEXT("100"));
			UNiagaraNodeOp* Spring = VectorOp(TEXT("Numeric::Mul"), TEXT("Restoring acceleration"), false);
			Link(HomeDelta, TEXT("Result"), Spring, TEXT("A")); Link(K, TEXT("Result"), Spring, TEXT("B"));
			UNiagaraNodeOp* D = Bounded(TEXT("Module.Damping"), TEXT("30"));
			UNiagaraNodeOp* Drag = VectorOp(TEXT("Numeric::Mul"), TEXT("Damping x Velocity"), false);
			Link(Gets[0], TEXT("Particles.Velocity"), Drag, TEXT("A")); Link(D, TEXT("Result"), Drag, TEXT("B"));
			UNiagaraNodeOp* Return = VectorOp(TEXT("Numeric::Subtract"), TEXT("Spring - damping"), true);
			Link(Spring, TEXT("Result"), Return, TEXT("A")); Link(Drag, TEXT("Result"), Return, TEXT("B"));
			UNiagaraNodeOp* HomeToAnchor = Difference(TEXT("Influence measured from immutable Home"));
			Link(MovingAnchor, TEXT("Result"), HomeToAnchor, TEXT("A")); Link(Gets[0], TEXT("Particles.HomePosition"), HomeToAnchor, TEXT("B"));
			UNiagaraNodeOp* Distance = Op(TEXT("Numeric::Length"), TEXT("Distance to Home")); Type(Distance, TEXT("A"), Vec);
			Link(HomeToAnchor, TEXT("Result"), Distance, TEXT("A"));
			UNiagaraNodeOp* Radius = Op(TEXT("Numeric::Max"), TEXT("Radius >= 1 cm; no divide by zero"));
			Default(Radius, TEXT("B"), TEXT("1")); Link(Gets[0], TEXT("Module.Radius"), Radius, TEXT("A"));
			UNiagaraNodeOp* Ratio = Op(TEXT("Numeric::Div"), TEXT("Distance / safe Radius"));
			Link(Distance, TEXT("Result"), Ratio, TEXT("A")); Link(Radius, TEXT("Result"), Ratio, TEXT("B"));
			UNiagaraNodeOp* Falloff = Op(TEXT("Numeric::Subtract"), TEXT("Linear radial falloff")); Default(Falloff, TEXT("A"), TEXT("1"));
			Link(Ratio, TEXT("Result"), Falloff, TEXT("B"));
			UNiagaraNodeOp* Weight = Op(TEXT("Numeric::Clamp"), TEXT("Influence 0..1")); Default(Weight, TEXT("Min"), TEXT("0")); Default(Weight, TEXT("Max"), TEXT("1"));
			Link(Falloff, TEXT("Result"), Weight, TEXT("A"));
			UNiagaraNodeOp* Strength = Bounded(TEXT("Module.Strength"), TEXT("100"));
			UNiagaraNodeOp* Pull = Op(TEXT("Numeric::Mul"), TEXT("Strength x influence"));
			Link(Strength, TEXT("Result"), Pull, TEXT("A")); Link(Weight, TEXT("Result"), Pull, TEXT("B"));
			UNiagaraNodeOp* ToAnchor = Difference(TEXT("Attractor - current Position"));
			Link(MovingAnchor, TEXT("Result"), ToAnchor, TEXT("A")); Link(Gets[0], TEXT("Particles.Position"), ToAnchor, TEXT("B"));
			UNiagaraNodeOp* Attract = VectorOp(TEXT("Numeric::Mul"), TEXT("Attraction acceleration"), false);
			Link(ToAnchor, TEXT("Result"), Attract, TEXT("A")); Link(Pull, TEXT("Result"), Attract, TEXT("B"));
			UNiagaraNodeOp* Acceleration = VectorOp(TEXT("Numeric::Add"), TEXT("Return + attraction; no integration here"), true);
			Link(Return, TEXT("Result"), Acceleration, TEXT("A")); Link(Attract, TEXT("Result"), Acceleration, TEXT("B"));
			UNiagaraNodeOp* Force = VectorOp(TEXT("Numeric::Mul"), TEXT("Force = acceleration x particle Mass"), false);
			Link(Acceleration, TEXT("Result"), Force, TEXT("A")); Link(Gets[0], TEXT("Particles.Mass"), Force, TEXT("B"));
			Last = VectorOp(TEXT("Numeric::Add"), TEXT("Accumulate Transient.PhysicsForce BEFORE solver"), true);
			Link(Gets[0], TEXT("Transient.PhysicsForce"), Last, TEXT("A")); Link(Force, TEXT("Result"), Last, TEXT("B"));
			Write = FNiagaraVariable(Vec, FName(TEXT("Transient.PhysicsForce")));
		}
		else if (Recipe == TEXT("vector_scale"))
		{
			FNiagaraVariable Direction(FNiagaraTypeDefinition::GetVec3Def(), FName(TEXT("Module.Direction")));
			Direction.SetValue(FVector3f(1, 0, 0)); AddRead(Direction, true);
			ReadFloat(TEXT("Module.Speed"), 120.0f);
			Last = Op(TEXT("Numeric::Mul"), TEXT("Direction x Speed (cm/s); direction is not normalized"));
			if (Last)
			{
				Last->ConvertNumericPinToType(Last->FindPin(FName(TEXT("A"))), FNiagaraTypeDefinition::GetVec3Def());
				Last->ConvertNumericPinToType(Last->FindPin(FName(TEXT("Result"))), FNiagaraTypeDefinition::GetVec3Def());
			}
			Link(Gets[0], TEXT("Module.Direction"), Last, TEXT("A")); Link(Gets[0], TEXT("Module.Speed"), Last, TEXT("B"));
			Write = FNiagaraVariable(FNiagaraTypeDefinition::GetVec3Def(), FName(TEXT("Particles.Velocity")));
		}
		if (Last)
		{
			FNiagaraStackGraphUtilities::AddNewVariableToParameterMapNode(Sets[0], true, Write);
			Link(Last, TEXT("Result"), Sets[0], *Write.GetName().ToString());
		}
		Inputs[0]->NodePosX = -700; Inputs[0]->NodePosY = -220;
		Gets[0]->NodePosX = -1050; Gets[0]->NodePosY = 80;
		for (int32 Index = 0; Index < Ops.Num(); ++Index)
		{
			Ops[Index]->NodePosX = -280 + Index * 300; Ops[Index]->NodePosY = 80;
		}
		Sets[0]->NodePosX = 80 + FMath::Max(0, Ops.Num() - 1) * 300; Sets[0]->NodePosY = -220;
		Outputs[0]->NodePosX = Sets[0]->NodePosX + 460; Outputs[0]->NodePosY = -220;
		// Rank math by its actual upstream connections. Creation order is not data flow.
		auto Trace = [](UEdGraphPin* Pin)
		{
			for (int32 Hop = 0; Pin && Hop < 128; ++Hop)
			{
				UNiagaraNodeReroute* Route = Cast<UNiagaraNodeReroute>(Pin->GetOwningNode());
				if (!Route) return Pin;
				UEdGraphPin* In = Route->GetPassThroughPin(Pin);
				Pin = In && In->LinkedTo.Num() == 1 ? In->LinkedTo[0] : nullptr;
			}
			return static_cast<UEdGraphPin*>(nullptr);
		};
		TMap<UEdGraphNode*, int32> Depth;
		for (UNiagaraNodeOp* Node : Ops) Depth.Add(Node, 0);
		for (int32 Pass = 0; Pass < Ops.Num(); ++Pass)
		{
			bool bChanged = false;
			for (UNiagaraNodeOp* Node : Ops)
			{
				int32 Rank = 0;
				for (UEdGraphPin* Pin : Node->Pins)
					if (Pin && Pin->Direction == EGPD_Input)
						for (UEdGraphPin* Linked : Pin->LinkedTo)
							if (UEdGraphPin* Upstream = Trace(Linked); Upstream && Depth.Contains(Upstream->GetOwningNode()))
								Rank = FMath::Max(Rank, Depth[Upstream->GetOwningNode()] + 1);
				if (Depth[Node] != Rank) { Depth[Node] = Rank; bChanged = true; }
			}
			if (!bChanged) break;
		}
		// A cyclic math graph cannot have a left-to-right layout.
		for (const auto& Entry : Depth) if (Entry.Value >= Ops.Num()) bConnected = false;
		const bool bSpring = Ops.Num() == 23 && Gets.ContainsByPredicate([](UNiagaraNodeParameterMapGet* Get) { return Get->FindPin(FName(TEXT("Particles.HomePosition")), EGPD_Output) != nullptr; })
			&& Sets[0]->FindPin(FName(TEXT("Transient.PhysicsForce")), EGPD_Input);
		const TCHAR* Titles[] = { TEXT("Anchor"), TEXT("Falloff"), TEXT("Attraction"), TEXT("Spring"), TEXT("Damping"), TEXT("Force") };
		// Classification uses recipe node annotations, never rewires or renames pins.
		auto Group = [&](UNiagaraNodeOp* Node)
		{
			if (!bSpring) return 0;
			const FString& C = Node->NodeComment;
			if (C == TEXT("Period >= 0.1 seconds") || C == TEXT("Moving anchor, simulation clock")
				|| C == TEXT("Sinusoidal offset in simulation space") || C == TEXT("Anchor Position + offset")) return 0;
			if (C == TEXT("Influence measured from immutable Home") || C == TEXT("Distance to Home")
				|| C.StartsWith(TEXT("Radius >=")) || C == TEXT("Distance / safe Radius")
				|| C == TEXT("Linear radial falloff") || C == TEXT("Influence 0..1")) return 1;
			if (C == TEXT("Module.Strength") || C == TEXT("Strength x influence")
				|| C == TEXT("Attractor - current Position") || C == TEXT("Attraction acceleration")) return 2;
			if (C == TEXT("Home - current Position") || C == TEXT("Module.Stiffness") || C == TEXT("Restoring acceleration")) return 3;
			if (C == TEXT("Module.Damping") || C == TEXT("Damping x Velocity")) return 4;
			return 5;
		};
		int32 MaxDepth = 0;
		TMap<int32, int32> Rows;
		const int32 SectionY[] = { 100, 540, 980, 1420, 1860, 1420 };
		TArray<TArray<UNiagaraNodeOp*>> Groups; Groups.SetNum(bSpring ? 6 : 1);
		for (UNiagaraNodeOp* Node : Ops)
		{
			const int32 G = Group(Node), D = Depth[Node];
			const int32 Row = Rows.FindOrAdd(G * (Ops.Num() + 1) + D)++;
			Node->NodePosX = -280 + D * 300;
			Node->NodePosY = SectionY[G] + Row * 180;
			Node->bCommentBubbleVisible = false;
			Groups[G].Add(Node); MaxDepth = FMath::Max(MaxDepth, D);
		}
		Sets[0]->NodePosX = Ops.IsEmpty() ? 80 : 80 + MaxDepth * 300;
		Outputs[0]->NodePosX = Sets[0]->NodePosX + 460;
		for (int32 G = 0; G < Groups.Num(); ++G)
		{
			if (Groups[G].IsEmpty()) continue;
			const FString Name = FString::Printf(TEXT("Layout_%s"), bSpring ? Titles[G] : TEXT("Calculation"));
			UEdGraphNode_Comment* Box = nullptr;
			for (UEdGraphNode* Node : Graph->Nodes)
				if (Node->GetName() == Name) Box = Cast<UEdGraphNode_Comment>(Node);
			if (!Box)
			{
				Box = NewObject<UEdGraphNode_Comment>(Graph, FName(*Name), RF_Transactional);
				Box->CreateNewGuid(); Graph->AddNode(Box, false, false);
			}
			Box->Modify(); Box->NodeComment = bSpring ? Titles[G] : TEXT("Calculation");
			Box->FontSize = 20; Box->CommentColor = FLinearColor(0.12f, 0.14f, 0.17f, 1);
			Box->bCommentBubbleVisible_InDetailsPanel = false; Box->bCommentBubbleVisible = false;
			Box->MoveMode = ECommentBoxMode::NoGroupMovement;
			int32 Left = MAX_int32, Top = MAX_int32, Right = MIN_int32, Bottom = MIN_int32;
			for (UNiagaraNodeOp* Node : Groups[G])
			{
				Left = FMath::Min(Left, Node->NodePosX); Top = FMath::Min(Top, Node->NodePosY);
				Right = FMath::Max(Right, Node->NodePosX + FMath::Max(Node->NodeWidth, 240));
				Bottom = FMath::Max(Bottom, Node->NodePosY + FMath::Max(Node->NodeHeight, 150));
			}
			Box->NodePosX = Left - 30; Box->NodePosY = Top - 70;
			Box->NodeWidth = Right - Left + 60; Box->NodeHeight = Bottom - Top + 100;
		}
		if (bCompact && !bSpring && bConnected)
		{
			// Small native graphs keep exact wiring. Measure the reader and math
			// widgets so long input names and larger operation nodes cannot overlap.
			TMap<UEdGraphNode*, FIntPoint> Sizes;
			auto Size = [&](UNiagaraNode* Node)
			{
				if (const FIntPoint* Known = Sizes.Find(Node)) return *Known;
				TSharedPtr<SGraphNode> Widget = Node->CreateVisualWidget();
				if (Widget) Widget->SlatePrepass(1.0f);
				const FVector2D Desired = Widget ? Widget->GetDesiredSize() : FVector2D(240, 160);
				const FIntPoint Value(FMath::Max(180, FMath::CeilToInt(Desired.X)), FMath::Max(80, FMath::CeilToInt(Desired.Y)));
				Sizes.Add(Node, Value); return Value;
			};
			Gets[0]->NodePosX = 0; Gets[0]->NodePosY = 100;
			TArray<int32> Widths; Widths.Init(0, MaxDepth + 1);
			for (auto* Node : Ops) Widths[Depth[Node]] = FMath::Max(Widths[Depth[Node]], Size(Node).X);
			TArray<int32> ColumnX; ColumnX.Add(Size(Gets[0]).X + 80);
			for (int32 C = 1; C < Widths.Num(); ++C) ColumnX.Add(ColumnX[C - 1] + Widths[C - 1] + 80);
			int32 Right = Size(Gets[0]).X, Bottom = Gets[0]->NodePosY + Size(Gets[0]).Y;
			for (int32 C = 0; C < Widths.Num(); ++C)
			{
				int32 NextY = 100;
				for (auto* Node : Ops)
				{
					if (Depth[Node] != C) continue;
					int32 PreferredY = 100;
					for (UEdGraphPin* Pin : Node->Pins)
					{
						if (!Pin || Pin->Direction != EGPD_Input || Pin->LinkedTo.Num() != 1) continue;
						UEdGraphPin* Up = Trace(Pin->LinkedTo[0]);
						if (Up && Depth.Contains(Up->GetOwningNode()))
						{ PreferredY = Up->GetOwningNode()->NodePosY; break; }
					}
					Node->NodePosX = ColumnX[C]; Node->NodePosY = FMath::Max(NextY, PreferredY);
					NextY = Node->NodePosY + Size(Node).Y + 65;
					Right = FMath::Max(Right, Node->NodePosX + Size(Node).X);
					Bottom = FMath::Max(Bottom, NextY - 65);
				}
			}
			Inputs[0]->NodePosX = -Size(Inputs[0]).X - 100; Inputs[0]->NodePosY = -100;
			Sets[0]->NodePosX = Right + 100; Sets[0]->NodePosY = Inputs[0]->NodePosY;
			Outputs[0]->NodePosX = Sets[0]->NodePosX + Size(Sets[0]).X + 100;
			Outputs[0]->NodePosY = Inputs[0]->NodePosY;
			if (auto* Box = FindObject<UEdGraphNode_Comment>(Graph, TEXT("Layout_Calculation")))
			{
				Box->NodePosX = -30; Box->NodePosY = 40;
				Box->NodeWidth = Right + 60; Box->NodeHeight = Bottom - 10;
			}
		}
		if (bCompact && bSpring && bConnected)
		{
			TArray<UNiagaraNodeParameterMapGet*> LocalReads;
			LocalReads.SetNumZeroed(6);
			const bool bAlreadySplit = Gets.Num() == 6;
			if (bAlreadySplit)
			{
				for (int32 G = 0; G < 6; ++G)
					for (UNiagaraNodeParameterMapGet* Get : Gets)
						if (Get->GetName() == FString::Printf(TEXT("LayoutRead_%s"), Titles[G])) LocalReads[G] = Get;
				for (auto* Get : LocalReads)
				{
					UEdGraphPin* P = Get ? Get->FindPin(FName(TEXT("Source")), EGPD_Input) : nullptr;
					UEdGraphPin* Root = P && P->LinkedTo.Num() == 1 ? Trace(P->LinkedTo[0]) : nullptr;
					if (!Root || Root->GetOwningNode() != Inputs[0]) bConnected = false;
				}
			}
			else if (Gets.Num() == 1)
			{
				UNiagaraNodeParameterMapGet* Original = Gets[0];
				UEdGraphPin* Map = Original->FindPin(FName(TEXT("Source")), EGPD_Input);
				UEdGraphPin* SourcePin = Map && Map->LinkedTo.Num() == 1 ? Trace(Map->LinkedTo[0]) : nullptr;
				if (!SourcePin || SourcePin->GetOwningNode() != Inputs[0]) bConnected = false;
				for (int32 G = 0; bConnected && G < 6; ++G)
				{
					auto* Get = NewObject<UNiagaraNodeParameterMapGet>(Graph, FName(*FString::Printf(TEXT("LayoutRead_%s"), Titles[G])), RF_Transactional);
					Get->CreateNewGuid(); Graph->AddNode(Get, false, false); Get->AllocateDefaultPins();
					LocalReads[G] = Get;
					bConnected &= Schema->TryCreateConnection(SourcePin, Get->FindPin(FName(TEXT("Source")), EGPD_Input));
					for (UNiagaraNodeOp* Node : Groups[G]) for (UEdGraphPin* Pin : Node->Pins)
					{
						if (!Pin || Pin->Direction != EGPD_Input || Pin->LinkedTo.Num() != 1) continue;
						UEdGraphPin* Old = Pin->LinkedTo[0];
						if (Old->GetOwningNode() != Original) continue;
						UEdGraphPin* OldDefault = VFXForgeNiagaraReadPin::Default(Original, Old);
						if (!OldDefault) { bConnected = false; break; }
						// Linked fallback graphs are not rewritten by this bounded layout.
						if (OldDefault && !OldDefault->LinkedTo.IsEmpty()) { bConnected = false; break; }
						UEdGraphPin* Read = Get->FindPin(Old->PinName, EGPD_Output);
						if (!Read)
						{
							FNiagaraStackGraphUtilities::AddNewVariableToParameterMapNode(Get, false,
								FNiagaraVariable(UEdGraphSchema_Niagara::PinTypeToTypeDefinition(Old->PinType), Old->PinName));
							Read = Get->FindPin(Old->PinName, EGPD_Output);
							UEdGraphPin* Default = VFXForgeNiagaraReadPin::Default(Get, Read);
							if (!Default) { bConnected = false; break; }
							if (Default && OldDefault)
							{
								Default->DefaultValue = OldDefault->DefaultValue; Default->DefaultTextValue = OldDefault->DefaultTextValue;
								Default->DefaultObject = OldDefault->DefaultObject; Default->AutogeneratedDefaultValue = OldDefault->AutogeneratedDefaultValue;
							}
						}
						Pin->BreakLinkTo(Old);
						bConnected &= Read && Schema->TryCreateConnection(Read, Pin);
					}
				}
				if (bConnected)
				{
					for (UEdGraphPin* Pin : Original->Pins)
						if (Pin && Pin->Direction == EGPD_Output && !Pin->LinkedTo.IsEmpty()) bConnected = false;
					if (bConnected) { Original->BreakAllNodeLinks(); Graph->RemoveNode(Original); }
				}
			}
			else bConnected = false;
			if (bConnected)
			{
				TMap<UEdGraphNode*, FVector2f> Sizes;
				TMap<UEdGraphPin*, float> PinY;
				auto Size = [&](UNiagaraNode* Node)
				{
					if (const FVector2f* Known = Sizes.Find(Node)) return *Known;
					TSharedPtr<SGraphNode> Widget = Node->CreateVisualWidget();
					if (Widget) Widget->SlatePrepass(1.0f);
					FVector2f Value = Widget ? FVector2f(Widget->GetDesiredSize()) : FVector2f(240, 160);
					Value.X = FMath::Max(Value.X, 180.0f); Value.Y = FMath::Max(Value.Y, 80.0f);
					if (Widget)
					{
						TFunction<void(const TSharedRef<SWidget>&, const FGeometry&, int32)> Visit;
						Visit = [&](const TSharedRef<SWidget>& W, const FGeometry& Geometry, int32 Level)
						{
							if (Level > 32) return;
							for (UEdGraphPin* Pin : Node->Pins)
								if (Pin && Widget->FindWidgetForPin(Pin).Get() == &W.Get())
									PinY.Add(Pin, Geometry.GetAbsolutePosition().Y + Geometry.GetLocalSize().Y * 0.5f);
							FArrangedChildren Children(EVisibility::Visible); W->ArrangeChildren(Geometry, Children);
							for (int32 I = 0; I < Children.Num(); ++I) Visit(Children[I].Widget, Children[I].Geometry, Level + 1);
						};
						Visit(Widget.ToSharedRef(), FGeometry::MakeRoot(Value, FSlateLayoutTransform()), 0);
					}
					Sizes.Add(Node, Value); return Value;
				};
				// Pack within each section, rather than leaving global-depth gaps inside it.
				FIntPoint SectionExtent[6];
				for (int32 G = 0; G < 6; ++G)
				{
					TMap<UEdGraphNode*, int32> LocalDepth;
					for (auto* Node : Groups[G]) LocalDepth.Add(Node, 0);
					for (int32 Pass = 0; Pass < Groups[G].Num(); ++Pass)
						for (auto* Node : Groups[G]) for (UEdGraphPin* Pin : Node->Pins)
							if (Pin && Pin->Direction == EGPD_Input) for (UEdGraphPin* LinkPin : Pin->LinkedTo)
								if (UEdGraphPin* Up = Trace(LinkPin); Up && LocalDepth.Contains(Up->GetOwningNode()))
									LocalDepth[Node] = FMath::Max(LocalDepth[Node], LocalDepth[Up->GetOwningNode()] + 1);
					TArray<int32> Widths; Widths.Init(0, Groups[G].Num());
					for (auto* Node : Groups[G]) Widths[LocalDepth[Node]] = FMath::Max(Widths[LocalDepth[Node]], FMath::CeilToInt(Size(Node).X));
					TArray<int32> ColumnX; ColumnX.Add(FMath::CeilToInt(Size(LocalReads[G]).X) + 80);
					for (int32 C = 1; C < Widths.Num(); ++C) ColumnX.Add(ColumnX[C - 1] + Widths[C - 1] + 70);
					TMap<int32, int32> NextY;
					int32 Right = 0, Bottom = FMath::CeilToInt(Size(LocalReads[G]).Y);
					for (int32 Column = 0; Column < Widths.Num(); ++Column) for (auto* Node : Groups[G])
					{
						const int32 C = LocalDepth[Node]; int32& Y = NextY.FindOrAdd(C);
						if (C != Column) continue;
						int32 AlignedY = Y;
						for (UEdGraphPin* Pin : Node->Pins)
						{
							if (!Pin || Pin->Direction != EGPD_Input || Pin->LinkedTo.Num() != 1) continue;
							UEdGraphPin* Up = Trace(Pin->LinkedTo[0]);
							if (!Up || !LocalDepth.Contains(Up->GetOwningNode()) || !PinY.Contains(Pin) || !PinY.Contains(Up)) continue;
							AlignedY = FMath::Max(Y, FMath::RoundToInt(Up->GetOwningNode()->NodePosY + PinY[Up] - PinY[Pin])); break;
						}
						Node->NodePosX = ColumnX[C]; Node->NodePosY = AlignedY;
						Y = AlignedY + FMath::CeilToInt(Size(Node).Y) + 65;
						Right = FMath::Max(Right, Node->NodePosX + FMath::CeilToInt(Size(Node).X)); Bottom = FMath::Max(Bottom, Y - 65);
					}
					SectionExtent[G] = FIntPoint(Right, Bottom);
				}
				const int32 Gap = 180;
				FIntPoint Origins[6]; Origins[0] = FIntPoint(0, 100);
				Origins[1] = FIntPoint(SectionExtent[0].X + Gap, 100);
				Origins[2] = FIntPoint(Origins[1].X + SectionExtent[1].X + Gap, 100);
				Origins[3] = FIntPoint(Origins[1].X, 100 + FMath::Max3(SectionExtent[0].Y, SectionExtent[1].Y, SectionExtent[2].Y) + Gap);
				Origins[4] = FIntPoint(Origins[3].X, Origins[3].Y + SectionExtent[3].Y + Gap);
				Origins[5] = FIntPoint(Origins[2].X + SectionExtent[2].X + Gap, Origins[3].Y);
				for (int32 G = 0; G < 6; ++G)
				{
					LocalReads[G]->NodePosX = Origins[G].X; LocalReads[G]->NodePosY = Origins[G].Y;
					for (auto* Node : Groups[G]) { Node->NodePosX += Origins[G].X; Node->NodePosY += Origins[G].Y; }
					for (UEdGraphNode* Node : Graph->Nodes) if (Node->GetName() == FString::Printf(TEXT("Layout_%s"), Titles[G]))
					{
						Node->NodePosX = Origins[G].X - 30; Node->NodePosY = Origins[G].Y - 60;
						Node->NodeWidth = SectionExtent[G].X + 60; Node->NodeHeight = SectionExtent[G].Y + 90;
					}
				}
				const int32 TrunkY = Origins[3].Y - 100;
				Inputs[0]->NodePosX = -400; Inputs[0]->NodePosY = TrunkY - 35;
				Sets[0]->NodePosX = Origins[5].X + SectionExtent[5].X + Gap;
				Sets[0]->NodePosY = TrunkY - 35;
				Outputs[0]->NodePosX = Sets[0]->NodePosX + FMath::CeilToInt(Size(Sets[0]).X) + 100;
				Outputs[0]->NodePosY = Sets[0]->NodePosY;
				// One shared map junction above the sections; all reads see the same map.
				UNiagaraNodeReroute* Bus = FindObject<UNiagaraNodeReroute>(Graph, TEXT("LayoutMap"));
				if (!Bus) { Bus = NewObject<UNiagaraNodeReroute>(Graph, TEXT("LayoutMap"), RF_Transactional); Bus->CreateNewGuid(); Graph->AddNode(Bus, false, false); Bus->AllocateDefaultPins(); }
				Bus->NodePosX = 0; Bus->NodePosY = TrunkY;
				UEdGraphPin* BusIn = Bus->Pins[0]; UEdGraphPin* BusOut = Bus->Pins[1];
				UEdGraphPin* InputMap = Inputs[0]->Pins[0];
				bConnected &= BusIn->LinkedTo.Contains(InputMap) || Schema->TryCreateConnection(InputMap, BusIn);
				for (auto* Get : LocalReads) { auto* P = Get->FindPin(FName(TEXT("Source")), EGPD_Input); P->BreakAllPinLinks(); bConnected &= Schema->TryCreateConnection(BusOut, P); }
				UEdGraphPin* SetSource = Sets[0]->FindPin(FName(TEXT("Source")), EGPD_Input);
				SetSource->BreakAllPinLinks(); bConnected &= Schema->TryCreateConnection(BusOut, SetSource);
				// The anchor-to-attraction jump bypasses Falloff; carry it above that box.
				UNiagaraNodeOp** Target = Ops.FindByPredicate([](UNiagaraNodeOp* N) { return N->NodeComment == TEXT("Attractor - current Position"); });
				UEdGraphPin* TargetPin = Target ? (*Target)->FindPin(FName(TEXT("A")), EGPD_Input) : nullptr;
				UEdGraphPin* AnchorOut = TargetPin && TargetPin->LinkedTo.Num() == 1 ? Trace(TargetPin->LinkedTo[0]) : nullptr;
				if (AnchorOut)
				{
					auto Junction = [&](const TCHAR* Name, int32 X)
					{
						auto* N = FindObject<UNiagaraNodeReroute>(Graph, Name);
						if (!N) { N = NewObject<UNiagaraNodeReroute>(Graph, FName(Name), RF_Transactional); N->CreateNewGuid(); Graph->AddNode(N, false, false); N->AllocateDefaultPins(); }
						N->Modify(); N->NodePosX = X; N->NodePosY = Origins[0].Y - 100; return N;
					};
					auto* A = Junction(TEXT("LayoutLane_Anchor"), Origins[0].X + SectionExtent[0].X + 65);
					auto* B = Junction(TEXT("LayoutLane_Attraction"), (*Target)->NodePosX - 65);
					bConnected &= A->Pins[0]->LinkedTo.Contains(AnchorOut) || Schema->TryCreateConnection(AnchorOut, A->Pins[0]);
					bConnected &= B->Pins[0]->LinkedTo.Contains(A->Pins[1]) || Schema->TryCreateConnection(A->Pins[1], B->Pins[0]);
					TargetPin->BreakAllPinLinks(); bConnected &= Schema->TryCreateConnection(B->Pins[1], TargetPin);
				}
			}
		}
		Graph->NotifyGraphChanged(); Script->MarkScriptAndSourceDesynchronized(TEXT("ScratchExample"), FGuid());
		for (TObjectIterator<UNiagaraNodeFunctionCall> It; It; ++It)
		{
			if (It->FunctionScript != Script || !It->IsIn(System)) continue;
			It->Modify(); It->RefreshFromExternalChanges(); It->MarkNodeRequiresSynchronization(TEXT("ScratchExample"), true);
		}
	}
	if (!bConnected)
	{
		const bool bRolledBack = UndoLastEdit(*System);
		OutResult = StructureError(TEXT("GRAPH_CONNECT_FAILED"), TEXT("A recipe pin could not be connected."));
		OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack); return false;
	}
	if (!CompileAndMaybeSave(*System, bSave, TEXT("Scratch Pad example"), OutResult)) return false;
	OutResult = MakeShared<FJsonObject>(); OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("script_path"), Script->GetPathName());
	OutResult->SetStringField(TEXT("recipe"), Recipe); OutResult->SetNumberField(TEXT("operation_count"), Ops.Num());
	OutResult->SetBoolField(TEXT("saved"), bSave); return true;
}

namespace
{
bool ResolveScratchPadGraphType(const FString& TypeName, FNiagaraTypeDefinition& OutType)
{
	const FString Lower = TypeName.TrimStartAndEnd().ToLower();
	if (Lower == TEXT("float") || Lower == TEXT("scalar")) { OutType = FNiagaraTypeDefinition::GetFloatDef(); return true; }
	if (Lower == TEXT("vec2") || Lower == TEXT("vector2") || Lower == TEXT("float2") || Lower == TEXT("vector2d")) { OutType = FNiagaraTypeDefinition::GetVec2Def(); return true; }
	if (Lower == TEXT("vec3") || Lower == TEXT("vector") || Lower == TEXT("vector3") || Lower == TEXT("float3")) { OutType = FNiagaraTypeDefinition::GetVec3Def(); return true; }
	if (Lower == TEXT("vec4") || Lower == TEXT("vector4") || Lower == TEXT("float4")) { OutType = FNiagaraTypeDefinition::GetVec4Def(); return true; }
	if (Lower == TEXT("color") || Lower == TEXT("linearcolor")) { OutType = FNiagaraTypeDefinition::GetColorDef(); return true; }
	if (Lower == TEXT("position") || Lower == TEXT("niagaraposition")) { OutType = FNiagaraTypeDefinition::GetPositionDef(); return true; }
	if (Lower == TEXT("int") || Lower == TEXT("int32")) { OutType = FNiagaraTypeDefinition::GetIntDef(); return true; }
	if (Lower == TEXT("bool") || Lower == TEXT("boolean")) { OutType = FNiagaraTypeDefinition::GetBoolDef(); return true; }
	return false;
}

bool TryExtractComponents(
	const TSharedPtr<FJsonValue>& Val,
	int32 ExpectedCount,
	bool bColorKeys,
	TArray<float>& OutComps)
{
	OutComps.Reset();
	if (!Val.IsValid()) return false;
	if (Val->Type == EJson::Array)
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!Val->TryGetArray(Arr) || !Arr) return false;
		if (Arr->Num() != ExpectedCount && !(bColorKeys && ExpectedCount == 4 && Arr->Num() == 3)) return false;
		for (const TSharedPtr<FJsonValue>& Elem : *Arr)
		{
			double N = 0.0;
			if (!Elem.IsValid() || Elem->Type != EJson::Number || !Elem->TryGetNumber(N) || !FMath::IsFinite(N)) return false;
			OutComps.Add(static_cast<float>(N));
		}
		if (bColorKeys && ExpectedCount == 4 && OutComps.Num() == 3) OutComps.Add(1.0f);
		return OutComps.Num() == ExpectedCount;
	}
	if (Val->Type == EJson::Object)
	{
		const TSharedPtr<FJsonObject>* Obj = nullptr;
		if (!Val->TryGetObject(Obj) || !Obj || !Obj->IsValid()) return false;
		const TCHAR* KeysVec[4] = { TEXT("x"), TEXT("y"), TEXT("z"), TEXT("w") };
		const TCHAR* KeysCol[4] = { TEXT("r"), TEXT("g"), TEXT("b"), TEXT("a") };
		const TCHAR* const* Keys = bColorKeys ? KeysCol : KeysVec;
		for (int32 i = 0; i < ExpectedCount; ++i)
		{
			double N = 0.0;
			const TSharedPtr<FJsonValue> Field = (*Obj)->TryGetField(Keys[i]);
			if (!Field.IsValid())
			{
				if (bColorKeys && i == 3) { OutComps.Add(1.0f); continue; }
				return false;
			}
			if (Field->Type != EJson::Number || !Field->TryGetNumber(N) || !FMath::IsFinite(N)) return false;
			OutComps.Add(static_cast<float>(N));
		}
		return OutComps.Num() == ExpectedCount;
	}
	return false;
}

bool ApplyJsonDefaultToNiagaraVariable(
	const FNiagaraTypeDefinition& Type,
	const TSharedPtr<FJsonValue>& Val,
	FNiagaraVariable& OutVar,
	FString& OutError)
{
	if (!Val.IsValid() || Val->IsNull())
	{
		OutError = TEXT("Default value cannot be null.");
		return false;
	}
	if (Type == FNiagaraTypeDefinition::GetFloatDef())
	{
		double N = 0.0;
		FString Str;
		if (Val->Type == EJson::Number && Val->TryGetNumber(N) && FMath::IsFinite(N))
		{
			OutVar.SetValue<float>(static_cast<float>(N));
			return true;
		}
		if (Val->Type == EJson::String && Val->TryGetString(Str) && LexTryParseString(N, *Str) && FMath::IsFinite(N))
		{
			OutVar.SetValue<float>(static_cast<float>(N));
			return true;
		}
		OutError = TEXT("Expected a finite number for float default.");
		return false;
	}
	if (Type == FNiagaraTypeDefinition::GetIntDef())
	{
		double N = 0.0;
		int32 I = 0;
		FString Str;
		if (Val->Type == EJson::Number && Val->TryGetNumber(N) && FMath::IsFinite(N) && FMath::FloorToDouble(N) == N
			&& N >= static_cast<double>(MIN_int32) && N <= static_cast<double>(MAX_int32))
		{
			OutVar.SetValue<int32>(static_cast<int32>(N));
			return true;
		}
		if (Val->Type == EJson::String && Val->TryGetString(Str) && LexTryParseString(I, *Str))
		{
			OutVar.SetValue<int32>(I);
			return true;
		}
		OutError = TEXT("Expected a whole integer for int default.");
		return false;
	}
	if (Type == FNiagaraTypeDefinition::GetBoolDef())
	{
		bool B = false;
		FString Str;
		if (Val->Type == EJson::Boolean && Val->TryGetBool(B))
		{
			OutVar.SetValue<FNiagaraBool>(FNiagaraBool(B));
			return true;
		}
		if (Val->Type == EJson::String && Val->TryGetString(Str))
		{
			const FString Lower = Str.TrimStartAndEnd().ToLower();
			if (Lower == TEXT("true") || Lower == TEXT("1")) { OutVar.SetValue<FNiagaraBool>(FNiagaraBool(true)); return true; }
			if (Lower == TEXT("false") || Lower == TEXT("0")) { OutVar.SetValue<FNiagaraBool>(FNiagaraBool(false)); return true; }
		}
		OutError = TEXT("Expected a boolean for bool default.");
		return false;
	}
	TArray<float> C;
	if (Type == FNiagaraTypeDefinition::GetVec2Def())
	{
		if (TryExtractComponents(Val, 2, false, C)) { OutVar.SetValue<FVector2f>(FVector2f(C[0], C[1])); return true; }
		OutError = TEXT("Expected [x,y] or {x,y} for vec2 default.");
		return false;
	}
	if (Type == FNiagaraTypeDefinition::GetVec3Def())
	{
		if (TryExtractComponents(Val, 3, false, C)) { OutVar.SetValue<FVector3f>(FVector3f(C[0], C[1], C[2])); return true; }
		OutError = TEXT("Expected [x,y,z] or {x,y,z} for vec3 default.");
		return false;
	}
	if (Type == FNiagaraTypeDefinition::GetPositionDef())
	{
		if (TryExtractComponents(Val, 3, false, C)) { OutVar.SetValue<FNiagaraPosition>(FNiagaraPosition(C[0], C[1], C[2])); return true; }
		OutError = TEXT("Expected [x,y,z] or {x,y,z} for position default.");
		return false;
	}
	if (Type == FNiagaraTypeDefinition::GetVec4Def())
	{
		if (TryExtractComponents(Val, 4, false, C)) { OutVar.SetValue<FVector4f>(FVector4f(C[0], C[1], C[2], C[3])); return true; }
		OutError = TEXT("Expected [x,y,z,w] or {x,y,z,w} for vec4 default.");
		return false;
	}
	if (Type == FNiagaraTypeDefinition::GetColorDef())
	{
		if (TryExtractComponents(Val, 4, true, C)) { OutVar.SetValue<FLinearColor>(FLinearColor(C[0], C[1], C[2], C[3])); return true; }
		OutError = TEXT("Expected [r,g,b,a] or {r,g,b,a} for color default.");
		return false;
	}
	OutError = FString::Printf(TEXT("Unsupported default value type '%s'."), *Type.GetName());
	return false;
}

FString NormalizeScratchOpName(const FString& RawOp)
{
	const FString Trimmed = RawOp.TrimStartAndEnd();
	if (Trimmed.Equals(TEXT("Numeric::Cross"), ESearchCase::IgnoreCase) || Trimmed.Equals(TEXT("Cross"), ESearchCase::IgnoreCase))
		return TEXT("Vector3::Cross");
	if (Trimmed.Equals(TEXT("Numeric::Multiply"), ESearchCase::IgnoreCase))
		return TEXT("Numeric::Mul");
	if (Trimmed.Equals(TEXT("Numeric::Divide"), ESearchCase::IgnoreCase))
		return TEXT("Numeric::Div");
	if (Trimmed.Equals(TEXT("Numeric::Sin"), ESearchCase::IgnoreCase))
		return TEXT("Numeric::Sine");
	if (Trimmed.Equals(TEXT("Numeric::Cos"), ESearchCase::IgnoreCase))
		return TEXT("Numeric::Cosine");
	return Trimmed;
}

FNiagaraTypeDefinition InferTypeFromDefaultJson(const TSharedPtr<FJsonValue>& Val)
{
	if (!Val.IsValid()) return FNiagaraTypeDefinition::GetFloatDef();
	if (Val->Type == EJson::Boolean) return FNiagaraTypeDefinition::GetBoolDef();
	if (Val->Type == EJson::Array)
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (Val->TryGetArray(Arr) && Arr)
		{
			if (Arr->Num() == 2) return FNiagaraTypeDefinition::GetVec2Def();
			if (Arr->Num() == 3) return FNiagaraTypeDefinition::GetVec3Def();
			if (Arr->Num() == 4) return FNiagaraTypeDefinition::GetVec4Def();
		}
	}
	if (Val->Type == EJson::Object)
	{
		const TSharedPtr<FJsonObject>* Obj = nullptr;
		if (Val->TryGetObject(Obj) && Obj && Obj->IsValid())
		{
			if ((*Obj)->HasField(TEXT("r")) && (*Obj)->HasField(TEXT("g")) && (*Obj)->HasField(TEXT("b")))
				return FNiagaraTypeDefinition::GetColorDef();
			if ((*Obj)->HasField(TEXT("w"))) return FNiagaraTypeDefinition::GetVec4Def();
			if ((*Obj)->HasField(TEXT("z"))) return FNiagaraTypeDefinition::GetVec3Def();
			if ((*Obj)->HasField(TEXT("y"))) return FNiagaraTypeDefinition::GetVec2Def();
		}
	}
	return FNiagaraTypeDefinition::GetFloatDef();
}

int32 NumericTypeWidth(const FNiagaraTypeDefinition& Type)
{
	if (Type == FNiagaraTypeDefinition::GetColorDef() || Type == FNiagaraTypeDefinition::GetVec4Def()) return 4;
	if (Type == FNiagaraTypeDefinition::GetVec3Def() || Type == FNiagaraTypeDefinition::GetPositionDef()) return 3;
	if (Type == FNiagaraTypeDefinition::GetVec2Def()) return 2;
	if (Type == FNiagaraTypeDefinition::GetFloatDef()) return 1;
	if (Type == FNiagaraTypeDefinition::GetIntDef()) return 0;
	return -1;
}

FNiagaraTypeDefinition InferLwcOpOutputType(const FName& OpName, const TArray<FNiagaraTypeDefinition>& InTypes)
{
	const FNiagaraTypeDefinition PosDef = FNiagaraTypeDefinition::GetPositionDef();
	const FNiagaraTypeDefinition Vec3Def = FNiagaraTypeDefinition::GetVec3Def();
	const FNiagaraTypeDefinition FloatDef = FNiagaraTypeDefinition::GetFloatDef();
	const FString OpStr = OpName.ToString();

	if (OpStr == TEXT("Numeric::Length") || OpStr == TEXT("Numeric::Dot")
		|| OpStr == TEXT("Numeric::Noise") || OpStr == TEXT("Numeric::DistancePos"))
	{
		return FloatDef;
	}
	if (OpStr == TEXT("Vector3::Cross"))
	{
		return Vec3Def;
	}

	int32 PosCount = 0;
	FNiagaraTypeDefinition Widest = FloatDef;
	int32 WidestRank = -1;
	for (const FNiagaraTypeDefinition& T : InTypes)
	{
		if (T == PosDef) ++PosCount;
		const int32 Rank = NumericTypeWidth(T);
		if (Rank > WidestRank)
		{
			WidestRank = Rank;
			Widest = T;
		}
	}

	if (OpStr == TEXT("Numeric::Subtract"))
	{
		if (PosCount >= 2) return Vec3Def;
		if (PosCount == 1) return PosDef;
	}
	if (OpStr == TEXT("Numeric::Add"))
	{
		if (PosCount >= 1) return PosDef;
	}
	if (OpStr == TEXT("Numeric::Lerp"))
	{
		if (PosCount >= 2) return PosDef;
	}
	if (Widest == PosDef)
	{
		return Vec3Def;
	}
	return WidestRank >= 0 ? Widest : FloatDef;
}

bool IsUsableDataPin(const UEdGraphPin* Pin, EEdGraphPinDirection Dir)
{
	return Pin != nullptr
		&& Pin->Direction == Dir
		&& !Pin->bOrphanedPin
		&& Pin->PinType.PinCategory != UEdGraphSchema_Niagara::PinCategoryMisc;
}

UEdGraphPin* ResolveScratchGraphPin(
	UEdGraphNode* Node,
	const FString& PinName,
	EEdGraphPinDirection Dir,
	const FString& NodeKind)
{
	if (!Node || PinName.IsEmpty()) return nullptr;
	if (UEdGraphPin* Exact = Node->FindPin(FName(*PinName), Dir))
	{
		if (IsUsableDataPin(Exact, Dir)) return Exact;
	}
	for (UEdGraphPin* Pin : Node->Pins)
	{
		if (!IsUsableDataPin(Pin, Dir)) continue;
		if (Pin->PinName.ToString().Equals(PinName, ESearchCase::IgnoreCase)
			|| (!Pin->PinFriendlyName.IsEmpty() && Pin->PinFriendlyName.ToString().Equals(PinName, ESearchCase::IgnoreCase)))
		{
			return Pin;
		}
	}
	// Ergonomic aliases for Niagara's internal pin naming.
	if (const UNiagaraNodeOp* OpNode = Cast<UNiagaraNodeOp>(Node))
	{
		if (OpNode->OpName == FName(TEXT("Numeric::Lerp")) && Dir == EGPD_Input && PinName.Equals(TEXT("Alpha"), ESearchCase::IgnoreCase))
		{
			return Node->FindPin(FName(TEXT("C")), EGPD_Input);
		}
		if (Dir == EGPD_Output && (PinName.Equals(TEXT("Out"), ESearchCase::IgnoreCase) || PinName.Equals(TEXT("Output"), ESearchCase::IgnoreCase)))
		{
			if (UEdGraphPin* Res = Node->FindPin(FName(TEXT("Result")), EGPD_Output)) return Res;
		}
	}
	if (NodeKind == TEXT("break_vec3") && Dir == EGPD_Input
		&& (PinName.Equals(TEXT("In"), ESearchCase::IgnoreCase) || PinName.Equals(TEXT("Input"), ESearchCase::IgnoreCase)
			|| PinName.Equals(TEXT("Vector"), ESearchCase::IgnoreCase) || PinName.Equals(TEXT("Vec3"), ESearchCase::IgnoreCase)
			|| PinName.Equals(TEXT("Value"), ESearchCase::IgnoreCase) || PinName.Equals(TEXT("A"), ESearchCase::IgnoreCase)))
	{
		for (UEdGraphPin* Pin : Node->Pins)
			if (IsUsableDataPin(Pin, EGPD_Input)) return Pin;
	}
	if (NodeKind == TEXT("make_vec3") && Dir == EGPD_Output
		&& (PinName.Equals(TEXT("Out"), ESearchCase::IgnoreCase) || PinName.Equals(TEXT("Output"), ESearchCase::IgnoreCase)
			|| PinName.Equals(TEXT("Result"), ESearchCase::IgnoreCase) || PinName.Equals(TEXT("Vector"), ESearchCase::IgnoreCase)
			|| PinName.Equals(TEXT("Vec3"), ESearchCase::IgnoreCase) || PinName.Equals(TEXT("Value"), ESearchCase::IgnoreCase)))
	{
		for (UEdGraphPin* Pin : Node->Pins)
			if (IsUsableDataPin(Pin, EGPD_Output)) return Pin;
	}
	if (NodeKind == TEXT("position_to_vec3"))
	{
		if (Dir == EGPD_Input && (PinName.Equals(TEXT("Position"), ESearchCase::IgnoreCase) || PinName.Equals(TEXT("In"), ESearchCase::IgnoreCase)
			|| PinName.Equals(TEXT("Input"), ESearchCase::IgnoreCase) || PinName.Equals(TEXT("A"), ESearchCase::IgnoreCase)))
		{
			for (UEdGraphPin* Pin : Node->Pins)
				if (IsUsableDataPin(Pin, EGPD_Input) && UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == FNiagaraTypeDefinition::GetPositionDef())
					return Pin;
			for (UEdGraphPin* Pin : Node->Pins)
				if (IsUsableDataPin(Pin, EGPD_Input) && UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) != FNiagaraTypeDefinition::GetParameterMapDef())
					return Pin;
		}
		if (Dir == EGPD_Output && (PinName.Equals(TEXT("Vector"), ESearchCase::IgnoreCase) || PinName.Equals(TEXT("Vec3"), ESearchCase::IgnoreCase)
			|| PinName.Equals(TEXT("Out"), ESearchCase::IgnoreCase) || PinName.Equals(TEXT("Output"), ESearchCase::IgnoreCase)
			|| PinName.Equals(TEXT("Result"), ESearchCase::IgnoreCase)))
		{
			for (UEdGraphPin* Pin : Node->Pins)
				if (IsUsableDataPin(Pin, EGPD_Output) && UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == FNiagaraTypeDefinition::GetVec3Def())
					return Pin;
			for (UEdGraphPin* Pin : Node->Pins)
				if (IsUsableDataPin(Pin, EGPD_Output)) return Pin;
		}
	}
	if (NodeKind == TEXT("function_call") && Dir == EGPD_Output
		&& (PinName.Equals(TEXT("Result"), ESearchCase::IgnoreCase) || PinName.Equals(TEXT("Out"), ESearchCase::IgnoreCase) || PinName.Equals(TEXT("Output"), ESearchCase::IgnoreCase)))
	{
		UEdGraphPin* OnlyOut = nullptr;
		int32 Count = 0;
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (!IsUsableDataPin(Pin, EGPD_Output)) continue;
			OnlyOut = Pin;
			++Count;
		}
		if (Count == 1) return OnlyOut;
	}
	return nullptr;
}

UNiagaraNodeWithDynamicPins* SpawnNiagaraConvertNode(
	UNiagaraGraph* Graph,
	bool bMake,
	const FNiagaraTypeDefinition& Type,
	FString& OutError)
{
	UClass* ConvertClass = FindObject<UClass>(nullptr, TEXT("/Script/NiagaraEditor.NiagaraNodeConvert"));
	if (!ConvertClass)
	{
		ConvertClass = LoadObject<UClass>(nullptr, TEXT("/Script/NiagaraEditor.NiagaraNodeConvert"));
	}
	if (!ConvertClass || !ConvertClass->IsChildOf(UNiagaraNodeWithDynamicPins::StaticClass()))
	{
		OutError = TEXT("Could not locate UNiagaraNodeConvert class.");
		return nullptr;
	}
	FStructProperty* TypeProp = FindFProperty<FStructProperty>(
		ConvertClass, bMake ? TEXT("AutowireMakeType") : TEXT("AutowireBreakType"));
	if (!TypeProp)
	{
		OutError = TEXT("Could not locate AutowireMakeType/AutowireBreakType property on UNiagaraNodeConvert.");
		return nullptr;
	}
	UNiagaraNodeWithDynamicPins* Node = NewObject<UNiagaraNodeWithDynamicPins>(Graph, ConvertClass, NAME_None, RF_Transactional);
	if (!Node)
	{
		OutError = TEXT("Failed to instantiate UNiagaraNodeConvert.");
		return nullptr;
	}
	TypeProp->CopyCompleteValue(TypeProp->ContainerPtrToValuePtr<void>(Node), &Type);
	Node->CreateNewGuid();
	Graph->AddNode(Node, false, false);
	Node->AllocateDefaultPins();
	Node->AutowireNewNode(nullptr);
	return Node;
}
} // namespace

bool FVFXForgeNiagaraStructureOperations::BuildScratchPadGraph(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = StructureError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara edits must run on the game thread."));
		return false;
	}
	FString AssetPath, ModuleName;
	bool bSave = false;
	if (!Input.IsValid()
		|| !Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty()
		|| !Input->TryGetStringField(TEXT("module_name"), ModuleName) || ModuleName.IsEmpty()
		|| !ReadSaveFlag(Input, bSave, OutResult))
	{
		if (!OutResult.IsValid())
		{
			OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("asset_path, module_name and save_asset are required."));
		}
		return false;
	}

	struct FParamSpec
	{
		FString Name;
		FNiagaraTypeDefinition Type;
		TSharedPtr<FJsonValue> DefaultJson;
		bool bHasDefault = false;
		bool bExposed = false;
	};
	struct FNodeSpec
	{
		FString Id;
		FString Kind; // op | break_vec3 | make_vec3 | position_to_vec3 | function_call
		FString OpName;
		FString ScriptPath;
		FString Comment;
		TMap<FString, FNiagaraTypeDefinition> PinTypes;
		TMap<FString, TSharedPtr<FJsonValue>> Defaults;
	};
	struct FLinkSpec
	{
		FString FromNode;
		FString FromPin;
		FString ToNode;
		FString ToPin;
	};

	TArray<FParamSpec> InputSpecs;
	TArray<FParamSpec> OutputSpecs;
	TArray<FNodeSpec> NodeSpecs;
	TArray<FLinkSpec> LinkSpecs;

	// 1. Parse inputs
	if (Input->HasField(TEXT("inputs")))
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!Input->TryGetArrayField(TEXT("inputs"), Arr) || !Arr || Arr->Num() > 64)
		{
			OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("inputs must be an array of at most 64 parameter specs."));
			return false;
		}
		TSet<FString> SeenInputs;
		for (const TSharedPtr<FJsonValue>& Item : *Arr)
		{
			if (!Item.IsValid() || Item->Type != EJson::Object)
			{
				OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("Each item in inputs must be an object."));
				return false;
			}
			const TSharedPtr<FJsonObject> Obj = Item->AsObject();
			FString Name, TypeStr;
			if (!Obj->TryGetStringField(TEXT("name"), Name) || Name.TrimStartAndEnd().IsEmpty()
				|| !Obj->TryGetStringField(TEXT("type"), TypeStr))
			{
				OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("Each input requires non-empty 'name' and 'type'."));
				return false;
			}
			Name = Name.TrimStartAndEnd();
			if (SeenInputs.Contains(Name))
			{
				OutResult = StructureError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("Duplicate input parameter '%s'."), *Name));
				return false;
			}
			FNiagaraTypeDefinition TypeDef;
			if (!ResolveScratchPadGraphType(TypeStr, TypeDef))
			{
				OutResult = StructureError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("Unsupported input type '%s'. Supported: float, vec2, vec3, vec4, color, position, int, bool."), *TypeStr));
				return false;
			}
			FParamSpec Spec;
			Spec.Name = Name;
			Spec.Type = TypeDef;
			const TSharedPtr<FJsonValue> DefaultVal = Obj->HasField(TEXT("default")) ? Obj->TryGetField(TEXT("default"))
				: (Obj->HasField(TEXT("default_value")) ? Obj->TryGetField(TEXT("default_value")) : nullptr);
			if (DefaultVal.IsValid() && !DefaultVal->IsNull())
			{
				FNiagaraVariable TestVar(TypeDef, FName(*Name));
				FString ParseErr;
				if (!ApplyJsonDefaultToNiagaraVariable(TypeDef, DefaultVal, TestVar, ParseErr))
				{
					OutResult = StructureError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("Invalid default for input '%s': %s"), *Name, *ParseErr));
					return false;
				}
				Spec.DefaultJson = DefaultVal;
				Spec.bHasDefault = true;
			}
			Spec.bExposed = Spec.bHasDefault || Name.StartsWith(TEXT("Module."), ESearchCase::IgnoreCase);
			if (Obj->HasField(TEXT("exposed")))
			{
				if (!Obj->TryGetBoolField(TEXT("exposed"), Spec.bExposed))
				{
					OutResult = StructureError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("exposed on input '%s' must be a boolean."), *Name));
					return false;
				}
			}
			SeenInputs.Add(Name);
			InputSpecs.Add(MoveTemp(Spec));
		}
	}

	// 2. Parse outputs
	if (Input->HasField(TEXT("outputs")))
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!Input->TryGetArrayField(TEXT("outputs"), Arr) || !Arr || Arr->Num() > 64)
		{
			OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("outputs must be an array of at most 64 parameter specs."));
			return false;
		}
		TSet<FString> SeenOutputs;
		for (const TSharedPtr<FJsonValue>& Item : *Arr)
		{
			if (!Item.IsValid() || Item->Type != EJson::Object)
			{
				OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("Each item in outputs must be an object."));
				return false;
			}
			const TSharedPtr<FJsonObject> Obj = Item->AsObject();
			FString Name, TypeStr;
			if (!Obj->TryGetStringField(TEXT("name"), Name) || Name.TrimStartAndEnd().IsEmpty()
				|| !Obj->TryGetStringField(TEXT("type"), TypeStr))
			{
				OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("Each output requires non-empty 'name' and 'type'."));
				return false;
			}
			Name = Name.TrimStartAndEnd();
			if (SeenOutputs.Contains(Name))
			{
				OutResult = StructureError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("Duplicate output parameter '%s'."), *Name));
				return false;
			}
			FNiagaraTypeDefinition TypeDef;
			if (!ResolveScratchPadGraphType(TypeStr, TypeDef))
			{
				OutResult = StructureError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("Unsupported output type '%s'. Supported: float, vec2, vec3, vec4, color, position, int, bool."), *TypeStr));
				return false;
			}
			FParamSpec Spec;
			Spec.Name = Name;
			Spec.Type = TypeDef;
			SeenOutputs.Add(Name);
			OutputSpecs.Add(MoveTemp(Spec));
		}
	}

	// 3. Parse nodes
	TSet<FString> DeclaredNodeIds;
	if (Input->HasField(TEXT("nodes")))
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!Input->TryGetArrayField(TEXT("nodes"), Arr) || !Arr || Arr->Num() > 128)
		{
			OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("nodes must be an array of at most 128 node specs."));
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Item : *Arr)
		{
			if (!Item.IsValid() || Item->Type != EJson::Object)
			{
				OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("Each item in nodes must be an object."));
				return false;
			}
			const TSharedPtr<FJsonObject> Obj = Item->AsObject();
			FString Id, RawKind;
			if (!Obj->TryGetStringField(TEXT("id"), Id) || Id.TrimStartAndEnd().IsEmpty()
				|| !Obj->TryGetStringField(TEXT("kind"), RawKind) || RawKind.TrimStartAndEnd().IsEmpty())
			{
				OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("Each node requires non-empty 'id' and 'kind'."));
				return false;
			}
			Id = Id.TrimStartAndEnd();
			if (Id.Equals(TEXT("map_get"), ESearchCase::IgnoreCase) || Id.Equals(TEXT("map_set"), ESearchCase::IgnoreCase))
			{
				OutResult = StructureError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("Node id '%s' is reserved."), *Id));
				return false;
			}
			if (DeclaredNodeIds.Contains(Id))
			{
				OutResult = StructureError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("Duplicate node id '%s'."), *Id));
				return false;
			}
			FNodeSpec Spec;
			Spec.Id = Id;
			const FString LowerKind = RawKind.TrimStartAndEnd().ToLower();
			if (LowerKind == TEXT("op"))
			{
				Spec.Kind = TEXT("op");
				if (!(Obj->TryGetStringField(TEXT("op"), Spec.OpName) || Obj->TryGetStringField(TEXT("op_name"), Spec.OpName))
					|| Spec.OpName.TrimStartAndEnd().IsEmpty())
				{
					OutResult = StructureError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("Op node '%s' requires 'op' (e.g. Numeric::Add)."), *Id));
					return false;
				}
				Spec.OpName = NormalizeScratchOpName(Spec.OpName);
			}
			else if (LowerKind == TEXT("break_vec3") || LowerKind == TEXT("make_vec3"))
			{
				Spec.Kind = LowerKind;
			}
			else if (LowerKind == TEXT("position_to_vec3"))
			{
				Spec.Kind = TEXT("position_to_vec3");
				if (!Obj->TryGetStringField(TEXT("script_path"), Spec.ScriptPath) || Spec.ScriptPath.TrimStartAndEnd().IsEmpty())
				{
					Spec.ScriptPath = TEXT("/Niagara/Functions/Localspace/PositionToVector.PositionToVector");
				}
				Spec.ScriptPath = Spec.ScriptPath.TrimStartAndEnd();
			}
			else if (LowerKind == TEXT("function_call") || LowerKind == TEXT("function") || LowerKind == TEXT("dynamic_input"))
			{
				Spec.Kind = TEXT("function_call");
				if (!Obj->TryGetStringField(TEXT("script_path"), Spec.ScriptPath) || Spec.ScriptPath.TrimStartAndEnd().IsEmpty())
				{
					OutResult = StructureError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("Function call node '%s' requires 'script_path'."), *Id));
					return false;
				}
				Spec.ScriptPath = Spec.ScriptPath.TrimStartAndEnd();
			}
			else
			{
				OutResult = StructureError(
					TEXT("INVALID_ARGUMENT"),
					FString::Printf(TEXT("Unsupported node kind '%s' on node '%s'. Supported: op, break_vec3, make_vec3, position_to_vec3, function_call."), *RawKind, *Id));
				return false;
			}

			if (Obj->HasField(TEXT("comment")))
			{
				Obj->TryGetStringField(TEXT("comment"), Spec.Comment);
			}
			const TSharedPtr<FJsonObject>* PinTypesObj = nullptr;
			if (Obj->HasField(TEXT("pin_types")))
			{
				if (!Obj->TryGetObjectField(TEXT("pin_types"), PinTypesObj) || !PinTypesObj || !PinTypesObj->IsValid())
				{
					OutResult = StructureError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("pin_types on node '%s' must be an object."), *Id));
					return false;
				}
				for (const auto& Pair : (*PinTypesObj)->Values)
				{
					const FString PinKey(*Pair.Key);
					FString PinTypeStr;
					FNiagaraTypeDefinition PinTypeDef;
					if (!Pair.Value.IsValid() || !Pair.Value->TryGetString(PinTypeStr) || !ResolveScratchPadGraphType(PinTypeStr, PinTypeDef))
					{
						OutResult = StructureError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("Invalid pin_types entry '%s' on node '%s'."), *PinKey, *Id));
						return false;
					}
					Spec.PinTypes.Add(PinKey, PinTypeDef);
				}
			}
			const TSharedPtr<FJsonObject>* DefaultsObj = nullptr;
			const TCHAR* DefaultsKey = Obj->HasField(TEXT("defaults")) ? TEXT("defaults")
				: (Obj->HasField(TEXT("pin_defaults")) ? TEXT("pin_defaults") : nullptr);
			if (DefaultsKey)
			{
				if (!Obj->TryGetObjectField(DefaultsKey, DefaultsObj) || !DefaultsObj || !DefaultsObj->IsValid())
				{
					OutResult = StructureError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s on node '%s' must be an object."), DefaultsKey, *Id));
					return false;
				}
				for (const auto& Pair : (*DefaultsObj)->Values)
				{
					const FString DefKey(*Pair.Key);
					if (!Pair.Value.IsValid() || Pair.Value->IsNull())
					{
						OutResult = StructureError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("Null default for pin '%s' on node '%s'."), *DefKey, *Id));
						return false;
					}
					Spec.Defaults.Add(DefKey, Pair.Value);
				}
			}
			DeclaredNodeIds.Add(Id);
			NodeSpecs.Add(MoveTemp(Spec));
		}
	}

	// 4. Parse links
	if (Input->HasField(TEXT("links")))
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!Input->TryGetArrayField(TEXT("links"), Arr) || !Arr || Arr->Num() > 512)
		{
			OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("links must be an array of at most 512 link specs."));
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Item : *Arr)
		{
			if (!Item.IsValid() || Item->Type != EJson::Object)
			{
				OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("Each item in links must be an object."));
				return false;
			}
			const TSharedPtr<FJsonObject> Obj = Item->AsObject();
			FLinkSpec Link;
			if (!Obj->TryGetStringField(TEXT("from_node"), Link.FromNode) || Link.FromNode.TrimStartAndEnd().IsEmpty()
				|| !Obj->TryGetStringField(TEXT("from_pin"), Link.FromPin) || Link.FromPin.TrimStartAndEnd().IsEmpty()
				|| !Obj->TryGetStringField(TEXT("to_node"), Link.ToNode) || Link.ToNode.TrimStartAndEnd().IsEmpty()
				|| !Obj->TryGetStringField(TEXT("to_pin"), Link.ToPin) || Link.ToPin.TrimStartAndEnd().IsEmpty())
			{
				OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("Each link requires non-empty from_node, from_pin, to_node and to_pin."));
				return false;
			}
			Link.FromNode = Link.FromNode.TrimStartAndEnd();
			Link.FromPin = Link.FromPin.TrimStartAndEnd();
			Link.ToNode = Link.ToNode.TrimStartAndEnd();
			Link.ToPin = Link.ToPin.TrimStartAndEnd();
			if (!Link.FromNode.Equals(TEXT("map_get"), ESearchCase::IgnoreCase) && !DeclaredNodeIds.Contains(Link.FromNode))
			{
				OutResult = StructureError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("Link from_node '%s' is not 'map_get' or a declared node id."), *Link.FromNode));
				return false;
			}
			if (!Link.ToNode.Equals(TEXT("map_set"), ESearchCase::IgnoreCase) && !DeclaredNodeIds.Contains(Link.ToNode))
			{
				OutResult = StructureError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("Link to_node '%s' is not 'map_set' or a declared node id."), *Link.ToNode));
				return false;
			}
			LinkSpecs.Add(MoveTemp(Link));
		}
	}

	// Pre-load any referenced native Niagara scripts before entering transaction.
	TMap<FString, UNiagaraScript*> LoadedScripts;
	for (const FNodeSpec& Spec : NodeSpecs)
	{
		if (Spec.ScriptPath.IsEmpty() || LoadedScripts.Contains(Spec.ScriptPath)) continue;
		UNiagaraScript* FuncScript = LoadObject<UNiagaraScript>(nullptr, *Spec.ScriptPath);
		if (!FuncScript)
		{
			OutResult = StructureError(TEXT("SCRIPT_NOT_FOUND"), FString::Printf(TEXT("Could not load UNiagaraScript at '%s' for node '%s'."), *Spec.ScriptPath, *Spec.Id));
			return false;
		}
		const ENiagaraScriptUsage Usage = FuncScript->GetUsage();
		if (Usage != ENiagaraScriptUsage::Function && Usage != ENiagaraScriptUsage::DynamicInput)
		{
			OutResult = StructureError(TEXT("INVALID_SCRIPT_USAGE"), FString::Printf(TEXT("Script '%s' must be a Niagara Function or DynamicInput script."), *Spec.ScriptPath));
			return false;
		}
		LoadedScripts.Add(Spec.ScriptPath, FuncScript);
	}

	UNiagaraSystem* System = LoadEditableSystem(AssetPath, OutResult);
	if (!System) return false;
	if (FModuleManager::LoadModuleChecked<FNiagaraEditorModule>(TEXT("NiagaraEditor")).GetExistingViewModelForSystem(System).IsValid())
	{
		OutResult = StructureError(TEXT("SYSTEM_EDITOR_MUST_BE_CLOSED"), TEXT("Close this System asset editor before authoring its original Scratch Pad graph."));
		return false;
	}
	UNiagaraScript* Script = nullptr;
	for (UNiagaraScript* Candidate : System->ScratchPadScripts)
	{
		if (Candidate && Candidate->GetName() == ModuleName) { Script = Candidate; break; }
	}
	UNiagaraScriptSource* Source = Script ? Cast<UNiagaraScriptSource>(Script->GetLatestSource()) : nullptr;
	UNiagaraGraph* Graph = Source ? Source->NodeGraph : nullptr;
	if (!Script || !Graph)
	{
		OutResult = StructureError(TEXT("SCRATCH_PAD_NOT_FOUND"), FString::Printf(TEXT("System-local Scratch Pad '%s' was not found."), *ModuleName));
		return false;
	}

	TArray<UNiagaraNodeParameterMapGet*> Gets;
	TArray<UNiagaraNodeParameterMapSet*> Sets;
	TArray<UNiagaraNodeInput*> Inputs;
	TArray<UNiagaraNodeOutput*> Outputs;
	Graph->GetNodesOfClass(Gets);
	Graph->GetNodesOfClass(Sets);
	Graph->GetNodesOfClass(Inputs);
	Graph->GetNodesOfClass(Outputs);
	bool bBlank = Graph->Nodes.Num() == 4 && Gets.Num() == 1 && Sets.Num() == 1 && Inputs.Num() == 1 && Outputs.Num() == 1;
	if (bBlank)
	{
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (!Node->IsA<UNiagaraNodeParameterMapGet>() && !Node->IsA<UNiagaraNodeParameterMapSet>()) continue;
			for (UEdGraphPin* Pin : Node->Pins)
			{
				if (Pin && Pin->PinName.ToString().Contains(TEXT("."))) bBlank = false;
			}
		}
	}
	if (!bBlank)
	{
		OutResult = StructureError(TEXT("GRAPH_PRECONDITION_FAILED"), TEXT("Expected the four-node blank Scratch Pad scaffold. build_niagara_scratch_pad_graph never overwrites an authored graph."));
		return false;
	}

	bool bSuccess = true;
	FString FailureCode = TEXT("GRAPH_BUILD_FAILED");
	FString FailureReason;
	TArray<UEdGraphNode*> CreatedNodes;
	TMap<FString, UEdGraphNode*> NodeById;
	TMap<FString, FString> KindById;
	{
		FScopedTransaction Transaction(LOCTEXT("BuildScratchPadGraph", "Build Niagara Scratch Pad Graph"));
		System->Modify();
		Script->Modify();
		Graph->Modify();
		for (UEdGraphNode* Node : Graph->Nodes) Node->Modify();

		const UEdGraphSchema* Schema = Graph->GetSchema();
		const UEdGraphSchema_Niagara* NiagaraSchema = Cast<UEdGraphSchema_Niagara>(Schema);
		if (!Schema || !NiagaraSchema)
		{
			bSuccess = false;
			FailureReason = TEXT("Niagara graph schema unavailable.");
		}

		// Add MapGet input variables
		for (const FParamSpec& Param : InputSpecs)
		{
			if (!bSuccess) break;
			FNiagaraVariable Variable(Param.Type, FName(*Param.Name));
			if (Param.bHasDefault)
			{
				FString Err;
				if (!ApplyJsonDefaultToNiagaraVariable(Param.Type, Param.DefaultJson, Variable, Err))
				{
					bSuccess = false; FailureCode = TEXT("INVALID_ARGUMENT"); FailureReason = Err; break;
				}
			}
			else if (Param.bExposed)
			{
				FNiagaraEditorUtilities::ResetVariableToDefaultValue(Variable);
			}
			if (Param.bExposed)
			{
				UNiagaraScriptVariable* ScriptVar = NewObject<UNiagaraScriptVariable>();
				ScriptVar->Init(Variable, FNiagaraVariableMetaData());
				ScriptVar->DefaultMode = ENiagaraDefaultMode::Value;
				ScriptVar->SetDefaultValueData(Variable.GetData());
				FNiagaraStackGraphUtilities::AddNewVariableToParameterMapNode(Gets[0], false, ScriptVar);
			}
			else
			{
				FNiagaraStackGraphUtilities::AddNewVariableToParameterMapNode(Gets[0], false, Variable);
			}
		}

		// Add MapSet output variables
		for (const FParamSpec& Param : OutputSpecs)
		{
			if (!bSuccess) break;
			FNiagaraVariable Variable(Param.Type, FName(*Param.Name));
			FNiagaraStackGraphUtilities::AddNewVariableToParameterMapNode(Sets[0], true, Variable);
		}

		// Spawn declared native nodes
		for (const FNodeSpec& Spec : NodeSpecs)
		{
			if (!bSuccess) break;
			UEdGraphNode* NewNode = nullptr;
			if (Spec.Kind == TEXT("op"))
			{
				UNiagaraNodeOp* OpNode = UE::Niagara::Wizard::Utilities::CreateOpNode(FName(*Spec.OpName), Graph);
				if (!OpNode)
				{
					bSuccess = false;
					FailureCode = TEXT("INVALID_OP");
					FailureReason = FString::Printf(TEXT("Unknown Niagara op '%s' on node '%s'."), *Spec.OpName, *Spec.Id);
					break;
				}
				// Apply explicit pin_types up front
				for (const auto& Pair : Spec.PinTypes)
				{
					UEdGraphPin* Pin = ResolveScratchGraphPin(OpNode, Pair.Key, EGPD_Input, Spec.Kind);
					if (!Pin) Pin = ResolveScratchGraphPin(OpNode, Pair.Key, EGPD_Output, Spec.Kind);
					if (!Pin)
					{
						bSuccess = false;
						FailureCode = TEXT("PIN_NOT_FOUND");
						FailureReason = FString::Printf(TEXT("pin_types pin '%s' was not found on op node '%s' (%s)."), *Pair.Key, *Spec.Id, *Spec.OpName);
						break;
					}
					OpNode->ConvertNumericPinToType(Pin, Pair.Value);
				}
				NewNode = OpNode;
			}
			else if (Spec.Kind == TEXT("break_vec3") || Spec.Kind == TEXT("make_vec3"))
			{
				FString Err;
				NewNode = SpawnNiagaraConvertNode(Graph, Spec.Kind == TEXT("make_vec3"), FNiagaraTypeDefinition::GetVec3Def(), Err);
				if (!NewNode)
				{
					bSuccess = false;
					FailureCode = TEXT("CONVERT_NODE_FAILED");
					FailureReason = FString::Printf(TEXT("Failed to create %s node '%s': %s"), *Spec.Kind, *Spec.Id, *Err);
					break;
				}
			}
			else if (Spec.Kind == TEXT("position_to_vec3") || Spec.Kind == TEXT("function_call"))
			{
				UNiagaraScript* FuncScript = LoadedScripts.FindRef(Spec.ScriptPath);
				if (!FuncScript)
				{
					bSuccess = false;
					FailureCode = TEXT("SCRIPT_NOT_FOUND");
					FailureReason = FString::Printf(TEXT("Script '%s' was not loaded for node '%s'."), *Spec.ScriptPath, *Spec.Id);
					break;
				}
				UNiagaraNodeFunctionCall* CallNode = NewObject<UNiagaraNodeFunctionCall>(Graph, NAME_None, RF_Transactional);
				CallNode->FunctionScript = FuncScript;
				CallNode->SelectedScriptVersion = FuncScript->GetExposedVersion().VersionGuid;
				CallNode->CreateNewGuid();
				Graph->AddNode(CallNode, false, false);
				CallNode->AllocateDefaultPins();
				// Auto-wire ParameterMap input on DynamicInput calls if not explicitly wired by links.
				for (UEdGraphPin* Pin : CallNode->Pins)
				{
					if (IsUsableDataPin(Pin, EGPD_Input)
						&& UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == FNiagaraTypeDefinition::GetParameterMapDef())
					{
						const bool bExplicitlyLinked = LinkSpecs.ContainsByPredicate([&](const FLinkSpec& L)
						{
							return L.ToNode == Spec.Id && L.ToPin.Equals(Pin->PinName.ToString(), ESearchCase::IgnoreCase);
						});
						if (!bExplicitlyLinked && !Inputs[0]->Pins.IsEmpty())
						{
							Schema->TryCreateConnection(Inputs[0]->Pins[0], Pin);
						}
					}
				}
				NewNode = CallNode;
			}
			if (!bSuccess || !NewNode) break;
			if (!Spec.Comment.IsEmpty())
			{
				NewNode->NodeComment = Spec.Comment;
				NewNode->bCommentBubbleVisible = true;
			}
			else
			{
				NewNode->NodeComment.Empty();
				NewNode->bCommentBubbleVisible = false;
			}
			CreatedNodes.Add(NewNode);
			NodeById.Add(Spec.Id, NewNode);
			KindById.Add(Spec.Id, Spec.Kind);
		}

		// LWC-safe iterative numeric pin type propagation for UNiagaraNodeOp nodes before wiring/defaults.
		if (bSuccess && !NodeSpecs.IsEmpty())
		{
			auto ResolveEndpointNode = [&](const FString& NodeId) -> UEdGraphNode*
			{
				if (NodeId.Equals(TEXT("map_get"), ESearchCase::IgnoreCase)) return Gets[0];
				if (NodeId.Equals(TEXT("map_set"), ESearchCase::IgnoreCase)) return Sets[0];
				return NodeById.FindRef(NodeId);
			};
			auto ResolveEndpointKind = [&](const FString& NodeId) -> FString
			{
				if (const FString* Found = KindById.Find(NodeId)) return *Found;
				return FString();
			};
			const FNiagaraTypeDefinition GenericNum = FNiagaraTypeDefinition::GetGenericNumericDef();
			for (int32 Pass = 0; Pass < NodeSpecs.Num() + 2; ++Pass)
			{
				bool bAnyChanged = false;
				// Propagate concrete output pin types across links into target GenericNumeric op input pins.
				for (const FLinkSpec& Link : LinkSpecs)
				{
					UEdGraphNode* FromNode = ResolveEndpointNode(Link.FromNode);
					UEdGraphNode* ToNode = ResolveEndpointNode(Link.ToNode);
					UNiagaraNodeOp* ToOp = Cast<UNiagaraNodeOp>(ToNode);
					if (!FromNode || !ToOp) continue;
					UEdGraphPin* FromPin = ResolveScratchGraphPin(FromNode, Link.FromPin, EGPD_Output, ResolveEndpointKind(Link.FromNode));
					UEdGraphPin* ToPin = ResolveScratchGraphPin(ToOp, Link.ToPin, EGPD_Input, TEXT("op"));
					if (!FromPin || !ToPin) continue;
					const FNiagaraTypeDefinition FromType = UEdGraphSchema_Niagara::PinToTypeDefinition(FromPin);
					const FNiagaraTypeDefinition ToType = UEdGraphSchema_Niagara::PinToTypeDefinition(ToPin);
					if (ToType == GenericNum && FromType.IsValid() && FromType != GenericNum)
					{
						ToOp->ConvertNumericPinToType(ToPin, FromType);
						bAnyChanged = true;
					}
				}
				// Resolve each Op's GenericNumeric output pin once its inputs have concrete types (or defaults).
				for (const FNodeSpec& Spec : NodeSpecs)
				{
					if (Spec.Kind != TEXT("op")) continue;
					UNiagaraNodeOp* OpNode = Cast<UNiagaraNodeOp>(NodeById.FindRef(Spec.Id));
					if (!OpNode) continue;
					bool bAllLinkedInputsConcrete = true;
					TArray<FNiagaraTypeDefinition> ConcreteInputTypes;
					for (UEdGraphPin* Pin : OpNode->Pins)
					{
						if (!IsUsableDataPin(Pin, EGPD_Input)) continue;
						const FNiagaraTypeDefinition PinType = UEdGraphSchema_Niagara::PinToTypeDefinition(Pin);
						if (PinType == GenericNum)
						{
							const bool bHasIncomingLink = LinkSpecs.ContainsByPredicate([&](const FLinkSpec& L)
							{
								return L.ToNode == Spec.Id && ResolveScratchGraphPin(OpNode, L.ToPin, EGPD_Input, TEXT("op")) == Pin;
							});
							if (bHasIncomingLink)
							{
								bAllLinkedInputsConcrete = false;
							}
							else if (const TSharedPtr<FJsonValue>* DefVal = Spec.Defaults.Find(Pin->PinName.ToString()))
							{
								const FNiagaraTypeDefinition InferredDef = InferTypeFromDefaultJson(*DefVal);
								OpNode->ConvertNumericPinToType(Pin, InferredDef);
								ConcreteInputTypes.Add(InferredDef);
								bAnyChanged = true;
							}
						}
						else if (PinType.IsValid())
						{
							ConcreteInputTypes.Add(PinType);
						}
					}
					if (bAllLinkedInputsConcrete)
					{
						for (UEdGraphPin* Pin : OpNode->Pins)
						{
							if (!IsUsableDataPin(Pin, EGPD_Output)) continue;
							if (UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == GenericNum)
							{
								const FNiagaraTypeDefinition OutType = InferLwcOpOutputType(OpNode->OpName, ConcreteInputTypes);
								OpNode->ConvertNumericPinToType(Pin, OutType);
								bAnyChanged = true;
							}
						}
					}
				}
				if (!bAnyChanged) break;
			}
			// Finalize any remaining unconnected GenericNumeric pins on Op nodes to Float (or default shape).
			for (const FNodeSpec& Spec : NodeSpecs)
			{
				if (Spec.Kind != TEXT("op")) continue;
				UNiagaraNodeOp* OpNode = Cast<UNiagaraNodeOp>(NodeById.FindRef(Spec.Id));
				if (!OpNode) continue;
				TArray<FNiagaraTypeDefinition> InputTypes;
				for (UEdGraphPin* Pin : OpNode->Pins)
				{
					if (!IsUsableDataPin(Pin, EGPD_Input)) continue;
					FNiagaraTypeDefinition PinType = UEdGraphSchema_Niagara::PinToTypeDefinition(Pin);
					if (PinType == GenericNum)
					{
						const TSharedPtr<FJsonValue>* DefVal = Spec.Defaults.Find(Pin->PinName.ToString());
						PinType = DefVal ? InferTypeFromDefaultJson(*DefVal) : FNiagaraTypeDefinition::GetFloatDef();
						OpNode->ConvertNumericPinToType(Pin, PinType);
					}
					InputTypes.Add(PinType);
				}
				for (UEdGraphPin* Pin : OpNode->Pins)
				{
					if (!IsUsableDataPin(Pin, EGPD_Output)) continue;
					if (UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == GenericNum)
					{
						OpNode->ConvertNumericPinToType(Pin, InferLwcOpOutputType(OpNode->OpName, InputTypes));
					}
				}
			}
		}

		// Apply literal defaults to node input pins
		for (const FNodeSpec& Spec : NodeSpecs)
		{
			if (!bSuccess) break;
			UEdGraphNode* Node = NodeById.FindRef(Spec.Id);
			for (const auto& Pair : Spec.Defaults)
			{
				UEdGraphPin* Pin = ResolveScratchGraphPin(Node, Pair.Key, EGPD_Input, Spec.Kind);
				if (!Pin)
				{
					bSuccess = false;
					FailureCode = TEXT("PIN_NOT_FOUND");
					FailureReason = FString::Printf(TEXT("Default pin '%s' was not found on node '%s'."), *Pair.Key, *Spec.Id);
					break;
				}
				const FNiagaraTypeDefinition PinType = UEdGraphSchema_Niagara::PinToTypeDefinition(Pin);
				FNiagaraVariable TempVar(PinType, Pin->PinName);
				FString ParseErr;
				FString PinDefaultStr;
				if (ApplyJsonDefaultToNiagaraVariable(PinType, Pair.Value, TempVar, ParseErr)
					&& NiagaraSchema->TryGetPinDefaultValueFromNiagaraVariable(TempVar, PinDefaultStr))
				{
					Schema->TrySetDefaultValue(*Pin, PinDefaultStr);
				}
				else if (Pair.Value->Type == EJson::String && Pair.Value->TryGetString(PinDefaultStr))
				{
					Schema->TrySetDefaultValue(*Pin, PinDefaultStr);
				}
				else
				{
					bSuccess = false;
					FailureCode = TEXT("INVALID_ARGUMENT");
					FailureReason = FString::Printf(TEXT("Could not set default for pin '%s' on node '%s': %s"), *Pair.Key, *Spec.Id, *ParseErr);
					break;
				}
			}
		}

		// Wire links
		for (const FLinkSpec& Link : LinkSpecs)
		{
			if (!bSuccess) break;
			UEdGraphNode* FromNode = Link.FromNode.Equals(TEXT("map_get"), ESearchCase::IgnoreCase) ? static_cast<UEdGraphNode*>(Gets[0]) : NodeById.FindRef(Link.FromNode);
			UEdGraphNode* ToNode = Link.ToNode.Equals(TEXT("map_set"), ESearchCase::IgnoreCase) ? static_cast<UEdGraphNode*>(Sets[0]) : NodeById.FindRef(Link.ToNode);
			const FString FromKind = KindById.FindRef(Link.FromNode);
			const FString ToKind = KindById.FindRef(Link.ToNode);
			UEdGraphPin* FromPin = ResolveScratchGraphPin(FromNode, Link.FromPin, EGPD_Output, FromKind);
			UEdGraphPin* ToPin = ResolveScratchGraphPin(ToNode, Link.ToPin, EGPD_Input, ToKind);
			if (!FromPin)
			{
				bSuccess = false;
				FailureCode = TEXT("PIN_NOT_FOUND");
				FailureReason = FString::Printf(TEXT("Output pin '%s' not found on '%s'."), *Link.FromPin, *Link.FromNode);
				break;
			}
			if (!ToPin)
			{
				bSuccess = false;
				FailureCode = TEXT("PIN_NOT_FOUND");
				FailureReason = FString::Printf(TEXT("Input pin '%s' not found on '%s'."), *Link.ToPin, *Link.ToNode);
				break;
			}
			if (!Schema->TryCreateConnection(FromPin, ToPin))
			{
				bSuccess = false;
				FailureCode = TEXT("GRAPH_CONNECT_FAILED");
				FailureReason = FString::Printf(
					TEXT("Failed to connect %s.%s (%s) -> %s.%s (%s)."),
					*Link.FromNode, *Link.FromPin, *UEdGraphSchema_Niagara::PinToTypeDefinition(FromPin).GetName(),
					*Link.ToNode, *Link.ToPin, *UEdGraphSchema_Niagara::PinToTypeDefinition(ToPin).GetName());
				break;
			}
		}

		// Left-to-right dependency rank/column layout (reusing BuildScratchPadExample's rank algorithm)
		if (bSuccess)
		{
			Inputs[0]->NodePosX = -700; Inputs[0]->NodePosY = -220;
			Gets[0]->NodePosX = -1050; Gets[0]->NodePosY = 80;
			TMap<UEdGraphNode*, int32> Depth;
			for (UEdGraphNode* Node : CreatedNodes) Depth.Add(Node, 0);
			for (int32 Pass = 0; Pass < CreatedNodes.Num(); ++Pass)
			{
				bool bChanged = false;
				for (UEdGraphNode* Node : CreatedNodes)
				{
					int32 Rank = 0;
					for (UEdGraphPin* Pin : Node->Pins)
					{
						if (!Pin || Pin->Direction != EGPD_Input) continue;
						for (UEdGraphPin* Linked : Pin->LinkedTo)
						{
							if (Linked && Depth.Contains(Linked->GetOwningNode()))
							{
								Rank = FMath::Max(Rank, Depth[Linked->GetOwningNode()] + 1);
							}
						}
					}
					if (Depth[Node] != Rank) { Depth[Node] = Rank; bChanged = true; }
				}
				if (!bChanged) break;
			}
			for (const auto& Entry : Depth)
			{
				if (Entry.Value >= CreatedNodes.Num() && !CreatedNodes.IsEmpty())
				{
					bSuccess = false;
					FailureCode = TEXT("GRAPH_CYCLE_DETECTED");
					FailureReason = TEXT("Cyclic dependency detected among Scratch Pad nodes.");
					break;
				}
			}
			if (bSuccess)
			{
				int32 MaxDepth = 0;
				TMap<int32, int32> Rows;
				for (UEdGraphNode* Node : CreatedNodes)
				{
					const int32 D = Depth[Node];
					const int32 Row = Rows.FindOrAdd(D)++;
					Node->NodePosX = -280 + D * 320;
					Node->NodePosY = 100 + Row * 200;
					MaxDepth = FMath::Max(MaxDepth, D);
				}
				Sets[0]->NodePosX = CreatedNodes.IsEmpty() ? 80 : 100 + MaxDepth * 320;
				Sets[0]->NodePosY = -220;
				Outputs[0]->NodePosX = Sets[0]->NodePosX + 460;
				Outputs[0]->NodePosY = -220;
			}
		}

		if (bSuccess)
		{
			Graph->NotifyGraphChanged();
			Script->MarkScriptAndSourceDesynchronized(TEXT("BuildScratchPadGraph"), FGuid());
			for (TObjectIterator<UNiagaraNodeFunctionCall> It; It; ++It)
			{
				if (It->FunctionScript != Script || !It->IsIn(System)) continue;
				It->Modify();
				It->RefreshFromExternalChanges();
				It->MarkNodeRequiresSynchronization(TEXT("BuildScratchPadGraph"), true);
			}
		}
	}

	if (!bSuccess)
	{
		const bool bRolledBack = UndoLastEdit(*System);
		OutResult = StructureError(FailureCode, FailureReason.IsEmpty() ? TEXT("Failed to build Scratch Pad graph.") : FailureReason);
		OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
		return false;
	}
	if (!CompileAndMaybeSave(*System, bSave, FString::Printf(TEXT("Scratch Pad graph %s"), *ModuleName), OutResult))
	{
		return false;
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), System->GetPathName());
	OutResult->SetStringField(TEXT("script_path"), Script->GetPathName());
	OutResult->SetStringField(TEXT("module_name"), ModuleName);
	OutResult->SetNumberField(TEXT("input_count"), InputSpecs.Num());
	OutResult->SetNumberField(TEXT("node_count"), CreatedNodes.Num());
	OutResult->SetNumberField(TEXT("link_count"), LinkSpecs.Num());
	OutResult->SetNumberField(TEXT("output_count"), OutputSpecs.Num());
	OutResult->SetStringField(TEXT("compile_status"), TEXT("compiled"));
	OutResult->SetBoolField(TEXT("saved"), bSave);
	OutResult->SetBoolField(TEXT("package_dirty"), System->GetOutermost()->IsDirty());
	return true;
}

bool FVFXForgeNiagaraStructureOperations::RemoveModule(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = StructureError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara edits must run on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}

	FString AssetPath;
	FString EmitterName;
	FString StageLabel;
	FString ExpectedScriptPath;
	int32 ModuleIndex = INDEX_NONE;
	bool bSaveAsset = false;
	if (!Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty()
		|| !Input->TryGetStringField(TEXT("emitter_name"), EmitterName) || EmitterName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("stage"), StageLabel) || StageLabel.IsEmpty()
		|| !Input->TryGetStringField(TEXT("expected_module_script_path"), ExpectedScriptPath) || ExpectedScriptPath.IsEmpty()
		|| !ReadRequiredModuleIndex(Input, TEXT("module_index"), ModuleIndex, OutResult)
		|| !ReadSaveFlag(Input, bSaveAsset, OutResult))
	{
		if (!OutResult.IsValid())
		{
			OutResult = StructureError(
				TEXT("INVALID_ARGUMENT"),
				TEXT("asset_path, emitter_name, stage and expected_module_script_path are required."));
		}
		return false;
	}

	UNiagaraSystem* System = LoadEditableSystem(AssetPath, OutResult);
	if (!System)
	{
		return false;
	}
	FResolvedStage Target;
	UNiagaraNodeFunctionCall* Module = nullptr;
	if (!ResolveIndexedModule(
		*System, EmitterName, StageLabel, ModuleIndex, ExpectedScriptPath, Target, Module, OutResult))
	{
		return false;
	}
	const FString ModuleName = Module->GetFunctionName();
	const int32 PreviousCount = ReadOrderedModuleNodes(*Target.Output).Num();
	FModuleGraphGroup Group;
	if (!ResolveModuleGraphGroup(*Module, Group, OutResult))
	{
		return false;
	}
	if (!PreflightRemoveModule(*System, Target, *Module, OutResult))
	{
		return false;
	}
	{
		FScopedTransaction Transaction(LOCTEXT("RemoveNiagaraModule", "Remove Niagara Module"));
		System->Modify();
		Target.OwningScript->Modify();
		Target.Graph->Modify();
		Target.Output->Modify();
		Module->Modify();
		for (UNiagaraNode* Node : Group.MainChainNodes) if (Node) Node->Modify();
		ReconnectWithoutGroup(Group);
		DestroyRemovedModuleGroup(*Target.Graph, Group);
	}
	if (!CompileAndMaybeSave(*System, bSaveAsset, FString::Printf(TEXT("module %s"), *ExpectedScriptPath), OutResult))
	{
		return false;
	}
	const TArray<UNiagaraNodeFunctionCall*> Remaining = ReadOrderedModuleNodes(*Target.Output);
	if (Remaining.Num() != PreviousCount - 1 || Remaining.Contains(Module))
	{
		const bool bRolledBack = UndoLastEdit(*System);
		OutResult = StructureError(TEXT("VALUE_NOT_PERSISTED"), TEXT("The module removal did not persist; the edit was rolled back."));
		OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
		return false;
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("operation"), TEXT("remove"));
	OutResult->SetStringField(TEXT("asset_path"), AssetPath);
	OutResult->SetStringField(TEXT("emitter_name"), Target.EmitterDisplayName);
	OutResult->SetStringField(TEXT("stage"), Target.StageLabel);
	OutResult->SetNumberField(TEXT("module_index"), ModuleIndex);
	OutResult->SetStringField(TEXT("module_name"), ModuleName);
	OutResult->SetStringField(TEXT("module_script_path"), ExpectedScriptPath);
	OutResult->SetNumberField(TEXT("previous_module_count"), PreviousCount);
	OutResult->SetNumberField(TEXT("module_count"), Remaining.Num());
	OutResult->SetStringField(TEXT("compile_status"), TEXT("compiled"));
	OutResult->SetBoolField(TEXT("saved"), bSaveAsset);
	OutResult->SetBoolField(TEXT("package_dirty"), System->GetOutermost()->IsDirty());
	return true;
}

bool FVFXForgeNiagaraStructureOperations::ReplaceModule(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = StructureError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara edits must run on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}

	FString AssetPath;
	FString EmitterName;
	FString StageLabel;
	FString ExpectedScriptPath;
	FString NewScriptPath;
	int32 ModuleIndex = INDEX_NONE;
	bool bSaveAsset = false;
	if (!Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty()
		|| !Input->TryGetStringField(TEXT("emitter_name"), EmitterName) || EmitterName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("stage"), StageLabel) || StageLabel.IsEmpty()
		|| !Input->TryGetStringField(TEXT("expected_module_script_path"), ExpectedScriptPath) || ExpectedScriptPath.IsEmpty()
		|| !Input->TryGetStringField(TEXT("new_module_script_path"), NewScriptPath) || NewScriptPath.IsEmpty()
		|| !ReadRequiredModuleIndex(Input, TEXT("module_index"), ModuleIndex, OutResult)
		|| !ReadSaveFlag(Input, bSaveAsset, OutResult))
	{
		if (!OutResult.IsValid())
		{
			OutResult = StructureError(
				TEXT("INVALID_ARGUMENT"),
				TEXT("asset_path, emitter_name, stage, expected_module_script_path and new_module_script_path are required."));
		}
		return false;
	}

	FString SuggestedName;
	Input->TryGetStringField(TEXT("suggested_name"), SuggestedName);

	bool bAllowDeprecated = false;
	if (!ReadOptionalAllowDeprecatedFlag(Input, bAllowDeprecated, OutResult))
	{
		return false;
	}

	UNiagaraSystem* System = LoadEditableSystem(AssetPath, OutResult);
	if (!System)
	{
		return false;
	}
	UNiagaraScript* NewModuleScript = LoadObject<UNiagaraScript>(nullptr, *NewScriptPath);
	if (!NewModuleScript || NewModuleScript->GetUsage() != ENiagaraScriptUsage::Module)
	{
		OutResult = StructureError(
			TEXT("MODULE_SCRIPT_NOT_FOUND"),
			FString::Printf(TEXT("%s is not a Niagara module script."), *NewScriptPath));
		return false;
	}
	if (!CheckModuleScriptNotDeprecated(*NewModuleScript, bAllowDeprecated, OutResult))
	{
		return false;
	}

	FResolvedStage Target;
	UNiagaraNodeFunctionCall* OldModule = nullptr;
	if (!ResolveIndexedModule(
		*System,
		EmitterName,
		StageLabel,
		ModuleIndex,
		ExpectedScriptPath,
		Target,
		OldModule,
		OutResult))
	{
		return false;
	}

	// Validate the current graph group before starting the transaction. The utility inserts the new node
	// first, so a rejected add leaves the old module and all of its overrides untouched.
	FModuleGraphGroup ExistingGroup;
	if (!ResolveModuleGraphGroup(*OldModule, ExistingGroup, OutResult))
	{
		return false;
	}

	if (!PreflightReplaceModule(
		*System,
		*NewModuleScript,
		Target,
		ModuleIndex,
		*OldModule,
		OutResult))
	{
		return false;
	}

	const FString OldModuleName = OldModule->GetFunctionName();
	const int32 PreviousCount = ReadOrderedModuleNodes(*Target.Output).Num();
	UNiagaraNodeFunctionCall* AddedModule = nullptr;
	bool bGraphReplaced = false;
	FString MutationError;
	{
		FScopedTransaction Transaction(LOCTEXT("ReplaceNiagaraModule", "Replace Niagara Module"));
		System->Modify();
		Target.OwningScript->Modify();
		Target.Graph->Modify();
		Target.Output->Modify();
		OldModule->Modify();

		AddedModule = FNiagaraStackGraphUtilities::AddScriptModuleToStack(
			NewModuleScript,
			*Target.Output,
			ModuleIndex,
			SuggestedName);
		if (!AddedModule)
		{
			Transaction.Cancel();
			MutationError = FString::Printf(
				TEXT("Niagara rejected replacement module %s for %s.%s."),
				*NewScriptPath,
				*EmitterName,
				*StageLabel);
		}
		else
		{
			// Inserting before the old module changes its upstream link, so resolve its graph group again
			// rather than using stale pin pointers from the preflight check.
			FModuleGraphGroup OldGroupAfterInsert;
			TSharedPtr<FJsonObject> GroupError;
			if (!ResolveModuleGraphGroup(*OldModule, OldGroupAfterInsert, GroupError))
			{
				MutationError = GroupError.IsValid()
					? GroupError->GetStringField(TEXT("error_message"))
					: TEXT("The old module group could not be resolved after inserting its replacement.");
			}
			else
			{
				ReconnectWithoutGroup(OldGroupAfterInsert);
				DestroyRemovedModuleGroup(*Target.Graph, OldGroupAfterInsert);
				bGraphReplaced = true;
			}
		}
	}

	if (!bGraphReplaced)
	{
		const bool bRolledBack = AddedModule ? UndoLastEdit(*System) : true;
		OutResult = StructureError(
			TEXT("MODULE_REPLACE_FAILED"),
			MutationError.IsEmpty() ? TEXT("Niagara could not replace the selected module.") : MutationError);
		OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
		return false;
	}

	if (!CompileAndMaybeSave(
		*System,
		bSaveAsset,
		FString::Printf(TEXT("replacement module %s"), *NewScriptPath),
		OutResult))
	{
		return false;
	}

	const TArray<UNiagaraNodeFunctionCall*> After = ReadOrderedModuleNodes(*Target.Output);
	if (After.Num() != PreviousCount
		|| !After.IsValidIndex(ModuleIndex)
		|| After[ModuleIndex] != AddedModule
		|| After.Contains(OldModule)
		|| !NamesEqual(GetModuleScriptPath(*After[ModuleIndex]), NewScriptPath))
	{
		const bool bRolledBack = UndoLastEdit(*System);
		OutResult = StructureError(
			TEXT("VALUE_NOT_PERSISTED"),
			TEXT("The module replacement did not persist at the guarded index; the old graph was restored."));
		OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
		return false;
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("operation"), TEXT("replace"));
	OutResult->SetStringField(TEXT("asset_path"), AssetPath);
	OutResult->SetStringField(TEXT("emitter_name"), Target.EmitterDisplayName);
	OutResult->SetStringField(TEXT("stage"), Target.StageLabel);
	OutResult->SetNumberField(TEXT("module_index"), ModuleIndex);
	OutResult->SetStringField(TEXT("previous_module_name"), OldModuleName);
	OutResult->SetStringField(TEXT("previous_module_script_path"), ExpectedScriptPath);
	OutResult->SetStringField(TEXT("module_name"), AddedModule->GetFunctionName());
	OutResult->SetStringField(TEXT("module_script_path"), NewScriptPath);
	OutResult->SetNumberField(TEXT("module_count"), After.Num());
	OutResult->SetStringField(TEXT("compile_status"), TEXT("compiled"));
	OutResult->SetBoolField(TEXT("saved"), bSaveAsset);
	OutResult->SetBoolField(TEXT("package_dirty"), System->GetOutermost()->IsDirty());
	return true;
}

bool FVFXForgeNiagaraStructureOperations::MoveModule(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = StructureError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara edits must run on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}

	FString AssetPath;
	FString EmitterName;
	FString StageLabel;
	FString ExpectedScriptPath;
	int32 ModuleIndex = INDEX_NONE;
	int32 TargetIndex = INDEX_NONE;
	bool bSaveAsset = false;
	if (!Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty()
		|| !Input->TryGetStringField(TEXT("emitter_name"), EmitterName) || EmitterName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("stage"), StageLabel) || StageLabel.IsEmpty()
		|| !Input->TryGetStringField(TEXT("expected_module_script_path"), ExpectedScriptPath) || ExpectedScriptPath.IsEmpty()
		|| !ReadRequiredModuleIndex(Input, TEXT("module_index"), ModuleIndex, OutResult)
		|| !ReadRequiredModuleIndex(Input, TEXT("target_index"), TargetIndex, OutResult)
		|| !ReadSaveFlag(Input, bSaveAsset, OutResult))
	{
		if (!OutResult.IsValid())
		{
			OutResult = StructureError(
				TEXT("INVALID_ARGUMENT"),
				TEXT("asset_path, emitter_name, stage and expected_module_script_path are required."));
		}
		return false;
	}

	UNiagaraSystem* System = LoadEditableSystem(AssetPath, OutResult);
	if (!System)
	{
		return false;
	}
	FResolvedStage Target;
	UNiagaraNodeFunctionCall* Module = nullptr;
	if (!ResolveIndexedModule(
		*System, EmitterName, StageLabel, ModuleIndex, ExpectedScriptPath, Target, Module, OutResult))
	{
		return false;
	}
	const TArray<UNiagaraNodeFunctionCall*> Before = ReadOrderedModuleNodes(*Target.Output);
	if (!Before.IsValidIndex(TargetIndex))
	{
		OutResult = StructureError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(TEXT("target_index %d must address one of the stage's %d modules."), TargetIndex, Before.Num()));
		return false;
	}
	if (TargetIndex == ModuleIndex)
	{
		OutResult = MakeShared<FJsonObject>();
		OutResult->SetBoolField(TEXT("success"), true);
		OutResult->SetStringField(TEXT("operation"), TEXT("move"));
		OutResult->SetStringField(TEXT("asset_path"), AssetPath);
		OutResult->SetStringField(TEXT("emitter_name"), Target.EmitterDisplayName);
		OutResult->SetStringField(TEXT("stage"), Target.StageLabel);
		OutResult->SetNumberField(TEXT("previous_index"), ModuleIndex);
		OutResult->SetNumberField(TEXT("module_index"), TargetIndex);
		OutResult->SetStringField(TEXT("module_name"), Module->GetFunctionName());
		OutResult->SetStringField(TEXT("module_script_path"), ExpectedScriptPath);
		OutResult->SetBoolField(TEXT("value_changed"), false);
		OutResult->SetStringField(TEXT("compile_status"), TEXT("not_required"));
		OutResult->SetBoolField(TEXT("saved"), false);
		OutResult->SetBoolField(TEXT("package_dirty"), System->GetOutermost()->IsDirty());
		return true;
	}

	if (!PreflightMoveModule(*System, Target, *Module, ModuleIndex, TargetIndex, OutResult))
	{
		return false;
	}

	FModuleGraphGroup MovingGroup;
	if (!ResolveModuleGraphGroup(*Module, MovingGroup, OutResult))
	{
		return false;
	}
	{
		FScopedTransaction Transaction(LOCTEXT("MoveNiagaraModule", "Move Niagara Module"));
		System->Modify();
		Target.OwningScript->Modify();
		Target.Graph->Modify();
		Target.Output->Modify();
		Module->Modify();
		for (UNiagaraNode* Node : MovingGroup.MainChainNodes) if (Node) Node->Modify();
		ReconnectWithoutGroup(MovingGroup);

		const TArray<UNiagaraNodeFunctionCall*> Remaining = ReadOrderedModuleNodes(*Target.Output);
		UEdGraphPin* NewPreviousOutput = nullptr;
		UEdGraphPin* NewNextInput = nullptr;
		if (TargetIndex < Remaining.Num())
		{
			FModuleGraphGroup TargetGroup;
			if (!ResolveModuleGraphGroup(*Remaining[TargetIndex], TargetGroup, OutResult))
			{
				RestoreDetachedGroup(MovingGroup);
				Transaction.Cancel();
				return false;
			}
			NewPreviousOutput = TargetGroup.PreviousOutput;
			NewNextInput = TargetGroup.StartInput;
		}
		else if (Remaining.Num() > 0)
		{
			NewPreviousOutput = FindParameterMapOutputPinMutable(*Remaining.Last());
			if (NewPreviousOutput && NewPreviousOutput->LinkedTo.Num() == 1)
			{
				NewNextInput = NewPreviousOutput->LinkedTo[0];
			}
		}
		if (!NewPreviousOutput || !NewNextInput)
		{
			RestoreDetachedGroup(MovingGroup);
			Transaction.Cancel();
			OutResult = StructureError(TEXT("STACK_GRAPH_INVALID"), TEXT("Could not resolve the destination parameter-map link."));
			return false;
		}
		NewPreviousOutput->BreakLinkTo(NewNextInput);
		NewPreviousOutput->MakeLinkTo(MovingGroup.StartInput);
		MovingGroup.EndOutput->MakeLinkTo(NewNextInput);
		Target.Graph->NotifyGraphChanged();
		Target.OwningScript->MarkScriptAndSourceDesynchronized(TEXT("MoveNiagaraModule"), FGuid());
	}
	if (!CompileAndMaybeSave(*System, bSaveAsset, FString::Printf(TEXT("module %s"), *ExpectedScriptPath), OutResult))
	{
		return false;
	}
	const TArray<UNiagaraNodeFunctionCall*> After = ReadOrderedModuleNodes(*Target.Output);
	if (After.Num() != Before.Num() || !After.IsValidIndex(TargetIndex) || After[TargetIndex] != Module)
	{
		const bool bRolledBack = UndoLastEdit(*System);
		OutResult = StructureError(TEXT("VALUE_NOT_PERSISTED"), TEXT("The module move did not persist at target_index; the old order was restored."));
		OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
		return false;
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("operation"), TEXT("move"));
	OutResult->SetStringField(TEXT("asset_path"), AssetPath);
	OutResult->SetStringField(TEXT("emitter_name"), Target.EmitterDisplayName);
	OutResult->SetStringField(TEXT("stage"), Target.StageLabel);
	OutResult->SetNumberField(TEXT("previous_index"), ModuleIndex);
	OutResult->SetNumberField(TEXT("module_index"), TargetIndex);
	OutResult->SetStringField(TEXT("module_name"), Module->GetFunctionName());
	OutResult->SetStringField(TEXT("module_script_path"), ExpectedScriptPath);
	OutResult->SetNumberField(TEXT("module_count"), After.Num());
	OutResult->SetBoolField(TEXT("value_changed"), true);
	OutResult->SetStringField(TEXT("compile_status"), TEXT("compiled"));
	OutResult->SetBoolField(TEXT("saved"), bSaveAsset);
	OutResult->SetBoolField(TEXT("package_dirty"), System->GetOutermost()->IsDirty());
	return true;
}

bool FVFXForgeNiagaraStructureOperations::SetModuleEnabled(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult,
	TFunction<bool(FString& OutErrorCode, FString& OutErrorMessage)>* OutPostCompileVerify)
{
	if (!IsInGameThread())
	{
		OutResult = StructureError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara edits must run on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = StructureError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}

	FString AssetPath;
	FString EmitterName;
	FString StageLabel;
	FString ExpectedScriptPath;
	int32 ModuleIndex = INDEX_NONE;
	bool bEnabled = false;
	bool bSaveAsset = false;
	if (!Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty()
		|| !Input->TryGetStringField(TEXT("emitter_name"), EmitterName) || EmitterName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("stage"), StageLabel) || StageLabel.IsEmpty()
		|| !Input->TryGetStringField(TEXT("expected_module_script_path"), ExpectedScriptPath) || ExpectedScriptPath.IsEmpty()
		|| !ReadRequiredModuleIndex(Input, TEXT("module_index"), ModuleIndex, OutResult)
		|| !ReadEnabledFlag(Input, bEnabled, OutResult)
		|| !ReadSaveFlag(Input, bSaveAsset, OutResult))
	{
		if (!OutResult.IsValid())
		{
			OutResult = StructureError(
				TEXT("INVALID_ARGUMENT"),
				TEXT("asset_path, emitter_name, stage, module_index, expected_module_script_path, enabled and save_asset are required."));
		}
		return false;
	}

	UNiagaraSystem* System = LoadEditableSystem(AssetPath, OutResult);
	if (!System)
	{
		return false;
	}
	FResolvedStage Target;
	UNiagaraNodeFunctionCall* Module = nullptr;
	if (!ResolveIndexedModule(
		*System, EmitterName, StageLabel, ModuleIndex, ExpectedScriptPath, Target, Module, OutResult))
	{
		return false;
	}

	const FString ModuleName = Module->GetFunctionName();

	// Resolve the exact module graph group
	TArray<UNiagaraNode*> GroupNodes;
	if (!CollectModuleGroupNodesLocal(*Module, GroupNodes, OutResult))
	{
		return false;
	}

	// Group-aware no-op check: all nodes in the group must already match target state
	bool bAllMatch = true;
	for (UNiagaraNode* Node : GroupNodes)
	{
		if (Node && Node->IsNodeEnabled() != bEnabled)
		{
			bAllMatch = false;
			break;
		}
	}

	if (bAllMatch)
	{
		OutResult = MakeShared<FJsonObject>();
		OutResult->SetBoolField(TEXT("success"), true);
		OutResult->SetStringField(TEXT("operation"), TEXT("set_enabled"));
		OutResult->SetStringField(TEXT("asset_path"), AssetPath);
		OutResult->SetStringField(TEXT("emitter_name"), Target.EmitterDisplayName);
		OutResult->SetStringField(TEXT("stage"), Target.StageLabel);
		OutResult->SetNumberField(TEXT("module_index"), ModuleIndex);
		OutResult->SetStringField(TEXT("module_name"), ModuleName);
		OutResult->SetStringField(TEXT("module_script_path"), ExpectedScriptPath);
		OutResult->SetBoolField(TEXT("enabled"), bEnabled);
		OutResult->SetBoolField(TEXT("value_changed"), false);
		OutResult->SetStringField(TEXT("compile_status"), TEXT("not_requested"));
		OutResult->SetBoolField(TEXT("saved"), false);
		OutResult->SetBoolField(TEXT("package_dirty"), System->GetOutermost()->IsDirty());
		return true;
	}

	// Snapshot package dirty state and authored rapid iteration constants
	TMap<UPackage*, bool> OriginalDirty;
	OriginalDirty.Add(System->GetOutermost(), System->GetOutermost()->IsDirty());

	TArray<FGroupRISnapshot> RISnapshots;
	SnapshotGroupRapidIterationConstants(*System, Target, GroupNodes, RISnapshots);
	for (const FGroupRISnapshot& Snap : RISnapshots)
	{
		if (Snap.Script)
		{
			UPackage* ScriptPackage = Snap.Script->GetOutermost();
			if (ScriptPackage && !OriginalDirty.Contains(ScriptPackage))
			{
				OriginalDirty.Add(ScriptPackage, ScriptPackage->IsDirty());
			}
		}
	}

	auto RestoreSnapshotsAndDirty = [&RISnapshots, &OriginalDirty]()
	{
		for (const FGroupRISnapshot& Snap : RISnapshots)
		{
			if (Snap.Script && Snap.Bytes.Num() > 0)
			{
				Snap.Script->RapidIterationParameters.SetParameterData(
					Snap.Bytes.GetData(), Snap.Variable, /*bAddParameterIfMissing=*/true);
				Snap.Script->RapidIterationParameters.PostGenericEditChange();
			}
		}
		for (const auto& Entry : OriginalDirty)
		{
			if (Entry.Key)
			{
				Entry.Key->SetDirtyFlag(Entry.Value);
			}
		}
	};

	const bool bDeferCompilation = (OutPostCompileVerify != nullptr);
	{
		FScopedTransaction Transaction(LOCTEXT("SetNiagaraModuleEnabled", "Set Niagara Module Enabled"), !bDeferCompilation);
		System->Modify();
		Target.OwningScript->Modify();
		Target.Graph->Modify();
		for (UNiagaraNode* Node : GroupNodes)
		{
			if (Node)
			{
				Node->Modify();
			}
		}
		FNiagaraStackGraphUtilities::SetModuleIsEnabled(*Module, bEnabled);
		Target.Graph->NotifyGraphChanged();
	}

	if (bDeferCompilation)
	{
		TWeakObjectPtr<UNiagaraNodeFunctionCall> WeakMod(Module);
		const bool bExpectedEnabled = bEnabled;
		const FString ModNameCopy = ModuleName;
		*OutPostCompileVerify = [WeakMod, bExpectedEnabled, ModNameCopy](FString& OutCode, FString& OutMessage) -> bool
		{
			UNiagaraNodeFunctionCall* LiveMod = WeakMod.Get();
			TArray<UNiagaraNode*> PostGroup;
			TSharedPtr<FJsonObject> Err;
			if (!LiveMod || !CollectModuleGroupNodesLocal(*LiveMod, PostGroup, Err))
			{
				OutCode = TEXT("VALUE_NOT_PERSISTED");
				OutMessage = FString::Printf(TEXT("Module group for %s could not be verified after batch compilation."), *ModNameCopy);
				return false;
			}
			for (UNiagaraNode* Node : PostGroup)
			{
				if (!Node || Node->IsNodeEnabled() != bExpectedEnabled)
				{
					OutCode = TEXT("VALUE_NOT_PERSISTED");
					OutMessage = FString::Printf(TEXT("Module %s enabled state did not persist after batch compilation."), *ModNameCopy);
					return false;
				}
			}
			return true;
		};
		OutResult = MakeShared<FJsonObject>();
		OutResult->SetBoolField(TEXT("success"), true);
		OutResult->SetStringField(TEXT("operation"), TEXT("set_enabled"));
		OutResult->SetStringField(TEXT("asset_path"), AssetPath);
		OutResult->SetStringField(TEXT("emitter_name"), Target.EmitterDisplayName);
		OutResult->SetStringField(TEXT("stage"), Target.StageLabel);
		OutResult->SetNumberField(TEXT("module_index"), ModuleIndex);
		OutResult->SetStringField(TEXT("module_name"), ModuleName);
		OutResult->SetStringField(TEXT("module_script_path"), ExpectedScriptPath);
		OutResult->SetBoolField(TEXT("enabled"), bEnabled);
		OutResult->SetBoolField(TEXT("value_changed"), true);
		OutResult->SetStringField(TEXT("compile_status"), TEXT("deferred_to_batch"));
		OutResult->SetBoolField(TEXT("saved"), false);
		OutResult->SetBoolField(TEXT("package_dirty"), System->GetOutermost()->IsDirty());
		return true;
	}

	// Compile without saving first to catch compilation errors safely
	if (!CompileAndMaybeSave(*System, false, FString::Printf(TEXT("module %s enabled state"), *ExpectedScriptPath), OutResult))
	{
		RestoreSnapshotsAndDirty();
		return false;
	}

	// Re-verify group nodes after compile
	TArray<UNiagaraNode*> GroupNodesAfter;
	TSharedPtr<FJsonObject> GroupError;
	if (!CollectModuleGroupNodesLocal(*Module, GroupNodesAfter, GroupError))
	{
		const bool bRolledBack = UndoLastEdit(*System);
		RestoreSnapshotsAndDirty();
		OutResult = StructureError(TEXT("VALUE_NOT_PERSISTED"), TEXT("The module graph group could not be verified after compile; rolled back."));
		OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
		return false;
	}

	bool bGroupPersisted = true;
	for (UNiagaraNode* Node : GroupNodesAfter)
	{
		if (!Node || Node->IsNodeEnabled() != bEnabled)
		{
			bGroupPersisted = false;
			break;
		}
	}

	// Verify authored RI constants preservation
	bool bRIPreserved = true;
	FString RIFailureDetail;
	for (const FGroupRISnapshot& Snap : RISnapshots)
	{
		if (Snap.Script)
		{
			if (!Snap.bRequirePreservation)
			{
				UE_LOG(LogTemp, Log, TEXT("VFXForge: Skipping survival check for non-authoritative RI copy on script %s (Parameter %s)."),
					*Snap.Script->GetName(), *Snap.Variable.GetName().ToString());
				continue;
			}

			const uint8* CurrentData = Snap.Script->RapidIterationParameters.GetParameterData(Snap.Variable);
			if (!CurrentData || FMemory::Memcmp(CurrentData, Snap.Bytes.GetData(), Snap.Bytes.Num()) != 0)
			{
				bRIPreserved = false;
				RIFailureDetail = FString::Printf(TEXT(" Script=%s Parameter=%s State=%s."),
					*Snap.Script->GetName(), *Snap.Variable.GetName().ToString(), CurrentData ? TEXT("changed") : TEXT("missing"));
				break;
			}
		}
	}

	if (!bGroupPersisted || !bRIPreserved)
	{
		const bool bRolledBack = UndoLastEdit(*System);
		RestoreSnapshotsAndDirty();
		OutResult = StructureError(
			TEXT("VALUE_NOT_PERSISTED"),
			!bGroupPersisted
				? TEXT("The module group enabled state change did not persist; rolled back.")
				: TEXT("Authored rapid iteration inputs were not preserved across compile; rolled back.") + RIFailureDetail);
		OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
		return false;
	}

	// Only save asset after validation passes
	if (bSaveAsset)
	{
		if (!UEditorLoadingAndSavingUtils::SavePackages({ System->GetOutermost() }, false))
		{
			const bool bRolledBack = UndoLastEdit(*System);
			RestoreSnapshotsAndDirty();
			OutResult = StructureError(
				TEXT("SAVE_FAILED"),
				FString::Printf(TEXT("Saving after editing module %s failed; rolled back."), *ExpectedScriptPath));
			OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
			return false;
		}
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("operation"), TEXT("set_enabled"));
	OutResult->SetStringField(TEXT("asset_path"), AssetPath);
	OutResult->SetStringField(TEXT("emitter_name"), Target.EmitterDisplayName);
	OutResult->SetStringField(TEXT("stage"), Target.StageLabel);
	OutResult->SetNumberField(TEXT("module_index"), ModuleIndex);
	OutResult->SetStringField(TEXT("module_name"), ModuleName);
	OutResult->SetStringField(TEXT("module_script_path"), ExpectedScriptPath);
	OutResult->SetBoolField(TEXT("enabled"), bEnabled);
	OutResult->SetBoolField(TEXT("value_changed"), true);
	OutResult->SetStringField(TEXT("compile_status"), TEXT("compiled"));
	OutResult->SetBoolField(TEXT("saved"), bSaveAsset);
	OutResult->SetBoolField(TEXT("package_dirty"), System->GetOutermost()->IsDirty());
	return true;
}

#undef LOCTEXT_NAMESPACE
