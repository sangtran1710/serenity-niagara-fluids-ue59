#if WITH_DEV_AUTOMATION_TESTS

#include "AssetRegistry/AssetRegistryModule.h"
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "VFXForgeToolRegistry.h"
#include "VFXForgeVFXAssetsToolset.h"

namespace VFXForgeVFXAssetsTests
{
bool IsSuccess(const TSharedPtr<FJsonObject>& Result)
{
	bool bSuccess = false;
	return Result.IsValid() && Result->TryGetBoolField(TEXT("success"), bSuccess) && bSuccess;
}

FString GetErrorCode(const TSharedPtr<FJsonObject>& Result)
{
	FString Code;
	if (Result.IsValid()) Result->TryGetStringField(TEXT("error_code"), Code);
	return Code;
}

TSharedRef<FJsonObject> FindTool(const TSharedRef<FJsonObject>& Manifest, const FString& ToolName)
{
	const TArray<TSharedPtr<FJsonValue>>* Toolsets = nullptr;
	if (!Manifest->TryGetArrayField(TEXT("toolsets"), Toolsets) || !Toolsets) return MakeShared<FJsonObject>();
	for (const TSharedPtr<FJsonValue>& ToolsetValue : *Toolsets)
	{
		const TSharedPtr<FJsonObject>* Toolset = nullptr;
		if (!ToolsetValue.IsValid() || !ToolsetValue->TryGetObject(Toolset) || !Toolset || !Toolset->IsValid()) continue;
		FString Name;
		if (!(*Toolset)->TryGetStringField(TEXT("name"), Name) || Name != TEXT("VFXAssets")) continue;
		const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
		if (!(*Toolset)->TryGetArrayField(TEXT("tools"), Tools) || !Tools) continue;
		for (const TSharedPtr<FJsonValue>& ToolValue : *Tools)
		{
			const TSharedPtr<FJsonObject>* Tool = nullptr;
			if (!ToolValue.IsValid() || !ToolValue->TryGetObject(Tool) || !Tool || !Tool->IsValid()) continue;
			FString Candidate;
			if ((*Tool)->TryGetStringField(TEXT("name"), Candidate) && Candidate == ToolName) return (*Tool).ToSharedRef();
		}
	}
	return MakeShared<FJsonObject>();
}

struct FFixture
{
	FString SourceDirectory;
	FString SourcePath;
	FString ArchivePath;
	FString Destination;
	FString ReportPath;
	TWeakObjectPtr<UObject> ImportedAsset;

	FFixture()
	{
		const FString Id = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		SourceDirectory = FPaths::ProjectDir() / TEXT("SourceAssets/VFXForgeTests") / Id;
		SourcePath = SourceDirectory / TEXT("T_TestFlipbook.png");
		ArchivePath = SourceDirectory / TEXT("Archive.zip");
		Destination = FString::Printf(TEXT("/Game/VFXForge/Tests/AssetsScratch_%s/T_TestFlipbook"), *Id);
		IFileManager::Get().MakeDirectory(*SourceDirectory, true);

		FImage Image(4, 4, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		TArrayView64<FColor> Pixels = Image.AsBGRA8();
		for (int32 Index = 0; Index < Pixels.Num(); ++Index)
		{
			const uint8 Alpha = (Index % 4 == 0) ? 0 : static_cast<uint8>(80 + Index * 10);
			Pixels[Index] = FColor(255, static_cast<uint8>(32 + Index * 4), 8, Alpha);
		}
		FImageUtils::SaveImageByExtension(*SourcePath, Image);
		FFileHelper::SaveStringToFile(TEXT("not an archive"), *ArchivePath);
	}

	~FFixture()
	{
		if (UObject* Asset = ImportedAsset.Get())
		{
			UPackage* Package = Asset->GetOutermost();
			if (Package) Package->SetDirtyFlag(false);
			FAssetRegistryModule::AssetDeleted(Asset);
			Asset->ClearFlags(RF_Public | RF_Standalone);
			Asset->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
			Asset->MarkAsGarbage();
		}
		CollectGarbage(RF_NoFlags);
		if (!ReportPath.IsEmpty()) IFileManager::Get().Delete(*ReportPath, false, true);
		IFileManager::Get().DeleteDirectory(*SourceDirectory, false, true);
		FString DestinationDirectory;
		if (FPackageName::TryConvertLongPackageNameToFilename(FPackageName::GetLongPackagePath(Destination), DestinationDirectory))
		{
			IFileManager::Get().DeleteDirectory(*DestinationDirectory, false, true);
		}
	}
};
} // namespace VFXForgeVFXAssetsTests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeVFXAssetsRegistrationTest,
	"VFXForge.VFXAssets.RegistrationAndKnowledgeGate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeVFXAssetsRegistrationTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeVFXAssetsTests;
	FVFXForgeToolRegistry Registry;
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>&) { return true; }));
	FVFXForgeVFXAssetsToolset Toolset;
	Toolset.RegisterTools(Registry);

	const TSharedRef<FJsonObject> Manifest = Registry.GetFullManifest();
	const TArray<FString> ReadOnlyTools = { TEXT("inspect_vfx_source"), TEXT("validate_vfx_flipbook"), TEXT("validate_vdb_asset"), TEXT("preview_source_art_relocation") };
	const TArray<FString> MutationTools = { TEXT("import_vfx_flipbook"), TEXT("import_vdb_sequence"), TEXT("create_vdb_material") };
	for (const FString& Name : ReadOnlyTools)
	{
		const TSharedRef<FJsonObject> Tool = FindTool(Manifest, Name);
		TestTrue(*FString::Printf(TEXT("%s registered"), *Name), Tool->HasField(TEXT("name")));
		TestFalse(*FString::Printf(TEXT("%s is read-only gate-exempt"), *Name), Tool->GetBoolField(TEXT("requires_knowledge_gate")));
		TestFalse(*FString::Printf(TEXT("%s schema has no analysis_id"), *Name), Tool->GetObjectField(TEXT("input_schema"))->GetObjectField(TEXT("properties"))->HasField(TEXT("analysis_id")));
	}
	for (const FString& Name : MutationTools)
	{
		const TSharedRef<FJsonObject> Tool = FindTool(Manifest, Name);
		TestTrue(*FString::Printf(TEXT("%s registered"), *Name), Tool->HasField(TEXT("name")));
		TestTrue(*FString::Printf(TEXT("%s is knowledge-gated"), *Name), Tool->GetBoolField(TEXT("requires_knowledge_gate")));
		TestTrue(*FString::Printf(TEXT("%s schema requires analysis_id"), *Name), Tool->GetObjectField(TEXT("input_schema"))->GetObjectField(TEXT("properties"))->HasField(TEXT("analysis_id")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeVFXAssetsFlipbookRoundTripTest,
	"VFXForge.VFXAssets.FlipbookImportValidateRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeVFXAssetsFlipbookRoundTripTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeVFXAssetsTests;
	FFixture Fixture;
	TestTrue(TEXT("PNG fixture was created under project SourceAssets"), IFileManager::Get().FileExists(*Fixture.SourcePath));

	FVFXForgeToolRegistry Registry;
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>&) { return true; }));
	FVFXForgeVFXAssetsToolset Toolset;
	Toolset.RegisterTools(Registry);
	TSharedPtr<FJsonObject> Result;

	TSharedRef<FJsonObject> Inspect = MakeShared<FJsonObject>();
	Inspect->SetStringField(TEXT("source_path"), Fixture.SourcePath);
	TestTrue(TEXT("inspect_vfx_source executes"), Registry.ExecuteTool(TEXT("VFXAssets"), TEXT("inspect_vfx_source"), Inspect, Result));
	TestTrue(TEXT("inspect_vfx_source succeeds"), IsSuccess(Result));
	if (IsSuccess(Result))
	{
		TestEqual(TEXT("source kind is image"), Result->GetStringField(TEXT("kind")), FString(TEXT("image")));
		TestEqual(TEXT("image width"), static_cast<int32>(Result->GetNumberField(TEXT("width"))), 4);
		TestEqual(TEXT("image height"), static_cast<int32>(Result->GetNumberField(TEXT("height"))), 4);
		TestTrue(TEXT("used transparency is detected"), Result->GetBoolField(TEXT("uses_transparency")));
		TestEqual(TEXT("SHA-256 has 64 hex characters"), Result->GetStringField(TEXT("sha256")).Len(), 64);
	}

	TSharedRef<FJsonObject> Import = MakeShared<FJsonObject>();
	Import->SetStringField(TEXT("source_path"), Fixture.SourcePath);
	Import->SetStringField(TEXT("destination"), Fixture.Destination);
	Import->SetNumberField(TEXT("rows"), 2);
	Import->SetNumberField(TEXT("columns"), 2);
	Import->SetNumberField(TEXT("frame_count"), 4);
	Import->SetBoolField(TEXT("srgb"), true);
	Import->SetBoolField(TEXT("generate_mips"), false);
	Import->SetBoolField(TEXT("save_asset"), false);
	TestTrue(TEXT("import_vfx_flipbook executes"), Registry.ExecuteTool(TEXT("VFXAssets"), TEXT("import_vfx_flipbook"), Import, Result));
	TestTrue(TEXT("import_vfx_flipbook succeeds"), IsSuccess(Result));
	if (!IsSuccess(Result))
	{
		AddError(FString::Printf(TEXT("Import failed with %s"), *GetErrorCode(Result)));
		return false;
	}
	const FString TexturePath = Result->GetStringField(TEXT("asset_path"));
	Fixture.ReportPath = Result->GetStringField(TEXT("report_path"));
	Fixture.ImportedAsset = LoadObject<UObject>(nullptr, *TexturePath);
	TestTrue(TEXT("imported texture resolves"), Fixture.ImportedAsset.IsValid());
	TestTrue(TEXT("provenance report was written"), IFileManager::Get().FileExists(*Fixture.ReportPath));

	TSharedRef<FJsonObject> Validate = MakeShared<FJsonObject>();
	Validate->SetStringField(TEXT("texture_path"), TexturePath);
	Validate->SetNumberField(TEXT("rows"), 2);
	Validate->SetNumberField(TEXT("columns"), 2);
	Validate->SetNumberField(TEXT("frame_count"), 4);
	TestTrue(TEXT("validate_vfx_flipbook executes"), Registry.ExecuteTool(TEXT("VFXAssets"), TEXT("validate_vfx_flipbook"), Validate, Result));
	TestTrue(TEXT("validate_vfx_flipbook succeeds"), IsSuccess(Result));
	if (IsSuccess(Result))
	{
		TestTrue(TEXT("flipbook validation passes"), Result->GetBoolField(TEXT("valid")));
		TestEqual(TEXT("cell width"), static_cast<int32>(Result->GetNumberField(TEXT("cell_width"))), 2);
		TestEqual(TEXT("cell height"), static_cast<int32>(Result->GetNumberField(TEXT("cell_height"))), 2);
		TestEqual(TEXT("mip count"), static_cast<int32>(Result->GetNumberField(TEXT("mip_count"))), 1);
	}

	TSharedRef<FJsonObject> Archive = MakeShared<FJsonObject>();
	Archive->SetStringField(TEXT("source_path"), Fixture.ArchivePath);
	TestFalse(TEXT("archives are refused"), Registry.ExecuteTool(TEXT("VFXAssets"), TEXT("inspect_vfx_source"), Archive, Result));
	TestEqual(TEXT("archive refusal is explicit"), GetErrorCode(Result), FString(TEXT("ARCHIVE_NOT_SUPPORTED")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeVFXAssetsVdbSafetyTest,
	"VFXForge.VFXAssets.VdbFixtureAndSourceSafety",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeVFXAssetsVdbSafetyTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeVFXAssetsTests;
	FVFXForgeToolRegistry Registry;
	Registry.SetKnowledgeGateValidator(FVFXForgeKnowledgeGateValidator::CreateLambda([](const FString&, const FString&, const FString&, TSharedPtr<FJsonObject>&) { return true; }));
	FVFXForgeVFXAssetsToolset Toolset;
	Toolset.RegisterTools(Registry);
	TSharedPtr<FJsonObject> Result;

	TSharedRef<FJsonObject> Outside = MakeShared<FJsonObject>();
	Outside->SetStringField(TEXT("source_path"), FPaths::EngineDir() / TEXT("Content/Editor/Slate/Icons/icon_tab_AssetAudit_16x.png"));
	TestFalse(TEXT("source outside allowlist is refused"), Registry.ExecuteTool(TEXT("VFXAssets"), TEXT("inspect_vfx_source"), Outside, Result));
	TestEqual(TEXT("outside source refusal is explicit"), GetErrorCode(Result), FString(TEXT("SOURCE_OUTSIDE_ALLOWLIST")));

	TSharedRef<FJsonObject> ValidateMissing = MakeShared<FJsonObject>();
	ValidateMissing->SetStringField(TEXT("asset_path"), TEXT("/Game/DoesNotExist/SVT_Missing"));
	TestFalse(TEXT("missing VDB asset is refused"), Registry.ExecuteTool(TEXT("VFXAssets"), TEXT("validate_vdb_asset"), ValidateMissing, Result));
	TestEqual(TEXT("missing VDB error is explicit"), GetErrorCode(Result), FString(TEXT("ASSET_NOT_FOUND")));

	AddInfo(TEXT("A real EmberGen OpenVDB fixture is intentionally required before the VDB import/material gate can be marked production-complete."));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
