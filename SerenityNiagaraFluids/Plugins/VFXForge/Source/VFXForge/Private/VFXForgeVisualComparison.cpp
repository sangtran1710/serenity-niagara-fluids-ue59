#include "VFXForgeVisualComparison.h"
#include "Misc/Paths.h"

namespace
{
bool Number(const TSharedPtr<FJsonObject>& J,const TCHAR* Key,double& V,double Min,double Max)
{return J&&J->TryGetNumberField(Key,V)&&FMath::IsFinite(V)&&V>=Min&&V<=Max;}
bool Text(const TSharedPtr<FJsonObject>& J,const TCHAR* Key,FString& S)
{return J&&J->TryGetStringField(Key,S)&&!S.TrimStartAndEnd().IsEmpty()&&S.Len()<=2048;}
bool Flag(const TSharedPtr<FJsonObject>& J,const TCHAR* Key)
{bool V=false;return J&&J->TryGetBoolField(Key,V)&&V;}
bool ComparisonFailure(TSharedPtr<FJsonObject>& Out,const FString& Reason)
{Out=MakeShared<FJsonObject>();Out->SetBoolField(TEXT("success"),false);Out->SetStringField(TEXT("error_code"),TEXT("VISUAL_COMPARISON_INVALID"));Out->SetStringField(TEXT("error_message"),Reason);return false;}
TSharedPtr<FJsonObject> Category(const FString& Status,const FString& Reason)
{auto J=MakeShared<FJsonObject>();J->SetStringField(TEXT("status"),Status);J->SetStringField(TEXT("reason"),Reason);return J;}
bool Roi(const TSharedPtr<FJsonObject>& J,const TCHAR* Key,FIntRect& R)
{
 const TSharedPtr<FJsonObject>* O=nullptr;double X,Y,W,H;
 if(!J->TryGetObjectField(Key,O)||!Number(*O,TEXT("x"),X,0,16384)||!Number(*O,TEXT("y"),Y,0,16384)
 ||!Number(*O,TEXT("width"),W,2,16384)||!Number(*O,TEXT("height"),H,2,16384)
 ||X!=FMath::FloorToDouble(X)||Y!=FMath::FloorToDouble(Y)||W!=FMath::FloorToDouble(W)||H!=FMath::FloorToDouble(H))return false;
 R=FIntRect(int32(X),int32(Y),int32(X+W),int32(Y+H));return true;
}
TSharedPtr<FJsonObject> Values(const VFXForgeVisualComparison::FSample& S)
{
 auto J=MakeShared<FJsonObject>();J->SetBoolField(TEXT("empty"),S.Empty);J->SetBoolField(TEXT("touches_roi_border"),S.TouchesBorder);
 J->SetNumberField(TEXT("width_roi_fraction"),S.Width);J->SetNumberField(TEXT("height_roi_fraction"),S.Height);
 J->SetNumberField(TEXT("aspect_ratio"),S.Aspect);J->SetNumberField(TEXT("occupancy"),S.Occupancy);
 J->SetNumberField(TEXT("delta_energy_per_roi_pixel"),S.Energy);J->SetNumberField(TEXT("foreground_mean_delta_luminance"),S.MeanValue);
 J->SetNumberField(TEXT("foreground_clipped_fraction"),S.ClippedFraction);
 J->SetArrayField(TEXT("delta_rgb_chromaticity"),{MakeShared<FJsonValueNumber>(S.Chroma.X),MakeShared<FJsonValueNumber>(S.Chroma.Y),MakeShared<FJsonValueNumber>(S.Chroma.Z)});return J;
}
}

TSharedRef<FJsonObject> VFXForgeVisualComparison::Schema()
{
 auto Obj=[](){auto J=MakeShared<FJsonObject>();J->SetStringField(TEXT("type"),TEXT("object"));J->SetBoolField(TEXT("additionalProperties"),false);J->SetObjectField(TEXT("properties"),MakeShared<FJsonObject>());return J;};
 auto Str=[](){auto J=MakeShared<FJsonObject>();J->SetStringField(TEXT("type"),TEXT("string"));J->SetNumberField(TEXT("minLength"),1);J->SetNumberField(TEXT("maxLength"),2048);return J;};
 auto Num=[](double Min,double Max,bool Whole=false){auto J=MakeShared<FJsonObject>();J->SetStringField(TEXT("type"),Whole?TEXT("integer"):TEXT("number"));J->SetNumberField(TEXT("minimum"),Min);J->SetNumberField(TEXT("maximum"),Max);return J;};
 auto Add=[](const TSharedPtr<FJsonObject>& O,const FString& Key,const TSharedPtr<FJsonObject>& P,bool Required=true){O->GetObjectField(TEXT("properties"))->SetObjectField(Key,P);if(Required){const TArray<TSharedPtr<FJsonValue>>* Existing=nullptr;TArray<TSharedPtr<FJsonValue>> R;if(O->TryGetArrayField(TEXT("required"),Existing))R=*Existing;R.Add(MakeShared<FJsonValueString>(Key));O->SetArrayField(TEXT("required"),R);}};
 auto Root=Obj();Root->SetStringField(TEXT("description"),TEXT("Phase-aligned 2D clean-plate comparison required for handoff_ready. Explicit brief tolerances, fixed ROIs, same-view registration; unknown color controls cannot pass. Repairs pin previous target_contract_sha256. No aesthetic score. Docs/04_VisualComparison.md."));
 Add(Root,TEXT("capture_index"),Num(0,2,true));for(const TCHAR* K:{TEXT("reference_onset_seconds"),TEXT("capture_onset_seconds")})Add(Root,K,Num(0,3600));Add(Root,TEXT("alignment_tolerance_seconds"),Num(0,.05));Add(Root,TEXT("foreground_delta_threshold"),Num(.0001,.5));Add(Root,TEXT("target_contract_sha256"),Str(),false);
 auto Rectangle=Obj();for(const TCHAR* K:{TEXT("x"),TEXT("y"),TEXT("width"),TEXT("height")})Add(Rectangle,K,Num(FString(K)==TEXT("x")||FString(K)==TEXT("y")?0:2,16384,true));Add(Root,TEXT("reference_roi"),Rectangle);Add(Root,TEXT("capture_roi"),Rectangle);
 auto Controls=Obj();for(const TCHAR* K:{TEXT("matched_projection_and_scale"),TEXT("matched_exposure_and_display_transform")}){auto B=MakeShared<FJsonObject>();B->SetStringField(TEXT("type"),TEXT("boolean"));Add(Controls,K,B);}Add(Root,TEXT("controls"),Controls);
 auto Limits=Obj();for(const TCHAR* K:{TEXT("extent_error_max"),TEXT("occupancy_error_max"),TEXT("aspect_log_error_max"),TEXT("energy_profile_error_max"),TEXT("peak_time_error_seconds_max"),TEXT("chromaticity_error_max"),TEXT("luminance_error_max"),TEXT("clipped_fraction_error_max")})Add(Limits,K,Num(0,FString(K)==TEXT("aspect_log_error_max")?4:FString(K)==TEXT("peak_time_error_seconds_max")?10:FString(K)==TEXT("chromaticity_error_max")?2:1));Add(Root,TEXT("thresholds"),Limits);
 auto Pair=Obj();for(const TCHAR* K:{TEXT("expected"),TEXT("observed"),TEXT("reference_image"),TEXT("reference_background"),TEXT("capture_background"),TEXT("reference_png_sha256"),TEXT("reference_background_sha256"),TEXT("capture_background_sha256")})Add(Pair,K,Str());
 auto Phase=Str();Phase->SetArrayField(TEXT("enum"),{MakeShared<FJsonValueString>(TEXT("onset")),MakeShared<FJsonValueString>(TEXT("peak")),MakeShared<FJsonValueString>(TEXT("travel")),MakeShared<FJsonValueString>(TEXT("decay"))});Add(Pair,TEXT("phase"),Phase);
 auto Interpretation=Str();Interpretation->SetArrayField(TEXT("enum"),{MakeShared<FJsonValueString>(TEXT("observed")),MakeShared<FJsonValueString>(TEXT("inferred"))});Add(Pair,TEXT("interpretation"),Interpretation);Add(Pair,TEXT("frame_index"),Num(0,29,true));Add(Pair,TEXT("reference_age_seconds"),Num(0,3600));auto Pairs=MakeShared<FJsonObject>();Pairs->SetStringField(TEXT("type"),TEXT("array"));Pairs->SetNumberField(TEXT("minItems"),4);Pairs->SetNumberField(TEXT("maxItems"),12);Pairs->SetObjectField(TEXT("items"),Pair);Add(Root,TEXT("pairs"),Pairs);return Root;
}

bool VFXForgeVisualComparison::Sample(const VFXForgeReviewPng::FDecoded& Image,const VFXForgeReviewPng::FDecoded& Background,const FIntRect& R,double Threshold,FSample& Out)
{
 Out={};if(Image.Width!=Background.Width||Image.Height!=Background.Height||Image.InputBitDepth!=8||Background.InputBitDepth!=8
 ||Image.Bgra.Num()!=int64(Image.Width)*Image.Height*4||Background.Bgra.Num()!=Image.Bgra.Num()
 ||R.Min.X<0||R.Min.Y<0||R.Width()<2||R.Height()<2||R.Max.X>Image.Width||R.Max.Y>Image.Height
 ||!FMath::IsFinite(Threshold)||Threshold<=0||Threshold>=1)return false;
 int32 MinX=R.Max.X,MinY=R.Max.Y,MaxX=-1,MaxY=-1;int64 Count=0,Clipped=0;FVector3d Sum=FVector3d::ZeroVector;double Energy=0;
 for(int32 Y=R.Min.Y;Y<R.Max.Y;++Y)for(int32 X=R.Min.X;X<R.Max.X;++X)
 {
  const int64 I=(int64(Y)*Image.Width+X)*4;
  // Transparent plates would require a declared compositing convention; refuse instead.
  if(Image.Bgra[I+3]!=255||Background.Bgra[I+3]!=255)return false;
  const FLinearColor C=FLinearColor::FromSRGBColor(FColor(Image.Bgra[I+2],Image.Bgra[I+1],Image.Bgra[I],255));
  const FLinearColor B=FLinearColor::FromSRGBColor(FColor(Background.Bgra[I+2],Background.Bgra[I+1],Background.Bgra[I],255));
  const FVector3d D(FMath::Abs(C.R-B.R),FMath::Abs(C.G-B.G),FMath::Abs(C.B-B.B));
  const double L=.2126*D.X+.7152*D.Y+.0722*D.Z;if(L<=Threshold)continue;
  ++Count;Sum+=D;Energy+=L;MinX=FMath::Min(MinX,X);MinY=FMath::Min(MinY,Y);MaxX=FMath::Max(MaxX,X);MaxY=FMath::Max(MaxY,Y);
  if(Image.Bgra[I]>=250||Image.Bgra[I+1]>=250||Image.Bgra[I+2]>=250)++Clipped;
 }
 if(Count==0)return true;
 const double Pixels=double(R.Width())*R.Height();Out.Empty=false;Out.Width=double(MaxX-MinX+1)/R.Width();Out.Height=double(MaxY-MinY+1)/R.Height();Out.Aspect=double(MaxX-MinX+1)/(MaxY-MinY+1);
 Out.Occupancy=Count/Pixels;Out.Energy=Energy/Pixels;Out.MeanValue=Energy/Count;Out.ClippedFraction=double(Clipped)/Count;
 const double Total=Sum.X+Sum.Y+Sum.Z;if(Total>0)Out.Chroma=Sum/Total;
 Out.TouchesBorder=MinX==R.Min.X||MinY==R.Min.Y||MaxX==R.Max.X-1||MaxY==R.Max.Y-1;return true;
}

bool VFXForgeVisualComparison::Measure(const TSharedPtr<FJsonObject>& Input,const TArray<TSharedPtr<FJsonObject>>& Captures,TSharedPtr<FJsonObject>& Out)
{
 Out=MakeShared<FJsonObject>();Out->SetBoolField(TEXT("success"),true);Out->SetBoolField(TEXT("complete"),false);
 Out->SetBoolField(TEXT("has_failure"),false);Out->SetBoolField(TEXT("caller_control_claims_verified"),false);
 Out->SetStringField(TEXT("scope"),TEXT("Measured 2D sRGB PNG clean-plate differences, caller-declared registration/thresholds. Not beauty, physical color, particle identity, subframe timing or proof images were viewed."));
 const TSharedPtr<FJsonObject>* Contract=nullptr;
 if(!Input||!Input->HasField(TEXT("visual_comparison")))
 {for(const TCHAR* Key:{TEXT("silhouette"),TEXT("timing"),TEXT("color_contrast")})Out->SetObjectField(Key,Category(TEXT("unknown"),TEXT("Missing phase-aligned visual_comparison contract and clean plates.")));return true;}
 if(!Input->TryGetObjectField(TEXT("visual_comparison"),Contract)||!(*Contract).IsValid())return ComparisonFailure(Out,TEXT("visual_comparison must be an object."));
 auto C=*Contract;double CaptureIndex,RefOnset,CapOnset,Tolerance,Threshold;FIntRect RefR,CapR;
 const TArray<TSharedPtr<FJsonValue>>* Pairs=nullptr;const TSharedPtr<FJsonObject>* Limits=nullptr;const TSharedPtr<FJsonObject>* Controls=nullptr;
 if(Captures.IsEmpty()||!Number(C,TEXT("capture_index"),CaptureIndex,0,Captures.Num()-1)||CaptureIndex!=FMath::FloorToDouble(CaptureIndex)
 ||!Number(C,TEXT("reference_onset_seconds"),RefOnset,0,3600)||!Number(C,TEXT("capture_onset_seconds"),CapOnset,0,3600)
 ||!Number(C,TEXT("alignment_tolerance_seconds"),Tolerance,0,.05)||!Number(C,TEXT("foreground_delta_threshold"),Threshold,.0001,.5)
 ||!Roi(C,TEXT("reference_roi"),RefR)||!Roi(C,TEXT("capture_roi"),CapR)
 ||!C->TryGetArrayField(TEXT("pairs"),Pairs)||Pairs->Num()<4||Pairs->Num()>12
 ||!C->TryGetObjectField(TEXT("thresholds"),Limits)||!C->TryGetObjectField(TEXT("controls"),Controls))return ComparisonFailure(Out,TEXT("Need fixed ROIs, explicit alignment/thresholds/controls and 4..12 phase pairs."));
 const TCHAR* Names[]={TEXT("extent_error_max"),TEXT("occupancy_error_max"),TEXT("aspect_log_error_max"),TEXT("energy_profile_error_max"),TEXT("peak_time_error_seconds_max"),TEXT("chromaticity_error_max"),TEXT("luminance_error_max"),TEXT("clipped_fraction_error_max")};
 double L[8];for(int32 I=0;I<8;++I)if(!Number(*Limits,Names[I],L[I],0,I==2?4:I==4?10:I==5?2:1))return ComparisonFailure(Out,TEXT("Every numeric comparison tolerance must be explicit, finite and within documented limits."));
 const TArray<TSharedPtr<FJsonValue>>* Frames=nullptr;if(!Captures[int32(CaptureIndex)]||!Captures[int32(CaptureIndex)]->TryGetArrayField(TEXT("frames"),Frames))return ComparisonFailure(Out,TEXT("Capture frames unavailable."));
 bool Registered=Flag(*Controls,TEXT("matched_projection_and_scale")),ColorControls=Flag(*Controls,TEXT("matched_exposure_and_display_transform"));
 TSet<FString> Phases;TSet<int32> Seen;TArray<FSample> Refs,Caps;TArray<double> Times;TArray<TSharedPtr<FJsonValue>> Rows;
 double Last=-DBL_MAX,MaxRef=0,MaxCap=0;int64 RemainingPixels=100663296;bool Clipped=false;int32 Nonempty=0,LastPhase=-1;
 double ExtentError=0,OccupancyError=0,AspectError=0,ChromaError=0,ValueError=0,ClipError=0;bool EmptyMismatch=false;
 const double Deadline=FPlatformTime::Seconds()+8;
 for(const auto& Value:*Pairs)
 {
  if(FPlatformTime::Seconds()>Deadline)return ComparisonFailure(Out,TEXT("Visual comparison exceeded eight-second processing budget."));
  auto P=Value.IsValid()&&Value->Type==EJson::Object?Value->AsObject():nullptr;FString Phase,Expected,Observed,Interpretation,RefPath,RefBg,CapBg;double FrameIndex,RefAge,CapAge;
  if(!Text(P,TEXT("phase"),Phase)||!Text(P,TEXT("expected"),Expected)||!Text(P,TEXT("observed"),Observed)||!Text(P,TEXT("interpretation"),Interpretation)
  ||(Interpretation!=TEXT("observed")&&Interpretation!=TEXT("inferred"))
  ||!Number(P,TEXT("frame_index"),FrameIndex,0,Frames->Num()-1)||FrameIndex!=FMath::FloorToDouble(FrameIndex)||Seen.Contains(int32(FrameIndex))
  ||!Number(P,TEXT("reference_age_seconds"),RefAge,0,3600)||!Text(P,TEXT("reference_image"),RefPath)||!Text(P,TEXT("reference_background"),RefBg)||!Text(P,TEXT("capture_background"),CapBg))return ComparisonFailure(Out,TEXT("Invalid phase pair, repeated frame, missing observation/provenance or PNG path."));
  if(Phase!=TEXT("onset")&&Phase!=TEXT("peak")&&Phase!=TEXT("travel")&&Phase!=TEXT("decay"))return ComparisonFailure(Out,TEXT("Phase must be onset/peak/travel/decay."));
  const int32 PhaseOrder=Phase==TEXT("onset")?0:Phase==TEXT("peak")?1:Phase==TEXT("travel")?2:3;
  if(PhaseOrder<LastPhase)return ComparisonFailure(Out,TEXT("Phases must follow onset, peak, travel, decay order."));LastPhase=PhaseOrder;
  auto F=(*Frames)[int32(FrameIndex)].IsValid()&&(*Frames)[int32(FrameIndex)]->Type==EJson::Object?(*Frames)[int32(FrameIndex)]->AsObject():nullptr;FString CapPath,CapHash;
  if(!Number(F,TEXT("simulation_age"),CapAge,0,3600)||!Text(F,TEXT("file_path"),CapPath)||!Text(F,TEXT("png_sha256"),CapHash))return ComparisonFailure(Out,TEXT("Missing measured capture age/image/hash."));
  const double Time=CapAge-CapOnset;
  if(Time<=Last||FMath::Abs(Time-(RefAge-RefOnset))>Tolerance)return ComparisonFailure(Out,TEXT("Pairs must increase in aligned age; no time warping. Negative aligned pre-roll ages are allowed."));
  Seen.Add(int32(FrameIndex));Phases.Add(Phase);Last=Time;
  VFXForgeReviewPng::FDecoded Images[4];const FString Paths[]={RefPath,RefBg,CapPath,CapBg};auto Identity=MakeShared<FJsonObject>();
  const TCHAR* Roles[]={TEXT("reference"),TEXT("reference_background"),TEXT("capture"),TEXT("capture_background")};
  const TCHAR* ExpectedHashes[]={TEXT("reference_png_sha256"),TEXT("reference_background_sha256"),nullptr,TEXT("capture_background_sha256")};
  for(int32 I=0;I<4;++I)
  {
   bool Exceeded=false;if(!FPaths::IsRelative(Paths[I])&&Paths[I].EndsWith(TEXT(".png"),ESearchCase::IgnoreCase)
    &&VFXForgeReviewPng::Decode(Paths[I],Images[I],Exceeded,RemainingPixels))
   {RemainingPixels-=int64(Images[I].Width)*Images[I].Height;auto Id=MakeShared<FJsonObject>();Id->SetStringField(TEXT("path"),Paths[I]);Id->SetStringField(TEXT("sha256"),Images[I].EncodedSHA256);Identity->SetObjectField(Roles[I],Id);}
   else return ComparisonFailure(Out,TEXT("Missing/invalid/oversized absolute PNG or decoded pixel budget exceeded."));
   if(ExpectedHashes[I]){FString ExpectedHash;if(!Text(P,ExpectedHashes[I],ExpectedHash)||!ExpectedHash.Equals(Images[I].EncodedSHA256,ESearchCase::IgnoreCase))return ComparisonFailure(Out,TEXT("Reference/control PNG hash missing or stale; refresh the declared evidence deliberately."));}
  }
  if(!Images[2].EncodedSHA256.Equals(CapHash,ESearchCase::IgnoreCase))return ComparisonFailure(Out,TEXT("Capture hash changed during measurement; recapture."));
  FSample R,S;if(!Sample(Images[0],Images[1],RefR,Threshold,R)||!Sample(Images[2],Images[3],CapR,Threshold,S))return ComparisonFailure(Out,TEXT("Need opaque 8-bit sRGB PNG pairs of identical dimensions, valid fixed ROIs."));
  if(FPlatformTime::Seconds()>Deadline)return ComparisonFailure(Out,TEXT("Visual comparison exceeded eight-second processing budget."));
  Clipped|=R.TouchesBorder||S.TouchesBorder;EmptyMismatch|=R.Empty!=S.Empty;
  ExtentError=FMath::Max(ExtentError,FMath::Max(FMath::Abs(R.Width-S.Width),FMath::Abs(R.Height-S.Height)));OccupancyError=FMath::Max(OccupancyError,FMath::Abs(R.Occupancy-S.Occupancy));
  if(!R.Empty&&!S.Empty){++Nonempty;AspectError=FMath::Max(AspectError,FMath::Abs(FMath::Loge(R.Aspect/S.Aspect)));ChromaError=FMath::Max(ChromaError,FMath::Abs(R.Chroma.X-S.Chroma.X)+FMath::Abs(R.Chroma.Y-S.Chroma.Y)+FMath::Abs(R.Chroma.Z-S.Chroma.Z));ValueError=FMath::Max(ValueError,FMath::Abs(R.MeanValue-S.MeanValue));ClipError=FMath::Max(ClipError,FMath::Abs(R.ClippedFraction-S.ClippedFraction));}
  MaxRef=FMath::Max(MaxRef,R.Energy);MaxCap=FMath::Max(MaxCap,S.Energy);Refs.Add(R);Caps.Add(S);Times.Add(Time);
  auto Row=MakeShared<FJsonObject>();Row->SetStringField(TEXT("phase"),Phase);Row->SetNumberField(TEXT("aligned_age_seconds"),Time);Row->SetNumberField(TEXT("frame_index"),FrameIndex);Row->SetStringField(TEXT("expected"),Expected);Row->SetStringField(TEXT("observed"),Observed);Row->SetStringField(TEXT("interpretation"),Interpretation);Row->SetObjectField(TEXT("image_identities"),Identity);Row->SetObjectField(TEXT("reference"),Values(R));Row->SetObjectField(TEXT("capture"),Values(S));Rows.Add(MakeShared<FJsonValueObject>(Row));
 }
 if(Phases.Num()!=4)return ComparisonFailure(Out,TEXT("All four phases onset/peak/travel/decay must be represented."));
 const bool HasEnergy=MaxRef>0&&MaxCap>0;double ProfileError=0;int32 RefPeak=0,CapPeak=0;
 for(int32 I=0;I<Refs.Num();++I){if(Refs[I].Energy>Refs[RefPeak].Energy)RefPeak=I;if(Caps[I].Energy>Caps[CapPeak].Energy)CapPeak=I;if(HasEnergy)ProfileError=FMath::Max(ProfileError,FMath::Abs(Refs[I].Energy/MaxRef-Caps[I].Energy/MaxCap));}
 const double PeakError=FMath::Abs(Times[RefPeak]-Times[CapPeak]);
 // Boundary maxima cannot establish that the peak was captured. Tied peaks remain ambiguous.
 int32 RefTies=0,CapTies=0;for(int32 I=0;I<Refs.Num();++I){if(FMath::IsNearlyEqual(Refs[I].Energy,MaxRef,1.e-8))++RefTies;if(FMath::IsNearlyEqual(Caps[I].Energy,MaxCap,1.e-8))++CapTies;}
 const bool TimingKnown=Registered&&HasEnergy&&Times[0]<=Tolerance&&RefPeak>0&&RefPeak<Refs.Num()-1&&CapPeak>0&&CapPeak<Caps.Num()-1&&RefTies==1&&CapTies==1&&Rows[RefPeak]->AsObject()->GetStringField(TEXT("phase"))==TEXT("peak");
 const bool ShapeKnown=Registered&&!Clipped&&Nonempty>=2,ColorKnown=ColorControls&&Registered&&!Clipped&&Nonempty>=2;
 const bool ShapeBad=EmptyMismatch||ExtentError>L[0]||OccupancyError>L[1]||AspectError>L[2];
 const bool TimingBad=ProfileError>L[3]||PeakError>L[4];const bool ColorBad=ChromaError>L[5]||ValueError>L[6]||ClipError>L[7];
 // Keep the declared target stable across a caller's repair chain. This is a digest pin,
 // not authentication of the brief, authorship, iteration number or human approval.
 FString Target;auto Pin=[&](const FString& S){Target+=FString::Printf(TEXT("%d:"),S.Len())+S;};
 for(double V:{CaptureIndex,RefOnset,CapOnset,Tolerance,Threshold,double(RefR.Min.X),double(RefR.Min.Y),double(RefR.Width()),double(RefR.Height()),double(CapR.Min.X),double(CapR.Min.Y),double(CapR.Width()),double(CapR.Height()),double(Registered),double(ColorControls)})Pin(FString::Printf(TEXT("%.17g"),V));
 for(double V:L)Pin(FString::Printf(TEXT("%.17g"),V));
 for(const auto& V:*Pairs){auto P=V->AsObject();for(const TCHAR* Key:{TEXT("phase"),TEXT("expected"),TEXT("interpretation"),TEXT("reference_png_sha256"),TEXT("reference_background_sha256")})Pin(P->GetStringField(Key));Pin(FString::Printf(TEXT("%.17g"),P->GetNumberField(TEXT("reference_age_seconds"))));Pin(FString::Printf(TEXT("%.17g"),P->GetNumberField(TEXT("frame_index"))));}
 FTCHARToUTF8 Bytes(*Target);TArray<uint8> Digest;auto Crypto=IPlatformCrypto::Get().CreateContext();
 if(!Crypto||!Crypto->CalcSHA256(MakeArrayView(reinterpret_cast<const uint8*>(Bytes.Get()),Bytes.Length()),Digest)||Digest.Num()!=32)return ComparisonFailure(Out,TEXT("Cannot hash visual target contract."));
 const FString TargetHash=BytesToHex(Digest.GetData(),Digest.Num()).ToLower();FString ExpectedTarget;double RepairIteration=0;Input->TryGetNumberField(TEXT("repair_iteration"),RepairIteration);
 const bool TargetPinned=C->TryGetStringField(TEXT("target_contract_sha256"),ExpectedTarget)&&ExpectedTarget.Equals(TargetHash,ESearchCase::IgnoreCase);
 const bool StableTarget=RepairIteration==0&&!C->HasField(TEXT("target_contract_sha256"))?true:TargetPinned;
 Out->SetStringField(TEXT("target_contract_sha256"),TargetHash);Out->SetBoolField(TEXT("repair_target_consistent"),StableTarget);
 Out->SetStringField(TEXT("target_pin_scope"),TEXT("Repairs 1..3 must pin the previous review target hash. Missing or changed target cannot complete. Caller may still restart a chain; no authenticated global attempt budget."));
 Out->SetObjectField(TEXT("silhouette"),Category(!ShapeKnown?TEXT("unknown"):ShapeBad?TEXT("warn"):TEXT("pass"),!ShapeKnown?TEXT("Registration unconfirmed, ROI clipped, or insufficient nonempty pairs."):TEXT("2D extent, occupancy and aspect checked against explicit tolerances; topology remains visually reviewed.")));
 Out->SetObjectField(TEXT("timing"),Category(!TimingKnown?TEXT("unknown"):TimingBad?TEXT("warn"):TEXT("pass"),!TimingKnown?TEXT("Need confirmed registration and a unique interior sampled energy peak in both sequences."):TEXT("Aligned sampled energy profile and sampled peak checked; subframe timing/flicker not certified.")));
 Out->SetObjectField(TEXT("color_contrast"),Category(!ColorKnown?TEXT("unknown"):ColorBad?TEXT("warn"):TEXT("pass"),!ColorKnown?TEXT("Need caller-confirmed matched exposure/display transform, unclipped ROIs and nonempty pairs."):TEXT("Display-image delta RGB chromaticity, foreground value and clipping checked; not HDR/material color recovery.")));
 auto Metrics=MakeShared<FJsonObject>();Metrics->SetNumberField(TEXT("extent_error"),ExtentError);Metrics->SetNumberField(TEXT("occupancy_error"),OccupancyError);Metrics->SetNumberField(TEXT("aspect_log_error"),AspectError);Metrics->SetNumberField(TEXT("energy_profile_error"),ProfileError);Metrics->SetNumberField(TEXT("sampled_peak_time_error_seconds"),PeakError);Metrics->SetNumberField(TEXT("chromaticity_error"),ChromaError);Metrics->SetNumberField(TEXT("luminance_error"),ValueError);Metrics->SetNumberField(TEXT("clipped_fraction_error"),ClipError);
 Out->SetObjectField(TEXT("metrics"),Metrics);Out->SetObjectField(TEXT("thresholds"),*Limits);Out->SetObjectField(TEXT("contract"),C);Out->SetArrayField(TEXT("pairs"),Rows);
 const bool Bad=(ShapeKnown&&ShapeBad)||(TimingKnown&&TimingBad)||(ColorKnown&&ColorBad);
 Out->SetBoolField(TEXT("has_failure"),Bad);Out->SetBoolField(TEXT("complete"),StableTarget&&ShapeKnown&&TimingKnown&&ColorKnown&&!Bad);return true;
}

void VFXForgeVisualComparison::Apply(const TSharedPtr<FJsonObject>& Comparison,TSharedPtr<FJsonObject>& Art)
{
 const bool LegacyComplete=Flag(Art,TEXT("rubric_evidence_complete"));const bool Complete=Flag(Comparison,TEXT("complete"));const bool Bad=Flag(Comparison,TEXT("has_failure"));
 const bool ExistingFailure=Art->GetStringField(TEXT("art_review_status"))==TEXT("needs_repair");
 const bool Ready=LegacyComplete&&Complete&&!ExistingFailure&&Flag(Art,TEXT("texture_artifact_evidence_complete"));Art->SetObjectField(TEXT("visual_comparison"),Comparison);Art->SetBoolField(TEXT("handoff_ready"),Ready);
 Art->SetStringField(TEXT("art_review_status"),Bad||ExistingFailure?TEXT("needs_repair"):Ready?TEXT("ready_for_human_review"):TEXT("incomplete_evidence"));
 Art->SetStringField(TEXT("next_action"),Bad||ExistingFailure?(Art->GetNumberField(TEXT("repair_iteration"))>=3?TEXT("Stop automatic repairs; report evidence and ask for art direction."):TEXT("Repair one failed causal group, recapture and compare again.")):Ready?TEXT("Request human art review; measured proxy pass is not visual approval."):TEXT("Complete phase comparison and missing evidence; do not claim art passed."));
}
