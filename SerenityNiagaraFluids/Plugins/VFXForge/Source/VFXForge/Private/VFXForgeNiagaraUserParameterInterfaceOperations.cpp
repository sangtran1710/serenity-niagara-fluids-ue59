#include "VFXForgeNiagaraUserParameterInterfaceOperations.h"

#include "DataHierarchyViewModelBase.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraScript.h"
#include "NiagaraScriptVariable.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemEditorData.h"
#include "NiagaraUserRedirectionParameterStore.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "VFXForgeNiagaraUserParameterInterface"

namespace
{
constexpr int32 MaxCategories = 16;
constexpr int32 MaxParameters = 64;

TSharedRef<FJsonObject> InterfaceError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Error = MakeShared<FJsonObject>();
	Error->SetBoolField(TEXT("success"), false);
	Error->SetStringField(TEXT("error_code"), Code);
	Error->SetStringField(TEXT("error_message"), Message);
	return Error;
}

FString FriendlyParameterName(const FString& Name)
{
	return Name.StartsWith(TEXT("User."), ESearchCase::CaseSensitive) ? Name.RightChop(5) : Name;
}

bool ScriptCompileFailed(const UNiagaraScript* Script, FString& OutDetail)
{
	if (!Script || Script->GetLastCompileStatus() != ENiagaraScriptCompileStatus::NCS_Error)
	{
		return false;
	}
	OutDetail = Script->GetPathName();
	return true;
}

bool SystemCompileFailed(UNiagaraSystem& System, FString& OutDetail)
{
	if (ScriptCompileFailed(System.GetSystemSpawnScript(), OutDetail)
		|| ScriptCompileFailed(System.GetSystemUpdateScript(), OutDetail))
	{
		return true;
	}

	for (const FNiagaraEmitterHandle& Handle : System.GetEmitterHandles())
	{
		const FVersionedNiagaraEmitter Instance = Handle.GetInstance();
		const FVersionedNiagaraEmitterData* Data = Instance.Emitter ? Instance.GetEmitterData() : nullptr;
		if (!Data)
		{
			continue;
		}

		TArray<UNiagaraScript*> Scripts;
		Data->GetScripts(Scripts, /*bCompilableOnly=*/true, /*bEnabledOnly=*/false);
		for (const UNiagaraScript* Script : Scripts)
		{
			if (ScriptCompileFailed(Script, OutDetail))
			{
				return true;
			}
		}
	}
	return false;
}

struct FParameterPresentation
{
	FString FriendlyName;
	FString Description;
	bool bHasDescription = false;
	bool bAdvanced = false;
	bool bHasAdvanced = false;
	TOptional<double> UIMin;
	TOptional<double> UIMax;
	TOptional<double> ClampMin;
	TOptional<double> ClampMax;
	UNiagaraScriptVariable* ScriptVariable = nullptr;
};

struct FCategoryPresentation
{
	FName Name;
	TArray<FParameterPresentation> Parameters;
};

bool ReadOptionalFiniteNumber(
	const TSharedPtr<FJsonObject>& Object,
	const TCHAR* Field,
	TOptional<double>& OutValue,
	FString& OutError)
{
	if (!Object->HasField(Field))
	{
		return true;
	}
	double Value = 0.0;
	if (!Object->TryGetNumberField(Field, Value) || !FMath::IsFinite(Value))
	{
		OutError = FString::Printf(TEXT("%s must be a finite number when present."), Field);
		return false;
	}
	OutValue = Value;
	return true;
}

void SetNumericMetadata(FNiagaraVariableMetaData& Metadata, const FName Key, const TOptional<double>& Value)
{
	if (Value.IsSet())
	{
		Metadata.PropertyMetaData.Add(Key, FString::SanitizeFloat(Value.GetValue()));
	}
}

bool ParseLayout(
	const TSharedPtr<FJsonObject>& Input,
	UNiagaraSystem& System,
	TArray<FCategoryPresentation>& OutCategories,
	TSharedPtr<FJsonObject>& OutResult)
{
	const TArray<TSharedPtr<FJsonValue>>* CategoryValues = nullptr;
	if (!Input->TryGetArrayField(TEXT("categories"), CategoryValues) || !CategoryValues
		|| CategoryValues->IsEmpty() || CategoryValues->Num() > MaxCategories)
	{
		OutResult = InterfaceError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(TEXT("categories must contain between 1 and %d category objects."), MaxCategories));
		return false;
	}

	TMap<FString, FNiagaraVariable> ExistingByFriendlyName;
	TArray<FNiagaraVariable> Existing;
	System.GetExposedParameters().GetUserParameters(Existing);
	if (Existing.Num() > MaxParameters)
	{
		OutResult = InterfaceError(
			TEXT("PARAMETER_LIMIT_EXCEEDED"),
			FString::Printf(TEXT("The system exposes %d parameters; this operation supports at most %d."), Existing.Num(), MaxParameters));
		return false;
	}
	for (FNiagaraVariable Variable : Existing)
	{
		FNiagaraUserRedirectionParameterStore::MakeUserVariable(Variable);
		ExistingByFriendlyName.Add(FriendlyParameterName(Variable.GetName().ToString()), Variable);
	}

	TSet<FName> CategoryNames;
	TSet<FString> AssignedParameters;
	int32 ParsedParameterCount = 0;
	for (const TSharedPtr<FJsonValue>& CategoryValue : *CategoryValues)
	{
		const TSharedPtr<FJsonObject>* CategoryObjectPtr = nullptr;
		if (!CategoryValue.IsValid() || !CategoryValue->TryGetObject(CategoryObjectPtr)
			|| !CategoryObjectPtr || !CategoryObjectPtr->IsValid())
		{
			OutResult = InterfaceError(TEXT("INVALID_ARGUMENT"), TEXT("Every categories entry must be an object."));
			return false;
		}
		const TSharedPtr<FJsonObject>& CategoryObject = *CategoryObjectPtr;

		FString CategoryName;
		const TArray<TSharedPtr<FJsonValue>>* ParameterValues = nullptr;
		if (!CategoryObject->TryGetStringField(TEXT("name"), CategoryName)
			|| CategoryName.TrimStartAndEnd().IsEmpty()
			|| !CategoryObject->TryGetArrayField(TEXT("parameters"), ParameterValues)
			|| !ParameterValues || ParameterValues->IsEmpty())
		{
			OutResult = InterfaceError(
				TEXT("INVALID_ARGUMENT"),
				TEXT("Each category requires a non-empty name and a non-empty parameters array."));
			return false;
		}
		CategoryName = CategoryName.TrimStartAndEnd();
		const FName CategoryFName(*CategoryName);
		if (CategoryNames.Contains(CategoryFName))
		{
			OutResult = InterfaceError(
				TEXT("DUPLICATE_CATEGORY"),
				FString::Printf(TEXT("Category '%s' appears more than once."), *CategoryName));
			return false;
		}
		CategoryNames.Add(CategoryFName);

		FCategoryPresentation& ParsedCategory = OutCategories.AddDefaulted_GetRef();
		ParsedCategory.Name = CategoryFName;
		for (const TSharedPtr<FJsonValue>& ParameterValue : *ParameterValues)
		{
			const TSharedPtr<FJsonObject>* ParameterObjectPtr = nullptr;
			if (!ParameterValue.IsValid() || !ParameterValue->TryGetObject(ParameterObjectPtr)
				|| !ParameterObjectPtr || !ParameterObjectPtr->IsValid())
			{
				OutResult = InterfaceError(TEXT("INVALID_ARGUMENT"), TEXT("Every parameters entry must be an object."));
				return false;
			}
			const TSharedPtr<FJsonObject>& ParameterObject = *ParameterObjectPtr;

			FString ParameterName;
			if (!ParameterObject->TryGetStringField(TEXT("name"), ParameterName)
				|| ParameterName.TrimStartAndEnd().IsEmpty())
			{
				OutResult = InterfaceError(TEXT("INVALID_ARGUMENT"), TEXT("Every parameter entry requires a non-empty name."));
				return false;
			}
			const FString FriendlyName = FriendlyParameterName(ParameterName.TrimStartAndEnd());
			if (AssignedParameters.Contains(FriendlyName))
			{
				OutResult = InterfaceError(
					TEXT("DUPLICATE_PARAMETER"),
					FString::Printf(TEXT("User parameter '%s' appears more than once in the hierarchy."), *FriendlyName));
				return false;
			}
			const FNiagaraVariable* ExistingVariable = ExistingByFriendlyName.Find(FriendlyName);
			if (!ExistingVariable)
			{
				OutResult = InterfaceError(
					TEXT("PARAMETER_NOT_FOUND"),
					FString::Printf(TEXT("No exposed user parameter named '%s' exists on %s."), *FriendlyName, *System.GetPathName()));
				return false;
			}

			FParameterPresentation& ParsedParameter = ParsedCategory.Parameters.AddDefaulted_GetRef();
			ParsedParameter.FriendlyName = FriendlyName;
			if (ParameterObject->HasField(TEXT("description")))
			{
				if (!ParameterObject->TryGetStringField(TEXT("description"), ParsedParameter.Description))
				{
					OutResult = InterfaceError(TEXT("INVALID_ARGUMENT"), TEXT("description must be a string when present."));
					return false;
				}
				ParsedParameter.bHasDescription = true;
			}
			if (ParameterObject->HasField(TEXT("advanced")))
			{
				if (!ParameterObject->TryGetBoolField(TEXT("advanced"), ParsedParameter.bAdvanced))
				{
					OutResult = InterfaceError(TEXT("INVALID_ARGUMENT"), TEXT("advanced must be a boolean when present."));
					return false;
				}
				ParsedParameter.bHasAdvanced = true;
			}

			FString NumberError;
			if (!ReadOptionalFiniteNumber(ParameterObject, TEXT("ui_min"), ParsedParameter.UIMin, NumberError)
				|| !ReadOptionalFiniteNumber(ParameterObject, TEXT("ui_max"), ParsedParameter.UIMax, NumberError)
				|| !ReadOptionalFiniteNumber(ParameterObject, TEXT("clamp_min"), ParsedParameter.ClampMin, NumberError)
				|| !ReadOptionalFiniteNumber(ParameterObject, TEXT("clamp_max"), ParsedParameter.ClampMax, NumberError))
			{
				OutResult = InterfaceError(TEXT("INVALID_ARGUMENT"), NumberError);
				return false;
			}
			if ((ParsedParameter.UIMin.IsSet() && ParsedParameter.UIMax.IsSet()
					&& ParsedParameter.UIMin.GetValue() > ParsedParameter.UIMax.GetValue())
				|| (ParsedParameter.ClampMin.IsSet() && ParsedParameter.ClampMax.IsSet()
					&& ParsedParameter.ClampMin.GetValue() > ParsedParameter.ClampMax.GetValue()))
			{
				OutResult = InterfaceError(
					TEXT("INVALID_ARGUMENT"),
					FString::Printf(TEXT("The min value exceeds the max value for '%s'."), *FriendlyName));
				return false;
			}

			ParsedParameter.ScriptVariable = FNiagaraEditorUtilities::UserParameters::GetScriptVariableForUserParameter(*ExistingVariable, System);
			if (!ParsedParameter.ScriptVariable)
			{
				OutResult = InterfaceError(
					TEXT("SCRIPT_VARIABLE_NOT_FOUND"),
					FString::Printf(TEXT("Niagara editor metadata for '%s' could not be resolved."), *FriendlyName));
				return false;
			}
			if (!ParsedParameter.ScriptVariable->Metadata.GetVariableGuid().IsValid())
			{
				OutResult = InterfaceError(
					TEXT("INVALID_PARAMETER_GUID"),
					FString::Printf(TEXT("User parameter '%s' has no stable editor GUID."), *FriendlyName));
				return false;
			}

			AssignedParameters.Add(FriendlyName);
			++ParsedParameterCount;
		}
	}

	if (ParsedParameterCount != ExistingByFriendlyName.Num())
	{
		TArray<FString> Missing;
		for (const TPair<FString, FNiagaraVariable>& Pair : ExistingByFriendlyName)
		{
			if (!AssignedParameters.Contains(Pair.Key))
			{
				Missing.Add(Pair.Key);
			}
		}
		Missing.Sort();
		OutResult = InterfaceError(
			TEXT("INCOMPLETE_INTERFACE"),
			FString::Printf(TEXT("Every exposed user parameter must appear exactly once. Missing: %s."), *FString::Join(Missing, TEXT(", "))));
		return false;
	}
	return true;
}
} // namespace

bool FVFXForgeNiagaraUserParameterInterfaceOperations::ConfigureInterface(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = InterfaceError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara interface edits must execute on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = InterfaceError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}

	FString AssetPath;
	bool bSaveAsset = false;
	if (!Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty()
		|| !Input->TryGetBoolField(TEXT("save_asset"), bSaveAsset))
	{
		OutResult = InterfaceError(TEXT("INVALID_ARGUMENT"), TEXT("asset_path and boolean save_asset are required."));
		return false;
	}
	if (!AssetPath.StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive))
	{
		OutResult = InterfaceError(TEXT("TARGET_NOT_PROJECT_ASSET"), TEXT("Only /Game/ project assets may be edited."));
		return false;
	}

	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *AssetPath);
	if (!System)
	{
		OutResult = InterfaceError(TEXT("ASSET_NOT_FOUND"), FString::Printf(TEXT("Could not load UNiagaraSystem at: %s"), *AssetPath));
		return false;
	}
	UPackage* Package = System->GetOutermost();
	UNiagaraSystemEditorData* EditorData = Cast<UNiagaraSystemEditorData>(System->GetEditorData());
	if (!Package || !EditorData)
	{
		OutResult = InterfaceError(TEXT("EDITOR_DATA_NOT_FOUND"), TEXT("The Niagara System has no editable system editor data."));
		return false;
	}

	FString Filename;
	if (FPackageName::DoesPackageExist(Package->GetName(), &Filename)
		&& !Filename.IsEmpty() && IFileManager::Get().IsReadOnly(*Filename))
	{
		OutResult = InterfaceError(TEXT("TARGET_READ_ONLY"), TEXT("The target Niagara System package is read-only."));
		return false;
	}

	TArray<FCategoryPresentation> Categories;
	if (!ParseLayout(Input, *System, Categories, OutResult))
	{
		return false;
	}

	UClass* UserParameterItemClass = FindObject<UClass>(nullptr, TEXT("/Script/NiagaraEditor.NiagaraHierarchyUserParameter"));
	FObjectPropertyBase* ScriptVariableProperty = UserParameterItemClass
		? FindFProperty<FObjectPropertyBase>(UserParameterItemClass, TEXT("UserParameterScriptVariable"))
		: nullptr;
	if (!UserParameterItemClass || !ScriptVariableProperty)
	{
		OutResult = InterfaceError(
			TEXT("HIERARCHY_CLASS_UNAVAILABLE"),
			TEXT("Niagara's user-parameter hierarchy class or script-variable property is unavailable."));
		return false;
	}

	const bool bPackageWasDirty = Package->IsDirty();
	UHierarchyRoot* PreviousHierarchy = EditorData->UserParameterHierarchy;
	TMap<TObjectPtr<UNiagaraScriptVariable>, FNiagaraVariableMetaData> PreviousMetadata;
	for (const FCategoryPresentation& Category : Categories)
	{
		for (const FParameterPresentation& Parameter : Category.Parameters)
		{
			PreviousMetadata.Add(Parameter.ScriptVariable, Parameter.ScriptVariable->Metadata);
		}
	}

	FScopedTransaction Transaction(LOCTEXT("ConfigureNiagaraUserParameterInterface", "Configure Niagara User Parameter Interface"));
	System->Modify();
	EditorData->Modify();

	UHierarchyRoot* NewHierarchy = NewObject<UHierarchyRoot>(EditorData, NAME_None, RF_Transactional);
	for (const FCategoryPresentation& CategorySpec : Categories)
	{
		UHierarchyCategory* Category = NewObject<UHierarchyCategory>(NewHierarchy, NAME_None, RF_Transactional);
		Category->SetCategoryName(CategorySpec.Name);
		Category->SetIdentity(UHierarchyCategory::ConstructIdentity());
		NewHierarchy->GetChildrenMutable().Add(Category);

		for (const FParameterPresentation& ParameterSpec : CategorySpec.Parameters)
		{
			UObject* RawItem = NewObject<UObject>(Category, UserParameterItemClass, NAME_None, RF_Transactional);
			UHierarchyElement* Item = Cast<UHierarchyElement>(RawItem);
			if (!Item)
			{
				EditorData->UserParameterHierarchy = PreviousHierarchy;
				Transaction.Cancel();
				Package->SetDirtyFlag(bPackageWasDirty);
				OutResult = InterfaceError(TEXT("APPLY_FAILED"), TEXT("A Niagara hierarchy user-parameter item could not be created."));
				return false;
			}
			ScriptVariableProperty->SetObjectPropertyValue_InContainer(Item, ParameterSpec.ScriptVariable);
			Item->SetIdentity(FHierarchyElementIdentity({ ParameterSpec.ScriptVariable->Metadata.GetVariableGuid() }, {}));
			Category->GetChildrenMutable().Add(Item);

			ParameterSpec.ScriptVariable->Modify();
			FNiagaraVariableMetaData& Metadata = ParameterSpec.ScriptVariable->Metadata;
			if (ParameterSpec.bHasDescription)
			{
				Metadata.Description = FText::FromString(ParameterSpec.Description);
			}
			if (ParameterSpec.bHasAdvanced)
			{
				Metadata.bAdvancedDisplay = ParameterSpec.bAdvanced;
			}
			SetNumericMetadata(Metadata, TEXT("UIMin"), ParameterSpec.UIMin);
			SetNumericMetadata(Metadata, TEXT("UIMax"), ParameterSpec.UIMax);
			SetNumericMetadata(Metadata, TEXT("ClampMin"), ParameterSpec.ClampMin);
			SetNumericMetadata(Metadata, TEXT("ClampMax"), ParameterSpec.ClampMax);
			ParameterSpec.ScriptVariable->UpdateChangeId();
		}
	}

	EditorData->UserParameterHierarchy = NewHierarchy;
	EditorData->PostEditChange();
	System->RequestCompile(false, nullptr, nullptr);
	System->WaitForCompilationComplete(false, false);

	auto RollBack = [&]()
	{
		EditorData->UserParameterHierarchy = PreviousHierarchy;
		for (const TPair<TObjectPtr<UNiagaraScriptVariable>, FNiagaraVariableMetaData>& Pair : PreviousMetadata)
		{
			if (Pair.Key)
			{
				Pair.Key->Metadata = Pair.Value;
			}
		}
		Transaction.Cancel();
		Package->SetDirtyFlag(bPackageWasDirty);
		System->RequestCompile(false, nullptr, nullptr);
		System->WaitForCompilationComplete(false, false);
	};

	FString CompileErrorDetail;
	if (System->HasOutstandingCompilationRequests() || SystemCompileFailed(*System, CompileErrorDetail))
	{
		RollBack();
		OutResult = InterfaceError(
			TEXT("COMPILE_ERRORS"),
			CompileErrorDetail.IsEmpty()
				? TEXT("Niagara compilation did not complete; the previous interface was restored.")
				: FString::Printf(TEXT("Niagara compilation failed at %s; the previous interface was restored."), *CompileErrorDetail));
		return false;
	}

	bool bSaved = false;
	if (bSaveAsset)
	{
		TArray<UPackage*> PackagesToSave = { Package };
		bSaved = UEditorLoadingAndSavingUtils::SavePackages(PackagesToSave, /*bOnlyDirty=*/false);
		if (!bSaved)
		{
			RollBack();
			OutResult = InterfaceError(TEXT("SAVE_FAILED"), TEXT("Saving failed; the previous interface was restored."));
			return false;
		}
	}

	TArray<TSharedPtr<FJsonValue>> CategoryResults;
	for (const FCategoryPresentation& Category : Categories)
	{
		TSharedRef<FJsonObject> CategoryResult = MakeShared<FJsonObject>();
		CategoryResult->SetStringField(TEXT("name"), Category.Name.ToString());
		TArray<TSharedPtr<FJsonValue>> ParameterNames;
		for (const FParameterPresentation& Parameter : Category.Parameters)
		{
			ParameterNames.Add(MakeShared<FJsonValueString>(Parameter.FriendlyName));
		}
		CategoryResult->SetArrayField(TEXT("parameters"), ParameterNames);
		CategoryResults.Add(MakeShared<FJsonValueObject>(CategoryResult));
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), System->GetPathName());
	OutResult->SetArrayField(TEXT("categories"), CategoryResults);
	OutResult->SetNumberField(TEXT("category_count"), Categories.Num());
	OutResult->SetNumberField(TEXT("parameter_count"), PreviousMetadata.Num());
	OutResult->SetStringField(TEXT("compile_status"), TEXT("compiled"));
	OutResult->SetBoolField(TEXT("saved"), bSaved);
	OutResult->SetBoolField(TEXT("package_dirty"), Package->IsDirty());
	return true;
}

#undef LOCTEXT_NAMESPACE
