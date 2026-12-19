#include "VFXForgeReviewGate.h"
#include "VFXForgeNiagaraStackIssues.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonSerializer.h"
#include "HAL/FileManager.h"

bool VFXForgeReviewGate::Enforce(const FString& ConfigFile)
{
 const FString File=ConfigFile.IsEmpty()?FPaths::ProjectConfigDir()/TEXT("ForgeReviewGate.json"):ConfigFile;
 if(IFileManager::Get().FileSize(*File)>262144)return false;
 FString Text,Mode;TSharedPtr<FJsonObject> Profile;double Version=0;
 return FFileHelper::LoadFileToString(Text,*File)&&FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Profile)
  &&Profile&&Profile->TryGetNumberField(TEXT("schema_version"),Version)&&Version==1
  &&Profile->TryGetStringField(TEXT("mode"),Mode)&&Mode==TEXT("enforce");
}
bool VFXForgeReviewGate::Evaluate(const TSharedPtr<FJsonObject>& Stack,bool ReadSucceeded,bool Enforced,FJsonObject& Out)
{
 int32 Errors=0,Warnings=0;bool Complete=false;TArray<TSharedPtr<FJsonValue>> Issues;
 const TArray<TSharedPtr<FJsonValue>>* Values=nullptr;
 if(Stack){Stack->TryGetBoolField(TEXT("complete"),Complete);if(Stack->TryGetArrayField(TEXT("issues"),Values))Issues=*Values;}
 Complete=ReadSucceeded&&Complete&&Values;
 for(const auto& Value:Issues){FString Severity;const auto Issue=Value->AsObject();if(!Issue){Complete=false;continue;}Issue->TryGetStringField(TEXT("severity"),Severity);Errors+=Severity==TEXT("error");Warnings+=Severity==TEXT("warning");}
 const bool Blocking=Enforced&&(Errors>0||!Complete);
 Out.SetStringField(TEXT("stack_gate_mode"),Enforced?TEXT("enforce"):TEXT("warn"));
 Out.SetNumberField(TEXT("stack_errors"),Errors);Out.SetNumberField(TEXT("stack_warnings"),Warnings);Out.SetArrayField(TEXT("stack_issues"),Issues);
 Out.SetBoolField(TEXT("stack_inspection_complete"),Complete);Out.SetBoolField(TEXT("stack_gate_blocking"),Blocking);
 Out.SetStringField(TEXT("stack_gate_status"),Blocking?TEXT("blocked"):Errors||Warnings||!Complete?TEXT("warn"):TEXT("pass"));
 Out.SetStringField(TEXT("stack_gate_message"),!Complete?TEXT("Stack inspection incomplete; do not infer a clean stack."):Errors?TEXT("Native Niagara stack errors detected; review is not technical acceptance."):Warnings?TEXT("Native Niagara stack warnings detected."):TEXT("Complete native stack inspection; no errors/warnings. Art and runtime remain separate."));
 if(Blocking){Out.SetBoolField(TEXT("success"),false);Out.SetStringField(TEXT("error_code"),TEXT("REVIEW_STACK_GATE_BLOCKED"));}
 return !Blocking;
}
bool VFXForgeReviewGate::Check(const FString& AssetPath,TSharedPtr<FJsonObject>& Out)
{
 auto Input=MakeShared<FJsonObject>();Input->SetStringField(TEXT("asset_path"),AssetPath);
 TSharedPtr<FJsonObject> Stack;const bool Read=VFXForgeNiagaraStackIssues::Read(Input,Stack);
 Out=MakeShared<FJsonObject>();return Evaluate(Stack,Read,Enforce(),*Out);
}
