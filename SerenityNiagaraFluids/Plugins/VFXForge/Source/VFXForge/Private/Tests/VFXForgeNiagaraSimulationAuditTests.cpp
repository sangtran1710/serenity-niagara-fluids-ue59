#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "VFXForgeNiagaraSimulationAudit.h"
#include "VFXForgeToolRegistry.h"
#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeNiagaraSimulationMetricsTest, "VFXForge.Niagara.SimulationMetrics", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeNiagaraSimulationMetricsTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeNiagaraSimulationAudit;
	TSharedPtr<FJsonObject> Result;
	TArray<FVector> Positions = { FVector(-100, 0, 0), FVector(100, 0, 0) };
	TArray<FVector> Velocities = { FVector(-10, 0, 0), FVector(10, 0, 0) };
	TestTrue(TEXT("Complete population summarized"), Summarize(Positions, Velocities, Result));
	TestEqual(TEXT("Opposite velocities do not mean stationary particles"), Result->GetNumberField(TEXT("mean_speed")), 10.0);
	TestEqual(TEXT("Mean velocity can cancel"), Result->GetObjectField(TEXT("mean_velocity"))->GetNumberField(TEXT("x")), 0.0);
	TestEqual(TEXT("Actual position bounds"), Result->GetObjectField(TEXT("particle_center_bounds"))->GetObjectField(TEXT("extent"))->GetNumberField(TEXT("x")), 100.0);
	TestFalse(TEXT("No screen coverage certificate"), Result->GetBoolField(TEXT("rendered_coverage_measured")));
	Positions.Empty(); Velocities.Empty();
	for (int32 Index = 0; Index < 100; ++Index) { Positions.Add(FVector(Index,0,0)); Velocities.Add(FVector(Index,0,0)); }
	TestTrue(TEXT("Whole population not sampled prefix"), Summarize(Positions, Velocities, Result));
	TestEqual(TEXT("Population includes all rows"), Result->GetNumberField(TEXT("population_count")), 100.0);
	TestEqual(TEXT("Mean uses every row"), Result->GetNumberField(TEXT("mean_speed")), 49.5);
	TestEqual(TEXT("Extreme after row-response cap retained"), Result->GetNumberField(TEXT("max_speed")), 99.0);
	Velocities.RemoveAt(0);
	TestFalse(TEXT("Missing rows not silently dropped"), Summarize(Positions, Velocities, Result));
	Positions = { FVector::ZeroVector }; Velocities = { FVector(std::numeric_limits<double>::quiet_NaN(),0,0) };
	TestFalse(TEXT("Nonfinite rows refused"), Summarize(Positions, Velocities, Result));
	Positions.Empty(); Velocities.Empty();
	TestTrue(TEXT("Pure metrics helper explicitly represents empty population"), Summarize(Positions, Velocities, Result));
	TestEqual(TEXT("Empty population count is measured zero"), Result->GetNumberField(TEXT("population_count")), 0.0);
	TestTrue(TEXT("Empty speed is unknown, not zero"), Result->HasTypedField<EJson::Null>(TEXT("mean_speed")));
	{
		auto Receipt=MakeShared<FJsonObject>(); Receipt->SetBoolField(TEXT("all_samples_captured"),true); Receipt->SetBoolField(TEXT("requested_ages_verified"),true);
		auto Sample=MakeShared<FJsonObject>(); Sample->SetObjectField(TEXT("population_metrics"),Result);
		Receipt->SetArrayField(TEXT("samples"),{MakeShared<FJsonValueObject>(Sample)});
		auto Threshold=MakeShared<FJsonObject>(); Threshold->SetStringField(TEXT("metric_space"),TEXT("private_preview_world")); Threshold->SetNumberField(TEXT("population_min"),0);
		EvaluateThresholds(Receipt,Threshold); TestEqual(TEXT("Measured empty count can pass explicit zero minimum"),Receipt->GetStringField(TEXT("threshold_status")),FString(TEXT("passed")));
		Threshold->SetNumberField(TEXT("mean_speed_max"),100); EvaluateThresholds(Receipt,Threshold);
		TestEqual(TEXT("Empty speed remains unknown"),Receipt->GetStringField(TEXT("threshold_status")),FString(TEXT("unknown")));
		Threshold->RemoveField(TEXT("mean_speed_max")); Threshold->SetNumberField(TEXT("population_min"),1); EvaluateThresholds(Receipt,Threshold);
		TestEqual(TEXT("Explicit nonempty criterion fails empty population"),Receipt->GetStringField(TEXT("threshold_status")),FString(TEXT("failed")));
		Receipt->SetBoolField(TEXT("requested_ages_verified"),false); Threshold->SetNumberField(TEXT("population_min"),0); EvaluateThresholds(Receipt,Threshold);
		TestEqual(TEXT("Age mismatch cannot certify thresholds"),Receipt->GetStringField(TEXT("threshold_status")),FString(TEXT("unknown")));
	}
	FVFXForgeToolRegistry Registry; Register(Registry);
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>&) { return false; }));
	TSharedRef<FJsonObject> Request = MakeShared<FJsonObject>();
	Request->SetStringField(TEXT("asset_path"), TEXT("/Game/Unused.Unused")); Request->SetStringField(TEXT("emitter_name"), TEXT("Emitter"));
	Request->SetStringField(TEXT("expected_emitter_handle_id"), FGuid::NewGuid().ToString());
	Request->SetArrayField(TEXT("sample_steps"), { MakeShared<FJsonValueBoolean>(true) });
	TestFalse(TEXT("Malformed sample plan refused before loading"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("audit_niagara_simulation"), Request, Result));
	TestEqual(TEXT("Read bypasses deny-all authoring validator to reach input validation"), Result->GetStringField(TEXT("error_code")), FString(TEXT("INVALID_ARGUMENT")));
	Request->SetArrayField(TEXT("sample_steps"), { MakeShared<FJsonValueNumber>(30), MakeShared<FJsonValueNumber>(15) });
	TestFalse(TEXT("Unordered samples refuse"), Audit(Request, Result));
	Request->SetArrayField(TEXT("sample_steps"), { MakeShared<FJsonValueNumber>(31) });
	TestFalse(TEXT("Sample step cap refuse"), Audit(Request, Result));
	Request->SetArrayField(TEXT("sample_steps"), {});
	TestFalse(TEXT("Empty sample plan refuse"), Audit(Request, Result));
	Request->SetArrayField(TEXT("sample_steps"), { MakeShared<FJsonValueNumber>(15) });
	auto InvalidThreshold=MakeShared<FJsonObject>();
	InvalidThreshold->SetStringField(TEXT("metric_space"),TEXT("private_preview_world"));
	Request->SetObjectField(TEXT("thresholds"),InvalidThreshold);
	TestFalse(TEXT("A space without a criterion refuses"),Audit(Request,Result));
	TestEqual(TEXT("Threshold validation precedes asset loading"),Result->GetStringField(TEXT("error_code")),FString(TEXT("INVALID_THRESHOLDS")));
	InvalidThreshold->SetNumberField(TEXT("population_min"),0.5);
	TestFalse(TEXT("Fractional population refuses"),Audit(Request,Result));
	InvalidThreshold->SetNumberField(TEXT("population_min"),2); InvalidThreshold->SetNumberField(TEXT("population_max"),1);
	TestFalse(TEXT("Inverted population limits refuse"),Audit(Request,Result));
	InvalidThreshold->RemoveField(TEXT("population_max")); InvalidThreshold->SetNumberField(TEXT("population_min"),0);
	InvalidThreshold->SetStringField(TEXT("metric_space"),TEXT("guessed_world"));
	TestFalse(TEXT("Unknown coordinate space refuses before asset loading"),Audit(Request,Result));
	TestEqual(TEXT("Invalid space is explicit"),Result->GetStringField(TEXT("error_code")),FString(TEXT("INVALID_THRESHOLDS")));
	InvalidThreshold->SetStringField(TEXT("metric_space"),TEXT("private_preview_world")); InvalidThreshold->SetBoolField(TEXT("population_min"),true);
	TestFalse(TEXT("Boolean threshold refuses"),Audit(Request,Result));
	InvalidThreshold->SetNumberField(TEXT("population_min"),0); InvalidThreshold->SetNumberField(TEXT("art_score"),10);
	TestFalse(TEXT("Undeclared criteria refuse"),Audit(Request,Result));
	return true;
}
#endif
