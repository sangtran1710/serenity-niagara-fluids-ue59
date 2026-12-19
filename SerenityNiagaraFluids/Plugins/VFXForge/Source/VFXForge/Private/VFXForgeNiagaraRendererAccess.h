#pragma once

#include "CoreMinimal.h"

class FProperty;
class UNiagaraRendererProperties;

/**
 * Shared view of which renderer properties exist, what they are called and which of them may be written.
 *
 * get_niagara_renderer_properties and set_niagara_renderer_property have to agree on all three, or the
 * reader would advertise a property the writer refuses, or worse, name a property the writer resolves to
 * a different field. Both call through here, exactly as the module-input reader and writer share
 * VFXForgeNiagaraStackAccess.
 */
namespace VFXForgeNiagaraRendererAccess
{
/** One reflected property of a renderer, as both tools describe it. */
struct FPropertyReport
{
	const FProperty* Property = nullptr;

	/** The reflected field name, which is what set_niagara_renderer_property expects in property_name. */
	FString Name;

	/** Short type name from VFXForgeNiagaraPropertyCodec, empty when the type cannot be represented. */
	FString TypeName;

	/** The details-panel category, so a caller can tell Rendering from Bindings from Scalability. */
	FString Category;

	bool bWritable = false;

	/** Why the property cannot be written, empty when it can. */
	FString WriteRefusalReason;
};

/**
 * Every property of a renderer worth reporting, in declaration order from the base class down.
 *
 * Reports the editable properties plus bIsEnabled, which carries no EditAnywhere because the stack draws
 * it as a checkbox rather than a details row, yet is one of the properties most worth toggling. Skips
 * deprecated fields and the engine's internal bookkeeping, which are not art iteration.
 */
void CollectProperties(const UNiagaraRendererProperties& Renderer, TArray<FPropertyReport>& OutReports);

/** Resolves one property by its reflected name, case-insensitively. Returns false when there is no such property. */
bool FindProperty(
	const UNiagaraRendererProperties& Renderer,
	const FString& PropertyName,
	FPropertyReport& OutReport);
}
