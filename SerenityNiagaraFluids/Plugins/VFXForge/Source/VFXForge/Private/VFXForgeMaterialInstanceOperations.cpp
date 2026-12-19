#include "VFXForgeMaterialInstanceOperations.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstance.h"
#include "Materials/MaterialParameters.h"
#include "Materials/MaterialRenderProxy.h"
#include "Engine/Texture.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/PackageName.h"
#include "ScopedTransaction.h"
#include "StaticParameterSet.h"
#include "UObject/UObjectGlobals.h"

namespace
{
constexpr int32 MaxParametersPerType = 128;

struct FScalarWrite { FMaterialParameterInfo Info; FString Name; float Value = 0.0f; };
struct FVectorWrite { FMaterialParameterInfo Info; FString Name; FLinearColor Value; };
struct FTextureWrite { FMaterialParameterInfo Info; FString Name; UTexture* Value = nullptr; };
struct FStaticSwitchWrite { FMaterialParameterInfo Info; FString Name; bool Value = false; FGuid ExpressionGuid; };
enum class EMIResetType : uint8 { Scalar, Vector, Texture };
struct FResetTarget { EMIResetType Type = EMIResetType::Scalar; FMaterialParameterInfo Info; FString Name; };

TSharedRef<FJsonObject> MakeMIError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), false);
	Result->SetStringField(TEXT("error_code"), Code);
	Result->SetStringField(TEXT("error_message"), Message);
	return Result;
}

bool EnsureMIGameThread(TSharedPtr<FJsonObject>& OutResult)
{
	if (IsInGameThread()) return true;
	OutResult = MakeMIError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Material Instance UObject access must run on the Unreal game thread."));
	return false;
}

bool IsProjectPath(const FString& Path)
{
	return Path.StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive);
}

bool HasOnlyFields(const TSharedPtr<FJsonObject>& Object, const TSet<FString>& Allowed, TSharedPtr<FJsonObject>& OutResult)
{
	if (!Object.IsValid())
	{
		OutResult = MakeMIError(TEXT("INVALID_ARGUMENT"), TEXT("arguments must be an object."));
		return false;
	}
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Object->Values)
	{
		if (!Allowed.Contains(Pair.Key))
		{
			OutResult = MakeMIError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("Unknown argument field: %s."), *Pair.Key));
			return false;
		}
	}
	return true;
}

bool ReadMIRequiredString(const TSharedPtr<FJsonObject>& Object, const FString& Field, FString& OutValue, TSharedPtr<FJsonObject>& OutResult)
{
	if (!Object.IsValid() || !Object->TryGetStringField(Field, OutValue) || OutValue.IsEmpty())
	{
		OutResult = MakeMIError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s must be a non-empty string."), *Field));
		return false;
	}
	return true;
}

bool ReadRequiredBool(const TSharedPtr<FJsonObject>& Object, const FString& Field, bool& OutValue, TSharedPtr<FJsonObject>& OutResult)
{
	if (!Object.IsValid() || !Object->TryGetBoolField(Field, OutValue))
	{
		OutResult = MakeMIError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s must be a required boolean."), *Field));
		return false;
	}
	return true;
}

UMaterialInstanceConstant* LoadInstance(const FString& AssetPath, TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsProjectPath(AssetPath))
	{
		OutResult = MakeMIError(TEXT("TARGET_NOT_PROJECT_ASSET"), TEXT("Material Instance target assets must be under /Game/."));
		return nullptr;
	}
	UObject* Object = StaticLoadObject(UObject::StaticClass(), nullptr, *AssetPath);
	if (!Object)
	{
		OutResult = MakeMIError(TEXT("ASSET_NOT_FOUND"), FString::Printf(TEXT("No asset could be loaded at %s."), *AssetPath));
		return nullptr;
	}
	UMaterialInstanceConstant* Instance = Cast<UMaterialInstanceConstant>(Object);
	if (!Instance)
	{
		OutResult = MakeMIError(TEXT("ASSET_TYPE_MISMATCH"), TEXT("asset_path must resolve to UMaterialInstanceConstant."));
	}
	return Instance;
}

bool IsPackageReadOnly(UPackage& Package)
{
	const FString Filename = FPackageName::LongPackageNameToFilename(Package.GetName(), FPackageName::GetAssetPackageExtension());
	return !Filename.IsEmpty() && IFileManager::Get().FileExists(*Filename) && IFileManager::Get().IsReadOnly(*Filename);
}

FString AssociationName(const EMaterialParameterAssociation Association)
{
	const UEnum* Enum = StaticEnum<EMaterialParameterAssociation>();
	return Enum ? Enum->GetNameStringByValue(static_cast<int64>(Association)) : FString::FromInt(static_cast<int32>(Association));
}

bool SortInfo(const FMaterialParameterInfo& Left, const FMaterialParameterInfo& Right)
{
	if (Left.Name != Right.Name) return Left.Name.LexicalLess(Right.Name);
	if (Left.Association != Right.Association) return static_cast<uint8>(Left.Association) < static_cast<uint8>(Right.Association);
	return Left.Index < Right.Index;
}

bool FindParameterInfo(const TArray<FMaterialParameterInfo>& Infos, const FString& Name, FMaterialParameterInfo& OutInfo)
{
	const FName Requested(*Name);
	const FMaterialParameterInfo* First = nullptr;
	for (const FMaterialParameterInfo& Info : Infos)
	{
		if (Info.Name != Requested) continue;
		if (Info.Association == EMaterialParameterAssociation::GlobalParameter)
		{
			OutInfo = Info;
			return true;
		}
		if (!First) First = &Info;
	}
	if (First)
	{
		OutInfo = *First;
		return true;
	}
	return false;
}

bool ContainsParameterName(const TArray<FMaterialParameterInfo>& Infos, const FString& Name)
{
	const FName Requested(*Name);
	return Infos.ContainsByPredicate([Requested](const FMaterialParameterInfo& Info) { return Info.Name == Requested; });
}

void GatherParameterInfo(UMaterialInstanceConstant& Instance, TArray<FMaterialParameterInfo>& Scalars, TArray<FMaterialParameterInfo>& Vectors, TArray<FMaterialParameterInfo>& Textures)
{
	TArray<FGuid> Ids;
	Instance.GetAllScalarParameterInfo(Scalars, Ids);
	Ids.Reset();
	Instance.GetAllVectorParameterInfo(Vectors, Ids);
	Ids.Reset();
	Instance.GetAllTextureParameterInfo(Textures, Ids);
	Scalars.Sort(SortInfo);
	Vectors.Sort(SortInfo);
	Textures.Sort(SortInfo);
}

bool ReadOptionalArray(const TSharedPtr<FJsonObject>& Input, const FString& Field, const TArray<TSharedPtr<FJsonValue>>*& OutArray, TSharedPtr<FJsonObject>& OutResult)
{
	OutArray = nullptr;
	if (!Input->HasField(Field)) return true;
	const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
	if (!Input->TryGetArrayField(Field, Array) || !Array || Array->Num() > MaxParametersPerType)
	{
		OutResult = MakeMIError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("%s must be an array with at most %d items."), *Field, MaxParametersPerType));
		return false;
	}
	OutArray = Array;
	return true;
}

bool ReadParameterObject(const TSharedPtr<FJsonValue>& Value, const TSet<FString>& Fields, TSharedPtr<FJsonObject>& OutObject, TSharedPtr<FJsonObject>& OutResult)
{
	if (!Value.IsValid() || Value->Type != EJson::Object)
	{
		OutResult = MakeMIError(TEXT("INVALID_ARGUMENT"), TEXT("Each parameter item must be an object."));
		return false;
	}
	OutObject = Value->AsObject();
	return HasOnlyFields(OutObject, Fields, OutResult);
}

bool ValidateParameterName(const TSharedPtr<FJsonObject>& Object, FString& OutName, TSharedPtr<FJsonObject>& OutResult)
{
	if (!ReadMIRequiredString(Object, TEXT("name"), OutName, OutResult)) return false;
	if (OutName.Len() > 128)
	{
		OutResult = MakeMIError(TEXT("INVALID_ARGUMENT"), TEXT("Parameter names may contain at most 128 characters."));
		return false;
	}
	return true;
}

bool ResolveScalarWrites(const TArray<TSharedPtr<FJsonValue>>* Items, const TArray<FMaterialParameterInfo>& Scalars, const TArray<FMaterialParameterInfo>& Vectors, const TArray<FMaterialParameterInfo>& Textures, TArray<FScalarWrite>& OutWrites, TSharedPtr<FJsonObject>& OutResult)
{
	if (!Items) return true;
	TSet<FName> Names;
	for (const TSharedPtr<FJsonValue>& Item : *Items)
	{
		TSharedPtr<FJsonObject> Object;
		if (!ReadParameterObject(Item, { TEXT("name"), TEXT("value") }, Object, OutResult)) return false;
		FString Name;
		if (!ValidateParameterName(Object, Name, OutResult)) return false;
		const FName ParameterName(*Name);
		if (Names.Contains(ParameterName)) { OutResult = MakeMIError(TEXT("DUPLICATE_PARAMETER"), FString::Printf(TEXT("Scalar parameter %s occurs more than once."), *Name)); return false; }
		Names.Add(ParameterName);
		double Value = 0.0;
		if (!Object->TryGetNumberField(TEXT("value"), Value) || !FMath::IsFinite(Value)) { OutResult = MakeMIError(TEXT("INVALID_ARGUMENT"), TEXT("Scalar parameter value must be finite.")); return false; }
		FMaterialParameterInfo Info;
		if (!FindParameterInfo(Scalars, Name, Info))
		{
			OutResult = MakeMIError(ContainsParameterName(Vectors, Name) || ContainsParameterName(Textures, Name) ? TEXT("PARAMETER_TYPE_MISMATCH") : TEXT("PARAMETER_NOT_FOUND"), FString::Printf(TEXT("Scalar parameter %s is not available on the parent chain."), *Name));
			return false;
		}
		OutWrites.Add({ Info, Name, static_cast<float>(Value) });
	}
	return true;
}

bool ResolveVectorWrites(const TArray<TSharedPtr<FJsonValue>>* Items, const TArray<FMaterialParameterInfo>& Scalars, const TArray<FMaterialParameterInfo>& Vectors, const TArray<FMaterialParameterInfo>& Textures, TArray<FVectorWrite>& OutWrites, TSharedPtr<FJsonObject>& OutResult)
{
	if (!Items) return true;
	TSet<FName> Names;
	for (const TSharedPtr<FJsonValue>& Item : *Items)
	{
		TSharedPtr<FJsonObject> Object;
		if (!ReadParameterObject(Item, { TEXT("name"), TEXT("value") }, Object, OutResult)) return false;
		FString Name;
		if (!ValidateParameterName(Object, Name, OutResult)) return false;
		const FName ParameterName(*Name);
		if (Names.Contains(ParameterName)) { OutResult = MakeMIError(TEXT("DUPLICATE_PARAMETER"), FString::Printf(TEXT("Vector parameter %s occurs more than once."), *Name)); return false; }
		Names.Add(ParameterName);
		const TSharedPtr<FJsonObject>* Color = nullptr;
		if (!Object->TryGetObjectField(TEXT("value"), Color) || !Color || !Color->IsValid() || !HasOnlyFields(*Color, { TEXT("r"), TEXT("g"), TEXT("b"), TEXT("a") }, OutResult)) return false;
		double R = 0.0, G = 0.0, B = 0.0, A = 1.0;
		if (!(*Color)->TryGetNumberField(TEXT("r"), R) || !(*Color)->TryGetNumberField(TEXT("g"), G) || !(*Color)->TryGetNumberField(TEXT("b"), B) || ((*Color)->HasField(TEXT("a")) && !(*Color)->TryGetNumberField(TEXT("a"), A)) || !FMath::IsFinite(R) || !FMath::IsFinite(G) || !FMath::IsFinite(B) || !FMath::IsFinite(A)) { OutResult = MakeMIError(TEXT("INVALID_ARGUMENT"), TEXT("Vector parameter value must provide finite r, g, b, and optional a.")); return false; }
		FMaterialParameterInfo Info;
		if (!FindParameterInfo(Vectors, Name, Info))
		{
			OutResult = MakeMIError(ContainsParameterName(Scalars, Name) || ContainsParameterName(Textures, Name) ? TEXT("PARAMETER_TYPE_MISMATCH") : TEXT("PARAMETER_NOT_FOUND"), FString::Printf(TEXT("Vector parameter %s is not available on the parent chain."), *Name));
			return false;
		}
		OutWrites.Add({ Info, Name, FLinearColor(static_cast<float>(R), static_cast<float>(G), static_cast<float>(B), static_cast<float>(A)) });
	}
	return true;
}

bool ResolveTextureWrites(const TArray<TSharedPtr<FJsonValue>>* Items, const TArray<FMaterialParameterInfo>& Scalars, const TArray<FMaterialParameterInfo>& Vectors, const TArray<FMaterialParameterInfo>& Textures, TArray<FTextureWrite>& OutWrites, TSharedPtr<FJsonObject>& OutResult)
{
	if (!Items) return true;
	TSet<FName> Names;
	for (const TSharedPtr<FJsonValue>& Item : *Items)
	{
		TSharedPtr<FJsonObject> Object;
		if (!ReadParameterObject(Item, { TEXT("name"), TEXT("texture_path") }, Object, OutResult)) return false;
		FString Name, TexturePath;
		if (!ValidateParameterName(Object, Name, OutResult) || !ReadMIRequiredString(Object, TEXT("texture_path"), TexturePath, OutResult)) return false;
		const FName ParameterName(*Name);
		if (Names.Contains(ParameterName)) { OutResult = MakeMIError(TEXT("DUPLICATE_PARAMETER"), FString::Printf(TEXT("Texture parameter %s occurs more than once."), *Name)); return false; }
		Names.Add(ParameterName);
		FMaterialParameterInfo Info;
		if (!FindParameterInfo(Textures, Name, Info))
		{
			OutResult = MakeMIError(ContainsParameterName(Scalars, Name) || ContainsParameterName(Vectors, Name) ? TEXT("PARAMETER_TYPE_MISMATCH") : TEXT("PARAMETER_NOT_FOUND"), FString::Printf(TEXT("Texture parameter %s is not available on the parent chain."), *Name));
			return false;
		}
		UTexture* Texture = Cast<UTexture>(StaticLoadObject(UObject::StaticClass(), nullptr, *TexturePath));
		if (!Texture) { OutResult = MakeMIError(TEXT("TEXTURE_NOT_FOUND"), FString::Printf(TEXT("texture_path does not resolve to UTexture: %s."), *TexturePath)); return false; }
		OutWrites.Add({ Info, Name, Texture });
	}
	return true;
}

bool ResolveStaticSwitchWrites(
	const TArray<TSharedPtr<FJsonValue>>* Items,
	const TArray<FMaterialParameterInfo>& Scalars,
	const TArray<FMaterialParameterInfo>& Vectors,
	const TArray<FMaterialParameterInfo>& Textures,
	const TArray<FMaterialParameterInfo>& StaticSwitches,
	const TArray<FGuid>& StaticSwitchIds,
	TArray<FStaticSwitchWrite>& OutWrites,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!Items) return true;
	TSet<FName> Names;
	for (const TSharedPtr<FJsonValue>& Item : *Items)
	{
		TSharedPtr<FJsonObject> Object;
		if (!ReadParameterObject(Item, { TEXT("name"), TEXT("value") }, Object, OutResult)) return false;
		FString Name;
		bool bValue = false;
		if (!ValidateParameterName(Object, Name, OutResult)) return false;
		if (!Object->TryGetBoolField(TEXT("value"), bValue))
		{
			OutResult = MakeMIError(TEXT("INVALID_ARGUMENT"), TEXT("Static switch parameter value must be boolean."));
			return false;
		}
		const FName ParameterName(*Name);
		if (Names.Contains(ParameterName))
		{
			OutResult = MakeMIError(TEXT("DUPLICATE_PARAMETER"), FString::Printf(TEXT("Static switch parameter %s occurs more than once."), *Name));
			return false;
		}
		Names.Add(ParameterName);

		int32 FirstIndex = INDEX_NONE;
		int32 SelectedIndex = INDEX_NONE;
		for (int32 Index = 0; Index < StaticSwitches.Num(); ++Index)
		{
			if (StaticSwitches[Index].Name != ParameterName) continue;
			if (FirstIndex == INDEX_NONE) FirstIndex = Index;
			if (StaticSwitches[Index].Association == EMaterialParameterAssociation::GlobalParameter)
			{
				SelectedIndex = Index;
				break;
			}
		}
		if (SelectedIndex == INDEX_NONE) SelectedIndex = FirstIndex;
		if (SelectedIndex == INDEX_NONE)
		{
			const bool bTypeMismatch = ContainsParameterName(Scalars, Name)
				|| ContainsParameterName(Vectors, Name)
				|| ContainsParameterName(Textures, Name);
			OutResult = MakeMIError(
				bTypeMismatch ? TEXT("PARAMETER_TYPE_MISMATCH") : TEXT("PARAMETER_NOT_FOUND"),
				FString::Printf(TEXT("Static switch parameter %s is not available on the parent chain."), *Name));
			return false;
		}
		const FGuid ExpressionGuid = StaticSwitchIds.IsValidIndex(SelectedIndex) ? StaticSwitchIds[SelectedIndex] : FGuid();
		OutWrites.Add({ StaticSwitches[SelectedIndex], Name, bValue, ExpressionGuid });
	}
	return true;
}

bool ResolveResetEntries(
	const TArray<TSharedPtr<FJsonValue>>* Items,
	const TArray<FMaterialParameterInfo>& Scalars,
	const TArray<FMaterialParameterInfo>& Vectors,
	const TArray<FMaterialParameterInfo>& Textures,
	TArray<FResetTarget>& OutResets,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!Items) return true;
	TSet<TPair<FName, uint8>> SeenIdentities;
	for (const TSharedPtr<FJsonValue>& Item : *Items)
	{
		TSharedPtr<FJsonObject> Object;
		if (!ReadParameterObject(Item, { TEXT("name"), TEXT("type") }, Object, OutResult)) return false;
		FString Name;
		if (!ValidateParameterName(Object, Name, OutResult)) return false;
		FString TypeStr;
		if (!ReadMIRequiredString(Object, TEXT("type"), TypeStr, OutResult)) return false;

		EMIResetType ResetType;
		const TArray<FMaterialParameterInfo>* TargetInfos = nullptr;
		if (TypeStr == TEXT("scalar"))
		{
			ResetType = EMIResetType::Scalar;
			TargetInfos = &Scalars;
		}
		else if (TypeStr == TEXT("vector"))
		{
			ResetType = EMIResetType::Vector;
			TargetInfos = &Vectors;
		}
		else if (TypeStr == TEXT("texture"))
		{
			ResetType = EMIResetType::Texture;
			TargetInfos = &Textures;
		}
		else
		{
			OutResult = MakeMIError(TEXT("INVALID_ARGUMENT"), FString::Printf(TEXT("Reset parameter type '%s' must be 'scalar', 'vector', or 'texture'."), *TypeStr));
			return false;
		}

		const FName ParameterName(*Name);
		const TPair<FName, uint8> IdentityKey(ParameterName, static_cast<uint8>(ResetType));
		if (SeenIdentities.Contains(IdentityKey))
		{
			OutResult = MakeMIError(TEXT("DUPLICATE_PARAMETER"), FString::Printf(TEXT("Duplicate %s reset parameter: %s."), *TypeStr, *Name));
			return false;
		}
		SeenIdentities.Add(IdentityKey);

		TArray<FMaterialParameterInfo> MatchingInfos;
		for (const FMaterialParameterInfo& Candidate : *TargetInfos)
		{
			if (Candidate.Name == ParameterName)
			{
				MatchingInfos.Add(Candidate);
			}
		}

		if (MatchingInfos.IsEmpty())
		{
			OutResult = MakeMIError(TEXT("PARAMETER_NOT_FOUND"), FString::Printf(TEXT("Reset parameter %s (%s) was not found on the parent chain."), *Name, *TypeStr));
			return false;
		}

		TArray<FMaterialParameterInfo> GlobalMatches;
		for (const FMaterialParameterInfo& Match : MatchingInfos)
		{
			if (Match.Association == EMaterialParameterAssociation::GlobalParameter)
			{
				GlobalMatches.Add(Match);
			}
		}

		if (GlobalMatches.IsEmpty())
		{
			OutResult = MakeMIError(TEXT("AMBIGUOUS_OR_LAYERED_PARAMETER"), FString::Printf(TEXT("Reset parameter %s (%s) only exists as a layered/blend parameter and cannot be targeted as global."), *Name, *TypeStr));
			return false;
		}

		if (GlobalMatches.Num() > 1)
		{
			OutResult = MakeMIError(TEXT("AMBIGUOUS_OR_LAYERED_PARAMETER"), FString::Printf(TEXT("Reset parameter %s (%s) has multiple global parameter definitions."), *Name, *TypeStr));
			return false;
		}

		OutResets.Add({ ResetType, GlobalMatches[0], Name });
	}
	return true;
}

TSharedRef<FJsonObject> MakeOverrideObject(const FMaterialParameterInfo& Info)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("name"), Info.Name.ToString());
	Result->SetStringField(TEXT("association"), AssociationName(Info.Association));
	Result->SetNumberField(TEXT("index"), Info.Index);
	return Result;
}

void MarkWriterCompatibility(
	const TSharedRef<FJsonObject>& Item,
	const FMaterialParameterInfo& Info,
	const TArray<FMaterialParameterInfo>& AvailableInfos)
{
	const bool bWriterSupported = AvailableInfos.Contains(Info);
	Item->SetBoolField(TEXT("writer_supported"), bWriterSupported);
	Item->SetBoolField(TEXT("orphaned_or_stale"), !bWriterSupported);
	if (!bWriterSupported)
	{
		Item->SetStringField(TEXT("writer_reason"), TEXT("This serialized override is not present on the current parent chain, so set_material_instance_parameters will refuse it until the parent exposes it again."));
	}
}
}

bool FVFXForgeMaterialInstanceOperations::Inspect(const FString& AssetPath, TSharedPtr<FJsonObject>& OutResult)
{
	if (!EnsureMIGameThread(OutResult)) return false;
	UMaterialInstanceConstant* Instance = LoadInstance(AssetPath, OutResult);
	if (!Instance) return false;

	TArray<FScalarParameterValue> Scalars = Instance->ScalarParameterValues;
	TArray<FVectorParameterValue> Vectors = Instance->VectorParameterValues;
	TArray<FTextureParameterValue> Textures = Instance->TextureParameterValues;
	TArray<FStaticSwitchParameter> StaticSwitches = Instance->GetStaticParameters().StaticSwitchParameters;
	TArray<FMaterialParameterInfo> AvailableScalars, AvailableVectors, AvailableTextures, AvailableStaticSwitches;
	GatherParameterInfo(*Instance, AvailableScalars, AvailableVectors, AvailableTextures);
	TArray<FGuid> StaticSwitchIds;
	Instance->GetAllStaticSwitchParameterInfo(AvailableStaticSwitches, StaticSwitchIds);
	Scalars.Sort([](const FScalarParameterValue& A, const FScalarParameterValue& B) { return SortInfo(A.ParameterInfo, B.ParameterInfo); });
	Vectors.Sort([](const FVectorParameterValue& A, const FVectorParameterValue& B) { return SortInfo(A.ParameterInfo, B.ParameterInfo); });
	Textures.Sort([](const FTextureParameterValue& A, const FTextureParameterValue& B) { return SortInfo(A.ParameterInfo, B.ParameterInfo); });
	StaticSwitches.Sort([](const FStaticSwitchParameter& A, const FStaticSwitchParameter& B) { return SortInfo(A.ParameterInfo, B.ParameterInfo); });

	TArray<TSharedPtr<FJsonValue>> ScalarValues, VectorValues, TextureValues, StaticSwitchValues;
	for (const FScalarParameterValue& Value : Scalars)
	{
		TSharedRef<FJsonObject> Item = MakeOverrideObject(Value.ParameterInfo);
		Item->SetNumberField(TEXT("value"), Value.ParameterValue);
		MarkWriterCompatibility(Item, Value.ParameterInfo, AvailableScalars);
		ScalarValues.Add(MakeShared<FJsonValueObject>(Item));
	}
	for (const FVectorParameterValue& Value : Vectors)
	{
		TSharedRef<FJsonObject> Item = MakeOverrideObject(Value.ParameterInfo);
		TSharedRef<FJsonObject> Color = MakeShared<FJsonObject>();
		Color->SetNumberField(TEXT("r"), Value.ParameterValue.R); Color->SetNumberField(TEXT("g"), Value.ParameterValue.G);
		Color->SetNumberField(TEXT("b"), Value.ParameterValue.B); Color->SetNumberField(TEXT("a"), Value.ParameterValue.A);
		Item->SetObjectField(TEXT("value"), Color);
		MarkWriterCompatibility(Item, Value.ParameterInfo, AvailableVectors);
		VectorValues.Add(MakeShared<FJsonValueObject>(Item));
	}
	for (const FTextureParameterValue& Value : Textures)
	{
		TSharedRef<FJsonObject> Item = MakeOverrideObject(Value.ParameterInfo);
		Item->SetStringField(TEXT("texture_path"), Value.ParameterValue ? Value.ParameterValue->GetPathName() : FString());
		MarkWriterCompatibility(Item, Value.ParameterInfo, AvailableTextures);
		TextureValues.Add(MakeShared<FJsonValueObject>(Item));
	}
	for (const FStaticSwitchParameter& Value : StaticSwitches)
	{
		TSharedRef<FJsonObject> Item = MakeOverrideObject(Value.ParameterInfo);
		Item->SetBoolField(TEXT("value"), Value.Value);
		Item->SetBoolField(TEXT("override"), Value.bOverride);
		MarkWriterCompatibility(Item, Value.ParameterInfo, AvailableStaticSwitches);
		StaticSwitchValues.Add(MakeShared<FJsonValueObject>(Item));
	}


	AvailableScalars.Sort([](const FMaterialParameterInfo& A, const FMaterialParameterInfo& B) { return SortInfo(A, B); });
	AvailableVectors.Sort([](const FMaterialParameterInfo& A, const FMaterialParameterInfo& B) { return SortInfo(A, B); });
	AvailableTextures.Sort([](const FMaterialParameterInfo& A, const FMaterialParameterInfo& B) { return SortInfo(A, B); });

	TArray<TSharedPtr<FJsonValue>> ParameterValues;
	for (const FMaterialParameterInfo& Info : AvailableScalars)
	{
		TSharedRef<FJsonObject> Item = MakeShared<FJsonObject>();
		Item->SetStringField(TEXT("type"), TEXT("scalar"));
		Item->SetStringField(TEXT("name"), Info.Name.ToString());
		Item->SetStringField(TEXT("association"), AssociationName(Info.Association));
		Item->SetNumberField(TEXT("index"), Info.Index);

		float OutScalar = 0.0f;
		const bool bResolved = Instance->GetScalarParameterValue(FHashedMaterialParameterInfo(Info), OutScalar, false);
		if (bResolved && !FMath::IsFinite(OutScalar))
		{
			Item->SetBoolField(TEXT("value_resolved"), false);
			Item->SetField(TEXT("effective_value"), MakeShared<FJsonValueNull>());
			Item->SetStringField(TEXT("value_error"), TEXT("Non-finite numeric value."));
		}
		else if (bResolved)
		{
			Item->SetBoolField(TEXT("value_resolved"), true);
			Item->SetNumberField(TEXT("effective_value"), OutScalar);
		}
		else
		{
			Item->SetBoolField(TEXT("value_resolved"), false);
			Item->SetField(TEXT("effective_value"), MakeShared<FJsonValueNull>());
		}

		const bool bOverridden = Instance->ScalarParameterValues.ContainsByPredicate(
			[&Info](const FScalarParameterValue& Override) { return Override.ParameterInfo == Info; });
		Item->SetBoolField(TEXT("is_overridden_in_instance"), bOverridden);
		ParameterValues.Add(MakeShared<FJsonValueObject>(Item));
	}

	for (const FMaterialParameterInfo& Info : AvailableVectors)
	{
		TSharedRef<FJsonObject> Item = MakeShared<FJsonObject>();
		Item->SetStringField(TEXT("type"), TEXT("vector"));
		Item->SetStringField(TEXT("name"), Info.Name.ToString());
		Item->SetStringField(TEXT("association"), AssociationName(Info.Association));
		Item->SetNumberField(TEXT("index"), Info.Index);

		FLinearColor OutVector = FLinearColor::Black;
		const bool bResolved = Instance->GetVectorParameterValue(FHashedMaterialParameterInfo(Info), OutVector, false);
		if (bResolved && (!FMath::IsFinite(OutVector.R) || !FMath::IsFinite(OutVector.G) || !FMath::IsFinite(OutVector.B) || !FMath::IsFinite(OutVector.A)))
		{
			Item->SetBoolField(TEXT("value_resolved"), false);
			Item->SetField(TEXT("effective_value"), MakeShared<FJsonValueNull>());
			Item->SetStringField(TEXT("value_error"), TEXT("Non-finite numeric value."));
		}
		else if (bResolved)
		{
			Item->SetBoolField(TEXT("value_resolved"), true);
			TSharedRef<FJsonObject> ColorObj = MakeShared<FJsonObject>();
			ColorObj->SetNumberField(TEXT("r"), OutVector.R);
			ColorObj->SetNumberField(TEXT("g"), OutVector.G);
			ColorObj->SetNumberField(TEXT("b"), OutVector.B);
			ColorObj->SetNumberField(TEXT("a"), OutVector.A);
			Item->SetObjectField(TEXT("effective_value"), ColorObj);
		}
		else
		{
			Item->SetBoolField(TEXT("value_resolved"), false);
			Item->SetField(TEXT("effective_value"), MakeShared<FJsonValueNull>());
		}

		const bool bOverridden = Instance->VectorParameterValues.ContainsByPredicate(
			[&Info](const FVectorParameterValue& Override) { return Override.ParameterInfo == Info; });
		Item->SetBoolField(TEXT("is_overridden_in_instance"), bOverridden);
		ParameterValues.Add(MakeShared<FJsonValueObject>(Item));
	}

	for (const FMaterialParameterInfo& Info : AvailableTextures)
	{
		TSharedRef<FJsonObject> Item = MakeShared<FJsonObject>();
		Item->SetStringField(TEXT("type"), TEXT("texture"));
		Item->SetStringField(TEXT("name"), Info.Name.ToString());
		Item->SetStringField(TEXT("association"), AssociationName(Info.Association));
		Item->SetNumberField(TEXT("index"), Info.Index);

		UTexture* OutTexture = nullptr;
		const bool bResolved = Instance->GetTextureParameterValue(FHashedMaterialParameterInfo(Info), OutTexture, false);
		Item->SetBoolField(TEXT("value_resolved"), bResolved);
		if (bResolved)
		{
			if (OutTexture)
			{
				Item->SetStringField(TEXT("effective_value"), OutTexture->GetPathName());
			}
			else
			{
				Item->SetField(TEXT("effective_value"), MakeShared<FJsonValueNull>());
			}
		}
		else
		{
			Item->SetField(TEXT("effective_value"), MakeShared<FJsonValueNull>());
		}

		const bool bOverridden = Instance->TextureParameterValues.ContainsByPredicate(
			[&Info](const FTextureParameterValue& Override) { return Override.ParameterInfo == Info; });
		Item->SetBoolField(TEXT("is_overridden_in_instance"), bOverridden);
		ParameterValues.Add(MakeShared<FJsonValueObject>(Item));
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), Instance->GetPathName());
	OutResult->SetStringField(TEXT("parent_path"), Instance->Parent ? Instance->Parent->GetPathName() : FString());
	OutResult->SetBoolField(TEXT("package_dirty"), Instance->GetOutermost()->IsDirty());
	OutResult->SetArrayField(TEXT("scalar_overrides"), ScalarValues);
	OutResult->SetArrayField(TEXT("vector_overrides"), VectorValues);
	OutResult->SetArrayField(TEXT("texture_overrides"), TextureValues);
	OutResult->SetArrayField(TEXT("static_switch_overrides"), StaticSwitchValues);
	OutResult->SetArrayField(TEXT("parameters"), ParameterValues);
	return true;
}

bool FVFXForgeMaterialInstanceOperations::Create(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	// analysis_id is injected by the Knowledge Gate schema layer; include it in the
	// allowlist so HasOnlyFields() does not reject a well-formed gated call.
	if (!EnsureMIGameThread(OutResult) || !HasOnlyFields(Input, { TEXT("asset_path"), TEXT("package_path"), TEXT("asset_name"), TEXT("parent_material_path"), TEXT("save_asset"), TEXT("analysis_id") }, OutResult)) return false;
	FString ParentPath;
	bool bSaveAsset = false;
	if (!ReadMIRequiredString(Input, TEXT("parent_material_path"), ParentPath, OutResult) || !ReadRequiredBool(Input, TEXT("save_asset"), bSaveAsset, OutResult)) return false;

	FString PackageName;
	FString AssetName;
	FString AssetPath;
	const bool bHasAssetPath = Input->HasField(TEXT("asset_path"));
	const bool bHasPackagePath = Input->HasField(TEXT("package_path"));
	const bool bHasAssetName = Input->HasField(TEXT("asset_name"));
	if (bHasAssetPath == (bHasPackagePath || bHasAssetName))
	{
		OutResult = MakeMIError(TEXT("INVALID_ARGUMENT"), TEXT("Provide asset_path, or provide both package_path and asset_name."));
		return false;
	}
	if (bHasAssetPath)
	{
		FString DestinationPath;
		if (!ReadMIRequiredString(Input, TEXT("asset_path"), DestinationPath, OutResult)) return false;
		int32 ObjectDelimiter = INDEX_NONE;
		if (DestinationPath.FindLastChar(TCHAR('.'), ObjectDelimiter))
		{
			PackageName = DestinationPath.Left(ObjectDelimiter);
			AssetName = DestinationPath.Mid(ObjectDelimiter + 1);
			if (AssetName != FPackageName::GetLongPackageAssetName(PackageName))
			{
				OutResult = MakeMIError(TEXT("INVALID_ARGUMENT"), TEXT("asset_path object name must match its long package asset name."));
				return false;
			}
		}
		else
		{
			PackageName = DestinationPath;
			AssetName = FPackageName::GetLongPackageAssetName(PackageName);
		}
	}
	else
	{
		FString PackagePath;
		if (!ReadMIRequiredString(Input, TEXT("package_path"), PackagePath, OutResult) || !ReadMIRequiredString(Input, TEXT("asset_name"), AssetName, OutResult)) return false;
		PackageName = PackagePath / AssetName;
	}
	if (!IsProjectPath(PackageName) || !FPackageName::IsValidLongPackageName(PackageName) || AssetName.IsEmpty() || !FName::IsValidXName(AssetName, FString(INVALID_OBJECTNAME_CHARACTERS)))
	{
		OutResult = MakeMIError(TEXT("TARGET_NOT_PROJECT_ASSET"), TEXT("Destination must be a valid /Game/ long package path and asset name."));
		return false;
	}
	AssetPath = FString::Printf(TEXT("%s.%s"), *PackageName, *AssetName);
	UPackage* ExistingPackage = FindPackage(nullptr, *PackageName);
	if (FPackageName::DoesPackageExist(PackageName) || (ExistingPackage && FindObject<UObject>(ExistingPackage, *AssetName)))
	{
		OutResult = MakeMIError(TEXT("ASSET_ALREADY_EXISTS"), FString::Printf(TEXT("Destination package already exists: %s."), *PackageName));
		return false;
	}
	UObject* ParentObject = StaticLoadObject(UObject::StaticClass(), nullptr, *ParentPath);
	if (!ParentObject) { OutResult = MakeMIError(TEXT("ASSET_NOT_FOUND"), FString::Printf(TEXT("Parent asset was not found: %s."), *ParentPath)); return false; }
	UMaterialInterface* Parent = Cast<UMaterialInterface>(ParentObject);
	if (!Parent) { OutResult = MakeMIError(TEXT("ASSET_TYPE_MISMATCH"), TEXT("parent_material_path must resolve to UMaterialInterface.")); return false; }

	FScopedTransaction Transaction(NSLOCTEXT("VFXForge", "CreateMaterialInstance", "Create Forge Material Instance"));
	UPackage* Package = CreatePackage(*PackageName);
	const bool bPackageWasDirty = Package->IsDirty();
	UMaterialInstanceConstant* Instance = NewObject<UMaterialInstanceConstant>(Package, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
	if (!Instance) { Transaction.Cancel(); OutResult = MakeMIError(TEXT("CREATE_FAILED"), TEXT("UMaterialInstanceConstant could not be created.")); return false; }
	Instance->Modify();
	Instance->SetParentEditorOnly(Parent);
	Instance->PostEditChange();
	FAssetRegistryModule::AssetCreated(Instance);
	bool bSaved = false;
	if (bSaveAsset)
	{
		bSaved = UEditorLoadingAndSavingUtils::SavePackages({ Package }, false);
		if (!bSaved)
		{
			FAssetRegistryModule::AssetDeleted(Instance);
			Instance->ClearFlags(RF_Public | RF_Standalone);
			Instance->MarkAsGarbage();
			Package->SetDirtyFlag(bPackageWasDirty);
			Transaction.Cancel();
			OutResult = MakeMIError(TEXT("SAVE_FAILED"), TEXT("Material Instance creation was rolled back because its package could not be saved."));
			return false;
		}
	}
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), AssetPath);
	OutResult->SetStringField(TEXT("parent_path"), Parent->GetPathName());
	OutResult->SetBoolField(TEXT("saved"), bSaved);
	OutResult->SetBoolField(TEXT("package_dirty"), Package->IsDirty());
	return true;
}

bool FVFXForgeMaterialInstanceOperations::SetParameters(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult)
{
	// analysis_id is injected by the Knowledge Gate schema layer; include it in the
	// allowlist so HasOnlyFields() does not reject a well-formed gated call.
	if (!EnsureMIGameThread(OutResult) || !HasOnlyFields(Input, { TEXT("asset_path"), TEXT("scalar_parameters"), TEXT("vector_parameters"), TEXT("texture_parameters"), TEXT("static_switch_parameters"), TEXT("reset_parameters"), TEXT("save_asset"), TEXT("analysis_id") }, OutResult)) return false;
	FString AssetPath;
	bool bSaveAsset = false;
	if (!ReadMIRequiredString(Input, TEXT("asset_path"), AssetPath, OutResult) || !ReadRequiredBool(Input, TEXT("save_asset"), bSaveAsset, OutResult)) return false;
	UMaterialInstanceConstant* Instance = LoadInstance(AssetPath, OutResult);
	if (!Instance) return false;
	if (IsPackageReadOnly(*Instance->GetOutermost())) { OutResult = MakeMIError(TEXT("TARGET_READ_ONLY"), TEXT("The Material Instance package is read-only.")); return false; }

	const TArray<TSharedPtr<FJsonValue>>* ScalarItems = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* VectorItems = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* TextureItems = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* StaticSwitchItems = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* ResetItems = nullptr;
	if (!ReadOptionalArray(Input, TEXT("scalar_parameters"), ScalarItems, OutResult)
		|| !ReadOptionalArray(Input, TEXT("vector_parameters"), VectorItems, OutResult)
		|| !ReadOptionalArray(Input, TEXT("texture_parameters"), TextureItems, OutResult)
		|| !ReadOptionalArray(Input, TEXT("static_switch_parameters"), StaticSwitchItems, OutResult)
		|| !ReadOptionalArray(Input, TEXT("reset_parameters"), ResetItems, OutResult)) return false;
	if ((!ScalarItems || ScalarItems->IsEmpty())
		&& (!VectorItems || VectorItems->IsEmpty())
		&& (!TextureItems || TextureItems->IsEmpty())
		&& (!StaticSwitchItems || StaticSwitchItems->IsEmpty())
		&& (!ResetItems || ResetItems->IsEmpty()))
	{
		OutResult = MakeMIError(TEXT("EMPTY_PARAMETER_BATCH"), TEXT("Provide at least one scalar, vector, texture, static switch, or reset parameter."));
		return false;
	}

	TArray<FMaterialParameterInfo> Scalars, Vectors, Textures;
	GatherParameterInfo(*Instance, Scalars, Vectors, Textures);
	TArray<FMaterialParameterInfo> StaticSwitches;
	TArray<FGuid> StaticSwitchIds;
	Instance->GetAllStaticSwitchParameterInfo(StaticSwitches, StaticSwitchIds);
	TArray<FScalarWrite> ScalarWrites;
	TArray<FVectorWrite> VectorWrites;
	TArray<FTextureWrite> TextureWrites;
	TArray<FStaticSwitchWrite> StaticSwitchWrites;
	TArray<FResetTarget> ResetEntries;
	if (!ResolveScalarWrites(ScalarItems, Scalars, Vectors, Textures, ScalarWrites, OutResult)
		|| !ResolveVectorWrites(VectorItems, Scalars, Vectors, Textures, VectorWrites, OutResult)
		|| !ResolveTextureWrites(TextureItems, Scalars, Vectors, Textures, TextureWrites, OutResult)
		|| !ResolveStaticSwitchWrites(StaticSwitchItems, Scalars, Vectors, Textures, StaticSwitches, StaticSwitchIds, StaticSwitchWrites, OutResult)
		|| !ResolveResetEntries(ResetItems, Scalars, Vectors, Textures, ResetEntries, OutResult)) return false;

	// Refuse conflicting set and reset operations on the exact same parameter identity
	for (const FResetTarget& Reset : ResetEntries)
	{
		if (Reset.Type == EMIResetType::Scalar)
		{
			for (const FScalarWrite& Write : ScalarWrites)
			{
				if (Write.Info == Reset.Info)
				{
					OutResult = MakeMIError(TEXT("CONFLICTING_PARAMETER_OPERATION"), FString::Printf(TEXT("Scalar parameter %s cannot be both set and reset in the same batch."), *Write.Name));
					return false;
				}
			}
		}
		else if (Reset.Type == EMIResetType::Vector)
		{
			for (const FVectorWrite& Write : VectorWrites)
			{
				if (Write.Info == Reset.Info)
				{
					OutResult = MakeMIError(TEXT("CONFLICTING_PARAMETER_OPERATION"), FString::Printf(TEXT("Vector parameter %s cannot be both set and reset in the same batch."), *Write.Name));
					return false;
				}
			}
		}
		else if (Reset.Type == EMIResetType::Texture)
		{
			for (const FTextureWrite& Write : TextureWrites)
			{
				if (Write.Info == Reset.Info)
				{
					OutResult = MakeMIError(TEXT("CONFLICTING_PARAMETER_OPERATION"), FString::Printf(TEXT("Texture parameter %s cannot be both set and reset in the same batch."), *Write.Name));
					return false;
				}
			}
		}
	}

	UPackage* Package = Instance->GetOutermost();
	const bool bHasWrites = !ScalarWrites.IsEmpty() || !VectorWrites.IsEmpty() || !TextureWrites.IsEmpty() || !StaticSwitchWrites.IsEmpty();

	// Check if any requested reset target currently exists as a local override
	int32 ExistingLocalOverridesToRemove = 0;
	for (const FResetTarget& Reset : ResetEntries)
	{
		if (Reset.Type == EMIResetType::Scalar && Instance->ScalarParameterValues.ContainsByPredicate([&Reset](const FScalarParameterValue& P) { return P.ParameterInfo == Reset.Info; }))
		{
			++ExistingLocalOverridesToRemove;
		}
		else if (Reset.Type == EMIResetType::Vector && Instance->VectorParameterValues.ContainsByPredicate([&Reset](const FVectorParameterValue& P) { return P.ParameterInfo == Reset.Info; }))
		{
			++ExistingLocalOverridesToRemove;
		}
		else if (Reset.Type == EMIResetType::Texture && Instance->TextureParameterValues.ContainsByPredicate([&Reset](const FTextureParameterValue& P) { return P.ParameterInfo == Reset.Info; }))
		{
			++ExistingLocalOverridesToRemove;
		}
	}

	// Early pure-reset no-op: NO writes requested and ZERO local overrides exist to remove.
	// Do not call Modify(), transaction, PostEditChange(), or SavePackages. Preserve package dirty state and ParameterStateId.
	if (!bHasWrites && ExistingLocalOverridesToRemove == 0)
	{
		OutResult = MakeShared<FJsonObject>();
		OutResult->SetBoolField(TEXT("success"), true);
		OutResult->SetStringField(TEXT("asset_path"), Instance->GetPathName());
		OutResult->SetNumberField(TEXT("scalar_changed_count"), 0);
		OutResult->SetNumberField(TEXT("vector_changed_count"), 0);
		OutResult->SetNumberField(TEXT("texture_changed_count"), 0);
		OutResult->SetNumberField(TEXT("static_switch_changed_count"), 0);
		OutResult->SetNumberField(TEXT("reset_changed_count"), 0);
		OutResult->SetArrayField(TEXT("scalar_changed_names"), {});
		OutResult->SetArrayField(TEXT("vector_changed_names"), {});
		OutResult->SetArrayField(TEXT("texture_changed_names"), {});
		OutResult->SetArrayField(TEXT("static_switch_changed_names"), {});
		OutResult->SetArrayField(TEXT("reset_changed_names"), {});
		OutResult->SetBoolField(TEXT("static_permutation_updated"), false);
		OutResult->SetBoolField(TEXT("saved"), false);
		OutResult->SetBoolField(TEXT("package_dirty"), Package->IsDirty());
		return true;
	}

	const bool bPackageWasDirty = Package->IsDirty();
	const TArray<FScalarParameterValue> OriginalScalars = Instance->ScalarParameterValues;
	const TArray<FVectorParameterValue> OriginalVectors = Instance->VectorParameterValues;
	const TArray<FTextureParameterValue> OriginalTextures = Instance->TextureParameterValues;
	const FStaticParameterSet OriginalStaticParameters = Instance->GetStaticParameters();
	FStaticParameterSet UpdatedStaticParameters = OriginalStaticParameters;
	for (const FStaticSwitchWrite& Write : StaticSwitchWrites)
	{
		FStaticSwitchParameter* Existing = UpdatedStaticParameters.StaticSwitchParameters.FindByPredicate(
			[&Write](const FStaticSwitchParameter& Parameter) { return Parameter.ParameterInfo == Write.Info; });
		if (Existing)
		{
			Existing->Value = Write.Value;
			Existing->bOverride = true;
			Existing->ExpressionGUID = Write.ExpressionGuid;
		}
		else
		{
			UpdatedStaticParameters.StaticSwitchParameters.Add(FStaticSwitchParameter(Write.Info, Write.Value, true, Write.ExpressionGuid));
		}
	}
	FScopedTransaction Transaction(NSLOCTEXT("VFXForge", "SetMaterialInstanceParameters", "Set Forge Material Instance Parameters"));
	Instance->Modify();
	Instance->PreEditChange(nullptr);

	TArray<FString> ResetRemovedNames;
	for (const FResetTarget& Reset : ResetEntries)
	{
		int32 Removed = 0;
		if (Reset.Type == EMIResetType::Scalar)
		{
			Removed = Instance->ScalarParameterValues.RemoveAll([&Reset](const FScalarParameterValue& P) { return P.ParameterInfo == Reset.Info; });
		}
		else if (Reset.Type == EMIResetType::Vector)
		{
			Removed = Instance->VectorParameterValues.RemoveAll([&Reset](const FVectorParameterValue& P) { return P.ParameterInfo == Reset.Info; });
		}
		else if (Reset.Type == EMIResetType::Texture)
		{
			Removed = Instance->TextureParameterValues.RemoveAll([&Reset](const FTextureParameterValue& P) { return P.ParameterInfo == Reset.Info; });
		}
		if (Removed > 0)
		{
			ResetRemovedNames.Add(Reset.Name);
		}
	}

	for (const FScalarWrite& Write : ScalarWrites) Instance->SetScalarParameterValueEditorOnly(Write.Info, Write.Value);
	for (const FVectorWrite& Write : VectorWrites) Instance->SetVectorParameterValueEditorOnly(Write.Info, Write.Value);
	for (const FTextureWrite& Write : TextureWrites) Instance->SetTextureParameterValueEditorOnly(Write.Info, Write.Value);
	if (!StaticSwitchWrites.IsEmpty()) Instance->UpdateStaticPermutation(UpdatedStaticParameters);
	Instance->PostEditChange();
	bool bSaved = false;
	if (bSaveAsset)
	{
		bSaved = UEditorLoadingAndSavingUtils::SavePackages({ Package }, false);
		if (!bSaved)
		{
			Instance->ScalarParameterValues = OriginalScalars;
			Instance->VectorParameterValues = OriginalVectors;
			Instance->TextureParameterValues = OriginalTextures;
			Instance->UpdateStaticPermutation(OriginalStaticParameters);
			Instance->PostEditChange();
			Package->SetDirtyFlag(bPackageWasDirty);
			Transaction.Cancel();
			OutResult = MakeMIError(TEXT("SAVE_FAILED"), TEXT("Material Instance parameter batch was rolled back because package save failed."));
			return false;
		}
	}
	TArray<TSharedPtr<FJsonValue>> ScalarNames, VectorNames, TextureNames, StaticSwitchNames, ResetNames;
	for (const FScalarWrite& Write : ScalarWrites) ScalarNames.Add(MakeShared<FJsonValueString>(Write.Name));
	for (const FVectorWrite& Write : VectorWrites) VectorNames.Add(MakeShared<FJsonValueString>(Write.Name));
	for (const FTextureWrite& Write : TextureWrites) TextureNames.Add(MakeShared<FJsonValueString>(Write.Name));
	for (const FStaticSwitchWrite& Write : StaticSwitchWrites) StaticSwitchNames.Add(MakeShared<FJsonValueString>(Write.Name));
	for (const FString& Name : ResetRemovedNames) ResetNames.Add(MakeShared<FJsonValueString>(Name));

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), Instance->GetPathName());
	OutResult->SetNumberField(TEXT("scalar_changed_count"), ScalarWrites.Num());
	OutResult->SetNumberField(TEXT("vector_changed_count"), VectorWrites.Num());
	OutResult->SetNumberField(TEXT("texture_changed_count"), TextureWrites.Num());
	OutResult->SetNumberField(TEXT("static_switch_changed_count"), StaticSwitchWrites.Num());
	OutResult->SetNumberField(TEXT("reset_changed_count"), ResetRemovedNames.Num());
	OutResult->SetArrayField(TEXT("scalar_changed_names"), ScalarNames);
	OutResult->SetArrayField(TEXT("vector_changed_names"), VectorNames);
	OutResult->SetArrayField(TEXT("texture_changed_names"), TextureNames);
	OutResult->SetArrayField(TEXT("static_switch_changed_names"), StaticSwitchNames);
	OutResult->SetArrayField(TEXT("reset_changed_names"), ResetNames);
	OutResult->SetBoolField(TEXT("static_permutation_updated"), !StaticSwitchWrites.IsEmpty());
	OutResult->SetBoolField(TEXT("saved"), bSaved);
	OutResult->SetBoolField(TEXT("package_dirty"), Package->IsDirty());
	return true;
}
