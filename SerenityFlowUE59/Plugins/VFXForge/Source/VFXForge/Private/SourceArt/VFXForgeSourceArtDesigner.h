#pragma once
#include "CoreMinimal.h"
#include "VFXForgeSourceArtGate.h"
namespace VFXForgeSourceArt
{
struct FDesignerProcess {uint32 PID=0;uint64 Birth=0;};
struct FDesignerOpenRecord {FString Source;FDesignerProcess Process;FDateTime RequestedUtc;};
enum class EDesignerOpenAction {Launch,SwitchWindow,ManualOnly};
struct FDesignerOpenDecision {EDesignerOpenAction Action=EDesignerOpenAction::ManualOnly;uint32 PID=0;FString Reason;};
/** No process/UI side effects; used by UI and future MCP proposal reporting. */
FDesignerOpenDecision DecideDesignerOpen(const FString& Source,const TArray<FDesignerProcess>& Live,bool EnumerationComplete,TArray<FDesignerOpenRecord>& Records);
/** Read-only process inspection. Never queries or changes Designer packages. */
bool InspectDesignerProcesses(const FString& Executable,TArray<FDesignerProcess>& Processes,FFailure& Error);
FDesignerOpenDecision ProposeDesignerOpen(const FString& Source);
/** Human UI entry only. No MCP handler may invoke this function. */
void HumanOpenDesigner(const FString& Source);
void ResetDesignerOpenRecords();
}
