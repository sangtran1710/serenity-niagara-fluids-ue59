#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpression.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "VFXForgeMaterialEditCommitter.h"
#include "VFXForgeMaterialEditSessionStore.h"
#include "VFXForgeMaterialEditValidator.h"
#include "VFXForgeMaterialInspection.h"
#include "VFXForgeMaterialOperationModel.h"
#include "VFXForgeMaterialPlanStore.h"
#include "VFXForgeMaterialToolset.h"
#include "VFXForgeToolRegistry.h"
#include "VFXForgeKnowledgeGateway.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Policies/CondensedJsonPrintPolicy.h"

namespace
{
constexpr TCHAR FixtureAnalysisId[] = TEXT("test-analysis:phase1");

struct FPhase1Fixture
{
	UPackage* Package = nullptr;
	UMaterial* Material = nullptr;
	FString ObjectPath;
	FString ScratchFolder;

	FPhase1Fixture()
	{
		ScratchFolder = FString::Printf(TEXT("/Game/VFXForge/Tests/Phase1Scratch_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
		Package = CreatePackage(*(ScratchFolder / TEXT("M_Phase1Probe")));
		if (Package)
		{
			Package->MarkAsFullyLoaded();
			Material = NewObject<UMaterial>(Package, TEXT("M_Phase1Probe"), RF_Public | RF_Standalone | RF_Transactional);
			if (Material)
			{
				Material->BlendMode = BLEND_Opaque;
				Material->SetShadingModel(MSM_DefaultLit);
				Material->PostEditChange();
				ObjectPath = Material->GetPathName();
			}
		}
	}

	~FPhase1Fixture()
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
		if (FPackageName::TryConvertLongPackageNameToFilename(ScratchFolder / TEXT(""), Directory)
			&& IFileManager::Get().DirectoryExists(*Directory))
		{
			IFileManager::Get().DeleteDirectory(*Directory, false, true);
		}
	}

	bool IsValid() const { return Package && Material && !ObjectPath.IsEmpty(); }

	bool BeginSession(FVFXForgeMaterialEditSessionStore& SessionStore, FString& OutSessionId) const
	{
		if (!Material) return false;
		const FString BaselineFingerprint = FVFXForgeMaterialInspection::BuildGraphFingerprint(*Material);
		return SessionStore.Create(ObjectPath, BaselineFingerprint, OutSessionId);
	}
};

void SetupTestRegistry(
	FVFXForgeToolRegistry& OutRegistry,
	FVFXForgeMaterialToolset& InToolset)
{
	InToolset.RegisterTools(OutRegistry);
	OutRegistry.SetKnowledgeGateValidator(
		FVFXForgeKnowledgeGateValidator::CreateLambda([](
			const FString& InAnalysisId,
			const FString& ToolsetName,
			const FString& ToolName,
			TSharedPtr<FJsonObject>& OutResult)
		{
			if (InAnalysisId == FixtureAnalysisId)
			{
				return true;
			}
			OutResult = MakeShared<FJsonObject>();
			OutResult->SetBoolField(TEXT("success"), false);
			OutResult->SetStringField(TEXT("error_code"), TEXT("KNOWLEDGE_GATE_REQUIRED"));
			OutResult->SetStringField(TEXT("error_message"), TEXT("Approved visual analysis is required for this mutation tool."));
			return false;
		}));
}

bool ExecuteBatchTool(
	const FVFXForgeToolRegistry& Registry,
	const TSharedRef<FJsonObject>& Input,
	TSharedPtr<FJsonObject>& OutResult)
{
	Input->SetStringField(TEXT("analysis_id"), FixtureAnalysisId);
	return Registry.ExecuteTool(TEXT("Material"), TEXT("stage_batch_material_graph"), Input, OutResult);
}

TSharedRef<FJsonObject> MakeAddExprObj(
	const FString& Alias,
	const FString& Type,
	int32 X,
	int32 Y,
	const TSharedPtr<FJsonObject>& Properties = nullptr)
{
	TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
	Obj->SetStringField(TEXT("node_alias"), Alias);
	Obj->SetStringField(TEXT("expression_type"), Type);
	Obj->SetNumberField(TEXT("editor_x"), X);
	Obj->SetNumberField(TEXT("editor_y"), Y);
	Obj->SetObjectField(TEXT("properties"), Properties.IsValid() ? Properties : MakeShared<FJsonObject>());
	return Obj;
}

TSharedRef<FJsonObject> MakeConnObj(
	const FString& Src,
	int32 OutIdx,
	const FString& Tgt,
	const FString& InName)
{
	TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
	Obj->SetStringField(TEXT("source_ref"), Src);
	Obj->SetNumberField(TEXT("output_index"), OutIdx);
	Obj->SetStringField(TEXT("target_ref"), Tgt);
	Obj->SetStringField(TEXT("target_input_name"), InName);
	return Obj;
}

TSharedRef<FJsonObject> MakeOutputObj(
	const FString& Src,
	int32 OutIdx,
	const FString& MatInput)
{
	TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
	Obj->SetStringField(TEXT("source_ref"), Src);
	Obj->SetNumberField(TEXT("output_index"), OutIdx);
	Obj->SetStringField(TEXT("material_input"), MatInput);
	return Obj;
}

FString SerializeOperation(const FVFXForgeMaterialStagedOperation& Op)
{
	FString Output;
	TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Output);
	FJsonSerializer::Serialize(FVFXForgeMaterialOperationModel::ToJson(Op), Writer);
	return Output;
}
}

// 1. Valid 50-node multi-batch staging with alias cross-referencing and incomplete graph support
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialPhase1Valid50NodeTest,
	"VFXForge.Material.Phase1.Valid50NodeGraph",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialPhase1Valid50NodeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FPhase1Fixture Fixture;
	if (!TestTrue(TEXT("Fixture is valid"), Fixture.IsValid())) return false;

	FVFXForgeMaterialEditSessionStore SessionStore;
	FVFXForgeMaterialPlanStore PlanStore;
	FVFXForgeMaterialToolset Toolset(SessionStore, PlanStore);
	FVFXForgeToolRegistry Registry;
	SetupTestRegistry(Registry, Toolset);

	FString SessionId;
	if (!TestTrue(TEXT("Begins edit session"), Fixture.BeginSession(SessionStore, SessionId))) return false;

	TSharedRef<FJsonObject> BatchInput = MakeShared<FJsonObject>();
	BatchInput->SetStringField(TEXT("edit_session_id"), SessionId);

	TArray<TSharedPtr<FJsonValue>> Exprs;
	TArray<TSharedPtr<FJsonValue>> Conns;

	for (int32 Index = 0; Index < 50; ++Index)
	{
		const FString Alias = FString::Printf(TEXT("node_%d"), Index);
		TSharedRef<FJsonObject> Props = MakeShared<FJsonObject>();
		if (Index % 2 == 0)
		{
			Props->SetNumberField(TEXT("const_b"), 1.0);
			Exprs.Add(MakeShared<FJsonValueObject>(MakeAddExprObj(Alias, TEXT("Multiply"), Index * 100, 0, Props)));
		}
		else
		{
			Props->SetNumberField(TEXT("const_b"), 2.0);
			Exprs.Add(MakeShared<FJsonValueObject>(MakeAddExprObj(Alias, TEXT("Add"), Index * 100, 0, Props)));
		}

		if (Index > 0)
		{
			const FString PrevAlias = FString::Printf(TEXT("alias:node_%d"), Index - 1);
			const FString CurrAlias = FString::Printf(TEXT("alias:node_%d"), Index);
			Conns.Add(MakeShared<FJsonValueObject>(MakeConnObj(PrevAlias, 0, CurrAlias, TEXT("A"))));
		}
	}

	BatchInput->SetArrayField(TEXT("expressions"), Exprs);
	BatchInput->SetArrayField(TEXT("connections"), Conns);

	TSharedPtr<FJsonObject> Result;
	const FString FingerprintBefore = FVFXForgeMaterialInspection::BuildGraphFingerprint(*Fixture.Material);
	const bool bDirtyBefore = Fixture.Package->IsDirty();
	const double StageStart = FPlatformTime::Seconds();
	const bool bSuccess = ExecuteBatchTool(Registry, BatchInput, Result);
	AddInfo(FString::Printf(TEXT("50-node batch staging elapsed: %.3f ms"), (FPlatformTime::Seconds() - StageStart) * 1000.0));
	if (!TestTrue(TEXT("50-node batch staging succeeds"), bSuccess && Result.IsValid() && Result->GetBoolField(TEXT("success"))))
	{
		return false;
	}
	TestEqual(TEXT("Staged operation count is 99 (50 exprs + 49 conns)"), Result->GetIntegerField(TEXT("staged_operation_count")), 99);
	TestEqual(TEXT("Batch expression count is 50"), Result->GetIntegerField(TEXT("batch_expression_count")), 50);
	TestEqual(TEXT("Batch connection count is 49"), Result->GetIntegerField(TEXT("batch_connection_count")), 49);

	FVFXForgeMaterialEditSession StoredSession;
	if (!TestTrue(TEXT("Retrieves stored session"), SessionStore.Get(SessionId, StoredSession))) return false;
	TestEqual(TEXT("Stored session has 99 staged operations"), StoredSession.StagedOperations.Num(), 99);
	TestEqual(TEXT("Successful staging preserves material graph"), FVFXForgeMaterialInspection::BuildGraphFingerprint(*Fixture.Material), FingerprintBefore);
	TestEqual(TEXT("Successful staging preserves package dirty state"), Fixture.Package->IsDirty(), bDirtyBefore);

	// Incomplete graph staging validation: bRequireMaterialOutput=false succeeds, bRequireMaterialOutput=true fails
	TSharedPtr<FJsonObject> StagingValidation;
	TestTrue(TEXT("Validation without output requirement succeeds for incomplete batch"),
		FVFXForgeMaterialEditValidator::Validate(StoredSession, StagingValidation, /*bRequireMaterialOutput=*/false));
	if (TestTrue(TEXT("Staging validation result valid"), StagingValidation.IsValid()))
	{
		TestTrue(TEXT("Staging validation reports valid = true"), StagingValidation->GetBoolField(TEXT("valid")));
	}

	TSharedPtr<FJsonObject> CommitValidation;
	TestTrue(TEXT("Validation runs with commit requirement"),
		FVFXForgeMaterialEditValidator::Validate(StoredSession, CommitValidation, /*bRequireMaterialOutput=*/true));
	if (TestTrue(TEXT("Commit validation result valid"), CommitValidation.IsValid()))
	{
		TestFalse(TEXT("Commit validation rejects graph without output connection"), CommitValidation->GetBoolField(TEXT("valid")));
	}

	return true;
}

// 2. 50-node batch with late invalid pin on non-empty session: atomic rollback and exact target preservation
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialPhase1LastBadPinRejectionTest,
	"VFXForge.Material.Phase1.LastBadPinRejectionAndPreservation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialPhase1LastBadPinRejectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FPhase1Fixture Fixture;
	if (!TestTrue(TEXT("Fixture is valid"), Fixture.IsValid())) return false;

	FVFXForgeMaterialEditSessionStore SessionStore;
	FVFXForgeMaterialPlanStore PlanStore;
	FVFXForgeMaterialToolset Toolset(SessionStore, PlanStore);
	FVFXForgeToolRegistry Registry;
	SetupTestRegistry(Registry, Toolset);

	FString SessionId;
	if (!TestTrue(TEXT("Begins edit session"), Fixture.BeginSession(SessionStore, SessionId))) return false;

	// Pre-populate session with two distinct valid staged operations (1 node, 1 comment)
	FVFXForgeMaterialStagedOperation InitialOp0;
	InitialOp0.Type = EVFXForgeMaterialStagedOperationType::AddExpression;
	InitialOp0.NodeAlias = TEXT("pre_existing_0");
	InitialOp0.ExpressionType = TEXT("Multiply");
	InitialOp0.Properties = MakeShared<FJsonObject>();
	InitialOp0.Properties->SetNumberField(TEXT("const_b"), 1.0);
	FString AddErr;
	if (!TestTrue(TEXT("Pre-populates op 0"), SessionStore.AddOperation(SessionId, InitialOp0, AddErr))) return false;

	FVFXForgeMaterialStagedOperation InitialOp1;
	InitialOp1.Type = EVFXForgeMaterialStagedOperationType::AddComment;
	InitialOp1.NodeAlias = TEXT("pre_comment_0");
	InitialOp1.EditorX = 0;
	InitialOp1.EditorY = 0;
	InitialOp1.SizeX = 200;
	InitialOp1.SizeY = 200;
	InitialOp1.Properties = MakeShared<FJsonObject>();
	InitialOp1.Properties->SetStringField(TEXT("text"), TEXT("baseline note"));
	if (!TestTrue(TEXT("Pre-populates op 1"), SessionStore.AddOperation(SessionId, InitialOp1, AddErr))) return false;

	FVFXForgeMaterialEditSession BaselineSession;
	SessionStore.Get(SessionId, BaselineSession);
	const int32 InitialCount = BaselineSession.StagedOperations.Num();
	TestEqual(TEXT("Initial session count is 2"), InitialCount, 2);

	TArray<FString> BaselineSerializedOps;
	for (const FVFXForgeMaterialStagedOperation& Op : BaselineSession.StagedOperations)
	{
		BaselineSerializedOps.Add(SerializeOperation(Op));
	}

	const FString BaselineFingerprint = BaselineSession.BaselineFingerprint;
	const FString MaterialFingerprintBefore = FVFXForgeMaterialInspection::BuildGraphFingerprint(*Fixture.Material);
	const bool bPackageDirtyBefore = Fixture.Package->IsDirty();

	// Construct 50-node candidate batch where connection 48 (index 48) has invalid target pin
	TSharedRef<FJsonObject> BatchInput = MakeShared<FJsonObject>();
	BatchInput->SetStringField(TEXT("edit_session_id"), SessionId);

	TArray<TSharedPtr<FJsonValue>> Exprs;
	TArray<TSharedPtr<FJsonValue>> Conns;

	for (int32 Index = 0; Index < 50; ++Index)
	{
		const FString Alias = FString::Printf(TEXT("candidate_%d"), Index);
		TSharedRef<FJsonObject> Props = MakeShared<FJsonObject>();
		Props->SetNumberField(TEXT("const_b"), 1.0);
		Exprs.Add(MakeShared<FJsonValueObject>(MakeAddExprObj(Alias, TEXT("Multiply"), Index * 80, 0, Props)));

		if (Index > 0)
		{
			const FString PrevAlias = FString::Printf(TEXT("alias:candidate_%d"), Index - 1);
			const FString CurrAlias = FString::Printf(TEXT("alias:candidate_%d"), Index);
			const FString InputPin = (Index == 49) ? TEXT("InvalidNonexistentPinXYZ") : TEXT("A");
			Conns.Add(MakeShared<FJsonValueObject>(MakeConnObj(PrevAlias, 0, CurrAlias, InputPin)));
		}
	}

	BatchInput->SetArrayField(TEXT("expressions"), Exprs);
	BatchInput->SetArrayField(TEXT("connections"), Conns);

	TSharedPtr<FJsonObject> Result;
	const bool bSuccess = ExecuteBatchTool(Registry, BatchInput, Result);
	TestFalse(TEXT("Batch staging rejected due to invalid pin on last connection"), bSuccess);
	if (!TestTrue(TEXT("Result indicates failure"), Result.IsValid() && !Result->GetBoolField(TEXT("success"))))
	{
		return false;
	}
	TestEqual(TEXT("Error code is INVALID_TARGET_INPUT"), Result->GetStringField(TEXT("error_code")), FString(TEXT("INVALID_TARGET_INPUT")));
	TestEqual(TEXT("Reports failing array as connections"), Result->GetStringField(TEXT("array")), FString(TEXT("connections")));
	TestEqual(TEXT("Reports failing connection item index as 48"), Result->GetIntegerField(TEXT("item_index")), 48);
	TestEqual(TEXT("Reports target pin name"), Result->GetStringField(TEXT("pin")), FString(TEXT("InvalidNonexistentPinXYZ")));
	TestEqual(TEXT("Reports target ref"), Result->GetStringField(TEXT("ref")), FString(TEXT("alias:candidate_49")));
	TestEqual(TEXT("Staged pin hints suggest edit inspection"), Result->GetStringField(TEXT("suggested_next_tool")), FString(TEXT("get_material_edit")));
	TestEqual(TEXT("Pin hints preserve session identity"), Result->GetObjectField(TEXT("object_context"))->GetStringField(TEXT("edit_session_id")), SessionId);
	const auto& PinCandidates = Result->GetArrayField(TEXT("valid_candidates"));
	TestEqual(TEXT("Multiply has two verified input candidates"), PinCandidates.Num(), 2);
	if (PinCandidates.Num() == 2)
	{
		TestEqual(TEXT("Candidates sorted A"), PinCandidates[0]->AsObject()->GetStringField(TEXT("input_name")), FString(TEXT("A")));
		TestEqual(TEXT("Candidates sorted B"), PinCandidates[1]->AsObject()->GetStringField(TEXT("input_name")), FString(TEXT("B")));
		for (const auto& Candidate : PinCandidates)
			TestEqual(TEXT("Candidate retains exact staged reference"), Candidate->AsObject()->GetStringField(TEXT("reference")), FString(TEXT("alias:candidate_49")));
	}

	// Verify session operations, serialization, fingerprint, and package dirty flags are preserved exactly
	FVFXForgeMaterialEditSession PreservedSession;
	if (!TestTrue(TEXT("Retrieves preserved session"), SessionStore.Get(SessionId, PreservedSession))) return false;
	TestEqual(TEXT("Session operation count is preserved"), PreservedSession.StagedOperations.Num(), InitialCount);

	for (int32 Index = 0; Index < PreservedSession.StagedOperations.Num(); ++Index)
	{
		const FString CurrentSerialized = SerializeOperation(PreservedSession.StagedOperations[Index]);
		TestEqual(TEXT("Prior operation serialization unchanged"), CurrentSerialized, BaselineSerializedOps[Index]);
	}

	TestEqual(TEXT("Session baseline fingerprint unchanged"), PreservedSession.BaselineFingerprint, BaselineFingerprint);
	TestEqual(TEXT("Material graph fingerprint unchanged"), FVFXForgeMaterialInspection::BuildGraphFingerprint(*Fixture.Material), MaterialFingerprintBefore);
	TestEqual(TEXT("Package dirty state unchanged"), Fixture.Package->IsDirty(), bPackageDirtyBefore);

	return true;
}

// 3. Deep-copy caller properties mutation isolation
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialPhase1DeepCopyIsolationTest,
	"VFXForge.Material.Phase1.DeepCopyIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialPhase1DeepCopyIsolationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FPhase1Fixture Fixture;
	if (!TestTrue(TEXT("Fixture is valid"), Fixture.IsValid())) return false;

	FVFXForgeMaterialEditSessionStore SessionStore;
	FVFXForgeMaterialPlanStore PlanStore;
	FVFXForgeMaterialToolset Toolset(SessionStore, PlanStore);
	FVFXForgeToolRegistry Registry;
	SetupTestRegistry(Registry, Toolset);

	FString SessionId;
	if (!TestTrue(TEXT("Begins edit session"), Fixture.BeginSession(SessionStore, SessionId))) return false;

	TSharedRef<FJsonObject> CallerProps = MakeShared<FJsonObject>();
	CallerProps->SetNumberField(TEXT("const_b"), 1.0);

	TSharedRef<FJsonObject> CallerColor = MakeShared<FJsonObject>();
	CallerColor->SetNumberField(TEXT("r"), 1.0);
	CallerColor->SetNumberField(TEXT("g"), 0.5);
	CallerColor->SetNumberField(TEXT("b"), 0.2);

	TSharedRef<FJsonObject> CommentObj = MakeShared<FJsonObject>();
	CommentObj->SetStringField(TEXT("node_alias"), TEXT("comment_iso"));
	CommentObj->SetNumberField(TEXT("editor_x"), 0);
	CommentObj->SetNumberField(TEXT("editor_y"), 0);
	CommentObj->SetNumberField(TEXT("size_x"), 100);
	CommentObj->SetNumberField(TEXT("size_y"), 100);
	CommentObj->SetStringField(TEXT("text"), TEXT("original note"));
	CommentObj->SetObjectField(TEXT("color"), CallerColor);

	TSharedRef<FJsonObject> BatchInput = MakeShared<FJsonObject>();
	BatchInput->SetStringField(TEXT("edit_session_id"), SessionId);

	TArray<TSharedPtr<FJsonValue>> Exprs;
	Exprs.Add(MakeShared<FJsonValueObject>(MakeAddExprObj(TEXT("node_iso"), TEXT("Multiply"), 0, 0, CallerProps)));
	BatchInput->SetArrayField(TEXT("expressions"), Exprs);

	TArray<TSharedPtr<FJsonValue>> Comments;
	Comments.Add(MakeShared<FJsonValueObject>(CommentObj));
	BatchInput->SetArrayField(TEXT("comments"), Comments);

	TSharedPtr<FJsonObject> Result;
	if (!TestTrue(TEXT("Batch staging succeeds"), ExecuteBatchTool(Registry, BatchInput, Result))) return false;

	// Mutate caller's JSON objects in memory after staging
	CallerProps->SetNumberField(TEXT("const_b"), 999.0);
	CallerProps->SetStringField(TEXT("mutated_field"), TEXT("hacked"));
	CallerColor->SetNumberField(TEXT("r"), 0.0);

	// Retrieve stored session and assert stored properties are unmodified
	FVFXForgeMaterialEditSession StoredSession;
	if (!TestTrue(TEXT("Retrieves stored session"), SessionStore.Get(SessionId, StoredSession))) return false;
	if (!TestEqual(TEXT("Stored session has 2 operations"), StoredSession.StagedOperations.Num(), 2)) return false;

	const FVFXForgeMaterialStagedOperation& StagedExpr = StoredSession.StagedOperations[0];
	if (TestTrue(TEXT("Staged expression properties valid"), StagedExpr.Properties.IsValid()))
	{
		double StagedConstB = 0.0;
		TestTrue(TEXT("Stored const_b read"), StagedExpr.Properties->TryGetNumberField(TEXT("const_b"), StagedConstB));
		TestEqual(TEXT("Stored const_b remains 1.0"), StagedConstB, 1.0);
		TestFalse(TEXT("Stored properties does not contain caller-added mutated_field"), StagedExpr.Properties->HasField(TEXT("mutated_field")));
	}

	const FVFXForgeMaterialStagedOperation& StagedComment = StoredSession.StagedOperations[1];
	if (TestTrue(TEXT("Staged comment properties valid"), StagedComment.Properties.IsValid()))
	{
		const TSharedPtr<FJsonObject>* StoredColor = nullptr;
		if (TestTrue(TEXT("Stored color object exists"), StagedComment.Properties->TryGetObjectField(TEXT("color"), StoredColor) && StoredColor))
		{
			double StoredR = 0.0;
			TestTrue(TEXT("Stored color.r read"), (*StoredColor)->TryGetNumberField(TEXT("r"), StoredR));
			TestEqual(TEXT("Stored color.r remains 1.0"), StoredR, 1.0);
		}
	}

	return true;
}

// 4. Topology and syntax rejections: unknown alias, cycle, invalid properties, output index, comments validation
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialPhase1TopologyValidationTest,
	"VFXForge.Material.Phase1.TopologyValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialPhase1TopologyValidationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FPhase1Fixture Fixture;
	if (!TestTrue(TEXT("Fixture is valid"), Fixture.IsValid())) return false;

	FVFXForgeMaterialEditSessionStore SessionStore;
	FVFXForgeMaterialPlanStore PlanStore;
	FVFXForgeMaterialToolset Toolset(SessionStore, PlanStore);
	FVFXForgeToolRegistry Registry;
	SetupTestRegistry(Registry, Toolset);

	FString SessionId;
	if (!TestTrue(TEXT("Begins edit session"), Fixture.BeginSession(SessionStore, SessionId))) return false;

	// 4a. Unknown alias connection -> UNRESOLVED_SOURCE_REF, ref is SourceRef
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("edit_session_id"), SessionId);
		TArray<TSharedPtr<FJsonValue>> Exprs;
		Exprs.Add(MakeShared<FJsonValueObject>(MakeAddExprObj(TEXT("node_a"), TEXT("Sine"), 0, 0)));
		TArray<TSharedPtr<FJsonValue>> Conns;
		Conns.Add(MakeShared<FJsonValueObject>(MakeConnObj(TEXT("alias:ghost_node"), 0, TEXT("alias:node_a"), TEXT("Input"))));
		Input->SetArrayField(TEXT("expressions"), Exprs);
		Input->SetArrayField(TEXT("connections"), Conns);

		TSharedPtr<FJsonObject> Result;
		TestFalse(TEXT("Rejects unknown source alias"), ExecuteBatchTool(Registry, Input, Result));
		if (TestTrue(TEXT("Result exists"), Result.IsValid()))
		{
			TestEqual(TEXT("Unknown alias error code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("UNRESOLVED_SOURCE_REF")));
			TestEqual(TEXT("Diagnostic ref reports failing source ref"), Result->GetStringField(TEXT("ref")), FString(TEXT("alias:ghost_node")));
		}
	}

	// 4b. Cycle detection across batch
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("edit_session_id"), SessionId);
		TArray<TSharedPtr<FJsonValue>> Exprs;
		Exprs.Add(MakeShared<FJsonValueObject>(MakeAddExprObj(TEXT("cycle_a"), TEXT("Multiply"), 0, 0)));
		Exprs.Add(MakeShared<FJsonValueObject>(MakeAddExprObj(TEXT("cycle_b"), TEXT("Multiply"), 100, 0)));
		TArray<TSharedPtr<FJsonValue>> Conns;
		Conns.Add(MakeShared<FJsonValueObject>(MakeConnObj(TEXT("alias:cycle_a"), 0, TEXT("alias:cycle_b"), TEXT("A"))));
		Conns.Add(MakeShared<FJsonValueObject>(MakeConnObj(TEXT("alias:cycle_b"), 0, TEXT("alias:cycle_a"), TEXT("A"))));
		Input->SetArrayField(TEXT("expressions"), Exprs);
		Input->SetArrayField(TEXT("connections"), Conns);

		TSharedPtr<FJsonObject> Result;
		TestFalse(TEXT("Rejects circular dependency in batch"), ExecuteBatchTool(Registry, Input, Result));
		if (TestTrue(TEXT("Result exists"), Result.IsValid()))
		{
			TestEqual(TEXT("Cycle error code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("CYCLE_DETECTED")));
		}
	}

	// 4c. Invalid expression properties
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("edit_session_id"), SessionId);
		TArray<TSharedPtr<FJsonValue>> Exprs;
		TSharedRef<FJsonObject> BadProps = MakeShared<FJsonObject>();
		BadProps->SetStringField(TEXT("const_b"), TEXT("NotANumber"));
		Exprs.Add(MakeShared<FJsonValueObject>(MakeAddExprObj(TEXT("bad_prop_node"), TEXT("Multiply"), 0, 0, BadProps)));
		Input->SetArrayField(TEXT("expressions"), Exprs);

		TSharedPtr<FJsonObject> Result;
		TestFalse(TEXT("Rejects bad properties"), ExecuteBatchTool(Registry, Input, Result));
		if (TestTrue(TEXT("Result exists"), Result.IsValid()))
		{
			TestEqual(TEXT("Invalid properties error code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("INVALID_EXPRESSION_PROPERTIES")));
		}
	}

	// 4d. Output index out of range -> INVALID_OUTPUT_INDEX, ref is SourceRef
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("edit_session_id"), SessionId);
		TArray<TSharedPtr<FJsonValue>> Exprs;
		Exprs.Add(MakeShared<FJsonValueObject>(MakeAddExprObj(TEXT("src_node"), TEXT("Sine"), 0, 0)));
		Exprs.Add(MakeShared<FJsonValueObject>(MakeAddExprObj(TEXT("dst_node"), TEXT("Sine"), 100, 0)));
		TArray<TSharedPtr<FJsonValue>> Conns;
		Conns.Add(MakeShared<FJsonValueObject>(MakeConnObj(TEXT("alias:src_node"), 99, TEXT("alias:dst_node"), TEXT("Input"))));
		Input->SetArrayField(TEXT("expressions"), Exprs);
		Input->SetArrayField(TEXT("connections"), Conns);

		TSharedPtr<FJsonObject> Result;
		TestFalse(TEXT("Rejects out of range output index"), ExecuteBatchTool(Registry, Input, Result));
		if (TestTrue(TEXT("Result exists"), Result.IsValid()))
		{
			TestEqual(TEXT("Invalid output index error code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("INVALID_OUTPUT_INDEX")));
			TestEqual(TEXT("Diagnostic ref reports failing source ref"), Result->GetStringField(TEXT("ref")), FString(TEXT("alias:src_node")));
			const auto& OutputCandidates = Result->GetArrayField(TEXT("valid_candidates"));
			TestEqual(TEXT("Sine exposes one output candidate"), OutputCandidates.Num(), 1);
			if (OutputCandidates.Num() == 1) TestEqual(TEXT("Valid output index is zero"), OutputCandidates[0]->AsObject()->GetIntegerField(TEXT("output_index")), 0);
		}
	}

	// 4e. Duplicate alias in batch
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("edit_session_id"), SessionId);
		TArray<TSharedPtr<FJsonValue>> Exprs;
		Exprs.Add(MakeShared<FJsonValueObject>(MakeAddExprObj(TEXT("dup_alias"), TEXT("Sine"), 0, 0)));
		Exprs.Add(MakeShared<FJsonValueObject>(MakeAddExprObj(TEXT("dup_alias"), TEXT("Cosine"), 100, 0)));
		Input->SetArrayField(TEXT("expressions"), Exprs);

		TSharedPtr<FJsonObject> Result;
		TestFalse(TEXT("Rejects duplicate alias in batch"), ExecuteBatchTool(Registry, Input, Result));
		if (TestTrue(TEXT("Result exists"), Result.IsValid()))
		{
			TestEqual(TEXT("Duplicate alias error code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("DUPLICATE_NODE_ALIAS")));
		}
	}

	// 4f. Strict comment validation: invalid color or font_size rejected
	{
		// Non-object color
		TSharedRef<FJsonObject> InputColorStr = MakeShared<FJsonObject>();
		InputColorStr->SetStringField(TEXT("edit_session_id"), SessionId);
		TArray<TSharedPtr<FJsonValue>> Comments;
		TSharedRef<FJsonObject> BadColorComment = MakeShared<FJsonObject>();
		BadColorComment->SetStringField(TEXT("node_alias"), TEXT("bad_color_com"));
		BadColorComment->SetNumberField(TEXT("editor_x"), 0);
		BadColorComment->SetNumberField(TEXT("editor_y"), 0);
		BadColorComment->SetNumberField(TEXT("size_x"), 100);
		BadColorComment->SetNumberField(TEXT("size_y"), 100);
		BadColorComment->SetStringField(TEXT("text"), TEXT("note"));
		BadColorComment->SetStringField(TEXT("color"), TEXT("red"));
		Comments.Add(MakeShared<FJsonValueObject>(BadColorComment));
		InputColorStr->SetArrayField(TEXT("comments"), Comments);

		TSharedPtr<FJsonObject> Result;
		TestFalse(TEXT("Rejects string color in comment"), ExecuteBatchTool(Registry, InputColorStr, Result));
		if (TestTrue(TEXT("Result exists"), Result.IsValid()))
		{
			TestEqual(TEXT("Error code is INVALID_ARGUMENT"), Result->GetStringField(TEXT("error_code")), FString(TEXT("INVALID_ARGUMENT")));
		}

		// Color with string channel
		TSharedRef<FJsonObject> InputColorChan = MakeShared<FJsonObject>();
		InputColorChan->SetStringField(TEXT("edit_session_id"), SessionId);
		TArray<TSharedPtr<FJsonValue>> Comments2;
		TSharedRef<FJsonObject> BadChanComment = MakeShared<FJsonObject>();
		BadChanComment->SetStringField(TEXT("node_alias"), TEXT("bad_chan_com"));
		BadChanComment->SetNumberField(TEXT("editor_x"), 0);
		BadChanComment->SetNumberField(TEXT("editor_y"), 0);
		BadChanComment->SetNumberField(TEXT("size_x"), 100);
		BadChanComment->SetNumberField(TEXT("size_y"), 100);
		BadChanComment->SetStringField(TEXT("text"), TEXT("note"));
		TSharedRef<FJsonObject> ChanColor = MakeShared<FJsonObject>();
		ChanColor->SetStringField(TEXT("r"), TEXT("invalid_red"));
		ChanColor->SetNumberField(TEXT("g"), 1.0);
		ChanColor->SetNumberField(TEXT("b"), 1.0);
		BadChanComment->SetObjectField(TEXT("color"), ChanColor);
		Comments2.Add(MakeShared<FJsonValueObject>(BadChanComment));
		InputColorChan->SetArrayField(TEXT("comments"), Comments2);

		TestFalse(TEXT("Rejects non-numeric color channel in comment"), ExecuteBatchTool(Registry, InputColorChan, Result));

		// Non-integral or negative font_size
		TSharedRef<FJsonObject> InputFont = MakeShared<FJsonObject>();
		InputFont->SetStringField(TEXT("edit_session_id"), SessionId);
		TArray<TSharedPtr<FJsonValue>> Comments3;
		TSharedRef<FJsonObject> BadFontComment = MakeShared<FJsonObject>();
		BadFontComment->SetStringField(TEXT("node_alias"), TEXT("bad_font_com"));
		BadFontComment->SetNumberField(TEXT("editor_x"), 0);
		BadFontComment->SetNumberField(TEXT("editor_y"), 0);
		BadFontComment->SetNumberField(TEXT("size_x"), 100);
		BadFontComment->SetNumberField(TEXT("size_y"), 100);
		BadFontComment->SetStringField(TEXT("text"), TEXT("note"));
		BadFontComment->SetNumberField(TEXT("font_size"), -5);
		Comments3.Add(MakeShared<FJsonValueObject>(BadFontComment));
		InputFont->SetArrayField(TEXT("comments"), Comments3);

		TestFalse(TEXT("Rejects negative font size in comment"), ExecuteBatchTool(Registry, InputFont, Result));
	}

	return true;
}

// 5. Batch array caps and UTF-8 multibyte payload size limit
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialPhase1CapsAndPayloadTest,
	"VFXForge.Material.Phase1.CapsAndPayload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialPhase1CapsAndPayloadTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FPhase1Fixture Fixture;
	if (!TestTrue(TEXT("Fixture is valid"), Fixture.IsValid())) return false;

	FVFXForgeMaterialEditSessionStore SessionStore;
	FVFXForgeMaterialPlanStore PlanStore;
	FVFXForgeMaterialToolset Toolset(SessionStore, PlanStore);
	FVFXForgeToolRegistry Registry;
	SetupTestRegistry(Registry, Toolset);

	FString SessionId;
	if (!TestTrue(TEXT("Begins edit session"), Fixture.BeginSession(SessionStore, SessionId))) return false;

	// 5a. Expressions cap: 129 expressions rejected with EXPRESSION_LIMIT_EXCEEDED
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("edit_session_id"), SessionId);
		TArray<TSharedPtr<FJsonValue>> OverExprs;
		for (int32 Index = 0; Index < 129; ++Index)
		{
			OverExprs.Add(MakeShared<FJsonValueObject>(MakeAddExprObj(FString::Printf(TEXT("over_expr_%d"), Index), TEXT("Sine"), 0, 0)));
		}
		Input->SetArrayField(TEXT("expressions"), OverExprs);

		TSharedPtr<FJsonObject> Result;
		TestFalse(TEXT("Rejects batch with 129 expressions"), ExecuteBatchTool(Registry, Input, Result));
		if (TestTrue(TEXT("Result exists"), Result.IsValid()))
		{
			TestEqual(TEXT("Cap error code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("EXPRESSION_LIMIT_EXCEEDED")));
		}
	}

	// 5b. Connections cap: 257 connections rejected with CONNECTION_LIMIT_EXCEEDED
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("edit_session_id"), SessionId);
		TArray<TSharedPtr<FJsonValue>> Exprs;
		Exprs.Add(MakeShared<FJsonValueObject>(MakeAddExprObj(TEXT("c_src"), TEXT("Sine"), 0, 0)));
		Exprs.Add(MakeShared<FJsonValueObject>(MakeAddExprObj(TEXT("c_dst"), TEXT("Sine"), 100, 0)));
		TArray<TSharedPtr<FJsonValue>> OverConns;
		for (int32 Index = 0; Index < 257; ++Index)
		{
			OverConns.Add(MakeShared<FJsonValueObject>(MakeConnObj(TEXT("alias:c_src"), 0, TEXT("alias:c_dst"), TEXT("Input"))));
		}
		Input->SetArrayField(TEXT("expressions"), Exprs);
		Input->SetArrayField(TEXT("connections"), OverConns);

		TSharedPtr<FJsonObject> Result;
		TestFalse(TEXT("Rejects batch with 257 connections"), ExecuteBatchTool(Registry, Input, Result));
		if (TestTrue(TEXT("Result exists"), Result.IsValid()))
		{
			TestEqual(TEXT("Cap error code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("CONNECTION_LIMIT_EXCEEDED")));
		}
	}

	// 5c. Material outputs cap: 33 outputs rejected with MATERIAL_OUTPUT_LIMIT_EXCEEDED
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("edit_session_id"), SessionId);
		TArray<TSharedPtr<FJsonValue>> Exprs;
		Exprs.Add(MakeShared<FJsonValueObject>(MakeAddExprObj(TEXT("o_src"), TEXT("Sine"), 0, 0)));
		TArray<TSharedPtr<FJsonValue>> OverOutputs;
		for (int32 Index = 0; Index < 33; ++Index)
		{
			OverOutputs.Add(MakeShared<FJsonValueObject>(MakeOutputObj(TEXT("alias:o_src"), 0, TEXT("BaseColor"))));
		}
		Input->SetArrayField(TEXT("expressions"), Exprs);
		Input->SetArrayField(TEXT("material_outputs"), OverOutputs);

		TSharedPtr<FJsonObject> Result;
		TestFalse(TEXT("Rejects batch with 33 outputs"), ExecuteBatchTool(Registry, Input, Result));
		if (TestTrue(TEXT("Result exists"), Result.IsValid()))
		{
			TestEqual(TEXT("Cap error code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("MATERIAL_OUTPUT_LIMIT_EXCEEDED")));
		}
	}

	// 5d. Comments cap: 33 comments rejected with COMMENT_LIMIT_EXCEEDED
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("edit_session_id"), SessionId);
		TArray<TSharedPtr<FJsonValue>> OverComments;
		for (int32 Index = 0; Index < 33; ++Index)
		{
			TSharedRef<FJsonObject> Com = MakeShared<FJsonObject>();
			Com->SetStringField(TEXT("node_alias"), FString::Printf(TEXT("over_com_%d"), Index));
			Com->SetNumberField(TEXT("editor_x"), 0);
			Com->SetNumberField(TEXT("editor_y"), 0);
			Com->SetNumberField(TEXT("size_x"), 100);
			Com->SetNumberField(TEXT("size_y"), 100);
			Com->SetStringField(TEXT("text"), TEXT("com"));
			OverComments.Add(MakeShared<FJsonValueObject>(Com));
		}
		Input->SetArrayField(TEXT("comments"), OverComments);

		TSharedPtr<FJsonObject> Result;
		TestFalse(TEXT("Rejects batch with 33 comments"), ExecuteBatchTool(Registry, Input, Result));
		if (TestTrue(TEXT("Result exists"), Result.IsValid()))
		{
			TestEqual(TEXT("Cap error code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("COMMENT_LIMIT_EXCEEDED")));
		}
	}

	// 5e. Payload size limit with ASCII buffer using FString::ChrN (> 512 KiB)
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("edit_session_id"), SessionId);
		TArray<TSharedPtr<FJsonValue>> Comments;
		TSharedRef<FJsonObject> LargeComment = MakeShared<FJsonObject>();
		LargeComment->SetStringField(TEXT("node_alias"), TEXT("huge_comment"));
		LargeComment->SetNumberField(TEXT("editor_x"), 0);
		LargeComment->SetNumberField(TEXT("editor_y"), 0);
		LargeComment->SetNumberField(TEXT("size_x"), 100);
		LargeComment->SetNumberField(TEXT("size_y"), 100);
		LargeComment->SetStringField(TEXT("text"), FString::ChrN(550 * 1024, TEXT('A')));
		Comments.Add(MakeShared<FJsonValueObject>(LargeComment));
		Input->SetArrayField(TEXT("comments"), Comments);

		TSharedPtr<FJsonObject> Result;
		TestFalse(TEXT("Rejects ASCII payload > 512 KiB"), ExecuteBatchTool(Registry, Input, Result));
		if (TestTrue(TEXT("Result exists"), Result.IsValid()))
		{
			TestEqual(TEXT("Payload size limit error code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("PAYLOAD_SIZE_LIMIT_EXCEEDED")));
		}
	}

	// 5f. Payload size limit with multibyte UTF-8 characters (TCHAR count < 512K, but UTF-8 bytes > 512 KiB)
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("edit_session_id"), SessionId);
		TArray<TSharedPtr<FJsonValue>> Comments;
		TSharedRef<FJsonObject> MultibyteComment = MakeShared<FJsonObject>();
		MultibyteComment->SetStringField(TEXT("node_alias"), TEXT("mb_comment"));
		MultibyteComment->SetNumberField(TEXT("editor_x"), 0);
		MultibyteComment->SetNumberField(TEXT("editor_y"), 0);
		MultibyteComment->SetNumberField(TEXT("size_x"), 100);
		MultibyteComment->SetNumberField(TEXT("size_y"), 100);
		// Hiragana 'A' (\u3042) is 3 UTF-8 bytes. 200,000 characters = 600,000 UTF-8 bytes > 512 KiB.
		MultibyteComment->SetStringField(TEXT("text"), FString::ChrN(200 * 1024, TCHAR(0x3042)));
		Comments.Add(MakeShared<FJsonValueObject>(MultibyteComment));
		Input->SetArrayField(TEXT("comments"), Comments);

		TSharedPtr<FJsonObject> Result;
		TestFalse(TEXT("Rejects multibyte UTF-8 payload > 512 KiB"), ExecuteBatchTool(Registry, Input, Result));
		if (TestTrue(TEXT("Result exists"), Result.IsValid()))
		{
			TestEqual(TEXT("Multibyte payload size error code"), Result->GetStringField(TEXT("error_code")), FString(TEXT("PAYLOAD_SIZE_LIMIT_EXCEEDED")));
		}
	}

	return true;
}

// 6. Hard aggregate session cap (1024 operations including moves and comments) exact boundary and refusal
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialPhase1HardSessionCapTest,
	"VFXForge.Material.Phase1.HardSessionCap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialPhase1HardSessionCapTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FPhase1Fixture Fixture;
	if (!TestTrue(TEXT("Fixture is valid"), Fixture.IsValid())) return false;

	FVFXForgeMaterialEditSessionStore SessionStore;
	FVFXForgeMaterialPlanStore PlanStore;
	FVFXForgeMaterialToolset Toolset(SessionStore, PlanStore);
	FVFXForgeToolRegistry Registry;
	SetupTestRegistry(Registry, Toolset);

	FString SessionId;
	if (!TestTrue(TEXT("Begins edit session"), Fixture.BeginSession(SessionStore, SessionId))) return false;

	// Pre-populate session with 1022 operations directly via SessionStore.AddOperations
	TArray<FVFXForgeMaterialStagedOperation> BulkOps;
	BulkOps.Reserve(1022);
	for (int32 Index = 0; Index < 1022; ++Index)
	{
		FVFXForgeMaterialStagedOperation Op;
		if (Index % 2 == 0)
		{
			Op.Type = EVFXForgeMaterialStagedOperationType::AddExpression;
			Op.NodeAlias = FString::Printf(TEXT("bulk_node_%d"), Index);
			Op.ExpressionType = TEXT("Multiply");
			Op.Properties = MakeShared<FJsonObject>();
		}
		else
		{
			Op.Type = EVFXForgeMaterialStagedOperationType::AddComment;
			Op.NodeAlias = FString::Printf(TEXT("bulk_com_%d"), Index);
			Op.SizeX = 100;
			Op.SizeY = 100;
			Op.Properties = MakeShared<FJsonObject>();
			Op.Properties->SetStringField(TEXT("text"), TEXT("bulk"));
		}
		BulkOps.Add(MoveTemp(Op));
	}

	FString StoreErr;
	if (!TestTrue(TEXT("Bulk populates 1022 operations"), SessionStore.AddOperations(SessionId, BulkOps, StoreErr)))
	{
		return false;
	}

	FVFXForgeMaterialEditSession SessionCheck;
	SessionStore.Get(SessionId, SessionCheck);
	TestEqual(TEXT("Session has 1022 operations"), SessionCheck.StagedOperations.Num(), 1022);

	// Batch of 2 operations reaches exact 1024 boundary -> succeeds
	TSharedRef<FJsonObject> BatchAtCap = MakeShared<FJsonObject>();
	BatchAtCap->SetStringField(TEXT("edit_session_id"), SessionId);
	TArray<TSharedPtr<FJsonValue>> Exprs2;
	Exprs2.Add(MakeShared<FJsonValueObject>(MakeAddExprObj(TEXT("boundary_node_1"), TEXT("Sine"), 0, 0)));
	Exprs2.Add(MakeShared<FJsonValueObject>(MakeAddExprObj(TEXT("boundary_node_2"), TEXT("Sine"), 100, 0)));
	BatchAtCap->SetArrayField(TEXT("expressions"), Exprs2);

	TSharedPtr<FJsonObject> Result;
	if (!TestTrue(TEXT("Batch reaching exact 1024 limit succeeds"), ExecuteBatchTool(Registry, BatchAtCap, Result)))
	{
		return false;
	}

	SessionStore.Get(SessionId, SessionCheck);
	TestEqual(TEXT("Session has exactly 1024 operations"), SessionCheck.StagedOperations.Num(), 1024);

	// Attempting to stage 1 more operation via batch tool -> rejected with OPERATION_LIMIT_REACHED
	TSharedRef<FJsonObject> BatchOverCap = MakeShared<FJsonObject>();
	BatchOverCap->SetStringField(TEXT("edit_session_id"), SessionId);
	TArray<TSharedPtr<FJsonValue>> Exprs1;
	Exprs1.Add(MakeShared<FJsonValueObject>(MakeAddExprObj(TEXT("overflow_node"), TEXT("Sine"), 0, 0)));
	BatchOverCap->SetArrayField(TEXT("expressions"), Exprs1);

	TestFalse(TEXT("Batch exceeding 1024 limit rejected"), ExecuteBatchTool(Registry, BatchOverCap, Result));
	if (TestTrue(TEXT("Result exists"), Result.IsValid()))
	{
		TestEqual(TEXT("Error code is OPERATION_LIMIT_REACHED"), Result->GetStringField(TEXT("error_code")), FString(TEXT("OPERATION_LIMIT_REACHED")));
	}

	// Verify session remains at exactly 1024 operations (no partial addition)
	SessionStore.Get(SessionId, SessionCheck);
	TestEqual(TEXT("Session remains at 1024 operations"), SessionCheck.StagedOperations.Num(), 1024);

	// Direct SessionStore.AddOperations also refuses exceeding 1024
	TArray<FVFXForgeMaterialStagedOperation> OneOp;
	FVFXForgeMaterialStagedOperation DirectOp;
	DirectOp.Type = EVFXForgeMaterialStagedOperationType::AddExpression;
	DirectOp.NodeAlias = TEXT("direct_overflow");
	OneOp.Add(DirectOp);
	TestFalse(TEXT("Direct AddOperations refuses when full"), SessionStore.AddOperations(SessionId, OneOp, StoreErr));
	TestEqual(TEXT("Direct error is OPERATION_LIMIT_REACHED"), StoreErr, FString(TEXT("OPERATION_LIMIT_REACHED")));

	return true;
}

// 7. Plan budget alias max_staged_operations, default 120, strict type checks, conflicts, recipe cap
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialPhase1BudgetAliasTest,
	"VFXForge.Material.Phase1.BudgetAlias",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialPhase1BudgetAliasTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FVFXForgeMaterialPlanStore PlanStore;

	const auto MakePlanInput = [](const FString& Recipe)
	{
		TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		Input->SetStringField(TEXT("target_asset_path"), TEXT("/Game/VFX_QA/M_BudgetTest"));
		Input->SetStringField(TEXT("recipe"), Recipe);
		Input->SetStringField(TEXT("visual_class"), TEXT("budget_test_class"));
		Input->SetStringField(TEXT("representation"), TEXT("camera_facing_plane"));
		Input->SetStringField(TEXT("uv_space"), TEXT("centered_polar"));
		Input->SetStringField(TEXT("topology"), TEXT("hollow_radial_band"));
		Input->SetStringField(TEXT("motion_model"), TEXT("polar_uv_flow"));
		Input->SetStringField(TEXT("blend_mode"), TEXT("additive"));
		return Input;
	};

	// 7a. Default budget is 120, both fields emitted in ToJson
	{
		TSharedRef<FJsonObject> Input = MakePlanInput(TEXT("ElectricRadialRing2D"));
		TSharedPtr<FJsonObject> Result;
		if (!TestTrue(TEXT("Creates plan with default budget"), PlanStore.CreatePlan(Input, Result))) return false;
		TestEqual(TEXT("instruction_budget default is 120"), Result->GetIntegerField(TEXT("instruction_budget")), 120);
		TestEqual(TEXT("max_staged_operations default is 120"), Result->GetIntegerField(TEXT("max_staged_operations")), 120);
	}

	// 7b. Strict JSON type checking: finite integral double 120.0 accepted, string '120' / bool true rejected
	{
		// 120.0 accepted
		TSharedRef<FJsonObject> InputIntegralFloat = MakePlanInput(TEXT("GenericMaterial"));
		InputIntegralFloat->SetStringField(TEXT("representation"), TEXT("mesh_surface"));
		InputIntegralFloat->SetNumberField(TEXT("max_staged_operations"), 120.0);
		TSharedPtr<FJsonObject> Result;
		TestTrue(TEXT("Finite integral float 120.0 accepted"), PlanStore.CreatePlan(InputIntegralFloat, Result));

		// String '120' rejected for max_staged_operations
		TSharedRef<FJsonObject> InputStrNew = MakePlanInput(TEXT("GenericMaterial"));
		InputStrNew->SetStringField(TEXT("representation"), TEXT("mesh_surface"));
		InputStrNew->SetStringField(TEXT("max_staged_operations"), TEXT("120"));
		TestFalse(TEXT("String '120' rejected for max_staged_operations"), PlanStore.CreatePlan(InputStrNew, Result));

		// String '120' rejected for instruction_budget
		TSharedRef<FJsonObject> InputStrLegacy = MakePlanInput(TEXT("GenericMaterial"));
		InputStrLegacy->SetStringField(TEXT("representation"), TEXT("mesh_surface"));
		InputStrLegacy->SetStringField(TEXT("instruction_budget"), TEXT("120"));
		TestFalse(TEXT("String '120' rejected for instruction_budget"), PlanStore.CreatePlan(InputStrLegacy, Result));

		// Bool true rejected for max_staged_operations
		TSharedRef<FJsonObject> InputBoolNew = MakePlanInput(TEXT("GenericMaterial"));
		InputBoolNew->SetStringField(TEXT("representation"), TEXT("mesh_surface"));
		InputBoolNew->SetBoolField(TEXT("max_staged_operations"), true);
		TestFalse(TEXT("Bool true rejected for max_staged_operations"), PlanStore.CreatePlan(InputBoolNew, Result));

		// Bool true rejected for instruction_budget
		TSharedRef<FJsonObject> InputBoolLegacy = MakePlanInput(TEXT("GenericMaterial"));
		InputBoolLegacy->SetStringField(TEXT("representation"), TEXT("mesh_surface"));
		InputBoolLegacy->SetBoolField(TEXT("instruction_budget"), true);
		TestFalse(TEXT("Bool true rejected for instruction_budget"), PlanStore.CreatePlan(InputBoolLegacy, Result));
	}

	// 7c. Legacy instruction_budget alone
	{
		TSharedRef<FJsonObject> Input = MakePlanInput(TEXT("GenericMaterial"));
		Input->SetStringField(TEXT("representation"), TEXT("mesh_surface"));
		Input->SetNumberField(TEXT("instruction_budget"), 250);
		TSharedPtr<FJsonObject> Result;
		if (!TestTrue(TEXT("Creates plan with legacy budget"), PlanStore.CreatePlan(Input, Result))) return false;
		TestEqual(TEXT("instruction_budget is 250"), Result->GetIntegerField(TEXT("instruction_budget")), 250);
		TestEqual(TEXT("max_staged_operations matches 250"), Result->GetIntegerField(TEXT("max_staged_operations")), 250);
	}

	// 7d. New max_staged_operations alone
	{
		TSharedRef<FJsonObject> Input = MakePlanInput(TEXT("GenericMaterial"));
		Input->SetStringField(TEXT("representation"), TEXT("mesh_surface"));
		Input->SetNumberField(TEXT("max_staged_operations"), 300);
		TSharedPtr<FJsonObject> Result;
		if (!TestTrue(TEXT("Creates plan with new budget field"), PlanStore.CreatePlan(Input, Result))) return false;
		TestEqual(TEXT("max_staged_operations is 300"), Result->GetIntegerField(TEXT("max_staged_operations")), 300);
		TestEqual(TEXT("instruction_budget matches 300"), Result->GetIntegerField(TEXT("instruction_budget")), 300);
	}

	// 7e. Dual equal values accepted
	{
		TSharedRef<FJsonObject> Input = MakePlanInput(TEXT("GenericMaterial"));
		Input->SetStringField(TEXT("representation"), TEXT("mesh_surface"));
		Input->SetNumberField(TEXT("instruction_budget"), 400);
		Input->SetNumberField(TEXT("max_staged_operations"), 400);
		TSharedPtr<FJsonObject> Result;
		if (!TestTrue(TEXT("Creates plan with dual equal budget values"), PlanStore.CreatePlan(Input, Result))) return false;
		TestEqual(TEXT("max_staged_operations is 400"), Result->GetIntegerField(TEXT("max_staged_operations")), 400);
		TestEqual(TEXT("instruction_budget is 400"), Result->GetIntegerField(TEXT("instruction_budget")), 400);
	}

	// 7f. Dual conflicting values rejected with BUDGET_FIELD_CONFLICT
	{
		TSharedRef<FJsonObject> Input = MakePlanInput(TEXT("GenericMaterial"));
		Input->SetStringField(TEXT("representation"), TEXT("mesh_surface"));
		Input->SetNumberField(TEXT("instruction_budget"), 400);
		Input->SetNumberField(TEXT("max_staged_operations"), 500);
		TSharedPtr<FJsonObject> Result;
		TestFalse(TEXT("Rejects conflicting budget values"), PlanStore.CreatePlan(Input, Result));
		if (TestTrue(TEXT("Result exists"), Result.IsValid()))
		{
			TestEqual(TEXT("Conflict error code is BUDGET_FIELD_CONFLICT"), Result->GetStringField(TEXT("error_code")), FString(TEXT("BUDGET_FIELD_CONFLICT")));
		}
	}

	// 7g. Range checks: 0 rejected, 2001 rejected, fractional rejected
	{
		TSharedRef<FJsonObject> InputLow = MakePlanInput(TEXT("GenericMaterial"));
		InputLow->SetStringField(TEXT("representation"), TEXT("mesh_surface"));
		InputLow->SetNumberField(TEXT("max_staged_operations"), 0);
		TSharedPtr<FJsonObject> Result;
		TestFalse(TEXT("Rejects budget < 1"), PlanStore.CreatePlan(InputLow, Result));

		TSharedRef<FJsonObject> InputHigh = MakePlanInput(TEXT("GenericMaterial"));
		InputHigh->SetStringField(TEXT("representation"), TEXT("mesh_surface"));
		InputHigh->SetNumberField(TEXT("max_staged_operations"), 2001);
		TestFalse(TEXT("Rejects budget > 2000"), PlanStore.CreatePlan(InputHigh, Result));

		TSharedRef<FJsonObject> InputFloat = MakePlanInput(TEXT("GenericMaterial"));
		InputFloat->SetStringField(TEXT("representation"), TEXT("mesh_surface"));
		InputFloat->SetNumberField(TEXT("max_staged_operations"), 120.5);
		TestFalse(TEXT("Rejects fractional float budget"), PlanStore.CreatePlan(InputFloat, Result));
	}

	// 7h. ElectricRadialRing2D recipe cap 120 preserved even when requested higher
	{
		TSharedRef<FJsonObject> InputRing = MakePlanInput(TEXT("ElectricRadialRing2D"));
		InputRing->SetNumberField(TEXT("max_staged_operations"), 500);
		TSharedPtr<FJsonObject> Result;
		if (!TestTrue(TEXT("Creates ElectricRadialRing2D plan"), PlanStore.CreatePlan(InputRing, Result))) return false;
		TestEqual(TEXT("ElectricRadialRing2D caps instruction_budget at 120"), Result->GetIntegerField(TEXT("instruction_budget")), 120);
		TestEqual(TEXT("ElectricRadialRing2D caps max_staged_operations at 120"), Result->GetIntegerField(TEXT("max_staged_operations")), 120);
	}

	return true;
}

// 8. Nested item schema discovery (items omit edit_session_id, retain descriptions, required, and maxItems)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialPhase1NestedSchemaDiscoveryTest,
	"VFXForge.Material.Phase1.NestedSchemaDiscovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialPhase1NestedSchemaDiscoveryTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FVFXForgeMaterialEditSessionStore SessionStore;
	FVFXForgeMaterialPlanStore PlanStore;
	FVFXForgeMaterialToolset Toolset(SessionStore, PlanStore);
	FVFXForgeToolRegistry Registry;
	Toolset.RegisterTools(Registry);

	const TSharedRef<FJsonObject> Description = Registry.DescribeToolset(TEXT("Material"));
	const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
	if (!TestTrue(TEXT("Toolset describes tools"), Description->TryGetArrayField(TEXT("tools"), Tools) && Tools))
	{
		return false;
	}

	const TSharedPtr<FJsonObject>* BatchToolObj = nullptr;
	for (const TSharedPtr<FJsonValue>& ToolVal : *Tools)
	{
		const TSharedPtr<FJsonObject>* Obj = nullptr;
		if (ToolVal->TryGetObject(Obj) && Obj && (*Obj)->GetStringField(TEXT("name")) == TEXT("stage_batch_material_graph"))
		{
			BatchToolObj = Obj;
			break;
		}
	}

	if (!TestTrue(TEXT("stage_batch_material_graph found in described tools"), BatchToolObj && *BatchToolObj))
	{
		return false;
	}

	const TSharedPtr<FJsonObject>* SchemaObj = nullptr;
	if (!TestTrue(TEXT("Input schema exists"), (*BatchToolObj)->TryGetObjectField(TEXT("input_schema"), SchemaObj) && SchemaObj))
	{
		return false;
	}

	const TSharedPtr<FJsonObject>* PropertiesObj = nullptr;
	if (!TestTrue(TEXT("Schema properties exist"), (*SchemaObj)->TryGetObjectField(TEXT("properties"), PropertiesObj) && PropertiesObj))
	{
		return false;
	}

	// Verify expressions array property and nested item schema
	const TSharedPtr<FJsonObject>* ExprsProp = nullptr;
	if (TestTrue(TEXT("expressions array exists"), (*PropertiesObj)->TryGetObjectField(TEXT("expressions"), ExprsProp) && ExprsProp))
	{
		TestEqual(TEXT("expressions maxItems is 128"), (*ExprsProp)->GetIntegerField(TEXT("maxItems")), 128);
		const TSharedPtr<FJsonObject>* ItemsObj = nullptr;
		if (TestTrue(TEXT("expressions items object exists"), (*ExprsProp)->TryGetObjectField(TEXT("items"), ItemsObj) && ItemsObj))
		{
			const TSharedPtr<FJsonObject>* ItemProps = nullptr;
			if (TestTrue(TEXT("Item properties exist"), (*ItemsObj)->TryGetObjectField(TEXT("properties"), ItemProps) && ItemProps))
			{
				TestFalse(TEXT("Item properties omits edit_session_id"), (*ItemProps)->HasField(TEXT("edit_session_id")));
				TestTrue(TEXT("Item properties retains node_alias"), (*ItemProps)->HasField(TEXT("node_alias")));
				TestTrue(TEXT("Item properties retains expression_type"), (*ItemProps)->HasField(TEXT("expression_type")));
			}
			const TArray<TSharedPtr<FJsonValue>>* Required = nullptr;
			if (TestTrue(TEXT("Item required exists"), (*ItemsObj)->TryGetArrayField(TEXT("required"), Required) && Required))
			{
				bool bHasSessionIdInRequired = false;
				for (const TSharedPtr<FJsonValue>& Req : *Required)
				{
					if (Req->AsString() == TEXT("edit_session_id")) bHasSessionIdInRequired = true;
				}
				TestFalse(TEXT("Item required omits edit_session_id"), bHasSessionIdInRequired);
			}
		}
	}

	// Verify connections array maxItems is 256
	const TSharedPtr<FJsonObject>* ConnsProp = nullptr;
	if (TestTrue(TEXT("connections array exists"), (*PropertiesObj)->TryGetObjectField(TEXT("connections"), ConnsProp) && ConnsProp))
	{
		TestEqual(TEXT("connections maxItems is 256"), (*ConnsProp)->GetIntegerField(TEXT("maxItems")), 256);
	}

	// Verify material_outputs array maxItems is 32
	const TSharedPtr<FJsonObject>* OutputsProp = nullptr;
	if (TestTrue(TEXT("material_outputs array exists"), (*PropertiesObj)->TryGetObjectField(TEXT("material_outputs"), OutputsProp) && OutputsProp))
	{
		TestEqual(TEXT("material_outputs maxItems is 32"), (*OutputsProp)->GetIntegerField(TEXT("maxItems")), 32);
	}

	// Verify comments array maxItems is 32
	const TSharedPtr<FJsonObject>* CommentsProp = nullptr;
	if (TestTrue(TEXT("comments array exists"), (*PropertiesObj)->TryGetObjectField(TEXT("comments"), CommentsProp) && CommentsProp))
	{
		TestEqual(TEXT("comments maxItems is 32"), (*CommentsProp)->GetIntegerField(TEXT("maxItems")), 32);
	}

	return true;
}

// 9. Registry Knowledge Gate inheritance and refusal via real Gateway
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialPhase1KnowledgeGateTest,
	"VFXForge.Material.Phase1.KnowledgeGateRefusal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialPhase1KnowledgeGateTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FVFXForgeMaterialEditSessionStore SessionStore;
	FVFXForgeMaterialPlanStore PlanStore;
	FVFXForgeMaterialToolset Toolset(SessionStore, PlanStore);
	FVFXForgeKnowledgeGateway Gateway;
	FVFXForgeToolRegistry Registry;

	// Explicitly bind the real Gateway's ValidateApprovedAnalysis delegate to Registry
	Registry.SetKnowledgeGateValidator(
		FVFXForgeKnowledgeGateValidator::CreateRaw(
			&Gateway,
			&FVFXForgeKnowledgeGateway::ValidateApprovedAnalysis));
	Toolset.RegisterTools(Registry);

	// Attempt to call stage_batch_material_graph through Registry without an approved analysis_id
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("edit_session_id"), TEXT("material-edit:dummy"));

	TSharedPtr<FJsonObject> Result;
	const bool bExecuted = Registry.ExecuteTool(TEXT("Material"), TEXT("stage_batch_material_graph"), Input, Result);
	TestFalse(TEXT("stage_batch_material_graph via registry is refused without analysis_id"), bExecuted);
	if (TestTrue(TEXT("Result indicates failure"), Result.IsValid() && !Result->GetBoolField(TEXT("success"))))
	{
		TestEqual(TEXT("Error code is KNOWLEDGE_GATE_REQUIRED"), Result->GetStringField(TEXT("error_code")), FString(TEXT("KNOWLEDGE_GATE_REQUIRED")));
	}

	return true;
}

// 10. Transient commit and readback test using Constant wired to BaseColor
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialPhase1TransientCommitReadbackTest,
	"VFXForge.Material.Phase1.TransientCommitReadback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialPhase1TransientCommitReadbackTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FPhase1Fixture Fixture;
	if (!TestTrue(TEXT("Fixture is valid"), Fixture.IsValid())) return false;

	FVFXForgeMaterialEditSessionStore SessionStore;
	FVFXForgeMaterialPlanStore PlanStore;
	FVFXForgeMaterialToolset Toolset(SessionStore, PlanStore);
	FVFXForgeToolRegistry Registry;
	SetupTestRegistry(Registry, Toolset);

	// Create and approve an analysis plan for commit gate
	TSharedRef<FJsonObject> PlanInput = MakeShared<FJsonObject>();
	PlanInput->SetStringField(TEXT("target_asset_path"), Fixture.ObjectPath);
	PlanInput->SetStringField(TEXT("recipe"), TEXT("GenericMaterial"));
	PlanInput->SetStringField(TEXT("visual_class"), TEXT("commit_test"));
	PlanInput->SetStringField(TEXT("representation"), TEXT("camera_facing_plane"));
	PlanInput->SetStringField(TEXT("uv_space"), TEXT("standard_uv"));
	PlanInput->SetStringField(TEXT("topology"), TEXT("flat"));
	PlanInput->SetStringField(TEXT("motion_model"), TEXT("static"));
	PlanInput->SetStringField(TEXT("blend_mode"), TEXT("opaque"));
	PlanInput->SetNumberField(TEXT("max_staged_operations"), 120);

	TSharedPtr<FJsonObject> PlanResult;
	if (!TestTrue(TEXT("Creates plan"), PlanStore.CreatePlan(PlanInput, PlanResult))) return false;
	const FString PlanId = PlanResult->GetStringField(TEXT("plan_id"));

	TSharedRef<FJsonObject> ApproveInput = MakeShared<FJsonObject>();
	ApproveInput->SetStringField(TEXT("plan_id"), PlanId);
	if (!TestTrue(TEXT("Approves plan"), PlanStore.ApprovePlan(ApproveInput, PlanResult))) return false;

	FString SessionId;
	if (!TestTrue(TEXT("Begins edit session"), Fixture.BeginSession(SessionStore, SessionId))) return false;

	// Stage a valid batch using Constant { value: 1.0 } driving BaseColor
	TSharedRef<FJsonObject> BatchInput = MakeShared<FJsonObject>();
	BatchInput->SetStringField(TEXT("edit_session_id"), SessionId);

	TArray<TSharedPtr<FJsonValue>> Exprs;
	TSharedRef<FJsonObject> ConstProps = MakeShared<FJsonObject>();
	ConstProps->SetNumberField(TEXT("value"), 1.0);
	Exprs.Add(MakeShared<FJsonValueObject>(MakeAddExprObj(TEXT("const_color"), TEXT("Constant"), 0, 0, ConstProps)));

	TArray<TSharedPtr<FJsonValue>> Outputs;
	Outputs.Add(MakeShared<FJsonValueObject>(MakeOutputObj(TEXT("alias:const_color"), 0, TEXT("BaseColor"))));

	BatchInput->SetArrayField(TEXT("expressions"), Exprs);
	BatchInput->SetArrayField(TEXT("material_outputs"), Outputs);

	TSharedPtr<FJsonObject> BatchResult;
	if (!TestTrue(TEXT("Batch staging succeeds"), ExecuteBatchTool(Registry, BatchInput, BatchResult)))
	{
		return false;
	}

	// Commit session through Registry public commit_material_edit tool (save_asset = false)
	TSharedRef<FJsonObject> CommitInput = MakeShared<FJsonObject>();
	CommitInput->SetStringField(TEXT("edit_session_id"), SessionId);
	CommitInput->SetStringField(TEXT("material_plan_id"), PlanId);
	CommitInput->SetBoolField(TEXT("save_asset"), false);
	CommitInput->SetStringField(TEXT("analysis_id"), FixtureAnalysisId);

	TSharedPtr<FJsonObject> CommitResult;
	const bool bCommitted = Registry.ExecuteTool(TEXT("Material"), TEXT("commit_material_edit"), CommitInput, CommitResult);
	if (!TestTrue(TEXT("Public commit succeeds"), bCommitted && CommitResult.IsValid() && CommitResult->GetBoolField(TEXT("success"))))
	{
		return false;
	}

	// Readback from UMaterial: expressions collection contains Constant, and BaseColor is wired
	UMaterial* Mat = Fixture.Material;
	if (!TestNotNull(TEXT("Material exists"), Mat)) return false;

	bool bFoundConstant = false;
	for (UMaterialExpression* Expr : Mat->GetExpressionCollection().Expressions)
	{
		if (Expr && Expr->GetClass()->GetName() == TEXT("MaterialExpressionConstant"))
		{
			bFoundConstant = true;
			break;
		}
	}
	TestTrue(TEXT("Committed graph contains Constant expression"), bFoundConstant);
	const FExpressionInput* BaseColorInput = Mat->GetExpressionInputForProperty(MP_BaseColor);
	TestTrue(TEXT("BaseColor is wired to an expression"), BaseColorInput && BaseColorInput->Expression != nullptr);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
