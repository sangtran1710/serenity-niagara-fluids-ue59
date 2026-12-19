#include "VFXForgeNiagaraRendererAccess.h"

#include "VFXForgeNiagaraPropertyCodec.h"

#include "NiagaraRendererProperties.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"

namespace VFXForgeNiagaraRendererAccess
{
namespace
{
/** The one non-EditAnywhere property both tools still report, because the stack draws it as a checkbox. */
const TCHAR* EnabledPropertyName = TEXT("bIsEnabled");

/**
 * Whether this property belongs in an art-iteration report at all.
 *
 * EditAnywhere is the engine's own statement that a property is meant to be authored, so it is the filter
 * rather than a hand-written list of the fields we happen to know about. Deprecated fields are excluded:
 * they still exist for loading old assets, and offering one for editing would invite a caller to write a
 * value nothing reads.
 */
bool ShouldReport(const FProperty& Property)
{
	if (Property.HasAnyPropertyFlags(CPF_Deprecated))
	{
		return false;
	}
	if (Property.GetName().EndsWith(TEXT("_DEPRECATED")))
	{
		return false;
	}
	return Property.HasAnyPropertyFlags(CPF_Edit) || Property.GetName() == EnabledPropertyName;
}

/** Why this property cannot be written, or empty when it can. */
FString GetWriteRefusalReason(const FProperty& Property, const FString& TypeName)
{
	if (TypeName.IsEmpty())
	{
		// Attribute bindings, platform sets, material parameter arrays and every container type land here.
		// Reporting them as present but unwritable is honest; guessing at an encoding would not be.
		return FString::Printf(
			TEXT("Type %s is not one this tool can write. Edit it in the Niagara editor."),
			*Property.GetCPPType());
	}
	if (Property.HasAnyPropertyFlags(CPF_EditConst))
	{
		return TEXT("The property is read-only in the editor.");
	}
	if (Property.HasAnyPropertyFlags(CPF_Transient))
	{
		// A transient property is not serialised, so a written value would vanish with the editor session
		// while the tool reported success.
		return TEXT("The property is transient and would not be saved with the asset.");
	}
	return FString();
}

void FillReport(const FProperty& Property, FPropertyReport& OutReport)
{
	OutReport.Property = &Property;
	OutReport.Name = Property.GetName();
	OutReport.TypeName = VFXForgeNiagaraPropertyCodec::GetTypeName(Property);
#if WITH_EDITORONLY_DATA
	if (const FString* Category = Property.FindMetaData(TEXT("Category")))
	{
		OutReport.Category = *Category;
	}
#endif
	OutReport.WriteRefusalReason = GetWriteRefusalReason(Property, OutReport.TypeName);
	OutReport.bWritable = OutReport.WriteRefusalReason.IsEmpty();
}
} // namespace

void CollectProperties(const UNiagaraRendererProperties& Renderer, TArray<FPropertyReport>& OutReports)
{
	// TFieldIterator walks the most-derived class first and then each super, which puts the sprite or mesh
	// specific properties ahead of the shared Platforms/SortOrderHint block. That ordering matches how the
	// stack presents them, so it is kept rather than sorted.
	for (TFieldIterator<FProperty> It(Renderer.GetClass()); It; ++It)
	{
		const FProperty* Property = *It;
		if (!Property || !ShouldReport(*Property))
		{
			continue;
		}

		FPropertyReport Report;
		FillReport(*Property, Report);
		OutReports.Add(MoveTemp(Report));
	}
}

bool FindProperty(
	const UNiagaraRendererProperties& Renderer,
	const FString& PropertyName,
	FPropertyReport& OutReport)
{
	if (PropertyName.IsEmpty())
	{
		return false;
	}

	for (TFieldIterator<FProperty> It(Renderer.GetClass()); It; ++It)
	{
		const FProperty* Property = *It;
		if (!Property || !ShouldReport(*Property))
		{
			continue;
		}
		if (!PropertyName.Equals(Property->GetName(), ESearchCase::IgnoreCase))
		{
			continue;
		}

		FillReport(*Property, OutReport);
		return true;
	}
	return false;
}
} // namespace VFXForgeNiagaraRendererAccess
