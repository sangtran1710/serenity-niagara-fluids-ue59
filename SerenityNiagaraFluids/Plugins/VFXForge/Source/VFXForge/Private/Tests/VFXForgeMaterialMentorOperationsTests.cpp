#include "CoreMinimal.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionComment.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"
#include "VFXForgeMaterialEditSessionStore.h"
#include "VFXForgeMaterialMentorOperations.h"
#include "VFXForgeMaterialPlanStore.h"
#include "VFXForgeMaterialToolset.h"
#include "VFXForgeToolRegistry.h"

namespace
{
void DiscardScratchMaterial(UMaterial* Material)
{
	if (!Material)
	{
		return;
	}

	UPackage* Package = Material->GetOutermost();
	FAssetRegistryModule::AssetDeleted(Material);
	Material->ClearFlags(RF_Public | RF_Standalone);
	Material->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
	Material->MarkAsGarbage();
	if (Package)
	{
		Package->SetDirtyFlag(false);
	}
}

FString MakeExpressionHandle(const UMaterialExpression& Expression)
{
	return FString::Printf(TEXT("material-expression:%s"), *Expression.MaterialExpressionGuid.ToString());
}

double GetNumberField(const TSharedPtr<FJsonObject>& Object, const TCHAR* FieldName)
{
	double Value = -1.0;
	if (Object.IsValid())
	{
		Object->TryGetNumberField(FieldName, Value);
	}
	return Value;
}

double GetArrayCount(const TSharedPtr<FJsonObject>& Object, const TCHAR* FieldName)
{
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	return Object.IsValid() && Object->TryGetArrayField(FieldName, Values) && Values ? Values->Num() : -1.0;
}

TSharedPtr<FJsonObject> GetObjectField(const TSharedPtr<FJsonObject>& Object, const TCHAR* FieldName)
{
	const TSharedPtr<FJsonObject>* Value = nullptr;
	if (Object.IsValid() && Object->TryGetObjectField(FieldName, Value) && Value && Value->IsValid())
	{
		return *Value;
	}
	return nullptr;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialMentorGraphQueriesTest,
	"VFXForge.MaterialMentor.ReadOnlyGraphQueries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialMentorGraphQueriesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FString AssetName = FString::Printf(TEXT("M_MentorGraph_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	const FString PackageName = FString::Printf(TEXT("/Game/_VFXForge_QA_Scratch/%s"), *AssetName);
	const FString AssetPath = FString::Printf(TEXT("%s.%s"), *PackageName, *AssetName);
	UPackage* Package = CreatePackage(*PackageName);
	UMaterial* Material = NewObject<UMaterial>(Package, *AssetName, RF_Public | RF_Standalone);
	TestNotNull(TEXT("Scratch material was created"), Material);
	if (!Material)
	{
		return false;
	}

	UMaterialExpressionConstant* InsideSource = NewObject<UMaterialExpressionConstant>(Material);
	UMaterialExpressionConstant* OutsideSource = NewObject<UMaterialExpressionConstant>(Material);
	UMaterialExpressionMultiply* InsideMultiply = NewObject<UMaterialExpressionMultiply>(Material);
	for (UMaterialExpression* Expression : { static_cast<UMaterialExpression*>(InsideSource), static_cast<UMaterialExpression*>(OutsideSource), static_cast<UMaterialExpression*>(InsideMultiply) })
	{
		Expression->Material = Material;
		Expression->MaterialExpressionGuid = FGuid::NewGuid();
		Material->GetExpressionCollection().AddExpression(Expression);
	}
	InsideSource->MaterialExpressionEditorX = -512;
	InsideSource->MaterialExpressionEditorY = 0;
	OutsideSource->MaterialExpressionEditorX = 512;
	OutsideSource->MaterialExpressionEditorY = 0;
	InsideMultiply->MaterialExpressionEditorX = -256;
	InsideMultiply->MaterialExpressionEditorY = 0;
	InsideMultiply->A.Connect(0, InsideSource);
	InsideMultiply->B.Connect(0, OutsideSource);
	if (FExpressionInput* Emissive = Material->GetExpressionInputForProperty(MP_EmissiveColor))
	{
		Emissive->Connect(0, InsideMultiply);
	}

	UMaterialExpressionComment* Comment = NewObject<UMaterialExpressionComment>(Material);
	Comment->Material = Material;
	Comment->MaterialExpressionGuid = FGuid::NewGuid();
	Comment->Text = TEXT("POM core");
	Comment->MaterialExpressionEditorX = -600;
	Comment->MaterialExpressionEditorY = -100;
	Comment->SizeX = 500;
	Comment->SizeY = 300;
	Material->GetExpressionCollection().AddComment(Comment);

	TSharedPtr<FJsonObject> RegionResult;
	const bool bRegionInspected = FVFXForgeMaterialMentorOperations::InspectRegion(
		AssetPath,
		MakeExpressionHandle(*Comment),
		64,
		RegionResult);
	TestTrue(TEXT("Comment region can be inspected read-only"), bRegionInspected);
	TestEqual(TEXT("Region finds its two expressions"), GetNumberField(RegionResult, TEXT("returned_expression_count")), 2.0);
	TestEqual(TEXT("Region reports one internal connection"), GetArrayCount(RegionResult, TEXT("internal_connections")), 1.0);
	TestEqual(TEXT("Region reports one incoming connection"), GetArrayCount(RegionResult, TEXT("incoming_connections")), 1.0);
	TestEqual(TEXT("Region reports one outgoing Material output connection"), GetArrayCount(RegionResult, TEXT("outgoing_connections")), 1.0);

	TSharedPtr<FJsonObject> UpstreamResult;
	TestTrue(
		TEXT("Upstream trace succeeds"),
		FVFXForgeMaterialMentorOperations::TraceFlow(AssetPath, MakeExpressionHandle(*InsideMultiply), TEXT("upstream"), 8, 64, UpstreamResult));
	const TSharedPtr<FJsonObject> Upstream = GetObjectField(UpstreamResult, TEXT("upstream"));
	TestEqual(TEXT("Upstream trace contains start and two sources"), GetNumberField(Upstream, TEXT("returned_node_count")), 3.0);
	TestEqual(TEXT("Upstream trace contains two graph connections"), GetNumberField(Upstream, TEXT("returned_connection_count")), 2.0);

	TSharedPtr<FJsonObject> DownstreamResult;
	TestTrue(
		TEXT("Downstream trace succeeds"),
		FVFXForgeMaterialMentorOperations::TraceFlow(AssetPath, MakeExpressionHandle(*InsideSource), TEXT("downstream"), 8, 64, DownstreamResult));
	const TSharedPtr<FJsonObject> Downstream = GetObjectField(DownstreamResult, TEXT("downstream"));
	TestEqual(TEXT("Downstream trace contains source and multiply"), GetNumberField(Downstream, TEXT("returned_node_count")), 2.0);
	TestEqual(TEXT("Downstream trace includes the Material output edge"), GetNumberField(Downstream, TEXT("returned_connection_count")), 2.0);

	TSharedPtr<FJsonObject> OutputResult;
	TestTrue(
		TEXT("Material output supports upstream trace"),
		FVFXForgeMaterialMentorOperations::TraceFlow(AssetPath, TEXT("material_output:EmissiveColor"), TEXT("upstream"), 8, 64, OutputResult));
	const TSharedPtr<FJsonObject> OutputUpstream = GetObjectField(OutputResult, TEXT("upstream"));
	TestEqual(TEXT("Output trace contains its connected expression tree"), GetNumberField(OutputUpstream, TEXT("returned_node_count")), 3.0);
	TestEqual(TEXT("Output trace includes output connection"), GetNumberField(OutputUpstream, TEXT("returned_connection_count")), 3.0);

	TSharedPtr<FJsonObject> InvalidResult;
	TestFalse(
		TEXT("Unknown expression handle is rejected"),
		FVFXForgeMaterialMentorOperations::TraceFlow(AssetPath, TEXT("material-expression:00000000-0000-0000-0000-000000000000"), TEXT("upstream"), 8, 64, InvalidResult));
	FString ErrorCode;
	if (InvalidResult.IsValid())
	{
		InvalidResult->TryGetStringField(TEXT("error_code"), ErrorCode);
	}
	TestEqual(TEXT("Unknown handle reports EXPRESSION_NOT_FOUND"), ErrorCode, FString(TEXT("EXPRESSION_NOT_FOUND")));

	DiscardScratchMaterial(Material);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialMentorToolRegistrationTest,
	"VFXForge.MaterialMentor.ToolRegistration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialMentorToolRegistrationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FVFXForgeMaterialEditSessionStore SessionStore;
	FVFXForgeMaterialPlanStore PlanStore;
	FVFXForgeToolRegistry Registry;
	FVFXForgeMaterialToolset Toolset(SessionStore, PlanStore);
	Toolset.RegisterTools(Registry);

	const TSharedRef<FJsonObject> Description = Registry.DescribeToolset(TEXT("Material"));
	const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
	TSet<FString> ToolNames;
	TMap<FString, TSharedPtr<FJsonObject>> ToolDefinitions;
	if (Description->TryGetArrayField(TEXT("tools"), Tools) && Tools)
	{
		for (const TSharedPtr<FJsonValue>& ToolValue : *Tools)
		{
			const TSharedPtr<FJsonObject>* Tool = nullptr;
			if (ToolValue.IsValid() && ToolValue->TryGetObject(Tool) && Tool && Tool->IsValid())
			{
				FString Name;
				(*Tool)->TryGetStringField(TEXT("name"), Name);
				ToolNames.Add(Name);
				ToolDefinitions.Add(Name, *Tool);
			}
		}
	}
	TestTrue(TEXT("Material mentor context tool is registered"), ToolNames.Contains(TEXT("get_material_editor_context")));
	TestTrue(TEXT("Explicit editor reload tool is registered"), ToolNames.Contains(TEXT("refresh_material_editor_from_asset")));
	if (const TSharedPtr<FJsonObject>* Reload = ToolDefinitions.Find(TEXT("refresh_material_editor_from_asset")))
	{
		TestTrue(TEXT("Editor reload is Knowledge gated"), (*Reload)->GetBoolField(TEXT("requires_knowledge_gate")));
		const TSharedPtr<FJsonObject> Schema = GetObjectField(*Reload, TEXT("input_schema"));
		const TSharedPtr<FJsonObject> Properties = GetObjectField(Schema, TEXT("properties"));
		TestTrue(TEXT("Editor reload exposes explicit discard consent"), Properties.IsValid() && Properties->HasField(TEXT("discard_editor_changes")));
	}
	TestTrue(TEXT("Material mentor region tool is registered"), ToolNames.Contains(TEXT("inspect_material_region")));
	TestTrue(TEXT("Material mentor trace tool is registered"), ToolNames.Contains(TEXT("trace_material_flow")));
	for (const FString& MentorToolName : { TEXT("get_material_editor_context"), TEXT("inspect_material_region"), TEXT("trace_material_flow") })
	{
		const TSharedPtr<FJsonObject>* Tool = ToolDefinitions.Find(MentorToolName);
		TestNotNull(*FString::Printf(TEXT("%s has a manifest entry"), *MentorToolName), Tool ? Tool->Get() : nullptr);
		if (!Tool || !Tool->IsValid())
		{
			continue;
		}

		bool bRequiresKnowledgeGate = true;
		(*Tool)->TryGetBoolField(TEXT("requires_knowledge_gate"), bRequiresKnowledgeGate);
		TestFalse(*FString::Printf(TEXT("%s remains available without a Knowledge gate"), *MentorToolName), bRequiresKnowledgeGate);
	}
	return true;
}
