#include "VFXForgeMaterialRuntimeOperations.h"

#include "Components/MeshComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "Engine/Texture.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Math/UnrealMathUtility.h"
#include "VFXForgeLiveMaterialSessionStore.h"

namespace
{
constexpr int32 MRMaxParametersPerType = 128;

struct FMRScalarWrite { FMaterialParameterInfo Info; FString Name; float Value = 0.0f; };
struct FMRVectorWrite { FMaterialParameterInfo Info; FString Name; FLinearColor Value; };
struct FMRTextureWrite { FMaterialParameterInfo Info; FString Name; UTexture* Value = nullptr; };

TSharedRef<FJsonObject> MakeMRError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), false);
	Result->SetStringField(TEXT("error_code"), Code);
	Result->SetStringField(TEXT("error_message"), Message);
	return Result;
}

bool EnsureMRGameThread(TSharedPtr<FJsonObject>& OutResult)
{
	if (IsInGameThread()) return true;
	OutResult = MakeMRError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Material Runtime UObject access must run on the Unreal game thread."));
	return false;
}

bool HasOnlyMRFields(const TSharedPtr<FJsonObject>& Object, const TSet<FString>& Allowed, TSharedPtr<FJsonObject>& OutResult)
{
	if (!Object.IsValid()) { OutResult = MakeMRError(TEXT("INVALID_ARGUMENT"), TEXT("arguments must be an object.")); return false; }
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Object->Values)
	{
		if (!Allowed.Contains(Pair.Key)) { OutResult = MakeMRError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("Unknown argument field: %s."), *Pair.Key)); return false; }
	}
	return true;
}

bool ReadMRRequiredString(const TSharedPtr<FJsonObject>& Object, const FString& Field, FString& OutValue, TSharedPtr<FJsonObject>& OutResult)
{
	if (!Object.IsValid() || !Object->TryGetStringField(Field, OutValue) || OutValue.IsEmpty())
	{
		OutResult = MakeMRError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s must be a non-empty string."), *Field));
		return false;
	}
	return true;
}

bool ReadMRRequiredBool(const TSharedPtr<FJsonObject>& Object, const FString& Field, bool& OutValue, TSharedPtr<FJsonObject>& OutResult)
{
	if (!Object.IsValid() || !Object->TryGetBoolField(Field, OutValue))
	{
		OutResult = MakeMRError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s must be a required boolean."), *Field));
		return false;
	}
	return true;
}

bool ResolveMRWorld(const FString& Context, UWorld*& OutWorld, TSharedPtr<FJsonObject>& OutResult)
{
	OutWorld = nullptr;
	if (!GEditor) { OutResult = MakeMRError(TEXT("WORLD_CONTEXT_UNAVAILABLE"), TEXT("The editor world is unavailable.")); return false; }
	if (Context == TEXT("editor")) OutWorld = GEditor->GetEditorWorldContext().World();
	else if (Context == TEXT("pie")) OutWorld = GEditor->PlayWorld;
	else { OutResult = MakeMRError(TEXT("INVALID_ARGUMENT"), TEXT("world_context must be editor or pie.")); return false; }
	if (!OutWorld) { OutResult = MakeMRError(TEXT("WORLD_CONTEXT_UNAVAILABLE"), FString::Printf(TEXT("The %s world is unavailable."), *Context)); return false; }
	return true;
}

bool ResolveMRActor(UWorld& World, const FString& ActorPath, AActor*& OutActor, TSharedPtr<FJsonObject>& OutResult)
{
	OutActor = FindObject<AActor>(nullptr, *ActorPath);
	if (!OutActor || OutActor->GetWorld() != &World || OutActor->GetPathName() != ActorPath)
	{
		OutResult = MakeMRError(TEXT("ACTOR_NOT_FOUND"), TEXT("actor_path must be an exact actor object path in the requested world."));
		return false;
	}
	return true;
}

bool ResolveMRComponent(AActor& Actor, const FString* ComponentPath, const FString* ComponentName, UPrimitiveComponent*& OutComponent, TSharedPtr<FJsonObject>& OutResult)
{
	OutComponent = nullptr;
	TArray<UActorComponent*> Components;
	Actor.GetComponents(Components);
	if (ComponentPath)
	{
		for (UActorComponent* Candidate : Components)
		{
			if (Candidate && Candidate->GetPathName() == *ComponentPath) { OutComponent = Cast<UPrimitiveComponent>(Candidate); break; }
		}
		if (!OutComponent)
		{
			const bool bMatchedNonPrimitive = Components.ContainsByPredicate([ComponentPath](const UActorComponent* Candidate) { return Candidate && Candidate->GetPathName() == *ComponentPath; });
			OutResult = MakeMRError(bMatchedNonPrimitive ? TEXT("COMPONENT_TYPE_MISMATCH") : TEXT("COMPONENT_NOT_FOUND"), TEXT("component_path must identify a PrimitiveComponent on the actor."));
			return false;
		}
		return true;
	}
	TArray<UPrimitiveComponent*> Matches;
	for (UActorComponent* Candidate : Components)
	{
		if (UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Candidate); Primitive && Primitive->GetName() == *ComponentName) Matches.Add(Primitive);
	}
	if (Matches.Num() == 0) { OutResult = MakeMRError(TEXT("COMPONENT_NOT_FOUND"), TEXT("component_name did not identify a PrimitiveComponent on the actor.")); return false; }
	if (Matches.Num() != 1) { OutResult = MakeMRError(TEXT("COMPONENT_AMBIGUOUS"), TEXT("component_name matched more than one PrimitiveComponent; use component_path.")); return false; }
	OutComponent = Matches[0];
	return true;
}

bool ResolveMRActorAndWorld(const TSharedPtr<FJsonObject>& Input, AActor*& OutActor, UWorld*& OutWorld, FString& OutContext, TSharedPtr<FJsonObject>& OutResult)
{
	FString ActorPath;
	if (!ReadMRRequiredString(Input, TEXT("actor_path"), ActorPath, OutResult) || !ReadMRRequiredString(Input, TEXT("world_context"), OutContext, OutResult)) return false;
	return ResolveMRWorld(OutContext, OutWorld, OutResult) && ResolveMRActor(*OutWorld, ActorPath, OutActor, OutResult);
}

bool SortMRInfo(const FMaterialParameterInfo& Left, const FMaterialParameterInfo& Right)
{
	if (Left.Name != Right.Name) return Left.Name.LexicalLess(Right.Name);
	if (Left.Association != Right.Association) return static_cast<uint8>(Left.Association) < static_cast<uint8>(Right.Association);
	return Left.Index < Right.Index;
}

void GatherMRParameterInfo(UMaterialInterface& Material, TArray<FMaterialParameterInfo>& Scalars, TArray<FMaterialParameterInfo>& Vectors, TArray<FMaterialParameterInfo>& Textures)
{
	TArray<FGuid> Ids;
	Material.GetAllScalarParameterInfo(Scalars, Ids); Ids.Reset();
	Material.GetAllVectorParameterInfo(Vectors, Ids); Ids.Reset();
	Material.GetAllTextureParameterInfo(Textures, Ids);
	Scalars.Sort(SortMRInfo); Vectors.Sort(SortMRInfo); Textures.Sort(SortMRInfo);
}

bool FindMRParameterInfo(const TArray<FMaterialParameterInfo>& Infos, const FString& Name, FMaterialParameterInfo& OutInfo)
{
	const FName Requested(*Name);
	const FMaterialParameterInfo* First = nullptr;
	for (const FMaterialParameterInfo& Info : Infos)
	{
		if (Info.Name != Requested) continue;
		if (Info.Association == EMaterialParameterAssociation::GlobalParameter) { OutInfo = Info; return true; }
		if (!First) First = &Info;
	}
	if (First) { OutInfo = *First; return true; }
	return false;
}

bool ContainsMRParameter(const TArray<FMaterialParameterInfo>& Infos, const FString& Name)
{
	const FName Requested(*Name);
	return Infos.ContainsByPredicate([Requested](const FMaterialParameterInfo& Info) { return Info.Name == Requested; });
}

bool ReadMROptionalArray(const TSharedPtr<FJsonObject>& Input, const FString& Field, const TArray<TSharedPtr<FJsonValue>>*& OutItems, TSharedPtr<FJsonObject>& OutResult)
{
	OutItems = nullptr;
	if (!Input->HasField(Field)) return true;
	const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
	if (!Input->TryGetArrayField(Field, Items) || !Items || Items->Num() > MRMaxParametersPerType)
	{
		OutResult = MakeMRError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s must be an array with at most %d items."), *Field, MRMaxParametersPerType));
		return false;
	}
	OutItems = Items;
	return true;
}

bool ReadMRItem(const TSharedPtr<FJsonValue>& Value, const TSet<FString>& Fields, TSharedPtr<FJsonObject>& OutObject, TSharedPtr<FJsonObject>& OutResult)
{
	if (!Value.IsValid() || Value->Type != EJson::Object) { OutResult = MakeMRError(TEXT("INVALID_ARGUMENT"), TEXT("Each parameter item must be an object.")); return false; }
	OutObject = Value->AsObject();
	return HasOnlyMRFields(OutObject, Fields, OutResult);
}

bool ReadMRParameterName(const TSharedPtr<FJsonObject>& Object, FString& OutName, TSharedPtr<FJsonObject>& OutResult)
{
	if (!ReadMRRequiredString(Object, TEXT("name"), OutName, OutResult)) return false;
	if (OutName.Len() > 128) { OutResult = MakeMRError(TEXT("INVALID_ARGUMENT"), TEXT("Parameter names may contain at most 128 characters.")); return false; }
	return true;
}

bool ResolveMRScalarWrites(const TArray<TSharedPtr<FJsonValue>>* Items, const TArray<FMaterialParameterInfo>& Scalars, const TArray<FMaterialParameterInfo>& Vectors, const TArray<FMaterialParameterInfo>& Textures, TArray<FMRScalarWrite>& OutWrites, TSharedPtr<FJsonObject>& OutResult)
{
	if (!Items) return true;
	TSet<FName> Names;
	for (const TSharedPtr<FJsonValue>& Item : *Items)
	{
		TSharedPtr<FJsonObject> Object; FString Name; double Value = 0.0;
		if (!ReadMRItem(Item, { TEXT("name"), TEXT("value") }, Object, OutResult) || !ReadMRParameterName(Object, Name, OutResult)) return false;
		const FName ParameterName(*Name);
		if (Names.Contains(ParameterName)) { OutResult = MakeMRError(TEXT("DUPLICATE_PARAMETER"), FString::Printf(TEXT("Scalar parameter %s occurs more than once."), *Name)); return false; }
		Names.Add(ParameterName);
		if (!Object->TryGetNumberField(TEXT("value"), Value) || !FMath::IsFinite(Value)) { OutResult = MakeMRError(TEXT("INVALID_ARGUMENT"), TEXT("Scalar parameter value must be finite.")); return false; }
		FMaterialParameterInfo Info;
		if (!FindMRParameterInfo(Scalars, Name, Info)) { OutResult = MakeMRError(ContainsMRParameter(Vectors, Name) || ContainsMRParameter(Textures, Name) ? TEXT("PARAMETER_TYPE_MISMATCH") : TEXT("PARAMETER_NOT_FOUND"), FString::Printf(TEXT("Scalar parameter %s is not available on the parent chain."), *Name)); return false; }
		OutWrites.Add({ Info, Name, static_cast<float>(Value) });
	}
	return true;
}

bool ResolveMRVectorWrites(const TArray<TSharedPtr<FJsonValue>>* Items, const TArray<FMaterialParameterInfo>& Scalars, const TArray<FMaterialParameterInfo>& Vectors, const TArray<FMaterialParameterInfo>& Textures, TArray<FMRVectorWrite>& OutWrites, TSharedPtr<FJsonObject>& OutResult)
{
	if (!Items) return true;
	TSet<FName> Names;
	for (const TSharedPtr<FJsonValue>& Item : *Items)
	{
		TSharedPtr<FJsonObject> Object; FString Name;
		if (!ReadMRItem(Item, { TEXT("name"), TEXT("value") }, Object, OutResult) || !ReadMRParameterName(Object, Name, OutResult)) return false;
		const FName ParameterName(*Name);
		if (Names.Contains(ParameterName)) { OutResult = MakeMRError(TEXT("DUPLICATE_PARAMETER"), FString::Printf(TEXT("Vector parameter %s occurs more than once."), *Name)); return false; }
		Names.Add(ParameterName);
		const TSharedPtr<FJsonObject>* Color = nullptr;
		if (!Object->TryGetObjectField(TEXT("value"), Color) || !Color || !Color->IsValid() || !HasOnlyMRFields(*Color, { TEXT("r"), TEXT("g"), TEXT("b"), TEXT("a") }, OutResult)) return false;
		double R = 0.0, G = 0.0, B = 0.0, A = 1.0;
		if (!(*Color)->TryGetNumberField(TEXT("r"), R) || !(*Color)->TryGetNumberField(TEXT("g"), G) || !(*Color)->TryGetNumberField(TEXT("b"), B) || ((*Color)->HasField(TEXT("a")) && !(*Color)->TryGetNumberField(TEXT("a"), A)) || !FMath::IsFinite(R) || !FMath::IsFinite(G) || !FMath::IsFinite(B) || !FMath::IsFinite(A)) { OutResult = MakeMRError(TEXT("INVALID_ARGUMENT"), TEXT("Vector parameter value must provide finite r, g, b, and optional a.")); return false; }
		FMaterialParameterInfo Info;
		if (!FindMRParameterInfo(Vectors, Name, Info)) { OutResult = MakeMRError(ContainsMRParameter(Scalars, Name) || ContainsMRParameter(Textures, Name) ? TEXT("PARAMETER_TYPE_MISMATCH") : TEXT("PARAMETER_NOT_FOUND"), FString::Printf(TEXT("Vector parameter %s is not available on the parent chain."), *Name)); return false; }
		OutWrites.Add({ Info, Name, FLinearColor(static_cast<float>(R), static_cast<float>(G), static_cast<float>(B), static_cast<float>(A)) });
	}
	return true;
}

bool ResolveMRTextureWrites(const TArray<TSharedPtr<FJsonValue>>* Items, const TArray<FMaterialParameterInfo>& Scalars, const TArray<FMaterialParameterInfo>& Vectors, const TArray<FMaterialParameterInfo>& Textures, TArray<FMRTextureWrite>& OutWrites, TSharedPtr<FJsonObject>& OutResult)
{
	if (!Items) return true;
	TSet<FName> Names;
	for (const TSharedPtr<FJsonValue>& Item : *Items)
	{
		TSharedPtr<FJsonObject> Object; FString Name, TexturePath;
		if (!ReadMRItem(Item, { TEXT("name"), TEXT("texture_path") }, Object, OutResult) || !ReadMRParameterName(Object, Name, OutResult) || !ReadMRRequiredString(Object, TEXT("texture_path"), TexturePath, OutResult)) return false;
		const FName ParameterName(*Name);
		if (Names.Contains(ParameterName)) { OutResult = MakeMRError(TEXT("DUPLICATE_PARAMETER"), FString::Printf(TEXT("Texture parameter %s occurs more than once."), *Name)); return false; }
		Names.Add(ParameterName);
		FMaterialParameterInfo Info;
		if (!FindMRParameterInfo(Textures, Name, Info)) { OutResult = MakeMRError(ContainsMRParameter(Scalars, Name) || ContainsMRParameter(Vectors, Name) ? TEXT("PARAMETER_TYPE_MISMATCH") : TEXT("PARAMETER_NOT_FOUND"), FString::Printf(TEXT("Texture parameter %s is not available on the parent chain."), *Name)); return false; }
		UTexture* Texture = Cast<UTexture>(StaticLoadObject(UTexture::StaticClass(), nullptr, *TexturePath));
		if (!Texture) { OutResult = MakeMRError(TEXT("TEXTURE_NOT_FOUND"), FString::Printf(TEXT("texture_path does not resolve to UTexture: %s."), *TexturePath)); return false; }
		OutWrites.Add({ Info, Name, Texture });
	}
	return true;
}

bool ValidateMRSession(FVFXForgeLiveMaterialSessionStore& Store, const FString& SessionId, FVFXForgeLiveMaterialSession*& OutSession, TSharedPtr<FJsonObject>& OutResult)
{
	OutSession = Store.Find(SessionId);
	if (!OutSession) { OutResult = MakeMRError(TEXT("LIVE_SESSION_NOT_FOUND"), TEXT("live_session_id is unknown or already closed.")); return false; }
	AActor* Actor = OutSession->Actor.Get();
	UWorld* World = OutSession->World.Get();
	UPrimitiveComponent* Component = OutSession->Component.Get();
	UMaterialInstanceDynamic* Dynamic = OutSession->DynamicMaterial.Get();
	UMaterialInterface* Original = OutSession->OriginalMaterial.Get();
	UWorld* CurrentWorld = nullptr;
	TSharedPtr<FJsonObject> IgnoredWorldError;
	const bool bCurrentWorldMatches = World && ResolveMRWorld(OutSession->WorldContext, CurrentWorld, IgnoredWorldError) && CurrentWorld == World;
	if (!Actor || !World || !Component || !Dynamic || !Original || !bCurrentWorldMatches
		|| Actor->GetWorld() != World || Component->GetWorld() != World
		|| OutSession->MaterialSlotIndex < 0 || OutSession->MaterialSlotIndex >= Component->GetNumMaterials()
		|| Component->GetMaterial(OutSession->MaterialSlotIndex) != Dynamic)
	{
		FVFXForgeLiveMaterialSession Removed;
		Store.Remove(SessionId, Removed);
		OutResult = MakeMRError(TEXT("LIVE_TARGET_STALE"), TEXT("The live actor, component, material slot, or dynamic material is no longer valid; the session was cleaned up."));
		return false;
	}
	return true;
}

TArray<TSharedPtr<FJsonValue>> MRNames(const TArray<FMRScalarWrite>& Writes)
{
	TArray<TSharedPtr<FJsonValue>> Names; for (const FMRScalarWrite& Write : Writes) Names.Add(MakeShared<FJsonValueString>(Write.Name)); return Names;
}
TArray<TSharedPtr<FJsonValue>> MRNames(const TArray<FMRVectorWrite>& Writes)
{
	TArray<TSharedPtr<FJsonValue>> Names; for (const FMRVectorWrite& Write : Writes) Names.Add(MakeShared<FJsonValueString>(Write.Name)); return Names;
}
TArray<TSharedPtr<FJsonValue>> MRNames(const TArray<FMRTextureWrite>& Writes)
{
	TArray<TSharedPtr<FJsonValue>> Names; for (const FMRTextureWrite& Write : Writes) Names.Add(MakeShared<FJsonValueString>(Write.Name)); return Names;
}
}

bool FVFXForgeMaterialRuntimeOperations::InspectActorMaterialSlots(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	if (!EnsureMRGameThread(OutResult) || !HasOnlyMRFields(Input, { TEXT("actor_path"), TEXT("world_context") }, OutResult)) return false;
	AActor* Actor = nullptr; UWorld* World = nullptr; FString Context;
	if (!ResolveMRActorAndWorld(Input, Actor, World, Context, OutResult)) return false;
	TArray<UActorComponent*> AllComponents; Actor->GetComponents(AllComponents);
	TArray<UPrimitiveComponent*> Components;
	for (UActorComponent* Candidate : AllComponents) if (UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Candidate)) Components.Add(Primitive);
	Components.Sort([](const UPrimitiveComponent& Left, const UPrimitiveComponent& Right) { return Left.GetPathName() < Right.GetPathName(); });
	TArray<TSharedPtr<FJsonValue>> ComponentValues;
	for (UPrimitiveComponent* Component : Components)
	{
		TSharedRef<FJsonObject> ComponentObject = MakeShared<FJsonObject>();
		ComponentObject->SetStringField(TEXT("component_path"), Component->GetPathName());
		ComponentObject->SetStringField(TEXT("component_name"), Component->GetName());
		TArray<FName> SlotNames;
		if (const UMeshComponent* Mesh = Cast<UMeshComponent>(Component)) SlotNames = Mesh->GetMaterialSlotNames();
		TArray<TSharedPtr<FJsonValue>> Slots;
		for (int32 Index = 0; Index < Component->GetNumMaterials(); ++Index)
		{
			UMaterialInterface* Material = Component->GetMaterial(Index);
			TSharedRef<FJsonObject> Slot = MakeShared<FJsonObject>();
			Slot->SetNumberField(TEXT("material_slot_index"), Index);
			if (SlotNames.IsValidIndex(Index) && !SlotNames[Index].IsNone()) Slot->SetStringField(TEXT("slot_name"), SlotNames[Index].ToString());
			Slot->SetStringField(TEXT("material_path"), Material ? Material->GetPathName() : FString());
			Slot->SetStringField(TEXT("material_class"), Material ? Material->GetClass()->GetPathName() : FString());
			Slot->SetBoolField(TEXT("is_dynamic_instance"), Material && Material->IsA<UMaterialInstanceDynamic>());
			Slots.Add(MakeShared<FJsonValueObject>(Slot));
		}
		ComponentObject->SetArrayField(TEXT("material_slots"), Slots);
		ComponentValues.Add(MakeShared<FJsonValueObject>(ComponentObject));
	}
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("world_context"), Context);
	OutResult->SetStringField(TEXT("actor_path"), Actor->GetPathName());
	OutResult->SetStringField(TEXT("actor_class"), Actor->GetClass()->GetPathName());
	OutResult->SetArrayField(TEXT("primitive_components"), ComponentValues);
	return true;
}

bool FVFXForgeMaterialRuntimeOperations::BeginLiveMaterialSession(FVFXForgeLiveMaterialSessionStore& Store, const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	if (!EnsureMRGameThread(OutResult) || !HasOnlyMRFields(Input, { TEXT("actor_path"), TEXT("component_path"), TEXT("component_name"), TEXT("material_slot_index"), TEXT("world_context") }, OutResult)) return false;
	AActor* Actor = nullptr; UWorld* World = nullptr; FString Context;
	if (!ResolveMRActorAndWorld(Input, Actor, World, Context, OutResult)) return false;
	const bool bHasPath = Input->HasField(TEXT("component_path")); const bool bHasName = Input->HasField(TEXT("component_name"));
	if (bHasPath == bHasName) { OutResult = MakeMRError(TEXT("INVALID_ARGUMENT"), TEXT("Provide exactly one of component_path or component_name.")); return false; }
	FString ComponentRef;
	if (!ReadMRRequiredString(Input, bHasPath ? TEXT("component_path") : TEXT("component_name"), ComponentRef, OutResult)) return false;
	double SlotValue = 0.0;
	if (!Input->TryGetNumberField(TEXT("material_slot_index"), SlotValue) || SlotValue < 0.0 || SlotValue > static_cast<double>(MAX_int32) || FMath::FloorToDouble(SlotValue) != SlotValue) { OutResult = MakeMRError(TEXT("INVALID_ARGUMENT"), TEXT("material_slot_index must be a non-negative 32-bit integer.")); return false; }
	UPrimitiveComponent* Component = nullptr;
	if (!ResolveMRComponent(*Actor, bHasPath ? &ComponentRef : nullptr, bHasName ? &ComponentRef : nullptr, Component, OutResult)) return false;
	const int32 SlotIndex = static_cast<int32>(SlotValue);
	if (SlotIndex >= Component->GetNumMaterials()) { OutResult = MakeMRError(TEXT("MATERIAL_SLOT_OUT_OF_RANGE"), TEXT("material_slot_index is outside the component material slots.")); return false; }
	UMaterialInterface* Original = Component->GetMaterial(SlotIndex);
	if (!Original) { OutResult = MakeMRError(TEXT("ORIGINAL_MATERIAL_MISSING"), TEXT("The requested material slot has no material.")); return false; }
	FVFXForgeLiveMaterialSession Session;
	Session.Id = FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower);
	Session.TargetKey = FString::Printf(TEXT("%s|%d"), *Component->GetPathName(), SlotIndex);
	Session.WorldContext = Context; Session.MaterialSlotIndex = SlotIndex; Session.Actor = Actor; Session.World = World; Session.Component = Component; Session.OriginalMaterial = Original;
	const FString SessionId = Session.Id;
	FString StoreError;
	if (!Store.Add(MoveTemp(Session), StoreError)) { OutResult = MakeMRError(StoreError, StoreError == TEXT("LIVE_SESSION_LIMIT_REACHED") ? TEXT("The live material session limit has been reached.") : TEXT("A live material session already owns this component material slot.")); return false; }
	FVFXForgeLiveMaterialSession* Stored = Store.Find(SessionId);
	UMaterialInstanceDynamic* Dynamic = UMaterialInstanceDynamic::Create(Original, Component, MakeUniqueObjectName(Component, UMaterialInstanceDynamic::StaticClass(), TEXT("VFXForgeLiveMID")));
	if (!Dynamic) { FVFXForgeLiveMaterialSession Removed; Store.Remove(SessionId, Removed); OutResult = MakeMRError(TEXT("CREATE_FAILED"), TEXT("Could not create a transient Material Instance Dynamic.")); return false; }
	Dynamic->SetFlags(RF_Transient);
	const bool bDirtyBefore = Component->GetOutermost()->IsDirty();
	Component->SetMaterial(SlotIndex, Dynamic);
	Component->GetOutermost()->SetDirtyFlag(bDirtyBefore);
	Stored->DynamicMaterial = Dynamic;
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("live_session_id"), Stored->Id);
	OutResult->SetStringField(TEXT("actor_path"), Actor->GetPathName());
	OutResult->SetStringField(TEXT("component_path"), Component->GetPathName());
	OutResult->SetNumberField(TEXT("material_slot_index"), SlotIndex);
	OutResult->SetStringField(TEXT("original_material_path"), Original->GetPathName());
	OutResult->SetStringField(TEXT("dynamic_material_path"), Dynamic->GetPathName());
	OutResult->SetBoolField(TEXT("package_dirty_before"), bDirtyBefore);
	OutResult->SetBoolField(TEXT("package_dirty_after"), Component->GetOutermost()->IsDirty());
	return true;
}

bool FVFXForgeMaterialRuntimeOperations::SetLiveMaterialParameters(FVFXForgeLiveMaterialSessionStore& Store, const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	if (!EnsureMRGameThread(OutResult) || !HasOnlyMRFields(Input, { TEXT("live_session_id"), TEXT("scalar_parameters"), TEXT("vector_parameters"), TEXT("texture_parameters") }, OutResult)) return false;
	FString SessionId;
	if (!ReadMRRequiredString(Input, TEXT("live_session_id"), SessionId, OutResult)) return false;
	FVFXForgeLiveMaterialSession* Session = nullptr;
	if (!ValidateMRSession(Store, SessionId, Session, OutResult)) return false;
	const TArray<TSharedPtr<FJsonValue>>* Scalars = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Vectors = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Textures = nullptr;
	if (!ReadMROptionalArray(Input, TEXT("scalar_parameters"), Scalars, OutResult) || !ReadMROptionalArray(Input, TEXT("vector_parameters"), Vectors, OutResult) || !ReadMROptionalArray(Input, TEXT("texture_parameters"), Textures, OutResult)) return false;
	if ((!Scalars || Scalars->IsEmpty()) && (!Vectors || Vectors->IsEmpty()) && (!Textures || Textures->IsEmpty())) { OutResult = MakeMRError(TEXT("INVALID_ARGUMENT"), TEXT("Provide at least one scalar, vector, or texture parameter.")); return false; }
	UMaterialInstanceDynamic* Dynamic = Session->DynamicMaterial.Get();
	TArray<FMaterialParameterInfo> ScalarInfos, VectorInfos, TextureInfos;
	GatherMRParameterInfo(*Dynamic, ScalarInfos, VectorInfos, TextureInfos);
	TArray<FMRScalarWrite> ScalarWrites; TArray<FMRVectorWrite> VectorWrites; TArray<FMRTextureWrite> TextureWrites;
	if (!ResolveMRScalarWrites(Scalars, ScalarInfos, VectorInfos, TextureInfos, ScalarWrites, OutResult) || !ResolveMRVectorWrites(Vectors, ScalarInfos, VectorInfos, TextureInfos, VectorWrites, OutResult) || !ResolveMRTextureWrites(Textures, ScalarInfos, VectorInfos, TextureInfos, TextureWrites, OutResult)) return false;
	UPackage* Package = Session->Component->GetOutermost(); const bool bDirtyBefore = Package->IsDirty();
	for (const FMRScalarWrite& Write : ScalarWrites) Dynamic->SetScalarParameterValueByInfo(Write.Info, Write.Value);
	for (const FMRVectorWrite& Write : VectorWrites) Dynamic->SetVectorParameterValueByInfo(Write.Info, Write.Value);
	for (const FMRTextureWrite& Write : TextureWrites) Dynamic->SetTextureParameterValueByInfo(Write.Info, Write.Value);
	Package->SetDirtyFlag(bDirtyBefore);
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("live_session_id"), SessionId);
	OutResult->SetStringField(TEXT("update_mode"), TEXT("runtime_dynamic_instance"));
	OutResult->SetStringField(TEXT("apply_status"), TEXT("setters_applied_on_game_thread"));
	OutResult->SetNumberField(TEXT("scalar_changed_count"), ScalarWrites.Num()); OutResult->SetNumberField(TEXT("vector_changed_count"), VectorWrites.Num()); OutResult->SetNumberField(TEXT("texture_changed_count"), TextureWrites.Num());
	OutResult->SetArrayField(TEXT("scalar_changed_names"), MRNames(ScalarWrites)); OutResult->SetArrayField(TEXT("vector_changed_names"), MRNames(VectorWrites)); OutResult->SetArrayField(TEXT("texture_changed_names"), MRNames(TextureWrites));
	OutResult->SetBoolField(TEXT("package_dirty_before"), bDirtyBefore); OutResult->SetBoolField(TEXT("package_dirty_after"), Package->IsDirty());
	return true;
}

bool FVFXForgeMaterialRuntimeOperations::EndLiveMaterialSession(FVFXForgeLiveMaterialSessionStore& Store, const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	if (!EnsureMRGameThread(OutResult) || !HasOnlyMRFields(Input, { TEXT("live_session_id"), TEXT("restore_original") }, OutResult)) return false;
	FString SessionId; bool bRestore = false;
	if (!ReadMRRequiredString(Input, TEXT("live_session_id"), SessionId, OutResult) || !ReadMRRequiredBool(Input, TEXT("restore_original"), bRestore, OutResult)) return false;
	FVFXForgeLiveMaterialSession* ActiveSession = nullptr;
	if (!ValidateMRSession(Store, SessionId, ActiveSession, OutResult)) return false;
	FVFXForgeLiveMaterialSession Removed;
	if (!Store.Remove(SessionId, Removed)) { OutResult = MakeMRError(TEXT("LIVE_SESSION_NOT_FOUND"), TEXT("live_session_id is unknown or already closed.")); return false; }
	UPrimitiveComponent* Component = Removed.Component.Get(); UMaterialInterface* Original = Removed.OriginalMaterial.Get();
	if (!Component || !Removed.Actor.IsValid() || !Original || Removed.MaterialSlotIndex < 0 || Removed.MaterialSlotIndex >= Component->GetNumMaterials()) { OutResult = MakeMRError(TEXT("LIVE_TARGET_STALE"), TEXT("The live target is stale; its session was cleaned up.")); return false; }
	const bool bDirtyBefore = Component->GetOutermost()->IsDirty();
	if (bRestore) { Component->SetMaterial(Removed.MaterialSlotIndex, Original); Component->GetOutermost()->SetDirtyFlag(bDirtyBefore); }
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true); OutResult->SetStringField(TEXT("live_session_id"), SessionId); OutResult->SetBoolField(TEXT("restored_original"), bRestore);
	OutResult->SetStringField(TEXT("current_material_path"), Component->GetMaterial(Removed.MaterialSlotIndex) ? Component->GetMaterial(Removed.MaterialSlotIndex)->GetPathName() : FString());
	OutResult->SetBoolField(TEXT("package_dirty_before"), bDirtyBefore); OutResult->SetBoolField(TEXT("package_dirty_after"), Component->GetOutermost()->IsDirty());
	return true;
}
