#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Dom/JsonObject.h"
#include "Engine/Blueprint.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_FunctionResult.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "GameFramework/Actor.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Modules/ModuleManager.h"
#include "Misc/Paths.h"
#include "VFXForgeBlueprintGraphOperations.h"
#include "VFXForgeBlueprintToolset.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeBlueprintInspectionTest,
	"VFXForge.Blueprint.StructureInspection", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeBlueprintInspectionTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FJsonObject> Result;
	TestFalse(TEXT("Null input refuses"), VFXForgeBlueprintGraphOperations::InspectBlueprint(nullptr, Result));
	TestEqual(TEXT("Invalid argument is structured"), Result->GetStringField(TEXT("error_code")), FString(TEXT("INVALID_ARGUMENT")));
	UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(AActor::StaticClass(), GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("BP_StructureProbe")), BPTYPE_Normal, TEXT("StructureInspectionTests"));
	if (!TestNotNull(TEXT("Transient fixture exists"), Blueprint)) return false;
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), Blueprint->GetPathName());
	const auto Status = Blueprint->Status;
	const int32 OriginalCount = Blueprint->NewVariables.Num();
	const bool Dirty = Blueprint->GetOutermost()->IsDirty();
	TestTrue(TEXT("Structure inspect succeeds"), VFXForgeBlueprintGraphOperations::InspectBlueprint(Input, Result));
	FVFXForgeToolRegistry Registry;
	FVFXForgeBlueprintToolset Toolset;
	Toolset.RegisterTools(Registry);
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>& Error)
	{
		Error = MakeShared<FJsonObject>();
		Error->SetBoolField(TEXT("success"), false);
		Error->SetStringField(TEXT("error_code"), TEXT("TEST_WRITE_DENIED"));
		return false;
	}));
	TestTrue(TEXT("Registered read tool executes without an authoring approval"), Registry.ExecuteTool(TEXT("Blueprint"), TEXT("inspect_blueprint_structure"), Input, Result));
	TestEqual(TEXT("Parent is exact"), Result->GetStringField(TEXT("parent_class_path")), AActor::StaticClass()->GetPathName());
	TestFalse(TEXT("No claim of inherited enumeration"), Result->GetBoolField(TEXT("inherited_members_expanded")));
	TestTrue(TEXT("Read-only receipt"), Result->GetBoolField(TEXT("read_only")));
	TestTrue(TEXT("Status unchanged"), Blueprint->Status == Status);
	TestEqual(TEXT("Variables unchanged"), Blueprint->NewVariables.Num(), OriginalCount);
	TestEqual(TEXT("Dirty flag unchanged"), Blueprint->GetOutermost()->IsDirty(), Dirty);
	// The read resolver must cover inventory graphs without extending authoring scope.
	UEdGraph* Macro = FBlueprintEditorUtils::CreateNewGraph(Blueprint, TEXT("ProbeMacro"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
	Blueprint->MacroGraphs.Add(Macro);
	UEdGraph* NestedA = NewObject<UEdGraph>(Macro, TEXT("Repeated"));
	Macro->SubGraphs.Add(NestedA);
	UEdGraph* Function = FBlueprintEditorUtils::CreateNewGraph(Blueprint, TEXT("ProbeFunction"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
	FBlueprintEditorUtils::AddFunctionGraph<UClass>(Blueprint, Function, true, nullptr);
	UEdGraph* NestedB = NewObject<UEdGraph>(Function, TEXT("Repeated"));
	Function->SubGraphs.Add(NestedB);
	TSharedRef<FJsonObject> Read = MakeShared<FJsonObject>();
	Read->SetStringField(TEXT("asset_path"), Blueprint->GetPathName());
	Read->SetStringField(TEXT("graph_path"), Macro->GetPathName());
	TestTrue(TEXT("Macro exact path dispatches through registry"), Registry.ExecuteTool(TEXT("Blueprint"), TEXT("inspect_blueprint_graph"), Read, Result));
	TestEqual(TEXT("Returns exact path"), Result->GetStringField(TEXT("graph_path")), Macro->GetPathName());
	Read->SetStringField(TEXT("graph_path"), NestedB->GetPathName());
	TestTrue(TEXT("Nested exact path reads"), VFXForgeBlueprintGraphOperations::InspectGraph(Read, Result));
	Read->RemoveField(TEXT("graph_path"));
	Read->SetStringField(TEXT("graph_name"), TEXT("Repeated"));
	TestFalse(TEXT("Ambiguous name refuses"), VFXForgeBlueprintGraphOperations::InspectGraph(Read, Result));
	TestEqual(TEXT("Ambiguity code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("GRAPH_NAME_AMBIGUOUS")));
	Read->SetStringField(TEXT("graph_path"), Macro->GetPathName());
	TestFalse(TEXT("Contradicting selectors refuse"), VFXForgeBlueprintGraphOperations::InspectGraph(Read, Result));
	TestEqual(TEXT("Selector mismatch code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("GRAPH_SELECTOR_MISMATCH")));
	Read->RemoveField(TEXT("graph_name"));
	Read->SetStringField(TEXT("graph_path"), TEXT("/Engine/NotOwned.NotOwned:Graph"));
	TestFalse(TEXT("Foreign or nonexistent path refuses"), VFXForgeBlueprintGraphOperations::InspectGraph(Read, Result));
	Read->RemoveField(TEXT("graph_path"));
	TestFalse(TEXT("No graph selector refuses"), VFXForgeBlueprintGraphOperations::InspectGraph(Read, Result));
	Read->SetNumberField(TEXT("graph_name"), 3);
	TestFalse(TEXT("Non-string selector refuses"), VFXForgeBlueprintGraphOperations::InspectGraph(Read, Result));
	Read->RemoveField(TEXT("graph_name"));
	UK2Node_FunctionEntry* Entry = nullptr;
	for (UEdGraphNode* Node : Function->Nodes) if (auto* Candidate = Cast<UK2Node_FunctionEntry>(Node)) Entry = Candidate;
	if (!TestNotNull(TEXT("Function declaration entry"), Entry)) return false;
	FEdGraphPinType MapType;
	MapType.PinCategory = UEdGraphSchema_K2::PC_Name;
	MapType.ContainerType = EPinContainerType::Map;
	MapType.PinValueType.TerminalCategory = UEdGraphSchema_K2::PC_Object;
	MapType.PinValueType.TerminalSubCategoryObject = AActor::StaticClass();
	Entry->CreateUserDefinedPin(TEXT("ActorsByName"), MapType, EGPD_Output);
	Entry->AddExtraFlags(FUNC_BlueprintPure);
	UK2Node_FunctionResult* Exit = NewObject<UK2Node_FunctionResult>(Function);
	Function->AddNode(Exit, false, false);
	Exit->CreateNewGuid();
	Exit->AllocateDefaultPins();
	FEdGraphPinType BoolType;
	BoolType.PinCategory = UEdGraphSchema_K2::PC_Boolean;
	Exit->CreateUserDefinedPin(TEXT("Accepted"), BoolType, EGPD_Input);
	Read->SetStringField(TEXT("graph_path"), Function->GetPathName());
	const auto ReadStatus = Blueprint->Status;
	const bool ReadDirty = Blueprint->GetOutermost()->IsDirty();
	const int32 NodeCount = Function->Nodes.Num();
	TestTrue(TEXT("Reads graph-declared signature"), VFXForgeBlueprintGraphOperations::InspectGraph(Read, Result));
	const auto& Signature = Result->GetArrayField(TEXT("signature_nodes"));
	TestEqual(TEXT("Entry and result retained separately"), Signature.Num(), 2);
	bool bFoundInput = false, bFoundOutput = false;
	for (const auto& Value : Signature)
	{
		const auto Declaration = Value->AsObject();
		const auto& Pins = Declaration->GetArrayField(TEXT("parameters"));
		if (Declaration->GetStringField(TEXT("role")) == TEXT("entry"))
		{
			TestTrue(TEXT("Raw declared pure flag"), (static_cast<int32>(Declaration->GetNumberField(TEXT("declared_extra_flags"))) & FUNC_BlueprintPure) != 0);
			for (const auto& Pin : Pins) if (Pin->AsObject()->GetStringField(TEXT("name")) == TEXT("ActorsByName"))
			{
				bFoundInput = true;
				TestEqual(TEXT("Map value identity"), Pin->AsObject()->GetStringField(TEXT("map_value_object_path")), AActor::StaticClass()->GetPathName());
			}
		}
		else for (const auto& Pin : Pins) bFoundOutput |= Pin->AsObject()->GetStringField(TEXT("name")) == TEXT("Accepted");
	}
	TestTrue(TEXT("Input declaration present"), bFoundInput);
	TestTrue(TEXT("Output declaration present"), bFoundOutput);
	TestTrue(TEXT("Inspection status unchanged"), Blueprint->Status == ReadStatus);
	TestEqual(TEXT("Inspection dirty unchanged"), Blueprint->GetOutermost()->IsDirty(), ReadDirty);
	TestEqual(TEXT("Inspection node count unchanged"), Function->Nodes.Num(), NodeCount);
	UBlueprint* ParentBlueprint = FKismetEditorUtilities::CreateBlueprint(AActor::StaticClass(), GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("BP_AncestorProbe")), BPTYPE_Normal, TEXT("StructureInspectionTests"));
	if (!TestNotNull(TEXT("Ancestor fixture"), ParentBlueprint)) return false;
	UClass* ParentClass = ParentBlueprint->GeneratedClass;
	if (!TestNotNull(TEXT("Ancestor generated class"), ParentClass)) return false;
	UBlueprint* ChildBlueprint = FKismetEditorUtilities::CreateBlueprint(ParentClass, GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("BP_ChildProbe")), BPTYPE_Normal, TEXT("StructureInspectionTests"));
	if (!TestNotNull(TEXT("Child fixture"), ChildBlueprint)) return false;
	FBPVariableDescription ParentVariable;
	ParentVariable.VarName = TEXT("DeclaredInParent");
	ParentVariable.VarType = BoolType;
	ParentVariable.DefaultValue = TEXT("true");
	ParentBlueprint->NewVariables.Add(ParentVariable);
	TSharedRef<FJsonObject> InheritedRead = MakeShared<FJsonObject>();
	InheritedRead->SetStringField(TEXT("asset_path"), ChildBlueprint->GetPathName());
	InheritedRead->SetBoolField(TEXT("include_inherited_blueprint_variables"), true);
	const auto ParentStatus = ParentBlueprint->Status;
	TestTrue(TEXT("Ancestor declarations through registry"), Registry.ExecuteTool(TEXT("Blueprint"), TEXT("inspect_blueprint_structure"), InheritedRead, Result));
	const auto& Inherited = Result->GetArrayField(TEXT("inherited_blueprint_variables"));
	if (TestEqual(TEXT("One inherited declaration"), Inherited.Num(), 1))
	{
		TestEqual(TEXT("Ancestor provenance"), Inherited[0]->AsObject()->GetStringField(TEXT("declaring_blueprint_path")), ParentBlueprint->GetPathName());
		TestEqual(TEXT("Declaration default, not effective value"), Inherited[0]->AsObject()->GetStringField(TEXT("declared_default")), FString(TEXT("true")));
	}
	TestEqual(TEXT("Child local list not mixed with ancestors"), Result->GetArrayField(TEXT("variables")).Num(), ChildBlueprint->NewVariables.Num());
	TestFalse(TEXT("No CDO-default claim"), Result->GetBoolField(TEXT("effective_defaults_evaluated")));
	TestTrue(TEXT("Parent not compiled by read"), ParentBlueprint->Status == ParentStatus);
	for (int32 Index = 0; Index < 256; ++Index) ParentBlueprint->NewVariables.Add(ParentVariable);
	TestTrue(TEXT("Inherited cap reads"), VFXForgeBlueprintGraphOperations::InspectBlueprint(InheritedRead, Result));
	TestEqual(TEXT("Inherited cap"), Result->GetArrayField(TEXT("inherited_blueprint_variables")).Num(), 256);
	TestTrue(TEXT("Inherited truncation explicit"), Result->GetBoolField(TEXT("inherited_blueprint_variables_truncated")));
	InheritedRead->SetStringField(TEXT("include_inherited_blueprint_variables"), TEXT("true"));
	TestFalse(TEXT("Inherited selector type strict"), VFXForgeBlueprintGraphOperations::InspectBlueprint(InheritedRead, Result));
	// Deliberately populate declarations only: no compile/save required for reading.
	for (int32 Index = 0; Index < 257; ++Index)
	{
		FBPVariableDescription Variable;
		Variable.VarName = FName(*FString::Printf(TEXT("Value%d"), Index));
		Variable.VarType.PinCategory = TEXT("object");
		Variable.VarType.PinSubCategoryObject = AActor::StaticClass();
		Variable.VarType.ContainerType = EPinContainerType::Array;
		Blueprint->NewVariables.Add(Variable);
	}
	TestTrue(TEXT("Oversized list still inspected"), VFXForgeBlueprintGraphOperations::InspectBlueprint(Input, Result));
	TestTrue(TEXT("Truncation reported"), Result->GetBoolField(TEXT("variables_truncated")));
	const auto& Variables = Result->GetArrayField(TEXT("variables"));
	TestEqual(TEXT("Output capped"), Variables.Num(), 256);
	const auto Type = Variables[0]->AsObject()->GetObjectField(TEXT("type"));
	TestEqual(TEXT("Container preserved"), Type->GetStringField(TEXT("container")), FString(TEXT("array")));
	TestEqual(TEXT("Class identity preserved"), Type->GetStringField(TEXT("type_object_path")), AActor::StaticClass()->GetPathName());
	TestEqual(TEXT("No declarations deleted"), Blueprint->NewVariables.Num(), OriginalCount + 257);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeBlueprintReadEvidenceTest,
	"VFXForge.Blueprint.ReadEvidence", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeBlueprintReadEvidenceTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FJsonObject> Result;
	FVFXForgeToolRegistry Registry;
	FVFXForgeBlueprintToolset Toolset;
	Toolset.RegisterTools(Registry);
	int32 GateCalls = 0;
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([&](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>& Error)
	{
		++GateCalls;
		Error = MakeShared<FJsonObject>();
		Error->SetBoolField(TEXT("success"), false);
		Error->SetStringField(TEXT("error_code"), TEXT("TEST_WRITE_DENIED"));
		return false;
	}));
	UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(AActor::StaticClass(), GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("BP_ReadEvidence")), BPTYPE_Normal, TEXT("ReadEvidenceTests"));
	if (!TestNotNull(TEXT("Read fixture"), Blueprint)) return false;
	UClass* Class = Blueprint->GeneratedClass;
	if (!TestNotNull(TEXT("Fixture class"), Class)) return false;
	UObject* CDO = Class->GetDefaultObject(false);
	if (!TestNotNull(TEXT("Existing fixture CDO"), CDO)) return false;
	FNumericProperty* Dilation = FindFProperty<FNumericProperty>(Class, TEXT("CustomTimeDilation"));
	if (!TestNotNull(TEXT("Inherited numeric property"), Dilation)) return false;
	Dilation->SetFloatingPointPropertyValue(Dilation->ContainerPtrToValuePtr<void>(CDO), 2.5);
	TSharedRef<FJsonObject> Read = MakeShared<FJsonObject>();
	Read->SetStringField(TEXT("asset_path"), Blueprint->GetPathName());
	Read->SetArrayField(TEXT("property_names"), { MakeShared<FJsonValueString>(TEXT("CustomTimeDilation")), MakeShared<FJsonValueString>(TEXT("MissingProperty")), MakeShared<FJsonValueString>(TEXT("PrimaryActorTick")) });
	const auto StatusBefore = Blueprint->Status;
	const bool DirtyBefore = Blueprint->GetOutermost()->IsDirty();
	TestTrue(TEXT("Cached defaults allowed through bound deny gate"), Registry.ExecuteTool(TEXT("Blueprint"), TEXT("inspect_blueprint_cached_defaults"), Read, Result));
	const auto& Values = Result->GetArrayField(TEXT("properties"));
	TestEqual(TEXT("Actual cached override, not parent declaration"), FCString::Atod(*Values[0]->AsObject()->GetStringField(TEXT("value_text"))), 2.5);
	TestEqual(TEXT("Missing property explicit"), Values[1]->AsObject()->GetStringField(TEXT("status")), FString(TEXT("property_not_found")));
	TestEqual(TEXT("Struct not silently serialized"), Values[2]->AsObject()->GetStringField(TEXT("status")), FString(TEXT("unsupported_type")));
	TestFalse(TEXT("Partial availability explicit"), Result->GetBoolField(TEXT("all_requested_values_available")));
	TestFalse(TEXT("No fresh compile claim"), Result->GetBoolField(TEXT("fresh_compile_verified")));
	TestTrue(TEXT("CDO identity retained"), Class->GetDefaultObject(false) == CDO);
	UClass* EmptyClass = NewObject<UClass>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UClass::StaticClass(), TEXT("ReadEmptyClass")));
	EmptyClass->SetSuperStruct(AActor::StaticClass());
	Blueprint->GeneratedClass = EmptyClass;
	TestFalse(TEXT("Absent cached CDO refuses"), VFXForgeBlueprintGraphOperations::InspectCachedDefaults(Read, Result));
	TestEqual(TEXT("Missing CDO code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("CACHED_CDO_UNAVAILABLE")));
	TestTrue(TEXT("Reader did not create absent CDO"), EmptyClass->GetDefaultObject(false) == nullptr);
	Blueprint->GeneratedClass = nullptr;
	TestFalse(TEXT("Absent generated class refuses"), VFXForgeBlueprintGraphOperations::InspectCachedDefaults(Read, Result));
	TestEqual(TEXT("Missing class code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("GENERATED_CLASS_UNAVAILABLE")));
	Blueprint->GeneratedClass = Class;
	Read->SetArrayField(TEXT("property_names"), { MakeShared<FJsonValueString>(FString::ChrN(NAME_SIZE, TEXT('x'))) });
	TestFalse(TEXT("Oversized FName cannot reach reflection"), VFXForgeBlueprintGraphOperations::InspectCachedDefaults(Read, Result));
	Read->SetArrayField(TEXT("property_names"), { MakeShared<FJsonValueString>(TEXT("CustomTimeDilation")), MakeShared<FJsonValueString>(TEXT("CustomTimeDilation")) });
	TestFalse(TEXT("Duplicate names refuse"), VFXForgeBlueprintGraphOperations::InspectCachedDefaults(Read, Result));
	Read->RemoveField(TEXT("property_names"));
	TestTrue(TEXT("Dependencies allowed through bound deny gate"), Registry.ExecuteTool(TEXT("Blueprint"), TEXT("inspect_blueprint_dependencies"), Read, Result));
	TestEqual(TEXT("Exact dependency asset identity"), Result->GetStringField(TEXT("asset_path")), Blueprint->GetPathName());
	TestFalse(TEXT("Transient graph not invented as disk dependencies"), Result->GetBoolField(TEXT("query_succeeded")));
	TestFalse(TEXT("Unsaved dependencies not falsely included"), Result->GetBoolField(TEXT("includes_unsaved_edits")));
	TestFalse(TEXT("Transient asset not on-disk indexed"), Result->GetBoolField(TEXT("on_disk_asset_indexed")));
	// Test setup scans a known engine fixture read-only. The production reader itself never scans or waits.
	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	AssetRegistry.ScanFilesSynchronous({ FPaths::Combine(FPaths::EngineContentDir(), TEXT("EngineSky/BP_Sky_Sphere.uasset")) });
	TSharedRef<FJsonObject> DiskRead = MakeShared<FJsonObject>();
	DiskRead->SetStringField(TEXT("asset_path"), TEXT("/Engine/EngineSky/BP_Sky_Sphere.BP_Sky_Sphere"));
	TestTrue(TEXT("Known disk Blueprint receipt"), Registry.ExecuteTool(TEXT("Blueprint"), TEXT("inspect_blueprint_dependencies"), DiskRead, Result));
	TestTrue(TEXT("Known disk asset indexed"), Result->GetBoolField(TEXT("on_disk_asset_indexed")));
	TestTrue(TEXT("Native disk dependency query succeeds"), Result->GetBoolField(TEXT("query_succeeded")));
	TestTrue(TEXT("Known disk dependencies present"), Result->GetArrayField(TEXT("dependencies")).Num() > 0);
	TestEqual(TEXT("Read tools do not invoke authoring gate"), GateCalls, 0);
	Read->SetStringField(TEXT("function_name"), TEXT("MustNotCreate"));
	const int32 GraphCount = Blueprint->FunctionGraphs.Num();
	TestFalse(TEXT("Authoring still denied by bound gate"), Registry.ExecuteTool(TEXT("Blueprint"), TEXT("ensure_blueprint_function_graph"), Read, Result));
	TestEqual(TEXT("Write gate called"), GateCalls, 1);
	TestEqual(TEXT("No write from denied tool"), Blueprint->FunctionGraphs.Num(), GraphCount);
	UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint, TEXT("PageProbe"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
	Blueprint->MacroGraphs.Add(Graph);
	for (int32 Index = 0; Index < 5; ++Index)
	{
		UEdGraphNode* Node = NewObject<UEdGraphNode>(Graph);
		Graph->AddNode(Node, false, false);
		Node->CreateNewGuid();
		Node->NodePosX = Index * 10;
		FEdGraphPinType BoolType;
		BoolType.PinCategory = UEdGraphSchema_K2::PC_Boolean;
		Node->CreatePin(EGPD_Output, BoolType, TEXT("Out"));
		Node->CreatePin(EGPD_Input, BoolType, TEXT("In"));
	}
	for (int32 Index = 0; Index < 4; ++Index) Graph->Nodes[Index]->FindPin(TEXT("Out"))->MakeLinkTo(Graph->Nodes[Index + 1]->FindPin(TEXT("In")));
	Read->RemoveField(TEXT("function_name"));
	Read->SetStringField(TEXT("graph_path"), Graph->GetPathName());
	Read->SetNumberField(TEXT("node_limit"), 2);
	TestTrue(TEXT("First graph page"), Registry.ExecuteTool(TEXT("Blueprint"), TEXT("inspect_blueprint_graph"), Read, Result));
	TestEqual(TEXT("Page bounded"), Result->GetArrayField(TEXT("nodes")).Num(), 2);
	TestEqual(TEXT("Total node count retained"), static_cast<int32>(Result->GetNumberField(TEXT("node_count"))), 5);
	TestEqual(TEXT("Cross-page outgoing edges retained"), Result->GetArrayField(TEXT("edges")).Num(), 2);
	const FString Revision = Result->GetStringField(TEXT("graph_revision"));
	Read->SetNumberField(TEXT("node_offset"), 2);
	TestFalse(TEXT("Later page requires revision"), VFXForgeBlueprintGraphOperations::InspectGraph(Read, Result));
	TestEqual(TEXT("Missing revision code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("GRAPH_REVISION_REQUIRED")));
	Read->SetStringField(TEXT("expected_graph_revision"), Revision);
	TestTrue(TEXT("Second page with same state"), VFXForgeBlueprintGraphOperations::InspectGraph(Read, Result));
	Read->SetNumberField(TEXT("node_offset"), 4);
	TestTrue(TEXT("Final page"), VFXForgeBlueprintGraphOperations::InspectGraph(Read, Result));
	TestEqual(TEXT("Last page one node"), Result->GetArrayField(TEXT("nodes")).Num(), 1);
	TestFalse(TEXT("Last page complete"), Result->GetBoolField(TEXT("has_more_nodes")));
	Graph->Nodes[0]->NodePosX += 1;
	TestFalse(TEXT("Earlier unpaged node change invalidates ticket"), VFXForgeBlueprintGraphOperations::InspectGraph(Read, Result));
	TestEqual(TEXT("Stale revision code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("STALE_GRAPH_REVISION")));
	Read->RemoveField(TEXT("expected_graph_revision"));
	Read->SetNumberField(TEXT("node_offset"), 0);
	Read->SetNumberField(TEXT("pin_limit"), 1);
	Read->SetNumberField(TEXT("edge_limit"), 1);
	TestTrue(TEXT("Truncated payload still honest"), VFXForgeBlueprintGraphOperations::InspectGraph(Read, Result));
	TestTrue(TEXT("Pin truncation explicit"), Result->GetArrayField(TEXT("nodes"))[0]->AsObject()->GetBoolField(TEXT("pins_truncated")));
	TestTrue(TEXT("Edge truncation explicit"), Result->GetBoolField(TEXT("edges_truncated")));
	Read->SetStringField(TEXT("node_limit"), TEXT("2"));
	TestFalse(TEXT("Numeric string page size refused"), VFXForgeBlueprintGraphOperations::InspectGraph(Read, Result));
	TestTrue(TEXT("Read status unchanged"), Blueprint->Status == StatusBefore);
	TestEqual(TEXT("Read dirty unchanged"), Blueprint->GetOutermost()->IsDirty(), DirtyBefore);
	return true;
}
#endif
