#if WITH_DEV_AUTOMATION_TESTS
#include "VFXForgeNiagaraBaker.h"
#include "Misc/AutomationTest.h"
#include "NiagaraSystem.h"
#include "NiagaraBakerSettings.h"
#include "NiagaraBakerOutputTexture2D.h"
#include "UObject/Package.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeBakerTiming, "VFXForge.Niagara.Baker.Timing", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeBakerTiming::RunTest(const FString&)
{
 auto* S=NewObject<UNiagaraBakerSettings>(); S->StartSeconds=3; S->DurationSeconds=2.5f; S->FramesPerSecond=30; S->FramesPerDimension=FIntPoint(8,8);
 const auto T=VFXForgeNiagaraBaker::Timing(*S);
 TestEqual(TEXT("Atlas not simulation count"),T->GetNumberField(TEXT("atlas_frames")),64.0);
 TestEqual(TEXT("75 simulation intervals"),T->GetNumberField(TEXT("duration_times_simulation_fps")),75.0);
 TestEqual(TEXT("Spacing"),T->GetNumberField(TEXT("atlas_frame_delta")),0.0390625);
 const auto& F=T->GetArrayField(TEXT("frames")); TestEqual(TEXT("64 requests"),F.Num(),64);
 TestEqual(TEXT("First"),F[0]->AsObject()->GetNumberField(TEXT("requested_absolute_age")),3.0);
 TestEqual(TEXT("Last excludes endpoint"),F.Last()->AsObject()->GetNumberField(TEXT("requested_absolute_age")),5.4609375);
 auto* O=NewObject<UNiagaraBakerOutputTexture2D>(S); S->Outputs={O};
 const auto Indices=S->GetOutputFrameIndices(0,0.0390625f);
 TestEqual(TEXT("Native playback at next cell"),Indices.FrameIndexA,1);
 S->FramesPerDimension.X=0; TestFalse(TEXT("Reject zero grid"),VFXForgeNiagaraBaker::Timing(*S)->GetBoolField(TEXT("valid")));
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeBakerReader, "VFXForge.Niagara.Baker.ReaderReadOnly", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FForgeBakerReader::RunTest(const FString&)
{
 auto* P=CreatePackage(TEXT("/Temp/ForgeBakerReader")); auto* N=NewObject<UNiagaraSystem>(P);
 TSharedPtr<FJsonObject> R;
 P->SetDirtyFlag(false); TestFalse(TEXT("Absent refused"),VFXForgeNiagaraBaker::ReadSettings(*N,R));
 TestFalse(TEXT("Absent remains clean"),P->IsDirty());
 auto* S=N->GetBakerSettings(); S->CameraSettings[0].FOV=43; S->CameraSettings[0].OrbitDistance=321;
 auto* O=NewObject<UNiagaraBakerOutputTexture2D>(S); O->OutputName=TEXT("Occlusion"); S->Outputs={O}; P->SetDirtyFlag(false);
 TestTrue(TEXT("Authored read"),VFXForgeNiagaraBaker::ReadSettings(*N,R)); TestFalse(TEXT("Reader clean"),P->IsDirty());
 TestEqual(TEXT("All cameras"),R->GetArrayField(TEXT("cameras")).Num(),S->CameraSettings.Num());
 TestTrue(TEXT("Output retained"),R->GetArrayField(TEXT("outputs"))[0]->AsObject()->HasField(TEXT("properties")));
 TestEqual(TEXT("FOV preserved"),double(S->CameraSettings[0].FOV),43.0);
 return true;
}
#endif
