#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "VFXForgeNiagaraContactMetrics.h"
#include "VFXForgeNiagaraSimulationAudit.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include <limits>
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeContactMathTest,"VFXForge.Niagara.Contact.EventProjectionAndFollowup",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FForgeContactMathTest::RunTest(const FString&)
{
 using namespace VFXForgeNiagaraMotion;using namespace VFXForgeNiagaraContact;
 FParticle P;P.Index=7;P.AcquireTag=11;P.Position=FVector::ZeroVector;P.Velocity=FVector(80,0,50);
 FMotionFrame A{.1,{P}};P.Position=FVector(8,0,3);P.Velocity=FVector(60,0,0);FMotionFrame B{.2,{P}};
 P.Position=FVector(14,0,0);P.Velocity=FVector(40,0,0);FMotionFrame C{.3,{P}};
 P.Position=FVector(18,0,0);P.Velocity=FVector(20,0,0);FMotionFrame D{.4,{P}};
 FContact Hit;Hit.Time=.1;Hit.Index=7;Hit.AcquireTag=11;Hit.Ordinal=1;Hit.Incoming=FVector(100,0,-100);Hit.Outgoing=FVector(80,0,50);
 TSharedPtr<FJsonObject> R;
 TestTrue(TEXT("Known native hit components reduced"),VFXForgeNiagaraContact::Reduce({A,B,C,D},{Hit},R));
 auto Row=R->GetArrayField(TEXT("contacts"))[0]->AsObject();TestEqual(TEXT("Normal outgoing/incoming ratio measured"),Row->GetNumberField(TEXT("observed_normal_velocity_ratio")),.5);TestEqual(TEXT("Tangent retention measured"),Row->GetNumberField(TEXT("observed_tangent_velocity_retention")),.8);
 auto Before=P;Before.Position=FVector(0,0,10);Before.Velocity=FVector(100,0,-100);TestTrue(TEXT("Adjacent-ID sampled ratios separate from event ratios"),VFXForgeNiagaraContact::Reduce({FMotionFrame{0,{Before}},A,B,C,D},{Hit},R));TestEqual(TEXT("Sampled reflection ratio"),R->GetArrayField(TEXT("contacts"))[0]->AsObject()->GetNumberField(TEXT("sampled_normal_velocity_ratio")),.5);
 TestEqual(TEXT("Projected total path includes flight and is labelled"),Row->GetNumberField(TEXT("post_contact_tangential_path_cm")),18.0);
 TestEqual(TEXT("Candidate band path excludes crossing flight segment"),Row->GetNumberField(TEXT("contact_band_candidate_path_cm")),4.0);
 TestTrue(TEXT("Exact persistent ID joined"),Row->GetBoolField(TEXT("payload_id_found_in_current_population")));
 auto Repeat=Hit;Repeat.Time=.2;TestTrue(TEXT("Repeated counter does not create hit"),VFXForgeNiagaraContact::Reduce({A,B,C,D},{Hit,Repeat},R));TestEqual(TEXT("One distinct hit"),R->GetNumberField(TEXT("distinct_contact_events")),1.0);TestEqual(TEXT("Duplicate ordinal retained count"),R->GetNumberField(TEXT("repeated_event_ordinals")),1.0);
 Repeat.Ordinal=2;TestTrue(TEXT("New hit ends earlier followup"),VFXForgeNiagaraContact::Reduce({A,B,C,D},{Hit,Repeat},R));TestEqual(TEXT("No attribution across second hit"),R->GetArrayField(TEXT("contacts"))[0]->AsObject()->GetNumberField(TEXT("post_contact_sample_count")),0.0);
 Hit.Normal=FVector::ZeroVector;TestFalse(TEXT("Missing normal refuses"),VFXForgeNiagaraContact::Reduce({A},{Hit},R));Hit.Normal=FVector::UpVector;
 Hit.Incoming.Z=std::numeric_limits<double>::quiet_NaN();TestFalse(TEXT("Nonfinite payload refuses"),VFXForgeNiagaraContact::Reduce({A},{Hit},R));Hit.Incoming=FVector(0,0,-100);Hit.Outgoing=FVector(0,0,50);
 TestTrue(TEXT("Zero tangent has unknown ratio"),VFXForgeNiagaraContact::Reduce({A},{Hit},R));TestTrue(TEXT("No invented friction at normal incidence"),R->GetArrayField(TEXT("contacts"))[0]->AsObject()->HasTypedField<EJson::Null>(TEXT("observed_tangent_velocity_retention")));
 Hit.Ordinal=0;TestTrue(TEXT("Native zero counter is unavailable, not a fabricated hit ordinal"),VFXForgeNiagaraContact::Reduce({A},{Hit},R));TestFalse(TEXT("Counter unavailable explicit"),R->GetArrayField(TEXT("contacts"))[0]->AsObject()->GetBoolField(TEXT("native_collision_ordinal_available")));
 Hit.Time=.15;TestFalse(TEXT("Cannot bind event to missing frame"),VFXForgeNiagaraContact::Reduce({A,B},{Hit},R));
 TestTrue(TEXT("No contact is valid empty observation"),VFXForgeNiagaraContact::Reduce({A,B},{},R));TestEqual(TEXT("Zero native contacts"),R->GetNumberField(TEXT("distinct_contact_events")),0.0);
 TArray<FContact> TooMany;TooMany.SetNum(513);TestFalse(TEXT("Event budget does not silently sample"),VFXForgeNiagaraContact::Reduce({A},TooMany,R));TestEqual(TEXT("Explicit event budget refusal"),R->GetStringField(TEXT("error_code")),FString(TEXT("CONTACT_EVENT_BUDGET")));
 auto Request=MakeShared<FJsonObject>();Request->SetStringField(TEXT("asset_path"),TEXT("/Game/Unused.Unused"));Request->SetStringField(TEXT("emitter_name"),TEXT("Emitter"));Request->SetStringField(TEXT("expected_emitter_handle_id"),FGuid::NewGuid().ToString());auto Options=MakeShared<FJsonObject>();Options->SetNumberField(TEXT("step_count"),10);Options->SetNumberField(TEXT("step_seconds"),1.0/120);Options->SetStringField(TEXT("native_collision_events"),TEXT("true"));Request->SetObjectField(TEXT("motion_trace"),Options);
 TestFalse(TEXT("String opt-in refuses before asset loading"),VFXForgeNiagaraSimulationAudit::Audit(Request,R));TestEqual(TEXT("Typed contact opt-in required"),R->GetStringField(TEXT("error_code")),FString(TEXT("INVALID_MOTION_TRACE")));
 return true;
}
#endif
