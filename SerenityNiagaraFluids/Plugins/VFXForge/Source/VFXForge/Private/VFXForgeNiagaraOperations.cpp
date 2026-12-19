#include "VFXForgeNiagaraOperations.h"

#include "Dom/JsonValue.h"
#include "Editor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "NiagaraActor.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraParameterCollection.h"
#include "NiagaraTypes.h"
#include "NiagaraUserRedirectionParameterStore.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

// ---------------------------------------------------------------------------
// Internal helpers
// ---------------------------------------------------------------------------

TSharedRef<FJsonObject> FVFXForgeNiagaraOperations::MakeError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> R = MakeShared<FJsonObject>();
	R->SetBoolField(TEXT("success"), false);
	R->SetStringField(TEXT("error_code"), Code);
	R->SetStringField(TEXT("error_message"), Message);
	return R;
}

UWorld* FVFXForgeNiagaraOperations::GetEditorWorld(TSharedPtr<FJsonObject>& OutError)
{
	if (!GEditor) { OutError = MakeError(TEXT("NO_EDITOR"), TEXT("GEditor is not available.")); return nullptr; }
	UWorld* World = GEditor->GetEditorWorldContext().World();
	if (!World) { OutError = MakeError(TEXT("NO_WORLD"), TEXT("No editor world is currently active.")); }
	return World;
}

static ANiagaraActor* FindNiagaraActorByLabel(UWorld* World, const FString& Label)
{
	for (TActorIterator<ANiagaraActor> It(World); It; ++It)
	{
		if (It->GetActorLabel().Equals(Label, ESearchCase::IgnoreCase))
		{
			return *It;
		}
	}
	return nullptr;
}

// ---------------------------------------------------------------------------
// spawn_niagara_system
// ---------------------------------------------------------------------------

bool FVFXForgeNiagaraOperations::SpawnNiagaraSystem(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	TSharedPtr<FJsonObject> Err;
	UWorld* World = GetEditorWorld(Err);
	if (!World) { OutResult = Err; return false; }

	FString AssetPath;
	if (!Input.IsValid() || !Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty())
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("asset_path must be a non-empty /Game/ path to a UNiagaraSystem."));
		return false;
	}

	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *AssetPath);
	if (!System)
	{
		OutResult = MakeError(TEXT("ASSET_NOT_FOUND"), FString::Printf(TEXT("Could not load UNiagaraSystem at: %s"), *AssetPath));
		return false;
	}

	FVector Location = FVector::ZeroVector;
	const TSharedPtr<FJsonObject>* LocObj = nullptr;
	if (Input->TryGetObjectField(TEXT("location"), LocObj) && LocObj)
	{
		(*LocObj)->TryGetNumberField(TEXT("x"), Location.X);
		(*LocObj)->TryGetNumberField(TEXT("y"), Location.Y);
		(*LocObj)->TryGetNumberField(TEXT("z"), Location.Z);
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ANiagaraActor* Actor = World->SpawnActor<ANiagaraActor>(ANiagaraActor::StaticClass(), Location, FRotator::ZeroRotator, Params);
	if (!Actor)
	{
		OutResult = MakeError(TEXT("SPAWN_FAILED"), TEXT("Failed to spawn ANiagaraActor."));
		return false;
	}

	Actor->GetNiagaraComponent()->SetAsset(System);
	Actor->GetNiagaraComponent()->Activate(true);

	FString Label;
	if (Input->TryGetStringField(TEXT("label"), Label) && !Label.IsEmpty())
	{
		Actor->SetActorLabel(Label);
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("label"), Actor->GetActorLabel());
	OutResult->SetStringField(TEXT("asset_path"), AssetPath);
	return true;
}

// ---------------------------------------------------------------------------
// set_niagara_parameter
// ---------------------------------------------------------------------------

bool FVFXForgeNiagaraOperations::SetNiagaraParameter(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	TSharedPtr<FJsonObject> Err;
	UWorld* World = GetEditorWorld(Err);
	if (!World) { OutResult = Err; return false; }

	FString ActorLabel, ParamName, ParamType;
	if (!Input.IsValid()
		|| !Input->TryGetStringField(TEXT("label"), ActorLabel) || ActorLabel.IsEmpty()
		|| !Input->TryGetStringField(TEXT("param_name"), ParamName) || ParamName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("param_type"), ParamType) || ParamType.IsEmpty())
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("label, param_name, and param_type are required."));
		return false;
	}

	ANiagaraActor* Actor = FindNiagaraActorByLabel(World, ActorLabel);
	if (!Actor)
	{
		OutResult = MakeError(TEXT("ACTOR_NOT_FOUND"), FString::Printf(TEXT("No NiagaraActor with label '%s'."), *ActorLabel));
		return false;
	}

	UNiagaraComponent* Comp = Actor->GetNiagaraComponent();
	if (!Comp)
	{
		OutResult = MakeError(TEXT("COMPONENT_NOT_FOUND"), TEXT("The NiagaraActor has no NiagaraComponent."));
		return false;
	}
	FName PName(*ParamName);
	ParamType = ParamType.ToLower();

	if (ParamType == TEXT("float"))
	{
		double Val = 0.0;
		if (!Input->TryGetNumberField(TEXT("value"), Val) || !FMath::IsFinite(Val))
		{
			OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("value must be a finite number for float parameters."));
			return false;
		}
		bool bIsValid = false;
		(void)Comp->GetVariableFloat(PName, bIsValid);
		if (!bIsValid)
		{
			OutResult = MakeError(TEXT("PARAMETER_NOT_FOUND"), FString::Printf(TEXT("No float Niagara user parameter named '%s'."), *ParamName));
			return false;
		}
		Comp->SetVariableFloat(PName, static_cast<float>(Val));
	}
	else if (ParamType == TEXT("int") || ParamType == TEXT("integer"))
	{
		double Val = 0.0;
		if (!Input->TryGetNumberField(TEXT("value"), Val) || !FMath::IsFinite(Val) || FMath::FloorToDouble(Val) != Val || Val < static_cast<double>(MIN_int32) || Val > static_cast<double>(MAX_int32))
		{
			OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("value must be a finite 32-bit integer for int parameters."));
			return false;
		}
		bool bIsValid = false;
		(void)Comp->GetVariableInt(PName, bIsValid);
		if (!bIsValid)
		{
			OutResult = MakeError(TEXT("PARAMETER_NOT_FOUND"), FString::Printf(TEXT("No int Niagara user parameter named '%s'."), *ParamName));
			return false;
		}
		Comp->SetVariableInt(PName, static_cast<int32>(Val));
	}
	else if (ParamType == TEXT("bool") || ParamType == TEXT("boolean"))
	{
		bool Val = false;
		if (!Input->TryGetBoolField(TEXT("value"), Val))
		{
			OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("value must be a boolean for bool parameters."));
			return false;
		}
		bool bIsValid = false;
		(void)Comp->GetVariableBool(PName, bIsValid);
		if (!bIsValid)
		{
			OutResult = MakeError(TEXT("PARAMETER_NOT_FOUND"), FString::Printf(TEXT("No bool Niagara user parameter named '%s'."), *ParamName));
			return false;
		}
		Comp->SetVariableBool(PName, Val);
	}
	else if (ParamType == TEXT("vec3") || ParamType == TEXT("vector"))
	{
		const TSharedPtr<FJsonObject>* VObj = nullptr;
		double X = 0.0, Y = 0.0, Z = 0.0;
		if (!Input->TryGetObjectField(TEXT("value"), VObj) || !VObj || !VObj->IsValid()
			|| !(*VObj)->TryGetNumberField(TEXT("x"), X)
			|| !(*VObj)->TryGetNumberField(TEXT("y"), Y)
			|| !(*VObj)->TryGetNumberField(TEXT("z"), Z)
			|| !FMath::IsFinite(X) || !FMath::IsFinite(Y) || !FMath::IsFinite(Z))
		{
			OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("value must provide finite x, y, and z numbers for vec3 parameters."));
			return false;
		}
		bool bIsValid = false;
		(void)Comp->GetVariableVec3(PName, bIsValid);
		if (!bIsValid)
		{
			OutResult = MakeError(TEXT("PARAMETER_NOT_FOUND"), FString::Printf(TEXT("No vec3 Niagara user parameter named '%s'."), *ParamName));
			return false;
		}
		Comp->SetVariableVec3(PName, FVector(static_cast<float>(X), static_cast<float>(Y), static_cast<float>(Z)));
	}
	else if (ParamType == TEXT("color") || ParamType == TEXT("linearcolor"))
	{
		const TSharedPtr<FJsonObject>* VObj = nullptr;
		double R = 1.0, G = 1.0, B = 1.0, A = 1.0;
		if (!Input->TryGetObjectField(TEXT("value"), VObj) || !VObj || !VObj->IsValid()
			|| !(*VObj)->TryGetNumberField(TEXT("r"), R)
			|| !(*VObj)->TryGetNumberField(TEXT("g"), G)
			|| !(*VObj)->TryGetNumberField(TEXT("b"), B)
			|| ((*VObj)->HasField(TEXT("a")) && !(*VObj)->TryGetNumberField(TEXT("a"), A))
			|| !FMath::IsFinite(R) || !FMath::IsFinite(G) || !FMath::IsFinite(B) || !FMath::IsFinite(A))
		{
			OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("value must provide finite r, g, b, and optional a numbers for color parameters."));
			return false;
		}
		bool bIsValid = false;
		(void)Comp->GetVariableColor(PName, bIsValid);
		if (!bIsValid)
		{
			OutResult = MakeError(TEXT("PARAMETER_NOT_FOUND"), FString::Printf(TEXT("No color Niagara user parameter named '%s'."), *ParamName));
			return false;
		}
		Comp->SetVariableLinearColor(PName, FLinearColor(static_cast<float>(R), static_cast<float>(G), static_cast<float>(B), static_cast<float>(A)));
	}
	else
	{
		OutResult = MakeError(TEXT("UNKNOWN_TYPE"), FString::Printf(TEXT("Unknown param_type: %s. Use float, int, bool, vec3, or color."), *ParamType));
		return false;
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("param_name"), ParamName);
	OutResult->SetStringField(TEXT("param_type"), ParamType);
	return true;
}

// ---------------------------------------------------------------------------
// clear_niagara_parameter_override
// ---------------------------------------------------------------------------

bool FVFXForgeNiagaraOperations::ClearComponentFloatOverride(
	UNiagaraComponent* Component,
	FName ParamName,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = MakeError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara component override operations must execute on the game thread."));
		return false;
	}

	if (!Component)
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("Component is null."));
		return false;
	}

	if (Component->IsTemplate())
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("Cannot operate on a template or CDO component."));
		return false;
	}

	UNiagaraSystem* System = Component->GetAsset();
	if (!System)
	{
		OutResult = MakeError(TEXT("ASSET_NOT_FOUND"), TEXT("Component has no NiagaraSystem asset assigned."));
		return false;
	}

	FString RawParamStr = ParamName.ToString();
	if (ParamName.IsNone() || RawParamStr.IsEmpty())
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("param_name must not be empty."));
		return false;
	}

	if (!RawParamStr.StartsWith(TEXT("User.")))
	{
		RawParamStr = TEXT("User.") + RawParamStr;
	}
	const FName QualifiedName(*RawParamStr);
	const FNiagaraVariable UserVar(FNiagaraTypeDefinition::GetFloatDef(), QualifiedName);

	const FNiagaraUserRedirectionParameterStore& ExposedStore = System->GetExposedParameters();
	TArray<FNiagaraVariable> ExposedVars;
	ExposedStore.GetUserParameters(ExposedVars);

	bool bFound = false;
	bool bTypeMismatch = false;
	FString ActualTypeName;
	for (FNiagaraVariable Candidate : ExposedVars)
	{
		FNiagaraUserRedirectionParameterStore::MakeUserVariable(Candidate);
		if (Candidate.GetName() == QualifiedName)
		{
			if (Candidate.GetType() == FNiagaraTypeDefinition::GetFloatDef())
			{
				bFound = true;
			}
			else
			{
				bTypeMismatch = true;
				ActualTypeName = Candidate.GetType().GetName();
			}
			break;
		}
	}

	if (bTypeMismatch)
	{
		OutResult = MakeError(
			TEXT("PARAMETER_TYPE_MISMATCH"),
			FString::Printf(TEXT("User parameter '%s' exists on system but is of type '%s', not float."), *RawParamStr, *ActualTypeName));
		return false;
	}

	if (!bFound)
	{
		OutResult = MakeError(
			TEXT("PARAMETER_NOT_FOUND"),
			FString::Printf(TEXT("No float user parameter named '%s' exposed on system."), *RawParamStr));
		return false;
	}

	bool bCompValValid = false;
	const float CompVal = Component->GetVariableFloat(QualifiedName, bCompValValid);
	if (!bCompValValid || !FMath::IsFinite(CompVal))
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("Component float value is missing or not finite."));
		return false;
	}

	const uint8* DefData = ExposedStore.GetParameterData(UserVar);
	if (!DefData)
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("Asset parameter default data is missing."));
		return false;
	}
	float AssetDefVal = 0.0f;
	FMemory::Memcpy(&AssetDefVal, DefData, sizeof(float));
	if (!FMath::IsFinite(AssetDefVal))
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("Asset parameter default is not finite."));
		return false;
	}

	// Idempotent no-op when component has no explicit override: no transaction, no Modify, no reset
	if (!Component->HasParameterOverride(UserVar))
	{
		OutResult = MakeShared<FJsonObject>();
		OutResult->SetBoolField(TEXT("success"), true);
		OutResult->SetBoolField(TEXT("had_override"), false);
		OutResult->SetBoolField(TEXT("cleared"), false);
		OutResult->SetBoolField(TEXT("was_active"), Component->IsActive());
		OutResult->SetBoolField(TEXT("reactivated"), false);
		OutResult->SetNumberField(TEXT("effective_value"), static_cast<double>(CompVal));
		OutResult->SetStringField(TEXT("param_name"), RawParamStr);
		return true;
	}

	const bool bWasActive = Component->IsActive();
	const bool bWasPaused = Component->IsPaused();

	FScopedTransaction Transaction(FText::FromString(TEXT("Clear Niagara Parameter Override")));
	Component->Modify();

	Component->RemoveParameterOverride(UserVar);

	bool bReactivated = false;
	if (bWasActive)
	{
		Component->Activate(true);
		if (bWasPaused)
		{
			Component->SetPaused(true);
		}
		bReactivated = Component->IsActive();
	}

	bool bEffectiveValid = false;
	const float EffectiveVal = Component->GetVariableFloat(QualifiedName, bEffectiveValid);
	const bool bCleared = !Component->HasParameterOverride(UserVar);
	const bool bVerified = bCleared && bEffectiveValid && FMath::IsFinite(EffectiveVal)
		&& FMath::IsNearlyEqual(EffectiveVal, AssetDefVal)
		&& (!bWasActive || bReactivated) && Component->IsPaused() == bWasPaused;

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), bVerified);
	OutResult->SetBoolField(TEXT("had_override"), true);
	OutResult->SetBoolField(TEXT("cleared"), bCleared);
	OutResult->SetBoolField(TEXT("was_active"), bWasActive);
	OutResult->SetBoolField(TEXT("reactivated"), bReactivated);
	if (bEffectiveValid && FMath::IsFinite(EffectiveVal))
	{
		OutResult->SetNumberField(TEXT("effective_value"), static_cast<double>(EffectiveVal));
	}
	OutResult->SetStringField(TEXT("param_name"), RawParamStr);
	if (!bVerified)
	{
		OutResult->SetStringField(TEXT("error_code"), TEXT("POSTCONDITION_FAILED"));
		OutResult->SetStringField(TEXT("error_message"), TEXT("Override removal was attempted, but component fallback or lifecycle readback failed. Inspect the returned state before retrying."));
	}
	return bVerified;
}

bool FVFXForgeNiagaraOperations::ClearNiagaraParameterOverride(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = MakeError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara actor operations must execute on the game thread."));
		return false;
	}
	FString ActorLabel, ParamName, ParamType;
	if (!Input.IsValid()
		|| !Input->TryGetStringField(TEXT("label"), ActorLabel) || ActorLabel.IsEmpty()
		|| !Input->TryGetStringField(TEXT("param_name"), ParamName) || ParamName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("param_type"), ParamType) || ParamType.IsEmpty())
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("label, param_name, and param_type are required."));
		return false;
	}

	if (!ParamType.Equals(TEXT("float"), ESearchCase::IgnoreCase))
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("param_type must be 'float', got '%s'."), *ParamType));
		return false;
	}

	TSharedPtr<FJsonObject> Err;
	UWorld* World = GetEditorWorld(Err);
	if (!World) { OutResult = Err; return false; }

	int32 MatchCount = 0;
	ANiagaraActor* TargetActor = nullptr;
	for (TActorIterator<ANiagaraActor> It(World); It; ++It)
	{
		if (It->GetActorLabel().Equals(ActorLabel, ESearchCase::IgnoreCase))
		{
			MatchCount++;
			TargetActor = *It;
		}
	}

	if (MatchCount == 0)
	{
		OutResult = MakeError(TEXT("ACTOR_NOT_FOUND"), FString::Printf(TEXT("No NiagaraActor with label '%s'."), *ActorLabel));
		return false;
	}

	if (MatchCount > 1)
	{
		OutResult = MakeError(TEXT("AMBIGUOUS_ACTOR_LABEL"), FString::Printf(TEXT("Multiple (%d) NiagaraActors found with label '%s'."), MatchCount, *ActorLabel));
		return false;
	}

	UNiagaraComponent* Comp = TargetActor->GetNiagaraComponent();
	if (!Comp)
	{
		OutResult = MakeError(TEXT("COMPONENT_NOT_FOUND"), TEXT("The NiagaraActor has no NiagaraComponent."));
		return false;
	}

	if (!ClearComponentFloatOverride(Comp, FName(*ParamName), OutResult))
	{
		return false;
	}

	OutResult->SetStringField(TEXT("label"), TargetActor->GetActorLabel());

	bool bCleared = false;
	if (OutResult->TryGetBoolField(TEXT("cleared"), bCleared) && bCleared)
	{
		if (UPackage* LevelPkg = TargetActor->GetOutermost())
		{
			LevelPkg->SetDirtyFlag(true);
		}
	}

	return true;
}

// ---------------------------------------------------------------------------
// get_niagara_parameter
// ---------------------------------------------------------------------------

bool FVFXForgeNiagaraOperations::GetNiagaraParameter(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	TSharedPtr<FJsonObject> Err;
	UWorld* World = GetEditorWorld(Err);
	if (!World) { OutResult = Err; return false; }

	FString ActorLabel, ParamName, ParamType;
	if (!Input.IsValid()
		|| !Input->TryGetStringField(TEXT("label"), ActorLabel) || ActorLabel.IsEmpty()
		|| !Input->TryGetStringField(TEXT("param_name"), ParamName) || ParamName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("param_type"), ParamType) || ParamType.IsEmpty())
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("label, param_name, and param_type are required."));
		return false;
	}

	ANiagaraActor* Actor = FindNiagaraActorByLabel(World, ActorLabel);
	if (!Actor)
	{
		OutResult = MakeError(TEXT("ACTOR_NOT_FOUND"), FString::Printf(TEXT("No NiagaraActor with label '%s'."), *ActorLabel));
		return false;
	}

	UNiagaraComponent* Comp = Actor->GetNiagaraComponent();
	if (!Comp)
	{
		OutResult = MakeError(TEXT("COMPONENT_NOT_FOUND"), TEXT("The NiagaraActor has no NiagaraComponent."));
		return false;
	}

	ParamType = ParamType.ToLower();
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), true);
	Result->SetStringField(TEXT("label"), ActorLabel);
	Result->SetStringField(TEXT("param_name"), ParamName);
	Result->SetStringField(TEXT("param_type"), ParamType);

	bool bIsValid = false;
	if (ParamType == TEXT("float"))
	{
		const float Value = Comp->GetVariableFloat(FName(*ParamName), bIsValid);
		if (bIsValid) Result->SetNumberField(TEXT("value"), Value);
	}
	else if (ParamType == TEXT("int") || ParamType == TEXT("integer"))
	{
		const int32 Value = Comp->GetVariableInt(FName(*ParamName), bIsValid);
		if (bIsValid) Result->SetNumberField(TEXT("value"), Value);
	}
	else if (ParamType == TEXT("bool") || ParamType == TEXT("boolean"))
	{
		const bool Value = Comp->GetVariableBool(FName(*ParamName), bIsValid);
		if (bIsValid) Result->SetBoolField(TEXT("value"), Value);
	}
	else if (ParamType == TEXT("vec3") || ParamType == TEXT("vector"))
	{
		const FVector Value = Comp->GetVariableVec3(FName(*ParamName), bIsValid);
		if (bIsValid)
		{
			TSharedRef<FJsonObject> ValueObject = MakeShared<FJsonObject>();
			ValueObject->SetNumberField(TEXT("x"), Value.X);
			ValueObject->SetNumberField(TEXT("y"), Value.Y);
			ValueObject->SetNumberField(TEXT("z"), Value.Z);
			Result->SetObjectField(TEXT("value"), ValueObject);
		}
	}
	else if (ParamType == TEXT("color") || ParamType == TEXT("linearcolor"))
	{
		const FLinearColor Value = Comp->GetVariableColor(FName(*ParamName), bIsValid);
		if (bIsValid)
		{
			TSharedRef<FJsonObject> ValueObject = MakeShared<FJsonObject>();
			ValueObject->SetNumberField(TEXT("r"), Value.R);
			ValueObject->SetNumberField(TEXT("g"), Value.G);
			ValueObject->SetNumberField(TEXT("b"), Value.B);
			ValueObject->SetNumberField(TEXT("a"), Value.A);
			Result->SetObjectField(TEXT("value"), ValueObject);
		}
	}
	else
	{
		OutResult = MakeError(TEXT("UNKNOWN_TYPE"), FString::Printf(TEXT("Unknown param_type: %s. Use float, int, bool, vec3, or color."), *ParamType));
		return false;
	}

	if (!bIsValid)
	{
		OutResult = MakeError(TEXT("PARAMETER_NOT_FOUND"), FString::Printf(TEXT("No %s Niagara user parameter named '%s'."), *ParamType, *ParamName));
		return false;
	}

	OutResult = Result;
	return true;
}

// ---------------------------------------------------------------------------
// activate_system
// ---------------------------------------------------------------------------

bool FVFXForgeNiagaraOperations::ActivateSystem(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	TSharedPtr<FJsonObject> Err;
	UWorld* World = GetEditorWorld(Err);
	if (!World) { OutResult = Err; return false; }

	FString ActorLabel;
	bool bActivate = true;
	if (!Input.IsValid() || !Input->TryGetStringField(TEXT("label"), ActorLabel) || ActorLabel.IsEmpty())
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("label is required."));
		return false;
	}
	Input->TryGetBoolField(TEXT("activate"), bActivate);

	ANiagaraActor* Actor = FindNiagaraActorByLabel(World, ActorLabel);
	if (!Actor)
	{
		OutResult = MakeError(TEXT("ACTOR_NOT_FOUND"), FString::Printf(TEXT("No NiagaraActor with label '%s'."), *ActorLabel));
		return false;
	}

	UNiagaraComponent* Comp = Actor->GetNiagaraComponent();
	if (bActivate)
		Comp->Activate(false);
	else
		Comp->Deactivate();

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("label"), ActorLabel);
	OutResult->SetBoolField(TEXT("active"), bActivate);
	return true;
}

// ---------------------------------------------------------------------------
// list_user_parameters
// ---------------------------------------------------------------------------

bool FVFXForgeNiagaraOperations::ListUserParameters(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	FString AssetPath;
	if (!Input.IsValid() || !Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty())
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("asset_path is required."));
		return false;
	}

	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *AssetPath);
	if (!System)
	{
		OutResult = MakeError(TEXT("ASSET_NOT_FOUND"), FString::Printf(TEXT("Could not load UNiagaraSystem: %s"), *AssetPath));
		return false;
	}

	TArray<TSharedPtr<FJsonValue>> ParamList;
	const FNiagaraUserRedirectionParameterStore& Store = System->GetExposedParameters();
	for (const FNiagaraVariableBase& Var : Store.ReadParameterVariables())
	{
		TSharedRef<FJsonObject> P = MakeShared<FJsonObject>();
		P->SetStringField(TEXT("name"), Var.GetName().ToString());
		P->SetStringField(TEXT("type"), Var.GetType().GetName());
		ParamList.Add(MakeShared<FJsonValueObject>(P));
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetNumberField(TEXT("count"), ParamList.Num());
	OutResult->SetArrayField(TEXT("parameters"), ParamList);
	return true;
}

// ---------------------------------------------------------------------------
// restart_system
// ---------------------------------------------------------------------------

bool FVFXForgeNiagaraOperations::RestartSystem(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	TSharedPtr<FJsonObject> Err;
	UWorld* World = GetEditorWorld(Err);
	if (!World) { OutResult = Err; return false; }

	FString ActorLabel;
	if (!Input.IsValid() || !Input->TryGetStringField(TEXT("label"), ActorLabel) || ActorLabel.IsEmpty())
	{
		OutResult = MakeError(TEXT("INVALID_ARGUMENT"), TEXT("label is required."));
		return false;
	}

	ANiagaraActor* Actor = FindNiagaraActorByLabel(World, ActorLabel);
	if (!Actor)
	{
		OutResult = MakeError(TEXT("ACTOR_NOT_FOUND"), FString::Printf(TEXT("No NiagaraActor with label '%s'."), *ActorLabel));
		return false;
	}

	Actor->GetNiagaraComponent()->ResetSystem();

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("label"), ActorLabel);
	return true;
}
