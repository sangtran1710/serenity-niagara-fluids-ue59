#if WITH_DEV_AUTOMATION_TESTS

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/StaticMesh.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Modules/ModuleManager.h"
#include "VFXForgeAssetRegistryToolset.h"
#include "VFXForgeToolRegistry.h"

namespace VFXForgeAssetRegistryTests
{
constexpr TCHAR Toolset[] = TEXT("AssetRegistry");

bool IsSuccess(const TSharedPtr<FJsonObject>& Result)
{
	bool bSuccess = false;
	return Result.IsValid() && Result->TryGetBoolField(TEXT("success"), bSuccess) && bSuccess;
}

FString ErrorCode(const TSharedPtr<FJsonObject>& Result)
{
	FString Value;
	if (Result.IsValid()) Result->TryGetStringField(TEXT("error_code"), Value);
	return Value;
}

int32 Number(const TSharedPtr<FJsonObject>& Result, const TCHAR* Field)
{
	double Value = 0.0;
	if (Result.IsValid()) Result->TryGetNumberField(Field, Value);
	return static_cast<int32>(Value);
}

const TArray<TSharedPtr<FJsonValue>>* Array(const TSharedPtr<FJsonObject>& Result, const TCHAR* Field)
{
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (Result.IsValid()) Result->TryGetArrayField(Field, Values);
	return Values;
}

TSharedPtr<FJsonObject> FindTool(const TSharedRef<FJsonObject>& Description, const FString& Name)
{
	const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
	if (!Description->TryGetArrayField(TEXT("tools"), Tools) || !Tools) return nullptr;
	for (const TSharedPtr<FJsonValue>& Value : *Tools)
	{
		const TSharedPtr<FJsonObject>* Tool = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(Tool) || !Tool || !Tool->IsValid()) continue;
		FString Candidate;
		if ((*Tool)->TryGetStringField(TEXT("name"), Candidate) && Candidate == Name) return *Tool;
	}
	return nullptr;
}

bool ArrayContainsAsset(const TArray<TSharedPtr<FJsonValue>>* Assets, const FString& AssetName)
{
	if (!Assets) return false;
	for (const TSharedPtr<FJsonValue>& Value : *Assets)
	{
		const TSharedPtr<FJsonObject>* Asset = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(Asset) || !Asset || !Asset->IsValid()) continue;
		FString Candidate;
		if ((*Asset)->TryGetStringField(TEXT("asset_name"), Candidate) && Candidate == AssetName) return true;
	}
	return false;
}

void WaitForRegistry()
{
	FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get().WaitForCompletion();
}

TSharedRef<FJsonObject> SamplingInput(const FString& AssetPath)
{
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("asset_path"), AssetPath);
	return Input;
}

bool TryBool(const TSharedPtr<FJsonObject>& Result, const TCHAR* Field, bool& OutValue)
{
	return Result.IsValid() && Result->TryGetBoolField(Field, OutValue);
}

bool IsNullField(const TSharedPtr<FJsonObject>& Result, const TCHAR* Field)
{
	const TSharedPtr<FJsonValue> Value = Result.IsValid() ? Result->TryGetField(Field) : nullptr;
	return Value.IsValid() && Value->IsNull();
}

bool RequiredContains(const TSharedPtr<FJsonObject>& Schema, const FString& Name)
{
	const TArray<TSharedPtr<FJsonValue>>* Required = nullptr;
	if (!Schema.IsValid() || !Schema->TryGetArrayField(TEXT("required"), Required) || !Required) return false;
	for (const TSharedPtr<FJsonValue>& Value : *Required)
	{
		FString Item;
		if (Value.IsValid() && Value->TryGetString(Item) && Item == Name) return true;
	}
	return false;
}
} // namespace VFXForgeAssetRegistryTests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeAssetRegistryRegistrationTest,
	"VFXForge.AssetRegistry.RegistrationAndReadOnlyGate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeAssetRegistryRegistrationTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeAssetRegistryTests;
	FVFXForgeToolRegistry Registry;
	FVFXForgeAssetRegistryToolset RegistryToolset;
	RegistryToolset.RegisterTools(Registry);
	const TSharedRef<FJsonObject> Description = Registry.DescribeToolset(Toolset);
	const TArray<FString> Expected = {
		TEXT("list_assets_under_path"),
		TEXT("find_assets_by_class"),
		TEXT("inspect_asset_dependencies"),
		TEXT("audit_asset_dependency_closure"),
		TEXT("inspect_asset_referencers"),
		TEXT("inspect_static_mesh_sampling")
	};
	for (const FString& Name : Expected)
	{
		const TSharedPtr<FJsonObject> Tool = FindTool(Description, Name);
		TestTrue(*FString::Printf(TEXT("%s is registered"), *Name), Tool.IsValid());
		if (!Tool.IsValid()) continue;
		TestFalse(*FString::Printf(TEXT("%s is knowledge-gate exempt"), *Name), Tool->GetBoolField(TEXT("requires_knowledge_gate")));
		const TSharedPtr<FJsonObject> Schema = Tool->GetObjectField(TEXT("input_schema"));
		const TSharedPtr<FJsonObject> Properties = Schema->GetObjectField(TEXT("properties"));
		TestFalse(*FString::Printf(TEXT("%s has no mutation analysis_id"), *Name), Properties->HasField(TEXT("analysis_id")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeAssetRegistryListingTest,
	"VFXForge.AssetRegistry.ListAndFindByClass",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeAssetRegistryListingTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeAssetRegistryTests;
	WaitForRegistry();
	FVFXForgeToolRegistry Registry;
	FVFXForgeAssetRegistryToolset RegistryToolset;
	RegistryToolset.RegisterTools(Registry);
	TSharedPtr<FJsonObject> Result;

	TSharedRef<FJsonObject> List = MakeShared<FJsonObject>();
	List->SetStringField(TEXT("path"), TEXT("/Engine/BasicShapes"));
	List->SetBoolField(TEXT("recursive"), false);
	List->SetBoolField(TEXT("on_disk_only"), true);
	List->SetNumberField(TEXT("max_results"), 2);
	TestTrue(TEXT("list_assets_under_path executes"), Registry.ExecuteTool(Toolset, TEXT("list_assets_under_path"), List, Result));
	TestTrue(TEXT("BasicShapes list succeeds"), IsSuccess(Result));
	if (IsSuccess(Result))
	{
		TestTrue(TEXT("BasicShapes contains more than two assets"), Number(Result, TEXT("total_matches")) > 2);
		TestEqual(TEXT("list obeys max_results"), Number(Result, TEXT("returned_count")), 2);
		TestTrue(TEXT("list reports truncation"), Result->GetBoolField(TEXT("truncated")));
	}

	TSharedRef<FJsonObject> Find = MakeShared<FJsonObject>();
	Find->SetStringField(TEXT("class_path"), TEXT("/Script/Engine.StaticMesh"));
	Find->SetStringField(TEXT("path"), TEXT("/Engine/BasicShapes"));
	Find->SetBoolField(TEXT("recursive_path"), false);
	Find->SetBoolField(TEXT("recursive_classes"), false);
	Find->SetBoolField(TEXT("on_disk_only"), true);
	Find->SetNumberField(TEXT("max_results"), 50);
	TestTrue(TEXT("find_assets_by_class executes"), Registry.ExecuteTool(Toolset, TEXT("find_assets_by_class"), Find, Result));
	TestTrue(TEXT("StaticMesh class query succeeds"), IsSuccess(Result));
	if (IsSuccess(Result))
	{
		TestTrue(TEXT("StaticMesh query finds Cube"), ArrayContainsAsset(Array(Result, TEXT("assets")), TEXT("Cube")));
	}

	TSharedRef<FJsonObject> Invalid = MakeShared<FJsonObject>();
	Invalid->SetStringField(TEXT("path"), TEXT("relative/filesystem/path"));
	TestFalse(TEXT("non-package paths are refused"), Registry.ExecuteTool(Toolset, TEXT("list_assets_under_path"), Invalid, Result));
	TestEqual(TEXT("invalid mount has explicit error"), ErrorCode(Result), FString(TEXT("INVALID_PACKAGE_PATH")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeAssetRegistryRelationshipsTest,
	"VFXForge.AssetRegistry.DependenciesAndReferencers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeAssetRegistryRelationshipsTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeAssetRegistryTests;
	WaitForRegistry();
	FVFXForgeToolRegistry Registry;
	FVFXForgeAssetRegistryToolset RegistryToolset;
	RegistryToolset.RegisterTools(Registry);
	TSharedPtr<FJsonObject> Result;

	TSharedRef<FJsonObject> Dependencies = MakeShared<FJsonObject>();
	Dependencies->SetStringField(TEXT("asset_path"), TEXT("/Engine/BasicShapes/Cube.Cube"));
	Dependencies->SetStringField(TEXT("category"), TEXT("package"));
	Dependencies->SetStringField(TEXT("query"), TEXT("all"));
	Dependencies->SetNumberField(TEXT("max_results"), 100);
	TestTrue(TEXT("inspect_asset_dependencies executes"), Registry.ExecuteTool(Toolset, TEXT("inspect_asset_dependencies"), Dependencies, Result));
	TestTrue(TEXT("Cube dependency query succeeds"), IsSuccess(Result));
	if (IsSuccess(Result))
	{
		TestNotNull(TEXT("dependency array is returned"), Array(Result, TEXT("dependencies")));
		TestTrue(TEXT("Cube has at least one package dependency"), Number(Result, TEXT("total_matches")) > 0);
	}

	TSharedRef<FJsonObject> Referencers = MakeShared<FJsonObject>();
	Referencers->SetStringField(TEXT("asset_path"), TEXT("/Engine/BasicShapes/BasicShapeMaterial"));
	Referencers->SetStringField(TEXT("category"), TEXT("package"));
	Referencers->SetStringField(TEXT("query"), TEXT("all"));
	Referencers->SetNumberField(TEXT("max_results"), 100);
	TestTrue(TEXT("inspect_asset_referencers executes"), Registry.ExecuteTool(Toolset, TEXT("inspect_asset_referencers"), Referencers, Result));
	TestTrue(TEXT("material referencer query succeeds"), IsSuccess(Result));
	if (IsSuccess(Result))
	{
		TestNotNull(TEXT("referencer array is returned"), Array(Result, TEXT("referencers")));
		TestTrue(TEXT("parent material has at least one referencer"), Number(Result, TEXT("total_matches")) > 0);
	}

	TSharedRef<FJsonObject> BadCombination = MakeShared<FJsonObject>();
	BadCombination->SetStringField(TEXT("asset_path"), TEXT("/Engine/BasicShapes/Cube"));
	BadCombination->SetStringField(TEXT("category"), TEXT("all"));
	BadCombination->SetStringField(TEXT("query"), TEXT("hard"));
	TestFalse(TEXT("ambiguous all+hard filter is refused"), Registry.ExecuteTool(Toolset, TEXT("inspect_asset_dependencies"), BadCombination, Result));
	TestEqual(TEXT("ambiguous filter error is explicit"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));

	TSharedRef<FJsonObject> Missing = MakeShared<FJsonObject>();
	Missing->SetStringField(TEXT("asset_path"), TEXT("/Game/DoesNotExist/NS_Missing"));
	TestFalse(TEXT("missing asset is refused"), Registry.ExecuteTool(Toolset, TEXT("inspect_asset_dependencies"), Missing, Result));
	TestEqual(TEXT("missing asset error is explicit"), ErrorCode(Result), FString(TEXT("ASSET_NOT_FOUND")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeAssetRegistryDependencyClosureTest,
	"VFXForge.AssetRegistry.DependencyClosureAudit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeAssetRegistryDependencyClosureTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeAssetRegistryTests;
	WaitForRegistry();
	FVFXForgeToolRegistry Registry;
	FVFXForgeAssetRegistryToolset RegistryToolset;
	RegistryToolset.RegisterTools(Registry);
	TSharedPtr<FJsonObject> Result;

	TSharedRef<FJsonObject> CleanAudit = MakeShared<FJsonObject>();
	CleanAudit->SetStringField(TEXT("asset_path"), TEXT("/Engine/BasicShapes/Cube.Cube"));
	CleanAudit->SetArrayField(TEXT("allowed_roots"), {
		MakeShared<FJsonValueString>(TEXT("/Engine")),
		MakeShared<FJsonValueString>(TEXT("/Script")) });
	CleanAudit->SetBoolField(TEXT("hard_only"), true);
	CleanAudit->SetNumberField(TEXT("max_results"), 1000);
	TestTrue(TEXT("dependency closure audit executes"), Registry.ExecuteTool(Toolset, TEXT("audit_asset_dependency_closure"), CleanAudit, Result));
	TestTrue(TEXT("Engine-only closure succeeds"), IsSuccess(Result));
	if (IsSuccess(Result))
	{
		TestTrue(TEXT("Engine-only closure is clean"), Result->GetBoolField(TEXT("clean")));
		TestEqual(TEXT("Engine-only closure has no violations"), Number(Result, TEXT("violation_count")), 0);
		TestTrue(TEXT("closure returns dependencies"), Number(Result, TEXT("visited_dependency_count")) > 0);
	}

	TSharedRef<FJsonObject> ViolatingAudit = MakeShared<FJsonObject>();
	ViolatingAudit->SetStringField(TEXT("asset_path"), TEXT("/Engine/BasicShapes/Cube"));
	ViolatingAudit->SetArrayField(TEXT("allowed_roots"), { MakeShared<FJsonValueString>(TEXT("/Game")) });
	ViolatingAudit->SetBoolField(TEXT("hard_only"), true);
	TestTrue(TEXT("violating closure audit executes"), Registry.ExecuteTool(Toolset, TEXT("audit_asset_dependency_closure"), ViolatingAudit, Result));
	TestTrue(TEXT("violating closure query succeeds"), IsSuccess(Result));
	if (IsSuccess(Result))
	{
		TestFalse(TEXT("outside-root closure is not clean"), Result->GetBoolField(TEXT("clean")));
		TestTrue(TEXT("outside-root closure reports violations"), Number(Result, TEXT("violation_count")) > 0);
		TestNotNull(TEXT("violations array is returned"), Array(Result, TEXT("violations")));
	}

	TSharedRef<FJsonObject> MissingRoots = MakeShared<FJsonObject>();
	MissingRoots->SetStringField(TEXT("asset_path"), TEXT("/Engine/BasicShapes/Cube"));
	TestFalse(TEXT("missing allowed roots are refused"), Registry.ExecuteTool(Toolset, TEXT("audit_asset_dependency_closure"), MissingRoots, Result));
	TestEqual(TEXT("missing roots error is explicit"), ErrorCode(Result), FString(TEXT("INVALID_ARGUMENT")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeAssetRegistryStaticMeshSamplingRefusalTest,
	"VFXForge.AssetRegistry.StaticMeshSamplingRefusals",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeAssetRegistryStaticMeshSamplingRefusalTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeAssetRegistryTests;
	FVFXForgeToolRegistry Registry;
	FVFXForgeAssetRegistryToolset RegistryToolset;
	RegistryToolset.RegisterTools(Registry);
	const TSharedPtr<FJsonObject> Sampling = FindTool(Registry.DescribeToolset(Toolset), TEXT("inspect_static_mesh_sampling"));
	const TSharedPtr<FJsonObject> Finder = FindTool(Registry.DescribeToolset(Toolset), TEXT("find_assets_by_class"));
	TestTrue(TEXT("sampling tool is registered"), Sampling.IsValid());
	TestTrue(TEXT("class finder remains registered"), Finder.IsValid());
	if (!Sampling.IsValid() || !Finder.IsValid()) return false;

	const FString SamplingDescription = Sampling->GetStringField(TEXT("description"));
	const FString FinderDescription = Finder->GetStringField(TEXT("description"));
	TestTrue(TEXT("sampling registration says it loads one StaticMesh"), SamplingDescription.Contains(TEXT("LOADS one explicitly requested StaticMesh")));
	TestTrue(TEXT("sampling registration does not promise a nonblocking disk load"), SamplingDescription.Contains(TEXT("does not call Build")));
	TestTrue(TEXT("class query contract still does not load assets"), FinderDescription.Contains(TEXT("Does not load assets.")));
	TestFalse(TEXT("sampling tool is not knowledge-gated"), Sampling->GetBoolField(TEXT("requires_knowledge_gate")));
	const TSharedPtr<FJsonObject> Schema = Sampling->GetObjectField(TEXT("input_schema"));
	const TSharedPtr<FJsonObject> Properties = Schema->GetObjectField(TEXT("properties"));
	TestFalse(TEXT("sampling schema has no analysis_id"), Properties->HasField(TEXT("analysis_id")));
	TestTrue(TEXT("asset_path is required"), RequiredContains(Schema, TEXT("asset_path")));
	TestFalse(TEXT("lod_index is optional"), RequiredContains(Schema, TEXT("lod_index")));
	const TSharedPtr<FJsonObject> LodSchema = Properties->GetObjectField(TEXT("lod_index"));
	TestEqual(TEXT("lod_index schema type is integer"), LodSchema->GetStringField(TEXT("type")), FString(TEXT("integer")));
	TestEqual(TEXT("lod_index schema minimum is 0"), Number(LodSchema, TEXT("minimum")), 0);
	TestEqual(TEXT("lod_index schema maximum is 7"), Number(LodSchema, TEXT("maximum")), 7);

	TSharedPtr<FJsonObject> Result;
	auto Refuse = [this, &Registry, &Result](const TSharedRef<FJsonObject>& Input, const TCHAR* Code, const TCHAR* Label)
	{
		TestFalse(Label, Registry.ExecuteTool(Toolset, TEXT("inspect_static_mesh_sampling"), Input, Result));
		TestEqual(Label, ErrorCode(Result), FString(Code));
	};

	TSharedRef<FJsonObject> BooleanLod = SamplingInput(TEXT("/Engine/BasicShapes/Cube.Cube"));
	BooleanLod->SetBoolField(TEXT("lod_index"), true);
	Refuse(BooleanLod, TEXT("INVALID_ARGUMENT"), TEXT("boolean lod_index is refused"));

	TSharedRef<FJsonObject> FractionLod = SamplingInput(TEXT("/Engine/BasicShapes/Cube.Cube"));
	FractionLod->SetNumberField(TEXT("lod_index"), 0.5);
	Refuse(FractionLod, TEXT("INVALID_ARGUMENT"), TEXT("fractional lod_index is refused"));

	TSharedRef<FJsonObject> NegativeLod = SamplingInput(TEXT("/Engine/BasicShapes/Cube.Cube"));
	NegativeLod->SetNumberField(TEXT("lod_index"), -1);
	Refuse(NegativeLod, TEXT("INVALID_ARGUMENT"), TEXT("negative lod_index is refused"));

	TSharedRef<FJsonObject> HighLod = SamplingInput(TEXT("/Engine/BasicShapes/Cube.Cube"));
	HighLod->SetNumberField(TEXT("lod_index"), 8);
	Refuse(HighLod, TEXT("INVALID_ARGUMENT"), TEXT("lod_index above the static mesh maximum is refused"));

	Refuse(MakeShared<FJsonObject>(), TEXT("INVALID_ARGUMENT"), TEXT("missing asset_path is refused"));
	Refuse(SamplingInput(TEXT("relative/filesystem/path")), TEXT("INVALID_PACKAGE_PATH"), TEXT("invalid asset path is refused"));
	Refuse(SamplingInput(TEXT("/Game/DoesNotExist/SM_Missing.SM_Missing")), TEXT("ASSET_NOT_FOUND"), TEXT("missing mesh is refused"));
	Refuse(SamplingInput(TEXT("/Engine/BasicShapes/BasicShapeMaterial")), TEXT("WRONG_ASSET_CLASS"), TEXT("non-mesh asset is refused"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeAssetRegistryStaticMeshSamplingMetadataTest,
	"VFXForge.AssetRegistry.StaticMeshSamplingObservedMetadata",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeAssetRegistryStaticMeshSamplingMetadataTest::RunTest(const FString& Parameters)
{
	using namespace VFXForgeAssetRegistryTests;
	FVFXForgeToolRegistry Registry;
	FVFXForgeAssetRegistryToolset RegistryToolset;
	RegistryToolset.RegisterTools(Registry);
	TSharedPtr<FJsonObject> Result;

	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!TestNotNull(TEXT("Engine Cube loads"), Cube)) return false;
	const bool bFlagBefore = Cube->bAllowCPUAccess;
	const bool bDirtyBefore = Cube->GetPackage()->IsDirty();

	TestTrue(TEXT("Cube sampling executes"), Registry.ExecuteTool(Toolset, TEXT("inspect_static_mesh_sampling"), SamplingInput(Cube->GetPathName()), Result));
	TestTrue(TEXT("Cube sampling succeeds"), IsSuccess(Result));
	if (IsSuccess(Result))
	{
		bool bReportedFlag = !bFlagBefore;
		bool bRuntimeGuarantee = true;
		bool bFallbackEvaluationAvailable = true;
		TestEqual(TEXT("reported class is the loaded class"), Result->GetStringField(TEXT("class")), Cube->GetClass()->GetName());
		TestTrue(TEXT("CPU flag field is present"), TryBool(Result, TEXT("allow_cpu_access"), bReportedFlag));
		TestEqual(TEXT("CPU flag matches the loaded mesh"), bReportedFlag, bFlagBefore);
		TestTrue(TEXT("runtime guarantee field is present"), TryBool(Result, TEXT("runtime_guarantee"), bRuntimeGuarantee));
		TestFalse(TEXT("Cube metadata is not a runtime guarantee"), bRuntimeGuarantee);
		const FString Metadata = Result->GetStringField(TEXT("cpu_triangle_sampling_metadata"));
		TestTrue(TEXT("metadata status is one of the three explicit states"), Metadata == TEXT("blocked") || Metadata == TEXT("eligible_metadata") || Metadata == TEXT("unavailable"));
		TestTrue(TEXT("fallback evaluation flag is present"), TryBool(Result, TEXT("fallback_evaluation_available"), bFallbackEvaluationAvailable));

		if (IsNullField(Result, TEXT("render_data_present")))
		{
			AddInfo(TEXT("Cube render data was unobserved. Absent data is not forced with GetRenderData, HasValidNaniteData, or HasNaniteFallbackMesh."));
			TestTrue(TEXT("unobserved Cube Nanite validity stays null"), IsNullField(Result, TEXT("nanite_valid")));
			TestTrue(TEXT("unobserved Cube counts stay null"), IsNullField(Result, TEXT("triangle_count")) && IsNullField(Result, TEXT("vertex_count")));
			TestTrue(TEXT("unobserved Cube fallback stays null"), IsNullField(Result, TEXT("fallback_present")));
			TestFalse(TEXT("unobserved Cube fallback is not evaluated"), bFallbackEvaluationAvailable);
			TestEqual(TEXT("unobserved Cube metadata is unavailable"), Metadata, FString(TEXT("unavailable")));
		}
		else
		{
			bool bReportedRender = false;
			TestTrue(TEXT("observed Cube render data field is boolean"), TryBool(Result, TEXT("render_data_present"), bReportedRender));
			if (!bReportedRender)
			{
				TestTrue(TEXT("Cube without render data leaves Nanite null"), IsNullField(Result, TEXT("nanite_valid")));
				TestTrue(TEXT("Cube without render data leaves fallback null"), IsNullField(Result, TEXT("fallback_present")));
				TestFalse(TEXT("Cube without render data does not evaluate fallback"), bFallbackEvaluationAvailable);
				TestEqual(TEXT("Cube without render data is unavailable"), Metadata, FString(TEXT("unavailable")));
			}
			else if (IsNullField(Result, TEXT("nanite_valid")))
			{
				AddError(TEXT("Observed Cube render data returned a null Nanite field."));
			}
			else
			{
				bool bNaniteValid = true;
				TestTrue(TEXT("observed Cube Nanite field is boolean"), TryBool(Result, TEXT("nanite_valid"), bNaniteValid));
				if (!bNaniteValid)
				{
					TestTrue(TEXT("non-Nanite Cube fallback is null"), IsNullField(Result, TEXT("fallback_present")));
					TestFalse(TEXT("non-Nanite Cube fallback evaluation is false"), bFallbackEvaluationAvailable);
					TestEqual(TEXT("non-Nanite Cube fallback is not applicable"), Result->GetStringField(TEXT("fallback_evaluation")), FString(TEXT("not_applicable")));
				}
				if (!bFlagBefore)
				{
					TestNotEqual(TEXT("Cube is not eligible while its CPU flag is false"), Metadata, FString(TEXT("eligible_metadata")));
				}
				if (Number(Result, TEXT("lod_count")) > 0 && Number(Result, TEXT("lod_count")) < 8)
				{
					TSharedRef<FJsonObject> OutOfRange = SamplingInput(Cube->GetPathName());
					OutOfRange->SetNumberField(TEXT("lod_index"), Number(Result, TEXT("lod_count")));
					TSharedPtr<FJsonObject> LodResult;
					TestFalse(TEXT("LOD at the tool-reported count is refused"), Registry.ExecuteTool(Toolset, TEXT("inspect_static_mesh_sampling"), OutOfRange, LodResult));
					TestEqual(TEXT("out-of-range LOD error is explicit"), ErrorCode(LodResult), FString(TEXT("INVALID_LOD")));
				}
			}
		}
	}
	TestEqual(TEXT("Cube CPU flag is unchanged"), Cube->bAllowCPUAccess, bFlagBefore);
	TestEqual(TEXT("Cube package dirty state is unchanged"), Cube->GetPackage()->IsDirty(), bDirtyBefore);
	AddInfo(TEXT("Pending compilation is not instantiated here. IsAsyncTaskComplete is checked before every render-data getter; that order is source-enforced and this branch remains untested."));

	const FName FixtureName(*FString::Printf(TEXT("VFXForgeSampling_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	UStaticMesh* Fixture = NewObject<UStaticMesh>(GetTransientPackage(), FixtureName, RF_Public);
	if (!TestNotNull(TEXT("transient mesh is created"), Fixture)) return false;
	for (const bool bRequestedFlag : { false, true })
	{
		Fixture->bAllowCPUAccess = bRequestedFlag;
		TestTrue(TEXT("transient sampling executes"), Registry.ExecuteTool(Toolset, TEXT("inspect_static_mesh_sampling"), SamplingInput(Fixture->GetPathName()), Result));
		TestTrue(TEXT("transient sampling succeeds as observed metadata"), IsSuccess(Result));
		if (!IsSuccess(Result)) continue;
		bool bReportedFlag = !bRequestedFlag;
		bool bReportedRender = true;
		bool bRuntimeGuarantee = true;
		bool bFallbackEvaluationAvailable = true;
		TestTrue(TEXT("transient CPU flag field is present"), TryBool(Result, TEXT("allow_cpu_access"), bReportedFlag));
		TestEqual(TEXT("transient CPU flag round-trips"), bReportedFlag, bRequestedFlag);
		TestTrue(TEXT("transient render data field is present"), TryBool(Result, TEXT("render_data_present"), bReportedRender));
		TestFalse(TEXT("empty transient mesh reports no render data"), bReportedRender);
		TestTrue(TEXT("empty transient Nanite validity stays null"), IsNullField(Result, TEXT("nanite_valid")));
		TestTrue(TEXT("empty transient fallback stays null"), IsNullField(Result, TEXT("fallback_present")));
		TestTrue(TEXT("empty transient fallback flag is present"), TryBool(Result, TEXT("fallback_evaluation_available"), bFallbackEvaluationAvailable));
		TestFalse(TEXT("empty transient fallback evaluation is false"), bFallbackEvaluationAvailable);
		TestEqual(TEXT("missing render data is unavailable, not eligible"), Result->GetStringField(TEXT("cpu_triangle_sampling_metadata")), FString(TEXT("unavailable")));
		TestTrue(TEXT("transient runtime guarantee field is present"), TryBool(Result, TEXT("runtime_guarantee"), bRuntimeGuarantee));
		TestFalse(TEXT("transient metadata is not a runtime guarantee"), bRuntimeGuarantee);
		TestEqual(TEXT("tool does not write the transient CPU flag"), Fixture->bAllowCPUAccess, bRequestedFlag);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
