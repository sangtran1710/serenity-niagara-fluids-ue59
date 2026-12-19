#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/PackageName.h"
#include "HAL/FileManager.h"
#include "NiagaraDataChannel.h"
#include "NiagaraDataChannelAsset.h"
#include "NiagaraDataChannelVariable.h"
#include "NiagaraDataChannel_Global.h"
#include "NiagaraModule.h"
#include "NiagaraTypes.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "VFXForgeNiagaraAssetTools.h"
#include "VFXForgeToolRegistry.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeNiagaraAssetTest, "VFXForge.Niagara.AssetLibrary",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraAssetTest::RunTest(const FString& Parameters)
{
    FVFXForgeToolRegistry Registry;
    VFXForgeNiagaraAssetTools::Register(Registry);
    const FString Root = TEXT("/Game/VFXForgeTests/Library_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
    TArray<UObject*> Fixtures;
    TSharedPtr<FJsonObject> Out;
    auto Input = [&](const TCHAR* Kind, const FString& Suffix)
    {
        auto In = MakeShared<FJsonObject>();
        In->SetStringField(TEXT("kind"), Kind);
        In->SetStringField(TEXT("asset_path"), Root + Suffix);
        In->SetBoolField(TEXT("save_asset"), false);
        return In;
    };
    auto Create = [&](const TSharedPtr<FJsonObject>& In)
    {
        const bool Result = Registry.ExecuteTool(TEXT("Niagara"), TEXT("create_niagara_asset"), In, Out);
        if (Result)
        {
            UObject* Asset = FindObject<UObject>(nullptr, *Out->GetStringField(TEXT("asset_path")));
            Fixtures.Add(Asset);
        }
        return Result;
    };
    for (const TCHAR* Kind : { TEXT("parameter_collection"), TEXT("parameter_definitions"), TEXT("simulation_cache"),
        TEXT("validation_rule_set"), TEXT("module_script"), TEXT("function_script"), TEXT("dynamic_input_script") })
    {
        auto In = Input(Kind, TEXT("_") + FString(Kind));
        TestTrue(FString(TEXT("Native create: ")) + Kind, Create(In));
        TestFalse(TEXT("Refuse overwrite"), Create(In));
        In->RemoveField(TEXT("save_asset"));
        TestTrue(FString(TEXT("Inspect: ")) + Kind, Registry.ExecuteTool(TEXT("Niagara"), TEXT("inspect_niagara_asset"), In, Out));
        if (FString(Kind) == TEXT("simulation_cache") && Out.IsValid())
        {
            TestEqual(TEXT("Empty cache has no frames"), Out->GetNumberField(TEXT("frame_count")), 0.0);
            TestFalse(TEXT("Empty cache not valid"), Out->GetBoolField(TEXT("cache_valid")));
        }
    }
    auto In = Input(TEXT("parameter_collection_instance"), TEXT("_Instance"));
    TestFalse(TEXT("Instance requires parent"), Create(In));
    In->SetStringField(TEXT("parent_collection_path"), Root + TEXT("_parameter_collection.") + FPackageName::GetLongPackageAssetName(Root + TEXT("_parameter_collection")));
    TestTrue(TEXT("Create parented instance"), Create(In));
    In = Input(TEXT("data_channel"), TEXT("_Channel"));
    TestFalse(TEXT("Empty channel creation refused"), Create(In));
    const FString ChannelPackage = Root + TEXT("_Template");
    auto* Channel = NewObject<UNiagaraDataChannelAsset>(CreatePackage(*ChannelPackage), *FPackageName::GetLongPackageAssetName(ChannelPackage), RF_Public | RF_Standalone);
    Fixtures.Add(Channel);
    UClass* ChannelClass = LoadClass<UObject>(nullptr, TEXT("/Script/Niagara.NiagaraDataChannel_Global"));
    FObjectPropertyBase* ChannelProperty = FindFProperty<FObjectPropertyBase>(Channel->GetClass(), TEXT("DataChannel"));
    if (TestNotNull(TEXT("Global channel class"), ChannelClass) && TestNotNull(TEXT("Channel property"), ChannelProperty))
    {
        ChannelProperty->SetObjectPropertyValue_InContainer(Channel, NewObject<UObject>(Channel, ChannelClass));
        In->SetStringField(TEXT("template_path"), Channel->GetPathName());
        TestTrue(TEXT("Duplicate configured channel"), Create(In));
        if (Out.IsValid() && Out->GetBoolField(TEXT("success")))
        {
            auto* Clone = FindObject<UNiagaraDataChannelAsset>(nullptr, *Out->GetStringField(TEXT("asset_path")));
            TestTrue(TEXT("Channel implementation duplicated"), Clone && Clone->Get() && Clone->Get() != Channel->Get());
        }
    }
    In = Input(TEXT("function_script"), TEXT("_WrongTemplate"));
    In->SetStringField(TEXT("template_path"), Root + TEXT("_module_script.") + FPackageName::GetLongPackageAssetName(Root + TEXT("_module_script")));
    TestFalse(TEXT("Script usage mismatch rejected"), Create(In));
    In = Input(TEXT("module_script"), TEXT("_MissingSave"));
    In->RemoveField(TEXT("save_asset"));
    TestFalse(TEXT("Explicit save decision required"), Create(In));
    In->SetBoolField(TEXT("save_asset"), false);
    In->SetStringField(TEXT("asset_path"), TEXT("/Engine/ForbiddenLibrary"));
    TestFalse(TEXT("Engine creation refused"), Create(In));
    In->SetStringField(TEXT("asset_path"), Root + TEXT("_Subobject:Invalid"));
    TestFalse(TEXT("Subobject destination refused"), Create(In));
    In = Input(TEXT("parameter_collection"), TEXT("_Saved"));
    In->SetBoolField(TEXT("save_asset"), true);
    if (TestTrue(TEXT("Save native collection"), Create(In)))
    {
        const FString File = FPackageName::LongPackageNameToFilename(Root + TEXT("_Saved"), FPackageName::GetAssetPackageExtension());
        TestTrue(TEXT("Saved package exists"), IFileManager::Get().FileExists(*File));
        TestFalse(TEXT("Saved asset clean"), Out->GetBoolField(TEXT("package_dirty")));
        TestTrue(TEXT("Remove test-owned file"), IFileManager::Get().Delete(*File));
    }
    bool bGateCalled = false;
    FVFXForgeKnowledgeGateValidator Gate;
    Gate.BindLambda([&](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>& Result)
    {
        bGateCalled = true;
        Result = MakeShared<FJsonObject>();
        Result->SetBoolField(TEXT("success"), false);
        return false;
    });
    Registry.SetKnowledgeGateValidator(Gate);
    In = Input(TEXT("parameter_collection"), TEXT("_parameter_collection"));
    In->RemoveField(TEXT("save_asset"));
    TestTrue(TEXT("Inspection bypasses write gate"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("inspect_niagara_asset"), In, Out));
    TestFalse(TEXT("Read does not invoke gate"), bGateCalled);
    TestFalse(TEXT("Creation obeys write gate"), Create(Input(TEXT("parameter_collection"), TEXT("_Gated"))));
    TestTrue(TEXT("Write gate invoked"), bGateCalled);
    for (UObject* Asset : Fixtures)
    {
        if (!Asset) continue;
        FAssetRegistryModule::AssetDeleted(Asset);
        Asset->ClearFlags(RF_Public | RF_Standalone);
        Asset->GetOutermost()->SetDirtyFlag(false);
        Asset->MarkAsGarbage();
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeNiagaraDataChannelSchemaTest, "VFXForge.Niagara.DataChannelSchema",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraDataChannelSchemaTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    if (!INiagaraModule::DataChannelsEnabled())
    {
        AddError(TEXT("Prerequisite failed: INiagaraModule::DataChannelsEnabled is false."));
        return false;
    }
    FVFXForgeToolRegistry Registry;
    VFXForgeNiagaraAssetTools::Register(Registry);
    const FString Root = TEXT("/Game/VFXForge/Tests/DataChannelSchema_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
    TArray<UObject*> Fixtures;
    auto Cleanup = [&Fixtures]()
    {
        for (UObject* Asset : Fixtures)
        {
            if (!Asset) continue;
            FAssetRegistryModule::AssetDeleted(Asset);
            Asset->ClearFlags(RF_Public | RF_Standalone);
            Asset->GetOutermost()->SetDirtyFlag(false);
            Asset->MarkAsGarbage();
        }
    };
    const FNiagaraTypeDefinition ExpectedTypes[] = {
        FNiagaraDataChannelVariable::ToDataChannelType(FNiagaraTypeDefinition::GetFloatDef()),
        FNiagaraDataChannelVariable::ToDataChannelType(FNiagaraTypeDefinition::GetIntDef()),
        FNiagaraDataChannelVariable::ToDataChannelType(FNiagaraTypeDefinition::GetBoolDef()),
        FNiagaraDataChannelVariable::ToDataChannelType(FNiagaraTypeDefinition::GetVec3Def()),
        FNiagaraDataChannelVariable::ToDataChannelType(FNiagaraTypeDefinition::GetPositionDef()),
        FNiagaraDataChannelVariable::ToDataChannelType(FNiagaraTypeDefinition::GetColorDef())
    };
    const TCHAR* ExpectedTokens[] = { TEXT("float"), TEXT("int"), TEXT("bool"), TEXT("vec3"), TEXT("position"), TEXT("color") };
    const TCHAR* ExpectedNames[] = { TEXT("Width"), TEXT("Count"), TEXT("Enabled"), TEXT("Offset"), TEXT("Point"), TEXT("Tint") };

    auto Absent = [](const FString& PackagePath)
    {
        return FindObject<UPackage>(nullptr, *PackagePath) == nullptr && !FPackageName::DoesPackageExist(PackagePath);
    };
    auto Base = [&](const TCHAR* Kind, const FString& Suffix)
    {
        auto In = MakeShared<FJsonObject>();
        In->SetStringField(TEXT("kind"), Kind);
        In->SetStringField(TEXT("asset_path"), Root + Suffix);
        In->SetBoolField(TEXT("save_asset"), false);
        return In;
    };
    auto Variable = [](const FString& Name, const FString& Type)
    {
        auto Entry = MakeShared<FJsonObject>();
        Entry->SetStringField(TEXT("name"), Name);
        Entry->SetStringField(TEXT("type"), Type);
        return Entry;
    };
    auto Config = [](const TArray<TSharedPtr<FJsonValue>>& Variables)
    {
        auto Object = MakeShared<FJsonObject>();
        Object->SetStringField(TEXT("implementation"), TEXT("Global"));
        Object->SetArrayField(TEXT("variables"), Variables);
        return Object;
    };
    auto Six = [&]()
    {
        TArray<TSharedPtr<FJsonValue>> Variables;
        for (int32 Index = 0; Index < 6; ++Index) Variables.Add(MakeShared<FJsonValueObject>(Variable(ExpectedNames[Index], ExpectedTokens[Index])));
        return Config(Variables);
    };
    auto Refuse = [&](const TSharedPtr<FJsonObject>& In, const TCHAR* Code, const FString& PackagePath)
    {
        TSharedPtr<FJsonObject> Out;
        const bool bCreated = Registry.ExecuteTool(TEXT("Niagara"), TEXT("create_niagara_asset"), In, Out);
        TestFalse(TEXT("Invalid create is refused"), bCreated);
        FString Actual;
        if (!TestTrue(TEXT("Refusal receipt has error_code"), Out.IsValid() && Out->TryGetStringField(TEXT("error_code"), Actual)))
        {
            AddError(FString::Printf(TEXT("Refusal for %s has no error_code. create_returned=%s"), *PackagePath, bCreated ? TEXT("true") : TEXT("false")));
        }
        else
        {
            TestEqual(TEXT("Invalid create error"), Actual, FString(Code));
        }
        TestTrue(TEXT("Invalid create leaves no package"), Absent(PackagePath));
    };

    const TSharedRef<FJsonObject> Describe = Registry.DescribeToolset(TEXT("Niagara"));
    const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
    const TSharedPtr<FJsonObject>* CreateTool = nullptr;
    if (Describe->TryGetArrayField(TEXT("tools"), Tools))
    {
        for (const TSharedPtr<FJsonValue>& Value : *Tools)
        {
            const TSharedPtr<FJsonObject>* Tool = nullptr;
            FString Name;
            if (Value->TryGetObject(Tool) && Tool && (*Tool)->TryGetStringField(TEXT("name"), Name) && Name == TEXT("create_niagara_asset"))
                CreateTool = Tool;
        }
    }
    const TSharedPtr<FJsonObject>* Schema = nullptr;
    const TSharedPtr<FJsonObject>* SchemaProps = nullptr;
    const TSharedPtr<FJsonObject>* ChannelConfig = nullptr;
    if (!TestTrue(TEXT("Create schema exists"), CreateTool && (*CreateTool)->TryGetObjectField(TEXT("input_schema"), Schema) && Schema
        && (*Schema)->TryGetObjectField(TEXT("properties"), SchemaProps) && SchemaProps
        && (*SchemaProps)->TryGetObjectField(TEXT("channel_config"), ChannelConfig) && ChannelConfig))
        return false;
    bool bAdditionalProperties = true;
    if (!TestTrue(TEXT("channel_config additionalProperties is false"),
        (*ChannelConfig)->TryGetBoolField(TEXT("additionalProperties"), bAdditionalProperties) && bAdditionalProperties == false))
        return false;
    double MinItems = 0, MaxItems = 0;
    const TSharedPtr<FJsonObject>* VariableArray = nullptr;
    TestTrue(TEXT("Variable bounds"), (*ChannelConfig)->TryGetObjectField(TEXT("properties"), SchemaProps) && SchemaProps
        && (*SchemaProps)->TryGetObjectField(TEXT("variables"), VariableArray) && VariableArray
        && (*VariableArray)->TryGetNumberField(TEXT("minItems"), MinItems) && MinItems == 1.0
        && (*VariableArray)->TryGetNumberField(TEXT("maxItems"), MaxItems) && MaxItems == 16.0);

    TSharedPtr<FJsonObject> Created;
    auto CreateInput = Base(TEXT("data_channel"), TEXT("_Schema"));
    CreateInput->SetObjectField(TEXT("channel_config"), Six());
    if (!TestTrue(TEXT("Create six-type Global channel"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("create_niagara_asset"), CreateInput, Created)))
    {
        FString Message;
        if (Created.IsValid() && Created->TryGetStringField(TEXT("error_message"), Message)) AddError(Message);
        return false;
    }
    TestFalse(TEXT("Create did not save"), Created->GetBoolField(TEXT("saved")));
    TestTrue(TEXT("Create reports created"), Created->GetBoolField(TEXT("created")));
    FString CreatedPath;
    if (!TestTrue(TEXT("Create receipt has asset_path"), Created.IsValid() && Created->TryGetStringField(TEXT("asset_path"), CreatedPath)))
    {
        AddError(TEXT("Channel create returned success without asset_path."));
        return false;
    }
    const FString CreatedPackage = FPackageName::ObjectPathToPackageName(CreatedPath);
    TestFalse(TEXT("No schema file was written"), IFileManager::Get().FileExists(*FPackageName::LongPackageNameToFilename(CreatedPackage, FPackageName::GetAssetPackageExtension())));
    UNiagaraDataChannelAsset* Source = FindObject<UNiagaraDataChannelAsset>(nullptr, *CreatedPath);
    Fixtures.Add(Source);
    if (!TestNotNull(TEXT("Created channel asset"), Source) || !TestNotNull(TEXT("Owned Global channel"), Source->Get()))
    {
        Cleanup();
        return false;
    }
    TestEqual(TEXT("Implementation class"), Source->Get()->GetClass(), UNiagaraDataChannel_Global::StaticClass());
    TestTrue(TEXT("Layout is valid"), Source->Get()->IsValid());
    const int32 SourceCount = Source->Get()->GetVariables().Num();
    if (!TestEqual(TEXT("Six variables"), SourceCount, 6))
    {
        Cleanup();
        return false;
    }
    for (int32 Index = 0; Index < SourceCount; ++Index)
    {
        TestEqual(TEXT("Variable name"), Source->Get()->GetVariables()[Index].GetName(), FName(ExpectedNames[Index]));
        TestTrue(TEXT("Stored converted type"), Source->Get()->GetVariables()[Index].GetType() == ExpectedTypes[Index]);
    }
    TSharedPtr<FJsonObject> Inspected;
    auto Inspect = Base(TEXT("data_channel"), TEXT("_Schema"));
    Inspect->RemoveField(TEXT("save_asset"));
    Inspect->SetStringField(TEXT("asset_path"), CreatedPath);
    if (!TestTrue(TEXT("Inspect created channel"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("inspect_niagara_asset"), Inspect, Inspected)))
    {
        Cleanup();
        return false;
    }
    TestEqual(TEXT("Inspect class"), Inspected->GetStringField(TEXT("channel_implementation_class")), UNiagaraDataChannel_Global::StaticClass()->GetPathName());
    const TArray<TSharedPtr<FJsonValue>>* InspectedVariables = nullptr;
    if (!TestTrue(TEXT("Inspect variables"), Inspected->TryGetArrayField(TEXT("variables"), InspectedVariables) && InspectedVariables && InspectedVariables->Num() == 6))
    {
        Cleanup();
        return false;
    }
    for (int32 Index = 0; Index < 6; ++Index)
    {
        const TSharedPtr<FJsonObject>* Entry = nullptr;
        FString Name, Type, NativeType;
        TestTrue(TEXT("Inspect entry"), (*InspectedVariables)[Index]->TryGetObject(Entry) && Entry
            && (*Entry)->TryGetStringField(TEXT("name"), Name) && Name == ExpectedNames[Index]
            && (*Entry)->TryGetStringField(TEXT("type"), Type) && Type == ExpectedTokens[Index]
            && (*Entry)->TryGetStringField(TEXT("native_type"), NativeType) && !NativeType.IsEmpty() && NativeType != Type);
    }

    auto CloneInput = Base(TEXT("data_channel"), TEXT("_Clone"));
    CloneInput->SetStringField(TEXT("template_path"), CreatedPath);
    TSharedPtr<FJsonObject> Cloned;
    if (!TestTrue(TEXT("Clone configured channel"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("create_niagara_asset"), CloneInput, Cloned)))
    {
        Cleanup();
        return false;
    }
    FString ClonePath;
    if (!TestTrue(TEXT("Clone receipt has asset_path"), Cloned.IsValid() && Cloned->TryGetStringField(TEXT("asset_path"), ClonePath)))
    {
        AddError(TEXT("Clone create returned success without asset_path."));
        Cleanup();
        return false;
    }
    UNiagaraDataChannelAsset* Clone = FindObject<UNiagaraDataChannelAsset>(nullptr, *ClonePath);
    Fixtures.Add(Clone);
    if (!TestNotNull(TEXT("Clone asset"), Clone) || !TestNotNull(TEXT("Clone channel"), Clone->Get()))
    {
        Cleanup();
        return false;
    }
    TestTrue(TEXT("Clone channel is a distinct object"), Clone->Get() != Source->Get());
    TestTrue(TEXT("Clone outer is the clone asset"), Clone->Get()->GetOuter() == Clone);
    const int32 CloneCount = Clone->Get()->GetVariables().Num();
    if (!TestEqual(TEXT("Clone variable count"), CloneCount, SourceCount) || CloneCount != SourceCount)
    {
        Cleanup();
        return false;
    }
    for (int32 Index = 0; Index < CloneCount; ++Index)
    {
        TestEqual(TEXT("Clone name"), Clone->Get()->GetVariables()[Index].GetName(), Source->Get()->GetVariables()[Index].GetName());
        TestTrue(TEXT("Clone type"), Clone->Get()->GetVariables()[Index].GetType() == Source->Get()->GetVariables()[Index].GetType());
    }

    auto Collection = Base(TEXT("parameter_collection"), TEXT("_Collection"));
    TSharedPtr<FJsonObject> CollectionOut;
    if (TestTrue(TEXT("Other kind still creates"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("create_niagara_asset"), Collection, CollectionOut)))
    {
        FString CollectionPath;
        if (!TestTrue(TEXT("Collection receipt has asset_path"), CollectionOut.IsValid() && CollectionOut->TryGetStringField(TEXT("asset_path"), CollectionPath)))
        {
            AddError(TEXT("Parameter collection create returned success without asset_path."));
            Cleanup();
            return false;
        }
        UObject* CollectionAsset = FindObject<UObject>(nullptr, *CollectionPath);
        Fixtures.Add(CollectionAsset);
        if (!TestNotNull(TEXT("Owned parameter collection"), CollectionAsset))
        {
            Cleanup();
            return false;
        }
    }

    auto EmptyChannel = Base(TEXT("data_channel"), TEXT("_Empty"));
    Refuse(EmptyChannel, TEXT("TEMPLATE_REQUIRED"), Root + TEXT("_Empty"));

    auto UnknownType = Base(TEXT("data_channel"), TEXT("_UnknownType"));
    UnknownType->SetObjectField(TEXT("channel_config"), Config({ MakeShared<FJsonValueObject>(Variable(TEXT("Width"), TEXT("matrix"))) }));
    Refuse(UnknownType, TEXT("INVALID_ARGUMENT"), Root + TEXT("_UnknownType"));

    auto Duplicate = Base(TEXT("data_channel"), TEXT("_Duplicate"));
    Duplicate->SetObjectField(TEXT("channel_config"), Config({
        MakeShared<FJsonValueObject>(Variable(TEXT("Width"), TEXT("float"))),
        MakeShared<FJsonValueObject>(Variable(TEXT("width"), TEXT("int"))) }));
    Refuse(Duplicate, TEXT("INVALID_ARGUMENT"), Root + TEXT("_Duplicate"));

    auto NoneName = Base(TEXT("data_channel"), TEXT("_None"));
    NoneName->SetObjectField(TEXT("channel_config"), Config({ MakeShared<FJsonValueObject>(Variable(TEXT("None"), TEXT("float"))) }));
    Refuse(NoneName, TEXT("INVALID_ARGUMENT"), Root + TEXT("_None"));

    auto NumberName = Base(TEXT("data_channel"), TEXT("_NumberName"));
    auto NumberEntry = MakeShared<FJsonObject>();
    NumberEntry->SetNumberField(TEXT("name"), 1);
    NumberEntry->SetStringField(TEXT("type"), TEXT("float"));
    NumberName->SetObjectField(TEXT("channel_config"), Config({ MakeShared<FJsonValueObject>(NumberEntry) }));
    Refuse(NumberName, TEXT("INVALID_ARGUMENT"), Root + TEXT("_NumberName"));

    auto NumberType = Base(TEXT("data_channel"), TEXT("_NumberType"));
    auto TypeEntry = MakeShared<FJsonObject>();
    TypeEntry->SetStringField(TEXT("name"), TEXT("Width"));
    TypeEntry->SetNumberField(TEXT("type"), 1);
    NumberType->SetObjectField(TEXT("channel_config"), Config({ MakeShared<FJsonValueObject>(TypeEntry) }));
    Refuse(NumberType, TEXT("INVALID_ARGUMENT"), Root + TEXT("_NumberType"));

    auto TextEntry = Base(TEXT("data_channel"), TEXT("_TextEntry"));
    auto TextConfig = MakeShared<FJsonObject>();
    TextConfig->SetStringField(TEXT("implementation"), TEXT("Global"));
    TextConfig->SetArrayField(TEXT("variables"), { MakeShared<FJsonValueString>(TEXT("float")) });
    TextEntry->SetObjectField(TEXT("channel_config"), TextConfig);
    Refuse(TextEntry, TEXT("INVALID_ARGUMENT"), Root + TEXT("_TextEntry"));

    auto Zero = Base(TEXT("data_channel"), TEXT("_Zero"));
    Zero->SetObjectField(TEXT("channel_config"), Config({}));
    Refuse(Zero, TEXT("INVALID_ARGUMENT"), Root + TEXT("_Zero"));

    TArray<TSharedPtr<FJsonValue>> TooMany;
    for (int32 Index = 0; Index < 17; ++Index) TooMany.Add(MakeShared<FJsonValueObject>(Variable(FString::Printf(TEXT("Var%d"), Index), TEXT("float"))));
    auto Seventeen = Base(TEXT("data_channel"), TEXT("_Seventeen"));
    Seventeen->SetObjectField(TEXT("channel_config"), Config(TooMany));
    Refuse(Seventeen, TEXT("INVALID_ARGUMENT"), Root + TEXT("_Seventeen"));

    auto Nested = Base(TEXT("data_channel"), TEXT("_Nested"));
    auto NestedEntry = Variable(TEXT("Width"), TEXT("float"));
    NestedEntry->SetBoolField(TEXT("extra"), true);
    Nested->SetObjectField(TEXT("channel_config"), Config({ MakeShared<FJsonValueObject>(NestedEntry) }));
    Refuse(Nested, TEXT("INVALID_ARGUMENT"), Root + TEXT("_Nested"));

    auto Both = Base(TEXT("data_channel"), TEXT("_Both"));
    Both->SetStringField(TEXT("template_path"), TEXT(""));
    Both->SetObjectField(TEXT("channel_config"), Six());
    Refuse(Both, TEXT("INVALID_ARGUMENT"), Root + TEXT("_Both"));

    auto OtherConfig = Base(TEXT("parameter_collection"), TEXT("_OtherConfig"));
    OtherConfig->SetObjectField(TEXT("channel_config"), Six());
    Refuse(OtherConfig, TEXT("INVALID_ARGUMENT"), Root + TEXT("_OtherConfig"));

    auto UnknownField = Base(TEXT("data_channel"), TEXT("_UnknownField"));
    UnknownField->SetObjectField(TEXT("channel_config"), Six());
    UnknownField->SetBoolField(TEXT("extra_field"), true);
    Refuse(UnknownField, TEXT("INVALID_ARGUMENT"), Root + TEXT("_UnknownField"));

    auto ConfigString = Base(TEXT("data_channel"), TEXT("_ConfigString"));
    ConfigString->SetStringField(TEXT("channel_config"), TEXT("Global"));
    Refuse(ConfigString, TEXT("INVALID_ARGUMENT"), Root + TEXT("_ConfigString"));

    auto UnknownImplementation = Base(TEXT("data_channel"), TEXT("_UnknownImplementation"));
    auto Island = MakeShared<FJsonObject>();
    Island->SetStringField(TEXT("implementation"), TEXT("Island"));
    Island->SetArrayField(TEXT("variables"), { MakeShared<FJsonValueObject>(Variable(TEXT("Width"), TEXT("float"))) });
    UnknownImplementation->SetObjectField(TEXT("channel_config"), Island);
    Refuse(UnknownImplementation, TEXT("INVALID_ARGUMENT"), Root + TEXT("_UnknownImplementation"));

    auto SpacedName = Base(TEXT("data_channel"), TEXT("_SpacedName"));
    SpacedName->SetObjectField(TEXT("channel_config"), Config({ MakeShared<FJsonValueObject>(Variable(TEXT("Bad Name"), TEXT("float"))) }));
    Refuse(SpacedName, TEXT("INVALID_ARGUMENT"), Root + TEXT("_SpacedName"));

    Cleanup();
    return true;
}
#endif
