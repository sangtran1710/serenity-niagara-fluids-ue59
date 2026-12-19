/**
 * Production coverage for the three particle-facing Material expressions VFXForge authors directly:
 * ParticleSubUV, ParticleColor and DynamicParameter. Every asset stays in memory and is discarded.
 */

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionDynamicParameter.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionParticleColor.h"
#include "Materials/MaterialExpressionParticleSubUV.h"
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
const TCHAR* const ProbeTexturePath = TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture");

struct FParticleMaterialFixture
{
	UPackage* Package = nullptr;
	UMaterial* Material = nullptr;
	FString ObjectPath;
	FString ScratchFolder;

	FParticleMaterialFixture()
	{
		const FString Unique = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		ScratchFolder = FString::Printf(TEXT("/Game/VFXForge/Tests/ParticleMaterialScratch_%s"), *Unique);
		Package = CreatePackage(*(ScratchFolder / TEXT("M_ParticleProbe")));
		if (!Package)
		{
			return;
		}
		Package->MarkAsFullyLoaded();
		Material = NewObject<UMaterial>(
			Package, TEXT("M_ParticleProbe"), RF_Public | RF_Standalone | RF_Transactional);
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

	~FParticleMaterialFixture()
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

TSharedRef<FJsonObject> MakeColor(const double R, const double G, const double B, const double A)
{
	TSharedRef<FJsonObject> Value = MakeShared<FJsonObject>();
	Value->SetNumberField(TEXT("r"), R);
	Value->SetNumberField(TEXT("g"), G);
	Value->SetNumberField(TEXT("b"), B);
	Value->SetNumberField(TEXT("a"), A);
	return Value;
}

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
	const int32 OutputIndex,
	const FString& Target,
	const FString& InputName)
{
	FVFXForgeMaterialStagedOperation Operation;
	Operation.Type = EVFXForgeMaterialStagedOperationType::ConnectExpressions;
	Operation.SourceRef = TEXT("alias:") + Source;
	Operation.OutputIndex = OutputIndex;
	Operation.TargetRef = TEXT("alias:") + Target;
	Operation.TargetInputName = InputName;
	return Operation;
}

FVFXForgeMaterialStagedOperation ConnectOutput(
	const FString& Source,
	const int32 OutputIndex,
	const FString& MaterialInput)
{
	FVFXForgeMaterialStagedOperation Operation;
	Operation.Type = EVFXForgeMaterialStagedOperationType::ConnectMaterialOutput;
	Operation.SourceRef = TEXT("alias:") + Source;
	Operation.OutputIndex = OutputIndex;
	Operation.MaterialInput = MaterialInput;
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
	FVFXForgeMaterialParticleExpressionMetadataTest,
	"VFXForge.Material.ParticleExpressions.MetadataAndValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialParticleExpressionMetadataTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	for (const TPair<FString, UClass*>& Expected : {
		TPair<FString, UClass*>(TEXT("ParticleSubUV"), UMaterialExpressionParticleSubUV::StaticClass()),
		TPair<FString, UClass*>(TEXT("ParticleColor"), UMaterialExpressionParticleColor::StaticClass()),
		TPair<FString, UClass*>(TEXT("DynamicParameter"), UMaterialExpressionDynamicParameter::StaticClass()) })
	{
		TestTrue(FString::Printf(TEXT("%s is allowlisted"), *Expected.Key),
			FVFXForgeMaterialOperationModel::GetSupportedExpressionTypes().Contains(Expected.Key));
		TestEqual(FString::Printf(TEXT("%s resolves to its engine class"), *Expected.Key),
			FVFXForgeMaterialOperationModel::ResolveExpressionClass(Expected.Key), Expected.Value);
		TestTrue(FString::Printf(TEXT("%s reports at least one output"), *Expected.Key),
			FVFXForgeMaterialOperationModel::GetSemanticOutputCount(Expected.Key) > 0);
	}

	FString Error;
	TestTrue(TEXT("ParticleColor accepts an empty property object"),
		FVFXForgeMaterialOperationModel::ValidateExpressionProperties(
			TEXT("ParticleColor"), MakeShared<FJsonObject>(), Error));

	TSharedRef<FJsonObject> SubUV = MakeShared<FJsonObject>();
	SubUV->SetStringField(TEXT("texture_path"), ProbeTexturePath);
	SubUV->SetStringField(TEXT("sampler_type"), TEXT("Color"));
	SubUV->SetBoolField(TEXT("blend"), true);
	Error.Reset();
	TestTrue(FString::Printf(TEXT("ParticleSubUV properties validate: %s"), *Error),
		FVFXForgeMaterialOperationModel::ValidateExpressionProperties(TEXT("ParticleSubUV"), SubUV, Error));

	TSharedRef<FJsonObject> Dynamic = MakeShared<FJsonObject>();
	Dynamic->SetNumberField(TEXT("parameter_index"), 2);
	Dynamic->SetArrayField(TEXT("channel_names"), {
		MakeShared<FJsonValueString>(TEXT("Intensity")),
		MakeShared<FJsonValueString>(TEXT("Erosion")),
		MakeShared<FJsonValueString>(TEXT("Distortion")),
		MakeShared<FJsonValueString>(TEXT("Phase")) });
	Dynamic->SetObjectField(TEXT("default_value"), MakeColor(1.0, 0.5, 0.25, 0.75));
	Error.Reset();
	TestTrue(FString::Printf(TEXT("DynamicParameter properties validate: %s"), *Error),
		FVFXForgeMaterialOperationModel::ValidateExpressionProperties(TEXT("DynamicParameter"), Dynamic, Error));

	Dynamic->SetNumberField(TEXT("parameter_index"), 4);
	Error.Reset();
	TestFalse(TEXT("DynamicParameter rejects parameter_index outside 0-3"),
		FVFXForgeMaterialOperationModel::ValidateExpressionProperties(TEXT("DynamicParameter"), Dynamic, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialParticleExpressionCommitTest,
	"VFXForge.Material.ParticleExpressions.CommitGraph",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialParticleExpressionCommitTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FParticleMaterialFixture Fixture;
	if (!TestTrue(TEXT("The particle material fixture was created"), Fixture.IsValid()))
	{
		return false;
	}

	TSharedRef<FJsonObject> SubUV = MakeShared<FJsonObject>();
	SubUV->SetStringField(TEXT("texture_path"), ProbeTexturePath);
	SubUV->SetStringField(TEXT("sampler_type"), TEXT("Color"));
	SubUV->SetBoolField(TEXT("blend"), false);

	TSharedRef<FJsonObject> Dynamic = MakeShared<FJsonObject>();
	Dynamic->SetNumberField(TEXT("parameter_index"), 1);
	Dynamic->SetArrayField(TEXT("channel_names"), {
		MakeShared<FJsonValueString>(TEXT("Intensity")),
		MakeShared<FJsonValueString>(TEXT("Erosion")),
		MakeShared<FJsonValueString>(TEXT("Distortion")),
		MakeShared<FJsonValueString>(TEXT("Phase")) });
	Dynamic->SetObjectField(TEXT("default_value"), MakeColor(0.8, 0.7, 0.6, 0.5));

	FVFXForgeMaterialEditSession Session;
	Session.TargetAssetPath = Fixture.ObjectPath;
	Session.BaselineFingerprint = FVFXForgeMaterialInspection::BuildGraphFingerprint(*Fixture.Material);
	Session.StagedOperations = {
		AddNode(TEXT("Flipbook"), TEXT("ParticleSubUV"), SubUV),
		AddNode(TEXT("Tint"), TEXT("ParticleColor")),
		AddNode(TEXT("Runtime"), TEXT("DynamicParameter"), Dynamic),
		AddNode(TEXT("Tinted"), TEXT("Multiply")),
		AddNode(TEXT("Controlled"), TEXT("Multiply")),
		Connect(TEXT("Flipbook"), 0, TEXT("Tinted"), TEXT("A")),
		Connect(TEXT("Tint"), 0, TEXT("Tinted"), TEXT("B")),
		Connect(TEXT("Tinted"), 0, TEXT("Controlled"), TEXT("A")),
		Connect(TEXT("Runtime"), 0, TEXT("Controlled"), TEXT("B")),
		ConnectOutput(TEXT("Controlled"), 0, TEXT("EmissiveColor"))
	};

	TSharedPtr<FJsonObject> Validation;
	if (!TestTrue(TEXT("The particle graph validates"),
		FVFXForgeMaterialEditValidator::Validate(Session, Validation)))
	{
		return false;
	}
	bool bValid = false;
	Validation->TryGetBoolField(TEXT("valid"), bValid);
	if (!TestTrue(TEXT("The particle graph has no validation errors"), bValid))
	{
		return false;
	}

	TSharedPtr<FJsonObject> Result;
	if (!TestTrue(TEXT("The particle graph commits and compiles"),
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

	UMaterialExpressionParticleSubUV* WrittenSubUV =
		FindExpression<UMaterialExpressionParticleSubUV>(*Fixture.Material);
	UMaterialExpressionParticleColor* WrittenColor =
		FindExpression<UMaterialExpressionParticleColor>(*Fixture.Material);
	UMaterialExpressionDynamicParameter* WrittenDynamic =
		FindExpression<UMaterialExpressionDynamicParameter>(*Fixture.Material);
	TestNotNull(TEXT("ParticleSubUV exists in the committed graph"), WrittenSubUV);
	TestNotNull(TEXT("ParticleColor exists in the committed graph"), WrittenColor);
	TestNotNull(TEXT("DynamicParameter exists in the committed graph"), WrittenDynamic);

	if (WrittenSubUV)
	{
		TestNotNull(TEXT("ParticleSubUV owns the requested texture"), WrittenSubUV->Texture.Get());
		TestFalse(TEXT("ParticleSubUV blend=false persisted"), WrittenSubUV->bBlend != 0);
	}
	if (WrittenDynamic)
	{
		TestEqual(TEXT("DynamicParameter index persisted"), WrittenDynamic->ParameterIndex, 1u);
		TestEqual(TEXT("DynamicParameter has four channel names"), WrittenDynamic->ParamNames.Num(), 4);
		if (WrittenDynamic->ParamNames.Num() == 4)
		{
			TestEqual(TEXT("DynamicParameter first channel name persisted"),
				WrittenDynamic->ParamNames[0], FString(TEXT("Intensity")));
		}
		TestTrue(TEXT("DynamicParameter default persisted"),
			WrittenDynamic->DefaultValue.Equals(FLinearColor(0.8f, 0.7f, 0.6f, 0.5f), 0.0001f));
	}

	const FExpressionInput* Emissive = Fixture.Material->GetExpressionInputForProperty(MP_EmissiveColor);
	TestTrue(TEXT("The committed graph drives EmissiveColor"),
		Emissive && Cast<UMaterialExpressionMultiply>(Emissive->Expression) != nullptr);
	bool bSaved = true;
	Result->TryGetBoolField(TEXT("saved"), bSaved);
	TestFalse(TEXT("The scratch material was not saved"), bSaved);
	return true;
}
