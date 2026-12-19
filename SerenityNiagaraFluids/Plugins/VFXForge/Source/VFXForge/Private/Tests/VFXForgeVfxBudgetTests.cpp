#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialInstanceConstant.h"
#include "MaterialEditingLibrary.h"
#include "ShaderCompiler.h"
#include "RenderingThread.h"
#include "RHIGlobals.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "NiagaraSystem.h"
#include "NiagaraScript.h"
#include "Runtime/Launch/Resources/Version.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraGraph.h"
#include "NiagaraScriptVariable.h"
#include "VFXForgeNiagaraStackAudit.h"
#include "VFXForgeNiagaraSimulationAudit.h"
#include "Serialization/JsonSerializer.h"
#include "VFXForgeMcpServer.h"
#include "VFXForgeToolRegistry.h"
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"
#include "VFXForgeMaterialInspection.h"
#include "VFXForgeVfxBudget.h"

namespace
{
TSharedRef<FJsonObject> Receipt(const TCHAR* Material, const double Instructions, const double Bytes)
{
	const auto Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), true); Result->SetStringField(TEXT("asset_path"), Material);
	Result->SetNumberField(TEXT("pixel_shader_instructions"), Instructions);
	Result->SetNumberField(TEXT("vertex_shader_instructions"), 8);
	Result->SetNumberField(TEXT("samplers"), 1);
	const auto Texture = MakeShared<FJsonObject>();
	Texture->SetStringField(TEXT("texture_path"), TEXT("/Game/Shared.T_Shared"));
	Texture->SetNumberField(TEXT("resident_memory_bytes"), Bytes);
	Result->SetArrayField(TEXT("textures"), { MakeShared<FJsonValueObject>(Texture) });
	return Result;
}

TSharedRef<FJsonObject> Limit(const TCHAR* Metric, const TCHAR* Unit, const double Max)
{
	const auto Limits = MakeShared<FJsonObject>(), Entry = MakeShared<FJsonObject>();
	Entry->SetStringField(TEXT("unit"), Unit); Entry->SetNumberField(TEXT("max"), Max);
	Limits->SetObjectField(Metric, Entry); return Limits;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeBudgetAggregationTest, "VFXForge.Budget.MaterialAggregation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeBudgetAggregationTest::RunTest(const FString& Parameters)
{
	const auto A = Receipt(TEXT("/Game/A.M_A"), 91, 1024), B = Receipt(TEXT("/Game/B.M_B"), 120, 1024);
	const auto Metrics = VFXForgeVfxBudget::AggregateMaterials({ A, B, A });
	TestEqual(TEXT("Shared texture counted once"), Metrics->GetObjectField(TEXT("unique_texture_count"))->GetNumberField(TEXT("value")), 1.0);
	TestEqual(TEXT("Resident bytes deduplicated"), Metrics->GetObjectField(TEXT("texture_resident_bytes"))->GetNumberField(TEXT("value")), 1024.0);
	TestEqual(TEXT("Instructions are maximum, not sum"), Metrics->GetObjectField(TEXT("pixel_shader_instructions_max"))->GetNumberField(TEXT("value")), 120.0);
	TestEqual(TEXT("Memory estimate classified explicitly"), Metrics->GetObjectField(TEXT("texture_resident_bytes"))->GetStringField(TEXT("classification")), FString(TEXT("estimated")));
	TSharedPtr<FJsonObject> Checks;
	TestTrue(TEXT("Unit-bearing limit accepted"), VFXForgeVfxBudget::EvaluateThresholds(Metrics, Limit(TEXT("pixel_shader_instructions_max"), TEXT("instructions"), 100), Checks));
	TestEqual(TEXT("Exceedance reported"), Checks->GetArrayField(TEXT("checks"))[0]->AsObject()->GetStringField(TEXT("status")), FString(TEXT("exceeded")));
	TestFalse(TEXT("Wrong unit refused"), VFXForgeVfxBudget::EvaluateThresholds(Metrics, Limit(TEXT("pixel_shader_instructions_max"), TEXT("milliseconds"), 100), Checks));
	TestFalse(TEXT("Unknown metric refused"), VFXForgeVfxBudget::EvaluateThresholds(Metrics, Limit(TEXT("draw_calls"), TEXT("calls"), 10), Checks));
	const auto Missing = VFXForgeVfxBudget::AggregateMaterials({ A, TSharedPtr<FJsonObject>() });
	TestTrue(TEXT("Missing value is null, not zero"), Missing->GetObjectField(TEXT("texture_resident_bytes"))->Values[TEXT("value")]->IsNull());
	TestTrue(TEXT("Missing measurement supports unknown check"), VFXForgeVfxBudget::EvaluateThresholds(Missing, Limit(TEXT("texture_resident_bytes"), TEXT("bytes"), 2048), Checks));
	TestEqual(TEXT("Missing measurement cannot pass"), Checks->GetArrayField(TEXT("checks"))[0]->AsObject()->GetStringField(TEXT("status")), FString(TEXT("unknown")));
	const auto Conflict = VFXForgeVfxBudget::AggregateMaterials({ A, Receipt(TEXT("/Game/C.M_C"), 90, 512) });
	TestEqual(TEXT("Conflicting resident sizes unavailable"), Conflict->GetObjectField(TEXT("texture_resident_bytes"))->GetStringField(TEXT("availability")), FString(TEXT("unavailable")));
	const auto Empty = VFXForgeVfxBudget::AggregateMaterials({});
	TestTrue(TEXT("No samples are unavailable"), Empty->GetObjectField(TEXT("pixel_shader_instructions_max"))->Values[TEXT("value")]->IsNull());
	TestTrue(TEXT("GPU time never inferred"), Metrics->GetObjectField(TEXT("gpu_frame_time"))->Values[TEXT("value")]->IsNull());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeBudgetCachedStatsTest, "VFXForge.Budget.CachedStatsRefusal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeBudgetCachedStatsTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FJsonObject> Result;
	const FString Missing = TEXT("/Game/BudgetMissing_") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".M_Missing");
	TestFalse(TEXT("Unloaded asset cannot trigger load"), FVFXForgeMaterialInspection::GetCachedShaderStats(Missing, Result));
	TestEqual(TEXT("Unloaded reason"), Result->GetStringField(TEXT("error_code")), FString(TEXT("MATERIAL_NOT_LOADED")));
	UMaterial* Material = NewObject<UMaterial>(GetTransientPackage(), *FString::Printf(TEXT("BudgetProbe_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	if (!TestNotNull(TEXT("Transient material"), Material)) return false;
	const FString Before = FVFXForgeMaterialInspection::BuildGraphFingerprint(*Material);
	const bool bDirty = Material->GetOutermost()->IsDirty();
	TestFalse(TEXT("No shader resource is refused without PostEditChange or compilation"), FVFXForgeMaterialInspection::GetCachedShaderStats(Material->GetPathName(), Result));
	TestEqual(TEXT("Incomplete reason"), Result->GetStringField(TEXT("error_code")), FString(TEXT("SHADER_STATS_NOT_READY")));
	TestEqual(TEXT("Graph unchanged"), FVFXForgeMaterialInspection::BuildGraphFingerprint(*Material), Before);
	TestEqual(TEXT("Dirty state unchanged"), Material->GetOutermost()->IsDirty(), bDirty);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeBudgetNiagaraReceiptTest, "VFXForge.Budget.NiagaraReceiptAggregation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeBudgetNiagaraReceiptTest::RunTest(const FString& Parameters)
{
	const FGuid Id = FGuid::NewGuid();
	const auto Inventory = MakeShared<FJsonObject>(), Emitter = MakeShared<FJsonObject>(), Renderer = MakeShared<FJsonObject>();
	Inventory->SetBoolField(TEXT("success"), true); Inventory->SetStringField(TEXT("asset_path"), TEXT("/Game/Budget.NS_Budget"));
	Inventory->SetBoolField(TEXT("emitters_truncated"), false);
	Emitter->SetStringField(TEXT("handle_id"), Id.ToString(EGuidFormats::Digits)); Emitter->SetBoolField(TEXT("enabled"), true);
	Renderer->SetBoolField(TEXT("enabled"), true);
	Emitter->SetArrayField(TEXT("renderers"), { MakeShared<FJsonValueObject>(Renderer) });
	Inventory->SetArrayField(TEXT("emitters"), { MakeShared<FJsonValueObject>(Emitter) });
	const auto Simulation = MakeShared<FJsonObject>(), Sample = MakeShared<FJsonObject>(), Population = MakeShared<FJsonObject>();
	Simulation->SetBoolField(TEXT("success"), true); Simulation->SetStringField(TEXT("asset_path"), TEXT("/Game/Budget.NS_Budget"));
	Simulation->SetStringField(TEXT("expected_emitter_handle_id"), Id.ToString(EGuidFormats::DigitsWithHyphens));
	Simulation->SetBoolField(TEXT("all_samples_captured"), true); Simulation->SetBoolField(TEXT("requested_ages_verified"), true);
	Simulation->SetStringField(TEXT("sampling_mode"), TEXT("continuous_single_private_preview"));
	Population->SetBoolField(TEXT("full_population_measured"), true); Population->SetNumberField(TEXT("population_count"), 0);
	Sample->SetObjectField(TEXT("population_metrics"), Population); Sample->SetNumberField(TEXT("actual_system_age"), 0.5);
	Simulation->SetArrayField(TEXT("samples"), { MakeShared<FJsonValueObject>(Sample) });
	auto Metrics = VFXForgeVfxBudget::AggregateNiagara(Inventory, Simulation);
	TestEqual(TEXT("Structural renderer inventory"), Metrics->GetObjectField(TEXT("enabled_renderer_count"))->GetNumberField(TEXT("value")), 1.0);
	TestEqual(TEXT("Completed zero-population sample is valid zero"), Metrics->GetObjectField(TEXT("observed_particle_count_max"))->GetNumberField(TEXT("value")), 0.0);
	TestEqual(TEXT("Actual interval retained"), Metrics->GetObjectField(TEXT("sampling_interval"))->GetNumberField(TEXT("first_actual_age_seconds")), 0.5);
	TestFalse(TEXT("No draw call inference"), Metrics->HasField(TEXT("draw_calls")));
	Simulation->SetBoolField(TEXT("all_samples_captured"), false);
	Metrics = VFXForgeVfxBudget::AggregateNiagara(Inventory, Simulation);
	TestTrue(TEXT("Incomplete sample is null"), Metrics->GetObjectField(TEXT("observed_particle_count_max"))->TryGetField(TEXT("value"))->IsNull());
	Simulation->SetBoolField(TEXT("all_samples_captured"), true);
	Simulation->SetStringField(TEXT("asset_path"), TEXT("/Game/Other.NS_Other"));
	Metrics = VFXForgeVfxBudget::AggregateNiagara(Inventory, Simulation);
	TestTrue(TEXT("Wrong asset receipt is unavailable"), Metrics->GetObjectField(TEXT("observed_particle_count_max"))->TryGetField(TEXT("value"))->IsNull());
	Simulation->SetStringField(TEXT("asset_path"), TEXT("/Game/Budget.NS_Budget"));
	Inventory->SetBoolField(TEXT("emitters_truncated"), true);
	Metrics = VFXForgeVfxBudget::AggregateNiagara(Inventory, Simulation);
	TestTrue(TEXT("Truncated inventory cannot certify total"), Metrics->GetObjectField(TEXT("enabled_renderer_count"))->TryGetField(TEXT("value"))->IsNull());
	Metrics = VFXForgeVfxBudget::AggregateNiagara(Inventory, nullptr);
	TestTrue(TEXT("No sampling is not zero"), Metrics->GetObjectField(TEXT("observed_particle_count_max"))->TryGetField(TEXT("value"))->IsNull());
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeBudgetApiTest, "VFXForge.Budget.AuthenticatedApiAndLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeBudgetApiTest::RunTest(const FString& Parameters)
{
	const bool RetainFixture = FParse::Param(FCommandLine::Get(), TEXT("VFXForgeRetainBudgetFixture"));
	FString TrialRoot = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()); FPaths::NormalizeDirectoryName(TrialRoot);
	if (RetainFixture)
	{
		FString Marker;
		if (!TestTrue(TEXT("Retained fixture requires trial marker"), FFileHelper::LoadFileToString(Marker, *(TrialRoot / TEXT(".vfxforge-isolated-upgrade"))))) return false;
		Marker.TrimStartAndEndInline(); FPaths::NormalizeDirectoryName(Marker);
		if (!TestTrue(TEXT("Marker binds exact isolated project"), Marker.Equals(TrialRoot, ESearchCase::IgnoreCase))) return false;
	}
	VFXForgeVfxBudget::ShutdownJobs();
	FVFXForgeToolRegistry Registry; VFXForgeVfxBudget::Register(Registry);
	FVFXForgeMcpServer Server(Registry);
	bool Notification = false; FString A, B, Unused;
	const FString Init = TEXT(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-03-26"}})");
	Server.HandleJsonRpcRequest(Init, {}, Notification, A); Server.HandleJsonRpcRequest(Init, {}, Notification, B);
	TMap<FString, TArray<FString>> HeadersA, HeadersB;
	HeadersA.Add(TEXT("Mcp-Session-Id"), { A }); HeadersB.Add(TEXT("Mcp-Session-Id"), { B });
	const FString Ready = TEXT(R"({"jsonrpc":"2.0","method":"notifications/initialized"})");
	Server.HandleJsonRpcRequest(Ready, HeadersA, Notification, Unused); Server.HandleJsonRpcRequest(Ready, HeadersB, Notification, Unused);
	auto Call = [&](const TCHAR* Tool, const TSharedPtr<FJsonObject>& Args, bool Foreign = false)
	{
		const auto Meta = MakeShared<FJsonObject>(); Meta->SetStringField(TEXT("toolset_name"), TEXT("VFXReview"));
		Meta->SetStringField(TEXT("tool_name"), Tool); Meta->SetObjectField(TEXT("arguments"), Args);
		const auto Params = MakeShared<FJsonObject>(); Params->SetStringField(TEXT("name"), TEXT("call_tool")); Params->SetObjectField(TEXT("arguments"), Meta);
		const auto Rpc = MakeShared<FJsonObject>(); Rpc->SetStringField(TEXT("jsonrpc"), TEXT("2.0")); Rpc->SetNumberField(TEXT("id"), 2);
		Rpc->SetStringField(TEXT("method"), TEXT("tools/call")); Rpc->SetObjectField(TEXT("params"), Params);
		FString Body; FJsonSerializer::Serialize(Rpc, TJsonWriterFactory<>::Create(&Body));
		return Server.HandleJsonRpcRequest(Body, Foreign ? HeadersB : HeadersA, Notification, Unused)->GetObjectField(TEXT("result"))->GetObjectField(TEXT("structuredContent"));
	};
	const FString Folder = TEXT("/Game/VFXForge/Tests/BudgetApi_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	UPackage* Package = CreatePackage(*(Folder / TEXT("Fixtures"))); Package->MarkAsFullyLoaded();
	UMaterial* Material = NewObject<UMaterial>(Package, TEXT("M_Budget"), RF_Public | RF_Standalone);
	UNiagaraSystem* System = NewObject<UNiagaraSystem>(Package, TEXT("NS_Budget"), RF_Public | RF_Standalone);
	UNiagaraSystemFactoryNew::InitializeSystem(System, true);
	// Canonical source identity ignores detached metadata but must retain edits
	// to metadata used by the native graph's VariableToScriptVariable map.
	UNiagaraGraph* CheckpointGraph = NewObject<UNiagaraGraph>(System);
	UNiagaraScriptVariable* LiveMetadata = NewObject<UNiagaraScriptVariable>(CheckpointGraph);
	LiveMetadata->Variable = FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), TEXT("Particles.Checkpoint"));
	CheckpointGraph->GetAllMetaData().Add(LiveMetadata->Variable, LiveMetadata);
	FString CheckpointBefore, CheckpointAfter;
	TestTrue(TEXT("Native source checkpoint obtained"), VFXForgeNiagaraStackAudit::CaptureSourceRevision(*System, CheckpointBefore));
	UNiagaraScriptVariable* Detached = NewObject<UNiagaraScriptVariable>(CheckpointGraph);
	Detached->Variable = FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), TEXT("Particles.Detached"));
	Detached->Metadata.Description = FText::FromString(TEXT("Not referenced by native metadata lookup"));
	TestTrue(TEXT("Checkpoint after detached metadata creation"), VFXForgeNiagaraStackAudit::CaptureSourceRevision(*System, CheckpointAfter));
	TestEqual(TEXT("Detached metadata is not authored graph source"), CheckpointAfter, CheckpointBefore);
	Detached->MarkAsGarbage();
	TestTrue(TEXT("Checkpoint after detached metadata garbage marking"), VFXForgeNiagaraStackAudit::CaptureSourceRevision(*System, CheckpointAfter));
	TestEqual(TEXT("Detached metadata cleanup preserves checkpoint"), CheckpointAfter, CheckpointBefore);
	LiveMetadata->Metadata.Description = FText::FromString(TEXT("Changed live graph metadata"));
	TestTrue(TEXT("Checkpoint after live metadata edit"), VFXForgeNiagaraStackAudit::CaptureSourceRevision(*System, CheckpointAfter));
	TestTrue(TEXT("Native referenced metadata edits invalidate source"), CheckpointAfter != CheckpointBefore);
	// Marking garbage alone leaves objects in the outer hash until GC. Move this
	// test-only graph out of the live system before exposing the retained fixture.
	TestTrue(TEXT("Checkpoint unit graph detached from live fixture"), CheckpointGraph->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_DoNotDirty | REN_NonTransactional));
	UMaterialExpressionConstant* Constant = NewObject<UMaterialExpressionConstant>(Material);
	Material->GetExpressionCollection().AddExpression(Constant);
	const bool Dirty = Package->IsDirty();
	auto MaterialArgs = [&]()
	{
		const auto Args = MakeShared<FJsonObject>();
		Args->SetArrayField(TEXT("material_paths"), { MakeShared<FJsonValueString>(Material->GetPathName()) }); return Args;
	};
	auto SamplingArgs = [&]()
	{
		const auto Args = MakeShared<FJsonObject>(), Sample = MakeShared<FJsonObject>();
		Args->SetStringField(TEXT("niagara_system_path"), System->GetPathName());
		Sample->SetStringField(TEXT("emitter_name"), TEXT("NoSuchEmitter"));
		Sample->SetStringField(TEXT("expected_emitter_handle_id"), FGuid::NewGuid().ToString());
		Args->SetObjectField(TEXT("sampling"), Sample); return Args;
	};
	auto PollArgs = [&](const TSharedPtr<FJsonObject>& Queued)
	{
		const auto Args = MakeShared<FJsonObject>(); Args->SetStringField(TEXT("job_id"), Queued->GetStringField(TEXT("job_id"))); return Args;
	};
	TSharedPtr<FJsonObject> Outside;
	TestFalse(TEXT("No direct unauthenticated entry point"), VFXForgeVfxBudget::Audit(MaterialArgs(), Outside));
	TestEqual(TEXT("Authentication refusal"), Outside->GetStringField(TEXT("error_code")), FString(TEXT("MCP_SESSION_REQUIRED")));
	const auto Baseline = Call(TEXT("audit_vfx_budget"), MaterialArgs());
	TestTrue(TEXT("Authenticated default query returns report"), Baseline->GetBoolField(TEXT("success")));
	TestEqual(TEXT("Default query completes synchronously"), Baseline->GetStringField(TEXT("state")), FString(TEXT("complete")));
	const auto Report = Baseline->GetObjectField(TEXT("report"));
	TestFalse(TEXT("Default compile remains disabled"), Report->GetBoolField(TEXT("shader_compilation_requested")));
	TestEqual(TEXT("Default submits no compile calls"), Report->GetNumberField(TEXT("shader_compile_submission_calls")), 0.0);
	TestTrue(TEXT("No shader resource stays unknown"), Report->GetObjectField(TEXT("metrics"))->GetObjectField(TEXT("pixel_shader_instructions_max"))->TryGetField(TEXT("value"))->IsNull());
	TestTrue(TEXT("Report has bound session identity"), !Report->GetStringField(TEXT("session_identity")).IsEmpty());
	TestEqual(TEXT("Dirty unchanged by default"), Package->IsDirty(), Dirty);
	const auto Typo = MaterialArgs(); Typo->SetBoolField(TEXT("compile_shader"), true);
	TestEqual(TEXT("Unknown field refused"), Call(TEXT("audit_vfx_budget"), Typo)->GetStringField(TEXT("error_code")), FString(TEXT("INVALID_ARGUMENT")));
	const auto BadJson = MaterialArgs(); BadJson->SetStringField(TEXT("compile_shaders"), TEXT("true"));
	TestEqual(TEXT("Wrong JSON type refused"), Call(TEXT("audit_vfx_budget"), BadJson)->GetStringField(TEXT("error_code")), FString(TEXT("INVALID_ARGUMENT")));
	const auto BadUnit = MaterialArgs(); BadUnit->SetObjectField(TEXT("thresholds"), Limit(TEXT("texture_resident_bytes"), TEXT("megabytes"), 1));
	TestEqual(TEXT("Unit mismatch refused before work"), Call(TEXT("audit_vfx_budget"), BadUnit)->GetStringField(TEXT("error_code")), FString(TEXT("INVALID_BUDGET_THRESHOLD_UNIT_OR_LIMIT")));
	const auto OverLimit = MaterialArgs(); TArray<TSharedPtr<FJsonValue>> Paths;
	for (int32 Index = 0; Index < 33; ++Index) Paths.Add(MakeShared<FJsonValueString>(Material->GetPathName()));
	OverLimit->SetArrayField(TEXT("material_paths"), Paths);
	TestEqual(TEXT("Material count bound enforced"), Call(TEXT("audit_vfx_budget"), OverLimit)->GetStringField(TEXT("error_code")), FString(TEXT("BUDGET_MATERIAL_LIMIT")));
	const auto BadSteps = SamplingArgs(); BadSteps->GetObjectField(TEXT("sampling"))->SetArrayField(TEXT("sample_steps"), { MakeShared<FJsonValueNumber>(30), MakeShared<FJsonValueNumber>(15) });
	TestEqual(TEXT("Unsorted sampling refused"), Call(TEXT("audit_vfx_budget"), BadSteps)->GetStringField(TEXT("error_code")), FString(TEXT("INVALID_SAMPLE_STEPS")));
	const auto Queue = Call(TEXT("audit_vfx_budget"), SamplingArgs());
	if (!TestTrue(TEXT("Sampling work queues rather than runs inline"), Queue->HasField(TEXT("job_id"))))
	{
		AddError(TEXT("Current platform/quality unavailable to queue fixture; use a supported D3D editor context."));
		VFXForgeVfxBudget::ShutdownJobs(); Material->ClearFlags(RF_Public | RF_Standalone); System->ClearFlags(RF_Public | RF_Standalone); return false;
	}
	const auto Query = PollArgs(Queue);
	TestEqual(TEXT("Foreign valid session refused"), Call(TEXT("poll_vfx_budget_audit"), Query, true)->GetStringField(TEXT("error_code")), FString(TEXT("BUDGET_SESSION_MISMATCH")));
	TestEqual(TEXT("Owner reads queued work"), Call(TEXT("poll_vfx_budget_audit"), Query)->GetStringField(TEXT("state")), FString(TEXT("queued")));
	const auto Expiring = Call(TEXT("audit_vfx_budget"), SamplingArgs());
	VFXForgeVfxBudget::ExpireJobForTest(Expiring->GetStringField(TEXT("job_id")));
	TestEqual(TEXT("Expired owner token refused"), Call(TEXT("poll_vfx_budget_audit"), PollArgs(Expiring))->GetStringField(TEXT("error_code")), FString(TEXT("BUDGET_JOB_EXPIRED")));
	VFXForgeVfxBudget::RunJobsForTest();
	TestEqual(TEXT("Native missing emitter failure is retained"), Call(TEXT("poll_vfx_budget_audit"), Query)->GetStringField(TEXT("state")), FString(TEXT("failed")));
	VFXForgeVfxBudget::ShutdownJobs();
	TestEqual(TEXT("Shutdown removes tokens"), Call(TEXT("poll_vfx_budget_audit"), Query)->GetStringField(TEXT("error_code")), FString(TEXT("BUDGET_JOB_NOT_FOUND")));
	const auto DeadlineJob = Call(TEXT("audit_vfx_budget"), SamplingArgs());
	VFXForgeVfxBudget::ExhaustDeadlineForTest(DeadlineJob->GetStringField(TEXT("job_id")));
	VFXForgeVfxBudget::RunJobsForTest();
	TestEqual(TEXT("Work deadline is a failed receipt, not expiry or success"), Call(TEXT("poll_vfx_budget_audit"), PollArgs(DeadlineJob))->GetStringField(TEXT("error_code")), FString(TEXT("BUDGET_WORK_DEADLINE")));
	VFXForgeVfxBudget::ShutdownJobs();
	const auto StaleArgs = SamplingArgs(); StaleArgs->SetArrayField(TEXT("material_paths"), { MakeShared<FJsonValueString>(Material->GetPathName()) });
	const auto Stale = Call(TEXT("audit_vfx_budget"), StaleArgs);
	Constant->R = 42.0f;
	TestEqual(TEXT("Literal-only edit invalidates checkpoint"), Call(TEXT("poll_vfx_budget_audit"), PollArgs(Stale))->GetStringField(TEXT("error_code")), FString(TEXT("BUDGET_SOURCE_OR_CONTEXT_CHANGED")));
	VFXForgeVfxBudget::ShutdownJobs();
	for (int32 Index = 0; Index < 8; ++Index) TestTrue(TEXT("Bounded capacity admits eight"), Call(TEXT("audit_vfx_budget"), SamplingArgs())->HasField(TEXT("job_id")));
	TestEqual(TEXT("Ninth retained job refused"), Call(TEXT("audit_vfx_budget"), SamplingArgs())->GetStringField(TEXT("error_code")), FString(TEXT("BUDGET_QUEUE_FULL")));
	VFXForgeVfxBudget::ShutdownJobs();
	// Fixture setup explicitly compiles only this new unsaved material. It is not
	// the default budget request and must not be mistaken for its behavior.
	UTexture* White = LoadObject<UTexture>(nullptr, TEXT("/Engine/EngineResources/WhiteSquareTexture.WhiteSquareTexture"));
	UMaterialExpressionTextureSampleParameter2D* Texture = NewObject<UMaterialExpressionTextureSampleParameter2D>(Material);
	Texture->ParameterName = TEXT("SharedTexture"); Texture->Texture = White;
	Texture->AutoSetSampleType();
	Material->GetExpressionCollection().AddExpression(Texture);
	TestTrue(TEXT("Fixture emissive connection"), UMaterialEditingLibrary::ConnectMaterialProperty(Texture, TEXT("RGB"), MP_EmissiveColor));
	Material->SetFeatureLevelToCompile(GMaxRHIFeatureLevel, true);
	Material->PostEditChange();
	if (GShaderCompilingManager) GShaderCompilingManager->FinishAllCompilation();
	FlushRenderingCommands();
	UMaterialInstanceConstant* Instance = NewObject<UMaterialInstanceConstant>(Package, TEXT("MI_Budget"), RF_Public | RF_Standalone);
	Instance->SetParentEditorOnly(Material); Instance->PostEditChange();
	if (GShaderCompilingManager) GShaderCompilingManager->FinishAllCompilation();
	FlushRenderingCommands();
	const auto PositiveArgs = MaterialArgs();
	PositiveArgs->SetArrayField(TEXT("material_paths"), { MakeShared<FJsonValueString>(Material->GetPathName()), MakeShared<FJsonValueString>(Instance->GetPathName()) });
	const auto CompileArgs = MaterialArgs(); CompileArgs->SetBoolField(TEXT("compile_shaders"), true);
	const auto CompileQueue = Call(TEXT("audit_vfx_budget"), CompileArgs);
	if (!TestTrue(TEXT("Explicit shader request queues"), CompileQueue->HasField(TEXT("job_id")))) return false;
	VFXForgeVfxBudget::RunJobsForTest();
	if (GShaderCompilingManager) GShaderCompilingManager->FinishAllCompilation();
	FlushRenderingCommands(); VFXForgeVfxBudget::RunJobsForTest();
	const auto CompileReceipt = Call(TEXT("poll_vfx_budget_audit"), PollArgs(CompileQueue));
	TestEqual(TEXT("Explicit shader request completes"), CompileReceipt->GetStringField(TEXT("state")), FString(TEXT("complete")));
	FString CompileJson; FJsonSerializer::Serialize(CompileReceipt.ToSharedRef(), TJsonWriterFactory<>::Create(&CompileJson)); AddInfo(CompileJson);
	VFXForgeVfxBudget::ShutdownJobs();
	const FString BeforePositive = FVFXForgeMaterialInspection::BuildGraphFingerprint(*Material);
	{
		TGuardValue<FShaderCompilingManager*> MissingCompiler(GShaderCompilingManager, nullptr);
		const auto Unavailable = Call(TEXT("audit_vfx_budget"), CompileArgs);
		TestEqual(TEXT("Unavailable compiler does not queue"), Unavailable->GetStringField(TEXT("state")), FString(TEXT("complete")));
		TestEqual(TEXT("Unavailable compiler submits no jobs"), Unavailable->GetObjectField(TEXT("report"))->GetNumberField(TEXT("shader_compile_submission_calls")), 0.0);
		TestTrue(TEXT("Unavailable compiler is reported explicitly"), Unavailable->GetObjectField(TEXT("report"))->GetArrayField(TEXT("limitations")).Last()->AsString().Contains(TEXT("no submission was made")));
	}
	const bool PositiveDirty = Package->IsDirty();
	const auto Positive = Call(TEXT("audit_vfx_budget"), PositiveArgs);
	TestTrue(TEXT("Completed real shader and instance report"), Positive->GetBoolField(TEXT("success")));
	const auto PositiveReport = Positive->GetObjectField(TEXT("report"));
	const auto PositiveMetrics = PositiveReport->GetObjectField(TEXT("metrics"));
	FString PositiveJson; FJsonSerializer::Serialize(PositiveReport.ToSharedRef(), TJsonWriterFactory<>::Create(&PositiveJson)); AddInfo(PositiveJson);
	TestEqual(TEXT("Completed cached query submits no shaders"), PositiveReport->GetNumberField(TEXT("shader_compile_submission_calls")), 0.0);
	TestEqual(TEXT("Native material and instance receipts"), PositiveReport->GetArrayField(TEXT("material_receipts")).Num(), 2);
	for (const auto& NativeReceipt : PositiveReport->GetArrayField(TEXT("material_receipts")))
		TestTrue(TEXT("Native completed shader resource available"), NativeReceipt->AsObject()->GetBoolField(TEXT("success")));
	double Pixel = 0, Count = 0, Bytes = 0;
	TestTrue(TEXT("Real representative instruction count measured"), PositiveMetrics->GetObjectField(TEXT("pixel_shader_instructions_max"))->TryGetNumberField(TEXT("value"), Pixel) && Pixel > 0);
	TestTrue(TEXT("Real shared texture counted once across parent and instance"), PositiveMetrics->GetObjectField(TEXT("unique_texture_count"))->TryGetNumberField(TEXT("value"), Count) && Count == 1);
	TestTrue(TEXT("Native resident bytes estimate present"), PositiveMetrics->GetObjectField(TEXT("texture_resident_bytes"))->TryGetNumberField(TEXT("value"), Bytes) && Bytes > 0);
	TestEqual(TEXT("CPU timing provenance is not shader statistics"), PositiveMetrics->GetObjectField(TEXT("cpu_frame_time"))->GetStringField(TEXT("provenance")), FString(TEXT("Independent profiling receipt unavailable; no timing inferred")));
	const FString AfterPositive = FVFXForgeMaterialInspection::BuildGraphFingerprint(*Material);
	TestEqual(TEXT("Positive cached query preserves graph"), AfterPositive, BeforePositive);
	TestEqual(TEXT("Positive cached query preserves dirty state"), Package->IsDirty(), PositiveDirty);
	const auto ExceededArgs = PositiveArgs; ExceededArgs->SetObjectField(TEXT("thresholds"), Limit(TEXT("texture_resident_bytes"), TEXT("bytes"), 0));
	TestEqual(TEXT("Real resident estimate exceeds explicit zero budget"), Call(TEXT("audit_vfx_budget"), ExceededArgs)->GetObjectField(TEXT("report"))->GetObjectField(TEXT("threshold_evaluation"))->GetArrayField(TEXT("checks"))[0]->AsObject()->GetStringField(TEXT("status")), FString(TEXT("exceeded")));
	UNiagaraEmitter* Source = NewObject<UNiagaraEmitter>(GetTransientPackage(), NAME_None, RF_Transactional);
	UNiagaraEmitterFactoryNew::InitializeEmitter(Source, true);
	const FGuid HandleId = FNiagaraEditorUtilities::AddEmitterToSystem(*System, *Source, Source->GetExposedVersion().VersionGuid, true);
	System->RequestCompile(false); System->WaitForCompilationComplete(false, false);
	UNiagaraScript* RuntimeScript = System->GetSystemSpawnScript();
	FString BeforeRuntimeCache, AfterRuntimeCache;
	TestTrue(TEXT("Ready native script checkpoint"), VFXForgeNiagaraStackAudit::CaptureSourceRevision(*System, BeforeRuntimeCache));
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION < 8
	TestNotNull(TEXT("Native execution parameter store initializes"), RuntimeScript->GetExecutionReadyParameterStore(ENiagaraSimTarget::CPUSim));
#endif
	TestTrue(TEXT("Checkpoint after native cache initialization"), VFXForgeNiagaraStackAudit::CaptureSourceRevision(*System, AfterRuntimeCache));
	TestEqual(TEXT("Transient execution cache is not authored source"), AfterRuntimeCache, BeforeRuntimeCache);
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION < 8
	// Isolated script: do not prewarm the retained fixture's first-execution path.
	UNiagaraScript* OptimizationScript = DuplicateObject<UNiagaraScript>(RuntimeScript, GetTransientPackage());
	FString BeforeOptimization, AfterOptimization;
	TestTrue(TEXT("Optimization script checkpoint"), VFXForgeNiagaraStackAudit::CaptureSourceRevision(*OptimizationScript, BeforeOptimization));
	OptimizationScript->GetVMExecutableData().OptimizedByteCode.SetData(TArray<uint8>{1, 2, 3});
	TestTrue(TEXT("Checkpoint after transient optimized bytecode"), VFXForgeNiagaraStackAudit::CaptureSourceRevision(*OptimizationScript, AfterOptimization));
	TestEqual(TEXT("Transient optimized bytecode is not source"), AfterOptimization, BeforeOptimization);
	OptimizationScript->GetVMExecutableData().ByteCode.SetData(TArray<uint8>{4, 5, 6});
	TestTrue(TEXT("Checkpoint after original bytecode edit"), VFXForgeNiagaraStackAudit::CaptureSourceRevision(*OptimizationScript, AfterOptimization));
	TestTrue(TEXT("Original bytecode changes still invalidate checkpoint"), AfterOptimization != BeforeOptimization);
#endif
	const ENiagaraScriptUsage OriginalUsage = RuntimeScript->GetUsage();
	RuntimeScript->SetUsage(ENiagaraScriptUsage::SystemUpdateScript);
	TestTrue(TEXT("Checkpoint after authored usage change"), VFXForgeNiagaraStackAudit::CaptureSourceRevision(*System, AfterRuntimeCache));
	TestTrue(TEXT("Authored script usage still invalidates checkpoint"), AfterRuntimeCache != BeforeRuntimeCache);
	RuntimeScript->SetUsage(OriginalUsage);
	const auto OwnedSampleArgs = SamplingArgs();
	const auto OwnedSample = OwnedSampleArgs->GetObjectField(TEXT("sampling"));
	OwnedSample->SetStringField(TEXT("emitter_name"), System->GetEmitterHandles()[0].GetName().ToString());
	OwnedSample->SetStringField(TEXT("expected_emitter_handle_id"), HandleId.ToString(EGuidFormats::DigitsWithHyphens));
	const auto PendingPreview = Call(TEXT("audit_vfx_budget"), OwnedSampleArgs);
	VFXForgeVfxBudget::RunJobsForTest();
	TestEqual(TEXT("Owned native simulation pending"), Call(TEXT("poll_vfx_budget_audit"), PollArgs(PendingPreview))->GetStringField(TEXT("state")), FString(TEXT("pending")));
	const auto NativeSample = MakeShared<FJsonObject>();
	for (const auto& Pair : OwnedSample->Values) NativeSample->SetField(FString(*Pair.Key), Pair.Value);
	NativeSample->SetStringField(TEXT("asset_path"), System->GetPathName());
	TSharedPtr<FJsonObject> NativePending;
	TestFalse(TEXT("Owned queued simulation occupies native collector"), VFXForgeNiagaraSimulationAudit::Begin(NativeSample, NativePending));
	TestEqual(TEXT("Collector busy belongs to this pending budget"), NativePending->GetStringField(TEXT("error_code")), FString(TEXT("AUDIT_JOB_BUSY")));
	VFXForgeVfxBudget::ShutdownJobs();
	TestTrue(TEXT("Shutdown releases owned pending simulation"), VFXForgeNiagaraSimulationAudit::Begin(NativeSample, NativePending));
	VFXForgeNiagaraSimulationAudit::ShutdownJobs();
	TestEqual(TEXT("Shutdown removes pending budget receipt"), Call(TEXT("poll_vfx_budget_audit"), PollArgs(PendingPreview))->GetStringField(TEXT("error_code")), FString(TEXT("BUDGET_JOB_NOT_FOUND")));
	// A native missing-texture compiler failure must retain the actual errors.
	UMaterial* InvalidMaterial = NewObject<UMaterial>(Package, TEXT("M_InvalidBudget"), RF_Public | RF_Standalone);
	UMaterialExpressionTextureSample* MissingTexture = NewObject<UMaterialExpressionTextureSample>(InvalidMaterial);
	InvalidMaterial->GetExpressionCollection().AddExpression(MissingTexture);
	UMaterialEditingLibrary::ConnectMaterialProperty(MissingTexture, TEXT("RGB"), MP_EmissiveColor);
	InvalidMaterial->SetFeatureLevelToCompile(GMaxRHIFeatureLevel, true); InvalidMaterial->PostEditChange();
	const auto InvalidArgs = MakeShared<FJsonObject>();
	InvalidArgs->SetArrayField(TEXT("material_paths"), { MakeShared<FJsonValueString>(InvalidMaterial->GetPathName()) });
	InvalidArgs->SetBoolField(TEXT("compile_shaders"), true);
	const auto InvalidQueue = Call(TEXT("audit_vfx_budget"), InvalidArgs);
	if (TestTrue(TEXT("Invalid native shader request queues"), InvalidQueue->HasField(TEXT("job_id"))))
	{
		VFXForgeVfxBudget::RunJobsForTest();
		if (GShaderCompilingManager) GShaderCompilingManager->FinishAllCompilation();
		FlushRenderingCommands(); VFXForgeVfxBudget::RunJobsForTest();
		const auto FailedCompile = Call(TEXT("poll_vfx_budget_audit"), PollArgs(InvalidQueue));
		TestEqual(TEXT("Native compile failure does not succeed"), FailedCompile->GetStringField(TEXT("error_code")), FString(TEXT("BUDGET_SHADER_COMPILE_FAILED")));
		TestTrue(TEXT("Actual native compile errors retained"), FailedCompile->GetObjectField(TEXT("report"))->GetArrayField(TEXT("native_shader_compile_errors")).Num() > 0);
	}
	VFXForgeVfxBudget::ShutdownJobs(); InvalidMaterial->ClearFlags(RF_Public | RF_Standalone);
	if (RetainFixture)
	{
		// Test-owned, unsaved objects only. The public queue still retains weak refs.
		const auto Discovery = MakeShared<FJsonObject>(); Discovery->SetStringField(TEXT("project_dir"), TrialRoot);
		Discovery->SetStringField(TEXT("material_path"), Material->GetPathName()); Discovery->SetStringField(TEXT("instance_path"), Instance->GetPathName());
		Discovery->SetStringField(TEXT("niagara_system_path"), System->GetPathName());
		for (const auto& Handle : System->GetEmitterHandles()) if (Handle.GetId() == HandleId)
		{
			Discovery->SetStringField(TEXT("emitter_name"), Handle.GetName().ToString());
			Discovery->SetStringField(TEXT("emitter_handle_id"), HandleId.ToString(EGuidFormats::DigitsWithHyphens));
		}
		Discovery->SetStringField(TEXT("scope"), TEXT("unsaved_test_objects_live_only_until_owned_editor_exits"));
		FString DiscoveryJson; FJsonSerializer::Serialize(Discovery, TJsonWriterFactory<>::Create(&DiscoveryJson));
		TestTrue(TEXT("Live fixture discovery written"), FFileHelper::SaveStringToFile(DiscoveryJson, *(TrialRoot / TEXT("Saved") / (TEXT("Package3LiveFixture_") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".json")))));
	}
	else { Instance->ClearFlags(RF_Public | RF_Standalone); Material->ClearFlags(RF_Public | RF_Standalone); Package->SetDirtyFlag(false); }
	if (!RetainFixture) System->ClearFlags(RF_Public | RF_Standalone);
	return true;
}
#endif
