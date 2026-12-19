#include "VFXForgeSceneOperations.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "VFXForgeCaptureClock.h"
#include "VFXForgeCaptureTelemetry.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonSerializer.h"
#include "CoreGlobals.h"
#include "UObject/UObjectIterator.h"
#include "VFXForgeViewportImageUtils.h"

#include "Dom/JsonValue.h"
#include "Editor.h"
#include "EditorViewportClient.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMeshActor.h"
#include "EngineUtils.h"
#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Blueprint.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "SceneView.h"
#include "StaticMeshAttributes.h"
#include "HAL/FileManager.h"
#include "LevelEditorViewport.h"
#include "Misc/Paths.h"
#include "NiagaraActor.h"
#include "NiagaraComponent.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraEmitterInstance.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemInstance.h"
#include "NiagaraSystemInstanceController.h"
#include "RenderingThread.h"
#include "Selection.h"
#include "TickableEditorObject.h"
#include "UnrealClient.h"
#include "UObject/UObjectGlobals.h"

namespace
{
TSharedRef<FJsonObject> MakeSceneInputError(const FString& Message)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), false);
	Result->SetStringField(TEXT("error_code"), TEXT("INVALID_ARGUMENT"));
	Result->SetStringField(TEXT("error_message"), Message);
	return Result;
}

FLevelEditorViewportClient* FindPerspectiveLevelViewportForWorld(UWorld* World)
{
	if (!GEditor || !World) return nullptr;
	auto IsMatch = [World](FLevelEditorViewportClient* Candidate)
	{
		return Candidate && Candidate->Viewport && Candidate->IsPerspective() && Candidate->GetWorld() == World;
	};
	if (IsMatch(GCurrentLevelEditingViewportClient)) return GCurrentLevelEditingViewportClient;
	for (FLevelEditorViewportClient* Candidate : GEditor->GetLevelViewportClients())
	{
		if (IsMatch(Candidate)) return Candidate;
	}
	return nullptr;
}

FString ViewportIdentity(const FLevelEditorViewportClient& Client)
{
	return FString::Printf(TEXT("level_perspective_%p"), Client.Viewport);
}

struct FViewportCaptureState
{
	TWeakObjectPtr<UWorld> World;
	FString ClientIdentity;
	TArray<TWeakObjectPtr<AActor>> SelectedActors;
	FVector CameraLocation;
	FRotator CameraRotation;
	float CameraFov = 90.0f;
	EViewModeIndex ViewMode = VMI_Lit;
	bool bRealtime = false;
	bool bGameView = false;
	bool bGrid = false;
	bool bBounds = false;
	bool bBillboardSprites = false;
	bool bModeWidgets = false;
	bool bSelectionOutline = false;
	bool bCompositeEditorPrimitives = false;

	explicit FViewportCaptureState(FLevelEditorViewportClient& InClient)
		: World(InClient.GetWorld())
		, ClientIdentity(ViewportIdentity(InClient))
		, CameraLocation(InClient.GetViewLocation())
		, CameraRotation(InClient.GetViewRotation())
		, CameraFov(InClient.ViewFOV)
		, ViewMode(InClient.GetViewMode())
		, bRealtime(InClient.IsRealtime())
		, bGameView(InClient.IsInGameView())
		, bGrid(InClient.EngineShowFlags.Grid)
		, bBounds(InClient.EngineShowFlags.Bounds)
		, bBillboardSprites(InClient.EngineShowFlags.BillboardSprites)
		, bModeWidgets(InClient.EngineShowFlags.ModeWidgets)
		, bSelectionOutline(InClient.EngineShowFlags.SelectionOutline)
		, bCompositeEditorPrimitives(InClient.EngineShowFlags.CompositeEditorPrimitives)
	{
		if (GEditor && GEditor->GetSelectedActors())
		{
			for (FSelectionIterator It(*GEditor->GetSelectedActors()); It; ++It)
			{
				if (AActor* Actor = Cast<AActor>(*It)) SelectedActors.Add(Actor);
			}
		}
	}

	void Restore() const
	{
		UWorld* CurrentWorld = World.Get();
		FLevelEditorViewportClient* Client = FindPerspectiveLevelViewportForWorld(CurrentWorld);
		if (!Client || ViewportIdentity(*Client) != ClientIdentity) return;
		Client->SetGameView(bGameView);
		Client->SetRealtime(bRealtime);
		Client->EngineShowFlags.SetGrid(bGrid);
		Client->EngineShowFlags.SetBounds(bBounds);
		Client->EngineShowFlags.SetBillboardSprites(bBillboardSprites);
		Client->EngineShowFlags.SetModeWidgets(bModeWidgets);
		Client->EngineShowFlags.SetSelectionOutline(bSelectionOutline);
		Client->EngineShowFlags.SetCompositeEditorPrimitives(bCompositeEditorPrimitives);
		Client->SetViewLocation(CameraLocation);
		Client->SetViewRotation(CameraRotation);
		Client->ViewFOV = CameraFov;
		Client->SetViewMode(ViewMode);
		if (GEditor)
		{
			GEditor->SelectNone(false, true);
			for (const TWeakObjectPtr<AActor>& Actor : SelectedActors)
			{
				if (Actor.IsValid()) GEditor->SelectActor(Actor.Get(), true, false);
			}
			GEditor->NoteSelectionChange();
		}
		if (Client->Viewport) Client->Viewport->Invalidate();
	}
};

bool WriteViewportPng(FViewport& Viewport, const FString& FilePath, FIntPoint& OutSize, int64& OutFileSize, FString& OutError, TArray<FColor>* OutBitmap = nullptr)
{
	TArray<FColor> LocalBitmap;
	TArray<FColor>& Bitmap = OutBitmap ? *OutBitmap : LocalBitmap;
	if (!Viewport.ReadPixels(Bitmap))
	{
		OutError = TEXT("Failed to read pixels from the level viewport.");
		return false;
	}
	OutSize = Viewport.GetSizeXY();
	if (OutSize.X <= 0 || OutSize.Y <= 0 || Bitmap.IsEmpty())
	{
		OutError = TEXT("Level viewport returned a zero-size bitmap.");
		return false;
	}
	return VFXForgeViewportImage::WriteOpaquePng(Bitmap, OutSize, FilePath, OutFileSize, OutError);
}

TSharedRef<FJsonObject> VectorEvidenceJson(const FVector& Value)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetNumberField(TEXT("x"), Value.X); Result->SetNumberField(TEXT("y"), Value.Y); Result->SetNumberField(TEXT("z"), Value.Z);
	return Result;
}

TSharedRef<FJsonObject> BoundsEvidenceJson(const FBox& Bounds)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	const bool bValid = Bounds.IsValid != 0;
	Result->SetBoolField(TEXT("valid"), bValid);
	if (bValid)
	{
		Result->SetObjectField(TEXT("min"), VectorEvidenceJson(Bounds.Min));
		Result->SetObjectField(TEXT("max"), VectorEvidenceJson(Bounds.Max));
		Result->SetObjectField(TEXT("origin"), VectorEvidenceJson(Bounds.GetCenter()));
		Result->SetObjectField(TEXT("extent"), VectorEvidenceJson(Bounds.GetExtent()));
	}
	return Result;
}

FBox ResolveActorWorldBounds(AActor& Actor)
{
	FBox Bounds(EForceInit::ForceInit);
	TInlineComponentArray<UPrimitiveComponent*> Primitives(&Actor);
	for (UPrimitiveComponent* Primitive : Primitives)
	{
		if (Primitive) { Primitive->UpdateBounds(); Bounds += Primitive->Bounds.GetBox(); }
	}
	return Bounds;
}

bool IsBoundsInViewport(const FLevelEditorViewportClient& Client, const FBox& Bounds)
{
	if (!Bounds.IsValid || !Client.Viewport) return false;
	const FVector ToCenter = Bounds.GetCenter() - Client.GetViewLocation();
	const float Distance = ToCenter.Size();
	if (Distance <= KINDA_SMALL_NUMBER) return true;
	const float BoundsRadians = FMath::Asin(FMath::Clamp(Bounds.GetExtent().Size() / Distance, 0.0f, 1.0f));
	const float HalfFovRadians = FMath::DegreesToRadians(Client.ViewFOV * 0.5f);
	return FVector::DotProduct(Client.GetViewRotation().Vector(), ToCenter / Distance) >= FMath::Cos(HalfFovRadians + BoundsRadians);
}

TSharedRef<FJsonObject> BuildTargetCaptureEvidence(AActor* Actor, const FLevelEditorViewportClient& Client)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("target_resolved"), Actor != nullptr);
	if (!Actor)
	{
		Result->SetBoolField(TEXT("target_in_frame"), false); Result->SetBoolField(TEXT("capture_valid"), false);
		Result->SetStringField(TEXT("capture_valid_reason"), TEXT("Target actor was not resolved."));
		return Result;
	}
	const FBox Bounds = ResolveActorWorldBounds(*Actor);
	const bool bInFrame = IsBoundsInViewport(Client, Bounds);
	TInlineComponentArray<UNiagaraComponent*> Components(Actor);
	TArray<TSharedPtr<FJsonValue>> ComponentValues;
	int32 TotalParticles = 0;
	bool bMeasured = !Components.IsEmpty();
	for (UNiagaraComponent* Component : Components)
	{
		if (!Component) continue;
		TSharedRef<FJsonObject> ComponentValue = MakeShared<FJsonObject>();
		ComponentValue->SetStringField(TEXT("component_name"), Component->GetName());
		TArray<TSharedPtr<FJsonValue>> Emitters;
		TMap<FName, const FNiagaraEmitterInstance*> RuntimeEmitters;
		bool bComponentMeasured = false;
		if (const FNiagaraSystemInstanceControllerPtr Controller = Component->GetSystemInstanceController())
		{
			if (const FNiagaraSystemInstance* Instance = (Controller->IsValid() && Controller->IsSolo()) ? Controller->GetSoloSystemInstance() : nullptr)
			{
				for (const FNiagaraEmitterInstanceRef& Emitter : Instance->GetEmitters()) RuntimeEmitters.Add(Emitter->GetEmitterHandle().GetName(), &Emitter.Get());
				bComponentMeasured = true;
			}
		}
		bMeasured &= bComponentMeasured;
		ComponentValue->SetBoolField(TEXT("live_particle_counts_measured"), bComponentMeasured);
		if (const UNiagaraSystem* System = Component->GetAsset())
		{
			for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
			{
				const FNiagaraEmitterInstance* Runtime = RuntimeEmitters.FindRef(Handle.GetName());
				const int32 Count = Runtime ? Runtime->GetNumParticles() : 0;
				TSharedRef<FJsonObject> Emitter = MakeShared<FJsonObject>();
				Emitter->SetStringField(TEXT("name"), Handle.GetName().ToString()); Emitter->SetNumberField(TEXT("live_particle_count"), Count);
				if (!Runtime) Emitter->SetField(TEXT("live_particle_count"), MakeShared<FJsonValueNull>());
				Emitters.Add(MakeShared<FJsonValueObject>(Emitter)); TotalParticles += Count;
			}
		}
		ComponentValue->SetArrayField(TEXT("per_emitter"), Emitters);
		ComponentValues.Add(MakeShared<FJsonValueObject>(ComponentValue));
	}
	Result->SetStringField(TEXT("target_actor_label"), Actor->GetActorLabel());
	Result->SetStringField(TEXT("target_actor_object_path"), Actor->GetPathName());
	Result->SetObjectField(TEXT("target_world_bounds"), BoundsEvidenceJson(Bounds));
	Result->SetArrayField(TEXT("target_niagara_components"), ComponentValues);
	Result->SetBoolField(TEXT("live_particle_counts_measured"), bMeasured);
	Result->SetNumberField(TEXT("total_live_particle_count"), TotalParticles);
	if (!bMeasured) Result->SetField(TEXT("total_live_particle_count"), MakeShared<FJsonValueNull>());
	Result->SetBoolField(TEXT("target_in_frame"), bInFrame);
	Result->SetBoolField(TEXT("capture_valid"), bInFrame && TotalParticles > 0);
	Result->SetStringField(TEXT("capture_valid_reason"), !bInFrame ? TEXT("Target world bounds are outside the viewport frustum.") : (TotalParticles <= 0 ? TEXT("Target has zero live Niagara particles.") : TEXT("Target bounds are in frame and live particles are present.")));
	if (bInFrame && !bMeasured && TotalParticles == 0)
	{
		Result->SetField(TEXT("capture_valid"), MakeShared<FJsonValueNull>());
		Result->SetStringField(TEXT("capture_valid_reason"), TEXT("Target bounds are in frame, but particle counts are unavailable (non-Solo or uninitialized); inspect the captured image."));
	}
	return Result;
}

// Front/back evidence for single-facing meshes (planes, cards, decals-as-meshes): the mesh's vertex
// normals are averaged; when they agree the surface has one facing and the camera side is reported.
// A camera behind such a surface sees nothing unless its material renders back faces.
TSharedRef<FJsonObject> BuildSurfaceFacingEvidence(AActor& Actor, const FLevelEditorViewportClient& Client)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> Surfaces;
	bool bBackFace = false;
	bool bBackFaceCulled = false;
	TInlineComponentArray<UStaticMeshComponent*> Meshes(&Actor);
	for (UStaticMeshComponent* Mesh : Meshes)
	{
		UStaticMesh* Asset = Mesh ? Mesh->GetStaticMesh() : nullptr;
		const FMeshDescription* Description = Asset ? Asset->GetMeshDescription(0) : nullptr;
		if (!Description)
		{
			continue;
		}
		FStaticMeshConstAttributes Attributes(*Description);
		const TVertexInstanceAttributesConstRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals();
		FVector3f Sum = FVector3f::ZeroVector;
		int32 Count = 0;
		for (const FVertexInstanceID Id : Description->VertexInstances().GetElementIDs())
		{
			Sum += Normals[Id];
			++Count;
		}
		if (Count == 0)
		{
			continue;
		}
		TSharedRef<FJsonObject> Surface = MakeShared<FJsonObject>();
		Surface->SetStringField(TEXT("component_name"), Mesh->GetName());
		const float Coherence = Sum.Size() / static_cast<float>(Count);
		Surface->SetNumberField(TEXT("normal_coherence"), Coherence);
		if (Coherence < 0.9f)
		{
			Surface->SetStringField(TEXT("camera_side"), TEXT("not_single_facing"));
			Surfaces.Add(MakeShared<FJsonValueObject>(Surface));
			continue;
		}
		const FVector Normal = Mesh->GetComponentTransform().TransformVector(FVector(Sum)).GetSafeNormal();
		const FVector ToCamera = (Client.GetViewLocation() - Mesh->Bounds.Origin).GetSafeNormal();
		const double Facing = FVector::DotProduct(Normal, ToCamera);
		const TCHAR* Side = Facing > 0.05 ? TEXT("front") : (Facing < -0.05 ? TEXT("back") : TEXT("edge_on"));
		bool bAllTwoSided = true;
		for (int32 Slot = 0; Slot < Mesh->GetNumMaterials(); ++Slot)
		{
			const UMaterialInterface* Material = Mesh->GetMaterial(Slot);
			bAllTwoSided &= Material && Material->IsTwoSided();
		}
		Surface->SetStringField(TEXT("camera_side"), Side);
		Surface->SetNumberField(TEXT("facing_dot"), Facing);
		Surface->SetObjectField(TEXT("world_normal"), VectorEvidenceJson(Normal));
		Surface->SetBoolField(TEXT("materials_two_sided"), bAllTwoSided);
		Surfaces.Add(MakeShared<FJsonValueObject>(Surface));
		if (Facing < -0.05)
		{
			bBackFace = true;
			bBackFaceCulled |= !bAllTwoSided;
		}
	}
	Result->SetArrayField(TEXT("surfaces"), Surfaces);
	Result->SetBoolField(TEXT("camera_sees_back_face"), bBackFace);
	if (bBackFace)
	{
		Result->SetStringField(TEXT("warning"), bBackFaceCulled
			? TEXT("The camera is behind a single-facing surface whose material is not two-sided: it is culled and invisible from here. Move the camera to the side its normal points to.")
			: TEXT("The camera is behind a single-facing surface. Two-sided materials still render it, but blend-mode or mesh settings can cull back faces; judge the look from the front side."));
	}
	return Result;
}

// Pixel rectangle that the actor's world bounds cover in the viewport, padded, clamped to the frame.
bool ProjectBoundsToPixelRect(FLevelEditorViewportClient& Client, const FBox& Bounds, const FIntPoint& FrameSize, FIntRect& OutRect)
{
	if (!Bounds.IsValid || !Client.Viewport || !Client.GetScene())
	{
		return false;
	}
	FSceneViewFamilyContext Family(FSceneViewFamily::ConstructionValues(Client.Viewport, Client.GetScene(), Client.EngineShowFlags).SetRealtimeUpdate(true));
	FSceneView* View = Client.CalcSceneView(&Family);
	if (!View)
	{
		return false;
	}
	FVector2D Min(TNumericLimits<double>::Max()), Max(TNumericLimits<double>::Lowest());
	int32 Projected = 0;
	for (int32 Corner = 0; Corner < 8; ++Corner)
	{
		const FVector Point((Corner & 1) ? Bounds.Max.X : Bounds.Min.X, (Corner & 2) ? Bounds.Max.Y : Bounds.Min.Y, (Corner & 4) ? Bounds.Max.Z : Bounds.Min.Z);
		FVector2D Pixel;
		if (View->WorldToPixel(Point, Pixel))
		{
			Min = FVector2D::Min(Min, Pixel);
			Max = FVector2D::Max(Max, Pixel);
			++Projected;
		}
	}
	if (Projected < 8)
	{
		return false;
	}
	const FVector2D Pad = (Max - Min) * 0.06;
	OutRect.Min = FIntPoint(FMath::Clamp(FMath::FloorToInt(Min.X - Pad.X), 0, FrameSize.X - 1), FMath::Clamp(FMath::FloorToInt(Min.Y - Pad.Y), 0, FrameSize.Y - 1));
	OutRect.Max = FIntPoint(FMath::Clamp(FMath::CeilToInt(Max.X + Pad.X), 1, FrameSize.X), FMath::Clamp(FMath::CeilToInt(Max.Y + Pad.Y), 1, FrameSize.Y));
	return OutRect.Width() >= 8 && OutRect.Height() >= 8;
}

// Box-filtered copy of Rect scaled to fit a CellWidth x CellHeight cell (aspect kept).
TArray<FColor> DownsampleRect(const TArray<FColor>& Bitmap, const FIntPoint& FrameSize, const FIntRect& Rect, FIntPoint& OutSize, const int32 CellWidth, const int32 CellHeight)
{
	const double Scale = FMath::Min(static_cast<double>(CellWidth) / Rect.Width(), static_cast<double>(CellHeight) / Rect.Height());
	OutSize = FIntPoint(FMath::Max(1, FMath::RoundToInt(Rect.Width() * Scale)), FMath::Max(1, FMath::RoundToInt(Rect.Height() * Scale)));
	TArray<FColor> Result;
	Result.SetNumUninitialized(OutSize.X * OutSize.Y);
	for (int32 Y = 0; Y < OutSize.Y; ++Y)
	{
		const int32 Y0 = Rect.Min.Y + Y * Rect.Height() / OutSize.Y;
		const int32 Y1 = FMath::Max(Y0 + 1, Rect.Min.Y + (Y + 1) * Rect.Height() / OutSize.Y);
		for (int32 X = 0; X < OutSize.X; ++X)
		{
			const int32 X0 = Rect.Min.X + X * Rect.Width() / OutSize.X;
			const int32 X1 = FMath::Max(X0 + 1, Rect.Min.X + (X + 1) * Rect.Width() / OutSize.X);
			uint64 R = 0, G = 0, B = 0, N = 0;
			for (int32 SY = Y0; SY < Y1 && SY < FrameSize.Y; ++SY)
			{
				for (int32 SX = X0; SX < X1 && SX < FrameSize.X; ++SX)
				{
					const FColor& C = Bitmap[SY * FrameSize.X + SX];
					R += C.R; G += C.G; B += C.B; ++N;
				}
			}
			N = FMath::Max<uint64>(N, 1);
			Result[Y * OutSize.X + X] = FColor(static_cast<uint8>(R / N), static_cast<uint8>(G / N), static_cast<uint8>(B / N), 255);
		}
	}
	return Result;
}

double MeanLuma(const TArray<FColor>& Pixels)
{
	double Sum = 0.0;
	for (const FColor& C : Pixels) Sum += 0.2126 * C.R + 0.7152 * C.G + 0.0722 * C.B;
	return Pixels.IsEmpty() ? 0.0 : Sum / Pixels.Num();
}

// Per pixel, the largest change of any channel. Luma would underweight saturated effects: a pure-red
// pulse moves luma only 0.21 per level. Returns the mean change and the percentage of pixels whose
// change exceeds ChangeThreshold; anti-aliasing and dithering noise stays far below it.
constexpr int32 ChangeThreshold = 12;
void CompareFrames(const TArray<FColor>& A, const TArray<FColor>& B, double& OutMeanChange, double& OutChangedPercent)
{
	const int32 Count = FMath::Min(A.Num(), B.Num());
	double Sum = 0.0;
	int32 Changed = 0;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const int32 Delta = FMath::Max3(FMath::Abs(A[Index].R - B[Index].R), FMath::Abs(A[Index].G - B[Index].G), FMath::Abs(A[Index].B - B[Index].B));
		Sum += Delta;
		Changed += Delta > ChangeThreshold ? 1 : 0;
	}
	OutMeanChange = Count == 0 ? 0.0 : Sum / Count;
	OutChangedPercent = Count == 0 ? 0.0 : 100.0 * Changed / Count;
}

struct FRealtimeCaptureOptions
{
	int32 WarmupFrames = 30;
	int32 FramesBetweenCaptures = 30;
	// When > 0, captures are spaced by wall-clock time instead of editor frames (material Time and
	// Niagara advance with real time, so this is what makes a motion sample comparable across machines).
	double SecondsBetweenCaptures = 0.0;
	int32 FrameCount = 3;
	bool bCropToTarget = true;
	bool bHasCamera = false;
	FVector CameraLocation = FVector::ZeroVector;
	FRotator CameraRotation = FRotator::ZeroRotator;
};

class FRealtimeViewportCaptureSequence final : public FTickableEditorObject
{
public:
	FRealtimeViewportCaptureSequence(FLevelEditorViewportClient& InClient, UWorld& InWorld, FString InId, FString InPrefix, const FRealtimeCaptureOptions& InOptions, AActor* InTargetActor)
		: World(&InWorld)
		, ClientIdentity(ViewportIdentity(InClient))
		, State(MakeUnique<FViewportCaptureState>(InClient))
		, Id(MoveTemp(InId))
		, Prefix(MoveTemp(InPrefix))
		, WarmupFrames(InOptions.WarmupFrames)
		, FramesBetweenCaptures(InOptions.FramesBetweenCaptures)
		, Options(InOptions)
		, TargetActor(InTargetActor)
	{
		GEditor->SelectNone(false, true);
		Configure(InClient);
		// The saved state restores the user's camera when the sequence ends.
		if (Options.bHasCamera)
		{
			InClient.SetViewLocation(Options.CameraLocation);
			InClient.SetViewRotation(Options.CameraRotation);
		}
	}
	~FRealtimeViewportCaptureSequence() override { Cancel(TEXT("Capture session destroyed.")); }

	virtual void Tick(float DeltaSeconds) override
	{
		if (bTerminal) return;
		FLevelEditorViewportClient* Client = ResolveClient();
		if (!Client || !Client->Viewport || !World.IsValid())
		{
			Fail(TEXT("The selected level viewport or world became unavailable."));
			return;
		}
		// This executes on subsequent editor ticks, not inside the tool request that created the session.
		Client->SetRealtime(true);
		Client->RequestRealTimeFrames(1);
		Client->Viewport->Invalidate();
		++ObservedFrames;
		if (Frames.IsEmpty() || Options.SecondsBetweenCaptures <= 0.0)
		{
			const int32 CaptureFrame = WarmupFrames + Frames.Num() * FramesBetweenCaptures;
			if (ObservedFrames < CaptureFrame) return;
		}
		else if (FPlatformTime::Seconds() - LastCaptureSeconds < Options.SecondsBetweenCaptures)
		{
			return;
		}
		Capture();
		if (!bTerminal && Frames.Num() >= Options.FrameCount) Finish(false, FString());
	}

	virtual bool IsTickable() const override { return !bTerminal; }
	virtual TStatId GetStatId() const override { return TStatId(); }
	bool IsTerminal() const { return bTerminal; }
	void Cancel(const FString& Reason) { if (!bTerminal) Finish(true, Reason); }

	TSharedRef<FJsonObject> ToJson() const
	{
		TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
		Result->SetBoolField(TEXT("success"), !bFailed);
		Result->SetStringField(TEXT("sequence_id"), Id);
		Result->SetStringField(TEXT("status"), bFailed ? TEXT("failed") : (bTerminal ? TEXT("complete") : TEXT("running")));
		Result->SetNumberField(TEXT("observed_editor_frames"), ObservedFrames);
		Result->SetNumberField(TEXT("requested_warmup_frames"), WarmupFrames);
		Result->SetNumberField(TEXT("requested_frames_between_captures"), FramesBetweenCaptures);
		Result->SetStringField(TEXT("viewport_identity"), ClientIdentity);
		Result->SetStringField(TEXT("world_package"), World.IsValid() ? World->GetOutermost()->GetName() : FString());
		Result->SetBoolField(TEXT("overlays_hidden_during_capture"), true);
		Result->SetBoolField(TEXT("restored_state"), bTerminal && bRestored);
		Result->SetNumberField(TEXT("requested_frame_count"), Options.FrameCount);
		if (Options.SecondsBetweenCaptures > 0.0) Result->SetNumberField(TEXT("requested_seconds_between_captures"), Options.SecondsBetweenCaptures);
		TArray<TSharedPtr<FJsonValue>> Values;
		for (const TSharedPtr<FJsonObject>& Frame : Frames) Values.Add(MakeShared<FJsonValueObject>(Frame));
		Result->SetArrayField(TEXT("frames"), Values);
		if (Summary.IsValid()) Result->SetObjectField(TEXT("summary"), Summary);
		if (!FailureReason.IsEmpty()) Result->SetStringField(TEXT("failure_reason"), FailureReason);
		return Result;
	}

private:
	FLevelEditorViewportClient* ResolveClient() const
	{
		FLevelEditorViewportClient* Client = FindPerspectiveLevelViewportForWorld(World.Get());
		return Client && ViewportIdentity(*Client) == ClientIdentity ? Client : nullptr;
	}
	static void Configure(FLevelEditorViewportClient& Client)
	{
		Client.SetGameView(true); Client.SetRealtime(true);
		Client.EngineShowFlags.SetGrid(false); Client.EngineShowFlags.SetBounds(false);
		Client.EngineShowFlags.SetBillboardSprites(false); Client.EngineShowFlags.SetModeWidgets(false);
		Client.EngineShowFlags.SetSelectionOutline(false); Client.EngineShowFlags.SetCompositeEditorPrimitives(false);
	}
	void Capture()
	{
		FLevelEditorViewportClient* Client = ResolveClient();
		if (!Client || !Client->Viewport) { Fail(TEXT("The level viewport changed during capture.")); return; }
		const FString SaveDir = FPaths::ProjectSavedDir() / TEXT("VFXForge") / TEXT("Screenshots");
		IFileManager::Get().MakeDirectory(*SaveDir, true);
		const FString FilePath = SaveDir / FString::Printf(TEXT("%s_%02d.png"), *Prefix, Frames.Num());
		// Render this frame now: an unfocused editor throttles realtime viewports, and reading pixels
		// without a fresh draw returns the same stale image for every frame.
		Client->Viewport->Draw();
		FlushRenderingCommands();
		FIntPoint Size;
		int64 FileSize = 0;
		FString Error;
		TArray<FColor> Bitmap;
		if (!WriteViewportPng(*Client->Viewport, FilePath, Size, FileSize, Error, &Bitmap))
		{
			Fail(Error);
			return;
		}
		const double Now = FPlatformTime::Seconds();
		if (Frames.IsEmpty())
		{
			FirstCaptureSeconds = Now;
			// One region for every frame, so frames stay comparable: the target's projected bounds, else the whole view.
			CropRect = FIntRect(FIntPoint::ZeroValue, Size);
			bCropped = false;
			if (TargetActor.IsValid() && Options.bCropToTarget)
			{
				FIntRect TargetRect;
				if (ProjectBoundsToPixelRect(*Client, ResolveActorWorldBounds(*TargetActor), Size, TargetRect))
				{
					CropRect = TargetRect;
					bCropped = true;
				}
			}
			FrameSize = Size;
		}
		LastCaptureSeconds = Now;
		if (Size == FrameSize)
		{
			FIntPoint CellSize;
			Cells.Add(DownsampleRect(Bitmap, Size, CropRect, CellSize, 320, 240));
			CellSizes.Add(CellSize);
		}
		TSharedRef<FJsonObject> Frame = MakeShared<FJsonObject>();
		Frame->SetNumberField(TEXT("index"), Frames.Num());
		Frame->SetNumberField(TEXT("observed_editor_frame"), ObservedFrames);
		Frame->SetNumberField(TEXT("world_time_seconds"), World->GetTimeSeconds());
		Frame->SetNumberField(TEXT("seconds_since_first_capture"), Now - FirstCaptureSeconds);
		Frame->SetStringField(TEXT("file_path"), FilePath);
		Frame->SetNumberField(TEXT("width"), Size.X);
		Frame->SetNumberField(TEXT("height"), Size.Y);
		Frame->SetNumberField(TEXT("file_size_bytes"), FileSize);
		if (!Cells.IsEmpty() && Cells.Num() == Frames.Num() + 1)
		{
			Frame->SetNumberField(TEXT("region_mean_luma"), MeanLuma(Cells.Last()));
		}
		Frame->SetObjectField(TEXT("target_evidence"), BuildTargetCaptureEvidence(TargetActor.Get(), *Client));
		if (Frames.IsEmpty() && TargetActor.IsValid())
		{
			SurfaceFacing = BuildSurfaceFacingEvidence(*TargetActor, *Client);
		}
		Frames.Add(Frame);
	}

	// Contact sheet of the captured region plus frame-to-frame change, written once all frames are in.
	void BuildSummary()
	{
		Summary = MakeShared<FJsonObject>();
		Summary->SetBoolField(TEXT("region_cropped_to_target"), bCropped);
		TSharedRef<FJsonObject> Region = MakeShared<FJsonObject>();
		Region->SetNumberField(TEXT("x"), CropRect.Min.X); Region->SetNumberField(TEXT("y"), CropRect.Min.Y);
		Region->SetNumberField(TEXT("width"), CropRect.Width()); Region->SetNumberField(TEXT("height"), CropRect.Height());
		Summary->SetObjectField(TEXT("region"), Region);
		if (SurfaceFacing.IsValid()) Summary->SetObjectField(TEXT("surface_facing"), SurfaceFacing);
		if (Cells.Num() != Frames.Num() || Cells.Num() < 2)
		{
			Summary->SetStringField(TEXT("motion_note"), TEXT("Fewer than two comparable frames; no motion measurement."));
			return;
		}
		TArray<TSharedPtr<FJsonValue>> ChangedPercents;
		TArray<TSharedPtr<FJsonValue>> MeanChanges;
		double ChangedMax = 0.0, ChangedSum = 0.0, LumaMin = TNumericLimits<double>::Max(), LumaMax = 0.0;
		for (int32 Index = 0; Index < Cells.Num(); ++Index)
		{
			const double Luma = MeanLuma(Cells[Index]);
			LumaMin = FMath::Min(LumaMin, Luma);
			LumaMax = FMath::Max(LumaMax, Luma);
			if (Index > 0)
			{
				double MeanChange = 0.0, ChangedPercent = 0.0;
				CompareFrames(Cells[Index - 1], Cells[Index], MeanChange, ChangedPercent);
				ChangedPercents.Add(MakeShared<FJsonValueNumber>(ChangedPercent));
				MeanChanges.Add(MakeShared<FJsonValueNumber>(MeanChange));
				ChangedSum += ChangedPercent;
				ChangedMax = FMath::Max(ChangedMax, ChangedPercent);
			}
		}
		Summary->SetArrayField(TEXT("consecutive_changed_pixel_percent"), ChangedPercents);
		Summary->SetArrayField(TEXT("consecutive_mean_channel_change"), MeanChanges);
		Summary->SetNumberField(TEXT("change_threshold"), ChangeThreshold);
		Summary->SetNumberField(TEXT("mean_changed_pixel_percent"), ChangedSum / (Cells.Num() - 1));
		Summary->SetNumberField(TEXT("max_changed_pixel_percent"), ChangedMax);
		Summary->SetNumberField(TEXT("region_mean_luma_range"), LumaMax - LumaMin);
		// A still scene changes ~0.001% of pixels past the threshold (AA/dither); a visible pulse, flicker
		// or glitch changes whole percents.
		const bool bMotion = ChangedMax >= 0.5;
		Summary->SetBoolField(TEXT("motion_detected"), bMotion);
		if (!bMotion)
		{
			Summary->SetStringField(TEXT("motion_note"), TEXT("The captured region barely changes between frames: the effect is static, too subtle, off-screen, culled, or the spacing is aliased with its period."));
		}

		// Sheet: up to 4 columns, cells in capture order, 4 px dark gutters.
		const int32 Columns = FMath::Min(4, Cells.Num());
		const int32 Rows = FMath::DivideAndRoundUp(Cells.Num(), Columns);
		FIntPoint Cell(0, 0);
		for (const FIntPoint& S : CellSizes) Cell = FIntPoint(FMath::Max(Cell.X, S.X), FMath::Max(Cell.Y, S.Y));
		const int32 Gutter = 4;
		const FIntPoint SheetSize(Columns * Cell.X + (Columns + 1) * Gutter, Rows * Cell.Y + (Rows + 1) * Gutter);
		TArray<FColor> Sheet;
		Sheet.Init(FColor(16, 16, 16, 255), SheetSize.X * SheetSize.Y);
		for (int32 Index = 0; Index < Cells.Num(); ++Index)
		{
			const FIntPoint Origin(Gutter + (Index % Columns) * (Cell.X + Gutter), Gutter + (Index / Columns) * (Cell.Y + Gutter));
			for (int32 Y = 0; Y < CellSizes[Index].Y; ++Y)
			{
				for (int32 X = 0; X < CellSizes[Index].X; ++X)
				{
					Sheet[(Origin.Y + Y) * SheetSize.X + Origin.X + X] = Cells[Index][Y * CellSizes[Index].X + X];
				}
			}
		}
		const FString SheetPath = FPaths::ProjectSavedDir() / TEXT("VFXForge") / TEXT("Screenshots") / FString::Printf(TEXT("%s_sheet.png"), *Prefix);
		int64 SheetBytes = 0;
		FString SheetError;
		if (VFXForgeViewportImage::WriteOpaquePng(Sheet, SheetSize, SheetPath, SheetBytes, SheetError))
		{
			Summary->SetStringField(TEXT("contact_sheet_path"), SheetPath);
			Summary->SetNumberField(TEXT("contact_sheet_columns"), Columns);
		}
		else
		{
			Summary->SetStringField(TEXT("contact_sheet_error"), SheetError);
		}
	}

	void Fail(const FString& Reason) { Finish(true, Reason); }
	void Finish(bool bInFailed, const FString& Reason)
	{
		bFailed = bInFailed;
		bTerminal = true;
		FailureReason = Reason;
		if (!bFailed)
		{
			BuildSummary();
		}
		Cells.Empty();
		if (State)
		{
			State->Restore();
			bRestored = true;
		}
	}

	TWeakObjectPtr<UWorld> World;
	FString ClientIdentity;
	TUniquePtr<FViewportCaptureState> State;
	FString Id;
	FString Prefix;
	int32 WarmupFrames = 30;
	int32 FramesBetweenCaptures = 30;
	FRealtimeCaptureOptions Options;
	int32 ObservedFrames = 0;
	double FirstCaptureSeconds = 0.0;
	double LastCaptureSeconds = 0.0;
	FIntPoint FrameSize = FIntPoint::ZeroValue;
	FIntRect CropRect;
	bool bCropped = false;
	TArray<TArray<FColor>> Cells;
	TArray<FIntPoint> CellSizes;
	TSharedPtr<FJsonObject> SurfaceFacing;
	TSharedPtr<FJsonObject> Summary;
	TArray<TSharedPtr<FJsonObject>> Frames;
	TWeakObjectPtr<AActor> TargetActor;
	bool bTerminal = false;
	bool bFailed = false;
	bool bRestored = false;
	FString FailureReason;
};

TUniquePtr<FRealtimeViewportCaptureSequence> GRealtimeViewportCaptureSequence;

TArray<TSharedPtr<FJsonValue>> LoadedBlueprintErrors()
{
    TArray<TSharedPtr<FJsonValue>> Errors;
    for (TObjectIterator<UBlueprint> It; It; ++It)
        if (!It->HasAnyFlags(RF_ClassDefaultObject) && It->Status == BS_Error)
            Errors.Add(MakeShared<FJsonValueString>(It->GetPathName()));
    return Errors;
}

// PIE runtime capture. Read/capture/fact telemetry only: no frame is judged, and the clip is
// assembled outside the engine from the PNG files and manifest written here.
class FPIEViewportCaptureSequence final : public FTickableEditorObject
{
public:
	struct FOptions
	{
		int32 WarmupFrames = 30;
		int32 BetweenFrames = 30;
		int32 FrameCount = 2;
		TArray<double> CaptureTimesSeconds; // If non-empty, drives capture by PIE world time.
		bool bAbsoluteWorldTime = false;    // Capture times measure UWorld::GetTimeSeconds instead of time since the viewport became ready.
		double ReplayDuration = 0.0;
		double MaxDurationSeconds = 30.0;
		double FixedTimestepFps = 0.0;      // 0 keeps the editor's real clock.
		bool bDisableBackgroundThrottle = false;
		double WallBudgetSeconds = 600.0;
	};

	static constexpr int32 MaxFrames = 240;
	static constexpr int32 LegacyFrames = 2;

	FPIEViewportCaptureSequence(FLevelEditorViewportClient& InClient, UWorld& InEditorWorld, FString InId, FString InPrefix, FString InActorLabel, FOptions InOptions)
		: EditorWorld(&InEditorWorld)
		, ClientIdentity(ViewportIdentity(InClient))
		, State(MakeUnique<FViewportCaptureState>(InClient))
		, Id(MoveTemp(InId))
		, Prefix(MoveTemp(InPrefix))
		, ActorLabel(MoveTemp(InActorLabel))
		, Options(MoveTemp(InOptions))
		, TargetFrameCount(Options.CaptureTimesSeconds.IsEmpty() ? FMath::Clamp(Options.FrameCount, 1, MaxFrames) : Options.CaptureTimesSeconds.Num())
		, WallStartSeconds(FPlatformTime::Seconds())
	{
		// Long or fixed-step runs get their own folder and manifest; the legacy two-frame
		// call keeps writing <prefix>_NN.png beside earlier screenshots.
		bOwnFolder = TargetFrameCount > LegacyFrames || Options.FixedTimestepFps > 0.0;
		const FString Root = FPaths::ProjectSavedDir() / TEXT("VFXForge") / TEXT("Screenshots");
		OutputDirectory = bOwnFolder ? Root / FString::Printf(TEXT("%s_%s"), *Prefix, *Id) : Root;
		GEditor->SelectNone(false, true);
		InClient.SetGameView(true);
		InClient.SetRealtime(true);
		InClient.EngineShowFlags.SetGrid(false); InClient.EngineShowFlags.SetBounds(false);
		// BillboardSprites is a render show-flag used by Niagara sprite renderers in PIE,
		// not merely an editor icon flag. GameView already hides editor billboards.
		InClient.EngineShowFlags.SetBillboardSprites(true); InClient.EngineShowFlags.SetModeWidgets(false);
		InClient.EngineShowFlags.SetSelectionOutline(false); InClient.EngineShowFlags.SetCompositeEditorPrimitives(false);
		InClient.EngineShowFlags.SetMotionBlur(false);
		// Armed before PIE starts so BeginPlay and every later tick share the same clock.
		Clock = MakeUnique<FVFXForgeScopedCaptureClock>(Options.FixedTimestepFps, Options.bDisableBackgroundThrottle);
	}
	~FPIEViewportCaptureSequence() override
	{
		Cancel(TEXT("PIE capture session destroyed."));
		// The clock guard restores itself even when PIE has not finished ending yet.
		Clock.Reset();
	}
	virtual void Tick(float) override
	{
		if (bTerminal) return;
		FLevelEditorViewportClient* Client = ResolveClient();
		if (!GEditor || !Client || !Client->Viewport) { BeginFinish(true, TEXT("Editor or selected viewport became unavailable.")); return; }
		if (bEndingPIE)
		{
			if (!GEditor->PlayWorld) CompleteRestore();
			else if (++EndWaitTicks > 600) { Failure = TEXT("Timed out waiting for PIE to end."); bFailed = true; CompleteRestore(); }
			return;
		}
		if (!bStartupRequested)
		{
			if (GEditor->IsTransactionActive() || GEditor->IsPlaySessionRequestQueued())
			{ BeginFinish(true, TEXT("Editor became busy before capture startup.")); return; }
			BlueprintErrors = LoadedBlueprintErrors();
			if (!BlueprintErrors.IsEmpty())
			{ BeginFinish(true, TEXT("BLUEPRINT_COMPILE_ERRORS: fix listed Blueprints before capture.")); return; }
			bStartupRequested = true;
			{
				// Queue AND consume in this tick: a guard around PlayMap alone
				// expires before Unreal processes the deferred request/dialog.
				TGuardValue<bool> Unattended(GIsRunningUnattendedScript, true);
				GEditor->PlayMap(&State->CameraLocation, &State->CameraRotation, -1, 0, false);
				if (GEditor->IsPlaySessionRequestQueued()) GEditor->StartQueuedPlaySessionRequest();
			}
			BlueprintErrors = LoadedBlueprintErrors();
			if (!BlueprintErrors.IsEmpty())
			{ BeginFinish(true, TEXT("BLUEPRINT_COMPILE_ERRORS: capture aborted after unattended startup.")); return; }
			if (!GEditor->PlayWorld && !GEditor->IsPlaySessionRequestQueued())
			{ BeginFinish(true, TEXT("PIE_START_REJECTED: the editor did not start PIE.")); return; }
		}
		if (FPlatformTime::Seconds() - WallStartSeconds > Options.WallBudgetSeconds)
		{
			BeginFinish(true, FString::Printf(TEXT("PIE capture exceeded %.0f s wall time (captured %d/%d frames)."), Options.WallBudgetSeconds, Frames.Num(), TargetFrameCount));
			return;
		}
		if (!GEditor->PlayWorld)
		{
			if (bPIEStarted)
			{
				BeginFinish(true, FString::Printf(TEXT("PIE ended externally at world %.3fs."), RuntimeWorldSeconds));
				return;
			}
			if (++StartupTicks > 600) BeginFinish(true, TEXT("PIE world did not start."));
			return;
		}
		bPIEStarted = true;
		UWorld* PIEWorld = GEditor->PlayWorld;
		RuntimeWorldSeconds = PIEWorld->GetTimeSeconds();
		// PIE window size comes from the editor's LevelEditorPlaySettings INI.
		// Wait for several consecutive valid viewport sizes before starting the clock.
		if (!bViewportReady)
		{
			UGameViewportClient* GameViewportClient = PIEWorld->GetGameViewport();
			FViewport* GameViewport = GameViewportClient ? GameViewportClient->Viewport : nullptr;
			const FIntPoint Size = GameViewport ? GameViewport->GetSizeXY() : FIntPoint::ZeroValue;
			if (Size.X < 64 || Size.Y < 64)
			{
				StableViewportTicks = 0;
				if (++ViewportWaitTicks > 300)
				{
					BeginFinish(true, FString::Printf(TEXT("PIE viewport %dx%d below minimum 64x64 after timeout."), Size.X, Size.Y));
				}
				return;
			}
			if (++StableViewportTicks < 5) return;
			bViewportReady = true;
			ViewportReadyWorldSeconds = RuntimeWorldSeconds;
			RuntimeFrames = 0;
			if (GameViewportClient)
			{
				GameViewportClient->EngineShowFlags.SetMotionBlur(false);
			}
		}
		if (Options.ReplayDuration > 0.0)
		{
			// The replay owns game screenshots. Never invalidate or read back the
			// editor viewport while its HighResShot is pending.
			++RuntimeFrames;
			if (RuntimeWorldSeconds >= Options.ReplayDuration) BeginFinish(false, FString());
			return;
		}
		Client->SetRealtime(true); Client->RequestRealTimeFrames(1); Client->Viewport->Invalidate();
		++RuntimeFrames;
		const double ElapsedWorldSeconds = FMath::Max(0.0, RuntimeWorldSeconds - ViewportReadyWorldSeconds);
		const double ScheduleClock = Options.bAbsoluteWorldTime ? RuntimeWorldSeconds : ElapsedWorldSeconds;
		if (!Options.CaptureTimesSeconds.IsEmpty())
		{
			// Half a fixed step of tolerance absorbs float accumulation in fixed-step world time.
			const double Tolerance = Options.FixedTimestepFps > 0.0 ? 0.5 / Options.FixedTimestepFps : 1.e-6;
			if (Frames.Num() < Options.CaptureTimesSeconds.Num() && ScheduleClock + Tolerance >= Options.CaptureTimesSeconds[Frames.Num()])
			{
				Capture(*PIEWorld, ElapsedWorldSeconds, Options.CaptureTimesSeconds[Frames.Num()]);
			}
		}
		else
		{
			const int32 CaptureAt = Options.WarmupFrames + Frames.Num() * Options.BetweenFrames;
			if (RuntimeFrames >= CaptureAt && Frames.Num() < TargetFrameCount) Capture(*PIEWorld, ElapsedWorldSeconds, -1.0);
		}
		if (bTerminal || bEndingPIE) return;
		if (Frames.Num() >= TargetFrameCount) BeginFinish(false, FString());
		else if (ElapsedWorldSeconds > Options.MaxDurationSeconds) BeginFinish(true, FString::Printf(TEXT("PIE capture timed out after %.2fs world time (captured %d/%d frames)."), ElapsedWorldSeconds, Frames.Num(), TargetFrameCount));
	}
	virtual bool IsTickable() const override { return !bTerminal; }
	virtual TStatId GetStatId() const override { return TStatId(); }
	bool IsTerminal() const { return bTerminal; }
	void Cancel(const FString& Reason) { if (!bTerminal) BeginFinish(true, Reason); }
	TSharedRef<FJsonObject> ToJson() const
	{
		auto R=MakeShared<FJsonObject>(); R->SetBoolField(TEXT("success"),!bFailed); R->SetStringField(TEXT("sequence_id"),Id);
		R->SetStringField(TEXT("status"),bFailed?TEXT("failed"):(bTerminal?TEXT("complete"):TEXT("running")));
		R->SetArrayField(TEXT("blueprint_compile_errors"),BlueprintErrors);
		R->SetStringField(TEXT("modal_policy"),TEXT("scoped_unattended_startup_abort_on_blueprint_errors"));
		R->SetNumberField(TEXT("runtime_frames"),RuntimeFrames); R->SetBoolField(TEXT("restored_state"),bTerminal&&bRestored);
		R->SetStringField(TEXT("mode"),Options.ReplayDuration>0.0?TEXT("replay_only"):TEXT("capture"));
		R->SetNumberField(TEXT("runtime_world_seconds"),RuntimeWorldSeconds);
		R->SetStringField(TEXT("timing_mode"), Options.CaptureTimesSeconds.IsEmpty() ? TEXT("editor_frames") : TEXT("world_time_seconds"));
		R->SetStringField(TEXT("time_reference"), Options.bAbsoluteWorldTime ? TEXT("world") : TEXT("viewport_ready"));
		R->SetNumberField(TEXT("viewport_ready_world_seconds"), ViewportReadyWorldSeconds);
		R->SetNumberField(TEXT("target_frame_count"), TargetFrameCount);
		R->SetNumberField(TEXT("fixed_timestep_fps"), Options.FixedTimestepFps);
		const bool bClockLive = Clock.IsValid() && !bTerminal;
		R->SetBoolField(TEXT("fixed_timestep_applied"), bClockLive ? Clock->IsFixedStepApplied() : bFixedStepWasApplied);
		R->SetBoolField(TEXT("background_throttle_bypassed"), bClockLive ? Clock->IsThrottleBypassed() : bThrottleWasBypassed);
		R->SetBoolField(TEXT("background_throttle_setting_was_enabled"), bClockLive ? Clock->WasThrottleEnabled() : bThrottleSettingWasEnabled);
		R->SetBoolField(TEXT("clock_restored"), !Clock.IsValid() || (!Clock->IsFixedStepApplied() && !Clock->IsThrottleBypassed()));
		R->SetStringField(TEXT("output_directory"), OutputDirectory);
		if (!ManifestPath.IsEmpty()) R->SetStringField(TEXT("manifest_path"), ManifestPath);
		R->SetStringField(TEXT("timing_scope"), Options.FixedTimestepFps > 0.0
			? TEXT("Fixed engine step: each tick advances world time by exactly 1/fixed_timestep_fps regardless of wall time. Each PNG is the backbuffer rendered at the end of the tick whose resulting world time is reported.")
			: TEXT("Real editor clock: world time per tick follows wall time and editor throttling. Compare world_delta_seconds before treating frames as evenly spaced."));
		R->SetStringField(TEXT("particle_count_scope"), TEXT("CPU counts read the simulation buffer; GPU counts are readback values that may lag a few frames."));
		TArray<TSharedPtr<FJsonValue>> V; for(auto& F:Frames)V.Add(MakeShared<FJsonValueObject>(F)); R->SetArrayField(TEXT("frames"),V);
		if(!Failure.IsEmpty())R->SetStringField(TEXT("failure_reason"),Failure); return R;
	}
private:
	FLevelEditorViewportClient* ResolveClient() const
	{
		FLevelEditorViewportClient* Client = FindPerspectiveLevelViewportForWorld(EditorWorld.Get());
		return Client && ViewportIdentity(*Client) == ClientIdentity ? Client : nullptr;
	}
	FString FramePath(const int32 Index) const
	{
		return bOwnFolder
			? OutputDirectory / FString::Printf(TEXT("frame_%03d.png"), Index)
			: OutputDirectory / FString::Printf(TEXT("%s_%02d.png"), *Prefix, Index);
	}
	static TSharedRef<FJsonObject> DescribeComponent(UNiagaraComponent& C)
	{
		const auto B = C.CalcBounds(C.GetComponentTransform());
		auto CJ = MakeShared<FJsonObject>();
		CJ->SetStringField(TEXT("component_name"), C.GetName());
		CJ->SetStringField(TEXT("asset_path"), C.GetAsset() ? C.GetAsset()->GetPathName() : TEXT(""));
		CJ->SetBoolField(TEXT("active"), C.IsActive());
		CJ->SetBoolField(TEXT("visible"), C.IsVisible());
		CJ->SetNumberField(TEXT("bounds_extent_x"), B.BoxExtent.X);
		CJ->SetNumberField(TEXT("bounds_extent_y"), B.BoxExtent.Y);
		CJ->SetNumberField(TEXT("bounds_extent_z"), B.BoxExtent.Z);
		int64 Particles = 0;
		bool bInstance = false;
		TArray<TSharedPtr<FJsonValue>> Emitters;
		if (FNiagaraSystemInstanceControllerConstPtr Ctrl = C.GetSystemInstanceController())
		{
			if (FNiagaraSystemInstance* Inst = Ctrl->GetSystemInstance_Unsafe())
			{
				bInstance = true;
				CJ->SetStringField(TEXT("system_execution_state"), VFXForgeExecutionStateName(Inst->GetActualExecutionState()));
				CJ->SetNumberField(TEXT("system_age_seconds"), Inst->GetAge());
				for (const TSharedRef<FNiagaraEmitterInstance, ESPMode::ThreadSafe>& Em : Inst->GetEmitters())
				{
					const bool bGpu = VFXForgeEmitterIsGpu(*Em);
					const int32 Count = Em->GetNumParticles();
					Particles += Count;
					auto EJ = MakeShared<FJsonObject>();
					EJ->SetStringField(TEXT("emitter_name"), Em->GetEmitterHandle().GetName().ToString());
					EJ->SetStringField(TEXT("sim_target"), bGpu ? TEXT("gpu") : TEXT("cpu"));
					EJ->SetNumberField(TEXT("particle_count"), Count);
					EJ->SetStringField(TEXT("count_source"), bGpu ? TEXT("gpu_readback_may_lag") : TEXT("cpu_buffer"));
					EJ->SetStringField(TEXT("execution_state"), VFXForgeEmitterStateName(*Em));
					Emitters.Add(MakeShared<FJsonValueObject>(EJ));
				}
			}
		}
		CJ->SetBoolField(TEXT("system_instance_present"), bInstance);
		CJ->SetNumberField(TEXT("particle_count"), static_cast<double>(Particles));
		CJ->SetArrayField(TEXT("emitters"), Emitters);
		return CJ;
	}
	void Capture(UWorld& World, double ElapsedWorldSeconds, double ScheduledWorldSeconds)
	{
		const FString Path = FramePath(Frames.Num());
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path),true); FIntPoint Size; int64 Bytes=0; FString Error;
		UGameViewportClient* GameViewportClient=World.GetGameViewport();
		FViewport* GameViewport=GameViewportClient?GameViewportClient->Viewport:nullptr;
		if(!GameViewport){Finish(true,TEXT("PIE world has no game viewport/backbuffer."));return;}
		GameViewportClient->EngineShowFlags.SetMotionBlur(false);
		if(!WriteViewportPng(*GameViewport,Path,Size,Bytes,Error)){Finish(true,Error);return;}
		auto F=MakeShared<FJsonObject>(); F->SetNumberField(TEXT("index"),Frames.Num()); F->SetNumberField(TEXT("runtime_frame"),RuntimeFrames);
		F->SetNumberField(TEXT("world_time_seconds"),World.GetTimeSeconds());
		F->SetNumberField(TEXT("world_delta_seconds"),World.GetDeltaSeconds());
		F->SetNumberField(TEXT("elapsed_world_seconds"), ElapsedWorldSeconds);
		F->SetNumberField(TEXT("wall_seconds_since_start"), FPlatformTime::Seconds() - WallStartSeconds);
		F->SetBoolField(TEXT("editor_has_focus"), FApp::HasFocus());
		F->SetBoolField(TEXT("fixed_timestep_active"), FApp::UseFixedTimeStep());
		if (ScheduledWorldSeconds >= 0.0) F->SetNumberField(TEXT("scheduled_world_seconds"), ScheduledWorldSeconds);
		F->SetStringField(TEXT("world_package"),World.GetOutermost()->GetName());
		F->SetStringField(TEXT("file_path"),Path); F->SetNumberField(TEXT("file_size_bytes"),Bytes);
		F->SetNumberField(TEXT("width"), Size.X); F->SetNumberField(TEXT("height"), Size.Y);
		F->SetStringField(TEXT("viewport_identity"),FString::Printf(TEXT("pie_game_%p"),GameViewport));
		AActor* Found=nullptr;
		if (!ActorLabel.IsEmpty())
		{
			for (TActorIterator<AActor> It(&World); It; ++It)
			{
				if (It->GetActorLabel() == ActorLabel || It->GetName() == ActorLabel) { Found = *It; break; }
			}
			// After DestroyActor the label is gone; keep capturing and say so.
			F->SetBoolField(TEXT("target_actor_found"), Found != nullptr);
		}
		if (Found)
		{
			F->SetStringField(TEXT("actor_class"), Found->GetClass()->GetName());
			F->SetBoolField(TEXT("actor_pending_kill"), !IsValid(Found) || Found->IsActorBeingDestroyed());
			TArray<UNiagaraComponent*> NiagaraComponents;
			if (ANiagaraActor* N = Cast<ANiagaraActor>(Found))
			{
				if (UNiagaraComponent* C = N->GetNiagaraComponent()) NiagaraComponents.Add(C);
			}
			else
			{
				Found->GetComponents<UNiagaraComponent>(NiagaraComponents);
			}
			F->SetNumberField(TEXT("niagara_component_count"), NiagaraComponents.Num());
			UNiagaraComponent* Primary = nullptr;
			TArray<TSharedPtr<FJsonValue>> CompArray;
			for (UNiagaraComponent* C : NiagaraComponents)
			{
				if (!C) continue;
				if (!Primary || (!Primary->IsActive() && C->IsActive())) Primary = C;
				CompArray.Add(MakeShared<FJsonValueObject>(DescribeComponent(*C)));
			}
			F->SetArrayField(TEXT("niagara_components"), CompArray);
			if (Primary)
			{
				const auto B = Primary->CalcBounds(Primary->GetComponentTransform());
				F->SetBoolField(TEXT("niagara_active"), Primary->IsActive());
				F->SetBoolField(TEXT("niagara_visible"), Primary->IsVisible());
				F->SetNumberField(TEXT("niagara_bounds_extent_x"), B.BoxExtent.X);
				F->SetNumberField(TEXT("niagara_bounds_extent_y"), B.BoxExtent.Y);
				F->SetNumberField(TEXT("niagara_bounds_extent_z"), B.BoxExtent.Z);
			}
		}
		Frames.Add(F);
	}
	void Finish(bool Failed,const FString& Reason){ BeginFinish(Failed, Reason); }
	void BeginFinish(bool Failed,const FString& Reason)
	{
		bFailed=Failed; Failure=Reason; bEndingPIE=true;
		if(GEditor&&GEditor->PlayWorld) GEditor->RequestEndPlayMap(); else CompleteRestore();
	}
	void CompleteRestore()
	{
		if (Clock)
		{
			bFixedStepWasApplied = Clock->IsFixedStepApplied();
			bThrottleWasBypassed = Clock->IsThrottleBypassed();
			bThrottleSettingWasEnabled = Clock->WasThrottleEnabled();
			Clock->Restore();
		}
		if(State){State->Restore();bRestored=true;}
		bTerminal=true;bEndingPIE=false;
		WriteManifest();
	}
	void WriteManifest()
	{
		if (!bOwnFolder || Frames.IsEmpty()) return;
		FString Text;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
		if (FJsonSerializer::Serialize(ToJson(), Writer))
		{
			const FString Path = OutputDirectory / TEXT("pie_sequence_manifest.json");
			if (FFileHelper::SaveStringToFile(Text, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)) ManifestPath = Path;
		}
	}
	TWeakObjectPtr<UWorld> EditorWorld; FString ClientIdentity; TUniquePtr<FViewportCaptureState> State; FString Id,Prefix,ActorLabel;
	FOptions Options; TUniquePtr<FVFXForgeScopedCaptureClock> Clock;
	bool bStartupRequested=false; TArray<TSharedPtr<FJsonValue>> BlueprintErrors;
	int32 TargetFrameCount=2,StartupTicks=0,StableViewportTicks=0,ViewportWaitTicks=0,RuntimeFrames=0,EndWaitTicks=0;
	TArray<TSharedPtr<FJsonObject>> Frames;
	bool bPIEStarted=false,bViewportReady=false,bTerminal=false,bFailed=false,bRestored=false,bEndingPIE=false,bOwnFolder=false;
	bool bFixedStepWasApplied=false,bThrottleWasBypassed=false,bThrottleSettingWasEnabled=false;
	FString Failure,OutputDirectory,ManifestPath;
	double WallStartSeconds=0.0,RuntimeWorldSeconds=0.0,ViewportReadyWorldSeconds=0.0;
};
TUniquePtr<FPIEViewportCaptureSequence> GPIECaptureSequence;

void CancelAllCaptureSequences()
{
	if (GRealtimeViewportCaptureSequence) GRealtimeViewportCaptureSequence->Cancel(TEXT("Forge capture cancelled."));
	if (GPIECaptureSequence) GPIECaptureSequence->Cancel(TEXT("Forge PIE capture cancelled."));
	GRealtimeViewportCaptureSequence.Reset();
	GPIECaptureSequence.Reset();
}

bool ReadOptionalXYZ(
	const TSharedPtr<FJsonObject>& Input,
	const TCHAR* Field,
	FVector& InOutValue,
	bool& bOutProvided,
	TSharedPtr<FJsonObject>& OutResult)
{
	bOutProvided = false;
	if (!Input->HasField(Field))
	{
		return true;
	}

	const TSharedPtr<FJsonObject>* Object = nullptr;
	if (!Input->TryGetObjectField(Field, Object) || !Object || !Object->IsValid())
	{
		OutResult = MakeSceneInputError(FString::Printf(TEXT("%s must be an object."), Field));
		return false;
	}

	double X = InOutValue.X;
	double Y = InOutValue.Y;
	double Z = InOutValue.Z;
	if (((*Object)->HasField(TEXT("x")) && !(*Object)->TryGetNumberField(TEXT("x"), X))
		|| ((*Object)->HasField(TEXT("y")) && !(*Object)->TryGetNumberField(TEXT("y"), Y))
		|| ((*Object)->HasField(TEXT("z")) && !(*Object)->TryGetNumberField(TEXT("z"), Z))
		|| !FMath::IsFinite(X) || !FMath::IsFinite(Y) || !FMath::IsFinite(Z))
	{
		OutResult = MakeSceneInputError(FString::Printf(TEXT("%s.x, %s.y, and %s.z must be finite numbers when provided."), Field, Field, Field));
		return false;
	}

	InOutValue = FVector(X, Y, Z);
	bOutProvided = true;
	return true;
}
}

bool ReadOptionalRotation(
	const TSharedPtr<FJsonObject>& Input,
	const TCHAR* Field,
	FRotator& InOutValue,
	bool& bOutProvided,
	TSharedPtr<FJsonObject>& OutResult)
{
	bOutProvided = false;
	if (!Input->HasField(Field))
	{
		return true;
	}

	const TSharedPtr<FJsonObject>* Object = nullptr;
	if (!Input->TryGetObjectField(Field, Object) || !Object || !Object->IsValid())
	{
		OutResult = MakeSceneInputError(FString::Printf(TEXT("%s must be an object."), Field));
		return false;
	}

	double Pitch = InOutValue.Pitch;
	double Yaw = InOutValue.Yaw;
	double Roll = InOutValue.Roll;
	if (((*Object)->HasField(TEXT("pitch")) && !(*Object)->TryGetNumberField(TEXT("pitch"), Pitch))
		|| ((*Object)->HasField(TEXT("yaw")) && !(*Object)->TryGetNumberField(TEXT("yaw"), Yaw))
		|| ((*Object)->HasField(TEXT("roll")) && !(*Object)->TryGetNumberField(TEXT("roll"), Roll))
		|| !FMath::IsFinite(Pitch) || !FMath::IsFinite(Yaw) || !FMath::IsFinite(Roll))
	{
		OutResult = MakeSceneInputError(FString::Printf(TEXT("%s.pitch, %s.yaw, and %s.roll must be finite numbers when provided."), Field, Field, Field));
		return false;
	}

	InOutValue = FRotator(Pitch, Yaw, Roll);
	bOutProvided = true;
	return true;
}

// ---------------------------------------------------------------------------
// Internal helpers
// ---------------------------------------------------------------------------

TSharedRef<FJsonObject> FVFXForgeSceneOperations::MakeError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> R = MakeShared<FJsonObject>();
	R->SetBoolField(TEXT("success"), false);
	R->SetStringField(TEXT("error_code"), Code);
	R->SetStringField(TEXT("error_message"), Message);
	return R;
}

void FVFXForgeSceneOperations::CancelCaptureSequences()
{
	CancelAllCaptureSequences();
}

UWorld* FVFXForgeSceneOperations::GetEditorWorld(TSharedPtr<FJsonObject>& OutError)
{
	if (!GEditor)
	{
		OutError = MakeError(TEXT("NO_EDITOR"), TEXT("GEditor is not available."));
		return nullptr;
	}
	UWorld* World = GEditor->GetEditorWorldContext().World();
	if (!World)
	{
		OutError = MakeError(TEXT("NO_WORLD"), TEXT("No editor world is currently active."));
	}
	return World;
}

AActor* FVFXForgeSceneOperations::FindActorByLabel(UWorld* World, const FString& Label)
{
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (It->GetActorLabel().Equals(Label, ESearchCase::IgnoreCase))
		{
			return *It;
		}
	}
	return nullptr;
}

TSharedRef<FJsonObject> FVFXForgeSceneOperations::ActorToJson(const AActor* Actor)
{
	TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
	Obj->SetStringField(TEXT("label"), Actor->GetActorLabel());
	Obj->SetStringField(TEXT("actor_path"), Actor->GetPathName());
	Obj->SetStringField(TEXT("class"), Actor->GetClass()->GetName());
	FVector Loc = Actor->GetActorLocation();
	FRotator Rot = Actor->GetActorRotation();
	FVector Scale = Actor->GetActorScale3D();
	TSharedRef<FJsonObject> LocObj = MakeShared<FJsonObject>();
	LocObj->SetNumberField(TEXT("x"), Loc.X);
	LocObj->SetNumberField(TEXT("y"), Loc.Y);
	LocObj->SetNumberField(TEXT("z"), Loc.Z);
	TSharedRef<FJsonObject> RotObj = MakeShared<FJsonObject>();
	RotObj->SetNumberField(TEXT("pitch"), Rot.Pitch);
	RotObj->SetNumberField(TEXT("yaw"), Rot.Yaw);
	RotObj->SetNumberField(TEXT("roll"), Rot.Roll);
	TSharedRef<FJsonObject> ScaleObj = MakeShared<FJsonObject>();
	ScaleObj->SetNumberField(TEXT("x"), Scale.X);
	ScaleObj->SetNumberField(TEXT("y"), Scale.Y);
	ScaleObj->SetNumberField(TEXT("z"), Scale.Z);
	Obj->SetObjectField(TEXT("location"), LocObj);
	Obj->SetObjectField(TEXT("rotation"), RotObj);
	Obj->SetObjectField(TEXT("scale"), ScaleObj);
	return Obj;
}

// ---------------------------------------------------------------------------
// spawn_actor
// ---------------------------------------------------------------------------

bool FVFXForgeSceneOperations::SpawnActor(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	TSharedPtr<FJsonObject> Err;
	UWorld* World = GetEditorWorld(Err);
	if (!World) { OutResult = Err; return false; }

	FString ClassName;
	if (!Input.IsValid() || !Input->TryGetStringField(TEXT("class_path"), ClassName) || ClassName.IsEmpty())
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("class_path must be a non-empty string."));
		return false;
	}
	FString ActorLabel;
	if (Input->HasField(TEXT("label")) && !Input->TryGetStringField(TEXT("label"), ActorLabel))
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("label must be a string when provided."));
		return false;
	}

	// Resolve class
	UClass* ActorClass = FindObject<UClass>(nullptr, *ClassName);
	if (!ActorClass)
	{
		ActorClass = LoadObject<UClass>(nullptr, *ClassName);
	}
	if (!ActorClass)
	{
		// fallback: try loading as a blueprint generated class
		UBlueprint* BP = LoadObject<UBlueprint>(nullptr, *ClassName);
		if (BP) ActorClass = BP->GeneratedClass;
	}
	if (!ActorClass || !ActorClass->IsChildOf(AActor::StaticClass()))
	{
		OutResult = MakeError(TEXT("CLASS_NOT_FOUND"), FString::Printf(TEXT("Could not resolve actor class: %s"), *ClassName));
		return false;
	}

	// Location / rotation
	FVector Location = FVector::ZeroVector;
	FRotator Rotation = FRotator::ZeroRotator;
	bool bProvided = false;
	if (!ReadOptionalXYZ(Input, TEXT("location"), Location, bProvided, OutResult)
		|| !ReadOptionalRotation(Input, TEXT("rotation"), Rotation, bProvided, OutResult))
	{
		return false;
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* Spawned = World->SpawnActor<AActor>(ActorClass, Location, Rotation, Params);
	if (!Spawned)
	{
		OutResult = MakeError(TEXT("SPAWN_FAILED"), TEXT("World::SpawnActor returned null."));
		return false;
	}
	if (!ActorLabel.IsEmpty())
	{
		Spawned->SetActorLabel(ActorLabel);
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetObjectField(TEXT("actor"), ActorToJson(Spawned));
	return true;
}

// ---------------------------------------------------------------------------
// destroy_actors
// ---------------------------------------------------------------------------

bool FVFXForgeSceneOperations::DestroyActors(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	TSharedPtr<FJsonObject> Err;
	UWorld* World = GetEditorWorld(Err);
	if (!World) { OutResult = Err; return false; }

	TArray<FString> Labels;
	const TArray<TSharedPtr<FJsonValue>>* LabelArray = nullptr;
	if (Input.IsValid() && Input->HasField(TEXT("labels")))
	{
		if (!Input->TryGetArrayField(TEXT("labels"), LabelArray) || !LabelArray)
		{
			OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("labels must be an array of strings."));
			return false;
		}
		for (const TSharedPtr<FJsonValue>& V : *LabelArray)
		{
			FString S;
			if (!V.IsValid() || !V->TryGetString(S) || S.IsEmpty())
			{
				OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("labels must contain only non-empty strings."));
				return false;
			}
			Labels.AddUnique(S);
		}
	}
	else
	{
		FString SingleLabel;
		if (Input.IsValid() && Input->TryGetStringField(TEXT("label"), SingleLabel) && !SingleLabel.IsEmpty())
		{
			Labels.Add(SingleLabel);
		}
	}
	if (Labels.IsEmpty())
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("Provide label (string) or labels (string array)."));
		return false;
	}

	TArray<TSharedPtr<FJsonValue>> Destroyed;
	TArray<TSharedPtr<FJsonValue>> NotFound;
	for (const FString& Label : Labels)
	{
		AActor* Actor = FindActorByLabel(World, Label);
		if (Actor)
		{
			World->DestroyActor(Actor);
			Destroyed.Add(MakeShared<FJsonValueString>(Label));
		}
		else
		{
			NotFound.Add(MakeShared<FJsonValueString>(Label));
		}
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetArrayField(TEXT("destroyed"), Destroyed);
	OutResult->SetArrayField(TEXT("not_found"), NotFound);
	return true;
}

// ---------------------------------------------------------------------------
// find_actors
// ---------------------------------------------------------------------------

bool FVFXForgeSceneOperations::FindActors(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	TSharedPtr<FJsonObject> Err;
	UWorld* World = GetEditorWorld(Err);
	if (!World) { OutResult = Err; return false; }

	FString LabelFilter;
	FString ClassFilter;
	if (Input.IsValid())
	{
		Input->TryGetStringField(TEXT("label_contains"), LabelFilter);
		Input->TryGetStringField(TEXT("class_contains"), ClassFilter);
	}

	TArray<TSharedPtr<FJsonValue>> Results;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* A = *It;
		if (!LabelFilter.IsEmpty() && !A->GetActorLabel().Contains(LabelFilter, ESearchCase::IgnoreCase)) continue;
		if (!ClassFilter.IsEmpty() && !A->GetClass()->GetName().Contains(ClassFilter, ESearchCase::IgnoreCase)) continue;
		Results.Add(MakeShared<FJsonValueObject>(ActorToJson(A)));
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetNumberField(TEXT("count"), Results.Num());
	OutResult->SetArrayField(TEXT("actors"), Results);
	return true;
}

// ---------------------------------------------------------------------------
// set_transform
// ---------------------------------------------------------------------------

bool FVFXForgeSceneOperations::SetTransform(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	TSharedPtr<FJsonObject> Err;
	UWorld* World = GetEditorWorld(Err);
	if (!World) { OutResult = Err; return false; }

	FString Label;
	if (!Input.IsValid() || !Input->TryGetStringField(TEXT("label"), Label) || Label.IsEmpty())
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("label must be a non-empty string."));
		return false;
	}
	AActor* Actor = FindActorByLabel(World, Label);
	if (!Actor)
	{
		OutResult = MakeError(TEXT("ACTOR_NOT_FOUND"), FString::Printf(TEXT("No actor with label '%s'."), *Label));
		return false;
	}

	FVector Location = Actor->GetActorLocation();
	FRotator Rotation = Actor->GetActorRotation();
	FVector Scale = Actor->GetActorScale3D();
	bool bLocationProvided = false;
	bool bRotationProvided = false;
	bool bScaleProvided = false;
	if (!ReadOptionalXYZ(Input, TEXT("location"), Location, bLocationProvided, OutResult)
		|| !ReadOptionalRotation(Input, TEXT("rotation"), Rotation, bRotationProvided, OutResult)
		|| !ReadOptionalXYZ(Input, TEXT("scale"), Scale, bScaleProvided, OutResult))
	{
		return false;
	}
	if (!bLocationProvided && !bRotationProvided && !bScaleProvided)
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("Provide at least one of location, rotation, or scale."));
		return false;
	}
	if (bLocationProvided) Actor->SetActorLocation(Location);
	if (bRotationProvided) Actor->SetActorRotation(Rotation);
	if (bScaleProvided) Actor->SetActorScale3D(Scale);

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetObjectField(TEXT("actor"), ActorToJson(Actor));
	return true;
}

// ---------------------------------------------------------------------------
// get_transform
// ---------------------------------------------------------------------------

bool FVFXForgeSceneOperations::GetTransform(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	TSharedPtr<FJsonObject> Err;
	UWorld* World = GetEditorWorld(Err);
	if (!World) { OutResult = Err; return false; }

	FString Label;
	if (!Input.IsValid() || !Input->TryGetStringField(TEXT("label"), Label) || Label.IsEmpty())
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("label must be a non-empty string."));
		return false;
	}
	AActor* Actor = FindActorByLabel(World, Label);
	if (!Actor)
	{
		OutResult = MakeError(TEXT("ACTOR_NOT_FOUND"), FString::Printf(TEXT("No actor with label '%s'."), *Label));
		return false;
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetObjectField(TEXT("actor"), ActorToJson(Actor));
	return true;
}

// ---------------------------------------------------------------------------
// set_actor_label
// ---------------------------------------------------------------------------

bool FVFXForgeSceneOperations::SetActorLabel(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	TSharedPtr<FJsonObject> Err;
	UWorld* World = GetEditorWorld(Err);
	if (!World) { OutResult = Err; return false; }

	FString Label, NewLabel;
	if (!Input.IsValid()
		|| !Input->TryGetStringField(TEXT("label"), Label) || Label.IsEmpty()
		|| !Input->TryGetStringField(TEXT("new_label"), NewLabel) || NewLabel.IsEmpty())
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("label and new_label must be non-empty strings."));
		return false;
	}
	AActor* Actor = FindActorByLabel(World, Label);
	if (!Actor)
	{
		OutResult = MakeError(TEXT("ACTOR_NOT_FOUND"), FString::Printf(TEXT("No actor with label '%s'."), *Label));
		return false;
	}
	Actor->SetActorLabel(NewLabel);

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("new_label"), Actor->GetActorLabel());
	return true;
}

bool FVFXForgeSceneOperations::SetViewportCamera(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	TSharedPtr<FJsonObject> Error;
	UWorld* World = GetEditorWorld(Error);
	if (!World) { OutResult = Error; return false; }
	FLevelEditorViewportClient* Client = FindPerspectiveLevelViewportForWorld(World);
	if (!Client || !Client->Viewport)
	{
		OutResult = MakeError(TEXT("NO_LEVEL_VIEWPORT"), TEXT("No Perspective Level Editor viewport matches the active editor world."));
		return false;
	}
	const TSharedPtr<FJsonObject>* LocationObject = nullptr;
	if (!Input.IsValid() || !Input->TryGetObjectField(TEXT("location"), LocationObject) || !LocationObject || !LocationObject->IsValid()
		|| !(*LocationObject)->HasField(TEXT("x")) || !(*LocationObject)->HasField(TEXT("y")) || !(*LocationObject)->HasField(TEXT("z")))
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("location must provide finite x, y, and z fields."));
		return false;
	}
	FVector Location = FVector::ZeroVector;
	bool bLocationProvided = false;
	if (!ReadOptionalXYZ(Input, TEXT("location"), Location, bLocationProvided, OutResult)) return false;
	const bool bHasLookAt = Input->HasField(TEXT("look_at"));
	const bool bHasRotation = Input->HasField(TEXT("rotation"));
	if (bHasLookAt == bHasRotation)
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("Provide exactly one of look_at or rotation."));
		return false;
	}
	FRotator Rotation = Client->GetViewRotation();
	if (bHasLookAt)
	{
		const TSharedPtr<FJsonObject>* LookAtObject = nullptr;
		if (!Input->TryGetObjectField(TEXT("look_at"), LookAtObject) || !LookAtObject || !LookAtObject->IsValid()
			|| !(*LookAtObject)->HasField(TEXT("x")) || !(*LookAtObject)->HasField(TEXT("y")) || !(*LookAtObject)->HasField(TEXT("z")))
		{
			OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("look_at must provide finite x, y, and z fields."));
			return false;
		}
		FVector LookAt = FVector::ZeroVector;
		bool bLookAtProvided = false;
		if (!ReadOptionalXYZ(Input, TEXT("look_at"), LookAt, bLookAtProvided, OutResult)) return false;
		const FVector Direction = LookAt - Location;
		if (Direction.IsNearlyZero())
		{
			OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("look_at must differ from location."));
			return false;
		}
		Rotation = Direction.Rotation();
	}
	else
	{
		bool bRotationProvided = false;
		if (!ReadOptionalRotation(Input, TEXT("rotation"), Rotation, bRotationProvided, OutResult)) return false;
	}
	if (Input->HasField(TEXT("horizontal_fov_degrees")))
	{
		double Fov = 0.0;
		if (!Input->TryGetNumberField(TEXT("horizontal_fov_degrees"), Fov) || !FMath::IsFinite(Fov) || Fov < 5.0 || Fov > 170.0)
		{
			OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("horizontal_fov_degrees must be finite and in [5, 170]."));
			return false;
		}
		Client->ViewFOV = static_cast<float>(Fov);
	}
	Client->SetViewLocation(Location);
	Client->SetViewRotation(Rotation);
	Client->Viewport->Invalidate();
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("viewport_identity"), ViewportIdentity(*Client));
	OutResult->SetObjectField(TEXT("location"), MakeShared<FJsonObject>());
	TSharedPtr<FJsonObject> AppliedLocation = OutResult->GetObjectField(TEXT("location"));
	AppliedLocation->SetNumberField(TEXT("x"), Location.X); AppliedLocation->SetNumberField(TEXT("y"), Location.Y); AppliedLocation->SetNumberField(TEXT("z"), Location.Z);
	TSharedRef<FJsonObject> AppliedRotation = MakeShared<FJsonObject>();
	AppliedRotation->SetNumberField(TEXT("pitch"), Rotation.Pitch); AppliedRotation->SetNumberField(TEXT("yaw"), Rotation.Yaw); AppliedRotation->SetNumberField(TEXT("roll"), Rotation.Roll);
	OutResult->SetObjectField(TEXT("rotation"), AppliedRotation);
	OutResult->SetNumberField(TEXT("horizontal_fov_degrees"), Client->ViewFOV);
	return true;
}

// ---------------------------------------------------------------------------
// take_viewport_screenshot
// ---------------------------------------------------------------------------

bool FVFXForgeSceneOperations::TakeViewportScreenshot(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	if (!GEditor || !GEditor->GetEditorWorldContext().World())
	{
		OutResult = MakeError(TEXT("NO_EDITOR_WORLD"), TEXT("No active editor world is available."));
		return false;
	}
	UWorld* World = GEditor->GetEditorWorldContext().World();
	const FString WorldPackage = World->GetOutermost()->GetName();
	FString ExpectedWorldPackage;
	if (Input.IsValid() && Input->TryGetStringField(TEXT("expected_world_package"), ExpectedWorldPackage)
		&& !ExpectedWorldPackage.IsEmpty() && ExpectedWorldPackage != WorldPackage)
	{
		OutResult = MakeError(TEXT("WORLD_PACKAGE_MISMATCH"), FString::Printf(TEXT("Active editor world is %s, expected %s."), *WorldPackage, *ExpectedWorldPackage));
		return false;
	}
	FLevelEditorViewportClient* ViewportClient = FindPerspectiveLevelViewportForWorld(World);
	if (!ViewportClient || !ViewportClient->Viewport)
	{
		OutResult = MakeError(TEXT("NO_LEVEL_VIEWPORT"), TEXT("No Perspective Level Editor viewport matches the active editor world."));
		return false;
	}
	AActor* TargetActor = nullptr;
	FString TargetActorLabel;
	if (Input.IsValid() && Input->TryGetStringField(TEXT("target_actor_label"), TargetActorLabel) && !TargetActorLabel.IsEmpty())
	{
		TargetActor = FindActorByLabel(World, TargetActorLabel);
		if (!TargetActor)
		{
			OutResult = MakeError(TEXT("TARGET_ACTOR_NOT_FOUND"), FString::Printf(TEXT("No actor has label '%s'."), *TargetActorLabel));
			return false;
		}
	}
	FViewportCaptureState State(*ViewportClient);
	auto Restore = [&State]() { State.Restore(); };
	GEditor->SelectNone(false, true);
	ViewportClient->SetGameView(true);
	ViewportClient->SetRealtime(true);
	ViewportClient->EngineShowFlags.SetGrid(false);
	ViewportClient->EngineShowFlags.SetBounds(false);
	ViewportClient->EngineShowFlags.SetBillboardSprites(false);
	ViewportClient->EngineShowFlags.SetModeWidgets(false);
	ViewportClient->EngineShowFlags.SetSelectionOutline(false);
	ViewportClient->EngineShowFlags.SetCompositeEditorPrimitives(false);
	ViewportClient->RequestRealTimeFrames(2);
	ViewportClient->Viewport->Invalidate();
	ViewportClient->Viewport->Draw();
	FlushRenderingCommands();

	// Build output path
	FString SaveDir = FPaths::ProjectSavedDir() / TEXT("VFXForge") / TEXT("Screenshots");
	IFileManager::Get().MakeDirectory(*SaveDir, true);
	FString Filename;
	if (!Input.IsValid() || !Input->TryGetStringField(TEXT("filename"), Filename) || Filename.IsEmpty())
	{
		Filename = FString::Printf(TEXT("capture_%lld.png"), FDateTime::UtcNow().GetTicks());
	}
	if (!Filename.EndsWith(TEXT(".png"), ESearchCase::IgnoreCase))
	{
		Filename += TEXT(".png");
	}
	FString FilePath = SaveDir / Filename;

	FIntPoint Size;
	int64 FileSize = 0;
	FString Error;
	if (!WriteViewportPng(*ViewportClient->Viewport, FilePath, Size, FileSize, Error))
	{
		Restore();
		OutResult = MakeError(TEXT("CAPTURE_FAILED"), Error);
		return false;
	}
	Restore();

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("file_path"), FilePath);
	OutResult->SetNumberField(TEXT("width"), Size.X);
	OutResult->SetNumberField(TEXT("height"), Size.Y);
	OutResult->SetNumberField(TEXT("file_size_bytes"), FileSize);
	OutResult->SetStringField(TEXT("viewport_identity"), ViewportIdentity(*ViewportClient));
	OutResult->SetStringField(TEXT("world_package"), WorldPackage);
	OutResult->SetBoolField(TEXT("overlays_hidden"), true);
	OutResult->SetBoolField(TEXT("restored_state"), true);
	OutResult->SetNumberField(TEXT("selected_actor_count_before"), State.SelectedActors.Num());
	OutResult->SetNumberField(TEXT("selected_actor_count_during_capture"), 0);
	if (TargetActor) OutResult->SetObjectField(TEXT("target_evidence"), BuildTargetCaptureEvidence(TargetActor, *ViewportClient));
	return true;
}

bool FVFXForgeSceneOperations::StartRealtimeViewportCaptureSequence(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	if (GRealtimeViewportCaptureSequence && !GRealtimeViewportCaptureSequence->IsTerminal())
	{
		OutResult = MakeError(TEXT("SEQUENCE_ALREADY_RUNNING"), TEXT("A real-time viewport capture sequence is already running; poll it before starting another."));
		return false;
	}
	// Argument checks first, so bad input is reported the same way with or without a viewport.
	FRealtimeCaptureOptions Options;
	if (Input.IsValid())
	{
		double FrameCount = 3.0;
		if (Input->TryGetNumberField(TEXT("frame_count"), FrameCount) && (!FMath::IsFinite(FrameCount) || FrameCount < 2.0 || FrameCount > 24.0))
		{
			OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("frame_count must be in [2, 24]."));
			return false;
		}
		Options.FrameCount = FMath::RoundToInt(FrameCount);
		double Seconds = 0.0;
		if (Input->TryGetNumberField(TEXT("seconds_between_captures"), Seconds) && (!FMath::IsFinite(Seconds) || Seconds < 0.02 || Seconds > 30.0))
		{
			OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("seconds_between_captures must be in [0.02, 30]."));
			return false;
		}
		Options.SecondsBetweenCaptures = Seconds;
		Input->TryGetBoolField(TEXT("crop_to_target"), Options.bCropToTarget);
		const bool bHasLocation = Input->HasField(TEXT("camera_location"));
		const bool bHasLookAt = Input->HasField(TEXT("camera_look_at"));
		if (bHasLocation != bHasLookAt)
		{
			OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("Give camera_location and camera_look_at together."));
			return false;
		}
		if (bHasLocation)
		{
			FVector Location = FVector::ZeroVector;
			FVector LookAt = FVector::ZeroVector;
			bool bProvided = false;
			if (!ReadOptionalXYZ(Input, TEXT("camera_location"), Location, bProvided, OutResult)
				|| !ReadOptionalXYZ(Input, TEXT("camera_look_at"), LookAt, bProvided, OutResult))
			{
				return false;
			}
			if ((LookAt - Location).IsNearlyZero())
			{
				OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("camera_look_at must differ from camera_location."));
				return false;
			}
			Options.bHasCamera = true;
			Options.CameraLocation = Location;
			Options.CameraRotation = (LookAt - Location).Rotation();
		}
	}

	if (!GEditor || !GEditor->GetEditorWorldContext().World())
	{
		OutResult = MakeError(TEXT("NO_EDITOR_WORLD"), TEXT("No active editor world is available."));
		return false;
	}
	UWorld* World = GEditor->GetEditorWorldContext().World();
	const FString WorldPackage = World->GetOutermost()->GetName();
	FString ExpectedWorldPackage;
	if (Input.IsValid() && Input->TryGetStringField(TEXT("expected_world_package"), ExpectedWorldPackage)
		&& !ExpectedWorldPackage.IsEmpty() && ExpectedWorldPackage != WorldPackage)
	{
		OutResult = MakeError(TEXT("WORLD_PACKAGE_MISMATCH"), FString::Printf(TEXT("Active editor world is %s, expected %s."), *WorldPackage, *ExpectedWorldPackage));
		return false;
	}
	FLevelEditorViewportClient* ViewportClient = FindPerspectiveLevelViewportForWorld(World);
	if (!ViewportClient || !ViewportClient->Viewport)
	{
		OutResult = MakeError(TEXT("NO_LEVEL_VIEWPORT"), TEXT("No Perspective Level Editor viewport matches the active editor world."));
		return false;
	}

	double WarmupValue = 30.0;
	double BetweenValue = 30.0;
	if (Input.IsValid())
	{
		Input->TryGetNumberField(TEXT("warmup_frames"), WarmupValue);
		Input->TryGetNumberField(TEXT("frames_between_captures"), BetweenValue);
	}
	const int32 WarmupFrames = FMath::Clamp(FMath::RoundToInt(WarmupValue), 1, 600);
	const int32 FramesBetweenCaptures = FMath::Clamp(FMath::RoundToInt(BetweenValue), 1, 600);
	FString Prefix;
	if (!Input.IsValid() || !Input->TryGetStringField(TEXT("filename_prefix"), Prefix) || Prefix.IsEmpty())
	{
		Prefix = FString::Printf(TEXT("realtime_capture_%lld"), FDateTime::UtcNow().GetTicks());
	}
	Prefix.ReplaceInline(TEXT("/"), TEXT("_"));
	Prefix.ReplaceInline(TEXT("\\"), TEXT("_"));

	AActor* TargetActor = nullptr;
	FString TargetActorLabel;
	if (Input.IsValid())
	{
		Input->TryGetStringField(TEXT("target_actor_label"), TargetActorLabel);
		if (TargetActorLabel.IsEmpty()) Input->TryGetStringField(TEXT("niagara_actor_label"), TargetActorLabel);
	}
	if (!TargetActorLabel.IsEmpty())
	{
		TargetActor = FindActorByLabel(World, TargetActorLabel);
		if (!TargetActor)
		{
			OutResult = MakeError(TEXT("TARGET_ACTOR_NOT_FOUND"), FString::Printf(TEXT("No actor has label '%s'."), *TargetActorLabel));
			return false;
		}
	}

	Options.WarmupFrames = WarmupFrames;
	Options.FramesBetweenCaptures = FramesBetweenCaptures;

	const FString SequenceId = FString::Printf(TEXT("realtime_viewport_%lld"), FDateTime::UtcNow().GetTicks());
	GRealtimeViewportCaptureSequence = MakeUnique<FRealtimeViewportCaptureSequence>(*ViewportClient, *World, SequenceId, Prefix, Options, TargetActor);
	OutResult = GRealtimeViewportCaptureSequence->ToJson();
	return true;
}

bool FVFXForgeSceneOperations::GetRealtimeViewportCaptureSequence(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	if (!GRealtimeViewportCaptureSequence)
	{
		OutResult = MakeError(TEXT("NO_SEQUENCE"), TEXT("No real-time viewport capture sequence exists."));
		return false;
	}
	FString SequenceId;
	if (!Input.IsValid() || !Input->TryGetStringField(TEXT("sequence_id"), SequenceId) || SequenceId.IsEmpty())
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("sequence_id is required."));
		return false;
	}
	const TSharedRef<FJsonObject> Status = GRealtimeViewportCaptureSequence->ToJson();
	FString CurrentId;
	Status->TryGetStringField(TEXT("sequence_id"), CurrentId);
	if (CurrentId != SequenceId)
	{
		OutResult = MakeError(TEXT("SEQUENCE_NOT_FOUND"), FString::Printf(TEXT("No real-time capture sequence has id '%s'."), *SequenceId));
		return false;
	}
	const bool bTerminal = GRealtimeViewportCaptureSequence->IsTerminal();
	OutResult = Status;
	if (bTerminal) GRealtimeViewportCaptureSequence.Reset();
	return Status->GetBoolField(TEXT("success"));
}

bool FVFXForgeSceneOperations::StartPIEViewportCaptureSequence(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	if(GPIECaptureSequence&&!GPIECaptureSequence->IsTerminal()){OutResult=MakeError(TEXT("SEQUENCE_ALREADY_RUNNING"),TEXT("A PIE capture is already running."));return false;}
	if(!GEditor||!GEditor->GetEditorWorldContext().World()||GEditor->PlayWorld){OutResult=MakeError(TEXT("PIE_UNAVAILABLE"),TEXT("Editor world is unavailable or PIE is already running."));return false;}
	if (GEditor->IsTransactionActive() || GEditor->IsPlaySessionRequestQueued()) { OutResult=MakeError(TEXT("EDITOR_BUSY"),TEXT("An artist transaction or play request is active.")); return false; }
	const auto BlueprintErrors = LoadedBlueprintErrors();
	if (!BlueprintErrors.IsEmpty()) { OutResult=MakeError(TEXT("BLUEPRINT_COMPILE_ERRORS"),TEXT("Fix listed loaded Blueprints before PIE capture.")); OutResult->SetArrayField(TEXT("blueprint_compile_errors"),BlueprintErrors); return false; }
	UWorld* W=GEditor->GetEditorWorldContext().World(); FString Expected; Input->TryGetStringField(TEXT("expected_world_package"),Expected);
	if(!Expected.IsEmpty()&&Expected!=W->GetOutermost()->GetName()){OutResult=MakeError(TEXT("WORLD_PACKAGE_MISMATCH"),TEXT("Editor world package mismatch."));return false;}
	auto* C=FindPerspectiveLevelViewportForWorld(W); if(!C){OutResult=MakeError(TEXT("NO_LEVEL_VIEWPORT"),TEXT("No perspective level viewport."));return false;}
	// Guard against tiny PIE window/viewport height (< 64px) before launching PIE.
	if (const ULevelEditorPlaySettings* PlaySettings = GetDefault<ULevelEditorPlaySettings>())
	{
		if (PlaySettings->NewWindowHeight < 64 || PlaySettings->NewWindowWidth < 64)
		{
			OutResult = MakeError(TEXT("PIE_VIEWPORT_TOO_SMALL"),
				FString::Printf(TEXT("LevelEditorPlaySettings NewWindowWidth=%d NewWindowHeight=%d is below minimum 64x64. Fix Play-In-Editor window dimensions before starting PIE capture."),
					PlaySettings->NewWindowWidth, PlaySettings->NewWindowHeight));
			return false;
		}
	}
	if (C->Viewport)
	{
		const FIntPoint EditorSize = C->Viewport->GetSizeXY();
		if (EditorSize.X < 64 || EditorSize.Y < 64)
		{
			OutResult = MakeError(TEXT("PIE_VIEWPORT_TOO_SMALL"),
				FString::Printf(TEXT("Active level viewport size %dx%d is below minimum 64x64."), EditorSize.X, EditorSize.Y));
			return false;
		}
	}

	constexpr int32 MaxFrames = FPIEViewportCaptureSequence::MaxFrames;
	FPIEViewportCaptureSequence::FOptions Opts;
	double WV=30,BV=30,FC=2;
	Input->TryGetNumberField(TEXT("warmup_frames"),WV);
	Input->TryGetNumberField(TEXT("frames_between_captures"),BV);
	Input->TryGetNumberField(TEXT("frame_count"),FC);
	if (Input->HasField(TEXT("frame_count")) && (!FMath::IsFinite(FC) || FC < 1.0 || FC > MaxFrames))
	{ OutResult = MakeError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("frame_count must be 1..%d."), MaxFrames)); return false; }
	Opts.WarmupFrames = FMath::Clamp(FMath::RoundToInt(WV), 1, 7200);
	Opts.BetweenFrames = FMath::Clamp(FMath::RoundToInt(BV), 1, 600);
	Opts.FrameCount = FMath::Clamp(FMath::RoundToInt(FC), 1, MaxFrames);

	FString TimeReference = TEXT("viewport_ready");
	Input->TryGetStringField(TEXT("time_reference"), TimeReference);
	if (TimeReference != TEXT("viewport_ready") && TimeReference != TEXT("world"))
	{ OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("time_reference must be viewport_ready or world.")); return false; }
	Opts.bAbsoluteWorldTime = TimeReference == TEXT("world");

	if (Input->HasField(TEXT("fixed_timestep_fps")))
	{
		if (!Input->TryGetNumberField(TEXT("fixed_timestep_fps"), Opts.FixedTimestepFps) || !FMath::IsFinite(Opts.FixedTimestepFps) || Opts.FixedTimestepFps < 10.0 || Opts.FixedTimestepFps > 120.0)
		{ OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("fixed_timestep_fps must be finite in [10, 120].")); return false; }
	}
	// A fixed clock is only useful if the editor keeps ticking at full speed in the background.
	Opts.bDisableBackgroundThrottle = Opts.FixedTimestepFps > 0.0;
	Input->TryGetBoolField(TEXT("disable_background_throttle"), Opts.bDisableBackgroundThrottle);

	const TArray<TSharedPtr<FJsonValue>>* TimesArr = nullptr;
	if (Input->TryGetArrayField(TEXT("capture_times_seconds"), TimesArr) && TimesArr && !TimesArr->IsEmpty())
	{
		if (TimesArr->Num() > MaxFrames) { OutResult = MakeError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("capture_times_seconds supports at most %d timestamps."), MaxFrames)); return false; }
		for (const TSharedPtr<FJsonValue>& Val : *TimesArr)
		{
			double T = -1.0;
			if (!Val.IsValid() || !Val->TryGetNumber(T) || !FMath::IsFinite(T) || T < 0.0 || T > 120.0)
			{
				OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("capture_times_seconds entries must be finite numbers in [0, 120]."));
				return false;
			}
			Opts.CaptureTimesSeconds.Add(T);
		}
		Opts.CaptureTimesSeconds.Sort();
	}
	else if (Input->HasField(TEXT("warmup_seconds")) || Input->HasField(TEXT("seconds_between_captures")))
	{
		double WarmupSec = 0.25, BetweenSec = 0.5;
		if (Input->HasField(TEXT("warmup_seconds")) && (!Input->TryGetNumberField(TEXT("warmup_seconds"), WarmupSec) || !FMath::IsFinite(WarmupSec) || WarmupSec < 0.0 || WarmupSec > 60.0))
		{ OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("warmup_seconds must be finite in [0, 60].")); return false; }
		if (Input->HasField(TEXT("seconds_between_captures")) && (!Input->TryGetNumberField(TEXT("seconds_between_captures"), BetweenSec) || !FMath::IsFinite(BetweenSec) || BetweenSec < 0.008 || BetweenSec > 30.0))
		{ OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("seconds_between_captures must be finite in [0.008, 30].")); return false; }
		for (int32 i = 0; i < Opts.FrameCount; ++i) Opts.CaptureTimesSeconds.Add(WarmupSec + i * BetweenSec);
	}
	if (Opts.FixedTimestepFps > 0.0 && Opts.CaptureTimesSeconds.Num() > 1)
	{
		// Under a fixed step, world time only exists at multiples of the step; spacing below one step would duplicate frames.
		const double Step = 1.0 / Opts.FixedTimestepFps;
		for (int32 i = 1; i < Opts.CaptureTimesSeconds.Num(); ++i)
		{
			if (Opts.CaptureTimesSeconds[i] - Opts.CaptureTimesSeconds[i - 1] < Step * 0.5)
			{ OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("Capture times closer than half a fixed step would capture the same tick twice; lower the spacing or raise fixed_timestep_fps.")); return false; }
		}
	}

	if (Input->HasField(TEXT("replay_duration_seconds"))&&(!Input->TryGetNumberField(TEXT("replay_duration_seconds"),Opts.ReplayDuration)||!FMath::IsFinite(Opts.ReplayDuration)||Opts.ReplayDuration<0.5||Opts.ReplayDuration>120.0))
	{OutResult=MakeError(TEXT("INVALID_ARGUMENT"),TEXT("replay_duration_seconds must be finite and between 0.5 and 120 seconds."));return false;}

	double MaxDur = Opts.CaptureTimesSeconds.IsEmpty() ? 30.0 : FMath::Max(15.0, Opts.CaptureTimesSeconds.Last() + 10.0);
	if (Input->HasField(TEXT("max_duration_seconds"))) Input->TryGetNumberField(TEXT("max_duration_seconds"), MaxDur);
	Opts.MaxDurationSeconds = FMath::Clamp(MaxDur, 5.0, 180.0);
	double WallBudget = 600.0;
	if (Input->HasField(TEXT("max_wall_seconds"))) Input->TryGetNumberField(TEXT("max_wall_seconds"), WallBudget);
	Opts.WallBudgetSeconds = FMath::Clamp(WallBudget, 30.0, 1500.0);

	FString Prefix, Label;
	if(!Input->TryGetStringField(TEXT("filename_prefix"),Prefix)||Prefix.IsEmpty())Prefix=TEXT("pie_capture");
	bool bPrefixSafe = !Prefix.Contains(TEXT(".."));
	for (const TCHAR Ch : Prefix) bPrefixSafe &= FChar::IsAlnum(Ch) || Ch == TEXT('_') || Ch == TEXT('-') || Ch == TEXT('.');
	if (!bPrefixSafe)
	{ OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("filename_prefix may contain only letters, digits, '_', '-' and single '.'; it names files and folders under Saved/VFXForge/Screenshots.")); return false; }
	if(!Input->TryGetStringField(TEXT("target_actor_label"),Label)||Label.IsEmpty()) Input->TryGetStringField(TEXT("niagara_actor_label"),Label);
	const FString Id=FString::Printf(TEXT("pie_viewport_%lld"),FDateTime::UtcNow().GetTicks());
	GPIECaptureSequence=MakeUnique<FPIEViewportCaptureSequence>(*C,*W,Id,Prefix,Label,MoveTemp(Opts));
	OutResult=GPIECaptureSequence->ToJson();return true;
}

bool FVFXForgeSceneOperations::GetPIEViewportCaptureSequence(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	if(!GPIECaptureSequence){OutResult=MakeError(TEXT("NO_SEQUENCE"),TEXT("No PIE capture sequence exists."));return false;} FString Id;Input->TryGetStringField(TEXT("sequence_id"),Id);
	auto Status=GPIECaptureSequence->ToJson();FString Current;Status->TryGetStringField(TEXT("sequence_id"),Current);if(Current!=Id){OutResult=MakeError(TEXT("SEQUENCE_NOT_FOUND"),TEXT("PIE sequence id mismatch."));return false;}
	const bool Done=GPIECaptureSequence->IsTerminal();OutResult=Status;if(Done)GPIECaptureSequence.Reset();return Status->GetBoolField(TEXT("success"));
}

bool FVFXForgeSceneOperations::HasActiveCacheCapture()
{
    return (GRealtimeViewportCaptureSequence&&!GRealtimeViewportCaptureSequence->IsTerminal())||(GPIECaptureSequence&&!GPIECaptureSequence->IsTerminal());
}
