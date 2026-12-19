#include "VFXForgeMaterialFunctionExtraction.h"
#include "VFXForgeMaterialInspection.h"
#include "VFXForgeMaterialLayout.h"
#include "VFXForgeVisualProbeOperations.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "MaterialShared.h"
#include "RHIGlobals.h"
#include "Materials/Material.h"
#include "Materials/MaterialFunction.h"
#include "Materials/MaterialExpression.h"
#include "Materials/MaterialExpressionComment.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionSubtract.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionDivide.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant2Vector.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionConstant4Vector.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionFunctionInput.h"
#include "Materials/MaterialExpressionFunctionOutput.h"
#include "Materials/MaterialExpressionMaterialFunctionCall.h"
#include "Runtime/Launch/Resources/Version.h"
#include "UObject/UnrealType.h"
#include "UObject/Package.h"
#include "Misc/SecureHash.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

namespace
{
FString SignalKey(const FGuid& Guid, int32 Output)
{
    return Guid.ToString(EGuidFormats::Digits) + TEXT(":") + FString::FromInt(Output);
}
int32 NativeWidth(UMaterialExpression& E, int32 Output)
{
    // Width of native Compile's raw result. FExpressionInput applies the consumer mask afterwards.
    // VectorParameter Compile returns float4 even when the displayed output is RGB/R/G/B/A.
    if (E.GetClass() == UMaterialExpressionScalarParameter::StaticClass() || E.GetClass() == UMaterialExpressionConstant::StaticClass()) return 1;
    if (E.GetClass() == UMaterialExpressionConstant2Vector::StaticClass() || E.GetClass() == UMaterialExpressionTextureCoordinate::StaticClass()) return 2;
    if (E.GetClass() == UMaterialExpressionConstant3Vector::StaticClass()) return 3;
    if (E.GetClass() == UMaterialExpressionConstant4Vector::StaticClass() || E.GetClass() == UMaterialExpressionVectorParameter::StaticClass()) return 4;
    // Only these exact native classes have bounded adapters. Unknown external sources cannot invoke recursive native type queries.
    if (E.GetClass() != UMaterialExpressionAdd::StaticClass() && E.GetClass() != UMaterialExpressionSubtract::StaticClass()
        && E.GetClass() != UMaterialExpressionMultiply::StaticClass() && E.GetClass() != UMaterialExpressionDivide::StaticClass()
        && E.GetClass() != UMaterialExpressionComponentMask::StaticClass()) return 0;
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 8
    const uint32 Type = uint32(E.GetOutputValueType(Output));
#else
    const uint32 Type = E.GetOutputType(Output);
#endif
    switch (Type)
    {
        case MCT_Float1: return 1;
        case MCT_Float2: return 2;
        case MCT_Float3: return 3;
        case MCT_Float4: return 4;
        default: return 0; // Generic float is not evidence of an exact scalar width.
    }
}
int32 ApplyMask(int32 Width, const FExpressionInput& Input)
{
    if (!Input.Mask) return Width;
    const int32 Requested[4] = { Input.MaskR, Input.MaskG, Input.MaskB, Input.MaskA };
    int32 Count = 0;
    for (int32 I = 0; I < 4; ++I)
    {
        if (Requested[I] != 0 && Requested[I] != 1) return 0;
        if (Requested[I] && Width != 1 && I >= Width) return 0;
        Count += Requested[I];
    }
    return Count;
}
FExpressionInput EffectiveConsumer(const FExpressionInput& Input)
{
    FExpressionInput Result=Input;
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 8
    // Match this engine's FExpressionInput::Compile/GetConnectionMask: only an
    // unmasked input inherits its connected output mask. Preserve it before rewiring.
    if(!Result.Mask && Result.Expression && Result.Expression->GetOutputs().IsValidIndex(Result.OutputIndex))
    {
        const auto& Output=Result.Expression->GetOutputs()[Result.OutputIndex];
        Result.Mask=Output.Mask;Result.MaskR=Output.MaskR;Result.MaskG=Output.MaskG;
        Result.MaskB=Output.MaskB;Result.MaskA=Output.MaskA;
    }
#endif
    return Result;
}
void PassRawSignal(FExpressionInput& Input,int32 Width)
{
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 8
    // The consumer applies its mask inside/outside the function. Avoid applying
    // the source output's implicit mask once more at the new boundary.
    Input.Mask=1;Input.MaskR=Width>=1;Input.MaskG=Width>=2;Input.MaskB=Width>=3;Input.MaskA=Width>=4;
#endif
}
bool IsArithmetic(UMaterialExpression& E)
{
    return E.GetClass() == UMaterialExpressionAdd::StaticClass()
        || E.GetClass() == UMaterialExpressionSubtract::StaticClass()
        || E.GetClass() == UMaterialExpressionMultiply::StaticClass()
        || E.GetClass() == UMaterialExpressionDivide::StaticClass();
}
bool ResolveWidths(UMaterial& Material, TMap<FString, int32>& Widths, FString& Message)
{
    // The analyzer has already checked visible cycles, identity and finite graph/input bounds.
    TArray<UMaterialExpression*> Pending = Material.GetExpressionCollection().Expressions;
    for (int32 Pass = 0; Pass < FVFXForgeMaterialFunctionExtraction::MaxGraphNodes && !Pending.IsEmpty(); ++Pass)
    {
        bool Progress = false;
        for (int32 N = Pending.Num() - 1; N >= 0; --N)
        {
            UMaterialExpression* E = Pending[N];
            bool Ready = true;
            TArray<int32> Inputs;
            for (int32 I = 0; FExpressionInput* Input = E->GetInput(I); ++I)
            {
                const int32* Width = Input->Expression
                    ? Widths.Find(SignalKey(Input->Expression->MaterialExpressionGuid, Input->OutputIndex)) : nullptr;
                if (Input->Expression && !Width) { Ready = false; break; }
                Inputs.Add(Input->Expression ? ApplyMask(*Width, EffectiveConsumer(*Input)) : 1);
            }
            if (!Ready) continue;
            for (int32 O = 0; O < E->GetOutputs().Num(); ++O)
            {
                int32 Width = NativeWidth(*E, O);
                if (IsArithmetic(*E))
                {
                    Width = Inputs.Num() == 2 && Inputs[0] > 0 && Inputs[1] > 0
                        && (Inputs[0] == Inputs[1] || Inputs[0] == 1 || Inputs[1] == 1)
                        ? FMath::Max(Inputs[0], Inputs[1]) : 0;
                }
                if (E->GetClass() == UMaterialExpressionComponentMask::StaticClass())
                {
                    auto* Mask = CastChecked<UMaterialExpressionComponentMask>(E);
                    FExpressionInput Selection; Selection.Mask = 1;
                    Selection.MaskR = Mask->R; Selection.MaskG = Mask->G;
                    Selection.MaskB = Mask->B; Selection.MaskA = Mask->A;
                    Width = Inputs.Num() == 1 ? ApplyMask(Inputs[0], Selection) : 0;
                }
                Widths.Add(SignalKey(E->MaterialExpressionGuid, O), Width);
            }
            Pending.RemoveAt(N); Progress = true;
        }
        if (!Progress) { Message = TEXT("Visible type dependencies could not be resolved."); return false; }
    }
    return Pending.IsEmpty();
}
FString MeaningfulName(UMaterialExpression& E, int32 Output, TSet<FName>& Used)
{
    FString Base = E.HasAParameterName() ? E.GetParameterName().ToString()
        : E.GetClass()->GetName().Replace(TEXT("MaterialExpression"), TEXT(""));
    if (Output > 0 && E.GetOutputs().IsValidIndex(Output) && !E.GetOutputs()[Output].OutputName.IsNone())
        Base += TEXT(" ") + E.GetOutputs()[Output].OutputName.ToString();
    if (Base.IsEmpty()) Base = TEXT("Value");
    FString Name = Base;
    for (int32 Collision = 2; Used.Contains(FName(*Name)); ++Collision)
        Name = Base + FString::Printf(TEXT(" (%d)"), Collision);
    Used.Add(FName(*Name)); return Name;
}
bool WireMetadataEqual(const FExpressionInput& A, const FExpressionInput& B)
{
    return A.OutputIndex == B.OutputIndex && A.InputName == B.InputName && A.Mask == B.Mask
        && A.MaskR == B.MaskR && A.MaskG == B.MaskG && A.MaskB == B.MaskB && A.MaskA == B.MaskA;
}
bool VerifyCloneProperties(UMaterialExpression& Original, UMaterialExpression& Copy, FString& Message)
{
    if (Original.GetClass() != Copy.GetClass()) return false;
    for (TFieldIterator<FProperty> It(Original.GetClass()); It; ++It)
    {
        const FProperty* Property = *It;
        // Base ownership/editor bookkeeping is intentionally changed; adapter-specific literals/defaults must match.
        if (Property->GetOwnerClass() == UMaterialExpression::StaticClass()) continue;
        TArray<const FStructProperty*> Encountered;
        if (Property->ContainsObjectReference(Encountered)) continue; // Wires independently verified below.
        if (!Property->Identical_InContainer(&Original, &Copy))
        { Message = TEXT("Copied property mismatch: ") + Property->GetName(); return false; }
    }
    return true;
}
void Layout(UMaterial& Graph, TSharedPtr<FJsonObject>& Report, bool bPlaceMaterialRoot = false)
{
    TArray<FVFXForgeLayoutMove> Moves;
    FVFXForgeMaterialLayout::ComputeArrangement(Graph, FVFXForgeLayoutOptions(), Moves, Report);
    for (const auto& Move : Moves)
    {
        for (UMaterialExpression* E : Graph.GetExpressionCollection().Expressions)
        {
            if (Move.Handle == TEXT("material-expression:") + E->MaterialExpressionGuid.ToString())
            {
                E->MaterialExpressionEditorX = Move.Position.X; E->MaterialExpressionEditorY = Move.Position.Y;
                if (Move.CollapsePreview >= 0) E->bCollapsed = Move.CollapsePreview == 1;
            }
        }
        for(UMaterialExpressionComment* Comment:Graph.GetExpressionCollection().EditorComments)
        {
            if(Move.Handle==TEXT("material-expression:")+Comment->MaterialExpressionGuid.ToString())
            {
                Comment->MaterialExpressionEditorX=Move.Position.X;Comment->MaterialExpressionEditorY=Move.Position.Y;
                if(Move.Size.X>0 && Move.Size.Y>0){Comment->SizeX=Move.Size.X;Comment->SizeY=Move.Size.Y;}
            }
        }
    }
    Report = FVFXForgeMaterialLayout::AuditMaterial(Graph, nullptr);
    if(bPlaceMaterialRoot)
    {
        int64 Right=MIN_int32;
        for(UMaterialExpression* E:Graph.GetExpressionCollection().Expressions)
            Right=FMath::Max(Right,int64(E->MaterialExpressionEditorX)+FVFXForgeMaterialLayout::EstimateNodeSize(*E,E->bCollapsed).X);
        for(UMaterialExpressionComment* C:Graph.GetExpressionCollection().EditorComments)
            Right=FMath::Max(Right,int64(C->MaterialExpressionEditorX)+C->SizeX);
        const int64 RootX=Right+FVFXForgeLayoutOptions().ColumnGap;
        const bool Valid=RootX>Right && RootX<=int64(MAX_int32)-320;
        if(Valid)
        {
            Graph.EditorX=int32(RootX);
            for(int32 P=0;P<int32(MP_MAX);++P)
                if(auto* Input=Graph.GetExpressionInputForProperty(EMaterialProperty(P));Input && Input->Expression)
                {Graph.EditorY=Input->Expression->MaterialExpressionEditorY;break;}
        }
        Report->SetBoolField(TEXT("root_output_checks_passed"),Valid);
        Report->SetNumberField(TEXT("root_output_x"),Graph.EditorX);Report->SetNumberField(TEXT("root_output_y"),Graph.EditorY);
        Report->SetStringField(TEXT("root_output_scope"),TEXT("Reserved rightmost Material output beyond estimated expression/comment bounds; no required comment box or pixel-size guarantee."));
        Report->SetBoolField(TEXT("layout_checks_passed"),Report->GetBoolField(TEXT("layout_checks_passed")) && Valid);
    }
}
}

void FVFXForgeFunctionExtractionPreview::Reset()
{
    Material.Reset(); BaselineMaterial.Reset(); Function.Reset(); FunctionLayoutGraph.Reset(); Report.Reset();
    SourceFingerprint.Reset(); CandidateFingerprint.Reset();
    ApprovedCheckpoint.Reset(); ApprovedMaterialPlanId.Reset();
    bNativeCompileVerified = false; bNativeAppearanceVerified = false;
    BeforeEvidencePath.Reset(); AfterEvidencePath.Reset(); BeforeEvidenceHash.Reset(); AfterEvidenceHash.Reset();
}

bool FVFXForgeMaterialFunctionExtraction::BuildPreview(UMaterial& Source,
    const FVFXForgeFunctionExtractionPlan& Plan, FVFXForgeFunctionExtractionPreview& Out,
    FString& Code, FString& Message)
{
    Out.Reset(); Code.Reset(); Message.Reset();
    auto Fail = [&](const TCHAR* C, const FString& M) { Code = C; Message = M; return false; };
    if (!IsInGameThread()) return Fail(TEXT("GAME_THREAD_REQUIRED"), TEXT("Preview requires the game thread."));
    const FString Before = BuildCheckpoint(Source);
    const bool DirtyBefore = Source.GetOutermost()->IsDirty();
    if (Before != Plan.BaselineFingerprint)
        return Fail(TEXT("EXTRACTION_SOURCE_CHANGED"), TEXT("Source changed after boundary planning."));
    FVFXForgeFunctionExtractionPlan Fresh;
    if (!Analyze(Source, Plan.SelectedNodes, FGuid(), Plan.DestinationPackage, Fresh, Code, Message)) return false;
    if (Fresh.InternalNodes != Plan.InternalNodes)
        return Fail(TEXT("EXTRACTION_PLAN_CHANGED"), TEXT("Selection no longer matches the supplied plan."));
    TMap<FString, int32> Widths;
    if (!ResolveWidths(Source, Widths, Message))
        return Fail(TEXT("EXTRACTION_TYPE_UNRESOLVED"), Message);
    TMap<FGuid, UMaterialExpression*> Original;
    for (UMaterialExpression* E : Source.GetExpressionCollection().Expressions) Original.Add(E->MaterialExpressionGuid, E);
    TSet<FString> InputSignals, OutputSignals;
    for (const auto& B : Fresh.Incoming) InputSignals.Add(SignalKey(B.SourceGuid, B.OutputIndex));
    for (const auto& B : Fresh.Outgoing) OutputSignals.Add(SignalKey(B.SourceGuid, B.OutputIndex));
    TSet<FString> BoundarySignals = InputSignals;
    BoundarySignals.Append(OutputSignals);
    for (const auto& Signal : BoundarySignals)
        if (Widths.FindRef(Signal) < 1 || Widths.FindRef(Signal) > 4)
            return Fail(TEXT("EXTRACTION_TYPE_UNRESOLVED"), TEXT("Unknown numeric width at boundary: ") + Signal);
    for (const FGuid& Guid : Fresh.InternalNodes)
        for (int32 O = 0; O < Original[Guid]->GetOutputs().Num(); ++O)
            if (Widths.FindRef(SignalKey(Guid, O)) == 0)
                return Fail(TEXT("EXTRACTION_TYPE_UNRESOLVED"), TEXT("Unsupported internal numeric width at ") + Guid.ToString());

    FVFXForgeFunctionExtractionPreview Candidate;
    Candidate.BaselineMaterial.Reset(DuplicateObject<UMaterial>(&Source, GetTransientPackage(),
        MakeUniqueObjectName(GetTransientPackage(), UMaterial::StaticClass(), TEXT("ExtractionBaselinePreview"))));
    Candidate.BaselineMaterial->ClearFlags(RF_Public | RF_Standalone);
    Candidate.BaselineMaterial->SetFlags(RF_Transient);
    Candidate.Material.Reset(DuplicateObject<UMaterial>(&Source, GetTransientPackage(),
        MakeUniqueObjectName(GetTransientPackage(), UMaterial::StaticClass(), TEXT("ExtractionMaterialPreview"))));
    Candidate.Function.Reset(NewObject<UMaterialFunction>(GetTransientPackage(),
        MakeUniqueObjectName(GetTransientPackage(), UMaterialFunction::StaticClass(), TEXT("ExtractionFunctionPreview")), RF_Transient));
    UMaterial& Material = *Candidate.Material.Get();
    UMaterialFunction& Function = *Candidate.Function.Get();
    Material.ClearFlags(RF_Public | RF_Standalone); Material.SetFlags(RF_Transient);
    TMap<FGuid, UMaterialExpression*> MaterialNodes, FunctionNodes;
    for (UMaterialExpression* E : Material.GetExpressionCollection().Expressions) MaterialNodes.Add(E->MaterialExpressionGuid, E);
    for (const FGuid& Guid : Fresh.InternalNodes)
    {
        UMaterialExpression* E = DuplicateObject<UMaterialExpression>(Original[Guid], &Function);
        E->Material = nullptr; E->Function = &Function;
        if (!VerifyCloneProperties(*Original[Guid], *E, Message))
            return Fail(TEXT("EXTRACTION_CLONE_MISMATCH"), Message);
        Function.GetExpressionCollection().AddExpression(E);
        FunctionNodes.Add(Guid, E);
    }

    TArray<FString> OrderedInputs = InputSignals.Array(), OrderedOutputs = OutputSignals.Array();
    OrderedInputs.Sort(); OrderedOutputs.Sort();
    TMap<FString, UMaterialExpressionFunctionInput*> Inputs;
    TSet<FName> UsedInputs, UsedOutputs;
    TArray<TSharedPtr<FJsonValue>> InputReport, OutputReport;
    for (int32 I = 0; I < OrderedInputs.Num(); ++I)
    {
        const FString& Key = OrderedInputs[I];
        const auto* B = Fresh.Incoming.FindByPredicate([&](const FVFXForgeFunctionBoundary& Wire) { return SignalKey(Wire.SourceGuid, Wire.OutputIndex) == Key; });
        auto* E = NewObject<UMaterialExpressionFunctionInput>(&Function);
        E->Function = &Function; E->MaterialExpressionGuid = FGuid::NewGuid(); E->Id = FGuid::NewGuid();
        E->InputName = FName(*MeaningfulName(*Original[B->SourceGuid], B->OutputIndex, UsedInputs));
        E->InputType = EFunctionInputType(Widths[Key] - 1); E->SortPriority = I; E->bUsePreviewValueAsDefault = false;
        Function.GetExpressionCollection().AddExpression(E); Inputs.Add(Key, E);
        auto Json = MakeShared<FJsonObject>(); Json->SetStringField(TEXT("name"), E->InputName.ToString());
        Json->SetStringField(TEXT("source_guid"), B->SourceGuid.ToString()); Json->SetNumberField(TEXT("source_output_index"), B->OutputIndex);
        Json->SetNumberField(TEXT("numeric_width"), Widths[Key]); InputReport.Add(MakeShared<FJsonValueObject>(Json));
    }
    for (const FGuid& Guid : Fresh.InternalNodes)
    {
        UMaterialExpression* E = FunctionNodes[Guid];
        for (int32 I = 0; FExpressionInput* Wire = E->GetInput(I); ++I)
        {
            const FExpressionInput* Was = Original[Guid]->GetInput(I);
            if (!Was || !WireMetadataEqual(*Was, *Wire))
                return Fail(TEXT("EXTRACTION_CLONE_MISMATCH"), TEXT("Copied input/default metadata differs."));
            if (!Was->Expression) continue;
            if (UMaterialExpression** Internal = FunctionNodes.Find(Was->Expression->MaterialExpressionGuid))
                Wire->Expression = *Internal;
            else
            {
                const FString Key = SignalKey(Was->Expression->MaterialExpressionGuid, Was->OutputIndex);
                *Wire=EffectiveConsumer(*Was);
                Wire->Expression = Inputs[Key]; Wire->OutputIndex = 0; // Mask is preserved on this consumer.
            }
        }
    }
    for (int32 I = 0; I < OrderedOutputs.Num(); ++I)
    {
        const FString& Key = OrderedOutputs[I];
        const auto* B = Fresh.Outgoing.FindByPredicate([&](const FVFXForgeFunctionBoundary& Wire) { return SignalKey(Wire.SourceGuid, Wire.OutputIndex) == Key; });
        auto* E = NewObject<UMaterialExpressionFunctionOutput>(&Function);
        E->Function = &Function; E->MaterialExpressionGuid = FGuid::NewGuid(); E->Id = FGuid::NewGuid(); E->SortPriority = I;
        E->OutputName = FName(*MeaningfulName(*Original[B->SourceGuid], B->OutputIndex, UsedOutputs));
        E->A.Expression = FunctionNodes[B->SourceGuid]; E->A.OutputIndex = B->OutputIndex;
        PassRawSignal(E->A,Widths[Key]);
        Function.GetExpressionCollection().AddExpression(E);
        auto Json = MakeShared<FJsonObject>(); Json->SetStringField(TEXT("name"), E->OutputName.ToString());
        Json->SetStringField(TEXT("source_guid"), B->SourceGuid.ToString()); Json->SetNumberField(TEXT("source_output_index"), B->OutputIndex);
        Json->SetNumberField(TEXT("numeric_width"), Widths[Key]); OutputReport.Add(MakeShared<FJsonValueObject>(Json));
    }
    auto* Call = NewObject<UMaterialExpressionMaterialFunctionCall>(&Material);
    Call->Material = &Material; Call->MaterialExpressionGuid = FGuid::NewGuid();
    if (!Call->SetMaterialFunction(&Function) || Call->FunctionInputs.Num() != Inputs.Num()
        || Call->FunctionOutputs.Num() != OrderedOutputs.Num())
        return Fail(TEXT("EXTRACTION_FUNCTION_INTERFACE_MISMATCH"), TEXT("Native FunctionCall interface did not match planned pins."));
    Material.GetExpressionCollection().AddExpression(Call);
    for (auto& Pin : Call->FunctionInputs)
    {
        const FString* Key = OrderedInputs.FindByPredicate([&](const FString& Signal) { return Inputs[Signal]->Id == Pin.ExpressionInputId; });
        if (!Key) return Fail(TEXT("EXTRACTION_FUNCTION_INTERFACE_MISMATCH"), TEXT("Native input id not found."));
        const auto* B = Fresh.Incoming.FindByPredicate([&](const FVFXForgeFunctionBoundary& Wire) { return SignalKey(Wire.SourceGuid, Wire.OutputIndex) == *Key; });
        Pin.Input.Expression = MaterialNodes[B->SourceGuid]; Pin.Input.OutputIndex = B->OutputIndex;
        PassRawSignal(Pin.Input,Widths[*Key]);
    }
    for (const auto& B : Fresh.Outgoing)
    {
        const FString Key = SignalKey(B.SourceGuid, B.OutputIndex);
        const int32 SortedIndex = OrderedOutputs.IndexOfByKey(Key);
        const int32 NativeIndex = Call->FunctionOutputs.IndexOfByPredicate([&](const FFunctionExpressionOutput& Pin) {
            return Pin.ExpressionOutput && Pin.ExpressionOutput->SortPriority == SortedIndex;
        });
        FExpressionInput* Wire = B.MaterialProperty != INDEX_NONE
            ? Material.GetExpressionInputForProperty(EMaterialProperty(B.MaterialProperty))
            : MaterialNodes[B.TargetGuid]->GetInput(B.TargetInputIndex);
        if (!Wire || NativeIndex == INDEX_NONE)
            return Fail(TEXT("EXTRACTION_FUNCTION_INTERFACE_MISMATCH"), TEXT("Native output consumer did not resolve."));
        *Wire=EffectiveConsumer(*Wire);
        Wire->Expression = Call; Wire->OutputIndex = NativeIndex; // Effective consumer mask/default metadata is preserved.
    }
    for (const FGuid& Guid : Fresh.InternalNodes)
        Material.GetExpressionCollection().RemoveExpression(MaterialNodes[Guid]);

    Candidate.FunctionLayoutGraph.Reset(NewObject<UMaterial>(GetTransientPackage()));
    UMaterial* FunctionGraph = Candidate.FunctionLayoutGraph.Get();
    for (UMaterialExpression* E : Function.GetExpressionCollection().Expressions) FunctionGraph->GetExpressionCollection().AddExpression(E);
    TSharedPtr<FJsonObject> FunctionLayout, MaterialLayout;
    Layout(*FunctionGraph, FunctionLayout); Layout(Material, MaterialLayout, true);
    if (!FunctionLayout->GetBoolField(TEXT("layout_checks_passed")) || !MaterialLayout->GetBoolField(TEXT("layout_checks_passed")))
        return Fail(TEXT("EXTRACTION_LAYOUT_REFUSED"), TEXT("Existing layout gate did not accept both candidate graphs."));
    if (BuildCheckpoint(Source) != Before || Source.GetOutermost()->IsDirty() != DirtyBefore)
        return Fail(TEXT("EXTRACTION_SOURCE_PRESERVATION_FAILED"), TEXT("Source changed while constructing preview."));
    Candidate.SourceFingerprint = Before;
    Candidate.CandidateFingerprint = BuildPreviewCheckpoint(Candidate);
    Candidate.Report = MakeShared<FJsonObject>();
    Candidate.Report->SetBoolField(TEXT("success"), true);
    Candidate.Report->SetBoolField(TEXT("source_preserved"), true);
    Candidate.Report->SetBoolField(TEXT("compile_verified"), false);
    Candidate.Report->SetBoolField(TEXT("visual_equivalence_verified"), false);
    Candidate.Report->SetBoolField(TEXT("saved"), false);
    Candidate.Report->SetArrayField(TEXT("inputs"), InputReport); Candidate.Report->SetArrayField(TEXT("outputs"), OutputReport);
    Candidate.Report->SetObjectField(TEXT("function_layout"), FunctionLayout); Candidate.Report->SetObjectField(TEXT("material_layout"), MaterialLayout);
    Candidate.Report->SetStringField(TEXT("source_fingerprint"), Before); Candidate.Report->SetStringField(TEXT("candidate_fingerprint"), Candidate.CandidateFingerprint);
    Out = MoveTemp(Candidate);
    return true;
}

FString FVFXForgeMaterialFunctionExtraction::BuildPreviewCheckpoint(FVFXForgeFunctionExtractionPreview& Preview)
{
    if (!Preview.Material.IsValid() || !Preview.Function.IsValid() || !Preview.FunctionLayoutGraph.IsValid()) return FString();
    if (!Preview.BaselineMaterial.IsValid()) return FString();
    return BuildCheckpoint(*Preview.Material.Get()) + BuildCheckpoint(*Preview.FunctionLayoutGraph.Get())
        + BuildCheckpoint(*Preview.BaselineMaterial.Get());
}

bool FVFXForgeMaterialFunctionExtraction::ValidatePreviewCompilation(UMaterial& Source,
    FVFXForgeFunctionExtractionPreview& Preview, FString& Code, FString& Message)
{
    Code.Reset(); Message.Reset();
    auto Fail = [&](const TCHAR* C, const FString& M) {
        Code = C; Message = M;
        Preview.ApprovedCheckpoint.Reset(); Preview.ApprovedMaterialPlanId.Reset();
        Preview.bNativeCompileVerified = false; Preview.bNativeAppearanceVerified = false;
        if (Preview.Report.IsValid())
        {
            Preview.Report->SetBoolField(TEXT("compile_verified"), false);
            Preview.Report->SetBoolField(TEXT("visual_equivalence_verified"), false);
        }
        return false;
    };
    if (!IsInGameThread()) return Fail(TEXT("GAME_THREAD_REQUIRED"), TEXT("Preview compilation requires the game thread."));
    if (!Preview.Material.IsValid() || !Preview.Function.IsValid() || !Preview.Report.IsValid())
        return Fail(TEXT("EXTRACTION_PREVIEW_MISSING"), TEXT("Build a preview before requesting compilation."));
    if (Preview.Material->GetOutermost() != GetTransientPackage() || Preview.Function->GetOutermost() != GetTransientPackage())
        return Fail(TEXT("EXTRACTION_PREVIEW_OWNERSHIP"), TEXT("Only owned transient candidates can be compiled here."));
    const FString SourceBefore = BuildCheckpoint(Source);
    const bool DirtyBefore = Source.GetOutermost()->IsDirty();
    if (SourceBefore != Preview.SourceFingerprint)
        return Fail(TEXT("EXTRACTION_SOURCE_CHANGED"), TEXT("Source checkpoint changed after preview."));
    if (BuildPreviewCheckpoint(Preview) != Preview.CandidateFingerprint)
        return Fail(TEXT("EXTRACTION_PREVIEW_CHANGED"), TEXT("Candidate changed after preview; rebuild it before compilation."));
    Preview.Material->PostEditChange();
    Preview.BaselineMaterial->PostEditChange();
    Preview.BaselineMaterial->EnsureIsComplete();
    Preview.Material->EnsureIsComplete();
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 8
    const FMaterialResource* Resource = Preview.Material->GetMaterialResource(GMaxRHIShaderPlatform);
    const bool HadCompileError = Preview.Material->IsCompilingOrHadCompileError(GMaxRHIShaderPlatform);
#else
    const FMaterialResource* Resource = Preview.Material->GetMaterialResource(GMaxRHIFeatureLevel);
    const bool HadCompileError = Preview.Material->IsCompilingOrHadCompileError(GMaxRHIFeatureLevel);
#endif
    const bool Pending = Resource && !Resource->IsCompilationFinished();
    TArray<TSharedPtr<FJsonValue>> Errors;
    if (Resource) for (const FString& Error : Resource->GetCompileErrors())
        Errors.Add(MakeShared<FJsonValueString>(Error));
    Preview.Report->SetArrayField(TEXT("compile_errors"), Errors);
    Preview.Report->SetStringField(TEXT("shader_platform"), LexToString(GMaxRHIShaderPlatform));
    if (BuildCheckpoint(Source) != SourceBefore || Source.GetOutermost()->IsDirty() != DirtyBefore)
        return Fail(TEXT("EXTRACTION_SOURCE_PRESERVATION_FAILED"), TEXT("Source observations changed during candidate compilation."));
    if (Pending) return Fail(TEXT("EXTRACTION_COMPILE_PENDING"), TEXT("Native compilation did not finish; no approval is granted."));
    if (!Resource) return Fail(TEXT("EXTRACTION_COMPILER_UNAVAILABLE"), TEXT("No native material resource is available for the current platform."));
    if (!Errors.IsEmpty() || HadCompileError)
        return Fail(TEXT("EXTRACTION_COMPILE_FAILED"), TEXT("Native candidate compilation reported errors."));
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 8
    if (Preview.BaselineMaterial->IsCompilingOrHadCompileError(GMaxRHIShaderPlatform))
#else
    if (Preview.BaselineMaterial->IsCompilingOrHadCompileError(GMaxRHIFeatureLevel))
#endif
        return Fail(TEXT("EXTRACTION_BASELINE_COMPILE_FAILED"), TEXT("Baseline preview compilation was not healthy; equivalence cannot be evaluated."));
    if (BuildPreviewCheckpoint(Preview) != Preview.CandidateFingerprint)
        return Fail(TEXT("EXTRACTION_PREVIEW_CHANGED"), TEXT("Native compilation changed candidate source observations."));
    Preview.Report->SetBoolField(TEXT("compile_verified"), true);
    Preview.bNativeCompileVerified = true; Preview.bNativeAppearanceVerified = false;
    Preview.Report->SetBoolField(TEXT("visual_equivalence_verified"), false);
    Preview.ApprovedCheckpoint.Reset(); Preview.ApprovedMaterialPlanId.Reset();
    Preview.BeforeEvidencePath.Reset(); Preview.AfterEvidencePath.Reset();
    Preview.Report->SetBoolField(TEXT("saved"), false);
    return true;
}

bool FVFXForgeMaterialFunctionExtraction::ValidatePreviewAppearance(UMaterial& Source,
    FVFXForgeFunctionExtractionPreview& Preview, FString& Code, FString& Message)
{
    Code.Reset(); Message.Reset();
    if (!Preview.Report.IsValid()) { Code = TEXT("EXTRACTION_PREVIEW_MISSING"); Message = TEXT("Stage a candidate first."); return false; }
    Preview.Report->SetBoolField(TEXT("visual_equivalence_verified"), false);
    if (!ValidatePreviewCompilation(Source, Preview, Code, Message)) return false;
    const FString Checkpoint = BuildCheckpoint(Source); const bool Dirty = Source.GetOutermost()->IsDirty();
    TSharedPtr<FJsonObject> Comparison;
    if (!FVFXForgeVisualProbeOperations::CompareOwnedMaterialPreviews(*Preview.BaselineMaterial.Get(), *Preview.Material.Get(), Comparison))
    {
        Code = Comparison->GetStringField(TEXT("error_code")); Message = Comparison->GetStringField(TEXT("error_message")); return false;
    }
    Preview.Report->SetObjectField(TEXT("appearance_comparison"), Comparison);
    if (BuildCheckpoint(Source) != Checkpoint || Source.GetOutermost()->IsDirty() != Dirty || BuildPreviewCheckpoint(Preview) != Preview.CandidateFingerprint)
    { Code = TEXT("EXTRACTION_SOURCE_OR_PREVIEW_CHANGED"); Message = TEXT("Source or candidate changed during rendering."); return false; }
    if (!Comparison->GetBoolField(TEXT("equivalent")))
    { Code = TEXT("EXTRACTION_APPEARANCE_DIFFERENT"); Message = TEXT("Native before/after render exceeds the fixed comparison tolerance."); return false; }
    Preview.Report->SetBoolField(TEXT("visual_equivalence_verified"), true);
    Preview.bNativeAppearanceVerified = true;
    Preview.BeforeEvidencePath = Comparison->GetStringField(TEXT("before_path"));
    Preview.AfterEvidencePath = Comparison->GetStringField(TEXT("after_path"));
    Preview.BeforeEvidenceHash = Comparison->GetStringField(TEXT("before_image_md5"));
    Preview.AfterEvidenceHash = Comparison->GetStringField(TEXT("after_image_md5"));
    return true;
}

namespace
{
bool CheckExtractionEvidence(const FString& Path, const FString& Expected)
{
    FString Full = FPaths::ConvertRelativePathToFull(Path);
    FString Root = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("VFXForge/MaterialProbes"))) + TEXT("/");
    FPaths::NormalizeFilename(Full); FPaths::NormalizeFilename(Root);
    return !Path.IsEmpty() && !Expected.IsEmpty() && FPaths::CollapseRelativeDirectories(Full)
        && Full.StartsWith(Root, ESearchCase::IgnoreCase) && FPaths::GetExtension(Full) == TEXT("png")
        && IFileManager::Get().FileExists(*Full)
        && LexToString(FMD5Hash::HashFile(*Full)).Equals(Expected, ESearchCase::IgnoreCase);
}
FString ExtractionApprovalSignature(const FVFXForgeFunctionExtractionPlan& Plan, const FVFXForgeFunctionExtractionPreview& Preview,
    const FString& PlanId)
{
    TArray<FString> Selection;
    for (const FGuid& Guid : Plan.SelectedNodes) Selection.Add(Guid.ToString(EGuidFormats::Digits));
    Selection.Sort();
    return FMD5::HashAnsiString(*(Plan.BaselineFingerprint + TEXT("|") + Plan.BaselineDiskHash + TEXT("|") + Plan.DestinationPackage
        + TEXT("|") + FString::Join(Selection, TEXT(","))
        + TEXT("|") + Preview.CandidateFingerprint + TEXT("|") + PlanId
        + TEXT("|") + Preview.BeforeEvidencePath + TEXT("|") + Preview.BeforeEvidenceHash
        + TEXT("|") + Preview.AfterEvidencePath + TEXT("|") + Preview.AfterEvidenceHash));
}
}

bool FVFXForgeMaterialFunctionExtraction::ApprovePreview(UMaterial& Source,
    const FVFXForgeFunctionExtractionPlan& Plan, FVFXForgeFunctionExtractionPreview& Preview,
    const FString& ExpectedCandidate, const TArray<FGuid>& ConfirmedSelection,
    const FString& PlanId, FString& Code, FString& Message)
{
    Code.Reset(); Message.Reset(); Preview.ApprovedCheckpoint.Reset(); Preview.ApprovedMaterialPlanId.Reset();
    if (Preview.Report.IsValid()) Preview.Report->SetBoolField(TEXT("candidate_approved"), false);
    auto Fail = [&](const TCHAR* C, const FString& M) { Code=C; Message=M; return false; };
    if (!IsInGameThread()) return Fail(TEXT("GAME_THREAD_REQUIRED"), TEXT("Approval requires the game thread."));
    if (PlanId.IsEmpty()) return Fail(TEXT("MATERIAL_PLAN_REQUIRED"), TEXT("An approved matching MaterialAnalysis plan is required."));
    TArray<FGuid> Confirmed = ConfirmedSelection, Expected = Plan.SelectedNodes;
    Confirmed.Sort([](const FGuid& A,const FGuid& B){ return A.ToString() < B.ToString(); });
    Expected.Sort([](const FGuid& A,const FGuid& B){ return A.ToString() < B.ToString(); });
    if (Confirmed != Expected)
        return Fail(TEXT("EXTRACTION_SELECTION_NOT_CONFIRMED"), TEXT("Confirm the exact resolved GUID selection including source-owned parameters; duplicates are not accepted."));
    if (ExpectedCandidate.IsEmpty() || ExpectedCandidate != Preview.CandidateFingerprint
        || BuildPreviewCheckpoint(Preview) != ExpectedCandidate)
        return Fail(TEXT("EXTRACTION_PREVIEW_CHANGED"), TEXT("Approve the exact current candidate fingerprint returned by preview."));
    if (BuildCheckpoint(Source) != Plan.BaselineFingerprint || Preview.SourceFingerprint != Plan.BaselineFingerprint)
        return Fail(TEXT("EXTRACTION_SOURCE_CHANGED"), TEXT("Source changed after planning."));
    if (!Preview.Report.IsValid() || !Preview.bNativeCompileVerified || !Preview.bNativeAppearanceVerified
        || !CheckExtractionEvidence(Preview.BeforeEvidencePath, Preview.BeforeEvidenceHash)
        || !CheckExtractionEvidence(Preview.AfterEvidencePath, Preview.AfterEvidenceHash))
        return Fail(TEXT("EXTRACTION_EVIDENCE_UNAVAILABLE"), TEXT("Fresh compiled and measured image evidence must exist unchanged in this project's Saved directory."));
    Preview.ApprovedMaterialPlanId = PlanId;
    Preview.ApprovedCheckpoint = ExtractionApprovalSignature(Plan, Preview, PlanId);
    Preview.Report->SetBoolField(TEXT("candidate_approved"), true);
    Preview.Report->SetBoolField(TEXT("commit_ready"), false); // Disk preflight is still required at commit time.
    Preview.Report->SetBoolField(TEXT("commit_requires_disk_preflight"), true);
    Preview.Report->SetStringField(TEXT("approved_material_plan_id"), PlanId);
    return true;
}

bool FVFXForgeMaterialFunctionExtraction::ValidateApproval(UMaterial& Source,
    const FVFXForgeFunctionExtractionPlan& Plan, FVFXForgeFunctionExtractionPreview& Preview,
    const FString& PlanId, FString& Code, FString& Message)
{
    Code.Reset(); Message.Reset();
    auto Fail = [&](const TCHAR* C, const FString& M) {
        Code=C; Message=M; Preview.ApprovedCheckpoint.Reset(); Preview.ApprovedMaterialPlanId.Reset();
        if (Preview.Report.IsValid()) Preview.Report->SetBoolField(TEXT("candidate_approved"), false);
        return false;
    };
    if (!IsInGameThread()) return Fail(TEXT("GAME_THREAD_REQUIRED"), TEXT("Approval validation requires the game thread."));
    if (Preview.ApprovedCheckpoint.IsEmpty() || PlanId != Preview.ApprovedMaterialPlanId)
        return Fail(TEXT("EXTRACTION_NOT_APPROVED"), TEXT("This candidate was not approved with the requested MaterialAnalysis plan."));
    if (BuildCheckpoint(Source) != Plan.BaselineFingerprint || BuildPreviewCheckpoint(Preview) != Preview.CandidateFingerprint)
        return Fail(TEXT("EXTRACTION_SOURCE_OR_PREVIEW_CHANGED"), TEXT("Source or candidate changed; repeat planning, preview and approval."));
    if (!CheckExtractionEvidence(Preview.BeforeEvidencePath, Preview.BeforeEvidenceHash)
        || !CheckExtractionEvidence(Preview.AfterEvidencePath, Preview.AfterEvidenceHash))
        return Fail(TEXT("EXTRACTION_EVIDENCE_CHANGED"), TEXT("Image evidence disappeared or changed after approval."));
    if (Preview.ApprovedCheckpoint != ExtractionApprovalSignature(Plan, Preview, PlanId))
        return Fail(TEXT("EXTRACTION_APPROVAL_CHANGED"), TEXT("Selection, destination or evidence identity differs from the approved candidate."));
    return true;
}
