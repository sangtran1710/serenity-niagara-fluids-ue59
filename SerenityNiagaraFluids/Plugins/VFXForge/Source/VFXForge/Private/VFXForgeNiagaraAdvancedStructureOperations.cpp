#include "VFXForgeNiagaraAdvancedStructureOperations.h"

#include "VFXForgeNiagaraModuleTarget.h"
#include "VFXForgeNiagaraStackAccess.h"

#include "Dom/JsonValue.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_Niagara.h"
#include "Editor.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "Misc/SecureHash.h"
#include "NiagaraDataInterfaceGrid3DCollectionReader.h"
#include "NiagaraDataInterfaceNeighborGrid3D.h"
#include "NiagaraDataInterfaceParticleRead.h"
#include "NiagaraDataInterfaceRW.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraGraph.h"
#include "NiagaraNode.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraNodeInput.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraParameterBinding.h"
#include "NiagaraScript.h"
#include "NiagaraScriptRuntimeData.h"
#include "NiagaraSimulationStageBase.h"
#include "NiagaraSystem.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "ViewModels/Stack/NiagaraParameterHandle.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"

#define LOCTEXT_NAMESPACE "VFXForgeNiagaraAdvancedStructure"

namespace
{
using VFXForgeNiagaraStackAccess::GetGraphForSource;

TSharedRef<FJsonObject> AdvancedError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), false);
	Result->SetStringField(TEXT("error_code"), Code);
	Result->SetStringField(TEXT("error_message"), Message);
	return Result;
}

bool NamesEqual(const FString& A, const FString& B)
{
	return A.Equals(B, ESearchCase::IgnoreCase);
}

bool ReadRequiredString(
	const TSharedPtr<FJsonObject>& Input,
	const TCHAR* Name,
	FString& OutValue,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!Input.IsValid() || !Input->TryGetStringField(Name, OutValue) || OutValue.IsEmpty())
	{
		OutResult = AdvancedError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(TEXT("%s is required and must be a non-empty string."), Name));
		return false;
	}
	return true;
}

bool ReadSaveFlag(
	const TSharedPtr<FJsonObject>& Input,
	bool& bOutSave,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!Input.IsValid() || !Input->TryGetBoolField(TEXT("save_asset"), bOutSave))
	{
		OutResult = AdvancedError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("save_asset is required and must be a boolean."));
		return false;
	}
	return true;
}

bool ReadWholeNumber(
	const TSharedPtr<FJsonObject>& Input,
	const TCHAR* Name,
	const int32 Minimum,
	const int32 Maximum,
	int32& OutValue,
	TSharedPtr<FJsonObject>& OutResult)
{
	double Number = 0.0;
	if (!Input.IsValid()
		|| !Input->TryGetNumberField(Name, Number)
		|| !FMath::IsFinite(Number)
		|| FMath::FloorToDouble(Number) != Number
		|| Number < Minimum
		|| Number > Maximum)
	{
		OutResult = AdvancedError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(TEXT("%s is required and must be a whole number from %d to %d."), Name, Minimum, Maximum));
		return false;
	}
	OutValue = static_cast<int32>(Number);
	return true;
}

bool ReadOptionalWholeNumber(
	const TSharedPtr<FJsonObject>& Input,
	const TCHAR* Name,
	const int32 DefaultValue,
	const int32 Minimum,
	const int32 Maximum,
	int32& OutValue,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!Input->HasField(Name))
	{
		OutValue = DefaultValue;
		return true;
	}
	return ReadWholeNumber(Input, Name, Minimum, Maximum, OutValue, OutResult);
}

struct FEmitterTarget
{
	UNiagaraSystem* System = nullptr;
	UPackage* Package = nullptr;
	UNiagaraEmitter* Emitter = nullptr;
	FVersionedNiagaraEmitterData* Data = nullptr;
	FGuid Version;
	FGuid HandleId;
	FString DisplayName;
	UNiagaraGraph* Graph = nullptr;
};

bool ResolveEmitter(
	const TSharedPtr<FJsonObject>& Input,
	FEmitterTarget& OutTarget,
	TSharedPtr<FJsonObject>& OutResult,
	bool bRequireWritable = true, bool bAllowUnversioned = false)
{
	FString AssetPath;
	FString EmitterName;
	if (!ReadRequiredString(Input, TEXT("asset_path"), AssetPath, OutResult)
		|| !ReadRequiredString(Input, TEXT("emitter_name"), EmitterName, OutResult))
	{
		return false;
	}
	if (!AssetPath.StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive))
	{
		OutResult = AdvancedError(TEXT("TARGET_NOT_PROJECT_ASSET"), TEXT("Only /Game/ Niagara Systems may be edited."));
		return false;
	}

	OutTarget.System = LoadObject<UNiagaraSystem>(nullptr, *AssetPath);
	if (!OutTarget.System)
	{
		OutResult = AdvancedError(TEXT("ASSET_NOT_FOUND"), FString::Printf(TEXT("Could not load UNiagaraSystem at %s."), *AssetPath));
		return false;
	}
	OutTarget.Package = OutTarget.System->GetOutermost();
	FString Filename;
	if (!OutTarget.Package
		|| (bRequireWritable && FPackageName::DoesPackageExist(OutTarget.Package->GetName(), &Filename)
			&& !Filename.IsEmpty()
			&& IFileManager::Get().IsReadOnly(*Filename)))
	{
		OutResult = AdvancedError(
			OutTarget.Package ? TEXT("TARGET_READ_ONLY") : TEXT("ASSET_NOT_FOUND"),
			OutTarget.Package ? TEXT("The Niagara System package is read-only.") : TEXT("The Niagara System has no package."));
		return false;
	}

	for (const FNiagaraEmitterHandle& Handle : OutTarget.System->GetEmitterHandles())
	{
		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		const FString UniqueName = Instance.Emitter ? Instance.Emitter->GetUniqueEmitterName() : FString();
		if (!NamesEqual(EmitterName, Handle.GetName().ToString())
			&& !(!UniqueName.IsEmpty() && NamesEqual(EmitterName, UniqueName)))
		{
			continue;
		}
		OutTarget.Emitter = Instance.Emitter;
		OutTarget.Data = Instance.Emitter ? Instance.GetEmitterData() : nullptr;
		OutTarget.Version = Instance.Version;
		OutTarget.HandleId = Handle.GetId();
		OutTarget.DisplayName = Handle.GetName().ToString();
		OutTarget.Graph = OutTarget.Data ? GetGraphForSource(OutTarget.Data->GraphSource) : nullptr;
		break;
	}

	if (!OutTarget.Emitter || !OutTarget.Data || (!OutTarget.Version.IsValid() && (!bAllowUnversioned || OutTarget.Emitter->IsVersioningEnabled())))
	{
		OutResult = AdvancedError(
			TEXT("EMITTER_NOT_FOUND"),
			FString::Printf(TEXT("No editable emitter named %s exists in %s."), *EmitterName, *AssetPath));
		return false;
	}
	if (!OutTarget.Graph)
	{
		OutResult = AdvancedError(TEXT("STAGE_GRAPH_UNAVAILABLE"), TEXT("The emitter has no editable Niagara graph."));
		return false;
	}
	return true;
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
		Data->GetScripts(Scripts, true, false);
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

bool CompileAndMaybeSave(
	FEmitterTarget& Target,
	const bool bSave,
	const FString& Subject,
	TSharedPtr<FJsonObject>& OutResult)
{
	Target.System->RequestCompile(false, nullptr, nullptr);
	Target.System->WaitForCompilationComplete(false, false);
	if (Target.System->HasOutstandingCompilationRequests())
	{
		const bool bRolledBack = UndoLastEdit(*Target.System);
		OutResult = AdvancedError(TEXT("COMPILE_PENDING"), FString::Printf(
			TEXT("Compilation did not finish after editing %s; rollback %s."),
			*Subject, bRolledBack ? TEXT("succeeded") : TEXT("failed")));
		OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
		return false;
	}
	FString CompileDetail;
	if (SystemCompileFailed(*Target.System, CompileDetail))
	{
		const bool bRolledBack = UndoLastEdit(*Target.System);
		OutResult = AdvancedError(TEXT("COMPILE_ERRORS"), FString::Printf(
			TEXT("Niagara compilation failed after editing %s (%s); rollback %s."),
			*Subject, *CompileDetail, bRolledBack ? TEXT("succeeded") : TEXT("failed")));
		OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
		return false;
	}
	if (bSave && !UEditorLoadingAndSavingUtils::SavePackages({ Target.Package }, false))
	{
		const bool bRolledBack = UndoLastEdit(*Target.System);
		OutResult = AdvancedError(TEXT("SAVE_FAILED"), FString::Printf(
			TEXT("Saving after editing %s failed; rollback %s."),
			*Subject, bRolledBack ? TEXT("succeeded") : TEXT("failed")));
		OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
		return false;
	}
	return true;
}

UEdGraphPin* FindParameterMapInput(UNiagaraNode& Node)
{
	return const_cast<UEdGraphPin*>(VFXForgeNiagaraStackAccess::FindParameterMapInputPin(Node));
}

UEdGraphPin* FindParameterMapOutput(UNiagaraNode& Node)
{
	TArray<UEdGraphPin*> Pins;
	Node.GetOutputPins(Pins);
	for (UEdGraphPin* Pin : Pins)
	{
		if (Pin && UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == FNiagaraTypeDefinition::GetParameterMapDef())
		{
			return Pin;
		}
	}
	return nullptr;
}

UNiagaraNode* FindSharedParameterMapRoot(UNiagaraNodeOutput& TemplateOutput)
{
	UNiagaraNode* Current = &TemplateOutput;
	for (int32 Guard = 0; Guard < 256; ++Guard)
	{
		UEdGraphPin* Input = FindParameterMapInput(*Current);
		if (!Input || Input->LinkedTo.Num() != 1 || !Input->LinkedTo[0])
		{
			return Current == &TemplateOutput ? nullptr : Current;
		}
		UNiagaraNode* Previous = Cast<UNiagaraNode>(Input->LinkedTo[0]->GetOwningNode());
		if (!Previous)
		{
			return nullptr;
		}
		Current = Previous;
	}
	return nullptr;
}

UNiagaraNodeOutput* AddEmptyStageOutput(
	FEmitterTarget& Target,
	const ENiagaraScriptUsage Usage,
	const FGuid UsageId,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (Usage == ENiagaraScriptUsage::ParticleEventScript)
	{
		// Match the native editor: an event usage owns a fresh InputMap root.
		// Reusing the update root can leak event reads into another execution context.
		FGraphNodeCreator<UNiagaraNodeOutput> OutputCreator(*Target.Graph);
		UNiagaraNodeOutput* EventOutput = OutputCreator.CreateNode();
		EventOutput->SetUsage(Usage); EventOutput->SetUsageId(UsageId);
		EventOutput->Outputs.Add(FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("Out")));
		OutputCreator.Finalize();
		FGraphNodeCreator<UNiagaraNodeInput> InputCreator(*Target.Graph);
		UNiagaraNodeInput* EventInput = InputCreator.CreateNode();
		EventInput->Input = FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("InputMap"));
		EventInput->Usage = ENiagaraInputNodeUsage::Parameter;
		InputCreator.Finalize();
		FindParameterMapInput(*EventOutput)->MakeLinkTo(FindParameterMapOutput(*EventInput));
		return EventOutput;
	}
	UNiagaraNodeOutput* Template = Target.Graph->FindEquivalentOutputNode(
		ENiagaraScriptUsage::ParticleUpdateScript, FGuid());
	UNiagaraNode* Root = Template ? FindSharedParameterMapRoot(*Template) : nullptr;
	UEdGraphPin* RootOutput = Root ? FindParameterMapOutput(*Root) : nullptr;
	if (!Template || !RootOutput)
	{
		OutResult = AdvancedError(
			TEXT("STAGE_GRAPH_UNAVAILABLE"),
			TEXT("The emitter graph has no reusable parameter-map root for a new stage."));
		return nullptr;
	}

	FGraphNodeCreator<UNiagaraNodeOutput> Creator(*Target.Graph);
	UNiagaraNodeOutput* Output = Creator.CreateNode(false);
	Output->SetFlags(RF_Transactional);
	Output->SetUsage(Usage);
	Output->SetUsageId(UsageId);
	Output->Outputs = Template->Outputs;
	Output->NodePosX = Template->NodePosX + 900;
	Output->NodePosY = Template->NodePosY + 300;
	Creator.Finalize();

	UEdGraphPin* OutputInput = FindParameterMapInput(*Output);
	const UEdGraphSchema* Schema = Target.Graph->GetSchema();
	if (!OutputInput || !Schema || !Schema->TryCreateConnection(RootOutput, OutputInput))
	{
		Target.Graph->RemoveNode(Output);
		OutResult = AdvancedError(TEXT("STAGE_GRAPH_CREATE_FAILED"), TEXT("Could not connect the new stage output to the emitter parameter map."));
		return nullptr;
	}
	return Output;
}

void GatherUpstreamNodes(UNiagaraNode& Node, TSet<UNiagaraNode*>& OutNodes)
{
	if (OutNodes.Contains(&Node))
	{
		return;
	}
	OutNodes.Add(&Node);
	TArray<UEdGraphPin*> InputPins;
	Node.GetInputPins(InputPins);
	for (UEdGraphPin* Pin : InputPins)
	{
		if (!Pin)
		{
			continue;
		}
		for (UEdGraphPin* Linked : Pin->LinkedTo)
		{
			if (Linked)
			{
				if (UNiagaraNode* Previous = Cast<UNiagaraNode>(Linked->GetOwningNode()))
				{
					GatherUpstreamNodes(*Previous, OutNodes);
				}
			}
		}
	}
}

bool RemoveStageGraph(UNiagaraGraph& Graph, const ENiagaraScriptUsage Usage, const FGuid UsageId)
{
	UNiagaraNodeOutput* TargetOutput = Graph.FindEquivalentOutputNode(Usage, UsageId);
	if (!TargetOutput)
	{
		return false;
	}
	TSet<UNiagaraNode*> Candidates;
	GatherUpstreamNodes(*TargetOutput, Candidates);

	TSet<UNiagaraNode*> Protected;
	for (UEdGraphNode* Node : Graph.Nodes)
	{
		UNiagaraNodeOutput* OtherOutput = Cast<UNiagaraNodeOutput>(Node);
		if (OtherOutput && OtherOutput != TargetOutput)
		{
			GatherUpstreamNodes(*OtherOutput, Protected);
		}
	}
	for (UNiagaraNode* Candidate : Candidates)
	{
		if (Candidate && !Protected.Contains(Candidate))
		{
			Graph.RemoveNode(Candidate);
		}
	}
	return true;
}

UNiagaraScript* CreateStageScript(
	FEmitterTarget& Target,
	const ENiagaraScriptUsage Usage,
	const FGuid UsageId)
{
	UNiagaraScript* Script = NewObject<UNiagaraScript>(
		Target.Emitter, NAME_None, RF_Transactional);
	if (Script)
	{
		Script->SetUsage(Usage);
		Script->SetUsageId(UsageId);
		Script->SetLatestSource(Target.Data->GraphSource);
	}
	return Script;
}

bool ParseGuidField(
	const TSharedPtr<FJsonObject>& Input,
	const TCHAR* Name,
	FGuid& OutGuid,
	TSharedPtr<FJsonObject>& OutResult, bool bAllowZero = false)
{
	FString Text;
	if (!ReadRequiredString(Input, Name, Text, OutResult) || !FGuid::Parse(Text, OutGuid) || (!bAllowZero && !OutGuid.IsValid()))
	{
		OutResult = AdvancedError(
			TEXT("INVALID_ARGUMENT"),
			bAllowZero ? FString::Printf(TEXT("%s must be a GUID string."), Name) : FString::Printf(TEXT("%s must be a valid non-zero GUID string."), Name));
		return false;
	}
	return true;
}

const FNiagaraEventScriptProperties* FindEventAt(
	const FEmitterTarget& Target,
	const int32 Index,
	TSharedPtr<FJsonObject>& OutResult)
{
	const TArray<FNiagaraEventScriptProperties>& Events = Target.Data->GetEventHandlers();
	if (!Events.IsValidIndex(Index) || !Events[Index].Script)
	{
		OutResult = AdvancedError(TEXT("EVENT_HANDLER_NOT_FOUND"), FString::Printf(
			TEXT("event_handler_index %d is outside the current event handler list."), Index));
		return nullptr;
	}
	return &Events[Index];
}

UNiagaraSimulationStageBase* FindStageAt(
	const FEmitterTarget& Target,
	const int32 Index,
	TSharedPtr<FJsonObject>& OutResult)
{
	const TArray<UNiagaraSimulationStageBase*>& Stages = Target.Data->GetSimulationStages();
	if (!Stages.IsValidIndex(Index) || !Stages[Index] || !Stages[Index]->Script)
	{
		OutResult = AdvancedError(TEXT("SIMULATION_STAGE_NOT_FOUND"), FString::Printf(
			TEXT("simulation_stage_index %d is outside the current simulation stage list."), Index));
		return nullptr;
	}
	return Stages[Index];
}

bool StagePreconditionMatches(
	const UNiagaraSimulationStageBase& Stage,
	const FString& ExpectedName,
	const FGuid& ExpectedUsageId,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!Stage.SimulationStageName.ToString().Equals(ExpectedName, ESearchCase::CaseSensitive)
		|| !Stage.Script || Stage.Script->GetUsageId() != ExpectedUsageId)
	{
		OutResult = AdvancedError(
			TEXT("STALE_PRECONDITION"),
			TEXT("The simulation stage at that index no longer matches expected_stage_name and expected_usage_id; inspect again before editing."));
		return false;
	}
	return true;
}
bool IsInheritedStage(const FEmitterTarget& Target, const FGuid& UsageId)
{
	for (FVersionedNiagaraEmitter Parent = Target.Data->GetParent(); Parent.Emitter;)
	{
		const FVersionedNiagaraEmitterData* ParentData = Parent.GetEmitterData();
		if (!ParentData)
		{
			return true;
		}
		for (const UNiagaraSimulationStageBase* Stage : ParentData->GetSimulationStages())
		{
			if (Stage && Stage->Script && Stage->Script->GetUsageId() == UsageId)
			{
				return true;
			}
		}
		Parent = ParentData->GetParent();
	}
	return false;
}

bool CheckScopedWrite(const FEmitterTarget& Target, bool bSave, TSharedPtr<FJsonObject>& OutResult)
{
	if (!GEditor || GEditor->IsTransactionActive())
	{
		OutResult = AdvancedError(TEXT("TRANSACTION_UNAVAILABLE"), TEXT("A separate editor transaction must be available."));
		return false;
	}
	if (bSave && Target.Package->IsDirty())
	{
		OutResult = AdvancedError(TEXT("TARGET_DIRTY"), TEXT("Saving would also write pending edits in the Niagara system package."));
		return false;
	}
	if (Target.System->HasOutstandingCompilationRequests())
	{
		OutResult = AdvancedError(TEXT("COMPILE_PENDING"), TEXT("Wait for the existing compile to finish before editing."));
		return false;
	}
	return true;
}

bool FinishScopedEdit(
	FEmitterTarget& Target,
	bool bSave,
	bool bWasDirty,
	TFunctionRef<bool()> Verify,
	TFunctionRef<bool()> Restore,
	TSharedPtr<FJsonObject>& OutResult)
{
	const TCHAR* ErrorCode = TEXT("VALUE_NOT_PERSISTED");
	FString Detail;
	if (Verify())
	{
		Target.System->RequestCompile(false, nullptr, nullptr);
		Target.System->WaitForCompilationComplete(false, false);
		if (Target.System->HasOutstandingCompilationRequests())
		{
			ErrorCode = TEXT("COMPILE_PENDING");
		}
		else if (SystemCompileFailed(*Target.System, Detail))
		{
			ErrorCode = TEXT("COMPILE_ERRORS");
		}
		else if (Verify())
		{
			if (!bSave || UEditorLoadingAndSavingUtils::SavePackages({ Target.Package }, false))
			{
				return true;
			}
			ErrorCode = TEXT("SAVE_FAILED");
		}
	}

	const bool bRestored = Restore();
	Target.System->RequestCompile(true, nullptr, nullptr);
	Target.System->WaitForCompilationComplete(false, false);
	const bool bRolledBack = bRestored && !Target.System->HasOutstandingCompilationRequests();
	if (bRolledBack)
	{
		Target.Package->SetDirtyFlag(bWasDirty);
	}
	OutResult = AdvancedError(ErrorCode, FString::Printf(TEXT("Scoped Niagara edit failed. %s"), *Detail));
	OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
	return false;
}
struct FBindingTarget
{
	FEmitterTarget Emitter;
	UNiagaraNodeFunctionCall* Module = nullptr;
	FNiagaraVariable Input;
	FNiagaraParameterHandle Aliased;
};

struct FBindingSource
{
	UNiagaraDataInterface* Object = nullptr;
	UEdGraphPin* Override = nullptr;
	FString Kind = TEXT("script_default");
	FString Parameter;
};

bool ResolveBindingTarget(const TSharedPtr<FJsonObject>& Input, FBindingTarget& Out, TSharedPtr<FJsonObject>& Result, bool bRequireWritable = false)
{
	FString InputName, ClassPath, StageLabel, UsageIdText;
	FGuid HandleId, Version, UsageId, ModuleId;
	if (!ReadRequiredString(Input, TEXT("input_name"), InputName, Result)
		|| !ReadRequiredString(Input, TEXT("data_interface_class"), ClassPath, Result)
		|| !ReadRequiredString(Input, TEXT("stage"), StageLabel, Result)
		|| !ReadRequiredString(Input, TEXT("usage_id"), UsageIdText, Result)
		|| !ParseGuidField(Input, TEXT("emitter_handle_id"), HandleId, Result)
		|| !ParseGuidField(Input, TEXT("emitter_version"), Version, Result, true)
		|| !ParseGuidField(Input, TEXT("module_guid"), ModuleId, Result))
	{
		return false;
	}
	if (!FGuid::Parse(UsageIdText, UsageId) || !InputName.StartsWith(TEXT("Module."), ESearchCase::CaseSensitive))
	{
		Result = AdvancedError(TEXT("INVALID_ARGUMENT"), TEXT("Provide a stage usage GUID and the fully qualified Module input name."));
		return false;
	}
	UClass* Class = nullptr;
	for (UClass* Candidate : { UNiagaraDataInterfaceParticleRead::StaticClass(),
		UNiagaraDataInterfaceGrid3DCollectionReader::StaticClass(), UNiagaraDataInterfaceNeighborGrid3D::StaticClass() })
	{
		if (Candidate->GetPathName() == ClassPath)
		{
			Class = Candidate;
			break;
		}
	}
	if (!Class)
	{
		Result = AdvancedError(TEXT("UNSUPPORTED_DATA_INTERFACE"), TEXT("Provide an exact ParticleRead, Grid3DCollectionReader or NeighborGrid3D class path."));
		return false;
	}
	if (!ResolveEmitter(Input, Out.Emitter, Result, bRequireWritable, true))
	{
		return false;
	}
	if (Out.Emitter.HandleId != HandleId || Out.Emitter.Version != Version)
	{
		Result = AdvancedError(TEXT("STALE_PRECONDITION"), TEXT("The emitter handle or version has changed."));
		return false;
	}

	const TArray<VFXForgeNiagaraStackAccess::FStageRequest> Stages =
		VFXForgeNiagaraStackAccess::BuildEmitterStages(*Out.Emitter.Data);
	const auto* Stage = Stages.FindByPredicate([&](const auto& Entry)
	{
		return Entry.Label.Equals(StageLabel, ESearchCase::CaseSensitive) && Entry.UsageId == UsageId;
	});
	UNiagaraNodeOutput* Output = Stage ? Out.Emitter.Graph->FindEquivalentOutputNode(Stage->Usage, UsageId) : nullptr;
	if (!Output)
	{
		Result = AdvancedError(TEXT("STAGE_NOT_FOUND"), TEXT("The exact stage label and usage GUID do not identify an emitter stack."));
		return false;
	}
	for (UNiagaraNodeFunctionCall* Module : VFXForgeNiagaraStackAccess::ReadOrderedModuleNodes(*Output))
	{
		if (Module->NodeGuid == ModuleId)
		{
			if (Out.Module)
			{
				Result = AdvancedError(TEXT("TARGET_AMBIGUOUS"), TEXT("Multiple modules have the requested GUID."));
				return false;
			}
			Out.Module = Module;
		}
	}
	if (!Out.Module)
	{
		Result = AdvancedError(TEXT("MODULE_NOT_FOUND"), TEXT("The module GUID is absent from the exact stage."));
		return false;
	}

	VFXForgeNiagaraModuleTarget::FResolvedModule Target;
	Target.Emitter = FVersionedNiagaraEmitter(Out.Emitter.Emitter, Out.Emitter.Version);
	Target.Stage = *Stage;
	Target.ModuleNode = Out.Module;
	if (!VFXForgeNiagaraModuleTarget::FindWritableModuleInput(*Out.Emitter.System,
		Target, InputName, FNiagaraTypeDefinition(Class), ClassPath, Out.Input, Result))
	{
		return false;
	}
	if (!Out.Input.GetName().ToString().Equals(InputName, ESearchCase::CaseSensitive))
	{
		Result = AdvancedError(TEXT("INPUT_NOT_FOUND"), TEXT("The input name must match the declared Niagara name exactly."));
		return false;
	}
	Out.Aliased = FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(
		Out.Input.GetName(), FName(*Out.Module->GetFunctionName()));
	return true;
}

FBindingSource ReadBindingSource(const FBindingTarget& Target)
{
	FBindingSource Source;
	Source.Override = VFXForgeNiagaraStackAccess::FindStackFunctionInputOverridePin(
		*Target.Module, Target.Aliased.GetParameterHandleString());
	if (!Source.Override)
	{
		if (const UNiagaraGraph* Graph = Target.Module->GetCalledGraph())
		{
			for (const UEdGraphNode* Node : Graph->Nodes)
			{
				const UNiagaraNodeInput* Input = Cast<UNiagaraNodeInput>(Node);
				if (Input && Input->Input.GetName() == Target.Input.GetName() && Input->Input.GetType() == Target.Input.GetType())
				{
					Source.Object = VFXForgeNiagaraStackAccess::FindInputNodeDataInterface(*Input);
					break;
				}
			}
		}
	}
	else
	{
		Source.Kind = TEXT("unsupported_override");
		if (Source.Override->LinkedTo.Num() == 1)
		{
			const UEdGraphPin* Linked = Source.Override->LinkedTo[0];
			const UEdGraphNode* Node = Linked ? Linked->GetOwningNode() : nullptr;
			if (const UNiagaraNodeInput* Local = Cast<UNiagaraNodeInput>(Node);
				Local && Local->GetGraph() == Target.Emitter.Graph && Linked->LinkedTo.Num() == 1)
			{
				Source.Object = VFXForgeNiagaraStackAccess::FindInputNodeDataInterface(*Local);
				if (Source.Object && Source.Object->GetOuter() == Local
					&& Source.Object->GetClass() == Target.Input.GetType().GetClass())
				{
					Source.Kind = TEXT("local_override");
				}
			}
			else if (Node && Node->GetClass()->GetFName() == TEXT("NiagaraNodeParameterMapGet")
				&& UEdGraphSchema_Niagara::PinToTypeDefinition(Linked) == Target.Input.GetType())
			{
				Source.Kind = TEXT("linked_parameter");
				Source.Parameter = Linked->PinName.ToString();
			}
		}
	}
	return Source;
}

TSharedRef<FJsonObject> DescribeBinding(const FBindingTarget& Target, const FBindingSource& Source)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), true);
	Result->SetStringField(TEXT("source_kind"), Source.Kind);
	Result->SetStringField(TEXT("input_name"), Target.Input.GetName().ToString());
	Result->SetStringField(TEXT("data_interface_class"), Target.Input.GetType().GetClass()->GetPathName());
	Result->SetStringField(TEXT("parameter_name"), Source.Parameter);

	FString Mode, Emitter, Grid;
	if (const auto* Reader = Cast<UNiagaraDataInterfaceParticleRead>(Source.Object))
	{
		Mode = Reader->EmitterBinding.BindingMode == ENiagaraDataInterfaceEmitterBindingMode::Self ? TEXT("Self") : TEXT("Other");
		Emitter = Reader->EmitterBinding.EmitterName.IsNone() ? FString() : Reader->EmitterBinding.EmitterName.ToString();
	}
	else if (const auto* GridReader = Cast<UNiagaraDataInterfaceGrid3DCollectionReader>(Source.Object))
	{
		Emitter = GridReader->EmitterName;
		Grid = GridReader->DIName;
	}
	Result->SetStringField(TEXT("binding_mode"), Mode);
	Result->SetStringField(TEXT("source_emitter"), Emitter);
	Result->SetStringField(TEXT("grid_name"), Grid);
	Result->SetStringField(TEXT("revision"), FMD5::HashAnsiString(*FString::Printf(
		TEXT("%s/%s/%s/%s/%s/%s/%s/%s/%s"), *Target.Emitter.Graph->GetChangeID().ToString(),
		*Target.Module->NodeGuid.ToString(), *Target.Module->GetChangeId().ToString(),
		*Target.Input.GetName().ToString(), *Source.Kind, *Source.Parameter, *Mode, *Emitter, *Grid)));
	return Result;
}

const FNiagaraEmitterHandle* ResolveGpuSource(const FEmitterTarget& Target, const FString& Name)
{
	const FNiagaraEmitterHandle* Found = nullptr;
	for (const FNiagaraEmitterHandle& Handle : Target.System->GetEmitterHandles())
	{
		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		const FVersionedNiagaraEmitterData* Data = Instance.GetEmitterData();
		if (!Instance.Emitter || !Data || !Instance.Emitter->GetUniqueEmitterName().Equals(Name, ESearchCase::CaseSensitive))
		{
			continue;
		}
		if (Found || !Handle.GetIsEnabled() || Data->SimTarget != ENiagaraSimTarget::GPUComputeSim)
		{
			return nullptr;
		}
		Found = &Handle;
	}
	return Found;
}

const UNiagaraDataInterface* FindCompiledSharedGrid(const FEmitterTarget& Target,
	const FNiagaraEmitterHandle& Source, const FString& Parameter, const UClass* Class)
{
	const FVersionedNiagaraEmitterData* Data = Source.GetEmitterData();
	const UNiagaraScript* GpuScript = Data ? Data->GetGPUComputeScript() : nullptr;
	const auto Runtime = GpuScript ? Target.System->GetScriptRuntimeData(&Source, *GpuScript) : nullptr;
	const UNiagaraDataInterface* Found = nullptr;
	if (Runtime)
	{
		for (const auto& Entry : Runtime->GetResolvedDataInterfaces())
		{
			if (Entry.CompileName.GetPlainNameString().Equals(Parameter, ESearchCase::CaseSensitive))
			{
				if (Found || !Entry.ResolvedDataInterface || Entry.ResolvedDataInterface->GetClass() != Class || !Entry.ResolvedDataInterface->GetProxy())
				{
					return nullptr;
				}
				Found = Entry.ResolvedDataInterface;
			}
		}
	}
	return Found;
}
bool IsInheritedBindingModule(const FBindingTarget& Target)
{
	const FVersionedNiagaraEmitter Parent = Target.Emitter.Data->GetParent();
	if (!Parent.Emitter)
	{
		return false;
	}
	const FVersionedNiagaraEmitterData* ParentData = Parent.GetEmitterData();
	const UNiagaraGraph* ParentGraph = ParentData ? GetGraphForSource(ParentData->GraphSource) : nullptr;
	if (!ParentGraph)
	{
		return true;
	}
	return ParentGraph->Nodes.ContainsByPredicate([&](const UEdGraphNode* Node)
	{
		return Node && Node->NodeGuid == Target.Module->NodeGuid;
	});
}

UEdGraphNode* FindExclusiveBindingNode(const FBindingTarget& Target, const FBindingSource& Source)
{
	if (Source.Kind != TEXT("local_override") && Source.Kind != TEXT("linked_parameter"))
	{
		return nullptr;
	}
	UEdGraphPin* Output = Source.Override->LinkedTo[0];
	UEdGraphNode* Node = Output->GetOwningNode();
	if (Node->GetGraph() != Target.Emitter.Graph || Output->LinkedTo.Num() != 1)
	{
		return nullptr;
	}
	for (const UEdGraphPin* Pin : Node->Pins)
	{
		if (Pin && Pin != Output && Pin->Direction == EGPD_Output && !Pin->LinkedTo.IsEmpty())
		{
			return nullptr;
		}
	}
	return Node;
}

bool CheckParticleAttributes(const TSharedPtr<FJsonObject>& Input, const FNiagaraEmitterHandle& Source, TSharedPtr<FJsonObject>& Result)
{
	const auto* Data = Source.GetEmitterData();
	const UNiagaraScript* Script = Data ? Data->GetGPUComputeScript() : nullptr;
	if (!Script || Script->GetLastCompileStatus() == ENiagaraScriptCompileStatus::NCS_Error
		|| Script->GetVMExecutableData().Attributes.IsEmpty())
	{
		Result = AdvancedError(TEXT("GPU_ATTRIBUTES_UNAVAILABLE"), TEXT("The source GPU script has no usable compiled particle attributes."));
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Requested = nullptr;
	if (Input->HasField(TEXT("required_particle_attributes"))
		&& !Input->TryGetArrayField(TEXT("required_particle_attributes"), Requested))
	{
		Result = AdvancedError(TEXT("INVALID_ARGUMENT"), TEXT("required_particle_attributes must be an array of attribute names."));
		return false;
	}
	if (!Requested)
	{
		return true;
	}
	for (const auto& Value : *Requested)
	{
		FString Name;
		if (!Value || !Value->TryGetString(Name) || Name.IsEmpty())
		{
			Result = AdvancedError(TEXT("INVALID_ARGUMENT"), TEXT("Each required particle attribute must be a non-empty string."));
			return false;
		}
		Name.RemoveFromStart(TEXT("Particles."), ESearchCase::CaseSensitive);
		const bool bFound = Script->GetVMExecutableData().Attributes.ContainsByPredicate([&](const FNiagaraVariableBase& Attribute)
		{
			FString CompiledName = Attribute.GetName().ToString();
			CompiledName.RemoveFromStart(TEXT("Particles."), ESearchCase::CaseSensitive);
			return CompiledName.Equals(Name, ESearchCase::CaseSensitive);
		});
		if (!bFound)
		{
			Result = AdvancedError(TEXT("PARTICLE_ATTRIBUTE_NOT_FOUND"), FString::Printf(TEXT("The GPU source does not compile particle attribute %s."), *Name));
			return false;
		}
	}
	return true;
}

void WriteReaderBinding(UNiagaraDataInterface& Object, const FString& Mode, const FString& Emitter, const FString& Grid)
{
	FProperty* Property = nullptr;
	if (auto* Reader = Cast<UNiagaraDataInterfaceParticleRead>(&Object))
	{
		const bool bSelf = Mode == TEXT("Self");
		Reader->EmitterBinding.BindingMode = bSelf ? ENiagaraDataInterfaceEmitterBindingMode::Self : ENiagaraDataInterfaceEmitterBindingMode::Other;
		Reader->EmitterBinding.EmitterName = bSelf ? NAME_None : FName(*Emitter);
		Property = FindFProperty<FProperty>(Reader->GetClass(), GET_MEMBER_NAME_CHECKED(UNiagaraDataInterfaceParticleRead, EmitterBinding));
	}
	else if (auto* GridReader = Cast<UNiagaraDataInterfaceGrid3DCollectionReader>(&Object))
	{
		GridReader->EmitterName = Emitter;
		GridReader->DIName = Grid;
		Property = FindFProperty<FProperty>(GridReader->GetClass(), GET_MEMBER_NAME_CHECKED(UNiagaraDataInterfaceGrid3DCollectionReader, DIName));
	}
	FPropertyChangedEvent Event(Property, EPropertyChangeType::ValueSet);
	Object.PostEditChangeProperty(Event);
}
} // namespace

bool FVFXForgeNiagaraAdvancedStructureOperations::AddEventHandler(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	FEmitterTarget Target;
	bool bSave = false;
	FString SourceEmitter;
	FString SourceEvent;
	FString ExecutionMode;
	int32 SpawnMin = 0;
	int32 SpawnMax = 0;
	int32 MaxEvents = 64;
	if (!ResolveEmitter(Input, Target, OutResult)
		|| !ReadSaveFlag(Input, bSave, OutResult)
		|| !ReadRequiredString(Input, TEXT("source_emitter"), SourceEmitter, OutResult)
		|| !ReadRequiredString(Input, TEXT("source_event"), SourceEvent, OutResult)
		|| !ReadRequiredString(Input, TEXT("execution_mode"), ExecutionMode, OutResult)
		|| !ReadOptionalWholeNumber(Input, TEXT("spawn_min"), 0, 0, 1000000, SpawnMin, OutResult)
		|| !ReadOptionalWholeNumber(Input, TEXT("spawn_max"), 0, 0, 1000000, SpawnMax, OutResult)
		|| !ReadOptionalWholeNumber(Input, TEXT("max_events_per_frame"), 64, 1, 1000000, MaxEvents, OutResult))
	{
		return false;
	}

	EScriptExecutionMode Mode;
	if (NamesEqual(ExecutionMode, TEXT("EveryParticle")))
	{
		Mode = EScriptExecutionMode::EveryParticle;
		if (SpawnMin != 0 || SpawnMax != 0)
		{
			OutResult = AdvancedError(TEXT("INVALID_ARGUMENT"), TEXT("spawn_min/spawn_max must be zero for EveryParticle mode."));
			return false;
		}
	}
	else if (NamesEqual(ExecutionMode, TEXT("SpawnedParticles")))
	{
		Mode = EScriptExecutionMode::SpawnedParticles;
		if (SpawnMax < 1 || SpawnMin > SpawnMax)
		{
			OutResult = AdvancedError(TEXT("INVALID_ARGUMENT"), TEXT("SpawnedParticles requires 0 <= spawn_min <= spawn_max and spawn_max >= 1."));
			return false;
		}
	}
	else
	{
		OutResult = AdvancedError(TEXT("INVALID_ARGUMENT"), TEXT("execution_mode must be EveryParticle or SpawnedParticles."));
		return false;
	}

	FGuid SourceEmitterId;
	if (!NamesEqual(SourceEmitter, TEXT("self")))
	{
		bool bFound = false;
		for (const FNiagaraEmitterHandle& Handle : Target.System->GetEmitterHandles())
		{
			const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
			const FString UniqueName = Instance.Emitter ? Instance.Emitter->GetUniqueEmitterName() : FString();
			if (NamesEqual(SourceEmitter, Handle.GetName().ToString())
				|| (!UniqueName.IsEmpty() && NamesEqual(SourceEmitter, UniqueName)))
			{
				SourceEmitterId = Handle.GetId();
				bFound = true;
				break;
			}
		}
		if (!bFound)
		{
			OutResult = AdvancedError(TEXT("SOURCE_EMITTER_NOT_FOUND"), FString::Printf(TEXT("No source emitter named %s exists in the System."), *SourceEmitter));
			return false;
		}
	}

	const FGuid UsageId = FGuid::NewGuid();
	FNiagaraSystemUpdateContext UpdateContext(Target.System, true, true);
	const FScopedTransaction Transaction(LOCTEXT("AddEventHandler", "Forge: Add Niagara Event Handler"));
	Target.System->Modify();
	Target.Emitter->Modify();
	Target.Graph->Modify();

	UNiagaraNodeOutput* Output = AddEmptyStageOutput(Target, ENiagaraScriptUsage::ParticleEventScript, UsageId, OutResult);
	UNiagaraScript* Script = Output ? CreateStageScript(Target, ENiagaraScriptUsage::ParticleEventScript, UsageId) : nullptr;
	if (!Output || !Script)
	{
		if (GEditor) GEditor->CancelTransaction(0);
		if (!OutResult.IsValid()) OutResult = AdvancedError(TEXT("STAGE_GRAPH_CREATE_FAILED"), TEXT("Could not create the event handler script."));
		return false;
	}

	FNiagaraEventScriptProperties Properties;
	Properties.Script = Script;
	Properties.SourceEmitterID = SourceEmitterId;
	Properties.SourceEventName = FName(*SourceEvent);
	Properties.ExecutionMode = Mode;
	Properties.MinSpawnNumber = static_cast<uint32>(SpawnMin);
	Properties.SpawnNumber = static_cast<uint32>(SpawnMax);
	Properties.bRandomSpawnNumber = Mode == EScriptExecutionMode::SpawnedParticles && SpawnMin != SpawnMax;
	Properties.MaxEventsPerFrame = static_cast<uint32>(MaxEvents);
	Target.Emitter->AddEventHandler(Properties, Target.Version);

	if (!CompileAndMaybeSave(Target, bSave, TEXT("event handler"), OutResult))
	{
		return false;
	}
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("emitter_name"), Target.DisplayName);
	OutResult->SetNumberField(TEXT("event_handler_index"), Target.Data->GetEventHandlers().Num() - 1);
	OutResult->SetStringField(TEXT("usage_id"), UsageId.ToString());
	OutResult->SetStringField(TEXT("source_emitter"), SourceEmitter);
	OutResult->SetStringField(TEXT("source_event"), SourceEvent);
	OutResult->SetStringField(TEXT("execution_mode"), ExecutionMode);
	OutResult->SetBoolField(TEXT("saved"), bSave);
	return true;
}

bool FVFXForgeNiagaraAdvancedStructureOperations::RemoveEventHandler(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	FEmitterTarget Target;
	bool bSave = false;
	int32 Index = INDEX_NONE;
	FGuid ExpectedUsageId;
	if (!ResolveEmitter(Input, Target, OutResult)
		|| !ReadSaveFlag(Input, bSave, OutResult)
		|| !ReadWholeNumber(Input, TEXT("event_handler_index"), 0, MAX_int32, Index, OutResult)
		|| !ParseGuidField(Input, TEXT("expected_usage_id"), ExpectedUsageId, OutResult))
	{
		return false;
	}
	const FNiagaraEventScriptProperties* Event = FindEventAt(Target, Index, OutResult);
	if (!Event)
	{
		return false;
	}
	if (Event->Script->GetUsageId() != ExpectedUsageId)
	{
		OutResult = AdvancedError(TEXT("STALE_PRECONDITION"), TEXT("The event handler at that index no longer matches expected_usage_id; inspect again before editing."));
		return false;
	}

	const FScopedTransaction Transaction(LOCTEXT("RemoveEventHandler", "Forge: Remove Niagara Event Handler"));
	Target.System->Modify();
	Target.Emitter->Modify();
	Target.Graph->Modify();
	if (!RemoveStageGraph(*Target.Graph, ENiagaraScriptUsage::ParticleEventScript, ExpectedUsageId))
	{
		if (GEditor) GEditor->CancelTransaction(0);
		OutResult = AdvancedError(TEXT("STAGE_GRAPH_UNAVAILABLE"), TEXT("The event handler has no matching graph output; no change was made."));
		return false;
	}
	Target.Emitter->RemoveEventHandlerByUsageId(ExpectedUsageId, Target.Version);
	if (!CompileAndMaybeSave(Target, bSave, TEXT("event handler removal"), OutResult))
	{
		return false;
	}
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetNumberField(TEXT("removed_index"), Index);
	OutResult->SetStringField(TEXT("removed_usage_id"), ExpectedUsageId.ToString());
	OutResult->SetBoolField(TEXT("saved"), bSave);
	return true;
}

bool FVFXForgeNiagaraAdvancedStructureOperations::AddSimulationStage(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	FEmitterTarget Target;
	bool bSave = false;
	FString StageName;
	FString IterationSource;
	FString ExecuteBehavior;
	int32 Iterations = 1;
	if (!ResolveEmitter(Input, Target, OutResult)
		|| !ReadSaveFlag(Input, bSave, OutResult)
		|| !ReadRequiredString(Input, TEXT("stage_name"), StageName, OutResult)
		|| !ReadRequiredString(Input, TEXT("iteration_source"), IterationSource, OutResult)
		|| !ReadRequiredString(Input, TEXT("execute_behavior"), ExecuteBehavior, OutResult)
		|| !ReadWholeNumber(Input, TEXT("num_iterations"), 1, 1024, Iterations, OutResult))
	{
		return false;
	}
	if (!FName::IsValidXName(StageName, FString(INVALID_OBJECTNAME_CHARACTERS)))
	{
		OutResult = AdvancedError(TEXT("INVALID_ARGUMENT"), TEXT("stage_name is not a valid Unreal object-style name."));
		return false;
	}
	for (const UNiagaraSimulationStageBase* Existing : Target.Data->GetSimulationStages())
	{
		if (Existing && NamesEqual(Existing->SimulationStageName.ToString(), StageName))
		{
			OutResult = AdvancedError(TEXT("SIMULATION_STAGE_ALREADY_EXISTS"), TEXT("A simulation stage with that name already exists on the emitter."));
			return false;
		}
	}
	if (Target.Data->SimTarget != ENiagaraSimTarget::GPUComputeSim)
	{
		OutResult = AdvancedError(TEXT("GPU_SIM_REQUIRED"), TEXT("Niagara Simulation Stages require the target emitter to use GPUComputeSim."));
		return false;
	}

	ENiagaraIterationSource ParsedIteration;
	if (NamesEqual(IterationSource, TEXT("Particles"))) ParsedIteration = ENiagaraIterationSource::Particles;
	else if (NamesEqual(IterationSource, TEXT("DataInterface"))) ParsedIteration = ENiagaraIterationSource::DataInterface;
	else
	{
		OutResult = AdvancedError(TEXT("INVALID_ARGUMENT"), TEXT("iteration_source must be Particles or DataInterface."));
		return false;
	}
	ENiagaraSimStageExecuteBehavior ParsedBehavior;
	if (NamesEqual(ExecuteBehavior, TEXT("Always"))) ParsedBehavior = ENiagaraSimStageExecuteBehavior::Always;
	else if (NamesEqual(ExecuteBehavior, TEXT("OnSimulationReset"))) ParsedBehavior = ENiagaraSimStageExecuteBehavior::OnSimulationReset;
	else if (NamesEqual(ExecuteBehavior, TEXT("NotOnSimulationReset"))) ParsedBehavior = ENiagaraSimStageExecuteBehavior::NotOnSimulationReset;
	else
	{
		OutResult = AdvancedError(TEXT("INVALID_ARGUMENT"), TEXT("execute_behavior must be Always, OnSimulationReset or NotOnSimulationReset."));
		return false;
	}

	FNiagaraVariable DataInterfaceVariable;
	if (ParsedIteration == ENiagaraIterationSource::DataInterface)
	{
		FString ParameterName;
		FString ClassPath;
		if (!ReadRequiredString(Input, TEXT("data_interface_parameter"), ParameterName, OutResult)
			|| !ReadRequiredString(Input, TEXT("data_interface_class"), ClassPath, OutResult))
		{
			return false;
		}
		UClass* InterfaceClass = LoadObject<UClass>(nullptr, *ClassPath);
		if (!InterfaceClass || !InterfaceClass->IsChildOf(UNiagaraDataInterfaceRWBase::StaticClass()))
		{
			OutResult = AdvancedError(TEXT("DATA_INTERFACE_NOT_ALLOWED"), TEXT("data_interface_class must resolve to a UNiagaraDataInterfaceRWBase subclass."));
			return false;
		}
		DataInterfaceVariable = FNiagaraVariable(FNiagaraTypeDefinition(InterfaceClass), FName(*ParameterName));
		bool bVariableExists = false;
		for (const UEdGraphNode* GraphNode : Target.Graph->Nodes)
		{
			const UNiagaraNodeInput* InputNode = Cast<UNiagaraNodeInput>(GraphNode);
			if (InputNode && InputNode->Input == DataInterfaceVariable)
			{
				bVariableExists = true;
				break;
			}
		}
		if (!bVariableExists)
		{
			OutResult = AdvancedError(TEXT("DATA_INTERFACE_PARAMETER_NOT_FOUND"), TEXT("The exact data-interface variable does not exist in the emitter graph."));
			return false;
		}
	}

	const FGuid UsageId = FGuid::NewGuid();
	const FScopedTransaction Transaction(LOCTEXT("AddSimulationStage", "Forge: Add Niagara Simulation Stage"));
	Target.System->Modify();
	Target.Emitter->Modify();
	Target.Graph->Modify();
	UNiagaraNodeOutput* Output = AddEmptyStageOutput(Target, ENiagaraScriptUsage::ParticleSimulationStageScript, UsageId, OutResult);
	UNiagaraScript* Script = Output ? CreateStageScript(Target, ENiagaraScriptUsage::ParticleSimulationStageScript, UsageId) : nullptr;
	UNiagaraSimulationStageGeneric* Stage = Script
		? NewObject<UNiagaraSimulationStageGeneric>(Target.Emitter, NAME_None, RF_Transactional)
		: nullptr;
	if (!Output || !Script || !Stage)
	{
		if (GEditor) GEditor->CancelTransaction(0);
		if (!OutResult.IsValid()) OutResult = AdvancedError(TEXT("STAGE_GRAPH_CREATE_FAILED"), TEXT("Could not create the simulation stage objects."));
		return false;
	}
	Stage->Script = Script;
	Stage->SimulationStageName = FName(*StageName);
	Stage->IterationSource = ParsedIteration;
	Stage->ExecuteBehavior = ParsedBehavior;
	Stage->NumIterations.SetDefaultParameter(FNiagaraTypeDefinition::GetIntDef(), Iterations);
	if (ParsedIteration == ENiagaraIterationSource::DataInterface)
	{
		Stage->DataInterface = FNiagaraVariableDataInterfaceBinding(DataInterfaceVariable);
	}
	Target.Emitter->AddSimulationStage(Stage, Target.Version);

	if (!CompileAndMaybeSave(Target, bSave, TEXT("simulation stage"), OutResult))
	{
		return false;
	}
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("emitter_name"), Target.DisplayName);
	OutResult->SetNumberField(TEXT("simulation_stage_index"), Target.Data->GetSimulationStages().Num() - 1);
	OutResult->SetStringField(TEXT("stage_name"), StageName);
	OutResult->SetStringField(TEXT("usage_id"), UsageId.ToString());
	OutResult->SetStringField(TEXT("iteration_source"), IterationSource);
	OutResult->SetNumberField(TEXT("num_iterations"), Iterations);
	OutResult->SetStringField(TEXT("execute_behavior"), ExecuteBehavior);
	OutResult->SetBoolField(TEXT("saved"), bSave);
	return true;
}

bool FVFXForgeNiagaraAdvancedStructureOperations::RemoveSimulationStage(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	FEmitterTarget Target;
	bool bSave = false;
	int32 Index = INDEX_NONE;
	FString ExpectedName;
	FGuid ExpectedUsageId;
	if (!ResolveEmitter(Input, Target, OutResult, true, true)
		|| !ReadSaveFlag(Input, bSave, OutResult)
		|| !ReadWholeNumber(Input, TEXT("simulation_stage_index"), 0, MAX_int32, Index, OutResult)
		|| !ReadRequiredString(Input, TEXT("expected_stage_name"), ExpectedName, OutResult)
		|| !ParseGuidField(Input, TEXT("expected_usage_id"), ExpectedUsageId, OutResult))
	{
		return false;
	}
	if (!Target.Version.IsValid() && Target.Emitter->GetOuter() != Target.System)
	{
		OutResult = AdvancedError(TEXT("EMITTER_NOT_OWNED"), TEXT("Unversioned emitter must belong to the target system."));
		return false;
	}
	UNiagaraSimulationStageBase* Stage = FindStageAt(Target, Index, OutResult);
	if (!Stage || !StagePreconditionMatches(*Stage, ExpectedName, ExpectedUsageId, OutResult))
	{
		return false;
	}

	const FScopedTransaction Transaction(LOCTEXT("RemoveSimulationStage", "Forge: Remove Niagara Simulation Stage"));
	Target.System->Modify();
	Target.Emitter->Modify();
	Target.Graph->Modify();
	if (!RemoveStageGraph(*Target.Graph, ENiagaraScriptUsage::ParticleSimulationStageScript, ExpectedUsageId))
	{
		if (GEditor) GEditor->CancelTransaction(0);
		OutResult = AdvancedError(TEXT("STAGE_GRAPH_UNAVAILABLE"), TEXT("The simulation stage has no matching graph output; no change was made."));
		return false;
	}
	Target.Emitter->RemoveSimulationStage(Stage, Target.Version);
	if (!CompileAndMaybeSave(Target, bSave, TEXT("simulation stage removal"), OutResult))
	{
		return false;
	}
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetNumberField(TEXT("removed_index"), Index);
	OutResult->SetStringField(TEXT("removed_usage_id"), ExpectedUsageId.ToString());
	OutResult->SetBoolField(TEXT("saved"), bSave);
	return true;
}

bool FVFXForgeNiagaraAdvancedStructureOperations::MoveSimulationStage(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	FEmitterTarget Target;
	bool bSave = false;
	int32 Index = INDEX_NONE;
	int32 TargetIndex = INDEX_NONE;
	FString ExpectedName;
	FGuid ExpectedUsageId;
	if (!ResolveEmitter(Input, Target, OutResult)
		|| !ReadSaveFlag(Input, bSave, OutResult)
		|| !ReadWholeNumber(Input, TEXT("simulation_stage_index"), 0, MAX_int32, Index, OutResult)
		|| !ReadWholeNumber(Input, TEXT("target_index"), 0, MAX_int32, TargetIndex, OutResult)
		|| !ReadRequiredString(Input, TEXT("expected_stage_name"), ExpectedName, OutResult)
		|| !ParseGuidField(Input, TEXT("expected_usage_id"), ExpectedUsageId, OutResult))
	{
		return false;
	}
	UNiagaraSimulationStageBase* Stage = FindStageAt(Target, Index, OutResult);
	if (!Stage || !StagePreconditionMatches(*Stage, ExpectedName, ExpectedUsageId, OutResult))
	{
		return false;
	}
	if (!Target.Data->GetSimulationStages().IsValidIndex(TargetIndex))
	{
		OutResult = AdvancedError(TEXT("INVALID_ARGUMENT"), TEXT("target_index must identify a current simulation-stage slot."));
		return false;
	}
	if (Index == TargetIndex)
	{
		OutResult = MakeShared<FJsonObject>();
		OutResult->SetBoolField(TEXT("success"), true);
		OutResult->SetBoolField(TEXT("changed"), false);
		OutResult->SetNumberField(TEXT("simulation_stage_index"), Index);
		return true;
	}

	const FScopedTransaction Transaction(LOCTEXT("MoveSimulationStage", "Forge: Move Niagara Simulation Stage"));
	Target.System->Modify();
	Target.Emitter->Modify();
	Target.Emitter->MoveSimulationStageToIndex(Stage, TargetIndex, Target.Version);
	if (!CompileAndMaybeSave(Target, bSave, TEXT("simulation stage order"), OutResult))
	{
		return false;
	}
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetBoolField(TEXT("changed"), true);
	OutResult->SetNumberField(TEXT("old_index"), Index);
	OutResult->SetNumberField(TEXT("new_index"), TargetIndex);
	OutResult->SetStringField(TEXT("usage_id"), ExpectedUsageId.ToString());
	OutResult->SetBoolField(TEXT("saved"), bSave);
	return true;
}

bool FVFXForgeNiagaraAdvancedStructureOperations::SetSimulationStageEnabled(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	FEmitterTarget Target;
	bool bSave = false;
	bool bExpectedEnabled = false;
	bool bEnabled = false;
	int32 Index = INDEX_NONE;
	FString ExpectedName;
	FGuid ExpectedHandleId;
	FGuid ExpectedVersion;
	FGuid ExpectedUsageId;
	if (!ReadSaveFlag(Input, bSave, OutResult)
		|| !ReadWholeNumber(Input, TEXT("simulation_stage_index"), 0, MAX_int32, Index, OutResult)
		|| !ReadRequiredString(Input, TEXT("expected_stage_name"), ExpectedName, OutResult)
		|| !ParseGuidField(Input, TEXT("expected_usage_id"), ExpectedUsageId, OutResult)
		|| !ParseGuidField(Input, TEXT("emitter_handle_id"), ExpectedHandleId, OutResult)
		|| !ParseGuidField(Input, TEXT("emitter_version"), ExpectedVersion, OutResult, true))
	{
		return false;
	}
	if (!Input->TryGetBoolField(TEXT("expected_enabled"), bExpectedEnabled)
		|| !Input->TryGetBoolField(TEXT("enabled"), bEnabled))
	{
		OutResult = AdvancedError(TEXT("INVALID_ARGUMENT"), TEXT("expected_enabled and enabled must be booleans."));
		return false;
	}
	if (!ResolveEmitter(Input, Target, OutResult, true, true)
		|| !VFXForgeNiagaraModuleTarget::CheckSystemEditorClosed(*Target.System, OutResult))
	{
		return false;
	}
	if (Target.HandleId != ExpectedHandleId || Target.Version != ExpectedVersion)
	{
		OutResult = AdvancedError(TEXT("STALE_PRECONDITION"), TEXT("The emitter handle or version has changed."));
		return false;
	}
	UNiagaraSimulationStageBase* Stage = FindStageAt(Target, Index, OutResult);
	if (!Stage || !StagePreconditionMatches(*Stage, ExpectedName, ExpectedUsageId, OutResult))
	{
		return false;
	}
	if (Stage->bEnabled != bExpectedEnabled)
	{
		OutResult = AdvancedError(TEXT("STALE_PRECONDITION"), TEXT("The current stage enabled state has changed."));
		return false;
	}
	const bool bChanged = bExpectedEnabled != bEnabled;
	if (bChanged)
	{
		UNiagaraNodeOutput* Output = Target.Graph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleSimulationStageScript, ExpectedUsageId);
		if (Target.Data->SimTarget != ENiagaraSimTarget::GPUComputeSim || Stage->GetOuter() != Target.Emitter
			|| Stage->GetTypedOuter<UNiagaraSystem>() != Target.System || !Output)
		{
			OutResult = AdvancedError(TEXT("STAGE_NOT_EDITABLE"), TEXT("This operation requires a locally owned GPU simulation stage with its graph output."));
			return false;
		}
		if (!CheckScopedWrite(Target, bSave, OutResult))
		{
			return false;
		}
		const bool bWasDirty = Target.Package->IsDirty();
		FScopedTransaction Transaction(LOCTEXT("SetSimulationStageEnabled", "Forge: Set Niagara Simulation Stage Enabled"));
		Stage->Modify();
		Stage->SetEnabled(bEnabled);
		auto Verify = [&]() { return Stage->bEnabled == bEnabled; };
		auto Restore = [&]()
		{
			Stage->SetEnabled(bExpectedEnabled);
			Transaction.Cancel();
			return Stage->bEnabled == bExpectedEnabled;
		};
		if (!FinishScopedEdit(Target, bSave, bWasDirty, Verify, Restore, OutResult))
		{
			return false;
		}
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetBoolField(TEXT("changed"), bChanged);
	OutResult->SetBoolField(TEXT("saved"), bChanged && bSave);
	OutResult->SetNumberField(TEXT("simulation_stage_index"), Index);
	OutResult->SetStringField(TEXT("stage_name"), ExpectedName);
	OutResult->SetStringField(TEXT("usage_id"), ExpectedUsageId.ToString());
	OutResult->SetBoolField(TEXT("previous_enabled"), bExpectedEnabled);
	OutResult->SetBoolField(TEXT("inherited_stage"), IsInheritedStage(Target, ExpectedUsageId));
	OutResult->SetBoolField(TEXT("enabled"), Stage->bEnabled != 0);
	return true;
}

bool FVFXForgeNiagaraAdvancedStructureOperations::GetDataInterfaceBinding(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	FBindingTarget Target;
	if (!ResolveBindingTarget(Input, Target, OutResult))
	{
		return false;
	}
	OutResult = DescribeBinding(Target, ReadBindingSource(Target));
	return true;
}

bool FVFXForgeNiagaraAdvancedStructureOperations::SetDataInterfaceBinding(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	FBindingTarget Target;
	FString ExpectedRevision;
	bool bSave = false;
	if (!ReadRequiredString(Input, TEXT("expected_revision"), ExpectedRevision, OutResult)
		|| !ReadSaveFlag(Input, bSave, OutResult)
		|| !ResolveBindingTarget(Input, Target, OutResult, /*bRequireWritable=*/true)
		|| !VFXForgeNiagaraModuleTarget::CheckSystemEditorClosed(*Target.Emitter.System, OutResult))
	{
		return false;
	}
	const FBindingSource Before = ReadBindingSource(Target);
	const TSharedRef<FJsonObject> Snapshot = DescribeBinding(Target, Before);
	if (Snapshot->GetStringField(TEXT("revision")) != ExpectedRevision)
	{
		OutResult = AdvancedError(TEXT("STALE_PRECONDITION"), TEXT("The input definition or binding has changed. Read it again before setting it."));
		return false;
	}
	if (Target.Emitter.Graph->GetTypedOuter<UNiagaraEmitter>() != Target.Emitter.Emitter
		|| IsInheritedBindingModule(Target))
	{
		OutResult = AdvancedError(TEXT("TARGET_NOT_EDITABLE"), TEXT("A locally owned stack module is required."));
		return false;
	}
	const FString OwnerName = Target.Emitter.Emitter->GetUniqueEmitterName();
	const FNiagaraEmitterHandle* Owner = ResolveGpuSource(Target.Emitter, OwnerName);
	if (!Owner || Owner->GetId() != Target.Emitter.HandleId)
	{
		OutResult = AdvancedError(TEXT("INVALID_GPU_EMITTER"), TEXT("The target must be an enabled GPU emitter."));
		return false;
	}

	const UClass* Class = Target.Input.GetType().GetClass();
	FString Mode, SourceName, GridName, Parameter;
	const FNiagaraEmitterHandle* SourceEmitter = nullptr;
	const bool bShared = Class == UNiagaraDataInterfaceNeighborGrid3D::StaticClass();
	if (Class == UNiagaraDataInterfaceParticleRead::StaticClass())
	{
		if (!ReadRequiredString(Input, TEXT("binding_mode"), Mode, OutResult))
		{
			return false;
		}
		if (Mode == TEXT("Self") && !Input->HasField(TEXT("source_emitter")))
		{
			SourceEmitter = Owner;
		}
		else if (Mode == TEXT("Other") && ReadRequiredString(Input, TEXT("source_emitter"), SourceName, OutResult))
		{
			SourceEmitter = ResolveGpuSource(Target.Emitter, SourceName);
		}
		if (!SourceEmitter || (Mode == TEXT("Other") && SourceEmitter == Owner))
		{
			OutResult = AdvancedError(TEXT("INVALID_GPU_SOURCE"), TEXT("Use Self without a source_emitter or Other with a different enabled GPU emitter's exact unique name."));
			return false;
		}
		if (!CheckParticleAttributes(Input, *SourceEmitter, OutResult))
		{
			return false;
		}
	}
	else if (Class == UNiagaraDataInterfaceGrid3DCollectionReader::StaticClass())
	{
		if (!ReadRequiredString(Input, TEXT("source_emitter"), SourceName, OutResult)
			|| !ReadRequiredString(Input, TEXT("grid_name"), GridName, OutResult))
		{
			return false;
		}
		SourceEmitter = ResolveGpuSource(Target.Emitter, SourceName);
		if (!SourceEmitter || GridName.StartsWith(TEXT("Emitter."), ESearchCase::IgnoreCase)
			|| !FindCompiledSharedGrid(Target.Emitter, *SourceEmitter, TEXT("Emitter.") + GridName, UNiagaraDataInterfaceGrid3DCollection::StaticClass()))
		{
			OutResult = AdvancedError(TEXT("GRID_SOURCE_NOT_FOUND"), TEXT("No unique compiled Grid3DCollection proxy matches Emitter.<grid_name> on the named GPU emitter."));
			return false;
		}
	}
	else
	{
		if (!ReadRequiredString(Input, TEXT("parameter_name"), Parameter, OutResult))
		{
			return false;
		}
		if (!Parameter.StartsWith(TEXT("Emitter."), ESearchCase::CaseSensitive)
			|| !FindCompiledSharedGrid(Target.Emitter, *Owner, Parameter, Class))
		{
			OutResult = AdvancedError(TEXT("GRID_SOURCE_NOT_FOUND"), TEXT("A shared NeighborGrid3D must resolve to one compiled, typed Emitter parameter on the owning GPU emitter."));
			return false;
		}
	}

	auto Matches = [&](const FBindingSource& Source)
	{
		if (bShared)
		{
			return Source.Kind == TEXT("linked_parameter") && Source.Parameter.Equals(Parameter, ESearchCase::CaseSensitive);
		}
		if (Source.Kind != TEXT("local_override"))
		{
			return false;
		}
		if (const auto* Reader = Cast<UNiagaraDataInterfaceParticleRead>(Source.Object))
		{
			const bool bSelf = Mode == TEXT("Self");
			const auto& Binding = Reader->EmitterBinding;
			return Binding.BindingMode == (bSelf ? ENiagaraDataInterfaceEmitterBindingMode::Self : ENiagaraDataInterfaceEmitterBindingMode::Other)
				&& Binding.EmitterName == (bSelf ? NAME_None : FName(*SourceName));
		}
		const auto* Reader = Cast<UNiagaraDataInterfaceGrid3DCollectionReader>(Source.Object);
		return Reader && Reader->EmitterName == SourceName && Reader->DIName == GridName;
	};
	const bool bChanged = !Matches(Before);
	if (bChanged)
	{
		if (!CheckScopedWrite(Target.Emitter, bSave, OutResult))
		{
			return false;
		}
		UEdGraphNode* ReplaceNode = nullptr;
		if (Before.Override && (bShared || Before.Kind != TEXT("local_override")))
		{
			ReplaceNode = FindExclusiveBindingNode(Target, Before);
			if (!ReplaceNode || !bShared)
			{
				OutResult = AdvancedError(TEXT("UNSUPPORTED_INPUT_SOURCE"), TEXT("This override is shared, indirect, or unsupported for the requested binding."));
				return false;
			}
		}
		const bool bWasDirty = Target.Emitter.Package->IsDirty();
		TUniquePtr<FScopedTransaction> Transaction = MakeUnique<FScopedTransaction>(LOCTEXT("SetDataInterfaceBinding", "Forge: Set Niagara Data Interface Binding"));
		if (!Transaction->IsOutstanding())
		{
			OutResult = AdvancedError(TEXT("TRANSACTION_UNAVAILABLE"), TEXT("Could not open a Niagara binding transaction."));
			return false;
		}
		Target.Emitter.System->Modify();
		Target.Emitter.Graph->Modify();
		Target.Module->Modify();

		UEdGraphPin& Pin = FNiagaraStackGraphUtilities::GetOrCreateStackFunctionInputOverridePin(
			*Target.Module, Target.Aliased, Target.Input.GetType(),
			VFXForgeNiagaraModuleTarget::FindInputScriptVariableId(*Target.Module, Target.Input), FGuid());
		Pin.GetOwningNode()->Modify();
		if (ReplaceNode)
		{
			ReplaceNode->Modify();
			Pin.BreakAllPinLinks();
			Target.Emitter.Graph->RemoveNode(ReplaceNode);
		}
		bool bApplied = true;
		if (bShared)
		{
			const FNiagaraVariableBase Linked(Target.Input.GetType(), FName(*Parameter));
			TSet<FNiagaraVariableBase> Known;
			Known.Add(Linked);
			FNiagaraStackGraphUtilities::SetLinkedParameterValueForFunctionInput(Pin, Linked, Known, ENiagaraDefaultMode::FailIfPreviouslyNotSet, FGuid());
		}
		else
		{
			UNiagaraDataInterface* Object = Before.Kind == TEXT("local_override") ? Before.Object : nullptr;
			if (!Object)
			{
				FNiagaraStackGraphUtilities::SetDataInterfaceValueForFunctionInput(
					Pin, Target.Input.GetType().GetClass(), Target.Input.GetName().ToString(), Object, FGuid());
				bApplied = Object && (!Before.Object || Before.Object->CopyTo(Object));
			}
			if (bApplied)
			{
				Object->Modify();
				WriteReaderBinding(*Object, Mode, SourceName, GridName);
			}
		}
		Target.Module->MarkNodeRequiresSynchronization(TEXT("Forge changed an emitter data interface binding"), true);
		auto Verify = [&]() { return bApplied && Matches(ReadBindingSource(Target)); };
		auto Restore = [&]()
		{
			Transaction.Reset();
			if (!GEditor->UndoTransaction())
			{
				return false;
			}
			const auto Restored = DescribeBinding(Target, ReadBindingSource(Target));
			for (const TCHAR* Field : { TEXT("source_kind"), TEXT("parameter_name"), TEXT("binding_mode"), TEXT("source_emitter"), TEXT("grid_name") })
			{
				if (Restored->GetStringField(Field) != Snapshot->GetStringField(Field))
				{
					return false;
				}
			}
			return true;
		};
		if (!FinishScopedEdit(Target.Emitter, bSave, bWasDirty, Verify, Restore, OutResult))
		{
			return false;
		}
	}
	OutResult = DescribeBinding(Target, ReadBindingSource(Target));
	OutResult->SetBoolField(TEXT("changed"), bChanged);
	OutResult->SetBoolField(TEXT("saved"), bChanged && bSave);
	OutResult->SetStringField(TEXT("resolved_source_emitter"), SourceEmitter ? SourceEmitter->GetUniqueInstanceName() : OwnerName);
	return true;
}

#undef LOCTEXT_NAMESPACE
