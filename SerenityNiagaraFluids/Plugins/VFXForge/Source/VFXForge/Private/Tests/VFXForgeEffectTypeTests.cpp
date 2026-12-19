#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/PackageName.h"
#include "HAL/FileManager.h"
#include "NiagaraEffectType.h"
#include "UObject/Package.h"
#include "VFXForgeEffectTypeTools.h"
#include "VFXForgeToolRegistry.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeEffectTypeTest, "VFXForge.EffectType.CreateInspectUpdateSafety",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeEffectTypeTest::RunTest(const FString& Parameters)
{
	FVFXForgeToolRegistry Registry;
	VFXForgeEffectTypeTools::Register(Registry);
	const FString PackagePath = TEXT("/Game/VFXForgeTests/NET_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString Path = PackagePath + TEXT(".") + FPackageName::GetLongPackageAssetName(PackagePath);
	TSharedPtr<FJsonObject> Input = MakeShared<FJsonObject>(), Settings = MakeShared<FJsonObject>(), Out;
	Input->SetStringField(TEXT("asset_path"), Path);
	Input->SetBoolField(TEXT("save_asset"), false);
	Settings->SetStringField(TEXT("update_frequency"), TEXT("High"));
	Settings->SetStringField(TEXT("significance_handler"), TEXT("distance"));
	Input->SetObjectField(TEXT("settings"), Settings);
	TestTrue(TEXT("Create in-memory policy"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("create_niagara_effect_type"), Input, Out));
	UNiagaraEffectType* Asset = FindObject<UNiagaraEffectType>(nullptr, *Path);
	if (!TestNotNull(TEXT("Created asset exists"), Asset)) return false;
	TestFalse(TEXT("Create cannot overwrite"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("create_niagara_effect_type"), Input, Out));
	Asset->SystemScalabilitySettings.Settings.AddDefaulted();
	Asset->SystemScalabilitySettings.Settings[0].VisibilityCulling.MaxTimeWithoutRender = 7.0f;
	TSharedPtr<FJsonObject> Patch = MakeShared<FJsonObject>(), Values = MakeShared<FJsonObject>();
	Patch->SetNumberField(TEXT("index"), 0);
	Values->SetBoolField(TEXT("bCullByDistance"), true);
	Values->SetNumberField(TEXT("MaxDistance"), 1234);
	Patch->SetObjectField(TEXT("values"), Values);
	Settings->SetArrayField(TEXT("system_patches"), { MakeShared<FJsonValueObject>(Patch) });
	TestTrue(TEXT("Valid indexed patch"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("update_niagara_effect_type"), Input, Out));
	TestEqual(TEXT("Distance changed"), Asset->SystemScalabilitySettings.Settings[0].MaxDistance, 1234.0f);
	TestEqual(TEXT("Advanced visibility preserved"), Asset->SystemScalabilitySettings.Settings[0].VisibilityCulling.MaxTimeWithoutRender, 7.0f);
	Settings->SetStringField(TEXT("update_frequency"), TEXT("Low"));
	Values->SetNumberField(TEXT("MaxDistance"), -1);
	TestFalse(TEXT("Negative values rejected atomically"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("update_niagara_effect_type"), Input, Out));
	TestTrue(TEXT("Rejected update preserved enum"), Asset->UpdateFrequency == ENiagaraScalabilityUpdateFrequency::High);
	TestEqual(TEXT("Rejected update preserved distance"), Asset->SystemScalabilitySettings.Settings[0].MaxDistance, 1234.0f);
	Values->SetNumberField(TEXT("MaxDistance"), 2000);
	Values->SetNumberField(TEXT("MaxInstances"), 1.5);
	TestFalse(TEXT("Fractional counts rejected"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("update_niagara_effect_type"), Input, Out));
	Values->RemoveField(TEXT("MaxInstances"));
	Values->SetBoolField(TEXT("UnknownField"), true);
	TestFalse(TEXT("Unknown fields rejected"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("update_niagara_effect_type"), Input, Out));
	Values->RemoveField(TEXT("UnknownField"));
	Patch->SetNumberField(TEXT("index"), 3);
	TestFalse(TEXT("Missing patch index rejected"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("update_niagara_effect_type"), Input, Out));
	Input->SetStringField(TEXT("asset_path"), TEXT("/Engine/NET_Forbidden"));
	TestFalse(TEXT("Engine writes rejected"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("create_niagara_effect_type"), Input, Out));
	Input->SetStringField(TEXT("asset_path"), Path);
	Input->RemoveField(TEXT("settings"));
	Input->RemoveField(TEXT("save_asset"));
	const bool bDirty = Asset->GetOutermost()->IsDirty();
	TestTrue(TEXT("Read policy"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("inspect_niagara_effect_type"), Input, Out));
	TestEqual(TEXT("Read leaves dirty flag untouched"), Asset->GetOutermost()->IsDirty(), bDirty);
	TestTrue(TEXT("Read includes system settings"), Out->HasField(TEXT("system_scalability")));
	const FString ClonePackage = PackagePath + TEXT("_Clone");
	Input->SetStringField(TEXT("asset_path"), ClonePackage);
	Input->SetStringField(TEXT("template_path"), Path);
	Input->SetBoolField(TEXT("save_asset"), true);
	Settings = MakeShared<FJsonObject>();
	Settings->SetStringField(TEXT("update_frequency"), TEXT("Medium"));
	Input->SetObjectField(TEXT("settings"), Settings);
	TestTrue(TEXT("Create from template and save"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("create_niagara_effect_type"), Input, Out));
	UNiagaraEffectType* Clone = LoadObject<UNiagaraEffectType>(nullptr, *(ClonePackage + TEXT(".") + FPackageName::GetLongPackageAssetName(ClonePackage)));
	if (TestNotNull(TEXT("Clone exists"), Clone))
	{
		TestTrue(TEXT("Handler duplicated into clone"), Clone->SignificanceHandler && Clone->SignificanceHandler != Asset->SignificanceHandler
			&& Clone->SignificanceHandler->GetOuter() == Clone);
		TestEqual(TEXT("Template advanced values retained"), Clone->SystemScalabilitySettings.Settings[0].VisibilityCulling.MaxTimeWithoutRender, 7.0f);
		TestFalse(TEXT("Saved clone is clean"), Clone->GetOutermost()->IsDirty());
		const FString Filename = FPackageName::LongPackageNameToFilename(ClonePackage, FPackageName::GetAssetPackageExtension());
		TestTrue(TEXT("Saved file exists"), IFileManager::Get().FileExists(*Filename));
		TestTrue(TEXT("Remove test-owned saved fixture"), IFileManager::Get().Delete(*Filename));
		FAssetRegistryModule::AssetDeleted(Clone);
		Clone->ClearFlags(RF_Public | RF_Standalone);
		Clone->MarkAsGarbage();
	}
	Input->RemoveField(TEXT("template_path"));
	Input->RemoveField(TEXT("settings"));
	Input->RemoveField(TEXT("save_asset"));
	Input->SetStringField(TEXT("asset_path"), Path);
	bool bGateCalled = false;
	FVFXForgeKnowledgeGateValidator Gate;
	Gate.BindLambda([&bGateCalled](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>& Result)
	{
		bGateCalled = true;
		Result = MakeShared<FJsonObject>();
		Result->SetBoolField(TEXT("success"), false);
		return false;
	});
	Registry.SetKnowledgeGateValidator(Gate);
	TestTrue(TEXT("Inspect bypasses mutation gate"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("inspect_niagara_effect_type"), Input, Out));
	TestFalse(TEXT("Read never called gate"), bGateCalled);
	TestFalse(TEXT("Update obeys gate"), Registry.ExecuteTool(TEXT("Niagara"), TEXT("update_niagara_effect_type"), Input, Out));
	TestTrue(TEXT("Mutation gate invoked"), bGateCalled);
	FAssetRegistryModule::AssetDeleted(Asset);
	Asset->ClearFlags(RF_Public | RF_Standalone);
	Asset->GetOutermost()->SetDirtyFlag(false);
	Asset->MarkAsGarbage();
	return true;
}
#endif
