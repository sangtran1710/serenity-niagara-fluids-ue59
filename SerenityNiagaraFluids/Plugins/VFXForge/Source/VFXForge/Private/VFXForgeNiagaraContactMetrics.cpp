#include "VFXForgeNiagaraContactMetrics.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
namespace VFXForgeNiagaraContact
{
namespace
{
TSharedRef<FJsonObject> Vec(const FVector& V){auto J=MakeShared<FJsonObject>();J->SetNumberField(TEXT("x"),V.X);J->SetNumberField(TEXT("y"),V.Y);J->SetNumberField(TEXT("z"),V.Z);return J;}
uint64 Key(int32 I,int32 T){return (uint64(uint32(T))<<32)|uint32(I);}
bool Finite(const FVector& V){return !V.ContainsNaN()&&FMath::IsFinite(V.Size());}
}
bool Reduce(const TArray<VFXForgeNiagaraMotion::FMotionFrame>& Frames,const TArray<FContact>& Events,TSharedPtr<FJsonObject>& Result)
{
 Result=MakeShared<FJsonObject>();Result->SetBoolField(TEXT("success"),false);
 auto Fail=[&](const TCHAR* Code){Result->SetStringField(TEXT("error_code"),Code);return false;};
 if(Events.Num()>512)return Fail(TEXT("CONTACT_EVENT_BUDGET"));
 TSharedPtr<FJsonObject> Motion;if(!VFXForgeNiagaraMotion::Reduce(Frames,Motion)){Result=Motion;return false;}
 TArray<TMap<uint64,const VFXForgeNiagaraMotion::FParticle*>> Maps;
 for(const auto& F:Frames){auto& M=Maps.AddDefaulted_GetRef();for(const auto& P:F.Particles)M.Add(Key(P.Index,P.AcquireTag),&P);}
 TArray<TSharedPtr<FJsonValue>> Rows;TMap<uint64,int32> Ordinals;TMap<uint64,double> LastTimes;int32 Repeated=0,Matched=0;
 for(const auto& E:Events)
 {
  if(!FMath::IsFinite(E.Time)||E.Index<0||E.AcquireTag<0||E.Ordinal<0||!Finite(E.Position)||!Finite(E.Normal)||!Finite(E.Incoming)||!Finite(E.Outgoing)||FMath::Abs(E.Normal.Size()-1)>1e-3){Fail(TEXT("CONTACT_PAYLOAD_INVALID"));Result->SetNumberField(TEXT("invalid_ordinal"),E.Ordinal);Result->SetNumberField(TEXT("invalid_id_index"),E.Index);Result->SetNumberField(TEXT("invalid_id_tag"),E.AcquireTag);if(Finite(E.Normal))Result->SetNumberField(TEXT("normal_length"),E.Normal.Size());return false;}
  const uint64 K=Key(E.Index,E.AcquireTag);
  if(const auto* Prior=LastTimes.Find(K)){if(E.Time<=*Prior)return Fail(TEXT("CONTACT_ORDER_AMBIGUOUS"));}
  LastTimes.Add(K,E.Time);
  if(E.Ordinal>0){if(const auto* Prior=Ordinals.Find(K)){if(E.Ordinal<*Prior)return Fail(TEXT("CONTACT_COUNTER_RESET"));if(E.Ordinal==*Prior){++Repeated;continue;}}Ordinals.Add(K,E.Ordinal);}
  const int32 FrameIndex=Frames.IndexOfByPredicate([&](const auto& F){return FMath::Abs(F.Time-E.Time)<1e-5;});
  if(FrameIndex==INDEX_NONE)return Fail(TEXT("CONTACT_FRAME_UNMATCHED"));
  auto Row=MakeShared<FJsonObject>();Row->SetNumberField(TEXT("time_seconds"),E.Time);Row->SetNumberField(TEXT("id_index"),E.Index);Row->SetNumberField(TEXT("id_acquire_tag"),E.AcquireTag);Row->SetNumberField(TEXT("native_collision_ordinal"),E.Ordinal);
  Row->SetBoolField(TEXT("native_collision_ordinal_available"),E.Ordinal>0);
  Row->SetObjectField(TEXT("event_origin_world_cm"),Vec(E.Position));Row->SetObjectField(TEXT("normal_world"),Vec(E.Normal));Row->SetObjectField(TEXT("incoming_event_velocity_cm_s"),Vec(E.Incoming));Row->SetObjectField(TEXT("outgoing_event_velocity_cm_s"),Vec(E.Outgoing));
  const double In=FVector::DotProduct(E.Incoming,E.Normal),Out=FVector::DotProduct(E.Outgoing,E.Normal);
  const double Ti=(E.Incoming-E.Normal*In).Size(),To=(E.Outgoing-E.Normal*Out).Size();
  Row->SetNumberField(TEXT("incoming_normal_cm_s"),In);Row->SetNumberField(TEXT("outgoing_normal_cm_s"),Out);Row->SetNumberField(TEXT("incoming_tangent_cm_s"),Ti);Row->SetNumberField(TEXT("outgoing_tangent_cm_s"),To);
  if(In<-1e-3&&Out>=0)Row->SetNumberField(TEXT("observed_normal_velocity_ratio"),Out/-In);else Row->SetField(TEXT("observed_normal_velocity_ratio"),MakeShared<FJsonValueNull>());
  if(Ti>1e-3)Row->SetNumberField(TEXT("observed_tangent_velocity_retention"),To/Ti);else Row->SetField(TEXT("observed_tangent_velocity_retention"),MakeShared<FJsonValueNull>());
  Row->SetBoolField(TEXT("normal_velocity_reversed"),In<-1e-3&&Out>1e-3);
  const auto* Current=Maps[FrameIndex].Find(K);Row->SetBoolField(TEXT("payload_id_found_in_current_population"),Current!=nullptr);if(Current){++Matched;Row->SetObjectField(TEXT("post_tick_velocity_cm_s"),Vec((*Current)->Velocity));Row->SetNumberField(TEXT("event_to_post_tick_position_cm"),FVector::Distance(E.Position,(*Current)->Position));}
  Row->SetBoolField(TEXT("native_incoming_has_closing_component"),In<-1e-3);
  Row->SetField(TEXT("sampled_normal_velocity_ratio"),MakeShared<FJsonValueNull>());Row->SetField(TEXT("sampled_tangent_velocity_retention"),MakeShared<FJsonValueNull>());Row->SetBoolField(TEXT("adjacent_tick_velocity_pair_available"),false);
  if(FrameIndex>0)if(const auto* Prior=Maps[FrameIndex-1].Find(K))
  {
   Row->SetObjectField(TEXT("pre_tick_velocity_sample_cm_s"),Vec((*Prior)->Velocity));
   if(Current){const double BeforeN=FVector::DotProduct((*Prior)->Velocity,E.Normal),AfterN=FVector::DotProduct((*Current)->Velocity,E.Normal);const double BeforeT=((*Prior)->Velocity-E.Normal*BeforeN).Size(),AfterT=((*Current)->Velocity-E.Normal*AfterN).Size();Row->SetBoolField(TEXT("adjacent_tick_velocity_pair_available"),true);Row->SetNumberField(TEXT("velocity_pair_interval_seconds"),E.Time-Frames[FrameIndex-1].Time);if(BeforeN<-1e-3&&AfterN>=0)Row->SetNumberField(TEXT("sampled_normal_velocity_ratio"),AfterN/-BeforeN);if(BeforeT>1e-3)Row->SetNumberField(TEXT("sampled_tangent_velocity_retention"),AfterT/BeforeT);}
  }
  FVector Previous=Current?(*Current)->Position:E.Position;double Path=0,BandPath=0,PreviousTime=E.Time,PreviousTangent=To;int32 FollowCount=0,BandCount=0;bool Censored=false;
  bool PreviousInBand=Current&&FMath::Abs(FVector::DotProduct((*Current)->Position-E.Position,E.Normal))<=2&&FMath::Abs(FVector::DotProduct((*Current)->Velocity,E.Normal))<=20;
  TArray<TSharedPtr<FJsonValue>> Follow;
  for(int32 I=FrameIndex+1;I<Frames.Num()&&Frames[I].Time-E.Time<=.5+1e-5;++I)
  {
   const double T=Frames[I].Time;
   if(Events.ContainsByPredicate([&](const FContact& Next){return Key(Next.Index,Next.AcquireTag)==K&&Next.Time>E.Time&&Next.Time<=T;})){Censored=true;break;}
   const auto* P=Maps[I].Find(K);if(!P){Censored=true;break;}
   const FVector Delta=(*P)->Position-Previous;const double TangentDistance=(Delta-E.Normal*FVector::DotProduct(Delta,E.Normal)).Size();Path+=TangentDistance;
   const double Height=FVector::DotProduct((*P)->Position-E.Position,E.Normal);const double Vn=FVector::DotProduct((*P)->Velocity,E.Normal);const double Vt=((*P)->Velocity-E.Normal*Vn).Size();
   const bool InBand=FMath::Abs(Height)<=2&&FMath::Abs(Vn)<=20;
   if(InBand){++BandCount;if(PreviousInBand)BandPath+=TangentDistance;}
   auto S=MakeShared<FJsonObject>();S->SetNumberField(TEXT("seconds_after_event"),T-E.Time);S->SetNumberField(TEXT("height_over_event_plane_cm"),Height);S->SetNumberField(TEXT("normal_velocity_cm_s"),Vn);S->SetNumberField(TEXT("tangent_speed_cm_s"),Vt);S->SetBoolField(TEXT("contact_band_candidate"),InBand);
   S->SetNumberField(TEXT("tangent_speed_change_cm_s2"),(Vt-PreviousTangent)/(T-PreviousTime));
   Follow.Add(MakeShared<FJsonValueObject>(S));++FollowCount;Previous=(*P)->Position;PreviousTime=T;PreviousTangent=Vt;PreviousInBand=InBand;
  }
  Row->SetArrayField(TEXT("post_contact_samples"),Follow);Row->SetNumberField(TEXT("tracked_after_contact_seconds"),PreviousTime-E.Time);Row->SetNumberField(TEXT("post_contact_tangential_path_cm"),Path);Row->SetNumberField(TEXT("contact_band_candidate_path_cm"),BandPath);Row->SetNumberField(TEXT("contact_band_sample_count"),BandCount);Row->SetNumberField(TEXT("post_contact_sample_count"),FollowCount);Row->SetBoolField(TEXT("followup_censored_by_new_hit_or_disappearance"),Censored);
  Rows.Add(MakeShared<FJsonValueObject>(Row));
 }
 Result=Motion;Result->SetArrayField(TEXT("contacts"),Rows);Result->SetNumberField(TEXT("native_event_rows"),Events.Num());Result->SetNumberField(TEXT("distinct_contact_events"),Rows.Num());Result->SetNumberField(TEXT("repeated_event_ordinals"),Repeated);Result->SetNumberField(TEXT("contacts_matched_live_id"),Matched);
 Result->SetStringField(TEXT("collision_bounce_friction"),TEXT("Native event-correlated velocity components and post-contact kinematics measured; ratios are NOT configured restitution/friction coefficients"));
 Result->SetStringField(TEXT("contact_band_scope"),TEXT("Candidate only: abs distance to event plane <=2cm and abs normal speed <=20cm/s. Tangential path can include flight; no persistent contact manifold or friction-only force isolation."));
 Result->SetStringField(TEXT("hit_time_scope"),TEXT("System age when native event buffer was observed; async query latency is not reconstructed to a subframe hit time"));
 Result->SetStringField(TEXT("event_count_scope"),TEXT("Event observations, not a physical hit count. Positive repeated native ordinals are deduplicated; ordinal zero means unavailable and each event tick is retained. Any later event censors followup."));
 Result->SetStringField(TEXT("velocity_pair_scope"),TEXT("Native incoming field may be zero/unpopulated. Raw event ratios remain separate from adjacent-ID tick-sample ratios, which include all intervening forces/solver effects and async latency; neither is a configured coefficient."));
 return true;
}
}
