#if WITH_DEV_AUTOMATION_TESTS
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/AutomationTest.h"
#include "VFXForgeBlueprintToolset.h"
#include "VFXForgeToolRegistry.h"
#include "VFXForgeMaterialInspection.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/Package.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeBlueprintGateAuditTest,
	"VFXForge.Audit.BlueprintGate", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeBlueprintGateAuditTest::RunTest(const FString& Parameters)
{
	FVFXForgeToolRegistry Registry;
	FVFXForgeBlueprintToolset Blueprint;
	Blueprint.RegisterTools(Registry);
	const TSharedRef<FJsonObject> Manifest = Registry.GetFullManifest();
	for (const TSharedPtr<FJsonValue>& Toolset : Manifest->GetArrayField(TEXT("toolsets")))
	{
		for (const TSharedPtr<FJsonValue>& Entry : Toolset->AsObject()->GetArrayField(TEXT("tools")))
		{
			const TSharedPtr<FJsonObject> Tool = Entry->AsObject();
			const FString Name = Tool->GetStringField(TEXT("name"));
			const bool bRead = Name == TEXT("inspect_blueprint_graph")
				|| Name == TEXT("plan_blueprint_graph_edit")
				|| Name == TEXT("inspect_blueprint_structure")
				|| Name == TEXT("inspect_blueprint_cached_defaults")
				|| Name == TEXT("inspect_blueprint_dependencies")
				|| Name == TEXT("inspect_camera_shake_blueprint");
			TestEqual(*Name, Tool->GetBoolField(TEXT("requires_knowledge_gate")), !bRead);
			if (Name == TEXT("arrange_blueprint_graphs"))
			{
				TestEqual(TEXT("save_asset boolean schema"), Tool->GetObjectField(TEXT("input_schema"))->GetObjectField(TEXT("properties"))->GetObjectField(TEXT("save_asset"))->GetStringField(TEXT("type")), FString(TEXT("boolean")));
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeMaterialOutputBudgetTest,
	"VFXForge.Audit.MaterialOutputBudget", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeMaterialOutputBudgetTest::RunTest(const FString& Parameters)
{
	UMaterial* Material = NewObject<UMaterial>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UMaterial::StaticClass(), TEXT("ForgeBudgetTest")));
	for (int32 Index = 0; Index < 100; ++Index)
	{
		UMaterialExpressionConstant* Node = NewObject<UMaterialExpressionConstant>(Material);
		Node->MaterialExpressionGuid = FGuid::NewGuid();
		Node->Desc = FString::ChrN(1000, TEXT('x'));
		Material->GetExpressionCollection().AddExpression(Node);
	}
	TSharedPtr<FJsonObject> Result;
	TestTrue(TEXT("Inspect succeeds"), FVFXForgeMaterialInspection::Inspect(Material->GetPathName(), 100, Result));
	if (!Result.IsValid()) return false;
	FString Json;
	FJsonSerializer::Serialize(Result.ToSharedRef(), TJsonWriterFactory<>::Create(&Json));
	TestTrue(TEXT("Response bounded"), Json.Len() <= 48000);
	TestTrue(TEXT("Partial output disclosed"), Result->GetBoolField(TEXT("size_limited")));
	TestTrue(TEXT("Continuation provided"), Result->HasField(TEXT("continuation_hint")));
	TestEqual(TEXT("Inspection preserves all nodes"), Material->GetExpressionCollection().Expressions.Num(), 100);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeMaterialPagedInspectionTest,
	"VFXForge.Audit.MaterialPagedInspection", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVFXForgeMaterialPagedInspectionTest::RunTest(const FString& Parameters)
{
	UMaterial* Material = NewObject<UMaterial>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UMaterial::StaticClass(), TEXT("ForgePagingTest")));
	TArray<FString> Handles;
	for (int32 Index = 0; Index < 100; ++Index)
	{
		UMaterialExpressionConstant* Node = NewObject<UMaterialExpressionConstant>(Material);
		Node->MaterialExpressionGuid = FGuid::NewGuid();
		Node->R = static_cast<float>(Index);
		Node->Desc = FString::ChrN(1000, TEXT('x'));
		Material->GetExpressionCollection().AddExpression(Node);
		Handles.Add(FString::Printf(TEXT("material-expression:%s"), *Node->MaterialExpressionGuid.ToString()));
	}

	// Page through the whole graph: every returned node must carry its inline value.
	TSet<FString> Seen;
	int32 Offset = 0;
	int32 Pages = 0;
	while (Pages++ < 100)
	{
		FVFXForgeMaterialInspection::FInspectOptions Options;
		Options.MaxNodes = FVFXForgeMaterialInspection::HardMaxNodes;
		Options.Offset = Offset;
		TSharedPtr<FJsonObject> Page;
		if (!TestTrue(TEXT("Page succeeds"), FVFXForgeMaterialInspection::Inspect(Material->GetPathName(), Options, Page)) || !Page.IsValid()) return false;
		FString Json;
		FJsonSerializer::Serialize(Page.ToSharedRef(), TJsonWriterFactory<>::Create(&Json));
		TestTrue(TEXT("Page bounded"), Json.Len() <= 48000);
		TestFalse(TEXT("Inline values kept"), Page->GetBoolField(TEXT("recipe_properties_omitted")));
		for (const TSharedPtr<FJsonValue>& Value : Page->GetArrayField(TEXT("expressions")))
		{
			const TSharedPtr<FJsonObject> Expression = Value->AsObject();
			TestTrue(TEXT("Node has recipe_properties"), Expression->HasField(TEXT("recipe_properties")));
			Seen.Add(Expression->GetStringField(TEXT("node_handle")));
		}
		if (!Page->HasField(TEXT("next_offset")))
		{
			TestFalse(TEXT("Last page not truncated"), Page->GetBoolField(TEXT("truncated")));
			break;
		}
		const int32 Next = static_cast<int32>(Page->GetNumberField(TEXT("next_offset")));
		if (!TestTrue(TEXT("Paging advances"), Next > Offset)) return false;
		Offset = Next;
	}
	TestTrue(TEXT("Needed more than one page"), Pages > 1);
	TestEqual(TEXT("Paging covers every node"), Seen.Num(), 100);

	// Exact handle selection returns just the requested nodes, in graph order.
	FVFXForgeMaterialInspection::FInspectOptions ByHandle;
	ByHandle.NodeHandles = { Handles[97], Handles[3], TEXT("material-expression:00000000000000000000000000000000") };
	TSharedPtr<FJsonObject> Selected;
	TestTrue(TEXT("Handle selection succeeds"), FVFXForgeMaterialInspection::Inspect(Material->GetPathName(), ByHandle, Selected));
	if (!Selected.IsValid()) return false;
	const TArray<TSharedPtr<FJsonValue>>& Picked = Selected->GetArrayField(TEXT("expressions"));
	if (TestEqual(TEXT("Two known handles returned"), Picked.Num(), 2))
	{
		TestEqual(TEXT("Graph order kept"), Picked[0]->AsObject()->GetStringField(TEXT("node_handle")), Handles[3]);
		TestTrue(TEXT("Selected node has inline values"), Picked[1]->AsObject()->HasField(TEXT("recipe_properties")));
	}
	TestEqual(TEXT("Unknown handle reported"), Selected->GetArrayField(TEXT("missing_node_handles")).Num(), 1);
	return true;
}
#endif
