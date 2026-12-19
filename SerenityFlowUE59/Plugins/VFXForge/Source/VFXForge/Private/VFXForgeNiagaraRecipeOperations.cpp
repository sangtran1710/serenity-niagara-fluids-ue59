#include "VFXForgeNiagaraRecipeOperations.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Dom/JsonValue.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "Engine/StaticMesh.h"
#include "FileHelpers.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAbs.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionArctangent2.h"
#include "Materials/MaterialExpressionClamp.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionCosine.h"
#include "Materials/MaterialExpressionDivide.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionFrac.h"
#include "Materials/MaterialExpressionLength.h"
#include "Materials/MaterialExpressionMax.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionOneMinus.h"
#include "Materials/MaterialExpressionPower.h"
#include "Materials/MaterialExpressionSaturate.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSine.h"
#include "Materials/MaterialExpressionSmoothStep.h"
#include "Materials/MaterialExpressionSubtract.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTime.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/PackageName.h"
#include "UObject/UObjectGlobals.h"

// Niagara authoring APIs, all verified against UE 5.7.4 headers:
//   Engine/Plugins/FX/Niagara/Source/Niagara/Classes/NiagaraSystem.h        (GetEmitterHandles, RequestCompile)
//   Engine/Plugins/FX/Niagara/Source/Niagara/Classes/NiagaraEmitterHandle.h (GetId, GetName, SetName)
//   Engine/Plugins/FX/Niagara/Source/NiagaraEditor/Public/NiagaraEditorUtilities.h (AddEmitterToSystem)
//   Engine/Plugins/FX/Niagara/Source/Niagara/Classes/NiagaraEmitter.h      (AddRenderer, GetLatestEmitterData)
//   Engine/Plugins/FX/Niagara/Source/NiagaraEditor/Public/NiagaraSystemFactoryNew.h  (InitializeSystem)
//   Engine/Plugins/FX/Niagara/Source/NiagaraEditor/Public/NiagaraEmitterFactoryNew.h (InitializeEmitter)
//   Engine/Plugins/FX/Niagara/Source/NiagaraEditor/Public/ViewModels/Stack/NiagaraStackGraphUtilities.h (AddScriptModuleToStack)
#include "NiagaraEditorUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraGraph.h"
#include "NiagaraMeshRendererProperties.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraScript.h"
#include "NiagaraScriptSource.h"
#include "NiagaraEditorSettings.h"
#include "NiagaraSpriteRendererProperties.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraStackFunctionInputBinder.h"
#include "NiagaraOverviewNode.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemEditorData.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraTypes.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"

namespace
{
/** Create-only writes are confined to this prefix. */
constexpr TCHAR AllowedPrefix[] = TEXT("/Game/VFXForge/Generated/MagicCircle");

/** The flat plane used for both ground layers. */
constexpr TCHAR GroundPlaneMeshPath[] = TEXT("/Engine/BasicShapes/Plane.Plane");

/** Engine-shipped module scripts. Paths confirmed present in the installed 5.7.4 build. */
constexpr TCHAR ModuleEmitterState[] = TEXT("/Niagara/Modules/Emitter/EmitterState.EmitterState");
constexpr TCHAR ModuleSpawnBurst[] = TEXT("/Niagara/Modules/Emitter/SpawnBurst_Instantaneous.SpawnBurst_Instantaneous");
constexpr TCHAR ModuleSpawnRate[] = TEXT("/Niagara/Modules/Emitter/SpawnRate.SpawnRate");
constexpr TCHAR ModuleInitializeParticle[] = TEXT("/Niagara/Modules/Spawn/Initialization/InitializeParticle.InitializeParticle");
constexpr TCHAR ModuleAddVelocity[] = TEXT("/Niagara/Modules/Spawn/Velocity/AddVelocity.AddVelocity");
constexpr TCHAR ModuleTorusLocation[] = TEXT("/Niagara/Modules/Spawn/Location/TorusLocation.TorusLocation");
constexpr TCHAR ModuleSolveForces[] = TEXT("/Niagara/Modules/Solvers/SolveForcesAndVelocity.SolveForcesAndVelocity");
constexpr TCHAR ModuleParticleState[] = TEXT("/Niagara/Modules/Update/Lifetime/ParticleState.ParticleState");
constexpr TCHAR ModuleScaleColor[] = TEXT("/Niagara/Modules/Update/Color/ScaleColor.ScaleColor");
constexpr TCHAR ModuleScaleMeshSize[] = TEXT("/Niagara/Modules/Update/Size/ScaleMeshSize.ScaleMeshSize");
constexpr TCHAR ModuleGravityForce[] = TEXT("/Niagara/Modules/Update/Forces/GravityForce.GravityForce");

TSharedRef<FJsonObject> RecipeError(const FString& Code, const FString& Message)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetBoolField(TEXT("success"), false);
	Result->SetStringField(TEXT("error_code"), Code);
	Result->SetStringField(TEXT("error_message"), Message);
	return Result;
}

bool HasOnlyFields(
	const TSharedPtr<FJsonObject>& Object,
	const TSet<FString>& Allowed,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!Object.IsValid())
	{
		OutResult = RecipeError(TEXT("INVALID_ARGUMENT"), TEXT("arguments must be an object."));
		return false;
	}
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Object->Values)
	{
		if (!Allowed.Contains(Pair.Key))
		{
			OutResult = RecipeError(
				TEXT("INVALID_ARGUMENT"),
				FString::Printf(TEXT("Unknown argument field: %s."), *Pair.Key));
			return false;
		}
	}
	return true;
}

/**
 * Reads a strictly-typed optional boolean flag.
 *
 * FJsonObject::TryGetBoolField cannot be used for this: TryGetBool is overridden on both
 * TJsonValueString (JsonValue.h:493, returns FString::ToBool()) and FJsonValueNumber
 * (JsonValue.h:206), so "true", "1" or 1 all silently coerce to true. For a flag whose whole
 * purpose is that an overwrite cannot be requested by accident, the JSON type itself must be a
 * boolean, so the value's EJson type (JsonValue.h:134) is checked directly.
 *
 * Absent field -> leaves OutValue untouched and succeeds. Present but not a JSON boolean -> fails.
 */
bool TryGetStrictBoolField(
	const TSharedPtr<FJsonObject>& Object,
	const FString& FieldName,
	bool& OutValue,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!Object.IsValid())
	{
		OutResult = RecipeError(TEXT("INVALID_ARGUMENT"), TEXT("arguments must be an object."));
		return false;
	}
	const TSharedPtr<FJsonValue>* Field = Object->Values.Find(*FieldName);
	if (!Field)
	{
		return true;
	}
	if (!Field->IsValid() || (*Field)->Type != EJson::Boolean)
	{
		OutResult = RecipeError(
			TEXT("INVALID_ARGUMENT"),
			FString::Printf(
				TEXT("%s must be a JSON boolean (true or false), not a string or number."),
				*FieldName));
		return false;
	}
	return (*Field)->TryGetBool(OutValue);
}

/** True when Path is the allowed prefix itself or a folder beneath it. */
bool IsWithinAllowedPrefix(const FString& Path)
{
	const FString Prefix(AllowedPrefix);
	if (Path.Equals(Prefix, ESearchCase::CaseSensitive))
	{
		return true;
	}
	return Path.StartsWith(Prefix + TEXT("/"), ESearchCase::CaseSensitive);
}

/** Rejects names that would escape the destination folder or produce an invalid object. */
bool IsSafeAssetName(const FString& Name)
{
	return !Name.IsEmpty()
		&& !Name.Contains(TEXT("/"))
		&& !Name.Contains(TEXT("."))
		&& !Name.Contains(TEXT(".."))
		&& FName::IsValidXName(Name, FString(INVALID_OBJECTNAME_CHARACTERS));
}

/** True when anything already occupies this package, on disk or in memory. */
bool DestinationIsOccupied(const FString& PackageName, const FString& AssetName)
{
	if (FPackageName::DoesPackageExist(PackageName))
	{
		return true;
	}
	UPackage* ExistingPackage = FindPackage(nullptr, *PackageName);
	return ExistingPackage != nullptr && FindObject<UObject>(ExistingPackage, *AssetName) != nullptr;
}

/** Tracks created packages so a failure can be rolled back without touching existing assets. */
struct FCreatedAssetLedger
{
	TArray<UObject*> Assets;
	TArray<UPackage*> Packages;

	void Track(UObject* Asset)
	{
		if (!Asset)
		{
			return;
		}
		Assets.Add(Asset);
		Packages.AddUnique(Asset->GetOutermost());
	}

	/** Discards every asset this call created. Pre-existing assets are never referenced here. */
	void RollBack()
	{
		for (int32 Index = Assets.Num() - 1; Index >= 0; --Index)
		{
			UObject* Asset = Assets[Index];
			if (!Asset)
			{
				continue;
			}
			FAssetRegistryModule::AssetDeleted(Asset);
			Asset->ClearFlags(RF_Public | RF_Standalone);
			Asset->MarkAsGarbage();
		}
		Assets.Reset();
		Packages.Reset();
	}
};

UMaterialExpression* NewExpr(UMaterial& Material, UClass* Class, int32 X, int32 Y)
{
	return UMaterialEditingLibrary::CreateMaterialExpression(&Material, Class, X, Y);
}

/**
 * Shared radial helper: emits the centered radius for a 0..1 TexCoord, i.e. length(uv - 0.5).
 *
 * Returned so the ring band and the glyph pattern derive from one radial definition rather than
 * two copies that can drift apart.
 */
struct FRadialBasis
{
	UMaterialExpression* Radius = nullptr;
	UMaterialExpressionTextureCoordinate* UV = nullptr;
	UMaterialExpressionSubtract* Centered = nullptr;
};

bool BuildRadialBasis(UMaterial& Material, FRadialBasis& Out)
{
	UMaterialExpressionTextureCoordinate* UV =
		Cast<UMaterialExpressionTextureCoordinate>(NewExpr(Material, UMaterialExpressionTextureCoordinate::StaticClass(), -1600, 0));
	UMaterialExpressionConstant* Half =
		Cast<UMaterialExpressionConstant>(NewExpr(Material, UMaterialExpressionConstant::StaticClass(), -1600, 150));
	UMaterialExpressionSubtract* Centered =
		Cast<UMaterialExpressionSubtract>(NewExpr(Material, UMaterialExpressionSubtract::StaticClass(), -1440, 40));
	UMaterialExpressionLength* Radius =
		Cast<UMaterialExpressionLength>(NewExpr(Material, UMaterialExpressionLength::StaticClass(), -1300, 40));

	if (!UV || !Half || !Centered || !Radius)
	{
		return false;
	}

	UV->UTiling = 1.0f;
	UV->VTiling = 1.0f;
	Half->R = 0.5f;
	Centered->A.Connect(0, UV);                     // MaterialExpressionSubtract.h:20
	Centered->B.Connect(0, Half);                   // MaterialExpressionSubtract.h:23
	Radius->Input.Connect(0, Centered);              // MaterialExpressionLength.h:15

	Out.Radius = Radius;
	Out.UV = UV;
	Out.Centered = Centered;
	return true;
}

/**
 * Builds one soft radial band: 1 - clamp(|radius - R| / T, 0, 1), shaped by an exponent.
 *
 * The Abs and the Divide are both explicit nodes. Feeding the raw (radius - R) difference into
 * Clamp instead would fold every inner-side sample to 0 and light only the outer half of the band,
 * and driving Clamp's Max input with T does not normalize the ratio: the value must be divided by
 * T before it is clamped to 0..1, or T stops controlling band width once the difference exceeds 1.
 *
 * RadiusValue/ThicknessValue are baked constants rather than parameters: a glyph is several bands,
 * and exposing a Radius/Thickness pair per band would put a dozen knobs on the instance without
 * making the shape easier to art-direct. The band the artist actually tunes (the ring) keeps its
 * named parameters via BuildGroundCircleMaterial below.
 */
UMaterialExpression* BuildBand(
	UMaterial& Material,
	UMaterialExpression* RadiusSource,
	const float RadiusValue,
	const float ThicknessValue,
	const float SharpnessValue,
	const int32 X,
	const int32 Y)
{
	UMaterialExpressionConstant* R =
		Cast<UMaterialExpressionConstant>(NewExpr(Material, UMaterialExpressionConstant::StaticClass(), X, Y + 200));
	UMaterialExpressionSubtract* Delta =
		Cast<UMaterialExpressionSubtract>(NewExpr(Material, UMaterialExpressionSubtract::StaticClass(), X + 120, Y));
	UMaterialExpressionAbs* AbsDelta =
		Cast<UMaterialExpressionAbs>(NewExpr(Material, UMaterialExpressionAbs::StaticClass(), X + 240, Y));
	UMaterialExpressionDivide* Ratio =
		Cast<UMaterialExpressionDivide>(NewExpr(Material, UMaterialExpressionDivide::StaticClass(), X + 360, Y));
	UMaterialExpressionClamp* Normalized =
		Cast<UMaterialExpressionClamp>(NewExpr(Material, UMaterialExpressionClamp::StaticClass(), X + 480, Y));
	UMaterialExpressionOneMinus* Band =
		Cast<UMaterialExpressionOneMinus>(NewExpr(Material, UMaterialExpressionOneMinus::StaticClass(), X + 600, Y));
	UMaterialExpressionPower* Shaped =
		Cast<UMaterialExpressionPower>(NewExpr(Material, UMaterialExpressionPower::StaticClass(), X + 720, Y));

	if (!R || !Delta || !AbsDelta || !Ratio || !Normalized || !Band || !Shaped)
	{
		return nullptr;
	}

	R->R = RadiusValue;
	// ConstB only applies when B is unconnected, which is the case here, so it is both the divisor
	// and the divide-by-zero guard.
	Ratio->ConstB = ThicknessValue > 0.0f ? ThicknessValue : 1.0f;
	Normalized->ClampMode = CMODE_Clamp;
	Normalized->MinDefault = 0.0f;
	Normalized->MaxDefault = 1.0f;
	Shaped->ConstExponent = SharpnessValue;

	Delta->A.Connect(0, RadiusSource);
	Delta->B.Connect(0, R);
	AbsDelta->Input.Connect(0, Delta);               // MaterialExpressionAbs.h:25
	Ratio->A.Connect(0, AbsDelta);                   // MaterialExpressionDivide.h:20
	Normalized->Input.Connect(0, Ratio);             // MaterialExpressionClamp.h:28
	Band->Input.Connect(0, Normalized);              // MaterialExpressionOneMinus.h:20
	Shaped->Base.Connect(0, Band);                   // MaterialExpressionPower.h:20
	return Shaped;
}

/**
 * Builds the glyph layer: a readable rune pattern rather than a filled disc.
 *
 * The previous build drove this material through the same ring-band function as the outer ring,
 * only with Radius=0.30 and Thickness=0.22. That band spans r=0.08..0.52, which covers the whole
 * centre, and additively blending it under a near-white tint is exactly the flat pale blob the
 * effect was reported to have. Nothing glyph-like was ever drawn.
 *
 * This draws, in polar space:
 *   angle  = atan2(y, x) / 2pi              -- 0..1 around the circle
 *   spokes = cos(angle * Count + Time * Spin) shaped into thin radial arms
 *   arms   = spokes masked to an annulus so they read as rune strokes, not a filled star
 *   rings  = two thin concentric bands, inner and mid, that frame the arms
 *   glyph  = max(arms, rings)
 *
 * Max rather than Add: overlapping strokes under additive blending would double up into bright
 * seams exactly where the arms cross the rings, which is the other half of the "pale blob" look.
 */
UMaterialExpression* BuildGlyphPattern(
	UMaterial& Material,
	const FRadialBasis& Basis,
	FString& OutError)
{
	// --- angle = atan2(y, x) * (1 / 2pi) --------------------------------------------------------
	UMaterialExpressionComponentMask* MaskX =
		Cast<UMaterialExpressionComponentMask>(NewExpr(Material, UMaterialExpressionComponentMask::StaticClass(), -1300, 260));
	UMaterialExpressionComponentMask* MaskY =
		Cast<UMaterialExpressionComponentMask>(NewExpr(Material, UMaterialExpressionComponentMask::StaticClass(), -1300, 360));
	UMaterialExpressionArctangent2* Angle =
		Cast<UMaterialExpressionArctangent2>(NewExpr(Material, UMaterialExpressionArctangent2::StaticClass(), -1150, 300));
	UMaterialExpressionMultiply* AngleNorm =
		Cast<UMaterialExpressionMultiply>(NewExpr(Material, UMaterialExpressionMultiply::StaticClass(), -1000, 300));

	// --- spokes = cos(angleNorm * Count + time * Spin) ------------------------------------------
	UMaterialExpressionScalarParameter* SpokeCount =
		Cast<UMaterialExpressionScalarParameter>(NewExpr(Material, UMaterialExpressionScalarParameter::StaticClass(), -1000, 440));
	UMaterialExpressionMultiply* AngleTimesCount =
		Cast<UMaterialExpressionMultiply>(NewExpr(Material, UMaterialExpressionMultiply::StaticClass(), -860, 340));
	UMaterialExpressionTime* Time =
		Cast<UMaterialExpressionTime>(NewExpr(Material, UMaterialExpressionTime::StaticClass(), -1000, 560));
	UMaterialExpressionScalarParameter* SpinSpeed =
		Cast<UMaterialExpressionScalarParameter>(NewExpr(Material, UMaterialExpressionScalarParameter::StaticClass(), -1000, 660));
	UMaterialExpressionMultiply* Spin =
		Cast<UMaterialExpressionMultiply>(NewExpr(Material, UMaterialExpressionMultiply::StaticClass(), -860, 600));
	UMaterialExpressionAdd* SpokePhase =
		Cast<UMaterialExpressionAdd>(NewExpr(Material, UMaterialExpressionAdd::StaticClass(), -720, 420));
	UMaterialExpressionCosine* SpokeWave =
		Cast<UMaterialExpressionCosine>(NewExpr(Material, UMaterialExpressionCosine::StaticClass(), -580, 420));
	UMaterialExpressionAbs* SpokeAbs =
		Cast<UMaterialExpressionAbs>(NewExpr(Material, UMaterialExpressionAbs::StaticClass(), -460, 420));
	// Thin the arms: smoothstep(1 - width, 1, |cos|) keeps only the crests.
	UMaterialExpressionScalarParameter* ArmWidth =
		Cast<UMaterialExpressionScalarParameter>(NewExpr(Material, UMaterialExpressionScalarParameter::StaticClass(), -460, 560));
	UMaterialExpressionOneMinus* ArmEdge =
		Cast<UMaterialExpressionOneMinus>(NewExpr(Material, UMaterialExpressionOneMinus::StaticClass(), -330, 560));
	UMaterialExpressionSmoothStep* ArmMask =
		Cast<UMaterialExpressionSmoothStep>(NewExpr(Material, UMaterialExpressionSmoothStep::StaticClass(), -200, 440));

	if (!MaskX || !MaskY || !Angle || !AngleNorm || !SpokeCount || !AngleTimesCount || !Time
		|| !SpinSpeed || !Spin || !SpokePhase || !SpokeWave || !SpokeAbs || !ArmWidth || !ArmEdge
		|| !ArmMask)
	{
		OutError = TEXT("One or more glyph angular expressions could not be created.");
		return nullptr;
	}

	MaskX->R = 1; MaskX->G = 0; MaskX->B = 0; MaskX->A = 0;
	MaskY->R = 0; MaskY->G = 1; MaskY->B = 0; MaskY->A = 0;
	MaskX->Input.Connect(0, Basis.Centered);          // MaterialExpressionComponentMask.h:20
	MaskY->Input.Connect(0, Basis.Centered);
	Angle->Y.Connect(0, MaskY);                       // MaterialExpressionArctangent2.h:19
	Angle->X.Connect(0, MaskX);                       // MaterialExpressionArctangent2.h:22

	// Sine/Cosine in UE take turns, not radians, when Period is 1: the node divides its input by
	// Period internally. atan2 returns radians, so 1/2pi maps a full sweep onto one period.
	AngleNorm->ConstB = 1.0f / (2.0f * PI);
	AngleNorm->A.Connect(0, Angle);

	SpokeCount->ParameterName = TEXT("GlyphSpokeCount");
	SpokeCount->DefaultValue = 6.0f;
	SpinSpeed->ParameterName = TEXT("GlyphSpinSpeed");
	SpinSpeed->DefaultValue = 0.08f;
	ArmWidth->ParameterName = TEXT("GlyphArmWidth");
	ArmWidth->DefaultValue = 0.16f;

	AngleTimesCount->A.Connect(0, AngleNorm);
	AngleTimesCount->B.Connect(0, SpokeCount);
	Spin->A.Connect(0, Time);
	Spin->B.Connect(0, SpinSpeed);
	SpokePhase->A.Connect(0, AngleTimesCount);        // MaterialExpressionAdd.h:20
	SpokePhase->B.Connect(0, Spin);                   // MaterialExpressionAdd.h:23
	SpokeWave->Input.Connect(0, SpokePhase);          // MaterialExpressionSine.h:20 (Cosine mirrors it)
	SpokeWave->Period = 1.0f;
	SpokeAbs->Input.Connect(0, SpokeWave);

	ArmEdge->Input.Connect(0, ArmWidth);              // 1 - width
	ArmMask->Min.Connect(0, ArmEdge);                 // MaterialExpressionSmoothStep.h:20
	ArmMask->ConstMax = 1.0f;                         // MaterialExpressionSmoothStep.h:34
	ArmMask->Value.Connect(0, SpokeAbs);              // MaterialExpressionSmoothStep.h:26

	// --- annulus that the arms live inside ------------------------------------------------------
	// Without this the arms would run all the way through the centre and re-create a filled star.
	UMaterialExpression* ArmBand = BuildBand(Material, Basis.Radius, 0.29f, 0.13f, 1.6f, -1300, 760);
	if (!ArmBand)
	{
		OutError = TEXT("The glyph arm annulus could not be created.");
		return nullptr;
	}
	UMaterialExpressionMultiply* Arms =
		Cast<UMaterialExpressionMultiply>(NewExpr(Material, UMaterialExpressionMultiply::StaticClass(), -40, 520));
	if (!Arms)
	{
		OutError = TEXT("The glyph arm combine could not be created.");
		return nullptr;
	}
	Arms->A.Connect(0, ArmMask);
	Arms->B.Connect(0, ArmBand);

	// --- two thin framing rings ----------------------------------------------------------------
	UMaterialExpression* InnerRing = BuildBand(Material, Basis.Radius, 0.14f, 0.022f, 2.2f, -1300, 1080);
	UMaterialExpression* MidRing = BuildBand(Material, Basis.Radius, 0.38f, 0.018f, 2.2f, -1300, 1400);
	if (!InnerRing || !MidRing)
	{
		OutError = TEXT("The glyph framing rings could not be created.");
		return nullptr;
	}

	UMaterialExpressionMax* RingPair =
		Cast<UMaterialExpressionMax>(NewExpr(Material, UMaterialExpressionMax::StaticClass(), -40, 1240));
	UMaterialExpressionMax* Combined =
		Cast<UMaterialExpressionMax>(NewExpr(Material, UMaterialExpressionMax::StaticClass(), 100, 880));
	UMaterialExpressionSaturate* Glyph =
		Cast<UMaterialExpressionSaturate>(NewExpr(Material, UMaterialExpressionSaturate::StaticClass(), 240, 880));
	if (!RingPair || !Combined || !Glyph)
	{
		OutError = TEXT("The glyph combine expressions could not be created.");
		return nullptr;
	}
	RingPair->A.Connect(0, InnerRing);                // MaterialExpressionMax.h:20
	RingPair->B.Connect(0, MidRing);                  // MaterialExpressionMax.h:23
	Combined->A.Connect(0, Arms);
	Combined->B.Connect(0, RingPair);
	Glyph->Input.Connect(0, Combined);                // MaterialExpressionSaturate.h:19
	return Glyph;
}

/**
 * Builds a procedural centered-radial ring or glyph mask, unlit and additive.
 *
 * Ring  : band     = 1 - clamp(|radius - Radius| / Thickness, 0, 1)
 * Glyph : rotating rune arms inside an annulus, framed by two thin rings (BuildGlyphPattern)
 * both  : emissive = Tint * Intensity * mask
 *
 * Deliberately texture-free: no external texture dependency, deterministic, and no HLSL.
 */
bool BuildGroundCircleMaterial(UMaterial& Material, const bool bIsRing, FString& OutError)
{
	Material.MaterialDomain = MD_Surface;
	Material.BlendMode = BLEND_Additive;
	Material.SetShadingModel(MSM_Unlit);
	Material.TwoSided = true;
	// Required so Niagara mesh and sprite renderers accept the material.
	Material.SetUsageByFlag(MATUSAGE_NiagaraMeshParticles, true);
	Material.SetUsageByFlag(MATUSAGE_NiagaraSprites, true);

	// Both variants share one radial definition; only the mask built on top of it differs.
	FRadialBasis Basis;
	if (!BuildRadialBasis(Material, Basis))
	{
		OutError = TEXT("The radial basis expressions could not be created.");
		return false;
	}

	UMaterialExpressionVectorParameter* TintParam =
		Cast<UMaterialExpressionVectorParameter>(NewExpr(Material, UMaterialExpressionVectorParameter::StaticClass(), 240, -240));
	UMaterialExpressionScalarParameter* IntensityParam =
		Cast<UMaterialExpressionScalarParameter>(NewExpr(Material, UMaterialExpressionScalarParameter::StaticClass(), 240, -120));
	UMaterialExpressionMultiply* TintTimesIntensity =
		Cast<UMaterialExpressionMultiply>(NewExpr(Material, UMaterialExpressionMultiply::StaticClass(), 420, -180));
	UMaterialExpressionMultiply* Emissive =
		Cast<UMaterialExpressionMultiply>(NewExpr(Material, UMaterialExpressionMultiply::StaticClass(), 620, 0));

	if (!TintParam || !IntensityParam || !TintTimesIntensity || !Emissive)
	{
		OutError = TEXT("One or more material expressions could not be created.");
		return false;
	}

	IntensityParam->ParameterName = TEXT("Intensity");
	TintParam->ParameterName = TEXT("Tint");
	// The glyph reads as line-work, so it needs to be brighter per-pixel than the old filled disc,
	// which relied on covered area rather than contrast. The tint is pushed off white and towards
	// cyan for the same reason: a near-white additive fill is what read as a pale smear.
	//
	// Intensity was 6.0/7.5 at first pass, and the capture showed why that is too high: tint times
	// intensity puts every channel far above 1.0, so the tone mapper clips all three to the same
	// value and the stroke arrives white with a bloom skirt, discarding the cyan entirely. Scaled so
	// the brightest channel (blue, at 1.0) lands just over the clip point and the red channel stays
	// well under it, which is what preserves hue in the core of the stroke instead of only in the
	// falloff. The glyph stays slightly hotter than the ring because its strokes are thinner.
	IntensityParam->DefaultValue = bIsRing ? 1.6f : 2.1f;
	TintParam->DefaultValue = bIsRing
		? FLinearColor(0.25f, 0.65f, 1.0f, 1.0f)
		: FLinearColor(0.30f, 0.80f, 1.0f, 1.0f);

	// Inputs are wired through the typed FExpressionInput members rather than
	// UMaterialEditingLibrary::ConnectMaterialExpressions, which resolves inputs by display-name
	// string. Direct assignment is compile-time checked against the 5.7.4 headers, so a renamed
	// or mis-cased pin becomes a build error instead of a silent runtime connection failure.
	// FExpressionInput::Connect is ENGINE_API (MaterialExpressionIO.h:78).
	UMaterialExpression* Mask = nullptr;
	if (bIsRing)
	{
		// The ring keeps its named parameters: it is the one band an artist tunes by hand.
		UMaterialExpressionScalarParameter* RadiusParam =
			Cast<UMaterialExpressionScalarParameter>(NewExpr(Material, UMaterialExpressionScalarParameter::StaticClass(), -1150, 200));
		UMaterialExpressionScalarParameter* ThicknessParam =
			Cast<UMaterialExpressionScalarParameter>(NewExpr(Material, UMaterialExpressionScalarParameter::StaticClass(), -1150, 320));
		UMaterialExpressionScalarParameter* SharpnessParam =
			Cast<UMaterialExpressionScalarParameter>(NewExpr(Material, UMaterialExpressionScalarParameter::StaticClass(), -1150, 440));
		UMaterialExpressionSubtract* Delta =
			Cast<UMaterialExpressionSubtract>(NewExpr(Material, UMaterialExpressionSubtract::StaticClass(), -980, 120));
		UMaterialExpressionAbs* AbsDelta =
			Cast<UMaterialExpressionAbs>(NewExpr(Material, UMaterialExpressionAbs::StaticClass(), -840, 120));
		UMaterialExpressionDivide* NormalizedRatio =
			Cast<UMaterialExpressionDivide>(NewExpr(Material, UMaterialExpressionDivide::StaticClass(), -700, 160));
		UMaterialExpressionClamp* Normalized =
			Cast<UMaterialExpressionClamp>(NewExpr(Material, UMaterialExpressionClamp::StaticClass(), -540, 120));
		UMaterialExpressionOneMinus* Band =
			Cast<UMaterialExpressionOneMinus>(NewExpr(Material, UMaterialExpressionOneMinus::StaticClass(), -380, 120));
		UMaterialExpressionPower* Shaped =
			Cast<UMaterialExpressionPower>(NewExpr(Material, UMaterialExpressionPower::StaticClass(), -200, 160));

		if (!RadiusParam || !ThicknessParam || !SharpnessParam || !Delta || !AbsDelta
			|| !NormalizedRatio || !Normalized || !Band || !Shaped)
		{
			OutError = TEXT("One or more ring band expressions could not be created.");
			return false;
		}

		RadiusParam->ParameterName = TEXT("Radius");
		RadiusParam->DefaultValue = 0.45f;
		ThicknessParam->ParameterName = TEXT("Thickness");
		// Tighter than before: a crisp rim reads as a drawn circle, a wide one reads as a glow.
		ThicknessParam->DefaultValue = 0.022f;
		SharpnessParam->ParameterName = TEXT("EdgeSharpness");
		SharpnessParam->DefaultValue = 2.5f;

		// Clamp's Min/Max inputs are left unconnected so the node uses these constants
		// (MaterialExpressionClamp.h:31/34 mark both inputs RequiredInput="false").
		Normalized->ClampMode = CMODE_Clamp;
		Normalized->MinDefault = 0.0f;
		Normalized->MaxDefault = 1.0f;
		// Divide's ConstB only applies when B is unconnected; Thickness drives B, so it is the guard
		// against a divide-by-zero, hence the non-zero parameter defaults above.
		NormalizedRatio->ConstB = 1.0f;

		Delta->A.Connect(0, Basis.Radius);
		Delta->B.Connect(0, RadiusParam);
		AbsDelta->Input.Connect(0, Delta);              // MaterialExpressionAbs.h:25
		NormalizedRatio->A.Connect(0, AbsDelta);        // MaterialExpressionDivide.h:20
		NormalizedRatio->B.Connect(0, ThicknessParam);  // MaterialExpressionDivide.h:23
		Normalized->Input.Connect(0, NormalizedRatio);  // MaterialExpressionClamp.h:28
		Band->Input.Connect(0, Normalized);             // MaterialExpressionOneMinus.h:20
		Shaped->Base.Connect(0, Band);                  // MaterialExpressionPower.h:20
		Shaped->Exponent.Connect(0, SharpnessParam);    // MaterialExpressionPower.h:23
		Mask = Shaped;
	}
	else
	{
		Mask = BuildGlyphPattern(Material, Basis, OutError);
		if (!Mask)
		{
			return false;
		}
	}

	TintTimesIntensity->A.Connect(0, TintParam);    // MaterialExpressionMultiply.h:20
	TintTimesIntensity->B.Connect(0, IntensityParam);
	Emissive->A.Connect(0, TintTimesIntensity);
	Emissive->B.Connect(0, Mask);

	if (!UMaterialEditingLibrary::ConnectMaterialProperty(Emissive, TEXT(""), MP_EmissiveColor))
	{
		OutError = TEXT("Failed to connect the emissive output.");
		return false;
	}

	// Opacity is deliberately not connected. For an Unlit + BLEND_Additive material,
	// UMaterial::IsPropertyActiveInEditor (Material.h:1325) reports MP_Opacity inactive, so the
	// connection would either be dropped or reported as a failure. Additive blending already
	// derives coverage from the emissive value, which is what the band mask feeds.
	return true;
}

/** Loads an engine module script, or returns nullptr when the path is absent. */
UNiagaraScript* LoadModuleScript(const TCHAR* Path)
{
	return LoadObject<UNiagaraScript>(nullptr, Path);
}

/**
 * Whether a module or a module input is load-bearing for the intended three emitters.
 *
 * Every module this recipe places explicitly is Essential, and so is every input it sets on one.
 * The emitters are created with bAddDefaultModulesAndRenderers=false, so the stack contains
 * nothing except what is placed here: a module that fails to place is not a missing garnish on an
 * otherwise complete layer, it is a hole in the only stack the layer has. A ground layer without
 * ScaleMeshSize or ScaleColor, or a spark layer without SolveForces or ParticleState, is not the
 * requested effect, so reporting it as merely "skipped" on a successful result would hand back a
 * system that silently is not what was asked for.
 *
 * Cosmetic remains as the mechanism for anything added later that genuinely can be absent; it
 * routes into the skipped_modules / unset_module_inputs report, which is empty on success today.
 */
enum class EModuleRequirement : uint8
{
	Cosmetic,
	Essential
};

/** Failures that must abort the whole call, collected so the report can name all of them. */
struct FEssentialFailures
{
	TArray<FString> MissingModules;
	TArray<FString> UnsetInputs;

	bool IsEmpty() const { return MissingModules.IsEmpty() && UnsetInputs.IsEmpty(); }
};

/**
 * The rollback payload for an emitter whose essential structure could not be built.
 *
 * Both lists are reported, not just the first failure: a missing module is usually why its inputs
 * could not be bound, and seeing them together says whether the module path or the input name is
 * the problem. The error_code names whichever kind of failure came first in the stack.
 */
TSharedRef<FJsonObject> EssentialFailureError(const TCHAR* EmitterLabel, const FEssentialFailures& Failures)
{
	const bool bModuleMissing = !Failures.MissingModules.IsEmpty();
	TSharedRef<FJsonObject> Result = RecipeError(
		bModuleMissing ? TEXT("ESSENTIAL_MODULE_MISSING") : TEXT("ESSENTIAL_MODULE_INPUT_UNSET"),
		FString::Printf(
			TEXT("Emitter %s is missing structure it cannot do without (%d module(s), %d input(s)), so the requested effect would not exist. Nothing was created."),
			EmitterLabel,
			Failures.MissingModules.Num(),
			Failures.UnsetInputs.Num()));

	TArray<TSharedPtr<FJsonValue>> MissingValues;
	for (const FString& Missing : Failures.MissingModules)
	{
		MissingValues.Add(MakeShared<FJsonValueString>(Missing));
	}
	TArray<TSharedPtr<FJsonValue>> UnsetValues;
	for (const FString& Unset : Failures.UnsetInputs)
	{
		UnsetValues.Add(MakeShared<FJsonValueString>(Unset));
	}
	Result->SetStringField(TEXT("emitter"), EmitterLabel);
	Result->SetArrayField(TEXT("essential_modules_missing"), MissingValues);
	Result->SetArrayField(TEXT("essential_inputs_unset"), UnsetValues);
	return Result;
}

/**
 * One module placed on an emitter stage, retained so its inputs can be assigned afterwards.
 * Everything needed by FNiagaraStackFunctionInputBinder::TryBind is captured here.
 */
struct FPlacedModule
{
	UNiagaraNodeFunctionCall* Node = nullptr;
	UNiagaraScript* StageScript = nullptr;
	ENiagaraScriptUsage Usage = ENiagaraScriptUsage::Function;
	FString EmitterUniqueName;
	FVersionedNiagaraEmitter VersionedEmitter;

	bool IsValid() const { return Node != nullptr && StageScript != nullptr; }
};

/**
 * Adds a module to one emitter script stage.
 *
 * A cosmetic module that cannot be placed is recorded in OutSkippedModules and the call
 * continues. An essential one is recorded in OutEssential instead, which the caller treats as a
 * hard failure: reporting it as merely "skipped" on a successful result would hand back a system
 * that silently is not the requested effect.
 */
FPlacedModule AddModule(
	UNiagaraEmitter& Emitter,
	const FGuid& Version,
	const ENiagaraScriptUsage Usage,
	const TCHAR* ModulePath,
	const EModuleRequirement Requirement,
	TArray<FString>& OutSkippedModules,
	FEssentialFailures& OutEssential)
{
	FPlacedModule Placed;

	// One sink per module so an essential failure never reaches the cosmetic report, and vice versa.
	TArray<FString>& Sink = (Requirement == EModuleRequirement::Essential)
		? OutEssential.MissingModules
		: OutSkippedModules;

	UNiagaraScript* ModuleScript = LoadModuleScript(ModulePath);
	if (!ModuleScript)
	{
		Sink.Add(FString::Printf(TEXT("%s (asset not found)"), ModulePath));
		return Placed;
	}

	FVersionedNiagaraEmitterData* EmitterData = Emitter.GetEmitterData(Version);
	UNiagaraScriptSource* Source = EmitterData
		? Cast<UNiagaraScriptSource>(EmitterData->GraphSource)
		: nullptr;
	if (!Source || !Source->NodeGraph)
	{
		Sink.Add(FString::Printf(TEXT("%s (emitter graph unavailable)"), ModulePath));
		return Placed;
	}

	UNiagaraNodeOutput* OutputNode = Source->NodeGraph->FindEquivalentOutputNode(Usage, FGuid());
	if (!OutputNode)
	{
		Sink.Add(FString::Printf(TEXT("%s (no output node for stage)"), ModulePath));
		return Placed;
	}

	UNiagaraNodeFunctionCall* Added =
		FNiagaraStackGraphUtilities::AddScriptModuleToStack(ModuleScript, *OutputNode);
	if (!Added)
	{
		Sink.Add(FString::Printf(TEXT("%s (rejected by stack)"), ModulePath));
		return Placed;
	}

	Placed.Node = Added;
	// GetScript resolves the script that owns this stage; the binder writes the value into that
	// script's rapid iteration parameters or into an override pin. In 5.7.4 GetScript lives on
	// FVersionedNiagaraEmitterData (NiagaraEmitter.h:384, inside the struct declared at :239), not
	// on UNiagaraEmitter (declared at :593) — the emitter class exposes only GetEmitterData.
	Placed.StageScript = EmitterData->GetScript(Usage, FGuid());
	Placed.Usage = Usage;
	Placed.EmitterUniqueName = Emitter.GetUniqueEmitterName();
	Placed.VersionedEmitter = FVersionedNiagaraEmitter(&Emitter, Version);
	return Placed;
}

/**
 * Assigns one module input by name.
 *
 * FNiagaraStackFunctionInputBinder is used deliberately: its constructor, the FName TryBind
 * overload, and SetData all carry NIAGARAEDITOR_API (NiagaraStackFunctionInputBinder.h:20/34/74),
 * and the templated SetValue<T> inlines onto the exported SetData. The unexported members of that
 * class (IsValid/Reset/GetData/GetInputName) are never called here, so nothing links against a
 * symbol the installed build does not export.
 *
 * Input names come from the module assets themselves, read out of the shipped .uasset name tables,
 * not guessed. Failures are non-fatal and reported so the caller can surface them.
 */
template <typename ValueType>
bool SetModuleInput(
	const FPlacedModule& Module,
	const FName InputName,
	const FNiagaraTypeDefinition& InputType,
	const ValueType& Value,
	TArray<FString>& OutUnsetInputs)
{
	if (!Module.IsValid())
	{
		OutUnsetInputs.Add(FString::Printf(TEXT("%s (module not placed)"), *InputName.ToString()));
		return false;
	}

	const FCompileConstantResolver ConstantResolver(Module.VersionedEmitter, Module.Usage);

	FNiagaraStackFunctionInputBinder Binder;
	FText ErrorMessage;
	const bool bBound = Binder.TryBind(
		Module.StageScript,
		TArray<UNiagaraScript*>(),
		ConstantResolver,
		Module.EmitterUniqueName,
		Module.Node,
		InputName,
		InputType,
		/*bInIsRequired=*/false,
		ErrorMessage);
	if (!bBound)
	{
		OutUnsetInputs.Add(FString::Printf(
			TEXT("%s.%s (%s)"),
			*Module.Node->GetFunctionName(),
			*InputName.ToString(),
			*ErrorMessage.ToString()));
		return false;
	}

	// Guard against the size check inside FNiagaraStackFunctionInputBinder::SetData, which is a
	// check() and therefore fatal rather than recoverable. It compares the written size against the
	// size of the type the binder actually bound, which is not always the type that was requested:
	// an input can resolve through a numeric or conversion pin. Comparing against the requested type
	// here would pass and then crash inside the engine, so the bound type is what must be checked.
	// The size that matters is the one the module's own input variable declares, which is what the
	// binder writes through. Neither FNiagaraStackFunctionInputBinder::GetInputType() nor its
	// GetData() is declared NIAGARAEDITOR_API in 5.7.4, so neither links from a plugin; the exported
	// route to the same fact is the module's input variable list.
	TArray<FNiagaraVariable> StackInputs;
	FNiagaraStackGraphUtilities::GetStackFunctionInputs(
		*Module.Node,
		StackInputs,
		ConstantResolver,
		FNiagaraStackGraphUtilities::ENiagaraGetStackFunctionInputPinsOptions::AllInputs,
		/*bIgnoreDisabled=*/true);

	const FNiagaraVariable* Declared = StackInputs.FindByPredicate(
		[&InputName](const FNiagaraVariable& Candidate)
		{
			return FNiagaraParameterHandle(Candidate.GetName()).GetName() == InputName
				|| Candidate.GetName() == InputName;
		});
	if (Declared)
	{
		const int32 DeclaredSize = Declared->GetType().GetSize();
		if (DeclaredSize != static_cast<int32>(sizeof(ValueType)))
		{
			OutUnsetInputs.Add(FString::Printf(
				TEXT("%s.%s (value size mismatch: provided %d bytes as %s, but the module declares %s at %d bytes)"),
				*Module.Node->GetFunctionName(),
				*InputName.ToString(),
				static_cast<int32>(sizeof(ValueType)),
				*InputType.GetName(),
				*Declared->GetType().GetName(),
				DeclaredSize));
			return false;
		}
	}

	Binder.SetValue<ValueType>(Value);
	return true;
}
} // namespace

const TCHAR* FVFXForgeNiagaraRecipeOperations::GetAllowedPathPrefix()
{
	return AllowedPrefix;
}

TSharedRef<FJsonObject> FVFXForgeNiagaraRecipeOperations::MakeError(
	const FString& Code,
	const FString& Message)
{
	return RecipeError(Code, Message);
}

bool FVFXForgeNiagaraRecipeOperations::ValidateRecipeRequest(
	const TSharedPtr<FJsonObject>& Input,
	FString& OutFolderPath,
	FString& OutSystemName,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!HasOnlyFields(
			Input,
			{
				TEXT("folder_path"),
				TEXT("system_name"),
				TEXT("save_assets"),
				TEXT("overwrite_existing"),
				TEXT("analysis_id")
			},
			OutResult))
	{
		return false;
	}

	// Typed, and only a bool. A string "true" or a number is rejected rather than coerced, so
	// an overwrite can never be requested by accident through loose JSON.
	bool bIgnored = false;
	if (!TryGetStrictBoolField(Input, TEXT("overwrite_existing"), bIgnored, OutResult))
	{
		return false;
	}
	if (!TryGetStrictBoolField(Input, TEXT("save_assets"), bIgnored, OutResult))
	{
		return false;
	}

	if (!Input->TryGetStringField(TEXT("folder_path"), OutFolderPath) || OutFolderPath.IsEmpty())
	{
		OutResult = RecipeError(TEXT("INVALID_ARGUMENT"), TEXT("folder_path must be a non-empty string."));
		return false;
	}
	while (OutFolderPath.EndsWith(TEXT("/")))
	{
		OutFolderPath.LeftChopInline(1);
	}

	if (!Input->TryGetStringField(TEXT("system_name"), OutSystemName) || OutSystemName.IsEmpty())
	{
		OutResult = RecipeError(TEXT("INVALID_ARGUMENT"), TEXT("system_name must be a non-empty string."));
		return false;
	}

	if (OutFolderPath.Contains(TEXT("..")) || !IsWithinAllowedPrefix(OutFolderPath))
	{
		OutResult = RecipeError(
			TEXT("TARGET_OUTSIDE_ALLOWED_SCOPE"),
			FString::Printf(
				TEXT("folder_path must be %s or a folder beneath it. Received: %s."),
				AllowedPrefix,
				*OutFolderPath));
		return false;
	}
	if (!FPackageName::IsValidLongPackageName(OutFolderPath / TEXT("Probe")))
	{
		OutResult = RecipeError(TEXT("INVALID_ARGUMENT"), TEXT("folder_path is not a valid long package path."));
		return false;
	}
	if (!IsSafeAssetName(OutSystemName))
	{
		OutResult = RecipeError(
			TEXT("INVALID_ARGUMENT"),
			TEXT("system_name must be a bare asset name with no path separators or dots."));
		return false;
	}
	return true;
}

bool FVFXForgeNiagaraRecipeOperations::AuthorMagicCircleSystem(
	const TSharedPtr<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	if (!IsInGameThread())
	{
		OutResult = RecipeError(
			TEXT("GAME_THREAD_REQUIRED"),
			TEXT("Niagara asset authoring must run on the Unreal game thread."));
		return false;
	}

	FString FolderPath;
	FString SystemName;
	if (!ValidateRecipeRequest(Input, FolderPath, SystemName, OutResult))
	{
		return false;
	}
	// Default false: a caller must opt in to writing to disk, and separately opt in to overwriting.
	// Both reads go through the strict helper again rather than trusting validation to have run:
	// this is the read whose value is acted on, and it must never accept a coerced "true".
	bool bSaveAssets = false;
	if (!TryGetStrictBoolField(Input, TEXT("save_assets"), bSaveAssets, OutResult))
	{
		return false;
	}
	bool bOverwriteExisting = false;
	if (!TryGetStrictBoolField(Input, TEXT("overwrite_existing"), bOverwriteExisting, OutResult))
	{
		return false;
	}

	// Every asset this recipe creates, resolved up front so collisions fail before any write.
	// The glyph assets carry Placeholder in the name so the procedural disc is identifiable in the
	// Content Browser without reading the tool result, matching placeholder_glyph=true below.
	const FString GlyphMaterialName = FString::Printf(TEXT("M_%s_GlyphPlaceholder"), *SystemName);
	const FString RingMaterialName = FString::Printf(TEXT("M_%s_Ring"), *SystemName);
	const FString GlyphInstanceName = FString::Printf(TEXT("MI_%s_GlyphPlaceholder"), *SystemName);
	const FString RingInstanceName = FString::Printf(TEXT("MI_%s_Ring"), *SystemName);
	const FString GlyphEmitterName = FString::Printf(TEXT("NE_%s_GlyphPlaceholder"), *SystemName);
	const FString RingEmitterName = FString::Printf(TEXT("NE_%s_Ring"), *SystemName);
	const FString SparkEmitterName = FString::Printf(TEXT("NE_%s_Sparks"), *SystemName);

	const TArray<FString> PlannedNames = {
		GlyphMaterialName, RingMaterialName,
		GlyphInstanceName, RingInstanceName,
		GlyphEmitterName, RingEmitterName, SparkEmitterName,
		SystemName
	};

	TArray<FString> Collisions;
	for (const FString& Name : PlannedNames)
	{
		if (!IsSafeAssetName(Name))
		{
			OutResult = RecipeError(
				TEXT("INVALID_ARGUMENT"),
				FString::Printf(TEXT("Derived asset name is not valid: %s."), *Name));
			return false;
		}
		const FString PackageName = FolderPath / Name;
		if (!IsWithinAllowedPrefix(PackageName))
		{
			OutResult = RecipeError(
				TEXT("TARGET_OUTSIDE_ALLOWED_SCOPE"),
				FString::Printf(TEXT("Destination escapes the allowed prefix: %s."), *PackageName));
			return false;
		}
		if (DestinationIsOccupied(PackageName, Name))
		{
			Collisions.Add(PackageName);
		}
	}
	if (!Collisions.IsEmpty())
	{
		TArray<TSharedPtr<FJsonValue>> CollisionValues;
		for (const FString& Path : Collisions)
		{
			CollisionValues.Add(MakeShared<FJsonValueString>(Path));
		}

		// Overwrite is a typed, explicit opt-in and is still refused here. Replacing a Niagara
		// system or material that the open editor already has loaded means renaming or trashing a
		// live UObject other assets may reference; this operation has no safe in-editor path for
		// that, so it reports the collisions and changes nothing rather than risking the project.
		// Callers who genuinely want a rebuild delete the folder in the Content Browser first, or
		// pass a different system_name.
		OutResult = RecipeError(
			bOverwriteExisting ? TEXT("OVERWRITE_NOT_SUPPORTED") : TEXT("ASSET_ALREADY_EXISTS"),
			bOverwriteExisting
				? TEXT("overwrite_existing was requested, but this operation cannot safely replace assets that are already loaded in the open editor. Nothing was modified. Delete the existing assets in the Content Browser, or choose a different system_name.")
				: TEXT("One or more destinations already exist. This operation is create-only and will not overwrite."));
		OutResult->SetArrayField(TEXT("collisions"), CollisionValues);
		OutResult->SetBoolField(TEXT("overwrite_requested"), bOverwriteExisting);
		return false;
	}

	UStaticMesh* GroundPlane = LoadObject<UStaticMesh>(nullptr, GroundPlaneMeshPath);
	if (!GroundPlane)
	{
		OutResult = RecipeError(
			TEXT("DEPENDENCY_NOT_FOUND"),
			FString::Printf(TEXT("Required mesh was not found: %s."), GroundPlaneMeshPath));
		return false;
	}

	FCreatedAssetLedger Ledger;
	TArray<FString> SkippedModules;

	// --- Materials -----------------------------------------------------------------
	auto CreateGroundMaterial = [&Ledger, &FolderPath](
		const FString& Name, const bool bIsRing, FString& OutError) -> UMaterial*
	{
		const FString PackageName = FolderPath / Name;
		UPackage* Package = CreatePackage(*PackageName);
		if (!Package)
		{
			OutError = FString::Printf(TEXT("Could not create package %s."), *PackageName);
			return nullptr;
		}
		UMaterial* Material = NewObject<UMaterial>(
			Package, *Name, RF_Public | RF_Standalone | RF_Transactional);
		if (!Material)
		{
			OutError = FString::Printf(TEXT("Could not create material %s."), *Name);
			return nullptr;
		}
		Ledger.Track(Material);
		if (!BuildGroundCircleMaterial(*Material, bIsRing, OutError))
		{
			return nullptr;
		}
		Material->PostEditChange();
		UMaterialEditingLibrary::RecompileMaterial(Material);
		FAssetRegistryModule::AssetCreated(Material);
		return Material;
	};

	FString BuildError;
	UMaterial* GlyphMaterial = CreateGroundMaterial(GlyphMaterialName, false, BuildError);
	UMaterial* RingMaterial = GlyphMaterial
		? CreateGroundMaterial(RingMaterialName, true, BuildError)
		: nullptr;
	if (!GlyphMaterial || !RingMaterial)
	{
		Ledger.RollBack();
		OutResult = RecipeError(TEXT("MATERIAL_BUILD_FAILED"), BuildError);
		return false;
	}

	// --- Material instances --------------------------------------------------------
	auto CreateInstance = [&Ledger, &FolderPath](
		const FString& Name, UMaterial* Parent) -> UMaterialInstanceConstant*
	{
		const FString PackageName = FolderPath / Name;
		UPackage* Package = CreatePackage(*PackageName);
		if (!Package)
		{
			return nullptr;
		}
		UMaterialInstanceConstant* Instance = NewObject<UMaterialInstanceConstant>(
			Package, *Name, RF_Public | RF_Standalone | RF_Transactional);
		if (!Instance)
		{
			return nullptr;
		}
		Ledger.Track(Instance);
		Instance->SetParentEditorOnly(Parent);
		Instance->PostEditChange();
		FAssetRegistryModule::AssetCreated(Instance);
		return Instance;
	};

	UMaterialInstanceConstant* GlyphInstance = CreateInstance(GlyphInstanceName, GlyphMaterial);
	UMaterialInstanceConstant* RingInstance = CreateInstance(RingInstanceName, RingMaterial);
	if (!GlyphInstance || !RingInstance)
	{
		Ledger.RollBack();
		OutResult = RecipeError(
			TEXT("MATERIAL_INSTANCE_CREATE_FAILED"),
			TEXT("A Material Instance Constant could not be created."));
		return false;
	}

	// --- Emitters ------------------------------------------------------------------
	auto CreateEmitter = [&Ledger, &FolderPath](const FString& Name) -> UNiagaraEmitter*
	{
		const FString PackageName = FolderPath / Name;
		UPackage* Package = CreatePackage(*PackageName);
		if (!Package)
		{
			return nullptr;
		}
		UNiagaraEmitter* Emitter = NewObject<UNiagaraEmitter>(
			Package, *Name, RF_Public | RF_Standalone | RF_Transactional);
		if (!Emitter)
		{
			return nullptr;
		}
		Ledger.Track(Emitter);
		// The boolean is bAddDefaultModulesAndRenderers (NiagaraEmitterFactoryNew.h): false still
		// builds the graph skeleton with its per-stage output nodes, which is what AddModule needs,
		// but adds no default modules or renderers. Passing true would leave each emitter carrying
		// the factory's own sprite renderer alongside the one intended renderer added below, so the
		// ground layers would draw a stray sprite on top of the plane mesh.
		UNiagaraEmitterFactoryNew::InitializeEmitter(Emitter, false);
		FAssetRegistryModule::AssetCreated(Emitter);
		return Emitter;
	};

	UNiagaraEmitter* GlyphEmitter = CreateEmitter(GlyphEmitterName);
	UNiagaraEmitter* RingEmitter = CreateEmitter(RingEmitterName);
	UNiagaraEmitter* SparkEmitter = CreateEmitter(SparkEmitterName);
	if (!GlyphEmitter || !RingEmitter || !SparkEmitter)
	{
		Ledger.RollBack();
		OutResult = RecipeError(
			TEXT("EMITTER_CREATE_FAILED"),
			TEXT("A UNiagaraEmitter could not be created."));
		return false;
	}

	TArray<FString> UnsetInputs;

	// Configures one flat ground layer: a single long-lived plane-mesh particle.
	// Every module and input below is essential, so failures land in OutFailures and the caller
	// rolls back rather than reporting a half-built layer as a success.
	auto ConfigureGroundLayer = [&](
		UNiagaraEmitter& Emitter,
		const FString& UniqueName,
		UMaterialInstanceConstant* Instance,
		const float MeshScale,
		FEssentialFailures& OutFailures) -> bool
	{
		// Named before any module is placed: the binder resolves rapid iteration parameters
		// through the emitter unique name, so renaming afterwards would orphan the values.
		// NiagaraEmitterBase.h:50.
		Emitter.SetUniqueEmitterName(UniqueName);

		const FGuid Version = Emitter.GetExposedVersion().VersionGuid;
		FVersionedNiagaraEmitterData* Data = Emitter.GetEmitterData(Version);
		if (!Data)
		{
			return false;
		}
		Data->bLocalSpace = true;
		Data->SimTarget = ENiagaraSimTarget::CPUSim;

		const FPlacedModule EmitterState = AddModule(
			Emitter, Version, ENiagaraScriptUsage::EmitterUpdateScript, ModuleEmitterState,
			EModuleRequirement::Essential, SkippedModules, OutFailures);
		AddModule(
			Emitter, Version, ENiagaraScriptUsage::EmitterUpdateScript, ModuleSpawnBurst,
			EModuleRequirement::Essential, SkippedModules, OutFailures);
		const FPlacedModule InitParticle = AddModule(
			Emitter, Version, ENiagaraScriptUsage::ParticleSpawnScript, ModuleInitializeParticle,
			EModuleRequirement::Essential, SkippedModules, OutFailures);
		const FPlacedModule ScaleMeshSize = AddModule(
			Emitter, Version, ENiagaraScriptUsage::ParticleUpdateScript, ModuleScaleMeshSize,
			EModuleRequirement::Essential, SkippedModules, OutFailures);
		const FPlacedModule ScaleColor = AddModule(
			Emitter, Version, ENiagaraScriptUsage::ParticleUpdateScript, ModuleScaleColor,
			EModuleRequirement::Essential, SkippedModules, OutFailures);

		// Timing: 4 second cadence. Loop behaviour is left at the Emitter State module default;
		// only the loop duration is set explicitly.
		SetModuleInput(EmitterState, TEXT("Module.Loop Duration"),
			FNiagaraTypeDefinition::GetFloatDef(), 4.0f, OutFailures.UnsetInputs);

		// One long-lived particle carrying the plane; scale and tint come from the mesh scale
		// and the material instance respectively.
		SetModuleInput(InitParticle, TEXT("Module.Lifetime"),
			FNiagaraTypeDefinition::GetFloatDef(), 4.0f, OutFailures.UnsetInputs);
		SetModuleInput(InitParticle, TEXT("Module.Mesh Scale"),
			FNiagaraTypeDefinition::GetVec3Def(), FVector3f(MeshScale, MeshScale, 1.0f), OutFailures.UnsetInputs);

		// Scale and alpha over age. Both modules default to a curve driven by Normalized Age,
		// so the scalar factors here set the amplitude of that curve.
		SetModuleInput(ScaleMeshSize, TEXT("Module.Scale Factor"),
			FNiagaraTypeDefinition::GetVec3Def(), FVector3f(1.0f, 1.0f, 1.0f), OutFailures.UnsetInputs);
		SetModuleInput(ScaleColor, TEXT("Module.Scale Alpha"),
			FNiagaraTypeDefinition::GetFloatDef(), 1.0f, OutFailures.UnsetInputs);
		SetModuleInput(ScaleColor, TEXT("Module.Scale RGB"),
			FNiagaraTypeDefinition::GetVec3Def(), FVector3f(1.0f, 1.0f, 1.0f), OutFailures.UnsetInputs);

		// Exactly one renderer per emitter: the factory added none, so this mesh renderer is the
		// only one on the ground layers.
		UNiagaraMeshRendererProperties* Renderer = NewObject<UNiagaraMeshRendererProperties>(
			&Emitter, NAME_None, RF_Transactional);
		if (!Renderer)
		{
			return false;
		}
		// Written into the existing slot rather than appended. A fresh mesh renderer already carries
		// one empty entry in Meshes, so appending leaves slot 0 holding a null mesh — which draws
		// nothing — and shifts the plane to slot 1, where the OverrideMaterials entry below (indexed
		// by mesh slot) no longer lines up with it. That combination is invisible in the viewport even
		// though the emitter simulates and reports an enabled renderer.
		if (Renderer->Meshes.IsEmpty())
		{
			Renderer->Meshes.AddDefaulted();
		}
		else
		{
			Renderer->Meshes.SetNum(1);
		}
		FNiagaraMeshRendererMeshProperties& MeshProperties = Renderer->Meshes[0];
		MeshProperties.Mesh = GroundPlane;
		MeshProperties.Scale = FVector(MeshScale, MeshScale, 1.0f);
		// Ignore the camera so the plane stays flat on the ground.
		Renderer->FacingMode = ENiagaraMeshFacingMode::Default;
		Renderer->bOverrideMaterials = true;
		FNiagaraMeshMaterialOverride Override;
		Override.ExplicitMat = Instance;
		Renderer->OverrideMaterials.Add(Override);
		Emitter.AddRenderer(Renderer, Version);
		return true;
	};

	// Each ground layer is checked on its own so the report names the emitter that failed rather
	// than "a ground emitter", and so the second layer is never configured on top of a broken first.
	struct FGroundLayer
	{
		UNiagaraEmitter* Emitter;
		const TCHAR* UniqueName;
		UMaterialInstanceConstant* Instance;
		float MeshScale;
	};
	const FGroundLayer GroundLayers[] = {
		{ GlyphEmitter, TEXT("Glyph"), GlyphInstance, 2.0f },
		{ RingEmitter, TEXT("Ring"), RingInstance, 3.0f },
	};
	for (const FGroundLayer& Layer : GroundLayers)
	{
		FEssentialFailures Failures;
		if (!ConfigureGroundLayer(*Layer.Emitter, Layer.UniqueName, Layer.Instance, Layer.MeshScale, Failures))
		{
			Ledger.RollBack();
			OutResult = RecipeError(
				TEXT("EMITTER_CONFIGURE_FAILED"),
				FString::Printf(
					TEXT("Ground plane-mesh emitter %s could not be configured."),
					Layer.UniqueName));
			return false;
		}
		if (!Failures.IsEmpty())
		{
			Ledger.RollBack();
			OutResult = EssentialFailureError(Layer.UniqueName, Failures);
			return false;
		}
	}

	// Spark layer: finite lifetime, restrained spawn rate, upward velocity with gravity.
	{
		FEssentialFailures SparkFailures;
		SparkEmitter->SetUniqueEmitterName(TEXT("Sparks"));

		const FGuid Version = SparkEmitter->GetExposedVersion().VersionGuid;
		FVersionedNiagaraEmitterData* Data = SparkEmitter->GetEmitterData(Version);
		if (!Data)
		{
			Ledger.RollBack();
			OutResult = RecipeError(
				TEXT("EMITTER_CONFIGURE_FAILED"),
				TEXT("The spark emitter has no version data."));
			return false;
		}
		Data->bLocalSpace = true;
		Data->SimTarget = ENiagaraSimTarget::CPUSim;

		// The whole spark stack is essential: without SolveForces the velocity and gravity never
		// integrate, and without ParticleState the finite lifetime never kills a particle, so a
		// missing one of these is not a cosmetic downgrade of the fountain, it is the absence of it.
		const FPlacedModule EmitterState = AddModule(
			*SparkEmitter, Version, ENiagaraScriptUsage::EmitterUpdateScript, ModuleEmitterState,
			EModuleRequirement::Essential, SkippedModules, SparkFailures);
		const FPlacedModule SpawnRate = AddModule(
			*SparkEmitter, Version, ENiagaraScriptUsage::EmitterUpdateScript, ModuleSpawnRate,
			EModuleRequirement::Essential, SkippedModules, SparkFailures);
		const FPlacedModule InitParticle = AddModule(
			*SparkEmitter, Version, ENiagaraScriptUsage::ParticleSpawnScript, ModuleInitializeParticle,
			EModuleRequirement::Essential, SkippedModules, SparkFailures);
		// Without a location module every spark spawns at the emitter origin, which is the second
		// reason the centre read as one bright patch: the whole fountain was stacked on a single
		// point under the glyph. A torus at the ring radius puts them on the circle, where a magic
		// circle's sparks belong. Placed before AddVelocity so the launch direction is applied to a
		// particle that already has its position.
		//
		// Torus rather than cylinder: the cylinder module needs Module.Surface Only to produce a
		// shell instead of a filled disc, and that bool input binds through a conversion pin whose
		// storage size is not sizeof(FNiagaraBool), which trips a check() inside the engine's
		// FNiagaraStackFunctionInputBinder::SetValue. The torus is a ring band by construction, so
		// both radii are plain floats and no bool is involved.
		const FPlacedModule SparkLocation = AddModule(
			*SparkEmitter, Version, ENiagaraScriptUsage::ParticleSpawnScript, ModuleTorusLocation,
			EModuleRequirement::Essential, SkippedModules, SparkFailures);
		const FPlacedModule AddVelocity = AddModule(
			*SparkEmitter, Version, ENiagaraScriptUsage::ParticleSpawnScript, ModuleAddVelocity,
			EModuleRequirement::Essential, SkippedModules, SparkFailures);
		AddModule(
			*SparkEmitter, Version, ENiagaraScriptUsage::ParticleUpdateScript, ModuleGravityForce,
			EModuleRequirement::Essential, SkippedModules, SparkFailures);
		AddModule(
			*SparkEmitter, Version, ENiagaraScriptUsage::ParticleUpdateScript, ModuleSolveForces,
			EModuleRequirement::Essential, SkippedModules, SparkFailures);
		AddModule(
			*SparkEmitter, Version, ENiagaraScriptUsage::ParticleUpdateScript, ModuleParticleState,
			EModuleRequirement::Essential, SkippedModules, SparkFailures);
		// ScaleSpriteSize is deliberately NOT placed here. It multiplies Sprite Size by its shipped
		// uniform curve every update tick, and that curve is not normalised to 1: reading SpriteSize
		// back out of a sim cache showed the size arriving at the renderer as a fraction of whatever
		// Sprite Size was set to, tapering to 0 at death. That is what made the sparks read as a
		// faint smudge at the rim rather than as discrete points.
		//
		// Pre-multiplying Sprite Size to cancel the curve was tried and rejected: the factor is not
		// a constant that can be divided out. Two runs of the same asset measured a maximum of 5.53
		// and then 9.93 against the same authored input, because the curve is sampled per particle
		// over normalised age and the sampled maximum depends on how the live particle ages happen
		// to be distributed in the frame that gets captured. There is no single multiplier that
		// makes the on-screen size predictable.
		//
		// Flattening the curve in place is not available either: the module drives it through a
		// static switch mode plus a curve data interface, and its scalar inputs resolve through
		// conversion pins whose bound storage size differs from the declared type, which is the same
		// class of binder check() that Module.Gravity trips below - a fatal assert, not an error.
		//
		// So the module is omitted. Sprite Size then reaches the renderer exactly as authored, which
		// is both visible and predictable. The cost is that sparks no longer shrink as they age;
		// they hold their size for their 1.25s life and disappear. For a rim spark on a magic circle
		// that is an acceptable trade for actually being able to see them.

		// Timing: spark fountain on the same 4 second cadence as the ground layers. Loop behaviour
		// is left at the Emitter State module default; only the loop duration is set explicitly.
		SetModuleInput(EmitterState, TEXT("Module.Loop Duration"),
			FNiagaraTypeDefinition::GetFloatDef(), 4.0f, SparkFailures.UnsetInputs);
		SetModuleInput(SpawnRate, TEXT("Module.SpawnRate"),
			FNiagaraTypeDefinition::GetFloatDef(), 120.0f, SparkFailures.UnsetInputs);

		SetModuleInput(InitParticle, TEXT("Module.Lifetime"),
			FNiagaraTypeDefinition::GetFloatDef(), 1.25f, SparkFailures.UnsetInputs);
		// Module.Sprite Size does nothing on its own. InitializeParticle gates each of its outputs
		// behind a companion bool, and the module's own generated HLSL shows the branch:
		//
		//     if(Context.Map.Module.WriteSpriteSize)
		//         SpriteSize_IfResult = Context.Map.Module.SpriteSize;
		//     else
		//         SpriteSize_IfResult = Context.Map.Particles.SpriteSize;
		//
		// With the gate false the authored size is computed and then thrown away in favour of the
		// Particles.SpriteSize default of 10, which is exactly what a sim cache read back: a
		// constant 10.00 across every particle no matter what was written here. This gate is the
		// real reason the sparks were never visible - not the arc, and not the capture path.
		//
		// Writing the bool is safe despite Module.Gravity and CylinderLocation's Surface Only being
		// unwritable: this input is a plain bool feeding a NiagaraNodeIf, not a static switch (the
		// asset contains no ENiagaraStaticSwitchType at all), so it binds at sizeof(FNiagaraBool).
		// If that ever stops holding, the declared-size guard in SetModuleInput rejects the write and
		// reports it instead of tripping the engine's check().
		//
		// Colour and lifetime land correctly without touching their gates, so those default true;
		// only the size gate defaults false.
		SetModuleInput(InitParticle, TEXT("Module.Write SpriteSize"),
			FNiagaraTypeDefinition::GetBoolDef(), FNiagaraBool(true), SparkFailures.UnsetInputs);
		// 22 units is about a twelfth of the circle's 270 unit width: large enough to register as
		// individual points at a framing that fits the whole effect, small enough to still read as
		// a spark rather than a blob. With ScaleSpriteSize omitted above and the gate open, this is
		// the size that reaches the renderer verbatim.
		SetModuleInput(InitParticle, TEXT("Module.Sprite Size"),
			FNiagaraTypeDefinition::GetVec2Def(), FVector2f(22.0f, 22.0f), SparkFailures.UnsetInputs);
		// Colour above 1.0 so an additive sprite still separates from the lit ground plane rather
		// than washing into it.
		SetModuleInput(InitParticle, TEXT("Module.Color"),
			FNiagaraTypeDefinition::GetColorDef(), FLinearColor(1.2f, 2.4f, 3.0f, 1.0f), SparkFailures.UnsetInputs);

		// Spawn the sparks on the ring, not at the origin. The ground planes are the 100 unit
		// /Engine/BasicShapes/Plane at MeshScale 3, so the ring emitter spans 300 units and its
		// half-width is 150. The ring mask sits at UV radius 0.45 measured from the centre at 0.5,
		// so its world radius is (0.45 / 0.5) * 150 = 135: that is the torus large radius.
		SetModuleInput(SparkLocation, TEXT("Module.Large Radius"),
			FNiagaraTypeDefinition::GetFloatDef(), 135.0f, SparkFailures.UnsetInputs);
		// The tube radius is the width of the spawn band. Kept small so the sparks read as a crisp
		// line of emission at the rim rather than a cloud, and so none of them land over the glyph
		// and re-create the bright centre.
		SetModuleInput(SparkLocation, TEXT("Module.Handle Radius"),
			FNiagaraTypeDefinition::GetFloatDef(), 5.0f, SparkFailures.UnsetInputs);

		// AddVelocity was placed but never given a velocity, so the module was integrating zero and
		// the "fountain" was a static clump. Linear mode is this module's default, and it reads
		// Module.Velocity directly, so a straight upward vector is all that is required.
		//
		// The launch speed has to be solved against the gravity this emitter cannot change (see the
		// note below). Under a constant -980 the peak height is v^2 / (2 * 980), so the sparks only
		// clear v^2 / 1960 units before turning over. At 300 that is 46 units on a circle 270 units
		// across: the fountain was rendering as a hairline at the rim, and since nothing here
		// collides, the remaining second of life was spent falling through the floor.
		//
		// 700 puts the peak at 250 units, a little under the ring radius, so the plume reads as tall
		// as the circle is wide. Apex lands at 0.71s and the particle is still 109 units up when it
		// dies at 1.25s, so sparks expire mid-air instead of sinking through the ground plane.
		SetModuleInput(AddVelocity, TEXT("Module.Velocity"),
			FNiagaraTypeDefinition::GetVec3Def(), FVector3f(0.0f, 0.0f, 700.0f), SparkFailures.UnsetInputs);
		// GravityForce keeps its shipped default of world gravity, deliberately and not for lack of
		// trying: Module.Gravity cannot be written through the stack binder in 5.7.4. It reports
		// Vector3f both as the requested type and as the type the module declares, yet the binder
		// resolves it to a 24 byte (double-precision) vector, and
		// FNiagaraStackFunctionInputBinder::SetData then fails a check() on the size, which takes the
		// whole process down rather than returning an error. Established by bisection: removing this
		// one write is what turns the crash into a clean 7/7 run. The binder exposes no linkable way
		// to read the bound size up front (neither GetInputType nor GetData is NIAGARAEDITOR_API), so
		// there is no guard that can catch it, only avoidance. The arc is tuned through the launch
		// velocity below instead.

		// Exactly one renderer, and the sparks need it: the factory added none, so without this
		// there is a simulation nobody can see.
		UNiagaraSpriteRendererProperties* Renderer = NewObject<UNiagaraSpriteRendererProperties>(
			SparkEmitter, NAME_None, RF_Transactional);
		if (!Renderer)
		{
			Ledger.RollBack();
			OutResult = RecipeError(
				TEXT("EMITTER_CONFIGURE_FAILED"),
				TEXT("The spark emitter's sprite renderer could not be created."));
			return false;
		}
		// Sparks keep the engine default sprite material; no new material is introduced. It has to be
		// assigned explicitly: UNiagaraSpriteRendererProperties::Material defaults to null, and the
		// editor's DefaultSpriteRendererMaterial is only applied when a renderer is added through the
		// stack UI, not when one is constructed with NewObject. Left null, the renderer is enabled and
		// draws nothing.
		//
		// Checked rather than assumed when the sparks were reported invisible: DefaultSpriteMaterial
		// is already BLEND_Additive + MSM_Unlit with bUsedWithNiagaraSprites, so the blend mode was
		// never the problem. The fix was sprite size and an over-1.0 colour, set above.
		const FSoftObjectPath DefaultSpriteMaterialPath =
			GetDefault<UNiagaraEditorSettings>()->DefaultSpriteRendererMaterial;
		UMaterialInterface* SparkMaterial = Cast<UMaterialInterface>(DefaultSpriteMaterialPath.TryLoad());
		if (!SparkMaterial)
		{
			SparkMaterial = LoadObject<UMaterialInterface>(
				nullptr, TEXT("/Niagara/DefaultAssets/DefaultSpriteMaterial.DefaultSpriteMaterial"));
		}
		if (!SparkMaterial)
		{
			Ledger.RollBack();
			OutResult = RecipeError(
				TEXT("EMITTER_CONFIGURE_FAILED"),
				TEXT("The default Niagara sprite material could not be loaded for the spark renderer."));
			return false;
		}
		Renderer->Material = SparkMaterial;
		SparkEmitter->AddRenderer(Renderer, Version);

		if (!SparkFailures.IsEmpty())
		{
			Ledger.RollBack();
			OutResult = EssentialFailureError(TEXT("Sparks"), SparkFailures);
			return false;
		}
	}

	// --- System --------------------------------------------------------------------
	UNiagaraSystem* System = nullptr;
	{
		const FString PackageName = FolderPath / SystemName;
		UPackage* Package = CreatePackage(*PackageName);
		System = Package
			? NewObject<UNiagaraSystem>(Package, *SystemName, RF_Public | RF_Standalone | RF_Transactional)
			: nullptr;
		if (!System)
		{
			Ledger.RollBack();
			OutResult = RecipeError(
				TEXT("SYSTEM_CREATE_FAILED"),
				TEXT("The UNiagaraSystem could not be created."));
			return false;
		}
		Ledger.Track(System);
		// bCreateDefaultNodes = true so the system's own spawn/update scripts are valid.
		UNiagaraSystemFactoryNew::InitializeSystem(System, true);
		FAssetRegistryModule::AssetCreated(System);
	}

	struct FEmitterEntry { UNiagaraEmitter* Emitter; const TCHAR* Handle; };
	const FEmitterEntry EmitterEntries[] = {
		{ GlyphEmitter, TEXT("Glyph") },
		{ RingEmitter, TEXT("Ring") },
		{ SparkEmitter, TEXT("Sparks") },
	};
	TArray<FString> AttachedHandles;
	for (const FEmitterEntry& Entry : EmitterEntries)
	{
		const FGuid Version = Entry.Emitter->GetExposedVersion().VersionGuid;
		// FNiagaraEditorUtilities::AddEmitterToSystem, not UNiagaraSystem::AddEmitterHandle.
		// AddEmitterHandle only appends to the runtime EmitterHandles array; the System Overview
		// graph is separate editor-only data (UNiagaraSystemEditorData::SystemOverviewGraph) and
		// stays empty, so the emitters show in the timeline but no emitter node appears in the
		// overview. This is the same entry point the Niagara editor UI uses when an emitter is
		// dropped onto a system, so the handle and its overview node are created together.
		// bCreateCopy=true: the system owns exactly one copy of the source emitter asset, which
		// also avoids the nested duplicate (System.Glyph.Glyph_1) that the previous path produced.
		// NiagaraEditorUtilities.h:279.
		const FGuid HandleId = FNiagaraEditorUtilities::AddEmitterToSystem(
			*System, *Entry.Emitter, Version, /*bCreateCopy=*/true);
		if (!HandleId.IsValid())
		{
			Ledger.RollBack();
			OutResult = RecipeError(
				TEXT("EMITTER_ATTACH_FAILED"),
				FString::Printf(
					TEXT("FNiagaraEditorUtilities::AddEmitterToSystem rejected emitter %s. Niagara emitter attachment is unavailable in this editor build."),
					Entry.Handle));
			return false;
		}

		// AddEmitterToSystem takes no handle name, so it derives one from the source asset
		// (NE_<System>_Glyph and friends). The module inputs placed above bind through the
		// emitter namespaces Glyph/Ring/Sparks, so the handle is renamed to match. SetName takes
		// the owning system precisely because it is the editor's rename path: it fixes up the
		// dependent parameter names rather than just overwriting the label.
		// NiagaraEmitterHandle.h:59.
		FNiagaraEmitterHandle* Handle = System->GetEmitterHandles().FindByPredicate(
			[&HandleId](const FNiagaraEmitterHandle& Candidate)
			{
				return Candidate.GetId() == HandleId;
			});
		if (!Handle)
		{
			Ledger.RollBack();
			OutResult = RecipeError(
				TEXT("EMITTER_ATTACH_FAILED"),
				FString::Printf(
					TEXT("Emitter %s was added but its handle could not be resolved for naming."),
					Entry.Handle));
			return false;
		}
		if (Handle->GetName() != FName(Entry.Handle))
		{
			Handle->SetName(FName(Entry.Handle), *System);
		}

		// Postcondition, checked rather than assumed: SetName can decline the requested name and
		// substitute a uniqued variant when it collides with an existing handle. Every module input
		// placed above is addressed through the emitter namespace (Constants.Glyph.EmitterState.*),
		// so a silently different handle name means those bindings resolve against a namespace that
		// no longer exists. That failure is invisible at compile time and shows up only as an
		// emitter which simulates nothing, so it is rejected here instead of being shipped.
		if (Handle->GetName() != FName(Entry.Handle))
		{
			const FString ActualName = Handle->GetName().ToString();
			Ledger.RollBack();
			OutResult = RecipeError(
				TEXT("EMITTER_RENAME_FAILED"),
				FString::Printf(
					TEXT("Emitter handle could not be named %s: it is named %s instead. Module inputs bind through the emitter namespace, so the mismatched name would leave that emitter's stack unresolved."),
					Entry.Handle, *ActualName));
			return false;
		}
		AttachedHandles.Add(Entry.Handle);
	}

	// Structural postconditions on the assembled system, before any compile or save. These restate
	// the two defects this recipe path is meant to avoid, so a regression fails here rather than
	// producing an asset that has to be inspected by hand to notice.
	{
		const TArray<FNiagaraEmitterHandle>& Handles = System->GetEmitterHandles();
		if (Handles.Num() != UE_ARRAY_COUNT(EmitterEntries))
		{
			Ledger.RollBack();
			OutResult = RecipeError(
				TEXT("EMITTER_STRUCTURE_INVALID"),
				FString::Printf(
					TEXT("Expected %d emitter handles, found %d. A duplicate or missing handle would render as a wrong emitter count in the System Overview."),
					static_cast<int32>(UE_ARRAY_COUNT(EmitterEntries)), Handles.Num()));
			return false;
		}
		for (const FEmitterEntry& Entry : EmitterEntries)
		{
			int32 Matches = 0;
			for (const FNiagaraEmitterHandle& Candidate : Handles)
			{
				if (Candidate.GetName() == FName(Entry.Handle))
				{
					++Matches;
				}
			}
			if (Matches != 1)
			{
				Ledger.RollBack();
				OutResult = RecipeError(
					TEXT("EMITTER_STRUCTURE_INVALID"),
					FString::Printf(
						TEXT("Expected exactly one emitter handle named %s, found %d."),
						Entry.Handle, Matches));
				return false;
			}
		}
	}

	// The overview graph is the check that actually distinguishes this path from the previous one.
	// UNiagaraSystem::AddEmitterHandle appends to the runtime EmitterHandles array and nothing else,
	// so the emitters appeared in the timeline while the System Overview stayed empty. The editor
	// data holding that graph is a separate UObject (NiagaraSystemEditorData.h:167), so it is read
	// back here rather than assumed to have been updated.
	int32 OverviewSystemNodes = 0;
	int32 OverviewEmitterNodes = 0;
	{
		const UNiagaraSystemEditorData* SystemEditorData =
			Cast<UNiagaraSystemEditorData>(System->GetEditorData());
		if (!SystemEditorData)
		{
			Ledger.RollBack();
			OutResult = RecipeError(
				TEXT("OVERVIEW_GRAPH_INVALID"),
				TEXT("The system has no UNiagaraSystemEditorData, so the System Overview graph cannot exist."));
			return false;
		}
		const UEdGraph* OverviewGraph = SystemEditorData->GetSystemOverviewGraph();
		if (!OverviewGraph)
		{
			Ledger.RollBack();
			OutResult = RecipeError(
				TEXT("OVERVIEW_GRAPH_INVALID"),
				TEXT("The system editor data has no System Overview graph."));
			return false;
		}

		// A node with no emitter handle guid is the system node; the rest are emitter nodes
		// (NiagaraOverviewNode.h:16-17, the two Initialize overloads).
		for (const UEdGraphNode* Node : OverviewGraph->Nodes)
		{
			const UNiagaraOverviewNode* OverviewNode = Cast<UNiagaraOverviewNode>(Node);
			if (!OverviewNode)
			{
				continue;
			}
			if (OverviewNode->GetEmitterHandleGuid().IsValid())
			{
				++OverviewEmitterNodes;
			}
			else
			{
				++OverviewSystemNodes;
			}
		}

		const int32 ExpectedEmitterNodes = static_cast<int32>(UE_ARRAY_COUNT(EmitterEntries));
		if (OverviewSystemNodes != 1 || OverviewEmitterNodes != ExpectedEmitterNodes)
		{
			Ledger.RollBack();
			OutResult = RecipeError(
				TEXT("OVERVIEW_GRAPH_INVALID"),
				FString::Printf(
					TEXT("System Overview graph holds %d system node(s) and %d emitter node(s); expected 1 and %d. Emitters would appear in the timeline but not in the overview."),
					OverviewSystemNodes, OverviewEmitterNodes, ExpectedEmitterNodes));
			return false;
		}
	}

	// --- Exposed user parameters ---------------------------------------------------
	// Added through FNiagaraParameterStore::SetParameterData with bAdd=true
	// (NiagaraParameterStore.h:607, NIAGARA_API) rather than
	// FNiagaraUserRedirectionParameterStore::AddParameter: that override is declared without
	// NIAGARA_API (NiagaraUserRedirectionParameterStore.h:75), so a direct call risks an
	// unresolved external against the installed build. SetParameterData is exported on the base,
	// reaches the redirection store's AddParameter through the vtable, and seeds the default value
	// in the same call.
	TArray<FString> ExposedParameters;
	{
		FNiagaraUserRedirectionParameterStore& Store = System->GetExposedParameters();

		auto AddUserParam = [&Store, &ExposedParameters](
			const TCHAR* Name, const FNiagaraTypeDefinition& Type, const void* Data)
		{
			const FNiagaraVariable Variable(Type, FName(Name));
			if (Store.SetParameterData(static_cast<const uint8*>(Data), Variable, /*bAdd=*/true))
			{
				ExposedParameters.Add(Name);
			}
		};

		const FLinearColor DefaultTint(0.35f, 0.75f, 1.0f, 1.0f);
		const float DefaultIntensity = 5.0f;
		const float DefaultScale = 1.0f;
		const float DefaultSparkSpawnRate = 120.0f;

		AddUserParam(TEXT("User.CircleTint"), FNiagaraTypeDefinition::GetColorDef(), &DefaultTint);
		AddUserParam(TEXT("User.CircleIntensity"), FNiagaraTypeDefinition::GetFloatDef(), &DefaultIntensity);
		AddUserParam(TEXT("User.CircleScale"), FNiagaraTypeDefinition::GetFloatDef(), &DefaultScale);
		AddUserParam(TEXT("User.SparkSpawnRate"), FNiagaraTypeDefinition::GetFloatDef(), &DefaultSparkSpawnRate);
	}

	// --- Compile and read back -----------------------------------------------------
	System->PostEditChange();
	const bool bCompileRequested = System->RequestCompile(false, nullptr, nullptr);
	System->WaitForCompilationComplete(false, false);
	const bool bHasOutstandingCompiles = System->HasOutstandingCompilationRequests(false);

	bool bSaved = false;
	if (bSaveAssets)
	{
		TArray<UPackage*> PackagesToSave = Ledger.Packages;
		bSaved = UEditorLoadingAndSavingUtils::SavePackages(PackagesToSave, false);
		if (!bSaved)
		{
			Ledger.RollBack();
			OutResult = RecipeError(
				TEXT("SAVE_FAILED"),
				TEXT("Newly created assets were rolled back because their packages could not be saved."));
			return false;
		}
	}

	TArray<TSharedPtr<FJsonValue>> CreatedPaths;
	for (const FString& Name : PlannedNames)
	{
		CreatedPaths.Add(MakeShared<FJsonValueString>(
			FString::Printf(TEXT("%s.%s"), *(FolderPath / Name), *Name)));
	}
	TArray<TSharedPtr<FJsonValue>> SkippedValues;
	for (const FString& Skipped : SkippedModules)
	{
		SkippedValues.Add(MakeShared<FJsonValueString>(Skipped));
	}
	TArray<TSharedPtr<FJsonValue>> UnsetInputValues;
	for (const FString& Unset : UnsetInputs)
	{
		UnsetInputValues.Add(MakeShared<FJsonValueString>(Unset));
	}
	TArray<TSharedPtr<FJsonValue>> ExposedValues;
	for (const FString& Param : ExposedParameters)
	{
		ExposedValues.Add(MakeShared<FJsonValueString>(Param));
	}
	TArray<TSharedPtr<FJsonValue>> HandleValues;
	for (const FString& Handle : AttachedHandles)
	{
		HandleValues.Add(MakeShared<FJsonValueString>(Handle));
	}

	OutResult = MakeShared<FJsonObject>();
	OutResult->SetBoolField(TEXT("success"), true);
	OutResult->SetStringField(TEXT("system_path"),
		FString::Printf(TEXT("%s.%s"), *(FolderPath / SystemName), *SystemName));
	OutResult->SetArrayField(TEXT("created_assets"), CreatedPaths);
	OutResult->SetArrayField(TEXT("emitter_handles"), HandleValues);
	// Reported so a caller can see the overview graph was populated without opening the asset.
	OutResult->SetNumberField(TEXT("overview_system_nodes"), OverviewSystemNodes);
	OutResult->SetNumberField(TEXT("overview_emitter_nodes"), OverviewEmitterNodes);
	OutResult->SetArrayField(TEXT("exposed_parameters"), ExposedValues);
	OutResult->SetArrayField(TEXT("skipped_modules"), SkippedValues);
	OutResult->SetArrayField(TEXT("unset_module_inputs"), UnsetInputValues);
	// Stated on every success, not only when something went wrong. The glyph layer draws an
	// analytic disc from the procedural material above, not an authored glyph texture, so the
	// result says so in machine-readable form: a caller reading success alone must not conclude
	// this matches the tutorial's finished look.
	OutResult->SetBoolField(TEXT("placeholder_glyph"), true);
	OutResult->SetBoolField(TEXT("tutorial_parity"), false);
	OutResult->SetStringField(
		TEXT("placeholder_note"),
		TEXT("The glyph layer is a procedural placeholder disc, not the tutorial's authored glyph artwork. Replace the *_GlyphPlaceholder material instance's texture input in a later step to reach tutorial parity."));
	OutResult->SetBoolField(TEXT("compile_requested"), bCompileRequested);
	OutResult->SetBoolField(TEXT("compile_outstanding"), bHasOutstandingCompiles);
	OutResult->SetBoolField(TEXT("saved"), bSaved);
	OutResult->SetBoolField(TEXT("overwrite_requested"), bOverwriteExisting);
	return true;
}
