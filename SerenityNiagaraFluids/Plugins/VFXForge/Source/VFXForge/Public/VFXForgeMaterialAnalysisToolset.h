#pragma once

#include "CoreMinimal.h"

class FVFXForgeMaterialPlanStore;
class FVFXForgeToolRegistry;

class VFXFORGE_API FVFXForgeMaterialAnalysisToolset
{
public:
	explicit FVFXForgeMaterialAnalysisToolset(FVFXForgeMaterialPlanStore& InPlanStore);

	void RegisterTools(FVFXForgeToolRegistry& Registry);

private:
	bool ListMaterialRecipes(
		const TSharedPtr<class FJsonObject>& Input,
		TSharedPtr<class FJsonObject>& OutResult) const;
	bool CreateMaterialPlan(
		const TSharedPtr<class FJsonObject>& Input,
		TSharedPtr<class FJsonObject>& OutResult) const;
	bool GetMaterialPlan(
		const TSharedPtr<class FJsonObject>& Input,
		TSharedPtr<class FJsonObject>& OutResult) const;
	bool ApproveMaterialPlan(
		const TSharedPtr<class FJsonObject>& Input,
		TSharedPtr<class FJsonObject>& OutResult) const;
	bool ValidateMaterialImplementation(
		const TSharedPtr<class FJsonObject>& Input,
		TSharedPtr<class FJsonObject>& OutResult) const;

	FVFXForgeMaterialPlanStore& PlanStore;
};
