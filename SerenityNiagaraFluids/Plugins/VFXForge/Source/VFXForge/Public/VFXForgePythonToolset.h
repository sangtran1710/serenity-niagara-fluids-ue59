#pragma once

#include "CoreMinimal.h"
#include "VFXForgeToolRegistry.h"

class FVFXForgeMaterialPlanStore;

/** Severity of a single captured Python log line. Mirrors EPythonLogOutputType. */
enum class EVFXForgePythonLogKind : uint8
{
	Info,
	Warning,
	Error,
};

/**
 * One captured Python log line, in a form that does not depend on the Python Script Plugin.
 *
 * PythonScriptPlugin is a private dependency of this module, so EPythonLogOutputType and
 * FPythonLogOutputEntry cannot appear in a public header. Translating into this POD at the
 * capture site also lets the report builder be unit tested with no Python interpreter.
 */
struct FVFXForgePythonLogLine
{
	FString Text;
	EVFXForgePythonLogKind Kind = EVFXForgePythonLogKind::Info;

	FVFXForgePythonLogLine() = default;
	FVFXForgePythonLogLine(FString InText, const EVFXForgePythonLogKind InKind)
		: Text(MoveTemp(InText))
		, Kind(InKind)
	{
	}
};

/** Everything observed about one Python execution, before it is turned into a JSON report. */
struct FVFXForgePythonExecutionRecord
{
	/** Whether ExecPythonCommandEx reported success. */
	bool bSucceeded = false;

	/** Captured log lines in emission order. */
	TArray<FVFXForgePythonLogLine> Lines;

	/** FPythonCommandEx::CommandResult. On failure this is the Python exception trace. */
	FString CommandResult;

	/** Which capture channel supplied Lines, reported as 'capture_source' for diagnosis. */
	FString CaptureSource;

	/** Temp file the script was staged to, so log lines and tracebacks can be correlated. */
	FString ScriptPath;
};

/** Registers the execute_python tool into VFX Forge. */
class VFXFORGE_API FVFXForgePythonToolset
{
public:
	explicit FVFXForgePythonToolset(FVFXForgeMaterialPlanStore* InPlanStore = nullptr);

	void RegisterTools(FVFXForgeToolRegistry& Registry);

	/**
	 * Static preflight for execute_python. Returns false and fills OutResult when the script
	 * must be rejected before any Python is executed. Exposed so automation tests can cover
	 * the gate without running Python.
	 */
	bool ValidateMaterialMutationScope(const FString& Script, TSharedPtr<FJsonObject>& OutResult) const;

	/** Reject editor lifecycle operations that are unsafe while Python owns UObject references. */
	bool ValidateEditorLifecycleSafety(const FString& Script, TSharedPtr<FJsonObject>& OutResult) const;

	/**
	 * Builds the execute_python JSON report from an execution record. Pure and Python-free, so
	 * automation tests can cover stdout/stderr routing, traceback reporting, counts, and
	 * truncation accounting without an interpreter.
	 *
	 * Returns the same value that ExecutePython returns, i.e. Record.bSucceeded.
	 */
	static bool BuildExecutionReport(
		const FVFXForgePythonExecutionRecord& Record,
		TSharedPtr<FJsonObject>& OutResult);

private:
	bool ExecutePython(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;

	FVFXForgeMaterialPlanStore* PlanStore = nullptr;
};
