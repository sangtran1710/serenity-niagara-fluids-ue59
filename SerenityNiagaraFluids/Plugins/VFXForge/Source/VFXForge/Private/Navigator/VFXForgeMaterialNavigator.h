#pragma once

#include "CoreMinimal.h"

class UMaterial;
class UMaterialExpression;

struct FVFXForgeNavigatorTarget
{
	FString AssetPath;
	FString ObjectPath;
	FName ExpressionName;
	FString Label;
	FString SearchText;
	FString ParameterName;
	FString ExpressionClass;
	int32 EditorX = 0;
	int32 EditorY = 0;
	bool bIsComment = false;
	TWeakObjectPtr<UMaterialExpression> Expression;

};

class FVFXForgeMaterialNavigator
{
public:
	static bool GetSelectedTargets(UObject& Material, TArray<TSharedPtr<FVFXForgeNavigatorTarget>>& OutTargets, FString& OutError);
	static FString BuildCompactContext(UObject& Material, const TArray<TSharedPtr<FVFXForgeNavigatorTarget>>& Targets);
	static UObject* LoadMaterial(const FString& AssetPath, FString& OutError);
	static UObject* GetForegroundMaterial(FString& OutError);
	static bool GetSelectedTarget(UObject& Material, TSharedPtr<FVFXForgeNavigatorTarget>& OutTarget, FString& OutError);
	static bool ArrangeSelectedNodes(UObject& ExpectedMaterial, FString& OutError, int32& OutMovedCount);
	static void FindTargets(UObject& Material, const FString& Query, TArray<TSharedPtr<FVFXForgeNavigatorTarget>>& OutTargets);
	static UMaterialExpression* ResolveTarget(UObject& Material, const FVFXForgeNavigatorTarget& Target);
	static FString DescribeConnections(UObject& Material, const FVFXForgeNavigatorTarget& Target);
	static bool FocusTarget(UObject& Material, const FVFXForgeNavigatorTarget& Target, FString& OutError);
	static bool SelectTarget(UObject& Material, const FVFXForgeNavigatorTarget& Target, FString& OutError);
};
