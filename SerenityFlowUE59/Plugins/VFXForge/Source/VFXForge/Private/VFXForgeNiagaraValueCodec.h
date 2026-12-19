#pragma once

#include "CoreMinimal.h"

class FJsonValue;
struct FNiagaraParameterStore;
struct FNiagaraVariableBase;
struct FNiagaraTypeDefinition;

/**
 * The single byte-layout translation shared by the Niagara module input reader and writer.
 *
 * A Niagara parameter store holds raw bytes, so reading a value and writing one are the two halves of
 * the same layout decision - most sharply for bool, which the Niagara VM encodes as INDEX_NONE rather
 * than 1. Keeping decode and encode in one place is what guarantees that a value reported by
 * get_niagara_module_inputs and then handed back to set_niagara_module_input round-trips unchanged.
 */
namespace VFXForgeNiagaraValueCodec
{
/** Asset-store default only; never resolves component overrides or runtime bindings. */
TSharedRef<FJsonValue> ReadAssetDefault(const FNiagaraParameterStore& Store, const FNiagaraVariableBase& Variable, bool& bOutSupported);
/**
 * Renders a Niagara value from its stored bytes.
 *
 * Covers the scalar, vector and enum types module inputs actually use; anything else (struct types,
 * data interfaces, object assets) reports bOutSupported false with a null value rather than guessing at
 * a layout, which keeps a partially decodable module readable instead of failing it.
 */
TSharedRef<FJsonValue> DecodeValue(
	const FNiagaraTypeDefinition& Type,
	const uint8* Data,
	const int32 Size,
	bool& bOutSupported);

/** The input_type names accepted by the writer, in schema order. */
const TArray<FString>& GetWritableTypeNames();

/**
 * The fixed-layout type one of GetWritableTypeNames stands for.
 *
 * Returns null for enum because its concrete UEnum comes from the module input being edited; callers
 * must resolve that declared input first and pass its FNiagaraTypeDefinition to EncodeValue.
 */
const FNiagaraTypeDefinition* ResolveWritableType(const FString& LowerTypeName);

/** The writer-facing input_type alias for a declared Niagara type, or empty when unsupported. */
FString GetWritableTypeName(const FNiagaraTypeDefinition& Type);

/**
 * Converts a JSON value into the exact bytes the parameter store holds for this type.
 *
 * Rejects non-finite numbers, non-integral ints and out-of-range ints, so a malformed request fails
 * before it reaches an asset rather than after. Enums accept an entry name, never a raw integer, and
 * reject names the concrete UEnum does not declare.
 */
bool EncodeValue(
	const FNiagaraTypeDefinition& Type,
	const TSharedPtr<FJsonValue>& Value,
	TArray<uint8>& OutBytes,
	FString& OutError);
}
