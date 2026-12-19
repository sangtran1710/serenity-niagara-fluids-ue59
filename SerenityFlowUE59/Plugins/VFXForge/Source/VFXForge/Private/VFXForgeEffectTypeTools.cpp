#include "VFXForgeEffectTypeTools.h"
#include "VFXForgeNiagaraPolicyTools.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "FileHelpers.h"
#include "JsonObjectConverter.h"
#include "Misc/PackageName.h"
#include "NiagaraEffectType.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "VFXForgeToolRegistry.h"

namespace VFXForgeEffectTypeTools
{
namespace
{
using FObject = TSharedPtr<FJsonObject>;

bool Fail(FObject& Out, const TCHAR* Code, const FString& Message)
{
	Out = MakeShared<FJsonObject>();
	Out->SetBoolField(TEXT("success"), false);
	Out->SetStringField(TEXT("error_code"), Code);
	Out->SetStringField(TEXT("error_message"), Message);
	return false;
}

const TArray<FString> SystemFields = {
	TEXT("bCullByDistance"), TEXT("MaxDistance"), TEXT("bCullMaxInstanceCount"), TEXT("MaxInstances"),
	TEXT("bCullPerSystemMaxInstanceCount"), TEXT("MaxSystemInstances") };
const TArray<FString> EmitterFields = { TEXT("bScaleSpawnCount"), TEXT("SpawnCountScale") };

FObject PropertySchema(const TCHAR* Type, const FString& Description)
{
	FObject Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("type"), Type);
	Result->SetStringField(TEXT("description"), Description);
	return Result;
}

FObject ObjectSchema(const FObject& Properties, const TArray<FString>& Required = {})
{
	FObject Result = PropertySchema(TEXT("object"), TEXT(""));
	Result->SetBoolField(TEXT("additionalProperties"), false);
	Result->SetObjectField(TEXT("properties"), Properties);
	TArray<TSharedPtr<FJsonValue>> Names;
	for (const FString& Name : Required) Names.Add(MakeShared<FJsonValueString>(Name));
	Result->SetArrayField(TEXT("required"), Names);
	return Result;
}

FObject PatchArraySchema(const TArray<FString>& Fields)
{
	FObject Values = MakeShared<FJsonObject>();
	for (const FString& Field : Fields)
	{
		FObject Value = PropertySchema(Field.StartsWith(TEXT("b")) ? TEXT("boolean") : Field.Contains(TEXT("Instances")) ? TEXT("integer") : TEXT("number"),
			TEXT("Patch this native UE field; omitted fields remain unchanged. Distance is in cm."));
		if (!Field.StartsWith(TEXT("b")))
		{
			Value->SetNumberField(TEXT("minimum"), 0);
			Value->SetNumberField(TEXT("maximum"), Field.Contains(TEXT("Instances")) ? static_cast<double>(MAX_int32) : static_cast<double>(MAX_flt));
		}
		Values->SetObjectField(Field, Value);
	}
	FObject Entry = MakeShared<FJsonObject>();
	FObject Index = PropertySchema(TEXT("integer"), TEXT("Existing entry index, or current count to append. No removal/reordering. Maximum 32 entries."));
	Index->SetNumberField(TEXT("minimum"), 0);
	Index->SetNumberField(TEXT("maximum"), 31);
	Entry->SetObjectField(TEXT("index"), Index);
	Entry->SetObjectField(TEXT("values"), ObjectSchema(Values));
	FObject Array = PropertySchema(TEXT("array"), TEXT("Indexed partial patches. Existing platform filters and advanced settings are preserved. New entries use engine defaults for platform applicability; inspect before assigning to systems."));
	Array->SetObjectField(TEXT("items"), ObjectSchema(Entry, { TEXT("index"), TEXT("values") }));
	Array->SetNumberField(TEXT("minItems"), 1);
	Array->SetNumberField(TEXT("maxItems"), 32);
	return Array;
}

bool KnownKeys(const FObject& Object, const TArray<FString>& Keys, FString& Error)
{
	if (!Object) { Error = TEXT("Expected JSON object."); return false; }
	for (const auto& Pair : Object->Values)
	{
		if (!Keys.Contains(FString(*Pair.Key))) { Error = TEXT("Unknown field: ") + FString(*Pair.Key); return false; }
	}
	return true;
}

template<typename T>
bool PatchEntries(const FObject& Input, const TCHAR* Name, TArray<T>& Entries, const TArray<FString>& Fields, FString& Error)
{
	if (!Input->HasField(Name)) return true;
	const TArray<TSharedPtr<FJsonValue>>* Patches = nullptr;
	if (!Input->TryGetArrayField(Name, Patches) || Patches->IsEmpty() || Patches->Num() > 32)
	{ Error = FString(Name) + TEXT(" must contain 1..32 patches."); return false; }
	TSet<int32> Seen;
	for (const auto& PatchValue : *Patches)
	{
		const FObject* Patch = nullptr;
		const FObject* Values = nullptr;
		double IndexValue = 0;
		if (!PatchValue->TryGetObject(Patch) || !KnownKeys(*Patch, { TEXT("index"), TEXT("values") }, Error)
			|| !(*Patch)->TryGetNumberField(TEXT("index"), IndexValue) || !FMath::IsFinite(IndexValue)
			|| IndexValue < 0 || IndexValue > 31 || IndexValue != FMath::FloorToDouble(IndexValue)
			|| !(*Patch)->TryGetObjectField(TEXT("values"), Values) || (*Values)->Values.IsEmpty())
		{ Error = TEXT("Each patch requires an integer index [0,31] and nonempty values object."); return false; }
		const int32 Index = static_cast<int32>(IndexValue);
		if (Index > Entries.Num() || Seen.Contains(Index)) { Error = TEXT("Patch index is missing or duplicated."); return false; }
		Seen.Add(Index);
		if (Index == Entries.Num()) Entries.AddDefaulted();
		if (!KnownKeys(*Values, Fields, Error)) return false;
		for (const auto& Pair : (*Values)->Values)
		{
			FProperty* Property = T::StaticStruct()->FindPropertyByName(*Pair.Key);
			void* Address = Property->ContainerPtrToValuePtr<void>(&Entries[Index]);
			if (FBoolProperty* BoolProperty = CastField<FBoolProperty>(Property))
			{
				bool Value = false;
				if (!Pair.Value->TryGetBool(Value)) { Error = FString(*Pair.Key) + TEXT(" must be boolean."); return false; }
				BoolProperty->SetPropertyValue(Address, Value);
			}
			else
			{
				double Value = 0;
				FNumericProperty* Number = CastFieldChecked<FNumericProperty>(Property);
				if (Pair.Value->Type != EJson::Number || !Pair.Value->TryGetNumber(Value) || !FMath::IsFinite(Value) || Value < 0
					|| Value > (Number->IsInteger() ? static_cast<double>(MAX_int32) : static_cast<double>(MAX_flt))
					|| (Number->IsInteger() && Value != FMath::FloorToDouble(Value)))
				{ Error = FString(*Pair.Key) + TEXT(" requires a finite nonnegative number (whole number for counts)."); return false; }
				if (Number->IsInteger()) Number->SetIntPropertyValue(Address, static_cast<int64>(Value));
				else Number->SetFloatingPointPropertyValue(Address, Value);
			}
		}
	}
	return true;
}

template<typename T>
bool PatchEnum(const FObject& Input, const TCHAR* Field, T& Value, FString& Error)
{
	if (!Input->HasField(Field)) return true;
	FString Name;
	if (!Input->TryGetStringField(Field, Name)) { Error = FString(Field) + TEXT(" must be an enum name."); return false; }
	UEnum* Enum = StaticEnum<T>();
	const int64 Number = Enum->GetValueByNameString(Name);
	if (Number == INDEX_NONE || Number == Enum->GetMaxEnumValue() || Enum->HasMetaData(TEXT("Hidden"), Enum->GetIndexByValue(Number)))
	{ Error = FString(TEXT("Invalid ")) + Field + TEXT(": ") + Name; return false; }
	Value = static_cast<T>(Number);
	return true;
}

bool ApplySettings(UNiagaraEffectType& Type, const FObject& Settings, FString& Error)
{
	if (!KnownKeys(Settings, { TEXT("update_frequency"), TEXT("cull_reaction"), TEXT("allow_culling_for_local_players"),
		TEXT("significance_handler"), TEXT("system_patches"), TEXT("emitter_patches") }, Error) || Settings->Values.IsEmpty()) return false;
	if (!PatchEnum(Settings, TEXT("update_frequency"), Type.UpdateFrequency, Error)
		|| !PatchEnum(Settings, TEXT("cull_reaction"), Type.CullReaction, Error)) return false;
	if (Settings->HasField(TEXT("allow_culling_for_local_players"))
		&& !Settings->TryGetBoolField(TEXT("allow_culling_for_local_players"), Type.bAllowCullingForLocalPlayers))
	{ Error = TEXT("allow_culling_for_local_players must be boolean."); return false; }
	if (Settings->HasField(TEXT("significance_handler")))
	{
		FString Handler;
		if (!Settings->TryGetStringField(TEXT("significance_handler"), Handler)
			|| (Handler != TEXT("none") && Handler != TEXT("distance") && Handler != TEXT("age")))
		{ Error = TEXT("significance_handler must be none, distance or age."); return false; }
		Type.SignificanceHandler = Handler == TEXT("none") ? nullptr : NewObject<UNiagaraSignificanceHandler>(&Type,
			Handler == TEXT("distance") ? UNiagaraSignificanceHandlerDistance::StaticClass() : UNiagaraSignificanceHandlerAge::StaticClass());
	}
	return PatchEntries(Settings, TEXT("system_patches"), Type.SystemScalabilitySettings.Settings, SystemFields, Error)
		&& PatchEntries(Settings, TEXT("emitter_patches"), Type.EmitterScalabilitySettings.Settings, EmitterFields, Error);
}

FObject Describe(UNiagaraEffectType& Type)
{
	FObject Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), true);
	Result->SetStringField(TEXT("asset_path"), Type.GetPathName());
	Result->SetStringField(TEXT("update_frequency"), StaticEnum<ENiagaraScalabilityUpdateFrequency>()->GetNameStringByValue(static_cast<int64>(Type.UpdateFrequency)));
	Result->SetStringField(TEXT("cull_reaction"), StaticEnum<ENiagaraCullReaction>()->GetNameStringByValue(static_cast<int64>(Type.CullReaction)));
	Result->SetBoolField(TEXT("allow_culling_for_local_players"), Type.bAllowCullingForLocalPlayers);
	Result->SetStringField(TEXT("significance_handler_class"), Type.SignificanceHandler ? Type.SignificanceHandler->GetClass()->GetPathName() : TEXT(""));
	FObject Systems = MakeShared<FJsonObject>();
	FObject Emitters = MakeShared<FJsonObject>();
	FJsonObjectConverter::UStructToJsonObject(FNiagaraSystemScalabilitySettingsArray::StaticStruct(), &Type.SystemScalabilitySettings, Systems.ToSharedRef(), CPF_Edit, CPF_Deprecated);
	FJsonObjectConverter::UStructToJsonObject(FNiagaraEmitterScalabilitySettingsArray::StaticStruct(), &Type.EmitterScalabilitySettings, Emitters.ToSharedRef(), CPF_Edit, CPF_Deprecated);
	Result->SetObjectField(TEXT("system_scalability"), Systems);
	Result->SetObjectField(TEXT("emitter_scalability"), Emitters);
	TArray<TSharedPtr<FJsonValue>> Rules, RuleSets;
	for (const auto& Rule : Type.ValidationRules) if (Rule) Rules.Add(MakeShared<FJsonValueString>(Rule->GetClass()->GetPathName()));
	for (const auto& RuleSet : Type.ValidationRuleSets) if (RuleSet) RuleSets.Add(MakeShared<FJsonValueString>(RuleSet->GetPathName()));
	Result->SetArrayField(TEXT("validation_rule_classes"), Rules);
	Result->SetArrayField(TEXT("validation_rule_sets"), RuleSets);
	Result->SetBoolField(TEXT("package_dirty"), Type.GetOutermost()->IsDirty());
	return Result;
}

void CopyEditableSettings(UNiagaraEffectType& Dest, const UNiagaraEffectType& Source)
{
	Dest.UpdateFrequency = Source.UpdateFrequency;
	Dest.CullReaction = Source.CullReaction;
	Dest.bAllowCullingForLocalPlayers = Source.bAllowCullingForLocalPlayers;
	Dest.SystemScalabilitySettings = Source.SystemScalabilitySettings;
	Dest.EmitterScalabilitySettings = Source.EmitterScalabilitySettings;
	Dest.SignificanceHandler = Source.SignificanceHandler ? DuplicateObject<UNiagaraSignificanceHandler>(Source.SignificanceHandler, &Dest) : nullptr;
}

void NotifyPolicyChanged(UNiagaraEffectType& Type)
{
	// Niagara's property callback expects a concrete property, not UObject::PostEditChange's null event.
	const FName Names[] = {
		GET_MEMBER_NAME_CHECKED(UNiagaraEffectType, SystemScalabilitySettings),
		GET_MEMBER_NAME_CHECKED(UNiagaraEffectType, EmitterScalabilitySettings),
		GET_MEMBER_NAME_CHECKED(UNiagaraEffectType, UpdateFrequency),
		GET_MEMBER_NAME_CHECKED(UNiagaraEffectType, CullReaction),
		GET_MEMBER_NAME_CHECKED(UNiagaraEffectType, SignificanceHandler),
		GET_MEMBER_NAME_CHECKED(UNiagaraEffectType, bAllowCullingForLocalPlayers) };
	for (FName Name : Names)
	{
		FPropertyChangedEvent Event(UNiagaraEffectType::StaticClass()->FindPropertyByName(Name), EPropertyChangeType::ValueSet);
		Type.PostEditChangeProperty(Event);
	}
}

bool Execute(const FObject& Input, FObject& Out, const int32 Mode)
{
	if (!IsInGameThread()) return Fail(Out, TEXT("GAME_THREAD_REQUIRED"), TEXT("Effect Type tools require the game thread."));
	FString Error, Path;
	TArray<FString> Keys = { TEXT("asset_path"), TEXT("analysis_id") };
	if (Mode) Keys.Append({ TEXT("settings"), TEXT("save_asset") });
	if (Mode == 1) Keys.Add(TEXT("template_path"));
	if (!KnownKeys(Input, Keys, Error) || !Input->TryGetStringField(TEXT("asset_path"), Path))
		return Fail(Out, TEXT("INVALID_ARGUMENT"), Error.IsEmpty() ? TEXT("asset_path is required.") : Error);
	const FString PackageName = FPackageName::ObjectPathToPackageName(Path);
	const FString AssetName = FPackageName::GetLongPackageAssetName(PackageName);
	const FString ObjectPath = PackageName + TEXT(".") + AssetName;
	if (!FPackageName::IsValidLongPackageName(PackageName) || (Path.Contains(TEXT(".")) && Path != ObjectPath)
		|| !FName::IsValidXName(AssetName, FString(INVALID_OBJECTNAME_CHARACTERS)))
		return Fail(Out, TEXT("INVALID_ARGUMENT"), TEXT("Use a canonical package or object path with matching asset name."));
	if (Mode && !PackageName.StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive))
		return Fail(Out, TEXT("TARGET_NOT_PROJECT_ASSET"), TEXT("Writes are restricted to /Game/."));
	if (Mode == 0)
	{
		UNiagaraEffectType* Type = LoadObject<UNiagaraEffectType>(nullptr, *ObjectPath);
		if (!Type) return Fail(Out, TEXT("ASSET_NOT_FOUND"), TEXT("Niagara Effect Type not found."));
		Out = Describe(*Type);
		return true;
	}
	bool bSave = false;
	const FObject* Settings = nullptr;
	if (!Input->TryGetBoolField(TEXT("save_asset"), bSave) || !Input->TryGetObjectField(TEXT("settings"), Settings))
		return Fail(Out, TEXT("INVALID_ARGUMENT"), TEXT("settings and explicit save_asset are required."));
	UNiagaraEffectType* Existing = nullptr;
	if (Mode == 1)
	{
		if (FPackageName::DoesPackageExist(PackageName) || FindPackage(nullptr, *PackageName))
			return Fail(Out, TEXT("ASSET_ALREADY_EXISTS"), TEXT("Creation never overwrites an existing package."));
		if (Input->HasField(TEXT("template_path")))
		{
			FString Template;
			if (!Input->TryGetStringField(TEXT("template_path"), Template) || Template.IsEmpty())
				return Fail(Out, TEXT("INVALID_ARGUMENT"), TEXT("template_path must be nonempty."));
			Existing = LoadObject<UNiagaraEffectType>(nullptr, *Template);
			if (!Existing) return Fail(Out, TEXT("ASSET_NOT_FOUND"), TEXT("Template Effect Type not found."));
		}
	}
	else
	{
		Existing = LoadObject<UNiagaraEffectType>(nullptr, *ObjectPath);
		if (!Existing) return Fail(Out, TEXT("ASSET_NOT_FOUND"), TEXT("Niagara Effect Type not found."));
	}
	TStrongObjectPtr<UNiagaraEffectType> Draft(Existing ? DuplicateObject<UNiagaraEffectType>(Existing, GetTransientPackage()) : NewObject<UNiagaraEffectType>());
	if (!ApplySettings(*Draft, *Settings, Error)) return Fail(Out, TEXT("INVALID_ARGUMENT"), Error.IsEmpty() ? TEXT("settings must not be empty.") : Error);
	TStrongObjectPtr<UNiagaraEffectType> Backup(Mode == 2 ? DuplicateObject<UNiagaraEffectType>(Existing, GetTransientPackage()) : nullptr);
	UPackage* Package = Mode == 1 ? CreatePackage(*PackageName) : Existing->GetOutermost();
	const bool bWasDirty = Package->IsDirty();
	FScopedTransaction Transaction(NSLOCTEXT("VFXForge", "EditEffectType", "Forge Edit Niagara Effect Type"));
	UNiagaraEffectType* Target = Existing;
	if (Mode == 1)
	{
		Target = DuplicateObject<UNiagaraEffectType>(Draft.Get(), Package, *AssetName);
		Target->ClearFlags(RF_Transient);
		Target->SetFlags(RF_Public | RF_Standalone | RF_Transactional);
		FAssetRegistryModule::AssetCreated(Target);
	}
	else
	{
		Target->Modify();
		CopyEditableSettings(*Target, *Draft);
	}
	NotifyPolicyChanged(*Target);
	Target->MarkPackageDirty();
	if (bSave && !UEditorLoadingAndSavingUtils::SavePackages({ Package }, false))
	{
		Transaction.Cancel();
		if (Mode == 1)
		{
			FAssetRegistryModule::AssetDeleted(Target);
			Target->ClearFlags(RF_Public | RF_Standalone);
			Target->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
			Target->MarkAsGarbage();
		}
		else { CopyEditableSettings(*Target, *Backup); NotifyPolicyChanged(*Target); }
		Package->SetDirtyFlag(bWasDirty);
		return Fail(Out, TEXT("SAVE_FAILED"), TEXT("Save failed; in-memory edit was rolled back. Check log and filesystem before retrying."));
	}
	Out = Describe(*Target);
	Out->SetBoolField(TEXT("saved"), bSave);
	Out->SetBoolField(TEXT("created"), Mode == 1);
	Out->SetStringField(TEXT("scope_note"), TEXT("Shared policy only; no systems assigned and no runtime performance claim. Platform filters, budget/visibility settings and validation configuration preserved from template/existing asset."));
	return true;
}
}

void Register(FVFXForgeToolRegistry& Registry)
{
	VFXForgeNiagaraPolicyTools::Register(Registry);
	for (int32 Mode = 0; Mode < 3; ++Mode)
	{
		FObject Props = MakeShared<FJsonObject>();
		Props->SetObjectField(TEXT("asset_path"), PropertySchema(TEXT("string"), TEXT("Niagara Effect Type package or object path. Writes only /Game/.")));
		TArray<FString> Required = { TEXT("asset_path") };
		if (Mode)
		{
			FObject Settings = MakeShared<FJsonObject>();
			Settings->SetObjectField(TEXT("update_frequency"), PropertySchema(TEXT("string"), TEXT("SpawnOnly, Low, Medium, High, Continuous.")));
			Settings->SetObjectField(TEXT("cull_reaction"), PropertySchema(TEXT("string"), TEXT("Deactivate, DeactivateImmediate, DeactivateResume, DeactivateImmediateResume, PauseResume.")));
			Settings->SetObjectField(TEXT("allow_culling_for_local_players"), PropertySchema(TEXT("boolean"), TEXT("Allow policy to cull effects owned by local players.")));
			Settings->SetObjectField(TEXT("significance_handler"), PropertySchema(TEXT("string"), TEXT("none, distance or age. Omit to preserve a custom handler.")));
			Settings->SetObjectField(TEXT("system_patches"), PatchArraySchema(SystemFields));
			Settings->SetObjectField(TEXT("emitter_patches"), PatchArraySchema(EmitterFields));
			Props->SetObjectField(TEXT("settings"), ObjectSchema(Settings));
			Props->SetObjectField(TEXT("save_asset"), PropertySchema(TEXT("boolean"), TEXT("Required. True saves; false leaves the package dirty in memory.")));
			Required.Append({ TEXT("settings"), TEXT("save_asset") });
			if (Mode == 1) Props->SetObjectField(TEXT("template_path"), PropertySchema(TEXT("string"), TEXT("Optional existing Effect Type to duplicate, preserving advanced settings and instanced validation rules.")));
		}
		FVFXForgeToolDefinition Tool;
		Tool.ToolsetName = TEXT("Niagara");
		Tool.Name = Mode == 0 ? TEXT("inspect_niagara_effect_type") : Mode == 1 ? TEXT("create_niagara_effect_type") : TEXT("update_niagara_effect_type");
		Tool.Description = Mode == 0 ? TEXT("Read Niagara Effect Type policy, platform/scalability structs and validation rule references. Does not modify assets.")
			: TEXT("Create or partially update a Niagara Effect Type policy with validated basic culling/spawn settings. Indexed patches preserve advanced fields. Explicit save, no system assignment, no automatic performance tuning.");
		Tool.InputSchema = ObjectSchema(Props, Required);
		Tool.Execute.BindLambda([Mode](const FObject& Input, FObject& Out) { return Execute(Input, Out, Mode); });
		FString Error;
		if (!Registry.RegisterTool(Tool, Error)) UE_LOG(LogTemp, Error, TEXT("Forge Effect Type registration failed: %s"), *Error);
	}
}
}
