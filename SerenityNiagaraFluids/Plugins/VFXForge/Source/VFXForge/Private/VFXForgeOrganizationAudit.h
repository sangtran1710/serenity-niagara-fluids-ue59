#pragma once
#include "CoreMinimal.h"
class FJsonObject;
namespace VFXForgeOrganizationAudit
{
TSharedRef<FJsonObject> Evaluate(const TSharedPtr<FJsonObject>& Profile,const TSharedPtr<FJsonObject>& Plan,bool InspectExisting=false);
TSharedRef<FJsonObject> ReadAndEvaluate(const TSharedPtr<FJsonObject>& Plan,bool InspectExisting=false);
}
