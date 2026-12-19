#include "VFXForgeVfxBudget.h"

#include "Containers/Ticker.h"
#include "DataDrivenShaderPlatformInfo.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "MaterialShared.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpression.h"
#include "Materials/MaterialExpressionMaterialFunctionCall.h"
#include "Materials/MaterialFunction.h"
#include "Materials/MaterialFunctionInterface.h"
#include "Materials/MaterialInstance.h"
#include "Misc/App.h"
#include "Misc/CoreDelegates.h"
#include "Misc/EngineVersion.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "NiagaraSystem.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "RHIGlobals.h"
#include "Runtime/Launch/Resources/Version.h"
#include "Serialization/JsonSerializer.h"
#include "ShaderCompiler.h"
#include "UObject/Package.h"
#include "VFXForgeMaterialInspection.h"
#include "VFXForgeMcpServer.h"
#include "VFXForgeNiagaraInspection.h"
#include "VFXForgeNiagaraSimulationAudit.h"
#include "VFXForgeNiagaraStackAudit.h"
#include "VFXForgeReflectionSnapshot.h"
#include "VFXForgeToolRegistry.h"

namespace
{
constexpr int32 MaxMaterials = 32, MaxJobs = 8;
constexpr double RetentionSeconds = 600, WorkDeadlineSeconds = 120;
struct FTarget
{
	TWeakObjectPtr<UObject> Object;
	FString Path, Revision;
	TMap<FString, FString> ObjectHashes;
	bool Dirty = false;
	bool Absent = false;
};
struct FBudgetJob
{
	FString Id, Scope, State = TEXT("queued"), Error, Platform, Quality, RequestedPlatform, RequestedQuality, SimulationId;
	TArray<FTarget> Targets;
	TArray<FString> Materials;
	TSharedPtr<FJsonObject> Inventory, Sampling, Thresholds, Simulation, Report;
	double Created = 0, Expires = 0;
	bool CompileRequested = false, CompileSubmitted = false;
	bool QueueCompile = false;
	int32 CompileSubmissionCalls = 0;
};
TMap<FString, TSharedPtr<FBudgetJob>> Jobs;
FTSTicker::FDelegateHandle Ticker;
FDelegateHandle ExitHook;
bool InsideTicker = false, ShutdownRequested = false;

bool BudgetError(TSharedPtr<FJsonObject>& Result, const TCHAR* Code, const TCHAR* Message)
{
	Result = MakeShared<FJsonObject>(); Result->SetBoolField(TEXT("success"), false);
	Result->SetStringField(TEXT("error_code"), Code); Result->SetStringField(TEXT("error_message"), Message);
	return false;
}
FString Json(const TSharedRef<FJsonObject>& Object)
{
	FString Text;
	FJsonSerializer::Serialize(Object, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text));
	return Text;
}
FString QualityName(const int32 Level)
{
	switch (Level)
	{
	case EMaterialQualityLevel::Low: return TEXT("Low");
	case EMaterialQualityLevel::Medium: return TEXT("Medium");
	case EMaterialQualityLevel::High: return TEXT("High");
	case EMaterialQualityLevel::Epic: return TEXT("Epic");
	case EMaterialQualityLevel::Num: return TEXT("shared_all_quality_levels");
	default: return TEXT("unavailable");
	}
}
FString CurrentQuality()
{
	const auto* Variable = IConsoleManager::Get().FindConsoleVariable(TEXT("r.MaterialQualityLevel"));
	return Variable ? QualityName(Variable->GetInt()) : TEXT("unavailable");
}
FString CurrentPlatform()
{
	return FDataDrivenShaderPlatformInfo::IsValid(GMaxRHIShaderPlatform)
		? FDataDrivenShaderPlatformInfo::GetName(GMaxRHIShaderPlatform).ToString() : TEXT("unavailable");
}
FMaterialResource* Resource(UMaterialInterface& Material)
{
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 8
	return Material.GetMaterialResource(GMaxRHIShaderPlatform);
#else
	return Material.GetMaterialResource(GMaxRHIFeatureLevel);
#endif
}
bool Path(const FString& Value)
{
	return Value.Len() < 2048 && Value.StartsWith(TEXT("/Game/")) && Value.Contains(TEXT("."))
		&& !Value.Contains(TEXT("..")) && !Value.Contains(TEXT(":")) && !Value.Contains(TEXT("\\"));
}
bool String(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key, FString& Value)
{
	return Object.IsValid() && Object->HasTypedField<EJson::String>(Key) && Object->TryGetStringField(Key, Value)
		&& !Value.IsEmpty() && Value.Len() < 2048;
}

// Material authored settings, expressions, wires, parent chain and called function sources.
// Not compiled shader resources, disk save identity or a whole-system invariant lock.
bool MaterialRevision(UMaterialInterface& Material, FString& Revision)
{
	TArray<UObject*> Pending = { &Material };
	TSet<UObject*> Seen;
	TArray<FString> Records;
	int64 Characters = 0;
	VFXForgeReflectionSnapshot::FOptions Options; Options.bEditableOnly = true;
	for (int32 Index = 0; Index < Pending.Num(); ++Index)
	{
		if (Pending.Num() > 4096) return false;
		UObject* Object = Pending[Index];
		if (!Object || Seen.Contains(Object)) continue;
		Seen.Add(Object);
		VFXForgeReflectionSnapshot::FStats Stats;
		FString Record = Object->GetPathName() + TEXT("|") + Object->GetClass()->GetPathName()
			+ TEXT("|") + Json(VFXForgeReflectionSnapshot::SnapshotObject(*Object, Options, Stats));
		if (Stats.TruncatedValues != 0) return false;
		if (auto* Instance = Cast<UMaterialInstance>(Object))
		{
			if (!Instance->Parent || Seen.Contains(Instance->Parent.Get())) return false;
			Pending.Add(Instance->Parent.Get());
		}
		if (auto* Base = Cast<UMaterial>(Object))
		{
			Record += TEXT("|") + FVFXForgeMaterialInspection::BuildGraphFingerprint(*Base);
			for (UMaterialExpression* Expression : Base->GetExpressionCollection().Expressions) if (Expression) Pending.Add(Expression);
		}
		if (auto* Function = Cast<UMaterialFunctionInterface>(Object))
		{
			auto* BaseFunction = Function->GetBaseFunction();
			if (!BaseFunction) return false;
			if (BaseFunction != Function) Pending.Add(BaseFunction);
			for (UMaterialExpression* Expression : BaseFunction->GetExpressionCollection().Expressions) if (Expression) Pending.Add(Expression);
		}
		if (auto* Expression = Cast<UMaterialExpression>(Object))
		{
			for (int32 InputIndex = 0; const auto* Input = Expression->GetInput(InputIndex); ++InputIndex)
			{
				if (InputIndex > 1024) return false;
				Record += FString::Printf(TEXT("|%d:%s:%d:%d:%d:%d:%d:%d"), InputIndex,
					Input->Expression ? *Input->Expression->GetPathName() : TEXT(""), Input->OutputIndex,
					Input->Mask, Input->MaskR, Input->MaskG, Input->MaskB, Input->MaskA);
			}
			if (auto* Call = Cast<UMaterialExpressionMaterialFunctionCall>(Expression))
			{
				if (!Call->MaterialFunction) return false;
				Pending.Add(Call->MaterialFunction.Get());
			}
		}
		Characters += Record.Len(); if (Characters > 4 * 1024 * 1024) return false;
		Records.Add(MoveTemp(Record));
	}
	Records.Sort(); Revision = FMD5::HashAnsiString(*FString::Join(Records, TEXT("\n"))); return true;
}
bool Revision(UObject& Object, FString& Value, TMap<FString, FString>* ObjectHashes = nullptr)
{
	if (auto* Material = Cast<UMaterialInterface>(&Object)) return MaterialRevision(*Material, Value);
	if (Cast<UNiagaraSystem>(&Object)) return VFXForgeNiagaraStackAudit::CaptureSourceRevision(Object, Value, ObjectHashes);
	return false;
}
bool Target(FBudgetJob& Job, UObject& Object)
{
	if (Job.Targets.ContainsByPredicate([&](const FTarget& Item) { return Item.Object.Get() == &Object; })) return true;
	FTarget Item; Item.Object = &Object; Item.Path = Object.GetPathName(); Item.Dirty = Object.GetOutermost()->IsDirty();
	if (!Revision(Object, Item.Revision, &Item.ObjectHashes)) return false;
	Job.Targets.Add(MoveTemp(Item)); return true;
}
bool Unchanged(const FBudgetJob& Job)
{
	if (Job.Platform != CurrentPlatform() || Job.Quality != CurrentQuality()) return false;
	for (const auto& Item : Job.Targets)
	{
		if (Item.Absent) { if (FindObject<UObject>(nullptr, *Item.Path)) return false; continue; }
		FString Current;
		TMap<FString, FString> CurrentHashes;
		if (!Item.Object.IsValid() || Item.Object->GetPathName() != Item.Path
			|| Item.Object->GetOutermost()->IsDirty() != Item.Dirty || !Revision(*Item.Object, Current, &CurrentHashes)) return false;
		if (Current != Item.Revision)
		{
			int32 Changed = 0;
			for (const auto& Pair : CurrentHashes)
				if (Item.ObjectHashes.FindRef(Pair.Key) != Pair.Value && ++Changed <= 16)
					UE_LOG(LogTemp, Display, TEXT("Budget source checkpoint changed object: %s"), *Pair.Key);
			for (const auto& Pair : Item.ObjectHashes)
				if (!CurrentHashes.Contains(Pair.Key) && ++Changed <= 16)
					UE_LOG(LogTemp, Display, TEXT("Budget source checkpoint lost object: %s"), *Pair.Key);
			UE_LOG(LogTemp, Display, TEXT("Budget source checkpoint %s: %d object differences; baseline=%s current=%s"), *Item.Path, Changed, *Item.Revision, *Current);
			return false;
		}
	}
	return true;
}
void CancelOwnedSimulation(FBudgetJob& Job)
{
	if (Job.SimulationId.IsEmpty()) return;
	const auto Args = MakeShared<FJsonObject>(); Args->SetStringField(TEXT("job_id"), Job.SimulationId);
	TSharedPtr<FJsonObject> Receipt;
	if (VFXForgeNiagaraSimulationAudit::Poll(Args, Receipt))
	{
		const FString State = Receipt->GetStringField(TEXT("state"));
		if (State == TEXT("queued") || State == TEXT("running")) VFXForgeNiagaraSimulationAudit::ShutdownJobs();
	}
}
void Expire()
{
	TArray<FString> Remove;
	for (const auto& Pair : Jobs) if (FPlatformTime::Seconds() >= Pair.Value->Expires)
	{
		CancelOwnedSimulation(*Pair.Value); Remove.Add(Pair.Key);
	}
	for (const auto& Id : Remove) Jobs.Remove(Id);
}

TSharedRef<FJsonObject> Collect(FBudgetJob& Job, const bool bPlatformAvailable, const TCHAR* Limitation = nullptr)
{
	const auto Report = MakeShared<FJsonObject>();
	Report->SetBoolField(TEXT("success"), true); Report->SetBoolField(TEXT("saved"), false);
	Report->SetBoolField(TEXT("art_accepted"), false); Report->SetBoolField(TEXT("frame_time_measured"), false);
	Report->SetStringField(TEXT("timestamp_utc"), FDateTime::UtcNow().ToIso8601());
	Report->SetStringField(TEXT("engine_version"), FEngineVersion::Current().ToString());
	Report->SetStringField(TEXT("project_dir"), FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()));
	Report->SetStringField(TEXT("session_identity"), FMD5::HashAnsiString(*Job.Scope));
	Report->SetStringField(TEXT("collector_shader_platform"), Job.Platform);
	Report->SetStringField(TEXT("collector_material_quality"), Job.Quality);
	Report->SetStringField(TEXT("requested_shader_platform"), Job.RequestedPlatform);
	Report->SetStringField(TEXT("requested_material_quality"), Job.RequestedQuality);
	Report->SetBoolField(TEXT("shader_compilation_requested"), Job.CompileRequested);
	Report->SetNumberField(TEXT("shader_compile_submission_calls"), Job.CompileSubmissionCalls);
	TArray<TSharedPtr<FJsonObject>> Receipts;
	TArray<TSharedPtr<FJsonValue>> MaterialValues, Targets;
	for (const auto& Item : Job.Targets)
	{
		const auto Entry = MakeShared<FJsonObject>(); Entry->SetStringField(TEXT("asset_path"), Item.Path);
		Entry->SetStringField(TEXT("source_revision"), Item.Revision); Entry->SetBoolField(TEXT("baseline_dirty"), Item.Dirty);
		Targets.Add(MakeShared<FJsonValueObject>(Entry));
	}
	for (const FString& Material : Job.Materials)
	{
		TSharedPtr<FJsonObject> Receipt;
		if (!bPlatformAvailable) BudgetError(Receipt, TEXT("PLATFORM_OR_QUALITY_UNAVAILABLE"), TEXT("This collector only reports the current editor platform and quality; no substitute statistics were used."));
		else FVFXForgeMaterialInspection::GetCachedShaderStats(Material, Receipt);
		Receipt->SetStringField(TEXT("requested_asset_path"), Material);
		if (auto* Object = FindObject<UMaterialInterface>(nullptr, *Material))
			if (auto* Native = Resource(*Object)) Receipt->SetStringField(TEXT("resource_material_quality"), QualityName(Native->GetQualityLevel()));
		Receipts.Add(Receipt); MaterialValues.Add(MakeShared<FJsonValueObject>(Receipt));
	}
	const auto Metrics = VFXForgeVfxBudget::AggregateMaterials(Receipts);
	const auto Niagara = VFXForgeVfxBudget::AggregateNiagara(Job.Inventory, Job.Simulation);
	for (const auto& Pair : Niagara->Values) Metrics->SetField(FString(*Pair.Key), Pair.Value);
	for (const auto& Pair : Metrics->Values) if (Pair.Value->Type == EJson::Object)
		Pair.Value->AsObject()->SetStringField(TEXT("provenance"), (FString(*Pair.Key).Contains(TEXT("particle")) || FString(*Pair.Key) == TEXT("sampling_interval"))
			? TEXT("VFXForgeNiagaraSimulationAudit owned preview receipt") : FString(*Pair.Key).Contains(TEXT("renderer"))
			? TEXT("VFXForgeNiagaraInspection authored inventory") : FString(*Pair.Key).Contains(TEXT("frame_time"))
			? TEXT("Independent profiling receipt unavailable; no timing inferred") : TEXT("FVFXForgeMaterialInspection cached statistics or explicitly unavailable"));
	Report->SetObjectField(TEXT("metrics"), Metrics); Report->SetArrayField(TEXT("assets"), Targets);
	Report->SetArrayField(TEXT("material_receipts"), MaterialValues);
	if (Job.Inventory.IsValid()) Report->SetObjectField(TEXT("niagara_inventory"), Job.Inventory);
	if (Job.Simulation.IsValid()) Report->SetObjectField(TEXT("simulation_receipt"), Job.Simulation);
	TSharedPtr<FJsonObject> Checks;
	VFXForgeVfxBudget::EvaluateThresholds(Metrics, Job.Thresholds.IsValid() ? Job.Thresholds : MakeShared<FJsonObject>(), Checks);
	Report->SetObjectField(TEXT("threshold_evaluation"), Checks);
	TArray<TSharedPtr<FJsonValue>> Limits = {
		MakeShared<FJsonValueString>(TEXT("Authored renderer material assignments, not runtime material binding resolution.")),
		MakeShared<FJsonValueString>(TEXT("Texture sizing uses the native collector's authored all-quality/all-feature used-texture inventory; not total VRAM.")),
		MakeShared<FJsonValueString>(TEXT("No independent CPU/GPU profiling receipt supplied; frame timings are unavailable.")) };
	if (Limitation) Limits.Add(MakeShared<FJsonValueString>(Limitation));
	if (Job.CompileRequested && !Job.QueueCompile) Limits.Add(MakeShared<FJsonValueString>(TEXT("Compilation was requested but this platform/quality or asynchronous compiler is unavailable; no submission was made.")));
	Report->SetArrayField(TEXT("limitations"), Limits);
	return Report;
}
void Receipt(const FBudgetJob& Job, TSharedPtr<FJsonObject>& Result)
{
	Result = MakeShared<FJsonObject>(); Result->SetBoolField(TEXT("success"), Job.State != TEXT("failed"));
	Result->SetStringField(TEXT("job_id"), Job.Id); Result->SetStringField(TEXT("state"), Job.State);
	Result->SetBoolField(TEXT("saved"), false); Result->SetNumberField(TEXT("expires_after_seconds"), FMath::Max(0.0, Job.Expires - FPlatformTime::Seconds()));
	if (!Job.Error.IsEmpty()) Result->SetStringField(TEXT("error_code"), Job.Error);
	if (Job.Report.IsValid()) Result->SetObjectField(TEXT("report"), Job.Report);
}
void Fail(FBudgetJob& Job, const TCHAR* Code)
{
	Job.State = TEXT("failed"); Job.Error = Code; CancelOwnedSimulation(Job);
	Job.Report = MakeShared<FJsonObject>(); Job.Report->SetBoolField(TEXT("success"), false);
	Job.Report->SetBoolField(TEXT("saved"), false); Job.Report->SetStringField(TEXT("error_code"), Code);
	Job.Report->SetStringField(TEXT("timestamp_utc"), FDateTime::UtcNow().ToIso8601());
}
bool Tick(float)
{
	if (!IsInGameThread() || InsideTicker) return true;
	InsideTicker = true;
	Expire();
	TArray<TSharedPtr<FBudgetJob>> Ordered;
	for (const auto& Pair : Jobs) if (Pair.Value->State != TEXT("complete") && Pair.Value->State != TEXT("failed")) Ordered.Add(Pair.Value);
	Ordered.Sort([](const auto& A, const auto& B) { return A->Created < B->Created; });
	if (!Ordered.IsEmpty() && !ShutdownRequested)
	{
		auto& Job = *Ordered[0];
		if (!Unchanged(Job)) Fail(Job, TEXT("BUDGET_SOURCE_OR_CONTEXT_CHANGED"));
		else if (FPlatformTime::Seconds() - Job.Created > WorkDeadlineSeconds) Fail(Job, TEXT("BUDGET_WORK_DEADLINE"));
		else
		{
			bool bReady = true;
			if (Job.QueueCompile)
			{
				if (!GShaderCompilingManager || !GShaderCompilingManager->AllowAsynchronousShaderCompiling()) Fail(Job, TEXT("ASYNC_SHADER_COMPILER_UNAVAILABLE"));
				for (const FString& PathValue : Job.Materials)
				{
					if (Job.State == TEXT("failed")) break;
					auto* Material = FindObject<UMaterialInterface>(nullptr, *PathValue);
					auto* Native = Material ? Resource(*Material) : nullptr;
					if (!Native) continue; // Report an unavailable resource, never fabricate one.
					if (!Job.CompileSubmitted && !Native->IsGameThreadShaderMapComplete())
					{ Native->SubmitCompileJobs_GameThread(EShaderCompileJobPriority::Normal); ++Job.CompileSubmissionCalls; }
					if (!Native->IsCompilationFinished()) bReady = false;
					if (!Native->GetCompileErrors().IsEmpty())
					{
						Fail(Job, TEXT("BUDGET_SHADER_COMPILE_FAILED"));
						Job.Report->SetStringField(TEXT("material_path"), PathValue);
						TArray<TSharedPtr<FJsonValue>> Errors;
						for (const FString& Error : Native->GetCompileErrors()) Errors.Add(MakeShared<FJsonValueString>(Error));
						Job.Report->SetArrayField(TEXT("native_shader_compile_errors"), Errors);
					}
				}
				Job.CompileSubmitted = true;
			}
			if (Job.State != TEXT("failed") && bReady && Job.Sampling.IsValid())
			{
				if (Job.SimulationId.IsEmpty())
				{
					TSharedPtr<FJsonObject> NativeReceipt;
					if (VFXForgeNiagaraSimulationAudit::Begin(Job.Sampling, NativeReceipt)) Job.SimulationId = NativeReceipt->GetStringField(TEXT("job_id"));
					else
					{
						const FString Code = NativeReceipt->GetStringField(TEXT("error_code"));
						if (Code != TEXT("AUDIT_JOB_BUSY")) Fail(Job, *Code);
					}
					bReady = false;
				}
				else
				{
					const auto Args = MakeShared<FJsonObject>(); Args->SetStringField(TEXT("job_id"), Job.SimulationId);
					TSharedPtr<FJsonObject> NativeReceipt;
					if (!VFXForgeNiagaraSimulationAudit::Poll(Args, NativeReceipt)) Fail(Job, TEXT("BUDGET_SIMULATION_JOB_LOST"));
					else if (NativeReceipt->GetStringField(TEXT("state")) == TEXT("finished"))
					{
						const TSharedPtr<FJsonObject>* NativeResult = nullptr;
						if (!NativeReceipt->TryGetObjectField(TEXT("result"), NativeResult)) Fail(Job, TEXT("BUDGET_SIMULATION_RECEIPT_MISSING"));
						else Job.Simulation = *NativeResult;
					}
					else if (NativeReceipt->GetStringField(TEXT("state")) == TEXT("failed"))
					{
						Fail(Job, TEXT("BUDGET_SIMULATION_FAILED"));
						Job.Report->SetObjectField(TEXT("native_simulation_receipt"), NativeReceipt.ToSharedRef());
					}
					else bReady = false;
				}
			}
			if (Job.State != TEXT("failed") && bReady)
			{
				if (!Unchanged(Job)) Fail(Job, TEXT("BUDGET_SOURCE_OR_CONTEXT_CHANGED"));
				else { Job.Report = Collect(Job, true); Job.State = TEXT("complete"); }
			}
			else if (Job.State != TEXT("failed")) Job.State = TEXT("pending");
		}
	}
	InsideTicker = false;
	if (ShutdownRequested) { VFXForgeVfxBudget::ShutdownJobs(); return false; }
	return true;
}
TSharedRef<FJsonObject> Property(const TCHAR* Type)
{
	const auto Object = MakeShared<FJsonObject>(); Object->SetStringField(TEXT("type"), Type); return Object;
}
}

bool VFXForgeVfxBudget::Audit(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result)
{
	if (!IsInGameThread()) return BudgetError(Result, TEXT("GAME_THREAD_REQUIRED"), TEXT("Budget collection requires the Unreal game thread."));
	const FString Scope = FVFXForgeMcpServer::GetCurrentRequestScope();
	if (Scope.IsEmpty()) return BudgetError(Result, TEXT("MCP_SESSION_REQUIRED"), TEXT("Use call_tool in an authenticated project session."));
	if (!Input.IsValid()) return BudgetError(Result, TEXT("INVALID_ARGUMENT"), TEXT("Arguments must be an object."));
	const TSet<FString> Allowed = { TEXT("material_paths"), TEXT("niagara_system_path"), TEXT("shader_platform"), TEXT("material_quality"), TEXT("compile_shaders"), TEXT("sampling"), TEXT("thresholds") };
	for (const auto& Pair : Input->Values) if (!Allowed.Contains(FString(*Pair.Key))) return BudgetError(Result, TEXT("INVALID_ARGUMENT"), TEXT("Unexpected budget argument."));
	auto Job = MakeShared<FBudgetJob>(); Job->Scope = Scope; Job->Platform = CurrentPlatform(); Job->Quality = CurrentQuality();
	Job->Created = FPlatformTime::Seconds(); Job->Expires = Job->Created + RetentionSeconds;
	FString RequestedPlatform = Job->Platform, RequestedQuality = Job->Quality;
	for (const TCHAR* Key : { TEXT("shader_platform"), TEXT("material_quality") }) if (Input->HasField(Key))
	{
		FString Value; if (!String(Input, Key, Value) || Value.Len() > 128) return BudgetError(Result, TEXT("INVALID_ARGUMENT"), TEXT("Platform and quality must be bounded strings."));
		if (Value != TEXT("current")) (FCString::Strcmp(Key, TEXT("shader_platform")) == 0 ? RequestedPlatform : RequestedQuality) = Value;
	}
	if (RequestedQuality != TEXT("Low") && RequestedQuality != TEXT("Medium") && RequestedQuality != TEXT("High") && RequestedQuality != TEXT("Epic") && RequestedQuality != TEXT("unavailable"))
		return BudgetError(Result, TEXT("INVALID_MATERIAL_QUALITY"), TEXT("Use current, Low, Medium, High or Epic."));
	if (RequestedPlatform != TEXT("unavailable") && FDataDrivenShaderPlatformInfo::GetShaderPlatformFromName(FName(*RequestedPlatform)) == SP_NumPlatforms)
		return BudgetError(Result, TEXT("INVALID_SHADER_PLATFORM"), TEXT("Use a registered native shader platform name or current."));
	const bool bPlatformAvailable = RequestedPlatform == Job->Platform && RequestedQuality == Job->Quality && Job->Platform != TEXT("unavailable") && Job->Quality != TEXT("unavailable");
	Job->RequestedPlatform = RequestedPlatform; Job->RequestedQuality = RequestedQuality;
	if (Input->HasField(TEXT("compile_shaders")) && (!Input->HasTypedField<EJson::Boolean>(TEXT("compile_shaders")) || !Input->TryGetBoolField(TEXT("compile_shaders"), Job->CompileRequested)))
		return BudgetError(Result, TEXT("INVALID_ARGUMENT"), TEXT("compile_shaders must be boolean."));
	if (Input->HasField(TEXT("material_paths")))
	{
		const TArray<TSharedPtr<FJsonValue>>* Paths = nullptr;
		if (!Input->TryGetArrayField(TEXT("material_paths"), Paths) || Paths->Num() > MaxMaterials) return BudgetError(Result, TEXT("BUDGET_MATERIAL_LIMIT"), TEXT("material_paths accepts at most 32 paths."));
		for (const auto& Value : *Paths)
		{
			FString Name;
			if (!Value.IsValid() || Value->Type != EJson::String || !Value->TryGetString(Name) || !Path(Name)) return BudgetError(Result, TEXT("INVALID_ASSET_PATH"), TEXT("Use exact /Game/ object paths."));
			Job->Materials.AddUnique(Name);
		}
	}
	if (Input->HasField(TEXT("niagara_system_path")))
	{
		FString SystemPath;
		if (!String(Input, TEXT("niagara_system_path"), SystemPath) || !Path(SystemPath)) return BudgetError(Result, TEXT("INVALID_ASSET_PATH"), TEXT("Use an exact /Game/ Niagara system object path."));
		auto* System = FindObject<UNiagaraSystem>(nullptr, *SystemPath);
		if (!System || System->GetPathName() != SystemPath) return BudgetError(Result, TEXT("BUDGET_SYSTEM_NOT_LOADED"), TEXT("Explicitly inspect/load the system before a budget query; default queries do not load or compile assets."));
		if (!Target(*Job, *System))
		{
			BudgetError(Result, TEXT("BUDGET_REVISION_UNAVAILABLE"), TEXT("System checkpoint exceeded the existing source snapshot limits."));
			FString Unused; TSharedPtr<FJsonObject> Diagnostics;
			VFXForgeNiagaraStackAudit::CaptureSourceRevision(*System, Unused, nullptr, &Diagnostics);
			if (Diagnostics.IsValid()) Result->SetObjectField(TEXT("revision_diagnostics"), Diagnostics);
			return false;
		}
		TSharedPtr<FJsonObject> Full;
		if (!FVFXForgeNiagaraInspection::Inspect(SystemPath, 64, 1, Full)) { Result = Full; return false; }
		Job->Inventory = MakeShared<FJsonObject>();
		for (const TCHAR* Key : { TEXT("success"), TEXT("asset_path"), TEXT("emitters_truncated") }) Job->Inventory->SetField(Key, Full->TryGetField(Key));
		TArray<TSharedPtr<FJsonValue>> Emitters;
		for (const auto& Value : Full->GetArrayField(TEXT("emitters")))
		{
			const auto Emitter = Value->AsObject(); const auto Compact = MakeShared<FJsonObject>();
			for (const TCHAR* Key : { TEXT("name"), TEXT("handle_id"), TEXT("enabled") }) Compact->SetField(Key, Emitter->TryGetField(Key));
			const TArray<TSharedPtr<FJsonValue>>* Renderers = nullptr;
			if (Emitter->TryGetArrayField(TEXT("renderers"), Renderers))
			{
				Compact->SetArrayField(TEXT("renderers"), *Renderers);
				if (Emitter->GetBoolField(TEXT("enabled"))) for (const auto& Renderer : *Renderers)
				{
					const auto Entry = Renderer->AsObject();
					if (!Entry->GetBoolField(TEXT("enabled"))) continue;
					const TArray<TSharedPtr<FJsonValue>>* Materials = nullptr;
					if (Entry->TryGetArrayField(TEXT("resolved_materials"), Materials)) for (const auto& Material : *Materials)
						if (!Material->AsString().IsEmpty()) Job->Materials.AddUnique(Material->AsString());
				}
			}
			Emitters.Add(MakeShared<FJsonValueObject>(Compact));
		}
		Job->Inventory->SetArrayField(TEXT("emitters"), Emitters);
		if (Job->Materials.Num() > MaxMaterials) return BudgetError(Result, TEXT("BUDGET_MATERIAL_LIMIT"), TEXT("Combined explicit and renderer material inventory exceeds 32 unique paths."));
		if (Input->HasField(TEXT("sampling")))
		{
			const TSharedPtr<FJsonObject>* Sampling = nullptr;
			if (!Input->TryGetObjectField(TEXT("sampling"), Sampling)) return BudgetError(Result, TEXT("INVALID_ARGUMENT"), TEXT("sampling must be an object."));
			Job->Sampling = MakeShared<FJsonObject>();
			for (const auto& Pair : (*Sampling)->Values)
			{
				const FString Key(*Pair.Key);
				if (Key != TEXT("emitter_name") && Key != TEXT("expected_emitter_handle_id") && Key != TEXT("sample_steps")) return BudgetError(Result, TEXT("INVALID_ARGUMENT"), TEXT("Unexpected sampling field."));
				Job->Sampling->SetField(Key, Pair.Value);
			}
			FString Name, Id; FGuid Parsed;
			if (!String(Job->Sampling, TEXT("emitter_name"), Name) || !String(Job->Sampling, TEXT("expected_emitter_handle_id"), Id) || !FGuid::Parse(Id, Parsed) || !Parsed.IsValid())
				return BudgetError(Result, TEXT("INVALID_SAMPLING_IDENTITY"), TEXT("Supply emitter_name and a verified emitter handle GUID."));
			Job->Sampling->SetStringField(TEXT("asset_path"), SystemPath);
			if (Job->Sampling->HasField(TEXT("sample_steps")))
			{
				const TArray<TSharedPtr<FJsonValue>>* Steps = nullptr;
				if (!Job->Sampling->TryGetArrayField(TEXT("sample_steps"), Steps) || Steps->IsEmpty() || Steps->Num() > 3)
					return BudgetError(Result, TEXT("INVALID_SAMPLE_STEPS"), TEXT("Use one to three strictly increasing integer steps in [0,30]."));
				double Previous = -1;
				for (const auto& Step : *Steps)
				{
					double Number = 0;
					if (!Step.IsValid() || Step->Type != EJson::Number || !Step->TryGetNumber(Number) || !FMath::IsFinite(Number)
						|| Number != FMath::FloorToDouble(Number) || Number < 0 || Number > 30 || Number <= Previous)
						return BudgetError(Result, TEXT("INVALID_SAMPLE_STEPS"), TEXT("Use one to three strictly increasing integer steps in [0,30]."));
					Previous = Number;
				}
			}
			if (!bPlatformAvailable) return BudgetError(Result, TEXT("SAMPLING_PLATFORM_UNAVAILABLE"), TEXT("Preview sampling only supports the current editor context; no platform substitution is allowed."));
		}
	}
	else if (Input->HasField(TEXT("sampling"))) return BudgetError(Result, TEXT("INVALID_ARGUMENT"), TEXT("sampling requires niagara_system_path."));
	if (Job->Materials.IsEmpty() && !Job->Inventory.IsValid()) return BudgetError(Result, TEXT("INVALID_ARGUMENT"), TEXT("Provide material_paths or niagara_system_path."));
	for (const FString& Name : Job->Materials)
	{
		if (auto* Material = FindObject<UMaterialInterface>(nullptr, *Name))
		{
			if (Material->GetPathName() != Name || !Target(*Job, *Material)) return BudgetError(Result, TEXT("BUDGET_REVISION_UNAVAILABLE"), TEXT("Material checkpoint is unavailable, ambiguous or exceeds bounded source limits."));
		}
		else { FTarget Missing; Missing.Path = Name; Missing.Absent = true; Missing.Revision = TEXT("not_loaded"); Job->Targets.Add(MoveTemp(Missing)); }
	}
	if (Input->HasField(TEXT("thresholds")))
	{
		const TSharedPtr<FJsonObject>* Thresholds = nullptr;
		if (!Input->TryGetObjectField(TEXT("thresholds"), Thresholds)) return BudgetError(Result, TEXT("INVALID_BUDGET_THRESHOLDS"), TEXT("thresholds must be an object."));
		Job->Thresholds = *Thresholds;
		const auto Shape = AggregateMaterials({}); const auto NiagaraShape = AggregateNiagara(nullptr, nullptr);
		for (const auto& Pair : NiagaraShape->Values) if (FString(*Pair.Key) != TEXT("sampling_interval")) Shape->SetField(FString(*Pair.Key), Pair.Value);
		if (!EvaluateThresholds(Shape, Job->Thresholds, Result)) return false;
	}
	const bool bCompilerAvailable = GShaderCompilingManager && GShaderCompilingManager->AllowAsynchronousShaderCompiling();
	const bool bQueueCompile = Job->CompileRequested && bPlatformAvailable && bCompilerAvailable;
	Job->QueueCompile = bQueueCompile;
	if (bQueueCompile || Job->Sampling.IsValid())
	{
		Expire(); if (Jobs.Num() >= MaxJobs) return BudgetError(Result, TEXT("BUDGET_QUEUE_FULL"), TEXT("At most eight process-local jobs are retained for ten minutes."));
		Job->Id = FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphens); Jobs.Add(Job->Id, Job);
		if (!Ticker.IsValid()) Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&Tick), 1.0f);
		if (!ExitHook.IsValid()) ExitHook = FCoreDelegates::OnEnginePreExit.AddStatic(&ShutdownJobs);
		Receipt(*Job, Result);
	}
	else
	{
		Job->Report = Collect(*Job, bPlatformAvailable, Job->CompileRequested && !bCompilerAvailable ? TEXT("Asynchronous shader compiler unavailable; compilation was not started.") : nullptr);
		if (!Unchanged(*Job)) return BudgetError(Result, TEXT("BUDGET_SOURCE_OR_CONTEXT_CHANGED"), TEXT("An authored target or editor context changed during collection; the report cannot be certified."));
		Job->State = TEXT("complete"); Receipt(*Job, Result); Result->RemoveField(TEXT("job_id"));
	}
	if (Job->Report.IsValid())
	{
		Job->Report->SetStringField(TEXT("requested_shader_platform"), RequestedPlatform);
		Job->Report->SetStringField(TEXT("requested_material_quality"), RequestedQuality);
	}
	return true;
}

bool VFXForgeVfxBudget::Poll(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result)
{
	if (!IsInGameThread()) return BudgetError(Result, TEXT("GAME_THREAD_REQUIRED"), TEXT("Budget polling requires the game thread."));
	FString Id;
	if (!Input.IsValid() || Input->Values.Num() != 1 || !String(Input, TEXT("job_id"), Id)) return BudgetError(Result, TEXT("INVALID_ARGUMENT"), TEXT("Provide only job_id."));
	const auto* Found = Jobs.Find(Id);
	if (!Found) return BudgetError(Result, TEXT("BUDGET_JOB_NOT_FOUND"), TEXT("The job does not exist in this server process or was evicted after expiry/shutdown."));
	auto& Job = **Found;
	const FString Scope = FVFXForgeMcpServer::GetCurrentRequestScope();
	if (Scope.IsEmpty() || Scope != Job.Scope) return BudgetError(Result, TEXT("BUDGET_SESSION_MISMATCH"), TEXT("The job belongs to another authenticated server/session."));
	if (FPlatformTime::Seconds() >= Job.Expires) { CancelOwnedSimulation(Job); Jobs.Remove(Id); return BudgetError(Result, TEXT("BUDGET_JOB_EXPIRED"), TEXT("The ten-minute receipt lifetime has expired.")); }
	if (!Unchanged(Job)) Fail(Job, TEXT("BUDGET_SOURCE_OR_CONTEXT_CHANGED"));
	Receipt(Job, Result); return Job.State != TEXT("failed");
}
void VFXForgeVfxBudget::ShutdownJobs()
{
	if (InsideTicker) { ShutdownRequested = true; return; }
	if (Ticker.IsValid()) { FTSTicker::GetCoreTicker().RemoveTicker(Ticker); Ticker.Reset(); }
	for (const auto& Pair : Jobs) CancelOwnedSimulation(*Pair.Value);
	Jobs.Empty(); ShutdownRequested = false;
	if (ExitHook.IsValid()) { FCoreDelegates::OnEnginePreExit.Remove(ExitHook); ExitHook.Reset(); }
}

void VFXForgeVfxBudget::Register(FVFXForgeToolRegistry& Registry)
{
	FVFXForgeToolDefinition Tool; Tool.ToolsetName = TEXT("VFXReview"); Tool.Name = TEXT("audit_vfx_budget");
	Tool.Description = TEXT("Aggregate existing material/renderer/preview collectors in an authenticated session. Default: loaded assets and finished cached editor shaders only; no load, compile or save. Optional explicit shader compilation/sampling queues a bounded job; poll_vfx_budget_audit retrieves it. Units and unavailable metrics are explicit; no frame-time, draw-call, absolute particle-limit or art certification.");
	Tool.InputSchema = Property(TEXT("object")); Tool.InputSchema->SetBoolField(TEXT("additionalProperties"), false);
	const auto Properties = MakeShared<FJsonObject>();
	const auto Materials = Property(TEXT("array")); Materials->SetNumberField(TEXT("maxItems"), MaxMaterials); Materials->SetObjectField(TEXT("items"), Property(TEXT("string")));
	Properties->SetObjectField(TEXT("material_paths"), Materials);
	Properties->SetObjectField(TEXT("niagara_system_path"), Property(TEXT("string")));
	const auto Platform = Property(TEXT("string")); Platform->SetStringField(TEXT("default"), TEXT("current")); Properties->SetObjectField(TEXT("shader_platform"), Platform);
	const auto Quality = Property(TEXT("string"));
	TArray<TSharedPtr<FJsonValue>> Qualities;
	for (const TCHAR* Name : { TEXT("current"), TEXT("Low"), TEXT("Medium"), TEXT("High"), TEXT("Epic") }) Qualities.Add(MakeShared<FJsonValueString>(Name));
	Quality->SetArrayField(TEXT("enum"), Qualities); Properties->SetObjectField(TEXT("material_quality"), Quality);
	Quality->SetStringField(TEXT("default"), TEXT("current"));
	const auto Compile = Property(TEXT("boolean")); Compile->SetBoolField(TEXT("default"), false); Properties->SetObjectField(TEXT("compile_shaders"), Compile);
	const auto Sampling = Property(TEXT("object")), SampleProperties = MakeShared<FJsonObject>(); Sampling->SetBoolField(TEXT("additionalProperties"), false);
	SampleProperties->SetObjectField(TEXT("emitter_name"), Property(TEXT("string"))); SampleProperties->SetObjectField(TEXT("expected_emitter_handle_id"), Property(TEXT("string")));
	const auto Steps = Property(TEXT("array")), Step = Property(TEXT("integer")); Step->SetNumberField(TEXT("minimum"), 0); Step->SetNumberField(TEXT("maximum"), 30);
	Steps->SetNumberField(TEXT("minItems"), 1); Steps->SetNumberField(TEXT("maxItems"), 3); Steps->SetObjectField(TEXT("items"), Step); SampleProperties->SetObjectField(TEXT("sample_steps"), Steps);
	Sampling->SetObjectField(TEXT("properties"), SampleProperties); Sampling->SetArrayField(TEXT("required"), { MakeShared<FJsonValueString>(TEXT("emitter_name")), MakeShared<FJsonValueString>(TEXT("expected_emitter_handle_id")) });
	Properties->SetObjectField(TEXT("sampling"), Sampling);
	const auto Thresholds = Property(TEXT("object")), ThresholdProperties = MakeShared<FJsonObject>(); Thresholds->SetBoolField(TEXT("additionalProperties"), false);
	const auto Shape = AggregateMaterials({}), NiagaraShape = AggregateNiagara(nullptr, nullptr);
	for (const auto& Pair : NiagaraShape->Values) if (FString(*Pair.Key) != TEXT("sampling_interval")) Shape->SetField(FString(*Pair.Key), Pair.Value);
	for (const auto& Pair : Shape->Values)
	{
		const auto Limit = Property(TEXT("object")), LimitProperties = MakeShared<FJsonObject>(); Limit->SetBoolField(TEXT("additionalProperties"), false);
		const auto Unit = Property(TEXT("string")); Unit->SetArrayField(TEXT("enum"), { MakeShared<FJsonValueString>(Pair.Value->AsObject()->GetStringField(TEXT("unit"))) });
		const auto Max = Property(TEXT("number")); Max->SetNumberField(TEXT("minimum"), 0);
		LimitProperties->SetObjectField(TEXT("unit"), Unit); LimitProperties->SetObjectField(TEXT("max"), Max); Limit->SetObjectField(TEXT("properties"), LimitProperties);
		Limit->SetArrayField(TEXT("required"), { MakeShared<FJsonValueString>(TEXT("unit")), MakeShared<FJsonValueString>(TEXT("max")) }); ThresholdProperties->SetObjectField(FString(*Pair.Key), Limit);
	}
	Thresholds->SetObjectField(TEXT("properties"), ThresholdProperties); Properties->SetObjectField(TEXT("thresholds"), Thresholds);
	Tool.InputSchema->SetObjectField(TEXT("properties"), Properties); Tool.Execute.BindStatic(&Audit);
	FString Message; if (!Registry.RegisterTool(Tool, Message)) UE_LOG(LogTemp, Error, TEXT("Budget registration: %s"), *Message);
	FVFXForgeToolDefinition Query; Query.ToolsetName = Tool.ToolsetName; Query.Name = TEXT("poll_vfx_budget_audit");
	Query.Description = TEXT("Read an owned ten-minute budget job; stale source/context, foreign sessions and expired tokens refuse. Poll never initiates shader compilation or preview ticks. Check state and each metric availability/threshold status; a found token is not performance acceptance.");
	Query.InputSchema = Property(TEXT("object")); Query.InputSchema->SetBoolField(TEXT("additionalProperties"), false);
	const auto QueryProps = MakeShared<FJsonObject>(); QueryProps->SetObjectField(TEXT("job_id"), Property(TEXT("string")));
	Query.InputSchema->SetObjectField(TEXT("properties"), QueryProps); Query.InputSchema->SetArrayField(TEXT("required"), { MakeShared<FJsonValueString>(TEXT("job_id")) }); Query.Execute.BindStatic(&Poll);
	if (!Registry.RegisterTool(Query, Message)) UE_LOG(LogTemp, Error, TEXT("Budget poll registration: %s"), *Message);
}
#if WITH_DEV_AUTOMATION_TESTS
void VFXForgeVfxBudget::ExpireJobForTest(const FString& Id) { if (auto* Job = Jobs.Find(Id)) (*Job)->Expires = 0; }
void VFXForgeVfxBudget::ExhaustDeadlineForTest(const FString& Id) { if (auto* Job = Jobs.Find(Id)) (*Job)->Created = FPlatformTime::Seconds() - WorkDeadlineSeconds - 1; }
void VFXForgeVfxBudget::RunJobsForTest() { Tick(0); }
#endif
