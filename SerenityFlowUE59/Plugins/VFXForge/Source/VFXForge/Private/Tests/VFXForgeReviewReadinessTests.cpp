#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "VFXForgeReviewReadiness.h"
#include "VFXForgeVFXReviewToolset.h"
#include "VFXForgeNiagaraToolset.h"
#include "VFXForgeKnowledgeGateway.h"
#include "VFXForgeToolRegistry.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraEmitter.h"
#include "NiagaraRendererProperties.h"
#include "NiagaraLightRendererProperties.h"
#include "NiagaraEditorUtilities.h"
#include "VFXForgeNiagaraStackIssues.h"
#include "VFXForgeArtReview.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Misc/PackageName.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "SourceArt/VFXForgeSourceArtGate.h"
#include "Serialization/JsonSerializer.h"
namespace {
TSharedPtr<FJsonObject> Vec(double X,double Y,double Z){auto J=MakeShared<FJsonObject>();J->SetNumberField(TEXT("x"),X);J->SetNumberField(TEXT("y"),Y);J->SetNumberField(TEXT("z"),Z);return J;}
struct FReadyFixture{
 TSharedPtr<FJsonObject> Contract=MakeShared<FJsonObject>(),Layer=MakeShared<FJsonObject>(),Analysis=MakeShared<FJsonObject>(),Inventory=MakeShared<FJsonObject>(),Emitter=MakeShared<FJsonObject>(),Diagnostics=MakeShared<FJsonObject>(),Art=MakeShared<FJsonObject>();
 FReadyFixture(){
  const FString Id=TEXT("11111111222222223333333344444444");
  Layer->SetStringField(TEXT("role_id"),TEXT("source_light"));Layer->SetStringField(TEXT("emitter_handle_id"),Id);Layer->SetStringField(TEXT("provenance"),TEXT("user_stated"));Layer->SetStringField(TEXT("birth_trigger"),TEXT("onset"));
  Layer->SetStringField(TEXT("renderer_type"),TEXT("light"));Layer->SetBoolField(TEXT("allow_light"),true);Layer->SetStringField(TEXT("expected"),TEXT("One source light at head; no sparkle light."));
  auto Position=MakeShared<FJsonObject>();Position->SetStringField(TEXT("space"),TEXT("simulation"));Position->SetStringField(TEXT("parameter_owner"),TEXT("User.SpawnHeight"));Position->SetStringField(TEXT("expected"),TEXT("Cone head"));Layer->SetObjectField(TEXT("position"),Position);
  Layer->SetArrayField(TEXT("evidence_refs"),{MakeShared<FJsonValueString>(TEXT("user brief"))});
  Contract->SetNumberField(TEXT("schema_version"),1);Contract->SetStringField(TEXT("unlisted_light_emitters"),TEXT("forbid"));Contract->SetArrayField(TEXT("layers"),{MakeShared<FJsonValueObject>(Layer)});
  Analysis->SetStringField(TEXT("status"),TEXT("approved"));Analysis->SetObjectField(TEXT("layer_contract"),Contract);
  Emitter->SetStringField(TEXT("handle_id"),Id);Emitter->SetBoolField(TEXT("enabled"),true);
  auto Light=MakeShared<FJsonObject>();Light->SetStringField(TEXT("class"),TEXT("NiagaraLightRendererProperties"));Light->SetBoolField(TEXT("enabled"),true);Emitter->SetArrayField(TEXT("renderers"),{MakeShared<FJsonValueObject>(Light)});
  Emitter->SetArrayField(TEXT("event_handlers"),{});
  auto Module=MakeShared<FJsonObject>();Module->SetBoolField(TEXT("enabled"),true);Module->SetStringField(TEXT("script_path"),TEXT("/Niagara/Modules/Emitter/SpawnBurst_Instantaneous.SpawnBurst_Instantaneous"));
  auto Stage=MakeShared<FJsonObject>();Stage->SetArrayField(TEXT("modules"),{MakeShared<FJsonValueObject>(Module)});Emitter->SetArrayField(TEXT("stages"),{MakeShared<FJsonValueObject>(Stage)});
  Inventory->SetArrayField(TEXT("emitters"),{MakeShared<FJsonValueObject>(Emitter)});
  Diagnostics->SetBoolField(TEXT("technical_validation_passed"),true);Art->SetBoolField(TEXT("handoff_ready"),true);
 }
 bool Run(bool Enforce,TSharedPtr<FJsonObject>& Out){return VFXForgeReviewReadiness::Evaluate(Analysis,Inventory,Diagnostics,Art,Enforce,Out);}
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReadyContractTest,"VFXForge.ReviewReadiness.ContractAndSourceLight",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReadyContractTest::RunTest(const FString&){
 FReadyFixture F;FString Error;TSharedPtr<FJsonObject> Out;
 TestTrue(TEXT("Valid v1 contract"),VFXForgeReviewReadiness::ValidateContract(F.Contract,Error));
 F.Run(false,Out);TestTrue(TEXT("Source light evidence coverage ready"),Out->GetBoolField(TEXT("handoff_ready")));
 TestFalse(TEXT("No production readiness inferred"),Out->GetBoolField(TEXT("production_ready")));
 F.Contract->SetStringField(TEXT("unlisted_light_emitters"),TEXT("unknown"));F.Run(false,Out);TestFalse(TEXT("Unknown light policy never passes intent"),Out->GetBoolField(TEXT("handoff_ready")));F.Contract->SetStringField(TEXT("unlisted_light_emitters"),TEXT("forbid"));
 TestEqual(TEXT("No timings inferred"),Out->GetObjectField(TEXT("categories"))->GetObjectField(TEXT("performance"))->GetStringField(TEXT("status")),FString(TEXT("unknown")));
 auto Extra=MakeShared<FJsonObject>();Extra->SetStringField(TEXT("handle_id"),TEXT("AAAAAAAA222222223333333344444444"));Extra->SetBoolField(TEXT("enabled"),true);Extra->SetArrayField(TEXT("renderers"),F.Emitter->GetArrayField(TEXT("renderers")));
 F.Inventory->SetArrayField(TEXT("emitters"),{MakeShared<FJsonValueObject>(F.Emitter),MakeShared<FJsonValueObject>(Extra)});
 TestTrue(TEXT("Warn mode does not block"),F.Run(false,Out));TestFalse(TEXT("Unlisted collision light not ready"),Out->GetBoolField(TEXT("handoff_ready")));
 TestFalse(TEXT("Explicit enforce blocks violation"),F.Run(true,Out));TestTrue(TEXT("Blocking receipt"),Out->GetBoolField(TEXT("blocking")));
 F.Inventory->SetArrayField(TEXT("emitters"),{MakeShared<FJsonValueObject>(F.Emitter)});F.Layer->SetBoolField(TEXT("allow_light"),false);F.Run(false,Out);TestFalse(TEXT("Forbidden role light detected"),Out->GetBoolField(TEXT("handoff_ready")));
 F.Layer->SetBoolField(TEXT("allow_light"),true);F.Layer->SetStringField(TEXT("provenance"),TEXT("inferred"));F.Run(false,Out);TestFalse(TEXT("Inference not confirmed intent"),Out->GetBoolField(TEXT("handoff_ready")));
 F.Layer->SetStringField(TEXT("provenance"),TEXT("user_stated"));F.Analysis->SetStringField(TEXT("status"),TEXT("draft"));F.Run(false,Out);TestFalse(TEXT("Draft contract not ready"),Out->GetBoolField(TEXT("handoff_ready")));
 F.Analysis->SetStringField(TEXT("status"),TEXT("approved"));F.Emitter->SetArrayField(TEXT("renderers"),{});F.Run(false,Out);TestFalse(TEXT("Missing required light detected"),Out->GetBoolField(TEXT("handoff_ready")));
 F.Contract->SetArrayField(TEXT("layers"),{MakeShared<FJsonValueObject>(F.Layer),MakeShared<FJsonValueObject>(F.Layer)});TestFalse(TEXT("Duplicate role/handle rejected"),VFXForgeReviewReadiness::ValidateContract(F.Contract,Error));
 F.Contract->SetArrayField(TEXT("layers"),{MakeShared<FJsonValueObject>(F.Layer)});F.Layer->SetStringField(TEXT("birth_trigger"),TEXT("collision"));TestFalse(TEXT("Event source cannot be guessed"),VFXForgeReviewReadiness::ValidateContract(F.Contract,Error));
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReadyGeometryTest,"VFXForge.ReviewReadiness.CameraGeometry",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReadyGeometryTest::RunTest(const FString&){
 auto Input=MakeShared<FJsonObject>(),Axes=MakeShared<FJsonObject>();Axes->SetObjectField(TEXT("front"),Vec(0,-1,0));Axes->SetObjectField(TEXT("side"),Vec(-1,0,0));Axes->SetObjectField(TEXT("up"),Vec(0,0,1));Input->SetObjectField(TEXT("effect_axes"),Axes);
 TArray<TSharedPtr<FJsonObject>> C;
 for(auto Direction:{Vec(0,-100,0),Vec(-100,0,0),Vec(0,0,100)}){auto J=MakeShared<FJsonObject>();J->SetStringField(TEXT("camera_mode"),TEXT("explicit"));J->SetStringField(TEXT("camera_view"),TEXT("fake"));J->SetObjectField(TEXT("camera_location"),Direction);J->SetObjectField(TEXT("look_at_location"),Vec(0,0,0));C.Add(J);}
 TestTrue(TEXT("Three explicit poses, not labels, cover axes"),VFXForgeReviewReadiness::CameraCoverage(Input,C));
 TestFalse(TEXT("Explicit axes missing is unknown"),VFXForgeReviewReadiness::CameraCoverage(MakeShared<FJsonObject>(),C));
 auto Malformed=MakeShared<FJsonObject>();Malformed->SetArrayField(TEXT("effect_axes"),{});TestFalse(TEXT("Malformed axes cannot silently default"),VFXForgeReviewReadiness::CameraCoverage(Malformed,C));
 C[1]->SetObjectField(TEXT("camera_location"),Vec(0,-100,0));TestFalse(TEXT("Relabelled duplicate camera rejected"),VFXForgeReviewReadiness::CameraCoverage(Input,C));C[1]->SetObjectField(TEXT("camera_location"),Vec(-100,0,0));
 Axes->SetObjectField(TEXT("side"),Vec(0,-1,0));TestFalse(TEXT("Nonorthogonal axes rejected"),VFXForgeReviewReadiness::CameraCoverage(Input,C));Axes->SetObjectField(TEXT("side"),Vec(-1,0,0));
 C[2]->SetObjectField(TEXT("camera_location"),Vec(0,0,0));TestFalse(TEXT("Degenerate pose rejected"),VFXForgeReviewReadiness::CameraCoverage(Input,C));
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReadyTechnicalTest,"VFXForge.ReviewReadiness.WarningAndMissingEvidence",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReadyTechnicalTest::RunTest(const FString&){
 FReadyFixture F;TSharedPtr<FJsonObject> Out;
 auto Stack=MakeShared<FJsonObject>(),Warning=MakeShared<FJsonObject>();Stack->SetBoolField(TEXT("complete"),true);Warning->SetStringField(TEXT("severity"),TEXT("warning"));Stack->SetArrayField(TEXT("issues"),{MakeShared<FJsonValueObject>(Warning)});
 F.Diagnostics->SetBoolField(TEXT("compile_healthy"),true);F.Diagnostics->SetNumberField(TEXT("warning_script_count"),0);VFXForgeNiagaraStackIssues::AppendValidationSummary(*F.Diagnostics,Stack,true);
 F.Run(false,Out);TestFalse(TEXT("Warning-only diagnostics cannot pass readiness"),Out->GetBoolField(TEXT("handoff_ready")));
 F.Diagnostics->SetBoolField(TEXT("technical_validation_passed"),true);F.Art.Reset();F.Run(false,Out);TestFalse(TEXT("Compile without art evidence never ready"),Out->GetBoolField(TEXT("handoff_ready")));
 F.Analysis.Reset();TestTrue(TEXT("Legacy missing contract remains warn"),F.Run(false,Out));
 const FString Config=FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/01_AgentFxReview/readiness_policy.json");
 IFileManager::Get().MakeDirectory(*FPaths::GetPath(Config),true);
 FFileHelper::SaveStringToFile(TEXT("{\"schema_version\":1,\"mode\":\"enforce\"}"),*Config);TestFalse(TEXT("Stack enforcement does not imply readiness enforcement"),VFXForgeReviewReadiness::Enforce(Config));
 FFileHelper::SaveStringToFile(TEXT("{\"schema_version\":1,\"readiness_mode\":\"enforce\"}"),*Config);TestTrue(TEXT("Owner readiness opt-in"),VFXForgeReviewReadiness::Enforce(Config));
 IFileManager::Get().Delete(*Config);
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReadyNativeTest,"VFXForge.ReviewReadiness.NativeDispatchReadOnly",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReadyNativeTest::RunTest(const FString&){
 auto* Factory=NewObject<UNiagaraSystemFactoryNew>();auto* System=Cast<UNiagaraSystem>(static_cast<UFactory*>(Factory)->FactoryCreateNew(UNiagaraSystem::StaticClass(),GetTransientPackage(),MakeUniqueObjectName(GetTransientPackage(),UNiagaraSystem::StaticClass(),TEXT("ReadyFixture")),RF_Transient,nullptr,GWarn));
 if(!TestNotNull(TEXT("Native RAM system"),System))return false;
 const bool Dirty=System->GetOutermost()->IsDirty();const int32 Emitters=System->GetEmitterHandles().Num();
 FVFXForgeToolRegistry Registry;FVFXForgeVFXReviewToolset Review;FVFXForgeNiagaraToolset Niagara;Review.RegisterTools(Registry);Niagara.RegisterTools(Registry);
 auto Input=MakeShared<FJsonObject>();Input->SetStringField(TEXT("asset_path"),System->GetPathName());TSharedPtr<FJsonObject> Out;
 TestTrue(TEXT("Readiness callable without mutation approval"),Registry.ExecuteTool(TEXT("VFXReview"),TEXT("check_vfx_review_ready"),Input,Out));
 if(!Out)return false;
 TestTrue(TEXT("Read-only declared"),Out->GetBoolField(TEXT("read_only")));TestFalse(TEXT("No brief or images not ready"),Out->GetBoolField(TEXT("handoff_ready")));
 TestEqual(TEXT("Source emitter count preserved"),System->GetEmitterHandles().Num(),Emitters);TestEqual(TEXT("Dirty state preserved"),System->GetOutermost()->IsDirty(),Dirty);
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReadyNativeLightTest,"VFXForge.ReviewReadiness.NativeLightIntent",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReadyNativeLightTest::RunTest(const FString&){
 auto* System=NewObject<UNiagaraSystem>(GetTransientPackage(),NAME_None,RF_Transient);
 UNiagaraSystemFactoryNew::InitializeSystem(System,true);
 auto* Source=NewObject<UNiagaraEmitter>(GetTransientPackage(),NAME_None,RF_Transient);
 UNiagaraEmitterFactoryNew::InitializeEmitter(Source,true);
 auto* Light=NewObject<UNiagaraLightRendererProperties>(Source);Source->AddRenderer(Light,Source->GetExposedVersion().VersionGuid);
 const FGuid Id=FNiagaraEditorUtilities::AddEmitterToSystem(*System,*Source,Source->GetExposedVersion().VersionGuid,true);
 System->RequestCompile(false,nullptr,nullptr);System->WaitForCompilationComplete(false,false);
 FVFXForgeToolRegistry Registry;FVFXForgeNiagaraToolset Niagara;Niagara.RegisterTools(Registry);
 auto Request=MakeShared<FJsonObject>();Request->SetStringField(TEXT("asset_path"),System->GetPathName());TSharedPtr<FJsonObject> Inventory,Out;
 if(!TestTrue(TEXT("Native emitter inventory"),Registry.ExecuteTool(TEXT("Niagara"),TEXT("inspect_niagara_system"),Request,Inventory)))return false;
 FReadyFixture F;F.Layer->SetStringField(TEXT("emitter_handle_id"),Id.ToString(EGuidFormats::Digits));F.Layer->SetStringField(TEXT("birth_trigger"),TEXT("continuous"));
 VFXForgeReviewReadiness::Evaluate(F.Analysis,Inventory,F.Diagnostics,F.Art,false,Out);
 TestEqual(TEXT("Native source light is covered"),Out->GetObjectField(TEXT("categories"))->GetObjectField(TEXT("intent_coverage"))->GetStringField(TEXT("status")),FString(TEXT("pass")));
 FNiagaraEditorUtilities::AddEmitterToSystem(*System,*Source,Source->GetExposedVersion().VersionGuid,true);
 System->RequestCompile(false,nullptr,nullptr);System->WaitForCompilationComplete(false,false);
 if(!TestTrue(TEXT("Native extra light inventory"),Registry.ExecuteTool(TEXT("Niagara"),TEXT("inspect_niagara_system"),Request,Inventory)))return false;
 VFXForgeReviewReadiness::Evaluate(F.Analysis,Inventory,F.Diagnostics,F.Art,false,Out);
 TestEqual(TEXT("Real extra light emitter violates source-only contract"),Out->GetObjectField(TEXT("categories"))->GetObjectField(TEXT("intent_coverage"))->GetStringField(TEXT("status")),FString(TEXT("warn")));
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReadyPilotTest,"VFXForge.ReviewReadiness.LandingPilotReadOnly",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReadyPilotTest::RunTest(const FString&){
 FString Root;
 if(!FParse::Value(FCommandLine::Get(),TEXT("ForgeReadinessPilotRoot="),Root)){AddInfo(TEXT("Pilot not requested; requires an explicit Saved-only asset copy."));return true;}
 Root=FPaths::ConvertRelativePathToFull(Root);FPaths::NormalizeDirectoryName(Root);
 FString Saved=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir());FPaths::NormalizeDirectoryName(Saved);
 if(!TestTrue(TEXT("Pilot must be a lab Saved copy, never production"),FPaths::IsUnderDirectory(Root,Saved)))return false;
 const FString Mount=TEXT("/Game/TechLab/Effects/Spark/");
 FPackageName::RegisterMountPoint(Mount,Root/TEXT(""));
 ON_SCOPE_EXIT{FPackageName::UnRegisterMountPoint(Mount,Root/TEXT(""));};
 FString Physical;if(!TestTrue(TEXT("Pilot resolves staged copy"),FPackageName::TryConvertLongPackageNameToFilename(Mount+TEXT("NS_Landing_Sparks"),Physical,TEXT(".uasset"))&&FPaths::IsUnderDirectory(Physical,Root)))return false;
 VFXForgeSourceArt::FFailure Failure;FString Before,After;
 if(!TestTrue(TEXT("Hash pilot copy"),VFXForgeSourceArt::HashFile(Physical,Before,Failure)))return false;
 auto* System=LoadObject<UNiagaraSystem>(nullptr,*(Mount+TEXT("NS_Landing_Sparks.NS_Landing_Sparks")));
 if(!TestNotNull(TEXT("Landing Sparks copy loaded"),System))return false;
 System->WaitForCompilationComplete(false,false);
 const bool Dirty=System->GetOutermost()->IsDirty();const int32 Count=System->GetEmitterHandles().Num();
 FVFXForgeToolRegistry Registry;FVFXForgeNiagaraToolset Niagara;FVFXForgeVFXReviewToolset Review;Niagara.RegisterTools(Registry);Review.RegisterTools(Registry);
 auto Input=MakeShared<FJsonObject>();Input->SetStringField(TEXT("asset_path"),System->GetPathName());TSharedPtr<FJsonObject> Inventory,Diag,Out;
 if(!TestTrue(TEXT("Inspect actual staged Landing Sparks"),Registry.ExecuteTool(TEXT("Niagara"),TEXT("inspect_niagara_system"),Input,Inventory)))return false;
 FString LightId;int32 Lights=0;
 for(const auto& E:Inventory->GetArrayField(TEXT("emitters"))){const auto J=E->AsObject();for(const auto& R:J->GetArrayField(TEXT("renderers"))){const auto K=R->AsObject();
  if(K->GetStringField(TEXT("class"))==TEXT("NiagaraLightRendererProperties")&&K->GetBoolField(TEXT("enabled"))){++Lights;LightId=J->GetStringField(TEXT("handle_id"));}}}
 if(!TestEqual(TEXT("Current user source-only design has one light renderer"),Lights,1))return false;
 FReadyFixture F;F.Layer->SetStringField(TEXT("emitter_handle_id"),LightId);
 if(!TestTrue(TEXT("Native compile diagnostics"),FVFXForgeVFXReviewToolset::ReadCompileDiagnostics(Input,Diag)))return false;
 VFXForgeReviewReadiness::Evaluate(F.Analysis,Inventory,Diag,nullptr,false,Out);
 TestEqual(TEXT("Actual source light intent covered"),Out->GetObjectField(TEXT("categories"))->GetObjectField(TEXT("intent_coverage"))->GetStringField(TEXT("status")),FString(TEXT("pass")));
 TestFalse(TEXT("No fresh art evidence, no handoff pass"),Out->GetBoolField(TEXT("handoff_ready")));
 TestTrue(TEXT("Actual system dispatched read-only"),Registry.ExecuteTool(TEXT("VFXReview"),TEXT("check_vfx_review_ready"),Input,Out));
 TestTrue(TEXT("Pilot retains source emitter count"),System->GetEmitterHandles().Num()==Count);
 TestEqual(TEXT("Pilot retains dirty state"),System->GetOutermost()->IsDirty(),Dirty);
 TestTrue(TEXT("Pilot bytes unchanged"),VFXForgeSourceArt::HashFile(Physical,After,Failure)&&Before==After);
 FString Report;FJsonSerializer::Serialize(Out.ToSharedRef(),TJsonWriterFactory<>::Create(&Report));
 FFileHelper::SaveStringToFile(Report,*(FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/01_AgentFxReview/pilot_readiness.json")));
 return true;
}

#endif

