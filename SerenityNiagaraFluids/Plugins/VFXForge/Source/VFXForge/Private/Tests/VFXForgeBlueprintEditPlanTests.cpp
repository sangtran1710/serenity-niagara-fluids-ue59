#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "GameFramework/Actor.h"
#include "K2Node_IfThenElse.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "VFXForgeBlueprintGraphOperations.h"
#include "VFXForgeBlueprintToolset.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeBlueprintEditPlanTest,
	"VFXForge.Blueprint.EditPlan", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeBlueprintEditPlanTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeBlueprintGraphOperations;
	UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(AActor::StaticClass(), GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("BP_EditPlanProbe")), BPTYPE_Normal, TEXT("EditPlanTests"));
	if (!TestNotNull(TEXT("Transient Blueprint exists"), Blueprint)) return false;
	UEdGraph* Graph = FBlueprintEditorUtils::FindEventGraph(Blueprint);
	if (!TestNotNull(TEXT("Owned EventGraph"), Graph)) return false;
	UK2Node_IfThenElse* Branch = NewObject<UK2Node_IfThenElse>(Graph);
	Graph->AddNode(Branch, false, false); Branch->CreateNewGuid(); Branch->AllocateDefaultPins();
	Branch->NodePosX = 64; Branch->NodePosY = 128;
	const FString OriginalValue = Branch->GetConditionPin()->DefaultValue;
	TSharedRef<FJsonObject> Move = MakeShared<FJsonObject>();
	Move->SetStringField(TEXT("operation"), TEXT("move_node"));
	Move->SetStringField(TEXT("node_id"), Branch->NodeGuid.ToString(EGuidFormats::DigitsWithHyphens));
	Move->SetNumberField(TEXT("x"), 512); Move->SetNumberField(TEXT("y"), 256);
	TSharedRef<FJsonObject> Condition = MakeShared<FJsonObject>();
	Condition->SetStringField(TEXT("operation"), TEXT("set_branch_condition"));
	Condition->SetStringField(TEXT("node_id"), Branch->NodeGuid.ToString(EGuidFormats::DigitsWithHyphens));
	Condition->SetBoolField(TEXT("value"), false);
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), Blueprint->GetPathName()); Input->SetStringField(TEXT("graph_path"), Graph->GetPathName());
	Input->SetStringField(TEXT("session_id"), TEXT("edit-plan-fixture"));
	Input->SetArrayField(TEXT("operations"), { MakeShared<FJsonValueObject>(Move), MakeShared<FJsonValueObject>(Condition) });
	TSharedPtr<FJsonObject> Result;
	FVFXForgeToolRegistry Registry;
	FVFXForgeBlueprintToolset Toolset; Toolset.RegisterTools(Registry);
	int32 GateCalls = 0;
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([&](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>& Error)
	{
		++GateCalls; Error = MakeShared<FJsonObject>(); Error->SetBoolField(TEXT("success"), false); Error->SetStringField(TEXT("error_code"), TEXT("TEST_WRITE_DENIED")); return false;
	}));
	const auto BeforeStatus = Blueprint->Status;
	const bool BeforeDirty = Blueprint->GetOutermost()->IsDirty();
	TestTrue(TEXT("Preview registered read bypasses denied authoring gate"), Registry.ExecuteTool(TEXT("Blueprint"), TEXT("plan_blueprint_graph_edit"), Input, Result));
	if (!Result->GetBoolField(TEXT("success"))) return false;
	TestEqual(TEXT("Two preview changes"), Result->GetArrayField(TEXT("changes")).Num(), 2);
	TestEqual(TEXT("Preview leaves coordinates"), Branch->NodePosX, 64);
	TestEqual(TEXT("Preview leaves literal"), Branch->GetConditionPin()->DefaultValue, OriginalValue);
	TestTrue(TEXT("Preview leaves compile status"), Blueprint->Status == BeforeStatus);
	TestEqual(TEXT("Preview leaves dirty flag"), Blueprint->GetOutermost()->IsDirty(), BeforeDirty);
	auto Ticket = [&](const FString& Id)
	{
		TSharedRef<FJsonObject> Value = MakeShared<FJsonObject>();
		Value->SetStringField(TEXT("asset_path"), Blueprint->GetPathName()); Value->SetStringField(TEXT("graph_path"), Graph->GetPathName());
		Value->SetStringField(TEXT("session_id"), TEXT("edit-plan-fixture")); Value->SetStringField(TEXT("plan_id"), Id); Value->SetBoolField(TEXT("approved"), true);
		return Value;
	};
	TSharedRef<FJsonObject> Apply = Ticket(Result->GetStringField(TEXT("plan_id")));
	TestFalse(TEXT("Apply invokes denied authoring gate"), Registry.ExecuteTool(TEXT("Blueprint"), TEXT("apply_blueprint_graph_edit"), Apply, Result));
	TestFalse(TEXT("Rollback invokes denied authoring gate"), Registry.ExecuteTool(TEXT("Blueprint"), TEXT("rollback_blueprint_graph_edit"), Apply, Result));
	TestEqual(TEXT("Only writes hit gate"), GateCalls, 2);
	TestEqual(TEXT("Gate denial leaves coordinates"), Branch->NodePosX, 64);
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator());
	TestFalse(TEXT("Absent validator fails closed for new checkpoint writer"), Registry.ExecuteTool(TEXT("Blueprint"), TEXT("apply_blueprint_graph_edit"), Apply, Result));
	TestEqual(TEXT("Unavailable gate error"), Result->GetStringField(TEXT("error_code")), FString(TEXT("EDIT_GATE_UNAVAILABLE")));
	Apply->SetStringField(TEXT("approved"), TEXT("true"));
	TestFalse(TEXT("String approval refused"), ApplyGraphEdit(Apply, Result));
	TestEqual(TEXT("Explicit approval error"), Result->GetStringField(TEXT("error_code")), FString(TEXT("EDIT_APPROVAL_REQUIRED")));
	Apply->SetBoolField(TEXT("approved"), true); Apply->SetStringField(TEXT("session_id"), TEXT("other-session"));
	TestFalse(TEXT("Cross session refused"), ApplyGraphEdit(Apply, Result));
	TestEqual(TEXT("Identity error"), Result->GetStringField(TEXT("error_code")), FString(TEXT("EDIT_IDENTITY_MISMATCH")));
	Apply->SetStringField(TEXT("session_id"), TEXT("edit-plan-fixture"));
	Apply->SetStringField(TEXT("asset_path"), TEXT("/Engine/Other.Other"));
	TestFalse(TEXT("Wrong asset refused"), ApplyGraphEdit(Apply, Result));
	Apply->SetStringField(TEXT("asset_path"), Blueprint->GetPathName());
	Apply->SetArrayField(TEXT("operations"), {});
	TestFalse(TEXT("Apply cannot replace stored operations"), ApplyGraphEdit(Apply, Result));
	Apply->RemoveField(TEXT("operations"));
	TestFalse(TEXT("Cannot rollback preview"), RollbackGraphEdit(Apply, Result));
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>&) { return true; }));
	TestTrue(TEXT("Approved stored batch applies through registry"), Registry.ExecuteTool(TEXT("Blueprint"), TEXT("apply_blueprint_graph_edit"), Apply, Result));
	TestEqual(TEXT("Moves node"), Branch->NodePosX, 512);
	TestEqual(TEXT("Sets native literal"), Branch->GetConditionPin()->DefaultValue, FString(TEXT("false")));
	TestTrue(TEXT("Postcondition fields verified"), Result->GetBoolField(TEXT("fields_verified")));
	TestFalse(TEXT("No implicit compile"), Result->GetBoolField(TEXT("compiled")));
	TestFalse(TEXT("No implicit save"), Result->GetBoolField(TEXT("saved")));
	TestFalse(TEXT("Replay refused"), ApplyGraphEdit(Apply, Result));
	TestEqual(TEXT("Replay error"), Result->GetStringField(TEXT("error_code")), FString(TEXT("EDIT_ALREADY_APPLIED")));
	TestTrue(TEXT("Explicit rollback succeeds"), Registry.ExecuteTool(TEXT("Blueprint"), TEXT("rollback_blueprint_graph_edit"), Apply, Result));
	TestEqual(TEXT("Rollback exact X"), Branch->NodePosX, 64); TestEqual(TEXT("Rollback exact Y"), Branch->NodePosY, 128);
	TestEqual(TEXT("Rollback exact prior literal"), Branch->GetConditionPin()->DefaultValue, OriginalValue);
	TestFalse(TEXT("No false full-asset recovery claim"), Result->GetBoolField(TEXT("full_asset_state_restored")));
	TestTrue(TEXT("Rollback does not certify cached compile as current"), Blueprint->Status == BS_Dirty);
	// Unreal deliberately suppresses MarkPackageDirty on the transient package.
	TestEqual(TEXT("Dirty receipt reports actual package state"), Result->GetBoolField(TEXT("package_dirty")), Blueprint->GetOutermost()->IsDirty());
	TestFalse(TEXT("Consumed rollback ticket refuses reuse"), ApplyGraphEdit(Apply, Result));
	// Preflight failure is all-or-nothing: no partial plan, no writes.
	Condition->SetStringField(TEXT("value"), TEXT("false"));
	TestFalse(TEXT("Wrong literal JSON type refused"), PlanGraphEdit(Input, Result)); Condition->SetBoolField(TEXT("value"), false);
	Move->SetNumberField(TEXT("x"), 1.5);
	TestFalse(TEXT("Fractional coordinates refused"), PlanGraphEdit(Input, Result)); Move->SetNumberField(TEXT("x"), 512);
	Condition->SetStringField(TEXT("operation"), TEXT("delete_node"));
	TestFalse(TEXT("Unsupported operation refused without fallback"), PlanGraphEdit(Input, Result)); Condition->SetStringField(TEXT("operation"), TEXT("set_branch_condition"));
	Input->SetArrayField(TEXT("operations"), { MakeShared<FJsonValueObject>(Move), MakeShared<FJsonValueObject>(Move) });
	TestFalse(TEXT("Duplicate target refused"), PlanGraphEdit(Input, Result));
	Input->SetArrayField(TEXT("operations"), { MakeShared<FJsonValueObject>(Move), MakeShared<FJsonValueObject>(Condition) });
	TestTrue(TEXT("New preview for stale target"), PlanGraphEdit(Input, Result)); Apply = Ticket(Result->GetStringField(TEXT("plan_id")));
	Branch->NodeComment = TEXT("newer work");
	TestFalse(TEXT("Unplanned node metadata invalidates preview"), ApplyGraphEdit(Apply, Result));
	TestEqual(TEXT("Stale error"), Result->GetStringField(TEXT("error_code")), FString(TEXT("STALE_EDIT_PLAN")));
	TestEqual(TEXT("Stale refusal preserves new work"), Branch->NodeComment, FString(TEXT("newer work")));
	TestTrue(TEXT("Preview for sibling graph guard"), PlanGraphEdit(Input, Result)); Apply = Ticket(Result->GetStringField(TEXT("plan_id")));
	UEdGraph* Sibling = FBlueprintEditorUtils::CreateNewGraph(Blueprint, TEXT("Sibling"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
	Blueprint->MacroGraphs.Add(Sibling);
	TestFalse(TEXT("Adding another graph invalidates preview"), ApplyGraphEdit(Apply, Result));
	TestTrue(TEXT("Preview for expiry"), PlanGraphEdit(Input, Result)); Apply = Ticket(Result->GetStringField(TEXT("plan_id")));
	ExpireGraphEditForTests(Apply->GetStringField(TEXT("plan_id")));
	TestFalse(TEXT("Expired checkpoint refuses"), ApplyGraphEdit(Apply, Result));
	TestEqual(TEXT("Expiry code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("EDIT_PLAN_EXPIRED")));
	TestTrue(TEXT("Preview for mid-batch failure"), PlanGraphEdit(Input, Result)); Apply = Ticket(Result->GetStringField(TEXT("plan_id")));
	SetGraphEditFailureAfterForTests(1);
	TestFalse(TEXT("Fault after first write restores partial batch"), ApplyGraphEdit(Apply, Result));
	SetGraphEditFailureAfterForTests(-1);
	TestTrue(TEXT("Failure verifies restored fields"), Result->GetBoolField(TEXT("fields_restored")));
	TestEqual(TEXT("Failure restored coordinates"), Branch->NodePosX, 64);
	TestEqual(TEXT("Failure never changes later literal"), Branch->GetConditionPin()->DefaultValue, OriginalValue);
	TestTrue(TEXT("Preview for post-apply newer work"), PlanGraphEdit(Input, Result)); Apply = Ticket(Result->GetStringField(TEXT("plan_id")));
	TestTrue(TEXT("Apply before conflict"), ApplyGraphEdit(Apply, Result));
	Branch->NodePosY = 900;
	TestFalse(TEXT("Rollback refuses subsequent edits"), RollbackGraphEdit(Apply, Result));
	TestEqual(TEXT("New coordinate retained"), Branch->NodePosY, 900);
	TestEqual(TEXT("Stale rollback keeps applied value"), Branch->GetConditionPin()->DefaultValue, FString(TEXT("false")));
	// Linking a condition changes whether it is writable; never disconnect it.
	UEdGraphPin* Output = Branch->CreatePin(EGPD_Output, UEdGraphSchema_K2::PC_Boolean, TEXT("ProbeOutput"));
	Branch->GetConditionPin()->MakeLinkTo(Output);
	TestFalse(TEXT("Linked Branch condition refused"), PlanGraphEdit(Input, Result));
	TestTrue(TEXT("No link removed by refusal"), Branch->GetConditionPin()->LinkedTo.Contains(Output));
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeBlueprintScalarDeclarationsTest,
	"VFXForge.Blueprint.ScalarDeclarations", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeBlueprintScalarDeclarationsTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeBlueprintGraphOperations;
	UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(AActor::StaticClass(), GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("BP_ScalarDeclarations")), BPTYPE_Normal, TEXT("ScalarDeclarationsTests"));
	if (!TestNotNull(TEXT("Transient normal Blueprint"), Blueprint)) return false;
	UEdGraph* Graph = FBlueprintEditorUtils::FindEventGraph(Blueprint);
	if (!TestNotNull(TEXT("Owned graph anchors class identity"), Graph)) return false;
	FEdGraphPinType ExistingType; ExistingType.PinCategory = UEdGraphSchema_K2::PC_Boolean;
	TestTrue(TEXT("Existing variable fixture"), FBlueprintEditorUtils::AddMemberVariable(Blueprint, TEXT("ExistingValue"), ExistingType));
	Blueprint->NewVariables[0].SetMetaData(TEXT("ToolTip"), TEXT("Preserve authored metadata"));
	const FGuid ExistingGuid = Blueprint->NewVariables[0].VarGuid;
	const int32 InitialNodes = Graph->Nodes.Num();
	TSharedPtr<FJsonObject> Result;
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), Blueprint->GetPathName());
	Input->SetStringField(TEXT("graph_path"), Graph->GetPathName());
	Input->SetStringField(TEXT("session_id"), TEXT("scalar-declaration-fixture"));
	auto Operation = [](const TCHAR* Name, const TCHAR* Type, const TSharedPtr<FJsonValue>& Value)
	{
		TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("operation"), TEXT("declare_scalar_variable"));
		Json->SetStringField(TEXT("variable_name"), Name); Json->SetStringField(TEXT("variable_type"), Type); Json->SetField(TEXT("value"), Value);
		return Json;
	};
	const FString Label = TEXT("Energy \"response\"\nTiếng Việt \\ path");
	TArray<TSharedPtr<FJsonValue>> Operations = {
		MakeShared<FJsonValueObject>(Operation(TEXT("bEnabled"), TEXT("bool"), MakeShared<FJsonValueBoolean>(true))),
		MakeShared<FJsonValueObject>(Operation(TEXT("Counter"), TEXT("int32"), MakeShared<FJsonValueNumber>(MIN_int32))),
		MakeShared<FJsonValueObject>(Operation(TEXT("Gain"), TEXT("float"), MakeShared<FJsonValueNumber>(1.25))),
		MakeShared<FJsonValueObject>(Operation(TEXT("Phase"), TEXT("double"), MakeShared<FJsonValueNumber>(1.2345678901234567))),
		MakeShared<FJsonValueObject>(Operation(TEXT("Mode"), TEXT("name"), MakeShared<FJsonValueString>(TEXT("Test Mode")))),
		MakeShared<FJsonValueObject>(Operation(TEXT("Label"), TEXT("string"), MakeShared<FJsonValueString>(Label))),
		MakeShared<FJsonValueObject>(Operation(TEXT("EmptyLabel"), TEXT("string"), MakeShared<FJsonValueString>(TEXT("")))) };
	Input->SetArrayField(TEXT("operations"), Operations);
	const auto InitialStatus = Blueprint->Status;
	UClass* InitialSkeleton = Blueprint->SkeletonGeneratedClass;
	UClass* InitialGenerated = Blueprint->GeneratedClass;
	if (!TestTrue(TEXT("Previews all scalar types"), PlanGraphEdit(Input, Result))) return false;
	TestEqual(TEXT("No declaration written by preview"), Blueprint->NewVariables.Num(), 1);
	TestTrue(TEXT("Preview preserves stored compile status"), Blueprint->Status == InitialStatus);
	TestEqual(TEXT("Preview complete"), Result->GetArrayField(TEXT("changes")).Num(), 7);
	auto Ticket = [&](const FString& Id)
	{
		TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("asset_path"), Blueprint->GetPathName()); Json->SetStringField(TEXT("graph_path"), Graph->GetPathName());
		Json->SetStringField(TEXT("session_id"), TEXT("scalar-declaration-fixture")); Json->SetStringField(TEXT("plan_id"), Id); Json->SetBoolField(TEXT("approved"), true);
		return Json;
	};
	TSharedRef<FJsonObject> Apply = Ticket(Result->GetStringField(TEXT("plan_id")));
	FVFXForgeToolRegistry Registry; FVFXForgeBlueprintToolset Toolset; Toolset.RegisterTools(Registry);
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>&) { return true; }));
	if (!TestTrue(TEXT("Scalar batch applies through gated registry"), Registry.ExecuteTool(TEXT("Blueprint"), TEXT("apply_blueprint_graph_edit"), Apply, Result))) return false;
	TestEqual(TEXT("Appends seven declarations"), Blueprint->NewVariables.Num(), 8);
	TestTrue(TEXT("Declaration compile explicitly required"), Result->GetBoolField(TEXT("declaration_compile_required")));
	TestTrue(TEXT("No implicit skeleton regeneration"), Blueprint->SkeletonGeneratedClass == InitialSkeleton);
	TestTrue(TEXT("No implicit full generated-class replacement"), Blueprint->GeneratedClass == InitialGenerated);
	TestNull(TEXT("Generated class still does not expose uncompiled Gain"), FindFProperty<FProperty>(Blueprint->GeneratedClass, TEXT("Gain")));
	TestEqual(TEXT("Original variable GUID retained"), Blueprint->NewVariables[0].VarGuid, ExistingGuid);
	TestEqual(TEXT("Original metadata retained"), Blueprint->NewVariables[0].GetMetaData(TEXT("ToolTip")), FString(TEXT("Preserve authored metadata")));
	TSharedRef<FJsonObject> DuplicateUncompiled = MakeShared<FJsonObject>();
	DuplicateUncompiled->SetStringField(TEXT("asset_path"), Blueprint->GetPathName()); DuplicateUncompiled->SetStringField(TEXT("graph_path"), Graph->GetPathName());
	DuplicateUncompiled->SetStringField(TEXT("session_id"), TEXT("duplicate-uncompiled-fixture"));
	DuplicateUncompiled->SetArrayField(TEXT("operations"), { MakeShared<FJsonValueObject>(Operation(TEXT("Gain"), TEXT("float"), MakeShared<FJsonValueNumber>(2))) });
	TestFalse(TEXT("Uncompiled declaration also blocks duplicate name"), PlanGraphEdit(DuplicateUncompiled, Result));
	TestEqual(TEXT("Graph nodes untouched"), Graph->Nodes.Num(), InitialNodes);
	TestTrue(TEXT("Scalar batch rollback restores declarations"), RollbackGraphEdit(Apply, Result));
	TestEqual(TEXT("Only original declaration remains"), Blueprint->NewVariables.Num(), 1);
	TestEqual(TEXT("Rollback does not remove graph nodes"), Graph->Nodes.Num(), InitialNodes);
	TestEqual(TEXT("Rollback retains original GUID"), Blueprint->NewVariables[0].VarGuid, ExistingGuid);
	TestTrue(TEXT("Fresh scalar preview for failure recovery"), PlanGraphEdit(Input, Result)); Apply = Ticket(Result->GetStringField(TEXT("plan_id")));
	SetGraphEditFailureAfterForTests(2);
	TestFalse(TEXT("Failure after two declaration writes refuses success"), ApplyGraphEdit(Apply, Result));
	SetGraphEditFailureAfterForTests(-1);
	TestTrue(TEXT("Partial declarations exactly restored"), Result->GetBoolField(TEXT("fields_restored")));
	TestEqual(TEXT("Failure preserves original declaration count"), Blueprint->NewVariables.Num(), 1);
	// The mixed batch's field writes run before declaration appends; checkpoint
	// recovery must restore both without removing unrelated native nodes.
	UK2Node_IfThenElse* MoveTarget = NewObject<UK2Node_IfThenElse>(Graph);
	Graph->AddNode(MoveTarget, false, false); MoveTarget->CreateNewGuid(); MoveTarget->AllocateDefaultPins();
	MoveTarget->NodePosX = 80;
	TSharedRef<FJsonObject> Move = MakeShared<FJsonObject>();
	Move->SetStringField(TEXT("operation"), TEXT("move_node")); Move->SetStringField(TEXT("node_id"), MoveTarget->NodeGuid.ToString(EGuidFormats::DigitsWithHyphens));
	Move->SetNumberField(TEXT("x"), 400); Move->SetNumberField(TEXT("y"), 160);
	Input->SetArrayField(TEXT("operations"), { Operations[0], MakeShared<FJsonValueObject>(Move), Operations[1] });
	TestTrue(TEXT("Mixed declaration/position preview"), PlanGraphEdit(Input, Result)); Apply = Ticket(Result->GetStringField(TEXT("plan_id")));
	SetGraphEditFailureAfterForTests(2);
	TestFalse(TEXT("Mixed failure after move and first declaration"), ApplyGraphEdit(Apply, Result));
	SetGraphEditFailureAfterForTests(-1);
	TestTrue(TEXT("Mixed failure restores all checkpointed fields"), Result->GetBoolField(TEXT("fields_restored")));
	TestEqual(TEXT("Mixed failure restores node position"), MoveTarget->NodePosX, 80);
	TestEqual(TEXT("Mixed failure removes only new declarations"), Blueprint->NewVariables.Num(), 1);
	TestTrue(TEXT("Mixed preview retry"), PlanGraphEdit(Input, Result)); Apply = Ticket(Result->GetStringField(TEXT("plan_id")));
	TestTrue(TEXT("Mixed apply succeeds"), ApplyGraphEdit(Apply, Result));
	TestTrue(TEXT("Mixed rollback succeeds"), RollbackGraphEdit(Apply, Result));
	TestEqual(TEXT("Mixed rollback restores exact coordinates"), MoveTarget->NodePosX, 80);
	TestEqual(TEXT("Mixed rollback retains all graph nodes"), Graph->Nodes.Num(), InitialNodes + 1);
	Input->SetArrayField(TEXT("operations"), Operations);
	TestTrue(TEXT("Preview for metadata stale guard"), PlanGraphEdit(Input, Result)); Apply = Ticket(Result->GetStringField(TEXT("plan_id")));
	Blueprint->NewVariables[0].SetMetaData(TEXT("ToolTip"), TEXT("Newer metadata"));
	TestFalse(TEXT("Metadata change invalidates ticket"), ApplyGraphEdit(Apply, Result));
	TestEqual(TEXT("Metadata stale error"), Result->GetStringField(TEXT("error_code")), FString(TEXT("STALE_EDIT_PLAN")));
	TestEqual(TEXT("No metadata overwrite"), Blueprint->NewVariables[0].GetMetaData(TEXT("ToolTip")), FString(TEXT("Newer metadata")));
	// Native validator, scalar JSON typing and numeric bounds must fail closed.
	auto Refuses = [&](const TSharedRef<FJsonObject>& Op, const TCHAR* Message)
	{
		Input->SetArrayField(TEXT("operations"), { MakeShared<FJsonValueObject>(Op) });
		TestFalse(Message, PlanGraphEdit(Input, Result)); TestEqual(TEXT("Refusal adds no declaration"), Blueprint->NewVariables.Num(), 1);
	};
	Refuses(Operation(TEXT("ExistingValue"), TEXT("bool"), MakeShared<FJsonValueBoolean>(false)), TEXT("Existing local name refuses"));
	Refuses(Operation(TEXT("CustomTimeDilation"), TEXT("float"), MakeShared<FJsonValueNumber>(1)), TEXT("Inherited native name refuses"));
	Refuses(Operation(TEXT("Bad.Name"), TEXT("bool"), MakeShared<FJsonValueBoolean>(true)), TEXT("Invalid identifier refuses"));
	Refuses(Operation(TEXT("WrongBool"), TEXT("bool"), MakeShared<FJsonValueString>(TEXT("true"))), TEXT("String boolean refuses"));
	Refuses(Operation(TEXT("Fractional"), TEXT("int32"), MakeShared<FJsonValueNumber>(1.5)), TEXT("Fractional int refuses"));
	Refuses(Operation(TEXT("Overflow"), TEXT("int32"), MakeShared<FJsonValueNumber>(2147483648.0)), TEXT("Int overflow refuses"));
	Refuses(Operation(TEXT("FloatOverflow"), TEXT("float"), MakeShared<FJsonValueNumber>(1e100)), TEXT("Float overflow refuses"));
	Refuses(Operation(TEXT("FloatUnderflow"), TEXT("float"), MakeShared<FJsonValueNumber>(1e-100)), TEXT("Float underflow refuses, not silently zero"));
	Refuses(Operation(TEXT("Unsupported"), TEXT("vector"), MakeShared<FJsonValueString>(TEXT("0,0,0"))), TEXT("Unsupported struct refuses without fallback"));
	Refuses(Operation(TEXT("WrongName"), TEXT("name"), MakeShared<FJsonValueNumber>(12)), TEXT("Non-string name refuses"));
	Refuses(Operation(TEXT("HugeString"), TEXT("string"), MakeShared<FJsonValueString>(FString::ChrN(4097, TEXT('x')))), TEXT("String budget refuses"));
	Input->SetArrayField(TEXT("operations"), {
		MakeShared<FJsonValueObject>(Operation(TEXT("Duplicate"), TEXT("bool"), MakeShared<FJsonValueBoolean>(true))),
		MakeShared<FJsonValueObject>(Operation(TEXT("duplicate"), TEXT("bool"), MakeShared<FJsonValueBoolean>(false))) });
	TestFalse(TEXT("Case-insensitive duplicate declarations refuse"), PlanGraphEdit(Input, Result));
	Input->SetArrayField(TEXT("operations"), { MakeShared<FJsonValueObject>(Operation(TEXT("RoundedFloat"), TEXT("float"), MakeShared<FJsonValueNumber>(0.1))) });
	TestTrue(TEXT("Representable float rounding is explicitly previewed"), PlanGraphEdit(Input, Result));
	TestTrue(TEXT("Float preview flags binary32 rounding"), Result->GetArrayField(TEXT("changes"))[0]->AsObject()->GetBoolField(TEXT("default_rounding_applied")));
	ExpireGraphEditForTests(Result->GetStringField(TEXT("plan_id")));
	Input->SetArrayField(TEXT("operations"), Operations);
	TestTrue(TEXT("Preview for child introduced later"), PlanGraphEdit(Input, Result)); Apply = Ticket(Result->GetStringField(TEXT("plan_id")));
	UBlueprint* Child = FKismetEditorUtilities::CreateBlueprint(Blueprint->GeneratedClass, GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("BP_ScalarChild")), BPTYPE_Normal, TEXT("ScalarDeclarationsTests"));
	if (!TestNotNull(TEXT("Loaded descendant fixture"), Child)) return false;
	TestTrue(TEXT("Child owns colliding Gain name"), FBlueprintEditorUtils::AddMemberVariable(Child, TEXT("Gain"), ExistingType));
	const FGuid ChildGuid = Child->NewVariables[0].VarGuid;
	TestFalse(TEXT("New descendant blocks previously reviewed parent edit"), ApplyGraphEdit(Apply, Result));
	TestEqual(TEXT("Dependent refusal is explicit"), Result->GetStringField(TEXT("error_code")), FString(TEXT("EDIT_DEPENDENTS_UNSUPPORTED")));
	TestFalse(TEXT("Parent with descendant cannot issue a new declaration ticket"), PlanGraphEdit(Input, Result));
	TestEqual(TEXT("Child declaration count preserved"), Child->NewVariables.Num(), 1);
	TestEqual(TEXT("Child variable not renamed"), Child->NewVariables[0].VarName, FName(TEXT("Gain")));
	TestEqual(TEXT("Child variable GUID preserved"), Child->NewVariables[0].VarGuid, ChildGuid);
	// Another tool can edit an ancestor's uncompiled declaration list without
	// changing this child's inspected graph or class object paths.
	UBlueprint* OtherParent = FKismetEditorUtilities::CreateBlueprint(AActor::StaticClass(), GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("BP_AncestorGuard")), BPTYPE_Normal, TEXT("ScalarDeclarationsTests"));
	if (!TestNotNull(TEXT("Ancestor-change fixture parent"), OtherParent)) return false;
	UBlueprint* OtherChild = FKismetEditorUtilities::CreateBlueprint(OtherParent->GeneratedClass, GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("BP_AncestorGuardChild")), BPTYPE_Normal, TEXT("ScalarDeclarationsTests"));
	if (!TestNotNull(TEXT("Ancestor-change leaf child"), OtherChild)) return false;
	TSharedRef<FJsonObject> OtherInput = MakeShared<FJsonObject>();
	OtherInput->SetStringField(TEXT("asset_path"), OtherChild->GetPathName()); OtherInput->SetStringField(TEXT("graph_path"), FBlueprintEditorUtils::FindEventGraph(OtherChild)->GetPathName());
	OtherInput->SetStringField(TEXT("session_id"), TEXT("ancestor-guard-fixture"));
	OtherInput->SetArrayField(TEXT("operations"), { MakeShared<FJsonValueObject>(Operation(TEXT("ProposedValue"), TEXT("bool"), MakeShared<FJsonValueBoolean>(true))) });
	if (!TestTrue(TEXT("Leaf child scalar preview"), PlanGraphEdit(OtherInput, Result))) return false;
	TSharedRef<FJsonObject> OtherApply = MakeShared<FJsonObject>();
	OtherApply->SetStringField(TEXT("asset_path"), OtherInput->GetStringField(TEXT("asset_path"))); OtherApply->SetStringField(TEXT("graph_path"), OtherInput->GetStringField(TEXT("graph_path")));
	OtherApply->SetStringField(TEXT("session_id"), TEXT("ancestor-guard-fixture")); OtherApply->SetStringField(TEXT("plan_id"), Result->GetStringField(TEXT("plan_id"))); OtherApply->SetBoolField(TEXT("approved"), true);
	FBPVariableDescription PendingParent;
	PendingParent.VarName = TEXT("ProposedValue"); PendingParent.VarGuid = FGuid::NewGuid(); PendingParent.VarType = ExistingType;
	OtherParent->NewVariables.Add(PendingParent);
	TestFalse(TEXT("Ancestor's pending name collision is revalidated at apply"), ApplyGraphEdit(OtherApply, Result));
	TestEqual(TEXT("Ancestor conflict refusal code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("EDIT_VARIABLE_NAME_CONFLICT")));
	TestEqual(TEXT("Child still has no declaration"), OtherChild->NewVariables.Num(), 0);
	// Compile evidence is deliberately separate from the reversible declaration step.
	UBlueprint* CompileFixture = FKismetEditorUtilities::CreateBlueprint(AActor::StaticClass(), GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("BP_ScalarCompile")), BPTYPE_Normal, TEXT("ScalarDeclarationsTests"));
	if (!TestNotNull(TEXT("Separate compile fixture"), CompileFixture)) return false;
	Input->SetStringField(TEXT("asset_path"), CompileFixture->GetPathName());
	Input->SetStringField(TEXT("graph_path"), FBlueprintEditorUtils::FindEventGraph(CompileFixture)->GetPathName());
	if (!TestTrue(TEXT("Compile fixture preview"), PlanGraphEdit(Input, Result))) return false;
	TSharedRef<FJsonObject> CompileApply = MakeShared<FJsonObject>();
	CompileApply->SetStringField(TEXT("asset_path"), CompileFixture->GetPathName()); CompileApply->SetStringField(TEXT("graph_path"), FBlueprintEditorUtils::FindEventGraph(CompileFixture)->GetPathName());
	CompileApply->SetStringField(TEXT("session_id"), TEXT("scalar-declaration-fixture")); CompileApply->SetStringField(TEXT("plan_id"), Result->GetStringField(TEXT("plan_id"))); CompileApply->SetBoolField(TEXT("approved"), true);
	if (!TestTrue(TEXT("Compile fixture applies declarations"), ApplyGraphEdit(CompileApply, Result))) return false;
	TSharedRef<FJsonObject> CompileInput = MakeShared<FJsonObject>(); CompileInput->SetStringField(TEXT("asset_path"), CompileFixture->GetPathName());
	if (!TestTrue(TEXT("Explicit full compile succeeds"), CompileBlueprint(CompileInput, Result))) return false;
	UObject* CDO = CompileFixture->GeneratedClass->GetDefaultObject(false);
	if (!TestNotNull(TEXT("Explicitly compiled CDO"), CDO)) return false;
	const auto* Bool = FindFProperty<FBoolProperty>(CompileFixture->GeneratedClass, TEXT("bEnabled"));
	const auto* Int = FindFProperty<FIntProperty>(CompileFixture->GeneratedClass, TEXT("Counter"));
	const auto* Float = FindFProperty<FFloatProperty>(CompileFixture->GeneratedClass, TEXT("Gain"));
	const auto* Double = FindFProperty<FDoubleProperty>(CompileFixture->GeneratedClass, TEXT("Phase"));
	const auto* Name = FindFProperty<FNameProperty>(CompileFixture->GeneratedClass, TEXT("Mode"));
	const auto* String = FindFProperty<FStrProperty>(CompileFixture->GeneratedClass, TEXT("Label"));
	const auto* EmptyString = FindFProperty<FStrProperty>(CompileFixture->GeneratedClass, TEXT("EmptyLabel"));
	if (!TestNotNull(TEXT("Bool reflected"), Bool) || !TestNotNull(TEXT("Int32 reflected"), Int) || !TestNotNull(TEXT("Float reflected, not double"), Float)
		|| !TestNotNull(TEXT("Double reflected"), Double) || !TestNotNull(TEXT("Name reflected"), Name) || !TestNotNull(TEXT("String reflected"), String) || !TestNotNull(TEXT("Empty string reflected"), EmptyString)) return false;
	TestTrue(TEXT("Compiled bool default"), Bool->GetPropertyValue_InContainer(CDO));
	TestEqual(TEXT("Compiled int32 boundary"), Int->GetPropertyValue_InContainer(CDO), MIN_int32);
	TestEqual(TEXT("Compiled float default"), Float->GetPropertyValue_InContainer(CDO), 1.25f);
	TestEqual(TEXT("Compiled double precision"), Double->GetPropertyValue_InContainer(CDO), 1.2345678901234567);
	TestEqual(TEXT("Compiled name with space"), Name->GetPropertyValue_InContainer(CDO), FName(TEXT("Test Mode")));
	TestEqual(TEXT("Compiled string preserved verbatim"), String->GetPropertyValue_InContainer(CDO), Label);
	TestEqual(TEXT("Compiled empty string"), EmptyString->GetPropertyValue_InContainer(CDO), FString());
	TestFalse(TEXT("Old ticket cannot rollback after explicit compilation"), RollbackGraphEdit(CompileApply, Result));
	TestEqual(TEXT("Compiled state invalidates rollback"), Result->GetStringField(TEXT("error_code")), FString(TEXT("STALE_EDIT_PLAN")));
	return true;
}
#endif
