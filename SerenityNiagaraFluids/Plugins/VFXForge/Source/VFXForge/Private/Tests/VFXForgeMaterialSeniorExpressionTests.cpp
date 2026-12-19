#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Materials/MaterialExpressionBumpOffset.h"
#include "Materials/MaterialExpressionSceneTexture.h"
#include "Materials/MaterialExpressionVertexNormalWS.h"
#include "Materials/MaterialExpressionObjectPositionWS.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "Materials/MaterialExpressionCameraPositionWS.h"
#include "Materials/MaterialExpressionPixelDepth.h"
#include "Materials/MaterialExpressionNormalize.h"
#include "Misc/AutomationTest.h"
#include "VFXForgeMaterialOperationModel.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeSeniorExpressionMetadataTest,
	"VFXForge.Material.SeniorExpressions.Metadata", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeSeniorExpressionMetadataTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const TArray<TPair<FString, UClass*>> Expected = {
		{ TEXT("VertexNormalWS"), UMaterialExpressionVertexNormalWS::StaticClass() },
		{ TEXT("ObjectPositionWS"), UMaterialExpressionObjectPositionWS::StaticClass() },
		{ TEXT("WorldPosition"), UMaterialExpressionWorldPosition::StaticClass() },
		{ TEXT("CameraPositionWS"), UMaterialExpressionCameraPositionWS::StaticClass() },
		{ TEXT("PixelDepth"), UMaterialExpressionPixelDepth::StaticClass() },
		{ TEXT("BumpOffset"), UMaterialExpressionBumpOffset::StaticClass() },
		{ TEXT("Normalize"), UMaterialExpressionNormalize::StaticClass() },
		{ TEXT("SceneTexture"), UMaterialExpressionSceneTexture::StaticClass() } };
	for (const auto& Entry : Expected)
	{
		TestEqual(Entry.Key + TEXT(" resolves"), FVFXForgeMaterialOperationModel::ResolveExpressionClass(Entry.Key), Entry.Value);
		TestTrue(Entry.Key + TEXT(" has output"), FVFXForgeMaterialOperationModel::GetSemanticOutputCount(Entry.Key) > 0);
	}
	TSharedRef<FJsonObject> Scene = MakeShared<FJsonObject>();
	Scene->SetNumberField(TEXT("scene_texture_id"), 1);
	Scene->SetBoolField(TEXT("filtered"), true);
	FString Error;
	TestTrue(TEXT("SceneTexture accepts SceneDepth"), FVFXForgeMaterialOperationModel::ValidateExpressionProperties(TEXT("SceneTexture"), Scene, Error));
	Scene->SetNumberField(TEXT("scene_texture_id"), 32);
	Error.Reset();
	TestFalse(TEXT("SceneTexture rejects reserved user texture IDs"), FVFXForgeMaterialOperationModel::ValidateExpressionProperties(TEXT("SceneTexture"), Scene, Error));
	TestTrue(TEXT("PixelDepthOffset is an allowed output"), FVFXForgeMaterialOperationModel::GetAllowedMaterialInputs().Contains(TEXT("PixelDepthOffset")));
	return true;
}
