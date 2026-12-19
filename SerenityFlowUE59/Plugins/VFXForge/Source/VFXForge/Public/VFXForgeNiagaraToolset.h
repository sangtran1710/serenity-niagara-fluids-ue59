#pragma once

#include "CoreMinimal.h"
#include "VFXForgeToolRegistry.h"

/** Registers Niagara VFX tools into the VFX Forge tool registry. */
class VFXFORGE_API FVFXForgeNiagaraToolset
{
public:
	void RegisterTools(FVFXForgeToolRegistry& Registry);

private:
	bool SpawnNiagaraSystem(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool SetNiagaraParameter(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool ClearNiagaraParameterOverride(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool GetNiagaraParameter(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool ActivateSystem(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool ListUserParameters(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool RestartSystem(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool CompileNiagaraSystem(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool SetNiagaraPreviewSimulation(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool AuthorMagicCircleSystem(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool InspectNiagaraComponents(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool AddUserParameter(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool RemoveUserParameter(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool SetUserParameterDefault(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool GetUserParameterDefaults(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool AddTextureUserParameter(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool GetTextureUserParameter(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool SetTextureUserParameter(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool ConfigureUserParameterInterface(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool InspectNiagaraSystem(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool InspectNiagaraScriptGraph(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool ExportNiagaraRecipe(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool GetModuleInputs(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool SetModuleInput(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool SetModuleInputSource(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool SetModuleInputRandomRange(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool SetModuleChildLiteral(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool SetModuleInputCurve(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool GetModuleInputCurve(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool GetRendererProperties(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool AddRenderer(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool RemoveRenderer(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool MoveRenderer(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool SetRendererProperty(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool GetRibbonLinkOrderBinding(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool GetLightRendererBindings(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool SetLightRendererBinding(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool SetSpriteRendererBinding(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool SetRibbonLinkOrderBinding(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool CreateSystem(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool CreateEmitter(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool AddEmitter(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool CloneEmitterInstance(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool CopyEmitterInstanceBetweenSystems(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool RemoveEmitter(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool AddModule(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool CreateScratchPadModule(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool ExposeScratchPadAddInputs(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool BuildScratchPadExample(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool BuildScratchPadGraph(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool SetScratchPadCustomHlsl(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool LayoutScratchPadGraph(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool RemoveModule(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool ReplaceModule(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool MoveModule(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool SetModuleEnabled(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool AddEventHandler(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool RemoveEventHandler(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool AddSimulationStage(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool RemoveSimulationStage(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool GetDataInterfaceBinding(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool SetDataInterfaceBinding(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool SetSimulationStageEnabled(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool MoveSimulationStage(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool SetEmitterSimulation(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool SetEmitterLocalSpace(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool SetEmitterRandomness(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool SetEmitterPersistentIds(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool RemoveEmitterParent(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool ReadGpuSimCache(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool BeginGpuSimCache(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool PollGpuSimCache(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool ApplyNiagaraBatch(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool DeterministicCapture(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool ParameterSweep(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool LintHlslPhysics(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool ProbeSimCache(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool VerifyRuntimeContracts(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool AddStatelessEmitter(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool InspectSimulationStageStack(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool EditSimulationStageStack(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool ApplyStackIssueFix(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
	bool AssembleSystemFromSpec(const TSharedPtr<FJsonObject>& Input, TSharedPtr<FJsonObject>& OutResult) const;
};
