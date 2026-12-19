#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "VFXForgeVFXAssetsToolset.h"
#include "VFXForgeToolRegistry.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSourceArtAutomationRegistryTest,"VFXForge.SourceArt.AutomationRegistry",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSourceArtAutomationRegistryTest::RunTest(const FString&)
{
 FVFXForgeToolRegistry Registry;FVFXForgeVFXAssetsToolset Toolset;Toolset.RegisterTools(Registry);
 auto Input=MakeShared<FJsonObject>();Input->SetStringField(TEXT("plan_token"),TEXT("invented-token"));Input->SetStringField(TEXT("analysis_id"),TEXT("owned-task"));TSharedPtr<FJsonObject> Out;
 TestFalse(TEXT("Apply requires bound gate"),Registry.ExecuteTool(TEXT("VFXAssets"),TEXT("apply_source_art_import"),Input,Out));
 TestEqual(TEXT("Unbound gate explicit"),Out->GetStringField(TEXT("error_code")),FString(TEXT("EDIT_GATE_UNAVAILABLE")));
 Input->SetStringField(TEXT("target_path"),TEXT("/Game/Tests/T_Target.T_Target"));Input->SetStringField(TEXT("image_sha256"),TEXT("reviewed-image"));Input->SetStringField(TEXT("manifest_sha256"),TEXT("reviewed-manifest"));Input->SetBoolField(TEXT("acknowledge_render_warnings"),true);
 TestFalse(TEXT("Approve requires bound gate"),Registry.ExecuteTool(TEXT("VFXAssets"),TEXT("approve_source_art_import"),Input,Out));TestEqual(TEXT("Approve unbound reason"),Out->GetStringField(TEXT("error_code")),FString(TEXT("EDIT_GATE_UNAVAILABLE")));
 bool Called=false;FVFXForgeKnowledgeGateValidator Gate;Gate.BindLambda([&](const FString&,const FString&,const FString&,TSharedPtr<FJsonObject>& Result){Called=true;Result=MakeShared<FJsonObject>();Result->SetStringField(TEXT("error_code"),TEXT("TEST_GATE_REFUSAL"));return false;});Registry.SetKnowledgeGateValidator(Gate);
 TestFalse(TEXT("Approve respects Knowledge rejection"),Registry.ExecuteTool(TEXT("VFXAssets"),TEXT("approve_source_art_import"),Input,Out));TestTrue(TEXT("Approval gate invoked"),Called);TestEqual(TEXT("Gate reason preserved"),Out->GetStringField(TEXT("error_code")),FString(TEXT("TEST_GATE_REFUSAL")));
 Input->RemoveField(TEXT("target_path"));Input->RemoveField(TEXT("image_sha256"));Input->RemoveField(TEXT("manifest_sha256"));Input->RemoveField(TEXT("acknowledge_render_warnings"));Called=false;
 TestFalse(TEXT("Apply respects Knowledge rejection"),Registry.ExecuteTool(TEXT("VFXAssets"),TEXT("apply_source_art_import"),Input,Out));TestTrue(TEXT("Apply gate invoked"),Called);
 return true;
}
#endif
