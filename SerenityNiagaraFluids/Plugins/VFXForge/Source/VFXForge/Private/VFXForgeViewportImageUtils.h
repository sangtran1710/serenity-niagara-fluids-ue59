#pragma once

#include "CoreMinimal.h"

namespace VFXForgeViewportImage
{
void ForceOpaqueAlpha(TArray<FColor>& Pixels);

bool WriteOpaquePng(
	TArray<FColor>& Pixels,
	const FIntPoint& Size,
	const FString& FilePath,
	int64& OutFileSize,
	FString& OutError);
}
