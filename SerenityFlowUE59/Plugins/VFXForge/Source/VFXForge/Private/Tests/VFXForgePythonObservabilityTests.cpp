#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "VFXForgePythonToolset.h"

namespace
{
FString ReadString(const TSharedPtr<FJsonObject>& Result, const TCHAR* Field)
{
	FString Value;
	if (Result.IsValid())
	{
		Result->TryGetStringField(Field, Value);
	}
	return Value;
}

int32 ReadNumber(const TSharedPtr<FJsonObject>& Result, const TCHAR* Field)
{
	int32 Value = -1;
	if (Result.IsValid())
	{
		Result->TryGetNumberField(Field, Value);
	}
	return Value;
}

bool ReadBool(const TSharedPtr<FJsonObject>& Result, const TCHAR* Field)
{
	bool bValue = false;
	if (Result.IsValid())
	{
		Result->TryGetBoolField(Field, bValue);
	}
	return bValue;
}

FVFXForgePythonExecutionRecord MakeRecord(const bool bSucceeded)
{
	FVFXForgePythonExecutionRecord Record;
	Record.bSucceeded = bSucceeded;
	Record.CaptureSource = TEXT("command_log_output");
	Record.ScriptPath = FPaths::ProjectSavedDir() / TEXT("VFXForge/PythonTemp/vfxforge_exec_TEST.py");
	return Record;
}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgePythonSuccessReportTest,
	"VFXForge.Python.ObservabilitySuccessReport",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgePythonSuccessReportTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	TSharedPtr<FJsonObject> Result;

	FVFXForgePythonExecutionRecord Record = MakeRecord(true);
	Record.Lines.Emplace(TEXT("hello"), EVFXForgePythonLogKind::Info);
	Record.Lines.Emplace(TEXT("second line"), EVFXForgePythonLogKind::Info);
	Record.Lines.Emplace(TEXT("deprecation warning"), EVFXForgePythonLogKind::Warning);

	TestTrue(TEXT("Success record reports success"), FVFXForgePythonToolset::BuildExecutionReport(Record, Result));
	TestTrue(TEXT("success field is true"), ReadBool(Result, TEXT("success")));

	// stdout is reported in emission order, one line per entry, warnings included.
	TestEqual(
		TEXT("stdout carries every non-error line"),
		ReadString(Result, TEXT("output")),
		FString(TEXT("hello\nsecond line\ndeprecation warning\n")));

	TestEqual(TEXT("log_entry_count"), ReadNumber(Result, TEXT("log_entry_count")), 3);
	TestEqual(TEXT("info_line_count"), ReadNumber(Result, TEXT("info_line_count")), 2);
	TestEqual(TEXT("warning_line_count"), ReadNumber(Result, TEXT("warning_line_count")), 1);
	TestEqual(TEXT("error_line_count"), ReadNumber(Result, TEXT("error_line_count")), 0);
	TestFalse(TEXT("output is not truncated"), ReadBool(Result, TEXT("output_truncated")));
	TestEqual(
		TEXT("capture_source is reported"),
		ReadString(Result, TEXT("capture_source")),
		FString(TEXT("command_log_output")));

	// No error lines means no stderr field at all, so callers can test presence.
	TestFalse(TEXT("stderr omitted when clean"), Result->HasField(TEXT("stderr")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgePythonUnsafeReloadGateTest,
	"VFXForge.Python.UnsafeReloadPackagesGate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgePythonUnsafeReloadGateTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FVFXForgePythonToolset Toolset;
	TSharedPtr<FJsonObject> Result;
	const FString Script = TEXT("unreal.EditorLoadingAndSavingUtils.reload_packages([package])");

	TestFalse(TEXT("reload_packages is rejected before Python execution"), Toolset.ValidateEditorLifecycleSafety(Script, Result));
	TestEqual(
		TEXT("reload_packages uses a stable safety error code"),
		ReadString(Result, TEXT("error_code")),
		FString(TEXT("UNSAFE_EDITOR_LIFECYCLE_OPERATION")));

	Result.Reset();
	TestTrue(
		TEXT("ordinary scripts remain allowed"),
		Toolset.ValidateEditorLifecycleSafety(TEXT("print('safe')"), Result));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgePythonStderrWithoutFailureTest,
	"VFXForge.Python.ObservabilityStderrWithoutFailure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgePythonStderrWithoutFailureTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	TSharedPtr<FJsonObject> Result;

	// Python can write to stderr without raising. That must surface, but must not fail the call.
	FVFXForgePythonExecutionRecord Record = MakeRecord(true);
	Record.Lines.Emplace(TEXT("computed value"), EVFXForgePythonLogKind::Info);
	Record.Lines.Emplace(TEXT("noisy library complaint"), EVFXForgePythonLogKind::Error);

	TestTrue(TEXT("stderr alone does not fail the call"), FVFXForgePythonToolset::BuildExecutionReport(Record, Result));
	TestTrue(TEXT("success stays true"), ReadBool(Result, TEXT("success")));
	TestEqual(
		TEXT("stderr is surfaced"),
		ReadString(Result, TEXT("stderr")),
		FString(TEXT("noisy library complaint\n")));
	TestEqual(TEXT("error_line_count counts stderr"), ReadNumber(Result, TEXT("error_line_count")), 1);

	// Error lines never contaminate stdout.
	TestEqual(
		TEXT("stdout excludes error lines"),
		ReadString(Result, TEXT("output")),
		FString(TEXT("computed value\n")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgePythonTracebackReportTest,
	"VFXForge.Python.ObservabilityTracebackReport",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgePythonTracebackReportTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	TSharedPtr<FJsonObject> Result;

	FVFXForgePythonExecutionRecord Record = MakeRecord(false);
	Record.CommandResult = TEXT("Traceback (most recent call last):\n  File \"x.py\", line 1\nRuntimeError: boom");
	Record.Lines.Emplace(TEXT("progress before the raise"), EVFXForgePythonLogKind::Info);
	Record.Lines.Emplace(TEXT("RuntimeError: boom"), EVFXForgePythonLogKind::Error);

	TestFalse(TEXT("Failure record reports failure"), FVFXForgePythonToolset::BuildExecutionReport(Record, Result));
	TestFalse(TEXT("success field is false"), ReadBool(Result, TEXT("success")));
	TestEqual(
		TEXT("stable error code"),
		ReadString(Result, TEXT("error_code")),
		FString(TEXT("PYTHON_EXECUTION_ERROR")));
	TestTrue(
		TEXT("error_message carries the traceback"),
		ReadString(Result, TEXT("error_message")).Contains(TEXT("RuntimeError: boom")));
	TestEqual(
		TEXT("python_error mirrors error_message"),
		ReadString(Result, TEXT("python_error")),
		ReadString(Result, TEXT("error_message")));

	// Partial stdout produced before the exception must survive the failure path.
	TestEqual(
		TEXT("stdout before the raise is retained"),
		ReadString(Result, TEXT("output")),
		FString(TEXT("progress before the raise\n")));
	TestEqual(
		TEXT("script_path is reported for correlation"),
		ReadString(Result, TEXT("script_path")),
		Record.ScriptPath);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgePythonSilentFailureTest,
	"VFXForge.Python.ObservabilitySilentFailure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgePythonSilentFailureTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	TSharedPtr<FJsonObject> Result;

	// Worst case: failure with no CommandResult and no captured lines. The report must still
	// explain itself rather than returning an empty error string.
	FVFXForgePythonExecutionRecord Record = MakeRecord(false);
	Record.CaptureSource = TEXT("none");

	TestFalse(TEXT("Silent failure still reports failure"), FVFXForgePythonToolset::BuildExecutionReport(Record, Result));
	TestEqual(
		TEXT("stable error code even when silent"),
		ReadString(Result, TEXT("error_code")),
		FString(TEXT("PYTHON_EXECUTION_ERROR")));
	TestFalse(TEXT("error_message is never empty"), ReadString(Result, TEXT("error_message")).IsEmpty());
	TestEqual(
		TEXT("capture_source explains the blind spot"),
		ReadString(Result, TEXT("capture_source")),
		FString(TEXT("none")));

	// Falls back to captured error lines when CommandResult is empty.
	FVFXForgePythonExecutionRecord Fallback = MakeRecord(false);
	Fallback.Lines.Emplace(TEXT("ValueError: from stderr only"), EVFXForgePythonLogKind::Error);
	TestFalse(TEXT("Fallback record reports failure"), FVFXForgePythonToolset::BuildExecutionReport(Fallback, Result));
	TestTrue(
		TEXT("error_message falls back to captured stderr"),
		ReadString(Result, TEXT("error_message")).Contains(TEXT("ValueError: from stderr only")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgePythonTruncationReportTest,
	"VFXForge.Python.ObservabilityTruncationReport",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgePythonTruncationReportTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	TSharedPtr<FJsonObject> Result;

	// Overflow stdout well past the 64 KiB budget and confirm truncation is both applied and
	// declared. A caller must never mistake a clipped payload for the whole output.
	FVFXForgePythonExecutionRecord Record = MakeRecord(true);
	const FString Chunk = FString::ChrN(1024, TEXT('x'));
	for (int32 Index = 0; Index < 80; ++Index)
	{
		Record.Lines.Emplace(Chunk, EVFXForgePythonLogKind::Info);
	}

	TestTrue(TEXT("Truncated success still succeeds"), FVFXForgePythonToolset::BuildExecutionReport(Record, Result));
	TestTrue(TEXT("output_truncated is declared"), ReadBool(Result, TEXT("output_truncated")));
	TestTrue(
		TEXT("output stays within the budget"),
		ReadString(Result, TEXT("output")).Len() <= 64 * 1024);
	TestEqual(TEXT("log_entry_count reports all lines seen"), ReadNumber(Result, TEXT("log_entry_count")), 80);
	TestEqual(TEXT("info_line_count reports all lines seen"), ReadNumber(Result, TEXT("info_line_count")), 80);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
