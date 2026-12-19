#include "VFXForgeViewportImageUtils.h"

#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/FileHelper.h"
#include "Modules/ModuleManager.h"

namespace VFXForgeViewportImage
{
void ForceOpaqueAlpha(TArray<FColor>& Pixels)
{
	for (FColor& Pixel : Pixels)
	{
		Pixel.A = 255;
	}
}

bool WriteOpaquePng(
	TArray<FColor>& Pixels,
	const FIntPoint& Size,
	const FString& FilePath,
	int64& OutFileSize,
	FString& OutError)
{
	if (Size.X <= 0 || Size.Y <= 0 || Pixels.Num() != Size.X * Size.Y)
	{
		OutError = TEXT("Viewport returned an invalid bitmap size.");
		return false;
	}

	ForceOpaqueAlpha(Pixels);
	IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	const TSharedPtr<IImageWrapper> ImageWrapper = ImageWrapperModule.CreateImageWrapper(EImageFormat::PNG);
	if (!ImageWrapper.IsValid()
		|| !ImageWrapper->SetRaw(Pixels.GetData(), Pixels.Num() * sizeof(FColor), Size.X, Size.Y, ERGBFormat::BGRA, 8)
		|| !FFileHelper::SaveArrayToFile(ImageWrapper->GetCompressed(0), *FilePath))
	{
		OutError = FString::Printf(TEXT("Could not encode/write PNG to: %s"), *FilePath);
		return false;
	}

	OutFileSize = IFileManager::Get().FileSize(*FilePath);
	if (OutFileSize <= 0)
	{
		OutError = FString::Printf(TEXT("PNG was not written as a non-empty file: %s"), *FilePath);
		return false;
	}
	return true;
}
}
