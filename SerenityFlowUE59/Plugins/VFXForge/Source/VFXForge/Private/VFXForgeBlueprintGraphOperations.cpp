#include "VFXForgeBlueprintGraphOperations.h"


#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphNodeUtils.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphNode_Comment.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "FileHelpers.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "K2Node_AddComponent.h"
#include "K2Node_CallFunction.h"
#include "K2Node_Event.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_FunctionResult.h"
#include "K2Node_IfThenElse.h"
#include "K2Node_InputKey.h"
#include "K2Node_Knot.h"
#include "K2Node_Timeline.h"
#include "K2Node_Tunnel.h"
#include "K2Node_VariableGet.h"
#include "K2Node_VariableSet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Logging/TokenizedMessage.h"
#include "Misc/PackageName.h"
#include "ScopedTransaction.h"
#include "Kismet/KismetMathLibrary.h"
#include "NiagaraActor.h"
#include "NiagaraSystem.h"
#include "UObject/Package.h"
#include "UObject/UObjectHash.h"
#include "UObject/UnrealType.h"
#include "Misc/SecureHash.h"
#include "Serialization/JsonSerializer.h"
#include "Policies/CondensedJsonPrintPolicy.h"

namespace
{
TSharedRef<FJsonObject> MakeGraphErrorResponse(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), false);
	Result->SetStringField(TEXT("error_code"), Code);
	Result->SetStringField(TEXT("error_message"), Message);
	return Result;
}

TSharedRef<FJsonObject> MakeSuccessResponse()
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), true);
	return Result;
}

bool RequireString(const TSharedPtr<FJsonObject>& Input, const TCHAR* Field, FString& OutValue, TSharedPtr<FJsonObject>& OutResult)
{
	if (!Input.IsValid() || !Input->TryGetStringField(Field, OutValue) || OutValue.IsEmpty())
	{
		OutResult = MakeGraphErrorResponse(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s is required."), Field));
		return false;
	}
	return true;
}

UBlueprint* ResolveBlueprint(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = MakeGraphErrorResponse(TEXT("GAME_THREAD_REQUIRED"), TEXT("Blueprint operations must run on the game thread."));
		return nullptr;
	}
	FString AssetPath;
	if (!RequireString(Input, TEXT("asset_path"), AssetPath, OutResult)) return nullptr;
	UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, *AssetPath);
	if (!Blueprint) OutResult = MakeGraphErrorResponse(TEXT("BLUEPRINT_NOT_FOUND"), FString::Printf(TEXT("Could not resolve UBlueprint: %s"), *AssetPath));
	return Blueprint;
}

UBlueprint* ResolveEditableBlueprint(const TSharedPtr<FJsonObject>& Input, bool bRequireDiskProjectAsset, TSharedPtr<FJsonObject>& OutResult)
{
	UBlueprint* Blueprint = ResolveBlueprint(Input, OutResult);
	if (!Blueprint) return nullptr;
	UPackage* Package = Blueprint->GetOutermost();
	if (!Package)
	{
		OutResult = MakeGraphErrorResponse(TEXT("BLUEPRINT_NOT_FOUND"), TEXT("The Blueprint has no outer package."));
		return nullptr;
	}
	const bool bAllowedTransient = !bRequireDiskProjectAsset && GIsAutomationTesting && Package == GetTransientPackage();
	if (!bAllowedTransient && !Package->GetName().StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive))
	{
		OutResult = MakeGraphErrorResponse(
			TEXT("TARGET_NOT_PROJECT_ASSET"),
			FString::Printf(TEXT("Only /Game/ project Blueprint assets may be edited or saved (got %s)."), *Package->GetName()));
		return nullptr;
	}
	FString Filename;
	if (!bAllowedTransient && FPackageName::DoesPackageExist(Package->GetName(), &Filename) && !Filename.IsEmpty() && IFileManager::Get().IsReadOnly(*Filename))
	{
		OutResult = MakeGraphErrorResponse(TEXT("TARGET_READ_ONLY"), TEXT("The target Blueprint package is read-only on disk."));
		return nullptr;
	}
	return Blueprint;
}

UEdGraph* FindGraph(UBlueprint& Blueprint, const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult, bool bRequireEditable = false)
{
	FString GraphPath, GraphName;
	if (Input.IsValid())
	{
		if (Input->HasField(TEXT("graph_path")) && !Input->HasTypedField<EJson::String>(TEXT("graph_path")))
		{
			OutResult = MakeGraphErrorResponse(TEXT("INVALID_ARGUMENT"), TEXT("graph_path must be a string."));
			return nullptr;
		}
		if (Input->HasField(TEXT("graph_name")) && !Input->HasTypedField<EJson::String>(TEXT("graph_name")))
		{
			OutResult = MakeGraphErrorResponse(TEXT("INVALID_ARGUMENT"), TEXT("graph_name must be a string."));
			return nullptr;
		}
		Input->TryGetStringField(TEXT("graph_path"), GraphPath);
		Input->TryGetStringField(TEXT("graph_name"), GraphName);
	}
	if (GraphPath.IsEmpty() && GraphName.IsEmpty())
	{
		OutResult = MakeGraphErrorResponse(TEXT("INVALID_ARGUMENT"), TEXT("graph_name or graph_path is required."));
		return nullptr;
	}

	UEdGraph* Resolved = nullptr;
	if (!GraphPath.IsEmpty())
	{
		TArray<UEdGraph*> AllGraphs;
		Blueprint.GetAllGraphs(AllGraphs);
		for (UEdGraph* Candidate : AllGraphs)
		{
			if (Candidate && Candidate->IsIn(&Blueprint) && Candidate->GetPathName() == GraphPath)
			{
				Resolved = Candidate;
				break;
			}
		}
		if (!Resolved)
		{
			OutResult = MakeGraphErrorResponse(TEXT("GRAPH_NOT_FOUND"), FString::Printf(TEXT("Owned Blueprint graph '%s' was not found."), *GraphPath));
			return nullptr;
		}
		if (!GraphName.IsEmpty() && Resolved->GetName() != GraphName)
		{
			OutResult = MakeGraphErrorResponse(TEXT("GRAPH_SELECTOR_MISMATCH"), TEXT("graph_path and graph_name select different graphs."));
			return nullptr;
		}
	}
	else
	{
		TArray<UEdGraph*> AllGraphs, NameMatches;
		Blueprint.GetAllGraphs(AllGraphs);
		for (UEdGraph* Candidate : AllGraphs)
		{
			if (Candidate && Candidate->IsIn(&Blueprint) && Candidate->GetName() == GraphName)
			{
				NameMatches.AddUnique(Candidate);
			}
		}
		if (NameMatches.Num() == 1)
		{
			Resolved = NameMatches[0];
		}
		else if (NameMatches.Num() > 1)
		{
			OutResult = MakeGraphErrorResponse(TEXT("GRAPH_NAME_AMBIGUOUS"), FString::Printf(TEXT("Multiple graphs named '%s' exist; supply exact graph_path."), *GraphName));
			return nullptr;
		}
		else if (GraphName == TEXT("EventGraph"))
		{
			Resolved = FBlueprintEditorUtils::FindEventGraph(&Blueprint);
		}
		if (!Resolved)
		{
			OutResult = MakeGraphErrorResponse(TEXT("GRAPH_NOT_FOUND"), FString::Printf(TEXT("Function or EventGraph '%s' was not found."), *GraphName));
			return nullptr;
		}
	}

	if (bRequireEditable && FBlueprintEditorUtils::IsGraphReadOnly(Resolved))
	{
		OutResult = MakeGraphErrorResponse(TEXT("GRAPH_READ_ONLY"), FString::Printf(TEXT("Graph '%s' is read-only and cannot be modified."), *Resolved->GetName()));
		return nullptr;
	}
	return Resolved;
}

bool ParseNodeGuid(const FString& Text, FGuid& OutGuid)
{
	return FGuid::Parse(Text, OutGuid) && OutGuid.IsValid();
}

bool ReadOptionalInteger(const TSharedPtr<FJsonObject>& Input, const TCHAR* Field, int32 DefaultValue, int32& OutValue, TSharedPtr<FJsonObject>& OutResult)
{
	OutValue = DefaultValue;
	if (!Input.IsValid() || !Input->HasTypedField<EJson::Number>(Field)) return true;
	double Number = 0.0;
	Input->TryGetNumberField(Field, Number);
	if (Number != FMath::RoundToDouble(Number) || Number < TNumericLimits<int32>::Lowest() || Number > TNumericLimits<int32>::Max())
	{
		OutResult = MakeGraphErrorResponse(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s must be an int32."), Field));
		return false;
	}
	OutValue = static_cast<int32>(Number);
	return true;
}

UEdGraphNode* FindNode(UEdGraph& Graph, const FString& NodeId, TSharedPtr<FJsonObject>& OutResult)
{
	FGuid Guid;
	if (!ParseNodeGuid(NodeId, Guid))
	{
		OutResult = MakeGraphErrorResponse(TEXT("INVALID_NODE_ID"), TEXT("node_id must be a valid non-zero GUID."));
		return nullptr;
	}
	for (UEdGraphNode* Node : Graph.Nodes)
	{
		if (Node && Node->NodeGuid == Guid) return Node;
	}
	OutResult = MakeGraphErrorResponse(TEXT("NODE_NOT_FOUND"), FString::Printf(TEXT("No node with id %s exists in graph %s."), *NodeId, *Graph.GetName()));
	return nullptr;
}

UEdGraphPin* FindExactPin(UEdGraphNode& Node, const FString& PinName, TSharedPtr<FJsonObject>& OutResult)
{
	TArray<UEdGraphPin*> Matches;
	for (UEdGraphPin* Pin : Node.Pins)
	{
		if (Pin && Pin->PinName.ToString() == PinName) Matches.Add(Pin);
	}
	if (Matches.Num() != 1)
	{
		OutResult = MakeGraphErrorResponse(TEXT("PIN_NOT_FOUND"), FString::Printf(TEXT("Expected exactly one pin named '%s' on node %s; found %d. Inspect the graph before selecting a pin."), *PinName, *Node.NodeGuid.ToString(EGuidFormats::DigitsWithHyphens), Matches.Num()));
		OutResult->SetStringField(TEXT("suggested_next_tool"), TEXT("inspect_blueprint_graph"));
		TSharedRef<FJsonObject> Context = MakeShared<FJsonObject>();
		Context->SetStringField(TEXT("node_id"), Node.NodeGuid.ToString(EGuidFormats::DigitsWithHyphens));
		Context->SetStringField(TEXT("requested_pin"), PinName);
		Context->SetNumberField(TEXT("match_count"), Matches.Num());
		if (const UEdGraph* Graph = Node.GetGraph()) Context->SetStringField(TEXT("graph_path"), Graph->GetPathName());
		if (const UBlueprint* Blueprint = Node.GetTypedOuter<UBlueprint>()) Context->SetStringField(TEXT("asset_path"), Blueprint->GetPathName());
		OutResult->SetObjectField(TEXT("object_context"), Context);
		TArray<UEdGraphPin*> Available;
		for (UEdGraphPin* Pin : Node.Pins)
		{
			if (Pin && Pin->PinId.IsValid()) Available.Add(Pin);
		}
		Available.Sort([](const UEdGraphPin& A, const UEdGraphPin& B)
		{
			const FString AName = A.PinName.ToString();
			const FString BName = B.PinName.ToString();
			if (AName != BName) return AName < BName;
			return A.PinId.ToString(EGuidFormats::Digits) < B.PinId.ToString(EGuidFormats::Digits);
		});
		TArray<TSharedPtr<FJsonValue>> Candidates;
		for (int32 Index = 0; Index < FMath::Min(10, Available.Num()); ++Index)
		{
			const UEdGraphPin& Pin = *Available[Index];
			TSharedRef<FJsonObject> Candidate = MakeShared<FJsonObject>();
			Candidate->SetStringField(TEXT("pin_id"), Pin.PinId.ToString(EGuidFormats::DigitsWithHyphens));
			Candidate->SetStringField(TEXT("pin_name"), Pin.PinName.ToString());
			Candidate->SetStringField(TEXT("direction"), Pin.Direction == EGPD_Input ? TEXT("input") : TEXT("output"));
			Candidate->SetStringField(TEXT("category"), Pin.PinType.PinCategory.ToString());
			Candidates.Add(MakeShared<FJsonValueObject>(Candidate));
		}
		OutResult->SetArrayField(TEXT("valid_candidates"), Candidates);
		return nullptr;
	}
	return Matches[0];
}

bool ResolveEndpointPin(
	UEdGraph& Graph,
	const TSharedPtr<FJsonObject>& Ep,
	UEdGraphNode*& OutNode,
	UEdGraphPin*& OutPin,
	TSharedPtr<FJsonObject>& OutResult)
{
	OutNode = nullptr;
	OutPin = nullptr;
	FString NodeId;
	if (!RequireString(Ep, TEXT("node_id"), NodeId, OutResult)) return false;
	OutNode = FindNode(Graph, NodeId, OutResult);
	if (!OutNode) return false;

	FString PinIdText, PinName;
	const bool bHasPinId = Ep->HasField(TEXT("pin_id"));
	const bool bHasPinName = Ep->HasField(TEXT("pin_name"));
	if (!bHasPinId && !bHasPinName)
	{
		OutResult = MakeGraphErrorResponse(TEXT("INVALID_ARGUMENT"), TEXT("Endpoint requires pin_name or pin_id."));
		return false;
	}
	if (bHasPinId)
	{
		if (!RequireString(Ep, TEXT("pin_id"), PinIdText, OutResult)) return false;
		FGuid PinGuid;
		if (!ParseNodeGuid(PinIdText, PinGuid))
		{
			OutResult = MakeGraphErrorResponse(TEXT("INVALID_PIN_ID"), TEXT("pin_id must be a valid non-zero GUID."));
			return false;
		}
		for (UEdGraphPin* Pin : OutNode->Pins)
		{
			if (Pin && Pin->PinId == PinGuid) { OutPin = Pin; break; }
		}
		if (!OutPin)
		{
			OutResult = MakeGraphErrorResponse(TEXT("PIN_NOT_FOUND"), FString::Printf(TEXT("No pin with pin_id %s exists on node %s."), *PinIdText, *NodeId));
			return false;
		}
		if (bHasPinName)
		{
			if (!RequireString(Ep, TEXT("pin_name"), PinName, OutResult)) return false;
			if (OutPin->PinName.ToString() != PinName)
			{
				OutResult = MakeGraphErrorResponse(TEXT("PIN_SELECTOR_MISMATCH"), FString::Printf(TEXT("pin_id %s belongs to pin '%s', not '%s'."), *PinIdText, *OutPin->PinName.ToString(), *PinName));
				return false;
			}
		}
		return true;
	}
	if (!RequireString(Ep, TEXT("pin_name"), PinName, OutResult)) return false;
	OutPin = FindExactPin(*OutNode, PinName, OutResult);
	return OutPin != nullptr;
}

bool ReadOptionalBool(const TSharedPtr<FJsonObject>& Input, const TCHAR* Field, bool DefaultValue, bool& OutValue, TSharedPtr<FJsonObject>& OutResult)
{
	OutValue = DefaultValue;
	if (!Input.IsValid() || !Input->HasField(Field)) return true;
	const TSharedPtr<FJsonValue> Val = Input->TryGetField(Field);
	if (!Val.IsValid() || Val->Type != EJson::Boolean || !Val->TryGetBool(OutValue))
	{
		OutResult = MakeGraphErrorResponse(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s must be a boolean."), Field));
		return false;
	}
	return true;
}

void MarkModified(UBlueprint& Blueprint)
{
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(&Blueprint);
}

TSharedPtr<FJsonObject> Endpoint(const TSharedPtr<FJsonObject>& Input, const TCHAR* Field, TSharedPtr<FJsonObject>& OutResult)
{
	const TSharedPtr<FJsonObject>* Value = nullptr;
	if (!Input.IsValid() || !Input->TryGetObjectField(Field, Value) || !Value || !Value->IsValid())
	{
		OutResult = MakeGraphErrorResponse(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s object is required."), Field));
		return nullptr;
	}
	return *Value;
}

TSharedRef<FJsonObject> PinJson(const UEdGraphPin& Pin)
{
	TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetStringField(TEXT("name"), Pin.PinName.ToString());
	Json->SetStringField(TEXT("direction"), Pin.Direction == EGPD_Input ? TEXT("input") : TEXT("output"));
	Json->SetStringField(TEXT("category"), Pin.PinType.PinCategory.ToString());
	Json->SetStringField(TEXT("sub_category"), Pin.PinType.PinSubCategory.ToString());
	Json->SetStringField(TEXT("pin_id"), Pin.PinId.ToString(EGuidFormats::DigitsWithHyphens));
	Json->SetStringField(TEXT("type_object_path"), Pin.PinType.PinSubCategoryObject.IsValid() ? Pin.PinType.PinSubCategoryObject->GetPathName() : FString());
	Json->SetStringField(TEXT("container"), Pin.PinType.ContainerType == EPinContainerType::Array ? TEXT("array") : Pin.PinType.ContainerType == EPinContainerType::Set ? TEXT("set") : Pin.PinType.ContainerType == EPinContainerType::Map ? TEXT("map") : TEXT("none"));
	Json->SetBoolField(TEXT("is_reference"), Pin.PinType.bIsReference);
	Json->SetBoolField(TEXT("is_const"), Pin.PinType.bIsConst);
	Json->SetStringField(TEXT("map_value_category"), Pin.PinType.PinValueType.TerminalCategory.ToString());
	Json->SetStringField(TEXT("map_value_sub_category"), Pin.PinType.PinValueType.TerminalSubCategory.ToString());
	Json->SetStringField(TEXT("map_value_object_path"), Pin.PinType.PinValueType.TerminalSubCategoryObject.IsValid() ? Pin.PinType.PinValueType.TerminalSubCategoryObject->GetPathName() : FString());
	Json->SetStringField(TEXT("default_text"), Pin.DefaultTextValue.ToString());
	Json->SetStringField(TEXT("default_value"), Pin.DefaultValue);
	Json->SetStringField(TEXT("default_object_path"), Pin.DefaultObject ? Pin.DefaultObject->GetPathName() : FString());
	Json->SetBoolField(TEXT("linked"), Pin.LinkedTo.Num() > 0);
	Json->SetBoolField(TEXT("hidden"), Pin.bHidden);
	Json->SetBoolField(TEXT("orphaned"), Pin.bOrphanedPin);
	Json->SetBoolField(TEXT("not_connectable"), Pin.bNotConnectable);
	Json->SetBoolField(TEXT("has_parent_pin"), Pin.ParentPin != nullptr);
	Json->SetStringField(TEXT("parent_pin_id"), Pin.ParentPin ? Pin.ParentPin->PinId.ToString(EGuidFormats::DigitsWithHyphens) : FString());
	Json->SetNumberField(TEXT("sub_pin_count"), Pin.SubPins.Num());
	return Json;
}

FString ComputeBlueprintPackageRevision(UBlueprint& Blueprint)
{
	FSHA1 Hash;
	auto UpdateString = [&](const FString& Str)
	{
		FTCHARToUTF8 Bytes(*Str);
		const uint32 Len = Bytes.Length();
		Hash.Update(reinterpret_cast<const uint8*>(&Len), sizeof(Len));
		Hash.Update(reinterpret_cast<const uint8*>(Bytes.Get()), Len);
	};
	auto UpdateJson = [&](const TSharedRef<FJsonObject>& Obj)
	{
		FString Serialized;
		const auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Serialized);
		FJsonSerializer::Serialize(Obj, Writer);
		UpdateString(Serialized);
	};
	auto HashObjectProperties = [&](UObject* Obj, bool bEditOnly)
	{
		if (!Obj || !Obj->GetClass()) return;
		UpdateString(Obj->GetPathName());
		UpdateString(Obj->GetClass()->GetPathName());
		for (TFieldIterator<FProperty> PropIt(Obj->GetClass(), EFieldIteratorFlags::IncludeSuper); PropIt; ++PropIt)
		{
			const FProperty* Prop = *PropIt;
			if (!Prop || Prop->HasAnyPropertyFlags(CPF_Transient | CPF_DuplicateTransient | CPF_TextExportTransient | CPF_Deprecated))
			{
				continue;
			}
			if (bEditOnly && !Prop->HasAnyPropertyFlags(CPF_Edit))
			{
				continue;
			}
			for (int32 ArrayIdx = 0; ArrayIdx < Prop->ArrayDim; ++ArrayIdx)
			{
				FString ValueText;
				Prop->ExportText_InContainer(ArrayIdx, ValueText, Obj, nullptr, Obj, PPF_None);
				UpdateString(Prop->GetName());
				UpdateString(ValueText);
			}
		}
	};

	// Collect ALL persistent UObjects in the Blueprint package (graphs, nodes, Comment Boxes including
	// CommentColor/MoveMode/FontSize, SimpleConstructionScript, TimelineTemplates, Variables, etc.).
	// For transient test Blueprints, scope strictly to objects owned by &Blueprint so we never scan GetTransientPackage().
	UPackage* Pkg = Blueprint.GetOutermost();
	const bool bIsTransientPkg = !Pkg || Pkg == GetTransientPackage();
	TArray<UObject*> RawObjects;
	if (bIsTransientPkg)
	{
		RawObjects.Add(&Blueprint);
		GetObjectsWithOuter(&Blueprint, RawObjects, EGetObjectsFlags::IncludeNestedObjects);
	}
	else
	{
		GetObjectsWithOuter(Pkg, RawObjects, EGetObjectsFlags::IncludeNestedObjects);
	}

	TArray<UObject*> PersistentObjects;
	PersistentObjects.Reserve(RawObjects.Num());
	for (UObject* Obj : RawObjects)
	{
		if (!Obj || !IsValid(Obj)) continue;
		if (Obj->HasAnyFlags(RF_Transient)) continue;
		if (Obj->IsA<UClass>() || Obj->IsA<UFunction>() || Obj->IsA<UPackage>()) continue;
		// GeneratedClass CDO is hashed separately below via CPF_Edit properties.
		if (Obj->HasAnyFlags(RF_ClassDefaultObject)) continue;
		PersistentObjects.AddUnique(Obj);
	}
	PersistentObjects.Sort([](const UObject& A, const UObject& B) { return A.GetPathName() < B.GetPathName(); });

	for (UObject* Obj : PersistentObjects)
	{
		HashObjectProperties(Obj, /*bEditOnly=*/false);
		if (UEdGraphNode* Node = Cast<UEdGraphNode>(Obj))
		{
			for (UEdGraphPin* Pin : Node->Pins)
			{
				if (!Pin) continue;
				UpdateJson(PinJson(*Pin));
				if (Pin->Direction != EGPD_Output) continue;
				for (UEdGraphPin* Linked : Pin->LinkedTo)
				{
					if (!Linked || !Linked->GetOwningNode()) continue;
					UpdateString(Linked->GetOwningNode()->NodeGuid.ToString(EGuidFormats::DigitsWithHyphens));
					UpdateString(Linked->PinId.ToString(EGuidFormats::DigitsWithHyphens));
				}
			}
		}
	}

	if (UClass* GenClass = Blueprint.GeneratedClass)
	{
		if (UObject* CDO = GenClass->GetDefaultObject(/*bCreateIfNeeded=*/false))
		{
			HashObjectProperties(CDO, /*bEditOnly=*/true);
		}
	}

	Hash.Final();
	FSHAHash Digest;
	Hash.GetHash(Digest.Hash);
	return Digest.ToString();
}

struct FPinRef
{
	FGuid NodeId;
	FGuid PinId;
	FName PinName;
	EEdGraphPinDirection Direction = EGPD_Input;
	FName PinCategory;
	FName PinSubCategory;
	bool bHadParentPin = false;

	static FPinRef FromPin(const UEdGraphPin& Pin)
	{
		FPinRef Ref;
		if (const UEdGraphNode* Owner = Pin.GetOwningNode()) Ref.NodeId = Owner->NodeGuid;
		Ref.PinId = Pin.PinId;
		Ref.PinName = Pin.PinName;
		Ref.Direction = Pin.Direction;
		Ref.PinCategory = Pin.PinType.PinCategory;
		Ref.PinSubCategory = Pin.PinType.PinSubCategory;
		Ref.bHadParentPin = Pin.ParentPin != nullptr;
		return Ref;
	}
};

UEdGraphPin* ResolveLivePinRef(UEdGraph& Graph, const FPinRef& Ref, bool* OutReconstructed = nullptr)
{
	if (OutReconstructed) *OutReconstructed = false;
	for (UEdGraphNode* Node : Graph.Nodes)
	{
		if (!Node || Node->NodeGuid != Ref.NodeId) continue;
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin && Pin->PinId == Ref.PinId) return Pin;
		}
		// Fallback when a callback reconstructed the node and issued a fresh PinId:
		// resolve ONLY if there is a single non-orphaned pin matching (PinName, Direction, ParentPin state, and compatible category).
		TArray<UEdGraphPin*> FallbackMatches;
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (!Pin || Pin->bOrphanedPin) continue;
			if (Pin->PinName != Ref.PinName || Pin->Direction != Ref.Direction) continue;
			if ((Pin->ParentPin != nullptr) != Ref.bHadParentPin) continue;
			const bool bCategoryMatches = Pin->PinType.PinCategory == Ref.PinCategory
				|| Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Wildcard
				|| Ref.PinCategory == UEdGraphSchema_K2::PC_Wildcard;
			if (!bCategoryMatches) continue;
			FallbackMatches.Add(Pin);
		}
		if (FallbackMatches.Num() == 1)
		{
			if (OutReconstructed) *OutReconstructed = true;
			return FallbackMatches[0];
		}
		return nullptr;
	}
	return nullptr;
}

FString SeverityName(EMessageSeverity::Type Severity)
{
	switch (Severity)
	{
	case EMessageSeverity::Error: return TEXT("error");
	case EMessageSeverity::Warning: return TEXT("warning");
	case EMessageSeverity::PerformanceWarning: return TEXT("performance_warning");
	default: return TEXT("info");
	}
}
}

bool VFXForgeBlueprintGraphOperations::EnsureFunctionGraph(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	UBlueprint* Blueprint = ResolveEditableBlueprint(Input, false, OutResult);
	if (!Blueprint) return false;
	FString FunctionName;
	if (!RequireString(Input, TEXT("function_name"), FunctionName, OutResult)) return false;
	for (UEdGraph* Graph : Blueprint->FunctionGraphs)
	{
		if (Graph && Graph->GetName() == FunctionName)
		{
			OutResult = MakeSuccessResponse();
			OutResult->SetStringField(TEXT("asset_path"), Blueprint->GetPathName());
			OutResult->SetStringField(TEXT("graph_name"), Graph->GetName());
			return true;
		}
	}

	const FScopedTransaction Transaction(NSLOCTEXT("VFXForge", "EnsureBlueprintFunction", "Ensure Forge Blueprint Function"));
	Blueprint->Modify();
	UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint, *FunctionName, UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
	if (!Graph)
	{
		OutResult = MakeGraphErrorResponse(TEXT("FUNCTION_GRAPH_CREATE_FAILED"), FString::Printf(TEXT("Could not create graph %s."), *FunctionName));
		return false;
	}
	FBlueprintEditorUtils::AddFunctionGraph<UClass>(Blueprint, Graph, true, nullptr);
	MarkModified(*Blueprint);
	OutResult = MakeSuccessResponse();
	OutResult->SetStringField(TEXT("asset_path"), Blueprint->GetPathName());
	OutResult->SetStringField(TEXT("graph_name"), Graph->GetName());
	return true;
}

bool VFXForgeBlueprintGraphOperations::AddMemberVariable(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	UBlueprint* Blueprint = ResolveEditableBlueprint(Input, false, OutResult);
	if (!Blueprint) return false;
	FString VariableName;
	FString VariableType;
	if (!RequireString(Input, TEXT("variable_name"), VariableName, OutResult) || !RequireString(Input, TEXT("variable_type"), VariableType, OutResult)) return false;
	UClass* ObjectClass = nullptr;
	if (VariableType == TEXT("niagara_actor")) ObjectClass = ANiagaraActor::StaticClass();
	else if (VariableType == TEXT("niagara_system")) ObjectClass = UNiagaraSystem::StaticClass();
	else
	{
		OutResult = MakeGraphErrorResponse(TEXT("UNSUPPORTED_VARIABLE_TYPE"), TEXT("variable_type must be niagara_actor or niagara_system."));
		return false;
	}
	if (FProperty* Existing = FindFProperty<FProperty>(Blueprint->SkeletonGeneratedClass ? Blueprint->SkeletonGeneratedClass : Blueprint->GeneratedClass, *VariableName))
	{
		if (const FObjectPropertyBase* ExistingObject = CastField<FObjectPropertyBase>(Existing); ExistingObject && ExistingObject->PropertyClass == ObjectClass)
		{
			OutResult = MakeSuccessResponse();
			OutResult->SetBoolField(TEXT("already_exists"), true);
			OutResult->SetStringField(TEXT("variable_name"), VariableName);
			OutResult->SetStringField(TEXT("variable_type"), VariableType);
			return true;
		}
		OutResult = MakeGraphErrorResponse(TEXT("VARIABLE_NAME_CONFLICT"), FString::Printf(TEXT("Variable %s already exists with a different type."), *VariableName));
		return false;
	}
	FEdGraphPinType PinType;
	PinType.PinCategory = UEdGraphSchema_K2::PC_Object;
	PinType.PinSubCategoryObject = ObjectClass;
	const FScopedTransaction Transaction(NSLOCTEXT("VFXForge", "AddBlueprintMemberVariable", "Add Forge Blueprint Member Variable"));
	Blueprint->Modify();
	if (!FBlueprintEditorUtils::AddMemberVariable(Blueprint, *VariableName, PinType))
	{
		OutResult = MakeGraphErrorResponse(TEXT("VARIABLE_CREATE_FAILED"), FString::Printf(TEXT("Could not add %s variable %s."), *VariableType, *VariableName));
		return false;
	}
	MarkModified(*Blueprint);
	OutResult = MakeSuccessResponse();
	OutResult->SetStringField(TEXT("variable_name"), VariableName);
	OutResult->SetStringField(TEXT("variable_type"), VariableType);
	return true;
}

bool VFXForgeBlueprintGraphOperations::AddFunctionInput(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	UBlueprint* Blueprint = ResolveEditableBlueprint(Input, false, OutResult);
	if (!Blueprint) return false;
	UEdGraph* Graph = FindGraph(*Blueprint, Input, OutResult, true);
	if (!Graph || !Blueprint->FunctionGraphs.Contains(Graph))
	{
		OutResult = MakeGraphErrorResponse(TEXT("FUNCTION_GRAPH_REQUIRED"), TEXT("Function inputs may only be added to a Blueprint function graph."));
		return false;
	}
	FString ParameterName;
	FString ParameterType;
	if (!RequireString(Input, TEXT("parameter_name"), ParameterName, OutResult) || !RequireString(Input, TEXT("parameter_type"), ParameterType, OutResult)) return false;
	if (ParameterType != TEXT("float"))
	{
		OutResult = MakeGraphErrorResponse(TEXT("UNSUPPORTED_PARAMETER_TYPE"), TEXT("Only parameter_type 'float' is supported."));
		return false;
	}
	UK2Node_FunctionEntry* Entry = nullptr;
	for (UEdGraphNode* Node : Graph->Nodes)
	{
		if (UK2Node_FunctionEntry* Candidate = Cast<UK2Node_FunctionEntry>(Node))
		{
			if (Entry)
			{
				OutResult = MakeGraphErrorResponse(TEXT("AMBIGUOUS_FUNCTION_ENTRY"), TEXT("Function graph has more than one entry node."));
				return false;
			}
			Entry = Candidate;
		}
	}
	if (!Entry)
	{
		OutResult = MakeGraphErrorResponse(TEXT("FUNCTION_ENTRY_NOT_FOUND"), TEXT("Function graph has no entry node."));
		return false;
	}
	for (UEdGraphPin* Pin : Entry->Pins)
	{
		if (!Pin || Pin->PinName.ToString() != ParameterName) continue;
		if (Pin->Direction == EGPD_Output && Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Real && Pin->PinType.PinSubCategory == UEdGraphSchema_K2::PC_Float)
		{
			OutResult = MakeSuccessResponse();
			OutResult->SetBoolField(TEXT("already_exists"), true);
			OutResult->SetStringField(TEXT("entry_node_id"), Entry->NodeGuid.ToString(EGuidFormats::DigitsWithHyphens));
			OutResult->SetStringField(TEXT("pin_name"), Pin->PinName.ToString());
			return true;
		}
		OutResult = MakeGraphErrorResponse(TEXT("PARAMETER_NAME_CONFLICT"), FString::Printf(TEXT("Entry already has non-float output pin %s."), *ParameterName));
		return false;
	}
	FEdGraphPinType FloatType;
	FloatType.PinCategory = UEdGraphSchema_K2::PC_Real;
	FloatType.PinSubCategory = UEdGraphSchema_K2::PC_Float;
	FText PinError;
	if (!Entry->CanCreateUserDefinedPin(FloatType, EGPD_Output, PinError))
	{
		OutResult = MakeGraphErrorResponse(TEXT("FUNCTION_INPUT_REJECTED"), PinError.ToString());
		return false;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("VFXForge", "AddBlueprintFunctionInput", "Add Forge Blueprint Function Input"));
	Blueprint->Modify();
	Entry->Modify();
	UEdGraphPin* NewPin = Entry->CreateUserDefinedPin(*ParameterName, FloatType, EGPD_Output, false);
	if (!NewPin)
	{
		OutResult = MakeGraphErrorResponse(TEXT("FUNCTION_INPUT_CREATE_FAILED"), FString::Printf(TEXT("Could not add float input %s."), *ParameterName));
		return false;
	}
	MarkModified(*Blueprint);
	OutResult = MakeSuccessResponse();
	OutResult->SetStringField(TEXT("entry_node_id"), Entry->NodeGuid.ToString(EGuidFormats::DigitsWithHyphens));
	OutResult->SetStringField(TEXT("pin_name"), NewPin->PinName.ToString());
	OutResult->SetStringField(TEXT("pin_category"), NewPin->PinType.PinCategory.ToString());
	OutResult->SetStringField(TEXT("pin_sub_category"), NewPin->PinType.PinSubCategory.ToString());
	return true;
}

bool VFXForgeBlueprintGraphOperations::EnsureBeginPlayEvent(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	UBlueprint* Blueprint = ResolveEditableBlueprint(Input, false, OutResult);
	if (!Blueprint) return false;
	if (!FBlueprintEditorUtils::DoesSupportEventGraphs(Blueprint))
	{
		OutResult = MakeGraphErrorResponse(TEXT("EVENT_GRAPH_UNSUPPORTED"), TEXT("Blueprint does not support EventGraphs."));
		return false;
	}
	UEdGraph* EventGraph = FBlueprintEditorUtils::FindEventGraph(Blueprint);
	if (!EventGraph)
	{
		const FScopedTransaction Transaction(NSLOCTEXT("VFXForge", "EnsureEventGraph", "Ensure Forge Event Graph"));
		Blueprint->Modify();
		EventGraph = FBlueprintEditorUtils::CreateNewGraph(Blueprint, UEdGraphSchema_K2::GN_EventGraph, UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
		if (!EventGraph)
		{
			OutResult = MakeGraphErrorResponse(TEXT("EVENT_GRAPH_CREATE_FAILED"), TEXT("Could not create EventGraph."));
			return false;
		}
		FBlueprintEditorUtils::AddUbergraphPage(Blueprint, EventGraph);
		MarkModified(*Blueprint);
	}
	if (FBlueprintEditorUtils::IsGraphReadOnly(EventGraph))
	{
		OutResult = MakeGraphErrorResponse(TEXT("GRAPH_READ_ONLY"), FString::Printf(TEXT("EventGraph '%s' is read-only and cannot be modified."), *EventGraph->GetName()));
		return false;
	}
	const FName BeginPlayName(TEXT("ReceiveBeginPlay"));
	TArray<UK2Node_Event*> Matches;
	for (UEdGraphNode* Node : EventGraph->Nodes)
	{
		if (UK2Node_Event* Event = Cast<UK2Node_Event>(Node))
		{
			if (Event->EventReference.GetMemberName() == BeginPlayName) Matches.Add(Event);
		}
	}
	if (Matches.Num() > 1)
	{
		OutResult = MakeGraphErrorResponse(TEXT("AMBIGUOUS_BEGIN_PLAY"), TEXT("EventGraph already contains multiple BeginPlay events."));
		return false;
	}
	UK2Node_Event* BeginPlay = Matches.Num() == 1 ? Matches[0] : nullptr;
	if (!BeginPlay)
	{
		const FScopedTransaction Transaction(NSLOCTEXT("VFXForge", "EnsureBeginPlay", "Ensure Forge BeginPlay Event"));
		Blueprint->Modify();
		FGraphNodeCreator<UK2Node_Event> Creator(*EventGraph);
		BeginPlay = Creator.CreateNode();
		BeginPlay->EventReference.SetExternalMember(BeginPlayName, AActor::StaticClass());
		BeginPlay->bOverrideFunction = true;
		Creator.Finalize();
		if (!BeginPlay)
		{
			OutResult = MakeGraphErrorResponse(TEXT("BEGIN_PLAY_CREATE_FAILED"), TEXT("Could not create BeginPlay event."));
			return false;
		}
		MarkModified(*Blueprint);
	}
	OutResult = MakeSuccessResponse();
	OutResult->SetStringField(TEXT("graph_name"), EventGraph->GetName());
	OutResult->SetStringField(TEXT("event_node_id"), BeginPlay->NodeGuid.ToString(EGuidFormats::DigitsWithHyphens));
	return true;
}

bool VFXForgeBlueprintGraphOperations::ConfigureRuntimeInput(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	UBlueprint* Blueprint = ResolveEditableBlueprint(Input, false, OutResult);
	if (!Blueprint) return false;
	int32 PlayerIndex = 0;
	int32 InputPriority = 0;
	if (!ReadOptionalInteger(Input, TEXT("player_index"), 0, PlayerIndex, OutResult)
		|| !ReadOptionalInteger(Input, TEXT("input_priority"), 0, InputPriority, OutResult)) return false;
	if (PlayerIndex < 0 || PlayerIndex > 7)
	{
		OutResult = MakeGraphErrorResponse(TEXT("PLAYER_INDEX_OUT_OF_RANGE"), TEXT("player_index must be between 0 and 7."));
		return false;
	}
	AActor* ActorCDO = Blueprint->GeneratedClass ? Cast<AActor>(Blueprint->GeneratedClass->GetDefaultObject()) : nullptr;
	if (!ActorCDO)
	{
		OutResult = MakeGraphErrorResponse(TEXT("ACTOR_BLUEPRINT_REQUIRED"), TEXT("Runtime input can only be configured on an Actor Blueprint."));
		return false;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("VFXForge", "ConfigureBlueprintRuntimeInput", "Configure Forge Blueprint Runtime Input"));
	Blueprint->Modify();
	ActorCDO->Modify();
	ActorCDO->AutoReceiveInput = static_cast<EAutoReceiveInput::Type>(PlayerIndex + 1);
	ActorCDO->InputPriority = InputPriority;
	MarkModified(*Blueprint);
	OutResult = MakeSuccessResponse();
	OutResult->SetNumberField(TEXT("player_index"), PlayerIndex);
	OutResult->SetNumberField(TEXT("input_priority"), InputPriority);
	return true;
}

bool VFXForgeBlueprintGraphOperations::AddK2Node(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	UBlueprint* Blueprint = ResolveEditableBlueprint(Input, false, OutResult);
	if (!Blueprint) return false;
	UEdGraph* Graph = FindGraph(*Blueprint, Input, OutResult, true);
	if (!Graph) return false;
	FString NodeId, NodeType;
	if (!RequireString(Input, TEXT("node_id"), NodeId, OutResult) || !RequireString(Input, TEXT("node_type"), NodeType, OutResult)) return false;
	FGuid Guid;
	if (!ParseNodeGuid(NodeId, Guid))
	{
		OutResult = MakeGraphErrorResponse(TEXT("INVALID_NODE_ID"), TEXT("node_id must be a valid non-zero GUID."));
		return false;
	}
	for (UEdGraphNode* Existing : Graph->Nodes)
	{
		if (Existing && Existing->NodeGuid == Guid)
		{
			OutResult = MakeGraphErrorResponse(TEXT("DUPLICATE_NODE_ID"), FString::Printf(TEXT("node_id %s already exists in graph %s."), *NodeId, *Graph->GetName()));
			return false;
		}
	}

	UFunction* Function = nullptr;
	FString VariableName;
	FKey InputKey;
	if (NodeType == TEXT("call_function"))
	{
		FString OwnerClassPath, FunctionName;
		if (!RequireString(Input, TEXT("function_owner_class"), OwnerClassPath, OutResult) || !RequireString(Input, TEXT("function_name"), FunctionName, OutResult)) return false;
		UClass* OwnerClass = LoadClass<UObject>(nullptr, *OwnerClassPath);
		if (!OwnerClass)
		{
			OutResult = MakeGraphErrorResponse(TEXT("FUNCTION_OWNER_CLASS_NOT_FOUND"), FString::Printf(TEXT("Could not resolve class %s."), *OwnerClassPath));
			return false;
		}
		Function = OwnerClass->FindFunctionByName(*FunctionName);
		if (!Function)
		{
			OutResult = MakeGraphErrorResponse(TEXT("FUNCTION_NOT_FOUND"), FString::Printf(TEXT("%s has no reflected function named %s."), *OwnerClassPath, *FunctionName));
			return false;
		}
	}
	else if (NodeType == TEXT("set_variable") || NodeType == TEXT("get_variable"))
	{
		if (!RequireString(Input, TEXT("variable_name"), VariableName, OutResult)) return false;
		UClass* LookupClass = Blueprint->SkeletonGeneratedClass ? Blueprint->SkeletonGeneratedClass : Blueprint->GeneratedClass;
		if (!LookupClass || !FindFProperty<FProperty>(LookupClass, *VariableName))
		{
			OutResult = MakeGraphErrorResponse(TEXT("VARIABLE_NOT_FOUND"), FString::Printf(TEXT("Blueprint %s has no variable or component property named %s."), *Blueprint->GetName(), *VariableName));
			return false;
		}
	}
	else if (NodeType == TEXT("float_greater_than"))
	{
		Function = UKismetMathLibrary::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UKismetMathLibrary, Greater_DoubleDouble));
		const FProperty* A = Function ? Function->FindPropertyByName(TEXT("A")) : nullptr;
		const FProperty* B = Function ? Function->FindPropertyByName(TEXT("B")) : nullptr;
		const FProperty* ReturnValue = Function ? Function->GetReturnProperty() : nullptr;
		if (!Function || !CastField<FDoubleProperty>(A) || !CastField<FDoubleProperty>(B) || !CastField<FBoolProperty>(ReturnValue))
		{
			OutResult = MakeGraphErrorResponse(TEXT("FLOAT_GREATER_THAN_UNRESOLVED"), TEXT("KismetMathLibrary.Greater_DoubleDouble did not resolve to the exact float > float signature."));
			return false;
		}
	}
	else if (NodeType == TEXT("input_key"))
	{
		if (Graph != FBlueprintEditorUtils::FindEventGraph(Blueprint))
		{
			OutResult = MakeGraphErrorResponse(TEXT("EVENT_GRAPH_REQUIRED"), TEXT("input_key nodes may only be added to the EventGraph."));
			return false;
		}
		FString KeyName;
		if (!RequireString(Input, TEXT("key"), KeyName, OutResult)) return false;
		InputKey = FKey(*KeyName);
		if (!InputKey.IsValid() || !InputKey.IsBindableInBlueprints())
		{
			OutResult = MakeGraphErrorResponse(TEXT("INPUT_KEY_NOT_FOUND"), FString::Printf(TEXT("%s is not a registered Blueprint-bindable key."), *KeyName));
			return false;
		}
	}
	else if (NodeType != TEXT("branch") && NodeType != TEXT("reroute"))
	{
		OutResult = MakeGraphErrorResponse(TEXT("UNSUPPORTED_NODE_TYPE"), TEXT("node_type must be call_function, set_variable, get_variable, float_greater_than, branch, input_key, or reroute."));
		return false;
	}

	const FScopedTransaction Transaction(NSLOCTEXT("VFXForge", "AddBlueprintK2Node", "Add Forge Blueprint K2 Node"));
	Blueprint->Modify();
	UEdGraphNode* NewNode = nullptr;
	if (Function)
	{
		FGraphNodeCreator<UK2Node_CallFunction> Creator(*Graph);
		UK2Node_CallFunction* Call = Creator.CreateNode();
		Call->SetFromFunction(Function);
		Creator.Finalize();
		Call->NodeGuid = Guid;
		NewNode = Call;
	}
	else if (NodeType == TEXT("set_variable"))
	{
		FGraphNodeCreator<UK2Node_VariableSet> Creator(*Graph);
		UK2Node_VariableSet* Set = Creator.CreateNode();
		Set->VariableReference.SetSelfMember(*VariableName);
		Creator.Finalize();
		Set->NodeGuid = Guid;
		NewNode = Set;
	}
	else if (NodeType == TEXT("get_variable"))
	{
		FGraphNodeCreator<UK2Node_VariableGet> Creator(*Graph);
		UK2Node_VariableGet* Get = Creator.CreateNode();
		Get->VariableReference.SetSelfMember(*VariableName);
		Creator.Finalize();
		Get->NodeGuid = Guid;
		NewNode = Get;
	}
	else if (NodeType == TEXT("branch"))
	{
		FGraphNodeCreator<UK2Node_IfThenElse> Creator(*Graph);
		UK2Node_IfThenElse* Branch = Creator.CreateNode();
		Creator.Finalize();
		Branch->NodeGuid = Guid;
		NewNode = Branch;
	}
	else if (NodeType == TEXT("reroute"))
	{
		FGraphNodeCreator<UK2Node_Knot> Creator(*Graph);
		UK2Node_Knot* Knot = Creator.CreateNode();
		Creator.Finalize();
		Knot->NodeGuid = Guid;
		NewNode = Knot;
	}
	else
	{
		FGraphNodeCreator<UK2Node_InputKey> Creator(*Graph);
		UK2Node_InputKey* InputKeyNode = Creator.CreateNode();
		InputKeyNode->InputKey = InputKey;
		Creator.Finalize();
		InputKeyNode->NodeGuid = Guid;
		NewNode = InputKeyNode;
	}
	if (!NewNode)
	{
		OutResult = MakeGraphErrorResponse(TEXT("NODE_CREATE_FAILED"), FString::Printf(TEXT("Could not create %s node."), *NodeType));
		return false;
	}
	MarkModified(*Blueprint);
	OutResult = MakeSuccessResponse();
	OutResult->SetStringField(TEXT("node_id"), NewNode->NodeGuid.ToString(EGuidFormats::DigitsWithHyphens));
	OutResult->SetStringField(TEXT("node_class"), NewNode->GetClass()->GetPathName());
	return true;
}

bool VFXForgeBlueprintGraphOperations::SetPinDefault(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	UBlueprint* Blueprint = ResolveEditableBlueprint(Input, false, OutResult);
	if (!Blueprint) return false;
	UEdGraph* Graph = FindGraph(*Blueprint, Input, OutResult, true);
	if (!Graph) return false;
	FString Value;
	if (!RequireString(Input, TEXT("value"), Value, OutResult)) return false;
	UEdGraphNode* Node = nullptr;
	UEdGraphPin* Pin = nullptr;
	if (!ResolveEndpointPin(*Graph, Input, Node, Pin, OutResult)) return false;
	if (Pin->Direction != EGPD_Input || Pin->LinkedTo.Num() > 0)
	{
		OutResult = MakeGraphErrorResponse(TEXT("PIN_DEFAULT_NOT_WRITABLE"), TEXT("Only unlinked input pins may receive a literal default."));
		return false;
	}
	if (Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Class)
	{
		UClass* DefaultClass = LoadClass<UObject>(nullptr, *Value);
		if (!DefaultClass)
		{
			OutResult = MakeGraphErrorResponse(TEXT("CLASS_NOT_FOUND"), FString::Printf(TEXT("Could not resolve class %s."), *Value));
			return false;
		}
		if (const UClass* RequiredClass = Cast<UClass>(Pin->PinType.PinSubCategoryObject.Get()); RequiredClass && !DefaultClass->IsChildOf(RequiredClass))
		{
			OutResult = MakeGraphErrorResponse(TEXT("CLASS_PIN_TYPE_MISMATCH"), FString::Printf(TEXT("%s is not a child of required class %s."), *DefaultClass->GetPathName(), *RequiredClass->GetPathName()));
			return false;
		}
		const FScopedTransaction Transaction(NSLOCTEXT("VFXForge", "SetBlueprintClassPinDefault", "Set Forge Blueprint Class Pin Default"));
		Blueprint->Modify();
		Graph->GetSchema()->TrySetDefaultObject(*Pin, DefaultClass);
		MarkModified(*Blueprint);
		OutResult = MakeSuccessResponse();
		OutResult->SetStringField(TEXT("default_value"), Pin->DefaultValue);
		OutResult->SetStringField(TEXT("default_object_path"), Pin->DefaultObject ? Pin->DefaultObject->GetPathName() : FString());
		return true;
	}
	const FString ValidationError = Graph->GetSchema()->IsPinDefaultValid(Pin, Value, nullptr, FText::GetEmpty());
	if (!ValidationError.IsEmpty())
	{
		OutResult = MakeGraphErrorResponse(TEXT("PIN_DEFAULT_REJECTED"), ValidationError);
		return false;
	}
	const FScopedTransaction Transaction(NSLOCTEXT("VFXForge", "SetBlueprintPinDefault", "Set Forge Blueprint Pin Default"));
	Blueprint->Modify();
	Graph->GetSchema()->TrySetDefaultValue(*Pin, Value);
	MarkModified(*Blueprint);
	OutResult = MakeSuccessResponse();
	OutResult->SetStringField(TEXT("default_value"), Pin->DefaultValue);
	OutResult->SetStringField(TEXT("default_object_path"), Pin->DefaultObject ? Pin->DefaultObject->GetPathName() : FString());
	return true;
}

bool VFXForgeBlueprintGraphOperations::ConnectPins(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	UBlueprint* Blueprint = ResolveEditableBlueprint(Input, false, OutResult);
	if (!Blueprint) return false;
	UEdGraph* Graph = FindGraph(*Blueprint, Input, OutResult, true);
	if (!Graph) return false;
	const TSharedPtr<FJsonObject> From = Endpoint(Input, TEXT("from"), OutResult);
	if (!From) return false;
	const TSharedPtr<FJsonObject> To = Endpoint(Input, TEXT("to"), OutResult);
	if (!To) return false;
	bool bAllowReplaceExisting = true;
	bool bAllowConversionNode = true;
	if (!ReadOptionalBool(Input, TEXT("allow_replace_existing"), true, bAllowReplaceExisting, OutResult)
		|| !ReadOptionalBool(Input, TEXT("allow_conversion_node"), true, bAllowConversionNode, OutResult)) return false;

	UEdGraphNode* FromNode = nullptr;
	UEdGraphPin* FromPin = nullptr;
	UEdGraphNode* ToNode = nullptr;
	UEdGraphPin* ToPin = nullptr;
	if (!ResolveEndpointPin(*Graph, From, FromNode, FromPin, OutResult)
		|| !ResolveEndpointPin(*Graph, To, ToNode, ToPin, OutResult)) return false;

	const UEdGraphSchema* Schema = Graph->GetSchema();
	const FPinConnectionResponse CanResp = Schema->CanCreateConnection(FromPin, ToPin);
	if (CanResp.Response == CONNECT_RESPONSE_DISALLOW)
	{
		OutResult = MakeGraphErrorResponse(TEXT("CONNECTION_REJECTED"), CanResp.Message.IsEmpty() ? TEXT("Schema rejected pin connection.") : CanResp.Message.ToString());
		return false;
	}
	const bool bWouldReplaceA = (CanResp.Response == CONNECT_RESPONSE_BREAK_OTHERS_A || CanResp.Response == CONNECT_RESPONSE_BREAK_OTHERS_AB) && FromPin->LinkedTo.Num() > 0;
	const bool bWouldReplaceB = (CanResp.Response == CONNECT_RESPONSE_BREAK_OTHERS_B || CanResp.Response == CONNECT_RESPONSE_BREAK_OTHERS_AB) && ToPin->LinkedTo.Num() > 0;
	const bool bWouldConvert = CanResp.Response == CONNECT_RESPONSE_MAKE_WITH_CONVERSION_NODE || CanResp.Response == CONNECT_RESPONSE_MAKE_WITH_PROMOTION;
	// UE autowire for conversion/promotion performs a second TryCreateConnection that breaks existing links on occupied input pins.
	const bool bConversionWouldReplace = bWouldConvert
		&& ((FromPin->Direction == EGPD_Input && FromPin->LinkedTo.Num() > 0)
			|| (ToPin->Direction == EGPD_Input && ToPin->LinkedTo.Num() > 0));
	if (!bAllowReplaceExisting && (bWouldReplaceA || bWouldReplaceB || bConversionWouldReplace))
	{
		OutResult = MakeGraphErrorResponse(TEXT("CONNECTION_WOULD_REPLACE"), TEXT("Connecting these pins would break existing link(s) (including via conversion autowire); set allow_replace_existing=true or disconnect first."));
		return false;
	}
	if (!bAllowConversionNode && bWouldConvert)
	{
		OutResult = MakeGraphErrorResponse(TEXT("CONNECTION_WOULD_CONVERT"), TEXT("Connecting these pins requires a conversion node or pin promotion; set allow_conversion_node=true to permit."));
		return false;
	}

	const FPinRef FromRef = FPinRef::FromPin(*FromPin);
	const FPinRef ToRef = FPinRef::FromPin(*ToPin);
	TSet<FGuid> FromLinkedBefore, ToLinkedBefore;
	for (const UEdGraphPin* Peer : FromPin->LinkedTo) if (Peer) FromLinkedBefore.Add(Peer->PinId);
	for (const UEdGraphPin* Peer : ToPin->LinkedTo) if (Peer) ToLinkedBefore.Add(Peer->PinId);
	TSet<UEdGraphNode*> NodesBefore(Graph->Nodes);

	const FScopedTransaction Transaction(NSLOCTEXT("VFXForge", "ConnectBlueprintPins", "Connect Forge Blueprint Pins"));
	Blueprint->Modify();
	if (!Schema->TryCreateConnection(FromPin, ToPin))
	{
		OutResult = MakeGraphErrorResponse(TEXT("CONNECTION_REJECTED"), TEXT("Could not connect requested Blueprint pins."));
		return false;
	}
	int32 ActualReplacedLinks = 0;
	bool bFromReconstructed = false, bToReconstructed = false;
	bool bEndpointUnresolved = false;
	if (UEdGraphPin* LiveFrom = ResolveLivePinRef(*Graph, FromRef, &bFromReconstructed))
	{
		TSet<FGuid> NowLinked;
		for (const UEdGraphPin* Peer : LiveFrom->LinkedTo) if (Peer) NowLinked.Add(Peer->PinId);
		for (const FGuid& OldPeer : FromLinkedBefore) if (!NowLinked.Contains(OldPeer)) ++ActualReplacedLinks;
	}
	else
	{
		// Fail-closed: if the endpoint pin vanished after callback, never silently report 0 replaced links.
		ActualReplacedLinks += FromLinkedBefore.Num();
		bEndpointUnresolved = true;
	}
	if (UEdGraphPin* LiveTo = ResolveLivePinRef(*Graph, ToRef, &bToReconstructed))
	{
		TSet<FGuid> NowLinked;
		for (const UEdGraphPin* Peer : LiveTo->LinkedTo) if (Peer) NowLinked.Add(Peer->PinId);
		for (const FGuid& OldPeer : ToLinkedBefore) if (!NowLinked.Contains(OldPeer)) ++ActualReplacedLinks;
	}
	else
	{
		ActualReplacedLinks += ToLinkedBefore.Num();
		bEndpointUnresolved = true;
	}
	TArray<TSharedPtr<FJsonValue>> CreatedConversionNodeIds;
	for (UEdGraphNode* Node : Graph->Nodes)
	{
		if (Node && !NodesBefore.Contains(Node))
		{
			CreatedConversionNodeIds.Add(MakeShared<FJsonValueString>(Node->NodeGuid.ToString(EGuidFormats::DigitsWithHyphens)));
		}
	}
	MarkModified(*Blueprint);
	OutResult = MakeSuccessResponse();
	OutResult->SetNumberField(TEXT("replaced_link_count"), ActualReplacedLinks);
	OutResult->SetBoolField(TEXT("endpoint_pin_reconstructed"), bFromReconstructed || bToReconstructed || bEndpointUnresolved);
	OutResult->SetArrayField(TEXT("created_conversion_node_ids"), CreatedConversionNodeIds);
	return true;
}

bool VFXForgeBlueprintGraphOperations::DisconnectPins(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	UBlueprint* Blueprint = ResolveEditableBlueprint(Input, false, OutResult);
	if (!Blueprint) return false;
	UEdGraph* Graph = FindGraph(*Blueprint, Input, OutResult, true);
	if (!Graph) return false;
	const TSharedPtr<FJsonObject> From = Endpoint(Input, TEXT("from"), OutResult);
	if (!From) return false;
	UEdGraphNode* FromNode = nullptr;
	UEdGraphPin* FromPin = nullptr;
	if (!ResolveEndpointPin(*Graph, From, FromNode, FromPin, OutResult)) return false;

	const bool bHasTo = Input->HasField(TEXT("to"));
	if (bHasTo)
	{
		const TSharedPtr<FJsonObject> To = Endpoint(Input, TEXT("to"), OutResult);
		if (!To) return false;
		UEdGraphNode* ToNode = nullptr;
		UEdGraphPin* ToPin = nullptr;
		if (!ResolveEndpointPin(*Graph, To, ToNode, ToPin, OutResult)) return false;
		if (!FromPin->LinkedTo.Contains(ToPin))
		{
			OutResult = MakeGraphErrorResponse(
				TEXT("LINK_NOT_FOUND"),
				FString::Printf(TEXT("No wire connects %s.%s and %s.%s."), *FromNode->NodeGuid.ToString(EGuidFormats::DigitsWithHyphens), *FromPin->PinName.ToString(), *ToNode->NodeGuid.ToString(EGuidFormats::DigitsWithHyphens), *ToPin->PinName.ToString()));
			return false;
		}
		UEdGraphPin* SourcePin = FromPin->Direction == EGPD_Output ? FromPin : ToPin;
		UEdGraphPin* TargetPin = SourcePin == FromPin ? ToPin : FromPin;
		const FScopedTransaction Transaction(NSLOCTEXT("VFXForge", "DisconnectBlueprintPinLink", "Disconnect Forge Blueprint Pin Link"));
		Blueprint->Modify();
		FromNode->Modify();
		ToNode->Modify();
		Graph->GetSchema()->BreakSinglePinLink(SourcePin, TargetPin);
		Graph->NotifyGraphChanged();
		MarkModified(*Blueprint);
		OutResult = MakeSuccessResponse();
		OutResult->SetStringField(TEXT("asset_path"), Blueprint->GetPathName());
		OutResult->SetStringField(TEXT("graph_name"), Graph->GetName());
		OutResult->SetStringField(TEXT("graph_path"), Graph->GetPathName());
		OutResult->SetNumberField(TEXT("disconnected_count"), 1);
		return true;
	}

	const int32 PreviousLinkCount = FromPin->LinkedTo.Num();
	if (PreviousLinkCount > 0)
	{
		const FScopedTransaction Transaction(NSLOCTEXT("VFXForge", "DisconnectBlueprintPinAll", "Disconnect All Forge Blueprint Pin Links"));
		Blueprint->Modify();
		FromNode->Modify();
		for (UEdGraphPin* Peer : FromPin->LinkedTo)
		{
			if (Peer && Peer->GetOwningNode()) Peer->GetOwningNode()->Modify();
		}
		Graph->GetSchema()->BreakPinLinks(*FromPin, true);
		Graph->NotifyGraphChanged();
		MarkModified(*Blueprint);
	}
	OutResult = MakeSuccessResponse();
	OutResult->SetStringField(TEXT("asset_path"), Blueprint->GetPathName());
	OutResult->SetStringField(TEXT("graph_name"), Graph->GetName());
	OutResult->SetStringField(TEXT("graph_path"), Graph->GetPathName());
	OutResult->SetNumberField(TEXT("disconnected_count"), PreviousLinkCount);
	return true;
}

bool VFXForgeBlueprintGraphOperations::AddRerouteNode(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	UBlueprint* Blueprint = ResolveEditableBlueprint(Input, false, OutResult);
	if (!Blueprint) return false;
	UEdGraph* Graph = FindGraph(*Blueprint, Input, OutResult, true);
	if (!Graph) return false;

	FGuid Guid;
	FString RequestedNodeId;
	if (Input->HasField(TEXT("node_id")))
	{
		if (!RequireString(Input, TEXT("node_id"), RequestedNodeId, OutResult) || !ParseNodeGuid(RequestedNodeId, Guid))
		{
			OutResult = MakeGraphErrorResponse(TEXT("INVALID_NODE_ID"), TEXT("node_id must be a valid non-zero GUID."));
			return false;
		}
		for (UEdGraphNode* Existing : Graph->Nodes)
		{
			if (Existing && Existing->NodeGuid == Guid)
			{
				OutResult = MakeGraphErrorResponse(TEXT("DUPLICATE_NODE_ID"), FString::Printf(TEXT("node_id %s already exists in graph %s."), *RequestedNodeId, *Graph->GetName()));
				return false;
			}
		}
	}
	else
	{
		Guid = FGuid::NewGuid();
	}

	const bool bHasX = Input->HasField(TEXT("x"));
	const bool bHasY = Input->HasField(TEXT("y"));
	int32 PosX = 0;
	int32 PosY = 0;
	if (bHasX && !Input->HasTypedField<EJson::Number>(TEXT("x")))
	{
		OutResult = MakeGraphErrorResponse(TEXT("INVALID_ARGUMENT"), TEXT("x must be an integer."));
		return false;
	}
	if (bHasY && !Input->HasTypedField<EJson::Number>(TEXT("y")))
	{
		OutResult = MakeGraphErrorResponse(TEXT("INVALID_ARGUMENT"), TEXT("y must be an integer."));
		return false;
	}
	if (!ReadOptionalInteger(Input, TEXT("x"), 0, PosX, OutResult) || !ReadOptionalInteger(Input, TEXT("y"), 0, PosY, OutResult)) return false;
	if (PosX < -1000000 || PosX > 1000000 || PosY < -1000000 || PosY > 1000000)
	{
		OutResult = MakeGraphErrorResponse(TEXT("INVALID_ARGUMENT"), TEXT("x and y must be between -1000000 and 1000000."));
		return false;
	}

	FString Comment;
	if (Input->HasField(TEXT("comment")))
	{
		if (!Input->HasTypedField<EJson::String>(TEXT("comment")) || !Input->TryGetStringField(TEXT("comment"), Comment))
		{
			OutResult = MakeGraphErrorResponse(TEXT("INVALID_ARGUMENT"), TEXT("comment must be a string."));
			return false;
		}
	}

	const bool bHasFrom = Input->HasField(TEXT("from"));
	const bool bHasTo = Input->HasField(TEXT("to"));
	if (bHasFrom != bHasTo)
	{
		OutResult = MakeGraphErrorResponse(TEXT("INVALID_ARGUMENT"), TEXT("Supply both 'from' and 'to' to splice onto an existing wire, or omit both to create a standalone Reroute node."));
		return false;
	}

	UEdGraphNode* SourceNode = nullptr;
	UEdGraphNode* TargetNode = nullptr;
	UEdGraphPin* SourcePin = nullptr;
	UEdGraphPin* TargetPin = nullptr;
	if (bHasFrom)
	{
		const TSharedPtr<FJsonObject> From = Endpoint(Input, TEXT("from"), OutResult);
		if (!From) return false;
		const TSharedPtr<FJsonObject> To = Endpoint(Input, TEXT("to"), OutResult);
		if (!To) return false;
		UEdGraphNode* FromNode = nullptr;
		UEdGraphPin* FromPin = nullptr;
		UEdGraphNode* ToNode = nullptr;
		UEdGraphPin* ToPin = nullptr;
		if (!ResolveEndpointPin(*Graph, From, FromNode, FromPin, OutResult)
			|| !ResolveEndpointPin(*Graph, To, ToNode, ToPin, OutResult)) return false;
		if (FromPin->bOrphanedPin || ToPin->bOrphanedPin)
		{
			OutResult = MakeGraphErrorResponse(TEXT("ORPHANED_PIN_UNSUPPORTED"), TEXT("Cannot splice a Reroute node onto an orphaned pin. Disconnect the stale link instead."));
			return false;
		}
		if (!FromPin->LinkedTo.Contains(ToPin))
		{
			OutResult = MakeGraphErrorResponse(
				TEXT("LINK_NOT_FOUND"),
				FString::Printf(TEXT("No wire connects %s.%s and %s.%s to splice a Reroute node onto."), *FromNode->NodeGuid.ToString(EGuidFormats::DigitsWithHyphens), *FromPin->PinName.ToString(), *ToNode->NodeGuid.ToString(EGuidFormats::DigitsWithHyphens), *ToPin->PinName.ToString()));
			return false;
		}
		if (FromPin->Direction == EGPD_Output && ToPin->Direction == EGPD_Input)
		{
			SourceNode = FromNode; SourcePin = FromPin;
			TargetNode = ToNode; TargetPin = ToPin;
		}
		else if (FromPin->Direction == EGPD_Input && ToPin->Direction == EGPD_Output)
		{
			SourceNode = ToNode; SourcePin = ToPin;
			TargetNode = FromNode; TargetPin = FromPin;
		}
		else
		{
			OutResult = MakeGraphErrorResponse(TEXT("INVALID_LINK_DIRECTION"), TEXT("Splice endpoints must be one output pin and one input pin."));
			return false;
		}
		if (!bHasX) PosX = (SourceNode->NodePosX + TargetNode->NodePosX) / 2;
		if (!bHasY) PosY = (SourceNode->NodePosY + TargetNode->NodePosY) / 2;
	}

	const FScopedTransaction Transaction(NSLOCTEXT("VFXForge", "AddBlueprintRerouteNode", "Add Forge Blueprint Reroute Node"));
	Blueprint->Modify();
	if (SourceNode) SourceNode->Modify();
	if (TargetNode) TargetNode->Modify();

	FGraphNodeCreator<UK2Node_Knot> Creator(*Graph);
	UK2Node_Knot* Knot = Creator.CreateNode();
	if (!Knot)
	{
		OutResult = MakeGraphErrorResponse(TEXT("NODE_CREATE_FAILED"), TEXT("Could not create UK2Node_Knot reroute node."));
		return false;
	}
	Knot->NodePosX = PosX;
	Knot->NodePosY = PosY;
	if (!Comment.IsEmpty())
	{
		Knot->NodeComment = Comment;
		Knot->bCommentBubbleVisible = true;
	}
	Creator.Finalize();
	Knot->NodeGuid = Guid;

	if (SourcePin && TargetPin)
	{
		// Snapshot pin identities BEFORE PostReconstructNode() so we never dereference potentially reconstructed raw pointers.
		const FPinRef SrcRef = FPinRef::FromPin(*SourcePin);
		const FPinRef DstRef = FPinRef::FromPin(*TargetPin);

		// Match UE's native UEdGraphSchema_K2::OnPinConnectionDoubleCicked splice:
		// move connections directly and only notify the Knot so wildcard/Select/PromotableOperator
		// endpoints never reconstruct or destroy SourcePin/TargetPin mid-splice.
		SourcePin->BreakLinkTo(TargetPin);
		SourcePin->MakeLinkTo(Knot->GetInputPin());
		TargetPin->MakeLinkTo(Knot->GetOutputPin());
		Knot->PostReconstructNode();

		UEdGraphPin* LiveSrc = ResolveLivePinRef(*Graph, SrcRef);
		UEdGraphPin* LiveDst = ResolveLivePinRef(*Graph, DstRef);
		UEdGraphPin* KnotIn = Knot->GetInputPin();
		UEdGraphPin* KnotOut = Knot->GetOutputPin();
		const bool bTopologyValid = LiveSrc && LiveDst && KnotIn && KnotOut
			&& !LiveSrc->LinkedTo.Contains(LiveDst)
			&& LiveSrc->LinkedTo.Contains(KnotIn)
			&& KnotOut->LinkedTo.Contains(LiveDst);
		if (!bTopologyValid)
		{
			if (KnotIn && LiveSrc) KnotIn->BreakLinkTo(LiveSrc);
			if (KnotOut && LiveDst) KnotOut->BreakLinkTo(LiveDst);
			FBlueprintEditorUtils::RemoveNode(Blueprint, Knot, /*bDontRecompile=*/true);
			LiveSrc = ResolveLivePinRef(*Graph, SrcRef);
			LiveDst = ResolveLivePinRef(*Graph, DstRef);
			bool bRestored = false;
			if (LiveSrc && LiveDst && Graph->GetSchema()->CanCreateConnection(LiveSrc, LiveDst).Response != CONNECT_RESPONSE_DISALLOW)
			{
				LiveSrc->MakeLinkTo(LiveDst);
				bRestored = LiveSrc->LinkedTo.Contains(LiveDst);
			}
			Graph->NotifyGraphChanged();
			OutResult = MakeGraphErrorResponse(
				TEXT("REROUTE_SPLICE_FAILED"),
				bRestored
					? TEXT("Post-splice topology verification failed; original wire was verified restored.")
					: TEXT("Post-splice topology verification failed and original wire could not be restored automatically."));
			OutResult->SetBoolField(TEXT("original_wire_restored"), bRestored);
			return false;
		}
	}

	Graph->NotifyGraphChanged();
	MarkModified(*Blueprint);
	OutResult = MakeSuccessResponse();
	OutResult->SetStringField(TEXT("asset_path"), Blueprint->GetPathName());
	OutResult->SetStringField(TEXT("graph_name"), Graph->GetName());
	OutResult->SetStringField(TEXT("graph_path"), Graph->GetPathName());
	OutResult->SetStringField(TEXT("node_id"), Knot->NodeGuid.ToString(EGuidFormats::DigitsWithHyphens));
	OutResult->SetStringField(TEXT("node_class"), Knot->GetClass()->GetPathName());
	OutResult->SetStringField(TEXT("input_pin_name"), Knot->GetInputPin()->PinName.ToString());
	OutResult->SetStringField(TEXT("output_pin_name"), Knot->GetOutputPin()->PinName.ToString());
	OutResult->SetStringField(TEXT("pin_category"), Knot->GetInputPin()->PinType.PinCategory.ToString());
	OutResult->SetNumberField(TEXT("x"), Knot->NodePosX);
	OutResult->SetNumberField(TEXT("y"), Knot->NodePosY);
	OutResult->SetBoolField(TEXT("spliced"), SourcePin != nullptr);
	return true;
}

bool VFXForgeBlueprintGraphOperations::RemoveRerouteAndReconnect(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	UBlueprint* Blueprint = ResolveEditableBlueprint(Input, false, OutResult);
	if (!Blueprint) return false;
	UEdGraph* Graph = FindGraph(*Blueprint, Input, OutResult, true);
	if (!Graph) return false;
	FString NodeId;
	if (!RequireString(Input, TEXT("node_id"), NodeId, OutResult)) return false;
	UEdGraphNode* Node = FindNode(*Graph, NodeId, OutResult);
	if (!Node) return false;
	UK2Node_Knot* Knot = Cast<UK2Node_Knot>(Node);
	if (!Knot)
	{
		OutResult = MakeGraphErrorResponse(TEXT("NODE_NOT_REROUTE"), TEXT("Target node is not a UK2Node_Knot reroute node."));
		return false;
	}

	UEdGraphPin* InPin = Knot->GetInputPin();
	UEdGraphPin* OutPin = Knot->GetOutputPin();
	TArray<UEdGraphPin*> Sources = InPin ? InPin->LinkedTo : TArray<UEdGraphPin*>();
	TArray<UEdGraphPin*> Targets = OutPin ? OutPin->LinkedTo : TArray<UEdGraphPin*>();
	for (UEdGraphPin* Pin : Sources)
	{
		if (Pin && Pin->bOrphanedPin)
		{
			OutResult = MakeGraphErrorResponse(TEXT("ORPHANED_PIN_UNSUPPORTED"), TEXT("Upstream source pin is orphaned; disconnect it explicitly before removing this reroute."));
			return false;
		}
	}
	for (UEdGraphPin* Pin : Targets)
	{
		if (Pin && Pin->bOrphanedPin)
		{
			OutResult = MakeGraphErrorResponse(TEXT("ORPHANED_PIN_UNSUPPORTED"), TEXT("Downstream target pin is orphaned; disconnect it explicitly before removing this reroute."));
			return false;
		}
	}
	// Preflight EVERY (Src, Dst) pair through the K2 schema before mutating the graph.
	const UEdGraphSchema* Schema = Graph->GetSchema();
	if (InPin && InPin->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec && Sources.Num() > 0 && Targets.Num() > 1)
	{
		OutResult = MakeGraphErrorResponse(TEXT("AMBIGUOUS_EXEC_RECONNECT"), TEXT("Cannot reconnect an exec reroute with multiple outgoing targets directly."));
		return false;
	}
	for (UEdGraphPin* Src : Sources)
	{
		if (!Src || !Src->GetOwningNode()) continue;
		for (UEdGraphPin* Dst : Targets)
		{
			if (!Dst || !Dst->GetOwningNode()) continue;
			if (Src->GetOwningNode() == Dst->GetOwningNode())
			{
				OutResult = MakeGraphErrorResponse(TEXT("SELF_LOOP_UNSUPPORTED"), TEXT("Removing this reroute would connect two pins on the same node, which K2 forbids."));
				return false;
			}
			if (Sources.Num() > 1 && Dst->PinType.PinCategory != UEdGraphSchema_K2::PC_Exec)
			{
				OutResult = MakeGraphErrorResponse(TEXT("MULTI_SOURCE_DATA_RECONNECT_UNSUPPORTED"), TEXT("Cannot reconnect multiple upstream data sources into one data input pin."));
				return false;
			}
			const FPinConnectionResponse Resp = Schema->CanCreateConnection(Src, Dst);
			if (Resp.Response == CONNECT_RESPONSE_DISALLOW)
			{
				OutResult = MakeGraphErrorResponse(TEXT("RECONNECT_DISALLOWED"), Resp.Message.IsEmpty() ? TEXT("K2 schema disallows direct reconnection between upstream and downstream pins.") : Resp.Message.ToString());
				return false;
			}
			if (Resp.Response == CONNECT_RESPONSE_MAKE_WITH_CONVERSION_NODE || Resp.Response == CONNECT_RESPONSE_MAKE_WITH_PROMOTION)
			{
				OutResult = MakeGraphErrorResponse(TEXT("RECONNECT_CONVERSION_UNSUPPORTED"), TEXT("Direct reconnection requires a conversion node or pin promotion; rewire explicitly instead."));
				return false;
			}
			if (Resp.Response == CONNECT_RESPONSE_BREAK_OTHERS_A || Resp.Response == CONNECT_RESPONSE_BREAK_OTHERS_AB)
			{
				for (const UEdGraphPin* Peer : Src->LinkedTo)
				{
					if (Peer && Peer != InPin)
					{
						OutResult = MakeGraphErrorResponse(TEXT("RECONNECT_WOULD_REPLACE"), TEXT("Direct reconnection would break an unrelated existing link on the upstream source pin."));
						return false;
					}
				}
			}
			if (Resp.Response == CONNECT_RESPONSE_BREAK_OTHERS_B || Resp.Response == CONNECT_RESPONSE_BREAK_OTHERS_AB)
			{
				for (const UEdGraphPin* Peer : Dst->LinkedTo)
				{
					if (Peer && Peer != OutPin)
					{
						OutResult = MakeGraphErrorResponse(TEXT("RECONNECT_WOULD_REPLACE"), TEXT("Direct reconnection would break an unrelated existing link on the downstream target pin."));
						return false;
					}
				}
			}
		}
	}

	TArray<FPinRef> SourceRefs, TargetRefs;
	for (UEdGraphPin* Src : Sources) if (Src && Src->GetOwningNode()) SourceRefs.Add(FPinRef::FromPin(*Src));
	for (UEdGraphPin* Dst : Targets) if (Dst && Dst->GetOwningNode()) TargetRefs.Add(FPinRef::FromPin(*Dst));

	const FScopedTransaction Transaction(NSLOCTEXT("VFXForge", "RemoveBlueprintReroute", "Remove Forge Blueprint Reroute"));
	Blueprint->Modify();
	Knot->Modify();
	for (UEdGraphPin* Src : Sources) if (Src && Src->GetOwningNode()) Src->GetOwningNode()->Modify();
	for (UEdGraphPin* Dst : Targets) if (Dst && Dst->GetOwningNode()) Dst->GetOwningNode()->Modify();

	int32 ReconnectedCount = 0;
	// Track ONLY newly added direct pairs so rollback never breaks pre-existing direct wires.
	TArray<TPair<FPinRef, FPinRef>> NewlyLinkedPairs;
	// Detach knot silently first and wire direct Src->Dst links BEFORE notifying owner nodes,
	// so wildcard-sensitive nodes (e.g. UK2Node_Select) never drop to 0 links and destroy pins mid-reconnect.
	// Keep Knot alive until post-notify topology verification passes so rollback can preserve it cleanly.
	for (UEdGraphPin* Src : Sources)
	{
		if (InPin && Src) InPin->BreakLinkTo(Src);
	}
	for (UEdGraphPin* Dst : Targets)
	{
		if (OutPin && Dst) OutPin->BreakLinkTo(Dst);
	}
	for (UEdGraphPin* Src : Sources)
	{
		if (!Src) continue;
		const FPinRef SRef = FPinRef::FromPin(*Src);
		for (UEdGraphPin* Dst : Targets)
		{
			if (!Dst || Src->LinkedTo.Contains(Dst)) continue;
			Src->MakeLinkTo(Dst);
			NewlyLinkedPairs.Add({ SRef, FPinRef::FromPin(*Dst) });
			++ReconnectedCount;
		}
	}

	// Re-resolve every pin by GUID (with unique name+direction fallback if reconstructed) before invoking callbacks.
	TSet<FGuid> NotifiedOwnerGuids;
	auto NotifyPinRef = [&](const FPinRef& Ref)
	{
		if (UEdGraphPin* LivePin = ResolveLivePinRef(*Graph, Ref))
		{
			if (UEdGraphNode* Owner = LivePin->GetOwningNode())
			{
				Owner->PinConnectionListChanged(LivePin);
				NotifiedOwnerGuids.Add(Owner->NodeGuid);
			}
		}
	};
	for (const FPinRef& Ref : SourceRefs) NotifyPinRef(Ref);
	for (const FPinRef& Ref : TargetRefs) NotifyPinRef(Ref);
	for (const FGuid& OwnerGuid : NotifiedOwnerGuids)
	{
		for (UEdGraphNode* Candidate : Graph->Nodes)
		{
			if (Candidate && Candidate->NodeGuid == OwnerGuid)
			{
				Candidate->NodeConnectionListChanged();
				break;
			}
		}
	}

	// Verify every expected direct Src -> Dst wire survived callbacks before removing Knot.
	bool bTopologyValid = true;
	for (const FPinRef& SRef : SourceRefs)
	{
		for (const FPinRef& TRef : TargetRefs)
		{
			UEdGraphPin* LiveSrc = ResolveLivePinRef(*Graph, SRef);
			UEdGraphPin* LiveDst = ResolveLivePinRef(*Graph, TRef);
			if (!LiveSrc || !LiveDst || !LiveSrc->LinkedTo.Contains(LiveDst))
			{
				bTopologyValid = false;
				break;
			}
		}
		if (!bTopologyValid) break;
	}
	if (!bTopologyValid)
	{
		// Roll back ONLY newly created direct wires (never touching pre-existing wires), then re-attach Knot
		// using ResolveLivePinRef so callback-reconstructed pins with fresh PinIds are still re-linked safely.
		for (const TPair<FPinRef, FPinRef>& Pair : NewlyLinkedPairs)
		{
			UEdGraphPin* LiveSrc = ResolveLivePinRef(*Graph, Pair.Key);
			UEdGraphPin* LiveDst = ResolveLivePinRef(*Graph, Pair.Value);
			if (LiveSrc && LiveDst) LiveSrc->BreakLinkTo(LiveDst);
		}
		UEdGraphPin* KnotIn = Knot->GetInputPin();
		UEdGraphPin* KnotOut = Knot->GetOutputPin();
		for (const FPinRef& SRef : SourceRefs)
		{
			if (UEdGraphPin* LiveSrc = ResolveLivePinRef(*Graph, SRef); LiveSrc && KnotIn
				&& Schema->CanCreateConnection(LiveSrc, KnotIn).Response != CONNECT_RESPONSE_DISALLOW)
			{
				LiveSrc->MakeLinkTo(KnotIn);
			}
		}
		for (const FPinRef& TRef : TargetRefs)
		{
			if (UEdGraphPin* LiveDst = ResolveLivePinRef(*Graph, TRef); LiveDst && KnotOut
				&& Schema->CanCreateConnection(KnotOut, LiveDst).Response != CONNECT_RESPONSE_DISALLOW)
			{
				KnotOut->MakeLinkTo(LiveDst);
			}
		}
		Knot->PostReconstructNode();
		KnotIn = Knot->GetInputPin();
		KnotOut = Knot->GetOutputPin();
		bool bRestored = true;
		for (const FPinRef& SRef : SourceRefs)
		{
			UEdGraphPin* LiveSrc = ResolveLivePinRef(*Graph, SRef);
			if (!LiveSrc || !KnotIn || !LiveSrc->LinkedTo.Contains(KnotIn)) bRestored = false;
		}
		for (const FPinRef& TRef : TargetRefs)
		{
			UEdGraphPin* LiveDst = ResolveLivePinRef(*Graph, TRef);
			if (!LiveDst || !KnotOut || !KnotOut->LinkedTo.Contains(LiveDst)) bRestored = false;
		}
		Graph->NotifyGraphChanged();
		OutResult = MakeGraphErrorResponse(TEXT("REROUTE_RECONNECT_FAILED"), TEXT("Post-reconnect topology verification failed; Knot was kept."));
		OutResult->SetBoolField(TEXT("original_wire_restored"), bRestored);
		return false;
	}

	FBlueprintEditorUtils::RemoveNode(Blueprint, Knot, /*bDontRecompile=*/true);
	Graph->NotifyGraphChanged();
	MarkModified(*Blueprint);

	OutResult = MakeSuccessResponse();
	OutResult->SetStringField(TEXT("asset_path"), Blueprint->GetPathName());
	OutResult->SetStringField(TEXT("graph_name"), Graph->GetName());
	OutResult->SetStringField(TEXT("graph_path"), Graph->GetPathName());
	OutResult->SetStringField(TEXT("removed_node_id"), NodeId);
	OutResult->SetNumberField(TEXT("reconnected_count"), ReconnectedCount);
	return true;
}

bool VFXForgeBlueprintGraphOperations::DeleteUnlinkedNode(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	UBlueprint* Blueprint = ResolveEditableBlueprint(Input, false, OutResult);
	if (!Blueprint) return false;
	UEdGraph* Graph = FindGraph(*Blueprint, Input, OutResult, true);
	if (!Graph) return false;
	FString NodeId;
	if (!RequireString(Input, TEXT("node_id"), NodeId, OutResult)) return false;
	UEdGraphNode* Node = FindNode(*Graph, NodeId, OutResult);
	if (!Node) return false;
	if (Node->IsA<UK2Node_FunctionEntry>()
		|| Node->IsA<UK2Node_FunctionResult>()
		|| Node->IsA<UK2Node_Event>()
		|| Node->IsA<UK2Node_Timeline>()
		|| Node->IsA<UK2Node_Tunnel>()
		|| Node->IsA<UK2Node_AddComponent>()
		|| !Node->CanUserDeleteNode())
	{
		OutResult = MakeGraphErrorResponse(TEXT("NODE_DELETE_FORBIDDEN"), TEXT("Structural, event, timeline, tunnel/composite, component-template, or engine-protected nodes cannot be auto-deleted."));
		return false;
	}
	for (const UEdGraphPin* Pin : Node->Pins)
	{
		if (Pin && Pin->LinkedTo.Num() > 0)
		{
			OutResult = MakeGraphErrorResponse(TEXT("NODE_STILL_LINKED"), TEXT("Refusing to delete a node that still has active wires. Disconnect all pins first."));
			return false;
		}
	}

	const FString DeletedClass = Node->GetClass()->GetPathName();
	const FScopedTransaction Transaction(NSLOCTEXT("VFXForge", "DeleteBlueprintUnlinkedNode", "Delete Unlinked Forge Blueprint Node"));
	Blueprint->Modify();
	Node->Modify();
	FBlueprintEditorUtils::RemoveNode(Blueprint, Node, /*bDontRecompile=*/true);
	Graph->NotifyGraphChanged();
	MarkModified(*Blueprint);

	OutResult = MakeSuccessResponse();
	OutResult->SetStringField(TEXT("asset_path"), Blueprint->GetPathName());
	OutResult->SetStringField(TEXT("graph_name"), Graph->GetName());
	OutResult->SetStringField(TEXT("graph_path"), Graph->GetPathName());
	OutResult->SetStringField(TEXT("deleted_node_id"), NodeId);
	OutResult->SetStringField(TEXT("deleted_node_class"), DeletedClass);
	return true;
}

bool VFXForgeBlueprintGraphOperations::UpsertCommentBox(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	UBlueprint* Blueprint = ResolveEditableBlueprint(Input, false, OutResult);
	if (!Blueprint) return false;
	UEdGraph* Graph = FindGraph(*Blueprint, Input, OutResult, true);
	if (!Graph) return false;

	UEdGraphNode_Comment* ExistingComment = nullptr;
	FGuid RequestedGuid;
	if (Input->HasField(TEXT("node_id")))
	{
		FString NodeId;
		if (!RequireString(Input, TEXT("node_id"), NodeId, OutResult) || !ParseNodeGuid(NodeId, RequestedGuid))
		{
			OutResult = MakeGraphErrorResponse(TEXT("INVALID_NODE_ID"), TEXT("node_id must be a valid non-zero GUID."));
			return false;
		}
		for (UEdGraphNode* Candidate : Graph->Nodes)
		{
			if (Candidate && Candidate->NodeGuid == RequestedGuid)
			{
				ExistingComment = Cast<UEdGraphNode_Comment>(Candidate);
				if (!ExistingComment)
				{
					OutResult = MakeGraphErrorResponse(TEXT("NODE_NOT_COMMENT"), TEXT("Existing node_id is not a UEdGraphNode_Comment."));
					return false;
				}
				break;
			}
		}
	}
	else
	{
		RequestedGuid = FGuid::NewGuid();
	}

	FString CommentText;
	const bool bHasComment = Input->HasField(TEXT("comment"));
	if (bHasComment)
	{
		if (!Input->HasTypedField<EJson::String>(TEXT("comment")) || !Input->TryGetStringField(TEXT("comment"), CommentText))
		{
			OutResult = MakeGraphErrorResponse(TEXT("INVALID_ARGUMENT"), TEXT("comment must be a string."));
			return false;
		}
	}
	else if (!ExistingComment)
	{
		OutResult = MakeGraphErrorResponse(TEXT("INVALID_ARGUMENT"), TEXT("comment is required when creating a new Comment Box."));
		return false;
	}

	int64 PosX64 = ExistingComment ? static_cast<int64>(ExistingComment->NodePosX) : 0;
	int64 PosY64 = ExistingComment ? static_cast<int64>(ExistingComment->NodePosY) : 0;
	int64 Width64 = ExistingComment ? static_cast<int64>(ExistingComment->NodeWidth) : 400;
	int64 Height64 = ExistingComment ? static_cast<int64>(ExistingComment->NodeHeight) : 240;
	int32 FontSize = ExistingComment ? ExistingComment->FontSize : 18;
	int32 Padding = 48;

	if (!ReadOptionalInteger(Input, TEXT("padding"), 48, Padding, OutResult) || Padding < 0 || Padding > 400)
	{
		if (!OutResult.IsValid()) OutResult = MakeGraphErrorResponse(TEXT("INVALID_ARGUMENT"), TEXT("padding must be an integer between 0 and 400."));
		return false;
	}

	const bool bHasWrap = Input->HasField(TEXT("wrap_node_ids"));
	if (bHasWrap)
	{
		const TArray<TSharedPtr<FJsonValue>>* WrapIds = nullptr;
		if (!Input->TryGetArrayField(TEXT("wrap_node_ids"), WrapIds) || !WrapIds || WrapIds->IsEmpty() || WrapIds->Num() > 256)
		{
			OutResult = MakeGraphErrorResponse(TEXT("INVALID_ARGUMENT"), TEXT("wrap_node_ids must be a non-empty array of up to 256 node GUIDs."));
			return false;
		}
		int64 MinX64 = MAX_int64, MinY64 = MAX_int64, MaxX64 = MIN_int64, MaxY64 = MIN_int64;
		for (const TSharedPtr<FJsonValue>& IdVal : *WrapIds)
		{
			FString IdStr;
			if (!IdVal.IsValid() || !IdVal->TryGetString(IdStr))
			{
				OutResult = MakeGraphErrorResponse(TEXT("INVALID_ARGUMENT"), TEXT("Each entry in wrap_node_ids must be a GUID string."));
				return false;
			}
			UEdGraphNode* Target = FindNode(*Graph, IdStr, OutResult);
			if (!Target) return false;
			const int64 NodeW = Target->IsA<UK2Node_Knot>() ? 48 : FMath::Max<int64>(Target->NodeWidth, 260);
			const int64 NodeH = Target->IsA<UK2Node_Knot>() ? 32 : FMath::Max<int64>(Target->NodeHeight, 120);
			const int64 NX = static_cast<int64>(Target->NodePosX);
			const int64 NY = static_cast<int64>(Target->NodePosY);
			MinX64 = FMath::Min(MinX64, NX);
			MinY64 = FMath::Min(MinY64, NY);
			MaxX64 = FMath::Max(MaxX64, NX + NodeW);
			MaxY64 = FMath::Max(MaxY64, NY + NodeH);
		}
		const int64 HeaderPadding = 44;
		const int64 Pad64 = static_cast<int64>(Padding);
		PosX64 = MinX64 - Pad64;
		PosY64 = MinY64 - Pad64 - HeaderPadding;
		Width64 = (MaxX64 - MinX64) + Pad64 * 2;
		Height64 = (MaxY64 - MinY64) + Pad64 * 2 + HeaderPadding;
	}

	int32 OverrideX = 0, OverrideY = 0, OverrideW = 0, OverrideH = 0;
	if (Input->HasField(TEXT("x")))
	{
		if (!ReadOptionalInteger(Input, TEXT("x"), 0, OverrideX, OutResult)) return false;
		PosX64 = OverrideX;
	}
	if (Input->HasField(TEXT("y")))
	{
		if (!ReadOptionalInteger(Input, TEXT("y"), 0, OverrideY, OutResult)) return false;
		PosY64 = OverrideY;
	}
	if (Input->HasField(TEXT("width")))
	{
		if (!ReadOptionalInteger(Input, TEXT("width"), 0, OverrideW, OutResult)) return false;
		Width64 = OverrideW;
	}
	if (Input->HasField(TEXT("height")))
	{
		if (!ReadOptionalInteger(Input, TEXT("height"), 0, OverrideH, OutResult)) return false;
		Height64 = OverrideH;
	}
	if (!ReadOptionalInteger(Input, TEXT("font_size"), FontSize, FontSize, OutResult)) return false;

	if (PosX64 < -1000000 || PosX64 > 1000000 || PosY64 < -1000000 || PosY64 > 1000000
		|| Width64 < 64 || Width64 > 20000 || Height64 < 64 || Height64 > 20000
		|| FontSize < 8 || FontSize > 72)
	{
		OutResult = MakeGraphErrorResponse(TEXT("INVALID_ARGUMENT"), TEXT("Comment Box geometry or font_size out of valid range."));
		return false;
	}
	const int32 PosX = static_cast<int32>(PosX64);
	const int32 PosY = static_cast<int32>(PosY64);
	const int32 Width = static_cast<int32>(Width64);
	const int32 Height = static_cast<int32>(Height64);

	bool bHasMoveMode = false;
	ECommentBoxMode::Type RequestedMoveMode = ExistingComment ? ExistingComment->MoveMode.GetValue() : ECommentBoxMode::NoGroupMovement;
	if (Input->HasField(TEXT("move_mode")))
	{
		FString ModeStr;
		if (!RequireString(Input, TEXT("move_mode"), ModeStr, OutResult)) return false;
		if (ModeStr == TEXT("no_group_movement")) RequestedMoveMode = ECommentBoxMode::NoGroupMovement;
		else if (ModeStr == TEXT("group_movement")) RequestedMoveMode = ECommentBoxMode::GroupMovement;
		else
		{
			OutResult = MakeGraphErrorResponse(TEXT("INVALID_ARGUMENT"), TEXT("move_mode must be 'no_group_movement' or 'group_movement'."));
			return false;
		}
		bHasMoveMode = true;
	}

	bool bHasColor = false;
	FLinearColor Color = ExistingComment ? ExistingComment->CommentColor : FLinearColor(0.15f, 0.18f, 0.22f, 1.0f);
	if (Input->HasField(TEXT("color")))
	{
		const TSharedPtr<FJsonObject>* ColorObj = nullptr;
		double R = 0, G = 0, B = 0, A = 1.0;
		if (!Input->TryGetObjectField(TEXT("color"), ColorObj) || !ColorObj || !ColorObj->IsValid()
			|| !(*ColorObj)->TryGetNumberField(TEXT("r"), R) || !(*ColorObj)->TryGetNumberField(TEXT("g"), G)
			|| !(*ColorObj)->TryGetNumberField(TEXT("b"), B) || !FMath::IsFinite(R) || !FMath::IsFinite(G) || !FMath::IsFinite(B))
		{
			OutResult = MakeGraphErrorResponse(TEXT("INVALID_ARGUMENT"), TEXT("color must be { r, g, b, a? } with finite numbers."));
			return false;
		}
		if ((*ColorObj)->HasField(TEXT("a")) && (!(*ColorObj)->TryGetNumberField(TEXT("a"), A) || !FMath::IsFinite(A)))
		{
			OutResult = MakeGraphErrorResponse(TEXT("INVALID_ARGUMENT"), TEXT("color.a must be a finite number."));
			return false;
		}
		Color = FLinearColor(static_cast<float>(R), static_cast<float>(G), static_cast<float>(B), static_cast<float>(A));
		bHasColor = true;
	}

	const bool bCreatedNew = ExistingComment == nullptr;
	const FScopedTransaction Transaction(NSLOCTEXT("VFXForge", "UpsertBlueprintCommentBox", "Upsert Forge Blueprint Comment Box"));
	Blueprint->Modify();
	UEdGraphNode_Comment* CommentNode = ExistingComment;
	if (!CommentNode)
	{
		CommentNode = NewObject<UEdGraphNode_Comment>(Graph, NAME_None, RF_Transactional);
		CommentNode->NodeGuid = RequestedGuid;
		Graph->AddNode(CommentNode, false, false);
		CommentNode->MoveMode = ECommentBoxMode::NoGroupMovement;
		CommentNode->bCommentBubbleVisible = false;
		CommentNode->bCommentBubbleVisible_InDetailsPanel = false;
	}
	else
	{
		CommentNode->Modify();
	}
	if (bHasComment) CommentNode->NodeComment = CommentText;
	CommentNode->NodePosX = PosX;
	CommentNode->NodePosY = PosY;
	CommentNode->NodeWidth = Width;
	CommentNode->NodeHeight = Height;
	CommentNode->FontSize = FontSize;
	if (bHasColor || bCreatedNew) CommentNode->CommentColor = Color;
	if (bHasMoveMode || bCreatedNew) CommentNode->MoveMode = RequestedMoveMode;
	Graph->NotifyGraphChanged();
	MarkModified(*Blueprint);

	OutResult = MakeSuccessResponse();
	OutResult->SetStringField(TEXT("asset_path"), Blueprint->GetPathName());
	OutResult->SetStringField(TEXT("graph_name"), Graph->GetName());
	OutResult->SetStringField(TEXT("graph_path"), Graph->GetPathName());
	OutResult->SetStringField(TEXT("node_id"), CommentNode->NodeGuid.ToString(EGuidFormats::DigitsWithHyphens));
	OutResult->SetBoolField(TEXT("created_new"), bCreatedNew);
	OutResult->SetStringField(TEXT("comment"), CommentNode->NodeComment);
	OutResult->SetNumberField(TEXT("x"), CommentNode->NodePosX);
	OutResult->SetNumberField(TEXT("y"), CommentNode->NodePosY);
	OutResult->SetNumberField(TEXT("width"), CommentNode->NodeWidth);
	OutResult->SetNumberField(TEXT("height"), CommentNode->NodeHeight);
	OutResult->SetStringField(TEXT("move_mode"), CommentNode->MoveMode == ECommentBoxMode::GroupMovement ? TEXT("group_movement") : TEXT("no_group_movement"));
	return true;
}

bool VFXForgeBlueprintGraphOperations::SaveBlueprint(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	UBlueprint* Blueprint = ResolveEditableBlueprint(Input, /*bRequireDiskProjectAsset=*/true, OutResult);
	if (!Blueprint) return false;
	const bool bDirtyBefore = Blueprint->GetOutermost()->IsDirty();
	bool bCompileFirst = true;
	if (!ReadOptionalBool(Input, TEXT("compile"), true, bCompileFirst, OutResult)) return false;

	// Require expected_package_revision so automated saves always bind to an explicitly inspected full-package snapshot.
	FString ExpectedPkgRev;
	if (!Input->HasField(TEXT("expected_package_revision")))
	{
		OutResult = MakeGraphErrorResponse(TEXT("PACKAGE_REVISION_REQUIRED"), TEXT("expected_package_revision (from inspect_blueprint_graph) is required before saving a Blueprint package."));
		OutResult->SetBoolField(TEXT("saved"), false);
		OutResult->SetBoolField(TEXT("package_dirty_before"), bDirtyBefore);
		OutResult->SetBoolField(TEXT("package_dirty_after"), Blueprint->GetOutermost()->IsDirty());
		return false;
	}
	if (!RequireString(Input, TEXT("expected_package_revision"), ExpectedPkgRev, OutResult)) return false;
	const FString PreCompilePkgRev = ComputeBlueprintPackageRevision(*Blueprint);
	if (PreCompilePkgRev != ExpectedPkgRev)
	{
		OutResult = MakeGraphErrorResponse(TEXT("STALE_PACKAGE_REVISION"), TEXT("Blueprint package state changed (graphs, node properties, comments, variables, templates, or class defaults); refusing to save."));
		OutResult->SetStringField(TEXT("package_revision"), PreCompilePkgRev);
		OutResult->SetBoolField(TEXT("saved"), false);
		OutResult->SetBoolField(TEXT("package_dirty_before"), bDirtyBefore);
		OutResult->SetBoolField(TEXT("package_dirty_after"), Blueprint->GetOutermost()->IsDirty());
		return false;
	}

	if (Input->HasField(TEXT("expected_graph_revision")))
	{
		FString ExpectedRev;
		if (!RequireString(Input, TEXT("expected_graph_revision"), ExpectedRev, OutResult)) return false;
		TSharedRef<FJsonObject> InspectReq = MakeShared<FJsonObject>();
		InspectReq->SetStringField(TEXT("asset_path"), Blueprint->GetPathName());
		FString GraphPath, GraphName;
		if (Input->TryGetStringField(TEXT("graph_path"), GraphPath) && !GraphPath.IsEmpty()) InspectReq->SetStringField(TEXT("graph_path"), GraphPath);
		if (Input->TryGetStringField(TEXT("graph_name"), GraphName) && !GraphName.IsEmpty()) InspectReq->SetStringField(TEXT("graph_name"), GraphName);
		InspectReq->SetStringField(TEXT("expected_graph_revision"), ExpectedRev);
		TSharedPtr<FJsonObject> InspectOut;
		if (!InspectGraph(InspectReq, InspectOut))
		{
			OutResult = InspectOut;
			if (OutResult.IsValid())
			{
				OutResult->SetBoolField(TEXT("saved"), false);
				OutResult->SetBoolField(TEXT("package_dirty_before"), bDirtyBefore);
				OutResult->SetBoolField(TEXT("package_dirty_after"), Blueprint->GetOutermost()->IsDirty());
			}
			return false;
		}
	}

	int32 ErrorCount = 0;
	int32 WarningCount = 0;
	if (bCompileFirst)
	{
		FCompilerResultsLog Results;
		FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipSave, &Results);
		ErrorCount = Results.NumErrors;
		WarningCount = Results.NumWarnings;
		if (ErrorCount > 0)
		{
			OutResult = MakeGraphErrorResponse(TEXT("BLUEPRINT_COMPILE_FAILED"), TEXT("Refusing to save Blueprint because compilation reported errors."));
			OutResult->SetNumberField(TEXT("error_count"), ErrorCount);
			OutResult->SetNumberField(TEXT("warning_count"), WarningCount);
			OutResult->SetBoolField(TEXT("saved"), false);
			OutResult->SetBoolField(TEXT("package_dirty_before"), bDirtyBefore);
			OutResult->SetBoolField(TEXT("package_dirty_after"), Blueprint->GetOutermost()->IsDirty());
			return false;
		}
	}

	const bool bSaved = UEditorLoadingAndSavingUtils::SavePackages({ Blueprint->GetOutermost() }, false);
	if (!bSaved)
	{
		OutResult = MakeGraphErrorResponse(TEXT("BLUEPRINT_SAVE_FAILED"), TEXT("Failed to save Blueprint package to disk."));
		OutResult->SetBoolField(TEXT("saved"), false);
		OutResult->SetBoolField(TEXT("package_dirty_before"), bDirtyBefore);
		OutResult->SetBoolField(TEXT("package_dirty_after"), Blueprint->GetOutermost()->IsDirty());
		return false;
	}

	OutResult = MakeSuccessResponse();
	OutResult->SetStringField(TEXT("asset_path"), Blueprint->GetPathName());
	OutResult->SetBoolField(TEXT("compiled"), bCompileFirst);
	OutResult->SetNumberField(TEXT("error_count"), ErrorCount);
	OutResult->SetNumberField(TEXT("warning_count"), WarningCount);
	OutResult->SetBoolField(TEXT("saved"), true);
	OutResult->SetBoolField(TEXT("package_dirty"), Blueprint->GetOutermost()->IsDirty());
	OutResult->SetBoolField(TEXT("package_dirty_before"), bDirtyBefore);
	OutResult->SetBoolField(TEXT("package_dirty_after"), Blueprint->GetOutermost()->IsDirty());
	OutResult->SetStringField(TEXT("package_revision"), ComputeBlueprintPackageRevision(*Blueprint));
	return true;
}

bool VFXForgeBlueprintGraphOperations::InspectGraph(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = MakeGraphErrorResponse(TEXT("GAME_THREAD_REQUIRED"), TEXT("Blueprint inspection requires the game thread."));
		return false;
	}
	UBlueprint* Blueprint = ResolveBlueprint(Input, OutResult);
	if (!Blueprint) return false;
	// Read all owned graph kinds without broadening the mutation tools' resolver.
	FString GraphPath, GraphName;
	for (const TCHAR* Field : { TEXT("graph_path"), TEXT("graph_name") })
	{
		if (Input->HasField(Field) && !Input->HasTypedField<EJson::String>(Field))
		{
			OutResult = MakeGraphErrorResponse(TEXT("INVALID_ARGUMENT"), TEXT("Graph selectors must be strings."));
			return false;
		}
	}
	Input->TryGetStringField(TEXT("graph_path"), GraphPath);
	Input->TryGetStringField(TEXT("graph_name"), GraphName);
	if (GraphPath.IsEmpty() && GraphName.IsEmpty())
	{
		OutResult = MakeGraphErrorResponse(TEXT("INVALID_ARGUMENT"), TEXT("graph_path or graph_name is required."));
		return false;
	}
	TArray<UEdGraph*> AllGraphs, Matches;
	Blueprint->GetAllGraphs(AllGraphs);
	for (UEdGraph* Candidate : AllGraphs)
	{
		if (Candidate && Candidate->IsIn(Blueprint) && (GraphPath.IsEmpty() ? Candidate->GetName() == GraphName : Candidate->GetPathName() == GraphPath)) Matches.AddUnique(Candidate);
	}
	if (Matches.Num() != 1)
	{
		OutResult = MakeGraphErrorResponse(Matches.Num() ? TEXT("GRAPH_NAME_AMBIGUOUS") : TEXT("GRAPH_NOT_FOUND"), TEXT("Expected one graph owned by this Blueprint; use its exact inventory path."));
		return false;
	}
	UEdGraph* Graph = Matches[0];
	if (!GraphPath.IsEmpty() && !GraphName.IsEmpty() && Graph->GetName() != GraphName)
	{
		OutResult = MakeGraphErrorResponse(TEXT("GRAPH_SELECTOR_MISMATCH"), TEXT("graph_path and graph_name select different graphs."));
		return false;
	}
	int32 Offset = 0, Limit = 128, PinLimit = 128, EdgeLimit = 2048;
	auto ReadBounded = [&](const TCHAR* Field, int32 Min, int32 Max, int32& Value)
	{
		if (!Input->HasField(Field)) return true;
		double Number = 0;
		if (!Input->HasTypedField<EJson::Number>(Field) || !Input->TryGetNumberField(Field, Number) || !FMath::IsFinite(Number) || Number != FMath::FloorToDouble(Number) || Number < Min || Number > Max)
		{
			OutResult = MakeGraphErrorResponse(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s must be an integer from %d to %d."), Field, Min, Max));
			return false;
		}
		Value = static_cast<int32>(Number);
		return true;
	};
	if (!ReadBounded(TEXT("node_offset"), 0, MAX_int32, Offset) || !ReadBounded(TEXT("node_limit"), 1, 256, Limit)
		|| !ReadBounded(TEXT("pin_limit"), 1, 1024, PinLimit) || !ReadBounded(TEXT("edge_limit"), 1, 8192, EdgeLimit)) return false;
	FString ExpectedRevision;
	if (Input->HasField(TEXT("expected_graph_revision")) && (!Input->HasTypedField<EJson::String>(TEXT("expected_graph_revision")) || !Input->TryGetStringField(TEXT("expected_graph_revision"), ExpectedRevision)))
	{
		OutResult = MakeGraphErrorResponse(TEXT("INVALID_ARGUMENT"), TEXT("expected_graph_revision must be a string."));
		return false;
	}
	if (Offset > 0 && ExpectedRevision.IsEmpty())
	{
		OutResult = MakeGraphErrorResponse(TEXT("GRAPH_REVISION_REQUIRED"), TEXT("Subsequent pages require the first page's graph_revision."));
		return false;
	}
	TArray<UEdGraphNode*> OwnedNodes;
	for (UEdGraphNode* Node : Graph->Nodes) if (Node) OwnedNodes.Add(Node);
	if (Offset > OwnedNodes.Num())
	{
		OutResult = MakeGraphErrorResponse(TEXT("INVALID_ARGUMENT"), TEXT("node_offset exceeds the node count."));
		return false;
	}
	FSHA1 RevisionHash;
	auto HashJson = [&](const TSharedRef<FJsonObject>& Json)
	{
		FString Serialized;
		const auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Serialized);
		FJsonSerializer::Serialize(Json, Writer);
		FTCHARToUTF8 Bytes(*Serialized);
		const uint32 Length = Bytes.Length();
		RevisionHash.Update(reinterpret_cast<const uint8*>(&Length), sizeof(Length));
		RevisionHash.Update(reinterpret_cast<const uint8*>(Bytes.Get()), Length);
	};
	TSharedRef<FJsonObject> Identity = MakeShared<FJsonObject>();
	Identity->SetStringField(TEXT("graph_path"), Graph->GetPathName());
	Identity->SetStringField(TEXT("graph_guid"), Graph->GraphGuid.ToString(EGuidFormats::DigitsWithHyphens));
	HashJson(Identity);
	const bool bDirtyBefore = Blueprint->GetOutermost()->IsDirty();
	TArray<TSharedPtr<FJsonValue>> Nodes;
	TArray<TSharedPtr<FJsonValue>> Edges;
	TArray<TSharedPtr<FJsonValue>> SignatureNodes;
	bool bEdgesTruncated = false;
	for (int32 Index = 0; Index < OwnedNodes.Num(); ++Index)
	{
		UEdGraphNode* Node = OwnedNodes[Index];
		const bool bInPage = Index >= Offset && Index - Offset < Limit;
		TSharedRef<FJsonObject> NodeJson = MakeShared<FJsonObject>();
		NodeJson->SetStringField(TEXT("node_id"), Node->NodeGuid.ToString(EGuidFormats::DigitsWithHyphens));
		NodeJson->SetStringField(TEXT("node_class"), Node->GetClass()->GetPathName());
		NodeJson->SetStringField(TEXT("title"), Node->GetNodeTitle(ENodeTitleType::ListView).ToString());
		NodeJson->SetNumberField(TEXT("x"), Node->NodePosX);
		NodeJson->SetNumberField(TEXT("y"), Node->NodePosY);
		NodeJson->SetNumberField(TEXT("width"), Node->NodeWidth);
		NodeJson->SetNumberField(TEXT("height"), Node->NodeHeight);
		NodeJson->SetStringField(TEXT("comment"), Node->NodeComment);
		if (const UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node))
		{
			const UFunction* Function = Call->GetTargetFunction();
			NodeJson->SetStringField(TEXT("resolved_function_path"), Function ? Function->GetPathName() : FString());
			NodeJson->SetBoolField(TEXT("function_resolved"), Function != nullptr);
		}
		const UK2Node_FunctionEntry* Entry = Cast<UK2Node_FunctionEntry>(Node);
		if (Entry) NodeJson->SetNumberField(TEXT("declared_extra_flags"), Entry->GetExtraFlags());
		HashJson(NodeJson);
		TArray<TSharedPtr<FJsonValue>> Pins;
		int32 TotalPins = 0;
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (!Pin) continue;
			++TotalPins;
			const TSharedRef<FJsonObject> Json = PinJson(*Pin);
			HashJson(Json);
			if (bInPage && Pins.Num() < PinLimit) Pins.Add(MakeShared<FJsonValueObject>(Json));
			if (Pin->Direction != EGPD_Output) continue;
			for (UEdGraphPin* Linked : Pin->LinkedTo)
			{
				if (!Linked || !Linked->GetOwningNode()) continue;
				TSharedRef<FJsonObject> Edge = MakeShared<FJsonObject>();
				Edge->SetStringField(TEXT("from_node_id"), Node->NodeGuid.ToString(EGuidFormats::DigitsWithHyphens));
				Edge->SetStringField(TEXT("from_pin_name"), Pin->PinName.ToString());
				Edge->SetStringField(TEXT("from_pin_id"), Pin->PinId.ToString(EGuidFormats::DigitsWithHyphens));
				Edge->SetStringField(TEXT("to_node_id"), Linked->GetOwningNode()->NodeGuid.ToString(EGuidFormats::DigitsWithHyphens));
				Edge->SetStringField(TEXT("to_pin_name"), Linked->PinName.ToString());
				Edge->SetStringField(TEXT("to_pin_id"), Linked->PinId.ToString(EGuidFormats::DigitsWithHyphens));
				HashJson(Edge);
				if (bInPage)
				{
					if (Edges.Num() < EdgeLimit) Edges.Add(MakeShared<FJsonValueObject>(Edge));
					else bEdgesTruncated = true;
				}
			}
		}
		NodeJson->SetArrayField(TEXT("pins"), Pins);
		NodeJson->SetNumberField(TEXT("pin_count"), TotalPins);
		NodeJson->SetBoolField(TEXT("pins_truncated"), TotalPins > PinLimit);
		if (bInPage) Nodes.Add(MakeShared<FJsonValueObject>(NodeJson));
		const bool bResult = Node->IsA<UK2Node_FunctionResult>();
		if (bInPage && (Entry || bResult))
		{
			TSharedRef<FJsonObject> Signature = MakeShared<FJsonObject>();
			Signature->SetStringField(TEXT("node_id"), Node->NodeGuid.ToString(EGuidFormats::DigitsWithHyphens));
			Signature->SetStringField(TEXT("role"), Entry ? TEXT("entry") : TEXT("result"));
			if (Entry) Signature->SetNumberField(TEXT("declared_extra_flags"), Entry->GetExtraFlags());
			TArray<TSharedPtr<FJsonValue>> Parameters;
			int32 ParameterCount = 0;
			for (const UEdGraphPin* Pin : Node->Pins)
			{
				if (!Pin || Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec || Pin->PinName == UEdGraphSchema_K2::PN_Self) continue;
				if (Pin->Direction != (Entry ? EGPD_Output : EGPD_Input)) continue;
				++ParameterCount;
				if (Parameters.Num() < PinLimit) Parameters.Add(MakeShared<FJsonValueObject>(PinJson(*Pin)));
			}
			Signature->SetArrayField(TEXT("parameters"), Parameters);
			Signature->SetBoolField(TEXT("parameters_truncated"), ParameterCount > PinLimit);
			SignatureNodes.Add(MakeShared<FJsonValueObject>(Signature));
		}
	}
	RevisionHash.Final();
	FSHAHash Digest;
	RevisionHash.GetHash(Digest.Hash);
	const FString Revision = Digest.ToString();
	if (!ExpectedRevision.IsEmpty() && ExpectedRevision != Revision)
	{
		OutResult = MakeGraphErrorResponse(TEXT("STALE_GRAPH_REVISION"), TEXT("The inspected graph changed; restart at node_offset=0."));
		OutResult->SetStringField(TEXT("graph_revision"), Revision);
		return false;
	}
	OutResult = MakeSuccessResponse();
	OutResult->SetStringField(TEXT("graph_name"), Graph->GetName());
	OutResult->SetStringField(TEXT("asset_path"), Blueprint->GetPathName());
	OutResult->SetStringField(TEXT("graph_path"), Graph->GetPathName());
	OutResult->SetStringField(TEXT("graph_guid"), Graph->GraphGuid.ToString(EGuidFormats::DigitsWithHyphens));
	OutResult->SetBoolField(TEXT("read_only"), true);
	OutResult->SetBoolField(TEXT("package_dirty_before"), bDirtyBefore);
	OutResult->SetBoolField(TEXT("package_dirty_after"), Blueprint->GetOutermost()->IsDirty());
	OutResult->SetStringField(TEXT("signature_source"), TEXT("graph_declaration_nodes"));
	OutResult->SetArrayField(TEXT("signature_nodes"), SignatureNodes);
	OutResult->SetNumberField(TEXT("node_count"), OwnedNodes.Num());
	OutResult->SetNumberField(TEXT("returned_node_count"), Nodes.Num());
	OutResult->SetNumberField(TEXT("node_offset"), Offset);
	OutResult->SetNumberField(TEXT("node_limit"), Limit);
	OutResult->SetStringField(TEXT("graph_revision"), Revision);
	OutResult->SetStringField(TEXT("package_revision"), ComputeBlueprintPackageRevision(*Blueprint));
	OutResult->SetBoolField(TEXT("has_more_nodes"), Offset + Nodes.Num() < OwnedNodes.Num());
	OutResult->SetNumberField(TEXT("next_node_offset"), Offset + Nodes.Num());
	OutResult->SetStringField(TEXT("edge_scope"), TEXT("outgoing_edges_from_nodes_in_this_page"));
	OutResult->SetBoolField(TEXT("edges_truncated"), bEdgesTruncated);
	OutResult->SetArrayField(TEXT("nodes"), Nodes);
	OutResult->SetArrayField(TEXT("edges"), Edges);
	return true;
}

bool VFXForgeBlueprintGraphOperations::ArrangeGraphs(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	bool bSaveAsset = false;
	if (!Input.IsValid() || !Input->TryGetBoolField(TEXT("save_asset"), bSaveAsset))
	{
		OutResult = MakeGraphErrorResponse(TEXT("INVALID_ARGUMENT"), TEXT("save_asset must be a boolean."));
		return false;
	}
	bool bPreserveComments = true;
	bool bPreserveReroutes = true;
	if (!ReadOptionalBool(Input, TEXT("preserve_comments"), true, bPreserveComments, OutResult)
		|| !ReadOptionalBool(Input, TEXT("preserve_reroutes"), true, bPreserveReroutes, OutResult)) return false;

	UBlueprint* Blueprint = ResolveEditableBlueprint(Input, bSaveAsset, OutResult);
	if (!Blueprint) return false;

	// Enforce the exact same full-package revision gate whenever ArrangeGraphs is asked to save to disk.
	if (bSaveAsset)
	{
		const bool bDirtyBefore = Blueprint->GetOutermost()->IsDirty();
		if (!Input->HasField(TEXT("expected_package_revision")))
		{
			OutResult = MakeGraphErrorResponse(TEXT("PACKAGE_REVISION_REQUIRED"), TEXT("expected_package_revision (from inspect_blueprint_graph) is required when arrange_blueprint_graphs runs with save_asset=true."));
			OutResult->SetBoolField(TEXT("saved"), false);
			OutResult->SetBoolField(TEXT("package_dirty_before"), bDirtyBefore);
			OutResult->SetBoolField(TEXT("package_dirty_after"), bDirtyBefore);
			return false;
		}
		FString ExpectedPkgRev;
		if (!RequireString(Input, TEXT("expected_package_revision"), ExpectedPkgRev, OutResult)) return false;
		const FString CurrentPkgRev = ComputeBlueprintPackageRevision(*Blueprint);
		if (CurrentPkgRev != ExpectedPkgRev)
		{
			OutResult = MakeGraphErrorResponse(TEXT("STALE_PACKAGE_REVISION"), TEXT("Blueprint package state changed; refusing arrange_blueprint_graphs(save_asset=true)."));
			OutResult->SetStringField(TEXT("package_revision"), CurrentPkgRev);
			OutResult->SetBoolField(TEXT("saved"), false);
			OutResult->SetBoolField(TEXT("package_dirty_before"), bDirtyBefore);
			OutResult->SetBoolField(TEXT("package_dirty_after"), bDirtyBefore);
			return false;
		}
	}

	TSet<FGuid> FilterNodeIds;
	const bool bHasNodeFilter = Input->HasField(TEXT("node_ids"));
	if (bHasNodeFilter)
	{
		const TArray<TSharedPtr<FJsonValue>>* IdArr = nullptr;
		if (!Input->TryGetArrayField(TEXT("node_ids"), IdArr) || !IdArr || IdArr->IsEmpty() || IdArr->Num() > 512)
		{
			OutResult = MakeGraphErrorResponse(TEXT("INVALID_ARGUMENT"), TEXT("node_ids must be a non-empty array of up to 512 GUID strings."));
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Val : *IdArr)
		{
			FString IdStr;
			FGuid Parsed;
			if (!Val.IsValid() || !Val->TryGetString(IdStr) || !ParseNodeGuid(IdStr, Parsed))
			{
				OutResult = MakeGraphErrorResponse(TEXT("INVALID_NODE_ID"), TEXT("Each entry in node_ids must be a valid non-zero GUID."));
				return false;
			}
			FilterNodeIds.Add(Parsed);
		}
	}

	TArray<UEdGraph*> Graphs;
	const bool bHasSelector = (Input->HasField(TEXT("graph_name")) && !Input->GetStringField(TEXT("graph_name")).IsEmpty())
		|| (Input->HasField(TEXT("graph_path")) && !Input->GetStringField(TEXT("graph_path")).IsEmpty());
	if (bHasSelector)
	{
		UEdGraph* Graph = FindGraph(*Blueprint, Input, OutResult, true);
		if (!Graph) return false;
		Graphs.Add(Graph);
	}
	else
	{
		for (UEdGraph* Ubergraph : Blueprint->UbergraphPages)
		{
			if (Ubergraph && !FBlueprintEditorUtils::IsGraphReadOnly(Ubergraph)) Graphs.AddUnique(Ubergraph);
		}
		for (UEdGraph* Graph : Blueprint->FunctionGraphs)
		{
			if (Graph && !FBlueprintEditorUtils::IsGraphReadOnly(Graph)) Graphs.AddUnique(Graph);
		}
	}

	if (Graphs.IsEmpty())
	{
		OutResult = MakeGraphErrorResponse(TEXT("GRAPH_NOT_FOUND"), TEXT("Blueprint has no editable event or function graphs to arrange."));
		return false;
	}

	struct FOriginalPosition { int32 X; int32 Y; };
	TMap<UEdGraphNode*, FOriginalPosition> OriginalPositions;
	int32 MovedNodeCount = 0;
	int32 SkippedCyclicComponentCount = 0;
	TArray<TSharedPtr<FJsonValue>> GraphReports;

	const FScopedTransaction Transaction(NSLOCTEXT("VFXForge", "ArrangeBlueprintGraphs", "Arrange Forge Blueprint Graphs"));
	Blueprint->Modify();
	for (UEdGraph* Graph : Graphs)
	{
		if (!Graph) continue;
		TArray<UEdGraphNode*> LayoutNodes;
		TSet<UEdGraphNode*> FixedReroutes;
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (!Node) continue;
			if (bPreserveComments && Node->IsA<UEdGraphNode_Comment>()) continue;
			const bool bSelected = !bHasNodeFilter || FilterNodeIds.Contains(Node->NodeGuid);
			if (Node->IsA<UK2Node_Knot>() && (bPreserveReroutes || !bSelected))
			{
				// Collect ALL non-layout UK2Node_Knot pass-throughs (both preserved and outside node_ids)
				// BEFORE filtering LayoutNodes so wires passing through them stay connected in the layout DAG.
				FixedReroutes.Add(Node);
				continue;
			}
			if (!bSelected) continue;
			LayoutNodes.Add(Node);
		}
		if (LayoutNodes.IsEmpty())
		{
			TSharedRef<FJsonObject> GraphReport = MakeShared<FJsonObject>();
			GraphReport->SetStringField(TEXT("graph_name"), Graph->GetName());
			GraphReport->SetNumberField(TEXT("node_count"), 0);
			GraphReports.Add(MakeShared<FJsonValueObject>(GraphReport));
			continue;
		}

		// When arranging a selected subset (node_ids), anchor the layout at the selection's existing top-left
		// rather than pulling nodes across the canvas to (0, 0) on top of unselected nodes.
		int32 AnchorX = 0;
		int32 AnchorY = 0;
		if (bHasNodeFilter)
		{
			AnchorX = MAX_int32;
			AnchorY = MAX_int32;
			for (const UEdGraphNode* N : LayoutNodes)
			{
				AnchorX = FMath::Min(AnchorX, N->NodePosX);
				AnchorY = FMath::Min(AnchorY, N->NodePosY);
			}
		}

		TSet<UEdGraphNode*> LayoutSet(LayoutNodes);
		// Build obstacle bounding boxes for fixed nodes (unselected nodes + preserved reroutes) so arranged nodes never overlap them.
		struct FObstacleBox { int32 MinX; int32 MinY; int32 MaxX; int32 MaxY; };
		TArray<FObstacleBox> ObstacleBoxes;
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (!Node || LayoutSet.Contains(Node) || Node->IsA<UEdGraphNode_Comment>()) continue;
			const int32 ObsW = Node->IsA<UK2Node_Knot>() ? 48 : FMath::Max(Node->NodeWidth, 320);
			const int32 ObsH = Node->IsA<UK2Node_Knot>() ? 32 : FMath::Max(Node->NodeHeight, 140);
			ObstacleBoxes.Add({ Node->NodePosX, Node->NodePosY, Node->NodePosX + ObsW, Node->NodePosY + ObsH });
		}
		TSet<UEdGraphNode*> SelfCyclicNodes;
		// Build directed edges between LayoutNodes, tracing transparently through fixed UK2Node_Knot pass-throughs.
		TMap<UEdGraphNode*, TArray<UEdGraphNode*>> OutEdges;
		TMap<UEdGraphNode*, TArray<UEdGraphNode*>> UndirectedAdj;
		for (UEdGraphNode* Node : LayoutNodes)
		{
			OutEdges.Add(Node, {});
			UndirectedAdj.Add(Node, {});
		}
		auto TraceTargets = [&](UEdGraphPin* StartLinked, TArray<UEdGraphNode*>& OutTargets)
		{
			TArray<UEdGraphPin*> Stack;
			TSet<UEdGraphNode*> SeenKnots;
			Stack.Add(StartLinked);
			while (!Stack.IsEmpty())
			{
				UEdGraphPin* Cur = Stack.Pop();
				UEdGraphNode* Owner = Cur ? Cur->GetOwningNode() : nullptr;
				if (!Owner) continue;
				if (LayoutSet.Contains(Owner))
				{
					OutTargets.AddUnique(Owner);
					continue;
				}
				if (UK2Node_Knot* Knot = Cast<UK2Node_Knot>(Owner); Knot && FixedReroutes.Contains(Knot) && !SeenKnots.Contains(Knot))
				{
					SeenKnots.Add(Knot);
					if (UEdGraphPin* KnotOut = Knot->GetOutputPin())
					{
						for (UEdGraphPin* Next : KnotOut->LinkedTo) Stack.Add(Next);
					}
				}
			}
		};
		for (UEdGraphNode* Node : LayoutNodes)
		{
			for (UEdGraphPin* Pin : Node->Pins)
			{
				if (!Pin || Pin->Direction != EGPD_Output) continue;
				for (UEdGraphPin* Linked : Pin->LinkedTo)
				{
					TArray<UEdGraphNode*> Targets;
					TraceTargets(Linked, Targets);
					for (UEdGraphNode* Target : Targets)
					{
						if (Target == Node)
						{
							SelfCyclicNodes.Add(Node);
							continue;
						}
						OutEdges[Node].AddUnique(Target);
						UndirectedAdj[Node].AddUnique(Target);
						UndirectedAdj[Target].AddUnique(Node);
					}
				}
			}
		}

		// Partition into weakly connected components (e.g., independent Event flows).
		TSet<UEdGraphNode*> Visited;
		TArray<TArray<UEdGraphNode*>> Components;
		for (UEdGraphNode* Seed : LayoutNodes)
		{
			if (Visited.Contains(Seed)) continue;
			TArray<UEdGraphNode*> Comp;
			TArray<UEdGraphNode*> Queue;
			Queue.Add(Seed);
			Visited.Add(Seed);
			for (int32 Head = 0; Head < Queue.Num(); ++Head)
			{
				UEdGraphNode* Cur = Queue[Head];
				Comp.Add(Cur);
				for (UEdGraphNode* Nbr : UndirectedAdj[Cur])
				{
					if (!Visited.Contains(Nbr))
					{
						Visited.Add(Nbr);
						Queue.Add(Nbr);
					}
				}
			}
			Components.Add(MoveTemp(Comp));
		}
		Components.Sort([](const TArray<UEdGraphNode*>& A, const TArray<UEdGraphNode*>& B)
		{
			auto MinY = [](const TArray<UEdGraphNode*>& C)
			{
				int32 Best = MAX_int32;
				for (const UEdGraphNode* N : C) Best = FMath::Min(Best, N->NodePosY);
				return Best;
			};
			return MinY(A) < MinY(B);
		});

		// Pass 1: Compute topological ranks per component and identify cyclic components BEFORE placing any island,
		// so every skipped cyclic component's static nodes are registered in ObstacleBoxes too.
		struct FComponentLayout
		{
			const TArray<UEdGraphNode*>* Comp = nullptr;
			TMap<UEdGraphNode*, int32> Ranks;
			bool bHasCycle = false;
		};
		TArray<FComponentLayout> CompLayouts;
		CompLayouts.Reserve(Components.Num());
		for (const TArray<UEdGraphNode*>& Comp : Components)
		{
			FComponentLayout Info;
			Info.Comp = &Comp;
			for (UEdGraphNode* Node : Comp)
			{
				Info.Ranks.Add(Node, 0);
				if (SelfCyclicNodes.Contains(Node)) Info.bHasCycle = true;
			}
			for (int32 Pass = 0; !Info.bHasCycle && Pass < Comp.Num(); ++Pass)
			{
				bool bChanged = false;
				TMap<UEdGraphNode*, int32> NextRanks = Info.Ranks;
				for (UEdGraphNode* Node : Comp)
				{
					for (UEdGraphNode* Target : OutEdges[Node])
					{
						const int32 ProposedRank = Info.Ranks.FindRef(Node) + 1;
						if (ProposedRank > NextRanks.FindRef(Target))
						{
							NextRanks.Add(Target, ProposedRank);
							bChanged = true;
						}
					}
				}
				Info.Ranks = MoveTemp(NextRanks);
				if (!bChanged) break;
				if (Pass == Comp.Num() - 1) Info.bHasCycle = true;
			}
			if (Info.bHasCycle)
			{
				++SkippedCyclicComponentCount;
				for (const UEdGraphNode* N : Comp)
				{
					const int32 ObsW = N->IsA<UK2Node_Knot>() ? 48 : FMath::Max(N->NodeWidth, 320);
					const int32 ObsH = N->IsA<UK2Node_Knot>() ? 32 : FMath::Max(N->NodeHeight, 140);
					ObstacleBoxes.Add({ N->NodePosX, N->NodePosY, N->NodePosX + ObsW, N->NodePosY + ObsH });
				}
			}
			CompLayouts.Add(MoveTemp(Info));
		}

		// Pass 2: Lay out only acyclic components while avoiding ALL static obstacles (unselected, fixed reroutes, AND skipped cyclic islands).
		int32 CurrentIslandTopY = AnchorY;
		const int32 IslandGapY = 280;
		for (const FComponentLayout& Info : CompLayouts)
		{
			if (Info.bHasCycle || !Info.Comp) continue;
			const TArray<UEdGraphNode*>& Comp = *Info.Comp;
			const TMap<UEdGraphNode*, int32>& Ranks = Info.Ranks;

			int32 MaxRank = 0;
			TMap<int32, TArray<UEdGraphNode*>> Columns;
			for (UEdGraphNode* Node : Comp)
			{
				const int32 R = Ranks.FindRef(Node);
				MaxRank = FMath::Max(MaxRank, R);
				Columns.FindOrAdd(R).Add(Node);
			}
			TArray<int32> ColumnX;
			ColumnX.SetNumZeroed(MaxRank + 1);
			ColumnX[0] = AnchorX;
			for (int32 R = 1; R <= MaxRank; ++R)
			{
				int32 PrevWidth = 320;
				if (const TArray<UEdGraphNode*>* PrevCol = Columns.Find(R - 1))
				{
					for (const UEdGraphNode* N : *PrevCol) PrevWidth = FMath::Max(PrevWidth, FMath::Max(N->NodeWidth, 320));
				}
				ColumnX[R] = ColumnX[R - 1] + PrevWidth + 140;
			}

			int32 IslandBottomY = CurrentIslandTopY;
			for (int32 R = 0; R <= MaxRank; ++R)
			{
				TArray<UEdGraphNode*>* Col = Columns.Find(R);
				if (!Col) continue;
				Col->Sort([](const UEdGraphNode& A, const UEdGraphNode& B)
				{
					return A.NodePosY != B.NodePosY ? A.NodePosY < B.NodePosY
						: (A.NodePosX != B.NodePosX ? A.NodePosX < B.NodePosX
							: A.GetNodeTitle(ENodeTitleType::ListView).ToString() < B.GetNodeTitle(ENodeTitleType::ListView).ToString());
				});
				int32 CursorY = CurrentIslandTopY;
				for (UEdGraphNode* Node : *Col)
				{
					const int32 NewX = ColumnX[R];
					const int32 NodeW = FMath::Max(Node->NodeWidth, 320);
					const int32 NodeH = FMath::Max(Node->NodeHeight, 140);
					int32 NewY = CursorY;
					// Avoid overlapping unselected nodes or fixed reroutes by stepping downward past colliding obstacles.
					for (int32 Safety = 0; Safety < ObstacleBoxes.Num() + 1; ++Safety)
					{
						bool bHit = false;
						for (const FObstacleBox& Obs : ObstacleBoxes)
						{
							const bool bOverlapX = NewX < Obs.MaxX + 32 && (NewX + NodeW) > Obs.MinX - 32;
							const bool bOverlapY = NewY < Obs.MaxY + 32 && (NewY + NodeH) > Obs.MinY - 32;
							if (bOverlapX && bOverlapY)
							{
								NewY = Obs.MaxY + 60;
								bHit = true;
								break;
							}
						}
						if (!bHit) break;
					}
					CursorY = NewY + NodeH + 100;
					IslandBottomY = FMath::Max(IslandBottomY, NewY + NodeH);
					if (Node->NodePosX == NewX && Node->NodePosY == NewY) continue;
					OriginalPositions.FindOrAdd(Node, { Node->NodePosX, Node->NodePosY });
					Node->Modify();
					Node->NodePosX = NewX;
					Node->NodePosY = NewY;
					++MovedNodeCount;
				}
			}
			CurrentIslandTopY = IslandBottomY + IslandGapY;
		}
		Graph->NotifyGraphChanged();
		TSharedRef<FJsonObject> GraphReport = MakeShared<FJsonObject>();
		GraphReport->SetStringField(TEXT("graph_name"), Graph->GetName());
		GraphReport->SetStringField(TEXT("graph_path"), Graph->GetPathName());
		GraphReport->SetNumberField(TEXT("node_count"), LayoutNodes.Num());
		GraphReport->SetNumberField(TEXT("component_count"), Components.Num());
		GraphReports.Add(MakeShared<FJsonValueObject>(GraphReport));
	}

	FCompilerResultsLog Results;
	// Always SkipSave during compile so UE's SaveOnCompile preference cannot write disk when save_asset=false.
	FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipSave, &Results);
	if (Results.NumErrors > 0 || (bSaveAsset && !UEditorLoadingAndSavingUtils::SavePackages({ Blueprint->GetOutermost() }, false)))
	{
		for (const TPair<UEdGraphNode*, FOriginalPosition>& Pair : OriginalPositions)
		{
			Pair.Key->NodePosX = Pair.Value.X;
			Pair.Key->NodePosY = Pair.Value.Y;
		}
		for (UEdGraph* Graph : Graphs) if (Graph) Graph->NotifyGraphChanged();
		OutResult = MakeGraphErrorResponse(Results.NumErrors > 0 ? TEXT("BLUEPRINT_COMPILE_FAILED") : TEXT("BLUEPRINT_SAVE_FAILED"), TEXT("Arrangement was rolled back because compile or save failed."));
		return false;
	}

	OutResult = MakeSuccessResponse();
	OutResult->SetStringField(TEXT("asset_path"), Blueprint->GetPathName());
	OutResult->SetNumberField(TEXT("moved_node_count"), MovedNodeCount);
	OutResult->SetNumberField(TEXT("skipped_cyclic_component_count"), SkippedCyclicComponentCount);
	OutResult->SetNumberField(TEXT("error_count"), Results.NumErrors);
	OutResult->SetBoolField(TEXT("success"), Results.NumErrors == 0);
	if (Results.NumErrors != 0)
	{
		OutResult->SetStringField(TEXT("error_code"), TEXT("BLUEPRINT_COMPILE_FAILED"));
	}
	OutResult->SetBoolField(TEXT("saved"), bSaveAsset);
	OutResult->SetArrayField(TEXT("graphs"), GraphReports);
	return true;
}

bool VFXForgeBlueprintGraphOperations::CompileBlueprint(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	UBlueprint* Blueprint = ResolveBlueprint(Input, OutResult);
	if (!Blueprint) return false;
	FCompilerResultsLog Results;
	// Always SkipSave so diagnostics compile never silently writes package via SaveOnCompile preference.
	FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipSave, &Results);
	const bool bCompiled = Results.NumErrors == 0;
	OutResult = MakeSuccessResponse();
	OutResult->SetStringField(TEXT("asset_path"), Blueprint->GetPathName());
	OutResult->SetNumberField(TEXT("error_count"), Results.NumErrors);
	OutResult->SetNumberField(TEXT("warning_count"), Results.NumWarnings);
	OutResult->SetBoolField(TEXT("compiled"), bCompiled);
	if (!bCompiled)
	{
		OutResult->SetBoolField(TEXT("success"), false);
		OutResult->SetStringField(TEXT("error_code"), TEXT("BLUEPRINT_COMPILE_FAILED"));
	}
	TArray<TSharedPtr<FJsonValue>> Messages;
	for (const TSharedRef<FTokenizedMessage>& Message : Results.Messages)
	{
		TSharedRef<FJsonObject> MessageJson = MakeShared<FJsonObject>();
		MessageJson->SetStringField(TEXT("severity"), SeverityName(Message->GetSeverity()));
		MessageJson->SetStringField(TEXT("message"), Message->ToText().ToString());
		Messages.Add(MakeShared<FJsonValueObject>(MessageJson));
	}
	OutResult->SetArrayField(TEXT("messages"), Messages);
	return bCompiled;
}
