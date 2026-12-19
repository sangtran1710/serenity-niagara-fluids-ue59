#include "VFXForgeBlueprintGraphOperations.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "K2Node_IfThenElse.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/Kismet2NameValidators.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Modules/ModuleManager.h"
#include "UObject/UObjectIterator.h"
#include "Misc/SecureHash.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/PackageName.h"
#include "ScopedTransaction.h"
#include "Serialization/JsonSerializer.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "UObject/Package.h"

namespace
{
// Process-local, game-thread-only checkpoints. Session labels are correlation,
// not authentication. No strong UObject ownership, disk journal or auto-save.
struct FCheckpointFieldChange
{
	TWeakObjectPtr<UEdGraphNode> Node;
	FGuid NodeId, PinId;
	bool bMove = false;
	int32 BeforeX = 0, BeforeY = 0, AfterX = 0, AfterY = 0;
	FString BeforeValue, AfterValue;
};
struct FPlan
{
	TWeakObjectPtr<UBlueprint> Blueprint;
	TWeakObjectPtr<UEdGraph> Graph;
	FString AssetPath, GraphPath, Session, BeforeRevision, AfterRevision;
	TArray<FCheckpointFieldChange> Changes;
	TArray<FBPVariableDescription> Declarations;
	TArray<FString> BeforeDeclarations;
	double Expires = 0;
	bool bApplied = false;
};
TMap<FString, FPlan> Plans;
bool bEditInProgress = false;
constexpr double LifetimeSeconds = 300;
#if WITH_DEV_AUTOMATION_TESTS
int32 FailureAfter = -1;
#endif

bool Fail(TSharedPtr<FJsonObject>& Result, const TCHAR* Code, const TCHAR* Message)
{
	Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), false);
	Result->SetStringField(TEXT("error_code"), Code);
	Result->SetStringField(TEXT("error_message"), Message);
	return false;
}
bool String(const TSharedPtr<FJsonObject>& Input, const TCHAR* Field, FString& Value)
{
	return Input.IsValid() && Input->HasTypedField<EJson::String>(Field)
		&& Input->TryGetStringField(Field, Value) && !Value.IsEmpty() && Value.Len() <= 1024;
}
bool Fields(const TSharedPtr<FJsonObject>& Input, std::initializer_list<const TCHAR*> Allowed)
{
	if (!Input.IsValid()) return false;
	for (const auto& Pair : Input->Values)
	{
		bool bKnown = false;
		for (const TCHAR* Name : Allowed) bKnown |= Pair.Key == Name;
		if (!bKnown) return false;
	}
	return true;
}
bool Integer(const TSharedPtr<FJsonObject>& Input, const TCHAR* Field, int32& Value)
{
	double Number = 0;
	if (!Input->HasTypedField<EJson::Number>(Field) || !Input->TryGetNumberField(Field, Number)
		|| !FMath::IsFinite(Number) || Number != FMath::FloorToDouble(Number) || FMath::Abs(Number) > 1000000) return false;
	Value = static_cast<int32>(Number);
	return true;
}
void PurgeExpired()
{
	const double Now = FPlatformTime::Seconds();
	for (auto It = Plans.CreateIterator(); It; ++It)
		if (It.Value().Expires <= Now || !It.Value().Blueprint.IsValid() || !It.Value().Graph.IsValid()) It.RemoveCurrent();
}

FString DeclarationText(const FBPVariableDescription& Variable)
{
	FString Text;
	FBPVariableDescription::StaticStruct()->ExportText(Text, &Variable, nullptr, nullptr, 0, nullptr);
	return Text;
}
bool LeafBlueprint(UBlueprint& Blueprint, TSharedPtr<FJsonObject>& Result)
{
	// Adding variables through the native convenience API can rename loaded
	// children. This contract performs declaration-only writes and refuses known
	// descendants rather than touching other Blueprint assets.
	if (Blueprint.BlueprintType != BPTYPE_Normal || !Blueprint.ParentClass || !Blueprint.GeneratedClass || !Blueprint.SkeletonGeneratedClass)
		return Fail(Result, TEXT("EDIT_DECLARATION_UNSUPPORTED"), TEXT("Scalar declarations require a normal Blueprint with existing generated/skeleton classes."));
	for (TObjectIterator<UBlueprint> It; It; ++It)
	{
		if (*It == &Blueprint || !IsValid(*It) || !It->ParentClass) continue;
		TArray<UBlueprint*> Parents;
		UBlueprint::GetBlueprintHierarchyFromClass(It->ParentClass, Parents);
		if (Parents.Contains(&Blueprint)) return Fail(Result, TEXT("EDIT_DEPENDENTS_UNSUPPORTED"), TEXT("A loaded descendant exists. No parent/child variable rename or class-wide edit is authorized."));
	}
	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	if (Registry.IsLoadingAssets()) return Fail(Result, TEXT("EDIT_DEPENDENCY_INDEX_BUSY"), TEXT("AssetRegistry is still loading; retry only after it has completed."));
	if (Blueprint.GetOutermost() != GetTransientPackage() && !Registry.GetAssetByObjectPath(FSoftObjectPath(Blueprint.GetPathName()), true).IsValid())
		return Fail(Result, TEXT("EDIT_DEPENDENCY_INDEX_UNAVAILABLE"), TEXT("Non-transient Blueprint requires an indexed on-disk asset record. No implicit scan/save."));
	const FTopLevelAssetPath Root = FSoftObjectPath(Blueprint.GeneratedClass->GetPathName()).GetAssetPath();
	TSet<FTopLevelAssetPath> Derived;
	Registry.GetDerivedClassNames({ Root }, {}, Derived);
	Derived.Remove(Root);
	if (!Derived.IsEmpty()) return Fail(Result, TEXT("EDIT_DEPENDENTS_UNSUPPORTED"), TEXT("Cached registry reports descendants. A multi-asset inheritance contract is required."));
	return true;
}

bool ScalarDeclaration(UBlueprint& Blueprint, const TSharedPtr<FJsonObject>& Operation, FBPVariableDescription& Variable, TSharedPtr<FJsonObject>& Result)
{
	FString Name, Type;
	if (!Fields(Operation, { TEXT("operation"), TEXT("variable_name"), TEXT("variable_type"), TEXT("value") })
		|| !String(Operation, TEXT("variable_name"), Name) || !String(Operation, TEXT("variable_type"), Type)
		|| !Operation->HasField(TEXT("value")) || Name.Len() > 100)
		return Fail(Result, TEXT("INVALID_ARGUMENT"), TEXT("declare_scalar_variable requires exact name/type/value; names are at most 100 characters."));
	for (int32 Index = 0; Index < Name.Len(); ++Index)
	{
		const TCHAR Character = Name[Index];
		const bool bLetter = (Character >= TEXT('A') && Character <= TEXT('Z')) || (Character >= TEXT('a') && Character <= TEXT('z'));
		if (!bLetter && Character != TEXT('_') && !(Index > 0 && Character >= TEXT('0') && Character <= TEXT('9')))
			return Fail(Result, TEXT("INVALID_ARGUMENT"), TEXT("Variable names must be ASCII identifiers: letter/underscore followed by letters, digits or underscores."));
	}
	FKismetNameValidator Validator(&Blueprint);
	if (Validator.IsValid(Name) != EValidatorResult::Ok)
		return Fail(Result, TEXT("EDIT_VARIABLE_NAME_CONFLICT"), TEXT("Native name validation refused the name; no automatic rename or type replacement."));
	Variable.VarName = FName(*Name);
	Variable.VarGuid = FGuid::NewGuid();
	FEdGraphPinType& PinType = Variable.VarType;
	if (Type == TEXT("bool"))
	{
		bool Value = false;
		if (!Operation->HasTypedField<EJson::Boolean>(TEXT("value")) || !Operation->TryGetBoolField(TEXT("value"), Value))
			return Fail(Result, TEXT("INVALID_ARGUMENT"), TEXT("bool default requires a JSON boolean."));
		PinType.PinCategory = UEdGraphSchema_K2::PC_Boolean;
		Variable.DefaultValue = Value ? TEXT("True") : TEXT("False");
	}
	else if (Type == TEXT("int32") || Type == TEXT("float") || Type == TEXT("double"))
	{
		double Value = 0;
		if (!Operation->HasTypedField<EJson::Number>(TEXT("value")) || !Operation->TryGetNumberField(TEXT("value"), Value) || !FMath::IsFinite(Value))
			return Fail(Result, TEXT("INVALID_ARGUMENT"), TEXT("Numeric defaults must be finite JSON numbers, not numeric strings."));
		if (Type == TEXT("int32"))
		{
			if (Value != FMath::FloorToDouble(Value) || Value < MIN_int32 || Value > MAX_int32)
				return Fail(Result, TEXT("INVALID_ARGUMENT"), TEXT("int32 default is fractional or outside the signed 32-bit range."));
			PinType.PinCategory = UEdGraphSchema_K2::PC_Int;
			Variable.DefaultValue = FString::Printf(TEXT("%d"), static_cast<int32>(Value));
		}
		else
		{
			if (Type == TEXT("float") && FMath::Abs(Value) > static_cast<double>(MAX_flt))
				return Fail(Result, TEXT("INVALID_ARGUMENT"), TEXT("float default exceeds the finite single-precision range."));
			if (Type == TEXT("float") && Value != 0 && static_cast<float>(Value) == 0)
				return Fail(Result, TEXT("INVALID_ARGUMENT"), TEXT("float default underflows to zero; use double or an explicit zero."));
			PinType.PinCategory = UEdGraphSchema_K2::PC_Real;
			PinType.PinSubCategory = Type == TEXT("float") ? UEdGraphSchema_K2::PC_Float : UEdGraphSchema_K2::PC_Double;
			Variable.DefaultValue = FString::Printf(TEXT("%.17g"), Type == TEXT("float") ? static_cast<double>(static_cast<float>(Value)) : Value);
		}
	}
	else if (Type == TEXT("name") || Type == TEXT("string"))
	{
		FString Value;
		if (!Operation->HasTypedField<EJson::String>(TEXT("value")) || !Operation->TryGetStringField(TEXT("value"), Value)
			|| Value.Len() > 4096 || (Type == TEXT("name") && Value.Len() >= NAME_SIZE))
			return Fail(Result, TEXT("INVALID_ARGUMENT"), TEXT("String/name defaults require bounded JSON strings without embedded nulls."));
		for (TCHAR Character : Value) if (Character == 0) return Fail(Result, TEXT("INVALID_ARGUMENT"), TEXT("Embedded null characters are unsupported."));
		PinType.PinCategory = Type == TEXT("name") ? UEdGraphSchema_K2::PC_Name : UEdGraphSchema_K2::PC_String;
		// Blueprint PropertyValueFromString treats FString/FName defaults as raw
		// text, unlike generic ImportText. Preserve spaces, quotes and newlines.
		Variable.DefaultValue = Value;
		if (Type == TEXT("string")) Variable.SetMetaData(TEXT("MultiLine"), TEXT("true"));
	}
	else return Fail(Result, TEXT("EDIT_VARIABLE_TYPE_UNSUPPORTED"), TEXT("Supported types: bool, int32, float, double, name, string. No inferred struct/object/container type."));
	// Match native AddMemberVariable's scalar declaration defaults without its
	// child-renaming or implicit skeleton-compilation side effects.
	Variable.FriendlyName = FName::NameToDisplayString(Name, Type == TEXT("bool"));
	Variable.PropertyFlags |= CPF_Edit | CPF_BlueprintVisible | CPF_DisableEditOnInstance;
	Variable.Category = UEdGraphSchema_K2::VR_DefaultCategory;
	Variable.ReplicationCondition = COND_None;
	return true;
}

// Guard the observed local declaration inventory plus every owned graph.
// This is deliberately NOT a full UObject/CDO/component-property/disk snapshot.
bool Revision(UBlueprint& Blueprint, FString& Value, TSharedPtr<FJsonObject>& Result)
{
	if (Blueprint.bBeingCompiled) return Fail(Result, TEXT("BLUEPRINT_BUSY"), TEXT("Blueprint is being compiled."));
	TSharedRef<FJsonObject> Read = MakeShared<FJsonObject>();
	Read->SetStringField(TEXT("asset_path"), Blueprint.GetPathName());
	TSharedPtr<FJsonObject> Structure;
	if (!VFXForgeBlueprintGraphOperations::InspectBlueprint(Read, Structure)) { Result = Structure; return false; }
	for (const TCHAR* Flag : { TEXT("variables_truncated"), TEXT("graphs_truncated"), TEXT("interfaces_truncated"), TEXT("components_truncated") })
		if (Structure->GetBoolField(Flag)) return Fail(Result, TEXT("EDIT_SNAPSHOT_LIMIT"), TEXT("Declaration inventory is truncated; no edit ticket issued."));
	for (const auto& Component : Structure->GetArrayField(TEXT("local_components")))
		if (Component->AsObject()->GetBoolField(TEXT("children_truncated"))) return Fail(Result, TEXT("EDIT_SNAPSHOT_LIMIT"), TEXT("Component child inventory is truncated."));
	TArray<UEdGraph*> Graphs;
	Blueprint.GetAllGraphs(Graphs);
	if (Graphs.Num() > 64) return Fail(Result, TEXT("EDIT_SNAPSHOT_LIMIT"), TEXT("At most 64 graphs may be observed by this edit contract."));
	int32 NodeCount = 0;
	TSet<UEdGraph*> Seen;
	TArray<TSharedPtr<FJsonValue>> Revisions;
	for (UEdGraph* Graph : Graphs)
	{
		if (!Graph || !Graph->IsIn(&Blueprint) || Seen.Contains(Graph)) return Fail(Result, TEXT("EDIT_GRAPH_OWNERSHIP"), TEXT("Graph inventory must have unique, locally owned graphs."));
		Seen.Add(Graph);
		NodeCount += Graph->Nodes.Num();
		if (NodeCount > 8192) return Fail(Result, TEXT("EDIT_SNAPSHOT_LIMIT"), TEXT("At most 8192 graph nodes may be observed."));
		Read->SetStringField(TEXT("graph_path"), Graph->GetPathName());
		Read->SetNumberField(TEXT("node_limit"), 1);
		Read->SetNumberField(TEXT("pin_limit"), 1);
		Read->SetNumberField(TEXT("edge_limit"), 1);
		TSharedPtr<FJsonObject> GraphResult;
		if (!VFXForgeBlueprintGraphOperations::InspectGraph(Read, GraphResult)) { Result = GraphResult; return false; }
		Revisions.Add(MakeShared<FJsonValueString>(GraphResult->GetStringField(TEXT("graph_revision"))));
	}
	Structure->SetArrayField(TEXT("owned_graph_revisions"), Revisions);
	TArray<TSharedPtr<FJsonValue>> DeclarationState;
	int32 DeclarationBytes = 0;
	for (const auto& Variable : Blueprint.NewVariables)
	{
		const FString Text = DeclarationText(Variable);
		DeclarationBytes += Text.Len();
		if (Text.Len() > 65536 || DeclarationBytes > 1048576) return Fail(Result, TEXT("EDIT_SNAPSHOT_LIMIT"), TEXT("Declaration text exceeds the checkpoint budget."));
		DeclarationState.Add(MakeShared<FJsonValueString>(Text));
	}
	Structure->SetArrayField(TEXT("full_local_variable_declarations"), DeclarationState);
	FString Serialized;
	FJsonSerializer::Serialize(Structure.ToSharedRef(), TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Serialized));
	FTCHARToUTF8 Bytes(*Serialized);
	FSHAHash Hash;
	FSHA1::HashBuffer(Bytes.Get(), Bytes.Length(), Hash.Hash);
	Value = Hash.ToString();
	return true;
}
UEdGraphPin* BranchPin(UEdGraphNode* Node)
{
	// Exact native class only: no user-defined subclasses/callback behavior.
	if (!Node || Node->GetClass() != UK2Node_IfThenElse::StaticClass()) return nullptr;
	UEdGraphPin* Pin = CastChecked<UK2Node_IfThenElse>(Node)->GetConditionPin();
	return Pin && Pin->Direction == EGPD_Input && Pin->LinkedTo.IsEmpty()
		&& Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Boolean
		&& Pin->PinType.ContainerType == EPinContainerType::None
		&& !Pin->bOrphanedPin && !Pin->bDefaultValueIsIgnored && !Pin->DefaultObject
		&& Pin->DefaultTextValue.IsEmpty() ? Pin : nullptr;
}
bool TargetsValid(const FPlan& Plan)
{
	for (const FCheckpointFieldChange& Change : Plan.Changes)
	{
		UEdGraphNode* Node = Change.Node.Get();
		if (!Node || Node->GetGraph() != Plan.Graph.Get() || Node->NodeGuid != Change.NodeId || !Plan.Graph->Nodes.Contains(Node)) return false;
		if (!Change.bMove)
		{
			UEdGraphPin* Pin = BranchPin(Node);
			if (!Pin || Pin->PinId != Change.PinId) return false;
		}
	}
	return true;
}
void Write(const FCheckpointFieldChange& Change, bool bBefore)
{
	UEdGraphNode* Node = Change.Node.Get();
	if (Change.bMove)
	{
		Node->NodePosX = bBefore ? Change.BeforeX : Change.AfterX;
		Node->NodePosY = bBefore ? Change.BeforeY : Change.AfterY;
	}
	else
	{
		// Native Branch condition is a simple boolean literal. Do not invoke an
		// arbitrary schema/node callback while the bounded batch is in flight.
		BranchPin(Node)->DefaultValue = bBefore ? Change.BeforeValue : Change.AfterValue;
	}
}
bool ValuesMatch(const FPlan& Plan, bool bBefore)
{
	if (!TargetsValid(Plan)) return false;
	for (const FCheckpointFieldChange& Change : Plan.Changes)
	{
		const auto* Node = Change.Node.Get();
		if (Change.bMove)
		{
			if (Node->NodePosX != (bBefore ? Change.BeforeX : Change.AfterX) || Node->NodePosY != (bBefore ? Change.BeforeY : Change.AfterY)) return false;
		}
		else if (BranchPin(Change.Node.Get())->DefaultValue != (bBefore ? Change.BeforeValue : Change.AfterValue)) return false;
	}
	if (!Plan.Declarations.IsEmpty())
	{
		const auto& Variables = Plan.Blueprint->NewVariables;
		if (Variables.Num() != Plan.BeforeDeclarations.Num() + (bBefore ? 0 : Plan.Declarations.Num())) return false;
		for (int32 Index = 0; Index < Variables.Num(); ++Index)
		{
			const FString Expected = Index < Plan.BeforeDeclarations.Num() ? Plan.BeforeDeclarations[Index] : DeclarationText(Plan.Declarations[Index - Plan.BeforeDeclarations.Num()]);
			if (DeclarationText(Variables[Index]) != Expected) return false;
		}
	}
	return true;
}
void RestoreDeclarations(const FPlan& Plan)
{
	// Never call RemoveMemberVariable: it deletes variable-reference nodes.
	for (const auto& Added : Plan.Declarations)
		Plan.Blueprint->NewVariables.RemoveAll([&](const FBPVariableDescription& Current) { return Current.VarGuid == Added.VarGuid && Current.VarName == Added.VarName; });
}
void Receipt(const FPlan& Plan, const FString& Id, const TCHAR* State, TSharedPtr<FJsonObject>& Result)
{
	Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), true);
	Result->SetStringField(TEXT("plan_id"), Id);
	Result->SetStringField(TEXT("state"), State);
	Result->SetStringField(TEXT("asset_path"), Plan.AssetPath);
	Result->SetStringField(TEXT("graph_path"), Plan.GraphPath);
	Result->SetStringField(TEXT("session_id"), Plan.Session);
	Result->SetStringField(TEXT("observation_scope"), TEXT("local_declarations_and_owned_graph_inspection_not_full_asset_state"));
	Result->SetNumberField(TEXT("operation_count"), Plan.Changes.Num() + Plan.Declarations.Num());
	Result->SetBoolField(TEXT("declarations_changed"), !Plan.Declarations.IsEmpty());
	Result->SetBoolField(TEXT("declaration_compile_required"), !Plan.Declarations.IsEmpty());
	Result->SetBoolField(TEXT("compiled"), false);
	Result->SetBoolField(TEXT("saved"), false);
	Result->SetBoolField(TEXT("package_dirty"), Plan.Blueprint->GetOutermost()->IsDirty());
}
bool CheckEditableTarget(UBlueprint* Blueprint, UEdGraph* Graph, TSharedPtr<FJsonObject>& Result)
{
	if (UPackage* Pkg = Blueprint ? Blueprint->GetOutermost() : nullptr)
	{
		const bool bAllowedTransient = GIsAutomationTesting && Pkg == GetTransientPackage();
		if (!bAllowedTransient && !Pkg->GetName().StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive))
			return Fail(Result, TEXT("TARGET_NOT_PROJECT_ASSET"), TEXT("Only /Game/ project Blueprint assets may be edited."));
		FString Filename;
		if (!bAllowedTransient && FPackageName::DoesPackageExist(Pkg->GetName(), &Filename) && !Filename.IsEmpty() && IFileManager::Get().IsReadOnly(*Filename))
			return Fail(Result, TEXT("TARGET_READ_ONLY"), TEXT("The target Blueprint package is read-only on disk."));
	}
	if (Graph && FBlueprintEditorUtils::IsGraphReadOnly(Graph))
		return Fail(Result, TEXT("GRAPH_READ_ONLY"), TEXT("Target Blueprint graph is read-only and cannot be edited."));
	return true;
}

bool ResolveTicket(const TSharedPtr<FJsonObject>& Input, FString& Id, FPlan*& Plan, TSharedPtr<FJsonObject>& Result)
{
	if (!IsInGameThread()) return Fail(Result, TEXT("GAME_THREAD_REQUIRED"), TEXT("Graph edits require the game thread."));
	if (bEditInProgress) return Fail(Result, TEXT("EDIT_BUSY"), TEXT("A checkpoint write is already in progress; reentrant edits are refused."));
	FString Session, Asset, Graph;
	bool bApproved = false;
	if (!Fields(Input, { TEXT("plan_id"), TEXT("session_id"), TEXT("asset_path"), TEXT("graph_path"), TEXT("approved"), TEXT("analysis_id") })
		|| !String(Input, TEXT("plan_id"), Id) || !String(Input, TEXT("session_id"), Session)
		|| !String(Input, TEXT("asset_path"), Asset) || !String(Input, TEXT("graph_path"), Graph))
		return Fail(Result, TEXT("INVALID_ARGUMENT"), TEXT("Exact plan, session, asset and graph identity are required; no operation overrides."));
	if (!Input->HasTypedField<EJson::Boolean>(TEXT("approved")) || !Input->TryGetBoolField(TEXT("approved"), bApproved) || !bApproved)
		return Fail(Result, TEXT("EDIT_APPROVAL_REQUIRED"), TEXT("Explicit boolean approved=true is required after reviewing the stored preview."));
	Plan = Plans.Find(Id);
	if (!Plan) return Fail(Result, TEXT("EDIT_PLAN_NOT_FOUND"), TEXT("Checkpoint is absent, consumed or expired; create a fresh plan."));
	if (Plan->Session != Session || Plan->AssetPath != Asset || Plan->GraphPath != Graph)
		return Fail(Result, TEXT("EDIT_IDENTITY_MISMATCH"), TEXT("Ticket identity does not match the requested session/asset/graph."));
	if (Plan->Expires <= FPlatformTime::Seconds()) { Plans.Remove(Id); return Fail(Result, TEXT("EDIT_PLAN_EXPIRED"), TEXT("Five-minute checkpoint lifetime expired.")); }
	if (!Plan->Blueprint.IsValid() || !Plan->Graph.IsValid() || Plan->Blueprint->GetPathName() != Asset || Plan->Graph->GetPathName() != Graph || !TargetsValid(*Plan))
	{
		Plans.Remove(Id);
		return Fail(Result, TEXT("EDIT_TARGET_CHANGED"), TEXT("Original object or node/pin identity is no longer available."));
	}
	if (!CheckEditableTarget(Plan->Blueprint.Get(), Plan->Graph.Get(), Result)) return false;
	FString Current;
	if (!Revision(*Plan->Blueprint.Get(), Current, Result)) return false;
	if (Current != (Plan->bApplied ? Plan->AfterRevision : Plan->BeforeRevision))
	{
		Plans.Remove(Id);
		return Fail(Result, TEXT("STALE_EDIT_PLAN"), TEXT("Observed Blueprint state changed; no writes performed. Re-plan instead of overwriting newer work."));
	}
	if (!Plan->Declarations.IsEmpty() && !LeafBlueprint(*Plan->Blueprint.Get(), Result)) return false;
	if (!Plan->bApplied && !Plan->Declarations.IsEmpty())
	{
		// Ancestor declaration changes need not change this Blueprint's observed
		// graph or generated-class paths. Revalidate native name availability now.
		FKismetNameValidator Validator(Plan->Blueprint.Get());
		for (const auto& Declaration : Plan->Declarations)
			if (Validator.IsValid(Declaration.VarName) != EValidatorResult::Ok)
				return Fail(Result, TEXT("EDIT_VARIABLE_NAME_CONFLICT"), TEXT("Name availability changed since preview; no declaration writes performed."));
	}
	return true;
}
}

bool VFXForgeBlueprintGraphOperations::PlanGraphEdit(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread()) return Fail(OutResult, TEXT("GAME_THREAD_REQUIRED"), TEXT("Planning requires the game thread."));
	if (bEditInProgress) return Fail(OutResult, TEXT("EDIT_BUSY"), TEXT("A checkpoint write is already in progress; reentrant planning is refused."));
	TGuardValue<bool> PlanningGuard(bEditInProgress, true);
	FPlan Plan;
	const TArray<TSharedPtr<FJsonValue>>* Operations = nullptr;
	if (!Fields(Input, { TEXT("asset_path"), TEXT("graph_path"), TEXT("session_id"), TEXT("operations") })
		|| !String(Input, TEXT("asset_path"), Plan.AssetPath) || !String(Input, TEXT("graph_path"), Plan.GraphPath)
		|| !String(Input, TEXT("session_id"), Plan.Session) || Plan.Session.Len() > 128
		|| !Input->TryGetArrayField(TEXT("operations"), Operations) || !Operations || Operations->IsEmpty() || Operations->Num() > 32)
		return Fail(OutResult, TEXT("INVALID_ARGUMENT"), TEXT("Exact object/graph paths, session label and 1-32 supported operations required."));
	UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, *Plan.AssetPath);
	if (!Blueprint || Blueprint->GetPathName() != Plan.AssetPath || Blueprint->GetClass() != UBlueprint::StaticClass())
		return Fail(OutResult, TEXT("EDIT_ASSET_UNSUPPORTED"), TEXT("Use the exact object path of a native UBlueprint, not aliases or derived asset types."));
	if (!CheckEditableTarget(Blueprint, nullptr, OutResult)) return false;
	Plan.Blueprint = Blueprint;
	TArray<UEdGraph*> Graphs;
	Blueprint->GetAllGraphs(Graphs);
	for (UEdGraph* Graph : Graphs) if (Graph && Graph->GetPathName() == Plan.GraphPath && Graph->IsIn(Blueprint)) Plan.Graph = Graph;
	if (!Plan.Graph.IsValid() || !Plan.Graph->GetSchema() || Plan.Graph->GetSchema()->GetClass() != UEdGraphSchema_K2::StaticClass())
		return Fail(OutResult, TEXT("EDIT_GRAPH_UNSUPPORTED"), TEXT("Only an exact, locally owned native K2 graph is supported."));
	if (!CheckEditableTarget(Blueprint, Plan.Graph.Get(), OutResult)) return false;
	TSet<FString> Unique;
	TSet<FName> VariableNames;
	TArray<TSharedPtr<FJsonValue>> Preview;
	for (const auto& OperationValue : *Operations)
	{
		if (!OperationValue.IsValid() || OperationValue->Type != EJson::Object) return Fail(OutResult, TEXT("INVALID_ARGUMENT"), TEXT("Operation must be an object."));
		const auto Operation = OperationValue->AsObject();
		FString Kind, NodeId;
		FCheckpointFieldChange Change;
		if (!String(Operation, TEXT("operation"), Kind)) return Fail(OutResult, TEXT("INVALID_ARGUMENT"), TEXT("Operation kind is required."));
		if (Kind == TEXT("declare_scalar_variable"))
		{
			FBPVariableDescription Variable;
			if (!ScalarDeclaration(*Blueprint, Operation, Variable, OutResult)) return false;
			if (VariableNames.Contains(Variable.VarName)) return Fail(OutResult, TEXT("DUPLICATE_EDIT_TARGET"), TEXT("Variable names must be unique using native FName identity."));
			VariableNames.Add(Variable.VarName);
			TSharedRef<FJsonObject> Item = MakeShared<FJsonObject>();
			Item->SetStringField(TEXT("operation"), Kind);
			Item->SetStringField(TEXT("variable_name"), Variable.VarName.ToString());
			Item->SetStringField(TEXT("variable_type"), Operation->GetStringField(TEXT("variable_type")));
			Item->SetStringField(TEXT("variable_guid"), Variable.VarGuid.ToString(EGuidFormats::DigitsWithHyphens));
			Item->SetStringField(TEXT("declaration_default_text"), Variable.DefaultValue);
			Item->SetStringField(TEXT("scope"), TEXT("blueprint_class_not_graph_local"));
			if (Operation->GetStringField(TEXT("variable_type")) == TEXT("float"))
			{
				const double Value = Operation->GetNumberField(TEXT("value"));
				Item->SetBoolField(TEXT("default_rounding_applied"), static_cast<double>(static_cast<float>(Value)) != Value);
			}
			Plan.Declarations.Add(Variable); Preview.Add(MakeShared<FJsonValueObject>(Item));
			continue;
		}
		if (!String(Operation, TEXT("node_id"), NodeId) || !FGuid::Parse(NodeId, Change.NodeId) || !Change.NodeId.IsValid())
			return Fail(OutResult, TEXT("INVALID_ARGUMENT"), TEXT("Each operation requires a valid node GUID and supported kind."));
		int32 Matches = 0;
		for (UEdGraphNode* Node : Plan.Graph->Nodes) if (Node && Node->NodeGuid == Change.NodeId) { Change.Node = Node; ++Matches; }
		if (Matches != 1) return Fail(OutResult, TEXT("EDIT_NODE_AMBIGUOUS"), TEXT("Expected exactly one owned node with the requested GUID."));
		const FString Key = Change.NodeId.ToString() + TEXT(":") + Kind;
		if (Unique.Contains(Key)) return Fail(OutResult, TEXT("DUPLICATE_EDIT_TARGET"), TEXT("The same field may not be edited twice in a batch."));
		Unique.Add(Key);
		TSharedRef<FJsonObject> Item = MakeShared<FJsonObject>();
		Item->SetStringField(TEXT("operation"), Kind);
		Item->SetStringField(TEXT("node_id"), Change.NodeId.ToString(EGuidFormats::DigitsWithHyphens));
		if (Kind == TEXT("move_node"))
		{
			if (!Fields(Operation, { TEXT("operation"), TEXT("node_id"), TEXT("x"), TEXT("y") }) || !Integer(Operation, TEXT("x"), Change.AfterX) || !Integer(Operation, TEXT("y"), Change.AfterY))
				return Fail(OutResult, TEXT("INVALID_ARGUMENT"), TEXT("move_node requires integer x/y within +/-1000000."));
			Change.bMove = true;
			Change.BeforeX = Change.Node->NodePosX; Change.BeforeY = Change.Node->NodePosY;
			Item->SetNumberField(TEXT("before_x"), Change.BeforeX); Item->SetNumberField(TEXT("before_y"), Change.BeforeY);
			Item->SetNumberField(TEXT("after_x"), Change.AfterX); Item->SetNumberField(TEXT("after_y"), Change.AfterY);
		}
		else if (Kind == TEXT("set_branch_condition"))
		{
			bool bValue = false;
			if (!Fields(Operation, { TEXT("operation"), TEXT("node_id"), TEXT("value") }) || !Operation->HasTypedField<EJson::Boolean>(TEXT("value")) || !Operation->TryGetBoolField(TEXT("value"), bValue))
				return Fail(OutResult, TEXT("INVALID_ARGUMENT"), TEXT("set_branch_condition requires a JSON boolean, not a string."));
			UEdGraphPin* Pin = BranchPin(Change.Node.Get());
			if (!Pin || !Pin->PinId.IsValid()) return Fail(OutResult, TEXT("EDIT_PIN_UNSUPPORTED"), TEXT("Only the unlinked native Branch boolean Condition pin is writable."));
			Change.PinId = Pin->PinId; Change.BeforeValue = Pin->DefaultValue; Change.AfterValue = bValue ? TEXT("true") : TEXT("false");
			if (!Plan.Graph->GetSchema()->IsPinDefaultValid(Pin, Change.AfterValue, nullptr, FText::GetEmpty()).IsEmpty())
				return Fail(OutResult, TEXT("PIN_DEFAULT_REJECTED"), TEXT("Native schema refused the requested literal."));
			Item->SetStringField(TEXT("before_value"), Change.BeforeValue); Item->SetStringField(TEXT("after_value"), Change.AfterValue);
		}
		else return Fail(OutResult, TEXT("EDIT_OPERATION_UNSUPPORTED"), TEXT("Supported operations: move_node, set_branch_condition, declare_scalar_variable; no fallback."));
		Plan.Changes.Add(Change);
		Preview.Add(MakeShared<FJsonValueObject>(Item));
	}
	if (!Plan.Declarations.IsEmpty())
	{
		if (Blueprint->NewVariables.Num() + Plan.Declarations.Num() > 256) return Fail(OutResult, TEXT("EDIT_SNAPSHOT_LIMIT"), TEXT("Result would exceed the 256-declaration inventory cap."));
		if (!LeafBlueprint(*Blueprint, OutResult)) return false;
		for (const auto& Variable : Blueprint->NewVariables) Plan.BeforeDeclarations.Add(DeclarationText(Variable));
	}
	if (!Revision(*Blueprint, Plan.BeforeRevision, OutResult)) return false;
	PurgeExpired();
	if (Plans.Num() >= 32) return Fail(OutResult, TEXT("EDIT_PLAN_CAPACITY"), TEXT("32 live checkpoints already exist. Wait for expiry; no silent eviction."));
	const FString Id = FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphens);
	Plan.Expires = FPlatformTime::Seconds() + LifetimeSeconds;
	Plans.Add(Id, Plan);
	Receipt(Plan, Id, TEXT("preview"), OutResult);
	OutResult->SetBoolField(TEXT("read_only"), true);
	OutResult->SetNumberField(TEXT("expires_in_seconds"), LifetimeSeconds);
	OutResult->SetStringField(TEXT("observed_revision"), Plan.BeforeRevision);
	OutResult->SetArrayField(TEXT("changes"), Preview);
	return true;
}

bool VFXForgeBlueprintGraphOperations::ApplyGraphEdit(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	FString Id; FPlan* Plan = nullptr;
	if (!ResolveTicket(Input, Id, Plan, OutResult)) return false;
	if (Plan->bApplied) return Fail(OutResult, TEXT("EDIT_ALREADY_APPLIED"), TEXT("Ticket cannot be applied twice."));
	TGuardValue<bool> EditGuard(bEditInProgress, true);
	FScopedTransaction Transaction(NSLOCTEXT("VFXForge", "ApplyBlueprintEditPlan", "Apply Blueprint graph edit plan"));
	Plan->Blueprint->Modify(); Plan->Graph->Modify();
	int32 Written = 0;
	bool bFailed = false;
	for (const FCheckpointFieldChange& Change : Plan->Changes)
	{
		Change.Node->Modify();
		Write(Change, false);
		++Written;
#if WITH_DEV_AUTOMATION_TESTS
		if (FailureAfter == Written) { bFailed = true; break; }
#endif
	}
	if (!bFailed) for (const auto& Declaration : Plan->Declarations)
	{
		Plan->Blueprint->NewVariables.Add(Declaration);
		++Written;
#if WITH_DEV_AUTOMATION_TESTS
		if (FailureAfter == Written) { bFailed = true; break; }
#endif
	}
	bFailed |= !ValuesMatch(*Plan, false);
	if (bFailed)
	{
		for (int32 Index = FMath::Min(Written, Plan->Changes.Num()) - 1; Index >= 0; --Index) Write(Plan->Changes[Index], true);
		RestoreDeclarations(*Plan);
		const bool bRestored = ValuesMatch(*Plan, true);
		Transaction.Cancel();
		Fail(OutResult, bRestored ? TEXT("EDIT_APPLY_ROLLED_BACK") : TEXT("EDIT_ROLLBACK_FAILED"), TEXT("Apply failed; only the checkpointed fields were restored. Package may remain dirty."));
		OutResult->SetBoolField(TEXT("fields_restored"), bRestored);
		Plans.Remove(Id);
		return false;
	}
	// No graph topology edit or skeleton/full compiler invocation. Local member
	// declarations stay unapplied to the generated class until explicit compile.
	FBlueprintEditorUtils::MarkBlueprintAsModified(Plan->Blueprint.Get());
	if (!ValuesMatch(*Plan, false) || !Revision(*Plan->Blueprint.Get(), Plan->AfterRevision, OutResult))
	{
		const bool bTargetsRemain = TargetsValid(*Plan);
		if (bTargetsRemain) for (const FCheckpointFieldChange& Change : Plan->Changes) Write(Change, true);
		RestoreDeclarations(*Plan);
		const bool bRestored = bTargetsRemain && ValuesMatch(*Plan, true);
		Transaction.Cancel();
		Fail(OutResult, bRestored ? TEXT("EDIT_APPLY_ROLLED_BACK") : TEXT("EDIT_ROLLBACK_FAILED"), TEXT("Post-edit observation failed; fields restored, engine caches/dirty status are not rewound."));
		OutResult->SetBoolField(TEXT("fields_restored"), bRestored);
		Plans.Remove(Id);
		return false;
	}
	Plan->bApplied = true;
	Plan->Expires = FPlatformTime::Seconds() + LifetimeSeconds;
	Receipt(*Plan, Id, TEXT("applied"), OutResult);
	OutResult->SetStringField(TEXT("observed_revision"), Plan->AfterRevision);
	OutResult->SetBoolField(TEXT("fields_verified"), true);
	return true;
}

bool VFXForgeBlueprintGraphOperations::RollbackGraphEdit(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	FString Id; FPlan* Plan = nullptr;
	if (!ResolveTicket(Input, Id, Plan, OutResult)) return false;
	if (!Plan->bApplied) return Fail(OutResult, TEXT("EDIT_NOT_APPLIED"), TEXT("Preview has not been applied."));
	TGuardValue<bool> EditGuard(bEditInProgress, true);
	FScopedTransaction Transaction(NSLOCTEXT("VFXForge", "RollbackBlueprintEditPlan", "Restore Blueprint graph edit fields"));
	Plan->Blueprint->Modify(); Plan->Graph->Modify();
	for (const FCheckpointFieldChange& Change : Plan->Changes) { Change.Node->Modify(); Write(Change, true); }
	RestoreDeclarations(*Plan);
	FBlueprintEditorUtils::MarkBlueprintAsModified(Plan->Blueprint.Get());
	const bool bRestored = ValuesMatch(*Plan, true);
	Receipt(*Plan, Id, TEXT("rolled_back"), OutResult);
	OutResult->SetBoolField(TEXT("success"), bRestored);
	OutResult->SetBoolField(TEXT("fields_restored"), bRestored);
	OutResult->SetBoolField(TEXT("full_asset_state_restored"), false);
	if (!bRestored) OutResult->SetStringField(TEXT("error_code"), TEXT("EDIT_ROLLBACK_FAILED"));
	Plans.Remove(Id);
	return bRestored;
}

#if WITH_DEV_AUTOMATION_TESTS
void VFXForgeBlueprintGraphOperations::SetGraphEditFailureAfterForTests(int32 Count) { check(IsInGameThread()); FailureAfter = Count; }
void VFXForgeBlueprintGraphOperations::ExpireGraphEditForTests(const FString& PlanId) { check(IsInGameThread()); if (FPlan* Plan = Plans.Find(PlanId)) Plan->Expires = 0; }
#endif
