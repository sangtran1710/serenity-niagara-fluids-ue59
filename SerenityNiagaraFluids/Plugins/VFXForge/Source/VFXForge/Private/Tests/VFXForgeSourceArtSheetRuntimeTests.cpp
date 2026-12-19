#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeAssignment.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraNodeOutput.h"
#include "ViewModels/Stack/NiagaraParameterHandle.h"
#include "NiagaraCommon.h"
#include "NiagaraScript.h"
#include "NiagaraEmitterHandle.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"
#include "VFXForgeNiagaraStackAccess.h"
#include "NiagaraComponent.h"
#include "NiagaraSystemInstanceController.h"
#include "NiagaraSystemInstance.h"
#include "NiagaraEmitterInstance.h"
#include "NiagaraDataSet.h"
#include "NiagaraDataSetAccessor.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionParticleSubUV.h"
#include "MaterialEditingLibrary.h"
#include "TextureCompiler.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Components/SceneCaptureComponent2D.h"
#include "RenderingThread.h"
#include "ImageUtils.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/MetaData.h"
#include "VFXForgeCaptureNaming.h"
#include "Serialization/JsonSerializer.h"
#include "MaterialShared.h"
#include "ShaderCompiler.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSourceArtSheetRuntimeTest,"VFXForge.Rendering.SourceArtSheetRuntime",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSourceArtSheetRuntimeTest::RunTest(const FString&)
{
 const FString Root=FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
 if(!Root.Contains(TEXT("/VFXForgeBlueprint_UE583_20261009/"))){AddError(TEXT("Authorized lab only"));return false;}
 TArray<FString> Lines;FFileHelper::LoadFileToStringArray(Lines,*(FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/Overnight04/18_RoundtripAssets.txt")));
 if(Lines.Num()<4||!Lines[0].StartsWith(TEXT("/Game/ForgeSourceArtTests/"))){AddError(TEXT("Roundtrip fixture required"));return false;}
 auto* Texture=LoadObject<UTexture2D>(nullptr,*Lines[0]);auto* Referencer=LoadObject<UMaterial>(nullptr,*Lines[1]);
 if(!Texture||!Referencer){AddError(TEXT("Fresh-editor source assets missing"));return false;}
 TestEqual(TEXT("Fresh-editor metadata persisted"),FString(Texture->GetOutermost()->GetMetaData().GetValue(Texture,TEXT("ForgeSource.Flipbook"))),Lines[3]);
 bool HasReference=false;for(const auto& Expression:Referencer->GetExpressions())if(auto* Sample=Cast<UMaterialExpressionTextureSample>(Expression.Get()))HasReference|=Sample->Texture==Texture;
 TestTrue(TEXT("Fresh-editor material referencer persisted"),HasReference);
 FTextureCompilingManager::Get().FinishCompilation({Texture});
 FString Folder;
 for(int32 I=1;I<100;++I){Folder=FString::Printf(TEXT("/Game/ForgeSourceArtTests/%02d_StaticSpriteProof"),I);if(!IFileManager::Get().DirectoryExists(*FPackageName::LongPackageNameToFilename(Folder)))break;}
 auto* Material=NewObject<UMaterial>(CreatePackage(*(Folder/TEXT("M_StaticSprite"))),TEXT("M_StaticSprite"),RF_Public|RF_Standalone);
 Material->BlendMode=BLEND_Additive;Material->SetShadingModel(MSM_Unlit);Material->TwoSided=true;Material->SetMaterialUsage(MATUSAGE_NiagaraSprites);
 auto* UV=Cast<UMaterialExpressionParticleSubUV>(UMaterialEditingLibrary::CreateMaterialExpression(Material,UMaterialExpressionParticleSubUV::StaticClass()));
 UV->Texture=Texture;UV->SamplerType=SAMPLERTYPE_LinearGrayscale;UV->bBlend=false;
 UMaterialEditingLibrary::ConnectMaterialProperty(UV,TEXT("R"),MP_EmissiveColor);UMaterialEditingLibrary::RecompileMaterial(Material);
 if(GShaderCompilingManager)GShaderCompilingManager->FinishAllCompilation();
 const auto* Resource=Material->GetMaterialResource(GMaxRHIShaderPlatform);
 if(!Resource||!Resource->GetCompileErrors().IsEmpty()){AddError(TEXT("Active-platform material resource has compile errors; renderer evidence invalid"));return false;}
 auto* System=NewObject<UNiagaraSystem>(CreatePackage(*(Folder/TEXT("NS_StaticSprite"))),TEXT("NS_StaticSprite"),RF_Public|RF_Standalone);
 UNiagaraSystemFactoryNew::InitializeSystem(System,true);
 auto* Source=NewObject<UNiagaraEmitter>(GetTransientPackage(),TEXT("StaticVariants"),RF_Transactional);UNiagaraEmitterFactoryNew::InitializeEmitter(Source,true);
 const FGuid HandleId=FNiagaraEditorUtilities::AddEmitterToSystem(*System,*Source,Source->GetExposedVersion().VersionGuid,true);
 auto* Handle=System->GetEmitterHandles().FindByPredicate([&](const FNiagaraEmitterHandle& H){return H.GetId()==HandleId;});
 if(!Handle){AddError(TEXT("Factory emitter missing"));return false;}
 auto Instance=Handle->GetInstance();auto* Data=Instance.GetEmitterData();auto* Graph=VFXForgeNiagaraStackAccess::GetGraphForSource(Data->GraphSource);
 auto* Output=Graph?Graph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleSpawnScript):nullptr;
 if(!Output){AddError(TEXT("ParticleSpawn graph missing"));return false;}
 Data->AttributesToPreserve.AddUnique(TEXT("Particles.UniqueID"));Data->AttributesToPreserve.AddUnique(TEXT("Particles.SubImageIndex"));
 const TArray<FNiagaraVariable> Variables={FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(),TEXT("Particles.SubImageIndex")),FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(),TEXT("Particles.Lifetime")),FNiagaraVariable(FNiagaraTypeDefinition::GetVec2Def(),TEXT("Particles.SpriteSize"))};
 auto* Assignment=FNiagaraStackGraphUtilities::AddParameterModuleToStack(Variables,*Output,INDEX_NONE,{TEXT("0"),TEXT("10"),TEXT("(X=100,Y=100)")});
 if(!Assignment){AddError(TEXT("Spawn assignment missing"));return false;}
 auto Alias=FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(TEXT("Module.Particles.SubImageIndex"),*Assignment->GetFunctionName());
 auto& Override=FNiagaraStackGraphUtilities::GetOrCreateStackFunctionInputOverridePin(*Assignment,Alias,FNiagaraTypeDefinition::GetFloatDef(),FGuid(),FGuid());
 auto* Random=LoadObject<UNiagaraScript>(nullptr,TEXT("/Niagara/DynamicInputs/UniformRange/V2/RandomRangeFloat.RandomRangeFloat"));UNiagaraNodeFunctionCall* Dynamic=nullptr;
 if(!Random){AddError(TEXT("Native random script unavailable"));return false;}
 FNiagaraStackGraphUtilities::SetDynamicInputForFunctionInput(Override,Random,Dynamic);
 if(!Dynamic){AddError(TEXT("Random dynamic input creation failed"));return false;}
 for(const auto& Value:{TPair<const TCHAR*,float>(TEXT("Module.Minimum"),0.f),TPair<const TCHAR*,float>(TEXT("Module.Maximum"),8.999f)})
 {
  const auto Input=FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(Value.Key,*Dynamic->GetFunctionName());
  auto RI=FNiagaraUtilities::ConvertVariableToRapidIterationConstantName(FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(),Input.GetParameterHandleString()),*Instance.Emitter->GetUniqueEmitterName(),ENiagaraScriptUsage::ParticleSpawnScript);
  RI.SetValue(Value.Value);Data->SpawnScriptProps.Script->RapidIterationParameters.AddParameter(RI);Data->SpawnScriptProps.Script->RapidIterationParameters.SetParameterData(RI.GetData(),RI);
 }
 UNiagaraSpriteRendererProperties* Sprite=nullptr;for(auto* Renderer:Data->GetRenderers())if(auto* S=Cast<UNiagaraSpriteRendererProperties>(Renderer)){Sprite=S;S->Material=Material;S->SubImageSize=FVector2D(3,3);S->bSubImageBlend=false;}
 if(!Sprite){AddError(TEXT("Real SpriteRenderer missing"));return false;}
 System->RequestCompile(false);System->WaitForCompilationComplete(false,false);
 if(System->HasOutstandingCompilationRequests(false)){AddError(TEXT("Compile pending"));return false;}
 FSavePackageArgs Save;Save.TopLevelFlags=RF_Public|RF_Standalone;Save.SaveFlags=SAVE_NoError;
 for(UObject* Asset:{static_cast<UObject*>(Material),static_cast<UObject*>(System)})
 {const FString File=FPackageName::LongPackageNameToFilename(Asset->GetOutermost()->GetName(),FPackageName::GetAssetPackageExtension());IFileManager::Get().MakeDirectory(*FPaths::GetPath(File),true);if(!UPackage::SavePackage(Asset->GetOutermost(),Asset,*File,Save)){AddError(TEXT("Proof asset save failed"));return false;}}
 const auto Options=UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false).RequiresHitProxies(false).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false);
 UWorld* World=UWorld::CreateWorld(EWorldType::Game,false,NAME_None,nullptr,true,ERHIFeatureLevel::Num,&Options);
 if(!World){AddError(TEXT("World failed"));return false;}GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);World->InitializeActorsForPlay(FURL());World->BeginPlay();
 auto* Owner=World->SpawnActor<AActor>();auto* Component=NewObject<UNiagaraComponent>(Owner);Owner->AddInstanceComponent(Component);Component->SetAsset(System);Component->SetForceSolo(true);Component->RegisterComponentWithWorld(World);Component->Activate(true);Component->SetSystemFixedBounds(FBox(FVector(-1000),FVector(1000)));
 auto* Capture=NewObject<USceneCaptureComponent2D>(Owner);Owner->AddInstanceComponent(Capture);Capture->SetWorldLocation(FVector(-350,0,0));Capture->SetWorldRotation(FRotator(0,0,0));Capture->bCaptureEveryFrame=false;Capture->bCaptureOnMovement=false;Capture->CaptureSource=SCS_FinalColorLDR;
 Capture->PostProcessSettings.bOverride_AutoExposureMethod=true;Capture->PostProcessSettings.AutoExposureMethod=AEM_Manual;Capture->PostProcessSettings.bOverride_AutoExposureApplyPhysicalCameraExposure=true;Capture->PostProcessSettings.AutoExposureApplyPhysicalCameraExposure=false;Capture->ShowFlags.SetAtmosphere(false);Capture->ShowFlags.SetFog(false);Capture->ShowFlags.SetBloom(false);Capture->ShowFlags.SetNiagara(true);
 auto* Target=NewObject<UTextureRenderTarget2D>(Capture);Target->InitCustomFormat(512,512,PF_B8G8R8A8,false);Target->UpdateResourceImmediate(true);Capture->TextureTarget=Target;Capture->RegisterComponentWithWorld(World);
 const auto Evidence=MakeShared<VFXForgeCaptureNaming::FReservation>();if(!Evidence->Acquire(FPaths::ProjectSavedDir()/TEXT("Forge/Effects"),TEXT("StaticSheet"),TEXT("Runtime"))){Component->DeactivateImmediate();GEngine->DestroyWorldContext(World);World->DestroyWorld(false);AddError(TEXT("Evidence reservation failed"));return false;}
 System->AddToRoot();const auto First=MakeShared<TMap<int32,float>>();const auto Cells=MakeShared<TSet<int32>>();
 auto Observe=[this,Component,First,Cells](bool Baseline)
 {
  const auto Controller=Component->GetSystemInstanceController();const auto* Runtime=Controller?Controller->GetSoloSystemInstance():nullptr;
  if(!Runtime||Runtime->GetEmitters().Num()!=1){AddError(TEXT("Runtime emitter missing"));return;}
  auto& Emitter=Runtime->GetEmitters()[0];const auto& Dataset=Emitter->GetParticleData();const auto IDs=FNiagaraDataSetAccessor<int32>::CreateReader(Dataset,TEXT("UniqueID"));const auto Index=FNiagaraDataSetAccessor<float>::CreateReader(Dataset,TEXT("SubImageIndex"));
  if(!IDs.IsValid()||!Index.IsValid()){AddError(TEXT("Runtime ID/index dataset missing"));return;}int32 Matched=0;
  for(int32 I=0;I<Emitter->GetNumParticles();++I){const int32 ID=IDs.Get(I);const float Value=Index.Get(I);TestTrue(TEXT("Random sprite index in0..8"),Value>=0&&Value<9);Cells->Add(FMath::FloorToInt(Value));if(Baseline)First->Add(ID,Value);else if(const auto* Old=First->Find(ID)){++Matched;TestEqual(TEXT("Same particle retains spawn index"),Value,*Old);}}
  if(!Baseline){TestTrue(TEXT("Tracked existing particles over time"),Matched>0);TestTrue(TEXT("Multiple random cells observed"),Cells->Num()>1);}
 };
 auto CapturePNG=[Capture,Target,Evidence](const TCHAR* Name)
 {
  Capture->CaptureScene();FlushRenderingCommands();TArray<FColor> Pixels;if(!Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels))return int64(-1);
  int64 Energy=0;for(const auto& Pixel:Pixels)Energy+=Pixel.R+Pixel.G+Pixel.B;
  TArray64<uint8> PNG;FImageUtils::PNGCompressImageArray(512,512,Pixels,PNG);FFileHelper::SaveArrayToFile(PNG,*(Evidence->Directory/Name));return Energy;
 };
 auto Tick=[World,Component](){for(int32 I=0;I<30;++I){Component->TickComponent(1.f/60,LEVELTICK_All,nullptr);}Component->UpdateBounds();Component->MarkRenderTransformDirty();Component->MarkRenderDynamicDataDirty();World->SendAllEndOfFrameUpdates();FlushRenderingCommands();};
 const auto OnEnergy=MakeShared<int64>(0);
 ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Tick](){Tick();return true;}));
 ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([N=0]()mutable{return ++N>6;}));
 ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this,Observe,CapturePNG,Tick,OnEnergy](){Observe(true);*OnEnergy=CapturePNG(TEXT("01_SpawnHold.png"));TestTrue(TEXT("Real sprite has visible energy"),*OnEnergy>100);Tick();return true;}));
 ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([N=0]()mutable{return ++N>6;}));
 ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this,Observe,CapturePNG,Evidence,World,Component,System,Cells,Sprite,OnEnergy](){Observe(false);TestTrue(TEXT("Sprite still visible"),CapturePNG(TEXT("02_Later.png"))>100);Sprite->SetIsEnabled(false);Component->RecreateRenderState_Concurrent();World->SendAllEndOfFrameUpdates();FlushRenderingCommands();return true;}));
 ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([N=0]()mutable{return ++N>6;}));
 ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this,CapturePNG,Evidence,World,Component,System,Cells,OnEnergy](){const int64 Off=CapturePNG(TEXT("03_RendererOff.png"));TestTrue(TEXT("Visible energy belongs to real sprite renderer"),Off>=0&&*OnEnergy>Off+1000);auto Receipt=MakeShared<FJsonObject>();Receipt->SetNumberField(TEXT("distinct_cells"),Cells->Num());Receipt->SetNumberField(TEXT("on_energy"),double(*OnEnergy));Receipt->SetNumberField(TEXT("off_energy"),double(Off));Receipt->SetStringField(TEXT("system"),System->GetPathName());Receipt->SetNumberField(TEXT("feature_level"),int32(GMaxRHIFeatureLevel));Receipt->SetStringField(TEXT("scope"),TEXT("CPU SpriteRenderer3x3 native ParticleSubUV; spawn-only random float index, blend disabled floors cell. Stable UniqueID/index at0.5s/1s; renderer-off control. Active-platform material compile errors checked. Visual review/performance separate."));VFXForgeCaptureNaming::SaveJson(Evidence->Directory/TEXT("runtime.json"),Receipt);Evidence->Finish(TEXT("observed"),TEXT("runtime.json"));Component->DeactivateImmediate();GEngine->DestroyWorldContext(World);World->DestroyWorld(false);System->RemoveFromRoot();return true;}));
 return true;
}
#endif
