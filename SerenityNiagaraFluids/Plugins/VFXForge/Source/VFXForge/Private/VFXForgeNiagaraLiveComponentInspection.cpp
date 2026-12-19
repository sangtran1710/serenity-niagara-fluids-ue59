#include "VFXForgeNiagaraLiveComponentInspection.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "NiagaraComponent.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraEmitterInstance.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemInstance.h"
#include "NiagaraSystemInstanceController.h"
#include "VFXForgeNiagaraValueCodec.h"

namespace
{
TSharedRef<FJsonObject> InspectionError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), false);
	Result->SetStringField(TEXT("error_code"), Code);
	Result->SetStringField(TEXT("error_message"), Message);
	return Result;
}

TSharedRef<FJsonObject> VectorJson(const FVector& Value)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetNumberField(TEXT("x"), Value.X);
	Result->SetNumberField(TEXT("y"), Value.Y);
	Result->SetNumberField(TEXT("z"), Value.Z);
	return Result;
}

TSharedRef<FJsonObject> RotatorJson(const FRotator& Value)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetNumberField(TEXT("pitch"), Value.Pitch);
	Result->SetNumberField(TEXT("yaw"), Value.Yaw);
	Result->SetNumberField(TEXT("roll"), Value.Roll);
	return Result;
}

TSharedRef<FJsonObject> TransformJson(const FTransform& Value)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetObjectField(TEXT("location"), VectorJson(Value.GetLocation()));
	Result->SetObjectField(TEXT("rotation"), RotatorJson(Value.Rotator()));
	Result->SetObjectField(TEXT("scale"), VectorJson(Value.GetScale3D()));
	return Result;
}

TSharedRef<FJsonObject> BoundsJson(const FBox& Value)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	const bool bValid = Value.IsValid != 0;
	Result->SetBoolField(TEXT("valid"), bValid);
	if (bValid)
	{
		Result->SetObjectField(TEXT("min"), VectorJson(Value.Min));
		Result->SetObjectField(TEXT("max"), VectorJson(Value.Max));
		Result->SetObjectField(TEXT("origin"), VectorJson(Value.GetCenter()));
		Result->SetObjectField(TEXT("extent"), VectorJson(Value.GetExtent()));
	}
	return Result;
}

AActor* ResolveActor(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	FString ActorLabel;
	FString ActorObjectPath;
	const bool bHasLabel = Input.IsValid() && Input->TryGetStringField(TEXT("actor_label"), ActorLabel) && !ActorLabel.IsEmpty();
	const bool bHasObjectPath = Input.IsValid() && Input->TryGetStringField(TEXT("actor_object_path"), ActorObjectPath) && !ActorObjectPath.IsEmpty();
	if (bHasLabel == bHasObjectPath)
	{
		OutResult = InspectionError(TEXT("INVALID_ARGUMENT"), TEXT("Provide exactly one of actor_label or actor_object_path."));
		return nullptr;
	}
	if (bHasObjectPath)
	{
		if (AActor* Actor = Cast<AActor>(StaticFindObject(AActor::StaticClass(), nullptr, *ActorObjectPath))) return Actor;
		OutResult = InspectionError(TEXT("ACTOR_NOT_FOUND"), FString::Printf(TEXT("actor_object_path did not resolve to a loaded AActor: %s"), *ActorObjectPath));
		return nullptr;
	}
	if (!GEditor || !GEditor->GetEditorWorldContext().World())
	{
		OutResult = InspectionError(TEXT("NO_EDITOR_WORLD"), TEXT("No editor world is active for actor_label resolution."));
		return nullptr;
	}
	for (TActorIterator<AActor> It(GEditor->GetEditorWorldContext().World()); It; ++It)
	{
		if (It->GetActorLabel() == ActorLabel) return *It;
	}
	OutResult = InspectionError(TEXT("ACTOR_NOT_FOUND"), FString::Printf(TEXT("No actor has label '%s' in the active editor world."), *ActorLabel));
	return nullptr;
}

TArray<TSharedPtr<FJsonValue>> OverrideValues(const UNiagaraComponent& Component)
{
	TArray<TSharedPtr<FJsonValue>> Values;
	const FNiagaraParameterStore& Store = Component.GetOverrideParameters();
	for (const FNiagaraVariableWithOffset& Stored : Store.ReadParameterVariables())
	{
		const FNiagaraTypeDefinition& Type = Stored.GetType();
		const uint8* Data = Store.GetParameterData(Stored);
		bool bSupported = false;
		TSharedRef<FJsonObject> Value = MakeShared<FJsonObject>();
		Value->SetStringField(TEXT("name"), Stored.GetName().ToString());
		Value->SetStringField(TEXT("type"), Type.GetName());
		Value->SetField(TEXT("value"), VFXForgeNiagaraValueCodec::DecodeValue(Type, Data, Type.GetSize(), bSupported));
		Value->SetBoolField(TEXT("value_decoded"), bSupported);
		if (!bSupported) Value->SetStringField(TEXT("value_note"), TEXT("The override type has no stable JSON decoder; value is null rather than guessed."));
		Values.Add(MakeShared<FJsonValueObject>(Value));
	}
	return Values;
}
}

bool VFXForgeNiagaraLiveComponentInspection::Inspect(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = InspectionError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Live Niagara component inspection must execute on the game thread."));
		return false;
	}
	AActor* Actor = ResolveActor(Input, OutResult);
	if (!Actor) return false;

	FString ComponentNameFilter;
	if (Input.IsValid() && Input->HasField(TEXT("component_name"))
		&& (!Input->TryGetStringField(TEXT("component_name"), ComponentNameFilter) || ComponentNameFilter.IsEmpty()))
	{
		OutResult = InspectionError(TEXT("INVALID_ARGUMENT"), TEXT("component_name must be a non-empty string when provided."));
		return false;
	}

	TInlineComponentArray<UNiagaraComponent*> Components(Actor);
	TArray<TSharedPtr<FJsonValue>> ComponentValues;
	int32 TotalParticles = 0;
	bool bParticleCountsMeasured = true;
	for (UNiagaraComponent* Component : Components)
	{
		if (!Component || (!ComponentNameFilter.IsEmpty() && Component->GetName() != ComponentNameFilter)) continue;
		Component->UpdateBounds();
		TSharedRef<FJsonObject> ComponentValue = MakeShared<FJsonObject>();
		ComponentValue->SetStringField(TEXT("component_name"), Component->GetName());
		ComponentValue->SetStringField(TEXT("component_path"), Component->GetPathName());
		ComponentValue->SetStringField(TEXT("system_path"), Component->GetAsset() ? Component->GetAsset()->GetPathName() : FString());
		ComponentValue->SetBoolField(TEXT("is_active"), Component->IsActive());
		ComponentValue->SetBoolField(TEXT("is_visible"), Component->IsVisible());
		ComponentValue->SetBoolField(TEXT("tick_enabled"), Component->IsComponentTickEnabled());
		ComponentValue->SetBoolField(TEXT("auto_activate"), Component->bAutoActivate);
		ComponentValue->SetBoolField(TEXT("force_solo"), Component->GetForceSolo());
		ComponentValue->SetObjectField(TEXT("relative_transform"), TransformJson(Component->GetRelativeTransform()));
		ComponentValue->SetObjectField(TEXT("world_transform"), TransformJson(Component->GetComponentTransform()));
		ComponentValue->SetObjectField(TEXT("world_bounds"), BoundsJson(Component->Bounds.GetBox()));
		ComponentValue->SetArrayField(TEXT("instance_user_parameter_overrides"), OverrideValues(*Component));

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
		bParticleCountsMeasured &= bComponentMeasured;
		ComponentValue->SetBoolField(TEXT("live_particle_counts_measured"), bComponentMeasured);
		TArray<TSharedPtr<FJsonValue>> Emitters;
		if (const UNiagaraSystem* System = Component->GetAsset())
		{
			for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
			{
				const FNiagaraEmitterInstance* Runtime = RuntimeEmitters.FindRef(Handle.GetName());
				const int32 ParticleCount = Runtime ? Runtime->GetNumParticles() : 0;
				TSharedRef<FJsonObject> EmitterValue = MakeShared<FJsonObject>();
				EmitterValue->SetStringField(TEXT("name"), Handle.GetName().ToString());
				EmitterValue->SetBoolField(TEXT("authored_enabled"), Handle.GetIsEnabled());
				EmitterValue->SetBoolField(TEXT("runtime_resolved"), Runtime != nullptr);
				EmitterValue->SetNumberField(TEXT("live_particle_count"), ParticleCount);
				if (!Runtime) EmitterValue->SetField(TEXT("live_particle_count"), MakeShared<FJsonValueNull>());
				if (Runtime) EmitterValue->SetBoolField(TEXT("disabled_by_isolation"), Runtime->IsDisabledFromIsolation());
				Emitters.Add(MakeShared<FJsonValueObject>(EmitterValue));
				TotalParticles += ParticleCount;
			}
		}
		ComponentValue->SetArrayField(TEXT("per_emitter"), Emitters);
		ComponentValues.Add(MakeShared<FJsonValueObject>(ComponentValue));
	}
	if (ComponentValues.IsEmpty())
	{
		OutResult = InspectionError(TEXT("NIAGARA_COMPONENT_NOT_FOUND"), ComponentNameFilter.IsEmpty()
			? TEXT("The resolved actor owns no NiagaraComponents.")
			: FString::Printf(TEXT("The resolved actor has no NiagaraComponent named '%s'."), *ComponentNameFilter));
		return false;
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("actor_label"), Actor->GetActorLabel());
	OutResult->SetStringField(TEXT("actor_object_path"), Actor->GetPathName());
	OutResult->SetNumberField(TEXT("component_count"), ComponentValues.Num());
	OutResult->SetBoolField(TEXT("live_particle_counts_measured"), bParticleCountsMeasured);
	OutResult->SetNumberField(TEXT("total_live_particle_count"), TotalParticles);
	if (!bParticleCountsMeasured)
	{
		OutResult->SetField(TEXT("total_live_particle_count"), MakeShared<FJsonValueNull>());
		OutResult->SetStringField(TEXT("measurement_limitation"), TEXT("Runtime counts unavailable for a non-Solo or uninitialized component; unavailable is not zero."));
	}
	OutResult->SetArrayField(TEXT("components"), ComponentValues);
	return true;
}
