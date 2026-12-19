#pragma once

#include "CoreMinimal.h"

class FJsonObject;
class FJsonValue;
class FProperty;
class UObject;
class UStruct;

/**
 * Loss-aware read-only reflection used by the recipe inspectors.
 *
 * The normal Niagara property codec intentionally supports only values the writer can safely accept.
 * A recipe reader has a different contract: containers, bindings and engine structs must remain visible
 * even when VFXForge cannot write them. Unsupported leaf types therefore fall back to Unreal export text
 * and are counted instead of being silently returned as null.
 */
namespace VFXForgeReflectionSnapshot
{
struct FOptions
{
	int32 MaxDepth = 16;
	int32 MaxContainerEntries = 8192;
	bool bEditableOnly = false;
	bool bIncludeTransient = false;
	bool bIncludeDeprecated = false;
};

struct FStats
{
	int32 PropertiesVisited = 0;
	int32 PropertiesSerialized = 0;
	int32 ExportTextFallbacks = 0;
	int32 TruncatedValues = 0;
	TSet<FString> FallbackTypes;

	TSharedRef<FJsonObject> ToJson() const;
};

TSharedRef<FJsonObject> SnapshotObject(
	const UObject& Object,
	const FOptions& Options,
	FStats& InOutStats);

TSharedRef<FJsonObject> SnapshotStruct(
	const UStruct& Struct,
	const void* StructData,
	const FOptions& Options,
	FStats& InOutStats);

TSharedRef<FJsonValue> SnapshotProperty(
	const FProperty& Property,
	const void* Container,
	const FOptions& Options,
	FStats& InOutStats);
}
