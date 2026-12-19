#include "VFXForgeNiagaraCurveChannels.h"
#include "NiagaraDataInterfaceCurve.h"
#include "NiagaraDataInterfaceVector2DCurve.h"
#include "NiagaraDataInterfaceVectorCurve.h"
#include "NiagaraDataInterfaceVector4Curve.h"
#include "NiagaraDataInterfaceColorCurve.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

bool VFXForgeNiagaraCurveChannels::Get(UNiagaraDataInterfaceCurveBase& Data, TArray<FChannel>& Out)
{
    if (auto* C=Cast<UNiagaraDataInterfaceCurve>(&Data)){ Out={{TEXT("value"),&C->Curve}};return true;}
    if(auto* C=Cast<UNiagaraDataInterfaceVector2DCurve>(&Data)){ Out={{TEXT("x"),&C->XCurve},{TEXT("y"),&C->YCurve}};return true;}
    if(auto* C=Cast<UNiagaraDataInterfaceVectorCurve>(&Data)){ Out={{TEXT("x"),&C->XCurve},{TEXT("y"),&C->YCurve},{TEXT("z"),&C->ZCurve}};return true;}
    if(auto* C=Cast<UNiagaraDataInterfaceVector4Curve>(&Data)){ Out={{TEXT("x"),&C->XCurve},{TEXT("y"),&C->YCurve},{TEXT("z"),&C->ZCurve},{TEXT("w"),&C->WCurve}};return true;}
    if(auto* C=Cast<UNiagaraDataInterfaceColorCurve>(&Data)){ Out={{TEXT("r"),&C->RedCurve},{TEXT("g"),&C->GreenCurve},{TEXT("b"),&C->BlueCurve},{TEXT("a"),&C->AlphaCurve}};return true;}
    return false;
}
TSharedRef<FJsonObject> VFXForgeNiagaraCurveChannels::Summarize(UNiagaraDataInterfaceCurveBase& Data, const TArray<float>& Samples)
{
    auto Result=MakeShared<FJsonObject>(); Result->SetStringField(TEXT("kind"),TEXT("curve"));
    Result->SetStringField(TEXT("object_path"),Data.GetPathName());
    Result->SetStringField(TEXT("class"),Data.GetClass()->GetName());
    Result->SetStringField(TEXT("evaluation_scope"),TEXT("authored_cpu_rich_curve; not observed particles or GPU LUT extrema"));
    Result->SetBoolField(TEXT("uses_lut"),Data.bUseLUT);
    TArray<FChannel> Channels; TArray<TSharedPtr<FJsonValue>> Rows;
    const bool Supported=Get(Data,Channels); Result->SetBoolField(TEXT("supported"),Supported);
    for(const auto& Channel:Channels)
    {
        auto Row=MakeShared<FJsonObject>(); const auto& Keys=Channel.Curve->GetConstRefOfKeys();
        Row->SetStringField(TEXT("name"),Channel.Name); Row->SetNumberField(TEXT("key_count"),Keys.Num());
        Row->SetStringField(TEXT("pre_extrapolation"),StaticEnum<ERichCurveExtrapolation>()->GetNameStringByValue(Channel.Curve->PreInfinityExtrap));
        Row->SetStringField(TEXT("post_extrapolation"),StaticEnum<ERichCurveExtrapolation>()->GetNameStringByValue(Channel.Curve->PostInfinityExtrap));
        TArray<TSharedPtr<FJsonValue>> KeyRows;
        bool Weighted=false; bool Finite=true;
        for(int32 I=0;I<Keys.Num();++I)
        {
            const auto& K=Keys[I]; Finite &= FMath::IsFinite(K.Time)&&FMath::IsFinite(K.Value)&&FMath::IsFinite(K.ArriveTangent)&&FMath::IsFinite(K.LeaveTangent);
            Weighted |= K.TangentWeightMode!=RCTWM_WeightedNone;
            if(I>=256) continue;
            auto J=MakeShared<FJsonObject>();
            if(FMath::IsFinite(K.Time))J->SetNumberField(TEXT("time"),K.Time);else J->SetStringField(TEXT("time_error"),TEXT("nonfinite"));
            if(FMath::IsFinite(K.Value))J->SetNumberField(TEXT("value"),K.Value);else J->SetStringField(TEXT("value_error"),TEXT("nonfinite"));
            J->SetStringField(TEXT("interp"),K.InterpMode==RCIM_Cubic?TEXT("cubic"):K.InterpMode==RCIM_Constant?TEXT("constant"):TEXT("linear"));
            KeyRows.Add(MakeShared<FJsonValueObject>(J));
        }
        Row->SetArrayField(TEXT("keys"),KeyRows);Row->SetBoolField(TEXT("keys_truncated"),Keys.Num()>256);
        if(!Keys.IsEmpty()&&Keys.Num()<=4096&&Finite)
        {
            double Min=Keys[0].Value,Max=Min;
            auto Include=[&](double V){Min=FMath::Min(Min,V);Max=FMath::Max(Max,V);};
            for(const auto& K:Keys) Include(K.Value);
            for(int32 I=0;I+1<Keys.Num();++I)
            {
                const auto& K=Keys[I];const auto& N=Keys[I+1]; const double D=N.Time-K.Time;
                if(D<=0||K.InterpMode!=RCIM_Cubic)continue;
                if(Weighted)
                {
                    for(int32 Step=1;Step<65;++Step)Include(Channel.Curve->Eval(K.Time+D*Step/65.0));
                    continue;
                }
                // Hermite polynomial extrema, including tangent overshoot.
                const double A=2*K.Value-2*N.Value+D*(K.LeaveTangent+N.ArriveTangent);
                const double B=-3*K.Value+3*N.Value-D*(2*K.LeaveTangent+N.ArriveTangent);
                const double C=D*K.LeaveTangent;
                auto Root=[&](double U){if(U>0&&U<1)Include(((A*U+B)*U+C)*U+K.Value);};
                if(FMath::Abs(A)<1.e-12){if(FMath::Abs(B)>1.e-12)Root(-C/(2*B));}
                else{const double Disc=4*B*B-12*A*C;if(Disc>=0){Root((-2*B+FMath::Sqrt(Disc))/(6*A));Root((-2*B-FMath::Sqrt(Disc))/(6*A));}}
            }
            Row->SetNumberField(TEXT("domain_min"),Keys[0].Time);Row->SetNumberField(TEXT("domain_max"),Keys.Last().Time);
            Row->SetNumberField(TEXT("min"),Min);Row->SetNumberField(TEXT("max"),Max);
            Row->SetStringField(TEXT("extrema_method"),Weighted?TEXT("approximate_65_samples_per_segment_in_key_domain"):TEXT("analytic_unweighted_hermite_in_key_domain"));
        }
        else Row->SetStringField(TEXT("range_unavailable_reason"),Keys.IsEmpty()?TEXT("no_authored_keys"):TEXT("key_budget_or_nonfinite_curve"));
        TArray<TSharedPtr<FJsonValue>> SampleRows;
        if(Finite&&Keys.Num()<=4096)for(float X:Samples)
        {
            auto J=MakeShared<FJsonObject>();J->SetNumberField(TEXT("input"),X);const float V=Channel.Curve->Eval(X);
            if(FMath::IsFinite(V))J->SetNumberField(TEXT("value"),V);else J->SetStringField(TEXT("reason"),TEXT("nonfinite_evaluation"));
            SampleRows.Add(MakeShared<FJsonValueObject>(J));
        }
        Row->SetArrayField(TEXT("samples"),SampleRows);Rows.Add(MakeShared<FJsonValueObject>(Row));
    }
    Result->SetArrayField(TEXT("channels"),Rows);return Result;
}
