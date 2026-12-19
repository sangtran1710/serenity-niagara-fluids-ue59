/**
 * Production coverage for the compact set of Material expressions used to shape particle VFX.
 * Assets are created in memory, never saved, and discarded after each test.
 */

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAbs.h"
#include "Materials/MaterialExpressionAppendVector.h"
#include "Materials/MaterialExpressionClamp.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionDepthFade.h"
#include "Materials/MaterialExpressionDivide.h"
#include "Materials/MaterialExpressionFrac.h"
#include "Materials/MaterialExpressionLength.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionMaterialFunctionCall.h"
#include "Materials/MaterialExpressionOneMinus.h"
#include "Materials/MaterialExpressionParticleRandom.h"
#include "Materials/MaterialExpressionParticleRelativeTime.h"
#include "Materials/MaterialExpressionPower.h"
#include "Materials/MaterialExpressionRotator.h"
#include "Materials/MaterialExpressionSphereMask.h"
#include "Materials/MaterialExpressionSubtract.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "VFXForgeMaterialEditCommitter.h"
#include "VFXForgeMaterialEditSessionStore.h"
#include "VFXForgeMaterialEditValidator.h"
#include "VFXForgeMaterialInspection.h"
#include "VFXForgeMaterialOperationModel.h"

namespace
{
struct FCoreVfxMaterialFixture
{
	UPackage* Package = nullptr;
	UMaterial* Material = nullptr;
	FString ObjectPath;
	FString ScratchFolder;

	FCoreVfxMaterialFixture()
	{
		const FString Unique = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		ScratchFolder = FString::Printf(TEXT("/Game/VFXForge/Tests/CoreMaterialScratch_%s"), *Unique);
		Package = CreatePackage(*(ScratchFolder / TEXT("M_CoreVfxProbe")));
		if (!Package)
		{
			return;
		}
		Package->MarkAsFullyLoaded();
		Material = NewObject<UMaterial>(
			Package, TEXT("M_CoreVfxProbe"), RF_Public | RF_Standalone | RF_Transactional);
		if (!Material)
		{
			return;
		}
		Material->BlendMode = BLEND_Additive;
		Material->SetShadingModel(MSM_Unlit);
		Material->SetUsageByFlag(MATUSAGE_NiagaraSprites, true);
		Material->PostEditChange();
		ObjectPath = Material->GetPathName();
	}

	~FCoreVfxMaterialFixture()
	{
		if (Package)
		{
			Package->SetDirtyFlag(false);
			Package->ClearFlags(RF_Public | RF_Standalone);
		}
		if (Material)
		{
			Material->ClearFlags(RF_Public | RF_Standalone);
		}
		CollectGarbage(RF_NoFlags);

		FString Directory;
		if (!ScratchFolder.IsEmpty()
			&& FPackageName::TryConvertLongPackageNameToFilename(ScratchFolder / TEXT(""), Directory)
			&& IFileManager::Get().DirectoryExists(*Directory))
		{
			IFileManager::Get().DeleteDirectory(*Directory, false, true);
		}
	}

	bool IsValid() const { return Package && Material && !ObjectPath.IsEmpty(); }
};

FVFXForgeMaterialStagedOperation AddNode(
	const FString& Alias,
	const FString& Type,
	const TSharedPtr<FJsonObject>& Properties = nullptr)
{
	FVFXForgeMaterialStagedOperation Operation;
	Operation.Type = EVFXForgeMaterialStagedOperationType::AddExpression;
	Operation.NodeAlias = Alias;
	Operation.ExpressionType = Type;
	Operation.Properties = Properties.IsValid() ? Properties : MakeShared<FJsonObject>();
	return Operation;
}

FVFXForgeMaterialStagedOperation Connect(
	const FString& Source,
	const FString& Target,
	const FString& InputName)
{
	FVFXForgeMaterialStagedOperation Operation;
	Operation.Type = EVFXForgeMaterialStagedOperationType::ConnectExpressions;
	Operation.SourceRef = TEXT("alias:") + Source;
	Operation.OutputIndex = 0;
	Operation.TargetRef = TEXT("alias:") + Target;
	Operation.TargetInputName = InputName;
	return Operation;
}

FVFXForgeMaterialStagedOperation ConnectOutput(const FString& Source)
{
	FVFXForgeMaterialStagedOperation Operation;
	Operation.Type = EVFXForgeMaterialStagedOperationType::ConnectMaterialOutput;
	Operation.SourceRef = TEXT("alias:") + Source;
	Operation.OutputIndex = 0;
	Operation.MaterialInput = TEXT("EmissiveColor");
	return Operation;
}

template <typename TExpression>
TExpression* FindExpression(UMaterial& Material)
{
	for (UMaterialExpression* Expression : Material.GetExpressionCollection().Expressions)
	{
		if (TExpression* Match = Cast<TExpression>(Expression))
		{
			return Match;
		}
	}
	return nullptr;
}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialCoreVfxMetadataTest,
	"VFXForge.Material.CoreVfxExpressions.MetadataAndValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialCoreVfxMetadataTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	for (const TPair<FString, UClass*>& Expected : {
		TPair<FString, UClass*>(TEXT("Lerp"), UMaterialExpressionLinearInterpolate::StaticClass()),
		TPair<FString, UClass*>(TEXT("Clamp"), UMaterialExpressionClamp::StaticClass()),
		TPair<FString, UClass*>(TEXT("Power"), UMaterialExpressionPower::StaticClass()),
		TPair<FString, UClass*>(TEXT("OneMinus"), UMaterialExpressionOneMinus::StaticClass()),
		TPair<FString, UClass*>(TEXT("ComponentMask"), UMaterialExpressionComponentMask::StaticClass()),
		TPair<FString, UClass*>(TEXT("AppendVector"), UMaterialExpressionAppendVector::StaticClass()),
		TPair<FString, UClass*>(TEXT("DepthFade"), UMaterialExpressionDepthFade::StaticClass()),
		TPair<FString, UClass*>(TEXT("ParticleRelativeTime"), UMaterialExpressionParticleRelativeTime::StaticClass()),
		TPair<FString, UClass*>(TEXT("ParticleRandom"), UMaterialExpressionParticleRandom::StaticClass()),
		TPair<FString, UClass*>(TEXT("Subtract"), UMaterialExpressionSubtract::StaticClass()),
		TPair<FString, UClass*>(TEXT("Divide"), UMaterialExpressionDivide::StaticClass()),
		TPair<FString, UClass*>(TEXT("Abs"), UMaterialExpressionAbs::StaticClass()),
		TPair<FString, UClass*>(TEXT("Length"), UMaterialExpressionLength::StaticClass()),
		TPair<FString, UClass*>(TEXT("Frac"), UMaterialExpressionFrac::StaticClass()),
		TPair<FString, UClass*>(TEXT("Rotator"), UMaterialExpressionRotator::StaticClass()),
		TPair<FString, UClass*>(TEXT("SphereMask"), UMaterialExpressionSphereMask::StaticClass()),
		TPair<FString, UClass*>(TEXT("RadialGradient"), UMaterialExpressionMaterialFunctionCall::StaticClass()),
		TPair<FString, UClass*>(TEXT("RadialGradientExponential"), UMaterialExpressionMaterialFunctionCall::StaticClass()) })
	{
		TestTrue(Expected.Key + TEXT(" is allowlisted"),
			FVFXForgeMaterialOperationModel::GetSupportedExpressionTypes().Contains(Expected.Key));
		TestEqual(Expected.Key + TEXT(" resolves to the engine class"),
			FVFXForgeMaterialOperationModel::ResolveExpressionClass(Expected.Key), Expected.Value);
		TestTrue(Expected.Key + TEXT(" exposes an output"),
			FVFXForgeMaterialOperationModel::GetSemanticOutputCount(Expected.Key) > 0);
	}

	FString Error;
	TSharedRef<FJsonObject> Mask = MakeShared<FJsonObject>();
	Mask->SetBoolField(TEXT("r"), true);
	TestTrue(TEXT("ComponentMask accepts a selected channel"),
		FVFXForgeMaterialOperationModel::ValidateExpressionProperties(TEXT("ComponentMask"), Mask, Error));

	Error.Reset();
	TestFalse(TEXT("ComponentMask rejects an empty channel selection"),
		FVFXForgeMaterialOperationModel::ValidateExpressionProperties(
			TEXT("ComponentMask"), MakeShared<FJsonObject>(), Error));

	TSharedRef<FJsonObject> Clamp = MakeShared<FJsonObject>();
	Clamp->SetNumberField(TEXT("min_default"), 2.0);
	Clamp->SetNumberField(TEXT("max_default"), 1.0);
	Error.Reset();
	TestFalse(TEXT("Clamp rejects inverted default bounds"),
		FVFXForgeMaterialOperationModel::ValidateExpressionProperties(TEXT("Clamp"), Clamp, Error));

	TSharedRef<FJsonObject> Fade = MakeShared<FJsonObject>();
	Fade->SetNumberField(TEXT("fade_distance_default"), 0.0);
	Error.Reset();
	TestFalse(TEXT("DepthFade rejects a non-positive default distance"),
		FVFXForgeMaterialOperationModel::ValidateExpressionProperties(TEXT("DepthFade"), Fade, Error));

	for (const FString& Propertyless : {
		FString(TEXT("OneMinus")), FString(TEXT("AppendVector")),
		FString(TEXT("ParticleRelativeTime")), FString(TEXT("ParticleRandom")),
		FString(TEXT("Abs")), FString(TEXT("Length")), FString(TEXT("Frac")),
		FString(TEXT("RadialGradient")), FString(TEXT("RadialGradientExponential")) })
	{
		Error.Reset();
		TestTrue(Propertyless + TEXT(" accepts an empty property object"),
			FVFXForgeMaterialOperationModel::ValidateExpressionProperties(
				Propertyless, MakeShared<FJsonObject>(), Error));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialCoreVfxCommitTest,
	"VFXForge.Material.CoreVfxExpressions.CommitGraph",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialCoreVfxCommitTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FCoreVfxMaterialFixture Fixture;
	if (!TestTrue(TEXT("The core VFX material fixture was created"), Fixture.IsValid()))
	{
		return false;
	}

	TSharedRef<FJsonObject> Power = MakeShared<FJsonObject>();
	Power->SetNumberField(TEXT("const_exponent"), 1.75);
	TSharedRef<FJsonObject> Clamp = MakeShared<FJsonObject>();
	Clamp->SetNumberField(TEXT("min_default"), 0.05);
	Clamp->SetNumberField(TEXT("max_default"), 0.95);
	Clamp->SetStringField(TEXT("clamp_mode"), TEXT("Clamp"));
	TSharedRef<FJsonObject> Mask = MakeShared<FJsonObject>();
	Mask->SetBoolField(TEXT("r"), true);
	Mask->SetBoolField(TEXT("g"), false);
	Mask->SetBoolField(TEXT("b"), false);
	Mask->SetBoolField(TEXT("a"), false);
	TSharedRef<FJsonObject> Fade = MakeShared<FJsonObject>();
	Fade->SetNumberField(TEXT("opacity_default"), 1.0);
	Fade->SetNumberField(TEXT("fade_distance_default"), 64.0);

	FVFXForgeMaterialEditSession Session;
	Session.TargetAssetPath = Fixture.ObjectPath;
	Session.BaselineFingerprint = FVFXForgeMaterialInspection::BuildGraphFingerprint(*Fixture.Material);
	Session.StagedOperations = {
		AddNode(TEXT("Age"), TEXT("ParticleRelativeTime")),
		AddNode(TEXT("Variation"), TEXT("ParticleRandom")),
		AddNode(TEXT("InverseAge"), TEXT("OneMinus")),
		AddNode(TEXT("ShapedAge"), TEXT("Power"), Power),
		AddNode(TEXT("SafeAge"), TEXT("Clamp"), Clamp),
		AddNode(TEXT("Pair"), TEXT("AppendVector")),
		AddNode(TEXT("Red"), TEXT("ComponentMask"), Mask),
		AddNode(TEXT("Blend"), TEXT("Lerp")),
		AddNode(TEXT("SoftIntersection"), TEXT("DepthFade"), Fade),
		Connect(TEXT("Age"), TEXT("InverseAge"), TEXT("Input")),
		Connect(TEXT("InverseAge"), TEXT("ShapedAge"), TEXT("Base")),
		Connect(TEXT("ShapedAge"), TEXT("SafeAge"), TEXT("Input")),
		Connect(TEXT("SafeAge"), TEXT("Pair"), TEXT("A")),
		Connect(TEXT("Variation"), TEXT("Pair"), TEXT("B")),
		Connect(TEXT("Pair"), TEXT("Red"), TEXT("Input")),
		Connect(TEXT("Red"), TEXT("Blend"), TEXT("A")),
		Connect(TEXT("Variation"), TEXT("Blend"), TEXT("B")),
		Connect(TEXT("SafeAge"), TEXT("Blend"), TEXT("Alpha")),
		Connect(TEXT("Blend"), TEXT("SoftIntersection"), TEXT("Opacity")),
		ConnectOutput(TEXT("SoftIntersection"))
	};

	TSharedPtr<FJsonObject> Validation;
	if (!TestTrue(TEXT("The core VFX graph validates"),
		FVFXForgeMaterialEditValidator::Validate(Session, Validation)))
	{
		return false;
	}
	bool bValid = false;
	Validation->TryGetBoolField(TEXT("valid"), bValid);
	if (!TestTrue(TEXT("The core VFX graph has no validation errors"), bValid))
	{
		return false;
	}

	TSharedPtr<FJsonObject> Result;
	if (!TestTrue(TEXT("The core VFX graph commits and compiles"),
		FVFXForgeMaterialEditCommitter::Commit(Session, false, Result)))
	{
		FString ErrorCode, ErrorMessage;
		if (Result.IsValid())
		{
			Result->TryGetStringField(TEXT("error_code"), ErrorCode);
			Result->TryGetStringField(TEXT("error_message"), ErrorMessage);
		}
		AddError(FString::Printf(TEXT("Commit failed: %s: %s"), *ErrorCode, *ErrorMessage));
		return false;
	}

	UMaterialExpressionPower* WrittenPower = FindExpression<UMaterialExpressionPower>(*Fixture.Material);
	UMaterialExpressionClamp* WrittenClamp = FindExpression<UMaterialExpressionClamp>(*Fixture.Material);
	UMaterialExpressionComponentMask* WrittenMask = FindExpression<UMaterialExpressionComponentMask>(*Fixture.Material);
	UMaterialExpressionDepthFade* WrittenFade = FindExpression<UMaterialExpressionDepthFade>(*Fixture.Material);
	TestNotNull(TEXT("Power exists"), WrittenPower);
	TestNotNull(TEXT("Clamp exists"), WrittenClamp);
	TestNotNull(TEXT("ComponentMask exists"), WrittenMask);
	TestNotNull(TEXT("DepthFade exists"), WrittenFade);
	if (WrittenPower) TestEqual(TEXT("Power exponent persisted"), WrittenPower->ConstExponent, 1.75f);
	if (WrittenClamp)
	{
		TestEqual(TEXT("Clamp min persisted"), WrittenClamp->MinDefault, 0.05f);
		TestEqual(TEXT("Clamp max persisted"), WrittenClamp->MaxDefault, 0.95f);
		TestEqual(TEXT("Clamp mode persisted"), static_cast<int32>(WrittenClamp->ClampMode), static_cast<int32>(CMODE_Clamp));
	}
	if (WrittenMask)
	{
		TestTrue(TEXT("ComponentMask R persisted"), WrittenMask->R != 0);
		TestFalse(TEXT("ComponentMask G persisted"), WrittenMask->G != 0);
	}
	if (WrittenFade) TestEqual(TEXT("DepthFade distance persisted"), WrittenFade->FadeDistanceDefault, 64.0f);

	const FExpressionInput* Emissive = Fixture.Material->GetExpressionInputForProperty(MP_EmissiveColor);
	TestTrue(TEXT("The committed graph drives EmissiveColor through DepthFade"),
		Emissive && Cast<UMaterialExpressionDepthFade>(Emissive->Expression) != nullptr);
	bool bSaved = true;
	Result->TryGetBoolField(TEXT("saved"), bSaved);
	TestFalse(TEXT("The scratch material was not saved"), bSaved);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialProductionMathCommitTest,
	"VFXForge.Material.CoreVfxExpressions.ProductionMathCommit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialProductionMathCommitTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FCoreVfxMaterialFixture Fixture;
	if (!TestTrue(TEXT("The production-math fixture was created"), Fixture.IsValid()))
	{
		return false;
	}

	TSharedRef<FJsonObject> Subtract = MakeShared<FJsonObject>();
	Subtract->SetNumberField(TEXT("const_b"), 0.5);
	TSharedRef<FJsonObject> Divide = MakeShared<FJsonObject>();
	Divide->SetNumberField(TEXT("const_b"), 0.25);
	TSharedRef<FJsonObject> Rotator = MakeShared<FJsonObject>();
	Rotator->SetNumberField(TEXT("center_x"), 0.5);
	Rotator->SetNumberField(TEXT("center_y"), 0.5);
	Rotator->SetNumberField(TEXT("speed"), 0.125);
	Rotator->SetNumberField(TEXT("const_coordinate"), 0);
	TSharedRef<FJsonObject> SphereMask = MakeShared<FJsonObject>();
	SphereMask->SetNumberField(TEXT("radius"), 0.35);
	SphereMask->SetNumberField(TEXT("hardness_percent"), 82.0);

	FVFXForgeMaterialEditSession Session;
	Session.TargetAssetPath = Fixture.ObjectPath;
	Session.BaselineFingerprint = FVFXForgeMaterialInspection::BuildGraphFingerprint(*Fixture.Material);
	Session.StagedOperations = {
		AddNode(TEXT("UV"), TEXT("TextureCoordinate")),
		AddNode(TEXT("RotatedUV"), TEXT("Rotator"), Rotator),
		AddNode(TEXT("Radius"), TEXT("Length")),
		AddNode(TEXT("Centered"), TEXT("Subtract"), Subtract),
		AddNode(TEXT("Normalized"), TEXT("Divide"), Divide),
		AddNode(TEXT("Magnitude"), TEXT("Abs")),
		AddNode(TEXT("Wrapped"), TEXT("Frac")),
		AddNode(TEXT("Mask"), TEXT("SphereMask"), SphereMask),
		AddNode(TEXT("Radial"), TEXT("RadialGradient")),
		AddNode(TEXT("RadialExp"), TEXT("RadialGradientExponential")),
		Connect(TEXT("UV"), TEXT("RotatedUV"), TEXT("Coordinate")),
		Connect(TEXT("RotatedUV"), TEXT("Radius"), TEXT("Input")),
		Connect(TEXT("Radius"), TEXT("Centered"), TEXT("A")),
		Connect(TEXT("Centered"), TEXT("Normalized"), TEXT("A")),
		Connect(TEXT("Normalized"), TEXT("Magnitude"), TEXT("Input")),
		Connect(TEXT("Magnitude"), TEXT("Wrapped"), TEXT("Input")),
		Connect(TEXT("Wrapped"), TEXT("Mask"), TEXT("A")),
		Connect(TEXT("Centered"), TEXT("Mask"), TEXT("B")),
		ConnectOutput(TEXT("Mask"))
	};

	TSharedPtr<FJsonObject> Validation;
	if (!TestTrue(TEXT("The production-math graph validates"),
		FVFXForgeMaterialEditValidator::Validate(Session, Validation)))
	{
		return false;
	}
	bool bValid = false;
	Validation->TryGetBoolField(TEXT("valid"), bValid);
	if (!TestTrue(TEXT("The production-math graph has no validation errors"), bValid))
	{
		const TArray<TSharedPtr<FJsonValue>>* Errors = nullptr;
		if (Validation->TryGetArrayField(TEXT("errors"), Errors) && Errors)
		{
			for (const TSharedPtr<FJsonValue>& Error : *Errors)
			{
				FString Message;
				if (Error.IsValid() && Error->TryGetString(Message))
				{
					AddError(Message);
				}
			}
		}
		return false;
	}

	TSharedPtr<FJsonObject> Result;
	if (!TestTrue(TEXT("The production-math graph commits and compiles"),
		FVFXForgeMaterialEditCommitter::Commit(Session, false, Result)))
	{
		return false;
	}

	UMaterialExpressionSubtract* WrittenSubtract = FindExpression<UMaterialExpressionSubtract>(*Fixture.Material);
	UMaterialExpressionDivide* WrittenDivide = FindExpression<UMaterialExpressionDivide>(*Fixture.Material);
	UMaterialExpressionRotator* WrittenRotator = FindExpression<UMaterialExpressionRotator>(*Fixture.Material);
	UMaterialExpressionSphereMask* WrittenMask = FindExpression<UMaterialExpressionSphereMask>(*Fixture.Material);
	TestNotNull(TEXT("Subtract exists"), WrittenSubtract);
	TestNotNull(TEXT("Divide exists"), WrittenDivide);
	TestNotNull(TEXT("Rotator exists"), WrittenRotator);
	TestNotNull(TEXT("SphereMask exists"), WrittenMask);
	if (WrittenSubtract) TestEqual(TEXT("Subtract ConstB persisted"), WrittenSubtract->ConstB, 0.5f);
	if (WrittenDivide) TestEqual(TEXT("Divide ConstB persisted"), WrittenDivide->ConstB, 0.25f);
	if (WrittenRotator) TestEqual(TEXT("Rotator speed persisted"), WrittenRotator->Speed, 0.125f);
	if (WrittenMask) TestEqual(TEXT("SphereMask hardness persisted"), WrittenMask->HardnessPercent, 82.0f);

	int32 FunctionCallCount = 0;
	for (UMaterialExpression* Expression : Fixture.Material->GetExpressionCollection().Expressions)
	{
		if (UMaterialExpressionMaterialFunctionCall* FunctionCall = Cast<UMaterialExpressionMaterialFunctionCall>(Expression))
		{
			FunctionCallCount++;
			TestNotNull(TEXT("The radial semantic node has a material function"), FunctionCall->MaterialFunction.Get());
		}
	}
	TestEqual(TEXT("Both allowlisted radial function nodes were created"), FunctionCallCount, 2);
	return true;
}
