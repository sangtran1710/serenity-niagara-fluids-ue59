#include "VFXForgeVfxBudget.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

namespace
{
TSharedRef<FJsonObject> Metric(const bool bAvailable, const double Value, const TCHAR* Unit,
	const TCHAR* Classification, const TCHAR* Scope)
{
	const auto Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("availability"), bAvailable ? TEXT("available") : TEXT("unavailable"));
	Result->SetStringField(TEXT("classification"), bAvailable ? Classification : TEXT("unavailable"));
	Result->SetStringField(TEXT("unit"), Unit);
	Result->SetStringField(TEXT("scope"), Scope);
	Result->SetField(TEXT("value"), bAvailable ? StaticCastSharedRef<FJsonValue>(MakeShared<FJsonValueNumber>(Value))
		: StaticCastSharedRef<FJsonValue>(MakeShared<FJsonValueNull>()));
	if (!bAvailable) Result->SetStringField(TEXT("reason"), TEXT("One or more requested collector receipts are absent or incomplete."));
	return Result;
}

bool Nonnegative(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, double& Value)
{
	return Object.IsValid() && Object->HasTypedField<EJson::Number>(Field)
		&& Object->TryGetNumberField(Field, Value) && FMath::IsFinite(Value) && Value >= 0;
}
}

TSharedRef<FJsonObject> VFXForgeVfxBudget::AggregateMaterials(const TArray<TSharedPtr<FJsonObject>>& Receipts)
{
	const auto Metrics = MakeShared<FJsonObject>();
	TSet<FString> Materials;
	TMap<FString, double> TextureBytes;
	bool bPixelComplete = !Receipts.IsEmpty(), bVertexComplete = bPixelComplete;
	bool bSamplerComplete = bPixelComplete, bTextureComplete = bPixelComplete;
	double PixelMax = 0, VertexMax = 0, SamplerMax = 0;
	for (const auto& Receipt : Receipts)
	{
		bool bSuccess = false;
		FString Material;
		if (!Receipt.IsValid() || !Receipt->TryGetBoolField(TEXT("success"), bSuccess) || !bSuccess
			|| !Receipt->TryGetStringField(TEXT("asset_path"), Material) || Material.IsEmpty())
		{
			bPixelComplete = bVertexComplete = bSamplerComplete = bTextureComplete = false;
			continue;
		}
		if (Materials.Contains(Material)) continue;
		Materials.Add(Material);
		double Value = 0;
		if (Nonnegative(Receipt, TEXT("pixel_shader_instructions"), Value)) PixelMax = FMath::Max(PixelMax, Value);
		else bPixelComplete = false;
		if (Nonnegative(Receipt, TEXT("vertex_shader_instructions"), Value)) VertexMax = FMath::Max(VertexMax, Value);
		else bVertexComplete = false;
		if (Nonnegative(Receipt, TEXT("samplers"), Value)) SamplerMax = FMath::Max(SamplerMax, Value);
		else bSamplerComplete = false;
		const TArray<TSharedPtr<FJsonValue>>* Textures = nullptr;
		if (!Receipt->TryGetArrayField(TEXT("textures"), Textures)) { bTextureComplete = false; continue; }
		for (const auto& Texture : *Textures)
		{
			if (!Texture.IsValid() || Texture->Type != EJson::Object) { bTextureComplete = false; continue; }
			const auto Entry = Texture->AsObject();
			FString Path;
			double Bytes = 0;
			if (!Entry->TryGetStringField(TEXT("texture_path"), Path) || Path.IsEmpty()
				|| !Nonnegative(Entry, TEXT("resident_memory_bytes"), Bytes)) { bTextureComplete = false; continue; }
			if (const double* Previous = TextureBytes.Find(Path))
			{
				// Conflicting receipts cannot prove a single sampled resident size.
				if (*Previous != Bytes) bTextureComplete = false;
			}
			else TextureBytes.Add(Path, Bytes);
		}
	}
	double TotalBytes = 0;
	for (const auto& Pair : TextureBytes) TotalBytes += Pair.Value;
	if (!FMath::IsFinite(TotalBytes)) bTextureComplete = false;
	Metrics->SetObjectField(TEXT("pixel_shader_instructions_max"), Metric(bPixelComplete, PixelMax, TEXT("instructions"), TEXT("measured"), TEXT("Greatest representative count among requested materials; not summed workload or GPU time.")));
	Metrics->SetObjectField(TEXT("vertex_shader_instructions_max"), Metric(bVertexComplete, VertexMax, TEXT("instructions"), TEXT("measured"), TEXT("Greatest representative count among requested materials; not GPU time.")));
	Metrics->SetObjectField(TEXT("samplers_max"), Metric(bSamplerComplete, SamplerMax, TEXT("samplers"), TEXT("measured"), TEXT("Greatest native sampler usage among requested materials.")));
	Metrics->SetObjectField(TEXT("unique_texture_count"), Metric(bTextureComplete, TextureBytes.Num(), TEXT("textures"), TEXT("measured"), TEXT("Unique texture object paths reported by requested materials.")));
	Metrics->SetObjectField(TEXT("texture_resident_bytes"), Metric(bTextureComplete, TotalBytes, TEXT("bytes"), TEXT("estimated"), TEXT("Sum of CalcTextureMemorySizeEnum(TMC_ResidentMips), once per unique texture; not measured total VRAM.")));
	Metrics->SetObjectField(TEXT("cpu_frame_time"), Metric(false, 0, TEXT("milliseconds"), TEXT("measured"), TEXT("Requires independent compatible profiling evidence.")));
	Metrics->SetObjectField(TEXT("gpu_frame_time"), Metric(false, 0, TEXT("milliseconds"), TEXT("measured"), TEXT("Requires independent compatible profiling evidence.")));
	return Metrics;
}

TSharedRef<FJsonObject> VFXForgeVfxBudget::AggregateNiagara(const TSharedPtr<FJsonObject>& Inspection,
	const TSharedPtr<FJsonObject>& Simulation)
{
	const auto Result = MakeShared<FJsonObject>();
	bool bSuccess = false, bTruncated = true;
	const TArray<TSharedPtr<FJsonValue>>* Emitters = nullptr;
	const bool bInventoryAvailable = Inspection.IsValid() && Inspection->TryGetBoolField(TEXT("success"), bSuccess) && bSuccess
		&& Inspection->TryGetBoolField(TEXT("emitters_truncated"), bTruncated) && !bTruncated
		&& Inspection->TryGetArrayField(TEXT("emitters"), Emitters);
	bool bRenderersComplete = bInventoryAvailable;
	bool bIdentityComplete = bInventoryAvailable;
	int32 Enabled = 0;
	TSet<FString> EmitterIds;
	if (bInventoryAvailable) for (const auto& Entry : *Emitters)
	{
		if (!Entry.IsValid() || Entry->Type != EJson::Object) { bIdentityComplete = bRenderersComplete = false; continue; }
		const auto Emitter = Entry->AsObject();
		bool bEnabled = false;
		FString Id;
		FGuid ParsedId;
		if (!Emitter->TryGetBoolField(TEXT("enabled"), bEnabled) || !Emitter->TryGetStringField(TEXT("handle_id"), Id)
			|| !FGuid::Parse(Id, ParsedId) || !ParsedId.IsValid()) { bIdentityComplete = bRenderersComplete = false; continue; }
		Id = ParsedId.ToString(EGuidFormats::Digits);
		if (EmitterIds.Contains(Id)) { bIdentityComplete = bRenderersComplete = false; continue; }
		EmitterIds.Add(Id);
		if (!bEnabled) continue;
		const TArray<TSharedPtr<FJsonValue>>* Renderers = nullptr;
		if (!Emitter->TryGetArrayField(TEXT("renderers"), Renderers)) { bRenderersComplete = false; continue; }
		for (const auto& Renderer : *Renderers)
		{
			bool bRendererEnabled = false;
			if (!Renderer.IsValid() || Renderer->Type != EJson::Object
				|| !Renderer->AsObject()->TryGetBoolField(TEXT("enabled"), bRendererEnabled)) { bRenderersComplete = false; continue; }
			if (bRendererEnabled) ++Enabled;
		}
	}
	Result->SetObjectField(TEXT("enabled_renderer_count"), Metric(bRenderersComplete, Enabled, TEXT("renderers"), TEXT("measured"), TEXT("Authored enabled renderers in enabled emitters; structural inventory, not draw calls.")));
	bool bCaptured = false, bAligned = false, bSimulationSuccess = false;
	FString Asset, SimulationAsset, EmitterId;
	FGuid ParsedEmitterId;
	const TArray<TSharedPtr<FJsonValue>>* Samples = nullptr;
	bool bSamplesComplete = bIdentityComplete && Inspection->TryGetStringField(TEXT("asset_path"), Asset)
		&& Simulation.IsValid() && Simulation->TryGetBoolField(TEXT("success"), bSimulationSuccess) && bSimulationSuccess
		&& Simulation->TryGetStringField(TEXT("asset_path"), SimulationAsset) && Asset == SimulationAsset
		&& Simulation->TryGetStringField(TEXT("expected_emitter_handle_id"), EmitterId)
		&& FGuid::Parse(EmitterId, ParsedEmitterId) && ParsedEmitterId.IsValid()
		&& EmitterIds.Contains(ParsedEmitterId.ToString(EGuidFormats::Digits))
		&& Simulation->TryGetBoolField(TEXT("all_samples_captured"), bCaptured) && bCaptured
		&& Simulation->TryGetBoolField(TEXT("requested_ages_verified"), bAligned) && bAligned
		&& Simulation->TryGetArrayField(TEXT("samples"), Samples) && !Samples->IsEmpty();
	double MaxObserved = 0, FirstAge = 0, LastAge = 0;
	if (bSamplesComplete) for (int32 Index = 0; Index < Samples->Num(); ++Index)
	{
		const auto& Entry = (*Samples)[Index];
		if (!Entry.IsValid() || Entry->Type != EJson::Object) { bSamplesComplete = false; break; }
		const auto Sample = Entry->AsObject();
		const TSharedPtr<FJsonObject>* Population = nullptr;
		bool bFull = false;
		double Count = 0, Age = 0;
		if (!Sample->TryGetObjectField(TEXT("population_metrics"), Population)
			|| !(*Population)->TryGetBoolField(TEXT("full_population_measured"), bFull) || !bFull
			|| !Nonnegative(*Population, TEXT("population_count"), Count) || Count != FMath::FloorToDouble(Count)
			|| !Nonnegative(Sample, TEXT("actual_system_age"), Age) || (Index > 0 && Age <= LastAge))
		{ bSamplesComplete = false; break; }
		MaxObserved = FMath::Max(MaxObserved, Count);
		if (Index == 0) FirstAge = Age;
		LastAge = Age;
	}
	Result->SetObjectField(TEXT("observed_particle_count_max"), Metric(bSamplesComplete, MaxObserved, TEXT("particles"), TEXT("measured"), TEXT("Greatest observed sample for one emitter in private preview; not the system's absolute particle limit.")));
	if (bSamplesComplete)
	{
		const auto Interval = MakeShared<FJsonObject>();
		Interval->SetNumberField(TEXT("first_actual_age_seconds"), FirstAge);
		Interval->SetNumberField(TEXT("last_actual_age_seconds"), LastAge);
		Interval->SetNumberField(TEXT("sample_count"), Samples->Num());
		Interval->SetStringField(TEXT("emitter_handle_id"), EmitterId);
		FString Mode;
		if (Simulation->TryGetStringField(TEXT("sampling_mode"), Mode)) Interval->SetStringField(TEXT("sampling_mode"), Mode);
		Result->SetObjectField(TEXT("sampling_interval"), Interval);
	}
	else Result->SetField(TEXT("sampling_interval"), MakeShared<FJsonValueNull>());
	return Result;
}

bool VFXForgeVfxBudget::EvaluateThresholds(const TSharedPtr<FJsonObject>& Metrics,
	const TSharedPtr<FJsonObject>& Thresholds, TSharedPtr<FJsonObject>& Result)
{
	Result = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> Checks;
	if (!Metrics.IsValid() || !Thresholds.IsValid() || Thresholds->Values.Num() > 16)
	{
		Result->SetBoolField(TEXT("success"), false);
		Result->SetStringField(TEXT("error_code"), TEXT("INVALID_BUDGET_THRESHOLDS"));
		return false;
	}
	TArray<FString> Keys;
	for (const auto& Pair : Thresholds->Values) Keys.Add(FString(*Pair.Key));
	Keys.Sort();
	for (const FString& Key : Keys)
	{
		const auto Value = Thresholds->TryGetField(Key);
		const TSharedPtr<FJsonObject>* Source = nullptr;
		FString Unit, ExpectedUnit;
		double Limit = 0;
		if (!Value.IsValid() || Value->Type != EJson::Object || !Metrics->TryGetObjectField(Key, Source)
			|| !(*Source)->TryGetStringField(TEXT("unit"), ExpectedUnit))
		{
			Result->SetBoolField(TEXT("success"), false); Result->SetStringField(TEXT("error_code"), TEXT("INVALID_BUDGET_THRESHOLD_METRIC")); return false;
		}
		const auto Threshold = Value->AsObject();
		if (Threshold->Values.Num() != 2 || !Threshold->TryGetStringField(TEXT("unit"), Unit)
			|| Unit != ExpectedUnit || !Nonnegative(Threshold, TEXT("max"), Limit))
		{
			Result->SetBoolField(TEXT("success"), false); Result->SetStringField(TEXT("error_code"), TEXT("INVALID_BUDGET_THRESHOLD_UNIT_OR_LIMIT")); return false;
		}
		const auto Check = MakeShared<FJsonObject>();
		Check->SetStringField(TEXT("metric"), Key); Check->SetStringField(TEXT("unit"), Unit); Check->SetNumberField(TEXT("max"), Limit);
		FString Availability;
		double Observed = 0;
		const bool bAvailable = (*Source)->TryGetStringField(TEXT("availability"), Availability)
			&& Availability == TEXT("available") && Nonnegative(*Source, TEXT("value"), Observed);
		Check->SetStringField(TEXT("status"), !bAvailable ? TEXT("unknown") : (Observed > Limit ? TEXT("exceeded") : TEXT("within_limit")));
		Checks.Add(MakeShared<FJsonValueObject>(Check));
	}
	Result->SetBoolField(TEXT("success"), true); Result->SetArrayField(TEXT("checks"), Checks);
	return true;
}
