#include "VFXForgeNiagaraModuleInputOperations.h"
#include "VFXForgeNiagaraInputGuard.h"

#include "VFXForgeNiagaraModuleTarget.h"
#include "VFXForgeNiagaraStackAccess.h"
#include "VFXForgeNiagaraValueCodec.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_Niagara.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "NiagaraCommon.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraParameterMapHistory.h"
#include "NiagaraParameterStore.h"
#include "NiagaraScript.h"
#include "NiagaraSystem.h"
#include "NiagaraTypes.h"
#include "ScopedTransaction.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/Package.h"
#include "ViewModels/Stack/NiagaraParameterHandle.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"

#define LOCTEXT_NAMESPACE "VFXForgeNiagaraModuleInput"

using VFXForgeNiagaraStackAccess::FindStackFunctionInputOverridePin;

// Target resolution, override classification and compile-status reading are shared with the curve writer;
// see VFXForgeNiagaraModuleTarget.h for why they live outside this file.
using VFXForgeNiagaraModuleTarget::AnyCompileFailed;
using VFXForgeNiagaraModuleTarget::ClassifyOverride;
using VFXForgeNiagaraModuleTarget::FResolvedModule;
using VFXForgeNiagaraModuleTarget::FResolvedSystem;
using VFXForgeNiagaraModuleTarget::MakeErrorObject;
using VFXForgeNiagaraModuleTarget::ResolveModule;
using VFXForgeNiagaraModuleTarget::ResolveSystemForEdit;
using VFXForgeNiagaraModuleTarget::ScriptCompileFailed;

namespace
{
/** Local alias keeping the many error sites in this file short. */
TSharedRef<FJsonObject> MIError(const FString& Code, const FString& Message)
{
	return MakeErrorObject(Code, Message);
}

bool ResolveEnumModuleInput(
	UNiagaraSystem& System,
	const FResolvedModule& Target,
	const FString& InputName,
	FNiagaraVariable& OutInputVariable,
	TSharedPtr<FJsonObject>& OutResult)
{
	TArray<FNiagaraVariable> Inputs;
	TSet<FNiagaraVariable> Hidden;
	FCompileConstantResolver Resolver = Target.Emitter.Emitter
		? FCompileConstantResolver(Target.Emitter, Target.Stage.Usage)
		: FCompileConstantResolver(&System, Target.Stage.Usage);
	FNiagaraStackGraphUtilities::GetStackFunctionInputs(
		*Target.ModuleNode,
		Inputs,
		Hidden,
		Resolver,
		FNiagaraStackGraphUtilities::ENiagaraGetStackFunctionInputPinsOptions::AllInputs,
		/*bIgnoreDisabled=*/true);
	VFXForgeNiagaraStackAccess::AppendStaticSwitchInputVariables(
		*Target.ModuleNode,
		Resolver,
		Inputs,
		Hidden);

	const FNiagaraVariable* NamedInput = nullptr;
	for (const FNiagaraVariable& Candidate : Inputs)
	{
		if (VFXForgeNiagaraModuleTarget::NamesEqual(InputName, Candidate.GetName().ToString()))
		{
			NamedInput = &Candidate;
			break;
		}
	}
	if (!NamedInput)
	{
		OutResult = MIError(
			TEXT("INPUT_NOT_FOUND"),
			FString::Printf(
				TEXT("Module %s declares no input named %s."),
				*Target.ModuleNode->GetFunctionName(),
				*InputName));
		return false;
	}
	if (!NamedInput->GetType().IsEnum())
	{
		OutResult = MIError(
			TEXT("INPUT_TYPE_MISMATCH"),
			FString::Printf(
				TEXT("Input %s is of Niagara type '%s', not enum. Use write_type from get_niagara_module_inputs."),
				*InputName,
				*NamedInput->GetType().GetName()));
		return false;
	}
	const FNiagaraParameterHandle Handle(NamedInput->GetName());
	const bool bDirectStaticSwitch = NamedInput->GetType().IsStatic()
		&& VFXForgeNiagaraStackAccess::FindStaticSwitchInputPin(
			*Target.ModuleNode,
			*NamedInput,
			Resolver) != nullptr;
	if (!Handle.IsModuleHandle() && !bDirectStaticSwitch)
	{
		OutResult = MIError(
			TEXT("INPUT_NOT_WRITABLE"),
			FString::Printf(
				TEXT("Input %s is in the %s namespace and is not a direct static-switch pin; only ")
				TEXT("Module.* values and verified static switches can be set."),
				*InputName,
				*Handle.GetNamespace().ToString()));
		return false;
	}

	OutInputVariable = *NamedInput;
	return true;
}

/**
 * Resolves a direct compile-time switch addressed as a JSON boolean.
 *
 * Niagara represents authored checkbox switches with either NiagaraBool or an int32 0/1 pin,
 * depending on how the module exposes the switch.  Both are direct graph pins, never ordinary
 * Module.* rapid-iteration inputs.  A missing direct switch is not an error here: the caller must
 * still be allowed to resolve an ordinary bool module input through the existing path.
 */
enum class EBoolStaticSwitchResolve : uint8
{
	NotFound,
	Resolved,
	Error
};

EBoolStaticSwitchResolve ResolveBoolStaticSwitchInput(
	UNiagaraSystem& System,
	const FResolvedModule& Target,
	const FString& InputName,
	FNiagaraVariable& OutInputVariable,
	TSharedPtr<FJsonObject>& OutResult)
{
	TArray<FNiagaraVariable> Inputs;
	TSet<FNiagaraVariable> Hidden;
	FCompileConstantResolver Resolver = Target.Emitter.Emitter
		? FCompileConstantResolver(Target.Emitter, Target.Stage.Usage)
		: FCompileConstantResolver(&System, Target.Stage.Usage);
	FNiagaraStackGraphUtilities::GetStackFunctionInputs(
		*Target.ModuleNode,
		Inputs,
		Hidden,
		Resolver,
		FNiagaraStackGraphUtilities::ENiagaraGetStackFunctionInputPinsOptions::AllInputs,
		/*bIgnoreDisabled=*/true);
	VFXForgeNiagaraStackAccess::AppendStaticSwitchInputVariables(
		*Target.ModuleNode,
		Resolver,
		Inputs,
		Hidden);

	const FNiagaraVariable* Match = nullptr;
	UEdGraphPin* MatchPin = nullptr;
	int32 MatchCount = 0;
	for (const FNiagaraVariable& Candidate : Inputs)
	{
		if (!VFXForgeNiagaraModuleTarget::NamesEqual(InputName, Candidate.GetName().ToString())
			|| !Candidate.GetType().IsStatic())
		{
			continue;
		}
		UEdGraphPin* CandidatePin = VFXForgeNiagaraStackAccess::FindStaticSwitchInputPin(
			*Target.ModuleNode,
			Candidate,
			Resolver);
		if (!CandidatePin)
		{
			continue;
		}
		++MatchCount;
		if (!Match)
		{
			Match = &Candidate;
			MatchPin = CandidatePin;
		}
	}

	if (MatchCount == 0)
	{
		return EBoolStaticSwitchResolve::NotFound;
	}
	if (MatchCount > 1)
	{
		OutResult = MIError(
			TEXT("AMBIGUOUS_INPUT"),
			FString::Printf(
				TEXT("Module %s exposes more than one static-switch pin named %s."),
				*Target.ModuleNode->GetFunctionName(),
				*InputName));
		return EBoolStaticSwitchResolve::Error;
	}

	const FNiagaraTypeDefinition StorageType = Match->GetType().RemoveStaticDef();
	bool bBooleanStorage = StorageType == FNiagaraTypeDefinition::GetBoolDef();
	if (StorageType == FNiagaraTypeDefinition::GetIntDef() && MatchPin)
	{
		const FNiagaraVariable CurrentPinValue = UEdGraphSchema_Niagara::PinToNiagaraVariable(
			MatchPin,
			/*bNeedsValue=*/true);
		if (CurrentPinValue.IsDataAllocated()
			&& CurrentPinValue.GetSizeInBytes() >= sizeof(int32))
		{
			int32 CurrentValue = 0;
			FMemory::Memcpy(&CurrentValue, CurrentPinValue.GetData(), sizeof(CurrentValue));
			bBooleanStorage = CurrentValue == 0 || CurrentValue == 1;
		}
	}
	if (!bBooleanStorage || Match->GetType().IsEnum()
		|| (MatchPin && MatchPin->PinType.PinCategory == UEdGraphSchema_Niagara::PinCategoryStaticEnum))
	{
		OutResult = MIError(
			TEXT("INPUT_TYPE_MISMATCH"),
			FString::Printf(
				TEXT("Static switch %s uses Niagara type '%s', not a boolean checkbox switch."),
				*InputName,
				*Match->GetType().GetName()));
		return EBoolStaticSwitchResolve::Error;
	}

	OutInputVariable = *Match;
	return EBoolStaticSwitchResolve::Resolved;
}

bool EncodeBoolStaticSwitchValue(
	const FNiagaraTypeDefinition& StaticType,
	const TSharedPtr<FJsonValue>& Value,
	TArray<uint8>& OutBytes,
	FString& OutError)
{
	bool bValue = false;
	if (!Value.IsValid() || !Value->TryGetBool(bValue))
	{
		OutError = TEXT("value must be a boolean for bool inputs.");
		return false;
	}

	const FNiagaraTypeDefinition StorageType = StaticType.RemoveStaticDef();
	if (StorageType == FNiagaraTypeDefinition::GetBoolDef())
	{
		FNiagaraBool Encoded;
		Encoded.SetValue(bValue);
		OutBytes.Append(reinterpret_cast<const uint8*>(&Encoded), sizeof(Encoded));
		return true;
	}
	if (StorageType == FNiagaraTypeDefinition::GetIntDef())
	{
		const int32 Encoded = bValue ? 1 : 0;
		OutBytes.Append(reinterpret_cast<const uint8*>(&Encoded), sizeof(Encoded));
		return true;
	}

	OutError = FString::Printf(TEXT("Static type %s is not a boolean checkbox switch."), *StaticType.GetName());
	return false;
}

TSharedRef<FJsonValue> DecodeBoolStaticSwitchValue(
	const FNiagaraTypeDefinition& StaticType,
	const uint8* Data,
	const int32 Size,
	bool& bOutSupported)
{
	bOutSupported = false;
	if (!Data)
	{
		return MakeShared<FJsonValueNull>();
	}

	const FNiagaraTypeDefinition StorageType = StaticType.RemoveStaticDef();
	if (StorageType == FNiagaraTypeDefinition::GetBoolDef() && Size >= sizeof(FNiagaraBool))
	{
		FNiagaraBool Value;
		FMemory::Memcpy(&Value, Data, sizeof(Value));
		bOutSupported = true;
		return MakeShared<FJsonValueBoolean>(Value.GetValue());
	}
	if (StorageType == FNiagaraTypeDefinition::GetIntDef() && Size >= sizeof(int32))
	{
		int32 Value = 0;
		FMemory::Memcpy(&Value, Data, sizeof(Value));
		bOutSupported = Value == 0 || Value == 1;
		if (bOutSupported)
		{
			return MakeShared<FJsonValueBoolean>(Value != 0);
		}
		return MakeShared<FJsonValueNull>();
	}
	return MakeShared<FJsonValueNull>();
}

bool SetStaticSwitchInput(
	UNiagaraSystem& System,
	UPackage& Package,
	const FResolvedModule& Target,
	const FNiagaraVariable& InputVariable,
	const FString& InputType,
	const TSharedPtr<FJsonValue>& Value,
	const bool bSaveAsset,
	TSharedPtr<FJsonObject>& OutResult,
	const bool bDeferCompilation = false,
	TFunction<bool(FString& OutErrorCode, FString& OutErrorMessage)>* OutPostCompileVerify = nullptr)
{
	FCompileConstantResolver Resolver = Target.Emitter.Emitter
		? FCompileConstantResolver(Target.Emitter, Target.Stage.Usage)
		: FCompileConstantResolver(&System, Target.Stage.Usage);
	UEdGraphPin* StaticPin = Target.ModuleNode
		? VFXForgeNiagaraStackAccess::FindStaticSwitchInputPin(
			*Target.ModuleNode,
			InputVariable,
			Resolver)
		: nullptr;
	if (!StaticPin)
	{
		OutResult = MIError(
			TEXT("STATIC_SWITCH_PIN_NOT_FOUND"),
			FString::Printf(
				TEXT("Static input %s has no editable switch pin on %s."),
				*InputVariable.GetName().ToString(),
				Target.ModuleNode ? *Target.ModuleNode->GetFunctionName() : TEXT("the module")));
		return false;
	}
	if (!StaticPin->LinkedTo.IsEmpty())
	{
		OutResult = MIError(
			TEXT("INPUT_HAS_OVERRIDE"),
			FString::Printf(TEXT("Static input %s is linked and will not be overwritten."), *InputVariable.GetName().ToString()));
		return false;
	}

	TArray<uint8> NewBytes;
	FString ValueError;
	const bool bBooleanSwitch = InputType == TEXT("bool");
	if (!(bBooleanSwitch
		? EncodeBoolStaticSwitchValue(InputVariable.GetType(), Value, NewBytes, ValueError)
		: VFXForgeNiagaraValueCodec::EncodeValue(InputVariable.GetType(), Value, NewBytes, ValueError)))
	{
		OutResult = MIError(TEXT("INVALID_ARGUMENT"), ValueError);
		return false;
	}

	const UEdGraphSchema_Niagara* Schema = Cast<UEdGraphSchema_Niagara>(StaticPin->GetSchema());
	FNiagaraVariable NewPinValue(InputVariable.GetType(), InputVariable.GetName());
	NewPinValue.SetData(NewBytes.GetData());
	FString NewDefault;
	if (!Schema || !Schema->TryGetPinDefaultValueFromNiagaraVariable(NewPinValue, NewDefault))
	{
		OutResult = MIError(
			TEXT("INPUT_NOT_WRITABLE"),
			FString::Printf(TEXT("Static type %s cannot be represented as a Niagara pin literal."), *InputVariable.GetType().GetName()));
		return false;
	}

	const FString PreviousDefault = StaticPin->DefaultValue;
	const FNiagaraVariable PreviousPinValue = UEdGraphSchema_Niagara::PinToNiagaraVariable(StaticPin, /*bNeedsValue=*/true);
	bool bPreviousSupported = false;
	const TSharedPtr<FJsonValue> PreviousJson = PreviousPinValue.IsDataAllocated()
		? (bBooleanSwitch
			? DecodeBoolStaticSwitchValue(
				InputVariable.GetType(),
				PreviousPinValue.GetData(),
				PreviousPinValue.GetSizeInBytes(),
				bPreviousSupported)
			: VFXForgeNiagaraValueCodec::DecodeValue(
				InputVariable.GetType(),
				PreviousPinValue.GetData(),
				PreviousPinValue.GetSizeInBytes(),
				bPreviousSupported))
		: MakeShared<FJsonValueNull>();
	const bool bValueUnchanged = PreviousPinValue.IsDataAllocated()
		&& PreviousPinValue.GetSizeInBytes() == NewBytes.Num()
		&& FMemory::Memcmp(PreviousPinValue.GetData(), NewBytes.GetData(), NewBytes.Num()) == 0;

	FScopedTransaction Transaction(LOCTEXT("SetNiagaraStaticModuleInput", "Set Niagara Static Module Input"), !bDeferCompilation);
	System.Modify();
	Target.ModuleNode->Modify();
	if (UEdGraph* Graph = Target.ModuleNode->GetGraph())
	{
		Graph->Modify();
	}

	auto RollBack = [&]()
	{
		Schema->TrySetDefaultValue(*StaticPin, PreviousDefault);
		Transaction.Cancel();
		System.RequestCompile(false, nullptr, nullptr);
		System.WaitForCompilationComplete(false, false);
	};

	Schema->TrySetDefaultValue(*StaticPin, NewDefault);
	if (!bDeferCompilation)
	{
		System.RequestCompile(false, nullptr, nullptr);
		System.WaitForCompilationComplete(false, false);
		if (System.HasOutstandingCompilationRequests())
		{
			RollBack();
			OutResult = MIError(TEXT("COMPILE_PENDING"), TEXT("Niagara compilation did not finish; the static input was restored."));
			return false;
		}

		FString CompileDetail;
		if (AnyCompileFailed(System, Target.Scripts, CompileDetail))
		{
			RollBack();
			OutResult = MIError(
				TEXT("COMPILE_ERRORS"),
				FString::Printf(TEXT("Niagara compile failed after the static input edit (%s); the old value was restored."), *CompileDetail));
			return false;
		}
	}

	const FNiagaraVariable AppliedPinValue = UEdGraphSchema_Niagara::PinToNiagaraVariable(StaticPin, /*bNeedsValue=*/true);
	if (!AppliedPinValue.IsDataAllocated()
		|| AppliedPinValue.GetSizeInBytes() != NewBytes.Num()
		|| FMemory::Memcmp(AppliedPinValue.GetData(), NewBytes.GetData(), NewBytes.Num()) != 0)
	{
		if (!bDeferCompilation)
		{
			RollBack();
		}
		OutResult = MIError(TEXT("VALUE_NOT_PERSISTED"), TEXT("The static switch pin did not retain the requested value; the old value was restored."));
		return false;
	}

	if (bDeferCompilation && OutPostCompileVerify)
	{
		TWeakObjectPtr<UNiagaraNodeFunctionCall> WeakModule(Target.ModuleNode);
		const FName PinName = StaticPin->PinName;
		const TArray<uint8> ExpectedPinBytes = NewBytes;
		const FString InputNameText = InputVariable.GetName().ToString();
		*OutPostCompileVerify = [WeakModule, PinName, ExpectedPinBytes, InputNameText](FString& OutCode, FString& OutMessage) -> bool
		{
			UNiagaraNodeFunctionCall* Mod = WeakModule.Get();
			UEdGraphPin* Pin = Mod ? Mod->FindPin(PinName, EGPD_Input) : nullptr;
			const FNiagaraVariable PostPinVal = Pin ? UEdGraphSchema_Niagara::PinToNiagaraVariable(Pin, true) : FNiagaraVariable();
			if (!PostPinVal.IsDataAllocated()
				|| PostPinVal.GetSizeInBytes() != ExpectedPinBytes.Num()
				|| FMemory::Memcmp(PostPinVal.GetData(), ExpectedPinBytes.GetData(), ExpectedPinBytes.Num()) != 0)
			{
				OutCode = TEXT("VALUE_NOT_PERSISTED");
				OutMessage = FString::Printf(TEXT("Static switch pin %s did not retain its value after batch compilation."), *InputNameText);
				return false;
			}
			return true;
		};
	}

	if (!bDeferCompilation && bSaveAsset && !UEditorLoadingAndSavingUtils::SavePackages({ &Package }, /*bOnlyDirty=*/false))
	{
		RollBack();
		OutResult = MIError(TEXT("SAVE_FAILED"), TEXT("Saving the Niagara System failed; the static input was restored."));
		return false;
	}

	bool bAppliedSupported = false;
	const TSharedPtr<FJsonValue> AppliedJson = bBooleanSwitch
		? DecodeBoolStaticSwitchValue(
			InputVariable.GetType(),
			AppliedPinValue.GetData(),
			AppliedPinValue.GetSizeInBytes(),
			bAppliedSupported)
		: VFXForgeNiagaraValueCodec::DecodeValue(
			InputVariable.GetType(),
			AppliedPinValue.GetData(),
			AppliedPinValue.GetSizeInBytes(),
			bAppliedSupported);

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), System.GetPathName());
	OutResult->SetStringField(TEXT("emitter_name"), Target.EmitterDisplayName);
	OutResult->SetStringField(TEXT("stage"), Target.Stage.Label);
	OutResult->SetStringField(TEXT("module_name"), Target.ModuleNode->GetFunctionName());
	OutResult->SetStringField(TEXT("input_name"), InputVariable.GetName().ToString());
	OutResult->SetStringField(TEXT("input_type"), InputType);
	OutResult->SetStringField(TEXT("niagara_type"), InputVariable.GetType().GetName());
	OutResult->SetStringField(TEXT("storage"), TEXT("static_switch_pin"));
	OutResult->SetField(TEXT("previous_value"), PreviousJson);
	OutResult->SetBoolField(TEXT("previous_value_present"), bPreviousSupported);
	OutResult->SetField(TEXT("applied_value"), AppliedJson);
	OutResult->SetBoolField(TEXT("value_changed"), !bValueUnchanged);
	OutResult->SetStringField(TEXT("compile_status"), bDeferCompilation ? TEXT("deferred_to_batch") : TEXT("compiled"));
	OutResult->SetBoolField(TEXT("saved"), !bDeferCompilation && bSaveAsset);
	OutResult->SetBoolField(TEXT("package_dirty"), Package.IsDirty());
	return true;
}
} // namespace

const TArray<FString>& FVFXForgeNiagaraModuleInputOperations::GetSupportedInputTypes()
{
	return VFXForgeNiagaraValueCodec::GetWritableTypeNames();
}

bool FVFXForgeNiagaraModuleInputOperations::SetModuleInput(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult,
	bool bDeferCompilation,
	TFunction<bool(FString& OutErrorCode, FString& OutErrorMessage)>* OutPostCompileVerify,
	bool* bOutIsStaticSwitch)
{
	if (!IsInGameThread())
	{
		OutResult = MIError(
			TEXT("GAME_THREAD_REQUIRED"),
			TEXT("Niagara module input edits must execute on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = MIError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}
	bool bLockUnmodifiedInputs=false;
	if (Input->HasField(TEXT("lock_unmodified_inputs")) && (!Input->HasTypedField<EJson::Boolean>(TEXT("lock_unmodified_inputs")) || !Input->TryGetBoolField(TEXT("lock_unmodified_inputs"),bLockUnmodifiedInputs)))
	{
		OutResult=MIError(TEXT("INVALID_ARGUMENT"),TEXT("lock_unmodified_inputs must be a JSON boolean.")); return false;
	}
	if (Input->HasField(TEXT("input_guard_token")) && !bLockUnmodifiedInputs)
	{
		OutResult=MIError(TEXT("INPUT_GUARD_REQUIRED"),TEXT("A guard token may not be silently ignored; set lock_unmodified_inputs=true.")); return false;
	}
	if (bDeferCompilation && !bLockUnmodifiedInputs && OutPostCompileVerify == nullptr)
	{
		OutResult=MIError(TEXT("INPUT_GUARD_REQUIRED"),TEXT("Deferred compilation requires the internal guarded numeric batch.")); return false;
	}

	// Every part of the target is required. A partially specified target can match more than one module,
	// and picking one on the caller's behalf would write to an asset they did not name.
	FString AssetPath, EmitterName, StageLabel, ModuleName, InputName, InputType;
	if (!Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty()
		|| !Input->TryGetStringField(TEXT("emitter_name"), EmitterName) || EmitterName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("stage"), StageLabel) || StageLabel.IsEmpty()
		|| !Input->TryGetStringField(TEXT("module_name"), ModuleName) || ModuleName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("input_name"), InputName) || InputName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("input_type"), InputType) || InputType.IsEmpty())
	{
		OutResult = MIError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("asset_path, emitter_name, stage, module_name, input_name and input_type are all ")
			TEXT("required non-empty strings. Use the names get_niagara_module_inputs reports."));
		return false;
	}

	// save_asset is required rather than defaulted, exactly as set_niagara_user_parameter_default
	// requires it: whether an art iteration is persisted is a decision the caller has to state.
	bool bSaveAsset = false;
	if (bLockUnmodifiedInputs && (!Input->HasTypedField<EJson::Boolean>(TEXT("save_asset")) || Input->GetBoolField(TEXT("save_asset"))))
	{
		OutResult=MIError(TEXT("GUARD_SAVE_UNSUPPORTED"),TEXT("This in-memory guard requires save_asset=false. Durable package preservation is not covered.")); return false;
	}
	if (!Input->TryGetBoolField(TEXT("save_asset"), bSaveAsset))
	{
		OutResult = MIError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("save_asset is required and must be a boolean."));
		return false;
	}

	const TSharedPtr<FJsonValue> ValueField = Input->TryGetField(TEXT("value"));
	if (!ValueField.IsValid())
	{
		OutResult = MIError(TEXT("INVALID_ARGUMENT"), TEXT("value is required."));
		return false;
	}

	const FString LowerType = InputType.ToLower();
	const bool bEnumInput = LowerType == TEXT("enum");
	if (bLockUnmodifiedInputs && (bEnumInput || LowerType==TEXT("bool")))
	{
		OutResult=MIError(TEXT("GUARD_LITERAL_PROFILE_UNSUPPORTED"),TEXT("This guard profile supports numeric rapid-iteration literals, not static switches/bools/enums or source replacement.")); return false;
	}
	const FNiagaraTypeDefinition* TypeDef = bEnumInput
		? nullptr
		: VFXForgeNiagaraValueCodec::ResolveWritableType(LowerType);
	if (!bEnumInput && !TypeDef)
	{
		OutResult = MIError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(
				TEXT("input_type must be one of: %s."),
				*FString::Join(GetSupportedInputTypes(), TEXT(", "))));
		return false;
	}

	// Loads the asset, refuses anything outside /Game/ or read-only, and puts the system into the
	// edit-compile mode the Niagara editor uses. Shared with the curve writer so both address a target
	// identically; see VFXForgeNiagaraModuleTarget.h.
	bool AllowLive = false;
	Input->TryGetBoolField(TEXT("allow_live_editor"), AllowLive);
	FResolvedSystem Resolved;
	if (!ResolveSystemForEdit(AssetPath, Resolved, OutResult, AllowLive, bSaveAsset))
	{
		return false;
	}
	UNiagaraSystem* System = Resolved.System;
	UPackage* Package = Resolved.Package;

	// Resolve the target. Emitter, stage and module all have to match exactly one thing, and the input has
	// to be one the module declares at the declared type, in the Module namespace, and non-static.
	FResolvedModule Target;
	if (!ResolveModule(*System, EmitterName, StageLabel, ModuleName, Target, OutResult))
	{
		return false;
	}

	FNiagaraVariable ResolvedInput;
	if (bEnumInput)
	{
		if (!ResolveEnumModuleInput(*System, Target, InputName, ResolvedInput, OutResult))
		{
			return false;
		}
		TypeDef = &ResolvedInput.GetType();
	}
	else if (LowerType == TEXT("bool"))
	{
		const EBoolStaticSwitchResolve SwitchResult = ResolveBoolStaticSwitchInput(
			*System, Target, InputName, ResolvedInput, OutResult);
		if (SwitchResult == EBoolStaticSwitchResolve::Error)
		{
			return false;
		}
		if (SwitchResult == EBoolStaticSwitchResolve::NotFound
			&& !VFXForgeNiagaraModuleTarget::FindWritableModuleInput(
				*System, Target, InputName, *TypeDef, LowerType, ResolvedInput, OutResult))
		{
			return false;
		}
	}
	else if (!VFXForgeNiagaraModuleTarget::FindWritableModuleInput(
		*System, Target, InputName, *TypeDef, LowerType, ResolvedInput, OutResult))
	{
		return false;
	}
	const FNiagaraVariable* InputVariable = &ResolvedInput;
	if (bOutIsStaticSwitch)
	{
		*bOutIsStaticSwitch = InputVariable->GetType().IsStatic();
	}

	if (InputVariable->GetType().IsStatic())
	{
		if (bLockUnmodifiedInputs) { OutResult=MIError(TEXT("GUARD_LITERAL_PROFILE_UNSUPPORTED"),TEXT("Static switches are not covered by the numeric literal guard.")); return false; }
		const bool Applied = SetStaticSwitchInput(
			*System,
			*Package,
			Target,
			*InputVariable,
			LowerType,
			ValueField,
			bSaveAsset,
			OutResult,
			bDeferCompilation,
			OutPostCompileVerify);
        if (AllowLive && !bDeferCompilation) VFXForgeNiagaraModuleTarget::RefreshLiveSystem(*System);
        return Applied;
	}

	// Non-static enums and bools are native pin literals, not RI constants. A store
	// round-trip can look valid until a later graph compile prunes the unused entry.
	// IsRapidIterationType is not exported by NiagaraEditor; mirror its non-static
	// bool/enum exclusion here (static inputs already returned above).
	if (InputVariable->GetType() == FNiagaraTypeDefinition::GetBoolDef() || InputVariable->GetType().IsEnum())
	{
		OutResult = MIError(
			TEXT("INPUT_REQUIRES_LITERAL_SOURCE"),
			TEXT("This non-static input cannot use rapid iteration. Use set_niagara_module_input_source with source kind literal instead."));
		return false;
	}

	// A system that bakes out rapid iteration parameters even while editing ignores the runtime store this
	// branch writes. Static switches returned above do not use that store and remain editable either way.
	if (!System->ShouldUseRapidIterationParameters())
	{
		OutResult = MIError(
			TEXT("RAPID_ITERATION_DISABLED"),
			FString::Printf(
				TEXT("%s bakes out rapid iteration parameters during edit, so runtime module input constants ")
				TEXT("are ignored by the compiler. Clear \"Bake Rapid Iteration Parameters During Edit\" on the ")
				TEXT("system to edit this input."),
				*AssetPath));
		return false;
	}

	TArray<uint8> NewBytes;
	FString ValueError;
	if (!VFXForgeNiagaraValueCodec::EncodeValue(*TypeDef, ValueField, NewBytes, ValueError))
	{
		OutResult = MIError(TEXT("INVALID_ARGUMENT"), ValueError);
		return false;
	}

	const FNiagaraParameterHandle AliasedHandle = FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(
		InputVariable->GetName(),
		FName(*Target.ModuleNode->GetFunctionName()));

	// An input already overridden in the stack is refused, not rewritten. The override is graph the artist
	// built - a dynamic input, a link to another parameter, a custom expression - and deleting it to make
	// room for a constant would discard work this tool was never asked to touch.
	if (const UEdGraphPin* OverridePin = FindStackFunctionInputOverridePin(
		*Target.ModuleNode,
		AliasedHandle.GetParameterHandleString()))
	{
		FString OverrideDetail;
		const FString OverrideSource = ClassifyOverride(*OverridePin, OverrideDetail);
		if (OverrideSource != TEXT("override_pin"))
		{
			OutResult = MIError(
				TEXT("INPUT_HAS_OVERRIDE"),
				FString::Printf(
					TEXT("Input %s is overridden in the stack by a %s (%s). This tool writes rapid ")
					TEXT("iteration constants only and will not remove an existing override; clear it in ")
					TEXT("the Niagara editor first."),
					*InputName, *OverrideSource, *OverrideDetail));
			OutResult->SetStringField(TEXT("override_source"), OverrideSource);
			OutResult->SetStringField(TEXT("override_detail"), OverrideDetail);
			return false;
		}

		// A local override pin holds the value the stack shows, so a constant written underneath it would
		// be shadowed and the edit would appear to do nothing.
		OutResult = MIError(
			TEXT("INPUT_HAS_OVERRIDE"),
			FString::Printf(
				TEXT("Input %s holds its value on a local override pin, which shadows the rapid iteration ")
				TEXT("constant this tool writes. Clear the override in the Niagara editor first."),
				*InputName));
		OutResult->SetStringField(TEXT("override_source"), OverrideSource);
		OutResult->SetStringField(TEXT("override_detail"), OverrideDetail);
		return false;
	}

	// The constant name has to be derived exactly as the reader derives it, or the two tools would refer
	// to different constants for the same input. FNiagaraStackGraphUtilities::CreateRapidIterationParameter
	// does this in the editor but carries no export, so both sides call the exported utility instead.
	const FNiagaraVariable RapidIterationVariable = FNiagaraUtilities::ConvertVariableToRapidIterationConstantName(
		FNiagaraVariable(*TypeDef, AliasedHandle.GetParameterHandleString()),
		Target.EmitterUniqueName.IsEmpty() ? nullptr : *Target.EmitterUniqueName,
		Target.Stage.Usage);

	const int32 ValueSize = RapidIterationVariable.GetSizeInBytes();
	if (NewBytes.Num() != ValueSize)
	{
		OutResult = MIError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(
				TEXT("Encoded value is %d bytes but input '%s' holds %d."),
				NewBytes.Num(), *InputName, ValueSize));
		return false;
	}

	TSharedPtr<VFXForgeNiagaraInputGuard::FState> InputGuard;
	if (bLockUnmodifiedInputs && !VFXForgeNiagaraInputGuard::Begin(Input,*System,Target,RapidIterationVariable,InputGuard,OutResult)) return false;
	// Snapshot, per script. bCreated distinguishes the two rollback branches: a constant that already
	// existed has its bytes restored, one this call created is removed again.
	struct FScriptSnapshot
	{
		UNiagaraScript* Script = nullptr;
		TArray<uint8> PreviousBytes;
		bool bCreated = false;
	};
	TArray<FScriptSnapshot> Snapshots;
	Snapshots.Reserve(Target.Scripts.Num());

	TSharedPtr<FJsonValue> PreviousJson = MakeShared<FJsonValueNull>();
	bool bPreviousSupported = false;
	bool bAnyCreated = false;
	for (UNiagaraScript* Script : Target.Scripts)
	{
		FScriptSnapshot Snapshot;
		Snapshot.Script = Script;
		if (const uint8* ExistingData = Script->RapidIterationParameters.GetParameterData(RapidIterationVariable))
		{
			Snapshot.PreviousBytes.Append(ExistingData, ValueSize);
			// The first script that has a value supplies previous_value; the interpolated duplicate holds
			// the same value, so reporting it twice would say nothing extra.
			if (!bPreviousSupported)
			{
				PreviousJson = VFXForgeNiagaraValueCodec::DecodeValue(
					*TypeDef,
					Snapshot.PreviousBytes.GetData(),
					ValueSize,
					bPreviousSupported);
			}
		}
		else
		{
			Snapshot.bCreated = true;
			bAnyCreated = true;
		}
		Snapshots.Add(MoveTemp(Snapshot));
	}

	const bool bValueUnchanged = !bAnyCreated
		&& Snapshots.Num() > 0
		&& Snapshots[0].PreviousBytes.Num() == ValueSize
		&& FMemory::Memcmp(Snapshots[0].PreviousBytes.GetData(), NewBytes.GetData(), ValueSize) == 0;

	FScopedTransaction Transaction(LOCTEXT("SetNiagaraModuleInput", "Set Niagara Module Input"), !bDeferCompilation);
	System->Modify();
	for (const FScriptSnapshot& Snapshot : Snapshots)
	{
		Snapshot.Script->Modify();
	}

	// Restores every snapshot and abandons the transaction. Used by every failure path below.
	auto RollBack = [&Snapshots, &RapidIterationVariable, &Transaction, System, &InputGuard, AllowLive]()
	{
		for (const FScriptSnapshot& Snapshot : Snapshots)
		{
			if (Snapshot.bCreated)
			{
				Snapshot.Script->RapidIterationParameters.RemoveParameter(RapidIterationVariable);
			}
			else
			{
				Snapshot.Script->RapidIterationParameters.SetParameterData(
					Snapshot.PreviousBytes.GetData(),
					RapidIterationVariable,
					/*bAdd=*/false);
			}
			Snapshot.Script->RapidIterationParameters.PostGenericEditChange();
		}
		VFXForgeNiagaraInputGuard::RestoreStores(InputGuard);
        if (AllowLive) VFXForgeNiagaraModuleTarget::RefreshLiveSystem(*System);
		Transaction.Cancel();
		System->RequestCompile(false, nullptr, nullptr);
		System->WaitForCompilationComplete(false, false);
	};

	for (const FScriptSnapshot& Snapshot : Snapshots)
	{
		// bAdd=true is what lets an input that only had a module script default acquire a constant.
		if (!Snapshot.Script->RapidIterationParameters.SetParameterData(
			NewBytes.GetData(),
			RapidIterationVariable,
			/*bAdd=*/true))
		{
			if (!bDeferCompilation || OutPostCompileVerify == nullptr)
			{
				RollBack();
			}
			OutResult = MIError(
				TEXT("APPLY_FAILED"),
				FString::Printf(
					TEXT("Writing the rapid iteration constant %s on %s failed."),
					*RapidIterationVariable.GetName().ToString(),
					*Snapshot.Script->GetPathName()));
			return false;
		}
		Snapshot.Script->RapidIterationParameters.PostGenericEditChange();
	}

	if (!bDeferCompilation)
	{
		System->RequestCompile(false, nullptr, nullptr);
		System->WaitForCompilationComplete(false, false);
	}

	if (!bDeferCompilation && System->HasOutstandingCompilationRequests())
	{
		RollBack();
		OutResult = MIError(
			TEXT("COMPILE_PENDING"),
			TEXT("Niagara compilation did not complete after the edit; the previous state was restored."));
		OutResult->SetStringField(TEXT("compile_status"), TEXT("pending"));
		return false;
	}

	// Compile status is read from the scripts that were edited as well as the system scripts, rather than
	// from UNiagaraSystem::IsValid(): IsValid answers "can this be instanced", which is false for a system
	// with no emitters even when every script compiled cleanly.
	FString CompileErrorDetail;
	bool bCompileFailed = ScriptCompileFailed(System->GetSystemSpawnScript(), CompileErrorDetail)
		|| ScriptCompileFailed(System->GetSystemUpdateScript(), CompileErrorDetail);
	for (const FScriptSnapshot& Snapshot : Snapshots)
	{
		bCompileFailed = bCompileFailed || ScriptCompileFailed(Snapshot.Script, CompileErrorDetail);
	}
	if (!bDeferCompilation && bCompileFailed)
	{
		RollBack();
		OutResult = MIError(
			TEXT("COMPILE_ERRORS"),
			FString::Printf(
				TEXT("Niagara compilation reported an error after the edit (%s); the previous state was ")
				TEXT("restored."),
				*CompileErrorDetail));
		OutResult->SetStringField(TEXT("compile_status"), TEXT("compile_errors"));
		return false;
	}

	// Read the value back out of the store after compiling. Compilation prunes rapid iteration constants it
	// considers unused, and a pruned constant is a silent no-op - the one failure mode this tool has that the
	// user parameter writer does not, because that one edits a store the compiler never touches. The known
	// causes are refused earlier (a non-Module namespace, a static input, an existing override), so reaching
	// this check means something we did not anticipate; reporting success without checking would be reporting
	// an edit that did not happen.
	if (bDeferCompilation && OutPostCompileVerify != nullptr)
	{
		TArray<TWeakObjectPtr<UNiagaraScript>> WeakScripts;
		for (const FScriptSnapshot& Snapshot : Snapshots)
		{
			WeakScripts.Add(Snapshot.Script);
		}
		const FNiagaraVariable ExpectedVar = RapidIterationVariable;
		const TArray<uint8> ExpectedBytes = NewBytes;
		const FNiagaraTypeDefinition ExpectedTypeDef = *TypeDef;
		*OutPostCompileVerify = [WeakScripts, ExpectedVar, ExpectedBytes, ExpectedTypeDef, ValueSize](FString& OutCode, FString& OutMessage) -> bool
		{
			for (const TWeakObjectPtr<UNiagaraScript>& WeakScript : WeakScripts)
			{
				UNiagaraScript* Script = WeakScript.Get();
				const uint8* StoredData = Script ? Script->RapidIterationParameters.GetParameterData(ExpectedVar) : nullptr;
				if (!StoredData || FMemory::Memcmp(StoredData, ExpectedBytes.GetData(), ValueSize) != 0)
				{
					FString Detail;
					if (!StoredData)
					{
						Detail = TEXT("the constant was removed during compilation (dead/pruned input gated by an inactive static switch)");
					}
					else
					{
						bool bStoredSupported = false;
						const TSharedPtr<FJsonValue> StoredJson = VFXForgeNiagaraValueCodec::DecodeValue(
							ExpectedTypeDef,
							StoredData,
							ValueSize,
							bStoredSupported);
						FString StoredText;
						if (bStoredSupported && StoredJson.IsValid())
						{
							const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&StoredText);
							FJsonSerializer::Serialize(StoredJson, FString(), Writer);
							Writer->Close();
						}
						Detail = FString::Printf(
							TEXT("the constant survived but now holds %s"),
							StoredText.IsEmpty() ? TEXT("a different value") : *StoredText);
					}
					OutCode = TEXT("VALUE_NOT_PERSISTED");
					OutMessage = FString::Printf(
						TEXT("The constant %s did not survive batch compilation on %s (%s)."),
						*ExpectedVar.GetName().ToString(),
						Script ? *Script->GetPathName() : TEXT("<invalid script>"),
						*Detail);
					return false;
				}
			}
			return true;
		};
	}
	bool bAppliedSupported = false;
	TSharedPtr<FJsonValue> AppliedJson = MakeShared<FJsonValueNull>();
	for (const FScriptSnapshot& Snapshot : Snapshots)
	{
		const uint8* StoredData = Snapshot.Script->RapidIterationParameters.GetParameterData(RapidIterationVariable);
		if (!StoredData || FMemory::Memcmp(StoredData, NewBytes.GetData(), ValueSize) != 0)
		{
			// Distinguish the two ways this fails, because they mean different things to whoever reads the
			// error: the constant being gone means the compiler did not consider it part of the script, while
			// a different value means something else wrote over it.
			FString Detail;
			if (!StoredData)
			{
				Detail = TEXT("the constant was removed during compilation");
			}
			else
			{
				bool bStoredSupported = false;
				const TSharedPtr<FJsonValue> StoredJson = VFXForgeNiagaraValueCodec::DecodeValue(
					*TypeDef,
					StoredData,
					ValueSize,
					bStoredSupported);
				FString StoredText;
				if (bStoredSupported && StoredJson.IsValid())
				{
					const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&StoredText);
					FJsonSerializer::Serialize(StoredJson, FString(), Writer);
					Writer->Close();
				}
				Detail = FString::Printf(
					TEXT("the constant survived but now holds %s"),
					StoredText.IsEmpty() ? TEXT("a different value") : *StoredText);
			}

			RollBack();
			OutResult = MIError(
				TEXT("VALUE_NOT_PERSISTED"),
				FString::Printf(
					TEXT("The constant %s did not survive compilation on %s (%s), so the value would not take ")
					TEXT("effect; the previous state was restored."),
					*RapidIterationVariable.GetName().ToString(),
					*Snapshot.Script->GetPathName(),
					*Detail));
			return false;
		}
		if (!bAppliedSupported)
		{
			AppliedJson = VFXForgeNiagaraValueCodec::DecodeValue(
				*TypeDef,
				StoredData,
				ValueSize,
				bAppliedSupported);
		}
	}

#if WITH_DEV_AUTOMATION_TESTS
	VFXForgeNiagaraInputGuard::ApplyTestFault(InputGuard);
#endif
	if (bLockUnmodifiedInputs && !VFXForgeNiagaraInputGuard::Verify(InputGuard,false,OutResult))
	{
		const FString Violation=OutResult->GetStringField(TEXT("error_code"));
		RollBack();
		TSharedPtr<FJsonObject> Recovery;
		const bool bRestored=VFXForgeNiagaraInputGuard::Verify(InputGuard,true,Recovery);
		OutResult=MIError(bRestored?TEXT("INPUT_INVARIANT_ROLLED_BACK"):TEXT("INPUT_INVARIANT_ROLLBACK_FAILED"),TEXT("Guarded fields changed unexpectedly. Restoration was attempted; inspect guard_scope_restored. Graph/external state is not generically restorable."));
		OutResult->SetStringField(TEXT("invariant_error"),Violation); OutResult->SetBoolField(TEXT("guard_scope_restored"),bRestored); OutResult->SetBoolField(TEXT("saved"),false); return false;
	}
	bool bSaved = false;
	if (bSaveAsset)
	{
		TArray<UPackage*> ToSave;
		ToSave.Add(Package);
		bSaved = UEditorLoadingAndSavingUtils::SavePackages(ToSave, /*bOnlyDirty=*/false);
		if (!bSaved)
		{
			RollBack();
			OutResult = MIError(
				TEXT("SAVE_FAILED"),
				TEXT("Saving the Niagara System package failed; the previous state was restored."));
			return false;
		}
	}

	TArray<TSharedPtr<FJsonValue>> ScriptPaths;
	for (const FScriptSnapshot& Snapshot : Snapshots)
	{
		ScriptPaths.Add(MakeShared<FJsonValueString>(Snapshot.Script->GetPathName()));
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), System->GetPathName());
	OutResult->SetStringField(TEXT("emitter_name"), Target.EmitterDisplayName);
	OutResult->SetStringField(TEXT("unique_emitter_name"), Target.EmitterUniqueName);
	OutResult->SetStringField(TEXT("stage"), Target.Stage.Label);
	OutResult->SetStringField(TEXT("module_name"), Target.ModuleNode->GetFunctionName());
	OutResult->SetStringField(TEXT("input_name"), InputVariable->GetName().ToString());
	OutResult->SetStringField(TEXT("aliased_name"), AliasedHandle.GetParameterHandleString().ToString());
	OutResult->SetStringField(TEXT("rapid_iteration_name"), RapidIterationVariable.GetName().ToString());
	OutResult->SetStringField(TEXT("input_type"), LowerType);
	OutResult->SetStringField(TEXT("niagara_type"), InputVariable->GetType().GetName());
	OutResult->SetField(TEXT("previous_value"), PreviousJson);
	OutResult->SetBoolField(TEXT("previous_value_present"), bPreviousSupported);
	OutResult->SetField(TEXT("applied_value"), AppliedJson);
	OutResult->SetBoolField(TEXT("value_changed"), !bValueUnchanged);
	OutResult->SetBoolField(TEXT("created_rapid_iteration_constant"), bAnyCreated);
	OutResult->SetArrayField(TEXT("written_scripts"), ScriptPaths);
	OutResult->SetStringField(TEXT("compile_status"), bDeferCompilation ? TEXT("deferred_to_batch") : TEXT("compiled"));
	OutResult->SetBoolField(TEXT("saved"), bSaved);
	OutResult->SetBoolField(TEXT("package_dirty"), Package->IsDirty());
	if (AllowLive) VFXForgeNiagaraModuleTarget::RefreshLiveSystem(*System);
	OutResult->SetBoolField(TEXT("unmodified_input_guard_verified"),bLockUnmodifiedInputs);
	if (bLockUnmodifiedInputs) OutResult->SetStringField(TEXT("guard_profile"),TEXT("numeric_ri_literal_other_stage_ri_and_inspected_graph_fields"));
	return true;
}

#undef LOCTEXT_NAMESPACE
