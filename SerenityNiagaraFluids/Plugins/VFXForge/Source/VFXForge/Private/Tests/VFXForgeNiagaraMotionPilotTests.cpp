#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"
#include "Dom/JsonObject.h"
#include "NiagaraSystem.h"
#include "NiagaraEmitterHandle.h"
#include "VFXForgeNiagaraSimulationAudit.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonReader.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeMotionLandingPilot,"VFXForge.Niagara.Motion.LandingPilotReadOnly",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FForgeMotionLandingPilot::RunTest(const FString&)
{
 FString Root;if(!FParse::Value(FCommandLine::Get(),TEXT("ForgeMotionPilotRoot="),Root)){AddInfo(TEXT("Pilot not requested; no production assets loaded."));return true;}
 Root=FPaths::ConvertRelativePathToFull(Root);FPaths::NormalizeDirectoryName(Root);
 if(!TestTrue(TEXT("Pilot is an isolated Saved copy"),FPaths::IsUnderDirectory(Root,FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()))))return false;
 const FString Mount=TEXT("/Game/TechLab/Effects/Spark/");FPackageName::RegisterMountPoint(Mount,Root/TEXT(""));ON_SCOPE_EXIT{FPackageName::UnRegisterMountPoint(Mount,Root/TEXT(""));};
 auto* System=LoadObject<UNiagaraSystem>(nullptr,*(Mount+TEXT("NS_Landing_Sparks.NS_Landing_Sparks")));if(!TestNotNull(TEXT("Saved pilot loaded"),System))return false;
 System->WaitForCompilationComplete(false,false);const bool Dirty=System->GetOutermost()->IsDirty();
 const auto* Target=System->GetEmitterHandles().FindByPredicate([](const FNiagaraEmitterHandle& H){return H.GetName()==TEXT("FallingSparks");});if(!Target)return false;
 auto Request=MakeShared<FJsonObject>();Request->SetStringField(TEXT("asset_path"),System->GetPathName());Request->SetStringField(TEXT("emitter_name"),Target->GetName().ToString());Request->SetStringField(TEXT("expected_emitter_handle_id"),Target->GetId().ToString());
 auto Options=MakeShared<FJsonObject>();Options->SetNumberField(TEXT("step_count"),60);Options->SetNumberField(TEXT("step_seconds"),1.0/60);Request->SetObjectField(TEXT("motion_trace"),Options);
 TSharedPtr<FJsonObject> R;if(!TestTrue(TEXT("Actual Landing Sparks copied asset measured"),VFXForgeNiagaraSimulationAudit::Audit(Request,R))){AddError(R->GetStringField(TEXT("error_code")));return false;}
 TestTrue(TEXT("Same IDs have multiple observations"),R->GetNumberField(TEXT("matched_transition_count"))>0);TestTrue(TEXT("Source preserved"),R->GetBoolField(TEXT("source_preserved")));TestEqual(TEXT("Dirty state preserved"),System->GetOutermost()->IsDirty(),Dirty);
 FString Json;FFileHelper::LoadFileToString(Json,*R->GetStringField(TEXT("data_path")));TSharedPtr<FJsonObject> Data;
 if(!TestTrue(TEXT("Metric artifact valid JSON"),FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json),Data)))return false;
 TestEqual(TEXT("One continuous 60-frame timeline"),Data->GetArrayField(TEXT("timeline")).Num(),60);
 TestFalse(TEXT("No aesthetic approval from data"),Data->GetBoolField(TEXT("art_accepted")));
 FString Receipt;FJsonSerializer::Serialize(R.ToSharedRef(),TJsonWriterFactory<>::Create(&Receipt));FFileHelper::SaveStringToFile(Receipt,*(FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/02_MotionAudit/09_PilotReceipt.json")));
 return true;
}
#endif
