#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "BlueprintEditorSettings.h"
#include "Components/SceneComponent.h"
#include "EdGraphNode_Comment.h"
#include "Engine/Blueprint.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_Event.h"
#include "K2Node_IfThenElse.h"
#include "K2Node_InputKey.h"
#include "K2Node_Knot.h"
#include "K2Node_Select.h"
#include "K2Node_Timeline.h"
#include "K2Node_Tunnel.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"
#include "VFXForgeBlueprintGraphOperations.h"
#include "VFXForgeBlueprintToolset.h"
#include "VFXForgeToolRegistry.h"

namespace
{
TSharedRef<FJsonObject> BaseInput(const FString& AssetPath)
{
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), AssetPath);
	return Input;
}

UEdGraphNode* FindNode(const UEdGraph& Graph, const FGuid& NodeGuid)
{
	for (UEdGraphNode* Node : Graph.Nodes)
	{
		if (Node && Node->NodeGuid == NodeGuid) return Node;
	}
	return nullptr;
}

UEdGraphPin* FindPin(UEdGraphNode& Node, const FName PinName)
{
	for (UEdGraphPin* Pin : Node.Pins)
	{
		if (Pin && Pin->PinName == PinName) return Pin;
	}
	return nullptr;
}

bool Connect(const FString& AssetPath, const FString& GraphName, const FGuid& FromNode, const FName FromPin, const FGuid& ToNode, const FName ToPin, TSharedPtr<FJsonObject>& OutResult)
{
	TSharedRef<FJsonObject> Input = BaseInput(AssetPath);
	Input->SetStringField(TEXT("graph_name"), GraphName);
	TSharedRef<FJsonObject> From = MakeShared<FJsonObject>();
	From->SetStringField(TEXT("node_id"), FromNode.ToString(EGuidFormats::DigitsWithHyphens));
	From->SetStringField(TEXT("pin_name"), FromPin.ToString());
	TSharedRef<FJsonObject> To = MakeShared<FJsonObject>();
	To->SetStringField(TEXT("node_id"), ToNode.ToString(EGuidFormats::DigitsWithHyphens));
	To->SetStringField(TEXT("pin_name"), ToPin.ToString());
	Input->SetObjectField(TEXT("from"), From);
	Input->SetObjectField(TEXT("to"), To);
	return VFXForgeBlueprintGraphOperations::ConnectPins(Input, OutResult);
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeBlueprintGraphOperationsTest,
	"VFXForge.Blueprint.GraphOperations",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeBlueprintGraphOperationsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(AActor::StaticClass(), GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("BP_VFXForgeGraphProbe")), BPTYPE_Normal, TEXT("VFXForgeBlueprintGraphTests"));
	TestNotNull(TEXT("Creates transient Actor Blueprint"), Blueprint);
	if (!Blueprint) return false;
	FEdGraphPinType FloatType;
	FloatType.PinCategory = UEdGraphSchema_K2::PC_Real;
	FloatType.PinSubCategory = UEdGraphSchema_K2::PC_Float;
	TestTrue(TEXT("Adds transient float variable"), FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("ProbeValue"), FloatType));

	const FString AssetPath = Blueprint->GetPathName();
	TSharedPtr<FJsonObject> Result;
	TSharedRef<FJsonObject> AddActorVariable = BaseInput(AssetPath);
	AddActorVariable->SetStringField(TEXT("variable_name"), TEXT("RuntimeFireActor"));
	AddActorVariable->SetStringField(TEXT("variable_type"), TEXT("niagara_actor"));
	TestTrue(TEXT("Adds typed NiagaraActor variable"), VFXForgeBlueprintGraphOperations::AddMemberVariable(AddActorVariable, Result));
	TSharedRef<FJsonObject> AddSystemVariable = BaseInput(AssetPath);
	AddSystemVariable->SetStringField(TEXT("variable_name"), TEXT("FireSystem"));
	AddSystemVariable->SetStringField(TEXT("variable_type"), TEXT("niagara_system"));
	TestTrue(TEXT("Adds typed NiagaraSystem variable"), VFXForgeBlueprintGraphOperations::AddMemberVariable(AddSystemVariable, Result));
	TestTrue(TEXT("Typed actor variable resolves"), FindFProperty<FObjectPropertyBase>(Blueprint->SkeletonGeneratedClass, TEXT("RuntimeFireActor")) && FindFProperty<FObjectPropertyBase>(Blueprint->SkeletonGeneratedClass, TEXT("RuntimeFireActor"))->PropertyClass->GetName() == TEXT("NiagaraActor"));
	const FString GraphName = TEXT("SetProbeValue");
	TSharedRef<FJsonObject> Ensure = BaseInput(AssetPath);
	Ensure->SetStringField(TEXT("function_name"), GraphName);
	TestTrue(TEXT("Creates function graph"), VFXForgeBlueprintGraphOperations::EnsureFunctionGraph(Ensure, Result));
	UEdGraph* Graph = nullptr;
	for (UEdGraph* Candidate : Blueprint->FunctionGraphs)
	{
		if (Candidate && Candidate->GetName() == GraphName) { Graph = Candidate; break; }
	}
	TestNotNull(TEXT("Finds function graph"), Graph);
	if (!Graph) return false;

	const FGuid SetGuid(0x11111111, 0x11111111, 0x11111111, 0x11111111);
	TSharedRef<FJsonObject> SetInput = BaseInput(AssetPath);
	SetInput->SetStringField(TEXT("graph_name"), GraphName);
	SetInput->SetStringField(TEXT("node_id"), SetGuid.ToString(EGuidFormats::DigitsWithHyphens));
	SetInput->SetStringField(TEXT("node_type"), TEXT("set_variable"));
	SetInput->SetStringField(TEXT("variable_name"), TEXT("ProbeValue"));
	TestTrue(TEXT("Creates set-variable node"), VFXForgeBlueprintGraphOperations::AddK2Node(SetInput, Result));
	UK2Node_FunctionEntry* Entry = nullptr;
	for (UEdGraphNode* Node : Graph->Nodes)
	{
		Entry = Cast<UK2Node_FunctionEntry>(Node);
		if (Entry) break;
	}
	UEdGraphNode* SetNode = FindNode(*Graph, SetGuid);
	TestNotNull(TEXT("Finds entry"), Entry);
	TestNotNull(TEXT("Finds variable-set"), SetNode);
	if (!Entry || !SetNode) return false;
	UEdGraphPin* EntryThen = FindPin(*Entry, UEdGraphSchema_K2::PN_Then);
	UEdGraphPin* SetExecute = FindPin(*SetNode, UEdGraphSchema_K2::PN_Execute);
	UEdGraphPin* SetValue = FindPin(*SetNode, TEXT("ProbeValue"));
	TestTrue(TEXT("Wires function entry"), EntryThen && SetExecute && Connect(AssetPath, GraphName, Entry->NodeGuid, EntryThen->PinName, SetGuid, SetExecute->PinName, Result));
	TSharedRef<FJsonObject> DefaultInput = BaseInput(AssetPath);
	DefaultInput->SetStringField(TEXT("graph_name"), GraphName);
	DefaultInput->SetStringField(TEXT("node_id"), SetGuid.ToString(EGuidFormats::DigitsWithHyphens));
	DefaultInput->SetStringField(TEXT("pin_name"), TEXT("ProbeValue"));
	DefaultInput->SetStringField(TEXT("value"), TEXT("1.0"));
	TestTrue(TEXT("Sets float default"), SetValue && VFXForgeBlueprintGraphOperations::SetPinDefault(DefaultInput, Result));

	const FGuid BranchGuid(0x22222222, 0x22222222, 0x22222222, 0x22222222);
	TSharedRef<FJsonObject> BranchInput = BaseInput(AssetPath);
	BranchInput->SetStringField(TEXT("graph_name"), GraphName);
	BranchInput->SetStringField(TEXT("node_id"), BranchGuid.ToString(EGuidFormats::DigitsWithHyphens));
	BranchInput->SetStringField(TEXT("node_type"), TEXT("branch"));
	TestTrue(TEXT("Creates branch node"), VFXForgeBlueprintGraphOperations::AddK2Node(BranchInput, Result));
	const FGuid CallGuid(0x33333333, 0x33333333, 0x33333333, 0x33333333);
	TSharedRef<FJsonObject> CallInput = BaseInput(AssetPath);
	CallInput->SetStringField(TEXT("graph_name"), GraphName);
	CallInput->SetStringField(TEXT("node_id"), CallGuid.ToString(EGuidFormats::DigitsWithHyphens));
	CallInput->SetStringField(TEXT("node_type"), TEXT("call_function"));
	CallInput->SetStringField(TEXT("function_owner_class"), TEXT("/Script/Engine.Actor"));
	CallInput->SetStringField(TEXT("function_name"), TEXT("SetActorHiddenInGame"));
	TestTrue(TEXT("Creates reflected function call"), VFXForgeBlueprintGraphOperations::AddK2Node(CallInput, Result));
	const FGuid ComponentClassGuid(0x34343434, 0x34343434, 0x34343434, 0x34343434);
	TSharedRef<FJsonObject> ComponentClassInput = BaseInput(AssetPath);
	ComponentClassInput->SetStringField(TEXT("graph_name"), GraphName);
	ComponentClassInput->SetStringField(TEXT("node_id"), ComponentClassGuid.ToString(EGuidFormats::DigitsWithHyphens));
	ComponentClassInput->SetStringField(TEXT("node_type"), TEXT("call_function"));
	ComponentClassInput->SetStringField(TEXT("function_owner_class"), TEXT("/Script/Engine.Actor"));
	ComponentClassInput->SetStringField(TEXT("function_name"), TEXT("GetComponentByClass"));
	TestTrue(TEXT("Creates class-pin function call"), VFXForgeBlueprintGraphOperations::AddK2Node(ComponentClassInput, Result));
	UEdGraphNode* ComponentClassNode = FindNode(*Graph, ComponentClassGuid);
	UEdGraphPin* ComponentClassPin = ComponentClassNode ? FindPin(*ComponentClassNode, TEXT("ComponentClass")) : nullptr;
	TSharedRef<FJsonObject> ComponentClassDefault = BaseInput(AssetPath);
	ComponentClassDefault->SetStringField(TEXT("graph_name"), GraphName);
	ComponentClassDefault->SetStringField(TEXT("node_id"), ComponentClassGuid.ToString(EGuidFormats::DigitsWithHyphens));
	ComponentClassDefault->SetStringField(TEXT("pin_name"), TEXT("ComponentClass"));
	ComponentClassDefault->SetStringField(TEXT("value"), TEXT("/Script/Engine.SceneComponent"));
	TestTrue(TEXT("Sets ComponentClass default"), ComponentClassPin && VFXForgeBlueprintGraphOperations::SetPinDefault(ComponentClassDefault, Result));
	TestTrue(TEXT("Stores class default object"), ComponentClassPin && ComponentClassPin->DefaultObject == USceneComponent::StaticClass());

	const int32 NodeCountBeforeFailure = Graph->Nodes.Num();
	TSharedRef<FJsonObject> InvalidNode = BaseInput(AssetPath);
	InvalidNode->SetStringField(TEXT("graph_name"), GraphName);
	InvalidNode->SetStringField(TEXT("node_id"), TEXT("44444444-4444-4444-4444-444444444444"));
	InvalidNode->SetStringField(TEXT("node_type"), TEXT("call_function"));
	InvalidNode->SetStringField(TEXT("function_owner_class"), TEXT("/Script/Engine.Actor"));
	InvalidNode->SetStringField(TEXT("function_name"), TEXT("NotARealFunction"));
	TestFalse(TEXT("Rejects missing function"), VFXForgeBlueprintGraphOperations::AddK2Node(InvalidNode, Result));
	TestEqual(TEXT("Missing function leaves no node"), Graph->Nodes.Num(), NodeCountBeforeFailure);
	TSharedRef<FJsonObject> MissingPin = BaseInput(AssetPath);
	MissingPin->SetStringField(TEXT("graph_name"), GraphName);
	MissingPin->SetStringField(TEXT("node_id"), SetGuid.ToString(EGuidFormats::DigitsWithHyphens));
	MissingPin->SetStringField(TEXT("pin_name"), TEXT("NotAPin"));
	MissingPin->SetStringField(TEXT("value"), TEXT("1.0"));
	TestFalse(TEXT("Rejects missing pin"), VFXForgeBlueprintGraphOperations::SetPinDefault(MissingPin, Result));

	TestEqual(TEXT("Pin hint preserves existing error code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("PIN_NOT_FOUND")));
	TestEqual(TEXT("Pin hint suggests graph inspection"), Result->GetStringField(TEXT("suggested_next_tool")), FString(TEXT("inspect_blueprint_graph")));
	TestEqual(TEXT("Pin hint identifies exact node"), Result->GetObjectField(TEXT("object_context"))->GetStringField(TEXT("node_id")), SetGuid.ToString(EGuidFormats::DigitsWithHyphens));
	const TArray<TSharedPtr<FJsonValue>> HintCandidates = Result->GetArrayField(TEXT("valid_candidates"));
	TestTrue(TEXT("Pin hints are bounded and nonempty"), HintCandidates.Num() > 0 && HintCandidates.Num() <= 10);
	for (const TSharedPtr<FJsonValue>& Candidate : HintCandidates)
	{
		const TSharedPtr<FJsonObject> Row = Candidate->AsObject();
		FGuid PinId;
		TestTrue(TEXT("Pin hint has native stable GUID"), FGuid::Parse(Row->GetStringField(TEXT("pin_id")), PinId) && PinId.IsValid());
		bool bNativeMatch = false;
		for (const UEdGraphPin* Pin : SetNode->Pins)
		{
			if (Pin && Pin->PinId == PinId && Pin->PinName.ToString() == Row->GetStringField(TEXT("pin_name"))) bNativeMatch = true;
		}
		TestTrue(TEXT("Pin candidate belongs to resolved node"), bNativeMatch);
	}
	const FString DefaultBeforeAmbiguity = SetValue->DefaultValue;
	const int32 LinksBeforeAmbiguity = SetExecute->LinkedTo.Num();
	const bool bDirtyBeforeAmbiguity = Blueprint->GetOutermost()->IsDirty();
	UEdGraphPin* DuplicatePin = SetNode->CreatePin(EGPD_Input, SetValue->PinType, SetValue->PinName);
	TestNotNull(TEXT("Creates test-local ambiguous pin"), DuplicatePin);
	if (DuplicatePin)
	{
		TestFalse(TEXT("Ambiguous pin refuses instead of choosing"), VFXForgeBlueprintGraphOperations::SetPinDefault(DefaultInput, Result));
		TestEqual(TEXT("Ambiguity preserves existing error code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("PIN_NOT_FOUND")));
		TestEqual(TEXT("Ambiguity reports both matching pins"), Result->GetObjectField(TEXT("object_context"))->GetIntegerField(TEXT("match_count")), 2);
		TestEqual(TEXT("Ambiguity preserves default"), SetValue->DefaultValue, DefaultBeforeAmbiguity);
		TestEqual(TEXT("Ambiguity preserves links"), SetExecute->LinkedTo.Num(), LinksBeforeAmbiguity);
		TestEqual(TEXT("Ambiguity preserves dirty state"), Blueprint->GetOutermost()->IsDirty(), bDirtyBeforeAmbiguity);
		TestTrue(TEXT("Removes test-local duplicate"), SetNode->RemovePin(DuplicatePin));
	}


	const FString ProgressGraphName = TEXT("SetEffectProgress");
	TSharedRef<FJsonObject> EnsureProgress = BaseInput(AssetPath);
	EnsureProgress->SetStringField(TEXT("function_name"), ProgressGraphName);
	TestTrue(TEXT("Creates progress function"), VFXForgeBlueprintGraphOperations::EnsureFunctionGraph(EnsureProgress, Result));
	TSharedRef<FJsonObject> AddFloatInput = BaseInput(AssetPath);
	AddFloatInput->SetStringField(TEXT("graph_name"), ProgressGraphName);
	AddFloatInput->SetStringField(TEXT("parameter_name"), TEXT("NewProgress"));
	AddFloatInput->SetStringField(TEXT("parameter_type"), TEXT("float"));
	TestTrue(TEXT("Adds float function input"), VFXForgeBlueprintGraphOperations::AddFunctionInput(AddFloatInput, Result));
	UEdGraph* ProgressGraph = nullptr;
	for (UEdGraph* Candidate : Blueprint->FunctionGraphs)
	{
		if (Candidate && Candidate->GetName() == ProgressGraphName) { ProgressGraph = Candidate; break; }
	}
	TestNotNull(TEXT("Finds progress graph"), ProgressGraph);
	if (!ProgressGraph) return false;
	UK2Node_FunctionEntry* ProgressEntry = nullptr;
	for (UEdGraphNode* Node : ProgressGraph->Nodes)
	{
		ProgressEntry = Cast<UK2Node_FunctionEntry>(Node);
		if (ProgressEntry) break;
	}
	TestNotNull(TEXT("Progress graph has entry"), ProgressEntry);
	if (!ProgressEntry) return false;
	const FGuid GreaterGuid(0x55555555, 0x55555555, 0x55555555, 0x55555555);
	TSharedRef<FJsonObject> GreaterInput = BaseInput(AssetPath);
	GreaterInput->SetStringField(TEXT("graph_name"), ProgressGraphName);
	GreaterInput->SetStringField(TEXT("node_id"), GreaterGuid.ToString(EGuidFormats::DigitsWithHyphens));
	GreaterInput->SetStringField(TEXT("node_type"), TEXT("float_greater_than"));
	TestTrue(TEXT("Creates exact float greater-than node"), VFXForgeBlueprintGraphOperations::AddK2Node(GreaterInput, Result));
	const FGuid ProgressBranchGuid(0x66666666, 0x66666666, 0x66666666, 0x66666666);
	TSharedRef<FJsonObject> ProgressBranchInput = BaseInput(AssetPath);
	ProgressBranchInput->SetStringField(TEXT("graph_name"), ProgressGraphName);
	ProgressBranchInput->SetStringField(TEXT("node_id"), ProgressBranchGuid.ToString(EGuidFormats::DigitsWithHyphens));
	ProgressBranchInput->SetStringField(TEXT("node_type"), TEXT("branch"));
	TestTrue(TEXT("Creates progress branch"), VFXForgeBlueprintGraphOperations::AddK2Node(ProgressBranchInput, Result));
	TSharedRef<FJsonObject> GreaterDefault = BaseInput(AssetPath);
	GreaterDefault->SetStringField(TEXT("graph_name"), ProgressGraphName);
	GreaterDefault->SetStringField(TEXT("node_id"), GreaterGuid.ToString(EGuidFormats::DigitsWithHyphens));
	GreaterDefault->SetStringField(TEXT("pin_name"), TEXT("B"));
	GreaterDefault->SetStringField(TEXT("value"), TEXT("0.01"));
	TestTrue(TEXT("Sets comparison threshold"), VFXForgeBlueprintGraphOperations::SetPinDefault(GreaterDefault, Result));
	TestTrue(TEXT("Wires input into comparison"), Connect(AssetPath, ProgressGraphName, ProgressEntry->NodeGuid, TEXT("NewProgress"), GreaterGuid, TEXT("A"), Result));
	TestTrue(TEXT("Wires comparison into branch"), Connect(AssetPath, ProgressGraphName, GreaterGuid, TEXT("ReturnValue"), ProgressBranchGuid, TEXT("Condition"), Result));
	const int32 ProgressNodeCountBeforeUnsupported = ProgressGraph->Nodes.Num();
	TSharedRef<FJsonObject> UnsupportedInput = BaseInput(AssetPath);
	UnsupportedInput->SetStringField(TEXT("graph_name"), ProgressGraphName);
	UnsupportedInput->SetStringField(TEXT("parameter_name"), TEXT("Unsupported"));
	UnsupportedInput->SetStringField(TEXT("parameter_type"), TEXT("bool"));
	TestFalse(TEXT("Rejects unsupported function input type"), VFXForgeBlueprintGraphOperations::AddFunctionInput(UnsupportedInput, Result));
	TestEqual(TEXT("Unsupported input leaves graph unchanged"), ProgressGraph->Nodes.Num(), ProgressNodeCountBeforeUnsupported);

	TSharedRef<FJsonObject> BeginPlayInput = BaseInput(AssetPath);
	TestTrue(TEXT("Ensures BeginPlay event"), VFXForgeBlueprintGraphOperations::EnsureBeginPlayEvent(BeginPlayInput, Result));
	FString EventGraphName;
	FString BeginPlayNodeId;
	TestTrue(TEXT("Returns EventGraph name"), Result->TryGetStringField(TEXT("graph_name"), EventGraphName));
	TestTrue(TEXT("Returns BeginPlay node id"), Result->TryGetStringField(TEXT("event_node_id"), BeginPlayNodeId));
	TSharedRef<FJsonObject> BeginPlayAgain = BaseInput(AssetPath);
	TestTrue(TEXT("BeginPlay ensure is idempotent"), VFXForgeBlueprintGraphOperations::EnsureBeginPlayEvent(BeginPlayAgain, Result));
	FString BeginPlayNodeIdAgain;
	TestTrue(TEXT("Returns same BeginPlay node id"), Result->TryGetStringField(TEXT("event_node_id"), BeginPlayNodeIdAgain) && BeginPlayNodeIdAgain == BeginPlayNodeId);
	UEdGraph* EventGraph = FBlueprintEditorUtils::FindEventGraph(Blueprint);
	TestNotNull(TEXT("Finds EventGraph"), EventGraph);
	if (!EventGraph) return false;
	TSharedRef<FJsonObject> InspectEventGraph = BaseInput(AssetPath);
	InspectEventGraph->SetStringField(TEXT("graph_name"), EventGraphName);
	TestTrue(TEXT("Inspects EventGraph"), VFXForgeBlueprintGraphOperations::InspectGraph(InspectEventGraph, Result));
	const FGuid EventBranchGuid(0x77777777, 0x77777777, 0x77777777, 0x77777777);
	TSharedRef<FJsonObject> EventBranchInput = BaseInput(AssetPath);
	EventBranchInput->SetStringField(TEXT("graph_name"), EventGraphName);
	EventBranchInput->SetStringField(TEXT("node_id"), EventBranchGuid.ToString(EGuidFormats::DigitsWithHyphens));
	EventBranchInput->SetStringField(TEXT("node_type"), TEXT("branch"));
	TestTrue(TEXT("Creates EventGraph branch"), VFXForgeBlueprintGraphOperations::AddK2Node(EventBranchInput, Result));
	FGuid BeginPlayGuid;
	TestTrue(TEXT("Parses BeginPlay node id"), FGuid::Parse(BeginPlayNodeId, BeginPlayGuid));
	TestTrue(TEXT("Wires BeginPlay into branch"), Connect(AssetPath, EventGraphName, BeginPlayGuid, UEdGraphSchema_K2::PN_Then, EventBranchGuid, UEdGraphSchema_K2::PN_Execute, Result));
	const FGuid InputKeyGuid(0x88888888, 0x88888888, 0x88888888, 0x88888888);
	TSharedRef<FJsonObject> InputKeyInput = BaseInput(AssetPath);
	InputKeyInput->SetStringField(TEXT("graph_name"), EventGraphName);
	InputKeyInput->SetStringField(TEXT("node_id"), InputKeyGuid.ToString(EGuidFormats::DigitsWithHyphens));
	InputKeyInput->SetStringField(TEXT("node_type"), TEXT("input_key"));
	InputKeyInput->SetStringField(TEXT("key"), TEXT("One"));
	TestTrue(TEXT("Creates InputKey event"), VFXForgeBlueprintGraphOperations::AddK2Node(InputKeyInput, Result));
	UK2Node_InputKey* InputKeyNode = Cast<UK2Node_InputKey>(FindNode(*EventGraph, InputKeyGuid));
	TestTrue(TEXT("InputKey stores requested key"), InputKeyNode && InputKeyNode->InputKey == EKeys::One);
	TSharedRef<FJsonObject> RuntimeInput = BaseInput(AssetPath);
	RuntimeInput->SetNumberField(TEXT("player_index"), 0);
	RuntimeInput->SetNumberField(TEXT("input_priority"), 7);
	TestTrue(TEXT("Configures Actor runtime input"), VFXForgeBlueprintGraphOperations::ConfigureRuntimeInput(RuntimeInput, Result));
	AActor* ActorCDO = Cast<AActor>(Blueprint->GeneratedClass->GetDefaultObject());
	TestTrue(TEXT("Runtime input targets Player0"), ActorCDO && ActorCDO->AutoReceiveInput == EAutoReceiveInput::Player0);
	TestEqual(TEXT("Runtime input priority persists"), ActorCDO ? ActorCDO->InputPriority : -1, 7);

	TSharedRef<FJsonObject> CompileInput = BaseInput(AssetPath);
	TestTrue(TEXT("Compiles scratch Blueprint"), VFXForgeBlueprintGraphOperations::CompileBlueprint(CompileInput, Result));
	TSharedRef<FJsonObject> Inspect = BaseInput(AssetPath);
	Inspect->SetStringField(TEXT("graph_name"), GraphName);
	TestTrue(TEXT("Inspects graph"), VFXForgeBlueprintGraphOperations::InspectGraph(Inspect, Result));
	double NodeCount = 0.0;
	TestTrue(TEXT("Reports nodes"), Result->TryGetNumberField(TEXT("node_count"), NodeCount) && NodeCount >= 4.0);
	Blueprint->ClearFlags(RF_Public | RF_Standalone);
	Blueprint->MarkAsGarbage();
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeBlueprintCompileDiagnosticsContractTest,
	"VFXForge.Blueprint.CompileDiagnosticsContract",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeBlueprintCompileDiagnosticsContractTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(AActor::StaticClass(), GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("BP_VFXForgeCompileContract")), BPTYPE_Normal, TEXT("VFXForgeBlueprintGraphTests"));
	TestNotNull(TEXT("Creates transient Actor Blueprint"), Blueprint);
	if (!Blueprint) return false;
	const FString AssetPath = Blueprint->GetPathName();

	FEdGraphPinType FloatType;
	FloatType.PinCategory = UEdGraphSchema_K2::PC_Real;
	FloatType.PinSubCategory = UEdGraphSchema_K2::PC_Float;
	TestTrue(TEXT("Adds doomed variable"), FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("DoomedValue"), FloatType));

	TSharedPtr<FJsonObject> Result;
	const FString GraphName(TEXT("CompileContractProbe"));
	TSharedRef<FJsonObject> Ensure = BaseInput(AssetPath);
	Ensure->SetStringField(TEXT("function_name"), GraphName);
	TestTrue(TEXT("Creates function graph"), VFXForgeBlueprintGraphOperations::EnsureFunctionGraph(Ensure, Result));
	UEdGraph* Graph = nullptr;
	for (UEdGraph* Candidate : Blueprint->FunctionGraphs)
	{
		if (Candidate && Candidate->GetName() == GraphName) { Graph = Candidate; break; }
	}
	TestNotNull(TEXT("Finds function graph"), Graph);
	if (!Graph) return false;

	const FGuid SetGuid(0x51111111, 0x51111111, 0x51111111, 0x51111111);
	TSharedRef<FJsonObject> SetInput = BaseInput(AssetPath);
	SetInput->SetStringField(TEXT("graph_name"), GraphName);
	SetInput->SetStringField(TEXT("node_id"), SetGuid.ToString(EGuidFormats::DigitsWithHyphens));
	SetInput->SetStringField(TEXT("node_type"), TEXT("set_variable"));
	SetInput->SetStringField(TEXT("variable_name"), TEXT("DoomedValue"));
	TestTrue(TEXT("Creates set-variable node"), VFXForgeBlueprintGraphOperations::AddK2Node(SetInput, Result));

	TSharedRef<FJsonObject> CleanCompile = BaseInput(AssetPath);
	TestTrue(TEXT("Healthy Blueprint compiles"), VFXForgeBlueprintGraphOperations::CompileBlueprint(CleanCompile, Result));
	bool bCleanSuccess = false;
	TestTrue(TEXT("Clean compile reports success true"), Result.IsValid() && Result->TryGetBoolField(TEXT("success"), bCleanSuccess) && bCleanSuccess);
	bool bCleanCompiled = false;
	TestTrue(TEXT("Clean compile reports compiled true"), Result.IsValid() && Result->TryGetBoolField(TEXT("compiled"), bCleanCompiled) && bCleanCompiled);
	TestFalse(TEXT("Clean compile carries no error_code"), Result.IsValid() && Result->HasField(TEXT("error_code")));

	// The failure half of the contract (success=false plus
	// error_code=BLUEPRINT_COMPILE_FAILED) is deliberately not asserted here.
	// Two fixtures were tried and neither induced a Kismet compile error on UE 5.7:
	// RemoveMemberVariable also deletes the referencing node, and dropping the
	// FBPVariableDescription directly still compiles clean. Asserting a contract the
	// fixture cannot reach would leave a permanently red test, so this test covers
	// the reachable half and the failure half remains unverified. See the audit report.
	double CleanErrorCount = -1.0;
	TestTrue(TEXT("Clean compile reports zero errors"), Result.IsValid() && Result->TryGetNumberField(TEXT("error_count"), CleanErrorCount) && CleanErrorCount == 0.0);
	const TArray<TSharedPtr<FJsonValue>>* CleanMessages = nullptr;
	TestTrue(TEXT("Clean compile returns a messages array"), Result.IsValid() && Result->TryGetArrayField(TEXT("messages"), CleanMessages) && CleanMessages);
	FString CleanAssetPath;
	TestTrue(TEXT("Clean compile echoes the asset path"), Result.IsValid() && Result->TryGetStringField(TEXT("asset_path"), CleanAssetPath) && !CleanAssetPath.IsEmpty());

	Blueprint->ClearFlags(RF_Public | RF_Standalone);
	Blueprint->MarkAsGarbage();
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeBlueprintDisconnectAndRerouteTest,
	"VFXForge.Blueprint.DisconnectAndReroute",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeBlueprintDisconnectAndRerouteTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	// Verify toolset registration
	FVFXForgeBlueprintToolset Toolset;
	FVFXForgeToolRegistry Registry;
	Toolset.RegisterTools(Registry);
	const TSharedRef<FJsonObject> Describe = Registry.DescribeToolset(TEXT("Blueprint"));
	const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
	bool bHasDisconnect = false;
	bool bHasReroute = false;
	if (Describe->TryGetArrayField(TEXT("tools"), Tools) && Tools)
	{
		for (const TSharedPtr<FJsonValue>& Val : *Tools)
		{
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			FString Name;
			if (Val.IsValid() && Val->TryGetObject(Obj) && Obj && (*Obj)->TryGetStringField(TEXT("name"), Name))
			{
				if (Name == TEXT("disconnect_blueprint_k2_pins")) bHasDisconnect = true;
				if (Name == TEXT("add_blueprint_reroute_node")) bHasReroute = true;
			}
		}
	}
	TestTrue(TEXT("disconnect_blueprint_k2_pins is registered"), bHasDisconnect);
	TestTrue(TEXT("add_blueprint_reroute_node is registered"), bHasReroute);

	UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(
		AActor::StaticClass(),
		GetTransientPackage(),
		MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("BP_VFXForgeRerouteProbe")),
		BPTYPE_Normal,
		TEXT("VFXForgeBlueprintGraphTests"));
	TestNotNull(TEXT("Creates transient Actor Blueprint"), Blueprint);
	if (!Blueprint) return false;

	const FString AssetPath = Blueprint->GetPathName();
	TSharedPtr<FJsonObject> Result;
	const FString GraphName(TEXT("CleanupProbe"));
	TSharedRef<FJsonObject> Ensure = BaseInput(AssetPath);
	Ensure->SetStringField(TEXT("function_name"), GraphName);
	TestTrue(TEXT("Creates function graph"), VFXForgeBlueprintGraphOperations::EnsureFunctionGraph(Ensure, Result));
	TSharedRef<FJsonObject> AddInput = BaseInput(AssetPath);
	AddInput->SetStringField(TEXT("graph_name"), GraphName);
	AddInput->SetStringField(TEXT("parameter_name"), TEXT("Alpha"));
	AddInput->SetStringField(TEXT("parameter_type"), TEXT("float"));
	TestTrue(TEXT("Adds float input"), VFXForgeBlueprintGraphOperations::AddFunctionInput(AddInput, Result));

	UEdGraph* Graph = nullptr;
	for (UEdGraph* Candidate : Blueprint->FunctionGraphs)
	{
		if (Candidate && Candidate->GetName() == GraphName) { Graph = Candidate; break; }
	}
	TestNotNull(TEXT("Finds graph"), Graph);
	if (!Graph) return false;
	UK2Node_FunctionEntry* Entry = nullptr;
	for (UEdGraphNode* Node : Graph->Nodes)
	{
		Entry = Cast<UK2Node_FunctionEntry>(Node);
		if (Entry) break;
	}
	TestNotNull(TEXT("Finds entry"), Entry);
	if (!Entry) return false;
	Entry->NodePosX = 0;
	Entry->NodePosY = 0;

	const FGuid BranchGuid(0xA1111111, 0x11111111, 0x11111111, 0x11111111);
	const FGuid Greater1Guid(0xA2222222, 0x22222222, 0x22222222, 0x22222222);
	const FGuid Greater2Guid(0xA3333333, 0x33333333, 0x33333333, 0x33333333);
	auto AddNode = [&](const FGuid& Id, const TCHAR* Type, int32 X, int32 Y)
	{
		TSharedRef<FJsonObject> Req = BaseInput(AssetPath);
		Req->SetStringField(TEXT("graph_name"), GraphName);
		Req->SetStringField(TEXT("node_id"), Id.ToString(EGuidFormats::DigitsWithHyphens));
		Req->SetStringField(TEXT("node_type"), Type);
		const bool bOk = VFXForgeBlueprintGraphOperations::AddK2Node(Req, Result);
		if (UEdGraphNode* N = FindNode(*Graph, Id)) { N->NodePosX = X; N->NodePosY = Y; }
		return bOk;
	};
	TestTrue(TEXT("Adds branch"), AddNode(BranchGuid, TEXT("branch"), 400, 200));
	TestTrue(TEXT("Adds Greater1"), AddNode(Greater1Guid, TEXT("float_greater_than"), 400, -100));
	TestTrue(TEXT("Adds Greater2"), AddNode(Greater2Guid, TEXT("float_greater_than"), 400, 100));

	// Wire exec Entry -> Branch and fan-out data Entry.Alpha -> Greater1.A and Greater2.A
	TestTrue(TEXT("Connects exec wire"), Connect(AssetPath, GraphName, Entry->NodeGuid, UEdGraphSchema_K2::PN_Then, BranchGuid, UEdGraphSchema_K2::PN_Execute, Result));
	TestTrue(TEXT("Connects data wire 1"), Connect(AssetPath, GraphName, Entry->NodeGuid, TEXT("Alpha"), Greater1Guid, TEXT("A"), Result));
	TestTrue(TEXT("Connects data wire 2"), Connect(AssetPath, GraphName, Entry->NodeGuid, TEXT("Alpha"), Greater2Guid, TEXT("A"), Result));
	TestTrue(TEXT("Connects Greater1 -> Branch.Condition"), Connect(AssetPath, GraphName, Greater1Guid, TEXT("ReturnValue"), BranchGuid, TEXT("Condition"), Result));

	auto MakeEp = [](const FGuid& Id, const TCHAR* Pin)
	{
		TSharedRef<FJsonObject> Ep = MakeShared<FJsonObject>();
		Ep->SetStringField(TEXT("node_id"), Id.ToString(EGuidFormats::DigitsWithHyphens));
		Ep->SetStringField(TEXT("pin_name"), Pin);
		return Ep;
	};

	// 1. Standalone reroute via add_blueprint_k2_node
	const FGuid K2RerouteGuid(0xA4444444, 0x44444444, 0x44444444, 0x44444444);
	TestTrue(TEXT("add_blueprint_k2_node supports node_type=reroute"), AddNode(K2RerouteGuid, TEXT("reroute"), 100, 400));
	TestNotNull(TEXT("K2 reroute is UK2Node_Knot"), Cast<UK2Node_Knot>(FindNode(*Graph, K2RerouteGuid)));

	// 2. Standalone reroute via add_blueprint_reroute_node (auto GUID + explicit x/y + comment)
	TSharedRef<FJsonObject> StandaloneReq = BaseInput(AssetPath);
	StandaloneReq->SetStringField(TEXT("graph_name"), GraphName);
	StandaloneReq->SetNumberField(TEXT("x"), 250);
	StandaloneReq->SetNumberField(TEXT("y"), 350);
	StandaloneReq->SetStringField(TEXT("comment"), TEXT("Clean Lane"));
	TestTrue(TEXT("Adds standalone reroute node"), VFXForgeBlueprintGraphOperations::AddRerouteNode(StandaloneReq, Result));
	TestFalse(TEXT("Standalone reroute spliced=false"), Result->GetBoolField(TEXT("spliced")));
	TestEqual(TEXT("Standalone reroute X"), static_cast<int32>(Result->GetNumberField(TEXT("x"))), 250);
	TestEqual(TEXT("Standalone reroute Y"), static_cast<int32>(Result->GetNumberField(TEXT("y"))), 350);
	TestEqual(TEXT("Standalone input pin name"), Result->GetStringField(TEXT("input_pin_name")), FString(TEXT("InputPin")));
	TestEqual(TEXT("Standalone output pin name"), Result->GetStringField(TEXT("output_pin_name")), FString(TEXT("OutputPin")));

	// 3. Splice reroute onto exec wire (auto midpoint)
	TSharedRef<FJsonObject> SpliceExecReq = BaseInput(AssetPath);
	SpliceExecReq->SetStringField(TEXT("graph_name"), GraphName);
	SpliceExecReq->SetObjectField(TEXT("from"), MakeEp(Entry->NodeGuid, TEXT("then")));
	SpliceExecReq->SetObjectField(TEXT("to"), MakeEp(BranchGuid, TEXT("execute")));
	TestTrue(TEXT("Splices reroute onto exec wire"), VFXForgeBlueprintGraphOperations::AddRerouteNode(SpliceExecReq, Result));
	TestTrue(TEXT("Exec reroute spliced=true"), Result->GetBoolField(TEXT("spliced")));
	TestEqual(TEXT("Exec reroute auto-midpoint X"), static_cast<int32>(Result->GetNumberField(TEXT("x"))), 200);
	TestEqual(TEXT("Exec reroute auto-midpoint Y"), static_cast<int32>(Result->GetNumberField(TEXT("y"))), 100);
	TestEqual(TEXT("Exec reroute adopted exec category"), Result->GetStringField(TEXT("pin_category")), UEdGraphSchema_K2::PC_Exec.ToString());
	FGuid ExecKnotGuid;
	TestTrue(TEXT("Parses exec knot GUID"), FGuid::Parse(Result->GetStringField(TEXT("node_id")), ExecKnotGuid));
	UK2Node_Knot* ExecKnot = Cast<UK2Node_Knot>(FindNode(*Graph, ExecKnotGuid));
	UEdGraphNode* BranchNode = FindNode(*Graph, BranchGuid);
	UEdGraphPin* EntryThen = FindPin(*Entry, UEdGraphSchema_K2::PN_Then);
	UEdGraphPin* BranchExec = BranchNode ? FindPin(*BranchNode, UEdGraphSchema_K2::PN_Execute) : nullptr;
	TestTrue(TEXT("Direct exec wire replaced by Entry->Knot->Branch"),
		ExecKnot && EntryThen && BranchExec
		&& !EntryThen->LinkedTo.Contains(BranchExec)
		&& EntryThen->LinkedTo.Contains(ExecKnot->GetInputPin())
		&& ExecKnot->GetOutputPin()->LinkedTo.Contains(BranchExec));

	// 4. Splice reroute onto one branch of a data fan-out (preserves sibling wire to Greater2)
	TSharedRef<FJsonObject> SpliceDataReq = BaseInput(AssetPath);
	SpliceDataReq->SetStringField(TEXT("graph_name"), GraphName);
	SpliceDataReq->SetObjectField(TEXT("from"), MakeEp(Entry->NodeGuid, TEXT("Alpha")));
	SpliceDataReq->SetObjectField(TEXT("to"), MakeEp(Greater1Guid, TEXT("A")));
	TestTrue(TEXT("Splices reroute onto data wire"), VFXForgeBlueprintGraphOperations::AddRerouteNode(SpliceDataReq, Result));
	FGuid DataKnotGuid;
	TestTrue(TEXT("Parses data knot GUID"), FGuid::Parse(Result->GetStringField(TEXT("node_id")), DataKnotGuid));
	UK2Node_Knot* DataKnot = Cast<UK2Node_Knot>(FindNode(*Graph, DataKnotGuid));
	UEdGraphNode* Greater1 = FindNode(*Graph, Greater1Guid);
	UEdGraphNode* Greater2 = FindNode(*Graph, Greater2Guid);
	UEdGraphPin* EntryAlpha = FindPin(*Entry, TEXT("Alpha"));
	UEdGraphPin* G1A = Greater1 ? FindPin(*Greater1, TEXT("A")) : nullptr;
	UEdGraphPin* G2A = Greater2 ? FindPin(*Greater2, TEXT("A")) : nullptr;
	TestTrue(TEXT("Data fan-out sibling wire preserved while Greater1 routes through Knot"),
		DataKnot && EntryAlpha && G1A && G2A
		&& EntryAlpha->LinkedTo.Contains(G2A)
		&& !EntryAlpha->LinkedTo.Contains(G1A)
		&& EntryAlpha->LinkedTo.Contains(DataKnot->GetInputPin())
		&& DataKnot->GetOutputPin()->LinkedTo.Contains(G1A));

	// Compile with spliced exec + data reroutes
	TestTrue(TEXT("Blueprint compiles cleanly with spliced Reroutes"), VFXForgeBlueprintGraphOperations::CompileBlueprint(BaseInput(AssetPath), Result));

	// 5. Disconnect single specific wire (preserves sibling wire)
	TSharedRef<FJsonObject> DiscSingle = BaseInput(AssetPath);
	DiscSingle->SetStringField(TEXT("graph_name"), GraphName);
	DiscSingle->SetObjectField(TEXT("from"), MakeEp(Entry->NodeGuid, TEXT("Alpha")));
	DiscSingle->SetObjectField(TEXT("to"), MakeEp(Greater2Guid, TEXT("A")));
	TestTrue(TEXT("Disconnects single specific wire"), VFXForgeBlueprintGraphOperations::DisconnectPins(DiscSingle, Result));
	TestEqual(TEXT("Single disconnect reports count 1"), static_cast<int32>(Result->GetNumberField(TEXT("disconnected_count"))), 1);
	TestFalse(TEXT("Greater2 wire broken"), EntryAlpha->LinkedTo.Contains(G2A));
	TestTrue(TEXT("DataKnot wire preserved"), EntryAlpha->LinkedTo.Contains(DataKnot->GetInputPin()));

	// Missing link refusal
	TestFalse(TEXT("Disconnecting non-existent link fails with LINK_NOT_FOUND"), VFXForgeBlueprintGraphOperations::DisconnectPins(DiscSingle, Result));
	TestEqual(TEXT("Missing link error_code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("LINK_NOT_FOUND")));

	// 6. Disconnect all links on a pin (omit 'to')
	TSharedRef<FJsonObject> DiscAll = BaseInput(AssetPath);
	DiscAll->SetStringField(TEXT("graph_name"), GraphName);
	DiscAll->SetObjectField(TEXT("from"), MakeEp(Entry->NodeGuid, TEXT("Alpha")));
	TestTrue(TEXT("Disconnects all links on Alpha pin"), VFXForgeBlueprintGraphOperations::DisconnectPins(DiscAll, Result));
	TestEqual(TEXT("Break-all reports count 1"), static_cast<int32>(Result->GetNumberField(TEXT("disconnected_count"))), 1);
	TestEqual(TEXT("Alpha pin now has 0 links"), EntryAlpha->LinkedTo.Num(), 0);

	// Idempotent break-all on already unlinked pin
	TestTrue(TEXT("Break-all on unlinked pin succeeds with 0"), VFXForgeBlueprintGraphOperations::DisconnectPins(DiscAll, Result));
	TestEqual(TEXT("Unlinked break-all count is 0"), static_cast<int32>(Result->GetNumberField(TEXT("disconnected_count"))), 0);

	TestTrue(TEXT("Blueprint compiles cleanly after disconnects"), VFXForgeBlueprintGraphOperations::CompileBlueprint(BaseInput(AssetPath), Result));

	Blueprint->ClearFlags(RF_Public | RF_Standalone);
	Blueprint->MarkAsGarbage();
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeBlueprintCleanupHardeningAndToolsTest,
	"VFXForge.Blueprint.CleanupHardeningAndTools",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeBlueprintCleanupHardeningAndToolsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	// Verify all 4 Wave-2 cleanup tools are registered on Blueprint toolset.
	FVFXForgeBlueprintToolset Toolset;
	FVFXForgeToolRegistry Registry;
	Toolset.RegisterTools(Registry);
	const TSharedRef<FJsonObject> Describe = Registry.DescribeToolset(TEXT("Blueprint"));
	TSet<FString> RegisteredTools;
	const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
	if (Describe->TryGetArrayField(TEXT("tools"), Tools) && Tools)
	{
		for (const TSharedPtr<FJsonValue>& Val : *Tools)
		{
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			FString Name;
			if (Val.IsValid() && Val->TryGetObject(Obj) && Obj && (*Obj)->TryGetStringField(TEXT("name"), Name))
			{
				RegisteredTools.Add(Name);
			}
		}
	}
	TestTrue(TEXT("remove_blueprint_reroute_and_reconnect registered"), RegisteredTools.Contains(TEXT("remove_blueprint_reroute_and_reconnect")));
	TestTrue(TEXT("delete_blueprint_unlinked_node registered"), RegisteredTools.Contains(TEXT("delete_blueprint_unlinked_node")));
	TestTrue(TEXT("upsert_blueprint_comment_box registered"), RegisteredTools.Contains(TEXT("upsert_blueprint_comment_box")));
	TestTrue(TEXT("save_blueprint registered"), RegisteredTools.Contains(TEXT("save_blueprint")));

	UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(
		AActor::StaticClass(),
		GetTransientPackage(),
		MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("BP_VFXForgeHardeningProbe")),
		BPTYPE_Normal,
		TEXT("VFXForgeBlueprintGraphTests"));
	TestNotNull(TEXT("Creates transient Actor Blueprint"), Blueprint);
	if (!Blueprint) return false;

	const FString AssetPath = Blueprint->GetPathName();
	TSharedPtr<FJsonObject> Result;
	const FString GraphName(TEXT("HardeningProbe"));
	{
		TSharedRef<FJsonObject> Ensure = BaseInput(AssetPath);
		Ensure->SetStringField(TEXT("function_name"), GraphName);
		TestTrue(TEXT("Creates function graph"), VFXForgeBlueprintGraphOperations::EnsureFunctionGraph(Ensure, Result));
		TSharedRef<FJsonObject> AddIn = BaseInput(AssetPath);
		AddIn->SetStringField(TEXT("graph_name"), GraphName);
		AddIn->SetStringField(TEXT("parameter_name"), TEXT("InVal"));
		AddIn->SetStringField(TEXT("parameter_type"), TEXT("float"));
		TestTrue(TEXT("Adds float input"), VFXForgeBlueprintGraphOperations::AddFunctionInput(AddIn, Result));
	}

	UEdGraph* Graph = nullptr;
	for (UEdGraph* Candidate : Blueprint->FunctionGraphs)
	{
		if (Candidate && Candidate->GetName() == GraphName) { Graph = Candidate; break; }
	}
	TestNotNull(TEXT("Finds function graph"), Graph);
	if (!Graph) return false;
	UK2Node_FunctionEntry* Entry = nullptr;
	for (UEdGraphNode* Node : Graph->Nodes)
	{
		Entry = Cast<UK2Node_FunctionEntry>(Node);
		if (Entry) break;
	}
	TestNotNull(TEXT("Finds entry"), Entry);
	if (!Entry) return false;

	auto MakeEp = [](const FGuid& Id, const TCHAR* Pin)
	{
		TSharedRef<FJsonObject> Ep = MakeShared<FJsonObject>();
		Ep->SetStringField(TEXT("node_id"), Id.ToString(EGuidFormats::DigitsWithHyphens));
		Ep->SetStringField(TEXT("pin_name"), Pin);
		return Ep;
	};
	auto MakeEpById = [](const FGuid& NodeId, const FGuid& PinId)
	{
		TSharedRef<FJsonObject> Ep = MakeShared<FJsonObject>();
		Ep->SetStringField(TEXT("node_id"), NodeId.ToString(EGuidFormats::DigitsWithHyphens));
		Ep->SetStringField(TEXT("pin_id"), PinId.ToString(EGuidFormats::DigitsWithHyphens));
		return Ep;
	};
	auto AddNode = [&](const FGuid& Id, const TCHAR* Type, int32 X, int32 Y)
	{
		TSharedRef<FJsonObject> Req = BaseInput(AssetPath);
		Req->SetStringField(TEXT("graph_name"), GraphName);
		Req->SetStringField(TEXT("node_id"), Id.ToString(EGuidFormats::DigitsWithHyphens));
		Req->SetStringField(TEXT("node_type"), Type);
		const bool bOk = VFXForgeBlueprintGraphOperations::AddK2Node(Req, Result);
		if (UEdGraphNode* N = FindNode(*Graph, Id)) { N->NodePosX = X; N->NodePosY = Y; }
		return bOk;
	};

	// --- P0.1: Native splice on wildcard-sensitive UK2Node_Select ---
	const FGuid GreaterGuid(0xB1111111, 0x11111111, 0x11111111, 0x11111111);
	TestTrue(TEXT("Adds Greater node"), AddNode(GreaterGuid, TEXT("float_greater_than"), 500, 0));
	UK2Node_Select* SelectNode = NewObject<UK2Node_Select>(Graph, NAME_None, RF_Transactional);
	SelectNode->CreateNewGuid();
	Graph->AddNode(SelectNode, false, false);
	SelectNode->AllocateDefaultPins();
	SelectNode->NodePosX = 100;
	SelectNode->NodePosY = 0;
	UEdGraphPin* SelectReturn = SelectNode->GetReturnValuePin();
	TestNotNull(TEXT("Select has ReturnValue pin"), SelectReturn);
	if (!SelectReturn) return false;
	TestTrue(TEXT("Connects Select.ReturnValue (wildcard) -> Greater.A (float)"),
		Connect(AssetPath, GraphName, SelectNode->NodeGuid, SelectReturn->PinName, GreaterGuid, TEXT("A"), Result));
	SelectReturn = SelectNode->GetReturnValuePin();
	TestTrue(TEXT("Select adopted real/float pin category"), SelectReturn && SelectReturn->PinType.PinCategory == UEdGraphSchema_K2::PC_Real);

	{
		TSharedRef<FJsonObject> SpliceReq = BaseInput(AssetPath);
		SpliceReq->SetStringField(TEXT("graph_name"), GraphName);
		SpliceReq->SetObjectField(TEXT("from"), MakeEp(SelectNode->NodeGuid, *SelectReturn->PinName.ToString()));
		SpliceReq->SetObjectField(TEXT("to"), MakeEp(GreaterGuid, TEXT("A")));
		TestTrue(TEXT("P0.1: Native splice on UK2Node_Select succeeds without invalidating pins"),
			VFXForgeBlueprintGraphOperations::AddRerouteNode(SpliceReq, Result));
		FGuid SelectKnotGuid;
		TestTrue(TEXT("P0.1: Parses Select splice knot GUID"), Result.IsValid() && FGuid::Parse(Result->GetStringField(TEXT("node_id")), SelectKnotGuid));
		UK2Node_Knot* SelectKnot = Cast<UK2Node_Knot>(FindNode(*Graph, SelectKnotGuid));
		UEdGraphPin* PostSelectReturn = SelectNode->GetReturnValuePin();
		UEdGraphNode* GreaterNode = FindNode(*Graph, GreaterGuid);
		UEdGraphPin* GreaterA = GreaterNode ? FindPin(*GreaterNode, TEXT("A")) : nullptr;
		TestTrue(TEXT("P0.1: Select.ReturnValue stays real and linked through Knot to Greater.A"),
			SelectKnot && PostSelectReturn && GreaterA
			&& PostSelectReturn->PinType.PinCategory == UEdGraphSchema_K2::PC_Real
			&& PostSelectReturn->LinkedTo.Contains(SelectKnot->GetInputPin())
			&& SelectKnot->GetOutputPin()->LinkedTo.Contains(GreaterA));

		// Wave-2: remove_blueprint_reroute_and_reconnect restores direct Select -> Greater link
		TSharedRef<FJsonObject> RemoveKnotReq = BaseInput(AssetPath);
		RemoveKnotReq->SetStringField(TEXT("graph_name"), GraphName);
		RemoveKnotReq->SetStringField(TEXT("node_id"), SelectKnotGuid.ToString(EGuidFormats::DigitsWithHyphens));
		TestTrue(TEXT("Wave-2: remove_blueprint_reroute_and_reconnect succeeds on data knot"),
			VFXForgeBlueprintGraphOperations::RemoveRerouteAndReconnect(RemoveKnotReq, Result));
		TestEqual(TEXT("Wave-2: Reconnect count is 1"), static_cast<int32>(Result->GetNumberField(TEXT("reconnected_count"))), 1);
		TestNull(TEXT("Wave-2: Knot node removed"), FindNode(*Graph, SelectKnotGuid));
		PostSelectReturn = SelectNode->GetReturnValuePin();
		TestTrue(TEXT("Wave-2: Direct Select -> Greater link restored"), PostSelectReturn && GreaterA && PostSelectReturn->LinkedTo.Contains(GreaterA));
	}

	// --- P0.1: Refusal on orphaned pin ---
	{
		UEdGraphNode* GreaterNode = FindNode(*Graph, GreaterGuid);
		UEdGraphPin* GreaterA = GreaterNode ? FindPin(*GreaterNode, TEXT("A")) : nullptr;
		SelectReturn = SelectNode->GetReturnValuePin();
		if (SelectReturn && GreaterA)
		{
			GreaterA->bOrphanedPin = true;
			TSharedRef<FJsonObject> OrphanSplice = BaseInput(AssetPath);
			OrphanSplice->SetStringField(TEXT("graph_name"), GraphName);
			OrphanSplice->SetObjectField(TEXT("from"), MakeEp(SelectNode->NodeGuid, *SelectReturn->PinName.ToString()));
			OrphanSplice->SetObjectField(TEXT("to"), MakeEp(GreaterGuid, TEXT("A")));
			TestFalse(TEXT("P0.1: Splice refuses orphaned pin"), VFXForgeBlueprintGraphOperations::AddRerouteNode(OrphanSplice, Result));
			TestEqual(TEXT("P0.1: Orphan error_code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("ORPHANED_PIN_UNSUPPORTED")));
			TestTrue(TEXT("P0.1: Original link intact after orphan refusal"), SelectReturn->LinkedTo.Contains(GreaterA));
			GreaterA->bOrphanedPin = false;
		}
	}

	// --- P1.1 & P1.3: ConnectPins allow_replace_existing + pin_id disambiguation + InspectGraph metadata ---
	{
		TSharedRef<FJsonObject> NoReplaceReq = BaseInput(AssetPath);
		NoReplaceReq->SetStringField(TEXT("graph_name"), GraphName);
		NoReplaceReq->SetObjectField(TEXT("from"), MakeEp(Entry->NodeGuid, TEXT("InVal")));
		NoReplaceReq->SetObjectField(TEXT("to"), MakeEp(GreaterGuid, TEXT("A")));
		NoReplaceReq->SetBoolField(TEXT("allow_replace_existing"), false);
		TestFalse(TEXT("P1.1: allow_replace_existing=false refuses overwriting occupied input pin"),
			VFXForgeBlueprintGraphOperations::ConnectPins(NoReplaceReq, Result));
		TestEqual(TEXT("P1.1: Refusal code is CONNECTION_WOULD_REPLACE"),
			Result->GetStringField(TEXT("error_code")), FString(TEXT("CONNECTION_WOULD_REPLACE")));

		NoReplaceReq->SetBoolField(TEXT("allow_replace_existing"), true);
		TestTrue(TEXT("P1.1: allow_replace_existing=true replaces existing link"),
			VFXForgeBlueprintGraphOperations::ConnectPins(NoReplaceReq, Result));
		TestEqual(TEXT("P1.1: Reports replaced_link_count=1"),
			static_cast<int32>(Result->GetNumberField(TEXT("replaced_link_count"))), 1);

		// Disambiguate duplicate pin name via pin_id
		UEdGraphNode* GreaterNode = FindNode(*Graph, GreaterGuid);
		UEdGraphPin* RealPinB = GreaterNode ? FindPin(*GreaterNode, TEXT("B")) : nullptr;
		UEdGraphPin* DupPinB = (GreaterNode && RealPinB) ? GreaterNode->CreatePin(EGPD_Input, RealPinB->PinType, RealPinB->PinName) : nullptr;
		TestNotNull(TEXT("P1.3: Creates duplicate pin for disambiguation test"), DupPinB);
		if (RealPinB && DupPinB)
		{
			TSharedRef<FJsonObject> ByPinIdReq = BaseInput(AssetPath);
			ByPinIdReq->SetStringField(TEXT("graph_name"), GraphName);
			ByPinIdReq->SetObjectField(TEXT("from"), MakeEp(Entry->NodeGuid, TEXT("InVal")));
			ByPinIdReq->SetObjectField(TEXT("to"), MakeEpById(GreaterGuid, RealPinB->PinId));
			TestTrue(TEXT("P1.3: ConnectPins resolves exact pin via pin_id despite duplicate pin_name"),
				VFXForgeBlueprintGraphOperations::ConnectPins(ByPinIdReq, Result));
			TestTrue(TEXT("P1.3: Link attached to targeted pin_id"), RealPinB->LinkedTo.Num() == 1 && DupPinB->LinkedTo.Num() == 0);
			GreaterNode->RemovePin(DupPinB);
		}

		// InspectGraph reports hidden/orphaned/width/height
		TSharedRef<FJsonObject> InspectReq = BaseInput(AssetPath);
		InspectReq->SetStringField(TEXT("graph_name"), GraphName);
		TestTrue(TEXT("P1.3: InspectGraph succeeds"), VFXForgeBlueprintGraphOperations::InspectGraph(InspectReq, Result));
		const TArray<TSharedPtr<FJsonValue>>* NodesArr = nullptr;
		TestTrue(TEXT("P1.3: InspectGraph returns nodes"), Result->TryGetArrayField(TEXT("nodes"), NodesArr) && NodesArr && !NodesArr->IsEmpty());
		if (NodesArr && !NodesArr->IsEmpty())
		{
			const TSharedPtr<FJsonObject> FirstNode = (*NodesArr)[0]->AsObject();
			TestTrue(TEXT("P1.3: Node JSON has width & height"), FirstNode->HasField(TEXT("width")) && FirstNode->HasField(TEXT("height")));
			const TArray<TSharedPtr<FJsonValue>>* PinsArr = nullptr;
			if (FirstNode->TryGetArrayField(TEXT("pins"), PinsArr) && PinsArr && !PinsArr->IsEmpty())
			{
				const TSharedPtr<FJsonObject> FirstPin = (*PinsArr)[0]->AsObject();
				TestTrue(TEXT("P1.3: Pin JSON exposes hidden/orphaned/not_connectable"),
					FirstPin->HasField(TEXT("hidden")) && FirstPin->HasField(TEXT("orphaned")) && FirstPin->HasField(TEXT("not_connectable")));
			}
		}
	}

	// --- P0.3: Read-only graph refusal in direct operations & PlanGraphEdit ---
	{
		Graph->bEditable = false;
		ON_SCOPE_EXIT { Graph->bEditable = true; };

		TSharedRef<FJsonObject> RoReroute = BaseInput(AssetPath);
		RoReroute->SetStringField(TEXT("graph_name"), GraphName);
		TestFalse(TEXT("P0.3: AddRerouteNode refuses read-only graph"), VFXForgeBlueprintGraphOperations::AddRerouteNode(RoReroute, Result));
		TestEqual(TEXT("P0.3: AddRerouteNode returns GRAPH_READ_ONLY"), Result->GetStringField(TEXT("error_code")), FString(TEXT("GRAPH_READ_ONLY")));

		TSharedRef<FJsonObject> MoveOp = MakeShared<FJsonObject>();
		MoveOp->SetStringField(TEXT("operation"), TEXT("move_node"));
		MoveOp->SetStringField(TEXT("node_id"), GreaterGuid.ToString(EGuidFormats::DigitsWithHyphens));
		MoveOp->SetNumberField(TEXT("x"), 999);
		MoveOp->SetNumberField(TEXT("y"), 999);
		TSharedRef<FJsonObject> PlanReq = BaseInput(AssetPath);
		PlanReq->SetStringField(TEXT("graph_path"), Graph->GetPathName());
		PlanReq->SetStringField(TEXT("session_id"), TEXT("ro-check"));
		PlanReq->SetArrayField(TEXT("operations"), { MakeShared<FJsonValueObject>(MoveOp) });
		TestFalse(TEXT("P0.3: PlanGraphEdit refuses read-only graph"), VFXForgeBlueprintGraphOperations::PlanGraphEdit(PlanReq, Result));
		TestEqual(TEXT("P0.3: PlanGraphEdit returns GRAPH_READ_ONLY"), Result->GetStringField(TEXT("error_code")), FString(TEXT("GRAPH_READ_ONLY")));
	}

	// --- Wave-2: delete_blueprint_unlinked_node & remove_blueprint_reroute_and_reconnect refusals ---
	{
		// Non-knot refusal
		TSharedRef<FJsonObject> NotKnotReq = BaseInput(AssetPath);
		NotKnotReq->SetStringField(TEXT("graph_name"), GraphName);
		NotKnotReq->SetStringField(TEXT("node_id"), GreaterGuid.ToString(EGuidFormats::DigitsWithHyphens));
		TestFalse(TEXT("Wave-2: RemoveReroute refuses non-knot"), VFXForgeBlueprintGraphOperations::RemoveRerouteAndReconnect(NotKnotReq, Result));
		TestEqual(TEXT("Wave-2: Non-knot error_code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("NODE_NOT_REROUTE")));

		// Linked node refusal
		TSharedRef<FJsonObject> DelLinkedReq = BaseInput(AssetPath);
		DelLinkedReq->SetStringField(TEXT("graph_name"), GraphName);
		DelLinkedReq->SetStringField(TEXT("node_id"), GreaterGuid.ToString(EGuidFormats::DigitsWithHyphens));
		TestFalse(TEXT("Wave-2: DeleteUnlinked refuses linked node"), VFXForgeBlueprintGraphOperations::DeleteUnlinkedNode(DelLinkedReq, Result));
		TestEqual(TEXT("Wave-2: Linked error_code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("NODE_STILL_LINKED")));

		// Entry node refusal (even if unlinked)
		TSharedRef<FJsonObject> DelEntryReq = BaseInput(AssetPath);
		DelEntryReq->SetStringField(TEXT("graph_name"), GraphName);
		DelEntryReq->SetStringField(TEXT("node_id"), Entry->NodeGuid.ToString(EGuidFormats::DigitsWithHyphens));
		TestFalse(TEXT("Wave-2: DeleteUnlinked refuses FunctionEntry"), VFXForgeBlueprintGraphOperations::DeleteUnlinkedNode(DelEntryReq, Result));
		TestEqual(TEXT("Wave-2: FunctionEntry error_code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("NODE_DELETE_FORBIDDEN")));

		// SelectNode is now unlinked after Entry replaced it on Greater.A -> DeleteUnlinked succeeds
		TSharedRef<FJsonObject> DelUnlinkedReq = BaseInput(AssetPath);
		DelUnlinkedReq->SetStringField(TEXT("graph_name"), GraphName);
		DelUnlinkedReq->SetStringField(TEXT("node_id"), SelectNode->NodeGuid.ToString(EGuidFormats::DigitsWithHyphens));
		TestTrue(TEXT("Wave-2: DeleteUnlinked removes unlinked Select node"), VFXForgeBlueprintGraphOperations::DeleteUnlinkedNode(DelUnlinkedReq, Result));
		TestNull(TEXT("Wave-2: Deleted Select node gone from graph"), FindNode(*Graph, SelectNode->NodeGuid));

		// Dangling reroute knot removal
		TSharedRef<FJsonObject> DanglingReq = BaseInput(AssetPath);
		DanglingReq->SetStringField(TEXT("graph_name"), GraphName);
		DanglingReq->SetNumberField(TEXT("x"), 50);
		DanglingReq->SetNumberField(TEXT("y"), 50);
		TestTrue(TEXT("Creates dangling knot"), VFXForgeBlueprintGraphOperations::AddRerouteNode(DanglingReq, Result));
		const FString DanglingId = Result->GetStringField(TEXT("node_id"));
		TSharedRef<FJsonObject> RemoveDangling = BaseInput(AssetPath);
		RemoveDangling->SetStringField(TEXT("graph_name"), GraphName);
		RemoveDangling->SetStringField(TEXT("node_id"), DanglingId);
		TestTrue(TEXT("Wave-2: Removes dangling knot"), VFXForgeBlueprintGraphOperations::RemoveRerouteAndReconnect(RemoveDangling, Result));
		TestEqual(TEXT("Wave-2: Dangling knot reconnected_count=0"), static_cast<int32>(Result->GetNumberField(TEXT("reconnected_count"))), 0);
	}

	// --- Wave-2: upsert_blueprint_comment_box (wrap_node_ids + update existing) ---
	FGuid CommentGuid;
	int32 SavedCommentX = 0, SavedCommentY = 0, SavedCommentW = 0, SavedCommentH = 0;
	{
		TSharedRef<FJsonObject> UpsertReq = BaseInput(AssetPath);
		UpsertReq->SetStringField(TEXT("graph_name"), GraphName);
		UpsertReq->SetStringField(TEXT("comment"), TEXT("Comparison Logic"));
		UpsertReq->SetArrayField(TEXT("wrap_node_ids"), {
			MakeShared<FJsonValueString>(Entry->NodeGuid.ToString(EGuidFormats::DigitsWithHyphens)),
			MakeShared<FJsonValueString>(GreaterGuid.ToString(EGuidFormats::DigitsWithHyphens))
		});
		UpsertReq->SetNumberField(TEXT("padding"), 60);
		TSharedRef<FJsonObject> Color = MakeShared<FJsonObject>();
		Color->SetNumberField(TEXT("r"), 0.1);
		Color->SetNumberField(TEXT("g"), 0.4);
		Color->SetNumberField(TEXT("b"), 0.8);
		UpsertReq->SetObjectField(TEXT("color"), Color);
		TestTrue(TEXT("Wave-2: Creates comment box wrapping nodes"), VFXForgeBlueprintGraphOperations::UpsertCommentBox(UpsertReq, Result));
		TestTrue(TEXT("Wave-2: created_new=true"), Result->GetBoolField(TEXT("created_new")));
		TestTrue(TEXT("Wave-2: Parses comment GUID"), FGuid::Parse(Result->GetStringField(TEXT("node_id")), CommentGuid));

		// Update existing comment box
		TSharedRef<FJsonObject> UpdateReq = BaseInput(AssetPath);
		UpdateReq->SetStringField(TEXT("graph_name"), GraphName);
		UpdateReq->SetStringField(TEXT("node_id"), CommentGuid.ToString(EGuidFormats::DigitsWithHyphens));
		UpdateReq->SetStringField(TEXT("comment"), TEXT("Comparison Logic (Updated)"));
		UpdateReq->SetNumberField(TEXT("width"), 900);
		UpdateReq->SetNumberField(TEXT("height"), 420);
		TestTrue(TEXT("Wave-2: Updates existing comment box"), VFXForgeBlueprintGraphOperations::UpsertCommentBox(UpdateReq, Result));
		TestFalse(TEXT("Wave-2: created_new=false on update"), Result->GetBoolField(TEXT("created_new")));
		UEdGraphNode_Comment* CommentNode = Cast<UEdGraphNode_Comment>(FindNode(*Graph, CommentGuid));
		TestNotNull(TEXT("Wave-2: Comment node exists"), CommentNode);
		if (CommentNode)
		{
			TestEqual(TEXT("Wave-2: Comment text updated"), CommentNode->NodeComment, FString(TEXT("Comparison Logic (Updated)")));
			TestEqual(TEXT("Wave-2: Comment width updated"), CommentNode->NodeWidth, 900);
			TestEqual(TEXT("Wave-2: Comment height updated"), CommentNode->NodeHeight, 420);
			SavedCommentX = CommentNode->NodePosX;
			SavedCommentY = CommentNode->NodePosY;
			SavedCommentW = CommentNode->NodeWidth;
			SavedCommentH = CommentNode->NodeHeight;
		}
	}

	// --- P1.4 & P0.2: ArrangeGraphs preserves Comments & Reroutes, separates islands, skips cycles, and honors SkipSave under SaveOnCompile=Always ---
	{
		// Add a hand-placed reroute knot to verify preserve_reroutes=true keeps its coordinates
		TSharedRef<FJsonObject> FixedKnotReq = BaseInput(AssetPath);
		FixedKnotReq->SetStringField(TEXT("graph_name"), GraphName);
		FixedKnotReq->SetNumberField(TEXT("x"), 777);
		FixedKnotReq->SetNumberField(TEXT("y"), 333);
		TestTrue(TEXT("Adds hand-placed knot"), VFXForgeBlueprintGraphOperations::AddRerouteNode(FixedKnotReq, Result));
		FGuid FixedKnotGuid;
		FGuid::Parse(Result->GetStringField(TEXT("node_id")), FixedKnotGuid);

		// Add a second independent component (two branches wired in a cycle A -> B -> A) to verify island separation & cycle skipping
		const FGuid CycAGuid(0xC1111111, 0x11111111, 0x11111111, 0x11111111);
		const FGuid CycBGuid(0xC2222222, 0x22222222, 0x22222222, 0x22222222);
		TestTrue(TEXT("Adds Cycle A branch"), AddNode(CycAGuid, TEXT("branch"), 100, 1200));
		TestTrue(TEXT("Adds Cycle B branch"), AddNode(CycBGuid, TEXT("branch"), 500, 1200));
		TestTrue(TEXT("Wires Cycle A.then -> B.execute"), Connect(AssetPath, GraphName, CycAGuid, UEdGraphSchema_K2::PN_Then, CycBGuid, UEdGraphSchema_K2::PN_Execute, Result));
		TestTrue(TEXT("Wires Cycle B.then -> A.execute"), Connect(AssetPath, GraphName, CycBGuid, UEdGraphSchema_K2::PN_Then, CycAGuid, UEdGraphSchema_K2::PN_Execute, Result));

		// P0.2: Enable SaveOnCompile=Always to verify SkipSave prevents saving on save_asset=false.
		// Use a real in-memory /Game/ package (GetTransientPackage ignores MarkPackageDirty) and verify zero disk write.
		UBlueprintEditorSettings* BpSettings = GetMutableDefault<UBlueprintEditorSettings>();
		const TEnumAsByte<ESaveOnCompile> PrevSaveOnCompile = BpSettings ? BpSettings->SaveOnCompile.GetValue() : SoC_Never;
		if (BpSettings) BpSettings->SaveOnCompile = SoC_Always;
		ON_SCOPE_EXIT
		{
			if (BpSettings) BpSettings->SaveOnCompile = PrevSaveOnCompile;
		};

		TSharedRef<FJsonObject> ArrangeReq = BaseInput(AssetPath);
		ArrangeReq->SetStringField(TEXT("graph_name"), GraphName);
		ArrangeReq->SetBoolField(TEXT("save_asset"), false);
		TestTrue(TEXT("P1.4/P0.2: ArrangeGraphs succeeds with save_asset=false under SaveOnCompile=Always"),
			VFXForgeBlueprintGraphOperations::ArrangeGraphs(ArrangeReq, Result));
		TestFalse(TEXT("P0.2: ArrangeGraphs reports saved=false"), Result->GetBoolField(TEXT("saved")));
		TestEqual(TEXT("P1.4: Detects and skips 1 cyclic component"),
			static_cast<int32>(Result->GetNumberField(TEXT("skipped_cyclic_component_count"))), 1);

		// Verify Comment Box & Fixed Knot were untouched
		if (UEdGraphNode_Comment* CommentNode = Cast<UEdGraphNode_Comment>(FindNode(*Graph, CommentGuid)))
		{
			TestEqual(TEXT("P1.4: Comment X preserved"), CommentNode->NodePosX, SavedCommentX);
			TestEqual(TEXT("P1.4: Comment Y preserved"), CommentNode->NodePosY, SavedCommentY);
			TestEqual(TEXT("P1.4: Comment width preserved"), CommentNode->NodeWidth, SavedCommentW);
			TestEqual(TEXT("P1.4: Comment height preserved"), CommentNode->NodeHeight, SavedCommentH);
		}
		if (UEdGraphNode* FixedKnot = FindNode(*Graph, FixedKnotGuid))
		{
			TestEqual(TEXT("P1.4: Hand-placed Reroute X preserved"), FixedKnot->NodePosX, 777);
			TestEqual(TEXT("P1.4: Hand-placed Reroute Y preserved"), FixedKnot->NodePosY, 333);
		}
		// Verify cyclic island nodes were not shuffled to Y=0
		if (UEdGraphNode* CycA = FindNode(*Graph, CycAGuid))
		{
			TestEqual(TEXT("P1.4: Cyclic node A kept original X"), CycA->NodePosX, 100);
			TestEqual(TEXT("P1.4: Cyclic node A kept original Y"), CycA->NodePosY, 1200);
		}

		// Real non-transient /Game/ in-memory package check for SaveOnCompile=Always + SkipSave
		const FString SyntheticPkgName = FString::Printf(TEXT("/Game/__VFXForgeTest_SkipSave_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
		UPackage* SyntheticPkg = CreatePackage(*SyntheticPkgName);
		UBlueprint* SyntheticBp = SyntheticPkg
			? FKismetEditorUtilities::CreateBlueprint(AActor::StaticClass(), SyntheticPkg, TEXT("BP_SkipSaveProbe"), BPTYPE_Normal, TEXT("VFXForgeBlueprintGraphTests"))
			: nullptr;
		TestNotNull(TEXT("P0.2: Creates synthetic /Game/ package Blueprint"), SyntheticBp);
		if (SyntheticBp && SyntheticPkg)
		{
			SyntheticPkg->MarkPackageDirty();
			TestTrue(TEXT("P0.2: Synthetic package starts dirty"), SyntheticPkg->IsDirty());

			TSharedRef<FJsonObject> SynthArrange = BaseInput(SyntheticBp->GetPathName());
			SynthArrange->SetBoolField(TEXT("save_asset"), false);
			TestTrue(TEXT("P0.2: ArrangeGraphs(save_asset=false) succeeds on /Game/ package under SaveOnCompile=Always"),
				VFXForgeBlueprintGraphOperations::ArrangeGraphs(SynthArrange, Result));
			TestFalse(TEXT("P0.2: Synthetic ArrangeGraphs reports saved=false"), Result->GetBoolField(TEXT("saved")));
			TestTrue(TEXT("P0.2: Synthetic package remains dirty after ArrangeGraphs(save_asset=false)"), SyntheticPkg->IsDirty());
			TestFalse(TEXT("P0.2: No .uasset written to disk after ArrangeGraphs(save_asset=false)"), FPackageName::DoesPackageExist(SyntheticPkgName));

			TestTrue(TEXT("P0.2: CompileBlueprint succeeds under SaveOnCompile=Always"),
				VFXForgeBlueprintGraphOperations::CompileBlueprint(BaseInput(SyntheticBp->GetPathName()), Result));
			TestTrue(TEXT("P0.2: Synthetic package remains dirty after CompileBlueprint (SkipSave)"), SyntheticPkg->IsDirty());
			TestFalse(TEXT("P0.2: No .uasset written to disk after CompileBlueprint"), FPackageName::DoesPackageExist(SyntheticPkgName));

			SyntheticBp->ClearFlags(RF_Public | RF_Standalone);
			SyntheticBp->MarkAsGarbage();
			SyntheticPkg->SetDirtyFlag(false);
			SyntheticPkg->MarkAsGarbage();
		}
	}

	// --- Wave-2: save_blueprint strictly rejects non-/Game/ transient packages ---
	{
		TSharedRef<FJsonObject> SaveReq = BaseInput(AssetPath);
		TestFalse(TEXT("Wave-2: SaveBlueprint rejects transient non-/Game/ package"),
			VFXForgeBlueprintGraphOperations::SaveBlueprint(SaveReq, Result));
		TestEqual(TEXT("Wave-2: SaveBlueprint returns TARGET_NOT_PROJECT_ASSET"),
			Result->GetStringField(TEXT("error_code")), FString(TEXT("TARGET_NOT_PROJECT_ASSET")));
	}

	Blueprint->ClearFlags(RF_Public | RF_Standalone);
	Blueprint->MarkAsGarbage();
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeBlueprintWave3ProductionHardeningTest,
	"VFXForge.Blueprint.Wave3ProductionHardening",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeBlueprintWave3ProductionHardeningTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(
		AActor::StaticClass(),
		GetTransientPackage(),
		MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("BP_VFXForgeWave3Probe")),
		BPTYPE_Normal,
		TEXT("VFXForgeBlueprintGraphTests"));
	TestNotNull(TEXT("Creates Wave-3 Blueprint"), Blueprint);
	if (!Blueprint) return false;

	const FString AssetPath = Blueprint->GetPathName();
	const FString GraphName(TEXT("Wave3Func"));
	TSharedPtr<FJsonObject> Result;
	{
		TSharedRef<FJsonObject> Ensure = BaseInput(AssetPath);
		Ensure->SetStringField(TEXT("function_name"), GraphName);
		TestTrue(TEXT("Creates Wave3Func"), VFXForgeBlueprintGraphOperations::EnsureFunctionGraph(Ensure, Result));
		TSharedRef<FJsonObject> AddIn = BaseInput(AssetPath);
		AddIn->SetStringField(TEXT("graph_name"), GraphName);
		AddIn->SetStringField(TEXT("parameter_name"), TEXT("FloatVal"));
		AddIn->SetStringField(TEXT("parameter_type"), TEXT("float"));
		TestTrue(TEXT("Adds FloatVal input"), VFXForgeBlueprintGraphOperations::AddFunctionInput(AddIn, Result));
	}
	UEdGraph* Graph = nullptr;
	for (UEdGraph* G : Blueprint->FunctionGraphs) if (G && G->GetName() == GraphName) { Graph = G; break; }
	TestNotNull(TEXT("Finds Wave3Func"), Graph);
	if (!Graph) return false;
	UK2Node_FunctionEntry* Entry = nullptr;
	for (UEdGraphNode* N : Graph->Nodes) { Entry = Cast<UK2Node_FunctionEntry>(N); if (Entry) break; }
	TestNotNull(TEXT("Finds Entry"), Entry);
	if (!Entry) return false;

	auto MakeEp = [](const FGuid& Id, const TCHAR* Pin)
	{
		TSharedRef<FJsonObject> Ep = MakeShared<FJsonObject>();
		Ep->SetStringField(TEXT("node_id"), Id.ToString(EGuidFormats::DigitsWithHyphens));
		Ep->SetStringField(TEXT("pin_name"), Pin);
		return Ep;
	};
	auto AddNode = [&](const FGuid& Id, const TCHAR* Type, int32 X, int32 Y)
	{
		TSharedRef<FJsonObject> Req = BaseInput(AssetPath);
		Req->SetStringField(TEXT("graph_name"), GraphName);
		Req->SetStringField(TEXT("node_id"), Id.ToString(EGuidFormats::DigitsWithHyphens));
		Req->SetStringField(TEXT("node_type"), Type);
		const bool bOk = VFXForgeBlueprintGraphOperations::AddK2Node(Req, Result);
		if (UEdGraphNode* N = FindNode(*Graph, Id)) { N->NodePosX = X; N->NodePosY = Y; }
		return bOk;
	};

	// --- P0.C: ConnectPins allow_replace_existing=false must block conversion autowire replacement & count actual replaced links ---
	{
		const FGuid PrintGuid(0xD1111111, 0x11111111, 0x11111111, 0x11111111);
		const FGuid DisplayNameGuid(0xD2222222, 0x22222222, 0x22222222, 0x22222222);
		{
			TSharedRef<FJsonObject> PrintReq = BaseInput(AssetPath);
			PrintReq->SetStringField(TEXT("graph_name"), GraphName);
			PrintReq->SetStringField(TEXT("node_id"), PrintGuid.ToString(EGuidFormats::DigitsWithHyphens));
			PrintReq->SetStringField(TEXT("node_type"), TEXT("call_function"));
			PrintReq->SetStringField(TEXT("function_owner_class"), TEXT("/Script/Engine.KismetSystemLibrary"));
			PrintReq->SetStringField(TEXT("function_name"), TEXT("PrintString"));
			TestTrue(TEXT("Adds PrintString node"), VFXForgeBlueprintGraphOperations::AddK2Node(PrintReq, Result));

			TSharedRef<FJsonObject> NameReq = BaseInput(AssetPath);
			NameReq->SetStringField(TEXT("graph_name"), GraphName);
			NameReq->SetStringField(TEXT("node_id"), DisplayNameGuid.ToString(EGuidFormats::DigitsWithHyphens));
			NameReq->SetStringField(TEXT("node_type"), TEXT("call_function"));
			NameReq->SetStringField(TEXT("function_owner_class"), TEXT("/Script/Engine.KismetSystemLibrary"));
			NameReq->SetStringField(TEXT("function_name"), TEXT("GetDisplayName"));
			TestTrue(TEXT("Adds GetDisplayName (FString return) node"), VFXForgeBlueprintGraphOperations::AddK2Node(NameReq, Result));
		}
		TestTrue(TEXT("Wires GetDisplayName.ReturnValue -> PrintString.InString"),
			Connect(AssetPath, GraphName, DisplayNameGuid, TEXT("ReturnValue"), PrintGuid, TEXT("InString"), Result));
		UEdGraphNode* PrintNode = FindNode(*Graph, PrintGuid);
		UEdGraphNode* NameNode = FindNode(*Graph, DisplayNameGuid);
		UEdGraphPin* InStringPin = PrintNode ? FindPin(*PrintNode, TEXT("InString")) : nullptr;
		UEdGraphPin* NameReturnPin = NameNode ? FindPin(*NameNode, TEXT("ReturnValue")) : nullptr;
		TestTrue(TEXT("PrintString.InString linked to GetDisplayName"), InStringPin && NameReturnPin && InStringPin->LinkedTo.Contains(NameReturnPin));

		const int32 NodesBeforeConv = Graph->Nodes.Num();
		TSharedRef<FJsonObject> ConvNoReplace = BaseInput(AssetPath);
		ConvNoReplace->SetStringField(TEXT("graph_name"), GraphName);
		ConvNoReplace->SetObjectField(TEXT("from"), MakeEp(Entry->NodeGuid, TEXT("FloatVal")));
		ConvNoReplace->SetObjectField(TEXT("to"), MakeEp(PrintGuid, TEXT("InString")));
		ConvNoReplace->SetBoolField(TEXT("allow_replace_existing"), false);
		ConvNoReplace->SetBoolField(TEXT("allow_conversion_node"), true);
		TestFalse(TEXT("P0.C: allow_replace_existing=false refuses float->string conversion onto occupied input"),
			VFXForgeBlueprintGraphOperations::ConnectPins(ConvNoReplace, Result));
		TestEqual(TEXT("P0.C: Error code is CONNECTION_WOULD_REPLACE"), Result->GetStringField(TEXT("error_code")), FString(TEXT("CONNECTION_WOULD_REPLACE")));
		TestEqual(TEXT("P0.C: Zero conversion nodes spawned on refusal"), Graph->Nodes.Num(), NodesBeforeConv);
		TestTrue(TEXT("P0.C: Original string link preserved after refusal"), InStringPin && NameReturnPin && InStringPin->LinkedTo.Contains(NameReturnPin));

		// Now allow_replace_existing=true -> spawns converter AND accurately reports replaced_link_count=1
		ConvNoReplace->SetBoolField(TEXT("allow_replace_existing"), true);
		TestTrue(TEXT("P0.C: allow_replace_existing=true permits float->string conversion"),
			VFXForgeBlueprintGraphOperations::ConnectPins(ConvNoReplace, Result));
		TestEqual(TEXT("P0.C: Reports actual replaced_link_count=1 (diff-based)"),
			static_cast<int32>(Result->GetNumberField(TEXT("replaced_link_count"))), 1);
		TestTrue(TEXT("P0.C: Reports created conversion node"),
			Result->GetArrayField(TEXT("created_conversion_node_ids")).Num() >= 1);
	}

	// --- P0.A & P1.4: Self-loop via Knot (Branch.then -> Knot -> Branch.execute) ---
	{
		const FGuid LoopBranchGuid(0xD3333333, 0x33333333, 0x33333333, 0x33333333);
		const FGuid LoopKnotGuid(0xD4444444, 0x44444444, 0x44444444, 0x44444444);
		TestTrue(TEXT("Adds self-loop Branch"), AddNode(LoopBranchGuid, TEXT("branch"), 2000, 2000));
		TestTrue(TEXT("Adds self-loop Knot"), AddNode(LoopKnotGuid, TEXT("reroute"), 2200, 2000));
		TestTrue(TEXT("Wires Branch.then -> Knot.InputPin"),
			Connect(AssetPath, GraphName, LoopBranchGuid, UEdGraphSchema_K2::PN_Then, LoopKnotGuid, TEXT("InputPin"), Result));
		TestTrue(TEXT("Wires Knot.OutputPin -> Branch.execute"),
			Connect(AssetPath, GraphName, LoopKnotGuid, TEXT("OutputPin"), LoopBranchGuid, UEdGraphSchema_K2::PN_Execute, Result));

		// P0.A: RemoveRerouteAndReconnect MUST refuse creating a same-node direct link
		TSharedRef<FJsonObject> RemLoop = BaseInput(AssetPath);
		RemLoop->SetStringField(TEXT("graph_name"), GraphName);
		RemLoop->SetStringField(TEXT("node_id"), LoopKnotGuid.ToString(EGuidFormats::DigitsWithHyphens));
		TestFalse(TEXT("P0.A: RemoveReroute refuses self-loop onto same node"),
			VFXForgeBlueprintGraphOperations::RemoveRerouteAndReconnect(RemLoop, Result));
		TestEqual(TEXT("P0.A: Self-loop error_code is SELF_LOOP_UNSUPPORTED"),
			Result->GetStringField(TEXT("error_code")), FString(TEXT("SELF_LOOP_UNSUPPORTED")));
		TestNotNull(TEXT("P0.A: Knot remains intact after refusal"), FindNode(*Graph, LoopKnotGuid));

		// P1.4: ArrangeGraphs detects self-cycle through Knot and skips moving Branch
		TSharedRef<FJsonObject> ArrangeLoop = BaseInput(AssetPath);
		ArrangeLoop->SetStringField(TEXT("graph_name"), GraphName);
		ArrangeLoop->SetBoolField(TEXT("save_asset"), false);
		ArrangeLoop->SetArrayField(TEXT("node_ids"), { MakeShared<FJsonValueString>(LoopBranchGuid.ToString(EGuidFormats::DigitsWithHyphens)) });
		TestTrue(TEXT("P1.4: ArrangeGraphs runs on self-cyclic selection"), VFXForgeBlueprintGraphOperations::ArrangeGraphs(ArrangeLoop, Result));
		TestEqual(TEXT("P1.4: Self-cycle through unselected Knot counted as skipped cycle"),
			static_cast<int32>(Result->GetNumberField(TEXT("skipped_cyclic_component_count"))), 1);
		if (UEdGraphNode* B = FindNode(*Graph, LoopBranchGuid))
		{
			TestEqual(TEXT("P1.4: Self-cyclic Branch kept X=2000"), B->NodePosX, 2000);
			TestEqual(TEXT("P1.4: Self-cyclic Branch kept Y=2000"), B->NodePosY, 2000);
		}
	}

	// --- P1.4: ArrangeGraphs with node_ids subset stays anchored at selection origin (does not jump to 0,0) ---
	{
		const FGuid AnchorBranchGuid(0xD5555555, 0x55555555, 0x55555555, 0x55555555);
		TestTrue(TEXT("Adds anchored Branch at (2400, 1800)"), AddNode(AnchorBranchGuid, TEXT("branch"), 2400, 1800));
		TSharedRef<FJsonObject> ArrangeSub = BaseInput(AssetPath);
		ArrangeSub->SetStringField(TEXT("graph_name"), GraphName);
		ArrangeSub->SetBoolField(TEXT("save_asset"), false);
		ArrangeSub->SetArrayField(TEXT("node_ids"), { MakeShared<FJsonValueString>(AnchorBranchGuid.ToString(EGuidFormats::DigitsWithHyphens)) });
		TestTrue(TEXT("P1.4: Subset ArrangeGraphs succeeds"), VFXForgeBlueprintGraphOperations::ArrangeGraphs(ArrangeSub, Result));
		if (UEdGraphNode* AnchorNode = FindNode(*Graph, AnchorBranchGuid))
		{
			TestEqual(TEXT("P1.4: Subset node stayed anchored at X=2400"), AnchorNode->NodePosX, 2400);
			TestEqual(TEXT("P1.4: Subset node stayed anchored at Y=1800"), AnchorNode->NodePosY, 1800);
		}
	}

	// --- P0.B: DeleteUnlinkedNode refuses Event, Timeline, Tunnel ---
	{
		UEdGraph* EventGraph = FBlueprintEditorUtils::FindEventGraph(Blueprint);
		TestNotNull(TEXT("Finds EventGraph"), EventGraph);
		if (EventGraph)
		{
			TSharedRef<FJsonObject> BpEv = BaseInput(AssetPath);
			TestTrue(TEXT("Ensures BeginPlay"), VFXForgeBlueprintGraphOperations::EnsureBeginPlayEvent(BpEv, Result));
			const FString BeginPlayId = Result->GetStringField(TEXT("event_node_id"));

			TSharedRef<FJsonObject> DelEvent = BaseInput(AssetPath);
			DelEvent->SetStringField(TEXT("graph_name"), EventGraph->GetName());
			DelEvent->SetStringField(TEXT("node_id"), BeginPlayId);
			TestFalse(TEXT("P0.B: DeleteUnlinked refuses unlinked UK2Node_Event"),
				VFXForgeBlueprintGraphOperations::DeleteUnlinkedNode(DelEvent, Result));
			TestEqual(TEXT("P0.B: Event refusal error_code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("NODE_DELETE_FORBIDDEN")));

			UK2Node_Timeline* Timeline = NewObject<UK2Node_Timeline>(EventGraph, NAME_None, RF_Transactional);
			Timeline->CreateNewGuid();
			EventGraph->AddNode(Timeline, false, false);
			Timeline->AllocateDefaultPins();
			TSharedRef<FJsonObject> DelTl = BaseInput(AssetPath);
			DelTl->SetStringField(TEXT("graph_name"), EventGraph->GetName());
			DelTl->SetStringField(TEXT("node_id"), Timeline->NodeGuid.ToString(EGuidFormats::DigitsWithHyphens));
			TestFalse(TEXT("P0.B: DeleteUnlinked refuses unlinked UK2Node_Timeline"),
				VFXForgeBlueprintGraphOperations::DeleteUnlinkedNode(DelTl, Result));
			TestEqual(TEXT("P0.B: Timeline refusal error_code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("NODE_DELETE_FORBIDDEN")));

			UK2Node_Tunnel* Tunnel = NewObject<UK2Node_Tunnel>(EventGraph, NAME_None, RF_Transactional);
			Tunnel->CreateNewGuid();
			EventGraph->AddNode(Tunnel, false, false);
			Tunnel->AllocateDefaultPins();
			TSharedRef<FJsonObject> DelTunnel = BaseInput(AssetPath);
			DelTunnel->SetStringField(TEXT("graph_name"), EventGraph->GetName());
			DelTunnel->SetStringField(TEXT("node_id"), Tunnel->NodeGuid.ToString(EGuidFormats::DigitsWithHyphens));
			TestFalse(TEXT("P0.B: DeleteUnlinked refuses unlinked UK2Node_Tunnel"),
				VFXForgeBlueprintGraphOperations::DeleteUnlinkedNode(DelTunnel, Result));
			TestEqual(TEXT("P0.B: Tunnel refusal error_code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("NODE_DELETE_FORBIDDEN")));

			// P0.3: EnsureBeginPlayEvent refuses read-only EventGraph
			EventGraph->bEditable = false;
			ON_SCOPE_EXIT { EventGraph->bEditable = true; };
			TestFalse(TEXT("P0.3: EnsureBeginPlayEvent refuses read-only EventGraph"),
				VFXForgeBlueprintGraphOperations::EnsureBeginPlayEvent(BaseInput(AssetPath), Result));
			TestEqual(TEXT("P0.3: EnsureBeginPlayEvent error_code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("GRAPH_READ_ONLY")));
		}
	}

	// --- P0.3: ApplyGraphEdit re-checks GRAPH_READ_ONLY after plan creation ---
	{
		const FGuid MoveBranchGuid(0xD6666666, 0x66666666, 0x66666666, 0x66666666);
		TestTrue(TEXT("Adds branch for ticket read-only test"), AddNode(MoveBranchGuid, TEXT("branch"), 100, 500));
		TSharedRef<FJsonObject> MoveOp = MakeShared<FJsonObject>();
		MoveOp->SetStringField(TEXT("operation"), TEXT("move_node"));
		MoveOp->SetStringField(TEXT("node_id"), MoveBranchGuid.ToString(EGuidFormats::DigitsWithHyphens));
		MoveOp->SetNumberField(TEXT("x"), 900);
		MoveOp->SetNumberField(TEXT("y"), 900);
		TSharedRef<FJsonObject> PlanReq = BaseInput(AssetPath);
		PlanReq->SetStringField(TEXT("graph_path"), Graph->GetPathName());
		PlanReq->SetStringField(TEXT("session_id"), TEXT("wave3-ro-apply"));
		PlanReq->SetArrayField(TEXT("operations"), { MakeShared<FJsonValueObject>(MoveOp) });
		TestTrue(TEXT("P0.3: PlanGraphEdit succeeds while editable"), VFXForgeBlueprintGraphOperations::PlanGraphEdit(PlanReq, Result));
		const FString PlanId = Result->GetStringField(TEXT("plan_id"));

		Graph->bEditable = false;
		ON_SCOPE_EXIT { Graph->bEditable = true; };
		TSharedRef<FJsonObject> ApplyReq = BaseInput(AssetPath);
		ApplyReq->SetStringField(TEXT("graph_path"), Graph->GetPathName());
		ApplyReq->SetStringField(TEXT("session_id"), TEXT("wave3-ro-apply"));
		ApplyReq->SetStringField(TEXT("plan_id"), PlanId);
		ApplyReq->SetBoolField(TEXT("approved"), true);
		TestFalse(TEXT("P0.3: ApplyGraphEdit refuses when graph became read-only"), VFXForgeBlueprintGraphOperations::ApplyGraphEdit(ApplyReq, Result));
		TestEqual(TEXT("P0.3: ApplyGraphEdit returns GRAPH_READ_ONLY"), Result->GetStringField(TEXT("error_code")), FString(TEXT("GRAPH_READ_ONLY")));
		if (UEdGraphNode* N = FindNode(*Graph, MoveBranchGuid))
		{
			TestEqual(TEXT("P0.3: Node X untouched after read-only apply refusal"), N->NodePosX, 100);
		}
	}

	// --- P1.3: SetPinDefault by pin_id + Comment move_mode + InspectGraph package_revision & parent_pin_id ---
	{
		const FGuid DefGreaterGuid(0xD7777777, 0x77777777, 0x77777777, 0x77777777);
		TestTrue(TEXT("Adds Greater for pin_id default test"), AddNode(DefGreaterGuid, TEXT("float_greater_than"), 300, 700));
		UEdGraphNode* GNode = FindNode(*Graph, DefGreaterGuid);
		UEdGraphPin* PinB = GNode ? FindPin(*GNode, TEXT("B")) : nullptr;
		UEdGraphPin* DupPinB = (GNode && PinB) ? GNode->CreatePin(EGPD_Input, PinB->PinType, PinB->PinName) : nullptr;
		if (PinB && DupPinB)
		{
			TSharedRef<FJsonObject> SetDefReq = BaseInput(AssetPath);
			SetDefReq->SetStringField(TEXT("graph_path"), Graph->GetPathName());
			SetDefReq->SetStringField(TEXT("node_id"), DefGreaterGuid.ToString(EGuidFormats::DigitsWithHyphens));
			SetDefReq->SetStringField(TEXT("pin_id"), PinB->PinId.ToString(EGuidFormats::DigitsWithHyphens));
			SetDefReq->SetStringField(TEXT("value"), TEXT("42.5"));
			TestTrue(TEXT("P1.3: SetPinDefault resolves exact pin via pin_id despite duplicate pin_name"),
				VFXForgeBlueprintGraphOperations::SetPinDefault(SetDefReq, Result));
			TestEqual(TEXT("P1.3: Targeted pin received default"), PinB->DefaultValue, FString(TEXT("42.5")));
			GNode->RemovePin(DupPinB);
		}

		// Comment Box move_mode
		TSharedRef<FJsonObject> CmtReq = BaseInput(AssetPath);
		CmtReq->SetStringField(TEXT("graph_name"), GraphName);
		CmtReq->SetStringField(TEXT("comment"), TEXT("Group Mode Box"));
		CmtReq->SetStringField(TEXT("move_mode"), TEXT("group_movement"));
		TestTrue(TEXT("P1: UpsertCommentBox accepts move_mode=group_movement"), VFXForgeBlueprintGraphOperations::UpsertCommentBox(CmtReq, Result));
		TestEqual(TEXT("P1: Receipt echoes group_movement"), Result->GetStringField(TEXT("move_mode")), FString(TEXT("group_movement")));

		// InspectGraph reports package_revision and pin parent_pin_id
		TSharedRef<FJsonObject> InspReq = BaseInput(AssetPath);
		InspReq->SetStringField(TEXT("graph_name"), GraphName);
		TestTrue(TEXT("P1: InspectGraph succeeds"), VFXForgeBlueprintGraphOperations::InspectGraph(InspReq, Result));
		TestTrue(TEXT("P1: InspectGraph reports non-empty package_revision"),
			Result->HasField(TEXT("package_revision")) && !Result->GetStringField(TEXT("package_revision")).IsEmpty());
		const TArray<TSharedPtr<FJsonValue>>& NodesArr = Result->GetArrayField(TEXT("nodes"));
		if (!NodesArr.IsEmpty())
		{
			const TArray<TSharedPtr<FJsonValue>>& PinsArr = NodesArr[0]->AsObject()->GetArrayField(TEXT("pins"));
			if (!PinsArr.IsEmpty())
			{
				TestTrue(TEXT("P1.3: Pin JSON exposes parent_pin_id"), PinsArr[0]->AsObject()->HasField(TEXT("parent_pin_id")));
			}
		}
	}

	// --- P1: SaveBlueprint expected_package_revision detects edits in ANOTHER graph & refuses save ---
	{
		const FString SyntheticPkgName = FString::Printf(TEXT("/Game/__VFXForgeTest_PkgRev_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
		UPackage* SyntheticPkg = CreatePackage(*SyntheticPkgName);
		UBlueprint* SyntheticBp = SyntheticPkg
			? FKismetEditorUtilities::CreateBlueprint(AActor::StaticClass(), SyntheticPkg, TEXT("BP_PkgRevProbe"), BPTYPE_Normal, TEXT("VFXForgeBlueprintGraphTests"))
			: nullptr;
		TestNotNull(TEXT("P1: Creates synthetic /Game/ BP for package_revision test"), SyntheticBp);
		if (SyntheticBp && SyntheticPkg)
		{
			const FString SynthPath = SyntheticBp->GetPathName();
			TSharedRef<FJsonObject> EnsureOther = BaseInput(SynthPath);
			EnsureOther->SetStringField(TEXT("function_name"), TEXT("OtherGraph"));
			TestTrue(TEXT("Creates OtherGraph"), VFXForgeBlueprintGraphOperations::EnsureFunctionGraph(EnsureOther, Result));

			// Read EventGraph's graph_revision + whole-package package_revision
			TSharedRef<FJsonObject> InspEv = BaseInput(SynthPath);
			InspEv->SetStringField(TEXT("graph_name"), TEXT("EventGraph"));
			TestTrue(TEXT("Inspects EventGraph"), VFXForgeBlueprintGraphOperations::InspectGraph(InspEv, Result));
			const FString ObservedGraphRev = Result->GetStringField(TEXT("graph_revision"));
			const FString ObservedPkgRev = Result->GetStringField(TEXT("package_revision"));

			// Concurrent edit in OtherGraph (EventGraph is UNCHANGED!)
			TSharedRef<FJsonObject> AddOtherNode = BaseInput(SynthPath);
			AddOtherNode->SetStringField(TEXT("graph_name"), TEXT("OtherGraph"));
			AddOtherNode->SetStringField(TEXT("node_id"), FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphens));
			AddOtherNode->SetStringField(TEXT("node_type"), TEXT("branch"));
			TestTrue(TEXT("Simulates concurrent edit in OtherGraph"), VFXForgeBlueprintGraphOperations::AddK2Node(AddOtherNode, Result));
			SyntheticPkg->MarkPackageDirty();

			// SaveBlueprint without expected_package_revision MUST refuse with PACKAGE_REVISION_REQUIRED
			TSharedRef<FJsonObject> SaveMissingRev = BaseInput(SynthPath);
			TestFalse(TEXT("Wave-4: SaveBlueprint refuses when expected_package_revision is omitted"),
				VFXForgeBlueprintGraphOperations::SaveBlueprint(SaveMissingRev, Result));
			TestEqual(TEXT("Wave-4: Missing package revision error_code"),
				Result->GetStringField(TEXT("error_code")), FString(TEXT("PACKAGE_REVISION_REQUIRED")));

			// SaveBlueprint with stale expected_package_revision MUST refuse even though EventGraph revision still matches!
			TSharedRef<FJsonObject> SaveReq = BaseInput(SynthPath);
			SaveReq->SetStringField(TEXT("graph_name"), TEXT("EventGraph"));
			SaveReq->SetStringField(TEXT("expected_graph_revision"), ObservedGraphRev);
			SaveReq->SetStringField(TEXT("expected_package_revision"), ObservedPkgRev);
			TestFalse(TEXT("P1: SaveBlueprint refuses when OtherGraph changed (STALE_PACKAGE_REVISION)"),
				VFXForgeBlueprintGraphOperations::SaveBlueprint(SaveReq, Result));
			TestEqual(TEXT("P1: Error code is STALE_PACKAGE_REVISION"), Result->GetStringField(TEXT("error_code")), FString(TEXT("STALE_PACKAGE_REVISION")));
			TestFalse(TEXT("P1: saved=false on stale package revision"), Result->GetBoolField(TEXT("saved")));
			TestTrue(TEXT("P1: Reports package_dirty_before=true"), Result->GetBoolField(TEXT("package_dirty_before")));
			TestTrue(TEXT("P1: Reports package_dirty_after=true"), Result->GetBoolField(TEXT("package_dirty_after")));
			TestFalse(TEXT("P1: Zero .uasset written to disk"), FPackageName::DoesPackageExist(SyntheticPkgName));

			// Wave-4: Non-topology edit (ONLY CommentColor or ONLY MoveMode) MUST invalidate package_revision!
			TSharedRef<FJsonObject> CreateCmt = BaseInput(SynthPath);
			CreateCmt->SetStringField(TEXT("graph_name"), TEXT("EventGraph"));
			CreateCmt->SetStringField(TEXT("comment"), TEXT("ColorWatch"));
			TestTrue(TEXT("Wave-4: Creates comment box for non-topology hash check"),
				VFXForgeBlueprintGraphOperations::UpsertCommentBox(CreateCmt, Result));
			FGuid SynthCmtGuid;
			FGuid::Parse(Result->GetStringField(TEXT("node_id")), SynthCmtGuid);
			TestTrue(TEXT("Wave-4: Reads revision before CommentColor change"),
				VFXForgeBlueprintGraphOperations::InspectGraph(InspEv, Result));
			const FString RevBeforeColor = Result->GetStringField(TEXT("package_revision"));
			UEdGraph* SynthEvGraph = FBlueprintEditorUtils::FindEventGraph(SyntheticBp);
			UEdGraphNode_Comment* SynthCmt = SynthEvGraph ? Cast<UEdGraphNode_Comment>(FindNode(*SynthEvGraph, SynthCmtGuid)) : nullptr;
			TestNotNull(TEXT("Wave-4: Finds Comment Box"), SynthCmt);
			if (SynthCmt)
			{
				SynthCmt->CommentColor = FLinearColor(0.95f, 0.1f, 0.2f, 1.0f);
				TSharedRef<FJsonObject> SaveStaleColor = BaseInput(SynthPath);
				SaveStaleColor->SetStringField(TEXT("expected_package_revision"), RevBeforeColor);
				TestFalse(TEXT("Wave-4: SaveBlueprint detects CommentColor-only change via full package hash"),
					VFXForgeBlueprintGraphOperations::SaveBlueprint(SaveStaleColor, Result));
				TestEqual(TEXT("Wave-4: CommentColor mismatch returns STALE_PACKAGE_REVISION"),
					Result->GetStringField(TEXT("error_code")), FString(TEXT("STALE_PACKAGE_REVISION")));

				TestTrue(TEXT("Wave-4: Reads revision before MoveMode change"),
					VFXForgeBlueprintGraphOperations::InspectGraph(InspEv, Result));
				const FString RevBeforeMoveMode = Result->GetStringField(TEXT("package_revision"));
				SynthCmt->MoveMode = ECommentBoxMode::GroupMovement;
				TSharedRef<FJsonObject> SaveStaleMode = BaseInput(SynthPath);
				SaveStaleMode->SetStringField(TEXT("expected_package_revision"), RevBeforeMoveMode);
				TestFalse(TEXT("Wave-4: SaveBlueprint detects MoveMode-only change via full package hash"),
					VFXForgeBlueprintGraphOperations::SaveBlueprint(SaveStaleMode, Result));
				TestEqual(TEXT("Wave-4: MoveMode mismatch returns STALE_PACKAGE_REVISION"),
					Result->GetStringField(TEXT("error_code")), FString(TEXT("STALE_PACKAGE_REVISION")));
			}

			// Wave-5: arrange_blueprint_graphs(save_asset=true) enforces the same expected_package_revision gate
			{
				TSharedRef<FJsonObject> ArrangeSaveMissingRev = BaseInput(SynthPath);
				ArrangeSaveMissingRev->SetBoolField(TEXT("save_asset"), true);
				TestFalse(TEXT("Wave-5: ArrangeGraphs(save_asset=true) refuses without expected_package_revision"),
					VFXForgeBlueprintGraphOperations::ArrangeGraphs(ArrangeSaveMissingRev, Result));
				TestEqual(TEXT("Wave-5: ArrangeGraphs missing revision error_code"),
					Result->GetStringField(TEXT("error_code")), FString(TEXT("PACKAGE_REVISION_REQUIRED")));

				TSharedRef<FJsonObject> ArrangeSaveStaleRev = BaseInput(SynthPath);
				ArrangeSaveStaleRev->SetBoolField(TEXT("save_asset"), true);
				ArrangeSaveStaleRev->SetStringField(TEXT("expected_package_revision"), ObservedPkgRev);
				TestFalse(TEXT("Wave-5: ArrangeGraphs(save_asset=true) refuses stale expected_package_revision"),
					VFXForgeBlueprintGraphOperations::ArrangeGraphs(ArrangeSaveStaleRev, Result));
				TestEqual(TEXT("Wave-5: ArrangeGraphs stale revision error_code"),
					Result->GetStringField(TEXT("error_code")), FString(TEXT("STALE_PACKAGE_REVISION")));
			}
			TestFalse(TEXT("Wave-4: Still zero .uasset written to disk"), FPackageName::DoesPackageExist(SyntheticPkgName));

			SyntheticBp->ClearFlags(RF_Public | RF_Standalone);
			SyntheticBp->MarkAsGarbage();
			SyntheticPkg->SetDirtyFlag(false);
			SyntheticPkg->MarkAsGarbage();
		}
	}

	// --- Wave-4 & Wave-5: ArrangeGraphs avoids unselected obstacle AND skipped cyclic island ---
	{
		const FGuid SubAGuid(0xE1111111, 0x11111111, 0x11111111, 0x11111111);
		const FGuid SubBGuid(0xE2222222, 0x22222222, 0x22222222, 0x22222222);
		const FGuid ObstacleGuid(0xE3333333, 0x33333333, 0x33333333, 0x33333333);
		TestTrue(TEXT("Adds subset A at (3000, 3000)"), AddNode(SubAGuid, TEXT("branch"), 3000, 3000));
		TestTrue(TEXT("Adds subset B at (5000, 3000)"), AddNode(SubBGuid, TEXT("branch"), 5000, 3000));
		TestTrue(TEXT("Adds unselected Obstacle at (3460, 3000)"), AddNode(ObstacleGuid, TEXT("branch"), 3460, 3000));
		TestTrue(TEXT("Wires A.then -> B.execute"),
			Connect(AssetPath, GraphName, SubAGuid, UEdGraphSchema_K2::PN_Then, SubBGuid, UEdGraphSchema_K2::PN_Execute, Result));

		TSharedRef<FJsonObject> ArrangeAvoid = BaseInput(AssetPath);
		ArrangeAvoid->SetStringField(TEXT("graph_name"), GraphName);
		ArrangeAvoid->SetBoolField(TEXT("save_asset"), false);
		ArrangeAvoid->SetArrayField(TEXT("node_ids"), {
			MakeShared<FJsonValueString>(SubAGuid.ToString(EGuidFormats::DigitsWithHyphens)),
			MakeShared<FJsonValueString>(SubBGuid.ToString(EGuidFormats::DigitsWithHyphens))
		});
		TestTrue(TEXT("Wave-4: Subset ArrangeGraphs with obstacle succeeds"),
			VFXForgeBlueprintGraphOperations::ArrangeGraphs(ArrangeAvoid, Result));
		UEdGraphNode* NodeB = FindNode(*Graph, SubBGuid);
		UEdGraphNode* ObsNode = FindNode(*Graph, ObstacleGuid);
		TestNotNull(TEXT("Wave-4: Subset B exists"), NodeB);
		TestNotNull(TEXT("Wave-4: Obstacle exists"), ObsNode);
		if (NodeB && ObsNode)
		{
			TestEqual(TEXT("Wave-4: Unselected obstacle X untouched"), ObsNode->NodePosX, 3460);
			TestEqual(TEXT("Wave-4: Unselected obstacle Y untouched"), ObsNode->NodePosY, 3000);
			const bool bOverlaps = NodeB->NodePosX < (ObsNode->NodePosX + 320) && (NodeB->NodePosX + 320) > ObsNode->NodePosX
				&& NodeB->NodePosY < (ObsNode->NodePosY + 140) && (NodeB->NodePosY + 140) > ObsNode->NodePosY;
			TestFalse(TEXT("Wave-4: Arranged subset node B avoided overlapping unselected obstacle"), bOverlaps);
		}

		// Wave-5: Loose node at (2000, 0) arranged on a graph with cyclic island at (0, 50) must NOT overlap the cyclic island!
		const FString CycleGraphName(TEXT("CycleObstacleProbe"));
		TSharedRef<FJsonObject> EnsureCyc = BaseInput(AssetPath);
		EnsureCyc->SetStringField(TEXT("function_name"), CycleGraphName);
		TestTrue(TEXT("Creates CycleObstacleProbe graph"), VFXForgeBlueprintGraphOperations::EnsureFunctionGraph(EnsureCyc, Result));
		UEdGraph* CycGraph = nullptr;
		for (UEdGraph* G : Blueprint->FunctionGraphs) if (G && G->GetName() == CycleGraphName) { CycGraph = G; break; }
		TestNotNull(TEXT("Finds CycleObstacleProbe"), CycGraph);
		if (CycGraph)
		{
			auto AddCycNode = [&](const FGuid& Id, int32 X, int32 Y)
			{
				TSharedRef<FJsonObject> Req = BaseInput(AssetPath);
				Req->SetStringField(TEXT("graph_name"), CycleGraphName);
				Req->SetStringField(TEXT("node_id"), Id.ToString(EGuidFormats::DigitsWithHyphens));
				Req->SetStringField(TEXT("node_type"), TEXT("branch"));
				const bool bOk = VFXForgeBlueprintGraphOperations::AddK2Node(Req, Result);
				if (UEdGraphNode* N = FindNode(*CycGraph, Id)) { N->NodePosX = X; N->NodePosY = Y; }
				return bOk;
			};
			const FGuid C1Guid(0xF1111111, 0x11111111, 0x11111111, 0x11111111);
			const FGuid C2Guid(0xF2222222, 0x22222222, 0x22222222, 0x22222222);
			const FGuid LooseGuid(0xF3333333, 0x33333333, 0x33333333, 0x33333333);
			TestTrue(TEXT("Adds cyclic C1 at (0, 50)"), AddCycNode(C1Guid, 0, 50));
			TestTrue(TEXT("Adds cyclic C2 at (400, 50)"), AddCycNode(C2Guid, 400, 50));
			TestTrue(TEXT("Adds loose node at (2000, 0)"), AddCycNode(LooseGuid, 2000, 0));
			TestTrue(TEXT("Wires C1 -> C2"), Connect(AssetPath, CycleGraphName, C1Guid, UEdGraphSchema_K2::PN_Then, C2Guid, UEdGraphSchema_K2::PN_Execute, Result));
			TestTrue(TEXT("Wires C2 -> C1"), Connect(AssetPath, CycleGraphName, C2Guid, UEdGraphSchema_K2::PN_Then, C1Guid, UEdGraphSchema_K2::PN_Execute, Result));

			TSharedRef<FJsonObject> ArrangeCyc = BaseInput(AssetPath);
			ArrangeCyc->SetStringField(TEXT("graph_name"), CycleGraphName);
			ArrangeCyc->SetBoolField(TEXT("save_asset"), false);
			TestTrue(TEXT("Wave-5: ArrangeGraphs succeeds on graph with cyclic island + loose node"),
				VFXForgeBlueprintGraphOperations::ArrangeGraphs(ArrangeCyc, Result));
			TestEqual(TEXT("Wave-5: Skipped 1 cyclic island"),
				static_cast<int32>(Result->GetNumberField(TEXT("skipped_cyclic_component_count"))), 1);
			UEdGraphNode* C1Node = FindNode(*CycGraph, C1Guid);
			UEdGraphNode* LooseNode = FindNode(*CycGraph, LooseGuid);
			if (C1Node && LooseNode)
			{
				TestEqual(TEXT("Wave-5: Cyclic C1 kept X=0"), C1Node->NodePosX, 0);
				TestEqual(TEXT("Wave-5: Cyclic C1 kept Y=50"), C1Node->NodePosY, 50);
				const bool bOverlapsCyc = LooseNode->NodePosX < (C1Node->NodePosX + 320) && (LooseNode->NodePosX + 320) > C1Node->NodePosX
					&& LooseNode->NodePosY < (C1Node->NodePosY + 140) && (LooseNode->NodePosY + 140) > C1Node->NodePosY;
				TestFalse(TEXT("Wave-5: Arranged loose node avoided overlapping skipped cyclic island"), bOverlapsCyc);
			}
		}
	}

	Blueprint->ClearFlags(RF_Public | RF_Standalone);
	Blueprint->MarkAsGarbage();
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	return true;
}

#endif
