#include "VFXForgeNiagaraBaker.h"
#include "VFXForgeToolRegistry.h"
#include "NiagaraSystem.h"
#include "NiagaraBakerSettings.h"
#include "NiagaraBakerOutputTexture2D.h"
#include "JsonObjectConverter.h"
#include "UObject/UnrealType.h"
#include "UObject/Package.h"

namespace VFXForgeNiagaraBaker
{
static bool Fail(TSharedPtr<FJsonObject>& Out, const TCHAR* Code, const FString& Message)
{
	Out = MakeShared<FJsonObject>(); Out->SetBoolField(TEXT("success"), false);
	Out->SetStringField(TEXT("error_code"), Code); Out->SetStringField(TEXT("error_message"), Message); return false;
}

TSharedRef<FJsonObject> Timing(const UNiagaraBakerSettings& S)
{
	auto Out = MakeShared<FJsonObject>();
	const int64 Count = int64(S.FramesPerDimension.X) * S.FramesPerDimension.Y;
	const bool Valid = S.FramesPerDimension.X > 0 && S.FramesPerDimension.Y > 0 && Count <= 4096
		&& FMath::IsFinite(S.StartSeconds) && FMath::IsFinite(S.DurationSeconds) && S.StartSeconds >= 0 && S.DurationSeconds > 0 && S.FramesPerSecond > 0;
	Out->SetBoolField(TEXT("valid"), Valid); if (!Valid) return Out;
	Out->SetNumberField(TEXT("atlas_frames"), Count);
	Out->SetNumberField(TEXT("simulation_seek_delta"), S.GetSeekDelta());
	Out->SetNumberField(TEXT("duration_times_simulation_fps"), double(S.DurationSeconds) * S.FramesPerSecond);
	Out->SetNumberField(TEXT("atlas_frame_delta"), double(S.DurationSeconds) / Count);
	Out->SetStringField(TEXT("capture_formula"), TEXT("absolute_age[i] = StartSeconds + float(i) * (DurationSeconds / float(FramesX * FramesY)); i=0..N-1. Endpoint excluded."));
	Out->SetStringField(TEXT("playback_formula"), TEXT("native GetOutputFrameIndices: q=relative_time/duration; loop frac(q), otherwise min(q,0.9999); A=floor(q*N), B=next/clamp, interp=frac(q*N). No equality between atlas frames and simulation ticks."));
	TArray<TSharedPtr<FJsonValue>> Frames;
	for (int32 I = 0; I < Count; ++I)
	{
		auto Frame = MakeShared<FJsonObject>(); Frame->SetNumberField(TEXT("frame_index"), I);
		const float Age = S.StartSeconds + float(I) * (S.DurationSeconds / float(Count));
		Frame->SetNumberField(TEXT("requested_absolute_age"), Age);
		Frame->SetNumberField(TEXT("column"), I % S.FramesPerDimension.X); Frame->SetNumberField(TEXT("row"), I / S.FramesPerDimension.X);
		Frames.Add(MakeShared<FJsonValueObject>(Frame));
	}
	Out->SetArrayField(TEXT("frames"), Frames);
	Out->SetStringField(TEXT("time_scope"), TEXT("Native requested ages, float arithmetic. DesiredAge uses GetSeekDelta; GPU execution/display timing is not certified by these requested ages."));
	return Out;
}

bool ReadSettings(UNiagaraSystem& System, TSharedPtr<FJsonObject>& Out)
{
	if (!IsInGameThread()) return Fail(Out, TEXT("GAME_THREAD_REQUIRED"), TEXT("Baker reader requires game thread."));
	// GetBakerSettings lazily creates data. Read the native reflected property instead: no manufacture on read.
	const auto* Property = FindFProperty<FObjectPropertyBase>(System.GetClass(), TEXT("BakerSettings"));
	const auto* S = Property ? Cast<UNiagaraBakerSettings>(Property->GetObjectPropertyValue_InContainer(&System)) : nullptr;
	if (!S) return Fail(Out, TEXT("BAKER_SETTINGS_ABSENT"), TEXT("No authored BakerSettings exists. Reader does not create one."));
	Out = MakeShared<FJsonObject>(); Out->SetBoolField(TEXT("success"), true); Out->SetStringField(TEXT("asset_path"), System.GetPathName());
	Out->SetNumberField(TEXT("start_seconds"), S->StartSeconds); Out->SetNumberField(TEXT("duration_seconds"), S->DurationSeconds);
	Out->SetNumberField(TEXT("simulation_fps"), S->FramesPerSecond); Out->SetBoolField(TEXT("lock_to_simulation_frame_rate"), S->bLockToSimulationFrameRate);
	Out->SetBoolField(TEXT("preview_looping"), S->bPreviewLooping); Out->SetBoolField(TEXT("render_component_only"), S->bRenderComponentOnly);
	Out->SetBoolField(TEXT("preview_looped_output"), S->bPreviewLoopedOutput); Out->SetStringField(TEXT("quality"), S->BakeQualityLevel.ToString());
	Out->SetNumberField(TEXT("frames_x"), S->FramesPerDimension.X); Out->SetNumberField(TEXT("frames_y"), S->FramesPerDimension.Y);
	Out->SetNumberField(TEXT("current_camera_index"), S->CurrentCameraIndex);
	TArray<TSharedPtr<FJsonValue>> Cameras;
	for (int32 I = 0; I < S->CameraSettings.Num(); ++I)
	{
		auto Camera = MakeShared<FJsonObject>();
		FJsonObjectConverter::UStructToJsonObject(FNiagaraBakerCameraSettings::StaticStruct(), &S->CameraSettings[I], Camera, 0, 0);
		Camera->SetNumberField(TEXT("index"), I); Camera->SetStringField(TEXT("mode"), StaticEnum<ENiagaraBakerViewMode>()->GetNameStringByValue(int64(S->CameraSettings[I].ViewMode)));
		Cameras.Add(MakeShared<FJsonValueObject>(Camera));
	}
	Out->SetArrayField(TEXT("cameras"), Cameras);
	const bool CameraValid = S->CameraSettings.IsValidIndex(S->CurrentCameraIndex);
	Out->SetBoolField(TEXT("current_camera_valid"), CameraValid);
	if (CameraValid)
	{
		auto Position = MakeShared<FJsonObject>(); const auto V = S->GetCameraLocation();
		Position->SetNumberField(TEXT("x"), V.X); Position->SetNumberField(TEXT("y"), V.Y); Position->SetNumberField(TEXT("z"), V.Z);
		Out->SetObjectField(TEXT("resolved_camera_location"), Position);
		Out->SetStringField(TEXT("resolved_camera_rotation"), S->GetCameraRotation().ToString());
	}
	TArray<TSharedPtr<FJsonValue>> Outputs;
	for (int32 I = 0; I < S->Outputs.Num(); ++I)
	{
		const UNiagaraBakerOutput* Output = S->Outputs[I].Get(); auto Row = MakeShared<FJsonObject>(); Row->SetNumberField(TEXT("index"), I);
		if (Output)
		{
			Row->SetStringField(TEXT("class_path"), Output->GetClass()->GetPathName());
			Row->SetStringField(TEXT("output_name"), Output->OutputName);
			auto Properties = MakeShared<FJsonObject>(); FJsonObjectConverter::UStructToJsonObject(Output->GetClass(), Output, Properties, 0, CPF_Transient | CPF_Deprecated);
			Row->SetObjectField(TEXT("properties"), Properties);
			if (const auto* Texture = Cast<UNiagaraBakerOutputTexture2D>(Output))
			{
				Row->SetStringField(TEXT("source_binding"), Texture->SourceBinding.SourceName.ToString());
				Row->SetNumberField(TEXT("frame_width"), Texture->FrameSize.X); Row->SetNumberField(TEXT("frame_height"), Texture->FrameSize.Y);
				Row->SetNumberField(TEXT("atlas_width"), Texture->AtlasTextureSize.X); Row->SetNumberField(TEXT("atlas_height"), Texture->AtlasTextureSize.Y);
				Row->SetNumberField(TEXT("sequence_frame_width"), Texture->SequenceFrameSize.X); Row->SetNumberField(TEXT("sequence_frame_height"), Texture->SequenceFrameSize.Y);
				Row->SetBoolField(TEXT("generate_atlas"), Texture->bGenerateAtlas); Row->SetBoolField(TEXT("generate_frames"), Texture->bGenerateFrames); Row->SetBoolField(TEXT("export_frames"), Texture->bExportFrames);
				Row->SetStringField(TEXT("atlas_asset_path_format"), Texture->AtlasAssetPathFormat); Row->SetStringField(TEXT("frames_asset_path_format"), Texture->FramesAssetPathFormat); Row->SetStringField(TEXT("frames_export_path_format"), Texture->FramesExportPathFormat);
			}
		}
		else Row->SetBoolField(TEXT("null_output"), true);
		Outputs.Add(MakeShared<FJsonValueObject>(Row));
	}
	Out->SetArrayField(TEXT("outputs"), Outputs); Out->SetObjectField(TEXT("timing"), Timing(*S));
	Out->SetBoolField(TEXT("modified"), false); Out->SetBoolField(TEXT("package_dirty"), System.GetOutermost()->IsDirty()); return true;
}

void Register(FVFXForgeToolRegistry& Registry)
{
	RegisterFluids(Registry);
	FVFXForgeToolDefinition D; D.ToolsetName = TEXT("Niagara"); D.Name = TEXT("get_niagara_baker_settings");
	D.Description = TEXT("Read authored native BakerSettings without creating/compiling/saving: full camera bookmarks, output fields and source-backed atlas versus simulation timing. No bake is performed.");
	D.InputSchema = MakeShared<FJsonObject>(); D.InputSchema->SetStringField(TEXT("type"), TEXT("object")); D.InputSchema->SetBoolField(TEXT("additionalProperties"), false);
	auto Props = MakeShared<FJsonObject>(); auto Path = MakeShared<FJsonObject>(); Path->SetStringField(TEXT("type"), TEXT("string")); Props->SetObjectField(TEXT("asset_path"), Path);
	D.InputSchema->SetObjectField(TEXT("properties"), Props); D.InputSchema->SetArrayField(TEXT("required"), { MakeShared<FJsonValueString>(TEXT("asset_path")) });
	D.Execute = FVFXForgeToolExecute::CreateLambda([](const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out)
	{
		if (!IsInGameThread()) return Fail(Out, TEXT("GAME_THREAD_REQUIRED"), TEXT("Game thread required."));
		FString Path; if (!In || !In->TryGetStringField(TEXT("asset_path"), Path) || !Path.StartsWith(TEXT("/"))) return Fail(Out, TEXT("INVALID_ARGUMENT"), TEXT("Asset path required."));
		auto* System = LoadObject<UNiagaraSystem>(nullptr, *Path); if (!System) return Fail(Out, TEXT("ASSET_NOT_FOUND"), Path);
		return ReadSettings(*System, Out);
	});
	FString Error; Registry.RegisterTool(D, Error);
	FVFXForgeToolDefinition B; B.ToolsetName=TEXT("Niagara"); B.Name=TEXT("begin_niagara_small_bake");
	B.Description=TEXT("Create-only small native Baker-settings adapter: explicit Texture2D output, <=64 frames of 16..128 pixels. Supports SceneColorHDR or EmitterDI only; existing atlas/files refused; source is duplicated in memory. Asynchronous, poll job_id. Does not call private engine RenderBaker.");
	B.InputSchema=MakeShared<FJsonObject>(); B.InputSchema->SetStringField(TEXT("type"),TEXT("object")); B.InputSchema->SetBoolField(TEXT("additionalProperties"),false);
	auto BP=MakeShared<FJsonObject>(); TArray<TSharedPtr<FJsonValue>> Required;
	for(const TCHAR* Key:{TEXT("asset_path"),TEXT("atlas_asset_path"),TEXT("effect_name"),TEXT("bake_name"),TEXT("frame_size"),TEXT("output_index")})
	{
		auto V=MakeShared<FJsonObject>(); V->SetStringField(TEXT("type"),FString(Key)==TEXT("frame_size")||FString(Key)==TEXT("output_index")?TEXT("integer"):TEXT("string")); BP->SetObjectField(Key,V); Required.Add(MakeShared<FJsonValueString>(Key));
	}
	for(const TCHAR* Key:{TEXT("fluid_bake_mode"),TEXT("fluid_emitter_name")}){auto V=MakeShared<FJsonObject>();V->SetStringField(TEXT("type"),TEXT("string"));BP->SetObjectField(Key,V);}
	auto Excluded=MakeShared<FJsonObject>();Excluded->SetStringField(TEXT("type"),TEXT("array"));Excluded->SetNumberField(TEXT("maxItems"),4);auto Item=MakeShared<FJsonObject>();Item->SetStringField(TEXT("type"),TEXT("string"));Excluded->SetObjectField(TEXT("items"),Item);BP->SetObjectField(TEXT("excluded_emitter_names"),Excluded);
	B.InputSchema->SetObjectField(TEXT("properties"),BP); B.InputSchema->SetArrayField(TEXT("required"),Required); B.Execute=FVFXForgeToolExecute::CreateStatic(&BeginSmallBake); Registry.RegisterTool(B,Error);
	FVFXForgeToolDefinition P; P.ToolsetName=TEXT("Niagara"); P.Name=TEXT("get_niagara_small_bake_job"); P.Description=TEXT("Read retained small bake job by job_id in this Editor process.");
	P.InputSchema=MakeShared<FJsonObject>(); P.InputSchema->SetStringField(TEXT("type"),TEXT("object")); P.InputSchema->SetBoolField(TEXT("additionalProperties"),false);
	auto PP=MakeShared<FJsonObject>(); auto ID=MakeShared<FJsonObject>(); ID->SetStringField(TEXT("type"),TEXT("string")); PP->SetObjectField(TEXT("job_id"),ID); P.InputSchema->SetObjectField(TEXT("properties"),PP); P.InputSchema->SetArrayField(TEXT("required"),{MakeShared<FJsonValueString>(TEXT("job_id"))}); P.Execute=FVFXForgeToolExecute::CreateStatic(&PollSmallBake); Registry.RegisterTool(P,Error);
}
}
