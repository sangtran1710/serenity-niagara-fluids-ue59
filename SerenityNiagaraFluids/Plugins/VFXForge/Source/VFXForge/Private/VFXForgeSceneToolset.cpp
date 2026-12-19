#include "VFXForgeSceneToolset.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "VFXForgeSceneOperations.h"
#include "VFXForgeToolRegistry.h"

namespace
{
constexpr TCHAR SceneToolsetName[] = TEXT("Scene");

TSharedRef<FJsonObject> SceneStringProp(const FString& Desc)
{
	TSharedRef<FJsonObject> P = MakeShared<FJsonObject>();
	P->SetStringField(TEXT("type"), TEXT("string"));
	P->SetStringField(TEXT("description"), Desc);
	return P;
}

TSharedRef<FJsonObject> SceneNumberProp(const FString& Desc)
{
	TSharedRef<FJsonObject> P = MakeShared<FJsonObject>();
	P->SetStringField(TEXT("type"), TEXT("number"));
	P->SetStringField(TEXT("description"), Desc);
	return P;
}

TSharedRef<FJsonObject> XYZSchema(const FString& Desc)
{
	TSharedRef<FJsonObject> S = MakeShared<FJsonObject>();
	S->SetStringField(TEXT("type"), TEXT("object"));
	S->SetBoolField(TEXT("additionalProperties"), false);
	TSharedRef<FJsonObject> Props = MakeShared<FJsonObject>();
	Props->SetObjectField(TEXT("x"), SceneNumberProp(TEXT("X axis.")));
	Props->SetObjectField(TEXT("y"), SceneNumberProp(TEXT("Y axis.")));
	Props->SetObjectField(TEXT("z"), SceneNumberProp(TEXT("Z axis.")));
	S->SetObjectField(TEXT("properties"), Props);
	S->SetStringField(TEXT("description"), Desc);
	return S;
}

TSharedRef<FJsonObject> SceneBoolProp(const FString& Desc)
{
	TSharedRef<FJsonObject> P = MakeShared<FJsonObject>();
	P->SetStringField(TEXT("type"), TEXT("boolean"));
	P->SetStringField(TEXT("description"), Desc);
	return P;
}

TSharedRef<FJsonObject> SceneStringArrayProp(const FString& Desc)
{
	TSharedRef<FJsonObject> P = MakeShared<FJsonObject>();
	P->SetStringField(TEXT("type"), TEXT("array"));
	P->SetStringField(TEXT("description"), Desc);
	P->SetNumberField(TEXT("maxItems"), 128);
	TSharedRef<FJsonObject> Items = MakeShared<FJsonObject>();
	Items->SetStringField(TEXT("type"), TEXT("string"));
	P->SetObjectField(TEXT("items"), Items);
	return P;
}

TSharedRef<FJsonObject> SceneObjectSchema(
	const TMap<FString, TSharedRef<FJsonObject>>& Props,
	const TArray<FString>& Required)
{
	TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
	Schema->SetStringField(TEXT("type"), TEXT("object"));
	Schema->SetBoolField(TEXT("additionalProperties"), false);
	TSharedRef<FJsonObject> PropObj = MakeShared<FJsonObject>();
	for (const auto& Pair : Props)
	{
		PropObj->SetObjectField(Pair.Key, Pair.Value);
	}
	Schema->SetObjectField(TEXT("properties"), PropObj);
	TArray<TSharedPtr<FJsonValue>> Req;
	for (const FString& R : Required) Req.Add(MakeShared<FJsonValueString>(R));
	Schema->SetArrayField(TEXT("required"), Req);
	return Schema;
}

bool EnsureGameThread(TSharedPtr<FJsonObject>& OutResult)
{
	if (IsInGameThread()) return true;
	TSharedRef<FJsonObject> Err = MakeShared<FJsonObject>();
	Err->SetBoolField(TEXT("success"), false);
	Err->SetStringField(TEXT("error_code"), TEXT("GAME_THREAD_REQUIRED"));
	Err->SetStringField(TEXT("error_message"), TEXT("Scene tools must execute on the Unreal game thread."));
	OutResult = Err;
	return false;
}
} // namespace

// ---------------------------------------------------------------------------

void FVFXForgeSceneToolset::RegisterTools(FVFXForgeToolRegistry& Registry)
{
	TSharedRef<FJsonObject> TransformProps_loc = XYZSchema(TEXT("World location in Unreal units."));
	TSharedRef<FJsonObject> TransformProps_rot = MakeShared<FJsonObject>();
	{
		TransformProps_rot->SetStringField(TEXT("type"), TEXT("object"));
		TransformProps_rot->SetBoolField(TEXT("additionalProperties"), false);
		TSharedRef<FJsonObject> P = MakeShared<FJsonObject>();
		P->SetObjectField(TEXT("pitch"), SceneNumberProp(TEXT("Pitch degrees.")));
		P->SetObjectField(TEXT("yaw"), SceneNumberProp(TEXT("Yaw degrees.")));
		P->SetObjectField(TEXT("roll"), SceneNumberProp(TEXT("Roll degrees.")));
		TransformProps_rot->SetObjectField(TEXT("properties"), P);
	}
	TSharedRef<FJsonObject> TransformProps_scale = XYZSchema(TEXT("Scale multiplier per axis."));

	// spawn_actor schema
	const TSharedRef<FJsonObject> SpawnSchema = SceneObjectSchema(
		{
			{ TEXT("class_path"), SceneStringProp(TEXT("UClass object path, e.g. /Script/Engine.PointLight or /Game/VFX/BP_MyEffect.BP_MyEffect_C")) },
			{ TEXT("label"),      SceneStringProp(TEXT("Optional Outliner label for the new actor.")) },
			{ TEXT("location"),   TransformProps_loc },
			{ TEXT("rotation"),   TransformProps_rot },
		},
		{ TEXT("class_path") });

	// destroy_actors schema
	const TSharedRef<FJsonObject> DestroySchema = SceneObjectSchema(
		{
			{ TEXT("label"),  SceneStringProp(TEXT("Single actor label to destroy.")) },
			{ TEXT("labels"), SceneStringArrayProp(TEXT("Actor labels to destroy.")) },
		},
		{});

	// find_actors schema
	const TSharedRef<FJsonObject> FindSchema = SceneObjectSchema(
		{
			{ TEXT("label_contains"), SceneStringProp(TEXT("Optional substring filter on actor label.")) },
			{ TEXT("class_contains"), SceneStringProp(TEXT("Optional substring filter on class name.")) },
		},
		{});

	// set_transform schema
	const TSharedRef<FJsonObject> SetTransformSchema = SceneObjectSchema(
		{
			{ TEXT("label"),    SceneStringProp(TEXT("Actor label to modify.")) },
			{ TEXT("location"), TransformProps_loc },
			{ TEXT("rotation"), TransformProps_rot },
			{ TEXT("scale"),    TransformProps_scale },
		},
		{ TEXT("label") });

	// get_transform schema
	const TSharedRef<FJsonObject> GetTransformSchema = SceneObjectSchema(
		{ { TEXT("label"), SceneStringProp(TEXT("Actor label to query.")) } },
		{ TEXT("label") });

	// set_actor_label schema
	const TSharedRef<FJsonObject> SetLabelSchema = SceneObjectSchema(
		{
			{ TEXT("label"),     SceneStringProp(TEXT("Current actor label.")) },
			{ TEXT("new_label"), SceneStringProp(TEXT("New label to assign.")) },
		},
		{ TEXT("label"), TEXT("new_label") });

	const TSharedRef<FJsonObject> SetViewportCameraSchema = SceneObjectSchema(
		{
			{ TEXT("location"), XYZSchema(TEXT("Required camera world location.")) },
			{ TEXT("look_at"), XYZSchema(TEXT("World point to face. Provide this or rotation.")) },
			{ TEXT("rotation"), TransformProps_rot },
			{ TEXT("horizontal_fov_degrees"), SceneNumberProp(TEXT("Optional horizontal FOV in degrees, range 5-170.")) },
		},
		{ TEXT("location") });

	// screenshot schema
	const TSharedRef<FJsonObject> ScreenshotSchema = SceneObjectSchema(
		{ { TEXT("filename"), SceneStringProp(TEXT("Optional output filename (PNG). Auto-generated if omitted.")) }, { TEXT("expected_world_package"), SceneStringProp(TEXT("Optional exact active level package required for capture, for example /Game/CH05_VFX/Maps/L_CH05_VFX_Showcase.")) }, { TEXT("target_actor_label"), SceneStringProp(TEXT("Optional actor label for particle, bounds, and target_in_frame evidence.")) } },
		{});

	TSharedRef<FJsonObject> BoolProp = MakeShared<FJsonObject>();
	BoolProp->SetStringField(TEXT("type"), TEXT("boolean"));
	BoolProp->SetStringField(TEXT("description"), TEXT("Default true. With target_actor_label, crop the contact sheet and motion measurement to the target's projected bounds."));
	const TSharedRef<FJsonObject> RealtimeSequenceSchema = SceneObjectSchema(
		{
			{ TEXT("filename_prefix"), SceneStringProp(TEXT("Optional PNG prefix; indexed files <prefix>_NN.png and <prefix>_sheet.png are written under Saved/VFXForge/Screenshots.")) },
			{ TEXT("expected_world_package"), SceneStringProp(TEXT("Optional exact active level package required for capture.")) },
			{ TEXT("warmup_frames"), SceneNumberProp(TEXT("Real editor frames before frame 0; default 30, range 1-600.")) },
			{ TEXT("frames_between_captures"), SceneNumberProp(TEXT("Real editor frames between captures; default 30, range 1-600. Ignored after frame 0 when seconds_between_captures is given.")) },
			{ TEXT("frame_count"), SceneNumberProp(TEXT("Number of captures, 2-24; default 3. Use 8-12 to judge looping motion.")) },
			{ TEXT("seconds_between_captures"), SceneNumberProp(TEXT("Optional wall-clock spacing in seconds (0.02-30). Material Time and Niagara follow real time, so this samples motion evenly regardless of frame rate. Avoid an exact multiple of the effect's period.")) },
			{ TEXT("camera_location"), XYZSchema(TEXT("Optional camera position for the sequence; give with camera_look_at. The previous camera is restored afterwards.")) },
			{ TEXT("camera_look_at"), XYZSchema(TEXT("Optional point the camera looks at; give with camera_location.")) },
			{ TEXT("crop_to_target"), BoolProp },
			{ TEXT("niagara_actor_label"), SceneStringProp(TEXT("Legacy alias for target_actor_label.")) },
			{ TEXT("target_actor_label"), SceneStringProp(TEXT("Optional actor label; Blueprint actors owning NiagaraComponents are supported. Per frame returns particle, bounds, and frustum validity evidence.")) },
		},
		{});

	const TSharedRef<FJsonObject> RealtimeSequenceStatusSchema = SceneObjectSchema(
		{ { TEXT("sequence_id"), SceneStringProp(TEXT("Sequence id returned by start_realtime_viewport_capture_sequence.")) } },
		{ TEXT("sequence_id") });
	const TSharedRef<FJsonObject> PIESequenceSchema = SceneObjectSchema(
		{
			{ TEXT("filename_prefix"), SceneStringProp(TEXT("Optional prefix (letters, digits, _ - .). Two-frame legacy runs write <prefix>_NN.png under Saved/VFXForge/Screenshots; longer or fixed-step runs write <prefix>_<sequence_id>/frame_NNN.png plus pie_sequence_manifest.json.")) },
			{ TEXT("expected_world_package"), SceneStringProp(TEXT("Required editor map package precondition.")) },
			{ TEXT("warmup_frames"), SceneNumberProp(TEXT("Legacy PIE editor ticks before frame 0; default 30. Ignored when capture_times_seconds or warmup_seconds/seconds_between_captures is provided.")) },
			{ TEXT("frames_between_captures"), SceneNumberProp(TEXT("Legacy PIE editor ticks between frames; default 30. With fixed_timestep_fps, 1 captures every simulated tick.")) },
			{ TEXT("frame_count"), SceneNumberProp(TEXT("Number of captures (1-240, default 2). Ignored when capture_times_seconds is provided.")) },
			{ TEXT("capture_times_seconds"), [&]() {
				TSharedRef<FJsonObject> A = MakeShared<FJsonObject>(); A->SetStringField(TEXT("type"), TEXT("array"));
				A->SetStringField(TEXT("description"), TEXT("Optional list of 1-240 PIE world times (0-120s), measured per time_reference. Without fixed_timestep_fps, editor throttling can still make frames land late; check world_delta_seconds."));
				TSharedRef<FJsonObject> I = MakeShared<FJsonObject>(); I->SetStringField(TEXT("type"), TEXT("number"));
				A->SetObjectField(TEXT("items"), I); return A; }() },
			{ TEXT("warmup_seconds"), SceneNumberProp(TEXT("Optional PIE world seconds before frame 0 (0-60s). Enables world-time scheduling.")) },
			{ TEXT("seconds_between_captures"), SceneNumberProp(TEXT("Optional PIE world seconds between captures (0.008-30s). Enables world-time scheduling; 1/30 with fixed_timestep_fps=30 gives one frame per tick.")) },
			{ TEXT("time_reference"), SceneStringProp(TEXT("viewport_ready (default; seconds since the PIE viewport became stable) or world (UWorld time since PIE start, matching Blueprint timers).")) },
			{ TEXT("fixed_timestep_fps"), SceneNumberProp(TEXT("Optional 10-120. While the capture runs, every engine tick advances exactly 1/fps world seconds regardless of wall time or background throttling. Applies to the whole editor during the run; restored afterwards, never saved.")) },
			{ TEXT("disable_background_throttle"), SceneBoolProp(TEXT("Temporarily turn off 'Use Less CPU when in Background' for this run (in memory, restored afterwards). Defaults true when fixed_timestep_fps is set, false otherwise.")) },
			{ TEXT("max_duration_seconds"), SceneNumberProp(TEXT("Optional safety timeout in PIE world seconds (5-180s).")) },
			{ TEXT("max_wall_seconds"), SceneNumberProp(TEXT("Optional wall-clock safety timeout (30-1500s, default 600). Captured frames are kept on timeout.")) },
			{ TEXT("target_actor_label"), SceneStringProp(TEXT("Actor label or name to inspect in PIE (NiagaraActor or any actor owning UNiagaraComponents). Each frame reports target_actor_found, so DestroyActor is visible.")) },
			{ TEXT("niagara_actor_label"), SceneStringProp(TEXT("Legacy alias for target_actor_label.")) },
			{ TEXT("replay_duration_seconds"), SceneNumberProp(TEXT("Optional 0.5-120 game-world seconds. Replay-only mode: start real PIE without launcher screenshots or editor viewport invalidation, then stop and restore state. The caller owns captures. Ignores warmup/spacing.")) },
		}, {});

	struct FToolEntry
	{
		FString Name;
		FString Description;
		TSharedRef<FJsonObject> Schema;
		TDelegate<bool(const TSharedPtr<FJsonObject>&, TSharedPtr<FJsonObject>&)> Exec;
	};

	TArray<FToolEntry> Entries;
	Entries.Add({ TEXT("spawn_actor"),            TEXT("Spawn an actor of a given class into the current editor level."),                 SpawnSchema,       TDelegate<bool(const TSharedPtr<FJsonObject>&, TSharedPtr<FJsonObject>&)>::CreateRaw(this, &FVFXForgeSceneToolset::SpawnActor) });
	Entries.Add({ TEXT("destroy_actors"),          TEXT("Destroy one or more actors by label."),                                          DestroySchema,     TDelegate<bool(const TSharedPtr<FJsonObject>&, TSharedPtr<FJsonObject>&)>::CreateRaw(this, &FVFXForgeSceneToolset::DestroyActors) });
	Entries.Add({ TEXT("find_actors"),             TEXT("Find actors in the current level, optionally filtered by label or class name."), FindSchema,        TDelegate<bool(const TSharedPtr<FJsonObject>&, TSharedPtr<FJsonObject>&)>::CreateRaw(this, &FVFXForgeSceneToolset::FindActors) });
	Entries.Add({ TEXT("set_transform"),           TEXT("Set world location, rotation, and/or scale of an actor."),                       SetTransformSchema,TDelegate<bool(const TSharedPtr<FJsonObject>&, TSharedPtr<FJsonObject>&)>::CreateRaw(this, &FVFXForgeSceneToolset::SetTransform) });
	Entries.Add({ TEXT("get_transform"),           TEXT("Get the world transform of an actor."),                                          GetTransformSchema,TDelegate<bool(const TSharedPtr<FJsonObject>&, TSharedPtr<FJsonObject>&)>::CreateRaw(this, &FVFXForgeSceneToolset::GetTransform) });
	Entries.Add({ TEXT("set_actor_label"),         TEXT("Rename an actor in the Outliner."),                                              SetLabelSchema,    TDelegate<bool(const TSharedPtr<FJsonObject>&, TSharedPtr<FJsonObject>&)>::CreateRaw(this, &FVFXForgeSceneToolset::SetActorLabel) });
	Entries.Add({ TEXT("set_viewport_camera"),     TEXT("Set a Perspective Level Editor camera from a location plus look-at point or explicit Unreal pitch/yaw/roll, then report the applied values."), SetViewportCameraSchema, TDelegate<bool(const TSharedPtr<FJsonObject>&, TSharedPtr<FJsonObject>&)>::CreateRaw(this, &FVFXForgeSceneToolset::SetViewportCamera) });
	Entries.Add({ TEXT("take_viewport_screenshot"),TEXT("Capture a clean Perspective Level Editor viewport PNG, restoring all temporary editor state before returning."),ScreenshotSchema, TDelegate<bool(const TSharedPtr<FJsonObject>&, TSharedPtr<FJsonObject>&)>::CreateRaw(this, &FVFXForgeSceneToolset::TakeViewportScreenshot) });
	Entries.Add({ TEXT("start_realtime_viewport_capture_sequence"), TEXT("Begin 2-24 clean captures (default 3) spaced by real editor frames or wall-clock seconds, optionally from a given camera; poll with get_realtime_viewport_capture_sequence. When complete, summary has a contact sheet PNG, frame-to-frame luma change with motion_detected (cropped to target_actor_label's bounds), and surface_facing, which warns when the camera is behind a single-facing mesh such as a plane."), RealtimeSequenceSchema, TDelegate<bool(const TSharedPtr<FJsonObject>&, TSharedPtr<FJsonObject>&)>::CreateRaw(this, &FVFXForgeSceneToolset::StartRealtimeViewportCaptureSequence) });
	Entries.Add({ TEXT("get_realtime_viewport_capture_sequence"), TEXT("Return progress and completed clean real-time viewport capture frames."), RealtimeSequenceStatusSchema, TDelegate<bool(const TSharedPtr<FJsonObject>&, TSharedPtr<FJsonObject>&)>::CreateRaw(this, &FVFXForgeSceneToolset::GetRealtimeViewportCaptureSequence) });
	Entries.Add({ TEXT("start_pie_viewport_capture_sequence"), TEXT("Start PIE in the selected level viewport, capture 1-240 runtime frames by editor ticks or PIE world time (NiagaraActors and Blueprint actors owning UNiagaraComponents), stop PIE and restore editor state. Optional fixed_timestep_fps drives a deterministic clip clock and bypasses background throttling for the run. Frames carry world time/delta and per-component, per-emitter particle counts and execution state; no frame is judged."), PIESequenceSchema, TDelegate<bool(const TSharedPtr<FJsonObject>&, TSharedPtr<FJsonObject>&)>::CreateRaw(this, &FVFXForgeSceneToolset::StartPIEViewportCaptureSequence) });
	Entries.Add({ TEXT("get_pie_viewport_capture_sequence"), TEXT("Poll a PIE runtime capture sequence."), RealtimeSequenceStatusSchema, TDelegate<bool(const TSharedPtr<FJsonObject>&, TSharedPtr<FJsonObject>&)>::CreateRaw(this, &FVFXForgeSceneToolset::GetPIEViewportCaptureSequence) });

	for (auto& E : Entries)
	{
		FVFXForgeToolDefinition Def;
		Def.ToolsetName = SceneToolsetName;
		Def.Name = E.Name;
		Def.Description = E.Description;
		Def.InputSchema = E.Schema;
		Def.Execute.BindRaw(this, &FVFXForgeSceneToolset::SpawnActor); // placeholder; overwritten below
		FString Err;
		// Register using lambda capture
		FVFXForgeToolDefinition D2;
		D2.ToolsetName = SceneToolsetName;
		D2.Name = E.Name;
		D2.Description = E.Description;
		D2.InputSchema = E.Schema;
		D2.Execute = FVFXForgeToolExecute::CreateLambda(
			[Exec = E.Exec](const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) mutable -> bool
			{
				return Exec.Execute(In, Out);
			});
		if (!Registry.RegisterTool(D2, Err))
		{
			UE_LOG(LogTemp, Error, TEXT("Forge Scene: failed to register %s: %s"), *E.Name, *Err);
		}
	}
}

// ---------------------------------------------------------------------------
// Thin delegation wrappers (game-thread guard + forward to Operations)
// ---------------------------------------------------------------------------

bool FVFXForgeSceneToolset::SpawnActor(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGameThread(Out)) return false;
	return FVFXForgeSceneOperations::SpawnActor(In, Out);
}
bool FVFXForgeSceneToolset::DestroyActors(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGameThread(Out)) return false;
	return FVFXForgeSceneOperations::DestroyActors(In, Out);
}
bool FVFXForgeSceneToolset::FindActors(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGameThread(Out)) return false;
	return FVFXForgeSceneOperations::FindActors(In, Out);
}
bool FVFXForgeSceneToolset::SetTransform(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGameThread(Out)) return false;
	return FVFXForgeSceneOperations::SetTransform(In, Out);
}
bool FVFXForgeSceneToolset::GetTransform(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGameThread(Out)) return false;
	return FVFXForgeSceneOperations::GetTransform(In, Out);
}
bool FVFXForgeSceneToolset::SetActorLabel(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGameThread(Out)) return false;
	return FVFXForgeSceneOperations::SetActorLabel(In, Out);
}
bool FVFXForgeSceneToolset::TakeViewportScreenshot(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGameThread(Out)) return false;
	return FVFXForgeSceneOperations::TakeViewportScreenshot(In, Out);
}
bool FVFXForgeSceneToolset::SetViewportCamera(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGameThread(Out)) return false;
	return FVFXForgeSceneOperations::SetViewportCamera(In, Out);
}
bool FVFXForgeSceneToolset::StartRealtimeViewportCaptureSequence(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGameThread(Out)) return false;
	return FVFXForgeSceneOperations::StartRealtimeViewportCaptureSequence(In, Out);
}
bool FVFXForgeSceneToolset::GetRealtimeViewportCaptureSequence(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGameThread(Out)) return false;
	return FVFXForgeSceneOperations::GetRealtimeViewportCaptureSequence(In, Out);
}
bool FVFXForgeSceneToolset::StartPIEViewportCaptureSequence(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGameThread(Out)) return false;
	return FVFXForgeSceneOperations::StartPIEViewportCaptureSequence(In, Out);
}
bool FVFXForgeSceneToolset::GetPIEViewportCaptureSequence(const TSharedPtr<FJsonObject>& In, TSharedPtr<FJsonObject>& Out) const
{
	if (!EnsureGameThread(Out)) return false;
	return FVFXForgeSceneOperations::GetPIEViewportCaptureSequence(In, Out);
}
