#include "VFXForgeNiagaraAssetTools.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Factories/Factory.h"
#include "FileHelpers.h"
#include "Misc/PackageName.h"
#include "NiagaraDataChannel.h"
#include "NiagaraDataChannelAsset.h"
#include "NiagaraDataChannelVariable.h"
#include "NiagaraDataChannel_Global.h"
#include "NiagaraModule.h"
#include "NiagaraParameterCollection.h"
#include "NiagaraScript.h"
#include "NiagaraSimCache.h"
#include "NiagaraTypes.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "VFXForgeToolRegistry.h"

namespace VFXForgeNiagaraAssetTools
{
namespace
{
using FObject = TSharedPtr<FJsonObject>;
struct FKind { const TCHAR* Name; const TCHAR* Class; const TCHAR* Factory; };
const FKind Kinds[] = {
    { TEXT("data_channel"), TEXT("/Script/Niagara.NiagaraDataChannelAsset"), TEXT("/Script/NiagaraEditor.NiagaraDataChannelAssetFactoryNew") },
    { TEXT("parameter_collection"), TEXT("/Script/Niagara.NiagaraParameterCollection"), TEXT("/Script/NiagaraEditor.NiagaraParameterCollectionFactoryNew") },
    { TEXT("parameter_collection_instance"), TEXT("/Script/Niagara.NiagaraParameterCollectionInstance"), TEXT("/Script/NiagaraEditor.NiagaraParameterCollectionInstanceFactoryNew") },
    { TEXT("parameter_definitions"), TEXT("/Script/NiagaraEditor.NiagaraParameterDefinitions"), TEXT("/Script/NiagaraEditor.NiagaraParameterDefinitionsFactory") },
    { TEXT("simulation_cache"), TEXT("/Script/Niagara.NiagaraSimCache"), TEXT("/Script/NiagaraEditor.NiagaraSimCacheFactoryNew") },
    { TEXT("validation_rule_set"), TEXT("/Script/Niagara.NiagaraValidationRuleSet"), nullptr },
    { TEXT("module_script"), TEXT("/Script/Niagara.NiagaraScript"), TEXT("/Script/NiagaraEditor.NiagaraModuleScriptFactory") },
    { TEXT("function_script"), TEXT("/Script/Niagara.NiagaraScript"), TEXT("/Script/NiagaraEditor.NiagaraFunctionScriptFactory") },
    { TEXT("dynamic_input_script"), TEXT("/Script/Niagara.NiagaraScript"), TEXT("/Script/NiagaraEditor.NiagaraDynamicInputScriptFactory") }
};

bool Fail(FObject& Out, const TCHAR* Code, const FString& Message)
{
    Out = MakeShared<FJsonObject>();
    Out->SetBoolField(TEXT("success"), false);
    Out->SetStringField(TEXT("error_code"), Code);
    Out->SetStringField(TEXT("error_message"), Message);
    return false;
}

const FKind* FindKind(const FString& Name)
{
    for (const FKind& Kind : Kinds) if (Name == Kind.Name) return &Kind;
    return nullptr;
}

bool Matches(UObject* Asset, const FKind& Kind)
{
    UClass* Class = LoadClass<UObject>(nullptr, Kind.Class);
    if (!Class || !Asset || !Asset->IsA(Class)) return false;
    if (UNiagaraScript* Script = Cast<UNiagaraScript>(Asset))
    {
        const ENiagaraScriptUsage Usage = FString(Kind.Name) == TEXT("module_script") ? ENiagaraScriptUsage::Module
            : FString(Kind.Name) == TEXT("function_script") ? ENiagaraScriptUsage::Function : ENiagaraScriptUsage::DynamicInput;
        return Script->GetUsage() == Usage;
    }
    return true;
}

bool ReadPath(const FObject& In, FString& ObjectPath, FString& PackagePath)
{
    FString Path;
    if (!In->TryGetStringField(TEXT("asset_path"), Path) || Path.IsEmpty() || Path.Contains(TEXT(":"))) return false;
    PackagePath = FPackageName::ObjectPathToPackageName(Path);
    if (!FPackageName::IsValidLongPackageName(PackagePath)) return false;
    const FString Name = FPackageName::GetLongPackageAssetName(PackagePath);
    ObjectPath = PackagePath + TEXT(".") + Name;
    return !Path.Contains(TEXT(".")) || Path == ObjectPath;
}

// Bounded text readback, not a serialization recipe. Arrays expose counts and capped elements.
FObject ReadProperties(UObject& Asset, int32& Budget, int32 Depth = 0)
{
    FObject Result = MakeShared<FJsonObject>();
    Result->SetStringField(TEXT("object_path"), Asset.GetPathName());
    Result->SetStringField(TEXT("class_path"), Asset.GetClass()->GetPathName());
    TArray<TSharedPtr<FJsonValue>> Properties;
    int32 Total = 0;
    for (TFieldIterator<FProperty> It(Asset.GetClass()); It; ++It)
    {
        FProperty* Property = *It;
        if (Property->HasAnyPropertyFlags(CPF_Transient | CPF_Deprecated)) continue;
        ++Total;
        if (Properties.Num() >= 128 || Budget <= 0) continue;
        --Budget;
        FObject Entry = MakeShared<FJsonObject>();
        Entry->SetStringField(TEXT("name"), Property->GetName());
        Entry->SetStringField(TEXT("type"), Property->GetCPPType());
        Entry->SetBoolField(TEXT("editable"), Property->HasAnyPropertyFlags(CPF_Edit));
        void* Value = Property->ContainerPtrToValuePtr<void>(&Asset);
        if (FArrayProperty* Array = CastField<FArrayProperty>(Property))
        {
            FScriptArrayHelper Helper(Array, Value);
            Entry->SetNumberField(TEXT("element_count"), Helper.Num());
            TArray<TSharedPtr<FJsonValue>> Elements;
            for (int32 Index = 0; Index < FMath::Min(Helper.Num(), 32) && Budget > 0; ++Index)
            {
                --Budget;
                FString Text;
                Array->Inner->ExportTextItem_Direct(Text, Helper.GetRawPtr(Index), nullptr, &Asset, PPF_None);
                FObject Element = MakeShared<FJsonObject>();
                Element->SetStringField(TEXT("value_text"), Text.Left(2048));
                Element->SetBoolField(TEXT("text_truncated"), Text.Len() > 2048);
                if (FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(Array->Inner))
                {
                    UObject* Child = ObjectProperty->GetObjectPropertyValue(Helper.GetRawPtr(Index));
                    if (Child && Child->IsIn(&Asset) && Depth < 2 && Budget > 0) Element->SetObjectField(TEXT("object"), ReadProperties(*Child, Budget, Depth + 1));
                    Element->SetBoolField(TEXT("depth_limited"), Child && Child->IsIn(&Asset) && Depth >= 2);
                }
                Elements.Add(MakeShared<FJsonValueObject>(Element));
            }
            Entry->SetArrayField(TEXT("elements"), Elements);
            Entry->SetBoolField(TEXT("elements_truncated"), Helper.Num() > Elements.Num());
        }
        else if (FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(Property))
        {
            UObject* Child = ObjectProperty->GetObjectPropertyValue(Value);
            Entry->SetStringField(TEXT("object_path"), Child ? Child->GetPathName() : TEXT(""));
            if (Child && Child->IsIn(&Asset) && Depth < 2 && Budget > 0) Entry->SetObjectField(TEXT("object"), ReadProperties(*Child, Budget, Depth + 1));
            Entry->SetBoolField(TEXT("depth_limited"), Child && Child->IsIn(&Asset) && Depth >= 2);
        }
        else
        {
            FString Text;
            Property->ExportTextItem_Direct(Text, Value, nullptr, &Asset, PPF_None);
            Entry->SetStringField(TEXT("value_text"), Text.Left(2048));
            Entry->SetBoolField(TEXT("text_truncated"), Text.Len() > 2048);
        }
        Properties.Add(MakeShared<FJsonValueObject>(Entry));
    }
    Result->SetArrayField(TEXT("properties"), Properties);
    Result->SetNumberField(TEXT("property_count"), Total);
    Result->SetBoolField(TEXT("properties_truncated"), Total > Properties.Num());
    Result->SetBoolField(TEXT("budget_exhausted"), Budget <= 0);
    return Result;
}

FObject Describe(UObject& Asset, const FKind& Kind)
{
    FObject Out = MakeShared<FJsonObject>();
    Out->SetBoolField(TEXT("success"), true);
    Out->SetStringField(TEXT("kind"), Kind.Name);
    Out->SetStringField(TEXT("asset_path"), Asset.GetPathName());
    Out->SetBoolField(TEXT("package_dirty"), Asset.GetOutermost()->IsDirty());
    if (UNiagaraSimCache* Cache = Cast<UNiagaraSimCache>(&Asset))
    {
        Out->SetBoolField(TEXT("cache_valid"), Cache->IsCacheValid());
        Out->SetNumberField(TEXT("frame_count"), Cache->GetNumFrames());
        Out->SetNumberField(TEXT("emitter_count"), Cache->GetNumEmitters());
        Out->SetNumberField(TEXT("start_seconds"), Cache->GetStartSeconds());
        Out->SetNumberField(TEXT("duration_seconds"), Cache->GetDurationSeconds());
        Out->SetStringField(TEXT("system_path"), Cache->GetSystemAsset().ToSoftObjectPath().ToString());
        Out->SetStringField(TEXT("limitation"), TEXT("Metadata only. No particle-buffer readback, capture or component playback."));
    }
    else if (UNiagaraScript* Script = Cast<UNiagaraScript>(&Asset))
    {
        Out->SetStringField(TEXT("script_usage"), StaticEnum<ENiagaraScriptUsage>()->GetNameStringByValue(static_cast<int64>(Script->GetUsage())));
        Out->SetStringField(TEXT("graph_tool"), TEXT("inspect_niagara_script_graph"));
        Out->SetStringField(TEXT("limitation"), TEXT("Standalone script identity only here; use graph inspection. Creation does not compile or author logic."));
    }
    else
    {
        int32 Budget = 512;
        Out->SetObjectField(TEXT("configuration"), ReadProperties(Asset, Budget));
        Out->SetBoolField(TEXT("configuration_budget_exhausted"), Budget <= 0);
        Out->SetStringField(TEXT("value_scope"), TEXT("Serialized asset configuration, not runtime values or subscription propagation."));
    }
    if (UNiagaraDataChannelAsset* ChannelAsset = Cast<UNiagaraDataChannelAsset>(&Asset))
    {
        UNiagaraDataChannel* Channel = ChannelAsset->Get();
        Out->SetBoolField(TEXT("has_channel_implementation"), Channel != nullptr);
        if (Channel)
        {
            Out->SetStringField(TEXT("channel_implementation_class"), Channel->GetClass()->GetPathName());
            TArray<TSharedPtr<FJsonValue>> Variables;
            for (const FNiagaraDataChannelVariable& Variable : Channel->GetVariables())
            {
                FObject Entry = MakeShared<FJsonObject>();
                Entry->SetStringField(TEXT("name"), Variable.GetName().ToString());
                const FNiagaraTypeDefinition& Stored = Variable.GetType();
                FString Token;
                if (Stored == FNiagaraDataChannelVariable::ToDataChannelType(FNiagaraTypeDefinition::GetFloatDef())) Token = TEXT("float");
                else if (Stored == FNiagaraDataChannelVariable::ToDataChannelType(FNiagaraTypeDefinition::GetIntDef())) Token = TEXT("int");
                else if (Stored == FNiagaraDataChannelVariable::ToDataChannelType(FNiagaraTypeDefinition::GetBoolDef())) Token = TEXT("bool");
                else if (Stored == FNiagaraDataChannelVariable::ToDataChannelType(FNiagaraTypeDefinition::GetVec3Def())) Token = TEXT("vec3");
                else if (Stored == FNiagaraDataChannelVariable::ToDataChannelType(FNiagaraTypeDefinition::GetPositionDef())) Token = TEXT("position");
                else if (Stored == FNiagaraDataChannelVariable::ToDataChannelType(FNiagaraTypeDefinition::GetColorDef())) Token = TEXT("color");
                if (!Token.IsEmpty()) Entry->SetStringField(TEXT("type"), Token);
                if (const UStruct* Struct = Stored.GetStruct()) Entry->SetStringField(TEXT("native_type"), Struct->GetPathName());
                Variables.Add(MakeShared<FJsonValueObject>(Entry));
            }
            Out->SetArrayField(TEXT("variables"), Variables);
        }
    }
    return Out;
}

bool JsonString(const FObject& Object, const TCHAR* Field, FString& OutValue)
{
    const TSharedPtr<FJsonValue> Value = Object->TryGetField(Field);
    return Value.IsValid() && Value->Type == EJson::String && Value->TryGetString(OutValue);
}

bool KnownObjectKeys(const FObject& Object, const TArray<FString>& Keys, FString& Error)
{
    for (const auto& Pair : Object->Values)
    {
        if (!Keys.Contains(FString(*Pair.Key)))
        {
            Error = TEXT("Unknown field: ") + FString(*Pair.Key);
            return false;
        }
    }
    return true;
}

bool SourceType(const FString& Token, FNiagaraTypeDefinition& OutType)
{
    if (Token == TEXT("float")) OutType = FNiagaraTypeDefinition::GetFloatDef();
    else if (Token == TEXT("int")) OutType = FNiagaraTypeDefinition::GetIntDef();
    else if (Token == TEXT("bool")) OutType = FNiagaraTypeDefinition::GetBoolDef();
    else if (Token == TEXT("vec3")) OutType = FNiagaraTypeDefinition::GetVec3Def();
    else if (Token == TEXT("position")) OutType = FNiagaraTypeDefinition::GetPositionDef();
    else if (Token == TEXT("color")) OutType = FNiagaraTypeDefinition::GetColorDef();
    else return false;
    return true;
}

bool ChannelProperties(FObjectPropertyBase*& OutDataChannel, FArrayProperty*& OutVariables, FString& Error)
{
    OutDataChannel = CastField<FObjectPropertyBase>(UNiagaraDataChannelAsset::StaticClass()->FindPropertyByName(TEXT("DataChannel")));
    OutVariables = CastField<FArrayProperty>(UNiagaraDataChannel::StaticClass()->FindPropertyByName(TEXT("ChannelVariables")));
    const FStructProperty* Inner = OutVariables ? CastField<FStructProperty>(OutVariables->Inner) : nullptr;
    if (!OutDataChannel || OutDataChannel->PropertyClass != UNiagaraDataChannel::StaticClass()
        || !OutVariables || !Inner || Inner->Struct != FNiagaraDataChannelVariable::StaticStruct())
    {
        Error = TEXT("DataChannel or ChannelVariables reflection does not match the typed Global channel layout.");
        return false;
    }
    return true;
}

bool ParseChannelConfig(const FObject& Input, TArray<FNiagaraDataChannelVariable>& OutVariables, FString& Error)
{
    const TSharedPtr<FJsonValue> ConfigValue = Input->TryGetField(TEXT("channel_config"));
    const FObject* Config = nullptr;
    if (!ConfigValue.IsValid() || ConfigValue->Type != EJson::Object || !ConfigValue->TryGetObject(Config) || !Config || !Config->IsValid())
    {
        Error = TEXT("channel_config must be an object.");
        return false;
    }
    if (!KnownObjectKeys(*Config, { TEXT("implementation"), TEXT("variables") }, Error)) return false;
    FString Implementation;
    const TArray<TSharedPtr<FJsonValue>>* Variables = nullptr;
    if (!JsonString(*Config, TEXT("implementation"), Implementation) || Implementation != TEXT("Global")
        || !(*Config)->TryGetField(TEXT("variables")).IsValid() || (*Config)->TryGetField(TEXT("variables"))->Type != EJson::Array
        || !(*Config)->TryGetArrayField(TEXT("variables"), Variables) || !Variables)
    {
        Error = TEXT("channel_config requires implementation Global and a variables array.");
        return false;
    }
    if (Variables->Num() < 1 || Variables->Num() > 16)
    {
        Error = TEXT("channel_config.variables must contain 1 to 16 entries.");
        return false;
    }
    TArray<FName> Names;
    for (const TSharedPtr<FJsonValue>& EntryValue : *Variables)
    {
        const FObject* Entry = nullptr;
        if (!EntryValue.IsValid() || EntryValue->Type != EJson::Object || !EntryValue->TryGetObject(Entry) || !Entry || !Entry->IsValid())
        {
            Error = TEXT("Each channel variable must be an object.");
            return false;
        }
        if (!KnownObjectKeys(*Entry, { TEXT("name"), TEXT("type") }, Error)) return false;
        FString Name;
        FString TypeToken;
        FNiagaraTypeDefinition Source;
        if (!JsonString(*Entry, TEXT("name"), Name) || !JsonString(*Entry, TEXT("type"), TypeToken) || !SourceType(TypeToken, Source))
        {
            Error = TEXT("Each channel variable requires string name and type float, int, bool, vec3, position, or color.");
            return false;
        }
        const FName VariableName(*Name);
        if (Name.IsEmpty() || VariableName.IsNone() || !FName::IsValidXName(Name, FString(INVALID_OBJECTNAME_CHARACTERS)))
        {
            Error = TEXT("Channel variable name must be a nonempty Niagara-safe FName and not None.");
            return false;
        }
        if (Names.Contains(VariableName))
        {
            Error = TEXT("Channel variable names must be unique, ignoring case.");
            return false;
        }
        const FNiagaraTypeDefinition Stored = FNiagaraDataChannelVariable::ToDataChannelType(Source);
#if WITH_EDITORONLY_DATA
        const bool bAllowed = FNiagaraDataChannelVariable::IsAllowedType(Stored);
#else
        const bool bAllowed = false;
#endif
        if (!bAllowed)
        {
            Error = TEXT("The converted data channel type is not allowed.");
            return false;
        }
        FNiagaraDataChannelVariable Variable;
        Variable.SetName(VariableName);
        Variable.SetType(Stored);
        Names.Add(VariableName);
        OutVariables.Add(Variable);
    }
    return true;
}

void DiscardUnpublishedAsset(UObject& Asset, UPackage& Package)
{
    Asset.ClearFlags(RF_Public | RF_Standalone);
    Asset.Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
    Asset.MarkAsGarbage();
    Package.SetDirtyFlag(false);
    Package.Rename(
        *FString::Printf(TEXT("/Temp/VFXForgeDiscardedChannel_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)),
        nullptr,
        REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
    Package.SetDirtyFlag(false);
    Package.MarkAsGarbage();
}

bool AssignGlobalChannel(UNiagaraDataChannelAsset& Asset, const TArray<FNiagaraDataChannelVariable>& Variables, FString& Code, FString& Error)
{
    FObjectPropertyBase* DataChannelProperty = nullptr;
    FArrayProperty* VariableProperty = nullptr;
    if (!ChannelProperties(DataChannelProperty, VariableProperty, Error))
    {
        Code = TEXT("CHANNEL_REFLECTION");
        return false;
    }
    UNiagaraDataChannel_Global* Channel = NewObject<UNiagaraDataChannel_Global>(&Asset, NAME_None, RF_Transactional);
    if (!Channel)
    {
        Code = TEXT("CREATE_FAILED");
        Error = TEXT("Could not create the owned Global data channel.");
        return false;
    }
    DataChannelProperty->SetObjectPropertyValue_InContainer(&Asset, Channel);
    // PreEditChange drops this channel from world managers. PostEditChangeProperty renews VersionGuid,
    // clears LayoutInfo, rebuilds CPU and GPU layouts, and requests a data-channel refresh.
    Channel->PreEditChange(VariableProperty);
    VariableProperty->CopyCompleteValue(VariableProperty->ContainerPtrToValuePtr<void>(Channel), &Variables);
    FPropertyChangedEvent Edited(VariableProperty, EPropertyChangeType::ValueSet);
    Channel->PostEditChangeProperty(Edited);
    if (!Channel->IsValid())
    {
        Code = TEXT("CHANNEL_LAYOUT_INVALID");
        Error = TEXT("Channel layout is not valid. This checks variable count against CPU and GPU layouts, not runtime delivery.");
        return false;
    }
    return true;
}

bool Execute(const FObject& In, FObject& Out, bool bCreate)
{
    for (const auto& Pair : In->Values)
    {
        if (Pair.Key != TEXT("kind") && Pair.Key != TEXT("asset_path") && !(bCreate && Pair.Key == TEXT("analysis_id"))
            && !(bCreate && (Pair.Key == TEXT("save_asset") || Pair.Key == TEXT("template_path") || Pair.Key == TEXT("parent_collection_path") || Pair.Key == TEXT("channel_config"))))
            return Fail(Out, TEXT("INVALID_ARGUMENT"), TEXT("Unknown input field: ") + FString(*Pair.Key));
    }
    FString KindName, ObjectPath, PackagePath;
    if (!In->TryGetStringField(TEXT("kind"), KindName) || !FindKind(KindName) || !ReadPath(In, ObjectPath, PackagePath))
        return Fail(Out, TEXT("INVALID_ARGUMENT"), TEXT("Provide an allowlisted kind and valid top-level asset_path."));
    const FKind& Kind = *FindKind(KindName);
    if (!bCreate)
    {
        UObject* Asset = LoadObject<UObject>(nullptr, *ObjectPath);
        if (!Matches(Asset, Kind)) return Fail(Out, TEXT("ASSET_TYPE_MISMATCH"), TEXT("Asset missing or kind/script usage does not match."));
        Out = Describe(*Asset, Kind);
        return true;
    }
    bool bSave = false;
    if (!PackagePath.StartsWith(TEXT("/Game/")) || !In->TryGetBoolField(TEXT("save_asset"), bSave))
        return Fail(Out, TEXT("INVALID_ARGUMENT"), TEXT("Creation requires /Game/ and explicit save_asset."));
    if (FindObject<UPackage>(nullptr, *PackagePath) || FPackageName::DoesPackageExist(PackagePath))
        return Fail(Out, TEXT("DESTINATION_EXISTS"), TEXT("Destination package exists; never overwrite."));
    const bool bChannelConfig = In->HasField(TEXT("channel_config"));
    if (bChannelConfig && KindName != TEXT("data_channel"))
        return Fail(Out, TEXT("INVALID_ARGUMENT"), TEXT("channel_config is valid only for kind data_channel."));
    if (bChannelConfig && In->HasField(TEXT("template_path")))
        return Fail(Out, TEXT("INVALID_ARGUMENT"), TEXT("channel_config and template_path cannot both be set."));
    TArray<FNiagaraDataChannelVariable> ChannelVariables;
    if (bChannelConfig)
    {
        FString ConfigError;
        FObjectPropertyBase* DataChannelProperty = nullptr;
        FArrayProperty* VariableProperty = nullptr;
        if (!INiagaraModule::DataChannelsEnabled())
            return Fail(Out, TEXT("DATA_CHANNELS_DISABLED"), TEXT("Niagara Data Channels are disabled. No channel asset was created."));
        if (!ChannelProperties(DataChannelProperty, VariableProperty, ConfigError))
            return Fail(Out, TEXT("CHANNEL_REFLECTION"), ConfigError);
        (void)DataChannelProperty;
        (void)VariableProperty;
        if (!ParseChannelConfig(In, ChannelVariables, ConfigError))
            return Fail(Out, TEXT("INVALID_ARGUMENT"), ConfigError);
    }
    FString TemplatePath, ParentPath;
    In->TryGetStringField(TEXT("template_path"), TemplatePath);
    In->TryGetStringField(TEXT("parent_collection_path"), ParentPath);
    TStrongObjectPtr<UObject> Template(TemplatePath.IsEmpty() ? nullptr : LoadObject<UObject>(nullptr, *TemplatePath));
    if (!TemplatePath.IsEmpty() && !Matches(Template.Get(), Kind))
        return Fail(Out, TEXT("TEMPLATE_TYPE_MISMATCH"), TEXT("Template must match kind and script usage."));
    TStrongObjectPtr<UNiagaraParameterCollection> Parent;
    if (KindName == TEXT("parameter_collection_instance"))
    {
        if (ParentPath.IsEmpty() && !Template.IsValid())
            return Fail(Out, TEXT("PARENT_REQUIRED"), TEXT("Instance requires parent_collection_path or a parented instance template."));
        if (!ParentPath.IsEmpty())
        {
            Parent.Reset(LoadObject<UNiagaraParameterCollection>(nullptr, *ParentPath));
            if (!Parent.IsValid()) return Fail(Out, TEXT("PARENT_NOT_FOUND"), TEXT("Parent collection does not exist."));
        }
        else if (!CastChecked<UNiagaraParameterCollectionInstance>(Template.Get())->GetParent())
            return Fail(Out, TEXT("PARENT_REQUIRED"), TEXT("Template instance has no parent."));
    }
    else if (!ParentPath.IsEmpty()) return Fail(Out, TEXT("INVALID_ARGUMENT"), TEXT("parent_collection_path is instance-only."));
    if (KindName == TEXT("data_channel") && !bChannelConfig && (!Template.IsValid() || !CastChecked<UNiagaraDataChannelAsset>(Template.Get())->Get()))
        return Fail(Out, TEXT("TEMPLATE_REQUIRED"), TEXT("Data Channel requires a configured template with a channel implementation. No empty channel asset is created."));
    UClass* AssetClass = LoadClass<UObject>(nullptr, Kind.Class);
    TStrongObjectPtr<UFactory> Factory;
    if (!Template.IsValid() && Kind.Factory)
    {
        UClass* FactoryClass = LoadClass<UFactory>(nullptr, Kind.Factory);
        if (!FactoryClass) return Fail(Out, TEXT("FACTORY_UNAVAILABLE"), TEXT("Native factory class unavailable in this engine."));
        Factory.Reset(NewObject<UFactory>(GetTransientPackage(), FactoryClass));
    }
    if (!AssetClass) return Fail(Out, TEXT("CLASS_UNAVAILABLE"), TEXT("Asset class unavailable."));
    FScopedTransaction Transaction(NSLOCTEXT("VFXForge", "CreateNiagaraAsset", "Create Niagara Asset"));
    UPackage* Package = CreatePackage(*PackagePath);
    const FName Name(*FPackageName::GetLongPackageAssetName(PackagePath));
    UObject* Asset = Template.IsValid() ? DuplicateObject<UObject>(Template.Get(), Package, Name)
        : Factory.IsValid() ? Factory->FactoryCreateNew(AssetClass, Package, Name, RF_Public | RF_Standalone | RF_Transactional, nullptr, GWarn)
        : NewObject<UObject>(Package, AssetClass, Name, RF_Public | RF_Standalone | RF_Transactional);
    if (!Asset)
    {
        Transaction.Cancel();
        return Fail(Out, TEXT("CREATE_FAILED"), TEXT("Native factory failed."));
    }
    Asset->ClearFlags(RF_Transient);
    Asset->SetFlags(RF_Public | RF_Standalone | RF_Transactional);
    if (Parent.IsValid()) CastChecked<UNiagaraParameterCollectionInstance>(Asset)->SetParent(Parent.Get());
    if (bChannelConfig)
    {
        FString SetupCode, SetupError;
        if (!AssignGlobalChannel(*CastChecked<UNiagaraDataChannelAsset>(Asset), ChannelVariables, SetupCode, SetupError))
        {
            Transaction.Cancel();
            DiscardUnpublishedAsset(*Asset, *Package);
            return Fail(Out, *SetupCode, SetupError);
        }
    }
    FAssetRegistryModule::AssetCreated(Asset);
    Asset->MarkPackageDirty();
    if (bSave && !UEditorLoadingAndSavingUtils::SavePackages({ Package }, false))
    {
        Transaction.Cancel();
        FAssetRegistryModule::AssetDeleted(Asset);
        Asset->ClearFlags(RF_Public | RF_Standalone);
        Asset->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
        Asset->MarkAsGarbage();
        Package->SetDirtyFlag(false);
        return Fail(Out, TEXT("SAVE_FAILED"), TEXT("In-memory creation removed; inspect filesystem before retrying."));
    }
    Out = Describe(*Asset, Kind);
    Out->SetBoolField(TEXT("saved"), bSave);
    Out->SetBoolField(TEXT("created"), true);
    Out->SetStringField(TEXT("scope_note"), TEXT("Asset creation/template duplication only. No subscriptions, system bindings, runtime channel writes, cache capture/playback or rule execution."));
    return true;
}

FObject Property(const TCHAR* Type, const TCHAR* Description)
{
    FObject Out = MakeShared<FJsonObject>();
    Out->SetStringField(TEXT("type"), Type);
    Out->SetStringField(TEXT("description"), Description);
    return Out;
}
}

void Register(FVFXForgeToolRegistry& Registry)
{
    for (bool bCreate : { false, true })
    {
        FObject Properties = MakeShared<FJsonObject>();
        FObject Kind = Property(TEXT("string"), TEXT("Asset category; scripts are checked by usage, not merely class."));
        TArray<TSharedPtr<FJsonValue>> Names;
        for (const FKind& Item : Kinds) Names.Add(MakeShared<FJsonValueString>(Item.Name));
        Kind->SetArrayField(TEXT("enum"), Names);
        Properties->SetObjectField(TEXT("kind"), Kind);
        Properties->SetObjectField(TEXT("asset_path"), Property(TEXT("string"), TEXT("Top-level package or canonical object path; creation only /Game/.")));
        TArray<TSharedPtr<FJsonValue>> Required = { MakeShared<FJsonValueString>(TEXT("kind")), MakeShared<FJsonValueString>(TEXT("asset_path")) };
        if (bCreate)
        {
            Properties->SetObjectField(TEXT("save_asset"), Property(TEXT("boolean"), TEXT("Required; false leaves a dirty in-memory asset.")));
            Properties->SetObjectField(TEXT("template_path"), Property(TEXT("string"), TEXT("Canonical object path to compatible source. Required for a Data Channel when channel_config is absent. Instanced configuration is duplicated; external references remain references.")));
            Properties->SetObjectField(TEXT("parent_collection_path"), Property(TEXT("string"), TEXT("Instance-only parent collection object path; required without a parented template.")));
            FObject Variable = Property(TEXT("object"), TEXT("One typed Global channel variable."));
            Variable->SetBoolField(TEXT("additionalProperties"), false);
            FObject VariableProps = MakeShared<FJsonObject>();
            FObject VariableType = Property(TEXT("string"), TEXT("float, int, bool, vec3, position, or color."));
            TArray<TSharedPtr<FJsonValue>> TypeNames;
            for (const TCHAR* Token : { TEXT("float"), TEXT("int"), TEXT("bool"), TEXT("vec3"), TEXT("position"), TEXT("color") })
                TypeNames.Add(MakeShared<FJsonValueString>(Token));
            VariableType->SetArrayField(TEXT("enum"), TypeNames);
            VariableProps->SetObjectField(TEXT("name"), Property(TEXT("string"), TEXT("Nonempty Niagara-safe FName. None is refused. Uniqueness ignores case.")));
            VariableProps->SetObjectField(TEXT("type"), VariableType);
            Variable->SetObjectField(TEXT("properties"), VariableProps);
            TArray<TSharedPtr<FJsonValue>> VariableRequired = { MakeShared<FJsonValueString>(TEXT("name")), MakeShared<FJsonValueString>(TEXT("type")) };
            Variable->SetArrayField(TEXT("required"), VariableRequired);
            FObject VariableArray = Property(TEXT("array"), TEXT("1 to 16 variables in stored order."));
            VariableArray->SetObjectField(TEXT("items"), Variable);
            VariableArray->SetNumberField(TEXT("minItems"), 1);
            VariableArray->SetNumberField(TEXT("maxItems"), 16);
            FObject Config = Property(TEXT("object"), TEXT("Create-only Global Data Channel schema. Mutually exclusive with template_path. Not a class path and not a runtime write."));
            Config->SetBoolField(TEXT("additionalProperties"), false);
            FObject ConfigProps = MakeShared<FJsonObject>();
            FObject Implementation = Property(TEXT("string"), TEXT("Global only."));
            Implementation->SetArrayField(TEXT("enum"), { MakeShared<FJsonValueString>(TEXT("Global")) });
            ConfigProps->SetObjectField(TEXT("implementation"), Implementation);
            ConfigProps->SetObjectField(TEXT("variables"), VariableArray);
            Config->SetObjectField(TEXT("properties"), ConfigProps);
            TArray<TSharedPtr<FJsonValue>> ConfigRequired = { MakeShared<FJsonValueString>(TEXT("implementation")), MakeShared<FJsonValueString>(TEXT("variables")) };
            Config->SetArrayField(TEXT("required"), ConfigRequired);
            Properties->SetObjectField(TEXT("channel_config"), Config);
            Required.Add(MakeShared<FJsonValueString>(TEXT("save_asset")));
        }
        FVFXForgeToolDefinition Tool;
        Tool.ToolsetName = TEXT("Niagara");
        Tool.Name = bCreate ? TEXT("create_niagara_asset") : TEXT("inspect_niagara_asset");
        Tool.Description = bCreate ? TEXT("Create standalone Niagara library assets with native factories, compatible templates, or a new Global Data Channel variable list. No overwrite, no dialogs, no graph authoring, and no runtime channel transport.")
            : TEXT("Read bounded asset configuration for Niagara channels, collections/instances, definitions and validation sets; script identity and Sim Cache metadata. Data Channel variables are read through GetVariables. Not a full reconstruction recipe or runtime evaluation.");
        Tool.InputSchema = Property(TEXT("object"), TEXT(""));
        Tool.InputSchema->SetBoolField(TEXT("additionalProperties"), false);
        Tool.InputSchema->SetObjectField(TEXT("properties"), Properties);
        Tool.InputSchema->SetArrayField(TEXT("required"), Required);
        Tool.Execute.BindLambda([bCreate](const FObject& In, FObject& Out) { return Execute(In, Out, bCreate); });
        FString Error;
        if (!Registry.RegisterTool(Tool, Error)) UE_LOG(LogTemp, Error, TEXT("Niagara asset registration failed: %s"), *Error);
    }
}
}
