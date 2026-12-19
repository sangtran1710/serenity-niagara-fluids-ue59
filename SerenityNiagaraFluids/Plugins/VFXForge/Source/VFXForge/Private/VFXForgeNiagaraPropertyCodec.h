#pragma once

#include "CoreMinimal.h"

class FJsonValue;
class FProperty;

/**
 * Reflection-driven JSON translation for the UPROPERTYs of a Niagara renderer.
 *
 * Renderer properties are ordinary reflected UObject properties rather than Niagara parameter bytes, so
 * unlike VFXForgeNiagaraValueCodec this codec dispatches on FProperty rather than on
 * FNiagaraTypeDefinition. Going through reflection instead of naming fields per renderer class is what
 * keeps the pair of tools honest about coverage: a sprite renderer alone declares around sixty editable
 * properties across five renderer classes, and a hand-written list would silently omit whatever the
 * author did not think of, including anything a future engine version adds.
 *
 * Read and write live together for the same reason the Niagara value codec does: a value reported by
 * get_niagara_renderer_properties and handed straight back to set_niagara_renderer_property has to
 * round-trip unchanged, and that only holds if one place decides how each property type is spelled.
 *
 * Deliberately narrow. Scalars, enums, strings, the common vector and colour structs and object
 * references are handled; arrays, maps, sets and Niagara's own struct types (attribute bindings,
 * platform sets, material parameter arrays) are reported as present but unsupported rather than guessed
 * at. Reporting a property with no value is honest; encoding a struct by assumption is not.
 */
namespace VFXForgeNiagaraPropertyCodec
{
/** The short type name this codec uses for a property, or empty when the type is not handled. */
FString GetTypeName(const FProperty& Property);

/**
 * Reads one property of one object into JSON.
 *
 * bOutSupported is false for any type GetTypeName does not name, in which case the returned value is
 * null. Container is the object or struct that owns the property, not the property value itself.
 */
TSharedRef<FJsonValue> ExportValue(
	const FProperty& Property,
	const void* Container,
	bool& bOutSupported);

/**
 * Describes what a caller has to send to write this property.
 *
 * Enums list their entries and object properties name their required class, because those are the two
 * cases where a caller cannot guess a valid value from the type name alone. Returns null when the
 * property carries no extra constraints worth reporting.
 */
TSharedPtr<class FJsonObject> DescribeConstraints(const FProperty& Property);

/**
 * Writes a JSON value into one property of one object.
 *
 * Rejects rather than coerces: a non-finite number, a whole-number field given a fraction, an enum name
 * the enum does not declare, or an asset of the wrong class all fail with OutError set, before the
 * object is touched. Types GetTypeName does not name are rejected the same way.
 */
bool ImportValue(
	const FProperty& Property,
	const TSharedPtr<FJsonValue>& Value,
	void* Container,
	FString& OutError);
}
