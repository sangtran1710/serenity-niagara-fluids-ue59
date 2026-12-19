#include "VFXForgePythonToolset.h"
#include "VFXForgeDisplayText.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "Logging/LogVerbosity.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/OutputDevice.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/Paths.h"
#include "VFXForgeMaterialPlanStore.h"
#include "VFXForgeMcpSettings.h"
#include "VFXForgeToolRegistry.h"

// IPythonScriptPlugin::ExecPythonCommandEx is the only entry point that reports Python
// failure and captures Python's own log output. The 'py' console command discards both:
// GEngine->Exec returns whether the *console command* was recognized, not whether the
// script raised, and Python stdout is routed to LogPython rather than the Exec device.
// Engine reference (UE 5.7.4):
//   Engine/Plugins/Experimental/PythonScriptPlugin/Source/PythonScriptPlugin/Public/IPythonScriptPlugin.h
//   Engine/Plugins/Experimental/PythonScriptPlugin/Source/PythonScriptPlugin/Public/PythonScriptTypes.h
#include "IPythonScriptPlugin.h"
#include "PythonScriptTypes.h"

namespace
{
constexpr TCHAR PythonToolsetName[] = TEXT("Python");

/** Upper bound on the JSON payload for captured stdout and for the error trace. */
constexpr int32 MaxPythonOutputChars = 64 * 1024;
constexpr int32 MaxPythonErrorChars = 8 * 1024;

TSharedRef<FJsonObject> PyError(const FString& Code, const FString& Msg)
{
	TSharedRef<FJsonObject> R = MakeShared<FJsonObject>();
	R->SetBoolField(TEXT("success"), false);
	R->SetStringField(TEXT("error_code"), Code);
	R->SetStringField(TEXT("error_message"), Msg);
	return R;
}

/**
 * Appends Line to Out, keeping at most Budget characters, and reports whether anything was cut.
 *
 * Truncation is tracked rather than silently applied: an agent that receives a partial stdout
 * must be able to tell that it is partial, otherwise it will treat missing output as absence
 * of output. Whole lines are dropped instead of being cut mid-line so the tail of the payload
 * is never a half-formed traceback frame.
 */
void AppendLineWithinBudget(FString& Out, const FString& Line, const int32 Budget, bool& bInOutTruncated)
{
	// +1 for the newline separator that follows every retained line.
	if (Out.Len() + Line.Len() + 1 > Budget)
	{
		bInOutTruncated = true;
		return;
	}
	Out.Append(Line);
	Out.AppendChar(TEXT('\n'));
}

/**
 * Captures LogPython output straight from GLog for the duration of one Python execution.
 *
 * FPythonCommandEx::LogOutput is the documented channel and is preferred. This device is a
 * fallback for the case where it comes back empty even though Python did log: without it, a
 * failing script can report neither stdout nor a traceback, which is the exact blind spot this
 * change exists to remove. It only records the LogPython category, so unrelated engine logging
 * never leaks into a tool response.
 *
 * Registered and unregistered on the game thread around a synchronous call, so the captured
 * arrays are only touched from one thread; CanBeUsedOnAnyThread stays false accordingly.
 */
class FVFXForgePythonLogScope final : public FOutputDevice
{
public:
	FVFXForgePythonLogScope()
	{
		if (FOutputDeviceRedirector* Redirector = FOutputDeviceRedirector::Get())
		{
			// As of UE 5.7 AddOutputDevice serializes the existing backlog into the new device
			// (see the SerializeBacklog deprecation note in OutputDeviceRedirector.h). Capture is
			// therefore armed only after registration returns, so replayed LogPython lines from
			// earlier executions in this session cannot be misreported as this script's output.
			Redirector->AddOutputDevice(this);
			bRegistered = true;
			bCapturing = true;
		}
	}

	virtual ~FVFXForgePythonLogScope() override
	{
		bCapturing = false;
		if (bRegistered)
		{
			if (FOutputDeviceRedirector* Redirector = FOutputDeviceRedirector::Get())
			{
				Redirector->RemoveOutputDevice(this);
			}
			bRegistered = false;
		}
	}

	FVFXForgePythonLogScope(const FVFXForgePythonLogScope&) = delete;
	FVFXForgePythonLogScope& operator=(const FVFXForgePythonLogScope&) = delete;

	virtual void Serialize(const TCHAR* V, const ELogVerbosity::Type Verbosity, const FName& Category) override
	{
		static const FName PythonCategory(TEXT("LogPython"));
		if (!bCapturing || V == nullptr)
		{
			return;
		}
		if (Category != PythonCategory)
		{
			const ELogVerbosity::Type Level = static_cast<ELogVerbosity::Type>(Verbosity & ELogVerbosity::VerbosityMask);
			if (Level <= ELogVerbosity::Warning)
			{
				AppendLineWithinBudget(NativeDiagnostics, Category.ToString() + TEXT(": ") + V, MaxPythonErrorChars, bNativeDiagnosticsTruncated);
			}
			return;
		}

		EVFXForgePythonLogKind Kind = EVFXForgePythonLogKind::Info;
		// Verbosity carries flag bits (SetColor, BreakOnLog) alongside the level, so mask first.
		switch (Verbosity & ELogVerbosity::VerbosityMask)
		{
		case ELogVerbosity::Fatal:
		case ELogVerbosity::Error:
			Kind = EVFXForgePythonLogKind::Error;
			break;
		case ELogVerbosity::Warning:
			Kind = EVFXForgePythonLogKind::Warning;
			break;
		default:
			Kind = EVFXForgePythonLogKind::Info;
			break;
		}
		Lines.Emplace(FString(V), Kind);
	}

	/** False when GLog was unavailable, in which case this scope captured nothing. */
	bool IsRegistered() const { return bRegistered; }

	TArray<FVFXForgePythonLogLine> Lines;
	FString NativeDiagnostics;
	bool bNativeDiagnosticsTruncated = false;

private:
	bool bRegistered = false;

	/**
	 * Gates Serialize. False until registration completes so the backlog replay that
	 * AddOutputDevice performs is ignored, and false again before removal.
	 */
	bool bCapturing = false;
};

/**
 * Collects the distinct plan ids from '# VFXForgeMaterialPlanId: <id>' comment lines.
 * Only lines whose first non-blank character is '#' count, so a marker inside a string
 * literal or after code on the same line is ignored.
 */
TArray<FString> ExtractPlanIds(const FString& Script)
{
	const FString Marker(TEXT("VFXForgeMaterialPlanId:"));
	TArray<FString> Lines;
	Script.ParseIntoArrayLines(Lines, false);
	TArray<FString> PlanIds;
	for (FString Line : Lines)
	{
		Line.TrimStartInline();
		if (!Line.StartsWith(TEXT("#")))
		{
			continue;
		}
		FString Comment = Line.Mid(1);
		Comment.TrimStartInline();
		if (!Comment.StartsWith(Marker, ESearchCase::IgnoreCase))
		{
			continue;
		}
		FString PlanId = Comment.Mid(Marker.Len());
		PlanId.TrimStartAndEndInline();
		PlanId.ReplaceInline(TEXT("'"), TEXT(""));
		PlanId.ReplaceInline(TEXT("\""), TEXT(""));
		PlanId.TrimStartAndEndInline();
		if (!PlanId.IsEmpty())
		{
			PlanIds.AddUnique(PlanId);
		}
	}
	return PlanIds;
}

/**
 * True when Marker occurs in Script outside of the longer, unrelated ExcludedMarker.
 * MaterialExpressionCustomOutput is a separate non-HLSL node type and must not trip the gate.
 */
bool ContainsMarkerOutsideOf(const FString& Script, const FString& Marker, const FString& ExcludedMarker)
{
	int32 SearchStart = 0;
	while (SearchStart < Script.Len())
	{
		const int32 Found = Script.Find(Marker, ESearchCase::IgnoreCase, ESearchDir::FromStart, SearchStart);
		if (Found == INDEX_NONE)
		{
			return false;
		}
		if (!Script.Mid(Found, ExcludedMarker.Len()).Equals(ExcludedMarker, ESearchCase::IgnoreCase))
		{
			return true;
		}
		SearchStart = Found + Marker.Len();
	}
	return false;
}

bool IsPythonIdentifierChar(const TCHAR Char)
{
	return FChar::IsAlnum(Char) || Char == TEXT('_');
}

/**
 * True when Name is used in Script other than as the builtin call 'Name(' — an assignment,
 * 'def Name', 'import ... as Name', a keyword argument, or a bare reference. Any such use
 * means the name may no longer be the side-effect-free builtin, so probe stripping is unsafe.
 */
bool IsProbeNameRebound(const FString& Script, const FString& Name)
{
	int32 SearchStart = 0;
	while (SearchStart < Script.Len())
	{
		const int32 Found = Script.Find(Name, ESearchCase::CaseSensitive, ESearchDir::FromStart, SearchStart);
		if (Found == INDEX_NONE)
		{
			return false;
		}
		SearchStart = Found + Name.Len();
		const bool bWordStart = Found == 0 || (!IsPythonIdentifierChar(Script[Found - 1]) && Script[Found - 1] != TEXT('.'));
		const bool bWordEnd = SearchStart >= Script.Len() || !IsPythonIdentifierChar(Script[SearchStart]);
		if (!bWordStart || !bWordEnd)
		{
			continue;
		}
		int32 Next = SearchStart;
		while (Next < Script.Len() && (Script[Next] == TEXT(' ') || Script[Next] == TEXT('\t')))
		{
			++Next;
		}
		const bool bCall = Next < Script.Len() && Script[Next] == TEXT('(');
		const FString Before = Script.Mid(FMath::Max(0, Found - 4), FMath::Min(4, Found));
		if (!bCall || Before == TEXT("def "))
		{
			return true;
		}
	}
	return false;
}

/**
 * Strips Python comments and side-effect-free reflection probes before marker scanning.
 *
 * This narrows one proven false positive: a strictly read-only capability probe such as
 * hasattr(unreal, 'MaterialEditingLibrary') is rejected as a material mutation purely
 * because the class name appears as a substring. Only these constructs are removed:
 *   - '#' comments on lines without quotes, which Python never executes;
 *   - hasattr(...) / dir(...) calls whose arguments contain no nested call. They return a
 *     bool or a list of names, never a callable, and their arguments cannot invoke anything.
 *
 * getattr(...) is deliberately NOT stripped: it returns the attribute itself, so
 * getattr(getattr(unreal, "MaterialEditingLibrary"), "create_material_expression")(...)
 * is a real mutation. Probe calls with nested parentheses are kept because their arguments
 * are evaluated (hasattr(lib.create_material_expression(...), "x") executes the call). When a
 * script rebinds hasattr/dir, nothing is stripped. A probe must start at a word boundary, so
 * os.listdir(...) and os.path.isdir(...) are never mistaken for dir(...).
 *
 * This is a substring gate that steers cooperative agents; it is not a sandbox. Dynamically
 * built names (string concatenation, eval) are outside what it can detect.
 */
FString StripNonExecutableMarkerNoise(const FString& Script)
{
	static const TArray<FString> ProbeNames = { TEXT("hasattr"), TEXT("dir") };
	TArray<FString> ActiveProbes;
	for (const FString& Name : ProbeNames)
	{
		if (!IsProbeNameRebound(Script, Name))
		{
			ActiveProbes.Add(Name + TEXT("("));
		}
	}

	TArray<FString> Lines;
	Script.ParseIntoArrayLines(Lines, false);

	FString Result;
	Result.Reserve(Script.Len());
	for (FString Line : Lines)
	{
		// Drop trailing comments. Anything after an unquoted '#' cannot execute; when the
		// line contains a quote we conservatively keep it rather than parse Python strings.
		int32 HashIndex = INDEX_NONE;
		if (Line.FindChar(TEXT('#'), HashIndex)
			&& !Line.Contains(TEXT("'"))
			&& !Line.Contains(TEXT("\"")))
		{
			Line.LeftInline(HashIndex);
		}

		// Remove side-effect-free probe calls, keeping the rest of the line intact.
		for (const FString& Probe : ActiveProbes)
		{
			int32 SearchStart = 0;
			while (SearchStart < Line.Len())
			{
				const int32 ProbeIndex = Line.Find(Probe, ESearchCase::CaseSensitive, ESearchDir::FromStart, SearchStart);
				if (ProbeIndex == INDEX_NONE)
				{
					break;
				}
				const int32 OpenIndex = ProbeIndex + Probe.Len() - 1;
				SearchStart = OpenIndex + 1;
				if (ProbeIndex > 0 && (IsPythonIdentifierChar(Line[ProbeIndex - 1]) || Line[ProbeIndex - 1] == TEXT('.')))
				{
					continue;
				}

				int32 CloseIndex = INDEX_NONE;
				bool bNestedCall = false;
				for (int32 Index = OpenIndex + 1; Index < Line.Len(); ++Index)
				{
					if (Line[Index] == TEXT('('))
					{
						bNestedCall = true;
						break;
					}
					if (Line[Index] == TEXT(')'))
					{
						CloseIndex = Index;
						break;
					}
				}
				if (bNestedCall || CloseIndex == INDEX_NONE)
				{
					continue;
				}
				Line.RemoveAt(ProbeIndex, CloseIndex - ProbeIndex + 1, EAllowShrinking::No);
				SearchStart = ProbeIndex;
			}
		}

		Result.Append(Line);
		Result.AppendChar(TEXT('\n'));
	}
	return Result;
}

/** Package name of an object path: "/Game/X/M.M" -> "/Game/X/M". */
FString PackageOfAssetPath(const FString& Path)
{
	FString Package = Path;
	Package.TrimStartAndEndInline();
	int32 Dot = INDEX_NONE;
	if (Package.FindLastChar(TEXT('.'), Dot) && Dot > 0)
	{
		Package.LeftInline(Dot);
	}
	return Package;
}

/**
 * True when PackagePath occurs in Script as a whole path, so "/Game/X/M" does not match
 * "/Game/X/M_2" or "/Game/X/M/Sub". "/Game/X/M.M" and "/Game/X/M'" both count.
 */
bool ScriptReferencesPackage(const FString& Script, const FString& PackagePath)
{
	if (PackagePath.IsEmpty())
	{
		return false;
	}
	int32 SearchStart = 0;
	while (SearchStart < Script.Len())
	{
		const int32 Found = Script.Find(PackagePath, ESearchCase::IgnoreCase, ESearchDir::FromStart, SearchStart);
		if (Found == INDEX_NONE)
		{
			return false;
		}
		const int32 End = Found + PackagePath.Len();
		SearchStart = End;
		const bool bStartsCleanly = Found == 0 || !(IsPythonIdentifierChar(Script[Found - 1]) || Script[Found - 1] == TEXT('/'));
		const bool bEndsCleanly = End >= Script.Len() || !(IsPythonIdentifierChar(Script[End]) || Script[End] == TEXT('/'));
		if (bStartsCleanly && bEndsCleanly)
		{
			return true;
		}
	}
	return false;
}

/** Name-based detection of scripts that create or configure a Custom HLSL expression. */
bool MentionsCustomHlslExpression(const FString& Script)
{
	if (ContainsMarkerOutsideOf(Script, TEXT("MaterialExpressionCustom"), TEXT("MaterialExpressionCustomOutput"))
		|| ContainsMarkerOutsideOf(Script, TEXT("material_expression_custom"), TEXT("material_expression_custom_output")))
	{
		return true;
	}

	// Properties that only exist on MaterialExpressionCustom, so configuring an
	// already-existing Custom node is detected too.
	static const TArray<FString> CustomHlslPropertyMarkers = {
		TEXT("set_editor_property(\"code\""),
		TEXT("set_editor_property('code'"),
		TEXT("additional_outputs"),
		TEXT("additional_defines"),
		TEXT("include_file_paths")
	};
	for (const FString& Marker : CustomHlslPropertyMarkers)
	{
		if (Script.Contains(Marker, ESearchCase::IgnoreCase))
		{
			return true;
		}
	}
	return false;
}
} // namespace

FVFXForgePythonToolset::FVFXForgePythonToolset(FVFXForgeMaterialPlanStore* InPlanStore)
	: PlanStore(InPlanStore)
{
}

void FVFXForgePythonToolset::RegisterTools(FVFXForgeToolRegistry& Registry)
{
	TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
	Schema->SetStringField(TEXT("type"), TEXT("object"));
	Schema->SetBoolField(TEXT("additionalProperties"), false);
	TSharedRef<FJsonObject> Props = MakeShared<FJsonObject>();
	{
		TSharedRef<FJsonObject> ScriptProp = MakeShared<FJsonObject>();
		ScriptProp->SetStringField(TEXT("type"), TEXT("string"));
		ScriptProp->SetStringField(TEXT("description"), TEXT("Python source code to execute on the Unreal game thread via the Python Script Plugin."));
		Props->SetObjectField(TEXT("script"), ScriptProp);
	}
	Schema->SetObjectField(TEXT("properties"), Props);
	TArray<TSharedPtr<FJsonValue>> Req;
	Req.Add(MakeShared<FJsonValueString>(TEXT("script")));
	Schema->SetArrayField(TEXT("required"), Req);

	FVFXForgeToolDefinition Def;
	Def.ToolsetName = PythonToolsetName;
	Def.Name = TEXT("execute_python");
	Def.Description = TEXT("Execute a Python script inside Unreal Engine via the Python Script Plugin. Call through call_tool with toolset_name=Python and tool_name=execute_python. Requires Knowledge analysis_id. Material mutations additionally require a MaterialAnalysis plan created with create_material_plan, approved with approve_material_plan, and referenced by one '# VFXForgeMaterialPlanId: <approved-plan-id>' comment line in the script; the script must name the plan's target asset path literally. Custom HLSL requires a separate human opt-in and a custom_hlsl plan. Returns stdout output and success status.");
	Def.InputSchema = Schema;
	Def.Execute.BindRaw(this, &FVFXForgePythonToolset::ExecutePython);

	FString Err;
	if (!Registry.RegisterTool(Def, Err))
	{
		UE_LOG(LogTemp, Error, TEXT("Forge Python: failed to register execute_python: %s"), *Err);
	}
}

bool FVFXForgePythonToolset::ExecutePython(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!IsInGameThread())
	{
		OutResult = PyError(TEXT("GAME_THREAD_REQUIRED"), TEXT("execute_python must run on the game thread."));
		return false;
	}

	FString Script;
	if (!Input.IsValid() || !Input->TryGetStringField(TEXT("script"), Script) || Script.IsEmpty())
	{
		OutResult = PyError(TEXT("INVALID_ARGUMENT"), TEXT("script must be a non-empty string."));
		return false;
	}
	if (!ValidateEditorLifecycleSafety(Script, OutResult))
	{
		return false;
	}
	if (!ValidateMaterialMutationScope(Script, OutResult))
	{
		return false;
	}

	IPythonScriptPlugin* PythonPlugin = IPythonScriptPlugin::Get();
	if (!PythonPlugin || !PythonPlugin->IsPythonAvailable() || !PythonPlugin->IsPythonInitialized())
	{
		OutResult = PyError(
			TEXT("PYTHON_UNAVAILABLE"),
			TEXT("The Python Script Plugin is not loaded or Python is not initialized in this editor session."));
		return false;
	}

	// ExecuteFile mode is the only mode that accepts multi-statement scripts. It takes a
	// file path. Failed executions retain the staged source for traceback inspection.
	const FString TempDir = FPaths::ProjectSavedDir() / TEXT("VFXForge") / TEXT("PythonTemp");
	IFileManager::Get().MakeDirectory(*TempDir, true);
	const FString TempFile = TempDir / FString::Printf(
		TEXT("vfxforge_exec_%s.py"),
		*FGuid::NewGuid().ToString(EGuidFormats::Digits));
	if (!FFileHelper::SaveStringToFile(Script, *TempFile, FFileHelper::EEncodingOptions::ForceUTF8))
	{
		OutResult = PyError(TEXT("TEMP_FILE_ERROR"), TEXT("Failed to write temporary Python script file."));
		return false;
	}

	FPythonCommandEx Command;
	Command.ExecutionMode = EPythonCommandExecutionMode::ExecuteFile;
	Command.FileExecutionScope = EPythonFileExecutionScope::Private;
	Command.Flags = EPythonCommandFlags::Unattended;
	Command.Command = TempFile;

	FVFXForgePythonExecutionRecord Record;
	Record.ScriptPath = TempFile;
	FString NativeDiagnostics;
	bool bNativeDiagnosticsTruncated = false;
	{
		// The GLog scope must outlive the call and be torn down before the record is read.
		FVFXForgePythonLogScope LogScope;
		Record.bSucceeded = PythonPlugin->ExecPythonCommandEx(Command);
		Record.CommandResult = Command.CommandResult;
		NativeDiagnostics = LogScope.NativeDiagnostics;
		bNativeDiagnosticsTruncated = LogScope.bNativeDiagnosticsTruncated;

		if (Command.LogOutput.Num() > 0)
		{
			Record.CaptureSource = TEXT("command_log_output");
			Record.Lines.Reserve(Command.LogOutput.Num());
			for (const FPythonLogOutputEntry& Entry : Command.LogOutput)
			{
				EVFXForgePythonLogKind Kind = EVFXForgePythonLogKind::Info;
				switch (Entry.Type)
				{
				case EPythonLogOutputType::Error:
					Kind = EVFXForgePythonLogKind::Error;
					break;
				case EPythonLogOutputType::Warning:
					Kind = EVFXForgePythonLogKind::Warning;
					break;
				default:
					Kind = EVFXForgePythonLogKind::Info;
					break;
				}
				Record.Lines.Emplace(Entry.Output, Kind);
			}
		}
		else
		{
			// LogOutput was empty. Fall back to whatever LogPython emitted during the call so a
			// silent-but-failing script still reports its traceback.
			Record.Lines = MoveTemp(LogScope.Lines);
			Record.CaptureSource = LogScope.IsRegistered()
				? TEXT("log_python_fallback")
				: TEXT("none");
		}
	}

	if (Record.bSucceeded && NativeDiagnostics.IsEmpty())
	{
		IFileManager::Get().Delete(*TempFile, false, true);
	}
	const bool bSucceeded = BuildExecutionReport(Record, OutResult);
	const bool bScriptRetained = IFileManager::Get().FileExists(*TempFile);
	OutResult->SetBoolField(TEXT("script_retained"), bScriptRetained);
	if (bScriptRetained) OutResult->SetStringField(TEXT("script_path"), FPaths::ConvertRelativePathToFull(TempFile));
	else OutResult->RemoveField(TEXT("script_path"));
	OutResult->SetStringField(TEXT("validation_scope"), TEXT("Python execution only; does not prove asset compile, runtime, or visual correctness."));
	if (!NativeDiagnostics.IsEmpty())
	{
		OutResult->SetStringField(TEXT("native_diagnostics"), NativeDiagnostics);
		OutResult->SetBoolField(TEXT("native_diagnostics_truncated"), bNativeDiagnosticsTruncated);
		OutResult->SetStringField(TEXT("native_diagnostics_scope"), TEXT("Warnings/errors observed on the game thread during execution; causation by this script is not established."));
	}
	return bSucceeded;
}

bool FVFXForgePythonToolset::ValidateEditorLifecycleSafety(
	const FString& Script,
	TSharedPtr<FJsonObject>& OutResult) const
{
	const FString ScannableScript = StripNonExecutableMarkerNoise(Script);
	FString CompactScript;
	CompactScript.Reserve(ScannableScript.Len());
	for (const TCHAR Ch : ScannableScript)
	{
		if (!FChar::IsWhitespace(Ch))
		{
			CompactScript.AppendChar(Ch);
		}
	}

	if (ScannableScript.Contains(TEXT("VFXForgeMcpSettings"), ESearchCase::IgnoreCase)
		|| ScannableScript.Contains(TEXT("bAllowCustomHlslFromMcp"), ESearchCase::IgnoreCase)
		|| ScannableScript.Contains(TEXT("allow_custom_hlsl_from_mcp"), ESearchCase::IgnoreCase))
	{
		OutResult = PyError(
			TEXT("PYTHON_SETTINGS_BYPASS_BLOCKED"),
			FString::Printf(
				TEXT("UVFXForgeMcpSettings and Allow Custom HLSL From MCP are human-only Editor Preferences (%s) and cannot be read or modified from MCP Python scripts."),
				UVFXForgeMcpSettings::GetCustomHlslOptInLocation()));
		return false;
	}

	if (ScannableScript.Contains(TEXT("reload_packages"), ESearchCase::IgnoreCase))
	{
		OutResult = PyError(
			TEXT("UNSAFE_EDITOR_LIFECYCLE_OPERATION"),
			TEXT("Python reload_packages is blocked because Python-owned UObject references can prevent the current world package from being garbage-collected and crash the editor. Use a structured map operation or a controlled clean editor restart instead."));
		return false;
	}

	if (CompactScript.Contains(TEXT(".set_editor_property(\"parent\""), ESearchCase::IgnoreCase)
		|| CompactScript.Contains(TEXT(".set_editor_property('parent'"), ESearchCase::IgnoreCase))
	{
		OutResult = PyError(
			TEXT("PYTHON_CRASH_GUARD_RULE11"),
			TEXT("Rule 11 crash guard: mi.set_editor_property('parent', ...) skips RenderThread uniform-buffer flush on UE 5.8 and triggers D3D12 RHI crashes (RHIUniformBufferUtilities.h:167). Use unreal.MaterialEditingLibrary.set_material_instance_parent(mi, parent) followed by unreal.MaterialEditingLibrary.update_material_instance(mi) (or MaterialInstance.set_material_instance_parent)."));
		return false;
	}

	if (CompactScript.Contains(TEXT("EditorAssetLibrary.delete_asset"), ESearchCase::IgnoreCase)
		|| CompactScript.Contains(TEXT("EditorAssetLibrary.delete_loaded_asset"), ESearchCase::IgnoreCase))
	{
		OutResult = PyError(
			TEXT("PYTHON_CRASH_GUARD_RULE11"),
			TEXT("Rule 11 crash guard: unreal.EditorAssetLibrary.delete_asset() force-deletes loaded in-RAM packages on UE 5.8 (ObjectTools.cpp:4045) and corrupts D3D12/Lumen references. Clean up scratch assets offline while the Editor is closed."));
		return false;
	}

	if (ScannableScript.Contains(TEXT("import_asset_tasks"), ESearchCase::IgnoreCase)
		&& !ScannableScript.Contains(TEXT("register_slate_post_tick_callback"), ESearchCase::IgnoreCase)
		&& !Script.Contains(TEXT("# VFXForgeAllowOfflineImportTasks: true"), ESearchCase::CaseSensitive))
	{
		OutResult = PyError(
			TEXT("PYTHON_CRASH_GUARD_RULE11"),
			TEXT("Rule 11 crash guard: synchronous AssetTools.import_asset_tasks inside an MCP callback triggers UE 5.8 Interchange TaskGraph recursion crashes (TaskGraph.cpp:705). Use structured VFXAssets import tools, or defer via unreal.register_slate_post_tick_callback(...) with TextureFactory()."));
		return false;
	}

	return true;
}

bool FVFXForgePythonToolset::BuildExecutionReport(
	const FVFXForgePythonExecutionRecord& Record,
	TSharedPtr<FJsonObject>& OutResult)
{
	FString CapturedOutput;
	FString CapturedErrors;
	int32 InfoCount = 0;
	int32 WarningCount = 0;
	int32 ErrorCount = 0;
	bool bOutputTruncated = false;
	bool bErrorsTruncated = false;

	for (const FVFXForgePythonLogLine& Line : Record.Lines)
	{
		switch (Line.Kind)
		{
		case EVFXForgePythonLogKind::Error:
			++ErrorCount;
			// stderr and tracebacks go only to the error channel, never into 'output'.
			AppendLineWithinBudget(CapturedErrors, Line.Text, MaxPythonErrorChars, bErrorsTruncated);
			break;
		case EVFXForgePythonLogKind::Warning:
			++WarningCount;
			AppendLineWithinBudget(CapturedOutput, Line.Text, MaxPythonOutputChars, bOutputTruncated);
			break;
		default:
			++InfoCount;
			AppendLineWithinBudget(CapturedOutput, Line.Text, MaxPythonOutputChars, bOutputTruncated);
			break;
		}
	}

	if (!Record.bSucceeded)
	{
		// On failure CommandResult holds the Python exception trace. Prefer it, then fall back to
		// the captured error lines, so the caller always receives a concrete reason.
		FString ErrorDetail = Record.CommandResult;
		if (ErrorDetail.IsEmpty())
		{
			ErrorDetail = CapturedErrors;
		}
		if (ErrorDetail.IsEmpty())
		{
			ErrorDetail = TEXT("Python reported failure but produced no traceback on any capture channel. Inspect the LogPython output log in the editor.");
		}
		ErrorDetail = ErrorDetail.Left(MaxPythonErrorChars);

		OutResult = PyError(TEXT("PYTHON_EXECUTION_ERROR"), ErrorDetail);
		OutResult->SetStringField(TEXT("python_error"), ErrorDetail);
		OutResult->SetStringField(TEXT("output"), CapturedOutput);
		OutResult->SetBoolField(TEXT("output_truncated"), bOutputTruncated);
		if (!CapturedErrors.IsEmpty())
		{
			OutResult->SetStringField(TEXT("stderr"), CapturedErrors);
			OutResult->SetBoolField(TEXT("stderr_truncated"), bErrorsTruncated);
		}
		OutResult->SetNumberField(TEXT("log_entry_count"), Record.Lines.Num());
		OutResult->SetNumberField(TEXT("info_line_count"), InfoCount);
		OutResult->SetNumberField(TEXT("warning_line_count"), WarningCount);
		OutResult->SetNumberField(TEXT("error_line_count"), ErrorCount);
		OutResult->SetStringField(TEXT("capture_source"), Record.CaptureSource);
		if (!Record.ScriptPath.IsEmpty())
		{
			OutResult->SetStringField(TEXT("script_path"), Record.ScriptPath);
		}
		return false;
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("note"), TEXT("Script executed via IPythonScriptPlugin::ExecPythonCommandEx (ExecuteFile, private scope)."));
	OutResult->SetStringField(TEXT("output"), CapturedOutput);
	OutResult->SetBoolField(TEXT("output_truncated"), bOutputTruncated);
	OutResult->SetNumberField(TEXT("log_entry_count"), Record.Lines.Num());
	OutResult->SetNumberField(TEXT("info_line_count"), InfoCount);
	OutResult->SetNumberField(TEXT("warning_line_count"), WarningCount);
	OutResult->SetNumberField(TEXT("error_line_count"), ErrorCount);
	OutResult->SetStringField(TEXT("capture_source"), Record.CaptureSource);
	if (!CapturedErrors.IsEmpty())
	{
		// Python can log to stderr without raising; surface it without failing the call.
		OutResult->SetStringField(TEXT("stderr"), CapturedErrors);
		OutResult->SetBoolField(TEXT("stderr_truncated"), bErrorsTruncated);
	}
	return true;
}

bool FVFXForgePythonToolset::ValidateMaterialMutationScope(
	const FString& Script,
	TSharedPtr<FJsonObject>& OutResult) const
{
	static const TArray<FString> MaterialMutationMarkers = {
		TEXT("create_material_expression"),
		TEXT("delete_all_material_expressions"),
		TEXT("MaterialEditingLibrary"),
		TEXT("MaterialFactoryNew"),
		TEXT("recompile_material"),
		TEXT("set_material_instance_"),
		TEXT("set_material("),
		TEXT("create_material_instance")
	};

	// Marker scanning ignores comments and reflection-only probes. The plan-id marker itself
	// is still read from the unmodified script, because that marker lives in a '#' comment.
	const FString ScannableScript = StripNonExecutableMarkerNoise(Script);

	// A Custom HLSL node is itself a material mutation, so it enters the plan gate on its own.
	const bool bMentionsCustomHlsl = MentionsCustomHlslExpression(ScannableScript);
	bool bLooksLikeMaterialMutation = bMentionsCustomHlsl;
	for (const FString& Marker : MaterialMutationMarkers)
	{
		if (bLooksLikeMaterialMutation)
		{
			break;
		}
		if (ScannableScript.Contains(Marker, ESearchCase::IgnoreCase))
		{
			bLooksLikeMaterialMutation = true;
		}
	}
	if (!bLooksLikeMaterialMutation)
	{
		return true;
	}

	if (VFXForgeDisplayText::LooksCorrupted(Script))
	{
		OutResult = PyError(TEXT("INVALID_DISPLAY_TEXT"), TEXT("Material script contains corrupted Unicode. Resend the original Unicode text."));
		return false;
	}

	// Fail closed before any plan lookup: the project-level opt-in is the outermost gate.
	if (bMentionsCustomHlsl && !UVFXForgeMcpSettings::IsCustomHlslFromMcpAllowed())
	{
		OutResult = PyError(
			TEXT("CUSTOM_HLSL_NOT_ALLOWED"),
			FString::Printf(
				TEXT("This script creates or configures a Custom HLSL (MaterialExpressionCustom) node, which is disabled for MCP automation. A human must enable it manually at: %s. No MCP tool can change this setting."),
				UVFXForgeMcpSettings::GetCustomHlslOptInLocation()));
		return false;
	}

	if (!PlanStore)
	{
		OutResult = PyError(TEXT("MATERIAL_PLAN_REQUIRED"), TEXT("Material mutation is blocked because no MaterialAnalysis plan store is available."));
		return false;
	}

	const TArray<FString> PlanIds = ExtractPlanIds(Script);
	if (PlanIds.IsEmpty())
	{
		OutResult = PyError(TEXT("MATERIAL_PLAN_REQUIRED"), TEXT("Material mutation scripts must include '# VFXForgeMaterialPlanId: <approved-plan-id>' on its own comment line. First describe_toolset MaterialAnalysis, then call create_material_plan and approve_material_plan through call_tool. Use the returned approved plan_id in the script marker. The separate Knowledge analysis_id is still required for execute_python; it does not replace the material plan."));
		return false;
	}
	if (PlanIds.Num() > 1)
	{
		OutResult = PyError(TEXT("MATERIAL_PLAN_AMBIGUOUS"), TEXT("The script declares more than one VFXForgeMaterialPlanId. Use one approved plan per script, so each execution edits exactly one planned material."));
		return false;
	}
	const FString& PlanId = PlanIds[0];
	FVFXForgeMaterialPlan Plan;
	if (!PlanStore->IsApprovedPlan(PlanId) || !PlanStore->GetPlanById(PlanId, Plan))
	{
		OutResult = PyError(TEXT("MATERIAL_PLAN_NOT_APPROVED"), TEXT("The Material mutation script references a missing or unapproved MaterialAnalysis plan."));
		return false;
	}

	// An approved plan authorizes its own target only. Require the script to name that
	// package literally; a plan for one material must not unlock edits to any other.
	const FString TargetPackage = PackageOfAssetPath(Plan.TargetAssetPath);
	if (!ScriptReferencesPackage(ScannableScript, TargetPackage))
	{
		OutResult = PyError(
			TEXT("MATERIAL_PLAN_TARGET_NOT_REFERENCED"),
			FString::Printf(TEXT("The approved plan targets %s, but the script does not reference that asset path literally (comments do not count). Load the planned asset by its path, or create and approve a plan for the material this script edits."), *TargetPackage));
		OutResult->SetStringField(TEXT("plan_target_asset_path"), Plan.TargetAssetPath);
		return false;
	}

	if (bMentionsCustomHlsl)
	{
		if (Plan.ImplementationMode != TEXT("custom_hlsl"))
		{
			OutResult = PyError(
				TEXT("CUSTOM_HLSL_PLAN_MODE_MISMATCH"),
				TEXT("The referenced approved plan does not declare implementation_mode=custom_hlsl, so Custom HLSL authoring is rejected. Create and approve a custom_hlsl plan instead."));
			return false;
		}
	}
	return true;
}
