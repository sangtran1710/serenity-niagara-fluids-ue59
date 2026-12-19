#pragma once

#include "NiagaraNodeParameterMapGet.h"
#include "EdGraph/EdGraphPin.h"
#include "UObject/UnrealType.h"

namespace VFXForgeNiagaraReadPin
{
// The engine's GetDefaultPin is not exported. Read its reflected GUID pairing,
// rather than guessing by pin order or display name.
inline UEdGraphPin* Default(UNiagaraNodeParameterMapGet* Node, const UEdGraphPin* Output)
{
	if (!Node || !Output) return nullptr;
	const FMapProperty* Property = FindFProperty<FMapProperty>(Node->GetClass(), TEXT("PinOutputToPinDefaultPersistentId"));
	const FStructProperty* Key = Property ? CastField<FStructProperty>(Property->KeyProp) : nullptr;
	const FStructProperty* Value = Property ? CastField<FStructProperty>(Property->ValueProp) : nullptr;
	if (!Key || !Value || Key->Struct != TBaseStructure<FGuid>::Get() || Value->Struct != TBaseStructure<FGuid>::Get()) return nullptr;
	FScriptMapHelper Map(Property, Property->ContainerPtrToValuePtr<void>(Node));
	for (int32 Index = 0; Index < Map.GetMaxIndex(); ++Index)
	{
		if (!Map.IsValidIndex(Index) || *reinterpret_cast<const FGuid*>(Map.GetKeyPtr(Index)) != Output->PersistentGuid) continue;
		const FGuid& Id = *reinterpret_cast<const FGuid*>(Map.GetValuePtr(Index));
		for (UEdGraphPin* Pin : Node->Pins) if (Pin && Pin->PersistentGuid == Id && Pin->Direction == EGPD_Input) return Pin;
	}
	return nullptr;
}
}
