#include "VFXForgeMaterialInspection.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "DataDrivenShaderPlatformInfo.h"
#include "Engine/Texture.h"
#include "Engine/Texture2D.h"
#include "MaterialEditingLibrary.h"
#include "MaterialShaderType.h"
#include "MaterialShared.h"
#include "Materials/MaterialInstance.h"
#include "RHIGlobals.h"
#include "Misc/Crc.h"
#include "Serialization/JsonSerializer.h"
#include "Materials/Material.h"
#include "Materials/MaterialFunction.h"
#include "Materials/MaterialExpression.h"
#include "Materials/MaterialExpressionComment.h"
#include "Materials/MaterialExpressionNamedReroute.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"
#include "VFXForgeMaterialOperationModel.h"
#include "VFXForgeReflectionSnapshot.h"

namespace
{
TSharedRef<FJsonObject> MakeInspectionError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), false);
	Result->SetStringField(TEXT("error_code"), Code);
	Result->SetStringField(TEXT("error_message"), Message);
	return Result;
}

// True when a Material output pin has its inline constant switched on, in which case the compiler
// ignores whatever expression is wired into it.
bool OutputUsesInlineConstant(UMaterial& Material, EMaterialProperty Property)
{
	const UMaterialEditorOnlyData* Data = Material.GetEditorOnlyData();
	if (!Data)
	{
		return false;
	}
	switch (Property)
	{
	case MP_BaseColor: return Data->BaseColor.UseConstant != 0;
	case MP_EmissiveColor: return Data->EmissiveColor.UseConstant != 0;
	case MP_Opacity: return Data->Opacity.UseConstant != 0;
	case MP_OpacityMask: return Data->OpacityMask.UseConstant != 0;
	case MP_Roughness: return Data->Roughness.UseConstant != 0;
	case MP_Metallic: return Data->Metallic.UseConstant != 0;
	case MP_Specular: return Data->Specular.UseConstant != 0;
	case MP_Normal: return Data->Normal.UseConstant != 0;
	case MP_AmbientOcclusion: return Data->AmbientOcclusion.UseConstant != 0;
	case MP_Refraction: return Data->Refraction.UseConstant != 0;
	case MP_WorldPositionOffset: return Data->WorldPositionOffset.UseConstant != 0;
	default: return false;
	}
}

FString MakeHandleString(const UMaterialExpression& Expression)
{
	if (Expression.MaterialExpressionGuid.IsValid())
	{
		return FString::Printf(TEXT("material-expression:%s"), *Expression.MaterialExpressionGuid.ToString());
	}
	return FString::Printf(TEXT("unstable-expression:%s"), *Expression.GetPathName());
}

// Build handle -> members for the whole material (expressions + comments share the
// GUID/handle namespace). Members are ordered as encountered.
void CollectHandleMembers(const FMaterialExpressionCollection& Collection, TMap<FString, TArray<UMaterialExpression*>>& OutMembers)
{
	for (UMaterialExpression* Expression : Collection.Expressions)
	{
		if (Expression && Expression->MaterialExpressionGuid.IsValid())
		{
			OutMembers.FindOrAdd(MakeHandleString(*Expression)).Add(Expression);
		}
	}
	for (UMaterialExpressionComment* Comment : Collection.EditorComments)
	{
		if (Comment && Comment->MaterialExpressionGuid.IsValid())
		{
			OutMembers.FindOrAdd(MakeHandleString(*Comment)).Add(Comment);
		}
	}
}

// A handle is stable only when its GUID is valid AND unique in the material. A
// duplicated GUID would let a keyed lookup silently bind to the wrong node, so it
// is reported unstable here and refused at mutation time.
FString MakeNodeHandle(const UMaterialExpression& Expression, const TSet<FString>& DuplicateHandles, bool& bOutIsStable)
{
	if (Expression.MaterialExpressionGuid.IsValid())
	{
		const FString Handle = FString::Printf(TEXT("material-expression:%s"), *Expression.MaterialExpressionGuid.ToString());
		bOutIsStable = !DuplicateHandles.Contains(Handle);
		return Handle;
	}

	bOutIsStable = false;
	return FString::Printf(TEXT("unstable-expression:%s"), *Expression.GetPathName());
}

FString GetOutputName(UMaterialExpression& Expression, const int32 OutputIndex)
{
	const TArray<FExpressionOutput>& Outputs = Expression.GetOutputs();
	return Outputs.IsValidIndex(OutputIndex) ? Outputs[OutputIndex].OutputName.ToString() : FString();
}

FString GetBlendModeName(const EBlendMode BlendMode)
{
	const UEnum* BlendModeEnum = StaticEnum<EBlendMode>();
	return BlendModeEnum
		? BlendModeEnum->GetNameStringByValue(static_cast<int64>(BlendMode))
		: FString::FromInt(static_cast<int32>(BlendMode));
}

using FNamedRerouteUsageMap = TMap<const UMaterialExpressionNamedRerouteDeclaration*, TArray<UMaterialExpression*>>;

FNamedRerouteUsageMap CollectNamedRerouteUsages(const TArray<TObjectPtr<UMaterialExpression>>& Expressions)
{
	FNamedRerouteUsageMap Usages;
	for (UMaterialExpression* Expression : Expressions)
	{
		if (const UMaterialExpressionNamedRerouteUsage* Usage = Cast<UMaterialExpressionNamedRerouteUsage>(Expression))
		{
			if (IsValid(Usage->Declaration))
			{
				Usages.FindOrAdd(Usage->Declaration).Add(Expression);
			}
		}
	}
	return Usages;
}

// A usage reads its declaration without a wire, so input_connections alone cannot show the link.
TSharedPtr<FJsonObject> MakeNamedRerouteInfo(UMaterialExpression& Expression, const FNamedRerouteUsageMap& Usages)
{
	if (const UMaterialExpressionNamedRerouteDeclaration* Declaration = Cast<UMaterialExpressionNamedRerouteDeclaration>(&Expression))
	{
		TSharedRef<FJsonObject> Info = MakeShared<FJsonObject>();
		Info->SetStringField(TEXT("role"), TEXT("declaration"));
		Info->SetStringField(TEXT("name"), Declaration->Name.ToString());
		Info->SetBoolField(TEXT("input_connected"), Declaration->Input.Expression != nullptr);
		TArray<TSharedPtr<FJsonValue>> UsageHandles;
		if (const TArray<UMaterialExpression*>* Found = Usages.Find(Declaration))
		{
			for (UMaterialExpression* Usage : *Found)
			{
				UsageHandles.Add(MakeShared<FJsonValueString>(MakeHandleString(*Usage)));
			}
		}
		Info->SetNumberField(TEXT("usage_count"), UsageHandles.Num());
		Info->SetArrayField(TEXT("usage_handles"), UsageHandles);
		return Info;
	}
	if (const UMaterialExpressionNamedRerouteUsage* Usage = Cast<UMaterialExpressionNamedRerouteUsage>(&Expression))
	{
		TSharedRef<FJsonObject> Info = MakeShared<FJsonObject>();
		Info->SetStringField(TEXT("role"), TEXT("usage"));
		const bool bValid = IsValid(Usage->Declaration);
		Info->SetBoolField(TEXT("declaration_valid"), bValid);
		if (bValid)
		{
			Info->SetStringField(TEXT("name"), Usage->Declaration->Name.ToString());
			Info->SetStringField(TEXT("declaration_handle"), MakeHandleString(*Usage->Declaration));
		}
		return Info;
	}
	return nullptr;
}

void AppendInputFingerprint(FString& InOutRecord, const FExpressionInput& Input)
{
	InOutRecord += TEXT("|");
	if (Input.Expression && Input.Expression->MaterialExpressionGuid.IsValid())
	{
		InOutRecord += Input.Expression->MaterialExpressionGuid.ToString();
	}
	InOutRecord += FString::Printf(TEXT(":%d"), Input.OutputIndex);
}
}

UMaterial* FVFXForgeMaterialInspection::LoadMaterial(
	const FString& AssetPath,
	FString& OutErrorCode,
	FString& OutErrorMessage)
{
	if (!IsInGameThread())
	{
		OutErrorCode = TEXT("GAME_THREAD_REQUIRED");
		OutErrorMessage = TEXT("Material UObject access must run on the Unreal game thread.");
		return nullptr;
	}
	if (AssetPath.IsEmpty())
	{
		OutErrorCode = TEXT("INVALID_ASSET_PATH");
		OutErrorMessage = TEXT("asset_path must be a non-empty Unreal asset path.");
		return nullptr;
	}

	UObject* Asset = StaticLoadObject(UObject::StaticClass(), nullptr, *AssetPath);
	if (!Asset)
	{
		OutErrorCode = TEXT("MATERIAL_NOT_FOUND");
		OutErrorMessage = FString::Printf(TEXT("No asset could be loaded at %s."), *AssetPath);
		return nullptr;
	}

	UMaterial* Material = Cast<UMaterial>(Asset);
	if (!Material)
	{
		OutErrorCode = TEXT("ASSET_TYPE_MISMATCH");
		OutErrorMessage = FString::Printf(TEXT("Asset %s is %s, not UMaterial."), *AssetPath, *Asset->GetClass()->GetName());
		return nullptr;
	}

	return Material;
}

bool FVFXForgeMaterialInspection::IsOutputInlineConstant(UMaterial& Material, EMaterialProperty Property)
{
	return OutputUsesInlineConstant(Material, Property);
}

bool FVFXForgeMaterialInspection::Inspect(
	const FString& AssetPath,
	const int32 RequestedMaxNodes,
	TSharedPtr<FJsonObject>& OutResult)
{
	FInspectOptions Options;
	Options.MaxNodes = RequestedMaxNodes;
	return Inspect(AssetPath, Options, OutResult);
}

bool FVFXForgeMaterialInspection::Inspect(
	const FString& AssetPath,
	const FInspectOptions& Options,
	TSharedPtr<FJsonObject>& OutResult)
{
	FString ErrorCode;
	FString ErrorMessage;
	UMaterial* Material = LoadMaterial(AssetPath, ErrorCode, ErrorMessage);
	// Inspection accepts function graphs, but the mutation loader remains material-only.
	UMaterialFunctionInterface* FunctionAsset = !Material && ErrorCode == TEXT("ASSET_TYPE_MISMATCH")
		? Cast<UMaterialFunctionInterface>(StaticLoadObject(UObject::StaticClass(), nullptr, *AssetPath)) : nullptr;
	UMaterialFunction* Function = FunctionAsset ? FunctionAsset->GetBaseFunction() : nullptr;
	if (!Material && !Function)
	{
		OutResult = MakeInspectionError(ErrorCode, ErrorMessage);
		return false;
	}

	const int32 EffectiveMaxNodes = FMath::Clamp(Options.MaxNodes, 1, HardMaxNodes);
	UObject* Asset = Material ? static_cast<UObject*>(Material) : FunctionAsset;
	const FMaterialExpressionCollection& Collection = Material ? Material->GetExpressionCollection() : Function->GetExpressionCollection();
	const TArray<TObjectPtr<UMaterialExpression>>& Expressions = Collection.Expressions;
	const TArray<TObjectPtr<UMaterialExpressionComment>>& Comments =
		Collection.EditorComments;
	const bool bHandleMode = !Options.NodeHandles.IsEmpty();
	const int32 WindowStart = bHandleMode ? 0 : FMath::Clamp(Options.Offset, 0, Expressions.Num());
	// Comments and material-level properties describe the whole graph; they are
	// returned once, on the first page, not repeated on every continuation page.
	const bool bFirstPage = !bHandleMode && WindowStart == 0;
	const int32 ReturnedCommentCount = bFirstPage ? FMath::Min(Comments.Num(), EffectiveMaxNodes) : 0;

	// Whole-material handle census. A handle owned by more than one node is ambiguous:
	// it is reported unstable below and carries a disambiguation list so the caller can
	// tell the colliding nodes apart by object_path/label/type.
	TMap<FString, TArray<UMaterialExpression*>> HandleMembers;
	CollectHandleMembers(Collection, HandleMembers);
	TSet<FString> DuplicateHandles;
	for (const TPair<FString, TArray<UMaterialExpression*>>& Pair : HandleMembers)
	{
		if (Pair.Value.Num() > 1)
		{
			DuplicateHandles.Add(Pair.Key);
		}
	}

	TArray<TSharedPtr<FJsonValue>> ExpressionValues;
	VFXForgeReflectionSnapshot::FOptions RecipeOptions;
	RecipeOptions.bEditableOnly = true;
	RecipeOptions.MaxDepth = 24;
	RecipeOptions.MaxContainerEntries = 10000;
	VFXForgeReflectionSnapshot::FStats RecipeStats;
	const FNamedRerouteUsageMap NamedRerouteUsages = CollectNamedRerouteUsages(Expressions);
	TSet<FString> RequestedHandles;
	for (const FString& Handle : Options.NodeHandles)
	{
		RequestedHandles.Add(Handle);
	}
	TSet<FString> FoundHandles;
	// Source index of each entry in ExpressionValues, for next_offset after budget trimming.
	TArray<int32> ReturnedSourceIndices;
	TArray<FString> ReturnedHandles;
	bool bSelectionLimited = false;
	for (int32 ExpressionIndex = WindowStart; ExpressionIndex < Expressions.Num(); ++ExpressionIndex)
	{
		UMaterialExpression* Expression = Expressions[ExpressionIndex];
		if (!Expression)
		{
			continue;
		}
		if (bHandleMode && !RequestedHandles.Contains(MakeHandleString(*Expression)))
		{
			continue;
		}
		if (ExpressionValues.Num() >= EffectiveMaxNodes)
		{
			bSelectionLimited = true;
			break;
		}
		if (bHandleMode)
		{
			FoundHandles.Add(MakeHandleString(*Expression));
		}

		bool bHasStableHandle = false;
		TSharedRef<FJsonObject> ExpressionObject = MakeShared<FJsonObject>();
		const FString NodeHandle = MakeNodeHandle(*Expression, DuplicateHandles, bHasStableHandle);
		ExpressionObject->SetStringField(TEXT("node_handle"), NodeHandle);
		ExpressionObject->SetBoolField(TEXT("handle_is_stable"), bHasStableHandle);
		// object_path is always unique and is provided so a reader can tell colliding
		// nodes apart. It is NOT a mutation target: the edit tools accept only
		// material-expression:<GUID> or alias:<name>. A node with a duplicated GUID
		// cannot be edited until its GUID is made unique in Unreal.
		ExpressionObject->SetStringField(TEXT("object_path"), Expression->GetPathName());
		if (const TArray<UMaterialExpression*>* Members = HandleMembers.Find(NodeHandle); Members && Members->Num() > 1)
		{
			ExpressionObject->SetBoolField(TEXT("handle_ambiguous"), true);
			TSharedRef<FJsonObject> Ambiguity = MakeShared<FJsonObject>();
			Ambiguity->SetNumberField(TEXT("duplicate_count"), Members->Num());
			TArray<TSharedPtr<FJsonValue>> Siblings;
			for (UMaterialExpression* Member : *Members)
			{
				if (!Member) continue;
				TSharedRef<FJsonObject> SiblingJson = MakeShared<FJsonObject>();
				SiblingJson->SetStringField(TEXT("object_path"), Member->GetPathName());
				SiblingJson->SetStringField(TEXT("class"), Member->GetClass()->GetName());
				SiblingJson->SetStringField(TEXT("label"), Member->GetDescription());
				SiblingJson->SetNumberField(TEXT("editor_x"), Member->MaterialExpressionEditorX);
				SiblingJson->SetNumberField(TEXT("editor_y"), Member->MaterialExpressionEditorY);
				Siblings.Add(MakeShared<FJsonValueObject>(SiblingJson));
			}
			Ambiguity->SetArrayField(TEXT("nodes"), Siblings);
			ExpressionObject->SetObjectField(TEXT("handle_ambiguity"), Ambiguity);
		}
		ExpressionObject->SetStringField(TEXT("class"), Expression->GetClass()->GetName());
		ExpressionObject->SetStringField(TEXT("description"), Expression->GetDescription());
		ExpressionObject->SetNumberField(TEXT("editor_x"), Expression->MaterialExpressionEditorX);
		ExpressionObject->SetNumberField(TEXT("editor_y"), Expression->MaterialExpressionEditorY);
		ExpressionObject->SetObjectField(
			TEXT("recipe_properties"),
			VFXForgeReflectionSnapshot::SnapshotObject(*Expression, RecipeOptions, RecipeStats));
		if (Expression->HasAParameterName())
		{
			const FName ParameterName = Expression->GetParameterName();
			if (!ParameterName.IsNone())
			{
				ExpressionObject->SetStringField(TEXT("parameter_name"), ParameterName.ToString());
			}
		}
		if (const TSharedPtr<FJsonObject> NamedReroute = MakeNamedRerouteInfo(*Expression, NamedRerouteUsages))
		{
			ExpressionObject->SetObjectField(TEXT("named_reroute"), NamedReroute);
		}

		TArray<TSharedPtr<FJsonValue>> Connections;
		for (int32 InputIndex = 0; FExpressionInput* Input = Expression->GetInput(InputIndex); ++InputIndex)
		{
			if (!Input || !Input->Expression)
			{
				continue;
			}

			bool bUpstreamHandleIsStable = false;
			FName InputName = Expression->GetInputName(InputIndex);
			if (InputName.IsNone())
			{
				InputName = Input->InputName;
			}

			TSharedRef<FJsonObject> Connection = MakeShared<FJsonObject>();
			Connection->SetStringField(TEXT("input_name"), InputName.ToString());
			Connection->SetStringField(TEXT("upstream_node_handle"), MakeNodeHandle(*Input->Expression, DuplicateHandles, bUpstreamHandleIsStable));
			Connection->SetBoolField(TEXT("upstream_handle_is_stable"), bUpstreamHandleIsStable);
			Connection->SetNumberField(TEXT("output_index"), Input->OutputIndex);
			const FString OutputName = GetOutputName(*Input->Expression, Input->OutputIndex);
			if (!OutputName.IsEmpty())
			{
				Connection->SetStringField(TEXT("output_name"), OutputName);
			}
			Connections.Add(MakeShared<FJsonValueObject>(Connection));
		}
		ExpressionObject->SetArrayField(TEXT("input_connections"), Connections);
		ExpressionValues.Add(MakeShared<FJsonValueObject>(ExpressionObject));
		ReturnedSourceIndices.Add(ExpressionIndex);
		ReturnedHandles.Add(NodeHandle);
	}

	TArray<TSharedPtr<FJsonValue>> CommentValues;
	CommentValues.Reserve(ReturnedCommentCount);
	for (int32 CommentIndex = 0; CommentIndex < ReturnedCommentCount; ++CommentIndex)
	{
		UMaterialExpressionComment* Comment = Comments[CommentIndex];
		if (!Comment)
		{
			continue;
		}

		bool bHasStableHandle = false;
		TSharedRef<FJsonObject> CommentObject = MakeShared<FJsonObject>();
		const FString CommentHandle = MakeNodeHandle(*Comment, DuplicateHandles, bHasStableHandle);
		CommentObject->SetStringField(TEXT("comment_handle"), CommentHandle);
		CommentObject->SetBoolField(TEXT("handle_is_stable"), bHasStableHandle);
		CommentObject->SetStringField(TEXT("object_path"), Comment->GetPathName());
		if (const TArray<UMaterialExpression*>* Members = HandleMembers.Find(CommentHandle); Members && Members->Num() > 1)
		{
			CommentObject->SetBoolField(TEXT("handle_ambiguous"), true);
		}
		CommentObject->SetStringField(TEXT("text"), Comment->Text);
		CommentObject->SetNumberField(TEXT("editor_x"), Comment->MaterialExpressionEditorX);
		CommentObject->SetNumberField(TEXT("editor_y"), Comment->MaterialExpressionEditorY);
		CommentObject->SetNumberField(TEXT("size_x"), Comment->SizeX);
		CommentObject->SetNumberField(TEXT("size_y"), Comment->SizeY);
		CommentObject->SetNumberField(TEXT("font_size"), Comment->FontSize);
		CommentObject->SetBoolField(
			TEXT("show_bubble_when_zoomed"), Comment->bCommentBubbleVisible_InDetailsPanel != 0);
		CommentObject->SetBoolField(TEXT("color_bubble"), Comment->bColorCommentBubble != 0);
		CommentObject->SetBoolField(TEXT("group_mode"), Comment->bGroupMode);

		TSharedRef<FJsonObject> ColorObject = MakeShared<FJsonObject>();
		ColorObject->SetNumberField(TEXT("r"), Comment->CommentColor.R);
		ColorObject->SetNumberField(TEXT("g"), Comment->CommentColor.G);
		ColorObject->SetNumberField(TEXT("b"), Comment->CommentColor.B);
		ColorObject->SetNumberField(TEXT("a"), Comment->CommentColor.A);
		CommentObject->SetObjectField(TEXT("color"), ColorObject);
		CommentValues.Add(MakeShared<FJsonValueObject>(CommentObject));
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), Asset->GetPathName());
	OutResult->SetStringField(TEXT("asset_name"), Asset->GetName());
	OutResult->SetStringField(TEXT("asset_class"), Asset->GetClass()->GetName());
	OutResult->SetStringField(TEXT("graph_source"), TEXT("asset_object; unapplied editor preview changes are not included"));
	if (Function)
	{
		OutResult->SetStringField(TEXT("graph_owner_path"), Function->GetPathName());
		OutResult->SetBoolField(TEXT("instance_overrides_applied_to_graph"), false);
		OutResult->SetStringField(TEXT("function_note"), TEXT("Read-only base function graph. Instance overrides are separate asset properties, not baked into node defaults. FunctionInput/FunctionOutput expressions describe the graph interface."));
	}
	if (Material)
	{
	OutResult->SetStringField(TEXT("blend_mode"), GetBlendModeName(Material->GetBlendMode()));
	OutResult->SetStringField(TEXT("shading_models"), GetShadingModelFieldString(Material->GetShadingModels()));
	OutResult->SetBoolField(TEXT("two_sided"), Material->TwoSided != 0);
	OutResult->SetBoolField(TEXT("used_with_niagara_sprites"), Material->GetUsageByFlag(MATUSAGE_NiagaraSprites));
	OutResult->SetBoolField(TEXT("used_with_niagara_ribbons"), Material->GetUsageByFlag(MATUSAGE_NiagaraRibbons));
	OutResult->SetBoolField(
		TEXT("used_with_niagara_mesh_particles"), Material->GetUsageByFlag(MATUSAGE_NiagaraMeshParticles));
	}
	OutResult->SetNumberField(TEXT("expression_count"), Expressions.Num());
	OutResult->SetNumberField(TEXT("returned_expression_count"), ExpressionValues.Num());
	OutResult->SetNumberField(TEXT("comment_count"), Comments.Num());
	OutResult->SetNumberField(TEXT("returned_comment_count"), CommentValues.Num());
	OutResult->SetNumberField(TEXT("max_nodes"), EffectiveMaxNodes);
	OutResult->SetNumberField(TEXT("hard_max_nodes"), HardMaxNodes);
	if (bHandleMode)
	{
		OutResult->SetStringField(TEXT("selection"), TEXT("node_handles"));
		TArray<TSharedPtr<FJsonValue>> MissingHandles;
		for (const FString& Handle : Options.NodeHandles)
		{
			if (!FoundHandles.Contains(Handle) && !bSelectionLimited)
			{
				MissingHandles.Add(MakeShared<FJsonValueString>(Handle));
			}
		}
		OutResult->SetArrayField(TEXT("missing_node_handles"), MissingHandles);
	}
	else
	{
		OutResult->SetStringField(TEXT("selection"), TEXT("window"));
		OutResult->SetNumberField(TEXT("offset"), WindowStart);
	}
	OutResult->SetBoolField(TEXT("comments_included"), bFirstPage);
	OutResult->SetBoolField(TEXT("comments_truncated"), bFirstPage && Comments.Num() > ReturnedCommentCount);
	// Whole-material ambiguity summary, independent of node truncation, so a caller sees
	// the collision even when the colliding nodes fall outside the returned window.
	// Graph-wide Named Reroute index, independent of paging, so a caller can see every named value
	// (and which usages read it) before deciding where to place or reuse one.
	{
		TArray<TSharedPtr<FJsonValue>> Declarations;
		TArray<TSharedPtr<FJsonValue>> InvalidUsages;
		for (UMaterialExpression* Expression : Expressions)
		{
			if (Expression && Expression->IsA<UMaterialExpressionNamedRerouteDeclaration>())
			{
				TSharedPtr<FJsonObject> Entry = MakeNamedRerouteInfo(*Expression, NamedRerouteUsages);
				Entry->RemoveField(TEXT("role"));
				bool bHandleIsStable = false;
				Entry->SetStringField(TEXT("node_handle"), MakeNodeHandle(*Expression, DuplicateHandles, bHandleIsStable));
				// Declarations copy-pasted in the editor can share a GUID; such a handle cannot be
				// used as declaration_ref. Reuse the value with declaration_name instead.
				Entry->SetBoolField(TEXT("handle_is_stable"), bHandleIsStable);
				Declarations.Add(MakeShared<FJsonValueObject>(Entry));
			}
			else if (const UMaterialExpressionNamedRerouteUsage* Usage = Cast<UMaterialExpressionNamedRerouteUsage>(Expression))
			{
				if (!IsValid(Usage->Declaration))
				{
					InvalidUsages.Add(MakeShared<FJsonValueString>(MakeHandleString(*Expression)));
				}
			}
		}
		OutResult->SetArrayField(TEXT("named_reroutes"), Declarations);
		if (!InvalidUsages.IsEmpty())
		{
			OutResult->SetArrayField(TEXT("invalid_named_reroute_usage_handles"), InvalidUsages);
		}
	}
	OutResult->SetNumberField(TEXT("ambiguous_handle_count"), DuplicateHandles.Num());
	if (DuplicateHandles.Num() > 0)
	{
		TArray<TSharedPtr<FJsonValue>> AmbiguousSummary;
		for (const FString& Handle : DuplicateHandles)
		{
			const TArray<UMaterialExpression*>* Members = HandleMembers.Find(Handle);
			TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
			Entry->SetStringField(TEXT("handle"), Handle);
			Entry->SetNumberField(TEXT("duplicate_count"), Members ? Members->Num() : 0);
			TArray<TSharedPtr<FJsonValue>> Paths;
			if (Members)
			{
				for (UMaterialExpression* Member : *Members)
				{
					if (Member) Paths.Add(MakeShared<FJsonValueString>(Member->GetPathName()));
				}
			}
			Entry->SetArrayField(TEXT("object_paths"), Paths);
			AmbiguousSummary.Add(MakeShared<FJsonValueObject>(Entry));
		}
		OutResult->SetArrayField(TEXT("ambiguous_handles"), AmbiguousSummary);
		OutResult->SetStringField(TEXT("ambiguous_handles_note"),
			TEXT("One or more MaterialExpressionGuid values are shared by multiple nodes. Those handles are marked handle_is_stable=false and are refused as mutation targets. object_path is provided only to identify the colliding nodes; it is not an accepted mutation target. To edit such a node, make its GUID unique in the Unreal material editor first; a newly created node in the same edit session can be targeted by its alias."));
	}
	OutResult->SetArrayField(TEXT("expressions"), ExpressionValues);
	OutResult->SetArrayField(TEXT("comments"), CommentValues);
	if (bFirstPage)
	{
		OutResult->SetObjectField(
			TEXT("material_recipe_properties"),
			VFXForgeReflectionSnapshot::SnapshotObject(*Asset, RecipeOptions, RecipeStats));
	}
	OutResult->SetObjectField(TEXT("recipe_snapshot_stats"), RecipeStats.ToJson());

	TArray<TSharedPtr<FJsonValue>> MaterialOutputConnections;
	for (const TPair<FString, EMaterialProperty>& Pair :
		FVFXForgeMaterialOperationModel::GetAllowedMaterialOutputTable())
	{
		if (!Material) break;
		const FExpressionInput* Input = Material->GetExpressionInputForProperty(Pair.Value);
		if (!Input || !Input->Expression)
		{
			continue;
		}
		bool bUpstreamHandleIsStable = false;
		TSharedRef<FJsonObject> Connection = MakeShared<FJsonObject>();
		Connection->SetStringField(TEXT("material_input"), Pair.Key);
		Connection->SetStringField(TEXT("upstream_node_handle"), MakeNodeHandle(*Input->Expression, DuplicateHandles, bUpstreamHandleIsStable));
		Connection->SetBoolField(TEXT("upstream_handle_is_stable"), bUpstreamHandleIsStable);
		Connection->SetNumberField(TEXT("output_index"), Input->OutputIndex);
		const FString OutputName = GetOutputName(*Input->Expression, Input->OutputIndex);
		if (!OutputName.IsEmpty())
		{
			Connection->SetStringField(TEXT("output_name"), OutputName);
		}
		if (OutputUsesInlineConstant(*Material, Pair.Value))
		{
			// The compiler uses the pin's typed-in constant and ignores this wire.
			Connection->SetBoolField(TEXT("ignored_inline_constant_set"), true);
		}
		MaterialOutputConnections.Add(MakeShared<FJsonValueObject>(Connection));
	}
	OutResult->SetArrayField(TEXT("material_output_connections"), MaterialOutputConnections);
	// Node count alone does not bound reflection snapshots (one node may contain
	// a large curve/array). Keep the tool response usable by a language-model client.
	auto SerializedLength = [&OutResult]()
	{
		FString Json;
		FJsonSerializer::Serialize(OutResult.ToSharedRef(), TJsonWriterFactory<>::Create(&Json));
		return Json.Len();
	};
	constexpr int32 OutputCharBudget = 48000;
	bool bRecipePropertiesOmitted = false;
	auto PopExpression = [&]()
	{
		ExpressionValues.Pop();
		ReturnedSourceIndices.Pop();
		ReturnedHandles.Pop();
		OutResult->SetArrayField(TEXT("expressions"), ExpressionValues);
		OutResult->SetNumberField(TEXT("returned_expression_count"), ExpressionValues.Num());
	};
	if (SerializedLength() > OutputCharBudget)
	{
		OutResult->SetBoolField(TEXT("size_limited"), true);
		if (OutResult->HasField(TEXT("material_recipe_properties")))
		{
			OutResult->RemoveField(TEXT("material_recipe_properties"));
			OutResult->SetBoolField(TEXT("material_recipe_properties_omitted"), true);
		}
		// Prefer fewer nodes with complete inline values over more nodes without them:
		// a node without its constants cannot be reasoned about, and the rest is one
		// next_offset call away.
		while (SerializedLength() > OutputCharBudget && ExpressionValues.Num() > 1)
		{
			PopExpression();
		}
		if (SerializedLength() > OutputCharBudget)
		{
			bRecipePropertiesOmitted = true;
			for (const TSharedPtr<FJsonValue>& Value : ExpressionValues)
			{
				Value->AsObject()->RemoveField(TEXT("recipe_properties"));
			}
		}
		while (SerializedLength() > OutputCharBudget && !ExpressionValues.IsEmpty())
		{
			PopExpression();
		}
		while (SerializedLength() > OutputCharBudget && !CommentValues.IsEmpty())
		{
			CommentValues.Pop();
			OutResult->SetArrayField(TEXT("comments"), CommentValues);
			OutResult->SetNumberField(TEXT("returned_comment_count"), CommentValues.Num());
			OutResult->SetBoolField(TEXT("comments_truncated"), true);
		}
	}
	OutResult->SetBoolField(TEXT("recipe_properties_omitted"), bRecipePropertiesOmitted);

	bool bTruncated = false;
	if (bHandleMode)
	{
		TArray<TSharedPtr<FJsonValue>> Unreturned;
		const TSet<FString> Returned(ReturnedHandles);
		for (const FString& Handle : Options.NodeHandles)
		{
			if (!Returned.Contains(Handle) && (FoundHandles.Contains(Handle) || bSelectionLimited))
			{
				Unreturned.Add(MakeShared<FJsonValueString>(Handle));
			}
		}
		bTruncated = !Unreturned.IsEmpty();
		if (bTruncated)
		{
			OutResult->SetArrayField(TEXT("unreturned_node_handles"), Unreturned);
		}
	}
	else
	{
		int32 NextOffset = ReturnedSourceIndices.IsEmpty() ? WindowStart : ReturnedSourceIndices.Last() + 1;
		if (ReturnedSourceIndices.IsEmpty() && WindowStart < Expressions.Num())
		{
			// A single expression exceeded the budget on its own. Step past it so
			// paging always makes progress, and say which one was skipped.
			OutResult->SetNumberField(TEXT("skipped_oversized_expression_index"), WindowStart);
			NextOffset = WindowStart + 1;
		}
		bTruncated = NextOffset < Expressions.Num();
		if (bTruncated)
		{
			OutResult->SetNumberField(TEXT("next_offset"), NextOffset);
		}
	}
	OutResult->SetBoolField(TEXT("truncated"), bTruncated);
	if (bTruncated || OutResult->HasField(TEXT("size_limited")))
	{
		OutResult->SetStringField(TEXT("continuation_hint"), Function
			? TEXT("Partial function inspection, not a complete export. Call again with next_offset (or unreturned_node_handles as node_handles) to read the remaining expressions with their inline values; Material mutation tools do not accept function assets.")
			: TEXT("Partial inspection, not a complete export. Call again with offset=next_offset (or node_handles=unreturned_node_handles) to read the remaining expressions with their inline values. For structure, use inspect_material_region or trace_material_flow, then pass their node handles here as node_handles."));
	}
	return true;
}

namespace
{
template <typename TEnum>
FString EnumName(const TEnum Value)
{
	const UEnum* Enum = StaticEnum<TEnum>();
	return Enum ? Enum->GetNameStringByValue(static_cast<int64>(Value)) : FString::FromInt(static_cast<int32>(Value));
}
}

bool FVFXForgeMaterialInspection::GetShaderStats(const FString& AssetPath, TSharedPtr<FJsonObject>& OutResult)
{
	return ReadShaderStats(AssetPath, OutResult, false);
}

bool FVFXForgeMaterialInspection::GetCachedShaderStats(const FString& AssetPath, TSharedPtr<FJsonObject>& OutResult)
{
	return ReadShaderStats(AssetPath, OutResult, true);
}

bool FVFXForgeMaterialInspection::ReadShaderStats(const FString& AssetPath, TSharedPtr<FJsonObject>& OutResult, const bool bCachedOnly)
{
	if (!IsInGameThread())
	{
		OutResult = MakeInspectionError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Shader statistics must be read on the Unreal game thread."));
		return false;
	}
	UMaterialInterface* Interface = AssetPath.IsEmpty() ? nullptr : (bCachedOnly
		? FindObject<UMaterialInterface>(nullptr, *AssetPath)
		: Cast<UMaterialInterface>(StaticLoadObject(UObject::StaticClass(), nullptr, *AssetPath)));
	if (!Interface)
	{
		OutResult = MakeInspectionError(bCachedOnly ? TEXT("MATERIAL_NOT_LOADED") : TEXT("MATERIAL_NOT_FOUND"),
			FString::Printf(TEXT("No %s Material or Material Instance at %s."), bCachedOnly ? TEXT("already loaded") : TEXT("loadable"), *AssetPath));
		return false;
	}
	if (bCachedOnly)
	{
		const FMaterialResource* Resource = Interface->GetMaterialResource(GMaxRHIShaderPlatform);
		if (!Resource || !Resource->GetGameThreadShaderMap() || !Resource->IsGameThreadShaderMapComplete()
			|| !Resource->IsCompilationFinished())
		{
			OutResult = MakeInspectionError(TEXT("SHADER_STATS_NOT_READY"), TEXT("The current editor shader resource is absent, incomplete or still compiling. No compilation was requested."));
			OutResult->SetStringField(TEXT("asset_path"), Interface->GetPathName());
			return false;
		}
	}

	const FMaterialStatistics Stats = UMaterialEditingLibrary::GetStatistics(Interface);
	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), Interface->GetPathName());
	OutResult->SetStringField(TEXT("asset_class"), Interface->GetClass()->GetName());
	OutResult->SetBoolField(TEXT("cached_only"), bCachedOnly);
	OutResult->SetStringField(TEXT("shader_platform"), FDataDrivenShaderPlatformInfo::GetName(GMaxRHIShaderPlatform).ToString());
	OutResult->SetStringField(TEXT("measurement"), TEXT("representative shader instruction counts from the compiled shader map, as in the Material Editor Stats panel; not a GPU timing"));
	OutResult->SetNumberField(TEXT("pixel_shader_instructions"), Stats.NumPixelShaderInstructions);
	OutResult->SetNumberField(TEXT("vertex_shader_instructions"), Stats.NumVertexShaderInstructions);
	if (bCachedOnly)
	{
		// GetStatistics initializes missing representative counts to zero. Its JSON has
		// no presence flag, so zero cannot certify an actual zero-instruction shader.
		if (Stats.NumPixelShaderInstructions <= 0) OutResult->SetField(TEXT("pixel_shader_instructions"), MakeShared<FJsonValueNull>());
		if (Stats.NumVertexShaderInstructions <= 0) OutResult->SetField(TEXT("vertex_shader_instructions"), MakeShared<FJsonValueNull>());
		OutResult->SetStringField(TEXT("instruction_availability_policy"), TEXT("Non-positive native representative counts are unavailable, not proven zero instructions."));
	}
	OutResult->SetNumberField(TEXT("samplers"), Stats.NumSamplers);
	OutResult->SetNumberField(TEXT("pixel_texture_samples"), Stats.NumPixelTextureSamples);
	OutResult->SetNumberField(TEXT("vertex_texture_samples"), Stats.NumVertexTextureSamples);
	OutResult->SetNumberField(TEXT("virtual_texture_samples"), Stats.NumVirtualTextureSamples);
	OutResult->SetNumberField(TEXT("uv_scalars"), Stats.NumUVScalars);
	OutResult->SetNumberField(TEXT("interpolator_scalars"), Stats.NumInterpolatorScalars);

	if (const UMaterial* Base = Interface->GetMaterial())
	{
		OutResult->SetStringField(TEXT("blend_mode"), GetBlendModeName(Interface->GetBlendMode()));
		OutResult->SetStringField(TEXT("shading_models"), GetShadingModelFieldString(Interface->GetShadingModels()));
		OutResult->SetBoolField(TEXT("two_sided"), Interface->IsTwoSided());
		OutResult->SetStringField(TEXT("base_material_path"), Base->GetPathName());
	}

	TArray<TSharedPtr<FJsonValue>> CompileErrors;
	if (FMaterialResource* Resource = Interface->GetMaterialResource(GMaxRHIShaderPlatform))
	{
		for (const FString& Error : Resource->GetCompileErrors())
		{
			CompileErrors.Add(MakeShared<FJsonValueString>(Error));
		}
	}
	OutResult->SetArrayField(TEXT("compile_errors"), CompileErrors);

	TArray<UTexture*> Textures;
	Interface->GetUsedTextures(Textures);
	TArray<TSharedPtr<FJsonValue>> TextureValues;
	int64 TotalBytes = 0;
	for (UTexture* Texture : Textures)
	{
		if (!Texture)
		{
			continue;
		}
		TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("texture_path"), Texture->GetPathName());
		Entry->SetStringField(TEXT("class"), Texture->GetClass()->GetName());
		Entry->SetNumberField(TEXT("width"), FMath::RoundToInt(Texture->GetSurfaceWidth()));
		Entry->SetNumberField(TEXT("height"), FMath::RoundToInt(Texture->GetSurfaceHeight()));
		Entry->SetStringField(TEXT("compression_settings"), EnumName(Texture->CompressionSettings.GetValue()));
		Entry->SetStringField(TEXT("filter"), EnumName(Texture->Filter.GetValue()));
		Entry->SetBoolField(TEXT("srgb"), Texture->SRGB != 0);
		Entry->SetStringField(TEXT("lod_group"), EnumName(Texture->LODGroup.GetValue()));
#if WITH_EDITORONLY_DATA
		Entry->SetStringField(TEXT("mip_gen_settings"), EnumName(Texture->MipGenSettings.GetValue()));
#endif
		if (const UTexture2D* Texture2D = Cast<UTexture2D>(Texture))
		{
			Entry->SetStringField(TEXT("address_x"), EnumName(Texture2D->AddressX.GetValue()));
			Entry->SetStringField(TEXT("address_y"), EnumName(Texture2D->AddressY.GetValue()));
		}
		const int64 Bytes = Texture->CalcTextureMemorySizeEnum(TMC_ResidentMips);
		TotalBytes += Bytes;
		Entry->SetNumberField(TEXT("resident_memory_bytes"), static_cast<double>(Bytes));
		TextureValues.Add(MakeShared<FJsonValueObject>(Entry));
	}
	OutResult->SetArrayField(TEXT("textures"), TextureValues);
	OutResult->SetNumberField(TEXT("texture_memory_bytes"), static_cast<double>(TotalBytes));
	return true;
}

FString FVFXForgeMaterialInspection::BuildGraphFingerprint(UMaterial& Material)
{
	if (!IsInGameThread())
	{
		return FString();
	}

	TArray<FString> NodeRecords;
	for (UMaterialExpression* Expression : Material.GetExpressionCollection().Expressions)
	{
		if (!Expression)
		{
			continue;
		}
		FString Record = Expression->MaterialExpressionGuid.ToString();
		Record += TEXT("|") + Expression->GetClass()->GetPathName();
		Record += FString::Printf(TEXT("|%d|%d"), Expression->MaterialExpressionEditorX, Expression->MaterialExpressionEditorY);
		for (int32 InputIndex = 0; const FExpressionInput* Input = Expression->GetInput(InputIndex); ++InputIndex)
		{
			if (Input)
			{
				AppendInputFingerprint(Record, *Input);
			}
		}
		// Renaming a declaration or rebinding a usage changes the graph without touching any wire.
		if (const UMaterialExpressionNamedRerouteDeclaration* Declaration = Cast<UMaterialExpressionNamedRerouteDeclaration>(Expression))
		{
			Record += TEXT("|NR=") + Declaration->Name.ToString();
		}
		else if (const UMaterialExpressionNamedRerouteUsage* Usage = Cast<UMaterialExpressionNamedRerouteUsage>(Expression))
		{
			Record += TEXT("|NRU=") + (IsValid(Usage->Declaration) ? Usage->Declaration->MaterialExpressionGuid.ToString() : FString());
		}
		NodeRecords.Add(MoveTemp(Record));
	}
	NodeRecords.Sort();
	FString Fingerprint = FString::Join(NodeRecords, TEXT(";"));
	// Widening the output table changes the fingerprint value for a given graph, which is fine: a
	// fingerprint is only ever compared against one captured earlier in the same editor process by the
	// same build. It is never persisted, so there is no cross-version comparison to break.
	for (const TPair<FString, EMaterialProperty>& Pair :
		FVFXForgeMaterialOperationModel::GetAllowedMaterialOutputTable())
	{
		Fingerprint += TEXT("|") + Pair.Key;
		if (const FExpressionInput* Input = Material.GetExpressionInputForProperty(Pair.Value))
		{
			AppendInputFingerprint(Fingerprint, *Input);
		}
	}
	return FString::Printf(TEXT("%08X"), FCrc::StrCrc32(*Fingerprint));
}

TSet<FString> FVFXForgeMaterialInspection::CollectDuplicateHandles(UMaterial& Material)
{
	TMap<FString, TArray<UMaterialExpression*>> Members;
	CollectHandleMembers(Material.GetExpressionCollection(), Members);
	TSet<FString> Duplicates;
	for (const TPair<FString, TArray<UMaterialExpression*>>& Pair : Members)
	{
		if (Pair.Value.Num() > 1)
		{
			Duplicates.Add(Pair.Key);
		}
	}
	return Duplicates;
}
