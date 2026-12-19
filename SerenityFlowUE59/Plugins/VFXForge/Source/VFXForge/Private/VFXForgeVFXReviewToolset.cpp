#include "VFXForgeVFXReviewToolset.h"
#include "VFXForgeFrameReview.h"
#include "VFXForgeQuickCapture.h"
#include "VFXForgeCaptureNaming.h"
#include "VFXForgeReviewLabBridge.h"
#include "VFXForgeCaptureLocks.h"
#include "VFXForgeReviewDefaultRecovery.h"
#include "VFXForgeNiagaraStackAudit.h"
#include "VFXForgeNiagaraStackIssues.h"
#include "VFXForgeReviewGate.h"
#include "VFXForgeArtReview.h"
#include "VFXForgeExperiment.h"
#include "VFXForgeReviewReadiness.h"
#include "Misc/EngineVersion.h"
#include "VFXForgeNiagaraCompileMessages.h"
#include "VFXForgeViewportImageUtils.h"
#include "VFXForgeReviewImageMeasurements.h"
#include "VFXForgeVisualComparison.h"
#include "VFXForgeReviewCaptureContext.h"
#include "VFXForgeReviewSampleTimes.h"
#include "VFXForgeCaptureTelemetry.h"
#include "VFXForgeReviewPng.h"
#include "VFXForgeReviewSweep.h"
#include "Containers/Ticker.h"
#include "SourceArt/VFXForgeSourceArtGate.h"
#include "VFXForgeMaterialExtractionJournal.h"
#include "IPlatformCrypto.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/ArrowComponent.h"
#include "Components/BillboardComponent.h"
#include "Components/SceneComponent.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "EditorViewportClient.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/Texture.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "FileHelpers.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "LevelEditorViewport.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "NiagaraComponent.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraEmitterInstance.h"
#include "NiagaraRendererProperties.h"
#include "NiagaraScript.h"
#include "NiagaraDataSetAccessor.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemInstance.h"
#include "NiagaraSystemInstanceController.h"
#include "NiagaraTypes.h"
#include "NiagaraUserRedirectionParameterStore.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "ScopedTransaction.h"
#include "RenderingThread.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/Package.h"
#include "UObject/UObjectIterator.h"
#include "UnrealClient.h"
#include "VFXForgeNiagaraUserParameterOperations.h"
#include "VFXForgeNiagaraValueCodec.h"
#include "Widgets/SViewport.h"
#include "Widgets/SWindow.h"

namespace
{
constexpr TCHAR ReviewToolsetName[] = TEXT("VFXReview");

TSharedRef<FJsonObject> ReviewError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), false);
	Result->SetStringField(TEXT("error_code"), Code);
	Result->SetStringField(TEXT("error_message"), Message);
	return Result;
}

TSharedRef<FJsonObject> StringProperty(const FString& Description)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("string"));
	Property->SetStringField(TEXT("description"), Description);
	return Property;
}

TSharedRef<FJsonObject> NumberProperty(const FString& Description)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("number"));
	Property->SetStringField(TEXT("description"), Description);
	return Property;
}

TSharedRef<FJsonObject> BoolProperty(const FString& Description)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("boolean"));
	Property->SetStringField(TEXT("description"), Description);
	return Property;
}

TSharedRef<FJsonObject> ObjectProperty(const FString& Description)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("object"));
	Property->SetStringField(TEXT("description"), Description);
	return Property;
}

TSharedRef<FJsonObject> NumberArrayProperty(const FString& Description, const int32 MinItems, const int32 MaxItems)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("array"));
	Property->SetStringField(TEXT("description"), Description);
	Property->SetNumberField(TEXT("minItems"), MinItems);
	Property->SetNumberField(TEXT("maxItems"), MaxItems);
	TSharedRef<FJsonObject> Items = MakeShared<FJsonObject>();
	Items->SetStringField(TEXT("type"), TEXT("number"));
	Property->SetObjectField(TEXT("items"), Items);
	return Property;
}

TSharedRef<FJsonObject> StringArrayProperty(const FString& Description, const int32 MinItems, const int32 MaxItems)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("array"));
	Property->SetStringField(TEXT("description"), Description);
	Property->SetNumberField(TEXT("minItems"), MinItems);
	Property->SetNumberField(TEXT("maxItems"), MaxItems);
	TSharedRef<FJsonObject> Items = MakeShared<FJsonObject>();
	Items->SetStringField(TEXT("type"), TEXT("string"));
	Property->SetObjectField(TEXT("items"), Items);
	return Property;
}

TSharedRef<FJsonObject> ObjectArrayProperty(const FString& Description, const int32 MinItems, const int32 MaxItems)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("array"));
	Property->SetStringField(TEXT("description"), Description);
	Property->SetNumberField(TEXT("minItems"), MinItems);
	Property->SetNumberField(TEXT("maxItems"), MaxItems);
	TSharedRef<FJsonObject> Items = MakeShared<FJsonObject>();
	Items->SetStringField(TEXT("type"), TEXT("object"));
	Property->SetObjectField(TEXT("items"), Items);
	return Property;
}

TSharedRef<FJsonObject> Schema(
	const TMap<FString, TSharedRef<FJsonObject>>& Properties,
	const TArray<FString>& Required)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("type"), TEXT("object"));
	Result->SetBoolField(TEXT("additionalProperties"), false);
	TSharedRef<FJsonObject> PropertyObject = MakeShared<FJsonObject>();
	for (const TPair<FString, TSharedRef<FJsonObject>>& Pair : Properties) PropertyObject->SetObjectField(Pair.Key, Pair.Value);
	const bool bHasSystemPath = Properties.Contains(TEXT("system_path"));
	if (bHasSystemPath && !Properties.Contains(TEXT("asset_path")))
	{
		PropertyObject->SetObjectField(TEXT("asset_path"), StringProperty(TEXT("Canonical alias for legacy system_path.")));
	}
	Result->SetObjectField(TEXT("properties"), PropertyObject);
	TArray<TSharedPtr<FJsonValue>> RequiredValues;
	for (const FString& Name : Required)
	{
		if (bHasSystemPath && Name == TEXT("system_path")) continue;
		RequiredValues.Add(MakeShared<FJsonValueString>(Name));
	}
	Result->SetArrayField(TEXT("required"), RequiredValues);
	return Result;
}

bool EnsureReviewContext(TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = ReviewError(TEXT("GAME_THREAD_REQUIRED"), TEXT("VFX review tools must run on the Unreal game thread."));
		return false;
	}
	if (!GEditor || !GEditor->GetEditorWorldContext().World())
	{
		OutResult = ReviewError(TEXT("NO_EDITOR_WORLD"), TEXT("No editor world is active."));
		return false;
	}
	return true;
}

bool RequiredString(const TSharedPtr<FJsonObject>& Input, const TCHAR* Field, FString& Out, TSharedPtr<FJsonObject>& OutResult)
{
	if (!Input.IsValid() || !Input->TryGetStringField(Field, Out) || Out.IsEmpty())
	{
		OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s is required and must be a non-empty string."), Field));
		return false;
	}
	return true;
}

bool OptionalFiniteNumber(const TSharedPtr<FJsonObject>& Input, const TCHAR* Field, const double Default, const double Min, const double Max, double& Out, TSharedPtr<FJsonObject>& OutResult)
{
	Out = Default;
	if (!Input.IsValid() || !Input->HasField(Field)) return true;
	if (!Input->TryGetNumberField(Field, Out) || !FMath::IsFinite(Out) || Out < Min || Out > Max)
	{
		OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s must be a finite number in [%.2f, %.2f]."), Field, Min, Max));
		return false;
	}
	return true;
}

bool ReadVector(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, const FVector& Default, FVector& Out, TSharedPtr<FJsonObject>& OutResult)
{
	Out = Default;
	if (!Object.IsValid() || !Object->HasField(Field)) return true;
	const TSharedPtr<FJsonObject>* Value = nullptr;
	if (!Object->TryGetObjectField(Field, Value) || !Value || !Value->IsValid())
	{
		OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s must be an object with finite x/y/z fields."), Field));
		return false;
	}
	double X = Out.X, Y = Out.Y, Z = Out.Z;
	if ((!(*Value)->TryGetNumberField(TEXT("x"), X) && (*Value)->HasField(TEXT("x")))
		|| (!(*Value)->TryGetNumberField(TEXT("y"), Y) && (*Value)->HasField(TEXT("y")))
		|| (!(*Value)->TryGetNumberField(TEXT("z"), Z) && (*Value)->HasField(TEXT("z")))
		|| !FMath::IsFinite(X) || !FMath::IsFinite(Y) || !FMath::IsFinite(Z))
	{
		OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s must contain finite x/y/z fields."), Field));
		return false;
	}
	Out = FVector(X, Y, Z);
	return true;
}

bool ReadRequiredVector(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, FVector& Out, TSharedPtr<FJsonObject>& OutResult)
{
	const TSharedPtr<FJsonObject>* Value = nullptr;
	if (!Object.IsValid() || !Object->TryGetObjectField(Field, Value) || !Value || !Value->IsValid())
	{
		OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s must be an object with finite x/y/z fields."), Field));
		return false;
	}
	double X = 0.0;
	double Y = 0.0;
	double Z = 0.0;
	if (!(*Value)->TryGetNumberField(TEXT("x"), X)
		|| !(*Value)->TryGetNumberField(TEXT("y"), Y)
		|| !(*Value)->TryGetNumberField(TEXT("z"), Z)
		|| !FMath::IsFinite(X) || !FMath::IsFinite(Y) || !FMath::IsFinite(Z))
	{
		OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s must contain finite x/y/z fields."), Field));
		return false;
	}
	Out = FVector(X, Y, Z);
	return true;
}

bool ReadTransform(const TSharedPtr<FJsonObject>& Input, FTransform& Out, TSharedPtr<FJsonObject>& OutResult)
{
	Out = FTransform::Identity;
	const TSharedPtr<FJsonObject>* TransformObject = nullptr;
	if (!Input.IsValid() || !Input->TryGetObjectField(TEXT("transform"), TransformObject) || !TransformObject || !TransformObject->IsValid()) return true;
	FVector Location = FVector::ZeroVector;
	FVector Rotation = FVector::ZeroVector;
	FVector Scale = FVector::OneVector;
	if (!ReadVector(*TransformObject, TEXT("location"), Location, Location, OutResult)
		|| !ReadVector(*TransformObject, TEXT("rotation"), Rotation, Rotation, OutResult)
		|| !ReadVector(*TransformObject, TEXT("scale"), Scale, Scale, OutResult)) return false;
	if (Scale.IsNearlyZero())
	{
		OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("transform.scale must not be zero."));
		return false;
	}
	Out = FTransform(FRotator(Rotation.X, Rotation.Y, Rotation.Z), Location, Scale);
	return true;
}

TSharedRef<FJsonObject> VectorJson(const FVector& Value)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetNumberField(TEXT("x"), Value.X);
	Result->SetNumberField(TEXT("y"), Value.Y);
	Result->SetNumberField(TEXT("z"), Value.Z);
	return Result;
}

TSharedRef<FJsonObject> BoxJson(const FBox& Box)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("valid"), Box.IsValid != 0);
	Result->SetObjectField(TEXT("min"), VectorJson(Box.Min));
	Result->SetObjectField(TEXT("max"), VectorJson(Box.Max));
	Result->SetObjectField(TEXT("extent"), VectorJson(Box.GetExtent()));
	return Result;
}

bool ReadBox(const TSharedPtr<FJsonObject>& Input, FBox& Out, TSharedPtr<FJsonObject>& OutResult)
{
	FVector Min;
	FVector Max;
	if (!ReadVector(Input, TEXT("min"), FVector::ZeroVector, Min, OutResult)
		|| !ReadVector(Input, TEXT("max"), FVector::ZeroVector, Max, OutResult)) return false;
	if (Min.X >= Max.X || Min.Y >= Max.Y || Min.Z >= Max.Z)
	{
		OutResult = ReviewError(TEXT("INVALID_BOUNDS"), TEXT("Each min axis must be strictly smaller than max."));
		return false;
	}
	Out = FBox(Min, Max);
	return true;
}

FString WriteJson(const FString& Path, const TSharedRef<FJsonObject>& Object)
{
	FString Text;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
	if (!FJsonSerializer::Serialize(Object, Writer)) return FString();
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
	return FFileHelper::SaveStringToFile(Text, *Path) ? Path : FString();
}

AActor* FindActor(UWorld& World, const FString& Path, const FString& Label)
{
	if (!Path.IsEmpty())
	{
		for (TActorIterator<AActor> It(&World); It; ++It) if (It->GetPathName() == Path) return *It;
	}
	if (!Label.IsEmpty())
	{
		for (TActorIterator<AActor> It(&World); It; ++It) if (It->GetActorLabel().Equals(Label, ESearchCase::IgnoreCase)) return *It;
	}
	return nullptr;
}

USceneComponent* FindSceneComponent(AActor& Actor, const FString& Name)
{
	if (Name.IsEmpty()) return Actor.GetRootComponent();
	TInlineComponentArray<USceneComponent*> Components(&Actor);
	for (USceneComponent* Component : Components)
	{
		if (Component && (Component->GetName().Equals(Name, ESearchCase::IgnoreCase)
			|| Component->GetReadableName().Equals(Name, ESearchCase::IgnoreCase))) return Component;
	}
	return nullptr;
}

bool SaveViewportPng(FViewport& Viewport, const FString& Path, TSharedPtr<FJsonObject>& OutResult)
{
	Viewport.Invalidate();
	Viewport.Draw();
	FlushRenderingCommands();
	TArray<FColor> Pixels;
	const FIntPoint Size = Viewport.GetSizeXY();
	if (Size.X <= 0 || Size.Y <= 0 || !Viewport.ReadPixels(Pixels) || Pixels.IsEmpty())
	{
		OutResult = ReviewError(TEXT("CAPTURE_FAILED"), TEXT("The active level viewport returned no pixels."));
		return false;
	}
	VFXForgeViewportImage::ForceOpaqueAlpha(Pixels);
	IImageWrapperModule& WrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	const TSharedPtr<IImageWrapper> Wrapper = WrapperModule.CreateImageWrapper(EImageFormat::PNG);
	if (!Wrapper.IsValid() || !Wrapper->SetRaw(Pixels.GetData(), Pixels.Num() * sizeof(FColor), Size.X, Size.Y, ERGBFormat::BGRA, 8)
		|| !FFileHelper::SaveArrayToFile(Wrapper->GetCompressed(0), *Path))
	{
		OutResult = ReviewError(TEXT("CAPTURE_FAILED"), FString::Printf(TEXT("Could not encode/write %s."), *Path));
		return false;
	}
	return true;
}

bool SaveSlatePixelsPng(
	const TArray<FColor>& Pixels,
	const FIntVector& Size,
	const FString& Path,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (Size.X <= 0 || Size.Y <= 0 || Pixels.Num() < Size.X * Size.Y)
	{
		OutResult = ReviewError(TEXT("CAPTURE_FAILED"), TEXT("The Niagara preview screenshot returned invalid pixel dimensions."));
		return false;
	}
	TArray<FColor> OpaquePixels(Pixels);
	VFXForgeViewportImage::ForceOpaqueAlpha(OpaquePixels);
	IImageWrapperModule& WrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	const TSharedPtr<IImageWrapper> Wrapper = WrapperModule.CreateImageWrapper(EImageFormat::PNG);
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
	if (!Wrapper.IsValid()
		|| !Wrapper->SetRaw(OpaquePixels.GetData(), OpaquePixels.Num() * sizeof(FColor), Size.X, Size.Y, ERGBFormat::BGRA, 8)
		|| !FFileHelper::SaveArrayToFile(Wrapper->GetCompressed(0), *Path))
	{
		OutResult = ReviewError(TEXT("CAPTURE_FAILED"), FString::Printf(TEXT("Could not encode/write %s."), *Path));
		return false;
	}
	return true;
}

void CollectVisibleWidgetsByType(
	const TSharedRef<SWidget>& Widget,
	const FString& Type,
	TArray<TSharedRef<SWidget>>& OutWidgets)
{
	if (!Widget->GetVisibility().IsVisible())
	{
		return;
	}
	if (Widget->GetTypeAsString() == Type)
	{
		OutWidgets.Add(Widget);
	}
	FChildren* Children = Widget->GetChildren();
	if (!Children)
	{
		return;
	}
	for (int32 ChildIndex = 0; ChildIndex < Children->Num(); ++ChildIndex)
	{
		CollectVisibleWidgetsByType(Children->GetChildAt(ChildIndex), Type, OutWidgets);
	}
}

TSharedPtr<SWidget> LargestWidget(const TArray<TSharedRef<SWidget>>& Widgets)
{
	TSharedPtr<SWidget> Largest;
	double LargestArea = 0.0;
	for (const TSharedRef<SWidget>& Widget : Widgets)
	{
		const FVector2D Size = Widget->GetCachedGeometry().GetLocalSize();
		const double Area = Size.X * Size.Y;
		if (Size.X >= 32.0 && Size.Y >= 32.0 && Area > LargestArea)
		{
			Largest = Widget;
			LargestArea = Area;
		}
	}
	return Largest;
}

void PrimeViewportRender(FViewport& Viewport)
{
	// A freshly registered GPU Niagara proxy may not contribute pixels on its first draw.
	// Prime a bounded number of render frames once per capture operation before writing evidence.
	for (int32 FrameIndex = 0; FrameIndex < 3; ++FrameIndex)
	{
		Viewport.Invalidate();
		Viewport.Draw();
		FlushRenderingCommands();
	}
}

FLevelEditorViewportClient* FindPerspectiveLevelViewportClient()
{
	// Multi-pane layouts often leave an orthographic pane active; capture must explicitly choose Perspective.
	if (!GEditor) return nullptr;
	if (GCurrentLevelEditingViewportClient
		&& GCurrentLevelEditingViewportClient->IsPerspective()
		&& GCurrentLevelEditingViewportClient->Viewport)
	{
		return GCurrentLevelEditingViewportClient;
	}
	for (FLevelEditorViewportClient* Candidate : GEditor->GetLevelViewportClients())
	{
		if (Candidate && Candidate->IsPerspective() && Candidate->Viewport) return Candidate;
	}
	return nullptr;
}

bool IsLiveLevelViewportClient(const FLevelEditorViewportClient* Candidate)
{
	return Candidate && GEditor && GEditor->GetLevelViewportClients().Contains(Candidate)
		&& Candidate->IsPerspective() && Candidate->Viewport;
}

void HideEditorCaptureOverlays(FLevelEditorViewportClient& ViewportClient)
{
	// Game View and BillboardSprites both hide transient Niagara sprites; only viewport widgets are safe here.
	ViewportClient.SetGameView(false);
	ViewportClient.EngineShowFlags.SetModeWidgets(false);
	ViewportClient.EngineShowFlags.SetSelectionOutline(false);
}

class FScopedEditorIconHider
{
public:
	explicit FScopedEditorIconHider(UWorld& World, const AActor* ReviewActor)
	{
		for (TActorIterator<AActor> It(&World); It; ++It)
		{
			AActor* Actor = *It;
			if (!Actor || Actor == ReviewActor) continue;
			if (Actor->IsA<APlayerStart>())
			{
				FActorEntry& ActorEntry = ActorEntries.AddDefaulted_GetRef();
				ActorEntry.Actor = Actor;
				ActorEntry.bWasTemporarilyHidden = Actor->IsTemporarilyHiddenInEditor();
				Actor->SetIsTemporarilyHiddenInEditor(true);
			}
			TInlineComponentArray<USceneComponent*> Components(Actor);
			for (USceneComponent* Component : Components)
			{
				if (!Component || (!Component->IsA<UBillboardComponent>() && !Component->IsA<UArrowComponent>())) continue;
				FEntry& Entry = Entries.AddDefaulted_GetRef();
				Entry.Component = Component;
				Entry.bWasVisible = Component->IsVisible();
				if (Entry.bWasVisible) Component->SetVisibility(false, true);
			}
		}
	}

	~FScopedEditorIconHider()
	{
		for (const FEntry& Entry : Entries)
		{
			if (USceneComponent* Component = Entry.Component.Get()) Component->SetVisibility(Entry.bWasVisible, true);
		}
		for (const FActorEntry& Entry : ActorEntries)
		{
			if (AActor* Actor = Entry.Actor.Get()) Actor->SetIsTemporarilyHiddenInEditor(Entry.bWasTemporarilyHidden);
		}
	}

private:
	struct FEntry
	{
		TWeakObjectPtr<USceneComponent> Component;
		bool bWasVisible = false;
	};
	struct FActorEntry
	{
		TWeakObjectPtr<AActor> Actor;
		bool bWasTemporarilyHidden = false;
	};
	TArray<FEntry> Entries;
	TArray<FActorEntry> ActorEntries;
};

bool ReadCaptureTimes(
	const TSharedPtr<FJsonObject>& Input,
	const double Duration,
	TArray<double>& OutTimes,
	TSharedPtr<FJsonObject>& OutResult)
{
	OutTimes = { Duration * 0.15, Duration * 0.50, Duration * 0.85 };
	if (!Input.IsValid() || !Input->HasField(TEXT("timestamps_seconds"))) return true;
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (!Input->TryGetArrayField(TEXT("timestamps_seconds"), Values) || !Values || Values->Num() != 3)
	{
		OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("timestamps_seconds must contain exactly three numbers: early, peak and decay."));
		return false;
	}
	for (int32 Index = 0; Index < Values->Num(); ++Index)
	{
		double Value = 0.0;
		if (!(*Values)[Index].IsValid() || !(*Values)[Index]->TryGetNumber(Value)
			|| !FMath::IsFinite(Value) || Value < 0.0 || Value > Duration)
		{
			OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("Every timestamps_seconds value must be finite and inside [0, duration_seconds]."));
			return false;
		}
		OutTimes[Index] = Value;
	}
	if (OutTimes[0] > OutTimes[1] || OutTimes[1] > OutTimes[2])
	{
		OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("timestamps_seconds must be ordered early <= peak <= decay."));
		return false;
	}
	return true;
}

bool ApplyEmitterIsolation(
	UNiagaraComponent& Component,
	const UNiagaraSystem& System,
	const FString& SoloEmitter,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (SoloEmitter.IsEmpty()) return true;
	bool bFound = false;
	for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
	{
		const bool bMatches = Handle.GetName().ToString().Equals(SoloEmitter, ESearchCase::IgnoreCase);
		bFound |= bMatches;
		Component.SetEmitterEnable(Handle.GetName(), bMatches && Handle.GetIsEnabled());
	}
	if (!bFound)
	{
		for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
		{
			Component.SetEmitterEnable(Handle.GetName(), Handle.GetIsEnabled());
		}
		OutResult = ReviewError(TEXT("EMITTER_NOT_FOUND"), FString::Printf(TEXT("No emitter named '%s' exists in this Niagara System."), *SoloEmitter));
		return false;
	}
	return true;
}

void RestoreAuthoredEmitterEnablement(UNiagaraComponent& Component, const UNiagaraSystem& System)
{
	for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
	{
		Component.SetEmitterEnable(Handle.GetName(), Handle.GetIsEnabled());
	}
	Component.ReinitializeSystem();
}

FBox ResolveRuntimeWorldBounds(UNiagaraComponent& Component, FString& OutSource)
{
	Component.UpdateBounds();
	FBox RuntimeUnion(EForceInit::ForceInit);
	if (const FNiagaraSystemInstanceControllerPtr Controller = Component.GetSystemInstanceController())
	{
		if (FNiagaraSystemInstance* Instance = (Controller->IsValid() && Controller->IsSolo()) ? Controller->GetSoloSystemInstance() : nullptr)
		{
			for (const FNiagaraEmitterInstanceRef& Emitter : Instance->GetEmitters())
			{
				if (Emitter->GetNumParticles() <= 0) continue;
				FBox EmitterBounds = Emitter->GetBounds();
				if (!EmitterBounds.IsValid) continue;
				// UE5.8 GetBounds is component-local even for world-space CPU
				// emitters (dynamic bounds are transformed by EngineWorldToLocal).
				EmitterBounds = EmitterBounds.TransformBy(Component.GetComponentTransform());
				RuntimeUnion += EmitterBounds;
			}
		}
	}
	if (RuntimeUnion.IsValid)
	{
		OutSource = TEXT("emitter_runtime_union");
		return RuntimeUnion;
	}
	OutSource = TEXT("component_bounds_fallback");
	return Component.Bounds.GetBox();
}

struct FPreviewParameterValue
{
	FString Name;
	FString Type;
	TSharedPtr<FJsonValue> Value;
};

FString PreviewTypeName(const FNiagaraTypeDefinition& Type)
{
	if (Type == FNiagaraTypeDefinition::GetFloatDef()) return TEXT("float");
	if (Type == FNiagaraTypeDefinition::GetIntDef()) return TEXT("int");
	if (Type == FNiagaraTypeDefinition::GetBoolDef()) return TEXT("bool");
	if (Type == FNiagaraTypeDefinition::GetVec2Def()) return TEXT("vec2");
	if (Type == FNiagaraTypeDefinition::GetVec3Def()) return TEXT("vec3");
	if (Type == FNiagaraTypeDefinition::GetVec4Def()) return TEXT("vec4");
	if (Type == FNiagaraTypeDefinition::GetColorDef()) return TEXT("color");
	return FString();
}

const FNiagaraTypeDefinition* PreviewTypeDefinition(const FString& LowerType)
{
	if (LowerType == TEXT("float")) return &FNiagaraTypeDefinition::GetFloatDef();
	if (LowerType == TEXT("int")) return &FNiagaraTypeDefinition::GetIntDef();
	if (LowerType == TEXT("bool")) return &FNiagaraTypeDefinition::GetBoolDef();
	if (LowerType == TEXT("vec2")) return &FNiagaraTypeDefinition::GetVec2Def();
	if (LowerType == TEXT("vec3")) return &FNiagaraTypeDefinition::GetVec3Def();
	if (LowerType == TEXT("vec4")) return &FNiagaraTypeDefinition::GetVec4Def();
	if (LowerType == TEXT("color")) return &FNiagaraTypeDefinition::GetColorDef();
	return nullptr;
}

TSharedRef<FJsonObject> PreviewParameterJson(const FPreviewParameterValue& Parameter)
{
	TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
	Object->SetStringField(TEXT("name"), Parameter.Name);
	Object->SetStringField(TEXT("type"), Parameter.Type);
	Object->SetField(TEXT("value"), Parameter.Value.IsValid() ? Parameter.Value : MakeShared<FJsonValueNull>());
	return Object;
}

bool ResolvePreviewVariable(
	UNiagaraSystem& System,
	const FString& Name,
	const FNiagaraTypeDefinition& Type,
	FNiagaraVariableBase& OutVariable,
	FString& OutError)
{
	FNiagaraUserRedirectionParameterStore& Store = System.GetExposedParameters();
	OutVariable = FNiagaraVariableBase(Type, FName(*Name));
	Store.RedirectUserVariable(OutVariable);
	if (Store.IndexOf(OutVariable) == INDEX_NONE)
	{
		OutVariable = FNiagaraVariableBase(Type, FName(*Name));
		FNiagaraUserRedirectionParameterStore::MakeUserVariable(OutVariable);
	}
	if (Store.IndexOf(OutVariable) != INDEX_NONE) return true;

	FNiagaraVariableBase Wanted(Type, FName(*Name));
	FNiagaraUserRedirectionParameterStore::MakeUserVariable(Wanted);
	for (const FNiagaraVariableWithOffset& Existing : Store.ReadParameterVariables())
	{
		FNiagaraVariableBase Candidate(Existing.GetType(), Existing.GetName());
		FNiagaraUserRedirectionParameterStore::MakeUserVariable(Candidate);
		if (Candidate.GetName() == Wanted.GetName())
		{
			OutError = FString::Printf(
				TEXT("User parameter '%s' is '%s', not '%s'."),
				*Name, *Existing.GetType().GetName(), *PreviewTypeName(Type));
			return false;
		}
	}
	OutError = FString::Printf(TEXT("No exposed user parameter named '%s' exists on %s."), *Name, *System.GetPathName());
	return false;
}

bool ReadPreviewComponentValue(
	const UNiagaraComponent& Component,
	const FNiagaraVariableBase& Variable,
	const FString& Type,
	FPreviewParameterValue& Out,
	FString& OutError)
{
	Out.Name = Variable.GetName().ToString();
	Out.Type = Type;
	bool bValid = false;
	if (Type == TEXT("float"))
	{
		Out.Value = MakeShared<FJsonValueNumber>(Component.GetVariableFloat(Variable.GetName(), bValid));
	}
	else if (Type == TEXT("int"))
	{
		Out.Value = MakeShared<FJsonValueNumber>(Component.GetVariableInt(Variable.GetName(), bValid));
	}
	else if (Type == TEXT("bool"))
	{
		Out.Value = MakeShared<FJsonValueBoolean>(Component.GetVariableBool(Variable.GetName(), bValid));
	}
	else if (Type == TEXT("vec2"))
	{
		const FVector2D Value = Component.GetVariableVec2(Variable.GetName(), bValid);
		TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetNumberField(TEXT("x"), Value.X);
		Object->SetNumberField(TEXT("y"), Value.Y);
		Out.Value = MakeShared<FJsonValueObject>(Object);
	}
	else if (Type == TEXT("vec3"))
	{
		const FVector Value = Component.GetVariableVec3(Variable.GetName(), bValid);
		Out.Value = MakeShared<FJsonValueObject>(VectorJson(Value));
	}
	else if (Type == TEXT("vec4"))
	{
		const FVector4 Value = Component.GetVariableVec4(Variable.GetName(), bValid);
		TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetNumberField(TEXT("x"), Value.X);
		Object->SetNumberField(TEXT("y"), Value.Y);
		Object->SetNumberField(TEXT("z"), Value.Z);
		Object->SetNumberField(TEXT("w"), Value.W);
		Out.Value = MakeShared<FJsonValueObject>(Object);
	}
	else if (Type == TEXT("color"))
	{
		const FLinearColor Value = Component.GetVariableColor(Variable.GetName(), bValid);
		TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetNumberField(TEXT("r"), Value.R);
		Object->SetNumberField(TEXT("g"), Value.G);
		Object->SetNumberField(TEXT("b"), Value.B);
		Object->SetNumberField(TEXT("a"), Value.A);
		Out.Value = MakeShared<FJsonValueObject>(Object);
	}
	if (!bValid)
	{
		OutError = FString::Printf(TEXT("Preview component could not read '%s' as %s."), *Variable.GetName().ToString(), *Type);
		return false;
	}
	return true;
}

bool WritePreviewComponentValue(
	UNiagaraComponent& Component,
	const FPreviewParameterValue& Parameter,
	FString& OutError)
{
	const FNiagaraTypeDefinition* Type = PreviewTypeDefinition(Parameter.Type);
	if (!Type)
	{
		OutError = TEXT("Unsupported preview parameter type.");
		return false;
	}
	TArray<uint8> Bytes;
	if (!VFXForgeNiagaraValueCodec::EncodeValue(*Type, Parameter.Value, Bytes, OutError)) return false;
	const FName Name(*Parameter.Name);
	if (Parameter.Type == TEXT("float"))
	{
		float Value = 0.0f; FMemory::Memcpy(&Value, Bytes.GetData(), sizeof(Value)); Component.SetVariableFloat(Name, Value);
	}
	else if (Parameter.Type == TEXT("int"))
	{
		int32 Value = 0; FMemory::Memcpy(&Value, Bytes.GetData(), sizeof(Value)); Component.SetVariableInt(Name, Value);
	}
	else if (Parameter.Type == TEXT("bool"))
	{
		FNiagaraBool Value; FMemory::Memcpy(&Value, Bytes.GetData(), sizeof(Value)); Component.SetVariableBool(Name, Value.GetValue());
	}
	else if (Parameter.Type == TEXT("vec2"))
	{
		FVector2f Value; FMemory::Memcpy(&Value, Bytes.GetData(), sizeof(Value)); Component.SetVariableVec2(Name, FVector2D(Value));
	}
	else if (Parameter.Type == TEXT("vec3"))
	{
		FVector3f Value; FMemory::Memcpy(&Value, Bytes.GetData(), sizeof(Value)); Component.SetVariableVec3(Name, FVector(Value));
	}
	else if (Parameter.Type == TEXT("vec4"))
	{
		FVector4f Value; FMemory::Memcpy(&Value, Bytes.GetData(), sizeof(Value)); Component.SetVariableVec4(Name, FVector4(Value));
	}
	else if (Parameter.Type == TEXT("color"))
	{
		FLinearColor Value; FMemory::Memcpy(&Value, Bytes.GetData(), sizeof(Value)); Component.SetVariableLinearColor(Name, Value);
	}
	return true;
}

TArray<UNiagaraComponent*> FindNiagaraEditorPreviewComponents()
{
	TArray<UNiagaraComponent*> Components;
	for (TObjectIterator<UNiagaraComponent> It; It; ++It)
	{
		UNiagaraComponent* Component = *It;
		UWorld* World = Component ? Component->GetWorld() : nullptr;
		if (!IsValid(Component)
			|| Component->IsTemplate()
			|| Component->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject)
			|| !World
			|| World->WorldType != EWorldType::EditorPreview
			|| !Component->GetAsset())
		{
			continue;
		}
		Components.Add(Component);
	}
	Components.Sort([](const UNiagaraComponent& A, const UNiagaraComponent& B)
	{
		return A.GetAsset()->GetPathName() < B.GetAsset()->GetPathName();
	});
	return Components;
}

TSharedRef<FJsonObject> PreviewCandidateJson(UNiagaraComponent& Component)
{
	UNiagaraSystem* System = Component.GetAsset();
	TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
	Object->SetStringField(TEXT("system_path"), System ? System->GetPathName() : FString());
	Object->SetStringField(TEXT("component_path"), Component.GetPathName());
	Object->SetBoolField(TEXT("registered"), Component.IsRegistered());
	Object->SetBoolField(TEXT("active"), Component.IsActive());
	Object->SetBoolField(TEXT("paused"), Component.IsPaused());
	Object->SetStringField(TEXT("age_update_mode"), StaticEnum<ENiagaraAgeUpdateMode>()->GetNameStringByValue(static_cast<int64>(Component.GetAgeUpdateMode())));
	Object->SetNumberField(TEXT("desired_age"), Component.GetDesiredAge());
	float SimulationAge = Component.GetDesiredAge();
	bool bSimulationAgeMeasured = false;
	if (const FNiagaraSystemInstanceControllerPtr Controller = Component.GetSystemInstanceController())
	{
		if (const FNiagaraSystemInstance* Instance = (Controller->IsValid() && Controller->IsSolo()) ? Controller->GetSoloSystemInstance() : nullptr)
		{
			SimulationAge = Instance->GetAge();
			bSimulationAgeMeasured = true;
		}
	}
	Object->SetNumberField(TEXT("simulation_age"), SimulationAge);
	Object->SetBoolField(TEXT("simulation_age_measured"), bSimulationAgeMeasured);
	return Object;
}

UNiagaraComponent* ResolveNiagaraEditorPreviewComponent(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	FString RequestedSystemPath;
	if (Input.IsValid()) Input->TryGetStringField(TEXT("system_path"), RequestedSystemPath);
	TArray<UNiagaraComponent*> Components = FindNiagaraEditorPreviewComponents();
	if (!RequestedSystemPath.IsEmpty())
	{
		Components = Components.FilterByPredicate([&RequestedSystemPath](const UNiagaraComponent* Component)
		{
			return Component && Component->GetAsset()
				&& Component->GetAsset()->GetPathName().Equals(RequestedSystemPath, ESearchCase::CaseSensitive);
		});
	}
	// The editor preview is created by the Niagara System asset editor.  Acquire
	// that exact editor once before reporting NOT_FOUND; never fall back to an
	// arbitrary preview component from another system.
	if (Components.IsEmpty() && !RequestedSystemPath.IsEmpty() && GEditor)
	{
		if (UNiagaraSystem* RequestedSystem = LoadObject<UNiagaraSystem>(nullptr, *RequestedSystemPath))
		{
			if (UAssetEditorSubsystem* Editors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
			{
				Editors->OpenEditorForAsset(RequestedSystem);
				Components = FindNiagaraEditorPreviewComponents().FilterByPredicate([&RequestedSystemPath](const UNiagaraComponent* Component)
				{
					return Component && Component->GetAsset() && Component->GetAsset()->GetPathName().Equals(RequestedSystemPath, ESearchCase::CaseSensitive);
				});
			}
		}
	}
	if (Components.Num() == 1) return Components[0];

	OutResult = ReviewError(
		Components.IsEmpty() ? TEXT("NIAGARA_PREVIEW_NOT_FOUND") : TEXT("AMBIGUOUS_NIAGARA_PREVIEW_COMPONENT"),
		Components.IsEmpty()
			? TEXT("No Niagara Editor Preview component matches the request. Open the Niagara System asset and keep its Preview pane initialized.")
			: TEXT("Several Niagara Editor Preview components match. Pass the exact system_path returned by get_niagara_editor_context."));
	TArray<TSharedPtr<FJsonValue>> Candidates;
	for (UNiagaraComponent* Component : FindNiagaraEditorPreviewComponents())
	{
		Candidates.Add(MakeShared<FJsonValueObject>(PreviewCandidateJson(*Component)));
	}
	OutResult->SetArrayField(TEXT("preview_candidates"), Candidates);
	return nullptr;
}

TSharedPtr<SWidget> ResolveVisibleNiagaraRenderWidget(TSharedPtr<FJsonObject>& OutResult)
{
	if (!FSlateApplication::IsInitialized())
	{
		OutResult = ReviewError(TEXT("SLATE_NOT_INITIALIZED"), TEXT("Slate is not initialized, so no Niagara editor preview can be captured."));
		return nullptr;
	}
	TArray<TSharedRef<SWindow>> Windows;
	FSlateApplication::Get().GetAllVisibleWindowsOrdered(Windows);
	TArray<TSharedRef<SWidget>> NiagaraPreviewWidgets;
	for (const TSharedRef<SWindow>& Window : Windows) CollectVisibleWidgetsByType(Window, TEXT("SNiagaraSystemViewport"), NiagaraPreviewWidgets);
	NiagaraPreviewWidgets = NiagaraPreviewWidgets.FilterByPredicate([](const TSharedRef<SWidget>& Preview)
	{
		const FVector2D Size = Preview->GetCachedGeometry().GetLocalSize();
		return Size.X >= 32.0 && Size.Y >= 32.0;
	});
	if (NiagaraPreviewWidgets.Num() != 1)
	{
		OutResult = ReviewError(
			NiagaraPreviewWidgets.IsEmpty() ? TEXT("NO_VISIBLE_NIAGARA_PREVIEW") : TEXT("AMBIGUOUS_NIAGARA_PREVIEW"),
			NiagaraPreviewWidgets.IsEmpty()
				? TEXT("No visible Niagara System Preview pane was found. Open a Niagara System asset and keep its Preview pane visible.")
				: TEXT("More than one Niagara System Preview pane is visible. Leave only the target Preview pane visible."));
		OutResult->SetNumberField(TEXT("visible_preview_count"), NiagaraPreviewWidgets.Num());
		return nullptr;
	}
	TArray<TSharedRef<SWidget>> RenderWidgets;
	CollectVisibleWidgetsByType(NiagaraPreviewWidgets[0], TEXT("SViewport"), RenderWidgets);
	TSharedPtr<SWidget> RenderWidget = LargestWidget(RenderWidgets);
	if (!RenderWidget.IsValid())
	{
		OutResult = ReviewError(TEXT("NIAGARA_PREVIEW_RENDER_AREA_NOT_FOUND"), TEXT("The visible Niagara Preview pane has no resolvable SViewport render area."));
	}
	return RenderWidget;
}

FString CompileStatusName(const ENiagaraScriptCompileStatus Status)
{
	const UEnum* Enum = StaticEnum<ENiagaraScriptCompileStatus>();
	return Enum ? Enum->GetNameStringByValue(static_cast<int64>(Status)) : FString::FromInt(static_cast<int32>(Status));
}

TSharedRef<FJsonObject> PreviewScriptDiagnostic(const FString& Stage, const UNiagaraScript* Script)
{
	TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
	Object->SetStringField(TEXT("stage"), Stage);
	Object->SetBoolField(TEXT("resolved"), Script != nullptr);
	if (Script)
	{
		const ENiagaraScriptCompileStatus Status = Script->GetLastCompileStatus();
		const ENiagaraScriptUsage Usage = Script->GetUsage();
		const bool bMergedEmitterStage = (Usage == ENiagaraScriptUsage::ParticleSpawnScript || Usage == ENiagaraScriptUsage::ParticleUpdateScript)
			&& Status == ENiagaraScriptCompileStatus::NCS_Unknown
			&& !Script->GetVMExecutableData().IsValid();
		Object->SetStringField(TEXT("script_path"), Script->GetPathName());
		Object->SetObjectField(TEXT("compile_messages"), VFXForgeNiagaraCompileMessages::ReadScript(Script));
		Object->SetStringField(TEXT("status"), bMergedEmitterStage ? TEXT("not_applicable") : CompileStatusName(Status));
		Object->SetBoolField(TEXT("has_error"), !bMergedEmitterStage && Status == ENiagaraScriptCompileStatus::NCS_Error);
		Object->SetBoolField(TEXT("has_warning"), !bMergedEmitterStage && (Status == ENiagaraScriptCompileStatus::NCS_UpToDateWithWarnings
			|| Status == ENiagaraScriptCompileStatus::NCS_ComputeUpToDateWithWarnings));
		if (bMergedEmitterStage)
		{
			Object->SetBoolField(TEXT("vm_executable_applicable"), false);
			Object->SetStringField(TEXT("status_explanation"), TEXT("Emitter spawn/update scripts are compiled into merged or interpolated system scripts in this configuration; a standalone VM executable is not an applicable health signal."));
		}
		else
		{
			Object->SetBoolField(TEXT("vm_executable_applicable"), true);
			Object->SetBoolField(TEXT("vm_executable_valid"), Script->GetVMExecutableData().IsValid());
		}
	}
	return Object;
}
} // namespace

struct FVFXForgeVFXReviewToolset::FState
{
	struct FReviewSweep
	{
		FString Id, SessionId, CaptureName, Directory, SourceRevision, WorldPackage, SystemPath;
		VFXForgeReviewSweep::FPlan Plan;
		TSharedPtr<VFXForgeCaptureNaming::FReservation> Reservation;
		TArray<TSharedPtr<FJsonValue>> Sequences;
		TSharedPtr<FJsonObject> Report, Baseline;
		TWeakObjectPtr<UNiagaraComponent> OriginalComponent;
		bool OriginalVisible = true, SeedLocked = false, CameraLocked = false;
		FVector Focus = FVector::ZeroVector;
		double Distance = 0, Deadline = 0;
		int32 Index = 0, WarmupRetries = 0;
	};
	TMap<FString, TSharedPtr<FReviewSweep>> ReviewSweeps;
	FString ActiveSweep;
	FTSTicker::FDelegateHandle SweepTicker;
	struct FSession
	{
		FString Id;
		FString Directory;
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<AActor> Actor;
		TWeakObjectPtr<UNiagaraComponent> Component;
		TWeakObjectPtr<UNiagaraSystem> System;
		FVector OriginalCameraLocation = FVector::ZeroVector;
		FRotator OriginalCameraRotation = FRotator::ZeroRotator;
		float OriginalCameraFov = 90.0f;
		EViewModeIndex OriginalViewMode = VMI_Lit;
		FLevelEditorViewportClient* ViewportClient = nullptr;
		bool bOriginalGameView = false;
		bool bOriginalBillboardSprites = true;
		bool bOriginalModeWidgets = true;
		bool bOriginalSelectionOutline = true;
		bool bOriginalCompositeEditorPrimitives = true;
		bool bViewportCaptured = false;
		bool bWorldDirtyBefore = false;
		bool bCapturePrimed = false;
		FDateTime StartedAt;
	};

	struct FPreviewTuningSession
	{
		FString Id;
		FString SystemPath;
		TWeakObjectPtr<UNiagaraComponent> Component;
		TWeakObjectPtr<UNiagaraSystem> System;
		TArray<FPreviewParameterValue> Baseline;
		TMap<FString, TArray<FPreviewParameterValue>> Presets;
		FDateTime StartedAt;
	};

	TMap<FString, FSession> Sessions;
	TMap<FString, FPreviewTuningSession> PreviewTuningSessions;
#if WITH_DEV_AUTOMATION_TESTS
	int32 TestWriteFailure=INDEX_NONE,TestRestoreFailure=INDEX_NONE;
	bool TestSaveFailure=false;
#endif
};

namespace
{
bool ParsePreviewParameterArray(
	UNiagaraComponent& Component,
	UNiagaraSystem& System,
	const TSharedPtr<FJsonObject>& Input,
	const TCHAR* Field,
	TArray<FPreviewParameterValue>& OutParameters,
	TSharedPtr<FJsonObject>& OutResult)
{
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (!Input.IsValid() || !Input->TryGetArrayField(Field, Values) || !Values || Values->IsEmpty())
	{
		OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s must be a non-empty array."), Field));
		return false;
	}
	if (Values->Num() > 64)
	{
		OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s supports at most 64 parameters per call."), Field));
		return false;
	}
	TSet<FName> SeenNames;
	for (const TSharedPtr<FJsonValue>& Value : *Values)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(Object) || !Object || !Object->IsValid())
		{
			OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("Every parameter entry must be an object with name, type and value."));
			return false;
		}
		FString Name;
		FString TypeName;
		if (!(*Object)->TryGetStringField(TEXT("name"), Name) || Name.IsEmpty()
			|| !(*Object)->TryGetStringField(TEXT("type"), TypeName) || TypeName.IsEmpty()
			|| !(*Object)->HasField(TEXT("value")))
		{
			OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("Every parameter entry requires non-empty name/type and a value field."));
			return false;
		}
		TypeName = TypeName.ToLower();
		const FNiagaraTypeDefinition* Type = PreviewTypeDefinition(TypeName);
		if (!Type)
		{
			OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("Preview parameter type must be float, int, bool, vec2, vec3, vec4, or color."));
			return false;
		}
		FNiagaraVariableBase Variable;
		FString ResolveError;
		if (!ResolvePreviewVariable(System, Name, *Type, Variable, ResolveError))
		{
			OutResult = ReviewError(TEXT("PARAMETER_NOT_FOUND"), ResolveError);
			return false;
		}
		if (SeenNames.Contains(Variable.GetName()))
		{
			OutResult = ReviewError(TEXT("DUPLICATE_PARAMETER"), FString::Printf(TEXT("Parameter '%s' appears more than once."), *Variable.GetName().ToString()));
			return false;
		}
		SeenNames.Add(Variable.GetName());

		FPreviewParameterValue Current;
		if (!ReadPreviewComponentValue(Component, Variable, TypeName, Current, ResolveError))
		{
			OutResult = ReviewError(TEXT("PARAMETER_READ_FAILED"), ResolveError);
			return false;
		}
		FPreviewParameterValue Requested;
		Requested.Name = Variable.GetName().ToString();
		Requested.Type = TypeName;
		Requested.Value = (*Object)->Values.FindRef(TEXT("value"));
		TArray<uint8> ValidationBytes;
		if (!VFXForgeNiagaraValueCodec::EncodeValue(*Type, Requested.Value, ValidationBytes, ResolveError))
		{
			OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s: %s"), *Requested.Name, *ResolveError));
			return false;
		}
		OutParameters.Add(MoveTemp(Requested));
	}
	return true;
}

bool SnapshotPreviewParameters(
	UNiagaraComponent& Component,
	UNiagaraSystem& System,
	const TArray<FString>& RequestedNames,
	TArray<FPreviewParameterValue>& OutParameters,
	TSharedPtr<FJsonObject>& OutResult)
{
	TSet<FString> Remaining;
	for (const FString& Name : RequestedNames)
	{
		if (!Name.IsEmpty()) Remaining.Add(Name.StartsWith(TEXT("User.")) ? Name : TEXT("User.") + Name);
	}
	for (const FNiagaraVariableWithOffset& Stored : System.GetExposedParameters().ReadParameterVariables())
	{
		const FString Type = PreviewTypeName(Stored.GetType());
		if (Type.IsEmpty()) continue;
		FNiagaraVariableBase Variable(Stored.GetType(), Stored.GetName());
		FNiagaraUserRedirectionParameterStore::MakeUserVariable(Variable);
		const FString QualifiedName = Variable.GetName().ToString();
		if (!RequestedNames.IsEmpty() && !Remaining.Contains(QualifiedName)) continue;
		FPreviewParameterValue Snapshot;
		FString Error;
		if (!ReadPreviewComponentValue(Component, Variable, Type, Snapshot, Error))
		{
			OutResult = ReviewError(TEXT("PARAMETER_READ_FAILED"), Error);
			return false;
		}
		OutParameters.Add(MoveTemp(Snapshot));
		Remaining.Remove(QualifiedName);
	}
	if (!Remaining.IsEmpty())
	{
		OutResult = ReviewError(TEXT("PARAMETER_NOT_FOUND"), FString::Printf(TEXT("These requested user parameters were not found or use unsupported types: %s"), *FString::Join(Remaining.Array(), TEXT(", "))));
		return false;
	}
	if (OutParameters.IsEmpty())
	{
		OutResult = ReviewError(TEXT("NO_TUNABLE_PARAMETERS"), TEXT("The Niagara System exposes no float/int/bool/vector/color user parameters to tune."));
		return false;
	}
	return true;
}

bool ApplyPreviewParameterValues(
	UNiagaraComponent& Component,
	const TArray<FPreviewParameterValue>& Parameters,
	const bool bRestart,
	TSharedPtr<FJsonObject>& OutResult)
{
	TArray<FPreviewParameterValue> Previous;
	UNiagaraSystem* System = Component.GetAsset();
	if (!System)
	{
		OutResult = ReviewError(TEXT("NIAGARA_PREVIEW_NOT_FOUND"), TEXT("The Preview component no longer has a Niagara System."));
		return false;
	}
	for (const FPreviewParameterValue& Parameter : Parameters)
	{
		const FNiagaraTypeDefinition* Type = PreviewTypeDefinition(Parameter.Type);
		FNiagaraVariableBase Variable;
		FString Error;
		if (!Type || !ResolvePreviewVariable(*System, Parameter.Name, *Type, Variable, Error))
		{
			OutResult = ReviewError(TEXT("STALE_PARAMETER"), Error);
			return false;
		}
		FPreviewParameterValue Before;
		if (!ReadPreviewComponentValue(Component, Variable, Parameter.Type, Before, Error))
		{
			OutResult = ReviewError(TEXT("PARAMETER_READ_FAILED"), Error);
			return false;
		}
		Previous.Add(MoveTemp(Before));
	}
	for (int32 Index = 0; Index < Parameters.Num(); ++Index)
	{
		FString Error;
		if (!WritePreviewComponentValue(Component, Parameters[Index], Error))
		{
			for (int32 RestoreIndex = 0; RestoreIndex < Index; ++RestoreIndex)
			{
				FString Ignored;
				WritePreviewComponentValue(Component, Previous[RestoreIndex], Ignored);
			}
			OutResult = ReviewError(TEXT("PARAMETER_APPLY_FAILED"), Error);
			return false;
		}
	}
	if (bRestart) Component.ReinitializeSystem();
	return true;
}

FVFXForgeVFXReviewToolset::FState::FPreviewTuningSession* ResolvePreviewTuningSession(
	FVFXForgeVFXReviewToolset::FState& State,
	const FString& Id,
	TSharedPtr<FJsonObject>& OutResult)
{
	FVFXForgeVFXReviewToolset::FState::FPreviewTuningSession* Session = State.PreviewTuningSessions.Find(Id);
	if (!Session)
	{
		OutResult = ReviewError(TEXT("TUNING_SESSION_NOT_FOUND"), TEXT("tuning_session_id is unknown or already ended."));
		return nullptr;
	}
	if (!Session->Component.IsValid() || !Session->System.IsValid())
	{
		State.PreviewTuningSessions.Remove(Id);
		OutResult = ReviewError(TEXT("STALE_TUNING_SESSION"), TEXT("The Niagara Editor Preview component was closed; the tuning session was removed."));
		return nullptr;
	}
	if(Session->Component->GetAsset()!=Session->System.Get()||Session->System->GetPathName()!=Session->SystemPath)
	{
		State.PreviewTuningSessions.Remove(Id);OutResult=ReviewError(TEXT("STALE_TUNING_SESSION"),TEXT("Preview component asset identity changed; no source write permitted."));return nullptr;
	}
	return Session;
}

FVFXForgeVFXReviewToolset::FState::FSession* ResolveSession(
	FVFXForgeVFXReviewToolset::FState& State,
	const FString& Id,
	TSharedPtr<FJsonObject>& OutResult)
{
	FVFXForgeVFXReviewToolset::FState::FSession* Session = State.Sessions.Find(Id);
	if (!Session)
	{
		OutResult = ReviewError(TEXT("SESSION_NOT_FOUND"), TEXT("review_session_id is unknown or already ended."));
		return nullptr;
	}
	if (!Session->World.IsValid() || !Session->Actor.IsValid() || !Session->Component.IsValid() || !Session->System.IsValid())
	{
		State.Sessions.Remove(Id);
		OutResult = ReviewError(TEXT("STALE_SESSION"), TEXT("The review session target became stale and was removed."));
		return nullptr;
	}
	return Session;
}

void RestoreViewport(const FVFXForgeVFXReviewToolset::FState::FSession& Session)
{
	if (!Session.bViewportCaptured || !IsLiveLevelViewportClient(Session.ViewportClient)) return;
	Session.ViewportClient->SetGameView(Session.bOriginalGameView);
	Session.ViewportClient->EngineShowFlags.SetBillboardSprites(Session.bOriginalBillboardSprites);
	Session.ViewportClient->EngineShowFlags.SetModeWidgets(Session.bOriginalModeWidgets);
	Session.ViewportClient->EngineShowFlags.SetSelectionOutline(Session.bOriginalSelectionOutline);
	Session.ViewportClient->EngineShowFlags.SetCompositeEditorPrimitives(Session.bOriginalCompositeEditorPrimitives);
	Session.ViewportClient->SetViewLocation(Session.OriginalCameraLocation);
	Session.ViewportClient->SetViewRotation(Session.OriginalCameraRotation);
	Session.ViewportClient->ViewFOV = Session.OriginalCameraFov;
	Session.ViewportClient->SetViewMode(Session.OriginalViewMode);
	Session.ViewportClient->Viewport->Invalidate();
}

void DestroySession(FVFXForgeVFXReviewToolset::FState::FSession& Session)
{
	RestoreViewport(Session);
	if (AActor* Actor = Session.Actor.Get())
	{
		if (UWorld* World = Actor->GetWorld()) World->DestroyActor(Actor, true, true);
	}
	if (UWorld* World = Session.World.Get())
	{
		if (!Session.bWorldDirtyBefore) World->GetOutermost()->SetDirtyFlag(false);
	}
}
} // namespace

FVFXForgeVFXReviewToolset::FVFXForgeVFXReviewToolset()
	: State(MakeUnique<FState>())
{
}

FVFXForgeVFXReviewToolset::~FVFXForgeVFXReviewToolset()
{
	CleanupAll();
}

void FVFXForgeVFXReviewToolset::CleanupAll()
{
	VFXForgeReviewLabBridge::Shutdown();
	if (!State) return;
	FTSTicker::GetCoreTicker().RemoveTicker(State->SweepTicker);
	if (!State->ActiveSweep.IsEmpty()) FinishReviewSweep(TEXT("cancelled"));
	State->ReviewSweeps.Reset();
	for (TPair<FString, FState::FSession>& Pair : State->Sessions) DestroySession(Pair.Value);
	State->Sessions.Reset();
	for (TPair<FString, FState::FPreviewTuningSession>& Pair : State->PreviewTuningSessions)
	{
		FState::FPreviewTuningSession& Session = Pair.Value;
		if (UNiagaraComponent* Component = Session.Component.Get())
		{
			for (const FPreviewParameterValue& Parameter : Session.Baseline)
			{
				FString Ignored;
				WritePreviewComponentValue(*Component, Parameter, Ignored);
			}
			Component->ReinitializeSystem();
		}
	}
	State->PreviewTuningSessions.Reset();
}

void FVFXForgeVFXReviewToolset::RegisterTools(FVFXForgeToolRegistry& Registry)
{
	ToolRegistry=&Registry;
	VFXForgeFrameReview::Register(Registry);
	VFXForgeReviewLabBridge::RegisterTools(Registry);
	VFXForgeExperiment::Register(Registry);
    VFXForgeQuickCapture::Register(Registry);
	struct FEntry
	{
		FString Name;
		FString Description;
		TSharedRef<FJsonObject> InputSchema;
		bool (FVFXForgeVFXReviewToolset::*Method)(const TSharedPtr<FJsonObject>&, TSharedPtr<FJsonObject>&) const;
	};
	const TArray<FEntry> Entries =
	{
		{ TEXT("start_vfx_review_sweep"), TEXT("Start one asynchronous time-by-camera review job on a transient component. Writes contact sheet and source frames; optionally repeats the first angle or compares a retained baseline job. Restores viewport and source visibility. Does not save assets, run PIE or certify art/visibility/determinism."),
			Schema({{TEXT("asset_path"), StringProperty(TEXT("Exact Niagara System asset path."))}, {TEXT("expected_world_package"), StringProperty(TEXT("Exact current editor world package; refuses a mismatch."))},
			{TEXT("component_path"), StringProperty(TEXT("Optional exact same-world level Niagara component. Copies its override store and transform; hides its render during review, then restores visibility. Omit for asset defaults."))},
			{TEXT("transform"), ObjectProperty(TEXT("World transform for asset-default mode; cannot combine with component_path. Default origin."))},
			{TEXT("sample_times_seconds"), NumberArrayProperty(TEXT("3..12 ordered system ages, 0..10s. Defaults .05,.15,.35,.60. Not per-particle ages."),3,12)},
			{TEXT("camera_views"), ObjectProperty(TEXT("Overridden below."))}, {TEXT("focus_time_seconds"), NumberProperty(TEXT("Optional center of a nine-frame detail sweep; exclusive with sample_times_seconds."))},
			{TEXT("focus_radius_seconds"), NumberProperty(TEXT("Detail half-window; defaults .1s."))}, {TEXT("manual_exposure_ev100"), NumberProperty(TEXT("Fixed exposure -16..32, default 0."))},
			{TEXT("horizontal_fov_degrees"), NumberProperty(TEXT("Fixed FOV 20..140, default 60."))}, {TEXT("simulation_step_seconds"), NumberProperty(TEXT("Integration step 1/240..1/15, default1/60."))},
			{TEXT("camera_yaw_offset_degrees"), NumberProperty(TEXT("Rotate side/combat camera around world Z, -180..180, default0. 90 looks from negative Y. Top-down stays overhead."))},
			{TEXT("framing_scale"), NumberProperty(TEXT("Automatic camera distance multiplier .15..4, default1; reused by A/B."))},
			{TEXT("random_seed_offset"), NumberProperty(TEXT("Int32 offset, default0. Applied only when authored emitter determinism supports it."))}, {TEXT("require_seed_lock"), BoolProperty(TEXT("Refuse unsupported seed lock instead of capturing with explicit warning; default false."))},
			{TEXT("check_repeatability"), BoolProperty(TEXT("Repeat first angle and measure sampled full-frame RGB differences; default true."))}, {TEXT("baseline_job_id"), StringProperty(TEXT("Completed same-session sweep. Reuses exact times/views/cameras/exposure/step/seed; incompatible requests are refused."))},
			{TEXT("capture_name"), StringProperty(TEXT("Filesystem label, default ReviewSweep."))}}, {TEXT("asset_path"),TEXT("expected_world_package")}), &FVFXForgeVFXReviewToolset::StartReviewSweep },
		{ TEXT("poll_vfx_review_sweep"), TEXT("Read progress/result of an owned review sweep. Completed results optionally include the contact sheet as MCP ImageContent. file_written is separate from effect_visibility (unknown)."),
			Schema({{TEXT("job_id"),StringProperty(TEXT("Review sweep job ID."))},{TEXT("return_image"),BoolProperty(TEXT("Inline completed contact sheet; default true."))}}, {TEXT("job_id")}), &FVFXForgeVFXReviewToolset::PollReviewSweep },
		{ TEXT("cancel_vfx_review_sweep"), TEXT("Cancel an owned sweep between camera batches; restore viewport and component visibility. Retains partial evidence with cancelled status."),
			Schema({{TEXT("job_id"),StringProperty(TEXT("Review sweep job ID."))}}, {TEXT("job_id")}), &FVFXForgeVFXReviewToolset::CancelReviewSweep },
		{ TEXT("get_niagara_editor_context"), TEXT("List live Niagara Editor Preview components and report deterministic simulation state, exposed tunable parameters, emitter enablement, compile health, visible Preview-pane count, and public-API limitations. Pass system_path to resolve one target when several Niagara tabs exist."),
			Schema({ {TEXT("system_path"), StringProperty(TEXT("Optional exact Niagara System path used to mark one matching Preview component."))} }, {}), &FVFXForgeVFXReviewToolset::GetNiagaraEditorContext },
		{ TEXT("control_niagara_editor_preview"), TEXT("Control the transient Niagara Editor Preview simulation without saving the asset: play, pause, restart, or seek to an exact time. If several Niagara tabs exist, system_path is required."),
			Schema({ {TEXT("system_path"), StringProperty(TEXT("Optional exact Niagara System path; required when preview component resolution is ambiguous."))}, {TEXT("action"), StringProperty(TEXT("play, pause, restart, or seek."))}, {TEXT("time_seconds"), NumberProperty(TEXT("Required for seek; finite time in seconds from 0 to 600."))} }, {TEXT("action")}), &FVFXForgeVFXReviewToolset::ControlNiagaraEditorPreview },
		{ TEXT("set_niagara_editor_preview_parameters"), TEXT("Atomically apply a batch of existing exposed user parameters to the transient Niagara Editor Preview component. Supports float, int, bool, vec2, vec3, vec4 and color; never saves the asset."),
			Schema({ {TEXT("system_path"), StringProperty(TEXT("Optional exact Niagara System path; required when preview component resolution is ambiguous."))}, {TEXT("parameters"), ObjectArrayProperty(TEXT("Parameter objects with name, type and value."), 1, 64)}, {TEXT("restart_system"), BoolProperty(TEXT("Restart the Preview simulation after applying; defaults true."))} }, {TEXT("parameters")}), &FVFXForgeVFXReviewToolset::SetNiagaraEditorPreviewParameters },
		{ TEXT("capture_niagara_editor_preview"), TEXT("Capture the visible render area inside the currently displayed Niagara System Preview tab. Uses public Slate screenshot APIs, writes one PNG under Saved/VFXForge/NiagaraPreviewCaptures, and does not alter the asset, simulation or level."),
			Schema({}, {}), &FVFXForgeVFXReviewToolset::CaptureNiagaraEditorPreview },
		{ TEXT("capture_niagara_editor_preview_sequence"), TEXT("Seek the transient Niagara Editor Preview to 2-30 exact timestamps and capture the visible Preview render area at each time. Optionally isolates one emitter and restores prior playback/isolation state."),
			Schema({ {TEXT("system_path"), StringProperty(TEXT("Optional exact Niagara System path; required when preview component resolution is ambiguous."))}, {TEXT("timestamps_seconds"), NumberArrayProperty(TEXT("Ordered finite timestamps from 0 to 600 seconds."), 2, 30)}, {TEXT("solo_emitter"), StringProperty(TEXT("Optional exact emitter display name to isolate only during capture."))} }, {TEXT("timestamps_seconds")}), &FVFXForgeVFXReviewToolset::CaptureNiagaraEditorPreviewSequence },
		{ TEXT("compare_niagara_preview_images"), TEXT("Compare two PNG captures under Saved/VFXForge using deterministic pixel metrics and write an optional red difference heatmap. Read-only with respect to Unreal assets."),
			Schema({ {TEXT("baseline_path"), StringProperty(TEXT("Absolute PNG path under Saved/VFXForge."))}, {TEXT("candidate_path"), StringProperty(TEXT("Absolute PNG path under Saved/VFXForge."))}, {TEXT("write_heatmap"), BoolProperty(TEXT("Write a difference heatmap beside the comparison report; defaults true."))}, {TEXT("background_path"), StringProperty(TEXT("Optional same-sized common background/control PNG under Saved/VFXForge for baseline/candidate threshold masks; caller must establish capture comparability."))}, {TEXT("require_capture_controls_match"), BoolProperty(TEXT("Reject missing/stale manifests or different recorded camera/exposure/seed/age controls; default false. Not a world/RNG/art certificate."))}, {TEXT("measurement_roi"), VFXForgeReviewImageMeasurements::RoiSchema()}, {TEXT("mask_difference_threshold_8bit"), NumberProperty(TEXT("Optional integer1..255, default8; selects composited RGB difference pixels, not particles. Legacy full-image metrics stay unchanged."))} }, {TEXT("baseline_path"), TEXT("candidate_path")}), &FVFXForgeVFXReviewToolset::CompareNiagaraPreviewImages },
		{ TEXT("get_niagara_compile_diagnostics"), TEXT("Read compile status plus native stack and Data Interface feedback, including missing renderer bindings. compile_healthy is compile-only; technical_validation_passed also requires complete stack inspection without warnings/errors. Not runtime or art acceptance. Does not mutate or compile the asset."),
			Schema({ {TEXT("asset_path"), StringProperty(TEXT("Canonical Niagara System asset path."))}, {TEXT("system_path"), StringProperty(TEXT("Legacy alias for asset_path."))} }, {}), &FVFXForgeVFXReviewToolset::GetNiagaraCompileDiagnostics },
		{ TEXT("profile_niagara_editor_preview"), TEXT("Profile the live Niagara Editor Preview component: measured particle counts, per-emitter runtime state, renderer counts, bounds, playback state and clearly labeled draw-call proxies."),
			Schema({ {TEXT("system_path"), StringProperty(TEXT("Optional exact Niagara System path; required when preview component resolution is ambiguous."))} }, {}), &FVFXForgeVFXReviewToolset::ProfileNiagaraEditorPreview },
		{ TEXT("begin_niagara_preview_tuning"), TEXT("Snapshot selected or all supported user parameters from one Niagara Editor Preview component. Creates an in-memory tuning session only; no asset or backup is created."),
			Schema({ {TEXT("system_path"), StringProperty(TEXT("Optional exact Niagara System path; required when preview component resolution is ambiguous."))}, {TEXT("parameter_names"), StringArrayProperty(TEXT("Optional exposed user parameter names to snapshot; omit to capture all supported parameters."), 1, 64)} }, {}), &FVFXForgeVFXReviewToolset::BeginNiagaraPreviewTuning },
		{ TEXT("apply_niagara_preview_preset"), TEXT("Validate and atomically apply a named A/B tuning preset to a live Niagara Editor Preview component. Stores the preset in memory and never saves the asset."),
			Schema({ {TEXT("tuning_session_id"), StringProperty(TEXT("Active Niagara preview tuning session."))}, {TEXT("preset_name"), StringProperty(TEXT("Non-empty in-memory preset name."))}, {TEXT("parameters"), ObjectArrayProperty(TEXT("Parameter objects with name, type and value."), 1, 64)}, {TEXT("restart_system"), BoolProperty(TEXT("Restart after applying; defaults true."))} }, {TEXT("tuning_session_id"), TEXT("preset_name"), TEXT("parameters")}), &FVFXForgeVFXReviewToolset::ApplyNiagaraPreviewPreset },
		{ TEXT("restore_niagara_preview_tuning"), TEXT("Restore a tuning session to its baseline snapshot or a named in-memory preset. Never writes the Niagara asset."),
			Schema({ {TEXT("tuning_session_id"), StringProperty(TEXT("Active Niagara preview tuning session."))}, {TEXT("preset_name"), StringProperty(TEXT("Optional preset to restore; omit for baseline."))}, {TEXT("restart_system"), BoolProperty(TEXT("Restart after restoring; defaults true."))} }, {TEXT("tuning_session_id")}), &FVFXForgeVFXReviewToolset::RestoreNiagaraPreviewTuning },
		{ TEXT("commit_niagara_preview_tuning"), TEXT("Copy a named preview preset, or currently previewed values, into existing Niagara System user-parameter defaults. Snapshots supported defaults before writing, compiles and optionally saves. Failure attempts every restoration and checks final stored bytes; inspect rollback_succeeded/recovery. No durable whole-asset or disk rollback guarantee."),
			Schema({ {TEXT("tuning_session_id"), StringProperty(TEXT("Active Niagara preview tuning session."))}, {TEXT("preset_name"), StringProperty(TEXT("Optional named preset; omit to commit current preview values for the session parameters."))}, {TEXT("save_asset"), BoolProperty(TEXT("Save the Niagara System package after successful compile."))} }, {TEXT("tuning_session_id"), TEXT("save_asset")}), &FVFXForgeVFXReviewToolset::CommitNiagaraPreviewTuning },
		{ TEXT("end_niagara_preview_tuning"), TEXT("End one in-memory tuning session, optionally restoring its baseline first. No backup asset is created."),
			Schema({ {TEXT("tuning_session_id"), StringProperty(TEXT("Active Niagara preview tuning session."))}, {TEXT("restore_baseline"), BoolProperty(TEXT("Restore baseline before ending; defaults true."))} }, {TEXT("tuning_session_id")}), &FVFXForgeVFXReviewToolset::EndNiagaraPreviewTuning },
		{ TEXT("begin_vfx_review_session"), TEXT("Create one transient Niagara review actor in the editor world at a world transform or attached to an actor/component/socket. Never creates a Blueprint or saves the actor into the map."),
			Schema({ {TEXT("system_path"), StringProperty(TEXT("Niagara System asset path."))}, {TEXT("placement_mode"), StringProperty(TEXT("world or attach."))}, {TEXT("transform"), ObjectProperty(TEXT("World transform, or relative transform when attached."))}, {TEXT("target_actor_path"), StringProperty(TEXT("Optional live actor object path."))}, {TEXT("target_actor_label"), StringProperty(TEXT("Optional live actor label."))}, {TEXT("target_component_name"), StringProperty(TEXT("Optional component name."))}, {TEXT("socket_name"), StringProperty(TEXT("Optional socket name."))} }, {TEXT("system_path"), TEXT("placement_mode")}), &FVFXForgeVFXReviewToolset::BeginSession },
		{ TEXT("capture_vfx_review_set"), TEXT("Deterministically capture early/front, peak/three-quarter and decay/top-side views from a Perspective viewport, optionally isolating one emitter. Writes Lit plus Shader Complexity or Quad Overdraw and restores viewport/emitter state."),
			Schema({ {TEXT("review_session_id"), StringProperty(TEXT("Active review session."))}, {TEXT("duration_seconds"), NumberProperty(TEXT("Review duration, 0.1-60 seconds."))}, {TEXT("timestamps_seconds"), NumberArrayProperty(TEXT("Optional exact early/peak/decay timestamps; exactly three ordered values inside the duration."), 3, 3)}, {TEXT("solo_emitter"), StringProperty(TEXT("Optional exact emitter display name to isolate during capture."))}, {TEXT("framing_scale"), NumberProperty(TEXT("Camera distance multiplier, 0.15-4. Values below 1 frame tighter when authored GPU bounds exceed visible particles."))}, {TEXT("debug_mode"), StringProperty(TEXT("shader_complexity, quad_overdraw, or none."))} }, {TEXT("review_session_id")}), &FVFXForgeVFXReviewToolset::CaptureSet },
		{ TEXT("capture_vfx_review_sequence"), TEXT("Capture a deterministic Lit PNG sequence from one fixed Perspective camera so timing and motion can be compared without camera changes. Optionally supplies an explicit world-space camera and look-at target, isolates one emitter, and restores viewport/emitter state."),
			Schema({ {TEXT("review_session_id"), StringProperty(TEXT("Active review session."))}, {TEXT("start_seconds"), NumberProperty(TEXT("Sequence start time, 0-60 seconds."))}, {TEXT("end_seconds"), NumberProperty(TEXT("Sequence end time, greater than start and at most 60 seconds."))}, {TEXT("frame_count"), NumberProperty(TEXT("Whole number of frames, 3-240. More than 30 requires continuous_simulation=true, excludes sample_cpu_particles, and is clip evidence for external assembly rather than art-review/Lab-push evidence (those stay 3-30)."))}, {TEXT("camera_view"), StringProperty(TEXT("front, three_quarter, or top_side; used only when explicit camera inputs are omitted."))}, {TEXT("camera_location"), ObjectProperty(TEXT("Optional explicit world-space camera x/y/z. Must be paired with look_at_location."))}, {TEXT("look_at_location"), ObjectProperty(TEXT("Optional explicit world-space look-at x/y/z. Must be paired with camera_location."))}, {TEXT("horizontal_fov_degrees"), NumberProperty(TEXT("Optional fixed viewport horizontal FOV in degrees, 20-140."))}, {TEXT("solo_emitter"), StringProperty(TEXT("Optional exact emitter display name to isolate during capture."))}, {TEXT("framing_scale"), NumberProperty(TEXT("Camera distance multiplier, 0.15-4. Used only by automatic bounds framing."))} }, {TEXT("review_session_id")}), &FVFXForgeVFXReviewToolset::CaptureSequence },
        { TEXT("record_vfx_art_review"), TEXT("Record evidence-backed caller art critique. Requires seven criteria with frame references, matching source and capture controls. Texture artifact checks are required for visual handoff. Reports needs_repair/incomplete_evidence/ready_for_human_review; never grants visual approval. Does not publish or mutate FX."),
            Schema({{TEXT("capture_manifests"), ObjectProperty(TEXT("Array of 1..3 sequence_manifest.json paths."))}, {TEXT("reference_image"), StringProperty(TEXT("Local reference PNG."))}, {TEXT("repair_iteration"), NumberProperty(TEXT("Whole number 0..3; stop automatic repair after three attempts."))}, {TEXT("criteria"), ObjectProperty(TEXT("Seven rows: id shape/motion/timing/color/integration/reference_match/preservation; status pass/fail/unknown; expected, observed, evidence [{capture_index,frame_index}]. Preservation may be not_applicable."))}}, {TEXT("capture_manifests"),TEXT("reference_image"),TEXT("repair_iteration"),TEXT("criteria")}), &FVFXForgeVFXReviewToolset::RecordArtReview },

		{ TEXT("profile_vfx_review"), TEXT("Report measured particle/bounds/material/texture data separately from screen-coverage and draw-call proxies."),
			Schema({ {TEXT("review_session_id"), StringProperty(TEXT("Active review session."))} }, {TEXT("review_session_id")}), &FVFXForgeVFXReviewToolset::ProfileSession },
		{ TEXT("end_vfx_review_session"), TEXT("Restore the saved camera/view mode and destroy every transient actor/component owned by the review session."),
			Schema({ {TEXT("review_session_id"), StringProperty(TEXT("Active review session."))} }, {TEXT("review_session_id")}), &FVFXForgeVFXReviewToolset::EndSession },
		{ TEXT("analyze_niagara_bounds"), TEXT("Sample a live review component at multiple frames and recommend padded local bounds without writing the Niagara asset."),
			Schema({ {TEXT("review_session_id"), StringProperty(TEXT("Active review session."))}, {TEXT("duration_seconds"), NumberProperty(TEXT("Sampling duration."))}, {TEXT("sample_count"), NumberProperty(TEXT("Number of frames, 2-120."))}, {TEXT("padding"), NumberProperty(TEXT("Fractional padding, 0-2."))} }, {TEXT("review_session_id")}), &FVFXForgeVFXReviewToolset::AnalyzeBounds },
		{ TEXT("set_niagara_fixed_bounds"), TEXT("Transactionally write explicit fixed bounds to a Niagara System, compile/read back, optionally save, and roll back on failure."),
			Schema({ {TEXT("asset_path"), StringProperty(TEXT("Niagara System asset path."))}, {TEXT("min"), ObjectProperty(TEXT("Local bounds minimum x/y/z."))}, {TEXT("max"), ObjectProperty(TEXT("Local bounds maximum x/y/z."))}, {TEXT("save_asset"), BoolProperty(TEXT("Save the package after verification."))} }, {TEXT("asset_path"), TEXT("min"), TEXT("max"), TEXT("save_asset")}), &FVFXForgeVFXReviewToolset::SetFixedBounds },
	};
	for (const FEntry& Entry : Entries)
	{
		FVFXForgeToolDefinition Definition;
		Definition.ToolsetName = ReviewToolsetName;
		Definition.Name = Entry.Name;
		Definition.Description = Entry.Description;
		Definition.InputSchema = Entry.InputSchema;
		if (Definition.Name == TEXT("start_vfx_review_sweep"))
		{
			auto Views=MakeShared<FJsonObject>(); Views->SetStringField(TEXT("type"),TEXT("array")); Views->SetNumberField(TEXT("minItems"),1);Views->SetNumberField(TEXT("maxItems"),3);
			auto Item=StringProperty(TEXT("Default front, side (90 degrees from front), top_down. Legacy combat (45 degrees) supported."));Item->SetArrayField(TEXT("enum"),{MakeShared<FJsonValueString>(TEXT("front")),MakeShared<FJsonValueString>(TEXT("side")),MakeShared<FJsonValueString>(TEXT("combat")),MakeShared<FJsonValueString>(TEXT("top_down"))});Views->SetObjectField(TEXT("items"),Item);
			Definition.InputSchema->GetObjectField(TEXT("properties"))->SetObjectField(TEXT("camera_views"),Views);
		}
		if (Definition.Name == TEXT("capture_vfx_review_sequence"))
		{
            Definition.InputSchema->GetObjectField(TEXT("properties"))->SetObjectField(TEXT("continuous_simulation"),BoolProperty(TEXT("Default false for compatibility. True initializes once for all recorded ages; required for temporal art evidence.")));
			Definition.InputSchema->GetObjectField(TEXT("properties"))->SetObjectField(TEXT("effect_name"), StringProperty(TEXT("Optional filesystem effect label, letters/digits/underscore starting with a letter. Defaults to system name without NS_.")));
			Definition.InputSchema->GetObjectField(TEXT("properties"))->SetObjectField(TEXT("capture_name"), StringProperty(TEXT("Optional descriptive capture label, letters/digits/underscore starting with a letter. Defaults to Capture. Forge allocates NN_Name and captures.json under Saved/Forge/Effects.")));
			auto Times=MakeShared<FJsonObject>();Times->SetStringField(TEXT("type"),TEXT("array"));Times->SetNumberField(TEXT("minItems"),3);Times->SetNumberField(TEXT("maxItems"),VFXForgeCaptureLimits::MaxSequenceFrames);Times->SetObjectField(TEXT("items"),NumberProperty(TEXT("Exact simulation age0..60 seconds.")));Times->SetStringField(TEXT("description"),TEXT("Optional strictly increasing exact ages,3..240 (more than 30 requires continuous_simulation). Cannot combine with start_seconds/end_seconds/frame_count. Not display timestamps or a repeatability certificate."));Definition.InputSchema->GetObjectField(TEXT("properties"))->SetObjectField(TEXT("sample_times_seconds"),Times);
			Definition.InputSchema->GetObjectField(TEXT("properties"))->SetObjectField(TEXT("manual_exposure_ev100"),NumberProperty(TEXT("Optional fixed viewport EV100,-16..32; restored on every return. Omit to preserve legacy exposure.")));
			Definition.InputSchema->GetObjectField(TEXT("properties"))->SetObjectField(TEXT("camera_yaw_offset_degrees"),NumberProperty(TEXT("Optional world-Z rotation of the automatic preset camera, -180..180, default0.")));
			Definition.InputSchema->GetObjectField(TEXT("properties"))->SetObjectField(TEXT("random_seed_offset"),NumberProperty(TEXT("Optional signed int32 component seed offset. Requires authored deterministic stateful emitters; does not certify external data/time repeatability. Restored afterwards.")));
			Definition.InputSchema->GetObjectField(TEXT("properties"))->SetObjectField(
				TEXT("simulation_step_seconds"), NumberProperty(TEXT("DesiredAge integration step: default 1/60; finite range 1/240..1/15 seconds. This is not display FPS.")));
			Definition.InputSchema->GetObjectField(TEXT("properties"))->SetObjectField(
				TEXT("sample_cpu_particles"), BoolProperty(TEXT("Optional CPU Position/HomePosition/Velocity buffer samples, up to 16 per emitter per frame. GPU readback is not attempted.")));
		}
        if (Definition.Name == TEXT("record_vfx_art_review"))
        {
            Definition.InputSchema->GetObjectField(TEXT("properties"))->SetObjectField(TEXT("visual_comparison"),VFXForgeVisualComparison::Schema());
            auto TextureChecks = MakeShared<FJsonObject>();
            TextureChecks->SetStringField(TEXT("type"), TEXT("array"));
            TextureChecks->SetNumberField(TEXT("minItems"), 10);
            TextureChecks->SetNumberField(TEXT("maxItems"), 10);
            TextureChecks->SetObjectField(TEXT("items"), ObjectProperty(TEXT("id, status, observed, evidence [{capture_index,frame_index}]. Pass/fail require evidence. Unknown or not_applicable requires an explanation in observed.")));
            TextureChecks->SetStringField(TEXT("description"), TEXT("Required for handoff. IDs: visible_texture_repetition, uv_stretching, texture_swimming, texture_seams, texture_aliasing, mipmap_shimmering, banding, overly_sharp_alpha, uv_distortion_artifacts, normal_map_artifacts."));
            Definition.InputSchema->GetObjectField(TEXT("properties"))->SetObjectField(TEXT("texture_artifact_checks"), TextureChecks);
            Definition.InputSchema->GetObjectField(TEXT("properties"))->SetObjectField(TEXT("effect_axes"),ObjectProperty(TEXT("Optional orthogonal unit directions {front:{x,y,z},side:{x,y,z},up:{x,y,z}} in world space. Required for explicit camera coverage. Pose-derived coverage within10deg, never trusts view labels.")));
            auto Paths=MakeShared<FJsonObject>();Paths->SetStringField(TEXT("type"),TEXT("array"));Paths->SetNumberField(TEXT("minItems"),1);Paths->SetNumberField(TEXT("maxItems"),3);Paths->SetObjectField(TEXT("items"),StringProperty(TEXT("Owned sequence_manifest.json path.")));
            auto Rows=MakeShared<FJsonObject>();Rows->SetStringField(TEXT("type"),TEXT("array"));Rows->SetNumberField(TEXT("minItems"),7);Rows->SetNumberField(TEXT("maxItems"),7);Rows->SetObjectField(TEXT("items"),ObjectProperty(TEXT("id, status, expected, observed, evidence [{capture_index,frame_index}]; zero-based indices.")));
            Definition.InputSchema->GetObjectField(TEXT("properties"))->SetObjectField(TEXT("capture_manifests"),Paths);
            Definition.InputSchema->GetObjectField(TEXT("properties"))->SetObjectField(TEXT("criteria"),Rows);
        }
		Definition.Execute.BindRaw(this, Entry.Method);
		FString Error;
		if (!Registry.RegisterTool(Definition, Error)) UE_LOG(LogTemp, Error, TEXT("Forge VFXReview: failed to register %s: %s"), *Entry.Name, *Error);
	}
	FVFXForgeToolDefinition ReadyTool;
	ReadyTool.Name=TEXT("check_vfx_review_ready");ReadyTool.ToolsetName=TEXT("VFXReview");
	ReadyTool.Description=TEXT("Read-only current compile/stack, persisted layer intent and fresh art evidence coverage. Warn by default; owner Config/ForgeReviewGate.json readiness_mode=enforce opts in. Runtime/performance remain unknown. No asset edits, publication or human approval.");
	ReadyTool.InputSchema=Schema({{TEXT("asset_path"),StringProperty(TEXT("Exact Niagara system."))},{TEXT("analysis_id"),StringProperty(TEXT("Optional persisted Knowledge analysis ID; missing is unknown, not inferred."))},{TEXT("art_review"),ObjectProperty(TEXT("Optional record_vfx_art_review arguments. Revalidates hashes/source/controls without writing a sidecar; missing evidence remains unknown."))}},{TEXT("asset_path")});
	ReadyTool.Execute.BindRaw(this,&FVFXForgeVFXReviewToolset::CheckReviewReady);
	FString ReadyError;if(!Registry.RegisterTool(ReadyTool,ReadyError))UE_LOG(LogTemp,Error,TEXT("Review readiness registration: %s"),*ReadyError);
}

bool FVFXForgeVFXReviewToolset::GetNiagaraEditorContext(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult) const
{
	if (!IsInGameThread())
	{
		OutResult = ReviewError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara Editor context must be read on the Unreal game thread."));
		return false;
	}
	FString RequestedPath;
	if (Input.IsValid()) Input->TryGetStringField(TEXT("system_path"), RequestedPath);
	const TArray<UNiagaraComponent*> Components = FindNiagaraEditorPreviewComponents();
	TArray<TSharedPtr<FJsonValue>> CandidateValues;
	UNiagaraComponent* Selected = nullptr;
	for (UNiagaraComponent* Component : Components)
	{
		TSharedRef<FJsonObject> Candidate = PreviewCandidateJson(*Component);
		const bool bMatches = RequestedPath.IsEmpty()
			? Components.Num() == 1
			: Component->GetAsset()->GetPathName() == RequestedPath;
		Candidate->SetBoolField(TEXT("selected_by_request"), bMatches);
		if (bMatches && !Selected) Selected = Component;
		CandidateValues.Add(MakeShared<FJsonValueObject>(Candidate));
	}

	int32 VisiblePreviewCount = 0;
	if (FSlateApplication::IsInitialized())
	{
		TArray<TSharedRef<SWindow>> Windows;
		FSlateApplication::Get().GetAllVisibleWindowsOrdered(Windows);
		for (const TSharedRef<SWindow>& Window : Windows)
		{
			TArray<TSharedRef<SWidget>> Widgets;
			CollectVisibleWidgetsByType(Window, TEXT("SNiagaraSystemViewport"), Widgets);
			for (const TSharedRef<SWidget>& Widget : Widgets)
			{
				const FVector2D Size = Widget->GetCachedGeometry().GetLocalSize();
				if (Size.X >= 32.0 && Size.Y >= 32.0) ++VisiblePreviewCount;
			}
		}
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetArrayField(TEXT("preview_candidates"), CandidateValues);
	OutResult->SetNumberField(TEXT("preview_candidate_count"), Components.Num());
	OutResult->SetNumberField(TEXT("visible_preview_count"), VisiblePreviewCount);
	OutResult->SetBoolField(TEXT("target_resolved"), Selected != nullptr);
	OutResult->SetBoolField(TEXT("direct_preview_capture_ready"), VisiblePreviewCount == 1);
	OutResult->SetBoolField(TEXT("selected_stack_entry_supported"), false);
	OutResult->SetStringField(TEXT("selected_stack_entry_limitation"), TEXT("Niagara's selected emitter/module stack state is private editor API in UE 5.7; Forge intentionally does not depend on it."));
	OutResult->SetBoolField(TEXT("preview_camera_control_supported"), false);
	OutResult->SetStringField(TEXT("preview_camera_limitation"), TEXT("Direct Niagara Preview camera control is private editor API; capture reads the visible camera without changing it."));
	if (!Selected)
	{
		OutResult->SetStringField(TEXT("resolution_hint"), Components.IsEmpty()
			? TEXT("Open a Niagara System asset and keep its Preview pane initialized.")
			: TEXT("Pass one exact system_path from preview_candidates to target a component deterministically."));
		return true;
	}

	UNiagaraSystem* System = Selected->GetAsset();
	OutResult->SetObjectField(TEXT("target"), PreviewCandidateJson(*Selected));
	TArray<TSharedPtr<FJsonValue>> Emitters;
	TMap<FName, const FNiagaraEmitterInstance*> RuntimeEmitters;
	if (const FNiagaraSystemInstanceControllerPtr Controller = Selected->GetSystemInstanceController())
	{
		if (const FNiagaraSystemInstance* Instance = (Controller->IsValid() && Controller->IsSolo()) ? Controller->GetSoloSystemInstance() : nullptr)
		{
			for (const FNiagaraEmitterInstanceRef& Emitter : Instance->GetEmitters()) RuntimeEmitters.Add(Emitter->GetEmitterHandle().GetName(), &Emitter.Get());
		}
	}
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		TSharedRef<FJsonObject> Emitter = MakeShared<FJsonObject>();
		Emitter->SetStringField(TEXT("name"), Handle.GetName().ToString());
		Emitter->SetBoolField(TEXT("authored_enabled"), Handle.GetIsEnabled());
		const FNiagaraEmitterInstance* Runtime = RuntimeEmitters.FindRef(Handle.GetName());
		Emitter->SetBoolField(TEXT("runtime_resolved"), Runtime != nullptr);
		if (Runtime)
		{
			Emitter->SetBoolField(TEXT("disabled_by_preview_isolation"), Runtime->IsDisabledFromIsolation());
			Emitter->SetNumberField(TEXT("particle_count"), Runtime->GetNumParticles());
		}
		Emitters.Add(MakeShared<FJsonValueObject>(Emitter));
	}
	OutResult->SetArrayField(TEXT("emitters"), Emitters);

	TArray<FPreviewParameterValue> Parameters;
	TSharedPtr<FJsonObject> ParameterError;
	if (SnapshotPreviewParameters(*Selected, *System, {}, Parameters, ParameterError))
	{
		TArray<TSharedPtr<FJsonValue>> ParameterValues;
		for (const FPreviewParameterValue& Parameter : Parameters) ParameterValues.Add(MakeShared<FJsonValueObject>(PreviewParameterJson(Parameter)));
		OutResult->SetArrayField(TEXT("tunable_user_parameters"), ParameterValues);
	}
	else if (ParameterError.IsValid())
	{
		OutResult->SetObjectField(TEXT("parameter_read_warning"), ParameterError.ToSharedRef());
	}

	TSharedPtr<FJsonObject> Diagnostics;
	TSharedRef<FJsonObject> DiagnosticInput = MakeShared<FJsonObject>();
	DiagnosticInput->SetStringField(TEXT("system_path"), System->GetPathName());
	if (GetNiagaraCompileDiagnostics(DiagnosticInput, Diagnostics) && Diagnostics.IsValid())
	{
		OutResult->SetObjectField(TEXT("compile_diagnostics"), Diagnostics.ToSharedRef());
	}
	return true;
}

bool FVFXForgeVFXReviewToolset::ControlNiagaraEditorPreview(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult) const
{
	if (!IsInGameThread())
	{
		OutResult = ReviewError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara Preview control must execute on the Unreal game thread."));
		return false;
	}
	FString Action;
	if (!RequiredString(Input, TEXT("action"), Action, OutResult)) return false;
	Action = Action.ToLower();
	UNiagaraComponent* Component = ResolveNiagaraEditorPreviewComponent(Input, OutResult);
	if (!Component) return false;
	if (Action == TEXT("play"))
	{
		Component->SetAgeUpdateMode(ENiagaraAgeUpdateMode::TickDeltaTime);
		Component->SetPaused(false);
		if (!Component->IsActive()) Component->Activate(true);
	}
	else if (Action == TEXT("pause"))
	{
		Component->SetPaused(true);
	}
	else if (Action == TEXT("restart"))
	{
		const bool bWasPaused = Component->IsPaused();
		Component->ReinitializeSystem();
		Component->SetPaused(bWasPaused);
	}
	else if (Action == TEXT("seek"))
	{
		double Time = 0.0;
		if (!OptionalFiniteNumber(Input, TEXT("time_seconds"), -1.0, 0.0, 600.0, Time, OutResult) || Time < 0.0)
		{
			if (!OutResult.IsValid()) OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("seek requires time_seconds in [0, 600]."));
			return false;
		}
		Component->SetPaused(false);
		Component->SetAgeUpdateMode(ENiagaraAgeUpdateMode::DesiredAge);
		Component->SetCanRenderWhileSeeking(true);
		Component->SetSeekDelta(1.0f / 60.0f);
		Component->SeekToDesiredAge(static_cast<float>(Time));
		Component->TickComponent(0.0f, LEVELTICK_All, nullptr);
		Component->MarkRenderDynamicDataDirty();
		Component->SetPaused(true);
	}
	else
	{
		OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("action must be play, pause, restart, or seek."));
		return false;
	}
	OutResult = PreviewCandidateJson(*Component);
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("action"), Action);
	OutResult->SetBoolField(TEXT("asset_saved"), false);
	return true;
}

bool FVFXForgeVFXReviewToolset::SetNiagaraEditorPreviewParameters(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult) const
{
	if (!IsInGameThread())
	{
		OutResult = ReviewError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara Preview parameter tuning must execute on the Unreal game thread."));
		return false;
	}
	UNiagaraComponent* Component = ResolveNiagaraEditorPreviewComponent(Input, OutResult);
	if (!Component) return false;
	TArray<FPreviewParameterValue> Parameters;
	if (!ParsePreviewParameterArray(*Component, *Component->GetAsset(), Input, TEXT("parameters"), Parameters, OutResult)) return false;
	bool bRestart = true;
	if (Input.IsValid() && Input->HasField(TEXT("restart_system")) && !Input->TryGetBoolField(TEXT("restart_system"), bRestart))
	{
		OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("restart_system must be boolean."));
		return false;
	}
	if (!ApplyPreviewParameterValues(*Component, Parameters, bRestart, OutResult)) return false;
	TArray<TSharedPtr<FJsonValue>> Applied;
	for (const FPreviewParameterValue& Parameter : Parameters) Applied.Add(MakeShared<FJsonValueObject>(PreviewParameterJson(Parameter)));
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("system_path"), Component->GetAsset()->GetPathName());
	OutResult->SetArrayField(TEXT("applied_parameters"), Applied);
	OutResult->SetBoolField(TEXT("system_restarted"), bRestart);
	OutResult->SetBoolField(TEXT("asset_saved"), false);
	OutResult->SetStringField(TEXT("scope"), TEXT("niagara_editor_preview_component_only"));
	return true;
}

bool FVFXForgeVFXReviewToolset::GetNiagaraCompileDiagnostics(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult) const
{
	return ReadCompileDiagnostics(Input,OutResult);
}

bool FVFXForgeVFXReviewToolset::ReadCompileDiagnostics(
	const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = ReviewError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara compile status must be read on the Unreal game thread."));
		return false;
	}
	FString SystemPath;
	const bool bHasAssetPath = Input.IsValid() && Input->TryGetStringField(TEXT("asset_path"), SystemPath) && !SystemPath.IsEmpty();
	FString LegacySystemPath;
	const bool bHasSystemPath = Input.IsValid() && Input->TryGetStringField(TEXT("system_path"), LegacySystemPath) && !LegacySystemPath.IsEmpty();
	if (bHasAssetPath && bHasSystemPath && SystemPath != LegacySystemPath)
	{
		OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("asset_path and system_path must match when both are provided."));
		return false;
	}
	if (!bHasAssetPath && !bHasSystemPath)
	{
		OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("asset_path is required (system_path remains a supported legacy alias)."));
		return false;
	}
	if (!bHasAssetPath) SystemPath = LegacySystemPath;
	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *SystemPath);
	if (!System)
	{
		OutResult = ReviewError(TEXT("ASSET_NOT_FOUND"), TEXT("system_path does not resolve to a Niagara System."));
		return false;
	}
	TArray<TSharedPtr<FJsonValue>> Scripts;
	int32 ErrorCount = 0;
	int32 WarningCount = 0;
	auto Append = [&Scripts, &ErrorCount, &WarningCount](const FString& Stage, const UNiagaraScript* Script)
	{
		TSharedRef<FJsonObject> Diagnostic = PreviewScriptDiagnostic(Stage, Script);
		bool bError = false;
		bool bWarning = false;
		Diagnostic->TryGetBoolField(TEXT("has_error"), bError);
		Diagnostic->TryGetBoolField(TEXT("has_warning"), bWarning);
		ErrorCount += bError ? 1 : 0;
		WarningCount += bWarning ? 1 : 0;
		Scripts.Add(MakeShared<FJsonValueObject>(Diagnostic));
	};
	Append(TEXT("SystemSpawn"), System->GetSystemSpawnScript());
	Append(TEXT("SystemUpdate"), System->GetSystemUpdateScript());
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		const FVersionedNiagaraEmitterData* Data = Instance.Emitter ? Instance.GetEmitterData() : nullptr;
		if (!Data) continue;
		TArray<UNiagaraScript*> EmitterScripts;
		Data->GetScripts(EmitterScripts, /*bCompilableOnly=*/true, /*bEnabledOnly=*/false);
		for (UNiagaraScript* Script : EmitterScripts)
		{
			Append(FString::Printf(TEXT("%s/%s"), *Handle.GetName().ToString(), Script ? *StaticEnum<ENiagaraScriptUsage>()->GetNameStringByValue(static_cast<int64>(Script->GetUsage())) : TEXT("Unknown")), Script);
		}
	}
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("system_path"), System->GetPathName());
	OutResult->SetStringField(TEXT("asset_path"), System->GetPathName());
	OutResult->SetBoolField(TEXT("outstanding_compilation"), System->HasOutstandingCompilationRequests(true));
	OutResult->SetNumberField(TEXT("error_script_count"), ErrorCount);
	OutResult->SetNumberField(TEXT("warning_script_count"), WarningCount);
	OutResult->SetBoolField(TEXT("compile_healthy"), ErrorCount == 0 && !System->HasOutstandingCompilationRequests(true));
	OutResult->SetArrayField(TEXT("scripts"), Scripts);
	OutResult->SetStringField(TEXT("diagnostic_scope"), TEXT("public compile status, VM validity and cached native compile events"));
	OutResult->SetStringField(TEXT("message_limitation"), TEXT("Cached events can describe the previous compile when source is dirty/pending. Empty events are not proof of no errors. GPU shader diagnostics are not fully covered."));
	OutResult->SetObjectField(TEXT("native_compile_messages"), VFXForgeNiagaraCompileMessages::ReadSystem(*System));
	// A clean compile does not validate renderer-info DIs or other stack warnings.
	auto StackInput = MakeShared<FJsonObject>();
	StackInput->SetStringField(TEXT("asset_path"), System->GetPathName());
	TSharedPtr<FJsonObject> StackReport;
	const bool StackReadSucceeded = VFXForgeNiagaraStackIssues::Read(StackInput, StackReport);
	VFXForgeNiagaraStackIssues::AppendValidationSummary(*OutResult, StackReport, StackReadSucceeded);
	return true;
}

bool FVFXForgeVFXReviewToolset::ProfileNiagaraEditorPreview(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult) const
{
	if (!IsInGameThread())
	{
		OutResult = ReviewError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara Preview profiling must execute on the Unreal game thread."));
		return false;
	}
	UNiagaraComponent* Component = ResolveNiagaraEditorPreviewComponent(Input, OutResult);
	if (!Component) return false;
	UNiagaraSystem* System = Component->GetAsset();
	Component->UpdateBounds();
	int32 TotalParticles = 0;
	bool bParticleCountMeasured = false;
	TMap<FName, const FNiagaraEmitterInstance*> RuntimeEmitters;
	if (const FNiagaraSystemInstanceControllerPtr Controller = Component->GetSystemInstanceController())
	{
		if (const FNiagaraSystemInstance* Instance = (Controller->IsValid() && Controller->IsSolo()) ? Controller->GetSoloSystemInstance() : nullptr)
		{
			for (const FNiagaraEmitterInstanceRef& Emitter : Instance->GetEmitters())
			{
				TotalParticles += Emitter->GetNumParticles();
				RuntimeEmitters.Add(Emitter->GetEmitterHandle().GetName(), &Emitter.Get());
			}
			bParticleCountMeasured = true;
		}
	}
	int32 RendererCount = 0;
	int32 EnabledRendererCount = 0;
	int32 GpuEmitterCount = 0;
	TArray<TSharedPtr<FJsonValue>> Emitters;
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		TSharedRef<FJsonObject> EmitterObject = MakeShared<FJsonObject>();
		EmitterObject->SetStringField(TEXT("name"), Handle.GetName().ToString());
		EmitterObject->SetBoolField(TEXT("authored_enabled"), Handle.GetIsEnabled());
		const FNiagaraEmitterInstance* Runtime = RuntimeEmitters.FindRef(Handle.GetName());
		EmitterObject->SetBoolField(TEXT("runtime_resolved"), Runtime != nullptr);
		EmitterObject->SetNumberField(TEXT("particle_count"), Runtime ? Runtime->GetNumParticles() : 0);
		if (!Runtime) EmitterObject->SetField(TEXT("particle_count"), MakeShared<FJsonValueNull>());
		if (Runtime) EmitterObject->SetBoolField(TEXT("disabled_by_preview_isolation"), Runtime->IsDisabledFromIsolation());
		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		const FVersionedNiagaraEmitterData* Data = Instance.Emitter ? Instance.GetEmitterData() : nullptr;
		int32 ThisRendererCount = 0;
		int32 ThisEnabledRendererCount = 0;
		if (Data)
		{
			ThisRendererCount = Data->GetRenderers().Num();
			RendererCount += ThisRendererCount;
			GpuEmitterCount += Data->SimTarget == ENiagaraSimTarget::GPUComputeSim ? 1 : 0;
			for (const UNiagaraRendererProperties* Renderer : Data->GetRenderers())
			{
				if (Renderer && Renderer->GetIsEnabled() && Renderer->IsSimTargetSupported(Data->SimTarget)) ++ThisEnabledRendererCount;
			}
			EnabledRendererCount += ThisEnabledRendererCount;
			EmitterObject->SetStringField(TEXT("sim_target"), Data->SimTarget == ENiagaraSimTarget::GPUComputeSim ? TEXT("GPUComputeSim") : TEXT("CPUSim"));
		}
		EmitterObject->SetNumberField(TEXT("renderer_count"), ThisRendererCount);
		EmitterObject->SetNumberField(TEXT("enabled_renderer_count"), ThisEnabledRendererCount);
		Emitters.Add(MakeShared<FJsonValueObject>(EmitterObject));
	}
	FString BoundsSource;
	const FBox RuntimeBounds = ResolveRuntimeWorldBounds(*Component, BoundsSource);
	TSharedRef<FJsonObject> Measured = MakeShared<FJsonObject>();
	Measured->SetBoolField(TEXT("particle_count_measured"), bParticleCountMeasured);
	Measured->SetNumberField(TEXT("particle_count"), TotalParticles);
	if (!bParticleCountMeasured) Measured->SetField(TEXT("particle_count"), MakeShared<FJsonValueNull>());
	Measured->SetNumberField(TEXT("emitter_count"), System->GetEmitterHandles().Num());
	Measured->SetNumberField(TEXT("gpu_emitter_count"), GpuEmitterCount);
	Measured->SetNumberField(TEXT("renderer_count"), RendererCount);
	Measured->SetNumberField(TEXT("enabled_renderer_count"), EnabledRendererCount);
	Measured->SetStringField(TEXT("bounds_source"), BoundsSource);
	Measured->SetObjectField(TEXT("world_bounds"), BoxJson(RuntimeBounds));
	Measured->SetArrayField(TEXT("per_emitter"), Emitters);
	Measured->SetObjectField(TEXT("playback"), PreviewCandidateJson(*Component));
	TSharedRef<FJsonObject> Proxies = MakeShared<FJsonObject>();
	Proxies->SetNumberField(TEXT("upper_bound_renderer_draw_submissions"), EnabledRendererCount);
	Proxies->SetStringField(TEXT("draw_submission_note"), TEXT("Renderer count is a structural upper-bound proxy, not a measured RHI draw-call count."));
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("system_path"), System->GetPathName());
	OutResult->SetObjectField(TEXT("measured"), Measured);
	OutResult->SetObjectField(TEXT("proxies"), Proxies);
	return true;
}

bool FVFXForgeVFXReviewToolset::BeginNiagaraPreviewTuning(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult) const
{
	if (!IsInGameThread())
	{
		OutResult = ReviewError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara Preview tuning must execute on the Unreal game thread."));
		return false;
	}
	UNiagaraComponent* Component = ResolveNiagaraEditorPreviewComponent(Input, OutResult);
	if (!Component) return false;
	for (const TPair<FString, FState::FPreviewTuningSession>& Pair : State->PreviewTuningSessions)
	{
		if (Pair.Value.Component.Get() == Component)
		{
			OutResult = ReviewError(TEXT("TUNING_SESSION_ALREADY_ACTIVE"), FString::Printf(TEXT("This Preview component already has tuning_session_id %s."), *Pair.Key));
			return false;
		}
	}
	TArray<FString> Names;
	if (Input.IsValid() && Input->HasField(TEXT("parameter_names")))
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Input->TryGetArrayField(TEXT("parameter_names"), Values) || !Values || Values->IsEmpty() || Values->Num() > 64)
		{
			OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("parameter_names must contain 1-64 strings when supplied."));
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Value : *Values)
		{
			FString Name;
			if (!Value.IsValid() || !Value->TryGetString(Name) || Name.IsEmpty())
			{
				OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("Every parameter_names entry must be a non-empty string."));
				return false;
			}
			Names.Add(Name);
		}
	}
	FState::FPreviewTuningSession Session;
	Session.Id = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	Session.SystemPath = Component->GetAsset()->GetPathName();
	Session.Component = Component;
	Session.System = Component->GetAsset();
	Session.StartedAt = FDateTime::UtcNow();
	if (!SnapshotPreviewParameters(*Component, *Component->GetAsset(), Names, Session.Baseline, OutResult)) return false;
	const FString SessionId = Session.Id;
	TArray<TSharedPtr<FJsonValue>> Baseline;
	for (const FPreviewParameterValue& Parameter : Session.Baseline) Baseline.Add(MakeShared<FJsonValueObject>(PreviewParameterJson(Parameter)));
	State->PreviewTuningSessions.Add(SessionId, MoveTemp(Session));
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("tuning_session_id"), SessionId);
	OutResult->SetStringField(TEXT("system_path"), Component->GetAsset()->GetPathName());
	OutResult->SetArrayField(TEXT("baseline"), Baseline);
	OutResult->SetNumberField(TEXT("parameter_count"), Baseline.Num());
	OutResult->SetBoolField(TEXT("backup_asset_created"), false);
	OutResult->SetStringField(TEXT("storage_scope"), TEXT("memory_only"));
	return true;
}

bool FVFXForgeVFXReviewToolset::ApplyNiagaraPreviewPreset(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult) const
{
	FString Id;
	FString PresetName;
	if (!RequiredString(Input, TEXT("tuning_session_id"), Id, OutResult)
		|| !RequiredString(Input, TEXT("preset_name"), PresetName, OutResult)) return false;
	FState::FPreviewTuningSession* Session = ResolvePreviewTuningSession(*State, Id, OutResult);
	if (!Session) return false;
	UNiagaraComponent* Component = Session->Component.Get();
	UNiagaraSystem* System = Session->System.Get();
	TArray<FPreviewParameterValue> Parameters;
	if (!ParsePreviewParameterArray(*Component, *System, Input, TEXT("parameters"), Parameters, OutResult)) return false;
	TMap<FName, FString> BaselineTypes;
	for (const FPreviewParameterValue& Baseline : Session->Baseline) BaselineTypes.Add(FName(*Baseline.Name), Baseline.Type);
	for (const FPreviewParameterValue& Parameter : Parameters)
	{
		const FString* BaselineType = BaselineTypes.Find(FName(*Parameter.Name));
		if (!BaselineType || *BaselineType != Parameter.Type)
		{
			OutResult = ReviewError(TEXT("PARAMETER_OUTSIDE_TUNING_SESSION"), FString::Printf(TEXT("'%s' was not captured in this tuning session with type %s."), *Parameter.Name, *Parameter.Type));
			return false;
		}
	}
	bool bRestart = true;
	if (Input.IsValid() && Input->HasField(TEXT("restart_system")) && !Input->TryGetBoolField(TEXT("restart_system"), bRestart))
	{
		OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("restart_system must be boolean."));
		return false;
	}
	if (!ApplyPreviewParameterValues(*Component, Parameters, bRestart, OutResult)) return false;
	Session->Presets.Add(PresetName, Parameters);
	TArray<TSharedPtr<FJsonValue>> Applied;
	for (const FPreviewParameterValue& Parameter : Parameters) Applied.Add(MakeShared<FJsonValueObject>(PreviewParameterJson(Parameter)));
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("tuning_session_id"), Id);
	OutResult->SetStringField(TEXT("preset_name"), PresetName);
	OutResult->SetArrayField(TEXT("applied_parameters"), Applied);
	OutResult->SetBoolField(TEXT("system_restarted"), bRestart);
	OutResult->SetBoolField(TEXT("asset_saved"), false);
	return true;
}

bool FVFXForgeVFXReviewToolset::RestoreNiagaraPreviewTuning(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult) const
{
	FString Id;
	if (!RequiredString(Input, TEXT("tuning_session_id"), Id, OutResult)) return false;
	FState::FPreviewTuningSession* Session = ResolvePreviewTuningSession(*State, Id, OutResult);
	if (!Session) return false;
	FString PresetName;
	if (Input.IsValid()) Input->TryGetStringField(TEXT("preset_name"), PresetName);
	const TArray<FPreviewParameterValue>* Values = &Session->Baseline;
	FString RestoredState = TEXT("baseline");
	if (!PresetName.IsEmpty())
	{
		Values = Session->Presets.Find(PresetName);
		if (!Values)
		{
			OutResult = ReviewError(TEXT("PRESET_NOT_FOUND"), FString::Printf(TEXT("No preset named '%s' exists in this tuning session."), *PresetName));
			return false;
		}
		RestoredState = PresetName;
	}
	bool bRestart = true;
	if (Input.IsValid() && Input->HasField(TEXT("restart_system")) && !Input->TryGetBoolField(TEXT("restart_system"), bRestart))
	{
		OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("restart_system must be boolean."));
		return false;
	}
	if (!ApplyPreviewParameterValues(*Session->Component.Get(), *Values, bRestart, OutResult)) return false;
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("tuning_session_id"), Id);
	OutResult->SetStringField(TEXT("restored_state"), RestoredState);
	OutResult->SetNumberField(TEXT("parameter_count"), Values->Num());
	OutResult->SetBoolField(TEXT("system_restarted"), bRestart);
	OutResult->SetBoolField(TEXT("asset_saved"), false);
	return true;
}

bool FVFXForgeVFXReviewToolset::CommitNiagaraPreviewTuning(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult) const
{
	FString Id;
	if (!RequiredString(Input, TEXT("tuning_session_id"), Id, OutResult)) return false;
	bool bSaveAsset = false;
	if (!Input.IsValid() || !Input->TryGetBoolField(TEXT("save_asset"), bSaveAsset))
	{
		OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("save_asset is required and must be boolean."));
		return false;
	}
	FState::FPreviewTuningSession* Session = ResolvePreviewTuningSession(*State, Id, OutResult);
	if (!Session) return false;
	UNiagaraSystem* System = Session->System.Get();
	if (!System->GetPathName().StartsWith(TEXT("/Game/")))
	{
		OutResult = ReviewError(TEXT("TARGET_NOT_PROJECT_ASSET"), TEXT("Only /Game/ Niagara Systems can receive committed tuning values."));
		return false;
	}
	FString PresetName;
	Input->TryGetStringField(TEXT("preset_name"), PresetName);
	TArray<FPreviewParameterValue> Values;
	if (!PresetName.IsEmpty())
	{
		const TArray<FPreviewParameterValue>* Preset = Session->Presets.Find(PresetName);
		if (!Preset)
		{
			OutResult = ReviewError(TEXT("PRESET_NOT_FOUND"), FString::Printf(TEXT("No preset named '%s' exists in this tuning session."), *PresetName));
			return false;
		}
		Values = *Preset;
	}
	else
	{
		TArray<FString> Names;
		for (const FPreviewParameterValue& Baseline : Session->Baseline) Names.Add(Baseline.Name);
		if (!SnapshotPreviewParameters(*Session->Component.Get(), *System, Names, Values, OutResult)) return false;
	}
	TArray<VFXForgeReviewDefaultRecovery::FItem> RequestedDefaults;
	for (const auto& Value : Values) { VFXForgeReviewDefaultRecovery::FItem Item;Item.Name=Value.Name;Item.Type=Value.Type;RequestedDefaults.Add(MoveTemp(Item)); }
	VFXForgeReviewDefaultRecovery::FCheckpoint DefaultCheckpoint;FString CheckpointError;
	if (!VFXForgeReviewDefaultRecovery::Capture(*System, RequestedDefaults, DefaultCheckpoint, CheckpointError))
	{
		OutResult=ReviewError(TEXT("COMMIT_PREFLIGHT_FAILED"),CheckpointError);return false;
	}
	TArray<TSharedPtr<FJsonValue>> AppliedResults;
	TSharedPtr<FJsonObject> Recovery;
	auto RollBackAll = [&](bool DiskOutcomeUncertain=false)
	{
		int32 RestoreIndex=0;
		return VFXForgeReviewDefaultRecovery::Restore(*System,DefaultCheckpoint,
			[&](const TSharedPtr<FJsonObject>& RestoreInput,TSharedPtr<FJsonObject>& Receipt)
			{
#if WITH_DEV_AUTOMATION_TESTS
				if(RestoreIndex++==State->TestRestoreFailure){Receipt=ReviewError(TEXT("TEST_RESTORE_FAILURE"),TEXT("Injected native recovery failure."));return false;}
#else
				++RestoreIndex;
#endif
				return FVFXForgeNiagaraUserParameterOperations::SetUserParameterDefault(RestoreInput,Receipt);
			},Recovery,DiskOutcomeUncertain);
	};
	int32 WriteIndex=0;
	for (const FPreviewParameterValue& Value : Values)
	{
		TSharedRef<FJsonObject> SetInput = MakeShared<FJsonObject>();
		SetInput->SetStringField(TEXT("asset_path"), System->GetPathName());
		SetInput->SetStringField(TEXT("param_name"), Value.Name);
		SetInput->SetStringField(TEXT("param_type"), Value.Type);
		SetInput->SetField(TEXT("value"), Value.Value);
		SetInput->SetBoolField(TEXT("save_asset"), false);
		TSharedPtr<FJsonObject> SetResult;
		bool Written=false;
#if WITH_DEV_AUTOMATION_TESTS
		if(WriteIndex==State->TestWriteFailure)SetResult=ReviewError(TEXT("TEST_COMMIT_FAILURE"),TEXT("Injected native commit failure."));else
#endif
		Written=FVFXForgeNiagaraUserParameterOperations::SetUserParameterDefault(SetInput, SetResult);
		++WriteIndex;
		if (!Written || !SetResult.IsValid())
		{
			const bool Restored=RollBackAll();
			OutResult = ReviewError(TEXT("COMMIT_FAILED"), FString::Printf(TEXT("Failed while committing '%s'; recovery attempted. Inspect rollback_succeeded and parameter_recovery."), *Value.Name));
			OutResult->SetBoolField(TEXT("rollback_succeeded"),Restored);OutResult->SetObjectField(TEXT("recovery"),Recovery);
			if (SetResult.IsValid()) OutResult->SetObjectField(TEXT("cause"), SetResult.ToSharedRef());
			return false;
		}
		AppliedResults.Add(MakeShared<FJsonValueObject>(SetResult.ToSharedRef()));
	}
	bool Saved=true;
	if(bSaveAsset)
	{
#if WITH_DEV_AUTOMATION_TESTS
		if(State->TestSaveFailure)Saved=false;else
#endif
		Saved=UEditorLoadingAndSavingUtils::SavePackages({System->GetOutermost()},false);
	}
	if (bSaveAsset && !Saved)
	{
		const bool Restored=RollBackAll(true);
		OutResult = ReviewError(TEXT("SAVE_FAILED"), TEXT("Package save failed; memory recovery attempted, disk state is unverified. Inspect recovery receipt."));
		OutResult->SetBoolField(TEXT("rollback_succeeded"),Restored);OutResult->SetObjectField(TEXT("recovery"),Recovery);OutResult->SetBoolField(TEXT("disk_restoration_verified"),false);
		return false;
	}
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("tuning_session_id"), Id);
	OutResult->SetStringField(TEXT("system_path"), System->GetPathName());
	OutResult->SetStringField(TEXT("committed_source"), PresetName.IsEmpty() ? TEXT("current_preview_values") : PresetName);
	OutResult->SetArrayField(TEXT("parameter_results"), AppliedResults);
	OutResult->SetBoolField(TEXT("compile_complete"), !System->HasOutstandingCompilationRequests(true));
	OutResult->SetBoolField(TEXT("saved"), bSaveAsset);
	OutResult->SetBoolField(TEXT("rollback_guarantee"), false);
	OutResult->SetStringField(TEXT("rollback_scope"),TEXT("Supported default-store recovery is attempted and byte-verified on failure; not a durable whole-asset/disk checkpoint."));
	return true;
}
#if WITH_DEV_AUTOMATION_TESTS
bool FVFXForgeVFXReviewToolset::BeginPreviewTuningForTests(UNiagaraComponent& Component,FString& Id,TSharedPtr<FJsonObject>& Error)
{
	if(!Component.GetAsset())return false;
	FState::FPreviewTuningSession Session;Session.Id=FGuid::NewGuid().ToString(EGuidFormats::Digits);Session.Component=&Component;Session.System=Component.GetAsset();Session.SystemPath=Component.GetAsset()->GetPathName();Session.StartedAt=FDateTime::UtcNow();
	if(!SnapshotPreviewParameters(Component,*Component.GetAsset(),{},Session.Baseline,Error))return false;
	Id=Session.Id;State->PreviewTuningSessions.Add(Id,MoveTemp(Session));return true;
}
bool FVFXForgeVFXReviewToolset::CommitPreviewTuningForTests(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& Result) const{return CommitNiagaraPreviewTuning(Input,Result);}
void FVFXForgeVFXReviewToolset::InjectPreviewCommitFailureForTests(int32 WriteIndex,int32 RestoreIndex,bool SaveFailure){State->TestWriteFailure=WriteIndex;State->TestRestoreFailure=RestoreIndex;State->TestSaveFailure=SaveFailure;}
#endif

bool FVFXForgeVFXReviewToolset::EndNiagaraPreviewTuning(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult) const
{
	FString Id;
	if (!RequiredString(Input, TEXT("tuning_session_id"), Id, OutResult)) return false;
	FState::FPreviewTuningSession* Session = ResolvePreviewTuningSession(*State, Id, OutResult);
	if (!Session) return false;
	bool bRestoreBaseline = true;
	if (Input.IsValid() && Input->HasField(TEXT("restore_baseline")) && !Input->TryGetBoolField(TEXT("restore_baseline"), bRestoreBaseline))
	{
		OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("restore_baseline must be boolean."));
		return false;
	}
	if (bRestoreBaseline && !ApplyPreviewParameterValues(*Session->Component.Get(), Session->Baseline, true, OutResult)) return false;
	const FString SystemPath = Session->SystemPath;
	State->PreviewTuningSessions.Remove(Id);
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("tuning_session_id"), Id);
	OutResult->SetStringField(TEXT("system_path"), SystemPath);
	OutResult->SetBoolField(TEXT("baseline_restored"), bRestoreBaseline);
	OutResult->SetBoolField(TEXT("session_removed"), true);
	return true;
}

bool FVFXForgeVFXReviewToolset::CaptureNiagaraEditorPreview(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult) const
{
	if (!IsInGameThread())
	{
		OutResult = ReviewError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara editor preview capture must run on the Unreal game thread."));
		return false;
	}
	if (!FSlateApplication::IsInitialized())
	{
		OutResult = ReviewError(TEXT("SLATE_NOT_INITIALIZED"), TEXT("Slate is not initialized, so no Niagara editor preview can be captured."));
		return false;
	}

	UNiagaraComponent* TargetPreview = ResolveNiagaraEditorPreviewComponent(Input, OutResult);
	if (!TargetPreview) return false;
	TSharedPtr<FJsonObject> StackGate;
	if (!VFXForgeReviewGate::Check(TargetPreview->GetAsset()->GetPathName(), StackGate)) { OutResult=StackGate; return false; }
	TArray<TSharedRef<SWindow>> Windows;
	FSlateApplication::Get().GetAllVisibleWindowsOrdered(Windows);
	TArray<TSharedRef<SWidget>> NiagaraPreviewWidgets;
	for (const TSharedRef<SWindow>& Window : Windows)
	{
		CollectVisibleWidgetsByType(Window, TEXT("SNiagaraSystemViewport"), NiagaraPreviewWidgets);
	}

	TArray<TSharedRef<SWidget>> UsablePreviews;
	for (const TSharedRef<SWidget>& Preview : NiagaraPreviewWidgets)
	{
		const FVector2D Size = Preview->GetCachedGeometry().GetLocalSize();
		if (Size.X >= 32.0 && Size.Y >= 32.0)
		{
			UsablePreviews.Add(Preview);
		}
	}
	if (UsablePreviews.IsEmpty())
	{
		OutResult = ReviewError(
			TEXT("NO_VISIBLE_NIAGARA_PREVIEW"),
			TEXT("No visible Niagara System Preview tab was found. Open a Niagara System asset and keep its Preview pane visible, then capture again."));
		return false;
	}
	if (UsablePreviews.Num() > 1)
	{
		OutResult = ReviewError(
			TEXT("AMBIGUOUS_NIAGARA_PREVIEW"),
			FString::Printf(TEXT("Found %d visible Niagara System Preview panes. Leave only the target Niagara tab visible and capture again."), UsablePreviews.Num()));
		return false;
	}

	TArray<TSharedRef<SWidget>> RenderWidgets;
	CollectVisibleWidgetsByType(UsablePreviews[0], TEXT("SViewport"), RenderWidgets);
	const TSharedPtr<SWidget> RenderWidget = LargestWidget(RenderWidgets);
	if (!RenderWidget.IsValid())
	{
		OutResult = ReviewError(
			TEXT("NIAGARA_PREVIEW_RENDER_AREA_NOT_FOUND"),
			TEXT("The Niagara Preview pane is visible, but its render-area SViewport could not be resolved."));
		return false;
	}

	TArray<FColor> Pixels;
	FIntVector Size = FIntVector::ZeroValue;
	if (!FSlateApplication::Get().TakeScreenshot(RenderWidget.ToSharedRef(), Pixels, Size) || Pixels.IsEmpty())
	{
		OutResult = ReviewError(TEXT("CAPTURE_FAILED"), TEXT("Slate could not read pixels from the Niagara Preview render area."));
		return false;
	}

	const FString Directory = FPaths::ProjectSavedDir() / TEXT("VFXForge/NiagaraPreviewCaptures");
	const FString Filename = FString::Printf(
		TEXT("NiagaraPreview_%s.png"),
		*FGuid::NewGuid().ToString(EGuidFormats::Digits));
	const FString Path = FPaths::ConvertRelativePathToFull(Directory / Filename);
	if (!SaveSlatePixelsPng(Pixels, Size, Path, OutResult))
	{
		return false;
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("capture_path"), Path);
	OutResult->SetNumberField(TEXT("width"), Size.X);
	OutResult->SetNumberField(TEXT("height"), Size.Y);
	OutResult->SetStringField(TEXT("source_widget"), TEXT("SNiagaraSystemViewport/SViewport"));
	OutResult->SetStringField(TEXT("capture_scope"), TEXT("niagara_editor_preview_render_area"));
	for(const auto& Pair:StackGate->Values)OutResult->SetField(Pair.Key,Pair.Value);
	OutResult->SetStringField(TEXT("view_coverage"),TEXT("single_view"));
	if(WriteJson(FPaths::ChangeExtension(Path,TEXT("capture.json")),OutResult.ToSharedRef()).IsEmpty()){OutResult=ReviewError(TEXT("CAPTURE_MANIFEST_FAILED"),TEXT("Cannot persist preview stack evidence."));return false;}
	return true;
}

bool FVFXForgeVFXReviewToolset::CaptureNiagaraEditorPreviewSequence(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult) const
{
	if (!IsInGameThread())
	{
		OutResult = ReviewError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara Preview sequence capture must execute on the Unreal game thread."));
		return false;
	}
	UNiagaraComponent* Component = ResolveNiagaraEditorPreviewComponent(Input, OutResult);
	if (!Component) return false;
	TSharedPtr<FJsonObject> StackGate;
	if (!VFXForgeReviewGate::Check(Component->GetAsset()->GetPathName(), StackGate)) { OutResult=StackGate; return false; }
	TSharedPtr<SWidget> RenderWidget = ResolveVisibleNiagaraRenderWidget(OutResult);
	if (!RenderWidget.IsValid()) return false;
	const TArray<TSharedPtr<FJsonValue>>* TimestampValues = nullptr;
	if (!Input.IsValid() || !Input->TryGetArrayField(TEXT("timestamps_seconds"), TimestampValues)
		|| !TimestampValues || TimestampValues->Num() < 2 || TimestampValues->Num() > 30)
	{
		OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("timestamps_seconds must contain 2-30 ordered values."));
		return false;
	}
	TArray<double> Timestamps;
	double PreviousTime = -1.0;
	for (const TSharedPtr<FJsonValue>& Value : *TimestampValues)
	{
		double Time = 0.0;
		if (!Value.IsValid() || !Value->TryGetNumber(Time) || !FMath::IsFinite(Time)
			|| Time < 0.0 || Time > 600.0 || Time < PreviousTime)
		{
			OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("timestamps_seconds must be finite, ordered ascending, and inside [0, 600]."));
			return false;
		}
		Timestamps.Add(Time);
		PreviousTime = Time;
	}
	UNiagaraSystem* System = Component->GetAsset();
	FString SoloEmitter;
	Input->TryGetStringField(TEXT("solo_emitter"), SoloEmitter);
	if (!SoloEmitter.IsEmpty())
	{
		bool bFound = false;
		for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles()) bFound |= Handle.GetName().ToString().Equals(SoloEmitter, ESearchCase::IgnoreCase);
		if (!bFound)
		{
			OutResult = ReviewError(TEXT("EMITTER_NOT_FOUND"), FString::Printf(TEXT("No emitter named '%s' exists in this Niagara System."), *SoloEmitter));
			return false;
		}
	}

	const ENiagaraAgeUpdateMode OriginalAgeMode = Component->GetAgeUpdateMode();
	const float OriginalDesiredAge = Component->GetDesiredAge();
	const float OriginalSeekDelta = Component->GetSeekDelta();
	const bool bOriginalPaused = Component->IsPaused();
	float OriginalSimulationAge = OriginalDesiredAge;
	if (const FNiagaraSystemInstanceControllerPtr Controller = Component->GetSystemInstanceController())
	{
		if (const FNiagaraSystemInstance* Instance = (Controller->IsValid() && Controller->IsSolo()) ? Controller->GetSoloSystemInstance() : nullptr) OriginalSimulationAge = Instance->GetAge();
	}
	TMap<FName, bool> OriginalEmitterEnablement;
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles()) OriginalEmitterEnablement.Add(Handle.GetName(), Handle.GetIsEnabled());
	if (const FNiagaraSystemInstanceControllerPtr Controller = Component->GetSystemInstanceController())
	{
		if (const FNiagaraSystemInstance* Instance = (Controller->IsValid() && Controller->IsSolo()) ? Controller->GetSoloSystemInstance() : nullptr)
		{
			for (const FNiagaraEmitterInstanceRef& Emitter : Instance->GetEmitters())
			{
				OriginalEmitterEnablement.Add(Emitter->GetEmitterHandle().GetName(), !Emitter->IsDisabledFromIsolation());
			}
		}
	}
	auto RestorePreviewState = [&]()
	{
		Component->SetPaused(false);
		Component->ReinitializeSystem();
		for (const TPair<FName, bool>& Pair : OriginalEmitterEnablement) Component->SetEmitterEnable(Pair.Key, Pair.Value);
		Component->SetAgeUpdateMode(ENiagaraAgeUpdateMode::DesiredAge);
		Component->SetCanRenderWhileSeeking(true);
		Component->SetSeekDelta(OriginalSeekDelta);
		Component->SeekToDesiredAge(OriginalSimulationAge);
		Component->TickComponent(0.0f, LEVELTICK_All, nullptr);
		Component->SetDesiredAge(OriginalDesiredAge);
		Component->SetAgeUpdateMode(OriginalAgeMode);
		Component->SetPaused(bOriginalPaused);
		Component->MarkRenderDynamicDataDirty();
	};

	const FString CaptureId = FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(12);
	const FString Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("VFXForge/NiagaraPreviewCaptures/Sequences") / CaptureId);
	IFileManager::Get().MakeDirectory(*Directory, true);
	TArray<TSharedPtr<FJsonValue>> Frames;
	for (int32 Index = 0; Index < Timestamps.Num(); ++Index)
	{
		Component->SetPaused(false);
		Component->ReinitializeSystem();
		if (!SoloEmitter.IsEmpty())
		{
			for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
			{
				const bool bMatches = Handle.GetName().ToString().Equals(SoloEmitter, ESearchCase::IgnoreCase);
				Component->SetEmitterEnable(Handle.GetName(), bMatches && Handle.GetIsEnabled());
			}
		}
		Component->SetAgeUpdateMode(ENiagaraAgeUpdateMode::DesiredAge);
		Component->SetCanRenderWhileSeeking(true);
		Component->SetSeekDelta(1.0f / 60.0f);
		Component->SeekToDesiredAge(static_cast<float>(Timestamps[Index]));
		Component->TickComponent(0.0f, LEVELTICK_All, nullptr);
		Component->UpdateBounds();
		Component->MarkRenderTransformDirty();
		Component->MarkRenderDynamicDataDirty();
		FlushRenderingCommands();

		TArray<FColor> Pixels;
		FIntVector Size = FIntVector::ZeroValue;
		if (!FSlateApplication::Get().TakeScreenshot(RenderWidget.ToSharedRef(), Pixels, Size) || Pixels.IsEmpty())
		{
			RestorePreviewState();
			OutResult = ReviewError(TEXT("CAPTURE_FAILED"), FString::Printf(TEXT("Slate could not capture Niagara Preview frame %d."), Index));
			return false;
		}
		const FString FramePath = Directory / FString::Printf(TEXT("preview_%03d_%0.3fs.png"), Index, Timestamps[Index]);
		if (!SaveSlatePixelsPng(Pixels, Size, FramePath, OutResult))
		{
			RestorePreviewState();
			return false;
		}
		TSharedRef<FJsonObject> Frame = MakeShared<FJsonObject>();
		Frame->SetNumberField(TEXT("frame_index"), Index);
		Frame->SetNumberField(TEXT("simulation_age"), Timestamps[Index]);
		Frame->SetStringField(TEXT("file_path"), FramePath);
		Frame->SetNumberField(TEXT("width"), Size.X);
		Frame->SetNumberField(TEXT("height"), Size.Y);
		Frames.Add(MakeShared<FJsonValueObject>(Frame));
	}
	RestorePreviewState();
	TSharedRef<FJsonObject> Manifest = MakeShared<FJsonObject>();
	Manifest->SetBoolField(TEXT("success"), true);
	Manifest->SetStringField(TEXT("capture_id"), CaptureId);
	Manifest->SetStringField(TEXT("system_path"), System->GetPathName());
	Manifest->SetStringField(TEXT("solo_emitter"), SoloEmitter);
	Manifest->SetBoolField(TEXT("deterministic_seek"), true);
	Manifest->SetBoolField(TEXT("visible_preview_camera_preserved"), true);
	Manifest->SetBoolField(TEXT("playback_state_restored"), true);
	Manifest->SetBoolField(TEXT("emitter_isolation_restored"), true);
	Manifest->SetArrayField(TEXT("frames"), Frames);
	for(const auto& Pair:StackGate->Values)Manifest->SetField(Pair.Key,Pair.Value);
	Manifest->SetStringField(TEXT("view_coverage"),TEXT("single_view"));
	if(WriteJson(Directory/TEXT("capture.json"),Manifest).IsEmpty()){OutResult=ReviewError(TEXT("CAPTURE_MANIFEST_FAILED"),TEXT("Cannot persist preview stack evidence."));return false;}
	const FString ReportPath = WriteJson(Directory / TEXT("sequence_manifest.json"), Manifest);
	Manifest->SetStringField(TEXT("report_path"), ReportPath);
	OutResult = Manifest;
	return true;
}

bool FVFXForgeVFXReviewToolset::CompareNiagaraPreviewImages(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult) const
{
	FString BaselinePath;
	FString CandidatePath;
	FString BackgroundPath;
	if (!RequiredString(Input, TEXT("baseline_path"), BaselinePath, OutResult)
		|| !RequiredString(Input, TEXT("candidate_path"), CandidatePath, OutResult)) return false;
	BaselinePath = FPaths::ConvertRelativePathToFull(BaselinePath);
	CandidatePath = FPaths::ConvertRelativePathToFull(CandidatePath);
	FPaths::NormalizeFilename(BaselinePath);
	FPaths::NormalizeFilename(CandidatePath);
	FString AllowedRoot = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("VFXForge"));
	FPaths::NormalizeDirectoryName(AllowedRoot);
	if (!FPaths::CollapseRelativeDirectories(BaselinePath)||!FPaths::CollapseRelativeDirectories(CandidatePath)
		||!FVFXForgeMaterialExtractionJournal::ValidateDiskPath(BaselinePath)||!FVFXForgeMaterialExtractionJournal::ValidateDiskPath(CandidatePath)
		||!FPaths::IsUnderDirectory(BaselinePath, AllowedRoot) || !FPaths::IsUnderDirectory(CandidatePath, AllowedRoot)
		|| FPaths::GetExtension(BaselinePath).ToLower() != TEXT("png") || FPaths::GetExtension(CandidatePath).ToLower() != TEXT("png"))
	{
		OutResult = ReviewError(TEXT("PATH_NOT_ALLOWED"), TEXT("Both inputs must be PNG files under this project's Saved/VFXForge directory."));
		return false;
	}
	if(Input->HasField(TEXT("background_path")))
	{
		if(!RequiredString(Input,TEXT("background_path"),BackgroundPath,OutResult))return false;
		BackgroundPath=FPaths::ConvertRelativePathToFull(BackgroundPath);FPaths::NormalizeFilename(BackgroundPath);
		if(!FPaths::CollapseRelativeDirectories(BackgroundPath)||!FPaths::IsUnderDirectory(BackgroundPath,AllowedRoot)||FPaths::GetExtension(BackgroundPath).ToLower()!=TEXT("png")||!FVFXForgeMaterialExtractionJournal::ValidateDiskPath(BackgroundPath)){OutResult=ReviewError(TEXT("PATH_NOT_ALLOWED"),TEXT("Background PNG must stay under this project's Saved/VFXForge without reparse ancestors."));return false;}
	}
	bool bWriteHeatmap=true;
	bool bRequireCaptureControls=false;
	if(Input->HasField(TEXT("require_capture_controls_match"))&&!Input->TryGetBoolField(TEXT("require_capture_controls_match"),bRequireCaptureControls)){OutResult=ReviewError(TEXT("INVALID_ARGUMENT"),TEXT("require_capture_controls_match must be boolean."));return false;}
	if(Input->HasField(TEXT("write_heatmap"))&&!Input->TryGetBoolField(TEXT("write_heatmap"),bWriteHeatmap)){OutResult=ReviewError(TEXT("INVALID_ARGUMENT"),TEXT("write_heatmap must be boolean."));return false;}
	using FDecodedPng=VFXForgeReviewPng::FDecoded;
	bool ImageLimitExceeded=false;
	auto Decode=[&](const FString& Path,FDecodedPng& Out){return VFXForgeReviewPng::Decode(Path,Out,ImageLimitExceeded);};
	FDecodedPng Baseline;
	FDecodedPng Candidate;
	FDecodedPng Background;
	if (!Decode(BaselinePath, Baseline) || !Decode(CandidatePath, Candidate)||(!BackgroundPath.IsEmpty()&&!Decode(BackgroundPath,Background)))
	{
		OutResult = ReviewError(ImageLimitExceeded?TEXT("IMAGE_LIMIT_REJECTED"):TEXT("IMAGE_DECODE_FAILED"), ImageLimitExceeded?TEXT("PNG exceeds64MiB compressed or16-Mpixel decoded budget; no unbounded allocation."):TEXT("One or more PNG files could not be decoded."));
		return false;
	}
	if (Baseline.Width != Candidate.Width || Baseline.Height != Candidate.Height || Baseline.Bgra.Num() != Candidate.Bgra.Num()
		||(!BackgroundPath.IsEmpty()&&(Background.Width!=Baseline.Width||Background.Height!=Baseline.Height)))
	{
		OutResult = ReviewError(TEXT("IMAGE_SIZE_MISMATCH"), TEXT("Preview comparison requires images with identical pixel dimensions."));
		return false;
	}
	TSharedPtr<FJsonObject> BaselineContext,CandidateContext,BackgroundContext,ControlCheck,BackgroundCheck;
	FString BaselineContextError,CandidateContextError,BackgroundContextError;
	VFXForgeReviewCaptureContext::ReadBound(BaselinePath,Baseline.EncodedSHA256,BaselineContext,BaselineContextError);
	VFXForgeReviewCaptureContext::ReadBound(CandidatePath,Candidate.EncodedSHA256,CandidateContext,CandidateContextError);
	bool bControlsMatch=VFXForgeReviewCaptureContext::Match(BaselineContext,CandidateContext,ControlCheck);
	ControlCheck->SetStringField(TEXT("baseline_binding_error"),BaselineContextError);ControlCheck->SetStringField(TEXT("candidate_binding_error"),CandidateContextError);
	if(!BackgroundPath.IsEmpty())
	{
		VFXForgeReviewCaptureContext::ReadBound(BackgroundPath,Background.EncodedSHA256,BackgroundContext,BackgroundContextError);
		bControlsMatch=VFXForgeReviewCaptureContext::Match(BaselineContext,BackgroundContext,BackgroundCheck)&&bControlsMatch;
		BackgroundCheck->SetStringField(TEXT("background_binding_error"),BackgroundContextError);ControlCheck->SetObjectField(TEXT("background_controls"),BackgroundCheck);
	}
	ControlCheck->SetBoolField(TEXT("all_requested_recorded_controls_match"),bControlsMatch);
	if(bRequireCaptureControls&&!bControlsMatch){OutResult=ReviewError(TEXT("CAPTURE_CONTROLS_MISMATCH"),TEXT("Bound capture metadata is missing, stale or has different recorded controls. No comparison report written."));OutResult->SetObjectField(TEXT("recorded_capture_controls"),ControlCheck);return false;}
	VFXForgeReviewImageMeasurements::FRoi Roi;int32 Threshold=8;FString MeasurementError;
	if(!VFXForgeReviewImageMeasurements::Parse(Input,Baseline.Width,Baseline.Height,Roi,Threshold,MeasurementError)){OutResult=ReviewError(TEXT("INVALID_ARGUMENT"),MeasurementError);return false;}
	TSharedPtr<FJsonObject> DifferenceMask,BaselineMask,CandidateMask;
	if(!VFXForgeReviewImageMeasurements::Measure(Candidate.Bgra,Baseline.Bgra,Baseline.Width,Baseline.Height,Roi,Threshold,DifferenceMask,MeasurementError)
		||(!BackgroundPath.IsEmpty()&&(!VFXForgeReviewImageMeasurements::Measure(Baseline.Bgra,Background.Bgra,Baseline.Width,Baseline.Height,Roi,Threshold,BaselineMask,MeasurementError)
		||!VFXForgeReviewImageMeasurements::Measure(Candidate.Bgra,Background.Bgra,Baseline.Width,Baseline.Height,Roi,Threshold,CandidateMask,MeasurementError)))){OutResult=ReviewError(TEXT("IMAGE_MEASUREMENT_FAILED"),MeasurementError);return false;}
	const int64 PixelCount = static_cast<int64>(Baseline.Width) * Baseline.Height;
	double SumAbsoluteDifference = 0.0;
	double SumBaselineLuma = 0.0;
	double SumCandidateLuma = 0.0;
	int64 ChangedPixels = 0;
	uint8 MaximumChannelDifference = 0;
	TArray<FColor> Heatmap;
	if(bWriteHeatmap)Heatmap.SetNumUninitialized(static_cast<int32>(PixelCount));
	for (int64 PixelIndex = 0; PixelIndex < PixelCount; ++PixelIndex)
	{
		const int64 ByteIndex = PixelIndex * 4;
		const uint8 BB = Baseline.Bgra[ByteIndex + 0];
		const uint8 BG = Baseline.Bgra[ByteIndex + 1];
		const uint8 BR = Baseline.Bgra[ByteIndex + 2];
		const uint8 CB = Candidate.Bgra[ByteIndex + 0];
		const uint8 CG = Candidate.Bgra[ByteIndex + 1];
		const uint8 CR = Candidate.Bgra[ByteIndex + 2];
		const uint8 DB = static_cast<uint8>(FMath::Abs(static_cast<int32>(BB) - static_cast<int32>(CB)));
		const uint8 DG = static_cast<uint8>(FMath::Abs(static_cast<int32>(BG) - static_cast<int32>(CG)));
		const uint8 DR = static_cast<uint8>(FMath::Abs(static_cast<int32>(BR) - static_cast<int32>(CR)));
		const uint8 PixelDifference = FMath::Max3(DB, DG, DR);
		MaximumChannelDifference = FMath::Max(MaximumChannelDifference, PixelDifference);
		ChangedPixels += PixelDifference >= 8 ? 1 : 0;
		SumAbsoluteDifference += static_cast<double>(DB) + DG + DR;
		SumBaselineLuma += 0.2126 * BR + 0.7152 * BG + 0.0722 * BB;
		SumCandidateLuma += 0.2126 * CR + 0.7152 * CG + 0.0722 * CB;
		if(bWriteHeatmap)Heatmap[static_cast<int32>(PixelIndex)] = FColor(PixelDifference, 0, 0, 255);
	}
	const FString ComparisonId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString Directory = AllowedRoot / TEXT("NiagaraPreviewComparisons") / ComparisonId;
	if(!FVFXForgeMaterialExtractionJournal::ValidateDiskPath(Directory)||IFileManager::Get().DirectoryExists(*Directory)||!IFileManager::Get().MakeDirectory(*Directory,true)){OutResult=ReviewError(TEXT("IMAGE_REPORT_FAILED"),TEXT("New comparison output directory unavailable; no existing report overwritten."));return false;}
	FString HeatmapPath;
	if (bWriteHeatmap)
	{
		HeatmapPath = Directory / TEXT("difference_heatmap.png");
		TSharedPtr<FJsonObject> SaveError;
		if (!SaveSlatePixelsPng(Heatmap, FIntVector(Baseline.Width, Baseline.Height, 0), HeatmapPath, SaveError))
		{
			OutResult = SaveError;
			return false;
		}
	}
	const double SafePixelCount = FMath::Max<double>(PixelCount, 1.0);
	TSharedRef<FJsonObject> Metrics = MakeShared<FJsonObject>();
	Metrics->SetNumberField(TEXT("mean_absolute_rgb_difference"), SumAbsoluteDifference / (SafePixelCount * 3.0 * 255.0));
	Metrics->SetNumberField(TEXT("changed_pixel_fraction_at_8_of_255"), static_cast<double>(ChangedPixels) / SafePixelCount);
	Metrics->SetNumberField(TEXT("maximum_channel_difference"), MaximumChannelDifference / 255.0);
	Metrics->SetNumberField(TEXT("baseline_mean_luminance"), SumBaselineLuma / (SafePixelCount * 255.0));
	Metrics->SetNumberField(TEXT("candidate_mean_luminance"), SumCandidateLuma / (SafePixelCount * 255.0));
	Metrics->SetNumberField(TEXT("mean_luminance_delta"), (SumCandidateLuma - SumBaselineLuma) / (SafePixelCount * 255.0));
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("baseline_path"), BaselinePath);
	OutResult->SetStringField(TEXT("candidate_path"), CandidatePath);
	OutResult->SetNumberField(TEXT("width"), Baseline.Width);
	OutResult->SetNumberField(TEXT("height"), Baseline.Height);
	OutResult->SetObjectField(TEXT("metrics"), Metrics);
	OutResult->SetObjectField(TEXT("recorded_capture_controls"),ControlCheck);
	OutResult->SetObjectField(TEXT("difference_mask"),DifferenceMask);
	if(BaselineMask){OutResult->SetObjectField(TEXT("baseline_background_mask"),BaselineMask);OutResult->SetObjectField(TEXT("candidate_background_mask"),CandidateMask);}
	auto RoiReport=MakeShared<FJsonObject>();RoiReport->SetNumberField(TEXT("x"),Roi.X);RoiReport->SetNumberField(TEXT("y"),Roi.Y);RoiReport->SetNumberField(TEXT("width"),Roi.Width);RoiReport->SetNumberField(TEXT("height"),Roi.Height);OutResult->SetObjectField(TEXT("measurement_roi"),RoiReport);
	OutResult->SetStringField(TEXT("background_path"),BackgroundPath);OutResult->SetBoolField(TEXT("capture_comparability_verified"),false);OutResult->SetBoolField(TEXT("art_accepted"),false);
	OutResult->SetStringField(TEXT("measurement_domain"),TEXT("Decoded8-bit display RGB; Rec.709-weighted code values, not linear/radiometric luminance. Alpha ignored. Recorded controls are checked separately; background motion/bloom, world state and RNG population remain unverified."));
	OutResult->SetNumberField(TEXT("baseline_input_bit_depth"),Baseline.InputBitDepth);OutResult->SetNumberField(TEXT("candidate_input_bit_depth"),Candidate.InputBitDepth);if(BaselineMask)OutResult->SetNumberField(TEXT("background_input_bit_depth"),Background.InputBitDepth);
	auto ImageHashes=MakeShared<FJsonObject>();ImageHashes->SetStringField(TEXT("baseline"),Baseline.EncodedSHA256);ImageHashes->SetStringField(TEXT("candidate"),Candidate.EncodedSHA256);if(BaselineMask)ImageHashes->SetStringField(TEXT("background"),Background.EncodedSHA256);OutResult->SetObjectField(TEXT("input_png_sha256"),ImageHashes);
	OutResult->SetNumberField(TEXT("max_compressed_bytes_per_png"),64*1024*1024);OutResult->SetNumberField(TEXT("max_decoded_pixels_per_png"),VFXForgeReviewImageMeasurements::MaximumPixels);
	OutResult->SetStringField(TEXT("heatmap_path"), HeatmapPath);
	OutResult->SetStringField(TEXT("interpretation_note"), TEXT("Metrics compare rendered pixels only; they do not replace artistic review of silhouette, timing, layering, readability, or motion."));
	const FString ReportPath = WriteJson(Directory / TEXT("comparison_report.json"), OutResult.ToSharedRef());
	if(ReportPath.IsEmpty()){OutResult->SetBoolField(TEXT("success"),false);OutResult->SetStringField(TEXT("error_code"),TEXT("IMAGE_REPORT_FAILED"));OutResult->SetStringField(TEXT("error_message"),TEXT("Comparison metrics computed but report write failed; no durable success."));return false;}
	OutResult->SetStringField(TEXT("report_path"), ReportPath);
	return true;
}

bool FVFXForgeVFXReviewToolset::BeginSession(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureReviewContext(OutResult)) return false;
	if (!State->Sessions.IsEmpty())
	{
		OutResult = ReviewError(TEXT("SESSION_ALREADY_ACTIVE"), TEXT("End the active VFX review session before starting another one."));
		return false;
	}
	FString SystemPath;
	FString PlacementMode;
	if (!RequiredString(Input, TEXT("system_path"), SystemPath, OutResult)
		|| !RequiredString(Input, TEXT("placement_mode"), PlacementMode, OutResult)) return false;
	if (PlacementMode != TEXT("world") && PlacementMode != TEXT("attach"))
	{
		OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("placement_mode must be world or attach."));
		return false;
	}
	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *SystemPath);
	if (!System)
	{
		OutResult = ReviewError(TEXT("ASSET_NOT_FOUND"), TEXT("system_path does not resolve to a Niagara System."));
		return false;
	}
	const bool bCompilationWasOutstanding = System->HasOutstandingCompilationRequests(true);
	System->WaitForCompilationComplete(true, false);
	FTransform Transform;
	if (!ReadTransform(Input, Transform, OutResult)) return false;
	UWorld* World = GEditor->GetEditorWorldContext().World();
	FState::FSession Session;
	Session.Id = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	Session.Directory = FPaths::ProjectSavedDir() / TEXT("VFXForge/Reviews") / Session.Id;
	Session.World = World;
	Session.System = System;
	Session.StartedAt = FDateTime::UtcNow();
	Session.bWorldDirtyBefore = World->GetOutermost()->IsDirty();
	IFileManager::Get().MakeDirectory(*Session.Directory, true);
	if (FLevelEditorViewportClient* PerspectiveViewport = FindPerspectiveLevelViewportClient())
	{
		Session.ViewportClient = PerspectiveViewport;
		Session.OriginalCameraLocation = PerspectiveViewport->GetViewLocation();
		Session.OriginalCameraRotation = PerspectiveViewport->GetViewRotation();
		Session.OriginalCameraFov = PerspectiveViewport->ViewFOV;
		Session.OriginalViewMode = PerspectiveViewport->GetViewMode();
		Session.bOriginalGameView = PerspectiveViewport->IsInGameView();
		Session.bOriginalBillboardSprites = PerspectiveViewport->EngineShowFlags.BillboardSprites;
		Session.bOriginalModeWidgets = PerspectiveViewport->EngineShowFlags.ModeWidgets;
		Session.bOriginalSelectionOutline = PerspectiveViewport->EngineShowFlags.SelectionOutline;
		Session.bOriginalCompositeEditorPrimitives = PerspectiveViewport->EngineShowFlags.CompositeEditorPrimitives;
		Session.bViewportCaptured = true;
	}

	FActorSpawnParameters SpawnParameters;
	SpawnParameters.Name = MakeUniqueObjectName(World, AActor::StaticClass(), *FString::Printf(TEXT("VFXForgeReview_%s"), *Session.Id.Left(8)));
	SpawnParameters.ObjectFlags = RF_Transient | RF_Transactional;
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* Actor = World->SpawnActor<AActor>(SpawnParameters);
	if (!Actor)
	{
		OutResult = ReviewError(TEXT("SPAWN_FAILED"), TEXT("Could not create the transient review actor."));
		return false;
	}
	Actor->SetActorLabel(FString::Printf(TEXT("Forge Review %s"), *Session.Id.Left(8)), false);
	UNiagaraComponent* Component = NewObject<UNiagaraComponent>(Actor, NAME_None, RF_Transient | RF_Transactional);
	Actor->SetRootComponent(Component);
	Actor->AddInstanceComponent(Component);
	Component->SetAutoActivate(false);
	Component->SetForceSolo(true);
#if WITH_EDITORONLY_DATA
	Component->bWaitForCompilationOnActivate = true;
#endif
	Component->SetAsset(System);
	Component->RegisterComponent();
	Session.Actor = Actor;
	Session.Component = Component;

	FString TargetActorPath;
	FString TargetActorLabel;
	FString TargetComponentName;
	FString SocketName;
	Input->TryGetStringField(TEXT("target_actor_path"), TargetActorPath);
	Input->TryGetStringField(TEXT("target_actor_label"), TargetActorLabel);
	Input->TryGetStringField(TEXT("target_component_name"), TargetComponentName);
	Input->TryGetStringField(TEXT("socket_name"), SocketName);
	if (PlacementMode == TEXT("attach"))
	{
		AActor* TargetActor = FindActor(*World, TargetActorPath, TargetActorLabel);
		USceneComponent* TargetComponent = TargetActor ? FindSceneComponent(*TargetActor, TargetComponentName) : nullptr;
		if (!TargetComponent)
		{
			DestroySession(Session);
			OutResult = ReviewError(TEXT("ATTACH_TARGET_NOT_FOUND"), TEXT("The requested actor/component for attachment was not found."));
			return false;
		}
		Component->AttachToComponent(TargetComponent, FAttachmentTransformRules::KeepRelativeTransform, FName(*SocketName));
		Component->SetRelativeTransform(Transform);
	}
	else
	{
		Actor->SetActorTransform(Transform);
	}
	Component->Activate(true);
	System->WaitForCompilationComplete(true, false);
	Component->ReinitializeSystem();
	State->Sessions.Add(Session.Id, Session);

	TSharedRef<FJsonObject> BeginReport = MakeShared<FJsonObject>();
	BeginReport->SetStringField(TEXT("review_session_id"), Session.Id);
	BeginReport->SetStringField(TEXT("system_path"), System->GetPathName());
	BeginReport->SetStringField(TEXT("placement_mode"), PlacementMode);
	BeginReport->SetStringField(TEXT("started_at_utc"), Session.StartedAt.ToIso8601());
	BeginReport->SetBoolField(TEXT("transient_actor"), Actor->HasAnyFlags(RF_Transient));
	BeginReport->SetBoolField(TEXT("blueprint_created"), false);
	BeginReport->SetBoolField(TEXT("compilation_was_outstanding"), bCompilationWasOutstanding);
	BeginReport->SetBoolField(TEXT("compilation_ready"), !System->HasOutstandingCompilationRequests(true));
	WriteJson(Session.Directory / TEXT("session_begin.json"), BeginReport);

	OutResult = BeginReport;
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("actor_path"), Actor->GetPathName());
	OutResult->SetStringField(TEXT("component_path"), Component->GetPathName());
	OutResult->SetStringField(TEXT("review_directory"), Session.Directory);
	OutResult->SetBoolField(TEXT("viewport_state_captured"), Session.bViewportCaptured);
	return true;
}

bool FVFXForgeVFXReviewToolset::CaptureSet(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureReviewContext(OutResult)) return false;
	FString Id;
	if (!RequiredString(Input, TEXT("review_session_id"), Id, OutResult)) return false;
	FState::FSession* Session = ResolveSession(*State, Id, OutResult);
	if (!Session) return false;
	TSharedPtr<FJsonObject> StackGate;
	if (!VFXForgeReviewGate::Check(Session->System->GetPathName(), StackGate)) { OutResult=StackGate; return false; }
	FLevelEditorViewportClient* ViewportClient = IsLiveLevelViewportClient(Session->ViewportClient)
		? Session->ViewportClient
		: FindPerspectiveLevelViewportClient();
	if (!ViewportClient)
	{
		OutResult = ReviewError(TEXT("NO_LEVEL_VIEWPORT"), TEXT("No live Perspective Level Editor viewport exists. Orthographic panes are never used for VFX capture."));
		return false;
	}
	if (ViewportClient != Session->ViewportClient || !Session->bViewportCaptured)
	{
		Session->ViewportClient = ViewportClient;
		Session->OriginalCameraLocation = ViewportClient->GetViewLocation();
		Session->OriginalCameraRotation = ViewportClient->GetViewRotation();
		Session->OriginalCameraFov = ViewportClient->ViewFOV;
		Session->OriginalViewMode = ViewportClient->GetViewMode();
		Session->bOriginalGameView = ViewportClient->IsInGameView();
		Session->bOriginalBillboardSprites = ViewportClient->EngineShowFlags.BillboardSprites;
		Session->bOriginalModeWidgets = ViewportClient->EngineShowFlags.ModeWidgets;
		Session->bOriginalSelectionOutline = ViewportClient->EngineShowFlags.SelectionOutline;
		Session->bOriginalCompositeEditorPrimitives = ViewportClient->EngineShowFlags.CompositeEditorPrimitives;
		Session->bViewportCaptured = true;
	}
	double Duration = 3.0;
	double FramingScale = 1.0;
	if (!OptionalFiniteNumber(Input, TEXT("duration_seconds"), 3.0, 0.1, 60.0, Duration, OutResult)
		|| !OptionalFiniteNumber(Input, TEXT("framing_scale"), 1.0, 0.15, 4.0, FramingScale, OutResult)) return false;
	TArray<double> CaptureTimes;
	if (!ReadCaptureTimes(Input, Duration, CaptureTimes, OutResult)) return false;
	FString DebugMode = TEXT("shader_complexity");
	Input->TryGetStringField(TEXT("debug_mode"), DebugMode);
	if (DebugMode != TEXT("shader_complexity") && DebugMode != TEXT("quad_overdraw") && DebugMode != TEXT("none"))
	{
		OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("debug_mode must be shader_complexity, quad_overdraw, or none."));
		return false;
	}
	FString SoloEmitter;
	Input->TryGetStringField(TEXT("solo_emitter"), SoloEmitter);

	UNiagaraComponent* Component = Session->Component.Get();
	UNiagaraSystem* System = Session->System.Get();
	if (!ApplyEmitterIsolation(*Component, *System, SoloEmitter, OutResult)) return false;
	FViewport* Viewport = ViewportClient->Viewport;
	HideEditorCaptureOverlays(*ViewportClient);
	FScopedEditorIconHider IconHider(*Session->World.Get(), Session->Actor.Get());
	if (!Session->bCapturePrimed)
	{
		for (const double WarmAge : CaptureTimes)
		{
			Component->ReinitializeSystem();
			if (!SoloEmitter.IsEmpty() && !ApplyEmitterIsolation(*Component, *System, SoloEmitter, OutResult))
			{
				RestoreAuthoredEmitterEnablement(*Component, *System);
				RestoreViewport(*Session);
				return false;
			}
			Component->SetAgeUpdateMode(ENiagaraAgeUpdateMode::DesiredAge);
			Component->SetCanRenderWhileSeeking(true);
			Component->SetSeekDelta(1.0f / 60.0f);
			Component->SeekToDesiredAge(static_cast<float>(WarmAge));
			Component->TickComponent(0.0f, LEVELTICK_All, nullptr);
			Component->UpdateBounds();
			Component->MarkRenderTransformDirty();
			Component->MarkRenderDynamicDataDirty();
			Viewport->Invalidate();
			Viewport->Draw();
			FlushRenderingCommands();
		}
		Session->bCapturePrimed = true;
		RestoreAuthoredEmitterEnablement(*Component, *System);
		RestoreViewport(*Session);
		OutResult = ReviewError(TEXT("RENDER_WARMUP_REQUIRED"), TEXT("The transient Niagara scene proxy was primed. Retry the capture once after this call returns to the Editor tick."));
		OutResult->SetBoolField(TEXT("retryable"), true);
		return false;
	}
	const FString CaptureId = FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(12);
	const FString CaptureDirectory = Session->Directory / TEXT("CaptureSets") / CaptureId;
	IFileManager::Get().MakeDirectory(*CaptureDirectory, true);
	struct FShot { const TCHAR* Name; FVector Offset; };
	const FShot Shots[] =
	{
		{ TEXT("early_front"), FVector(-1.0, 0.0, 0.05) },
		{ TEXT("peak_three_quarter"), FVector(-0.85, -0.65, 0.28) },
		{ TEXT("decay_top_side"), FVector(-0.35, -0.20, 0.95) },
	};
	const EViewModeIndex DebugViewMode = DebugMode == TEXT("quad_overdraw") ? VMI_QuadOverdraw : VMI_ShaderComplexity;
	TArray<TSharedPtr<FJsonValue>> Captures;
	for (int32 ShotIndex = 0; ShotIndex < UE_ARRAY_COUNT(Shots); ++ShotIndex)
	{
		const FShot& Shot = Shots[ShotIndex];
		const double CaptureAge = CaptureTimes[ShotIndex];
		Component->ReinitializeSystem();
		if (!SoloEmitter.IsEmpty() && !ApplyEmitterIsolation(*Component, *System, SoloEmitter, OutResult))
		{
			RestoreAuthoredEmitterEnablement(*Component, *System);
			RestoreViewport(*Session);
			return false;
		}
		Component->SetAgeUpdateMode(ENiagaraAgeUpdateMode::DesiredAge);
		Component->SetCanRenderWhileSeeking(true);
		Component->SetSeekDelta(1.0f / 60.0f);
		Component->SeekToDesiredAge(static_cast<float>(CaptureAge));
		Component->TickComponent(0.0f, LEVELTICK_All, nullptr);
		Component->UpdateBounds();
		Component->MarkRenderTransformDirty();
		Component->MarkRenderDynamicDataDirty();

		FString BoundsSource;
		FBox FocusBounds = ResolveRuntimeWorldBounds(*Component, BoundsSource);
		if (!FocusBounds.IsValid)
		{
			const FVector Origin = Component->GetComponentLocation();
			FocusBounds = FBox(Origin - FVector(50.0f), Origin + FVector(50.0f));
			BoundsSource = TEXT("component_location_fallback");
		}
		const FVector Focus = FocusBounds.GetCenter();
		const float Radius = FMath::Max(FocusBounds.GetExtent().Size(), 25.0f);
		const float HalfFovRadians = FMath::DegreesToRadians(FMath::Clamp(ViewportClient->ViewFOV, 20.0f, 140.0f) * 0.5f);
		const float Distance = FMath::Max((Radius / FMath::Tan(HalfFovRadians)) * 1.35f * static_cast<float>(FramingScale), 50.0f);
		const FVector Camera = Focus + Shot.Offset.GetSafeNormal() * Distance;
		ViewportClient->SetViewLocation(Camera);
		ViewportClient->SetViewRotation((Focus - Camera).Rotation());
		ViewportClient->RequestRealTimeFrames(2);
		if (ShotIndex == 0) PrimeViewportRender(*Viewport);

		auto CaptureMode = [&](const TCHAR* ModeName, const EViewModeIndex ViewMode) -> bool
		{
			ViewportClient->SetViewMode(ViewMode);
			const FString Path = CaptureDirectory / FString::Printf(TEXT("%s_%s.png"), Shot.Name, ModeName);
			if (!SaveViewportPng(*Viewport, Path, OutResult)) return false;
			TSharedRef<FJsonObject> Capture = MakeShared<FJsonObject>();
			Capture->SetStringField(TEXT("state"), Shot.Name);
			Capture->SetStringField(TEXT("view_mode"), ModeName);
			Capture->SetNumberField(TEXT("simulation_age"), CaptureAge);
			Capture->SetStringField(TEXT("file_path"), Path);
			Capture->SetStringField(TEXT("viewport_type"), TEXT("perspective"));
			Capture->SetStringField(TEXT("focus_bounds_source"), BoundsSource);
			Capture->SetObjectField(TEXT("focus_bounds"), BoxJson(FocusBounds));
			Capture->SetObjectField(TEXT("camera_location"), VectorJson(Camera));
			Captures.Add(MakeShared<FJsonValueObject>(Capture));
			return true;
		};
		if (!CaptureMode(TEXT("lit"), VMI_Lit))
		{
			RestoreAuthoredEmitterEnablement(*Component, *System);
			RestoreViewport(*Session);
			return false;
		}
		if (DebugMode != TEXT("none") && !CaptureMode(*DebugMode, DebugViewMode))
		{
			RestoreAuthoredEmitterEnablement(*Component, *System);
			RestoreViewport(*Session);
			return false;
		}
	}
	RestoreAuthoredEmitterEnablement(*Component, *System);
	RestoreViewport(*Session);
	TSharedRef<FJsonObject> Report = MakeShared<FJsonObject>();
	Report->SetBoolField(TEXT("success"), true);
	Report->SetStringField(TEXT("review_session_id"), Id);
	Report->SetStringField(TEXT("capture_id"), CaptureId);
	Report->SetNumberField(TEXT("duration_seconds"), Duration);
	Report->SetNumberField(TEXT("framing_scale"), FramingScale);
	Report->SetStringField(TEXT("solo_emitter"), SoloEmitter);
	Report->SetStringField(TEXT("viewport_selection"), TEXT("perspective_explicit"));
	Report->SetBoolField(TEXT("deterministic_seek"), true);
	Report->SetNumberField(TEXT("render_warmup_frames"), 3);
	Report->SetBoolField(TEXT("game_view_capture"), false);
	Report->SetBoolField(TEXT("editor_overlays_hidden"), true);
	Report->SetArrayField(TEXT("captures"), Captures);
	Report->SetStringField(TEXT("rubric"), TEXT("silhouette, readability, spatial layering, timing, color, scale/context, bounds, overdraw"));
	for(const auto& Pair:StackGate->Values)Report->SetField(Pair.Key,Pair.Value);
	Report->SetStringField(TEXT("view_coverage"),TEXT("multi_view"));
	if(WriteJson(CaptureDirectory/TEXT("capture.json"),Report).IsEmpty()){OutResult=ReviewError(TEXT("CAPTURE_MANIFEST_FAILED"),TEXT("Cannot persist review stack evidence."));return false;}
	const FString ReportPath = WriteJson(CaptureDirectory / TEXT("capture_manifest.json"), Report);
	Report->SetStringField(TEXT("report_path"), ReportPath);
	OutResult = Report;
	return true;
}

bool FVFXForgeVFXReviewToolset::CaptureSequence(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureReviewContext(OutResult)) return false;
	TArray<double> RequestedTimes;FString TimesError;
	if(!VFXForgeReviewSampleTimes::Parse(Input,RequestedTimes,TimesError)){OutResult=ReviewError(TEXT("INVALID_ARGUMENT"),TimesError);return false;}
	VFXForgeCaptureLocks::FRequest LockRequest;FString LockError;
	if(!VFXForgeCaptureLocks::Parse(Input,LockRequest,LockError)){OutResult=ReviewError(TEXT("INVALID_ARGUMENT"),LockError);return false;}
	FString Id;
	if (!RequiredString(Input, TEXT("review_session_id"), Id, OutResult)) return false;
	FState::FSession* Session = ResolveSession(*State, Id, OutResult);
	if (!Session) return false;
	TSharedPtr<FJsonObject> StackGate;
	if (!VFXForgeReviewGate::Check(Session->System->GetPathName(), StackGate)) { OutResult = StackGate; return false; }
	FLevelEditorViewportClient* ViewportClient = IsLiveLevelViewportClient(Session->ViewportClient)
		? Session->ViewportClient
		: FindPerspectiveLevelViewportClient();
	if (!ViewportClient)
	{
		OutResult = ReviewError(TEXT("NO_LEVEL_VIEWPORT"), TEXT("No live Perspective Level Editor viewport exists. Orthographic panes are never used for VFX capture."));
		return false;
	}
	if (ViewportClient != Session->ViewportClient || !Session->bViewportCaptured)
	{
		Session->ViewportClient = ViewportClient;
		Session->OriginalCameraLocation = ViewportClient->GetViewLocation();
		Session->OriginalCameraRotation = ViewportClient->GetViewRotation();
		Session->OriginalCameraFov = ViewportClient->ViewFOV;
		Session->OriginalViewMode = ViewportClient->GetViewMode();
		Session->bOriginalGameView = ViewportClient->IsInGameView();
		Session->bOriginalBillboardSprites = ViewportClient->EngineShowFlags.BillboardSprites;
		Session->bOriginalModeWidgets = ViewportClient->EngineShowFlags.ModeWidgets;
		Session->bOriginalSelectionOutline = ViewportClient->EngineShowFlags.SelectionOutline;
		Session->bOriginalCompositeEditorPrimitives = ViewportClient->EngineShowFlags.CompositeEditorPrimitives;
		Session->bViewportCaptured = true;
	}

	double SimulationStepSeconds = 1.0 / 60.0;
	double CameraYawOffset = 0.0;
	bool bContinuous = false; Input->TryGetBoolField(TEXT("continuous_simulation"), bContinuous);
	bool bSampleCpuParticles = false;
	Input->TryGetBoolField(TEXT("sample_cpu_particles"), bSampleCpuParticles);
	if (!OptionalFiniteNumber(Input, TEXT("simulation_step_seconds"), 1.0 / 60.0, 1.0 / 240.0, 1.0 / 15.0, SimulationStepSeconds, OutResult)) return false;
	double StartSeconds = 0.0;
	double EndSeconds = 2.0;
	double FrameCountNumber = 9.0;
	double FramingScale = 1.0;
	double HorizontalFovDegrees = ViewportClient->ViewFOV;
	if (!OptionalFiniteNumber(Input, TEXT("camera_yaw_offset_degrees"), 0.0, -180.0, 180.0, CameraYawOffset, OutResult)
		|| !OptionalFiniteNumber(Input, TEXT("start_seconds"), 0.0, 0.0, 60.0, StartSeconds, OutResult)
		|| !OptionalFiniteNumber(Input, TEXT("end_seconds"), 2.0, 0.0, 60.0, EndSeconds, OutResult)
		|| !OptionalFiniteNumber(Input, TEXT("frame_count"), 9.0, 3.0, static_cast<double>(VFXForgeCaptureLimits::MaxSequenceFrames), FrameCountNumber, OutResult)
		|| !OptionalFiniteNumber(Input, TEXT("framing_scale"), 1.0, 0.15, 4.0, FramingScale, OutResult)
		|| !OptionalFiniteNumber(Input, TEXT("horizontal_fov_degrees"), ViewportClient->ViewFOV, 20.0, 140.0, HorizontalFovDegrees, OutResult)) return false;
	if (EndSeconds <= StartSeconds)
	{
		OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("end_seconds must be greater than start_seconds."));
		return false;
	}
	if (FMath::FloorToDouble(FrameCountNumber) != FrameCountNumber)
	{
		OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("frame_count must be a whole number."));
		return false;
	}
	if(!RequestedTimes.IsEmpty()){StartSeconds=RequestedTimes[0];EndSeconds=RequestedTimes.Last();FrameCountNumber=RequestedTimes.Num();}
	{
		FString FrameLimitError;
		if (!VFXForgeCaptureLimits::ValidateSequenceFrames(static_cast<int32>(FrameCountNumber), bContinuous, bSampleCpuParticles, FrameLimitError))
		{
			OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), FrameLimitError);
			return false;
		}
	}
	FString CameraView = TEXT("three_quarter");
	Input->TryGetStringField(TEXT("camera_view"), CameraView);
	FVector CameraOffset;
	if (CameraView == TEXT("front") || CameraView == TEXT("side")) CameraOffset = VFXForgeReviewSweep::ViewDirection(CameraView);
	else if (CameraView == TEXT("combat")) CameraOffset = FVector(-1.0, -1.0, FMath::Sqrt(2.0));
	else if (CameraView == TEXT("top_down")) CameraOffset = FVector(0.0, 0.0, 1.0);
	else if (CameraView == TEXT("three_quarter")) CameraOffset = FVector(-0.85, -0.65, 0.28);
	else if (CameraView == TEXT("top_side")) CameraOffset = FVector(-0.35, -0.20, 0.95);
	else
	{
		OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("camera_view must be front, three_quarter, top_side, side, combat, or top_down."));
		return false;
	}
	const bool bHasCameraLocation = Input.IsValid() && Input->HasField(TEXT("camera_location"));
	CameraOffset = CameraOffset.RotateAngleAxis(CameraYawOffset, FVector::UpVector);
	const bool bHasLookAtLocation = Input.IsValid() && Input->HasField(TEXT("look_at_location"));
	if (bHasCameraLocation != bHasLookAtLocation)
	{
		OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("camera_location and look_at_location must be supplied together."));
		return false;
	}
	FVector ExplicitCameraLocation = FVector::ZeroVector;
	FVector ExplicitLookAtLocation = FVector::ZeroVector;
	if (bHasCameraLocation)
	{
		if (!ReadRequiredVector(Input, TEXT("camera_location"), ExplicitCameraLocation, OutResult)
			|| !ReadRequiredVector(Input, TEXT("look_at_location"), ExplicitLookAtLocation, OutResult)) return false;
		if (ExplicitCameraLocation.Equals(ExplicitLookAtLocation, KINDA_SMALL_NUMBER))
		{
			OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("camera_location and look_at_location must not be the same point."));
			return false;
		}
	}
	FString SoloEmitter;
	Input->TryGetStringField(TEXT("solo_emitter"), SoloEmitter);
	UNiagaraComponent* Component = Session->Component.Get();
	UNiagaraSystem* System = Session->System.Get();
	if (!ApplyEmitterIsolation(*Component, *System, SoloEmitter, OutResult)) return false;
	TArray<TSharedPtr<FJsonValue>> SeedEvidence;
	FString CaptureSourceRevision;
	TSharedPtr<FJsonObject> RevisionDiagnostics;
	if (!VFXForgeNiagaraStackAudit::CaptureSourceRevision(*System, CaptureSourceRevision, nullptr, &RevisionDiagnostics))
	{
		RestoreAuthoredEmitterEnablement(*Component, *System);
		OutResult = ReviewError(TEXT("CAPTURE_REVISION_UNAVAILABLE"), TEXT("Source fingerprint could not be captured; no sequence created."));
		if (RevisionDiagnostics) OutResult->SetObjectField(TEXT("revision_diagnostics"), RevisionDiagnostics);
		return false;
	}
	if(LockRequest.Seed&&!VFXForgeCaptureLocks::ValidateSeeds(*System,SoloEmitter,SeedEvidence,LockError))
	{RestoreAuthoredEmitterEnablement(*Component,*System);OutResult=ReviewError(TEXT("SEED_LOCK_UNSUPPORTED"),LockError);return false;}
	VFXForgeCaptureLocks::FScoped CaptureLocks(*ViewportClient,*Component,LockRequest);
	HideEditorCaptureOverlays(*ViewportClient);
	FScopedEditorIconHider IconHider(*Session->World.Get(), Session->Actor.Get());
	FString EffectName = System->GetName(); EffectName.RemoveFromStart(TEXT("NS_"));
	FString CaptureName = TEXT("Capture");
	Input->TryGetStringField(TEXT("effect_name"), EffectName); Input->TryGetStringField(TEXT("capture_name"), CaptureName);
	if (!VFXForgeCaptureNaming::ValidName(EffectName) || !VFXForgeCaptureNaming::ValidName(CaptureName))
	{
		RestoreAuthoredEmitterEnablement(*Component, *System); RestoreViewport(*Session);
		OutResult = ReviewError(TEXT("CAPTURE_NAME_INVALID"), TEXT("Use descriptive letters/digits/underscore, 1..64 characters, starting with a letter.")); return false;
	}

	const int32 FrameCount = static_cast<int32>(FrameCountNumber);
	TArray<double> FrameTimes;
	FrameTimes.Reserve(FrameCount);
	FBox SequenceBounds(EForceInit::ForceInit);
	TArray<TSharedPtr<FJsonValue>> BoundsSources;
	for (int32 FrameIndex = 0; FrameIndex < FrameCount; ++FrameIndex)
	{
		const double Alpha = static_cast<double>(FrameIndex) / static_cast<double>(FrameCount - 1);
		FrameTimes.Add(RequestedTimes.IsEmpty()?FMath::Lerp(StartSeconds, EndSeconds, Alpha):RequestedTimes[FrameIndex]);
	}
	// Each prepass sample re-seeks from age 0, so long sequences use a bounded, evenly spaced subset.
	const TArray<int32> PrepassIndices = VFXForgeCaptureLimits::PrepassIndices(FrameCount);
	for (const int32 PrepassIndex : PrepassIndices)
	{
		const double Age = FrameTimes[PrepassIndex];
		Component->ReinitializeSystem();
		if (!SoloEmitter.IsEmpty() && !ApplyEmitterIsolation(*Component, *System, SoloEmitter, OutResult))
		{
			RestoreAuthoredEmitterEnablement(*Component, *System);
			RestoreViewport(*Session);
			return false;
		}
		Component->SetAgeUpdateMode(ENiagaraAgeUpdateMode::DesiredAge);
		Component->SetCanRenderWhileSeeking(true);
		Component->SetSeekDelta(static_cast<float>(SimulationStepSeconds));
		Component->SeekToDesiredAge(static_cast<float>(Age));
		Component->TickComponent(0.0f, LEVELTICK_All, nullptr);
		FString BoundsSource;
		const FBox FrameBounds = ResolveRuntimeWorldBounds(*Component, BoundsSource);
		if (FrameBounds.IsValid) SequenceBounds += FrameBounds;
		BoundsSources.Add(MakeShared<FJsonValueString>(BoundsSource));
	}
	if (!SequenceBounds.IsValid)
	{
		const FVector Origin = Component->GetComponentLocation();
		SequenceBounds = FBox(Origin - FVector(50.0f), Origin + FVector(50.0f));
	}
	const FVector Focus = bHasCameraLocation ? ExplicitLookAtLocation : SequenceBounds.GetCenter();
	FVector Camera = ExplicitCameraLocation;
	if (!bHasCameraLocation)
	{
		const float Radius = FMath::Max(SequenceBounds.GetExtent().Size(), 25.0f);
		const float HalfFovRadians = FMath::DegreesToRadians(static_cast<float>(HorizontalFovDegrees) * 0.5f);
		const float Distance = FMath::Max((Radius / FMath::Tan(HalfFovRadians)) * 1.35f * static_cast<float>(FramingScale), 50.0f);
		Camera = Focus + CameraOffset.GetSafeNormal() * Distance;
	}
	ViewportClient->SetViewLocation(Camera);
	ViewportClient->SetViewRotation((Focus - Camera).Rotation());
	ViewportClient->ViewFOV = static_cast<float>(HorizontalFovDegrees);
	ViewportClient->SetViewMode(VMI_Lit);

	FViewport* Viewport = ViewportClient->Viewport;
	// Prime the GPU Niagara proxy with one complete deterministic simulation/render pass.
	// Viewport-only draws are insufficient immediately after a transient component is registered.
	for (const int32 PrepassIndex : PrepassIndices)
	{
		const double WarmAge = FrameTimes[PrepassIndex];
		Component->ReinitializeSystem();
		if (!SoloEmitter.IsEmpty() && !ApplyEmitterIsolation(*Component, *System, SoloEmitter, OutResult))
		{
			RestoreAuthoredEmitterEnablement(*Component, *System);
			RestoreViewport(*Session);
			return false;
		}
		Component->SetAgeUpdateMode(ENiagaraAgeUpdateMode::DesiredAge);
		Component->SetCanRenderWhileSeeking(true);
		Component->SetSeekDelta(static_cast<float>(SimulationStepSeconds));
		Component->SeekToDesiredAge(static_cast<float>(WarmAge));
		Component->TickComponent(0.0f, LEVELTICK_All, nullptr);
		Component->UpdateBounds();
		Component->MarkRenderTransformDirty();
		Component->MarkRenderDynamicDataDirty();
		ViewportClient->RequestRealTimeFrames(1);
		Viewport->Invalidate();
		Viewport->Draw();
		FlushRenderingCommands();
	}
	if (!Session->bCapturePrimed)
	{
		Session->bCapturePrimed = true;
		RestoreAuthoredEmitterEnablement(*Component, *System);
		RestoreViewport(*Session);
		OutResult = ReviewError(TEXT("RENDER_WARMUP_REQUIRED"), TEXT("The transient Niagara scene proxy was primed. Retry the capture once after this call returns to the Editor tick."));
		OutResult->SetBoolField(TEXT("retryable"), true);
		return false;
	}
	VFXForgeCaptureNaming::FReservation Reservation;
	// This private argument is only emitted by the owned sweep; not in the public schema.
	FString ViewDirectory; Input->TryGetStringField(TEXT("_view_directory"), ViewDirectory);
	if (ViewDirectory.IsEmpty() && !Reservation.Acquire(FPaths::ProjectSavedDir() / TEXT("Forge/Effects"), EffectName, CaptureName))
	{
		RestoreAuthoredEmitterEnablement(*Component, *System); RestoreViewport(*Session);
		OutResult = ReviewError(TEXT("CAPTURE_ALLOCATION_FAILED"), Reservation.Error); return false;
	}
	const FString CaptureId = ViewDirectory.IsEmpty() ? Reservation.CaptureId : FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString SequenceDirectory = ViewDirectory.IsEmpty() ? Reservation.Directory : ViewDirectory;
	if (!ViewDirectory.IsEmpty() && !IFileManager::Get().MakeDirectory(*ViewDirectory,true)) { OutResult=ReviewError(TEXT("CAPTURE_ALLOCATION_FAILED"),TEXT("Cannot create owned view directory.")); return false; }
	bool bProgressVerified = bContinuous; double PreviousObservedAge = -1.0;
	TArray<TSharedPtr<FJsonValue>> Frames;
	// Wall-clock guard for long synchronous captures; frames written so far are retained.
	const double CaptureWallStart = FPlatformTime::Seconds();
	constexpr double CaptureWallBudgetSeconds = 900.0;
	for (int32 FrameIndex = 0; FrameIndex < FrameCount; ++FrameIndex)
	{
		const double Age = FrameTimes[FrameIndex];
		if (FPlatformTime::Seconds() - CaptureWallStart > CaptureWallBudgetSeconds)
		{
			RestoreAuthoredEmitterEnablement(*Component, *System);
			RestoreViewport(*Session);
			OutResult = ReviewError(TEXT("CAPTURE_TIMEOUT"), FString::Printf(TEXT("Capture exceeded %.0f s wall time after %d of %d frames. Retained frames are not a complete sequence."), CaptureWallBudgetSeconds, FrameIndex, FrameCount));
			OutResult->SetStringField(TEXT("retained_sequence_directory"), SequenceDirectory);
			OutResult->SetNumberField(TEXT("frames_written"), FrameIndex);
			return false;
		}
		if (!bContinuous || FrameIndex == 0) Component->ReinitializeSystem();
		if (!SoloEmitter.IsEmpty() && !ApplyEmitterIsolation(*Component, *System, SoloEmitter, OutResult))
		{
			RestoreAuthoredEmitterEnablement(*Component, *System);
			RestoreViewport(*Session);
			return false;
		}
		Component->SetAgeUpdateMode(ENiagaraAgeUpdateMode::DesiredAge);
		Component->SetCanRenderWhileSeeking(true);
		Component->SetSeekDelta(static_cast<float>(SimulationStepSeconds));
		Component->SeekToDesiredAge(static_cast<float>(Age));
		Component->TickComponent(0.0f, LEVELTICK_All, nullptr);
        // DesiredAge is time-budgeted by Niagara. A single tick need not reach the
        // requested age; bounded retries avoid mistaking repeated images for motion.
        if (bContinuous)
        {
            const double SeekDeadline=FPlatformTime::Seconds()+2.0;
            for(int32 Attempt=0;Attempt<64&&FPlatformTime::Seconds()<SeekDeadline;++Attempt)
            {
                const auto Controller=Component->GetSystemInstanceController();
                const auto* Instance=Controller&&Controller->IsValid()&&Controller->IsSolo()?Controller->GetSoloSystemInstance():nullptr;
                if(!Instance||Instance->IsComplete()||Instance->GetAge()>=Age-SimulationStepSeconds*1.5-1.e-5)break;
                Component->TickComponent(0.0f,LEVELTICK_All,nullptr);
            }
        }
		Component->UpdateBounds();
		Component->MarkRenderTransformDirty();
		Component->MarkRenderDynamicDataDirty();
		ViewportClient->RequestRealTimeFrames(2);
		const FString Path = SequenceDirectory / VFXForgeCaptureLimits::SequenceFrameFileName(FrameIndex, FrameCount);
		if (!SaveViewportPng(*Viewport, Path, OutResult))
		{
			RestoreAuthoredEmitterEnablement(*Component, *System);
			RestoreViewport(*Session);
			return false;
		}
		TSharedRef<FJsonObject> Frame = MakeShared<FJsonObject>();
		FString PngSHA;VFXForgeSourceArt::FFailure HashFailure;
		if(!VFXForgeSourceArt::HashFile(Path,PngSHA,HashFailure))
		{
			RestoreAuthoredEmitterEnablement(*Component,*System);RestoreViewport(*Session);
			OutResult=ReviewError(TEXT("CAPTURE_HASH_FAILED"),HashFailure.Detail);return false;
		}
		Frame->SetStringField(TEXT("png_sha256"),PngSHA.ToLower());
		Frame->SetNumberField(TEXT("frame_index"), FrameIndex);
		Frame->SetNumberField(TEXT("simulation_age"), Age);
		// Requested time alone is not evidence that DesiredAge finished seeking.
		bool AgeMeasured = false, CompleteBeforeAge = false; double ObservedAge = 0;
		if (const FNiagaraSystemInstanceControllerPtr Controller = Component->GetSystemInstanceController())
			if (const FNiagaraSystemInstance* Instance = (Controller->IsValid() && Controller->IsSolo()) ? Controller->GetSoloSystemInstance() : nullptr)
			{ ObservedAge = Instance->GetAge(); AgeMeasured = true; CompleteBeforeAge = Instance->IsComplete() && ObservedAge <= Age + SimulationStepSeconds; }
		bProgressVerified &= AgeMeasured && FMath::Abs(ObservedAge-Age)<=SimulationStepSeconds*1.5+1.e-5 && ObservedAge>PreviousObservedAge;
		PreviousObservedAge=ObservedAge;
		Frame->SetBoolField(TEXT("simulation_age_measured"), AgeMeasured);
		if (AgeMeasured) Frame->SetNumberField(TEXT("observed_system_age"), ObservedAge);
		Frame->SetBoolField(TEXT("seek_age_within_step"), AgeMeasured && FMath::Abs(ObservedAge - Age) <= SimulationStepSeconds * 1.5 + 1.e-5);
		Frame->SetBoolField(TEXT("system_completed_before_sample"), CompleteBeforeAge);
		Frame->SetStringField(TEXT("file_path"), Path);
		FString FrameBoundsSource;
		Frame->SetObjectField(TEXT("runtime_bounds"), BoxJson(ResolveRuntimeWorldBounds(*Component, FrameBoundsSource)));
		Frame->SetStringField(TEXT("runtime_bounds_source"), FrameBoundsSource);
		{
			// Read-only density telemetry: lets the caller see emitters shutting off together
			// or losing linger from measured counts. No threshold or verdict is applied here.
			TArray<TSharedPtr<FJsonValue>> EmitterCounts;
			int64 TotalParticles = 0;
			bool bCountsMeasured = false;
			if (const FNiagaraSystemInstanceControllerPtr Controller = Component->GetSystemInstanceController())
			{
				if (const FNiagaraSystemInstance* Instance = (Controller->IsValid() && Controller->IsSolo()) ? Controller->GetSoloSystemInstance() : nullptr)
				{
					bCountsMeasured = true;
					for (const FNiagaraEmitterInstanceRef& Emitter : Instance->GetEmitters())
					{
						const bool bGpu = VFXForgeEmitterIsGpu(*Emitter);
						const int32 Count = Emitter->GetNumParticles();
						TotalParticles += Count;
						TSharedRef<FJsonObject> Row = MakeShared<FJsonObject>();
						Row->SetStringField(TEXT("emitter_name"), Emitter->GetEmitterHandle().GetName().ToString());
						Row->SetStringField(TEXT("sim_target"), bGpu ? TEXT("gpu") : TEXT("cpu"));
						Row->SetNumberField(TEXT("particle_count"), Count);
						Row->SetStringField(TEXT("count_source"), bGpu ? TEXT("gpu_readback_may_lag") : TEXT("cpu_buffer"));
						Row->SetStringField(TEXT("execution_state"), VFXForgeEmitterStateName(*Emitter));
						Row->SetBoolField(TEXT("enabled"), Emitter->GetEmitterHandle().GetIsEnabled());
						EmitterCounts.Add(MakeShared<FJsonValueObject>(Row));
					}
				}
			}
			Frame->SetBoolField(TEXT("particle_counts_measured"), bCountsMeasured);
			Frame->SetNumberField(TEXT("total_particle_count"), static_cast<double>(TotalParticles));
			Frame->SetArrayField(TEXT("per_emitter_particle_counts"), EmitterCounts);
		}
		if (bSampleCpuParticles)
		{
			TArray<TSharedPtr<FJsonValue>> Samples;
			if (const FNiagaraSystemInstanceControllerPtr Controller = Component->GetSystemInstanceController())
			{
				if (const FNiagaraSystemInstance* Instance = (Controller->IsValid() && Controller->IsSolo()) ? Controller->GetSoloSystemInstance() : nullptr)
				{
					for (const FNiagaraEmitterInstanceRef& Emitter : Instance->GetEmitters())
					{
						if (Emitter->GetSimTarget() != ENiagaraSimTarget::CPUSim || Emitter->GetNumParticles() <= 0) continue;
						const FNiagaraDataSet& Data = Emitter->GetParticleData();
						const auto Positions = FNiagaraDataSetAccessor<FNiagaraPosition>::CreateReader(Data, TEXT("Position"));
						const auto Homes = FNiagaraDataSetAccessor<FNiagaraPosition>::CreateReader(Data, TEXT("HomePosition"));
						const auto Velocities = FNiagaraDataSetAccessor<FVector3f>::CreateReader(Data, TEXT("Velocity"));
						const auto SubImages = FNiagaraDataSetAccessor<float>::CreateReader(Data, TEXT("SubImageIndex"));
						TSharedRef<FJsonObject> EmitterSample = MakeShared<FJsonObject>();
						EmitterSample->SetStringField(TEXT("emitter_name"), Emitter->GetEmitterHandle().GetName().ToString());
						EmitterSample->SetNumberField(TEXT("particle_count"), Emitter->GetNumParticles());
						EmitterSample->SetBoolField(TEXT("position_readable"), Positions.IsValid());
						EmitterSample->SetBoolField(TEXT("home_readable"), Homes.IsValid());
						EmitterSample->SetBoolField(TEXT("velocity_readable"), Velocities.IsValid());
						EmitterSample->SetBoolField(TEXT("sub_image_index_readable"), SubImages.IsValid());
						TArray<TSharedPtr<FJsonValue>> Particles;
						for (int32 ParticleIndex = 0; ParticleIndex < FMath::Min(Emitter->GetNumParticles(), 16); ++ParticleIndex)
						{
							TSharedRef<FJsonObject> Particle = MakeShared<FJsonObject>();
							Particle->SetNumberField(TEXT("buffer_index"), ParticleIndex);
							if (Positions.IsValid()) Particle->SetObjectField(TEXT("position"), VectorJson(FVector(Positions.Get(ParticleIndex))));
							if (Homes.IsValid()) Particle->SetObjectField(TEXT("home_position"), VectorJson(FVector(Homes.Get(ParticleIndex))));
							if (Velocities.IsValid()) Particle->SetObjectField(TEXT("velocity"), VectorJson(FVector(Velocities.Get(ParticleIndex))));
							if (SubImages.IsValid() && FMath::IsFinite(SubImages.Get(ParticleIndex))) Particle->SetNumberField(TEXT("sub_image_index"), SubImages.Get(ParticleIndex));
							Particles.Add(MakeShared<FJsonValueObject>(Particle));
						}
						EmitterSample->SetArrayField(TEXT("particles"), Particles);
						Samples.Add(MakeShared<FJsonValueObject>(EmitterSample));
					}
				}
			}
			Frame->SetArrayField(TEXT("cpu_particle_samples"), Samples);
			Frame->SetStringField(TEXT("particle_sample_scope"), TEXT("Simulation-space CPU buffer; indices are not persistent IDs; at most 16 per emitter; no GPU readback"));
		}
		Frames.Add(MakeShared<FJsonValueObject>(Frame));
	}
	const bool bCapturedExposureFixed=ViewportClient->ExposureSettings.bFixed;
	const double CapturedEV100=ViewportClient->ExposureSettings.FixedEV100;
	RestoreAuthoredEmitterEnablement(*Component, *System);
	RestoreViewport(*Session);

	TSharedRef<FJsonObject> Report = MakeShared<FJsonObject>();
	Report->SetBoolField(TEXT("success"), true);
	Report->SetStringField(TEXT("review_session_id"), Id);
	Report->SetStringField(TEXT("capture_id"), CaptureId);
	FString EndSourceRevision;
	if (!VFXForgeNiagaraStackAudit::CaptureSourceRevision(*System, EndSourceRevision, nullptr, &RevisionDiagnostics)
		|| CaptureSourceRevision != EndSourceRevision)
	{
		OutResult = ReviewError(TEXT("CAPTURE_SOURCE_CHANGED"), TEXT("Source revision changed or became unavailable during capture. Retained frames are not accepted evidence."));
		OutResult->SetStringField(TEXT("retained_sequence_directory"), SequenceDirectory);
		OutResult->SetStringField(TEXT("source_revision_before"), CaptureSourceRevision);
		OutResult->SetStringField(TEXT("source_revision_after"), EndSourceRevision);
		return false;
	}
	Report->SetStringField(TEXT("system_path"), System->GetPathName());
	Report->SetStringField(TEXT("project_dir"), FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()));
	Report->SetStringField(TEXT("engine_version"), FEngineVersion::Current().ToString());
	Report->SetStringField(TEXT("captured_at_utc"), FDateTime::UtcNow().ToIso8601());
	Report->SetStringField(TEXT("source_revision"), CaptureSourceRevision);
    Report->SetBoolField(TEXT("continuous_simulation"), bContinuous);
    Report->SetBoolField(TEXT("simulation_progress_verified"), bProgressVerified);
    Report->SetNumberField(TEXT("recorded_segment_reinitializations"), bContinuous ? 1 : FrameCount);
    Report->SetStringField(TEXT("art_review_status"), TEXT("not_reviewed"));
    Report->SetBoolField(TEXT("handoff_ready"),false);
    Report->SetStringField(TEXT("temporal_scope"), TEXT("Sparse DesiredAge samples; continuous mode shares one simulation in the recorded segment. Warmup/framing happen before that segment. Not full-rate playback or verified persistent particle identity."));
	Report->SetBoolField(TEXT("source_revision_unchanged"), true);
	Report->SetBoolField(TEXT("source_package_dirty"), System->GetOutermost()->IsDirty());
	Report->SetNumberField(TEXT("start_seconds"), StartSeconds);
	Report->SetBoolField(TEXT("exposure_lock_requested"),LockRequest.Exposure);
	Report->SetBoolField(TEXT("exposure_fixed"),bCapturedExposureFixed);
	Report->SetNumberField(TEXT("exposure_ev100"),CapturedEV100);
	Report->SetBoolField(TEXT("random_seed_offset_locked"),LockRequest.Seed&&Component->GetRandomSeedOffset()==LockRequest.Offset);
	Report->SetNumberField(TEXT("random_seed_offset"),Component->GetRandomSeedOffset());
	Report->SetArrayField(TEXT("seed_emitter_evidence"),SeedEvidence);
	Report->SetBoolField(TEXT("repeatability_verified"),false);
	Report->SetStringField(TEXT("randomness_scope"),TEXT("Authored emitter determinism and component seed offset only. External data/time and pixel repeatability not audited by this capture."));
	Report->SetStringField(TEXT("deterministic_seek_scope"),TEXT("DesiredAge integration sampling, not a certification of random or visual repeatability."));
	Report->SetNumberField(TEXT("simulation_step_seconds"), SimulationStepSeconds);
	Report->SetStringField(TEXT("simulation_step_scope"), TEXT("DesiredAge seek integration step, not measured display FPS"));
	Report->SetNumberField(TEXT("end_seconds"), EndSeconds);
	Report->SetNumberField(TEXT("frame_count"), FrameCount);
	Report->SetStringField(TEXT("sample_timing_mode"),RequestedTimes.IsEmpty()?TEXT("uniform_range"):TEXT("explicit_ages"));
	Report->SetStringField(TEXT("sample_age_scope"),TEXT("Requested double ages recorded; native Niagara DesiredAge uses float and integration steps. Not measured render/display timestamps."));
	Report->SetNumberField(TEXT("framing_scale"), FramingScale);
	Report->SetStringField(TEXT("camera_view"), CameraView);
	Report->SetNumberField(TEXT("camera_yaw_offset_degrees"), CameraYawOffset);
	Report->SetStringField(TEXT("camera_mode"), bHasCameraLocation ? TEXT("explicit") : TEXT("bounds"));
	Report->SetNumberField(TEXT("horizontal_fov_degrees"), HorizontalFovDegrees);
	Report->SetStringField(TEXT("solo_emitter"), SoloEmitter);
	Report->SetBoolField(TEXT("camera_fixed"), true);
	Report->SetBoolField(TEXT("deterministic_seek"), true);
	Report->SetNumberField(TEXT("render_warmup_frames"), PrepassIndices.Num());
	Report->SetNumberField(TEXT("prepass_sample_count"), PrepassIndices.Num());
	Report->SetBoolField(TEXT("art_review_eligible"), FrameCount <= VFXForgeCaptureLimits::LegacySequenceFrames);
	Report->SetStringField(TEXT("frame_rate_scope"), TEXT("Frames are DesiredAge samples at the listed simulation_age values. Any playback rate is chosen by the external assembler; none is implied here."));
	Report->SetBoolField(TEXT("game_view_capture"), false);
	Report->SetBoolField(TEXT("editor_overlays_hidden"), true);
	Report->SetStringField(TEXT("viewport_type"), TEXT("perspective"));
	Report->SetObjectField(TEXT("sequence_focus_bounds"), BoxJson(SequenceBounds));
	Report->SetObjectField(TEXT("camera_location"), VectorJson(Camera));
	Report->SetObjectField(TEXT("look_at_location"), VectorJson(Focus));
	Report->SetArrayField(TEXT("sample_bounds_sources"), BoundsSources);
	Report->SetArrayField(TEXT("frames"), Frames);
	for (const auto& Pair : StackGate->Values) Report->SetField(Pair.Key, Pair.Value);
	Report->SetStringField(TEXT("view_coverage"), TEXT("single_view"));
	if (WriteJson(SequenceDirectory / TEXT("capture.json"), Report).IsEmpty()) { OutResult=ReviewError(TEXT("CAPTURE_MANIFEST_FAILED"),TEXT("Cannot save capture.json.")); return false; }
	const FString ManifestPath = SequenceDirectory / TEXT("sequence_manifest.json");
	if (WriteJson(ManifestPath, Report).IsEmpty())
	{
		OutResult = ReviewError(TEXT("CAPTURE_MANIFEST_FAILED"), TEXT("Frames were retained but manifest save failed; capture not registered for Lab push."));
		OutResult->SetStringField(TEXT("retained_sequence_directory"), SequenceDirectory);
		return false;
	}
	Reservation.SetViews({CameraView});
	if (ViewDirectory.IsEmpty() && !Reservation.Finish(TEXT("completed")))
	{
		OutResult = ReviewError(TEXT("CAPTURE_INDEX_FAILED"), TEXT("Frames and manifest retained but captures.json update failed; not registered for push."));
		OutResult->SetStringField(TEXT("retained_sequence_directory"), SequenceDirectory); return false;
	}
	FString PushRegistrationReason;
	const bool PushRegistered = VFXForgeReviewLabBridge::RememberCapture(Report, SequenceDirectory, PushRegistrationReason);
	Report->SetBoolField(TEXT("review_lab_push_registered"), PushRegistered);
	Report->SetStringField(TEXT("review_lab_push_registration_reason"), PushRegistrationReason);
	const FString ReportPath = ManifestPath;
	Report->SetStringField(TEXT("report_path"), ReportPath);
	OutResult = Report;
	return true;
}

#include "VFXForgeReviewSweep.inl"

bool FVFXForgeVFXReviewToolset::ProfileSession(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureReviewContext(OutResult)) return false;
	FString Id;
	if (!RequiredString(Input, TEXT("review_session_id"), Id, OutResult)) return false;
	FState::FSession* Session = ResolveSession(*State, Id, OutResult);
	if (!Session) return false;
	UNiagaraComponent* Component = Session->Component.Get();
	UNiagaraSystem* System = Session->System.Get();
	Component->UpdateBounds();

	int32 ParticleCount = 0;
	bool bParticleCountMeasured = false;
	TMap<FName, const FNiagaraEmitterInstance*> RuntimeEmitters;
	if (const FNiagaraSystemInstanceControllerPtr Controller = Component->GetSystemInstanceController())
	{
		if (FNiagaraSystemInstance* Instance = (Controller->IsValid() && Controller->IsSolo()) ? Controller->GetSoloSystemInstance() : nullptr)
		{
			for (const FNiagaraEmitterInstanceRef& Emitter : Instance->GetEmitters())
			{
				ParticleCount += Emitter->GetNumParticles();
				RuntimeEmitters.Add(Emitter->GetEmitterHandle().GetName(), &Emitter.Get());
			}
			bParticleCountMeasured = true;
		}
	}

	int32 RendererCount = 0;
	int32 GpuEmitterCount = 0;
	TArray<TSharedPtr<FJsonValue>> PerEmitter;
	for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
	{
		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		if (const FVersionedNiagaraEmitterData* Data = Instance.Emitter ? Instance.GetEmitterData() : nullptr)
		{
			RendererCount += Data->GetRenderers().Num();
			if (Data->SimTarget == ENiagaraSimTarget::GPUComputeSim) ++GpuEmitterCount;

			const FNiagaraEmitterInstance* RuntimeEmitter = RuntimeEmitters.FindRef(Handle.GetName());
			const int32 RuntimeParticles = RuntimeEmitter ? RuntimeEmitter->GetNumParticles() : 0;
			int32 EnabledRendererCount = 0;
			bool bExpectedMaterialMissing = false;
			TArray<TSharedPtr<FJsonValue>> RendererTypes;
			for (const UNiagaraRendererProperties* Renderer : Data->GetRenderers())
			{
				if (!Renderer) continue;
				const bool bEnabledAndSupported = Renderer->GetIsEnabled() && Renderer->IsSimTargetSupported(Data->SimTarget);
				if (bEnabledAndSupported) ++EnabledRendererCount;
				RendererTypes.Add(MakeShared<FJsonValueString>(Renderer->GetClass()->GetName()));
				if (bEnabledAndSupported && !Renderer->GetClass()->GetName().Contains(TEXT("Light")))
				{
					TArray<UMaterialInterface*> RendererMaterials;
					Renderer->GetUsedMaterials(RuntimeEmitter, RendererMaterials);
					bExpectedMaterialMissing |= RendererMaterials.IsEmpty();
				}
			}
			FBox EmitterWorldBounds(EForceInit::ForceInit);
			if (RuntimeEmitter)
			{
				EmitterWorldBounds = RuntimeEmitter->GetBounds();
				if (EmitterWorldBounds.IsValid)
				{
					EmitterWorldBounds = EmitterWorldBounds.TransformBy(Component->GetComponentTransform());
				}
			}
			TArray<TSharedPtr<FJsonValue>> MismatchReasons;
			if (RuntimeParticles > 0 && EnabledRendererCount == 0)
			{
				MismatchReasons.Add(MakeShared<FJsonValueString>(TEXT("particles_present_but_no_enabled_supported_renderer")));
			}
			if (RuntimeParticles > 0 && bExpectedMaterialMissing)
			{
				MismatchReasons.Add(MakeShared<FJsonValueString>(TEXT("particles_present_but_renderer_material_missing")));
			}
			TSharedRef<FJsonObject> EmitterReport = MakeShared<FJsonObject>();
			EmitterReport->SetStringField(TEXT("name"), Handle.GetName().ToString());
			EmitterReport->SetBoolField(TEXT("authored_enabled"), Handle.GetIsEnabled());
			EmitterReport->SetStringField(TEXT("sim_target"), Data->SimTarget == ENiagaraSimTarget::GPUComputeSim ? TEXT("gpu") : TEXT("cpu"));
			EmitterReport->SetBoolField(TEXT("runtime_instance_available"), RuntimeEmitter != nullptr);
			EmitterReport->SetNumberField(TEXT("particle_count"), RuntimeParticles);
			if (!RuntimeEmitter) EmitterReport->SetField(TEXT("particle_count"), MakeShared<FJsonValueNull>());
			EmitterReport->SetNumberField(TEXT("renderer_count"), Data->GetRenderers().Num());
			EmitterReport->SetNumberField(TEXT("enabled_supported_renderer_count"), EnabledRendererCount);
			EmitterReport->SetArrayField(TEXT("renderer_types"), RendererTypes);
			EmitterReport->SetObjectField(TEXT("runtime_world_bounds"), BoxJson(EmitterWorldBounds));
			EmitterReport->SetBoolField(TEXT("render_mismatch_suspected"), !MismatchReasons.IsEmpty());
			EmitterReport->SetArrayField(TEXT("render_mismatch_reasons"), MismatchReasons);
			PerEmitter.Add(MakeShared<FJsonValueObject>(EmitterReport));
		}
	}

	TArray<UMaterialInterface*> Materials;
	Component->GetUsedMaterials(Materials);
	TSet<UTexture*> UniqueTextures;
	int32 MaterialExpressionCount = 0;
	for (UMaterialInterface* Interface : Materials)
	{
		if (!Interface) continue;
		if (UMaterial* Material = Interface->GetBaseMaterial()) MaterialExpressionCount += Material->GetExpressions().Num();
		TArray<UTexture*> Textures;
		Interface->GetUsedTextures(Textures);
		for (UTexture* Texture : Textures) if (Texture) UniqueTextures.Add(Texture);
	}
	uint64 TextureMemory = 0;
	for (UTexture* Texture : UniqueTextures)
	{
		FResourceSizeEx Size(EResourceSizeMode::EstimatedTotal);
		Texture->GetResourceSizeEx(Size);
		TextureMemory += Size.GetTotalMemoryBytes();
	}

	const FBox WorldBounds = Component->Bounds.GetBox();
	const FBox FixedLocal = System->GetFixedBounds();
	const FBox FixedWorld = FixedLocal.IsValid ? FixedLocal.TransformBy(Component->GetComponentTransform()) : FBox(EForceInit::ForceInit);
	const bool bBoundsClipping = System->bFixedBounds && FixedWorld.IsValid && !FixedWorld.IsInsideOrOn(WorldBounds);
	float ScreenCoverageProxy = 0.0f;
	if (GCurrentLevelEditingViewportClient && GCurrentLevelEditingViewportClient->IsPerspective())
	{
		const float Distance = FVector::Distance(GCurrentLevelEditingViewportClient->GetViewLocation(), Component->Bounds.Origin);
		if (Distance > KINDA_SMALL_NUMBER)
		{
			const float AngularDiameter = 2.0f * FMath::Atan(Component->Bounds.SphereRadius / Distance);
			ScreenCoverageProxy = FMath::Clamp(AngularDiameter / FMath::DegreesToRadians(GCurrentLevelEditingViewportClient->ViewFOV), 0.0f, 4.0f);
		}
	}

	TSharedRef<FJsonObject> Measured = MakeShared<FJsonObject>();
	Measured->SetBoolField(TEXT("particle_count_available"), bParticleCountMeasured);
	Measured->SetNumberField(TEXT("particle_count"), ParticleCount);
	if (!bParticleCountMeasured) Measured->SetField(TEXT("particle_count"), MakeShared<FJsonValueNull>());
	Measured->SetNumberField(TEXT("emitter_count"), System->GetNumEmitters());
	Measured->SetNumberField(TEXT("gpu_emitter_count"), GpuEmitterCount);
	Measured->SetNumberField(TEXT("renderer_count"), RendererCount);
	Measured->SetNumberField(TEXT("material_count"), Materials.Num());
	Measured->SetNumberField(TEXT("texture_count"), UniqueTextures.Num());
	Measured->SetNumberField(TEXT("estimated_texture_memory_bytes"), static_cast<double>(TextureMemory));
	Measured->SetObjectField(TEXT("runtime_world_bounds"), BoxJson(WorldBounds));
	Measured->SetArrayField(TEXT("per_emitter"), PerEmitter);
	Measured->SetBoolField(TEXT("fixed_bounds_enabled"), System->bFixedBounds != 0);
	Measured->SetBoolField(TEXT("bounds_clipping_detected"), bBoundsClipping);
	TSharedRef<FJsonObject> Proxy = MakeShared<FJsonObject>();
	Proxy->SetNumberField(TEXT("draw_call_proxy"), RendererCount);
	Proxy->SetNumberField(TEXT("material_expression_count_proxy"), MaterialExpressionCount);
	Proxy->SetNumberField(TEXT("screen_coverage_fraction_proxy"), ScreenCoverageProxy);
	Proxy->SetStringField(TEXT("warning"), TEXT("Draw calls and material expression count are proxies, not GPU counters or compiled shader instruction counts."));

	TSharedRef<FJsonObject> Report = MakeShared<FJsonObject>();
	Report->SetBoolField(TEXT("success"), true);
	Report->SetStringField(TEXT("review_session_id"), Id);
	Report->SetObjectField(TEXT("measured"), Measured);
	Report->SetObjectField(TEXT("proxies"), Proxy);
	const FString ReportPath = WriteJson(Session->Directory / TEXT("performance_report.json"), Report);
	Report->SetStringField(TEXT("report_path"), ReportPath);
	OutResult = Report;
	return true;
}

bool FVFXForgeVFXReviewToolset::EndSession(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureReviewContext(OutResult)) return false;
	FString Id;
	if (!RequiredString(Input, TEXT("review_session_id"), Id, OutResult)) return false;
	FState::FSession* Session = ResolveSession(*State, Id, OutResult);
	if (!Session) return false;
	const FString Directory = Session->Directory;
	const FString ActorPath = Session->Actor->GetPathName();
	DestroySession(*Session);
	State->Sessions.Remove(Id);
	TSharedRef<FJsonObject> Report = MakeShared<FJsonObject>();
	Report->SetBoolField(TEXT("success"), true);
	Report->SetStringField(TEXT("review_session_id"), Id);
	Report->SetStringField(TEXT("destroyed_actor_path"), ActorPath);
	Report->SetBoolField(TEXT("camera_restored"), true);
	Report->SetBoolField(TEXT("temporary_state_cleaned"), true);
	Report->SetStringField(TEXT("ended_at_utc"), FDateTime::UtcNow().ToIso8601());
	const FString ReportPath = WriteJson(Directory / TEXT("session_end.json"), Report);
	Report->SetStringField(TEXT("report_path"), ReportPath);
	OutResult = Report;
	return true;
}

bool FVFXForgeVFXReviewToolset::AnalyzeBounds(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureReviewContext(OutResult)) return false;
	FString Id;
	if (!RequiredString(Input, TEXT("review_session_id"), Id, OutResult)) return false;
	FState::FSession* Session = ResolveSession(*State, Id, OutResult);
	if (!Session) return false;
	double Duration = 3.0;
	double SampleCountNumber = 24.0;
	double Padding = 0.15;
	if (!OptionalFiniteNumber(Input, TEXT("duration_seconds"), 3.0, 0.1, 60.0, Duration, OutResult)
		|| !OptionalFiniteNumber(Input, TEXT("sample_count"), 24.0, 2.0, 120.0, SampleCountNumber, OutResult)
		|| !OptionalFiniteNumber(Input, TEXT("padding"), 0.15, 0.0, 2.0, Padding, OutResult)) return false;
	if (FMath::FloorToDouble(SampleCountNumber) != SampleCountNumber)
	{
		OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("sample_count must be a whole number."));
		return false;
	}
	UNiagaraComponent* Component = Session->Component.Get();
	const int32 SampleCount = static_cast<int32>(SampleCountNumber);
	FBox Union(EForceInit::ForceInit);
	for (int32 Index = 0; Index < SampleCount; ++Index)
	{
		const float Age = static_cast<float>(Duration * Index / (SampleCount - 1));
		Component->ReinitializeSystem();
		Component->AdvanceSimulationByTime(Age, 1.0f / 60.0f);
		Component->UpdateBounds();
		const FBox LocalBounds = Component->Bounds.GetBox().TransformBy(Component->GetComponentTransform().Inverse());
		if (LocalBounds.IsValid) Union += LocalBounds;
	}
	if (!Union.IsValid)
	{
		OutResult = ReviewError(TEXT("BOUNDS_UNAVAILABLE"), TEXT("The sampled Niagara component produced no valid bounds."));
		return false;
	}
	const FVector PaddingExtent = Union.GetExtent() * Padding;
	const FBox Recommended(Union.Min - PaddingExtent, Union.Max + PaddingExtent);
	TSharedRef<FJsonObject> Report = MakeShared<FJsonObject>();
	Report->SetBoolField(TEXT("success"), true);
	Report->SetStringField(TEXT("review_session_id"), Id);
	Report->SetNumberField(TEXT("duration_seconds"), Duration);
	Report->SetNumberField(TEXT("sample_count"), SampleCount);
	Report->SetNumberField(TEXT("padding"), Padding);
	Report->SetObjectField(TEXT("sampled_local_bounds"), BoxJson(Union));
	Report->SetObjectField(TEXT("recommended_local_bounds"), BoxJson(Recommended));
	Report->SetBoolField(TEXT("asset_written"), false);
	const FString ReportPath = WriteJson(Session->Directory / TEXT("bounds_analysis.json"), Report);
	Report->SetStringField(TEXT("report_path"), ReportPath);
	OutResult = Report;
	return true;
}

bool FVFXForgeVFXReviewToolset::SetFixedBounds(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureReviewContext(OutResult)) return false;
	FString AssetPath;
	bool bSave = false;
	if (!RequiredString(Input, TEXT("asset_path"), AssetPath, OutResult)
		|| !Input->TryGetBoolField(TEXT("save_asset"), bSave))
	{
		if (!OutResult.IsValid()) OutResult = ReviewError(TEXT("INVALID_ARGUMENT"), TEXT("save_asset is required and must be boolean."));
		return false;
	}
	FBox Bounds;
	if (!ReadBox(Input, Bounds, OutResult)) return false;
	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *AssetPath);
	if (!System)
	{
		OutResult = ReviewError(TEXT("ASSET_NOT_FOUND"), TEXT("asset_path does not resolve to a Niagara System."));
		return false;
	}
	const FBox OriginalBounds = System->GetFixedBounds();
	const bool bOriginalEnabled = System->bFixedBounds != 0;
	const bool bPackageDirtyBefore = System->GetOutermost()->IsDirty();
	const FScopedTransaction Transaction(NSLOCTEXT("VFXForge", "SetNiagaraFixedBounds", "Forge Set Niagara Fixed Bounds"));
	System->Modify();
	System->bFixedBounds = true;
	System->SetFixedBounds(Bounds);
	System->PostEditChange();
	System->RequestCompile(false, nullptr, nullptr);
	System->WaitForCompilationComplete(false, false);
	const FBox ReadBack = System->GetFixedBounds();
	const bool bVerified = System->bFixedBounds && ReadBack.Min.Equals(Bounds.Min, KINDA_SMALL_NUMBER) && ReadBack.Max.Equals(Bounds.Max, KINDA_SMALL_NUMBER);
	if (!bVerified || (bSave && !UEditorLoadingAndSavingUtils::SavePackages({System->GetOutermost()}, false)))
	{
		System->bFixedBounds = bOriginalEnabled;
		System->SetFixedBounds(OriginalBounds);
		System->PostEditChange();
		System->GetOutermost()->SetDirtyFlag(bPackageDirtyBefore);
		OutResult = ReviewError(TEXT("BOUNDS_WRITE_FAILED"), TEXT("Fixed bounds did not verify or save; the original state was restored."));
		return false;
	}
	if (!bSave && !bPackageDirtyBefore) System->GetOutermost()->SetDirtyFlag(false);
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), System->GetPathName());
	OutResult->SetObjectField(TEXT("fixed_bounds"), BoxJson(ReadBack));
	OutResult->SetBoolField(TEXT("compile_complete"), !System->HasOutstandingCompilationRequests());
	OutResult->SetBoolField(TEXT("saved"), bSave);
	return true;
}


bool FVFXForgeVFXReviewToolset::RecordArtReview(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& OutResult) const
{
    if(!IsInGameThread()){OutResult=ReviewError(TEXT("GAME_THREAD_REQUIRED"),TEXT("Art review source validation requires game thread."));return false;}
    // Record loads owned manifests and verifies source/hash identity. Technical gate is
    // evaluated in Record against that same system, never accepted from client claims.
    return VFXForgeArtReview::Record(Input,OutResult);
}

bool FVFXForgeVFXReviewToolset::CheckReviewReady(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& OutResult) const
{
 TSharedPtr<FJsonObject> Diagnostics;
 if(!ReadCompileDiagnostics(Input,Diagnostics)){OutResult=Diagnostics;return false;}
 const FString Asset=Diagnostics->GetStringField(TEXT("asset_path"));
 auto Request=MakeShared<FJsonObject>();Request->SetStringField(TEXT("asset_path"),Asset);
 TSharedPtr<FJsonObject> Inventory,Analysis,Art;FString Id,AnalysisError;
 if(ToolRegistry){
  ToolRegistry->ExecuteTool(TEXT("Niagara"),TEXT("inspect_niagara_system"),Request,Inventory);
  if(Input->TryGetStringField(TEXT("analysis_id"),Id)&&!Id.IsEmpty()){
   auto A=MakeShared<FJsonObject>();A->SetStringField(TEXT("analysis_id"),Id);
   if(!ToolRegistry->ExecuteTool(TEXT("Knowledge"),TEXT("get_visual_analysis"),A,Analysis)){AnalysisError=TEXT("Persisted analysis unavailable.");Analysis.Reset();}
  }
 }
 FString Target;
 if(Analysis&&Analysis->TryGetStringField(TEXT("target_asset_path"),Target)){
  auto* Expected=LoadObject<UNiagaraSystem>(nullptr,*Target);
  if(!Expected||Expected->GetPathName()!=Asset)return (OutResult=ReviewError(TEXT("REVIEW_ASSET_MISMATCH"),TEXT("Analysis targets another asset."))),false;
 }else if(Analysis){AnalysisError=TEXT("Analysis has no exact target asset.");Analysis.Reset();}
 const TSharedPtr<FJsonObject>* ReviewInput=nullptr;
 if(Input->HasField(TEXT("art_review"))){
  if(!Input->TryGetObjectField(TEXT("art_review"),ReviewInput))return (OutResult=ReviewError(TEXT("INVALID_ARGUMENT"),TEXT("art_review must be an object."))),false;
  if(!VFXForgeArtReview::Record(*ReviewInput,Art,false)){
   auto Failure=Art;VFXForgeReviewReadiness::Evaluate(Analysis,Inventory,Diagnostics,nullptr,VFXForgeReviewReadiness::Enforce(),OutResult);
   OutResult->SetObjectField(TEXT("art_evidence_error"),Failure);return OutResult->GetBoolField(TEXT("success"));
  }
  if(Art->GetStringField(TEXT("asset_path"))!=Asset)return (OutResult=ReviewError(TEXT("REVIEW_ASSET_MISMATCH"),TEXT("Art evidence targets another asset."))),false;
 }
 const bool Result=VFXForgeReviewReadiness::Evaluate(Analysis,Inventory,Diagnostics,Art,VFXForgeReviewReadiness::Enforce(),OutResult);
 OutResult->SetStringField(TEXT("asset_path"),Asset);OutResult->SetObjectField(TEXT("technical_evidence"),Diagnostics);
 if(!AnalysisError.IsEmpty())OutResult->SetStringField(TEXT("analysis_error"),AnalysisError);
 if(Art)OutResult->SetObjectField(TEXT("art_evidence"),Art);
 return Result;
}

