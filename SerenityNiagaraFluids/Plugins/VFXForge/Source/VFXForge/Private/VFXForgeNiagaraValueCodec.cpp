#include "VFXForgeNiagaraValueCodec.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "NiagaraTypes.h"
#include "NiagaraParameterStore.h"
#include "NiagaraDataInterface.h"

namespace VFXForgeNiagaraValueCodec
{
TSharedRef<FJsonValue> ReadAssetDefault(const FNiagaraParameterStore& Store, const FNiagaraVariableBase& Variable, bool& bOutSupported)
{
	bOutSupported = false;
	if (Store.IndexOf(Variable) == INDEX_NONE) return MakeShared<FJsonValueNull>();
	const FNiagaraTypeDefinition& Type = Variable.GetType();
	if (Type.IsDataInterface() || Type.IsUObject())
	{
		const FNiagaraVariable Key(Type, Variable.GetName());
		UObject* Object = Type.IsDataInterface() ? static_cast<UObject*>(Store.GetDataInterface(Key)) : Store.GetUObject(Key).Get();
		bOutSupported = true;
		return Object ? StaticCastSharedRef<FJsonValue>(MakeShared<FJsonValueString>(Object->GetPathName())) : StaticCastSharedRef<FJsonValue>(MakeShared<FJsonValueNull>());
	}
	const uint8* Data = Store.GetParameterData(Variable);
	return DecodeValue(Type, Data, Data ? Type.GetSize() : 0, bOutSupported);
}

namespace
{
/** Reads a finite double from a named field, so NaN/Inf never reach a parameter store. */
bool ReadFiniteNumber(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, double& OutValue)
{
	return Object.IsValid()
		&& Object->TryGetNumberField(Field, OutValue)
		&& FMath::IsFinite(OutValue);
}

/** Reads the top-level JSON value as a finite double. */
bool AsFiniteNumber(const TSharedPtr<FJsonValue>& Value, double& OutValue)
{
	return Value.IsValid()
		&& Value->TryGetNumber(OutValue)
		&& FMath::IsFinite(OutValue);
}

/** The value object of a vector-like request, or null when the caller sent something else. */
const TSharedPtr<FJsonObject>* AsObject(const TSharedPtr<FJsonValue>& Value)
{
	const TSharedPtr<FJsonObject>* Object = nullptr;
	return (Value.IsValid() && Value->TryGetObject(Object)) ? Object : nullptr;
}

template <typename T>
void AppendBytes(const T& Typed, TArray<uint8>& OutBytes)
{
	OutBytes.Append(reinterpret_cast<const uint8*>(&Typed), sizeof(Typed));
}
}

TSharedRef<FJsonValue> DecodeValue(
	const FNiagaraTypeDefinition& Type,
	const uint8* Data,
	const int32 Size,
	bool& bOutSupported)
{
	bOutSupported = false;
	if (!Data || Size <= 0)
	{
		return MakeShared<FJsonValueNull>();
	}

	const auto Fits = [Size](const int32 Needed) { return Size >= Needed; };

	if (Type.IsEnum() && Fits(sizeof(int32)))
	{
		int32 V = 0;
		FMemory::Memcpy(&V, Data, sizeof(V));
		bOutSupported = true;
		const UEnum* Enum = Type.GetEnum();
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetNumberField(TEXT("value"), V);
		O->SetStringField(TEXT("name"), Enum ? Enum->GetNameStringByValue(V) : FString::FromInt(V));
		if (Enum)
		{
			const int32 EnumIndex = Enum->GetIndexByValue(V);
			if (EnumIndex != INDEX_NONE)
			{
				O->SetStringField(TEXT("display_name"), Enum->GetDisplayNameTextByIndex(EnumIndex).ToString());
			}
		}
		return MakeShared<FJsonValueObject>(O);
	}
	if (Type == FNiagaraTypeDefinition::GetFloatDef() && Fits(sizeof(float)))
	{
		float V = 0.0f;
		FMemory::Memcpy(&V, Data, sizeof(V));
		bOutSupported = true;
		return MakeShared<FJsonValueNumber>(V);
	}
	if (Type == FNiagaraTypeDefinition::GetIntDef() && Fits(sizeof(int32)))
	{
		int32 V = 0;
		FMemory::Memcpy(&V, Data, sizeof(V));
		bOutSupported = true;
		return MakeShared<FJsonValueNumber>(V);
	}
	// Niagara encodes true as INDEX_NONE, so the raw byte is not a C++ bool.
	if (Type == FNiagaraTypeDefinition::GetBoolDef() && Fits(sizeof(FNiagaraBool)))
	{
		FNiagaraBool V;
		FMemory::Memcpy(&V, Data, sizeof(V));
		bOutSupported = true;
		return MakeShared<FJsonValueBoolean>(V.GetValue());
	}
	if (Type == FNiagaraTypeDefinition::GetVec2Def() && Fits(sizeof(FVector2f)))
	{
		FVector2f V = FVector2f::ZeroVector;
		FMemory::Memcpy(&V, Data, sizeof(V));
		bOutSupported = true;
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetNumberField(TEXT("x"), V.X);
		O->SetNumberField(TEXT("y"), V.Y);
		return MakeShared<FJsonValueObject>(O);
	}
	if ((Type == FNiagaraTypeDefinition::GetVec3Def() || Type == FNiagaraTypeDefinition::GetPositionDef())
		&& Fits(sizeof(FVector3f)))
	{
		FVector3f V = FVector3f::ZeroVector;
		FMemory::Memcpy(&V, Data, sizeof(V));
		bOutSupported = true;
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetNumberField(TEXT("x"), V.X);
		O->SetNumberField(TEXT("y"), V.Y);
		O->SetNumberField(TEXT("z"), V.Z);
		return MakeShared<FJsonValueObject>(O);
	}
	if (Type == FNiagaraTypeDefinition::GetVec4Def() && Fits(sizeof(FVector4f)))
	{
		FVector4f V(0.0f, 0.0f, 0.0f, 0.0f);
		FMemory::Memcpy(&V, Data, sizeof(V));
		bOutSupported = true;
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetNumberField(TEXT("x"), V.X);
		O->SetNumberField(TEXT("y"), V.Y);
		O->SetNumberField(TEXT("z"), V.Z);
		O->SetNumberField(TEXT("w"), V.W);
		return MakeShared<FJsonValueObject>(O);
	}
	if (Type == FNiagaraTypeDefinition::GetQuatDef() && Fits(sizeof(FQuat4f)))
	{
		FQuat4f V = FQuat4f::Identity;
		FMemory::Memcpy(&V, Data, sizeof(V));
		bOutSupported = true;
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetNumberField(TEXT("x"), V.X);
		O->SetNumberField(TEXT("y"), V.Y);
		O->SetNumberField(TEXT("z"), V.Z);
		O->SetNumberField(TEXT("w"), V.W);
		return MakeShared<FJsonValueObject>(O);
	}
	if (Type == FNiagaraTypeDefinition::GetColorDef() && Fits(sizeof(FLinearColor)))
	{
		FLinearColor V = FLinearColor::Black;
		FMemory::Memcpy(&V, Data, sizeof(V));
		bOutSupported = true;
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetNumberField(TEXT("r"), V.R);
		O->SetNumberField(TEXT("g"), V.G);
		O->SetNumberField(TEXT("b"), V.B);
		O->SetNumberField(TEXT("a"), V.A);
		return MakeShared<FJsonValueObject>(O);
	}
	return MakeShared<FJsonValueNull>();
}

const TArray<FString>& GetWritableTypeNames()
{
	// A subset of what DecodeValue reads. position is separate from vec3 because the two are distinct
	// FNiagaraTypeDefinitions even though they share a byte layout, and an input declared as one will not
	// accept a constant declared as the other.
	static const TArray<FString> Types = {
		TEXT("float"), TEXT("int"), TEXT("bool"),
		TEXT("vec2"), TEXT("vec3"), TEXT("vec4"),
		TEXT("color"), TEXT("quat"), TEXT("position"), TEXT("enum")
	};
	return Types;
}

const FNiagaraTypeDefinition* ResolveWritableType(const FString& LowerTypeName)
{
	if (LowerTypeName == TEXT("float")) return &FNiagaraTypeDefinition::GetFloatDef();
	if (LowerTypeName == TEXT("int")) return &FNiagaraTypeDefinition::GetIntDef();
	if (LowerTypeName == TEXT("bool")) return &FNiagaraTypeDefinition::GetBoolDef();
	if (LowerTypeName == TEXT("vec2")) return &FNiagaraTypeDefinition::GetVec2Def();
	if (LowerTypeName == TEXT("vec3")) return &FNiagaraTypeDefinition::GetVec3Def();
	if (LowerTypeName == TEXT("vec4")) return &FNiagaraTypeDefinition::GetVec4Def();
	if (LowerTypeName == TEXT("color")) return &FNiagaraTypeDefinition::GetColorDef();
	if (LowerTypeName == TEXT("quat")) return &FNiagaraTypeDefinition::GetQuatDef();
	if (LowerTypeName == TEXT("position")) return &FNiagaraTypeDefinition::GetPositionDef();
	return nullptr;
}

FString GetWritableTypeName(const FNiagaraTypeDefinition& Type)
{
	if (Type.IsEnum()) return TEXT("enum");
	if (Type.IsStatic()) return FString();
	if (Type == FNiagaraTypeDefinition::GetFloatDef()) return TEXT("float");
	if (Type == FNiagaraTypeDefinition::GetIntDef()) return TEXT("int");
	if (Type == FNiagaraTypeDefinition::GetBoolDef()) return TEXT("bool");
	if (Type == FNiagaraTypeDefinition::GetVec2Def()) return TEXT("vec2");
	if (Type == FNiagaraTypeDefinition::GetVec3Def()) return TEXT("vec3");
	if (Type == FNiagaraTypeDefinition::GetVec4Def()) return TEXT("vec4");
	if (Type == FNiagaraTypeDefinition::GetColorDef()) return TEXT("color");
	if (Type == FNiagaraTypeDefinition::GetQuatDef()) return TEXT("quat");
	if (Type == FNiagaraTypeDefinition::GetPositionDef()) return TEXT("position");
	return FString();
}

bool EncodeValue(
	const FNiagaraTypeDefinition& Type,
	const TSharedPtr<FJsonValue>& Value,
	TArray<uint8>& OutBytes,
	FString& OutError)
{
	if (!Value.IsValid())
	{
		OutError = TEXT("value is required.");
		return false;
	}

    if (Value->Type == EJson::Object)
    {
        TSet<FString> Allowed;
        if (Type == FNiagaraTypeDefinition::GetVec2Def()) Allowed = { TEXT("x"), TEXT("y") };
        else if (Type == FNiagaraTypeDefinition::GetVec3Def() || Type == FNiagaraTypeDefinition::GetPositionDef()) Allowed = { TEXT("x"), TEXT("y"), TEXT("z") };
        else if (Type == FNiagaraTypeDefinition::GetVec4Def() || Type == FNiagaraTypeDefinition::GetQuatDef()) Allowed = { TEXT("x"), TEXT("y"), TEXT("z"), TEXT("w") };
        else if (Type == FNiagaraTypeDefinition::GetColorDef()) Allowed = { TEXT("r"), TEXT("g"), TEXT("b"), TEXT("a") };
        if (!Allowed.IsEmpty()) for (const auto& Pair : Value->AsObject()->Values)
            if (!Allowed.Contains(FString(*Pair.Key))) { OutError = TEXT("Undeclared value component: ") + FString(*Pair.Key); return false; }
    }
	if (Type.IsEnum())
	{
		FString RequestedEntry;
		if (!Value->TryGetString(RequestedEntry) || RequestedEntry.IsEmpty())
		{
			OutError = TEXT("value must be a non-empty enum entry name, not an integer.");
			return false;
		}

		const UEnum* Enum = Type.GetEnum();
		if (!Enum)
		{
			OutError = FString::Printf(TEXT("Niagara enum type '%s' has no UEnum."), *Type.GetName());
			return false;
		}

		int64 ResolvedValue = INDEX_NONE;
		FString ResolvedName;
		TArray<FString> ValidEntries;
		for (int32 Index = 0; Index < Enum->NumEnums(); ++Index)
		{
			if (Enum->HasMetaData(TEXT("Hidden"), Index))
			{
				continue;
			}
			const FString Name = Enum->GetNameStringByIndex(Index);
			const FString DisplayName = Enum->GetDisplayNameTextByIndex(Index).ToString();
			ValidEntries.Add(Name);
			if (Name.Equals(RequestedEntry, ESearchCase::IgnoreCase)
				|| DisplayName.Equals(RequestedEntry, ESearchCase::IgnoreCase))
			{
				ResolvedValue = Enum->GetValueByIndex(Index);
				ResolvedName = Name;
			}
		}
		if (ResolvedValue == INDEX_NONE)
		{
			OutError = FString::Printf(
				TEXT("'%s' is not an entry of enum '%s'. Valid entries: %s."),
				*RequestedEntry,
				*Type.GetName(),
				*FString::Join(ValidEntries, TEXT(", ")));
			return false;
		}
		if (ResolvedValue < static_cast<int64>(MIN_int32)
			|| ResolvedValue > static_cast<int64>(MAX_int32))
		{
			OutError = FString::Printf(
				TEXT("Enum entry '%s' does not fit Niagara's int32 enum storage."),
				*ResolvedName);
			return false;
		}
		AppendBytes(static_cast<int32>(ResolvedValue), OutBytes);
		return true;
	}

	if (Type == FNiagaraTypeDefinition::GetFloatDef())
	{
		double V = 0.0;
		if (!AsFiniteNumber(Value, V))
		{
			OutError = TEXT("value must be a finite number for float inputs.");
			return false;
		}
		AppendBytes(static_cast<float>(V), OutBytes);
		return true;
	}
	if (Type == FNiagaraTypeDefinition::GetIntDef())
	{
		double V = 0.0;
		if (!AsFiniteNumber(Value, V)
			|| FMath::FloorToDouble(V) != V
			|| V < static_cast<double>(MIN_int32)
			|| V > static_cast<double>(MAX_int32))
		{
			OutError = TEXT("value must be a whole number within int32 range for int inputs.");
			return false;
		}
		AppendBytes(static_cast<int32>(V), OutBytes);
		return true;
	}
	if (Type == FNiagaraTypeDefinition::GetBoolDef())
	{
		bool bV = false;
		if (!Value->TryGetBool(bV))
		{
			OutError = TEXT("value must be a boolean for bool inputs.");
			return false;
		}
		// FNiagaraBool rather than a raw byte: the VM encodes true as INDEX_NONE, and a naive 1 would
		// produce a value that fails FNiagaraBool::IsValid.
		FNiagaraBool Typed;
		Typed.SetValue(bV);
		AppendBytes(Typed, OutBytes);
		return true;
	}
	if (Type == FNiagaraTypeDefinition::GetVec2Def())
	{
		const TSharedPtr<FJsonObject>* Object = AsObject(Value);
		double X = 0.0, Y = 0.0;
		if (!Object
			|| !ReadFiniteNumber(*Object, TEXT("x"), X)
			|| !ReadFiniteNumber(*Object, TEXT("y"), Y))
		{
			OutError = TEXT("value must be an object with finite x and y for vec2 inputs.");
			return false;
		}
		AppendBytes(FVector2f(static_cast<float>(X), static_cast<float>(Y)), OutBytes);
		return true;
	}
	if (Type == FNiagaraTypeDefinition::GetVec3Def() || Type == FNiagaraTypeDefinition::GetPositionDef())
	{
		const TSharedPtr<FJsonObject>* Object = AsObject(Value);
		double X = 0.0, Y = 0.0, Z = 0.0;
		if (!Object
			|| !ReadFiniteNumber(*Object, TEXT("x"), X)
			|| !ReadFiniteNumber(*Object, TEXT("y"), Y)
			|| !ReadFiniteNumber(*Object, TEXT("z"), Z))
		{
			OutError = TEXT("value must be an object with finite x, y and z for vec3 and position inputs.");
			return false;
		}
		AppendBytes(
			FVector3f(static_cast<float>(X), static_cast<float>(Y), static_cast<float>(Z)),
			OutBytes);
		return true;
	}
	if (Type == FNiagaraTypeDefinition::GetVec4Def())
	{
		const TSharedPtr<FJsonObject>* Object = AsObject(Value);
		double X = 0.0, Y = 0.0, Z = 0.0, W = 0.0;
		if (!Object
			|| !ReadFiniteNumber(*Object, TEXT("x"), X)
			|| !ReadFiniteNumber(*Object, TEXT("y"), Y)
			|| !ReadFiniteNumber(*Object, TEXT("z"), Z)
			|| !ReadFiniteNumber(*Object, TEXT("w"), W))
		{
			OutError = TEXT("value must be an object with finite x, y, z and w for vec4 inputs.");
			return false;
		}
		AppendBytes(
			FVector4f(
				static_cast<float>(X), static_cast<float>(Y),
				static_cast<float>(Z), static_cast<float>(W)),
			OutBytes);
		return true;
	}
	if (Type == FNiagaraTypeDefinition::GetQuatDef())
	{
		const TSharedPtr<FJsonObject>* Object = AsObject(Value);
		double X = 0.0, Y = 0.0, Z = 0.0, W = 0.0;
		if (!Object
			|| !ReadFiniteNumber(*Object, TEXT("x"), X)
			|| !ReadFiniteNumber(*Object, TEXT("y"), Y)
			|| !ReadFiniteNumber(*Object, TEXT("z"), Z)
			|| !ReadFiniteNumber(*Object, TEXT("w"), W))
		{
			OutError = TEXT("value must be an object with finite x, y, z and w for quat inputs.");
			return false;
		}
		// Not normalized on the caller's behalf: silently changing the numbers they sent would make the
		// applied value disagree with the request, and an unnormalized quat is a request worth rejecting
		// visibly instead.
		const FQuat4f Typed(
			static_cast<float>(X), static_cast<float>(Y),
			static_cast<float>(Z), static_cast<float>(W));
		if (!FMath::IsNearlyEqual(Typed.SizeSquared(), 1.0f, UE_KINDA_SMALL_NUMBER))
		{
			OutError = TEXT("value must be a normalized quaternion for quat inputs.");
			return false;
		}
		AppendBytes(Typed, OutBytes);
		return true;
	}
	if (Type == FNiagaraTypeDefinition::GetColorDef())
	{
		const TSharedPtr<FJsonObject>* Object = AsObject(Value);
		double R = 0.0, G = 0.0, B = 0.0, A = 1.0;
		if (!Object
			|| !ReadFiniteNumber(*Object, TEXT("r"), R)
			|| !ReadFiniteNumber(*Object, TEXT("g"), G)
			|| !ReadFiniteNumber(*Object, TEXT("b"), B))
		{
			OutError = TEXT("value must be an object with finite r, g and b (a optional) for color inputs.");
			return false;
		}
		// Alpha is optional, but a supplied alpha still has to be a real number.
		if ((*Object)->HasField(TEXT("a")) && !ReadFiniteNumber(*Object, TEXT("a"), A))
		{
			OutError = TEXT("value.a must be a finite number when present.");
			return false;
		}
		AppendBytes(
			FLinearColor(
				static_cast<float>(R), static_cast<float>(G),
				static_cast<float>(B), static_cast<float>(A)),
			OutBytes);
		return true;
	}

	OutError = FString::Printf(
		TEXT("Type '%s' cannot be written. Writable types: %s."),
		*Type.GetName(),
		*FString::Join(GetWritableTypeNames(), TEXT(", ")));
	return false;
}
}
