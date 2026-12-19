#pragma once

#include "CoreMinimal.h"
#include "NiagaraCommon.h"

class UEdGraphNode;
class UEdGraphPin;
class UNiagaraDataInterface;
class UNiagaraGraph;
class UNiagaraNode;
class UNiagaraNodeFunctionCall;
class UNiagaraNodeOutput;
class UNiagaraScriptSourceBase;
class FCompileConstantResolver;
struct FNiagaraVariable;
struct FVersionedNiagaraEmitterData;

/**
 * Stack traversal shared by the Niagara reader and writer tools.
 *
 * FNiagaraStackGraphUtilities already performs each of these lookups, but the relevant entry points
 * carry no NIAGARAEDITOR_API marker, so a plugin cannot link against them and has to reproduce them.
 * Reader and writer must resolve the identical target - an emitter, a stage, a module, an override pin -
 * or a value read in one tool and written by the other would refer to different things, so the
 * reproduction lives here once instead of being duplicated on both sides.
 */
namespace VFXForgeNiagaraStackAccess
{
/** One stage of a stack: the label reported to callers plus the key that finds its output node. */
struct FStageRequest
{
	FString Label;
	ENiagaraScriptUsage Usage = ENiagaraScriptUsage::Function;
	FGuid UsageId;
};

/**
 * The parameter-map pin of a Niagara stack node, found by pin type rather than by name or index.
 *
 * Mirrors FNiagaraStackGraphUtilities::GetParameterMapInputPin (NiagaraStackGraphUtilities.h:49).
 * PinToTypeDefinition and GetParameterMapDef are both reachable (EdGraphSchema_Niagara.h:153 carries
 * the export, and GetParameterMapDef is inline at NiagaraTypes.h:1036), so the lookup is two lines.
 */
const UEdGraphPin* FindParameterMapInputPin(const UNiagaraNode& Node);

/**
 * Modules of one stack stage, in execution order.
 *
 * A Niagara stage is a linear chain of function-call nodes joined through their parameter-map pins and
 * terminated by the stage's output node, so walking upstream from the output node and inserting at the
 * front recovers the order the stack shows. Mirrors
 * FNiagaraStackGraphUtilities::GetOrderedModuleNodes, which is likewise unexported.
 */
TArray<UNiagaraNodeFunctionCall*> ReadOrderedModuleNodes(UNiagaraNodeOutput& OutputNode);

/** The node graph behind a script source, or null when the source is not a UNiagaraScriptSource. */
UNiagaraGraph* GetGraphForSource(UNiagaraScriptSourceBase* SourceBase);

/**
 * The stage list of one emitter: the four always-present script stages, plus whatever event handlers
 * and simulation stages the emitter actually declares.
 */
TArray<FStageRequest> BuildEmitterStages(const FVersionedNiagaraEmitterData& EmitterData);

/**
 * The override pin for one input of one module, or null when the input is not overridden.
 *
 * When the stack overrides an input it inserts a parameter map set node immediately upstream of the
 * module and adds a pin named with the aliased handle, e.g. Module.EmitterState.Loop Duration.
 * FNiagaraStackGraphUtilities::GetStackFunctionOverrideNode and GetStackFunctionInputOverridePin do
 * exactly this lookup but neither carries NIAGARAEDITOR_API (NiagaraStackGraphUtilities.h:208, :212),
 * and UNiagaraNodeParameterMapSet lives in NiagaraEditor/Private, so the node type cannot even be
 * named from a plugin. Matching on the aliased pin name instead is type-independent: only an override
 * node carries a pin named after another node's module namespace.
 */
UEdGraphPin* FindStackFunctionInputOverridePin(
	const UNiagaraNodeFunctionCall& ModuleNode,
	const FName AliasedHandleName);

/**
 * Adds the module's compile-time switch inputs to the ordinary stack-input list.
 *
 * GetStackFunctionInputs reports parameter-map inputs but not the direct static-switch pins held by a
 * function-call node.  A complete automation surface needs both lists: without this merge an enum such
 * as Shape Location's primitive selector is visible in the Niagara UI but absent from inspection.
 */
void AppendStaticSwitchInputVariables(
	const UNiagaraNodeFunctionCall& ModuleNode,
	FCompileConstantResolver& ConstantResolver,
	TArray<FNiagaraVariable>& InOutInputs,
	TSet<FNiagaraVariable>& InOutHiddenInputs);

/**
 * The direct function-call pin holding one static-switch input.
 *
 * UNiagaraNodeFunctionCall::FindStaticSwitchInputPin is public but not exported from NiagaraEditor, so
 * plugin code cannot link it. The exported stack utility can enumerate those pins; this helper performs
 * that enumeration once and matches by the declared Niagara variable name.
 */
UEdGraphPin* FindStaticSwitchInputPin(
	const UNiagaraNodeFunctionCall& ModuleNode,
	const FNiagaraVariable& InputVariable,
	FCompileConstantResolver& ConstantResolver);

/**
 * The data interface a graph input node actually reads, or null when the node holds no data interface.
 *
 * A data interface value lives on a UNiagaraNodeInput, and that node's DataInterface UPROPERTY is private
 * with an unexported accessor (NiagaraNodeInput.h:113, :125), so the property is read through reflection.
 *
 * Reading the reference rather than the node's owned objects is the point. Creating a data interface input
 * leaves the node owning more than one data interface - the one it was constructed with, plus the named one
 * that replaced it - and only this reference says which one the simulation samples. Walking owned objects
 * instead can return the orphan, which reads as an input whose value silently will not change.
 */
UNiagaraDataInterface* FindInputNodeDataInterface(const UEdGraphNode& Node);
}
