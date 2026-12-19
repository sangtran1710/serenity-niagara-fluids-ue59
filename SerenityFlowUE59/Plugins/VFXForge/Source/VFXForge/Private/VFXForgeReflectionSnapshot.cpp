#include "VFXForgeReflectionSnapshot.h"

#include "Curves/RichCurve.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "NiagaraTypes.h"
#include "UObject/Class.h"
#include "UObject/EnumProperty.h"
#include "UObject/PropertyOptional.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/UnrealType.h"

namespace VFXForgeReflectionSnapshot
{
namespace
{
TSharedRef<FJsonValue> Truncated(FStats& Stats, const FString& Reason)
{
	++Stats.TruncatedValues;
	TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
	Object->SetBoolField(TEXT("truncated"), true);
	Object->SetStringField(TEXT("reason"), Reason);
	return MakeShared<FJsonValueObject>(Object);
}

FString EnumName(const UEnum* Enum, const int64 Value)
{
	if (!Enum)
	{
		return FString::Printf(TEXT("%lld"), Value);
	}
	const FString Name = Enum->GetNameStringByValue(Value);
	return Name.IsEmpty() ? FString::Printf(TEXT("%lld"), Value) : Name;
}

TSharedRef<FJsonValue> EnumValue(const UEnum* Enum, const int64 Value)
{
	TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
	Object->SetStringField(TEXT("name"), EnumName(Enum, Value));
	Object->SetNumberField(TEXT("value"), static_cast<double>(Value));
	return MakeShared<FJsonValueObject>(Object);
}

TSharedRef<FJsonValue> ObjectReference(const UObject* Object)
{
	if (!Object)
	{
		return MakeShared<FJsonValueNull>();
	}
	TSharedRef<FJsonObject> Reference = MakeShared<FJsonObject>();
	Reference->SetStringField(TEXT("object_path"), Object->GetPathName());
	Reference->SetStringField(TEXT("class"), Object->GetClass()->GetName());
	Reference->SetStringField(TEXT("class_path"), Object->GetClass()->GetPathName());
	return MakeShared<FJsonValueObject>(Reference);
}

TSharedRef<FJsonValue> RichCurveValue(const FRichCurve& Curve)
{
	TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
	Object->SetNumberField(TEXT("default_value"), Curve.GetDefaultValue());
	Object->SetStringField(
		TEXT("pre_infinity_extrapolation"),
		EnumName(StaticEnum<ERichCurveExtrapolation>(), Curve.PreInfinityExtrap));
	Object->SetStringField(
		TEXT("post_infinity_extrapolation"),
		EnumName(StaticEnum<ERichCurveExtrapolation>(), Curve.PostInfinityExtrap));

	TArray<TSharedPtr<FJsonValue>> Keys;
	for (const FRichCurveKey& Key : Curve.GetConstRefOfKeys())
	{
		TSharedRef<FJsonObject> KeyObject = MakeShared<FJsonObject>();
		KeyObject->SetNumberField(TEXT("time"), Key.Time);
		KeyObject->SetNumberField(TEXT("value"), Key.Value);
		KeyObject->SetStringField(TEXT("interp_mode"), EnumName(StaticEnum<ERichCurveInterpMode>(), Key.InterpMode));
		KeyObject->SetStringField(TEXT("tangent_mode"), EnumName(StaticEnum<ERichCurveTangentMode>(), Key.TangentMode));
		KeyObject->SetStringField(TEXT("tangent_weight_mode"), EnumName(StaticEnum<ERichCurveTangentWeightMode>(), Key.TangentWeightMode));
		KeyObject->SetNumberField(TEXT("arrive_tangent"), Key.ArriveTangent);
		KeyObject->SetNumberField(TEXT("arrive_tangent_weight"), Key.ArriveTangentWeight);
		KeyObject->SetNumberField(TEXT("leave_tangent"), Key.LeaveTangent);
		KeyObject->SetNumberField(TEXT("leave_tangent_weight"), Key.LeaveTangentWeight);
		Keys.Add(MakeShared<FJsonValueObject>(KeyObject));
	}
	Object->SetNumberField(TEXT("key_count"), Keys.Num());
	Object->SetArrayField(TEXT("keys"), Keys);
	return MakeShared<FJsonValueObject>(Object);
}

TSharedRef<FJsonValue> SnapshotValue(
	const FProperty& Property,
	const void* ValuePtr,
	const FOptions& Options,
	FStats& Stats,
	const int32 Depth);

TSharedRef<FJsonObject> SnapshotFields(
	const UStruct& Struct,
	const void* StructData,
	const FOptions& Options,
	FStats& Stats,
	const int32 Depth)
{
	TSharedRef<FJsonObject> Fields = MakeShared<FJsonObject>();
	if (!StructData)
	{
		return Fields;
	}

	for (TFieldIterator<FProperty> It(&Struct, EFieldIteratorFlags::IncludeSuper); It; ++It)
	{
		const FProperty* Property = *It;
		if (!Property)
		{
			continue;
		}
		if (!Options.bIncludeDeprecated
			&& (Property->HasAnyPropertyFlags(CPF_Deprecated) || Property->GetName().EndsWith(TEXT("_DEPRECATED"))))
		{
			continue;
		}
		if (!Options.bIncludeTransient && Property->HasAnyPropertyFlags(CPF_Transient))
		{
			continue;
		}
		if (Options.bEditableOnly && !Property->HasAnyPropertyFlags(CPF_Edit))
		{
			continue;
		}

		++Stats.PropertiesVisited;
		const void* ValuePtr = Property->ContainerPtrToValuePtr<void>(StructData);
		Fields->SetField(Property->GetName(), SnapshotValue(*Property, ValuePtr, Options, Stats, Depth + 1));
		++Stats.PropertiesSerialized;
	}
	return Fields;
}

TSharedRef<FJsonValue> SnapshotValue(
	const FProperty& Property,
	const void* ValuePtr,
	const FOptions& Options,
	FStats& Stats,
	const int32 Depth)
{
	if (!ValuePtr)
	{
		return MakeShared<FJsonValueNull>();
	}
	if (Depth > Options.MaxDepth)
	{
		return Truncated(Stats, FString::Printf(TEXT("Maximum reflection depth %d reached."), Options.MaxDepth));
	}

	if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(&Property))
	{
		const int64 Value = EnumProperty->GetUnderlyingProperty()->GetSignedIntPropertyValue(ValuePtr);
		return EnumValue(EnumProperty->GetEnum(), Value);
	}
	if (const FByteProperty* ByteProperty = CastField<FByteProperty>(&Property); ByteProperty && ByteProperty->Enum)
	{
		return EnumValue(ByteProperty->Enum, ByteProperty->GetPropertyValue(ValuePtr));
	}
	if (const FBoolProperty* BoolProperty = CastField<FBoolProperty>(&Property))
	{
		return MakeShared<FJsonValueBoolean>(BoolProperty->GetPropertyValue(ValuePtr));
	}
	if (const FNumericProperty* Numeric = CastField<FNumericProperty>(&Property))
	{
		if (Numeric->IsFloatingPoint())
		{
			return MakeShared<FJsonValueNumber>(Numeric->GetFloatingPointPropertyValue(ValuePtr));
		}
		const bool bUnsigned = CastField<FByteProperty>(&Property)
			|| CastField<FUInt16Property>(&Property)
			|| CastField<FUInt32Property>(&Property)
			|| CastField<FUInt64Property>(&Property);
		const double Value = bUnsigned
			? static_cast<double>(Numeric->GetUnsignedIntPropertyValue(ValuePtr))
			: static_cast<double>(Numeric->GetSignedIntPropertyValue(ValuePtr));
		return MakeShared<FJsonValueNumber>(Value);
	}
	if (const FNameProperty* NameProperty = CastField<FNameProperty>(&Property))
	{
		return MakeShared<FJsonValueString>(NameProperty->GetPropertyValue(ValuePtr).ToString());
	}
	if (const FStrProperty* StringProperty = CastField<FStrProperty>(&Property))
	{
		return MakeShared<FJsonValueString>(StringProperty->GetPropertyValue(ValuePtr));
	}
	if (const FTextProperty* TextProperty = CastField<FTextProperty>(&Property))
	{
		return MakeShared<FJsonValueString>(TextProperty->GetPropertyValue(ValuePtr).ToString());
	}
	if (const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(&Property))
	{
		return ObjectReference(ObjectProperty->GetObjectPropertyValue(ValuePtr));
	}
	if (const FSoftObjectProperty* SoftProperty = CastField<FSoftObjectProperty>(&Property))
	{
		const FSoftObjectPtr Value = SoftProperty->GetPropertyValue(ValuePtr);
		return MakeShared<FJsonValueString>(Value.ToSoftObjectPath().ToString());
	}
	if (const FStructProperty* StructProperty = CastField<FStructProperty>(&Property))
	{
		if (StructProperty->Struct == FRichCurve::StaticStruct())
		{
			return RichCurveValue(*static_cast<const FRichCurve*>(ValuePtr));
		}
		if (StructProperty->Struct->IsChildOf(FNiagaraVariableBase::StaticStruct()))
		{
			const FNiagaraVariableBase& Variable = *static_cast<const FNiagaraVariableBase*>(ValuePtr);
			TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
			Object->SetStringField(TEXT("name"), Variable.GetName().ToString());
			Object->SetStringField(TEXT("type"), Variable.GetType().GetName());
			return MakeShared<FJsonValueObject>(Object);
		}
		TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetStringField(TEXT("struct_type"), StructProperty->Struct->GetName());
		Object->SetObjectField(TEXT("fields"), SnapshotFields(*StructProperty->Struct, ValuePtr, Options, Stats, Depth));
		return MakeShared<FJsonValueObject>(Object);
	}
	if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(&Property))
	{
		FScriptArrayHelper Helper(ArrayProperty, ValuePtr);
		const int32 Count = FMath::Min(Helper.Num(), Options.MaxContainerEntries);
		TArray<TSharedPtr<FJsonValue>> Values;
		Values.Reserve(Count);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Values.Add(SnapshotValue(*ArrayProperty->Inner, Helper.GetRawPtr(Index), Options, Stats, Depth + 1));
		}
		if (Count < Helper.Num())
		{
			Values.Add(Truncated(Stats, FString::Printf(TEXT("Array has %d entries; cap is %d."), Helper.Num(), Options.MaxContainerEntries)));
		}
		return MakeShared<FJsonValueArray>(Values);
	}
	if (const FSetProperty* SetProperty = CastField<FSetProperty>(&Property))
	{
		FScriptSetHelper Helper(SetProperty, ValuePtr);
		TArray<TSharedPtr<FJsonValue>> Values;
		int32 Added = 0;
		for (int32 Index = 0; Index < Helper.GetMaxIndex() && Added < Options.MaxContainerEntries; ++Index)
		{
			if (!Helper.IsValidIndex(Index))
			{
				continue;
			}
			Values.Add(SnapshotValue(*SetProperty->ElementProp, Helper.GetElementPtr(Index), Options, Stats, Depth + 1));
			++Added;
		}
		if (Added < Helper.Num())
		{
			Values.Add(Truncated(Stats, FString::Printf(TEXT("Set has %d entries; cap is %d."), Helper.Num(), Options.MaxContainerEntries)));
		}
		return MakeShared<FJsonValueArray>(Values);
	}
	if (const FMapProperty* MapProperty = CastField<FMapProperty>(&Property))
	{
		FScriptMapHelper Helper(MapProperty, ValuePtr);
		TArray<TSharedPtr<FJsonValue>> Values;
		int32 Added = 0;
		for (int32 Index = 0; Index < Helper.GetMaxIndex() && Added < Options.MaxContainerEntries; ++Index)
		{
			if (!Helper.IsValidIndex(Index))
			{
				continue;
			}
			TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
			Entry->SetField(TEXT("key"), SnapshotValue(*MapProperty->KeyProp, Helper.GetKeyPtr(Index), Options, Stats, Depth + 1));
			Entry->SetField(TEXT("value"), SnapshotValue(*MapProperty->ValueProp, Helper.GetValuePtr(Index), Options, Stats, Depth + 1));
			Values.Add(MakeShared<FJsonValueObject>(Entry));
			++Added;
		}
		if (Added < Helper.Num())
		{
			Values.Add(Truncated(Stats, FString::Printf(TEXT("Map has %d entries; cap is %d."), Helper.Num(), Options.MaxContainerEntries)));
		}
		return MakeShared<FJsonValueArray>(Values);
	}
	if (const FOptionalProperty* OptionalProperty = CastField<FOptionalProperty>(&Property))
	{
		if (!OptionalProperty->IsSet(ValuePtr))
		{
			return MakeShared<FJsonValueNull>();
		}
		return SnapshotValue(*OptionalProperty->GetValueProperty(), OptionalProperty->GetValuePointerForRead(ValuePtr), Options, Stats, Depth + 1);
	}

	FString Exported;
	Property.ExportTextItem_Direct(Exported, ValuePtr, nullptr, nullptr, PPF_None);
	++Stats.ExportTextFallbacks;
	Stats.FallbackTypes.Add(Property.GetCPPType());
	TSharedRef<FJsonObject> Fallback = MakeShared<FJsonObject>();
	Fallback->SetStringField(TEXT("encoding"), TEXT("unreal_export_text"));
	Fallback->SetStringField(TEXT("type"), Property.GetCPPType());
	Fallback->SetStringField(TEXT("value"), Exported);
	return MakeShared<FJsonValueObject>(Fallback);
}
} // namespace

TSharedRef<FJsonObject> FStats::ToJson() const
{
	TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
	Object->SetNumberField(TEXT("properties_visited"), PropertiesVisited);
	Object->SetNumberField(TEXT("properties_serialized"), PropertiesSerialized);
	Object->SetNumberField(TEXT("export_text_fallbacks"), ExportTextFallbacks);
	Object->SetNumberField(TEXT("truncated_values"), TruncatedValues);
	TArray<TSharedPtr<FJsonValue>> Types;
	TArray<FString> SortedTypes = FallbackTypes.Array();
	SortedTypes.Sort();
	for (const FString& Type : SortedTypes)
	{
		Types.Add(MakeShared<FJsonValueString>(Type));
	}
	Object->SetArrayField(TEXT("fallback_types"), Types);
	Object->SetBoolField(TEXT("complete"), TruncatedValues == 0);
	return Object;
}

TSharedRef<FJsonObject> SnapshotObject(
	const UObject& Object,
	const FOptions& Options,
	FStats& InOutStats)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("object_path"), Object.GetPathName());
	Result->SetStringField(TEXT("class"), Object.GetClass()->GetName());
	Result->SetStringField(TEXT("class_path"), Object.GetClass()->GetPathName());
	Result->SetObjectField(TEXT("properties"), SnapshotFields(*Object.GetClass(), &Object, Options, InOutStats, 0));
	return Result;
}

TSharedRef<FJsonObject> SnapshotStruct(
	const UStruct& Struct,
	const void* StructData,
	const FOptions& Options,
	FStats& InOutStats)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("struct_type"), Struct.GetName());
	Result->SetObjectField(TEXT("properties"), SnapshotFields(Struct, StructData, Options, InOutStats, 0));
	return Result;
}

TSharedRef<FJsonValue> SnapshotProperty(
	const FProperty& Property,
	const void* Container,
	const FOptions& Options,
	FStats& InOutStats)
{
	++InOutStats.PropertiesVisited;
	const void* ValuePtr = Container ? Property.ContainerPtrToValuePtr<void>(Container) : nullptr;
	TSharedRef<FJsonValue> Value = SnapshotValue(Property, ValuePtr, Options, InOutStats, 0);
	++InOutStats.PropertiesSerialized;
	return Value;
}
} // namespace VFXForgeReflectionSnapshot
