#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "VFXForgeReviewGate.h"
#include "VFXForgeReviewLabBridge.h"
#include "VFXForgeReviewSweep.h"
#include "VFXForgeCaptureNaming.h"
#include "VFXForgeNiagaraExtendedAudit.h"
#include "VFXForgeNiagaraPolicyTools.h"
#include "VFXForgeNiagaraStackIssues.h"
#include "VFXForgeNiagaraInspection.h"
#include "VFXForgeNiagaraModuleInputOperations.h"
#include "VFXForgeAssetRegistryToolset.h"
#include "VFXForgeToolRegistry.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraRendererProperties.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/ObjectRedirector.h"
#include "AssetRegistry/AssetRegistryModule.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReviewGateModesTest,"VFXForge.ReviewGate.ModesAndViews",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReviewGateModesTest::RunTest(const FString&)
{
 auto Stack=MakeShared<FJsonObject>();Stack->SetBoolField(TEXT("complete"),true);Stack->SetArrayField(TEXT("issues"),{});
 FJsonObject Report;TestTrue(TEXT("Clean enforce allows"),VFXForgeReviewGate::Evaluate(Stack,true,true,Report));
 auto Issue=MakeShared<FJsonObject>();Issue->SetStringField(TEXT("severity"),TEXT("error"));Stack->SetArrayField(TEXT("issues"),{MakeShared<FJsonValueObject>(Issue)});
 TestTrue(TEXT("Error warns by default"),VFXForgeReviewGate::Evaluate(Stack,true,false,Report));TestEqual(TEXT("Error counted"),Report.GetNumberField(TEXT("stack_errors")),1.0);
 TestFalse(TEXT("Error enforce blocks"),VFXForgeReviewGate::Evaluate(Stack,true,true,Report));TestEqual(TEXT("Does not dismiss"),Stack->GetArrayField(TEXT("issues")).Num(),1);
 Issue->SetStringField(TEXT("severity"),TEXT("warning"));TestTrue(TEXT("Warnings enforce are visible, not errors"),VFXForgeReviewGate::Evaluate(Stack,true,true,Report));TestEqual(TEXT("Warning counted"),Report.GetNumberField(TEXT("stack_warnings")),1.0);
 TestFalse(TEXT("Incomplete enforce blocks"),VFXForgeReviewGate::Evaluate(nullptr,false,true,Report));TestTrue(TEXT("Incomplete warn retains evidence"),VFXForgeReviewGate::Evaluate(nullptr,false,false,Report));
 const FString Config=FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/ReviewGate/04_Profile.json");
 FFileHelper::SaveStringToFile(TEXT("{\"schema_version\":1,\"mode\":\"enforce\"}"),*Config);TestTrue(TEXT("Explicit owner profile enables enforcement"),VFXForgeReviewGate::Enforce(Config));
 FFileHelper::SaveStringToFile(TEXT("{\"mode\":\"enforce\"}"),*Config);TestFalse(TEXT("Invalid profile never enables enforcement"),VFXForgeReviewGate::Enforce(Config));
 TestFalse(TEXT("Missing profile warns"),VFXForgeReviewGate::Enforce(Config+TEXT(".missing")));
 VFXForgeReviewSweep::FPlan Plan;FString Error;TestTrue(TEXT("Preset parses"),VFXForgeReviewSweep::Parse(MakeShared<FJsonObject>(),Plan,Error));
 TestTrue(TEXT("Preset front side top"),Plan.Views==TArray<FString>{TEXT("front"),TEXT("side"),TEXT("top_down")});
 TestTrue(TEXT("Front and side exactly orthogonal"),FMath::IsNearlyZero(FVector::DotProduct(VFXForgeReviewSweep::ViewDirection(TEXT("front")),VFXForgeReviewSweep::ViewDirection(TEXT("side")))));
 TestTrue(TEXT("Top is vertical"),VFXForgeReviewSweep::ViewDirection(TEXT("top_down"))==FVector::UpVector);
 VFXForgeCaptureNaming::FReservation Reservation;const FString Root=FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/ReviewGate/05_Naming");
 if(!TestTrue(TEXT("One group reservation"),Reservation.Acquire(Root,TEXT("GateFixture"),TEXT("MultiView"))))return false;
 Reservation.SetViews(Plan.Views);TestTrue(TEXT("Group index commits"),Reservation.Finish(TEXT("completed"),TEXT("capture.json")));
 const FString ViewDir=FPaths::ProjectSavedDir()/TEXT("Forge/Effects/GateFixture/Captures/01_MultiView/front");IFileManager::Get().MakeDirectory(*ViewDir,true);
 FString Canonical;TestTrue(TEXT("Canonical child view accepted"),VFXForgeCaptureNaming::CanonicalCaptureDirectory(ViewDir,Canonical));
 TestFalse(TEXT("Unknown child rejected"),VFXForgeCaptureNaming::CanonicalCaptureDirectory(FPaths::ProjectSavedDir()/TEXT("Forge/Effects/GateFixture/Captures/01_MultiView/other"),Canonical));
 FVFXForgeToolRegistry Registry;Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString&,const FString&,const FString&,TSharedPtr<FJsonObject>&){return true;}));VFXForgeReviewLabBridge::RegisterTools(Registry);auto Push=MakeShared<FJsonObject>();Push->SetStringField(TEXT("capture_id"),TEXT("no-capture"));Push->SetStringField(TEXT("effect_id"),TEXT("no-effect"));Push->SetStringField(TEXT("sequence_name"),TEXT("03 · Front"));Push->SetNumberField(TEXT("expected_revision"),1);TSharedPtr<FJsonObject> PushResult;
 TestFalse(TEXT("No HTTP publication without explicit opt-in"),Registry.ExecuteTool(TEXT("VFXReview"),TEXT("push_review_lab_capture"),Push,PushResult));TestEqual(TEXT("Approval refusal happens before any HTTP/scope lookup"),PushResult->GetStringField(TEXT("error_code")),FString(TEXT("REVIEW_HTTP_APPROVAL_REQUIRED")));
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReviewGateInputClassificationTest,"VFXForge.ReviewGate.InputEvidence",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReviewGateInputClassificationTest::RunTest(const FString&)
{
 using O=TSharedPtr<FJsonObject>;using A=TArray<TSharedPtr<FJsonValue>>;
 auto Input=MakeShared<FJsonObject>();Input->SetStringField(TEXT("name"),TEXT("Module.Scale Factor"));Input->SetBoolField(TEXT("is_module_input"),true);Input->SetBoolField(TEXT("is_hidden"),true);Input->SetBoolField(TEXT("has_override_pin"),true);
 auto Source=MakeShared<FJsonObject>();Source->SetStringField(TEXT("parameter_name"),TEXT("User.Dead"));Source->SetStringField(TEXT("kind"),TEXT("linked_parameter"));Input->SetObjectField(TEXT("source_tree"),Source);
 auto M=MakeShared<FJsonObject>();M->SetStringField(TEXT("function_name"),TEXT("ScaleSpriteSize"));M->SetBoolField(TEXT("enabled"),true);M->SetArrayField(TEXT("inputs"),{MakeShared<FJsonValueObject>(Input)});
 auto ST=MakeShared<FJsonObject>();ST->SetArrayField(TEXT("modules"),{MakeShared<FJsonValueObject>(M)});auto E=MakeShared<FJsonObject>();E->SetStringField(TEXT("name"),TEXT("Fixture"));E->SetBoolField(TEXT("enabled"),true);E->SetArrayField(TEXT("stages"),{MakeShared<FJsonValueObject>(ST)});
 auto Raw=MakeShared<FJsonObject>();Raw->SetBoolField(TEXT("success"),true);Raw->SetArrayField(TEXT("emitters"),{MakeShared<FJsonValueObject>(E)});
 A Checks;auto Run=[&](){Checks.Reset();VFXForgeNiagaraExtendedAudit::AnalyzeInputs(Raw,nullptr,{TEXT("User.Dead")},.15,Checks);};
 auto Has=[&](const TCHAR* Check,const TCHAR* Status){return Checks.ContainsByPredicate([&](const auto& V){return V->AsObject()->GetStringField(TEXT("check"))==Check&&V->AsObject()->GetStringField(TEXT("status"))==Status;});};
 Run();TestTrue(TEXT("Hidden authored control warns"),Has(TEXT("dead_authored_input"),TEXT("warn")));TestTrue(TEXT("Only dead consumer warns"),Has(TEXT("dead_user_parameter"),TEXT("warn")));
 Input->SetBoolField(TEXT("is_hidden"),false);Input->SetBoolField(TEXT("is_collapsed_in_stack"),true);Run();TestTrue(TEXT("Collapsed active input is not dead"),Has(TEXT("dead_authored_input"),TEXT("pass")));TestTrue(TEXT("Live user parameter passes"),Has(TEXT("dead_user_parameter"),TEXT("pass")));
 Raw->SetBoolField(TEXT("modules_truncated"),true);Input->SetObjectField(TEXT("source_tree"),MakeShared<FJsonObject>());Run();TestTrue(TEXT("Truncated reads unknown, not dead"),Has(TEXT("dead_user_parameter"),TEXT("unknown")));
 Raw->SetBoolField(TEXT("modules_truncated"),false);M->SetStringField(TEXT("script_path"),TEXT("/Niagara/Modules/Spawn/Velocity/AddVelocity.AddVelocity"));
 O Range;FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(TEXT("{\"kind\":\"range\",\"min\":{\"x\":-1500,\"y\":-150,\"z\":60},\"max\":{\"x\":1500,\"y\":150,\"z\":2000}}")),Range);Input->SetObjectField(TEXT("resolution"),Range);
 Checks.Reset();VFXForgeNiagaraExtendedAudit::AnalyzeInputs(Raw,Raw,{},.15,Checks);TestTrue(TEXT("300 over3000 resolved axis span warns"),Has(TEXT("spread_anisotropy"),TEXT("warn")));
 Range->GetObjectField(TEXT("max"))->SetNumberField(TEXT("y"),1500);Range->GetObjectField(TEXT("min"))->SetNumberField(TEXT("y"),-1500);
 Checks.Reset();VFXForgeNiagaraExtendedAudit::AnalyzeInputs(Raw,Raw,{},.15,Checks);TestTrue(TEXT("Volumetric bounds pass configured ratio check"),Has(TEXT("spread_anisotropy"),TEXT("pass")));
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReviewGateRegistryEvidenceTest,"VFXForge.ReviewGate.RegistryEvidence",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReviewGateRegistryEvidenceTest::RunTest(const FString&)
{
 if(!FPaths::ProjectDir().Contains(TEXT("VFXForgeBlueprint_UE583_20261009")))return false;
 FString Root;for(int32 I=1;I<100;++I){Root=FString::Printf(TEXT("/Game/BlueprintLab/Effects/ReviewGateRegistry/%02d_Fixture"),I);if(!IFileManager::Get().DirectoryExists(*FPackageName::LongPackageNameToFilename(Root)))break;}
 auto* System=NewObject<UNiagaraSystem>(CreatePackage(*(Root/TEXT("NS_Registry"))),TEXT("NS_Registry"),RF_Public|RF_Standalone);
 UNiagaraSystemFactoryNew::InitializeSystem(System,true);System->RequestCompile(false);System->WaitForCompilationComplete(false,false);
 auto Save=[](UObject* Object){FSavePackageArgs Args;Args.TopLevelFlags=RF_Public|RF_Standalone;Args.SaveFlags=SAVE_NoError;const FString File=FPackageName::LongPackageNameToFilename(Object->GetOutermost()->GetName(),FPackageName::GetAssetPackageExtension());IFileManager::Get().MakeDirectory(*FPaths::GetPath(File),true);const bool OK=UPackage::SavePackage(Object->GetOutermost(),Object,*File,Args);FAssetRegistryModule::AssetCreated(Object);FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get().ScanFilesSynchronous({File},true);return OK;};
 if(!Save(System))return false;
 FVFXForgeToolRegistry Registry;FVFXForgeAssetRegistryToolset AR;AR.RegisterTools(Registry);VFXForgeNiagaraPolicyTools::Register(Registry);
 auto Request=MakeShared<FJsonObject>();Request->SetStringField(TEXT("asset_path"),System->GetPathName());Request->SetStringField(TEXT("effect_root"),Root);TSharedPtr<FJsonObject> Report;
 Registry.ExecuteTool(TEXT("Niagara"),TEXT("audit_niagara_system_checklist"),Request,Report);
 VFXForgeCaptureNaming::SaveJson(FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/ReviewGate/16_RegistryAudit.json"),Report.ToSharedRef());
 auto Has=[&](const TCHAR* Check,const TCHAR* Status,const FString& Asset=FString()){return Report->GetArrayField(TEXT("checks")).ContainsByPredicate([&](const auto& V){const auto J=V->AsObject();FString Path;J->TryGetStringField(TEXT("asset_path"),Path);return J->GetStringField(TEXT("check"))==Check&&J->GetStringField(TEXT("status"))==Status&&(Asset.IsEmpty()||Path==Asset);});};
 // Factory SystemState is a real /Niagara dependency, not an effect-owned asset.
 TestTrue(TEXT("Factory external module dependency listed"),Has(TEXT("external_dependency"),TEXT("warn")));
 auto CleanClosure=MakeShared<FJsonObject>();CleanClosure->SetStringField(TEXT("asset_path"),TEXT("/Engine/BasicShapes/Cube.Cube"));CleanClosure->SetArrayField(TEXT("allowed_roots"),{MakeShared<FJsonValueString>(TEXT("/Engine")),MakeShared<FJsonValueString>(TEXT("/Script"))});TSharedPtr<FJsonObject> CleanResult;
 TestTrue(TEXT("Clean closure executes"),Registry.ExecuteTool(TEXT("AssetRegistry"),TEXT("audit_asset_dependency_closure"),CleanClosure,CleanResult));TestTrue(TEXT("Allowed closure negative control has no external dependency"),CleanResult->GetBoolField(TEXT("clean")));
 TestTrue(TEXT("Zero referencer system reported"),Has(TEXT("orphan_effect_asset"),TEXT("warn"),System->GetPathName()));
 auto* Ref=NewObject<UObjectRedirector>(CreatePackage(*(Root/TEXT("RegistryReference"))),TEXT("RegistryReference"),RF_Public|RF_Standalone);Ref->DestinationObject=System;if(!Save(Ref))return false;
 Registry.ExecuteTool(TEXT("Niagara"),TEXT("audit_niagara_system_checklist"),Request,Report);
 TestFalse(TEXT("Referenced system is not an orphan"),Has(TEXT("orphan_effect_asset"),TEXT("warn"),System->GetPathName()));
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReviewGateRealFixturesTest,"VFXForge.ReviewGate.RealSparkFixtures",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FReviewGateRealFixturesTest::RunTest(const FString&)
{
 if(!FPaths::ProjectDir().Contains(TEXT("VFXForgeBlueprint_UE583_20261009"))){AddError(TEXT("Lab fixtures only"));return false;}
 FString FixtureRoot;for(int32 I=1;I<100;++I){FixtureRoot=FString::Printf(TEXT("/Game/BlueprintLab/Effects/ReviewGate/%02d_Fixtures"),I);if(!IFileManager::Get().DirectoryExists(*FPackageName::LongPackageNameToFilename(FixtureRoot)))break;}
 FVFXForgeToolRegistry Registry;FVFXForgeAssetRegistryToolset AR;AR.RegisterTools(Registry);VFXForgeNiagaraPolicyTools::Register(Registry);
 auto Has=[](const TSharedPtr<FJsonObject>& Report,const TCHAR* Check,const TCHAR* Status,const FString& Match=FString())
 {return Report->GetArrayField(TEXT("checks")).ContainsByPredicate([&](const auto& V){const auto J=V->AsObject();FString Text;FJsonSerializer::Serialize(J.ToSharedRef(),TJsonWriterFactory<>::Create(&Text));return J->GetStringField(TEXT("check"))==Check&&J->GetStringField(TEXT("status"))==Status&&(Match.IsEmpty()||Text.Contains(Match));});};
 for(const FString Name:{TEXT("NS_Spark_Burst_AGY"),TEXT("NS_Spark_Impact")})
 {
  const FString SourcePath=TEXT("/Game/TechLab/Effects/Spark/")+Name+TEXT(".")+Name;
  auto* Source=LoadObject<UNiagaraSystem>(nullptr,*SourcePath);if(!TestNotNull(TEXT("Required source lab copy loaded"),Source))return false;
  const FString Folder=FixtureRoot/Name;
  auto* Copy=DuplicateObject<UNiagaraSystem>(Source,CreatePackage(*(Folder/Name)),*Name);if(!Copy)return false;
  if(Name==TEXT("NS_Spark_Impact"))
  {
   auto Original=MakeShared<FJsonObject>();Original->SetStringField(TEXT("asset_path"),Copy->GetPathName());TSharedPtr<FJsonObject> Before;
   Registry.ExecuteTool(TEXT("Niagara"),TEXT("audit_niagara_system_checklist"),Original,Before);
   TestTrue(TEXT("Mixed mode: Embers live ConeAngle consumer prevents false dead warning"),Has(Before,TEXT("dead_user_parameter"),TEXT("pass"),TEXT("User.ConeAngle")));
   TestTrue(TEXT("Mixed mode: Embers live Direction consumer prevents false dead warning"),Has(Before,TEXT("dead_user_parameter"),TEXT("pass"),TEXT("User.Direction")));
   auto Linear=MakeShared<FJsonObject>();Linear->SetStringField(TEXT("asset_path"),Copy->GetPathName());Linear->SetStringField(TEXT("emitter_name"),TEXT("Embers"));Linear->SetStringField(TEXT("stage"),TEXT("ParticleSpawn"));Linear->SetStringField(TEXT("module_name"),TEXT("AddVelocity"));Linear->SetStringField(TEXT("input_name"),TEXT("Velocity Mode"));Linear->SetStringField(TEXT("input_type"),TEXT("enum"));Linear->SetStringField(TEXT("value"),TEXT("NewEnumerator0"));Linear->SetBoolField(TEXT("save_asset"),false);
   TSharedPtr<FJsonObject> Result;if(!TestTrue(TEXT("Only lab copy remaining cone consumer switched to Linear"),FVFXForgeNiagaraModuleInputOperations::SetModuleInput(Linear,Result)))return false;
  }
  FSavePackageArgs Save;Save.TopLevelFlags=RF_Public|RF_Standalone;Save.SaveFlags=SAVE_NoError;
  const FString File=FPackageName::LongPackageNameToFilename(Copy->GetOutermost()->GetName(),FPackageName::GetAssetPackageExtension());IFileManager::Get().MakeDirectory(*FPaths::GetPath(File),true);
  if(!TestTrue(TEXT("Persist only owned lab copy"),UPackage::SavePackage(Copy->GetOutermost(),Copy,*File,Save)))return false;
  FAssetRegistryModule::AssetCreated(Copy);const bool Dirty=Copy->GetOutermost()->IsDirty();
  FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get().ScanFilesSynchronous({File},true);
  auto Request=MakeShared<FJsonObject>();Request->SetStringField(TEXT("asset_path"),Copy->GetPathName());Request->SetStringField(TEXT("effect_root"),TEXT("/Game/BlueprintLab/Effects/ReviewGate"));
  TSharedPtr<FJsonObject> Report;TestTrue(TEXT("Real fixture audit executes"),Registry.ExecuteTool(TEXT("Niagara"),TEXT("audit_niagara_system_checklist"),Request,Report));
  TestEqual(TEXT("Read preserves dirty state"),Copy->GetOutermost()->IsDirty(),Dirty);VFXForgeCaptureNaming::SaveJson(FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/ReviewGate/06_")+Name+TEXT(".json"),Report.ToSharedRef());
  FVFXForgeNiagaraInspection::FModuleInputQuery Q;Q.AssetPath=Copy->GetPathName();Q.MaxInputsPerModule=200;Q.MaxModules=500;TSharedPtr<FJsonObject> Raw;FVFXForgeNiagaraInspection::ReadModuleInputs(Q,Raw);if(Raw)VFXForgeCaptureNaming::SaveJson(FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/ReviewGate/06_")+Name+TEXT("_Inputs.json"),Raw.ToSharedRef());
  TSharedPtr<FJsonObject> Stack;TestTrue(TEXT("Real fixture native stack inspected"),VFXForgeNiagaraStackIssues::Read(Request,Stack));VFXForgeCaptureNaming::SaveJson(FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/ReviewGate/06_")+Name+TEXT("_Stack.json"),Stack.ToSharedRef());
  bool Errors=false,Secondary=false;for(const auto& V:Stack->GetArrayField(TEXT("issues"))){const auto J=V->AsObject();if(J->GetStringField(TEXT("severity"))==TEXT("error")){Errors=true;FString Text;FJsonSerializer::Serialize(J.ToSharedRef(),TJsonWriterFactory<>::Create(&Text));Secondary|=Text.Contains(TEXT("SecondarySparks"))&&Text.Contains(TEXT("Spawn"));}}
  if(Name.EndsWith(TEXT("AGY")))
  {
   FJsonObject Gate;TestTrue(TEXT("Real error fixture permitted with warning"),VFXForgeReviewGate::Evaluate(Stack,true,false,Gate));TestFalse(TEXT("Real error fixture blocked with enforce"),VFXForgeReviewGate::Evaluate(Stack,true,true,Gate));
   TestTrue(TEXT("SecondarySparks missing spawn dependency is native error"),Secondary);
   TestTrue(TEXT("Disabled Light renderer is found"),Has(Report,TEXT("silent_emitter"),TEXT("warn"),TEXT("Light")));
   for(auto& H:Copy->GetEmitterHandles())if(H.GetName()==TEXT("Light"))if(auto* D=H.GetInstance().GetEmitterData())
   {
    TArray<bool> States;for(auto* R:D->GetRenderers()){States.Add(R->GetIsEnabled());R->SetIsEnabled(true);}
    TSharedPtr<FJsonObject> Enabled;Registry.ExecuteTool(TEXT("Niagara"),TEXT("audit_niagara_system_checklist"),Request,Enabled);
    TestFalse(TEXT("Enabled Light renderer negative control no silent warning"),Has(Enabled,TEXT("silent_emitter"),TEXT("warn"),TEXT("Light")));
    for(int32 I=0;I<States.Num();++I)D->GetRenderers()[I]->SetIsEnabled(States[I]);
   }
   TestTrue(TEXT("Authored dead Scale Factor curve found"),Has(Report,TEXT("dead_authored_input"),TEXT("warn"),TEXT("Scale Factor")));
   TestTrue(TEXT("Flat velocity interval warns"),Has(Report,TEXT("spread_anisotropy"),TEXT("warn")));
   TestTrue(TEXT("NiagaraExamples external dependency listed"),Has(Report,TEXT("external_dependency"),TEXT("warn"),TEXT("/Game/NiagaraExamples")));
  }
  else
  {
   TestFalse(TEXT("Impact has no native stack error"),Errors);
   for(const TCHAR* P:{TEXT("ConeAngle"),TEXT("Direction"),TEXT("SpeedMin"),TEXT("SpeedMax")})TestTrue(FString(TEXT("Linear mode dead parameter "))+P,Has(Report,TEXT("dead_user_parameter"),TEXT("warn"),P));
  }
 }
 return true;
}
#endif
