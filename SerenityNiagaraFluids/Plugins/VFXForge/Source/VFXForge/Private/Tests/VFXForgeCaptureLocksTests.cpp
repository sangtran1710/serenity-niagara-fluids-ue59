#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "VFXForgeCaptureLocks.h"
#include "UObject/StrongObjectPtr.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraEditorUtilities.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCaptureLocksTest,"VFXForge.ReviewLab.CaptureLocksContract",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FCaptureLocksTest::RunTest(const FString&)
{
 auto Input=MakeShared<FJsonObject>();VFXForgeCaptureLocks::FRequest Request;FString Error;
 TestTrue(TEXT("Legacy omits locks"),VFXForgeCaptureLocks::Parse(Input,Request,Error));TestFalse(TEXT("No implicit exposure change"),Request.Exposure);TestFalse(TEXT("No implicit seed change"),Request.Seed);
 Input->SetNumberField(TEXT("manual_exposure_ev100"),2.5);Input->SetNumberField(TEXT("random_seed_offset"),17);
 TestTrue(TEXT("Valid requests"),VFXForgeCaptureLocks::Parse(Input,Request,Error));
 FEditorViewportClient View(nullptr);View.ExposureSettings.bFixed=false;View.ExposureSettings.FixedEV100=7;
 TStrongObjectPtr<UNiagaraComponent> Component(NewObject<UNiagaraComponent>());Component->SetRandomSeedOffset(9);
 {VFXForgeCaptureLocks::FScoped Scoped(View,*Component.Get(),Request);TestTrue(TEXT("Exposure fixed during scope"),View.ExposureSettings.bFixed);TestEqual(TEXT("Requested EV applied"),View.ExposureSettings.FixedEV100,2.5f);TestEqual(TEXT("Requested component seed applied"),Component->GetRandomSeedOffset(),17);}
 TestFalse(TEXT("Original automatic mode restored"),View.ExposureSettings.bFixed);TestEqual(TEXT("Original EV restored"),View.ExposureSettings.FixedEV100,7.f);TestEqual(TEXT("Original seed restored"),Component->GetRandomSeedOffset(),9);
 Input->SetNumberField(TEXT("random_seed_offset"),1.5);TestFalse(TEXT("Fractional seed refused"),VFXForgeCaptureLocks::Parse(Input,Request,Error));
 Input->SetNumberField(TEXT("random_seed_offset"),double(MAX_int32)+1);TestFalse(TEXT("Seed overflow refused"),VFXForgeCaptureLocks::Parse(Input,Request,Error));
 Input->SetNumberField(TEXT("random_seed_offset"),0);Input->SetNumberField(TEXT("manual_exposure_ev100"),33);TestFalse(TEXT("EV out of supported range refused"),VFXForgeCaptureLocks::Parse(Input,Request,Error));
 TStrongObjectPtr<UNiagaraSystem> System(NewObject<UNiagaraSystem>());TArray<TSharedPtr<FJsonValue>> Evidence;
 TestFalse(TEXT("No emitter is not deterministic evidence"),VFXForgeCaptureLocks::ValidateSeeds(*System.Get(),TEXT(""),Evidence,Error));
 UNiagaraSystemFactoryNew::InitializeSystem(System.Get(),true);
 TStrongObjectPtr<UNiagaraEmitter> Emitter(NewObject<UNiagaraEmitter>());
 UNiagaraEmitterFactoryNew::InitializeEmitter(Emitter.Get(),true);
 const FGuid Version=Emitter->GetExposedVersion().VersionGuid;
 auto* Data=Emitter->GetEmitterData(Version);
 if(!TestNotNull(TEXT("Lab emitter version exists"),Data))return false;
 Data->bDeterminism=true;Data->RandomSeed=12345;
 FNiagaraEditorUtilities::AddEmitterToSystem(*System.Get(),*Emitter.Get(),Version,true);
 const auto Instance=System->GetEmitterHandles()[0].GetInstance();
 auto* InstanceData=Instance.Emitter->GetEmitterData(Instance.Version);
 if(!TestNotNull(TEXT("Lab instance version exists"),InstanceData))return false;
 InstanceData->bDeterminism=true;InstanceData->RandomSeed=12345;
 TestTrue(TEXT("Authored deterministic emitter accepted"),VFXForgeCaptureLocks::ValidateSeeds(*System.Get(),TEXT(""),Evidence,Error));
 TestEqual(TEXT("Exactly one emitter evidence"),Evidence.Num(),1);
 TestEqual(TEXT("Validation preserves authored seed"),InstanceData->RandomSeed,12345);
 TestTrue(TEXT("Validation preserves authored flag"),InstanceData->bDeterminism);
 TestFalse(TEXT("Unknown solo emitter refused"),VFXForgeCaptureLocks::ValidateSeeds(*System.Get(),TEXT("missing"),Evidence,Error));
 InstanceData->bDeterminism=false;
 TestFalse(TEXT("Nondeterministic emitter refused"),VFXForgeCaptureLocks::ValidateSeeds(*System.Get(),TEXT(""),Evidence,Error));
 TestFalse(TEXT("Refusal does not enable determinism"),InstanceData->bDeterminism);
 TestEqual(TEXT("Refusal preserves seed"),InstanceData->RandomSeed,12345);
 return true;
}
#endif
