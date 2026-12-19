#if WITH_DEV_AUTOMATION_TESTS
#include "AssetRegistry/AssetRegistryModule.h"
#include "Camera/CameraShakeBase.h"
#include "Engine/Blueprint.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "UObject/Package.h"
#include "VFXForgeCameraShakeTools.h"
#include "VFXForgeToolRegistry.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeCameraShakeTest, "VFXForge.CameraShake.CreateInspectUpdateSafety",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeCameraShakeTest::RunTest(const FString& Parameters)
{
	FVFXForgeToolRegistry Registry;
	const bool bPersistence = FParse::Param(FCommandLine::Get(), TEXT("VFXForgeCameraShakePersistence"));
	VFXForgeCameraShakeTools::Register(Registry);
	for (const FString Kind : { FString(TEXT("perlin")), FString(TEXT("wave")) })
	{
		const FString PackageName = TEXT("/Game/VFXForgeTests/CS_Persist_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		const FString Path = PackageName + TEXT(".") + FPackageName::GetLongPackageAssetName(PackageName);
		TSharedPtr<FJsonObject> Input = MakeShared<FJsonObject>(), Settings = MakeShared<FJsonObject>(), Pattern = MakeShared<FJsonObject>(), Out;
		Input->SetStringField(TEXT("asset_path"), Path);
		Input->SetStringField(TEXT("pattern_type"), Kind);
		Input->SetBoolField(TEXT("save_asset"), false);
		Settings->SetBoolField(TEXT("single_instance"), true);
		Pattern->SetNumberField(TEXT("Duration"), 0.25);
		Pattern->SetNumberField(TEXT("LocationAmplitudeMultiplier"), 5);
		TSharedPtr<FJsonObject> Axis = MakeShared<FJsonObject>();
		Axis->SetNumberField(TEXT("Amplitude"), 2.5);
		Axis->SetNumberField(TEXT("Frequency"), 8);
		if (Kind == TEXT("wave")) Axis->SetStringField(TEXT("InitialOffsetType"), TEXT("Zero"));
		Pattern->SetObjectField(TEXT("X"), Axis);
		Settings->SetObjectField(TEXT("pattern_settings"), Pattern);
		Input->SetObjectField(TEXT("settings"), Settings);
		if (!TestTrue(*FString::Printf(TEXT("Create %s"), *Kind), Registry.ExecuteTool(TEXT("Blueprint"), TEXT("create_camera_shake_blueprint"), Input, Out)))
		{
			if (Out) AddError(Out->GetStringField(TEXT("error_message")));
			continue;
		}
		UBlueprint* Blueprint = FindObject<UBlueprint>(nullptr, *Path);
		if (!TestNotNull(TEXT("Blueprint exists"), Blueprint)) continue;
		TestTrue(TEXT("Compiled"), Blueprint->Status == BS_UpToDate || Blueprint->Status == BS_UpToDateWithWarnings);
		TestEqual(TEXT("Compile retains duration"), Out->GetObjectField(TEXT("pattern_settings"))->GetNumberField(TEXT("Duration")), 0.25);
		TestTrue(TEXT("New Blueprint supports update"), Out->GetBoolField(TEXT("supported_for_update")));
		TestFalse(TEXT("Create refuses overwrite"), Registry.ExecuteTool(TEXT("Blueprint"), TEXT("create_camera_shake_blueprint"), Input, Out));
		Input->RemoveField(TEXT("pattern_type"));
		Pattern->Values.Reset();
		Pattern->SetNumberField(TEXT("BlendOutTime"), 0.75);
		Input->SetBoolField(TEXT("save_asset"), bPersistence);
		TestTrue(TEXT("Partial update"), Registry.ExecuteTool(TEXT("Blueprint"), TEXT("update_camera_shake_blueprint"), Input, Out));
		if (Out->GetBoolField(TEXT("success")))
		{
			TestEqual(TEXT("Omitted duration retained"), Out->GetObjectField(TEXT("pattern_settings"))->GetNumberField(TEXT("Duration")), 0.25);
			TestEqual(TEXT("Blend changed"), Out->GetObjectField(TEXT("pattern_settings"))->GetNumberField(TEXT("BlendOutTime")), 0.75);
			TestEqual(TEXT("Omitted axis retained"), Out->GetObjectField(TEXT("pattern_settings"))->GetObjectField(TEXT("X"))->GetNumberField(TEXT("Amplitude")), 2.5);
			if (bPersistence)
			{
				TestTrue(TEXT("Save succeeded"), Out->GetBoolField(TEXT("saved")));
				TestFalse(TEXT("Saved package clean"), Blueprint->GetOutermost()->IsDirty());
				AddInfo(TEXT("Cold reload fixture: ") + Path);
			}
		}
		Pattern->SetNumberField(TEXT("Duration"), -1);
		Settings->SetBoolField(TEXT("single_instance"), false);
		TestFalse(TEXT("Negative duration rejected"), Registry.ExecuteTool(TEXT("Blueprint"), TEXT("update_camera_shake_blueprint"), Input, Out));
		TestTrue(TEXT("Invalid edit atomic"), CastChecked<UCameraShakeBase>(Blueprint->GeneratedClass->GetDefaultObject())->bSingleInstance);
		Pattern->RemoveField(TEXT("Duration"));
		Pattern->SetNumberField(TEXT("Unknown"), 1);
		TestFalse(TEXT("Unknown field rejected"), Registry.ExecuteTool(TEXT("Blueprint"), TEXT("update_camera_shake_blueprint"), Input, Out));
		Input->RemoveField(TEXT("settings")); Input->RemoveField(TEXT("save_asset"));
		Blueprint->GetOutermost()->SetDirtyFlag(false);
		bool bGateCalled = false;
		FVFXForgeKnowledgeGateValidator Gate;
		Gate.BindLambda([&bGateCalled](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>& Result)
		{ bGateCalled = true; Result = MakeShared<FJsonObject>(); return false; });
		Registry.SetKnowledgeGateValidator(Gate);
		TestTrue(TEXT("Inspection is read-only ungated"), Registry.ExecuteTool(TEXT("Blueprint"), TEXT("inspect_camera_shake_blueprint"), Input, Out));
		TestFalse(TEXT("Inspection leaves clean package"), Blueprint->GetOutermost()->IsDirty());
		TestFalse(TEXT("Read never calls gate"), bGateCalled);
		Registry.ExecuteTool(TEXT("Blueprint"), TEXT("update_camera_shake_blueprint"), Input, Out);
		TestTrue(TEXT("Update uses gate"), bGateCalled);
		Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator());
		// Saved fixtures remain for a separate-process reload test; that runner removes only its fixtures.
		if (!bPersistence)
		{
			FAssetRegistryModule::AssetDeleted(Blueprint);
			Blueprint->ClearFlags(RF_Public | RF_Standalone);
			Blueprint->MarkAsGarbage();
		}
	}
	return true;
}
#endif
