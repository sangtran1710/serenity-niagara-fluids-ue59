#pragma once

#include "CoreMinimal.h"

class FJsonObject;
struct FVFXForgeMaterialEditSession;

struct VFXFORGE_API FVFXForgeMaterialPlan
{
	FString Id;
	FString TargetAssetPath;
	FString Recipe;
	FString VisualClass;
	FString Representation;
	FString UVSpace;
	FString Topology;
	FString MotionModel;
	FString BlendMode;
	/** native_graph, texture_assisted, or custom_hlsl. Defaults to native_graph. */
	FString ImplementationMode = TEXT("native_graph");
	FString Status;
	bool bWorldPositionOffsetAllowed = false;
	bool bRequiresAnimation = false;
	int32 InstructionBudget = 120;
	int32 TextureSampleBudget = 3;
	TArray<FString> ForbiddenMaterialInputs;
	TArray<FString> ForbiddenExpressionTypes;
	TArray<FString> Evidence;
};

class VFXFORGE_API FVFXForgeMaterialPlanStore
{
public:
	bool CreatePlan(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	bool GetPlan(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult) const;

	bool ApprovePlan(
		const TSharedPtr<FJsonObject>& Input,
		TSharedPtr<FJsonObject>& OutResult);

	bool GetPlanById(
		const FString& PlanId,
		FVFXForgeMaterialPlan& OutPlan) const;

	bool IsApprovedPlan(const FString& PlanId) const;

	bool ValidateCommit(
		const FString& PlanId,
		const FVFXForgeMaterialEditSession& Session,
		TSharedPtr<FJsonObject>& OutResult) const;

	void Reset();

	static const TArray<FString>& GetKnownRecipes();
	static const TArray<FString>& GetKnownImplementationModes();
	static TSharedRef<FJsonObject> ToJson(const FVFXForgeMaterialPlan& Plan);

private:
	static bool ParsePlan(
		const TSharedPtr<FJsonObject>& Input,
		FVFXForgeMaterialPlan& OutPlan,
		FString& OutErrorCode,
		FString& OutErrorMessage);

	static bool ReadStringArray(
		const TSharedPtr<FJsonObject>& Input,
		const TCHAR* FieldName,
		TArray<FString>& OutValues,
		FString& OutErrorMessage);

	TMap<FString, FVFXForgeMaterialPlan> Plans;
};
