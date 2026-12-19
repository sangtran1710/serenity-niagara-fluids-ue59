#include "VFXForgeNiagaraMotionMetrics.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

namespace VFXForgeNiagaraMotion
{
namespace
{
uint64 Key(const FParticle& P) { return (uint64(uint32(P.AcquireTag)) << 32) | uint32(P.Index); }
TSharedRef<FJsonObject> Vector(const FVector& V) { auto O=MakeShared<FJsonObject>(); O->SetNumberField(TEXT("x"),V.X); O->SetNumberField(TEXT("y"),V.Y); O->SetNumberField(TEXT("z"),V.Z); return O; }
TSharedPtr<FJsonValue> Distribution(TArray<double> Values)
{
 if(Values.IsEmpty()) return MakeShared<FJsonValueNull>();
 Values.Sort(); auto O=MakeShared<FJsonObject>();
 // Linear interpolation, same definition for every frame and metric.
 auto Q=[&](double P){ double X=(Values.Num()-1)*P; int32 I=FMath::FloorToInt(X); return FMath::Lerp(Values[I],Values[FMath::Min(I+1,Values.Num()-1)],X-I); };
 O->SetNumberField(TEXT("min"),Values[0]); O->SetNumberField(TEXT("p10"),Q(.1)); O->SetNumberField(TEXT("median"),Q(.5)); O->SetNumberField(TEXT("p90"),Q(.9)); O->SetNumberField(TEXT("max"),Values.Last());
 return MakeShared<FJsonValueObject>(O);
}
}
bool Reduce(const TArray<FMotionFrame>& Frames, TSharedPtr<FJsonObject>& Result)
{
 Result=MakeShared<FJsonObject>(); Result->SetBoolField(TEXT("success"),false);
 auto Fail=[&](const TCHAR* Code){Result->SetStringField(TEXT("error_code"),Code);return false;};
 if(Frames.IsEmpty() || Frames.Num()>241) return Fail(TEXT("MOTION_FRAME_BUDGET"));
 TMap<uint64,const FParticle*> Previous; TSet<uint64> Seen, Ended;
 TArray<TSharedPtr<FJsonValue>> Timeline, Trajectories; TMap<uint64,int32> TrackIndex;
 int64 Rows=0; int32 MatchedTotal=0; double PreviousTime=-1;
 for(const auto& F:Frames)
 {
  if(!FMath::IsFinite(F.Time) || F.Time<0 || F.Time<=PreviousTime) return Fail(TEXT("MOTION_TIME_INVALID"));
  Rows+=F.Particles.Num(); if(Rows>200000 || F.Particles.Num()>10000) return Fail(TEXT("MOTION_POPULATION_BUDGET"));
  TMap<uint64,const FParticle*> Current; TArray<const FParticle*> Ordered;
  TArray<double> Speeds, Sizes, Widths, Ages, Accelerations, SpeedChanges, Displacements, DirectionChanges, Angles;
  FBox Box(ForceInit); FVector MeanVelocity=FVector::ZeroVector;
  int32 Births=0,Deaths=0,Matched=0,Rising=0,SameAge=0;
  for(const auto& P:F.Particles)
  {
   if(P.Index<0 || P.AcquireTag<0 || P.Position.ContainsNaN() || P.Velocity.ContainsNaN()
    || !FMath::IsFinite(P.Velocity.Size()) || !FMath::IsFinite(P.Position.Size())
    || (P.HasAge && (!FMath::IsFinite(P.Age)||P.Age<0))
    || (P.HasSpriteSize && (!FMath::IsFinite(P.SpriteSize.X)||!FMath::IsFinite(P.SpriteSize.Y)))) return Fail(TEXT("MOTION_PARTICLE_INVALID"));
   const uint64 K=Key(P); if(Current.Contains(K))return Fail(TEXT("MOTION_DUPLICATE_ID"));
   if(Ended.Contains(K))return Fail(TEXT("MOTION_ID_REAPPEARED"));
   Current.Add(K,&P);Ordered.Add(&P);Box+=P.Position;
   Speeds.Add(P.Velocity.Size()); MeanVelocity+=(P.Velocity-MeanVelocity)/Current.Num();
   if(P.HasAge)Ages.Add(P.Age);
   if(P.HasSpriteSize){Sizes.Add(FMath::Max(FMath::Abs(P.SpriteSize.X),FMath::Abs(P.SpriteSize.Y)));Widths.Add(FMath::Min(FMath::Abs(P.SpriteSize.X),FMath::Abs(P.SpriteSize.Y)));}
   if(P.Velocity.Z>0)++Rising;
   const FParticle* const* Prior=Previous.Find(K);
   if(Prior)
   {
    const auto& Before=**Prior; const double Dt=F.Time-PreviousTime;
    if(P.HasAge && Before.HasAge && P.Age+1e-5<Before.Age)return Fail(TEXT("MOTION_ID_AGE_RESET"));
    ++Matched;++MatchedTotal;Accelerations.Add((P.Velocity-Before.Velocity).Size()/Dt);
    SpeedChanges.Add((P.Velocity.Size()-Before.Velocity.Size())/Dt);Displacements.Add((P.Position-Before.Position).Size());
    if(P.Velocity.SizeSquared()>1e-8 && Before.Velocity.SizeSquared()>1e-8)DirectionChanges.Add(FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(P.Velocity.GetSafeNormal(),Before.Velocity.GetSafeNormal()),-1.0,1.0))));
    if(P.HasAge && Before.HasAge && FMath::Abs((P.Age-Before.Age)-Dt)<1e-3)++SameAge;
   }
   else {++Births;Seen.Add(K);}
  }
  for(const auto& Pair:Previous)if(!Current.Contains(Pair.Key)){++Deaths;Ended.Add(Pair.Key);}
  const FVector Axis=MeanVelocity.GetSafeNormal();
  if(!Axis.IsNearlyZero())for(const auto& P:F.Particles)if(!P.Velocity.IsNearlyZero())Angles.Add(FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Axis,P.Velocity.GetSafeNormal()),-1.0,1.0))));
  auto Row=MakeShared<FJsonObject>();Row->SetNumberField(TEXT("system_age_seconds"),F.Time);Row->SetNumberField(TEXT("population"),Current.Num());
  Row->SetNumberField(TEXT("newly_observed_ids"),Births);Row->SetNumberField(TEXT("disappeared_ids"),Deaths);Row->SetNumberField(TEXT("matched_ids"),Matched);Row->SetNumberField(TEXT("age_progression_matches"),SameAge);Row->SetNumberField(TEXT("upward_velocity_count"),Rising);
  Row->SetField(TEXT("speed_cm_s"),Distribution(Speeds));Row->SetField(TEXT("sprite_max_axis_authored_units"),Distribution(Sizes));Row->SetField(TEXT("sprite_min_axis_authored_units"),Distribution(Widths));Row->SetField(TEXT("particle_age_seconds"),Distribution(Ages));
  Row->SetNumberField(TEXT("sprite_size_attribute_count"),Sizes.Num());Row->SetNumberField(TEXT("age_attribute_count"),Ages.Num());
  Row->SetField(TEXT("matched_acceleration_magnitude_cm_s2"),Distribution(Accelerations));Row->SetField(TEXT("matched_speed_change_cm_s2"),Distribution(SpeedChanges));Row->SetField(TEXT("matched_displacement_cm"),Distribution(Displacements));Row->SetField(TEXT("matched_direction_change_degrees"),Distribution(DirectionChanges));Row->SetField(TEXT("angle_to_mean_velocity_degrees"),Distribution(Angles));
  if(Box.IsValid){auto Bounds=MakeShared<FJsonObject>();Bounds->SetObjectField(TEXT("min"),Vector(Box.Min));Bounds->SetObjectField(TEXT("max"),Vector(Box.Max));Row->SetObjectField(TEXT("center_bounds_world_cm"),Bounds);const FVector E=Box.GetExtent();const double Max=E.GetMax();if(Max>0)Row->SetNumberField(TEXT("world_axis_extent_min_max_ratio"),E.GetMin()/Max);else Row->SetField(TEXT("world_axis_extent_min_max_ratio"),MakeShared<FJsonValueNull>());}
  else Row->SetField(TEXT("center_bounds_world_cm"),MakeShared<FJsonValueNull>());
  Timeline.Add(MakeShared<FJsonValueObject>(Row));
  Ordered.Sort([](const FParticle& A,const FParticle& B){return Key(A)<Key(B);});
  for(const auto* P:Ordered)
  {
   const uint64 K=Key(*P);
   if(!TrackIndex.Contains(K) && TrackIndex.Num()<8){auto Track=MakeShared<FJsonObject>();Track->SetNumberField(TEXT("id_index"),P->Index);Track->SetNumberField(TEXT("id_acquire_tag"),P->AcquireTag);Track->SetArrayField(TEXT("points"),{});TrackIndex.Add(K,Trajectories.Num());Trajectories.Add(MakeShared<FJsonValueObject>(Track));}
   if(const int32* T=TrackIndex.Find(K)){auto Point=MakeShared<FJsonObject>();Point->SetNumberField(TEXT("time"),F.Time);Point->SetObjectField(TEXT("position_world_cm"),Vector(P->Position));Point->SetObjectField(TEXT("velocity_world_cm_s"),Vector(P->Velocity));if(P->HasSpriteSize){Point->SetNumberField(TEXT("size_x"),P->SpriteSize.X);Point->SetNumberField(TEXT("size_y"),P->SpriteSize.Y);}auto Track=Trajectories[*T]->AsObject();auto Points=Track->GetArrayField(TEXT("points"));Points.Add(MakeShared<FJsonValueObject>(Point));Track->SetArrayField(TEXT("points"),Points);}
  }
  Previous=MoveTemp(Current);PreviousTime=F.Time;
 }
 Result->SetBoolField(TEXT("success"),true);Result->SetArrayField(TEXT("timeline"),Timeline);Result->SetArrayField(TEXT("representative_trajectories"),Trajectories);
 Result->SetNumberField(TEXT("unique_observed_ids"),Seen.Num());Result->SetNumberField(TEXT("matched_transition_count"),MatchedTotal);Result->SetNumberField(TEXT("processed_particle_rows"),Rows);
 Result->SetStringField(TEXT("identity_basis"),TEXT("Particles.ID Index+AcquireTag; never buffer row index"));
 Result->SetStringField(TEXT("trajectory_selection"),TEXT("First eight encountered IDs in numeric order; illustrative, not a statistical sample"));
 Result->SetStringField(TEXT("birth_death_scope"),TEXT("New/disappeared observed IDs, not spawn/death callbacks; substep births/deaths can be invisible"));
 Result->SetStringField(TEXT("collision_bounce_friction"),TEXT("unknown: kinematic changes alone do not prove collision cause, normal, restitution or friction"));
 Result->SetBoolField(TEXT("art_accepted"),false);Result->SetBoolField(TEXT("rendered_shape_measured"),false);
 return true;
}
}
