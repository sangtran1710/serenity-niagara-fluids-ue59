#if WITH_DEV_AUTOMATION_TESTS

#include "AssetRegistry/AssetRegistryModule.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionStaticSwitchParameter.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/AutomationTest.h"
#include "StaticParameterSet.h"
#include "VFXForgeMaterialInstanceOperations.h"

namespace
{
void DiscardScratchAsset(UObject* Asset)
{
	if (!Asset) return;
	UPackage* Package = Asset->GetOutermost();
	FAssetRegistryModule::AssetDeleted(Asset);
	Asset->ClearFlags(RF_Public | RF_Standalone);
	Asset->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
	Asset->MarkAsGarbage();
	if (Package) Package->SetDirtyFlag(false);
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialInstanceStaticSwitchTest,
	"VFXForge.MaterialInstance.StaticSwitchParameters",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialInstanceStaticSwitchTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const FString Suffix = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString MaterialName = TEXT("M_StaticSwitch_") + Suffix;
	const FString MaterialPackageName = TEXT("/Game/_VFXForge_QA_Scratch/") + MaterialName;
	const FString InstanceName = TEXT("MI_StaticSwitch_") + Suffix;
	const FString InstancePackageName = TEXT("/Game/_VFXForge_QA_Scratch/") + InstanceName;
	const FString InstancePath = FString::Printf(TEXT("%s.%s"), *InstancePackageName, *InstanceName);

	UPackage* MaterialPackage = CreatePackage(*MaterialPackageName);
	UMaterial* Material = NewObject<UMaterial>(MaterialPackage, *MaterialName, RF_Public | RF_Standalone | RF_Transactional);
	UMaterialExpressionStaticSwitchParameter* Fade = Cast<UMaterialExpressionStaticSwitchParameter>(
		UMaterialEditingLibrary::CreateMaterialExpression(Material, UMaterialExpressionStaticSwitchParameter::StaticClass()));
	TestNotNull(TEXT("Scratch Fade static switch exists"), Fade);
	if (!Material || !Fade)
	{
		DiscardScratchAsset(Material);
		return false;
	}
	Fade->ParameterName = TEXT("Fade");
	Fade->DefaultValue = false;
	Fade->ExpressionGUID = FGuid::NewGuid();
	Material->PostEditChange();
	FAssetRegistryModule::AssetCreated(Material);

	UPackage* InstancePackage = CreatePackage(*InstancePackageName);
	UMaterialInstanceConstant* Instance = NewObject<UMaterialInstanceConstant>(
		InstancePackage, *InstanceName, RF_Public | RF_Standalone | RF_Transactional);
	Instance->SetParentEditorOnly(Material);
	Instance->PostEditChange();
	FAssetRegistryModule::AssetCreated(Instance);

	TSharedRef<FJsonObject> SwitchItem = MakeShared<FJsonObject>();
	SwitchItem->SetStringField(TEXT("name"), TEXT("Fade"));
	SwitchItem->SetBoolField(TEXT("value"), true);
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), InstancePath);
	Input->SetArrayField(TEXT("static_switch_parameters"), { MakeShared<FJsonValueObject>(SwitchItem) });
	Input->SetBoolField(TEXT("save_asset"), false);

	TSharedPtr<FJsonObject> Result;
	const bool bSet = FVFXForgeMaterialInstanceOperations::SetParameters(Input, Result);
	TestTrue(TEXT("Static switch batch succeeds"), bSet);
	TestTrue(TEXT("Static switch result exists"), Result.IsValid());
	if (Result.IsValid())
	{
		TestEqual(TEXT("One static switch changed"), Result->GetNumberField(TEXT("static_switch_changed_count")), 1.0);
		TestTrue(TEXT("Static permutation updated"), Result->GetBoolField(TEXT("static_permutation_updated")));
	}

	const FStaticParameterSet StaticParameters = Instance->GetStaticParameters();
	const FStaticSwitchParameter* FadeOverride = StaticParameters.StaticSwitchParameters.FindByPredicate(
		[](const FStaticSwitchParameter& Value) { return Value.ParameterInfo.Name == TEXT("Fade"); });
	TestNotNull(TEXT("Fade override persisted"), FadeOverride);
	if (FadeOverride)
	{
		TestTrue(TEXT("Fade value is true"), FadeOverride->Value);
		TestTrue(TEXT("Fade is an override"), FadeOverride->bOverride);
	}

	TSharedPtr<FJsonObject> InspectResult;
	TestTrue(TEXT("MIC inspect succeeds"), FVFXForgeMaterialInstanceOperations::Inspect(InstancePath, InspectResult));
	const TArray<TSharedPtr<FJsonValue>>* InspectedSwitches = nullptr;
	TestTrue(TEXT("Inspect returns static switch overrides"),
		InspectResult.IsValid() && InspectResult->TryGetArrayField(TEXT("static_switch_overrides"), InspectedSwitches) && InspectedSwitches);
	TestTrue(TEXT("Inspect reports Fade"), InspectedSwitches && InspectedSwitches->ContainsByPredicate([](const TSharedPtr<FJsonValue>& Value)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		return Value.IsValid()
			&& Value->TryGetObject(Object)
			&& Object
			&& Object->IsValid()
			&& (*Object)->GetStringField(TEXT("name")) == TEXT("Fade")
			&& (*Object)->GetBoolField(TEXT("value"));
	}));

	DiscardScratchAsset(Instance);
	DiscardScratchAsset(Material);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
