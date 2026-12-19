#include "VFXForgeMaterialLayout.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpression.h"
#include "Materials/MaterialExpressionComment.h"
#include "Materials/MaterialExpressionNamedReroute.h"
#include "Materials/MaterialExpressionParameter.h"
#include "Materials/MaterialExpressionRerouteBase.h"
#include "VFXForgeMaterialInspection.h"

namespace
{
struct FRect
{
	int32 X = 0, Y = 0, W = 0, H = 0;
	int32 Right() const { return X + W; }
	int32 Bottom() const { return Y + H; }
	bool Intersects(const FRect& O, const int32 Margin = 0) const
	{
		return X < O.Right() + Margin && O.X < Right() + Margin && Y < O.Bottom() + Margin && O.Y < Bottom() + Margin;
	}
	bool Contains(const FRect& O) const { return O.X >= X && O.Y >= Y && O.Right() <= Right() && O.Bottom() <= Bottom(); }
	bool ContainsPoint(const int32 PX, const int32 PY) const { return PX >= X && PX <= Right() && PY >= Y && PY <= Bottom(); }
};

FString HandleOf(const UMaterialExpression& Expression)
{
	return Expression.MaterialExpressionGuid.IsValid()
		? FString::Printf(TEXT("material-expression:%s"), *Expression.MaterialExpressionGuid.ToString())
		: FString::Printf(TEXT("unstable-expression:%s"), *Expression.GetPathName());
}

// The graph with wires only (named reroute links are drawn without a wire, so they are not edges here).
struct FGraph
{
	TArray<UMaterialExpression*> Nodes;
	TArray<UMaterialExpressionComment*> Comments;
	TMap<const UMaterialExpression*, int32> Index;
	TArray<TPair<int32, int32>> Edges;
	TArray<TArray<int32>> Preds;
	TArray<TArray<int32>> Succs;
	TArray<int32> OutputSources;

	explicit FGraph(UMaterial& Material)
	{
		for (UMaterialExpression* Expression : Material.GetExpressionCollection().Expressions)
		{
			if (Expression && !Expression->IsA<UMaterialExpressionComment>())
			{
				Index.Add(Expression, Nodes.Add(Expression));
			}
		}
		for (UMaterialExpressionComment* Comment : Material.GetExpressionCollection().EditorComments)
		{
			if (Comment)
			{
				Comments.Add(Comment);
			}
		}
		Preds.SetNum(Nodes.Num());
		Succs.SetNum(Nodes.Num());
		for (int32 Target = 0; Target < Nodes.Num(); ++Target)
		{
			for (int32 InputIndex = 0; const FExpressionInput* Input = Nodes[Target]->GetInput(InputIndex); ++InputIndex)
			{
				const int32* Source = Input && Input->Expression ? Index.Find(Input->Expression) : nullptr;
				if (Source)
				{
					Edges.Emplace(*Source, Target);
					Preds[Target].AddUnique(*Source);
					Succs[*Source].AddUnique(Target);
				}
			}
			// Named reroute Declaration -> Usage is an implicit binding drawn without a wire. Keep it as a
			// dependency (topological order, lanes, cycle detection) but never as a visible wire in Edges,
			// otherwise audits report phantom backward/obstructed wires for every cross-block signal.
			if (const auto* Usage = Cast<UMaterialExpressionNamedRerouteUsage>(Nodes[Target])) if (Usage->Declaration)
				if (const int32* Source = Index.Find(Usage->Declaration)) { Preds[Target].AddUnique(*Source); Succs[*Source].AddUnique(Target); }
		}
		for (int32 Property = 0; Property < MP_MAX; ++Property)
		{
			const FExpressionInput* Input = Material.GetExpressionInputForProperty(static_cast<EMaterialProperty>(Property));
			if (Input && Input->Expression)
			{
				if (const int32* Source = Index.Find(Input->Expression)) OutputSources.AddUnique(*Source);
			}
		}
	}
};

// Non-recursive Kahn order. Invalid cycles must not create unbounded column counts.
TArray<int32> TopologicalOrder(const FGraph& Graph)
{
	TArray<int32> Remaining, Queue;
	for (int32 Node = 0; Node < Graph.Nodes.Num(); ++Node)
	{
		Remaining.Add(Graph.Preds[Node].Num());
		if (Remaining.Last() == 0) Queue.Add(Node);
	}
	for (int32 Head = 0; Head < Queue.Num(); ++Head)
	{
		for (const int32 Next : Graph.Succs[Queue[Head]]) if (--Remaining[Next] == 0) Queue.Add(Next);
	}
	return Queue;
}

// Conservative straight-wire test; actual Slate wires are curves. Exclude endpoints at call site.
bool PassesThrough(const FVector2D& A, const FVector2D& B, const FRect& Box)
{
	double Enter = 0.0, Exit = 1.0;
	auto Clip = [&](double Start, double Delta, double Low, double High)
	{
		if (FMath::IsNearlyZero(Delta)) return Start > Low && Start < High;
		double T0 = (Low - Start) / Delta, T1 = (High - Start) / Delta;
		if (T0 > T1) Swap(T0, T1);
		Enter = FMath::Max(Enter, T0); Exit = FMath::Min(Exit, T1);
		return Enter < Exit;
	};
	return Clip(A.X, B.X - A.X, Box.X, Box.Right()) && Clip(A.Y, B.Y - A.Y, Box.Y, Box.Bottom());
}

bool Crosses(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FVector2D& D)
{
	auto Orient = [](const FVector2D& P, const FVector2D& Q, const FVector2D& R)
	{
		return (Q.X - P.X) * (R.Y - P.Y) - (Q.Y - P.Y) * (R.X - P.X);
	};
	const double D1 = Orient(C, D, A), D2 = Orient(C, D, B), D3 = Orient(A, B, C), D4 = Orient(A, B, D);
	return ((D1 > 0 && D2 < 0) || (D1 < 0 && D2 > 0)) && ((D3 > 0 && D4 < 0) || (D3 < 0 && D4 > 0));
}

// Same objective as the public audit, without allocating JSON for every trial.
double RectangleScore(const FGraph& Graph, const TArray<FRect>& Boxes)
{
	if (Boxes.IsEmpty()) return 0.0;
	TArray<TPair<FVector2D, FVector2D>> Segments;
	int32 Backward = 0, Obstacles = 0, Crossings = 0;
	double Length = 0.0;
	for (const auto& Edge : Graph.Edges)
	{
		const FRect& S = Boxes[Edge.Key]; const FRect& T = Boxes[Edge.Value];
		Backward += S.Right() > T.X ? 1 : 0;
		Segments.Emplace(FVector2D(S.Right(), S.Y + S.H * 0.5), FVector2D(T.X, T.Y + T.H * 0.5));
		Length += FVector2D::Distance(Segments.Last().Key, Segments.Last().Value);
	}
	for (int32 A = 0; A < Segments.Num(); ++A)
	{
		const auto& EA = Graph.Edges[A];
		for (int32 Node = 0; Node < Boxes.Num(); ++Node)
		{
			if (Node != EA.Key && Node != EA.Value) Obstacles += PassesThrough(Segments[A].Key, Segments[A].Value, Boxes[Node]) ? 1 : 0;
		}
		for (int32 B = A + 1; B < Segments.Num(); ++B)
		{
			const auto& EB = Graph.Edges[B];
			if (EA.Key == EB.Key || EA.Value == EB.Value || EA.Key == EB.Value || EA.Value == EB.Key) continue;
			Crossings += Crosses(Segments[A].Key, Segments[A].Value, Segments[B].Key, Segments[B].Value) ? 1 : 0;
		}
	}
	int32 MinX = Boxes[0].X, MinY = Boxes[0].Y, MaxX = Boxes[0].Right(), MaxY = Boxes[0].Bottom();
	for (const FRect& Box : Boxes)
	{
		MinX = FMath::Min(MinX, Box.X); MinY = FMath::Min(MinY, Box.Y);
		MaxX = FMath::Max(MaxX, Box.Right()); MaxY = FMath::Max(MaxY, Box.Bottom());
	}
	return Backward * 10000000.0 + Obstacles * 1000000.0 + Crossings * 100000.0 + Length
		+ FMath::Sqrt(double(MaxX - MinX) * double(MaxY - MinY)) * 0.1;
}

void RefineVerticalPositions(const FGraph& Graph, const TArray<int32>& Topo, const FVFXForgeLayoutOptions& Options,
	TArray<FVFXForgeLayoutMove>& Moves, FJsonObject& Report)
{
	// A fixed evaluation budget makes the operation safe on the editor game thread.
	// Larger graphs retain the measured candidate and an explicit incomplete refinement.
	constexpr int32 Budget = 6000;
	Report.SetNumberField(TEXT("refinement_budget"), Budget);
	if (Graph.Nodes.Num() > 250 || Graph.Edges.Num() > 600)
	{
		Report.SetStringField(TEXT("refinement_status"), TEXT("skipped_graph_size_limit"));
		Report.SetNumberField(TEXT("refinement_evaluations"), 0);
		return;
	}
	TMap<FString, int32> MoveIndices;
	for (int32 M = 0; M < Moves.Num(); ++M) MoveIndices.Add(Moves[M].Handle, M);
	TArray<FRect> Boxes, Comments;
	TArray<int32> NodeMoves, Owners;
	for (UMaterialExpression* Node : Graph.Nodes)
	{
		const int32 M = MoveIndices.FindChecked(HandleOf(*Node));
		NodeMoves.Add(M);
		const FIntPoint Size = FVFXForgeMaterialLayout::EstimateNodeSize(*Node, Moves[M].CollapsePreview == 1);
		Boxes.Add(FRect{ Moves[M].Position.X, Moves[M].Position.Y, Size.X, Size.Y });
	}
	for (UMaterialExpressionComment* Comment : Graph.Comments)
	{
		const auto& Move = Moves[MoveIndices.FindChecked(HandleOf(*Comment))];
		Comments.Add(FRect{ Move.Position.X, Move.Position.Y, Move.Size.X, Move.Size.Y });
	}
	for (const FRect& Box : Boxes)
	{
		int32 Owner = INDEX_NONE;
		for (int32 C = 0; C < Comments.Num(); ++C)
		{
			if (Comments[C].Contains(Box) && (Owner == INDEX_NONE || int64(Comments[C].W) * Comments[C].H < int64(Comments[Owner].W) * Comments[Owner].H)) Owner = C;
		}
		Owners.Add(Owner);
	}
	auto ValidPosition = [&](int32 Node)
	{
		const FRect& Box = Boxes[Node];
		for (int32 Other = 0; Other < Boxes.Num(); ++Other)
		{
			if (Other != Node && Box.Intersects(Boxes[Other], Options.RowGap / 2)) return false;
		}
		for (int32 C = 0; C < Comments.Num(); ++C)
		{
			if (C == Owners[Node])
			{
				FRect Interior = Comments[C]; Interior.Y += Options.CommentTitleHeight; Interior.H -= Options.CommentTitleHeight;
				if (!Interior.Contains(Box)) return false;
			}
			else if (Box.Intersects(Comments[C]) && (Owners[Node] == INDEX_NONE || !Comments[C].Contains(Comments[Owners[Node]]))) return false;
		}
		return true;
	};
	double BestScore = RectangleScore(Graph, Boxes);
	Report.SetNumberField(TEXT("refinement_initial_score"), BestScore);
	// A better authored (or previously arranged) layout is a preservation candidate,
	// not a warm start for incremental drift every time a worker repeats this tool.
	if (Report.GetStringField(TEXT("algorithm")) == TEXT("preserve_better_existing_layout")
		|| Report.GetObjectField(TEXT("predicted_audit"))->GetBoolField(TEXT("layout_checks_passed")))
	{
		Report.SetNumberField(TEXT("refinement_evaluations"), 0);
		Report.SetNumberField(TEXT("refinement_accepted_moves"), 0);
		Report.SetNumberField(TEXT("refinement_sweeps"), 0);
		Report.SetNumberField(TEXT("refinement_final_score"), BestScore);
		Report.SetStringField(TEXT("refinement_status"), TEXT("preserved_existing_or_passing_candidate"));
		return;
	}
	int32 Evaluations = 0, Accepted = 0, Sweeps = 0;
	bool bConverged = false;
	for (; Sweeps < 6 && Evaluations < Budget; ++Sweeps)
	{
		bool bImproved = false;
		for (int32 Step = 0; Step < Topo.Num() && Evaluations < Budget; ++Step)
		{
			const int32 Node = Topo[Sweeps % 2 == 0 ? Topo.Num() - 1 - Step : Step];
			if (Graph.Preds[Node].IsEmpty() && Graph.Succs[Node].IsEmpty()) continue;
			const int32 OriginalY = Boxes[Node].Y;
			TArray<int32> Candidates;
			double Sum = 0.0; int32 Count = 0;
			for (const auto* Neighbours : { &Graph.Preds[Node], &Graph.Succs[Node] })
			{
				for (int32 Other : *Neighbours)
				{
					const int32 Aligned = FMath::RoundToInt(Boxes[Other].Y + (Boxes[Other].H - Boxes[Node].H) * 0.5);
					Candidates.AddUnique(Aligned); Sum += Aligned; ++Count;
				}
			}
			if (Count) Candidates.AddUnique(FMath::RoundToInt(Sum / Count));
			// Available gaps in the same horizontal band permit branch reordering, not
			// merely small nudges around the row chosen by the initial layering.
			for (int32 Other = 0; Other < Boxes.Num(); ++Other)
			{
				if (Other == Node || Owners[Other] != Owners[Node]) continue;
				if (Boxes[Node].X < Boxes[Other].Right() && Boxes[Other].X < Boxes[Node].Right())
				{
					Candidates.AddUnique(Boxes[Other].Y - Options.RowGap - Boxes[Node].H);
					Candidates.AddUnique(Boxes[Other].Bottom() + Options.RowGap);
				}
			}
			Candidates.AddUnique(OriginalY - Boxes[Node].H - Options.RowGap);
			Candidates.AddUnique(OriginalY + Boxes[Node].H + Options.RowGap);
			int32 BestY = OriginalY;
			for (int32 Y : Candidates)
			{
				if (Evaluations >= Budget) break;
				if (Y == OriginalY || FMath::Abs(int64(Y) - OriginalY) > 8000) continue;
				Boxes[Node].Y = Y;
				if (!ValidPosition(Node)) continue;
				++Evaluations;
				const double TrialScore = RectangleScore(Graph, Boxes);
				if (TrialScore + 0.001 < BestScore) { BestScore = TrialScore; BestY = Y; }
			}
			Boxes[Node].Y = BestY;
			if (BestY != OriginalY) { ++Accepted; bImproved = true; }
		}
		// A single node cannot cross an occupied row without an overlap. Try atomic
		// row exchanges as well, preserving both rectangles and comment ownership.
		for (int32 A = 0; A < Boxes.Num() && Evaluations < Budget; ++A)
		{
			for (int32 B = A + 1; B < Boxes.Num() && Evaluations < Budget; ++B)
			{
				if (Owners[A] != Owners[B] || Boxes[A].X != Boxes[B].X) continue;
				const int32 AY = Boxes[A].Y, BY = Boxes[B].Y;
				if (AY < BY) { Boxes[B].Y = AY; Boxes[A].Y = BY + Boxes[B].H - Boxes[A].H; }
				else { Boxes[A].Y = BY; Boxes[B].Y = AY + Boxes[A].H - Boxes[B].H; }
				if (ValidPosition(A) && ValidPosition(B))
				{
					++Evaluations;
					const double TrialScore = RectangleScore(Graph, Boxes);
					if (TrialScore + 0.001 < BestScore) { BestScore = TrialScore; Accepted += 2; bImproved = true; continue; }
				}
				Boxes[A].Y = AY; Boxes[B].Y = BY;
			}
		}
		if (!bImproved) { bConverged = true; ++Sweeps; break; }
	}
	for (int32 Node = 0; Node < Boxes.Num(); ++Node) Moves[NodeMoves[Node]].Position.Y = Boxes[Node].Y;
	Report.SetNumberField(TEXT("refinement_evaluations"), Evaluations);
	Report.SetNumberField(TEXT("refinement_accepted_moves"), Accepted);
	Report.SetNumberField(TEXT("refinement_sweeps"), Sweeps);
	Report.SetNumberField(TEXT("refinement_final_score"), BestScore);
	Report.SetStringField(TEXT("refinement_status"), bConverged ? TEXT("local_candidates_exhausted") : TEXT("bounded_search_limit_reached"));
}
}

FIntPoint FVFXForgeMaterialLayout::EstimateNodeSize(UMaterialExpression& Expression, const bool bAssumePreviewCollapsed)
{
	if (const UMaterialExpressionComment* Comment = Cast<UMaterialExpressionComment>(&Expression))
	{
		return FIntPoint(Comment->SizeX, Comment->SizeY);
	}
	if (const UMaterialExpressionNamedRerouteDeclaration* Declaration = Cast<UMaterialExpressionNamedRerouteDeclaration>(&Expression))
	{
		return FIntPoint(FMath::Clamp(70 + Declaration->Name.ToString().Len() * 9, 110, 320), 48);
	}
	if (const UMaterialExpressionNamedRerouteUsage* Usage = Cast<UMaterialExpressionNamedRerouteUsage>(&Expression))
	{
		const int32 NameLength = IsValid(Usage->Declaration) ? Usage->Declaration->Name.ToString().Len() : 8;
		return FIntPoint(FMath::Clamp(70 + NameLength * 9, 110, 320), 48);
	}
	if (Expression.IsA<UMaterialExpressionRerouteBase>())
	{
		return FIntPoint(40, 32);
	}

	int32 Inputs = 0, LongestInput = 0;
	for (int32 InputIndex = 0; Expression.GetInput(InputIndex); ++InputIndex)
	{
		++Inputs;
		LongestInput = FMath::Max(LongestInput, Expression.GetInputName(InputIndex).ToString().Len());
	}
	int32 LongestOutput = 0;
	const TArray<FExpressionOutput>& Outputs = Expression.GetOutputs();
	for (const FExpressionOutput& Output : Outputs)
	{
		LongestOutput = FMath::Max(LongestOutput, Output.OutputName.ToString().Len());
	}
	const int32 Rows = FMath::Max3(Inputs, Outputs.Num(), 1);

	FString Title = Expression.GetDescription();
	if (Expression.HasAParameterName())
	{
		Title = Expression.GetParameterName().ToString();
	}
	const bool bParameter = Expression.IsA<UMaterialExpressionParameter>();
	int32 Width = FMath::Max(Title.Len() * 8 + 70, LongestInput * 7 + LongestOutput * 7 + 80);
	int32 Height = 40 + Rows * 26 + 16;
	if (bParameter)
	{
		Height += 22 + 30; // "Param (value)" subtitle and the Default Value field
	}
	if (!Expression.bCollapsed && !bAssumePreviewCollapsed)
	{
		Height += 120; // preview thumbnail / colour swatch
		Width = FMath::Max(Width, 160);
	}
	return FIntPoint(FMath::Clamp(Width, 120, 480), Height);
}

TSharedRef<FJsonObject> FVFXForgeMaterialLayout::AuditMaterial(UMaterial& Material, const TArray<FVFXForgeLayoutMove>* Moves)
{
	const FGraph Graph(Material);
	TMap<FString, const FVFXForgeLayoutMove*> ByHandle;
	if (Moves)
	{
		for (const FVFXForgeLayoutMove& Move : *Moves)
		{
			ByHandle.Add(Move.Handle, &Move);
		}
	}

	TArray<FRect> Boxes;
	for (UMaterialExpression* Node : Graph.Nodes)
	{
		const FVFXForgeLayoutMove* const* Move = ByHandle.Find(HandleOf(*Node));
		const FIntPoint Size = EstimateNodeSize(*Node, Move && (*Move)->CollapsePreview == 1);
		FRect Box{ Node->MaterialExpressionEditorX, Node->MaterialExpressionEditorY, Size.X, Size.Y };
		if (Move)
		{
			Box.X = (*Move)->Position.X;
			Box.Y = (*Move)->Position.Y;
		}
		Boxes.Add(Box);
	}
	TArray<FRect> CommentBoxes;
	for (UMaterialExpressionComment* Comment : Graph.Comments)
	{
		const FVFXForgeLayoutMove* const* Move = ByHandle.Find(HandleOf(*Comment));
		CommentBoxes.Add(Move
			? FRect{ (*Move)->Position.X, (*Move)->Position.Y, (*Move)->Size.X > 0 ? (*Move)->Size.X : Comment->SizeX, (*Move)->Size.Y > 0 ? (*Move)->Size.Y : Comment->SizeY }
			: FRect{ Comment->MaterialExpressionEditorX, Comment->MaterialExpressionEditorY, Comment->SizeX, Comment->SizeY });
	}

	auto Describe = [&Graph](const int32 Index)
	{
		const UMaterialExpression* Node = Graph.Nodes[Index];
		return Node->HasAParameterName() ? Node->GetParameterName().ToString() : Node->GetDescription();
	};

	int32 OverlapCount = 0;
	TArray<TSharedPtr<FJsonValue>> Overlaps;
	for (int32 A = 0; A < Boxes.Num(); ++A)
	{
		for (int32 B = A + 1; B < Boxes.Num(); ++B)
		{
			if (Boxes[A].Intersects(Boxes[B]))
			{
				if (++OverlapCount <= 40)
				{
					Overlaps.Add(MakeShared<FJsonValueString>(Describe(A) + TEXT(" <> ") + Describe(B)));
				}
			}
		}
	}

	int32 OutsideCount = 0, EdgeCount = 0;
	TArray<TSharedPtr<FJsonValue>> Outside;
	for (int32 Node = 0; Node < Boxes.Num() && CommentBoxes.Num() > 0; ++Node)
	{
		int32 Owner = INDEX_NONE;
		for (int32 C = 0; C < CommentBoxes.Num(); ++C)
		{
			if (CommentBoxes[C].ContainsPoint(Boxes[Node].X, Boxes[Node].Y)
				&& (Owner == INDEX_NONE || int64(CommentBoxes[C].W) * CommentBoxes[C].H < int64(CommentBoxes[Owner].W) * CommentBoxes[Owner].H))
			{
				Owner = C;
			}
		}
		if (Owner == INDEX_NONE || !CommentBoxes[Owner].Contains(Boxes[Node]))
		{
			(Owner == INDEX_NONE ? OutsideCount : EdgeCount)++;
			if (Outside.Num() < 40)
			{
				Outside.Add(MakeShared<FJsonValueString>(Describe(Node) + (Owner == INDEX_NONE ? TEXT(" (in no comment)") : TEXT(" (sticks out of its comment)"))));
			}
		}
	}

	int32 CommentOverlapCount = 0;
	for (int32 A = 0; A < CommentBoxes.Num(); ++A)
	{
		for (int32 B = A + 1; B < CommentBoxes.Num(); ++B)
		{
			const bool bNested = CommentBoxes[A].Contains(CommentBoxes[B]) || CommentBoxes[B].Contains(CommentBoxes[A]);
			CommentOverlapCount += CommentBoxes[A].Intersects(CommentBoxes[B]) && !bNested ? 1 : 0;
		}
	}

	int32 Backward = 0;
	double TotalWireLength = 0.0, MaxWireLength = 0.0;
	TArray<TSharedPtr<FJsonValue>> BackwardList;
	TArray<TSharedPtr<FJsonValue>> BlockedEdges;
	auto RecordBlockedEdge = [&Graph, &BlockedEdges](const TPair<int32, int32>& Edge)
	{
		if (BlockedEdges.Num() >= 80) return;
		auto Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("source_ref"), HandleOf(*Graph.Nodes[Edge.Key]));
		Entry->SetStringField(TEXT("target_ref"), HandleOf(*Graph.Nodes[Edge.Value]));
		BlockedEdges.Add(MakeShared<FJsonValueObject>(Entry));
	};
	TArray<TPair<FVector2D, FVector2D>> Segments;
	for (const TPair<int32, int32>& Edge : Graph.Edges)
	{
		const FRect& S = Boxes[Edge.Key];
		const FRect& T = Boxes[Edge.Value];
		if (S.Right() > T.X && ++Backward <= 40)
		{
			BackwardList.Add(MakeShared<FJsonValueString>(Describe(Edge.Key) + TEXT(" -> ") + Describe(Edge.Value)));
			RecordBlockedEdge(Edge);
		}
		Segments.Emplace(FVector2D(S.Right(), S.Y + S.H * 0.5), FVector2D(T.X, T.Y + T.H * 0.5));
		const double Length = FVector2D::Distance(Segments.Last().Key, Segments.Last().Value);
		TotalWireLength += Length;
		MaxWireLength = FMath::Max(MaxWireLength, Length);
	}
	int32 Crossings = 0, WireNodeIntersections = 0;
	TArray<TSharedPtr<FJsonValue>> ObstructedList;
	const bool bCompleteWireMeasurement = Segments.Num() <= 600 && Boxes.Num() <= 600;
	for (int32 A = 0; A < Segments.Num() && A < 600; ++A)
	{
		for (int32 Node = 0; Node < Boxes.Num() && Node < 600; ++Node)
		{
			if (Node != Graph.Edges[A].Key && Node != Graph.Edges[A].Value)
			{
				if (PassesThrough(Segments[A].Key, Segments[A].Value, Boxes[Node]))
				{
					if (++WireNodeIntersections <= 40)
					{
						ObstructedList.Add(MakeShared<FJsonValueString>(
							Describe(Graph.Edges[A].Key) + TEXT(" -> ") + Describe(Graph.Edges[A].Value) + TEXT(" through ") + Describe(Node)));
						RecordBlockedEdge(Graph.Edges[A]);
					}
				}
			}
		}
		for (int32 B = A + 1; B < Segments.Num() && B < 600; ++B)
		{
			// A shared endpoint is a fan-in/fan-out, not an independent wire crossing.
			const auto& EA = Graph.Edges[A]; const auto& EB = Graph.Edges[B];
			if (EA.Key == EB.Key || EA.Value == EB.Value || EA.Key == EB.Value || EA.Value == EB.Key) continue;
			Crossings += Crosses(Segments[A].Key, Segments[A].Value, Segments[B].Key, Segments[B].Value) ? 1 : 0;
		}
	}
	FRect Bounds;
	if (!Boxes.IsEmpty())
	{
		Bounds = Boxes[0];
		for (const FRect& Box : Boxes)
		{
			const int32 Right = FMath::Max(Bounds.Right(), Box.Right()), Bottom = FMath::Max(Bounds.Bottom(), Box.Bottom());
			Bounds.X = FMath::Min(Bounds.X, Box.X); Bounds.Y = FMath::Min(Bounds.Y, Box.Y);
			Bounds.W = Right - Bounds.X; Bounds.H = Bottom - Bounds.Y;
		}
	}
	const int32 UnorderedNodes = Graph.Nodes.Num() - TopologicalOrder(Graph).Num();
	const bool bGeometryValid = OverlapCount == 0 && EdgeCount == 0 && CommentOverlapCount == 0;
	const bool bChecksPassed = bGeometryValid && Backward == 0 && Crossings == 0 && WireNodeIntersections == 0 && UnorderedNodes == 0 && bCompleteWireMeasurement;

	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("measurement"), TEXT("node sizes are estimated from pins, titles and preview state (the exact Slate size exists only while a Material Editor draws the node); wires are straight-line approximations"));
	Result->SetNumberField(TEXT("node_count"), Boxes.Num());
	Result->SetNumberField(TEXT("comment_count"), CommentBoxes.Num());
	Result->SetNumberField(TEXT("overlapping_node_pairs"), OverlapCount);
	Result->SetArrayField(TEXT("overlaps"), Overlaps);
	Result->SetNumberField(TEXT("nodes_outside_comments"), OutsideCount);
	Result->SetNumberField(TEXT("nodes_crossing_comment_edges"), EdgeCount);
	Result->SetArrayField(TEXT("outside"), Outside);
	Result->SetNumberField(TEXT("overlapping_comment_pairs"), CommentOverlapCount);
	Result->SetNumberField(TEXT("backward_wires"), Backward);
	Result->SetArrayField(TEXT("backward"), BackwardList);
	Result->SetNumberField(TEXT("wire_crossings"), Crossings);
	Result->SetNumberField(TEXT("wire_node_intersections"), WireNodeIntersections);
	Result->SetArrayField(TEXT("obstructed_wires"), ObstructedList);
	Result->SetArrayField(TEXT("blocked_wire_edges"), BlockedEdges);
	Result->SetNumberField(TEXT("total_wire_length"), TotalWireLength);
	Result->SetNumberField(TEXT("max_wire_length"), MaxWireLength);
	Result->SetNumberField(TEXT("bounds_width"), Bounds.W);
	Result->SetNumberField(TEXT("bounds_height"), Bounds.H);
	Result->SetNumberField(TEXT("bounds_area"), double(Bounds.W) * Bounds.H);
	Result->SetNumberField(TEXT("cycle_blocked_nodes"), UnorderedNodes);
	Result->SetBoolField(TEXT("wire_measurement_complete"), bCompleteWireMeasurement);
	Result->SetBoolField(TEXT("geometry_valid"), bGeometryValid);
	Result->SetBoolField(TEXT("layout_checks_passed"), bChecksPassed);
	Result->SetStringField(TEXT("layout_status"), bChecksPassed ? TEXT("expression_layout_checks_passed") : TEXT("needs_layout_refinement"));
	Result->SetStringField(TEXT("layout_check_scope"), TEXT("Estimated expression rectangles and visible expression wires only; comments are optional; Material root output and implicit named-reroute links are excluded. No screenshot required; not artistic or shader-output certification."));
	Result->SetStringField(TEXT("layout_check_policy"), TEXT("Complete measurement; zero node/comment overlaps, comment-edge protrusions, backward visible wires, independent crossings, wire-node intersections and visible cycle-blocked nodes. Long-wire lengths are diagnostics, not a pass threshold."));
	// Compatibility field only: never use this older geometry label as a quality sign-off.
	Result->SetBoolField(TEXT("clean"), OverlapCount == 0 && OutsideCount == 0 && EdgeCount == 0 && CommentOverlapCount == 0 && Backward == 0);
	return Result;
}

bool FVFXForgeMaterialLayout::Audit(const FString& AssetPath, TSharedPtr<FJsonObject>& OutResult)
{
	FString Code, Message;
	UMaterial* Material = FVFXForgeMaterialInspection::LoadMaterial(AssetPath, Code, Message);
	if (!Material)
	{
		OutResult = MakeShared<FJsonObject>();
		OutResult->SetBoolField(TEXT("success"), false);
		OutResult->SetStringField(TEXT("error_code"), Code);
		OutResult->SetStringField(TEXT("error_message"), Message);
		return false;
	}
	OutResult = AuditMaterial(*Material, nullptr);
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), Material->GetPathName());
	return true;
}

void FVFXForgeMaterialLayout::ComputeArrangement(UMaterial& Material, const FVFXForgeLayoutOptions& Options, TArray<FVFXForgeLayoutMove>& OutMoves, TSharedPtr<FJsonObject>& OutReport)
{
	const FGraph Graph(Material);
	const int32 N = Graph.Nodes.Num();
	const TArray<int32> Topo = TopologicalOrder(Graph);
	OutMoves.Reset();
	if (Topo.Num() != N)
	{
		OutReport = MakeShared<FJsonObject>();
		OutReport->SetStringField(TEXT("algorithm"), TEXT("cycle_refusal"));
		OutReport->SetNumberField(TEXT("cycle_blocked_nodes"), N - Topo.Num());
		OutReport->SetObjectField(TEXT("predicted_audit"), AuditMaterial(Material, nullptr));
		return;
	}

	// ---- lanes: the smallest comment containing a node's origin; unboxed nodes follow a neighbour ----
	TArray<int32> Lane;
	Lane.Init(INDEX_NONE, N);
	TArray<FRect> CommentRects;
	for (const UMaterialExpressionComment* Comment : Graph.Comments)
	{
		CommentRects.Add(FRect{ Comment->MaterialExpressionEditorX, Comment->MaterialExpressionEditorY, Comment->SizeX, Comment->SizeY });
	}
	// Candidates are the comments containing the node's origin. Nested comments resolve to the
	// innermost one. Where comments merely overlap (a layout defect), the node belongs to the lane most
	// of its wired neighbours are in, decided after every unambiguous node is placed.
	TArray<TArray<int32>> Candidates;
	Candidates.SetNum(N);
	for (int32 Node = 0; Node < N; ++Node)
	{
		for (int32 C = 0; C < CommentRects.Num(); ++C)
		{
			if (CommentRects[C].ContainsPoint(Graph.Nodes[Node]->MaterialExpressionEditorX, Graph.Nodes[Node]->MaterialExpressionEditorY))
			{
				Candidates[Node].Add(C);
			}
		}
		// Drop any candidate that encloses another candidate (keep the innermost of a nest).
		TArray<int32> Innermost;
		for (const int32 C : Candidates[Node])
		{
			bool bEnclosesOther = false;
			for (const int32 Other : Candidates[Node]) bEnclosesOther |= Other != C && CommentRects[C].Contains(CommentRects[Other]);
			if (!bEnclosesOther) Innermost.Add(C);
		}
		Candidates[Node] = Innermost;
		if (Candidates[Node].Num() == 1)
		{
			Lane[Node] = Candidates[Node][0];
		}
	}
	for (int32 Pass = 0; Pass < 4; ++Pass)
	{
		for (int32 Node = 0; Node < N; ++Node)
		{
			if (Lane[Node] != INDEX_NONE || Candidates[Node].Num() < 2) continue;
			int32 Best = INDEX_NONE, BestVotes = -1;
			for (const int32 C : Candidates[Node])
			{
				int32 Votes = 0;
				for (const int32 Other : Graph.Preds[Node]) Votes += Lane[Other] == C ? 1 : 0;
				for (const int32 Other : Graph.Succs[Node]) Votes += Lane[Other] == C ? 1 : 0;
				const bool bSmaller = Best != INDEX_NONE && int64(CommentRects[C].W) * CommentRects[C].H < int64(CommentRects[Best].W) * CommentRects[Best].H;
				if (Votes > BestVotes || (Votes == BestVotes && bSmaller)) { Best = C; BestVotes = Votes; }
			}
			if (BestVotes > 0 || Pass == 3) Lane[Node] = Best;
		}
	}
	for (int32 Pass = 0; Pass < 4; ++Pass)
	{
		for (int32 Node = 0; Node < N; ++Node)
		{
			if (Lane[Node] != INDEX_NONE) continue;
			for (const int32 Next : Graph.Succs[Node]) if (Lane[Node] == INDEX_NONE && Lane[Next] != INDEX_NONE) Lane[Node] = Lane[Next];
			for (const int32 Prev : Graph.Preds[Node]) if (Lane[Node] == INDEX_NONE && Lane[Prev] != INDEX_NONE) Lane[Node] = Lane[Prev];
		}
	}
	const int32 FreeLane = Graph.Comments.Num(); // nodes with no comment anywhere near them
	for (int32& L : Lane) if (L == INDEX_NONE) L = FreeLane;

	// ---- per-lane columns, rows and sizes ----
	TArray<FIntPoint> Size;
	TArray<int32> Collapse;
	Size.SetNum(N);
	Collapse.Init(-1, N);
	for (int32 Node = 0; Node < N; ++Node)
	{
		const bool bCollapse = Options.bCollapsePreviews && !Graph.Nodes[Node]->bCollapsed;
		Collapse[Node] = bCollapse ? 1 : -1;
		Size[Node] = EstimateNodeSize(*Graph.Nodes[Node], bCollapse);
	}

	struct FLaneLayout
	{
		TArray<int32> Members;
		TArray<TArray<int32>> Columns;
		FIntPoint Content = FIntPoint::ZeroValue;
		FRect Box;
		FRect Original;
	};
	TArray<FLaneLayout> Lanes;
	Lanes.SetNum(FreeLane + 1);
	for (int32 Node = 0; Node < N; ++Node)
	{
		Lanes[Lane[Node]].Members.Add(Node);
	}
	TArray<FIntPoint> Local; // position inside the lane content area
	Local.SetNum(N);

	for (int32 L = 0; L < Lanes.Num(); ++L)
	{
		FLaneLayout& Layout = Lanes[L];
		const UMaterialExpressionComment* LaneComment = L < Graph.Comments.Num() ? Graph.Comments[L] : nullptr;
		Layout.Original = LaneComment
			? FRect{ LaneComment->MaterialExpressionEditorX, LaneComment->MaterialExpressionEditorY, LaneComment->SizeX, LaneComment->SizeY }
			: FRect{ 0, 0, 0, 0 };
		Layout.Box = Layout.Original;
		if (Layout.Members.IsEmpty())
		{
			continue;
		}
		TMap<int32, int32> Col;
		// Longest path from the lane's sources, so every in-lane wire runs left to right.
		for (int32 Iter = 0; Iter < Layout.Members.Num() + 1; ++Iter)
		{
			bool bChanged = false;
			for (const int32 Node : Layout.Members)
			{
				int32 C = 0;
				for (const int32 Prev : Graph.Preds[Node])
				{
					if (Lane[Prev] == L && Prev != Node)
					{
						C = FMath::Max(C, Col.FindRef(Prev) + 1);
					}
				}
				C = FMath::Min(C, Layout.Members.Num());
				if (Col.FindRef(Node) != C || !Col.Contains(Node))
				{
					Col.Add(Node, C);
					bChanged = true;
				}
			}
			if (!bChanged) break;
		}
		if (Options.bBranchAware)
		{
			// Pack backwards from local sinks: short input branches sit close to their join,
			// rather than starting at column zero and stretching across the longest branch.
			TMap<int32, int32> ToSink;
			int32 Longest = 0;
			for (int32 TI = Topo.Num() - 1; TI >= 0; --TI)
			{
				const int32 Node = Topo[TI];
				if (Lane[Node] != L) continue;
				int32 Distance = 0;
				for (const int32 Next : Graph.Succs[Node]) if (Lane[Next] == L) Distance = FMath::Max(Distance, ToSink.FindRef(Next) + 1);
				ToSink.Add(Node, Distance); Longest = FMath::Max(Longest, Distance);
			}
			for (const int32 Node : Layout.Members) Col.Add(Node, Longest - ToSink.FindRef(Node));
		}
		int32 MaxCol = 0;
		for (const TPair<int32, int32>& P : Col) MaxCol = FMath::Max(MaxCol, P.Value);
		// Pure sources (parameters, constants, reroute usages) sit just left of their first consumer.
		for (const int32 Node : Layout.Members)
		{
			bool bHasLanePred = false;
			for (const int32 Prev : Graph.Preds[Node]) bHasLanePred |= Lane[Prev] == L;
			int32 FirstConsumer = TNumericLimits<int32>::Max();
			for (const int32 Next : Graph.Succs[Node]) if (Lane[Next] == L) FirstConsumer = FMath::Min(FirstConsumer, Col.FindRef(Next));
			if (!bHasLanePred && FirstConsumer != TNumericLimits<int32>::Max())
			{
				Col.Add(Node, FMath::Max(0, FirstConsumer - 1));
			}
			// Declarations close the lane on the right.
			if (Graph.Nodes[Node]->IsA<UMaterialExpressionNamedRerouteDeclaration>())
			{
				if (Options.bSignalTapsNearSource)
				{
					int32 TapColumn = 0;
					for (const int32 Prev : Graph.Preds[Node]) if (Lane[Prev] == L) TapColumn = FMath::Max(TapColumn, Col.FindRef(Prev) + 1);
					Col.Add(Node, TapColumn);
				}
				else Col.Add(Node, FMath::Max(Col.FindRef(Node), MaxCol));
			}
		}
		TArray<int32> Used;
		for (const TPair<int32, int32>& P : Col) Used.AddUnique(P.Value);
		Used.Sort();
		Layout.Columns.SetNum(Used.Num());
		for (const int32 Node : Layout.Members)
		{
			Layout.Columns[Used.IndexOfByKey(Col.FindRef(Node))].Add(Node);
		}
		// Iterative input-first traversal keeps each upstream branch contiguous. Material
		// outputs precede other local sinks. Collection order breaks ties, never current Y:
		// repeated arrangement cannot drift or depend on yesterday's manual coordinates.
		TMap<int32, int32> BranchRank;
		TArray<int32> Roots;
		for (const int32 Node : Graph.OutputSources) if (Lane[Node] == L) Roots.AddUnique(Node);
		for (const int32 Node : Layout.Members)
		{
			bool bLocalSuccessor = false;
			for (const int32 Next : Graph.Succs[Node]) bLocalSuccessor |= Lane[Next] == L;
			if (!bLocalSuccessor) Roots.AddUnique(Node);
		}
		TSet<int32> Visited;
		for (const int32 Root : Roots)
		{
			TArray<TPair<int32, bool>> Stack;
			Stack.Emplace(Root, false);
			while (!Stack.IsEmpty())
			{
				const auto Item = Stack.Pop(EAllowShrinking::No);
				if (Item.Value) { BranchRank.Add(Item.Key, BranchRank.Num()); continue; }
				if (Visited.Contains(Item.Key)) continue;
				Visited.Add(Item.Key); Stack.Emplace(Item.Key, true);
				for (int32 PredecessorIndex = Graph.Preds[Item.Key].Num() - 1; PredecessorIndex >= 0; --PredecessorIndex)
				{
					const int32 Prev = Graph.Preds[Item.Key][PredecessorIndex];
					if (Lane[Prev] == L && !Visited.Contains(Prev)) Stack.Emplace(Prev, false);
				}
			}
		}
		for (TArray<int32>& Column : Layout.Columns)
		{
			Column.Sort([&](const int32 A, const int32 B) { return Options.bBranchAware ? BranchRank.FindRef(A) < BranchRank.FindRef(B) : A < B; });
		}
		TMap<int32, float> Rank;
		auto Refresh = [&]() { for (TArray<int32>& Column : Layout.Columns) for (int32 R = 0; R < Column.Num(); ++R) Rank.Add(Column[R], R); };
		Refresh();
		for (int32 Sweep = 0; Sweep < (Options.bBranchAware ? 0 : 6); ++Sweep)
		{
			const bool bForward = Sweep % 2 == 0;
			for (int32 CI = bForward ? 1 : Layout.Columns.Num() - 2; bForward ? CI < Layout.Columns.Num() : CI >= 0; CI += bForward ? 1 : -1)
			{
				TArray<int32>& Column = Layout.Columns[CI];
				TMap<int32, float> Key;
				for (const int32 Node : Column)
				{
					float Sum = 0.f; int32 Count = 0;
					for (const int32 Other : bForward ? Graph.Preds[Node] : Graph.Succs[Node])
					{
						if (Lane[Other] == L) { Sum += Rank.FindRef(Other); ++Count; }
					}
					Key.Add(Node, Count ? Sum / Count : Rank.FindRef(Node));
				}
				Column.StableSort([&Key](const int32 A, const int32 B) { return Key[A] < Key[B]; });
				Refresh();
			}
		}
		// Column x from real widths; rows stacked, then pulled toward the average height of their inputs.
		int32 X = 0;
		TArray<int32> ColumnX, ColumnWidth;
		for (const TArray<int32>& Column : Layout.Columns)
		{
			int32 Width = 0;
			for (const int32 Node : Column) Width = FMath::Max(Width, Size[Node].X);
			ColumnX.Add(X);
			ColumnWidth.Add(Width);
			X += Width + Options.ColumnGap;
		}
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			for (int32 CI = 0; CI < Layout.Columns.Num(); ++CI)
			{
				int32 Cursor = 0;
				for (const int32 Node : Layout.Columns[CI])
				{
					// Align with the inputs; a pure source (no in-lane inputs) aligns with its consumers
					// once they have been placed in the first pass.
					bool bHasLanePred = false;
					for (const int32 Prev : Graph.Preds[Node]) bHasLanePred |= Lane[Prev] == L;
					float Sum = 0.f; int32 Count = 0;
					if (bHasLanePred || Pass == 1)
					{
						for (const int32 Other : bHasLanePred ? Graph.Preds[Node] : Graph.Succs[Node])
						{
							if (Lane[Other] == L && (Pass == 1 || Col.FindRef(Other) < Col.FindRef(Node)))
							{
								Sum += Local[Other].Y + Size[Other].Y * 0.5f; ++Count;
							}
						}
					}
					const int32 Desired = Count ? FMath::RoundToInt(Sum / Count - Size[Node].Y * 0.5f) : Cursor;
					Local[Node] = FIntPoint(ColumnX[CI] + (Options.bBranchAware ? ColumnWidth[CI] - Size[Node].X : 0), FMath::Max(Cursor, Desired));
					Cursor = Local[Node].Y + Size[Node].Y + Options.RowGap;
				}
			}
		}
		for (const int32 Node : Layout.Members)
		{
			Layout.Content.X = FMath::Max(Layout.Content.X, Local[Node].X + Size[Node].X);
			Layout.Content.Y = FMath::Max(Layout.Content.Y, Local[Node].Y + Size[Node].Y);
		}
		Layout.Box = FRect{ Layout.Original.X, Layout.Original.Y,
			Layout.Content.X + 2 * Options.CommentPadding, Layout.Content.Y + Options.CommentTitleHeight + Options.CommentPadding };
	}

	// ---- place lanes: keep each lane's original corner, push down (or right, if it started to the
	//      right of the colliding lane) until nothing overlaps ----
	TArray<int32> Order;
	for (int32 L = 0; L < Lanes.Num(); ++L) if (!Lanes[L].Members.IsEmpty() || L < Graph.Comments.Num()) Order.Add(L);
	int32 LowestBottom = TNumericLimits<int32>::Lowest(), LeftMost = TNumericLimits<int32>::Max();
	for (const int32 L : Order) if (L < Graph.Comments.Num()) { LowestBottom = FMath::Max(LowestBottom, Lanes[L].Original.Bottom()); LeftMost = FMath::Min(LeftMost, Lanes[L].Original.X); }
	if (Lanes[FreeLane].Members.Num() > 0)
	{
		Lanes[FreeLane].Box.X = Lanes[FreeLane].Original.X = LeftMost == TNumericLimits<int32>::Max() ? 0 : LeftMost;
		Lanes[FreeLane].Box.Y = Lanes[FreeLane].Original.Y = LowestBottom == TNumericLimits<int32>::Lowest() ? 0 : LowestBottom + Options.LaneGap;
	}
	Order.Sort([&Lanes](const int32 A, const int32 B) { return Lanes[A].Original.Y != Lanes[B].Original.Y ? Lanes[A].Original.Y < Lanes[B].Original.Y : Lanes[A].Original.X < Lanes[B].Original.X; });
	TArray<int32> Placed;
	for (const int32 L : Order)
	{
		FRect& Box = Lanes[L].Box;
		if (Lanes[L].Members.IsEmpty())
		{
			Box.W = FMath::Max(Lanes[L].Original.W, 2 * Options.CommentPadding);
			Box.H = FMath::Max(Lanes[L].Original.H, Options.CommentTitleHeight);
		}
		for (int32 Guard = 0; Guard < 256; ++Guard)
		{
			const int32* Hit = Placed.FindByPredicate([&](const int32 P) { return Lanes[P].Box.Intersects(Box, Options.LaneGap - 1); });
			if (!Hit) break;
			const FLaneLayout& Other = Lanes[*Hit];
			if (Lanes[L].Original.X >= Other.Original.Right())
			{
				Box.X = Other.Box.Right() + Options.LaneGap;
			}
			else
			{
				Box.Y = Other.Box.Bottom() + Options.LaneGap;
			}
		}
		Placed.Add(L);
	}

	// ---- emit moves ----
	OutMoves.Reset();
	for (int32 Node = 0; Node < N; ++Node)
	{
		const FRect& Box = Lanes[Lane[Node]].Box;
		FVFXForgeLayoutMove& Move = OutMoves.AddDefaulted_GetRef();
		Move.Handle = HandleOf(*Graph.Nodes[Node]);
		Move.Position = FIntPoint(Box.X + Options.CommentPadding + Local[Node].X, Box.Y + Options.CommentTitleHeight + Local[Node].Y);
		Move.CollapsePreview = Collapse[Node];
	}
	for (int32 C = 0; C < Graph.Comments.Num(); ++C)
	{
		const FRect& Box = Lanes[C].Box;
		FVFXForgeLayoutMove& Move = OutMoves.AddDefaulted_GetRef();
		Move.Handle = HandleOf(*Graph.Comments[C]);
		Move.Position = FIntPoint(Box.X, Box.Y);
		Move.Size = FIntPoint(Box.W, Box.H);
	}

	OutReport = MakeShared<FJsonObject>();
	OutReport->SetStringField(TEXT("algorithm"), Options.bBranchAware ? TEXT("output_branch_packing_v2") : TEXT("layered_barycentre_v2"));
	OutReport->SetNumberField(TEXT("cycle_blocked_nodes"), 0);
	OutReport->SetNumberField(TEXT("lanes"), Order.Num());
	OutReport->SetNumberField(TEXT("unboxed_nodes"), Lanes[FreeLane].Members.Num());
	int32 Collapsed = 0;
	for (const int32 C : Collapse) Collapsed += C == 1 ? 1 : 0;
	OutReport->SetNumberField(TEXT("previews_collapsed"), Collapsed);
	OutReport->SetObjectField(TEXT("predicted_audit"), AuditMaterial(Material, &OutMoves));
	if (Options.bBranchAware)
	{
		// Bounded comparison: do not assume branch packing wins every topology. Score
		// prioritises obstacles/crossings, then length and area. Not an aesthetic grade.
		FVFXForgeLayoutOptions LayeredOptions = Options; LayeredOptions.bBranchAware = false;
		TArray<FVFXForgeLayoutMove> LayeredMoves;
		TSharedPtr<FJsonObject> LayeredReport;
		ComputeArrangement(Material, LayeredOptions, LayeredMoves, LayeredReport);
		auto Score = [](const TSharedPtr<FJsonObject>& Audit)
		{
			return Audit->GetNumberField(TEXT("backward_wires")) * 10000000.0
				+ Audit->GetNumberField(TEXT("wire_node_intersections")) * 1000000.0
				+ Audit->GetNumberField(TEXT("wire_crossings")) * 100000.0
				+ Audit->GetNumberField(TEXT("total_wire_length"))
				+ FMath::Sqrt(Audit->GetNumberField(TEXT("bounds_area"))) * 0.1;
		};
		const TSharedPtr<FJsonObject> BranchAudit = OutReport->GetObjectField(TEXT("predicted_audit"));
		const TSharedPtr<FJsonObject> LayeredAudit = LayeredReport->GetObjectField(TEXT("predicted_audit"));
		const double BranchScore = Score(BranchAudit), LayeredScore = Score(LayeredAudit);
		if (LayeredScore < BranchScore)
		{
			OutMoves = MoveTemp(LayeredMoves);
			OutReport = LayeredReport;
		}
		// Preserve an already better authored arrangement. Collapsing previews is the
		// only permitted difference; never select this candidate with geometry conflicts.
		TArray<FVFXForgeLayoutMove> ExistingMoves;
		for (int32 Node = 0; Node < N; ++Node)
		{
			FVFXForgeLayoutMove& Move = ExistingMoves.AddDefaulted_GetRef();
			Move.Handle = HandleOf(*Graph.Nodes[Node]);
			Move.Position = FIntPoint(Graph.Nodes[Node]->MaterialExpressionEditorX, Graph.Nodes[Node]->MaterialExpressionEditorY);
			Move.CollapsePreview = Collapse[Node];
		}
		for (const UMaterialExpressionComment* Comment : Graph.Comments)
		{
			FVFXForgeLayoutMove& Move = ExistingMoves.AddDefaulted_GetRef();
			Move.Handle = HandleOf(*Comment);
			Move.Position = FIntPoint(Comment->MaterialExpressionEditorX, Comment->MaterialExpressionEditorY);
			Move.Size = FIntPoint(Comment->SizeX, Comment->SizeY);
		}
		const auto ExistingAudit = AuditMaterial(Material, &ExistingMoves);
		const double ExistingScore = Score(ExistingAudit);
		const bool bExistingEligible = ExistingAudit->GetBoolField(TEXT("geometry_valid"));
		if (bExistingEligible && ExistingScore < FMath::Min(BranchScore, LayeredScore))
		{
			OutMoves = MoveTemp(ExistingMoves);
			OutReport->SetStringField(TEXT("algorithm"), TEXT("preserve_better_existing_layout"));
			OutReport->SetObjectField(TEXT("predicted_audit"), ExistingAudit);
		}
		OutReport->SetNumberField(TEXT("candidate_count"), 3);
		OutReport->SetNumberField(TEXT("branch_score"), BranchScore);
		OutReport->SetNumberField(TEXT("layered_score"), LayeredScore);
		OutReport->SetNumberField(TEXT("existing_score"), ExistingScore);
		OutReport->SetBoolField(TEXT("existing_candidate_eligible"), bExistingEligible);
		OutReport->SetObjectField(TEXT("refinement_before_audit"), OutReport->GetObjectField(TEXT("predicted_audit")));
		RefineVerticalPositions(Graph, Topo, Options, OutMoves, *OutReport);
		OutReport->SetObjectField(TEXT("predicted_audit"), AuditMaterial(Material, &OutMoves));
		OutReport->SetNumberField(TEXT("selected_score"), Score(OutReport->GetObjectField(TEXT("predicted_audit"))));
		OutReport->SetStringField(TEXT("score_policy"), TEXT("10M*backward + 1M*wire_node_intersections + 100K*independent_crossings + total_wire_length + 0.1*sqrt(bounds_area); heuristic, not an aesthetic rating"));
		OutReport->SetObjectField(TEXT("before_audit"), AuditMaterial(Material, nullptr));
	}
}
