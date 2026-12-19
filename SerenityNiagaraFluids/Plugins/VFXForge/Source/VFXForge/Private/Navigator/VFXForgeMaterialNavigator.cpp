#include "Navigator/VFXForgeMaterialNavigator.h"

#include "Containers/Ticker.h"
#include "Editor.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "Framework/Docking/TabManager.h"
#include "GraphEditor.h"
#include "IMaterialEditor.h"
#include "MaterialEditorUtilities.h"
#include "MaterialGraph/MaterialGraphNode_Root.h"
#include "MaterialGraph/MaterialGraphNode.h"
#include "MaterialGraph/MaterialGraph.h"
#include "MaterialGraph/MaterialGraphNode_Comment.h"
#include "Materials/Material.h"
#include "Materials/MaterialFunction.h"
#include "Materials/MaterialExpression.h"
#include "Materials/MaterialExpressionComment.h"
#include "Misc/PackageName.h"
#include "ScopedTransaction.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/UObjectIterator.h"
#include "Widgets/Docking/SDockTab.h"

namespace
{
FMaterialExpressionCollection ExpressionsOf(UObject& Asset)
{
	if (auto* Material = Cast<UMaterial>(&Asset)) return Material->GetExpressionCollection();
	if (auto* Function = Cast<UMaterialFunction>(&Asset))
	{
		auto* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
		auto* Editor = Subsystem ? Subsystem->FindEditorForAsset(Function, false) : nullptr;
		if (Editor && Editor->GetEditorName() == TEXT("MaterialEditor"))
		{
			auto* Preview = Cast<UMaterial>(static_cast<IMaterialEditor*>(Editor)->GetMaterialInterface());
			if (Preview && Preview->MaterialGraph)
			{
				FMaterialExpressionCollection Result;
				TFunction<void(UEdGraph*)> Visit = [&](UEdGraph* Graph)
				{
					for (UEdGraphNode* Node : Graph->Nodes)
					{
						if (auto* ExpressionNode = Cast<UMaterialGraphNode>(Node))
							if (ExpressionNode->MaterialExpression) Result.AddExpression(ExpressionNode->MaterialExpression);
						if (auto* Comment = Cast<UMaterialGraphNode_Comment>(Node))
							if (Comment->MaterialExpressionComment) Result.EditorComments.Add(Comment->MaterialExpressionComment);
					}
					for (UEdGraph* Subgraph : Graph->SubGraphs) if (Subgraph) Visit(Subgraph);
				};
				Visit(Preview->MaterialGraph);
				return Result;
			}
		}
		return Function->GetExpressionCollection();
	}
	return FMaterialExpressionCollection();
}
FString NormalizeMaterialObjectPath(FString Path)
{
	Path.TrimStartAndEndInline();
	const int32 FirstQuote = Path.Find(TEXT("'"));
	const int32 LastQuote = Path.Find(TEXT("'"), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
	if (FirstQuote != INDEX_NONE && LastQuote > FirstQuote)
	{
		Path = Path.Mid(FirstQuote + 1, LastQuote - FirstQuote - 1);
	}
	Path.RemoveFromStart(TEXT("\""));
	Path.RemoveFromEnd(TEXT("\""));
	Path.ReplaceInline(TEXT("\\"), TEXT("/"));

	const int32 ContentMarker = Path.Find(TEXT("/Content/"), ESearchCase::IgnoreCase);
	if (ContentMarker != INDEX_NONE)
	{
		Path = TEXT("/Game/") + Path.Mid(ContentMarker + 9);
	}
	else if (Path.StartsWith(TEXT("Content/"), ESearchCase::IgnoreCase))
	{
		Path = TEXT("/Game/") + Path.Mid(8);
	}

	Path.RemoveFromEnd(FPackageName::GetAssetPackageExtension(), ESearchCase::IgnoreCase);
	const int32 LastSlash = Path.Find(TEXT("/"), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
	const int32 LastDot = Path.Find(TEXT("."), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
	if (Path.StartsWith(TEXT("/")) && LastSlash != INDEX_NONE && LastDot < LastSlash)
	{
		Path += TEXT(".") + Path.Mid(LastSlash + 1);
	}
	return Path;
}

FString GetExpressionParameterName(const UMaterialExpression& Expression)
{
	if (!Expression.HasAParameterName())
	{
		return FString();
	}
	const FName Name = Expression.GetParameterName();
	return Name.IsNone() ? FString() : Name.ToString();
}

TSharedPtr<FVFXForgeNavigatorTarget> MakeTarget(UObject& Material, UMaterialExpression& Expression, const bool bIsComment)
{
	TSharedPtr<FVFXForgeNavigatorTarget> Target = MakeShared<FVFXForgeNavigatorTarget>();
	Target->AssetPath = Material.GetPathName();
	Target->ObjectPath = Expression.GetPathName();
	Target->ExpressionName = Expression.GetFName();
	Target->ExpressionClass = Expression.GetClass()->GetName();
	Target->ParameterName = GetExpressionParameterName(Expression);
	Target->EditorX = Expression.MaterialExpressionEditorX;
	Target->EditorY = Expression.MaterialExpressionEditorY;
	Target->bIsComment = bIsComment;
	Target->Expression = &Expression;

	if (const UMaterialExpressionComment* Comment = Cast<UMaterialExpressionComment>(&Expression))
	{
		Target->Label = FString::Printf(TEXT("Comment: %s"), *Comment->Text);
		Target->SearchText = FString::Printf(TEXT("%s %s %s"), *Comment->Text, *Target->ExpressionClass, *Target->ObjectPath);
	}
	else
	{
		const FString Description = Expression.GetDescription();
		const FString Identity = !Target->ParameterName.IsEmpty() ? Target->ParameterName : (!Description.IsEmpty() ? Description : Expression.GetName());
		Target->Label = FString::Printf(TEXT("%s  [%s]  (%d, %d)"), *Identity, *Target->ExpressionClass, Target->EditorX, Target->EditorY);
		Target->SearchText = FString::Printf(TEXT("%s %s %s %s"), *Identity, *Description, *Target->ExpressionClass, *Target->ObjectPath);
	}
	return Target;
}

UObject& GetLiveMaterial(UObject& Material)
{
	if (Material.IsA<UMaterialFunction>()) return Material; // ExpressionsOf reads the editor graph itself.
	if (GEditor)
	{
		if (UAssetEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
		{
			IAssetEditorInstance* Editor = Subsystem->FindEditorForAsset(&Material, false);
			if (Editor && Editor->GetEditorName() == TEXT("MaterialEditor"))
			{
				if (UMaterial* Preview = Cast<UMaterial>(static_cast<IMaterialEditor*>(Editor)->GetMaterialInterface()))
				{
					return *Preview;
				}
			}
		}
	}
	return Material;
}

FString FormatMaterialPinType(const UEdGraphPin& Pin)
{
	EMaterialValueType Type = MCT_Unknown;
	if (const UMaterialGraphNode* MaterialNode = Cast<UMaterialGraphNode>(Pin.GetOwningNode()))
	{
		Type = MaterialNode->GetPinMaterialValueType(&Pin);
	}
	else if (const UMaterialGraphNode_Root* RootNode = Cast<UMaterialGraphNode_Root>(Pin.GetOwningNode()))
	{
		Type = RootNode->GetPinMaterialValueType(&Pin);
	}

	switch (Type)
	{
	case MCT_Float:
	case MCT_Float1: return TEXT("Float1");
	case MCT_Float2: return TEXT("Float2");
	case MCT_Float3: return TEXT("Float3");
	case MCT_Float4: return TEXT("Float4");
	case MCT_LWCScalar: return TEXT("LWC Float1");
	case MCT_LWCVector2: return TEXT("LWC Float2");
	case MCT_LWCVector3: return TEXT("LWC Float3");
	case MCT_LWCVector4: return TEXT("LWC Float4");
	case MCT_UInt:
	case MCT_UInt1: return TEXT("UInt1");
	case MCT_UInt2: return TEXT("UInt2");
	case MCT_UInt3: return TEXT("UInt3");
	case MCT_UInt4: return TEXT("UInt4");
	case MCT_Bool: return TEXT("Bool");
	case MCT_StaticBool: return TEXT("StaticBool");
	case MCT_Texture2D: return TEXT("Texture2D");
	case MCT_TextureCube: return TEXT("TextureCube");
	case MCT_Texture2DArray: return TEXT("Texture2DArray");
	case MCT_VolumeTexture: return TEXT("VolumeTexture");
	case MCT_MaterialAttributes: return TEXT("MaterialAttributes");
	case MCT_ShadingModel: return TEXT("ShadingModel");
	case MCT_Substrate: return TEXT("Substrate");
	default: return TEXT("Unknown");
	}
}

FString GetTraceNodeLabel(const UEdGraphNode& Node)
{
	FString Label = Node.GetNodeTitle(ENodeTitleType::ListView).ToString();
	Label.ReplaceInline(TEXT("\r"), TEXT(" "));
	Label.ReplaceInline(TEXT("\n"), TEXT(" "));
	return Label.IsEmpty() ? Node.GetName() : Label;
}

FString GetTracePinLabel(const UEdGraphPin& Pin)
{
	const FString DisplayName = Pin.GetDisplayName().ToString();
	if (!DisplayName.IsEmpty())
	{
		return DisplayName;
	}
	return Pin.Direction == EGPD_Input ? TEXT("Input") : TEXT("Output");
}

TArray<FString> TraceConnections(const UEdGraphNode& StartNode, const EEdGraphPinDirection Direction, const int32 MaxDepth)
{
	struct FPendingNode
	{
		const UEdGraphNode* Node = nullptr;
		int32 Depth = 0;
	};

	constexpr int32 MaxConnections = 16;
	TArray<FString> Lines;
	TSet<FString> SeenConnections;
	TSet<const UEdGraphNode*> VisitedNodes;
	TArray<FPendingNode> Pending = { { &StartNode, 0 } };
	VisitedNodes.Add(&StartNode);

	for (int32 PendingIndex = 0; PendingIndex < Pending.Num() && Lines.Num() < MaxConnections; ++PendingIndex)
	{
		const FPendingNode Current = Pending[PendingIndex];
		if (!Current.Node || Current.Depth >= MaxDepth)
		{
			continue;
		}

		for (const UEdGraphPin* CurrentPin : Current.Node->Pins)
		{
			if (!CurrentPin || CurrentPin->Direction != Direction)
			{
				continue;
			}
			for (const UEdGraphPin* LinkedPin : CurrentPin->LinkedTo)
			{
				const UEdGraphNode* LinkedNode = LinkedPin ? LinkedPin->GetOwningNode() : nullptr;
				if (!LinkedPin || !LinkedNode || LinkedNode == Current.Node)
				{
					continue;
				}

				const UEdGraphPin* SourcePin = Direction == EGPD_Input ? LinkedPin : CurrentPin;
				const UEdGraphPin* TargetPin = Direction == EGPD_Input ? CurrentPin : LinkedPin;
				const int32 Hop = Current.Depth + 1;
				const FString Line = FString::Printf(
					TEXT("h%d | %s.%s [%s] -> %s.%s [%s]"),
					Hop,
					*GetTraceNodeLabel(*SourcePin->GetOwningNode()), *GetTracePinLabel(*SourcePin), *FormatMaterialPinType(*SourcePin),
					*GetTraceNodeLabel(*TargetPin->GetOwningNode()), *GetTracePinLabel(*TargetPin), *FormatMaterialPinType(*TargetPin));
				if (!SeenConnections.Contains(Line))
				{
					SeenConnections.Add(Line);
					Lines.Add(Line);
				}

				if (Hop < MaxDepth && !VisitedNodes.Contains(LinkedNode))
				{
					VisitedNodes.Add(LinkedNode);
					Pending.Add({ LinkedNode, Hop });
				}
				if (Lines.Num() >= MaxConnections)
				{
					break;
				}
			}
			if (Lines.Num() >= MaxConnections)
			{
				break;
			}
		}
	}
	return Lines;
}

TSharedPtr<SGraphEditor> FindGraphEditorForNode(const TSharedRef<SWidget>& Widget, const UEdGraphNode* GraphNode)
{
	if (GraphNode && Widget->GetType() == FName(TEXT("SGraphEditor")))
	{
		const TSharedRef<SGraphEditor> GraphEditor = StaticCastSharedRef<SGraphEditor>(Widget);
		if (GraphEditor->GetCurrentGraph() == GraphNode->GetGraph())
		{
			return GraphEditor;
		}
	}

	FChildren* Children = Widget->GetChildren();
	for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
	{
		if (TSharedPtr<SGraphEditor> GraphEditor = FindGraphEditorForNode(Children->GetChildAt(Index), GraphNode))
		{
			return GraphEditor;
		}
	}
	return nullptr;
}

bool FocusExpression(
	IAssetEditorInstance& EditorInstance,
	IMaterialEditor& MaterialEditor,
	UObject& Material,
	UMaterialExpression& Expression)
{
	EditorInstance.FocusWindow(&Material);
	if (Expression.GraphNode)
	{
		const TSharedPtr<FTabManager> TabManager = EditorInstance.GetAssociatedTabManager();
		const TSharedPtr<SDockTab> OwnerTab = TabManager.IsValid() ? TabManager->GetOwnerTab() : nullptr;
		const TSharedPtr<SGraphEditor> GraphEditor = OwnerTab.IsValid()
			? FindGraphEditorForNode(OwnerTab->GetContent(), Expression.GraphNode)
			: nullptr;
		if (GraphEditor.IsValid())
		{
			GraphEditor->ClearSelectionSet();
			GraphEditor->JumpToNode(Expression.GraphNode, false, true);
			return true;
		}
	}

	MaterialEditor.AddToSelection(&Expression);
	MaterialEditor.JumpToExpression(&Expression);
	return false;
}
}

UObject* FVFXForgeMaterialNavigator::LoadMaterial(const FString& AssetPath, FString& OutError)
{
	OutError.Reset();
	const FString ObjectPath = NormalizeMaterialObjectPath(AssetPath);
	if (ObjectPath.IsEmpty())
	{
		OutError = TEXT("Choose a Material asset first.");
		return nullptr;
	}
	UObject* Material = LoadObject<UObject>(nullptr, *ObjectPath);
	if (!Material || (!Material->IsA<UMaterial>() && !Material->IsA<UMaterialFunction>()))
	{
		OutError = FString::Printf(TEXT("Material or Material Function not found: %s (resolved as %s)"), *AssetPath, *ObjectPath);
		return nullptr;
	}
	return Material;
}

UObject* FVFXForgeMaterialNavigator::GetForegroundMaterial(FString& OutError)
{
	OutError.Reset();
	if (!GEditor)
	{
		OutError = TEXT("Unreal Editor is unavailable.");
		return nullptr;
	}
	UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	if (!AssetEditorSubsystem)
	{
		OutError = TEXT("The Asset Editor subsystem is unavailable.");
		return nullptr;
	}

	IAssetEditorInstance* LastActiveEditor = nullptr;
	double LastActivationTime = -1.0;
	for (IAssetEditorInstance* EditorInstance : AssetEditorSubsystem->GetAllOpenEditors())
	{
		if (EditorInstance && (!LastActiveEditor || EditorInstance->GetLastActivationTime() > LastActivationTime))
		{
			LastActiveEditor = EditorInstance;
			LastActivationTime = EditorInstance->GetLastActivationTime();
		}
	}
	if (!LastActiveEditor || LastActiveEditor->GetEditorName() != TEXT("MaterialEditor"))
	{
		OutError = TEXT("The last active asset editor is not a base Material Graph. Activate a Material graph tab, then try again.");
		return nullptr;
	}

	for (UObject* EditedAsset : AssetEditorSubsystem->GetAllEditedAssets())
	{
		if (UObject* Material = EditedAsset; Material && (Material->IsA<UMaterial>() || Material->IsA<UMaterialFunction>()))
		{
			if (AssetEditorSubsystem->FindEditorForAsset(Material, false) == LastActiveEditor)
			{
				return Material;
			}
		}
	}
	// Some docked Material Editors are not reported by GetAllEditedAssets in UE 5.7.
	// Resolve the loaded Material owned by the most recently activated editor.
	for (TObjectIterator<UObject> It; It; ++It)
	{
		UObject* Material = *It;
		if ((Material->IsA<UMaterial>() || Material->IsA<UMaterialFunction>()) && Material->IsAsset() && AssetEditorSubsystem->FindEditorForAsset(Material, false) == LastActiveEditor)
		{
			return Material;
		}
	}

	OutError = TEXT("The active Material Graph asset could not be resolved. Activate its graph tab, then try again.");
	return nullptr;
}

bool FVFXForgeMaterialNavigator::GetSelectedTarget(
	UObject& Material,
	TSharedPtr<FVFXForgeNavigatorTarget>& OutTarget,
	FString& OutError)
{
	OutTarget.Reset();
	TArray<TSharedPtr<FVFXForgeNavigatorTarget>> Selected;
	if (!GetSelectedTargets(Material, Selected, OutError) || Selected.Num() != 1) return false;
	OutTarget = Selected[0];
	return true;
}

bool FVFXForgeMaterialNavigator::GetSelectedTargets(UObject& Material,
	TArray<TSharedPtr<FVFXForgeNavigatorTarget>>& OutTargets, FString& OutError)
{
	OutTargets.Reset();
	OutError.Reset();
	TSharedPtr<IMaterialEditor> MaterialEditor = FMaterialEditorUtilities::GetIMaterialEditorForObject(&Material);
	IMaterialEditor* MaterialEditorPtr = MaterialEditor.Get();
	if (!MaterialEditorPtr && GEditor)
	{
		if (UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
		{
			IAssetEditorInstance* EditorInstance = AssetEditorSubsystem->FindEditorForAsset(&Material, false);
			if (EditorInstance && EditorInstance->GetEditorName() == TEXT("MaterialEditor"))
			{
				MaterialEditorPtr = static_cast<IMaterialEditor*>(EditorInstance);
			}
		}
	}
	if (!MaterialEditorPtr)
	{
		OutError = TEXT("The foreground Material Editor graph could not be resolved.");
		return false;
	}

	TArray<UMaterialExpression*> SelectedExpressions;
	for (UObject* SelectedObject : MaterialEditorPtr->GetSelectedNodes())
	{
		if (UMaterialGraphNode_Comment* CommentNode = Cast<UMaterialGraphNode_Comment>(SelectedObject))
		{
			if (CommentNode->MaterialExpressionComment)
			{
				SelectedExpressions.Add(CommentNode->MaterialExpressionComment);
			}
		}
		else if (UMaterialGraphNode* ExpressionNode = Cast<UMaterialGraphNode>(SelectedObject))
		{
			if (ExpressionNode->MaterialExpression)
			{
				SelectedExpressions.Add(ExpressionNode->MaterialExpression);
			}
		}
	}

	if (SelectedExpressions.IsEmpty())
	{
		OutError = SelectedExpressions.IsEmpty()
			? TEXT("Select one node or comment in the active Material Graph first.")
			: TEXT("Select exactly one Material Graph node or comment.");
		return false;
	}

	SelectedExpressions.Sort([](const UMaterialExpression& A, const UMaterialExpression& B) { return A.GetName() < B.GetName(); });
	for (UMaterialExpression* Expression : SelectedExpressions)
		OutTargets.Add(MakeTarget(Material, *Expression, Expression->IsA<UMaterialExpressionComment>()));
	return true;
}

FString FVFXForgeMaterialNavigator::BuildCompactContext(UObject& Material, const TArray<TSharedPtr<FVFXForgeNavigatorTarget>>& Targets)
{
	FString Text = FString::Printf(TEXT("Forge | %s | %s (%d selected)\nAsset: %s\nScope: selected nodes/region; interpret my accompanying question. Snapshot only, not change history.\n"),
		Material.IsA<UMaterialFunction>() ? TEXT("Material Function") : TEXT("Material"), Targets.Num() > 1 ? TEXT("region") : TEXT("node"), Targets.Num(), *Material.GetPathName());
	TSet<FString> Edges;
	bool bLimited = Targets.Num() > 64;
	for (int32 Index = 0; Index < FMath::Min(Targets.Num(), 64); ++Index)
	{
		if (!Targets[Index]) continue;
		UMaterialExpression* Expression = ResolveTarget(GetLiveMaterial(Material), *Targets[Index]);
		if (!Expression) { Text += TEXT("- Unavailable node; refresh selection.\n"); continue; }
		FString Type = Expression->GetClass()->GetName(); Type.RemoveFromStart(TEXT("MaterialExpression"));
		FString Description = Expression->GetDescription(); Description.ReplaceInline(TEXT("\n"), TEXT(" "));
		Text += FString::Printf(TEXT("- %s | %s | %s\n"), *Expression->GetName(), *Type, *Description.Left(200));
		for (const TCHAR* Name : { TEXT("ParameterName"), TEXT("DefaultValue"), TEXT("R"), TEXT("G"), TEXT("B"), TEXT("A"), TEXT("Constant"), TEXT("ConstA"), TEXT("ConstB"), TEXT("Texture"), TEXT("Text"), TEXT("Code"), TEXT("OutputType"), TEXT("AdditionalOutputs"), TEXT("AdditionalDefines"), TEXT("IncludeFilePaths") })
		{
			if (const FProperty* Property = Expression->GetClass()->FindPropertyByName(Name))
			{
				FString Value;
				Property->ExportText_InContainer(0, Value, Expression, nullptr, Expression, PPF_None);
				const bool bCode = FCString::Strcmp(Name, TEXT("Code")) == 0;
				if (!bCode) Value.ReplaceInline(TEXT("\n"), TEXT(" "));
				const int32 Limit = bCode ? 1600 : 160;
				if (!Value.IsEmpty()) Text += FString::Printf(TEXT("  %s=%s%s\n"), Name, *Value.Left(Limit), Value.Len() > Limit ? TEXT(" [truncated; inspect source for remainder]") : TEXT(""));
			}
		}
		if (!Expression->GraphNode) continue;
		for (const UEdGraphPin* Pin : Expression->GraphNode->Pins)
		{
			if (!Pin) continue;
			if (Pin->Direction == EGPD_Input && Pin->LinkedTo.IsEmpty() && !Pin->DefaultValue.IsEmpty())
				Text += FString::Printf(TEXT("  %s = %s\n"), *GetTracePinLabel(*Pin), *Pin->DefaultValue.Left(120));
			for (const UEdGraphPin* Other : Pin->LinkedTo)
			{
				if (!Other) continue;
				const UEdGraphPin* From = Pin->Direction == EGPD_Output ? Pin : Other;
				const UEdGraphPin* To = Pin->Direction == EGPD_Output ? Other : Pin;
				auto Identity = [](const UEdGraphNode* Node)
				{
					const auto* MatNode = Cast<UMaterialGraphNode>(Node);
					return MatNode && MatNode->MaterialExpression ? MatNode->MaterialExpression->GetName() : Node->GetName();
				};
				if (Edges.Num() < 128) Edges.Add(FString::Printf(TEXT("%s.%s -> %s.%s"), *Identity(From->GetOwningNode()), *GetTracePinLabel(*From), *Identity(To->GetOwningNode()), *GetTracePinLabel(*To)));
				else bLimited = true;
			}
		}
	}
	TArray<FString> SortedEdges = Edges.Array(); SortedEdges.Sort();
	if (!SortedEdges.IsEmpty()) Text += TEXT("Connections (selected region + immediate boundary):\n") + FString::Join(SortedEdges, TEXT("\n")) + TEXT("\n");
	if (bLimited) Text += TEXT("[Truncated: maximum 64 nodes / 128 edges]\n");
	return Text;
}

bool FVFXForgeMaterialNavigator::ArrangeSelectedNodes(UObject& ExpectedMaterial, FString& OutError, int32& OutMovedCount)
{
	OutError.Reset();
	OutMovedCount = 0;
	if (!GEditor)
	{
		OutError = TEXT("Unreal Editor is unavailable.");
		return false;
	}

	UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	if (!AssetEditorSubsystem)
	{
		OutError = TEXT("The Asset Editor subsystem is unavailable.");
		return false;
	}

	if (GetForegroundMaterial(OutError) != &ExpectedMaterial)
	{
		OutError = TEXT("Navigator material does not match the active Material Graph. Use Open Material before arranging.");
		return false;
	}
	IAssetEditorInstance* MaterialEditorInstance = AssetEditorSubsystem->FindEditorForAsset(&ExpectedMaterial, false);
	if (!MaterialEditorInstance || MaterialEditorInstance->GetEditorName() != TEXT("MaterialEditor"))
	{
		OutError = TEXT("Activate a Material or Material Function graph first.");
		return false;
	}

	IMaterialEditor* MaterialEditor = static_cast<IMaterialEditor*>(MaterialEditorInstance);
	TArray<UMaterialExpression*> Expressions;
	TArray<UMaterialGraphNode*> GraphNodes;
	for (UObject* SelectedObject : MaterialEditor->GetSelectedNodes())
	{
		if (UMaterialGraphNode* GraphNode = Cast<UMaterialGraphNode>(SelectedObject))
		{
			if (GraphNode->MaterialExpression)
			{
				Expressions.Add(GraphNode->MaterialExpression);
				GraphNodes.Add(GraphNode);
			}
		}
	}
	if (Expressions.Num() < 2)
	{
		OutError = TEXT("Select at least two Material Graph nodes before arranging.");
		return false;
	}

	TMap<UMaterialGraphNode*, int32> RankByNode;
	TSet<UMaterialGraphNode*> SelectedSet;
	for (UMaterialGraphNode* Node : GraphNodes)
	{
		SelectedSet.Add(Node);
		RankByNode.Add(Node, 0);
	}

	// Relax selected output-to-input edges. Bounded passes keep cyclic graphs deterministic.
	for (int32 Pass = 0; Pass < GraphNodes.Num(); ++Pass)
	{
		bool bChanged = false;
		for (UMaterialGraphNode* Source : GraphNodes)
		{
			const int32 SourceRank = RankByNode.FindRef(Source);
			for (UEdGraphPin* Pin : Source->Pins)
			{
				if (!Pin || Pin->Direction != EGPD_Output)
				{
					continue;
				}
				for (UEdGraphPin* LinkedPin : Pin->LinkedTo)
				{
					UMaterialGraphNode* Target = LinkedPin ? Cast<UMaterialGraphNode>(LinkedPin->GetOwningNode()) : nullptr;
					if (!Target || !SelectedSet.Contains(Target) || Target == Source)
					{
						continue;
					}
					const int32 CandidateRank = FMath::Min(SourceRank + 1, GraphNodes.Num() - 1);
					if (CandidateRank > RankByNode.FindRef(Target))
					{
						RankByNode[Target] = CandidateRank;
						bChanged = true;
					}
				}
			}
		}
		if (!bChanged)
		{
			break;
		}
	}

	int32 AnchorX = MAX_int32;
	int32 AnchorY = MAX_int32;
	TMap<int32, TArray<UMaterialGraphNode*>> Columns;
	for (UMaterialGraphNode* Node : GraphNodes)
	{
		AnchorX = FMath::Min(AnchorX, Node->NodePosX);
		AnchorY = FMath::Min(AnchorY, Node->NodePosY);
		Columns.FindOrAdd(RankByNode.FindRef(Node)).Add(Node);
	}

	constexpr int32 ColumnSpacing = 480;
	constexpr int32 RowSpacing = 280;
	const FScopedTransaction Transaction(NSLOCTEXT("VFXForge", "ArrangeMaterialSelection", "Arrange Material Graph Selection"));
	UEdGraph* Graph = GraphNodes[0] ? GraphNodes[0]->GetGraph() : nullptr;
	if (Graph)
	{
		Graph->Modify();
	}

	TArray<int32> ColumnRanks;
	Columns.GetKeys(ColumnRanks);
	ColumnRanks.Sort();
	for (const int32 Rank : ColumnRanks)
	{
		TArray<UMaterialGraphNode*>& Column = Columns[Rank];
		Column.Sort([](const UMaterialGraphNode& A, const UMaterialGraphNode& B)
		{
			return A.NodePosY == B.NodePosY ? A.NodePosX < B.NodePosX : A.NodePosY < B.NodePosY;
		});
		for (int32 Row = 0; Row < Column.Num(); ++Row)
		{
			UMaterialGraphNode* Node = Column[Row];
			UMaterialExpression* Expression = Node ? Node->MaterialExpression : nullptr;
			if (!Node || !Expression)
			{
				continue;
			}
			const int32 NewX = AnchorX + Rank * ColumnSpacing;
			const int32 NewY = AnchorY + Row * RowSpacing;
			Node->Modify();
			Expression->Modify();
			Node->NodePosX = NewX;
			Node->NodePosY = NewY;
			Expression->MaterialExpressionEditorX = NewX;
			Expression->MaterialExpressionEditorY = NewY;
			Expression->GetOutermost()->MarkPackageDirty();
			++OutMovedCount;
		}
	}

	if (Graph)
	{
		Graph->NotifyGraphChanged();
	}
	return OutMovedCount > 0;
}

void FVFXForgeMaterialNavigator::FindTargets(UObject& Material, const FString& Query, TArray<TSharedPtr<FVFXForgeNavigatorTarget>>& OutTargets)
{
	OutTargets.Reset();
	const FString TrimmedQuery = Query.TrimStartAndEnd();
	UObject& LiveMaterial = GetLiveMaterial(Material);
	for (UMaterialExpression* Expression : ExpressionsOf(LiveMaterial).Expressions)
	{
		if (!Expression)
		{
			continue;
		}
		TSharedPtr<FVFXForgeNavigatorTarget> Target = MakeTarget(Material, *Expression, false);
		if (TrimmedQuery.IsEmpty() || Target->SearchText.Contains(TrimmedQuery, ESearchCase::IgnoreCase))
		{
			OutTargets.Add(MoveTemp(Target));
		}
	}
	for (UMaterialExpressionComment* Comment : ExpressionsOf(LiveMaterial).EditorComments)
	{
		if (!Comment)
		{
			continue;
		}
		TSharedPtr<FVFXForgeNavigatorTarget> Target = MakeTarget(Material, *Comment, true);
		if (TrimmedQuery.IsEmpty() || Target->SearchText.Contains(TrimmedQuery, ESearchCase::IgnoreCase))
		{
			OutTargets.Add(MoveTemp(Target));
		}
	}
	OutTargets.Sort([](const TSharedPtr<FVFXForgeNavigatorTarget>& A, const TSharedPtr<FVFXForgeNavigatorTarget>& B)
	{
		return A.IsValid() && B.IsValid() ? A->Label < B->Label : A.IsValid();
	});
}

UMaterialExpression* FVFXForgeMaterialNavigator::ResolveTarget(UObject& Material, const FVFXForgeNavigatorTarget& Target)
{
	auto ResolveIn = [&Target](const auto& Expressions) -> UMaterialExpression*
	{
		for (UMaterialExpression* Expression : Expressions)
		{
			if (Expression && (Expression == Target.Expression.Get() || Expression->GetPathName() == Target.ObjectPath))
			{
				return Expression;
			}
		}
		for (UMaterialExpression* Expression : Expressions)
		{
			// Object names survive the editor's preview duplicate; coordinates and parameter GUIDs are not identities.
			if (Expression && !Target.ExpressionName.IsNone() && Expression->GetFName() == Target.ExpressionName
				&& Expression->GetClass()->GetName() == Target.ExpressionClass)
			{
				return Expression;
			}
		}
		return nullptr;
	};

	if (Target.bIsComment)
	{
		return ResolveIn(ExpressionsOf(Material).EditorComments);
	}
	return ResolveIn(ExpressionsOf(Material).Expressions);
}

FString FVFXForgeMaterialNavigator::DescribeConnections(UObject& Material, const FVFXForgeNavigatorTarget& Target)
{
	UMaterialExpression* Expression = ResolveTarget(GetLiveMaterial(Material), Target);
	if (!Expression || !Expression->GraphNode)
	{
		return TEXT("Connections\nGraph connection data is not available until the Material Editor graph is open.");
	}

	const TArray<FString> Upstream = TraceConnections(*Expression->GraphNode, EGPD_Input, 2);
	const TArray<FString> Downstream = TraceConnections(*Expression->GraphNode, EGPD_Output, 2);
	return FString::Printf(
		TEXT("Connections (max 2 hops)\nUpstream\n%s\nDownstream\n%s"),
		Upstream.IsEmpty() ? TEXT("none") : *FString::Join(Upstream, TEXT("\n")),
		Downstream.IsEmpty() ? TEXT("none") : *FString::Join(Downstream, TEXT("\n")));
}

bool FVFXForgeMaterialNavigator::SelectTarget(UObject& Material, const FVFXForgeNavigatorTarget& Target, FString& OutError)
{
	OutError.Reset();
	UAssetEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	IAssetEditorInstance* Editor = Subsystem ? Subsystem->FindEditorForAsset(&Material, false) : nullptr;
	UMaterialExpression* Expression = ResolveTarget(GetLiveMaterial(Material), Target);
	if (Editor && Editor->GetEditorName() == TEXT("MaterialEditor") && Expression && Expression->GraphNode)
	{
		const TSharedPtr<FTabManager> Manager = Editor->GetAssociatedTabManager();
		const TSharedPtr<SDockTab> Tab = Manager.IsValid() ? Manager->GetOwnerTab() : nullptr;
		const TSharedPtr<SGraphEditor> Graph = Tab.IsValid() ? FindGraphEditorForNode(Tab->GetContent(), Expression->GraphNode) : nullptr;
		if (Graph.IsValid())
		{
			Graph->ClearSelectionSet();
			Graph->SetNodeSelection(Expression->GraphNode, true);
			return true;
		}
	}
	OutError = TEXT("Could not select the node in the open Material Graph. Refresh the context.");
	return false;
}

bool FVFXForgeMaterialNavigator::FocusTarget(UObject& Material, const FVFXForgeNavigatorTarget& Target, FString& OutError)
{
	OutError.Reset();
	if (!GEditor)
	{
		OutError = TEXT("Unreal Editor is unavailable.");
		return false;
	}
	UMaterialExpression* Expression = ResolveTarget(GetLiveMaterial(Material), Target);
	if (!Expression)
	{
		OutError = TEXT("The target no longer exists. Run Find again.");
		return false;
	}
	UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	if (!AssetEditorSubsystem)
	{
		OutError = TEXT("The Asset Editor subsystem is unavailable.");
		return false;
	}

	IAssetEditorInstance* EditorInstance = AssetEditorSubsystem->FindEditorForAsset(&Material, true);
	if (!EditorInstance)
	{
		if (!AssetEditorSubsystem->OpenEditorForAsset(&Material))
		{
			OutError = TEXT("Could not open the Material Editor.");
			return false;
		}
		EditorInstance = AssetEditorSubsystem->FindEditorForAsset(&Material, true);
	}

	TSharedPtr<IMaterialEditor> MaterialEditor = FMaterialEditorUtilities::GetIMaterialEditorForObject(Expression);
	if (!MaterialEditor.IsValid())
	{
		MaterialEditor = FMaterialEditorUtilities::GetIMaterialEditorForObject(&Material);
	}
	IMaterialEditor* MaterialEditorPtr = MaterialEditor.Get();
	if (!MaterialEditorPtr)
	{
		if (!EditorInstance || EditorInstance->GetEditorName() != TEXT("MaterialEditor"))
		{
			OutError = TEXT("Material Editor is open, but Navigator could not resolve its graph toolkit.");
			return false;
		}
		MaterialEditorPtr = static_cast<IMaterialEditor*>(EditorInstance);
	}
	if (UMaterial* EditorMaterial = Cast<UMaterial>(MaterialEditorPtr->GetMaterialInterface()); EditorMaterial && !Material.IsA<UMaterialFunction>())
	{
		if (UMaterialExpression* EditorExpression = ResolveTarget(*EditorMaterial, Target))
		{
			Expression = EditorExpression;
		}
	}
	FocusExpression(*EditorInstance, *MaterialEditorPtr, Material, *Expression);

	const TWeakObjectPtr<UObject> WeakMaterial(&Material);
	const TWeakObjectPtr<UMaterialExpression> WeakExpression(Expression);
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
		[WeakMaterial, WeakExpression](float)
		{
			UObject* DeferredMaterial = WeakMaterial.Get();
			UMaterialExpression* DeferredExpression = WeakExpression.Get();
			if (!GEditor || !DeferredMaterial || !DeferredExpression)
			{
				return false;
			}
			UAssetEditorSubsystem* DeferredSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
			IAssetEditorInstance* DeferredEditor = DeferredSubsystem
				? DeferredSubsystem->FindEditorForAsset(DeferredMaterial, false)
				: nullptr;
			if (DeferredEditor && DeferredEditor->GetEditorName() == TEXT("MaterialEditor"))
			{
				FocusExpression(
					*DeferredEditor,
					*static_cast<IMaterialEditor*>(DeferredEditor),
					*DeferredMaterial,
					*DeferredExpression);
			}
			return false;
		}),
		0.05f);
	return true;
}
