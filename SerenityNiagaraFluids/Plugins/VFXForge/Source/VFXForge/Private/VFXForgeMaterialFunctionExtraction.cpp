#include "VFXForgeMaterialFunctionExtraction.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpression.h"
#include "Materials/MaterialExpressionComment.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionMaterialFunctionCall.h"
#include "Materials/MaterialFunction.h"
#include "UObject/UnrealType.h"
#include "Misc/PackageName.h"
#include "HAL/FileManager.h"
#include "Runtime/Launch/Resources/Version.h"
#include "UObject/UObjectGlobals.h"
#include "VFXForgeMaterialInspection.h"
#include "VFXForgeMaterialGraphCleanup.h"
#include "Misc/SecureHash.h"
#include "UObject/Package.h"
#include "VFXForgeMaterialExtractionJournal.h"

namespace
{
bool IsParameter(UMaterialExpression* E)
{
    return E && (E->GetClass() == UMaterialExpressionScalarParameter::StaticClass()
        || E->GetClass() == UMaterialExpressionVectorParameter::StaticClass());
}
bool IsCandidateClass(UMaterialExpression* E)
{
    // Copy adapters are deliberately NOT certified by this analysis-only allowlist.
    static const TSet<FString> Names = {
        TEXT("MaterialExpressionConstant"), TEXT("MaterialExpressionConstant2Vector"),
        TEXT("MaterialExpressionConstant3Vector"), TEXT("MaterialExpressionConstant4Vector"),
        TEXT("MaterialExpressionTextureCoordinate"), TEXT("MaterialExpressionAdd"),
        TEXT("MaterialExpressionSubtract"), TEXT("MaterialExpressionMultiply"),
        TEXT("MaterialExpressionDivide"), TEXT("MaterialExpressionComponentMask")
    };
    return IsParameter(E) || (E->GetClass()->GetOutermost()->GetName()==TEXT("/Script/Engine") && Names.Contains(E->GetClass()->GetName()));
}
bool Inside(const UMaterialExpression& E, const UMaterialExpressionComment& C)
{
    const int64 X = E.MaterialExpressionEditorX, Y = E.MaterialExpressionEditorY;
    return X >= C.MaterialExpressionEditorX && Y >= C.MaterialExpressionEditorY
        && X < int64(C.MaterialExpressionEditorX) + C.SizeX
        && Y < int64(C.MaterialExpressionEditorY) + C.SizeY;
}
bool ValidateFunctionReferences(UMaterial& Material,FString& Code,FString& Message)
{
    auto Fail=[&](const TCHAR* C,const FString& M){Code=C;Message=M;return false;};
    TMap<UMaterialFunction*,TArray<UMaterialFunction*>> Dependencies;
    TArray<UMaterialFunction*> Pending;
    auto Collect=[&](const TArray<TObjectPtr<UMaterialExpression>>& Nodes,TArray<UMaterialFunction*>& Children)->bool
    {
        for(UMaterialExpression* Node:Nodes)
        {
            if(!Node)return Fail(TEXT("EXTRACTION_FUNCTION_GRAPH_INVALID"),TEXT("A dependency graph contains a null expression."));
            if(Node->IsA<UMaterialExpressionCustom>())
                return Fail(TEXT("EXTRACTION_CUSTOM_HLSL_UNSUPPORTED"),TEXT("Owned comparison compiles the complete material; Custom HLSL is outside the initial extraction scope: ")+Node->GetPathName());
            if(auto* Call=Cast<UMaterialExpressionMaterialFunctionCall>(Node))
            {
                if(!Call->MaterialFunction || Call->MaterialFunction->GetClass()!=UMaterialFunction::StaticClass())
                    return Fail(TEXT("EXTRACTION_FUNCTION_REFERENCE_UNSUPPORTED"),TEXT("Only resolved base MaterialFunction dependency graphs have a bounded reference adapter: ")+Call->GetPathName());
                Children.AddUnique(CastChecked<UMaterialFunction>(Call->MaterialFunction));
            }
        }
        return true;
    };
    if(!Collect(Material.GetExpressionCollection().Expressions,Pending))return false;
    int32 TotalNodes=Material.GetExpressionCollection().Expressions.Num();
    for(int32 Cursor=0;Cursor<Pending.Num();++Cursor)
    {
        if(Pending.Num()>64)return Fail(TEXT("EXTRACTION_FUNCTION_GRAPH_LIMIT"),TEXT("Function dependency count exceeds64 before native compilation."));
        UMaterialFunction* Function=Pending[Cursor];
        const auto* Property=FindFProperty<FObjectPropertyBase>(Function->GetClass(),TEXT("EditorOnlyData"));
        UObject* Data=Property ? Property->GetObjectPropertyValue_InContainer(Function) : nullptr;
        if(!Data || !Data->IsA<UMaterialFunctionEditorOnlyData>() || Data->GetOuter()!=Function)
            return Fail(TEXT("EXTRACTION_FUNCTION_EDITOR_DATA_INVALID"),TEXT("Function editor data is unavailable or has invalid ownership: ")+Function->GetPathName());
        const auto& Nodes=Function->GetExpressionCollection().Expressions;
        TotalNodes+=Nodes.Num();
        if(TotalNodes>FVFXForgeMaterialFunctionExtraction::MaxGraphNodes)
            return Fail(TEXT("EXTRACTION_FUNCTION_GRAPH_LIMIT"),TEXT("Source plus unique dependency graphs exceed512 expressions before native compilation."));
        TArray<UMaterialFunction*> Children;if(!Collect(Nodes,Children))return false;
        Dependencies.Add(Function,Children);
        for(auto* Child:Children)Pending.AddUnique(Child);
        TMap<UMaterialExpression*,int32> Degrees;TMap<UMaterialExpression*,TArray<UMaterialExpression*>> Consumers;
        for(UMaterialExpression* Node:Nodes)
        {
            if(Degrees.Contains(Node))return Fail(TEXT("EXTRACTION_FUNCTION_GRAPH_INVALID"),TEXT("A dependency collection repeats an expression: ")+Function->GetPathName());
            Degrees.Add(Node,0);
        }
        for(UMaterialExpression* Node:Nodes)
            for(int32 Pin=0;FExpressionInput* Input=Node->GetInput(Pin);++Pin)
            {
                if(Pin>=128)return Fail(TEXT("EXTRACTION_PIN_LIMIT"),TEXT("Dependency input count exceeds128: ")+Node->GetPathName());
                if(!Input->Expression)continue;
                if(!Degrees.Contains(Input->Expression) || !Input->Expression->GetOutputs().IsValidIndex(Input->OutputIndex))
                    return Fail(TEXT("EXTRACTION_FUNCTION_GRAPH_INVALID"),TEXT("Dependency wire leaves its graph or uses an invalid output: ")+Node->GetPathName());
                ++Degrees[Node];Consumers.FindOrAdd(Input->Expression).Add(Node);
            }
        TArray<UMaterialExpression*> Queue;for(const auto& Pair:Degrees)if(Pair.Value==0)Queue.Add(Pair.Key);
        int32 Visited=0;while(Visited<Queue.Num())for(auto* Consumer:Consumers.FindRef(Queue[Visited++]))if(--Degrees[Consumer]==0)Queue.Add(Consumer);
        if(Visited!=Nodes.Num())return Fail(TEXT("EXTRACTION_FUNCTION_GRAPH_CYCLE"),TEXT("Dependency expression graph contains a cycle: ")+Function->GetPathName());
    }
    TMap<UMaterialFunction*,int32> Degrees;TMap<UMaterialFunction*,TArray<UMaterialFunction*>> Consumers;
    for(auto* Function:Pending)Degrees.Add(Function,Dependencies.FindChecked(Function).Num());
    for(const auto& Pair:Dependencies)for(auto* Child:Pair.Value)Consumers.FindOrAdd(Child).Add(Pair.Key);
    TArray<UMaterialFunction*> Queue;for(const auto& Pair:Degrees)if(Pair.Value==0)Queue.Add(Pair.Key);
    int32 Visited=0;while(Visited<Queue.Num())for(auto* Consumer:Consumers.FindRef(Queue[Visited++]))if(--Degrees[Consumer]==0)Queue.Add(Consumer);
    if(Visited!=Pending.Num())return Fail(TEXT("EXTRACTION_FUNCTION_REFERENCE_CYCLE"),TEXT("MaterialFunction references contain a cycle; no native type traversal or compilation was requested."));
    return true;
}
FVFXForgeFunctionBoundary Boundary(const FExpressionInput& Input, const FGuid& Target, int32 Index, int32 Property)
{
    FVFXForgeFunctionBoundary B;
    B.SourceGuid = Input.Expression->MaterialExpressionGuid;
    B.TargetGuid = Target; B.TargetInputIndex = Index; B.MaterialProperty = Property;
    B.OutputIndex = Input.OutputIndex;
    B.Mask = Input.Mask; B.MaskR = Input.MaskR; B.MaskG = Input.MaskG;
    B.MaskB = Input.MaskB; B.MaskA = Input.MaskA;
#if ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 8
    if(IsCandidateClass(Input.Expression))B.NativeOutputTypeHint = uint32(Input.Expression->GetOutputValueType(Input.OutputIndex));
#else
    if(IsCandidateClass(Input.Expression))B.NativeOutputTypeHint = Input.Expression->GetOutputType(Input.OutputIndex);
#endif
    return B;
}
}

FString FVFXForgeMaterialFunctionExtraction::BuildCheckpoint(UMaterial& Material)
{
    return FMD5::HashAnsiString(*(FVFXForgeMaterialInspection::BuildGraphFingerprint(Material)
        + FVFXForgeMaterialGraphCleanup::BaselineSignature(Material)));
}

bool FVFXForgeMaterialFunctionExtraction::Analyze(UMaterial& Material, const TArray<FGuid>& NodeGuids,
    const FGuid& CommentGuid, const FString& DestinationPackage,
    FVFXForgeFunctionExtractionPlan& OutPlan, FString& OutCode, FString& OutMessage)
{
    OutPlan = FVFXForgeFunctionExtractionPlan();
    OutCode.Reset(); OutMessage.Reset();
    auto Fail = [&](const TCHAR* Code, const FString& Message)
    { OutCode = Code; OutMessage = Message; return false; };
    if (!IsInGameThread()) return Fail(TEXT("GAME_THREAD_REQUIRED"), TEXT("Extraction preflight requires the game thread."));
    if (!Material.GetPathName().StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive))
        return Fail(TEXT("EXTRACTION_TARGET_NOT_PROJECT_ASSET"), TEXT("Use a project Material."));
    if ((NodeGuids.Num() == 0) == !CommentGuid.IsValid())
        return Fail(TEXT("EXTRACTION_SELECTION_REQUIRED"), TEXT("Choose exactly one node GUID list or comment GUID."));
    if (NodeGuids.Num() > MaxSelectedNodes)
        return Fail(TEXT("EXTRACTION_SELECTION_LIMIT"), TEXT("Selection exceeds 128 nodes."));
    FText PathReason;
    if (!DestinationPackage.StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive)
        || !FPackageName::IsValidLongPackageName(DestinationPackage, false, &PathReason)
        || DestinationPackage.Contains(TEXT(".")))
        return Fail(TEXT("EXTRACTION_INVALID_DESTINATION"), TEXT("Provide a new /Game/ long package name without an object suffix."));
    FString ExistingFilename;
    if (FindPackage(nullptr, *DestinationPackage)
        || FPackageName::DoesPackageExist(DestinationPackage, &ExistingFilename)
        || IFileManager::Get().FileExists(*FPackageName::LongPackageNameToFilename(DestinationPackage, FPackageName::GetAssetPackageExtension())))
        return Fail(TEXT("EXTRACTION_DESTINATION_EXISTS"), TEXT("Destination is already loaded or exists on disk. Overwrite is refused."));

    const auto& Collection = Material.GetExpressionCollection();
    if (Collection.Expressions.Num() > MaxGraphNodes)
        return Fail(TEXT("EXTRACTION_GRAPH_LIMIT"), TEXT("Graph exceeds 512 nodes before traversal."));
    TMap<FGuid, UMaterialExpression*> Nodes;
    TSet<FGuid> AllGuids;
    for (UMaterialExpression* E : Collection.Expressions)
    {
        if (!E || !E->MaterialExpressionGuid.IsValid() || AllGuids.Contains(E->MaterialExpressionGuid))
            return Fail(TEXT("EXTRACTION_AMBIGUOUS_IDENTITY"), TEXT("Every graph node must have a unique valid GUID."));
        Nodes.Add(E->MaterialExpressionGuid, E); AllGuids.Add(E->MaterialExpressionGuid);
    }
    UMaterialExpressionComment* SelectedComment = nullptr;
    for (UMaterialExpressionComment* C : Collection.EditorComments)
    {
        if (!C || !C->MaterialExpressionGuid.IsValid() || AllGuids.Contains(C->MaterialExpressionGuid))
            return Fail(TEXT("EXTRACTION_AMBIGUOUS_IDENTITY"), TEXT("Comment identity is invalid or shared."));
        AllGuids.Add(C->MaterialExpressionGuid);
        if (C->MaterialExpressionGuid == CommentGuid) SelectedComment = C;
    }
    TSet<FGuid> Selected;
    if (CommentGuid.IsValid())
    {
        if (!SelectedComment || SelectedComment->SizeX <= 0 || SelectedComment->SizeY <= 0)
            return Fail(TEXT("EXTRACTION_COMMENT_NOT_FOUND"), TEXT("Comment must resolve to a positive bounded region."));
        for (const auto& Pair : Nodes)
        {
            if (!Inside(*Pair.Value, *SelectedComment)) continue;
            for (UMaterialExpressionComment* Other : Collection.EditorComments)
            {
                if (Other != SelectedComment && Inside(*Pair.Value, *Other))
                    return Fail(TEXT("EXTRACTION_COMMENT_OVERLAP"), TEXT("Selected node belongs to overlapping comments. Select explicit GUIDs to resolve ownership."));
            }
            Selected.Add(Pair.Key);
        }
    }
    else
    {
        for (const FGuid& Guid : NodeGuids)
        {
            if (!Guid.IsValid() || !Nodes.Contains(Guid))
                return Fail(TEXT("EXTRACTION_NODE_NOT_FOUND"), TEXT("Node GUID does not resolve in the target graph."));
            if (Selected.Contains(Guid))
                return Fail(TEXT("EXTRACTION_DUPLICATE_SELECTION"), TEXT("Repeated node GUID is refused."));
            Selected.Add(Guid);
        }
    }
    if (Selected.IsEmpty() || Selected.Num() > MaxSelectedNodes)
        return Fail(TEXT("EXTRACTION_SELECTION_LIMIT"), TEXT("Resolved selection must contain 1 to 128 nodes."));
    for (const FGuid& Guid : Selected)
    {
        UMaterialExpression* E = Nodes[Guid];
        if (!IsCandidateClass(E))
            return Fail(TEXT("EXTRACTION_UNSUPPORTED_NODE"), FString::Printf(TEXT("No extraction adapter candidate for %s (%s)."), *E->GetClass()->GetName(), *Guid.ToString()));
    }

    // Kahn preflight visits the entire graph, including disconnected nodes, without recursive calls.
    TMap<FGuid, int32> Degrees;
    TMap<FGuid, TArray<FGuid>> Consumers;
    for (const auto& Pair : Nodes) Degrees.Add(Pair.Key, 0);
    for (const auto& Pair : Nodes)
    {
        for (int32 I = 0; FExpressionInput* Input = Pair.Value->GetInput(I); ++I)
        {
            if (I >= 128) return Fail(TEXT("EXTRACTION_PIN_LIMIT"), TEXT("Node input count exceeds 128 before traversal."));
            if (!Input->Expression) continue; // Inline node defaults are preserved by a later copy adapter.
            const FGuid Source = Input->Expression->MaterialExpressionGuid;
            if (!Nodes.Contains(Source) || Nodes[Source] != Input->Expression)
                return Fail(TEXT("EXTRACTION_EXTERNAL_NODE_REFERENCE"), TEXT("A wire references an expression outside the material collection."));
            if (!Input->Expression->GetOutputs().IsValidIndex(Input->OutputIndex))
                return Fail(TEXT("EXTRACTION_INVALID_OUTPUT_INDEX"), TEXT("A wire uses an invalid source output."));
            ++Degrees[Pair.Key]; Consumers.FindOrAdd(Source).Add(Pair.Key);
        }
    }
    TArray<FGuid> Queue;
    for (const auto& Pair : Degrees) if (Pair.Value == 0) Queue.Add(Pair.Key);
    int32 Visited = 0;
    while (Visited < Queue.Num())
    {
        const FGuid Current = Queue[Visited++];
        for (const FGuid& Consumer : Consumers.FindRef(Current))
            if (--Degrees[Consumer] == 0) Queue.Add(Consumer);
    }
    if (Visited != Nodes.Num()) return Fail(TEXT("EXTRACTION_GRAPH_CYCLE"), TEXT("Graph contains a cycle; native recursive type analysis was not invoked."));
    if(!ValidateFunctionReferences(Material,OutCode,OutMessage))return false;

    FVFXForgeFunctionExtractionPlan Candidate;
    Candidate.DestinationPackage = DestinationPackage;
    Candidate.SelectedNodes = Selected.Array();
    Candidate.SelectedNodes.Sort([](const FGuid& A, const FGuid& B) { return A.ToString() < B.ToString(); });
    TSet<FGuid> Internal;
    for (const FGuid& Guid : Candidate.SelectedNodes)
    {
        if (IsParameter(Nodes[Guid])) Candidate.SourceOwnedParameters.Add(Guid);
        else { Candidate.InternalNodes.Add(Guid); Internal.Add(Guid); }
    }
    if (Internal.IsEmpty()) return Fail(TEXT("EXTRACTION_NO_INTERNAL_NODES"), TEXT("Parameters stay in the source material; select at least one non-parameter node."));
    // Iterate stable GUID order so input/output consumer lists are independent of collection order.
    TArray<FGuid> Ordered; Nodes.GetKeys(Ordered);
    Ordered.Sort([](const FGuid& A, const FGuid& B) { return A.ToString() < B.ToString(); });
    for (const FGuid& Guid : Ordered)
    {
        UMaterialExpression* E = Nodes[Guid];
        for (int32 I = 0; FExpressionInput* Input = E->GetInput(I); ++I)
        {
            if (!Input->Expression) continue;
            const bool FromInside = Internal.Contains(Input->Expression->MaterialExpressionGuid);
            const bool ToInside = Internal.Contains(Guid);
            if (ToInside && !FromInside) Candidate.Incoming.Add(Boundary(*Input, Guid, I, INDEX_NONE));
            if (FromInside && !ToInside) Candidate.Outgoing.Add(Boundary(*Input, Guid, I, INDEX_NONE));
        }
    }
    for (int32 P = 0; P < int32(MP_MAX); ++P)
    {
        FExpressionInput* Input = Material.GetExpressionInputForProperty(EMaterialProperty(P));
        if (!Input || !Input->Expression || !Internal.Contains(Input->Expression->MaterialExpressionGuid)) continue;
        if (!Input->Expression->GetOutputs().IsValidIndex(Input->OutputIndex))
            return Fail(TEXT("EXTRACTION_INVALID_OUTPUT_INDEX"), TEXT("Material output uses an invalid source output."));
        Candidate.Outgoing.Add(Boundary(*Input, FGuid(), INDEX_NONE, P));
    }
    if (Candidate.Outgoing.IsEmpty())
        return Fail(TEXT("EXTRACTION_NO_BOUNDARY_OUTPUT"), TEXT("Selection has no output consumed outside the region."));
    Candidate.BaselineFingerprint = BuildCheckpoint(Material);
    const FString SourceFile=FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(Material.GetOutermost()->GetName(),FPackageName::GetAssetPackageExtension()));
    if(FVFXForgeMaterialExtractionJournal::ValidateDiskPath(SourceFile) && IFileManager::Get().FileExists(*SourceFile))
        Candidate.BaselineDiskHash=LexToString(FMD5Hash::HashFile(*SourceFile));
    OutPlan = MoveTemp(Candidate);
    return true;
}
