#include "VFXForgeNiagaraInputGuard.h"
#include "VFXForgeNiagaraInspection.h"
#include "VFXForgeNiagaraStackAccess.h"
#include "VFXForgeNiagaraValueCodec.h"
#include "VFXForgeToolRegistry.h"
#include "VFXForgeMcpServer.h"
#include "VFXForgeNiagaraModuleInputOperations.h"
#include "UObject/Package.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraScript.h"
#include "NiagaraSystem.h"
#include "NiagaraCommon.h"
#include "ScopedTransaction.h"
#include "Misc/ScopeExit.h"
#include "ViewModels/Stack/NiagaraParameterHandle.h"
#include "HAL/PlatformTime.h"
#include "Serialization/JsonSerializer.h"
#include "Policies/CondensedJsonPrintPolicy.h"

namespace VFXForgeNiagaraInputGuard
{
struct FStoredValue { FNiagaraVariable Variable; TArray<uint8> Bytes; };
struct FStore { TWeakObjectPtr<UNiagaraScript> Script; FString Path; TArray<FStoredValue> Values; };
struct FState
{
	TWeakObjectPtr<UNiagaraSystem> System;
	TWeakObjectPtr<UNiagaraNodeFunctionCall> Module;
	FGuid ModuleId;
	FString Asset, Emitter, Stage, ModuleName, InputName, Type, GraphText;
	FNiagaraVariable Allowed;
	TArray<FStore> Stores;
	TMap<FString, TArray<FNiagaraVariable>> BatchAllowedByScript;
	double Expires = 0;
};
namespace
{
TMap<FString, TSharedPtr<FState>> Tokens;
struct FBatch
{
	FString Session, Checkpoint;
	TArray<TSharedPtr<FState>> States;
	TArray<TSharedPtr<FJsonObject>> Writes;
	TArray<TArray<uint8>> DesiredBytes;
	double Expires = 0;
};
TMap<FString, FBatch> Batches;
#if WITH_DEV_AUTOMATION_TESTS
bool Fault = false;
int32 BatchFaultIndex = INDEX_NONE;
bool BatchRecoveryFault = false;
#endif
bool GuardError(TSharedPtr<FJsonObject>& Result, const TCHAR* Code)
{
	Result = MakeShared<FJsonObject>(); Result->SetBoolField(TEXT("success"), false); Result->SetStringField(TEXT("error_code"), Code); return false;
}
bool Field(const TSharedPtr<FJsonObject>& Input, const TCHAR* Key, FString& Value)
{
	return Input.IsValid() && Input->HasTypedField<EJson::String>(Key) && Input->TryGetStringField(Key, Value) && !Value.IsEmpty() && Value.Len() < 2048;
}
bool SafeJson(const TSharedPtr<FJsonValue>& Value, int32 Depth = 0, bool bNoReferences = false)
{
	if (!Value.IsValid() || Depth > 48) return false;
	if (Value->Type == EJson::Number) return FMath::IsFinite(Value->AsNumber());
	if (Value->Type == EJson::Array) { for (const auto& Child : Value->AsArray()) if (!SafeJson(Child, Depth + 1, bNoReferences)) return false; }
	if (Value->Type == EJson::Object)
	{
		const auto Object = Value->AsObject();
		for (const auto& Pair : Object->Values)
		{
			if ((FString(*Pair.Key).Contains(TEXT("truncated")) && Pair.Value->Type == EJson::Boolean && Pair.Value->AsBool())
				|| ((Pair.Key == TEXT("truncated_values") || Pair.Key == TEXT("export_text_fallbacks")) && Pair.Value->Type == EJson::Number && Pair.Value->AsNumber() > 0)) return false;
			if (bNoReferences && Pair.Key == TEXT("object_path") && Pair.Value->Type == EJson::String && !Pair.Value->AsString().IsEmpty()) return false;
			if (Pair.Key == TEXT("data_interface") && Pair.Value->Type == EJson::Object)
			{
				const auto DI = Pair.Value->AsObject();
				const TSharedPtr<FJsonObject>* Properties = nullptr;
				if (!DI->TryGetObjectField(TEXT("properties"), Properties) || !Properties || !SafeJson(MakeShared<FJsonValueObject>(*Properties), Depth+1, true)) return false;
			}
			if (!SafeJson(Pair.Value, Depth+1, bNoReferences)) return false;
		}
	}
	return true;
}
TSharedPtr<FJsonValue> SortedJson(const TSharedPtr<FJsonValue>& Value)
{
	if (Value->Type == EJson::Object)
	{
		auto Result = MakeShared<FJsonObject>(); TMap<FString,TSharedPtr<FJsonValue>> Fields;
		for (const auto& Pair:Value->AsObject()->Values) Fields.Add(FString(*Pair.Key),Pair.Value);
		TArray<FString> Keys; Fields.GetKeys(Keys); Keys.Sort();
		for (const auto& Key : Keys) Result->SetField(Key, SortedJson(Fields[Key]));
		return MakeShared<FJsonValueObject>(Result);
	}
	if (Value->Type == EJson::Array) { TArray<TSharedPtr<FJsonValue>> Values; for (const auto& Child : Value->AsArray()) Values.Add(SortedJson(Child)); return MakeShared<FJsonValueArray>(Values); }
	return Value;
}
bool GraphText(const FState& State, FString& Text, TSharedPtr<FJsonObject>& Error)
{
	if (!State.System.IsValid() || !State.Module.IsValid() || State.Module->NodeGuid != State.ModuleId || State.Stores.IsEmpty() || !State.Stores[0].Script.IsValid()) return GuardError(Error, TEXT("GUARD_TARGET_CHANGED"));
	TSharedPtr<FJsonObject> Graph;
	if (!FVFXForgeNiagaraInspection::InspectScriptGraph(State.Stores[0].Script->GetPathName(), 512, 512, Graph)) { Error = Graph; return false; }
	const auto Nodes = Graph->GetArrayField(TEXT("nodes"));
	if (Graph->GetBoolField(TEXT("nodes_truncated")) || !SafeJson(MakeShared<FJsonValueArray>(Nodes))) return GuardError(Error, TEXT("GUARD_SOURCE_COVERAGE_UNSUPPORTED"));
	FJsonSerializer::Serialize(SortedJson(MakeShared<FJsonValueArray>(Nodes)), TEXT(""), TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text));
	if (Text.Len() > 1048576) return GuardError(Error, TEXT("GUARD_SNAPSHOT_BUDGET"));
	return true;
}
bool ReadStore(UNiagaraScript& Script, TArray<FStoredValue>& Values, TSharedPtr<FJsonObject>& Error)
{
	int32 Bytes = 0;
	for (const auto& Variable : Script.RapidIterationParameters.ReadParameterVariables())
	{
		const int32 Size = Variable.GetType().GetSize(); const auto* Data = Script.RapidIterationParameters.GetParameterData(Variable);
		if (Variable.GetType().IsDataInterface() || Variable.GetType().IsUObject() || Size <= 0 || Size > 65536 || !Data) return GuardError(Error, TEXT("GUARD_STORE_TYPE_UNSUPPORTED"));
		Bytes += Size; if (Bytes > 1048576 || Values.Num() >= 4096) return GuardError(Error, TEXT("GUARD_SNAPSHOT_BUDGET"));
		FStoredValue Value; Value.Variable = FNiagaraVariable(Variable.GetType(), Variable.GetName()); Value.Bytes.Append(Data, Size); Values.Add(MoveTemp(Value));
	}
	return true;
}
bool StoresEqual(const FState& State, bool bBefore, TSharedPtr<FJsonObject>& Error)
{
	for (const auto& Store : State.Stores)
	{
		if (!Store.Script.IsValid() || Store.Script->GetPathName() != Store.Path) return GuardError(Error, TEXT("GUARD_TARGET_CHANGED"));
		TArray<FStoredValue> Current; if (!ReadStore(*Store.Script, Current, Error)) return false;
		auto RemoveAllowed = [&](TArray<FStoredValue>& Values)
		{
			if (!bBefore) Values.RemoveAll([&](const FStoredValue& Value)
			{
				const auto* BatchAllowed = State.BatchAllowedByScript.Find(Store.Path);
				return BatchAllowed ? BatchAllowed->Contains(Value.Variable) : Value.Variable == State.Allowed;
			});
		};
		TArray<FStoredValue> Expected = Store.Values; RemoveAllowed(Current); RemoveAllowed(Expected);
		if (Current.Num() != Expected.Num()) return GuardError(Error, TEXT("INPUT_INVARIANT_CHANGED"));
		for (const auto& Value : Expected)
		{
			const auto* Found = Current.FindByPredicate([&](const FStoredValue& Item) { return Item.Variable == Value.Variable; });
			if (!Found || Found->Bytes != Value.Bytes) return GuardError(Error, TEXT("INPUT_INVARIANT_CHANGED"));
		}
	}
	return true;
}
}

bool PlanBatch(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result);
bool ApplyBatch(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result);
static bool CaptureInternal(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result, bool bBatchOwnsPendingCompile);

void Register(FVFXForgeToolRegistry& Registry)
{
	FVFXForgeToolDefinition Tool; Tool.ToolsetName = TEXT("Niagara"); Tool.Name = TEXT("capture_niagara_input_guard");
	Tool.Description = TEXT("Capture a one-use five-minute guard for one numeric rapid-iteration literal write. Locks other RI bytes in targeted stage scripts and inspected stage-graph node/pin/inline-DI fields. Not whole-system, referenced-asset, renderer, other-writer or visual locking. Incomplete snapshots refuse; no mutation/compile/save.");
	Tool.InputSchema = MakeShared<FJsonObject>(); Tool.InputSchema->SetStringField(TEXT("type"), TEXT("object")); Tool.InputSchema->SetBoolField(TEXT("additionalProperties"), false);
	TSharedRef<FJsonObject> Props = MakeShared<FJsonObject>(); TArray<TSharedPtr<FJsonValue>> Required;
	for (const TCHAR* Key : { TEXT("asset_path"), TEXT("emitter_name"), TEXT("stage"), TEXT("module_name"), TEXT("input_name"), TEXT("input_type") })
	{
		TSharedRef<FJsonObject> Prop = MakeShared<FJsonObject>(); Prop->SetStringField(TEXT("type"), TEXT("string")); Props->SetObjectField(Key, Prop); Required.Add(MakeShared<FJsonValueString>(Key));
	}
	Tool.InputSchema->SetObjectField(TEXT("properties"), Props); Tool.InputSchema->SetArrayField(TEXT("required"), Required); Tool.Execute = FVFXForgeToolExecute::CreateStatic(&Capture);
	FString Message; if (!Registry.RegisterTool(Tool, Message)) UE_LOG(LogTemp, Error, TEXT("Input guard registration: %s"), *Message);
	for (bool bApply : {false, true})
	{
		FVFXForgeToolDefinition BatchTool;
		BatchTool.ToolsetName = TEXT("Niagara");
		BatchTool.Name = bApply ? TEXT("apply_niagara_input_batch") : TEXT("plan_niagara_input_batch");
		BatchTool.Description = bApply
			? TEXT("Apply a validated numeric literal plan in its authenticated MCP session and checkpoint. Up to 32 edits; verify invariants and attempt recovery on failure. In-memory only, no save or whole-system lock.")
			: TEXT("Plan up to 32 numeric literal edits for one system using the existing input guard. No write, compile or save. Curves, sources, bool/enum/static inputs and incomplete snapshots are refused.");
		BatchTool.InputSchema = MakeShared<FJsonObject>();
		BatchTool.InputSchema->SetStringField(TEXT("type"), TEXT("object"));
		BatchTool.InputSchema->SetBoolField(TEXT("additionalProperties"), false);
		auto BatchProps = MakeShared<FJsonObject>(); TArray<TSharedPtr<FJsonValue>> BatchRequired;
		for (const TCHAR* Key : (bApply ? TArray<const TCHAR*>{TEXT("plan_id"), TEXT("checkpoint")} : TArray<const TCHAR*>{TEXT("asset_path")}))
		{
			auto Property = MakeShared<FJsonObject>(); Property->SetStringField(TEXT("type"), TEXT("string"));
			BatchProps->SetObjectField(Key, Property); BatchRequired.Add(MakeShared<FJsonValueString>(Key));
		}
		if (!bApply)
		{
			auto Edits = MakeShared<FJsonObject>(); Edits->SetStringField(TEXT("type"), TEXT("array"));
			Edits->SetNumberField(TEXT("minItems"), 1); Edits->SetNumberField(TEXT("maxItems"), 32);
			auto Item = MakeShared<FJsonObject>(); Item->SetStringField(TEXT("type"), TEXT("object")); Item->SetBoolField(TEXT("additionalProperties"), false);
			auto ItemProps = MakeShared<FJsonObject>(); TArray<TSharedPtr<FJsonValue>> ItemRequired;
			for (const TCHAR* Key : {TEXT("emitter_name"), TEXT("stage"), TEXT("module_name"), TEXT("input_name"), TEXT("input_type"), TEXT("value")})
			{
				auto Property = MakeShared<FJsonObject>();
				if (FString(Key) != TEXT("value")) Property->SetStringField(TEXT("type"), TEXT("string"));
				ItemProps->SetObjectField(Key, Property); ItemRequired.Add(MakeShared<FJsonValueString>(Key));
			}
			Item->SetObjectField(TEXT("properties"), ItemProps); Item->SetArrayField(TEXT("required"), ItemRequired);
			Edits->SetObjectField(TEXT("items"), Item); BatchProps->SetObjectField(TEXT("edits"), Edits); BatchRequired.Add(MakeShared<FJsonValueString>(TEXT("edits")));
		}
		BatchTool.InputSchema->SetObjectField(TEXT("properties"), BatchProps); BatchTool.InputSchema->SetArrayField(TEXT("required"), BatchRequired);
		BatchTool.Execute = FVFXForgeToolExecute::CreateStatic(bApply ? &ApplyBatch : &PlanBatch);
		if (!Registry.RegisterTool(BatchTool, Message)) UE_LOG(LogTemp, Error, TEXT("Input batch registration: %s"), *Message);
	}
}
void Shutdown() { Tokens.Empty(); Batches.Empty(); }
bool Capture(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result)
{
	return CaptureInternal(Input, Result, false);
}
static bool CaptureInternal(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result, bool bBatchOwnsPendingCompile)
{
	if (!IsInGameThread()) return GuardError(Result, TEXT("GAME_THREAD_REQUIRED"));
	TSharedPtr<FState> State = MakeShared<FState>();
	if (!Input.IsValid() || Input->Values.Num() != 6 || !Field(Input,TEXT("asset_path"),State->Asset) || !Field(Input,TEXT("emitter_name"),State->Emitter) || !Field(Input,TEXT("stage"),State->Stage)
		|| !Field(Input,TEXT("module_name"),State->ModuleName) || !Field(Input,TEXT("input_name"),State->InputName) || !Field(Input,TEXT("input_type"),State->Type)) return GuardError(Result,TEXT("INVALID_ARGUMENT"));
	FString Code, Message; auto* System = FVFXForgeNiagaraInspection::LoadSystem(State->Asset, Code, Message);
	if (!System) return GuardError(Result, TEXT("GUARD_SYSTEM_UNAVAILABLE"));
	if (System->GetPathName() != State->Asset || (!bBatchOwnsPendingCompile && System->HasOutstandingCompilationRequests())) return GuardError(Result, TEXT("GUARD_SYSTEM_NOT_STABLE"));
	State->System = System;
	VFXForgeNiagaraModuleTarget::FResolvedModule Target;
	if (!VFXForgeNiagaraModuleTarget::ResolveModule(*System,State->Emitter,State->Stage,State->ModuleName,Target,Result)) return false;
	const auto* Type = VFXForgeNiagaraValueCodec::ResolveWritableType(State->Type.ToLower());
	if (!Type || Type->IsStatic() || Type->IsEnum() || *Type == FNiagaraTypeDefinition::GetBoolDef()) return GuardError(Result,TEXT("GUARD_LITERAL_PROFILE_UNSUPPORTED"));
	FNiagaraVariable Variable;
	if (!VFXForgeNiagaraModuleTarget::FindWritableModuleInput(*System,Target,State->InputName,*Type,State->Type,Variable,Result)) return false;
	if (Variable.GetType().IsStatic()) return GuardError(Result,TEXT("GUARD_LITERAL_PROFILE_UNSUPPORTED"));
	const auto Aliased = FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(Variable.GetName(), FName(*Target.ModuleNode->GetFunctionName()));
	if (VFXForgeNiagaraStackAccess::FindStackFunctionInputOverridePin(*Target.ModuleNode,Aliased.GetParameterHandleString())) return GuardError(Result,TEXT("GUARD_LITERAL_PROFILE_UNSUPPORTED"));
	State->Allowed = FNiagaraUtilities::ConvertVariableToRapidIterationConstantName(FNiagaraVariable(*Type,Aliased.GetParameterHandleString()),Target.EmitterUniqueName.IsEmpty()?nullptr:*Target.EmitterUniqueName,Target.Stage.Usage);
	State->Module = Target.ModuleNode; State->ModuleId = Target.ModuleNode->NodeGuid;
	for (auto* Script : Target.Scripts) { FStore Store; Store.Script = Script; Store.Path = Script->GetPathName(); if (!ReadStore(*Script,Store.Values,Result)) return false; State->Stores.Add(MoveTemp(Store)); }
	if (!GraphText(*State,State->GraphText,Result)) return false;
	const double Now = FPlatformTime::Seconds(); for (auto It=Tokens.CreateIterator(); It; ++It) if (It.Value()->Expires<=Now || !It.Value()->System.IsValid()) It.RemoveCurrent();
	if (Tokens.Num() >= 16) return GuardError(Result,TEXT("GUARD_CAPACITY"));
	const FString Token = FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphens); State->Expires=Now+300; Tokens.Add(Token,State);
	Result=MakeShared<FJsonObject>(); Result->SetBoolField(TEXT("success"),true); Result->SetStringField(TEXT("input_guard_token"),Token);
	Result->SetStringField(TEXT("guard_profile"),TEXT("numeric_ri_literal_other_stage_ri_and_inspected_graph_fields")); Result->SetNumberField(TEXT("expires_in_seconds"),300);
	Result->SetBoolField(TEXT("full_system_locked"),false); Result->SetBoolField(TEXT("saved"),false); return true;
}
bool Begin(const TSharedPtr<FJsonObject>& Input, UNiagaraSystem& System, const VFXForgeNiagaraModuleTarget::FResolvedModule& Target, const FNiagaraVariable& Changed,
	TSharedPtr<FState>& State,TSharedPtr<FJsonObject>& Error)
{
	FString Token; if (!Field(Input,TEXT("input_guard_token"),Token)) return GuardError(Error,TEXT("INPUT_GUARD_REQUIRED"));
	const auto* Found=Tokens.Find(Token); if (!Found) return GuardError(Error,TEXT("INPUT_GUARD_NOT_FOUND")); State=*Found; Tokens.Remove(Token);
	if (State->Expires <= FPlatformTime::Seconds()) return GuardError(Error,TEXT("INPUT_GUARD_EXPIRED"));
	if (State->System.Get()!=&System || State->Module.Get()!=Target.ModuleNode || State->ModuleId!=Target.ModuleNode->NodeGuid || State->Allowed!=Changed
		|| Input->GetStringField(TEXT("input_name"))!=State->InputName || !Input->GetStringField(TEXT("input_type")).Equals(State->Type,ESearchCase::IgnoreCase)) return GuardError(Error,TEXT("INPUT_GUARD_IDENTITY_MISMATCH"));
	if (Target.Scripts.Num()!=State->Stores.Num()) return GuardError(Error,TEXT("INPUT_GUARD_IDENTITY_MISMATCH"));
	for (int32 Index=0;Index<Target.Scripts.Num();++Index) if (Target.Scripts[Index]!=State->Stores[Index].Script.Get()) return GuardError(Error,TEXT("INPUT_GUARD_IDENTITY_MISMATCH"));
	return Verify(State,true,Error);
}
bool Verify(const TSharedPtr<FState>& State,bool bBefore,TSharedPtr<FJsonObject>& Error)
{
	if (!State.IsValid()) return true;
	FString Current; if (!GraphText(*State,Current,Error)) return false;
	if (Current!=State->GraphText) return GuardError(Error,TEXT("INPUT_SOURCE_INVARIANT_CHANGED"));
	return StoresEqual(*State,bBefore,Error);
}
bool RestoreStores(const TSharedPtr<FState>& State)
{
	if (!State.IsValid()) return true;
	bool Restored=true;
	for (const auto& Store:State->Stores)
	{
		if (!Store.Script.IsValid()) {Restored=false;continue;}
		auto& Parameters=Store.Script->RapidIterationParameters;
		TArray<FNiagaraVariable> Remove; for (const auto& Current:Parameters.ReadParameterVariables()) if (!Store.Values.ContainsByPredicate([&](const FStoredValue& Value){return Value.Variable==Current;})) Remove.Add(FNiagaraVariable(Current.GetType(),Current.GetName()));
		for (const auto& Variable:Remove) Parameters.RemoveParameter(Variable);
		for (const auto& Value:Store.Values) Restored &= Parameters.SetParameterData(Value.Bytes.GetData(),Value.Variable,true);
		Parameters.PostGenericEditChange();
	}
	return Restored;
}
namespace
{
bool BatchError(TSharedPtr<FJsonObject>& Result, const TCHAR* Code, const TCHAR* Message)
{
    GuardError(Result, Code); Result->SetStringField(TEXT("error_message"), Message);
    Result->SetStringField(TEXT("suggested_next_tool"), TEXT("get_niagara_module_inputs"));
    Result->SetBoolField(TEXT("saved"), false); return false;
}
bool OnlyKeys(const TSharedPtr<FJsonObject>& Input, const TArray<FString>& Keys)
{
    if (!Input.IsValid()) return false;
    for (const auto& Pair : Input->Values) if (!Keys.Contains(FString(*Pair.Key))) return false;
    return true;
}
bool ValidateBatchTargets(const FBatch& Batch, TSharedPtr<FJsonObject>& Result)
{
    for (const auto& State : Batch.States)
    {
        if (!State->System.IsValid() || State->System->HasOutstandingCompilationRequests()
            || !State->System->ShouldUseRapidIterationParameters())
            return BatchError(Result, TEXT("GUARD_SYSTEM_NOT_STABLE"), TEXT("The system is no longer stable for numeric literal editing."));
        VFXForgeNiagaraModuleTarget::FResolvedModule Target;
        if (!VFXForgeNiagaraModuleTarget::ResolveModule(*State->System, State->Emitter, State->Stage, State->ModuleName, Target, Result)) return false;
        if (Target.ModuleNode != State->Module.Get() || Target.ModuleNode->NodeGuid != State->ModuleId || Target.Scripts.Num() != State->Stores.Num())
            return BatchError(Result, TEXT("INPUT_GUARD_IDENTITY_MISMATCH"), TEXT("Module or script identity changed; create a new plan."));
        for (int32 Index = 0; Index < Target.Scripts.Num(); ++Index)
            if (Target.Scripts[Index] != State->Stores[Index].Script.Get())
                return BatchError(Result, TEXT("INPUT_GUARD_IDENTITY_MISMATCH"), TEXT("Script identity changed; create a new plan."));
        if (!Verify(State, true, Result)) return false;
    }
    return true;
}
}

bool PlanBatch(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result)
{
    if (!IsInGameThread()) return GuardError(Result, TEXT("GAME_THREAD_REQUIRED"));
    const FString Session = FVFXForgeMcpServer::GetCurrentRequestScope();
    if (Session.IsEmpty()) return BatchError(Result, TEXT("MCP_SESSION_REQUIRED"), TEXT("Batch planning requires an authenticated MCP session."));
    FString Asset;
    const TArray<TSharedPtr<FJsonValue>>* Edits = nullptr;
    if (!OnlyKeys(Input, {TEXT("asset_path"), TEXT("edits"), TEXT("analysis_id")}) || !Field(Input, TEXT("asset_path"), Asset)
        || !Input->TryGetArrayField(TEXT("edits"), Edits) || !Edits || Edits->Num() < 1 || Edits->Num() > 32)
        return BatchError(Result, TEXT("INVALID_ARGUMENT"), TEXT("Provide asset_path and 1 to 32 edits; unknown schema fields are refused."));
    if (!Asset.StartsWith(TEXT("/Game/"))) return BatchError(Result, TEXT("TARGET_NOT_PROJECT_ASSET"), TEXT("Batch editing only accepts systems under /Game/."));
    const double Now = FPlatformTime::Seconds();
    for (auto It = Batches.CreateIterator(); It; ++It) if (It.Value().Expires <= Now) It.RemoveCurrent();
    if (Batches.Num() >= 8) return BatchError(Result, TEXT("GUARD_CAPACITY"), TEXT("Eight live plans already exist; wait for expiry or apply an existing plan."));
    FBatch Batch; Batch.Session = Session; Batch.Expires = Now + 300;
    Batch.Checkpoint = FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphens);
    TSet<FString> Targets; int64 SnapshotBytes = 0;
    TArray<TSharedPtr<FJsonValue>> Preview;
    for (const auto& EditValue : *Edits)
    {
        if (!EditValue.IsValid() || EditValue->Type != EJson::Object)
            return BatchError(Result, TEXT("INVALID_ARGUMENT"), TEXT("Each edit must be a JSON object."));
        const auto Edit = EditValue->AsObject();
        if (!OnlyKeys(Edit, {TEXT("emitter_name"), TEXT("stage"), TEXT("module_name"), TEXT("input_name"), TEXT("input_type"), TEXT("value")}) || Edit->Values.Num() != 6)
            return BatchError(Result, TEXT("INVALID_ARGUMENT"), TEXT("An edit accepts only input identity, input_type and value; curve/source edits are unsupported."));
        auto CaptureInput = MakeShared<FJsonObject>(); CaptureInput->SetStringField(TEXT("asset_path"), Asset);
        for (const TCHAR* Key : {TEXT("emitter_name"), TEXT("stage"), TEXT("module_name"), TEXT("input_name"), TEXT("input_type")})
        {
            FString Value;
            if (!Field(Edit, Key, Value)) return BatchError(Result, TEXT("INVALID_ARGUMENT"), TEXT("Input identity and type must be nonempty strings."));
            CaptureInput->SetStringField(Key, Value);
        }
        TSharedPtr<FJsonObject> Captured;
        if (!Capture(CaptureInput, Captured)) { Result = Captured; return false; }
        const FString Token = Captured->GetStringField(TEXT("input_guard_token"));
        const auto* Found = Tokens.Find(Token);
        if (!Found) return GuardError(Result, TEXT("INPUT_GUARD_NOT_FOUND"));
        const auto State = *Found; Tokens.Remove(Token);
        if (!State->System->ShouldUseRapidIterationParameters())
            return BatchError(Result, TEXT("RAPID_ITERATION_DISABLED"), TEXT("The system does not use rapid iteration in edit mode."));
        TArray<uint8> Bytes; FString EncodeError;
        if (!VFXForgeNiagaraValueCodec::EncodeValue(State->Allowed.GetType(), Edit->TryGetField(TEXT("value")), Bytes, EncodeError))
        {
            BatchError(Result, TEXT("INVALID_ARGUMENT"), TEXT("The value does not match the numeric literal type."));
            Result->SetStringField(TEXT("value_error"), EncodeError); return false;
        }
        const FString Identity = State->ModuleId.ToString() + TEXT(":") + State->Allowed.GetName().ToString();
        if (Targets.Contains(Identity)) return BatchError(Result, TEXT("BATCH_DUPLICATE_INPUT"), TEXT("An input occurs more than once; no last-value selection is performed."));
        Targets.Add(Identity);
        SnapshotBytes += static_cast<int64>(State->GraphText.Len()) * sizeof(TCHAR);
        for (const auto& Store : State->Stores) for (const auto& Value : Store.Values) SnapshotBytes += Value.Bytes.Num();
        if (SnapshotBytes > 8 * 1024 * 1024) return BatchError(Result, TEXT("GUARD_SNAPSHOT_BUDGET"), TEXT("The combined plan snapshot exceeds 8 MiB; reduce batch scope."));
        auto Write = MakeShared<FJsonObject>(); Write->Values = CaptureInput->Values;
        bool Decoded = false;
        Write->SetField(TEXT("value"), VFXForgeNiagaraValueCodec::DecodeValue(State->Allowed.GetType(), Bytes.GetData(), Bytes.Num(), Decoded));
        if (!Decoded) return BatchError(Result, TEXT("GUARD_LITERAL_PROFILE_UNSUPPORTED"), TEXT("The input codec could not freeze the desired value."));
        Write->SetBoolField(TEXT("save_asset"), false);
        Batch.States.Add(State); Batch.Writes.Add(Write); Batch.DesiredBytes.Add(Bytes);
        auto Row = MakeShared<FJsonObject>(); Row->Values = Write->Values;
        Row->SetStringField(TEXT("module_guid"), State->ModuleId.ToString(EGuidFormats::DigitsWithHyphens));
        Row->SetStringField(TEXT("rapid_iteration_name"), State->Allowed.GetName().ToString());
        Preview.Add(MakeShared<FJsonValueObject>(Row));
    }
    // Allow only the planned variable on scripts actually addressed by that item.
    for (const auto& State : Batch.States)
        for (const auto& Other : Batch.States)
            for (const auto& Store : Other->Stores)
                State->BatchAllowedByScript.FindOrAdd(Store.Path).AddUnique(Other->Allowed);
    if (!ValidateBatchTargets(Batch, Result)) return false;
    const FString Id = FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphens);
    Batches.Add(Id, Batch);
    Result = MakeShared<FJsonObject>(); Result->SetBoolField(TEXT("success"), true);
    Result->SetStringField(TEXT("plan_id"), Id); Result->SetStringField(TEXT("checkpoint"), Batch.Checkpoint);
    Result->SetArrayField(TEXT("edits"), Preview); Result->SetNumberField(TEXT("expires_in_seconds"), 300);
    Result->SetStringField(TEXT("asset_path"), Asset); Result->SetBoolField(TEXT("full_system_locked"), false);
    Result->SetBoolField(TEXT("saved"), false); return true;
}

bool ApplyBatch(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result)
{
    if (!IsInGameThread()) return GuardError(Result, TEXT("GAME_THREAD_REQUIRED"));
    FString Id, Checkpoint;
    if (!OnlyKeys(Input, {TEXT("plan_id"), TEXT("checkpoint"), TEXT("analysis_id")})
        || !Field(Input, TEXT("plan_id"), Id) || !Field(Input, TEXT("checkpoint"), Checkpoint))
        return BatchError(Result, TEXT("INVALID_ARGUMENT"), TEXT("Provide plan_id and checkpoint from the plan; replacement edits are refused."));
    const auto* Found = Batches.Find(Id);
    if (!Found) return BatchError(Result, TEXT("BATCH_PLAN_NOT_FOUND"), TEXT("The plan does not exist or has already been consumed."));
    const FString Session = FVFXForgeMcpServer::GetCurrentRequestScope();
    if (Session.IsEmpty() || Found->Session != Session)
        return BatchError(Result, TEXT("BATCH_SESSION_MISMATCH"), TEXT("The plan belongs to another MCP session and cannot be applied."));
    if (Found->Checkpoint != Checkpoint) return BatchError(Result, TEXT("BATCH_CHECKPOINT_MISMATCH"), TEXT("The checkpoint does not match the plan."));
    FBatch Batch = *Found; Batches.Remove(Id);
    if (Batch.Expires <= FPlatformTime::Seconds()) return BatchError(Result, TEXT("BATCH_PLAN_EXPIRED"), TEXT("The plan expired; create a new plan."));
    if (!ValidateBatchTargets(Batch, Result)) return false;
    auto* System = Batch.States[0]->System.Get();
    if (!VFXForgeNiagaraModuleTarget::CheckSystemEditorClosed(*System, Result)) return false;
    auto* Package = System->GetOutermost();
    const bool DirtyBefore = Package->IsDirty();
    FScopedTransaction Transaction(NSLOCTEXT("VFXForge", "ApplyNiagaraInputBatch", "Apply Niagara Input Batch"));
    int32 CompileRequests = 0;
    int32 CompileCompletions = 0;
    const FDelegateHandle CompileHandle = System->OnSystemCompiled().AddLambda([&CompileCompletions](UNiagaraSystem*) { ++CompileCompletions; });
    ON_SCOPE_EXIT { System->OnSystemCompiled().Remove(CompileHandle); };
    TArray<TSharedPtr<FJsonValue>> Receipts;
    auto Recover = [&](const TSharedPtr<FJsonObject>& Failure)
    {
        bool Restored = true;
        for (const auto& State : Batch.States) Restored &= RestoreStores(State);
        Transaction.Cancel();
#if WITH_DEV_AUTOMATION_TESTS
        if (BatchRecoveryFault) { Batch.States[0]->Module->NodeComment += TEXT("Recovery fault"); }
#endif
        ++CompileRequests;
        System->RequestCompile(false); System->WaitForCompilationComplete(false, false);
        TSharedPtr<FJsonObject> Verification;
        for (const auto& State : Batch.States) Restored &= Verify(State, true, Verification);
        Restored &= !System->HasOutstandingCompilationRequests();
        if (Restored) Package->SetDirtyFlag(DirtyBefore);
        BatchError(Result, Restored ? TEXT("BATCH_APPLY_ROLLED_BACK") : TEXT("BATCH_ROLLBACK_FAILED"),
            TEXT("The batch did not complete. Recovery was attempted; inspect rollback_succeeded before proceeding."));
        if (Failure.IsValid()) Result->SetObjectField(TEXT("cause"), Failure);
        if (Verification.IsValid()) Result->SetObjectField(TEXT("recovery_check"), Verification);
        Result->SetBoolField(TEXT("rollback_succeeded"), Restored);
        Result->SetNumberField(TEXT("batch_compile_request_count"), CompileRequests);
        Result->SetNumberField(TEXT("observed_system_compile_completions"), CompileCompletions);
        Result->SetNumberField(TEXT("completed_items"), Receipts.Num()); return false;
    };
    for (int32 Index = 0; Index < Batch.Writes.Num(); ++Index)
    {
#if WITH_DEV_AUTOMATION_TESTS
        if (Index == BatchFaultIndex)
        {
            TSharedPtr<FJsonObject> Failure;
            GuardError(Failure, TEXT("BATCH_TEST_INJECTED_FAILURE")); return Recover(Failure);
        }
#endif
        const auto& Write = Batch.Writes[Index];
        auto CaptureInput = MakeShared<FJsonObject>();
        for (const TCHAR* Key : {TEXT("asset_path"), TEXT("emitter_name"), TEXT("stage"), TEXT("module_name"), TEXT("input_name"), TEXT("input_type")})
            CaptureInput->SetField(Key, Write->TryGetField(Key));
        TSharedPtr<FJsonObject> Captured, Receipt;
        // Initial plan validation required a stable system. Only this synchronous batch may
        // snapshot the intermediate RI edits while final compilation is intentionally pending.
        if (!CaptureInternal(CaptureInput, Captured, true)) return Recover(Captured);
        auto Guarded = MakeShared<FJsonObject>(); Guarded->Values = Write->Values;
        Guarded->SetBoolField(TEXT("lock_unmodified_inputs"), true);
        Guarded->SetStringField(TEXT("input_guard_token"), Captured->GetStringField(TEXT("input_guard_token")));
        if (!FVFXForgeNiagaraModuleInputOperations::SetModuleInput(Guarded, Receipt, true)) return Recover(Receipt);
        Receipts.Add(MakeShared<FJsonValueObject>(Receipt));
        for (const auto& State : Batch.States) if (!Verify(State, false, Receipt)) return Recover(Receipt);
    }
    // All guarded numeric writes share one compile. Recovery may need an additional compile.
    ++CompileRequests;
    System->RequestCompile(false); System->WaitForCompilationComplete(false, false);
    TArray<UNiagaraScript*> EditedScripts;
    for (const auto& State : Batch.States) for (const auto& Store : State->Stores) EditedScripts.AddUnique(Store.Script.Get());
    FString CompileDetail;
    if (System->HasOutstandingCompilationRequests() || VFXForgeNiagaraModuleTarget::AnyCompileFailed(*System, EditedScripts, CompileDetail))
    {
        TSharedPtr<FJsonObject> Failure;
        BatchError(Failure, TEXT("BATCH_COMPILE_FAILED"), CompileDetail.IsEmpty() ? TEXT("Compilation remains pending.") : *CompileDetail);
        return Recover(Failure);
    }
    for (const auto& State : Batch.States)
    {
        TSharedPtr<FJsonObject> Verification;
        if (!Verify(State, false, Verification)) return Recover(Verification);
    }
    // The shared compilation must preserve every planned target.
    for (int32 Index = 0; Index < Batch.States.Num(); ++Index)
    {
        const auto& State = Batch.States[Index]; const auto& Desired = Batch.DesiredBytes[Index];
        for (const auto& Store : State->Stores)
        {
            const uint8* Actual = Store.Script->RapidIterationParameters.GetParameterData(State->Allowed);
            if (!Actual || FMemory::Memcmp(Actual, Desired.GetData(), Desired.Num()) != 0)
            {
                TSharedPtr<FJsonObject> Failure;
                GuardError(Failure, TEXT("BATCH_TARGET_VALUE_CHANGED")); return Recover(Failure);
            }
        }
    }
    Result = MakeShared<FJsonObject>(); Result->SetBoolField(TEXT("success"), true);
    Result->SetArrayField(TEXT("receipts"), Receipts); Result->SetBoolField(TEXT("unmodified_input_guard_verified"), true);
    Result->SetNumberField(TEXT("batch_compile_request_count"), CompileRequests);
    Result->SetNumberField(TEXT("observed_system_compile_completions"), CompileCompletions);
    Result->SetStringField(TEXT("compile_status"), TEXT("compiled"));
    Result->SetBoolField(TEXT("full_system_locked"), false); Result->SetBoolField(TEXT("saved"), false);
    Result->SetStringField(TEXT("asset_path"), System->GetPathName()); return true;
}
#if WITH_DEV_AUTOMATION_TESTS
void InjectFailureForTests(bool Enabled) {Fault=Enabled;}
void InjectBatchFailureForTests(int32 Index, bool RecoveryFails) { BatchFaultIndex = Index; BatchRecoveryFault = RecoveryFails; }
bool ExpireBatchForTests(const FString& PlanId)
{
    auto* Batch = Batches.Find(PlanId);
    if (!Batch) return false;
    Batch->Expires = FPlatformTime::Seconds() - 1;
    return true;
}
void ApplyTestFault(const TSharedPtr<FState>& State)
{
	if (!Fault || !State.IsValid() || State->Stores.IsEmpty() || !State->Stores[0].Script.IsValid()) return;
	int32 Value=99; State->Stores[0].Script->RapidIterationParameters.SetParameterData(reinterpret_cast<const uint8*>(&Value),FNiagaraVariable(FNiagaraTypeDefinition::GetIntDef(),TEXT("GuardInjectedUnexpectedConstant")),true);
}
#endif
}
