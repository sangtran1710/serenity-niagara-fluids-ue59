#include "VFXForgeNiagaraCurveInputOperations.h"
#include "VFXForgeNiagaraCurveChannels.h"
#include "VFXForgeToolRegistry.h"
#include "NiagaraGraph.h"

#include "VFXForgeNiagaraModuleTarget.h"
#include "VFXForgeNiagaraStackAccess.h"

#include "Curves/RichCurve.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "EdGraph/EdGraphPin.h"
#include "Editor.h"
#include "FileHelpers.h"
#include "NiagaraDataInterfaceCurve.h"
#include "NiagaraDataInterfaceColorCurve.h"
#include "NiagaraDataInterfaceCurveBase.h"
#include "NiagaraDataInterfaceVector2DCurve.h"
#include "NiagaraDataInterfaceVector4Curve.h"
#include "NiagaraDataInterfaceVectorCurve.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraScript.h"
#include "NiagaraSystem.h"
#include "NiagaraTypes.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "ViewModels/Stack/NiagaraParameterHandle.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"

#define LOCTEXT_NAMESPACE "VFXForgeNiagaraCurveInput"

using VFXForgeNiagaraStackAccess::FindStackFunctionInputOverridePin;

using VFXForgeNiagaraModuleTarget::AnyCompileFailed;
using VFXForgeNiagaraModuleTarget::ClassifyOverride;
using VFXForgeNiagaraModuleTarget::FindInputScriptVariableId;
using VFXForgeNiagaraModuleTarget::FindWritableModuleInput;
using VFXForgeNiagaraModuleTarget::FResolvedModule;
using VFXForgeNiagaraModuleTarget::FResolvedSystem;
using VFXForgeNiagaraModuleTarget::MakeErrorObject;
using VFXForgeNiagaraModuleTarget::NamesEqual;
using VFXForgeNiagaraModuleTarget::ResolveModule;
using VFXForgeNiagaraModuleTarget::ResolveSystemForEdit;

namespace
{
/** Local alias keeping the many error sites in this file short. */
TSharedRef<FJsonObject> CIError(const FString& Code, const FString& Message)
{
	return MakeErrorObject(Code, Message);
}

/** One key as the caller described it, before it reaches the curve. */
struct FCurveKeyRequest
{
	float Time = 0.f;
	TArray<float> Values;
	ERichCurveInterpMode InterpMode = RCIM_Cubic;
	FString InterpName = TEXT("cubic");
};

struct FCurveTypeSpec
{
	FString InputType;
	const FNiagaraTypeDefinition* TypeDef = nullptr;
	const TCHAR* DynamicInputPath = nullptr;
	UClass* DataInterfaceClass = nullptr;
	TArray<FString> Channels;
};

bool ResolveCurveType(const FString& RequestedType, FCurveTypeSpec& OutSpec)
{
	const FString Lower = RequestedType.IsEmpty() ? TEXT("float") : RequestedType.ToLower();
	OutSpec = FCurveTypeSpec();
	OutSpec.InputType = Lower;
	if (Lower == TEXT("float"))
	{
		OutSpec.TypeDef = &FNiagaraTypeDefinition::GetFloatDef();
		OutSpec.DynamicInputPath = TEXT("/Niagara/DynamicInputs/ValueFromCurve/FloatFromCurve.FloatFromCurve");
		OutSpec.DataInterfaceClass = UNiagaraDataInterfaceCurve::StaticClass();
		OutSpec.Channels = { TEXT("value") };
		return true;
	}
	if (Lower == TEXT("vec2"))
	{
		OutSpec.TypeDef = &FNiagaraTypeDefinition::GetVec2Def();
		OutSpec.DynamicInputPath = TEXT("/Niagara/DynamicInputs/ValueFromCurve/Vector2DFromCurve.Vector2DFromCurve");
		OutSpec.DataInterfaceClass = UNiagaraDataInterfaceVector2DCurve::StaticClass();
		OutSpec.Channels = { TEXT("x"), TEXT("y") };
		return true;
	}
	if (Lower == TEXT("vec3"))
	{
		OutSpec.TypeDef = &FNiagaraTypeDefinition::GetVec3Def();
		OutSpec.DynamicInputPath = TEXT("/Niagara/DynamicInputs/ValueFromCurve/VectorFromCurve.VectorFromCurve");
		OutSpec.DataInterfaceClass = UNiagaraDataInterfaceVectorCurve::StaticClass();
		OutSpec.Channels = { TEXT("x"), TEXT("y"), TEXT("z") };
		return true;
	}
	if (Lower == TEXT("vec4"))
	{
		OutSpec.TypeDef = &FNiagaraTypeDefinition::GetVec4Def();
		OutSpec.DynamicInputPath = TEXT("/Niagara/DynamicInputs/ValueFromCurve/Vector4FromCurve.Vector4FromCurve");
		OutSpec.DataInterfaceClass = UNiagaraDataInterfaceVector4Curve::StaticClass();
		OutSpec.Channels = { TEXT("x"), TEXT("y"), TEXT("z"), TEXT("w") };
		return true;
	}
	if (Lower == TEXT("color"))
	{
		OutSpec.TypeDef = &FNiagaraTypeDefinition::GetColorDef();
		OutSpec.DynamicInputPath = TEXT("/Niagara/DynamicInputs/ValueFromCurve/ColorFromCurve.ColorFromCurve");
		OutSpec.DataInterfaceClass = UNiagaraDataInterfaceColorCurve::StaticClass();
		OutSpec.Channels = { TEXT("r"), TEXT("g"), TEXT("b"), TEXT("a") };
		return true;
	}
	return false;
}

/**
 * Parses and validates the keys array.
 *
 * Validation is strict on purpose. A curve with one key is a constant and should be written with
 * set_niagara_module_input instead; out-of-order or duplicated times produce a curve whose evaluation
 * depends on internal key ordering rather than on what the caller asked for; and a non-finite time or value
 * propagates into the compiled LUT and shows up later as particles that vanish, far away from the call that
 * caused it.
 */
bool ParseKeys(
	const TSharedPtr<FJsonObject>& Input,
	const FCurveTypeSpec& TypeSpec,
	TArray<FCurveKeyRequest>& OutKeys,
	TSharedPtr<FJsonObject>& OutResult)
{
	const TArray<TSharedPtr<FJsonValue>>* KeysField = nullptr;
	if (!Input->TryGetArrayField(TEXT("keys"), KeysField) || !KeysField)
	{
		OutResult = CIError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("keys is required and must be an array of { time, value, interp? } objects."));
		return false;
	}

	const int32 MaxKeys = FVFXForgeNiagaraCurveInputOperations::GetMaxKeyCount();
	if (KeysField->Num() < 2)
	{
		OutResult = CIError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("keys needs at least two entries; a single key is a constant, which ")
			TEXT("set_niagara_module_input writes more directly."));
		return false;
	}
	if (KeysField->Num() > MaxKeys)
	{
		OutResult = CIError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(TEXT("keys has %d entries, more than the %d supported."), KeysField->Num(), MaxKeys));
		return false;
	}

	OutKeys.Reserve(KeysField->Num());
	for (int32 Index = 0; Index < KeysField->Num(); ++Index)
	{
		const TSharedPtr<FJsonObject>* KeyObject = nullptr;
		if (!(*KeysField)[Index].IsValid() || !(*KeysField)[Index]->TryGetObject(KeyObject) || !KeyObject)
		{
			OutResult = CIError(
				TEXT("INVALID_ARGUMENT"),
				FString::Printf(TEXT("keys[%d] must be an object with time and value."), Index));
			return false;
		}

		FCurveKeyRequest Key;
		double Time = 0.0;
		if (!(*KeyObject)->TryGetNumberField(TEXT("time"), Time))
		{
			OutResult = CIError(
				TEXT("INVALID_ARGUMENT"),
				FString::Printf(TEXT("keys[%d] needs a numeric time field."), Index));
			return false;
		}
		if (!FMath::IsFinite(Time))
		{
			OutResult = CIError(
				TEXT("INVALID_ARGUMENT"),
				FString::Printf(TEXT("keys[%d].time must be finite."), Index));
			return false;
		}
		Key.Time = static_cast<float>(Time);

		if (TypeSpec.InputType == TEXT("float"))
		{
			double Value = 0.0;
			if (!(*KeyObject)->TryGetNumberField(TEXT("value"), Value) || !FMath::IsFinite(Value))
			{
				OutResult = CIError(
					TEXT("INVALID_ARGUMENT"),
					FString::Printf(TEXT("keys[%d].value must be a finite number for float curves."), Index));
				return false;
			}
			Key.Values.Add(static_cast<float>(Value));
		}
		else
		{
			const TSharedPtr<FJsonObject>* ValueObject = nullptr;
			if (!(*KeyObject)->TryGetObjectField(TEXT("value"), ValueObject) || !ValueObject)
			{
				OutResult = CIError(
					TEXT("INVALID_ARGUMENT"),
					FString::Printf(TEXT("keys[%d].value must be an object for %s curves."), Index, *TypeSpec.InputType));
				return false;
			}
			for (const FString& Channel : TypeSpec.Channels)
			{
				double Value = Channel == TEXT("a") ? 1.0 : 0.0;
				const bool bOptionalAlpha = TypeSpec.InputType == TEXT("color") && Channel == TEXT("a");
				if ((!bOptionalAlpha || (*ValueObject)->HasField(Channel))
					&& (!(*ValueObject)->TryGetNumberField(Channel, Value) || !FMath::IsFinite(Value)))
				{
					OutResult = CIError(
						TEXT("INVALID_ARGUMENT"),
						FString::Printf(TEXT("keys[%d].value.%s must be a finite number."), Index, *Channel));
					return false;
				}
				Key.Values.Add(static_cast<float>(Value));
			}
		}

		FString InterpName;
		if ((*KeyObject)->TryGetStringField(TEXT("interp"), InterpName) && !InterpName.IsEmpty())
		{
			const FString Lower = InterpName.ToLower();
			if (Lower == TEXT("linear"))
			{
				Key.InterpMode = RCIM_Linear;
			}
			else if (Lower == TEXT("cubic"))
			{
				Key.InterpMode = RCIM_Cubic;
			}
			else if (Lower == TEXT("constant"))
			{
				Key.InterpMode = RCIM_Constant;
			}
			else
			{
				OutResult = CIError(
					TEXT("INVALID_ARGUMENT"),
					FString::Printf(
						TEXT("keys[%d].interp is '%s'; use linear, cubic or constant."),
						Index, *InterpName));
				return false;
			}
			Key.InterpName = Lower;
		}

		// Strictly increasing, so the curve the caller described is the curve that gets evaluated.
		if (Index > 0 && Key.Time <= OutKeys[Index - 1].Time)
		{
			OutResult = CIError(
				TEXT("INVALID_ARGUMENT"),
				FString::Printf(
					TEXT("keys[%d].time (%f) must be greater than keys[%d].time (%f); times must strictly ")
					TEXT("increase."),
					Index, Key.Time, Index - 1, OutKeys[Index - 1].Time));
			return false;
		}

		OutKeys.Add(Key);
	}

	return true;
}

/**
 * The curve data interface input on a FloatFromCurve node.
 *
 * Found by type rather than by name: the dynamic input declares exactly one input whose type is a
 * UNiagaraDataInterfaceCurve, and matching on that survives an engine content update renaming the
 * parameter, which matching on "Module.Curve" would not.
 */
bool FindCurveDataInterfaceInput(
	UNiagaraSystem& System,
	const FResolvedModule& Target,
	UNiagaraNodeFunctionCall& DynamicInputNode,
	UClass* ExpectedDataInterfaceClass,
	FNiagaraVariable& OutCurveInput,
	FString& OutError)
{
	TArray<FNiagaraVariable> Inputs;
	TSet<FNiagaraVariable> HiddenInputs;
	const FCompileConstantResolver Resolver = Target.Emitter.Emitter
		? FCompileConstantResolver(Target.Emitter, Target.Stage.Usage)
		: FCompileConstantResolver(&System, Target.Stage.Usage);
	FNiagaraStackGraphUtilities::GetStackFunctionInputs(
		DynamicInputNode,
		Inputs,
		HiddenInputs,
		Resolver,
		FNiagaraStackGraphUtilities::ENiagaraGetStackFunctionInputPinsOptions::AllInputs,
		/*bIgnoreDisabled=*/true);

	for (const FNiagaraVariable& Candidate : Inputs)
	{
		if (!Candidate.GetType().IsDataInterface())
		{
			continue;
		}
		if (Candidate.GetType().GetClass() == ExpectedDataInterfaceClass)
		{
			OutCurveInput = Candidate;
			return true;
		}
	}

	OutError = FString::Printf(
		TEXT("the dynamic input %s declares no expected curve input among its %d inputs"),
		*DynamicInputNode.GetFunctionName(), Inputs.Num());
	return false;
}

using FCurveChannelRef = VFXForgeNiagaraCurveChannels::FChannel;
bool GetCurveChannels(UNiagaraDataInterfaceCurveBase& Data, TArray<FCurveChannelRef>& Out)
{ return VFXForgeNiagaraCurveChannels::Get(Data, Out); }

/** Writes the requested aligned keys into every component curve, replacing whatever was there. */
void ApplyKeysToCurves(const TArray<FCurveKeyRequest>& Keys, const TArray<FCurveChannelRef>& Channels)
{
	for (int32 ChannelIndex = 0; ChannelIndex < Channels.Num(); ++ChannelIndex)
	{
		FRichCurve& Curve = *Channels[ChannelIndex].Curve;
		Curve.Reset();
		for (const FCurveKeyRequest& Key : Keys)
		{
			const FKeyHandle Handle = Curve.AddKey(Key.Time, Key.Values[ChannelIndex]);
			Curve.SetKeyInterpMode(Handle, Key.InterpMode);
		}
		Curve.AutoSetTangents();
	}
}

FString InterpModeName(const ERichCurveInterpMode Mode)
{
	if (Mode == RCIM_Linear) return TEXT("linear");
	if (Mode == RCIM_Constant) return TEXT("constant");
	return TEXT("cubic");
}

TSharedRef<FJsonValue> ValuesToJson(const FCurveTypeSpec& TypeSpec, const TArray<float>& Values)
{
	if (TypeSpec.InputType == TEXT("float"))
	{
		return MakeShared<FJsonValueNumber>(Values[0]);
	}
	TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
	for (int32 Index = 0; Index < TypeSpec.Channels.Num(); ++Index)
	{
		Object->SetNumberField(TypeSpec.Channels[Index], Values[Index]);
	}
	return MakeShared<FJsonValueObject>(Object);
}

TSharedRef<FJsonObject> KeyRequestToJson(const FCurveTypeSpec& TypeSpec, const FCurveKeyRequest& Key)
{
	TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
	Object->SetNumberField(TEXT("time"), Key.Time);
	Object->SetField(TEXT("value"), ValuesToJson(TypeSpec, Key.Values));
	Object->SetStringField(TEXT("interp"), Key.InterpName);
	return Object;
}

bool FindExistingCurveDataInterface(
	UNiagaraSystem& System,
	const FResolvedModule& Target,
	UNiagaraNodeFunctionCall& CurveNode,
	const FCurveTypeSpec& TypeSpec,
	FNiagaraVariable& OutCurveInput,
	UNiagaraDataInterfaceCurveBase*& OutDataInterface,
	FString& OutError)
{
	if (!FindCurveDataInterfaceInput(
		System, Target, CurveNode, TypeSpec.DataInterfaceClass, OutCurveInput, OutError))
	{
		return false;
	}

	const FNiagaraParameterHandle CurveAliasedHandle =
		FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(
			OutCurveInput.GetName(), FName(*CurveNode.GetFunctionName()));
	const UEdGraphPin* CurveOverridePin = FindStackFunctionInputOverridePin(
		CurveNode, CurveAliasedHandle.GetParameterHandleString());
	if (!CurveOverridePin)
	{
		OutError = TEXT("the curve dynamic input has no data-interface override pin");
		return false;
	}

	for (UEdGraphPin* LinkedTo : CurveOverridePin->LinkedTo)
	{
		UEdGraphNode* OwningNode = LinkedTo ? LinkedTo->GetOwningNode() : nullptr;
		UNiagaraDataInterfaceCurveBase* Candidate = OwningNode
			? Cast<UNiagaraDataInterfaceCurveBase>(
				VFXForgeNiagaraStackAccess::FindInputNodeDataInterface(*OwningNode))
			: nullptr;
		if (Candidate && Candidate->IsA(TypeSpec.DataInterfaceClass))
		{
			OutDataInterface = Candidate;
			return true;
		}
	}

	OutError = TEXT("the curve dynamic input has no live data interface of the expected type");
	return false;
}

TSharedRef<FJsonObject> RichKeyToJson(const FRichCurveKey& Key)
{
	TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
	Object->SetNumberField(TEXT("time"), Key.Time);
	Object->SetNumberField(TEXT("value"), Key.Value);
	Object->SetStringField(TEXT("interp"), InterpModeName(Key.InterpMode));
	return Object;
}

/** Undoes the transaction that is still open and recompiles, matching the graph-mutation tools. */
bool UndoLastEdit(UNiagaraSystem& System)
{
	if (!GEditor || !GEditor->UndoTransaction())
	{
		return false;
	}
	System.RequestCompile(false, nullptr, nullptr);
	System.WaitForCompilationComplete(false, false);
	return true;
}
} // namespace

const TCHAR* FVFXForgeNiagaraCurveInputOperations::GetFloatCurveDynamicInputPath()
{
	return TEXT("/Niagara/DynamicInputs/ValueFromCurve/FloatFromCurve.FloatFromCurve");
}

const TArray<FString>& FVFXForgeNiagaraCurveInputOperations::GetSupportedInputTypes()
{
	static const TArray<FString> Types = {
		TEXT("float"), TEXT("vec2"), TEXT("vec3"), TEXT("vec4"), TEXT("color")
	};
	return Types;
}

int32 FVFXForgeNiagaraCurveInputOperations::GetMaxKeyCount()
{
	return 64;
}

bool FVFXForgeNiagaraCurveInputOperations::SetModuleInputCurve(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult,
	TFunction<bool(FString& OutErrorCode, FString& OutErrorMessage)>* OutPostCompileVerify,
	bool* bOutRequiresForceCompile)
{
	if (!IsInGameThread())
	{
		OutResult = CIError(
			TEXT("GAME_THREAD_REQUIRED"),
			TEXT("Niagara curve input edits must execute on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = CIError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}

	FString AssetPath, EmitterName, StageLabel, ModuleName, InputName;
	if (!Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty()
		|| !Input->TryGetStringField(TEXT("emitter_name"), EmitterName) || EmitterName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("stage"), StageLabel) || StageLabel.IsEmpty()
		|| !Input->TryGetStringField(TEXT("module_name"), ModuleName) || ModuleName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("input_name"), InputName) || InputName.IsEmpty())
	{
		OutResult = CIError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("asset_path, emitter_name, stage, module_name and input_name are all required non-empty ")
			TEXT("strings. Use the names get_niagara_module_inputs reports."));
		return false;
	}

	// Required rather than defaulted, exactly as the other writers require it: whether an art iteration is
	// persisted is a decision the caller has to state.
	bool bSaveAsset = false;
	if (!Input->TryGetBoolField(TEXT("save_asset"), bSaveAsset))
	{
		OutResult = CIError(TEXT("INVALID_ARGUMENT"), TEXT("save_asset is required and must be a boolean."));
		return false;
	}

	FString RequestedInputType;
	Input->TryGetStringField(TEXT("input_type"), RequestedInputType);
	FCurveTypeSpec TypeSpec;
	if (!ResolveCurveType(RequestedInputType, TypeSpec))
	{
		OutResult = CIError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(
				TEXT("input_type must be one of: %s."),
				*FString::Join(GetSupportedInputTypes(), TEXT(", "))));
		return false;
	}

	TArray<FCurveKeyRequest> Keys;
	if (!ParseKeys(Input, TypeSpec, Keys, OutResult))
	{
		return false;
	}

	// The dynamic input script is loaded before anything is touched, so a missing engine asset is reported
	// without having modified the caller's system.
	UNiagaraScript* CurveDynamicInput = LoadObject<UNiagaraScript>(nullptr, TypeSpec.DynamicInputPath);
	if (!CurveDynamicInput)
	{
		OutResult = CIError(
			TEXT("DYNAMIC_INPUT_UNAVAILABLE"),
			FString::Printf(
				TEXT("The engine dynamic input %s could not be loaded, so a curve cannot be attached. The ")
				TEXT("Niagara plugin content has to be present."),
				TypeSpec.DynamicInputPath));
		return false;
	}

	FResolvedSystem Resolved;
	if (!ResolveSystemForEdit(AssetPath, Resolved, OutResult))
	{
		return false;
	}
	UNiagaraSystem* System = Resolved.System;
	UPackage* Package = Resolved.Package;

	FResolvedModule Target;
	if (!ResolveModule(*System, EmitterName, StageLabel, ModuleName, Target, OutResult))
	{
		return false;
	}

	FNiagaraVariable InputVariable;
	if (!FindWritableModuleInput(
		*System, Target, InputName, *TypeSpec.TypeDef, TypeSpec.InputType, InputVariable, OutResult))
	{
		return false;
	}

	const FNiagaraParameterHandle AliasedHandle = FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(
		InputVariable.GetName(),
		FName(*Target.ModuleNode->GetFunctionName()));

	// What is already on the input decides between rewriting and refusing. A curve from this same dynamic
	// input is ours to rewrite - re-applying a curve is how an artist iterates on a shape, and refusing
	// would make the tool usable exactly once per input. Anything else is authored intent that this tool
	// cannot put back once removed, so it refuses and leaves the graph alone.
	UNiagaraNodeFunctionCall* ExistingCurveNode = nullptr;
	if (const UEdGraphPin* ExistingOverridePin = FindStackFunctionInputOverridePin(
		*Target.ModuleNode,
		AliasedHandle.GetParameterHandleString()))
	{
		// Identified by comparing the called script against the loaded curve dynamic input, not by matching a
		// function name: a node the artist renamed is still the same dynamic input, and a node they named
		// FloatFromCurve is not necessarily one.
		for (UEdGraphPin* LinkedTo : ExistingOverridePin->LinkedTo)
		{
			UNiagaraNodeFunctionCall* CandidateNode = LinkedTo
				? Cast<UNiagaraNodeFunctionCall>(LinkedTo->GetOwningNode())
				: nullptr;
			if (CandidateNode && CandidateNode->FunctionScript == CurveDynamicInput)
			{
				ExistingCurveNode = CandidateNode;
				break;
			}
		}

		if (!ExistingCurveNode)
		{
			FString OverrideDetail;
			const FString OverrideSource = ClassifyOverride(*ExistingOverridePin, OverrideDetail);
			OutResult = CIError(
				TEXT("INPUT_HAS_OVERRIDE"),
				FString::Printf(
					TEXT("Input %s is already overridden in the stack by a %s (%s), which is not a %s ")
					TEXT("curve. This tool will not remove an existing override; clear it in the Niagara ")
					TEXT("editor first, or re-apply the curve it already has."),
					*InputName, *OverrideSource, *OverrideDetail, *TypeSpec.InputType));
			OutResult->SetStringField(TEXT("override_source"), OverrideSource);
			OutResult->SetStringField(TEXT("override_detail"), OverrideDetail);
			return false;
		}
	}

	const bool bReplacedExistingCurve = ExistingCurveNode != nullptr;

	// An override pin carries the input's script variable id, which is how the stack follows the input
	// through a rename. Reading it before the edit keeps the failure ahead of any mutation.
	const FGuid InputScriptVariableId = FindInputScriptVariableId(*Target.ModuleNode, InputVariable);

	const bool bDeferCompilation = (OutPostCompileVerify != nullptr);
	FScopedTransaction Transaction(LOCTEXT("SetNiagaraModuleInputCurve", "Set Niagara Module Input Curve"), !bDeferCompilation);
	System->Modify();

	FString ApplyError;
	UNiagaraDataInterfaceCurveBase* CurveDataInterface = nullptr;
	UNiagaraNodeFunctionCall* CurveNode = ExistingCurveNode;

	if (!CurveNode)
	{
		UEdGraphPin& OverridePin = FNiagaraStackGraphUtilities::GetOrCreateStackFunctionInputOverridePin(
			*Target.ModuleNode,
			AliasedHandle,
			*TypeSpec.TypeDef,
			InputScriptVariableId,
			FGuid());
		FNiagaraStackGraphUtilities::SetDynamicInputForFunctionInput(
			OverridePin,
			CurveDynamicInput,
			CurveNode,
			FGuid(),
			FString(),
			FGuid());
		if (!CurveNode)
		{
			ApplyError = TEXT("attaching the curve dynamic input produced no node");
		}
	}

	// The dynamic input owns the curve as one of its own inputs, reached the same way any module input is:
	// its aliased handle on its own override pin. Setting it here rather than relying on the script's
	// default matters - the default lives on the engine asset every system shares, so writing keys through
	// it would edit /Engine content and change unrelated effects.
	FNiagaraVariable CurveInputVariable;
	if (ApplyError.IsEmpty())
	{
		// CurveNode is non-null here: every path above that leaves it null also fills ApplyError. The finder
		// writes its own reason into ApplyError, so the return value needs no separate handling.
		FindCurveDataInterfaceInput(
			*System, Target, *CurveNode, TypeSpec.DataInterfaceClass, CurveInputVariable, ApplyError);
	}

	if (ApplyError.IsEmpty())
	{
		const FNiagaraParameterHandle CurveAliasedHandle =
			FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(
				CurveInputVariable.GetName(),
				FName(*CurveNode->GetFunctionName()));

		// On a re-apply the data interface is already there; reusing it keeps the artist's own curve object
		// and its settings rather than swapping in a fresh one.
		if (const UEdGraphPin* CurveOverridePin = FindStackFunctionInputOverridePin(
			*CurveNode,
			CurveAliasedHandle.GetParameterHandleString()))
		{
			for (UEdGraphPin* LinkedTo : CurveOverridePin->LinkedTo)
			{
				UEdGraphNode* OwningNode = LinkedTo ? LinkedTo->GetOwningNode() : nullptr;
				if (!OwningNode)
				{
					continue;
				}
				// The reference the node reads, not merely a curve it owns. An input node keeps the data
				// interface it was constructed with alongside the named one that replaced it, so taking the
				// first curve found among its owned objects can land on that orphan - and writing keys there
				// produces a reported success on a curve the simulation never samples.
				CurveDataInterface = Cast<UNiagaraDataInterfaceCurveBase>(
					VFXForgeNiagaraStackAccess::FindInputNodeDataInterface(*OwningNode));
				if (CurveDataInterface && CurveDataInterface->IsA(TypeSpec.DataInterfaceClass))
				{
					break;
				}
				CurveDataInterface = nullptr;
			}
		}

		if (!CurveDataInterface)
		{
			UEdGraphPin& CurveOverridePin = FNiagaraStackGraphUtilities::GetOrCreateStackFunctionInputOverridePin(
				*CurveNode,
				CurveAliasedHandle,
				CurveInputVariable.GetType(),
				FindInputScriptVariableId(*CurveNode, CurveInputVariable),
				FGuid());
			UNiagaraDataInterface* NewDataInterface = nullptr;
			FNiagaraStackGraphUtilities::SetDataInterfaceValueForFunctionInput(
				CurveOverridePin,
				TypeSpec.DataInterfaceClass,
				CurveInputVariable.GetName().ToString(),
				NewDataInterface,
				FGuid());
			CurveDataInterface = Cast<UNiagaraDataInterfaceCurveBase>(NewDataInterface);
			if (!CurveDataInterface)
			{
				ApplyError = TEXT("creating the curve data interface for the dynamic input produced nothing");
			}
		}
	}

	if (!ApplyError.IsEmpty())
	{
		if (!bDeferCompilation)
		{
			Transaction.Cancel();
		}
		OutResult = CIError(
			TEXT("APPLY_FAILED"),
			FString::Printf(
				TEXT("Driving %s from a curve failed: %s. The asset was left as it was found."),
				*InputName, *ApplyError));
		return false;
	}

	CurveDataInterface->Modify();
	TArray<FCurveChannelRef> CurveChannels;
	if (!GetCurveChannels(*CurveDataInterface, CurveChannels) || CurveChannels.Num() != TypeSpec.Channels.Num())
	{
		if (!bDeferCompilation)
		{
			Transaction.Cancel();
		}
		OutResult = CIError(TEXT("APPLY_FAILED"), TEXT("The curve data interface exposed an unexpected channel layout."));
		return false;
	}
	ApplyKeysToCurves(Keys, CurveChannels);

	// The GPU samples a baked lookup table rather than the key list, so a curve whose LUT was not rebuilt
	// animates on CPU sims and stays flat on GPU ones.
	CurveDataInterface->UpdateLUT();
	if (bOutRequiresForceCompile)
	{
		*bOutRequiresForceCompile = bReplacedExistingCurve;
	}

	int32 PersistedKeyCount = Keys.Num();
	bool bSaved = false;
	if (bDeferCompilation)
	{
		TWeakObjectPtr<UNiagaraDataInterfaceCurveBase> WeakCurveDI(CurveDataInterface);
		const int32 ExpectedKeyCount = Keys.Num();
		const int32 ExpectedChannelCount = TypeSpec.Channels.Num();
		const FString InputNameCopy = InputName;
		*OutPostCompileVerify = [WeakCurveDI, ExpectedKeyCount, ExpectedChannelCount, InputNameCopy](FString& OutCode, FString& OutMessage) -> bool
		{
			UNiagaraDataInterfaceCurveBase* LiveDI = WeakCurveDI.Get();
			TArray<FCurveChannelRef> PostChannels;
			if (!LiveDI || !GetCurveChannels(*LiveDI, PostChannels) || PostChannels.Num() != ExpectedChannelCount)
			{
				OutCode = TEXT("VALUE_NOT_PERSISTED");
				OutMessage = FString::Printf(TEXT("The curve data interface on %s did not survive batch compilation."), *InputNameCopy);
				return false;
			}
			for (const FCurveChannelRef& Channel : PostChannels)
			{
				if (!Channel.Curve || Channel.Curve->GetNumKeys() != ExpectedKeyCount)
				{
					const int32 ActualCount = Channel.Curve ? Channel.Curve->GetNumKeys() : 0;
					OutCode = TEXT("VALUE_NOT_PERSISTED");
					OutMessage = FString::Printf(
						TEXT("The curve on %s holds %d keys after batch compilation instead of %d."),
						*InputNameCopy, ActualCount, ExpectedKeyCount);
					return false;
				}
			}
			return true;
		};
	}
	else
	{
		// Reapplying keys does not add graph nodes. Force the public compile pipeline to refresh
		// executable DI copies instead of retaining the previous curve in a live component.
		System->RequestCompile(bReplacedExistingCurve, nullptr, nullptr);
		System->WaitForCompilationComplete(false, false);

		// Rollback from here on is an undo of the whole transaction, not a byte restore: the edit added nodes
		// and objects to the graph, which no snapshot of parameter data can put back.
		if (System->HasOutstandingCompilationRequests())
		{
			const bool bRolledBack = UndoLastEdit(*System);
			OutResult = CIError(
				TEXT("COMPILE_PENDING"),
				TEXT("Niagara compilation did not complete after the curve was applied."));
			OutResult->SetStringField(TEXT("compile_status"), TEXT("pending"));
			OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
			return false;
		}

		FString CompileErrorDetail;
		if (AnyCompileFailed(*System, Target.Scripts, CompileErrorDetail))
		{
			const bool bRolledBack = UndoLastEdit(*System);
			OutResult = CIError(
				TEXT("COMPILE_ERRORS"),
				FString::Printf(
					TEXT("Niagara compilation reported an error after the curve was applied (%s)."),
					*CompileErrorDetail));
			OutResult->SetStringField(TEXT("compile_status"), TEXT("compile_errors"));
			OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
			return false;
		}

		for (const FCurveChannelRef& Channel : CurveChannels)
		{
			if (!Channel.Curve || Channel.Curve->GetNumKeys() != Keys.Num())
			{
				PersistedKeyCount = Channel.Curve ? Channel.Curve->GetNumKeys() : 0;
				break;
			}
		}
		if (PersistedKeyCount != Keys.Num())
		{
			const bool bRolledBack = UndoLastEdit(*System);
			OutResult = CIError(
				TEXT("VALUE_NOT_PERSISTED"),
				FString::Printf(
					TEXT("The curve on %s holds %d keys after compilation instead of the %d written, so the ")
					TEXT("animation would not match the request."),
					*InputName, PersistedKeyCount, Keys.Num()));
			OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
			return false;
		}

		if (bSaveAsset)
		{
			TArray<UPackage*> ToSave;
			ToSave.Add(Package);
			bSaved = UEditorLoadingAndSavingUtils::SavePackages(ToSave, /*bOnlyDirty=*/false);
			if (!bSaved)
			{
				const bool bRolledBack = UndoLastEdit(*System);
				OutResult = CIError(
					TEXT("SAVE_FAILED"),
					TEXT("Saving the Niagara System package failed after the curve was applied."));
				OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
				return false;
			}
		}
	}

	TArray<TSharedPtr<FJsonValue>> AppliedKeys;
	AppliedKeys.Reserve(Keys.Num());
	for (const FCurveKeyRequest& Key : Keys)
	{
		AppliedKeys.Add(MakeShared<FJsonValueObject>(KeyRequestToJson(TypeSpec, Key)));
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), System->GetPathName());
	OutResult->SetStringField(TEXT("emitter_name"), Target.EmitterDisplayName);
	OutResult->SetStringField(TEXT("unique_emitter_name"), Target.EmitterUniqueName);
	OutResult->SetStringField(TEXT("stage"), Target.Stage.Label);
	OutResult->SetStringField(TEXT("module_name"), Target.ModuleNode->GetFunctionName());
	OutResult->SetStringField(TEXT("input_name"), InputVariable.GetName().ToString());
	OutResult->SetStringField(TEXT("aliased_name"), AliasedHandle.GetParameterHandleString().ToString());
	OutResult->SetStringField(TEXT("input_type"), TypeSpec.InputType);
	OutResult->SetStringField(TEXT("dynamic_input"), CurveNode->GetFunctionName());
	OutResult->SetStringField(TEXT("dynamic_input_script"), TypeSpec.DynamicInputPath);
	OutResult->SetStringField(TEXT("curve_input_name"), CurveInputVariable.GetName().ToString());
	OutResult->SetArrayField(TEXT("applied_keys"), AppliedKeys);
	OutResult->SetNumberField(TEXT("key_count"), PersistedKeyCount);
	OutResult->SetBoolField(TEXT("replaced_existing_curve"), bReplacedExistingCurve);
	OutResult->SetStringField(TEXT("compile_status"), bDeferCompilation ? TEXT("deferred_to_batch") : TEXT("compiled"));
	OutResult->SetBoolField(TEXT("saved"), !bDeferCompilation && bSaved);
	OutResult->SetBoolField(TEXT("package_dirty"), Package->IsDirty());
	return true;
}

bool FVFXForgeNiagaraCurveInputOperations::GetModuleInputCurve(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = CIError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara curve reads must execute on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = CIError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}

	FString AssetPath, EmitterName, StageLabel, ModuleName, InputName, RequestedInputType;
	if (!Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty()
		|| !Input->TryGetStringField(TEXT("emitter_name"), EmitterName) || EmitterName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("stage"), StageLabel) || StageLabel.IsEmpty()
		|| !Input->TryGetStringField(TEXT("module_name"), ModuleName) || ModuleName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("input_name"), InputName) || InputName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("input_type"), RequestedInputType) || RequestedInputType.IsEmpty())
	{
		OutResult = CIError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("asset_path, emitter_name, stage, module_name, input_name and input_type are required."));
		return false;
	}

	FCurveTypeSpec TypeSpec;
	if (!ResolveCurveType(RequestedInputType, TypeSpec))
	{
		OutResult = CIError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(
				TEXT("input_type must be one of: %s."),
				*FString::Join(GetSupportedInputTypes(), TEXT(", "))));
		return false;
	}

	UNiagaraScript* CurveDynamicInput = LoadObject<UNiagaraScript>(nullptr, TypeSpec.DynamicInputPath);
	if (!CurveDynamicInput)
	{
		OutResult = CIError(TEXT("DYNAMIC_INPUT_UNAVAILABLE"), TEXT("The matching engine curve dynamic input could not be loaded."));
		return false;
	}
	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *AssetPath);
	if (!System)
	{
		OutResult = CIError(TEXT("ASSET_NOT_FOUND"), FString::Printf(TEXT("Could not load UNiagaraSystem at: %s"), *AssetPath));
		return false;
	}

	FResolvedModule Target;
	if (!ResolveModule(*System, EmitterName, StageLabel, ModuleName, Target, OutResult))
	{
		return false;
	}
	FNiagaraVariable InputVariable;
	if (!FindWritableModuleInput(
		*System, Target, InputName, *TypeSpec.TypeDef, TypeSpec.InputType, InputVariable, OutResult))
	{
		return false;
	}

	const FNiagaraParameterHandle AliasedHandle = FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(
		InputVariable.GetName(), FName(*Target.ModuleNode->GetFunctionName()));
	const UEdGraphPin* OverridePin = FindStackFunctionInputOverridePin(
		*Target.ModuleNode, AliasedHandle.GetParameterHandleString());
	if (!OverridePin)
	{
		OutResult = CIError(TEXT("CURVE_NOT_FOUND"), FString::Printf(TEXT("Input %s has no curve override."), *InputName));
		return false;
	}

	UNiagaraNodeFunctionCall* CurveNode = nullptr;
	for (UEdGraphPin* LinkedTo : OverridePin->LinkedTo)
	{
		UNiagaraNodeFunctionCall* Candidate = LinkedTo
			? Cast<UNiagaraNodeFunctionCall>(LinkedTo->GetOwningNode())
			: nullptr;
		if (Candidate && Candidate->FunctionScript == CurveDynamicInput)
		{
			CurveNode = Candidate;
			break;
		}
	}
	if (!CurveNode)
	{
		FString OverrideDetail;
		const FString OverrideSource = ClassifyOverride(*OverridePin, OverrideDetail);
		OutResult = CIError(
			TEXT("CURVE_NOT_FOUND"),
			FString::Printf(TEXT("Input %s is driven by %s (%s), not the requested %s curve."),
				*InputName, *OverrideSource, *OverrideDetail, *TypeSpec.InputType));
		OutResult->SetStringField(TEXT("override_source"), OverrideSource);
		OutResult->SetStringField(TEXT("override_detail"), OverrideDetail);
		return false;
	}

	FNiagaraVariable CurveInputVariable;
	UNiagaraDataInterfaceCurveBase* CurveDataInterface = nullptr;
	FString CurveError;
	if (!FindExistingCurveDataInterface(
		*System, Target, *CurveNode, TypeSpec, CurveInputVariable, CurveDataInterface, CurveError))
	{
		OutResult = CIError(TEXT("CURVE_DATA_UNAVAILABLE"), CurveError);
		return false;
	}

	TArray<FCurveChannelRef> Channels;
	if (!GetCurveChannels(*CurveDataInterface, Channels) || Channels.Num() != TypeSpec.Channels.Num())
	{
		OutResult = CIError(TEXT("CURVE_DATA_UNAVAILABLE"), TEXT("The curve channel layout does not match input_type."));
		return false;
	}

	TArray<TSharedPtr<FJsonValue>> ChannelValues;
	for (const FCurveChannelRef& Channel : Channels)
	{
		TArray<TSharedPtr<FJsonValue>> KeyValues;
		for (const FRichCurveKey& Key : Channel.Curve->GetConstRefOfKeys())
		{
			KeyValues.Add(MakeShared<FJsonValueObject>(RichKeyToJson(Key)));
		}
		TSharedRef<FJsonObject> ChannelObject = MakeShared<FJsonObject>();
		ChannelObject->SetStringField(TEXT("name"), Channel.Name);
		ChannelObject->SetNumberField(TEXT("key_count"), KeyValues.Num());
		ChannelObject->SetArrayField(TEXT("keys"), KeyValues);
		ChannelValues.Add(MakeShared<FJsonValueObject>(ChannelObject));
	}

	bool bKeysAligned = !Channels.IsEmpty();
	const TArray<FRichCurveKey>& FirstKeys = Channels[0].Curve->GetConstRefOfKeys();
	for (int32 ChannelIndex = 1; bKeysAligned && ChannelIndex < Channels.Num(); ++ChannelIndex)
	{
		const TArray<FRichCurveKey>& OtherKeys = Channels[ChannelIndex].Curve->GetConstRefOfKeys();
		if (OtherKeys.Num() != FirstKeys.Num())
		{
			bKeysAligned = false;
			break;
		}
		for (int32 KeyIndex = 0; KeyIndex < FirstKeys.Num(); ++KeyIndex)
		{
			if (!FMath::IsNearlyEqual(OtherKeys[KeyIndex].Time, FirstKeys[KeyIndex].Time)
				|| OtherKeys[KeyIndex].InterpMode != FirstKeys[KeyIndex].InterpMode)
			{
				bKeysAligned = false;
				break;
			}
		}
	}

	TArray<TSharedPtr<FJsonValue>> AlignedKeys;
	if (bKeysAligned)
	{
		for (int32 KeyIndex = 0; KeyIndex < FirstKeys.Num(); ++KeyIndex)
		{
			FCurveKeyRequest Key;
			Key.Time = FirstKeys[KeyIndex].Time;
			Key.InterpMode = FirstKeys[KeyIndex].InterpMode;
			Key.InterpName = InterpModeName(Key.InterpMode);
			for (const FCurveChannelRef& Channel : Channels)
			{
				Key.Values.Add(Channel.Curve->GetConstRefOfKeys()[KeyIndex].Value);
			}
			AlignedKeys.Add(MakeShared<FJsonValueObject>(KeyRequestToJson(TypeSpec, Key)));
		}
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), System->GetPathName());
	OutResult->SetStringField(TEXT("emitter_name"), Target.EmitterDisplayName);
	OutResult->SetStringField(TEXT("unique_emitter_name"), Target.EmitterUniqueName);
	OutResult->SetStringField(TEXT("stage"), Target.Stage.Label);
	OutResult->SetStringField(TEXT("module_name"), Target.ModuleNode->GetFunctionName());
	OutResult->SetStringField(TEXT("input_name"), InputVariable.GetName().ToString());
	OutResult->SetStringField(TEXT("input_type"), TypeSpec.InputType);
	OutResult->SetStringField(TEXT("dynamic_input"), CurveNode->GetFunctionName());
	OutResult->SetStringField(TEXT("dynamic_input_script"), TypeSpec.DynamicInputPath);
	OutResult->SetStringField(TEXT("curve_input_name"), CurveInputVariable.GetName().ToString());
	OutResult->SetArrayField(TEXT("channels"), ChannelValues);
	OutResult->SetBoolField(TEXT("keys_aligned"), bKeysAligned);
	OutResult->SetArrayField(TEXT("keys"), AlignedKeys);
	OutResult->SetNumberField(TEXT("key_count"), bKeysAligned ? AlignedKeys.Num() : 0);
	return true;
}



namespace
{
struct FLocatedCurve
{
    FString Id, Path;
    UNiagaraDataInterfaceCurveBase* Data = nullptr;
};

bool ResolveCurveScope(const TSharedPtr<FJsonObject>& Input, UNiagaraSystem*& System, FResolvedModule& Target, TSharedPtr<FJsonObject>& Out)
{
    FString Asset, Emitter, Stage, Module;
    if (!IsInGameThread() || !Input || !Input->TryGetStringField(TEXT("asset_path"), Asset)
        || !Input->TryGetStringField(TEXT("emitter_name"), Emitter) || !Input->TryGetStringField(TEXT("stage"), Stage)
        || !Input->TryGetStringField(TEXT("module_name"), Module))
    { Out = CIError(TEXT("INVALID_ARGUMENT"), TEXT("Game thread and asset_path, emitter_name, stage, module_name are required.")); return false; }
    System = LoadObject<UNiagaraSystem>(nullptr, *Asset);
    if (!System) { Out = CIError(TEXT("ASSET_NOT_FOUND"), TEXT("Niagara system was not found.")); return false; }
    return ResolveModule(*System, Emitter, Stage, Module, Target, Out);
}

bool LocateCurves(UNiagaraSystem& System, const FResolvedModule& Target, TArray<FLocatedCurve>& Curves)
{
    TSet<UNiagaraNodeFunctionCall*> Seen;
    bool Complete = true;
    const FCompileConstantResolver Resolver = Target.Emitter.Emitter
        ? FCompileConstantResolver(Target.Emitter, Target.Stage.Usage) : FCompileConstantResolver(&System, Target.Stage.Usage);
    TFunction<void(UNiagaraNodeFunctionCall*, FString, int32)> Walk = [&](UNiagaraNodeFunctionCall* Node, FString Path, int32 Depth)
    {
        if (!Node || Seen.Contains(Node)) return;
        if (Depth > 16 || Seen.Num() >= 256) { Complete = false; return; }
        Seen.Add(Node);
        TArray<FNiagaraVariable> Inputs; TSet<FNiagaraVariable> Hidden;
        FNiagaraStackGraphUtilities::GetStackFunctionInputs(*Node, Inputs, Hidden, Resolver,
            FNiagaraStackGraphUtilities::ENiagaraGetStackFunctionInputPinsOptions::AllInputs, true);
        for (const auto& Variable : Inputs)
        {
            const auto Alias = FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(Variable.GetName(), FName(*Node->GetFunctionName()));
            const auto* Pin = FindStackFunctionInputOverridePin(*Node, Alias.GetParameterHandleString());
            if (!Pin) continue;
            for (const auto* Link : Pin->LinkedTo)
            {
                if (!Link) continue;
                auto* Owner = Link->GetOwningNode();
                if (!Owner || Owner->GetGraph() != Target.ModuleNode->GetGraph()) continue;
                const FString ChildPath = Path / Variable.GetName().ToString();
                if (auto* Curve = Cast<UNiagaraDataInterfaceCurveBase>(VFXForgeNiagaraStackAccess::FindInputNodeDataInterface(*Owner)))
                {
                    const FString Id = Node->NodeGuid.ToString(EGuidFormats::DigitsWithHyphens) + TEXT(":") + Variable.GetName().ToString();
                    if (!Curves.ContainsByPredicate([&](const FLocatedCurve& C) { return C.Id == Id; })) Curves.Add({Id, ChildPath, Curve});
                }
                else if (auto* Child = Cast<UNiagaraNodeFunctionCall>(Owner)) Walk(Child, ChildPath / Child->GetFunctionName(), Depth + 1);
            }
        }
    };
    Walk(Target.ModuleNode, Target.ModuleNode->GetFunctionName(), 0);
    return Complete;
}

TSharedRef<FJsonObject> FlatCurveJson(const FLocatedCurve& Located, UNiagaraSystem& System)
{
    auto Row = MakeShared<FJsonObject>();
    Row->SetStringField(TEXT("curve_id"), Located.Id); Row->SetStringField(TEXT("curve_path"), Located.Path);
    Row->SetStringField(TEXT("class"), Located.Data->GetClass()->GetName());
    Row->SetBoolField(TEXT("writable"), Located.Data->IsIn(&System) && !Located.Data->CurveAsset);
    TArray<FCurveChannelRef> Channels; GetCurveChannels(*Located.Data, Channels);
    TArray<TSharedPtr<FJsonValue>> Values;
    for (const auto& Channel : Channels)
    {
        auto C = MakeShared<FJsonObject>(); C->SetStringField(TEXT("name"), Channel.Name);
        TArray<TSharedPtr<FJsonValue>> Keys;
        for (const auto& Key : Channel.Curve->GetConstRefOfKeys()) Keys.Add(MakeShared<FJsonValueObject>(RichKeyToJson(Key)));
        C->SetArrayField(TEXT("keys"), Keys); Values.Add(MakeShared<FJsonValueObject>(C));
    }
    Row->SetArrayField(TEXT("channels"), Values); return Row;
}
}

bool FVFXForgeNiagaraCurveInputOperations::GetCurveData(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Out)
{
    UNiagaraSystem* System = nullptr; FResolvedModule Target;
    if (!ResolveCurveScope(Input, System, Target, Out)) return false;
    TArray<FLocatedCurve> Curves; const bool Complete = LocateCurves(*System, Target, Curves);
    Out = MakeShared<FJsonObject>(); Out->SetBoolField(TEXT("success"), true); Out->SetBoolField(TEXT("complete"), Complete);
    Out->SetStringField(TEXT("scope"), TEXT("Reachable authored curve DI overrides, including nested dynamic inputs; shared script defaults are excluded."));
    TArray<TSharedPtr<FJsonValue>> Rows;
    for (const auto& C : Curves) Rows.Add(MakeShared<FJsonValueObject>(FlatCurveJson(C, *System)));
    Out->SetArrayField(TEXT("curves"), Rows); return true;
}

bool FVFXForgeNiagaraCurveInputOperations::SetCurveKeys(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Out)
{
    UNiagaraSystem* System = nullptr; FResolvedModule Target;
    if (!ResolveCurveScope(Input, System, Target, Out)) return false;
    bool Save = false; FString Id;
    const TArray<TSharedPtr<FJsonValue>>* Requested = nullptr;
    if (!Input->TryGetBoolField(TEXT("save_asset"), Save) || !Input->TryGetStringField(TEXT("curve_id"), Id)
        || !Input->TryGetArrayField(TEXT("channels"), Requested) || Requested->IsEmpty() || Requested->Num() > 4)
    { Out = CIError(TEXT("INVALID_ARGUMENT"), TEXT("curve_id, save_asset and 1-4 named channels are required.")); return false; }
    FResolvedSystem Resolved;
    if (!ResolveSystemForEdit(System->GetPathName(), Resolved, Out)) return false;
    if (GEditor && GEditor->IsTransactionActive()) { Out = CIError(TEXT("EDITOR_BUSY"), TEXT("An artist transaction is active.")); return false; }
    if (Save && System->GetOutermost()->IsDirty()) { Out = CIError(TEXT("DIRTY_PACKAGE_SAVE"), TEXT("Use save_asset=false to preserve existing unsaved work.")); return false; }
    TArray<FLocatedCurve> Curves;
    if (!LocateCurves(*System, Target, Curves)) { Out = CIError(TEXT("CURVE_TRAVERSAL_LIMIT"), TEXT("Curve traversal exceeded its bounded scope.")); return false; }
    auto* Located = Curves.FindByPredicate([&](const FLocatedCurve& C) { return C.Id == Id; });
    if (!Located) { Out = CIError(TEXT("CURVE_NOT_FOUND"), TEXT("Use an exact curve_id returned for this module by get_niagara_curve_data.")); return false; }
    if (!Located->Data->IsIn(System) || Located->Data->CurveAsset)
    { Out = CIError(TEXT("SHARED_CURVE_REFUSED"), TEXT("Shared/default/external curve assets cannot be changed by this helper.")); return false; }
    TArray<FCurveChannelRef> Channels;
    if (!GetCurveChannels(*Located->Data, Channels))
    { Out = CIError(TEXT("CURVE_TYPE_UNSUPPORTED"), TEXT("This curve DI does not expose supported float/vector/color channels.")); return false; }
    TMap<FString, FRichCurve> Replacements;
    for (const auto& Value : *Requested)
    {
        const TSharedPtr<FJsonObject>* Object = nullptr; FString Name;
        const TArray<TSharedPtr<FJsonValue>>* Keys = nullptr;
        if (!Value || !Value->TryGetObject(Object) || !(*Object)->TryGetStringField(TEXT("name"), Name)
            || !(*Object)->TryGetArrayField(TEXT("keys"), Keys) || Keys->IsEmpty() || Keys->Num() > 256
            || Replacements.Contains(Name) || !Channels.ContainsByPredicate([&](const FCurveChannelRef& C) { return C.Name == Name; }))
        { Out = CIError(TEXT("INVALID_CHANNEL"), TEXT("Use unique exact channel names and 1-256 keys per channel.")); return false; }
        FRichCurve Curve; float Previous = -TNumericLimits<float>::Max();
        for (const auto& KeyValue : *Keys)
        {
            const TSharedPtr<FJsonObject>* K = nullptr; double Time = 0, Number = 0; FString Interp = TEXT("linear");
            if (!KeyValue || !KeyValue->TryGetObject(K) || !(*K)->TryGetNumberField(TEXT("time"), Time)
                || !(*K)->TryGetNumberField(TEXT("value"), Number) || !FMath::IsFinite(Time) || !FMath::IsFinite(Number)
                || !FMath::IsFinite(static_cast<float>(Time)) || !FMath::IsFinite(static_cast<float>(Number)) || static_cast<float>(Time) <= Previous)
            { Out = CIError(TEXT("INVALID_KEYS"), TEXT("Keys require finite float-range time/value and strictly increasing float times.")); return false; }
            if ((*K)->HasField(TEXT("interp")) && !(*K)->TryGetStringField(TEXT("interp"), Interp))
            { Out = CIError(TEXT("INVALID_KEYS"), TEXT("interp must be a string.")); return false; }
            ERichCurveInterpMode Mode = Interp == TEXT("constant") ? RCIM_Constant : Interp == TEXT("cubic") ? RCIM_Cubic : RCIM_Linear;
            if (Interp != TEXT("constant") && Interp != TEXT("cubic") && Interp != TEXT("linear")) { Out = CIError(TEXT("INVALID_KEYS"), TEXT("interp must be linear, cubic or constant.")); return false; }
            const auto Handle = Curve.AddKey(static_cast<float>(Time), static_cast<float>(Number)); Curve.SetKeyInterpMode(Handle, Mode);
            Previous = static_cast<float>(Time);
        }
        Curve.AutoSetTangents(); Replacements.Add(Name, Curve);
    }
    const bool DirtyBefore = System->GetOutermost()->IsDirty();
    TMap<FString, FRichCurve> Before;
    for (const auto& C : Channels) Before.Add(C.Name, *C.Curve);
    FScopedTransaction Transaction(LOCTEXT("SetNestedCurveKeys", "Set Niagara Curve Keys"));
    Located->Data->Modify(); System->Modify();
    auto Rollback = [&]()
    {
        for (const auto& C : Channels) *C.Curve = Before[C.Name];
        Located->Data->UpdateLUT(); Transaction.Cancel();
        System->RequestCompile(true, nullptr, nullptr); System->WaitForCompilationComplete(false, false);
        System->GetOutermost()->SetDirtyFlag(DirtyBefore);
    };
    for (const auto& C : Channels) if (const auto* Replacement = Replacements.Find(C.Name))
    {
        // Preserve extrapolation and default values while replacing requested keys.
        const auto Pre = C.Curve->PreInfinityExtrap, Post = C.Curve->PostInfinityExtrap;
        const float Default = C.Curve->GetDefaultValue();
        *C.Curve = *Replacement; C.Curve->PreInfinityExtrap = Pre; C.Curve->PostInfinityExtrap = Post; C.Curve->SetDefaultValue(Default);
    }
    TMap<FString, FRichCurve> Intended;
    for (const auto& C : Channels) Intended.Add(C.Name, *C.Curve);
    Located->Data->UpdateLUT(); System->MarkPackageDirty();
    System->RequestCompile(true, nullptr, nullptr); System->WaitForCompilationComplete(false, false);
    FString Error;
    if (System->HasOutstandingCompilationRequests() || AnyCompileFailed(*System, Target.Scripts, Error))
    { Rollback(); Out = CIError(TEXT("COMPILE_ERRORS"), Error); return false; }
    for (const auto& C : Channels) if (*C.Curve != Intended[C.Name])
    { Rollback(); Out = CIError(TEXT("VALUE_NOT_PERSISTED"), TEXT("Curve readback changed during compile; previous channels restored.")); return false; }
    if (Save && !UEditorLoadingAndSavingUtils::SavePackages({System->GetOutermost()}, false))
    { Rollback(); Out = CIError(TEXT("SAVE_FAILED"), TEXT("Curve keys restored after save failure.")); return false; }
    Out = FlatCurveJson(*Located, *System); Out->SetBoolField(TEXT("success"), true); Out->SetBoolField(TEXT("saved"), Save);
    Out->SetBoolField(TEXT("sampling_input_preserved"), true); return true;
}

void FVFXForgeNiagaraCurveInputOperations::RegisterCurveHelpers(FVFXForgeToolRegistry& Registry)
{
    for (bool Write : {false, true})
    {
        FVFXForgeToolDefinition Tool; Tool.ToolsetName = TEXT("Niagara");
        Tool.Name = Write ? TEXT("set_niagara_curve_keys") : TEXT("get_niagara_curve_data");
        Tool.Description = Write ? TEXT("Replace keys on named channels of an existing nested, system-owned curve DI. Obtain curve_id from get_niagara_curve_data. Preserves sampling/index links, other channels, graph structure, external assets and extrapolation. Cubic uses auto tangents. Requires closed Niagara tab.")
            : TEXT("Read flat channels/keys for reachable authored Float/Vector2D/Vector/Vector4/Color curve DI overrides in a module, including nested dynamic inputs. Returns exact curve_id for set_niagara_curve_keys; does not modify or enumerate shared script defaults.");
        Tool.InputSchema = MakeShared<FJsonObject>(); Tool.InputSchema->SetStringField(TEXT("type"), TEXT("object"));
        Tool.InputSchema->SetBoolField(TEXT("additionalProperties"), false);
        auto Props = MakeShared<FJsonObject>(); TArray<TSharedPtr<FJsonValue>> Required;
        for (const TCHAR* Field : {TEXT("asset_path"), TEXT("emitter_name"), TEXT("stage"), TEXT("module_name")})
        { auto P = MakeShared<FJsonObject>(); P->SetStringField(TEXT("type"), TEXT("string")); Props->SetObjectField(Field, P); Required.Add(MakeShared<FJsonValueString>(Field)); }
        if (Write)
        {
            auto Id = MakeShared<FJsonObject>(); Id->SetStringField(TEXT("type"), TEXT("string")); Props->SetObjectField(TEXT("curve_id"), Id);
            auto Save = MakeShared<FJsonObject>(); Save->SetStringField(TEXT("type"), TEXT("boolean")); Props->SetObjectField(TEXT("save_asset"), Save);
            auto Channels = MakeShared<FJsonObject>(); Channels->SetStringField(TEXT("type"), TEXT("array"));
            Channels->SetStringField(TEXT("description"), TEXT("[{name: x|y|z|w|r|g|b|a|value, keys:[{time:number,value:number,interp:linear|cubic|constant}]}]. Only supplied channels are replaced.")); Props->SetObjectField(TEXT("channels"), Channels);
            for (const TCHAR* Field : {TEXT("curve_id"), TEXT("save_asset"), TEXT("channels")}) Required.Add(MakeShared<FJsonValueString>(Field));
        }
        Tool.InputSchema->SetObjectField(TEXT("properties"), Props); Tool.InputSchema->SetArrayField(TEXT("required"), Required);
        Tool.Execute = FVFXForgeToolExecute::CreateStatic(Write ? &SetCurveKeys : &GetCurveData);
        Tool.bRequiresKnowledgeGate = Write;
        FString Error; Registry.RegisterTool(Tool, Error);
    }
}
#undef LOCTEXT_NAMESPACE
