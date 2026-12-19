#include "VFXForgeNiagaraUserParameterOperations.h"

#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "NiagaraCommon.h"
#include "NiagaraComponent.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraScript.h"
#include "NiagaraSystem.h"
#include "NiagaraTypes.h"
#include "NiagaraUserRedirectionParameterStore.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"

#define LOCTEXT_NAMESPACE "VFXForgeNiagaraUserParameter"

#if ENGINE_MAJOR_VERSION == 5 && (ENGINE_MINOR_VERSION >= 7 && ENGINE_MINOR_VERSION <= 9)
/**
 * UE 5.8.3 & UE 5.9.0-61469031 Header Audit (Engine/Plugins/FX/Niagara/Source/Niagara/Public/NiagaraUserRedirectionParameterStore.h):
 *   - Line 24: `void RecreateRedirections();` is public WITHOUT `NIAGARA_API` on 5.7, 5.8.3, and 5.9.0-61469031
 *     (also `AddParameter` line 75 and `RemoveParameter` line 76 lack `NIAGARA_API` on the derived struct, though
 *     `FNiagaraParameterStore` exports their virtual declarations with `NIAGARA_API` at NiagaraParameterStore.h:318,334,371).
 *   - Lines 96-100: `TMap<FNiagaraVariable, FNiagaraVariable> UserParameterRedirects;` is `private` (so free-function
 *     helpers cannot touch it directly), and `FNiagaraParameterStore::PostGenericEditChange()` (NiagaraParameterStore.h:680-691)
 *     only marks dirty flags + broadcasts `OnChangedDelegate` without rebuilding `UserParameterRedirects`.
 *   - Scoped strictly to UE 5.7..5.9 (confirmed missing `NIAGARA_API` on UE 5.9.0-61469031); re-check header on UE 5.10+.
 */
void FNiagaraUserRedirectionParameterStore::RecreateRedirections()
{
	UserParameterRedirects.Reset();
	for (const FNiagaraVariableWithOffset& Stored : ReadParameterVariables())
	{
		const FString QualifiedName = Stored.GetName().ToString();
		if (!QualifiedName.StartsWith(TEXT("User."), ESearchCase::CaseSensitive)
			|| QualifiedName.Len() <= 5)
		{
			continue;
		}

		FNiagaraVariable Qualified(Stored.GetType(), Stored.GetName());
		FNiagaraVariable Friendly(Stored.GetType(), FName(*QualifiedName.RightChop(5)));
		UserParameterRedirects.Add(Friendly, Qualified);
	}
}
#endif

namespace
{
TSharedRef<FJsonObject> UPError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> E = MakeShared<FJsonObject>();
	E->SetBoolField(TEXT("success"), false);
	E->SetStringField(TEXT("error_code"), Code);
	E->SetStringField(TEXT("error_message"), Message);
	return E;
}

/** Plain scalar/vector types supported by both add and default-value operations. */
const FNiagaraTypeDefinition* ResolveTypeDef(const FString& LowerType)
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

/**
 * The param_type name for a stored parameter, or empty when the reader cannot decode that type.
 *
 * The inverse of ResolveTypeDef, and deliberately the same supported types: a name returned here is one the
 * caller can hand straight back to set_niagara_user_parameter_default.
 */
FString TypeDefToParamType(const FNiagaraTypeDefinition& TypeDef)
{
	for (const FString& Candidate : FVFXForgeNiagaraUserParameterOperations::GetSupportedParameterTypes())
	{
		const FNiagaraTypeDefinition* Resolved = ResolveTypeDef(Candidate);
		if (Resolved && *Resolved == TypeDef)
		{
			return Candidate;
		}
	}
	return FString();
}

/** Reads a finite double from a named field, so NaN/Inf never reach the parameter store. */
bool ReadFiniteNumber(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field, double& OutValue)
{
	return Obj.IsValid()
		&& Obj->TryGetNumberField(Field, OutValue)
		&& FMath::IsFinite(OutValue);
}

/** Rejects overflow before narrowing a JSON double to a float-backed parameter component. */
bool ReadFiniteFloatNumber(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field, double& OutValue)
{
	return ReadFiniteNumber(Obj, Field, OutValue)
		&& FMath::Abs(OutValue) <= static_cast<double>(TNumericLimits<float>::Max());
}

/**
 * Converts the JSON `value` into the exact byte layout the parameter store holds for this type.
 *
 * Bools go through FNiagaraBool rather than a raw byte because the Niagara VM encodes true as
 * INDEX_NONE, not 1; writing a naive 1 would produce a value that fails FNiagaraBool::IsValid.
 */
bool BuildValueBytes(
	const TSharedPtr<FJsonObject>& Input,
	const FString& LowerType,
	TArray<uint8>& OutBytes,
	FString& OutError)
{
	if (LowerType == TEXT("float"))
	{
		double Val = 0.0;
		if (!ReadFiniteFloatNumber(Input, TEXT("value"), Val))
		{
			OutError = TEXT("value must be finite and within float32 range for float parameters.");
			return false;
		}
		const float Typed = static_cast<float>(Val);
		OutBytes.Append(reinterpret_cast<const uint8*>(&Typed), sizeof(Typed));
		return true;
	}
	if (LowerType == TEXT("int"))
	{
		double Val = 0.0;
		if (!ReadFiniteNumber(Input, TEXT("value"), Val)
			|| FMath::FloorToDouble(Val) != Val
			|| Val < static_cast<double>(MIN_int32)
			|| Val > static_cast<double>(MAX_int32))
		{
			OutError = TEXT("value must be a whole number within int32 range for int parameters.");
			return false;
		}
		const int32 Typed = static_cast<int32>(Val);
		OutBytes.Append(reinterpret_cast<const uint8*>(&Typed), sizeof(Typed));
		return true;
	}
	if (LowerType == TEXT("bool"))
	{
		bool bVal = false;
		if (!Input.IsValid() || !Input->TryGetBoolField(TEXT("value"), bVal))
		{
			OutError = TEXT("value must be a boolean for bool parameters.");
			return false;
		}
		FNiagaraBool Typed;
		Typed.SetValue(bVal);
		OutBytes.Append(reinterpret_cast<const uint8*>(&Typed), sizeof(Typed));
		return true;
	}
	if (LowerType == TEXT("vec2"))
	{
		const TSharedPtr<FJsonObject>* Obj = nullptr;
		double X = 0.0, Y = 0.0;
		if (!Input.IsValid() || !Input->TryGetObjectField(TEXT("value"), Obj) || !Obj
			|| !ReadFiniteFloatNumber(*Obj, TEXT("x"), X)
			|| !ReadFiniteFloatNumber(*Obj, TEXT("y"), Y))
		{
			OutError = TEXT("value must be an object with finite x and y within float32 range for vec2 parameters.");
			return false;
		}
		const FVector2f Typed(static_cast<float>(X), static_cast<float>(Y));
		OutBytes.Append(reinterpret_cast<const uint8*>(&Typed), sizeof(Typed));
		return true;
	}
	if (LowerType == TEXT("vec3"))
	{
		const TSharedPtr<FJsonObject>* Obj = nullptr;
		double X = 0.0, Y = 0.0, Z = 0.0;
		if (!Input.IsValid() || !Input->TryGetObjectField(TEXT("value"), Obj) || !Obj
			|| !ReadFiniteFloatNumber(*Obj, TEXT("x"), X)
			|| !ReadFiniteFloatNumber(*Obj, TEXT("y"), Y)
			|| !ReadFiniteFloatNumber(*Obj, TEXT("z"), Z))
		{
			OutError = TEXT("value must be an object with finite x, y and z within float32 range for vec3 parameters.");
			return false;
		}
		const FVector3f Typed(static_cast<float>(X), static_cast<float>(Y), static_cast<float>(Z));
		OutBytes.Append(reinterpret_cast<const uint8*>(&Typed), sizeof(Typed));
		return true;
	}
	if (LowerType == TEXT("vec4"))
	{
		const TSharedPtr<FJsonObject>* Obj = nullptr;
		double X = 0.0, Y = 0.0, Z = 0.0, W = 0.0;
		if (!Input.IsValid() || !Input->TryGetObjectField(TEXT("value"), Obj) || !Obj
			|| !ReadFiniteFloatNumber(*Obj, TEXT("x"), X)
			|| !ReadFiniteFloatNumber(*Obj, TEXT("y"), Y)
			|| !ReadFiniteFloatNumber(*Obj, TEXT("z"), Z)
			|| !ReadFiniteFloatNumber(*Obj, TEXT("w"), W))
		{
			OutError = TEXT("value must be an object with finite x, y, z and w within float32 range for vec4 parameters.");
			return false;
		}
		const FVector4f Typed(
			static_cast<float>(X), static_cast<float>(Y), static_cast<float>(Z), static_cast<float>(W));
		OutBytes.Append(reinterpret_cast<const uint8*>(&Typed), sizeof(Typed));
		return true;
	}
	if (LowerType == TEXT("color"))
	{
		const TSharedPtr<FJsonObject>* Obj = nullptr;
		double R = 0.0, G = 0.0, B = 0.0, A = 1.0;
		if (!Input.IsValid() || !Input->TryGetObjectField(TEXT("value"), Obj) || !Obj
			|| !ReadFiniteFloatNumber(*Obj, TEXT("r"), R)
			|| !ReadFiniteFloatNumber(*Obj, TEXT("g"), G)
			|| !ReadFiniteFloatNumber(*Obj, TEXT("b"), B))
		{
			OutError = TEXT("value must be an object with finite r, g and b within float32 range (a optional) for color parameters.");
			return false;
		}
		// Alpha is optional, but a supplied alpha still has to be a real number.
		if ((*Obj)->HasField(TEXT("a")) && !ReadFiniteFloatNumber(*Obj, TEXT("a"), A))
		{
			OutError = TEXT("value.a must be finite and within float32 range when present.");
			return false;
		}
		const FLinearColor Typed(
			static_cast<float>(R), static_cast<float>(G), static_cast<float>(B), static_cast<float>(A));
		OutBytes.Append(reinterpret_cast<const uint8*>(&Typed), sizeof(Typed));
		return true;
	}
	OutError = TEXT("Unsupported param_type.");
	return false;
}

/** Renders stored bytes back to JSON so the caller can see both the previous and the applied value. */
TSharedRef<FJsonValue> ValueToJson(const FString& LowerType, const uint8* Data, const int32 Size)
{
	if (LowerType == TEXT("float") && Size >= static_cast<int32>(sizeof(float)))
	{
		float V = 0.0f;
		FMemory::Memcpy(&V, Data, sizeof(V));
		return MakeShared<FJsonValueNumber>(V);
	}
	if (LowerType == TEXT("int") && Size >= static_cast<int32>(sizeof(int32)))
	{
		int32 V = 0;
		FMemory::Memcpy(&V, Data, sizeof(V));
		return MakeShared<FJsonValueNumber>(V);
	}
	if (LowerType == TEXT("bool") && Size >= static_cast<int32>(sizeof(FNiagaraBool)))
	{
		FNiagaraBool V;
		FMemory::Memcpy(&V, Data, sizeof(V));
		return MakeShared<FJsonValueBoolean>(V.GetValue());
	}
	if (LowerType == TEXT("vec2") && Size >= static_cast<int32>(sizeof(FVector2f)))
	{
		FVector2f V = FVector2f::ZeroVector;
		FMemory::Memcpy(&V, Data, sizeof(V));
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetNumberField(TEXT("x"), V.X);
		O->SetNumberField(TEXT("y"), V.Y);
		return MakeShared<FJsonValueObject>(O);
	}
	if (LowerType == TEXT("vec3") && Size >= static_cast<int32>(sizeof(FVector3f)))
	{
		FVector3f V = FVector3f::ZeroVector;
		FMemory::Memcpy(&V, Data, sizeof(V));
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetNumberField(TEXT("x"), V.X);
		O->SetNumberField(TEXT("y"), V.Y);
		O->SetNumberField(TEXT("z"), V.Z);
		return MakeShared<FJsonValueObject>(O);
	}
	if (LowerType == TEXT("vec4") && Size >= static_cast<int32>(sizeof(FVector4f)))
	{
		FVector4f V(0.0f, 0.0f, 0.0f, 0.0f);
		FMemory::Memcpy(&V, Data, sizeof(V));
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetNumberField(TEXT("x"), V.X);
		O->SetNumberField(TEXT("y"), V.Y);
		O->SetNumberField(TEXT("z"), V.Z);
		O->SetNumberField(TEXT("w"), V.W);
		return MakeShared<FJsonValueObject>(O);
	}
	if (LowerType == TEXT("color") && Size >= static_cast<int32>(sizeof(FLinearColor)))
	{
		FLinearColor V = FLinearColor::Black;
		FMemory::Memcpy(&V, Data, sizeof(V));
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetNumberField(TEXT("r"), V.R);
		O->SetNumberField(TEXT("g"), V.G);
		O->SetNumberField(TEXT("b"), V.B);
		O->SetNumberField(TEXT("a"), V.A);
		return MakeShared<FJsonValueObject>(O);
	}
	return MakeShared<FJsonValueNull>();
}

/**
 * True only when the script genuinely failed to compile.
 *
 * NCS_Error is the single failure state; up-to-date-with-warnings variants are successes, and a null
 * script simply means the system does not have that stage to compile. Appends the failing stage to
 * OutDetail so the caller can report which script rejected the edit.
 */
bool ScriptCompileFailed(const UNiagaraScript* Script, FString& OutDetail)
{
	if (!Script || Script->GetLastCompileStatus() != ENiagaraScriptCompileStatus::NCS_Error)
	{
		return false;
	}

	OutDetail = Script->GetPathName();
	return true;
}

/** Checks system and emitter scripts, including disabled emitter scripts that still belong to the asset. */
bool SystemCompileFailed(UNiagaraSystem& System, FString& OutDetail)
{
	if (ScriptCompileFailed(System.GetSystemSpawnScript(), OutDetail)
		|| ScriptCompileFailed(System.GetSystemUpdateScript(), OutDetail))
	{
		return true;
	}

	for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
	{
		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		const FVersionedNiagaraEmitterData* Data = Instance.Emitter ? Instance.GetEmitterData() : nullptr;
		if (!Data)
		{
			continue;
		}

		TArray<UNiagaraScript*> Scripts;
		Data->GetScripts(Scripts, /*bCompilableOnly=*/true, /*bEnabledOnly=*/false);
		for (const UNiagaraScript* Script : Scripts)
		{
			if (ScriptCompileFailed(Script, OutDetail))
			{
				return true;
			}
		}
	}
	return false;
}
} // namespace

const TArray<FString>& FVFXForgeNiagaraUserParameterOperations::GetSupportedParameterTypes()
{
	static const TArray<FString> Types = {
		TEXT("float"), TEXT("int"), TEXT("bool"), TEXT("vec2"), TEXT("vec3"), TEXT("vec4"), TEXT("color")
	};
	return Types;
}

bool FVFXForgeNiagaraUserParameterOperations::AddUserParameter(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult,
	TFunction<bool(FString& OutErrorCode, FString& OutErrorMessage)>* OutPostCompileVerify)
{
	if (!IsInGameThread())
	{
		OutResult = UPError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara user parameter edits must execute on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = UPError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}

	FString AssetPath;
	FString ParamName;
	FString ParamType;
	bool bSaveAsset = false;
	if (!Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty()
		|| !Input->TryGetStringField(TEXT("param_name"), ParamName) || ParamName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("param_type"), ParamType) || ParamType.IsEmpty()
		|| !Input->TryGetBoolField(TEXT("save_asset"), bSaveAsset))
	{
		OutResult = UPError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("asset_path, param_name, param_type and boolean save_asset are required."));
		return false;
	}

	const FString LowerType = ParamType.ToLower();
	const FNiagaraTypeDefinition* TypeDef = ResolveTypeDef(LowerType);
	if (!TypeDef)
	{
		OutResult = UPError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(TEXT("param_type must be one of: %s."), *FString::Join(GetSupportedParameterTypes(), TEXT(", "))));
		return false;
	}
	if (!AssetPath.StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive))
	{
		OutResult = UPError(TEXT("TARGET_NOT_PROJECT_ASSET"), TEXT("Only /Game/ project assets may be edited."));
		return false;
	}

	TArray<uint8> DefaultBytes;
	FString ValueError;
	if (!BuildValueBytes(Input, LowerType, DefaultBytes, ValueError))
	{
		OutResult = UPError(TEXT("INVALID_ARGUMENT"), ValueError);
		return false;
	}

	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *AssetPath);
	if (!System)
	{
		OutResult = UPError(TEXT("ASSET_NOT_FOUND"), FString::Printf(TEXT("Could not load UNiagaraSystem at: %s"), *AssetPath));
		return false;
	}
	UPackage* Package = System->GetOutermost();
	if (!Package)
	{
		OutResult = UPError(TEXT("ASSET_NOT_FOUND"), TEXT("The Niagara System has no package."));
		return false;
	}

	FString Filename;
	if (FPackageName::DoesPackageExist(Package->GetName(), &Filename)
		&& !Filename.IsEmpty()
		&& IFileManager::Get().IsReadOnly(*Filename))
	{
		OutResult = UPError(TEXT("TARGET_READ_ONLY"), TEXT("The target Niagara System package is read-only and cannot be edited."));
		return false;
	}

	FNiagaraUserRedirectionParameterStore& Store = System->GetExposedParameters();
	FNiagaraVariable NewVariable(*TypeDef, FName(*ParamName));
	FNiagaraUserRedirectionParameterStore::MakeUserVariable(NewVariable);
	if (NewVariable.GetName() == FName(TEXT("User")) || NewVariable.GetName() == FName(TEXT("User.")))
	{
		OutResult = UPError(TEXT("INVALID_ARGUMENT"), TEXT("param_name must identify a name after the User. namespace."));
		return false;
	}
	if (DefaultBytes.Num() != NewVariable.GetSizeInBytes())
	{
		OutResult = UPError(TEXT("INVALID_ARGUMENT"), TEXT("The encoded default does not match the Niagara parameter type size."));
		return false;
	}

	TArray<FNiagaraVariable> Existing;
	Store.GetUserParameters(Existing);
	for (FNiagaraVariable ExistingVariable : Existing)
	{
		FNiagaraUserRedirectionParameterStore::MakeUserVariable(ExistingVariable);
		if (ExistingVariable.GetName() == NewVariable.GetName())
		{
			OutResult = UPError(
				TEXT("PARAMETER_ALREADY_EXISTS"),
				FString::Printf(TEXT("A user parameter named '%s' already exists."), *ParamName));
			return false;
		}
	}

	const bool bDeferCompilation = (OutPostCompileVerify != nullptr);
	NewVariable.SetData(DefaultBytes.GetData());
	const bool bPackageWasDirty = Package->IsDirty();
	FScopedTransaction Transaction(LOCTEXT("AddNiagaraUserParameter", "Add Niagara User Parameter"), !bDeferCompilation);
	System->Modify();
	// The user-store override is not exported from Niagara's DLL in UE 5.7. Call the exported
	// base implementation explicitly, then rebuild the friendly-name redirections.
	if (!Store.FNiagaraParameterStore::AddParameter(NewVariable))
	{
		if (!bDeferCompilation)
		{
			Transaction.Cancel();
			Package->SetDirtyFlag(bPackageWasDirty);
		}
		OutResult = UPError(TEXT("APPLY_FAILED"), FString::Printf(TEXT("Adding user parameter '%s' failed."), *ParamName));
		return false;
	}
	Store.RecreateRedirections();
	Store.PostGenericEditChange();

	if (bDeferCompilation)
	{
		TWeakObjectPtr<UNiagaraSystem> WeakSystem(System);
		const FNiagaraVariable ExpectedVar = NewVariable;
		const TArray<uint8> ExpectedBytes = DefaultBytes;
		*OutPostCompileVerify = [WeakSystem, ExpectedVar, ExpectedBytes](FString& OutCode, FString& OutMessage) -> bool
		{
			UNiagaraSystem* LiveSys = WeakSystem.Get();
			const uint8* Data = LiveSys ? LiveSys->GetExposedParameters().GetParameterData(ExpectedVar) : nullptr;
			if (!Data || FMemory::Memcmp(Data, ExpectedBytes.GetData(), ExpectedBytes.Num()) != 0)
			{
				OutCode = TEXT("VALUE_NOT_PERSISTED");
				OutMessage = FString::Printf(TEXT("Added user parameter %s did not persist after batch compilation."), *ExpectedVar.GetName().ToString());
				return false;
			}
			return true;
		};
		OutResult = MakeShared<FJsonObject>();
		OutResult->SetBoolField(TEXT("success"), true);
		OutResult->SetStringField(TEXT("asset_path"), System->GetPathName());
		OutResult->SetStringField(TEXT("param_name"), ParamName);
		OutResult->SetStringField(TEXT("resolved_param_name"), NewVariable.GetName().ToString());
		OutResult->SetStringField(TEXT("param_type"), LowerType);
		OutResult->SetField(TEXT("default_value"), ValueToJson(LowerType, DefaultBytes.GetData(), DefaultBytes.Num()));
		OutResult->SetStringField(TEXT("compile_status"), TEXT("deferred_to_batch"));
		OutResult->SetBoolField(TEXT("saved"), false);
		OutResult->SetBoolField(TEXT("package_dirty"), Package->IsDirty());
		return true;
	}

	auto RollBack = [&Store, &NewVariable, &Transaction, System, Package, bPackageWasDirty]()
	{
		Store.FNiagaraParameterStore::RemoveParameter(NewVariable);
		Store.RecreateRedirections();
		Store.PostGenericEditChange();
		Transaction.Cancel();
		Package->SetDirtyFlag(bPackageWasDirty);
		System->RequestCompile(false, nullptr, nullptr);
		System->WaitForCompilationComplete(false, false);
	};

	System->RequestCompile(false, nullptr, nullptr);
	System->WaitForCompilationComplete(false, false);
	if (System->HasOutstandingCompilationRequests())
	{
		RollBack();
		OutResult = UPError(TEXT("COMPILE_PENDING"), TEXT("Niagara compilation did not complete; the new parameter was removed."));
		return false;
	}
	FString CompileErrorDetail;
	if (ScriptCompileFailed(System->GetSystemSpawnScript(), CompileErrorDetail)
		|| ScriptCompileFailed(System->GetSystemUpdateScript(), CompileErrorDetail))
	{
		RollBack();
		OutResult = UPError(
			TEXT("COMPILE_ERRORS"),
			FString::Printf(TEXT("Niagara compilation failed (%s); the new parameter was removed."), *CompileErrorDetail));
		return false;
	}

	bool bSaved = false;
	if (bSaveAsset)
	{
		bSaved = UEditorLoadingAndSavingUtils::SavePackages({ Package }, false);
		if (!bSaved)
		{
			RollBack();
			OutResult = UPError(TEXT("SAVE_FAILED"), TEXT("Saving failed; the new parameter was removed."));
			return false;
		}
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), System->GetPathName());
	OutResult->SetStringField(TEXT("param_name"), ParamName);
	OutResult->SetStringField(TEXT("resolved_param_name"), NewVariable.GetName().ToString());
	OutResult->SetStringField(TEXT("param_type"), LowerType);
	OutResult->SetField(TEXT("default_value"), ValueToJson(LowerType, DefaultBytes.GetData(), DefaultBytes.Num()));
	OutResult->SetStringField(TEXT("compile_status"), TEXT("compiled"));
	OutResult->SetBoolField(TEXT("saved"), bSaved);
	OutResult->SetBoolField(TEXT("package_dirty"), Package->IsDirty());
	return true;
}

bool FVFXForgeNiagaraUserParameterOperations::RemoveUserParameter(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = UPError(
			TEXT("GAME_THREAD_REQUIRED"),
			TEXT("Niagara user parameter edits must execute on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = UPError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}

	FString AssetPath;
	FString ParamName;
	FString ExpectedTypeName;
	bool bSaveAsset = false;
	if (!Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty()
		|| !Input->TryGetStringField(TEXT("param_name"), ParamName) || ParamName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("expected_type_name"), ExpectedTypeName) || ExpectedTypeName.IsEmpty()
		|| !Input->TryGetBoolField(TEXT("save_asset"), bSaveAsset))
	{
		OutResult = UPError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("asset_path, param_name, expected_type_name and boolean save_asset are required."));
		return false;
	}
	if (!AssetPath.StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive))
	{
		OutResult = UPError(TEXT("TARGET_NOT_PROJECT_ASSET"), TEXT("Only /Game/ project assets may be edited."));
		return false;
	}

	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *AssetPath);
	if (!System)
	{
		OutResult = UPError(
			TEXT("ASSET_NOT_FOUND"),
			FString::Printf(TEXT("Could not load UNiagaraSystem at: %s"), *AssetPath));
		return false;
	}
	UPackage* Package = System->GetOutermost();
	if (!Package)
	{
		OutResult = UPError(TEXT("ASSET_NOT_FOUND"), TEXT("The Niagara System has no package."));
		return false;
	}

	FString Filename;
	if (FPackageName::DoesPackageExist(Package->GetName(), &Filename)
		&& !Filename.IsEmpty()
		&& IFileManager::Get().IsReadOnly(*Filename))
	{
		OutResult = UPError(TEXT("TARGET_READ_ONLY"), TEXT("The target Niagara System package is read-only and cannot be edited."));
		return false;
	}

	FNiagaraUserRedirectionParameterStore& Store = System->GetExposedParameters();
	FNiagaraVariableBase Wanted(FNiagaraTypeDefinition::GetFloatDef(), FName(*ParamName));
	FNiagaraUserRedirectionParameterStore::MakeUserVariable(Wanted);
	if (Wanted.GetName() == FName(TEXT("User")) || Wanted.GetName() == FName(TEXT("User.")))
	{
		OutResult = UPError(TEXT("INVALID_ARGUMENT"), TEXT("param_name must identify a name after the User. namespace."));
		return false;
	}

	TArray<FNiagaraVariable> Existing;
	Store.GetUserParameters(Existing);
	TArray<FNiagaraVariable> Matches;
	for (FNiagaraVariable Candidate : Existing)
	{
		FNiagaraUserRedirectionParameterStore::MakeUserVariable(Candidate);
		if (Candidate.GetName() == Wanted.GetName())
		{
			Matches.Add(Candidate);
		}
	}
	if (Matches.IsEmpty())
	{
		OutResult = UPError(
			TEXT("PARAMETER_NOT_FOUND"),
			FString::Printf(TEXT("No user parameter named '%s' exists on %s."), *ParamName, *AssetPath));
		return false;
	}
	if (Matches.Num() != 1)
	{
		OutResult = UPError(
			TEXT("PARAMETER_AMBIGUOUS"),
			FString::Printf(TEXT("More than one user parameter resolves to '%s'; nothing was removed."), *ParamName));
		return false;
	}

	FNiagaraVariable Target = Matches[0];
	const FString ActualTypeName = Target.GetType().GetName();
	if (ActualTypeName != ExpectedTypeName)
	{
		OutResult = UPError(
			TEXT("PARAMETER_TYPE_MISMATCH"),
			FString::Printf(
				TEXT("User parameter '%s' is currently type '%s', not expected type '%s'; nothing was removed."),
				*ParamName, *ActualTypeName, *ExpectedTypeName));
		return false;
	}
	if (Store.IndexOf(Target) == INDEX_NONE)
	{
		OutResult = UPError(TEXT("PARAMETER_NOT_FOUND"), TEXT("The resolved user parameter has no entry in the exposed store."));
		return false;
	}

	const int32 PreviousParameterCount = Existing.Num();
	const bool bPackageWasDirty = Package->IsDirty();
	FNiagaraParameterStore ParameterSnapshot;
	if (!ParameterSnapshot.AddParameter(Target)
		|| Store.IndexOf(Target) == INDEX_NONE)
	{
		OutResult = UPError(TEXT("APPLY_FAILED"), TEXT("The user parameter could not be snapshotted before removal."));
		return false;
	}
	Store.CopyParameterData(ParameterSnapshot, Target);
	FScopedTransaction Transaction(LOCTEXT("RemoveNiagaraUserParameter", "Remove Niagara User Parameter"));
	System->Modify();

	auto RollBack = [&Store, &ParameterSnapshot, &Target, &Transaction, System, Package, bPackageWasDirty]()
	{
		Store.FNiagaraParameterStore::AddParameter(Target);
		ParameterSnapshot.CopyParameterData(Store, Target);
		Store.RecreateRedirections();
		Store.PostGenericEditChange();
		Transaction.Cancel();
		Package->SetDirtyFlag(bPackageWasDirty);
		System->RequestCompile(false, nullptr, nullptr);
		System->WaitForCompilationComplete(false, false);
	};

	if (!Store.FNiagaraParameterStore::RemoveParameter(Target))
	{
		RollBack();
		OutResult = UPError(TEXT("APPLY_FAILED"), FString::Printf(TEXT("Removing user parameter '%s' failed."), *ParamName));
		return false;
	}
	Store.RecreateRedirections();
	Store.PostGenericEditChange();

	TArray<FNiagaraVariable> Remaining;
	Store.GetUserParameters(Remaining);
	if (Remaining.Num() != PreviousParameterCount - 1 || Store.IndexOf(Target) != INDEX_NONE)
	{
		RollBack();
		OutResult = UPError(TEXT("APPLY_FAILED"), TEXT("Niagara did not remove exactly one user parameter; the exposed store was restored."));
		return false;
	}

	System->RequestCompile(false, nullptr, nullptr);
	System->WaitForCompilationComplete(false, false);
	if (System->HasOutstandingCompilationRequests())
	{
		RollBack();
		OutResult = UPError(TEXT("COMPILE_PENDING"), TEXT("Niagara compilation did not complete; the exposed store was restored."));
		return false;
	}
	FString CompileErrorDetail;
	if (SystemCompileFailed(*System, CompileErrorDetail))
	{
		RollBack();
		OutResult = UPError(
			TEXT("COMPILE_ERRORS"),
			FString::Printf(TEXT("Niagara compilation failed (%s); the exposed store was restored."), *CompileErrorDetail));
		return false;
	}

	bool bSaved = false;
	if (bSaveAsset)
	{
		bSaved = UEditorLoadingAndSavingUtils::SavePackages({ Package }, /*bOnlyDirty=*/false);
		if (!bSaved)
		{
			RollBack();
			OutResult = UPError(TEXT("SAVE_FAILED"), TEXT("Saving failed; the exposed store was restored."));
			return false;
		}
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), System->GetPathName());
	OutResult->SetStringField(TEXT("param_name"), ParamName);
	OutResult->SetStringField(TEXT("resolved_param_name"), Target.GetName().ToString());
	OutResult->SetStringField(TEXT("removed_type_name"), ActualTypeName);
	OutResult->SetNumberField(TEXT("previous_parameter_count"), PreviousParameterCount);
	OutResult->SetNumberField(TEXT("remaining_parameter_count"), Remaining.Num());
	OutResult->SetStringField(TEXT("compile_status"), TEXT("compiled"));
	OutResult->SetBoolField(TEXT("saved"), bSaved);
	OutResult->SetBoolField(TEXT("package_dirty"), Package->IsDirty());
	return true;
}

bool FVFXForgeNiagaraUserParameterOperations::SetUserParameterDefault(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult,
	TFunction<bool(FString& OutErrorCode, FString& OutErrorMessage)>* OutPostCompileVerify)
{
	if (!IsInGameThread())
	{
		OutResult = UPError(
			TEXT("GAME_THREAD_REQUIRED"),
			TEXT("Niagara user parameter edits must execute on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = UPError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}

	FString AssetPath;
	FString ParamName;
	FString ParamType;
	if (!Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty()
		|| !Input->TryGetStringField(TEXT("param_name"), ParamName) || ParamName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("param_type"), ParamType) || ParamType.IsEmpty())
	{
		OutResult = UPError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("asset_path, param_name and param_type are required non-empty strings."));
		return false;
	}

	// save_asset is required rather than defaulted: whether an art iteration is persisted is a
	// decision the caller has to state, exactly as commit_material_edit requires it.
	bool bSaveAsset = false;
	if (!Input->TryGetBoolField(TEXT("save_asset"), bSaveAsset))
	{
		OutResult = UPError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("save_asset is required and must be a boolean."));
		return false;
	}

	const FString LowerType = ParamType.ToLower();
	const FNiagaraTypeDefinition* TypeDef = ResolveTypeDef(LowerType);
	if (!TypeDef)
	{
		OutResult = UPError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(
				TEXT("param_type must be one of: %s."),
				*FString::Join(GetSupportedParameterTypes(), TEXT(", "))));
		return false;
	}

	if (!AssetPath.StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive))
	{
		OutResult = UPError(
			TEXT("TARGET_NOT_PROJECT_ASSET"),
			TEXT("Only /Game/ project assets may be edited; /Engine/ and non-project paths are rejected."));
		return false;
	}

	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *AssetPath);
	if (!System)
	{
		OutResult = UPError(
			TEXT("ASSET_NOT_FOUND"),
			FString::Printf(TEXT("Could not load UNiagaraSystem at: %s"), *AssetPath));
		return false;
	}

	UPackage* Package = System->GetOutermost();
	if (!Package)
	{
		OutResult = UPError(TEXT("ASSET_NOT_FOUND"), TEXT("The Niagara System has no package."));
		return false;
	}

	// Checked before the edit, not after: discovering a read-only file only at save time would mean
	// rolling back work that never needed to start.
	FString Filename;
	if (FPackageName::DoesPackageExist(Package->GetName(), &Filename)
		&& !Filename.IsEmpty()
		&& IFileManager::Get().IsReadOnly(*Filename))
	{
		OutResult = UPError(
			TEXT("TARGET_READ_ONLY"),
			TEXT("The target Niagara System package is read-only and cannot be edited."));
		return false;
	}

	// The exposed store keys parameters by their redirected name, so accept either the friendly
	// "MyParam" form or the fully qualified "User.MyParam" form.
	FNiagaraUserRedirectionParameterStore& Store = System->GetExposedParameters();
	FNiagaraVariableBase Lookup(*TypeDef, FName(*ParamName));
	Store.RedirectUserVariable(Lookup);

	int32 Offset = Store.IndexOf(Lookup);
	if (Offset == INDEX_NONE)
	{
		// RedirectUserVariable only resolves names the store has a redirect entry for. A parameter
		// reached by its already-qualified "User.X" name has no such entry, so normalize explicitly
		// before concluding the parameter is absent.
		FNiagaraVariableBase Qualified(*TypeDef, FName(*ParamName));
		FNiagaraUserRedirectionParameterStore::MakeUserVariable(Qualified);
		const int32 QualifiedOffset = Store.IndexOf(Qualified);
		if (QualifiedOffset != INDEX_NONE)
		{
			Lookup = Qualified;
			Offset = QualifiedOffset;
		}
	}
	if (Offset == INDEX_NONE)
	{
		// Distinguish "no such name" from "right name, wrong declared type": the second is a caller
		// mistake worth naming precisely, since a silent add would change the asset's interface.
		FNiagaraVariableBase Wanted(*TypeDef, FName(*ParamName));
		FNiagaraUserRedirectionParameterStore::MakeUserVariable(Wanted);

		bool bNameExistsWithOtherType = false;
		FString ActualTypeName;
		TArray<FNiagaraVariable> Existing;
		Store.GetUserParameters(Existing);
		for (const FNiagaraVariable& Var : Existing)
		{
			FNiagaraVariableBase Candidate = Var;
			FNiagaraUserRedirectionParameterStore::MakeUserVariable(Candidate);
			if (Candidate.GetName() == Wanted.GetName())
			{
				bNameExistsWithOtherType = true;
				ActualTypeName = Var.GetType().GetName();
				break;
			}
		}

		if (bNameExistsWithOtherType)
		{
			OutResult = UPError(
				TEXT("PARAMETER_TYPE_MISMATCH"),
				FString::Printf(
					TEXT("User parameter '%s' exists but is of type '%s', not '%s'."),
					*ParamName, *ActualTypeName, *LowerType));
			return false;
		}
		OutResult = UPError(
			TEXT("PARAMETER_NOT_FOUND"),
			FString::Printf(
				TEXT("No user parameter named '%s' of type '%s' on %s. This tool edits existing parameters only."),
				*ParamName, *LowerType, *AssetPath));
		return false;
	}

	const int32 ValueSize = Lookup.GetSizeInBytes();
	TArray<uint8> NewBytes;
	FString ValueError;
	if (!BuildValueBytes(Input, LowerType, NewBytes, ValueError))
	{
		OutResult = UPError(TEXT("INVALID_ARGUMENT"), ValueError);
		return false;
	}
	if (NewBytes.Num() != ValueSize)
	{
		OutResult = UPError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(
				TEXT("Encoded value is %d bytes but parameter '%s' holds %d."),
				NewBytes.Num(), *ParamName, ValueSize));
		return false;
	}

	// The snapshot. This is the piece the create-only recipe's ledger has no equivalent of: it holds
	// the value that was there before, so a failed compile or save can put it back.
	const uint8* ExistingData = Store.GetParameterData(Lookup);
	if (!ExistingData)
	{
		OutResult = UPError(
			TEXT("PARAMETER_NOT_FOUND"),
			FString::Printf(TEXT("User parameter '%s' has no stored value."), *ParamName));
		return false;
	}
	TArray<uint8> PreviousBytes;
	PreviousBytes.Append(ExistingData, ValueSize);
	const TSharedRef<FJsonValue> PreviousJson = ValueToJson(LowerType, PreviousBytes.GetData(), ValueSize);

	const bool bValueUnchanged = FMemory::Memcmp(PreviousBytes.GetData(), NewBytes.GetData(), ValueSize) == 0;

	const bool bDeferCompilation = (OutPostCompileVerify != nullptr);
	FScopedTransaction Transaction(
		LOCTEXT("SetNiagaraUserParameterDefault", "Set Niagara User Parameter Default"),
		!bDeferCompilation);
	System->Modify();

	// Restores the snapshot and abandons the transaction. Used by every failure path below.
	auto RollBack = [&Store, &Lookup, &PreviousBytes, &Transaction, System]()
	{
		Store.SetParameterData(PreviousBytes.GetData(), Lookup, /*bAdd=*/false);
		Store.PostGenericEditChange();
		Transaction.Cancel();
		System->RequestCompile(false, nullptr, nullptr);
		System->WaitForCompilationComplete(false, false);
	};

	if (!Store.SetParameterData(NewBytes.GetData(), Lookup, /*bAdd=*/false))
	{
		if (!bDeferCompilation)
		{
			Transaction.Cancel();
		}
		OutResult = UPError(
			TEXT("APPLY_FAILED"),
			FString::Printf(TEXT("Writing the new value for '%s' failed."), *ParamName));
		return false;
	}
	Store.PostGenericEditChange();

	if (bDeferCompilation)
	{
		TWeakObjectPtr<UNiagaraSystem> WeakSystem(System);
		const FNiagaraVariableBase ExpectedVar = Lookup;
		const TArray<uint8> ExpectedBytes = NewBytes;
		*OutPostCompileVerify = [WeakSystem, ExpectedVar, ExpectedBytes](FString& OutCode, FString& OutMessage) -> bool
		{
			UNiagaraSystem* LiveSys = WeakSystem.Get();
			const uint8* Data = LiveSys ? LiveSys->GetExposedParameters().GetParameterData(ExpectedVar) : nullptr;
			if (!Data || FMemory::Memcmp(Data, ExpectedBytes.GetData(), ExpectedBytes.Num()) != 0)
			{
				OutCode = TEXT("VALUE_NOT_PERSISTED");
				OutMessage = FString::Printf(TEXT("User parameter default %s did not persist after batch compilation."), *ExpectedVar.GetName().ToString());
				return false;
			}
			return true;
		};
		OutResult = MakeShared<FJsonObject>();
		OutResult->SetBoolField(TEXT("success"), true);
		OutResult->SetStringField(TEXT("asset_path"), System->GetPathName());
		OutResult->SetStringField(TEXT("param_name"), ParamName);
		OutResult->SetStringField(TEXT("resolved_param_name"), Lookup.GetName().ToString());
		OutResult->SetStringField(TEXT("param_type"), LowerType);
		OutResult->SetField(TEXT("previous_value"), PreviousJson);
		OutResult->SetField(TEXT("applied_value"), ValueToJson(LowerType, NewBytes.GetData(), ValueSize));
		OutResult->SetBoolField(TEXT("value_changed"), !bValueUnchanged);
		OutResult->SetStringField(TEXT("compile_status"), TEXT("deferred_to_batch"));
		OutResult->SetBoolField(TEXT("saved"), false);
		OutResult->SetBoolField(TEXT("package_dirty"), Package->IsDirty());
		return true;
	}

	System->RequestCompile(false, nullptr, nullptr);
	System->WaitForCompilationComplete(false, false);

	if (System->HasOutstandingCompilationRequests())
	{
		RollBack();
		OutResult = UPError(
			TEXT("COMPILE_PENDING"),
			TEXT("Niagara compilation did not complete after the edit; the previous value was restored."));
		OutResult->SetStringField(TEXT("compile_status"), TEXT("pending"));
		return false;
	}
	// Checked against the system scripts' compile status rather than UNiagaraSystem::IsValid(): IsValid
	// answers "can this be instanced", which is false for a system with no emitters even when every
	// script compiled cleanly. That would report a compile error for an edit that in fact succeeded.
	FString CompileErrorDetail;
	const bool bCompileFailed = ScriptCompileFailed(System->GetSystemSpawnScript(), CompileErrorDetail)
		|| ScriptCompileFailed(System->GetSystemUpdateScript(), CompileErrorDetail);
	if (bCompileFailed)
	{
		RollBack();
		OutResult = UPError(
			TEXT("COMPILE_ERRORS"),
			FString::Printf(
				TEXT("Niagara compilation reported an error after the edit (%s); the previous value was restored."),
				*CompileErrorDetail));
		OutResult->SetStringField(TEXT("compile_status"), TEXT("compile_errors"));
		return false;
	}

	bool bSaved = false;
	if (bSaveAsset)
	{
		TArray<UPackage*> ToSave;
		ToSave.Add(Package);
		bSaved = UEditorLoadingAndSavingUtils::SavePackages(ToSave, /*bOnlyDirty=*/false);
		if (!bSaved)
		{
			RollBack();
			OutResult = UPError(
				TEXT("SAVE_FAILED"),
				TEXT("Saving the Niagara System package failed; the previous value was restored."));
			return false;
		}
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), System->GetPathName());
	OutResult->SetStringField(TEXT("param_name"), ParamName);
	OutResult->SetStringField(TEXT("resolved_param_name"), Lookup.GetName().ToString());
	OutResult->SetStringField(TEXT("param_type"), LowerType);
	OutResult->SetField(TEXT("previous_value"), PreviousJson);
	OutResult->SetField(TEXT("applied_value"), ValueToJson(LowerType, NewBytes.GetData(), ValueSize));
	OutResult->SetBoolField(TEXT("value_changed"), !bValueUnchanged);
	OutResult->SetStringField(TEXT("compile_status"), TEXT("compiled"));
	OutResult->SetBoolField(TEXT("saved"), bSaved);
	OutResult->SetBoolField(TEXT("package_dirty"), Package->IsDirty());
	return true;
}

bool FVFXForgeNiagaraUserParameterOperations::GetUserParameterDefaults(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	// Reading the store touches the same non-thread-safe object the setter does, so the same
	// restriction applies even though nothing is written.
	if (!IsInGameThread())
	{
		OutResult = UPError(
			TEXT("GAME_THREAD_REQUIRED"),
			TEXT("Niagara user parameter reads must execute on the game thread."));
		return false;
	}

	FString AssetPath;
	if (!Input.IsValid()
		|| !Input->TryGetStringField(TEXT("asset_path"), AssetPath)
		|| AssetPath.IsEmpty())
	{
		OutResult = UPError(TEXT("INVALID_ARGUMENT"), TEXT("asset_path is required and must be non-empty."));
		return false;
	}

	// param_name is optional, but supplying it empty is a mistake worth naming rather than silently
	// treating as "read everything".
	FString ParamName;
	const bool bHasParamName = Input->HasField(TEXT("param_name"));
	if (bHasParamName
		&& (!Input->TryGetStringField(TEXT("param_name"), ParamName) || ParamName.IsEmpty()))
	{
		OutResult = UPError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("param_name must be a non-empty string when present; omit it to read every parameter."));
		return false;
	}

	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *AssetPath);
	if (!System)
	{
		OutResult = UPError(
			TEXT("ASSET_NOT_FOUND"),
			FString::Printf(TEXT("Could not load UNiagaraSystem at: %s"), *AssetPath));
		return false;
	}

	// Const reference, so nothing here can dirty the package: the whole point of a read tool is that
	// the caller can inspect a value without the asset changing state underneath them.
	const FNiagaraUserRedirectionParameterStore& Store = System->GetExposedParameters();
	const bool bWasDirty = System->GetOutermost() && System->GetOutermost()->IsDirty();

	// Normalized to the User. form so the requested name compares equal regardless of which form the
	// caller used, matching how the setter resolves names.
	FName WantedName = NAME_None;
	if (bHasParamName)
	{
		FNiagaraVariableBase Wanted(FNiagaraTypeDefinition::GetFloatDef(), FName(*ParamName));
		FNiagaraUserRedirectionParameterStore::MakeUserVariable(Wanted);
		WantedName = Wanted.GetName();
	}

	TArray<TSharedPtr<FJsonValue>> ParameterValues;
	int32 TotalCount = 0;
	for (const FNiagaraVariableWithOffset& Variable : Store.ReadParameterVariables())
	{
		++TotalCount;

		FNiagaraVariableBase Qualified = Variable;
		FNiagaraUserRedirectionParameterStore::MakeUserVariable(Qualified);
		if (bHasParamName && Qualified.GetName() != WantedName)
		{
			continue;
		}

		TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("name"), Variable.GetName().ToString());
		Entry->SetStringField(TEXT("type"), Variable.GetType().GetName());

		const FString ParamType = TypeDefToParamType(Variable.GetType());
		const int32 ValueSize = Variable.GetSizeInBytes();

		// Only fetched for the decodable types. For a data interface or UObject parameter the stored
		// offset indexes a different array entirely, so asking for its bytes would be meaningless.
		// The FNiagaraVariableBase overload is chosen on purpose: it returns null for a parameter with
		// no value offset, where the FNiagaraVariableWithOffset overload asserts instead.
		const uint8* Data = ParamType.IsEmpty()
			? nullptr
			: Store.GetParameterData(static_cast<const FNiagaraVariableBase&>(Variable));

		// Data interfaces, UObject parameters and structs outside the supported five are reported
		// rather than dropped: the caller asked what the interface looks like, and a missing entry
		// would read as "no such parameter".
		if (ParamType.IsEmpty() || !Data)
		{
			Entry->SetBoolField(TEXT("value_supported"), false);
			Entry->SetField(TEXT("value"), MakeShared<FJsonValueNull>());
			Entry->SetStringField(
				TEXT("value_unsupported_reason"),
				ParamType.IsEmpty()
					? TEXT("Type is outside the readable set; use inspect_niagara_system for structure only.")
					: TEXT("Parameter has no stored value data."));
		}
		else
		{
			Entry->SetBoolField(TEXT("value_supported"), true);
			Entry->SetStringField(TEXT("param_type"), ParamType);
			Entry->SetField(TEXT("value"), ValueToJson(ParamType, Data, ValueSize));
		}
		ParameterValues.Add(MakeShared<FJsonValueObject>(Entry));
	}

	if (bHasParamName && ParameterValues.Num() == 0)
	{
		OutResult = UPError(
			TEXT("PARAMETER_NOT_FOUND"),
			FString::Printf(TEXT("No user parameter named '%s' on %s."), *ParamName, *AssetPath));
		return false;
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), System->GetPathName());
	OutResult->SetNumberField(TEXT("total_parameter_count"), TotalCount);
	OutResult->SetNumberField(TEXT("returned_parameter_count"), ParameterValues.Num());
	OutResult->SetArrayField(TEXT("parameters"), ParameterValues);
	// Reported so a caller can prove the read itself changed nothing; a package already dirty from
	// earlier work stays dirty, and this value says so rather than implying the read caused it.
	OutResult->SetBoolField(TEXT("package_dirty"), bWasDirty);
	return true;
}

#undef LOCTEXT_NAMESPACE
