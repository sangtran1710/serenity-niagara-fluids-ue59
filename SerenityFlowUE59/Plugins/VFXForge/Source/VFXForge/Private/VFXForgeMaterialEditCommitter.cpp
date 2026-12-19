#include "VFXForgeMaterialEditCommitter.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "Engine/Texture.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpression.h"
#include "Materials/MaterialExpressionAbs.h"
#include "Materials/MaterialExpressionBumpOffset.h"
#include "Materials/MaterialExpressionSceneTexture.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionAppendVector.h"
#include "Materials/MaterialExpressionClamp.h"
#include "Materials/MaterialExpressionComment.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant2Vector.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionConstant4Vector.h"
#include "Materials/MaterialExpressionCosine.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionDepthFade.h"
#include "Materials/MaterialExpressionDivide.h"
#include "Materials/MaterialExpressionDynamicParameter.h"
#include "Materials/MaterialExpressionFresnel.h"
#include "Materials/MaterialExpressionFrac.h"
#include "Materials/MaterialExpressionLength.h"
#include "Materials/MaterialExpressionMaterialFunctionCall.h"
#include "Materials/MaterialExpressionMax.h"
#include "Materials/MaterialExpressionMin.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionNamedReroute.h"
#include "Materials/MaterialExpressionReroute.h"
#include "VFXForgeMaterialGraphCleanup.h"
#include "Materials/MaterialExpressionNoise.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionPanner.h"
#include "Materials/MaterialExpressionParticleSubUV.h"
#include "Materials/MaterialExpressionPower.h"
#include "Materials/MaterialExpressionRotator.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSine.h"
#include "Materials/MaterialExpressionSmoothStep.h"
#include "Materials/MaterialExpressionSphereMask.h"
#include "Materials/MaterialExpressionStep.h"
#include "Materials/MaterialExpressionSubtract.h"
#include "Materials/MaterialExpressionTextureBase.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "Materials/MaterialExpressionUtils.h"
#include "Materials/MaterialExpressionTime.h"
#include "Materials/MaterialExpressionVectorNoise.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialFunctionInterface.h"
#include "Misc/PackageName.h"
#include "RHI.h"
#include "ScopedTransaction.h"
#include "UObject/UnrealType.h"
#include "VFXForgeMaterialEditSessionStore.h"
#include "VFXForgeMaterialEditValidator.h"
#include "VFXForgeMaterialInspection.h"
#include "VFXForgeMaterialOperationModel.h"
#include "VFXForgeMaterialLayout.h"

namespace
{
TSharedRef<FJsonObject> MakeCommitError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), false);
	Result->SetStringField(TEXT("error_code"), Code);
	Result->SetStringField(TEXT("error_message"), Message);
	return Result;
}

UMaterialExpression* CreateExpression(UMaterial& Material, const FString& ExpressionType)
{
	// The type-to-class allowlist lives in the operation model so the validator, the schema enum and
	// this factory can never drift apart.
	UClass* ExpressionClass = FVFXForgeMaterialOperationModel::ResolveExpressionClass(ExpressionType);
	if (!ExpressionClass)
	{
		return nullptr;
	}
	return NewObject<UMaterialExpression>(&Material, ExpressionClass, NAME_None, RF_Transactional);
}

// Returns false only for failures that cannot be caught by shape validation -- today that means a
// texture_path which does not resolve to a UTexture. The caller treats false as a commit failure and
// rolls the whole transaction back, matching how every other apply-stage error behaves.
bool ApplyProperties(UMaterialExpression& Expression, const FString& ExpressionType, const TSharedPtr<FJsonObject>& Properties, FString& OutError)
{
	FString Description;
	if (Properties->TryGetStringField(TEXT("description"), Description))
	{
		Expression.Desc = Description.TrimStartAndEnd();
		Expression.bCommentBubbleVisible = !Expression.Desc.IsEmpty();
		if (Properties->Values.Num() == 1)
		{
			return true;
		}
	}
	double NumberValue = 0.0;
	if (ExpressionType == TEXT("ScalarParameter"))
	{
		UMaterialExpressionScalarParameter& Node = static_cast<UMaterialExpressionScalarParameter&>(Expression);
		FString ParameterName;
		if (Properties->TryGetStringField(TEXT("parameter_name"), ParameterName)) Node.ParameterName = FName(*ParameterName);
		if (Properties->TryGetNumberField(TEXT("default_value"), NumberValue)) Node.DefaultValue = static_cast<float>(NumberValue);
	}
	else if (ExpressionType == TEXT("VectorParameter"))
	{
		UMaterialExpressionVectorParameter& Node = static_cast<UMaterialExpressionVectorParameter&>(Expression);
		FString ParameterName;
		if (Properties->TryGetStringField(TEXT("parameter_name"), ParameterName)) Node.ParameterName = FName(*ParameterName);
		const TSharedPtr<FJsonObject>* Color = nullptr;
		if (Properties->TryGetObjectField(TEXT("default_value"), Color) && Color && Color->IsValid())
		{
			double R = 0.0, G = 0.0, B = 0.0, A = 1.0;
			(*Color)->TryGetNumberField(TEXT("r"), R); (*Color)->TryGetNumberField(TEXT("g"), G);
			(*Color)->TryGetNumberField(TEXT("b"), B); (*Color)->TryGetNumberField(TEXT("a"), A);
			Node.DefaultValue = FLinearColor(static_cast<float>(R), static_cast<float>(G), static_cast<float>(B), static_cast<float>(A));
		}
	}
	else if (ExpressionType == TEXT("TextureCoordinate"))
	{
		UMaterialExpressionTextureCoordinate& Node = static_cast<UMaterialExpressionTextureCoordinate&>(Expression);
		if (Properties->TryGetNumberField(TEXT("coordinate_index"), NumberValue)) Node.CoordinateIndex = static_cast<int32>(NumberValue);
		if (Properties->TryGetNumberField(TEXT("u_tiling"), NumberValue)) Node.UTiling = static_cast<float>(NumberValue);
		if (Properties->TryGetNumberField(TEXT("v_tiling"), NumberValue)) Node.VTiling = static_cast<float>(NumberValue);
	}
	else if (ExpressionType == TEXT("TextureSample") || ExpressionType == TEXT("ParticleSubUV"))
	{
		UMaterialExpressionTextureSample& Node = static_cast<UMaterialExpressionTextureSample&>(Expression);
		FString TexturePath;
		// A partial update of an existing node may omit texture_path and keep the texture it has.
		const bool bChangeTexture = Properties->TryGetStringField(TEXT("texture_path"), TexturePath);
		UTexture* Texture = Node.Texture;
		if (bChangeTexture && !FVFXForgeMaterialOperationModel::ResolveTexture(TexturePath, Texture, OutError))
		{
			return false;
		}
		if (!Texture)
		{
			OutError = TEXT("The TextureSample has no texture; provide texture_path.");
			return false;
		}
		if (TexturePath.IsEmpty())
		{
			TexturePath = Texture->GetPathName();
		}
		// UpdateTextureResource() would be the one-step assignment, but although it is declared ENGINE_API
		// its definition is not in the editor DLL's export table, so linking against it fails. The reachable
		// path is the property write plus PostEditChangeProperty, which is the same entry point the details
		// panel uses and what refreshes the cached texture resource; assigning the property alone leaves the
		// node's preview and referenced-texture state stale.
		if (bChangeTexture)
		{
			Node.Texture = Texture;

			// Notify on the Texture property specifically: UMaterialExpressionTextureBase::PostEditChangeProperty
			// keys off that name to refresh the cached texture resource and the referenced-texture list. It runs
			// before the sampler type is written because it may auto-derive one from the texture, and an explicit
			// sampler_type has to win over that.
			if (FProperty* TextureProperty = UMaterialExpressionTextureSample::StaticClass()->FindPropertyByName(
					GET_MEMBER_NAME_CHECKED(UMaterialExpressionTextureBase, Texture)))
			{
				FPropertyChangedEvent TextureChanged(TextureProperty, EPropertyChangeType::ValueSet);
				Node.PostEditChangeProperty(TextureChanged);
			}
		}

		FString SamplerTypeName;
		EMaterialSamplerType SamplerType = Node.SamplerType;
		if (Properties->TryGetStringField(TEXT("sampler_type"), SamplerTypeName))
		{
			if (!FVFXForgeMaterialOperationModel::ResolveSamplerType(SamplerTypeName, SamplerType))
			{
				OutError = FString::Printf(TEXT("sampler_type %s is not supported."), *SamplerTypeName);
				return false;
			}
		}
		else if (bChangeTexture)
		{
			// No explicit sampler_type: ask the engine what this texture wants. Guessing Color here would
			// silently mis-sample normal maps and masks, and the mismatch only surfaces as a compile warning.
			SamplerType = MaterialExpressionUtils::GetSamplerTypeForTexture(Texture, /*ForceNoVT=*/true);
		}
		Node.SamplerType = SamplerType;

		FString SamplerError;
		if (!MaterialExpressionUtils::VerifySamplerType(
				GMaxRHIShaderPlatform, nullptr, Texture, SamplerType, SamplerError))
		{
			OutError = FString::Printf(
				TEXT("texture_path %s cannot be sampled as sampler_type %s: %s"),
				*TexturePath,
				SamplerTypeName.IsEmpty() ? TEXT("<auto>") : *SamplerTypeName,
				*SamplerError);
			return false;
		}
		if (ExpressionType == TEXT("TextureSample")
			&& Properties->TryGetNumberField(TEXT("const_coordinate"), NumberValue))
		{
			Node.ConstCoordinate = static_cast<uint8>(static_cast<int32>(NumberValue));
		}
		if (ExpressionType == TEXT("ParticleSubUV"))
		{
			bool bBlend = true;
			if (Properties->TryGetBoolField(TEXT("blend"), bBlend))
			{
				static_cast<UMaterialExpressionParticleSubUV&>(Expression).bBlend = bBlend ? 1u : 0u;
			}
		}
	}
	else if (ExpressionType == TEXT("DynamicParameter"))
	{
		UMaterialExpressionDynamicParameter& Node =
			static_cast<UMaterialExpressionDynamicParameter&>(Expression);
		if (Properties->TryGetNumberField(TEXT("parameter_index"), NumberValue))
		{
			Node.ParameterIndex = static_cast<uint32>(static_cast<int32>(NumberValue));
		}
		const TArray<TSharedPtr<FJsonValue>>* ChannelNames = nullptr;
		if (Properties->TryGetArrayField(TEXT("channel_names"), ChannelNames) && ChannelNames)
		{
			Node.ParamNames.Reset(4);
			for (const TSharedPtr<FJsonValue>& ChannelName : *ChannelNames)
			{
				FString Name;
				ChannelName->TryGetString(Name);
				Node.ParamNames.Add(Name);
			}
		}
		const TSharedPtr<FJsonObject>* Color = nullptr;
		if (Properties->TryGetObjectField(TEXT("default_value"), Color) && Color && Color->IsValid())
		{
			double R = 0.0, G = 0.0, B = 0.0, A = 1.0;
			(*Color)->TryGetNumberField(TEXT("r"), R); (*Color)->TryGetNumberField(TEXT("g"), G);
			(*Color)->TryGetNumberField(TEXT("b"), B); (*Color)->TryGetNumberField(TEXT("a"), A);
			Node.DefaultValue = FLinearColor(
				static_cast<float>(R), static_cast<float>(G), static_cast<float>(B), static_cast<float>(A));
		}
	}
	else if (ExpressionType == TEXT("Time"))
	{
		bool bIgnorePause = false;
		if (Properties->TryGetBoolField(TEXT("ignore_pause"), bIgnorePause)) static_cast<UMaterialExpressionTime&>(Expression).bIgnorePause = bIgnorePause ? 1u : 0u;
		if (Properties->TryGetNumberField(TEXT("period"), NumberValue))
		{
			// A wrapping clock keeps Time-driven hashes precise however long the level runs.
			static_cast<UMaterialExpressionTime&>(Expression).bOverride_Period = 1u;
			static_cast<UMaterialExpressionTime&>(Expression).Period = static_cast<float>(NumberValue);
		}
	}
	else if (ExpressionType == TEXT("Sine") && Properties->TryGetNumberField(TEXT("period"), NumberValue)) static_cast<UMaterialExpressionSine&>(Expression).Period = static_cast<float>(NumberValue);
	else if (ExpressionType == TEXT("Fresnel"))
	{
		UMaterialExpressionFresnel& Node = static_cast<UMaterialExpressionFresnel&>(Expression);
		if (Properties->TryGetNumberField(TEXT("exponent"), NumberValue)) Node.Exponent = static_cast<float>(NumberValue);
		if (Properties->TryGetNumberField(TEXT("base_reflect_fraction"), NumberValue)) Node.BaseReflectFraction = static_cast<float>(NumberValue);
	}
	else if (ExpressionType == TEXT("Panner"))
	{
		UMaterialExpressionPanner& Node = static_cast<UMaterialExpressionPanner&>(Expression);
		if (Properties->TryGetNumberField(TEXT("speed_x"), NumberValue)) Node.SpeedX = static_cast<float>(NumberValue);
		if (Properties->TryGetNumberField(TEXT("speed_y"), NumberValue)) Node.SpeedY = static_cast<float>(NumberValue);
	}
	else if (ExpressionType == TEXT("Noise"))
	{
		UMaterialExpressionNoise& Node = static_cast<UMaterialExpressionNoise&>(Expression);
		if (Properties->TryGetNumberField(TEXT("scale"), NumberValue)) Node.Scale = static_cast<float>(NumberValue);
		if (Properties->TryGetNumberField(TEXT("detail_levels"), NumberValue)) Node.Levels = static_cast<int32>(NumberValue);
	}
	else if (ExpressionType == TEXT("Lerp"))
	{
		UMaterialExpressionLinearInterpolate& Node = static_cast<UMaterialExpressionLinearInterpolate&>(Expression);
		if (Properties->TryGetNumberField(TEXT("const_a"), NumberValue)) Node.ConstA = static_cast<float>(NumberValue);
		if (Properties->TryGetNumberField(TEXT("const_b"), NumberValue)) Node.ConstB = static_cast<float>(NumberValue);
		if (Properties->TryGetNumberField(TEXT("const_alpha"), NumberValue)) Node.ConstAlpha = static_cast<float>(NumberValue);
	}
	else if (ExpressionType == TEXT("Clamp"))
	{
		UMaterialExpressionClamp& Node = static_cast<UMaterialExpressionClamp&>(Expression);
		if (Properties->TryGetNumberField(TEXT("min_default"), NumberValue)) Node.MinDefault = static_cast<float>(NumberValue);
		if (Properties->TryGetNumberField(TEXT("max_default"), NumberValue)) Node.MaxDefault = static_cast<float>(NumberValue);
		FString ClampMode;
		if (Properties->TryGetStringField(TEXT("clamp_mode"), ClampMode))
		{
			Node.ClampMode = ClampMode == TEXT("Min") ? CMODE_ClampMin
				: ClampMode == TEXT("Max") ? CMODE_ClampMax
				: CMODE_Clamp;
		}
	}
	else if (ExpressionType == TEXT("Power") && Properties->TryGetNumberField(TEXT("const_exponent"), NumberValue))
	{
		static_cast<UMaterialExpressionPower&>(Expression).ConstExponent = static_cast<float>(NumberValue);
	}
	else if (ExpressionType == TEXT("Subtract") || ExpressionType == TEXT("Divide"))
	{
		float* ConstA = nullptr;
		float* ConstB = nullptr;
		if (ExpressionType == TEXT("Subtract"))
		{
			UMaterialExpressionSubtract& Node = static_cast<UMaterialExpressionSubtract&>(Expression);
			ConstA = &Node.ConstA;
			ConstB = &Node.ConstB;
		}
		else
		{
			UMaterialExpressionDivide& Node = static_cast<UMaterialExpressionDivide&>(Expression);
			ConstA = &Node.ConstA;
			ConstB = &Node.ConstB;
		}
		if (Properties->TryGetNumberField(TEXT("const_a"), NumberValue)) *ConstA = static_cast<float>(NumberValue);
		if (Properties->TryGetNumberField(TEXT("const_b"), NumberValue)) *ConstB = static_cast<float>(NumberValue);
	}
	else if (ExpressionType == TEXT("Rotator"))
	{
		UMaterialExpressionRotator& Node = static_cast<UMaterialExpressionRotator&>(Expression);
		if (Properties->TryGetNumberField(TEXT("center_x"), NumberValue)) Node.CenterX = static_cast<float>(NumberValue);
		if (Properties->TryGetNumberField(TEXT("center_y"), NumberValue)) Node.CenterY = static_cast<float>(NumberValue);
		if (Properties->TryGetNumberField(TEXT("speed"), NumberValue)) Node.Speed = static_cast<float>(NumberValue);
		if (Properties->TryGetNumberField(TEXT("const_coordinate"), NumberValue)) Node.ConstCoordinate = static_cast<uint32>(NumberValue);
	}
	else if (ExpressionType == TEXT("BumpOffset"))
	{
		UMaterialExpressionBumpOffset& Node = static_cast<UMaterialExpressionBumpOffset&>(Expression);
		if (Properties->TryGetNumberField(TEXT("height_ratio"), NumberValue)) Node.HeightRatio = static_cast<float>(NumberValue);
		if (Properties->TryGetNumberField(TEXT("reference_plane"), NumberValue)) Node.ReferencePlane = static_cast<float>(NumberValue);
		if (Properties->TryGetNumberField(TEXT("const_coordinate"), NumberValue)) Node.ConstCoordinate = static_cast<uint32>(NumberValue);
	}
	else if (ExpressionType == TEXT("SceneTexture"))
	{
		UMaterialExpressionSceneTexture& Node = static_cast<UMaterialExpressionSceneTexture&>(Expression);
		if (Properties->TryGetNumberField(TEXT("scene_texture_id"), NumberValue)) Node.SceneTextureId = static_cast<ESceneTextureId>(static_cast<int32>(NumberValue));
		bool BoolValue = false;
		if (Properties->TryGetBoolField(TEXT("filtered"), BoolValue)) Node.bFiltered = BoolValue;
	}
	else if (ExpressionType == TEXT("SphereMask"))
	{
		UMaterialExpressionSphereMask& Node = static_cast<UMaterialExpressionSphereMask&>(Expression);
		if (Properties->TryGetNumberField(TEXT("radius"), NumberValue)) Node.AttenuationRadius = static_cast<float>(NumberValue);
		if (Properties->TryGetNumberField(TEXT("hardness_percent"), NumberValue)) Node.HardnessPercent = static_cast<float>(NumberValue);
	}
	else if (ExpressionType == TEXT("RadialGradient")
		|| ExpressionType == TEXT("RadialGradientExponential")
		|| ExpressionType == FVFXForgeMaterialOperationModel::MaterialFunctionCallType)
	{
		FString RequestedPath;
		Properties->TryGetStringField(TEXT("function_path"), RequestedPath);
		const FString FunctionPath = ExpressionType == TEXT("RadialGradient")
			? FString(TEXT("/Engine/Functions/Engine_MaterialFunctions01/Gradient/RadialGradient.RadialGradient"))
			: ExpressionType == TEXT("RadialGradientExponential")
				? FString(TEXT("/Engine/Functions/Engine_MaterialFunctions01/Gradient/RadialGradientExponential.RadialGradientExponential"))
				: RequestedPath;
		UMaterialFunctionInterface* Function = nullptr;
		FString FunctionError;
		if (!FVFXForgeMaterialOperationModel::ResolveMaterialFunction(FunctionPath, Function, FunctionError))
		{
			OutError = FunctionError;
			return false;
		}
		UMaterialExpressionMaterialFunctionCall& Node =
			static_cast<UMaterialExpressionMaterialFunctionCall&>(Expression);
		if (!Function || !Node.SetMaterialFunction(Function))
		{
			OutError = FString::Printf(
				TEXT("Could not bind the allowlisted material function %s."), *FunctionPath);
			return false;
		}
		Node.UpdateFromFunctionResource();
	}
	else if (ExpressionType == TEXT("ComponentMask"))
	{
		UMaterialExpressionComponentMask& Node = static_cast<UMaterialExpressionComponentMask&>(Expression);
		bool bEnabled = false;
		if (Properties->TryGetBoolField(TEXT("r"), bEnabled)) Node.R = bEnabled ? 1u : 0u;
		if (Properties->TryGetBoolField(TEXT("g"), bEnabled)) Node.G = bEnabled ? 1u : 0u;
		if (Properties->TryGetBoolField(TEXT("b"), bEnabled)) Node.B = bEnabled ? 1u : 0u;
		if (Properties->TryGetBoolField(TEXT("a"), bEnabled)) Node.A = bEnabled ? 1u : 0u;
	}
	else if (ExpressionType == TEXT("DepthFade"))
	{
		UMaterialExpressionDepthFade& Node = static_cast<UMaterialExpressionDepthFade&>(Expression);
		if (Properties->TryGetNumberField(TEXT("opacity_default"), NumberValue)) Node.OpacityDefault = static_cast<float>(NumberValue);
		if (Properties->TryGetNumberField(TEXT("fade_distance_default"), NumberValue)) Node.FadeDistanceDefault = static_cast<float>(NumberValue);
	}
	else if (ExpressionType == FVFXForgeMaterialOperationModel::NamedRerouteDeclarationType)
	{
		UMaterialExpressionNamedRerouteDeclaration& Node = static_cast<UMaterialExpressionNamedRerouteDeclaration&>(Expression);
		FString Name;
		const bool bRename = Properties->TryGetStringField(TEXT("name"), Name);
		// Written directly rather than through SetEditableName: the validator already guaranteed the
		// name is unique, and SetEditableName would silently suffix it ("Age_2") on any clash instead of
		// failing, leaving usages staged by name pointing at a different spelling.
		if (bRename)
		{
			Node.Name = FName(*Name);
		}
		const TSharedPtr<FJsonObject>* Color = nullptr;
		if (Properties->TryGetObjectField(TEXT("node_color"), Color) && Color && Color->IsValid())
		{
			double R = 0.0, G = 0.0, B = 0.0, A = 1.0;
			(*Color)->TryGetNumberField(TEXT("r"), R); (*Color)->TryGetNumberField(TEXT("g"), G);
			(*Color)->TryGetNumberField(TEXT("b"), B); (*Color)->TryGetNumberField(TEXT("a"), A);
			Node.NodeColor = FLinearColor(static_cast<float>(R), static_cast<float>(G), static_cast<float>(B), static_cast<float>(A));
		}
		// PostInitProperties assigns VariableGuid only in a real editor world; usages bind by it.
		if (!Node.VariableGuid.IsValid())
		{
			Node.VariableGuid = FGuid::NewGuid();
		}
	}
	else if (ExpressionType == TEXT("Multiply") || ExpressionType == TEXT("Add")
		|| ExpressionType == TEXT("Min") || ExpressionType == TEXT("Max"))
	{
		// These four share the ConstA/ConstB layout but not a base class.
		float* ConstA = nullptr;
		float* ConstB = nullptr;
		if (auto* Multiply = Cast<UMaterialExpressionMultiply>(&Expression)) { ConstA = &Multiply->ConstA; ConstB = &Multiply->ConstB; }
		else if (auto* AddNode = Cast<UMaterialExpressionAdd>(&Expression)) { ConstA = &AddNode->ConstA; ConstB = &AddNode->ConstB; }
		else if (auto* MinNode = Cast<UMaterialExpressionMin>(&Expression)) { ConstA = &MinNode->ConstA; ConstB = &MinNode->ConstB; }
		else if (auto* MaxNode = Cast<UMaterialExpressionMax>(&Expression)) { ConstA = &MaxNode->ConstA; ConstB = &MaxNode->ConstB; }
		if (ConstA && Properties->TryGetNumberField(TEXT("const_a"), NumberValue)) *ConstA = static_cast<float>(NumberValue);
		if (ConstB && Properties->TryGetNumberField(TEXT("const_b"), NumberValue)) *ConstB = static_cast<float>(NumberValue);
	}
	else if (ExpressionType == TEXT("VectorNoise"))
	{
		UMaterialExpressionVectorNoise& Node = static_cast<UMaterialExpressionVectorNoise&>(Expression);
		FString Function;
		if (Properties->TryGetStringField(TEXT("noise_function"), Function))
		{
			Node.NoiseFunction = Function == TEXT("Perlin3D") ? VNF_VectorALU
				: Function == TEXT("PerlinGradient") ? VNF_GradientALU
				: Function == TEXT("PerlinCurl") ? VNF_CurlALU
				: Function == TEXT("Voronoi") ? VNF_VoronoiALU
				: VNF_CellnoiseALU;
		}
		if (Properties->TryGetNumberField(TEXT("quality"), NumberValue)) Node.Quality = static_cast<int32>(NumberValue);
		bool bTiling = false;
		if (Properties->TryGetBoolField(TEXT("tiling"), bTiling)) Node.bTiling = bTiling ? 1u : 0u;
		if (Properties->TryGetNumberField(TEXT("tile_size"), NumberValue)) Node.TileSize = static_cast<uint32>(NumberValue);
	}
	else if (ExpressionType == TEXT("Step"))
	{
		UMaterialExpressionStep& Node = static_cast<UMaterialExpressionStep&>(Expression);
		if (Properties->TryGetNumberField(TEXT("const_x"), NumberValue)) Node.ConstX = static_cast<float>(NumberValue);
		if (Properties->TryGetNumberField(TEXT("const_y"), NumberValue)) Node.ConstY = static_cast<float>(NumberValue);
	}
	else if (ExpressionType == TEXT("SmoothStep"))
	{
		UMaterialExpressionSmoothStep& Node = static_cast<UMaterialExpressionSmoothStep&>(Expression);
		if (Properties->TryGetNumberField(TEXT("const_min"), NumberValue)) Node.ConstMin = static_cast<float>(NumberValue);
		if (Properties->TryGetNumberField(TEXT("const_max"), NumberValue)) Node.ConstMax = static_cast<float>(NumberValue);
		if (Properties->TryGetNumberField(TEXT("const_value"), NumberValue)) Node.ConstValue = static_cast<float>(NumberValue);
	}
	else if (ExpressionType == TEXT("Cosine") && Properties->TryGetNumberField(TEXT("period"), NumberValue))
	{
		static_cast<UMaterialExpressionCosine&>(Expression).Period = static_cast<float>(NumberValue);
	}
	else if (ExpressionType == TEXT("Constant") && Properties->TryGetNumberField(TEXT("value"), NumberValue))
	{
		static_cast<UMaterialExpressionConstant&>(Expression).R = static_cast<float>(NumberValue);
	}
	else if (ExpressionType == TEXT("Constant2Vector") || ExpressionType == TEXT("Constant3Vector") || ExpressionType == TEXT("Constant4Vector"))
	{
		const TSharedPtr<FJsonObject>* Value = nullptr;
		if (Properties->TryGetObjectField(TEXT("value"), Value) && Value && Value->IsValid())
		{
			double R = 0.0, G = 0.0, B = 0.0, A = 0.0;
			const bool bR = (*Value)->TryGetNumberField(TEXT("r"), R);
			const bool bG = (*Value)->TryGetNumberField(TEXT("g"), G);
			const bool bB = (*Value)->TryGetNumberField(TEXT("b"), B);
			const bool bA = (*Value)->TryGetNumberField(TEXT("a"), A);
			if (auto* Vec2 = Cast<UMaterialExpressionConstant2Vector>(&Expression))
			{
				if (bR) Vec2->R = static_cast<float>(R);
				if (bG) Vec2->G = static_cast<float>(G);
			}
			else
			{
				FLinearColor& Constant = ExpressionType == TEXT("Constant3Vector")
					? static_cast<UMaterialExpressionConstant3Vector&>(Expression).Constant
					: static_cast<UMaterialExpressionConstant4Vector&>(Expression).Constant;
				if (bR) Constant.R = static_cast<float>(R);
				if (bG) Constant.G = static_cast<float>(G);
				if (bB) Constant.B = static_cast<float>(B);
				if (bA) Constant.A = static_cast<float>(A);
			}
		}
	}
	if (UMaterialExpressionParameter* Parameter = Cast<UMaterialExpressionParameter>(&Expression))
	{
		FString Group;
		if (Properties->TryGetStringField(TEXT("group"), Group)) Parameter->Group = FName(*Group);
		if (Properties->TryGetNumberField(TEXT("sort_priority"), NumberValue)) Parameter->SortPriority = static_cast<int32>(NumberValue);
	}
	// NamedRerouteUsage has no properties of its own to write here; its declaration is bound in a
	// second pass once every staged node exists, so it may reference a declaration staged after it.
	return true;
}

UMaterialExpressionNamedRerouteDeclaration* FindDeclarationByName(UMaterial& Material, const FName Name)
{
	for (UMaterialExpression* Expression : Material.GetExpressionCollection().Expressions)
	{
		UMaterialExpressionNamedRerouteDeclaration* Declaration = Cast<UMaterialExpressionNamedRerouteDeclaration>(Expression);
		if (Declaration && Declaration->Name == Name)
		{
			return Declaration;
		}
	}
	return nullptr;
}

UMaterialExpression* ResolveExpression(const FString& Reference, const TMap<FString, UMaterialExpression*>& Expressions)
{
	return Expressions.FindRef(Reference);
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

FExpressionInput* FindInput(UMaterialExpression& Expression, const FString& InputName)
{
	// Function call pins show as "Name (S)" in the editor; accept the bare function input name too.
	if (UMaterialExpressionMaterialFunctionCall* Call = Cast<UMaterialExpressionMaterialFunctionCall>(&Expression))
	{
		for (FFunctionExpressionInput& FunctionInput : Call->FunctionInputs)
		{
			if (FunctionInput.Input.InputName.ToString() == InputName)
			{
				return &FunctionInput.Input;
			}
		}
	}
	// The declaration's single pin is unnamed in the editor; accept its member name.
	if (UMaterialExpressionNamedRerouteDeclaration* Declaration = Cast<UMaterialExpressionNamedRerouteDeclaration>(&Expression))
	{
		return InputName == TEXT("Input") ? &Declaration->Input : nullptr;
	}
	for (int32 Index = 0; FExpressionInput* Input = Expression.GetInput(Index); ++Index)
	{
		FName Candidate = Expression.GetInputName(Index);
		if (Candidate.IsNone() && Input) Candidate = Input->InputName;
		if (Input && Candidate.ToString() == InputName) return Input;
	}
	return FindInputByMemberName(Expression, InputName);
}

void SnapshotInput(FExpressionInput& Input, TMap<FExpressionInput*, FExpressionInput>& Snapshots)
{
	if (!Snapshots.Contains(&Input)) Snapshots.Add(&Input, Input);
}

// Everything a commit changes on nodes that already existed, so a failure anywhere restores the
// graph exactly. Deleted nodes stay alive (only unlinked) until the commit has succeeded.
struct FCommitUndo
{
	TArray<UMaterialExpression*> RemovedExpressions;
	TArray<UMaterialExpressionComment*> RemovedComments;
	// Editable properties of nodes whose properties were set, exported as text before the write.
	TMap<UMaterialExpression*, TMap<FProperty*, FString>> PropertySnapshots;
	TMap<UMaterialExpression*, FIntPoint> Positions;
	TMap<UMaterialExpressionComment*, FIntPoint> CommentSizes;
	TArray<UMaterialExpressionComment*> NewComments;
	TMap<UMaterialExpression*, bool> Collapsed;
	// Material output pins whose inline constant was switched off by a connection.
	TArray<TFunction<void()>> OutputConstantRestores;
	// Restores blend mode, shading model, two-sidedness and clip value changed by SetMaterialProperties.
	TFunction<void()> MaterialSettingsRestore;
	TFunction<void()> RootPositionRestore;
	TArray<TFunction<void()>> PresentationLabelRestores;
};

// The Material editor can type an inline constant on an output pin (UseConstant). While it is set the
// compiler ignores whatever is wired into the pin, so connecting through the API must clear it the way
// the editor's own pin connection does; otherwise e.g. OpacityMask keeps compiling as a constant 1.
void ClearOutputConstant(UMaterial& Material, EMaterialProperty Property, FCommitUndo& Undo)
{
	UMaterialEditorOnlyData* Data = Material.GetEditorOnlyData();
	if (!Data)
	{
		return;
	}
	auto Clear = [&Undo](auto& Input)
	{
		if (!Input.UseConstant)
		{
			return;
		}
		Input.UseConstant = 0;
		auto* Pin = &Input;
		Undo.OutputConstantRestores.Add([Pin]() { Pin->UseConstant = 1; });
	};
	switch (Property)
	{
	case MP_BaseColor: Clear(Data->BaseColor); break;
	case MP_EmissiveColor: Clear(Data->EmissiveColor); break;
	case MP_Opacity: Clear(Data->Opacity); break;
	case MP_OpacityMask: Clear(Data->OpacityMask); break;
	case MP_Roughness: Clear(Data->Roughness); break;
	case MP_Metallic: Clear(Data->Metallic); break;
	case MP_Specular: Clear(Data->Specular); break;
	case MP_Normal: Clear(Data->Normal); break;
	case MP_AmbientOcclusion: Clear(Data->AmbientOcclusion); break;
	case MP_Refraction: Clear(Data->Refraction); break;
	case MP_WorldPositionOffset: Clear(Data->WorldPositionOffset); break;
	case MP_PixelDepthOffset: Clear(Data->PixelDepthOffset); break;
	default: break;
	}
}

// Applies stage_set_material_properties. When the blend mode moves coverage between the translucent
// family (Opacity) and Masked (OpacityMask), the wired coverage expression follows to the pin the new
// mode reads, unless that pin is already wired or move_opacity_pin is false. The pin the new mode reads
// also gets its editor inline constant cleared, since that constant would otherwise hide the wire.
TSharedRef<FJsonObject> ApplyMaterialSettings(UMaterial& Material, const TSharedPtr<FJsonObject>& Properties, TMap<FExpressionInput*, FExpressionInput>& InputSnapshots, FCommitUndo& Undo)
{
	const EBlendMode PreviousBlendMode = Material.BlendMode;
	const EMaterialShadingModel PreviousShadingModel = Material.GetShadingModels().GetFirstShadingModel();
	const bool bPreviousTwoSided = Material.TwoSided != 0;
	const float PreviousClip = Material.OpacityMaskClipValue;
	const bool bShadingModelGiven = Properties->HasField(TEXT("shading_model"));
	UMaterial* MaterialPtr = &Material;
	Undo.MaterialSettingsRestore = [MaterialPtr, PreviousBlendMode, PreviousShadingModel, bPreviousTwoSided, PreviousClip, bShadingModelGiven]()
	{
		MaterialPtr->BlendMode = PreviousBlendMode;
		if (bShadingModelGiven) MaterialPtr->SetShadingModel(PreviousShadingModel);
		MaterialPtr->TwoSided = bPreviousTwoSided ? 1 : 0;
		MaterialPtr->OpacityMaskClipValue = PreviousClip;
	};

	FString Name;
	EBlendMode NewBlendMode = PreviousBlendMode;
	if (Properties->TryGetStringField(TEXT("blend_mode"), Name))
	{
		FVFXForgeMaterialOperationModel::ResolveBlendMode(Name, NewBlendMode);
		Material.BlendMode = NewBlendMode;
	}
	EMaterialShadingModel NewShadingModel = PreviousShadingModel;
	if (Properties->TryGetStringField(TEXT("shading_model"), Name) && FVFXForgeMaterialOperationModel::ResolveShadingModel(Name, NewShadingModel))
	{
		Material.SetShadingModel(NewShadingModel);
	}
	bool bTwoSided = false;
	if (Properties->TryGetBoolField(TEXT("two_sided"), bTwoSided))
	{
		Material.TwoSided = bTwoSided ? 1 : 0;
	}
	double Clip = 0.0;
	if (Properties->TryGetNumberField(TEXT("opacity_mask_clip_value"), Clip))
	{
		Material.OpacityMaskClipValue = static_cast<float>(Clip);
	}

	bool bMovePin = true;
	Properties->TryGetBoolField(TEXT("move_opacity_pin"), bMovePin);
	FExpressionInput* Opacity = Material.GetExpressionInputForProperty(MP_Opacity);
	FExpressionInput* OpacityMask = Material.GetExpressionInputForProperty(MP_OpacityMask);
	FString Moved;
	auto MovePin = [&InputSnapshots](FExpressionInput& From, FExpressionInput& To)
	{
		SnapshotInput(From, InputSnapshots);
		SnapshotInput(To, InputSnapshots);
		To.Connect(From.OutputIndex, From.Expression);
		From.Expression = nullptr;
		From.OutputIndex = 0;
	};
	if (bMovePin && Opacity && OpacityMask && NewBlendMode != PreviousBlendMode)
	{
		if (FVFXForgeMaterialOperationModel::BlendModeReadsOpacityMask(NewBlendMode) && Opacity->Expression && !OpacityMask->Expression)
		{
			MovePin(*Opacity, *OpacityMask);
			Moved = TEXT("Opacity->OpacityMask");
		}
		else if (FVFXForgeMaterialOperationModel::BlendModeReadsOpacity(NewBlendMode) && OpacityMask->Expression && !Opacity->Expression)
		{
			MovePin(*OpacityMask, *Opacity);
			Moved = TEXT("OpacityMask->Opacity");
		}
	}
	if (FVFXForgeMaterialOperationModel::BlendModeReadsOpacityMask(NewBlendMode) && OpacityMask && OpacityMask->Expression)
	{
		ClearOutputConstant(Material, MP_OpacityMask, Undo);
	}
	if (FVFXForgeMaterialOperationModel::BlendModeReadsOpacity(NewBlendMode) && Opacity && Opacity->Expression)
	{
		ClearOutputConstant(Material, MP_Opacity, Undo);
	}

	TSharedRef<FJsonObject> Report = MakeShared<FJsonObject>();
	Report->SetStringField(TEXT("blend_mode_before"), FVFXForgeMaterialOperationModel::BlendModeName(PreviousBlendMode));
	Report->SetStringField(TEXT("blend_mode"), FVFXForgeMaterialOperationModel::BlendModeName(NewBlendMode));
	Report->SetBoolField(TEXT("two_sided"), Material.TwoSided != 0);
	Report->SetNumberField(TEXT("opacity_mask_clip_value"), Material.OpacityMaskClipValue);
	if (!Moved.IsEmpty())
	{
		Report->SetStringField(TEXT("coverage_pin_moved"), Moved);
	}
	return Report;
}

void SnapshotEditableProperties(UMaterialExpression& Expression, FCommitUndo& Undo)
{
	if (Undo.PropertySnapshots.Contains(&Expression))
	{
		return;
	}
	TMap<FProperty*, FString>& Snapshot = Undo.PropertySnapshots.Add(&Expression);
	for (TFieldIterator<FProperty> It(Expression.GetClass()); It; ++It)
	{
		FProperty* Property = *It;
		// Pins are restored through the input snapshots; everything the details panel can edit is here.
		if (!Property->HasAnyPropertyFlags(CPF_Edit) && Property->GetFName() != TEXT("bCommentBubbleVisible"))
		{
			continue;
		}
		FString Text;
		Property->ExportTextItem_InContainer(Text, &Expression, nullptr, nullptr, PPF_None);
		Snapshot.Add(Property, MoveTemp(Text));
	}
}

void Rollback(UMaterial& Material, const TMap<FExpressionInput*, FExpressionInput>& InputSnapshots, const TArray<UMaterialExpression*>& NewExpressions, FCommitUndo& Undo)
{
	for (UMaterialExpression* Expression : Undo.RemovedExpressions)
	{
		Material.GetExpressionCollection().AddExpression(Expression);
	}
	for (UMaterialExpressionComment* Comment : Undo.RemovedComments)
	{
		Material.GetExpressionCollection().AddComment(Comment);
	}
	for (const TPair<FExpressionInput*, FExpressionInput>& Snapshot : InputSnapshots)
	{
		*Snapshot.Key = Snapshot.Value;
	}
	for (const TPair<UMaterialExpression*, TMap<FProperty*, FString>>& Node : Undo.PropertySnapshots)
	{
		for (const TPair<FProperty*, FString>& Property : Node.Value)
		{
			Property.Key->ImportText_InContainer(*Property.Value, Node.Key, Node.Key, PPF_None);
		}
	}
	for (const TPair<UMaterialExpression*, FIntPoint>& Position : Undo.Positions)
	{
		Position.Key->MaterialExpressionEditorX = Position.Value.X;
		Position.Key->MaterialExpressionEditorY = Position.Value.Y;
	}
	for (const TPair<UMaterialExpression*, bool>& Previous : Undo.Collapsed)
	{
		Previous.Key->bCollapsed = Previous.Value ? 1u : 0u;
	}
	for (const TPair<UMaterialExpressionComment*, FIntPoint>& Size : Undo.CommentSizes)
	{
		Size.Key->SizeX = Size.Value.X;
		Size.Key->SizeY = Size.Value.Y;
	}
	for (const TFunction<void()>& Restore : Undo.OutputConstantRestores)
	{
		Restore();
	}
	if (Undo.MaterialSettingsRestore)
	{
		Undo.MaterialSettingsRestore();
	}
	if (Undo.RootPositionRestore) Undo.RootPositionRestore();
	for (const auto& Restore : Undo.PresentationLabelRestores) Restore();
	for (UMaterialExpression* Expression : NewExpressions)
	{
		if (Expression)
		{
			Material.GetExpressionCollection().RemoveExpression(Expression);
			Expression->MarkAsGarbage();
		}
	}
	for (UMaterialExpressionComment* Comment : Undo.NewComments)
	{
		Material.GetExpressionCollection().RemoveComment(Comment);
		Comment->MarkAsGarbage();
	}
	Material.PostEditChange();
}

UMaterialExpressionComment* FindCommentByRef(UMaterial& Material, const FString& Reference)
{
	for (UMaterialExpressionComment* Comment : Material.GetExpressionCollection().EditorComments)
	{
		if (Comment && Comment->MaterialExpressionGuid.IsValid()
			&& Reference == FString::Printf(TEXT("material-expression:%s"), *Comment->MaterialExpressionGuid.ToString()))
		{
			return Comment;
		}
	}
	return nullptr;
}

// Unlinks every pin and Material output that reads Expression, recording each for rollback.
void UnlinkConsumers(UMaterial& Material, const UMaterialExpression* Expression, TMap<FExpressionInput*, FExpressionInput>& Snapshots)
{
	for (UMaterialExpression* Consumer : Material.GetExpressionCollection().Expressions)
	{
		if (!Consumer)
		{
			continue;
		}
		for (int32 Index = 0; FExpressionInput* Input = Consumer->GetInput(Index); ++Index)
		{
			if (Input && Input->Expression == Expression)
			{
				Consumer->Modify();
				SnapshotInput(*Input, Snapshots);
				Input->Expression = nullptr;
				Input->OutputIndex = 0;
			}
		}
	}
	for (int32 PropertyIndex = 0; PropertyIndex < MP_MAX; ++PropertyIndex)
	{
		FExpressionInput* Input = Material.GetExpressionInputForProperty(static_cast<EMaterialProperty>(PropertyIndex));
		if (Input && Input->Expression == Expression)
		{
			SnapshotInput(*Input, Snapshots);
			Input->Expression = nullptr;
			Input->OutputIndex = 0;
		}
	}
}

void GatherConnectedMaterialOutputs(UMaterial& Material, TArray<FString>& OutOutputs)
{
	for (const TPair<FString, EMaterialProperty>& Pair :
		FVFXForgeMaterialOperationModel::GetAllowedMaterialOutputTable())
	{
		const FExpressionInput* Input = Material.GetExpressionInputForProperty(Pair.Value);
		if (Input && Input->Expression)
		{
			OutOutputs.Add(Pair.Key);
		}
	}
}
}

bool FVFXForgeMaterialEditCommitter::Commit(const FVFXForgeMaterialEditSession& Session, const bool bSaveAsset, TSharedPtr<FJsonObject>& OutResult)
{
    if (Session.ExtractionPlan.IsValid())
    {
        OutResult = MakeCommitError(TEXT("EXTRACTION_COMMIT_NOT_VERIFIED"), TEXT("Extraction requires candidate visual equivalence and a verified two-asset recovery commit; the ordinary single-material committer cannot apply it."));
        return false;
    }
	if (!IsInGameThread())
	{
		OutResult = MakeCommitError(TEXT("GAME_THREAD_REQUIRED"), TEXT("Material commit must execute on the Unreal game thread."));
		return false;
	}
	FString LoadErrorCode;
	FString LoadErrorMessage;
	UMaterial* Material = FVFXForgeMaterialInspection::LoadMaterial(Session.TargetAssetPath, LoadErrorCode, LoadErrorMessage);
	if (!Material)
	{
		OutResult = MakeCommitError(LoadErrorCode, LoadErrorMessage);
		return false;
	}
	if (!Material->GetPathName().StartsWith(TEXT("/Game/"), ESearchCase::CaseSensitive))
	{
		OutResult = MakeCommitError(TEXT("COMMIT_TARGET_NOT_PROJECT_ASSET"), TEXT("Material commit is allowed only for /Game/ project assets; /Engine/ and non-project assets are rejected."));
		return false;
	}
	UPackage* Package = Material->GetOutermost();
	const bool bInitiallyDirty = Package->IsDirty();
	const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
	if (Filename.IsEmpty() || IFileManager::Get().IsReadOnly(*Filename))
	{
		OutResult = MakeCommitError(TEXT("COMMIT_TARGET_READ_ONLY"), TEXT("The target Material package is read-only and cannot be committed."));
		return false;
	}
	const FString CurrentFingerprint = FVFXForgeMaterialInspection::BuildGraphFingerprint(*Material);
	if (Session.BaselineFingerprint.IsEmpty() || CurrentFingerprint != Session.BaselineFingerprint)
	{
		OutResult = MakeCommitError(TEXT("EDIT_CONFLICT"), TEXT("The target Material graph changed after this edit session began."));
		return false;
	}

	TSharedPtr<FJsonObject> Validation;
	if (!FVFXForgeMaterialEditValidator::Validate(Session, Validation))
	{
		OutResult = Validation;
		return false;
	}
	bool bValid = false;
	Validation->TryGetBoolField(TEXT("valid"), bValid);
	if (!bValid)
	{
		OutResult = MakeCommitError(TEXT("EDIT_VALIDATION_FAILED"), TEXT("The material edit session is not valid and cannot be committed."));
		OutResult->SetObjectField(TEXT("validation"), Validation.ToSharedRef());
		return false;
	}
	if (Session.StagedOperations.IsEmpty())
	{
		OutResult = MakeCommitError(TEXT("EDIT_PLAN_EMPTY"), TEXT("The material edit session has no staged operations to commit."));
		return false;
	}
	TSet<FGuid> CleanupOriginalNodes;
	FString CleanupConnectionsBefore, CleanupValuesBefore;
	if (Session.bGraphCleanup)
	{
		if (Session.CleanupBaselineSignature.IsEmpty() || Session.CleanupBaselineSignature != FVFXForgeMaterialGraphCleanup::BaselineSignature(*Material))
		{
			OutResult = MakeCommitError(TEXT("EDIT_CONFLICT"), TEXT("Cleanup baseline changed (including parameters, comments or root placement); nothing was modified.")); return false;
		}
		for (const auto& Op : Session.StagedOperations)
		{
			const bool bAllowed = Op.Type == EVFXForgeMaterialStagedOperationType::MoveExpression || Op.Type == EVFXForgeMaterialStagedOperationType::AddComment
				|| Op.Type == EVFXForgeMaterialStagedOperationType::ConnectExpressions || Op.Type == EVFXForgeMaterialStagedOperationType::ConnectMaterialOutput
				|| (Op.Type == EVFXForgeMaterialStagedOperationType::AddExpression && (Op.ExpressionType == TEXT("NamedRerouteDeclaration") || Op.ExpressionType == TEXT("NamedRerouteUsage")));
			if (!bAllowed) { OutResult = MakeCommitError(TEXT("CLEANUP_MIXED_EDIT_REFUSED"), TEXT("Cleanup cannot contain shader value/operator/deletion edits.")); return false; }
		}
		for (UMaterialExpression* Node : Material->GetExpressionCollection().Expressions) if (Node) CleanupOriginalNodes.Add(Node->MaterialExpressionGuid);
		CleanupConnectionsBefore = FVFXForgeMaterialGraphCleanup::ConnectionSignature(*Material, CleanupOriginalNodes);
		CleanupValuesBefore = FVFXForgeMaterialGraphCleanup::ValueSignature(*Material, CleanupOriginalNodes);
	}
	// Defence in depth: validation already refuses ambiguous target handles, but guard
	// the commit path directly so no operation binds to a silently-overwritten map entry
	// if this is ever reached without validation. Refuse before opening the transaction.
	const TSet<FString> DuplicateHandles = FVFXForgeMaterialInspection::CollectDuplicateHandles(*Material);
	if (DuplicateHandles.Num() > 0)
	{
		for (const FVFXForgeMaterialStagedOperation& Operation : Session.StagedOperations)
		{
			FString DeclarationRef;
			const bool bAmbiguousDeclaration = Operation.Properties.IsValid()
				&& Operation.Properties->TryGetStringField(TEXT("declaration_ref"), DeclarationRef)
				&& DuplicateHandles.Contains(DeclarationRef);
			if (DuplicateHandles.Contains(Operation.SourceRef) || DuplicateHandles.Contains(Operation.TargetRef) || bAmbiguousDeclaration)
			{
				OutResult = MakeCommitError(TEXT("AMBIGUOUS_TARGET_HANDLE"),
					TEXT("A staged operation targets a handle shared by multiple expressions. The asset was not modified. Make the node's GUID unique in the Unreal material editor before editing it, or target a node created by alias in this edit session."));
				return false;
			}
		}
	}

	FScopedTransaction Transaction(NSLOCTEXT("VFXForge", "CommitMaterialEdit", "Commit Forge Material Edit"));
	Material->Modify();
	Material->PreEditChange(nullptr);
	TMap<FString, UMaterialExpression*> Expressions;
	for (UMaterialExpression* Expression : Material->GetExpressionCollection().Expressions)
	{
		if (Expression && Expression->MaterialExpressionGuid.IsValid())
		{
			Expressions.Add(FString::Printf(TEXT("material-expression:%s"), *Expression->MaterialExpressionGuid.ToString()), Expression);
		}
	}
	TArray<UMaterialExpression*> NewExpressions;
	TMap<FExpressionInput*, FExpressionInput> InputSnapshots;
	TSharedRef<FJsonObject> AliasMap = MakeShared<FJsonObject>();
	FCommitUndo Undo;
	int32 EditedExistingCount = 0;
	if (!Session.bGraphCleanup)
	{
		const FIntPoint OldRoot(Material->EditorX, Material->EditorY);
		Undo.RootPositionRestore = [Material, OldRoot]() { Material->EditorX = OldRoot.X; Material->EditorY = OldRoot.Y; };
		TArray<FString> ConnectedOutputsForRoot;
		GatherConnectedMaterialOutputs(*Material, ConnectedOutputsForRoot);
		if (!ConnectedOutputsForRoot.IsEmpty())
		{
			int32 MaxRight = Material->EditorX;
			for (UMaterialExpression* Expr : Material->GetExpressionCollection().Expressions)
				if (Expr) MaxRight = FMath::Max(MaxRight, Expr->MaterialExpressionEditorX + FVFXForgeMaterialLayout::EstimateNodeSize(*Expr, true).X);
			for (UMaterialExpressionComment* Comment : Material->GetExpressionCollection().EditorComments)
				if (Comment) MaxRight = FMath::Max(MaxRight, Comment->MaterialExpressionEditorX + Comment->SizeX);
			Material->EditorX = FMath::Max(Material->EditorX, MaxRight + 240);
		}
	}

	// Phase 1: edits to nodes that already exist. They run before any addition or connection, so a
	// staged connect onto a pin always wins over a disconnect of that pin, and a node can be moved or
	// re-valued while new nodes are wired to it.
	auto FailExisting = [&](const FString& Message)
	{
		Rollback(*Material, InputSnapshots, NewExpressions, Undo);
		Transaction.Cancel();
		Package->SetDirtyFlag(bInitiallyDirty);
		OutResult = MakeCommitError(TEXT("COMMIT_APPLY_FAILED"), Message);
		return false;
	};
	if (Session.bGraphCleanup)
	{
		FString LabelError;
		if (!FVFXForgeMaterialGraphCleanup::ApplyPresentationLabels(*Material, Session.CleanupPresentationLabels, Undo.PresentationLabelRestores, LabelError))
			return FailExisting(LabelError);
	}
	for (const FVFXForgeMaterialStagedOperation& Operation : Session.StagedOperations)
	{
		switch (Operation.Type)
		{
		case EVFXForgeMaterialStagedOperationType::DeleteExpression:
		{
			if (UMaterialExpression* Target = ResolveExpression(Operation.TargetRef, Expressions))
			{
				UnlinkConsumers(*Material, Target, InputSnapshots);
				Target->Modify();
				Material->GetExpressionCollection().RemoveExpression(Target);
				Undo.RemovedExpressions.Add(Target);
				Expressions.Remove(Operation.TargetRef);
			}
			else if (UMaterialExpressionComment* Comment = FindCommentByRef(*Material, Operation.TargetRef))
			{
				Comment->Modify();
				Material->GetExpressionCollection().RemoveComment(Comment);
				Undo.RemovedComments.Add(Comment);
			}
			else
			{
				return FailExisting(TEXT("A validated delete target could not be resolved during commit."));
			}
			++EditedExistingCount;
			break;
		}
		case EVFXForgeMaterialStagedOperationType::DisconnectInput:
		{
			FExpressionInput* Input = nullptr;
			if (!Operation.MaterialInput.IsEmpty())
			{
				EMaterialProperty Property = MP_MAX;
				Input = FVFXForgeMaterialOperationModel::ResolveMaterialProperty(Operation.MaterialInput, Property)
					? Material->GetExpressionInputForProperty(Property) : nullptr;
			}
			else if (UMaterialExpression* Target = ResolveExpression(Operation.TargetRef, Expressions))
			{
				Target->Modify();
				Input = FindInput(*Target, Operation.TargetInputName);
			}
			if (!Input)
			{
				return FailExisting(TEXT("A validated disconnect target could not be resolved during commit."));
			}
			SnapshotInput(*Input, InputSnapshots);
			Input->Expression = nullptr;
			Input->OutputIndex = 0;
			++EditedExistingCount;
			break;
		}
		case EVFXForgeMaterialStagedOperationType::SetExpressionProperties:
		{
			UMaterialExpression* Target = ResolveExpression(Operation.TargetRef, Expressions);
			const FString SemanticType = Target ? FVFXForgeMaterialOperationModel::ResolveSemanticTypeForClass(Target->GetClass()) : FString();
			if (!Target || SemanticType.IsEmpty())
			{
				return FailExisting(TEXT("A validated property edit target could not be resolved during commit."));
			}
			Target->Modify();
			SnapshotEditableProperties(*Target, Undo);
			FString ApplyError;
			if (!ApplyProperties(*Target, SemanticType, Operation.Properties, ApplyError))
			{
				return FailExisting(ApplyError);
			}
			++EditedExistingCount;
			break;
		}
		case EVFXForgeMaterialStagedOperationType::MoveExpression:
		{
			// Staged aliases are positioned when they are created below; only existing nodes move here.
			if (Operation.TargetRef.StartsWith(TEXT("alias:")))
			{
				break;
			}
			if (UMaterialExpression* Target = ResolveExpression(Operation.TargetRef, Expressions))
			{
				Target->Modify();
				Undo.Positions.FindOrAdd(Target, FIntPoint(Target->MaterialExpressionEditorX, Target->MaterialExpressionEditorY));
				Target->MaterialExpressionEditorX = Operation.EditorX;
				Target->MaterialExpressionEditorY = Operation.EditorY;
				if (Operation.CollapsePreview >= 0)
				{
					Undo.Collapsed.FindOrAdd(Target, Target->bCollapsed != 0);
					Target->bCollapsed = Operation.CollapsePreview == 1 ? 1u : 0u;
				}
			}
			else if (UMaterialExpressionComment* Comment = FindCommentByRef(*Material, Operation.TargetRef))
			{
				Comment->Modify();
				Undo.Positions.FindOrAdd(Comment, FIntPoint(Comment->MaterialExpressionEditorX, Comment->MaterialExpressionEditorY));
				Undo.CommentSizes.FindOrAdd(Comment, FIntPoint(Comment->SizeX, Comment->SizeY));
				Comment->MaterialExpressionEditorX = Operation.EditorX;
				Comment->MaterialExpressionEditorY = Operation.EditorY;
				if (Operation.SizeX > 0) Comment->SizeX = Operation.SizeX;
				if (Operation.SizeY > 0) Comment->SizeY = Operation.SizeY;
			}
			else
			{
				return FailExisting(TEXT("A validated move target could not be resolved during commit."));
			}
			++EditedExistingCount;
			break;
		}
		default:
			break;
		}
	}

	for (const FVFXForgeMaterialStagedOperation& Operation : Session.StagedOperations)
	{
		if (Operation.Type != EVFXForgeMaterialStagedOperationType::AddExpression) continue;
		UMaterialExpression* Expression = CreateExpression(*Material, Operation.ExpressionType);
		if (!Expression)
		{
			Rollback(*Material, InputSnapshots, NewExpressions, Undo);
			Transaction.Cancel();
			OutResult = MakeCommitError(TEXT("COMMIT_APPLY_FAILED"), TEXT("The allowlisted expression could not be created."));
			return false;
		}
		Expression->Modify();
		Expression->Material = Material;
		Expression->MaterialExpressionEditorX = Operation.EditorX;
		Expression->MaterialExpressionEditorY = Operation.EditorY;
		for (const FVFXForgeMaterialStagedOperation& Move : Session.StagedOperations)
		{
			if (Move.Type == EVFXForgeMaterialStagedOperationType::MoveExpression && Move.TargetRef == TEXT("alias:") + Operation.NodeAlias)
			{
				Expression->MaterialExpressionEditorX = Move.EditorX;
				Expression->MaterialExpressionEditorY = Move.EditorY;
			}
		}
		FString ApplyError;
		if (!ApplyProperties(*Expression, Operation.ExpressionType, Operation.Properties, ApplyError))
		{
			// The node exists but is unusable, so discard it explicitly before rolling back: it was not
			// added to the expression collection yet, which means Rollback() would not reach it.
			Expression->MarkAsGarbage();
			Rollback(*Material, InputSnapshots, NewExpressions, Undo);
			Transaction.Cancel();
			OutResult = MakeCommitError(TEXT("COMMIT_APPLY_FAILED"), ApplyError);
			return false;
		}
		Expression->UpdateMaterialExpressionGuid(true, true);
		Material->GetExpressionCollection().AddExpression(Expression);
		NewExpressions.Add(Expression);
		const FString AliasRef = TEXT("alias:") + Operation.NodeAlias;
		Expressions.Add(AliasRef, Expression);
		AliasMap->SetStringField(AliasRef, FString::Printf(TEXT("material-expression:%s"), *Expression->MaterialExpressionGuid.ToString()));
	}

	for (const FVFXForgeMaterialStagedOperation& Operation : Session.StagedOperations)
	{
		if (Operation.Type != EVFXForgeMaterialStagedOperationType::AddComment)
		{
			continue;
		}
		UMaterialExpressionComment* Comment = NewObject<UMaterialExpressionComment>(Material, NAME_None, RF_Transactional);
		Comment->Material = Material;
		Comment->MaterialExpressionEditorX = Operation.EditorX;
		Comment->MaterialExpressionEditorY = Operation.EditorY;
		for (const FVFXForgeMaterialStagedOperation& Move : Session.StagedOperations)
		{
			if (Move.Type == EVFXForgeMaterialStagedOperationType::MoveExpression && Move.TargetRef == TEXT("alias:") + Operation.NodeAlias)
			{
				Comment->MaterialExpressionEditorX = Move.EditorX;
				Comment->MaterialExpressionEditorY = Move.EditorY;
			}
		}
		Comment->SizeX = Operation.SizeX;
		Comment->SizeY = Operation.SizeY;
		Operation.Properties->TryGetStringField(TEXT("text"), Comment->Text);
		double FontSize = 0.0;
		if (Operation.Properties->TryGetNumberField(TEXT("font_size"), FontSize)) Comment->FontSize = FMath::Clamp(static_cast<int32>(FontSize), 1, 1000);
		const TSharedPtr<FJsonObject>* Color = nullptr;
		if (Operation.Properties->TryGetObjectField(TEXT("color"), Color) && Color && Color->IsValid())
		{
			double R = 1.0, G = 1.0, B = 1.0, A = 1.0;
			(*Color)->TryGetNumberField(TEXT("r"), R); (*Color)->TryGetNumberField(TEXT("g"), G);
			(*Color)->TryGetNumberField(TEXT("b"), B); (*Color)->TryGetNumberField(TEXT("a"), A);
			Comment->CommentColor = FLinearColor(static_cast<float>(R), static_cast<float>(G), static_cast<float>(B), static_cast<float>(A));
		}
		Comment->UpdateMaterialExpressionGuid(true, true);
		Material->GetExpressionCollection().AddComment(Comment);
		Undo.NewComments.Add(Comment);
		AliasMap->SetStringField(TEXT("alias:") + Operation.NodeAlias, FString::Printf(TEXT("material-expression:%s"), *Comment->MaterialExpressionGuid.ToString()));
	}

	// Bind Named Reroute usages now that every staged declaration exists.
	for (const FVFXForgeMaterialStagedOperation& Operation : Session.StagedOperations)
	{
		if (Operation.Type != EVFXForgeMaterialStagedOperationType::AddExpression
			|| Operation.ExpressionType != FVFXForgeMaterialOperationModel::NamedRerouteUsageType)
		{
			continue;
		}
		UMaterialExpressionNamedRerouteUsage* Usage =
			Cast<UMaterialExpressionNamedRerouteUsage>(ResolveExpression(TEXT("alias:") + Operation.NodeAlias, Expressions));
		FString DeclarationRef;
		FString DeclarationName;
		UMaterialExpressionNamedRerouteDeclaration* Declaration = nullptr;
		if (Operation.Properties->TryGetStringField(TEXT("declaration_ref"), DeclarationRef))
		{
			Declaration = Cast<UMaterialExpressionNamedRerouteDeclaration>(ResolveExpression(DeclarationRef, Expressions));
		}
		else if (Operation.Properties->TryGetStringField(TEXT("declaration_name"), DeclarationName))
		{
			Declaration = FindDeclarationByName(*Material, FName(*DeclarationName));
		}
		if (!Usage || !Declaration)
		{
			Rollback(*Material, InputSnapshots, NewExpressions, Undo);
			Transaction.Cancel();
			OutResult = MakeCommitError(TEXT("COMMIT_APPLY_FAILED"), TEXT("A validated Named Reroute usage could not be bound to its declaration during commit."));
			return false;
		}
		Usage->Declaration = Declaration;
		Usage->DeclarationGuid = Declaration->VariableGuid;
	}

	int32 ConnectionCount = 0;
	for (const FVFXForgeMaterialStagedOperation& Operation : Session.StagedOperations)
	{
		if (Operation.Type == EVFXForgeMaterialStagedOperationType::ConnectExpressions)
		{
			UMaterialExpression* Source = ResolveExpression(Operation.SourceRef, Expressions);
			UMaterialExpression* Target = ResolveExpression(Operation.TargetRef, Expressions);
			FExpressionInput* TargetInput = Target ? FindInput(*Target, Operation.TargetInputName) : nullptr;
			if (!Source || !TargetInput)
			{
				Rollback(*Material, InputSnapshots, NewExpressions, Undo);
				Transaction.Cancel();
				OutResult = MakeCommitError(TEXT("COMMIT_APPLY_FAILED"), FString::Printf(
					TEXT("A validated expression connection could not be resolved during commit: %s -> %s.%s (%s)."),
					*Operation.SourceRef, *Operation.TargetRef, *Operation.TargetInputName,
					!Source ? TEXT("source not found") : !Target ? TEXT("target not found") : TEXT("pin not found")));
				return false;
			}
			Target->Modify();
			SnapshotInput(*TargetInput, InputSnapshots);
			TargetInput->Connect(Operation.OutputIndex, Source);
			++ConnectionCount;
		}
		else if (Operation.Type == EVFXForgeMaterialStagedOperationType::ConnectMaterialOutput)
		{
			UMaterialExpression* Source = ResolveExpression(Operation.SourceRef, Expressions);
			EMaterialProperty Property = MP_MAX;
			FExpressionInput* MaterialInput =
				FVFXForgeMaterialOperationModel::ResolveMaterialProperty(Operation.MaterialInput, Property)
					? Material->GetExpressionInputForProperty(Property)
					: nullptr;
			if (!Source || !MaterialInput)
			{
				Rollback(*Material, InputSnapshots, NewExpressions, Undo);
				Transaction.Cancel();
				OutResult = MakeCommitError(TEXT("COMMIT_APPLY_FAILED"), TEXT("A validated Material output connection could not be resolved during commit."));
				return false;
			}
			SnapshotInput(*MaterialInput, InputSnapshots);
			MaterialInput->Connect(Operation.OutputIndex, Source);
			// Cleanup is presentation-only: an existing inline constant must remain authoritative.
			if (!Session.bGraphCleanup) ClearOutputConstant(*Material, Property, Undo);
			++ConnectionCount;
		}
	}

	// Material-level settings go last so the coverage-pin move sees every staged connection.
	TSharedPtr<FJsonObject> MaterialSettingsReport;
	for (const FVFXForgeMaterialStagedOperation& Operation : Session.StagedOperations)
	{
		if (Operation.Type == EVFXForgeMaterialStagedOperationType::SetMaterialProperties && Operation.Properties.IsValid())
		{
			MaterialSettingsReport = ApplyMaterialSettings(*Material, Operation.Properties, InputSnapshots, Undo);
			++EditedExistingCount;
		}
	}

	// Mandatory layout gate on ALL UMaterial graph commits (new authored content + edits)
	bool bHasNonLayoutOperation = false;
	for (const FVFXForgeMaterialStagedOperation& Operation : Session.StagedOperations)
	{
		if (Operation.Type != EVFXForgeMaterialStagedOperationType::MoveExpression
			&& Operation.Type != EVFXForgeMaterialStagedOperationType::AddComment)
		{
			bHasNonLayoutOperation = true;
			break;
		}
	}

	const TSharedRef<FJsonObject> BeforeAudit = FVFXForgeMaterialLayout::AuditMaterial(*Material, nullptr);
	const int32 OverlappingNodePairsBefore = static_cast<int32>(BeforeAudit->GetNumberField(TEXT("overlapping_node_pairs")));
	const int32 OverlappingCommentPairsBefore = static_cast<int32>(BeforeAudit->GetNumberField(TEXT("overlapping_comment_pairs")));
	const bool bHasOverlapConflict = (OverlappingNodePairsBefore > 0 || OverlappingCommentPairsBefore > 0);
	const bool bShouldArrange = !Session.bGraphCleanup && (bHasNonLayoutOperation || bHasOverlapConflict);
	TSharedPtr<FJsonObject> CleanupAudit;
	if (Session.bGraphCleanup)
	{
		const FIntPoint OldRoot(Material->EditorX, Material->EditorY);
		Undo.RootPositionRestore = [Material, OldRoot]() { Material->EditorX = OldRoot.X; Material->EditorY = OldRoot.Y; };
		Material->EditorX = Session.CleanupRootPosition.X; Material->EditorY = Session.CleanupRootPosition.Y;
		CleanupAudit = FVFXForgeMaterialGraphCleanup::Audit(*Material);
		const bool bConnectionsPreserved = CleanupConnectionsBefore == FVFXForgeMaterialGraphCleanup::ConnectionSignature(*Material, CleanupOriginalNodes);
		const bool bValuesPreserved = CleanupValuesBefore == FVFXForgeMaterialGraphCleanup::ValueSignature(*Material, CleanupOriginalNodes);
		if (!bConnectionsPreserved || !bValuesPreserved || !CleanupAudit->GetBoolField(TEXT("organization_checks_passed")))
		{
			Rollback(*Material, InputSnapshots, NewExpressions, Undo); Transaction.Cancel(); Package->SetDirtyFlag(bInitiallyDirty);
			OutResult = MakeCommitError(TEXT("CLEANUP_GATE_FAILED"), TEXT("Cleanup did not preserve original shader values/connections or failed organization checks; the whole edit was rolled back."));
			OutResult->SetBoolField(TEXT("original_connections_preserved"), bConnectionsPreserved);
			OutResult->SetBoolField(TEXT("original_values_preserved"), bValuesPreserved);
			OutResult->SetObjectField(TEXT("cleanup_audit"), CleanupAudit); return false;
		}
	}

	FString PolicyString = TEXT("preserve_explicit_layout");
	if (bHasNonLayoutOperation)
	{
		PolicyString = TEXT("mandatory_arrange_on_graph_edit");
	}
	else if (bHasOverlapConflict)
	{
		PolicyString = TEXT("mandatory_arrange_on_overlap_conflict");
	}

	bool bLayoutApplied = false;
	TSharedRef<FJsonObject> AfterAudit = BeforeAudit;

	if (bShouldArrange)
	{
		FVFXForgeLayoutOptions Options;
		Options.bCollapsePreviews = true;

		TArray<FVFXForgeLayoutMove> LayoutMoves;
		TSharedPtr<FJsonObject> LayoutReport;
		FVFXForgeMaterialLayout::ComputeArrangement(*Material, Options, LayoutMoves, LayoutReport);
		if (LayoutReport->GetNumberField(TEXT("cycle_blocked_nodes")) > 0)
		{
			Rollback(*Material, InputSnapshots, NewExpressions, Undo);
			Transaction.Cancel();
			Package->SetDirtyFlag(bInitiallyDirty);
			OutResult = MakeCommitError(TEXT("LAYOUT_CYCLE_UNSUPPORTED"), TEXT("Visible expression cycle prevents safe topological layout; no arrangement was applied."));
			OutResult->SetObjectField(TEXT("layout_arrangement"), LayoutReport);
			return false;
		}

		// Build map of all expressions and comments by GUID handle
		TMap<FString, UMaterialExpression*> ExpressionByGuidHandle;
		for (UMaterialExpression* Expr : Material->GetExpressionCollection().Expressions)
		{
			if (Expr && Expr->MaterialExpressionGuid.IsValid())
			{
				ExpressionByGuidHandle.Add(FString::Printf(TEXT("material-expression:%s"), *Expr->MaterialExpressionGuid.ToString()), Expr);
			}
		}
		TMap<FString, UMaterialExpressionComment*> CommentByGuidHandle;
		for (UMaterialExpressionComment* Comment : Material->GetExpressionCollection().EditorComments)
		{
			if (Comment && Comment->MaterialExpressionGuid.IsValid())
			{
				CommentByGuidHandle.Add(FString::Printf(TEXT("material-expression:%s"), *Comment->MaterialExpressionGuid.ToString()), Comment);
			}
		}

		// Validate ALL handles uniquely addressable; no skippednode falsePASS
		const TSet<FString> AmbiguousHandles = FVFXForgeMaterialInspection::CollectDuplicateHandles(*Material);
		bool bAllHandlesAddressable = true;
		FString AmbiguityDetail;
		for (const FVFXForgeLayoutMove& Move : LayoutMoves)
		{
			if (!Move.Handle.StartsWith(TEXT("material-expression:")) || AmbiguousHandles.Contains(Move.Handle))
			{
				bAllHandlesAddressable = false;
				AmbiguityDetail = Move.Handle;
				break;
			}
			if (!ExpressionByGuidHandle.Contains(Move.Handle) && !CommentByGuidHandle.Contains(Move.Handle))
			{
				bAllHandlesAddressable = false;
				AmbiguityDetail = Move.Handle;
				break;
			}
		}

		if (!bAllHandlesAddressable)
		{
			Rollback(*Material, InputSnapshots, NewExpressions, Undo);
			Transaction.Cancel();
			Package->SetDirtyFlag(bInitiallyDirty);

			OutResult = MakeCommitError(TEXT("LAYOUT_AMBIGUOUS_HANDLE"),
				FString::Printf(TEXT("The mandatory material layout gate encountered an unaddressable or ambiguous handle '%s'. Every node and comment must have a unique GUID before arrangement."), *AmbiguityDetail));

			TSharedRef<FJsonObject> FailedGateObj = MakeShared<FJsonObject>();
			FailedGateObj->SetStringField(TEXT("policy"), PolicyString);
			FailedGateObj->SetBoolField(TEXT("applied"), false);
			FailedGateObj->SetObjectField(TEXT("before_audit"), BeforeAudit);
			FailedGateObj->SetStringField(TEXT("estimated_measurement"), TEXT("node sizes are estimated from pins, titles and preview state; wires are straight-line approximations; readability audit is not a pixel-proof guarantee"));
			FailedGateObj->SetStringField(TEXT("root_output_placement"), TEXT("unsupported; root Material output placement is not managed by layout gate"));
			FailedGateObj->SetBoolField(TEXT("manual_review_required"), true);
			OutResult->SetObjectField(TEXT("layout_gate"), FailedGateObj);
			return false;
		}

		// Snapshot every moved existing node pos/collapsed and comment pos/size using FindOrAdd so original staged undo survives; newlyaddednode rollback already owns deletion.
		for (const FVFXForgeLayoutMove& Move : LayoutMoves)
		{
			if (UMaterialExpression** FoundExpr = ExpressionByGuidHandle.Find(Move.Handle))
			{
				UMaterialExpression* Expr = *FoundExpr;
				if (!NewExpressions.Contains(Expr))
				{
					Expr->Modify();
					Undo.Positions.FindOrAdd(Expr, FIntPoint(Expr->MaterialExpressionEditorX, Expr->MaterialExpressionEditorY));
					if (Move.CollapsePreview >= 0)
					{
						Undo.Collapsed.FindOrAdd(Expr, Expr->bCollapsed != 0);
					}
				}
				Expr->MaterialExpressionEditorX = Move.Position.X;
				Expr->MaterialExpressionEditorY = Move.Position.Y;
				if (Move.CollapsePreview >= 0)
				{
					Expr->bCollapsed = Move.CollapsePreview == 1 ? 1u : 0u;
				}
			}
			else if (UMaterialExpressionComment** FoundComment = CommentByGuidHandle.Find(Move.Handle))
			{
				UMaterialExpressionComment* Comment = *FoundComment;
				if (!Undo.NewComments.Contains(Comment))
				{
					Comment->Modify();
					Undo.Positions.FindOrAdd(Comment, FIntPoint(Comment->MaterialExpressionEditorX, Comment->MaterialExpressionEditorY));
					Undo.CommentSizes.FindOrAdd(Comment, FIntPoint(Comment->SizeX, Comment->SizeY));
				}
				Comment->MaterialExpressionEditorX = Move.Position.X;
				Comment->MaterialExpressionEditorY = Move.Position.Y;
				if (Move.Size.X > 0) Comment->SizeX = Move.Size.X;
				if (Move.Size.Y > 0) Comment->SizeY = Move.Size.Y;
			}
		}

		bLayoutApplied = true;
		AfterAudit = FVFXForgeMaterialLayout::AuditMaterial(*Material, nullptr);

		// Failclosed on unresolved estimated overlap pairs/commentoverlap after arrangement, rollback entire commit, preserve pre-commit package dirty flag on NEW layout failure path.
		const int32 OverlappingNodePairsAfter = static_cast<int32>(AfterAudit->GetNumberField(TEXT("overlapping_node_pairs")));
		const int32 OverlappingCommentPairsAfter = static_cast<int32>(AfterAudit->GetNumberField(TEXT("overlapping_comment_pairs")));
		if (OverlappingNodePairsAfter > 0 || OverlappingCommentPairsAfter > 0)
		{
			Rollback(*Material, InputSnapshots, NewExpressions, Undo);
			Transaction.Cancel();
			Package->SetDirtyFlag(bInitiallyDirty);

			OutResult = MakeCommitError(TEXT("LAYOUT_GATE_FAILED"), TEXT("Unresolved estimated node overlaps or comment overlaps remain after layout arrangement."));

			TSharedRef<FJsonObject> FailedGateObj = MakeShared<FJsonObject>();
			FailedGateObj->SetStringField(TEXT("policy"), PolicyString);
			FailedGateObj->SetBoolField(TEXT("applied"), true);
			FailedGateObj->SetObjectField(TEXT("before_audit"), BeforeAudit);
			FailedGateObj->SetObjectField(TEXT("after_audit"), AfterAudit);
			FailedGateObj->SetStringField(TEXT("estimated_measurement"), TEXT("node sizes are estimated from pins, titles and preview state; wires are straight-line approximations; readability audit is not a pixel-proof guarantee"));
			FailedGateObj->SetStringField(TEXT("root_output_placement"), TEXT("unsupported; root Material output placement is not managed by layout gate"));
			FailedGateObj->SetBoolField(TEXT("manual_review_required"), true);
			OutResult->SetObjectField(TEXT("layout_gate"), FailedGateObj);
			return false;
		}
	}

	const int32 Crossings = static_cast<int32>(AfterAudit->GetNumberField(TEXT("wire_crossings")));
	const int32 Backward = static_cast<int32>(AfterAudit->GetNumberField(TEXT("backward_wires")));
	const int32 Outside = static_cast<int32>(AfterAudit->GetNumberField(TEXT("nodes_outside_comments")));
	const int32 EdgeCross = static_cast<int32>(AfterAudit->GetNumberField(TEXT("nodes_crossing_comment_edges")));
	const int32 OverlapsAfter = static_cast<int32>(AfterAudit->GetNumberField(TEXT("overlapping_node_pairs")));
	const int32 CommentOverlapsAfter = static_cast<int32>(AfterAudit->GetNumberField(TEXT("overlapping_comment_pairs")));
	const bool bWireMeasurementComplete = AfterAudit->GetBoolField(TEXT("wire_measurement_complete"));
	if (!Session.bGraphCleanup && (Backward > 0 || OverlapsAfter > 0 || CommentOverlapsAfter > 0 || !bWireMeasurementComplete))
	{
		Rollback(*Material, InputSnapshots, NewExpressions, Undo);
		Transaction.Cancel();
		Package->SetDirtyFlag(bInitiallyDirty);
		OutResult = MakeCommitError(TEXT("LAYOUT_GATE_FAILED"), TEXT("Commit blocked: backward_wires or overlaps remain. Arrange nodes Left-to-Right (negative X toward Root) or run Material.stage_clean_material_graph."));
		TSharedRef<FJsonObject> FailedGateObj = MakeShared<FJsonObject>();
		FailedGateObj->SetStringField(TEXT("policy"), PolicyString);
		FailedGateObj->SetBoolField(TEXT("applied"), bLayoutApplied);
		FailedGateObj->SetObjectField(TEXT("before_audit"), BeforeAudit);
		FailedGateObj->SetObjectField(TEXT("after_audit"), AfterAudit);
		FailedGateObj->SetStringField(TEXT("root_output_placement"), TEXT("non-cleanup connected-output commits place Material root rightmost with a 240-unit reserve"));
		FailedGateObj->SetBoolField(TEXT("manual_review_required"), true);
		OutResult->SetObjectField(TEXT("layout_gate"), FailedGateObj);
		return false;
	}
	const bool bManualReviewRequired = !AfterAudit->GetBoolField(TEXT("layout_checks_passed")) || Crossings > 0 || Backward > 0 || Outside > 0 || EdgeCross > 0;

	TSharedRef<FJsonObject> LayoutGateReport = MakeShared<FJsonObject>();
	LayoutGateReport->SetStringField(TEXT("policy"), PolicyString);
	LayoutGateReport->SetBoolField(TEXT("applied"), bLayoutApplied);
	LayoutGateReport->SetObjectField(TEXT("before_audit"), BeforeAudit);
	LayoutGateReport->SetObjectField(TEXT("after_audit"), AfterAudit);
	LayoutGateReport->SetStringField(TEXT("estimated_measurement"), TEXT("node sizes are estimated from pins, titles and preview state (the exact Slate size exists only while a Material Editor draws the node); wires are straight-line approximations; readability audit is not a pixel-proof guarantee"));
	LayoutGateReport->SetStringField(TEXT("root_output_placement"), Session.bGraphCleanup ? TEXT("managed Material-output area; root dimensions are a conservative reserve, not Slate pixel measurement") : TEXT("non-cleanup connected-output commits place Material root at >= MaxRight + 240"));
	LayoutGateReport->SetBoolField(TEXT("manual_review_required"), bManualReviewRequired);
	LayoutGateReport->SetBoolField(TEXT("layout_checks_passed"), AfterAudit->GetBoolField(TEXT("layout_checks_passed")));
	LayoutGateReport->SetStringField(TEXT("layout_status"), AfterAudit->GetStringField(TEXT("layout_status")));
	LayoutGateReport->SetBoolField(TEXT("screenshot_required"), false);
	LayoutGateReport->SetStringField(TEXT("review_policy"), TEXT("Use after_audit numeric metrics for layout refinement; clean is legacy geometry only. Screenshots are not required. Successful commit is not layout quality acceptance."));
	if (Session.bGraphCleanup)
	{
		LayoutGateReport->SetStringField(TEXT("policy"), TEXT("horizontal_organization_v2"));
		LayoutGateReport->SetStringField(TEXT("flow_direction"), TEXT("left_to_right"));
		LayoutGateReport->SetNumberField(TEXT("presentation_labels_updated"), Session.CleanupPresentationLabels.Num());
		LayoutGateReport->SetBoolField(TEXT("applied"), true);
		LayoutGateReport->SetBoolField(TEXT("organization_checks_passed"), true);
		LayoutGateReport->SetBoolField(TEXT("original_connections_preserved"), true);
		LayoutGateReport->SetBoolField(TEXT("original_values_preserved"), true);
		LayoutGateReport->SetStringField(TEXT("root_output_placement"), TEXT("managed Material-output area; root dimensions are a conservative reserve, not Slate pixel measurement"));
		LayoutGateReport->SetObjectField(TEXT("cleanup_audit"), CleanupAudit);
		LayoutGateReport->SetStringField(TEXT("review_policy"), TEXT("Organization preset passed independent numeric/connection/value checks. Local crossings remain disclosed; not artistic or shader-performance certification. No screenshot required."));
	}
	else
	{
		LayoutGateReport->SetStringField(TEXT("recommended_cleanup_tool"), TEXT("Material.stage_clean_material_graph"));
		LayoutGateReport->SetBoolField(TEXT("organization_cleanup_required"), bHasNonLayoutOperation);
		LayoutGateReport->SetBoolField(TEXT("organization_checks_passed"), false);
	}

	Material->PostEditChange();
	Material->EnsureIsComplete();
	const bool bStillCompiling = Material->IsCompiling();
	const bool bHadCompileError = Material->IsCompilingOrHadCompileError(GMaxRHIShaderPlatform);
	TArray<FString> ConnectedMaterialOutputs;
	GatherConnectedMaterialOutputs(*Material, ConnectedMaterialOutputs);
	if (ConnectedMaterialOutputs.IsEmpty())
	{
		Rollback(*Material, InputSnapshots, NewExpressions, Undo);
		Transaction.Cancel();
		Package->SetDirtyFlag(bInitiallyDirty);
		OutResult = MakeCommitError(TEXT("COMMIT_OUTPUTS_EMPTY"), TEXT("The committed graph does not drive any supported Material output."));
		OutResult->SetObjectField(TEXT("layout_gate"), LayoutGateReport);
		return false;
	}
	if (bStillCompiling || bHadCompileError)
	{
		Rollback(*Material, InputSnapshots, NewExpressions, Undo);
		Transaction.Cancel();
		Package->SetDirtyFlag(bInitiallyDirty);
		OutResult = MakeCommitError(
			bStillCompiling ? TEXT("COMMIT_COMPILE_PENDING") : TEXT("COMMIT_COMPILE_ERRORS"),
			bStillCompiling
				? TEXT("Material compilation is still pending after the synchronous completion check.")
				: TEXT("Material compilation reported an error after the edit was applied."));
		OutResult->SetStringField(TEXT("compile_status"), bStillCompiling ? TEXT("pending") : TEXT("compile_errors"));
		TArray<TSharedPtr<FJsonValue>> CompileErrors;
		CompileErrors.Add(MakeShared<FJsonValueString>(bStillCompiling ? TEXT("Material compilation did not complete.") : TEXT("Material compilation reported an error.")));
		OutResult->SetArrayField(TEXT("compile_errors"), CompileErrors);
		OutResult->SetObjectField(TEXT("layout_gate"), LayoutGateReport);
		return false;
	}
	bool bSaved = false;
	if (bSaveAsset)
	{
		bSaved = UEditorLoadingAndSavingUtils::SavePackages({ Package }, false);
		if (!bSaved)
		{
			Rollback(*Material, InputSnapshots, NewExpressions, Undo);
			Transaction.Cancel();
			Package->SetDirtyFlag(bInitiallyDirty);
			OutResult = MakeCommitError(TEXT("COMMIT_SAVE_FAILED"), TEXT("Saving the Material package failed; the in-memory graph was rolled back."));
			OutResult->SetObjectField(TEXT("layout_gate"), LayoutGateReport);
			return false;
		}
	}

	for (UMaterialExpression* Removed : Undo.RemovedExpressions)
	{
		Removed->MarkAsGarbage();
	}
	for (UMaterialExpressionComment* Removed : Undo.RemovedComments)
	{
		Removed->MarkAsGarbage();
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("target_asset_path"), Material->GetPathName());
	OutResult->SetNumberField(TEXT("deleted_count"), Undo.RemovedExpressions.Num() + Undo.RemovedComments.Num());
	OutResult->SetNumberField(TEXT("existing_edit_count"), EditedExistingCount);
	OutResult->SetObjectField(TEXT("alias_to_node_handle"), AliasMap);
	OutResult->SetNumberField(TEXT("created_count"), NewExpressions.Num());
	OutResult->SetNumberField(TEXT("created_comment_count"), Undo.NewComments.Num());
	OutResult->SetNumberField(TEXT("connection_count"), ConnectionCount);
	OutResult->SetStringField(TEXT("compile_status"), TEXT("compiled"));
	OutResult->SetBoolField(TEXT("output_connected"), !ConnectedMaterialOutputs.IsEmpty());
	TArray<TSharedPtr<FJsonValue>> ConnectedOutputs;
	for (const FString& OutputName : ConnectedMaterialOutputs)
	{
		ConnectedOutputs.Add(MakeShared<FJsonValueString>(OutputName));
	}
	OutResult->SetArrayField(TEXT("connected_material_outputs"), ConnectedOutputs);
	if (MaterialSettingsReport.IsValid())
	{
		OutResult->SetObjectField(TEXT("material_settings"), MaterialSettingsReport);
	}
	OutResult->SetObjectField(TEXT("layout_gate"), LayoutGateReport);
	OutResult->SetBoolField(TEXT("saved"), bSaved);
	OutResult->SetBoolField(TEXT("package_dirty"), Package->IsDirty());
	return true;
}
