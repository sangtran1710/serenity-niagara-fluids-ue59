#pragma once

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "NiagaraSystem.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraScript.h"

// Read cached native events only; no compile, save, graph refresh or guessed messages.
namespace VFXForgeNiagaraCompileMessages
{
inline TSharedRef<FJsonObject> ReadScript(const UNiagaraScript* Script)
{
    auto Result = MakeShared<FJsonObject>();
    TArray<TSharedPtr<FJsonValue>> Messages;
    int32 Errors = 0, Warnings = 0;
    if (Script)
    {
        const auto& Events = Script->GetVMExecutableData().LastCompileEvents;
        for (int32 Index = 0; Index < Events.Num(); ++Index)
        {
            const auto& Event = Events[Index];
            Errors += Event.Severity == FNiagaraCompileEventSeverity::Error ? 1 : 0;
            Warnings += Event.Severity == FNiagaraCompileEventSeverity::Warning ? 1 : 0;
            if (Index >= 256) continue;
            auto Row = MakeShared<FJsonObject>();
            const TCHAR* Severity = Event.Severity == FNiagaraCompileEventSeverity::Error ? TEXT("error")
                : Event.Severity == FNiagaraCompileEventSeverity::Warning ? TEXT("warning")
                : Event.Severity == FNiagaraCompileEventSeverity::Log ? TEXT("log") : TEXT("display");
            Row->SetStringField(TEXT("severity"), Severity);
            Row->SetStringField(TEXT("message"), Event.Message);
            Row->SetStringField(TEXT("short_description"), Event.ShortDescription);
            Row->SetStringField(TEXT("node_guid"), Event.NodeGuid.ToString(EGuidFormats::DigitsWithHyphens));
            Row->SetStringField(TEXT("pin_guid"), Event.PinGuid.ToString(EGuidFormats::DigitsWithHyphens));
            TArray<TSharedPtr<FJsonValue>> Stack;
            for (const auto& Guid : Event.StackGuids) Stack.Add(MakeShared<FJsonValueString>(Guid.ToString(EGuidFormats::DigitsWithHyphens)));
            Row->SetArrayField(TEXT("callstack_guids"), Stack);
            Row->SetNumberField(TEXT("native_source"), static_cast<int32>(Event.Source));
            Messages.Add(MakeShared<FJsonValueObject>(Row));
        }
        Result->SetStringField(TEXT("script_path"), Script->GetPathName());
        Result->SetStringField(TEXT("usage"), UEnum::GetValueAsString(Script->GetUsage()));
        Result->SetStringField(TEXT("usage_guid"), Script->GetUsageId().ToString(EGuidFormats::DigitsWithHyphens));
        Result->SetStringField(TEXT("compile_status"), UEnum::GetValueAsString(Script->GetLastCompileStatus()));
        Result->SetNumberField(TEXT("message_count"), Events.Num());
        Result->SetBoolField(TEXT("messages_truncated"), Events.Num() > 256);
        Result->SetBoolField(TEXT("compilation_pending"), Script->IsScriptCompilationPending(false));
    }
    Result->SetNumberField(TEXT("error_message_count"), Errors);
    Result->SetNumberField(TEXT("warning_message_count"), Warnings);
    Result->SetArrayField(TEXT("messages"), Messages);
    Result->SetStringField(TEXT("provenance"), TEXT("cached VMExecutableData.LastCompileEvents; may describe previous compile when source is dirty/pending; not complete GPU shader diagnostics"));
    return Result;
}

inline TSharedRef<FJsonObject> ReadSystem(const UNiagaraSystem& System)
{
    auto Result = MakeShared<FJsonObject>();
    TArray<TSharedPtr<FJsonValue>> Rows;
    auto Append = [&](const UNiagaraScript* Script, const FNiagaraEmitterHandle* Handle)
    {
        if (!Script) return;
        auto Row = ReadScript(Script);
        if (Handle)
        {
            Row->SetStringField(TEXT("emitter_name"), Handle->GetName().ToString());
            Row->SetStringField(TEXT("emitter_handle_id"), Handle->GetId().ToString(EGuidFormats::DigitsWithHyphens));
            Row->SetStringField(TEXT("emitter_version_guid"), Handle->GetInstance().Version.ToString(EGuidFormats::DigitsWithHyphens));
        }
        Rows.Add(MakeShared<FJsonValueObject>(Row));
    };
    Append(System.GetSystemSpawnScript(), nullptr); Append(System.GetSystemUpdateScript(), nullptr);
    for (const auto& Handle : System.GetEmitterHandles())
    {
        const auto Instance = Handle.GetInstance();
        const auto* Data = Instance.GetEmitterData();
        if (!Data) continue;
        TArray<UNiagaraScript*> Scripts; Data->GetScripts(Scripts, true, false);
        for (const auto* Script : Scripts) Append(Script, &Handle);
    }
    Result->SetStringField(TEXT("asset_path"), System.GetPathName());
    Result->SetBoolField(TEXT("outstanding_compilation"), System.HasOutstandingCompilationRequests(true));
    Result->SetArrayField(TEXT("scripts"), Rows);
    Result->SetStringField(TEXT("capture_phase"), TEXT("read_current_cached_compile"));
    return Result;
}
}

