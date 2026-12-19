#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "HAL/PlatformTime.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "NiagaraSystem.h"
#include "NiagaraEmitterHandle.h"
#include "VFXForgeNiagaraSimulationAudit.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/StrongObjectPtr.h"
namespace
{
class FContactPilotWait:public IAutomationLatentCommand
{
 FAutomationTestBase* Test;TStrongObjectPtr<UNiagaraSystem> System;FString Root,Job;double Start=FPlatformTime::Seconds();bool Dirty=false;
public:
 FContactPilotWait(FAutomationTestBase* T,UNiagaraSystem* S,FString R,FString J):Test(T),System(S),Root(MoveTemp(R)),Job(MoveTemp(J)),Dirty(S->GetOutermost()->IsDirty()){}
 ~FContactPilotWait(){FPackageName::UnRegisterMountPoint(TEXT("/Game/TechLab/Effects/Spark/"),Root/TEXT(""));}
 bool Update()override
 {
  auto Q=MakeShared<FJsonObject>();Q->SetStringField(TEXT("job_id"),Job);TSharedPtr<FJsonObject> R;VFXForgeNiagaraSimulationAudit::Poll(Q,R);const FString State=R->GetStringField(TEXT("state"));
  if((State==TEXT("queued")||State==TEXT("running"))&&FPlatformTime::Seconds()-Start<40)return false;
  if(!Test->TestEqual(TEXT("Copied Landing contact audit finished"),State,FString(TEXT("finished")))){if(R->HasField(TEXT("result")))Test->AddError(R->GetObjectField(TEXT("result"))->GetStringField(TEXT("error_code")));VFXForgeNiagaraSimulationAudit::ShutdownJobs();return true;}
  const auto Data=R->GetObjectField(TEXT("result"));Test->TestTrue(TEXT("Actual copied Landing native events measured"),Data->GetNumberField(TEXT("distinct_contact_events"))>0);Test->TestTrue(TEXT("Actual copied Landing IDs joined"),Data->GetNumberField(TEXT("contacts_matched_live_id"))>0);Test->TestTrue(TEXT("Source and cleanup retained"),Data->GetBoolField(TEXT("source_preserved"))&&Data->GetBoolField(TEXT("cleanup_ok")));Test->TestEqual(TEXT("Pilot dirty state unchanged"),System->GetOutermost()->IsDirty(),Dirty);
  FString Out;FJsonSerializer::Serialize(R.ToSharedRef(),TJsonWriterFactory<>::Create(&Out));FFileHelper::SaveStringToFile(Out,*(FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/03_ContactAudit/19_PilotReceipt.json")));return true;
 }
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactPilotTest,"VFXForge.Niagara.Contact.LandingPilotReadOnly",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FContactPilotTest::RunTest(const FString&)
{
 FString Root;if(!FParse::Value(FCommandLine::Get(),TEXT("ForgeMotionPilotRoot="),Root)){AddInfo(TEXT("Pilot requires explicit lab Saved copy; no production load."));return true;}
 Root=FPaths::ConvertRelativePathToFull(Root);FPaths::NormalizeDirectoryName(Root);if(!FPaths::IsUnderDirectory(Root,FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()))){AddError(TEXT("Pilot outside lab Saved"));return false;}
 const FString Mount=TEXT("/Game/TechLab/Effects/Spark/");FPackageName::RegisterMountPoint(Mount,Root/TEXT(""));auto* S=LoadObject<UNiagaraSystem>(nullptr,*(Mount+TEXT("NS_Landing_Sparks.NS_Landing_Sparks")));if(!S){FPackageName::UnRegisterMountPoint(Mount,Root/TEXT(""));return false;}S->WaitForCompilationComplete(false,false);
 const auto* E=S->GetEmitterHandles().FindByPredicate([](const auto& H){return H.GetName()==TEXT("FallingSparks");});if(!E){FPackageName::UnRegisterMountPoint(Mount,Root/TEXT(""));return false;}
 auto Request=MakeShared<FJsonObject>();Request->SetStringField(TEXT("asset_path"),S->GetPathName());Request->SetStringField(TEXT("emitter_name"),E->GetName().ToString());Request->SetStringField(TEXT("expected_emitter_handle_id"),E->GetId().ToString());auto O=MakeShared<FJsonObject>();O->SetNumberField(TEXT("step_count"),120);O->SetNumberField(TEXT("step_seconds"),1.0/120);O->SetBoolField(TEXT("native_collision_events"),true);Request->SetObjectField(TEXT("motion_trace"),O);
 TSharedPtr<FJsonObject> Receipt;if(!VFXForgeNiagaraSimulationAudit::Begin(Request,Receipt)){FPackageName::UnRegisterMountPoint(Mount,Root/TEXT(""));AddError(Receipt->GetStringField(TEXT("error_code")));return false;}
 ADD_LATENT_AUTOMATION_COMMAND(FContactPilotWait(this,S,Root,Receipt->GetStringField(TEXT("job_id"))));return true;
}
#endif
