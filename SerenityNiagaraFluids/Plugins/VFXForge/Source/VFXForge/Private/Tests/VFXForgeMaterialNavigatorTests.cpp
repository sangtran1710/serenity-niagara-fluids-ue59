#include "CoreMinimal.h"
#include "Editor.h"
#include "IMaterialEditor.h"
#include "MaterialGraph/MaterialGraph.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionComment.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Misc/AutomationTest.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialFunction.h"
#include "Materials/MaterialExpressionFunctionOutput.h"
#include "Framework/Docking/TabManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Navigator/VFXForgeMaterialNavigator.h"
#include "Navigator/SVFXForgeNavigatorPanel.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/SWindow.h"
#include "Framework/Application/SlateApplication.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Widgets/Views/SListView.h"

namespace
{
UMaterial* MakeNavigatorFixture()
{
	const FString PackageName = TEXT("/Game/VFXForgeTests/Navigator_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	UPackage* Package = CreatePackage(*PackageName);
	UMaterial* Material = NewObject<UMaterial>(Package, TEXT("NavigatorMaterial"), RF_Public | RF_Standalone | RF_Transient);
	for (int32 Index = 0; Index < 3; ++Index)
	{
		UMaterialExpressionMultiply* Node = NewObject<UMaterialExpressionMultiply>(Material);
		Node->Material = Material;
		// Intentionally identical class and coordinates.
		Material->GetExpressionCollection().AddExpression(Node);
	}
	Package->SetDirtyFlag(false);
	return Material;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialNavigatorResolutionTest,
	"VFXForge.Navigator.MaterialTargetResolution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialNavigatorResolutionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UMaterial* Fixture = MakeNavigatorFixture();
	const FString MaterialObjectPath = Fixture->GetPathName();
	FString LoadError;
	TestNotNull(TEXT("Canonical Material object path loads"), FVFXForgeMaterialNavigator::LoadMaterial(MaterialObjectPath, LoadError));
	TestNotNull(TEXT("Content-relative uasset path is normalized"), FVFXForgeMaterialNavigator::LoadMaterial(
		MaterialObjectPath.Replace(TEXT("/Game/"), TEXT("/Content/")), LoadError));
	TestNotNull(TEXT("Copy Reference path is normalized"), FVFXForgeMaterialNavigator::LoadMaterial(
		FString::Printf(TEXT("Material'%s'"), *MaterialObjectPath), LoadError));

	UMaterial* Material = NewObject<UMaterial>();
	TestNotNull(TEXT("Transient Material exists"), Material);
	if (!Material)
	{
		return false;
	}

	const FGuid DuplicateGuid = FGuid::NewGuid();
	UMaterialExpressionScalarParameter* First = NewObject<UMaterialExpressionScalarParameter>(Material);
	First->Material = Material;
	First->ParameterName = TEXT("Depth");
	First->MaterialExpressionGuid = DuplicateGuid;
	First->MaterialExpressionEditorX = 100;
	First->MaterialExpressionEditorY = 200;
	Material->GetExpressionCollection().AddExpression(First);

	UMaterialExpressionScalarParameter* Second = NewObject<UMaterialExpressionScalarParameter>(Material);
	Second->Material = Material;
	Second->ParameterName = TEXT("DepthSecondary");
	Second->MaterialExpressionGuid = DuplicateGuid;
	Second->MaterialExpressionEditorX = 700;
	Second->MaterialExpressionEditorY = 900;
	Material->GetExpressionCollection().AddExpression(Second);

	UMaterialExpressionComment* Comment = NewObject<UMaterialExpressionComment>(Material);
	Comment->Material = Material;
	Comment->Text = TEXT("POM core");
	Comment->MaterialExpressionGuid = DuplicateGuid;
	Material->GetExpressionCollection().AddComment(Comment);

	struct FReportedMultiplyCase
	{
		const TCHAR* ObjectName;
		int32 EditorX;
		int32 EditorY;
	};
	const FReportedMultiplyCase ReportedMultiplyCases[] = {
		{ TEXT("MaterialExpressionMultiply_10"), 1312, 80 },
		{ TEXT("MaterialExpressionMultiply_14"), 1136, 80 },
		{ TEXT("MaterialExpressionMultiply_7"), 1648, 576 },
		{ TEXT("MaterialExpressionMultiply_16"), 816, 720 },
		{ TEXT("MaterialExpressionMultiply_0"), 992, 160 },
	};
	TArray<UMaterialExpressionMultiply*> ReportedMultiplies;
	for (const FReportedMultiplyCase& ReportedCase : ReportedMultiplyCases)
	{
		UMaterialExpressionMultiply* Multiply = NewObject<UMaterialExpressionMultiply>(
			Material,
			UMaterialExpressionMultiply::StaticClass(),
			ReportedCase.ObjectName);
		Multiply->Material = Material;
		Multiply->MaterialExpressionEditorX = ReportedCase.EditorX;
		Multiply->MaterialExpressionEditorY = ReportedCase.EditorY;
		Material->GetExpressionCollection().AddExpression(Multiply);
		ReportedMultiplies.Add(Multiply);
	}

	TArray<TSharedPtr<FVFXForgeNavigatorTarget>> Targets;
	FVFXForgeMaterialNavigator::FindTargets(*Material, TEXT("DepthSecondary"), Targets);
	TestEqual(TEXT("Parameter search returns one exact textual match"), Targets.Num(), 1);
	if (Targets.Num() == 1)
	{
		TestTrue(TEXT("Object path resolves the intended node despite duplicate GUIDs"),
			FVFXForgeMaterialNavigator::ResolveTarget(*Material, *Targets[0]) == Second);
	}

	FVFXForgeMaterialNavigator::FindTargets(*Material, TEXT("POM core"), Targets);
	TestEqual(TEXT("Comment text is searchable"), Targets.Num(), 1);
	if (Targets.Num() == 1)
	{
		TestTrue(TEXT("Comment target resolves"), FVFXForgeMaterialNavigator::ResolveTarget(*Material, *Targets[0]) == Comment);
	}

	for (int32 CaseIndex = 0; CaseIndex < UE_ARRAY_COUNT(ReportedMultiplyCases); ++CaseIndex)
	{
		const FReportedMultiplyCase& ReportedCase = ReportedMultiplyCases[CaseIndex];
		FVFXForgeMaterialNavigator::FindTargets(*Material, ReportedCase.ObjectName, Targets);
		TestEqual(FString::Printf(TEXT("%s is searchable by object identity"), ReportedCase.ObjectName), Targets.Num(), 1);
		if (Targets.Num() == 1)
		{
			TestEqual(FString::Printf(TEXT("%s preserves X"), ReportedCase.ObjectName), Targets[0]->EditorX, ReportedCase.EditorX);
			TestEqual(FString::Printf(TEXT("%s preserves Y"), ReportedCase.ObjectName), Targets[0]->EditorY, ReportedCase.EditorY);
			TestTrue(FString::Printf(TEXT("%s resolves exactly"), ReportedCase.ObjectName),
				FVFXForgeMaterialNavigator::ResolveTarget(*Material, *Targets[0]) == ReportedMultiplies[CaseIndex]);
		}
	}

	FVFXForgeMaterialNavigator::FindTargets(*Fixture, FString(), Targets);
	UMaterial* Duplicate = DuplicateObject<UMaterial>(Fixture, GetTransientPackage());
	for (const auto& Target : Targets)
	{
		UMaterialExpression* Resolved = FVFXForgeMaterialNavigator::ResolveTarget(*Duplicate, *Target);
		TestTrue(TEXT("Overlapping nodes resolve by identity across preview duplication"),
			Resolved && Resolved->GetFName() == Target->ExpressionName);
	}
	const auto RemovedTarget = Targets[0];
	Fixture->GetExpressionCollection().RemoveExpression(RemovedTarget->Expression.Get());
	TestNull(TEXT("Deleted node does not resolve to its overlapping neighbour"),
		FVFXForgeMaterialNavigator::ResolveTarget(*Fixture, *RemovedTarget));
	int32 MovedCount = -1;
	TestFalse(TEXT("Arrange rejects a material without its active editor"),
		FVFXForgeMaterialNavigator::ArrangeSelectedNodes(*Fixture, LoadError, MovedCount));
	TestEqual(TEXT("Rejected arrange moves nothing"), MovedCount, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialNavigatorConnectionTraceTest,
	"VFXForge.Navigator.MaterialConnectionTrace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialNavigatorConnectionTraceTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UMaterial* Material = NewObject<UMaterial>();
	TestNotNull(TEXT("Transient trace Material exists"), Material);
	if (!Material)
	{
		return false;
	}

	auto AddExpression = [Material]<typename T>(const TCHAR* Name, int32 X)
	{
		T* Expression = NewObject<T>(Material, T::StaticClass(), Name);
		Expression->Material = Material;
		Expression->MaterialExpressionEditorX = X;
		Expression->MaterialExpressionEditorY = 0;
		Material->GetExpressionCollection().AddExpression(Expression);
		return Expression;
	};

	UMaterialExpressionScalarParameter* Source = AddExpression.operator()<UMaterialExpressionScalarParameter>(TEXT("TraceSource"), 0);
	UMaterialExpressionMultiply* Upstream = AddExpression.operator()<UMaterialExpressionMultiply>(TEXT("TraceUpstream"), 200);
	UMaterialExpressionMultiply* TargetExpression = AddExpression.operator()<UMaterialExpressionMultiply>(TEXT("TraceTarget"), 400);
	UMaterialExpressionAdd* Downstream = AddExpression.operator()<UMaterialExpressionAdd>(TEXT("TraceDownstream"), 600);
	UMaterialExpressionAdd* Sink = AddExpression.operator()<UMaterialExpressionAdd>(TEXT("TraceSink"), 800);
	Upstream->A.Connect(0, Source);
	TargetExpression->A.Connect(0, Upstream);
	Downstream->A.Connect(0, TargetExpression);
	Sink->A.Connect(0, Downstream);

	UMaterialGraph* Graph = NewObject<UMaterialGraph>(Material);
	Graph->Material = Material;
	Graph->RebuildGraph();

	TArray<TSharedPtr<FVFXForgeNavigatorTarget>> Targets;
	FVFXForgeMaterialNavigator::FindTargets(*Material, TEXT("TraceTarget"), Targets);
	TestEqual(TEXT("Trace target is discoverable"), Targets.Num(), 1);
	if (Targets.Num() != 1)
	{
		return false;
	}

	const FString Trace = FVFXForgeMaterialNavigator::DescribeConnections(*Material, *Targets[0]);
	TestTrue(TEXT("Trace reports its bounded depth"), Trace.Contains(TEXT("Connections (max 2 hops)")));
	TestTrue(TEXT("Trace includes direct edges"), Trace.Contains(TEXT("h1 |")));
	TestTrue(TEXT("Trace includes second-hop edges"), Trace.Contains(TEXT("h2 |")));
	TestTrue(TEXT("Trace includes Material pin types"), Trace.Contains(TEXT("[Float1]")));
	TestTrue(TEXT("Trace includes both directions"), Trace.Contains(TEXT("Upstream")) && Trace.Contains(TEXT("Downstream")));
	TArray<TSharedPtr<FVFXForgeNavigatorTarget>> Region;
	FVFXForgeMaterialNavigator::FindTargets(*Material, TEXT("TraceUpstream"), Region);
	Region.Append(Targets);
	const FString Compact = FVFXForgeMaterialNavigator::BuildCompactContext(*Material, Region);
	TestTrue(TEXT("Multi-node context declares region"), Compact.Contains(TEXT("region (2 selected)")));
	TestTrue(TEXT("Region contains both exact identities"), Compact.Contains(TEXT("TraceUpstream")) && Compact.Contains(TEXT("TraceTarget")));
	TestTrue(TEXT("Region includes incoming and outgoing boundary"), Compact.Contains(TEXT("TraceSource")) && Compact.Contains(TEXT("TraceDownstream")));
	TestFalse(TEXT("Region excludes second-hop neighbour"), Compact.Contains(TEXT("TraceSink")));
	auto* Custom = AddExpression.operator()<UMaterialExpressionCustom>(TEXT("CustomContextTest"), 1000);
	Custom->Code = TEXT("// preserve newline\nreturn 0.5;");
	TArray<TSharedPtr<FVFXForgeNavigatorTarget>> CustomTargets;
	FVFXForgeMaterialNavigator::FindTargets(*Material, TEXT("CustomContextTest"), CustomTargets);
	TestEqual(TEXT("Custom context target found"), CustomTargets.Num(), 1);
	const FString CustomContext = FVFXForgeMaterialNavigator::BuildCompactContext(*Material, CustomTargets);
	TestTrue(TEXT("Custom context includes HLSL body"), CustomContext.Contains(TEXT("return 0.5;")));
	TestTrue(TEXT("Custom context includes output type"), CustomContext.Contains(TEXT("OutputType=")));
	Custom->Code = FString::ChrN(1800, TCHAR('x'));
	const FString LongContext = FVFXForgeMaterialNavigator::BuildCompactContext(*Material, CustomTargets);
	TestTrue(TEXT("Long HLSL is explicitly truncated"), LongContext.Contains(TEXT("truncated; inspect source for remainder")));
	TestFalse(TEXT("Trace does not depend on an open Slate editor"), Trace.Contains(TEXT("not available")));
	TargetExpression->A.Expression = nullptr;
	Graph->RebuildGraph();
	const FString RewiredTrace = FVFXForgeMaterialNavigator::DescribeConnections(*Material, *Targets[0]);
	TestTrue(TEXT("Same target reflects disconnected input"), RewiredTrace.Contains(TEXT("Upstream\nnone")));
	TestNotEqual(TEXT("Rewiring changes trace without changing selection"), RewiredTrace, Trace);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeMaterialFunctionNavigatorTest,
	"VFXForge.Navigator.MaterialFunctionEditor", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeMaterialFunctionNavigatorTest::RunTest(const FString& Parameters)
{
	UPackage* Package = CreatePackage(*(TEXT("/Game/VFXForgeTests/MFNavigator_") + FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	TStrongObjectPtr<UMaterialFunction> Function(NewObject<UMaterialFunction>(Package, TEXT("MF_Navigator"), RF_Public | RF_Standalone | RF_Transient));
	auto* Output = NewObject<UMaterialExpressionFunctionOutput>(Function.Get(), TEXT("FunctionResult"));
	Output->Function = Function.Get();
	Output->OutputName = TEXT("Result");
	Output->ConditionallyGenerateId(true);
	auto* Value = NewObject<UMaterialExpressionScalarParameter>(Function.Get(), TEXT("FunctionValue"));
	Value->Function = Function.Get(); Value->ParameterName = TEXT("Amount"); Value->DefaultValue = 0.5f;
	Function->GetExpressionCollection().AddExpression(Value);
	Output->A.Connect(0, Value);
	Function->GetExpressionCollection().AddExpression(Output);
	FString Error;
	TestEqual(TEXT("MF reference resolves"), FVFXForgeMaterialNavigator::LoadMaterial(Function->GetPathName(), Error), static_cast<UObject*>(Function.Get()));
	TArray<TSharedPtr<FVFXForgeNavigatorTarget>> Targets;
	FVFXForgeMaterialNavigator::FindTargets(*Function, FString(), Targets);
	TestEqual(TEXT("Closed MF lists expressions"), Targets.Num(), 2);
	auto* Subsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	Subsystem->OpenEditorForAsset(Function.Get());
	auto* Editor = Subsystem->FindEditorForAsset(Function.Get(), false);
	if (!TestNotNull(TEXT("MF editor opens"), Editor)) return false;
	TestTrue(TEXT("MF editor has its own Navigator"), Editor->GetAssociatedTabManager()->HasTabSpawner(FName(TEXT("VFXForgeLocalMaterialNavigator"))));
	FVFXForgeMaterialNavigator::FindTargets(*Function, FString(), Targets);
	TestTrue(TEXT("Open MF resolves live expressions"), Targets.Num() > 0);
	if (Targets.Num())
	{
		TestEqual(TEXT("MF target retains source asset path"), Targets[0]->AssetPath, Function->GetPathName());
		TestTrue(TEXT("MF resolved expression has live graph node"), Targets[0]->Expression.IsValid() && Targets[0]->Expression->GraphNode != nullptr);
		TestTrue(TEXT("MF focus succeeds"), FVFXForgeMaterialNavigator::FocusTarget(*Function, *Targets[0], Error));
		FSlateApplication::Get().Tick();
		TArray<TSharedPtr<FVFXForgeNavigatorTarget>> Selected;
		TestTrue(TEXT("MF graph selection readable"), FVFXForgeMaterialNavigator::GetSelectedTargets(*Function, Selected, Error));
		TestTrue(TEXT("MF copy identifies function"), FVFXForgeMaterialNavigator::BuildCompactContext(*Function, Selected).Contains(TEXT("| Material Function |")));
	}
	auto* NewExpression = static_cast<IMaterialEditor*>(Editor)->CreateNewMaterialExpression(UMaterialExpressionMultiply::StaticClass(), FVector2D(300,200), true, false);
	TestNotNull(TEXT("Unsaved MF preview node created in test fixture"), NewExpression);
	FVFXForgeMaterialNavigator::FindTargets(*Function, FString(), Targets);
	TestTrue(TEXT("Navigator sees unsaved preview node"), Targets.ContainsByPredicate([NewExpression](const auto& Target) { return Target->Expression.Get() == NewExpression; }));
	TArray<TSharedPtr<FVFXForgeNavigatorTarget>> NewSelection;
	TestTrue(TEXT("Unsaved MF selection readable"), FVFXForgeMaterialNavigator::GetSelectedTargets(*Function, NewSelection, Error));
	if (NewExpression) TestTrue(TEXT("Unsaved node included in copy"), FVFXForgeMaterialNavigator::BuildCompactContext(*Function, NewSelection).Contains(NewExpression->GetName()));
	static_cast<IMaterialEditor*>(Editor)->DeleteSelectedNodes();
	TSharedRef<SVFXForgeNavigatorPanel> Panel = SNew(SVFXForgeNavigatorPanel).ContextAsset(Function.Get());
	TStrongObjectPtr<UMaterial> Other(MakeNavigatorFixture());
	Subsystem->OpenEditorForAsset(Other.Get());
	TestEqual(TEXT("Bound MF context survives activating another Material"), Panel->GetContextAsset(Error), static_cast<UObject*>(Function.Get()));
	auto* OtherEditor = Subsystem->FindEditorForAsset(Other.Get(), false);
	TestTrue(TEXT("Second Material has separate Navigator manager"), OtherEditor && OtherEditor->GetAssociatedTabManager() != Editor->GetAssociatedTabManager() && OtherEditor->GetAssociatedTabManager()->HasTabSpawner(FName(TEXT("VFXForgeLocalMaterialNavigator"))));
	Package->SetDirtyFlag(false); Other->GetOutermost()->SetDirtyFlag(false);
	// Dispose only this transient fixture, without an Apply/Save prompt for preview edits.
	Editor->CloseWindow(EAssetEditorCloseReason::AssetForceDeleted);
	TestNull(TEXT("Closed owner cannot fall back to another asset"), Panel->GetContextAsset(Error));
	Subsystem->CloseAllEditorsForAsset(Other.Get());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeNavigatorPanelStateTest,
	"VFXForge.Navigator.PanelSelectionReset", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNavigatorPanelStateTest::RunTest(const FString& Parameters)
{
	TSharedRef<SVFXForgeNavigatorPanel> Panel = SNew(SVFXForgeNavigatorPanel);
	Panel->bAutoSync = false;
	TestTrue(TEXT("Blank list offers quick actions"), Panel->ContextMenu().IsValid());
	Panel->SelectedTarget = MakeShared<FVFXForgeNavigatorTarget>();
	Panel->LastGraphSelectionKey = TEXT("PreviousMaterial.Node");
	Panel->LensDetailsText->SetText(FText::FromString(TEXT("Stale connection")));
	Panel->ClearSelection();
	TestFalse(TEXT("Clearing context invalidates selected target"), Panel->SelectedTarget.IsValid());
	TestTrue(TEXT("Clearing context invalidates selection identity"), Panel->LastGraphSelectionKey.IsEmpty());
	TestFalse(TEXT("Clearing context removes old Lens details"), Panel->LensDetailsText->GetText().ToString().Contains(TEXT("Stale connection")));
	UMaterial* FirstMaterial = MakeNavigatorFixture();
	UMaterial* SecondMaterial = MakeNavigatorFixture();
	TArray<TSharedPtr<FVFXForgeNavigatorTarget>> Targets;
	FVFXForgeMaterialNavigator::FindTargets(*FirstMaterial, FString(), Targets);
	Panel->SelectedTarget = Targets[0];
	Panel->AssetPathBox->SetText(FText::FromString(SecondMaterial->GetPathName()));
	Panel->FindTargets();
	TestFalse(TEXT("Finding another material clears the old target"), Panel->SelectedTarget.IsValid());
	TestEqual(TEXT("Find establishes the new material context"), Panel->LastMaterialPath, SecondMaterial->GetPathName());
	Panel->SelectedTarget = Targets[0];
	Panel->SyncGraphSelection();
	TestFalse(TEXT("Unavailable graph selection clears the old target"), Panel->SelectedTarget.IsValid());
	Panel->AssetPathBox->SetText(FText::FromString(SecondMaterial->GetPathName()));
	Panel->FindTargets();
	TestEqual(TEXT("Secondary math group starts collapsed"), Panel->GroupedTargets.Num(), 1);
	Panel->ToggleCategory(TEXT("Math & Blend"));
	TestEqual(TEXT("Expanding exposes all three nodes"), Panel->GroupedTargets.Num(), 4);
	Panel->TargetList->SetSelection(Panel->GroupedTargets[0], ESelectInfo::Direct);
	TestTrue(TEXT("Category offers quick actions"), Panel->ContextMenu().IsValid());
	Panel->TargetList->SetSelection(Panel->GroupedTargets[1], ESelectInfo::Direct);
	TestTrue(TEXT("Node offers quick actions"), Panel->ContextMenu().IsValid());
	Panel->ToggleCategory(TEXT("Math & Blend"));
	Panel->QueryBox->SetText(FText::FromString(TEXT("Multiply")));
	TestEqual(TEXT("Search reveals matches inside collapsed groups"), Panel->GroupedTargets.Num(), 4);
	Panel->QueryBox->SetText(FText::GetEmpty());
	TestEqual(TEXT("Clearing search restores collapsed group"), Panel->GroupedTargets.Num(), 1);
	FVFXForgeNavigatorTarget DisplayTarget;
	DisplayTarget.Label = TEXT("Multiply  [MaterialExpressionMultiply]  (200, 300)");
	TestEqual(TEXT("Display name excludes class and coordinates"), Panel->GetDisplayName(DisplayTarget), FString(TEXT("Multiply")));
	DisplayTarget.ExpressionClass = TEXT("MaterialExpressionTextureCoordinate");
	DisplayTarget.Label = TEXT("TexCoord[0]  [MaterialExpressionTextureCoordinate]  (20, 30)");
	TestEqual(TEXT("Display preserves UV index without debug suffix"), Panel->GetDisplayName(DisplayTarget), FString(TEXT("TexCoord[0]")));
	TestEqual(TEXT("UV coordinates are categorized explicitly"), Panel->GetCategory(DisplayTarget), FString(TEXT("Textures & UVs")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FVFXForgeMaterialNavigatorFocusCoverageTest,
	"VFXForge.Navigator.MaterialFocusCoverage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVFXForgeNavigatorLayoutCaptureTest,
	"VFXForge.Navigator.LayoutCapture", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVFXForgeNavigatorLayoutCaptureTest::RunTest(const FString& Parameters)
{
	if (!FParse::Param(FCommandLine::Get(), TEXT("NavigatorLayoutCapture")))
	{
		AddInfo(TEXT("Opt-in render check: pass -NavigatorLayoutCapture with a rendering RHI."));
		return true;
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("nullrhi")))
	{
		AddError(TEXT("Layout capture requires a rendering RHI."));
		return false;
	}
	for (int32 Width : { 360, 640 })
	{
		TSharedRef<SVFXForgeNavigatorPanel> Panel = SNew(SVFXForgeNavigatorPanel);
		Panel->bAutoSync = false;
		Panel->LastMaterialPath = TEXT("/Game/VFXForgeTests/M_Readability.M_Readability");
		Panel->ContextText->SetText(FText::FromString(TEXT("M_Readability")));
		Panel->SetStatus(TEXT("Click to select a node. Hover for details."));
		auto Add = [&Panel](const TCHAR* Name, const TCHAR* Type, bool bParameter = false)
		{
			auto Target = MakeShared<FVFXForgeNavigatorTarget>();
			Target->Label = Name;
			Target->ExpressionClass = FString(TEXT("MaterialExpression")) + Type;
			if (bParameter) Target->ParameterName = Name;
			Panel->Targets.Add(Target);
		};
		Add(TEXT("Base Color Gain"), TEXT("VectorParameter"), true);
		Add(TEXT("Distortion Strength"), TEXT("ScalarParameter"), true);
		Add(TEXT("Distortion Scale"), TEXT("ScalarParameter"), true);
		Add(TEXT("TexCoord[0]"), TEXT("TextureCoordinate"));
		Add(TEXT("Texture Sample (T_LongDescriptiveNoiseTextureName_CenteredTiling)"), TEXT("TextureSample"));
		Add(TEXT("NormalFromHeightmap"), TEXT("MaterialFunctionCall"));
		Add(TEXT("Multiply"), TEXT("Multiply"));
		Add(TEXT("Add"), TEXT("Add"));
		Panel->RebuildGroupedTargets();
		Panel->TargetList->RequestListRefresh();
		TSharedRef<SWindow> Window = SNew(SWindow).ClientSize(FVector2D(Width, 720))
			.CreateTitleBar(false).SupportsMaximize(false).SupportsMinimize(false)
			.FocusWhenFirstShown(false)[Panel];
		FSlateApplication::Get().AddWindow(Window, true);
		Window->SlatePrepass();
		FSlateApplication::Get().Tick();
		TArray<FColor> Pixels;
		FIntVector Size;
		const bool bCaptured = FSlateApplication::Get().TakeScreenshot(Panel, Pixels, Size);
		TestTrue(TEXT("Slate panel renders to pixels"), bCaptured && !Pixels.IsEmpty());
		if (bCaptured && !Pixels.IsEmpty())
		{
			for (FColor& Pixel : Pixels) Pixel.A = 255;
			IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
			auto Wrapper = Module.CreateImageWrapper(EImageFormat::PNG);
			const FString Directory = FPaths::ProjectSavedDir() / TEXT("NavigatorQA");
			IFileManager::Get().MakeDirectory(*Directory, true);
			const FString Path = Directory / FString::Printf(TEXT("Navigator_%d.png"), Width);
			TestTrue(TEXT("Layout PNG saved"), Wrapper->SetRaw(Pixels.GetData(), Pixels.Num() * sizeof(FColor), Size.X, Size.Y, ERGBFormat::BGRA, 8)
				&& FFileHelper::SaveArrayToFile(Wrapper->GetCompressed(), *Path));
		}
		FSlateApplication::Get().RequestDestroyWindow(Window);
	}
	return true;
}

class FVFXForgeVerifyMaterialFocusCommand final : public IAutomationLatentCommand
{
public:
	FVFXForgeVerifyMaterialFocusCommand(
		FAutomationTestBase* InTest,
		TWeakObjectPtr<UMaterial> InMaterial,
		TSharedPtr<FVFXForgeNavigatorTarget> InTarget)
		: Test(InTest)
		, Material(InMaterial)
		, Target(MoveTemp(InTarget))
	{
	}

	virtual bool Update() override
	{
		UMaterial* OriginalMaterial = Material.Get();
		if (!Test || !OriginalMaterial || !Target.IsValid() || !GEditor)
		{
			return true;
		}

		if (!bFocusIssued)
		{
			FString Error;
			Test->TestTrue(FString::Printf(TEXT("%s focus call succeeds"), *Target->Label),
				FVFXForgeMaterialNavigator::FocusTarget(*OriginalMaterial, *Target, Error));
			bFocusIssued = true;
			FocusIssuedAt = FPlatformTime::Seconds();
			return false;
		}
		if (FPlatformTime::Seconds() - FocusIssuedAt < 0.15)
		{
			return false;
		}

		UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
		IAssetEditorInstance* EditorInstance = AssetEditorSubsystem
			? AssetEditorSubsystem->FindEditorForAsset(OriginalMaterial, false)
			: nullptr;
		if (!EditorInstance || EditorInstance->GetEditorName() != TEXT("MaterialEditor"))
		{
			Test->AddError(FString::Printf(TEXT("Material Editor disappeared while checking %s."), *Target->Label));
			return true;
		}

		IMaterialEditor* MaterialEditor = static_cast<IMaterialEditor*>(EditorInstance);
		UMaterial* EditorMaterial = Cast<UMaterial>(MaterialEditor->GetMaterialInterface());
		UMaterialExpression* Expression = EditorMaterial
			? FVFXForgeMaterialNavigator::ResolveTarget(*EditorMaterial, *Target)
			: nullptr;
		const TSet<UObject*> SelectedNodes = MaterialEditor->GetSelectedNodes();
		Test->TestTrue(FString::Printf(TEXT("%s graph node is selected after Slate tick"), *Target->Label),
			Expression && Expression->GraphNode && SelectedNodes.Contains(Expression->GraphNode));
		FString SelectError;
		Test->TestTrue(TEXT("Select-only operation resolves the live graph"),
			FVFXForgeMaterialNavigator::SelectTarget(*OriginalMaterial, *Target, SelectError));
		Test->TestTrue(TEXT("Select-only keeps exactly the requested node selected"),
			Expression && Expression->GraphNode && MaterialEditor->GetSelectedNodes().Num() == 1
			&& MaterialEditor->GetSelectedNodes().Contains(Expression->GraphNode));
		return true;
	}

private:
	FAutomationTestBase* Test = nullptr;
	TWeakObjectPtr<UMaterial> Material;
	TSharedPtr<FVFXForgeNavigatorTarget> Target;
	bool bFocusIssued = false;
	double FocusIssuedAt = 0.0;
};

bool FVFXForgeMaterialNavigatorFocusCoverageTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	if (FParse::Param(FCommandLine::Get(), TEXT("nullrhi")))
	{
		AddWarning(TEXT("SKIPPED: MaterialFocusCoverage requires native Slate windows; NullRHI cannot close Material Editor windows safely."));
		return true;
	}
	FString Error;
	UMaterial* Material = MakeNavigatorFixture();
	TestNotNull(TEXT("Self-contained focus Material exists"), Material);
	if (!Material || !GEditor)
	{
		return false;
	}

	UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	TestNotNull(TEXT("Asset Editor subsystem exists"), AssetEditorSubsystem);
	if (!AssetEditorSubsystem || !AssetEditorSubsystem->OpenEditorForAsset(Material))
	{
		AddError(TEXT("Could not open the Material Editor for focus coverage."));
		return false;
	}

	IAssetEditorInstance* EditorInstance = AssetEditorSubsystem->FindEditorForAsset(Material, false);
	TestTrue(TEXT("Base Material Editor is open"), EditorInstance && EditorInstance->GetEditorName() == TEXT("MaterialEditor"));
	if (!EditorInstance || EditorInstance->GetEditorName() != TEXT("MaterialEditor"))
	{
		return false;
	}
	TArray<TSharedPtr<FVFXForgeNavigatorTarget>> Targets;
	FVFXForgeMaterialNavigator::FindTargets(*Material, FString(), Targets);
	TestEqual(TEXT("Fixture includes three overlapping nodes"), Targets.Num(), 3);
	for (const TSharedPtr<FVFXForgeNavigatorTarget>& Target : Targets)
	{
		if (Target.IsValid())
		{
			AddCommand(new FVFXForgeVerifyMaterialFocusCommand(this, Material, Target));
		}
	}

	class FCleanupFixture final : public IAutomationLatentCommand
	{
	public:
		explicit FCleanupFixture(UMaterial* InMaterial) : Material(InMaterial) {}
		virtual bool Update() override
		{
			if (GEditor)
			{
				GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->CloseAllEditorsForAsset(Material.Get());
			}
			Material->GetOutermost()->SetDirtyFlag(false);
			Material->ClearFlags(RF_Standalone);
			return true;
		}
	private:
		TStrongObjectPtr<UMaterial> Material;
	};
	AddCommand(new FCleanupFixture(Material));
	return true;
}
