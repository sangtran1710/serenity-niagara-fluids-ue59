#include "VFXForgeNiagaraStackAudit.h"
#include "VFXForgeNiagaraPureHlsl.h"
#include "VFXForgeNiagaraStackAccess.h"
#include "VFXForgeToolRegistry.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "EdGraph/EdGraphPin.h"
#include "NiagaraGraph.h"
#include "NiagaraNode.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraNodeInput.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraNodeOp.h"
#include "NiagaraNodeStaticSwitch.h"
#include "NiagaraNodeReadDataSet.h"
#include "NiagaraScript.h"
#include "NiagaraSystem.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraRendererProperties.h"
#include "NiagaraRibbonRendererProperties.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraConstants.h"
#include "NiagaraSimulationStageBase.h"
#include "NiagaraModule.h"
#include "NiagaraCompilationPrivate.h"
#include "NiagaraPrecompileContainer.h"
#include "UObject/UnrealType.h"
#include "EdGraphSchema_Niagara.h"
#include "NiagaraScriptVariable.h"
#include "Misc/ScopeExit.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/Package.h"
#include "VFXForgeMcpServer.h"
#include "UObject/UObjectHash.h"
#include "Serialization/ObjectWriter.h"
#include "Serialization/StructuredArchiveAdapters.h"
#include "Serialization/JsonSerializer.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Misc/SecureHash.h"
#include "HAL/PlatformTime.h"
#include "Runtime/Launch/Resources/Version.h"

namespace
{
struct FAuditPageSnapshot
{
	FString Scope, Path, Revision, Tool;
	double Created = 0;
	TArray<TSharedPtr<FJsonValue>> Records;
	TSharedPtr<FJsonObject> Summary;
};
TMap<FString, FAuditPageSnapshot> AuditSnapshots;

// Native GetSource emits an ensure for a nonexistent version. Reject that
// identity before graph lookup; never repair the call or select another version.
UNiagaraGraph* SelectedCallGraph(const UNiagaraNodeFunctionCall* Call)
{
	if (!Call) return nullptr;
	if (Call->FunctionScript && Call->FunctionScript->IsVersioningEnabled()
		&& Call->SelectedScriptVersion.IsValid() && !Call->FunctionScript->FindVersionData(Call->SelectedScriptVersion)) return nullptr;
	return Call->GetCalledGraph();
}

// Native BuildCurrentAliases joins function names with '.'. Index the alias AND
// leaf node GUID in each selected graph; names alone cannot identify reused calls.
FString CallReadKey(const FString& Alias, const FGuid& Node)
{ return Alias.ToLower() + TEXT(":") + Node.ToString(); }
bool IndexCallReads(const UNiagaraGraph* Graph, const FString& Alias, const FString& Path, TMap<FString, FString>& Index)
{
	if (!Graph || Graph->Nodes.Num() > 32768 || Alias.Len() > 8192 || Path.Len() > 8192) return false;
	for (const UEdGraphNode* Node : Graph->Nodes)
		if (Node)
		{
			if (Index.Num() >= 32768) return false;
			const FString Key = CallReadKey(Alias, Node->NodeGuid);
			if (auto* Existing = Index.Find(Key)) { if (*Existing != Path) Existing->Empty(); }
			else Index.Add(Key, Path);
		}
	return true;
}
void AttachCallReadPath(FJsonObject& Row, FName Alias, const UEdGraphPin* Pin, const TMap<FString, FString>& Index,
	const TMap<FString, FString>* UniqueAcrossRoots = nullptr, bool CompilationIdentity = false)
{
	FString Key;
	if (Pin && Pin->GetOwningNode())
	{
		Key = CallReadKey(Alias.IsNone() ? FString() : Alias.ToString(), Pin->GetOwningNode()->NodeGuid);
		if (CompilationIdentity && Pin->GetOwningNode()->GetGraph()) Key += TEXT(":") + FString::FromInt(Pin->GetOwningNode()->GetGraph()->GetUniqueID());
	}
	const FString* Path = Key.IsEmpty() ? nullptr : Index.Find(Key);
	bool Global = false;
	// System histories can contain emitter reads. Only fall back when this root
	// has no entry, NEVER when it contains a deliberately ambiguous empty entry.
	if (!Path && Pin && Pin->GetOwningNode() && UniqueAcrossRoots)
	{ Path = UniqueAcrossRoots->Find(Key); Global = true; }
	Row.SetBoolField(TEXT("module_path_verified"), Path && !Path->IsEmpty());
	if (Path && !Path->IsEmpty())
	{
		Row.SetStringField(TEXT("module_path_guids"), *Path);
		Row.SetStringField(TEXT("module_path_provenance"), Global ? TEXT("unique_alias_and_leaf_guid_across_source_roots") : TEXT("context_root_alias_and_leaf_guid"));
	}
	else
	{
		Row.SetStringField(TEXT("module_path_limitation"), Path ? TEXT("call_identity_maps_to_multiple_source_paths")
			: Alias.IsNone() ? TEXT("root_read_without_function_scope") : TEXT("call_identity_not_in_source_index"));
		if (Pin && Pin->GetOwningNode())
		{
			Row.SetStringField(TEXT("read_graph_path"), Pin->GetOwningNode()->GetGraph()->GetPathName());
			Row.SetStringField(TEXT("read_node_class"), Pin->GetOwningNode()->GetClass()->GetName());
		}
	}
}

// Compilation copies can rename function aliases during preprocessing. Pair
// copies with source by GUID and selected version, never by a guessed suffix.
bool IndexCompilationCallReads(const UNiagaraGraph* Source, const UNiagaraGraph* Copy,
	TMap<FString, FString>& Index)
{
	int32 Visits = 0;
	TSet<const UNiagaraGraph*> Active;
	TFunction<bool(const UNiagaraGraph*, const UNiagaraGraph*, const FString&, const FString&, int32)> Walk;
	Walk = [&](const UNiagaraGraph* Original, const UNiagaraGraph* Compiled, const FString& Alias, const FString& Path, int32 Depth)
	{
		if (!Original || !Compiled || Depth > 64 || Active.Contains(Compiled)
			|| Original->Nodes.Num() > 32768 || Compiled->Nodes.Num() > 32768
			|| Alias.Len() > 8192 || Path.Len() > 8192) return false;
		Active.Add(Compiled); ON_SCOPE_EXIT { Active.Remove(Compiled); };
		TMap<FGuid, const UEdGraphNode*> OriginalNodes;
		for (const UEdGraphNode* Node : Original->Nodes)
		{
			if (!Node || !Node->NodeGuid.IsValid() || OriginalNodes.Contains(Node->NodeGuid)) return false;
			OriginalNodes.Add(Node->NodeGuid, Node);
		}
		TSet<FGuid> CopyIds;
		for (const UEdGraphNode* Node : Compiled->Nodes)
		{
			if (!Node || ++Visits > 32768 || CopyIds.Contains(Node->NodeGuid)) return false;
			CopyIds.Add(Node->NodeGuid);
			const auto* const* OriginalNode = OriginalNodes.Find(Node->NodeGuid);
			// Native preprocessing may introduce nodes. They cannot claim a source
			// identity and are deliberately absent from this index.
			if (!OriginalNode) continue;
			if ((*OriginalNode)->GetClass() != Node->GetClass()) return false;
			const FString Key = CallReadKey(Alias, Node->NodeGuid) + TEXT(":") + FString::FromInt(Compiled->GetUniqueID());
			if (auto* Existing = Index.Find(Key)) { if (*Existing != Path) Existing->Empty(); }
			else Index.Add(Key, Path);
			if (const auto* Call = Cast<UNiagaraNodeFunctionCall>(Node))
			{
				const auto* OriginalCall = Cast<UNiagaraNodeFunctionCall>(*OriginalNode);
				if (!OriginalCall || OriginalCall->SelectedScriptVersion != Call->SelectedScriptVersion) return false;
				if (Call->FunctionScript)
				{
					const FString ChildAlias = Alias.IsEmpty() ? Call->GetFunctionName() : Alias + TEXT(".") + Call->GetFunctionName();
					if (!Walk(SelectedCallGraph(OriginalCall), SelectedCallGraph(Call), ChildAlias,
						Path + Call->NodeGuid.ToString() + TEXT("/"), Depth + 1)) return false;
				}
			}
		}
		return true;
	};
	return Walk(Source, Copy, FString(), TEXT("/"), 0);
}

// ModuleScopedPin loses call-site identity when two calls share a display name.
// Native MapGet visits read all tracked outputs in pin order. Recover an
// occurrence only when its ordered visitation count agrees with read history.
template<typename HistoryType>
TMap<const typename HistoryType::FReadHistory*, FString> IndexVisitedReadPaths(const HistoryType& History,
	const TSet<const UNiagaraGraph*>& Roots, const TSet<FString>& SourcePaths)
{
	TMap<const typename HistoryType::FReadHistory*, FString> Result;
	if (History.MapNodeVisitations.Num() > 32768 || History.PerVariableReadHistory.Num() > 4096) return Result;
	int32 TotalReads = 0;
	for (const auto& Reads : History.PerVariableReadHistory) if ((TotalReads += Reads.Num()) > 16384) return Result;
	TArray<const UNiagaraNodeFunctionCall*> Stack;
	TMap<const UEdGraphNode*, TMap<FString, TArray<FString>>> Visits;
	for (const auto* Node : History.MapNodeVisitations)
	{
		if (!Node || Visits.Num() > 32768) return Result;
		const auto* Graph = Cast<UNiagaraGraph>(Node->GetGraph());
		while (!Stack.IsEmpty() && SelectedCallGraph(Stack.Last()) != Graph) Stack.Pop();
		if (Stack.IsEmpty() && !Roots.Contains(Graph)) continue;
		FString Alias, Path = TEXT("/");
		for (const auto* Call : Stack)
		{
			if (!Alias.IsEmpty()) Alias += TEXT(".");
			Alias += Call->GetFunctionName(); Path += Call->NodeGuid.ToString() + TEXT("/");
		}
		if (Node->GetClass()->GetFName() == TEXT("NiagaraNodeParameterMapGet") && SourcePaths.Contains(Path))
			Visits.FindOrAdd(Node).FindOrAdd(Alias.ToLower()).Add(Path);
		if (const auto* Call = Cast<UNiagaraNodeFunctionCall>(Node))
			if (Call->FunctionScript && Stack.Num() < 64 && SourcePaths.Contains(Path + Call->NodeGuid.ToString() + TEXT("/"))) Stack.Add(Call);
	}
	for (const auto& Reads : History.PerVariableReadHistory)
	{
		TMap<const UEdGraphPin*, TMap<FString, TArray<const typename HistoryType::FReadHistory*>>> Groups;
		for (const auto& Read : Reads)
			if (Read.ReadPin.Pin && Read.ReadPin.Pin->Direction == EGPD_Output)
				Groups.FindOrAdd(Read.ReadPin.Pin).FindOrAdd(Read.ReadPin.ModuleName.IsNone() ? FString() : Read.ReadPin.ModuleName.ToString().ToLower()).Add(&Read);
		for (const auto& PinGroup : Groups)
			for (const auto& AliasGroup : PinGroup.Value)
			{
				const auto* NodeVisits = Visits.Find(PinGroup.Key->GetOwningNode());
				const auto* Paths = NodeVisits ? NodeVisits->Find(AliasGroup.Key) : nullptr;
				if (!Paths || Paths->Num() != AliasGroup.Value.Num()) continue;
				for (int32 Index = 0; Index < Paths->Num(); ++Index) Result.Add(AliasGroup.Value[Index], (*Paths)[Index]);
			}
	}
	return Result;
}

// Match a selected write occurrence using the same ordered native visitations
// as reads. Shared function graphs must retain each call site's path.
template<typename HistoryType>
bool ResolveVisitedWritePath(const HistoryType& History, int32 VariableIndex, int32 WriteIndex,
	const TSet<const UNiagaraGraph*>& Roots, const TSet<FString>& SourcePaths, FString& Path, int32& Work)
{
	if (!History.PerVariableWriteHistory.IsValidIndex(VariableIndex)
		|| !History.PerVariableWriteHistory[VariableIndex].IsValidIndex(WriteIndex)
		|| History.MapNodeVisitations.Num() > 32768) return false;
	const auto& Writes = History.PerVariableWriteHistory[VariableIndex];
	const auto& Selected = Writes[WriteIndex];
	if (!Selected.Pin || !Selected.Pin->GetOwningNode()) return false;
	int32 Occurrence = INDEX_NONE, Count = 0;
	for (int32 Index = 0; Index < Writes.Num(); ++Index)
	{
		if (++Work > 262144) return false;
		if (Writes[Index] == Selected) { if (Index == WriteIndex) Occurrence = Count; ++Count; }
	}
	TArray<const UNiagaraNodeFunctionCall*> Stack; TArray<FString> Paths;
	for (const auto* Node : History.MapNodeVisitations)
	{
		if (++Work > 262144 || !Node) return false;
		const auto* Graph = Cast<UNiagaraGraph>(Node->GetGraph());
		while (!Stack.IsEmpty() && SelectedCallGraph(Stack.Last()) != Graph) Stack.Pop();
		if (Stack.IsEmpty() && !Roots.Contains(Graph)) continue;
		FString Alias, VisitPath = TEXT("/");
		for (const auto* Call : Stack)
		{
			if (++Work > 262144) return false;
			if (!Alias.IsEmpty()) Alias += TEXT(".");
			Alias += Call->GetFunctionName(); VisitPath += Call->NodeGuid.ToString() + TEXT("/");
		}
		if (Node == Selected.Pin->GetOwningNode()
			&& FName(*Alias) == Selected.ModuleName && SourcePaths.Contains(VisitPath)) Paths.Add(VisitPath);
		if (const auto* Call = Cast<UNiagaraNodeFunctionCall>(Node))
			if (Call->FunctionScript && SelectedCallGraph(Call)) Stack.Add(Call);
	}
	if (Count != Paths.Num() || !Paths.IsValidIndex(Occurrence)) return false;
	Path = Paths[Occurrence]; return true;
}

FString AuditJson(const TSharedPtr<FJsonObject>& Object)
{
	FString Text;
	auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
	FJsonSerializer::Serialize(Object.ToSharedRef(), Writer);
	return Text;
}

// Runtime initialization populates only these editor transient stores. They are
// not authored inputs; retain every other serialized field, including RI values
// and compiled identities. This filter applies only to the budget checkpoint.
class FBudgetScriptSourceWriter final : public FObjectWriter
{
public:
	FBudgetScriptSourceWriter(UNiagaraScript& Script, TArray<uint8>& Bytes) : FObjectWriter(Bytes) { Script.Serialize(*this); }
	virtual bool ShouldSkipProperty(const FProperty* Property) const override
	{
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION < 8
		// UE5.3 lazily fills this transient VM optimization result on first execution.
		// Preserve original ByteCode, compile identity and every other executable field.
		if (Property && Property->GetOwnerStruct() == FNiagaraVMExecutableData::StaticStruct()
			&& Property->HasAnyPropertyFlags(CPF_Transient) && Property->GetFName() == TEXT("OptimizedByteCode")) return true;
#endif
		if (Property && Property->GetOwnerStruct() == UNiagaraScript::StaticClass()
			&& Property->HasAnyPropertyFlags(CPF_Transient)
			&& (Property->GetFName() == TEXT("ScriptExecutionParamStoreCPU")
				|| Property->GetFName() == TEXT("ScriptExecutionParamStoreGPU"))) return true;
		return FObjectWriter::ShouldSkipProperty(Property);
	}
};

// Fingerprint all owned objects plus external called graphs. No native traversal,
// compilation or save. A conservative change invalidates rather than reuses a page.
bool AuditRevision(UObject* Asset, FString& Revision, TMap<FString, FString>* ObjectHashes = nullptr, TSharedPtr<FJsonObject>* Diagnostics = nullptr, const FString& EmitterFilter = FString())
{
	if (!Asset) return false;
	constexpr int32 kMaxAuditPendingObjects = 131072;
	constexpr int32 kMaxAuditUniqueObjects = 131072;
	constexpr int64 kMaxAuditSerializedBytes = 256LL * 1024 * 1024;
	constexpr int32 kMaxAuditFunctionCalls = 16384;
	// Embedded-stage evidence depends on the owning system, including sibling
	// usage providers. Keep the request path, but invalidate its cursor when any
	// dependency in that native context changes.
	if (const auto* Script = Cast<UNiagaraScript>(Asset))
		if (auto* System = Script->GetTypedOuter<UNiagaraSystem>()) Asset = System;
	TSet<const UObject*> ExcludedEmitters;
	if (!EmitterFilter.IsEmpty())
	{
		if (const auto* System = Cast<UNiagaraSystem>(Asset))
		{
			const bool bSystemOnly = (EmitterFilter == TEXT("System"));
			for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
			{
				if (UNiagaraEmitter* EmitterObj = Handle.GetInstance().Emitter)
				{
					if (bSystemOnly || Handle.GetName().ToString() != EmitterFilter)
					{
						ExcludedEmitters.Add(EmitterObj);
					}
				}
			}
		}
	}
	auto IsExcludedByEmitterFilter = [&](const UObject* Candidate) -> bool
	{
		if (ExcludedEmitters.IsEmpty() || !Candidate) return false;
		for (const UObject* Cursor = Candidate; Cursor && Cursor != Asset; Cursor = Cursor->GetOuter())
		{
			if (ExcludedEmitters.Contains(Cursor)) return true;
		}
		return false;
	};
	TArray<UObject*> AllObjects = { Asset };
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 8
	GetObjectsWithOuter(Asset, AllObjects, EGetObjectsFlags::IncludeNestedObjects);
#else
	GetObjectsWithOuter(Asset, AllObjects, true);
#endif
	TArray<UObject*> Objects;
	Objects.Reserve(AllObjects.Num());
	for (UObject* Object : AllObjects)
	{
		if (Object && !IsExcludedByEmitterFilter(Object))
		{
			Objects.Add(Object);
		}
	}
	TSet<UObject*> Seen;
	FSHA1 Hash;
	int64 Bytes = 0;
	int32 Calls = 0;
	TSet<UObject*> Scheduled;
	for (UObject* Object : Objects) if (Object) Scheduled.Add(Object);
	int64 RawDiscovered = Objects.Num();
    auto Report = [&](const FString& Limit, int64 Observed, int64 Maximum)
    {
        if (Diagnostics)
        {
            *Diagnostics = MakeShared<FJsonObject>();
            (*Diagnostics)->SetStringField(TEXT("limit_name"), Limit);
            (*Diagnostics)->SetNumberField(TEXT("observed"), Observed);
            (*Diagnostics)->SetNumberField(TEXT("limit"), Maximum);
            (*Diagnostics)->SetNumberField(TEXT("pending_object_count"), Objects.Num());
            (*Diagnostics)->SetNumberField(TEXT("raw_discovered_object_count"), RawDiscovered);
            (*Diagnostics)->SetNumberField(TEXT("unique_object_count"), Seen.Num());
            (*Diagnostics)->SetNumberField(TEXT("function_call_count"), Calls);
            (*Diagnostics)->SetNumberField(TEXT("serialized_bytes"), Bytes);
            if (!EmitterFilter.IsEmpty())
            {
                (*Diagnostics)->SetStringField(TEXT("emitter_filter"), EmitterFilter);
            }
        }
    };
	for (int32 Index = 0; Index < Objects.Num(); ++Index)
	{
		if (Objects.Num() > kMaxAuditPendingObjects) { Report(TEXT("pending_objects"), Objects.Num(), kMaxAuditPendingObjects); return false; }
		UObject* Object = Objects[Index];
		if (!Object || Seen.Contains(Object)) continue;
		// Budget checkpoint only: detached metadata objects are not graph source.
		// Native metadata lookup uses GetAllMetaData(), not every child with a graph Outer.
		// Keep the existing pagination/validator fingerprint unchanged when no map is supplied.
		if (ObjectHashes)
			if (const auto* Metadata = Cast<UNiagaraScriptVariable>(Object))
				if (const auto* Graph = Cast<UNiagaraGraph>(Metadata->GetOuter()))
					if (Graph->GetAllMetaData().FindRef(Metadata->Variable).Get() != Metadata) continue;
		Seen.Add(Object);
		if (Seen.Num() > kMaxAuditUniqueObjects) { Report(TEXT("unique_objects"), Seen.Num(), kMaxAuditUniqueObjects); return false; }
		TArray<uint8> Data;
		if (ObjectHashes && Cast<UNiagaraScript>(Object)) { FBudgetScriptSourceWriter Writer(*CastChecked<UNiagaraScript>(Object), Data); }
		else { FObjectWriter Writer(Object, Data); }
		if (ObjectHashes)
		{
			FSHAHash ObjectHash; FSHA1::HashBuffer(Data.GetData(), Data.Num(), ObjectHash.Hash);
			ObjectHashes->Add(Object->GetPathName(), ObjectHash.ToString());
		}
		Bytes += Data.Num(); if (Bytes > kMaxAuditSerializedBytes) { Report(TEXT("serialized_bytes"), Bytes, kMaxAuditSerializedBytes); if (Diagnostics) (*Diagnostics)->SetStringField(TEXT("last_object_path"), Object->GetPathName()); return false; }
		Hash.Update(Data.GetData(), Data.Num());
		if (auto* Call = Cast<UNiagaraNodeFunctionCall>(Object))
		{
			if (++Calls > kMaxAuditFunctionCalls) { Report(TEXT("function_calls"), Calls, kMaxAuditFunctionCalls); return false; }
			if (auto* Graph = SelectedCallGraph(Call))
			{
				if (!Scheduled.Contains(Graph))
				{
					TArray<UObject*> Discovered = { Graph };
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 8
					GetObjectsWithOuter(Graph, Discovered, EGetObjectsFlags::IncludeNestedObjects);
#else
					GetObjectsWithOuter(Graph, Discovered, true);
#endif
					RawDiscovered += Discovered.Num();
					for (UObject* Dependency : Discovered)
						if (Dependency && !Scheduled.Contains(Dependency)) { Scheduled.Add(Dependency); Objects.Add(Dependency); }
				}
			}
		}
	}
	Report(TEXT("none"), 0, 0);
	Hash.Final(); FSHAHash Digest; Hash.GetHash(Digest.Hash); Revision = Digest.ToString(); return true;
}

void AuditPagingSchema(const TSharedPtr<FJsonObject>& Properties)
{
	for (const TCHAR* Key : { TEXT("report_mode"), TEXT("snapshot_token"), TEXT("cursor"), TEXT("filter_emitter"), TEXT("filter_usage"), TEXT("filter_module_guid"), TEXT("filter_variable"), TEXT("filter_evidence_id") })
	{
		auto Field = MakeShared<FJsonObject>(); Field->SetStringField(TEXT("type"), TEXT("string"));
		if (FString(Key) == TEXT("report_mode")) Field->SetArrayField(TEXT("enum"), {MakeShared<FJsonValueString>(TEXT("summary")), MakeShared<FJsonValueString>(TEXT("details"))});
		Properties->SetObjectField(Key, Field);
	}
	auto Size = MakeShared<FJsonObject>(); Size->SetStringField(TEXT("type"), TEXT("integer")); Size->SetNumberField(TEXT("minimum"), 1); Size->SetNumberField(TEXT("maximum"), 100); Size->SetNumberField(TEXT("default"), 32);
	Properties->SetObjectField(TEXT("page_size"), Size);
}

bool PagedAudit(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result, bool SystemTool)
{
	auto Error = [&](const TCHAR* Code) { Result = MakeShared<FJsonObject>(); Result->SetBoolField(TEXT("success"), false); Result->SetStringField(TEXT("error_code"), Code); return false; };
	if (!IsInGameThread()) return Error(TEXT("GAME_THREAD_REQUIRED"));
	const FString Scope = FVFXForgeMcpServer::GetCurrentRequestScope();
	if (Scope.IsEmpty()) return Error(TEXT("AUDIT_PAGING_MCP_SESSION_REQUIRED"));
	const FString PathKey = SystemTool ? TEXT("asset_path") : TEXT("script_path");
	const TSet<FString> Allowed = { PathKey, TEXT("report_mode"), TEXT("snapshot_token"), TEXT("cursor"), TEXT("page_size"), TEXT("filter_emitter"), TEXT("filter_usage"), TEXT("filter_module_guid"), TEXT("filter_variable"), TEXT("filter_evidence_id") };
	for (const auto& Pair : Input->Values) if (!Allowed.Contains(FString(*Pair.Key))) return Error(TEXT("INVALID_ARGUMENT"));
	FString Path, Mode;
	if (!Input->TryGetStringField(PathKey, Path) || Path.IsEmpty() || Path.Len() > 2048 || !Input->TryGetStringField(TEXT("report_mode"), Mode)) return Error(TEXT("INVALID_ARGUMENT"));
	for (const auto& Pair : Input->Values)
		if (Pair.Key != TEXT("page_size") && (Pair.Value->Type != EJson::String || Pair.Value->AsString().Len() > 2048)) return Error(TEXT("INVALID_ARGUMENT"));
	double SizeNumber = 32;
	if (Input->HasField(TEXT("page_size")) && (!Input->TryGetNumberField(TEXT("page_size"), SizeNumber) || !FMath::IsFinite(SizeNumber) || SizeNumber < 1 || SizeNumber > 100 || FMath::FloorToDouble(SizeNumber) != SizeNumber)) return Error(TEXT("INVALID_ARGUMENT"));
	const double Now = FPlatformTime::Seconds();
	for (auto It = AuditSnapshots.CreateIterator(); It; ++It) if (Now - It.Value().Created >= 600) It.RemoveCurrent();
	FString Token;
	if (Mode == TEXT("summary"))
	{
		if (Input->Values.Num() != 2) return Error(TEXT("INVALID_ARGUMENT"));
		auto Legacy = MakeShared<FJsonObject>(); Legacy->SetStringField(PathKey, Path);
		TSharedPtr<FJsonObject> Full;
		if (!(SystemTool ? VFXForgeNiagaraStackAudit::ValidateSystem(Legacy, Full) : VFXForgeNiagaraStackAudit::Validate(Legacy, Full))) { Result = Full; return false; }
		FAuditPageSnapshot Snapshot; Snapshot.Scope = Scope; Snapshot.Path = Path; Snapshot.Tool = PathKey; Snapshot.Created = Now;
		TSharedPtr<FJsonObject> RevisionDiagnostics;
		if (!AuditRevision(LoadObject<UObject>(nullptr, *Path), Snapshot.Revision, nullptr, &RevisionDiagnostics))
		{
			Error(TEXT("AUDIT_REVISION_BUDGET_EXCEEDED"));
			if (RevisionDiagnostics.IsValid()) Result->SetObjectField(TEXT("revision_diagnostics"), RevisionDiagnostics);
			return false;
		}
		TFunction<bool(const TSharedPtr<FJsonValue>&, const FString&, TMap<FString, FString>, int32)> Flatten;
		Flatten = [&](const TSharedPtr<FJsonValue>& Value, const FString& Location, TMap<FString, FString> Context, int32 Depth)
		{
			if (!Value.IsValid() || Depth > 64 || Snapshot.Records.Num() >= 131072) return false;
			if (Value->Type == EJson::Array)
			{
				const auto& Array = Value->AsArray();
				auto Container = MakeShared<FJsonObject>(); Container->SetStringField(TEXT("record_id"), Location); Container->SetStringField(TEXT("record_kind"), TEXT("array")); Container->SetNumberField(TEXT("item_count"), Array.Num());
				for (const auto& Pair : Context) Container->SetStringField(TEXT("context_") + Pair.Key, Pair.Value);
				Snapshot.Records.Add(MakeShared<FJsonValueObject>(Container));
				for (int32 I = 0; I < Array.Num(); ++I) if (!Flatten(Array[I], Location + TEXT("/") + FString::FromInt(I), Context, Depth + 1)) return false;
			}
			else if (Value->Type == EJson::Object)
			{
				auto Object = Value->AsObject(); auto Record = MakeShared<FJsonObject>();
				for (const TCHAR* Key : {TEXT("emitter_handle_id"), TEXT("stage_usage"), TEXT("node_id"), TEXT("variable"), TEXT("module_path_guids"), TEXT("evidence_id")})
				{
					const auto* Found = Object->Values.Find(Key);
					if (Found && (*Found)->Type == EJson::String) Context.Add(Key, (*Found)->AsString());
					else if (Found && (*Found)->Type == EJson::Number) Context.Add(Key, FString::FromInt(static_cast<int32>((*Found)->AsNumber())));
				}
				for (const auto& Pair : Context) Record->SetStringField(TEXT("context_") + Pair.Key, Pair.Value);
				Record->SetStringField(TEXT("record_id"), Location);
				TArray<FString> Keys; for (const auto& Pair : Object->Values) Keys.Add(FString(*Pair.Key)); Keys.Sort();
				for (const FString& Key : Keys)
				{
					const auto Child = Object->TryGetField(Key);
					if (Child->Type != EJson::Object && Child->Type != EJson::Array) Record->SetField(Key, Child);
				}
				Snapshot.Records.Add(MakeShared<FJsonValueObject>(Record));
				for (const FString& Key : Keys)
				{
					const auto Child = Object->TryGetField(Key);
					if ((Child->Type == EJson::Object || Child->Type == EJson::Array) && !Flatten(Child, Location + TEXT("/") + Key.Replace(TEXT("~"), TEXT("~0")).Replace(TEXT("/"), TEXT("~1")), Context, Depth + 1)) return false;
				}
			}
			else
			{
				auto Record = MakeShared<FJsonObject>(); Record->SetStringField(TEXT("record_id"), Location); Record->SetStringField(TEXT("record_kind"), TEXT("value")); Record->SetField(TEXT("value"), Value);
				for (const auto& Pair : Context) Record->SetStringField(TEXT("context_") + Pair.Key, Pair.Value);
				Snapshot.Records.Add(MakeShared<FJsonValueObject>(Record));
			}
			return true;
		};
		if (!Flatten(MakeShared<FJsonValueObject>(Full), TEXT(""), {}, 0)) return Error(TEXT("AUDIT_REPORT_BUDGET_EXCEEDED"));
		Snapshot.Summary = MakeShared<FJsonObject>(); auto Counts = MakeShared<FJsonObject>(); TMap<FString, int32> Totals;
        if (RevisionDiagnostics.IsValid()) Snapshot.Summary->SetObjectField(TEXT("revision_diagnostics"), RevisionDiagnostics);
		for (const auto& Record : Snapshot.Records)
		{
			FString Classification; if (!Record->AsObject()->TryGetStringField(TEXT("classification"), Classification)) Classification = TEXT("informational");
			++Totals.FindOrAdd(Classification);
		}
		for (const auto& Pair : Totals) Counts->SetNumberField(Pair.Key, Pair.Value);
		Snapshot.Summary->SetObjectField(TEXT("record_counts"), Counts); Snapshot.Summary->SetNumberField(TEXT("record_count"), Snapshot.Records.Num());
		Snapshot.Summary->SetNumberField(TEXT("legacy_report_utf8_bytes"), FTCHARToUTF8(*AuditJson(Full)).Length());
		Snapshot.Summary->SetBoolField(TEXT("complete_dataflow_certificate"), false);
		Snapshot.Summary->SetStringField(TEXT("analysis_scope"), TEXT("entire_legacy_validator_report_not_complete_source_validation"));
		if (AuditSnapshots.Num() >= 8)
		{
			FString Oldest; double Time = TNumericLimits<double>::Max(); for (const auto& Pair : AuditSnapshots) if (Pair.Value.Created < Time) { Time = Pair.Value.Created; Oldest = Pair.Key; } AuditSnapshots.Remove(Oldest);
		}
		Token = FGuid::NewGuid().ToString(EGuidFormats::Digits); AuditSnapshots.Add(Token, MoveTemp(Snapshot));
	}
	else if (Mode != TEXT("details") || !Input->TryGetStringField(TEXT("snapshot_token"), Token)) return Error(TEXT("INVALID_ARGUMENT"));
	const auto* Snapshot = AuditSnapshots.Find(Token);
	if (!Snapshot) return Error(TEXT("AUDIT_SNAPSHOT_EXPIRED_OR_UNKNOWN"));
	if (Snapshot->Scope != Scope || Snapshot->Path != Path || Snapshot->Tool != PathKey) return Error(TEXT("AUDIT_CURSOR_CONTEXT_MISMATCH"));
	FString Revision; TSharedPtr<FJsonObject> CurrentRevisionDiagnostics;
    if (!AuditRevision(LoadObject<UObject>(nullptr, *Path), Revision, nullptr, &CurrentRevisionDiagnostics))
    {
        Error(TEXT("AUDIT_CURSOR_STALE"));
        Result->SetStringField(TEXT("reason"), TEXT("source_revision_unavailable"));
        if (CurrentRevisionDiagnostics.IsValid()) Result->SetObjectField(TEXT("revision_diagnostics"), CurrentRevisionDiagnostics);
        return false;
    }
    if (Revision != Snapshot->Revision) return Error(TEXT("AUDIT_CURSOR_STALE"));
	Result = MakeShared<FJsonObject>(); Result->SetBoolField(TEXT("success"), true); Result->SetStringField(TEXT("report_mode"), Mode); Result->SetStringField(TEXT("snapshot_token"), Token);
	Result->SetStringField(PathKey, Path); Result->SetStringField(TEXT("source_revision"), Revision); Result->SetObjectField(TEXT("summary"), Snapshot->Summary);
	Result->SetNumberField(TEXT("expires_in_seconds"), FMath::Max(0.0, 600 - (Now - Snapshot->Created)));
	// Paging revision includes cached fields; writers use the source-only,
	// path-sorted checkpoint. Expose both without changing legacy cursor identity.
	if (Mode == TEXT("summary"))
	{
		FString Checkpoint;
		UObject* SourceAsset = LoadObject<UObject>(nullptr, *Path);
		if (SourceAsset && VFXForgeNiagaraStackAudit::CaptureSourceRevision(*SourceAsset, Checkpoint))
			Result->SetStringField(TEXT("source_checkpoint"), Checkpoint);
		else Result->SetField(TEXT("source_checkpoint"), MakeShared<FJsonValueNull>());
		return true;
	}
	FString FilterKey;
	TArray<TSharedPtr<FJsonValue>> Filtered;
	const TArray<FString> FilterFields = {TEXT("filter_emitter"), TEXT("filter_usage"), TEXT("filter_module_guid"), TEXT("filter_variable"), TEXT("filter_evidence_id")};
	const TArray<FString> ContextFields = {TEXT("context_emitter_handle_id"), TEXT("context_stage_usage"), TEXT("context_node_id"), TEXT("context_variable"), TEXT("context_evidence_id")};
	for (const auto& Key : FilterFields) { FString Filter; Input->TryGetStringField(Key, Filter); FilterKey += FString::FromInt(Filter.Len()) + TEXT(":") + Filter; }
	for (const auto& Record : Snapshot->Records)
	{
		bool Include = true;
		for (int32 I = 0; I < FilterFields.Num(); ++I)
		{
			FString Filter, Value;
			if (Input->TryGetStringField(FilterFields[I], Filter) && !Filter.IsEmpty())
			{
				bool Matches = Record->AsObject()->TryGetStringField(ContextFields[I], Value) && Value == Filter;
				if (I == 4) { bool Reference = false; Record->AsObject()->TryGetBoolField(TEXT("evidence_reference"), Reference); Matches &= !Reference; }
				if (I == 2)
				{
					FGuid Guid; FString ModulePath;
					Matches |= FGuid::Parse(Filter, Guid) && Record->AsObject()->TryGetStringField(TEXT("context_module_path_guids"), ModulePath)
						&& ModulePath.Contains(TEXT("/") + Guid.ToString() + TEXT("/"), ESearchCase::CaseSensitive);
				}
				Include &= Matches;
			}
		}
		if (Include) Filtered.Add(Record);
	}
	const FString Prefix = Token + TEXT(":") + FString::Printf(TEXT("%08x"), FCrc::StrCrc32(*FilterKey)) + TEXT(":");
	FString Cursor; int32 Offset = 0;
	if (Input->TryGetStringField(TEXT("cursor"), Cursor) && !Cursor.IsEmpty())
	{
		if (!Cursor.StartsWith(Prefix)) return Error(TEXT("AUDIT_CURSOR_CONTEXT_MISMATCH"));
		const FString Tail = Cursor.Mid(Prefix.Len());
		if (Tail.IsEmpty() || Tail.Len() > 6) return Error(TEXT("INVALID_ARGUMENT"));
		for (TCHAR Char : Tail) if (Char < TCHAR('0') || Char > TCHAR('9')) return Error(TEXT("INVALID_ARGUMENT"));
		if (!LexTryParseString(Offset, *Tail) || Offset < 0 || Offset > Filtered.Num()) return Error(TEXT("INVALID_ARGUMENT"));
	}
	TArray<TSharedPtr<FJsonValue>> Page; int32 Next = Offset;
	Result->SetNumberField(TEXT("filtered_record_count"), Filtered.Num()); Result->SetBoolField(TEXT("filters_affect_analysis"), false);
	while (Next < Filtered.Num() && Page.Num() < static_cast<int32>(SizeNumber))
	{
		Page.Add(Filtered[Next]); Result->SetArrayField(TEXT("records"), Page);
		Result->SetStringField(TEXT("next_cursor"), Next + 1 < Filtered.Num() ? Prefix + FString::FromInt(Next + 1) : FString());
		Result->SetBoolField(TEXT("has_more"), Next + 1 < Filtered.Num());
		if (FTCHARToUTF8(*AuditJson(Result)).Length() > 65536)
		{
			Page.Pop(); if (Page.IsEmpty()) return Error(TEXT("AUDIT_RECORD_EXCEEDS_PAGE_BYTES")); break;
		}
		++Next;
	}
	Result->SetArrayField(TEXT("records"), Page); Result->SetBoolField(TEXT("has_more"), Next < Filtered.Num());
	Result->SetStringField(TEXT("next_cursor"), Next < Filtered.Num() ? Prefix + FString::FromInt(Next) : FString());
	return true;
}

const FNiagaraDataSetCompiledData* CurrentEmitterDataset(const UNiagaraSystem& System, int32 EmitterIndex);

FString ReadPinKey(const UEdGraphPin& Pin)
{
	return Pin.GetOwningNode()->NodeGuid.ToString() + TEXT(":") + Pin.PinId.ToString();
}

// Editor metadata is unavailable on compilation-only graphs. Index original pins
// once, with a work budget; duplicate identities stay ambiguous rather than guessed.
template<typename GraphType>
bool IndexReadMetadata(const TSet<const GraphType*>& Graphs, TMap<FString, const UNiagaraScriptVariable*>& Index)
{
	int32 Pins = 0;
	for (const auto* GraphBase : Graphs)
	{
		const auto* Graph = Cast<UNiagaraGraph>(GraphBase); if (!Graph) return false;
		for (const UEdGraphNode* Node : Graph->Nodes)
		{
			if (!Node || Node->Pins.Num() > 4096 || (Pins += Node->Pins.Num()) > 131072) return false;
			if (Node->GetClass()->GetFName() != TEXT("NiagaraNodeParameterMapGet")) continue;
			for (const auto* Pin : Node->Pins)
				if (Pin && Pin->Direction == EGPD_Output)
				{
					const FString Key = ReadPinKey(*Pin);
					if (Index.Contains(Key)) Index[Key] = nullptr;
					else Index.Add(Key, Graph->GetScriptVariable(Pin->PinName));
				}
		}
	}
	return true;
}

// Mirrors the occurrence-level decisions in native HandleVariableRead. This is
// a parameter-map selection receipt, NOT translator dataset/initialization proof.
// In particular, completed write history must never fill an absent previous write.
// Keep the per-read result/selector flags, but emit each contextual receipt only
// once. References are explicit and resolvable through the same validator's
// snapshot filter; no findings or caller/pin provenance are discarded.
TSharedRef<FJsonObject> CompactBranchEvidence(const TSharedRef<FJsonObject>& Proof,
	TArray<TSharedPtr<FJsonValue>>& Evidence, TMap<FString, int32>& EvidenceIndex)
{
	auto Result = MakeShared<FJsonObject>(); Result->Values = Proof->Values;
	const TArray<TSharedPtr<FJsonValue>>* Checks = nullptr;
	if (!Proof->TryGetArrayField(TEXT("static_selector_checks"), Checks)) return Result;
	TArray<TSharedPtr<FJsonValue>> References;
	for (const auto& Value : *Checks)
	{
		const auto Check = Value->AsObject(); const FString Payload = AuditJson(Check);
		FTCHARToUTF8 Bytes(*Payload); FSHAHash Hash; FSHA1::HashBuffer(Bytes.Get(), Bytes.Length(), Hash.Hash);
		const FString Id = Hash.ToString();
		if (const int32* Existing = EvidenceIndex.Find(Id))
		{
			auto Original = MakeShared<FJsonObject>(); Original->Values = Evidence[*Existing]->AsObject()->Values; Original->RemoveField(TEXT("evidence_id"));
			if (!AuditJson(Original).Equals(Payload, ESearchCase::CaseSensitive))
			{ Result->SetBoolField(TEXT("branch_context_verified"), false); Result->SetStringField(TEXT("limitation"), TEXT("read_branch_evidence_hash_collision")); return Result; }
		}
		else
		{
			if (Evidence.Num() >= 32768)
			{ Result->SetBoolField(TEXT("branch_context_verified"), false); Result->SetStringField(TEXT("limitation"), TEXT("read_branch_evidence_registry_budget_exceeded")); return Result; }
			auto Stored = MakeShared<FJsonObject>(); Stored->Values = Check->Values; Stored->SetStringField(TEXT("evidence_id"), Id);
			EvidenceIndex.Add(Id, Evidence.Num()); Evidence.Add(MakeShared<FJsonValueObject>(Stored));
		}
		auto Reference = MakeShared<FJsonObject>(); Reference->SetStringField(TEXT("evidence_id"), Id); Reference->SetBoolField(TEXT("evidence_reference"), true);
		Reference->SetBoolField(TEXT("selector_verified"), Check->GetBoolField(TEXT("selector_verified")));
		FString Classification; if (Check->TryGetStringField(TEXT("classification"), Classification)) Reference->SetStringField(TEXT("classification"), Classification);
		References.Add(MakeShared<FJsonValueObject>(Reference));
	}
	Result->SetArrayField(TEXT("static_selector_checks"), References);
	Result->SetStringField(TEXT("static_selector_evidence_location"), TEXT("system_parameter_map_history.static_selector_evidence"));
	return Result;
}

template<typename HistoryType, typename ReadType>
TSharedRef<FJsonObject> InspectReadSelection(const HistoryType& History, int32 Index, const ReadType& Read)
{
	auto Report = MakeShared<FJsonObject>();
	Report->SetBoolField(TEXT("parameter_map_selection_verified"), false);
	Report->SetBoolField(TEXT("whole_source_chain_verified"), false);
	Report->SetBoolField(TEXT("runtime_value_verified"), false);
	Report->SetStringField(TEXT("classification"), TEXT("unknown"));
	Report->SetStringField(TEXT("scope"), TEXT("native_history_read_occurrence_before_translator_source_resolution"));
	Report->SetStringField(TEXT("selection"), TEXT("unresolved"));
	const auto* Pin = Read.ReadPin.Pin;
	if (!History.Variables.IsValidIndex(Index) || !History.PerVariableReadHistory.IsValidIndex(Index) || !Pin
		|| !Pin->GetOwningNode() || Pin->Direction != EGPD_Output)
	{ Report->SetStringField(TEXT("limitation"), TEXT("synthetic_binding_or_invalid_read_occurrence")); return Report; }
	const auto* Source = Read.PreviousWritePin.Pin;
	FName SourceModule = Read.PreviousWritePin.ModuleName;
	if (Source)
	{
		// Native explicitly stored this write at this read, not merely somewhere
		// in the final history. It may itself be a previously introduced default.
		Report->SetStringField(TEXT("selection"), TEXT("native_previous_write"));
	}
	else
	{
		const auto& Reads = History.PerVariableReadHistory[Index];
		if (Reads.IsEmpty() || &Reads[0] != &Read || !History.PerVariableWriteHistory.IsValidIndex(Index)
			|| History.PerVariableWriteHistory[Index].IsEmpty())
		{ Report->SetStringField(TEXT("limitation"), TEXT("no_occurrence_source_proof_do_not_infer_missing_source")); return Report; }
		const auto& First = History.PerVariableWriteHistory[Index][0];
		Source = First.Pin; SourceModule = First.ModuleName;
		// RegisterReadsAsVariables adds the first default as a write but does not
		// populate PreviousWritePin. Match the exact native read owner and scope.
		if (!Source || Source->GetOwningNode() != Pin->GetOwningNode() || SourceModule != Read.ReadPin.ModuleName
			|| Source->Direction != EGPD_Input || Source->GetOwningNode()->GetClass()->GetFName() != TEXT("NiagaraNodeParameterMapGet"))
		{ Report->SetStringField(TEXT("limitation"), TEXT("first_default_does_not_match_exact_read_occurrence")); return Report; }
		Report->SetStringField(TEXT("selection"), TEXT("native_first_read_default"));
	}
	if (!Source->GetOwningNode() || Source->Direction != EGPD_Input
		|| UEdGraphSchema_Niagara::PinToTypeDefinition(Source) != History.Variables[Index].GetType())
	{ Report->SetStringField(TEXT("limitation"), TEXT("selected_source_pin_direction_or_type_unverified")); return Report; }
	Report->SetStringField(TEXT("source_node_id"), Source->GetOwningNode()->NodeGuid.ToString());
	Report->SetStringField(TEXT("source_pin_id"), Source->PinId.ToString());
	Report->SetStringField(TEXT("source_module_name"), SourceModule.ToString());
	Report->SetBoolField(TEXT("selected_source_is_default"), Source->GetOwningNode()->GetClass()->GetFName() == TEXT("NiagaraNodeParameterMapGet"));
	Report->SetBoolField(TEXT("parameter_map_selection_verified"), true);
	Report->SetStringField(TEXT("classification"), TEXT("informational"));
	Report->SetStringField(TEXT("limitation"), TEXT("translator_external_dataset_initial_previous_and_upstream_value_not_verified"));
	return Report;
}


struct FExpressionWriterContext
{
	TArray<const UNiagaraNodeFunctionCall*> Calls;
	int32 InputBoundaries = 0, OutputBoundaries = 0;
	TArray<TSharedPtr<FJsonValue>> OutputSelections;
	TSharedPtr<FJsonObject> BindingSource;
	TSharedPtr<FJsonObject> DataSetSource;
	TSharedPtr<FJsonObject> ExternalSource;
};

using FBindingDataSetResolver = TFunction<TSharedRef<FJsonObject>(const FNiagaraVariable&)>;
TSharedRef<FJsonObject> ComposeExpressionDataSetSource(const FNiagaraVariable& Variable, const FGuid& UsageGuid,
	const TSharedRef<FJsonObject>& Alias, const TSharedRef<FJsonObject>& Storage);
bool ExternalReadPrecedesOtherUsages(const FNiagaraVariable& Variable, const UNiagaraScriptVariable* Metadata,
	const UNiagaraSystem* System, ENiagaraScriptUsage Usage, bool HasEmitterContext);

FString ReadClosedFloatGraphSignature(const UEdGraphPin* Root);
TSharedRef<FJsonObject> InspectExpressionDependencies(const FNiagaraVariable& Variable, const UEdGraphPin* DefaultPin,
	const UNiagaraScriptVariable* Metadata, TFunction<const UEdGraphPin*(const UEdGraphPin*, const TArray<const UNiagaraNodeFunctionCall*>&, FExpressionWriterContext&, FString&)> ResolveRead,
	const TArray<const UNiagaraNodeFunctionCall*>& InitialCalls = {});

template<typename HistoryType, typename ReadType>
TSharedRef<FJsonObject> InspectBindingRead(const HistoryType& History, const ReadType& Read, const UEdGraphPin* Default,
	const UNiagaraScriptVariable* Metadata, const UNiagaraSystem* System, bool HasEmitterContext,
	const TMap<FString, const UNiagaraScriptVariable*>& MetadataIndex, bool LiteralWriterOnly,
	TOptional<ENiagaraScriptUsage> ExternalReadUsage = {});

// Reuse exact native read/writer evidence for both Custom defaults and Binding writers.
// This proves dependency structure, never translator source precedence.
template<typename HistoryType, typename ReadType>
TSharedRef<FJsonObject> InspectContextualExpression(const HistoryType& History, const ReadType& Read,
	const FNiagaraVariable& Target, const UEdGraphPin* Default, const UNiagaraScriptVariable* Metadata,
	const TMap<FString, const UNiagaraScriptVariable*>& MetadataIndex,
	const TArray<const UNiagaraNodeFunctionCall*>& InitialCalls = {}, const FBindingDataSetResolver* ResolveDataSet = nullptr,
	const UNiagaraSystem* System = nullptr, bool HasEmitterContext = false, TOptional<ENiagaraScriptUsage> ExternalReadUsage = {})
{
	int32 LookupSteps = 0;
	auto ResolveRead = [&](const UEdGraphPin* ReadPin, const TArray<const UNiagaraNodeFunctionCall*>& Calls, FExpressionWriterContext& WriterContext, FString& Limitation) -> const UEdGraphPin*
	{
		const auto* Graph = ReadPin && ReadPin->GetOwningNode() ? ReadPin->GetOwningNode()->GetGraph() : nullptr;
		FString ExpectedAlias = Read.ReadPin.ModuleName.IsNone() ? FString() : Read.ReadPin.ModuleName.ToString();
		for (const auto* Call : Calls)
		{
			if (!Call || Call->GetFunctionName().IsEmpty() || ExpectedAlias.Len() > 2048)
			{ Limitation = TEXT("binding_expression_function_alias_unavailable_or_budget"); return nullptr; }
			ExpectedAlias = ExpectedAlias.IsEmpty() ? Call->GetFunctionName() : ExpectedAlias + TEXT(".") + Call->GetFunctionName();
			if (ExpectedAlias.Len() > 2048)
			{ Limitation = TEXT("binding_expression_function_alias_unavailable_or_budget"); return nullptr; }
		}
		// Mirrors native BuildCurrentAliases, but the pin must also match exactly
		// once in the selected graph. An alias alone never proves read identity.
		const FName ExpectedModule(*ExpectedAlias);
		const UEdGraphPin* Writer = nullptr; FName WriterModule; int32 ReadMatches = 0, MatchedIndex = INDEX_NONE; const ReadType* MatchedRead = nullptr;
		for (int32 VariableIndex = 0; VariableIndex < History.Variables.Num(); ++VariableIndex)
		{
			if (++LookupSteps > 32768) { Limitation = TEXT("binding_expression_history_lookup_budget_exceeded"); return nullptr; }
			if (!History.PerVariableReadHistory.IsValidIndex(VariableIndex) || History.Variables[VariableIndex].GetType() != Target.GetType()) continue;
			for (const auto& Dependency : History.PerVariableReadHistory[VariableIndex])
			{
				if (++LookupSteps > 32768) { Limitation = TEXT("binding_expression_history_lookup_budget_exceeded"); return nullptr; }
				if (Dependency.ReadPin.Pin != ReadPin || Dependency.ReadPin.ModuleName != ExpectedModule) continue;
				++ReadMatches; MatchedIndex = VariableIndex; MatchedRead = &Dependency; Writer = Dependency.PreviousWritePin.Pin;
				WriterModule = Dependency.PreviousWritePin.ModuleName;
				if (!Writer)
				{
					const auto Selection = InspectReadSelection(History, VariableIndex, Dependency);
					if (Selection->GetBoolField(TEXT("parameter_map_selection_verified"))
						&& Selection->GetStringField(TEXT("selection")) == TEXT("native_first_read_default"))
					{
						Writer = VFXForgeNiagaraStackAudit::FindReadDefaultPin(ReadPin);
						WriterModule = Dependency.ReadPin.ModuleName;
					}
				}
				const FString Name = History.Variables[VariableIndex].GetName().ToString();
				// Translator external/temporal providers can precede map writes.
				// Do not claim those chains from history alone.
				if ((!System && (Name.StartsWith(TEXT("Engine.")) || Name.StartsWith(TEXT("User."))))
					|| (!ResolveDataSet && (Name.Contains(TEXT(".Initial.")) || Name.Contains(TEXT(".Previous.")))))
				{ Limitation = TEXT("binding_expression_external_or_temporal_source_requires_translator_context"); return nullptr; }
			}
		}
		if (System && ReadMatches == 1 && MatchedRead && History.Variables.IsValidIndex(MatchedIndex))
		{
			const auto& Variable = History.Variables[MatchedIndex]; const FString Name = Variable.GetName().ToString();
			if (Name.StartsWith(TEXT("Engine.")) || Name.StartsWith(TEXT("User.")))
			{
				const auto* ProviderMetadata = MetadataIndex.FindRef(ReadPinKey(*ReadPin));
				const auto Usage = ExternalReadUsage.Get(History.OriginatingScriptUsage);
				if (!ExternalReadPrecedesOtherUsages(Variable, ProviderMetadata, System, Usage, HasEmitterContext))
				{ Limitation = TEXT("custom_external_provider_type_context_or_required_write_unverified"); return nullptr; }
				auto Proof = MakeShared<FJsonObject>(); Proof->SetBoolField(TEXT("read_source_resolved"), true);
				Proof->SetBoolField(TEXT("runtime_value_verified"), false); Proof->SetBoolField(TEXT("whole_source_chain_verified"), false);
				Proof->SetStringField(TEXT("variable"), Name); Proof->SetStringField(TEXT("type"), Variable.GetType().GetName());
				Proof->SetStringField(TEXT("read_node_id"), ReadPin->GetOwningNode()->NodeGuid.ToString()); Proof->SetStringField(TEXT("read_pin_id"), ReadPin->PinId.ToString());
				Proof->SetNumberField(TEXT("provider_usage"), static_cast<int32>(Usage)); Proof->SetStringField(TEXT("system_path"), System->GetPathName());
				Proof->SetObjectField(TEXT("provider_evidence"), Name.StartsWith(TEXT("Engine."))
					? VFXForgeNiagaraStackAudit::InspectEngineProvider(Variable, Usage, HasEmitterContext)
					: VFXForgeNiagaraStackAudit::InspectExternalDeclaration(System, Variable));
				WriterContext.ExternalSource = Proof; return nullptr;
			}
		}
		if (ResolveDataSet && ReadMatches == 1 && MatchedRead
			&& History.OriginatingScriptUsage == ENiagaraScriptUsage::ParticleUpdateScript && History.Variables.IsValidIndex(MatchedIndex))
		{
			const auto& Variable = History.Variables[MatchedIndex];
			const auto* Get = Cast<UNiagaraNode>(ReadPin->GetOwningNode());
			const auto* Map = Get ? VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*Get) : nullptr;
			const auto* Output = Map && Map->LinkedTo.Num() == 1 ? Map->LinkedTo[0] : nullptr;
			const auto* Root = Output ? Cast<UNiagaraNodeInput>(Output->GetOwningNode()) : nullptr;
			const auto* RootGraph = Graph; auto RootCalls = Calls;
			TArray<TSharedPtr<FJsonValue>> MapArguments;
			// Follow only exact required parameter-map arguments. A Set, ambiguous
			// link or optional/autobound input is not a root dataset witness.
			while (Root && !RootCalls.IsEmpty() && Root->Usage == ENiagaraInputNodeUsage::Parameter)
			{
				const auto* Caller = RootCalls.Last(); const UEdGraphPin* Argument = nullptr; int32 Matches = 0;
				if (MapArguments.Num() >= 8 || Root->GetGraph() != RootGraph || !Caller || SelectedCallGraph(Caller) != RootGraph
					|| !Root->IsRequired() || Root->CanAutoBind() || Root->Pins.Num() != 1 || Root->Pins[0] != Output
					|| Root->Input.GetType() != FNiagaraTypeDefinition::GetParameterMapDef()
					|| Root->GetDesiredEnabledState() != ENodeEnabledState::Enabled || !Map || Map->bOrphanedPin
					|| Map->LinkedTo.Num() != 1 || Map->LinkedTo[0] != Output || !Output || Output->bOrphanedPin
					|| Output->Direction != EGPD_Output || !Output->LinkedTo.Contains(Map)) break;
				for (const auto* Candidate : Caller->Pins)
					if (Candidate && Candidate->Direction == EGPD_Input && Candidate->PinName == Root->Input.GetName()) { Argument = Candidate; ++Matches; }
				if (Matches != 1 || !Argument || Argument->bOrphanedPin || Argument->LinkedTo.Num() != 1
					|| UEdGraphSchema_Niagara::PinToTypeDefinition(Argument) != FNiagaraTypeDefinition::GetParameterMapDef()) break;
				const auto* Source = Argument->LinkedTo[0];
				if (!Source || Source->Direction != EGPD_Output || Source->bOrphanedPin || !Source->LinkedTo.Contains(Argument)
					|| UEdGraphSchema_Niagara::PinToTypeDefinition(Source) != FNiagaraTypeDefinition::GetParameterMapDef()
					|| !Source->GetOwningNode() || Source->GetOwningNode()->GetGraph() != Caller->GetGraph()) break;
				auto Boundary = MakeShared<FJsonObject>(); Boundary->SetStringField(TEXT("call_node_id"), Caller->NodeGuid.ToString());
				Boundary->SetStringField(TEXT("body_input_node_id"), Root->NodeGuid.ToString()); Boundary->SetStringField(TEXT("body_output_pin_id"), Output->PinId.ToString());
				Boundary->SetStringField(TEXT("caller_argument_pin_id"), Argument->PinId.ToString()); Boundary->SetStringField(TEXT("caller_source_pin_id"), Source->PinId.ToString());
				Boundary->SetStringField(TEXT("selected_script_version"), Caller->SelectedScriptVersion.ToString()); MapArguments.Add(MakeShared<FJsonValueObject>(Boundary));
				RootCalls.Pop(); RootGraph = Caller->GetGraph(); Map = Argument; Output = Source;
				Root = Cast<UNiagaraNodeInput>(Source->GetOwningNode());
			}
			if (Variable.GetName().ToString().StartsWith(TEXT("Particles.")) && Variable.GetName() != TEXT("Particles.ID")
				&& Variable.GetName() != TEXT("Particles.UniqueID") && Get && Get->GetGraph() == Graph
				&& Get->GetDesiredEnabledState() == ENodeEnabledState::Enabled && ReadPin->Direction == EGPD_Output && !ReadPin->bOrphanedPin
				&& Map && Map->Direction == EGPD_Input && !Map->bOrphanedPin && Root && Root->GetGraph() == RootGraph
				&& Output->Direction == EGPD_Output && !Output->bOrphanedPin && Output->LinkedTo.Contains(Map)
				&& UEdGraphSchema_Niagara::PinToTypeDefinition(Map) == FNiagaraTypeDefinition::GetParameterMapDef()
				&& Root->GetDesiredEnabledState() == ENodeEnabledState::Enabled
				&& ((RootCalls.IsEmpty() && Root->Usage == ENiagaraInputNodeUsage::Parameter)
					|| (Root->Usage == ENiagaraInputNodeUsage::TranslatorConstant && Root->Input == TRANSLATOR_PARAM_BEGIN_DEFAULTS))
				&& Root->Input.GetType() == FNiagaraTypeDefinition::GetParameterMapDef() && Root->Pins.Num() == 1 && Root->Pins[0] == Output)
			{
				const auto Alias = VFXForgeNiagaraStackAudit::InspectTemporalAlias(Variable, History.Variables, History.OriginatingScriptUsage);
				const auto Proof = ComposeExpressionDataSetSource(Variable, History.UsageGuid, Alias, (*ResolveDataSet)(Variable));
				if (Proof->GetBoolField(TEXT("read_source_resolved")))
				{
					Proof->SetStringField(TEXT("read_node_id"), Get->NodeGuid.ToString()); Proof->SetStringField(TEXT("read_pin_id"), ReadPin->PinId.ToString());
					Proof->SetStringField(TEXT("root_input_node_id"), Root->NodeGuid.ToString()); Proof->SetStringField(TEXT("root_input_pin_id"), Output->PinId.ToString());
					Proof->SetStringField(TEXT("root_input_kind"), Root->Usage == ENiagaraInputNodeUsage::TranslatorConstant ? TEXT("native_begin_defaults_active_stage") : TEXT("native_stage_parameter_input"));
					Proof->SetArrayField(TEXT("parameter_map_arguments"), MapArguments);
					WriterContext.DataSetSource = Proof; return nullptr;
				}
				Proof->TryGetStringField(TEXT("limitation"), Limitation); return nullptr;
			}
		}
		const auto* Node = Writer ? Cast<UNiagaraNode>(Writer->GetOwningNode()) : nullptr;
		if (ReadMatches == 1 && Node && Node->GetGraph() == Graph
			&& Node->GetClass()->GetFName() == TEXT("NiagaraNodeParameterMapGet") && WriterModule == ExpectedModule
			&& Node->GetDesiredEnabledState() == ENodeEnabledState::Enabled && Writer->Direction == EGPD_Input && !Writer->bOrphanedPin
			&& UEdGraphSchema_Niagara::PinToTypeDefinition(Writer) == Target.GetType())
		{
			// Native may introduce a default as the previous write. Recover the
			// exact output/default pair and original metadata; never parse a Binding
			// pin as a literal or borrow another occurrence's default.
			const UEdGraphPin* SourceRead = nullptr; int32 Pairs = 0;
			for (const auto* Candidate : Node->Pins)
				if (Candidate && Candidate->Direction == EGPD_Output
					&& VFXForgeNiagaraStackAudit::FindReadDefaultPin(Candidate) == Writer)
				{ SourceRead = Candidate; ++Pairs; }
			const auto* SourceMetadata = Pairs == 1 ? MetadataIndex.FindRef(ReadPinKey(*SourceRead)) : nullptr;
			if (!SourceMetadata || SourceMetadata->Variable.GetType() != Target.GetType()
				|| SourceMetadata->Variable.GetName() != SourceRead->PinName)
			{ Limitation = TEXT("binding_expression_default_pair_or_metadata_unverified"); return nullptr; }
			// Duplication/PostLoad can repair a broken persistent pair. Such a
			// repair in the temporary graph is not evidence for the source asset.
			const auto* OriginalGraph = SourceMetadata->GetTypedOuter<UNiagaraGraph>();
			const UEdGraphPin* OriginalRead = nullptr; int32 OriginalMatches = 0;
			if (OriginalGraph && OriginalGraph->Nodes.Num() <= 4096)
				for (const UEdGraphNode* OriginalNode : OriginalGraph->Nodes)
				{
					if (++LookupSteps > 32768) { Limitation = TEXT("binding_expression_history_lookup_budget_exceeded"); return nullptr; }
					if (!OriginalNode || OriginalNode->NodeGuid != Node->NodeGuid) continue;
					for (const auto* OriginalPin : OriginalNode->Pins)
					{
						if (++LookupSteps > 32768) { Limitation = TEXT("binding_expression_history_lookup_budget_exceeded"); return nullptr; }
						if (OriginalPin && OriginalPin->PinId == SourceRead->PinId) { OriginalRead = OriginalPin; ++OriginalMatches; }
					}
				}
			const auto* OriginalDefault = OriginalMatches == 1 ? VFXForgeNiagaraStackAudit::FindReadDefaultPin(OriginalRead) : nullptr;
			if (!OriginalDefault || OriginalDefault->PinId != Writer->PinId || OriginalDefault->PersistentGuid != Writer->PersistentGuid
				|| OriginalRead->PersistentGuid != SourceRead->PersistentGuid)
			{ Limitation = TEXT("binding_expression_original_default_pair_unverified_or_repaired_on_copy"); return nullptr; }
			if (SourceMetadata->DefaultMode == ENiagaraDefaultMode::Binding)
			{
				// Do not recurse through arbitrary metadata bindings: native translator
				// reads the bound target without its graph default metadata. Accept only
				// a target writer upstream at this exact occurrence. Its expression
				// returns to the same traversal, sharing active pins and all budgets.
				if (!MatchedRead || SourceRead != ReadPin)
				{ Limitation = TEXT("binding_expression_binding_default_occurrence_unverified"); return nullptr; }
				int64 Work = History.Variables.Num() + Graph->Nodes.Num();
				for (const auto& Reads : History.PerVariableReadHistory) Work += Reads.Num();
				for (const auto& Writes : History.PerVariableWriteHistory) Work += Writes.Num();
				for (const UEdGraphNode* GraphNode : Graph->Nodes) if (GraphNode) Work += GraphNode->Pins.Num();
				if (Work > 32768 - LookupSteps)
				{ Limitation = TEXT("binding_expression_history_lookup_budget_exceeded"); return nullptr; }
				LookupSteps += static_cast<int32>(Work);
				const auto Bound = InspectBindingRead(History, *MatchedRead, Writer, SourceMetadata, nullptr, false, MetadataIndex, true);
				if (!Bound->GetBoolField(TEXT("binding_prior_writer_identity_verified")))
				{ Limitation = TEXT("binding_expression_nested_binding_requires_prior_writer"); return nullptr; }
				const UEdGraphPin* Literal = nullptr; int32 LiteralMatches = 0;
				for (const UEdGraphNode* GraphNode : Graph->Nodes)
					if (GraphNode && GraphNode->NodeGuid.ToString() == Bound->GetStringField(TEXT("prior_writer_node_id")))
						for (const auto* Pin : GraphNode->Pins)
							if (Pin && Pin->PinId.ToString() == Bound->GetStringField(TEXT("prior_writer_pin_id"))) { Literal = Pin; ++LiteralMatches; }
				if (LiteralMatches != 1 || !Literal || (Literal->LinkedTo.IsEmpty() && !Bound->GetBoolField(TEXT("binding_prior_literal_write_verified"))))
				{ Limitation = TEXT("binding_expression_nested_literal_identity_unverified"); return nullptr; }
				WriterContext.Calls = Calls; WriterContext.BindingSource = Bound;
				return Literal;
			}
			if (SourceMetadata->DefaultMode == ENiagaraDefaultMode::Value)
			{
				if (!VFXForgeNiagaraStackAudit::InspectScalarDefault(Target, Writer, SourceMetadata)->GetBoolField(TEXT("value_default_verified")))
				{ Limitation = TEXT("binding_expression_prior_value_default_invalid"); return nullptr; }
			}
			else if (SourceMetadata->DefaultMode != ENiagaraDefaultMode::Custom)
			{ Limitation = TEXT("binding_expression_prior_binding_or_required_default_chain_unresolved"); return nullptr; }
			WriterContext.Calls = Calls;
			return Writer;
		}
		if (ReadMatches != 1 || !Node || Writer->Direction != EGPD_Input || Writer->bOrphanedPin
			|| Node->GetClass()->GetFName() != TEXT("NiagaraNodeParameterMapSet") || Node->GetDesiredEnabledState() != ENodeEnabledState::Enabled
			|| UEdGraphSchema_Niagara::PinToTypeDefinition(Writer) != Target.GetType())
		{ Limitation = TEXT("binding_expression_exact_prior_map_writer_unresolved_or_ambiguous"); return nullptr; }
		// Also require the writer on this Get's own upstream map chain.
		// Native write history from a sibling branch alone is insufficient.
		const auto* Upstream = Cast<UNiagaraNode>(ReadPin->GetOwningNode());
		const UEdGraphPin* TraversedOutput = nullptr; const UEdGraphPin* SelectedBodyInput = nullptr;
		WriterContext.Calls = Calls;
		TSet<FString> MapSeen; bool FoundWriter = false;
		for (int32 Step = 0; Step < 128 && Upstream; ++Step)
		{
			FString ContextKey = Upstream->GetPathName();
			for (const auto* Frame : WriterContext.Calls) ContextKey += TEXT("/") + Frame->NodeGuid.ToString();
			if (Upstream->GetGraph() != Graph || MapSeen.Contains(ContextKey)) break;
			MapSeen.Add(ContextKey);
			if (Upstream == Node)
			{
				FString SourceAlias = Read.ReadPin.ModuleName.IsNone() ? FString() : Read.ReadPin.ModuleName.ToString();
				for (const auto* Frame : WriterContext.Calls) SourceAlias = SourceAlias.IsEmpty() ? Frame->GetFunctionName() : SourceAlias + TEXT(".") + Frame->GetFunctionName();
				if (FName(*SourceAlias) != WriterModule)
				{ Limitation = TEXT("binding_expression_map_writer_native_context_mismatch"); return nullptr; }
				FoundWriter = true; break;
			}
			if (const auto* MapInputNode = Cast<UNiagaraNodeInput>(Upstream))
			{
				if (WriterContext.Calls.IsEmpty() || MapInputNode->GetDesiredEnabledState() != ENodeEnabledState::Enabled
					|| MapInputNode->Usage != ENiagaraInputNodeUsage::Parameter || !MapInputNode->IsRequired()
					|| MapInputNode->CanAutoBind() || MapInputNode->Input.GetType() != FNiagaraTypeDefinition::GetParameterMapDef()
					|| MapInputNode->Pins.Num() != 1 || MapInputNode->Pins[0]->Direction != EGPD_Output || MapInputNode->Pins[0]->bOrphanedPin)
				{ Limitation = TEXT("binding_expression_map_argument_context_or_exposure_unverified"); return nullptr; }
				const auto* Caller = WriterContext.Calls.Last(); const UEdGraphPin* Argument = nullptr; int32 Matches = 0;
				if (SelectedCallGraph(Caller) != Graph)
				{ Limitation = TEXT("binding_expression_map_argument_selected_graph_mismatch"); return nullptr; }
				for (const auto* Candidate : Caller->Pins)
					if (Candidate && Candidate->Direction == EGPD_Input && Candidate->PinName == MapInputNode->Input.GetName()) { Argument = Candidate; ++Matches; }
				if (Matches != 1 || !Argument || Argument->bOrphanedPin || Argument->LinkedTo.Num() != 1
					|| UEdGraphSchema_Niagara::PinToTypeDefinition(Argument) != FNiagaraTypeDefinition::GetParameterMapDef())
				{ Limitation = TEXT("binding_expression_map_argument_identity_or_link_unverified"); return nullptr; }
				const auto* Source = Argument->LinkedTo[0];
				if (!Source || Source->Direction != EGPD_Output || Source->bOrphanedPin || !Source->LinkedTo.Contains(Argument)
					|| UEdGraphSchema_Niagara::PinToTypeDefinition(Source) != FNiagaraTypeDefinition::GetParameterMapDef()
					|| !Source->GetOwningNode() || Source->GetOwningNode()->GetGraph() != Caller->GetGraph())
				{ Limitation = TEXT("binding_expression_map_argument_foreign_or_invalid_link"); return nullptr; }
				WriterContext.Calls.Pop(); ++WriterContext.InputBoundaries;
				Graph = Caller->GetGraph(); Upstream = Cast<UNiagaraNode>(Source->GetOwningNode());
				TraversedOutput = Source;
				continue;
			}
			if (const auto* Provider = Cast<UNiagaraNodeFunctionCall>(Upstream))
			{
				const auto* Body = SelectedCallGraph(Provider);
				const auto ProviderUsage = Provider->GetCalledUsage();
				if (!Provider->FunctionScript || (ProviderUsage != ENiagaraScriptUsage::Function && ProviderUsage != ENiagaraScriptUsage::Module)
					|| Provider->GetDesiredEnabledState() != ENodeEnabledState::Enabled || !Body || Body->Nodes.Num() > 128
					|| WriterContext.Calls.Num() >= 8 || Body == Default->GetOwningNode()->GetGraph())
				{ Limitation = TEXT("binding_expression_map_output_provider_unsupported_or_budget"); return nullptr; }
				for (const auto* Frame : WriterContext.Calls)
					if (SelectedCallGraph(Frame) == Body)
					{ Limitation = TEXT("binding_expression_map_output_recursive_graph"); return nullptr; }
				const UEdGraphPin* MapOutput = TraversedOutput; int32 CallMatches = 0, CallOutputs = 0, BodyOutputs = 0;
				const UNiagaraNodeOutput* BodyOutput = nullptr;
				for (const auto* Pin : Provider->Pins) if (Pin && Pin->Direction == EGPD_Output)
				{
					++CallOutputs;
					if (MapOutput && Pin->PinName == MapOutput->PinName) ++CallMatches;
				}
				for (const UEdGraphNode* Candidate : Body->Nodes) if (const auto* Output = Cast<UNiagaraNodeOutput>(Candidate)) { BodyOutput = Output; ++BodyOutputs; }
				if (CallOutputs < 1 || CallOutputs > 16 || CallMatches != 1 || !MapOutput || MapOutput->GetOwningNode() != Provider
					|| MapOutput->Direction != EGPD_Output || MapOutput->bOrphanedPin || UEdGraphSchema_Niagara::PinToTypeDefinition(MapOutput) != FNiagaraTypeDefinition::GetParameterMapDef()
					|| BodyOutputs != 1 || !BodyOutput || BodyOutput->GetUsage() != ProviderUsage || BodyOutput->Outputs.Num() != CallOutputs
					|| BodyOutput->Pins.Num() != BodyOutput->Outputs.Num())
				{ Limitation = TEXT("binding_expression_map_output_identity_or_type_unverified"); return nullptr; }
				int32 SelectedIndex = INDEX_NONE, Matches = 0; SelectedBodyInput = nullptr;
				for (int32 At = 0; At < BodyOutput->Outputs.Num(); ++At)
				{
					const auto& Variable = BodyOutput->Outputs[At]; const auto* Pin = BodyOutput->Pins[At];
					if (!Pin || Pin->Direction != EGPD_Input || Pin->bOrphanedPin || Pin->PinName != Variable.GetName()
						|| UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) != Variable.GetType())
					{ Limitation = TEXT("binding_expression_map_output_body_pin_contract_unverified"); return nullptr; }
					if (Variable.GetName() == MapOutput->PinName)
					{
						++Matches; SelectedIndex = At; SelectedBodyInput = Pin;
						if (Variable.GetType() != FNiagaraTypeDefinition::GetParameterMapDef())
						{ Limitation = TEXT("binding_expression_map_output_body_pin_contract_unverified"); return nullptr; }
					}
				}
				if (Matches != 1) { Limitation = TEXT("binding_expression_map_output_selection_missing_or_ambiguous"); return nullptr; }
				auto Selection = MakeShared<FJsonObject>(); Selection->SetStringField(TEXT("call_node_id"), Provider->NodeGuid.ToString());
				Selection->SetStringField(TEXT("caller_output_pin_id"), MapOutput->PinId.ToString()); Selection->SetStringField(TEXT("body_input_pin_id"), SelectedBodyInput->PinId.ToString());
				Selection->SetStringField(TEXT("output_name"), MapOutput->PinName.ToString()); Selection->SetNumberField(TEXT("output_index"), SelectedIndex);
				Selection->SetNumberField(TEXT("output_count"), CallOutputs); WriterContext.OutputSelections.Add(MakeShared<FJsonValueObject>(Selection));
				WriterContext.Calls.Add(Provider); ++WriterContext.OutputBoundaries;
				Graph = Body; Upstream = BodyOutput;
				continue;
			}
			const auto* BodyOutput = Cast<UNiagaraNodeOutput>(Upstream);
			const bool VerifiedOutput = BodyOutput && !WriterContext.Calls.IsEmpty()
				&& BodyOutput->GetUsage() == WriterContext.Calls.Last()->GetCalledUsage()
				&& SelectedCallGraph(WriterContext.Calls.Last()) == Graph;
			if (Upstream != ReadPin->GetOwningNode() && (Upstream->GetClass()->GetFName() != TEXT("NiagaraNodeParameterMapSet")
				|| Upstream->GetDesiredEnabledState() != ENodeEnabledState::Enabled) && !VerifiedOutput) break;
			const auto* Input = VerifiedOutput ? SelectedBodyInput : VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*Upstream);
			SelectedBodyInput = nullptr;
			if (!Input || Input->LinkedTo.Num() != 1) break;
			const auto* Output = Input->LinkedTo[0];
			if (!Output || Output->Direction != EGPD_Output || !Output->LinkedTo.Contains(Input) || Output->bOrphanedPin
				|| UEdGraphSchema_Niagara::PinToTypeDefinition(Output) != FNiagaraTypeDefinition::GetParameterMapDef()) break;
			Upstream = Cast<UNiagaraNode>(Output->GetOwningNode());
			TraversedOutput = Output;
		}
		if (!FoundWriter) { Limitation = TEXT("binding_expression_writer_not_on_verified_upstream_map_chain"); return nullptr; }
		return Writer;
	};
	return InspectExpressionDependencies(Target, Default, Metadata, ResolveRead, InitialCalls);
}

// Native HandleVariableRead records a Binding dependency as a synthetic read on
// the default INPUT pin. Its PreviousWritePin is deliberately not populated.
// Match that exact occurrence; a write elsewhere in the completed history may
// be later than this read and must never serve as source evidence here.
template<typename HistoryType, typename ReadType>
TSharedRef<FJsonObject> InspectBindingRead(const HistoryType& History, const ReadType& Read, const UEdGraphPin* Default,
	const UNiagaraScriptVariable* Metadata, const UNiagaraSystem* System, bool HasEmitterContext,
	const TMap<FString, const UNiagaraScriptVariable*>& MetadataIndex, bool LiteralWriterOnly,
	TOptional<ENiagaraScriptUsage> ExternalReadUsage)
{
	auto Report = MakeShared<FJsonObject>();
	Report->SetBoolField(TEXT("binding_target_verified"), false);
	Report->SetBoolField(TEXT("binding_source_declaration_verified"), false);
	Report->SetBoolField(TEXT("binding_prior_literal_write_verified"), false);
	Report->SetBoolField(TEXT("binding_prior_writer_identity_verified"), false);
	Report->SetBoolField(TEXT("binding_prior_source_dependencies_verified"), false);
	Report->SetBoolField(TEXT("binding_root_map_input_verified"), false);
	Report->SetBoolField(TEXT("whole_source_chain_verified"), false);
	Report->SetStringField(TEXT("classification"), TEXT("unknown"));
	Report->SetStringField(TEXT("scope"), TEXT("native_binding_read_and_external_declaration_not_full_source_precedence"));
	if (!Metadata || Metadata->DefaultMode != ENiagaraDefaultMode::Binding)
	{ Report->SetStringField(TEXT("limitation"), TEXT("not_binding_or_unique_metadata_unavailable")); return Report; }
	Report->SetStringField(TEXT("declared_binding"), Metadata->DefaultBinding.GetName().ToString());
	if (!Metadata->DefaultBinding.IsValid())
	{ Report->SetStringField(TEXT("limitation"), TEXT("binding_name_unavailable")); return Report; }
	if (!Default || !Read.ReadPin.Pin || Read.ReadPin.Pin->Direction != EGPD_Output || Default->Direction != EGPD_Input
		|| Default->GetOwningNode() != Read.ReadPin.Pin->GetOwningNode())
	{ Report->SetStringField(TEXT("limitation"), TEXT("binding_default_occurrence_not_identified")); return Report; }
	FNiagaraVariable Bound(Metadata->Variable.GetType(), Metadata->DefaultBinding.GetName());
	// Same legacy vector-to-position adaptation as native HandleVariableRead.
	if (FNiagaraConstants::GetOldPositionTypeVariables().Contains(Bound)) Bound.SetType(FNiagaraTypeDefinition::GetPositionDef());
	if (const auto* Graph = Cast<UNiagaraGraph>(Read.ReadPin.Pin->GetOwningNode()->GetGraph()))
	{
		// GetDefaultMode is not exported. Read the exact native compilation-copy
		// metadata through its reflected array; never substitute source metadata.
		FNiagaraScriptVariableBinding NativeBinding; TOptional<ENiagaraDefaultMode> NativeMode;
		Report->SetBoolField(TEXT("native_graph_is_compilation_copy"), Graph->IsCompilationCopy());
		Report->SetStringField(TEXT("native_graph_path"), Graph->GetPathName());
		const auto* Property = FindFProperty<FArrayProperty>(Graph->GetClass(), TEXT("CompilationScriptVariables"));
		const auto* Inner = Property ? CastField<FStructProperty>(Property->Inner) : nullptr;
		Report->SetBoolField(TEXT("native_metadata_array_property_available"), Property != nullptr);
		Report->SetNumberField(TEXT("native_metadata_cpp_size"), sizeof(FNiagaraScriptVariableData));
		if (Inner)
		{
			Report->SetStringField(TEXT("native_metadata_struct_name"), Inner->Struct->GetName());
			Report->SetNumberField(TEXT("native_metadata_reflected_size"), Inner->Struct->GetStructureSize());
		}
		if (Graph->IsCompilationCopy() && Inner && Inner->Struct->GetFName() == TEXT("NiagaraScriptVariableData")
			&& Inner->Struct->GetStructureSize() == sizeof(FNiagaraScriptVariableData))
		{
			FScriptArrayHelper Values(Property, Property->ContainerPtrToValuePtr<void>(Graph)); int32 Matches = 0;
			Report->SetNumberField(TEXT("native_metadata_count"), Values.Num());
			TArray<TSharedPtr<FJsonValue>> NamedCandidates;
			if (Values.Num() <= 4096) for (int32 At = 0; At < Values.Num(); ++At)
			{
				const auto& Value = *reinterpret_cast<const FNiagaraScriptVariableData*>(Values.GetRawPtr(At));
				if (Value.Variable.GetName() == Metadata->Variable.GetName() && NamedCandidates.Num() < 10)
				{
					auto Item = MakeShared<FJsonObject>(); Item->SetStringField(TEXT("variable"), Value.Variable.GetName().ToString());
					Item->SetStringField(TEXT("type"), Value.Variable.GetType().GetName()); Item->SetNumberField(TEXT("default_mode"), static_cast<int32>(Value.DefaultMode));
					Item->SetStringField(TEXT("binding"), Value.DefaultBinding.GetName().ToString()); NamedCandidates.Add(MakeShared<FJsonValueObject>(Item));
				}
				if (Value.Variable.GetName() == Metadata->Variable.GetName() && Value.Variable.GetType() == Metadata->Variable.GetType())
				{ ++Matches; NativeMode = Value.DefaultMode; NativeBinding = Value.DefaultBinding; }
			}
			if (Matches != 1) { NativeMode.Reset(); NativeBinding = FNiagaraScriptVariableBinding(); }
			Report->SetNumberField(TEXT("native_metadata_exact_matches"), Matches);
			Report->SetArrayField(TEXT("native_metadata_name_candidates"), NamedCandidates);
		}
		else if (!Graph->IsCompilationCopy())
		{
			// Native GetDefaultMode falls back to this graph's own metadata map.
			// It is not the original graph metadata index supplied by the caller.
			if (const auto* Value = Graph->GetAllMetaData().FindRef(Metadata->Variable).Get())
			{ NativeMode = Value->DefaultMode; NativeBinding = Value->DefaultBinding; }
		}
		Report->SetBoolField(TEXT("native_graph_default_mode_available"), NativeMode.IsSet());
		if (NativeMode.IsSet()) Report->SetNumberField(TEXT("native_graph_default_mode"), static_cast<int32>(NativeMode.GetValue()));
		Report->SetStringField(TEXT("native_graph_binding_target"), NativeBinding.GetName().ToString());
	}
	int32 Match = INDEX_NONE, Matches = 0;
	for (int32 Index = 0; Index < History.Variables.Num(); ++Index)
	{
		if (!History.PerVariableReadHistory.IsValidIndex(Index) || !History.VariablesWithOriginalAliasesIntact.IsValidIndex(Index)) continue;
		const auto& Original = History.VariablesWithOriginalAliasesIntact[Index];
		if (Original.GetName() != Bound.GetName() || Original.GetType() != Bound.GetType()) continue;
		for (const auto& Dependency : History.PerVariableReadHistory[Index])
			if (Dependency.ReadPin.Pin == Default && Dependency.ReadPin.ModuleName == Read.ReadPin.ModuleName)
			{ Match = Index; ++Matches; }
	}
	Report->SetNumberField(TEXT("native_binding_read_matches"), Matches);
	if (Matches != 1)
	{
		Report->SetStringField(TEXT("limitation"), Matches == 0 ? TEXT("native_binding_read_not_observed") : TEXT("native_binding_occurrence_ambiguous"));
		Report->SetStringField(TEXT("expected_default_pin_id"), Default->PinId.ToString());
		Report->SetStringField(TEXT("expected_module_name"), Read.ReadPin.ModuleName.ToString());
		TArray<TSharedPtr<FJsonValue>> Candidates; int32 TargetOccurrences = 0;
		for (int32 At = 0; At < History.Variables.Num(); ++At)
		{
			if (!History.PerVariableReadHistory.IsValidIndex(At) || History.Variables[At].GetName() != Bound.GetName()) continue;
			for (const auto& Dependency : History.PerVariableReadHistory[At])
			{
				++TargetOccurrences; if (Candidates.Num() >= 10) continue;
				auto Candidate = MakeShared<FJsonObject>(); Candidate->SetStringField(TEXT("variable"), History.Variables[At].GetName().ToString());
				Candidate->SetStringField(TEXT("type"), History.Variables[At].GetType().GetName()); Candidate->SetStringField(TEXT("module_name"), Dependency.ReadPin.ModuleName.ToString());
				Candidate->SetBoolField(TEXT("exact_default_pin"), Dependency.ReadPin.Pin == Default);
				if (const auto* Pin = Dependency.ReadPin.Pin)
				{ Candidate->SetStringField(TEXT("pin_id"), Pin->PinId.ToString()); Candidate->SetNumberField(TEXT("pin_direction"), static_cast<int32>(Pin->Direction)); }
				Candidates.Add(MakeShared<FJsonValueObject>(Candidate));
			}
		}
		Report->SetNumberField(TEXT("target_read_occurrence_count"), TargetOccurrences);
		Report->SetArrayField(TEXT("target_read_identity_candidates"), Candidates);
		Report->SetBoolField(TEXT("identity_candidates_truncated"), TargetOccurrences > Candidates.Num());
		return Report;
	}
	const auto& Target = History.Variables[Match];
	Report->SetBoolField(TEXT("binding_target_verified"), true);
	Report->SetStringField(TEXT("resolved_binding_variable"), Target.GetName().ToString());
	Report->SetStringField(TEXT("resolved_binding_type"), Target.GetType().GetName());
	Report->SetStringField(TEXT("default_pin_id"), Default->PinId.ToString());
	// An imported emitter occurrence has a verified child usage, distinct from
	// the parent system history which still owns write ordering.
	const auto ProviderUsage = ExternalReadUsage.Get(History.OriginatingScriptUsage);
	Report->SetNumberField(TEXT("provider_usage"), static_cast<int32>(ProviderUsage));
	Report->SetNumberField(TEXT("parent_history_usage"), static_cast<int32>(History.OriginatingScriptUsage));
	Report->SetBoolField(TEXT("provider_has_emitter_context"), HasEmitterContext);
	const auto Provider = VFXForgeNiagaraStackAudit::InspectEngineProvider(Target, ProviderUsage, HasEmitterContext);
	const auto Declaration = VFXForgeNiagaraStackAudit::InspectExternalDeclaration(System, Target);
	Report->SetObjectField(TEXT("engine_provider"), Provider);
	Report->SetObjectField(TEXT("external_declaration"), Declaration);
	const bool External = Provider->GetBoolField(TEXT("provider_declaration_verified"))
		|| (Target.GetName().ToString().StartsWith(TEXT("User.")) && Declaration->GetBoolField(TEXT("declaration_verified")));
	Report->SetBoolField(TEXT("binding_source_declaration_verified"), External);
	// A synthetic Binding read deliberately has no PreviousWritePin. Prove a
	// local writer by BOTH its upstream parameter-map edge and native history,
	// not by a write appearing somewhere in the completed variable history.
	// Follow the exact selected map output through Function/Module providers.
	// Native write identity must include each entered call's module alias.
	if (!External && History.PerVariableWriteHistory.IsValidIndex(Match))
	{
		const UNiagaraNode* Current = Cast<UNiagaraNode>(Read.ReadPin.Pin->GetOwningNode());
		if (!Current || History.PerVariableWriteHistory[Match].Num() > 4096)
		{ Report->SetStringField(TEXT("limitation"), TEXT("binding_writer_history_budget_or_read_node_invalid")); return Report; }
		const auto* Graph = Current->GetGraph(); TSet<FString> Seen;
		TArray<const UNiagaraNodeFunctionCall*> WriterCalls;
		TArray<TSharedPtr<FJsonValue>> OutputSelections;
		const UEdGraphPin* SelectedMapInput = nullptr;
		FString WriteLimitation = TEXT("binding_upstream_writer_not_observed");
		for (int32 Step = 0; Step < 128; ++Step)
		{
			FString ContextKey = Current ? Current->GetPathName() : FString();
			for (const auto* Call : WriterCalls) ContextKey += TEXT("/") + Call->NodeGuid.ToString();
			if (!Current || Current->GetGraph() != Graph || Seen.Contains(ContextKey))
			{ WriteLimitation = TEXT("binding_map_chain_cycle_or_foreign_graph"); break; }
			Seen.Add(ContextKey);
			const auto* MapInput = SelectedMapInput ? SelectedMapInput : VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*Current);
			SelectedMapInput = nullptr;
			if (!MapInput || MapInput->LinkedTo.IsEmpty()) break;
			if (MapInput->GetOwningNode() != Current || MapInput->Direction != EGPD_Input || MapInput->bOrphanedPin
				|| UEdGraphSchema_Niagara::PinToTypeDefinition(MapInput) != FNiagaraTypeDefinition::GetParameterMapDef())
			{ WriteLimitation = TEXT("binding_map_chain_input_identity_or_type_unverified"); break; }
			const auto* MapOutput = MapInput->LinkedTo[0];
			if (MapInput->LinkedTo.Num() != 1 || !MapOutput || MapOutput->Direction != EGPD_Output
				|| !MapOutput->LinkedTo.Contains(MapInput) || MapOutput->bOrphanedPin
				|| UEdGraphSchema_Niagara::PinToTypeDefinition(MapOutput) != FNiagaraTypeDefinition::GetParameterMapDef())
			{ WriteLimitation = TEXT("binding_map_chain_ambiguous_or_invalid_link"); break; }
			Current = Cast<UNiagaraNode>(MapOutput->GetOwningNode());
			if (const auto* MapProvider = Cast<UNiagaraNodeFunctionCall>(Current))
			{
				const auto* Body = SelectedCallGraph(MapProvider); const auto Usage = MapProvider->GetCalledUsage();
				bool Recursive = Body == Read.ReadPin.Pin->GetOwningNode()->GetGraph();
				for (const auto* Call : WriterCalls) Recursive |= SelectedCallGraph(Call) == Body;
				if (!MapProvider->FunctionScript || !Body || Body->Nodes.Num() > 128 || WriterCalls.Num() >= 8 || Recursive
					|| (Usage != ENiagaraScriptUsage::Function && Usage != ENiagaraScriptUsage::Module)
					|| MapProvider->GetGraph() != Graph || MapProvider->GetDesiredEnabledState() != ENodeEnabledState::Enabled)
				{ WriteLimitation = TEXT("binding_map_output_provider_context_unsupported_recursive_or_budget"); break; }
				int32 CallOutputs = 0, CallMatches = 0, BodyOutputs = 0, BoundaryMatches = 0, SelectedIndex = INDEX_NONE;
				const UNiagaraNodeOutput* BodyOutput = nullptr;
				for (const auto* Pin : MapProvider->Pins) if (Pin && Pin->Direction == EGPD_Output)
				{ ++CallOutputs; if (Pin->PinName == MapOutput->PinName) ++CallMatches; }
				for (const UEdGraphNode* Node : Body->Nodes) if (const auto* Output = Cast<UNiagaraNodeOutput>(Node)) { BodyOutput = Output; ++BodyOutputs; }
				if (CallOutputs < 1 || CallOutputs > 16 || CallMatches != 1 || BodyOutputs != 1 || !BodyOutput
					|| BodyOutput->GetDesiredEnabledState() != ENodeEnabledState::Enabled || BodyOutput->GetUsage() != Usage
					|| BodyOutput->Outputs.Num() != CallOutputs || BodyOutput->Pins.Num() != CallOutputs)
				{ WriteLimitation = TEXT("binding_map_output_identity_or_usage_unverified"); break; }
				bool PinsValid = true;
				for (int32 At = 0; At < BodyOutput->Outputs.Num(); ++At)
				{
					const auto& Variable = BodyOutput->Outputs[At]; const auto* Pin = BodyOutput->Pins[At];
					PinsValid &= Pin && Pin->Direction == EGPD_Input && !Pin->bOrphanedPin && Pin->PinName == Variable.GetName()
						&& UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == Variable.GetType();
					if (Variable.GetName() == MapOutput->PinName)
					{ ++BoundaryMatches; SelectedIndex = At; SelectedMapInput = Pin; PinsValid &= Variable.GetType() == FNiagaraTypeDefinition::GetParameterMapDef(); }
				}
				if (!PinsValid || BoundaryMatches != 1)
				{ WriteLimitation = TEXT("binding_map_output_body_pin_selection_missing_ambiguous_or_type_mismatch"); break; }
				auto Selection = MakeShared<FJsonObject>(); Selection->SetStringField(TEXT("call_node_id"), MapProvider->NodeGuid.ToString());
				Selection->SetStringField(TEXT("caller_output_pin_id"), MapOutput->PinId.ToString()); Selection->SetStringField(TEXT("body_input_pin_id"), SelectedMapInput->PinId.ToString());
				Selection->SetStringField(TEXT("output_name"), MapOutput->PinName.ToString()); Selection->SetNumberField(TEXT("output_index"), SelectedIndex);
				Selection->SetStringField(TEXT("selected_script_version"), MapProvider->SelectedScriptVersion.ToString());
				OutputSelections.Add(MakeShared<FJsonValueObject>(Selection)); WriterCalls.Add(MapProvider); Graph = Body; Current = BodyOutput;
				continue;
			}
			if (const auto* Argument = Cast<UNiagaraNodeInput>(Current))
			{
				// A stage-root parameter-map input is a boundary, not a missing
				// writer. Only certify reaching it; the caller must separately prove
				// this exact emitter/usage's current typed native dataset load.
				if (WriterCalls.IsEmpty() && Read.ReadPin.ModuleName.IsNone()
					&& History.OriginatingScriptUsage == ENiagaraScriptUsage::ParticleUpdateScript
					&& Argument->GetGraph() == Graph && Graph == Read.ReadPin.Pin->GetOwningNode()->GetGraph()
					&& Argument->GetDesiredEnabledState() == ENodeEnabledState::Enabled
					&& Argument->Usage == ENiagaraInputNodeUsage::Parameter
					&& Argument->Input.GetType() == FNiagaraTypeDefinition::GetParameterMapDef()
					&& Argument->Pins.Num() == 1 && Argument->Pins[0] == MapOutput)
				{
					Report->SetBoolField(TEXT("binding_root_map_input_verified"), true);
					Report->SetStringField(TEXT("root_input_node_id"), Argument->NodeGuid.ToString());
					Report->SetStringField(TEXT("root_input_pin_id"), MapOutput->PinId.ToString());
					Report->SetStringField(TEXT("root_input_module_name"), Read.ReadPin.ModuleName.ToString());
					WriteLimitation = TEXT("binding_stage_root_reached_current_dataset_provider_requires_verification");
					break;
				}
				if (WriterCalls.IsEmpty() || Argument->GetGraph() != Graph || Argument->GetDesiredEnabledState() != ENodeEnabledState::Enabled
					|| Argument->Usage != ENiagaraInputNodeUsage::Parameter || !Argument->IsRequired() || Argument->CanAutoBind()
					|| Argument->Input.GetType() != FNiagaraTypeDefinition::GetParameterMapDef() || Argument->Pins.Num() != 1
					|| Argument->Pins[0] != MapOutput || SelectedCallGraph(WriterCalls.Last()) != Graph)
				{ WriteLimitation = TEXT("binding_map_argument_context_or_exposure_unverified"); break; }
				const auto* Caller = WriterCalls.Last(); int32 BoundaryMatches = 0;
				for (const auto* Pin : Caller->Pins)
					if (Pin && Pin->Direction == EGPD_Input && Pin->PinName == Argument->Input.GetName()) { SelectedMapInput = Pin; ++BoundaryMatches; }
				if (BoundaryMatches != 1 || !SelectedMapInput || SelectedMapInput->bOrphanedPin
					|| UEdGraphSchema_Niagara::PinToTypeDefinition(SelectedMapInput) != FNiagaraTypeDefinition::GetParameterMapDef())
				{ WriteLimitation = TEXT("binding_map_argument_pin_identity_or_type_unverified"); break; }
				WriterCalls.Pop(); Current = Caller; Graph = Caller->GetGraph(); continue;
			}
			const auto* Set = Cast<UNiagaraNode>(Current);
			if (!Set || Set->GetGraph() != Graph || Set->GetClass()->GetFName() != TEXT("NiagaraNodeParameterMapSet")
				|| Set->GetDesiredEnabledState() != ENodeEnabledState::Enabled)
			{ WriteLimitation = TEXT("binding_map_chain_boundary_requires_contextual_resolution"); break; }
			const UEdGraphPin* Source = nullptr; int32 Pins = 0;
			for (const auto* Pin : Set->Pins)
				if (Pin && Pin->Direction == EGPD_Input && Pin->PinName == Bound.GetName()) { Source = Pin; ++Pins; }
			if (Pins == 0) { WriteLimitation = TEXT("binding_map_chain_budget_exceeded"); continue; }
			if (Pins != 1 || Source->bOrphanedPin || UEdGraphSchema_Niagara::PinToTypeDefinition(Source) != Target.GetType())
			{ WriteLimitation = TEXT("binding_upstream_writer_pin_ambiguous_or_type_mismatch"); break; }
			int32 NativeMatches = 0;
			FString WriterAlias = Read.ReadPin.ModuleName.IsNone() ? FString() : Read.ReadPin.ModuleName.ToString();
			FString WriterPath = TEXT("/");
			bool WriterAliasValid = true;
			for (const auto* Call : WriterCalls)
			{
				WriterAliasValid &= !Call->GetFunctionName().IsEmpty();
				WriterAlias = WriterAlias.IsEmpty() ? Call->GetFunctionName() : WriterAlias + TEXT(".") + Call->GetFunctionName();
				WriterPath += Call->NodeGuid.ToString() + TEXT("/");
			}
			if (!WriterAliasValid || WriterAlias.Len() > 2048) { WriteLimitation = TEXT("binding_map_writer_alias_unavailable_or_budget_exceeded"); break; }
			for (const auto& Write : History.PerVariableWriteHistory[Match])
				if (Write.Pin == Source && Write.ModuleName == FName(*WriterAlias)) ++NativeMatches;
			if (NativeMatches != 1)
			{ WriteLimitation = TEXT("binding_upstream_writer_native_occurrence_unverified"); break; }
			Report->SetBoolField(TEXT("binding_prior_writer_identity_verified"), true);
			TStrongObjectPtr<UNiagaraScriptVariable> Literal(NewObject<UNiagaraScriptVariable>(GetTransientPackage()));
			Literal->Variable = Target; Literal->DefaultMode = ENiagaraDefaultMode::Value;
			const auto Value = VFXForgeNiagaraStackAudit::InspectScalarDefault(Target, Source, Literal.Get());
			Report->SetObjectField(TEXT("prior_writer_literal"), Value);
			Report->SetStringField(TEXT("prior_writer_node_id"), Set->NodeGuid.ToString());
			Report->SetStringField(TEXT("prior_writer_pin_id"), Source->PinId.ToString());
			Report->SetNumberField(TEXT("prior_writer_map_distance"), Step + 1);
			Report->SetStringField(TEXT("prior_writer_relative_call_path_guids"), WriterPath);
			Report->SetStringField(TEXT("prior_writer_native_module_name"), WriterAlias);
			Report->SetArrayField(TEXT("prior_writer_map_output_selections"), OutputSelections);
			if (Value->GetBoolField(TEXT("value_default_verified")))
			{
				Report->SetBoolField(TEXT("binding_prior_literal_write_verified"), true);
				Report->SetBoolField(TEXT("binding_prior_source_dependencies_verified"), true);
				Report->SetStringField(TEXT("prior_writer_provenance"), WriterCalls.IsEmpty() ? TEXT("upstream_same_module_map_set_and_exact_native_write_occurrence") : TEXT("selected_upstream_function_map_output_and_exact_native_writer_context"));
				WriteLimitation = TEXT("binding_target_prior_literal_resolved_binding_selection_and_cross_usage_not_verified");
			}
			else if (!Source->LinkedTo.IsEmpty() && !LiteralWriterOnly)
			{
				// The native writer input is an expression, not a Value default.
				// Reuse the bounded dependency adapter; synthetic metadata only
				// selects the adapter and never claims source graph DefaultMode.
				Literal->DefaultMode = ENiagaraDefaultMode::Custom;
				const auto Dependencies = InspectContextualExpression(History, Read, Target, Source, Literal.Get(), MetadataIndex, WriterCalls);
				Report->SetObjectField(TEXT("prior_writer_dependencies"), Dependencies);
				const bool Verified = Dependencies->GetBoolField(TEXT("custom_dependencies_verified"));
				Report->SetBoolField(TEXT("binding_prior_source_dependencies_verified"), Verified);
				if (Verified)
				{
					Report->SetStringField(TEXT("prior_writer_provenance"), WriterCalls.IsEmpty()
						? TEXT("upstream_same_module_map_set_native_write_and_bounded_expression_dependencies")
						: TEXT("selected_function_map_output_native_writer_and_relative_expression_dependencies"));
					WriteLimitation = TEXT("binding_target_prior_expression_dependencies_resolved_selection_and_cross_usage_not_verified");
				}
				else WriteLimitation = TEXT("binding_prior_writer_expression_not_supported_or_invalid");
			}
			else WriteLimitation = TEXT("binding_prior_writer_value_requires_dependency_resolution");
			break;
		}
		Report->SetStringField(TEXT("prior_writer_limitation"), WriteLimitation);
	}
	Report->SetStringField(TEXT("limitation"), External ? TEXT("binding_declaration_resolved_source_precedence_not_verified") : TEXT("binding_target_requires_contextual_write_or_cross_usage_resolution"));
	Report->SetStringField(TEXT("reason"), External
		? TEXT("Binding đã khớp đúng read native và khai báo nguồn ngoài theo kiểu/ngữ cảnh; chưa chứng nhận ưu tiên nguồn, giá trị runtime hoặc toàn chuỗi.")
		: TEXT("Đã xác định đích Binding từ read native; không lấy write xuất hiện sau read hoặc PreviousWritePin rỗng làm bằng chứng nguồn."));
	return Report;
}

// Compose occurrence selection with the source's own typed value. Native
// HandleParameterRead resolves external providers before local writes/defaults;
// particle update defaults may be ignored for the primary dataset. Never use
// the current read's default to validate a different, previously selected pin.
// Native BuildParameterMapHistory selects exposed static pins itself. Verify the
// selector, not a cached SwitchValue (which can belong to another call/context).
// Native Boolean::LogicAnd/LogicOr/LogicNot static resolvers in both engines.
// Validate every input before applying their truth table: native's zero fallback
// for an unresolved symbolic input is not evidence of a determined branch.
using FStaticBoolSourceResolver = TFunction<TSharedRef<FJsonObject>(const UEdGraphPin*, const FString&, bool&)>;
bool InspectLinkedStaticBool(const UEdGraphPin* Selector, FJsonObject& Result, bool& Value,
	const FStaticBoolSourceResolver* ResolveStatic = nullptr, const FString& CallPath = TEXT("/"))
{
	TSet<const UEdGraphPin*> Active;
	TMap<const UEdGraphPin*, bool> Done;
	TArray<TSharedPtr<FJsonValue>> Sources, MapSources;
	int32 Work = 0; FString Limitation; const UEdGraphPin* LastPin = nullptr;
	const auto Type = FNiagaraTypeDefinition::GetBoolDef().ToStaticDef();
	TFunction<bool(const UEdGraphPin*, int32, bool&)> Visit;
	Visit = [&](const UEdGraphPin* Pin, int32 Depth, bool& Out)
	{
		LastPin = Pin;
		if (!Pin || !Pin->GetOwningNode() || Depth > 64 || ++Work > 1024)
		{ Limitation = TEXT("linked_static_bool_depth_or_work_budget_exceeded"); return false; }
		if (Pin->bOrphanedPin || UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) != Type
			|| Pin->GetOwningNode()->GetDesiredEnabledState() != ENodeEnabledState::Enabled)
		{ Limitation = TEXT("linked_static_bool_type_or_enabled_state_invalid"); return false; }
		if (Active.Contains(Pin)) { Limitation = TEXT("linked_static_bool_cycle"); return false; }
		if (const bool* Cached = Done.Find(Pin)) { Out = *Cached; return true; }
		Active.Add(Pin); ON_SCOPE_EXIT { Active.Remove(Pin); };
		if (Pin->Direction == EGPD_Input)
		{
			if (Pin->LinkedTo.IsEmpty())
			{
				if (Pin->bDefaultValueIsIgnored || (Pin->DefaultValue != TEXT("true") && Pin->DefaultValue != TEXT("false")))
				{ Limitation = TEXT("linked_static_bool_literal_invalid_no_parser_fallback"); return false; }
				Out = Pin->DefaultValue == TEXT("true");
				auto Source = MakeShared<FJsonObject>(); Source->SetStringField(TEXT("node_id"), Pin->GetOwningNode()->NodeGuid.ToString());
				Source->SetStringField(TEXT("pin_id"), Pin->PinId.ToString()); Source->SetStringField(TEXT("literal"), Pin->DefaultValue);
				Sources.Add(MakeShared<FJsonValueObject>(Source));
			}
			else
			{
				const auto* Link = Pin->LinkedTo.Num() == 1 ? Pin->LinkedTo[0] : nullptr;
				if (!Link || !Link->GetOwningNode() || Link->Direction != EGPD_Output || Link->GetOwningNode()->GetGraph() != Pin->GetOwningNode()->GetGraph()
					|| !Link->LinkedTo.Contains(const_cast<UEdGraphPin*>(Pin)))
				{ Limitation = TEXT("linked_static_bool_link_ambiguous_or_invalid"); return false; }
				if (!Visit(Link, Depth + 1, Out)) return false;
			}
		}
		else if (Pin->Direction == EGPD_Output)
		{
			const auto* Owner = Pin->GetOwningNode();
			if (Owner->GetClass()->GetFName() == TEXT("NiagaraNodeReroute"))
			{
				if (Owner->Pins.Num() != 2 || Owner->Pins[1] != Pin || !Owner->Pins[0] || Owner->Pins[0]->Direction != EGPD_Input)
				{ Limitation = TEXT("linked_static_bool_reroute_layout_invalid"); return false; }
				if (!Visit(Owner->Pins[0], Depth + 1, Out)) return false;
			}
			else if (const auto* Op = Cast<UNiagaraNodeOp>(Owner))
			{
				const bool And = Op->OpName == TEXT("Boolean::LogicAnd"), Or = Op->OpName == TEXT("Boolean::LogicOr"), Not = Op->OpName == TEXT("Boolean::LogicNot");
				if (!And && !Or && !Not) { Limitation = TEXT("linked_static_operation_not_in_verified_profile"); return false; }
				TArray<const UEdGraphPin*> Inputs; int32 Outputs = 0;
				for (const auto* Candidate : Op->Pins)
				{
					if (!Candidate) { Limitation = TEXT("linked_static_operation_pin_missing"); return false; }
					if (Candidate->PinType.PinCategory == UEdGraphSchema_Niagara::PinCategoryMisc && Candidate->PinType.PinSubCategory == TEXT("DynamicAddPin")) continue;
					if (Candidate->bOrphanedPin || UEdGraphSchema_Niagara::PinToTypeDefinition(Candidate) != Type)
					{ Limitation = TEXT("linked_static_operation_pin_type_invalid"); return false; }
					if (Candidate->Direction == EGPD_Input) Inputs.Add(Candidate);
					else if (Candidate->Direction == EGPD_Output)
					{ ++Outputs; if (Candidate != Pin || Candidate->PinName != TEXT("Result")) { Limitation = TEXT("linked_static_operation_output_ambiguous"); return false; } }
				}
				if (Outputs != 1 || Inputs.Num() > 32 || (Not ? Inputs.Num() != 1 : Inputs.Num() < 2)
					|| Inputs[0]->PinName != TEXT("A") || (!Not && Inputs[1]->PinName != TEXT("B")))
				{ Limitation = TEXT("linked_static_operation_pin_layout_invalid"); return false; }
				bool Combined = And;
				for (const auto* Input : Inputs)
				{
					bool Operand = false; if (!Visit(Input, Depth + 1, Operand)) return false;
					Combined = Not ? !Operand : And ? Combined && Operand : Combined || Operand;
				}
				Out = Combined;
			}
			else if (Owner->GetClass()->GetFName() == TEXT("NiagaraNodeParameterMapGet") && ResolveStatic)
			{
				const auto Source = (*ResolveStatic)(Pin, CallPath, Out); MapSources.Add(MakeShared<FJsonValueObject>(Source));
				if (!Source->GetBoolField(TEXT("static_map_source_verified")))
				{ Limitation = TEXT("linked_static_map_source_unresolved"); return false; }
			}
			else { Limitation = TEXT("linked_static_source_requires_contextual_provider_not_cached_value"); return false; }
		}
		else { Limitation = TEXT("linked_static_bool_pin_direction_invalid"); return false; }
		Done.Add(Pin, Out); return true;
	};
	const bool Verified = Visit(Selector, 0, Value);
	Result.SetNumberField(TEXT("linked_static_dependency_visits"), Work);
	Result.SetArrayField(TEXT("linked_static_literal_sources"), Sources);
	if (!MapSources.IsEmpty()) Result.SetArrayField(TEXT("linked_static_map_sources"), MapSources);
	if (!Verified)
	{
		Result.SetStringField(TEXT("limitation"), Limitation);
		if (LastPin && LastPin->GetOwningNode())
		{
			Result.SetStringField(TEXT("unresolved_source_node_id"), LastPin->GetOwningNode()->NodeGuid.ToString());
			Result.SetStringField(TEXT("unresolved_source_pin_id"), LastPin->PinId.ToString());
			Result.SetStringField(TEXT("unresolved_source_graph_path"), LastPin->GetOwningNode()->GetGraph()->GetPathName());
			Result.SetStringField(TEXT("unresolved_source_node_class"), LastPin->GetOwningNode()->GetClass()->GetName());
		}
	}
	return Verified;
}

// Use one exact native history and call path, never the compile request's merged
// constant dictionary. A symbolic name or op's parser fallback is not a bool.
template<typename HistoryType>
TSharedRef<FJsonObject> InspectNativeStaticBoolMapSource(const HistoryType& History, const UEdGraphPin* Pin,
	const FString& CallPath, const TMap<FString, FString>& CallIndex,
	const TMap<FString, const UNiagaraScriptVariable*>& MetadataIndex, int32& Work, bool& Value)
{
	auto Result = MakeShared<FJsonObject>(); Result->SetBoolField(TEXT("static_map_source_verified"), false);
	Result->SetBoolField(TEXT("runtime_value_verified"), false); Result->SetStringField(TEXT("classification"), TEXT("unknown"));
	Result->SetStringField(TEXT("call_path_guids"), CallPath); Result->SetNumberField(TEXT("stage_usage"), static_cast<int32>(History.OriginatingScriptUsage));
	Result->SetStringField(TEXT("stage_usage_id"), History.UsageGuid.ToString());
	auto Fail = [&](const TCHAR* Reason) { Result->SetStringField(TEXT("limitation"), Reason); return Result; };
	const auto Type = FNiagaraTypeDefinition::GetBoolDef().ToStaticDef();
	if (!Pin || !Pin->GetOwningNode() || Pin->Direction != EGPD_Output || Pin->bOrphanedPin
		|| Pin->GetOwningNode()->GetClass()->GetFName() != TEXT("NiagaraNodeParameterMapGet")
		|| UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) != Type) return Fail(TEXT("static_map_read_pin_or_type_invalid"));
	Result->SetStringField(TEXT("node_id"), Pin->GetOwningNode()->NodeGuid.ToString()); Result->SetStringField(TEXT("pin_id"), Pin->PinId.ToString());
	Result->SetStringField(TEXT("variable"), Pin->PinName.ToString());
	TArray<FString> Parts; CallPath.ParseIntoArray(Parts, TEXT("/"), true); TArray<FGuid> Path;
	if (Parts.Num() > 64 || History.PinToConstantValues.Num() > 4096) return Fail(TEXT("static_map_context_budget_exceeded"));
	for (const FString& Part : Parts) { FGuid Id; if (!FGuid::Parse(Part, Id)) return Fail(TEXT("static_map_call_path_invalid")); Path.Add(Id); }
	Path.Add(Pin->GetOwningNode()->NodeGuid);
	const int32 PinIndex = Pin->GetOwningNode()->Pins.IndexOfByKey(const_cast<UEdGraphPin*>(Pin));
	if (PinIndex == INDEX_NONE) return Fail(TEXT("static_map_pin_index_missing"));
	Path.Add(Pin->PersistentGuid.IsValid() ? Pin->PersistentGuid : FGuid(PinIndex, 0, 0, 0));
	const FString* Constant = History.PinToConstantValues.Find(FGraphTraversalHandle(Path, {}));
	if (!Constant) return Fail(TEXT("static_map_exact_native_pin_constant_unavailable"));
	Result->SetStringField(TEXT("native_pin_constant"), *Constant);
	auto ParseBool = [](const FString& Text, bool& Out)
	{
		if (Text.Equals(TEXT("true"), ESearchCase::IgnoreCase)) { Out = true; return true; }
		if (Text.Equals(TEXT("false"), ESearchCase::IgnoreCase)) { Out = false; return true; }
		return false;
	};
	bool NativeValue = false;
	if (!ParseBool(*Constant, NativeValue)) return Fail(TEXT("static_map_native_constant_symbolic_or_invalid_no_zero_fallback"));
	const UEdGraphPin* Selected = nullptr; const UNiagaraScriptVariable* SelectedMetadata = nullptr;
	bool SelectedDefault = false; int32 Matches = 0;
	for (int32 Index = 0; Index < History.Variables.Num(); ++Index)
	{
		if (++Work > 65536) return Fail(TEXT("static_map_source_lookup_budget_exceeded"));
		if (History.Variables[Index].GetType() != Type || !History.PerVariableReadHistory.IsValidIndex(Index)) continue;
		for (const auto& Read : History.PerVariableReadHistory[Index])
		{
			if (++Work > 65536) return Fail(TEXT("static_map_source_lookup_budget_exceeded"));
			if (!Read.ReadPin.Pin || ReadPinKey(*Read.ReadPin.Pin) != ReadPinKey(*Pin)) continue;
			auto Origin = MakeShared<FJsonObject>(); AttachCallReadPath(*Origin, Read.ReadPin.ModuleName, Read.ReadPin.Pin, CallIndex, nullptr, true);
			FString NativePath;
			if (!Origin->GetBoolField(TEXT("module_path_verified")) || !Origin->TryGetStringField(TEXT("module_path_guids"), NativePath) || NativePath != CallPath) continue;
			if (++Matches != 1) return Fail(TEXT("static_map_native_read_occurrence_ambiguous"));
			const auto Selection = InspectReadSelection(History, Index, Read); Result->SetObjectField(TEXT("native_source_selection"), Selection);
			if (!Selection->GetBoolField(TEXT("parameter_map_selection_verified"))) return Fail(TEXT("static_map_occurrence_source_unresolved"));
			Selected = Read.PreviousWritePin.Pin;
			if (!Selected && History.PerVariableWriteHistory.IsValidIndex(Index) && !History.PerVariableWriteHistory[Index].IsEmpty()) Selected = History.PerVariableWriteHistory[Index][0].Pin;
			SelectedDefault = Selection->GetBoolField(TEXT("selected_source_is_default"));
			if (!Selected || !Selected->GetOwningNode()) return Fail(TEXT("static_map_selected_source_pin_unavailable"));
			if (SelectedDefault)
			{
				// Local static defaults do not take the Module rapid-iteration or
				// Engine/User/Emitter/System/Particles override paths in native.
				if (!History.Variables[Index].GetName().ToString().StartsWith(TEXT("Local."))) return Fail(TEXT("static_map_default_external_or_rapid_iteration_precedence_unresolved"));
				for (const auto* SourceRead : Selected->GetOwningNode()->Pins)
					if (SourceRead && SourceRead->Direction == EGPD_Output && VFXForgeNiagaraStackAudit::FindReadDefaultPin(SourceRead) == Selected)
					{
						if (SelectedMetadata) return Fail(TEXT("static_map_default_metadata_ambiguous"));
						SelectedMetadata = MetadataIndex.FindRef(ReadPinKey(*SourceRead));
					}
				if (!SelectedMetadata || SelectedMetadata->DefaultMode != ENiagaraDefaultMode::Value || SelectedMetadata->Variable.GetType() != Type)
					return Fail(TEXT("static_map_binding_custom_required_or_metadata_unresolved"));
			}
		}
	}
	if (Matches != 1 || !Selected || !Selected->GetOwningNode()) return Fail(TEXT("static_map_source_identity_unavailable"));
	if (Selected->Direction != EGPD_Input || Selected->bDefaultValueIsIgnored || Selected->bOrphanedPin
		|| UEdGraphSchema_Niagara::PinToTypeDefinition(Selected) != Type || !Selected->LinkedTo.IsEmpty())
		return Fail(TEXT("static_map_selected_source_linked_ignored_or_wrong_type"));
	bool SourceValue = false;
	if (!ParseBool(Selected->DefaultValue, SourceValue)) return Fail(TEXT("static_map_selected_literal_invalid_no_parser_fallback"));
	if (NativeValue != SourceValue) return Fail(TEXT("static_map_native_constant_and_selected_literal_disagree"));
	Result->SetStringField(TEXT("source_node_id"), Selected->GetOwningNode()->NodeGuid.ToString()); Result->SetStringField(TEXT("source_pin_id"), Selected->PinId.ToString());
	Result->SetStringField(TEXT("source_literal"), Selected->DefaultValue);
	Result->SetStringField(TEXT("source_kind"), SelectedDefault ? TEXT("native_local_static_value_default") : TEXT("native_static_prior_literal_write"));
	Result->SetStringField(TEXT("scope"), TEXT("exact_native_history_call_pin_and_selected_bool_literal_not_runtime"));
	Result->SetBoolField(TEXT("static_map_source_verified"), true); Result->SetStringField(TEXT("classification"), TEXT("informational"));
	Value = NativeValue; return Result;
}

TSharedRef<FJsonObject> InspectLiteralStaticSelector(const UEdGraphNode* Node,
	const FStaticBoolSourceResolver* ResolveStatic = nullptr, const FString& CallPath = TEXT("/"))
{
	auto Result = MakeShared<FJsonObject>(); Result->SetBoolField(TEXT("selector_verified"), false);
	Result->SetStringField(TEXT("classification"), TEXT("unknown"));
	Result->SetStringField(TEXT("limitation"), TEXT("static_selector_requires_native_context_resolution"));
	const auto* Switch = Cast<UNiagaraNodeStaticSwitch>(Node);
	if (!Switch) return Result;
	Result->SetStringField(TEXT("node_id"), Switch->NodeGuid.ToString());
	Result->SetStringField(TEXT("graph_path"), Switch->GetGraph()->GetPathName());
	if (!Switch->SwitchTypeData.bExposeAsPin || !Switch->SwitchTypeData.SwitchConstant.IsNone()
		|| Switch->SwitchTypeData.SwitchType != ENiagaraStaticSwitchType::Bool || !Switch->SelectorGuid.IsValid()
		|| Switch->GetDesiredEnabledState() != ENodeEnabledState::Enabled) return Result;
	const UEdGraphPin* Selector = nullptr; int32 Matches = 0;
	for (const auto* Pin : Switch->Pins)
		if (Pin && Pin->PersistentGuid == Switch->SelectorGuid) { Selector = Pin; ++Matches; }
	if (Matches != 1 || !Selector || Selector->Direction != EGPD_Input
		|| UEdGraphSchema_Niagara::PinToTypeDefinition(Selector) != FNiagaraTypeDefinition::GetBoolDef().ToStaticDef()) return Result;
	Result->SetStringField(TEXT("selector_pin_id"), Selector->PinId.ToString());
	if (!Selector->LinkedTo.IsEmpty())
	{
		bool Value = false; if (!InspectLinkedStaticBool(Selector, *Result, Value, ResolveStatic, CallPath)) return Result;
		Result->SetBoolField(TEXT("selector_verified"), true); Result->SetBoolField(TEXT("runtime_value_verified"), false);
		Result->SetStringField(TEXT("classification"), TEXT("informational")); Result->SetNumberField(TEXT("native_context_value"), Value ? 1 : 0);
		Result->SetStringField(TEXT("scope"), TEXT("linked_typed_bool_native_operation_profile_not_runtime_or_cached_value"));
		Result->RemoveField(TEXT("limitation")); return Result;
	}
	// Accept only complete canonical bool literals; never parser fallback or a
	// stale IsValueSet/SwitchValue from a previously compiled caller.
	if (!Selector->DefaultValue.Equals(TEXT("true"), ESearchCase::CaseSensitive) && !Selector->DefaultValue.Equals(TEXT("false"), ESearchCase::CaseSensitive))
	{ Result->SetStringField(TEXT("limitation"), TEXT("static_bool_selector_literal_invalid")); return Result; }
	Result->SetBoolField(TEXT("selector_verified"), true);
	Result->SetStringField(TEXT("classification"), TEXT("informational"));
	Result->SetStringField(TEXT("native_selector_literal"), Selector->DefaultValue);
	Result->SetNumberField(TEXT("native_context_value"), Selector->DefaultValue.Equals(TEXT("true"), ESearchCase::CaseSensitive) ? 1 : 0);
	Result->SetStringField(TEXT("scope"), TEXT("exposed_unlinked_static_bool_native_selection_not_runtime"));
	Result->RemoveField(TEXT("limitation")); return Result;
}

// Native SetStaticSwitchConstants matches the exact caller pin name/type, then
// ResolveConstantValue reads an unlinked literal. Propagated parameters replace
// that literal with the higher caller's pin; never read the cached child value.
TSharedRef<FJsonObject> InspectCallerStaticSelector(const UEdGraphNode* Node,
	const TArray<const UNiagaraNodeFunctionCall*>& Frames)
{
	auto Result = MakeShared<FJsonObject>(); Result->SetBoolField(TEXT("selector_verified"), false);
	Result->SetStringField(TEXT("classification"), TEXT("unknown"));
	auto Fail = [&](const TCHAR* Reason) { Result->SetStringField(TEXT("limitation"), Reason); return Result; };
	const auto* Switch = Cast<UNiagaraNodeStaticSwitch>(Node);
	if (!Switch || Frames.IsEmpty() || Frames.Num() > 64 || Switch->SwitchTypeData.bExposeAsPin
		|| !Switch->SwitchTypeData.SwitchConstant.IsNone() || Switch->GetDesiredEnabledState() != ENodeEnabledState::Enabled
		|| SelectedCallGraph(Frames.Last()) != Switch->GetGraph()) return Fail(TEXT("caller_static_selector_context_unresolved"));
	Result->SetStringField(TEXT("node_id"), Switch->NodeGuid.ToString());
	Result->SetStringField(TEXT("graph_path"), Switch->GetGraph()->GetPathName());
	Result->SetStringField(TEXT("caller_node_id"), Frames.Last()->NodeGuid.ToString());
	Result->SetStringField(TEXT("input_parameter"), Switch->InputParameterName.ToString());
	FNiagaraTypeDefinition Type;
	if (Switch->SwitchTypeData.SwitchType == ENiagaraStaticSwitchType::Bool) Type = FNiagaraTypeDefinition::GetBoolDef();
	else if (Switch->SwitchTypeData.SwitchType == ENiagaraStaticSwitchType::Integer) Type = FNiagaraTypeDefinition::GetIntDef();
	else if (Switch->SwitchTypeData.Enum) Type = FNiagaraTypeDefinition(Switch->SwitchTypeData.Enum);
	if (!Type.IsValid()) return Fail(TEXT("caller_static_selector_type_unresolved"));
	const auto PinType = GetDefault<UEdGraphSchema_Niagara>()->TypeDefinitionToPinType(Type);
	FName Name = Switch->InputParameterName; const UEdGraphPin* ValuePin = nullptr;
	TArray<TSharedPtr<FJsonValue>> Sources;
	for (int32 Index = Frames.Num() - 1; Index >= 0; --Index)
	{
		const auto* Call = Frames[Index]; int32 Matches = 0; ValuePin = nullptr;
		if (!Call || Call->GetDesiredEnabledState() != ENodeEnabledState::Enabled
			|| (Index > 0 && SelectedCallGraph(Frames[Index - 1]) != Call->GetGraph()))
			return Fail(TEXT("caller_static_selector_parent_disabled_or_graph_mismatch"));
		Result->SetStringField(TEXT("attempted_caller_node_id"), Call->NodeGuid.ToString());
		Result->SetStringField(TEXT("attempted_input_name"), Name.ToString());
		for (const auto* Pin : Call->Pins)
			if (Pin && Pin->Direction == EGPD_Input && Pin->PinName == Name && Pin->PinType == PinType) { ValuePin = Pin; ++Matches; }
		if (Matches != 1 || !ValuePin || ValuePin->bOrphanedPin || !ValuePin->LinkedTo.IsEmpty())
			return Fail(TEXT("caller_static_selector_pin_missing_ambiguous_or_linked"));
		auto Source = MakeShared<FJsonObject>(); Source->SetStringField(TEXT("caller_node_id"), Call->NodeGuid.ToString());
		Source->SetStringField(TEXT("caller_graph_path"), Call->GetGraph()->GetPathName());
		Source->SetStringField(TEXT("pin_id"), ValuePin->PinId.ToString()); Source->SetStringField(TEXT("pin_name"), Name.ToString());
		Sources.Add(MakeShared<FJsonValueObject>(Source));
		Result->SetArrayField(TEXT("caller_literal_sources"), Sources);
		const FNiagaraPropagatedVariable* Propagation = nullptr; int32 Propagations = 0;
		for (const auto& Candidate : Call->PropagatedStaticSwitchParameters)
			if (Candidate.SwitchParameter.GetName() == Name && GetDefault<UEdGraphSchema_Niagara>()->TypeDefinitionToPinType(Candidate.SwitchParameter.GetType()) == PinType)
			{ Propagation = &Candidate; ++Propagations; }
		if (Propagations > 1) return Fail(TEXT("caller_static_selector_propagation_ambiguous"));
		if (!Propagation)
		{
			if (ValuePin->bDefaultValueIsIgnored) return Fail(TEXT("caller_static_selector_default_ignored"));
			break;
		}
		if (Index == 0) return Fail(TEXT("caller_static_selector_propagation_parent_missing"));
		Name = Propagation->ToVariable().GetName(); ValuePin = nullptr;
	}
	if (!ValuePin) return Fail(TEXT("caller_static_selector_literal_missing"));
	const FString& Literal = ValuePin->DefaultValue; int32 Value = 0;
	if (Switch->SwitchTypeData.SwitchType == ENiagaraStaticSwitchType::Bool)
	{
		if (!Literal.Equals(TEXT("true"), ESearchCase::CaseSensitive) && !Literal.Equals(TEXT("false"), ESearchCase::CaseSensitive)) return Fail(TEXT("caller_static_bool_literal_invalid"));
		Value = Literal.Equals(TEXT("true"), ESearchCase::CaseSensitive) ? 1 : 0;
	}
	else if (Switch->SwitchTypeData.SwitchType == ENiagaraStaticSwitchType::Integer)
	{
		const int32 Start = Literal.StartsWith(TEXT("-")) || Literal.StartsWith(TEXT("+")) ? 1 : 0;
		if (Literal.Len() <= Start || Literal.Len() > 11) return Fail(TEXT("caller_static_int_literal_invalid"));
		for (int32 At = Start; At < Literal.Len(); ++At)
			if (Literal[At] < TCHAR('0') || Literal[At] > TCHAR('9')) return Fail(TEXT("caller_static_int_literal_invalid"));
		int64 Parsed = 0;
		if (!LexTryParseString(Parsed, *Literal) || Parsed < MIN_int32 || Parsed > MAX_int32) return Fail(TEXT("caller_static_int_literal_invalid"));
		Value = static_cast<int32>(Parsed);
	}
	else
	{
		const auto* Enum = Switch->SwitchTypeData.Enum.Get();
		const FString FullName = Enum->GenerateFullEnumName(*Literal);
		Value = Enum->GetIndexByName(FName(*FullName));
		// Native ResolveConstantValue supplies an index while case options carry
		// enum values. Non-contiguous enums cannot be certified by conflating them.
		if (Literal.IsEmpty() || Value == INDEX_NONE || Enum->GetValueByIndex(Value) != Value)
			return Fail(TEXT("caller_static_enum_literal_or_native_index_mapping_unresolved"));
	}
	const auto Options = Switch->GetOptionValues(); int32 Inputs = 0, Outputs = 0;
	for (const auto* Pin : Switch->Pins)
	{
		if (!Pin || Pin->bOrphanedPin) return Fail(TEXT("caller_static_selector_layout_stale"));
		if (!UEdGraphSchema_Niagara::PinToTypeDefinition(Pin).IsValid()) continue;
		if (Pin->Direction == EGPD_Input) ++Inputs; else ++Outputs;
	}
	if (Options.IsEmpty() || Options.Num() > 256 || !Options.Contains(Value) || Outputs != Switch->OutputVars.Num()
		|| Outputs == 0 || Inputs != Options.Num() * Outputs) return Fail(TEXT("caller_static_selector_option_or_layout_unresolved"));
	Result->SetArrayField(TEXT("caller_literal_sources"), Sources);
	Result->SetNumberField(TEXT("native_context_value"), Value); Result->SetStringField(TEXT("native_selector_literal"), Literal);
	Result->SetStringField(TEXT("scope"), TEXT("exact_caller_unlinked_static_literal_not_runtime_or_cached_switch_value"));
	Result->SetBoolField(TEXT("selector_verified"), true); Result->SetBoolField(TEXT("runtime_value_verified"), false);
	Result->SetStringField(TEXT("classification"), TEXT("informational")); return Result;
}

// Adapter for the native FCompileConstantResolver system/emitter cases in both
// supported engines. Resolve only catalogued constants in a concrete usage;
// debug-state and translator-only constants require separate call evidence.
TSharedRef<FJsonObject> InspectCompilerStaticSelector(const UEdGraphNode* Node, const UNiagaraSystem* System,
	const FVersionedNiagaraEmitterData* Emitter, ENiagaraScriptUsage Usage)
{
	auto Result = MakeShared<FJsonObject>(); Result->SetBoolField(TEXT("selector_verified"), false);
	Result->SetStringField(TEXT("classification"), TEXT("unknown"));
	Result->SetStringField(TEXT("limitation"), TEXT("native_compiler_constant_context_unresolved"));
	const auto* Switch = Cast<UNiagaraNodeStaticSwitch>(Node);
	if (!Switch) return Result;
	Result->SetStringField(TEXT("node_id"), Switch->NodeGuid.ToString());
	Result->SetStringField(TEXT("graph_path"), Switch->GetGraph()->GetPathName());
	Result->SetStringField(TEXT("compiler_constant"), Switch->SwitchTypeData.SwitchConstant.ToString());
	Result->SetNumberField(TEXT("stage_usage"), static_cast<int32>(Usage));
	const auto* Constant = FNiagaraConstants::FindStaticSwitchConstant(Switch->SwitchTypeData.SwitchConstant);
	if (!Constant || (!System && !Emitter) || UNiagaraScript::IsStandaloneScript(Usage)
		|| Switch->GetDesiredEnabledState() != ENodeEnabledState::Enabled) return Result;
	const bool Boolean = Switch->SwitchTypeData.SwitchType == ENiagaraStaticSwitchType::Bool
		&& Constant->GetType().IsSameBaseDefinition(FNiagaraTypeDefinition::GetBoolDef());
	const bool Enum = Switch->SwitchTypeData.SwitchType == ENiagaraStaticSwitchType::Enum
		&& Switch->SwitchTypeData.Enum && Constant->GetType().GetEnum() == Switch->SwitchTypeData.Enum;
	if (!Boolean && !Enum) { Result->SetStringField(TEXT("limitation"), TEXT("compiler_constant_selector_type_mismatch")); return Result; }
	const FName Name = Constant->GetName(); int32 Value = 0;
	if (Boolean && Name == TEXT("Emitter.Localspace")) Value = Emitter ? Emitter->bLocalSpace : false;
	else if (Boolean && Name == TEXT("Emitter.Determinism")) Value = Emitter ? Emitter->bDeterminism : true;
	else if (Boolean && Name == TEXT("Emitter.InterpolatedSpawn"))
	{
#if ENGINE_MINOR_VERSION >= 8
		Value = Emitter ? Emitter->UsesInterpolatedSpawning() : false;
#else
		Value = Emitter ? Emitter->bInterpolatedSpawning : false;
#endif
	}
	else if (Enum && Name == TEXT("Emitter.SimulationTarget")) Value = static_cast<int32>(Emitter ? Emitter->SimTarget : ENiagaraSimTarget::CPUSim);
	else if (Enum && Name == TEXT("Script.Usage")) Value = static_cast<int32>(FNiagaraUtilities::ConvertScriptUsageToStaticSwitchUsage(Usage));
	else if (Enum && Name == TEXT("Script.Context")) Value = static_cast<int32>(FNiagaraUtilities::ConvertScriptUsageToStaticSwitchContext(Usage));
	else { Result->SetStringField(TEXT("limitation"), TEXT("native_compiler_constant_not_in_verified_adapter")); return Result; }
	// Do not certify stale enum cases or a malformed selector layout. Native
	// supplies the option set; this adapter never chooses/reorders branch wires.
	const auto Options = Switch->GetOptionValues();
	int32 Inputs = 0, Outputs = 0;
	for (const auto* Pin : Switch->Pins)
	{
		if (!Pin || Pin->bOrphanedPin) { Result->SetStringField(TEXT("limitation"), TEXT("compiler_selector_pin_layout_stale")); return Result; }
		if (!UEdGraphSchema_Niagara::PinToTypeDefinition(Pin).IsValid()) continue;
		if (Pin->Direction == EGPD_Input) ++Inputs; else ++Outputs;
	}
	if (Options.IsEmpty() || Options.Num() > 256 || !Options.Contains(Value) || Switch->OutputVars.IsEmpty()
		|| Outputs != Switch->OutputVars.Num() || Inputs != Options.Num() * Outputs)
	{ Result->SetStringField(TEXT("limitation"), TEXT("compiler_selector_option_or_layout_unresolved")); return Result; }
	Result->SetNumberField(TEXT("native_context_value"), Value);
	Result->SetStringField(TEXT("provider"), Emitter ? TEXT("native_versioned_emitter_data_and_usage") : TEXT("native_system_constant_defaults_and_usage"));
	Result->SetStringField(TEXT("scope"), TEXT("native_compile_constant_adapter_not_runtime_or_cached_switch_value"));
	Result->SetBoolField(TEXT("selector_verified"), true); Result->SetBoolField(TEXT("runtime_value_verified"), false);
	Result->SetStringField(TEXT("classification"), TEXT("informational")); Result->RemoveField(TEXT("limitation")); return Result;
}

// Native GetVarIndex/Compile lays out one group of OutputVars per option.
// Select only that group's dependencies, without setting SwitchValue or touching
// the graph. Outdated enum/layout profiles stay unknown rather than guessed.
bool SelectedStaticInputs(const UNiagaraNodeStaticSwitch& Switch, FJsonObject& Evidence,
	TArray<const UEdGraphPin*>& Selected)
{
	double Number = 0;
	if (!Evidence.TryGetNumberField(TEXT("native_context_value"), Number) || !FMath::IsFinite(Number)
		|| Number != FMath::TruncToDouble(Number) || Number < MIN_int32 || Number > MAX_int32) return false;
	const int32 Value = static_cast<int32>(Number);
	const auto Options = Switch.GetOptionValues();
	const int32 Outputs = Switch.OutputVars.Num();
	if (Outputs < 1 || Outputs > 256 || Options.IsEmpty() || Options.Num() > 256) return false;
	int32 Group = INDEX_NONE;
	if (Switch.SwitchTypeData.SwitchType == ENiagaraStaticSwitchType::Bool)
	{
		if (Options.Num() != 2 || Options[0] != 1 || Options[1] != 0 || (Value != 0 && Value != 1)) return false;
		Group = Value ? 0 : 1;
	}
	else
	{
		// Native enum selection uses the numeric index, not a search by enum
		// value. Hidden/non-contiguous cases need a separate verified adapter.
		for (int32 Index = 0; Index < Options.Num(); ++Index) if (Options[Index] != Index) return false;
		const auto* Count = FindFProperty<FIntProperty>(Switch.GetClass(), TEXT("NumOptionsPerVariable"));
		if (!Count || Count->GetPropertyValue_InContainer(&Switch) != Options.Num() || !Options.IsValidIndex(Value)) return false;
		Group = Value;
	}
	TArray<const UEdGraphPin*> Inputs;
	int32 OutputCount = 0;
	for (const auto* Pin : Switch.Pins)
	{
		if (!Pin || Pin->bOrphanedPin) return false;
		if (Switch.SwitchTypeData.bExposeAsPin && Pin->PersistentGuid == Switch.SelectorGuid) continue;
		const auto Type = UEdGraphSchema_Niagara::PinToTypeDefinition(Pin);
		if (!Type.IsValid()) continue; // Native dynamic Add pin is not a value.
		if (Pin->Direction == EGPD_Input) Inputs.Add(Pin); else ++OutputCount;
	}
	if (Inputs.Num() != Outputs * Options.Num() || OutputCount != Outputs) return false;
	for (int32 Index = 0; Index < Inputs.Num(); ++Index)
		if (UEdGraphSchema_Niagara::PinToTypeDefinition(Inputs[Index]) != Switch.OutputVars[Index % Outputs].GetType()) return false;
	TArray<TSharedPtr<FJsonValue>> Ids;
	for (int32 Index = 0; Index < Outputs; ++Index)
	{
		const auto* Pin = Inputs[Group * Outputs + Index];
		Selected.Add(Pin); Ids.Add(MakeShared<FJsonValueString>(Pin->PinId.ToString()));
	}
	Evidence.SetArrayField(TEXT("selected_input_pin_ids"), Ids);
	Evidence.SetNumberField(TEXT("inactive_input_count"), Inputs.Num() - Selected.Num());
	Evidence.SetBoolField(TEXT("native_option_group_verified"), true);
	return true;
}

// Bound the branch proof to the original read occurrence. Include caller inputs
// and upstream function bodies, not merely the lexical module-path prefix: an
// earlier sibling call may supply the selected parameter-map write.
// Mirrors DeepCopyGraphs' FunctionsWithUsage traversal (static evaluation off).
// Unlike native last-entry wins, a shared root across usages remains unresolved.
bool BuildRootUsageMap(const UNiagaraGraph* Root, TMap<const UEdGraphNode*, int32>& Usages, int32& Work)
{
	for (const UEdGraphNode* Candidate : Root->Nodes)
		if (const auto* Output = Cast<UNiagaraNodeOutput>(Candidate))
		{
			TSet<const UEdGraphNode*> Seen; TArray<const UEdGraphNode*> Pending; Pending.Add(Output);
			while (Pending.Num())
			{
				const auto* Node = Pending.Pop();
				if (!Node || Seen.Contains(Node)) continue;
				if (++Work > 262144 || Node->GetGraph() != Root) return false;
				Seen.Add(Node);
				const int32 Usage = static_cast<int32>(Output->GetUsage());
				if (int32* Existing = Usages.Find(Node)) { if (*Existing != Usage) *Existing = INDEX_NONE; }
				else Usages.Add(Node, Usage);
				for (const auto* Pin : Node->Pins)
					if (Pin && Pin->Direction == EGPD_Input)
						for (const auto* Link : Pin->LinkedTo)
						{
							if (!Link || Link->Direction != EGPD_Output) return false;
							Pending.Add(Link->GetOwningNode());
						}
			}
		}
	return true;
}

bool ExternalReadPrecedesOtherUsages(const FNiagaraVariable& Variable, const UNiagaraScriptVariable* Metadata,
	const UNiagaraSystem* System, ENiagaraScriptUsage Usage, bool HasEmitterContext)
{
	// HandleParameterRead registers required-write dependencies before external
	// provider selection. Static values and the dataset-bound simulation position
	// take different native paths; a buffer declaration alone cannot prove them.
	if (!Metadata || Metadata->Variable != Variable || Variable.GetType().IsStatic()
		|| Metadata->DefaultMode == ENiagaraDefaultMode::FailIfPreviouslyNotSet
		|| UNiagaraScript::IsStandaloneScript(Usage)
		|| Variable.GetName() == TEXT("Engine.Emitter.SimulationPosition")) return false;
	const FString Name = Variable.GetName().ToString();
	if (Name.StartsWith(TEXT("Engine.")))
		return VFXForgeNiagaraStackAudit::InspectEngineProvider(Variable, Usage, HasEmitterContext)->GetBoolField(TEXT("provider_declaration_verified"));
	if (Name.StartsWith(TEXT("User.")))
		return VFXForgeNiagaraStackAudit::InspectExternalDeclaration(System, Variable)->GetBoolField(TEXT("declaration_verified"));
	return false;
}

// A local read does not depend on branches inside an upstream function which
// cannot reference that exact local symbol. Inspect ALL branches and nested
// selected-version graphs; unknown nodes/signatures never establish absence.
bool CustomHlslHasClosedValueContract(const UNiagaraNodeFunctionCall* Node, int32* Work = nullptr)
{
	if (!Node || Node->GetClass()->GetFName() != TEXT("NiagaraNodeCustomHlsl")) return false;
	// Reflection avoids relying on unexported/version-specific CustomHlsl getters.
	const auto* CodeProperty = FindFProperty<FStrProperty>(Node->GetClass(), TEXT("CustomHlsl"));
	if (!CodeProperty) return false;
	for (const FName Name : {FName(TEXT("AbsoluteIncludeFilePaths")), FName(TEXT("VirtualIncludeFilePaths"))})
	{
		const auto* Property = FindFProperty<FArrayProperty>(Node->GetClass(), Name);
		if (!Property || FScriptArrayHelper(Property, Property->ContainerPtrToValuePtr<void>(Node)).Num()) return false;
	}
	TMap<FString, int32> Inputs, Outputs;
	int32 InputIndex = 0, OutputIndex = 0, InputAdds = 0, OutputAdds = 0;
	for (const UEdGraphPin* Pin : Node->Pins)
	{
		if (!Pin || Pin->bOrphanedPin || Pin->Direction > EGPD_Output) return false;
		const bool Input = Pin->Direction == EGPD_Input;
		if (Pin->PinType.PinCategory == UEdGraphSchema_Niagara::PinCategoryMisc)
		{
			if (Pin->PinType.PinSubCategory != TEXT("DynamicAddPin") || !Pin->LinkedTo.IsEmpty()) return false;
			(Input ? InputAdds : OutputAdds)++; continue;
		}
		int32& Index = Input ? InputIndex : OutputIndex;
		if (Input ? !Node->Signature.Inputs.IsValidIndex(Index) : !Node->Signature.Outputs.IsValidIndex(Index)) return false;
		const FNiagaraVariableBase Variable = Input ? FNiagaraVariableBase(Node->Signature.Inputs[Index])
			: FNiagaraVariableBase(Node->Signature.Outputs[Index]);
		++Index;
		const auto Type = UEdGraphSchema_Niagara::PinToTypeDefinition(Pin);
		if (Pin->PinName != Variable.GetName() || Type != Variable.GetType()) return false;
		const int32 Width = Type == FNiagaraTypeDefinition::GetFloatDef() ? 1
			: Type == FNiagaraTypeDefinition::GetVec2Def() ? 2
			: Type == FNiagaraTypeDefinition::GetVec3Def() ? 3
			: (Type == FNiagaraTypeDefinition::GetVec4Def() || Type == FNiagaraTypeDefinition::GetQuatDef()) ? 4 : 0;
		if (!Width) return false; // No parameter map, DI, numeric placeholder or other opaque types.
		auto& Symbols = Input ? Inputs : Outputs;
		if (Symbols.Contains(Pin->PinName.ToString())) return false;
		Symbols.Add(Pin->PinName.ToString(), Width);
	}
	if (InputIndex != Node->Signature.Inputs.Num() || OutputIndex != Node->Signature.Outputs.Num()
		|| InputAdds != 1 || OutputAdds != 1) return false;
	const FString Code = CodeProperty->GetPropertyValue_InContainer(Node);
	if (Code.Len() > 65536) return false;
	if (Work)
	{
		if (*Work < 0 || *Work > 262144 || Code.Len() > 262144 - *Work) return false;
		*Work += Code.Len(); // Charge every source character against the enclosing analysis budget.
	}
	return VFXForgeNiagaraPureHlsl::Check(Code, Inputs, Outputs);
}

bool FunctionHasNoScopedReference(const UNiagaraNodeFunctionCall* Call, const FString& Variable, int32& Work,
	TMap<const UNiagaraGraph*, TSharedPtr<TSet<FName>>>* ReferenceCache = nullptr)
{
	// Only fixed namespaces: Module/Emitter aliases require caller resolution,
	// while Engine/User providers have separate execution-context contracts.
	if (!Call || (!Variable.StartsWith(TEXT("Local.")) && !Variable.StartsWith(TEXT("Particles.")))) return false;
	const auto* Root = SelectedCallGraph(Call);
	if (!Root) return false;
	if (ReferenceCache) if (const auto* Cached = ReferenceCache->Find(Root))
		return Cached->IsValid() && !(*Cached)->Contains(FName(*Variable));
	if (ReferenceCache && ReferenceCache->Num() >= 128) return false;
	auto References = MakeShared<TSet<FName>>();
	TSet<const UNiagaraGraph*> Active, Done; int32 Nodes = 0;
	TFunction<bool(const UNiagaraGraph*, int32)> Inspect = [&](const UNiagaraGraph* Graph, int32 Depth)
	{
		if (!Graph || Depth > 64 || Active.Contains(Graph) || Active.Num() + Done.Num() >= 64 || !Graph->SubGraphs.IsEmpty()) return false;
		if (Done.Contains(Graph)) return true;
		Active.Add(Graph); ON_SCOPE_EXIT { Active.Remove(Graph); };
		for (const auto& Pair : Graph->GetAllMetaData())
		{
			if (++Work > 262144) return false;
			References->Add(Pair.Key.GetName());
			if (Pair.Value) References->Add(Pair.Value->DefaultBinding.GetName());
		}
		for (const UEdGraphNode* Node : Graph->Nodes)
		{
			if (!Node || ++Nodes > 4096 || ++Work > 262144) return false;
			// NiagaraNodeInput's output pin is literally named "Input", not its
			// declared variable. Pin names alone cannot prove Local independence.
			if (const auto* Input = Cast<UNiagaraNodeInput>(Node))
				References->Add(Input->Input.GetName());
			if (const auto* Output = Cast<UNiagaraNodeOutput>(Node))
				for (const auto& Export : Output->Outputs)
				{
					if (++Work > 262144) return false;
					References->Add(Export.GetName());
				}
			const FString Class = Node->GetClass()->GetName();
			if (Class == TEXT("EdGraphNode_Comment"))
			{ if (!Node->Pins.IsEmpty()) return false; continue; }
			if (const auto* Nested = Cast<UNiagaraNodeFunctionCall>(Node))
			{
				if (Class == TEXT("NiagaraNodeCustomHlsl"))
				{ if (!CustomHlslHasClosedValueContract(Nested, &Work)) return false; }
				else if (!Nested->FunctionScript || !Inspect(SelectedCallGraph(Nested), Depth + 1)) return false;
			}
			else if (Class != TEXT("NiagaraNodeInput") && Class != TEXT("NiagaraNodeOutput")
				&& Class != TEXT("NiagaraNodeParameterMapGet") && Class != TEXT("NiagaraNodeParameterMapSet")
				&& Class != TEXT("NiagaraNodeStaticSwitch") && Class != TEXT("NiagaraNodeOp")
				&& Class != TEXT("NiagaraNodeReroute") && Class != TEXT("NiagaraNodeConvert")
				&& Class != TEXT("NiagaraNodeIf") && Class != TEXT("NiagaraNodeSelect")) return false;
			for (const auto* Pin : Node->Pins)
			{
				if (++Work > 262144 || !Pin || Pin->bOrphanedPin) return false;
				References->Add(Pin->PinName);
				if ((Class == TEXT("NiagaraNodeIf") || Class == TEXT("NiagaraNodeSelect"))
					&& UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == FNiagaraTypeDefinition::GetParameterMapDef()) return false;
			}
		}
		Done.Add(Graph); return true;
	};
	const bool Complete = Inspect(Root, 0);
	// An unavailable inventory is cached only as unknown, never as absence.
	// Exact selected-version graph pointers live only for this validation request.
	if (ReferenceCache) ReferenceCache->Add(Root, Complete ? References : TSharedPtr<TSet<FName>>());
	return Complete && !References->Contains(FName(*Variable));
}

TSharedRef<FJsonObject> InspectReadBranchContext(const UNiagaraGraph* Root, const FJsonObject& Row, int32& Work,
	const UNiagaraSystem* System = nullptr, const FVersionedNiagaraEmitterData* Emitter = nullptr,
	TMap<FString, TSharedPtr<FJsonObject>>* ProofCache = nullptr,
	const FStaticBoolSourceResolver* ResolveStatic = nullptr, const void* StaticHistoryIdentity = nullptr,
	TMap<const UNiagaraGraph*, TMap<const UEdGraphNode*, int32>>* UsageCache = nullptr,
	TMap<const UNiagaraGraph*, TSharedPtr<TSet<FName>>>* ReferenceCache = nullptr)
{
	auto Result = MakeShared<FJsonObject>(); Result->SetBoolField(TEXT("branch_context_verified"), false);
	Result->SetStringField(TEXT("scope"), TEXT("original_read_upstream_dependencies_and_caller_inputs"));
	auto Fail = [&](const TCHAR* Reason) { Result->SetStringField(TEXT("limitation"), Reason); return Result; };
	FString Path, NodeId, PinId, Variable;
	if (!Root || !Row.GetBoolField(TEXT("module_path_verified")) || !Row.TryGetStringField(TEXT("module_path_guids"), Path)
		|| !Row.TryGetStringField(TEXT("node_id"), NodeId) || !Row.TryGetStringField(TEXT("pin_id"), PinId))
		return Fail(TEXT("read_branch_original_context_unresolved"));
	TArray<FString> Calls; Path.ParseIntoArray(Calls, TEXT("/"), true);
	if (Calls.Num() > 64) return Fail(TEXT("read_branch_call_depth_exceeded"));
	const UNiagaraGraph* Leaf = Root; TArray<const UNiagaraNodeFunctionCall*> Frames;
	for (const FString& Id : Calls)
	{
		const UNiagaraNodeFunctionCall* Found = nullptr; int32 Matches = 0;
		for (const UEdGraphNode* Node : Leaf->Nodes)
			if (Node && Node->NodeGuid.ToString() == Id) { Found = Cast<UNiagaraNodeFunctionCall>(Node); ++Matches; }
		if (Matches != 1 || !Found || !SelectedCallGraph(Found)) return Fail(TEXT("read_branch_call_identity_unresolved"));
		Frames.Add(Found); Leaf = SelectedCallGraph(Found);
	}
	const UEdGraphPin* SourcePin = nullptr; int32 Matches = 0;
	for (const UEdGraphNode* Node : Leaf->Nodes)
		if (Node && Node->NodeGuid.ToString() == NodeId)
			for (const auto* Pin : Node->Pins)
				if (Pin && Pin->PinId.ToString() == PinId) { SourcePin = Pin; ++Matches; }
	if (Matches != 1 || !SourcePin) return Fail(TEXT("read_branch_leaf_pin_identity_unresolved"));
	// Function-body independence depends on the exact variable as well as the
	// node occurrence. Never reuse one output's absence proof for another output.
	Row.TryGetStringField(TEXT("variable"), Variable);
	const auto* ReadMetadata = Leaf->GetScriptVariable(SourcePin->PinName);
	const FNiagaraVariable ReadVariable(UEdGraphSchema_Niagara::PinToTypeDefinition(SourcePin), SourcePin->PinName);
	const bool ExternalPrecedence = Variable == ReadVariable.GetName().ToString()
		&& SourcePin->GetOwningNode()->GetClass()->GetFName() == TEXT("NiagaraNodeParameterMapGet")
		&& ExternalReadPrecedesOtherUsages(ReadVariable, ReadMetadata, System,
			static_cast<ENiagaraScriptUsage>(Row.GetNumberField(TEXT("stage_usage"))), Emitter != nullptr);
	const TSharedPtr<FJsonObject>* TemporalStorage = nullptr; const TSharedPtr<FJsonObject>* InitialLoad = nullptr;
	const TSharedPtr<FJsonObject>* TemporalAlias = nullptr;
	// At Update entry the retained, synchronized native InputData load defines
	// this Initial attribute. Earlier usages cannot replace the loaded provider
	// during this read's upstream map traversal. This does not prove they kept
	// the original Spawn value; current-map writes are still inspected normally.
	const bool InitialDatasetPrecedence = Variable == ReadVariable.GetName().ToString()
		&& Row.GetNumberField(TEXT("stage_usage")) == static_cast<int32>(ENiagaraScriptUsage::ParticleUpdateScript)
		&& Row.TryGetObjectField(TEXT("temporal_alias"), TemporalAlias) && (*TemporalAlias)->GetBoolField(TEXT("temporal_alias_mapping_verified"))
		&& (*TemporalAlias)->GetStringField(TEXT("alias_kind")) == TEXT("Initial")
		&& Row.TryGetObjectField(TEXT("temporal_storage"), TemporalStorage) && (*TemporalStorage)->GetBoolField(TEXT("compiled_storage_verified"))
		&& (*TemporalStorage)->TryGetObjectField(TEXT("load_translation"), InitialLoad) && (*InitialLoad)->GetBoolField(TEXT("translated_load_mapping_verified"))
		&& (*InitialLoad)->GetStringField(TEXT("source_variable")) == Variable;
	const bool PreviousDatasetPrecedence = Variable == ReadVariable.GetName().ToString()
		&& Row.GetNumberField(TEXT("stage_usage")) == static_cast<int32>(ENiagaraScriptUsage::ParticleUpdateScript)
		&& Row.TryGetObjectField(TEXT("temporal_alias"), TemporalAlias) && (*TemporalAlias)->GetBoolField(TEXT("temporal_alias_mapping_verified"))
		&& (*TemporalAlias)->GetStringField(TEXT("alias_kind")) == TEXT("Previous")
		&& Row.TryGetObjectField(TEXT("temporal_storage"), TemporalStorage) && (*TemporalStorage)->GetBoolField(TEXT("compiled_storage_verified"))
		&& (*TemporalStorage)->TryGetObjectField(TEXT("load_translation"), InitialLoad) && (*InitialLoad)->GetBoolField(TEXT("translated_load_mapping_verified"))
		&& (*InitialLoad)->GetStringField(TEXT("source_variable")) == (*TemporalAlias)->GetStringField(TEXT("source_variable"));
	FString UsageId; Row.TryGetStringField(TEXT("stage_usage_id"), UsageId);
	const FString ProofKey = FString::FromInt(Root->GetUniqueID()) + TEXT(":") + Path + TEXT(":") + NodeId
		+ TEXT(":") + FString::FromInt(static_cast<int32>(Row.GetNumberField(TEXT("stage_usage"))))
		+ TEXT(":") + UsageId
		+ FString::Printf(TEXT(":%p:%p"), static_cast<const void*>(System), static_cast<const void*>(Emitter))
		+ FString::Printf(TEXT(":static_history:%p"), StaticHistoryIdentity)
		+ TEXT(":variable:") + Variable
		+ (InitialDatasetPrecedence ? TEXT(":initial_dataset_load") : TEXT(":no_initial_dataset_load"))
		+ (PreviousDatasetPrecedence ? TEXT(":previous_dataset_load") : TEXT(":no_previous_dataset_load"))
		+ (ExternalPrecedence ? TEXT(":external:") + Variable : TEXT(":all_usage_sources"));
	if (ProofCache) if (const auto* Existing = ProofCache->Find(ProofKey)) return Existing->ToSharedRef();
	ON_SCOPE_EXIT { if (ProofCache) ProofCache->Add(ProofKey, Result); };
	TArray<TSharedPtr<FJsonValue>> Checks;
	TArray<TSharedPtr<FJsonValue>> IndependentFunctions;
	TSet<const UEdGraphNode*> Active;
	TSet<FString> Done;
	TMap<const UEdGraphNode*, int32> LocalRootUsages;
	const TMap<const UEdGraphNode*, int32>* CachedUsages = UsageCache ? UsageCache->Find(Root) : nullptr;
	if (!CachedUsages)
	{
		if (UsageCache && UsageCache->Num() >= 128) return Fail(TEXT("read_branch_usage_cache_root_limit_exceeded"));
		if (!BuildRootUsageMap(Root, LocalRootUsages, Work))
		{
			Result->SetNumberField(TEXT("dependency_visits_at_failure"), Work);
			return Fail(TEXT("read_branch_usage_traversal_budget_or_link_invalid"));
		}
		// Cache only a completed map, scoped to this read-only validation request.
		// Shared nodes across usages retain INDEX_NONE; no graph proof is widened.
		if (UsageCache) CachedUsages = &UsageCache->Add(Root, MoveTemp(LocalRootUsages));
	}
	const auto& RootUsages = CachedUsages ? *CachedUsages : LocalRootUsages;
	const auto* UsageRoot = Frames.Num() ? static_cast<const UEdGraphNode*>(Frames[0]) : SourcePin->GetOwningNode();
	const int32* MappedUsage = RootUsages.Find(UsageRoot);
	ENiagaraScriptUsage BranchUsage = MappedUsage && *MappedUsage != INDEX_NONE
		? static_cast<ENiagaraScriptUsage>(*MappedUsage) : ENiagaraScriptUsage::Function;
	Result->SetNumberField(TEXT("history_originating_usage"), Row.GetNumberField(TEXT("stage_usage")));
	Result->SetBoolField(TEXT("compiler_usage_mapping_verified"), MappedUsage && *MappedUsage != INDEX_NONE);
	if (MappedUsage && *MappedUsage != INDEX_NONE) Result->SetNumberField(TEXT("compiler_usage"), *MappedUsage);
	FString Limitation;
	TArray<const UNiagaraNodeFunctionCall*> ContextFrames = Frames;
	TFunction<bool(const UEdGraphNode*, int32, bool, bool)> Visit;
	Visit = [&](const UEdGraphNode* Node, int32 Depth, bool EnterFunction, bool ThroughMapOutput)
	{
		if (!Node || Depth > 128 || ++Work > 262144) { Limitation = TEXT("read_branch_dependency_budget_exceeded"); return false; }
		const ENiagaraScriptUsage SavedUsage = BranchUsage;
		const auto SavedFrames = ContextFrames;
		ON_SCOPE_EXIT { BranchUsage = SavedUsage; ContextFrames = SavedFrames; };
		if (Node->GetGraph() == Root)
		{
			ContextFrames.Reset();
			const int32* Usage = RootUsages.Find(Node);
			BranchUsage = Usage && *Usage != INDEX_NONE ? static_cast<ENiagaraScriptUsage>(*Usage) : ENiagaraScriptUsage::Function;
		}
		if (Active.Contains(Node)) { Limitation = TEXT("read_branch_dependency_cycle"); return false; }
		FString ContextKey = FString::FromInt(Node->GetUniqueID()) + TEXT(":") + FString::FromInt(static_cast<int32>(BranchUsage))
			+ (ThroughMapOutput ? TEXT(":map") : TEXT(":value"));
		for (const auto* Frame : ContextFrames) ContextKey += TEXT("/") + FString::FromInt(Frame->GetUniqueID());
		if (EnterFunction && Done.Contains(ContextKey)) return true;
		Active.Add(Node); ON_SCOPE_EXIT { Active.Remove(Node); };
		TArray<const UEdGraphPin*> SelectedInputs;
		const auto* StaticSwitch = Cast<UNiagaraNodeStaticSwitch>(Node);
		if (StaticSwitch)
		{
			FString SelectorPath = TEXT("/");
			for (const auto* Frame : ContextFrames) SelectorPath += Frame->NodeGuid.ToString() + TEXT("/");
			auto Check = InspectLiteralStaticSelector(Node, ResolveStatic, SelectorPath); Checks.Add(MakeShared<FJsonValueObject>(Check));
			if (!Check->GetBoolField(TEXT("selector_verified")) && !CastChecked<UNiagaraNodeStaticSwitch>(Node)->SwitchTypeData.SwitchConstant.IsNone())
			{
				Check = InspectCompilerStaticSelector(Node, System, Emitter, BranchUsage);
				Checks.Last() = MakeShared<FJsonValueObject>(Check);
			}
			else if (!Check->GetBoolField(TEXT("selector_verified")) && !CastChecked<UNiagaraNodeStaticSwitch>(Node)->SwitchTypeData.bExposeAsPin)
			{
				Check = InspectCallerStaticSelector(Node, ContextFrames);
				Checks.Last() = MakeShared<FJsonValueObject>(Check);
			}
			Check->SetStringField(TEXT("call_path_guids"), SelectorPath);
			if (!Check->GetBoolField(TEXT("selector_verified")))
			{ Limitation = TEXT("read_upstream_static_selector_unresolved"); return false; }
			if (!SelectedStaticInputs(*StaticSwitch, *Check, SelectedInputs))
			{ Limitation = TEXT("read_static_selector_selected_input_layout_unresolved"); return false; }
		}
		for (const auto* Pin : Node->Pins)
			if (Pin && Pin->Direction == EGPD_Input && (!StaticSwitch || SelectedInputs.Contains(Pin)))
				for (const auto* Link : Pin->LinkedTo)
					if (!Link || Link->Direction != EGPD_Output || !Visit(Link->GetOwningNode(), Depth + 1, true,
						UEdGraphSchema_Niagara::PinToTypeDefinition(Link) == FNiagaraTypeDefinition::GetParameterMapDef()))
					{ if (Limitation.IsEmpty()) Limitation = TEXT("read_branch_invalid_link"); return false; }
		if (EnterFunction)
			if (const auto* Call = Cast<UNiagaraNodeFunctionCall>(Node))
				if (Call->FunctionScript)
				{
					if (ThroughMapOutput && FunctionHasNoScopedReference(Call, Variable, Work, ReferenceCache))
					{
						auto Evidence = MakeShared<FJsonObject>(); Evidence->SetStringField(TEXT("node_id"), Call->NodeGuid.ToString());
						Evidence->SetStringField(TEXT("variable"), Variable); Evidence->SetStringField(TEXT("graph_path"), SelectedCallGraph(Call)->GetPathName());
						Evidence->SetStringField(TEXT("classification"), TEXT("informational"));
						Evidence->SetBoolField(TEXT("all_branch_scoped_reference_absence_verified"), true);
						Evidence->SetBoolField(TEXT("all_branch_local_reference_absence_verified"), Variable.StartsWith(TEXT("Local.")));
						IndependentFunctions.Add(MakeShared<FJsonValueObject>(Evidence)); Done.Add(ContextKey); return true;
					}
					const auto* Graph = SelectedCallGraph(Call); int32 Outputs = 0;
					if (!Graph) { Limitation = TEXT("read_branch_selected_function_unavailable"); return false; }
					if (ContextFrames.Num() >= 64) { Limitation = TEXT("read_branch_call_depth_exceeded"); return false; }
					ContextFrames.Add(Call);
					for (const UEdGraphNode* Candidate : Graph->Nodes)
						if (const auto* Output = Cast<UNiagaraNodeOutput>(Candidate))
							if (Output->GetUsage() == Call->GetCalledUsage())
							{ ++Outputs; if (!Visit(Output, Depth + 1, true, false)) return false; }
					if (Outputs != 1) { Limitation = TEXT("read_branch_function_output_ambiguous"); return false; }
				}
		if (EnterFunction) Done.Add(ContextKey); return true;
	};
	bool Verified = Visit(SourcePin->GetOwningNode(), 0, true, false);
	// Walk ancestors from the leaf outward. Do not enter their entire bodies:
	// those contain downstream/unrelated reads as well as this exact occurrence.
	for (int32 Index = Frames.Num() - 1; Verified && Index >= 0; --Index)
	{ ContextFrames = Frames; ContextFrames.SetNum(Index); Verified = Visit(Frames[Index], 0, false, false); }
	Row.TryGetStringField(TEXT("variable"), Variable);
	Result->SetBoolField(TEXT("external_provider_precedes_other_usage_writes"), ExternalPrecedence);
	Result->SetBoolField(TEXT("native_loaded_initial_attribute_precedes_other_usage_writes"), InitialDatasetPrecedence);
	Result->SetBoolField(TEXT("native_loaded_previous_attribute_precedes_other_usage_writes"), PreviousDatasetPrecedence);
	if (Verified && !Variable.StartsWith(TEXT("Local.")) && !ExternalPrecedence && !InitialDatasetPrecedence && !PreviousDatasetPrecedence)
	{
		// Non-local writes can arrive from other usages. Until a native usage
		// relation is proved, conservatively include those roots in this proof.
		for (const UEdGraphNode* Node : Root->Nodes)
			if (const auto* Output = Cast<UNiagaraNodeOutput>(Node))
				if (static_cast<int32>(Output->GetUsage()) != static_cast<int32>(Row.GetNumberField(TEXT("stage_usage"))))
				{
					ContextFrames.Reset();
					BranchUsage = Output->GetUsage();
					if (!Visit(Output, 0, true, false)) { Verified = false; break; }
				}
	}
	Result->SetArrayField(TEXT("static_selector_checks"), Checks);
	Result->SetArrayField(TEXT("independent_local_function_bodies"), IndependentFunctions);
	Result->SetArrayField(TEXT("independent_scoped_function_bodies"), IndependentFunctions);
	Result->SetBoolField(TEXT("branch_context_verified"), Verified);
	if (!Verified) Result->SetStringField(TEXT("limitation"), Limitation);
	return Result;
}

static TSharedRef<FJsonObject> ComposeInitialDataSetSource(const FNiagaraVariable& Variable, const FGuid& UsageGuid,
	const TSharedRef<FJsonObject>& Alias, const TSharedRef<FJsonObject>& Storage, const TSharedRef<FJsonObject>& Spawn,
	const TSharedRef<FJsonObject>& Result)
{
	auto Refuse = [&](const TCHAR* Why) { Result->SetStringField(TEXT("limitation"), Why); return Result; };
	const bool ExpressionSource = Spawn->HasField(TEXT("spawn_final_expression_writer_verified")) && Spawn->GetBoolField(TEXT("spawn_final_expression_writer_verified"));
	if (!Storage->GetBoolField(TEXT("compiled_storage_verified")) || (!Spawn->GetBoolField(TEXT("spawn_final_literal_writer_verified")) && !ExpressionSource)
		|| Storage->GetStringField(TEXT("emitter_handle_id")) != Spawn->GetStringField(TEXT("emitter_handle_id"))
		|| Storage->GetStringField(TEXT("stage_usage_id")) != UsageGuid.ToString()
		|| Spawn->GetStringField(TEXT("variable")) != Alias->GetStringField(TEXT("source_variable")))
		return Refuse(TEXT("initial_spawn_storage_identity_or_source_unresolved"));
	const TSharedPtr<FJsonObject>* Load = nullptr; const TSharedPtr<FJsonObject>* Copy = nullptr;
	if (!Storage->TryGetObjectField(TEXT("load_translation"), Load) || !(*Load)->GetBoolField(TEXT("translated_load_mapping_verified"))
		|| !Storage->TryGetObjectField(TEXT("spawn_translation"), Copy) || !(*Copy)->GetBoolField(TEXT("translated_initial_copy_verified")))
		return Refuse(TEXT("initial_current_translation_copy_or_load_unavailable"));
	const auto Literal = (*Copy)->GetObjectField(TEXT("source_literal")); double Value = 0;
	if (ExpressionSource)
	{
		FString GraphSignature, TranslationSignature;
		if (!Spawn->TryGetStringField(TEXT("writer_expression_signature"), GraphSignature) || GraphSignature.IsEmpty()
			|| !Literal->TryGetStringField(TEXT("expression_signature"), TranslationSignature) || GraphSignature != TranslationSignature
			|| !Literal->GetBoolField(TEXT("translated_source_expression_verified")))
			return Refuse(TEXT("initial_graph_and_translation_expression_structure_mismatch"));
		Result->SetBoolField(TEXT("read_source_resolved"), true);
		Result->SetBoolField(TEXT("spawn_initialization_source_verified"), true);
		Result->SetBoolField(TEXT("native_update_default_suppression_verified"), true);
		Result->SetBoolField(TEXT("expression_structure_correspondence_verified"), true);
		Result->SetStringField(TEXT("classification"), TEXT("informational"));
		Result->SetStringField(TEXT("source_kind"), TEXT("native_initial_dataset_provider_from_closed_float_expression"));
		Result->SetStringField(TEXT("source_node_id"), Spawn->GetStringField(TEXT("writer_node_id")));
		Result->SetStringField(TEXT("source_pin_id"), Spawn->GetStringField(TEXT("writer_pin_id")));
		Result->SetStringField(TEXT("reason"), TEXT("Dependency graph và biểu thức Spawn native cùng cấu trúc Add/Multiply/literal float; bản sao Initial và nạp Update hiện hành cùng ngữ cảnh. Không tính biểu thức, thực thi HLSL hoặc chứng nhận giá trị runtime/toàn hệ thống."));
		return Result;
	}
	const int32 Components = Variable.GetType() == FNiagaraTypeDefinition::GetVec2Def() ? 2
		: Variable.GetType() == FNiagaraTypeDefinition::GetVec3Def() ? 3
		: (Variable.GetType() == FNiagaraTypeDefinition::GetVec4Def() || Variable.GetType() == FNiagaraTypeDefinition::GetColorDef()) ? 4 : 0;
	bool ValuesMatch = false;
	if (Components)
	{
		const TArray<TSharedPtr<FJsonValue>>* GraphValues = nullptr; const TArray<TSharedPtr<FJsonValue>>* TranslationValues = nullptr;
		ValuesMatch = Spawn->TryGetArrayField(TEXT("literal_components"), GraphValues)
			&& Literal->TryGetArrayField(TEXT("components"), TranslationValues)
			&& GraphValues->Num() == Components && TranslationValues->Num() == Components;
		for (int32 At = 0; ValuesMatch && At < Components; ++At)
		{
			double A = 0, B = 0;
			ValuesMatch = (*GraphValues)[At]->TryGetNumber(A) && (*TranslationValues)[At]->TryGetNumber(B)
				&& FMath::IsFinite(A) && FMath::IsFinite(B) && static_cast<float>(A) == static_cast<float>(B);
		}
	}
	else
	{
		double Translated = 0;
		ValuesMatch = Spawn->TryGetNumberField(TEXT("literal_value"), Value) && Literal->TryGetNumberField(TEXT("value"), Translated)
			&& FMath::IsFinite(Value) && FMath::IsFinite(Translated)
			&& (Variable.GetType() == FNiagaraTypeDefinition::GetFloatDef()
				? static_cast<float>(Translated) == static_cast<float>(Value) : Translated == Value);
	}
	if (!Literal->GetBoolField(TEXT("translated_source_literal_verified")) || !ValuesMatch
		|| Literal->GetStringField(TEXT("source_variable")) != Alias->GetStringField(TEXT("source_variable")))
		return Refuse(TEXT("initial_graph_and_translation_final_source_mismatch"));
	Result->SetBoolField(TEXT("read_source_resolved"), true);
	Result->SetBoolField(TEXT("spawn_initialization_source_verified"), true);
	Result->SetBoolField(TEXT("native_update_default_suppression_verified"), true);
	Result->SetStringField(TEXT("classification"), TEXT("informational"));
	Result->SetStringField(TEXT("source_kind"), TEXT("native_initial_persistent_dataset_provider"));
	Result->SetStringField(TEXT("source_node_id"), Spawn->GetStringField(TEXT("writer_node_id")));
	Result->SetStringField(TEXT("source_pin_id"), Spawn->GetStringField(TEXT("writer_pin_id")));
	Result->SetStringField(TEXT("reason"), TEXT("Nguồn Spawn, bản sao Initial và nạp dataset Update cùng ngữ cảnh; tại read chỉ có default bị quy tắc native Update bỏ qua. Metadata vắng không được suy ra là Value; nguồn được chứng minh bằng dataset hiện hành và bản sao Spawn đúng kiểu. Không xác nhận giá trị runtime, việc giữ nguyên giá trị qua sự kiện hoặc toàn hệ thống."));
	return Result;
}

TSharedRef<FJsonObject> ComposeExpressionDataSetSource(const FNiagaraVariable& Variable, const FGuid& UsageGuid,
	const TSharedRef<FJsonObject>& Alias, const TSharedRef<FJsonObject>& Storage)
{
	auto Result = MakeShared<FJsonObject>(); Result->SetBoolField(TEXT("read_source_resolved"), false);
	Result->SetBoolField(TEXT("runtime_value_verified"), false); Result->SetBoolField(TEXT("whole_source_chain_verified"), false);
	Result->SetStringField(TEXT("classification"), TEXT("unknown")); Result->SetStringField(TEXT("variable"), Variable.GetName().ToString());
	Result->SetStringField(TEXT("scope"), TEXT("exact_root_update_expression_dependency_provider_not_runtime_or_whole_source_chain"));
	Result->SetStringField(TEXT("limitation"), TEXT("expression_current_typed_dataset_provider_not_verified"));
	Result->SetObjectField(TEXT("input_dataset"), Storage); Result->SetObjectField(TEXT("temporal_alias"), Alias);
	const bool Ordinary = Alias->GetStringField(TEXT("limitation")) == TEXT("not_native_temporal_alias");
	const bool Previous = Alias->GetBoolField(TEXT("temporal_alias_mapping_verified")) && Alias->GetStringField(TEXT("alias_kind")) == TEXT("Previous");
	const bool Initial = Alias->GetBoolField(TEXT("temporal_alias_mapping_verified")) && Alias->GetStringField(TEXT("alias_kind")) == TEXT("Initial");
	const TSharedPtr<FJsonObject>* Load = nullptr;
	if (!(Ordinary || Previous || Initial) || !Storage->GetBoolField(TEXT("compiled_storage_verified"))
		|| Storage->GetStringField(TEXT("stage_usage_id")) != UsageGuid.ToString()
		|| !Storage->TryGetObjectField(TEXT("load_translation"), Load) || !(*Load)->GetBoolField(TEXT("translated_load_mapping_verified"))
		|| (*Load)->GetStringField(TEXT("source_variable")) != (Previous ? Alias->GetStringField(TEXT("source_variable")) : Variable.GetName().ToString()))
		return Result;
	if (Initial)
	{
		const TSharedPtr<FJsonObject>* Spawn = nullptr;
		if (!Storage->TryGetObjectField(TEXT("binding_initial_spawn_source"), Spawn))
		{ Result->SetStringField(TEXT("limitation"), TEXT("expression_initial_spawn_source_unavailable")); return Result; }
		ComposeInitialDataSetSource(Variable, UsageGuid, Alias, Storage, (*Spawn).ToSharedRef(), Result);
		if (!Result->GetBoolField(TEXT("read_source_resolved"))) return Result;
	}
	Result->SetBoolField(TEXT("read_source_resolved"), true); Result->SetStringField(TEXT("classification"), TEXT("informational"));
	Result->SetStringField(TEXT("source_kind"), Initial ? TEXT("native_expression_initial_input_dataset") : Previous
		? TEXT("native_expression_previous_input_dataset") : TEXT("native_expression_particle_input_dataset"));
	Result->SetStringField(TEXT("reason"), TEXT("Dependency có đúng lượt đọc native tại input map gốc và nạp dataset Update hiện hành đúng emitter/usage/kiểu. Initial kiểm thêm nguồn Spawn/copy; Previous kiểm copy sau load biến gốc. Không tính biểu thức hoặc chứng nhận giá trị runtime/toàn chuỗi."));
	Result->RemoveField(TEXT("limitation")); return Result;
}

template<typename HistoryType, typename ReadType>
TSharedRef<FJsonObject> ComposeTemporalReadSource(const HistoryType& History, int32 Index, const ReadType& Read,
	const FJsonObject& Row, const TMap<FString, const UNiagaraScriptVariable*>& MetadataIndex, int32& Work, bool AllowPrevious = false, bool PrimaryAttribute = false)
{
	auto Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("read_source_resolved"), false);
	Result->SetBoolField(TEXT("runtime_value_verified"), false);
	Result->SetBoolField(TEXT("whole_source_chain_verified"), false);
	Result->SetBoolField(TEXT("spawn_initialization_source_verified"), false);
	Result->SetBoolField(TEXT("expression_structure_correspondence_verified"), false);
	Result->SetStringField(TEXT("classification"), TEXT("unknown"));
	const auto Alias = Row.GetObjectField(TEXT("temporal_alias"));
	const bool Previous = !PrimaryAttribute && Alias->GetStringField(TEXT("alias_kind")) == TEXT("Previous");
	Result->SetStringField(TEXT("scope"), PrimaryAttribute ? TEXT("native_cpu_update_primary_particle_input_provider_not_previous_frame_origin_or_runtime") : Previous
		? TEXT("native_previous_input_dataset_provider_at_exact_update_read_not_runtime_or_system_certificate")
		: TEXT("native_initial_dataset_provider_at_exact_update_read_not_runtime_or_system_certificate"));
	auto Refuse = [&](const TCHAR* Why) {
		FString Reason(Why); if (PrimaryAttribute) Reason.ReplaceInline(TEXT("initial_"), TEXT("primary_attribute_")); else if (Previous) Reason.ReplaceInline(TEXT("initial_"), TEXT("previous_"));
		Result->SetStringField(TEXT("limitation"), Reason); return Result;
	};
	if (Previous && !AllowPrevious) return Refuse(TEXT("initial_composition_usage_or_type_not_supported"));
	if (!History.Variables.IsValidIndex(Index) || !Read.ReadPin.Pin || !History.PerVariableWriteHistory.IsValidIndex(Index))
		return Refuse(TEXT("initial_read_native_identity_unavailable"));
	const auto& Variable = History.Variables[Index];
	Result->SetStringField(TEXT("variable"), Variable.GetName().ToString());
	const bool AliasAccepted = PrimaryAttribute
		? Variable.GetName().ToString().StartsWith(TEXT("Particles.")) && Variable.GetName() != TEXT("Particles.ID") && Variable.GetName() != TEXT("Particles.UniqueID")
			&& Alias->GetStringField(TEXT("limitation")) == TEXT("not_native_temporal_alias")
		: Alias->GetBoolField(TEXT("temporal_alias_mapping_verified")) && (Previous || Alias->GetStringField(TEXT("alias_kind")) == TEXT("Initial"));
	if (!AliasAccepted
		|| History.OriginatingScriptUsage != ENiagaraScriptUsage::ParticleUpdateScript || (!Previous
			&& Variable.GetType() != FNiagaraTypeDefinition::GetFloatDef() && Variable.GetType() != FNiagaraTypeDefinition::GetIntDef()
			&& Variable.GetType() != FNiagaraTypeDefinition::GetBoolDef() && Variable.GetType() != FNiagaraTypeDefinition::GetVec2Def()
			&& Variable.GetType() != FNiagaraTypeDefinition::GetVec3Def() && Variable.GetType() != FNiagaraTypeDefinition::GetVec4Def()
			&& Variable.GetType() != FNiagaraTypeDefinition::GetColorDef()))
		return Refuse(TEXT("initial_composition_usage_or_type_not_supported"));
	if (!Row.GetBoolField(TEXT("module_path_verified")) || !Row.GetObjectField(TEXT("read_branch_context"))->GetBoolField(TEXT("branch_context_verified")))
		return Refuse(TEXT("initial_read_selected_branch_unresolved"));
	const auto Selection = Row.GetObjectField(TEXT("native_source_selection"));
	if (!Selection->GetBoolField(TEXT("parameter_map_selection_verified")) || !Selection->GetBoolField(TEXT("selected_source_is_default")))
		return Refuse(TEXT("initial_current_write_requires_existing_source_resolver"));
	// HandleVariableRead captures the last write at this exact read. Only the
	// prefix through that occurrence may determine its source; later MapSet
	// writes must not invalidate an earlier native dataset load.
	// In Update the native per-instance-attribute rule ignores these defaults;
	// a real MapSet keeps precedence unresolved here. Binding/Custom defaults may
	// be ignored only with a current native dataset load/copy proof below.
	const auto Storage = Row.GetObjectField(PrimaryAttribute ? TEXT("primary_attribute_storage") : TEXT("temporal_storage"));
	const TSharedPtr<FJsonObject>* PreviousLoad = nullptr;
	const bool PreviousDefaultIgnored = Previous && Storage->GetBoolField(TEXT("compiled_storage_verified"))
		&& Storage->GetStringField(TEXT("stage_usage_id")) == History.UsageGuid.ToString()
		&& Storage->TryGetObjectField(TEXT("load_translation"), PreviousLoad)
		&& (*PreviousLoad)->GetBoolField(TEXT("translated_load_mapping_verified"))
		&& (*PreviousLoad)->GetStringField(TEXT("source_variable")) == Alias->GetStringField(TEXT("source_variable"));
	const TSharedPtr<FJsonObject>* InitialLoad = nullptr;
	const bool InitialDefaultIgnored = !Previous && Storage->GetBoolField(TEXT("compiled_storage_verified"))
		&& Storage->GetStringField(TEXT("stage_usage_id")) == History.UsageGuid.ToString()
		&& Storage->TryGetObjectField(TEXT("load_translation"), InitialLoad)
		&& (*InitialLoad)->GetBoolField(TEXT("translated_load_mapping_verified"))
		&& (*InitialLoad)->GetStringField(TEXT("source_variable")) == Variable.GetName().ToString();
	TArray<TSharedPtr<FJsonValue>> IgnoredDefaults;
	const auto& Writes = History.PerVariableWriteHistory[Index];
	if (Writes.IsEmpty() || Writes.Num() > 4096) return Refuse(TEXT("initial_default_write_history_missing_or_over_budget"));
	int32 LastPriorWrite = INDEX_NONE;
	if (Read.PreviousWritePin.Pin)
	{
		int32 Matches = 0;
		for (int32 At = 0; At < Writes.Num(); ++At)
		{
			if (++Work > 262144) return Refuse(TEXT("initial_composition_dependency_budget_exceeded"));
			if (Writes[At] == Read.PreviousWritePin) { LastPriorWrite = At; ++Matches; }
		}
		if (Matches != 1) return Refuse(TEXT("initial_selected_write_occurrence_missing_or_ambiguous"));
	}
	else
	{
		if (!History.PerVariableReadHistory.IsValidIndex(Index) || History.PerVariableReadHistory[Index].IsEmpty()
			|| &History.PerVariableReadHistory[Index][0] != &Read || !Writes[0].Pin
			|| Writes[0].Pin->GetOwningNode() != Read.ReadPin.Pin->GetOwningNode()
			|| Writes[0].ModuleName != Read.ReadPin.ModuleName
			|| VFXForgeNiagaraStackAudit::FindReadDefaultPin(Read.ReadPin.Pin) != Writes[0].Pin)
			return Refuse(TEXT("initial_first_read_default_occurrence_not_verified"));
		LastPriorWrite = 0;
	}
	Result->SetNumberField(TEXT("prior_write_count"), LastPriorWrite + 1);
	Result->SetNumberField(TEXT("later_write_count"), Writes.Num() - LastPriorWrite - 1);
	Result->SetBoolField(TEXT("native_read_write_prefix_verified"), true);
	for (int32 At = 0; At <= LastPriorWrite; ++At)
	{
		const auto& Write = Writes[At];
		if (++Work > 262144) return Refuse(TEXT("initial_composition_dependency_budget_exceeded"));
		const auto* Pin = Write.Pin;
		if (!Pin || !Pin->GetOwningNode() || Pin->GetOwningNode()->GetClass()->GetFName() != TEXT("NiagaraNodeParameterMapGet")
			|| Pin->Direction != EGPD_Input || Pin->bOrphanedPin)
			return Refuse(TEXT("initial_prior_write_or_linked_default_requires_resolution"));
		const UEdGraphPin* Output = nullptr; int32 Matches = 0;
		for (const auto* Candidate : Pin->GetOwningNode()->Pins)
		{
			if (++Work > 262144) return Refuse(TEXT("initial_composition_dependency_budget_exceeded"));
			if (Candidate && Candidate->Direction == EGPD_Output && VFXForgeNiagaraStackAudit::FindReadDefaultPin(Candidate) == Pin)
			{ Output = Candidate; ++Matches; }
		}
		const auto* Metadata = Output ? MetadataIndex.FindRef(ReadPinKey(*Output)) : nullptr;
		if (Matches != 1 || !Output || Output->PinName != Variable.GetName()
			|| (Metadata && Metadata->Variable.GetType() != Variable.GetType())
			|| UEdGraphSchema_Niagara::PinToTypeDefinition(Output) != Variable.GetType()
			|| UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) != Variable.GetType())
			return Refuse(TEXT("initial_default_pair_type_or_value_mode_unresolved"));
		// Native HandleVariableRead ignores Update per-instance defaults. Top-level
		// emitter graphs legitimately lose script-variable metadata on duplication.
		// Do not invent Value mode or parse a fallback: require the exact current
		// typed temporal dataset load. Spawn writer/copy/value proof remains below
		// for Initial; Previous retains its existing load/copy proof, not Spawn proof.
		if (!Metadata && (InitialDefaultIgnored || PreviousDefaultIgnored))
		{
			auto Evidence = MakeShared<FJsonObject>();
			Evidence->SetStringField(TEXT("default_mode"), TEXT("unavailable_not_inferred"));
			Evidence->SetStringField(TEXT("node_id"), Pin->GetOwningNode()->NodeGuid.ToString());
			Evidence->SetStringField(TEXT("pin_id"), Pin->PinId.ToString());
			Evidence->SetStringField(TEXT("variable"), Variable.GetName().ToString());
			Evidence->SetBoolField(TEXT("default_dependency_used"), false);
			Evidence->SetBoolField(TEXT("binding_target_provider_verified"), false);
			Evidence->SetBoolField(Previous ? TEXT("native_previous_load_default_suppression_verified") : TEXT("native_initial_load_default_suppression_verified"), true);
			IgnoredDefaults.Add(MakeShared<FJsonValueObject>(Evidence));
			continue;
		}
		if (!Metadata) return Refuse(TEXT("initial_default_metadata_or_native_suppression_unavailable"));
		if (VFXForgeNiagaraStackAudit::InspectScalarDefault(Variable, Pin, Metadata)->GetBoolField(TEXT("value_default_verified"))) continue;
		const bool Binding = Metadata->DefaultMode == ENiagaraDefaultMode::Binding;
		const bool Custom = Metadata->DefaultMode == ENiagaraDefaultMode::Custom;
		if (!(PreviousDefaultIgnored || InitialDefaultIgnored) || (!Binding && !Custom)
			|| (Binding && (!Pin->LinkedTo.IsEmpty() || !Metadata->DefaultBinding.IsValid()))
			|| (Custom && !VFXForgeNiagaraStackAudit::InspectCustomDefault(Variable, Pin, Metadata)->GetBoolField(TEXT("custom_dependencies_verified"))))
			return Refuse(TEXT("initial_default_pair_type_or_value_mode_unresolved"));
		auto Evidence = MakeShared<FJsonObject>();
		Evidence->SetStringField(TEXT("default_mode"), Binding ? TEXT("Binding") : TEXT("Custom"));
		Evidence->SetStringField(TEXT("node_id"), Pin->GetOwningNode()->NodeGuid.ToString());
		Evidence->SetStringField(TEXT("pin_id"), Pin->PinId.ToString());
		Evidence->SetStringField(TEXT("variable"), Variable.GetName().ToString());
		Evidence->SetBoolField(TEXT("default_dependency_used"), false);
		Evidence->SetBoolField(TEXT("binding_target_provider_verified"), false);
		Evidence->SetBoolField(Previous ? TEXT("native_previous_load_default_suppression_verified") : TEXT("native_initial_load_default_suppression_verified"), true);
		if (Binding) Evidence->SetStringField(TEXT("binding_target"), Metadata->DefaultBinding.GetName().ToString());
		IgnoredDefaults.Add(MakeShared<FJsonValueObject>(Evidence));
	}
	Result->SetArrayField(TEXT("ignored_default_dependencies"), IgnoredDefaults);
	if (PrimaryAttribute)
	{
		if (!InitialDefaultIgnored) return Refuse(TEXT("primary_attribute_current_typed_input_load_not_verified"));
		Result->SetBoolField(TEXT("read_source_resolved"), true);
		Result->SetBoolField(TEXT("native_update_default_suppression_verified"), true);
		Result->SetStringField(TEXT("scope"), TEXT("native_cpu_update_primary_particle_input_provider_not_previous_frame_origin_or_runtime"));
		Result->SetStringField(TEXT("source_kind"), TEXT("native_particle_update_input_dataset_provider"));
		Result->SetStringField(TEXT("source_variable"), Variable.GetName().ToString());
		Result->SetStringField(TEXT("classification"), TEXT("informational"));
		Result->SetObjectField(TEXT("native_dataset_load"), (*InitialLoad).ToSharedRef());
		Result->SetStringField(TEXT("reason"), TEXT("Thuộc tính đúng kiểu được nạp từ dataset CPU hiện hành ở đầu Update; default tại đúng lượt đọc bị quy tắc native bỏ qua. Không xác nhận provider của Binding hoặc giá trị Custom, không lấy write sau read hoặc chứng nhận nguồn của frame trước/runtime/toàn chuỗi."));
		return Result;
	}
	if (Previous)
	{
		const TSharedPtr<FJsonObject>* Load = nullptr;
		if (!Storage->GetBoolField(TEXT("compiled_storage_verified"))
			|| Storage->GetStringField(TEXT("stage_usage_id")) != History.UsageGuid.ToString()
			|| !Storage->TryGetObjectField(TEXT("load_translation"), Load)
			|| !(*Load)->GetBoolField(TEXT("translated_load_mapping_verified"))
			|| (*Load)->GetStringField(TEXT("source_variable")) != Alias->GetStringField(TEXT("source_variable")))
			return Refuse(TEXT("previous_current_dataset_load_and_copy_not_verified"));
		Result->SetBoolField(TEXT("read_source_resolved"), true);
		Result->SetBoolField(TEXT("native_update_default_suppression_verified"), true);
		Result->SetBoolField(TEXT("previous_input_dataset_provider_verified"), true);
		Result->SetStringField(TEXT("classification"), TEXT("informational"));
		Result->SetStringField(TEXT("source_kind"), TEXT("native_previous_update_input_dataset_provider"));
		Result->SetStringField(TEXT("source_variable"), Alias->GetStringField(TEXT("source_variable")));
		Result->SetStringField(TEXT("source_emitter_handle_id"), Storage->GetStringField(TEXT("emitter_handle_id")));
		Result->SetStringField(TEXT("read_node_id"), Read.ReadPin.Pin->GetOwningNode()->NodeGuid.ToString());
		Result->SetStringField(TEXT("read_pin_id"), Read.ReadPin.Pin->PinId.ToString());
		Result->SetObjectField(TEXT("native_dataset_load"), (*Load).ToSharedRef());
		Result->SetStringField(TEXT("reason"), TEXT("Nguồn Previous là thuộc tính đầu vào được nạp và sao chép tại đầu Update; prefix tại read chỉ chứa default bị quy tắc native bỏ qua. Không xác nhận provider của Binding, không lấy write hiện tại của biến gốc, không chứng nhận khởi tạo Spawn, giá trị frame trước hoặc runtime."));
		return Result;
	}
	return ComposeInitialDataSetSource(Variable, History.UsageGuid, Alias.ToSharedRef(), Storage.ToSharedRef(),
		Row.GetObjectField(TEXT("temporal_spawn_source_history")).ToSharedRef(), Result);
}

template<typename HistoryType, typename ReadType>
TSharedRef<FJsonObject> ResolveReadSource(const HistoryType& History, int32 Index, const ReadType& Read,
	const FJsonObject& Row, const UNiagaraSystem* System, bool HasEmitterContext,
	const TMap<FString, const UNiagaraScriptVariable*>& MetadataIndex, bool BranchContextVerified = true,
	bool CompleteIsolatedStageHistory = false, TOptional<ENiagaraScriptUsage> ExternalReadUsage = {}, const FBindingDataSetResolver* ResolveBindingDataSet = nullptr)
{
	auto Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("read_source_resolved"), false);
	Result->SetBoolField(TEXT("runtime_value_verified"), false);
	Result->SetStringField(TEXT("classification"), TEXT("unknown"));
	Result->SetStringField(TEXT("scope"), TEXT("selected_native_read_source_not_runtime_or_system_certificate"));
	Result->SetStringField(TEXT("limitation"), TEXT("source_precedence_or_dependencies_unresolved"));
	if (!History.Variables.IsValidIndex(Index) || !Read.ReadPin.Pin || Read.ReadPin.Pin->Direction != EGPD_Output
		|| !Row.GetBoolField(TEXT("module_path_verified"))) return Result;
	const auto& Variable = History.Variables[Index];
	const FString Name = Variable.GetName().ToString();
	Result->SetStringField(TEXT("variable"), Name);
	if (!BranchContextVerified)
	{ Result->SetStringField(TEXT("limitation"), TEXT("native_static_branch_context_not_fully_resolved")); return Result; }
	const auto Temporal = VFXForgeNiagaraStackAudit::InspectTemporalAlias(Variable, History.Variables, History.OriginatingScriptUsage);
	const bool TemporalRead = Temporal->GetStringField(TEXT("limitation")) != TEXT("not_native_temporal_alias");
	const bool ConcreteUsage = !UNiagaraScript::IsStandaloneScript(History.OriginatingScriptUsage);
	auto Resolve = [&](const TCHAR* Kind, const TCHAR* Reason)
	{
		Result->SetBoolField(TEXT("read_source_resolved"), true);
		Result->SetStringField(TEXT("source_kind"), Kind);
		Result->SetStringField(TEXT("classification"), TEXT("informational"));
		Result->SetStringField(TEXT("reason"), Reason);
		Result->RemoveField(TEXT("limitation"));
	};
	if (Name.StartsWith(TEXT("Engine.")) || Name.StartsWith(TEXT("User.")))
	{
		// Namespace selects the native rule, not evidence that a provider exists.
		// A system history can import an emitter read. Its verified child usage
		// governs the provider; the parent history remains the write-order record.
		const auto ProviderUsage = ExternalReadUsage.Get(History.OriginatingScriptUsage);
		Result->SetNumberField(TEXT("provider_usage"), static_cast<int32>(ProviderUsage));
		Result->SetNumberField(TEXT("parent_history_usage"), static_cast<int32>(History.OriginatingScriptUsage));
		Result->SetBoolField(TEXT("provider_has_emitter_context"), HasEmitterContext);
		const auto Provider = Name.StartsWith(TEXT("Engine."))
			? VFXForgeNiagaraStackAudit::InspectEngineProvider(Variable, ProviderUsage, HasEmitterContext)
			: VFXForgeNiagaraStackAudit::InspectExternalDeclaration(System, Variable);
		Result->SetObjectField(TEXT("provider_evidence"), Provider);
		const bool Verified = Name.StartsWith(TEXT("Engine.")) ? Provider->GetBoolField(TEXT("provider_declaration_verified")) : Provider->GetBoolField(TEXT("declaration_verified"));
		const auto* ReadMetadata = MetadataIndex.FindRef(ReadPinKey(*Read.ReadPin.Pin));
		if (!UNiagaraScript::IsStandaloneScript(ProviderUsage) && Verified && ExternalReadPrecedesOtherUsages(Variable, ReadMetadata, System, ProviderUsage, HasEmitterContext))
			Resolve(TEXT("native_external_provider"), TEXT("Nguồn ngoài đúng tên, kiểu và ngữ cảnh; quy tắc native ưu tiên provider trước default. Không xác nhận giá trị runtime."));
		else Result->SetStringField(TEXT("limitation"), TEXT("external_provider_or_special_binding_not_verified_do_not_use_default"));
		return Result;
	}
	const auto Selection = Row.GetObjectField(TEXT("native_source_selection"));
	if (!Selection->GetBoolField(TEXT("parameter_map_selection_verified"))) return Result;
	const UEdGraphPin* Source = Read.PreviousWritePin.Pin;
	if (!Source && History.PerVariableWriteHistory.IsValidIndex(Index) && !History.PerVariableWriteHistory[Index].IsEmpty())
		Source = History.PerVariableWriteHistory[Index][0].Pin;
	if (!Source || !Source->GetOwningNode() || Source->PinId.ToString() != Selection->GetStringField(TEXT("source_pin_id"))) return Result;
	// HandleParameterRead uses a current-map write before initializing Initial
	// or falling back to a dataset/default. Only the native previous write to
	// this exact temporal variable proves that precedence; the first-history
	// fallback above does not. Do not turn storage/copy evidence into a source.
	if (TemporalRead)
	{
		Result->SetObjectField(TEXT("temporal_alias_evidence"), Temporal);
		if (!Temporal->GetBoolField(TEXT("temporal_alias_mapping_verified")) || Source != Read.PreviousWritePin.Pin
			|| Source->GetOwningNode()->GetClass()->GetFName() != TEXT("NiagaraNodeParameterMapSet")
			|| Source->GetOwningNode()->GetDesiredEnabledState() != ENodeEnabledState::Enabled
			|| Source->PinName != Variable.GetName())
		{ Result->SetStringField(TEXT("limitation"), TEXT("temporal_cross_usage_source_requires_initialization_resolution")); return Result; }
		Result->SetBoolField(TEXT("temporal_current_map_write_precedence_verified"), true);
	}
	Result->SetStringField(TEXT("source_node_id"), Source->GetOwningNode()->NodeGuid.ToString());
	Result->SetStringField(TEXT("source_pin_id"), Source->PinId.ToString());
	const bool Local = Name.StartsWith(TEXT("Local."));
	const bool Particle = Name.StartsWith(TEXT("Particles."));
	if (!ConcreteUsage || (!Local && !Particle) || Name == TEXT("Particles.ID") || Name == TEXT("Particles.UniqueID"))
	{ Result->SetStringField(TEXT("limitation"), TEXT("module_rapid_iteration_intrinsic_or_other_namespace_requires_context")); return Result; }
	const UNiagaraScriptVariable* Metadata = nullptr;
	const ReadType* SourceRead = nullptr;
	TStrongObjectPtr<UNiagaraScriptVariable> Literal;
	if (Source->GetOwningNode()->GetClass()->GetFName() == TEXT("NiagaraNodeParameterMapSet")
		&& Source->GetOwningNode()->GetDesiredEnabledState() == ENodeEnabledState::Enabled)
	{
		Literal.Reset(NewObject<UNiagaraScriptVariable>(GetTransientPackage()));
		Literal->Variable = Variable; Literal->DefaultMode = ENiagaraDefaultMode::Value; Metadata = Literal.Get();
	}
	else if (Source->GetOwningNode()->GetClass()->GetFName() == TEXT("NiagaraNodeParameterMapGet"))
	{
		// Local parameters have no primary dataset or rapid-iteration source.
		// Particle attributes can instead come from another usage/dataset; an
		// observed default pin alone must not override that translator decision.
		if (!Local)
		{ Result->SetStringField(TEXT("limitation"), TEXT("primary_dataset_or_cross_usage_precedes_candidate_default")); return Result; }
		int32 Matches = 0;
		for (const auto* Pin : Source->GetOwningNode()->Pins)
			if (Pin && Pin->Direction == EGPD_Output && VFXForgeNiagaraStackAudit::FindReadDefaultPin(Pin) == Source)
			{ Metadata = MetadataIndex.FindRef(ReadPinKey(*Pin)); ++Matches; }
		if (Matches != 1 || !Metadata) return Result;
		int32 Occurrences = 0;
		for (const auto& Candidate : History.PerVariableReadHistory[Index])
			if (Candidate.ReadPin.Pin && VFXForgeNiagaraStackAudit::FindReadDefaultPin(Candidate.ReadPin.Pin) == Source
				&& Candidate.ReadPin.ModuleName.ToString() == Selection->GetStringField(TEXT("source_module_name")))
			{ SourceRead = &Candidate; ++Occurrences; }
		if (Occurrences != 1) { Result->SetStringField(TEXT("limitation"), TEXT("selected_default_read_occurrence_ambiguous")); return Result; }
	}
	else return Result;
	if (SourceRead && SourceRead == &Read && Metadata->DefaultMode == ENiagaraDefaultMode::FailIfPreviouslyNotSet)
	{
		// HandleParameterRead/ValidateFailIfPreviouslyNotSet also consider defined
		// defaults and OtherOutputParamMapHistories. Absence is proved here only
		// for an isolated concrete single-output stage with one entire history,
		// a Local variable (no external/dataset provider), and exactly this lone
		// required-default write. Never infer absence from PreviousWritePin alone.
		if (CompleteIsolatedStageHistory && Local && !Read.PreviousWritePin.Pin && Source->LinkedTo.IsEmpty()
			&& History.PerVariableWriteHistory.IsValidIndex(Index) && History.PerVariableWriteHistory[Index].Num() == 1)
		{
			Result->SetBoolField(TEXT("source_absence_verified"), true);
			Result->SetStringField(TEXT("classification"), TEXT("proven_violation"));
			Result->SetStringField(TEXT("verified_absence_scope"), TEXT("isolated_single_history_concrete_stage_local_required_read"));
			Result->SetStringField(TEXT("reason"), TEXT("Lượt đọc Local bắt buộc có nguồn ghi trước, nhưng toàn lịch sử duy nhất chỉ có default FailIfPreviouslyNotSet của chính lượt đọc. Không có nguồn ngoài, dataset hoặc usage khác trong ngữ cảnh đã kiểm."));
			Result->RemoveField(TEXT("limitation"));
		}
		else Result->SetStringField(TEXT("limitation"), TEXT("required_source_other_histories_or_prior_defaults_not_exhausted"));
		return Result;
	}
	const auto Value = VFXForgeNiagaraStackAudit::InspectScalarDefault(Variable, Source, Metadata);
	Result->SetObjectField(TEXT("selected_value"), Value);
	auto ExpressionSourcesVerified = [&](const FJsonObject& Dependencies)
	{
		if (!Dependencies.GetBoolField(TEXT("custom_dependencies_verified"))) return false;
		const TArray<TSharedPtr<FJsonValue>>* Edges = nullptr;
		if (!Dependencies.TryGetArrayField(TEXT("parameter_read_dependencies"), Edges) || Edges->Num() > 4096) return false;
		for (const auto& Edge : *Edges)
		{
			const auto Dependency = Edge->AsObject();
			const FString Kind = Dependency->GetStringField(TEXT("writer_kind"));
			const FString Name = Dependency->GetStringField(TEXT("variable"));
			const FNiagaraVariable DependencyVariable(Variable.GetType(), FName(*Name));
			const auto Alias = VFXForgeNiagaraStackAudit::InspectTemporalAlias(DependencyVariable, History.Variables, History.OriginatingScriptUsage);
			if (Kind == TEXT("native_external_provider_dependency"))
			{
				const TSharedPtr<FJsonObject>* Proof = nullptr;
				if (!Dependency->TryGetObjectField(TEXT("external_source"), Proof) || !(*Proof)->GetBoolField(TEXT("read_source_resolved"))
					|| (*Proof)->GetStringField(TEXT("variable")) != Name || (*Proof)->GetStringField(TEXT("type")) != Variable.GetType().GetName()
					|| (*Proof)->GetStringField(TEXT("read_node_id")) != Dependency->GetStringField(TEXT("read_node_id"))
					|| (*Proof)->GetStringField(TEXT("read_pin_id")) != Dependency->GetStringField(TEXT("read_pin_id"))) return false;
				continue;
			}
			if (Kind == TEXT("native_input_dataset_dependency"))
			{
				const TSharedPtr<FJsonObject>* Proof = nullptr;
				if (!Dependency->TryGetObjectField(TEXT("dataset_source"), Proof) || !(*Proof)->GetBoolField(TEXT("read_source_resolved"))
					|| (*Proof)->GetStringField(TEXT("variable")) != Name || (*Proof)->GetStringField(TEXT("read_node_id")) != Dependency->GetStringField(TEXT("read_node_id"))
					|| (*Proof)->GetStringField(TEXT("read_pin_id")) != Dependency->GetStringField(TEXT("read_pin_id"))) return false;
				continue;
			}
			bool BindingSourceVerified = false;
			if (Kind == TEXT("native_binding_literal_dependency") || Kind == TEXT("native_binding_expression_dependency"))
			{
				const TSharedPtr<FJsonObject>* Binding = nullptr;
				const bool LiteralBinding = Kind == TEXT("native_binding_literal_dependency");
				if (Dependency->TryGetObjectField(LiteralBinding ? TEXT("binding_literal_source") : TEXT("binding_writer_source"), Binding))
				{
					const FString BoundName = (*Binding)->GetStringField(TEXT("resolved_binding_variable"));
					const FNiagaraVariable BoundVariable(Variable.GetType(), FName(*BoundName));
					const auto BoundAlias = VFXForgeNiagaraStackAudit::InspectTemporalAlias(BoundVariable, History.Variables, History.OriginatingScriptUsage);
					BindingSourceVerified = Name.StartsWith(TEXT("Local."))
						&& (BoundName.StartsWith(TEXT("Local.")) || BoundName.StartsWith(TEXT("Particles.")))
						&& BoundName != TEXT("Particles.ID") && BoundName != TEXT("Particles.UniqueID")
						&& BoundAlias->GetStringField(TEXT("limitation")) == TEXT("not_native_temporal_alias")
						&& (*Binding)->GetStringField(TEXT("resolved_binding_type")) == Variable.GetType().GetName()
						&& (*Binding)->GetBoolField(TEXT("binding_target_verified"))
						&& (*Binding)->GetBoolField(TEXT("binding_prior_writer_identity_verified"))
						&& (*Binding)->GetStringField(TEXT("prior_writer_node_id")) == Dependency->GetStringField(TEXT("writer_node_id"))
						&& (*Binding)->GetStringField(TEXT("prior_writer_pin_id")) == Dependency->GetStringField(TEXT("writer_pin_id"))
						&& (LiteralBinding ? (*Binding)->GetBoolField(TEXT("binding_prior_literal_write_verified"))
							: Dependency->GetBoolField(TEXT("binding_writer_dependencies_verified")));
				}
			}
			if (Alias->GetStringField(TEXT("limitation")) != TEXT("not_native_temporal_alias")
				|| Name == TEXT("Particles.ID") || Name == TEXT("Particles.UniqueID")
				|| !((Kind == TEXT("native_map_set_dependency") && (Name.StartsWith(TEXT("Local.")) || Name.StartsWith(TEXT("Particles."))))
					|| (Kind == TEXT("native_read_default_dependency") && Name.StartsWith(TEXT("Local."))) || BindingSourceVerified)) return false;
		}
		return true;
	};
	if (Value->GetBoolField(TEXT("value_default_verified")))
		Resolve(Literal.IsValid() ? TEXT("native_prior_literal_write") : TEXT("native_local_value_default"),
			TEXT("Nguồn của đúng lượt đọc đã khớp pin native và literal đúng kiểu; không mượn default của lượt đọc khác và không xác nhận thực thi runtime."));
	else if (SourceRead && Metadata->DefaultMode == ENiagaraDefaultMode::Binding)
	{
		const auto Binding = InspectBindingRead(History, *SourceRead, Source, Metadata, System, HasEmitterContext, MetadataIndex, false, ExternalReadUsage);
		Result->SetObjectField(TEXT("selected_binding"), Binding);
		FString TargetName; Binding->TryGetStringField(TEXT("resolved_binding_variable"), TargetName);
		const FNiagaraVariable Target(Variable.GetType(), FName(*TargetName));
		const auto TargetAlias = VFXForgeNiagaraStackAudit::InspectTemporalAlias(Target, History.Variables, History.OriginatingScriptUsage);
		const bool Ordinary = TargetAlias->GetStringField(TEXT("limitation")) == TEXT("not_native_temporal_alias")
			&& TargetName != TEXT("Particles.ID") && TargetName != TEXT("Particles.UniqueID");
		const bool PreviousTarget = TargetAlias->GetBoolField(TEXT("temporal_alias_mapping_verified"))
			&& TargetAlias->GetStringField(TEXT("alias_kind")) == TEXT("Previous")
			&& TargetAlias->GetStringField(TEXT("source_variable")) != TEXT("Particles.ID")
			&& TargetAlias->GetStringField(TEXT("source_variable")) != TEXT("Particles.UniqueID");
		const bool InitialTarget = TargetAlias->GetBoolField(TEXT("temporal_alias_mapping_verified"))
			&& TargetAlias->GetStringField(TEXT("alias_kind")) == TEXT("Initial")
			&& TargetAlias->GetStringField(TEXT("source_variable")) != TEXT("Particles.ID")
			&& TargetAlias->GetStringField(TEXT("source_variable")) != TEXT("Particles.UniqueID");
		if (Binding->GetBoolField(TEXT("binding_target_verified")) && Ordinary
			&& Binding->GetBoolField(TEXT("binding_prior_literal_write_verified"))
			&& (TargetName.StartsWith(TEXT("Local.")) || TargetName.StartsWith(TEXT("Particles."))))
			Resolve(TEXT("native_local_binding_prior_literal"), TEXT("Binding được chọn tại đúng lượt đọc; đích có writer literal đúng kiểu trên đường map phía trước. Không đọc default của đích thay cho writer."));
		else if (Binding->GetBoolField(TEXT("binding_target_verified")) && Ordinary
			&& Binding->GetBoolField(TEXT("binding_prior_writer_identity_verified"))
			&& Binding->GetBoolField(TEXT("binding_prior_source_dependencies_verified"))
			&& (TargetName.StartsWith(TEXT("Local.")) || TargetName.StartsWith(TEXT("Particles."))))
		{
			const TSharedPtr<FJsonObject>* Dependencies = nullptr;
			if (Binding->TryGetObjectField(TEXT("prior_writer_dependencies"), Dependencies) && ExpressionSourcesVerified(**Dependencies))
				Resolve(TEXT("native_local_binding_prior_expression"), TEXT("Binding được chọn tại đúng lượt đọc; writer đích trên map phía trước và từng nguồn trong biểu thức hỗ trợ đã được đối chiếu. Không tính giá trị biểu thức hoặc chứng nhận runtime."));
			else Result->SetStringField(TEXT("limitation"), TEXT("selected_binding_expression_dependency_source_precedence_unresolved"));
		}
		else if (Binding->GetBoolField(TEXT("binding_target_verified")) && Ordinary
			&& Binding->GetBoolField(TEXT("binding_source_declaration_verified")) && TargetName != TEXT("Engine.Emitter.SimulationPosition")
			&& (TargetName.StartsWith(TEXT("Engine.")) || TargetName.StartsWith(TEXT("User."))))
			Resolve(TEXT("native_local_binding_external_provider"), TEXT("Binding được chọn tại đúng lượt đọc; đích đã khớp provider native hoặc khai báo system đúng kiểu/ngữ cảnh."));
		else if (ResolveBindingDataSet && Binding->GetBoolField(TEXT("binding_target_verified")) && (Ordinary || PreviousTarget || InitialTarget)
			&& TargetName.StartsWith(TEXT("Particles.")) && Binding->GetBoolField(TEXT("binding_root_map_input_verified"))
			&& History.OriginatingScriptUsage == ENiagaraScriptUsage::ParticleUpdateScript)
		{
			const auto Storage = (*ResolveBindingDataSet)(Target);
			Result->SetObjectField(TEXT("binding_input_dataset"), Storage);
			Result->SetObjectField(TEXT("binding_target_alias"), TargetAlias);
			const TSharedPtr<FJsonObject>* Load = nullptr;
			if (Storage->GetBoolField(TEXT("compiled_storage_verified"))
				&& Storage->GetStringField(TEXT("stage_usage_id")) == History.UsageGuid.ToString()
				&& Storage->TryGetObjectField(TEXT("load_translation"), Load)
				&& (*Load)->GetBoolField(TEXT("translated_load_mapping_verified"))
				&& (*Load)->GetStringField(TEXT("source_variable")) == (PreviousTarget ? TargetAlias->GetStringField(TEXT("source_variable")) : TargetName))
			{
				if (InitialTarget)
				{
					const TSharedPtr<FJsonObject>* Spawn = nullptr;
					if (!Storage->TryGetObjectField(TEXT("binding_initial_spawn_source"), Spawn))
						Result->SetStringField(TEXT("limitation"), TEXT("binding_initial_spawn_source_unavailable"));
					else
					{
						ComposeInitialDataSetSource(Target, History.UsageGuid, TargetAlias, Storage, (*Spawn).ToSharedRef(), Result);
						if (Result->GetBoolField(TEXT("read_source_resolved")))
							Result->SetStringField(TEXT("source_kind"), TEXT("native_local_binding_initial_input_dataset"));
					}
				}
				else Resolve(PreviousTarget ? TEXT("native_local_binding_previous_input_dataset") : TEXT("native_local_binding_particle_input_dataset"),
					TEXT("Binding của lượt đọc Local đi tới input map gốc, không có writer đích trên đường map phía trước; đích được nạp từ dataset CPU hiện hành đúng emitter, usage và kiểu. Previous yêu cầu bản sao native sau load biến gốc. Không chứng nhận nguồn Spawn, giá trị frame trước hoặc runtime."));
			}
			else Result->SetStringField(TEXT("limitation"), TEXT("binding_current_typed_input_dataset_load_not_verified"));
		}
		else Result->SetStringField(TEXT("limitation"), TEXT("selected_binding_target_source_not_resolved"));
	}
	else if ((SourceRead && Metadata->DefaultMode == ENiagaraDefaultMode::Custom) || (Literal.IsValid() && !Source->LinkedTo.IsEmpty()))
	{
		TStrongObjectPtr<UNiagaraScriptVariable> ExpressionMode(NewObject<UNiagaraScriptVariable>(GetTransientPackage()));
		ExpressionMode->Variable = Variable; ExpressionMode->DefaultMode = ENiagaraDefaultMode::Custom;
		const auto Dependencies = InspectContextualExpression(History, SourceRead ? *SourceRead : Read, Variable, Source, ExpressionMode.Get(), MetadataIndex, {}, ResolveBindingDataSet, System, HasEmitterContext, ExternalReadUsage);
		Result->SetObjectField(TEXT("selected_dependencies"), Dependencies);
		const bool SourcesVerified = ExpressionSourcesVerified(*Dependencies);
		if (SourcesVerified)
			Resolve(Literal.IsValid() ? TEXT("native_prior_expression_write") : TEXT("native_local_custom_default"),
				TEXT("Nguồn được chọn và mọi dependency trong biểu thức hỗ trợ đã đối chiếu theo pin/đường gọi; không đánh giá biểu thức hoặc chạy HLSL."));
		else Result->SetStringField(TEXT("limitation"), TEXT("selected_expression_dependency_source_precedence_unresolved"));
	}
	else Result->SetStringField(TEXT("limitation"), TEXT("selected_source_value_or_linked_dependencies_not_verified"));
	return Result;
}

TSharedRef<FJsonObject> ReadCompiledEventContract(const UNiagaraSystem& System, const FGuid& ConsumerId, const FNiagaraEventScriptProperties& Event)
{
	auto Row = MakeShared<FJsonObject>(); Row->SetStringField(TEXT("classification"), TEXT("unknown"));
	Row->SetBoolField(TEXT("sender_dataset_verified"), false); Row->SetBoolField(TEXT("receiver_payload_schema_verified"), false);
	Row->SetBoolField(TEXT("runtime_event_delivery_verified"), false);
	if (System.HasOutstandingCompilationRequests(true))
	{ Row->SetStringField(TEXT("limitation"), TEXT("system_compilation_pending")); return Row; }
	const FGuid SourceId = Event.SourceEmitterID.IsValid() ? Event.SourceEmitterID : ConsumerId;
	int32 SourceIndex = INDEX_NONE, ConsumerIndex = INDEX_NONE;
	for (int32 Index = 0; Index < System.GetEmitterHandles().Num(); ++Index)
	{
		if (System.GetEmitterHandles()[Index].GetId() == SourceId) { if (SourceIndex != INDEX_NONE) return Row; SourceIndex = Index; }
		if (System.GetEmitterHandles()[Index].GetId() == ConsumerId) { if (ConsumerIndex != INDEX_NONE) return Row; ConsumerIndex = Index; }
	}
	if (SourceIndex == INDEX_NONE || ConsumerIndex == INDEX_NONE || !CurrentEmitterDataset(System, SourceIndex) || !CurrentEmitterDataset(System, ConsumerIndex))
	{ Row->SetStringField(TEXT("limitation"), TEXT("current_compiled_system_context_unavailable")); return Row; }
	const auto* SourceData = System.GetEmitterHandles()[SourceIndex].GetEmitterData();
	const auto* ConsumerData = System.GetEmitterHandles()[ConsumerIndex].GetEmitterData();
	if (!SourceData || !ConsumerData || SourceData->SimTarget != ENiagaraSimTarget::CPUSim || ConsumerData->SimTarget != ENiagaraSimTarget::CPUSim)
	{ Row->SetStringField(TEXT("limitation"), TEXT("gpu_event_contract_not_supported")); return Row; }
	TArray<TSharedPtr<FJsonValue>> Generators;
	for (const auto* Script : {SourceData->SpawnScriptProps.Script.Get(), SourceData->UpdateScriptProps.Script.Get()})
	{
		if (!Script || !Script->IsReadyToRun(ENiagaraSimTarget::CPUSim)) { Row->SetStringField(TEXT("limitation"), TEXT("cpu_sender_executable_unavailable")); return Row; }
		const auto& Datasets = Script->GetVMExecutableData().WriteDataSets;
		if (Datasets.Num() > 32) { Row->SetStringField(TEXT("limitation"), TEXT("event_dataset_budget_exceeded")); return Row; }
		for (const auto& Dataset : Datasets)
		{
			if (Dataset.ID.Type != ENiagaraDataSetType::Event || Dataset.ID.Name != Event.SourceEventName) continue;
			if (Dataset.Variables.Num() > 4096) { Row->SetStringField(TEXT("limitation"), TEXT("event_payload_budget_exceeded")); return Row; }
			auto Generator = MakeShared<FJsonObject>(); Generator->SetStringField(TEXT("script_path"), Script->GetPathName()); Generator->SetNumberField(TEXT("stage_usage"), static_cast<int32>(Script->GetUsage()));
			Generator->SetStringField(TEXT("dataset_name"), Dataset.ID.Name.ToString()); TArray<TSharedPtr<FJsonValue>> Fields;
			for (const auto& Variable : Dataset.Variables)
			{
				auto Field = MakeShared<FJsonObject>(); Field->SetStringField(TEXT("variable"), Variable.GetName().ToString()); Field->SetStringField(TEXT("type"), Variable.GetType().GetName()); Fields.Add(MakeShared<FJsonValueObject>(Field));
			}
			Generator->SetArrayField(TEXT("ordered_payload_fields"), Fields);
			Generator->SetObjectField(TEXT("compiled_write_registers"), VFXForgeNiagaraStackAudit::InspectEventRegisters(
				Script->GetVMExecutableData().LastHlslTranslation, Dataset.ID.Name.ToString(), Fields, false, &Dataset - Datasets.GetData() + 1));
			Generators.Add(MakeShared<FJsonValueObject>(Generator));
		}
	}
	Row->SetArrayField(TEXT("compiled_generators"), Generators);
	Row->SetBoolField(TEXT("sender_dataset_verified"), !Generators.IsEmpty());
	if (Generators.IsEmpty())
	{
		Row->SetStringField(TEXT("classification"), TEXT("proven_violation")); Row->SetStringField(TEXT("reason"), TEXT("Spawn/Update executable CPU hiện hành không ghi dataset sự kiện đã cấu hình.")); return Row;
	}
	if (Event.ExecutionMode == EScriptExecutionMode::SingleParticle)
	{
		Row->SetStringField(TEXT("classification"), TEXT("warning")); Row->SetStringField(TEXT("limitation"), TEXT("native_single_particle_event_execution_disabled_in_supported_engines")); return Row;
	}
	if (Event.Script && Event.Script->GetLatestSource() && Event.Script->IsReadyToRun(ENiagaraSimTarget::CPUSim) && Event.Script->AreScriptAndSourceSynchronized()
		&& !Event.Script->IsScriptCompilationPending(false) && !Event.Script->IsScriptCompilationPending(true))
	{
		const auto& Reads = Event.Script->GetVMExecutableData().ReadDataSets;
		if (Reads.Num() > 32) { Row->SetStringField(TEXT("limitation"), TEXT("event_receiver_dataset_budget_exceeded")); return Row; }
		TArray<TSharedPtr<FJsonValue>> Names; for (const auto& Dataset : Reads) Names.Add(MakeShared<FJsonValueString>(Dataset.Name.ToString()));
		Row->SetArrayField(TEXT("receiver_read_dataset_ids"), Names);
		// Native execution binds the selected source dataset at slot 1. A local read
		// dataset name need not equal SourceEventName; never infer schema from names.
	}
	int32 Group = 0, SourceGroup = INDEX_NONE, ConsumerGroup = INDEX_NONE; TSet<int32> Seen;
	const auto Order = System.GetEmitterExecutionOrder();
	if (Order.Num() > 32) { Row->SetStringField(TEXT("limitation"), TEXT("event_execution_order_budget_exceeded")); return Row; }
	for (const auto& Entry : Order)
	{
		const int32 Index = static_cast<int32>(Entry.EmitterIndex);
		if (!System.GetEmitterHandles().IsValidIndex(Index) || Seen.Contains(Index)) { Row->SetStringField(TEXT("limitation"), TEXT("event_execution_order_identity_ambiguous")); return Row; }
		Seen.Add(Index); Group += Entry.bStartNewOverlapGroup ? 1 : 0;
		if (Index == SourceIndex) SourceGroup = Group; if (Index == ConsumerIndex) ConsumerGroup = Group;
	}
	Row->SetNumberField(TEXT("source_overlap_group"), SourceGroup); Row->SetNumberField(TEXT("consumer_overlap_group"), ConsumerGroup);
	Row->SetStringField(TEXT("execution_relation"), SourceIndex == ConsumerIndex ? TEXT("self_emitter_separate_event_phase")
		: SourceGroup != INDEX_NONE && ConsumerGroup != INDEX_NONE && SourceGroup < ConsumerGroup ? TEXT("native_dependency_group_before_consumer") : TEXT("unknown_native_order_relation"));
	Row->SetStringField(TEXT("limitation"), TEXT("receiver_payload_layout_and_runtime_delivery_not_verified"));
	return Row;
}

// Precompile(System) needs the native container. Validate every graph node (including
// inactive branches and disconnected nodes) before native traversal, not just one output.
TSharedRef<FJsonObject> ReadSystemHistory(UNiagaraSystem& System)
{
	auto Receipt = MakeShared<FJsonObject>();
	Receipt->SetStringField(TEXT("status"), TEXT("unknown"));
	Receipt->SetBoolField(TEXT("complete_dataflow_certificate"), false);
	Receipt->SetStringField(TEXT("system_path"), System.GetPathName());
	FString Limitation;
	TSet<const UNiagaraGraph*> ActiveGraphs, SeenGraphs;
	TArray<TSharedPtr<FJsonValue>> UnsupportedNodes;
	TArray<TSharedPtr<FJsonValue>> StaticSelectors;
	bool StaticSelectorsVerified = true;
	TArray<TSharedPtr<FJsonValue>> CallReceipts;
	TArray<FString> CallPath;
	TArray<FString> CallNames;
	TMap<const UNiagaraGraph*, TMap<FString, FString>> RootCallReadIndices;
	TMap<const UNiagaraGraph*, TSet<const UNiagaraGraph*>> RootMetadataGraphs;
	const UNiagaraGraph* CurrentRoot = nullptr;
	int32 Visits = 0, Edges = 0, Calls = 0;
	TFunction<bool(const UNiagaraGraph*, int32)> CheckGraph;
	CheckGraph = [&](const UNiagaraGraph* Graph, int32 Depth)
	{
		if (!Graph || Depth > 64) { Limitation = TEXT("system_graph_missing_or_depth_exceeded"); return false; }
		if (ActiveGraphs.Contains(Graph)) { Limitation = TEXT("recursive_function_graph"); return false; }
		SeenGraphs.Add(Graph);
		RootMetadataGraphs.FindOrAdd(CurrentRoot).Add(Graph);
		if (SeenGraphs.Num() > 256 || !Graph->SubGraphs.IsEmpty()) { Limitation = TEXT("system_graph_budget_or_child_graph_unsupported"); return false; }
		ActiveGraphs.Add(Graph); ON_SCOPE_EXIT { ActiveGraphs.Remove(Graph); };
		TMap<const UEdGraphNode*, uint8> Colors;
		TFunction<bool(const UEdGraphNode*, int32)> CheckNode;
		CheckNode = [&](const UEdGraphNode* Node, int32 NodeDepth)
		{
			if (Node) { Receipt->SetStringField(TEXT("inspection_node_id"), Node->NodeGuid.ToString()); Receipt->SetStringField(TEXT("inspection_graph_path"), Node->GetGraph() ? Node->GetGraph()->GetPathName() : FString()); }
			if (!Node || Node->GetGraph() != Graph || NodeDepth > 128 || ++Visits > 32768) { Limitation = TEXT("system_node_identity_or_traversal_budget"); return false; }
			if (Colors.FindRef(Node) == 1) { Limitation = TEXT("graph_cycle"); return false; }
			if (Colors.FindRef(Node) == 2) return true;
			Colors.Add(Node, 1);
			if (Node->GetClass()->GetName() == TEXT("NiagaraNodeStaticSwitch"))
			{
				if (StaticSelectors.Num() >= 1024) { Limitation = TEXT("static_selector_report_budget_exceeded"); return false; }
				auto Selector = InspectLiteralStaticSelector(Node);
				TArray<TSharedPtr<FJsonValue>> Path; for (const FString& Id : CallPath) Path.Add(MakeShared<FJsonValueString>(Id));
				Selector->SetArrayField(TEXT("call_path_node_ids"), Path);
				StaticSelectorsVerified &= Selector->GetBoolField(TEXT("selector_verified"));
				StaticSelectors.Add(MakeShared<FJsonValueObject>(Selector));
			}
			if (Node->GetClass()->GetName().Contains(TEXT("CustomHlsl")))
			{
				// Native history tokenizes this text but does not compile/execute it. Bound
				// that work; retain an explicit semantic limitation at the exact node.
				const auto* TextProperty = FindFProperty<FStrProperty>(Node->GetClass(), TEXT("CustomHlsl"));
				if (!TextProperty || TextProperty->GetPropertyValue_InContainer(Node).Len() > 65536 || UnsupportedNodes.Num() >= 1024)
				{ Limitation = TEXT("custom_hlsl_text_or_report_budget_exceeded"); return false; }
				auto Unsupported = MakeShared<FJsonObject>(); Unsupported->SetStringField(TEXT("node_id"), Node->NodeGuid.ToString());
				Unsupported->SetStringField(TEXT("graph_path"), Graph->GetPathName()); Unsupported->SetStringField(TEXT("classification"), TEXT("unknown"));
				Unsupported->SetStringField(TEXT("reason"), TEXT("Custom HLSL chỉ được native đọc lịch sử; Forge chưa chứng nhận nội dung hoặc nguồn dữ liệu bên trong node này."));
				UnsupportedNodes.Add(MakeShared<FJsonValueObject>(Unsupported));
			}
			if (Node->GetClass()->GetName() == TEXT("NiagaraNodeEmitter"))
			{
				// The unexported getters are equivalent to these reflected UPROPERTY reads.
				const auto* Owner = FindFProperty<FObjectPropertyBase>(Node->GetClass(), TEXT("OwnerSystem"));
				const auto* IdProperty = FindFProperty<FStructProperty>(Node->GetClass(), TEXT("EmitterHandleId"));
				if (!Owner || Owner->GetObjectPropertyValue_InContainer(Node) != &System || !IdProperty || IdProperty->Struct != TBaseStructure<FGuid>::Get())
				{ Limitation = TEXT("emitter_node_owner_unresolved"); return false; }
				const FGuid Id = *IdProperty->ContainerPtrToValuePtr<FGuid>(Node);
				int32 Matches = 0; for (const auto& Handle : System.GetEmitterHandles()) Matches += Handle.GetId() == Id ? 1 : 0;
				if (Matches != 1) { Limitation = TEXT("emitter_node_handle_unresolved"); return false; }
			}
			for (const auto* Pin : Node->Pins)
			{
				if (!Pin) { Limitation = TEXT("invalid_pin"); return false; }
				if (Pin->Direction != EGPD_Input) continue;
				for (const auto* Link : Pin->LinkedTo)
				{
					if (++Edges > 65536 || !Link || Link->Direction != EGPD_Output || !CheckNode(Link->GetOwningNode(), NodeDepth + 1))
					{ if (Limitation.IsEmpty()) Limitation = TEXT("invalid_link_or_edge_budget"); return false; }
				}
			}
			if (const auto* Call = Cast<UNiagaraNodeFunctionCall>(Node))
			{
				if (++Calls > 1024) { Limitation = TEXT("system_call_context_budget_exceeded"); return false; }
				CallPath.Add(Call->NodeGuid.ToString()); CallNames.Add(Call->GetFunctionName());
				ON_SCOPE_EXIT { CallPath.Pop(); CallNames.Pop(); };
				auto CallReceipt = MakeShared<FJsonObject>(); TArray<TSharedPtr<FJsonValue>> Path;
				for (const FString& Id : CallPath) Path.Add(MakeShared<FJsonValueString>(Id));
				CallReceipt->SetArrayField(TEXT("call_path_node_ids"), Path); CallReceipt->SetStringField(TEXT("graph_path"), Graph->GetPathName());
				CallReceipt->SetStringField(TEXT("selected_script_version"), Call->SelectedScriptVersion.ToString()); CallReceipts.Add(MakeShared<FJsonValueObject>(CallReceipt));
				if (Call->FunctionScript)
				{
					const auto* Selected = SelectedCallGraph(Call); int32 UsageOutputs = 0;
					if (Selected) for (const UEdGraphNode* Candidate : Selected->Nodes)
						if (const auto* Output = Cast<UNiagaraNodeOutput>(Candidate)) UsageOutputs += Output->GetUsage() == Call->GetCalledUsage() ? 1 : 0;
					if (Selected && UsageOutputs != 1)
					{ Limitation = TEXT("selected_function_output_usage_missing_or_ambiguous"); return false; }
					if (!IndexCallReads(SelectedCallGraph(Call), FString::Join(CallNames, TEXT(".")), TEXT("/") + FString::Join(CallPath, TEXT("/")) + TEXT("/"), RootCallReadIndices.FindOrAdd(CurrentRoot)))
					{ Limitation = TEXT("call_read_identity_index_budget_or_graph_unavailable"); return false; }
					if (!CheckGraph(SelectedCallGraph(Call), Depth + 1)) return false;
				}
				else if (!Call->Signature.IsValid()) { Limitation = TEXT("native_function_signature_unavailable"); return false; }
			}
			Colors[Node] = 2; return true;
		};
		for (const UEdGraphNode* Node : Graph->Nodes) if (!CheckNode(Node, 0)) return false;
		return true;
	};
	TArray<UNiagaraScript*> Scripts = {System.GetSystemSpawnScript(), System.GetSystemUpdateScript()};
	if (System.GetEmitterHandles().Num() > 32 || !Scripts[0] || !Scripts[1] || Scripts[0]->GetLatestSource() != Scripts[1]->GetLatestSource())
	{ Receipt->SetStringField(TEXT("limitation"), TEXT("system_script_identity_or_emitter_budget")); return Receipt; }
	for (const auto& Handle : System.GetEmitterHandles())
	{
		const auto* Data = Handle.GetEmitterData();
		if (!Data) { Receipt->SetStringField(TEXT("limitation"), TEXT("emitter_version_unavailable")); return Receipt; }
		TArray<UNiagaraScript*> EmitterScripts; Data->GetScripts(EmitterScripts, false, false); Scripts.Append(EmitterScripts);
	}
	TSet<const UNiagaraGraph*> RootGraphs;
	for (auto* Script : Scripts)
	{
		if (!Script || Scripts.Num() > 256) { Receipt->SetStringField(TEXT("limitation"), TEXT("script_identity_or_budget")); return Receipt; }
		const auto* Graph = VFXForgeNiagaraStackAccess::GetGraphForSource(Script->GetLatestSource());
		if (!RootGraphs.Contains(Graph))
		{
			RootGraphs.Add(Graph);
			CurrentRoot = Graph;
			if (!CheckGraph(Graph, 0)) { Receipt->SetStringField(TEXT("limitation"), Limitation); return Receipt; }
		}
	}
	Receipt->SetBoolField(TEXT("preflight_passed"), true);
	TMap<FString, FString> UniqueCallReadIndex;
	for (const auto& RootIndex : RootCallReadIndices)
		for (const auto& Pair : RootIndex.Value)
		{
			if (UniqueCallReadIndex.Num() >= 32768) { Receipt->SetStringField(TEXT("limitation"), TEXT("global_call_read_identity_index_budget_exceeded")); return Receipt; }
			if (auto* Existing = UniqueCallReadIndex.Find(Pair.Key)) { if (*Existing != Pair.Value) Existing->Empty(); }
			else UniqueCallReadIndex.Add(Pair.Key, Pair.Value);
		}
	Receipt->SetArrayField(TEXT("unsupported_node_semantics"), UnsupportedNodes);
	Receipt->SetArrayField(TEXT("static_selector_checks"), StaticSelectors);
	Receipt->SetBoolField(TEXT("static_selector_context_verified"), StaticSelectorsVerified);
	Receipt->SetArrayField(TEXT("function_call_contexts"), CallReceipts);
	Receipt->SetNumberField(TEXT("expanded_visits"), Visits); Receipt->SetNumberField(TEXT("call_context_count"), Calls);
	Receipt->SetNumberField(TEXT("graph_count"), SeenGraphs.Num());
	TMap<FString, const UNiagaraScriptVariable*> MetadataIndex;
	if (!IndexReadMetadata(SeenGraphs, MetadataIndex)) { Receipt->SetStringField(TEXT("limitation"), TEXT("source_metadata_pin_budget_exceeded")); return Receipt; }
	TMap<const UNiagaraGraph*, TMap<FString, const UNiagaraScriptVariable*>> RootMetadataIndices;
	int32 ScopedMetadataEntries = 0;
	for (const auto& Root : RootMetadataGraphs)
	{
		auto& Index = RootMetadataIndices.FindOrAdd(Root.Key);
		if (!IndexReadMetadata(Root.Value, Index) || (ScopedMetadataEntries += Index.Num()) > 131072)
		{ Receipt->SetStringField(TEXT("limitation"), TEXT("scoped_source_metadata_pin_budget_exceeded")); return Receipt; }
	}
	TStrongObjectPtr<UNiagaraSystem> Copy(DuplicateObject<UNiagaraSystem>(&System, GetTransientPackage()));
	if (!Copy.IsValid()) { Receipt->SetStringField(TEXT("limitation"), TEXT("system_copy_failed")); return Receipt; }
	Copy->ClearFlags(RF_Public | RF_Standalone); Copy->SetFlags(RF_Transient);
	// All stage scripts must belong to the copy before native RI parameter preparation.
	TArray<UNiagaraScript*> CopyScripts = {Copy->GetSystemSpawnScript(), Copy->GetSystemUpdateScript()};
	for (const auto& Handle : Copy->GetEmitterHandles())
	{
		const auto* Data = Handle.GetEmitterData();
		if (!Data) { Receipt->SetStringField(TEXT("limitation"), TEXT("copied_emitter_version_unavailable")); return Receipt; }
		TArray<UNiagaraScript*> EmitterScripts; Data->GetScripts(EmitterScripts, false, false); CopyScripts.Append(EmitterScripts);
	}
	for (const auto* Script : CopyScripts)
		if (!Script || !Script->IsIn(Copy.Get()) || !Script->GetLatestSource() || !Script->GetLatestSource()->IsIn(Copy.Get()))
		{ Receipt->SetStringField(TEXT("limitation"), TEXT("system_copy_isolation_not_verified")); return Receipt; }
	// UObject duplication can omit root graph metadata. Rebuild it ONLY on the
	// owned isolated graph before native precompile, from the exact source graph.
	// Without this, native histories silently treat Binding/Custom as absent.
	if (Scripts.Num() != CopyScripts.Num())
	{ Receipt->SetStringField(TEXT("limitation"), TEXT("isolated_metadata_script_count_mismatch")); return Receipt; }
	TMap<UNiagaraGraph*, const UNiagaraGraph*> MetadataOwners; int32 CopiedMetadata = 0;
	for (int32 At = 0; At < Scripts.Num(); ++At)
	{
		const auto* OriginalGraph = VFXForgeNiagaraStackAccess::GetGraphForSource(Scripts[At]->GetLatestSource());
		auto* IsolatedGraph = VFXForgeNiagaraStackAccess::GetGraphForSource(CopyScripts[At]->GetLatestSource());
		if (!OriginalGraph || !IsolatedGraph || OriginalGraph == IsolatedGraph || !IsolatedGraph->IsIn(Copy.Get())
			|| Scripts[At]->GetUsage() != CopyScripts[At]->GetUsage() || Scripts[At]->GetUsageId() != CopyScripts[At]->GetUsageId()
			|| OriginalGraph->GetChangeID() != IsolatedGraph->GetChangeID() || OriginalGraph->Nodes.Num() != IsolatedGraph->Nodes.Num())
		{ Receipt->SetStringField(TEXT("limitation"), TEXT("isolated_metadata_graph_identity_mismatch")); return Receipt; }
		if (const auto* Existing = MetadataOwners.Find(IsolatedGraph))
		{ if (*Existing != OriginalGraph) { Receipt->SetStringField(TEXT("limitation"), TEXT("isolated_metadata_graph_owner_ambiguous")); return Receipt; } continue; }
		MetadataOwners.Add(IsolatedGraph, OriginalGraph);
		const auto& SourceMetadata = OriginalGraph->GetAllMetaData();
		if (SourceMetadata.Num() > 4096 || (CopiedMetadata += SourceMetadata.Num()) > 131072)
		{ Receipt->SetStringField(TEXT("limitation"), TEXT("isolated_metadata_copy_budget_exceeded")); return Receipt; }
		auto& Destination = IsolatedGraph->GetAllMetaData(); Destination.Empty();
		for (const auto& Pair : SourceMetadata)
		{
			if (!Pair.Value || Pair.Value->Variable.GetName() != Pair.Key.GetName() || Pair.Value->Variable.GetType() != Pair.Key.GetType())
			{ Receipt->SetStringField(TEXT("limitation"), TEXT("isolated_metadata_source_entry_invalid")); return Receipt; }
			auto* Value = DuplicateObject<UNiagaraScriptVariable>(Pair.Value.Get(), IsolatedGraph);
			if (!Value || !Value->IsIn(IsolatedGraph) || Value == Pair.Value.Get() || Value->DefaultMode != Pair.Value->DefaultMode
				|| Value->DefaultBinding.GetName() != Pair.Value->DefaultBinding.GetName())
			{ Receipt->SetStringField(TEXT("limitation"), TEXT("isolated_metadata_entry_copy_failed")); return Receipt; }
			Value->ClearFlags(RF_Public | RF_Standalone); Value->SetFlags(RF_Transient); Destination.Add(Pair.Key, Value);
		}
	}
	Receipt->SetNumberField(TEXT("isolated_metadata_entries_preserved"), CopiedMetadata);
	TArray<TSharedPtr<FJsonValue>> CopyMetadata;
	for (int32 At = 0; At < System.GetEmitterHandles().Num(); ++At)
	{
		const auto* Original = System.GetEmitterHandles()[At].GetEmitterData(); const auto* Duplicated = Copy->GetEmitterHandles()[At].GetEmitterData();
		const auto* OriginalGraph = VFXForgeNiagaraStackAccess::GetGraphForSource(Original->GraphSource);
		const auto* DuplicatedGraph = VFXForgeNiagaraStackAccess::GetGraphForSource(Duplicated->GraphSource);
		auto Item = MakeShared<FJsonObject>(); Item->SetStringField(TEXT("emitter_handle_id"), System.GetEmitterHandles()[At].GetId().ToString());
		Item->SetNumberField(TEXT("original_graph_metadata_count"), OriginalGraph ? OriginalGraph->GetAllMetaData().Num() : -1);
		Item->SetNumberField(TEXT("isolated_graph_metadata_count"), DuplicatedGraph ? DuplicatedGraph->GetAllMetaData().Num() : -1);
		Item->SetBoolField(TEXT("original_update_source_matches_graph_source"), Original->UpdateScriptProps.Script && Original->UpdateScriptProps.Script->GetLatestSource() == Original->GraphSource);
		Item->SetBoolField(TEXT("isolated_update_source_matches_graph_source"), Duplicated->UpdateScriptProps.Script && Duplicated->UpdateScriptProps.Script->GetLatestSource() == Duplicated->GraphSource);
		CopyMetadata.Add(MakeShared<FJsonValueObject>(Item));
	}
	Receipt->SetArrayField(TEXT("isolated_copy_metadata_observations"), CopyMetadata);
	TStrongObjectPtr<UNiagaraPrecompileContainer> Container(NewObject<UNiagaraPrecompileContainer>(GetTransientPackage()));
	Container->System = Copy.Get();
	INiagaraModule& Module = FModuleManager::LoadModuleChecked<INiagaraModule>(TEXT("Niagara"));
	auto Request = Module.Precompile(Container.Get(), FGuid());
	if (!Request.IsValid() || Request->GetDependentRequestCount() != Copy->GetEmitterHandles().Num())
	{ Receipt->SetStringField(TEXT("limitation"), TEXT("native_system_precompile_unavailable")); return Receipt; }
	// These are native resolver observations, not proof that every conditional branch
	// has a unique outcome. Retain multiple-write ambiguity instead of hiding it.
	TArray<TSharedPtr<FJsonValue>> BranchContexts;
	auto DescribeConstants = [&](const FNiagaraCompileRequestData& Context, const FString& Id)
	{
		if (Context.PinToConstantValues.Num() > 4096 || Context.StaticVariablesWithMultipleWrites.Num() > 4096) return false;
		auto Entry = MakeShared<FJsonObject>(); Entry->SetStringField(TEXT("emitter_handle_id"), Id);
		TArray<TSharedPtr<FJsonValue>> Constants, Ambiguous;
		for (const auto& Pair : Context.PinToConstantValues)
		{
			auto Value = MakeShared<FJsonObject>(); Value->SetStringField(TEXT("traversal_path"), Pair.Key.ToString(true)); Value->SetStringField(TEXT("native_resolved_value"), Pair.Value);
			Constants.Add(MakeShared<FJsonValueObject>(Value));
		}
		for (const auto& Variable : Context.StaticVariablesWithMultipleWrites)
		{
			auto Value = MakeShared<FJsonObject>(); Value->SetStringField(TEXT("variable"), Variable.GetName().ToString()); Value->SetStringField(TEXT("type"), Variable.GetType().GetName()); Value->SetStringField(TEXT("classification"), TEXT("unknown"));
			Value->SetStringField(TEXT("reason"), TEXT("Native ghi nhận nhiều nguồn ghi cho biến static; không chứng nhận nhánh đã xác định duy nhất.")); Ambiguous.Add(MakeShared<FJsonValueObject>(Value));
		}
		Entry->SetArrayField(TEXT("resolved_pin_constants"), Constants); Entry->SetArrayField(TEXT("ambiguous_static_variables"), Ambiguous);
		BranchContexts.Add(MakeShared<FJsonValueObject>(Entry)); return true;
	};
	const auto* NativeRequest = static_cast<const FNiagaraCompileRequestData*>(Request.Get());
	if (!DescribeConstants(*NativeRequest, FString())) { Receipt->SetStringField(TEXT("limitation"), TEXT("static_context_budget_exceeded")); return Receipt; }
	for (int32 Index = 0; Index < NativeRequest->EmitterData.Num(); ++Index)
		if (!NativeRequest->EmitterData[Index].IsValid() || !DescribeConstants(*NativeRequest->EmitterData[Index], System.GetEmitterHandles()[Index].GetId().ToString()))
		{ Receipt->SetStringField(TEXT("limitation"), TEXT("static_context_identity_or_budget")); return Receipt; }
	Receipt->SetArrayField(TEXT("native_branch_contexts"), BranchContexts);
	auto Duplicate = Module.PrecompileDuplicate(Request.Get(), Copy.Get(), nullptr, Copy->GetSystemSpawnScript(), FGuid());
	if (!Duplicate.IsValid()) { Receipt->SetStringField(TEXT("limitation"), TEXT("native_system_duplicate_unavailable")); return Receipt; }
	ON_SCOPE_EXIT { Duplicate->ReleaseCompilationCopies(); };
	const auto* Native = static_cast<const FNiagaraCompileRequestDuplicateData*>(Duplicate.Get());
	TMap<const UNiagaraGraph*, TMap<FString, FString>> CompilationCallReadIndices;
	TMap<FString, FString> UniqueCompilationCallReadIndex;
	TSet<const UNiagaraGraph*> CompilationRoots;
	TSet<FString> SourceCallPaths;
	SourceCallPaths.Add(TEXT("/"));
	for (const auto& Value : CallReceipts)
	{
		FString Path = TEXT("/");
		for (const auto& Id : Value->AsObject()->GetArrayField(TEXT("call_path_node_ids"))) Path += Id->AsString() + TEXT("/");
		SourceCallPaths.Add(Path);
	}
	auto IndexContextCopy = [&](const FNiagaraCompileRequestDuplicateData& Context, const UNiagaraGraph* Original)
	{
		auto& Index = CompilationCallReadIndices.FindOrAdd(Original);
		if (!IndexCompilationCallReads(Original, Context.NodeGraphDeepCopy.Get(), Index)) return false;
		CompilationRoots.Add(Context.NodeGraphDeepCopy.Get());
		for (const auto& Pair : Index)
		{
			if (UniqueCompilationCallReadIndex.Num() >= 32768) return false;
			if (auto* Existing = UniqueCompilationCallReadIndex.Find(Pair.Key)) { if (*Existing != Pair.Value) Existing->Empty(); }
			else UniqueCompilationCallReadIndex.Add(Pair.Key, Pair.Value);
		}
		return true;
	};
	auto IndexAllContextCopies = [&](const FNiagaraCompileRequestDuplicateData& Root, bool IncludeSystemRoot)
	{
		CompilationCallReadIndices.Reset(); UniqueCompilationCallReadIndex.Reset(); CompilationRoots.Reset();
		if (IncludeSystemRoot && !IndexContextCopy(Root, VFXForgeNiagaraStackAccess::GetGraphForSource(System.GetSystemSpawnScript()->GetLatestSource()))) return false;
		for (int32 Index = 0; Index < Root.EmitterData.Num(); ++Index)
			if (!Root.EmitterData[Index].IsValid() || !System.GetEmitterHandles().IsValidIndex(Index)
				|| !IndexContextCopy(*Root.EmitterData[Index], VFXForgeNiagaraStackAccess::GetGraphForSource(System.GetEmitterHandles()[Index].GetEmitterData()->GraphSource))) return false;
		return true;
	};
	if (!IndexAllContextCopies(*Native, true))
	{ Receipt->SetStringField(TEXT("limitation"), TEXT("compilation_call_identity_unresolved")); return Receipt; }
	// NiagaraNodeEmitter imports child reads using ResolveAliases, but does not
	// append child MapNodeVisitations. Recover only the exact copied read sequence
	// (including previous writer) and typed native alias mapping from one child.
	struct FImportedReadContext
	{
		FString Path;
		int32 EmitterIndex = INDEX_NONE;
		ENiagaraScriptUsage Usage = ENiagaraScriptUsage::Function;
		FGuid UsageId;
		const FNiagaraParameterMapHistory* History = nullptr;
		FString Limitation;
		bool NativeSequenceVerified = false;
	};
	auto ImportedReadPath = [&](const FNiagaraParameterMapHistory& Parent, int32 VariableIndex,
		const FNiagaraParameterMapHistory::FReadHistory& Read, FImportedReadContext& Origin)
	{
		TArray<const FNiagaraParameterMapHistory::FReadHistory*> ParentGroup;
		int32 Occurrence = INDEX_NONE;
		for (const auto& Other : Parent.PerVariableReadHistory[VariableIndex])
			if (Other.ReadPin == Read.ReadPin)
			{ if (&Other == &Read) Occurrence = ParentGroup.Num(); ParentGroup.Add(&Other); }
		if (Occurrence == INDEX_NONE) return false;
		int32 Matches = 0, Work = 0;
		for (int32 EmitterIndex = 0; EmitterIndex < Native->EmitterData.Num(); ++EmitterIndex)
		{
			const auto& Emitter = Native->EmitterData[EmitterIndex];
			if (Emitter.IsValid())
				for (const auto& Child : Emitter->GetPrecomputedHistories())
				{
					FNiagaraAliasContext Alias(Child.OriginatingScriptUsage); Alias.ChangeEmitterToEmitterName(Emitter->EmitterUniqueName);
					for (int32 Index = 0; Index < Child.Variables.Num(); ++Index)
					{
						if (++Work > 32768) { Origin.Limitation = TEXT("imported_read_context_budget_exceeded"); return false; }
						if (!Child.PerVariableReadHistory.IsValidIndex(Index)
							|| FNiagaraUtilities::ResolveAliases(Child.Variables[Index], Alias) != Parent.Variables[VariableIndex]) continue;
						TArray<const FNiagaraParameterMapHistory::FReadHistory*> Group;
						for (const auto& Other : Child.PerVariableReadHistory[Index])
							{ if (++Work > 32768) { Origin.Limitation = TEXT("imported_read_context_budget_exceeded"); return false; } if (Other.ReadPin == Read.ReadPin) Group.Add(&Other); }
						if (Group.Num() != ParentGroup.Num()) continue;
						bool Exact = true;
						for (int32 At = 0; At < Group.Num(); ++At) Exact &= Group[At]->PreviousWritePin == ParentGroup[At]->PreviousWritePin;
						if (!Exact) continue;
						const auto Paths = IndexVisitedReadPaths(Child, CompilationRoots, SourceCallPaths);
						if (const auto* Candidate = Paths.Find(Group[Occurrence]))
						{
							++Matches; Origin.Path = *Candidate; Origin.EmitterIndex = EmitterIndex;
							Origin.Usage = Child.OriginatingScriptUsage; Origin.UsageId = Child.UsageGuid;
							Origin.History = &Child;
						}
					}
				}
		}
		if (Matches > 1) Origin.Limitation = TEXT("imported_read_context_ambiguous");
		if (Matches == 1 && (!System.GetEmitterHandles().IsValidIndex(Origin.EmitterIndex)
			|| !System.GetEmitterHandles()[Origin.EmitterIndex].GetEmitterData()
			|| !Native->EmitterData[Origin.EmitterIndex]->EmitterUniqueName.Equals(
				System.GetEmitterHandles()[Origin.EmitterIndex].GetUniqueInstanceName(), ESearchCase::CaseSensitive)))
		{ Origin.Limitation = TEXT("imported_read_emitter_identity_mismatch"); return false; }
		Origin.NativeSequenceVerified = Matches == 1;
		return Matches == 1;
	};
	// Shared function copies make a pin/root lookup ambiguous across emitters.
	// NiagaraNodeEmitter appends child reads in visitation and native usage order.
	// Recover an occurrence only when the COMPLETE grouped sequence, including
	// every previous writer and typed emitter alias, agrees with that append.
	auto ImportedOrderedOrigin = [&](const FNiagaraParameterMapHistory& Parent, int32 VariableIndex,
		const FNiagaraParameterMapHistory::FReadHistory& Read, FImportedReadContext& Origin)
	{
		TArray<const FNiagaraParameterMapHistory::FReadHistory*> ParentGroup;
		int32 Occurrence = INDEX_NONE;
		for (const auto& Other : Parent.PerVariableReadHistory[VariableIndex]) if (Other.ReadPin == Read.ReadPin)
		{ if (&Other == &Read) Occurrence = ParentGroup.Num(); ParentGroup.Add(&Other); }
		if (Occurrence == INDEX_NONE || Parent.MapNodeVisitations.Num() > 32768) return false;
		struct FChildOccurrence { const FNiagaraParameterMapHistory* History; const FNiagaraParameterMapHistory::FReadHistory* Read; int32 EmitterIndex; };
		TArray<FChildOccurrence> Children;
		const ENiagaraScriptUsage UsageOrder[] = { ENiagaraScriptUsage::EmitterSpawnScript, ENiagaraScriptUsage::EmitterUpdateScript,
			ENiagaraScriptUsage::ParticleSpawnScript, ENiagaraScriptUsage::ParticleSpawnScriptInterpolated, ENiagaraScriptUsage::ParticleUpdateScript,
			ENiagaraScriptUsage::ParticleEventScript, ENiagaraScriptUsage::ParticleSimulationStageScript };
		int32 Work = 0;
		for (const UEdGraphNode* Node : Parent.MapNodeVisitations)
		{
			if (!Node || Node->GetClass()->GetName() != TEXT("NiagaraNodeEmitter")) continue;
			const auto* IdProperty = FindFProperty<FStructProperty>(Node->GetClass(), TEXT("EmitterHandleId"));
			if (!IdProperty || IdProperty->Struct != TBaseStructure<FGuid>::Get()) return false;
			const FGuid Id = *IdProperty->ContainerPtrToValuePtr<FGuid>(Node);
			int32 EmitterIndex = INDEX_NONE, Matches = 0;
			for (int32 Index = 0; Index < System.GetEmitterHandles().Num(); ++Index)
				if (System.GetEmitterHandles()[Index].GetId() == Id) { EmitterIndex = Index; ++Matches; }
			if (Matches != 1 || !Native->EmitterData.IsValidIndex(EmitterIndex) || !Native->EmitterData[EmitterIndex].IsValid()) return false;
			const auto& Emitter = Native->EmitterData[EmitterIndex];
			if (!Emitter->EmitterUniqueName.Equals(System.GetEmitterHandles()[EmitterIndex].GetUniqueInstanceName(), ESearchCase::CaseSensitive)) return false;
			for (const auto Usage : UsageOrder) for (const auto& Child : Emitter->GetPrecomputedHistories())
			{
				if (Child.OriginatingScriptUsage != Usage) continue;
				FNiagaraAliasContext Alias(Usage); Alias.ChangeEmitterToEmitterName(Emitter->EmitterUniqueName);
				for (int32 Index = 0; Index < Child.Variables.Num(); ++Index)
				{
					if (++Work > 32768) { Origin.Limitation = TEXT("imported_ordered_sequence_budget_exceeded"); return false; }
					if (!Child.PerVariableReadHistory.IsValidIndex(Index)
						|| FNiagaraUtilities::ResolveAliases(Child.Variables[Index], Alias) != Parent.Variables[VariableIndex]) continue;
					for (const auto& Other : Child.PerVariableReadHistory[Index])
					{
						if (++Work > 32768) { Origin.Limitation = TEXT("imported_ordered_sequence_budget_exceeded"); return false; }
						if (Other.ReadPin == Read.ReadPin) Children.Add({ &Child, &Other, EmitterIndex });
					}
				}
			}
		}
		if (Children.Num() != ParentGroup.Num()) return false;
		for (int32 Index = 0; Index < Children.Num(); ++Index)
			if (!(Children[Index].Read->PreviousWritePin == ParentGroup[Index]->PreviousWritePin)) return false;
		const auto& Selected = Children[Occurrence];
		const auto Paths = IndexVisitedReadPaths(*Selected.History, CompilationRoots, SourceCallPaths);
		const auto* Path = Paths.Find(Selected.Read); if (!Path) return false;
		Origin.Path = *Path; Origin.EmitterIndex = Selected.EmitterIndex;
		Origin.Usage = Selected.History->OriginatingScriptUsage; Origin.UsageId = Selected.History->UsageGuid;
		Origin.History = Selected.History;
		Origin.NativeSequenceVerified = true;
		return true;
	};
	TArray<TSharedPtr<FJsonValue>> Contexts;
	int32 ReadCount = 0, BranchProofWork = 0, StaticSourceWork = 0;
	TMap<FString, TSharedPtr<FJsonObject>> BranchProofCache;
	TMap<const UNiagaraGraph*, TMap<const UEdGraphNode*, int32>> BranchUsageCache;
	TMap<const UNiagaraGraph*, TSharedPtr<TSet<FName>>> BranchReferenceCache;
	TMap<FString, int32> SelectorEvidenceIndex;
	TArray<TSharedPtr<FJsonValue>> SelectorEvidence;
	int32 TemporalSourceWork = 0;
	auto Append = [&](const FNiagaraCompileRequestDuplicateData& Context, const FString& EmitterId)
	{
		auto Entry = MakeShared<FJsonObject>(); Entry->SetStringField(TEXT("emitter_handle_id"), EmitterId);
		// Function aliases can be identical in different emitter graphs. Keep
		// native emitter identity before resolving a leaf GUID to its call path.
		const UNiagaraGraph* ContextRoot = VFXForgeNiagaraStackAccess::GetGraphForSource(System.GetSystemSpawnScript()->GetLatestSource());
		const FVersionedNiagaraEmitterData* BranchEmitter = nullptr;
		if (!EmitterId.IsEmpty())
		{
			ContextRoot = nullptr;
			for (const auto& Handle : System.GetEmitterHandles())
				if (Handle.GetId().ToString() == EmitterId && Handle.GetEmitterData())
					{ BranchEmitter = Handle.GetEmitterData(); ContextRoot = VFXForgeNiagaraStackAccess::GetGraphForSource(BranchEmitter->GraphSource); }
		}
		const TMap<FString, FString> EmptyCallReadIndex;
		const auto* ScopedIndex = CompilationCallReadIndices.Find(ContextRoot);
		const auto& CallReadIndex = ScopedIndex ? *ScopedIndex : EmptyCallReadIndex;
		// Node/pin GUIDs can be retained when an emitter graph is duplicated.
		// A sibling emitter is not ambiguity inside this emitter's native context.
		// Keep ambiguity within the selected root/functions; do not choose one of
		// the global GUID matches or change the metadata identity contract.
		const auto* ScopedMetadata = RootMetadataIndices.Find(ContextRoot);
		const auto& ContextMetadataIndex = !EmitterId.IsEmpty() && ScopedMetadata ? *ScopedMetadata : MetadataIndex;
		TMap<FString, TSharedPtr<FJsonObject>> SpawnSourceCache;
		TMap<FString, TSharedPtr<FJsonObject>> PrimaryStorageCache;
		auto SpawnSource = [&](const FNiagaraVariable& Variable, const FGuid& UsageId)
		{
			const FString Key = Variable.GetName().ToString() + TEXT(":") + Variable.GetType().GetName() + TEXT(":") + UsageId.ToString();
			if (const auto* Cached = SpawnSourceCache.Find(Key)) return Cached->ToSharedRef();
			TSharedPtr<FJsonObject> Proof = MakeShared<FJsonObject>(); SpawnSourceCache.Add(Key, Proof);
			Proof->SetBoolField(TEXT("spawn_final_literal_writer_verified"), false);
			Proof->SetBoolField(TEXT("spawn_final_expression_writer_verified"), false);
			Proof->SetBoolField(TEXT("runtime_value_verified"), false);
			Proof->SetBoolField(TEXT("whole_source_chain_verified"), false);
			Proof->SetStringField(TEXT("classification"), TEXT("unknown"));
			Proof->SetStringField(TEXT("emitter_handle_id"), EmitterId);
			Proof->SetStringField(TEXT("variable"), Variable.GetName().ToString());
			Proof->SetStringField(TEXT("limitation"), TEXT("spawn_history_final_writer_or_branch_unresolved"));
			const auto* SpawnScript = BranchEmitter ? BranchEmitter->SpawnScriptProps.Script.Get() : nullptr;
			if (!SpawnScript) { Proof->SetStringField(TEXT("limitation"), TEXT("native_spawn_script_identity_unavailable")); return Proof.ToSharedRef(); }
			Proof->SetStringField(TEXT("read_usage_id"), UsageId.ToString());
			Proof->SetStringField(TEXT("expected_spawn_usage_id"), SpawnScript->GetUsageId().ToString());
			const FNiagaraParameterMapHistory* SpawnHistory = nullptr; int32 Histories = 0;
			for (const auto& Candidate : Context.GetPrecomputedHistories())
			{
				if (++TemporalSourceWork > 262144) { Proof->SetStringField(TEXT("limitation"), TEXT("temporal_spawn_source_budget_exceeded")); return Proof.ToSharedRef(); }
				if (UNiagaraScript::IsEquivalentUsage(Candidate.OriginatingScriptUsage, SpawnScript->GetUsage()) && Candidate.UsageGuid == SpawnScript->GetUsageId())
				{ SpawnHistory = &Candidate; ++Histories; }
			}
			Proof->SetNumberField(TEXT("spawn_history_matches"), Histories);
			if (Histories != 1 || !SpawnHistory || EmitterId.IsEmpty() || !BranchEmitter || !ContextRoot)
			{ Proof->SetStringField(TEXT("limitation"), TEXT("native_spawn_history_missing_ambiguous_or_emitter_context_unavailable")); return Proof.ToSharedRef(); }
			int32 VariableIndex = INDEX_NONE, Matches = 0;
			for (int32 Index = 0; Index < SpawnHistory->Variables.Num(); ++Index)
			{
				if (++TemporalSourceWork > 262144) { Proof->SetStringField(TEXT("limitation"), TEXT("temporal_spawn_source_budget_exceeded")); return Proof.ToSharedRef(); }
				if (SpawnHistory->Variables[Index] == Variable) { VariableIndex = Index; ++Matches; }
			}
			Proof->SetNumberField(TEXT("source_variable_matches"), Matches);
			if (Matches != 1 || !SpawnHistory->PerVariableWriteHistory.IsValidIndex(VariableIndex))
			{ Proof->SetStringField(TEXT("limitation"), TEXT("spawn_source_variable_missing_ambiguous_or_write_history_unavailable")); return Proof.ToSharedRef(); }
			const auto& Writes = SpawnHistory->PerVariableWriteHistory[VariableIndex];
			if (Writes.IsEmpty() || Writes.Num() > 4096)
			{ Proof->SetStringField(TEXT("limitation"), TEXT("spawn_source_writes_missing_or_budget_exceeded")); return Proof.ToSharedRef(); }
			const auto* Writer = Writes.Last().Pin;
			FString WriterPath;
			if (!Writer || Writer->Direction != EGPD_Input || Writer->PinName != Variable.GetName()
				|| !Writer->GetOwningNode() || Writer->GetOwningNode()->GetClass()->GetFName() != TEXT("NiagaraNodeParameterMapSet")
				|| Writer->GetOwningNode()->GetDesiredEnabledState() != ENodeEnabledState::Enabled
				|| !ResolveVisitedWritePath(*SpawnHistory, VariableIndex, Writes.Num() - 1, CompilationRoots, SourceCallPaths, WriterPath, TemporalSourceWork))
			{ Proof->SetStringField(TEXT("limitation"), TEXT("spawn_final_writer_kind_type_or_call_occurrence_unresolved")); return Proof.ToSharedRef(); }
			Proof->SetStringField(TEXT("writer_node_id"), Writer->GetOwningNode()->NodeGuid.ToString());
			Proof->SetStringField(TEXT("writer_pin_id"), Writer->PinId.ToString());
			Proof->SetStringField(TEXT("writer_module_path_guids"), WriterPath);
			Proof->SetNumberField(TEXT("spawn_usage"), static_cast<int32>(SpawnHistory->OriginatingScriptUsage));
			Proof->SetStringField(TEXT("spawn_usage_id"), SpawnHistory->UsageGuid.ToString());
			auto BranchRow = MakeShared<FJsonObject>(); BranchRow->SetBoolField(TEXT("module_path_verified"), true);
			BranchRow->SetStringField(TEXT("module_path_guids"), WriterPath); BranchRow->SetStringField(TEXT("node_id"), Writer->GetOwningNode()->NodeGuid.ToString());
			BranchRow->SetStringField(TEXT("pin_id"), Writer->PinId.ToString()); BranchRow->SetStringField(TEXT("variable"), Variable.GetName().ToString());
			BranchRow->SetNumberField(TEXT("stage_usage"), static_cast<int32>(SpawnHistory->OriginatingScriptUsage));
			FStaticBoolSourceResolver ResolveSpawnStatic = [&](const UEdGraphPin* Pin, const FString& Path, bool& SelectedValue)
			{ return InspectNativeStaticBoolMapSource(*SpawnHistory, Pin, Path, CallReadIndex, ContextMetadataIndex, TemporalSourceWork, SelectedValue); };
			const auto Branch = InspectReadBranchContext(ContextRoot, *BranchRow, TemporalSourceWork, &System, BranchEmitter,
				nullptr, &ResolveSpawnStatic, SpawnHistory, &BranchUsageCache, &BranchReferenceCache);
			Proof->SetObjectField(TEXT("writer_branch_context"), Branch);
			TStrongObjectPtr<UNiagaraScriptVariable> Literal(NewObject<UNiagaraScriptVariable>(GetTransientPackage()));
			Literal->Variable = Variable; Literal->DefaultMode = ENiagaraDefaultMode::Value;
			const auto Value = VFXForgeNiagaraStackAudit::InspectScalarDefault(Variable, Writer, Literal.Get());
			Proof->SetObjectField(TEXT("writer_value"), Value);
			bool ExpressionVerified = false;
			if (!Writer->LinkedTo.IsEmpty())
			{
				Literal->DefaultMode = ENiagaraDefaultMode::Custom;
				const auto Dependencies = InspectExpressionDependencies(Variable, Writer, Literal.Get(), nullptr);
				Proof->SetObjectField(TEXT("writer_expression_dependencies"), Dependencies);
				const FString Signature = Dependencies->GetBoolField(TEXT("custom_dependencies_verified")) ? ReadClosedFloatGraphSignature(Writer) : FString();
				ExpressionVerified = !Signature.IsEmpty(); Proof->SetStringField(TEXT("writer_expression_signature"), Signature);
				Proof->SetStringField(TEXT("limitation"), TEXT("spawn_linked_writer_dependencies_reported_translation_source_correspondence_not_verified"));
			}
			if (Variable.GetType() == FNiagaraTypeDefinition::GetFloatDef() && Value->GetBoolField(TEXT("value_default_verified")))
			{
				float Numeric = 0;
				if (LexTryParseString(Numeric, *Writer->DefaultValue) && FMath::IsFinite(Numeric)) Proof->SetNumberField(TEXT("literal_value"), Numeric);
			}
			else if (Variable.GetType() == FNiagaraTypeDefinition::GetIntDef() && Value->GetBoolField(TEXT("value_default_verified")))
			{
				int32 Numeric = 0;
				if (LexTryParseString(Numeric, *Writer->DefaultValue)) Proof->SetNumberField(TEXT("literal_value"), Numeric);
			}
			else if (Variable.GetType() == FNiagaraTypeDefinition::GetBoolDef() && Value->GetBoolField(TEXT("value_default_verified")))
				Proof->SetNumberField(TEXT("literal_value"), Writer->DefaultValue.TrimStartAndEnd().Equals(TEXT("true"), ESearchCase::IgnoreCase) ? 1 : 0);
			else if (Value->GetBoolField(TEXT("value_default_verified")) && Value->HasTypedField<EJson::Array>(TEXT("literal_components")))
				Proof->SetArrayField(TEXT("literal_components"), Value->GetArrayField(TEXT("literal_components")));
			// A terminal root MapSet's literal or closed pure expression overwrites this variable
			// on every incoming map path. Its final write does not depend on an
			// unrelated selector in an earlier module or another usage. Prove the
			// exact native output edge; do not infer this from visitation alone.
			int32 TerminalEdges = 0;
			if (WriterPath == TEXT("/") && (Value->GetBoolField(TEXT("value_default_verified")) || ExpressionVerified))
				for (const auto* Pin : Writer->GetOwningNode()->Pins)
				{
					if (++TemporalSourceWork > 262144) { Proof->SetStringField(TEXT("limitation"), TEXT("temporal_spawn_source_budget_exceeded")); return Proof.ToSharedRef(); }
					if (!Pin || Pin->Direction != EGPD_Output || UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) != FNiagaraTypeDefinition::GetParameterMapDef()) continue;
					for (const auto* Sink : Pin->LinkedTo)
					{
						if (++TemporalSourceWork > 262144) { Proof->SetStringField(TEXT("limitation"), TEXT("temporal_spawn_source_budget_exceeded")); return Proof.ToSharedRef(); }
						const auto* Output = Sink ? Cast<UNiagaraNodeOutput>(Sink->GetOwningNode()) : nullptr;
						if (Output && Sink->Direction == EGPD_Input && Sink->LinkedTo.Num() == 1
							&& UEdGraphSchema_Niagara::PinToTypeDefinition(Sink) == FNiagaraTypeDefinition::GetParameterMapDef()
							&& Output->GetGraph() == Writer->GetOwningNode()->GetGraph()
							&& Output->GetDesiredEnabledState() == ENodeEnabledState::Enabled
							&& UNiagaraScript::IsEquivalentUsage(Output->GetUsage(), SpawnScript->GetUsage())
							&& Output->GetUsageId() == SpawnScript->GetUsageId()) ++TerminalEdges;
					}
				}
			Proof->SetBoolField(TEXT("terminal_unconditional_literal_write_verified"), TerminalEdges == 1 && Value->GetBoolField(TEXT("value_default_verified")));
			Proof->SetBoolField(TEXT("terminal_unconditional_expression_write_verified"), TerminalEdges == 1 && ExpressionVerified);
			if ((!Branch->GetBoolField(TEXT("branch_context_verified")) && TerminalEdges != 1) || (!Value->GetBoolField(TEXT("value_default_verified")) && !ExpressionVerified)) return Proof.ToSharedRef();
			Proof->SetBoolField(TEXT("spawn_final_literal_writer_verified"), Value->GetBoolField(TEXT("value_default_verified")));
			Proof->SetBoolField(TEXT("spawn_final_expression_writer_verified"), ExpressionVerified);
			Proof->SetStringField(TEXT("classification"), TEXT("informational"));
			Proof->SetStringField(TEXT("limitation"), TEXT("spawn_final_writer_verified_initial_copy_load_and_read_precedence_not_composed"));
			return Proof.ToSharedRef();
		};
		TArray<TSharedPtr<FJsonValue>> Reads;
		TArray<TSharedPtr<FJsonValue>> EventPayloads;
		for (const auto& History : Context.GetPrecomputedHistories())
		{
			if (History.MapNodeVisitations.Num() > 32768) return false;
			const auto VisitedReadPaths = IndexVisitedReadPaths(History, CompilationRoots, SourceCallPaths);
			if (History.OriginatingScriptUsage == ENiagaraScriptUsage::ParticleEventScript)
			{
				TSet<const UNiagaraNodeReadDataSet*> SeenReaders;
				for (const auto* Visited : History.MapNodeVisitations)
				{
					const auto* Reader = Cast<UNiagaraNodeReadDataSet>(Visited);
					if (!Reader || SeenReaders.Contains(Reader)) continue;
					SeenReaders.Add(Reader);
					if (Reader->Variables.Num() > 4096 || EventPayloads.Num() >= 32) return false;
					auto Payload = MakeShared<FJsonObject>();
					Payload->SetStringField(TEXT("node_id"), Reader->NodeGuid.ToString());
					Payload->SetStringField(TEXT("event_usage_id"), History.UsageGuid.ToString());
					Payload->SetStringField(TEXT("local_read_dataset"), Reader->DataSet.Name.ToString());
					Payload->SetStringField(TEXT("provenance"), TEXT("native_contextual_history_visited_read_dataset_node"));
					TArray<TSharedPtr<FJsonValue>> Fields;
					for (const auto& Variable : Reader->Variables)
					{
						auto Field = MakeShared<FJsonObject>(); Field->SetStringField(TEXT("variable"), Variable.GetName().ToString()); Field->SetStringField(TEXT("type"), Variable.GetType().GetName()); Fields.Add(MakeShared<FJsonValueObject>(Field));
					}
					Payload->SetArrayField(TEXT("ordered_receiver_fields"), Fields);
					Payload->SetBoolField(TEXT("sender_receiver_schema_verified"), false);
					Payload->SetStringField(TEXT("classification"), TEXT("unknown"));
					Payload->SetStringField(TEXT("reason"), TEXT("Đã quan sát schema node nhận trong lịch sử native theo usage; chưa đối chiếu đầy đủ layout biên dịch và dataset nguồn."));
					EventPayloads.Add(MakeShared<FJsonValueObject>(Payload));
				}
			}
			if (History.Variables.Num() > 4096) return false;
			for (int32 Index = 0; Index < History.Variables.Num(); ++Index)
			{
				if (!History.PerVariableReadHistory.IsValidIndex(Index)) continue;
				for (const auto& Read : History.PerVariableReadHistory[Index])
				{
					if (++ReadCount > 16384) return false;
					auto Row = MakeShared<FJsonObject>(); const auto& Variable = History.Variables[Index];
					const UNiagaraGraph* ReadRoot = ContextRoot;
					const FVersionedNiagaraEmitterData* ReadEmitter = BranchEmitter;
					FImportedReadContext Imported;
					bool ImportedContextVerified = false;
					Row->SetObjectField(TEXT("native_source_selection"), InspectReadSelection(History, Index, Read));
					Row->SetStringField(TEXT("variable"), Variable.GetName().ToString()); Row->SetStringField(TEXT("type"), Variable.GetType().GetName());
					const auto Temporal = VFXForgeNiagaraStackAudit::InspectTemporalAlias(Variable, History.Variables, History.OriginatingScriptUsage);
					if (Temporal->GetStringField(TEXT("limitation")) != TEXT("not_native_temporal_alias"))
					{
						Row->SetObjectField(TEXT("temporal_alias"), Temporal);
						int32 TemporalEmitter = INDEX_NONE;
						for (int32 HandleIndex = 0; HandleIndex < System.GetEmitterHandles().Num(); ++HandleIndex)
							if (System.GetEmitterHandles()[HandleIndex].GetId().ToString() == EmitterId) TemporalEmitter = HandleIndex;
						Row->SetObjectField(TEXT("temporal_storage"), VFXForgeNiagaraStackAudit::InspectTemporalStorage(System, TemporalEmitter, Variable, History.OriginatingScriptUsage, History.UsageGuid));
					}
					Row->SetNumberField(TEXT("stage_usage"), static_cast<int32>(History.OriginatingScriptUsage)); Row->SetStringField(TEXT("stage_usage_id"), History.UsageGuid.ToString());
					Row->SetStringField(TEXT("module_name"), Read.ReadPin.ModuleName.ToString());
					AttachCallReadPath(*Row, Read.ReadPin.ModuleName, Read.ReadPin.Pin, CallReadIndex, &UniqueCompilationCallReadIndex, true);
					if (!Row->GetBoolField(TEXT("module_path_verified")))
						if (const FString* Path = VisitedReadPaths.Find(&Read))
						{
							Row->SetBoolField(TEXT("module_path_verified"), true); Row->SetStringField(TEXT("module_path_guids"), *Path);
							Row->RemoveField(TEXT("module_path_limitation")); Row->RemoveField(TEXT("unresolved_call_identity_candidates"));
							Row->SetStringField(TEXT("module_path_provenance"), TEXT("native_ordered_mapget_visitations_exact_read_occurrence_and_source_path"));
						}
					// A global compilation index can already recover the path, but it
					// cannot identify the emitter root of an imported system read.
					// Always match the native child sequence before selecting that root.
					if (EmitterId.IsEmpty())
					{
						const bool SequenceMatched = ImportedReadPath(History, Index, Read, Imported);
						const bool CompilationMatched = !SequenceMatched && Imported.Limitation.IsEmpty() && ImportedOrderedOrigin(History, Index, Read, Imported);
						if (SequenceMatched || CompilationMatched)
						{
							const auto& Handle = System.GetEmitterHandles()[Imported.EmitterIndex];
							ReadEmitter = Handle.GetEmitterData(); ReadRoot = VFXForgeNiagaraStackAccess::GetGraphForSource(ReadEmitter->GraphSource);
							FString ExistingPath;
							if (Row->GetBoolField(TEXT("module_path_verified")) && Row->TryGetStringField(TEXT("module_path_guids"), ExistingPath) && ExistingPath != Imported.Path)
							{
								Row->SetBoolField(TEXT("module_path_verified"), false);
								Imported.Limitation = TEXT("imported_read_context_path_conflict");
							}
							else ImportedContextVerified = ReadRoot != nullptr;
							if (ImportedContextVerified)
							{
							Row->SetBoolField(TEXT("module_path_verified"), true); Row->SetStringField(TEXT("module_path_guids"), Imported.Path);
							Row->RemoveField(TEXT("module_path_limitation")); Row->RemoveField(TEXT("unresolved_call_identity_candidates"));
							Row->SetStringField(TEXT("module_path_provenance"), Imported.NativeSequenceVerified
								? TEXT("native_emitter_import_exact_alias_type_read_writer_sequence_and_child_visitation")
								: TEXT("unique_compilation_copy_root_alias_source_guid_version_and_source_output_usage"));
							auto Origin = MakeShared<FJsonObject>(); Origin->SetBoolField(TEXT("context_verified"), true);
							Origin->SetStringField(TEXT("emitter_handle_id"), Handle.GetId().ToString()); Origin->SetStringField(TEXT("graph_path"), ReadRoot->GetPathName());
							Origin->SetNumberField(TEXT("usage"), static_cast<int32>(Imported.Usage)); Origin->SetStringField(TEXT("usage_id"), Imported.UsageId.ToString());
							Origin->SetBoolField(TEXT("native_child_sequence_verified"), Imported.NativeSequenceVerified);
							Origin->SetStringField(TEXT("provenance"), Imported.NativeSequenceVerified
								? TEXT("native_child_read_writer_sequence_and_typed_emitter_alias_not_namespace_guess")
								: TEXT("unique_compilation_copy_root_alias_source_guid_version_and_source_output_usage"));
							Origin->SetBoolField(TEXT("runtime_value_verified"), false); Row->SetObjectField(TEXT("imported_emitter_context"), Origin);
							}
						}
						if (!Imported.Limitation.IsEmpty())
						{
							Row->SetBoolField(TEXT("module_path_verified"), false); Row->SetStringField(TEXT("module_path_limitation"), Imported.Limitation);
							auto Origin = MakeShared<FJsonObject>(); Origin->SetBoolField(TEXT("context_verified"), false); Origin->SetStringField(TEXT("limitation"), Imported.Limitation);
							Row->SetObjectField(TEXT("imported_emitter_context"), Origin);
						}
					}
					if (Row->GetBoolField(TEXT("module_path_verified")) && !Row->HasField(TEXT("read_graph_path")) && !ImportedContextVerified)
						Row->SetStringField(TEXT("module_path_provenance"), TEXT("native_compilation_alias_source_guid_and_selected_version"));
					if (Read.ReadPin.Pin) { Row->SetStringField(TEXT("node_id"), Read.ReadPin.Pin->GetOwningNode()->NodeGuid.ToString()); Row->SetStringField(TEXT("pin_id"), Read.ReadPin.Pin->PinId.ToString()); }
					Row->SetBoolField(TEXT("previous_write_observed"), Read.PreviousWritePin.Pin != nullptr);
					if (Read.PreviousWritePin.Pin) { Row->SetStringField(TEXT("writer_node_id"), Read.PreviousWritePin.Pin->GetOwningNode()->NodeGuid.ToString()); Row->SetStringField(TEXT("writer_pin_id"), Read.PreviousWritePin.Pin->PinId.ToString()); }
					Row->SetObjectField(TEXT("external_declaration"), VFXForgeNiagaraStackAudit::InspectExternalDeclaration(&System, Variable));
					Row->SetObjectField(TEXT("engine_provider"), VFXForgeNiagaraStackAudit::InspectEngineProvider(Variable, History.OriginatingScriptUsage, !EmitterId.IsEmpty()));
					const auto* ReadScopedMetadata = (!EmitterId.IsEmpty() || ImportedContextVerified) ? RootMetadataIndices.Find(ReadRoot) : nullptr;
					const auto& ReadMetadataIndex = ReadScopedMetadata ? *ReadScopedMetadata : ContextMetadataIndex;
					const UEdGraphPin* Default = VFXForgeNiagaraStackAudit::FindReadDefaultPin(Read.ReadPin.Pin);
					const auto* Metadata = Read.ReadPin.Pin ? ReadMetadataIndex.FindRef(ReadPinKey(*Read.ReadPin.Pin)) : nullptr;
					const auto DefaultReceipt = VFXForgeNiagaraStackAudit::InspectScalarDefault(Variable, Default, Metadata);
					Row->SetObjectField(TEXT("scalar_default"), DefaultReceipt);
					if (Metadata && Metadata->DefaultMode == ENiagaraDefaultMode::Custom)
Row->SetObjectField(TEXT("custom_default"), InspectContextualExpression(History, Read, Variable,
							Default && Read.ReadPin.Pin && Default->GetOwningNode() == Read.ReadPin.Pin->GetOwningNode() ? Default : nullptr, Metadata, ReadMetadataIndex));
					Row->SetObjectField(TEXT("binding_default"), InspectBindingRead(History, Read, Default, Metadata, &System, ReadEmitter != nullptr, ReadMetadataIndex, false,
						ImportedContextVerified ? Imported.Usage : History.OriginatingScriptUsage));
					const auto* Writer = Read.PreviousWritePin.Pin;
					const bool TypedWrite = Writer && Writer != Default && UEdGraphSchema_Niagara::PinToTypeDefinition(Writer) == Variable.GetType();
					Row->SetBoolField(TEXT("typed_previous_write_pin_observed"), TypedWrite);
					Row->SetStringField(TEXT("source_candidate_kind"), TypedWrite ? TEXT("previous_write_pin")
						: DefaultReceipt->GetBoolField(TEXT("value_default_verified")) ? TEXT("scalar_value_default")
						: Row->GetObjectField(TEXT("engine_provider"))->GetBoolField(TEXT("provider_declaration_verified")) ? TEXT("native_engine_buffer_declaration")
						: Variable.GetName().ToString().StartsWith(TEXT("User.")) && Row->GetObjectField(TEXT("external_declaration"))->GetBoolField(TEXT("declaration_verified")) ? TEXT("system_user_declaration") : TEXT("unresolved"));
					Row->SetBoolField(TEXT("whole_source_chain_verified"), false);
					Row->SetStringField(TEXT("classification"), TEXT("unknown"));
					Row->SetStringField(TEXT("reason"), TEXT("Lịch sử native có ngữ cảnh system/emitter; chưa xác minh toàn bộ nguồn, default và nhánh chưa quyết định."));
					if (History.PerVariableWarnings.IsValidIndex(Index) && !History.PerVariableWarnings[Index].IsEmpty())
					{
						Row->SetStringField(TEXT("native_warning"), History.PerVariableWarnings[Index]); Row->SetStringField(TEXT("classification"), TEXT("warning"));
					}
					bool ReadBranchesVerified = StaticSelectorsVerified;
					if (!StaticSelectorsVerified)
					{
						auto BranchRow = MakeShared<FJsonObject>(); BranchRow->Values = Row->Values;
						if (ImportedContextVerified)
						{
							BranchRow->SetNumberField(TEXT("stage_usage"), static_cast<int32>(Imported.Usage)); BranchRow->SetStringField(TEXT("stage_usage_id"), Imported.UsageId.ToString());
						}
						const auto* BranchHistory = ImportedContextVerified ? Imported.History : &History;
						const auto* BranchCallIndex = CompilationCallReadIndices.Find(ReadRoot);
						FStaticBoolSourceResolver ResolveStatic = [&](const UEdGraphPin* Pin, const FString& Path, bool& Value)
						{
							if (BranchHistory && BranchCallIndex)
								return InspectNativeStaticBoolMapSource(*BranchHistory, Pin, Path, *BranchCallIndex, ReadMetadataIndex, StaticSourceWork, Value);
							auto Unknown = MakeShared<FJsonObject>(); Unknown->SetBoolField(TEXT("static_map_source_verified"), false);
							Unknown->SetStringField(TEXT("limitation"), TEXT("static_map_exact_child_history_or_call_index_unavailable")); return Unknown;
						};
						const auto BranchContext = CompactBranchEvidence(
							InspectReadBranchContext(ReadRoot, *BranchRow, BranchProofWork, &System, ReadEmitter, &BranchProofCache,
								&ResolveStatic, BranchHistory, &BranchUsageCache, &BranchReferenceCache), SelectorEvidence, SelectorEvidenceIndex);
						if (ImportedContextVerified)
						{
							BranchContext->SetNumberField(TEXT("parent_history_usage"), static_cast<int32>(History.OriginatingScriptUsage));
							BranchContext->SetStringField(TEXT("read_origin_emitter_handle_id"), System.GetEmitterHandles()[Imported.EmitterIndex].GetId().ToString());
						}
						Row->SetObjectField(TEXT("read_branch_context"), BranchContext);
						ReadBranchesVerified = BranchContext->GetBoolField(TEXT("branch_context_verified"));
					}
					FBindingDataSetResolver ResolveBindingDataSet = [&](const FNiagaraVariable& Target) -> TSharedRef<FJsonObject>
					{
						const FString Key = Target.GetName().ToString() + TEXT(":") + Target.GetType().GetName() + TEXT(":") + History.UsageGuid.ToString();
						if (const auto* Cached = PrimaryStorageCache.Find(Key)) return Cached->ToSharedRef();
						int32 BindingEmitterIndex = INDEX_NONE;
						for (int32 At = 0; At < System.GetEmitterHandles().Num(); ++At)
							if (System.GetEmitterHandles()[At].GetId().ToString() == EmitterId) BindingEmitterIndex = At;
						if (PrimaryStorageCache.Num() >= 128 || BindingEmitterIndex == INDEX_NONE)
						{
							auto Unknown = MakeShared<FJsonObject>(); Unknown->SetBoolField(TEXT("compiled_storage_verified"), false);
							Unknown->SetStringField(TEXT("limitation"), TEXT("binding_input_dataset_context_or_receipt_budget_unavailable")); return Unknown;
						}
						const auto TargetAlias = VFXForgeNiagaraStackAudit::InspectTemporalAlias(Target, History.Variables, History.OriginatingScriptUsage);
						const bool Primary = TargetAlias->GetStringField(TEXT("limitation")) == TEXT("not_native_temporal_alias");
						const auto Storage = VFXForgeNiagaraStackAudit::InspectTemporalStorage(System, BindingEmitterIndex, Target, History.OriginatingScriptUsage, History.UsageGuid, Primary);
						if (TargetAlias->GetBoolField(TEXT("temporal_alias_mapping_verified")) && TargetAlias->GetStringField(TEXT("alias_kind")) == TEXT("Initial"))
							Storage->SetObjectField(TEXT("binding_initial_spawn_source"), SpawnSource(
								FNiagaraVariable(Target.GetType(), FName(*TargetAlias->GetStringField(TEXT("source_variable")))), History.UsageGuid));
						PrimaryStorageCache.Add(Key, Storage); return Storage;
					};
					Row->SetObjectField(TEXT("source_resolution"), ResolveReadSource(History, Index, Read, *Row, &System, ReadEmitter != nullptr,
						ReadMetadataIndex, ReadBranchesVerified, false, ImportedContextVerified ? Imported.Usage : History.OriginatingScriptUsage,
						!EmitterId.IsEmpty() && History.OriginatingScriptUsage == ENiagaraScriptUsage::ParticleUpdateScript ? &ResolveBindingDataSet : nullptr));
					if (Temporal->GetBoolField(TEXT("temporal_alias_mapping_verified")))
					{
						Row->SetObjectField(TEXT("temporal_spawn_source_history"), SpawnSource(
							FNiagaraVariable(Variable.GetType(), FName(*Temporal->GetStringField(TEXT("source_variable")))), History.UsageGuid));
						const auto Initial = ComposeTemporalReadSource(History, Index, Read, *Row, ReadMetadataIndex, TemporalSourceWork);
						Row->SetObjectField(TEXT("initial_source_composition"), Initial);
						if (Initial->GetBoolField(TEXT("read_source_resolved"))) Row->SetObjectField(TEXT("source_resolution"), Initial);
						if (Temporal->GetStringField(TEXT("alias_kind")) == TEXT("Previous"))
						{
							const auto Previous = ComposeTemporalReadSource(History, Index, Read, *Row, ReadMetadataIndex, TemporalSourceWork, true);
							Row->SetObjectField(TEXT("previous_source_composition"), Previous);
							if (Previous->GetBoolField(TEXT("read_source_resolved"))) Row->SetObjectField(TEXT("source_resolution"), Previous);
						}
					}
					else if (!EmitterId.IsEmpty() && History.OriginatingScriptUsage == ENiagaraScriptUsage::ParticleUpdateScript
						&& Temporal->GetStringField(TEXT("limitation")) == TEXT("not_native_temporal_alias") && Variable.GetName().ToString().StartsWith(TEXT("Particles.")))
					{
						const FString Key = Variable.GetName().ToString() + TEXT(":") + Variable.GetType().GetName() + TEXT(":") + History.UsageGuid.ToString();
						TSharedPtr<FJsonObject>* Storage = PrimaryStorageCache.Find(Key);
						if (!Storage && PrimaryStorageCache.Num() < 128)
						{
							int32 EmitterIndex = INDEX_NONE;
							for (int32 At = 0; At < System.GetEmitterHandles().Num(); ++At) if (System.GetEmitterHandles()[At].GetId().ToString() == EmitterId) EmitterIndex = At;
							PrimaryStorageCache.Add(Key, VFXForgeNiagaraStackAudit::InspectTemporalStorage(System, EmitterIndex, Variable, History.OriginatingScriptUsage, History.UsageGuid, true));
							Storage = PrimaryStorageCache.Find(Key);
						}
						if (Storage)
						{
							Row->SetObjectField(TEXT("temporal_alias"), Temporal);
							Row->SetObjectField(TEXT("primary_attribute_storage"), *Storage);
							const auto Primary = ComposeTemporalReadSource(History, Index, Read, *Row, ReadMetadataIndex, TemporalSourceWork, false, true);
							Row->SetObjectField(TEXT("primary_attribute_source_composition"), Primary);
							if (Primary->GetBoolField(TEXT("read_source_resolved"))) Row->SetObjectField(TEXT("source_resolution"), Primary);
						}
						else Row->SetStringField(TEXT("primary_attribute_limitation"), TEXT("primary_attribute_storage_receipt_budget_exceeded"));
					}
					Reads.Add(MakeShared<FJsonValueObject>(Row));
				}
			}
		}
		Entry->SetNumberField(TEXT("history_count"), Context.GetPrecomputedHistories().Num()); Entry->SetArrayField(TEXT("reads"), Reads);
		Entry->SetArrayField(TEXT("event_payload_observations"), EventPayloads);
		Contexts.Add(MakeShared<FJsonValueObject>(Entry)); return true;
	};
	if (!Append(*Native, FString()) || Native->EmitterData.Num() != System.GetEmitterHandles().Num())
	{ Receipt->SetStringField(TEXT("limitation"), TEXT("system_history_identity_or_budget")); return Receipt; }
	for (int32 Index = 0; Index < Native->EmitterData.Num(); ++Index)
		if (!Native->EmitterData[Index].IsValid() || !Append(*Native->EmitterData[Index], System.GetEmitterHandles()[Index].GetId().ToString()))
		{ Receipt->SetStringField(TEXT("limitation"), TEXT("emitter_history_identity_or_budget")); return Receipt; }
	if (!Copy->GetEmitterHandles().IsEmpty())
	{
		auto* ParticleScript = Copy->GetEmitterHandles()[0].GetEmitterData()->SpawnScriptProps.Script.Get();
		if (!ParticleScript) { Receipt->SetStringField(TEXT("limitation"), TEXT("particle_context_script_unavailable")); return Receipt; }
		auto ParticleDuplicate = Module.PrecompileDuplicate(Request.Get(), Copy.Get(), nullptr, ParticleScript, FGuid());
		if (!ParticleDuplicate.IsValid()) { Receipt->SetStringField(TEXT("limitation"), TEXT("native_particle_duplicate_unavailable")); return Receipt; }
		ON_SCOPE_EXIT { ParticleDuplicate->ReleaseCompilationCopies(); };
		const auto* ParticleNative = static_cast<const FNiagaraCompileRequestDuplicateData*>(ParticleDuplicate.Get());
		if (!IndexAllContextCopies(*ParticleNative, false))
		{ Receipt->SetStringField(TEXT("limitation"), TEXT("particle_compilation_call_identity_unresolved")); return Receipt; }
		if (ParticleNative->EmitterData.Num() != System.GetEmitterHandles().Num()) { Receipt->SetStringField(TEXT("limitation"), TEXT("particle_context_identity_mismatch")); return Receipt; }
		for (int32 Index = 0; Index < ParticleNative->EmitterData.Num(); ++Index)
			if (!ParticleNative->EmitterData[Index].IsValid() || !Append(*ParticleNative->EmitterData[Index], System.GetEmitterHandles()[Index].GetId().ToString()))
			{ Receipt->SetStringField(TEXT("limitation"), TEXT("particle_history_identity_or_budget")); return Receipt; }
	}
	Receipt->SetStringField(TEXT("status"), TEXT("native_system_history_observed_not_complete_source_validation"));
	Receipt->SetArrayField(TEXT("contexts"), Contexts); Receipt->SetNumberField(TEXT("read_count"), ReadCount);
	Receipt->SetArrayField(TEXT("static_selector_evidence"), SelectorEvidence);
	Receipt->SetNumberField(TEXT("branch_dependency_visits"), BranchProofWork);
	Receipt->SetNumberField(TEXT("branch_proof_cache_entries"), BranchProofCache.Num());
	Receipt->SetNumberField(TEXT("branch_usage_cache_roots"), BranchUsageCache.Num());
	Receipt->SetNumberField(TEXT("branch_reference_cache_roots"), BranchReferenceCache.Num());
	Receipt->SetNumberField(TEXT("temporal_source_dependency_visits"), TemporalSourceWork);
	return Receipt;
}

// Use the existing whole-system adapter for an embedded stage. Dependencies are
// analysed before projection; a stage query must not invent an isolated compile
// context or inherit another emitter's identically named function.
TSharedRef<FJsonObject> ReadEmbeddedStageHistory(UNiagaraSystem& System, UNiagaraScript& Script)
{
	auto Receipt = MakeShared<FJsonObject>();
	Receipt->SetStringField(TEXT("status"), TEXT("unknown"));
	Receipt->SetBoolField(TEXT("complete_dataflow_certificate"), false);
	Receipt->SetStringField(TEXT("script_path"), Script.GetPathName());
	Receipt->SetStringField(TEXT("system_path"), System.GetPathName());
	FString EmitterId; int32 Matches = 0;
	for (auto* Candidate : {System.GetSystemSpawnScript(), System.GetSystemUpdateScript()})
		if (Candidate == &Script) ++Matches;
	for (const auto& Handle : System.GetEmitterHandles())
	{
		if (!Handle.GetEmitterData()) continue;
		TArray<UNiagaraScript*> Scripts; Handle.GetEmitterData()->GetScripts(Scripts, false, false);
		for (auto* Candidate : Scripts) if (Candidate == &Script) { ++Matches; EmitterId = Handle.GetId().ToString(); }
	}
	if (Matches != 1) { Receipt->SetStringField(TEXT("limitation"), TEXT("embedded_stage_native_identity_missing_or_ambiguous")); return Receipt; }
	Receipt->SetStringField(TEXT("emitter_handle_id"), EmitterId);
	Receipt->SetNumberField(TEXT("stage_usage"), static_cast<int32>(Script.GetUsage()));
	Receipt->SetStringField(TEXT("stage_usage_id"), Script.GetUsageId().ToString());
	const auto Full = ReadSystemHistory(System);
	const TArray<TSharedPtr<FJsonValue>>* Contexts = nullptr;
	if (!Full->TryGetArrayField(TEXT("contexts"), Contexts))
	{
		Receipt->SetObjectField(TEXT("system_analysis_limitation"), Full);
		Receipt->SetStringField(TEXT("limitation"), TEXT("embedded_stage_system_history_unavailable")); return Receipt;
	}
	TArray<TSharedPtr<FJsonValue>> Selected; int32 ReadCount = 0;
	for (const auto& Value : *Contexts)
	{
		const auto Context = Value->AsObject();
		if (Context->GetStringField(TEXT("emitter_handle_id")) != EmitterId) continue;
		TArray<TSharedPtr<FJsonValue>> Reads;
		for (const auto& Read : Context->GetArrayField(TEXT("reads")))
		{
			const auto Row = Read->AsObject();
			if (UNiagaraScript::IsEquivalentUsage(static_cast<ENiagaraScriptUsage>(Row->GetIntegerField(TEXT("stage_usage"))), Script.GetUsage())
				&& Row->GetStringField(TEXT("stage_usage_id")) == Script.GetUsageId().ToString()) Reads.Add(Read);
		}
		if (!Reads.IsEmpty())
		{
			auto Entry = MakeShared<FJsonObject>(); Entry->SetStringField(TEXT("emitter_handle_id"), EmitterId);
			Entry->SetArrayField(TEXT("reads"), Reads); ReadCount += Reads.Num(); Selected.Add(MakeShared<FJsonValueObject>(Entry));
		}
	}
	Receipt->SetArrayField(TEXT("contexts"), Selected); Receipt->SetNumberField(TEXT("read_count"), ReadCount);
	const TArray<TSharedPtr<FJsonValue>>* Evidence = nullptr;
	if (Full->TryGetArrayField(TEXT("static_selector_evidence"), Evidence)) Receipt->SetArrayField(TEXT("static_selector_evidence"), *Evidence);
	Receipt->SetStringField(TEXT("status"), Full->GetStringField(TEXT("status")));
	Receipt->SetBoolField(TEXT("native_stage_identity_verified"), true);
	Receipt->SetBoolField(TEXT("dependency_analysis_before_output_projection"), true);
	Receipt->SetBoolField(TEXT("runtime_value_verified"), false);
	return Receipt;
}

// Preflight all input edges and selected function graphs before native recursive history.
// Static branches are deliberately not resolved against an invented compile context.
TSharedRef<FJsonObject> ReadHistory(UNiagaraScript* Script, UNiagaraNodeOutput* Output)
{
	auto Receipt = MakeShared<FJsonObject>();
	Receipt->SetStringField(TEXT("status"), TEXT("unknown"));
	Receipt->SetBoolField(TEXT("complete_dataflow_certificate"), false);
	TMap<const UEdGraphNode*, uint8> Colors;
	TMap<int32, TMap<const UEdGraphNode*, uint8>> ContextColors;
	ContextColors.Add(0);
	TSet<const UEdGraph*> Graphs;
	TSet<const UEdGraph*> ActiveGraphs;
	ActiveGraphs.Add(Output->GetGraph());
	TArray<TSharedPtr<FJsonValue>> CallContexts;
	TArray<TSharedPtr<FJsonValue>> StaticSelectors;
	TArray<TPair<const UEdGraphNode*, int32>> StaticOccurrences;
	TMap<FString, FString> CallReadIndex;
	TMap<int32, FString> ContextNames, ContextPaths;
	ContextNames.Add(0, FString()); ContextPaths.Add(0, TEXT("/"));
	int32 NextContext = 0;
	int32 Edges = 0, Visits = 0;
	FString Limitation;
	TFunction<bool(const UEdGraphNode*, int32, int32)> Visit;
	Visit = [&](const UEdGraphNode* Node, int32 Depth, int32 Context)
	{
		if (!Node || !Node->GetGraph()) { Limitation = TEXT("invalid_node_or_graph"); return false; }
		if (Depth > 128 || ++Visits > 16384) { Limitation = TEXT("traversal_budget_exceeded"); return false; }
		const uint8 Color = ContextColors.FindChecked(Context).FindRef(Node);
		if (Color == 1) { Limitation = TEXT("graph_cycle"); return false; }
		if (Color == 2) return true;
		Colors.Add(Node, 1); Graphs.Add(Node->GetGraph());
		ContextColors.FindChecked(Context).Add(Node, 1);
		if (Colors.Num() > 4096 || Graphs.Num() > 64) { Limitation = TEXT("graph_budget_exceeded"); return false; }
		const FString ClassName = Node->GetClass()->GetName();
		if (ClassName.Contains(TEXT("StaticSwitch")))
		{
			auto Selector = InspectLiteralStaticSelector(Node);
			Selector->SetNumberField(TEXT("context_id"), Context);
			StaticSelectors.Add(MakeShared<FJsonValueObject>(Selector));
			StaticOccurrences.Emplace(Node, Context);
			Receipt->SetArrayField(TEXT("static_selector_checks"), StaticSelectors);
			if (!Selector->GetBoolField(TEXT("selector_verified")))
			{
				FString SourceClass, Reason;
				Selector->TryGetStringField(TEXT("unresolved_source_node_class"), SourceClass);
				Selector->TryGetStringField(TEXT("limitation"), Reason);
				if (SourceClass != TEXT("NiagaraNodeParameterMapGet") || Reason != TEXT("linked_static_source_requires_contextual_provider_not_cached_value"))
				{ Limitation = TEXT("conditional_or_external_graph_context_unresolved"); return false; }
				// Defer only a typed map-read selector. Complete cycle/depth/graph
				// preflight still runs before native duplication; no branch proof yet.
			}
		}
		if (ClassName.Contains(TEXT("CustomHlsl")) || ClassName.Contains(TEXT("NodeEmitter")))
		{ Limitation = TEXT("conditional_or_external_graph_context_unresolved"); return false; }
		for (const auto* Pin : Node->Pins)
		{
			if (!Pin) { Limitation = TEXT("invalid_pin"); return false; }
			if (Pin->Direction != EGPD_Input) continue;
			for (const auto* Link : Pin->LinkedTo)
			{
				if (++Edges > 32768) { Limitation = TEXT("edge_budget_exceeded"); return false; }
				if (!Link || Link->Direction != EGPD_Output || Link->GetOwningNode()->GetGraph() != Node->GetGraph())
				{ Limitation = TEXT("invalid_or_foreign_link"); return false; }
				if (!Visit(Link->GetOwningNode(), Depth + 1, Context)) return false;
			}
		}
		if (const auto* Call = Cast<UNiagaraNodeFunctionCall>(Node))
		{
			if (Call->GetDesiredEnabledState() != ENodeEnabledState::Disabled)
			{
				auto* Called = SelectedCallGraph(Call);
				if (!Called) { Limitation = TEXT("selected_function_graph_unavailable"); return false; }
				if (ActiveGraphs.Contains(Called)) { Limitation = TEXT("recursive_function_graph"); return false; }
				if (++NextContext > 256) { Limitation = TEXT("call_context_budget_exceeded"); return false; }
				const int32 ChildContext = NextContext;
				ContextColors.Add(ChildContext);
				const FString ParentName = ContextNames.FindChecked(Context);
				const FString ChildName = ParentName.IsEmpty() ? Call->GetFunctionName() : ParentName + TEXT(".") + Call->GetFunctionName();
				const FString ChildPath = ContextPaths.FindChecked(Context) + Call->NodeGuid.ToString() + TEXT("/");
				ContextNames.Add(ChildContext, ChildName); ContextPaths.Add(ChildContext, ChildPath);
				if (!IndexCallReads(Called, ChildName, ChildPath, CallReadIndex))
				{ Limitation = TEXT("call_read_identity_index_budget_exceeded"); return false; }
				auto CallRow = MakeShared<FJsonObject>();
				CallRow->SetNumberField(TEXT("context_id"), ChildContext);
				CallRow->SetNumberField(TEXT("parent_context_id"), Context);
				CallRow->SetStringField(TEXT("call_node_id"), Call->NodeGuid.ToString());
				CallRow->SetStringField(TEXT("selected_script_version"), Call->SelectedScriptVersion.ToString());
				CallContexts.Add(MakeShared<FJsonValueObject>(CallRow));
				UNiagaraNodeOutput* CalledOutput = nullptr;
				TArray<UNiagaraNodeOutput*> CalledOutputs; Called->GetNodesOfClass(CalledOutputs);
				for (const auto Usage : {ENiagaraScriptUsage::Function, ENiagaraScriptUsage::Module, ENiagaraScriptUsage::DynamicInput})
				{
					for (auto* Candidate : CalledOutputs)
						if (Candidate && Candidate->GetUsage() == Usage)
						{
							if (CalledOutput) { Limitation = TEXT("ambiguous_function_output"); return false; }
							CalledOutput = Candidate;
						}
					if (CalledOutput) break;
				}
				if (!CalledOutput) { Limitation = TEXT("selected_function_output_unavailable"); return false; }
				if (CalledOutput->GetUsage() != Call->GetCalledUsage())
				{ Limitation = TEXT("selected_function_output_usage_missing_or_ambiguous"); return false; }
				ActiveGraphs.Add(Called);
				ON_SCOPE_EXIT { ActiveGraphs.Remove(Called); };
				if (!Visit(CalledOutput, Depth + 1, ChildContext)) return false;
				// Duplication/PostLoad sees the complete selected graph, including
				// disconnected nodes. Check those in this exact call context too;
				// keep the same active-graph cycle checks and traversal budgets.
				for (const UEdGraphNode* ContextNode : Called->Nodes)
				{
					if (!ContextNode || ContextNode->GetGraph() != Called)
					{ Limitation = TEXT("invalid_node_or_graph"); return false; }
					if (!Visit(ContextNode, Depth + 1, ChildContext)) return false;
				}
			}
		}
		ContextColors.FindChecked(Context)[Node] = 2;
		Colors[Node] = 2; return true;
	};
	bool Safe = Visit(Output, 0, 0);
	if (Safe)
		for (const UEdGraphNode* RootNode : Output->GetGraph()->Nodes)
		{
			if (!RootNode || RootNode->GetGraph() != Output->GetGraph())
			{ Limitation = TEXT("invalid_node_or_graph"); Safe = false; break; }
			if (!Visit(RootNode, 0, 0)) { Safe = false; break; }
		}
	Receipt->SetBoolField(TEXT("preflight_passed"), Safe);
	Receipt->SetNumberField(TEXT("visited_nodes"), Colors.Num());
	Receipt->SetNumberField(TEXT("visited_graphs"), Graphs.Num());
	Receipt->SetNumberField(TEXT("checked_edges"), Edges);
	Receipt->SetNumberField(TEXT("expanded_visits"), Visits);
	Receipt->SetArrayField(TEXT("call_contexts"), CallContexts);
	if (!Safe) { Receipt->SetStringField(TEXT("limitation"), Limitation); return Receipt; }
	// Native duplication can inspect disconnected nodes and merge child graphs. Refuse contexts
	// not covered by the preflight, rather than silently broadening recursive analysis.
	for (const auto* Graph : Graphs)
	{
		if (!Graph->SubGraphs.IsEmpty()) { Receipt->SetStringField(TEXT("limitation"), TEXT("child_graph_context_not_supported")); return Receipt; }
		for (const UEdGraphNode* Node : Graph->Nodes)
			if (!Node || !Colors.Contains(Node)) { Receipt->SetStringField(TEXT("limitation"), TEXT("disconnected_graph_context_not_preflighted")); return Receipt; }
	}
	TArray<UNiagaraNodeOutput*> StageOutputs; Output->GetGraph()->GetNodesOfClass(StageOutputs);
	if (StageOutputs.Num() != 1) { Receipt->SetStringField(TEXT("limitation"), TEXT("multi_output_stage_context_not_supported")); return Receipt; }
	TMap<FString, const UNiagaraScriptVariable*> MetadataIndex;
	if (!IndexReadMetadata(Graphs, MetadataIndex)) { Receipt->SetStringField(TEXT("limitation"), TEXT("source_metadata_pin_budget_exceeded")); return Receipt; }
	TStrongObjectPtr<UNiagaraScript> Copy(DuplicateObject<UNiagaraScript>(Script, GetTransientPackage()));
	if (!Copy.IsValid()) { Receipt->SetStringField(TEXT("limitation"), TEXT("script_copy_failed")); return Receipt; }
	const auto* VersionData = Copy->GetLatestScriptData();
	if (!VersionData) { Receipt->SetStringField(TEXT("limitation"), TEXT("stage_version_unavailable")); return Receipt; }
	const FGuid StageVersion = VersionData->Version.VersionGuid;
	INiagaraModule& Module = FModuleManager::LoadModuleChecked<INiagaraModule>(TEXT("Niagara"));
	auto Request = Module.Precompile(Copy.Get(), StageVersion);
	if (!Request.IsValid()) { Receipt->SetStringField(TEXT("limitation"), TEXT("native_precompile_unavailable")); return Receipt; }
	auto Duplicate = Module.PrecompileDuplicate(Request.Get(), nullptr, nullptr, Copy.Get(), StageVersion);
	if (!Duplicate.IsValid()) { Receipt->SetStringField(TEXT("limitation"), TEXT("native_duplicate_history_unavailable")); return Receipt; }
	ON_SCOPE_EXIT { Duplicate->ReleaseCompilationCopies(); };
	// Version-specific native adapter: the NiagaraEditor precompiler registered by these engines
	// constructs this concrete type. Do not reuse with a replacement precompiler implementation.
	const auto* Native = static_cast<const FNiagaraCompileRequestDuplicateData*>(Duplicate.Get());
	const auto& Histories = Native->GetPrecomputedHistories();
	TMap<FString, FString> CompilationCallIndex;
	if (!IndexCompilationCallReads(Cast<UNiagaraGraph>(Output->GetGraph()), Native->NodeGraphDeepCopy.Get(), CompilationCallIndex))
	{ Receipt->SetStringField(TEXT("limitation"), TEXT("compilation_call_identity_unresolved")); return Receipt; }
	int32 StaticSourceWork = 0;
	FStaticBoolSourceResolver ResolveStatic = [&](const UEdGraphPin* Pin, const FString& Path, bool& Value)
	{
		if (Histories.Num() == 1) return InspectNativeStaticBoolMapSource(Histories[0], Pin, Path, CompilationCallIndex, MetadataIndex, StaticSourceWork, Value);
		auto Unknown = MakeShared<FJsonObject>(); Unknown->SetBoolField(TEXT("static_map_source_verified"), false);
		Unknown->SetStringField(TEXT("limitation"), TEXT("static_map_stage_history_ambiguous")); return Unknown;
	};
	bool StageBranchesVerified = true;
	for (int32 Index = 0; Index < StaticOccurrences.Num(); ++Index)
	{
		const auto& Occurrence = StaticOccurrences[Index];
		if (!StaticSelectors[Index]->AsObject()->GetBoolField(TEXT("selector_verified")))
		{
			auto Check = InspectLiteralStaticSelector(Occurrence.Key, &ResolveStatic, ContextPaths.FindChecked(Occurrence.Value));
			Check->SetNumberField(TEXT("context_id"), Occurrence.Value); StaticSelectors[Index] = MakeShared<FJsonValueObject>(Check);
		}
		StageBranchesVerified &= StaticSelectors[Index]->AsObject()->GetBoolField(TEXT("selector_verified"));
	}
	Receipt->SetArrayField(TEXT("static_selector_checks"), StaticSelectors);
	Receipt->SetBoolField(TEXT("static_context_resolved"), StageBranchesVerified);
	TSet<const UNiagaraGraph*> CompilationRoots; CompilationRoots.Add(Native->NodeGraphDeepCopy.Get());
	TSet<FString> SourcePaths; for (const auto& Pair : ContextPaths) SourcePaths.Add(Pair.Value);
	TArray<TSharedPtr<FJsonValue>> Reads;
	int32 Variables = 0;
	for (const auto& History : Histories)
	{
		if ((Variables += History.Variables.Num()) > 4096) { Receipt->SetStringField(TEXT("limitation"), TEXT("history_variable_budget_exceeded")); return Receipt; }
		const auto VisitedPaths = IndexVisitedReadPaths(History, CompilationRoots, SourcePaths);
		for (int32 Index = 0; Index < History.Variables.Num(); ++Index)
		{
			if (!History.PerVariableReadHistory.IsValidIndex(Index)) continue;
			for (const auto& Read : History.PerVariableReadHistory[Index])
			{
				if (Reads.Num() >= 4096) { Receipt->SetStringField(TEXT("limitation"), TEXT("history_read_budget_exceeded")); return Receipt; }
				auto Row = MakeShared<FJsonObject>();
				Row->SetStringField(TEXT("variable"), History.Variables[Index].GetName().ToString());
				Row->SetObjectField(TEXT("native_source_selection"), InspectReadSelection(History, Index, Read));
				Row->SetStringField(TEXT("variable_type"), History.Variables[Index].GetType().GetName());
				Row->SetObjectField(TEXT("external_declaration"), VFXForgeNiagaraStackAudit::InspectExternalDeclaration(Script->GetTypedOuter<UNiagaraSystem>(), History.Variables[Index]));
				Row->SetStringField(TEXT("module_name"), Read.ReadPin.ModuleName.ToString());
				AttachCallReadPath(*Row, Read.ReadPin.ModuleName, Read.ReadPin.Pin, CompilationCallIndex, nullptr, true);
				if (Row->GetBoolField(TEXT("module_path_verified"))) Row->SetStringField(TEXT("module_path_provenance"), TEXT("native_compilation_alias_source_guid_and_selected_version"));
				else if (const auto* Path = VisitedPaths.Find(&Read))
				{
					Row->SetBoolField(TEXT("module_path_verified"), true); Row->SetStringField(TEXT("module_path_guids"), *Path);
					Row->RemoveField(TEXT("module_path_limitation"));
					Row->SetStringField(TEXT("module_path_provenance"), TEXT("native_ordered_mapget_visitations_exact_read_occurrence_and_source_path"));
				}
				if (Read.ReadPin.Pin)
				{
					Row->SetStringField(TEXT("pin_id"), Read.ReadPin.Pin->PinId.ToString());
					Row->SetStringField(TEXT("node_id"), Read.ReadPin.Pin->GetOwningNode()->NodeGuid.ToString());
				}
				Row->SetBoolField(TEXT("previous_write_observed"), Read.PreviousWritePin.Pin != nullptr);
				Row->SetBoolField(TEXT("constant_default_observed"), History.PerVariableConstantDefaultValue.IsValidIndex(Index) && !History.PerVariableConstantDefaultValue[Index].IsEmpty());
				Row->SetStringField(TEXT("classification"), TEXT("unknown"));
				Row->SetStringField(TEXT("reason"), TEXT("Đã đọc lịch sử native; nguồn ngoài, kiểu default và dữ liệu từ giai đoạn trước chưa được xác minh."));
				Row->SetStringField(TEXT("source_kind"), TEXT("unresolved"));
				Row->SetNumberField(TEXT("stage_usage"), static_cast<int32>(History.OriginatingScriptUsage));
				Row->SetStringField(TEXT("stage_usage_id"), History.UsageGuid.ToString());
				const auto& Variable = History.Variables[Index];
				const auto Temporal = VFXForgeNiagaraStackAudit::InspectTemporalAlias(Variable, History.Variables, History.OriginatingScriptUsage);
				if (Temporal->GetStringField(TEXT("limitation")) != TEXT("not_native_temporal_alias")) Row->SetObjectField(TEXT("temporal_alias"), Temporal);
				const auto* Writer = Read.PreviousWritePin.Pin;
				const UEdGraphPin* Default = VFXForgeNiagaraStackAudit::FindReadDefaultPin(Read.ReadPin.Pin);
				Row->SetBoolField(TEXT("default_pin_observed"), Default != nullptr);
				const auto* SourceMetadata = Read.ReadPin.Pin ? MetadataIndex.FindRef(ReadPinKey(*Read.ReadPin.Pin)) : nullptr;
				const auto ScalarDefault = VFXForgeNiagaraStackAudit::InspectScalarDefault(Variable, Default, SourceMetadata);
				Row->SetObjectField(TEXT("scalar_default"), ScalarDefault);
				if (SourceMetadata && SourceMetadata->DefaultMode == ENiagaraDefaultMode::Custom)
Row->SetObjectField(TEXT("custom_default"), InspectContextualExpression(History, Read, Variable,
						Default && Read.ReadPin.Pin && Default->GetOwningNode() == Read.ReadPin.Pin->GetOwningNode() ? Default : nullptr, SourceMetadata, MetadataIndex));
				Row->SetObjectField(TEXT("binding_default"), InspectBindingRead(History, Read, Default, SourceMetadata, Script->GetTypedOuter<UNiagaraSystem>(), Script->GetTypedOuter<UNiagaraEmitter>() != nullptr, MetadataIndex, false));
				if (Writer)
				{
					Row->SetStringField(TEXT("writer_node_id"), Writer->GetOwningNode()->NodeGuid.ToString());
					Row->SetStringField(TEXT("writer_pin_id"), Writer->PinId.ToString());
					const bool SameType = UEdGraphSchema_Niagara::PinToTypeDefinition(Writer) == Variable.GetType();
					Row->SetBoolField(TEXT("writer_type_matches"), SameType);
					Row->SetStringField(TEXT("source_kind"), Writer == Default ? TEXT("default_pin") : TEXT("previous_write"));
					if (!SameType)
					{
						Row->SetStringField(TEXT("classification"), TEXT("warning"));
						Row->SetStringField(TEXT("reason"), TEXT("Kiểu pin nguồn trong lịch sử không khớp biến đọc; cần kiểm tra chuyển kiểu và phiên bản module."));
					}
				}
				const FString VariableName = Variable.GetName().ToString();
				if (!Writer && (VariableName.StartsWith(TEXT("Engine.")) || VariableName.StartsWith(TEXT("User."))))
				{
					Row->SetStringField(TEXT("source_kind"), TEXT("external_namespace_unverified"));
					Row->SetStringField(TEXT("reason"), TEXT("Tên biến thuộc Engine hoặc User; cần đối chiếu constant/provider hoặc exposed parameter đúng kiểu, không coi namespace là nguồn đã xác minh."));
				}
				if (!Writer && Default)
				{
					Row->SetStringField(TEXT("source_kind"), TEXT("default_pin"));
					// Compilation-only graphs assert on editor metadata access. Match the read back
					// to a unique original node AND pin before inspecting source metadata.
					const bool ValidFloat = Variable.GetType() == FNiagaraTypeDefinition::GetFloatDef() && ScalarDefault->GetBoolField(TEXT("value_default_verified"));
					Row->SetBoolField(TEXT("finite_float_value_default_verified"), ValidFloat);
					if (ValidFloat) Row->SetStringField(TEXT("reason"), TEXT("Default kiểu float hữu hạn, không nối dây, chế độ Value đã xác minh; nguồn của các lần đọc khác vẫn phải kiểm tra riêng."));
				}
				TArray<TSharedPtr<FJsonValue>> NativeWarnings;
				if (History.PerVariableWarnings.IsValidIndex(Index) && !History.PerVariableWarnings[Index].IsEmpty())
					NativeWarnings.Add(MakeShared<FJsonValueString>(History.PerVariableWarnings[Index]));
				Row->SetArrayField(TEXT("native_warnings"), NativeWarnings);
				if (!NativeWarnings.IsEmpty())
				{
					Row->SetStringField(TEXT("classification"), TEXT("warning"));
					Row->SetStringField(TEXT("reason"), TEXT("Bộ phân tích native ghi cảnh báo cho biến này; cần kiểm tra node và pin được báo trước khi kết luận nguồn hợp lệ."));
				}
				Row->SetObjectField(TEXT("source_resolution"), ResolveReadSource(History, Index, Read, *Row, Script->GetTypedOuter<UNiagaraSystem>(), Script->GetTypedOuter<UNiagaraEmitter>() != nullptr, MetadataIndex,
					StageBranchesVerified, Histories.Num() == 1 && Script->GetTypedOuter<UNiagaraSystem>() == nullptr && Script->GetTypedOuter<UNiagaraEmitter>() == nullptr));
				Reads.Add(MakeShared<FJsonValueObject>(Row));
			}
		}
	}
	Receipt->SetStringField(TEXT("status"), TEXT("native_history_observed_not_source_validated"));
	Receipt->SetNumberField(TEXT("history_count"), Histories.Num());
	Receipt->SetArrayField(TEXT("reads"), Reads);
	return Receipt;
}
bool Fail(TSharedPtr<FJsonObject>& Result, const TCHAR* Code)
{
	Result = MakeShared<FJsonObject>(); Result->SetBoolField(TEXT("success"), false); Result->SetStringField(TEXT("error_code"), Code); return false;
}
ENiagaraModuleDependencyUsage Phase(ENiagaraScriptUsage Usage)
{
	switch (Usage)
	{
	case ENiagaraScriptUsage::SystemSpawnScript: case ENiagaraScriptUsage::EmitterSpawnScript:
	case ENiagaraScriptUsage::ParticleSpawnScript: case ENiagaraScriptUsage::ParticleSpawnScriptInterpolated: return ENiagaraModuleDependencyUsage::Spawn;
	case ENiagaraScriptUsage::SystemUpdateScript: case ENiagaraScriptUsage::EmitterUpdateScript:
	case ENiagaraScriptUsage::ParticleUpdateScript: return ENiagaraModuleDependencyUsage::Update;
	case ENiagaraScriptUsage::ParticleEventScript: return ENiagaraModuleDependencyUsage::Event;
	case ENiagaraScriptUsage::ParticleSimulationStageScript: return ENiagaraModuleDependencyUsage::SimulationStage;
	default: return ENiagaraModuleDependencyUsage::None;
	}
}
}

bool VFXForgeNiagaraStackAudit::CaptureSourceRevision(UObject& Asset, FString& Revision, TMap<FString, FString>* ObjectHashes, TSharedPtr<FJsonObject>* Diagnostics, const FString& EmitterFilter)
{
	if (!IsInGameThread()) return false;
	TMap<FString, FString> LocalHashes;
	auto& Hashes = ObjectHashes ? *ObjectHashes : LocalHashes;
	Hashes.Empty();
	FString RawRevision;
	if (!AuditRevision(&Asset, RawRevision, &Hashes, Diagnostics, EmitterFilter)) return false;
	// UObject hash-table traversal order is not authored graph order.
	TArray<FString> Paths; Hashes.GetKeys(Paths); Paths.Sort();
	FSHA1 Hash;
	for (const auto& Path : Paths)
	{
		const FString Record = Path + TEXT("|") + Hashes.FindChecked(Path) + TEXT("\n");
		FTCHARToUTF8 Utf8(*Record);
		Hash.Update(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
	}
	Hash.Final(); FSHAHash Digest; Hash.GetHash(Digest.Hash); Revision = Digest.ToString(); return true;
}

void VFXForgeNiagaraStackAudit::Register(FVFXForgeToolRegistry& Registry)
{
	FVFXForgeToolDefinition Tool;
	Tool.ToolsetName = TEXT("Niagara"); Tool.Name = TEXT("validate_niagara_stack");
	Tool.Description = TEXT("Kiểm tra stack và dependency native của một stage chính xác. Stage thuộc system dùng lịch sử native có ngữ cảnh system/emitter; báo riêng nguồn đã phân giải và giới hạn. AllScripts hoặc metadata thiếu vẫn chưa xác định. Không chứng nhận toàn bộ dataflow, renderer, runtime hay hình ảnh; không compile/save/reorder.");
	Tool.InputSchema = MakeShared<FJsonObject>();
	Tool.InputSchema->SetStringField(TEXT("type"), TEXT("object")); Tool.InputSchema->SetBoolField(TEXT("additionalProperties"), false);
	TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>(), Path = MakeShared<FJsonObject>();
	Path->SetStringField(TEXT("type"), TEXT("string")); Path->SetStringField(TEXT("description"), TEXT("Exact stage UNiagaraScript object path, not a module script or graph path."));
	Properties->SetObjectField(TEXT("script_path"), Path); Tool.InputSchema->SetObjectField(TEXT("properties"), Properties);
	AuditPagingSchema(Properties);
	Tool.InputSchema->SetArrayField(TEXT("required"), { MakeShared<FJsonValueString>(TEXT("script_path")) });
	Tool.Execute = FVFXForgeToolExecute::CreateStatic(&Validate);
	FString Error; if (!Registry.RegisterTool(Tool, Error)) UE_LOG(LogTemp, Error, TEXT("Stack audit registration: %s"), *Error);
	FVFXForgeToolDefinition SystemTool;
	SystemTool.ToolsetName=TEXT("Niagara"); SystemTool.Name=TEXT("validate_niagara_system_dependencies");
	SystemTool.Description=TEXT("Đọc dependency đã khai báo theo thứ tự system/emitter/particle và simulation stage. Báo riêng nguồn sự kiện, stack sự kiện và khai báo thuộc tính/binding renderer. Chưa chứng nhận toàn bộ dataflow, dữ liệu sự kiện, fallback renderer hoặc chất lượng hình ảnh. Không compile/save/reorder.");
	SystemTool.InputSchema=MakeShared<FJsonObject>(); SystemTool.InputSchema->SetStringField(TEXT("type"),TEXT("object")); SystemTool.InputSchema->SetBoolField(TEXT("additionalProperties"),false);
	auto SystemProps=MakeShared<FJsonObject>(), SystemPath=MakeShared<FJsonObject>();
	SystemPath->SetStringField(TEXT("type"),TEXT("string"));SystemPath->SetStringField(TEXT("description"),TEXT("Exact /Game/ UNiagaraSystem object path, not a stage script, graph or package alias."));
	SystemProps->SetObjectField(TEXT("asset_path"),SystemPath);
	AuditPagingSchema(SystemProps);
	SystemTool.InputSchema->SetObjectField(TEXT("properties"),SystemProps); SystemTool.InputSchema->SetArrayField(TEXT("required"),{MakeShared<FJsonValueString>(TEXT("asset_path"))});
	SystemTool.Execute=FVFXForgeToolExecute::CreateStatic(&ValidateSystem);
	if(!Registry.RegisterTool(SystemTool,Error)) UE_LOG(LogTemp,Error,TEXT("System dependency audit registration: %s"),*Error);
}

#if WITH_DEV_AUTOMATION_TESTS
TArray<FString> VFXForgeNiagaraStackAudit::ResolveReadVisitationsForTest(const UNiagaraGraph* Root,
	const TArray<const UEdGraphNode*>& Visits, const TArray<const UEdGraphPin*>& Reads,
	const TArray<FName>& Aliases, const TSet<FString>& SourcePaths)
{
	TArray<FString> Result; Result.SetNum(Reads.Num());
	if (Reads.Num() != Aliases.Num()) return Result;
	struct FTestHistory
	{
		using FReadHistory = FNiagaraParameterMapHistory::FReadHistory;
		TArray<TArray<FReadHistory>> PerVariableReadHistory;
		TArray<const UNiagaraNode*> MapNodeVisitations;
	};
	FTestHistory History; History.PerVariableReadHistory.SetNum(1);
	for (const auto* Node : Visits) History.MapNodeVisitations.Add(Cast<UNiagaraNode>(Node));
	for (int32 Index = 0; Index < Reads.Num(); ++Index)
		History.PerVariableReadHistory[0].AddDefaulted_GetRef().ReadPin = FNiagaraParameterMapHistory::FModuleScopedPin(Reads[Index], Aliases[Index]);
	TSet<const UNiagaraGraph*> Roots; Roots.Add(Root);
	const auto Paths = IndexVisitedReadPaths(History, Roots, SourcePaths);
	for (int32 Index = 0; Index < Reads.Num(); ++Index)
		if (const auto* Path = Paths.Find(&History.PerVariableReadHistory[0][Index])) Result[Index] = *Path;
	return Result;
}
TSharedRef<FJsonObject> VFXForgeNiagaraStackAudit::InspectReadBranchContextForTest(const UNiagaraGraph* Root, const FJsonObject& Row, int32& Work, TMap<FString, TSharedPtr<FJsonObject>>* Cache)
{
	return InspectReadBranchContext(Root, Row, Work, nullptr, nullptr, Cache);
}
TSharedRef<FJsonObject> VFXForgeNiagaraStackAudit::CompactBranchEvidenceForTest(const TSharedRef<FJsonObject>& Proof, TArray<TSharedPtr<FJsonValue>>& Evidence, TMap<FString, int32>& Index)
{
	return CompactBranchEvidence(Proof, Evidence, Index);
}
int32 VFXForgeNiagaraStackAudit::ResolveRootUsageForTest(const UNiagaraGraph* Root, const UEdGraphNode* Node, int32& Work)
{
	TMap<const UEdGraphNode*, int32> Usages;
	if (!Root || !BuildRootUsageMap(Root, Usages, Work)) return INDEX_NONE;
	const int32* Usage = Usages.Find(Node); return Usage ? *Usage : INDEX_NONE;
}
TSharedRef<FJsonObject> VFXForgeNiagaraStackAudit::InspectCallerStaticSelectorForTest(const UEdGraphNode* Node,
	const TArray<const UNiagaraNodeFunctionCall*>& Frames)
{
	return InspectCallerStaticSelector(Node, Frames);
}
bool VFXForgeNiagaraStackAudit::CustomHlslHasClosedValueContractForTest(const UNiagaraNodeFunctionCall* Node)
{ return CustomHlslHasClosedValueContract(Node); }
bool VFXForgeNiagaraStackAudit::FunctionHasNoLocalReferenceForTest(const UNiagaraNodeFunctionCall* Node, const FString& Variable, int32& Work)
{ return FunctionHasNoScopedReference(Node, Variable, Work); }
TSharedRef<FJsonObject> VFXForgeNiagaraStackAudit::InspectCompilerStaticSelectorForTest(const UEdGraphNode* Node,
	const UNiagaraSystem* System, const FVersionedNiagaraEmitterData* Emitter, ENiagaraScriptUsage Usage)
{
	return InspectCompilerStaticSelector(Node, System, Emitter, Usage);
}
void VFXForgeNiagaraStackAudit::ExpireSnapshotForTest(const FString& Token)
{
	if (auto* Snapshot = AuditSnapshots.Find(Token)) Snapshot->Created = FPlatformTime::Seconds() - 601;
}
void VFXForgeNiagaraStackAudit::OversizeSnapshotForTest(const FString& Token)
{
	if (auto* Snapshot = AuditSnapshots.Find(Token))
	{
		auto Record = MakeShared<FJsonObject>(); Record->SetStringField(TEXT("record_id"), TEXT("/oversize_test"));
		Record->SetStringField(TEXT("value"), FString::ChrN(70000, TCHAR('x')));
		Snapshot->Records = { MakeShared<FJsonValueObject>(Record) };
	}
}
void VFXForgeNiagaraStackAudit::PopulateSnapshotForTest(const FString& Token, int32 Count, int32 PayloadCharacters, bool Unicode)
{
	if (Count < 0 || Count > 256 || PayloadCharacters < 0 || PayloadCharacters > 70000) return;
	if (auto* Snapshot = AuditSnapshots.Find(Token))
	{
		Snapshot->Records.Reset();
		for (int32 Index = 0; Index < Count; ++Index)
		{
			auto Record = MakeShared<FJsonObject>(); Record->SetStringField(TEXT("record_id"), FString::Printf(TEXT("/page_boundary/%d"), Index));
			Record->SetStringField(TEXT("context_variable"), Index % 2 ? TEXT("Particles.Odd") : TEXT("Particles.Even"));
			Record->SetStringField(TEXT("value"), FString::ChrN(PayloadCharacters, Unicode ? TCHAR(0x1EBF) : TCHAR('x')));
			Snapshot->Records.Add(MakeShared<FJsonValueObject>(Record));
		}
		// Test-only page packing fixture; never label these records native analysis.
		Snapshot->Summary = MakeShared<FJsonObject>(); Snapshot->Summary->SetNumberField(TEXT("record_count"), Count);
		Snapshot->Summary->SetStringField(TEXT("analysis_scope"), TEXT("synthetic_page_boundary_fixture_not_native_dataflow_analysis"));
		Snapshot->Summary->SetBoolField(TEXT("complete_dataflow_certificate"), false);
	}
}
#endif

static bool ValidateStage(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result, bool UseEmbeddedContext)
{
	if (!IsInGameThread()) return Fail(Result, TEXT("GAME_THREAD_REQUIRED"));
	FString Path;
	if (!Input.IsValid() || Input->Values.Num() != 1 || !Input->HasTypedField<EJson::String>(TEXT("script_path")) || !Input->TryGetStringField(TEXT("script_path"), Path) || Path.IsEmpty() || Path.Len() > 2048)
		return Fail(Result, TEXT("INVALID_ARGUMENT"));
	UNiagaraScript* Script = LoadObject<UNiagaraScript>(nullptr, *Path);
	if (!Script || Script->GetPathName() != Path) return Fail(Result, TEXT("STAGE_SCRIPT_NOT_FOUND"));
	const auto UsagePhase = Phase(Script->GetUsage());
	if (UsagePhase == ENiagaraModuleDependencyUsage::None) return Fail(Result, TEXT("STAGE_SCRIPT_REQUIRED"));
	UNiagaraGraph* Graph = VFXForgeNiagaraStackAccess::GetGraphForSource(Script->GetLatestSource());
	if (!Graph) return Fail(Result, TEXT("GRAPH_UNAVAILABLE"));
	TArray<UNiagaraNodeOutput*> Outputs; Graph->GetNodesOfClass(Outputs);
	UNiagaraNodeOutput* Output = nullptr;
	for (auto* Candidate : Outputs)
	{
		if (Candidate && UNiagaraScript::IsEquivalentUsage(Candidate->GetUsage(), Script->GetUsage()) && Candidate->GetUsageId() == Script->GetUsageId())
		{
			if (Output) return Fail(Result, TEXT("AMBIGUOUS_STAGE_OUTPUT"));
			Output = Candidate;
		}
	}
	if (!Output) return Fail(Result, TEXT("STAGE_OUTPUT_NOT_FOUND"));
	const bool DirtyBefore = Script->GetOutermost()->IsDirty(), GraphDirtyBefore = Graph->GetOutermost()->IsDirty();
	TArray<UNiagaraNodeFunctionCall*> Modules;
	TSet<const UNiagaraNode*> Visited;
	const UNiagaraNode* Current = Output;
	while (Current)
	{
		if (Current->GetGraph() != Graph || Visited.Contains(Current)) return Fail(Result, TEXT("STACK_CYCLE_OR_FOREIGN_NODE"));
		Visited.Add(Current);
		if (Visited.Num() > 4096) return Fail(Result, TEXT("STACK_BUDGET_EXCEEDED"));
		const auto* Pin = VFXForgeNiagaraStackAccess::FindParameterMapInputPin(*Current);
		if (!Pin)
		{
			if (!Current->IsA<UNiagaraNodeInput>()) return Fail(Result, TEXT("STACK_CHAIN_INCOMPLETE"));
			break;
		}
		if (Pin->LinkedTo.Num() != 1 || !Pin->LinkedTo[0] || Pin->LinkedTo[0]->Direction != EGPD_Output) return Fail(Result, TEXT("STACK_CHAIN_INCOMPLETE"));
		Current = Cast<UNiagaraNode>(Pin->LinkedTo[0]->GetOwningNode());
		if (!Current) return Fail(Result, TEXT("STACK_CHAIN_UNSUPPORTED"));
		if (auto* Module = Cast<UNiagaraNodeFunctionCall>(const_cast<UNiagaraNode*>(Current))) Modules.Insert(Module, 0);
		if (Modules.Num() > 512) return Fail(Result, TEXT("STACK_BUDGET_EXCEEDED"));
	}
	TArray<TSharedPtr<FJsonValue>> Rows, Checks;
	bool Unknown = false;
	int32 Unmet = 0, Evaluated = 0, MetadataModules = 0;
	for (int32 Index = 0; Index < Modules.Num(); ++Index)
	{
		const auto* Node = Modules[Index];
		const auto* Data = Node->GetScriptData();
		const auto State = Node->GetDesiredEnabledState();
		TSharedRef<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("index"), Index); Row->SetStringField(TEXT("node_id"), Node->NodeGuid.ToString());
		Row->SetStringField(TEXT("script_path"), Node->FunctionScript ? Node->FunctionScript->GetPathName() : FString());
		Row->SetStringField(TEXT("selected_version"), Node->SelectedScriptVersion.ToString());
		Row->SetBoolField(TEXT("metadata_available"), Data != nullptr); Row->SetNumberField(TEXT("desired_enabled_state"), static_cast<int32>(State));
		Rows.Add(MakeShared<FJsonValueObject>(Row));
		if (State == ENodeEnabledState::Disabled) continue;
		if (State != ENodeEnabledState::Enabled || !Data) { Unknown = true; continue; }
		++MetadataModules;
		if (Data->RequiredDependencies.Num() > 128 || Data->ProvidedDependencies.Num() > 128) return Fail(Result, TEXT("DEPENDENCY_BUDGET_EXCEEDED"));
		for (const auto& Dependency : Data->RequiredDependencies)
		{
			if (!(Dependency.OnlyEvaluateInScriptUsage & (1 << static_cast<int32>(UsagePhase)))) continue;
			if (++Evaluated > 4096) return Fail(Result, TEXT("DEPENDENCY_BUDGET_EXCEEDED"));
			TSharedRef<FJsonObject> Check = MakeShared<FJsonObject>();
			Check->SetNumberField(TEXT("module_index"), Index); Check->SetStringField(TEXT("dependency_id"), Dependency.Id.ToString());
			Check->SetStringField(TEXT("required_version"), Dependency.RequiredVersion);
			FString Status = TEXT("unmet");
			if (Dependency.ScriptConstraint != ENiagaraModuleDependencyScriptConstraint::SameScript || Dependency.Id.IsNone()
				|| (Dependency.Type != ENiagaraModuleDependencyType::PreDependency && Dependency.Type != ENiagaraModuleDependencyType::PostDependency)) Status = TEXT("unknown");
			else
			{
				for (int32 ProviderIndex = 0; ProviderIndex < Modules.Num(); ++ProviderIndex)
				{
					if ((Dependency.Type == ENiagaraModuleDependencyType::PreDependency ? ProviderIndex >= Index : ProviderIndex <= Index)) continue;
					const auto* Provider = Modules[ProviderIndex]; const auto* ProviderData = Provider->GetScriptData();
					if (!ProviderData || Provider->GetDesiredEnabledState() == ENodeEnabledState::DevelopmentOnly) { if (Status != TEXT("satisfied")) Status = TEXT("unknown"); continue; }
					if (Provider->GetDesiredEnabledState() == ENodeEnabledState::Enabled && ProviderData->ProvidedDependencies.Contains(Dependency.Id)
						&& Dependency.IsVersionAllowed(ProviderData->Version))
					{
						Status = TEXT("satisfied"); Check->SetNumberField(TEXT("provider_index"), ProviderIndex); break;
					}
				}
			}
			Unknown |= Status == TEXT("unknown"); Unmet += Status == TEXT("unmet") ? 1 : 0;
			Check->SetStringField(TEXT("status"), Status); Checks.Add(MakeShared<FJsonValueObject>(Check));
		}
	}
	Result = MakeShared<FJsonObject>(); Result->SetBoolField(TEXT("success"), true);
	Result->SetStringField(TEXT("script_path"), Path); Result->SetStringField(TEXT("graph_path"), Graph->GetPathName());
	Result->SetStringField(TEXT("scope"), TEXT("native_declared_same_stage_module_dependencies_only"));
	Result->SetStringField(TEXT("status"), Unmet ? TEXT("unmet_declared_dependencies") : Unknown ? TEXT("unknown") : Evaluated ? TEXT("satisfied_declared_dependencies") : TEXT("no_applicable_declared_dependencies"));
	Result->SetBoolField(TEXT("read_only"), true); Result->SetBoolField(TEXT("art_accepted"), false);
	Result->SetBoolField(TEXT("unknown_checks_present"), Unknown);
	Result->SetBoolField(TEXT("variable_dataflow_checked"), false); Result->SetBoolField(TEXT("renderer_bindings_checked"), false);
	Result->SetNumberField(TEXT("unmet_count"), Unmet); Result->SetNumberField(TEXT("evaluated_count"), Evaluated); Result->SetNumberField(TEXT("metadata_module_count"), MetadataModules);
	Result->SetBoolField(TEXT("package_dirty_unchanged"), DirtyBefore == Script->GetOutermost()->IsDirty() && GraphDirtyBefore == Graph->GetOutermost()->IsDirty());
	Result->SetArrayField(TEXT("modules"), Rows); Result->SetArrayField(TEXT("checks"), Checks);
	Result->SetObjectField(TEXT("parameter_map_history"), ReadHistory(Script, Output));
	if (auto* System = UseEmbeddedContext ? Script->GetTypedOuter<UNiagaraSystem>() : nullptr)
		Result->SetObjectField(TEXT("system_parameter_map_history"), ReadEmbeddedStageHistory(*System, *Script));
	// Check after native analysis as well, not only before constructing the receipt.
	Result->SetBoolField(TEXT("package_dirty_unchanged"), DirtyBefore == Script->GetOutermost()->IsDirty() && GraphDirtyBefore == Graph->GetOutermost()->IsDirty());
	return true;
}

bool VFXForgeNiagaraStackAudit::Validate(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result)
{
	if (Input.IsValid() && Input->HasField(TEXT("report_mode"))) return PagedAudit(Input, Result, false);
	return ValidateStage(Input, Result, true);
}

bool VFXForgeNiagaraStackAudit::ValidateStages(const TArray<UNiagaraScript*>& Scripts,TSharedPtr<FJsonObject>& Result)
{
	if(!IsInGameThread()) return Fail(Result,TEXT("GAME_THREAD_REQUIRED"));
	if(Scripts.IsEmpty() || Scripts.Num()>32) return Fail(Result,TEXT("STAGE_BUDGET_EXCEEDED"));
	struct FEntry { UNiagaraNodeFunctionCall* Node; int32 Stage; ENiagaraScriptUsage Usage; };
	TArray<FEntry> Ordered; TArray<TSharedPtr<FJsonValue>> Stages,Checks;
	TSet<UNiagaraScript*> Seen;
	for(int32 StageIndex=0;StageIndex<Scripts.Num();++StageIndex)
	{
		auto* Script=Scripts[StageIndex];
		if(!Script || Seen.Contains(Script)) return Fail(Result,TEXT("STAGE_IDENTITY_UNAVAILABLE"));
		Seen.Add(Script); auto Request=MakeShared<FJsonObject>(); Request->SetStringField(TEXT("script_path"),Script->GetPathName());
		TSharedPtr<FJsonObject> StageResult;
		// ValidateSystem reads contextual history once after stage metadata. Do not
		// repeat the full native system traversal for every stage in this path.
		if(!ValidateStage(Request,StageResult,false)){StageResult->SetStringField(TEXT("script_path"),Script->GetPathName());StageResult->SetNumberField(TEXT("execution_stage_index"),StageIndex);Result=StageResult;return false;}
		StageResult->SetNumberField(TEXT("execution_stage_index"),StageIndex); Stages.Add(MakeShared<FJsonValueObject>(StageResult));
		auto* Graph=VFXForgeNiagaraStackAccess::GetGraphForSource(Script->GetLatestSource());
		for(const auto& Value:StageResult->GetArrayField(TEXT("modules")))
		{
			FGuid Id; if(!FGuid::Parse(Value->AsObject()->GetStringField(TEXT("node_id")),Id)) return Fail(Result,TEXT("MODULE_IDENTITY_UNAVAILABLE"));
			UNiagaraNodeFunctionCall* Node=nullptr;
			for(UEdGraphNode* Candidate:Graph->Nodes) if(Candidate && Candidate->NodeGuid==Id)
			{
				if(Node) return Fail(Result,TEXT("MODULE_IDENTITY_AMBIGUOUS")); Node=Cast<UNiagaraNodeFunctionCall>(Candidate);
			}
			if(!Node) return Fail(Result,TEXT("MODULE_IDENTITY_UNAVAILABLE"));
			Ordered.Add({Node,StageIndex,Script->GetUsage()});
			if(Ordered.Num()>2048) return Fail(Result,TEXT("STACK_BUDGET_EXCEEDED"));
		}
	}
	bool Unknown=false; int32 Unmet=0;
	for(int32 Index=0;Index<Ordered.Num();++Index)
	{
		const auto& Consumer=Ordered[Index]; const auto* Data=Consumer.Node->GetScriptData();
		if(Consumer.Node->GetDesiredEnabledState()==ENodeEnabledState::Disabled) continue;
		if(!Data || Consumer.Node->GetDesiredEnabledState()!=ENodeEnabledState::Enabled){Unknown=true;continue;}
		for(const auto& Dependency:Data->RequiredDependencies)
		{
			if(Dependency.ScriptConstraint!=ENiagaraModuleDependencyScriptConstraint::AllScripts || !(Dependency.OnlyEvaluateInScriptUsage & (1<<static_cast<int32>(Phase(Consumer.Usage))))) continue;
			if(Checks.Num()>=4096) return Fail(Result,TEXT("DEPENDENCY_BUDGET_EXCEEDED"));
			auto Check=MakeShared<FJsonObject>(); Check->SetNumberField(TEXT("consumer_index"),Index); Check->SetNumberField(TEXT("consumer_stage_index"),Consumer.Stage);
			Check->SetStringField(TEXT("dependency_id"),Dependency.Id.ToString()); Check->SetStringField(TEXT("required_version"),Dependency.RequiredVersion);
			FString Status=TEXT("unmet");
			if(Dependency.Id.IsNone() || (Dependency.Type!=ENiagaraModuleDependencyType::PreDependency && Dependency.Type!=ENiagaraModuleDependencyType::PostDependency)) Status=TEXT("unknown");
			else for(int32 ProviderIndex=0;ProviderIndex<Ordered.Num();++ProviderIndex)
			{
				if(Dependency.Type==ENiagaraModuleDependencyType::PreDependency ? ProviderIndex>=Index : ProviderIndex<=Index) continue;
				const auto* Provider=Ordered[ProviderIndex].Node; const auto* ProviderData=Provider->GetScriptData();
				if(Provider->GetDesiredEnabledState()==ENodeEnabledState::Disabled) continue;
				if(!ProviderData || Provider->GetDesiredEnabledState()!=ENodeEnabledState::Enabled){Status=TEXT("unknown");continue;}
				if(ProviderData->ProvidedDependencies.Contains(Dependency.Id) && Dependency.IsVersionAllowed(ProviderData->Version))
				{Status=TEXT("satisfied");Check->SetNumberField(TEXT("provider_index"),ProviderIndex);Check->SetNumberField(TEXT("provider_stage_index"),Ordered[ProviderIndex].Stage);break;}
			}
			Unknown|=Status==TEXT("unknown");Unmet+=Status==TEXT("unmet")?1:0;Check->SetStringField(TEXT("status"),Status);Checks.Add(MakeShared<FJsonValueObject>(Check));
		}
	}
	Result=MakeShared<FJsonObject>();Result->SetBoolField(TEXT("success"),true);
	Result->SetStringField(TEXT("cross_stage_status"),Unmet?TEXT("unmet_declared_dependencies"):Unknown?TEXT("unknown"):Checks.IsEmpty()?TEXT("no_applicable_declared_dependencies"):TEXT("satisfied_declared_dependencies"));
	Result->SetNumberField(TEXT("cross_stage_unmet_count"),Unmet);Result->SetBoolField(TEXT("cross_stage_unknown_checks_present"),Unknown);
	Result->SetArrayField(TEXT("stages"),Stages);Result->SetArrayField(TEXT("cross_stage_checks"),Checks);
	Result->SetBoolField(TEXT("variable_dataflow_checked"),false);Result->SetBoolField(TEXT("renderer_bindings_checked"),false);Result->SetBoolField(TEXT("art_accepted"),false);
	return true;
}

TSharedRef<FJsonObject> VFXForgeNiagaraStackAudit::InspectEventSource(const UNiagaraSystem& System, const FGuid& ConsumerId, const FNiagaraEventScriptProperties& Event)
{
	auto Row = MakeShared<FJsonObject>();
	const FGuid SourceId = Event.SourceEmitterID.IsValid() ? Event.SourceEmitterID : ConsumerId;
	Row->SetStringField(TEXT("consumer_emitter_handle_id"), ConsumerId.ToString());
	Row->SetStringField(TEXT("source_emitter_handle_id"), SourceId.ToString());
	Row->SetStringField(TEXT("event_name"), Event.SourceEventName.ToString());
	Row->SetBoolField(TEXT("self_source_default"), !Event.SourceEmitterID.IsValid());
	Row->SetStringField(TEXT("script_path"), Event.Script ? Event.Script->GetPathName() : FString());
	if (Event.Script) Row->SetStringField(TEXT("stage_usage_id"), Event.Script->GetUsageId().ToString());
	Row->SetNumberField(TEXT("execution_mode"), static_cast<int32>(Event.ExecutionMode));
	Row->SetBoolField(TEXT("event_payload_and_timing_verified"), false);
	const FNiagaraEmitterHandle* Source = nullptr;
	bool ConsumerExists = false, Ambiguous = false;
	for (const auto& Handle : System.GetEmitterHandles())
	{
		ConsumerExists |= Handle.GetId() == ConsumerId;
		if (Handle.GetId() == SourceId) { Ambiguous |= Source != nullptr; Source = &Handle; }
	}
	FString Classification = TEXT("unknown"), Reason = TEXT("Nguồn emitter tồn tại; chưa kiểm chứng bộ phát, kiểu dữ liệu và thời điểm nhận sự kiện.");
	if (!ConsumerId.IsValid() || !ConsumerExists || Ambiguous)
		Reason = TEXT("Danh tính emitter nhận hoặc emitter nguồn chưa xác định duy nhất.");
	else if (!Source || Event.SourceEventName.IsNone() || !Event.Script)
	{
		Classification = TEXT("proven_violation");
		Reason = !Source ? TEXT("Emitter nguồn không có trong hệ thống này.") : Event.SourceEventName.IsNone() ? TEXT("Tên sự kiện chưa được cấu hình.") : TEXT("Trình xử lý sự kiện không có script.");
	}
	else if (!Source->GetIsEnabled())
	{
		Classification = TEXT("warning"); Reason = TEXT("Emitter nguồn đang tắt; không suy ra được rằng sự kiện sẽ được phát.");
	}
	else if (Event.Script->GetUsage() != ENiagaraScriptUsage::ParticleEventScript)
	{
		Classification = TEXT("proven_violation"); Reason = TEXT("Script của trình xử lý không thuộc giai đoạn ParticleEventScript.");
	}
	Row->SetStringField(TEXT("classification"), Classification); Row->SetStringField(TEXT("reason"), Reason);
	if (Classification == TEXT("unknown") && Source && Event.Script && ConsumerExists && !Ambiguous && !Event.SourceEventName.IsNone())
	{
		auto Compiled = ReadCompiledEventContract(System, ConsumerId, Event); Row->SetObjectField(TEXT("compiled_contract"), Compiled);
		const FString CompiledClass = Compiled->GetStringField(TEXT("classification"));
		if (CompiledClass == TEXT("proven_violation") || CompiledClass == TEXT("warning"))
		{
			Row->SetStringField(TEXT("classification"), CompiledClass); FString CompiledReason;
			if (Compiled->TryGetStringField(TEXT("reason"), CompiledReason)) Row->SetStringField(TEXT("reason"), CompiledReason);
		}
	}
	Row->SetStringField(TEXT("inspection_location"), TEXT("Event Handler Options / Source / Event Name"));
	return Row;
}

TSharedRef<FJsonObject> VFXForgeNiagaraStackAudit::InspectExternalDeclaration(const UNiagaraSystem* System, const FNiagaraVariable& Variable)
{
	auto Row = MakeShared<FJsonObject>();
	Row->SetStringField(TEXT("variable"), Variable.GetName().ToString());
	Row->SetStringField(TEXT("type"), Variable.GetType().GetName());
	Row->SetBoolField(TEXT("declaration_verified"), false);
	Row->SetBoolField(TEXT("runtime_value_verified"), false);
	Row->SetStringField(TEXT("classification"), TEXT("unknown"));
	TArray<FNiagaraVariable> Declarations;
	const FString Name = Variable.GetName().ToString();
	if (Name.StartsWith(TEXT("User.")))
	{
		Row->SetStringField(TEXT("provider"), TEXT("system_exposed_parameters"));
		if (!System) { Row->SetStringField(TEXT("limitation"), TEXT("owning_system_context_unavailable")); return Row; }
		Row->SetStringField(TEXT("system_path"), System->GetPathName());
		System->GetExposedParameters().GetParameters(Declarations);
	}
	else if (Name.StartsWith(TEXT("Engine.")))
	{
		Row->SetStringField(TEXT("provider"), TEXT("native_engine_constant_registry"));
		Declarations = FNiagaraConstants::GetEngineConstants();
		Row->SetStringField(TEXT("limitation"), TEXT("execution_context_provider_not_runtime_verified"));
	}
	else { Row->SetStringField(TEXT("provider"), TEXT("not_external_namespace")); return Row; }
	if (Declarations.Num() > 4096) { Row->SetStringField(TEXT("limitation"), TEXT("external_declaration_budget_exceeded")); return Row; }
	int32 NameMatches = 0, TypeMatches = 0;
	for (const auto& Declaration : Declarations)
		if (Declaration.GetName() == Variable.GetName()) { ++NameMatches; TypeMatches += Declaration.GetType() == Variable.GetType() ? 1 : 0; }
	Row->SetNumberField(TEXT("name_matches"), NameMatches);
	Row->SetBoolField(TEXT("declaration_verified"), NameMatches == 1 && TypeMatches == 1);
	if (NameMatches == 1 && TypeMatches == 0)
	{
		Row->SetStringField(TEXT("classification"), TEXT("proven_violation"));
		Row->SetStringField(TEXT("reason"), TEXT("Khai báo nguồn cùng tên có kiểu khác biến đọc; cần kiểm tra pin và khai báo tham số."));
	}
	else if (NameMatches != 1)
		Row->SetStringField(TEXT("reason"), TEXT("Không tìm được khai báo nguồn duy nhất; không suy ra thiếu nguồn chỉ từ namespace hoặc bỏ qua default."));
	else Row->SetStringField(TEXT("reason"), TEXT("Đã đối chiếu khai báo nguồn đúng tên và kiểu; chưa chứng nhận giá trị runtime hoặc thứ tự ưu tiên với default."));
	return Row;
}

TSharedRef<FJsonObject> VFXForgeNiagaraStackAudit::InspectEventRegisters(const FString& Hlsl, const FString& Dataset,
	const TArray<TSharedPtr<FJsonValue>>& Fields, bool Read, int32 DatasetSlot)
{
	auto Report = MakeShared<FJsonObject>(); Report->SetBoolField(TEXT("register_layout_verified"), false);
	Report->SetBoolField(TEXT("vm_execution_verified"), false); Report->SetStringField(TEXT("classification"), TEXT("unknown"));
	Report->SetStringField(TEXT("scope"), TEXT("retained_current_native_cpu_translation_component_registers_not_vm_execution"));
	auto Refuse = [&](const TCHAR* Reason) { Report->SetStringField(TEXT("limitation"), Reason); return Report; };
	if (Hlsl.IsEmpty()) return Refuse(TEXT("compiled_cpu_translation_not_retained_no_implicit_compile"));
	if (Hlsl.Len() > 1048576 || Dataset.Len() > 512 || Fields.IsEmpty() || Fields.Num() > 128 || DatasetSlot < 1 || DatasetSlot > 32)
		return Refuse(TEXT("event_register_translation_or_field_budget_exceeded"));
	// Native DefineDataSetReadFunction uses nonadvancing input at dataset slot 1.
	// DefineDataSetWriteFunction emits one incrementing slot per WriteDataSets entry.
	const FString Signature = Read ? TEXT("void ReadDataSets(inout FSimulationContext Context)") : TEXT("void WriteDataSets(inout FSimulationContext Context)");
	const int32 Start = Hlsl.Find(Signature, ESearchCase::CaseSensitive);
	if (Start == INDEX_NONE || Hlsl.Find(Signature, ESearchCase::CaseSensitive, ESearchDir::FromStart, Start + Signature.Len()) != INDEX_NONE)
		return Refuse(TEXT("compiled_event_function_identity_unavailable_or_ambiguous"));
	const int32 Open = Hlsl.Find(TEXT("{"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Start + Signature.Len());
	if (Open == INDEX_NONE) return Refuse(TEXT("compiled_event_function_body_unavailable"));
	int32 Depth = 1, End = Open + 1;
	for (; End < Hlsl.Len() && End - Open <= 65536 && Depth; ++End)
	{
		if (Hlsl[End] == TCHAR('{')) ++Depth; else if (Hlsl[End] == TCHAR('}')) --Depth;
		if (Depth > 8) return Refuse(TEXT("compiled_event_function_nesting_not_supported"));
	}
	if (Depth || End - Open > 65536) return Refuse(TEXT("compiled_event_function_body_budget_or_unclosed"));
	FString Body = Hlsl.Mid(Open + 1, End - Open - 2); Body.ReplaceInline(TEXT("\r"), TEXT(""));
	TArray<FString> Lines; Body.ParseIntoArrayLines(Lines, false);
	for (FString& Line : Lines) Line.TrimStartAndEndInline();
	TSet<FString> Names, Expected; TArray<TSharedPtr<FJsonValue>> Registers;
	int32 FloatOffset = 0, IntOffset = 0;
	for (const auto& FieldValue : Fields)
	{
		if (!FieldValue.IsValid() || FieldValue->Type != EJson::Object) return Refuse(TEXT("event_register_field_identity_invalid"));
		const auto Field = FieldValue->AsObject(); FString Name, Type;
		if (!Field->TryGetStringField(TEXT("variable"), Name) || !Field->TryGetStringField(TEXT("type"), Type) || Name.IsEmpty() || Name.Len() > 512 || Names.Contains(Name))
			return Refuse(TEXT("event_register_field_identity_invalid_or_duplicate"));
		Names.Add(Name);
		TArray<FString> Components; FString Operation = TEXT("Float"), Buffer = TEXT("float");
		if (Type == TEXT("NiagaraFloat")) Components.Add(TEXT(""));
		else if (Type == TEXT("NiagaraInt32") || Type == TEXT("NiagaraBool"))
		{ Components.Add(TEXT("")); Operation = Type == TEXT("NiagaraBool") ? TEXT("Bool") : TEXT("Int"); Buffer = TEXT("int32"); }
		else if (Type == TEXT("Vector2f")) Components = {TEXT(".x"), TEXT(".y")};
		else if (Type == TEXT("Vector3f")) Components = {TEXT(".x"), TEXT(".y"), TEXT(".z")};
		else if (Type == TEXT("Vector4f")) Components = {TEXT(".x"), TEXT(".y"), TEXT(".z"), TEXT(".w")};
		else if (Type == TEXT("LinearColor")) Components = {TEXT(".r"), TEXT(".g"), TEXT(".b"), TEXT(".a")};
		else if (Type == TEXT("NiagaraID")) { Components = {TEXT(".Index"), TEXT(".AcquireTag")}; Operation = TEXT("Int"); Buffer = TEXT("int32"); }
		else return Refuse(TEXT("event_register_component_type_adapter_not_supported"));
		for (const FString& Component : Components)
		{
			const int32 Register = Buffer == TEXT("float") ? FloatOffset++ : IntOffset++;
			const FString Symbol = TEXT("Context.") + Dataset + (Read ? TEXT("Read.") : TEXT("Write.")) + Name + Component;
			const FString Statement = Read
				? FString::Printf(TEXT("%s = InputDataNoadvance%s(%d, %d);"), *Symbol, *Operation, DatasetSlot, Register)
				: FString::Printf(TEXT("OutputData%s(%d, %d, TmpWriteIndex, %s);"), *Operation, DatasetSlot, Register, *Symbol);
			int32 Matches = 0; for (const auto& Line : Lines) if (Line == Statement) ++Matches;
			if (Matches != 1) { Report->SetStringField(TEXT("field"), Name); Report->SetStringField(TEXT("component"), Component); return Refuse(TEXT("compiled_event_component_register_statement_not_exact_or_unique")); }
			Expected.Add(Statement);
			auto Row = MakeShared<FJsonObject>(); Row->SetStringField(TEXT("variable"), Name); Row->SetStringField(TEXT("type"), Type);
			Row->SetStringField(TEXT("component"), Component); Row->SetStringField(TEXT("buffer"), Buffer);
			Row->SetNumberField(TEXT("register_index"), Register); Row->SetNumberField(TEXT("dataset_slot"), DatasetSlot);
			Registers.Add(MakeShared<FJsonValueObject>(Row));
		}
	}
	// Refuse extra reads in the function or extra writes to this dataset slot.
	// Never certify only a matching subset of a larger compiled payload.
	for (const auto& Line : Lines)
	{
		const bool Relevant = Read ? Line.Contains(TEXT("InputData"))
			: Line.StartsWith(TEXT("OutputData")) && Line.Contains(FString::Printf(TEXT("(%d,"), DatasetSlot));
		if (Relevant && !Expected.Contains(Line)) return Refuse(TEXT("compiled_event_unaccounted_component_access"));
	}
	Report->SetArrayField(TEXT("component_registers"), Registers);
	Report->SetNumberField(TEXT("float_component_count"), FloatOffset); Report->SetNumberField(TEXT("int32_component_count"), IntOffset);
	Report->SetBoolField(TEXT("register_layout_verified"), true); Report->SetStringField(TEXT("classification"), TEXT("informational"));
	Report->SetStringField(TEXT("limitation"), TEXT("generated_cpu_register_layout_verified_not_vm_execution_or_runtime_delivery"));
	return Report;
}

TSharedRef<FJsonObject> VFXForgeNiagaraStackAudit::CompareEventPayload(const TArray<TSharedPtr<FJsonValue>>& Sender, const TArray<TSharedPtr<FJsonValue>>& Receiver)
{
	auto Report = MakeShared<FJsonObject>();
	Report->SetNumberField(TEXT("sender_field_count"), Sender.Num());
	Report->SetNumberField(TEXT("receiver_field_count"), Receiver.Num());
	Report->SetBoolField(TEXT("native_mapping_compatibility_verified"), false);
	Report->SetBoolField(TEXT("runtime_delivery_verified"), false);
	TArray<TSharedPtr<FJsonValue>> Differences;
	bool Same = !Receiver.IsEmpty() && Sender.Num() == Receiver.Num();
	if (Sender.Num() > 4096 || Receiver.Num() > 4096)
	{
		Report->SetBoolField(TEXT("exact_ordered_layout_match"), false);
		Report->SetStringField(TEXT("limitation"), TEXT("event_payload_budget_exceeded"));
		Report->SetArrayField(TEXT("differences"), Differences);
		return Report;
	}
	for (int32 Index = 0; Index < FMath::Max(Sender.Num(), Receiver.Num()); ++Index)
	{
		FString SourceName, SourceType, TargetName, TargetType;
		auto Read = [](const TSharedPtr<FJsonValue>& Value, FString& Name, FString& Type)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			return Value.IsValid() && Value->TryGetObject(Object) && Object && Object->IsValid()
				&& (*Object)->TryGetStringField(TEXT("variable"), Name) && !Name.IsEmpty()
				&& (*Object)->TryGetStringField(TEXT("type"), Type) && !Type.IsEmpty();
		};
		const bool SourceValid = Sender.IsValidIndex(Index) && Read(Sender[Index], SourceName, SourceType);
		const bool TargetValid = Receiver.IsValidIndex(Index) && Read(Receiver[Index], TargetName, TargetType);
		if (SourceValid && TargetValid && SourceName == TargetName && SourceType == TargetType) continue;
		Same = false;
		auto Difference = MakeShared<FJsonObject>();
		Difference->SetNumberField(TEXT("field_index"), Index);
		Difference->SetStringField(TEXT("sender_variable"), SourceName);
		Difference->SetStringField(TEXT("sender_type"), SourceType);
		Difference->SetStringField(TEXT("receiver_variable"), TargetName);
		Difference->SetStringField(TEXT("receiver_type"), TargetType);
		Difference->SetStringField(TEXT("reason"), !Sender.IsValidIndex(Index) ? TEXT("receiver_field_without_sender_slot")
			: !Receiver.IsValidIndex(Index) ? TEXT("sender_field_without_receiver_slot")
			: !SourceValid || !TargetValid ? TEXT("field_identity_or_type_unavailable")
			: SourceName != TargetName ? TEXT("field_name_or_order_differs") : TEXT("field_type_differs"));
		Differences.Add(MakeShared<FJsonValueObject>(Difference));
	}
	Report->SetBoolField(TEXT("exact_ordered_layout_match"), Same);
	Report->SetArrayField(TEXT("differences"), Differences);
	Report->SetStringField(TEXT("scope"), TEXT("ordered_field_identity_and_type_only_not_native_mapping_or_runtime"));
	return Report;
}

namespace
{
TSharedRef<FJsonObject> InspectExpressionDependencies(const FNiagaraVariable& Variable, const UEdGraphPin* DefaultPin,
	const UNiagaraScriptVariable* Metadata, TFunction<const UEdGraphPin*(const UEdGraphPin*, const TArray<const UNiagaraNodeFunctionCall*>&, FExpressionWriterContext&, FString&)> ResolveRead,
	const TArray<const UNiagaraNodeFunctionCall*>& InitialCalls)
{
	auto Report = MakeShared<FJsonObject>();
	Report->SetBoolField(TEXT("custom_dependencies_verified"), false);
	Report->SetBoolField(TEXT("whole_source_chain_verified"), false);
	Report->SetBoolField(TEXT("runtime_value_verified"), false);
	Report->SetStringField(TEXT("classification"), TEXT("unknown"));
	Report->SetStringField(TEXT("scope"), ResolveRead ? TEXT("float_expression_and_exact_same_call_map_reads_not_translator_precedence")
		: TEXT("float_literal_add_mul_reroute_dependencies_not_expression_evaluation_or_read_precedence"));
	if (!Metadata || Metadata->DefaultMode != ENiagaraDefaultMode::Custom || !DefaultPin || DefaultPin->Direction != EGPD_Input
		|| Metadata->Variable.GetType() != Variable.GetType())
	{ Report->SetStringField(TEXT("limitation"), TEXT("custom_default_occurrence_or_metadata_unavailable")); return Report; }
	if (Variable.GetType() != FNiagaraTypeDefinition::GetFloatDef())
	{ Report->SetStringField(TEXT("limitation"), TEXT("custom_default_type_not_supported")); return Report; }
	Report->SetStringField(TEXT("default_pin_id"), DefaultPin->PinId.ToString());
	// Reuse the strict typed literal adapter for actual unlinked expression inputs.
	// This transient metadata describes the leaf pin, never changes source metadata.
	TStrongObjectPtr<UNiagaraScriptVariable> LiteralMetadata(NewObject<UNiagaraScriptVariable>(GetTransientPackage()));
	LiteralMetadata->Variable = Variable; LiteralMetadata->DefaultMode = ENiagaraDefaultMode::Value;
	const auto* Graph = DefaultPin->GetOwningNode()->GetGraph();
	if (InitialCalls.Num() > 8)
	{ Report->SetStringField(TEXT("limitation"), TEXT("custom_initial_call_context_budget_exceeded")); return Report; }
	if (!InitialCalls.IsEmpty())
	{
		const auto* ContextGraph = InitialCalls[0] ? InitialCalls[0]->GetGraph() : nullptr;
		Graph = ContextGraph; TSet<const UEdGraph*> ContextGraphs; ContextGraphs.Add(ContextGraph);
		for (const auto* Call : InitialCalls)
		{
			const auto* Body = SelectedCallGraph(Call);
			if (!ContextGraph || !Call || Call->GetGraph() != ContextGraph || !Body || Body->Nodes.Num() > 128
				|| Call->GetDesiredEnabledState() != ENodeEnabledState::Enabled || ContextGraphs.Contains(Body)
				|| (Call->GetCalledUsage() != ENiagaraScriptUsage::Function && Call->GetCalledUsage() != ENiagaraScriptUsage::Module))
			{ Report->SetStringField(TEXT("limitation"), TEXT("custom_initial_call_context_identity_usage_or_budget_unverified")); return Report; }
			ContextGraphs.Add(Body); ContextGraph = Body;
		}
		if (ContextGraph != DefaultPin->GetOwningNode()->GetGraph())
		{ Report->SetStringField(TEXT("limitation"), TEXT("custom_initial_call_context_root_pin_mismatch")); return Report; }
	}
	TSet<const UEdGraphPin*> Active; TSet<const UEdGraphNode*> Nodes;
	TArray<const UNiagaraNodeFunctionCall*> Calls = InitialCalls;
	TArray<TSharedPtr<FJsonValue>> FunctionEvidence;
	TArray<TSharedPtr<FJsonValue>> Evidence;
	TArray<TSharedPtr<FJsonValue>> ReadEvidence;
	FString Limitation; int32 Edges = 0; const UEdGraphPin* LastPin = nullptr;
	TFunction<bool(const UEdGraphPin*, int32)> Visit;
	Visit = [&](const UEdGraphPin* Pin, int32 Depth)
	{
		LastPin = Pin;
		if (Depth > 64 || Nodes.Num() > 128 || ++Edges > 256) { Limitation = TEXT("custom_dependency_budget_exceeded"); return false; }
		const auto* CurrentGraph = Calls.IsEmpty() ? Graph : SelectedCallGraph(Calls.Last());
		if (!Pin || !Pin->GetOwningNode() || Pin->GetOwningNode()->GetGraph() != CurrentGraph || Pin->bOrphanedPin
			|| UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) != Variable.GetType())
		{ Limitation = TEXT("custom_dependency_invalid_foreign_or_type_mismatch"); return false; }
		if (Active.Contains(Pin)) { Limitation = TEXT("custom_dependency_cycle"); return false; }
		Active.Add(Pin); ON_SCOPE_EXIT { Active.Remove(Pin); };
		Nodes.Add(Pin->GetOwningNode());
		if (Nodes.Num() > 128) { Limitation = TEXT("custom_dependency_budget_exceeded"); return false; }
		if (Pin->Direction == EGPD_Input)
		{
			if (Pin->LinkedTo.IsEmpty())
			{
				if (!VFXForgeNiagaraStackAudit::InspectScalarDefault(Variable, Pin, LiteralMetadata.Get())->GetBoolField(TEXT("value_default_verified")))
				{ Limitation = TEXT("custom_dependency_invalid_or_ignored_literal"); return false; }
				auto Leaf = MakeShared<FJsonObject>(); Leaf->SetStringField(TEXT("node_id"), Pin->GetOwningNode()->NodeGuid.ToString());
				Leaf->SetStringField(TEXT("pin_id"), Pin->PinId.ToString()); Leaf->SetStringField(TEXT("literal"), Pin->DefaultValue);
				Evidence.Add(MakeShared<FJsonValueObject>(Leaf));
			}
			else
			{
				const auto* Link = Pin->LinkedTo[0];
				if (Pin->LinkedTo.Num() != 1 || !Link || Link->Direction != EGPD_Output || !Link->LinkedTo.Contains(Pin))
				{ Limitation = TEXT("custom_dependency_ambiguous_or_nonreciprocal_link"); return false; }
				if (!Visit(Link, Depth + 1)) return false;
			}
		}
		else
		{
			const auto* Node = Cast<UNiagaraNode>(Pin->GetOwningNode());
			if (!Node || Node->GetDesiredEnabledState() != ENodeEnabledState::Enabled)
			{ Limitation = TEXT("custom_dependency_disabled_or_unsupported_node"); return false; }
			Report->SetStringField(TEXT("last_node_id"), Node->NodeGuid.ToString());
			Report->SetStringField(TEXT("last_pin_id"), Pin->PinId.ToString());
			if (const auto* Call = Cast<UNiagaraNodeFunctionCall>(Node))
			{
				const auto* Body = SelectedCallGraph(Call);
				if (!Call->FunctionScript || Call->FunctionScript->GetUsage() != ENiagaraScriptUsage::Function
					|| !Body || Calls.Num() >= 8 || Calls.Contains(Call) || Body == Graph)
				{ Limitation = TEXT("custom_function_context_recursive_or_unsupported"); return false; }
				// Bound and preflight every body edge, including disconnected nodes,
				// before descending. Do not evaluate switches or execute native/HLSL calls.
				TMap<const UEdGraphNode*, uint8> Colors; int32 BodyEdges = 0;
				TFunction<bool(const UEdGraphNode*)> Safe;
				Safe = [&](const UEdGraphNode* Candidate)
				{
					if (!Candidate || Candidate->GetGraph() != Body || Candidate->Pins.Num() > 128) return false;
					if (Colors.FindRef(Candidate) == 1) return false;
					if (Colors.FindRef(Candidate) == 2) return true;
					Colors.Add(Candidate, 1);
					for (const auto* Input : Candidate->Pins)
					{
						if (!Input || Input->bOrphanedPin) return false;
						if (Input->Direction != EGPD_Input) continue;
						for (const auto* Link : Input->LinkedTo)
							if (++BodyEdges > 256 || !Link || Link->Direction != EGPD_Output || !Link->LinkedTo.Contains(Input)
								|| !Safe(Link->GetOwningNode())) return false;
					}
					Colors.Add(Candidate, 2); return true;
				};
				if (Body->Nodes.Num() > 128) { Limitation = TEXT("custom_function_graph_budget_exceeded"); return false; }
				for (const UEdGraphNode* Candidate : Body->Nodes)
					if (!Safe(Candidate)) { Limitation = TEXT("custom_function_graph_cycle_invalid_or_over_budget"); return false; }
				const UNiagaraNodeOutput* Output = nullptr; int32 OutputCount = 0, CallOutputs = 0;
				for (const UEdGraphNode* Candidate : Body->Nodes)
					if (const auto* Out = Cast<UNiagaraNodeOutput>(Candidate)) { Output = Out; ++OutputCount; }
				for (const auto* Candidate : Call->Pins) if (Candidate && Candidate->Direction == EGPD_Output) ++CallOutputs;
				if (OutputCount != 1 || CallOutputs != 1 || !Output || Output->GetUsage() != ENiagaraScriptUsage::Function
					|| Output->Outputs.Num() != 1 || Output->Outputs[0].GetName() != Pin->PinName
					|| Output->Outputs[0].GetType() != Variable.GetType() || Output->Pins.Num() != 1)
				{ Limitation = TEXT("custom_function_output_identity_or_type_unsupported"); return false; }
				auto Boundary = MakeShared<FJsonObject>(); Boundary->SetStringField(TEXT("call_node_id"), Call->NodeGuid.ToString());
				Boundary->SetStringField(TEXT("selected_script_version"), Call->SelectedScriptVersion.ToString());
				Boundary->SetStringField(TEXT("function_graph_path"), Body->GetPathName());
				Boundary->SetNumberField(TEXT("call_depth"), Calls.Num() + 1);
				FString CallPath = TEXT("/"); for (const auto* Parent : Calls) CallPath += Parent->NodeGuid.ToString() + TEXT("/");
				Boundary->SetStringField(TEXT("relative_call_path_guids"), CallPath + Call->NodeGuid.ToString() + TEXT("/"));
				FunctionEvidence.Add(MakeShared<FJsonValueObject>(Boundary));
				Calls.Add(Call); const bool Valid = Visit(Output->Pins[0], Depth + 1); Calls.Pop();
				if (!Valid) return false;
			}
			else if (const auto* Input = Cast<UNiagaraNodeInput>(Node))
			{
				if (Calls.IsEmpty() || Input->Usage != ENiagaraInputNodeUsage::Parameter || !Input->IsRequired()
					|| Input->CanAutoBind() || Input->Input.GetType() != Variable.GetType() || Input->Pins.Num() != 1 || Input->Pins[0] != Pin)
				{ Limitation = TEXT("custom_function_input_optional_autobind_or_context_unsupported"); return false; }
				const auto* ParentCall = Calls.Last(); const UEdGraphPin* Argument = nullptr; int32 Matches = 0;
				for (const auto* Candidate : ParentCall->Pins)
					if (Candidate && Candidate->Direction == EGPD_Input && Candidate->PinName == Input->Input.GetName())
					{ Argument = Candidate; ++Matches; }
				if (Matches != 1 || !Argument || UEdGraphSchema_Niagara::PinToTypeDefinition(Argument) != Variable.GetType())
				{ Limitation = TEXT("custom_function_argument_identity_or_type_unresolved"); return false; }
				Calls.Pop(); const bool Valid = Visit(Argument, Depth + 1); Calls.Add(ParentCall);
				if (!Valid) return false;
			}
			else if (Node->GetClass()->GetFName() == TEXT("NiagaraNodeReroute"))
			{
				if (Node->Pins.Num() != 2 || Node->Pins[1] != Pin || !Node->Pins[0] || Node->Pins[0]->Direction != EGPD_Input)
				{ Limitation = TEXT("custom_reroute_contract_mismatch"); return false; }
				if (!Visit(Node->Pins[0], Depth + 1)) return false;
			}
			else if (Node->GetClass()->GetFName() == TEXT("NiagaraNodeParameterMapGet") && ResolveRead)
			{
				FExpressionWriterContext WriterContext; const auto* Writer = ResolveRead(Pin, Calls, WriterContext, Limitation);
				if (WriterContext.ExternalSource.IsValid())
				{
					auto Dependency = MakeShared<FJsonObject>(); Dependency->SetStringField(TEXT("variable"), Pin->PinName.ToString());
					Dependency->SetStringField(TEXT("read_node_id"), Node->NodeGuid.ToString()); Dependency->SetStringField(TEXT("read_pin_id"), Pin->PinId.ToString());
					Dependency->SetStringField(TEXT("writer_kind"), TEXT("native_external_provider_dependency"));
					Dependency->SetObjectField(TEXT("external_source"), WriterContext.ExternalSource); ReadEvidence.Add(MakeShared<FJsonValueObject>(Dependency));
					return WriterContext.ExternalSource->GetBoolField(TEXT("read_source_resolved"));
				}
				if (WriterContext.DataSetSource.IsValid())
				{
					auto Dependency = MakeShared<FJsonObject>(); Dependency->SetStringField(TEXT("variable"), Pin->PinName.ToString());
					Dependency->SetStringField(TEXT("read_node_id"), Node->NodeGuid.ToString()); Dependency->SetStringField(TEXT("read_pin_id"), Pin->PinId.ToString());
					Dependency->SetStringField(TEXT("writer_kind"), TEXT("native_input_dataset_dependency"));
					Dependency->SetStringField(TEXT("provenance"), TEXT("exact_native_root_map_read_current_typed_dataset_provider"));
					Dependency->SetObjectField(TEXT("dataset_source"), WriterContext.DataSetSource); ReadEvidence.Add(MakeShared<FJsonValueObject>(Dependency));
					return WriterContext.DataSetSource->GetBoolField(TEXT("read_source_resolved"));
				}
				if (!Writer) return false;
				auto Dependency = MakeShared<FJsonObject>();
				Dependency->SetStringField(TEXT("read_node_id"), Node->NodeGuid.ToString());
				Dependency->SetStringField(TEXT("read_pin_id"), Pin->PinId.ToString());
				Dependency->SetStringField(TEXT("variable"), Pin->PinName.ToString());
				Dependency->SetStringField(TEXT("writer_node_id"), Writer->GetOwningNode()->NodeGuid.ToString());
				Dependency->SetStringField(TEXT("writer_pin_id"), Writer->PinId.ToString());
				const bool BoundLiteral = WriterContext.BindingSource.IsValid() && WriterContext.BindingSource->GetBoolField(TEXT("binding_prior_literal_write_verified"));
				Dependency->SetStringField(TEXT("writer_kind"), WriterContext.BindingSource.IsValid() ? (BoundLiteral ? TEXT("native_binding_literal_dependency") : TEXT("native_binding_expression_dependency")) : Writer->GetOwningNode()->GetClass()->GetFName() == TEXT("NiagaraNodeParameterMapGet")
					? TEXT("native_read_default_dependency") : TEXT("native_map_set_dependency"));
				FString CallPath = TEXT("/"); for (const auto* Parent : Calls) CallPath += Parent->NodeGuid.ToString() + TEXT("/");
				Dependency->SetStringField(TEXT("relative_call_path_guids"), CallPath);
				FString WriterPath = TEXT("/"); for (const auto* Frame : WriterContext.Calls) WriterPath += Frame->NodeGuid.ToString() + TEXT("/");
				Dependency->SetStringField(TEXT("writer_relative_call_path_guids"), WriterPath);
				Dependency->SetNumberField(TEXT("map_argument_boundaries_crossed"), WriterContext.InputBoundaries);
				Dependency->SetNumberField(TEXT("map_output_boundaries_crossed"), WriterContext.OutputBoundaries);
				if (WriterContext.BindingSource.IsValid()) Dependency->SetObjectField(BoundLiteral ? TEXT("binding_literal_source") : TEXT("binding_writer_source"), WriterContext.BindingSource);
				Dependency->SetStringField(TEXT("provenance"), WriterContext.BindingSource.IsValid() ? (BoundLiteral ? TEXT("exact_native_binding_target_and_upstream_literal_writer") : TEXT("exact_native_binding_target_and_upstream_writer_shared_traversal")) : Writer->GetOwningNode()->GetClass()->GetFName() == TEXT("NiagaraNodeParameterMapGet") ? TEXT("exact_native_read_default_pair_and_source_metadata")
					: WriterContext.OutputBoundaries > 0 ? TEXT("exact_native_previous_writer_and_verified_function_map_output_edges")
					: WriterContext.InputBoundaries > 0 ? TEXT("exact_native_previous_writer_and_verified_caller_map_argument_edges") : TEXT("exact_native_read_previous_map_set_same_call_context"));
				TArray<TSharedPtr<FJsonValue>> WriterFrames;
				for (const auto* Frame : WriterContext.Calls)
				{
					auto Context = MakeShared<FJsonObject>(); Context->SetStringField(TEXT("call_node_id"), Frame->NodeGuid.ToString());
					Context->SetStringField(TEXT("selected_script_version"), Frame->SelectedScriptVersion.ToString());
					Context->SetNumberField(TEXT("script_usage"), static_cast<int32>(Frame->GetCalledUsage()));
					Context->SetStringField(TEXT("function_graph_path"), SelectedCallGraph(Frame)->GetPathName()); WriterFrames.Add(MakeShared<FJsonValueObject>(Context));
				}
				Dependency->SetArrayField(TEXT("writer_function_contexts"), WriterFrames);
				Dependency->SetArrayField(TEXT("map_output_selections"), WriterContext.OutputSelections);
				ReadEvidence.Add(MakeShared<FJsonValueObject>(Dependency));
				const auto SavedCalls = Calls; Calls = WriterContext.Calls;
				const bool Valid = Visit(Writer, Depth + 1); Calls = SavedCalls;
				if (!Valid) return false;
				if (WriterContext.BindingSource.IsValid()) Dependency->SetBoolField(TEXT("binding_writer_dependencies_verified"), true);
			}
			else if (const auto* Op = Cast<UNiagaraNodeOp>(Node))
			{
				if ((Op->OpName != TEXT("Numeric::Add") && Op->OpName != TEXT("Numeric::Mul")) || Op->bAllStatic || !Op->AddedPins.IsEmpty())
				{ Limitation = TEXT("custom_operation_not_supported"); return false; }
				TArray<const UEdGraphPin*> RealPins;
				for (const auto* Candidate : Op->Pins)
				{
					if (!Candidate) { Limitation = TEXT("custom_operation_pin_contract_mismatch"); return false; }
					// Mirrors native IsAddPin; the editor helper itself is not exported.
					if (Candidate->PinType.PinCategory == UEdGraphSchema_Niagara::PinCategoryMisc && Candidate->PinType.PinSubCategory == TEXT("DynamicAddPin")) continue;
					RealPins.Add(Candidate);
				}
				if (RealPins.Num() != 3 || RealPins[0]->Direction != EGPD_Input || RealPins[1]->Direction != EGPD_Input
					|| RealPins[0]->PinName != TEXT("A") || RealPins[1]->PinName != TEXT("B") || RealPins[2] != Pin || Pin->PinName != TEXT("Result"))
				{ Limitation = TEXT("custom_operation_pin_contract_mismatch"); return false; }
				if (!Visit(RealPins[0], Depth + 1) || !Visit(RealPins[1], Depth + 1)) return false;
			}
			else { Limitation = TEXT("custom_node_semantics_not_supported"); return false; }
		}
		return true;
	};
	const bool Verified = Visit(DefaultPin, 0);
	if (!Verified && LastPin && LastPin->GetOwningNode())
	{
		Report->SetStringField(TEXT("failure_node_id"), LastPin->GetOwningNode()->NodeGuid.ToString());
		Report->SetStringField(TEXT("failure_pin_id"), LastPin->PinId.ToString());
	}
	Report->SetBoolField(TEXT("custom_dependencies_verified"), Verified);
	Report->SetNumberField(TEXT("visited_nodes"), Nodes.Num()); Report->SetNumberField(TEXT("checked_pin_steps"), Edges);
	Report->SetArrayField(TEXT("literal_dependencies"), Evidence);
	Report->SetArrayField(TEXT("parameter_read_dependencies"), ReadEvidence);
	Report->SetArrayField(TEXT("function_dependencies"), FunctionEvidence);
	Report->SetStringField(TEXT("limitation"), Verified ? TEXT("custom_dependencies_resolved_read_precedence_and_expression_value_not_verified") : Limitation);
	Report->SetStringField(TEXT("reason"), ResolveRead
		? TEXT("Đối chiếu dependency float và writer tại đúng read native cùng đường map/ngữ cảnh gọi; không xác nhận ưu tiên nguồn của translator hoặc giá trị runtime.")
		: TEXT("Chỉ đối chiếu dây, kiểu float và literal của Add/Multiply/reroute được hỗ trợ; không chạy HLSL, tính giá trị biểu thức hoặc chứng nhận default được ưu tiên tại lần đọc."));
	return Report;
}
}

TSharedRef<FJsonObject> VFXForgeNiagaraStackAudit::InspectCustomDefault(const FNiagaraVariable& Variable, const UEdGraphPin* DefaultPin, const UNiagaraScriptVariable* Metadata)
{
	return InspectExpressionDependencies(Variable, DefaultPin, Metadata, nullptr);
}

TSharedRef<FJsonObject> VFXForgeNiagaraStackAudit::InspectTemporalAlias(const FNiagaraVariable& Variable, const TArray<FNiagaraVariable>& HistoryVariables, ENiagaraScriptUsage Usage)
{
	auto Report = MakeShared<FJsonObject>();
	Report->SetBoolField(TEXT("temporal_alias_mapping_verified"), false);
	Report->SetBoolField(TEXT("typed_source_observed_in_history"), false);
	Report->SetBoolField(TEXT("whole_source_chain_verified"), false);
	Report->SetStringField(TEXT("classification"), TEXT("unknown"));
	Report->SetNumberField(TEXT("stage_usage"), static_cast<int32>(Usage));
	// Mirrors NiagaraParameterMapHistory.cpp: DoesVariableIncludeNamespace checks
	// intermediate segments; ReplaceVariableNamespace removes the first match.
	// These native helpers are not exported from NiagaraEditor in both engines.
	TArray<FString> Segments; Variable.GetName().ToString().ParseIntoArray(Segments, TEXT("."));
	bool Initial = false, Previous = false;
	for (int32 Index = 1; Index + 1 < Segments.Num(); ++Index)
	{
		Initial |= Segments[Index].Equals(TEXT("Initial"), ESearchCase::IgnoreCase);
		Previous |= Segments[Index].Equals(TEXT("Previous"), ESearchCase::IgnoreCase);
	}
	if (!Initial && !Previous)
	{ Report->SetStringField(TEXT("limitation"), TEXT("not_native_temporal_alias")); return Report; }
	if (Initial && Previous)
	{ Report->SetStringField(TEXT("limitation"), TEXT("mixed_temporal_alias_requires_native_translation_context")); return Report; }
	const TCHAR* Kind = Initial ? TEXT("Initial") : TEXT("Previous");
	for (int32 Index = 0; Index < Segments.Num(); ++Index)
		if (Segments[Index].Equals(Kind, ESearchCase::IgnoreCase)) { Segments.RemoveAt(Index); break; }
	const FName SourceName(*FString::Join(Segments, TEXT(".")));
	Report->SetBoolField(TEXT("temporal_alias_mapping_verified"), true);
	Report->SetStringField(TEXT("alias_kind"), Kind);
	Report->SetStringField(TEXT("source_variable"), SourceName.ToString());
	Report->SetStringField(TEXT("source_type"), Variable.GetType().GetName());
	if (HistoryVariables.Num() > 4096)
	{ Report->SetStringField(TEXT("limitation"), TEXT("temporal_history_variable_budget_exceeded")); return Report; }
	int32 Exact = 0, OtherType = 0;
	for (const auto& Candidate : HistoryVariables)
		if (Candidate.GetName() == SourceName)
		{ if (Candidate.GetType() == Variable.GetType()) ++Exact; else ++OtherType; }
	Report->SetNumberField(TEXT("typed_source_history_matches"), Exact);
	Report->SetNumberField(TEXT("other_type_history_matches"), OtherType);
	Report->SetBoolField(TEXT("typed_source_observed_in_history"), Exact == 1);
	Report->SetStringField(TEXT("required_evidence"), Initial
		? TEXT("native_initial_attribute_initialization_and_cross_usage_source_precedence")
		: TEXT("native_base_dataset_load_and_translation_stage_source_precedence"));
	Report->SetStringField(TEXT("limitation"), Exact > 1 ? TEXT("temporal_source_identity_ambiguous")
		: Exact == 1 ? TEXT("temporal_source_observed_not_ordered_or_initialized")
		: OtherType > 0 ? TEXT("temporal_source_type_requires_native_conversion_check")
		: TEXT("temporal_source_not_in_this_history_cross_usage_unresolved"));
	Report->SetStringField(TEXT("reason"), TEXT("Đã đối chiếu alias theo quy tắc native và kiểu biến. Có mặt trong lịch sử không chứng minh nguồn đã được ghi trước lần đọc; vắng mặt không chứng minh thiếu nguồn ở giai đoạn khác."));
	return Report;
}

const UEdGraphPin* VFXForgeNiagaraStackAudit::FindReadDefaultPin(const UEdGraphPin* ReadPin)
{
	// GetDefaultPin is not exported by NiagaraEditor. Read the same reflected
	// persistent-GUID map without invoking SynchronizeDefaultPins or PostLoad.
	if (!ReadPin || ReadPin->Direction != EGPD_Output || ReadPin->bOrphanedPin || !ReadPin->PersistentGuid.IsValid()) return nullptr;
	const auto* Node = ReadPin->GetOwningNode();
	if (!Node || Node->GetClass()->GetFName() != TEXT("NiagaraNodeParameterMapGet") || Node->Pins.Num() > 4096) return nullptr;
	const auto* Property = FindFProperty<FMapProperty>(Node->GetClass(), TEXT("PinOutputToPinDefaultPersistentId"));
	const auto* Key = Property ? CastField<FStructProperty>(Property->KeyProp) : nullptr;
	const auto* Value = Property ? CastField<FStructProperty>(Property->ValueProp) : nullptr;
	if (!Key || !Value || Key->Struct != TBaseStructure<FGuid>::Get() || Value->Struct != TBaseStructure<FGuid>::Get()) return nullptr;
	FScriptMapHelper Pairs(Property, Property->ContainerPtrToValuePtr<void>(const_cast<UEdGraphNode*>(Node)));
	if (Pairs.GetMaxIndex() > 4096) return nullptr;
	FGuid DefaultId; int32 PairCount = 0, ReadCount = 0;
	for (const auto* Pin : Node->Pins)
		if (Pin && Pin->Direction == EGPD_Output && Pin->PersistentGuid == ReadPin->PersistentGuid) ++ReadCount;
	if (ReadCount != 1) return nullptr;
	for (int32 Index = 0; Index < Pairs.GetMaxIndex(); ++Index)
		if (Pairs.IsValidIndex(Index) && *reinterpret_cast<const FGuid*>(Pairs.GetKeyPtr(Index)) == ReadPin->PersistentGuid)
		{ DefaultId = *reinterpret_cast<const FGuid*>(Pairs.GetValuePtr(Index)); ++PairCount; }
	if (PairCount != 1 || !DefaultId.IsValid()) return nullptr;
	const UEdGraphPin* Default = nullptr; int32 Matches = 0;
	for (const auto* Pin : Node->Pins)
		if (Pin && Pin->Direction == EGPD_Input && Pin->PersistentGuid == DefaultId) { Default = Pin; ++Matches; }
	return Matches == 1 && !Default->bOrphanedPin && UEdGraphSchema_Niagara::PinToTypeDefinition(Default) == UEdGraphSchema_Niagara::PinToTypeDefinition(ReadPin) ? Default : nullptr;
}

namespace
{
bool ReadFiniteFloatComponent(const FString& Component, float& Value)
{
	const FString Number = Component.TrimStartAndEnd();
	if (Number.IsEmpty() || Number.Len() > 128) return false;
	int32 Index = (Number[0] == '-' || Number[0] == '+') ? 1 : 0, Digits = 0;
	while (Index < Number.Len() && FChar::IsDigit(Number[Index])) { ++Index; ++Digits; }
	if (Index < Number.Len() && Number[Index] == '.')
	{ ++Index; while (Index < Number.Len() && FChar::IsDigit(Number[Index])) { ++Index; ++Digits; } }
	if (!Digits) return false;
	if (Index < Number.Len() && (Number[Index] == 'e' || Number[Index] == 'E'))
	{
		++Index; if (Index < Number.Len() && (Number[Index] == '-' || Number[Index] == '+')) ++Index;
		const int32 Start = Index; while (Index < Number.Len() && FChar::IsDigit(Number[Index])) ++Index;
		if (Index == Start) return false;
	}
	return Index == Number.Len() && LexTryParseString(Value, *Number) && FMath::IsFinite(Value);
}
FString FloatLiteralSignature(FString Text)
{
	Text.TrimStartAndEndInline(); if (Text.EndsWith(TEXT("f"), ESearchCase::IgnoreCase)) Text.LeftChopInline(1);
	float Value = 0; if (!ReadFiniteFloatComponent(Text, Value)) return {};
	uint32 Bits = 0; FMemory::Memcpy(&Bits, &Value, sizeof(Bits));
	return FString::Printf(TEXT("n:%08x"), Bits);
}

// Structural witnesses only: preserve operand order and float bits, never evaluate.
FString ReadClosedFloatGraphSignature(const UEdGraphPin* Root)
{
	if (!Root || !Root->GetOwningNode()) return {};
	const auto* Graph = Root->GetOwningNode()->GetGraph(); TSet<const UEdGraphPin*> Active; int32 Work = 0;
	TFunction<FString(const UEdGraphPin*, int32)> Visit = [&](const UEdGraphPin* Pin, int32 Depth) -> FString
	{
		if (!Pin || !Pin->GetOwningNode() || Pin->GetOwningNode()->GetGraph() != Graph || Pin->bOrphanedPin
			|| Depth > 64 || ++Work > 256 || Active.Contains(Pin) || UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) != FNiagaraTypeDefinition::GetFloatDef()) return {};
		Active.Add(Pin); ON_SCOPE_EXIT { Active.Remove(Pin); };
		if (Pin->Direction == EGPD_Input)
		{
			if (Pin->LinkedTo.IsEmpty()) return FloatLiteralSignature(Pin->DefaultValue);
			return Pin->LinkedTo.Num() == 1 && Pin->LinkedTo[0]->Direction == EGPD_Output ? Visit(Pin->LinkedTo[0], Depth + 1) : FString();
		}
		const auto* Node = Pin->GetOwningNode();
		if (Node->GetClass()->GetFName() == TEXT("NiagaraNodeReroute"))
			return Node->Pins.Num() == 2 && Node->Pins[1] == Pin ? Visit(Node->Pins[0], Depth + 1) : FString();
		const auto* Op = Cast<UNiagaraNodeOp>(Node);
		if (!Op || Op->bAllStatic || !Op->AddedPins.IsEmpty() || (Op->OpName != TEXT("Numeric::Add") && Op->OpName != TEXT("Numeric::Mul"))) return {};
		TArray<const UEdGraphPin*> Pins;
		for (const auto* Candidate : Op->Pins) if (Candidate && Candidate->PinType.PinCategory != UEdGraphSchema_Niagara::PinCategoryMisc) Pins.Add(Candidate);
		if (Pins.Num() != 3 || Pins[2] != Pin || Pins[0]->PinName != TEXT("A") || Pins[1]->PinName != TEXT("B") || Pin->PinName != TEXT("Result")) return {};
		const FString A = Visit(Pins[0], Depth + 1), B = Visit(Pins[1], Depth + 1);
		return A.IsEmpty() || B.IsEmpty() || A.Len() + B.Len() > 8192 - 6 ? FString() : (Op->OpName == TEXT("Numeric::Add") ? TEXT("add(") : TEXT("mul(")) + A + TEXT(",") + B + TEXT(")");
	};
	return Visit(Root, 0);
}

FString ReadClosedFloatTextSignature(const FString& Input, const TMap<FString, FString>& Locals, int32& Work, int32 Depth = 0)
{
	const FString Text = Input.TrimStartAndEnd();
	if (Text.IsEmpty() || Text.Len() > 4096 || Depth > 64 || ++Work > 256) return {};
	const FString Literal = FloatLiteralSignature(Text); if (!Literal.IsEmpty()) return Literal;
	if (const auto* Local = Locals.Find(Text)) return *Local;
	int32 Nesting = 0, Add = INDEX_NONE, Mul = INDEX_NONE; bool OuterPair = Text[0] == '(';
	for (int32 At = 0; At < Text.Len(); ++At)
	{
		const TCHAR C = Text[At];
		if (C == '(') ++Nesting;
		else if (C == ')') { if (--Nesting < 0) return {}; if (Nesting == 0 && At != Text.Len() - 1) OuterPair = false; }
		else if (!Nesting && C == '+') Add = At;
		else if (!Nesting && C == '*') Mul = At;
	}
	if (Nesting) return {};
	if (OuterPair && Text.EndsWith(TEXT(")"))) return ReadClosedFloatTextSignature(Text.Mid(1, Text.Len() - 2), Locals, Work, Depth + 1);
	const int32 Operator = Add != INDEX_NONE ? Add : Mul;
	if (Operator == INDEX_NONE) return {};
	const FString A = ReadClosedFloatTextSignature(Text.Left(Operator), Locals, Work, Depth + 1);
	const FString B = ReadClosedFloatTextSignature(Text.Mid(Operator + 1), Locals, Work, Depth + 1);
	return A.IsEmpty() || B.IsEmpty() || A.Len() + B.Len() > 8192 - 6 ? FString() : (Add != INDEX_NONE ? TEXT("add(") : TEXT("mul(")) + A + TEXT(",") + B + TEXT(")");
}

FString ReadClosedFloatTranslationSignature(const TArray<FString>& Lines, int32 WriterLine, const FString& RHS)
{
	if (WriterLine < 0 || WriterLine > 4096) return {};
	TMap<FString, FString> Locals; TSet<FString> Defined; int32 Work = 0;
	for (int32 At = 0; At < WriterLine; ++At)
	{
		const FString& Line = Lines[At];
		const int32 Equal = Line.Find(TEXT(" = "));
		if (Line.StartsWith(TEXT("float ")) && Equal != INDEX_NONE && Line.EndsWith(TEXT(";")))
		{
			const FString Name = Line.Mid(6, Equal - 6); bool Identifier = !Name.IsEmpty();
			for (int32 Index = 0; Index < Name.Len(); ++Index)
				Identifier &= (Name[Index] >= 'a' && Name[Index] <= 'z') || (Name[Index] >= 'A' && Name[Index] <= 'Z') || Name[Index] == '_'
					|| (Index > 0 && Name[Index] >= '0' && Name[Index] <= '9');
			if (!Identifier || Defined.Contains(Name) || Defined.Num() >= 128) return {};
			Defined.Add(Name);
			const FString Signature = ReadClosedFloatTextSignature(Line.Mid(Equal + 3, Line.Len() - Equal - 4), Locals, Work);
			if (!Signature.IsEmpty()) Locals.Add(Name, Signature);
		}
		else
		{
			FString Tokens = Line; for (TCHAR& C : Tokens) if (!FChar::IsAlnum(C) && C != '_') C = ' ';
			TArray<FString> Words; Tokens.ParseIntoArrayWS(Words);
			// Unknown call can mutate a local by inout. A non-declaration assignment
			// to a tracked local also invalidates it; no name-based alias guessing.
			for (const FString& Name : Defined)
				if ((Words.Num() > 0 && Words[0] == Name && (Line.Contains(TEXT("=")) || Line.Contains(TEXT("++")) || Line.Contains(TEXT("--"))))
					|| (Line.Contains(TEXT("(")) && Words.Contains(Name))) Locals.Remove(Name);
		}
	}
	return ReadClosedFloatTextSignature(RHS, Locals, Work);
}

bool ReadFloatConstructor(const FString& Text, int32 Width, TArray<TSharedPtr<FJsonValue>>& Values)
{
	const FString Constructor = FString::Printf(TEXT("float%d("), Width);
	if (Width < 2 || Width > 4 || Text.Len() > 128 || !Text.StartsWith(Constructor) || !Text.EndsWith(TEXT(")"))) return false;
	TArray<FString> Parts; Text.Mid(Constructor.Len(), Text.Len() - Constructor.Len() - 1).ParseIntoArray(Parts, TEXT(","), false);
	if (Parts.Num() != Width) return false;
	TArray<TSharedPtr<FJsonValue>> Parsed;
	for (const auto& Part : Parts)
	{
		float Component = 0; if (!ReadFiniteFloatComponent(Part, Component)) return false;
		Parsed.Add(MakeShared<FJsonValueNumber>(Component));
	}
	Values = MoveTemp(Parsed); return true;
}
}

TSharedRef<FJsonObject> VFXForgeNiagaraStackAudit::InspectScalarDefault(const FNiagaraVariable& Variable, const UEdGraphPin* DefaultPin, const UNiagaraScriptVariable* Metadata)
{
	auto Row = MakeShared<FJsonObject>();
	Row->SetStringField(TEXT("scope"), TEXT("unlinked_typed_value_default_candidate_not_source_precedence"));
	Row->SetBoolField(TEXT("value_default_verified"), false);
	Row->SetBoolField(TEXT("runtime_value_verified"), false);
	Row->SetStringField(TEXT("classification"), TEXT("unknown"));
	if (!DefaultPin || !Metadata) { Row->SetStringField(TEXT("limitation"), TEXT("default_pin_or_unique_original_metadata_unavailable")); return Row; }
	Row->SetNumberField(TEXT("default_mode"), static_cast<int32>(Metadata->DefaultMode));
	Row->SetStringField(TEXT("default_pin_id"), DefaultPin->PinId.ToString());
	if (Metadata->DefaultMode != ENiagaraDefaultMode::Value)
	{ Row->SetStringField(TEXT("limitation"), TEXT("binding_custom_or_required_previous_write_not_literal_value")); return Row; }
	if (DefaultPin->bDefaultValueIsIgnored || DefaultPin->Direction != EGPD_Input || !DefaultPin->LinkedTo.IsEmpty()
		|| Metadata->Variable.GetType() != Variable.GetType() || UEdGraphSchema_Niagara::PinToTypeDefinition(DefaultPin) != Variable.GetType())
	{ Row->SetStringField(TEXT("limitation"), TEXT("default_ignored_linked_or_type_mismatch")); return Row; }
	const FString Text = DefaultPin->DefaultValue.TrimStartAndEnd();
	if (Text.IsEmpty() || Text.Len() > 128) { Row->SetStringField(TEXT("limitation"), TEXT("scalar_literal_missing_or_budget_exceeded")); return Row; }
	bool Valid = false;
	// Validate every component before parsing. Native type utilities may return success
	// for an unallocated variable after a parse failure; that is not source evidence.
	auto FiniteComponent = [](const FString& Component)
	{
		float Value = 0;
		return ReadFiniteFloatComponent(Component, Value);
	};
	auto Components = [&](int32 Count, const TCHAR* Labels)
	{
		FString Body = Text;
		if (Labels)
		{
			if (!Body.StartsWith(TEXT("(")) || !Body.EndsWith(TEXT(")"))) return false;
			Body = Body.Mid(1, Body.Len() - 2);
		}
		TArray<FString> Parts; Body.ParseIntoArray(Parts, TEXT(","), false);
		if (Parts.Num() != Count) return false;
		TArray<TSharedPtr<FJsonValue>> Values;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			FString Part = Parts[Index].TrimStartAndEnd();
			if (Labels)
			{
				const FString Prefix = FString::Chr(Labels[Index]) + TEXT("=");
				if (!Part.StartsWith(Prefix, ESearchCase::CaseSensitive)) return false;
				Part = Part.Mid(Prefix.Len());
			}
			if (!FiniteComponent(Part)) return false;
			float Value = 0;
			if (!LexTryParseString(Value, *Part.TrimStartAndEnd()) || !FMath::IsFinite(Value)) return false;
			Values.Add(MakeShared<FJsonValueNumber>(Value));
		}
		Row->SetArrayField(TEXT("literal_components"), Values);
		return true;
	};
	if (Variable.GetType() == FNiagaraTypeDefinition::GetFloatDef())
	{
		Valid = FiniteComponent(Text);
	}
	else if (Variable.GetType() == FNiagaraTypeDefinition::GetIntDef())
	{
		const int32 Start = Text[0] == TCHAR('-') || Text[0] == TCHAR('+') ? 1 : 0;
		Valid = Text.Len() > Start && Text.Len() <= 11;
		for (int32 Index = Start; Valid && Index < Text.Len(); ++Index) Valid &= Text[Index] >= TCHAR('0') && Text[Index] <= TCHAR('9');
		int64 Value = 0; Valid &= LexTryParseString(Value, *Text) && Value >= MIN_int32 && Value <= MAX_int32;
	}
	else if (Variable.GetType() == FNiagaraTypeDefinition::GetBoolDef())
		Valid = Text.Equals(TEXT("true"), ESearchCase::IgnoreCase) || Text.Equals(TEXT("false"), ESearchCase::IgnoreCase);
	else if (Variable.GetType() == FNiagaraTypeDefinition::GetVec2Def())
	{
		FVector2f Value; Valid = Components(2, TEXT("XY")) && Value.InitFromString(Text);
	}
	else if (Variable.GetType() == FNiagaraTypeDefinition::GetVec3Def()) Valid = Components(3, nullptr);
	else if (Variable.GetType() == FNiagaraTypeDefinition::GetVec4Def()) Valid = Components(4, nullptr);
	else if (Variable.GetType() == FNiagaraTypeDefinition::GetColorDef())
	{
		FLinearColor Value; Valid = Components(4, TEXT("RGBA")) && Value.InitFromString(Text);
	}
	else { Row->SetStringField(TEXT("limitation"), TEXT("default_type_not_supported_by_scalar_adapter")); return Row; }
	Row->SetBoolField(TEXT("value_default_verified"), Valid);
	Row->SetStringField(TEXT("reason"), Valid ? TEXT("Default Value không nối dây, đúng kiểu và từng thành phần literal hợp lệ; chưa chứng nhận nguồn được ưu tiên hoặc giá trị mô phỏng.") : TEXT("Literal không đúng định dạng của kiểu hoặc có thành phần không hữu hạn; không thay bằng giá trị dự phòng hay tự sửa asset."));
	if (!Valid) Row->SetStringField(TEXT("limitation"), TEXT("invalid_or_unsupported_scalar_literal_format"));
	return Row;
}

TSharedRef<FJsonObject> VFXForgeNiagaraStackAudit::InspectEngineProvider(const FNiagaraVariable& Variable, ENiagaraScriptUsage Usage, bool HasEmitterContext)
{
	auto Row = MakeShared<FJsonObject>();
	Row->SetStringField(TEXT("scope"), TEXT("native_parameter_buffer_declaration_for_script_context"));
	Row->SetBoolField(TEXT("provider_declaration_verified"), false); Row->SetBoolField(TEXT("runtime_value_verified"), false);
	Row->SetStringField(TEXT("classification"), TEXT("unknown")); Row->SetNumberField(TEXT("stage_usage"), static_cast<int32>(Usage));
	if (!Variable.GetName().ToString().StartsWith(TEXT("Engine."))) { Row->SetStringField(TEXT("limitation"), TEXT("not_engine_variable")); return Row; }
	const bool SystemUsage = Usage == ENiagaraScriptUsage::SystemSpawnScript || Usage == ENiagaraScriptUsage::SystemUpdateScript;
	const bool EmitterUsage = Usage == ENiagaraScriptUsage::EmitterSpawnScript || Usage == ENiagaraScriptUsage::EmitterUpdateScript
		|| Usage == ENiagaraScriptUsage::ParticleSpawnScript || Usage == ENiagaraScriptUsage::ParticleSpawnScriptInterpolated
		|| Usage == ENiagaraScriptUsage::ParticleUpdateScript || Usage == ENiagaraScriptUsage::ParticleEventScript
		|| Usage == ENiagaraScriptUsage::ParticleSimulationStageScript || Usage == ENiagaraScriptUsage::ParticleGPUComputeScript;
	if (!SystemUsage && !EmitterUsage) { Row->SetStringField(TEXT("limitation"), TEXT("execution_context_unavailable")); return Row; }
	int32 Names = 0, Types = 0;
	FString Provider;
	auto Match = [&](const TArray<FNiagaraVariable>& Variables, const TCHAR* Name)
	{
		for (const auto& Declaration : Variables)
			if (Declaration.GetName() == Variable.GetName()) { ++Names; if (Declaration.GetType() == Variable.GetType()) { ++Types; Provider = Name; } }
	};
	Match(FNiagaraGlobalParameters::GetVariables(), TEXT("FNiagaraGlobalParameters"));
	Match(FNiagaraSystemParameters::GetVariables(), TEXT("FNiagaraSystemParameters"));
	Match(FNiagaraOwnerParameters::GetVariables(), TEXT("FNiagaraOwnerParameters"));
	if (HasEmitterContext && EmitterUsage) Match(FNiagaraEmitterParameters::GetVariables(), TEXT("FNiagaraEmitterParameters"));
	Row->SetNumberField(TEXT("name_matches"), Names);
	if (Names == 1 && Types == 1)
	{
		Row->SetBoolField(TEXT("provider_declaration_verified"), true); Row->SetStringField(TEXT("native_provider"), Provider);
		Row->SetStringField(TEXT("reason"), TEXT("Đã đối chiếu tên và kiểu với cấu trúc parameter buffer native trong ngữ cảnh script; không xác nhận giá trị runtime hoặc ưu tiên default."));
	}
	else if (Names == 1 && Types == 0)
	{
		Row->SetStringField(TEXT("classification"), TEXT("proven_violation")); Row->SetStringField(TEXT("reason"), TEXT("Kiểu đọc khác khai báo của parameter buffer native trong ngữ cảnh này."));
	}
	else Row->SetStringField(TEXT("limitation"), TEXT("native_buffer_provider_not_unique_or_intrinsic_provider_not_supported"));
	return Row;
}

TSharedRef<FJsonObject> VFXForgeNiagaraStackAudit::InspectRenderer(UNiagaraRendererProperties& Renderer, const FNiagaraDataSetCompiledData* CurrentData)
{
	auto Row = MakeShared<FJsonObject>();
	Row->SetStringField(TEXT("renderer_path"), Renderer.GetPathName());
	Row->SetStringField(TEXT("renderer_class"), Renderer.GetClass()->GetPathName());
	Row->SetBoolField(TEXT("enabled"), Renderer.GetIsEnabled());
	Row->SetBoolField(TEXT("dataset_and_fallback_verified"), false);
	Row->SetBoolField(TEXT("current_dataset_supplied"), CurrentData != nullptr);
	Row->SetStringField(TEXT("classification"), TEXT("unknown"));
	Row->SetStringField(TEXT("reason"), TEXT("Đã đọc khai báo native; chưa kiểm chứng dữ liệu biên dịch hiện hành và đường dùng giá trị dự phòng của renderer."));
	const auto& Required = Renderer.GetRequiredAttributes();
	const auto& Optional = Renderer.GetOptionalAttributes();
	const auto& Bindings = Renderer.GetAttributeBindings();
	if (Required.Num() > 256 || Optional.Num() > 256 || Bindings.Num() > 256 || (CurrentData && CurrentData->Variables.Num() > 4096))
	{
		Row->SetStringField(TEXT("limitation"), TEXT("renderer_attribute_budget_exceeded")); return Row;
	}
	auto Describe = [](const TArray<FNiagaraVariable>& Variables)
	{
		TArray<TSharedPtr<FJsonValue>> Values;
		for (const auto& Variable : Variables)
		{
			auto Value = MakeShared<FJsonObject>(); Value->SetStringField(TEXT("variable"), Variable.GetName().ToString());
			Value->SetStringField(TEXT("type"), Variable.GetType().GetName()); Values.Add(MakeShared<FJsonValueObject>(Value));
		}
		return Values;
	};
	Row->SetArrayField(TEXT("required_attributes"), Describe(Required)); Row->SetArrayField(TEXT("optional_attributes"), Describe(Optional));
	auto DatasetStatus = [&](const FNiagaraVariableBase& Variable)
	{
		if (!CurrentData) return FString(TEXT("unknown"));
		int32 Matches = 0, Exact = 0;
		FString Name = Variable.GetName().ToString(); Name.RemoveFromStart(TEXT("Particles."));
		for (const auto& Attribute : CurrentData->Variables)
		{
			FString AttributeName = Attribute.GetName().ToString(); AttributeName.RemoveFromStart(TEXT("Particles."));
			if (AttributeName == Name) { ++Matches; Exact += Attribute.GetType() == Variable.GetType() ? 1 : 0; }
		}
		return FString(Matches == 0 ? TEXT("missing") : Matches > 1 ? TEXT("ambiguous") : Exact == 1 ? TEXT("typed_match") : TEXT("type_mismatch"));
	};
	TArray<TSharedPtr<FJsonValue>> RequiredChecks;
	for (const auto& Attribute : Required)
	{
		auto Check = MakeShared<FJsonObject>(); const FString Status = DatasetStatus(Attribute);
		Check->SetStringField(TEXT("variable"), Attribute.GetName().ToString()); Check->SetStringField(TEXT("type"), Attribute.GetType().GetName());
		Check->SetStringField(TEXT("dataset_status"), Status);
		Check->SetStringField(TEXT("classification"), Status == TEXT("missing") || Status == TEXT("type_mismatch") ? TEXT("proven_violation") : TEXT("unknown"));
		RequiredChecks.Add(MakeShared<FJsonValueObject>(Check));
	}
	Row->SetArrayField(TEXT("required_attribute_checks"), RequiredChecks);
	TArray<TSharedPtr<FJsonValue>> Values;
	for (const auto* Binding : Bindings)
	{
		auto Value = MakeShared<FJsonObject>();
		Value->SetStringField(TEXT("classification"), TEXT("unknown"));
		if (Binding)
		{
			Value->SetStringField(TEXT("variable"), Binding->GetParamMapBindableVariable().GetName().ToString());
			Value->SetStringField(TEXT("type"), Binding->GetType().GetName());
			Value->SetBoolField(TEXT("binding_identity_valid"), Binding->IsValid());
			Value->SetBoolField(TEXT("cached_source_exists_not_fresh_evidence"), Binding->DoesBindingExistOnSource());
			Value->SetNumberField(TEXT("binding_source_mode"), static_cast<int32>(Binding->GetBindingSourceMode()));
			Value->SetStringField(TEXT("dataset_status"), Binding->IsParticleBinding() ? DatasetStatus(Binding->GetDataSetBindableVariable()) : TEXT("external_binding_requires_provider"));
		}
		else Value->SetStringField(TEXT("limitation"), TEXT("null_binding_descriptor"));
		Values.Add(MakeShared<FJsonValueObject>(Value));
	}
	Row->SetArrayField(TEXT("bindings"), Values);
	if (const auto* Sprite = Cast<UNiagaraSpriteRendererProperties>(&Renderer))
	{
		auto Contract = MakeShared<FJsonObject>();
		Contract->SetStringField(TEXT("scope"), TEXT("cpu_particle_sprite_constant_default_bindings_native_layout_and_baseline_not_rendered_appearance"));
		Contract->SetBoolField(TEXT("verified"), false); Contract->SetBoolField(TEXT("runtime_value_verified"), false);
		Contract->SetNumberField(TEXT("source_mode"), static_cast<int32>(Sprite->SourceMode));
		TArray<TSharedPtr<FJsonValue>> Checks;
		bool Complete = CurrentData && CurrentData->SimTarget == ENiagaraSimTarget::CPUSim
			&& Sprite->SourceMode == ENiagaraRendererSourceDataMode::Particles;
		if (!Complete) Contract->SetStringField(TEXT("limitation"), !CurrentData ? TEXT("current_compiled_dataset_unavailable")
			: CurrentData->SimTarget != ENiagaraSimTarget::CPUSim ? TEXT("sprite_gpu_contract_not_supported") : TEXT("sprite_emitter_source_contract_not_supported"));
		auto Check = [&](const TCHAR* Role, const FNiagaraVariableAttributeBinding& Binding, const FNiagaraTypeDefinition& Type, int32 Components, const TArray<double>& Defaults)
		{
			auto Value = MakeShared<FJsonObject>(); Value->SetStringField(TEXT("binding_role"), Role);
			Value->SetStringField(TEXT("variable"), Binding.GetDataSetBindableVariable().GetName().ToString());
			Value->SetStringField(TEXT("type"), Binding.GetType().GetName()); Value->SetBoolField(TEXT("verified"), false);
			Value->SetBoolField(TEXT("runtime_value_verified"), false); Value->SetStringField(TEXT("classification"), TEXT("unknown"));
			Value->SetStringField(TEXT("inspection_location"), Sprite->GetPathName() + TEXT(" / ") + Role + TEXT(" Binding"));
			Checks.Add(MakeShared<FJsonValueObject>(Value));
			if (!CurrentData || CurrentData->SimTarget != ENiagaraSimTarget::CPUSim || Sprite->SourceMode != ENiagaraRendererSourceDataMode::Particles) return;
			if (!Binding.IsValid() || !Binding.IsParticleBinding() || Binding.CanBindToHostParameterMap() || Binding.GetType() != Type)
			{ Complete = false; Value->SetStringField(TEXT("limitation"), TEXT("sprite_particle_binding_identity_type_or_external_provider_unverified")); return; }
			// Native layout selects by exact dataset name (not stripped namespace).
			const auto Variable = Binding.GetDataSetBindableVariable(); int32 Matches = 0, Slot = INDEX_NONE;
			for (int32 At = 0; At < CurrentData->Variables.Num(); ++At)
				if (CurrentData->Variables[At].GetName() == Variable.GetName()) { ++Matches; Slot = At; }
			if (Matches > 1) { Complete = false; Value->SetStringField(TEXT("limitation"), TEXT("sprite_dataset_name_ambiguous")); return; }
			if (Matches == 1 && (CurrentData->Variables[Slot].GetType() != Type || !CurrentData->VariableLayouts.IsValidIndex(Slot)
				|| CurrentData->VariableLayouts[Slot].GetNumFloatComponents() != static_cast<uint32>(Components)
				|| CurrentData->VariableLayouts[Slot].GetFloatComponentStart() >= 65535))
			{ Complete = false; Value->SetStringField(TEXT("classification"), TEXT("warning")); Value->SetStringField(TEXT("limitation"), TEXT("sprite_dataset_type_or_float_layout_unverified")); return; }
			FNiagaraRendererLayout Layout; Layout.Initialize(1);
			const bool Bound = Layout.SetVariableFromBinding(CurrentData, Binding, 0);
			const auto Info = Layout.GetVFVariables_GameThread()[0];
			Value->SetNumberField(TEXT("dataset_offset"), Info.GetRawDatasetOffset());
			Value->SetNumberField(TEXT("component_count"), Info.GetNumComponents());
			if (Bound && Matches == 1 && Info.GetNumComponents() == Components && !Info.IsHalfType())
			{ Value->SetBoolField(TEXT("verified"), true); Value->SetStringField(TEXT("source"), TEXT("native_particle_dataset_float_layout")); }
			else if (!Bound && Matches == 0 && Info.GetRawDatasetOffset() == INDEX_NONE)
			{
				TArray<TSharedPtr<FJsonValue>> Numbers; for (double Number : Defaults) Numbers.Add(MakeShared<FJsonValueNumber>(Number));
				Value->SetArrayField(TEXT("baseline_fallback"), Numbers); Value->SetBoolField(TEXT("verified"), true);
				Value->SetStringField(TEXT("source"), TEXT("native_uniform_baseline_fallback"));
			}
			else { Complete = false; Value->SetStringField(TEXT("limitation"), TEXT("sprite_native_layout_result_unresolved")); return; }
			Value->SetStringField(TEXT("classification"), TEXT("informational"));
			Value->SetStringField(TEXT("limitation"), TEXT("static_layout_or_baseline_only_not_uniform_runtime_override_or_visual_quality"));
		};
		Check(TEXT("SpriteSize"), Sprite->SpriteSizeBinding, FNiagaraTypeDefinition::GetVec2Def(), 2, {50.0, 50.0});
		Check(TEXT("Color"), Sprite->ColorBinding, FNiagaraTypeDefinition::GetColorDef(), 4, {1.0, 1.0, 1.0, 1.0});
		// These baselines and SafeGet paths agree in the native sprite renderer/VF
		// on both supported engines. Scene/camera-dependent and previous bindings
		// are deliberately excluded; a static baseline is not the runtime uniform.
		Check(TEXT("Velocity"), Sprite->VelocityBinding, FNiagaraTypeDefinition::GetVec3Def(), 3, {0.0, 0.0, 0.0});
		Check(TEXT("SpriteRotation"), Sprite->SpriteRotationBinding, FNiagaraTypeDefinition::GetFloatDef(), 1, {0.0});
		Check(TEXT("UVScale"), Sprite->UVScaleBinding, FNiagaraTypeDefinition::GetVec2Def(), 2, {1.0, 1.0});
		Check(TEXT("MaterialRandom"), Sprite->MaterialRandomBinding, FNiagaraTypeDefinition::GetFloatDef(), 1, {0.0});
		Check(TEXT("CameraOffset"), Sprite->CameraOffsetBinding, FNiagaraTypeDefinition::GetFloatDef(), 1, {0.0});
		Check(TEXT("NormalizedAge"), Sprite->NormalizedAgeBinding, FNiagaraTypeDefinition::GetFloatDef(), 1, {0.0});
		Check(TEXT("SubImageIndex"), Sprite->SubImageIndexBinding, FNiagaraTypeDefinition::GetFloatDef(), 1, {0.0});
		Check(TEXT("DynamicMaterialParameter"), Sprite->DynamicMaterialBinding, FNiagaraTypeDefinition::GetVec4Def(), 4, {1.0, 1.0, 1.0, 1.0});
		Check(TEXT("DynamicMaterialParameter1"), Sprite->DynamicMaterial1Binding, FNiagaraTypeDefinition::GetVec4Def(), 4, {1.0, 1.0, 1.0, 1.0});
		Check(TEXT("DynamicMaterialParameter2"), Sprite->DynamicMaterial2Binding, FNiagaraTypeDefinition::GetVec4Def(), 4, {1.0, 1.0, 1.0, 1.0});
		Check(TEXT("DynamicMaterialParameter3"), Sprite->DynamicMaterial3Binding, FNiagaraTypeDefinition::GetVec4Def(), 4, {1.0, 1.0, 1.0, 1.0});
		Contract->SetArrayField(TEXT("binding_checks"), Checks); Contract->SetBoolField(TEXT("verified"), Complete);
		Row->SetObjectField(TEXT("sprite_fallback"), Contract);
	}
	if (const auto* Ribbon = Cast<UNiagaraRibbonRendererProperties>(&Renderer))
	{
		auto Fallback = MakeShared<FJsonObject>();
		Fallback->SetStringField(TEXT("scope"), TEXT("cpu_ribbon_identity_and_link_order_only"));
		Fallback->SetBoolField(TEXT("verified"), CurrentData && CurrentData->SimTarget == ENiagaraSimTarget::CPUSim);
		Fallback->SetBoolField(TEXT("runtime_value_verified"), false);
		Fallback->SetStringField(TEXT("inspection_location"), Ribbon->GetPathName() + TEXT(" / RibbonId, RibbonLinkOrder, UniqueID, NormalizedAge"));
		if (!CurrentData || CurrentData->SimTarget != ENiagaraSimTarget::CPUSim)
			Fallback->SetStringField(TEXT("limitation"), !CurrentData ? TEXT("current_compiled_dataset_unavailable") : TEXT("ribbon_gpu_contract_not_supported"));
		if (CurrentData && CurrentData->SimTarget == ENiagaraSimTarget::CPUSim)
		{
			const auto Id = Ribbon->RibbonIdBinding.GetDataSetBindableVariable();
			// Match CacheFromCompiledData using temporary native accessors. Never
			// mutate renderer caches, strip dataset names, or treat metadata-only
			// fields as valid component storage. Validate layout before accessor Init.
			bool LayoutSafe = CurrentData->VariableLayouts.Num() == CurrentData->Variables.Num();
			for (const FName Name : {Id.GetName(), Ribbon->RibbonLinkOrderBinding.GetDataSetBindableVariable().GetName(), FName(TEXT("UniqueID")), Ribbon->NormalizedAgeBinding.GetDataSetBindableVariable().GetName()})
			{
				int32 Matches = 0;
				for (int32 At = 0; At < CurrentData->Variables.Num(); ++At)
					if (CurrentData->Variables[At].GetName() == Name)
					{
						++Matches;
						LayoutSafe &= InspectTemporalDatasetLayout(*CurrentData, At)->GetBoolField(TEXT("component_layout_verified"));
					}
				LayoutSafe &= Matches <= 1;
			}
			FString Order = TEXT("unavailable");
			if (LayoutSafe)
			{
				FNiagaraDataSetAccessor<FNiagaraID> FullId; FNiagaraDataSetAccessor<int32> IntId, UniqueId;
				if (Id.GetType() == FNiagaraTypeDefinition::GetIDDef()) FullId.Init(CurrentData, Id.GetName());
				else IntId.Init(CurrentData, Id.GetName());
				Fallback->SetStringField(TEXT("identity_mode"), FullId.IsValid() || IntId.IsValid() ? TEXT("bound_ribbon_id") : TEXT("single_ribbon"));
				FNiagaraDataSetAccessor<float> LinkOrder, Age;
				LinkOrder.Init(CurrentData, Ribbon->RibbonLinkOrderBinding.GetDataSetBindableVariable().GetName());
				if (LinkOrder.IsValid()) Order = TEXT("explicit_float_link_order");
				else
				{
					if (Ribbon->bLinkOrderUseUniqueID) UniqueId.Init(CurrentData, TEXT("UniqueID"));
					if (UniqueId.IsValid()) Order = TEXT("unique_id_int_fallback");
					else { Age.Init(CurrentData, Ribbon->NormalizedAgeBinding.GetDataSetBindableVariable().GetName()); if (Age.IsValid()) Order = TEXT("normalized_age_float_fallback"); }
				}
			}
			else Fallback->SetStringField(TEXT("identity_mode"), TEXT("unknown"));
			Fallback->SetBoolField(TEXT("native_accessor_layout_verified"), LayoutSafe);
			Fallback->SetBoolField(TEXT("verified"), LayoutSafe && Order != TEXT("unavailable"));
			if (!LayoutSafe || Order == TEXT("unavailable")) Fallback->SetStringField(TEXT("limitation"), !LayoutSafe ? TEXT("ribbon_dataset_component_layout_missing_invalid_or_ambiguous") : TEXT("ribbon_native_link_order_source_unavailable"));
			Fallback->SetStringField(TEXT("link_order_source"), Order);
			Fallback->SetStringField(TEXT("classification"), Order == TEXT("unavailable") ? TEXT("warning") : TEXT("unknown"));
		}
		Row->SetObjectField(TEXT("ribbon_fallback"), Fallback);
	}
	return Row;
}

namespace
{
const FNiagaraDataSetCompiledData* CurrentEmitterDataset(const UNiagaraSystem& System, int32 EmitterIndex)
{
	if (!System.GetSystemSpawnScript() || !System.GetSystemUpdateScript()
		|| !System.GetSystemSpawnScript()->GetLatestSource() || !System.GetSystemUpdateScript()->GetLatestSource()
		|| !System.GetEmitterHandles().IsValidIndex(EmitterIndex)
		|| !System.GetEmitterCompiledData().IsValidIndex(EmitterIndex)
		|| System.HasOutstandingCompilationRequests(true)) return nullptr;
	TArray<const UNiagaraScript*> Scripts;
	TArray<UNiagaraScript*> EmitterScripts;
	Scripts.Add(System.GetSystemSpawnScript()); Scripts.Add(System.GetSystemUpdateScript());
	for (const auto& Handle : System.GetEmitterHandles())
	{
		if (!Handle.GetIsEnabled()) continue;
		const auto* Data = Handle.GetEmitterData(); if (!Data) return nullptr;
		EmitterScripts.Reset(); Data->GetScripts(EmitterScripts, true, true); Scripts.Append(EmitterScripts);
		if (Scripts.Num() > 256 || EmitterScripts.IsEmpty()) return nullptr;
	}
	for (const auto* Script : Scripts)
		if (!Script || !Script->GetLatestSource() || Script->IsScriptCompilationPending(false) || Script->IsScriptCompilationPending(true)
			|| !Script->AreScriptAndSourceSynchronized()) return nullptr;
	if (!System.IsReadyToRun()) return nullptr;
	return &System.GetEmitterCompiledData()[EmitterIndex]->DataSetCompiledData;
}
}

TSharedRef<FJsonObject> VFXForgeNiagaraStackAudit::InspectTemporalDatasetLayout(const FNiagaraDataSetCompiledData& Dataset, int32 Slot)
{
	auto Report = MakeShared<FJsonObject>();
	Report->SetBoolField(TEXT("component_layout_verified"), false);
	Report->SetBoolField(TEXT("load_mapping_verified"), false);
	Report->SetStringField(TEXT("scope"), TEXT("native_type_component_counts_and_canonical_dataset_offsets_not_vm_mapping"));
	if (Dataset.SimTarget != ENiagaraSimTarget::CPUSim || Dataset.Variables.Num() > 4096
		|| Dataset.VariableLayouts.Num() != Dataset.Variables.Num() || !Dataset.Variables.IsValidIndex(Slot))
	{ Report->SetStringField(TEXT("limitation"), TEXT("temporal_layout_context_or_budget_invalid")); return Report; }
	const auto& Type = Dataset.Variables[Slot].GetType();
	if (Type != FNiagaraTypeDefinition::GetFloatDef() && Type != FNiagaraTypeDefinition::GetIntDef()
		&& Type != FNiagaraTypeDefinition::GetBoolDef() && Type != FNiagaraTypeDefinition::GetVec2Def()
		&& Type != FNiagaraTypeDefinition::GetVec3Def() && Type != FNiagaraTypeDefinition::GetVec4Def()
		&& Type != FNiagaraTypeDefinition::GetColorDef() && Type != FNiagaraTypeDefinition::GetIDDef()
		&& Type != FNiagaraTypeDefinition::GetPositionDef())
	{ Report->SetStringField(TEXT("limitation"), TEXT("temporal_component_type_profile_not_supported")); return Report; }
	FNiagaraTypeLayoutInfo Expected; Expected.GenerateLayoutInfo(Type.GetScriptStruct());
	const auto& Selected = Dataset.VariableLayouts[Slot];
	if (Selected.GetNumFloatComponents() != Expected.GetNumFloatComponents()
		|| Selected.GetNumInt32Components() != Expected.GetNumInt32Components()
		|| Selected.GetNumHalfComponents() != Expected.GetNumHalfComponents())
	{ Report->SetStringField(TEXT("limitation"), TEXT("temporal_native_type_component_count_mismatch")); return Report; }
	uint64 FloatEnd = 0, IntEnd = 0, HalfEnd = 0;
	for (int32 At = 0; At < Dataset.VariableLayouts.Num(); ++At)
	{
		const auto& Layout = Dataset.VariableLayouts[At];
		if (Layout.GetFloatComponentStart() != FloatEnd || Layout.GetInt32ComponentStart() != IntEnd || Layout.GetHalfComponentStart() != HalfEnd)
		{ Report->SetNumberField(TEXT("invalid_layout_slot"), At); Report->SetStringField(TEXT("limitation"), TEXT("temporal_dataset_offsets_not_native_canonical_layout")); return Report; }
		FloatEnd += Layout.GetNumFloatComponents(); IntEnd += Layout.GetNumInt32Components(); HalfEnd += Layout.GetNumHalfComponents();
		if (FloatEnd > 65535 || IntEnd > 65535 || HalfEnd > 65535)
		{ Report->SetStringField(TEXT("limitation"), TEXT("temporal_component_layout_capacity_exceeded")); return Report; }
	}
	if (FloatEnd != Dataset.TotalFloatComponents || IntEnd != Dataset.TotalInt32Components || HalfEnd != Dataset.TotalHalfComponents)
	{ Report->SetStringField(TEXT("limitation"), TEXT("temporal_dataset_component_totals_mismatch")); return Report; }
	Report->SetNumberField(TEXT("float_component_start"), Selected.GetFloatComponentStart());
	Report->SetNumberField(TEXT("int_component_start"), Selected.GetInt32ComponentStart());
	Report->SetNumberField(TEXT("half_component_start"), Selected.GetHalfComponentStart());
	Report->SetNumberField(TEXT("float_components"), Expected.GetNumFloatComponents());
	Report->SetNumberField(TEXT("int_components"), Expected.GetNumInt32Components());
	Report->SetNumberField(TEXT("half_components"), Expected.GetNumHalfComponents());
	Report->SetBoolField(TEXT("component_layout_verified"), true);
	Report->SetStringField(TEXT("provenance"), TEXT("native_type_layout_and_dataset_build_layout_component_order"));
	return Report;
}

TSharedRef<FJsonObject> VFXForgeNiagaraStackAudit::InspectTemporalLoadTranslation(const FString& Hlsl,
	const TArray<FNiagaraVariableBase>& Attributes, const FNiagaraVariable& Variable, bool PrimaryAttribute)
{
	auto Report = MakeShared<FJsonObject>();
	Report->SetBoolField(TEXT("translated_load_mapping_verified"), false);
	Report->SetBoolField(TEXT("vm_execution_verified"), false);
	Report->SetStringField(TEXT("classification"), TEXT("unknown"));
	Report->SetStringField(TEXT("scope"), PrimaryAttribute ? TEXT("retained_cpu_update_primary_dataset_load_not_origin_or_vm_execution") : TEXT("retained_cpu_update_primary_dataset_temporal_load_not_vm_execution_or_initialization"));
	auto Refuse = [&](const TCHAR* Reason) { Report->SetStringField(TEXT("limitation"), Reason); return Report; };
	if (Hlsl.IsEmpty()) return Refuse(TEXT("temporal_cpu_translation_not_retained_no_implicit_compile"));
	if (Hlsl.Len() > 1048576 || Attributes.Num() > 4096) return Refuse(TEXT("temporal_load_translation_budget_exceeded"));
	const auto Alias = InspectTemporalAlias(Variable, {}, ENiagaraScriptUsage::ParticleUpdateScript);
	if (PrimaryAttribute ? Alias->GetStringField(TEXT("limitation")) != TEXT("not_native_temporal_alias")
		: !Alias->GetBoolField(TEXT("temporal_alias_mapping_verified"))) return Refuse(TEXT("temporal_translation_alias_not_supported"));
	const bool Previous = !PrimaryAttribute && Alias->GetStringField(TEXT("alias_kind")) == TEXT("Previous");
	// Initial loads its own persisted attribute, never the current base value.
	const FString Source = Previous ? Alias->GetStringField(TEXT("source_variable")) : Variable.GetName().ToString();
	FString Basic = Source;
	if (!Basic.RemoveFromStart(TEXT("Particles."), ESearchCase::CaseSensitive)) return Refuse(TEXT("temporal_translation_particle_identity_not_supported"));
	for (const FString& Name : {Source, Variable.GetName().ToString()})
	{
		TArray<FString> Segments; Name.ParseIntoArray(Segments, TEXT("."), false);
		for (const FString& Segment : Segments)
		{
			if (Segment.IsEmpty()) return Refuse(TEXT("temporal_translation_symbol_requires_sanitization"));
			for (int32 At = 0; At < Segment.Len(); ++At)
				if (!((Segment[At] >= 'A' && Segment[At] <= 'Z') || (Segment[At] >= 'a' && Segment[At] <= 'z') || Segment[At] == '_'
					|| (At > 0 && Segment[At] >= '0' && Segment[At] <= '9'))) return Refuse(TEXT("temporal_translation_symbol_requires_sanitization"));
		}
	}
	uint64 FloatOffset = 0, IntOffset = 0; int32 Matches = 0; uint64 TargetFloat = 0, TargetInt = 0;
	for (const auto& Attribute : Attributes)
	{
		if (!Attribute.GetType().GetScriptStruct()) return Refuse(TEXT("temporal_script_attribute_layout_unavailable"));
		FNiagaraTypeLayoutInfo Layout; Layout.GenerateLayoutInfo(Attribute.GetType().GetScriptStruct());
		if (Layout.GetNumHalfComponents()) return Refuse(TEXT("temporal_half_register_mapping_not_supported"));
		if (Attribute.GetName() == FName(*Basic))
		{
			if (Attribute.GetType() != Variable.GetType()) return Refuse(TEXT("temporal_script_attribute_type_mismatch"));
			++Matches; TargetFloat = FloatOffset; TargetInt = IntOffset;
		}
		FloatOffset += Layout.GetNumFloatComponents(); IntOffset += Layout.GetNumInt32Components();
		if (FloatOffset > 65535 || IntOffset > 65535) return Refuse(TEXT("temporal_script_register_capacity_exceeded"));
	}
	if (Matches != 1) return Refuse(TEXT("temporal_script_attribute_missing_or_ambiguous"));
	const FString Signature = TEXT("void SimulateMain()"); const int32 Start = Hlsl.Find(Signature, ESearchCase::CaseSensitive);
	if (Start == INDEX_NONE || Hlsl.Find(Signature, ESearchCase::CaseSensitive, ESearchDir::FromStart, Start + Signature.Len()) != INDEX_NONE)
		return Refuse(TEXT("temporal_main_function_missing_or_ambiguous"));
	const int32 Open = Hlsl.Find(TEXT("{"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Start + Signature.Len());
	if (Open == INDEX_NONE || !Hlsl.Mid(Start + Signature.Len(), Open - Start - Signature.Len()).TrimStartAndEnd().IsEmpty())
		return Refuse(TEXT("temporal_main_definition_not_exact"));
	const int32 Boundary = Hlsl.Find(TEXT("ReadDataSets(Context);"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Open + 1);
	if (Open == INDEX_NONE || Boundary == INDEX_NONE || Boundary - Open > 65536) return Refuse(TEXT("temporal_load_prefix_missing_or_over_budget"));
	FString Prefix = Hlsl.Mid(Open + 1, Boundary - Open - 1);
	// Native stat instrumentation contains an inline comment. Accept only its
	// exact statement envelope, not arbitrary comments or conditional code.
	TArray<FString> PrefixLines; Prefix.ParseIntoArrayLines(PrefixLines, false);
	for (const auto& RawLine : PrefixLines)
	{
		const FString Line = RawLine.TrimStartAndEnd();
		for (const FString& Keyword : {FString(TEXT("if")), FString(TEXT("for")), FString(TEXT("while")), FString(TEXT("switch")), FString(TEXT("else")), FString(TEXT("do"))})
			if (Line.StartsWith(Keyword + TEXT("(")) || Line.StartsWith(Keyword + TEXT(" ")) || Line.StartsWith(Keyword + TEXT("\t")) || Line == Keyword)
				return Refuse(TEXT("temporal_conditional_load_prefix_not_supported"));
		if (Line.StartsWith(TEXT("#"))) return Refuse(TEXT("temporal_preprocessor_load_prefix_not_supported"));
	}
	for (auto& Line : PrefixLines)
	{
		const FString Trimmed = Line.TrimStartAndEnd();
		if (!Trimmed.StartsWith(TEXT("EnterStatScope(")) || !Trimmed.EndsWith(TEXT("*/);"))) continue;
		const int32 Comment = Trimmed.Find(TEXT(" /**"));
		if (Comment <= 15) continue;
		const FString Index = Trimmed.Mid(15, Comment - 15);
		bool Digits = !Index.IsEmpty(); for (const TCHAR Character : Index) Digits &= Character >= '0' && Character <= '9';
		const FString Label = Trimmed.Mid(Comment + 4, Trimmed.Len() - Comment - 8);
		if (Digits && !Label.Contains(TEXT("/*")) && !Label.Contains(TEXT("*/"))) Line.Empty();
	}
	Prefix = FString::Join(PrefixLines, TEXT("\n"));
	if (Prefix.Contains(TEXT("{")) || Prefix.Contains(TEXT("}")) || Prefix.Contains(TEXT("//")) || Prefix.Contains(TEXT("/*")))
		return Refuse(TEXT("temporal_conditional_or_commented_load_prefix_not_supported"));
	TArray<FString> Lines; Prefix.ParseIntoArrayLines(Lines, false);
	for (auto& Line : Lines)
	{
		// Native Previous copy uses a tab before its RHS Context name. Normalize
		// whitespace only; never sanitize identifiers or drop code tokens.
		TArray<FString> Tokens; Line.ParseIntoArrayWS(Tokens); Line = FString::Join(Tokens, TEXT(" "));
	}
	TArray<FString> Components; FString Operation = TEXT("Float");
	const auto Type = Variable.GetType();
	if (Type == FNiagaraTypeDefinition::GetFloatDef()) Components = {TEXT("")};
	else if (Type == FNiagaraTypeDefinition::GetIntDef() || Type == FNiagaraTypeDefinition::GetBoolDef())
	{ Components = {TEXT("")}; Operation = Type == FNiagaraTypeDefinition::GetBoolDef() ? TEXT("Bool") : TEXT("Int"); }
	else if (Type == FNiagaraTypeDefinition::GetVec2Def()) Components = {TEXT(".x"), TEXT(".y")};
	else if (Type == FNiagaraTypeDefinition::GetVec3Def() || Type == FNiagaraTypeDefinition::GetPositionDef()) Components = {TEXT(".x"), TEXT(".y"), TEXT(".z")};
	else if (Type == FNiagaraTypeDefinition::GetVec4Def()) Components = {TEXT(".x"), TEXT(".y"), TEXT(".z"), TEXT(".w")};
	else if (Type == FNiagaraTypeDefinition::GetColorDef()) Components = {TEXT(".r"), TEXT(".g"), TEXT(".b"), TEXT(".a")};
	else if (Type == FNiagaraTypeDefinition::GetIDDef()) { Components = {TEXT(".Index"), TEXT(".AcquireTag")}; Operation = TEXT("Int"); }
	else return Refuse(TEXT("temporal_load_component_type_not_supported"));
	int32 LastLoad = INDEX_NONE; TArray<TSharedPtr<FJsonValue>> Registers;
	for (int32 At = 0; At < Components.Num(); ++At)
	{
		const uint64 Register = (Operation == TEXT("Float") ? TargetFloat : TargetInt) + At;
		const FString Symbol = TEXT("Context.Map.") + Source + Components[At];
		const FString Statement = FString::Printf(TEXT("%s = InputData%s(0, %llu);"), *Symbol, *Operation, Register);
		int32 Count = 0, Found = INDEX_NONE;
		for (int32 Line = 0; Line < Lines.Num(); ++Line) if (Lines[Line].StartsWith(Symbol + TEXT(" =")))
		{ ++Count; if (Lines[Line] == Statement) Found = Line; }
		if (Count != 1 || Found == INDEX_NONE) return Refuse(TEXT("temporal_primary_load_register_not_exact_or_unique"));
		LastLoad = FMath::Max(LastLoad, Found);
		auto Row = MakeShared<FJsonObject>(); Row->SetStringField(TEXT("component"), Components[At]);
		Row->SetStringField(TEXT("operation"), Operation); Row->SetNumberField(TEXT("register_index"), static_cast<double>(Register));
		Registers.Add(MakeShared<FJsonValueObject>(Row));
	}
	if (!Previous)
	{
		Report->SetArrayField(TEXT("component_registers"), Registers);
		Report->SetStringField(TEXT("source_variable"), Source);
		Report->SetBoolField(TEXT("translated_load_mapping_verified"), true);
		Report->SetStringField(TEXT("classification"), TEXT("informational"));
		Report->SetStringField(TEXT("limitation"), PrimaryAttribute ? TEXT("native_primary_attribute_load_verified_not_source_origin_or_runtime") : TEXT("native_initial_attribute_load_verified_not_spawn_initialization_or_source_precedence"));
		return Report;
	}
	const FString TargetSymbol = TEXT("Context.Map.") + Variable.GetName().ToString();
	const FString Copy = TargetSymbol + TEXT(" = Context.Map.") + Source + TEXT(";"); int32 Copies = 0, CopyLine = INDEX_NONE;
	for (int32 At = 0; At < Lines.Num(); ++At)
	{
		if (Lines[At].StartsWith(TargetSymbol + TEXT("."))) return Refuse(TEXT("temporal_previous_component_overwrite_not_supported"));
		if (Lines[At].StartsWith(TargetSymbol + TEXT(" ="))) { ++Copies; if (Lines[At] == Copy) CopyLine = At; }
	}
	if (Copies != 1 || CopyLine <= LastLoad) return Refuse(TEXT("temporal_previous_copy_missing_ambiguous_or_before_load"));
	Report->SetArrayField(TEXT("component_registers"), Registers);
	Report->SetStringField(TEXT("source_variable"), Source); Report->SetStringField(TEXT("copy_statement"), Copy);
	Report->SetBoolField(TEXT("translated_load_mapping_verified"), true); Report->SetStringField(TEXT("classification"), TEXT("informational"));
	Report->SetStringField(TEXT("limitation"), TEXT("native_translation_verified_not_vm_execution_initialization_or_source_precedence"));
	return Report;
}

TSharedRef<FJsonObject> VFXForgeNiagaraStackAudit::InspectInitialSpawnTranslation(const FString& Hlsl,
	const TArray<FNiagaraVariableBase>& Attributes, const FNiagaraVariable& Variable, bool Interpolated)
{
	auto Report = MakeShared<FJsonObject>();
	Report->SetBoolField(TEXT("translated_initial_copy_verified"), false);
	auto SourceReceipt = MakeShared<FJsonObject>();
	SourceReceipt->SetBoolField(TEXT("translated_source_literal_verified"), false);
	SourceReceipt->SetBoolField(TEXT("translated_source_expression_verified"), false);
	SourceReceipt->SetBoolField(TEXT("runtime_value_verified"), false);
	SourceReceipt->SetBoolField(TEXT("whole_source_chain_verified"), false);
	SourceReceipt->SetStringField(TEXT("classification"), TEXT("unknown"));
	SourceReceipt->SetStringField(TEXT("scope"), TEXT("last_direct_typed_literal_assignment_before_native_initial_copy_not_graph_source_identity"));
	SourceReceipt->SetStringField(TEXT("limitation"), TEXT("initial_copy_or_source_literal_not_resolved"));
	Report->SetObjectField(TEXT("source_literal"), SourceReceipt);
	Report->SetBoolField(TEXT("initialization_verified"), false);
	Report->SetBoolField(TEXT("whole_source_chain_verified"), false);
	Report->SetStringField(TEXT("classification"), TEXT("unknown"));
	Report->SetStringField(TEXT("scope"), TEXT("retained_cpu_spawn_initial_copy_not_source_precedence_or_vm_execution"));
	Report->SetBoolField(TEXT("interpolated_spawn"), Interpolated);
	auto Refuse = [&](const TCHAR* Reason) { Report->SetStringField(TEXT("limitation"), Reason); return Report; };
	if (Hlsl.IsEmpty()) return Refuse(TEXT("initial_spawn_translation_not_retained_no_implicit_compile"));
	if (Hlsl.Len() > 1048576 || Attributes.Num() > 4096) return Refuse(TEXT("initial_spawn_translation_budget_exceeded"));
	const auto Alias = InspectTemporalAlias(Variable, {}, ENiagaraScriptUsage::ParticleUpdateScript);
	if (!Alias->GetBoolField(TEXT("temporal_alias_mapping_verified")) || Alias->GetStringField(TEXT("alias_kind")) != TEXT("Initial"))
		return Refuse(TEXT("initial_spawn_alias_not_supported"));
	const FString Target = Variable.GetName().ToString(), Source = Alias->GetStringField(TEXT("source_variable"));
	for (const FString& Name : {Target, Source})
	{
		TArray<FString> Segments; Name.ParseIntoArray(Segments, TEXT("."), false);
		for (const FString& Segment : Segments)
		{
			if (Segment.IsEmpty()) return Refuse(TEXT("initial_spawn_symbol_requires_sanitization"));
			for (int32 At = 0; At < Segment.Len(); ++At)
				if (!((Segment[At] >= 'A' && Segment[At] <= 'Z') || (Segment[At] >= 'a' && Segment[At] <= 'z') || Segment[At] == '_'
					|| (At > 0 && Segment[At] >= '0' && Segment[At] <= '9'))) return Refuse(TEXT("initial_spawn_symbol_requires_sanitization"));
		}
	}
	FString Basic = Target; Basic.RemoveFromStart(TEXT("Particles."), ESearchCase::CaseSensitive);
	int32 Matches = 0;
	for (const auto& Attribute : Attributes) if (Attribute.GetName() == FName(*Basic))
	{
		if (Attribute.GetType() != Variable.GetType()) return Refuse(TEXT("initial_spawn_attribute_type_mismatch"));
		++Matches;
	}
	if (Matches != 1) return Refuse(TEXT("initial_spawn_attribute_missing_or_ambiguous"));
	const FString Signature = Interpolated ? TEXT("void SimulateMapSpawn(inout FSimulationContext Context)") : TEXT("void Simulate(inout FSimulationContext Context)");
	const FString Begin = TEXT("// Begin HandleMissingDefaultValues"), End = TEXT("// End HandleMissingDefaultValues");
	const int32 Start = Hlsl.Find(Signature, ESearchCase::CaseSensitive);
	if (Start == INDEX_NONE || Hlsl.Find(Signature, ESearchCase::CaseSensitive, ESearchDir::FromStart, Start + Signature.Len()) != INDEX_NONE)
		return Refuse(TEXT("initial_spawn_simulate_missing_or_ambiguous"));
	const int32 Open = Hlsl.Find(TEXT("{"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Start + Signature.Len());
	const int32 First = Hlsl.Find(Begin, ESearchCase::CaseSensitive, ESearchDir::FromStart, Open + 1);
	const int32 Last = Hlsl.Find(End, ESearchCase::CaseSensitive, ESearchDir::FromStart, First + Begin.Len());
	if (Open == INDEX_NONE || First == INDEX_NONE || Last == INDEX_NONE || Last - Open > 262144
		|| !Hlsl.Mid(Start + Signature.Len(), Open - Start - Signature.Len()).TrimStartAndEnd().IsEmpty())
		return Refuse(TEXT("initial_spawn_default_block_unavailable_or_budget"));
	const int32 NextFunction = Hlsl.Find(TEXT("\nvoid "), ESearchCase::CaseSensitive, ESearchDir::FromStart, Open + 1);
	const int32 NextBegin = Hlsl.Find(Begin, ESearchCase::CaseSensitive, ESearchDir::FromStart, First + Begin.Len());
	const int32 NextEnd = Hlsl.Find(End, ESearchCase::CaseSensitive, ESearchDir::FromStart, Last + End.Len());
	if ((NextFunction != INDEX_NONE && Last >= NextFunction)
		|| (NextBegin != INDEX_NONE && (NextFunction == INDEX_NONE || NextBegin < NextFunction))
		|| (NextEnd != INDEX_NONE && (NextFunction == INDEX_NONE || NextEnd < NextFunction)))
		return Refuse(TEXT("initial_spawn_default_block_ambiguous"));
	// Limit this receipt to the direct, unconditional native body. Strip comments
	// lexically, never evaluate HLSL or infer a static branch from its expression.
	FString Prefix = Hlsl.Mid(Open + 1, Last - Open - 1), Clean;
	bool BlockComment = false, LineComment = false;
	for (int32 At = 0; At < Prefix.Len(); ++At)
	{
		const TCHAR C = Prefix[At], Next = At + 1 < Prefix.Len() ? Prefix[At + 1] : 0;
		if (LineComment) { if (C == '\n') { LineComment = false; Clean += C; } continue; }
		if (BlockComment) { if (C == '*' && Next == '/') { BlockComment = false; ++At; Clean += ' '; } continue; }
		if (C == '/' && Next == '/') { LineComment = true; ++At; Clean += ' '; continue; }
		if (C == '/' && Next == '*') { BlockComment = true; ++At; Clean += ' '; continue; }
		Clean += C;
	}
	if (BlockComment || Clean.Contains(TEXT("{")) || Clean.Contains(TEXT("}")) || Clean.Contains(TEXT("#"))
		|| Clean.Contains(TEXT("\"")) || Clean.Contains(TEXT("'"))) return Refuse(TEXT("initial_spawn_branch_or_lexical_context_not_supported"));
	TArray<FString> Words;
	FString WordText = Clean;
	for (TCHAR& C : WordText) if (!FChar::IsAlnum(C) && C != '_') C = ' ';
	WordText.ParseIntoArrayWS(Words);
	for (const auto& Word : Words) if (Word == TEXT("if") || Word == TEXT("else") || Word == TEXT("for") || Word == TEXT("while")
		|| Word == TEXT("do") || Word == TEXT("switch") || Word == TEXT("return")) return Refuse(TEXT("initial_spawn_control_flow_not_supported"));
	const FString Map = Interpolated ? TEXT("Context.MapSpawn.") : TEXT("Context.Map.");
	const FString Symbol = Map + Target;
	const FString Copy = Symbol + TEXT(" = ") + Map + Source + TEXT(";");
	TArray<FString> Lines; Clean.ParseIntoArrayLines(Lines, false);
	int32 Copies = 0;
	for (const auto& Line : Lines)
	{
		TArray<FString> Tokens; Line.ParseIntoArrayWS(Tokens); const FString Statement = FString::Join(Tokens, TEXT(" "));
		if (Statement.Contains(Symbol))
		{
			if (Statement != Copy) return Refuse(TEXT("initial_spawn_copy_not_exact_or_target_reused"));
			++Copies;
		}
	}
	if (Copies != 1) return Refuse(TEXT("initial_spawn_copy_missing_or_ambiguous"));
	TArray<FString> BlockLines; Hlsl.Mid(First + Begin.Len(), Last - First - Begin.Len()).ParseIntoArrayLines(BlockLines, false);
	int32 BlockCopies = 0;
	for (const auto& Line : BlockLines)
	{ TArray<FString> Tokens; Line.ParseIntoArrayWS(Tokens); if (FString::Join(Tokens, TEXT(" ")) == Copy) ++BlockCopies; }
	if (BlockCopies != 1) return Refuse(TEXT("initial_spawn_copy_outside_native_default_block"));
	// The copy alone says nothing about its RHS. Resolve only a final direct
	// float literal assignment in this unconditional prefix; never evaluate an
	// expression or borrow a literal from another map/function/stage.
	const FString SourceSymbol = Map + Source;
	bool PreviousHelperPreservesSource = false;
	const FString HelperSignature = TEXT("void HandlePreviousValuesForSpawn(inout FSimulationContext Context)");
	const int32 HelperStart = Hlsl.Find(HelperSignature, ESearchCase::CaseSensitive);
	if (HelperStart != INDEX_NONE && Hlsl.Find(HelperSignature, ESearchCase::CaseSensitive, ESearchDir::FromStart, HelperStart + HelperSignature.Len()) == INDEX_NONE)
	{
		const int32 HelperOpen = Hlsl.Find(TEXT("{"), ESearchCase::CaseSensitive, ESearchDir::FromStart, HelperStart + HelperSignature.Len());
		const int32 HelperClose = Hlsl.Find(TEXT("}"), ESearchCase::CaseSensitive, ESearchDir::FromStart, HelperOpen + 1);
		if (HelperOpen != INDEX_NONE && HelperClose != INDEX_NONE && HelperClose - HelperOpen <= 65536
			&& Hlsl.Mid(HelperStart + HelperSignature.Len(), HelperOpen - HelperStart - HelperSignature.Len()).TrimStartAndEnd().IsEmpty())
		{
			PreviousHelperPreservesSource = true;
			TArray<FString> HelperLines; Hlsl.Mid(HelperOpen + 1, HelperClose - HelperOpen - 1).ParseIntoArrayLines(HelperLines, false);
			const FString PreviousPrefix = Map + TEXT("Particles.Previous.");
			for (const auto& HelperLine : HelperLines)
			{
				TArray<FString> Tokens; HelperLine.ParseIntoArrayWS(Tokens); const FString Statement = FString::Join(Tokens, TEXT(" "));
				if (Statement.IsEmpty()) continue;
				const int32 Equal = Statement.Find(TEXT(" = "));
				if (Equal == INDEX_NONE || !Statement.StartsWith(PreviousPrefix)) { PreviousHelperPreservesSource = false; break; }
				const FString Name = Statement.Left(Equal).Mid(PreviousPrefix.Len());
				bool Identifier = !Name.IsEmpty();
				for (TCHAR C : Name) Identifier &= FChar::IsAlnum(C) || C == '_' || C == '.';
				if (!Identifier || Statement != PreviousPrefix + Name + TEXT(" = ") + Map + TEXT("Particles.") + Name + TEXT(";"))
				{ PreviousHelperPreservesSource = false; break; }
			}
		}
	}
	int32 WriterLine = INDEX_NONE, CopyLine = INDEX_NONE;
	FString Literal, WriterStatement; bool AmbiguousContext = false;
	for (int32 At = 0; At < Lines.Num(); ++At)
	{
		TArray<FString> Tokens; Lines[At].ParseIntoArrayWS(Tokens);
		Lines[At] = FString::Join(Tokens, TEXT(" "));
		if (Lines[At] == Copy) { CopyLine = At; break; }
		if (Lines[At].StartsWith(SourceSymbol + TEXT(" = ")))
		{
			WriterLine = At; WriterStatement = Lines[At];
			Literal = Lines[At].Mid(SourceSymbol.Len() + 3);
			if (!Literal.RemoveFromEnd(TEXT(";"))) Literal.Empty();
			AmbiguousContext = false;
		}
		else if (WriterLine != INDEX_NONE && Lines[At].Contains(TEXT("Context")))
		{
			if (Lines[At] == TEXT("HandlePreviousValuesForSpawn(Context);") && PreviousHelperPreservesSource) continue;
			// A call receiving Context could write the source by inout; component,
			// compound or multiple statements are outside this bounded proof.
			const int32 Equal = Lines[At].Find(TEXT(" = "));
			const FString LHS = Equal == INDEX_NONE ? FString() : Lines[At].Left(Equal);
			TArray<FString> Segments; LHS.ParseIntoArray(Segments, TEXT("."), false);
			bool PlainContextMember = Segments.Num() >= 2 && Segments[0] == TEXT("Context");
			for (const FString& Segment : Segments)
			{
				PlainContextMember &= !Segment.IsEmpty();
				for (int32 Index = 0; Index < Segment.Len(); ++Index)
					PlainContextMember &= (Segment[Index] >= 'A' && Segment[Index] <= 'Z') || (Segment[Index] >= 'a' && Segment[Index] <= 'z')
						|| Segment[Index] == '_' || (Index > 0 && Segment[Index] >= '0' && Segment[Index] <= '9');
			}
			FString RHS = Equal == INDEX_NONE ? FString() : Lines[At].Mid(Equal + 3);
			const bool SingleStatement = RHS.RemoveFromEnd(TEXT(";")) && !RHS.Contains(TEXT(";"));
			TArray<TSharedPtr<FJsonValue>> Components;
			const bool ClosedConstructor = SingleStatement && (ReadFloatConstructor(RHS, 2, Components)
				|| ReadFloatConstructor(RHS, 3, Components) || ReadFloatConstructor(RHS, 4, Components));
			if (Equal == INDEX_NONE || !PlainContextMember || !SingleStatement
				|| ((Lines[At].Contains(TEXT("(")) || Lines[At].Contains(TEXT(")"))) && !ClosedConstructor)
				|| Lines[At].Contains(TEXT("[")) || Lines[At].Contains(SourceSymbol)) AmbiguousContext = true;
		}
	}
	const FString ExpressionSignature = Variable.GetType() == FNiagaraTypeDefinition::GetFloatDef() && !AmbiguousContext && CopyLine > WriterLine
		? ReadClosedFloatTranslationSignature(Lines, WriterLine, Literal) : FString();
	SourceReceipt->SetStringField(TEXT("expression_signature"), ExpressionSignature);
	SourceReceipt->SetBoolField(TEXT("translated_source_expression_verified"), !ExpressionSignature.IsEmpty());
	SourceReceipt->SetStringField(TEXT("expression_scope"), TEXT("closed_float_add_mul_structure_not_evaluation_or_graph_identity"));
	SourceReceipt->SetStringField(TEXT("expression_limitation"), ExpressionSignature.IsEmpty()
		? TEXT("initial_expression_grammar_locals_or_intervening_context_not_verified")
		: TEXT("native_expression_structure_verified_graph_correspondence_not_yet_composed"));
	// Native GetConstant can materialize a local float declaration. Resolve only
	// one immutable, exact-name local hop; expression/call/ambiguous uses refuse.
	if (WriterLine != INDEX_NONE && !Literal.IsEmpty())
	{
		bool Identifier = true;
		for (int32 At = 0; At < Literal.Len(); ++At)
			Identifier &= (Literal[At] >= 'A' && Literal[At] <= 'Z') || (Literal[At] >= 'a' && Literal[At] <= 'z') || Literal[At] == '_'
				|| (At > 0 && Literal[At] >= '0' && Literal[At] <= '9');
		if (Identifier && Literal != TEXT("true") && Literal != TEXT("false"))
		{
			const FString Local = Literal, DeclarationPrefix = (Variable.GetType() == FNiagaraTypeDefinition::GetIntDef() ? TEXT("int ")
				: Variable.GetType() == FNiagaraTypeDefinition::GetBoolDef() ? TEXT("bool ")
				: Variable.GetType() == FNiagaraTypeDefinition::GetVec2Def() ? TEXT("float2 ")
				: Variable.GetType() == FNiagaraTypeDefinition::GetVec3Def() ? TEXT("float3 ")
				: (Variable.GetType() == FNiagaraTypeDefinition::GetVec4Def() || Variable.GetType() == FNiagaraTypeDefinition::GetColorDef()) ? TEXT("float4 ") : TEXT("float ")) + Local + TEXT(" = ");
			int32 Definitions = 0; FString LocalLiteral, Declaration;
			for (int32 At = 0; At < WriterLine; ++At)
			{
				if (Lines[At].StartsWith(DeclarationPrefix) && Lines[At].EndsWith(TEXT(";")))
				{ ++Definitions; Declaration = Lines[At]; LocalLiteral = Lines[At].Mid(DeclarationPrefix.Len()); LocalLiteral.RemoveFromEnd(TEXT(";")); }
				else
				{
					FString TokenText = Lines[At];
					for (TCHAR& C : TokenText) if (!FChar::IsAlnum(C) && C != '_') C = ' ';
					TArray<FString> Tokens; TokenText.ParseIntoArrayWS(Tokens);
					if (Tokens.Contains(Local)) Definitions += 2;
				}
			}
			if (Definitions == 1)
			{ Literal = LocalLiteral; SourceReceipt->SetStringField(TEXT("local_constant_declaration"), Declaration); }
			else Literal.Empty();
		}
	}
	if (Variable.GetType() == FNiagaraTypeDefinition::GetFloatDef() && Literal.EndsWith(TEXT("f"), ESearchCase::CaseSensitive)) Literal.LeftChopInline(1);
	bool Numeric = !Literal.IsEmpty() && Literal.Len() <= 128;
	int32 NumberAt = Numeric && (Literal[0] == '-' || Literal[0] == '+') ? 1 : 0, Digits = 0;
	while (NumberAt < Literal.Len() && FChar::IsDigit(Literal[NumberAt])) { ++NumberAt; ++Digits; }
	if (NumberAt < Literal.Len() && Literal[NumberAt] == '.')
	{ ++NumberAt; while (NumberAt < Literal.Len() && FChar::IsDigit(Literal[NumberAt])) { ++NumberAt; ++Digits; } }
	if (NumberAt < Literal.Len() && (Literal[NumberAt] == 'e' || Literal[NumberAt] == 'E'))
	{
		++NumberAt; if (NumberAt < Literal.Len() && (Literal[NumberAt] == '-' || Literal[NumberAt] == '+')) ++NumberAt;
		const int32 ExponentStart = NumberAt;
		while (NumberAt < Literal.Len() && FChar::IsDigit(Literal[NumberAt])) ++NumberAt;
		Numeric &= NumberAt > ExponentStart;
	}
	float Value = 0;
	Numeric &= Digits > 0 && NumberAt == Literal.Len() && LexTryParseString(Value, *Literal) && FMath::IsFinite(Value);
	double TypedValue = Value;
	bool Supported = Variable.GetType() == FNiagaraTypeDefinition::GetFloatDef();
	if (Variable.GetType() == FNiagaraTypeDefinition::GetIntDef())
	{
		Supported = true; int64 Integer = 0;
		const int32 StartDigit = !Literal.IsEmpty() && (Literal[0] == '-' || Literal[0] == '+') ? 1 : 0;
		Numeric = Literal.Len() > StartDigit && Literal.Len() <= 11;
		for (int32 At = StartDigit; Numeric && At < Literal.Len(); ++At) Numeric &= Literal[At] >= '0' && Literal[At] <= '9';
		Numeric &= LexTryParseString(Integer, *Literal) && Integer >= MIN_int32 && Integer <= MAX_int32;
		TypedValue = static_cast<double>(Integer);
	}
	else if (Variable.GetType() == FNiagaraTypeDefinition::GetBoolDef())
	{
		Supported = true; Numeric = Literal == TEXT("true") || Literal == TEXT("false"); TypedValue = Literal == TEXT("true") ? 1 : 0;
	}
	TArray<TSharedPtr<FJsonValue>> ComponentValues;
	const int32 Width = Variable.GetType() == FNiagaraTypeDefinition::GetVec2Def() ? 2
		: Variable.GetType() == FNiagaraTypeDefinition::GetVec3Def() ? 3
		: (Variable.GetType() == FNiagaraTypeDefinition::GetVec4Def() || Variable.GetType() == FNiagaraTypeDefinition::GetColorDef()) ? 4 : 0;
	if (Width)
	{
		Supported = true; Numeric = ReadFloatConstructor(Literal, Width, ComponentValues);
	}
	const bool SourceVerified = Supported && WriterLine != INDEX_NONE && CopyLine > WriterLine && Numeric && !AmbiguousContext;
	SourceReceipt->SetBoolField(TEXT("translated_source_literal_verified"), SourceVerified);
	SourceReceipt->SetStringField(TEXT("source_variable"), Source);
	SourceReceipt->SetStringField(TEXT("limitation"), SourceVerified ? TEXT("translated_final_literal_before_copy_not_source_node_identity_or_vm_execution")
		: TEXT("initial_source_not_supported_typed_literal_or_intervening_context_write_unresolved"));
	if (SourceVerified)
	{
		SourceReceipt->SetStringField(TEXT("classification"), TEXT("informational"));
		SourceReceipt->SetStringField(TEXT("writer_statement"), WriterStatement);
		if (Width) SourceReceipt->SetArrayField(TEXT("components"), ComponentValues);
		else SourceReceipt->SetNumberField(TEXT("value"), TypedValue);
	}
	Report->SetStringField(TEXT("source_variable"), Source);
	Report->SetStringField(TEXT("copy_statement"), Copy);
	Report->SetBoolField(TEXT("translated_initial_copy_verified"), true);
	Report->SetStringField(TEXT("classification"), TEXT("informational"));
	Report->SetStringField(TEXT("limitation"), TEXT("native_spawn_copy_observed_source_precedence_and_vm_initialization_not_verified"));
	return Report;
}

TSharedRef<FJsonObject> VFXForgeNiagaraStackAudit::InspectTemporalStorage(const UNiagaraSystem& System, int32 EmitterIndex,
	const FNiagaraVariable& Variable, ENiagaraScriptUsage Usage, const FGuid& UsageId, bool PrimaryAttribute)
{
	auto Report = MakeShared<FJsonObject>();
	Report->SetBoolField(TEXT("compiled_storage_verified"), false);
	Report->SetBoolField(TEXT("initialization_verified"), false);
	Report->SetBoolField(TEXT("load_mapping_verified"), false);
	Report->SetBoolField(TEXT("whole_source_chain_verified"), false);
	Report->SetStringField(TEXT("classification"), TEXT("unknown"));
	Report->SetStringField(TEXT("scope"), TEXT("current_cpu_particle_dataset_typed_storage_not_vm_mapping"));
	Report->SetNumberField(TEXT("stage_usage"), static_cast<int32>(Usage));
	Report->SetStringField(TEXT("stage_usage_id"), UsageId.ToString());
	const auto Alias = InspectTemporalAlias(Variable, {}, Usage);
	if (PrimaryAttribute ? !Variable.GetName().ToString().StartsWith(TEXT("Particles.")) || Variable.GetName() == TEXT("Particles.ID") || Variable.GetName() == TEXT("Particles.UniqueID")
		|| Alias->GetStringField(TEXT("limitation")) != TEXT("not_native_temporal_alias") : !Alias->GetBoolField(TEXT("temporal_alias_mapping_verified")))
	{ Report->SetStringField(TEXT("limitation"), PrimaryAttribute ? TEXT("primary_attribute_identity_or_intrinsic_not_supported") : Alias->GetStringField(TEXT("limitation"))); return Report; }
	if (!System.GetEmitterHandles().IsValidIndex(EmitterIndex) || !System.GetEmitterHandles()[EmitterIndex].GetIsEnabled())
	{ Report->SetStringField(TEXT("limitation"), TEXT("temporal_enabled_emitter_context_unavailable")); return Report; }
	const auto* Data = System.GetEmitterHandles()[EmitterIndex].GetEmitterData();
	Report->SetStringField(TEXT("emitter_handle_id"), System.GetEmitterHandles()[EmitterIndex].GetId().ToString());
	if (!Data || Data->SimTarget != ENiagaraSimTarget::CPUSim)
	{ Report->SetStringField(TEXT("limitation"), TEXT("temporal_gpu_storage_contract_not_supported")); return Report; }
	// Previous is copied from the base dataset at ParticleUpdate load, not from
	// a current-frame write. Event/interpolated/simulation-stage mapping needs its
	// own native execution context; never borrow this rule for those usages.
	if (Usage != ENiagaraScriptUsage::ParticleUpdateScript)
	{ Report->SetStringField(TEXT("limitation"), TEXT("temporal_usage_load_contract_not_supported")); return Report; }
	TArray<UNiagaraScript*> Scripts; Data->GetScripts(Scripts, false, false);
	if (Scripts.Num() > 256) { Report->SetStringField(TEXT("limitation"), TEXT("temporal_script_budget_exceeded")); return Report; }
	const UNiagaraScript* Stage = nullptr; int32 Matches = 0;
	for (const auto* Script : Scripts)
		if (Script && Script->GetUsage() == Usage && Script->GetUsageId() == UsageId) { Stage = Script; ++Matches; }
	const auto* Dataset = CurrentEmitterDataset(System, EmitterIndex);
	if (Matches != 1 || !Stage || !Stage->IsReadyToRun(ENiagaraSimTarget::CPUSim) || !Dataset)
	{ Report->SetStringField(TEXT("limitation"), TEXT("temporal_current_compiled_stage_unavailable")); return Report; }
	Report->SetStringField(TEXT("script_path"), Stage->GetPathName());
	const bool Previous = !PrimaryAttribute && Alias->GetStringField(TEXT("alias_kind")) == TEXT("Previous");
	FString NamespacedStorage = Previous ? Alias->GetStringField(TEXT("source_variable")) : Variable.GetName().ToString();
	Report->SetStringField(TEXT("namespaced_storage_variable"), NamespacedStorage);
	// Native translator emits Attributes via ResolveAsBasicAttribute(Var, false),
	// then GatherCompiledParticleAttributes copies those names into the dataset.
	// The helper is not exported: mirror ONLY its particle-prefix removal, never
	// sanitize, strip Initial/Previous again, or match a name suffix heuristically.
	if (!NamespacedStorage.RemoveFromStart(TEXT("Particles."), ESearchCase::IgnoreCase) || NamespacedStorage.IsEmpty())
	{ Report->SetStringField(TEXT("limitation"), TEXT("temporal_non_particle_storage_contract_not_supported")); return Report; }
	const FName StorageName(*NamespacedStorage);
	Report->SetStringField(TEXT("storage_variable"), StorageName.ToString());
	Report->SetStringField(TEXT("storage_type"), Variable.GetType().GetName());
	Report->SetStringField(TEXT("storage_name_provenance"), TEXT("native_resolve_as_basic_attribute_without_sanitization"));
	if (const auto* Struct = Variable.GetType().GetScriptStruct())
		if (Struct->GetMetaData(TEXT("NiagaraClearEachFrame")).Equals(TEXT("true"), ESearchCase::IgnoreCase))
		{ Report->SetStringField(TEXT("limitation"), TEXT("temporal_clear_each_frame_requires_default_load_contract")); return Report; }
	if (Dataset->Variables.Num() > 4096 || Dataset->VariableLayouts.Num() != Dataset->Variables.Num())
	{ Report->SetStringField(TEXT("limitation"), TEXT("temporal_dataset_layout_unavailable_or_budget")); return Report; }
	int32 Exact = 0, OtherType = 0, Slot = INDEX_NONE;
	for (int32 Index = 0; Index < Dataset->Variables.Num(); ++Index)
		if (Dataset->Variables[Index].GetName() == StorageName)
		{
			if (Dataset->Variables[Index].GetType() == Variable.GetType()) { ++Exact; Slot = Index; }
			else ++OtherType;
		}
	Report->SetNumberField(TEXT("exact_storage_matches"), Exact);
	Report->SetNumberField(TEXT("other_type_storage_matches"), OtherType);
	if (Exact != 1 || OtherType != 0)
	{ Report->SetStringField(TEXT("limitation"), TEXT("temporal_storage_missing_or_ambiguous_not_missing_source_proof")); return Report; }
	const auto Layout = InspectTemporalDatasetLayout(*Dataset, Slot);
	Report->SetObjectField(TEXT("component_layout"), Layout);
	if (!Layout->GetBoolField(TEXT("component_layout_verified")))
	{ Report->SetStringField(TEXT("limitation"), Layout->GetStringField(TEXT("limitation"))); return Report; }
	Report->SetBoolField(TEXT("compiled_storage_verified"), true);
	Report->SetObjectField(TEXT("load_translation"), InspectTemporalLoadTranslation(Stage->GetVMExecutableData().LastHlslTranslation, Stage->GetVMExecutableData().Attributes, Variable, PrimaryAttribute));
	if (!Previous && !PrimaryAttribute)
	{
		const UNiagaraScript* Spawn = nullptr; int32 SpawnMatches = 0;
		for (const auto* Script : Scripts) if (Script && (Script->GetUsage() == ENiagaraScriptUsage::ParticleSpawnScript
			|| Script->GetUsage() == ENiagaraScriptUsage::ParticleSpawnScriptInterpolated) && Script->GetUsageId() == UsageId)
		{ Spawn = Script; ++SpawnMatches; }
		auto SpawnReport = InspectInitialSpawnTranslation(SpawnMatches == 1 && Spawn && Spawn->AreScriptAndSourceSynchronized()
			&& Spawn->IsReadyToRun(ENiagaraSimTarget::CPUSim) ? Spawn->GetVMExecutableData().LastHlslTranslation : FString(),
			Spawn ? Spawn->GetVMExecutableData().Attributes : TArray<FNiagaraVariableBase>(), Variable,
			Spawn && Spawn->GetUsage() == ENiagaraScriptUsage::ParticleSpawnScriptInterpolated);
		if (Spawn) SpawnReport->SetStringField(TEXT("script_path"), Spawn->GetPathName());
		if (SpawnMatches != 1 || !Spawn || !Spawn->AreScriptAndSourceSynchronized() || !Spawn->IsReadyToRun(ENiagaraSimTarget::CPUSim))
			SpawnReport->SetStringField(TEXT("limitation"), TEXT("initial_spawn_current_stage_unavailable"));
		Report->SetObjectField(TEXT("spawn_translation"), SpawnReport);
	}
	Report->SetNumberField(TEXT("storage_slot"), Slot);
	Report->SetStringField(TEXT("native_load_rule"), PrimaryAttribute ? TEXT("particle_update_primary_attribute_dataset_load") : Previous ? TEXT("particle_update_previous_base_dataset_copy") : TEXT("particle_update_initial_attribute_dataset_load"));
	Report->SetStringField(TEXT("provenance"), TEXT("synchronized_cpu_stage_and_current_emitter_compiled_dataset_exact_type_slot"));
	Report->SetStringField(TEXT("limitation"), TEXT("typed_storage_verified_native_vm_mapping_and_initialization_not_verified"));
	Report->SetStringField(TEXT("reason"), TEXT("Đã xác minh chỗ lưu đúng kiểu trong dataset CPU hiện hành; chưa chứng minh ánh xạ thanh ghi VM, nguồn khởi tạo hoặc giá trị runtime. Không lấy write hiện tại làm Previous."));
	return Report;
}

bool VFXForgeNiagaraStackAudit::ValidateSystem(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& Result)
{
	if (Input.IsValid() && Input->HasField(TEXT("report_mode"))) return PagedAudit(Input, Result, true);
	if(!IsInGameThread()) return Fail(Result,TEXT("GAME_THREAD_REQUIRED"));
	FString Path;
	if(!Input.IsValid() || Input->Values.Num()!=1 || !Input->HasTypedField<EJson::String>(TEXT("asset_path")) || !Input->TryGetStringField(TEXT("asset_path"),Path) || Path.Len()>2048 || !Path.StartsWith(TEXT("/Game/"))) return Fail(Result,TEXT("INVALID_ARGUMENT"));
	auto* System=LoadObject<UNiagaraSystem>(nullptr,*Path);
	if(!System || System->GetPathName()!=Path) return Fail(Result,TEXT("SYSTEM_IDENTITY_UNAVAILABLE"));
	if(System->GetEmitterHandles().Num()>32) return Fail(Result,TEXT("EMITTER_BUDGET_EXCEEDED"));
	const bool Dirty=System->GetOutermost()->IsDirty(); TArray<TSharedPtr<FJsonValue>> Emitters;int32 TotalModules=0,TotalChecks=0;
	for(const auto& Handle:System->GetEmitterHandles())
	{
		if(!Handle.GetIsEnabled()) continue;
		const auto Versioned=Handle.GetInstance(); const auto* Data=Versioned.GetEmitterData();
		if(!Data) return Fail(Result,TEXT("HYDRATION_REQUIRED"));
		TArray<UNiagaraScript*> Scripts={System->GetSystemSpawnScript(),System->GetSystemUpdateScript(),Data->EmitterSpawnScriptProps.Script,Data->EmitterUpdateScriptProps.Script,Data->SpawnScriptProps.Script,Data->UpdateScriptProps.Script};
		for(const auto* Stage:Data->GetSimulationStages()) if(Stage && Stage->bEnabled) Scripts.Add(Stage->Script);
		TSharedPtr<FJsonObject> Receipt; if(!ValidateStages(Scripts,Receipt)){Result=Receipt;return false;}
		for(const auto& Stage:Receipt->GetArrayField(TEXT("stages"))) TotalModules+=Stage->AsObject()->GetArrayField(TEXT("modules")).Num();
		TotalChecks+=Receipt->GetArrayField(TEXT("cross_stage_checks")).Num();
		if(TotalModules>16384 || TotalChecks>16384) return Fail(Result,TEXT("SYSTEM_DEPENDENCY_BUDGET_EXCEEDED"));
		Receipt->SetStringField(TEXT("emitter_handle_id"),Handle.GetId().ToString());Receipt->SetStringField(TEXT("emitter_name"),Handle.GetName().ToString());
		if (Data->GetEventHandlers().Num() > 32 || Data->GetRenderers().Num() > 32) return Fail(Result, TEXT("EMITTER_CONTEXT_BUDGET_EXCEEDED"));
		TArray<TSharedPtr<FJsonValue>> Events, Renderers;
		const int32 EmitterIndex = static_cast<int32>(&Handle - System->GetEmitterHandles().GetData());
		const auto* CurrentData = CurrentEmitterDataset(*System, EmitterIndex);
		Receipt->SetStringField(TEXT("compiled_dataset_provenance"), CurrentData ? TEXT("system_ready_scripts_synchronized_no_pending_compile") : TEXT("unavailable_or_stale_not_used"));
		for (const auto& Event : Data->GetEventHandlers())
		{
			auto EventReceipt = InspectEventSource(*System, Handle.GetId(), Event);
			// Event scripts have a distinct execution context; do not append them to linear AllScripts order.
			if (Event.Script)
			{
				auto Args = MakeShared<FJsonObject>(); Args->SetStringField(TEXT("script_path"), Event.Script->GetPathName());
				TSharedPtr<FJsonObject> EventStack; Validate(Args, EventStack);
				EventReceipt->SetObjectField(TEXT("stack"), EventStack);
				const TArray<TSharedPtr<FJsonValue>>* Modules = nullptr;
				if (EventStack->TryGetArrayField(TEXT("modules"), Modules)) TotalModules += Modules->Num();
				const TArray<TSharedPtr<FJsonValue>>* EventChecks = nullptr;
				if (EventStack->TryGetArrayField(TEXT("checks"), EventChecks)) TotalChecks += EventChecks->Num();
				if (TotalModules > 16384 || TotalChecks > 16384) return Fail(Result, TEXT("SYSTEM_DEPENDENCY_BUDGET_EXCEEDED"));
			}
			Events.Add(MakeShared<FJsonValueObject>(EventReceipt));
		}
		for (auto* Renderer : Data->GetRenderers())
		{
			if (!Renderer) return Fail(Result, TEXT("RENDERER_IDENTITY_UNAVAILABLE"));
			Renderers.Add(MakeShared<FJsonValueObject>(InspectRenderer(*Renderer, CurrentData)));
		}
		Receipt->SetArrayField(TEXT("event_handlers"), Events); Receipt->SetArrayField(TEXT("renderer_declarations"), Renderers);
		Emitters.Add(MakeShared<FJsonValueObject>(Receipt));
	}
	Result=MakeShared<FJsonObject>();Result->SetBoolField(TEXT("success"),true);Result->SetStringField(TEXT("asset_path"),Path);
	Result->SetStringField(TEXT("scope"),TEXT("native_declared_dependencies_per_enabled_emitter_execution_order"));Result->SetArrayField(TEXT("emitters"),Emitters);
	Result->SetBoolField(TEXT("event_handlers_checked"),false);Result->SetBoolField(TEXT("variable_dataflow_checked"),false);Result->SetBoolField(TEXT("renderer_bindings_checked"),false);Result->SetBoolField(TEXT("art_accepted"),false);
	Result->SetStringField(TEXT("status"),Emitters.IsEmpty()?TEXT("no_enabled_emitter_contexts"):TEXT("inspect_stage_and_cross_stage_receipts_not_full_dataflow_certificate"));
	const auto SystemHistory = ReadSystemHistory(*System);
	Result->SetObjectField(TEXT("system_parameter_map_history"), SystemHistory);
	const TArray<TSharedPtr<FJsonValue>>* Contexts = nullptr;
	if (SystemHistory->TryGetArrayField(TEXT("contexts"), Contexts))
		for (const auto& EmitterValue : Emitters)
			for (const auto& EventValue : EmitterValue->AsObject()->GetArrayField(TEXT("event_handlers")))
			{
				const auto Event = EventValue->AsObject();
				const TSharedPtr<FJsonObject>* ContractPtr = nullptr;
				if (!Event->TryGetObjectField(TEXT("compiled_contract"), ContractPtr)) continue;
				const auto Contract = *ContractPtr;
				const TArray<TSharedPtr<FJsonValue>>* Generators = nullptr;
				const TArray<TSharedPtr<FJsonValue>>* ReadIds = nullptr;
				if (!Contract->TryGetArrayField(TEXT("compiled_generators"), Generators) || Generators->IsEmpty()
					|| !Contract->TryGetArrayField(TEXT("receiver_read_dataset_ids"), ReadIds) || ReadIds->Num() != 1) continue;
				TSharedPtr<FJsonObject> Payload; int32 Matches = 0;
				for (const auto& ContextValue : *Contexts)
				{
					const auto Context = ContextValue->AsObject();
					if (Context->GetStringField(TEXT("emitter_handle_id")) != Event->GetStringField(TEXT("consumer_emitter_handle_id"))) continue;
					for (const auto& PayloadValue : Context->GetArrayField(TEXT("event_payload_observations")))
						if (PayloadValue->AsObject()->GetStringField(TEXT("event_usage_id")) == Event->GetStringField(TEXT("stage_usage_id")))
						{ Payload = PayloadValue->AsObject(); ++Matches; }
				}
				if (Matches != 1 || Payload->GetStringField(TEXT("local_read_dataset")) != (*ReadIds)[0]->AsString()) continue;
				const auto& ReceiverFields = Payload->GetArrayField(TEXT("ordered_receiver_fields"));
				const UNiagaraScript* ReceiverScript = nullptr; int32 ScriptMatches = 0;
				for (const auto& Handle : System->GetEmitterHandles())
					if (Handle.GetId().ToString() == Event->GetStringField(TEXT("consumer_emitter_handle_id")) && Handle.GetEmitterData())
						for (const auto& Handler : Handle.GetEmitterData()->GetEventHandlers())
							if (Handler.Script && Handler.Script->GetUsageId().ToString() == Event->GetStringField(TEXT("stage_usage_id"))) { ReceiverScript = Handler.Script; ++ScriptMatches; }
				const auto ReceiverRegisters = InspectEventRegisters(ScriptMatches == 1 ? ReceiverScript->GetVMExecutableData().LastHlslTranslation : FString(),
					Payload->GetStringField(TEXT("local_read_dataset")), ReceiverFields, true, 1);
				Contract->SetObjectField(TEXT("compiled_read_registers"), ReceiverRegisters);
				bool MappingAvailable = ReceiverRegisters->GetBoolField(TEXT("register_layout_verified")), MappingCompatible = MappingAvailable;
				TArray<TSharedPtr<FJsonValue>> MappingDifferences;
				bool Same = !ReceiverFields.IsEmpty();
				TArray<TSharedPtr<FJsonValue>> Comparisons;
				for (const auto& Generator : *Generators)
				{
					const auto& SenderFields = Generator->AsObject()->GetArrayField(TEXT("ordered_payload_fields"));
					const auto Comparison = CompareEventPayload(SenderFields, ReceiverFields);
					Comparison->SetObjectField(TEXT("sender_dataset"), Generator->AsObject());
					Same &= Comparison->GetBoolField(TEXT("exact_ordered_layout_match"));
					Comparisons.Add(MakeShared<FJsonValueObject>(Comparison));
					const auto WriterRegisters = Generator->AsObject()->GetObjectField(TEXT("compiled_write_registers"));
					const bool WriterVerified = WriterRegisters->GetBoolField(TEXT("register_layout_verified"));
					MappingAvailable &= WriterVerified;
					if (WriterVerified && ReceiverRegisters->GetBoolField(TEXT("register_layout_verified")))
						for (const auto& ReadValue : ReceiverRegisters->GetArrayField(TEXT("component_registers")))
						{
							const auto ReadRegister = ReadValue->AsObject(); TSharedPtr<FJsonObject> WriterRegister;
							for (const auto& WriteValue : WriterRegisters->GetArrayField(TEXT("component_registers")))
								if (WriteValue->AsObject()->GetStringField(TEXT("buffer")) == ReadRegister->GetStringField(TEXT("buffer"))
									&& WriteValue->AsObject()->GetNumberField(TEXT("register_index")) == ReadRegister->GetNumberField(TEXT("register_index"))) { WriterRegister = WriteValue->AsObject(); break; }
							if (!WriterRegister || WriterRegister->GetStringField(TEXT("variable")) != ReadRegister->GetStringField(TEXT("variable"))
								|| WriterRegister->GetStringField(TEXT("type")) != ReadRegister->GetStringField(TEXT("type"))
								|| WriterRegister->GetStringField(TEXT("component")) != ReadRegister->GetStringField(TEXT("component")))
							{
								MappingCompatible = false; auto Difference = MakeShared<FJsonObject>(); Difference->SetObjectField(TEXT("receiver_component"), ReadRegister);
								if (WriterRegister) Difference->SetObjectField(TEXT("sender_component"), WriterRegister);
								Difference->SetStringField(TEXT("sender_script_path"), Generator->AsObject()->GetStringField(TEXT("script_path")));
								MappingDifferences.Add(MakeShared<FJsonValueObject>(Difference));
							}
						}
				}
				Contract->SetBoolField(TEXT("native_register_mapping_available"), MappingAvailable);
				Contract->SetBoolField(TEXT("native_register_mapping_compatible"), MappingAvailable && MappingCompatible);
				Contract->SetArrayField(TEXT("register_mapping_differences"), MappingDifferences);
				Contract->SetStringField(TEXT("register_mapping_scope"), TEXT("current_generated_cpu_event_slot_1_component_layout_not_vm_execution_or_delivery"));
				if (MappingAvailable && !MappingCompatible)
				{
					Contract->SetStringField(TEXT("classification"), TEXT("proven_violation"));
					Contract->SetStringField(TEXT("reason"), TEXT("Bản dịch CPU hiện hành đọc thanh ghi dữ liệu khác field/component do nguồn phát ghi tại cùng chỉ số; ánh xạ sự kiện không tương thích."));
				}
				Contract->SetArrayField(TEXT("payload_layout_comparisons"), Comparisons);
				Contract->SetBoolField(TEXT("receiver_payload_schema_verified"), Same);
				Contract->SetStringField(TEXT("schema_scope"), TEXT("exact_ordered_name_type_match_current_cpu_sender_and_contextual_receiver"));
				Contract->SetStringField(TEXT("receiver_node_id"), Payload->GetStringField(TEXT("node_id")));
				Contract->SetStringField(TEXT("limitation"), Same ? TEXT("runtime_event_delivery_not_verified") : TEXT("receiver_sender_layout_mismatch_requires_native_mapping_review"));
				Payload->SetBoolField(TEXT("sender_receiver_schema_verified"), Same);
				Payload->SetStringField(TEXT("reason"), Same ? TEXT("Tên, kiểu và thứ tự field nhận khớp mọi dataset phát CPU hiện hành; không chứng minh giao sự kiện runtime.") : TEXT("Schema nhận không khớp chính xác dataset phát; cần kiểm tra ánh xạ native, không tự sửa asset."));
			}
	Result->SetBoolField(TEXT("read_only"),true);Result->SetBoolField(TEXT("package_dirty_unchanged"),Dirty==System->GetOutermost()->IsDirty());return true;
}
