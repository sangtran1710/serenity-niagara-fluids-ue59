#include "VFXForgeBlueprintToolset.h"

#include "VFXForgeCameraShakeTools.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "VFXForgeBlueprintGraphOperations.h"

namespace
{
constexpr TCHAR BlueprintToolsetName[] = TEXT("Blueprint");

TSharedRef<FJsonObject> StringProperty(const FString& Description)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("string"));
	Property->SetStringField(TEXT("description"), Description);
	return Property;
}

TSharedRef<FJsonObject> IntegerProperty(const FString& Description, int32 Minimum, int32 Maximum)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("integer"));
	Property->SetNumberField(TEXT("minimum"), Minimum);
	Property->SetNumberField(TEXT("maximum"), Maximum);
	Property->SetStringField(TEXT("description"), Description);
	return Property;
}

TSharedRef<FJsonObject> BoolProperty(const FString& Description)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("boolean"));
	Property->SetStringField(TEXT("description"), Description);
	return Property;
}

TSharedRef<FJsonObject> StringArrayProperty(const FString& Description, int32 MinItems, int32 MaxItems)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("array"));
	Property->SetObjectField(TEXT("items"), StringProperty(TEXT("GUID string.")));
	Property->SetNumberField(TEXT("minItems"), MinItems);
	Property->SetNumberField(TEXT("maxItems"), MaxItems);
	Property->SetStringField(TEXT("description"), Description);
	return Property;
}

TSharedRef<FJsonObject> ObjectSchema(const TMap<FString, TSharedRef<FJsonObject>>& Properties, const TArray<FString>& Required)
{
	TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
	Schema->SetStringField(TEXT("type"), TEXT("object"));
	Schema->SetBoolField(TEXT("additionalProperties"), false);
	TSharedRef<FJsonObject> PropertyObject = MakeShared<FJsonObject>();
	for (const TPair<FString, TSharedRef<FJsonObject>>& Pair : Properties) PropertyObject->SetObjectField(Pair.Key, Pair.Value);
	Schema->SetObjectField(TEXT("properties"), PropertyObject);
	TArray<TSharedPtr<FJsonValue>> RequiredValues;
	for (const FString& Name : Required) RequiredValues.Add(MakeShared<FJsonValueString>(Name));
	Schema->SetArrayField(TEXT("required"), RequiredValues);
	return Schema;
}

TSharedRef<FJsonObject> NodeSchema()
{
	TSharedRef<FJsonObject> NodeTypes = MakeShared<FJsonObject>();
	NodeTypes->SetStringField(TEXT("type"), TEXT("string"));
	NodeTypes->SetArrayField(TEXT("enum"), { MakeShared<FJsonValueString>(TEXT("call_function")), MakeShared<FJsonValueString>(TEXT("set_variable")), MakeShared<FJsonValueString>(TEXT("get_variable")), MakeShared<FJsonValueString>(TEXT("float_greater_than")), MakeShared<FJsonValueString>(TEXT("branch")), MakeShared<FJsonValueString>(TEXT("input_key")), MakeShared<FJsonValueString>(TEXT("reroute")) });
	return ObjectSchema({
		{ TEXT("asset_path"), StringProperty(TEXT("Blueprint asset object or package path.")) },
		{ TEXT("graph_name"), StringProperty(TEXT("Existing function graph name.")) },
		{ TEXT("node_id"), StringProperty(TEXT("Caller-selected unique GUID used to address the new node.")) },
		{ TEXT("node_type"), NodeTypes },
		{ TEXT("function_owner_class"), StringProperty(TEXT("Required for call_function: UClass object path.")) },
		{ TEXT("function_name"), StringProperty(TEXT("Required for call_function: exact reflected UFunction name.")) },
		{ TEXT("variable_name"), StringProperty(TEXT("Required for set_variable: exact Blueprint or component variable name.")) },
		{ TEXT("key"), StringProperty(TEXT("Required for input_key: registered Unreal key name, for example One, R, or Zero.")) },
	}, { TEXT("asset_path"), TEXT("graph_name"), TEXT("node_id"), TEXT("node_type") });
}
}

void FVFXForgeBlueprintToolset::RegisterTools(FVFXForgeToolRegistry& Registry)
{
	VFXForgeCameraShakeTools::Register(Registry);
	const TSharedRef<FJsonObject> FunctionSchema = ObjectSchema({ { TEXT("asset_path"), StringProperty(TEXT("Blueprint asset object or package path.")) }, { TEXT("function_name"), StringProperty(TEXT("Function graph to create or return.")) } }, { TEXT("asset_path"), TEXT("function_name") });
	const TSharedRef<FJsonObject> MemberVariableSchema = ObjectSchema({ { TEXT("asset_path"), StringProperty(TEXT("Blueprint asset object or package path.")) }, { TEXT("variable_name"), StringProperty(TEXT("Exact new member-variable name.")) }, { TEXT("variable_type"), StringProperty(TEXT("Exact supported type: niagara_actor or niagara_system.")) } }, { TEXT("asset_path"), TEXT("variable_name"), TEXT("variable_type") });
	const TSharedRef<FJsonObject> FunctionInputSchema = ObjectSchema({ { TEXT("asset_path"), StringProperty(TEXT("Blueprint asset object or package path.")) }, { TEXT("graph_name"), StringProperty(TEXT("Existing function graph name.")) }, { TEXT("parameter_name"), StringProperty(TEXT("Exact new function parameter name.")) }, { TEXT("parameter_type"), StringProperty(TEXT("Only 'float' is currently supported.")) } }, { TEXT("asset_path"), TEXT("graph_name"), TEXT("parameter_name"), TEXT("parameter_type") });
	const TSharedRef<FJsonObject> BeginPlaySchema = ObjectSchema({ { TEXT("asset_path"), StringProperty(TEXT("Blueprint asset object or package path.")) } }, { TEXT("asset_path") });
	const TSharedRef<FJsonObject> PinSchema = ObjectSchema({
		{ TEXT("asset_path"), StringProperty(TEXT("Blueprint asset object or package path.")) },
		{ TEXT("graph_name"), StringProperty(TEXT("Existing EventGraph or function graph name (required unless graph_path is supplied).")) },
		{ TEXT("graph_path"), StringProperty(TEXT("Optional exact owned graph path.")) },
		{ TEXT("node_id"), StringProperty(TEXT("Node GUID.")) },
		{ TEXT("pin_name"), StringProperty(TEXT("Exact input pin name (required unless pin_id is supplied).")) },
		{ TEXT("pin_id"), StringProperty(TEXT("Optional exact pin GUID from inspect_blueprint_graph to disambiguate duplicate/split pins.")) },
		{ TEXT("value"), StringProperty(TEXT("Literal pin default.")) },
	}, { TEXT("asset_path"), TEXT("node_id"), TEXT("value") });
	const TSharedRef<FJsonObject> EndpointSchema = ObjectSchema({
		{ TEXT("node_id"), StringProperty(TEXT("Exact node GUID.")) },
		{ TEXT("pin_name"), StringProperty(TEXT("Exact pin name (required unless pin_id is supplied).")) },
		{ TEXT("pin_id"), StringProperty(TEXT("Optional exact pin GUID from inspect_blueprint_graph to disambiguate duplicate/orphaned/split pins.")) },
	}, { TEXT("node_id") });
	const TSharedRef<FJsonObject> ConnectSchema = ObjectSchema({
		{ TEXT("asset_path"), StringProperty(TEXT("Blueprint asset object or package path.")) },
		{ TEXT("graph_name"), StringProperty(TEXT("Existing EventGraph or function graph name (required unless graph_path is supplied).")) },
		{ TEXT("graph_path"), StringProperty(TEXT("Optional exact owned graph path (supports MacroGraph, ConstructionScript, secondary UbergraphPages).")) },
		{ TEXT("from"), EndpointSchema },
		{ TEXT("to"), EndpointSchema },
		{ TEXT("allow_replace_existing"), BoolProperty(TEXT("Optional, default true. Set false to refuse connections that would break existing link(s).")) },
		{ TEXT("allow_conversion_node"), BoolProperty(TEXT("Optional, default true. Set false to refuse connections that spawn conversion nodes or pin promotion.")) },
	}, { TEXT("asset_path"), TEXT("from"), TEXT("to") });
	const TSharedRef<FJsonObject> DisconnectSchema = ObjectSchema({
		{ TEXT("asset_path"), StringProperty(TEXT("Blueprint asset object or package path.")) },
		{ TEXT("graph_name"), StringProperty(TEXT("Existing EventGraph or function graph name (required unless graph_path is supplied).")) },
		{ TEXT("graph_path"), StringProperty(TEXT("Optional exact owned graph path.")) },
		{ TEXT("from"), EndpointSchema },
		{ TEXT("to"), EndpointSchema },
	}, { TEXT("asset_path"), TEXT("from") });
	const TSharedRef<FJsonObject> RerouteSchema = ObjectSchema({
		{ TEXT("asset_path"), StringProperty(TEXT("Blueprint asset object or package path.")) },
		{ TEXT("graph_name"), StringProperty(TEXT("Existing EventGraph or function graph name (required unless graph_path is supplied).")) },
		{ TEXT("graph_path"), StringProperty(TEXT("Optional exact owned graph path.")) },
		{ TEXT("node_id"), StringProperty(TEXT("Optional unique GUID for the new Reroute node; auto-generated if omitted.")) },
		{ TEXT("x"), IntegerProperty(TEXT("Optional NodePosX. Defaults to 0 standalone, or midpoint of from/to when splicing."), -1000000, 1000000) },
		{ TEXT("y"), IntegerProperty(TEXT("Optional NodePosY. Defaults to 0 standalone, or midpoint of from/to when splicing."), -1000000, 1000000) },
		{ TEXT("comment"), StringProperty(TEXT("Optional comment label for the Reroute node.")) },
		{ TEXT("from"), EndpointSchema },
		{ TEXT("to"), EndpointSchema },
	}, { TEXT("asset_path") });
	const TSharedRef<FJsonObject> RemoveRerouteSchema = ObjectSchema({
		{ TEXT("asset_path"), StringProperty(TEXT("Blueprint asset object or package path.")) },
		{ TEXT("graph_name"), StringProperty(TEXT("Existing EventGraph or function graph name (required unless graph_path is supplied).")) },
		{ TEXT("graph_path"), StringProperty(TEXT("Optional exact owned graph path.")) },
		{ TEXT("node_id"), StringProperty(TEXT("Exact GUID of the UK2Node_Knot reroute node to remove.")) },
	}, { TEXT("asset_path"), TEXT("node_id") });
	const TSharedRef<FJsonObject> DeleteUnlinkedNodeSchema = ObjectSchema({
		{ TEXT("asset_path"), StringProperty(TEXT("Blueprint asset object or package path.")) },
		{ TEXT("graph_name"), StringProperty(TEXT("Existing EventGraph or function graph name (required unless graph_path is supplied).")) },
		{ TEXT("graph_path"), StringProperty(TEXT("Optional exact owned graph path.")) },
		{ TEXT("node_id"), StringProperty(TEXT("Exact GUID of an unlinked, user-deletable node to remove.")) },
	}, { TEXT("asset_path"), TEXT("node_id") });
	TSharedRef<FJsonObject> ColorSchema = MakeShared<FJsonObject>();
	ColorSchema->SetStringField(TEXT("type"), TEXT("object"));
	ColorSchema->SetBoolField(TEXT("additionalProperties"), false);
	TSharedRef<FJsonObject> ColorProps = MakeShared<FJsonObject>();
	for (const TCHAR* C : { TEXT("r"), TEXT("g"), TEXT("b"), TEXT("a") })
	{
		TSharedRef<FJsonObject> Num = MakeShared<FJsonObject>();
		Num->SetStringField(TEXT("type"), TEXT("number"));
		ColorProps->SetObjectField(C, Num);
	}
	ColorSchema->SetObjectField(TEXT("properties"), ColorProps);
	ColorSchema->SetArrayField(TEXT("required"), { MakeShared<FJsonValueString>(TEXT("r")), MakeShared<FJsonValueString>(TEXT("g")), MakeShared<FJsonValueString>(TEXT("b")) });
	const TSharedRef<FJsonObject> CommentBoxSchema = ObjectSchema({
		{ TEXT("asset_path"), StringProperty(TEXT("Blueprint asset object or package path.")) },
		{ TEXT("graph_name"), StringProperty(TEXT("Existing EventGraph or function graph name (required unless graph_path is supplied).")) },
		{ TEXT("graph_path"), StringProperty(TEXT("Optional exact owned graph path.")) },
		{ TEXT("node_id"), StringProperty(TEXT("Optional existing Comment Box GUID to update/resize, or custom GUID for a new Comment Box.")) },
		{ TEXT("comment"), StringProperty(TEXT("Comment header text (required when creating a new Comment Box).")) },
		{ TEXT("wrap_node_ids"), StringArrayProperty(TEXT("Optional list of node GUIDs to auto-compute Comment Box bounds around."), 1, 256) },
		{ TEXT("padding"), IntegerProperty(TEXT("Optional padding in px around wrap_node_ids (default 48)."), 0, 400) },
		{ TEXT("x"), IntegerProperty(TEXT("Optional NodePosX override."), -1000000, 1000000) },
		{ TEXT("y"), IntegerProperty(TEXT("Optional NodePosY override."), -1000000, 1000000) },
		{ TEXT("width"), IntegerProperty(TEXT("Optional NodeWidth override (64..20000)."), 64, 20000) },
		{ TEXT("height"), IntegerProperty(TEXT("Optional NodeHeight override (64..20000)."), 64, 20000) },
		{ TEXT("font_size"), IntegerProperty(TEXT("Optional header font size (8..72, default 18)."), 8, 72) },
		{ TEXT("move_mode"), StringProperty(TEXT("Optional Comment Box drag behavior: 'no_group_movement' (default on create) or 'group_movement'.")) },
		{ TEXT("color"), ColorSchema },
	}, { TEXT("asset_path") });
	const TSharedRef<FJsonObject> SaveBlueprintSchema = ObjectSchema({
		{ TEXT("asset_path"), StringProperty(TEXT("/Game/ Blueprint asset object or package path.")) },
		{ TEXT("compile"), BoolProperty(TEXT("Optional, default true. Compile with SkipSave before saving and refuse save if errors > 0.")) },
		{ TEXT("graph_name"), StringProperty(TEXT("Optional graph selector when checking expected_graph_revision.")) },
		{ TEXT("graph_path"), StringProperty(TEXT("Optional exact graph path when checking expected_graph_revision.")) },
		{ TEXT("expected_graph_revision"), StringProperty(TEXT("Optional graph_revision from inspect_blueprint_graph; refuses save if that graph changed.")) },
		{ TEXT("expected_package_revision"), StringProperty(TEXT("Required package_revision from inspect_blueprint_graph; hashes all persistent UObjects (graphs, node/comment properties, variables, templates, CDO defaults) and refuses save if anything in the Blueprint changed.")) },
	}, { TEXT("asset_path"), TEXT("expected_package_revision") });
	const TSharedRef<FJsonObject> InspectSchema = ObjectSchema({ { TEXT("asset_path"), StringProperty(TEXT("Blueprint asset object or package path.")) }, { TEXT("graph_name"), StringProperty(TEXT("Unique owned graph name; ambiguous names are refused.")) }, { TEXT("graph_path"), StringProperty(TEXT("Exact owned graph path from structure inventory, including macro or nested graph. If name is also supplied it must match.")) } }, { TEXT("asset_path") });
	InspectSchema->SetArrayField(TEXT("anyOf"), { MakeShared<FJsonValueObject>(ObjectSchema({}, { TEXT("graph_name") })), MakeShared<FJsonValueObject>(ObjectSchema({}, { TEXT("graph_path") })) });
	// anyOf only constrains selector presence, not the enclosing object's fields.
	for (const TSharedPtr<FJsonValue>& Alternative : InspectSchema->GetArrayField(TEXT("anyOf"))) Alternative->AsObject()->RemoveField(TEXT("additionalProperties"));
	const auto InspectProperties = InspectSchema->GetObjectField(TEXT("properties"));
	InspectProperties->SetObjectField(TEXT("node_offset"), IntegerProperty(TEXT("Default 0. Nonzero offsets require expected_graph_revision."), 0, MAX_int32));
	InspectProperties->SetObjectField(TEXT("node_limit"), IntegerProperty(TEXT("Node page size, default 128."), 1, 256));
	InspectProperties->SetObjectField(TEXT("pin_limit"), IntegerProperty(TEXT("Pins per node/signature, default 128. Truncation is explicit."), 1, 1024));
	InspectProperties->SetObjectField(TEXT("edge_limit"), IntegerProperty(TEXT("Outgoing edges per page, default 2048. Truncation is explicit."), 1, 8192));
	InspectProperties->SetObjectField(TEXT("expected_graph_revision"), StringProperty(TEXT("Fingerprint from the first page. Changed inspected graph data refuses with STALE_GRAPH_REVISION.")));
	const TSharedRef<FJsonObject> ArrangeSchema = ObjectSchema({
		{ TEXT("asset_path"), StringProperty(TEXT("Blueprint asset object or package path.")) },
		{ TEXT("graph_name"), StringProperty(TEXT("Optional: one EventGraph or function graph. Omit to arrange every editable event/function graph.")) },
		{ TEXT("graph_path"), StringProperty(TEXT("Optional exact owned graph path.")) },
		{ TEXT("preserve_comments"), BoolProperty(TEXT("Optional, default true. Keep UEdGraphNode_Comment boxes untouched instead of pulling them into the rank grid.")) },
		{ TEXT("preserve_reroutes"), BoolProperty(TEXT("Optional, default true. Keep hand-placed UK2Node_Knot reroute positions while tracing wires through them.")) },
		{ TEXT("node_ids"), StringArrayProperty(TEXT("Optional subset of node GUIDs to arrange."), 1, 512) },
		{ TEXT("expected_package_revision"), StringProperty(TEXT("Required when save_asset=true: package_revision from inspect_blueprint_graph; refuses saving if package changed.")) },
		{ TEXT("save_asset"), BoolProperty(TEXT("Required. Compile uses SkipSave so false never writes disk; true requires expected_package_revision.")) },
	}, { TEXT("asset_path"), TEXT("save_asset") });
	const TSharedRef<FJsonObject> CompileSchema = ObjectSchema({ { TEXT("asset_path"), StringProperty(TEXT("Blueprint asset object or package path.")) } }, { TEXT("asset_path") });
	TSharedRef<FJsonObject> InheritedProperty = MakeShared<FJsonObject>();
	InheritedProperty->SetStringField(TEXT("type"), TEXT("boolean"));
	InheritedProperty->SetStringField(TEXT("description"), TEXT("Optional, default false. Read bounded ancestor Blueprint variable declarations with owner identity, not native members or effective CDO defaults."));
	const TSharedRef<FJsonObject> StructureSchema = ObjectSchema({ { TEXT("asset_path"), StringProperty(TEXT("Blueprint asset object or package path.")) }, { TEXT("include_inherited_blueprint_variables"), InheritedProperty } }, { TEXT("asset_path") });
	TSharedRef<FJsonObject> PropertyNames = MakeShared<FJsonObject>();
	PropertyNames->SetStringField(TEXT("type"), TEXT("array"));
	PropertyNames->SetObjectField(TEXT("items"), StringProperty(TEXT("Exact reflected property name.")));
	PropertyNames->SetNumberField(TEXT("minItems"), 1);
	PropertyNames->SetNumberField(TEXT("maxItems"), 64);
	PropertyNames->SetBoolField(TEXT("uniqueItems"), true);
	const TSharedRef<FJsonObject> DefaultsSchema = ObjectSchema({ { TEXT("asset_path"), StringProperty(TEXT("Blueprint object or package path.")) }, { TEXT("property_names"), PropertyNames } }, { TEXT("asset_path"), TEXT("property_names") });
	TSharedRef<FJsonObject> Condition = MakeShared<FJsonObject>();
	Condition->SetStringField(TEXT("type"), TEXT("boolean"));
	TSharedRef<FJsonObject> MoveKind = StringProperty(TEXT("Move the addressed node, without changing links or automatically arranging comments."));
	MoveKind->SetStringField(TEXT("const"), TEXT("move_node"));
	TSharedRef<FJsonObject> BranchKind = StringProperty(TEXT("Change only an unlinked native Branch Condition boolean literal."));
	BranchKind->SetStringField(TEXT("const"), TEXT("set_branch_condition"));
	TSharedRef<FJsonObject> DeclareKind = StringProperty(TEXT("Add a class-scoped scalar declaration without skeleton/full compilation. Selected graph anchors asset context, not variable scope."));
	DeclareKind->SetStringField(TEXT("const"), TEXT("declare_scalar_variable"));
	TSharedRef<FJsonObject> ScalarType = StringProperty(TEXT("Exact scalar type; float is single precision, double is double precision."));
	ScalarType->SetArrayField(TEXT("enum"), { MakeShared<FJsonValueString>(TEXT("bool")), MakeShared<FJsonValueString>(TEXT("int32")), MakeShared<FJsonValueString>(TEXT("float")), MakeShared<FJsonValueString>(TEXT("double")), MakeShared<FJsonValueString>(TEXT("name")), MakeShared<FJsonValueString>(TEXT("string")) });
	TSharedRef<FJsonObject> ScalarValue = MakeShared<FJsonObject>();
	ScalarValue->SetArrayField(TEXT("type"), { MakeShared<FJsonValueString>(TEXT("boolean")), MakeShared<FJsonValueString>(TEXT("number")), MakeShared<FJsonValueString>(TEXT("string")) });
	ScalarValue->SetStringField(TEXT("description"), TEXT("Required. Must match variable_type: JSON boolean, finite number, or bounded string. No string-to-number coercion."));
	TSharedRef<FJsonObject> OperationItems = MakeShared<FJsonObject>();
	OperationItems->SetArrayField(TEXT("oneOf"), {
		MakeShared<FJsonValueObject>(ObjectSchema({ { TEXT("operation"), MoveKind }, { TEXT("node_id"), StringProperty(TEXT("Exact unique node GUID.")) }, { TEXT("x"), IntegerProperty(TEXT("Node X."), -1000000, 1000000) }, { TEXT("y"), IntegerProperty(TEXT("Node Y."), -1000000, 1000000) } }, { TEXT("operation"), TEXT("node_id"), TEXT("x"), TEXT("y") })),
		MakeShared<FJsonValueObject>(ObjectSchema({ { TEXT("operation"), BranchKind }, { TEXT("node_id"), StringProperty(TEXT("Exact unique Branch node GUID.")) }, { TEXT("value"), Condition } }, { TEXT("operation"), TEXT("node_id"), TEXT("value") })),
		MakeShared<FJsonValueObject>(ObjectSchema({ { TEXT("operation"), DeclareKind }, { TEXT("variable_name"), StringProperty(TEXT("Unique native-valid class member name, at most 100 characters; no automatic rename.")) }, { TEXT("variable_type"), ScalarType }, { TEXT("value"), ScalarValue } }, { TEXT("operation"), TEXT("variable_name"), TEXT("variable_type"), TEXT("value") })) });
	TSharedRef<FJsonObject> Operations = MakeShared<FJsonObject>();
	Operations->SetStringField(TEXT("type"), TEXT("array"));
	Operations->SetObjectField(TEXT("items"), OperationItems);
	Operations->SetNumberField(TEXT("minItems"), 1); Operations->SetNumberField(TEXT("maxItems"), 32);
	const auto EditAsset = StringProperty(TEXT("Exact native UBlueprint object path, not a package alias."));
	const auto EditGraph = StringProperty(TEXT("Exact locally owned native K2 graph path."));
	const auto EditSession = StringProperty(TEXT("Caller correlation label, 1-128 characters. Not authenticated user/session identity."));
	const auto PlanSchema = ObjectSchema({ { TEXT("asset_path"), EditAsset }, { TEXT("graph_path"), EditGraph }, { TEXT("session_id"), EditSession }, { TEXT("operations"), Operations } }, { TEXT("asset_path"), TEXT("graph_path"), TEXT("session_id"), TEXT("operations") });
	TSharedRef<FJsonObject> Approval = MakeShared<FJsonObject>();
	Approval->SetStringField(TEXT("type"), TEXT("boolean")); Approval->SetBoolField(TEXT("const"), true);
	const auto TicketSchema = ObjectSchema({ { TEXT("asset_path"), EditAsset }, { TEXT("graph_path"), EditGraph }, { TEXT("session_id"), EditSession }, { TEXT("plan_id"), StringProperty(TEXT("Process-local five-minute checkpoint from the reviewed preview.")) }, { TEXT("approved"), Approval } }, { TEXT("asset_path"), TEXT("graph_path"), TEXT("session_id"), TEXT("plan_id"), TEXT("approved") });

	struct FEntry { const TCHAR* Name; const TCHAR* Description; TSharedRef<FJsonObject> Schema; FVFXForgeToolExecute Execute; };
	const TArray<FEntry> Entries = {
		{ TEXT("plan_blueprint_graph_edit"), TEXT("Preview 1-32 node moves, unlinked native Branch literals or new class-scoped scalar declarations. Declarations require a normal leaf Blueprint, completed cached dependency index and no name conflicts; no implicit skeleton/full compile/save or child rename. Observes full local variable declarations and owned graph inspection, not full asset/CDO/disk state."), PlanSchema, FVFXForgeToolExecute::CreateStatic(&VFXForgeBlueprintGraphOperations::PlanGraphEdit) },
		{ TEXT("apply_blueprint_graph_edit"), TEXT("Apply exactly the reviewed stored batch after approved=true, matching identity and stale-state checks. Verifies checkpointed fields, restores them on bounded failure. No compile/save; package remains dirty. Existing Knowledge authoring gate applies."), TicketSchema, FVFXForgeToolExecute::CreateStatic(&VFXForgeBlueprintGraphOperations::ApplyGraphEdit) },
		{ TEXT("rollback_blueprint_graph_edit"), TEXT("Restore fields from an applied five-minute checkpoint only if observed state still matches. Refuses newer work; consumes checkpoint. Dirty/compiler/cache/runtime state is not rewound. Existing Knowledge authoring gate applies."), TicketSchema, FVFXForgeToolExecute::CreateStatic(&VFXForgeBlueprintGraphOperations::RollbackGraphEdit) },
		{ TEXT("inspect_blueprint_structure"), TEXT("Read class identity, local variables, graph inventory, declared interfaces and local construction-script components. Optionally read ancestor Blueprint variable declarations with provenance. Reader does not explicitly compile/save/instantiate/execute; normal PostLoad applies. Native members, effective defaults and runtime components are not expanded."), StructureSchema, FVFXForgeToolExecute::CreateStatic(&VFXForgeBlueprintGraphOperations::InspectBlueprint) },
		{ TEXT("inspect_blueprint_cached_defaults"), TEXT("Read up to 64 named scalar properties from an existing generated-class CDO without explicitly constructing a CDO or compiling; normal asset PostLoad applies. Reports unavailable/unsupported values and stored compile status, not runtime values or a fresh-compile guarantee."), DefaultsSchema, FVFXForgeToolExecute::CreateStatic(&VFXForgeBlueprintGraphOperations::InspectCachedDefaults) },
		{ TEXT("inspect_blueprint_dependencies"), TEXT("Read cached on-disk direct package dependencies for the selected Blueprint with exact asset/package identity, native flags, query/loading state and truncation. No scan/wait/save; excludes unsaved edits and transitive closure."), CompileSchema, FVFXForgeToolExecute::CreateStatic(&VFXForgeBlueprintGraphOperations::InspectDependencies) },
		{ TEXT("ensure_blueprint_function_graph"), TEXT("Create or return a Blueprint function graph with a callable entry node."), FunctionSchema, FVFXForgeToolExecute::CreateRaw(this, &FVFXForgeBlueprintToolset::EnsureFunctionGraph) },
		{ TEXT("add_blueprint_member_variable"), TEXT("Add one typed NiagaraActor or NiagaraSystem Blueprint member variable."), MemberVariableSchema, FVFXForgeToolExecute::CreateRaw(this, &FVFXForgeBlueprintToolset::AddMemberVariable) },
		{ TEXT("add_blueprint_function_input"), TEXT("Add one float input parameter to an existing Blueprint function graph."), FunctionInputSchema, FVFXForgeToolExecute::CreateRaw(this, &FVFXForgeBlueprintToolset::AddFunctionInput) },
		{ TEXT("ensure_blueprint_begin_play_event"), TEXT("Ensure EventGraph and exactly one AActor BeginPlay event."), BeginPlaySchema, FVFXForgeToolExecute::CreateRaw(this, &FVFXForgeBlueprintToolset::EnsureBeginPlayEvent) },
		{ TEXT("configure_blueprint_runtime_input"), TEXT("Configure an Actor Blueprint CDO to receive PIE input from a player without adding BeginPlay wiring."), ObjectSchema({ { TEXT("asset_path"), StringProperty(TEXT("Blueprint asset object or package path.")) }, { TEXT("player_index"), IntegerProperty(TEXT("Local player index that supplies input."), 0, 7) }, { TEXT("input_priority"), IntegerProperty(TEXT("Input stack priority for this actor."), -2147483647, 2147483647) } }, { TEXT("asset_path"), TEXT("player_index") }), FVFXForgeToolExecute::CreateRaw(this, &FVFXForgeBlueprintToolset::ConfigureRuntimeInput) },
		{ TEXT("add_blueprint_k2_node"), TEXT("Add one allowlisted K2 node: call_function, set_variable, get_variable, float_greater_than, branch, input_key, or reroute."), NodeSchema(), FVFXForgeToolExecute::CreateRaw(this, &FVFXForgeBlueprintToolset::AddK2Node) },
		{ TEXT("set_blueprint_k2_pin_default"), TEXT("Set one unlinked K2 input-pin default by exact node GUID and pin name."), PinSchema, FVFXForgeToolExecute::CreateRaw(this, &FVFXForgeBlueprintToolset::SetPinDefault) },
		{ TEXT("connect_blueprint_k2_pins"), TEXT("Connect two exact K2 pins (by pin_name or pin_id) through the graph schema. Supports optional allow_replace_existing/allow_conversion_node guards and reports replaced_link_count and created_conversion_node_ids."), ConnectSchema, FVFXForgeToolExecute::CreateRaw(this, &FVFXForgeBlueprintToolset::ConnectPins) },
		{ TEXT("disconnect_blueprint_k2_pins"), TEXT("Disconnect Blueprint K2 wires through the graph schema. Supply both 'from' and 'to' to break one specific wire, or supply only 'from' to break all links on that pin. Supports pin_id and graph_path."), DisconnectSchema, FVFXForgeToolExecute::CreateRaw(this, &FVFXForgeBlueprintToolset::DisconnectPins) },
		{ TEXT("add_blueprint_reroute_node"), TEXT("Add a Blueprint Reroute node (UK2Node_Knot) for graph cleanup. Omit from/to for standalone placement at (x, y), or supply both 'from' and 'to' on an existing non-orphaned wire to splice natively (BreakLinkTo/MakeLinkTo/PostReconstructNode, preserving Select/PromotableOperator pins and auto-placing at the midpoint if x/y are omitted)."), RerouteSchema, FVFXForgeToolExecute::CreateRaw(this, &FVFXForgeBlueprintToolset::AddRerouteNode) },
		{ TEXT("remove_blueprint_reroute_and_reconnect"), TEXT("Remove one UK2Node_Knot reroute node and directly reconnect its upstream source pin(s) to its downstream target pin(s), or cleanly remove a dangling reroute."), RemoveRerouteSchema, FVFXForgeToolExecute::CreateRaw(this, &FVFXForgeBlueprintToolset::RemoveRerouteAndReconnect) },
		{ TEXT("delete_blueprint_unlinked_node"), TEXT("Safely delete one completely unlinked, user-deletable node (refuses nodes with active links and refuses FunctionEntry/FunctionResult)."), DeleteUnlinkedNodeSchema, FVFXForgeToolExecute::CreateRaw(this, &FVFXForgeBlueprintToolset::DeleteUnlinkedNode) },
		{ TEXT("upsert_blueprint_comment_box"), TEXT("Create, update, resize, or auto-wrap a list of nodes (wrap_node_ids) inside a Blueprint Comment Box (UEdGraphNode_Comment)."), CommentBoxSchema, FVFXForgeToolExecute::CreateRaw(this, &FVFXForgeBlueprintToolset::UpsertCommentBox) },
		{ TEXT("save_blueprint"), TEXT("Explicitly save one /Game/ Blueprint package after optional SkipSave compilation (refuses save on compile error or stale expected_graph_revision)."), SaveBlueprintSchema, FVFXForgeToolExecute::CreateRaw(this, &FVFXForgeBlueprintToolset::SaveBlueprint) },
		{ TEXT("inspect_blueprint_graph"), TEXT("Read one owned graph by exact path or unique name: nodes (with width/height), pins (with hidden/orphaned/connectability/sub_pin metadata), edges and function entry/result declarations. Covers inventory graph kinds without compile/save; declaration flags are not a fresh compiled signature."), InspectSchema, FVFXForgeToolExecute::CreateRaw(this, &FVFXForgeBlueprintToolset::InspectGraph) },
		{ TEXT("arrange_blueprint_graphs"), TEXT("Arrange one or every editable Blueprint graph from left to right using connected-component island packing and bounds-aware spacing. Preserves Comment Boxes and hand-placed Reroute nodes by default, skips cyclic components without overlapping, compiles with SkipSave so save_asset=false never writes disk, and restores original positions if compile or save fails."), ArrangeSchema, FVFXForgeToolExecute::CreateRaw(this, &FVFXForgeBlueprintToolset::ArrangeGraphs) },
		{ TEXT("compile_blueprint_with_diagnostics"), TEXT("Compile a Blueprint with SkipSave (never silently saves via SaveOnCompile) and return structured compiler errors and warnings."), CompileSchema, FVFXForgeToolExecute::CreateRaw(this, &FVFXForgeBlueprintToolset::CompileBlueprint) },
	};
	for (const FEntry& Entry : Entries)
	{
		FVFXForgeToolDefinition Definition;
		Definition.ToolsetName = BlueprintToolsetName;
		Definition.Name = Entry.Name;
		Definition.Description = Entry.Description;
		Definition.InputSchema = Entry.Schema;
		Definition.Execute = Entry.Execute;
		FString RegistrationError;
		if (!Registry.RegisterTool(Definition, RegistrationError))
		{
			UE_LOG(LogTemp, Error, TEXT("Forge Blueprint: failed to register %s: %s"), Entry.Name, *RegistrationError);
		}
	}
}

bool FVFXForgeBlueprintToolset::EnsureFunctionGraph(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const { return VFXForgeBlueprintGraphOperations::EnsureFunctionGraph(Input, OutResult); }
bool FVFXForgeBlueprintToolset::AddMemberVariable(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const { return VFXForgeBlueprintGraphOperations::AddMemberVariable(Input, OutResult); }
bool FVFXForgeBlueprintToolset::AddFunctionInput(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const { return VFXForgeBlueprintGraphOperations::AddFunctionInput(Input, OutResult); }
bool FVFXForgeBlueprintToolset::EnsureBeginPlayEvent(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const { return VFXForgeBlueprintGraphOperations::EnsureBeginPlayEvent(Input, OutResult); }
bool FVFXForgeBlueprintToolset::ConfigureRuntimeInput(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const { return VFXForgeBlueprintGraphOperations::ConfigureRuntimeInput(Input, OutResult); }
bool FVFXForgeBlueprintToolset::AddK2Node(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const { return VFXForgeBlueprintGraphOperations::AddK2Node(Input, OutResult); }
bool FVFXForgeBlueprintToolset::SetPinDefault(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const { return VFXForgeBlueprintGraphOperations::SetPinDefault(Input, OutResult); }
bool FVFXForgeBlueprintToolset::ConnectPins(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const { return VFXForgeBlueprintGraphOperations::ConnectPins(Input, OutResult); }
bool FVFXForgeBlueprintToolset::DisconnectPins(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const { return VFXForgeBlueprintGraphOperations::DisconnectPins(Input, OutResult); }
bool FVFXForgeBlueprintToolset::AddRerouteNode(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const { return VFXForgeBlueprintGraphOperations::AddRerouteNode(Input, OutResult); }
bool FVFXForgeBlueprintToolset::RemoveRerouteAndReconnect(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const { return VFXForgeBlueprintGraphOperations::RemoveRerouteAndReconnect(Input, OutResult); }
bool FVFXForgeBlueprintToolset::DeleteUnlinkedNode(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const { return VFXForgeBlueprintGraphOperations::DeleteUnlinkedNode(Input, OutResult); }
bool FVFXForgeBlueprintToolset::UpsertCommentBox(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const { return VFXForgeBlueprintGraphOperations::UpsertCommentBox(Input, OutResult); }
bool FVFXForgeBlueprintToolset::SaveBlueprint(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const { return VFXForgeBlueprintGraphOperations::SaveBlueprint(Input, OutResult); }
bool FVFXForgeBlueprintToolset::InspectGraph(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const { return VFXForgeBlueprintGraphOperations::InspectGraph(Input, OutResult); }
bool FVFXForgeBlueprintToolset::ArrangeGraphs(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const { return VFXForgeBlueprintGraphOperations::ArrangeGraphs(Input, OutResult); }
bool FVFXForgeBlueprintToolset::CompileBlueprint(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const { return VFXForgeBlueprintGraphOperations::CompileBlueprint(Input, OutResult); }
