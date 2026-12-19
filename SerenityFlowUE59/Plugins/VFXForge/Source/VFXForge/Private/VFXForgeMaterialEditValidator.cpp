#include "VFXForgeMaterialEditValidator.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/Texture.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpression.h"
#include "Materials/MaterialExpressionComment.h"
#include "Materials/MaterialExpressionMaterialFunctionCall.h"
#include "Materials/MaterialFunctionInterface.h"
#include "Materials/MaterialExpressionNamedReroute.h"
#include "VFXForgeMaterialEditSessionStore.h"
#include "VFXForgeMaterialInspection.h"
#include "VFXForgeMaterialOperationModel.h"
#include "UObject/UnrealType.h"

namespace
{
struct FVFXForgeEditValidationContext
{
	UMaterial* Material = nullptr;
	FString EditSessionId;
	TMap<FString, FString> AliasTypes;
	TMap<FString, UMaterialExpression*> ExistingExpressions;
	TSet<FString> ConnectedTargetInputs;
	TSet<FString> ConnectedMaterialInputs;
	// Named Reroute declarations by name (FName, so case-insensitive like the engine), mapped to the
	// ref that reaches them: a material-expression handle for existing ones, alias:<name> for staged.
	TMap<FName, FString> DeclarationRefsByName;
	// Staged usage alias ref -> the declaration ref it reads, for the implicit cycle edge.
	TMap<FString, FString> StagedUsageDeclarationRefs;
	TMap<FString, UMaterialExpressionComment*> ExistingComments;
	// Edits to the existing graph, keyed like ConnectedTargetInputs ("<ref>|<input>").
	TSet<FString> DeletedRefs;
	TSet<FString> DisconnectedInputs;
	TSet<FString> DisconnectedMaterialInputs;
	// Pins of staged Material Function calls: alias -> (input names, output count).
	TMap<FString, TPair<TSet<FString>, int32>> AliasFunctionPins;
	TArray<TSharedPtr<FJsonValue>> Errors;
	TArray<TSharedPtr<FJsonValue>> Warnings;
};

FString MakeExistingHandle(const UMaterialExpression& Expression)
{
	return FString::Printf(TEXT("material-expression:%s"), *Expression.MaterialExpressionGuid.ToString());
}

void AddIssue(TArray<TSharedPtr<FJsonValue>>& Issues, const int32 OperationIndex, const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Issue = MakeShared<FJsonObject>();
	Issue->SetNumberField(TEXT("operation_index"), OperationIndex);
	Issue->SetStringField(TEXT("code"), Code);
	Issue->SetStringField(TEXT("message"), Message);
	Issues.Add(MakeShared<FJsonValueObject>(Issue));
}

bool ResolveRef(const FString& Reference, const FVFXForgeEditValidationContext& Context, FString& OutType)
{
	static const FString AliasPrefix(TEXT("alias:"));
	static const FString GuidPrefix(TEXT("material-expression:"));
	if (Reference.StartsWith(AliasPrefix, ESearchCase::CaseSensitive))
	{
		const FString Alias = Reference.Mid(AliasPrefix.Len());
		const FString* ExpressionType = Context.AliasTypes.Find(Alias);
		if (!ExpressionType)
		{
			return false;
		}
		OutType = *ExpressionType;
		return true;
	}
	if (Reference.StartsWith(GuidPrefix, ESearchCase::CaseSensitive))
	{
		const FString Handle = Reference;
		UMaterialExpression* const* Expression = Context.ExistingExpressions.Find(Handle);
		if (!Expression)
		{
			return false;
		}
		OutType = (*Expression)->GetClass()->GetName();
		return true;
	}
	return false;
}

const TMap<FString, TSet<FString>>& GetAliasInputNames()
{
	static const TMap<FString, TSet<FString>> AliasInputNames = {
		{ TEXT("Sine"), { TEXT("Input") } },
		{ TEXT("Multiply"), { TEXT("A"), TEXT("B") } },
		{ TEXT("Add"), { TEXT("A"), TEXT("B") } },
		{ TEXT("Subtract"), { TEXT("A"), TEXT("B") } },
		{ TEXT("Divide"), { TEXT("A"), TEXT("B") } },
		{ TEXT("Abs"), { TEXT("Input") } },
		{ TEXT("Length"), { TEXT("Input") } },
		{ TEXT("Frac"), { TEXT("Input") } },
		{ TEXT("Rotator"), { TEXT("Coordinate"), TEXT("Time") } },
		{ TEXT("BumpOffset"), { TEXT("Coordinate"), TEXT("Height"), TEXT("HeightRatioInput") } },
		{ TEXT("Normalize"), { TEXT("VectorInput") } },
		{ TEXT("SceneTexture"), { TEXT("Coordinates") } },
		{ TEXT("SphereMask"), { TEXT("A"), TEXT("B"), TEXT("Radius"), TEXT("Hardness") } },
		{ TEXT("Fresnel"), { TEXT("ExponentIn"), TEXT("BaseReflectFractionIn"), TEXT("Normal") } },
		{ TEXT("Panner"), { TEXT("Coordinate"), TEXT("Time"), TEXT("Speed") } },
		{ TEXT("Noise"), { TEXT("Position"), TEXT("FilterWidth") } },
		// Coordinates only. TextureSample's other pins (TextureObject, MipValue, CoordinatesDX/DY,
		// AutomaticViewMipBiasValue) are either material-function-only or require a non-default
		// MipValueMode this toolset does not stage, so connecting them would compile to nothing useful.
		{ TEXT("TextureSample"), { TEXT("Coordinates") } },
		{ TEXT("Lerp"), { TEXT("A"), TEXT("B"), TEXT("Alpha") } },
		{ TEXT("Clamp"), { TEXT("Input"), TEXT("Min"), TEXT("Max") } },
		{ TEXT("Power"), { TEXT("Base"), TEXT("Exponent") } },
		{ TEXT("OneMinus"), { TEXT("Input") } },
		{ TEXT("ComponentMask"), { TEXT("Input") } },
		{ TEXT("AppendVector"), { TEXT("A"), TEXT("B") } },
		// DepthFade exposes its C++ InOpacity member as the editor pin name "Opacity".
		{ TEXT("DepthFade"), { TEXT("Opacity"), TEXT("FadeDistance") } },
		// A declaration has one unnamed pin in the editor; "Input" is its member name. Usages have none.
		{ TEXT("NamedRerouteDeclaration"), { TEXT("Input") } },
		{ TEXT("Reroute"), { TEXT("Input") } },
		{ TEXT("Floor"), { TEXT("Input") } },
		{ TEXT("Ceil"), { TEXT("Input") } },
		{ TEXT("Round"), { TEXT("Input") } },
		{ TEXT("Saturate"), { TEXT("Input") } },
		{ TEXT("Cosine"), { TEXT("Input") } },
		{ TEXT("Step"), { TEXT("Y"), TEXT("X") } },
		{ TEXT("SmoothStep"), { TEXT("Min"), TEXT("Max"), TEXT("Value") } },
		{ TEXT("Min"), { TEXT("A"), TEXT("B") } },
		{ TEXT("Max"), { TEXT("A"), TEXT("B") } },
		{ TEXT("Dot"), { TEXT("A"), TEXT("B") } },
		{ TEXT("VectorNoise"), { TEXT("Position") } },
		{ TEXT("Fmod"), { TEXT("A"), TEXT("B") } },
		{ TEXT("Modulo"), { TEXT("A"), TEXT("B") } },
		{ TEXT("Sign"), { TEXT("Input") } },
		{ TEXT("Truncate"), { TEXT("Input") } },
	};
	return AliasInputNames;
}

bool SupportsInputName(const FString& ExpressionType, const FString& InputName)
{
	const TSet<FString>* InputNames = GetAliasInputNames().Find(ExpressionType);
	return InputNames && InputNames->Contains(InputName);
}


// Editor pin captions can differ from the member name (VectorNoise shows "Position (Absolute)",
// function calls append the type). The C++ member name of an FExpressionInput is stable, so it is
// accepted as well.
FExpressionInput* FindInputByMemberName(UMaterialExpression& Expression, const FString& InputName)
{
	FProperty* Property = Expression.GetClass()->FindPropertyByName(FName(*InputName));
	const FStructProperty* StructProperty = CastField<FStructProperty>(Property);
	if (StructProperty && StructProperty->Struct && StructProperty->Struct->GetFName() == FName(TEXT("ExpressionInput")))
	{
		return StructProperty->ContainerPtrToValuePtr<FExpressionInput>(&Expression);
	}
	return nullptr;
}

bool ExistingExpressionSupportsInputName(UMaterialExpression& Expression, const FString& InputName)
{
	if (FindInputByMemberName(Expression, InputName))
	{
		return true;
	}
	if (Expression.IsA<UMaterialExpressionNamedRerouteDeclaration>())
	{
		return InputName == TEXT("Input");
	}
	if (const UMaterialExpressionMaterialFunctionCall* Call = Cast<UMaterialExpressionMaterialFunctionCall>(&Expression))
	{
		for (const FFunctionExpressionInput& FunctionInput : Call->FunctionInputs)
		{
			if (FunctionInput.Input.InputName.ToString() == InputName)
			{
				return true;
			}
		}
	}
	for (int32 InputIndex = 0; FExpressionInput* Input = Expression.GetInput(InputIndex); ++InputIndex)
	{
		FName CandidateName = Expression.GetInputName(InputIndex);
		if (CandidateName.IsNone() && Input)
		{
			CandidateName = Input->InputName;
		}
		if (CandidateName.ToString() == InputName)
		{
			return true;
		}
	}
	return false;
}

bool IsExistingRef(const FString& Reference)
{
	return Reference.StartsWith(TEXT("material-expression:"), ESearchCase::CaseSensitive);
}

bool IsOutputIndexValid(const FString& Reference, const int32 OutputIndex, const FVFXForgeEditValidationContext& Context)
{
	if (OutputIndex < 0)
	{
		return false;
	}
	if (!IsExistingRef(Reference))
	{
		FString ExpressionType;
		if (!ResolveRef(Reference, Context, ExpressionType))
		{
			return false;
		}
		if (const TPair<TSet<FString>, int32>* Pins = Context.AliasFunctionPins.Find(Reference.Mid(6)))
		{
			return OutputIndex < Pins->Value;
		}
		return OutputIndex < FVFXForgeMaterialOperationModel::GetSemanticOutputCount(ExpressionType);
	}
	UMaterialExpression* const* Expression = Context.ExistingExpressions.Find(Reference);
	return Expression && (*Expression)->GetOutputs().IsValidIndex(OutputIndex);
}


void AddPinIssue(FVFXForgeEditValidationContext& Context, int32 OperationIndex,
    const FString& Code, const FString& Reference, const FString& Requested)
{
    const bool bOutput = Code == TEXT("INVALID_OUTPUT_INDEX");
    const bool bMaterialOutput = Code == TEXT("INVALID_MATERIAL_INPUT");
    const FString Message = bOutput
        ? TEXT("The output index is invalid. Inspect the exact node before selecting an output.")
        : bMaterialOutput
        ? TEXT("The Material input name is unsupported. Select a registered input name.")
        : TEXT("The input pin name is invalid. Inspect the exact node and edit session before selecting a pin.");
    AddIssue(Context.Errors, OperationIndex, Code, Message);
    const TSharedPtr<FJsonObject> Issue = Context.Errors.Last()->AsObject();
    TSharedRef<FJsonObject> ObjectContext = MakeShared<FJsonObject>();
    ObjectContext->SetStringField(TEXT("asset_path"), Context.Material->GetPathName());
    ObjectContext->SetStringField(TEXT("edit_session_id"), Context.EditSessionId);
    ObjectContext->SetStringField(TEXT("reference"), Reference);
    ObjectContext->SetStringField(TEXT("requested_pin"), Requested);
    ObjectContext->SetStringField(TEXT("direction"), bOutput ? TEXT("output") : TEXT("input"));
    Issue->SetObjectField(TEXT("object_context"), ObjectContext);
    const bool bExisting = IsExistingRef(Reference);
    Issue->SetStringField(TEXT("suggested_next_tool"), bExisting ? TEXT("inspect_material") : TEXT("get_material_edit"));
    TArray<TSharedPtr<FJsonValue>> Candidates;
    TSet<FString> InputNames;
    UMaterialExpression* const* Existing = Context.ExistingExpressions.Find(Reference);
    const bool bDeleted = Context.DeletedRefs.Contains(Reference);
    if (bMaterialOutput)
    {
        for (const FString& Name : FVFXForgeMaterialOperationModel::GetAllowedMaterialInputs()) InputNames.Add(Name);
        ObjectContext->SetStringField(TEXT("candidate_source"), TEXT("registered_material_output_allowlist"));
    }
    else if (bOutput && !bDeleted)
    {
        int32 Count = 0;
        if (Existing)
        {
            Count = (*Existing)->GetOutputs().Num();
            ObjectContext->SetStringField(TEXT("candidate_source"), TEXT("native_expression_outputs"));
        }
        else
        {
            FString Type;
            if (ResolveRef(Reference, Context, Type))
            {
                const auto* FunctionPins = Context.AliasFunctionPins.Find(Reference.Mid(6));
                Count = FunctionPins ? FunctionPins->Value : FVFXForgeMaterialOperationModel::GetSemanticOutputCount(Type);
                ObjectContext->SetStringField(TEXT("candidate_source"), FunctionPins ? TEXT("verified_function_declaration") : TEXT("registered_staged_expression_schema"));
            }
        }
        for (int32 Index = 0; Index < FMath::Min(10, Count); ++Index)
        {
            auto Candidate = MakeShared<FJsonObject>();
            Candidate->SetStringField(TEXT("reference"), Reference);
            Candidate->SetNumberField(TEXT("output_index"), Index);
            Candidates.Add(MakeShared<FJsonValueObject>(Candidate));
        }
    }
    else if (!bDeleted && Existing)
    {
        UMaterialExpression& Expression = **Existing;
        for (TFieldIterator<FStructProperty> Property(Expression.GetClass()); Property; ++Property)
        {
            if (Property->Struct && Property->Struct->GetFName() == FName(TEXT("ExpressionInput")))
                InputNames.Add(Property->GetName());
        }
        if (Expression.IsA<UMaterialExpressionNamedRerouteDeclaration>()) InputNames.Add(TEXT("Input"));
        if (const auto* Call = Cast<UMaterialExpressionMaterialFunctionCall>(&Expression))
            for (const auto& Input : Call->FunctionInputs) InputNames.Add(Input.Input.InputName.ToString());
        for (int32 Index = 0; FExpressionInput* Input = Expression.GetInput(Index); ++Index)
        {
            FName Name = Expression.GetInputName(Index);
            if (Name.IsNone()) Name = Input->InputName;
            if (!Name.IsNone() && ExistingExpressionSupportsInputName(Expression, Name.ToString())) InputNames.Add(Name.ToString());
        }
        ObjectContext->SetStringField(TEXT("candidate_source"), TEXT("native_expression_inputs"));
    }
    else if (!bDeleted && !bOutput)
    {
        FString Type;
        if (ResolveRef(Reference, Context, Type))
        {
            if (const auto* FunctionPins = Context.AliasFunctionPins.Find(Reference.Mid(6))) InputNames = FunctionPins->Key;
            else if (const auto* Names = GetAliasInputNames().Find(Type)) InputNames = *Names;
            ObjectContext->SetStringField(TEXT("candidate_source"), TEXT("verified_staged_input_schema"));
        }
    }
    TArray<FString> SortedNames = InputNames.Array();
    SortedNames.Sort();
    for (const FString& Name : SortedNames)
    {
        if (Candidates.Num() >= 10) break;
        auto Candidate = MakeShared<FJsonObject>();
        Candidate->SetStringField(TEXT("reference"), Reference);
        Candidate->SetStringField(TEXT("input_name"), Name);
        Candidates.Add(MakeShared<FJsonValueObject>(Candidate));
    }
    Issue->SetArrayField(TEXT("valid_candidates"), Candidates);
}

// True when the output is wired now and stays wired after this session's deletes and disconnects.
bool KeepsMaterialOutputConnection(const FVFXForgeEditValidationContext& Context, const FString& PropertyName)
{
	EMaterialProperty Property = MP_MAX;
	if (!FVFXForgeMaterialOperationModel::ResolveMaterialProperty(PropertyName, Property)
		|| Context.DisconnectedMaterialInputs.Contains(PropertyName))
	{
		return false;
	}
	const FExpressionInput* Input = Context.Material->GetExpressionInputForProperty(Property);
	return Input && Input->Expression
		&& !(Input->Expression->MaterialExpressionGuid.IsValid() && Context.DeletedRefs.Contains(MakeExistingHandle(*Input->Expression)));
}

void ValidateMaterialOutputConnections(FVFXForgeEditValidationContext& Context)
{
	for (const FString& OutputName : FVFXForgeMaterialOperationModel::GetAllowedMaterialInputs())
	{
		if (Context.ConnectedMaterialInputs.Contains(OutputName) || KeepsMaterialOutputConnection(Context, OutputName))
		{
			return;
		}
	}

	AddIssue(
		Context.Errors,
		INDEX_NONE,
		TEXT("NO_MATERIAL_OUTPUT_CONNECTED"),
		TEXT("The staged graph does not drive any supported Material output. Connect a node to BaseColor, EmissiveColor, Opacity, OpacityMask, Roughness, Metallic, Normal, or WorldPositionOffset before committing."));
}

// stage_set_material_properties: shape, uniqueness, and whether the coverage pin the resulting blend
// mode reads is wired (after the session's connects, disconnects, deletes and the optional pin move).
// Mirrors ApplyMaterialSettings in the committer; returns the predicted settings, or null when none are staged.
TSharedPtr<FJsonObject> ValidateMaterialSettings(const FVFXForgeMaterialEditSession& Session, FVFXForgeEditValidationContext& Context)
{
	int32 SettingsIndex = INDEX_NONE;
	for (int32 OperationIndex = 0; OperationIndex < Session.StagedOperations.Num(); ++OperationIndex)
	{
		if (Session.StagedOperations[OperationIndex].Type != EVFXForgeMaterialStagedOperationType::SetMaterialProperties)
		{
			continue;
		}
		if (SettingsIndex != INDEX_NONE)
		{
			AddIssue(Context.Errors, OperationIndex, TEXT("DUPLICATE_MATERIAL_PROPERTIES"), TEXT("Only one set_material_properties operation is allowed per session."));
			continue;
		}
		SettingsIndex = OperationIndex;
	}
	if (SettingsIndex == INDEX_NONE)
	{
		return nullptr;
	}
	const TSharedPtr<FJsonObject>& Properties = Session.StagedOperations[SettingsIndex].Properties;
	FString ShapeError;
	if (!FVFXForgeMaterialOperationModel::ValidateMaterialProperties(Properties, ShapeError))
	{
		AddIssue(Context.Errors, SettingsIndex, TEXT("INVALID_MATERIAL_PROPERTIES"), ShapeError);
		return nullptr;
	}

	const EBlendMode Before = Context.Material->BlendMode;
	EBlendMode After = Before;
	FString Name;
	if (Properties->TryGetStringField(TEXT("blend_mode"), Name))
	{
		FVFXForgeMaterialOperationModel::ResolveBlendMode(Name, After);
	}
	auto IsWired = [&Context](const TCHAR* Output)
	{
		return Context.ConnectedMaterialInputs.Contains(Output) || KeepsMaterialOutputConnection(Context, Output);
	};
	bool bOpacity = IsWired(TEXT("Opacity"));
	bool bOpacityMask = IsWired(TEXT("OpacityMask"));
	bool bMovePin = true;
	Properties->TryGetBoolField(TEXT("move_opacity_pin"), bMovePin);
	FString Moved;
	if (bMovePin && After != Before)
	{
		if (FVFXForgeMaterialOperationModel::BlendModeReadsOpacityMask(After) && bOpacity && !bOpacityMask)
		{
			Moved = TEXT("Opacity->OpacityMask");
			bOpacityMask = true;
			bOpacity = false;
		}
		else if (FVFXForgeMaterialOperationModel::BlendModeReadsOpacity(After) && bOpacityMask && !bOpacity)
		{
			Moved = TEXT("OpacityMask->Opacity");
			bOpacity = true;
			bOpacityMask = false;
		}
	}
	const FString AfterName = FVFXForgeMaterialOperationModel::BlendModeName(After);
	if (FVFXForgeMaterialOperationModel::BlendModeReadsOpacityMask(After) && !bOpacityMask)
	{
		AddIssue(Context.Warnings, SettingsIndex, TEXT("MASKED_WITHOUT_OPACITY_MASK"),
			TEXT("Masked with nothing wired into OpacityMask renders fully opaque; wire the coverage (e.g. the texture's alpha) into OpacityMask."));
	}
	if ((After == BLEND_Translucent || After == BLEND_AlphaComposite) && !bOpacity)
	{
		AddIssue(Context.Warnings, SettingsIndex, TEXT("TRANSLUCENT_WITHOUT_OPACITY"),
			FString::Printf(TEXT("%s with nothing wired into Opacity renders fully opaque; wire the coverage into Opacity."), *AfterName));
	}
	if (bOpacity && !FVFXForgeMaterialOperationModel::BlendModeReadsOpacity(After))
	{
		AddIssue(Context.Warnings, SettingsIndex, TEXT("COVERAGE_PIN_IGNORED"),
			FString::Printf(TEXT("Opacity is wired but %s ignores it."), *AfterName));
	}
	if (bOpacityMask && !FVFXForgeMaterialOperationModel::BlendModeReadsOpacityMask(After))
	{
		AddIssue(Context.Warnings, SettingsIndex, TEXT("COVERAGE_PIN_IGNORED"),
			FString::Printf(TEXT("OpacityMask is wired but %s ignores it."), *AfterName));
	}
	bool bTwoSided = Context.Material->TwoSided != 0;
	Properties->TryGetBoolField(TEXT("two_sided"), bTwoSided);
	double Clip = Context.Material->OpacityMaskClipValue;
	Properties->TryGetNumberField(TEXT("opacity_mask_clip_value"), Clip);

	TSharedRef<FJsonObject> Prediction = MakeShared<FJsonObject>();
	Prediction->SetStringField(TEXT("blend_mode_before"), FVFXForgeMaterialOperationModel::BlendModeName(Before));
	Prediction->SetStringField(TEXT("blend_mode"), AfterName);
	if (Properties->TryGetStringField(TEXT("shading_model"), Name))
	{
		Prediction->SetStringField(TEXT("shading_model"), Name);
	}
	Prediction->SetBoolField(TEXT("two_sided"), bTwoSided);
	Prediction->SetNumberField(TEXT("opacity_mask_clip_value"), Clip);
	Prediction->SetBoolField(TEXT("opacity_wired"), bOpacity);
	Prediction->SetBoolField(TEXT("opacity_mask_wired"), bOpacityMask);
	if (!Moved.IsEmpty())
	{
		Prediction->SetStringField(TEXT("coverage_pin_moved"), Moved);
	}
	return Prediction;
}

bool HasPath(const TMap<FString, TArray<FString>>& Graph, const FString& Start, const FString& Goal, TSet<FString>& Visited)
{
	if (Start == Goal)
	{
		return true;
	}
	if (Visited.Contains(Start))
	{
		return false;
	}
	Visited.Add(Start);
	if (const TArray<FString>* NextNodes = Graph.Find(Start))
	{
		for (const FString& Next : *NextNodes)
		{
			if (HasPath(Graph, Next, Goal, Visited))
			{
				return true;
			}
		}
	}
	return false;
}

void ValidateNoStagedCycles(const FVFXForgeMaterialEditSession& Session, FVFXForgeEditValidationContext& Context)
{
	TMap<FString, TArray<FString>> Graph;
	for (const TPair<FString, UMaterialExpression*>& Pair : Context.ExistingExpressions)
	{
		UMaterialExpression* Expression = Pair.Value;
		if (Context.DeletedRefs.Contains(Pair.Key))
		{
			continue;
		}
		for (int32 InputIndex = 0; const FExpressionInput* Input = Expression->GetInput(InputIndex); ++InputIndex)
		{
			if (!Input || !Input->Expression || !Input->Expression->MaterialExpressionGuid.IsValid())
			{
				continue;
			}
			// An existing wire that is disconnected or overwritten by a staged connect no longer
			// exists after commit; keeping it here would report cycles the new graph cannot have.
			FName InputName = Expression->GetInputName(InputIndex);
			if (InputName.IsNone())
			{
				InputName = Input->InputName;
			}
			const FString InputKey = Pair.Key + TEXT("|") + InputName.ToString();
			if (Context.DisconnectedInputs.Contains(InputKey) || Context.ConnectedTargetInputs.Contains(InputKey)
				|| Context.DeletedRefs.Contains(MakeExistingHandle(*Input->Expression)))
			{
				continue;
			}
			Graph.FindOrAdd(FString::Printf(TEXT("material-expression:%s"), *Input->Expression->MaterialExpressionGuid.ToString())).Add(Pair.Key);
		}
		// A usage reads its declaration without a wire; that dependency must count, or a staged wire
		// from a usage back into its own declaration's input chain would slip through as a cycle.
		const UMaterialExpressionNamedRerouteUsage* Usage = Cast<UMaterialExpressionNamedRerouteUsage>(Expression);
		if (Usage && IsValid(Usage->Declaration) && Usage->Declaration->MaterialExpressionGuid.IsValid()
			&& !Context.DeletedRefs.Contains(MakeExistingHandle(*Usage->Declaration)))
		{
			Graph.FindOrAdd(MakeExistingHandle(*Usage->Declaration)).Add(Pair.Key);
		}
	}
	for (const TPair<FString, FString>& Pair : Context.StagedUsageDeclarationRefs)
	{
		Graph.FindOrAdd(Pair.Value).Add(Pair.Key);
	}

	for (int32 OperationIndex = 0; OperationIndex < Session.StagedOperations.Num(); ++OperationIndex)
	{
		const FVFXForgeMaterialStagedOperation& Operation = Session.StagedOperations[OperationIndex];
		if (Operation.Type != EVFXForgeMaterialStagedOperationType::ConnectExpressions)
		{
			continue;
		}
		FString SourceType;
		FString TargetType;
		if (!ResolveRef(Operation.SourceRef, Context, SourceType) || !ResolveRef(Operation.TargetRef, Context, TargetType)
			|| !IsOutputIndexValid(Operation.SourceRef, Operation.OutputIndex, Context))
		{
			continue;
		}
		TSet<FString> Visited;
		if (HasPath(Graph, Operation.TargetRef, Operation.SourceRef, Visited))
		{
			AddIssue(Context.Errors, OperationIndex, TEXT("CYCLE_DETECTED"), TEXT("The staged expression connection would create a Material graph cycle."));
			continue;
		}
		Graph.FindOrAdd(Operation.SourceRef).Add(Operation.TargetRef);
	}
}

// Deletes, disconnects, property edits and moves of nodes that already exist. Runs before staged
// additions are checked, because a delete or a declaration rename changes what later operations
// may reference.
void ValidateExistingGraphEdits(const FVFXForgeMaterialEditSession& Session, FVFXForgeEditValidationContext& Context)
{
	const TArray<FVFXForgeMaterialStagedOperation>& Operations = Session.StagedOperations;
	for (int32 OperationIndex = 0; OperationIndex < Operations.Num(); ++OperationIndex)
	{
		const FVFXForgeMaterialStagedOperation& Operation = Operations[OperationIndex];
		if (Operation.Type != EVFXForgeMaterialStagedOperationType::DeleteExpression)
		{
			continue;
		}
		if (!IsExistingRef(Operation.TargetRef))
		{
			AddIssue(Context.Errors, OperationIndex, TEXT("INVALID_DELETE_TARGET"),
				TEXT("delete_expression takes the material-expression:<GUID> of an existing node or comment. A node staged in this session is removed by not staging it."));
			continue;
		}
		if (!Context.ExistingExpressions.Contains(Operation.TargetRef) && !Context.ExistingComments.Contains(Operation.TargetRef))
		{
			AddIssue(Context.Errors, OperationIndex, TEXT("UNRESOLVED_TARGET_REF"), TEXT("target_ref does not resolve to an existing node or comment."));
			continue;
		}
		if (Context.DeletedRefs.Contains(Operation.TargetRef))
		{
			AddIssue(Context.Errors, OperationIndex, TEXT("DUPLICATE_DELETE"), TEXT("This node is already deleted earlier in the session."));
			continue;
		}
		Context.DeletedRefs.Add(Operation.TargetRef);
	}

	// A deleted declaration's name is free again; its surviving usages would be left dangling.
	for (const FString& Deleted : Context.DeletedRefs)
	{
		UMaterialExpression* const* Found = Context.ExistingExpressions.Find(Deleted);
		const UMaterialExpressionNamedRerouteDeclaration* Declaration = Found ? Cast<UMaterialExpressionNamedRerouteDeclaration>(*Found) : nullptr;
		if (!Declaration)
		{
			continue;
		}
		Context.DeclarationRefsByName.Remove(Declaration->Name);
		for (const TPair<FString, UMaterialExpression*>& Pair : Context.ExistingExpressions)
		{
			const UMaterialExpressionNamedRerouteUsage* Usage = Cast<UMaterialExpressionNamedRerouteUsage>(Pair.Value);
			if (Usage && Usage->Declaration == Declaration && !Context.DeletedRefs.Contains(Pair.Key))
			{
				const int32 DeleteIndex = Operations.IndexOfByPredicate([&Deleted](const FVFXForgeMaterialStagedOperation& Op)
				{
					return Op.Type == EVFXForgeMaterialStagedOperationType::DeleteExpression && Op.TargetRef == Deleted;
				});
				AddIssue(Context.Errors, DeleteIndex, TEXT("NAMED_REROUTE_HAS_USAGES"),
					FString::Printf(TEXT("Declaration '%s' is still read by usage %s; delete or replace its usages in the same session."), *Declaration->Name.ToString(), *Pair.Key));
			}
		}
	}

	for (int32 OperationIndex = 0; OperationIndex < Operations.Num(); ++OperationIndex)
	{
		const FVFXForgeMaterialStagedOperation& Operation = Operations[OperationIndex];
		const bool bTargetsExisting = IsExistingRef(Operation.TargetRef);
		switch (Operation.Type)
		{
		case EVFXForgeMaterialStagedOperationType::DisconnectInput:
		{
			if (!Operation.MaterialInput.IsEmpty())
			{
				if (!FVFXForgeMaterialOperationModel::IsAllowedMaterialInput(Operation.MaterialInput))
				{
					AddPinIssue(Context, OperationIndex, TEXT("INVALID_MATERIAL_INPUT"), TEXT("material"), Operation.MaterialInput);
				}
				else
				{
					Context.DisconnectedMaterialInputs.Add(Operation.MaterialInput);
				}
				break;
			}
			UMaterialExpression* const* Target = bTargetsExisting ? Context.ExistingExpressions.Find(Operation.TargetRef) : nullptr;
			if (!Target)
			{
				AddIssue(Context.Errors, OperationIndex, TEXT("UNRESOLVED_TARGET_REF"),
					TEXT("disconnect_input applies to an existing node's pin (material-expression:<GUID>); a staged node has nothing connected until you connect it."));
			}
			else if (Context.DeletedRefs.Contains(Operation.TargetRef))
			{
				AddIssue(Context.Errors, OperationIndex, TEXT("TARGET_DELETED"), TEXT("The node is deleted in this session; its pins go with it."));
			}
			else if (!ExistingExpressionSupportsInputName(**Target, Operation.TargetInputName))
			{
				AddPinIssue(Context, OperationIndex, TEXT("INVALID_TARGET_INPUT"), Operation.TargetRef, Operation.TargetInputName);
			}
			else
			{
				Context.DisconnectedInputs.Add(Operation.TargetRef + TEXT("|") + Operation.TargetInputName);
			}
			break;
		}
		case EVFXForgeMaterialStagedOperationType::SetExpressionProperties:
		{
			UMaterialExpression* const* Target = bTargetsExisting ? Context.ExistingExpressions.Find(Operation.TargetRef) : nullptr;
			if (!Target)
			{
				AddIssue(Context.Errors, OperationIndex, TEXT("UNRESOLVED_TARGET_REF"),
					TEXT("set_expression_properties edits an existing node (material-expression:<GUID>); give a staged node its values in stage_add_expression."));
				break;
			}
			if (Context.DeletedRefs.Contains(Operation.TargetRef))
			{
				AddIssue(Context.Errors, OperationIndex, TEXT("TARGET_DELETED"), TEXT("The node is deleted in this session."));
				break;
			}
			const FString SemanticType = FVFXForgeMaterialOperationModel::ResolveSemanticTypeForClass((*Target)->GetClass());
			if (SemanticType.IsEmpty())
			{
				AddIssue(Context.Errors, OperationIndex, TEXT("UNSUPPORTED_EXPRESSION_EDIT"),
					FString::Printf(TEXT("%s is not an allowlisted expression type, so its properties cannot be edited here."), *(*Target)->GetClass()->GetName()));
				break;
			}
			FString PropertyError;
			if (!FVFXForgeMaterialOperationModel::ValidateExpressionProperties(SemanticType, Operation.Properties, PropertyError, /*bPartialUpdate=*/true))
			{
				AddIssue(Context.Errors, OperationIndex, TEXT("INVALID_EXPRESSION_PROPERTIES"), PropertyError);
				break;
			}
			if (Operation.Properties->Values.IsEmpty())
			{
				AddIssue(Context.Warnings, OperationIndex, TEXT("EMPTY_PROPERTY_EDIT"), TEXT("No properties were given; this operation changes nothing."));
			}
			FString TexturePath;
			if (Operation.Properties->TryGetStringField(TEXT("texture_path"), TexturePath))
			{
				UTexture* Texture = nullptr;
				FString TextureError;
				if (!FVFXForgeMaterialOperationModel::ResolveTexture(TexturePath, Texture, TextureError))
				{
					AddIssue(Context.Errors, OperationIndex, TEXT("TEXTURE_NOT_FOUND"), TextureError);
				}
			}
			FString NewName;
			if (SemanticType == FVFXForgeMaterialOperationModel::NamedRerouteDeclarationType
				&& Operation.Properties->TryGetStringField(TEXT("name"), NewName))
			{
				const FString* Holder = Context.DeclarationRefsByName.Find(FName(*NewName));
				if (Holder && *Holder != Operation.TargetRef)
				{
					AddIssue(Context.Errors, OperationIndex, TEXT("DUPLICATE_NAMED_REROUTE"),
						FString::Printf(TEXT("Another declaration is already called '%s' (%s)."), *NewName, **Holder));
					break;
				}
				// Usages follow the declaration object, not the name, so a rename keeps them bound.
				const FName* OldName = Context.DeclarationRefsByName.FindKey(Operation.TargetRef);
				if (OldName)
				{
					Context.DeclarationRefsByName.Remove(*OldName);
				}
				Context.DeclarationRefsByName.Add(FName(*NewName), Operation.TargetRef);
			}
			break;
		}
		case EVFXForgeMaterialStagedOperationType::MoveExpression:
		{
			if (!bTargetsExisting)
			{
				break; // staged aliases are checked once every alias is known
			}
			const bool bComment = Context.ExistingComments.Contains(Operation.TargetRef);
			if (!bComment && !Context.ExistingExpressions.Contains(Operation.TargetRef))
			{
				AddIssue(Context.Errors, OperationIndex, TEXT("UNRESOLVED_TARGET_REF"), TEXT("target_ref does not resolve to an existing node or comment."));
			}
			else if (Context.DeletedRefs.Contains(Operation.TargetRef))
			{
				AddIssue(Context.Errors, OperationIndex, TEXT("TARGET_DELETED"), TEXT("The node is deleted in this session."));
			}
			else if (!bComment && (Operation.SizeX > 0 || Operation.SizeY > 0))
			{
				AddIssue(Context.Errors, OperationIndex, TEXT("INVALID_MOVE_SIZE"), TEXT("size_x/size_y resize comment boxes only."));
			}
			else if (bComment && Operation.CollapsePreview >= 0)
			{
				AddIssue(Context.Errors, OperationIndex, TEXT("INVALID_MOVE_SIZE"), TEXT("collapse_preview applies to nodes, not comment boxes."));
			}
			break;
		}
		default:
			break;
		}
	}
}
}

bool FVFXForgeMaterialEditValidator::Validate(const FVFXForgeMaterialEditSession& Session, TSharedPtr<FJsonObject>& OutResult, bool bRequireMaterialOutput)
{
    if (Session.ExtractionPlan.IsValid())
    {
        FString Code, Message;
        UMaterial* Source = FVFXForgeMaterialInspection::LoadMaterial(Session.TargetAssetPath, Code, Message);
        const bool SourceCurrent = Source && FVFXForgeMaterialFunctionExtraction::BuildCheckpoint(*Source) == Session.ExtractionPlan->BaselineFingerprint;
        const bool CandidateCurrent = Session.ExtractionPreview.IsValid()
            && FVFXForgeMaterialFunctionExtraction::BuildPreviewCheckpoint(*Session.ExtractionPreview) == Session.ExtractionPreview->CandidateFingerprint;
        OutResult = MakeShared<FJsonObject>();
        OutResult->SetBoolField(TEXT("success"), SourceCurrent && CandidateCurrent);
        OutResult->SetBoolField(TEXT("valid"), SourceCurrent && CandidateCurrent);
        OutResult->SetBoolField(TEXT("commit_ready"), false);
        OutResult->SetStringField(TEXT("validation_scope"), TEXT("Extraction selection and candidate checkpoints only; visual equivalence and two-asset commit gates are not complete."));
        if (Session.ExtractionPreview.IsValid() && Session.ExtractionPreview->Report.IsValid())
            OutResult->SetObjectField(TEXT("extraction_preview"), Session.ExtractionPreview->Report);
        if (!SourceCurrent || !CandidateCurrent)
        {
            OutResult->SetStringField(TEXT("error_code"), SourceCurrent ? TEXT("EXTRACTION_PREVIEW_CHANGED") : TEXT("EXTRACTION_SOURCE_CHANGED"));
            OutResult->SetStringField(TEXT("error_message"), TEXT("Extraction checkpoint is stale. Cancel and stage in a new edit session."));
        }
        return SourceCurrent && CandidateCurrent;
    }
	FString LoadErrorCode;
	FString LoadErrorMessage;
	UMaterial* Material = FVFXForgeMaterialInspection::LoadMaterial(Session.TargetAssetPath, LoadErrorCode, LoadErrorMessage);
	if (!Material)
	{
		OutResult = MakeShared<FJsonObject>();
		OutResult->SetBoolField(TEXT("success"), false);
		OutResult->SetStringField(TEXT("error_code"), LoadErrorCode);
		OutResult->SetStringField(TEXT("error_message"), LoadErrorMessage);
		return false;
	}

	FVFXForgeEditValidationContext Context;
	Context.Material = Material;
	Context.EditSessionId = Session.Id;
	for (UMaterialExpression* Expression : Material->GetExpressionCollection().Expressions)
	{
		if (Expression && Expression->MaterialExpressionGuid.IsValid())
		{
			Context.ExistingExpressions.Add(MakeExistingHandle(*Expression), Expression);
			if (const UMaterialExpressionNamedRerouteDeclaration* Declaration = Cast<UMaterialExpressionNamedRerouteDeclaration>(Expression))
			{
				Context.DeclarationRefsByName.Add(Declaration->Name, MakeExistingHandle(*Expression));
			}
		}
	}

	for (UMaterialExpressionComment* Comment : Material->GetExpressionCollection().EditorComments)
	{
		if (Comment && Comment->MaterialExpressionGuid.IsValid())
		{
			Context.ExistingComments.Add(MakeExistingHandle(*Comment), Comment);
		}
	}

	// A handle owned by more than one node cannot be a mutation target: the keyed
	// lookup below would silently bind to whichever node happened to be added last.
	// Refuse any operation that references such a handle before touching the asset.
	const TSet<FString> DuplicateHandles = FVFXForgeMaterialInspection::CollectDuplicateHandles(*Material);
	if (DuplicateHandles.Num() > 0)
	{
		for (int32 OperationIndex = 0; OperationIndex < Session.StagedOperations.Num(); ++OperationIndex)
		{
			const FVFXForgeMaterialStagedOperation& Operation = Session.StagedOperations[OperationIndex];
			auto RefuseIfAmbiguous = [&](const FString& Ref)
			{
				if (DuplicateHandles.Contains(Ref))
				{
					AddIssue(Context.Errors, OperationIndex, TEXT("AMBIGUOUS_TARGET_HANDLE"),
						FString::Printf(TEXT("Handle %s is shared by multiple expressions in this material and cannot be a mutation target. The asset was not modified. Make the node's GUID unique in the Unreal material editor before editing it, or target a node created by alias in this edit session."), *Ref));
				}
			};
			RefuseIfAmbiguous(Operation.SourceRef);
			RefuseIfAmbiguous(Operation.TargetRef);
		}
	}

	ValidateExistingGraphEdits(Session, Context);

	for (int32 OperationIndex = 0; OperationIndex < Session.StagedOperations.Num(); ++OperationIndex)
	{
		const FVFXForgeMaterialStagedOperation& Operation = Session.StagedOperations[OperationIndex];
		if (Operation.Type != EVFXForgeMaterialStagedOperationType::AddComment)
		{
			continue;
		}
		FString Text;
		if (!FVFXForgeMaterialOperationModel::IsValidNodeAlias(Operation.NodeAlias) || Context.AliasTypes.Contains(Operation.NodeAlias))
		{
			AddIssue(Context.Errors, OperationIndex, TEXT("INVALID_NODE_ALIAS"), TEXT("A comment needs a unique node_alias matching [A-Za-z_][A-Za-z0-9_]{0,63}."));
		}
		else if (!Operation.Properties.IsValid() || !Operation.Properties->TryGetStringField(TEXT("text"), Text) || Text.IsEmpty() || Text.Len() > 1024)
		{
			AddIssue(Context.Errors, OperationIndex, TEXT("INVALID_COMMENT"), TEXT("properties.text must be 1-1024 characters."));
		}
		else if (Operation.SizeX <= 0 || Operation.SizeY <= 0)
		{
			AddIssue(Context.Errors, OperationIndex, TEXT("INVALID_COMMENT"), TEXT("size_x and size_y must be positive."));
		}
		else
		{
			// Registered so a later move can address it; it has no pins, so no connection can resolve.
			Context.AliasTypes.Add(Operation.NodeAlias, TEXT("Comment"));
		}
	}

	for (int32 OperationIndex = 0; OperationIndex < Session.StagedOperations.Num(); ++OperationIndex)
	{
		const FVFXForgeMaterialStagedOperation& Operation = Session.StagedOperations[OperationIndex];
		if (Operation.Type != EVFXForgeMaterialStagedOperationType::AddExpression)
		{
			continue;
		}

		if (!FVFXForgeMaterialOperationModel::IsValidNodeAlias(Operation.NodeAlias))
		{
			AddIssue(Context.Errors, OperationIndex, TEXT("INVALID_NODE_ALIAS"), TEXT("node_alias must match [A-Za-z_][A-Za-z0-9_]{0,63}."));
			continue;
		}
		if (Context.AliasTypes.Contains(Operation.NodeAlias))
		{
			AddIssue(Context.Errors, OperationIndex, TEXT("DUPLICATE_NODE_ALIAS"), TEXT("node_alias must be unique in an edit session."));
			continue;
		}
		FString PropertyError;
		if (!FVFXForgeMaterialOperationModel::ValidateExpressionProperties(Operation.ExpressionType, Operation.Properties, PropertyError))
		{
			AddIssue(Context.Errors, OperationIndex, TEXT("INVALID_EXPRESSION_PROPERTIES"), PropertyError);
			continue;
		}
		// Referenced assets are resolved here rather than in ValidateExpressionProperties, which is a pure
		// shape check with no asset access. Doing it at validate time means a bad texture_path is reported
		// by validate_material_edit instead of only surfacing as a rolled-back commit.
		if (Operation.ExpressionType == TEXT("TextureSample")
			|| Operation.ExpressionType == TEXT("ParticleSubUV"))
		{
			FString TexturePath;
			Operation.Properties->TryGetStringField(TEXT("texture_path"), TexturePath);
			UTexture* Texture = nullptr;
			FString TextureError;
			if (!FVFXForgeMaterialOperationModel::ResolveTexture(TexturePath, Texture, TextureError))
			{
				AddIssue(Context.Errors, OperationIndex, TEXT("TEXTURE_NOT_FOUND"), TextureError);
				continue;
			}
		}
		if (Operation.ExpressionType == FVFXForgeMaterialOperationModel::MaterialFunctionCallType)
		{
			FString FunctionPath;
			Operation.Properties->TryGetStringField(TEXT("function_path"), FunctionPath);
			UMaterialFunctionInterface* Function = nullptr;
			FString FunctionError;
			TArray<FString> Inputs, Outputs;
			if (!FVFXForgeMaterialOperationModel::ResolveMaterialFunction(FunctionPath, Function, FunctionError)
				|| !FVFXForgeMaterialOperationModel::GetFunctionPins(*Function, Inputs, Outputs))
			{
				AddIssue(Context.Errors, OperationIndex, TEXT("FUNCTION_NOT_FOUND"), FunctionError.IsEmpty() ? TEXT("The Material Function has no outputs.") : FunctionError);
				continue;
			}
			Context.AliasFunctionPins.Add(Operation.NodeAlias, TPair<TSet<FString>, int32>(TSet<FString>(Inputs), Outputs.Num()));
		}
		if (Operation.ExpressionType == FVFXForgeMaterialOperationModel::NamedRerouteDeclarationType)
		{
			FString Name;
			Operation.Properties->TryGetStringField(TEXT("name"), Name);
			const FName DeclarationName(*Name);
			if (const FString* Existing = Context.DeclarationRefsByName.Find(DeclarationName))
			{
				AddIssue(Context.Errors, OperationIndex, TEXT("DUPLICATE_NAMED_REROUTE"),
					FString::Printf(TEXT("A Named Reroute Declaration called '%s' already exists (%s). Names are case-insensitive and must be unique in the Material; reuse it with a NamedRerouteUsage instead."), *Name, **Existing));
				continue;
			}
			Context.DeclarationRefsByName.Add(DeclarationName, TEXT("alias:") + Operation.NodeAlias);
		}
		Context.AliasTypes.Add(Operation.NodeAlias, Operation.ExpressionType);
	}

	// Usages are resolved after every staged declaration is known, so staging order does not matter.
	for (int32 OperationIndex = 0; OperationIndex < Session.StagedOperations.Num(); ++OperationIndex)
	{
		const FVFXForgeMaterialStagedOperation& Operation = Session.StagedOperations[OperationIndex];
		if (Operation.Type != EVFXForgeMaterialStagedOperationType::AddExpression
			|| Operation.ExpressionType != FVFXForgeMaterialOperationModel::NamedRerouteUsageType
			|| !Context.AliasTypes.Contains(Operation.NodeAlias))
		{
			continue;
		}
		FString DeclarationRef;
		FString DeclarationName;
		if (Operation.Properties->TryGetStringField(TEXT("declaration_ref"), DeclarationRef))
		{
			if (DuplicateHandles.Contains(DeclarationRef))
			{
				AddIssue(Context.Errors, OperationIndex, TEXT("AMBIGUOUS_TARGET_HANDLE"),
					FString::Printf(TEXT("declaration_ref %s is shared by several declarations in this material (copy-pasted GUID); use declaration_name instead."), *DeclarationRef));
				continue;
			}
			FString DeclarationType;
			const bool bResolved = ResolveRef(DeclarationRef, Context, DeclarationType);
			const bool bIsDeclaration = DeclarationType == FVFXForgeMaterialOperationModel::NamedRerouteDeclarationType
				|| DeclarationType == UMaterialExpressionNamedRerouteDeclaration::StaticClass()->GetName();
			if (!bResolved || !bIsDeclaration || Context.DeletedRefs.Contains(DeclarationRef))
			{
				AddIssue(Context.Errors, OperationIndex, TEXT("UNRESOLVED_NAMED_REROUTE"),
					FString::Printf(TEXT("declaration_ref %s does not resolve to a staged or existing NamedRerouteDeclaration."), *DeclarationRef));
				continue;
			}
		}
		else if (Operation.Properties->TryGetStringField(TEXT("declaration_name"), DeclarationName))
		{
			const FString* Found = Context.DeclarationRefsByName.Find(FName(*DeclarationName));
			if (!Found)
			{
				AddIssue(Context.Errors, OperationIndex, TEXT("UNRESOLVED_NAMED_REROUTE"),
					FString::Printf(TEXT("No Named Reroute Declaration called '%s' exists or is staged in this session."), *DeclarationName));
				continue;
			}
			DeclarationRef = *Found;
		}
		Context.StagedUsageDeclarationRefs.Add(TEXT("alias:") + Operation.NodeAlias, DeclarationRef);
	}

	for (int32 OperationIndex = 0; OperationIndex < Session.StagedOperations.Num(); ++OperationIndex)
	{
		const FVFXForgeMaterialStagedOperation& Operation = Session.StagedOperations[OperationIndex];
		if (Operation.Type == EVFXForgeMaterialStagedOperationType::ConnectExpressions)
		{
			FString SourceType;
			FString TargetType;
			if (!FVFXForgeMaterialOperationModel::IsValidExpressionRef(Operation.SourceRef) || !ResolveRef(Operation.SourceRef, Context, SourceType))
			{
				AddIssue(Context.Errors, OperationIndex, TEXT("UNRESOLVED_SOURCE_REF"), TEXT("source_ref does not resolve to a staged alias or existing GUID handle."));
			}
			if (!FVFXForgeMaterialOperationModel::IsValidExpressionRef(Operation.TargetRef) || !ResolveRef(Operation.TargetRef, Context, TargetType))
			{
				AddIssue(Context.Errors, OperationIndex, TEXT("UNRESOLVED_TARGET_REF"), TEXT("target_ref does not resolve to a staged alias or existing GUID handle."));
			}
			if (!IsOutputIndexValid(Operation.SourceRef, Operation.OutputIndex, Context))
			{
				AddPinIssue(Context, OperationIndex, TEXT("INVALID_OUTPUT_INDEX"), Operation.SourceRef, FString::FromInt(Operation.OutputIndex));
			}
			const bool bTargetIsExisting = IsExistingRef(Operation.TargetRef);
			const TPair<TSet<FString>, int32>* FunctionPins = bTargetIsExisting ? nullptr : Context.AliasFunctionPins.Find(Operation.TargetRef.Mid(6));
			const bool bInputExists = bTargetIsExisting
				? (Context.ExistingExpressions.Find(Operation.TargetRef) && ExistingExpressionSupportsInputName(**Context.ExistingExpressions.Find(Operation.TargetRef), Operation.TargetInputName))
				: FunctionPins ? FunctionPins->Key.Contains(Operation.TargetInputName)
				: SupportsInputName(TargetType, Operation.TargetInputName);
			if (Operation.TargetInputName.IsEmpty() || !bInputExists)
			{
				AddPinIssue(Context, OperationIndex, TEXT("INVALID_TARGET_INPUT"), Operation.TargetRef, Operation.TargetInputName);
			}
			if (Context.DeletedRefs.Contains(Operation.SourceRef) || Context.DeletedRefs.Contains(Operation.TargetRef))
			{
				AddIssue(Context.Errors, OperationIndex, TEXT("TARGET_DELETED"), TEXT("source_ref or target_ref is deleted in this session."));
			}
			const FString TargetInputKey = Operation.TargetRef + TEXT("|") + Operation.TargetInputName;
			if (bTargetIsExisting && bInputExists)
			{
				// Surface what the connect overwrites, so an agent rewiring a graph sees the old link go.
				UMaterialExpression* Target = *Context.ExistingExpressions.Find(Operation.TargetRef);
				for (int32 InputIndex = 0; const FExpressionInput* Input = Target->GetInput(InputIndex); ++InputIndex)
				{
					FName Name = Target->GetInputName(InputIndex);
					if (Name.IsNone() && Input) Name = Input->InputName;
					if (Input && Input->Expression && Name.ToString() == Operation.TargetInputName
						&& !Context.DisconnectedInputs.Contains(TargetInputKey))
					{
						AddIssue(Context.Warnings, OperationIndex, TEXT("REPLACES_EXISTING_CONNECTION"),
							FString::Printf(TEXT("%s.%s is currently fed by %s; this connect replaces that wire."),
								*Operation.TargetRef, *Operation.TargetInputName,
								Input->Expression->MaterialExpressionGuid.IsValid() ? *MakeExistingHandle(*Input->Expression) : *Input->Expression->GetName()));
					}
				}
			}
			if (Context.ConnectedTargetInputs.Contains(TargetInputKey))
			{
				AddIssue(Context.Errors, OperationIndex, TEXT("DUPLICATE_TARGET_CONNECTION"), TEXT("More than one staged connection writes to the same expression input."));
			}
			else
			{
				Context.ConnectedTargetInputs.Add(TargetInputKey);
			}
		}
		else if (Operation.Type == EVFXForgeMaterialStagedOperationType::ConnectMaterialOutput)
		{
			FString SourceType;
			if (!FVFXForgeMaterialOperationModel::IsValidExpressionRef(Operation.SourceRef) || !ResolveRef(Operation.SourceRef, Context, SourceType))
			{
				AddIssue(Context.Errors, OperationIndex, TEXT("UNRESOLVED_SOURCE_REF"), TEXT("source_ref does not resolve to a staged alias or existing GUID handle."));
			}
			if (!IsOutputIndexValid(Operation.SourceRef, Operation.OutputIndex, Context))
			{
				AddPinIssue(Context, OperationIndex, TEXT("INVALID_OUTPUT_INDEX"), Operation.SourceRef, FString::FromInt(Operation.OutputIndex));
			}
			if (Context.DeletedRefs.Contains(Operation.SourceRef))
			{
				AddIssue(Context.Errors, OperationIndex, TEXT("TARGET_DELETED"), TEXT("source_ref is deleted in this session."));
			}
			if (!FVFXForgeMaterialOperationModel::IsAllowedMaterialInput(Operation.MaterialInput))
			{
				AddPinIssue(Context, OperationIndex, TEXT("INVALID_MATERIAL_INPUT"), TEXT("material"), Operation.MaterialInput);
			}
			if (Context.ConnectedMaterialInputs.Contains(Operation.MaterialInput))
			{
				AddIssue(Context.Errors, OperationIndex, TEXT("DUPLICATE_MATERIAL_OUTPUT_CONNECTION"), TEXT("More than one staged connection writes to the same Material input."));
			}
			else
			{
				Context.ConnectedMaterialInputs.Add(Operation.MaterialInput);
			}
		}
	}

	for (int32 OperationIndex = 0; OperationIndex < Session.StagedOperations.Num(); ++OperationIndex)
	{
		const FVFXForgeMaterialStagedOperation& Operation = Session.StagedOperations[OperationIndex];
		if (Operation.Type != EVFXForgeMaterialStagedOperationType::MoveExpression || IsExistingRef(Operation.TargetRef))
		{
			continue;
		}
		FString AliasType;
		if (!FVFXForgeMaterialOperationModel::IsValidExpressionRef(Operation.TargetRef) || !ResolveRef(Operation.TargetRef, Context, AliasType))
		{
			AddIssue(Context.Errors, OperationIndex, TEXT("UNRESOLVED_TARGET_REF"), TEXT("target_ref does not resolve to a staged alias or existing handle."));
		}
		else if (Operation.SizeX > 0 || Operation.SizeY > 0)
		{
			AddIssue(Context.Errors, OperationIndex, TEXT("INVALID_MOVE_SIZE"), TEXT("size_x/size_y resize comment boxes only."));
		}
	}

	// A staged declaration with nothing wired into it compiles to "missing input" in every usage.
	for (int32 OperationIndex = 0; OperationIndex < Session.StagedOperations.Num(); ++OperationIndex)
	{
		const FVFXForgeMaterialStagedOperation& Operation = Session.StagedOperations[OperationIndex];
		if (Operation.Type != EVFXForgeMaterialStagedOperationType::AddExpression
			|| Operation.ExpressionType != FVFXForgeMaterialOperationModel::NamedRerouteDeclarationType)
		{
			continue;
		}
		const FString DeclarationRef = TEXT("alias:") + Operation.NodeAlias;
		if (Context.ConnectedTargetInputs.Contains(DeclarationRef + TEXT("|Input")))
		{
			continue;
		}
		bool bHasUsage = false;
		for (const TPair<FString, FString>& Pair : Context.StagedUsageDeclarationRefs)
		{
			bHasUsage |= Pair.Value == DeclarationRef;
		}
		AddIssue(bHasUsage ? Context.Errors : Context.Warnings, OperationIndex, TEXT("NAMED_REROUTE_DECLARATION_UNCONNECTED"),
			TEXT("Nothing is connected to this Named Reroute Declaration's Input; stage a connect_expressions with target_input_name \"Input\"."));
	}

	const TSharedPtr<FJsonObject> MaterialSettingsAfter = ValidateMaterialSettings(Session, Context);
	// A wire the session leaves alone keeps any inline constant the Material Editor put on its pin.
	FString SettingsBlendName;
	EBlendMode SettingsBlendMode = BLEND_Opaque;
	const bool bSettingsClearCoverage = MaterialSettingsAfter.IsValid()
		&& MaterialSettingsAfter->TryGetStringField(TEXT("blend_mode"), SettingsBlendName)
		&& FVFXForgeMaterialOperationModel::ResolveBlendMode(SettingsBlendName, SettingsBlendMode);
	for (const TPair<FString, EMaterialProperty>& Output : FVFXForgeMaterialOperationModel::GetAllowedMaterialOutputTable())
	{
		const bool bClearedBySettings = bSettingsClearCoverage
			&& ((Output.Value == MP_OpacityMask && FVFXForgeMaterialOperationModel::BlendModeReadsOpacityMask(SettingsBlendMode))
				|| (Output.Value == MP_Opacity && FVFXForgeMaterialOperationModel::BlendModeReadsOpacity(SettingsBlendMode)));
		if (!bClearedBySettings && !Context.ConnectedMaterialInputs.Contains(Output.Key) && KeepsMaterialOutputConnection(Context, Output.Key)
			&& FVFXForgeMaterialInspection::IsOutputInlineConstant(*Material, Output.Value))
		{
			AddIssue(Context.Warnings, INDEX_NONE, TEXT("INLINE_CONSTANT_OVERRIDES_WIRE"),
				FString::Printf(TEXT("%s has an inline constant set in the Material Editor, so the compiler ignores the expression wired into it. Stage stage_connect_material_output for %s again to clear it."), *Output.Key, *Output.Key));
		}
	}
	if (bRequireMaterialOutput)
	{
		ValidateMaterialOutputConnections(Context);
	}
	ValidateNoStagedCycles(Session, Context);

	TArray<TSharedPtr<FJsonValue>> Plan;
	Plan.Reserve(Session.StagedOperations.Num());
	for (const FVFXForgeMaterialStagedOperation& Operation : Session.StagedOperations)
	{
		Plan.Add(MakeShared<FJsonValueObject>(FVFXForgeMaterialOperationModel::ToJson(Operation)));
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetBoolField(TEXT("valid"), Context.Errors.IsEmpty());
	OutResult->SetNumberField(TEXT("staged_operation_count"), Session.StagedOperations.Num());
	OutResult->SetArrayField(TEXT("errors"), Context.Errors);
	OutResult->SetArrayField(TEXT("warnings"), Context.Warnings);
	if (MaterialSettingsAfter.IsValid())
	{
		OutResult->SetObjectField(TEXT("material_settings_after"), MaterialSettingsAfter);
	}
	OutResult->SetArrayField(TEXT("plan"), Plan);
	return true;
}
