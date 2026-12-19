#include "Navigator/SVFXForgeNiagaraNavigator.h"
#include "Misc/AutomationTest.h"
#include "NiagaraSystem.h"
#include "NiagaraComponent.h"
#include "NiagaraDataInterfaceCurve.h"
#include "VFXForgeNiagaraInspection.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEditorModule.h"
#include "Editor.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "ViewModels/NiagaraSystemViewModel.h"
#include "ViewModels/NiagaraSystemSelectionViewModel.h"
#include "ViewModels/Stack/NiagaraStackEntry.h"
#include "ViewModels/Stack/NiagaraStackFunctionInput.h"
#include "ViewModels/Stack/NiagaraStackModuleItem.h"
#include "NiagaraNodeFunctionCall.h"
#include "ViewModels/Stack/NiagaraStackViewModel.h"
#include "Dom/JsonObject.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STreeView.h"
#include "Widgets/SWindow.h"
#include "Framework/Application/SlateApplication.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Framework/Docking/TabManager.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeNiagaraNavigatorTest,
	"VFXForge.Navigator.NiagaraContext", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNiagaraNavigatorTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("Material has an independent tab spawner"), FGlobalTabmanager::Get()->HasTabSpawner(FName(TEXT("VFXForgeNavigator"))));
	TestTrue(TEXT("Niagara has an independent tab spawner"), FGlobalTabmanager::Get()->HasTabSpawner(FName(TEXT("VFXForgeNiagaraNavigator"))));
	auto* Curve = NewObject<UNiagaraDataInterfaceCurve>();
	Curve->Curve.Reset();
	for (int32 Index = 0; Index < 6; ++Index) Curve->Curve.AddKey(float(Index), float(Index * 2));
	const FString CurveText = SVFXForgeNiagaraNavigator::DescribeCurve(Curve);
	TestTrue(TEXT("Curve summary has count and truncation"), CurveText.Contains(TEXT("6 keys")) && CurveText.Contains(TEXT("keys truncated")));
	TestTrue(TEXT("Curve summary includes interpolation"), CurveText.Contains(TEXT("linear")));
	UPackage* Package = CreatePackage(*(TEXT("/Game/VFXForgeTests/ForgeNiagaraNav_") + FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	TStrongObjectPtr<UNiagaraSystem> System(NewObject<UNiagaraSystem>(Package, TEXT("NS_NavigatorTest"), RF_Public | RF_Transactional));
	UNiagaraSystemFactoryNew::InitializeSystem(System.Get(), true);
	TStrongObjectPtr<UNiagaraEmitter> Emitter(NewObject<UNiagaraEmitter>());
	UNiagaraEmitterFactoryNew::InitializeEmitter(Emitter.Get(), true);
	FNiagaraEditorUtilities::AddEmitterToSystem(*System, *Emitter, Emitter->GetExposedVersion().VersionGuid, true);
	const bool bCapture = FParse::Param(FCommandLine::Get(), TEXT("NiagaraNavigatorCapture"));
	TSharedPtr<FNiagaraSystemViewModel> VM;
	if (bCapture)
	{
		GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(System.Get());
		VM = FModuleManager::LoadModuleChecked<FNiagaraEditorModule>(TEXT("NiagaraEditor")).GetExistingViewModelForSystem(System.Get());
		if (!TestTrue(TEXT("Native Niagara editor exposes its view model"), VM.IsValid())) return false;
	}
	else
	{
	VM = MakeShared<FNiagaraSystemViewModel>();
	FNiagaraSystemViewModelOptions Options;
	Options.bCanSimulate = false;
	Options.bCanAutoCompile = false;
	Options.MessageLogGuid = FGuid::NewGuid();
	VM->Initialize(*System, Options);
	}
	TSharedRef<SVFXForgeNiagaraNavigator> Panel = SNew(SVFXForgeNiagaraNavigator);
	Panel->bAutoSync = false;
	Panel->System = System.Get(); Panel->ViewModel = VM;
	Package->SetDirtyFlag(false);
	Panel->Rebuild();
	TestTrue(TEXT("Collapse All is available without selection"), Panel->ContextMenu().IsValid());
	TestEqual(TEXT("System plus emitter roots"), Panel->Roots.Num(), 2);
	TSharedPtr<FVFXForgeNiagaraNavItem> FirstModule, FirstInput, UnconditionedLeaf;
	int32 Modules = 0;
	TFunction<void(const TSharedPtr<FVFXForgeNiagaraNavItem>&)> Visit = [&](const auto& Item)
	{
		if (Item->Kind == TEXT("Module"))
		{
			++Modules;
			if (!FirstModule) FirstModule = Item;
			TestTrue(TEXT("Module GUID is present"), !Item->ModuleId.IsEmpty());
			TestTrue(TEXT("Module order is positive"), Item->Order > 0);
		}
		if (Item->Kind == TEXT("Input") && !FirstInput) FirstInput = Item;
		if (auto* Input = Cast<UNiagaraStackFunctionInput>(Item->Entry.Get()))
		{
			const auto Description = Panel->DescribeItem(*Item);
			TestEqual(TEXT("Visible condition exists only when declared"), Description->HasField(TEXT("visible_condition")), Input->GetHasVisibleCondition());
			TestEqual(TEXT("Edit condition exists only when declared"), Description->HasField(TEXT("edit_condition")), Input->GetHasEditCondition());
			if (!Input->GetHasVisibleCondition() && !Input->GetHasEditCondition() && Item->Children.IsEmpty()) UnconditionedLeaf = Item;
		}
		for (const auto& Child : Item->Children) Visit(Child);
	};
	for (const auto& Root : Panel->Roots) Visit(Root);
	TestTrue(TEXT("Default modules are enumerated"), Modules > 0);
	TestTrue(TEXT("Module inputs are enumerated"), FirstInput.IsValid());
	if (Panel->Roots.Num() > 1)
	{
		const auto EmitterRoot = Panel->Roots[1];
		TestFalse(TEXT("Emitter starts without solo"), Panel->IsEmitterSoloed(EmitterRoot->EmitterId));
		Panel->ToggleEmitterSolo(EmitterRoot);
		TestTrue(TEXT("Solo isolates the emitter"), Panel->IsEmitterSoloed(EmitterRoot->EmitterId));
		TestTrue(TEXT("Solo indicator detects native isolation"), Panel->HasSoloEmitter());
		TestEqual(TEXT("Solo emitter stays readable"), Panel->SoloRowOpacity(EmitterRoot->EmitterId), 1.f);
		TestEqual(TEXT("Other emitter rows dim"), Panel->SoloRowOpacity(TEXT("OtherEmitter")), 0.4f);
		TestEqual(TEXT("System row stays readable"), Panel->SoloRowOpacity(TEXT("")), 1.f);
		Panel->ToggleEmitterSolo(EmitterRoot);
		TestFalse(TEXT("Unsolo restores the system preview"), Panel->IsEmitterSoloed(EmitterRoot->EmitterId));
		VM->IsolateEmitters(TArray<FGuid>{VM->GetEmitterHandleViewModels()[0]->GetId()});
		TestTrue(TEXT("External solo reflected by indicator"), Panel->HasSoloEmitter());
		Panel->ClearSolo();
		TestFalse(TEXT("Clear Solo removes isolation"), Panel->HasSoloEmitter());
		TestEqual(TEXT("Clear Solo restores row opacity"), Panel->SoloRowOpacity(TEXT("OtherEmitter")), 1.f);
		TestFalse(TEXT("Solo preview does not dirty the asset"), Package->IsDirty());
		if (bCapture)
		{
			if (UNiagaraComponent* Preview = VM->GetPreviewComponent()) Preview->AdvanceSimulation(60, 1.0f / 60.0f);
			const bool bWasExpanded = Panel->Tree->IsItemExpanded(EmitterRoot);
			Panel->HandleDoubleClick(EmitterRoot);
			TestEqual(TEXT("Double-click emitter toggles its branch"), Panel->Tree->IsItemExpanded(EmitterRoot), !bWasExpanded);
			TestEqual(TEXT("Double-click emitter frames Preview"), Panel->Status->GetText().ToString(), FString(TEXT("Preview camera framed selected emitter.")));
			for (const auto& Stage : EmitterRoot->Children)
				if (Stage->Kind == TEXT("Stage") && !Stage->Children.IsEmpty())
				{
				const bool bStageExpanded = Panel->Tree->IsItemExpanded(Stage);
				Panel->HandleDoubleClick(Stage);
				TestEqual(TEXT("Double-click stage toggles modules"), Panel->Tree->IsItemExpanded(Stage), !bStageExpanded);
				break;
				}
			TestFalse(TEXT("Preview focus does not dirty the asset"), Package->IsDirty());
		}
	}
	if (FirstModule)
	{
		Panel->Select(FirstModule, ESelectInfo::Direct);
		const auto Packet = Panel->DescribeItem(*FirstModule);
		TestEqual(TEXT("Context retains module identity"), Packet->GetStringField(TEXT("module_guid")), FirstModule->ModuleId);
		TestTrue(TEXT("Context records stage"), !Packet->GetStringField(TEXT("stage")).IsEmpty());
		TestTrue(TEXT("Tree selection retains selected module"), Panel->Selected == FirstModule);
		Panel->Tree->SetItemSelection(FirstModule, true, ESelectInfo::Direct);
		TestTrue(TEXT("Selected row offers a context menu"), Panel->ContextMenu().IsValid());
		VM->GetSelectionViewModel()->UpdateSelectedEntries({FirstModule->Entry.Get()}, {}, true);
		TArray<UNiagaraStackEntry*> Selected;
		VM->GetSelectionViewModel()->GetSelectedEntries(Selected);
		TestTrue(TEXT("Niagara selection accepts exact module entry"), Selected.Contains(FirstModule->Entry.Get()));
		Panel->CollapseBranches();
		TestFalse(TEXT("Collapse All folds emitter"), Panel->Tree->IsItemExpanded(Panel->Roots[1]));
		Panel->SyncNativeSelection(Selected);
		TestTrue(TEXT("Native selection highlights module"), Panel->Tree->IsItemSelected(FirstModule));
		const auto OwnerRoot = FirstModule->EmitterId.IsEmpty() ? Panel->Roots[0] : Panel->Roots[1];
		TestTrue(TEXT("Native selection opens owning ancestor"), Panel->Tree->IsItemExpanded(OwnerRoot));
		Panel->Tree->SetItemExpansion(Panel->Roots[0], true);
		Panel->Tree->SetItemExpansion(Panel->Roots[1], true);
		Panel->CollapseBranches(Panel->Roots[1]->EmitterId);
		TestTrue(TEXT("Collapse Others preserves current emitter"), Panel->Tree->IsItemExpanded(Panel->Roots[1]));
		TestFalse(TEXT("Collapse Others folds system branch"), Panel->Tree->IsItemExpanded(Panel->Roots[0]));
		Panel->SyncNativeSelection({});
		TestTrue(TEXT("Native deselection clears tree"), Panel->Tree->GetSelectedItems().IsEmpty());
		Panel->SyncNativeSelection(Selected);
		if (bCapture)
		{
			TestTrue(TEXT("Native stack focus delegate is bound"), FirstModule->Stack->OnStackEntrySelectionRequested().IsBound()
				|| VM->GetSelectionViewModel()->GetSelectionStackViewModel()->OnStackEntrySelectionRequested().IsBound());
			Panel->Focus();
			TestEqual(TEXT("Focus uses active native editor"), Panel->Status->GetText().ToString(), FString(TEXT("Focus requested in Niagara stack.")));
		}
	}
	if (FirstInput) TestFalse(TEXT("Input source is readable"), Panel->DescribeInput(FirstInput->Entry.Get()).IsEmpty());
	if (bCapture && FirstInput)
	{
		TArray<UNiagaraStackEntry*> BeforeClick;
		VM->GetSelectionViewModel()->GetSelectedEntries(BeforeClick);
		Panel->Select(FirstInput, ESelectInfo::OnMouseClick);
		TArray<UNiagaraStackEntry*> SelectedEntries;
		VM->GetSelectionViewModel()->GetSelectedEntries(SelectedEntries);
		TestTrue(TEXT("Click input does not change native selection"), SelectedEntries == BeforeClick);
		TestTrue(TEXT("Input remains selected for Navigator context"), Panel->Selected == FirstInput);
		const bool bInputExpanded = Panel->Tree->IsItemExpanded(FirstInput);
		Panel->HandleDoubleClick(FirstInput);
		TestEqual(TEXT("Double-click input does not collapse nested values"), Panel->Tree->IsItemExpanded(FirstInput), bInputExpanded);
	}
	if (FirstInput && FirstModule)
	{
		FString PreviousClipboard;
		FPlatformApplicationMisc::ClipboardPaste(PreviousClipboard);
		Panel->Tree->SetItemSelection(FirstModule, true, ESelectInfo::Direct);
		Panel->Tree->SetItemSelection(FirstInput, true, ESelectInfo::Direct);
		Panel->bPreferTreeSelection = true;
		Panel->CopyContext();
		FString Copied;
		FPlatformApplicationMisc::ClipboardPaste(Copied);
		TestTrue(TEXT("Multi-entry copy declares region"), Copied.Contains(TEXT("region (2 selected)")));
		TestTrue(TEXT("Compact context retains module GUID"), Copied.Contains(FirstModule->ModuleId));
		TestFalse(TEXT("Compact context omits verbose JSON"), Copied.Contains(TEXT("children_in_stack_order")));
		TestTrue(TEXT("Input preview retains full ownership path"), Copied.Contains(FirstInput->Trail + TEXT(":")));
		FPlatformApplicationMisc::ClipboardCopy(*PreviousClipboard);
	}
	TestTrue(TEXT("Fixture contains an input with no conditions"), UnconditionedLeaf.IsValid());
	if (UnconditionedLeaf)
	{
		FString PreviousClipboard, Copied;
		FPlatformApplicationMisc::ClipboardPaste(PreviousClipboard);
		Panel->Tree->ClearSelection();
		Panel->Tree->SetItemSelection(UnconditionedLeaf, true, ESelectInfo::Direct);
		Panel->bPreferTreeSelection = true;
		Panel->CopyContext();
		FPlatformApplicationMisc::ClipboardPaste(Copied);
		TestTrue(TEXT("Plain input context actually copied"), Copied.Contains(UnconditionedLeaf->Trail));
		TestFalse(TEXT("No false hidden label without condition"), Copied.Contains(TEXT("hidden by condition")));
		TestFalse(TEXT("No false disabled label without condition"), Copied.Contains(TEXT("disabled by condition")));
		FPlatformApplicationMisc::ClipboardCopy(*PreviousClipboard);
	}
	Panel->Search->SetText(FText::FromString(TEXT("NoSuchNode_ForgeTest")));
	TestEqual(TEXT("Unmatched search hides all roots"), Panel->VisibleRoots.Num(), 0);
	Panel->Search->SetText(FText::GetEmpty());
	TestEqual(TEXT("Clear restores roots"), Panel->VisibleRoots.Num(), 2);
	TSet<UNiagaraStackEntry*> VisibleEntries;
	TFunction<void(const TSharedPtr<FVFXForgeNiagaraNavItem>&)> CheckVisible = [&](const auto& Item)
	{
		TestFalse(TEXT("Default tree excludes hidden entries"), Item->bHidden);
		VisibleEntries.Add(Item->Entry.Get());
		for (const auto& Child : Item->Children) CheckVisible(Child);
	};
	for (const auto& Root : Panel->Roots) CheckVisible(Root);
	Panel->bShowHidden = true;
	Panel->Rebuild();
	int32 HiddenCount = 0;
	TFunction<void(const TSharedPtr<FVFXForgeNiagaraNavItem>&)> CheckHidden = [&](const auto& Item)
	{
		if (Item->bHidden)
		{
			++HiddenCount;
			TestFalse(TEXT("Hidden entry absent from default tree"), VisibleEntries.Contains(Item->Entry.Get()));
			Panel->Select(Item, ESelectInfo::Direct);
			TestTrue(TEXT("Context labels hidden entries"), Panel->DescribeItem(*Item)->GetBoolField(TEXT("hidden_in_stack")));
		}
		for (const auto& Child : Item->Children) CheckHidden(Child);
	};
	for (const auto& Root : Panel->Roots) CheckHidden(Root);
	TestTrue(TEXT("Fixture exercises hidden input filtering"), HiddenCount > 0);
	if (bCapture)
	{
		FVFXForgeNiagaraInspection::FModuleInputQuery Query;
		Query.AssetPath = System->GetPathName();
		Query.MaxInputsPerModule = 200;
		TSharedPtr<FJsonObject> Inspection;
		TestTrue(TEXT("Live fixture MCP input reader succeeds"), FVFXForgeNiagaraInspection::ReadModuleInputs(Query, Inspection));
		int32 KnownHidden = 0, KnownVisible = 0, Unknown = 0;
		TFunction<void(const TSharedPtr<FJsonValue>&)> CheckVisibility = [&](const auto& Value)
		{
			if (Value->Type == EJson::Array) for (const auto& Child : Value->AsArray()) CheckVisibility(Child);
			if (Value->Type != EJson::Object) return;
			const auto Object = Value->AsObject();
			if (Object->HasField(TEXT("is_hidden_in_stack")))
			{
				const auto Field = Object->Values[TEXT("is_hidden_in_stack")];
				if (Field->IsNull()) ++Unknown;
				else if (Field->AsBool()) ++KnownHidden;
				else ++KnownVisible;
				TestEqual(TEXT("Legacy flag explicitly graph-only"), Object->GetStringField(TEXT("is_hidden_scope")), FString(TEXT("graph_input_filter_only")));
			}
			for (const auto& Pair : Object->Values) CheckVisibility(Pair.Value);
		};
		if (Inspection) CheckVisibility(MakeShared<FJsonValueObject>(Inspection));
		TestTrue(TEXT("Live reader identifies hidden and visible inputs"), KnownHidden > 0 && KnownVisible > 0);
		TestTrue(TEXT("Non-stack graph variables report unknown UI visibility"), Unknown > 0);
	}
	Panel->bShowHidden = false;
	Panel->Rebuild();
	TestFalse(TEXT("Inspection does not dirty system"), Package->IsDirty());
	const FString EmitterSummary = Panel->DescribeEmitter(*Panel->Roots[1]);
	TestTrue(TEXT("Emitter metadata includes simulation target"), EmitterSummary.Contains(TEXT("SimTarget=")));
	TestTrue(TEXT("Emitter and system bounds are distinct"), EmitterSummary.Contains(TEXT("EmitterBounds=")) && EmitterSummary.Contains(TEXT("SystemFixedBounds=")));
	// Mutate only the transient test fixture, after the read-only assertion above.
	UNiagaraStackFunctionInput* FloatInput = nullptr;
	TFunction<void(const TSharedPtr<FVFXForgeNiagaraNavItem>&)> FindFloat = [&](const auto& Item)
	{
		if (auto* Input = Cast<UNiagaraStackFunctionInput>(Item->Entry.Get()); Input && !Item->bHidden && Input->GetInputType() == FNiagaraTypeDefinition::GetFloatDef() && !Input->IsStaticParameter()) FloatInput = Input;
		for (const auto& Child : Item->Children) FindFloat(Child);
	};
	for (const auto& Root : Panel->Roots) FindFloat(Root);
	TestNotNull(TEXT("Fixture has float input for linked context test"), FloatInput);
	if (FloatInput)
	{
		FNiagaraVariable Speed(FNiagaraTypeDefinition::GetFloatDef(), TEXT("User.Speed")); Speed.SetValue(300.0f);
		System->GetExposedParameters().AddParameter(Speed); System->GetExposedParameters().SetParameterData(Speed.GetData(), Speed);
		FloatInput->SetLinkedParameterValue(Speed);
		const FString LinkedText = Panel->DescribeInput(FloatInput);
		TestTrue(TEXT("Linked context resolves default"), LinkedText.Contains(TEXT("User.Speed = 300")));
		TestTrue(TEXT("Linked context does not claim runtime value"), LinkedText.Contains(TEXT("asset default; runtime may override")));
		FloatInput->Reset();
	}
	if (bCapture)
	{
		// Detached widget snapshot; timer must not replace the isolated fixture with the foreground editor.
		// Keep the fixture view model to capture the live solo badge and toolbar state.
		VM->IsolateEmitters(TArray<FGuid>{VM->GetEmitterHandleViewModels()[0]->GetId()});
		for (const auto& Root : Panel->Roots) { Panel->Tree->SetItemExpansion(Root, true); for (const auto& Child : Root->Children) Panel->Tree->SetItemExpansion(Child, true); }
		TSet<FString> HighlightedKinds;
		TFunction<void(const TSharedPtr<FVFXForgeNiagaraNavItem>&)> SelectKinds = [&](const auto& Item)
		{
			if ((Item->Kind == TEXT("Emitter") || Item->Kind == TEXT("Stage") || Item->Kind == TEXT("Module")) && !HighlightedKinds.Contains(Item->Kind))
			{
				Panel->Tree->SetItemSelection(Item, true, ESelectInfo::Direct);
				HighlightedKinds.Add(Item->Kind);
			}
			for (const auto& Child : Item->Children) SelectKinds(Child);
		};
		for (const auto& Root : Panel->Roots) SelectKinds(Root);
		auto Window = SNew(SWindow).ClientSize(FVector2D(460,650)).CreateTitleBar(false).FocusWhenFirstShown(false)[Panel];
		FSlateApplication::Get().AddWindow(Window, true);
		FSlateApplication::Get().Tick();
		TArray<FColor> Pixels; FIntVector Size;
		if (TestTrue(TEXT("Niagara panel screenshot"), FSlateApplication::Get().TakeScreenshot(Panel, Pixels, Size)) && !Pixels.IsEmpty())
		{
			for (auto& Pixel : Pixels) Pixel.A = 255;
			auto& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
			auto Wrapper = Module.CreateImageWrapper(EImageFormat::PNG);
			const FString Dir = FPaths::ProjectSavedDir() / TEXT("NavigatorQA");
			IFileManager::Get().MakeDirectory(*Dir, true);
			TestTrue(TEXT("Niagara PNG saved"), Wrapper->SetRaw(Pixels.GetData(), Pixels.Num()*sizeof(FColor), Size.X, Size.Y, ERGBFormat::BGRA,8)
				&& FFileHelper::SaveArrayToFile(Wrapper->GetCompressed(), *(Dir / TEXT("NiagaraNavigator.png"))));
		}
		FSlateApplication::Get().RequestDestroyWindow(Window);
		Panel->ClearSolo();
	}
	Panel->System.Reset(); Panel->ViewModel.Reset();
	if (bCapture) GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->CloseAllEditorsForAsset(System.Get());
	Package->SetDirtyFlag(false);
	return true;
}
