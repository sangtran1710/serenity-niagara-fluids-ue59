#include "VFXForgeNiagaraPropertyCodec.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Math/Color.h"
#include "Math/Vector.h"
#include "Math/Vector2D.h"
#include "Math/Vector4.h"
#include "UObject/Class.h"
#include "UObject/EnumProperty.h"
#include "UObject/UnrealType.h"

namespace VFXForgeNiagaraPropertyCodec
{
namespace
{
/** Struct type names this codec knows how to spell, keyed by the name UStruct reports. */
const TCHAR* const StructVector2 = TEXT("Vector2D");
const TCHAR* const StructVector2f = TEXT("Vector2f");
const TCHAR* const StructVector = TEXT("Vector");
const TCHAR* const StructVector3f = TEXT("Vector3f");
const TCHAR* const StructVector4 = TEXT("Vector4");
const TCHAR* const StructVector4f = TEXT("Vector4f");
const TCHAR* const StructLinearColor = TEXT("LinearColor");

/**
 * The enum behind a property, whether it is a true UEnum property or a byte property with an enum.
 *
 * Engine code declares enum-valued UPROPERTYs both ways depending on age, and a renderer carries both
 * kinds, so a codec that handled only FEnumProperty would silently drop half of them.
 */
const UEnum* GetEnum(const FProperty& Property)
{
	if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(&Property))
	{
		return EnumProperty->GetEnum();
	}
	if (const FByteProperty* ByteProperty = CastField<FByteProperty>(&Property))
	{
		return ByteProperty->Enum;
	}
	return nullptr;
}

/** Reads the current enum entry as an integer, for either declaration form. */
int64 GetEnumValue(const FProperty& Property, const void* Container)
{
	const void* ValuePtr = Property.ContainerPtrToValuePtr<void>(Container);
	if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(&Property))
	{
		return EnumProperty->GetUnderlyingProperty()->GetSignedIntPropertyValue(ValuePtr);
	}
	if (const FByteProperty* ByteProperty = CastField<FByteProperty>(&Property))
	{
		return static_cast<int64>(ByteProperty->GetPropertyValue(ValuePtr));
	}
	return 0;
}

void SetEnumValue(const FProperty& Property, void* Container, const int64 Value)
{
	void* ValuePtr = Property.ContainerPtrToValuePtr<void>(Container);
	if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(&Property))
	{
		EnumProperty->GetUnderlyingProperty()->SetIntPropertyValue(ValuePtr, Value);
		return;
	}
	if (const FByteProperty* ByteProperty = CastField<FByteProperty>(&Property))
	{
		ByteProperty->SetPropertyValue(ValuePtr, static_cast<uint8>(Value));
	}
}

/** The struct type name, or empty when the property is not a struct this codec handles. */
FString GetStructTypeName(const FProperty& Property)
{
	const FStructProperty* StructProperty = CastField<FStructProperty>(&Property);
	if (!StructProperty || !StructProperty->Struct)
	{
		return FString();
	}

	const FString Name = StructProperty->Struct->GetName();
	if (Name == StructVector2 || Name == StructVector2f)
	{
		return TEXT("vec2");
	}
	if (Name == StructVector || Name == StructVector3f)
	{
		return TEXT("vec3");
	}
	if (Name == StructVector4 || Name == StructVector4f)
	{
		return TEXT("vec4");
	}
	if (Name == StructLinearColor)
	{
		return TEXT("color");
	}
	return FString();
}

/**
 * Reads a struct property's components as doubles.
 *
 * Niagara mixes the float variants (FVector3f) and the double ones (FVector) across renderer classes, so
 * the component width is read from the struct name rather than assumed. Everything is handled as double
 * in JSON; the narrowing back to float happens in WriteStructComponents.
 */
bool ReadStructComponents(
	const FStructProperty& Property,
	const void* Container,
	TArray<double>& OutComponents)
{
	const void* ValuePtr = Property.ContainerPtrToValuePtr<void>(Container);
	const FString Name = Property.Struct->GetName();

	if (Name == StructVector2)
	{
		const FVector2D& V = *static_cast<const FVector2D*>(ValuePtr);
		OutComponents = { V.X, V.Y };
		return true;
	}
	if (Name == StructVector2f)
	{
		const FVector2f& V = *static_cast<const FVector2f*>(ValuePtr);
		OutComponents = { V.X, V.Y };
		return true;
	}
	if (Name == StructVector)
	{
		const FVector& V = *static_cast<const FVector*>(ValuePtr);
		OutComponents = { V.X, V.Y, V.Z };
		return true;
	}
	if (Name == StructVector3f)
	{
		const FVector3f& V = *static_cast<const FVector3f*>(ValuePtr);
		OutComponents = { V.X, V.Y, V.Z };
		return true;
	}
	if (Name == StructVector4)
	{
		const FVector4& V = *static_cast<const FVector4*>(ValuePtr);
		OutComponents = { V.X, V.Y, V.Z, V.W };
		return true;
	}
	if (Name == StructVector4f)
	{
		const FVector4f& V = *static_cast<const FVector4f*>(ValuePtr);
		OutComponents = { V.X, V.Y, V.Z, V.W };
		return true;
	}
	if (Name == StructLinearColor)
	{
		const FLinearColor& C = *static_cast<const FLinearColor*>(ValuePtr);
		OutComponents = { C.R, C.G, C.B, C.A };
		return true;
	}
	return false;
}

void WriteStructComponents(
	const FStructProperty& Property,
	void* Container,
	const TArray<double>& Components)
{
	void* ValuePtr = Property.ContainerPtrToValuePtr<void>(Container);
	const FString Name = Property.Struct->GetName();

	if (Name == StructVector2)
	{
		*static_cast<FVector2D*>(ValuePtr) = FVector2D(Components[0], Components[1]);
	}
	else if (Name == StructVector2f)
	{
		*static_cast<FVector2f*>(ValuePtr) =
			FVector2f(static_cast<float>(Components[0]), static_cast<float>(Components[1]));
	}
	else if (Name == StructVector)
	{
		*static_cast<FVector*>(ValuePtr) = FVector(Components[0], Components[1], Components[2]);
	}
	else if (Name == StructVector3f)
	{
		*static_cast<FVector3f*>(ValuePtr) = FVector3f(
			static_cast<float>(Components[0]),
			static_cast<float>(Components[1]),
			static_cast<float>(Components[2]));
	}
	else if (Name == StructVector4)
	{
		*static_cast<FVector4*>(ValuePtr) =
			FVector4(Components[0], Components[1], Components[2], Components[3]);
	}
	else if (Name == StructVector4f)
	{
		*static_cast<FVector4f*>(ValuePtr) = FVector4f(
			static_cast<float>(Components[0]),
			static_cast<float>(Components[1]),
			static_cast<float>(Components[2]),
			static_cast<float>(Components[3]));
	}
	else if (Name == StructLinearColor)
	{
		*static_cast<FLinearColor*>(ValuePtr) = FLinearColor(
			static_cast<float>(Components[0]),
			static_cast<float>(Components[1]),
			static_cast<float>(Components[2]),
			static_cast<float>(Components[3]));
	}
}

/** The component field names a vector or colour value is spelled with, in order. */
const TArray<FString>& GetComponentFields(const FString& TypeName)
{
	static const TArray<FString> Vec2 = { TEXT("x"), TEXT("y") };
	static const TArray<FString> Vec3 = { TEXT("x"), TEXT("y"), TEXT("z") };
	static const TArray<FString> Vec4 = { TEXT("x"), TEXT("y"), TEXT("z"), TEXT("w") };
	static const TArray<FString> Color = { TEXT("r"), TEXT("g"), TEXT("b"), TEXT("a") };
	static const TArray<FString> None;

	if (TypeName == TEXT("vec2")) return Vec2;
	if (TypeName == TEXT("vec3")) return Vec3;
	if (TypeName == TEXT("vec4")) return Vec4;
	if (TypeName == TEXT("color")) return Color;
	return None;
}

/** Reads one component, rejecting NaN and infinity before they can reach an asset. */
bool ReadComponent(const FJsonObject& Object, const FString& Field, double& OutValue, FString& OutError)
{
	if (!Object.TryGetNumberField(Field, OutValue))
	{
		OutError = FString::Printf(TEXT("value.%s is required and must be a number."), *Field);
		return false;
	}
	if (!FMath::IsFinite(OutValue))
	{
		OutError = FString::Printf(TEXT("value.%s must be finite."), *Field);
		return false;
	}
	return true;
}
} // namespace

FString GetTypeName(const FProperty& Property)
{
	// Enum first: an enum declared as a byte property is also an FByteProperty, and reporting it as int
	// would invite a caller to write a number the enum has no entry for.
	if (GetEnum(Property))
	{
		return TEXT("enum");
	}
	if (CastField<FBoolProperty>(&Property))
	{
		return TEXT("bool");
	}
	if (CastField<FFloatProperty>(&Property) || CastField<FDoubleProperty>(&Property))
	{
		return TEXT("float");
	}
	if (CastField<FIntProperty>(&Property)
		|| CastField<FUInt32Property>(&Property)
		|| CastField<FByteProperty>(&Property))
	{
		return TEXT("int");
	}
	if (CastField<FNameProperty>(&Property) || CastField<FStrProperty>(&Property))
	{
		return TEXT("string");
	}
	if (CastField<FObjectPropertyBase>(&Property))
	{
		return TEXT("asset");
	}
	return GetStructTypeName(Property);
}

TSharedRef<FJsonValue> ExportValue(
	const FProperty& Property,
	const void* Container,
	bool& bOutSupported)
{
	bOutSupported = false;
	const FString TypeName = GetTypeName(Property);
	if (TypeName.IsEmpty() || !Container)
	{
		return MakeShared<FJsonValueNull>();
	}

	bOutSupported = true;

	if (TypeName == TEXT("enum"))
	{
		const UEnum* Enum = GetEnum(Property);
		const int64 Value = GetEnumValue(Property, Container);
		// The entry name, not the number: a caller writing the value back should not have to know the
		// numeric order, which is not part of the enum's contract.
		const FString Name = Enum->GetNameStringByValue(Value);
		return MakeShared<FJsonValueString>(Name.IsEmpty() ? FString::Printf(TEXT("%lld"), Value) : Name);
	}
	if (TypeName == TEXT("bool"))
	{
		const FBoolProperty* BoolProperty = CastField<FBoolProperty>(&Property);
		return MakeShared<FJsonValueBoolean>(
			BoolProperty->GetPropertyValue_InContainer(Container));
	}
	if (TypeName == TEXT("float"))
	{
		if (const FFloatProperty* FloatProperty = CastField<FFloatProperty>(&Property))
		{
			return MakeShared<FJsonValueNumber>(FloatProperty->GetPropertyValue_InContainer(Container));
		}
		const FDoubleProperty* DoubleProperty = CastField<FDoubleProperty>(&Property);
		return MakeShared<FJsonValueNumber>(DoubleProperty->GetPropertyValue_InContainer(Container));
	}
	if (TypeName == TEXT("int"))
	{
		const FNumericProperty* Numeric = CastField<FNumericProperty>(&Property);
		return MakeShared<FJsonValueNumber>(static_cast<double>(
			Numeric->GetSignedIntPropertyValue(Property.ContainerPtrToValuePtr<void>(Container))));
	}
	if (TypeName == TEXT("string"))
	{
		if (const FNameProperty* NameProperty = CastField<FNameProperty>(&Property))
		{
			return MakeShared<FJsonValueString>(
				NameProperty->GetPropertyValue_InContainer(Container).ToString());
		}
		const FStrProperty* StrProperty = CastField<FStrProperty>(&Property);
		return MakeShared<FJsonValueString>(StrProperty->GetPropertyValue_InContainer(Container));
	}
	if (TypeName == TEXT("asset"))
	{
		const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(&Property);
		const UObject* Value = ObjectProperty->GetObjectPropertyValue_InContainer(Container);
		// An unset reference is reported as an empty string rather than null, so a caller can hand the
		// value straight back to clear the reference without special-casing.
		return MakeShared<FJsonValueString>(Value ? Value->GetPathName() : FString());
	}

	const FStructProperty* StructProperty = CastField<FStructProperty>(&Property);
	TArray<double> Components;
	if (!StructProperty || !ReadStructComponents(*StructProperty, Container, Components))
	{
		bOutSupported = false;
		return MakeShared<FJsonValueNull>();
	}

	const TArray<FString>& Fields = GetComponentFields(TypeName);
	TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
	for (int32 Index = 0; Index < Fields.Num() && Index < Components.Num(); ++Index)
	{
		Object->SetNumberField(Fields[Index], Components[Index]);
	}
	return MakeShared<FJsonValueObject>(Object);
}

TSharedPtr<FJsonObject> DescribeConstraints(const FProperty& Property)
{
	if (const UEnum* Enum = GetEnum(Property))
	{
		TSharedRef<FJsonObject> Constraints = MakeShared<FJsonObject>();
		Constraints->SetStringField(TEXT("enum_name"), Enum->GetName());

		TArray<TSharedPtr<FJsonValue>> Entries;
		// NumEnums includes the generated _MAX sentinel, which is not a value anyone should write.
		const int32 EntryCount = Enum->NumEnums() > 0 ? Enum->NumEnums() - 1 : 0;
		for (int32 Index = 0; Index < EntryCount; ++Index)
		{
			if (Enum->HasMetaData(TEXT("Hidden"), Index))
			{
				continue;
			}
			Entries.Add(MakeShared<FJsonValueString>(Enum->GetNameStringByIndex(Index)));
		}
		Constraints->SetArrayField(TEXT("enum_values"), Entries);
		return Constraints;
	}

	if (const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(&Property))
	{
		TSharedRef<FJsonObject> Constraints = MakeShared<FJsonObject>();
		Constraints->SetStringField(
			TEXT("asset_class"),
			ObjectProperty->PropertyClass ? ObjectProperty->PropertyClass->GetName() : FString());
		return Constraints;
	}

	return nullptr;
}

bool ImportValue(
	const FProperty& Property,
	const TSharedPtr<FJsonValue>& Value,
	void* Container,
	FString& OutError)
{
	const FString TypeName = GetTypeName(Property);
	if (TypeName.IsEmpty())
	{
		OutError = FString::Printf(
			TEXT("Property %s is of a type this tool cannot write (%s)."),
			*Property.GetName(),
			*Property.GetCPPType());
		return false;
	}
	if (!Value.IsValid() || !Container)
	{
		OutError = TEXT("value is required.");
		return false;
	}

	if (TypeName == TEXT("enum"))
	{
		const UEnum* Enum = GetEnum(Property);
		FString EntryName;
		if (!Value->TryGetString(EntryName) || EntryName.IsEmpty())
		{
			OutError = FString::Printf(
				TEXT("value must be the name of a %s entry, as a string."),
				*Enum->GetName());
			return false;
		}
		// Looked up by name only. Accepting a raw number here would let a caller store an integer the
		// enum has no entry for, which the editor would then display as garbage.
		const int64 Resolved = Enum->GetValueByNameString(EntryName);
		if (Resolved == INDEX_NONE)
		{
			OutError = FString::Printf(
				TEXT("%s is not an entry of %s."),
				*EntryName,
				*Enum->GetName());
			return false;
		}
		SetEnumValue(Property, Container, Resolved);
		return true;
	}

	if (TypeName == TEXT("bool"))
	{
		bool bValue = false;
		if (!Value->TryGetBool(bValue))
		{
			OutError = TEXT("value must be a boolean.");
			return false;
		}
		CastField<FBoolProperty>(&Property)->SetPropertyValue_InContainer(Container, bValue);
		return true;
	}

	if (TypeName == TEXT("float"))
	{
		double Number = 0.0;
		if (!Value->TryGetNumber(Number) || !FMath::IsFinite(Number))
		{
			OutError = TEXT("value must be a finite number.");
			return false;
		}
		if (const FFloatProperty* FloatProperty = CastField<FFloatProperty>(&Property))
		{
			FloatProperty->SetPropertyValue_InContainer(Container, static_cast<float>(Number));
			return true;
		}
		CastField<FDoubleProperty>(&Property)->SetPropertyValue_InContainer(Container, Number);
		return true;
	}

	if (TypeName == TEXT("int"))
	{
		double Number = 0.0;
		if (!Value->TryGetNumber(Number) || !FMath::IsFinite(Number))
		{
			OutError = TEXT("value must be a finite number.");
			return false;
		}
		if (FMath::FloorToDouble(Number) != Number)
		{
			OutError = TEXT("value must be a whole number.");
			return false;
		}

		const FNumericProperty* Numeric = CastField<FNumericProperty>(&Property);
		void* ValuePtr = Property.ContainerPtrToValuePtr<void>(Container);
		// Range is checked against the declared width rather than int32 across the board: a uint32
		// property accepts values an int32 cannot hold, and a uint8 rejects values int32 can.
		if (CastField<FUInt32Property>(&Property))
		{
			if (Number < 0.0 || Number > static_cast<double>(MAX_uint32))
			{
				OutError = TEXT("value must be within uint32 range.");
				return false;
			}
			Numeric->SetIntPropertyValue(ValuePtr, static_cast<uint64>(Number));
			return true;
		}
		if (CastField<FByteProperty>(&Property))
		{
			if (Number < 0.0 || Number > static_cast<double>(MAX_uint8))
			{
				OutError = TEXT("value must be within 0-255.");
				return false;
			}
			Numeric->SetIntPropertyValue(ValuePtr, static_cast<uint64>(Number));
			return true;
		}
		if (Number < static_cast<double>(MIN_int32) || Number > static_cast<double>(MAX_int32))
		{
			OutError = TEXT("value must be within int32 range.");
			return false;
		}
		Numeric->SetIntPropertyValue(ValuePtr, static_cast<int64>(Number));
		return true;
	}

	if (TypeName == TEXT("string"))
	{
		FString Text;
		if (!Value->TryGetString(Text))
		{
			OutError = TEXT("value must be a string.");
			return false;
		}
		if (const FNameProperty* NameProperty = CastField<FNameProperty>(&Property))
		{
			NameProperty->SetPropertyValue_InContainer(Container, FName(*Text));
			return true;
		}
		CastField<FStrProperty>(&Property)->SetPropertyValue_InContainer(Container, Text);
		return true;
	}

	if (TypeName == TEXT("asset"))
	{
		const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(&Property);
		FString Path;
		if (!Value->TryGetString(Path))
		{
			OutError = TEXT("value must be an asset path string, or an empty string to clear the reference.");
			return false;
		}
		if (Path.IsEmpty())
		{
			ObjectProperty->SetObjectPropertyValue_InContainer(Container, nullptr);
			return true;
		}

		UClass* const RequiredClass = ObjectProperty->PropertyClass;
		UObject* Loaded = StaticLoadObject(RequiredClass ? RequiredClass : UObject::StaticClass(), nullptr, *Path);
		if (!Loaded)
		{
			OutError = FString::Printf(TEXT("Could not load %s at %s."),
				RequiredClass ? *RequiredClass->GetName() : TEXT("asset"),
				*Path);
			return false;
		}
		// StaticLoadObject already filtered by class, but an asset of a subclass-incompatible type could
		// still resolve through a redirector, and assigning one would corrupt the property.
		if (RequiredClass && !Loaded->IsA(RequiredClass))
		{
			OutError = FString::Printf(
				TEXT("%s is a %s, but this property requires a %s."),
				*Path,
				*Loaded->GetClass()->GetName(),
				*RequiredClass->GetName());
			return false;
		}
		ObjectProperty->SetObjectPropertyValue_InContainer(Container, Loaded);
		return true;
	}

	const FStructProperty* StructProperty = CastField<FStructProperty>(&Property);
	const TArray<FString>& Fields = GetComponentFields(TypeName);
	if (!StructProperty || Fields.Num() == 0)
	{
		OutError = FString::Printf(
			TEXT("Property %s is of a type this tool cannot write."),
			*Property.GetName());
		return false;
	}

	const TSharedPtr<FJsonObject>* Object = nullptr;
	if (!Value->TryGetObject(Object) || !Object || !Object->IsValid())
	{
		OutError = FString::Printf(
			TEXT("value must be an object with %s fields."),
			*FString::Join(Fields, TEXT(", ")));
		return false;
	}

	// Every component is required rather than defaulted. A partially specified vector would silently
    for (const auto& Pair : (*Object)->Values)
        if (!Fields.Contains(FString(*Pair.Key))) { OutError = TEXT("Undeclared property value component: ") + FString(*Pair.Key); return false; }
	// zero the components the caller omitted, which reads as the tool corrupting the value.
	TArray<double> Components;
	Components.Reserve(Fields.Num());
	for (const FString& Field : Fields)
	{
		double Component = 0.0;
		if (!ReadComponent(**Object, Field, Component, OutError))
		{
			return false;
		}
		Components.Add(Component);
	}

	WriteStructComponents(*StructProperty, Container, Components);
	return true;
}
} // namespace VFXForgeNiagaraPropertyCodec
