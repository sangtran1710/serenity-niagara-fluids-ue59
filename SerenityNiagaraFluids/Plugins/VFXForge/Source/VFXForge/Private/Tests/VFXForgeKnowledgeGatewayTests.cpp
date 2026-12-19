#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "VFXForgeKnowledgeGateway.h"
#include "VFXForgeToolRegistry.h"
#include "VFXForgeOrganizationAudit.h"
#include "Serialization/JsonSerializer.h"
#include "Materials/Material.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "UObject/Package.h"


namespace
{
FString PlaybookTestRoot()
{
	return FPaths::Combine(FPaths::ProjectDir(), TEXT("Plugins/VFXForge/Docs"));
}

TArray<TSharedPtr<FJsonValue>> Strings(const TArray<FString>& Values)
{
	TArray<TSharedPtr<FJsonValue>> Result;
	for (const FString& Value : Values)
	{
		Result.Add(MakeShared<FJsonValueString>(Value));
	}
	return Result;
}

/** Effect-agnostic structure block: it says how the effect is built, not which effect it is. */
TSharedRef<FJsonObject> MakeVisualStructure()
{
	TSharedRef<FJsonObject> Structure = MakeShared<FJsonObject>();
	Structure->SetStringField(TEXT("silhouette"), TEXT("Closed convex outline with a soft outer boundary."));
	Structure->SetStringField(TEXT("topology"), TEXT("Flat surface, no shell or volume."));
	Structure->SetStringField(TEXT("spatial_organization"), TEXT("Radially organised around one centre."));
	Structure->SetStringField(TEXT("motion_model"), TEXT("Continuous scrolling plus a slow pulse."));
	Structure->SetStringField(TEXT("value_structure"), TEXT("Bright narrow core, rapid falloff to black."));
	Structure->SetStringField(TEXT("color_structure"), TEXT("Two-stop ramp driven by a single luminance mask."));
	Structure->SetArrayField(TEXT("layer_decomposition"), Strings({ TEXT("Base mask"), TEXT("Detail breakup"), TEXT("Tint ramp") }));
	Structure->SetArrayField(TEXT("representation_constraints"), Strings({ TEXT("No world position offset.") }));
	Structure->SetArrayField(TEXT("performance_constraints"), Strings({ TEXT("Stay under 120 base pass instructions.") }));
	return Structure;
}

TSharedRef<FJsonObject> MakeHypothesis(const FString& Id)
{
	TSharedRef<FJsonObject> Hypothesis = MakeShared<FJsonObject>();
	Hypothesis->SetStringField(TEXT("id"), Id);
	Hypothesis->SetStringField(TEXT("representation"), TEXT("camera_facing_plane"));
	Hypothesis->SetStringField(TEXT("rationale"), TEXT("The observed structure reads as a 2D mask rather than displaced geometry."));
	Hypothesis->SetArrayField(TEXT("implementation_steps"), Strings({ TEXT("Build the base mask."), TEXT("Animate and validate.") }));
	Hypothesis->SetArrayField(TEXT("expected_strengths"), Strings({ TEXT("Cheap and easy to iterate.") }));
	Hypothesis->SetArrayField(TEXT("failure_risks"), Strings({ TEXT("Breaks down at grazing camera angles.") }));
	return Hypothesis;
}

TSharedRef<FJsonObject> MakeAnalysisInput(const FString& KnowledgeRef)
{
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetStringField(TEXT("domain"), TEXT("material"));
	Input->SetStringField(TEXT("request_summary"), TEXT("Reproduce a reference effect inside the existing material budget."));
	Input->SetArrayField(TEXT("observations"), Strings({ TEXT("The visible effect is a hollow radial band on a flat camera-facing representation.") }));
	Input->SetArrayField(TEXT("knowledge_refs"), Strings({ KnowledgeRef }));
	Input->SetObjectField(TEXT("visual_structure"), MakeVisualStructure());
	Input->SetArrayField(TEXT("rejection_criteria"), Strings({ TEXT("Silhouette still mismatches after the layer set is complete.") }));

	TArray<TSharedPtr<FJsonValue>> Hypotheses;
	Hypotheses.Add(MakeShared<FJsonValueObject>(MakeHypothesis(TEXT("h1"))));
	Hypotheses.Add(MakeShared<FJsonValueObject>(MakeHypothesis(TEXT("h2"))));
	Input->SetArrayField(TEXT("hypotheses"), Hypotheses);
	return Input;
}

FString ReadStringField(const TSharedPtr<FJsonObject>& Result, const TCHAR* FieldName)
{
	FString Value;
	if (Result.IsValid())
	{
		Result->TryGetStringField(FieldName, Value);
	}
	return Value;
}

/** Returns the first indexed source_id for the test root, or an empty string. */
FString FirstSearchSourceId(FVFXForgeToolRegistry& Registry)
{
	TSharedPtr<FJsonObject> SearchResult;
	TSharedRef<FJsonObject> SearchInput = MakeShared<FJsonObject>();
	SearchInput->SetStringField(TEXT("query"), TEXT("Material"));
	if (!Registry.ExecuteTool(TEXT("Knowledge"), TEXT("search_playbook"), SearchInput, SearchResult))
	{
		return FString();
	}

	const TArray<TSharedPtr<FJsonValue>>* Results = nullptr;
	if (!SearchResult->TryGetArrayField(TEXT("results"), Results) || !Results || Results->Num() == 0)
	{
		return FString();
	}

	const TSharedPtr<FJsonObject>* FirstResult = nullptr;
	if (!(*Results)[0]->TryGetObject(FirstResult) || !FirstResult || !FirstResult->IsValid())
	{
		return FString();
	}
	return ReadStringField(*FirstResult, TEXT("source_id"));
}

bool ReadPlaybookContextFor(FVFXForgeToolRegistry& Registry, const FString& SourceId)
{
	TSharedPtr<FJsonObject> Result;
	TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
	Input->SetArrayField(TEXT("source_ids"), Strings({ SourceId }));
	return Registry.ExecuteTool(TEXT("Knowledge"), TEXT("read_playbook_context"), Input, Result);
}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeKnowledgeGatewayTest,
	"VFXForge.KnowledgeGateway.AnalysisLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeKnowledgeGatewayTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FVFXForgeKnowledgeGateway Gateway;
	Gateway.ConfigureRoots({ PlaybookTestRoot() });
	FVFXForgeToolRegistry Registry;
	Gateway.RegisterTools(Registry);

	const FString SourceId = FirstSearchSourceId(Registry);
	TestFalse(TEXT("Search returns at least one source_id"), SourceId.IsEmpty());
	if (SourceId.IsEmpty())
	{
		return false;
	}

	TSharedPtr<FJsonObject> Result;

	// search_playbook alone is not proof of reading.
	TestFalse(
		TEXT("Rejects a known but unread knowledge_ref"),
		Registry.ExecuteTool(TEXT("Knowledge"), TEXT("create_visual_analysis"), MakeAnalysisInput(SourceId), Result));
	TestEqual(
		TEXT("Unread reference error code"),
		ReadStringField(Result, TEXT("error_code")),
		FString(TEXT("KNOWLEDGE_REFERENCE_NOT_READ")));

	TestTrue(TEXT("Reads playbook context for the cited source"), ReadPlaybookContextFor(Registry, SourceId));
	TestTrue(
		TEXT("Creates draft visual analysis after reading context"),
		Registry.ExecuteTool(TEXT("Knowledge"), TEXT("create_visual_analysis"), MakeAnalysisInput(SourceId), Result));

	const FString AnalysisId = ReadStringField(Result, TEXT("analysis_id"));
	TestFalse(TEXT("Draft analysis is not yet approved"), Gateway.ValidateApprovedAnalysis(AnalysisId, TEXT("Scene"), TEXT("spawn_actor"), Result));

	// Validated content survives into get_visual_analysis.
	TSharedRef<FJsonObject> GetInput = MakeShared<FJsonObject>();
	GetInput->SetStringField(TEXT("analysis_id"), AnalysisId);
	TestTrue(TEXT("Reads analysis back"), Registry.ExecuteTool(TEXT("Knowledge"), TEXT("get_visual_analysis"), GetInput, Result));

	const TSharedPtr<FJsonObject>* StoredStructure = nullptr;
	TestTrue(
		TEXT("Analysis preserves visual_structure"),
		Result->TryGetObjectField(TEXT("visual_structure"), StoredStructure) && StoredStructure && StoredStructure->IsValid());
	if (StoredStructure && StoredStructure->IsValid())
	{
		TestEqual(
			TEXT("Preserves motion_model"),
			ReadStringField(*StoredStructure, TEXT("motion_model")),
			FString(TEXT("Continuous scrolling plus a slow pulse.")));

		const TArray<TSharedPtr<FJsonValue>>* Layers = nullptr;
		TestTrue(
			TEXT("Preserves layer_decomposition entries"),
			(*StoredStructure)->TryGetArrayField(TEXT("layer_decomposition"), Layers) && Layers && Layers->Num() == 3);
	}

	const TArray<TSharedPtr<FJsonValue>>* StoredRejection = nullptr;
	TestTrue(
		TEXT("Analysis preserves rejection_criteria"),
		Result->TryGetArrayField(TEXT("rejection_criteria"), StoredRejection) && StoredRejection && StoredRejection->Num() == 1);

	const TArray<TSharedPtr<FJsonValue>>* StoredHypotheses = nullptr;
	TestTrue(
		TEXT("Analysis preserves both hypotheses"),
		Result->TryGetArrayField(TEXT("hypotheses"), StoredHypotheses) && StoredHypotheses && StoredHypotheses->Num() == 2);

	TSharedRef<FJsonObject> ApproveInput = MakeShared<FJsonObject>();
	ApproveInput->SetStringField(TEXT("analysis_id"), AnalysisId);
	ApproveInput->SetStringField(TEXT("selected_hypothesis_id"), TEXT("h1"));
	TestTrue(TEXT("Approves selected hypothesis"), Registry.ExecuteTool(TEXT("Knowledge"), TEXT("approve_visual_analysis"), ApproveInput, Result));
	TestTrue(TEXT("Approved analysis unlocks mutation validation"), Gateway.ValidateApprovedAnalysis(AnalysisId, TEXT("Scene"), TEXT("spawn_actor"), Result));

	// Reset clears both analyses and the session read-state.
	Gateway.Reset();
	TestFalse(TEXT("Reset invalidates the approved analysis"), Gateway.ValidateApprovedAnalysis(AnalysisId, TEXT("Scene"), TEXT("spawn_actor"), Result));
	TestFalse(
		TEXT("Reset clears playbook read-state"),
		Registry.ExecuteTool(TEXT("Knowledge"), TEXT("create_visual_analysis"), MakeAnalysisInput(SourceId), Result));
	TestEqual(
		TEXT("Post-reset reference is treated as unread"),
		ReadStringField(Result, TEXT("error_code")),
		FString(TEXT("KNOWLEDGE_REFERENCE_NOT_READ")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeKnowledgeGatewayAnalysisDepthTest,
	"VFXForge.KnowledgeGateway.AnalysisDepth",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeKnowledgeGatewayAnalysisDepthTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FVFXForgeKnowledgeGateway Gateway;
	Gateway.ConfigureRoots({ PlaybookTestRoot() });
	FVFXForgeToolRegistry Registry;
	Gateway.RegisterTools(Registry);

	const FString SourceId = FirstSearchSourceId(Registry);
	TestFalse(TEXT("Search returns at least one source_id"), SourceId.IsEmpty());
	if (SourceId.IsEmpty() || !ReadPlaybookContextFor(Registry, SourceId))
	{
		return false;
	}

	TSharedPtr<FJsonObject> Result;
	const auto Create = [&Registry, &Result](const TSharedRef<FJsonObject>& Input)
	{
		return Registry.ExecuteTool(TEXT("Knowledge"), TEXT("create_visual_analysis"), Input, Result);
	};

	// Baseline stays valid so every rejection below isolates one defect.
	TestTrue(TEXT("Baseline analysis is accepted"), Create(MakeAnalysisInput(SourceId)));

	{
		TSharedRef<FJsonObject> Input = MakeAnalysisInput(SourceId);
		Input->RemoveField(TEXT("visual_structure"));
		TestFalse(TEXT("Rejects missing visual_structure"), Create(Input));
		TestEqual(
			TEXT("Missing visual_structure error code"),
			ReadStringField(Result, TEXT("error_code")),
			FString(TEXT("ANALYSIS_VISUAL_STRUCTURE_INVALID")));
	}

	{
		TSharedRef<FJsonObject> Input = MakeAnalysisInput(SourceId);
		TSharedRef<FJsonObject> Structure = MakeVisualStructure();
		Structure->SetStringField(TEXT("color_structure"), FString());
		Input->SetObjectField(TEXT("visual_structure"), Structure);
		TestFalse(TEXT("Rejects empty visual_structure string field"), Create(Input));
		TestEqual(
			TEXT("Empty structure string error code"),
			ReadStringField(Result, TEXT("error_code")),
			FString(TEXT("ANALYSIS_VISUAL_STRUCTURE_INVALID")));
		TestTrue(
			TEXT("Empty structure string message names the field"),
			ReadStringField(Result, TEXT("error_message")).Contains(TEXT("color_structure")));
	}

	{
		TSharedRef<FJsonObject> Input = MakeAnalysisInput(SourceId);
		TSharedRef<FJsonObject> Structure = MakeVisualStructure();
		Structure->SetArrayField(TEXT("performance_constraints"), Strings(TArray<FString>()));
		Input->SetObjectField(TEXT("visual_structure"), Structure);
		TestFalse(TEXT("Rejects empty visual_structure array field"), Create(Input));
		TestTrue(
			TEXT("Empty structure array message names the field"),
			ReadStringField(Result, TEXT("error_message")).Contains(TEXT("performance_constraints")));
	}

	{
		TSharedRef<FJsonObject> Input = MakeAnalysisInput(SourceId);
		TArray<TSharedPtr<FJsonValue>> Single;
		Single.Add(MakeShared<FJsonValueObject>(MakeHypothesis(TEXT("h1"))));
		Input->SetArrayField(TEXT("hypotheses"), Single);
		TestFalse(TEXT("Rejects a single hypothesis"), Create(Input));
		TestEqual(
			TEXT("Too few hypotheses error code"),
			ReadStringField(Result, TEXT("error_code")),
			FString(TEXT("ANALYSIS_HYPOTHESIS_COUNT_INVALID")));
	}

	{
		TSharedRef<FJsonObject> Input = MakeAnalysisInput(SourceId);
		TArray<TSharedPtr<FJsonValue>> Three;
		Three.Add(MakeShared<FJsonValueObject>(MakeHypothesis(TEXT("h1"))));
		Three.Add(MakeShared<FJsonValueObject>(MakeHypothesis(TEXT("h2"))));
		Three.Add(MakeShared<FJsonValueObject>(MakeHypothesis(TEXT("h3"))));
		Input->SetArrayField(TEXT("hypotheses"), Three);
		TestTrue(TEXT("Accepts three hypotheses"), Create(Input));

		Three.Add(MakeShared<FJsonValueObject>(MakeHypothesis(TEXT("h4"))));
		Input->SetArrayField(TEXT("hypotheses"), Three);
		TestFalse(TEXT("Rejects four hypotheses"), Create(Input));
		TestEqual(
			TEXT("Too many hypotheses error code"),
			ReadStringField(Result, TEXT("error_code")),
			FString(TEXT("ANALYSIS_HYPOTHESIS_COUNT_INVALID")));
	}

	{
		TSharedRef<FJsonObject> Input = MakeAnalysisInput(SourceId);
		TArray<TSharedPtr<FJsonValue>> Duplicates;
		Duplicates.Add(MakeShared<FJsonValueObject>(MakeHypothesis(TEXT("h1"))));
		Duplicates.Add(MakeShared<FJsonValueObject>(MakeHypothesis(TEXT("h1"))));
		Input->SetArrayField(TEXT("hypotheses"), Duplicates);
		TestFalse(TEXT("Rejects duplicate hypothesis ids"), Create(Input));
		TestEqual(
			TEXT("Duplicate hypothesis id error code"),
			ReadStringField(Result, TEXT("error_code")),
			FString(TEXT("ANALYSIS_HYPOTHESIS_ID_DUPLICATE")));
	}

	{
		TSharedRef<FJsonObject> Input = MakeAnalysisInput(SourceId);
		TSharedRef<FJsonObject> Incomplete = MakeHypothesis(TEXT("h2"));
		Incomplete->RemoveField(TEXT("failure_risks"));
		TArray<TSharedPtr<FJsonValue>> Hypotheses;
		Hypotheses.Add(MakeShared<FJsonValueObject>(MakeHypothesis(TEXT("h1"))));
		Hypotheses.Add(MakeShared<FJsonValueObject>(Incomplete));
		Input->SetArrayField(TEXT("hypotheses"), Hypotheses);
		TestFalse(TEXT("Rejects hypothesis without failure_risks"), Create(Input));
		TestEqual(
			TEXT("Missing failure_risks error code"),
			ReadStringField(Result, TEXT("error_code")),
			FString(TEXT("ANALYSIS_HYPOTHESIS_INVALID")));
		TestTrue(
			TEXT("Missing failure_risks message names the hypothesis"),
			ReadStringField(Result, TEXT("error_message")).Contains(TEXT("h2")));
	}

	{
		TSharedRef<FJsonObject> Input = MakeAnalysisInput(SourceId);
		TSharedRef<FJsonObject> Incomplete = MakeHypothesis(TEXT("h2"));
		Incomplete->SetArrayField(TEXT("expected_strengths"), Strings(TArray<FString>()));
		TArray<TSharedPtr<FJsonValue>> Hypotheses;
		Hypotheses.Add(MakeShared<FJsonValueObject>(MakeHypothesis(TEXT("h1"))));
		Hypotheses.Add(MakeShared<FJsonValueObject>(Incomplete));
		Input->SetArrayField(TEXT("hypotheses"), Hypotheses);
		TestFalse(TEXT("Rejects hypothesis with empty expected_strengths"), Create(Input));
		TestEqual(
			TEXT("Empty expected_strengths error code"),
			ReadStringField(Result, TEXT("error_code")),
			FString(TEXT("ANALYSIS_HYPOTHESIS_INVALID")));
	}

	{
		TSharedRef<FJsonObject> Input = MakeAnalysisInput(SourceId);
		Input->RemoveField(TEXT("rejection_criteria"));
		TestFalse(TEXT("Rejects missing rejection_criteria"), Create(Input));
		TestEqual(
			TEXT("Missing rejection_criteria error code"),
			ReadStringField(Result, TEXT("error_code")),
			FString(TEXT("ANALYSIS_REJECTION_CRITERIA_REQUIRED")));

		Input->SetArrayField(TEXT("rejection_criteria"), Strings(TArray<FString>()));
		TestFalse(TEXT("Rejects empty rejection_criteria"), Create(Input));
		TestEqual(
			TEXT("Empty rejection_criteria error code"),
			ReadStringField(Result, TEXT("error_code")),
			FString(TEXT("ANALYSIS_REJECTION_CRITERIA_REQUIRED")));
	}

	{
		TSharedRef<FJsonObject> Input = MakeAnalysisInput(SourceId);
		Input->SetArrayField(TEXT("knowledge_refs"), Strings({ TEXT("knowledge://does/not/exist.md") }));
		TestFalse(TEXT("Rejects unknown knowledge_ref"), Create(Input));
		TestEqual(
			TEXT("Unknown reference error code"),
			ReadStringField(Result, TEXT("error_code")),
			FString(TEXT("KNOWLEDGE_REFERENCE_NOT_FOUND")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOrganizationPlanAuditTest,"VFXForge.Knowledge.OrganizationPlan",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FOrganizationPlanAuditTest::RunTest(const FString&)
{
 auto Decode=[](const FString& Text){TSharedPtr<FJsonObject> J;FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),J);return J;};
 auto Profile=Decode(TEXT(R"JSON({"schema_version":1,"mode":"warn","effects_root":"/Game/BlueprintLab/Effects","ns_first":true,"plugin_parent_roots":["/NiagaraFluids/"],"asset_rules":{"system":{"prefix":"NS_","folder":""},"material":{"prefix":"M_","folder":"Materials"},"emitter":{"prefix":"NE_","folder":"Emitters"}}})JSON"));
 const FString PlanText=TEXT(R"JSON({"schema_version":1,"effect_name":"OrganizationProof","assets":[{"kind":"system","path":"/Game/BlueprintLab/Effects/OrganizationProof/NS_Proof"},{"kind":"material","path":"/Game/BlueprintLab/Effects/OrganizationProof/Materials/M_Proof"}],"emitters":[{"ownership":"embedded","system_path":"/Game/BlueprintLab/Effects/OrganizationProof/NS_Proof"},{"ownership":"plugin_parent","system_path":"/Game/BlueprintLab/Effects/OrganizationProof/NS_Proof","parent_path":"/NiagaraFluids/Emitters/NE_Template"}]})JSON");
 auto Plan=Decode(PlanText);
 auto Audit=VFXForgeOrganizationAudit::Evaluate(Profile,Plan);
 TestEqual(TEXT("Valid NS-first embedded/plugin parent plan passes"),Audit->GetStringField(TEXT("status")),FString(TEXT("pass")));
 auto Has=[](const TSharedPtr<FJsonObject>& A,const TCHAR* Code){return A->GetArrayField(TEXT("issues")).ContainsByPredicate([&](const auto& V){return V->AsObject()->GetStringField(TEXT("code"))==Code;});};
 Plan->GetArrayField(TEXT("assets"))[1]->AsObject()->SetStringField(TEXT("path"),TEXT("/Game/BlueprintLab/Effects/OrganizationProof/Materials/BadName"));
 Audit=VFXForgeOrganizationAudit::Evaluate(Profile,Plan);TestTrue(TEXT("Wrong prefix warned"),Has(Audit,TEXT("ASSET_PREFIX")));TestFalse(TEXT("Warn does not block"),Audit->GetBoolField(TEXT("blocking")));
 Plan=Decode(PlanText);Plan->GetArrayField(TEXT("assets"))[1]->AsObject()->SetStringField(TEXT("path"),TEXT("/Game/BlueprintLab/Effects/OrganizationProof/Elsewhere/M_Proof"));
 TestTrue(TEXT("Wrong folder warned"),Has(VFXForgeOrganizationAudit::Evaluate(Profile,Plan),TEXT("ASSET_FOLDER")));
 Audit=VFXForgeOrganizationAudit::Evaluate(Profile,nullptr);TestTrue(TEXT("Missing plan warned"),Has(Audit,TEXT("PLAN_MISSING")));TestFalse(TEXT("Missing plan preserves warn compatibility"),Audit->GetBoolField(TEXT("blocking")));
 Profile->SetStringField(TEXT("mode"),TEXT("enforce"));TestTrue(TEXT("Only explicit owner enforcement blocks"),VFXForgeOrganizationAudit::Evaluate(Profile,nullptr)->GetBoolField(TEXT("blocking")));
 Profile->SetStringField(TEXT("mode"),TEXT("typo"));TestFalse(TEXT("Invalid profile never enables enforcement"),VFXForgeOrganizationAudit::Evaluate(Profile,nullptr)->GetBoolField(TEXT("blocking")));Profile->SetStringField(TEXT("mode"),TEXT("warn"));
 Plan=Decode(PlanText);Plan->GetArrayField(TEXT("emitters"))[1]->AsObject()->SetStringField(TEXT("parent_path"),TEXT("/Unapproved/NE_Template"));TestTrue(TEXT("Unapproved plugin mount warned"),Has(VFXForgeOrganizationAudit::Evaluate(Profile,Plan),TEXT("PLUGIN_PARENT")));
 // End-of-turn path audit sees actual registry entries without editing them.
 if(FPaths::ProjectDir().Contains(TEXT("VFXForgeBlueprint_UE583_20261009")))
 {
  auto* Package=CreatePackage(TEXT("/Game/BlueprintLab/Effects/OrganizationProof/Materials/BadExisting"));
  auto* Material=NewObject<UMaterial>(Package,TEXT("BadExisting"),RF_Public|RF_Standalone);FAssetRegistryModule::AssetCreated(Material);
  const FString Before=Material->GetPathName();const bool Dirty=Package->IsDirty();
  Audit=VFXForgeOrganizationAudit::Evaluate(Profile,Decode(PlanText),true);
  TestTrue(TEXT("Existing unplanned bad prefix reported"),Has(Audit,TEXT("ASSET_PREFIX"))&&Has(Audit,TEXT("ASSET_UNPLANNED")));
  TestTrue(TEXT("Missing planned asset explicitly unknown"),Has(Audit,TEXT("ASSET_NOT_OBSERVED")));
  TestEqual(TEXT("Audit never renames"),Material->GetPathName(),Before);TestEqual(TEXT("Audit never dirties"),Package->IsDirty(),Dirty);
  FAssetRegistryModule::AssetDeleted(Material);
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOrganizationKnowledgeIntegrationTest,"VFXForge.Knowledge.OrganizationIntegration",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FOrganizationKnowledgeIntegrationTest::RunTest(const FString&)
{
 FVFXForgeKnowledgeGateway Gateway;Gateway.ConfigureRoots({PlaybookTestRoot()});FVFXForgeToolRegistry Registry;Gateway.RegisterTools(Registry);
 const FString Source=FirstSearchSourceId(Registry);auto Read=MakeShared<FJsonObject>();Read->SetArrayField(TEXT("source_ids"),Strings({Source}));TSharedPtr<FJsonObject> Result;
 if(!Registry.ExecuteTool(TEXT("Knowledge"),TEXT("read_playbook_context"),Read,Result))return false;
 if(!Registry.ExecuteTool(TEXT("Knowledge"),TEXT("create_visual_analysis"),MakeAnalysisInput(Source),Result))return false;
 TestTrue(TEXT("Existing analysis receives organization report"),Result->HasField(TEXT("organization_audit")));
 const FString ID=Result->GetStringField(TEXT("analysis_id"));auto Approve=MakeShared<FJsonObject>();Approve->SetStringField(TEXT("analysis_id"),ID);Approve->SetStringField(TEXT("selected_hypothesis_id"),TEXT("h1"));
 TestTrue(TEXT("Absent profile/plan keeps default warning nonblocking"),Registry.ExecuteTool(TEXT("Knowledge"),TEXT("approve_visual_analysis"),Approve,Result));
 TestTrue(TEXT("Existing mutation gate still accepts approved analysis in warn mode"),Gateway.ValidateApprovedAnalysis(ID,TEXT("Niagara"),TEXT("create_system"),Result));
 auto AuditInput=MakeShared<FJsonObject>();AuditInput->SetStringField(TEXT("analysis_id"),ID);
 TestTrue(TEXT("End-of-turn audit registered in Knowledge"),Registry.ExecuteTool(TEXT("Knowledge"),TEXT("audit_organization_plan"),AuditInput,Result));
 TestTrue(TEXT("End-of-turn audit is read-only"),Result->GetBoolField(TEXT("read_only")));
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKnowledgeLayerRoundTrip,"VFXForge.KnowledgeGateway.LayerContractRoundTrip",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FKnowledgeLayerRoundTrip::RunTest(const FString&){
 FVFXForgeKnowledgeGateway Gateway;Gateway.ConfigureRoots({PlaybookTestRoot()});FVFXForgeToolRegistry Registry;Gateway.RegisterTools(Registry);
 const FString Source=FirstSearchSourceId(Registry);if(Source.IsEmpty()||!ReadPlaybookContextFor(Registry,Source)){AddError(TEXT("Knowledge source unavailable"));return false;}
 auto Input=MakeAnalysisInput(Source);TSharedPtr<FJsonObject> Contract;
 const FString Json=TEXT(R"({"schema_version":1,"unlisted_light_emitters":"forbid","layers":[{"role_id":"head","emitter_handle_id":"11111111222222223333333344444444","renderer_type":"light","provenance":"user_stated","birth_trigger":"onset","allow_light":true,"expected":"Cone head only","position":{"space":"simulation","parameter_owner":"User.SpawnHeight","expected":"Source"},"evidence_refs":["user brief"]}]})");
 if(!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json),Contract))return false;
 Input->SetObjectField(TEXT("layer_contract"),Contract);TSharedPtr<FJsonObject> Result;
 if(!TestTrue(TEXT("Create analysis with typed contract"),Registry.ExecuteTool(TEXT("Knowledge"),TEXT("create_visual_analysis"),Input,Result)))return false;
 auto Read=MakeShared<FJsonObject>();Read->SetStringField(TEXT("analysis_id"),Result->GetStringField(TEXT("analysis_id")));
 TestTrue(TEXT("Read persisted analysis"),Registry.ExecuteTool(TEXT("Knowledge"),TEXT("get_visual_analysis"),Read,Result));
 TestEqual(TEXT("Role persists without inferred approval"),Result->GetObjectField(TEXT("layer_contract"))->GetArrayField(TEXT("layers"))[0]->AsObject()->GetStringField(TEXT("provenance")),FString(TEXT("user_stated")));
 Contract->SetNumberField(TEXT("schema_version"),2);
 TestFalse(TEXT("Invalid contract cannot enter store"),Registry.ExecuteTool(TEXT("Knowledge"),TEXT("create_visual_analysis"),Input,Result));
 return true;
}


