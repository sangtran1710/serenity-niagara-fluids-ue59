#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/PackageName.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEffectType.h"
#include "NiagaraScript.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeFunctionCall.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "VFXForgeNiagaraPolicyTools.h"
#include "VFXForgeNiagaraStackAccess.h"
#include "VFXForgeToolRegistry.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNiagaraPolicyAssignmentTest,"VFXForge.EffectType.SystemAssignmentChecklist",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FNiagaraPolicyAssignmentTest::RunTest(const FString&)
{
 if(!FPaths::ProjectDir().Contains(TEXT("VFXForgeBlueprint_UE583_20261009"))){AddError(TEXT("Authorized lab only"));return false;}
 FString Folder;
 for(int32 I=1;I<100;++I){Folder=FString::Printf(TEXT("/Game/BlueprintLab/Effects/PolicyProof%02d"),I);if(!IFileManager::Get().DirectoryExists(*FPackageName::LongPackageNameToFilename(Folder)))break;}
 auto* System=NewObject<UNiagaraSystem>(CreatePackage(*(Folder/TEXT("NS_PolicyProof"))),TEXT("NS_PolicyProof"),RF_Public|RF_Standalone);UNiagaraSystemFactoryNew::InitializeSystem(System,true);
 auto* Source=NewObject<UNiagaraEmitter>();UNiagaraEmitterFactoryNew::InitializeEmitter(Source,true);FNiagaraEditorUtilities::AddEmitterToSystem(*System,*Source,Source->GetExposedVersion().VersionGuid,true);
 System->RequestCompile(false);System->WaitForCompilationComplete(false,false);
 auto* Type=NewObject<UNiagaraEffectType>(CreatePackage(*(Folder/TEXT("NET_PolicyProof"))),TEXT("NET_PolicyProof"),RF_Public|RF_Standalone);
 FSavePackageArgs Args;Args.TopLevelFlags=RF_Public|RF_Standalone;Args.SaveFlags=SAVE_NoError;
 auto Save=[&](UObject* Object){const FString File=FPackageName::LongPackageNameToFilename(Object->GetOutermost()->GetName(),FPackageName::GetAssetPackageExtension());IFileManager::Get().MakeDirectory(*FPaths::GetPath(File),true);return UPackage::SavePackage(Object->GetOutermost(),Object,*File,Args);};
 if(!Save(System)||!Save(Type)){AddError(TEXT("Fixture baseline save failed"));return false;}
 FAssetRegistryModule::AssetCreated(System);FAssetRegistryModule::AssetCreated(Type);
 FVFXForgeToolRegistry Registry;VFXForgeNiagaraPolicyTools::Register(Registry);auto Input=MakeShared<FJsonObject>();TSharedPtr<FJsonObject> Out;
 Input->SetStringField(TEXT("asset_path"),System->GetPathName());Input->SetStringField(TEXT("effect_type_path"),Type->GetPathName());Input->SetStringField(TEXT("expected_effect_type_path"),TEXT(""));Input->SetStringField(TEXT("analysis_id"),TEXT("approved-owned-fixture"));Input->SetBoolField(TEXT("save_asset"),true);
 TestFalse(TEXT("Assignment refuses absent bound authoring gate"),Registry.ExecuteTool(TEXT("Niagara"),TEXT("assign_niagara_effect_type"),Input,Out));TestEqual(TEXT("Unbound gate explicit"),Out->GetStringField(TEXT("error_code")),FString(TEXT("EDIT_GATE_UNAVAILABLE")));
 bool GateCalled=false;FVFXForgeKnowledgeGateValidator Gate;Gate.BindLambda([&](const FString& ID,const FString&,const FString&,TSharedPtr<FJsonObject>&){GateCalled=true;return ID==TEXT("approved-owned-fixture");});Registry.SetKnowledgeGateValidator(Gate);
 Input->SetStringField(TEXT("analysis_id"),TEXT("unapproved"));TestFalse(TEXT("Unapproved analysis cannot assign"),Registry.ExecuteTool(TEXT("Niagara"),TEXT("assign_niagara_effect_type"),Input,Out));TestTrue(TEXT("Gate was invoked"),GateCalled);TestNull(TEXT("Rejected gate leaves type untouched"),System->GetEffectType());Input->SetStringField(TEXT("analysis_id"),TEXT("approved-owned-fixture"));
 Input->SetStringField(TEXT("expected_effect_type_path"),Type->GetPathName());TestFalse(TEXT("Expected old type guard refuses stale target"),Registry.ExecuteTool(TEXT("Niagara"),TEXT("assign_niagara_effect_type"),Input,Out));Input->SetStringField(TEXT("expected_effect_type_path"),TEXT(""));
 System->MarkPackageDirty();TestFalse(TEXT("Dirty system cannot be silently saved"),Registry.ExecuteTool(TEXT("Niagara"),TEXT("assign_niagara_effect_type"),Input,Out));System->GetOutermost()->SetDirtyFlag(false);
 if(!Registry.ExecuteTool(TEXT("Niagara"),TEXT("assign_niagara_effect_type"),Input,Out)){AddError(Out->GetStringField(TEXT("error_code")));return false;}
 TestTrue(TEXT("Native assignment readback"),System->GetEffectType()==Type);TestTrue(TEXT("Compile and save confirmed"),Out->GetBoolField(TEXT("compiled"))&&Out->GetBoolField(TEXT("saved")));TestTrue(TEXT("Recoverable baseline exists"),IFileManager::Get().FileExists(*Out->GetStringField(TEXT("backup_file"))));
 FFileHelper::SaveStringToFile(System->GetPathName()+TEXT("\n")+Type->GetPathName(),*(FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/Overnight06/01_AssignedAssets.txt")));
 auto Audit=MakeShared<FJsonObject>();Audit->SetStringField(TEXT("asset_path"),System->GetPathName());GateCalled=false;
 const bool Dirty=System->GetOutermost()->IsDirty();TestTrue(TEXT("Audit succeeds without authoring approval"),Registry.ExecuteTool(TEXT("Niagara"),TEXT("audit_niagara_system_checklist"),Audit,Out));TestFalse(TEXT("Read-only audit bypasses mutation gate"),GateCalled);TestEqual(TEXT("Audit preserves package dirty state"),System->GetOutermost()->IsDirty(),Dirty);TestFalse(TEXT("No score"),Out->HasField(TEXT("score")));
 auto Has=[&](const TCHAR* Check,const TCHAR* Status){return Out->GetArrayField(TEXT("checks")).ContainsByPredicate([&](const auto& J){return J->AsObject()->GetStringField(TEXT("check"))==Check&&J->AsObject()->GetStringField(TEXT("status"))==Status;});};
 TestTrue(TEXT("Assigned type passes"),Has(TEXT("effect_type"),TEXT("pass")));TestTrue(TEXT("Unknown role cannot claim suitable target"),Has(TEXT("sim_target"),TEXT("unknown")));
 auto Roles=MakeShared<FJsonObject>();Roles->SetStringField(System->GetEmitterHandles()[0].GetName().ToString(),TEXT("GPUCompute"));Audit->SetObjectField(TEXT("expected_sim_targets"),Roles);Registry.ExecuteTool(TEXT("Niagara"),TEXT("audit_niagara_system_checklist"),Audit,Out);TestTrue(TEXT("Declared role mismatch warns"),Has(TEXT("sim_target"),TEXT("warn")));
 Roles->SetStringField(System->GetEmitterHandles()[0].GetName().ToString(),TEXT("CPU"));Registry.ExecuteTool(TEXT("Niagara"),TEXT("audit_niagara_system_checklist"),Audit,Out);TestTrue(TEXT("Declared role match passes"),Has(TEXT("sim_target"),TEXT("pass")));
 System->bFixedBounds=true;System->SetFixedBounds(FBox(FVector(-100),FVector(100)));
 System->GetExposedParameters().AddParameter(FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(),TEXT("User.PolicyFloat")));
 Registry.ExecuteTool(TEXT("Niagara"),TEXT("audit_niagara_system_checklist"),Audit,Out);TestTrue(TEXT("Configured nonzero bounds distinguished from runtime proof"),Has(TEXT("bounds"),TEXT("pass")));TestEqual(TEXT("User parameter count observed"),Out->GetNumberField(TEXT("user_parameter_count")),1.0);TestTrue(TEXT("Epic system prefix checked"),Has(TEXT("prefix"),TEXT("pass")));
 auto* Emitter=System->GetEmitterHandles()[0].GetInstance().GetEmitterData();Emitter->bRequiresPersistentIDs=true;System->RequestCompile(true);System->WaitForCompilationComplete(false,false);
 Registry.ExecuteTool(TEXT("Niagara"),TEXT("audit_niagara_system_checklist"),Audit,Out);TestTrue(TEXT("Compiled PersistentID requirement matches enabled flag"),Has(TEXT("persistent_ids_events"),TEXT("pass")));
 Emitter->bRequiresPersistentIDs=false;
 Registry.ExecuteTool(TEXT("Niagara"),TEXT("audit_niagara_system_checklist"),Audit,Out);TestTrue(TEXT("Compiled PersistentID requirement versus disabled flag warns"),Has(TEXT("persistent_ids_events"),TEXT("warn")));
 auto* Graph=VFXForgeNiagaraStackAccess::GetGraphForSource(Emitter->GraphSource);
 auto* Native=LoadObject<UNiagaraScript>(nullptr,TEXT("/Niagara/DynamicInputs/UniformRange/V2/RandomRangeFloat.RandomRangeFloat"));
 if(!Graph||!Native)return false;auto* Deprecated=DuplicateObject<UNiagaraScript>(Native,GetTransientPackage());Deprecated->GetScriptData(Deprecated->GetExposedVersion().VersionGuid)->bDeprecated=true;
 auto* Call=NewObject<UNiagaraNodeFunctionCall>(Graph);Call->FunctionScript=Deprecated;Call->SelectedScriptVersion=Deprecated->GetExposedVersion().VersionGuid;Graph->AddNode(Call,false,false);
 Registry.ExecuteTool(TEXT("Niagara"),TEXT("audit_niagara_system_checklist"),Audit,Out);TestTrue(TEXT("Deprecated selected script is reported"),Has(TEXT("deprecated_module"),TEXT("warn")));
 for(const auto& J:Out->GetArrayField(TEXT("checks"))){const FString Status=J->AsObject()->GetStringField(TEXT("status"));TestTrue(TEXT("Only explicit non-scored statuses"),Status==TEXT("pass")||Status==TEXT("warn")||Status==TEXT("unknown")||Status==TEXT("not_applicable"));TestFalse(TEXT("Each check explains reason"),J->AsObject()->GetStringField(TEXT("reason")).IsEmpty());}
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNiagaraPolicyReopenTest,"VFXForge.EffectType.AssignmentReopen",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FNiagaraPolicyReopenTest::RunTest(const FString&)
{
 if(!FPaths::ProjectDir().Contains(TEXT("VFXForgeBlueprint_UE583_20261009")))return false;
 TArray<FString> Lines;if(!FFileHelper::LoadFileToStringArray(Lines,*(FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/Overnight06/01_AssignedAssets.txt")))||Lines.Num()!=2)return false;
 auto* System=LoadObject<UNiagaraSystem>(nullptr,*Lines[0]);auto* Type=LoadObject<UNiagaraEffectType>(nullptr,*Lines[1]);
 if(!System||!Type)return false;TestTrue(TEXT("Saved assignment survives process restart"),System->GetEffectType()==Type);return TestFalse(TEXT("Readback does not dirty system"),System->GetOutermost()->IsDirty());
}
#endif
