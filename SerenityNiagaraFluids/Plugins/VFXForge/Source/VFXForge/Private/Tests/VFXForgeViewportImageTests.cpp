#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "VFXForgeViewportImageUtils.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeViewportOpaquePngTest,
	"VFXForge.Scene.ViewportPngForcesOpaqueAlpha",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeViewportOpaquePngTest::RunTest(const FString& Parameters)
{
	const TArray<FColor> Expected = {
		FColor(17, 34, 51, 0),
		FColor(68, 85, 102, 0),
	};
	TArray<FColor> Pixels(Expected);
	const FString OutputDirectory = FPaths::ProjectSavedDir() / TEXT("VFXForge") / TEXT("Tests");
	IFileManager::Get().MakeDirectory(*OutputDirectory, true);
	const FString OutputPath = OutputDirectory / FString::Printf(
		TEXT("viewport_opaque_alpha_%s.png"),
		*FGuid::NewGuid().ToString(EGuidFormats::Digits));

	int64 FileSize = 0;
	FString Error;
	const bool bWritten = VFXForgeViewportImage::WriteOpaquePng(Pixels, FIntPoint(2, 1), OutputPath, FileSize, Error);
	TestTrue(*FString::Printf(TEXT("PNG writes successfully: %s"), *Error), bWritten);
	if (!bWritten) return false;

	TArray<uint8> Compressed;
	TestTrue(TEXT("PNG can be read back"), FFileHelper::LoadFileToArray(Compressed, *OutputPath));
	IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	const TSharedPtr<IImageWrapper> Wrapper = Module.CreateImageWrapper(EImageFormat::PNG);
	TArray64<uint8> Decoded;
	const bool bDecoded = Wrapper.IsValid()
		&& Wrapper->SetCompressed(Compressed.GetData(), Compressed.Num())
		&& Wrapper->GetRaw(ERGBFormat::BGRA, 8, Decoded);
	TestTrue(TEXT("PNG decodes as BGRA8"), bDecoded);
	if (bDecoded)
	{
		TestEqual(TEXT("decoded byte count"), Decoded.Num(), static_cast<int64>(Expected.Num() * sizeof(FColor)));
		for (int32 Index = 0; Index < Expected.Num(); ++Index)
		{
			const FColor& Actual = reinterpret_cast<const FColor*>(Decoded.GetData())[Index];
			TestEqual(*FString::Printf(TEXT("pixel %d red preserved"), Index), Actual.R, Expected[Index].R);
			TestEqual(*FString::Printf(TEXT("pixel %d green preserved"), Index), Actual.G, Expected[Index].G);
			TestEqual(*FString::Printf(TEXT("pixel %d blue preserved"), Index), Actual.B, Expected[Index].B);
			TestEqual(*FString::Printf(TEXT("pixel %d alpha opaque"), Index), Actual.A, static_cast<uint8>(255));
		}
	}

	IFileManager::Get().Delete(*OutputPath, false, true);
	return !HasAnyErrors();
}

#endif // WITH_DEV_AUTOMATION_TESTS
