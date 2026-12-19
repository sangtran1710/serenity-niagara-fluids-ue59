#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "VFXForgeNiagaraMotionMetrics.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include <limits>
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeMotionIdentityTest,"VFXForge.Niagara.Motion.IdentityAndKinematics",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FForgeMotionIdentityTest::RunTest(const FString&)
{
 using namespace VFXForgeNiagaraMotion;
 FParticle A;A.Index=1;A.AcquireTag=1;A.Position=FVector(0,0,10);A.Velocity=FVector(10,0,-10);A.HasAge=true;A.HasSpriteSize=true;A.SpriteSize=FVector2D(1,10);
 FParticle B=A;B.Index=2;B.Position=FVector(100,0,10);B.Velocity=FVector(-10,0,-10);
 FMotionFrame First;First.Time=.1;First.Particles={A,B};
 A.Position=FVector(1,0,9);A.Velocity=FVector(5,0,3);A.Age=.1;A.SpriteSize=FVector2D(1,2);
 B.Position=FVector(99,0,9);B.Age=.1;
 FMotionFrame Second;Second.Time=.2;Second.Particles={B,A}; // Native buffer compaction/reordering must not switch trajectories.
 FParticle Reused=A;Reused.AcquireTag=2;Reused.Age=0;
 FMotionFrame Third;Third.Time=.3;Third.Particles={Reused};
 TSharedPtr<FJsonObject> R;TestTrue(TEXT("Reordered and recycled IDs measured"),Reduce({First,Second,Third},R));
 TestEqual(TEXT("Two persistent matches, not row matches"),R->GetNumberField(TEXT("matched_transition_count")),2.0);
 TestEqual(TEXT("AcquireTag creates third identity"),R->GetNumberField(TEXT("unique_observed_ids")),3.0);
 auto Row=R->GetArrayField(TEXT("timeline"))[1]->AsObject();
 TestEqual(TEXT("Upward motion counted without claiming bounce"),Row->GetNumberField(TEXT("upward_velocity_count")),1.0);
 TestTrue(TEXT("Speed-change distribution detects deceleration"),Row->GetObjectField(TEXT("matched_speed_change_cm_s2"))->GetNumberField(TEXT("min"))<0);
 TestEqual(TEXT("Both ages progress"),Row->GetNumberField(TEXT("age_progression_matches")),2.0);
 const auto Track=R->GetArrayField(TEXT("representative_trajectories"))[0]->AsObject();
 TestEqual(TEXT("ID1 follows its own position after reorder"),Track->GetArrayField(TEXT("points"))[1]->AsObject()->GetObjectField(TEXT("position_world_cm"))->GetNumberField(TEXT("x")),1.0);
 TestFalse(TEXT("No rendered or art certificate"),R->GetBoolField(TEXT("rendered_shape_measured")));
 TestTrue(TEXT("Duplicate identity refuses"),!Reduce({FMotionFrame{.1,{A,A}}},R));
 TestTrue(TEXT("Unordered frames refuse"),!Reduce({Second,First},R));
 TestTrue(TEXT("Disappeared ID cannot reappear unchanged"),!Reduce({First,FMotionFrame{.2,{}},FMotionFrame{.3,{First.Particles[0]}}},R));
 auto Bad=A;Bad.Velocity.X=std::numeric_limits<double>::quiet_NaN();TestFalse(TEXT("Nonfinite data refuses"),Reduce({FMotionFrame{.1,{Bad}}},R));
 TestTrue(TEXT("Empty population has null speed"),Reduce({FMotionFrame{.1,{}}},R));TestTrue(TEXT("No guessed zero speed"),R->GetArrayField(TEXT("timeline"))[0]->AsObject()->HasTypedField<EJson::Null>(TEXT("speed_cm_s")));
 Bad=A;Bad.HasSpriteSize=false;Bad.HasAge=false;TestTrue(TEXT("Missing optional attributes allowed"),Reduce({FMotionFrame{.1,{Bad}}},R));TestTrue(TEXT("Missing size null"),R->GetArrayField(TEXT("timeline"))[0]->AsObject()->HasTypedField<EJson::Null>(TEXT("sprite_max_axis_authored_units")));
 TArray<FParticle> Huge;Huge.SetNum(10001);TestFalse(TEXT("Bounded population refuses"),Reduce({FMotionFrame{.1,Huge}},R));
 return true;
}
#endif
