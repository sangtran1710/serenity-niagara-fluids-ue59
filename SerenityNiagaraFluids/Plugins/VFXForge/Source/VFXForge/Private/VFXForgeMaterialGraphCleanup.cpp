#include "VFXForgeMaterialGraphCleanup.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpression.h"
#include "Materials/MaterialExpressionComment.h"
#include "Materials/MaterialExpressionCustomOutput.h"
#include "Materials/MaterialExpressionNamedReroute.h"
#include "Materials/MaterialExpressionParameter.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "VFXForgeMaterialInspection.h"
#include "VFXForgeMaterialLayout.h"

namespace
{
constexpr int32 MaxOriginalNodes = 600;
constexpr int32 MaxPlannedNodes = 600;
constexpr int32 BlockNodes = 12;
constexpr int32 BlockDepth = 5;
constexpr int32 Gap = 160;

FString Ref(const UMaterialExpression& Node)
{
	return TEXT("material-expression:") + Node.MaterialExpressionGuid.ToString();
}

FString Label(UMaterialExpression& Node)
{
	if (const auto* Parameter = Cast<UMaterialExpressionParameter>(&Node)) return Parameter->ParameterName.ToString();
	TArray<FString> Captions;
	Node.GetCaption(Captions);
	return Captions.IsEmpty() ? Node.GetClass()->GetName().Replace(TEXT("MaterialExpression"), TEXT("")) : Captions[0];
}

FString SignalLabel(UMaterialExpression& Source, int32 OutputIndex)
{
	FString Name = Label(Source).TrimStartAndEnd();
	if (Source.GetClass()->GetName().StartsWith(TEXT("MaterialExpressionConstant"))) Name = TEXT("Constant ") + Name;
	const auto& Outputs = Source.GetOutputs();
	if (Outputs.Num() > 1 && Outputs.IsValidIndex(OutputIndex))
	{
		const auto& Output = Outputs[OutputIndex];
		FString Channel = Output.OutputName.IsNone() ? FString() : Output.OutputName.ToString();
		if (Output.OutputName.IsNone() && Output.Mask)
		{
			if (Output.MaskR) Channel += TEXT("R"); if (Output.MaskG) Channel += TEXT("G");
			if (Output.MaskB) Channel += TEXT("B"); if (Output.MaskA) Channel += TEXT("A");
		}
		if (Channel.IsEmpty()) Channel = FString::Printf(TEXT("Output %d"), OutputIndex + 1);
		Name = Name.Left(44) + TEXT(" - ") + Channel.Left(16);
	}
	Name.ReplaceInline(TEXT("\r"), TEXT(" ")); Name.ReplaceInline(TEXT("\n"), TEXT(" ")); Name.ReplaceInline(TEXT("\t"), TEXT(" "));
	return Name.Left(60).TrimStartAndEnd();
}

FString UniqueSignalLabel(const FString& Base, TSet<FName>& Names)
{
	FString Name = Base;
	for (int32 Suffix = 2; Names.Contains(FName(*Name)); ++Suffix) Name = Base.Left(54) + FString::Printf(TEXT(" %d"), Suffix);
	Names.Add(FName(*Name)); return Name;
}

bool LegacyCommentLabel(const FString& Text, FString& OutLabel)
{
	if (Text == TEXT("Forge | Material outputs")) { OutLabel = TEXT("Material outputs"); return true; }
	if (!Text.StartsWith(TEXT("Forge "))) return false;
	const int32 Separator = Text.Find(TEXT(" | "));
	if (Separator <= 6) return false;
	for (TCHAR Character : Text.Mid(6, Separator - 6)) if (!FChar::IsDigit(Character)) return false;
	const FString Body = Text.Mid(Separator + 3);
	if (Body.StartsWith(TEXT("Branch | "))) OutLabel = Body.Mid(9);
	else if (Body.StartsWith(TEXT("Unused - retained | "))) OutLabel = TEXT("Unused | ") + Body.Mid(20);
	else return false;
	return !OutLabel.IsEmpty();
}

bool LegacySignalLabel(UMaterialExpressionNamedRerouteDeclaration& D)
{
	if (!D.Input.Expression || !D.Material) return false;
	const FString Name = D.Name.ToString(); const int32 Separator = Name.Find(TEXT("_"));
	if (Separator < 2 || Name[0] != TCHAR('F')) return false;
	for (TCHAR Character : Name.Mid(1, Separator - 1)) if (!FChar::IsDigit(Character)) return false;
	if (Name.Mid(Separator + 1) != Label(*D.Input.Expression).Left(40) + FString::Printf(TEXT("_o%d"), D.Input.OutputIndex)) return false;
	// Exact previous label format AND previous generated block membership are required.
	// A user-authored route that merely begins with F is not a migration target.
	for (UMaterialExpressionComment* C : D.Material->GetExpressionCollection().EditorComments)
	{
		FString Replacement;
		if (C && LegacyCommentLabel(C->Text, Replacement) && D.MaterialExpressionEditorX >= C->MaterialExpressionEditorX
			&& D.MaterialExpressionEditorY >= C->MaterialExpressionEditorY && D.MaterialExpressionEditorX < C->MaterialExpressionEditorX + C->SizeX
			&& D.MaterialExpressionEditorY < C->MaterialExpressionEditorY + C->SizeY) return true;
	}
	return false;
}

FString PinName(UMaterialExpression& Node, int32 Index)
{
	if (Node.IsA<UMaterialExpressionNamedRerouteDeclaration>()) return TEXT("Input");
	FName Name = Node.GetInputName(Index);
	if (!Name.IsNone()) return Name.ToString();
	const FExpressionInput* Input = Node.GetInput(Index);
	if (!Input->InputName.IsNone()) return Input->InputName.ToString();
	// Existing nodes may expose an unnamed UI pin but a named reflected input member.
	for (TFieldIterator<FStructProperty> It(Node.GetClass()); It; ++It)
	{
		if (It->ContainerPtrToValuePtr<void>(&Node) == Input) return It->GetName();
	}
	return FString();
}

bool SameSelection(const FExpressionInput& A, const FExpressionInput& B)
{
	return A.OutputIndex == B.OutputIndex && A.Mask == B.Mask && A.MaskR == B.MaskR
		&& A.MaskG == B.MaskG && A.MaskB == B.MaskB && A.MaskA == B.MaskA;
}

bool ContainsInput(const FProperty& Property, int32 Depth = 0)
{
	if (Depth > 8) return true; // unknown nested structures are not exported as value-only data
	if (const auto* Array = CastField<FArrayProperty>(&Property)) return ContainsInput(*Array->Inner, Depth + 1);
	if (const auto* Struct = CastField<FStructProperty>(&Property))
	{
		if (Struct->Struct->GetName() == TEXT("ExpressionInput") || Struct->Struct->GetName().EndsWith(TEXT("MaterialInput"))) return true;
		for (TFieldIterator<FProperty> It(Struct->Struct); It; ++It) if (ContainsInput(**It, Depth + 1)) return true;
	}
	return false;
}

struct FBlock
{
	UMaterialExpressionComment* Comment = nullptr;
	TArray<UMaterialExpression*> Members;
	bool bExisting = false;
	bool bUnused = false;
};

struct FClearanceRect
{
	int32 X = 0, Y = 0, W = 0, H = 0;
	int32 Right() const { return X + W; }
	int32 Bottom() const { return Y + H; }
	bool Intersects(const FClearanceRect& Other, int32 Padding = 0) const
	{
		return X < Other.Right() + Padding && Right() + Padding > Other.X
			&& Y < Other.Bottom() + Padding && Bottom() + Padding > Other.Y;
	}
};

bool ClearanceSegmentHits(const FVector2D& A, const FVector2D& B, const FClearanceRect& R)
{
	double T0 = 0.0, T1 = 1.0;
	const double DX = B.X - A.X, DY = B.Y - A.Y;
	const double P[4] = { -DX, DX, -DY, DY };
	const double Q[4] = { A.X - R.X, R.Right() - A.X, A.Y - R.Y, R.Bottom() - A.Y };
	for (int32 I = 0; I < 4; ++I)
	{
		if (FMath::IsNearlyZero(P[I])) { if (Q[I] < 0.0) return false; continue; }
		const double U = Q[I] / P[I];
		if (P[I] < 0.0) T0 = FMath::Max(T0, U); else T1 = FMath::Min(T1, U);
		if (T0 > T1) return false;
	}
	return true;
}

void ClearIntraBlockWireObstacles(TArray<FBlock>& Blocks, const TMap<UMaterialExpression*, int32>& Owner)
{
	for (FBlock& Block : Blocks)
	{
		for (int32 Pass = 0; Pass < 16; ++Pass)
		{
			bool bMoved = false;
			for (UMaterialExpression* Target : Block.Members)
			{
				for (int32 InputIndex = 0; const FExpressionInput* Input = Target->GetInput(InputIndex); ++InputIndex)
				{
					UMaterialExpression* Source = Input->Expression;
					if (!Source || Owner.FindRef(Source) != Owner.FindRef(Target)) continue;
					const FClearanceRect S{ Source->MaterialExpressionEditorX, Source->MaterialExpressionEditorY, FVFXForgeMaterialLayout::EstimateNodeSize(*Source, true).X, FVFXForgeMaterialLayout::EstimateNodeSize(*Source, true).Y };
					const FClearanceRect T{ Target->MaterialExpressionEditorX, Target->MaterialExpressionEditorY, FVFXForgeMaterialLayout::EstimateNodeSize(*Target, true).X, FVFXForgeMaterialLayout::EstimateNodeSize(*Target, true).Y };
					const FVector2D A(S.Right(), S.Y + S.H * 0.5), B(T.X, T.Y + T.H * 0.5);
					for (UMaterialExpression* Middle : Block.Members)
					{
						if (Middle == Source || Middle == Target) continue;
						const FIntPoint Size = FVFXForgeMaterialLayout::EstimateNodeSize(*Middle, true);
						FClearanceRect M{ Middle->MaterialExpressionEditorX, Middle->MaterialExpressionEditorY, Size.X, Size.Y };
						if (!ClearanceSegmentHits(A, B, M)) continue;
						const int32 Delta = M.H + Gap;
						bool bPlaced = false;
						for (int32 Step = 1; Step <= 6 && !bPlaced; ++Step)
						{
							for (const int32 CandidateY : { M.Y - Step * Delta, M.Y + Step * Delta })
							{
								M.Y = CandidateY;
								if (ClearanceSegmentHits(A, B, M)) continue;
								bool bClear = true;
								for (UMaterialExpression* Other : Block.Members) if (Other != Middle)
								{
									const FIntPoint OtherSize = FVFXForgeMaterialLayout::EstimateNodeSize(*Other, true);
									const FClearanceRect O{ Other->MaterialExpressionEditorX, Other->MaterialExpressionEditorY, OtherSize.X, OtherSize.Y };
									if (M.Intersects(O, Gap)) { bClear = false; break; }
								}
								if (bClear) { Middle->MaterialExpressionEditorY = CandidateY; bMoved = bPlaced = true; break; }
							}
						}
						if (bMoved) break;
					}
				}
			}
			if (!bMoved) break;
		}
		int32 Left = TNumericLimits<int32>::Max(), Top = TNumericLimits<int32>::Max();
		int32 Right = TNumericLimits<int32>::Lowest(), Bottom = TNumericLimits<int32>::Lowest();
		for (UMaterialExpression* Node : Block.Members)
		{
			const FIntPoint Size = FVFXForgeMaterialLayout::EstimateNodeSize(*Node, true);
			Left = FMath::Min(Left, Node->MaterialExpressionEditorX);
			Top = FMath::Min(Top, Node->MaterialExpressionEditorY);
			Right = FMath::Max(Right, Node->MaterialExpressionEditorX + Size.X);
			Bottom = FMath::Max(Bottom, Node->MaterialExpressionEditorY + Size.Y);
		}
		if (!Block.Members.IsEmpty())
		{
			Block.Comment->MaterialExpressionEditorX = FMath::Min(Block.Comment->MaterialExpressionEditorX, Left - Gap);
			Block.Comment->MaterialExpressionEditorY = FMath::Min(Block.Comment->MaterialExpressionEditorY, Top - Gap - 48);
			Block.Comment->SizeX = FMath::Max(Block.Comment->SizeX, Right - Block.Comment->MaterialExpressionEditorX + Gap);
			Block.Comment->SizeY = FMath::Max(Block.Comment->SizeY, Bottom - Block.Comment->MaterialExpressionEditorY + Gap);
		}
	}
}

// Contracted comment groups can be mutually dependent even when the shader itself is a DAG.
// Keep their membership, place those components together, and order the component DAG left-to-right.
bool PackHorizontal(UMaterial& Material, TArray<FBlock>& Blocks, const TMap<UMaterialExpression*, int32>& Owner,
	int32 OutputBlock, int32 TitleHeight, FIntPoint& Root, int32& Width, int32& Height, int32& InterlinkedComponents)
{
	TArray<TArray<int32>> Next, Previous; Next.SetNum(Blocks.Num()); Previous.SetNum(Blocks.Num());
	auto Edge = [&](UMaterialExpression* Source, UMaterialExpression* Target)
	{
		if (!Source || !Owner.Contains(Source) || !Owner.Contains(Target)) return;
		const int32 A = Owner[Source], B = Owner[Target];
		if (A != B) { Next[A].AddUnique(B); Previous[B].AddUnique(A); }
	};
	for (UMaterialExpression* N : Material.GetExpressionCollection().Expressions)
	{
		for (int32 I = 0; const FExpressionInput* Input = N->GetInput(I); ++I) Edge(Input->Expression, N);
		if (auto* U = Cast<UMaterialExpressionNamedRerouteUsage>(N)) Edge(U->Declaration, U);
	}
	for (auto& List : Next) List.Sort(); for (auto& List : Previous) List.Sort();
	TSet<int32> Visited; TArray<int32> Finish;
	for (int32 Start = 0; Start < Blocks.Num(); ++Start)
	{
		TArray<TPair<int32, bool>> Stack; Stack.Emplace(Start, false);
		while (!Stack.IsEmpty())
		{
			const auto Item = Stack.Pop(EAllowShrinking::No);
			if (Item.Value) { Finish.Add(Item.Key); continue; }
			if (Visited.Contains(Item.Key)) continue;
			Visited.Add(Item.Key); Stack.Emplace(Item.Key, true);
			for (int32 I = Next[Item.Key].Num() - 1; I >= 0; --I) if (!Visited.Contains(Next[Item.Key][I])) Stack.Emplace(Next[Item.Key][I], false);
		}
	}
	TArray<int32> Component; Component.Init(INDEX_NONE, Blocks.Num()); TArray<TArray<int32>> Members;
	for (int32 I = Finish.Num() - 1; I >= 0; --I)
	{
		if (Component[Finish[I]] != INDEX_NONE) continue;
		const int32 C = Members.AddDefaulted(); TArray<int32> Queue{Finish[I]}; Component[Finish[I]] = C;
		for (int32 Head = 0; Head < Queue.Num(); ++Head)
		{
			Members[C].Add(Queue[Head]);
			for (int32 P : Previous[Queue[Head]]) if (Component[P] == INDEX_NONE) { Component[P] = C; Queue.Add(P); }
		}
		// Preserve topology while choosing lanes from the existing vertical flow.
		// Stable-ID ordering was deterministic but could invert parallel wires after
		// horizontal packing.  Use the connected blocks' current vertical centers as
		// a barycentric tie-breaker, with the block index as the final stable key.
		Members[C].Sort([&](const int32 A, const int32 B)
		{
			auto LaneScore = [&](const int32 BlockIndex)
			{
				int64 Sum = 0; int32 Count = 0;
				for (const int32 P : Previous[BlockIndex])
				{
					if (Blocks[P].Comment) { Sum += Blocks[P].Comment->MaterialExpressionEditorY; ++Count; }
				}
				for (const int32 N : Next[BlockIndex])
				{
					if (Blocks[N].Comment) { Sum += Blocks[N].Comment->MaterialExpressionEditorY; ++Count; }
				}
				return Count ? Sum / Count : int64(Blocks[BlockIndex].Comment ? Blocks[BlockIndex].Comment->MaterialExpressionEditorY : 0);
			};
			const int64 AS = LaneScore(A), BS = LaneScore(B);
			return AS == BS ? A < B : AS < BS;
		});
	}
	const int32 OutputComponent = Component[OutputBlock];
	if (Members[OutputComponent].Num() != 1) return false; // root group must be an unambiguous sink
	TArray<TArray<int32>> ComponentNext; ComponentNext.SetNum(Members.Num());
	TArray<int32> Incoming, Rank, Order; Incoming.SetNumZeroed(Members.Num()); Rank.SetNumZeroed(Members.Num());
	for (int32 A = 0; A < Blocks.Num(); ++A) for (int32 B : Next[A])
	{
		const int32 CA = Component[A], CB = Component[B];
		if (CA != CB && !ComponentNext[CA].Contains(CB)) { ComponentNext[CA].Add(CB); ++Incoming[CB]; }
	}
	if (!ComponentNext[OutputComponent].IsEmpty()) return false;
	for (int32 C = 0; C < Members.Num(); ++C) if (Incoming[C] == 0) Order.Add(C);
	for (int32 Head = 0; Head < Order.Num(); ++Head) for (int32 C : ComponentNext[Order[Head]])
	{
		Rank[C] = FMath::Max(Rank[C], Rank[Order[Head]] + 1); if (--Incoming[C] == 0) Order.Add(C);
	}
	if (Order.Num() != Members.Num()) return false;
	int32 LastRank = 0;
	for (int32 C = 0; C < Members.Num(); ++C) if (C != OutputComponent) LastRank = FMath::Max(LastRank, Rank[C]);
	Rank[OutputComponent] = LastRank + 1;
	TArray<FIntPoint> Offsets, Sizes; Offsets.Init(FIntPoint::ZeroValue, Blocks.Num()); Sizes.Init(FIntPoint::ZeroValue, Members.Num());
	TArray<bool> Inactive; Inactive.Init(true, Members.Num());
	InterlinkedComponents = 0;
	for (int32 C = 0; C < Members.Num(); ++C)
	{
		InterlinkedComponents += Members[C].Num() > 1 ? 1 : 0;
		const int32 Columns = FMath::Min(3, FMath::CeilToInt(FMath::Sqrt(float(Members[C].Num()))));
		TArray<int32> ColumnWidths; ColumnWidths.SetNumZeroed(Columns);
		for (int32 I = 0; I < Members[C].Num(); ++I)
		{
			const int32 B = Members[C][I]; Inactive[C] &= Blocks[B].bUnused;
			ColumnWidths[I % Columns] = FMath::Max(ColumnWidths[I % Columns], Blocks[B].Comment->SizeX);
		}
		int32 Y = 0;
		for (int32 Row = 0; Row < Members[C].Num(); Row += Columns)
		{
			int32 X = 0, RowHeight = 0;
			for (int32 I = Row; I < FMath::Min(Row + Columns, Members[C].Num()); ++I)
			{
				const int32 B = Members[C][I]; Offsets[B] = FIntPoint(X, Y);
				RowHeight = FMath::Max(RowHeight, Blocks[B].Comment->SizeY); X += ColumnWidths[I % Columns] + Gap;
			}
			Sizes[C].X = FMath::Max(Sizes[C].X, X - Gap); Y += RowHeight + Gap;
		}
		Sizes[C].Y = Y - Gap;
	}
	TArray<int32> ColumnWidths, ColumnX, ColumnY; ColumnWidths.SetNumZeroed(LastRank + 2); ColumnX.SetNumZeroed(LastRank + 2); ColumnY.SetNumZeroed(LastRank + 2);
	for (int32 C = 0; C < Members.Num(); ++C) ColumnWidths[Rank[C]] = FMath::Max(ColumnWidths[Rank[C]], Sizes[C].X);
	for (int32 C = 1; C < ColumnX.Num(); ++C) ColumnX[C] = ColumnX[C - 1] + ColumnWidths[C - 1] + Gap;
	const int32 RootGap = 240;
	Width = ColumnX.Last() + ColumnWidths.Last(); Height = 0;
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		if (Pass == 1) for (int32& Y : ColumnY) Y = Height + Gap;
		for (int32 C : Order)
		{
			if (Inactive[C] != (Pass == 1)) continue;
			for (int32 B : Members[C])
			{
				auto* Comment = Blocks[B].Comment;
				const FIntPoint Position(ColumnX[Rank[C]] + Offsets[B].X, ColumnY[Rank[C]] + Offsets[B].Y);
				const FIntPoint Shift = Position - FIntPoint(Comment->MaterialExpressionEditorX, Comment->MaterialExpressionEditorY);
				for (auto* Node : Blocks[B].Members) { Node->MaterialExpressionEditorX += Shift.X; Node->MaterialExpressionEditorY += Shift.Y; }
				Comment->MaterialExpressionEditorX = Position.X; Comment->MaterialExpressionEditorY = Position.Y;
				if (B == OutputBlock) Root = Position + FIntPoint(Comment->SizeX + RootGap, TitleHeight);
			}
			ColumnY[Rank[C]] += Sizes[C].Y + Gap; Height = FMath::Max(Height, ColumnY[Rank[C]] - Gap);
		}
	}
	// Keep the Material root completely outside every authored/generated box and
	// expression.  The output comment is a normal branch box; it does not own
	// or reserve space for the root node.
	int32 Rightmost = TNumericLimits<int32>::Lowest();
	int32 OutputY = Root.Y;
	for (const FBlock& Block : Blocks)
	{
		if (!Block.Comment) continue;
		Rightmost = FMath::Max(Rightmost, Block.Comment->MaterialExpressionEditorX + Block.Comment->SizeX);
		if (Block.Comment == Blocks[OutputBlock].Comment) OutputY = Block.Comment->MaterialExpressionEditorY + TitleHeight;
	}
	for (UMaterialExpression* Node : Material.GetExpressionCollection().Expressions)
	{
		if (!Node) continue;
		Rightmost = FMath::Max(Rightmost, Node->MaterialExpressionEditorX + FVFXForgeMaterialLayout::EstimateNodeSize(*Node, true).X);
	}
	Root = FIntPoint(Rightmost + RootGap, OutputY);
	return true;
}

// Only new transparent nodes may be elided. Existing routes remain part of the original contract.
FString InputSignature(const FExpressionInput& Input, const TSet<FGuid>& OriginalNodes)
{
	FExpressionInput Current = Input;
	TSet<const UMaterialExpression*> Seen;
	while (Current.Expression && !OriginalNodes.Contains(Current.Expression->MaterialExpressionGuid))
	{
		if (Current.Mask || Current.OutputIndex != 0 || Seen.Contains(Current.Expression)) return TEXT("INVALID_ROUTE_SELECTION");
		Seen.Add(Current.Expression);
		if (const auto* Usage = Cast<UMaterialExpressionNamedRerouteUsage>(Current.Expression))
		{
			if (!Usage->Declaration || Usage->DeclarationGuid != Usage->Declaration->VariableGuid) return TEXT("INVALID_ROUTE_BINDING");
			// Authored declarations are semantic anchors. A newly staged usage that
			// reuses one must compare against the declaration itself, not its upstream
			// input, otherwise the transparent-route gate reports a false mismatch.
			if (OriginalNodes.Contains(Usage->Declaration->MaterialExpressionGuid))
			{
				Current.Expression = Usage->Declaration;
				Current.OutputIndex = 0;
				break;
			}
			Current = Usage->Declaration->Input;
		}
		else if (const auto* Declaration = Cast<UMaterialExpressionNamedRerouteDeclaration>(Current.Expression)) Current = Declaration->Input;
		else return TEXT("UNEXPECTED_NEW_SHADER_NODE");
	}
	return FString::Printf(TEXT("%s:%d:%d:%d:%d:%d:%d"), Current.Expression ? *Ref(*Current.Expression) : TEXT("none"),
		Current.OutputIndex, Current.Mask, Current.MaskR, Current.MaskG, Current.MaskB, Current.MaskA);
}
}

FString FVFXForgeMaterialGraphCleanup::ConnectionSignature(UMaterial& Material, const TSet<FGuid>& OriginalNodes)
{
	TArray<FString> Records;
	for (UMaterialExpression* Node : Material.GetExpressionCollection().Expressions)
	{
		if (!Node || !OriginalNodes.Contains(Node->MaterialExpressionGuid)) continue;
		FString Record = Ref(*Node) + TEXT(":") + Node->GetClass()->GetPathName();
		for (int32 Index = 0; const FExpressionInput* Input = Node->GetInput(Index); ++Index)
		{
			Record += FString::Printf(TEXT("|%d="), Index) + InputSignature(*Input, OriginalNodes);
		}
		// Existing declaration bindings are not editable by the cleanup planner.
		if (const auto* Usage = Cast<UMaterialExpressionNamedRerouteUsage>(Node))
		{
			Record += TEXT("|binding=") + (Usage->Declaration ? Ref(*Usage->Declaration) : TEXT("none")) + Usage->DeclarationGuid.ToString();
		}
		Records.Add(Record);
	}
	Records.Sort();
	FString Result = FString::Join(Records, TEXT("\n"));
	for (int32 P = 0; P < MP_MAX; ++P)
	{
		if (const FExpressionInput* Input = Material.GetExpressionInputForProperty(static_cast<EMaterialProperty>(P)))
		{
			Result += FString::Printf(TEXT("\nroot%d="), P) + InputSignature(*Input, OriginalNodes);
		}
	}
	return Result;
}

FString FVFXForgeMaterialGraphCleanup::ValueSignature(UMaterial& Material, const TSet<FGuid>& OriginalNodes)
{
	TArray<FString> Records;
	auto Export = [&](UObject& Object, const FString& Key)
	{
		FString Record = Key;
		for (TFieldIterator<FProperty> It(Object.GetClass()); It; ++It)
		{
			const FProperty* P = *It;
			if (!P->HasAnyPropertyFlags(CPF_Edit) || ContainsInput(*P) || P->GetFName() == TEXT("bCollapsed")
				|| (Object.IsA<UMaterialExpressionNamedRerouteDeclaration>() && P->GetFName() == TEXT("Name"))
				|| P->GetFName() == TEXT("MaterialExpressionEditorX") || P->GetFName() == TEXT("MaterialExpressionEditorY")) continue;
			FString Text; P->ExportTextItem_InContainer(Text, &Object, nullptr, nullptr, PPF_None);
			Record += TEXT("|") + P->GetName() + TEXT("=") + Text;
		}
		Records.Add(Record);
	};
	for (UMaterialExpression* Node : Material.GetExpressionCollection().Expressions) if (Node && OriginalNodes.Contains(Node->MaterialExpressionGuid)) Export(*Node, Ref(*Node));
	Export(Material, TEXT("Material"));
	for (const auto& Output : FVFXForgeMaterialOperationModel::GetAllowedMaterialOutputTable())
	{
		Records.Add(Output.Key + FString::Printf(TEXT("|inline=%d"), FVFXForgeMaterialInspection::IsOutputInlineConstant(Material, Output.Value)));
	}
	Records.Sort(); return FString::Join(Records, TEXT("\n"));
}

FString FVFXForgeMaterialGraphCleanup::BaselineSignature(UMaterial& Material)
{
	TSet<FGuid> Guids; TArray<FString> Layout;
	for (UMaterialExpression* Node : Material.GetExpressionCollection().Expressions)
	{
		if (!Node) continue; Guids.Add(Node->MaterialExpressionGuid);
		Layout.Add(Ref(*Node) + FString::Printf(TEXT(":%d:%d:%d"), Node->MaterialExpressionEditorX, Node->MaterialExpressionEditorY, Node->bCollapsed != 0));
		if (const auto* D = Cast<UMaterialExpressionNamedRerouteDeclaration>(Node)) Layout.Add(Ref(*D) + TEXT("|signal_label=") + D->Name.ToString());
	}
	for (UMaterialExpressionComment* C : Material.GetExpressionCollection().EditorComments) if (C)
	{
		Layout.Add(Ref(*C) + FString::Printf(TEXT(":%d:%d:%d:%d:%d:"), C->MaterialExpressionEditorX, C->MaterialExpressionEditorY, C->SizeX, C->SizeY, C->FontSize) + C->Text + C->CommentColor.ToString());
	}
	Layout.Sort();
	return ConnectionSignature(Material, Guids) + ValueSignature(Material, Guids) + FString::Join(Layout, TEXT("\n")) + FString::Printf(TEXT("|root:%d:%d"), Material.EditorX, Material.EditorY);
}

bool FVFXForgeMaterialGraphCleanup::ApplyPresentationLabels(UMaterial& Material, const TMap<FGuid, FString>& Labels,
	TArray<TFunction<void()>>& OutRestores, FString& OutError)
{
	TMap<FGuid, UMaterialExpression*> Targets;
	TSet<FName> Names;
	for (UMaterialExpression* N : Material.GetExpressionCollection().Expressions)
	{
		if (auto* D = Cast<UMaterialExpressionNamedRerouteDeclaration>(N))
		{
			const FString* NewName = Labels.Find(D->MaterialExpressionGuid);
			if (NewName && (!LegacySignalLabel(*D) || !FVFXForgeMaterialOperationModel::IsValidNamedRerouteName(*NewName)))
			{ OutError = TEXT("Signal label migration is not a recognized previous generated label."); return false; }
			const FName FinalName = NewName ? FName(**NewName) : D->Name;
			if (Names.Contains(FinalName)) { OutError = TEXT("Signal label migration would create a duplicate name."); return false; }
			Names.Add(FinalName); if (NewName) Targets.Add(D->MaterialExpressionGuid, D);
		}
	}
	for (UMaterialExpressionComment* C : Material.GetExpressionCollection().EditorComments)
	{
		if (!C || !Labels.Contains(C->MaterialExpressionGuid)) continue;
		FString Expected;
		if (!LegacyCommentLabel(C->Text, Expected) || Expected != Labels[C->MaterialExpressionGuid])
		{ OutError = TEXT("Authored comment labels cannot be rewritten by cleanup."); return false; }
		Targets.Add(C->MaterialExpressionGuid, C);
	}
	if (Targets.Num() != Labels.Num()) { OutError = TEXT("Presentation label migration has an unknown target."); return false; }
	// Validation above is atomic. Only display labels change; VariableGuid and all shader inputs stay intact.
	for (const auto& Entry : Targets)
	{
		Entry.Value->Modify();
		if (auto* D = Cast<UMaterialExpressionNamedRerouteDeclaration>(Entry.Value))
		{
			const FName OldName = D->Name; OutRestores.Add([D, OldName]() { D->Name = OldName; }); D->Name = FName(*Labels[Entry.Key]);
		}
		else if (auto* C = Cast<UMaterialExpressionComment>(Entry.Value))
		{
			const FString OldText = C->Text; OutRestores.Add([C, OldText]() { C->Text = OldText; }); C->Text = Labels[Entry.Key];
		}
	}
	return true;
}

TSharedRef<FJsonObject> FVFXForgeMaterialGraphCleanup::Audit(UMaterial& Material)
{
	const auto Result = FVFXForgeMaterialLayout::AuditMaterial(Material, nullptr);
	TMap<UMaterialExpression*, int32> Owners;
	int32 Unboxed = 0, CrossBlock = 0;
	for (UMaterialExpression* Node : Material.GetExpressionCollection().Expressions)
	{
		if (!Node) continue;
		int32 Owner = INDEX_NONE;
		for (int32 I = 0; I < Material.GetExpressionCollection().EditorComments.Num(); ++I)
		{
			const UMaterialExpressionComment* C = Material.GetExpressionCollection().EditorComments[I];
			if (C && Node->MaterialExpressionEditorX >= C->MaterialExpressionEditorX && Node->MaterialExpressionEditorY >= C->MaterialExpressionEditorY
				&& Node->MaterialExpressionEditorX < C->MaterialExpressionEditorX + C->SizeX && Node->MaterialExpressionEditorY < C->MaterialExpressionEditorY + C->SizeY) Owner = I;
		}
		Owners.Add(Node, Owner);
		Unboxed += Owner == INDEX_NONE ? 1 : 0;
	}
	for (const auto& Pair : Owners)
	{
		for (int32 I = 0; const FExpressionInput* Input = Pair.Key->GetInput(I); ++I)
		{
			if (Input->Expression && Owners.Contains(Input->Expression) && Owners[Input->Expression] != Pair.Value) ++CrossBlock;
		}
	}
	Result->SetNumberField(TEXT("unboxed_expressions"), Unboxed);
	Result->SetNumberField(TEXT("visible_cross_block_wires"), CrossBlock);
	// Material root is a separate node placed outside the output comment; root ownership is not comment membership.
	const FIntPoint RootSize(320, 640);
	bool bRootAreaValid = true;
	for (const UMaterialExpressionComment* C : Material.GetExpressionCollection().EditorComments)
		if (C && C->MaterialExpressionEditorX < Material.EditorX + RootSize.X && Material.EditorX < C->MaterialExpressionEditorX + C->SizeX
			&& C->MaterialExpressionEditorY < Material.EditorY + RootSize.Y && Material.EditorY < C->MaterialExpressionEditorY + C->SizeY) bRootAreaValid = false;
	for (const auto& Pair : Owners)
	{
		const FIntPoint Size = FVFXForgeMaterialLayout::EstimateNodeSize(*Pair.Key, true);
		const int32 X = Pair.Key->MaterialExpressionEditorX, Y = Pair.Key->MaterialExpressionEditorY;
		if (X < Material.EditorX + RootSize.X && X + Size.X > Material.EditorX && Y < Material.EditorY + RootSize.Y && Y + Size.Y > Material.EditorY) bRootAreaValid = false;
	}
	for (const auto& Output : FVFXForgeMaterialOperationModel::GetAllowedMaterialOutputTable())
	{
		const auto* Input = Material.GetExpressionInputForProperty(Output.Value);
		int32 OutputOwner = INDEX_NONE;
		for (int32 I = 0; I < Material.GetExpressionCollection().EditorComments.Num(); ++I)
			if (Material.GetExpressionCollection().EditorComments[I] && Material.GetExpressionCollection().EditorComments[I]->Text == TEXT("Material outputs")) OutputOwner = I;
		if (Input && Input->Expression && (!Owners.Contains(Input->Expression) || Owners[Input->Expression] != OutputOwner)) bRootAreaValid = false;
	}
	bool bRootRightmost = true;
	int32 LegacyLabels = 0;
	for (int32 I = 0; I < Material.GetExpressionCollection().EditorComments.Num(); ++I)
	{
		const UMaterialExpressionComment* C = Material.GetExpressionCollection().EditorComments[I]; FString Replacement;
		if (C && C->MaterialExpressionEditorX + C->SizeX > Material.EditorX) bRootRightmost = false;
		if (C && LegacyCommentLabel(C->Text, Replacement)) ++LegacyLabels;
	}
	for (UMaterialExpression* N : Material.GetExpressionCollection().Expressions)
	{
		const FIntPoint Size = FVFXForgeMaterialLayout::EstimateNodeSize(*N, true);
		if (N->MaterialExpressionEditorX + Size.X > Material.EditorX) bRootRightmost = false;
		if (auto* D = Cast<UMaterialExpressionNamedRerouteDeclaration>(N)) if (LegacySignalLabel(*D)) ++LegacyLabels;
	}
	Result->SetBoolField(TEXT("root_rightmost"), bRootRightmost);
	Result->SetNumberField(TEXT("legacy_generated_labels"), LegacyLabels);
	Result->SetBoolField(TEXT("root_area_checks_passed"), bRootAreaValid);
	// Crossings inside a block remain disclosed, not disguised as a universal production standard.
	const bool bPassed = Unboxed == 0 && CrossBlock == 0 && bRootAreaValid && bRootRightmost && LegacyLabels == 0 && Result->GetBoolField(TEXT("wire_measurement_complete"))
		&& Result->GetBoolField(TEXT("geometry_valid")) && Result->GetNumberField(TEXT("backward_wires")) == 0
		&& Result->GetNumberField(TEXT("wire_node_intersections")) == 0 && Result->GetNumberField(TEXT("cycle_blocked_nodes")) == 0;
	Result->SetBoolField(TEXT("organization_checks_passed"), bPassed);
	Result->SetStringField(TEXT("organization_policy"), TEXT("boxed branches, transparent named signals, rightmost Material output, no previous generated labels, complete estimated geometry, no backwards or obstructed visible expression wires; residual local crossings are reported"));
	return Result;
}

bool FVFXForgeMaterialGraphCleanup::Plan(UMaterial& Material, FVFXForgeMaterialCleanupPlan& OutPlan, FString& OutError)
{
	TSet<TPair<FString, FString>> BlockedEdges;
	if (PlanLayout(Material, OutPlan, OutError, BlockedEdges, false))
	{
		return true;
	}

	const TSharedPtr<FJsonObject>* Audit = nullptr;
	if (OutPlan.Report && OutPlan.Report->TryGetObjectField(TEXT("predicted_audit"), Audit)
		&& ((*Audit)->GetNumberField(TEXT("wire_node_intersections")) > 0
			|| (*Audit)->GetNumberField(TEXT("backward_wires")) > 0))
	{
		for (const auto& Value : (*Audit)->GetArrayField(TEXT("blocked_wire_edges")))
		{
			const auto Edge = Value->AsObject();
			BlockedEdges.Add(TPair<FString, FString>(Edge->GetStringField(TEXT("source_ref")), Edge->GetStringField(TEXT("target_ref"))));
		}
		if (!BlockedEdges.IsEmpty() && PlanLayout(Material, OutPlan, OutError, BlockedEdges, false))
		{
			return true;
		}
		return PlanLayout(Material, OutPlan, OutError, BlockedEdges, true);
	}
	return false;
}

bool FVFXForgeMaterialGraphCleanup::PlanLayout(UMaterial& Material, FVFXForgeMaterialCleanupPlan& OutPlan,
	FString& OutError, const TSet<TPair<FString, FString>>& BlockedEdges, bool bRouteLocalFanout)
{
	OutPlan = FVFXForgeMaterialCleanupPlan();
	OutError.Reset();
	auto Fail = [&](const TCHAR* Message) { OutError = Message; OutPlan = FVFXForgeMaterialCleanupPlan(); return false; };
	if (!FVFXForgeMaterialInspection::CollectDuplicateHandles(Material).IsEmpty()) return Fail(TEXT("Cleanup requires unique node/comment GUIDs."));
	const int32 OriginalCount = Material.GetExpressionCollection().Expressions.Num();
	if (OriginalCount == 0 || OriginalCount > MaxOriginalNodes) return Fail(TEXT("Cleanup supports 1-600 existing expressions; no partial plan is emitted."));
	for (UMaterialExpression* Node : Material.GetExpressionCollection().Expressions)
	{
		if (!Node || !Node->MaterialExpressionGuid.IsValid()) return Fail(TEXT("Cleanup requires valid handles on every expression."));
	}
	for (UMaterialExpressionComment* Comment : Material.GetExpressionCollection().EditorComments)
	{
		if (!Comment || !Comment->MaterialExpressionGuid.IsValid()) return Fail(TEXT("Cleanup requires valid handles on every comment."));
	}
	// Reject invalid graphs before duplication can invoke engine object lifecycle hooks.
	TArray<UMaterialExpression*> Nodes;
	TMap<UMaterialExpression*, int32> Index;
	TSet<FGuid> OriginalGuids;
	TMap<UMaterialExpression*, FString> Refs;
	for (UMaterialExpression* Node : Material.GetExpressionCollection().Expressions)
	{
		Index.Add(Node, Nodes.Add(Node)); OriginalGuids.Add(Node->MaterialExpressionGuid); Refs.Add(Node, Ref(*Node));
	}
	const FString BeforeSignature = ConnectionSignature(Material, OriginalGuids);
	TArray<TArray<int32>> Preds, Succs;
	Preds.SetNum(Nodes.Num()); Succs.SetNum(Nodes.Num());
	for (int32 Target = 0; Target < Nodes.Num(); ++Target)
	{
		for (int32 I = 0; const FExpressionInput* Input = Nodes[Target]->GetInput(I); ++I)
		{
			if (!Input->Expression) continue;
			if (!Index.Contains(Input->Expression)) return Fail(TEXT("An input references an expression outside this Material."));
			const int32 Source = Index[Input->Expression]; Preds[Target].AddUnique(Source); Succs[Source].AddUnique(Target);
		}
		if (const auto* Usage = Cast<UMaterialExpressionNamedRerouteUsage>(Nodes[Target]))
		{
			if (!Usage->Declaration || !Index.Contains(Usage->Declaration) || Usage->DeclarationGuid != Usage->Declaration->VariableGuid) return Fail(TEXT("Existing named route has an invalid binding."));
			const int32 Source = Index[Usage->Declaration]; Preds[Target].AddUnique(Source); Succs[Source].AddUnique(Target);
		}
	}
	TArray<int32> Remaining, Topo;
	for (int32 I = 0; I < Nodes.Num(); ++I) { Remaining.Add(Preds[I].Num()); if (Remaining.Last() == 0) Topo.Add(I); }
	for (int32 Head = 0; Head < Topo.Num(); ++Head) for (int32 Next : Succs[Topo[Head]]) if (--Remaining[Next] == 0) Topo.Add(Next);
	if (Topo.Num() != Nodes.Num()) return Fail(TEXT("A visible or implicit named-route cycle prevents cleanup."));
	// Owned expressions remain private. Planning never explicitly requests compilation or saves either object.
	TStrongObjectPtr<UMaterial> Copy(DuplicateObject<UMaterial>(&Material, GetTransientPackage()));
	Nodes.Reset(); Index.Reset(); Refs.Reset();
	for (UMaterialExpression* Node : Copy->GetExpressionCollection().Expressions)
	{
		Index.Add(Node, Nodes.Add(Node)); Refs.Add(Node, Ref(*Node));
	}
	TSet<int32> Used;
	for (int32 P = 0; P < MP_MAX; ++P)
	{
		const auto* Input = Copy->GetExpressionInputForProperty(static_cast<EMaterialProperty>(P));
		if (Input && Input->Expression)
		{
			if (!Index.Contains(Input->Expression)) return Fail(TEXT("Material output references an external expression."));
			bool bSupported = false;
			for (const auto& Output : FVFXForgeMaterialOperationModel::GetAllowedMaterialOutputTable()) bSupported |= static_cast<int32>(Output.Value) == P;
			if (!bSupported) return Fail(TEXT("A connected root output is outside the bounded cleanup output contract; nothing was staged."));
			Used.Add(Index[Input->Expression]);
		}
	}
	for (int32 N = 0; N < Nodes.Num(); ++N) if (Nodes[N]->IsA<UMaterialExpressionCustomOutput>()) Used.Add(N);
	for (int32 T = Topo.Num() - 1; T >= 0; --T) if (Used.Contains(Topo[T])) for (int32 Prev : Preds[Topo[T]]) Used.Add(Prev);

	// Upgrade only recognizable labels from the previous preset. Authored labels remain reserved.
	TSet<FName> ReservedNames;
	TArray<UMaterialExpressionNamedRerouteDeclaration*> LegacySignals;
	for (UMaterialExpression* Node : Nodes) if (auto* D = Cast<UMaterialExpressionNamedRerouteDeclaration>(Node))
	{
		if (LegacySignalLabel(*D)) LegacySignals.Add(D); else ReservedNames.Add(D->Name);
	}
	for (auto* D : LegacySignals) OutPlan.PresentationLabels.Add(D->MaterialExpressionGuid,
		UniqueSignalLabel(SignalLabel(*D->Input.Expression, D->Input.OutputIndex), ReservedNames));
	for (UMaterialExpressionComment* C : Copy->GetExpressionCollection().EditorComments)
	{
		FString Replacement; if (LegacyCommentLabel(C->Text, Replacement)) OutPlan.PresentationLabels.Add(C->MaterialExpressionGuid, Replacement);
	}
	TArray<TFunction<void()>> UnusedRestores;
	if (!ApplyPresentationLabels(*Copy, OutPlan.PresentationLabels, UnusedRestores, OutError)) { OutPlan = FVFXForgeMaterialCleanupPlan(); return false; }

	TArray<FBlock> Blocks;
	TMap<UMaterialExpression*, int32> Owner;
	TMap<UMaterialExpression*, int32> Depth;
	for (UMaterialExpressionComment* Comment : Copy->GetExpressionCollection().EditorComments)
	{
		FBlock& B = Blocks.AddDefaulted_GetRef(); B.Comment = Comment; B.bExisting = true;
		Refs.Add(Comment, Ref(*Comment));
	}
	// Preserve authored membership; overlapping/nested ownership is ambiguous, not silently reassigned.
	for (UMaterialExpression* Node : Nodes)
	{
		int32 Block = INDEX_NONE;
		for (int32 I = 0; I < Blocks.Num(); ++I)
		{
			const auto* C = Blocks[I].Comment;
			if (Node->MaterialExpressionEditorX >= C->MaterialExpressionEditorX && Node->MaterialExpressionEditorY >= C->MaterialExpressionEditorY
				&& Node->MaterialExpressionEditorX < C->MaterialExpressionEditorX + C->SizeX && Node->MaterialExpressionEditorY < C->MaterialExpressionEditorY + C->SizeY)
			{
				if (Block != INDEX_NONE) return Fail(TEXT("Overlapping comment ownership is ambiguous; resolve nested membership first."));
				Block = I;
			}
		}
		if (Block != INDEX_NONE) { Owner.Add(Node, Block); Blocks[Block].Members.Add(Node); }
	}
	for (auto& B : Blocks)
	{
		B.bUnused = !B.Members.IsEmpty();
		for (auto* N : B.Members) if (Used.Contains(Index[N])) B.bUnused = false;
	}
	auto NewBlock = [&](const FString& Text, bool bUnused)
	{
		FBlock& B = Blocks.AddDefaulted_GetRef(); B.bUnused = bUnused;
		B.Comment = NewObject<UMaterialExpressionComment>(Copy.Get()); B.Comment->Material = Copy.Get();
		B.Comment->Text = Text; B.Comment->FontSize = 22; B.Comment->UpdateMaterialExpressionGuid(true, false);
		Copy->GetExpressionCollection().AddComment(B.Comment);
		FVFXForgeMaterialStagedOperation Op; Op.Type = EVFXForgeMaterialStagedOperationType::AddComment;
		Op.NodeAlias = FString::Printf(TEXT("cleanup_block_%d"), Blocks.Num()); Op.Properties = MakeShared<FJsonObject>();
		Op.Properties->SetStringField(TEXT("text"), Text); Op.Properties->SetNumberField(TEXT("font_size"), 22);
		Refs.Add(B.Comment, TEXT("alias:") + Op.NodeAlias); OutPlan.Operations.Add(Op);
		return Blocks.Num() - 1;
	};
	for (int32 T = Topo.Num() - 1; T >= 0; --T)
	{
		const int32 N = Topo[T]; UMaterialExpression* Node = Nodes[N];
		if (Owner.Contains(Node)) continue;
		int32 Block = INDEX_NONE, LocalDepth = 0;
		for (int32 Next : Succs[N])
		{
			if (!Owner.Contains(Nodes[Next])) continue;
			const int32 Candidate = Owner[Nodes[Next]];
			if (Blocks[Candidate].bExisting || Blocks[Candidate].bUnused != !Used.Contains(N) || Blocks[Candidate].Members.Num() >= BlockNodes) continue;
			int32 CandidateDepth = 1;
			for (int32 Consumer : Succs[N]) if (Owner.FindRef(Nodes[Consumer]) == Candidate && Owner.Contains(Nodes[Consumer])) CandidateDepth = FMath::Max(CandidateDepth, Depth.FindRef(Nodes[Consumer]) + 1);
			if (CandidateDepth >= BlockDepth) continue;
			Block = Candidate; LocalDepth = CandidateDepth; break;
		}
		if (Block == INDEX_NONE)
		{
			const bool bUnused = !Used.Contains(N);
			// Isolated scratch nodes have no branch to infer: retain them together, not one box per constant.
			if (bUnused && Preds[N].IsEmpty() && Succs[N].IsEmpty())
			{
				for (int32 B = 0; B < Blocks.Num(); ++B) if (!Blocks[B].bExisting && Blocks[B].bUnused && Blocks[B].Members.Num() < BlockNodes)
				{
					bool bAllIsolated = true;
					for (auto* M : Blocks[B].Members) bAllIsolated &= Preds[Index[M]].IsEmpty() && Succs[Index[M]].IsEmpty();
					if (bAllIsolated) { Block = B; break; }
				}
			}
			if (Block == INDEX_NONE) Block = NewBlock((bUnused ? TEXT("Unused | ") : TEXT("")) + SignalLabel(*Node, 0), bUnused);
		}
		Owner.Add(Node, Block); Depth.Add(Node, LocalDepth); Blocks[Block].Members.Add(Node);
	}
	TMap<FString, UMaterialExpressionNamedRerouteDeclaration*> Declarations;
	TSet<FName> Names;
	for (auto* Node : Nodes) if (const auto* D = Cast<UMaterialExpressionNamedRerouteDeclaration>(Node))
	{
		Names.Add(D->Name);
		Declarations.Add(Ref(*D) + TEXT("_0"), const_cast<UMaterialExpressionNamedRerouteDeclaration*>(D));
		if (D->Input.Expression) Declarations.Add(Ref(*D->Input.Expression) + FString::Printf(TEXT("_%d"), D->Input.OutputIndex), const_cast<UMaterialExpressionNamedRerouteDeclaration*>(D));
	}
	int32 SignalCount = 0, UsageCount = 0;
	auto Route = [&](FExpressionInput& Input, int32 Destination, const FString& TargetRef, const FString& Pin, const FString& Output) -> bool
	{
		if (!Input.Expression) return true;
		// Canonical Connect reconstructs UE's output selection. A hand-edited mask is not guessed.
		FExpressionInput Canonical; Canonical.Connect(Input.OutputIndex, Input.Expression);
		if (!SameSelection(Input, Canonical)) { OutError = TEXT("Noncanonical input channel mask cannot be rewritten safely."); return false; }
		const FString Key = Ref(*Input.Expression) + FString::Printf(TEXT("_%d"), Input.OutputIndex);
		UMaterialExpressionNamedRerouteDeclaration* D = Declarations.FindRef(Key);
		if (!D)
		{
			D = NewObject<UMaterialExpressionNamedRerouteDeclaration>(Copy.Get()); D->Material = Copy.Get(); D->Input = Input;
			const FString Name = UniqueSignalLabel(SignalLabel(*Input.Expression, Input.OutputIndex), Names);
			++SignalCount; D->Name = FName(*Name); D->UpdateMaterialExpressionGuid(true, false);
			Copy->GetExpressionCollection().AddExpression(D); Declarations.Add(Key, D);
			const int32 SourceBlock = Owner[Input.Expression]; Owner.Add(D, SourceBlock); Blocks[SourceBlock].Members.Add(D);
			FVFXForgeMaterialStagedOperation Add; Add.Type = EVFXForgeMaterialStagedOperationType::AddExpression; Add.ExpressionType = TEXT("NamedRerouteDeclaration");
			Add.NodeAlias = FString::Printf(TEXT("cleanup_signal_%d"), SignalCount); Add.Properties = MakeShared<FJsonObject>(); Add.Properties->SetStringField(TEXT("name"), Name);
			Refs.Add(D, TEXT("alias:") + Add.NodeAlias); OutPlan.Operations.Add(Add);
			FVFXForgeMaterialStagedOperation Connect; Connect.Type = EVFXForgeMaterialStagedOperationType::ConnectExpressions;
			Connect.SourceRef = Refs[Input.Expression]; Connect.OutputIndex = Input.OutputIndex; Connect.TargetRef = Refs[D]; Connect.TargetInputName = TEXT("Input"); OutPlan.Operations.Add(Connect);
		}
		auto* U = NewObject<UMaterialExpressionNamedRerouteUsage>(Copy.Get()); U->Material = Copy.Get(); U->Declaration = D; U->DeclarationGuid = D->VariableGuid; U->UpdateMaterialExpressionGuid(true, false);
		Copy->GetExpressionCollection().AddExpression(U); Owner.Add(U, Destination); Blocks[Destination].Members.Add(U);
		FVFXForgeMaterialStagedOperation Add; Add.Type = EVFXForgeMaterialStagedOperationType::AddExpression; Add.ExpressionType = TEXT("NamedRerouteUsage");
		Add.NodeAlias = FString::Printf(TEXT("cleanup_use_%d"), ++UsageCount); Add.Properties = MakeShared<FJsonObject>(); Add.Properties->SetStringField(TEXT("declaration_ref"), Refs[D]);
		Refs.Add(U, TEXT("alias:") + Add.NodeAlias); OutPlan.Operations.Add(Add);
		FVFXForgeMaterialStagedOperation Connect; Connect.SourceRef = Refs[U]; Connect.OutputIndex = 0;
		Connect.Type = Output.IsEmpty() ? EVFXForgeMaterialStagedOperationType::ConnectExpressions : EVFXForgeMaterialStagedOperationType::ConnectMaterialOutput;
		Connect.TargetRef = TargetRef; Connect.TargetInputName = Pin; Connect.MaterialInput = Output; OutPlan.Operations.Add(Connect);
		Input.Connect(0, U);
		return true;
	};
	for (auto* Node : Nodes)
	{
		for (int32 I = 0; FExpressionInput* Input = Node->GetInput(I); ++I)
		{
			if (!Input->Expression) continue;
			// Prefer direct formula wires. Retry shared fan-out through named signals only if
			// the direct layout has a backward or obstructed wire.
			if (Owner[Input->Expression] == Owner[Node]
				&& !BlockedEdges.Contains(TPair<FString, FString>(Ref(*Input->Expression), Ref(*Node))))
			{
				if (!bRouteLocalFanout) continue;
				int32 ShaderConsumers = 0;
				for (const int32 Next : Succs[Index[Input->Expression]])
				{
					// Transport nodes are not extra shader consumers on a repeat cleanup.
					if (!Nodes[Next]->IsA<UMaterialExpressionNamedRerouteDeclaration>()
						&& !Nodes[Next]->IsA<UMaterialExpressionNamedRerouteUsage>())
					{
						++ShaderConsumers;
					}
				}
				if (ShaderConsumers <= 1) continue;
			}
			const FString Pin = PinName(*Node, I);
			if (Pin.IsEmpty()) return Fail(TEXT("A cross-block input has no addressable pin name."));
			if (!Route(*Input, Owner[Node], Refs[Node], Pin, FString())) { OutPlan = FVFXForgeMaterialCleanupPlan(); return false; }
		}
	}
	// Root routes are reused on repeat cleanup: do not accumulate fresh output blocks/usages.
	int32 OutputBlock = INDEX_NONE;
	for (const auto& Pair : FVFXForgeMaterialOperationModel::GetAllowedMaterialOutputTable())
	{
		auto* Input = Copy->GetExpressionInputForProperty(Pair.Value);
		if (!Input || !Input->Expression) continue;
		if (const auto* Usage = Cast<UMaterialExpressionNamedRerouteUsage>(Input->Expression))
		{
			const int32 Candidate = Owner[Input->Expression];
			if (Blocks[Candidate].Comment->Text == TEXT("Material outputs")) { OutputBlock = Candidate; continue; }
		}
		if (OutputBlock == INDEX_NONE) OutputBlock = NewBlock(TEXT("Material outputs"), false);
		if (!Route(*Input, OutputBlock, FString(), FString(), Pair.Key)) { OutPlan = FVFXForgeMaterialCleanupPlan(); return false; }
	}
	if (OutputBlock == INDEX_NONE) return Fail(TEXT("Cleanup requires a supported connected Material output."));
	if (Copy->GetExpressionCollection().Expressions.Num() > MaxPlannedNodes || OutPlan.Operations.Num() > 800) return Fail(TEXT("Routing expansion exceeds the bounded cleanup budget."));
	if (ConnectionSignature(*Copy, OriginalGuids) != BeforeSignature) return Fail(TEXT("Transparent-route semantic preservation check failed."));

	// Synthetic isolated lanes make the existing local branch optimizer independent of yesterday's coordinates.
	for (int32 B = 0; B < Blocks.Num(); ++B)
	{
		auto* C = Blocks[B].Comment; C->MaterialExpressionEditorX = 0; C->MaterialExpressionEditorY = B * 300000; C->SizeX = 200000; C->SizeY = 200000;
		for (int32 I = 0; I < Blocks[B].Members.Num(); ++I)
		{
			auto* N = Blocks[B].Members[I]; N->MaterialExpressionEditorX = 100; N->MaterialExpressionEditorY = C->MaterialExpressionEditorY + 100 + I * 500; N->bCollapsed = true;
		}
	}
	TArray<FVFXForgeLayoutMove> Moves; TSharedPtr<FJsonObject> LocalReport; FVFXForgeLayoutOptions Options;
	Options.bSignalTapsNearSource = true;
	FVFXForgeMaterialLayout::ComputeArrangement(*Copy, Options, Moves, LocalReport);
	TMap<FString, FVFXForgeLayoutMove> ByHandle;
	for (const auto& Move : Moves) ByHandle.Add(Move.Handle, Move);
	for (UMaterialExpression* Node : Copy->GetExpressionCollection().Expressions)
	{
		if (!ByHandle.Contains(Ref(*Node))) return Fail(TEXT("Local layout returned an incomplete placement."));
		const auto& M = ByHandle[Ref(*Node)]; Node->MaterialExpressionEditorX = M.Position.X; Node->MaterialExpressionEditorY = M.Position.Y;
	}
	for (auto& B : Blocks)
	{
		const auto& M = ByHandle.FindChecked(Ref(*B.Comment)); B.Comment->MaterialExpressionEditorX = M.Position.X; B.Comment->MaterialExpressionEditorY = M.Position.Y; B.Comment->SizeX = M.Size.X; B.Comment->SizeY = M.Size.Y;
		if (B.Members.IsEmpty()) { B.Comment->SizeX = 400; B.Comment->SizeY = 120; }
	}
	ClearIntraBlockWireObstacles(Blocks, Owner);
	// Main dependency flow runs horizontally. Parallel branches may stack; interlinked
	// existing groups stay together rather than being split or losing authored membership.
	Blocks[OutputBlock].Comment->SizeY = FMath::Max(Blocks[OutputBlock].Comment->SizeY, 800);
	int32 RackWidth = 0, RackHeight = 0, InterlinkedComponents = 0;
	if (!PackHorizontal(*Copy, Blocks, Owner, OutputBlock, Options.CommentTitleHeight, OutPlan.RootPosition, RackWidth, RackHeight, InterlinkedComponents))
		return Fail(TEXT("Material output group is not an unambiguous sink; horizontal placement would require regrouping."));
	Copy->EditorX = OutPlan.RootPosition.X; Copy->EditorY = OutPlan.RootPosition.Y;
	for (UMaterialExpression* Node : Copy->GetExpressionCollection().Expressions)
	{
		FVFXForgeMaterialStagedOperation Move; Move.Type = EVFXForgeMaterialStagedOperationType::MoveExpression; Move.TargetRef = Refs[Node];
		Move.EditorX = Node->MaterialExpressionEditorX; Move.EditorY = Node->MaterialExpressionEditorY; Move.CollapsePreview = 1; OutPlan.Operations.Add(Move);
	}
	for (auto& B : Blocks)
	{
		if (B.bExisting)
		{
			FVFXForgeMaterialStagedOperation Move; Move.Type = EVFXForgeMaterialStagedOperationType::MoveExpression; Move.TargetRef = Refs[B.Comment];
			Move.EditorX = B.Comment->MaterialExpressionEditorX; Move.EditorY = B.Comment->MaterialExpressionEditorY; Move.SizeX = B.Comment->SizeX; Move.SizeY = B.Comment->SizeY; OutPlan.Operations.Add(Move);
		}
		else
		{
			for (auto& Op : OutPlan.Operations) if (Op.Type == EVFXForgeMaterialStagedOperationType::AddComment && TEXT("alias:") + Op.NodeAlias == Refs[B.Comment])
			{
				Op.EditorX = B.Comment->MaterialExpressionEditorX; Op.EditorY = B.Comment->MaterialExpressionEditorY; Op.SizeX = B.Comment->SizeX; Op.SizeY = B.Comment->SizeY;
			}
		}
	}
	if (OutPlan.Operations.Num() + OutPlan.PresentationLabels.Num() > 1024) return Fail(TEXT("Cleanup exceeds the edit-session operation budget."));
	const auto Predicted = Audit(*Copy);
	OutPlan.Report = MakeShared<FJsonObject>();
	OutPlan.Report->SetStringField(TEXT("policy"), TEXT("horizontal_organization_v2"));
	OutPlan.Report->SetNumberField(TEXT("blocked_edges_considered_for_routing"), BlockedEdges.Num());
	OutPlan.Report->SetBoolField(TEXT("routed_local_fanout_for_geometry"), bRouteLocalFanout);
	OutPlan.Report->SetObjectField(TEXT("before_audit"), FVFXForgeMaterialLayout::AuditMaterial(Material, nullptr));
	OutPlan.Report->SetObjectField(TEXT("predicted_audit"), Predicted);
	OutPlan.Report->SetNumberField(TEXT("original_nodes"), OriginalCount); OutPlan.Report->SetNumberField(TEXT("blocks"), Blocks.Num());
	OutPlan.Report->SetNumberField(TEXT("retained_unused_nodes"), Nodes.Num() - Used.Num());
	OutPlan.Report->SetNumberField(TEXT("new_signals"), Declarations.Num()); OutPlan.Report->SetNumberField(TEXT("new_usages"), UsageCount);
	OutPlan.Report->SetNumberField(TEXT("rack_width"), RackWidth); OutPlan.Report->SetNumberField(TEXT("rack_height"), RackHeight);
	OutPlan.Report->SetStringField(TEXT("flow_direction"), TEXT("left_to_right"));
	OutPlan.Report->SetNumberField(TEXT("interlinked_group_components"), InterlinkedComponents);
	TArray<TSharedPtr<FJsonValue>> LabelChanges;
	for (const auto& Change : OutPlan.PresentationLabels)
	{
		const auto Entry = MakeShared<FJsonObject>(); Entry->SetStringField(TEXT("node_ref"), TEXT("material-expression:") + Change.Key.ToString());
		Entry->SetStringField(TEXT("display_label"), Change.Value); LabelChanges.Add(MakeShared<FJsonValueObject>(Entry));
	}
	OutPlan.Report->SetArrayField(TEXT("presentation_label_changes"), LabelChanges);
	OutPlan.Report->SetBoolField(TEXT("original_connections_preserved"), true);
	OutPlan.Report->SetBoolField(TEXT("screenshot_required"), false);
	TArray<TSharedPtr<FJsonValue>> BlockManifest;
	for (const auto& B : Blocks)
	{
		const auto Entry = MakeShared<FJsonObject>(); Entry->SetStringField(TEXT("comment_ref"), Refs[B.Comment]); Entry->SetStringField(TEXT("label"), B.Comment->Text);
		Entry->SetBoolField(TEXT("authored_comment_preserved"), B.bExisting); Entry->SetBoolField(TEXT("unused_retained"), B.bUnused);
		TArray<TSharedPtr<FJsonValue>> Members; for (auto* N : B.Members) Members.Add(MakeShared<FJsonValueString>(Refs[N]));
		Entry->SetArrayField(TEXT("member_refs"), Members); BlockManifest.Add(MakeShared<FJsonValueObject>(Entry));
	}
	OutPlan.Report->SetArrayField(TEXT("block_manifest"), BlockManifest);
	OutPlan.Report->SetStringField(TEXT("label_policy"), TEXT("Authored labels preserved; previous generated labels migrated. New labels use source/pin captions, no tool branding or internal ID/output-index suffixes; collision suffixes only when needed."));
	OutPlan.BaselineSignature = BaselineSignature(Material);
	if (!Predicted->GetBoolField(TEXT("organization_checks_passed")))
	{
		OutPlan.Operations.Reset();
		OutError = FString::Printf(TEXT("Organization refused: unboxed=%.0f crossblock=%.0f overlaps=%.0f commentoverlaps=%.0f outside=%.0f edges=%.0f backward=%.0f obstacles=%.0f root=%d complete=%d. No operations staged."),
			Predicted->GetNumberField(TEXT("unboxed_expressions")), Predicted->GetNumberField(TEXT("visible_cross_block_wires")),
			Predicted->GetNumberField(TEXT("overlapping_node_pairs")), Predicted->GetNumberField(TEXT("overlapping_comment_pairs")),
			Predicted->GetNumberField(TEXT("nodes_outside_comments")), Predicted->GetNumberField(TEXT("nodes_crossing_comment_edges")),
			Predicted->GetNumberField(TEXT("backward_wires")), Predicted->GetNumberField(TEXT("wire_node_intersections")),
			Predicted->GetBoolField(TEXT("root_area_checks_passed")), Predicted->GetBoolField(TEXT("wire_measurement_complete")));
		for (const auto& Obstacle : Predicted->GetArrayField(TEXT("obstructed_wires"))) OutError += TEXT(" ") + Obstacle->AsString();
		return false;
	}
	return true;
}
