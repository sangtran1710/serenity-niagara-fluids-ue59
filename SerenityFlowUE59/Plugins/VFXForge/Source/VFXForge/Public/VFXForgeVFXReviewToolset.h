#pragma once

#include "CoreMinimal.h"
#include "VFXForgeToolRegistry.h"

/** Temporary Niagara placement, capture, profiling, and bounds QA for production review loops. */
class VFXFORGE_API FVFXForgeVFXReviewToolset
{
public:
	struct FState;

	FVFXForgeVFXReviewToolset();
	~FVFXForgeVFXReviewToolset();

	void RegisterTools(FVFXForgeToolRegistry& Registry);
	void CleanupAll();
	static bool ReadCompileDiagnostics(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& OutResult);
	bool TickReviewSweep(float DeltaTime) const;
#if WITH_DEV_AUTOMATION_TESTS
	// Native fixture setup only; not registered in MCP, no UI approval or client scope is forged.
	bool BeginPreviewTuningForTests(class UNiagaraComponent& Component,FString& Id,TSharedPtr<FJsonObject>& Error);
	bool CommitPreviewTuningForTests(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& Result) const;
	void InjectPreviewCommitFailureForTests(int32 WriteIndex,int32 RestoreIndex,bool SaveFailure);
#endif

private:
	FVFXForgeToolRegistry* ToolRegistry=nullptr;
	bool CheckReviewReady(const TSharedPtr<FJsonObject>& Input,TSharedPtr<FJsonObject>& OutResult) const;
	TUniquePtr<FState> State;

	bool BeginSession(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool GetNiagaraEditorContext(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool ControlNiagaraEditorPreview(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool SetNiagaraEditorPreviewParameters(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool CaptureNiagaraEditorPreview(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool CaptureNiagaraEditorPreviewSequence(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool CompareNiagaraPreviewImages(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool GetNiagaraCompileDiagnostics(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool ProfileNiagaraEditorPreview(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool BeginNiagaraPreviewTuning(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool ApplyNiagaraPreviewPreset(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool RestoreNiagaraPreviewTuning(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool CommitNiagaraPreviewTuning(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool EndNiagaraPreviewTuning(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool CaptureSet(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool RecordArtReview(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool CaptureSequence(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool StartReviewSweep(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool PollReviewSweep(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool CancelReviewSweep(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	void FinishReviewSweep(const FString& Status, const TSharedPtr<FJsonObject>& Failure = nullptr) const;
	bool ProfileSession(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool EndSession(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool AnalyzeBounds(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool SetFixedBounds(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
};
