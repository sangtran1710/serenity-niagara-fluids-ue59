#include "VFXForgeAssetRegistryToolset.h"

#include "AssetRegistry/ARFilter.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetIdentifier.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/StaticMesh.h"
#include "Misc/AssetRegistryInterface.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "RHI.h"
#include "UObject/UObjectGlobals.h"

namespace
{
constexpr TCHAR ToolsetName[] = TEXT("AssetRegistry");
constexpr int32 DefaultMaxResults = 200;
constexpr int32 HardMaxResults = 1000;

TSharedRef<FJsonObject> MakeAssetRegistryError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), false);
	Result->SetStringField(TEXT("error_code"), Code);
	Result->SetStringField(TEXT("error_message"), Message);
	return Result;
}

TSharedRef<FJsonObject> StringProp(const FString& Description)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("string"));
	Property->SetStringField(TEXT("description"), Description);
	return Property;
}

TSharedRef<FJsonObject> BoolProp(const FString& Description)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("boolean"));
	Property->SetStringField(TEXT("description"), Description);
	return Property;
}

TSharedRef<FJsonObject> IntegerProp(const FString& Description, const int32 Minimum, const int32 Maximum)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("integer"));
	Property->SetStringField(TEXT("description"), Description);
	Property->SetNumberField(TEXT("minimum"), Minimum);
	Property->SetNumberField(TEXT("maximum"), Maximum);
	return Property;
}

TSharedRef<FJsonObject> StringArrayProp(const FString& Description, const int32 MaxItems)
{
	TSharedRef<FJsonObject> Property = MakeShared<FJsonObject>();
	Property->SetStringField(TEXT("type"), TEXT("array"));
	Property->SetStringField(TEXT("description"), Description);
	Property->SetNumberField(TEXT("minItems"), 1);
	Property->SetNumberField(TEXT("maxItems"), MaxItems);
	Property->SetObjectField(TEXT("items"), StringProp(TEXT("Mounted Unreal package root.")));
	return Property;
}

TSharedRef<FJsonObject> EnumProp(const FString& Description, const TArray<FString>& Values)
{
	TSharedRef<FJsonObject> Property = StringProp(Description);
	TArray<TSharedPtr<FJsonValue>> JsonValues;
	for (const FString& Value : Values)
	{
		JsonValues.Add(MakeShared<FJsonValueString>(Value));
	}
	Property->SetArrayField(TEXT("enum"), JsonValues);
	return Property;
}

TSharedRef<FJsonObject> Schema(
	const TMap<FString, TSharedRef<FJsonObject>>& Properties,
	const TArray<FString>& Required)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("type"), TEXT("object"));
	Result->SetBoolField(TEXT("additionalProperties"), false);
	TSharedRef<FJsonObject> PropertyObject = MakeShared<FJsonObject>();
	for (const TPair<FString, TSharedRef<FJsonObject>>& Pair : Properties)
	{
		PropertyObject->SetObjectField(Pair.Key, Pair.Value);
	}
	Result->SetObjectField(TEXT("properties"), PropertyObject);
	TArray<TSharedPtr<FJsonValue>> RequiredValues;
	for (const FString& Name : Required)
	{
		RequiredValues.Add(MakeShared<FJsonValueString>(Name));
	}
	Result->SetArrayField(TEXT("required"), RequiredValues);
	return Result;
}

bool EnsureGameThread(TSharedPtr<FJsonObject>& OutResult)
{
	if (IsInGameThread())
	{
		return true;
	}
	OutResult = MakeAssetRegistryError(TEXT("WRONG_THREAD"), TEXT("Asset Registry tools must run on the Unreal game thread."));
	return false;
}

bool ReadRequiredString(
	const TSharedPtr<FJsonObject>& Input,
	const TCHAR* Field,
	FString& OutValue,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!Input.IsValid() || !Input->TryGetStringField(Field, OutValue))
	{
		OutResult = MakeAssetRegistryError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s is required and must be a string."), Field));
		return false;
	}
	OutValue.TrimStartAndEndInline();
	if (OutValue.IsEmpty())
	{
		OutResult = MakeAssetRegistryError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s cannot be empty."), Field));
		return false;
	}
	return true;
}

bool ReadOptionalBool(
	const TSharedPtr<FJsonObject>& Input,
	const TCHAR* Field,
	const bool DefaultValue,
	bool& OutValue,
	TSharedPtr<FJsonObject>& OutResult)
{
	OutValue = DefaultValue;
	if (!Input.IsValid() || !Input->HasField(Field))
	{
		return true;
	}
	if (!Input->TryGetBoolField(Field, OutValue))
	{
		OutResult = MakeAssetRegistryError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s must be a boolean."), Field));
		return false;
	}
	return true;
}

bool ReadMaxResults(
	const TSharedPtr<FJsonObject>& Input,
	int32& OutValue,
	TSharedPtr<FJsonObject>& OutResult)
{
	OutValue = DefaultMaxResults;
	if (!Input.IsValid() || !Input->HasField(TEXT("max_results")))
	{
		return true;
	}
	double Value = 0.0;
	if (!Input->TryGetNumberField(TEXT("max_results"), Value)
		|| !FMath::IsFinite(Value)
		|| FMath::FloorToDouble(Value) != Value
		|| Value < 1.0
		|| Value > HardMaxResults)
	{
		OutResult = MakeAssetRegistryError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(TEXT("max_results must be a whole number from 1 to %d."), HardMaxResults));
		return false;
	}
	OutValue = static_cast<int32>(Value);
	return true;
}

bool ReadBoundedInteger(
	const TSharedPtr<FJsonObject>& Input,
	const TCHAR* Field,
	const int32 DefaultValue,
	const int32 Minimum,
	const int32 Maximum,
	int32& OutValue,
	TSharedPtr<FJsonObject>& OutResult)
{
	OutValue = DefaultValue;
	if (!Input.IsValid() || !Input->HasField(Field))
	{
		return true;
	}
	double Value = 0.0;
	if (!Input->TryGetNumberField(Field, Value)
		|| !FMath::IsFinite(Value)
		|| FMath::FloorToDouble(Value) != Value
		|| Value < Minimum
		|| Value > Maximum)
	{
		OutResult = MakeAssetRegistryError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(TEXT("%s must be a whole number from %d to %d."), Field, Minimum, Maximum));
		return false;
	}
	OutValue = static_cast<int32>(Value);
	return true;
}

bool NormalizePackagePath(
	FString Requested,
	const TCHAR* Field,
	FString& OutPath,
	TSharedPtr<FJsonObject>& OutResult)
{
	Requested.TrimStartAndEndInline();
	Requested.ReplaceInline(TEXT("\\"), TEXT("/"));
	while (Requested.Len() > 1 && Requested.EndsWith(TEXT("/")))
	{
		Requested.LeftChopInline(1);
	}
	FText Reason;
	if (!FPackageName::IsValidLongPackageName(Requested, /*bIncludeReadOnlyRoots=*/true, &Reason))
	{
		OutResult = MakeAssetRegistryError(
			TEXT("INVALID_PACKAGE_PATH"),
			FString::Printf(TEXT("%s must be a mounted Unreal package path such as /Game/NiagaraExamples: %s"), Field, *Reason.ToString()));
		return false;
	}
	OutPath = MoveTemp(Requested);
	return true;
}

bool NormalizeAssetPackageName(
	FString Requested,
	FString& OutPackageName,
	TSharedPtr<FJsonObject>& OutResult)
{
	Requested.TrimStartAndEndInline();
	Requested.ReplaceInline(TEXT("\\"), TEXT("/"));
	int32 Separator = INDEX_NONE;
	if (Requested.FindChar(TEXT('.'), Separator))
	{
		Requested.LeftInline(Separator, EAllowShrinking::No);
	}
	if (Requested.FindChar(TEXT(':'), Separator))
	{
		Requested.LeftInline(Separator, EAllowShrinking::No);
	}
	return NormalizePackagePath(MoveTemp(Requested), TEXT("asset_path"), OutPackageName, OutResult);
}

bool ReadAllowedRoots(
	const TSharedPtr<FJsonObject>& Input,
	TArray<FString>& OutRoots,
	TSharedPtr<FJsonObject>& OutResult)
{
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (!Input.IsValid() || !Input->TryGetArrayField(TEXT("allowed_roots"), Values) || !Values || Values->IsEmpty() || Values->Num() > 32)
	{
		OutResult = MakeAssetRegistryError(TEXT("INVALID_ARGUMENT"), TEXT("allowed_roots must contain 1 to 32 mounted package roots."));
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : *Values)
	{
		FString Requested;
		FString Normalized;
		if (!Value.IsValid() || !Value->TryGetString(Requested)
			|| !NormalizePackagePath(Requested, TEXT("allowed_roots"), Normalized, OutResult))
		{
			return false;
		}
		OutRoots.AddUnique(MoveTemp(Normalized));
	}
	OutRoots.Sort();
	return true;
}

bool IsUnderAnyRoot(const FString& PackageName, const TArray<FString>& Roots)
{
	for (const FString& Root : Roots)
	{
		if (PackageName == Root || PackageName.StartsWith(Root + TEXT("/"), ESearchCase::CaseSensitive))
		{
			return true;
		}
	}
	return false;
}

TSharedRef<FJsonObject> AssetDataToJson(const FAssetData& Asset)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("asset_name"), Asset.AssetName.ToString());
	Result->SetStringField(TEXT("package_name"), Asset.PackageName.ToString());
	Result->SetStringField(TEXT("package_path"), Asset.PackagePath.ToString());
	Result->SetStringField(TEXT("object_path"), Asset.GetObjectPathString());
	Result->SetStringField(TEXT("class_path"), Asset.AssetClassPath.ToString());
	Result->SetBoolField(TEXT("is_redirector"), Asset.IsRedirector());
	return Result;
}

void AddRegistryState(const IAssetRegistry& Registry, const TSharedRef<FJsonObject>& Result)
{
	Result->SetBoolField(TEXT("registry_is_loading"), Registry.IsLoadingAssets());
}

TSharedRef<FJsonObject> BuildAssetListResult(
	const IAssetRegistry& Registry,
	TArray<FAssetData> Assets,
	const int32 MaxResults)
{
	Assets.Sort([](const FAssetData& A, const FAssetData& B)
	{
		return A.GetObjectPathString() < B.GetObjectPathString();
	});
	const int32 TotalMatches = Assets.Num();
	const int32 ReturnedCount = FMath::Min(TotalMatches, MaxResults);
	TArray<TSharedPtr<FJsonValue>> Values;
	Values.Reserve(ReturnedCount);
	for (int32 Index = 0; Index < ReturnedCount; ++Index)
	{
		Values.Add(MakeShared<FJsonValueObject>(AssetDataToJson(Assets[Index])));
	}
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), true);
	Result->SetNumberField(TEXT("total_matches"), TotalMatches);
	Result->SetNumberField(TEXT("returned_count"), ReturnedCount);
	Result->SetBoolField(TEXT("truncated"), ReturnedCount < TotalMatches);
	Result->SetArrayField(TEXT("assets"), Values);
	AddRegistryState(Registry, Result);
	return Result;
}

bool ParseClassPath(
	const FString& Requested,
	FTopLevelAssetPath& OutClassPath,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!OutClassPath.TrySetPath(Requested)
		|| !OutClassPath.IsValid()
		|| OutClassPath.GetAssetName().IsNone())
	{
		OutResult = MakeAssetRegistryError(
			TEXT("INVALID_CLASS_PATH"),
			TEXT("class_path must be a full class path such as /Script/Niagara.NiagaraSystem."));
		return false;
	}
	return true;
}

bool ParseDependencyFilter(
	const TSharedPtr<FJsonObject>& Input,
	UE::AssetRegistry::EDependencyCategory& OutCategory,
	UE::AssetRegistry::FDependencyQuery& OutQuery,
	FString& OutCategoryName,
	FString& OutQueryName,
	TSharedPtr<FJsonObject>& OutResult)
{
	OutCategoryName = TEXT("package");
	OutQueryName = TEXT("all");
	if (Input.IsValid())
	{
		if (Input->HasField(TEXT("category")) && !Input->TryGetStringField(TEXT("category"), OutCategoryName))
		{
			OutResult = MakeAssetRegistryError(TEXT("INVALID_ARGUMENT"), TEXT("category must be a string."));
			return false;
		}
		if (Input->HasField(TEXT("query")) && !Input->TryGetStringField(TEXT("query"), OutQueryName))
		{
			OutResult = MakeAssetRegistryError(TEXT("INVALID_ARGUMENT"), TEXT("query must be a string."));
			return false;
		}
	}
	OutCategoryName.ToLowerInline();
	OutQueryName.ToLowerInline();
	if (OutCategoryName == TEXT("package"))
	{
		OutCategory = UE::AssetRegistry::EDependencyCategory::Package;
	}
	else if (OutCategoryName == TEXT("manage"))
	{
		OutCategory = UE::AssetRegistry::EDependencyCategory::Manage;
	}
	else if (OutCategoryName == TEXT("searchable_name"))
	{
		OutCategory = UE::AssetRegistry::EDependencyCategory::SearchableName;
	}
	else if (OutCategoryName == TEXT("all"))
	{
		OutCategory = UE::AssetRegistry::EDependencyCategory::All;
	}
	else
	{
		OutResult = MakeAssetRegistryError(TEXT("INVALID_ARGUMENT"), TEXT("category must be package, manage, searchable_name, or all."));
		return false;
	}

	UE::AssetRegistry::EDependencyQuery QueryFlags = UE::AssetRegistry::EDependencyQuery::NoRequirements;
	if (OutQueryName == TEXT("all"))
	{
		// No requirements.
	}
	else if (OutCategory == UE::AssetRegistry::EDependencyCategory::Package)
	{
		if (OutQueryName == TEXT("hard")) QueryFlags = UE::AssetRegistry::EDependencyQuery::Hard;
		else if (OutQueryName == TEXT("soft")) QueryFlags = UE::AssetRegistry::EDependencyQuery::Soft;
		else if (OutQueryName == TEXT("game")) QueryFlags = UE::AssetRegistry::EDependencyQuery::Game;
		else if (OutQueryName == TEXT("editor_only")) QueryFlags = UE::AssetRegistry::EDependencyQuery::EditorOnly;
		else if (OutQueryName == TEXT("build")) QueryFlags = UE::AssetRegistry::EDependencyQuery::Build;
		else
		{
			OutResult = MakeAssetRegistryError(TEXT("INVALID_ARGUMENT"), TEXT("Package query must be all, hard, soft, game, editor_only, or build."));
			return false;
		}
	}
	else if (OutCategory == UE::AssetRegistry::EDependencyCategory::Manage)
	{
		if (OutQueryName == TEXT("direct")) QueryFlags = UE::AssetRegistry::EDependencyQuery::Direct;
		else if (OutQueryName == TEXT("indirect")) QueryFlags = UE::AssetRegistry::EDependencyQuery::Indirect;
		else if (OutQueryName == TEXT("cook_rule")) QueryFlags = UE::AssetRegistry::EDependencyQuery::CookRule;
		else if (OutQueryName == TEXT("chunk_only")) QueryFlags = UE::AssetRegistry::EDependencyQuery::ChunkOnly;
		else
		{
			OutResult = MakeAssetRegistryError(TEXT("INVALID_ARGUMENT"), TEXT("Manage query must be all, direct, indirect, cook_rule, or chunk_only."));
			return false;
		}
	}
	else
	{
		OutResult = MakeAssetRegistryError(TEXT("INVALID_ARGUMENT"), TEXT("query must be all when category is all or searchable_name."));
		return false;
	}
	OutQuery = UE::AssetRegistry::FDependencyQuery(QueryFlags);
	return true;
}

FString DependencyCategoryName(const UE::AssetRegistry::EDependencyCategory Category)
{
	if (Category == UE::AssetRegistry::EDependencyCategory::Package) return TEXT("package");
	if (Category == UE::AssetRegistry::EDependencyCategory::Manage) return TEXT("manage");
	if (Category == UE::AssetRegistry::EDependencyCategory::SearchableName) return TEXT("searchable_name");
	return TEXT("mixed");
}

TArray<TSharedPtr<FJsonValue>> DependencyProperties(const FAssetDependency& Dependency)
{
	using UE::AssetRegistry::EDependencyProperty;
	TArray<TSharedPtr<FJsonValue>> Values;
	auto AddIf = [&Values, &Dependency](const EDependencyProperty Property, const TCHAR* Name)
	{
		if (EnumHasAnyFlags(Dependency.Properties, Property))
		{
			Values.Add(MakeShared<FJsonValueString>(Name));
		}
	};
	AddIf(EDependencyProperty::Hard, TEXT("hard"));
	AddIf(EDependencyProperty::Game, TEXT("game"));
	AddIf(EDependencyProperty::Build, TEXT("build"));
	AddIf(EDependencyProperty::Direct, TEXT("direct"));
	AddIf(EDependencyProperty::CookRule, TEXT("cook_rule"));
	return Values;
}

TSharedRef<FJsonObject> DependencyToJson(const IAssetRegistry& Registry, const FAssetDependency& Dependency)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("identifier"), Dependency.AssetId.ToString());
	Result->SetStringField(TEXT("package_name"), Dependency.AssetId.PackageName.ToString());
	Result->SetStringField(TEXT("object_name"), Dependency.AssetId.ObjectName.ToString());
	Result->SetStringField(TEXT("value_name"), Dependency.AssetId.ValueName.ToString());
	Result->SetStringField(TEXT("primary_asset_id"), Dependency.AssetId.GetPrimaryAssetId().ToString());
	Result->SetStringField(TEXT("category"), DependencyCategoryName(Dependency.Category));
	Result->SetArrayField(TEXT("properties"), DependencyProperties(Dependency));
	if (Dependency.Category == UE::AssetRegistry::EDependencyCategory::Package)
	{
		Result->SetStringField(
			TEXT("strength"),
			EnumHasAnyFlags(Dependency.Properties, UE::AssetRegistry::EDependencyProperty::Hard)
				? TEXT("hard")
				: TEXT("soft"));
	}
	if (!Dependency.AssetId.PackageName.IsNone())
	{
		TArray<FAssetData> Assets;
		Registry.GetAssetsByPackageName(Dependency.AssetId.PackageName, Assets);
		Assets.Sort([](const FAssetData& A, const FAssetData& B)
		{
			return A.GetObjectPathString() < B.GetObjectPathString();
		});
		Result->SetNumberField(TEXT("package_asset_count"), Assets.Num());
		if (!Assets.IsEmpty())
		{
			Result->SetStringField(TEXT("asset_path"), Assets[0].GetObjectPathString());
			Result->SetStringField(TEXT("class_path"), Assets[0].AssetClassPath.ToString());
		}
	}
	return Result;
}

bool BuildRelationshipResult(
	const IAssetRegistry& Registry,
	const FString& PackageName,
	TArray<FAssetDependency> Relationships,
	const int32 MaxResults,
	const FString& CategoryName,
	const FString& QueryName,
	const TCHAR* ArrayField,
	TSharedPtr<FJsonObject>& OutResult)
{
	Relationships.Sort([](const FAssetDependency& A, const FAssetDependency& B)
	{
		return A.LexicalLess(B);
	});
	const int32 TotalMatches = Relationships.Num();
	const int32 ReturnedCount = FMath::Min(TotalMatches, MaxResults);
	TArray<TSharedPtr<FJsonValue>> Values;
	Values.Reserve(ReturnedCount);
	for (int32 Index = 0; Index < ReturnedCount; ++Index)
	{
		Values.Add(MakeShared<FJsonValueObject>(DependencyToJson(Registry, Relationships[Index])));
	}
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), true);
	Result->SetStringField(TEXT("asset_package_name"), PackageName);
	Result->SetStringField(TEXT("category"), CategoryName);
	Result->SetStringField(TEXT("query"), QueryName);
	Result->SetNumberField(TEXT("total_matches"), TotalMatches);
	Result->SetNumberField(TEXT("returned_count"), ReturnedCount);
	Result->SetBoolField(TEXT("truncated"), ReturnedCount < TotalMatches);
	Result->SetArrayField(ArrayField, Values);
	AddRegistryState(Registry, Result);
	OutResult = Result;
	return true;
}

bool ResolveKnownAssetPackage(
	const IAssetRegistry& Registry,
	const TSharedPtr<FJsonObject>& Input,
	FString& OutPackageName,
	TSharedPtr<FJsonObject>& OutResult)
{
	FString Requested;
	if (!ReadRequiredString(Input, TEXT("asset_path"), Requested, OutResult)
		|| !NormalizeAssetPackageName(Requested, OutPackageName, OutResult))
	{
		return false;
	}
	TArray<FAssetData> TargetAssets;
	if (!Registry.GetAssetsByPackageName(FName(*OutPackageName), TargetAssets) || TargetAssets.IsEmpty())
	{
		OutResult = MakeAssetRegistryError(
			TEXT("ASSET_NOT_FOUND"),
			FString::Printf(TEXT("Asset Registry has no asset in package %s."), *OutPackageName));
		return false;
	}
	return true;
}

bool ReadSamplingLodIndex(
	const TSharedPtr<FJsonObject>& Input,
	int32& OutValue,
	TSharedPtr<FJsonObject>& OutResult)
{
	OutValue = 0;
	if (!Input.IsValid() || !Input->HasField(TEXT("lod_index")))
	{
		return true;
	}
	const TSharedPtr<FJsonValue> Field = Input->TryGetField(TEXT("lod_index"));
	double Value = 0.0;
	if (!Field.IsValid()
		|| Field->Type == EJson::Boolean
		|| Field->Type != EJson::Number
		|| !Field->TryGetNumber(Value)
		|| !FMath::IsFinite(Value)
		|| FMath::FloorToDouble(Value) != Value
		|| Value < 0.0
		|| Value >= MAX_STATIC_MESH_LODS)
	{
		OutResult = MakeAssetRegistryError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(
				TEXT("lod_index must be a finite whole number from 0 to %d. Booleans, fractions, and negative values are refused."),
				MAX_STATIC_MESH_LODS - 1));
		return false;
	}
	OutValue = static_cast<int32>(Value);
	return true;
}

bool NormalizeStaticMeshObjectPath(
	FString Requested,
	FString& OutObjectPath,
	TSharedPtr<FJsonObject>& OutResult)
{
	Requested.TrimStartAndEndInline();
	Requested.ReplaceInline(TEXT("\\"), TEXT("/"));
	if (Requested.Contains(TEXT(":")))
	{
		OutResult = MakeAssetRegistryError(
			TEXT("INVALID_PACKAGE_PATH"),
			TEXT("asset_path must be a package or object path, not a subobject path."));
		return false;
	}
	FString PackageName = Requested;
	FString ObjectName;
	int32 Dot = INDEX_NONE;
	if (Requested.FindChar(TEXT('.'), Dot))
	{
		int32 LastDot = INDEX_NONE;
		Requested.FindLastChar(TEXT('.'), LastDot);
		if (LastDot != Dot || Dot == 0 || Dot == Requested.Len() - 1)
		{
			OutResult = MakeAssetRegistryError(
				TEXT("INVALID_PACKAGE_PATH"),
				TEXT("asset_path object suffix must be a single non-empty object name."));
			return false;
		}
		PackageName = Requested.Left(Dot);
		ObjectName = Requested.Mid(Dot + 1);
	}
	if (!NormalizePackagePath(MoveTemp(PackageName), TEXT("asset_path"), PackageName, OutResult))
	{
		return false;
	}
	if (ObjectName.IsEmpty())
	{
		int32 Slash = INDEX_NONE;
		PackageName.FindLastChar(TEXT('/'), Slash);
		ObjectName = PackageName.Mid(Slash + 1);
	}
	OutObjectPath = PackageName + TEXT(".") + ObjectName;
	return true;
}

void AddStringArray(const TSharedRef<FJsonObject>& Result, const TCHAR* Field, const TArray<FString>& Values)
{
	TArray<TSharedPtr<FJsonValue>> JsonValues;
	for (const FString& Value : Values)
	{
		JsonValues.Add(MakeShared<FJsonValueString>(Value));
	}
	Result->SetArrayField(Field, JsonValues);
}
} // namespace

void FVFXForgeAssetRegistryToolset::RegisterTools(FVFXForgeToolRegistry& Registry)
{
	struct FEntry
	{
		FString Name;
		FString Description;
		TSharedRef<FJsonObject> InputSchema;
		bool (FVFXForgeAssetRegistryToolset::*Method)(const TSharedPtr<FJsonObject>&, TSharedPtr<FJsonObject>&) const;
	};
	const TSharedRef<FJsonObject> MaxResults = IntegerProp(
		TEXT("Maximum returned entries. Defaults to 200 and is hard-capped at 1000; total_matches and truncated report omitted entries."),
		1,
		HardMaxResults);
	const TArray<FString> Categories = { TEXT("package"), TEXT("manage"), TEXT("searchable_name"), TEXT("all") };
	const TArray<FString> Queries = {
		TEXT("all"), TEXT("hard"), TEXT("soft"), TEXT("game"), TEXT("editor_only"), TEXT("build"),
		TEXT("direct"), TEXT("indirect"), TEXT("cook_rule"), TEXT("chunk_only")
	};
	const TArray<FEntry> Entries =
	{
		{
			TEXT("list_assets_under_path"),
			TEXT("Read-only bounded listing from Unreal's live Asset Registry under one mounted content path. Does not load assets."),
			Schema({
				{ TEXT("path"), StringProp(TEXT("Mounted content folder such as /Game/NiagaraExamples or /Engine/BasicShapes.")) },
				{ TEXT("recursive"), BoolProp(TEXT("Include descendant folders; defaults to true.")) },
				{ TEXT("on_disk_only"), BoolProp(TEXT("Ignore in-memory-only assets; defaults to false.")) },
				{ TEXT("max_results"), MaxResults }
			}, { TEXT("path") }),
			&FVFXForgeAssetRegistryToolset::ListAssetsUnderPath
		},
		{
			TEXT("find_assets_by_class"),
			TEXT("Read-only bounded Asset Registry class query, optionally recursive by content path and class hierarchy. Does not load assets."),
			Schema({
				{ TEXT("class_path"), StringProp(TEXT("Full class path such as /Script/Niagara.NiagaraSystem.")) },
				{ TEXT("path"), StringProp(TEXT("Mounted content folder; defaults to /Game.")) },
				{ TEXT("recursive_path"), BoolProp(TEXT("Include descendant folders; defaults to true.")) },
				{ TEXT("recursive_classes"), BoolProp(TEXT("Include subclasses; defaults to false.")) },
				{ TEXT("on_disk_only"), BoolProp(TEXT("Ignore in-memory-only assets; defaults to false.")) },
				{ TEXT("max_results"), MaxResults }
			}, { TEXT("class_path") }),
			&FVFXForgeAssetRegistryToolset::FindAssetsByClass
		},
		{
			TEXT("inspect_asset_dependencies"),
			TEXT("Read-only bounded inspection of immediate Asset Registry dependencies for one asset package. Does not recurse or load assets."),
			Schema({
				{ TEXT("asset_path"), StringProp(TEXT("Package or object path such as /Game/Fx/NS_Fire or /Game/Fx/NS_Fire.NS_Fire.")) },
				{ TEXT("category"), EnumProp(TEXT("Dependency category; defaults to package."), Categories) },
				{ TEXT("query"), EnumProp(TEXT("Property filter; defaults to all. Package supports hard/soft/game/editor_only/build; manage supports direct/indirect/cook_rule/chunk_only."), Queries) },
				{ TEXT("max_results"), MaxResults }
			}, { TEXT("asset_path") }),
			&FVFXForgeAssetRegistryToolset::InspectAssetDependencies
		},
		{
			TEXT("audit_asset_dependency_closure"),
			TEXT("Read-only recursive package-dependency audit. Reports every dependency outside explicit allowed roots without loading assets."),
			Schema({
				{ TEXT("asset_path"), StringProp(TEXT("Root asset package or object path.")) },
				{ TEXT("allowed_roots"), StringArrayProp(TEXT("Exact package roots permitted in the dependency closure, for example the project-owned effect folder, /Engine, and /Script."), 32) },
				{ TEXT("hard_only"), BoolProp(TEXT("Follow hard package dependencies only; defaults to false so soft references are also audited.")) },
				{ TEXT("max_depth"), IntegerProp(TEXT("Maximum dependency depth; defaults to 32."), 1, 64) },
				{ TEXT("max_results"), MaxResults }
			}, { TEXT("asset_path"), TEXT("allowed_roots") }),
			&FVFXForgeAssetRegistryToolset::AuditAssetDependencyClosure
		},
		{
			TEXT("inspect_asset_referencers"),
			TEXT("Read-only bounded inspection of immediate Asset Registry referencers for one asset package. Does not recurse or load assets."),
			Schema({
				{ TEXT("asset_path"), StringProp(TEXT("Package or object path such as /Game/Fx/M_Fire or /Game/Fx/M_Fire.M_Fire.")) },
				{ TEXT("category"), EnumProp(TEXT("Reference category; defaults to package."), Categories) },
				{ TEXT("query"), EnumProp(TEXT("Property filter; defaults to all. Package supports hard/soft/game/editor_only/build; manage supports direct/indirect/cook_rule/chunk_only."), Queries) },
				{ TEXT("max_results"), MaxResults }
			}, { TEXT("asset_path") }),
			&FVFXForgeAssetRegistryToolset::InspectAssetReferencers
		},
		{
			TEXT("inspect_static_mesh_sampling"),
			TEXT("LOADS one explicitly requested StaticMesh and returns read-only CPU triangle-sampling metadata. Unlike the other Asset Registry queries, this call loads that one asset. StaticLoadObject may run ordinary load and PostLoad. After that load, this tool does not call Build, FinishCompilation, or a render-data getter while IsAsyncTaskComplete is false. It does not modify, save, import, or duplicate the mesh. runtime_guarantee is always false."),
			Schema({
				{ TEXT("asset_path"), StringProp(TEXT("One package or object path, such as /Engine/BasicShapes/Cube.Cube.")) },
				{ TEXT("lod_index"), IntegerProp(TEXT("LOD to describe. Defaults to 0. Independently refused when not a finite whole number in range."), 0, MAX_STATIC_MESH_LODS - 1) }
			}, { TEXT("asset_path") }),
			&FVFXForgeAssetRegistryToolset::InspectStaticMeshSampling
		}
	};
	for (const FEntry& Entry : Entries)
	{
		FVFXForgeToolDefinition Definition;
		Definition.ToolsetName = ToolsetName;
		Definition.Name = Entry.Name;
		Definition.Description = Entry.Description;
		Definition.InputSchema = Entry.InputSchema;
		Definition.Execute.BindRaw(this, Entry.Method);
		FString RegistrationError;
		if (!Registry.RegisterTool(Definition, RegistrationError))
		{
			UE_LOG(LogTemp, Error, TEXT("Forge AssetRegistry: failed to register %s: %s"), *Entry.Name, *RegistrationError);
		}
	}
}

bool FVFXForgeAssetRegistryToolset::ListAssetsUnderPath(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureGameThread(OutResult)) return false;
	FString RequestedPath;
	FString Path;
	bool bRecursive = true;
	bool bOnDiskOnly = false;
	int32 MaxResults = DefaultMaxResults;
	if (!ReadRequiredString(Input, TEXT("path"), RequestedPath, OutResult)
		|| !NormalizePackagePath(RequestedPath, TEXT("path"), Path, OutResult)
		|| !ReadOptionalBool(Input, TEXT("recursive"), true, bRecursive, OutResult)
		|| !ReadOptionalBool(Input, TEXT("on_disk_only"), false, bOnDiskOnly, OutResult)
		|| !ReadMaxResults(Input, MaxResults, OutResult))
	{
		return false;
	}
	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	TArray<FAssetData> Assets;
	AssetRegistry.GetAssetsByPath(FName(*Path), Assets, bRecursive, bOnDiskOnly);
	TSharedRef<FJsonObject> Result = BuildAssetListResult(AssetRegistry, MoveTemp(Assets), MaxResults);
	Result->SetStringField(TEXT("path"), Path);
	Result->SetBoolField(TEXT("recursive"), bRecursive);
	Result->SetBoolField(TEXT("on_disk_only"), bOnDiskOnly);
	OutResult = Result;
	return true;
}

bool FVFXForgeAssetRegistryToolset::FindAssetsByClass(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureGameThread(OutResult)) return false;
	FString RequestedClassPath;
	FString RequestedPath = TEXT("/Game");
	FString Path;
	bool bRecursivePath = true;
	bool bRecursiveClasses = false;
	bool bOnDiskOnly = false;
	int32 MaxResults = DefaultMaxResults;
	if (!ReadRequiredString(Input, TEXT("class_path"), RequestedClassPath, OutResult)) return false;
	if (Input.IsValid() && Input->HasField(TEXT("path")))
	{
		if (!Input->TryGetStringField(TEXT("path"), RequestedPath))
		{
			OutResult = MakeAssetRegistryError(TEXT("INVALID_ARGUMENT"), TEXT("path must be a string."));
			return false;
		}
	}
	FTopLevelAssetPath ClassPath;
	if (!ParseClassPath(RequestedClassPath, ClassPath, OutResult)
		|| !NormalizePackagePath(RequestedPath, TEXT("path"), Path, OutResult)
		|| !ReadOptionalBool(Input, TEXT("recursive_path"), true, bRecursivePath, OutResult)
		|| !ReadOptionalBool(Input, TEXT("recursive_classes"), false, bRecursiveClasses, OutResult)
		|| !ReadOptionalBool(Input, TEXT("on_disk_only"), false, bOnDiskOnly, OutResult)
		|| !ReadMaxResults(Input, MaxResults, OutResult))
	{
		return false;
	}
	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	FARFilter Filter;
	Filter.PackagePaths.Add(FName(*Path));
	Filter.ClassPaths.Add(ClassPath);
	Filter.bRecursivePaths = bRecursivePath;
	Filter.bRecursiveClasses = bRecursiveClasses;
	Filter.bIncludeOnlyOnDiskAssets = bOnDiskOnly;
	TArray<FAssetData> Assets;
	if (!AssetRegistry.GetAssets(Filter, Assets))
	{
		OutResult = MakeAssetRegistryError(TEXT("ASSET_REGISTRY_QUERY_FAILED"), TEXT("Asset Registry rejected the class filter."));
		return false;
	}
	TSharedRef<FJsonObject> Result = BuildAssetListResult(AssetRegistry, MoveTemp(Assets), MaxResults);
	Result->SetStringField(TEXT("class_path"), ClassPath.ToString());
	Result->SetStringField(TEXT("path"), Path);
	Result->SetBoolField(TEXT("recursive_path"), bRecursivePath);
	Result->SetBoolField(TEXT("recursive_classes"), bRecursiveClasses);
	Result->SetBoolField(TEXT("on_disk_only"), bOnDiskOnly);
	OutResult = Result;
	return true;
}

bool FVFXForgeAssetRegistryToolset::InspectAssetDependencies(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureGameThread(OutResult)) return false;
	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	FString PackageName;
	int32 MaxResults = DefaultMaxResults;
	UE::AssetRegistry::EDependencyCategory Category;
	UE::AssetRegistry::FDependencyQuery Query;
	FString CategoryName;
	FString QueryName;
	if (!ResolveKnownAssetPackage(AssetRegistry, Input, PackageName, OutResult)
		|| !ReadMaxResults(Input, MaxResults, OutResult)
		|| !ParseDependencyFilter(Input, Category, Query, CategoryName, QueryName, OutResult))
	{
		return false;
	}
	TArray<FAssetDependency> Dependencies;
	if (!AssetRegistry.GetDependencies(FAssetIdentifier(FName(*PackageName)), Dependencies, Category, Query))
	{
		OutResult = MakeAssetRegistryError(TEXT("DEPENDENCY_QUERY_FAILED"), TEXT("Asset Registry could not query dependencies for the asset."));
		return false;
	}
	return BuildRelationshipResult(
		AssetRegistry, PackageName, MoveTemp(Dependencies), MaxResults, CategoryName, QueryName, TEXT("dependencies"), OutResult);
}

bool FVFXForgeAssetRegistryToolset::AuditAssetDependencyClosure(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureGameThread(OutResult)) return false;
	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	FString RootPackageName;
	TArray<FString> AllowedRoots;
	bool bHardOnly = false;
	int32 MaxDepth = 32;
	int32 MaxResults = DefaultMaxResults;
	if (!ResolveKnownAssetPackage(AssetRegistry, Input, RootPackageName, OutResult)
		|| !ReadAllowedRoots(Input, AllowedRoots, OutResult)
		|| !ReadOptionalBool(Input, TEXT("hard_only"), false, bHardOnly, OutResult)
		|| !ReadBoundedInteger(Input, TEXT("max_depth"), 32, 1, 64, MaxDepth, OutResult)
		|| !ReadMaxResults(Input, MaxResults, OutResult))
	{
		return false;
	}

	struct FPendingPackage
	{
		FName PackageName;
		int32 Depth = 0;
	};
	TArray<FPendingPackage> Pending = { { FName(*RootPackageName), 0 } };
	TSet<FName> Visited = { FName(*RootPackageName) };
	TArray<TSharedPtr<FJsonValue>> DependenciesJson;
	TArray<TSharedPtr<FJsonValue>> ViolationsJson;
	bool bTruncated = false;
	bool bDepthLimited = false;
	const UE::AssetRegistry::FDependencyQuery Query(
		bHardOnly ? UE::AssetRegistry::EDependencyQuery::Hard : UE::AssetRegistry::EDependencyQuery::NoRequirements);

	for (int32 PendingIndex = 0; PendingIndex < Pending.Num(); ++PendingIndex)
	{
		const FPendingPackage Current = Pending[PendingIndex];
		if (Current.Depth >= MaxDepth)
		{
			bDepthLimited = true;
			continue;
		}
		TArray<FAssetDependency> DirectDependencies;
		if (!AssetRegistry.GetDependencies(
			FAssetIdentifier(Current.PackageName),
			DirectDependencies,
			UE::AssetRegistry::EDependencyCategory::Package,
			Query))
		{
			OutResult = MakeAssetRegistryError(
				TEXT("DEPENDENCY_QUERY_FAILED"),
				FString::Printf(TEXT("Asset Registry could not query dependencies for %s."), *Current.PackageName.ToString()));
			return false;
		}
		DirectDependencies.Sort([](const FAssetDependency& A, const FAssetDependency& B) { return A.LexicalLess(B); });
		for (const FAssetDependency& Dependency : DirectDependencies)
		{
			const FName DependencyPackage = Dependency.AssetId.PackageName;
			if (DependencyPackage.IsNone() || Visited.Contains(DependencyPackage)) continue;
			if (DependenciesJson.Num() >= MaxResults)
			{
				bTruncated = true;
				continue;
			}
			Visited.Add(DependencyPackage);
			const FString DependencyPackageName = DependencyPackage.ToString();
			const bool bAllowed = IsUnderAnyRoot(DependencyPackageName, AllowedRoots);
			TSharedRef<FJsonObject> Entry = DependencyToJson(AssetRegistry, Dependency);
			Entry->SetStringField(TEXT("parent_package_name"), Current.PackageName.ToString());
			Entry->SetNumberField(TEXT("depth"), Current.Depth + 1);
			Entry->SetBoolField(TEXT("allowed"), bAllowed);
			const TSharedPtr<FJsonValue> EntryValue = MakeShared<FJsonValueObject>(Entry);
			DependenciesJson.Add(EntryValue);
			if (!bAllowed) ViolationsJson.Add(EntryValue);
			Pending.Add({ DependencyPackage, Current.Depth + 1 });
		}
	}

	TArray<TSharedPtr<FJsonValue>> AllowedRootsJson;
	for (const FString& Root : AllowedRoots)
	{
		AllowedRootsJson.Add(MakeShared<FJsonValueString>(Root));
	}
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), true);
	Result->SetStringField(TEXT("asset_package_name"), RootPackageName);
	Result->SetArrayField(TEXT("allowed_roots"), AllowedRootsJson);
	Result->SetBoolField(TEXT("hard_only"), bHardOnly);
	Result->SetNumberField(TEXT("max_depth"), MaxDepth);
	Result->SetNumberField(TEXT("visited_dependency_count"), DependenciesJson.Num());
	Result->SetNumberField(TEXT("violation_count"), ViolationsJson.Num());
	Result->SetBoolField(TEXT("clean"), ViolationsJson.IsEmpty() && !bTruncated && !bDepthLimited);
	Result->SetBoolField(TEXT("truncated"), bTruncated);
	Result->SetBoolField(TEXT("depth_limited"), bDepthLimited);
	Result->SetArrayField(TEXT("dependencies"), DependenciesJson);
	Result->SetArrayField(TEXT("violations"), ViolationsJson);
	AddRegistryState(AssetRegistry, Result);
	OutResult = Result;
	return true;
}

bool FVFXForgeAssetRegistryToolset::InspectAssetReferencers(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureGameThread(OutResult)) return false;
	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	FString PackageName;
	int32 MaxResults = DefaultMaxResults;
	UE::AssetRegistry::EDependencyCategory Category;
	UE::AssetRegistry::FDependencyQuery Query;
	FString CategoryName;
	FString QueryName;
	if (!ResolveKnownAssetPackage(AssetRegistry, Input, PackageName, OutResult)
		|| !ReadMaxResults(Input, MaxResults, OutResult)
		|| !ParseDependencyFilter(Input, Category, Query, CategoryName, QueryName, OutResult))
	{
		return false;
	}
	TArray<FAssetDependency> Referencers;
	if (!AssetRegistry.GetReferencers(FAssetIdentifier(FName(*PackageName)), Referencers, Category, Query))
	{
		OutResult = MakeAssetRegistryError(TEXT("REFERENCER_QUERY_FAILED"), TEXT("Asset Registry could not query referencers for the asset."));
		return false;
	}
	return BuildRelationshipResult(
		AssetRegistry, PackageName, MoveTemp(Referencers), MaxResults, CategoryName, QueryName, TEXT("referencers"), OutResult);
}

bool FVFXForgeAssetRegistryToolset::InspectStaticMeshSampling(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult) const
{
	if (!EnsureGameThread(OutResult)) return false;
	FString RequestedPath;
	FString ObjectPath;
	int32 LodIndex = 0;
	if (!ReadRequiredString(Input, TEXT("asset_path"), RequestedPath, OutResult)
		|| !NormalizeStaticMeshObjectPath(RequestedPath, ObjectPath, OutResult)
		|| !ReadSamplingLodIndex(Input, LodIndex, OutResult))
	{
		return false;
	}

	UObject* Loaded = StaticLoadObject(UObject::StaticClass(), nullptr, *ObjectPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Loaded)
	{
		OutResult = MakeAssetRegistryError(
			TEXT("ASSET_NOT_FOUND"),
			FString::Printf(TEXT("No loaded object at %s."), *ObjectPath));
		return false;
	}
	UStaticMesh* Mesh = Cast<UStaticMesh>(Loaded);
	if (!Mesh)
	{
		OutResult = MakeAssetRegistryError(
			TEXT("WRONG_ASSET_CLASS"),
			FString::Printf(
				TEXT("asset_path resolved to %s (%s), which is not a StaticMesh."),
				*Loaded->GetPathName(),
				*Loaded->GetClass()->GetPathName()));
		return false;
	}

	const bool bAllowCpuAccess = Mesh->bAllowCPUAccess;
	bool bCompilationPending = false;
#if WITH_EDITOR
	// Public completion query only. Do not call GetRenderData, HasValidNaniteData, or HasNaniteFallbackMesh first:
	// those enter WaitUntilAsyncPropertyReleased (StaticMesh.cpp:4836-4838).
	bCompilationPending = !Mesh->IsAsyncTaskComplete();
#endif

	TOptional<bool> RenderDataPresent;
	TOptional<bool> NaniteValid;
	TOptional<int32> LodCount;
	TOptional<int32> TriangleCount;
	TOptional<int32> VertexCount;
	TOptional<bool> FallbackPresent;
	FString FallbackEvaluation = TEXT("unavailable");
	const bool bPlatformReady = GDynamicRHI != nullptr;

	if (!bCompilationPending)
	{
		const FStaticMeshRenderData* RenderData = Mesh->GetRenderData();
		RenderDataPresent = RenderData != nullptr;
		if (RenderData != nullptr)
		{
			const int32 ObservedLodCount = Mesh->GetNumLODs();
			LodCount = ObservedLodCount;
			if (LodIndex >= ObservedLodCount)
			{
				OutResult = MakeAssetRegistryError(
					TEXT("INVALID_LOD"),
					FString::Printf(
						TEXT("lod_index %d is outside this mesh LOD range. Observed lod_count is %d."),
						LodIndex,
						ObservedLodCount));
				return false;
			}
			TriangleCount = Mesh->GetNumTriangles(LodIndex);
			VertexCount = Mesh->GetNumVertices(LodIndex);
			NaniteValid = Mesh->HasValidNaniteData();
			if (NaniteValid.Get(false))
			{
				if (bPlatformReady)
				{
					FallbackPresent = Mesh->HasNaniteFallbackMesh(GMaxRHIShaderPlatform);
					FallbackEvaluation = TEXT("evaluated");
				}
			}
			else
			{
				FallbackEvaluation = TEXT("not_applicable");
			}
		}
	}

	const bool bLodUsable = TriangleCount.IsSet()
		&& VertexCount.IsSet()
		&& TriangleCount.GetValue() > 0
		&& VertexCount.GetValue() > 0;
	const bool bNaniteObserved = NaniteValid.IsSet() && NaniteValid.GetValue();
	const bool bFallbackEvaluated = FallbackEvaluation == TEXT("evaluated") && FallbackPresent.IsSet();

	TArray<FString> Blockers;
	if (bCompilationPending)
	{
		Blockers.Add(TEXT("static mesh compilation is in progress; render data was not waited on or built"));
	}
	else if (!RenderDataPresent.Get(false))
	{
		Blockers.Add(TEXT("render data is unavailable"));
	}
	else if (!bLodUsable)
	{
		Blockers.Add(TEXT("requested LOD has no observed triangles or vertices"));
	}
	if (!bAllowCpuAccess)
	{
		Blockers.Add(TEXT("allow_cpu_access is false"));
	}
	if (bNaniteObserved && !bPlatformReady)
	{
		Blockers.Add(TEXT("Nanite fallback was not evaluated because no shader platform is active"));
	}
	else if (bFallbackEvaluated && !FallbackPresent.Get(false))
	{
		Blockers.Add(TEXT("Nanite fallback mesh is absent on the evaluated shader platform"));
	}

	FString Metadata = TEXT("eligible_metadata");
	if (bCompilationPending || !RenderDataPresent.Get(false) || !bLodUsable || (bNaniteObserved && !bFallbackEvaluated))
	{
		Metadata = TEXT("unavailable");
	}
	else if (!bAllowCpuAccess || (bFallbackEvaluated && !FallbackPresent.Get(false)))
	{
		Metadata = TEXT("blocked");
	}

	auto SetOptionalBool = [](const TSharedRef<FJsonObject>& Result, const TCHAR* Field, const TOptional<bool>& Value)
	{
		if (Value.IsSet()) Result->SetBoolField(Field, Value.GetValue());
		else Result->SetField(Field, MakeShared<FJsonValueNull>());
	};
	auto SetOptionalInt = [](const TSharedRef<FJsonObject>& Result, const TCHAR* Field, const TOptional<int32>& Value)
	{
		if (Value.IsSet()) Result->SetNumberField(Field, Value.GetValue());
		else Result->SetField(Field, MakeShared<FJsonValueNull>());
	};

	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), true);
	Result->SetStringField(TEXT("asset_path"), Mesh->GetPathName());
	Result->SetStringField(TEXT("class"), Mesh->GetClass()->GetName());
	Result->SetStringField(TEXT("class_path"), Mesh->GetClass()->GetPathName());
	Result->SetBoolField(TEXT("allow_cpu_access"), bAllowCpuAccess);
	SetOptionalBool(Result, TEXT("render_data_present"), RenderDataPresent);
	SetOptionalInt(Result, TEXT("lod_count"), LodCount);
	Result->SetNumberField(TEXT("lod_index"), LodIndex);
	SetOptionalInt(Result, TEXT("triangle_count"), TriangleCount);
	SetOptionalInt(Result, TEXT("vertex_count"), VertexCount);
	SetOptionalBool(Result, TEXT("nanite_valid"), NaniteValid);
	Result->SetStringField(TEXT("fallback_evaluation"), FallbackEvaluation);
	Result->SetBoolField(TEXT("fallback_evaluation_available"), bFallbackEvaluated);
	SetOptionalBool(Result, TEXT("fallback_present"), FallbackPresent);
	if (bFallbackEvaluated)
	{
		Result->SetNumberField(TEXT("shader_platform"), static_cast<int32>(GMaxRHIShaderPlatform));
	}
	else
	{
		Result->SetField(TEXT("shader_platform"), MakeShared<FJsonValueNull>());
	}
	Result->SetStringField(TEXT("cpu_triangle_sampling_metadata"), Metadata);
	AddStringArray(Result, TEXT("blockers"), Blockers);
	Result->SetBoolField(TEXT("runtime_guarantee"), false);
	Result->SetStringField(
		TEXT("runtime_guarantee_reason"),
		TEXT("Loaded-asset metadata is not a CPU buffer readout or a sampling result. Niagara InitPerInstanceData still resolves Source, a mesh parameter, an attach parent, or DefaultMesh, then applies the Nanite fallback check, bAllowCPUAccess against the VM functions bound on that system, and LOD availability for that system's shader platform."));
	OutResult = Result;
	return true;
}
