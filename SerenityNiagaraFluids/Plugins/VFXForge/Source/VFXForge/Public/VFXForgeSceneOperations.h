#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

class AActor;
class UWorld;

/**
 * Static helper class for scene / actor manipulation operations.
 * All public methods must be called on the game thread.
 */
class VFXFORGE_API FVFXForgeSceneOperations
{
public:
    static bool HasActiveCacheCapture();
	/** Spawn an actor of the given UClass path at the specified location/rotation. */
	static bool SpawnActor(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);

	/** Destroy one or more actors by label. */
	static bool DestroyActors(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);

	/** Find actors in the current editor level, optionally filtered by label pattern or class. */
	static bool FindActors(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);

	/** Set the world transform of an actor identified by label. */
	static bool SetTransform(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);

	/** Get the world transform of an actor identified by label. */
	static bool GetTransform(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);

	/** Rename an actor in the Outliner. */
	static bool SetActorLabel(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);

	/** Aim the active Perspective Level Editor viewport using a location plus look-at point or explicit rotation. */
	static bool SetViewportCamera(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);

	/** Capture the active perspective viewport and save it as a PNG. Returns the file path. */
	static bool TakeViewportScreenshot(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);

	/** Begin a clean, real editor-frame viewport capture sequence. Poll with GetRealtimeViewportCaptureSequence. */
	static bool StartRealtimeViewportCaptureSequence(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);

	/** Return progress and completed frames for the one active real-time viewport capture sequence. */
	static bool GetRealtimeViewportCaptureSequence(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	static bool StartPIEViewportCaptureSequence(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	static bool GetPIEViewportCaptureSequence(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult);
	/** Cancel any active capture and restore editor/PIE state. Safe during subsystem shutdown. */
	static void CancelCaptureSequences();

private:
	static UWorld* GetEditorWorld(TSharedPtr<FJsonObject>& OutError);
	static AActor* FindActorByLabel(UWorld* World, const FString& Label);
	static TSharedRef<FJsonObject> MakeError(const FString& Code, const FString& Message);
	static TSharedRef<FJsonObject> ActorToJson(const AActor* Actor);
};
