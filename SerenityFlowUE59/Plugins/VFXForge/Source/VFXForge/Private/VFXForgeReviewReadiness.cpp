#include "VFXForgeReviewReadiness.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "HAL/FileManager.h"

namespace {
bool Text(const TSharedPtr<FJsonObject>& O,const TCHAR* K,FString& V){return O&&O->TryGetStringField(K,V)&&!V.TrimStartAndEnd().IsEmpty()&&V.Len()<=2048;}
bool Flag(const TSharedPtr<FJsonObject>& O,const TCHAR* K){bool B=false;return O&&O->TryGetBoolField(K,B)&&B;}
bool Vector(const TSharedPtr<FJsonObject>& O,const TCHAR* K,FVector& V){
 const TSharedPtr<FJsonObject>* P=nullptr;double X=0,Y=0,Z=0;
 if(!O||!O->TryGetObjectField(K,P)||!(*P)->TryGetNumberField(TEXT("x"),X)||!(*P)->TryGetNumberField(TEXT("y"),Y)||!(*P)->TryGetNumberField(TEXT("z"),Z)||!FMath::IsFinite(X)||!FMath::IsFinite(Y)||!FMath::IsFinite(Z))return false;
 V=FVector(X,Y,Z);return true;
}
bool Strings(const TSharedPtr<FJsonObject>& O,const TCHAR* K,bool Required){
 const TArray<TSharedPtr<FJsonValue>>* A=nullptr;
 if(!O->HasField(K))return !Required;
 if(!O->TryGetArrayField(K,A)||A->Num()>24||(Required&&A->IsEmpty()))return false;
 for(const auto& I:*A){FString S;if(!I||!I->TryGetString(S)||S.TrimStartAndEnd().IsEmpty()||S.Len()>2048)return false;}return true;
}
TSharedPtr<FJsonObject> Row(const FString& Status,const FString& Reason){
 auto R=MakeShared<FJsonObject>();R->SetStringField(TEXT("status"),Status);R->SetStringField(TEXT("reason"),Reason);return R;
}
}
bool VFXForgeReviewReadiness::ValidateContract(const TSharedPtr<FJsonObject>& C,FString& Error){
 Error.Reset();double Version=0;const TArray<TSharedPtr<FJsonValue>>* Layers=nullptr;FString Policy;
 auto Bad=[&](const TCHAR* S){Error=S;return false;};
 if(!C||!C->TryGetNumberField(TEXT("schema_version"),Version)||Version!=1
  ||!C->TryGetArrayField(TEXT("layers"),Layers)||Layers->IsEmpty()||Layers->Num()>32
  ||!Text(C,TEXT("unlisted_light_emitters"),Policy)||(Policy!=TEXT("forbid")&&Policy!=TEXT("unknown")))return Bad(TEXT("layer_contract v1 requires 1..32 layers and unlisted_light_emitters=forbid|unknown."));
 TSet<FString> Roles,Emitters;
 for(const auto& Value:*Layers){
  const auto L=Value.IsValid()&&Value->Type==EJson::Object?Value->AsObject():nullptr;FString Role,Id,Provenance,Birth,Expected,Renderer;bool Light=false;FGuid Guid;
  if(!Text(L,TEXT("role_id"),Role)||!Text(L,TEXT("emitter_handle_id"),Id)||!FGuid::Parse(Id,Guid)
   ||Roles.Contains(Role)||Emitters.Contains(Guid.ToString(EGuidFormats::Digits))
   ||!Text(L,TEXT("provenance"),Provenance)||!TSet<FString>{TEXT("user_stated"),TEXT("inferred"),TEXT("unresolved")}.Contains(Provenance)
   ||!Text(L,TEXT("birth_trigger"),Birth)||!TSet<FString>{TEXT("onset"),TEXT("collision"),TEXT("death"),TEXT("continuous"),TEXT("unspecified")}.Contains(Birth)
   ||!L->TryGetBoolField(TEXT("allow_light"),Light)||!Text(L,TEXT("expected"),Expected)
   ||!Text(L,TEXT("renderer_type"),Renderer)||!TSet<FString>{TEXT("light"),TEXT("sprite"),TEXT("mesh"),TEXT("ribbon"),TEXT("any")}.Contains(Renderer)
   ||!Strings(L,TEXT("forbidden_changes"),false)||!Strings(L,TEXT("protected_choices"),false)||!Strings(L,TEXT("evidence_refs"),true))return Bad(TEXT("Each layer requires unique role/GUID, renderer_type, provenance, birth_trigger, allow_light, expected and evidence_refs; text arrays are bounded."));
  const TSharedPtr<FJsonObject>* Position=nullptr;FString Space,Owner,PositionExpected;
  if(!L->TryGetObjectField(TEXT("position"),Position)||!Text(*Position,TEXT("space"),Space)
   ||!TSet<FString>{TEXT("world"),TEXT("simulation"),TEXT("local"),TEXT("unknown")}.Contains(Space)
   ||!Text(*Position,TEXT("parameter_owner"),Owner)||!Text(*Position,TEXT("expected"),PositionExpected))return Bad(TEXT("Each layer needs position {space,parameter_owner,expected}; unknown is explicit."));
  if(Birth==TEXT("collision")||Birth==TEXT("death")){FString Source,Event;FGuid SourceId;
   if(!Text(L,TEXT("source_emitter_handle_id"),Source)||!FGuid::Parse(Source,SourceId)||!Text(L,TEXT("source_event"),Event))return Bad(TEXT("Event layers require explicit source emitter GUID and event name."));}
  const TArray<TSharedPtr<FJsonValue>>* Phases=nullptr;
  if(L->HasField(TEXT("phase_expectations"))){
   if(!L->TryGetArrayField(TEXT("phase_expectations"),Phases)||Phases->Num()>16)return Bad(TEXT("phase_expectations must be a bounded array."));
   for(const auto& P:*Phases){auto J=P.IsValid()&&P->Type==EJson::Object?P->AsObject():nullptr;double Start=0,End=0;FString Expect;
    if(!J||!J->TryGetNumberField(TEXT("start_seconds"),Start)||!J->TryGetNumberField(TEXT("end_seconds"),End)||!FMath::IsFinite(Start)||!FMath::IsFinite(End)||Start<0||End<Start||End>60||!Text(J,TEXT("expected"),Expect))return Bad(TEXT("Phase requires finite ordered ages0..60 and expected text."));}
  }
  Roles.Add(Role);Emitters.Add(Guid.ToString(EGuidFormats::Digits));
 }
 return true;
}
bool VFXForgeReviewReadiness::CameraCoverage(const TSharedPtr<FJsonObject>& Input,const TArray<TSharedPtr<FJsonObject>>& Captures){
 if(Captures.Num()!=3)return false;
 FVector Front(0,-1,0),Side(-1,0,0),Up(0,0,1);
 const TSharedPtr<FJsonObject>* Axes=nullptr;const bool ExplicitAxes=Input&&Input->TryGetObjectField(TEXT("effect_axes"),Axes);
 if(Input&&Input->HasField(TEXT("effect_axes"))&&!ExplicitAxes)return false;
 if(ExplicitAxes&&(!Vector(*Axes,TEXT("front"),Front)||!Vector(*Axes,TEXT("side"),Side)||!Vector(*Axes,TEXT("up"),Up)))return false;
 if(Front.IsNearlyZero()||Side.IsNearlyZero()||Up.IsNearlyZero())return false;
 Front.Normalize();Side.Normalize();Up.Normalize();
 if(FMath::Abs(FVector::DotProduct(Front,Side))>.01||FMath::Abs(FVector::DotProduct(Front,Up))>.01||FMath::Abs(FVector::DotProduct(Side,Up))>.01)return false;
 TSet<int32> Views;
 for(const auto& C:Captures){
  FString Mode;if(!Text(C,TEXT("camera_mode"),Mode)||(Mode!=TEXT("bounds")&&Mode!=TEXT("explicit"))||(!ExplicitAxes&&Mode==TEXT("explicit")))return false;
  FVector Camera,Focus;if(!Vector(C,TEXT("camera_location"),Camera)||!Vector(C,TEXT("look_at_location"),Focus)||(Camera-Focus).IsNearlyZero())return false;
  const FVector Direction=(Camera-Focus).GetSafeNormal();int32 Match=INDEX_NONE;
  const FVector Directions[]={Front,Side,Up};
  for(int32 I=0;I<3;++I)if(FVector::DotProduct(Direction,Directions[I])>=FMath::Cos(FMath::DegreesToRadians(10.0)))Match=I;
  if(Match==INDEX_NONE||Views.Contains(Match))return false;Views.Add(Match);
 }
 return Views.Num()==3;
}
bool VFXForgeReviewReadiness::Evaluate(const TSharedPtr<FJsonObject>& Analysis,const TSharedPtr<FJsonObject>& Inventory,const TSharedPtr<FJsonObject>& Diagnostics,const TSharedPtr<FJsonObject>& Art,bool Enforced,TSharedPtr<FJsonObject>& Out){
 auto Categories=MakeShared<FJsonObject>();const bool Technical=Flag(Diagnostics,TEXT("technical_validation_passed"));
 Categories->SetObjectField(TEXT("technical"),Row(Technical?TEXT("pass"):TEXT("warn"),Technical?TEXT("Current compile and complete native stack checks passed."):TEXT("Current technical evidence missing or failed.")));
 const TSharedPtr<FJsonObject>* C=nullptr;FString Error,IntentStatus=TEXT("unknown"),IntentReason=TEXT("No persisted layer contract; legacy workflow remains available.");
 TArray<TSharedPtr<FJsonValue>> Checks;
 FString AnalysisStatus;
 if(Analysis&&Text(Analysis,TEXT("status"),AnalysisStatus)&&AnalysisStatus==TEXT("approved")&&Analysis->TryGetObjectField(TEXT("layer_contract"),C)){
  if(!ValidateContract(*C,Error)){IntentStatus=TEXT("warn");IntentReason=Error;}
  else{
   const TArray<TSharedPtr<FJsonValue>>* Emitters=nullptr;
   if(Inventory&&Inventory->TryGetArrayField(TEXT("emitters"),Emitters)&&!Flag(Inventory,TEXT("emitters_truncated"))){
    IntentStatus=TEXT("pass");IntentReason=TEXT("Authored emitter/light/birth coverage checked; position and art expectations remain caller-reviewed, not runtime verified.");
    TSet<FString> Listed;
    for(const auto& Value:(*C)->GetArrayField(TEXT("layers"))){
     auto L=Value->AsObject();FGuid Id;FGuid::Parse(L->GetStringField(TEXT("emitter_handle_id")),Id);Listed.Add(Id.ToString(EGuidFormats::Digits));
     TSharedPtr<FJsonObject> Found;
     for(const auto& E:*Emitters){if(!E.IsValid()||E->Type!=EJson::Object)continue;auto J=E->AsObject();FString S;FGuid Other;if(Text(J,TEXT("handle_id"),S)&&FGuid::Parse(S,Other)&&Other==Id)Found=J;}
     bool Valid=Found.IsValid();FString Reason=Valid?TEXT("Authored role resolved."):TEXT("Emitter handle missing.");
     if(Found){
      bool Enabled=false;Valid &= Found->TryGetBoolField(TEXT("enabled"),Enabled)&&Enabled;
      const TArray<TSharedPtr<FJsonValue>>* Renderers=nullptr;if(!Found->TryGetArrayField(TEXT("renderers"),Renderers))Valid=false;
      bool RendererMatched=L->GetStringField(TEXT("renderer_type"))==TEXT("any");
      if(Renderers)for(const auto& R:*Renderers){auto J=R.IsValid()&&R->Type==EJson::Object?R->AsObject():nullptr;FString Class;
       if(!J||!Text(J,TEXT("class"),Class)){Valid=false;continue;}
       const FString ExpectedClass=TEXT("Niagara")+L->GetStringField(TEXT("renderer_type")).Left(1).ToUpper()+L->GetStringField(TEXT("renderer_type")).Mid(1)+TEXT("RendererProperties");
       RendererMatched|=Flag(J,TEXT("enabled"))&&Class==ExpectedClass;
       if(Flag(J,TEXT("enabled"))&&Class==TEXT("NiagaraLightRendererProperties")&&!L->GetBoolField(TEXT("allow_light"))){Valid=false;Reason=TEXT("Light renderer violates role.");}}
      if(!RendererMatched){Valid=false;Reason=TEXT("Required renderer type missing.");}
      const FString Birth=L->GetStringField(TEXT("birth_trigger"));const TArray<TSharedPtr<FJsonValue>>* Handlers=nullptr;
      if(!Found->TryGetArrayField(TEXT("event_handlers"),Handlers))Valid=false;
      else if(Birth==TEXT("collision")||Birth==TEXT("death")){bool Match=false;FGuid Expected;FGuid::Parse(L->GetStringField(TEXT("source_emitter_handle_id")),Expected);
       for(const auto& H:*Handlers){auto J=H.IsValid()&&H->Type==EJson::Object?H->AsObject():nullptr;FString Source,Event;FGuid Actual;
        Match|=J&&Text(J,TEXT("source_emitter_id"),Source)&&FGuid::Parse(Source,Actual)&&Actual==Expected&&Text(J,TEXT("source_event"),Event)&&Event==L->GetStringField(TEXT("source_event"));}
       Valid &= Match;if(!Match)Reason=TEXT("Expected event source/trigger missing.");}
      else if(Birth==TEXT("onset")||Birth==TEXT("continuous")){
       bool Spawn=false;const TArray<TSharedPtr<FJsonValue>>* Stages=nullptr;
       if(Found->TryGetArrayField(TEXT("stages"),Stages))for(const auto& S:*Stages){auto J=S.IsValid()&&S->Type==EJson::Object?S->AsObject():nullptr;const TArray<TSharedPtr<FJsonValue>>* Modules=nullptr;
        if(J&&J->TryGetArrayField(TEXT("modules"),Modules))for(const auto& M:*Modules){auto K=M.IsValid()&&M->Type==EJson::Object?M->AsObject():nullptr;FString Path;
         if(K&&Flag(K,TEXT("enabled"))&&Text(K,TEXT("script_path"),Path))Spawn|=Path==(Birth==TEXT("onset")?TEXT("/Niagara/Modules/Emitter/SpawnBurst_Instantaneous.SpawnBurst_Instantaneous"):TEXT("/Niagara/Modules/Emitter/SpawnRate.SpawnRate"));}}
       Valid &= Spawn&&Handlers->IsEmpty();if(!Spawn||!Handlers->IsEmpty())Reason=TEXT("Expected regular birth module missing or event births present.");}
     }
     if(L->GetStringField(TEXT("provenance"))!=TEXT("user_stated")){Valid=false;Reason=TEXT("Role intent is inferred/unresolved; not user-confirmed.");}
     if(L->GetStringField(TEXT("birth_trigger"))==TEXT("unspecified")||L->GetObjectField(TEXT("position"))->GetStringField(TEXT("space"))==TEXT("unknown")){Valid=false;Reason=TEXT("Birth or position scope unresolved.");}
     if(!Valid){IntentStatus=TEXT("warn");IntentReason=TEXT("One or more authored role checks are incomplete or violated.");}
     auto Check=Row(Valid?TEXT("pass"):TEXT("warn"),Reason);Check->SetStringField(TEXT("role_id"),L->GetStringField(TEXT("role_id")));Checks.Add(MakeShared<FJsonValueObject>(Check));
    }
    if((*C)->GetStringField(TEXT("unlisted_light_emitters"))==TEXT("unknown")&&IntentStatus==TEXT("pass")){IntentStatus=TEXT("unknown");IntentReason=TEXT("Unlisted light policy is unresolved.");}
    if((*C)->GetStringField(TEXT("unlisted_light_emitters"))==TEXT("forbid"))for(const auto& E:*Emitters){
     auto J=E.IsValid()&&E->Type==EJson::Object?E->AsObject():nullptr;FString S;FGuid Id;const TArray<TSharedPtr<FJsonValue>>* Renderers=nullptr;
     if(!J||!Flag(J,TEXT("enabled"))||!Text(J,TEXT("handle_id"),S)||!FGuid::Parse(S,Id)||Listed.Contains(Id.ToString(EGuidFormats::Digits)))continue;
     if(J->TryGetArrayField(TEXT("renderers"),Renderers))for(const auto& R:*Renderers){auto K=R.IsValid()&&R->Type==EJson::Object?R->AsObject():nullptr;FString Class;
      if(K&&Flag(K,TEXT("enabled"))&&Text(K,TEXT("class"),Class)&&Class==TEXT("NiagaraLightRendererProperties")){IntentStatus=TEXT("warn");IntentReason=TEXT("Unlisted emitter contains an active light renderer.");}}
    }
   }
  }
 }
 auto Intent=Row(IntentStatus,IntentReason);Intent->SetArrayField(TEXT("checks"),Checks);Intent->SetBoolField(TEXT("user_authorship_verified"),false);Categories->SetObjectField(TEXT("intent_coverage"),Intent);
 const bool Visual=Flag(Art,TEXT("handoff_ready"));Categories->SetObjectField(TEXT("visual_evidence"),Row(Visual?TEXT("pass"):TEXT("unknown"),Visual?TEXT("Fresh evidence checklist complete; caller critique, not aesthetic approval."):TEXT("Current complete art evidence unavailable or needs repair.")));
 Categories->SetObjectField(TEXT("runtime"),Row(TEXT("unknown"),TEXT("Live-world/cohort behavior is not certified by authored inputs or sparse captures.")));
 Categories->SetObjectField(TEXT("performance"),Row(TEXT("unknown"),TEXT("Independent compatible CPU/GPU timing receipt not implemented in this slice.")));
 Out=MakeShared<FJsonObject>();const bool Ready=Technical&&Visual&&IntentStatus==TEXT("pass");
 Out->SetBoolField(TEXT("success"),!Enforced||Ready);Out->SetBoolField(TEXT("read_only"),true);Out->SetStringField(TEXT("mode"),Enforced?TEXT("enforce"):TEXT("warn"));
 Out->SetBoolField(TEXT("blocking"),Enforced&&!Ready);Out->SetBoolField(TEXT("handoff_ready"),Ready);Out->SetBoolField(TEXT("production_ready"),false);Out->SetBoolField(TEXT("visual_approval_granted"),false);
 if(Enforced&&!Ready)Out->SetStringField(TEXT("error_code"),TEXT("REVIEW_READINESS_BLOCKED"));
 Out->SetStringField(TEXT("status"),Ready?TEXT("ready_for_human_review"):TEXT("incomplete_evidence"));Out->SetObjectField(TEXT("categories"),Categories);
 Out->SetStringField(TEXT("scope"),TEXT("Caller-declared intent and current evidence coverage. Does not prove image viewing, user approval, physical correctness or measured performance."));
 return !Enforced||Ready;
}
bool VFXForgeReviewReadiness::Enforce(const FString& File){
 const FString Path=File.IsEmpty()?FPaths::ProjectConfigDir()/TEXT("ForgeReviewGate.json"):File;
 if(IFileManager::Get().FileSize(*Path)>262144)return false;
 FString Data,Mode;double Version=0;TSharedPtr<FJsonObject> J;
 return FFileHelper::LoadFileToString(Data,*Path)&&FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Data),J)&&J&&J->TryGetNumberField(TEXT("schema_version"),Version)&&Version==1&&J->TryGetStringField(TEXT("readiness_mode"),Mode)&&Mode==TEXT("enforce");
}

