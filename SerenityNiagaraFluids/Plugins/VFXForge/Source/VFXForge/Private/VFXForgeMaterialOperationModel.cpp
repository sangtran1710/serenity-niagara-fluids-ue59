#include "VFXForgeMaterialOperationModel.h"
#include "VFXForgeDisplayText.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/EngineTypes.h"
#include "Engine/Texture.h"
#include "Materials/MaterialExpression.h"
#include "Materials/MaterialExpressionAbs.h"
#include "Materials/MaterialExpressionVertexNormalWS.h"
#include "Materials/MaterialExpressionObjectPositionWS.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "Materials/MaterialExpressionCameraPositionWS.h"
#include "Materials/MaterialExpressionPixelDepth.h"
#include "Materials/MaterialExpressionBumpOffset.h"
#include "Materials/MaterialExpressionNormalize.h"
#include "Materials/MaterialExpressionSceneTexture.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionAppendVector.h"
#include "Materials/MaterialExpressionCeil.h"
#include "Materials/MaterialExpressionClamp.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant2Vector.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionConstant4Vector.h"
#include "Materials/MaterialExpressionCosine.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionDepthFade.h"
#include "Materials/MaterialExpressionDivide.h"
#include "Materials/MaterialExpressionDotProduct.h"
#include "Materials/MaterialExpressionDynamicParameter.h"
#include "Materials/MaterialExpressionFresnel.h"
#include "Materials/MaterialExpressionFloor.h"
#include "Materials/MaterialExpressionFmod.h"
#include "Materials/MaterialExpressionFunctionInput.h"
#include "Materials/MaterialExpressionFunctionOutput.h"
#include "Materials/MaterialExpressionFrac.h"
#include "Materials/MaterialExpressionLength.h"
#include "Materials/MaterialExpressionMaterialFunctionCall.h"
#include "Materials/MaterialExpressionMax.h"
#include "Materials/MaterialExpressionMin.h"
#include "Materials/MaterialExpressionModulo.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionNamedReroute.h"
#include "Materials/MaterialExpressionReroute.h"
#include "Materials/MaterialExpressionNoise.h"
#include "Materials/MaterialExpressionOneMinus.h"
#include "Materials/MaterialExpressionPanner.h"
#include "Materials/MaterialExpressionParticleColor.h"
#include "Materials/MaterialExpressionParticleRandom.h"
#include "Materials/MaterialExpressionParticleRelativeTime.h"
#include "Materials/MaterialExpressionParticleSubUV.h"
#include "Materials/MaterialExpressionPower.h"
#include "Materials/MaterialExpressionRotator.h"
#include "Materials/MaterialExpressionRound.h"
#include "Materials/MaterialExpressionSaturate.h"
#include "Materials/MaterialExpressionSign.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSine.h"
#include "Materials/MaterialExpressionSmoothStep.h"
#include "Materials/MaterialExpressionSphereMask.h"
#include "Materials/MaterialExpressionStep.h"
#include "Materials/MaterialExpressionSubtract.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "Materials/MaterialExpressionTime.h"
#include "Materials/MaterialExpressionTruncate.h"
#include "Materials/MaterialExpressionVectorNoise.h"
#include "Materials/MaterialFunctionInterface.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/Guid.h"
#include "SceneTypes.h"
#include "UObject/UObjectGlobals.h"

namespace
{
bool HasOnlyProperties(const TSharedPtr<FJsonObject>& Properties, const TSet<FString>& AllowedProperties, FString& OutError)
{
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Properties->Values)
	{
		if (!AllowedProperties.Contains(Pair.Key))
		{
			OutError = FString::Printf(TEXT("Property %s is not allowed for this expression type."), *Pair.Key);
			return false;
		}
	}
	return true;
}

bool ReadOptionalFiniteNumber(const TSharedPtr<FJsonObject>& Properties, const FString& Name, double& OutValue, FString& OutError)
{
	if (!Properties->HasField(Name))
	{
		return true;
	}
	if (!Properties->TryGetNumberField(Name, OutValue) || !FMath::IsFinite(OutValue))
	{
		OutError = FString::Printf(TEXT("Property %s must be a finite number."), *Name);
		return false;
	}
	return true;
}

bool ValidateOptionalBoolean(const TSharedPtr<FJsonObject>& Properties, const FString& Name, FString& OutError)
{
	const TSharedPtr<FJsonValue> Value = Properties->TryGetField(Name);
	if (Value.IsValid() && Value->Type != EJson::Boolean)
	{
		OutError = FString::Printf(TEXT("Property %s must be a boolean."), *Name);
		return false;
	}
	return true;
}

bool ReadRequiredParameterName(const TSharedPtr<FJsonObject>& Properties, FString& OutError)
{
	FString ParameterName;
	if (!Properties->TryGetStringField(TEXT("parameter_name"), ParameterName) || ParameterName.IsEmpty())
	{
		OutError = TEXT("parameter_name must be a non-empty string.");
		return false;
	}
	return true;
}

bool ValidateColorDefaultValue(
	const TSharedPtr<FJsonObject>& Properties,
	const FString& ExpressionType,
	FString& OutError)
{
	if (!Properties->HasField(TEXT("default_value")))
	{
		return true;
	}

	const TSharedPtr<FJsonObject>* ValueObject = nullptr;
	if (!Properties->TryGetObjectField(TEXT("default_value"), ValueObject) || !ValueObject || !ValueObject->IsValid())
	{
		OutError = FString::Printf(
			TEXT("default_value for %s must be an object with r, g, b, and optional a."),
			*ExpressionType);
		return false;
	}

	const TSet<FString> AllowedComponents = { TEXT("r"), TEXT("g"), TEXT("b"), TEXT("a") };
	if (!HasOnlyProperties(*ValueObject, AllowedComponents, OutError))
	{
		return false;
	}
	for (const FString& Component : { FString(TEXT("r")), FString(TEXT("g")), FString(TEXT("b")) })
	{
		double Value = 0.0;
		if (!(*ValueObject)->TryGetNumberField(Component, Value) || !FMath::IsFinite(Value))
		{
			OutError = FString::Printf(TEXT("default_value.%s must be a finite number."), *Component);
			return false;
		}
	}
	double Alpha = 0.0;
	return ReadOptionalFiniteNumber(*ValueObject, TEXT("a"), Alpha, OutError);
}

// Validates an object field made of numeric components, e.g. value:{r,g} for Constant2Vector.
bool ValidateNumericComponents(
	const TSharedPtr<FJsonObject>& Properties,
	const FString& Field,
	const TArray<FString>& Components,
	FString& OutError)
{
	if (!Properties->HasField(Field))
	{
		return true;
	}
	const TSharedPtr<FJsonObject>* Object = nullptr;
	if (!Properties->TryGetObjectField(Field, Object) || !Object || !Object->IsValid())
	{
		OutError = FString::Printf(TEXT("%s must be an object with %s."), *Field, *FString::Join(Components, TEXT(", ")));
		return false;
	}
	if (!HasOnlyProperties(*Object, TSet<FString>(Components), OutError))
	{
		return false;
	}
	for (const FString& Component : Components)
	{
		double Value = 0.0;
		if (!ReadOptionalFiniteNumber(*Object, Component, Value, OutError))
		{
			OutError = FString::Printf(TEXT("%s.%s must be a finite number."), *Field, *Component);
			return false;
		}
	}
	return true;
}

bool ValidateOptionalInteger(const TSharedPtr<FJsonObject>& Properties, const FString& Name, const int32 MinValue, const int32 MaxValue, FString& OutError);

// group / sort_priority: how a parameter is organised in a Material Instance's details panel.
bool ValidateParameterMetadata(const TSharedPtr<FJsonObject>& Properties, FString& OutError)
{
	FString Group;
	if (Properties->HasField(TEXT("group")) && (!Properties->TryGetStringField(TEXT("group"), Group) || Group.Len() > 64))
	{
		OutError = TEXT("group must be a string of at most 64 characters.");
		return false;
	}
	return ValidateOptionalInteger(Properties, TEXT("sort_priority"), -1000, 1000, OutError);
}

bool ValidateOptionalInteger(const TSharedPtr<FJsonObject>& Properties, const FString& Name, const int32 MinValue, const int32 MaxValue, FString& OutError)
{
	if (!Properties->HasField(Name))
	{
		return true;
	}
	double Value = 0.0;
	if (!Properties->TryGetNumberField(Name, Value) || !FMath::IsFinite(Value) || FMath::FloorToDouble(Value) != Value || Value < MinValue || Value > MaxValue)
	{
		OutError = FString::Printf(TEXT("Property %s must be an integer in [%d, %d]."), *Name, MinValue, MaxValue);
		return false;
	}
	return true;
}
}

namespace
{
// One allowlist, ordered as it should appear in the tool schema. The class pointer is what makes this
// the single source of truth: the commit-time factory and the output-count query both derive from it.
const TArray<TPair<FString, UClass*>>& GetExpressionClassTable()
{
	static const TArray<TPair<FString, UClass*>> Table = {
		{ TEXT("ScalarParameter"), UMaterialExpressionScalarParameter::StaticClass() },
		{ TEXT("VectorParameter"), UMaterialExpressionVectorParameter::StaticClass() },
		{ TEXT("TextureCoordinate"), UMaterialExpressionTextureCoordinate::StaticClass() },
		{ TEXT("TextureSample"), UMaterialExpressionTextureSample::StaticClass() },
		{ TEXT("ParticleSubUV"), UMaterialExpressionParticleSubUV::StaticClass() },
		{ TEXT("ParticleColor"), UMaterialExpressionParticleColor::StaticClass() },
		{ TEXT("DynamicParameter"), UMaterialExpressionDynamicParameter::StaticClass() },
		{ TEXT("Time"), UMaterialExpressionTime::StaticClass() },
		{ TEXT("Sine"), UMaterialExpressionSine::StaticClass() },
		{ TEXT("Multiply"), UMaterialExpressionMultiply::StaticClass() },
		{ TEXT("Add"), UMaterialExpressionAdd::StaticClass() },
		{ TEXT("Subtract"), UMaterialExpressionSubtract::StaticClass() },
		{ TEXT("Divide"), UMaterialExpressionDivide::StaticClass() },
		{ TEXT("Abs"), UMaterialExpressionAbs::StaticClass() },
		{ TEXT("Length"), UMaterialExpressionLength::StaticClass() },
		{ TEXT("Frac"), UMaterialExpressionFrac::StaticClass() },
		{ TEXT("Rotator"), UMaterialExpressionRotator::StaticClass() },
		{ TEXT("VertexNormalWS"), UMaterialExpressionVertexNormalWS::StaticClass() },
		{ TEXT("ObjectPositionWS"), UMaterialExpressionObjectPositionWS::StaticClass() },
		{ TEXT("WorldPosition"), UMaterialExpressionWorldPosition::StaticClass() },
		{ TEXT("CameraPositionWS"), UMaterialExpressionCameraPositionWS::StaticClass() },
		{ TEXT("PixelDepth"), UMaterialExpressionPixelDepth::StaticClass() },
		{ TEXT("BumpOffset"), UMaterialExpressionBumpOffset::StaticClass() },
		{ TEXT("Normalize"), UMaterialExpressionNormalize::StaticClass() },
		{ TEXT("SceneTexture"), UMaterialExpressionSceneTexture::StaticClass() },
		{ TEXT("SphereMask"), UMaterialExpressionSphereMask::StaticClass() },
		{ TEXT("RadialGradient"), UMaterialExpressionMaterialFunctionCall::StaticClass() },
		{ TEXT("RadialGradientExponential"), UMaterialExpressionMaterialFunctionCall::StaticClass() },
		{ TEXT("Fresnel"), UMaterialExpressionFresnel::StaticClass() },
		{ TEXT("Panner"), UMaterialExpressionPanner::StaticClass() },
		{ TEXT("Noise"), UMaterialExpressionNoise::StaticClass() },
		{ TEXT("Lerp"), UMaterialExpressionLinearInterpolate::StaticClass() },
		{ TEXT("Clamp"), UMaterialExpressionClamp::StaticClass() },
		{ TEXT("Power"), UMaterialExpressionPower::StaticClass() },
		{ TEXT("OneMinus"), UMaterialExpressionOneMinus::StaticClass() },
		{ TEXT("ComponentMask"), UMaterialExpressionComponentMask::StaticClass() },
		{ TEXT("AppendVector"), UMaterialExpressionAppendVector::StaticClass() },
		{ TEXT("DepthFade"), UMaterialExpressionDepthFade::StaticClass() },
		{ TEXT("ParticleRelativeTime"), UMaterialExpressionParticleRelativeTime::StaticClass() },
		{ TEXT("ParticleRandom"), UMaterialExpressionParticleRandom::StaticClass() },
		// Layout-only nodes: a Declaration captures a value under a name, and any number of Usages read
		// it back elsewhere without a wire. They compile to nothing, so a graph can be split into readable
		// columns instead of routing long wires across it.
		{ TEXT("NamedRerouteDeclaration"), UMaterialExpressionNamedRerouteDeclaration::StaticClass() },
		{ TEXT("NamedRerouteUsage"), UMaterialExpressionNamedRerouteUsage::StaticClass() },
		{ TEXT("Reroute"), UMaterialExpressionReroute::StaticClass() },
		// Scalar math and constants that hand-built glitch/hash graphs need. Without Floor or Step an
		// agent had to fake them (x - Frac(x)); without Constant every literal became an exposed parameter.
		{ TEXT("Floor"), UMaterialExpressionFloor::StaticClass() },
		{ TEXT("Ceil"), UMaterialExpressionCeil::StaticClass() },
		{ TEXT("Round"), UMaterialExpressionRound::StaticClass() },
		{ TEXT("Saturate"), UMaterialExpressionSaturate::StaticClass() },
		{ TEXT("Step"), UMaterialExpressionStep::StaticClass() },
		{ TEXT("SmoothStep"), UMaterialExpressionSmoothStep::StaticClass() },
		{ TEXT("Min"), UMaterialExpressionMin::StaticClass() },
		{ TEXT("Max"), UMaterialExpressionMax::StaticClass() },
		{ TEXT("Dot"), UMaterialExpressionDotProduct::StaticClass() },
		{ TEXT("Cosine"), UMaterialExpressionCosine::StaticClass() },
		{ TEXT("Constant"), UMaterialExpressionConstant::StaticClass() },
		{ TEXT("Constant2Vector"), UMaterialExpressionConstant2Vector::StaticClass() },
		{ TEXT("Constant3Vector"), UMaterialExpressionConstant3Vector::StaticClass() },
		{ TEXT("Constant4Vector"), UMaterialExpressionConstant4Vector::StaticClass() },
		{ TEXT("VectorNoise"), UMaterialExpressionVectorNoise::StaticClass() },
		{ TEXT("Fmod"), UMaterialExpressionFmod::StaticClass() },
		{ TEXT("Modulo"), UMaterialExpressionModulo::StaticClass() },
		{ TEXT("Sign"), UMaterialExpressionSign::StaticClass() },
		{ TEXT("Truncate"), UMaterialExpressionTruncate::StaticClass() },
		// Any allowlisted Material Function; pins come from the function itself (see GetFunctionPins).
		{ TEXT("MaterialFunctionCall"), UMaterialExpressionMaterialFunctionCall::StaticClass() },
	};
	return Table;
}
}

FString FVFXForgeMaterialOperationModel::ResolveSemanticTypeForClass(const UClass* ExpressionClass)
{
	FString Found;
	for (const TPair<FString, UClass*>& Entry : GetExpressionClassTable())
	{
		if (Entry.Value == ExpressionClass)
		{
			if (!Found.IsEmpty())
			{
				return FString();
			}
			Found = Entry.Key;
		}
	}
	return Found;
}

const FString FVFXForgeMaterialOperationModel::MaterialFunctionCallType(TEXT("MaterialFunctionCall"));

bool FVFXForgeMaterialOperationModel::IsAllowedFunctionPath(const FString& FunctionPath)
{
	return (FunctionPath.StartsWith(TEXT("/Engine/Functions/"), ESearchCase::CaseSensitive)
		|| FunctionPath.StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive))
		&& !FunctionPath.Contains(TEXT(".."));
}

bool FVFXForgeMaterialOperationModel::ResolveMaterialFunction(const FString& FunctionPath, UMaterialFunctionInterface*& OutFunction, FString& OutError)
{
	OutFunction = nullptr;
	if (!IsAllowedFunctionPath(FunctionPath))
	{
		OutError = FString::Printf(TEXT("function_path %s must be under /Engine/Functions/ or /Game/."), *FunctionPath);
		return false;
	}
	UObject* Asset = StaticLoadObject(UObject::StaticClass(), nullptr, *FunctionPath);
	OutFunction = Cast<UMaterialFunctionInterface>(Asset);
	if (!OutFunction)
	{
		OutError = Asset
			? FString::Printf(TEXT("%s is %s, not a Material Function."), *FunctionPath, *Asset->GetClass()->GetName())
			: FString::Printf(TEXT("No Material Function could be loaded at %s."), *FunctionPath);
		return false;
	}
	return true;
}

bool FVFXForgeMaterialOperationModel::GetFunctionPins(UMaterialFunctionInterface& Function, TArray<FString>& OutInputs, TArray<FString>& OutOutputs)
{
	TArray<FFunctionExpressionInput> Inputs;
	TArray<FFunctionExpressionOutput> Outputs;
	Function.GetInputsAndOutputs(Inputs, Outputs);
	for (const FFunctionExpressionInput& Input : Inputs)
	{
		OutInputs.Add(Input.ExpressionInput ? Input.ExpressionInput->InputName.ToString() : FString());
	}
	for (const FFunctionExpressionOutput& Output : Outputs)
	{
		OutOutputs.Add(Output.ExpressionOutput ? Output.ExpressionOutput->OutputName.ToString() : FString());
	}
	return !OutOutputs.IsEmpty();
}

const FString FVFXForgeMaterialOperationModel::NamedRerouteDeclarationType(TEXT("NamedRerouteDeclaration"));
const FString FVFXForgeMaterialOperationModel::NamedRerouteUsageType(TEXT("NamedRerouteUsage"));

bool FVFXForgeMaterialOperationModel::IsValidNamedRerouteName(const FString& Name)
{
	if (Name.Len() < 1 || Name.Len() > 64 || Name.TrimStartAndEnd() != Name)
	{
		return false;
	}
	for (const TCHAR Character : Name)
	{
		if (Character < 32 || Character == 127)
		{
			return false;
		}
	}
	return true;
}

bool FVFXForgeMaterialOperationModel::IsSupportedExpressionType(const FString& ExpressionType)
{
	return ResolveExpressionClass(ExpressionType) != nullptr;
}

UClass* FVFXForgeMaterialOperationModel::ResolveExpressionClass(const FString& ExpressionType)
{
	for (const TPair<FString, UClass*>& Entry : GetExpressionClassTable())
	{
		if (Entry.Key == ExpressionType)
		{
			return Entry.Value;
		}
	}
	return nullptr;
}

const TArray<FString>& FVFXForgeMaterialOperationModel::GetSupportedExpressionTypes()
{
	static const TArray<FString> SupportedTypes = []
	{
		TArray<FString> Names;
		Names.Reserve(GetExpressionClassTable().Num());
		for (const TPair<FString, UClass*>& Entry : GetExpressionClassTable())
		{
			Names.Add(Entry.Key);
		}
		return Names;
	}();
	return SupportedTypes;
}

const TArray<FString>& FVFXForgeMaterialOperationModel::GetSupportedSamplerTypes()
{
	// Non-virtual sampler types only. Virtual-texture sampling needs a VT-backed UTexture and a
	// matching streaming setup, which this toolset does not create, so offering it would produce
	// materials that compile but sample black.
	static const TArray<FString> SamplerTypes = {
		TEXT("Color"), TEXT("LinearColor"), TEXT("Grayscale"), TEXT("LinearGrayscale"),
		TEXT("Alpha"), TEXT("Normal"), TEXT("Masks") };
	return SamplerTypes;
}

bool FVFXForgeMaterialOperationModel::ResolveSamplerType(const FString& SamplerTypeName, EMaterialSamplerType& OutSamplerType)
{
	static const TMap<FString, EMaterialSamplerType> SamplerTypes = {
		{ TEXT("Color"), SAMPLERTYPE_Color },
		{ TEXT("LinearColor"), SAMPLERTYPE_LinearColor },
		{ TEXT("Grayscale"), SAMPLERTYPE_Grayscale },
		{ TEXT("LinearGrayscale"), SAMPLERTYPE_LinearGrayscale },
		{ TEXT("Alpha"), SAMPLERTYPE_Alpha },
		{ TEXT("Normal"), SAMPLERTYPE_Normal },
		{ TEXT("Masks"), SAMPLERTYPE_Masks },
	};
	const EMaterialSamplerType* Found = SamplerTypes.Find(SamplerTypeName);
	if (!Found)
	{
		return false;
	}
	OutSamplerType = *Found;
	return true;
}

bool FVFXForgeMaterialOperationModel::ResolveTexture(const FString& TexturePath, UTexture*& OutTexture, FString& OutError)
{
	OutTexture = nullptr;
	if (!IsInGameThread())
	{
		OutError = TEXT("Texture resolution must run on the Unreal game thread.");
		return false;
	}
	if (TexturePath.IsEmpty())
	{
		OutError = TEXT("texture_path must be a non-empty Unreal asset path.");
		return false;
	}
	UObject* Asset = StaticLoadObject(UObject::StaticClass(), nullptr, *TexturePath);
	if (!Asset)
	{
		OutError = FString::Printf(TEXT("No asset could be loaded at texture_path %s."), *TexturePath);
		return false;
	}
	UTexture* Texture = Cast<UTexture>(Asset);
	if (!Texture)
	{
		OutError = FString::Printf(TEXT("Asset %s is %s, not a UTexture."), *TexturePath, *Asset->GetClass()->GetName());
		return false;
	}
	OutTexture = Texture;
	return true;
}

const TArray<TPair<FString, EMaterialProperty>>& FVFXForgeMaterialOperationModel::GetAllowedMaterialOutputTable()
{
	// Ordered so the schema enum reads sensibly: surface colour first, then opacity, then the shading
	// terms, then the vertex-stage output last. Deliberately a subset of EMaterialProperty -- the hidden,
	// deprecated, Lightmass-internal, CustomizedUVs and Substrate-only entries are not things this
	// toolset should let an agent wire up, and MP_MaterialAttributes would bypass the per-output model
	// entirely.
	static const TArray<TPair<FString, EMaterialProperty>> AllowedOutputs = {
		{ TEXT("BaseColor"), MP_BaseColor },
		{ TEXT("EmissiveColor"), MP_EmissiveColor },
		{ TEXT("Opacity"), MP_Opacity },
		{ TEXT("OpacityMask"), MP_OpacityMask },
		{ TEXT("Roughness"), MP_Roughness },
		{ TEXT("Metallic"), MP_Metallic },
		{ TEXT("Specular"), MP_Specular },
		{ TEXT("Normal"), MP_Normal },
		{ TEXT("AmbientOcclusion"), MP_AmbientOcclusion },
		{ TEXT("Refraction"), MP_Refraction },
		{ TEXT("WorldPositionOffset"), MP_WorldPositionOffset },
		{ TEXT("PixelDepthOffset"), MP_PixelDepthOffset },
	};
	return AllowedOutputs;
}

const TArray<FString>& FVFXForgeMaterialOperationModel::GetAllowedMaterialInputs()
{
	// Derived from the table rather than restated, so a new output cannot appear in one and not the other.
	static const TArray<FString> AllowedInputs = []()
	{
		TArray<FString> Names;
		Names.Reserve(GetAllowedMaterialOutputTable().Num());
		for (const TPair<FString, EMaterialProperty>& Pair : GetAllowedMaterialOutputTable())
		{
			Names.Add(Pair.Key);
		}
		return Names;
	}();
	return AllowedInputs;
}

bool FVFXForgeMaterialOperationModel::ResolveMaterialProperty(
	const FString& MaterialInput,
	EMaterialProperty& OutProperty)
{
	for (const TPair<FString, EMaterialProperty>& Pair : GetAllowedMaterialOutputTable())
	{
		if (Pair.Key == MaterialInput)
		{
			OutProperty = Pair.Value;
			return true;
		}
	}
	return false;
}

int32 FVFXForgeMaterialOperationModel::GetSemanticOutputCount(const FString& ExpressionType)
{
	// The semantic radial nodes bind a fixed engine material function only after creation. Their shared
	// class default object is unbound and therefore cannot report the function's single scalar output.
	if (ExpressionType == TEXT("RadialGradient")
		|| ExpressionType == TEXT("RadialGradientExponential"))
	{
		return 1;
	}

	// Read the count off the class default object rather than hardcoding it. Outputs is a UPROPERTY that
	// each UMaterialExpression subclass fills in its constructor, so the CDO already knows how many pins
	// a staged node will have once created, without this file having to agree with the engine by hand.
	// That matters: the previous hardcoded 5 for VectorParameter was one short of the engine's actual
	// RGB/R/G/B/A/RGBA, so connecting from its RGBA pin was rejected. GetOutputs() is editor-only and
	// non-const, hence the mutable CDO access.
	UClass* ExpressionClass = ResolveExpressionClass(ExpressionType);
	if (!ExpressionClass)
	{
		return 0;
	}
	UMaterialExpression* Defaults = ExpressionClass->GetDefaultObject<UMaterialExpression>();
	if (!Defaults)
	{
		return 0;
	}
	// A subclass that declares no outputs in its constructor still exposes a single implicit result pin.
	return FMath::Max(1, Defaults->GetOutputs().Num());
}

bool FVFXForgeMaterialOperationModel::IsValidNodeAlias(const FString& NodeAlias)
{
	if (NodeAlias.Len() < 1 || NodeAlias.Len() > 64)
	{
		return false;
	}
	if (!(FChar::IsAlpha(NodeAlias[0]) || NodeAlias[0] == TCHAR('_')))
	{
		return false;
	}
	for (const TCHAR Character : NodeAlias)
	{
		if (!(FChar::IsAlnum(Character) || Character == TCHAR('_')))
		{
			return false;
		}
	}
	return true;
}

bool FVFXForgeMaterialOperationModel::IsValidExpressionRef(const FString& ExpressionRef)
{
	static const FString AliasPrefix(TEXT("alias:"));
	static const FString GuidPrefix(TEXT("material-expression:"));
	if (ExpressionRef.StartsWith(AliasPrefix, ESearchCase::CaseSensitive))
	{
		return IsValidNodeAlias(ExpressionRef.Mid(AliasPrefix.Len()));
	}
	if (ExpressionRef.StartsWith(GuidPrefix, ESearchCase::CaseSensitive))
	{
		FGuid Guid;
		return FGuid::Parse(ExpressionRef.Mid(GuidPrefix.Len()), Guid) && Guid.IsValid();
	}
	return false;
}

bool FVFXForgeMaterialOperationModel::IsAllowedMaterialInput(const FString& MaterialInput)
{
	return GetAllowedMaterialInputs().Contains(MaterialInput);
}

FString FVFXForgeMaterialOperationModel::ToOperationTypeString(const EVFXForgeMaterialStagedOperationType Type)
{
	switch (Type)
	{
	case EVFXForgeMaterialStagedOperationType::AddExpression:
		return TEXT("add_expression");
	case EVFXForgeMaterialStagedOperationType::ConnectExpressions:
		return TEXT("connect_expressions");
	case EVFXForgeMaterialStagedOperationType::ConnectMaterialOutput:
		return TEXT("connect_material_output");
	case EVFXForgeMaterialStagedOperationType::DeleteExpression:
		return TEXT("delete_expression");
	case EVFXForgeMaterialStagedOperationType::DisconnectInput:
		return TEXT("disconnect_input");
	case EVFXForgeMaterialStagedOperationType::SetExpressionProperties:
		return TEXT("set_expression_properties");
	case EVFXForgeMaterialStagedOperationType::MoveExpression:
		return TEXT("move_expression");
	case EVFXForgeMaterialStagedOperationType::AddComment:
		return TEXT("add_comment");
	case EVFXForgeMaterialStagedOperationType::SetMaterialProperties:
		return TEXT("set_material_properties");
	default:
		return TEXT("unknown");
	}
}

TSharedRef<FJsonObject> FVFXForgeMaterialOperationModel::ToJson(const FVFXForgeMaterialStagedOperation& Operation)
{
	TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
	Object->SetStringField(TEXT("operation_type"), ToOperationTypeString(Operation.Type));
	switch (Operation.Type)
	{
	case EVFXForgeMaterialStagedOperationType::AddExpression:
		Object->SetStringField(TEXT("node_ref"), FString(TEXT("alias:")) + Operation.NodeAlias);
		Object->SetStringField(TEXT("expression_type"), Operation.ExpressionType);
		Object->SetNumberField(TEXT("editor_x"), Operation.EditorX);
		Object->SetNumberField(TEXT("editor_y"), Operation.EditorY);
		Object->SetObjectField(TEXT("properties"), Operation.Properties.IsValid() ? Operation.Properties : MakeShared<FJsonObject>());
		break;
	case EVFXForgeMaterialStagedOperationType::ConnectExpressions:
		Object->SetStringField(TEXT("source_ref"), Operation.SourceRef);
		Object->SetNumberField(TEXT("output_index"), Operation.OutputIndex);
		Object->SetStringField(TEXT("target_ref"), Operation.TargetRef);
		Object->SetStringField(TEXT("target_input_name"), Operation.TargetInputName);
		break;
	case EVFXForgeMaterialStagedOperationType::ConnectMaterialOutput:
		Object->SetStringField(TEXT("source_ref"), Operation.SourceRef);
		Object->SetNumberField(TEXT("output_index"), Operation.OutputIndex);
		Object->SetStringField(TEXT("material_input"), Operation.MaterialInput);
		break;
	case EVFXForgeMaterialStagedOperationType::DeleteExpression:
		Object->SetStringField(TEXT("target_ref"), Operation.TargetRef);
		break;
	case EVFXForgeMaterialStagedOperationType::DisconnectInput:
		if (!Operation.MaterialInput.IsEmpty())
		{
			Object->SetStringField(TEXT("material_input"), Operation.MaterialInput);
		}
		else
		{
			Object->SetStringField(TEXT("target_ref"), Operation.TargetRef);
			Object->SetStringField(TEXT("target_input_name"), Operation.TargetInputName);
		}
		break;
	case EVFXForgeMaterialStagedOperationType::SetExpressionProperties:
		Object->SetStringField(TEXT("target_ref"), Operation.TargetRef);
		Object->SetObjectField(TEXT("properties"), Operation.Properties.IsValid() ? Operation.Properties : MakeShared<FJsonObject>());
		break;
	case EVFXForgeMaterialStagedOperationType::MoveExpression:
		Object->SetStringField(TEXT("target_ref"), Operation.TargetRef);
		Object->SetNumberField(TEXT("editor_x"), Operation.EditorX);
		Object->SetNumberField(TEXT("editor_y"), Operation.EditorY);
		if (Operation.SizeX > 0) Object->SetNumberField(TEXT("size_x"), Operation.SizeX);
		if (Operation.SizeY > 0) Object->SetNumberField(TEXT("size_y"), Operation.SizeY);
		if (Operation.CollapsePreview >= 0) Object->SetBoolField(TEXT("collapse_preview"), Operation.CollapsePreview == 1);
		break;
	case EVFXForgeMaterialStagedOperationType::AddComment:
		Object->SetStringField(TEXT("node_ref"), FString(TEXT("alias:")) + Operation.NodeAlias);
		Object->SetNumberField(TEXT("editor_x"), Operation.EditorX);
		Object->SetNumberField(TEXT("editor_y"), Operation.EditorY);
		Object->SetNumberField(TEXT("size_x"), Operation.SizeX);
		Object->SetNumberField(TEXT("size_y"), Operation.SizeY);
		Object->SetObjectField(TEXT("properties"), Operation.Properties.IsValid() ? Operation.Properties : MakeShared<FJsonObject>());
		break;
	case EVFXForgeMaterialStagedOperationType::SetMaterialProperties:
		Object->SetObjectField(TEXT("properties"), Operation.Properties.IsValid() ? Operation.Properties : MakeShared<FJsonObject>());
		break;
	default:
		break;
	}
	return Object;
}

bool FVFXForgeMaterialOperationModel::ValidateExpressionProperties(
	const FString& ExpressionType,
	const TSharedPtr<FJsonObject>& Properties,
	FString& OutError,
	const bool bPartialUpdate)
{
	if (!IsSupportedExpressionType(ExpressionType))
	{
		OutError = TEXT("expression_type is not in the supported allowlist.");
		return false;
	}
	if (!Properties.IsValid())
	{
		OutError = TEXT("properties must be a JSON object.");
		return false;
	}

	for (const TCHAR* Field : { TEXT("description"), TEXT("name"), TEXT("parameter_name"), TEXT("group") })
	{
		FString Label;
		if (Properties->TryGetStringField(Field, Label) && VFXForgeDisplayText::LooksCorrupted(Label))
		{
			OutError = FString::Printf(TEXT("%s contains corrupted Unicode. Resend the original Unicode text."), Field);
			return false;
		}
	}

	if (Properties->HasField(TEXT("description")))
	{
		FString Description;
		if (!Properties->TryGetStringField(TEXT("description"), Description)
			|| Description.Len() > 120 || Description.Contains(TEXT("\n")) || Description.Contains(TEXT("\r")))
		{
			OutError = TEXT("description must be a single line of at most 120 characters.");
			return false;
		}
		TSharedPtr<FJsonObject> ShaderProperties = MakeShared<FJsonObject>();
		ShaderProperties->Values = Properties->Values;
		ShaderProperties->RemoveField(TEXT("description"));
		return (bPartialUpdate && ShaderProperties->Values.IsEmpty())
			|| ValidateExpressionProperties(ExpressionType, ShaderProperties, OutError, bPartialUpdate);
	}

	if (ExpressionType == TEXT("ScalarParameter"))
	{
		if (!HasOnlyProperties(Properties, { TEXT("parameter_name"), TEXT("default_value"), TEXT("group"), TEXT("sort_priority") }, OutError)
			|| ((!bPartialUpdate || Properties->HasField(TEXT("parameter_name"))) && !ReadRequiredParameterName(Properties, OutError))
			|| !ValidateParameterMetadata(Properties, OutError))
		{
			return false;
		}
		double DefaultValue = 0.0;
		return ReadOptionalFiniteNumber(Properties, TEXT("default_value"), DefaultValue, OutError);
	}
	if (ExpressionType == TEXT("VectorParameter"))
	{
		return HasOnlyProperties(Properties, { TEXT("parameter_name"), TEXT("default_value"), TEXT("group"), TEXT("sort_priority") }, OutError)
			&& ValidateParameterMetadata(Properties, OutError)
			&& ((bPartialUpdate && !Properties->HasField(TEXT("parameter_name"))) || ReadRequiredParameterName(Properties, OutError))
			&& ValidateColorDefaultValue(Properties, ExpressionType, OutError);
	}
	if (ExpressionType == TEXT("TextureCoordinate"))
	{
		if (!HasOnlyProperties(Properties, { TEXT("coordinate_index"), TEXT("u_tiling"), TEXT("v_tiling") }, OutError)
			|| !ValidateOptionalInteger(Properties, TEXT("coordinate_index"), 0, 7, OutError))
		{
			return false;
		}
		double Value = 0.0;
		return ReadOptionalFiniteNumber(Properties, TEXT("u_tiling"), Value, OutError)
			&& ReadOptionalFiniteNumber(Properties, TEXT("v_tiling"), Value, OutError);
	}
	if (ExpressionType == TEXT("TextureSample") || ExpressionType == TEXT("ParticleSubUV"))
	{
		const bool bParticleSubUV = ExpressionType == TEXT("ParticleSubUV");
		const TSet<FString> AllowedProperties = bParticleSubUV
			? TSet<FString>{ TEXT("texture_path"), TEXT("sampler_type"), TEXT("blend") }
			: TSet<FString>{ TEXT("texture_path"), TEXT("sampler_type"), TEXT("const_coordinate") };
		if (!HasOnlyProperties(Properties, AllowedProperties, OutError)
			|| (!bParticleSubUV
				&& !ValidateOptionalInteger(Properties, TEXT("const_coordinate"), 0, 7, OutError)))
		{
			return false;
		}
		if (bParticleSubUV)
		{
			const TSharedPtr<FJsonValue> Blend = Properties->TryGetField(TEXT("blend"));
			if (Blend.IsValid() && Blend->Type != EJson::Boolean)
			{
				OutError = TEXT("blend must be a boolean for ParticleSubUV.");
				return false;
			}
		}
		FString TexturePath;
		const bool bTextureOmittedInPartial = bPartialUpdate && !Properties->HasField(TEXT("texture_path"));
		if (!bTextureOmittedInPartial
			&& (!Properties->TryGetStringField(TEXT("texture_path"), TexturePath) || TexturePath.IsEmpty()))
		{
			OutError = TEXT("texture_path must be a non-empty Unreal asset path, e.g. /Game/VFX/T_Noise.T_Noise.");
			return false;
		}
		FString SamplerTypeName;
		if (Properties->TryGetStringField(TEXT("sampler_type"), SamplerTypeName))
		{
			EMaterialSamplerType SamplerType = SAMPLERTYPE_Color;
			if (!ResolveSamplerType(SamplerTypeName, SamplerType))
			{
				OutError = FString::Printf(
					TEXT("sampler_type %s is not supported. Allowed: %s."),
					*SamplerTypeName,
					*FString::Join(GetSupportedSamplerTypes(), TEXT(", ")));
				return false;
			}
		}
		// The texture asset itself is resolved at validate/commit time, where asset loading is allowed.
		// This function only checks the shape of the request.
		return true;
	}
	if (ExpressionType == TEXT("DynamicParameter"))
	{
		if (!HasOnlyProperties(
			Properties,
			{ TEXT("parameter_index"), TEXT("channel_names"), TEXT("default_value") },
			OutError)
			|| !ValidateOptionalInteger(Properties, TEXT("parameter_index"), 0, 3, OutError)
			|| !ValidateColorDefaultValue(Properties, ExpressionType, OutError))
		{
			return false;
		}

		const TArray<TSharedPtr<FJsonValue>>* ChannelNames = nullptr;
		if (Properties->HasField(TEXT("channel_names")))
		{
			if (!Properties->TryGetArrayField(TEXT("channel_names"), ChannelNames)
				|| !ChannelNames || ChannelNames->Num() != 4)
			{
				OutError = TEXT("channel_names must be an array of exactly four non-empty strings.");
				return false;
			}
			for (const TSharedPtr<FJsonValue>& ChannelName : *ChannelNames)
			{
				FString Name;
				if (!ChannelName.IsValid() || !ChannelName->TryGetString(Name) || Name.IsEmpty())
				{
					OutError = TEXT("channel_names must be an array of exactly four non-empty strings.");
					return false;
				}
			}
		}
		return true;
	}
	if (ExpressionType == TEXT("Time"))
	{
		if (!HasOnlyProperties(Properties, { TEXT("ignore_pause"), TEXT("period") }, OutError))
		{
			return false;
		}
		double Period = 0.0;
		if (!ReadOptionalFiniteNumber(Properties, TEXT("period"), Period, OutError))
		{
			return false;
		}
		if (Properties->HasField(TEXT("period")) && Period <= 0.0)
		{
			OutError = TEXT("period must be greater than zero; omit it for unbounded time.");
			return false;
		}
		const TSharedPtr<FJsonValue> IgnorePause = Properties->TryGetField(TEXT("ignore_pause"));
		if (IgnorePause.IsValid() && IgnorePause->Type != EJson::Boolean)
		{
			OutError = TEXT("ignore_pause must be a boolean.");
			return false;
		}
		return true;
	}
	if (ExpressionType == TEXT("Sine"))
	{
		if (!HasOnlyProperties(Properties, { TEXT("period") }, OutError))
		{
			return false;
		}
		double Period = 0.0;
		if (!ReadOptionalFiniteNumber(Properties, TEXT("period"), Period, OutError))
		{
			return false;
		}
		if (Properties->HasField(TEXT("period")) && Period <= 0.0)
		{
			OutError = TEXT("period must be greater than zero.");
			return false;
		}
		return true;
	}
	if (ExpressionType == TEXT("Fresnel"))
	{
		if (!HasOnlyProperties(Properties, { TEXT("exponent"), TEXT("base_reflect_fraction") }, OutError))
		{
			return false;
		}
		double Value = 0.0;
		if (!ReadOptionalFiniteNumber(Properties, TEXT("exponent"), Value, OutError))
		{
			return false;
		}
		if (Properties->HasField(TEXT("exponent")) && Value <= 0.0)
		{
			OutError = TEXT("exponent must be greater than zero.");
			return false;
		}
		if (!ReadOptionalFiniteNumber(Properties, TEXT("base_reflect_fraction"), Value, OutError))
		{
			return false;
		}
		if (Properties->HasField(TEXT("base_reflect_fraction")) && (Value < 0.0 || Value > 1.0))
		{
			OutError = TEXT("base_reflect_fraction must be in [0, 1].");
			return false;
		}
		return true;
	}
	if (ExpressionType == TEXT("Panner"))
	{
		if (!HasOnlyProperties(Properties, { TEXT("speed_x"), TEXT("speed_y") }, OutError))
		{
			return false;
		}
		double Value = 0.0;
		return ReadOptionalFiniteNumber(Properties, TEXT("speed_x"), Value, OutError)
			&& ReadOptionalFiniteNumber(Properties, TEXT("speed_y"), Value, OutError);
	}
	if (ExpressionType == TEXT("Noise"))
	{
		if (!HasOnlyProperties(Properties, { TEXT("scale"), TEXT("detail_levels") }, OutError)
			|| !ValidateOptionalInteger(Properties, TEXT("detail_levels"), 0, 10, OutError))
		{
			return false;
		}
		double Scale = 0.0;
		if (!ReadOptionalFiniteNumber(Properties, TEXT("scale"), Scale, OutError))
		{
			return false;
		}
		if (Properties->HasField(TEXT("scale")) && Scale <= 0.0)
		{
			OutError = TEXT("scale must be greater than zero.");
			return false;
		}
		return true;
	}
	if (ExpressionType == TEXT("Lerp"))
	{
		if (!HasOnlyProperties(Properties, { TEXT("const_a"), TEXT("const_b"), TEXT("const_alpha") }, OutError))
		{
			return false;
		}
		double Value = 0.0;
		return ReadOptionalFiniteNumber(Properties, TEXT("const_a"), Value, OutError)
			&& ReadOptionalFiniteNumber(Properties, TEXT("const_b"), Value, OutError)
			&& ReadOptionalFiniteNumber(Properties, TEXT("const_alpha"), Value, OutError);
	}
	if (ExpressionType == TEXT("Clamp"))
	{
		if (!HasOnlyProperties(Properties, { TEXT("min_default"), TEXT("max_default"), TEXT("clamp_mode") }, OutError))
		{
			return false;
		}
		double MinValue = 0.0;
		double MaxValue = 1.0;
		if (!ReadOptionalFiniteNumber(Properties, TEXT("min_default"), MinValue, OutError)
			|| !ReadOptionalFiniteNumber(Properties, TEXT("max_default"), MaxValue, OutError))
		{
			return false;
		}
		FString ClampMode;
		if (Properties->HasField(TEXT("clamp_mode"))
			&& !Properties->TryGetStringField(TEXT("clamp_mode"), ClampMode))
		{
			OutError = TEXT("clamp_mode must be a string: Clamp, Min, or Max.");
			return false;
		}
		if (!ClampMode.IsEmpty()
			&& ClampMode != TEXT("Clamp") && ClampMode != TEXT("Min") && ClampMode != TEXT("Max"))
		{
			OutError = TEXT("clamp_mode must be Clamp, Min, or Max.");
			return false;
		}
		const bool bUsesBothBounds = ClampMode.IsEmpty() || ClampMode == TEXT("Clamp");
		if (bUsesBothBounds && MinValue > MaxValue)
		{
			OutError = TEXT("min_default must not exceed max_default when clamp_mode is Clamp.");
			return false;
		}
		return true;
	}
	if (ExpressionType == TEXT("Power"))
	{
		double Value = 0.0;
		return HasOnlyProperties(Properties, { TEXT("const_exponent") }, OutError)
			&& ReadOptionalFiniteNumber(Properties, TEXT("const_exponent"), Value, OutError);
	}
	if (ExpressionType == TEXT("Subtract") || ExpressionType == TEXT("Divide"))
	{
		if (!HasOnlyProperties(Properties, { TEXT("const_a"), TEXT("const_b") }, OutError))
		{
			return false;
		}
		double Value = 0.0;
		return ReadOptionalFiniteNumber(Properties, TEXT("const_a"), Value, OutError)
			&& ReadOptionalFiniteNumber(Properties, TEXT("const_b"), Value, OutError);
	}
	if (ExpressionType == TEXT("Rotator"))
	{
		if (!HasOnlyProperties(
			Properties,
			{ TEXT("center_x"), TEXT("center_y"), TEXT("speed"), TEXT("const_coordinate") },
			OutError)
			|| !ValidateOptionalInteger(Properties, TEXT("const_coordinate"), 0, 7, OutError))
		{
			return false;
		}
		double Value = 0.0;
		return ReadOptionalFiniteNumber(Properties, TEXT("center_x"), Value, OutError)
			&& ReadOptionalFiniteNumber(Properties, TEXT("center_y"), Value, OutError)
			&& ReadOptionalFiniteNumber(Properties, TEXT("speed"), Value, OutError);
	}
	if (ExpressionType == TEXT("SphereMask"))
	{
		if (!HasOnlyProperties(Properties, { TEXT("radius"), TEXT("hardness_percent") }, OutError))
		{
			return false;
		}
		double Radius = 256.0;
		double Hardness = 100.0;
		if (!ReadOptionalFiniteNumber(Properties, TEXT("radius"), Radius, OutError)
			|| !ReadOptionalFiniteNumber(Properties, TEXT("hardness_percent"), Hardness, OutError))
		{
			return false;
		}
		if (Radius <= 0.0)
		{
			OutError = TEXT("radius must be greater than zero.");
			return false;
		}
		if (Hardness < 0.0 || Hardness > 100.0)
		{
			OutError = TEXT("hardness_percent must be between 0 and 100.");
			return false;
		}
		return true;
	}
	if (ExpressionType == TEXT("ComponentMask"))
	{
		if (!HasOnlyProperties(Properties, { TEXT("r"), TEXT("g"), TEXT("b"), TEXT("a") }, OutError))
		{
			return false;
		}
		for (const FString& Channel : { FString(TEXT("r")), FString(TEXT("g")), FString(TEXT("b")), FString(TEXT("a")) })
		{
			if (!ValidateOptionalBoolean(Properties, Channel, OutError))
			{
				return false;
			}
		}
		bool bR = false, bG = false, bB = false, bA = false;
		Properties->TryGetBoolField(TEXT("r"), bR);
		Properties->TryGetBoolField(TEXT("g"), bG);
		Properties->TryGetBoolField(TEXT("b"), bB);
		Properties->TryGetBoolField(TEXT("a"), bA);
		// A partial update cannot see the channels it leaves untouched, so the engine keeps the rule there.
		if (!bPartialUpdate && !bR && !bG && !bB && !bA)
		{
			OutError = TEXT("ComponentMask must enable at least one of r, g, b, or a.");
			return false;
		}
		return true;
	}
	if (ExpressionType == NamedRerouteDeclarationType)
	{
		if (!HasOnlyProperties(Properties, { TEXT("name"), TEXT("node_color") }, OutError))
		{
			return false;
		}
		FString Name;
		const bool bNameOmittedInPartial = bPartialUpdate && !Properties->HasField(TEXT("name"));
		if (!bNameOmittedInPartial && (!Properties->TryGetStringField(TEXT("name"), Name) || !IsValidNamedRerouteName(Name)))
		{
			OutError = TEXT("name must be a 1-64 character string without leading/trailing whitespace or control characters.");
			return false;
		}
		if (!Properties->HasField(TEXT("node_color")))
		{
			return true;
		}
		// node_color shares default_value's {r,g,b,a?} shape; reuse its validator under that key.
		TSharedRef<FJsonObject> ColorOnly = MakeShared<FJsonObject>();
		ColorOnly->SetField(TEXT("default_value"), Properties->TryGetField(TEXT("node_color")));
		if (!ValidateColorDefaultValue(ColorOnly, ExpressionType, OutError))
		{
			OutError.ReplaceInline(TEXT("default_value"), TEXT("node_color"));
			return false;
		}
		return true;
	}
	if (ExpressionType == NamedRerouteUsageType)
	{
		if (bPartialUpdate)
		{
			OutError = TEXT("A NamedRerouteUsage cannot be re-pointed in place; delete it and stage a new usage.");
			return false;
		}
		if (!HasOnlyProperties(Properties, { TEXT("declaration_ref"), TEXT("declaration_name") }, OutError))
		{
			return false;
		}
		const bool bHasRef = Properties->HasField(TEXT("declaration_ref"));
		const bool bHasName = Properties->HasField(TEXT("declaration_name"));
		if (bHasRef == bHasName)
		{
			OutError = TEXT("NamedRerouteUsage needs exactly one of declaration_ref (alias:<name> of a staged NamedRerouteDeclaration, or its material-expression:<GUID>) or declaration_name (the name of an existing or staged declaration).");
			return false;
		}
		FString Value;
		if (bHasRef)
		{
			if (!Properties->TryGetStringField(TEXT("declaration_ref"), Value) || !IsValidExpressionRef(Value))
			{
				OutError = TEXT("declaration_ref must be alias:<node_alias> or material-expression:<GUID>.");
				return false;
			}
			return true;
		}
		if (!Properties->TryGetStringField(TEXT("declaration_name"), Value) || !IsValidNamedRerouteName(Value))
		{
			OutError = TEXT("declaration_name must be a valid Named Reroute name.");
			return false;
		}
		return true;
	}
	if (ExpressionType == TEXT("Reroute"))
	{
		return HasOnlyProperties(Properties, {}, OutError);
	}
	if (ExpressionType == TEXT("Multiply") || ExpressionType == TEXT("Add")
		|| ExpressionType == TEXT("Min") || ExpressionType == TEXT("Max"))
	{
		double Value = 0.0;
		return HasOnlyProperties(Properties, { TEXT("const_a"), TEXT("const_b") }, OutError)
			&& ReadOptionalFiniteNumber(Properties, TEXT("const_a"), Value, OutError)
			&& ReadOptionalFiniteNumber(Properties, TEXT("const_b"), Value, OutError);
	}
	if (ExpressionType == TEXT("Step"))
	{
		double Value = 0.0;
		return HasOnlyProperties(Properties, { TEXT("const_x"), TEXT("const_y") }, OutError)
			&& ReadOptionalFiniteNumber(Properties, TEXT("const_x"), Value, OutError)
			&& ReadOptionalFiniteNumber(Properties, TEXT("const_y"), Value, OutError);
	}
	if (ExpressionType == TEXT("SmoothStep"))
	{
		double Value = 0.0;
		return HasOnlyProperties(Properties, { TEXT("const_min"), TEXT("const_max"), TEXT("const_value") }, OutError)
			&& ReadOptionalFiniteNumber(Properties, TEXT("const_min"), Value, OutError)
			&& ReadOptionalFiniteNumber(Properties, TEXT("const_max"), Value, OutError)
			&& ReadOptionalFiniteNumber(Properties, TEXT("const_value"), Value, OutError);
	}
	if (ExpressionType == TEXT("Cosine"))
	{
		double Period = 1.0;
		if (!HasOnlyProperties(Properties, { TEXT("period") }, OutError)
			|| !ReadOptionalFiniteNumber(Properties, TEXT("period"), Period, OutError))
		{
			return false;
		}
		if (Properties->HasField(TEXT("period")) && Period <= 0.0)
		{
			OutError = TEXT("period must be greater than zero.");
			return false;
		}
		return true;
	}
	if (ExpressionType == TEXT("BumpOffset"))
	{
		double Value = 0.0;
		return HasOnlyProperties(Properties, { TEXT("height_ratio"), TEXT("reference_plane"), TEXT("const_coordinate") }, OutError)
			&& ReadOptionalFiniteNumber(Properties, TEXT("height_ratio"), Value, OutError)
			&& ReadOptionalFiniteNumber(Properties, TEXT("reference_plane"), Value, OutError)
			&& ValidateOptionalInteger(Properties, TEXT("const_coordinate"), 0, 3, OutError);
	}
	if (ExpressionType == TEXT("SceneTexture"))
	{
		double Value = 0.0;
		if (!HasOnlyProperties(Properties, { TEXT("scene_texture_id"), TEXT("filtered") }, OutError)
			|| !ValidateOptionalInteger(Properties, TEXT("scene_texture_id"), 0, 39, OutError)
			|| !ValidateOptionalBoolean(Properties, TEXT("filtered"), OutError)) return false;
		if (Properties->TryGetNumberField(TEXT("scene_texture_id"), Value) && (Value == 10.0 || Value == 23.0 || Value >= 32.0))
		{ OutError = TEXT("scene_texture_id is unsupported or reserved by UE."); return false; }
		return true;
	}
	if (ExpressionType == TEXT("VectorNoise"))
	{
		if (!HasOnlyProperties(Properties, { TEXT("noise_function"), TEXT("quality"), TEXT("tiling"), TEXT("tile_size") }, OutError)
			|| !ValidateOptionalInteger(Properties, TEXT("quality"), 1, 4, OutError)
			|| !ValidateOptionalInteger(Properties, TEXT("tile_size"), 1, 4096, OutError)
			|| !ValidateOptionalBoolean(Properties, TEXT("tiling"), OutError))
		{
			return false;
		}
		FString Function;
		if (Properties->HasField(TEXT("noise_function"))
			&& (!Properties->TryGetStringField(TEXT("noise_function"), Function)
				|| !TSet<FString>{ TEXT("Cellnoise"), TEXT("Perlin3D"), TEXT("PerlinGradient"), TEXT("PerlinCurl"), TEXT("Voronoi") }.Contains(Function)))
		{
			OutError = TEXT("noise_function must be Cellnoise, Perlin3D, PerlinGradient, PerlinCurl or Voronoi.");
			return false;
		}
		return true;
	}
	if (ExpressionType == MaterialFunctionCallType)
	{
		FString FunctionPath;
		if (!HasOnlyProperties(Properties, { TEXT("function_path") }, OutError))
		{
			return false;
		}
		if (!Properties->TryGetStringField(TEXT("function_path"), FunctionPath) || !IsAllowedFunctionPath(FunctionPath))
		{
			OutError = TEXT("function_path must be a Material Function under /Engine/Functions/ or /Game/, e.g. /Engine/Functions/Engine_MaterialFunctions02/Utility/Sine_Remapped.Sine_Remapped.");
			return false;
		}
		return true;
	}
	if (ExpressionType == TEXT("Constant"))
	{
		double Value = 0.0;
		return HasOnlyProperties(Properties, { TEXT("value") }, OutError)
			&& ReadOptionalFiniteNumber(Properties, TEXT("value"), Value, OutError);
	}
	if (ExpressionType == TEXT("Constant2Vector") || ExpressionType == TEXT("Constant3Vector") || ExpressionType == TEXT("Constant4Vector"))
	{
		const TArray<FString> Components = ExpressionType == TEXT("Constant2Vector")
			? TArray<FString>{ TEXT("r"), TEXT("g") }
			: ExpressionType == TEXT("Constant3Vector")
				? TArray<FString>{ TEXT("r"), TEXT("g"), TEXT("b") }
				: TArray<FString>{ TEXT("r"), TEXT("g"), TEXT("b"), TEXT("a") };
		return HasOnlyProperties(Properties, { TEXT("value") }, OutError)
			&& ValidateNumericComponents(Properties, TEXT("value"), Components, OutError);
	}
	if (ExpressionType == TEXT("DepthFade"))
	{
		if (!HasOnlyProperties(Properties, { TEXT("opacity_default"), TEXT("fade_distance_default") }, OutError))
		{
			return false;
		}
		double Opacity = 1.0;
		double FadeDistance = 100.0;
		if (!ReadOptionalFiniteNumber(Properties, TEXT("opacity_default"), Opacity, OutError)
			|| !ReadOptionalFiniteNumber(Properties, TEXT("fade_distance_default"), FadeDistance, OutError))
		{
			return false;
		}
		if (FadeDistance <= 0.0)
		{
			OutError = TEXT("fade_distance_default must be greater than zero.");
			return false;
		}
		return true;
	}

	return HasOnlyProperties(Properties, {}, OutError);
}

namespace
{
const TArray<TPair<FString, EBlendMode>>& BlendModeTable()
{
	static const TArray<TPair<FString, EBlendMode>> Table = {
		{ TEXT("Opaque"), BLEND_Opaque }, { TEXT("Masked"), BLEND_Masked },
		{ TEXT("Translucent"), BLEND_Translucent }, { TEXT("Additive"), BLEND_Additive },
		{ TEXT("Modulate"), BLEND_Modulate }, { TEXT("AlphaComposite"), BLEND_AlphaComposite },
		{ TEXT("AlphaHoldout"), BLEND_AlphaHoldout },
	};
	return Table;
}

const TArray<TPair<FString, EMaterialShadingModel>>& ShadingModelTable()
{
	static const TArray<TPair<FString, EMaterialShadingModel>> Table = {
		{ TEXT("Unlit"), MSM_Unlit }, { TEXT("DefaultLit"), MSM_DefaultLit },
		{ TEXT("Subsurface"), MSM_Subsurface }, { TEXT("PreintegratedSkin"), MSM_PreintegratedSkin },
		{ TEXT("ClearCoat"), MSM_ClearCoat }, { TEXT("SubsurfaceProfile"), MSM_SubsurfaceProfile },
		{ TEXT("TwoSidedFoliage"), MSM_TwoSidedFoliage }, { TEXT("SingleLayerWater"), MSM_SingleLayerWater },
		{ TEXT("ThinTranslucent"), MSM_ThinTranslucent },
	};
	return Table;
}

template <typename TEnum>
const TArray<FString>& TableNames(const TArray<TPair<FString, TEnum>>& Table)
{
	static TArray<FString> Names;
	if (Names.IsEmpty())
	{
		for (const TPair<FString, TEnum>& Pair : Table) Names.Add(Pair.Key);
	}
	return Names;
}
} // namespace

const TArray<FString>& FVFXForgeMaterialOperationModel::GetSupportedBlendModes()
{
	return TableNames(BlendModeTable());
}

bool FVFXForgeMaterialOperationModel::ResolveBlendMode(const FString& Name, EBlendMode& OutBlendMode)
{
	for (const TPair<FString, EBlendMode>& Pair : BlendModeTable())
	{
		if (Pair.Key == Name)
		{
			OutBlendMode = Pair.Value;
			return true;
		}
	}
	return false;
}

FString FVFXForgeMaterialOperationModel::BlendModeName(const EBlendMode BlendMode)
{
	for (const TPair<FString, EBlendMode>& Pair : BlendModeTable())
	{
		if (Pair.Value == BlendMode) return Pair.Key;
	}
	return FString::Printf(TEXT("BlendMode_%d"), static_cast<int32>(BlendMode));
}

const TArray<FString>& FVFXForgeMaterialOperationModel::GetSupportedShadingModels()
{
	return TableNames(ShadingModelTable());
}

bool FVFXForgeMaterialOperationModel::ResolveShadingModel(const FString& Name, EMaterialShadingModel& OutShadingModel)
{
	for (const TPair<FString, EMaterialShadingModel>& Pair : ShadingModelTable())
	{
		if (Pair.Key == Name)
		{
			OutShadingModel = Pair.Value;
			return true;
		}
	}
	return false;
}

bool FVFXForgeMaterialOperationModel::BlendModeReadsOpacity(const EBlendMode BlendMode)
{
	return BlendMode != BLEND_Opaque && BlendMode != BLEND_Masked;
}

bool FVFXForgeMaterialOperationModel::BlendModeReadsOpacityMask(const EBlendMode BlendMode)
{
	return BlendMode == BLEND_Masked;
}

bool FVFXForgeMaterialOperationModel::ValidateMaterialProperties(const TSharedPtr<FJsonObject>& Properties, FString& OutError)
{
	if (!Properties.IsValid())
	{
		OutError = TEXT("properties must be an object.");
		return false;
	}
	static const TSet<FString> Allowed = { TEXT("blend_mode"), TEXT("shading_model"), TEXT("two_sided"), TEXT("opacity_mask_clip_value"), TEXT("move_opacity_pin") };
	bool bAnySetting = false;
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Field : Properties->Values)
	{
		if (!Allowed.Contains(Field.Key))
		{
			OutError = FString::Printf(TEXT("Unknown material property %s. Allowed: %s."), *Field.Key, *FString::Join(Allowed.Array(), TEXT(", ")));
			return false;
		}
		bAnySetting |= Field.Key != TEXT("move_opacity_pin");
	}
	if (!bAnySetting)
	{
		OutError = TEXT("Give at least one of blend_mode, shading_model, two_sided, opacity_mask_clip_value.");
		return false;
	}
	FString Name;
	EBlendMode BlendMode;
	if (Properties->HasField(TEXT("blend_mode"))
		&& (!Properties->TryGetStringField(TEXT("blend_mode"), Name) || !ResolveBlendMode(Name, BlendMode)))
	{
		OutError = FString::Printf(TEXT("blend_mode must be one of: %s."), *FString::Join(GetSupportedBlendModes(), TEXT(", ")));
		return false;
	}
	EMaterialShadingModel ShadingModel;
	if (Properties->HasField(TEXT("shading_model"))
		&& (!Properties->TryGetStringField(TEXT("shading_model"), Name) || !ResolveShadingModel(Name, ShadingModel)))
	{
		OutError = FString::Printf(TEXT("shading_model must be one of: %s."), *FString::Join(GetSupportedShadingModels(), TEXT(", ")));
		return false;
	}
	for (const TCHAR* BoolField : { TEXT("two_sided"), TEXT("move_opacity_pin") })
	{
		bool bValue = false;
		if (Properties->HasField(BoolField) && !Properties->TryGetBoolField(BoolField, bValue))
		{
			OutError = FString::Printf(TEXT("%s must be a boolean."), BoolField);
			return false;
		}
	}
	double Clip = 0.0;
	if (Properties->HasField(TEXT("opacity_mask_clip_value"))
		&& (!Properties->TryGetNumberField(TEXT("opacity_mask_clip_value"), Clip) || !FMath::IsFinite(Clip) || Clip < 0.0 || Clip > 1.0))
	{
		OutError = TEXT("opacity_mask_clip_value must be a number in [0, 1].");
		return false;
	}
	return true;
}
