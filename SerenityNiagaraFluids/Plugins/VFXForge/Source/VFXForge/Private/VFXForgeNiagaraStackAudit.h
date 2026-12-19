#pragma once
#include "CoreMinimal.h"
class FVFXForgeToolRegistry;
class FJsonObject;
class UObject;
class FJsonValue;
class UNiagaraScript;
class UNiagaraSystem;
class UNiagaraRendererProperties;
class UNiagaraScriptVariable;
class UEdGraphPin;
class UEdGraphNode;
class UNiagaraGraph;
class UNiagaraNodeFunctionCall;
struct FVersionedNiagaraEmitterData;
struct FNiagaraEventScriptProperties;
struct FNiagaraVariable;
struct FNiagaraVariableBase;
struct FNiagaraDataSetCompiledData;
enum class ENiagaraScriptUsage : uint8;
namespace VFXForgeNiagaraStackAudit
{
	// Reuse the validator's bounded source/dependency checkpoint without traversal or compilation.
	// Optional EmitterFilter scopes revision hashing on UNiagaraSystem to System + the named emitter
	// (or System-only when EmitterFilter == "System") so heavy sibling emitters cannot exhaust budgets.
	bool CaptureSourceRevision(UObject& Asset, FString& Revision, TMap<FString, FString>* ObjectHashes = nullptr, TSharedPtr<FJsonObject>* Diagnostics = nullptr, const FString& EmitterFilter = FString());
	void Register(FVFXForgeToolRegistry& Registry);
	bool Validate(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result);
	bool ValidateSystem(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& Result);
	// Caller supplies native per-emitter execution order, never alphabetical order.
	bool ValidateStages(const TArray<UNiagaraScript*>& Scripts, TSharedPtr<FJsonObject>& Result);
	// Read-only context receipts; neither is a complete simulation certificate.
	TSharedRef<FJsonObject> InspectEventSource(const UNiagaraSystem& System, const FGuid& ConsumerId, const FNiagaraEventScriptProperties& Event);
	TSharedRef<FJsonObject> InspectRenderer(UNiagaraRendererProperties& Renderer, const FNiagaraDataSetCompiledData* CurrentData = nullptr);
	TSharedRef<FJsonObject> InspectExternalDeclaration(const UNiagaraSystem* System, const FNiagaraVariable& Variable);
	TSharedRef<FJsonObject> InspectEngineProvider(const FNiagaraVariable& Variable, ENiagaraScriptUsage Usage, bool HasEmitterContext);
	TSharedRef<FJsonObject> InspectScalarDefault(const FNiagaraVariable& Variable, const UEdGraphPin* DefaultPin, const UNiagaraScriptVariable* Metadata);
	// Exact native persistent-GUID pair for this read, never another read's first write.
	const UEdGraphPin* FindReadDefaultPin(const UEdGraphPin* ReadPin);
	// Native temporal alias mapping and typed history observations, not proof of source precedence.
	TSharedRef<FJsonObject> InspectTemporalAlias(const FNiagaraVariable& Variable, const TArray<FNiagaraVariable>& HistoryVariables, ENiagaraScriptUsage Usage);
	// Current CPU storage evidence only; does not certify initialization or VM load mapping.
	TSharedRef<FJsonObject> InspectTemporalStorage(const UNiagaraSystem& System, int32 EmitterIndex, const FNiagaraVariable& Variable, ENiagaraScriptUsage Usage, const FGuid& UsageId, bool PrimaryAttribute = false);
	// Native component counts and canonical dataset offsets, not VM register mapping.
	TSharedRef<FJsonObject> InspectTemporalDatasetLayout(const FNiagaraDataSetCompiledData& Dataset, int32 Slot);
	// Retained CPU update translation only, not VM execution or spawn initialization.
	TSharedRef<FJsonObject> InspectTemporalLoadTranslation(const FString& Hlsl, const TArray<FNiagaraVariableBase>& Attributes, const FNiagaraVariable& Variable, bool PrimaryAttribute = false);
	// Exact retained native spawn copy, not source precedence or VM initialization.
	TSharedRef<FJsonObject> InspectInitialSpawnTranslation(const FString& Hlsl, const TArray<FNiagaraVariableBase>& Attributes, const FNiagaraVariable& Variable, bool Interpolated = false);
	TSharedRef<FJsonObject> InspectCustomDefault(const FNiagaraVariable& Variable, const UEdGraphPin* DefaultPin, const UNiagaraScriptVariable* Metadata);
	// Describes exact ordered layout differences, not native mapping compatibility.
	TSharedRef<FJsonObject> CompareEventPayload(const TArray<TSharedPtr<FJsonValue>>& Sender, const TArray<TSharedPtr<FJsonValue>>& Receiver);
	// Checks retained native CPU translation, not VM execution or event delivery.
	TSharedRef<FJsonObject> InspectEventRegisters(const FString& Hlsl, const FString& Dataset,
		const TArray<TSharedPtr<FJsonValue>>& Fields, bool Read, int32 DatasetSlot);
#if WITH_DEV_AUTOMATION_TESTS
	bool CustomHlslHasClosedValueContractForTest(const UNiagaraNodeFunctionCall* Node);
	bool FunctionHasNoLocalReferenceForTest(const UNiagaraNodeFunctionCall* Node, const FString& Variable, int32& Work);
	TSharedRef<FJsonObject> InspectCallerStaticSelectorForTest(const UEdGraphNode* Node, const TArray<const UNiagaraNodeFunctionCall*>& Frames);
	int32 ResolveRootUsageForTest(const UNiagaraGraph* Root, const UEdGraphNode* Node, int32& Work);
	TSharedRef<FJsonObject> InspectCompilerStaticSelectorForTest(const UEdGraphNode* Node, const UNiagaraSystem* System,
		const FVersionedNiagaraEmitterData* Emitter, ENiagaraScriptUsage Usage);
	TSharedRef<FJsonObject> InspectReadBranchContextForTest(const UNiagaraGraph* Root, const FJsonObject& Row, int32& Work, TMap<FString, TSharedPtr<FJsonObject>>* Cache = nullptr);
	TSharedRef<FJsonObject> CompactBranchEvidenceForTest(const TSharedRef<FJsonObject>& Proof, TArray<TSharedPtr<FJsonValue>>& Evidence, TMap<FString, int32>& Index);
	TArray<FString> ResolveReadVisitationsForTest(const UNiagaraGraph* Root, const TArray<const UEdGraphNode*>& Visits,
		const TArray<const UEdGraphPin*>& Reads, const TArray<FName>& Aliases, const TSet<FString>& SourcePaths);
	void ExpireSnapshotForTest(const FString& Token);
	void OversizeSnapshotForTest(const FString& Token);
	void PopulateSnapshotForTest(const FString& Token, int32 Count, int32 PayloadCharacters, bool Unicode);
#endif
}
