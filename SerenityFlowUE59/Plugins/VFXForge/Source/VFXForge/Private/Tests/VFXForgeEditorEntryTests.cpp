#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "VFXForgeReviewLabLauncher.h"
#include "VFXForgeMcpSettings.h"
#include "VFXForgeSubsystem.h"
#include "Editor.h"
#include "ToolMenus.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SWindow.h"
#include "Widgets/SBoxPanel.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeDisplayMenuTest, "VFXForge.Editor.ForgeMenu", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeDisplayMenuTest::RunTest(const FString&)
{
	auto* Menus = UToolMenus::Get();
	auto* Tools = Menus->FindMenu(TEXT("LevelEditor.MainMenu.Tools"));
	auto* Dropdown = Menus->FindMenu(TEXT("VFXForge.ToolbarMenu"));
	auto* Toolbar = Menus->FindMenu(TEXT("LevelEditor.LevelEditorToolBar.PlayToolBar"));
	if (!TestNotNull(TEXT("Tools menu"), Tools) || !TestNotNull(TEXT("Dropdown"), Dropdown) || !TestNotNull(TEXT("Toolbar"), Toolbar)) return false;
	auto* Original = Tools->FindSection(TEXT("VFXForge"));
	auto* Actions = Dropdown->FindSection(TEXT("VFXForge"));
	auto* ToolActions = Dropdown->FindSection(TEXT("VFXForgeTools"));
	auto* ToolbarSection = Toolbar->FindSection(TEXT("VFXForge"));
	if (!TestNotNull(TEXT("Original section"), Original) || !TestNotNull(TEXT("Dropdown section"), Actions) || !TestNotNull(TEXT("Toolbar section"), ToolbarSection)) return false;
	if (!TestNotNull(TEXT("Separate tools section"), ToolActions)) return false;
	for (FName Name : {FName(TEXT("VFXForgeConnect")), FName(TEXT("VFXForgeFrameReview")), FName(TEXT("VFXForgeNavigator")), FName(TEXT("VFXForgeNiagaraNavigator"))})
	{
		TestNotNull(TEXT("Original action remains reachable"), Original->FindEntry(Name));
		const bool IsConnection = Name == TEXT("VFXForgeConnect") || Name == TEXT("VFXForgeFrameReview");
		TestNotNull(TEXT("Dropdown copies same action into correct group"), (IsConnection ? Actions : ToolActions)->FindEntry(Name));
	}
	auto* Button = ToolbarSection->FindEntry(TEXT("VFXForgeToolbar"));
	if (!TestNotNull(TEXT("One Forge toolbar entry"), Button)) return false;
	TestEqual(TEXT("Toolbar display name"), Button->Label.Get().ToString(), FString(TEXT("Forge")));
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 5
	TestFalse(TEXT("Button is not clipped into overflow"), Button->ToolBarData.ResizeParams.AllowClipping.Get(true));
#endif
	auto* Connect = Actions->FindEntry(TEXT("VFXForgeConnect"));
	TestEqual(TEXT("Dropdown short label"), Connect->Label.Get().ToString(), FString(TEXT("Connect")));
	TestFalse(TEXT("Connect uses only its on/off checkbox, no extra icon"), Connect->Icon.Get().IsSet());
	TestEqual(TEXT("Tools retains contextual label"), Original->FindEntry(TEXT("VFXForgeConnect"))->Label.Get().ToString(), FString(TEXT("Forge: Connect")));
	TestTrue(TEXT("VFX Review has an icon"), Actions->FindEntry(TEXT("VFXForgeFrameReview"))->Icon.Get().IsSet());
	TestNull(TEXT("Review Lab removed from toolbar dropdown"), Actions->FindEntry(TEXT("VFXForgeOpenReviewLab")));
	TestNull(TEXT("Review Lab removed from Tools menu"), Original->FindEntry(TEXT("VFXForgeOpenReviewLab")));
	auto* Subsystem = GEditor->GetEditorSubsystem<UVFXForgeSubsystem>();
	const bool Before = Subsystem->IsMcpServerRunning();
	Connect->TryExecuteToolUIAction(FToolMenuContext());
	TestEqual(TEXT("Connect toggles same subsystem"), Subsystem->IsMcpServerRunning(), !Before);
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 5
	TestEqual(TEXT("Checkmark reflects subsystem"), Connect->GetCheckState(FToolMenuContext()) == ECheckBoxState::Checked, !Before);
#else
	TestEqual(TEXT("Connect retains checked-toggle presentation"), Connect->UserInterfaceActionType, EUserInterfaceActionType::ToggleButton);
#endif
	Connect->TryExecuteToolUIAction(FToolMenuContext());
	TestEqual(TEXT("Connection restored"), Subsystem->IsMcpServerRunning(), Before);
	TestEqual(TEXT("Technical settings class retained"), UVFXForgeMcpSettings::StaticClass()->GetPathName(), FString(TEXT("/Script/VFXForge.VFXForgeMcpSettings")));
	TestEqual(TEXT("Review Lab default port"), GetDefault<UVFXForgeMcpSettings>()->ReviewLabPort, 4318);
	FString Directory, Error;
	TestTrue(TEXT("Default workspace resolves"), VFXForgeReviewLab::ResolveWorkspace(4318, TEXT("Saved/ReviewLab"), Directory, Error));
	TestFalse(TEXT("4319 is reserved"), VFXForgeReviewLab::ResolveWorkspace(4319, TEXT("Saved/ReviewLab"), Directory, Error));
	TestTrue(TEXT("Correct config accepted"), VFXForgeReviewLab::ValidateConfig(TEXT("{\"token\":\"test\",\"dataRoot\":\"") + Directory + TEXT("\"}"), Directory, Error));
	TestFalse(TEXT("Different workspace refused"), VFXForgeReviewLab::ValidateConfig(TEXT("{\"token\":\"test\",\"dataRoot\":\"C:/OtherWorkspace\"}"), Directory, Error));
	TestFalse(TEXT("Unrelated HTTP service refused"), VFXForgeReviewLab::ValidateConfig(TEXT("{}"), Directory, Error));

	// Render real registered widgets in an isolated native Slate host, not an effect capture.
	if (FSlateApplication::IsInitialized())
	{
		const FString Folder = FPaths::ProjectSavedDir() / TEXT("ForgeToolbarEvidence");
		IFileManager::Get().MakeDirectory(*Folder, true);
		for (int32 Width : {1000, 480})
		{
			for (bool Running : {false, true})
			{
				if (Subsystem->IsMcpServerRunning() != Running) Connect->TryExecuteToolUIAction(FToolMenuContext());
			auto Window = SNew(SWindow).Title(FText::FromString(TEXT("Forge toolbar verification"))).ClientSize(FVector2D(Width, 380)).SupportsMaximize(false).SupportsMinimize(false)
				[SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight()[Menus->GenerateWidget(TEXT("LevelEditor.LevelEditorToolBar.PlayToolBar"), FToolMenuContext())]
				+SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)[Menus->GenerateWidget(TEXT("VFXForge.ToolbarMenu"), FToolMenuContext())]];
			FSlateApplication::Get().AddWindow(Window, true);
			Window->SlatePrepass();
			FSlateApplication::Get().Tick();
			TArray<FColor> Pixels; FIntVector Size;
			const bool Captured = FSlateApplication::Get().TakeScreenshot(Window, Pixels, Size);
			TestTrue(TEXT("Registered toolbar/dropdown screenshot"), Captured);
			if (Captured)
			{
				TArray64<uint8> Png;
				FImageUtils::PNGCompressImageArray(Size.X, Size.Y, Pixels, Png);
				TestTrue(TEXT("Screenshot saved"), FFileHelper::SaveArrayToFile(Png, *(Folder / FString::Printf(TEXT("toolbar-%d-%s.png"), Width, Running ? TEXT("running") : TEXT("stopped")))));
			}
			FSlateApplication::Get().RequestDestroyWindow(Window);
			}
		}
		if (Subsystem->IsMcpServerRunning() != Before) Connect->TryExecuteToolUIAction(FToolMenuContext());
		TestEqual(TEXT("Connection restored after status screenshots"), Subsystem->IsMcpServerRunning(), Before);
	}
	return true;
}

class FWaitForgeReviewLab : public IAutomationLatentCommand
{
public:
	FAutomationTestBase* Test;
	double Deadline = FPlatformTime::Seconds() + 35.0;
	bool Warm = false;
	explicit FWaitForgeReviewLab(FAutomationTestBase* InTest) : Test(InTest) {}
	bool Update() override
	{
		auto Result = VFXForgeReviewLab::GetTestResult();
		if (!Result.Finished)
		{
			if (FPlatformTime::Seconds() < Deadline) return false;
			Test->AddError(TEXT("Review Lab launcher exceeded test deadline.")); return true;
		}
		Test->TestTrue(TEXT("Review Lab readiness"), Result.Error.IsEmpty());
		Test->TestTrue(TEXT("System browser opened"), Result.OpenedBrowser);
		if (!Result.Error.IsEmpty()) { Test->AddError(Result.Error); return true; }
		Test->TestEqual(TEXT("Cold starts server; warm reuses it"), Result.StartedServer, !Warm);
		if (!Warm)
		{
			Warm = true; Deadline = FPlatformTime::Seconds() + 35.0;
			VFXForgeReviewLab::Open();
			return false;
		}
		return true;
	}
};
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeReviewLabColdWarmTest, "VFXForge.Editor.ReviewLabColdWarm", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeReviewLabColdWarmTest::RunTest(const FString&)
{
	VFXForgeReviewLab::Open();
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForgeReviewLab(this));
	return true;
}
#endif

