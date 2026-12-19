#include "VFXForgeNiagaraInputSourceOperations.h"

#include "VFXForgeNiagaraModuleTarget.h"
#include "VFXForgeNiagaraPropertyCodec.h"
#include "VFXForgeNiagaraStackAccess.h"
#include "VFXForgeNiagaraValueCodec.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_Niagara.h"
#include "Editor.h"
#include "FileHelpers.h"
#include "NiagaraCommon.h"
#include "NiagaraDataInterface.h"
#include "NiagaraDataInterfaceCurlNoise.h"
#include "NiagaraDataInterfaceCurve.h"
#include "NiagaraDataInterfaceCurveBase.h"
#include "NiagaraEmitter.h"
#include "NiagaraGraph.h"
#include "NiagaraScriptVariable.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraParameterStore.h"
#include "NiagaraScript.h"
#include "NiagaraSystem.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "ViewModels/Stack/NiagaraParameterHandle.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"

#define LOCTEXT_NAMESPACE "VFXForgeNiagaraInputSource"

using VFXForgeNiagaraModuleTarget::AnyCompileFailed;
using VFXForgeNiagaraModuleTarget::FindInputScriptVariableId;
using VFXForgeNiagaraModuleTarget::FResolvedModule;
using VFXForgeNiagaraModuleTarget::FResolvedSystem;
using VFXForgeNiagaraModuleTarget::MakeErrorObject;
using VFXForgeNiagaraModuleTarget::NamesEqual;
using VFXForgeNiagaraModuleTarget::ResolveModule;
using VFXForgeNiagaraModuleTarget::ResolveSystemForEdit;

namespace
{
TSharedRef<FJsonObject> SError(const FString& Code, const FString& Message)
{
	return MakeErrorObject(Code, Message);
}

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

bool ValidateSourceTree(
	const TSharedPtr<FJsonObject>& Source,
	const int32 Depth,
	int32& InOutNodeCount,
	FString& OutError)
{
	if (!Source.IsValid())
	{
		OutError = TEXT("Each source must be an object.");
		return false;
	}
	if (Depth > FVFXForgeNiagaraInputSourceOperations::MaxDepth)
	{
		OutError = FString::Printf(
			TEXT("Source tree exceeds the maximum depth of %d."),
			FVFXForgeNiagaraInputSourceOperations::MaxDepth);
		return false;
	}
	++InOutNodeCount;
	if (InOutNodeCount > FVFXForgeNiagaraInputSourceOperations::MaxNodeCount)
	{
		OutError = FString::Printf(
			TEXT("Source tree exceeds the maximum of %d nodes."),
			FVFXForgeNiagaraInputSourceOperations::MaxNodeCount);
		return false;
	}

	FString Kind;
	if (!Source->TryGetStringField(TEXT("kind"), Kind))
	{
		OutError = TEXT("Every source needs kind: literal, linked_parameter, dynamic_input or data_interface.");
		return false;
	}
	Kind = Kind.ToLower();
	if (Kind == TEXT("literal"))
	{
		if (!Source->HasField(TEXT("value")))
		{
			OutError = TEXT("A literal source needs value.");
			return false;
		}
		return true;
	}
	if (Kind == TEXT("linked_parameter"))
	{
		FString Name;
		if (!Source->TryGetStringField(TEXT("parameter_name"), Name) || Name.IsEmpty())
		{
			OutError = TEXT("A linked_parameter source needs parameter_name.");
			return false;
		}
		return true;
	}
	if (Kind == TEXT("data_interface"))
	{
		FString Interface;
		if (!Source->TryGetStringField(TEXT("interface"), Interface) || Interface.IsEmpty())
		{
			OutError = TEXT("A data_interface source needs interface.");
			return false;
		}
		return true;
	}
	if (Kind != TEXT("dynamic_input"))
	{
		OutError = FString::Printf(TEXT("Unsupported source kind: %s."), *Kind);
		return false;
	}

	FString ScriptPath;
	if (!Source->TryGetStringField(TEXT("script_path"), ScriptPath) || ScriptPath.IsEmpty())
	{
		OutError = TEXT("A dynamic_input source needs script_path.");
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Inputs = nullptr;
	if (Source->TryGetArrayField(TEXT("inputs"), Inputs) && Inputs)
	{
		for (int32 Index = 0; Index < Inputs->Num(); ++Index)
		{
			const TSharedPtr<FJsonObject>* Entry = nullptr;
			if (!(*Inputs)[Index].IsValid() || !(*Inputs)[Index]->TryGetObject(Entry) || !Entry)
			{
				OutError = FString::Printf(TEXT("dynamic_input.inputs[%d] must be an object."), Index);
				return false;
			}
			FString InputName;
			const TSharedPtr<FJsonObject>* ChildSource = nullptr;
			if (!(*Entry)->TryGetStringField(TEXT("input_name"), InputName) || InputName.IsEmpty()
				|| !(*Entry)->TryGetObjectField(TEXT("source"), ChildSource) || !ChildSource)
			{
				OutError = FString::Printf(
					TEXT("dynamic_input.inputs[%d] needs input_name and source."), Index);
				return false;
			}
			if (!ValidateSourceTree(*ChildSource, Depth + 1, InOutNodeCount, OutError))
			{
				return false;
			}
		}
	}
	return true;
}

bool FindDeclaredInput(
	UNiagaraSystem& System,
	const FResolvedModule& Target,
	UNiagaraNodeFunctionCall& FunctionNode,
	const FString& RequestedName,
	FNiagaraVariable& OutVariable,
	FString& OutError)
{
	TArray<FNiagaraVariable> Inputs;
	TSet<FNiagaraVariable> Hidden;
	const FCompileConstantResolver Resolver = Target.Emitter.Emitter
		? FCompileConstantResolver(Target.Emitter, Target.Stage.Usage)
		: FCompileConstantResolver(&System, Target.Stage.Usage);
	FNiagaraStackGraphUtilities::GetStackFunctionInputs(
		FunctionNode,
		Inputs,
		Hidden,
		Resolver,
		FNiagaraStackGraphUtilities::ENiagaraGetStackFunctionInputPinsOptions::AllInputs,
		/*bIgnoreDisabled=*/true);

	int32 Matches = 0;
	for (const FNiagaraVariable& Candidate : Inputs)
	{
		const FNiagaraParameterHandle Handle(Candidate.GetName());
		if (NamesEqual(RequestedName, Candidate.GetName().ToString())
			|| (!RequestedName.Contains(TEXT(".")) && NamesEqual(RequestedName, Handle.GetName().ToString())))
		{
			OutVariable = Candidate;
			++Matches;
		}
	}
	if (Matches == 0)
	{
		OutError = FString::Printf(TEXT("Input %s was not declared by %s."), *RequestedName, *FunctionNode.GetFunctionName());
		return false;
	}
	if (Matches > 1)
	{
		OutError = FString::Printf(TEXT("Input name %s is ambiguous on %s."), *RequestedName, *FunctionNode.GetFunctionName());
		return false;
	}
	if (!FNiagaraParameterHandle(OutVariable.GetName()).IsModuleHandle() || OutVariable.GetType().IsStatic())
	{
		OutError = FString::Printf(TEXT("Input %s is not a writable runtime Module input."), *RequestedName);
		return false;
	}
	return true;
}

void GatherUpstreamValueNodes(UEdGraphNode& Node, TSet<UEdGraphNode*>& OutNodes)
{
	if (OutNodes.Contains(&Node) || Node.IsA<UNiagaraNodeOutput>())
	{
		return;
	}
	OutNodes.Add(&Node);
	for (UEdGraphPin* Pin : Node.Pins)
	{
		if (!Pin || Pin->Direction != EGPD_Input
			|| UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == FNiagaraTypeDefinition::GetParameterMapDef())
		{
			continue;
		}
		for (UEdGraphPin* Linked : Pin->LinkedTo)
		{
			if (Linked && Linked->GetOwningNode())
			{
				GatherUpstreamValueNodes(*Linked->GetOwningNode(), OutNodes);
			}
		}
	}
}

void GatherReachable(UEdGraphNode& Node, TSet<UEdGraphNode*>& OutNodes)
{
	if (OutNodes.Contains(&Node))
	{
		return;
	}
	OutNodes.Add(&Node);
	for (UEdGraphPin* Pin : Node.Pins)
	{
		if (!Pin || Pin->Direction != EGPD_Input)
		{
			continue;
		}
		for (UEdGraphPin* Linked : Pin->LinkedTo)
		{
			if (Linked && Linked->GetOwningNode())
			{
				GatherReachable(*Linked->GetOwningNode(), OutNodes);
			}
		}
	}
}

void ClearOverrideSource(UEdGraphPin& OverridePin)
{
	TSet<UEdGraphNode*> Candidates;
	for (UEdGraphPin* Linked : OverridePin.LinkedTo)
	{
		if (Linked && Linked->GetOwningNode())
		{
			GatherUpstreamValueNodes(*Linked->GetOwningNode(), Candidates);
		}
	}
	OverridePin.BreakAllPinLinks();
	UEdGraph* Graph = OverridePin.GetOwningNode() ? OverridePin.GetOwningNode()->GetGraph() : nullptr;
	if (!Graph)
	{
		return;
	}
	TSet<UEdGraphNode*> Reachable;
	for (UEdGraphNode* Node : Graph->Nodes)
	{
		if (Node && Node->IsA<UNiagaraNodeOutput>())
		{
			GatherReachable(*Node, Reachable);
		}
	}
	for (UEdGraphNode* Candidate : Candidates)
	{
		if (Candidate && !Reachable.Contains(Candidate))
		{
			Candidate->Modify();
			Candidate->DestroyNode();
		}
	}
}

/**
 * Niagara serializes a literal through pin text before it is read back. For a float this can change
 * the final bit (for example a scale factor such as 30.0 / 280.0), even though the authored value
 * survived the round trip. Keep exact verification for every other type.
 */
bool LiteralReadBackMatches(
	const FNiagaraTypeDefinition& Type,
	const FNiagaraVariable& Expected,
	const FNiagaraVariable& Actual)
{
	if (!Actual.IsDataAllocated() || Actual.GetSizeInBytes() != Expected.GetSizeInBytes())
	{
		return false;
	}
	if (Type != FNiagaraTypeDefinition::GetFloatDef())
	{
		return FMemory::Memcmp(Actual.GetData(), Expected.GetData(), Expected.GetSizeInBytes()) == 0;
	}

	float ExpectedValue = 0.0f;
	float ActualValue = 0.0f;
	FMemory::Memcpy(&ExpectedValue, Expected.GetData(), sizeof(ExpectedValue));
	FMemory::Memcpy(&ActualValue, Actual.GetData(), sizeof(ActualValue));
	const float Tolerance = 1.0e-5f * FMath::Max(1.0f, FMath::Abs(ExpectedValue));
	return FMath::IsNearlyEqual(ExpectedValue, ActualValue, Tolerance);
}

bool ApplyLiteral(
	UEdGraphPin& OverridePin,
	const FNiagaraVariable& InputVariable,
	const TSharedPtr<FJsonValue>& Value,
	FString& OutError)
{
	TArray<uint8> Bytes;
	if (!VFXForgeNiagaraValueCodec::EncodeValue(InputVariable.GetType(), Value, Bytes, OutError))
	{
		return false;
	}
	FNiagaraVariable PinValue(InputVariable.GetType(), InputVariable.GetName());
	PinValue.SetData(Bytes.GetData());
	const UEdGraphSchema_Niagara* Schema = Cast<UEdGraphSchema_Niagara>(OverridePin.GetSchema());
	FString DefaultText;
	if (!Schema || !Schema->TryGetPinDefaultValueFromNiagaraVariable(PinValue, DefaultText))
	{
		OutError = FString::Printf(TEXT("Type %s cannot be represented as a Niagara pin literal."), *InputVariable.GetType().GetName());
		return false;
	}
	ClearOverrideSource(OverridePin);
	Schema->TrySetDefaultValue(OverridePin, DefaultText);
	const FNiagaraVariable ReadBack = UEdGraphSchema_Niagara::PinToNiagaraVariable(&OverridePin, /*bNeedsValue=*/true);
	if (!LiteralReadBackMatches(InputVariable.GetType(), PinValue, ReadBack))
	{
		OutError = TEXT("The literal pin did not retain the requested value.");
		return false;
	}
	return true;
}

bool ResolveLinkedUserParameter(
	UNiagaraSystem& System,
	const FString& RequestedName,
	const FNiagaraTypeDefinition& ExpectedType,
	FNiagaraVariableBase& OutParameter,
	TSet<FNiagaraVariableBase>& OutKnown,
	FString& OutError)
{
	TArray<FNiagaraVariable> Parameters;
	System.GetExposedParameters().GetUserParameters(Parameters);
	for (FNiagaraVariable Parameter : Parameters)
	{
		FNiagaraUserRedirectionParameterStore::MakeUserVariable(Parameter);
		OutKnown.Add(FNiagaraVariableBase(Parameter));
		const FNiagaraParameterHandle Handle(Parameter.GetName());
		if (NamesEqual(RequestedName, Parameter.GetName().ToString())
			|| NamesEqual(RequestedName, Handle.GetName().ToString()))
		{
			if (Parameter.GetType() != ExpectedType)
			{
				OutError = FString::Printf(
					TEXT("Linked parameter %s has type %s, expected %s."),
					*Parameter.GetName().ToString(), *Parameter.GetType().GetName(), *ExpectedType.GetName());
				return false;
			}
			OutParameter = FNiagaraVariableBase(Parameter);
			return true;
		}
	}
	OutError = FString::Printf(TEXT("No exposed user parameter named %s exists on the System."), *RequestedName);
	return false;
}

bool ClassIsOrDerivesFrom(UClass* Candidate, const TCHAR* BaseClassPath)
{
	UClass* Base = LoadObject<UClass>(nullptr, BaseClassPath);
	return Candidate && Base && Candidate->IsChildOf(Base);
}

bool ResolveDataInterfaceCategory(
	UClass* ExpectedClass,
	const FString& Requested,
	TSet<FName>& OutAllowedProperties,
	FString& OutError)
{
	const FString Lower = Requested.ToLower();
	if (Lower == TEXT("curve")
		&& ClassIsOrDerivesFrom(ExpectedClass, TEXT("/Script/Niagara.NiagaraDataInterfaceCurveBase")))
	{
		OutAllowedProperties = { TEXT("bUseLUT"), TEXT("bExposeCurve"), TEXT("bOptimizeLUT"), TEXT("OptimizeThreshold") };
		return true;
	}
	if (Lower == TEXT("texture")
		&& ClassIsOrDerivesFrom(ExpectedClass, TEXT("/Script/Niagara.NiagaraDataInterfaceTexture")))
	{
		OutAllowedProperties = { TEXT("Texture") };
		return true;
	}
	if (Lower == TEXT("static_mesh")
		&& ClassIsOrDerivesFrom(ExpectedClass, TEXT("/Script/Niagara.NiagaraDataInterfaceStaticMesh")))
	{
		OutAllowedProperties = {
			TEXT("DefaultMesh"), TEXT("LODIndex"), TEXT("bCaptureTransformsPerFrame"),
			TEXT("bUsePhysicsBodyVelocity"), TEXT("bAllowSamplingFromStreamingLODs")
		};
		return true;
	}
	if (Lower == TEXT("skeletal_mesh")
		&& ClassIsOrDerivesFrom(ExpectedClass, TEXT("/Script/Niagara.NiagaraDataInterfaceSkeletalMesh")))
	{
		OutAllowedProperties = {
			TEXT("DefaultMesh"), TEXT("WholeMeshLOD"), TEXT("UvSetIndex"),
			TEXT("bRequireCurrentFrameData"), TEXT("bReadDeformedGeometry")
		};
		return true;
	}
	if (Lower == TEXT("curl_noise")
		&& ClassIsOrDerivesFrom(ExpectedClass, TEXT("/Script/Niagara.NiagaraDataInterfaceCurlNoise")))
	{
		OutAllowedProperties = { TEXT("Seed") };
		return true;
	}
	OutError = FString::Printf(
		TEXT("Requested data-interface category %s does not match input class %s or is not allowlisted."),
		*Requested, ExpectedClass ? *ExpectedClass->GetName() : TEXT("None"));
	return false;
}

/** Names and asset_path only. Does not construct a data-interface instance or import values. */
bool AppendRequestedDataInterfaceProperties(
	UClass* ExpectedClass,
	const FString& Category,
	const TSet<FName>& Allowed,
	const TSharedPtr<FJsonObject>& Source,
	TMap<FString, TSharedPtr<FJsonValue>>& OutRequested,
	FString& OutError)
{
	OutRequested.Reset();
	const TSharedPtr<FJsonObject>* Properties = nullptr;
	if (Source.IsValid() && Source->TryGetObjectField(TEXT("properties"), Properties) && Properties)
	{
		for (const auto& Pair : (*Properties)->Values)
		{
			OutRequested.Add(FString(*Pair.Key), Pair.Value);
		}
	}
	FString AssetPath;
	if (Source.IsValid() && Source->TryGetStringField(TEXT("asset_path"), AssetPath) && !AssetPath.IsEmpty())
	{
		const FString Lower = Category.ToLower();
		const FString PropertyName = Lower == TEXT("texture") ? TEXT("Texture") : TEXT("DefaultMesh");
		if (Lower != TEXT("texture") && Lower != TEXT("static_mesh") && Lower != TEXT("skeletal_mesh"))
		{
			OutError = TEXT("asset_path is only valid for texture, static_mesh and skeletal_mesh data interfaces.");
			return false;
		}
		OutRequested.Add(PropertyName, MakeShared<FJsonValueString>(AssetPath));
	}
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : OutRequested)
	{
		if (!Allowed.Contains(FName(*Pair.Key)))
		{
			OutError = FString::Printf(TEXT("Property %s is not allowlisted for %s."), *Pair.Key, *Category);
			return false;
		}
		if (!ExpectedClass || !ExpectedClass->FindPropertyByName(FName(*Pair.Key)))
		{
			OutError = FString::Printf(
				TEXT("Property %s does not exist on %s."),
				*Pair.Key,
				ExpectedClass ? *ExpectedClass->GetName() : TEXT("None"));
			return false;
		}
	}
	return true;
}

/**
 * Category, asset_path, and property names for one top-level data_interface source.
 * Non-data-interface kinds, and data_interface requests on a non-data-interface pin, stay on the
 * existing apply path so their messages do not change.
 */
bool PrevalidateTopLevelDataInterfaceSource(
	const FNiagaraTypeDefinition& InputType,
	const TSharedPtr<FJsonObject>& Source,
	FString& OutError)
{
	FString Kind;
	if (!Source.IsValid()
		|| !Source->TryGetStringField(TEXT("kind"), Kind)
		|| !Kind.Equals(TEXT("data_interface"), ESearchCase::IgnoreCase)
		|| !InputType.IsDataInterface())
	{
		return true;
	}
	FString Category;
	Source->TryGetStringField(TEXT("interface"), Category);
	TSet<FName> Allowed;
	if (!ResolveDataInterfaceCategory(InputType.GetClass(), Category, Allowed, OutError))
	{
		return false;
	}
	TMap<FString, TSharedPtr<FJsonValue>> Requested;
	return AppendRequestedDataInterfaceProperties(
		InputType.GetClass(), Category, Allowed, Source, Requested, OutError);
}

bool ApplyDataInterfaceProperties(
	UNiagaraDataInterface& DataInterface,
	const FString& Category,
	const TSharedPtr<FJsonObject>& Source,
	FString& OutError)
{
	TSet<FName> Allowed;
	if (!ResolveDataInterfaceCategory(DataInterface.GetClass(), Category, Allowed, OutError))
	{
		return false;
	}
	TMap<FString, TSharedPtr<FJsonValue>> RequestedProperties;
	if (!AppendRequestedDataInterfaceProperties(
		DataInterface.GetClass(), Category, Allowed, Source, RequestedProperties, OutError))
	{
		return false;
	}

	DataInterface.Modify();
	if (Category.Equals(TEXT("curve"), ESearchCase::IgnoreCase) && Source->HasField(TEXT("keys")))
	{
		UNiagaraDataInterfaceCurve* FloatCurve = Cast<UNiagaraDataInterfaceCurve>(&DataInterface);
		if (!FloatCurve)
		{
			OutError = TEXT("keys is currently supported only for NiagaraDataInterfaceCurve float inputs.");
			return false;
		}

		const TArray<TSharedPtr<FJsonValue>>* Keys = nullptr;
		if (!Source->TryGetArrayField(TEXT("keys"), Keys) || !Keys || Keys->Num() < 2 || Keys->Num() > 64)
		{
			OutError = TEXT("A curve data interface needs between 2 and 64 keys.");
			return false;
		}

		struct FParsedKey
		{
			float Time = 0.0f;
			float Value = 0.0f;
			ERichCurveInterpMode Interp = RCIM_Cubic;
		};
		TArray<FParsedKey> Parsed;
		Parsed.Reserve(Keys->Num());
		for (int32 Index = 0; Index < Keys->Num(); ++Index)
		{
			const TSharedPtr<FJsonObject>* KeyObject = nullptr;
			double Time = 0.0;
			double Value = 0.0;
			if (!(*Keys)[Index].IsValid() || !(*Keys)[Index]->TryGetObject(KeyObject) || !KeyObject
				|| !(*KeyObject)->TryGetNumberField(TEXT("time"), Time)
				|| !(*KeyObject)->TryGetNumberField(TEXT("value"), Value)
				|| !FMath::IsFinite(Time) || !FMath::IsFinite(Value))
			{
				OutError = FString::Printf(TEXT("Curve key %d needs finite numeric time and value."), Index);
				return false;
			}
			if (!Parsed.IsEmpty() && Time <= Parsed.Last().Time)
			{
				OutError = TEXT("Curve key times must be strictly increasing.");
				return false;
			}

			FString Interp;
			(*KeyObject)->TryGetStringField(TEXT("interp"), Interp);
			ERichCurveInterpMode Mode = RCIM_Cubic;
			if (Interp.Equals(TEXT("linear"), ESearchCase::IgnoreCase))
			{
				Mode = RCIM_Linear;
			}
			else if (Interp.Equals(TEXT("constant"), ESearchCase::IgnoreCase))
			{
				Mode = RCIM_Constant;
			}
			else if (!Interp.IsEmpty() && !Interp.Equals(TEXT("cubic"), ESearchCase::IgnoreCase))
			{
				OutError = FString::Printf(TEXT("Curve key %d interp must be linear, cubic or constant."), Index);
				return false;
			}
			Parsed.Add({ static_cast<float>(Time), static_cast<float>(Value), Mode });
		}

		FloatCurve->Curve.Reset();
		for (const FParsedKey& Key : Parsed)
		{
			const FKeyHandle Handle = FloatCurve->Curve.AddKey(Key.Time, Key.Value);
			FloatCurve->Curve.SetKeyInterpMode(Handle, Key.Interp);
		}
		FloatCurve->Curve.AutoSetTangents();
	}
	// FName lookup is case-insensitive. Track the resolved Seed property instead of the JSON key text.
	FProperty* ImportedCurlSeed = nullptr;
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : RequestedProperties)
	{
		// Names were checked before Modify. ImportValue is the remaining apply-time rejection, and it
		// can run only after the data interface exists.
		FProperty* Property = DataInterface.GetClass()->FindPropertyByName(FName(*Pair.Key));
		if (!Property)
		{
			OutError = FString::Printf(TEXT("Property %s does not exist on %s."), *Pair.Key, *DataInterface.GetClass()->GetName());
			return false;
		}
		if (!VFXForgeNiagaraPropertyCodec::ImportValue(*Property, Pair.Value, &DataInterface, OutError))
		{
			return false;
		}
		if (Property->GetFName() == GET_MEMBER_NAME_CHECKED(UNiagaraDataInterfaceCurlNoise, Seed))
		{
			ImportedCurlSeed = Property;
		}
	}
	UNiagaraDataInterfaceCurlNoise* CurlNoise = Cast<UNiagaraDataInterfaceCurlNoise>(&DataInterface);
	if (CurlNoise && ImportedCurlSeed)
	{
		FPropertyChangedEvent SeedChanged(ImportedCurlSeed, EPropertyChangeType::ValueSet);
		CurlNoise->PostEditChangeProperty(SeedChanged);
	}
	else
	{
		DataInterface.PostEditChange();
	}
	if (UNiagaraDataInterfaceCurveBase* Curve = Cast<UNiagaraDataInterfaceCurveBase>(&DataInterface))
	{
		Curve->UpdateLUT();
	}
	return true;
}

bool FindUniqueDataInterfaceInput(
	UNiagaraSystem& System,
	const FResolvedModule& Target,
	UNiagaraNodeFunctionCall& FunctionNode,
	const FString& Category,
	FNiagaraVariable& OutVariable,
	FString& OutError)
{
	TArray<FNiagaraVariable> Inputs;
	TSet<FNiagaraVariable> Hidden;
	const FCompileConstantResolver Resolver = Target.Emitter.Emitter
		? FCompileConstantResolver(Target.Emitter, Target.Stage.Usage)
		: FCompileConstantResolver(&System, Target.Stage.Usage);
	FNiagaraStackGraphUtilities::GetStackFunctionInputs(
		FunctionNode,
		Inputs,
		Hidden,
		Resolver,
		FNiagaraStackGraphUtilities::ENiagaraGetStackFunctionInputPinsOptions::AllInputs,
		/*bIgnoreDisabled=*/true);
	int32 Matches = 0;
	for (const FNiagaraVariable& Candidate : Inputs)
	{
		if (!Candidate.GetType().IsDataInterface())
		{
			continue;
		}
		TSet<FName> Allowed;
		FString Ignored;
		if (ResolveDataInterfaceCategory(Candidate.GetType().GetClass(), Category, Allowed, Ignored))
		{
			OutVariable = Candidate;
			++Matches;
		}
	}
	if (Matches != 1)
	{
		OutError = FString::Printf(
			TEXT("%s exposes %d allowlisted %s Data Interface inputs; exactly one is required for category fallback."),
			*FunctionNode.GetFunctionName(), Matches, *Category);
		return false;
	}
	return true;
}

bool ApplySource(
	UNiagaraSystem& System,
	const FResolvedModule& Target,
	UNiagaraNodeFunctionCall& FunctionNode,
	const FNiagaraVariable& InputVariable,
	const TSharedPtr<FJsonObject>& Source,
	FString& OutError);

bool ApplyDynamicChildren(
	UNiagaraSystem& System,
	const FResolvedModule& Target,
	UNiagaraNodeFunctionCall& DynamicNode,
	const TSharedPtr<FJsonObject>& Source,
	FString& OutError)
{
	const TArray<TSharedPtr<FJsonValue>>* Inputs = nullptr;
	if (!Source->TryGetArrayField(TEXT("inputs"), Inputs) || !Inputs)
	{
		return true;
	}
	TSet<FString> AppliedNames;
	for (const TSharedPtr<FJsonValue>& Value : *Inputs)
	{
		const TSharedPtr<FJsonObject>* Entry = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(Entry) || !Entry)
		{
			OutError = TEXT("A dynamic input child entry was not an object.");
			return false;
		}
		FString InputName;
		const TSharedPtr<FJsonObject>* Child = nullptr;
		(*Entry)->TryGetStringField(TEXT("input_name"), InputName);
		(*Entry)->TryGetObjectField(TEXT("source"), Child);
		if (AppliedNames.Contains(InputName.ToLower()))
		{
			OutError = FString::Printf(TEXT("Dynamic input child %s was specified more than once."), *InputName);
			return false;
		}
		AppliedNames.Add(InputName.ToLower());
		FNiagaraVariable ChildVariable;
		if (!FindDeclaredInput(System, Target, DynamicNode, InputName, ChildVariable, OutError))
		{
			FString ChildKind;
			FString Category;
			(*Child)->TryGetStringField(TEXT("kind"), ChildKind);
			(*Child)->TryGetStringField(TEXT("interface"), Category);
			if (!ChildKind.Equals(TEXT("data_interface"), ESearchCase::IgnoreCase)
				|| !FindUniqueDataInterfaceInput(System, Target, DynamicNode, Category, ChildVariable, OutError))
			{
				return false;
			}
			OutError.Reset();
		}
		if (!ApplySource(System, Target, DynamicNode, ChildVariable, *Child, OutError))
		{
			return false;
		}
	}
	return true;
}

bool ApplySource(
	UNiagaraSystem& System,
	const FResolvedModule& Target,
	UNiagaraNodeFunctionCall& FunctionNode,
	const FNiagaraVariable& InputVariable,
	const TSharedPtr<FJsonObject>& Source,
	FString& OutError)
{
	const FNiagaraParameterHandle AliasedHandle =
		FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(
			InputVariable.GetName(), FName(*FunctionNode.GetFunctionName()));
	UEdGraphPin& OverridePin = FNiagaraStackGraphUtilities::GetOrCreateStackFunctionInputOverridePin(
		FunctionNode,
		AliasedHandle,
		InputVariable.GetType(),
		FindInputScriptVariableId(FunctionNode, InputVariable),
		FGuid());

	FString Kind;
	Source->TryGetStringField(TEXT("kind"), Kind);
	Kind = Kind.ToLower();
	if (Kind == TEXT("literal"))
	{
		return ApplyLiteral(OverridePin, InputVariable, Source->TryGetField(TEXT("value")), OutError);
	}
	if (Kind == TEXT("linked_parameter"))
	{
		FString ParameterName;
		Source->TryGetStringField(TEXT("parameter_name"), ParameterName);
		FNiagaraVariableBase Parameter;
		TSet<FNiagaraVariableBase> Known;
		if (!ResolveLinkedUserParameter(System, ParameterName, InputVariable.GetType(), Parameter, Known, OutError))
		{
			return false;
		}
		ClearOverrideSource(OverridePin);
		FNiagaraStackGraphUtilities::SetLinkedParameterValueForFunctionInput(
			OverridePin, Parameter, Known, ENiagaraDefaultMode::FailIfPreviouslyNotSet, FGuid());
		return OverridePin.LinkedTo.Num() == 1;
	}
	if (Kind == TEXT("dynamic_input"))
	{
		FString ScriptPath;
		Source->TryGetStringField(TEXT("script_path"), ScriptPath);
		UNiagaraScript* Script = LoadObject<UNiagaraScript>(nullptr, *ScriptPath);
		if (!Script || Script->GetUsage() != ENiagaraScriptUsage::DynamicInput)
		{
			OutError = FString::Printf(TEXT("%s is not a Niagara Dynamic Input script."), *ScriptPath);
			return false;
		}
		ClearOverrideSource(OverridePin);
		UNiagaraNodeFunctionCall* DynamicNode = nullptr;
		FNiagaraStackGraphUtilities::SetDynamicInputForFunctionInput(
			OverridePin, Script, DynamicNode, FGuid(), FString(), FGuid());
		if (!DynamicNode)
		{
			OutError = FString::Printf(TEXT("Attaching dynamic input %s produced no node."), *ScriptPath);
			return false;
		}
		return ApplyDynamicChildren(System, Target, *DynamicNode, Source, OutError);
	}
	if (Kind == TEXT("data_interface"))
	{
		if (!InputVariable.GetType().IsDataInterface())
		{
			OutError = FString::Printf(TEXT("Input %s is not a Data Interface input."), *InputVariable.GetName().ToString());
			return false;
		}
		FString Category;
		Source->TryGetStringField(TEXT("interface"), Category);
		TSet<FName> Allowed;
		if (!ResolveDataInterfaceCategory(InputVariable.GetType().GetClass(), Category, Allowed, OutError))
		{
			return false;
		}
		ClearOverrideSource(OverridePin);
		UNiagaraDataInterface* DataInterface = nullptr;
		FNiagaraStackGraphUtilities::SetDataInterfaceValueForFunctionInput(
			OverridePin,
			InputVariable.GetType().GetClass(),
			InputVariable.GetName().ToString(),
			DataInterface,
			FGuid());
		if (!DataInterface)
		{
			OutError = TEXT("Creating the requested Data Interface produced no object.");
			return false;
		}
		return ApplyDataInterfaceProperties(*DataInterface, Category, Source, OutError);
	}
	OutError = FString::Printf(TEXT("Unsupported source kind: %s."), *Kind);
	return false;
}

bool CompileSaveAndVerify(
	UNiagaraSystem& System,
	UPackage& Package,
	const FResolvedModule& Target,
	const bool bSaveAsset,
	TSharedPtr<FJsonObject>& OutResult)
{
	System.RequestCompile(false, nullptr, nullptr);
	System.WaitForCompilationComplete(false, false);
	if (System.HasOutstandingCompilationRequests())
	{
		const bool bRolledBack = UndoLastEdit(System);
		OutResult = SError(TEXT("COMPILE_PENDING"), TEXT("Niagara compilation remained pending after applying the source tree."));
		OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
		return false;
	}
	FString Detail;
	if (AnyCompileFailed(System, Target.Scripts, Detail))
	{
		const bool bRolledBack = UndoLastEdit(System);
		OutResult = SError(TEXT("COMPILE_ERRORS"), FString::Printf(TEXT("The source tree failed Niagara compilation (%s)."), *Detail));
		OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
		return false;
	}
	if (bSaveAsset && !UEditorLoadingAndSavingUtils::SavePackages({ &Package }, /*bOnlyDirty=*/false))
	{
		const bool bRolledBack = UndoLastEdit(System);
		OutResult = SError(TEXT("SAVE_FAILED"), TEXT("Saving failed after applying the source tree."));
		OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
		return false;
	}
	return true;
}
} // namespace

bool FVFXForgeNiagaraInputSourceOperations::SetModuleInputSource(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult,
	TFunction<bool(FString& OutErrorCode, FString& OutErrorMessage)>* OutPostCompileVerify)
{
	if (!IsInGameThread())
	{
		OutResult = SError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara input-source edits must run on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = SError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}
	FString AssetPath, EmitterName, StageLabel, ModuleName, InputName;
	const TSharedPtr<FJsonObject>* Source = nullptr;
	bool bSaveAsset = false;
	if (!Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty()
		|| !Input->TryGetStringField(TEXT("emitter_name"), EmitterName) || EmitterName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("stage"), StageLabel) || StageLabel.IsEmpty()
		|| !Input->TryGetStringField(TEXT("module_name"), ModuleName) || ModuleName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("input_name"), InputName) || InputName.IsEmpty()
		|| !Input->TryGetObjectField(TEXT("source"), Source) || !Source
		|| !Input->TryGetBoolField(TEXT("save_asset"), bSaveAsset))
	{
		OutResult = SError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("asset_path, emitter_name, stage, module_name, input_name, source and boolean save_asset are required."));
		return false;
	}
	int32 NodeCount = 0;
	FString ValidationError;
	if (!ValidateSourceTree(*Source, 1, NodeCount, ValidationError))
	{
		OutResult = SError(TEXT("INVALID_ARGUMENT"), ValidationError);
		return false;
	}

	FResolvedSystem Resolved;
	if (!ResolveSystemForEdit(AssetPath, Resolved, OutResult))
	{
		return false;
	}
	FResolvedModule Target;
	if (!ResolveModule(*Resolved.System, EmitterName, StageLabel, ModuleName, Target, OutResult))
	{
		return false;
	}
	FNiagaraVariable InputVariable;
	FString FindError;
	if (!FindDeclaredInput(*Resolved.System, Target, *Target.ModuleNode, InputName, InputVariable, FindError))
	{
		OutResult = SError(TEXT("INPUT_NOT_FOUND"), FindError);
		return false;
	}
	FString ExpectedType;
	if (Input->TryGetStringField(TEXT("expected_input_type"), ExpectedType)
		&& !ExpectedType.IsEmpty()
		&& !NamesEqual(ExpectedType, InputVariable.GetType().GetName()))
	{
		OutResult = SError(
			TEXT("INPUT_TYPE_MISMATCH"),
			FString::Printf(TEXT("Input type is %s, not expected %s."), *InputVariable.GetType().GetName(), *ExpectedType));
		return false;
	}

	// A category or property-name rejection has no serialized delta. Opening a transaction for it and
	// then calling UndoTransaction undoes the previous successful edit instead.
	FString PreflightError;
	if (!PrevalidateTopLevelDataInterfaceSource(InputVariable.GetType(), *Source, PreflightError))
	{
		OutResult = SError(TEXT("APPLY_FAILED"), PreflightError);
		OutResult->SetBoolField(TEXT("rollback_succeeded"), false);
		return false;
	}

	const bool bDeferCompilation = (OutPostCompileVerify != nullptr);
	FString ApplyError;
	{
		FScopedTransaction Transaction(LOCTEXT("SetNiagaraModuleInputSource", "Set Niagara Module Input Source"), !bDeferCompilation);
		Resolved.System->Modify();
		Target.ModuleNode->Modify();
		if (UEdGraph* Graph = Target.ModuleNode->GetGraph()) Graph->Modify();
		if (!ApplySource(*Resolved.System, Target, *Target.ModuleNode, InputVariable, *Source, ApplyError))
		{
			// Leave the transaction committed so UndoTransaction can restore graph nodes and objects.
		}
	}
	if (!ApplyError.IsEmpty())
	{
		const bool bRolledBack = bDeferCompilation ? false : UndoLastEdit(*Resolved.System);
		OutResult = SError(TEXT("APPLY_FAILED"), ApplyError);
		OutResult->SetBoolField(TEXT("rollback_succeeded"), bRolledBack);
		return false;
	}
	FString Kind;
	(*Source)->TryGetStringField(TEXT("kind"), Kind);
	const FString LowerKind = Kind.ToLower();
	if (bDeferCompilation)
	{
		TWeakObjectPtr<UNiagaraNodeFunctionCall> WeakModule(Target.ModuleNode);
		const FNiagaraParameterHandle Aliased = FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(
			InputVariable.GetName(), FName(*Target.ModuleNode->GetFunctionName()));
		const FName AliasedPinName = Aliased.GetParameterHandleString();
		const FString InputNameCopy = InputVariable.GetName().ToString();
		const bool bExpectLink = (LowerKind != TEXT("literal"));
		*OutPostCompileVerify = [WeakModule, AliasedPinName, InputNameCopy, bExpectLink](FString& OutCode, FString& OutMessage) -> bool
		{
			UNiagaraNodeFunctionCall* Mod = WeakModule.Get();
			const UEdGraphPin* Pin = Mod ? VFXForgeNiagaraStackAccess::FindStackFunctionInputOverridePin(*Mod, AliasedPinName) : nullptr;
			if (!Pin || (bExpectLink && Pin->LinkedTo.IsEmpty()))
			{
				OutCode = TEXT("VALUE_NOT_PERSISTED");
				OutMessage = FString::Printf(TEXT("The input source override on %s did not survive batch compilation."), *InputNameCopy);
				return false;
			}
			return true;
		};
	}
	else if (!CompileSaveAndVerify(*Resolved.System, *Resolved.Package, Target, bSaveAsset, OutResult))
	{
		return false;
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), Resolved.System->GetPathName());
	OutResult->SetStringField(TEXT("emitter_name"), Target.EmitterDisplayName);
	OutResult->SetStringField(TEXT("stage"), Target.Stage.Label);
	OutResult->SetStringField(TEXT("module_name"), Target.ModuleNode->GetFunctionName());
	OutResult->SetStringField(TEXT("input_name"), InputVariable.GetName().ToString());
	OutResult->SetStringField(TEXT("input_type"), InputVariable.GetType().GetName());
	OutResult->SetStringField(TEXT("source_kind"), LowerKind);
	OutResult->SetNumberField(TEXT("source_node_count"), NodeCount);
	OutResult->SetStringField(TEXT("compile_status"), bDeferCompilation ? TEXT("deferred_to_batch") : TEXT("compiled"));
	OutResult->SetBoolField(TEXT("saved"), !bDeferCompilation && bSaveAsset);
	OutResult->SetBoolField(TEXT("package_dirty"), Resolved.Package->IsDirty());
	return true;
}

bool FVFXForgeNiagaraInputSourceOperations::SetModuleInputRandomRange(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult,
	TFunction<bool(FString& OutErrorCode, FString& OutErrorMessage)>* OutPostCompileVerify)
{
	if (!Input.IsValid())
	{
		OutResult = SError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}
	FString RangeType;
	if (!Input->TryGetStringField(TEXT("range_type"), RangeType) || RangeType.IsEmpty())
	{
		OutResult = SError(TEXT("INVALID_ARGUMENT"), TEXT("range_type is required."));
		return false;
	}
	const TSharedPtr<FJsonValue> Minimum = Input->TryGetField(TEXT("minimum"));
	const TSharedPtr<FJsonValue> Maximum = Input->TryGetField(TEXT("maximum"));
	if (!Minimum.IsValid() || !Maximum.IsValid())
	{
		OutResult = SError(TEXT("INVALID_ARGUMENT"), TEXT("minimum and maximum are required."));
		return false;
	}

	FString ScriptPath;
	const FString Lower = RangeType.ToLower();
	if (Lower == TEXT("float")) ScriptPath = TEXT("/Niagara/DynamicInputs/UniformRange/V2/RandomRangeFloat.RandomRangeFloat");
	else if (Lower == TEXT("int")) ScriptPath = TEXT("/Niagara/DynamicInputs/UniformRange/V2/RandomRangeInt.RandomRangeInt");
	else if (Lower == TEXT("vec2")) ScriptPath = TEXT("/Niagara/DynamicInputs/UniformRange/V2/RandomRangeVector2D.RandomRangeVector2D");
	else if (Lower == TEXT("vec3")) ScriptPath = TEXT("/Niagara/DynamicInputs/UniformRange/V2/RandomRangeVector.RandomRangeVector");
	else if (Lower == TEXT("vec4")) ScriptPath = TEXT("/Niagara/DynamicInputs/UniformRange/V2/RandomRangeVector4.RandomRangeVector4");
	else if (Lower == TEXT("color")) ScriptPath = TEXT("/Niagara/DynamicInputs/UniformRange/V2/UniformRangedLinearColor.UniformRangedLinearColor");
	else
	{
		OutResult = SError(TEXT("INVALID_ARGUMENT"), TEXT("range_type must be float, int, vec2, vec3, vec4 or color."));
		return false;
	}

	TSharedRef<FJsonObject> Source = MakeShared<FJsonObject>();
	Source->SetStringField(TEXT("kind"), TEXT("dynamic_input"));
	Source->SetStringField(TEXT("script_path"), ScriptPath);
	TArray<TSharedPtr<FJsonValue>> Children;
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : {
		TPair<FString, TSharedPtr<FJsonValue>>(TEXT("Minimum"), Minimum),
		TPair<FString, TSharedPtr<FJsonValue>>(TEXT("Maximum"), Maximum) })
	{
		TSharedRef<FJsonObject> Literal = MakeShared<FJsonObject>();
		Literal->SetStringField(TEXT("kind"), TEXT("literal"));
		Literal->SetField(TEXT("value"), Pair.Value);
		TSharedRef<FJsonObject> Child = MakeShared<FJsonObject>();
		Child->SetStringField(TEXT("input_name"), Pair.Key);
		Child->SetObjectField(TEXT("source"), Literal);
		Children.Add(MakeShared<FJsonValueObject>(Child));
	}
	Source->SetArrayField(TEXT("inputs"), Children);

	TSharedRef<FJsonObject> Forward = MakeShared<FJsonObject>();
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Input->Values)
	{
		if (Pair.Key != TEXT("range_type") && Pair.Key != TEXT("minimum") && Pair.Key != TEXT("maximum"))
		{
			Forward->SetField(Pair.Key, Pair.Value);
		}
	}
	Forward->SetObjectField(TEXT("source"), Source);
	return SetModuleInputSource(Forward, OutResult, OutPostCompileVerify);
}

#if WITH_DEV_AUTOMATION_TESTS
bool FVFXForgeNiagaraInputSourceOperations::bInjectFailurePostStoreMutation = false;
#endif

namespace
{
bool HasLocalChildDefault(const UNiagaraNodeFunctionCall& Node, const FNiagaraVariable& Variable)
{
	const UNiagaraGraph* Graph = Node.GetCalledGraph();
	const UNiagaraScriptVariable* Metadata = Graph ? Graph->GetScriptVariable(Variable.GetName()) : nullptr;
	if (!Metadata || Metadata->DefaultMode != ENiagaraDefaultMode::Value || !Metadata->GetDefaultValueData()) return false;
	// Map Get lives in NiagaraEditor/Private. Read its reflected GUID pairing without modifying it.
	bool bFound = false;
	for (const UEdGraphNode* GraphNode : Graph->Nodes)
	{
		const FMapProperty* PairProperty = GraphNode ? FindFProperty<FMapProperty>(GraphNode->GetClass(), TEXT("PinOutputToPinDefaultPersistentId")) : nullptr;
		if (!PairProperty) continue;
		FScriptMapHelper Pairs(PairProperty, PairProperty->ContainerPtrToValuePtr<void>(GraphNode));
		for (const UEdGraphPin* Output : GraphNode->Pins)
		{
			if (!Output || Output->Direction != EGPD_Output || Output->PinName != Variable.GetName() || Output->bOrphanedPin) continue;
			bool bPaired = false;
			for (int32 Index = 0; Index < Pairs.GetMaxIndex(); ++Index)
			{
				if (!Pairs.IsValidIndex(Index) || *reinterpret_cast<const FGuid*>(Pairs.GetKeyPtr(Index)) != Output->PersistentGuid) continue;
				const FGuid DefaultGuid = *reinterpret_cast<const FGuid*>(Pairs.GetValuePtr(Index));
				for (const UEdGraphPin* Default : GraphNode->Pins)
				{
					if (Default && Default->Direction == EGPD_Input && Default->PersistentGuid == DefaultGuid)
					{
						if (Default->bOrphanedPin || !Default->LinkedTo.IsEmpty()) return false;
						bPaired = true;
					}
				}
			}
			if (!bPaired) return false;
			bFound = true;
		}
	}
	return bFound;
}

void FindAffectedScriptsLocal(
	UNiagaraSystem* System,
	const FResolvedModule& Target,
	TArray<UNiagaraScript*>& OutAffectedScripts)
{
	if (System)
	{
		if (UNiagaraScript* SpawnScript = System->GetSystemSpawnScript())
		{
			OutAffectedScripts.AddUnique(SpawnScript);
		}
		if (UNiagaraScript* UpdateScript = System->GetSystemUpdateScript())
		{
			OutAffectedScripts.AddUnique(UpdateScript);
		}
	}

	if (FVersionedNiagaraEmitterData* EmitterData = Target.Emitter.GetEmitterData())
	{
		TArray<UNiagaraScript*> EmitterScripts;
		EmitterData->GetScripts(EmitterScripts, /*bCompilableOnly=*/false);
		for (UNiagaraScript* Script : EmitterScripts)
		{
			if (!Script)
			{
				continue;
			}
			if (Target.Stage.Usage == ENiagaraScriptUsage::ParticleEventScript)
			{
				if (Script->GetUsage() == ENiagaraScriptUsage::ParticleEventScript
					&& Script->GetUsageId() == Target.Stage.UsageId)
				{
					OutAffectedScripts.AddUnique(Script);
					break;
				}
			}
			else if (Script->ContainsUsage(Target.Stage.Usage))
			{
				OutAffectedScripts.AddUnique(Script);
			}
		}
	}

}
} // namespace

bool FVFXForgeNiagaraInputSourceOperations::SetModuleChildLiteral(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = SError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Niagara child literal edits must run on the game thread."));
		return false;
	}
	if (!Input.IsValid())
	{
		OutResult = SError(TEXT("INVALID_ARGUMENT"), TEXT("Input object is required."));
		return false;
	}

	FString AssetPath, EmitterName, StageLabel, ModuleName;
	FString ParentInputName, ChildInputName;
	FString ExpectedDynamicScript, ExpectedDynamicFunctionName;
	FString InputType;
	bool bSaveAsset = false;
	// TryGetBoolField also coerces strings/numbers; control flags require JSON booleans.
	auto ReadBoolean = [&](const TCHAR* Name, bool& OutValue)
	{
		const TSharedPtr<FJsonValue> Flag = Input->TryGetField(Name);
		return Flag.IsValid() && Flag->Type == EJson::Boolean && Flag->TryGetBool(OutValue);
	};

	if (!Input->TryGetStringField(TEXT("asset_path"), AssetPath) || AssetPath.IsEmpty()
		|| !Input->TryGetStringField(TEXT("emitter_name"), EmitterName) || EmitterName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("stage"), StageLabel) || StageLabel.IsEmpty()
		|| !Input->TryGetStringField(TEXT("module_name"), ModuleName) || ModuleName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("parent_input_name"), ParentInputName) || ParentInputName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("child_input_name"), ChildInputName) || ChildInputName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("expected_dynamic_script"), ExpectedDynamicScript) || ExpectedDynamicScript.IsEmpty()
		|| !Input->TryGetStringField(TEXT("expected_dynamic_function_name"), ExpectedDynamicFunctionName) || ExpectedDynamicFunctionName.IsEmpty()
		|| !Input->TryGetStringField(TEXT("input_type"), InputType) || InputType.IsEmpty()
		|| !Input->HasField(TEXT("value"))
		|| !ReadBoolean(TEXT("save_asset"), bSaveAsset))
	{
		OutResult = SError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("asset_path, emitter_name, stage, module_name, parent_input_name, child_input_name, ")
			TEXT("expected_dynamic_script, expected_dynamic_function_name, input_type, value and boolean save_asset are required."));
		return false;
	}

	bool bDryRun = true;
	bool bCompile = true;
	if ((Input->HasField(TEXT("dry_run")) && !ReadBoolean(TEXT("dry_run"), bDryRun))
		|| (Input->HasField(TEXT("compile")) && !ReadBoolean(TEXT("compile"), bCompile))
		|| (bSaveAsset && !bCompile))
	{
		OutResult = SError(TEXT("INVALID_ARGUMENT"), TEXT("dry_run and compile must be booleans; saving requires compilation."));
		return false;
	}

	const TSharedPtr<FJsonValue> Value = Input->TryGetField(TEXT("value"));

	FResolvedSystem Resolved;
	if (!ResolveSystemForEdit(AssetPath, Resolved, OutResult))
	{
		return false;
	}

	FResolvedModule Target;
	if (!ResolveModule(*Resolved.System, EmitterName, StageLabel, ModuleName, Target, OutResult))
	{
		return false;
	}
	if (!Resolved.System->ShouldUseRapidIterationParameters())
	{
		OutResult = SError(TEXT("RAPID_ITERATION_DISABLED"), TEXT("The system does not use rapid iteration parameters."));
		return false;
	}

	FNiagaraVariable ParentVariable;
	FString ParentFindError;
	if (!FindDeclaredInput(*Resolved.System, Target, *Target.ModuleNode, ParentInputName, ParentVariable, ParentFindError))
	{
		OutResult = SError(TEXT("INPUT_NOT_FOUND"), ParentFindError);
		return false;
	}

	const FNiagaraParameterHandle ParentAliasedHandle =
		FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(
			ParentVariable.GetName(), FName(*Target.ModuleNode->GetFunctionName()));

	const UEdGraphPin* ParentOverridePin =
		VFXForgeNiagaraStackAccess::FindStackFunctionInputOverridePin(*Target.ModuleNode, ParentAliasedHandle.GetParameterHandleString());

	if (!ParentOverridePin || ParentOverridePin->LinkedTo.Num() != 1)
	{
		OutResult = SError(
			TEXT("PARENT_NOT_DYNAMIC_INPUT"),
			FString::Printf(TEXT("Parent input %s has no dynamic input override."), *ParentInputName));
		return false;
	}

	UEdGraphNode* OwningNode = ParentOverridePin->LinkedTo[0]->GetOwningNode();
	UNiagaraNodeFunctionCall* DynamicNode = Cast<UNiagaraNodeFunctionCall>(OwningNode);
	if (!DynamicNode || !DynamicNode->FunctionScript || DynamicNode->GetCalledUsage() != ENiagaraScriptUsage::DynamicInput)
	{
		OutResult = SError(
			TEXT("PARENT_NOT_DYNAMIC_INPUT"),
			TEXT("Parent input override is not connected to a function call node."));
		return false;
	}

	const FString ActualFunctionName = DynamicNode->GetFunctionName();
	FString ActualScriptPath;
	if (DynamicNode->FunctionScript)
	{
		ActualScriptPath = DynamicNode->FunctionScript->GetPathName();
	}
	else if (!DynamicNode->FunctionScriptAssetObjectPath.IsNone())
	{
		ActualScriptPath = DynamicNode->FunctionScriptAssetObjectPath.ToString();
	}

	if (!NamesEqual(ActualFunctionName, ExpectedDynamicFunctionName)
		|| (!ExpectedDynamicScript.IsEmpty() && !ActualScriptPath.Equals(ExpectedDynamicScript, ESearchCase::IgnoreCase)))
	{
		OutResult = SError(
			TEXT("DYNAMIC_IDENTITY_MISMATCH"),
			FString::Printf(
				TEXT("Expected dynamic node %s (%s), but found %s (%s)."),
				*ExpectedDynamicFunctionName, *ExpectedDynamicScript,
				*ActualFunctionName, *ActualScriptPath));
		return false;
	}

	FNiagaraVariable ChildVariable;
	FString ChildFindError;
	if (!FindDeclaredInput(*Resolved.System, Target, *DynamicNode, ChildInputName, ChildVariable, ChildFindError))
	{
		OutResult = SError(TEXT("INPUT_NOT_FOUND"), ChildFindError);
		return false;
	}

	if (ChildVariable.GetType().IsStatic() || ChildVariable.GetType().IsEnum()
		|| ChildVariable.GetType() == FNiagaraTypeDefinition::GetBoolDef()
		|| ChildVariable.GetType().IsUObject())
	{
		OutResult = SError(
			TEXT("UNSUPPORTED_INPUT_TYPE"),
			FString::Printf(
				TEXT("Child input %s type %s is not an eligible rapid iteration type."),
				*ChildInputName, *ChildVariable.GetType().GetName()));
		return false;
	}

	const FNiagaraParameterHandle ChildAliasedHandle =
		FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(
			ChildVariable.GetName(), FName(*DynamicNode->GetFunctionName()));

	const UEdGraphPin* ChildOverridePin =
		VFXForgeNiagaraStackAccess::FindStackFunctionInputOverridePin(*DynamicNode, ChildAliasedHandle.GetParameterHandleString());

	if (ChildOverridePin != nullptr)
	{
		OutResult = SError(
			TEXT("CHILD_HAS_OVERRIDE"),
			FString::Printf(
				TEXT("Child input %s has a graph or stack override pin. Surgical editing modifies existing rapid iteration literals only."),
				*ChildInputName));
		return false;
	}

	if (!HasLocalChildDefault(*DynamicNode, ChildVariable))
	{
		OutResult = SError(TEXT("CHILD_DEFAULT_NOT_LOCAL"), TEXT("The child must have a verified unlinked local default."));
		return false;
	}
	TArray<FNiagaraVariable> ChildInputs;
	TSet<FNiagaraVariable> HiddenInputs;
	const FCompileConstantResolver ChildResolver = Target.Emitter.Emitter
		? FCompileConstantResolver(Target.Emitter, Target.Stage.Usage)
		: FCompileConstantResolver(Resolved.System, Target.Stage.Usage);
	FNiagaraStackGraphUtilities::GetStackFunctionInputs(*DynamicNode, ChildInputs, HiddenInputs, ChildResolver,
		FNiagaraStackGraphUtilities::ENiagaraGetStackFunctionInputPinsOptions::AllInputs, true);
	if (HiddenInputs.Contains(ChildVariable))
	{
		OutResult = SError(TEXT("CHILD_INPUT_HIDDEN"), TEXT("The child is hidden by the current graph input filter."));
		return false;
	}
	const FNiagaraTypeDefinition* TypeDef = VFXForgeNiagaraValueCodec::ResolveWritableType(InputType.ToLower());
	if (!TypeDef || *TypeDef != ChildVariable.GetType())
	{
		OutResult = SError(
			TEXT("INPUT_TYPE_MISMATCH"),
			FString::Printf(
				TEXT("Child input type is %s, not expected %s."),
				*ChildVariable.GetType().GetName(), *InputType));
		return false;
	}

	TArray<uint8> NewBytes;
	FString EncodeError;
	if (!VFXForgeNiagaraValueCodec::EncodeValue(*TypeDef, Value, NewBytes, EncodeError))
	{
		OutResult = SError(TEXT("INVALID_ARGUMENT"), EncodeError);
		return false;
	}
	if (NewBytes.Num() != TypeDef->GetSize())
	{
		OutResult = SError(TEXT("INVALID_ARGUMENT"), TEXT("Encoded byte count does not match type size."));
		return false;
	}

	const FNiagaraVariable RapidIterationVariable = FNiagaraUtilities::ConvertVariableToRapidIterationConstantName(
		FNiagaraVariable(*TypeDef, ChildAliasedHandle.GetParameterHandleString()),
		Target.EmitterUniqueName.IsEmpty() ? nullptr : *Target.EmitterUniqueName,
		Target.Stage.Usage);

	UNiagaraScript* PrimaryScript = Target.Scripts.Num() > 0 ? Target.Scripts[0] : nullptr;
	if (!PrimaryScript || !PrimaryScript->RapidIterationParameters.GetParameterData(RapidIterationVariable))
	{
		OutResult = SError(
			TEXT("RAPID_ITERATION_NOT_FOUND"),
			FString::Printf(
				TEXT("Child input %s does not have an existing rapid iteration constant in stage %s. Default promotion is not supported in v1."),
				*ChildInputName, *Target.Stage.Label));
		return false;
	}

	if (bDryRun)
	{
		OutResult = MakeShared<FJsonObject>();
		OutResult->SetBoolField(TEXT("success"), true);
		OutResult->SetBoolField(TEXT("dry_run"), true);
		OutResult->SetStringField(TEXT("asset_path"), Resolved.System->GetPathName());
		OutResult->SetStringField(TEXT("emitter_name"), Target.EmitterDisplayName);
		OutResult->SetStringField(TEXT("stage"), Target.Stage.Label);
		OutResult->SetStringField(TEXT("module_name"), Target.ModuleNode->GetFunctionName());
		OutResult->SetStringField(TEXT("parent_input_name"), ParentVariable.GetName().ToString());
		OutResult->SetStringField(TEXT("child_input_name"), ChildVariable.GetName().ToString());
		OutResult->SetStringField(TEXT("dynamic_function_name"), ActualFunctionName);
		OutResult->SetStringField(TEXT("dynamic_script_path"), ActualScriptPath);
		OutResult->SetStringField(TEXT("input_type"), ChildVariable.GetType().GetName());
		OutResult->SetStringField(TEXT("compile_status"), TEXT("not_requested"));
		OutResult->SetBoolField(TEXT("saved"), false);
		OutResult->SetBoolField(TEXT("package_dirty"), Resolved.Package->IsDirty());
		return true;
	}

	TArray<UNiagaraScript*> AffectedScripts;
	FindAffectedScriptsLocal(Resolved.System, Target, AffectedScripts);
	if (!AffectedScripts.Contains(PrimaryScript))
	{
		OutResult = SError(TEXT("SOURCE_SCRIPT_NOT_AFFECTED"), TEXT("Native affected-script membership does not include the owning source."));
		return false;
	}
	for (const UNiagaraScript* Script : AffectedScripts)
	{
		if (Script->GetOutermost() != Resolved.Package)
		{
			OutResult = SError(TEXT("EXTERNAL_SCRIPT_PACKAGE"), TEXT("v1 does not edit external emitter packages."));
			return false;
		}
	}

	struct FScriptStoreSnapshot
	{
		UNiagaraScript* Script = nullptr;
		TArray<uint8> PreviousBytes;
		bool bCreated = false;
	};
	TArray<FScriptStoreSnapshot> Snapshots;
	Snapshots.Reserve(AffectedScripts.Num());
	for (UNiagaraScript* Script : AffectedScripts)
	{
		if (!Script)
		{
			continue;
		}
		FScriptStoreSnapshot Snapshot;
		Snapshot.Script = Script;
		if (const uint8* ExistingData = Script->RapidIterationParameters.GetParameterData(RapidIterationVariable))
		{
			Snapshot.PreviousBytes.Append(ExistingData, TypeDef->GetSize());
			Snapshot.bCreated = false;
		}
		else
		{
			Snapshot.bCreated = true;
		}
		Snapshots.Add(MoveTemp(Snapshot));
	}

	TMap<UPackage*, bool> OriginalDirty;
	OriginalDirty.Add(Resolved.Package, Resolved.Package->IsDirty());
	for (const FScriptStoreSnapshot& Snapshot : Snapshots)
	{
		UPackage* Package = Snapshot.Script->GetOutermost();
		OriginalDirty.Add(Package, Package->IsDirty());
	}

	FScopedTransaction Transaction(LOCTEXT("SetNiagaraModuleChildLiteral", "Set Niagara Module Child Literal"));
	Resolved.System->Modify();
	for (const FScriptStoreSnapshot& Snapshot : Snapshots)
	{
		Snapshot.Script->Modify();
	}

	bool bCompilationRequested = false;
	bool bRollbackSucceeded = false;
	auto RollBack = [&Snapshots, &RapidIterationVariable, &Transaction, &OriginalDirty, &Resolved, &bCompilationRequested, &bRollbackSucceeded]()
	{
		for (const FScriptStoreSnapshot& Snapshot : Snapshots)
		{
			if (!Snapshot.Script)
			{
				continue;
			}
			if (Snapshot.bCreated)
			{
				Snapshot.Script->RapidIterationParameters.RemoveParameter(RapidIterationVariable);
			}
			else if (Snapshot.PreviousBytes.Num() > 0)
			{
				Snapshot.Script->RapidIterationParameters.SetParameterData(
					Snapshot.PreviousBytes.GetData(), RapidIterationVariable, /*bAddParameterIfMissing=*/false);
			}
			Snapshot.Script->RapidIterationParameters.PostGenericEditChange();
		}
		Transaction.Cancel();
		if (bCompilationRequested)
		{
			Resolved.System->RequestCompile(true, nullptr, nullptr);
			Resolved.System->WaitForCompilationComplete(false, false);
		}
		bRollbackSucceeded = true;
		for (const FScriptStoreSnapshot& Snapshot : Snapshots)
		{
			const uint8* Restored = Snapshot.Script->RapidIterationParameters.GetParameterData(RapidIterationVariable);
			bRollbackSucceeded &= Snapshot.bCreated ? Restored == nullptr
				: Restored && FMemory::Memcmp(Restored, Snapshot.PreviousBytes.GetData(), Snapshot.PreviousBytes.Num()) == 0;
		}
		if (bCompilationRequested)
		{
			FString Detail;
			TArray<UNiagaraScript*> Scripts;
			for (const FScriptStoreSnapshot& Snapshot : Snapshots) Scripts.Add(Snapshot.Script);
			bRollbackSucceeded &= !Resolved.System->HasOutstandingCompilationRequests()
				&& !AnyCompileFailed(*Resolved.System, Scripts, Detail);
		}
		for (const auto& Entry : OriginalDirty) Entry.Key->SetDirtyFlag(Entry.Value);
	};
	for (const FScriptStoreSnapshot& Snapshot : Snapshots)
	{
		if (!Snapshot.Script->RapidIterationParameters.SetParameterData(NewBytes.GetData(), RapidIterationVariable, true))
		{
			RollBack();
			OutResult = SError(TEXT("APPLY_FAILED"), TEXT("Writing a synchronized store failed."));
			OutResult->SetBoolField(TEXT("rollback_succeeded"), bRollbackSucceeded);
			return false;
		}
		Snapshot.Script->RapidIterationParameters.PostGenericEditChange();
	}

#if WITH_DEV_AUTOMATION_TESTS
	if (bInjectFailurePostStoreMutation)
	{
		RollBack();
		OutResult = SError(TEXT("TEST_FAILURE_INJECTED"), TEXT("Simulated post-mutation failure for rollback verification."));
		OutResult->SetBoolField(TEXT("rollback_succeeded"), bRollbackSucceeded);
		return false;
	}
#endif

	if (bCompile)
	{
		bCompilationRequested = true;
		Resolved.System->RequestCompile(false, nullptr, nullptr);
		Resolved.System->WaitForCompilationComplete(false, false);
		FString CompileDetail;
		if (Resolved.System->HasOutstandingCompilationRequests() || AnyCompileFailed(*Resolved.System, AffectedScripts, CompileDetail))
		{
			RollBack();
			OutResult = SError(TEXT("COMPILE_ERRORS"), TEXT("Compilation failed after setting child literal."));
			OutResult->SetBoolField(TEXT("rollback_succeeded"), bRollbackSucceeded);
			return false;
		}
	}
	for (const FScriptStoreSnapshot& Snapshot : Snapshots)
	{
		const uint8* Data = Snapshot.Script->RapidIterationParameters.GetParameterData(RapidIterationVariable);
		// Compilation may prune a synchronized key that this particular script does not consume.
		// The owning source must retain it; surviving mirrored keys must agree.
		if ((!Data && Snapshot.Script == PrimaryScript)
			|| (Data && FMemory::Memcmp(Data, NewBytes.GetData(), NewBytes.Num()) != 0))
		{
			RollBack();
			OutResult = SError(TEXT("VALUE_NOT_PERSISTED"), TEXT("A synchronized store failed readback."));
			OutResult->SetBoolField(TEXT("rollback_succeeded"), bRollbackSucceeded);
			return false;
		}
	}

	if (bSaveAsset)
	{
		if (!bCompile)
		{
			RollBack();
			OutResult = SError(TEXT("SAVE_WITHOUT_COMPILE_REJECTED"), TEXT("Saving an asset requires compile verification first."));
			OutResult->SetBoolField(TEXT("rollback_succeeded"), bRollbackSucceeded);
			return false;
		}
		if (!UEditorLoadingAndSavingUtils::SavePackages({ Resolved.Package }, /*bOnlyDirty=*/false))
		{
			RollBack();
			OutResult = SError(TEXT("SAVE_FAILED"), TEXT("Failed to save asset package."));
			OutResult->SetBoolField(TEXT("rollback_succeeded"), bRollbackSucceeded);
			return false;
		}
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("asset_path"), Resolved.System->GetPathName());
	OutResult->SetStringField(TEXT("emitter_name"), Target.EmitterDisplayName);
	OutResult->SetStringField(TEXT("stage"), Target.Stage.Label);
	OutResult->SetStringField(TEXT("module_name"), Target.ModuleNode->GetFunctionName());
	OutResult->SetStringField(TEXT("parent_input_name"), ParentVariable.GetName().ToString());
	OutResult->SetStringField(TEXT("child_input_name"), ChildVariable.GetName().ToString());
	OutResult->SetStringField(TEXT("dynamic_function_name"), ActualFunctionName);
	OutResult->SetStringField(TEXT("dynamic_script_path"), ActualScriptPath);
	OutResult->SetStringField(TEXT("input_type"), ChildVariable.GetType().GetName());
	OutResult->SetStringField(TEXT("compile_status"), bCompile ? TEXT("compiled") : TEXT("not_requested"));
	OutResult->SetBoolField(TEXT("saved"), bSaveAsset);
	OutResult->SetBoolField(TEXT("package_dirty"), Resolved.Package->IsDirty());
	OutResult->SetNumberField(TEXT("affected_script_count"), AffectedScripts.Num());
	return true;
}

#undef LOCTEXT_NAMESPACE
