#include "VFXForgeNiagaraStackAccess.h"

#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_Niagara.h"
#include "NiagaraDataInterface.h"
#include "NiagaraEmitter.h"
#include "NiagaraGraph.h"
#include "NiagaraNode.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraScript.h"
#include "NiagaraScriptSource.h"
#include "NiagaraSimulationStageBase.h"
#include "NiagaraTypes.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"

namespace VFXForgeNiagaraStackAccess
{
const UEdGraphPin* FindParameterMapInputPin(const UNiagaraNode& Node)
{
	TArray<UEdGraphPin*> InputPins;
	Node.GetInputPins(InputPins);
	for (const UEdGraphPin* Pin : InputPins)
	{
		if (!Pin)
		{
			continue;
		}
		if (UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == FNiagaraTypeDefinition::GetParameterMapDef())
		{
			return Pin;
		}
	}
	return nullptr;
}

TArray<UNiagaraNodeFunctionCall*> ReadOrderedModuleNodes(UNiagaraNodeOutput& OutputNode)
{
	TArray<UNiagaraNodeFunctionCall*> ModuleNodes;
	const UNiagaraNode* PreviousNode = &OutputNode;
	while (PreviousNode)
	{
		const UEdGraphPin* InputPin = FindParameterMapInputPin(*PreviousNode);
		if (!InputPin || InputPin->LinkedTo.Num() != 1 || !InputPin->LinkedTo[0])
		{
			break;
		}

		UNiagaraNode* CurrentNode = Cast<UNiagaraNode>(InputPin->LinkedTo[0]->GetOwningNode());
		if (UNiagaraNodeFunctionCall* ModuleNode = Cast<UNiagaraNodeFunctionCall>(CurrentNode))
		{
			ModuleNodes.Insert(ModuleNode, 0);
		}
		PreviousNode = CurrentNode;
	}
	return ModuleNodes;
}

UNiagaraGraph* GetGraphForSource(UNiagaraScriptSourceBase* SourceBase)
{
	UNiagaraScriptSource* Source = Cast<UNiagaraScriptSource>(SourceBase);
	return Source ? Source->NodeGraph : nullptr;
}

TArray<FStageRequest> BuildEmitterStages(const FVersionedNiagaraEmitterData& EmitterData)
{
	TArray<FStageRequest> Stages =
	{
		{ TEXT("EmitterSpawn"), ENiagaraScriptUsage::EmitterSpawnScript, FGuid() },
		{ TEXT("EmitterUpdate"), ENiagaraScriptUsage::EmitterUpdateScript, FGuid() },
		{ TEXT("ParticleSpawn"), ENiagaraScriptUsage::ParticleSpawnScript, FGuid() },
		{ TEXT("ParticleUpdate"), ENiagaraScriptUsage::ParticleUpdateScript, FGuid() },
	};

	for (const FNiagaraEventScriptProperties& EventHandler : EmitterData.GetEventHandlers())
	{
		if (EventHandler.Script)
		{
			Stages.Add({
				FString::Printf(TEXT("ParticleEvent[%s]"), *EventHandler.Script->GetUsageId().ToString()),
				ENiagaraScriptUsage::ParticleEventScript,
				EventHandler.Script->GetUsageId() });
		}
	}

	for (const UNiagaraSimulationStageBase* SimulationStage : EmitterData.GetSimulationStages())
	{
		if (SimulationStage && SimulationStage->Script)
		{
			Stages.Add({
				FString::Printf(TEXT("SimulationStage[%s]"), *SimulationStage->SimulationStageName.ToString()),
				ENiagaraScriptUsage::ParticleSimulationStageScript,
				SimulationStage->Script->GetUsageId() });
		}
	}

	return Stages;
}

UEdGraphPin* FindStackFunctionInputOverridePin(
	const UNiagaraNodeFunctionCall& ModuleNode,
	const FName AliasedHandleName)
{
	const UEdGraphPin* MapInputPin = FindParameterMapInputPin(ModuleNode);
	if (!MapInputPin || MapInputPin->LinkedTo.Num() != 1 || !MapInputPin->LinkedTo[0])
	{
		return nullptr;
	}

	UEdGraphNode* UpstreamNode = MapInputPin->LinkedTo[0]->GetOwningNode();
	if (!UpstreamNode || UpstreamNode->IsA<UNiagaraNodeFunctionCall>())
	{
		// Another module sits directly upstream, so this module has no override node of its own.
		return nullptr;
	}

	for (UEdGraphPin* Pin : UpstreamNode->Pins)
	{
		if (Pin && Pin->Direction == EGPD_Input && Pin->PinName == AliasedHandleName)
		{
			return Pin;
		}
	}
	return nullptr;
}

UEdGraphPin* FindStaticSwitchInputPin(
	const UNiagaraNodeFunctionCall& ModuleNode,
	const FNiagaraVariable& InputVariable,
	FCompileConstantResolver& ConstantResolver)
{
	TArray<UEdGraphPin*> Pins;
	TSet<UEdGraphPin*> HiddenPins;
	FNiagaraStackGraphUtilities::GetStackFunctionStaticSwitchPins(
		ModuleNode,
		Pins,
		HiddenPins,
		ConstantResolver);
	for (UEdGraphPin* Pin : Pins)
	{
		if (!Pin)
		{
			continue;
		}
		const FNiagaraVariable PinVariable = UEdGraphSchema_Niagara::PinToNiagaraVariable(
			Pin,
			/*bNeedsValue=*/false);
		if (PinVariable.GetName() == InputVariable.GetName() || Pin->PinName == InputVariable.GetName())
		{
			return Pin;
		}
	}
	return nullptr;
}

void AppendStaticSwitchInputVariables(
	const UNiagaraNodeFunctionCall& ModuleNode,
	FCompileConstantResolver& ConstantResolver,
	TArray<FNiagaraVariable>& InOutInputs,
	TSet<FNiagaraVariable>& InOutHiddenInputs)
{
	TArray<UEdGraphPin*> Pins;
	TSet<UEdGraphPin*> HiddenPins;
	FNiagaraStackGraphUtilities::GetStackFunctionStaticSwitchPins(
		ModuleNode,
		Pins,
		HiddenPins,
		ConstantResolver);

	for (UEdGraphPin* Pin : Pins)
	{
		if (!Pin)
		{
			continue;
		}
		FNiagaraVariable Variable = UEdGraphSchema_Niagara::PinToNiagaraVariable(
			Pin,
			/*bNeedsValue=*/false);
		if (!Variable.IsValid())
		{
			continue;
		}
		// Every pin in this collection came from GetStackFunctionStaticSwitchPins, even when its graph
		// category is the underlying enum/value category rather than PinCategoryStatic*. Preserve that
		// compile-time identity explicitly so the writer never routes it to rapid-iteration storage.
		if (!Variable.GetType().IsStatic())
		{
			Variable.SetType(Variable.GetType().ToStaticDef());
		}
		if (!InOutInputs.Contains(Variable))
		{
			InOutInputs.Add(Variable);
		}
		if (HiddenPins.Contains(Pin))
		{
			InOutHiddenInputs.Add(Variable);
		}
	}
}

UNiagaraDataInterface* FindInputNodeDataInterface(const UEdGraphNode& Node)
{
	static const FName DataInterfacePropertyName(TEXT("DataInterface"));

	// Resolved off the node's own class rather than off UNiagaraNodeInput, which lives in NiagaraEditor and
	// would otherwise have to be named here. Any node type carrying a DataInterface object property answers
	// the same question, and one that carries none returns null.
	const FObjectPropertyBase* Property =
		CastField<FObjectPropertyBase>(Node.GetClass()->FindPropertyByName(DataInterfacePropertyName));
	if (!Property)
	{
		return nullptr;
	}
	return Cast<UNiagaraDataInterface>(Property->GetObjectPropertyValue_InContainer(&Node));
}
}
