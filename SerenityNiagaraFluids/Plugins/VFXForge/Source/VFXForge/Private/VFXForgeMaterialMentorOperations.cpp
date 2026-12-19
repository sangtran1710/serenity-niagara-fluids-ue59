#include "VFXForgeMaterialMentorOperations.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "IMaterialEditor.h"
#include "MaterialEditorUtilities.h"
#include "MaterialGraph/MaterialGraphNode.h"
#include "MaterialGraph/MaterialGraphNode_Comment.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpression.h"
#include "Materials/MaterialExpressionComment.h"
#include "Materials/MaterialExpressionNamedReroute.h"
#include "Materials/MaterialInterface.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/UObjectIterator.h"
#include "VFXForgeMaterialInspection.h"
#include "VFXForgeMaterialOperationModel.h"

namespace
{
struct FMaterialGraphEdge
{
	UMaterialExpression* Source = nullptr;
	int32 SourceOutputIndex = 0;
	UMaterialExpression* Target = nullptr;
	FName TargetInputName;
	FString MaterialOutputName;
	// Declaration -> usage link: no wire exists, the usage reads the declaration by reference.
	bool bNamedReroute = false;
};

struct FTraversalResult
{
	TArray<TSharedPtr<FJsonValue>> Nodes;
	TArray<TSharedPtr<FJsonValue>> Connections;
	bool bTruncated = false;
	bool bDepthLimited = false;
};

TSharedRef<FJsonObject> MakeMentorError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), false);
	Result->SetStringField(TEXT("error_code"), Code);
	Result->SetStringField(TEXT("error_message"), Message);
	return Result;
}

FString MakeExpressionHandle(const UMaterialExpression& Expression, bool& bOutIsStable)
{
	if (Expression.MaterialExpressionGuid.IsValid())
	{
		bOutIsStable = true;
		return FString::Printf(TEXT("material-expression:%s"), *Expression.MaterialExpressionGuid.ToString());
	}

	bOutIsStable = false;
	return FString::Printf(TEXT("unstable-expression:%s"), *Expression.GetPathName());
}

FString MakeMaterialOutputHandle(const FString& MaterialInput)
{
	return TEXT("material_output:") + MaterialInput;
}

FString GetOutputName(UMaterialExpression& Expression, const int32 OutputIndex)
{
	const TArray<FExpressionOutput>& Outputs = Expression.GetOutputs();
	return Outputs.IsValidIndex(OutputIndex) ? Outputs[OutputIndex].OutputName.ToString() : FString();
}

TSharedRef<FJsonObject> MakeExpressionSummary(UMaterialExpression& Expression)
{
	bool bHasStableHandle = false;
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("node_handle"), MakeExpressionHandle(Expression, bHasStableHandle));
	Result->SetBoolField(TEXT("handle_is_stable"), bHasStableHandle);
	Result->SetStringField(TEXT("class"), Expression.GetClass()->GetName());
	Result->SetStringField(TEXT("description"), Expression.GetDescription());
	Result->SetNumberField(TEXT("editor_x"), Expression.MaterialExpressionEditorX);
	Result->SetNumberField(TEXT("editor_y"), Expression.MaterialExpressionEditorY);
	if (Expression.HasAParameterName())
	{
		const FName ParameterName = Expression.GetParameterName();
		if (!ParameterName.IsNone())
		{
			Result->SetStringField(TEXT("parameter_name"), ParameterName.ToString());
		}
	}
	if (const UMaterialExpressionNamedRerouteDeclaration* Declaration = Cast<UMaterialExpressionNamedRerouteDeclaration>(&Expression))
	{
		Result->SetStringField(TEXT("named_reroute_role"), TEXT("declaration"));
		Result->SetStringField(TEXT("named_reroute_name"), Declaration->Name.ToString());
	}
	else if (const UMaterialExpressionNamedRerouteUsage* Usage = Cast<UMaterialExpressionNamedRerouteUsage>(&Expression))
	{
		Result->SetStringField(TEXT("named_reroute_role"), TEXT("usage"));
		if (IsValid(Usage->Declaration))
		{
			Result->SetStringField(TEXT("named_reroute_name"), Usage->Declaration->Name.ToString());
		}
	}
	return Result;
}

TSharedRef<FJsonObject> MakeCommentSummary(UMaterialExpressionComment& Comment)
{
	bool bHasStableHandle = false;
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("comment_handle"), MakeExpressionHandle(Comment, bHasStableHandle));
	Result->SetBoolField(TEXT("handle_is_stable"), bHasStableHandle);
	Result->SetStringField(TEXT("text"), Comment.Text);
	Result->SetNumberField(TEXT("editor_x"), Comment.MaterialExpressionEditorX);
	Result->SetNumberField(TEXT("editor_y"), Comment.MaterialExpressionEditorY);
	Result->SetNumberField(TEXT("size_x"), Comment.SizeX);
	Result->SetNumberField(TEXT("size_y"), Comment.SizeY);
	return Result;
}

TSharedRef<FJsonObject> MakeConnectionSummary(const FMaterialGraphEdge& Edge)
{
	bool bSourceStable = false;
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("source_node_handle"), MakeExpressionHandle(*Edge.Source, bSourceStable));
	Result->SetBoolField(TEXT("source_handle_is_stable"), bSourceStable);
	Result->SetNumberField(TEXT("source_output_index"), Edge.SourceOutputIndex);
	const FString OutputName = GetOutputName(*Edge.Source, Edge.SourceOutputIndex);
	if (!OutputName.IsEmpty())
	{
		Result->SetStringField(TEXT("source_output_name"), OutputName);
	}
	if (Edge.Target)
	{
		bool bTargetStable = false;
		Result->SetStringField(TEXT("target_node_handle"), MakeExpressionHandle(*Edge.Target, bTargetStable));
		Result->SetBoolField(TEXT("target_handle_is_stable"), bTargetStable);
		Result->SetStringField(TEXT("target_input_name"), Edge.TargetInputName.ToString());
		if (Edge.bNamedReroute)
		{
			Result->SetStringField(TEXT("connection_kind"), TEXT("named_reroute"));
		}
	}
	else
	{
		Result->SetStringField(TEXT("target_material_output"), Edge.MaterialOutputName);
		Result->SetStringField(TEXT("target_ref"), MakeMaterialOutputHandle(Edge.MaterialOutputName));
	}
	return Result;
}

void BuildGraphEdges(UMaterial& Material, TArray<FMaterialGraphEdge>& OutEdges)
{
	for (UMaterialExpression* Target : Material.GetExpressionCollection().Expressions)
	{
		if (!Target)
		{
			continue;
		}
		for (int32 InputIndex = 0; FExpressionInput* Input = Target->GetInput(InputIndex); ++InputIndex)
		{
			if (!Input || !Input->Expression)
			{
				continue;
			}
			FName InputName = Target->GetInputName(InputIndex);
			if (InputName.IsNone())
			{
				InputName = Input->InputName;
			}
			FMaterialGraphEdge& Edge = OutEdges.AddDefaulted_GetRef();
			Edge.Source = Input->Expression;
			Edge.SourceOutputIndex = Input->OutputIndex;
			Edge.Target = Target;
			Edge.TargetInputName = InputName;
		}
		if (UMaterialExpressionNamedRerouteUsage* Usage = Cast<UMaterialExpressionNamedRerouteUsage>(Target))
		{
			if (IsValid(Usage->Declaration))
			{
				FMaterialGraphEdge& Edge = OutEdges.AddDefaulted_GetRef();
				Edge.Source = Usage->Declaration;
				Edge.SourceOutputIndex = 0;
				Edge.Target = Target;
				Edge.TargetInputName = TEXT("NamedReroute");
				Edge.bNamedReroute = true;
			}
		}
	}

	for (const TPair<FString, EMaterialProperty>& Pair : FVFXForgeMaterialOperationModel::GetAllowedMaterialOutputTable())
	{
		FExpressionInput* Input = Material.GetExpressionInputForProperty(Pair.Value);
		if (!Input || !Input->Expression)
		{
			continue;
		}
		FMaterialGraphEdge& Edge = OutEdges.AddDefaulted_GetRef();
		Edge.Source = Input->Expression;
		Edge.SourceOutputIndex = Input->OutputIndex;
		Edge.MaterialOutputName = Pair.Key;
	}
}

bool ParseStableExpressionHandle(const FString& Handle, FGuid& OutGuid)
{
	constexpr TCHAR Prefix[] = TEXT("material-expression:");
	if (!Handle.StartsWith(Prefix))
	{
		return false;
	}
	return FGuid::Parse(Handle.RightChop(UE_ARRAY_COUNT(Prefix) - 1), OutGuid);
}

UMaterialExpression* FindExpressionByHandle(UMaterial& Material, const FString& Handle)
{
	FGuid Guid;
	if (!ParseStableExpressionHandle(Handle, Guid))
	{
		return nullptr;
	}
	for (UMaterialExpression* Expression : Material.GetExpressionCollection().Expressions)
	{
		if (Expression && Expression->MaterialExpressionGuid == Guid)
		{
			return Expression;
		}
	}
	return nullptr;
}

UMaterialExpressionComment* FindCommentByHandle(UMaterial& Material, const FString& Handle)
{
	FGuid Guid;
	if (!ParseStableExpressionHandle(Handle, Guid))
	{
		return nullptr;
	}
	for (UMaterialExpressionComment* Comment : Material.GetExpressionCollection().EditorComments)
	{
		if (Comment && Comment->MaterialExpressionGuid == Guid)
		{
			return Comment;
		}
	}
	return nullptr;
}

bool ResolveMaterialOutput(const FString& StartRef, EMaterialProperty& OutProperty, FString& OutName)
{
	constexpr TCHAR Prefix[] = TEXT("material_output:");
	if (!StartRef.StartsWith(Prefix))
	{
		return false;
	}
	OutName = StartRef.RightChop(UE_ARRAY_COUNT(Prefix) - 1);
	for (const TPair<FString, EMaterialProperty>& Pair : FVFXForgeMaterialOperationModel::GetAllowedMaterialOutputTable())
	{
		if (Pair.Key == OutName)
		{
			OutProperty = Pair.Value;
			return true;
		}
	}
	return false;
}

FTraversalResult TraceDirection(
	UMaterialExpression& StartExpression,
	const bool bUpstream,
	const int32 MaxDepth,
	const int32 MaxNodes,
	const TArray<FMaterialGraphEdge>& Edges,
	const TArray<FMaterialGraphEdge>& InitialConnections)
{
	FTraversalResult Result;
	TMultiMap<UMaterialExpression*, int32> EdgeIndices;
	for (int32 EdgeIndex = 0; EdgeIndex < Edges.Num(); ++EdgeIndex)
	{
		const FMaterialGraphEdge& Edge = Edges[EdgeIndex];
		if (bUpstream && Edge.Target)
		{
			EdgeIndices.Add(Edge.Target, EdgeIndex);
		}
		else if (!bUpstream && Edge.Source)
		{
			EdgeIndices.Add(Edge.Source, EdgeIndex);
		}
	}

	struct FQueuedExpression
	{
		UMaterialExpression* Expression = nullptr;
		int32 Depth = 0;
	};
	TArray<FQueuedExpression> Queue;
	TSet<UMaterialExpression*> Included;
	TSet<int32> IncludedEdges;
	auto AddExpression = [&Result, &Queue, &Included, MaxNodes](UMaterialExpression* Expression, const int32 Depth)
	{
		if (!Expression || Included.Contains(Expression))
		{
			return true;
		}
		if (Included.Num() >= MaxNodes)
		{
			Result.bTruncated = true;
			return false;
		}
		Included.Add(Expression);
		Result.Nodes.Add(MakeShared<FJsonValueObject>(MakeExpressionSummary(*Expression)));
		Queue.Add(FQueuedExpression{ Expression, Depth });
		return true;
	};

	AddExpression(&StartExpression, 0);
	for (const FMaterialGraphEdge& InitialConnection : InitialConnections)
	{
		Result.Connections.Add(MakeShared<FJsonValueObject>(MakeConnectionSummary(InitialConnection)));
	}

	for (int32 QueueIndex = 0; QueueIndex < Queue.Num(); ++QueueIndex)
	{
		const FQueuedExpression Current = Queue[QueueIndex];
		TArray<int32> RelatedEdges;
		EdgeIndices.MultiFind(Current.Expression, RelatedEdges);
		if (Current.Depth >= MaxDepth)
		{
			Result.bDepthLimited = !RelatedEdges.IsEmpty();
			continue;
		}
		for (const int32 EdgeIndex : RelatedEdges)
		{
			const FMaterialGraphEdge& Edge = Edges[EdgeIndex];
			UMaterialExpression* Next = bUpstream ? Edge.Source : Edge.Target;
			if (!Next)
			{
				if (!bUpstream && !IncludedEdges.Contains(EdgeIndex))
				{
					IncludedEdges.Add(EdgeIndex);
					Result.Connections.Add(MakeShared<FJsonValueObject>(MakeConnectionSummary(Edge)));
				}
				continue;
			}
			if (AddExpression(Next, Current.Depth + 1) && !IncludedEdges.Contains(EdgeIndex))
			{
				IncludedEdges.Add(EdgeIndex);
				Result.Connections.Add(MakeShared<FJsonValueObject>(MakeConnectionSummary(Edge)));
			}
		}
	}
	return Result;
}

TSharedRef<FJsonObject> MakeTraversalObject(const FTraversalResult& Traversal)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetNumberField(TEXT("returned_node_count"), Traversal.Nodes.Num());
	Result->SetNumberField(TEXT("returned_connection_count"), Traversal.Connections.Num());
	Result->SetBoolField(TEXT("truncated"), Traversal.bTruncated);
	Result->SetBoolField(TEXT("depth_limited"), Traversal.bDepthLimited);
	Result->SetArrayField(TEXT("nodes"), Traversal.Nodes);
	Result->SetArrayField(TEXT("connections"), Traversal.Connections);
	return Result;
}

bool LoadMentorMaterial(const FString& AssetPath, UMaterial*& OutMaterial, TSharedPtr<FJsonObject>& OutResult)
{
	FString ErrorCode;
	FString ErrorMessage;
	OutMaterial = FVFXForgeMaterialInspection::LoadMaterial(AssetPath, ErrorCode, ErrorMessage);
	if (!OutMaterial)
	{
		OutResult = MakeMentorError(ErrorCode, ErrorMessage);
		return false;
	}
	return true;
}
}

bool FVFXForgeMaterialMentorOperations::GetEditorContext(const FString& AssetPathFilter, TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = MakeMentorError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Material Editor context must be read on the Unreal game thread."));
		return false;
	}
	if (!GEditor)
	{
		OutResult = MakeMentorError(TEXT("EDITOR_UNAVAILABLE"), TEXT("The Unreal Editor is not available."));
		return false;
	}

	UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	if (!AssetEditorSubsystem)
	{
		OutResult = MakeMentorError(TEXT("ASSET_EDITOR_SUBSYSTEM_UNAVAILABLE"), TEXT("The Asset Editor subsystem is unavailable."));
		return false;
	}

	TArray<TSharedPtr<FJsonValue>> Contexts;
	TSet<FString> SeenMaterialPaths;
	TArray<UObject*> Candidates = AssetEditorSubsystem->GetAllEditedAssets();
	// Docked UE 5.7 editors can be missing from GetAllEditedAssets. Resolve
	// only real assets owned by an editor, never transient objects by name.
	for (TObjectIterator<UMaterialInterface> It; It; ++It)
	{
		if (It->IsAsset() && AssetEditorSubsystem->FindEditorForAsset(*It, false))
		{
			Candidates.AddUnique(*It);
		}
	}
	for (UObject* EditedAsset : Candidates)
	{
		if (!EditedAsset)
		{
			continue;
		}
		IAssetEditorInstance* Instance = AssetEditorSubsystem->FindEditorForAsset(EditedAsset, false);
		if (!Instance || Instance->GetEditorName() != TEXT("MaterialEditor"))
		{
			continue;
		}
		IMaterialEditor* MaterialEditor = static_cast<IMaterialEditor*>(Instance);
		UMaterialInterface* MaterialInterface = MaterialEditor->GetMaterialInterface();
		if (!MaterialInterface)
		{
			continue;
		}
		const FString MaterialPath = MaterialInterface->GetPathName();
		if (!AssetPathFilter.IsEmpty() && AssetPathFilter != MaterialPath && AssetPathFilter != EditedAsset->GetPathName())
		{
			continue;
		}
		if (SeenMaterialPaths.Contains(MaterialPath))
		{
			continue;
		}
		SeenMaterialPaths.Add(MaterialPath);

		TSharedRef<FJsonObject> Context = MakeShared<FJsonObject>();
		Context->SetStringField(TEXT("asset_path"), MaterialPath);
		Context->SetStringField(TEXT("source_asset_path"), EditedAsset->GetPathName());
		Context->SetStringField(TEXT("live_material_path"), MaterialPath);
		Context->SetStringField(TEXT("asset_name"), MaterialInterface->GetName());
		Context->SetStringField(TEXT("asset_class"), MaterialInterface->GetClass()->GetName());
		TArray<TSharedPtr<FJsonValue>> SelectedNodes;
		const TSet<UObject*> SelectedEditorNodes = MaterialEditor->GetSelectedNodes();
		for (UObject* SelectedObject : SelectedEditorNodes)
		{
			if (UMaterialGraphNode_Comment* CommentNode = Cast<UMaterialGraphNode_Comment>(SelectedObject))
			{
				if (CommentNode->MaterialExpressionComment)
				{
					TSharedRef<FJsonObject> Selected = MakeCommentSummary(*CommentNode->MaterialExpressionComment);
					Selected->SetStringField(TEXT("selection_kind"), TEXT("comment"));
					SelectedNodes.Add(MakeShared<FJsonValueObject>(Selected));
					continue;
				}
			}
			if (UMaterialGraphNode* ExpressionNode = Cast<UMaterialGraphNode>(SelectedObject))
			{
				if (ExpressionNode->MaterialExpression)
				{
					TSharedRef<FJsonObject> Selected = MakeExpressionSummary(*ExpressionNode->MaterialExpression);
					Selected->SetStringField(TEXT("selection_kind"), TEXT("expression"));
					SelectedNodes.Add(MakeShared<FJsonValueObject>(Selected));
					continue;
				}
			}
			TSharedRef<FJsonObject> Selected = MakeShared<FJsonObject>();
			Selected->SetStringField(TEXT("selection_kind"), TEXT("editor_object"));
			Selected->SetStringField(TEXT("object_class"), SelectedObject ? SelectedObject->GetClass()->GetName() : FString());
			Selected->SetStringField(TEXT("object_path"), SelectedObject ? SelectedObject->GetPathName() : FString());
			SelectedNodes.Add(MakeShared<FJsonValueObject>(Selected));
		}
		Context->SetNumberField(TEXT("selected_node_count"), SelectedNodes.Num());
		Context->SetArrayField(TEXT("selected_nodes"), SelectedNodes);
		Contexts.Add(MakeShared<FJsonValueObject>(Context));
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	if (!AssetPathFilter.IsEmpty())
	{
		OutResult->SetStringField(TEXT("asset_path_filter"), AssetPathFilter);
	}
	OutResult->SetNumberField(TEXT("editor_count"), Contexts.Num());
	OutResult->SetBoolField(TEXT("editor_ambiguous"), Contexts.Num() > 1);
	OutResult->SetArrayField(TEXT("open_material_editors"), Contexts);
	return true;
}

bool FVFXForgeMaterialMentorOperations::InspectRegion(
	const FString& AssetPath,
	const FString& CommentHandle,
	const int32 RequestedMaxNodes,
	TSharedPtr<FJsonObject>& OutResult)
{
	UMaterial* Material = nullptr;
	if (!LoadMentorMaterial(AssetPath, Material, OutResult))
	{
		return false;
	}
	UMaterialExpressionComment* Comment = FindCommentByHandle(*Material, CommentHandle);
	if (!Comment)
	{
		OutResult = MakeMentorError(TEXT("COMMENT_NOT_FOUND"), TEXT("comment_handle must be a stable handle returned by inspect_material for this Material."));
		return false;
	}

	const int32 EffectiveMaxNodes = FMath::Clamp(RequestedMaxNodes, 1, HardMaxNodes);
	const int32 MinX = Comment->MaterialExpressionEditorX;
	const int32 MaxX = MinX + Comment->SizeX;
	const int32 MinY = Comment->MaterialExpressionEditorY;
	const int32 MaxY = MinY + Comment->SizeY;
	TArray<UMaterialExpression*> AllRegionExpressions;
	for (UMaterialExpression* Expression : Material->GetExpressionCollection().Expressions)
	{
		if (Expression
			&& Expression->MaterialExpressionEditorX >= MinX
			&& Expression->MaterialExpressionEditorX <= MaxX
			&& Expression->MaterialExpressionEditorY >= MinY
			&& Expression->MaterialExpressionEditorY <= MaxY)
		{
			AllRegionExpressions.Add(Expression);
		}
	}

	TSet<UMaterialExpression*> IncludedExpressions;
	TArray<TSharedPtr<FJsonValue>> ExpressionValues;
	for (UMaterialExpression* Expression : AllRegionExpressions)
	{
		if (ExpressionValues.Num() >= EffectiveMaxNodes)
		{
			break;
		}
		IncludedExpressions.Add(Expression);
		ExpressionValues.Add(MakeShared<FJsonValueObject>(MakeExpressionSummary(*Expression)));
	}

	TArray<FMaterialGraphEdge> Edges;
	BuildGraphEdges(*Material, Edges);
	TArray<TSharedPtr<FJsonValue>> InternalConnections;
	TArray<TSharedPtr<FJsonValue>> IncomingConnections;
	TArray<TSharedPtr<FJsonValue>> OutgoingConnections;
	const int32 MaxConnections = EffectiveMaxNodes * 4;
	bool bConnectionsTruncated = false;
	auto AddConnection = [&bConnectionsTruncated, MaxConnections](TArray<TSharedPtr<FJsonValue>>& Destination, const FMaterialGraphEdge& Edge)
	{
		if (Destination.Num() >= MaxConnections)
		{
			bConnectionsTruncated = true;
			return;
		}
		Destination.Add(MakeShared<FJsonValueObject>(MakeConnectionSummary(Edge)));
	};
	for (const FMaterialGraphEdge& Edge : Edges)
	{
		const bool bSourceInside = IncludedExpressions.Contains(Edge.Source);
		const bool bTargetInside = Edge.Target && IncludedExpressions.Contains(Edge.Target);
		if (bSourceInside && bTargetInside)
		{
			AddConnection(InternalConnections, Edge);
		}
		else if (bTargetInside)
		{
			AddConnection(IncomingConnections, Edge);
		}
		else if (bSourceInside)
		{
			AddConnection(OutgoingConnections, Edge);
		}
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), Material->GetPathName());
	OutResult->SetObjectField(TEXT("comment"), MakeCommentSummary(*Comment));
	OutResult->SetStringField(TEXT("selection_rule"), TEXT("expression editor origin lies inside the comment rectangle"));
	OutResult->SetNumberField(TEXT("region_expression_count"), AllRegionExpressions.Num());
	OutResult->SetNumberField(TEXT("returned_expression_count"), ExpressionValues.Num());
	OutResult->SetNumberField(TEXT("max_nodes"), EffectiveMaxNodes);
	OutResult->SetBoolField(TEXT("truncated"), AllRegionExpressions.Num() > ExpressionValues.Num());
	OutResult->SetBoolField(TEXT("connections_truncated"), bConnectionsTruncated);
	OutResult->SetArrayField(TEXT("expressions"), ExpressionValues);
	OutResult->SetArrayField(TEXT("internal_connections"), InternalConnections);
	OutResult->SetArrayField(TEXT("incoming_connections"), IncomingConnections);
	OutResult->SetArrayField(TEXT("outgoing_connections"), OutgoingConnections);
	return true;
}

bool FVFXForgeMaterialMentorOperations::TraceFlow(
	const FString& AssetPath,
	const FString& StartRef,
	const FString& Direction,
	const int32 RequestedMaxDepth,
	const int32 RequestedMaxNodes,
	TSharedPtr<FJsonObject>& OutResult)
{
	UMaterial* Material = nullptr;
	if (!LoadMentorMaterial(AssetPath, Material, OutResult))
	{
		return false;
	}
	if (Direction != TEXT("upstream") && Direction != TEXT("downstream") && Direction != TEXT("both"))
	{
		OutResult = MakeMentorError(TEXT("INVALID_DIRECTION"), TEXT("direction must be upstream, downstream, or both."));
		return false;
	}

	const int32 EffectiveMaxDepth = FMath::Clamp(RequestedMaxDepth, 1, HardMaxDepth);
	const int32 EffectiveMaxNodes = FMath::Clamp(RequestedMaxNodes, 1, HardMaxNodes);
	TArray<FMaterialGraphEdge> Edges;
	BuildGraphEdges(*Material, Edges);
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), Material->GetPathName());
	OutResult->SetStringField(TEXT("start_ref"), StartRef);
	OutResult->SetStringField(TEXT("direction"), Direction);
	OutResult->SetNumberField(TEXT("max_depth"), EffectiveMaxDepth);
	OutResult->SetNumberField(TEXT("max_nodes"), EffectiveMaxNodes);

	EMaterialProperty MaterialProperty = MP_MAX;
	FString MaterialOutputName;
	if (ResolveMaterialOutput(StartRef, MaterialProperty, MaterialOutputName))
	{
		if (Direction != TEXT("upstream"))
		{
			OutResult = MakeMentorError(TEXT("INVALID_DIRECTION_FOR_MATERIAL_OUTPUT"), TEXT("material_output:<name> supports upstream tracing only."));
			return false;
		}
		FExpressionInput* Input = Material->GetExpressionInputForProperty(MaterialProperty);
		if (!Input || !Input->Expression)
		{
			OutResult = MakeMentorError(TEXT("MATERIAL_OUTPUT_UNCONNECTED"), TEXT("The requested Material output has no connected expression."));
			return false;
		}
		FMaterialGraphEdge InitialConnection;
		InitialConnection.Source = Input->Expression;
		InitialConnection.SourceOutputIndex = Input->OutputIndex;
		InitialConnection.MaterialOutputName = MaterialOutputName;
		OutResult->SetStringField(TEXT("start_kind"), TEXT("material_output"));
		TArray<FMaterialGraphEdge> InitialConnections;
		InitialConnections.Add(InitialConnection);
		OutResult->SetObjectField(
			TEXT("upstream"),
			MakeTraversalObject(TraceDirection(*Input->Expression, true, EffectiveMaxDepth, EffectiveMaxNodes, Edges, InitialConnections)));
		return true;
	}

	UMaterialExpression* StartExpression = FindExpressionByHandle(*Material, StartRef);
	if (!StartExpression)
	{
		OutResult = MakeMentorError(TEXT("EXPRESSION_NOT_FOUND"), TEXT("start_ref must be a stable material-expression handle or material_output:<name> from the current Material."));
		return false;
	}
	OutResult->SetStringField(TEXT("start_kind"), TEXT("expression"));
	OutResult->SetObjectField(TEXT("start_expression"), MakeExpressionSummary(*StartExpression));
	const TArray<FMaterialGraphEdge> NoInitialConnections;
	if (Direction == TEXT("upstream") || Direction == TEXT("both"))
	{
		OutResult->SetObjectField(TEXT("upstream"), MakeTraversalObject(TraceDirection(*StartExpression, true, EffectiveMaxDepth, EffectiveMaxNodes, Edges, NoInitialConnections)));
	}
	if (Direction == TEXT("downstream") || Direction == TEXT("both"))
	{
		OutResult->SetObjectField(TEXT("downstream"), MakeTraversalObject(TraceDirection(*StartExpression, false, EffectiveMaxDepth, EffectiveMaxNodes, Edges, NoInitialConnections)));
	}
	return true;
}
