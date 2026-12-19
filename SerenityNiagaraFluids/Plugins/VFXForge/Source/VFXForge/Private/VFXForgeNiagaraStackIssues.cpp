#include "VFXForgeNiagaraStackIssues.h"
#include "VFXForgeNiagaraStackAudit.h"
#include "VFXForgeToolRegistry.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "NiagaraSystem.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraNodeInput.h"
#include "NiagaraScript.h"
#include "NiagaraScriptSource.h"
#include "NiagaraDataInterface.h"
#include "ViewModels/Stack/NiagaraStackObject.h"
#include "ViewModels/Stack/NiagaraStackFunctionInput.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "UObject/UObjectHash.h"
#include "Serialization/ArchiveReplaceObjectRef.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/Package.h"
#include "ViewModels/NiagaraSystemViewModel.h"
#include "ViewModels/NiagaraEmitterHandleViewModel.h"
#include "ViewModels/Stack/NiagaraStackViewModel.h"
#include "ViewModels/Stack/NiagaraStackEntry.h"
#include "ViewModels/Stack/NiagaraStackModuleItem.h"
#include "ViewModels/Stack/NiagaraStackScriptItemGroup.h"
#include "ViewModels/Stack/NiagaraStackErrorItem.h"
#include "NiagaraStackEditorData.h"
#include "NiagaraSystemEditorData.h"
#include "NiagaraEmitterEditorData.h"
#include "Serialization/ObjectWriter.h"
#include "Serialization/ObjectReader.h"
#include "UObject/SavePackage.h"
#include "Misc/PackageName.h"
#include "ScopedTransaction.h"
#include "UObject/UnrealType.h"

namespace
{
bool StackIssueError(TSharedPtr<FJsonObject>& Result, const FString& Code, const FString& Message)
{
    Result = MakeShared<FJsonObject>(); Result->SetBoolField(TEXT("success"), false);
    Result->SetStringField(TEXT("error_code"), Code); Result->SetStringField(TEXT("error_message"), Message); return false;
}
FString Severity(EStackIssueSeverity Value)
{
    if (Value == EStackIssueSeverity::Error) return TEXT("error");
    if (Value == EStackIssueSeverity::Warning) return TEXT("warning");
    if (Value == EStackIssueSeverity::Info) return TEXT("info");
    return TEXT("none");
}
struct FNativeIssue
{
    UNiagaraStackEntry::FStackIssue Issue;
    TSharedPtr<FJsonObject> Row;
    FString EntryKey;
    UNiagaraStackEditorData* Owner;
};
using FReviewedAction = TFunction<bool(UNiagaraSystem&, TSharedRef<FNiagaraSystemViewModel>, const TArray<FNativeIssue>&, TSharedPtr<FJsonObject>&)>;
class FNonDismissalWriter final : public FObjectWriter
{
public:
    FNonDismissalWriter(UNiagaraStackEditorData& Data, TArray<uint8>& Bytes) : FObjectWriter(Bytes) { Data.Serialize(*this); }
    virtual bool ShouldSkipProperty(const FProperty* Property) const override
    {
        if (Property && Property->GetOwnerStruct() == UNiagaraStackEditorData::StaticClass()
            && Property->GetFName() == TEXT("DismissedStackIssueIds")) return true;
        return FObjectWriter::ShouldSkipProperty(Property);
    }
};
}
TArray<TSharedPtr<FJsonValue>> VFXForgeNiagaraStackIssues::ReadDataInterfaceFeedback(UNiagaraDataInterface& Interface, UNiagaraSystem* System)
{
    TArray<FNiagaraDataInterfaceError> Errors;
    TArray<FNiagaraDataInterfaceFeedback> Warnings, Infos;
    Interface.GetFeedback(System, nullptr, Errors, Warnings, Infos);
    // Guard subclasses that override GetFeedback without calling Super::GetFeedback -> GetErrors().
    TSet<FString> SeenErrors;
    for (const auto& Error : Errors)
    {
        SeenErrors.Add(Error.GetErrorSummaryText().ToString() + TEXT("\x1F") + Error.GetErrorText().ToString());
    }
    for (const auto& DirectError : Interface.GetErrors())
    {
        const FString Key = DirectError.GetErrorSummaryText().ToString() + TEXT("\x1F") + DirectError.GetErrorText().ToString();
        if (!SeenErrors.Contains(Key))
        {
            SeenErrors.Add(Key);
            Errors.Add(DirectError);
        }
    }
    TArray<TSharedPtr<FJsonValue>> Rows;
    auto Append = [&](const TCHAR* Level, const FText& Summary, const FText& Detail)
    {
        auto Row = MakeShared<FJsonObject>();
        Row->SetStringField(TEXT("severity"), Level);
        Row->SetStringField(TEXT("native_severity"), Level);
        Row->SetStringField(TEXT("short_text"), Summary.ToString());
        Row->SetStringField(TEXT("long_text"), Detail.ToString());
        Row->SetStringField(TEXT("data_interface_class"), Interface.GetClass()->GetPathName());
        Row->SetStringField(TEXT("diagnostic_source"), TEXT("native_data_interface_feedback"));
        Row->SetStringField(TEXT("category"), TEXT("data_interface_validation"));
        Row->SetBoolField(TEXT("is_compile_diagnostic"), false);
        Row->SetBoolField(TEXT("can_be_dismissed"), false);
        Row->SetBoolField(TEXT("reviewed_info_dismiss_supported"), false);
        Rows.Add(MakeShared<FJsonValueObject>(Row));
    };
    for (const auto& Error : Errors) Append(TEXT("error"), Error.GetErrorSummaryText(), Error.GetErrorText());
    for (const auto& Warning : Warnings) Append(TEXT("warning"), Warning.GetFeedbackSummaryText(), Warning.GetFeedbackText());
    for (const auto& Info : Infos) Append(TEXT("info"), Info.GetFeedbackSummaryText(), Info.GetFeedbackText());
    return Rows;
}

void VFXForgeNiagaraStackIssues::AppendValidationSummary(FJsonObject& Report, const TSharedPtr<FJsonObject>& Stack, bool ReadSucceeded)
{
    bool Complete = false;
    const bool Checked = ReadSucceeded && Stack.IsValid() && Stack->TryGetBoolField(TEXT("complete"), Complete) && Complete;
    int32 Errors = 0, Warnings = 0;
    int32 DeprecatedCount = 0, EditConditionCount = 0, DataInterfaceIssues = 0, DependencyErrors = 0;
    const TArray<TSharedPtr<FJsonValue>>* Issues = nullptr;
    if (Stack.IsValid() && Stack->TryGetArrayField(TEXT("issues"), Issues))
    {
        for (const auto& Value : *Issues)
        {
            if (Value.IsValid() && Value->Type == EJson::Object)
            {
                const auto Row = Value->AsObject();
                FString Level, Category, ShortText;
                Row->TryGetStringField(TEXT("severity"), Level);
                Row->TryGetStringField(TEXT("category"), Category);
                Row->TryGetStringField(TEXT("short_text"), ShortText);
                const bool bIsError = (Level == TEXT("error"));
                const bool bIsWarning = (Level == TEXT("warning"));
                Errors += bIsError ? 1 : 0;
                Warnings += bIsWarning ? 1 : 0;
                bool bDeprecated = false;
                Row->TryGetBoolField(TEXT("is_deprecated"), bDeprecated);
                if (bDeprecated || Category.StartsWith(TEXT("deprecated_")) || ShortText.Contains(TEXT("Deprecated")))
                {
                    ++DeprecatedCount;
                }
                if (Category == TEXT("edit_condition_error"))
                {
                    ++EditConditionCount;
                }
                if (Category == TEXT("data_interface_validation") && (bIsError || bIsWarning))
                {
                    ++DataInterfaceIssues;
                }
                if (Category == TEXT("module_dependency") && bIsError)
                {
                    ++DependencyErrors;
                }
            }
        }
    }
    bool bCompileHealthy = false;
    Report.TryGetBoolField(TEXT("compile_healthy"), bCompileHealthy);
    double WarningScriptsDouble = 0.0;
    Report.TryGetNumberField(TEXT("warning_script_count"), WarningScriptsDouble);
    const int32 WarningScripts = static_cast<int32>(WarningScriptsDouble);

    TArray<TSharedPtr<FJsonValue>> BlockingReasons;
    if (!ReadSucceeded)
    {
        FString ErrCode = TEXT("UNKNOWN_STACK_READ_FAILURE");
        FString ErrMsg = TEXT("Native stack validation did not run.");
        if (Stack.IsValid())
        {
            Stack->TryGetStringField(TEXT("error_code"), ErrCode);
            Stack->TryGetStringField(TEXT("error_message"), ErrMsg);
        }
        Report.SetStringField(TEXT("stack_validation_error_code"), ErrCode);
        Report.SetStringField(TEXT("stack_validation_error_message"), ErrMsg);
        BlockingReasons.Add(MakeShared<FJsonValueString>(
            FString::Printf(TEXT("stack_validation_not_performed: %s (%s)"), *ErrCode, *ErrMsg)));
    }
    else if (!Checked)
    {
        BlockingReasons.Add(MakeShared<FJsonValueString>(
            TEXT("stack_validation_incomplete: native stack traversal or issue budget limit reached")));
    }
    if (!bCompileHealthy)
    {
        BlockingReasons.Add(MakeShared<FJsonValueString>(
            TEXT("compile_unhealthy: one or more scripts have compile errors or pending compilation")));
    }
    if (WarningScripts > 0)
    {
        BlockingReasons.Add(MakeShared<FJsonValueString>(
            FString::Printf(TEXT("compile_warnings: %d script(s) have compile warnings"), WarningScripts)));
    }
    if (Errors > 0)
    {
        BlockingReasons.Add(MakeShared<FJsonValueString>(
            FString::Printf(TEXT("stack_errors: %d error(s) reported on Niagara stack"), Errors)));
    }
    if (Warnings > 0)
    {
        BlockingReasons.Add(MakeShared<FJsonValueString>(
            FString::Printf(TEXT("stack_warnings: %d warning(s) reported on Niagara stack"), Warnings)));
    }
    if (DeprecatedCount > 0)
    {
        BlockingReasons.Add(MakeShared<FJsonValueString>(
            FString::Printf(TEXT("deprecated_modules: %d deprecated module/script(s) detected"), DeprecatedCount)));
    }

    const bool Passed = Checked && bCompileHealthy && WarningScripts == 0 && Errors == 0 && Warnings == 0 && DeprecatedCount == 0;
    Report.SetBoolField(TEXT("overall_healthy"), Passed);
    Report.SetArrayField(TEXT("blocking_reasons"), BlockingReasons);
    Report.SetBoolField(TEXT("stack_validation_performed"), ReadSucceeded);
    Report.SetBoolField(TEXT("stack_validation_complete"), Checked);
    Report.SetNumberField(TEXT("stack_error_count"), Errors);
    Report.SetNumberField(TEXT("stack_warning_count"), Warnings);
    Report.SetNumberField(TEXT("deprecated_module_count"), DeprecatedCount);
    Report.SetNumberField(TEXT("edit_condition_error_count"), EditConditionCount);
    Report.SetNumberField(TEXT("data_interface_issue_count"), DataInterfaceIssues);
    Report.SetNumberField(TEXT("dependency_error_count"), DependencyErrors);
    Report.SetBoolField(TEXT("technical_validation_passed"), Passed);
    Report.SetStringField(TEXT("validation_status"), !Checked ? TEXT("incomplete") : Passed ? TEXT("passed") : TEXT("issues_found"));
    Report.SetStringField(TEXT("validation_scope"), TEXT("Compile plus native stack/DI checks only; no runtime, binding coverage or visual certification. compile_healthy alone is not system validation; check overall_healthy and blocking_reasons."));
    if (Stack.IsValid()) Report.SetObjectField(TEXT("stack_validation"), Stack.ToSharedRef());
}

static bool Inspect(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result, FReviewedAction Action = {})
{
    if (!IsInGameThread()) return StackIssueError(Result, TEXT("GAME_THREAD_REQUIRED"), TEXT("Stack queries run on the game thread."));
    FString Path, EmitterFilter, ModuleFilter;
    if (!Input.IsValid() || !Input->TryGetStringField(TEXT("asset_path"), Path) || Path.IsEmpty())
        return StackIssueError(Result, TEXT("INVALID_ARGUMENT"), TEXT("asset_path is required."));
    Input->TryGetStringField(TEXT("emitter_name"), EmitterFilter);
    Input->TryGetStringField(TEXT("module_guid"), ModuleFilter);
    FGuid ModuleId;
    if (!ModuleFilter.IsEmpty() && (!FGuid::Parse(ModuleFilter, ModuleId) || !ModuleId.IsValid()))
        return StackIssueError(Result, TEXT("INVALID_ARGUMENT"), TEXT("module_guid must be an exact valid node GUID."));
    auto* Source = LoadObject<UNiagaraSystem>(nullptr, *Path);
    if (!Source) return StackIssueError(Result, TEXT("ASSET_NOT_FOUND"), TEXT("asset_path is not a Niagara System."));
    // Validate exact emitter_name early so a typo fails immediately without scanning heavy emitters.
    FGuid SelectedEmitterId;
    if (!EmitterFilter.IsEmpty() && EmitterFilter != TEXT("System"))
    {
        bool bMatchedSourceEmitter = false;
        for (const auto& Handle : Source->GetEmitterHandles())
        {
            if (Handle.GetName().ToString() == EmitterFilter)
            {
                bMatchedSourceEmitter = true;
                SelectedEmitterId = Handle.GetId();
                break;
            }
        }
        if (!bMatchedSourceEmitter)
        {
            return StackIssueError(Result, TEXT("EMITTER_NOT_FOUND"), TEXT("Exact requested emitter_name was not found on this Niagara System."));
        }
    }
    // Scope source revision hashing to System + EmitterFilter when provided so a lightweight
    // emitter is never blocked by unrelated heavy sibling emitters (e.g. Grid3D Fluids).
    const FString RevisionEmitterScope = Action ? FString() : EmitterFilter;
    FString Before; TSharedPtr<FJsonObject> Diagnostics; TMap<FString, FString> BeforeObjects, AfterObjects;
    if (!VFXForgeNiagaraStackAudit::CaptureSourceRevision(*Source, Before, &BeforeObjects, &Diagnostics, RevisionEmitterScope))
    {
        StackIssueError(Result, TEXT("AUDIT_REVISION_BUDGET_EXCEEDED"), TEXT("Source identity could not be bounded before native stack inspection."));
        if (Diagnostics.IsValid()) Result->SetObjectField(TEXT("revision_diagnostics"), Diagnostics);
        return false;
    }
    const bool DirtyBefore = Source->GetOutermost()->IsDirty();
    TStrongObjectPtr<UNiagaraSystem> Copy(DuplicateObject<UNiagaraSystem>(Source, GetTransientPackage()));
    if (!Copy.IsValid()) return StackIssueError(Result, TEXT("STACK_COPY_FAILED"), TEXT("Could not create an owned transient inspection copy."));
    Copy->SetFlags(RF_Transient); Copy->ClearFlags(RF_Public | RF_Standalone);
    // When inspecting a single emitter (or System-only) in read-only mode, strip unreferenced
    // sibling emitters from the transient copy so FNiagaraSystemViewModel::Initialize never
    // touches external engine scripts owned by excluded emitters.
    TSet<FGuid> KeptEmitterIds;
    if (!RevisionEmitterScope.IsEmpty())
    {
        if (SelectedEmitterId.IsValid())
        {
            KeptEmitterIds.Add(SelectedEmitterId);
            for (const auto& Handle : Copy->GetEmitterHandles())
            {
                if (Handle.GetId() == SelectedEmitterId)
                {
                    if (const auto* Data = Handle.GetInstance().GetEmitterData())
                    {
                        for (const auto& EventHandler : Data->GetEventHandlers())
                        {
                            if (EventHandler.SourceEmitterID.IsValid())
                            {
                                KeptEmitterIds.Add(EventHandler.SourceEmitterID);
                            }
                        }
                    }
                    break;
                }
            }
        }
        TSet<FGuid> HandlesToRemove;
        for (const auto& Handle : Copy->GetEmitterHandles())
        {
            if (!KeptEmitterIds.Contains(Handle.GetId()))
            {
                HandlesToRemove.Add(Handle.GetId());
            }
        }
        if (!HandlesToRemove.IsEmpty())
        {
            Copy->RemoveEmitterHandlesById(HandlesToRemove);
        }
    }
    // Native issue generation lazily fixes function-call cache/version state in
    // referenced engine graphs. Isolate the complete already-bounded script
    // closure too, rather than accepting a read that writes shared dependencies.
    TMap<UObject*, UObject*> ScriptReplacements;
    TArray<TStrongObjectPtr<UNiagaraScript>> ScriptCopies;
    TArray<TStrongObjectPtr<UNiagaraEmitter>> ParentCopies;
    TArray<UNiagaraEmitter*> Parents;
    auto AddParent = [&](UNiagaraEmitter* Parent) { if (Parent && !Parent->IsIn(Source)) Parents.AddUnique(Parent); };
    for (const auto& Handle : Source->GetEmitterHandles())
    {
        if (!RevisionEmitterScope.IsEmpty() && !KeptEmitterIds.Contains(Handle.GetId())) continue;
        if (auto* Data = Handle.GetInstance().GetEmitterData())
        { AddParent(Data->GetParent().Emitter); AddParent(Data->GetParentAtLastMerge().Emitter); }
    }
    for (int32 Index = 0; Index < Parents.Num(); ++Index)
    {
        if (Parents.Num() > 128) return StackIssueError(Result, TEXT("STACK_PARENT_COPY_LIMIT"), TEXT("Inherited parent closure exceeds 128 emitters."));
        auto* Parent = Parents[Index];
        auto* ParentCopy = DuplicateObject<UNiagaraEmitter>(Parent, GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), Parent->GetClass(), Parent->GetFName()));
        if (!ParentCopy) return StackIssueError(Result, TEXT("STACK_COPY_FAILED"), TEXT("Inherited parent copy failed."));
        ParentCopy->SetFlags(RF_Transient); ParentCopy->ClearFlags(RF_Public | RF_Standalone);
        ScriptReplacements.Add(Parent, ParentCopy); ParentCopies.Emplace(ParentCopy);
        if (auto* Data = Parent->GetEmitterData(Parent->GetExposedVersion().VersionGuid))
        { AddParent(Data->GetParent().Emitter); AddParent(Data->GetParentAtLastMerge().Emitter); }
    }
    TArray<TPair<FString, FString>> ScriptPaths;
    auto IsolateExternalScript = [&](UNiagaraScript* Script) -> bool
    {
        if (!Script || Script->IsIn(Source) || ScriptReplacements.Contains(Script)) return true;
        if (ScriptCopies.Num() >= 2048) return false;
        auto* ScriptCopy = DuplicateObject<UNiagaraScript>(Script, GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), Script->GetClass(), Script->GetFName()));
        if (!ScriptCopy) return false;
        ScriptCopy->SetFlags(RF_Transient); ScriptCopy->ClearFlags(RF_Public | RF_Standalone);
        ScriptReplacements.Add(Script, ScriptCopy); ScriptCopies.Emplace(ScriptCopy);
        ScriptPaths.Add({ ScriptCopy->GetPathName(), Script->GetPathName() });
        return true;
    };
    for (const auto& Pair : BeforeObjects)
    {
        auto* Call = FindObject<UNiagaraNodeFunctionCall>(nullptr, *Pair.Key);
        UNiagaraScript* Script = Call ? Call->FunctionScript.Get() : nullptr;
        if (Script && !IsolateExternalScript(Script))
        {
            return StackIssueError(Result, TEXT("STACK_SCRIPT_COPY_LIMIT"), TEXT("Referenced script copy count exceeds 2048 or copy failed."));
        }
    }
    // Also isolate scripts referenced by any kept event-source sibling emitter on Copy.
    if (!RevisionEmitterScope.IsEmpty() && KeptEmitterIds.Num() > 1)
    {
        TArray<UObject*> CopyOwned;
        GetObjectsWithOuter(Copy.Get(), CopyOwned, EGetObjectsFlags::IncludeNestedObjects);
        for (UObject* Obj : CopyOwned)
        {
            if (auto* Call = Cast<UNiagaraNodeFunctionCall>(Obj))
            {
                if (UNiagaraScript* Script = Call->FunctionScript.Get())
                {
                    if (!Script->IsIn(Copy.Get()) && !IsolateExternalScript(Script))
                    {
                        return StackIssueError(Result, TEXT("STACK_SCRIPT_COPY_LIMIT"), TEXT("Referenced script copy count exceeds 2048 or copy failed."));
                    }
                }
            }
        }
    }
    const auto ReplaceFlags = EArchiveReplaceObjectFlags::IgnoreOuterRef | EArchiveReplaceObjectFlags::IgnoreArchetypeRef;
    FArchiveReplaceObjectRef<UObject> RemapSystem(Copy.Get(), ScriptReplacements, ReplaceFlags);
    for (const auto& ScriptCopy : ScriptCopies) { FArchiveReplaceObjectRef<UObject> RemapScript(ScriptCopy.Get(), ScriptReplacements, ReplaceFlags); }
    for (const auto& ParentCopy : ParentCopies) { FArchiveReplaceObjectRef<UObject> RemapParent(ParentCopy.Get(), ScriptReplacements, ReplaceFlags); }
    // Native required-module validation compares asset paths. Keep the original
    // identity on isolated call nodes while their mutable scripts remain copied.
    TMap<UObject*, UObject*> OriginalScripts;
    for (const auto& Pair : ScriptReplacements) OriginalScripts.Add(Pair.Value, Pair.Key);
    auto PreserveScriptIdentity = [&](UObject* Root)
    {
        TArray<UObject*> Owned; GetObjectsWithOuter(Root, Owned, EGetObjectsFlags::IncludeNestedObjects);
        for (UObject* Object : Owned) if (auto* Call = Cast<UNiagaraNodeFunctionCall>(Object))
            if (UObject* Original = OriginalScripts.FindRef(Call->FunctionScript.Get()))
                Call->FunctionScriptAssetObjectPath = FName(*Original->GetPathName());
    };
    PreserveScriptIdentity(Copy.Get());
    for (const auto& Script : ScriptCopies) PreserveScriptIdentity(Script.Get());
    for (const auto& Parent : ParentCopies) PreserveScriptIdentity(Parent.Get());
    // A root in Summary mode never creates the full script groups, even when
    // refreshed recursively. Inspect the full stack without changing the asset's view state.
    for (const FNiagaraEmitterHandle& Handle : Copy->GetEmitterHandles())
    {
        if (const auto* Data = Handle.GetInstance().GetEmitterData())
        {
            if (auto* EditorData = Cast<UNiagaraEmitterEditorData>(Data->GetEditorData());
                EditorData && EditorData->ShouldShowSummaryView())
            {
                if (!EditorData->IsIn(Copy.Get()))
                {
                    return StackIssueError(Result, TEXT("STACK_COPY_FAILED"), TEXT("Emitter editor data is shared with the source."));
                }
                EditorData->SetShowSummaryView(false);
            }
        }
    }
    auto SourceText = [&](FString Text) { for (const auto& Pair : ScriptPaths) Text.ReplaceInline(*Pair.Key, *Pair.Value, ESearchCase::CaseSensitive); return Text; };
    TSharedPtr<FNiagaraSystemViewModel> Model = MakeShared<FNiagaraSystemViewModel>();
    // Data-processing-only mode explicitly suppresses module FStackIssue in
    // Epic's RefreshIssues. Use the full issue model, with compile/simulation off.
    FNiagaraSystemViewModelOptions Options; Options.bIsForDataProcessingOnly = false;
    Options.bCanAutoCompile = false; Options.bCanSimulate = false; Options.MessageLogGuid = FGuid::NewGuid();
#if ENGINE_MINOR_VERSION >= 8
    Options.bCompileForEdit = false;
#endif
    Model->Initialize(*Copy.Get(), Options);
    TArray<TSharedPtr<FJsonValue>> Issues;
    TArray<FNativeIssue> NativeIssues;
    TSet<UNiagaraStackEntry*> Seen;
    TSet<UNiagaraDataInterface*> InspectedDIs;
    TSet<FString> SeenDIDedupKeys;
    constexpr int32 kMaxStackEntries = 65536;
    constexpr int32 kMaxStackIssues = 4096;
    bool Complete = true, EmitterFound = EmitterFilter.IsEmpty(), ModuleFound = ModuleFilter.IsEmpty();
    auto ResolveOriginalScriptPath = [&](const UNiagaraScript* Script) -> FString
    {
        if (!Script) return FString();
        if (UObject* Original = OriginalScripts.FindRef(const_cast<UNiagaraScript*>(Script)))
        {
            return Original->GetPathName();
        }
        return Script->GetPathName();
    };
    auto AppendDIFeedback = [&](UNiagaraDataInterface* Interface, const FString& EmitterName, const FString& EmitterId,
        const FString& Stage, const FString& ModuleGuid, const FString& ModuleName, const FString& InputName)
    {
        if (!Interface || InspectedDIs.Contains(Interface)) return;
        InspectedDIs.Add(Interface);
        for (const auto& Value : VFXForgeNiagaraStackIssues::ReadDataInterfaceFeedback(*Interface, Copy.Get()))
        {
            if (Issues.Num() >= kMaxStackIssues) { Complete = false; break; }
            auto Row = Value->AsObject();
            FString ShortT, LongT, ClassName;
            Row->TryGetStringField(TEXT("short_text"), ShortT);
            Row->TryGetStringField(TEXT("long_text"), LongT);
            Row->TryGetStringField(TEXT("data_interface_class"), ClassName);
            const FString DedupKey = EmitterName + TEXT("|") + Stage + TEXT("|") + ModuleGuid + TEXT("|") + InputName + TEXT("|") + ClassName + TEXT("|") + ShortT + TEXT("|") + LongT;
            if (SeenDIDedupKeys.Contains(DedupKey)) continue;
            SeenDIDedupKeys.Add(DedupKey);
            Row->SetStringField(TEXT("stage"), Stage);
            Row->SetStringField(TEXT("emitter_name"), EmitterName);
            Row->SetStringField(TEXT("emitter_handle_id"), EmitterId);
            Row->SetStringField(TEXT("module_guid"), ModuleGuid);
            Row->SetStringField(TEXT("module_name"), ModuleName);
            Row->SetStringField(TEXT("input_name"), InputName);
            Issues.Add(Value);
        }
    };
    TFunction<void(UNiagaraStackEntry*, const FString&, const FString&, const FString&, const FString&, const FString&, const FString&, int32)> Walk;
    Walk = [&](UNiagaraStackEntry* Entry, const FString& EmitterName, const FString& EmitterId,
        const FString& ParentGuid, const FString& ParentName, const FString& ParentStage, const FString& ParentInput, int32 Depth)
    {
        if (!Entry || Seen.Contains(Entry)) return;
        if (Entry->IsFinalized()) { Complete = false; return; }
        if (Depth > 64 || Seen.Num() >= kMaxStackEntries || Issues.Num() >= kMaxStackIssues) { Complete = false; return; }
        // Niagara's RefreshChildren already refreshes every ordinary child and
        // issue child recursively. Refresh once per root before inspecting the tree.
        if (Depth == 0) Entry->RefreshChildren();
        Seen.Add(Entry);
        FString Guid = ParentGuid, Name = ParentName, Stage = ParentStage;
        FString InputName = ParentInput;
        if (auto* FunctionInput = Cast<UNiagaraStackFunctionInput>(Entry))
            InputName = FunctionInput->GetInputParameterHandle().GetParameterHandleString().ToString();
        if (auto* Group = Cast<UNiagaraStackScriptItemGroup>(Entry))
        {
            Stage = StaticEnum<ENiagaraScriptUsage>()->GetNameStringByValue(static_cast<int64>(Group->GetScriptUsage()));
            Stage.RemoveFromEnd(TEXT("Script"));
        }
        UNiagaraStackModuleItem* ModuleItem = Cast<UNiagaraStackModuleItem>(Entry);
        if (ModuleItem)
        {
            auto& Node = ModuleItem->GetModuleNode(); Guid = Node.NodeGuid.ToString(EGuidFormats::DigitsWithHyphens); Name = Node.GetFunctionName();
        }
        FGuid Parsed; FGuid::Parse(Guid, Parsed);
        const bool Selected = ModuleFilter.IsEmpty() || Parsed == ModuleId;
        if (Selected && !ModuleFilter.IsEmpty()) ModuleFound = true;
        if (Selected) if (auto* ObjectEntry = Cast<UNiagaraStackObject>(Entry))
            if (auto* Interface = Cast<UNiagaraDataInterface>(ObjectEntry->GetObject()))
                AppendDIFeedback(Interface, EmitterName, EmitterId, Stage, Guid, Name, InputName);
        bool bHasNativeDeprecationIssue = false;
        if (Selected) for (const auto& Issue : Entry->GetIssues())
        {
            if (Issues.Num() >= kMaxStackIssues) { Complete = false; break; }
            auto Row = MakeShared<FJsonObject>(); Row->SetStringField(TEXT("issue_id"), Issue.GetUniqueIdentifier());
            Row->SetStringField(TEXT("severity"), Severity(Issue.GetSeverity()));
            Row->SetStringField(TEXT("native_severity"), Severity(Issue.GetSeverity()));
            Row->SetStringField(TEXT("stage"), Stage);
            Row->SetStringField(TEXT("diagnostic_source"), TEXT("native_stack_validation"));
            // Keep native severity separately; a required-template check is
            // reported as a lint warning, not a fatal compiler diagnostic.
            Row->SetStringField(TEXT("category"), TEXT("stack_validation"));
            Row->SetBoolField(TEXT("is_compile_diagnostic"), false);
            const auto LongKey = FTextInspector::GetKey(Issue.GetLongDescription());
            const auto ShortKey = FTextInspector::GetKey(Issue.GetShortDescription());
            const FString ShortStr = SourceText(Issue.GetShortDescription().ToString());
            const FString LongStr = SourceText(Issue.GetLongDescription().ToString());
            if (LongKey.IsSet() && LongKey.GetValue() == TEXT("MissingRequiredMode"))
            {
                Row->SetStringField(TEXT("category"), TEXT("template_validation"));
                Row->SetStringField(TEXT("severity"), TEXT("warning"));
            }
            else if (ShortKey.IsSet() && ShortKey.GetValue() == TEXT("ConpileErrorSummary"))
            {
                Row->SetStringField(TEXT("category"), TEXT("cached_compile_status"));
                Row->SetBoolField(TEXT("is_compile_diagnostic"), true);
            }
            else if (ShortKey.IsSet() && ShortKey.GetValue() == TEXT("DependencyWarning"))
            {
                Row->SetStringField(TEXT("category"), TEXT("module_dependency"));
            }
            else if ((ShortKey.IsSet() && (ShortKey.GetValue() == TEXT("ModuleScriptDeprecationShort")
                || ShortKey.GetValue() == TEXT("DynamicInputScriptDeprecationShort")
                || ShortKey.GetValue() == TEXT("DeprecatedScriptVersionSummary")
                || ShortKey.GetValue() == TEXT("DeprecatedVersionSummaryFormat")))
                || ShortStr.Contains(TEXT("Deprecated")))
            {
                Row->SetStringField(TEXT("category"), TEXT("deprecated_module"));
                Row->SetBoolField(TEXT("is_deprecated"), true);
                bHasNativeDeprecationIssue = true;
                if (ModuleItem)
                {
                    auto& Node = ModuleItem->GetModuleNode();
                    Row->SetStringField(TEXT("module_script_path"), ResolveOriginalScriptPath(Node.FunctionScript.Get()));
                    if (const FVersionedNiagaraScriptData* ScriptData = Node.GetScriptData())
                    {
                        if (ScriptData->DeprecationRecommendation)
                        {
                            Row->SetStringField(TEXT("deprecation_recommendation"), ResolveOriginalScriptPath(ScriptData->DeprecationRecommendation));
                        }
                    }
                }
            }
            else if (ShortKey.IsSet() && (ShortKey.GetValue() == TEXT("EditConditionErrorShort")
                || ShortKey.GetValue() == TEXT("VisibleConditionErrorShort")))
            {
                Row->SetStringField(TEXT("category"), TEXT("edit_condition_error"));
            }
            Row->SetBoolField(TEXT("can_be_dismissed"), Issue.GetCanBeDismissed());
            Row->SetBoolField(TEXT("reviewed_info_dismiss_supported"), Issue.GetSeverity() == EStackIssueSeverity::Info && Issue.GetCanBeDismissed() && !Issue.GetDismissHandler().IsBound());
            Row->SetStringField(TEXT("short_text"), ShortStr); Row->SetStringField(TEXT("long_text"), LongStr);
            Row->SetStringField(TEXT("emitter_name"), EmitterName); Row->SetStringField(TEXT("emitter_handle_id"), EmitterId);
            Row->SetStringField(TEXT("module_guid"), Guid); Row->SetStringField(TEXT("module_name"), Name);
            if (!InputName.IsEmpty()) Row->SetStringField(TEXT("input_name"), InputName);
            Row->SetStringField(TEXT("entry_class"), Entry->GetClass()->GetPathName());
            TArray<TSharedPtr<FJsonValue>> Fixes;
            for (int32 Index = 0; Index < Issue.GetFixes().Num(); ++Index)
            {
                const auto& Fix = Issue.GetFixes()[Index]; auto Item = MakeShared<FJsonObject>();
                Item->SetNumberField(TEXT("option_index"), Index); Item->SetStringField(TEXT("description"), SourceText(Fix.GetDescription().ToString()));
                Item->SetBoolField(TEXT("callable"), false); // Delegates are never executed or exported as write handles.
                Fixes.Add(MakeShared<FJsonValueObject>(Item));
            }
            Row->SetArrayField(TEXT("fix_options"), Fixes); Issues.Add(MakeShared<FJsonValueObject>(Row));
            if (Action)
            {
                UNiagaraStackEditorData* Owner = nullptr;
                if (EmitterId.IsEmpty())
                {
                    if (auto* Data = Cast<UNiagaraSystemEditorData>(Source->GetEditorData())) Owner = &Data->GetStackEditorData();
                }
                else for (const auto& Handle : Source->GetEmitterHandles())
                    if (Handle.GetId().ToString(EGuidFormats::DigitsWithHyphens) == EmitterId)
                        if (auto* Data = Handle.GetInstance().GetEmitterData())
                            if (auto* EditorData = Cast<UNiagaraEmitterEditorData>(Data->GetEditorData())) Owner = &EditorData->GetStackEditorData();
                NativeIssues.Add({Issue, Row, Entry->GetStackEditorDataKey(), Owner});
            }
        }
        // Fallback safety net: ensure enabled deprecated modules are never missed even if UI suppressed native issue.
        if (Selected && ModuleItem && ModuleItem->GetIsEnabled() && !bHasNativeDeprecationIssue && Issues.Num() < kMaxStackIssues)
        {
            auto& Node = ModuleItem->GetModuleNode();
            if (const FVersionedNiagaraScriptData* ScriptData = Node.GetScriptData())
            {
                if (ScriptData->bDeprecated)
                {
                    auto Row = MakeShared<FJsonObject>();
                    Row->SetStringField(TEXT("issue_id"), Guid + TEXT("-deprecated-module"));
                    Row->SetStringField(TEXT("severity"), TEXT("warning"));
                    Row->SetStringField(TEXT("native_severity"), TEXT("warning"));
                    Row->SetStringField(TEXT("stage"), Stage);
                    Row->SetStringField(TEXT("diagnostic_source"), TEXT("direct_script_deprecation_check"));
                    Row->SetStringField(TEXT("category"), TEXT("deprecated_module"));
                    Row->SetBoolField(TEXT("is_deprecated"), true);
                    Row->SetBoolField(TEXT("is_compile_diagnostic"), false);
                    Row->SetBoolField(TEXT("can_be_dismissed"), false);
                    Row->SetBoolField(TEXT("reviewed_info_dismiss_supported"), false);
                    Row->SetStringField(TEXT("short_text"), TEXT("Deprecated module"));
                    FString LongMsg = FString::Printf(TEXT("The script asset for the assigned module %s has been deprecated."), *Name);
                    if (!ScriptData->DeprecationMessage.IsEmptyOrWhitespace())
                    {
                        LongMsg += TEXT(" Reason: ") + ScriptData->DeprecationMessage.ToString();
                    }
                    if (ScriptData->DeprecationRecommendation)
                    {
                        const FString RecPath = ResolveOriginalScriptPath(ScriptData->DeprecationRecommendation);
                        LongMsg += TEXT(" Suggested replacement: ") + RecPath;
                        Row->SetStringField(TEXT("deprecation_recommendation"), RecPath);
                    }
                    Row->SetStringField(TEXT("long_text"), LongMsg);
                    Row->SetStringField(TEXT("module_script_path"), ResolveOriginalScriptPath(Node.FunctionScript.Get()));
                    Row->SetStringField(TEXT("emitter_name"), EmitterName);
                    Row->SetStringField(TEXT("emitter_handle_id"), EmitterId);
                    Row->SetStringField(TEXT("module_guid"), Guid);
                    Row->SetStringField(TEXT("module_name"), Name);
                    Row->SetStringField(TEXT("entry_class"), Entry->GetClass()->GetPathName());
                    Row->SetArrayField(TEXT("fix_options"), {});
                    Issues.Add(MakeShared<FJsonValueObject>(Row));
                }
            }
        }
        TArray<UNiagaraStackEntry*> Children; Entry->GetUnfilteredChildren(Children);
        for (auto* Child : Children) Walk(Child, EmitterName, EmitterId, Guid, Name, Stage, InputName, Depth + 1);
    };
    if (EmitterFilter.IsEmpty() || EmitterFilter == TEXT("System"))
    {
        if (auto* Stack = Model->GetSystemStackViewModel())
        {
            Stack->Tick(); // Drain pending native stack refresh and validation in a headless view model.
            Walk(Stack->GetRootEntry(), TEXT("System"), TEXT(""), TEXT(""), TEXT(""), TEXT(""), TEXT(""), 0);
        }
        if (EmitterFilter == TEXT("System")) EmitterFound = true;
    }
    for (auto& Handle : Model->GetEmitterHandleViewModels())
    {
        const FString Name = Handle->GetName().ToString();
        if (!EmitterFilter.IsEmpty() && EmitterFilter != Name) continue;
        EmitterFound = true;
        if (auto* Stack = Handle->GetEmitterStackViewModel())
        {
            Stack->Tick();
            Walk(Stack->GetRootEntry(), Name, Handle->GetId().ToString(EGuidFormats::DigitsWithHyphens), TEXT(""), TEXT(""), TEXT(""), TEXT(""), 0);
        }
    }
    // Direct Data Interface feedback sweep for DIs not exposed as UNiagaraStackObject
    // (e.g. User Parameters, Emitter Attributes like Grid3D Collection / Grid3D Collection Reader).
    if (ModuleFilter.IsEmpty())
    {
        const FObjectPropertyBase* InputNodeDIProp = FindFProperty<FObjectPropertyBase>(UNiagaraNodeInput::StaticClass(), TEXT("DataInterface"));
        auto ScanGraphDIs = [&](const UNiagaraGraph* Graph, const FString& EmitterName, const FString& EmitterId, const FString& StageName)
        {
            if (!Graph || !InputNodeDIProp) return;
            for (const UEdGraphNode* Node : Graph->Nodes)
            {
                if (const auto* InputNode = Cast<UNiagaraNodeInput>(Node))
                {
                    if (auto* Interface = Cast<UNiagaraDataInterface>(InputNodeDIProp->GetObjectPropertyValue_InContainer(InputNode)))
                    {
                        AppendDIFeedback(Interface, EmitterName, EmitterId, StageName, TEXT(""), TEXT(""), InputNode->Input.GetName().ToString());
                    }
                }
            }
        };
        if (EmitterFilter.IsEmpty() || EmitterFilter == TEXT("System"))
        {
            const auto& ExposedStore = Copy->GetExposedParameters();
            TArray<FNiagaraVariable> ExposedVars;
            ExposedStore.GetParameters(ExposedVars);
            const auto& ExposedDIs = ExposedStore.GetDataInterfaces();
            for (const FNiagaraVariable& Var : ExposedVars)
            {
                if (Var.GetType().IsDataInterface())
                {
                    if (UNiagaraDataInterface* Interface = ExposedStore.GetDataInterface(Var))
                    {
                        AppendDIFeedback(Interface, TEXT("System"), TEXT(""), TEXT("UserParameters"), TEXT(""), TEXT(""), Var.GetName().ToString());
                    }
                }
            }
            for (UNiagaraDataInterface* Interface : ExposedDIs)
            {
                AppendDIFeedback(Interface, TEXT("System"), TEXT(""), TEXT("UserParameters"), TEXT(""), TEXT(""), Interface ? Interface->GetName() : TEXT(""));
            }
            if (auto* SysSource = Cast<UNiagaraScriptSource>(Copy->GetSystemSpawnScript() ? Copy->GetSystemSpawnScript()->GetLatestSource() : nullptr))
            {
                ScanGraphDIs(SysSource->NodeGraph, TEXT("System"), TEXT(""), TEXT("System"));
            }
        }
        for (const auto& Handle : Copy->GetEmitterHandles())
        {
            if (!Handle.GetIsEnabled()) continue;
            const FString Name = Handle.GetName().ToString();
            if (!EmitterFilter.IsEmpty() && EmitterFilter != Name) continue;
            if (const auto* Data = Handle.GetInstance().GetEmitterData())
            {
                if (const auto* EmitterSource = Cast<UNiagaraScriptSource>(Data->GraphSource))
                {
                    ScanGraphDIs(EmitterSource->NodeGraph, Name, Handle.GetId().ToString(EGuidFormats::DigitsWithHyphens), TEXT("EmitterGraph"));
                }
            }
        }
    }
    if (!Action) Model.Reset(); // Exported destructor owns Cleanup; Cleanup itself is not exported by NiagaraEditor.
    FString After;
    if (!VFXForgeNiagaraStackAudit::CaptureSourceRevision(*Source, After, &AfterObjects, nullptr, RevisionEmitterScope) || Before != After || Source->GetOutermost()->IsDirty() != DirtyBefore)
    {
        StackIssueError(Result, TEXT("STACK_SOURCE_CHANGED"), TEXT("Source preservation could not be verified."));
        TArray<TSharedPtr<FJsonValue>> Changes;
        for (const auto& Pair : AfterObjects) if (BeforeObjects.FindRef(Pair.Key) != Pair.Value && Changes.Num() < 16) Changes.Add(MakeShared<FJsonValueString>(Pair.Key));
        for (const auto& Pair : BeforeObjects) if (!AfterObjects.Contains(Pair.Key) && Changes.Num() < 16) Changes.Add(MakeShared<FJsonValueString>(Pair.Key));
        Result->SetArrayField(TEXT("changed_source_objects"), Changes);
        Result->SetBoolField(TEXT("dirty_before"), DirtyBefore); Result->SetBoolField(TEXT("dirty_after"), Source->GetOutermost()->IsDirty());
        return false;
    }
    if (!EmitterFound || !ModuleFound) return StackIssueError(Result, !EmitterFound ? TEXT("EMITTER_NOT_FOUND") : TEXT("MODULE_NOT_FOUND"), TEXT("Exact requested scope was not found."));
    int32 ErrorCount = 0, WarningCount = 0, InfoCount = 0, DeprecatedCount = 0, EditConditionCount = 0, DataInterfaceIssueCount = 0, DependencyErrorCount = 0;
    for (const auto& Value : Issues)
    {
        const auto Row = Value->AsObject();
        FString Level, Cat;
        Row->TryGetStringField(TEXT("severity"), Level);
        Row->TryGetStringField(TEXT("category"), Cat);
        bool bDep = false; Row->TryGetBoolField(TEXT("is_deprecated"), bDep);
        ErrorCount += (Level == TEXT("error")) ? 1 : 0;
        WarningCount += (Level == TEXT("warning")) ? 1 : 0;
        InfoCount += (Level == TEXT("info")) ? 1 : 0;
        DeprecatedCount += (bDep || Cat == TEXT("deprecated_module")) ? 1 : 0;
        EditConditionCount += (Cat == TEXT("edit_condition_error")) ? 1 : 0;
        DataInterfaceIssueCount += (Cat == TEXT("data_interface_validation") && (Level == TEXT("error") || Level == TEXT("warning"))) ? 1 : 0;
        DependencyErrorCount += (Cat == TEXT("module_dependency") && Level == TEXT("error")) ? 1 : 0;
    }
    Result = MakeShared<FJsonObject>(); Result->SetBoolField(TEXT("success"), true); Result->SetBoolField(TEXT("read_only"), true);
    Result->SetBoolField(TEXT("source_unchanged"), true); Result->SetBoolField(TEXT("complete"), Complete);
    Result->SetBoolField(TEXT("compiled"), false); Result->SetBoolField(TEXT("saved"), false);
    Result->SetStringField(TEXT("asset_path"), Source->GetPathName()); Result->SetStringField(TEXT("source_revision"), Before);
    Result->SetStringField(TEXT("inspection_scope"), TEXT("Native FStackIssue plus direct Data Interface feedback on an owned transient copy; not compiler diagnostics or art certification."));
    Result->SetNumberField(TEXT("visited_entries"), Seen.Num()); Result->SetArrayField(TEXT("issues"), Issues);
    Result->SetNumberField(TEXT("issue_count"), Issues.Num());
    Result->SetNumberField(TEXT("error_count"), ErrorCount);
    Result->SetNumberField(TEXT("warning_count"), WarningCount);
    Result->SetNumberField(TEXT("info_count"), InfoCount);
    Result->SetNumberField(TEXT("deprecated_module_count"), DeprecatedCount);
    Result->SetNumberField(TEXT("edit_condition_error_count"), EditConditionCount);
    Result->SetNumberField(TEXT("data_interface_issue_count"), DataInterfaceIssueCount);
    Result->SetNumberField(TEXT("dependency_error_count"), DependencyErrorCount);
    if (Action)
    {
        if (!Complete) return StackIssueError(Result, TEXT("STACK_INSPECTION_INCOMPLETE"), TEXT("Dismiss requires a complete native issue inspection."));
        return Action(*Source, Model.ToSharedRef(), NativeIssues, Result);
    }
    return true;
}
bool VFXForgeNiagaraStackIssues::Read(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result)
{
    return Inspect(Input, Result);
}

bool VFXForgeNiagaraStackIssues::DismissReviewedInfo(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result)
{
    FString Path, Expected;
    bool Save = false;
    const TArray<TSharedPtr<FJsonValue>>* Reviewed = nullptr;
    if (!Input.IsValid() || !Input->TryGetStringField(TEXT("asset_path"), Path) || !Path.StartsWith(TEXT("/Game/"))
        || !Input->TryGetStringField(TEXT("expected_source_revision"), Expected) || Expected.IsEmpty()
        || !Input->TryGetBoolField(TEXT("save_asset"), Save)
        || !Input->TryGetArrayField(TEXT("reviewed_issues"), Reviewed) || Reviewed->IsEmpty() || Reviewed->Num() > 128)
        return StackIssueError(Result, TEXT("INVALID_ARGUMENT"), TEXT("Require /Game/ system, reviewed revision, explicit save_asset and 1..128 reviewed issues."));
    const TArray<FString> Keys = {TEXT("emitter_handle_id"), TEXT("module_guid"), TEXT("issue_id"), TEXT("short_text"), TEXT("long_text")};
    for (const auto& Value : *Reviewed)
    {
        if (!Value.IsValid() || Value->Type != EJson::Object) return StackIssueError(Result, TEXT("INVALID_ARGUMENT"), TEXT("Each reviewed issue must be an object."));
        const auto Row = Value->AsObject();
        if (Row->Values.Num() != Keys.Num()) return StackIssueError(Result, TEXT("INVALID_ARGUMENT"), TEXT("Reviewed issue must contain exactly the five review identity fields."));
        for (const auto& Key : Keys)
            if (!Row->HasTypedField<EJson::String>(Key)) return StackIssueError(Result, TEXT("INVALID_ARGUMENT"), TEXT("Review identity fields must be strings."));
    }
    auto Query = MakeShared<FJsonObject>(); Query->SetStringField(TEXT("asset_path"), Path);
    return Inspect(Query, Result, [&](UNiagaraSystem& Source, TSharedRef<FNiagaraSystemViewModel> Model, const TArray<FNativeIssue>& Native, TSharedPtr<FJsonObject>& Out)
    {
        if (Source.GetPathName() != Path) return StackIssueError(Out, TEXT("EXACT_ASSET_PATH_REQUIRED"), TEXT("Use the exact object path returned by get_niagara_stack_issues."));
        if (Out->GetStringField(TEXT("source_revision")) != Expected) return StackIssueError(Out, TEXT("STALE_REVIEW"), TEXT("Source changed since review. Read and review the current issues again."));
        const int32 InfoCountBefore = static_cast<int32>(Out->GetNumberField(TEXT("info_count")));
        const bool DirtyBefore = Source.GetOutermost()->IsDirty();
        if (Save && DirtyBefore) return StackIssueError(Out, TEXT("CLEAN_PACKAGE_REQUIRED"), TEXT("Save existing artist changes separately first, or use save_asset=false. This tool will not save unrelated pending edits."));
        TArray<const FNativeIssue*> Selected;
        for (const auto& Value : *Reviewed)
        {
            const FNativeIssue* Match = nullptr;
            for (const auto& Candidate : Native)
            {
                bool Same = true;
                for (const auto& Key : Keys) Same &= Candidate.Row->GetStringField(Key) == Value->AsObject()->GetStringField(Key);
                if (!Same) continue;
                if (Match) return StackIssueError(Out, TEXT("AMBIGUOUS_ISSUE"), TEXT("Review identity matches multiple native issues."));
                Match = &Candidate;
            }
            if (!Match) return StackIssueError(Out, TEXT("REVIEWED_ISSUE_NOT_FOUND"), TEXT("Reviewed identity or text no longer matches a visible native issue."));
            if (Selected.Contains(Match)) return StackIssueError(Out, TEXT("DUPLICATE_ISSUE"), TEXT("Duplicate reviewed identity."));
            if (Match->Issue.GetSeverity() != EStackIssueSeverity::Info || !Match->Issue.GetCanBeDismissed() || Match->Issue.GetDismissHandler().IsBound())
                return StackIssueError(Out, TEXT("INFO_ONLY"), TEXT("Only native dismissible Info without a custom dismiss handler is supported. Warning/Error and graph fixes are never executed."));
            if (!Match->Owner || !Match->Owner->IsIn(&Source)) return StackIssueError(Out, TEXT("OWNED_EDITOR_DATA_REQUIRED"), TEXT("Issue does not belong to this system's owned stack editor data."));
            // Niagara dismisses by ID within one editor-data owner. Reject an
            // ID collision that would also hide a different, unreviewed issue.
            for (const auto& Other : Native)
                if (&Other != Match && Other.Owner == Match->Owner && Other.Issue.GetUniqueIdentifier() == Match->Issue.GetUniqueIdentifier())
                    return StackIssueError(Out, TEXT("AMBIGUOUS_DISMISS_SCOPE"), TEXT("Native dismiss ID is shared by multiple entries within this owner."));
            Selected.Add(Match);
        }
        TMap<FString, FString> BeforeObjects, AfterObjects;
        FString Revision;
        if (!VFXForgeNiagaraStackAudit::CaptureSourceRevision(Source, Revision, &BeforeObjects) || Revision != Expected)
            return StackIssueError(Out, TEXT("STALE_REVIEW"), TEXT("Source preservation check failed before dismiss."));
        TMap<UNiagaraStackEditorData*, TArray<uint8>> Backups;
        TMap<UNiagaraStackEditorData*, TArray<uint8>> NonDismissalBefore;
        for (const auto* Item : Selected) if (!Backups.Contains(Item->Owner))
        {
            TArray<uint8> Data; FObjectWriter Writer(Item->Owner, Data); Backups.Add(Item->Owner, MoveTemp(Data));
            TArray<uint8> Other; FNonDismissalWriter Guard(*Item->Owner, Other); NonDismissalBefore.Add(Item->Owner, MoveTemp(Other));
        }
        FScopedTransaction Transaction(NSLOCTEXT("VFXForge", "DismissReviewedNiagaraInfo", "Dismiss reviewed Niagara Info"));
        auto Rollback = [&]()
        {
            for (auto& Pair : Backups) { FObjectReader Reader(Pair.Key, Pair.Value); }
            Source.GetOutermost()->SetDirtyFlag(DirtyBefore); Transaction.Cancel();
        };
        for (const auto* Item : Selected)
        {
            // Execute Epic's exported native Dismiss button path, not a graph fix
            // or a fabricated issue ID. Only the original stack editor metadata
            // is supplied; the inspection view model remains isolated.
            TStrongObjectPtr<UNiagaraStackErrorItemDismiss> Button(NewObject<UNiagaraStackErrorItemDismiss>());
            Button->Initialize(UNiagaraStackEntry::FRequiredEntryData(Model, nullptr, NAME_None, NAME_None, *Item->Owner), Item->Issue, Item->EntryKey);
            Button->OnTryFixError(); Button->Finalize();
            if (!Item->Owner->GetDismissedStackIssueIds().Contains(Item->Issue.GetUniqueIdentifier()))
            { Rollback(); return StackIssueError(Out, TEXT("DISMISS_VERIFY_FAILED"), TEXT("Native metadata did not record the reviewed issue; metadata restored.")); }
        }
        bool Preserved = VFXForgeNiagaraStackAudit::CaptureSourceRevision(Source, Revision, &AfterObjects) && BeforeObjects.Num() == AfterObjects.Num();
        for (const auto& Pair : BeforeObjects)
        {
            bool Allowed = false;
            for (const auto& Backup : Backups) Allowed |= Pair.Key == Backup.Key->GetPathName();
            if (!Allowed && AfterObjects.FindRef(Pair.Key) != Pair.Value) Preserved = false;
        }
        for (const auto& Pair : NonDismissalBefore)
        {
            TArray<uint8> After; FNonDismissalWriter Guard(*Pair.Key, After);
            if (Pair.Value != After) Preserved = false;
        }
        if (!Preserved) { Rollback(); return StackIssueError(Out, TEXT("SOURCE_CHANGED"), TEXT("Non-dismissal source changed; metadata restored. Inspect source before retrying.")); }
        TSharedPtr<FJsonObject> After;
        if (!Inspect(Query, After) || !After->GetBoolField(TEXT("complete")))
        {
            Rollback();
            return StackIssueError(Out, TEXT("DISMISS_VERIFY_FAILED"), TEXT("Could not re-scan the full stack after dismissal; metadata restored."));
        }
        for (const auto& Row : After->GetArrayField(TEXT("issues")))
        {
            if (Selected.ContainsByPredicate([&](const FNativeIssue* Item)
                {
                    for (const auto& Key : Keys)
                    {
                        if (Item->Row->GetStringField(Key) != Row->AsObject()->GetStringField(Key)) return false;
                    }
                    return true;
                }))
            {
                Rollback();
                return StackIssueError(Out, TEXT("DISMISS_VERIFY_FAILED"), TEXT("A reviewed Info is still present after re-scan; metadata restored."));
            }
        }
        if (Save)
        {
            FSavePackageArgs Args; Args.TopLevelFlags = RF_Public | RF_Standalone; Args.SaveFlags = SAVE_NoError;
            const FString Filename = FPackageName::LongPackageNameToFilename(Source.GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension());
            if (!UPackage::SavePackage(Source.GetOutermost(), &Source, *Filename, Args))
            { Rollback(); return StackIssueError(Out, TEXT("SAVE_FAILED"), TEXT("Package save failed; in-memory dismissal metadata restored.")); }
        }
        Out = MakeShared<FJsonObject>(); Out->SetBoolField(TEXT("success"), true);
        Out->SetStringField(TEXT("asset_path"), Path); Out->SetStringField(TEXT("source_revision_before"), Expected);
        Out->SetBoolField(TEXT("saved"), Save); Out->SetBoolField(TEXT("compiled"), false);
        Out->SetBoolField(TEXT("non_dismissal_source_unchanged"), true);
        Out->SetBoolField(TEXT("reopen_asset_editor_to_refresh"), true);
        Out->SetNumberField(TEXT("dismissed_count"), Selected.Num());
        Out->SetNumberField(TEXT("info_count_before"), InfoCountBefore);
        Out->SetNumberField(TEXT("info_count"), After->GetNumberField(TEXT("info_count")));
        Out->SetArrayField(TEXT("dismissed_issues"), *Reviewed);
        return true;
    });
}
void VFXForgeNiagaraStackIssues::Register(FVFXForgeToolRegistry& Registry)
{
    FVFXForgeToolDefinition Tool; Tool.ToolsetName = TEXT("Niagara"); Tool.Name = TEXT("get_niagara_stack_issues");
    Tool.Description = TEXT("Read native stack issues plus detailed Data Interface feedback (including missing/disabled renderer bindings) with emitter, stage, module and input context on an owned transient copy. No compile, save or fix execution. Optional exact emitter/module filters. Not compiler or visual diagnostics.");
    Tool.InputSchema = MakeShared<FJsonObject>(); Tool.InputSchema->SetStringField(TEXT("type"), TEXT("object")); Tool.InputSchema->SetBoolField(TEXT("additionalProperties"), false);
    auto Properties = MakeShared<FJsonObject>();
    for (const TCHAR* Field : { TEXT("asset_path"), TEXT("emitter_name"), TEXT("module_guid") })
    { auto Prop = MakeShared<FJsonObject>(); Prop->SetStringField(TEXT("type"), TEXT("string")); Properties->SetObjectField(Field, Prop); }
    Tool.InputSchema->SetObjectField(TEXT("properties"), Properties);
    Tool.InputSchema->SetArrayField(TEXT("required"), { MakeShared<FJsonValueString>(TEXT("asset_path")) });
    Tool.Execute = FVFXForgeToolExecute::CreateStatic(&Read); FString Reason; Registry.RegisterTool(Tool, Reason);

    FVFXForgeToolDefinition Dismiss; Dismiss.ToolsetName = TEXT("Niagara"); Dismiss.Name = TEXT("dismiss_reviewed_niagara_info");
    Dismiss.Description = TEXT("Dismiss only explicitly reviewed native Info via Niagara's Dismiss button metadata path. Read get_niagara_stack_issues first; supply exact object path, source revision and five identity/text fields per issue. Refuses Warning/Error, custom handlers, stale or ambiguous issues. Does not upgrade modules, fix graphs or compile. save_asset=true requires a clean package; otherwise leaves metadata unsaved. Reopen the asset tab to refresh live UI.");
    Dismiss.bRequiresKnowledgeGate = true;
    Dismiss.InputSchema = MakeShared<FJsonObject>(); Dismiss.InputSchema->SetStringField(TEXT("type"), TEXT("object")); Dismiss.InputSchema->SetBoolField(TEXT("additionalProperties"), false);
    auto DismissProps = MakeShared<FJsonObject>();
    for (const TCHAR* Field : {TEXT("asset_path"), TEXT("expected_source_revision")})
    { auto Prop = MakeShared<FJsonObject>(); Prop->SetStringField(TEXT("type"), TEXT("string")); DismissProps->SetObjectField(Field, Prop); }
    auto Save = MakeShared<FJsonObject>(); Save->SetStringField(TEXT("type"), TEXT("boolean")); DismissProps->SetObjectField(TEXT("save_asset"), Save);
    auto Reviews = MakeShared<FJsonObject>(); Reviews->SetStringField(TEXT("type"), TEXT("array")); Reviews->SetNumberField(TEXT("minItems"), 1); Reviews->SetNumberField(TEXT("maxItems"), 128);
    auto Item = MakeShared<FJsonObject>(); Item->SetStringField(TEXT("type"), TEXT("object")); Item->SetBoolField(TEXT("additionalProperties"), false);
    auto Identity = MakeShared<FJsonObject>(); TArray<TSharedPtr<FJsonValue>> Required;
    for (const TCHAR* Key : {TEXT("emitter_handle_id"), TEXT("module_guid"), TEXT("issue_id"), TEXT("short_text"), TEXT("long_text")})
    { auto Prop = MakeShared<FJsonObject>(); Prop->SetStringField(TEXT("type"), TEXT("string")); Identity->SetObjectField(Key, Prop); Required.Add(MakeShared<FJsonValueString>(Key)); }
    Item->SetObjectField(TEXT("properties"), Identity); Item->SetArrayField(TEXT("required"), Required); Reviews->SetObjectField(TEXT("items"), Item); DismissProps->SetObjectField(TEXT("reviewed_issues"), Reviews);
    Dismiss.InputSchema->SetObjectField(TEXT("properties"), DismissProps);
    Dismiss.InputSchema->SetArrayField(TEXT("required"), {MakeShared<FJsonValueString>(TEXT("asset_path")), MakeShared<FJsonValueString>(TEXT("expected_source_revision")), MakeShared<FJsonValueString>(TEXT("save_asset")), MakeShared<FJsonValueString>(TEXT("reviewed_issues"))});
    Dismiss.Execute = FVFXForgeToolExecute::CreateStatic(&DismissReviewedInfo); Registry.RegisterTool(Dismiss, Reason);
}
