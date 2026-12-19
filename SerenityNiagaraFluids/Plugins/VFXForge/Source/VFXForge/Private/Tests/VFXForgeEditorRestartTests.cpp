#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "VFXForgeEditorRestart.h"
#include "VFXForgeReviewSweep.h"
#include "ToolMenus.h"
#include "Editor.h"
#include "Engine/World.h"
#include "Misc/Paths.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Misc/ScopeExit.h"
#include "UnrealEdMisc.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeRestartTest, "VFXForge.Editor.Restart.NativeRequest", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeRestartTest::RunTest(const FString&)
{
	auto* Menu=UToolMenus::Get()->FindMenu(TEXT("VFXForge.ToolbarMenu"));
	auto* Tools=Menu?Menu->FindSection(TEXT("VFXForgeTools")):nullptr;
	if(!TestNotNull(TEXT("Forge tools section"),Tools))return false;
	auto* Entry=Tools->FindEntry(TEXT("VFXForgeRestartEditor"));
	if(!TestNotNull(TEXT("Native restart entry registered"),Entry))return false;
	TestEqual(TEXT("Artist-facing label"),Entry->Label.Get().ToString(),FString(TEXT("Restart Editor...")));
	TestTrue(TEXT("Explains save and discard choices"),Entry->ToolTip.Get().ToString().Contains(TEXT("Don't Save")));
	TestTrue(TEXT("Native restart is available in the isolated editor"),VFXForgeEditorRestart::CanRestart());
	TStrongObjectPtr<UPackage> Dirty(CreatePackage(TEXT("/Game/VFXForge/Tests/RestartUnsavedFixture")));
	Dirty->SetDirtyFlag(true);const bool WorldDirty=GEditor->GetEditorWorldContext().World()->GetOutermost()->IsDirty();
	FString Launch;int32 Requests=0;
	VFXForgeEditorRestart::SetRequestObserverForTests([&](const FString& Args){Launch=Args;++Requests;});
	ON_SCOPE_EXIT { VFXForgeEditorRestart::SetRequestObserverForTests({}); Dirty->SetDirtyFlag(false); };
	VFXForgeEditorRestart::Request();
	TestEqual(TEXT("Exactly one native restart handoff"),Requests,1);
	TestTrue(TEXT("Unsaved package flags are preserved for native dialog"),Dirty->IsDirty());
	TestEqual(TEXT("World dirty state not changed"),GEditor->GetEditorWorldContext().World()->GetOutermost()->IsDirty(),WorldDirty);
	TestFalse(TEXT("No automation run replayed"),Launch.Contains(TEXT("ExecCmds"))||Launch.Contains(TEXT("unattended"))||Launch.Contains(TEXT("ExecutePython")));
	VFXForgeReviewSweep::SetRunning(true);
	TestFalse(TEXT("Restart disabled during capture sweep"),VFXForgeEditorRestart::CanRestart());
	VFXForgeEditorRestart::Request();TestEqual(TEXT("Busy request never reaches restart"),Requests,1);
	VFXForgeReviewSweep::SetRunning(false);
	TestEqual(TEXT("Untitled map uses default startup"),VFXForgeEditorRestart::BuildLaunchArguments(TEXT("/Temp/Untitled_0")),FString());
	TestEqual(TEXT("Missing map not placed on command line"),VFXForgeEditorRestart::BuildLaunchArguments(TEXT("/Game/DoesNotExist")),FString());
	TestEqual(TEXT("Command text cannot be a map argument"),VFXForgeEditorRestart::BuildLaunchArguments(TEXT("/Game/Map\" -ExecCmds=Exit")),FString());
	const FString Map=GEditor->GetEditorWorldContext().World()->GetOutermost()->GetName();
	const FString MapArgs=VFXForgeEditorRestart::BuildLaunchArguments(Map);
	TestEqual(TEXT("Current saved map is preserved without suppressing splash"),MapArgs,
		FPackageName::DoesPackageExist(Map)&&!Map.StartsWith(TEXT("/Temp/"))?FString::Printf(TEXT("\"%s\""),*Map):FString());
	TestFalse(TEXT("Relaunch keeps splash and visible startup"),Launch.Contains(TEXT("nosplash"))||Launch.Contains(TEXT("RenderOffscreen"))||MapArgs.Contains(TEXT("nosplash")));
	const FString PriorPending=FUnrealEdMisc::Get().GetPendingProjectName();
	FUnrealEdMisc::Get().SetPendingProjectName(TEXT("ForgeRestartAcceptedFixture"));
	VFXForgeEditorRestart::SetShutdownAcceptedForTests(true);
	TestFalse(TEXT("Accepted native shutdown stops cancellation monitor"),VFXForgeEditorRestart::ClearCancelledRequestForTests(TEXT("ForgeRestartAcceptedFixture")));
	TestEqual(TEXT("Native shutdown before exit flag preserves relaunch"),FUnrealEdMisc::Get().GetPendingProjectName(),FString(TEXT("ForgeRestartAcceptedFixture")));
	VFXForgeEditorRestart::SetShutdownAcceptedForTests(false);
	FUnrealEdMisc::Get().SetPendingProjectName(TEXT("ForgeRestartCancelledFixture"));
	TestFalse(TEXT("Cancelled native attempt ends monitor"),VFXForgeEditorRestart::ClearCancelledRequestForTests(TEXT("ForgeRestartCancelledFixture")));
	TestTrue(TEXT("Cancel cannot leak a restart into later normal exit"),FUnrealEdMisc::Get().GetPendingProjectName().IsEmpty());
	FUnrealEdMisc::Get().SetPendingProjectName(TEXT("OtherProjectSwitch"));
	VFXForgeEditorRestart::ClearCancelledRequestForTests(TEXT("ForgeRestartCancelledFixture"));
	TestEqual(TEXT("Other project requests not cleared"),FUnrealEdMisc::Get().GetPendingProjectName(),FString(TEXT("OtherProjectSwitch")));
	FUnrealEdMisc::Get().SetPendingProjectName(PriorPending);
	return true;
}
#endif
