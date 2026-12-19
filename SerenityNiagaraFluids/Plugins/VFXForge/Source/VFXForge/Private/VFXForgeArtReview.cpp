#include "VFXForgeArtReview.h"
#include "VFXForgeTextureArtifactReview.h"
#include "VFXForgeCaptureNaming.h"
#include "VFXForgeNiagaraStackAudit.h"
#include "NiagaraSystem.h"
#include "VFXForgeReviewGate.h"
#include "VFXForgeReviewPng.h"
#include "VFXForgeReviewReadiness.h"
#include "VFXForgeVisualComparison.h"
#include "VFXForgeVFXReviewToolset.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace
{
bool Fail(TSharedPtr<FJsonObject>& Out,const FString& Detail)
{
    Out=MakeShared<FJsonObject>();Out->SetBoolField(TEXT("success"),false);
    Out->SetStringField(TEXT("error_code"),TEXT("ART_REVIEW_INVALID"));Out->SetStringField(TEXT("error_message"),Detail);return false;
}
bool Flag(const TSharedPtr<FJsonObject>& J,const TCHAR* Key) {bool B=false;return J&&J->TryGetBoolField(Key,B)&&B;}
bool Text(const TSharedPtr<FJsonObject>& J,const TCHAR* Key,FString& S) {return J&&J->TryGetStringField(Key,S)&&!S.TrimStartAndEnd().IsEmpty()&&S.Len()<=2048;}
bool CameraDistance(const TSharedPtr<FJsonObject>& Capture, double& Distance)
{
    const auto Point = [&Capture](const TCHAR* Field, FVector& Out)
    {
        const TSharedPtr<FJsonObject>* Object = nullptr;
        return Capture->TryGetObjectField(Field, Object)
            && (*Object)->TryGetNumberField(TEXT("x"), Out.X)
            && (*Object)->TryGetNumberField(TEXT("y"), Out.Y)
            && (*Object)->TryGetNumberField(TEXT("z"), Out.Z);
    };
    FVector Camera, Focus;
    if (!Point(TEXT("camera_location"), Camera) || !Point(TEXT("look_at_location"), Focus)) return false;
    Distance = FVector::Dist(Camera, Focus);
    return FMath::IsFinite(Distance) && Distance > 0;
}

bool EvaluateTextureChecks(const TSharedPtr<FJsonObject>& Input,
    const TArray<TSharedPtr<FJsonObject>>& Captures, bool& Complete, bool& Failed,
    TSharedPtr<FJsonObject>& Out)
{
    using namespace VFXForgeTextureArtifactReview;
    Complete = false;
    Failed = false;
    if (!Input->HasField(TEXT("texture_artifact_checks"))) return true;

    const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
    if (!Input->TryGetArrayField(TEXT("texture_artifact_checks"), Rows) || Rows->Num() != UE_ARRAY_COUNT(Checks))
        return Fail(Out, TEXT("Provide one row for each of the ten texture artifact checks."));

    Complete = true;
    TSet<FString> Seen;
    for (const auto& Value : *Rows)
    {
        const auto Row = Value && Value->Type == EJson::Object ? Value->AsObject() : nullptr;
        FString Id, Status, Observed;
        if (!Text(Row, TEXT("id"), Id) || Seen.Contains(Id)
            || !Text(Row, TEXT("status"), Status) || !Text(Row, TEXT("observed"), Observed))
            return Fail(Out, TEXT("Texture check requires a unique id, status and observed evidence or reason."));
        Seen.Add(Id);
        const FCheck* Check = nullptr;
        for (const FCheck& Item : Checks)
            if (Id == Item.Id) { Check = &Item; break; }
        if (!Check || (Status != TEXT("pass") && Status != TEXT("fail")
            && Status != TEXT("unknown") && Status != TEXT("not_applicable")))
            return Fail(Out, TEXT("Invalid texture check id or status."));

        Failed |= Status == TEXT("fail");
        Complete &= Status == TEXT("pass") || Status == TEXT("not_applicable");
        const TArray<TSharedPtr<FJsonValue>>* Refs = nullptr;
        const bool HasRefs = Row->TryGetArrayField(TEXT("evidence"), Refs);
        if ((Row->HasField(TEXT("evidence")) && !HasRefs) || (HasRefs && Refs->Num() > 12)
            || ((Status == TEXT("pass") || Status == TEXT("fail")) && (!HasRefs || Refs->IsEmpty())))
            return Fail(Out, TEXT("Texture pass/fail requires 1..12 frame references."));

        TSet<int32> SamplesByCapture[3];
        TArray<double> Distances;
        if (HasRefs) for (const auto& RefValue : *Refs)
        {
            const auto Ref = RefValue && RefValue->Type == EJson::Object ? RefValue->AsObject() : nullptr;
            double C = 0, F = 0;
            if (!Ref || !Ref->TryGetNumberField(TEXT("capture_index"), C) || !Ref->TryGetNumberField(TEXT("frame_index"), F)
                || !FMath::IsFinite(C) || !FMath::IsFinite(F) || C < 0 || C >= Captures.Num()
                || C != FMath::FloorToDouble(C) || F < 0 || F >= Captures[(int32)C]->GetArrayField(TEXT("frames")).Num()
                || F != FMath::FloorToDouble(F))
                return Fail(Out, TEXT("Texture check frame reference points outside the supplied captures."));
            SamplesByCapture[(int32)C].Add((int32)F);
        }
        if (Status != TEXT("pass")) continue;

        bool ContinuousSamples = false;
        for (int32 C = 0; C < Captures.Num(); ++C)
        {
            if (SamplesByCapture[C].IsEmpty()) continue;
            const auto& Capture = Captures[C];
            ContinuousSamples |= SamplesByCapture[C].Num() >= 2
                && Flag(Capture, TEXT("continuous_simulation")) && Flag(Capture, TEXT("simulation_progress_verified"));
            double Distance = 0;
            if (Check->bDifferentProjection && CameraDistance(Capture, Distance)) Distances.Add(Distance);
        }
        if (Check->bTemporal && !ContinuousSamples)
            return Fail(Out, TEXT("Texture swimming and mipmap shimmering passes require two distinct frames from the same progressing continuous capture."));
        if (Check->bDifferentProjection)
        {
            Distances.Sort();
            if (Distances.Num() < 2 || FMath::IsNearlyEqual(Distances[0], Distances.Last()))
                return Fail(Out, TEXT("Mipmap shimmering pass requires captures at distinct camera distances."));
        }
    }
    return true;
}
}

bool VFXForgeArtReview::Evaluate(const TSharedPtr<FJsonObject>& Input,const TArray<TSharedPtr<FJsonObject>>& Captures,bool TechnicalPassed,TSharedPtr<FJsonObject>& Out)
{
    const TArray<TSharedPtr<FJsonValue>>* Criteria=nullptr;double Iteration=0;
    if(!Input||!Input->TryGetArrayField(TEXT("criteria"),Criteria)||Criteria->Num()!=7
        ||!Input->TryGetNumberField(TEXT("repair_iteration"),Iteration)||!FMath::IsFinite(Iteration)||Iteration<0||Iteration>3||Iteration!=FMath::FloorToDouble(Iteration)
        ||Captures.IsEmpty()||Captures.Num()>3)return Fail(Out,TEXT("Seven rubric criteria, 1..3 captures and repair_iteration 0..3 are required."));
    TSet<FString> Required={TEXT("shape"),TEXT("motion"),TEXT("timing"),TEXT("color"),TEXT("integration"),TEXT("reference_match"),TEXT("preservation")};
    bool NeedsRepair=false,Unknown=false;bool Controls=true,Temporal=true;FString Revision,Asset;
    double Exposure=0,Seed=0,Step=0;TArray<double> Ages;
    for(int32 C=0;C<Captures.Num();++C)
    {
        const auto& Cap=Captures[C];const TArray<TSharedPtr<FJsonValue>>* Frames=nullptr;FString R,A;double E=0,S=0;
        if(!Cap||!Cap->TryGetArrayField(TEXT("frames"),Frames)||Frames->Num()<3||Frames->Num()>30
            ||!Text(Cap,TEXT("source_revision"),R)||!Text(Cap,TEXT("system_path"),A))return Fail(Out,TEXT("Capture identity or frame schedule missing."));
        if(C==0){Revision=R;Asset=A;}else if(R!=Revision||A!=Asset)return Fail(Out,TEXT("Captures must describe the same source revision and system."));
        Controls &= Flag(Cap,TEXT("exposure_fixed"))&&Flag(Cap,TEXT("random_seed_offset_locked"))&&Cap->TryGetNumberField(TEXT("exposure_ev100"),E)&&Cap->TryGetNumberField(TEXT("random_seed_offset"),S);
        if(C==0){Exposure=E;Seed=S;}else Controls &= E==Exposure&&S==Seed;
        double CurrentStep=0;Controls &= Cap->TryGetNumberField(TEXT("simulation_step_seconds"),CurrentStep)&&FMath::IsFinite(CurrentStep)&&CurrentStep>0;
        if(C==0)Step=CurrentStep;else Controls &= Step==CurrentStep;
        Temporal &= Flag(Cap,TEXT("continuous_simulation"))&&Flag(Cap,TEXT("simulation_progress_verified"));
        double Last=-1;
        for(int32 F=0;F<Frames->Num();++F)
        {
            const auto Frame=(*Frames)[F]->AsObject();double Age=0;
            if(!Frame||!Frame->TryGetNumberField(TEXT("simulation_age"),Age)||!FMath::IsFinite(Age)||Age<=Last)return Fail(Out,TEXT("Invalid capture ages."));Last=Age;
            if(C==0)Ages.Add(Age);else if(!Ages.IsValidIndex(F)||Ages[F]!=Age)Controls=false;
        }
        if(C>0&&Frames->Num()!=Ages.Num())Controls=false;
    }
    for(const auto& Value:*Criteria)
    {
        const auto Row=Value->AsObject();FString Id,Status,Expected,Observed;const TArray<TSharedPtr<FJsonValue>>* Evidence=nullptr;
        if(!Text(Row,TEXT("id"),Id)||!Required.Remove(Id)||!Text(Row,TEXT("status"),Status)
            ||!Text(Row,TEXT("expected"),Expected)||!Text(Row,TEXT("observed"),Observed)
            ||!Row->TryGetArrayField(TEXT("evidence"),Evidence)||Evidence->IsEmpty()||Evidence->Num()>12)return Fail(Out,TEXT("Each rubric row needs unique id, status, expected, observed and 1..12 frame references."));
        if(Status!=TEXT("pass")&&Status!=TEXT("fail")&&Status!=TEXT("unknown")&&!(Id==TEXT("preservation")&&Status==TEXT("not_applicable")))return Fail(Out,TEXT("Invalid criterion status."));
        NeedsRepair|=Status==TEXT("fail");Unknown|=Status==TEXT("unknown");
        TSet<FString> DistinctTimes;
        for(const auto& RefValue:*Evidence)
        {
            const auto Ref=RefValue->AsObject();double C=0,F=0;
            if(!Ref||!Ref->TryGetNumberField(TEXT("capture_index"),C)||!Ref->TryGetNumberField(TEXT("frame_index"),F)
                ||!FMath::IsFinite(C)||!FMath::IsFinite(F)||C!=FMath::FloorToDouble(C)||F!=FMath::FloorToDouble(F)
                ||C<0||C>=Captures.Num()||F<0||F>=Captures[(int32)C]->GetArrayField(TEXT("frames")).Num())return Fail(Out,TEXT("Frame evidence points outside the supplied captures."));
            DistinctTimes.Add(FString::Printf(TEXT("%.9f"),Captures[(int32)C]->GetArrayField(TEXT("frames"))[(int32)F]->AsObject()->GetNumberField(TEXT("simulation_age"))));
        }
        if((Id==TEXT("motion")||Id==TEXT("timing"))&&DistinctTimes.Num()<2)return Fail(Out,TEXT("Motion and timing each require at least two distinct sample ages."));
    }
    bool TextureComplete = false, TextureFailed = false;
    if (!EvaluateTextureChecks(Input, Captures, TextureComplete, TextureFailed, Out)) return false;
    NeedsRepair |= TextureFailed;
    const bool MultiView=VFXForgeReviewReadiness::CameraCoverage(Input,Captures);
    const bool Ready=!NeedsRepair&&!Unknown&&TechnicalPassed&&Temporal&&Controls&&MultiView;
    Out=MakeShared<FJsonObject>();Out->SetBoolField(TEXT("success"),true);
    Out->SetStringField(TEXT("art_review_status"),NeedsRepair?TEXT("needs_repair"):TEXT("incomplete_evidence"));
    Out->SetBoolField(TEXT("rubric_evidence_complete"),Ready);
    Out->SetBoolField(TEXT("texture_artifact_evidence_complete"),TextureComplete);
    Out->SetObjectField(TEXT("texture_artifact_review_contract"),VFXForgeTextureArtifactReview::MakeContract());
    if (Input->HasField(TEXT("texture_artifact_checks")))
        Out->SetArrayField(TEXT("texture_artifact_checks"),Input->GetArrayField(TEXT("texture_artifact_checks")));
    Out->SetBoolField(TEXT("handoff_ready"),false);Out->SetBoolField(TEXT("visual_approval_granted"),false);
    Out->SetBoolField(TEXT("reviewer_claims_verified"),false);Out->SetBoolField(TEXT("technical_validation_passed"),TechnicalPassed);
    Out->SetBoolField(TEXT("temporal_evidence_complete"),Temporal);Out->SetBoolField(TEXT("capture_controls_match"),Controls);Out->SetBoolField(TEXT("three_view_coverage"),MultiView);
    Out->SetStringField(TEXT("target_visibility"),TEXT("unknown"));Out->SetStringField(TEXT("camera_coverage_scope"),TEXT("Recorded pose directions only; occlusion and target visibility not measured."));
    Out->SetStringField(TEXT("next_action"),NeedsRepair?(Iteration>=3?TEXT("Stop automatic repairs; report evidence and ask for art direction."):TEXT("Repair the failed causal group, recapture and review again.")):TEXT("Complete measured visual comparison and missing evidence; do not claim art passed."));
    Out->SetNumberField(TEXT("repair_iteration"),Iteration);Out->SetArrayField(TEXT("criteria"),*Criteria);
    Out->SetStringField(TEXT("asset_path"),Asset);Out->SetStringField(TEXT("source_revision"),Revision);
    Out->SetStringField(TEXT("scope"),TEXT("Evidence coverage and caller-recorded art critique only. Not machine aesthetic judgment, proof of image viewing, full-rate playback, or production readiness."));return true;
}

bool VFXForgeArtReview::Record(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& Out,bool WriteReport)
{
    const TArray<TSharedPtr<FJsonValue>>* Paths=nullptr;FString Reference;
    if(!Input||!Input->TryGetArrayField(TEXT("capture_manifests"),Paths)||Paths->IsEmpty()||Paths->Num()>3
        ||!Text(Input,TEXT("reference_image"),Reference))return Fail(Out,TEXT("Provide 1..3 owned capture manifests and a local reference PNG."));
    FString RefHash;VFXForgeSourceArt::FFailure Failure;
    // Hashing a bounded local reference does not execute its contents.
    if(IFileManager::Get().FileSize(*Reference)<=0||IFileManager::Get().FileSize(*Reference)>64*1024*1024
        ||!Reference.EndsWith(TEXT(".png"),ESearchCase::IgnoreCase)||!VFXForgeSourceArt::HashFile(Reference,RefHash,Failure))return Fail(Out,TEXT("Reference PNG missing, oversized or unreadable."));
    VFXForgeReviewPng::FDecoded RefImage;bool LimitExceeded=false;
    if(!VFXForgeReviewPng::Decode(Reference,RefImage,LimitExceeded))return Fail(Out,TEXT("Reference must decode as a bounded PNG."));
    TArray<TSharedPtr<FJsonObject>> Captures;TArray<TSharedPtr<FJsonValue>> Identities;FString Directory;
    TSet<FString> Unique;
    for(const auto& Value:*Paths)
    {
        FString Path,Canonical,TextData;TSharedPtr<FJsonObject> Cap;
        if(!Value->TryGetString(Path)||FPaths::GetCleanFilename(Path)!=TEXT("sequence_manifest.json")
            ||!VFXForgeCaptureNaming::CanonicalCaptureDirectory(FPaths::GetPath(Path),Canonical)||Unique.Contains(Canonical)
            ||IFileManager::Get().FileSize(*Path)>2*1024*1024||!FFileHelper::LoadFileToString(TextData,*Path)
            ||!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(TextData),Cap)||!Flag(Cap,TEXT("success")))return Fail(Out,TEXT("Invalid, duplicate, oversized or unowned capture manifest."));
        Unique.Add(Canonical);if(Directory.IsEmpty())Directory=Canonical;
        const TArray<TSharedPtr<FJsonValue>>* Frames=nullptr;if(!Cap->TryGetArrayField(TEXT("frames"),Frames)||Frames->Num()>30)return Fail(Out,TEXT("Invalid frames."));
        for(const auto& F:*Frames)
        {
            const auto Frame=F->AsObject();FString File,Expected,Actual,Resolved;
            if(!Text(Frame,TEXT("file_path"),File)||!Text(Frame,TEXT("png_sha256"),Expected)
                ||!VFXForgeSourceArt::CanonicalPath(File,Resolved)||!FPaths::IsUnderDirectory(Resolved,Canonical)
                ||IFileManager::Get().FileSize(*Resolved)<=0||IFileManager::Get().FileSize(*Resolved)>64*1024*1024
                ||!VFXForgeSourceArt::HashFile(Resolved,Actual,Failure)||!Actual.Equals(Expected,ESearchCase::IgnoreCase))return Fail(Out,TEXT("Capture PNG missing, escaped, oversized or changed; recapture before review."));
        }
        FString Hash;if(!VFXForgeSourceArt::HashFile(Path,Hash,Failure))return Fail(Out,TEXT("Cannot hash manifest."));
        auto Identity=MakeShared<FJsonObject>();Identity->SetStringField(TEXT("path"),Path);Identity->SetStringField(TEXT("sha256"),Hash);Identities.Add(MakeShared<FJsonValueObject>(Identity));Captures.Add(Cap);
    }
    if(!Evaluate(Input,Captures,false,Out))return false;
    FString Current;auto* System=LoadObject<UNiagaraSystem>(nullptr,*Out->GetStringField(TEXT("asset_path")));
    if(!System||!VFXForgeNiagaraStackAudit::CaptureSourceRevision(*System,Current)||Current!=Out->GetStringField(TEXT("source_revision")))return Fail(Out,TEXT("Source revision changed or unavailable; recapture before review."));
    auto DiagnosticInput=MakeShared<FJsonObject>();DiagnosticInput->SetStringField(TEXT("asset_path"),System->GetPathName());
    TSharedPtr<FJsonObject> Stack;bool NativeValid=false;
    if(FVFXForgeVFXReviewToolset::ReadCompileDiagnostics(DiagnosticInput,Stack)&&Stack)Stack->TryGetBoolField(TEXT("technical_validation_passed"),NativeValid);
    if(!Evaluate(Input,Captures,NativeValid,Out))return false;
    TSharedPtr<FJsonObject> Comparison;
    if(!VFXForgeVisualComparison::Measure(Input,Captures,Comparison)){Out=Comparison;return false;}
    if(Input->HasField(TEXT("visual_comparison"))&&!Comparison->GetArrayField(TEXT("pairs"))[0]->AsObject()->GetObjectField(TEXT("image_identities"))->GetObjectField(TEXT("reference"))->GetStringField(TEXT("sha256")).Equals(RefHash,ESearchCase::IgnoreCase))return Fail(Out,TEXT("reference_image must identify the first phase reference of visual_comparison."));
    VFXForgeVisualComparison::Apply(Comparison,Out);
    auto Gate=MakeShared<FJsonObject>();
    const TSharedPtr<FJsonObject>* RawStack=nullptr;bool StackRead=false;
    if(Stack){Stack->TryGetObjectField(TEXT("stack_validation"),RawStack);Stack->TryGetBoolField(TEXT("stack_validation_performed"),StackRead);}
    VFXForgeReviewGate::Evaluate(RawStack?*RawStack:nullptr,StackRead,VFXForgeReviewGate::Enforce(),*Gate);
    Out->SetObjectField(TEXT("native_stack_validation"),Gate);Out->SetObjectField(TEXT("technical_validation"),Stack);
    Out->SetArrayField(TEXT("capture_identities"),Identities);Out->SetStringField(TEXT("reference_image"),Reference);Out->SetStringField(TEXT("reference_sha256"),RefHash);
    Out->SetStringField(TEXT("recorded_at_utc"),FDateTime::UtcNow().ToIso8601());
    if(!WriteReport)return true;
    // Exclusive append-only sidecar: never replace a previous critique.
    for(int32 N=1;N<=99;++N)
    {
        const FString Path=Directory/FString::Printf(TEXT("art_review_%02d.json"),N);
#if PLATFORM_WINDOWS
        // UE5.8 FFileManagerGeneric ignores FILEWRITE_NoReplaceExisting.
        // CREATE_NEW is the atomic Windows operation; never truncate a prior critique.
        HANDLE File=CreateFileW(*Path,GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(File==INVALID_HANDLE_VALUE)
        {
            const DWORD Code=GetLastError();
            if(Code==ERROR_FILE_EXISTS||Code==ERROR_ALREADY_EXISTS)continue;
            return Fail(Out,TEXT("Cannot exclusively create review sidecar."));
        }
        Out->SetStringField(TEXT("report_path"),Path);
        FString Json;FJsonSerializer::Serialize(Out.ToSharedRef(),TJsonWriterFactory<>::Create(&Json));
        FTCHARToUTF8 Bytes(*Json);DWORD Written=0;
        const bool Wrote=WriteFile(File,Bytes.Get(),DWORD(Bytes.Length()),&Written,nullptr)&&Written==DWORD(Bytes.Length());
        const bool Flushed=Wrote&&FlushFileBuffers(File);const bool Closed=CloseHandle(File);
        if(!Flushed||!Closed)return Fail(Out,TEXT("Review sidecar write failed; retained partial file is not acceptance."));
        return true;
#else
        return Fail(Out,TEXT("Atomic art-review sidecar creation is currently supported on Windows only."));
#endif
    }
    return Fail(Out,TEXT("No writable review sidecar slot; no existing review overwritten."));
}
