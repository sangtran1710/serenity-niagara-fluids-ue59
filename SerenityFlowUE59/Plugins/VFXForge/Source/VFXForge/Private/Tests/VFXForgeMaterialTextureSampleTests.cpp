/**
 * VFXForge Material TextureSample Tests
 *
 * Covers the TextureSample entry in the Material expression allowlist:
 *   - the allowlist / schema / output-count metadata agrees with the engine class,
 *   - property shape validation accepts a well-formed request and rejects malformed ones,
 *   - validate_material_edit reports an unresolvable texture_path as TEXTURE_NOT_FOUND,
 *   - a commit actually produces a UMaterialExpressionTextureSample with Texture and
 *     SamplerType applied, wired through Coordinates into a Material output,
 *   - the pre-existing VectorParameter output count did not regress when the count
 *     started being read off the class default object.
 *
 * Nothing is saved: every fixture material lives in an in-memory /Game/ package that the
 * destructor unroots, and the scratch directory is removed if anything did reach disk.
 */

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/Texture.h"
#include "HAL/FileManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpression.h"
#include "Materials/MaterialExpressionTextureSample.h"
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
/**
 * A stock engine texture, used so the tests never have to author a UTexture. It is a plain
 * sRGB colour texture, which makes SAMPLERTYPE_Color the auto-detected sampler type.
 */
const TCHAR* const ProbeTexturePath = TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture");

/** An empty /Game/ Material in an in-memory package, ready to stage edits against. */
struct FTextureSampleFixture
{
	UPackage* Package = nullptr;
	UMaterial* Material = nullptr;
	FString MaterialObjectPath;
	FString ScratchFolder;

	FTextureSampleFixture()
	{
		const FString Unique = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		// A /Game/ folder rather than /Temp/, because the committer refuses anything outside /Game/.
		// Nothing is saved, so this exists in memory only.
		ScratchFolder = FString::Printf(TEXT("/Game/VFXForge/Tests/TextureSampleScratch_%s"), *Unique);

		Package = CreatePackage(*(ScratchFolder / TEXT("M_TextureSampleProbe")));
		if (!Package)
		{
			return;
		}
		Package->MarkAsFullyLoaded();

		Material = NewObject<UMaterial>(
			Package, TEXT("M_TextureSampleProbe"), RF_Public | RF_Standalone | RF_Transactional);
		if (!Material)
		{
			return;
		}
		MaterialObjectPath = Material->GetPathName();
	}

	~FTextureSampleFixture()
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

		FString ScratchDirectory;
		if (!ScratchFolder.IsEmpty()
			&& FPackageName::TryConvertLongPackageNameToFilename(ScratchFolder / TEXT(""), ScratchDirectory)
			&& IFileManager::Get().DirectoryExists(*ScratchDirectory))
		{
			IFileManager::Get().DeleteDirectory(*ScratchDirectory, /*RequireExists=*/false, /*Tree=*/true);
		}
	}

	bool IsValid() const
	{
		return Package && Material && !MaterialObjectPath.IsEmpty();
	}
};

TSharedRef<FJsonObject> MakeTextureSampleProperties(const FString& TexturePath, const FString& SamplerType)
{
	TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>();
	Properties->SetStringField(TEXT("texture_path"), TexturePath);
	if (!SamplerType.IsEmpty())
	{
		Properties->SetStringField(TEXT("sampler_type"), SamplerType);
	}
	return Properties;
}

FVFXForgeMaterialStagedOperation MakeAddOperation(
	const FString& Alias,
	const FString& ExpressionType,
	const TSharedPtr<FJsonObject>& Properties)
{
	FVFXForgeMaterialStagedOperation Operation;
	Operation.Type = EVFXForgeMaterialStagedOperationType::AddExpression;
	Operation.NodeAlias = Alias;
	Operation.ExpressionType = ExpressionType;
	Operation.Properties = Properties.IsValid() ? Properties : MakeShared<FJsonObject>();
	return Operation;
}

FVFXForgeMaterialStagedOperation MakeConnectOutputOperation(
	const FString& SourceAlias,
	const int32 OutputIndex,
	const FString& MaterialInput)
{
	FVFXForgeMaterialStagedOperation Operation;
	Operation.Type = EVFXForgeMaterialStagedOperationType::ConnectMaterialOutput;
	Operation.SourceRef = TEXT("alias:") + SourceAlias;
	Operation.OutputIndex = OutputIndex;
	Operation.MaterialInput = MaterialInput;
	return Operation;
}

/** Collects the error codes reported by the validator so a test can assert on one. */
TArray<FString> GatherErrorCodes(const TSharedPtr<FJsonObject>& Validation)
{
	TArray<FString> Codes;
	const TArray<TSharedPtr<FJsonValue>>* Errors = nullptr;
	if (!Validation.IsValid() || !Validation->TryGetArrayField(TEXT("errors"), Errors) || !Errors)
	{
		return Codes;
	}
	for (const TSharedPtr<FJsonValue>& ErrorValue : *Errors)
	{
		const TSharedPtr<FJsonObject>* ErrorObject = nullptr;
		if (!ErrorValue.IsValid() || !ErrorValue->TryGetObject(ErrorObject) || !ErrorObject || !ErrorObject->IsValid())
		{
			continue;
		}
		FString Code;
		(*ErrorObject)->TryGetStringField(TEXT("code"), Code);
		Codes.Add(Code);
	}
	return Codes;
}

UMaterialExpressionTextureSample* FindTextureSample(UMaterial& Material)
{
	for (UMaterialExpression* Expression : Material.GetExpressionCollection().Expressions)
	{
		if (UMaterialExpressionTextureSample* Sample = Cast<UMaterialExpressionTextureSample>(Expression))
		{
			return Sample;
		}
	}
	return nullptr;
}
}

// =============================================================================
// Allowlist metadata
// =============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeTextureSampleMetadataTest,
	"VFXForge.Material.TextureSample_Allowlist_Metadata",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeTextureSampleMetadataTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	TestTrue(
		TEXT("TextureSample is in the supported expression allowlist"),
		FVFXForgeMaterialOperationModel::GetSupportedExpressionTypes().Contains(TEXT("TextureSample")));
	TestTrue(
		TEXT("TextureSample is reported as supported"),
		FVFXForgeMaterialOperationModel::IsSupportedExpressionType(TEXT("TextureSample")));
	TestEqual(
		TEXT("TextureSample resolves to UMaterialExpressionTextureSample"),
		FVFXForgeMaterialOperationModel::ResolveExpressionClass(TEXT("TextureSample")),
		UMaterialExpressionTextureSample::StaticClass());
	TestNull(
		TEXT("An unknown expression type resolves to no class"),
		FVFXForgeMaterialOperationModel::ResolveExpressionClass(TEXT("NotARealExpression")));

	// TextureSample exposes RGB plus the four single-channel outputs. Asserting > 1 rather than == 5
	// keeps the test honest: the count is read from the engine CDO, and pinning an exact number here
	// would just duplicate the engine's declaration in a second place.
	const int32 TextureSampleOutputs = FVFXForgeMaterialOperationModel::GetSemanticOutputCount(TEXT("TextureSample"));
	TestTrue(
		FString::Printf(TEXT("TextureSample reports multiple outputs (got %d)"), TextureSampleOutputs),
		TextureSampleOutputs > 1);

	// VectorParameter's count used to be a hardcoded 5, which was one short: the engine declares
	// RGB, R, G, B, A and RGBA. Reading from the CDO fixed that off-by-one, so a staged VectorParameter
	// can now legitimately be connected from output_index 5. Pinned here because the previous value was
	// wrong by hand, and a silent revert to 5 would start rejecting a valid connection again.
	TestEqual(
		TEXT("VectorParameter reports all 6 engine outputs"),
		FVFXForgeMaterialOperationModel::GetSemanticOutputCount(TEXT("VectorParameter")),
		6);
	TestEqual(
		TEXT("A single-output node still reports 1"),
		FVFXForgeMaterialOperationModel::GetSemanticOutputCount(TEXT("Multiply")),
		1);
	TestEqual(
		TEXT("An unsupported type reports 0 outputs"),
		FVFXForgeMaterialOperationModel::GetSemanticOutputCount(TEXT("NotARealExpression")),
		0);

	// Sampler-type names must round-trip through the resolver, otherwise the schema enum would
	// advertise values the committer then rejects.
	for (const FString& SamplerTypeName : FVFXForgeMaterialOperationModel::GetSupportedSamplerTypes())
	{
		EMaterialSamplerType SamplerType = SAMPLERTYPE_Color;
		TestTrue(
			FString::Printf(TEXT("sampler_type %s resolves"), *SamplerTypeName),
			FVFXForgeMaterialOperationModel::ResolveSamplerType(SamplerTypeName, SamplerType));
	}
	EMaterialSamplerType Unused = SAMPLERTYPE_Color;
	TestFalse(
		TEXT("An unknown sampler_type does not resolve"),
		FVFXForgeMaterialOperationModel::ResolveSamplerType(TEXT("VirtualColor"), Unused));

	return true;
}

// =============================================================================
// Property shape validation
// =============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeTextureSamplePropertyValidationTest,
	"VFXForge.Material.TextureSample_Property_Validation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeTextureSamplePropertyValidationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FString Error;

	// ---- accepted: required texture_path only ----
	Error.Reset();
	TestTrue(
		TEXT("texture_path alone is accepted"),
		FVFXForgeMaterialOperationModel::ValidateExpressionProperties(
			TEXT("TextureSample"), MakeTextureSampleProperties(ProbeTexturePath, FString()), Error));

	// ---- accepted: explicit sampler_type and const_coordinate ----
	{
		TSharedRef<FJsonObject> Properties = MakeTextureSampleProperties(ProbeTexturePath, TEXT("LinearColor"));
		Properties->SetNumberField(TEXT("const_coordinate"), 1);
		Error.Reset();
		TestTrue(
			TEXT("sampler_type and const_coordinate are accepted"),
			FVFXForgeMaterialOperationModel::ValidateExpressionProperties(TEXT("TextureSample"), Properties, Error));
	}

	// ---- rejected: missing texture_path ----
	{
		TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>();
		Error.Reset();
		TestFalse(
			TEXT("Missing texture_path is rejected"),
			FVFXForgeMaterialOperationModel::ValidateExpressionProperties(TEXT("TextureSample"), Properties, Error));
		TestFalse(TEXT("Missing texture_path reports an error message"), Error.IsEmpty());
	}

	// ---- rejected: empty texture_path ----
	{
		Error.Reset();
		TestFalse(
			TEXT("Empty texture_path is rejected"),
			FVFXForgeMaterialOperationModel::ValidateExpressionProperties(
				TEXT("TextureSample"), MakeTextureSampleProperties(FString(), FString()), Error));
	}

	// ---- rejected: unsupported sampler_type ----
	{
		Error.Reset();
		TestFalse(
			TEXT("A virtual sampler_type is rejected"),
			FVFXForgeMaterialOperationModel::ValidateExpressionProperties(
				TEXT("TextureSample"), MakeTextureSampleProperties(ProbeTexturePath, TEXT("VirtualColor")), Error));
	}

	// ---- rejected: const_coordinate out of range ----
	{
		TSharedRef<FJsonObject> Properties = MakeTextureSampleProperties(ProbeTexturePath, FString());
		Properties->SetNumberField(TEXT("const_coordinate"), 9);
		Error.Reset();
		TestFalse(
			TEXT("const_coordinate above 7 is rejected"),
			FVFXForgeMaterialOperationModel::ValidateExpressionProperties(TEXT("TextureSample"), Properties, Error));
	}

	// ---- rejected: property outside the allowlist ----
	{
		TSharedRef<FJsonObject> Properties = MakeTextureSampleProperties(ProbeTexturePath, FString());
		Properties->SetStringField(TEXT("mip_value_mode"), TEXT("Derivative"));
		Error.Reset();
		TestFalse(
			TEXT("An unlisted property is rejected"),
			FVFXForgeMaterialOperationModel::ValidateExpressionProperties(TEXT("TextureSample"), Properties, Error));
	}

	// ---- texture resolution ----
	{
		UTexture* Texture = nullptr;
		Error.Reset();
		TestTrue(
			TEXT("A stock engine texture resolves"),
			FVFXForgeMaterialOperationModel::ResolveTexture(ProbeTexturePath, Texture, Error));
		TestNotNull(TEXT("Resolved texture is non-null"), Texture);

		Texture = nullptr;
		Error.Reset();
		TestFalse(
			TEXT("A non-existent texture_path does not resolve"),
			FVFXForgeMaterialOperationModel::ResolveTexture(
				TEXT("/Game/DoesNotExist/T_Missing.T_Missing"), Texture, Error));
		TestNull(TEXT("Failed resolution yields no texture"), Texture);
		TestFalse(TEXT("Failed resolution reports an error message"), Error.IsEmpty());

		// A UMaterial is not a UTexture: the type mismatch must be caught rather than cast blindly.
		Texture = nullptr;
		Error.Reset();
		TestFalse(
			TEXT("A non-texture asset does not resolve as a texture"),
			FVFXForgeMaterialOperationModel::ResolveTexture(
				TEXT("/Engine/EngineMaterials/DefaultMaterial.DefaultMaterial"), Texture, Error));
	}

	return true;
}

// =============================================================================
// Validator reports an unresolvable texture before commit
// =============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeTextureSampleMissingTextureTest,
	"VFXForge.Material.TextureSample_Missing_Texture_Reported_By_Validate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeTextureSampleMissingTextureTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FTextureSampleFixture Fixture;
	if (!Fixture.IsValid())
	{
		AddError(TEXT("The scratch Material fixture could not be created."));
		return false;
	}

	FVFXForgeMaterialEditSession Session;
	Session.Id = TEXT("test-session-missing-texture");
	Session.TargetAssetPath = Fixture.MaterialObjectPath;
	Session.BaselineFingerprint = FVFXForgeMaterialInspection::BuildGraphFingerprint(*Fixture.Material);
	Session.StagedOperations.Add(MakeAddOperation(
		TEXT("Sampler"),
		TEXT("TextureSample"),
		MakeTextureSampleProperties(TEXT("/Game/DoesNotExist/T_Missing.T_Missing"), FString())));
	Session.StagedOperations.Add(MakeConnectOutputOperation(TEXT("Sampler"), 0, TEXT("EmissiveColor")));

	TSharedPtr<FJsonObject> Validation;
	const bool bValidateRan = FVFXForgeMaterialEditValidator::Validate(Session, Validation);
	TestTrue(TEXT("Validation runs against the scratch Material"), bValidateRan);

	bool bValid = true;
	if (Validation.IsValid())
	{
		Validation->TryGetBoolField(TEXT("valid"), bValid);
	}
	TestFalse(TEXT("A session with an unresolvable texture_path is not valid"), bValid);
	TestTrue(
		TEXT("The validator reports TEXTURE_NOT_FOUND"),
		GatherErrorCodes(Validation).Contains(TEXT("TEXTURE_NOT_FOUND")));

	// Nothing should have been added to the graph by validation.
	TestEqual(
		TEXT("Validation does not mutate the Material graph"),
		Fixture.Material->GetExpressionCollection().Expressions.Num(),
		0);

	return true;
}

// =============================================================================
// Commit produces a working TextureSample node
// =============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeTextureSampleCommitTest,
	"VFXForge.Material.TextureSample_Commit_Applies_Texture",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeTextureSampleCommitTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FTextureSampleFixture Fixture;
	if (!Fixture.IsValid())
	{
		AddError(TEXT("The scratch Material fixture could not be created."));
		return false;
	}

	UTexture* ExpectedTexture = nullptr;
	FString ResolveError;
	if (!FVFXForgeMaterialOperationModel::ResolveTexture(ProbeTexturePath, ExpectedTexture, ResolveError))
	{
		AddError(FString::Printf(TEXT("The probe texture could not be loaded: %s"), *ResolveError));
		return false;
	}

	// TextureCoordinate -> TextureSample.Coordinates -> EmissiveColor. This is the smallest graph that
	// exercises both the new node and its one allowlisted input pin.
	TSharedRef<FJsonObject> CoordinateProperties = MakeShared<FJsonObject>();
	CoordinateProperties->SetNumberField(TEXT("u_tiling"), 2.0);
	CoordinateProperties->SetNumberField(TEXT("v_tiling"), 2.0);

	FVFXForgeMaterialStagedOperation ConnectCoordinates;
	ConnectCoordinates.Type = EVFXForgeMaterialStagedOperationType::ConnectExpressions;
	ConnectCoordinates.SourceRef = TEXT("alias:UV");
	ConnectCoordinates.OutputIndex = 0;
	ConnectCoordinates.TargetRef = TEXT("alias:Sampler");
	ConnectCoordinates.TargetInputName = TEXT("Coordinates");

	FVFXForgeMaterialEditSession Session;
	Session.Id = TEXT("test-session-texture-commit");
	Session.TargetAssetPath = Fixture.MaterialObjectPath;
	Session.BaselineFingerprint = FVFXForgeMaterialInspection::BuildGraphFingerprint(*Fixture.Material);
	Session.StagedOperations.Add(MakeAddOperation(TEXT("UV"), TEXT("TextureCoordinate"), CoordinateProperties));
	Session.StagedOperations.Add(MakeAddOperation(
		TEXT("Sampler"),
		TEXT("TextureSample"),
		MakeTextureSampleProperties(ProbeTexturePath, TEXT("Color"))));
	Session.StagedOperations.Add(ConnectCoordinates);
	Session.StagedOperations.Add(MakeConnectOutputOperation(TEXT("Sampler"), 0, TEXT("EmissiveColor")));

	// The staged plan must validate first, including the Coordinates pin on the new node type.
	TSharedPtr<FJsonObject> Validation;
	FVFXForgeMaterialEditValidator::Validate(Session, Validation);
	bool bValid = false;
	if (Validation.IsValid())
	{
		Validation->TryGetBoolField(TEXT("valid"), bValid);
	}
	if (!bValid)
	{
		AddError(FString::Printf(
			TEXT("The staged TextureSample plan did not validate. Errors: %s"),
			*FString::Join(GatherErrorCodes(Validation), TEXT(", "))));
		return false;
	}

	TSharedPtr<FJsonObject> CommitResult;
	const bool bCommitted = FVFXForgeMaterialEditCommitter::Commit(Session, /*bSaveAsset=*/false, CommitResult);
	if (!bCommitted)
	{
		FString ErrorCode;
		FString ErrorMessage;
		if (CommitResult.IsValid())
		{
			CommitResult->TryGetStringField(TEXT("error_code"), ErrorCode);
			CommitResult->TryGetStringField(TEXT("error_message"), ErrorMessage);
		}
		AddError(FString::Printf(TEXT("Commit failed: %s - %s"), *ErrorCode, *ErrorMessage));
		return false;
	}

	bool bSaved = true;
	CommitResult->TryGetBoolField(TEXT("saved"), bSaved);
	TestFalse(TEXT("save_asset=false does not save the package"), bSaved);

	UMaterialExpressionTextureSample* Sample = FindTextureSample(*Fixture.Material);
	if (!Sample)
	{
		AddError(TEXT("No UMaterialExpressionTextureSample was created by the commit."));
		return false;
	}
	TestEqual(TEXT("The committed node references the requested texture"), Sample->Texture.Get(), ExpectedTexture);
	TestEqual(
		TEXT("The committed node uses the requested sampler type"),
		static_cast<int32>(Sample->SamplerType.GetValue()),
		static_cast<int32>(SAMPLERTYPE_Color));
	TestNotNull(TEXT("The Coordinates pin is connected"), Sample->Coordinates.Expression);

	const FExpressionInput* EmissiveInput = Fixture.Material->GetExpressionInputForProperty(MP_EmissiveColor);
	TestTrue(
		TEXT("EmissiveColor is driven by the TextureSample"),
		EmissiveInput && EmissiveInput->Expression == Sample);

	return true;
}

// =============================================================================
// Sampler type is auto-detected when omitted
// =============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeTextureSampleAutoSamplerTest,
	"VFXForge.Material.TextureSample_Auto_Sampler_Type",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeTextureSampleAutoSamplerTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FTextureSampleFixture Fixture;
	if (!Fixture.IsValid())
	{
		AddError(TEXT("The scratch Material fixture could not be created."));
		return false;
	}

	FVFXForgeMaterialEditSession Session;
	Session.Id = TEXT("test-session-auto-sampler");
	Session.TargetAssetPath = Fixture.MaterialObjectPath;
	Session.BaselineFingerprint = FVFXForgeMaterialInspection::BuildGraphFingerprint(*Fixture.Material);
	// No sampler_type: the committer must ask the engine what this texture wants.
	Session.StagedOperations.Add(MakeAddOperation(
		TEXT("Sampler"),
		TEXT("TextureSample"),
		MakeTextureSampleProperties(ProbeTexturePath, FString())));
	Session.StagedOperations.Add(MakeConnectOutputOperation(TEXT("Sampler"), 0, TEXT("BaseColor")));

	TSharedPtr<FJsonObject> CommitResult;
	if (!FVFXForgeMaterialEditCommitter::Commit(Session, /*bSaveAsset=*/false, CommitResult))
	{
		FString ErrorCode;
		FString ErrorMessage;
		if (CommitResult.IsValid())
		{
			CommitResult->TryGetStringField(TEXT("error_code"), ErrorCode);
			CommitResult->TryGetStringField(TEXT("error_message"), ErrorMessage);
		}
		AddError(FString::Printf(TEXT("Commit failed: %s - %s"), *ErrorCode, *ErrorMessage));
		return false;
	}

	UMaterialExpressionTextureSample* Sample = FindTextureSample(*Fixture.Material);
	if (!Sample)
	{
		AddError(TEXT("No UMaterialExpressionTextureSample was created by the commit."));
		return false;
	}

	// Whatever the engine picks, it must be a sampler type this toolset is willing to name back to the
	// caller -- an auto-detected type outside the allowlist would be unreadable in tool output.
	bool bSamplerTypeIsNamed = false;
	for (const FString& SamplerTypeName : FVFXForgeMaterialOperationModel::GetSupportedSamplerTypes())
	{
		EMaterialSamplerType Candidate = SAMPLERTYPE_Color;
		if (FVFXForgeMaterialOperationModel::ResolveSamplerType(SamplerTypeName, Candidate)
			&& Candidate == Sample->SamplerType.GetValue())
		{
			bSamplerTypeIsNamed = true;
			break;
		}
	}
	TestTrue(
		FString::Printf(
			TEXT("The auto-detected sampler type (%d) is one of the allowlisted names"),
			static_cast<int32>(Sample->SamplerType.GetValue())),
		bSamplerTypeIsNamed);

	return true;
}
