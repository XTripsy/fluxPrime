// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Details/FluxPrimeDataConfigCustomization.h"
#include "Editor.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "Framework/Configurations/FluxPrimeDebugConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseStateTransition.h"
#include "IDetailsView.h"
#include "IStructureDetailsView.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "ScopedTransaction.h"
#include "Settings/FluxPrimeEditorSettings.h"
#include "Settings/FluxPrimeWorkbenchUserSettings.h"
#include "Tests/FluxPrimeEditorTestUtils.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "Workbench/FluxPrimeStateGraphGeometry.h"
#include "Workbench/FluxPrimeStateGraphModel.h"
#include "Workbench/FluxPrimeStateGraphPanel.h"
#include "Workbench/FluxPrimeWorkbenchSession.h"

namespace
{
FVector2D MockMeasureBadge(const FString& Text)
{
	return FVector2D(static_cast<double>(Text.Len()) * 7.0, 12.0);
}

float MockMeasureWidth(const FString& Text)
{
	return static_cast<float>(Text.Len()) * 7.5f;
}

UPackage* MakeDirtyTestablePackage(const TCHAR* Prefix)
{
	const FString PackageName = FString::Printf(TEXT("/Temp/%s_%s"),
		Prefix, *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	UPackage* Pkg = CreatePackage(*PackageName);
	Pkg->SetDirtyFlag(false);
	return Pkg;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeStateGraphEdgeHitTest,
	"FluxPrime.Editor.StateGraph.EdgeHitTest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeStateGraphEdgeHitTest::RunTest(const FString& Parameters)
{
	const FGameplayTag TagA = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Idle"), false);
	const FGameplayTag TagB = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Walk"), false);
	const FGameplayTag TagC = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Dead"), false);

	TArray<FFluxPrimeGraphNodeRect> Nodes;
	Nodes.Add({ 0, TagA, FVector2D(0.0, 0.0), FVector2D(180.0, 58.0) });
	Nodes.Add({ 1, TagB, FVector2D(360.0, 0.0), FVector2D(180.0, 58.0) });
	Nodes.Add({ 2, TagC, FVector2D(180.0, 220.0), FVector2D(180.0, 58.0) });

	TArray<FFluxPrimeGraphEdgeInput> Inputs;
	// Bidirectional pair A <-> B
	Inputs.Add({ { 0, 0 }, 0, 1, TEXT("#0") });
	Inputs.Add({ { 1, 0 }, 1, 0, TEXT("#0") });
	// Parallel multi-edge A -> C (#1 and #2)
	Inputs.Add({ { 0, 1 }, 0, 2, TEXT("#1") });
	Inputs.Add({ { 0, 2 }, 0, 2, TEXT("#2") });
	// Two concentric self-loops on B
	Inputs.Add({ { 1, 1 }, 1, 1, TEXT("#1") });
	Inputs.Add({ { 1, 2 }, 1, 1, TEXT("#2") });

	const FVector2D Pan(80.0, 90.0);
	const float ZoomLevels[] = { 0.3f, 1.0f, 2.5f };

	for (const float Zoom : ZoomLevels)
	{
		const TArray<FFluxPrimeGraphEdgeGeometry> Edges = FFluxPrimeStateGraphGeometry::BuildEdgeGeometries(
			Nodes, Inputs, Pan, Zoom, &MockMeasureBadge);
		TestEqual(FString::Printf(TEXT("All 6 edges built at zoom %.2f"), Zoom), Edges.Num(), 6);
		if (Edges.Num() != 6) return false;

		// Verify bidirectional separation (A->B vs B->A have distinct midpoints).
		const FVector2D MidAB = FFluxPrimeStateGraphGeometry::EvaluateCubicBezier(
			Edges[0].P0, Edges[0].P1, Edges[0].P2, Edges[0].P3, 0.5f);
		const FVector2D MidBA = FFluxPrimeStateGraphGeometry::EvaluateCubicBezier(
			Edges[1].P0, Edges[1].P1, Edges[1].P2, Edges[1].P3, 0.5f);
		TestTrue(FString::Printf(TEXT("Bidirectional curves separate at zoom %.2f"), Zoom),
			FVector2D::Distance(MidAB, MidBA) > 4.0);

		// Verify parallel multi-edges separate cleanly.
		const FVector2D MidPar0 = FFluxPrimeStateGraphGeometry::EvaluateCubicBezier(
			Edges[2].P0, Edges[2].P1, Edges[2].P2, Edges[2].P3, 0.5f);
		const FVector2D MidPar1 = FFluxPrimeStateGraphGeometry::EvaluateCubicBezier(
			Edges[3].P0, Edges[3].P1, Edges[3].P2, Edges[3].P3, 0.5f);
		TestTrue(FString::Printf(TEXT("Parallel curves separate at zoom %.2f"), Zoom),
			FVector2D::Distance(MidPar0, MidPar1) > 4.0);

		// Verify concentric self-loops separate cleanly.
		const FVector2D MidSelf0 = FFluxPrimeStateGraphGeometry::EvaluateCubicBezier(
			Edges[4].P0, Edges[4].P1, Edges[4].P2, Edges[4].P3, 0.5f);
		const FVector2D MidSelf1 = FFluxPrimeStateGraphGeometry::EvaluateCubicBezier(
			Edges[5].P0, Edges[5].P1, Edges[5].P2, Edges[5].P3, 0.5f);
		TestTrue(FString::Printf(TEXT("Self-loops arch above node and separate at zoom %.2f"), Zoom),
			MidSelf1.Y < MidSelf0.Y);

		// Verify border clipping: non-self P0 and P3 lie on source/target local box borders.
		const FBox2D LocalBoxA = FFluxPrimeStateGraphGeometry::ComputeNodeLocalBounds(
			Nodes[0].Position, Nodes[0].Size, Pan, Zoom);
		const FBox2D LocalBoxB = FFluxPrimeStateGraphGeometry::ComputeNodeLocalBounds(
			Nodes[1].Position, Nodes[1].Size, Pan, Zoom);
		TestTrue(FString::Printf(TEXT("P0 lies on source border at zoom %.2f"), Zoom),
			LocalBoxA.ExpandBy(0.5).IsInside(Edges[0].P0) && !LocalBoxA.ExpandBy(-0.5).IsInside(Edges[0].P0));
		TestTrue(FString::Printf(TEXT("P3 lies on target border at zoom %.2f"), Zoom),
			LocalBoxB.ExpandBy(0.5).IsInside(Edges[0].P3) && !LocalBoxB.ExpandBy(-0.5).IsInside(Edges[0].P3));

		// Verify screen-space hit-testing (~9 px threshold) works consistently across all zoom levels.
		for (int32 Idx = 0; Idx < Edges.Num(); ++Idx)
		{
			const FFluxPrimeGraphEdgeGeometry& Edge = Edges[Idx];
			const FVector2D Mid = FFluxPrimeStateGraphGeometry::EvaluateCubicBezier(
				Edge.P0, Edge.P1, Edge.P2, Edge.P3, 0.5f);

			const FFluxPrimeGraphEdgeId DirectHit = FFluxPrimeStateGraphGeometry::HitTestEdges(Mid, Edges);
			TestTrue(FString::Printf(TEXT("Edge %d midpoint hits exact id at zoom %.2f"), Idx, Zoom),
				DirectHit == Edge.Id);

			// Arrowhead geometry: non-degenerate triangle, tip on P3, base points back along incoming tangent,
			// CurveEnd pulled back behind tip, and screen-space arrow length within [MinArrowLengthPx, MaxArrowLengthPx].
			TestTrue(FString::Printf(TEXT("Edge %d arrow tip equals P3 at zoom %.2f"), Idx, Zoom),
				Edge.ArrowTip.Equals(Edge.P3, 0.01));
			const FVector2D BaseCenter = (Edge.ArrowBaseLeft + Edge.ArrowBaseRight) * 0.5;
			const FVector2D ArrowAxis = Edge.ArrowTip - BaseCenter;
			const double ArrowLen = ArrowAxis.Size();
			TestTrue(FString::Printf(TEXT("Edge %d arrow length %.2f within readable bounds at zoom %.2f"), Idx, ArrowLen, Zoom),
				ArrowLen >= FFluxPrimeStateGraphGeometry::MinArrowLengthPx - 0.05 &&
				ArrowLen <= FFluxPrimeStateGraphGeometry::MaxArrowLengthPx + 0.05);
			const double TwiceArea = FMath::Abs(
				(Edge.ArrowBaseLeft.X - Edge.ArrowTip.X) * (Edge.ArrowBaseRight.Y - Edge.ArrowTip.Y) -
				(Edge.ArrowBaseLeft.Y - Edge.ArrowTip.Y) * (Edge.ArrowBaseRight.X - Edge.ArrowTip.X));
			TestTrue(FString::Printf(TEXT("Edge %d arrowhead triangle is non-degenerate at zoom %.2f"), Idx, Zoom),
				TwiceArea > 4.0);
			FVector2D EndTan = FFluxPrimeStateGraphGeometry::EvaluateCubicBezierTangent(
				Edge.P0, Edge.P1, Edge.P2, Edge.P3, 1.0f).GetSafeNormal();
			if (EndTan.IsNearlyZero()) EndTan = (Edge.P3 - Edge.P0).GetSafeNormal();
			TestTrue(FString::Printf(TEXT("Edge %d arrowhead points along incoming tangent at zoom %.2f"), Idx, Zoom),
				FVector2D::DotProduct(ArrowAxis.GetSafeNormal(), EndTan) > 0.99);
			TestTrue(FString::Printf(TEXT("Edge %d CurveEnd pulled back behind ArrowTip at zoom %.2f"), Idx, Zoom),
				FVector2D::DotProduct(Edge.ArrowTip - Edge.CurveEnd, EndTan) > 0.0);

			// Arrowhead centroid hit test.
			const FVector2D ArrowCentroid = (Edge.ArrowTip + Edge.ArrowBaseLeft + Edge.ArrowBaseRight) / 3.0;
			const FFluxPrimeGraphEdgeId ArrowHit = FFluxPrimeStateGraphGeometry::HitTestEdges(ArrowCentroid, Edges);
			TestTrue(FString::Printf(TEXT("Edge %d arrowhead hits an edge at zoom %.2f"), Idx, Zoom),
				ArrowHit.IsValid());

			// Badge pill hit test in Full LOD.
			if (Zoom >= FFluxPrimeStateGraphGeometry::FullZoomThreshold)
			{
				TestTrue(FString::Printf(TEXT("Edge %d has badge pill in Full LOD"), Idx), Edge.bHasBadge);
				const FFluxPrimeGraphEdgeId BadgeHit = FFluxPrimeStateGraphGeometry::HitTestEdges(
					Edge.BadgeRect.GetCenter(), Edges);
				TestTrue(FString::Printf(TEXT("Edge %d badge pill hits exact id"), Idx),
					BadgeHit == Edge.Id);
			}
			else
			{
				TestFalse(FString::Printf(TEXT("Edge %d hides badge pill below Full LOD (zoom %.2f)"), Idx, Zoom),
					Edge.bHasBadge);
			}
		}

		// Verify empty space far from all curves returns invalid edge id.
		const FFluxPrimeGraphEdgeId Miss = FFluxPrimeStateGraphGeometry::HitTestEdges(FVector2D(-500.0, -500.0), Edges);
		TestFalse(TEXT("Empty canvas click returns invalid edge id"), Miss.IsValid());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeStateGraphSelectionInvalidationTest,
	"FluxPrime.Editor.StateGraph.SelectionInvalidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeStateGraphSelectionInvalidationTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FScopedEditorTestDomain DomainScope;

	// 1. Pure SanitizeSelection bounds checks.
	{
		int32 SelState = 1;
		int32 SelFrag = 2;
		FFluxPrimeGraphEdgeId Hovered{ 1, 2 };

		// Transition count drops to 1 -> Fragment & Hovered clear while State stays valid.
		FFluxPrimeStateGraphGeometry::SanitizeSelection(2, [](int32) { return 1; }, SelState, SelFrag, Hovered);
		TestEqual(TEXT("Valid state index retained"), SelState, 1);
		TestEqual(TEXT("Out-of-range fragment cleared"), SelFrag, INDEX_NONE);
		TestFalse(TEXT("Out-of-range hovered edge cleared"), Hovered.IsValid());

		// State count drops to 1 -> State, Fragment, and Hovered all clear.
		SelFrag = 0;
		Hovered = FFluxPrimeGraphEdgeId{ 1, 0 };
		FFluxPrimeStateGraphGeometry::SanitizeSelection(1, [](int32) { return 1; }, SelState, SelFrag, Hovered);
		TestEqual(TEXT("Out-of-range state cleared"), SelState, INDEX_NONE);
		TestEqual(TEXT("Fragment cleared with state"), SelFrag, INDEX_NONE);
		TestFalse(TEXT("Out-of-range hovered state cleared"), Hovered.IsValid());
	}

	// 2. Live panel selection preservation on same-identity SetIdentity & invalidation on mutations.
	if (FSlateApplication::IsInitialized())
	{
		UPackage* Pkg = MakeDirtyTestablePackage(TEXT("StateGraphSelectionTest"));
		ON_SCOPE_EXIT
		{
			Pkg->SetDirtyFlag(false);
		};

		UFluxPrimeStateConfiguration* ConfigA = NewObject<UFluxPrimeStateConfiguration>(Pkg);
		UFluxPrimeStateConfiguration* ConfigB = NewObject<UFluxPrimeStateConfiguration>(Pkg);
		ON_SCOPE_EXIT
		{
			UFluxPrimeWorkbenchUserSettings* UserSettings = GetMutableDefault<UFluxPrimeWorkbenchUserSettings>();
			UserSettings->ClearStateNodePositions(ConfigA->GetPathName());
			UserSettings->ClearStateNodePositions(ConfigB->GetPathName());
		};

		FFluxPrimeStateGraphModel ModelA(ConfigA, FluxPrimeEditorTest::EditorTestDomainName);
		const FGameplayTag Idle = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Idle"), false);
		const FGameplayTag Walk = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Walk"), false);
		const FGameplayTag Dead = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Dead"), false);
		FString Error;
		ModelA.AddState(Idle, FFluxPrimeEditorTestStateA::StaticStruct(), Error);
		ModelA.AddState(Walk, FFluxPrimeEditorTestStateB::StaticStruct(), Error);
		ModelA.AddTransition(0, Idle, Walk, FFluxPrimeEditorTestTransitionA::StaticStruct(), Error);
		ModelA.AddTransition(0, Idle, Dead, FFluxPrimeEditorTestTransitionB::StaticStruct(), Error);

		TSharedRef<SFluxPrimeStateGraphPanel> Panel = SNew(SFluxPrimeStateGraphPanel);
		Panel->SetIdentity(ConfigA, FluxPrimeEditorTest::EditorTestDomainName);

		// Dangling ToStateTag (Dead is not authored) must produce a warning.
		const FString ValidationMsg = Panel->ValidateCurrentGraph();
		TestTrue(TEXT("Dangling ToStateTag triggers warning"),
			ValidationMsg.Contains(TEXT("Warning:")) && ValidationMsg.Contains(TEXT("targets a state tag not authored")));

		// Select edge (0, 1) and call SetIdentity with the exact same (ConfigA, Domain) -> must preserve!
		Panel->SelectEdge(FFluxPrimeGraphEdgeId{ 0, 1 });
		TestEqual(TEXT("Selected state set"), Panel->GetSelectedStateIndex(), 0);
		TestEqual(TEXT("Selected fragment set"), Panel->GetSelectedFragmentIndex(), 1);

		Panel->SetIdentity(ConfigA, FluxPrimeEditorTest::EditorTestDomainName);
		TestEqual(TEXT("Same-asset SetIdentity preserves SelectedState"), Panel->GetSelectedStateIndex(), 0);
		TestEqual(TEXT("Same-asset SetIdentity preserves SelectedFragment"), Panel->GetSelectedFragmentIndex(), 1);

		// Remove fragment 1 externally and re-sync -> SelectedFragment clears safely without crashing.
		ModelA.RemoveTransition(0, 1, Error);
		Panel->SetIdentity(ConfigA, FluxPrimeEditorTest::EditorTestDomainName);
		TestEqual(TEXT("Owning state preserved after fragment removal"), Panel->GetSelectedStateIndex(), 0);
		TestEqual(TEXT("Removed fragment cleared safely"), Panel->GetSelectedFragmentIndex(), INDEX_NONE);

		// Switch to a different asset -> clears selection.
		Panel->SetIdentity(ConfigB, FluxPrimeEditorTest::EditorTestDomainName);
		TestEqual(TEXT("Switching asset clears SelectedState"), Panel->GetSelectedStateIndex(), INDEX_NONE);
		TestEqual(TEXT("Switching asset clears SelectedFragment"), Panel->GetSelectedFragmentIndex(), INDEX_NONE);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeStateGraphInspectorCustomizationTest,
	"FluxPrime.Editor.StateGraph.InspectorCustomization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeStateGraphInspectorCustomizationTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;
	FluxPrimeEditorTest::ConfigureValidManager(Fixture);

	// Default editor setting for StateTagRootFilter.
	const UFluxPrimeEditorSettings* EditorSettings = GetDefault<UFluxPrimeEditorSettings>();
	TestNotNull(TEXT("Editor settings resolve"), EditorSettings);
	if (EditorSettings)
	{
		TestEqual(TEXT("StateTagRootFilter defaults to fluxPrime.States"),
			EditorSettings->StateTagRootFilter, FString(TEXT("fluxPrime.States")));
	}

	// Verify standalone editors remain uncustomized globally while session customization constructs cleanly.
	FPropertyEditorModule& PropertyModule =
		FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	const FCustomPropertyTypeLayoutMap EmptyMap;
	TestFalse(TEXT("FFluxPrimeDataConfig is not globally customized"),
		PropertyModule.IsCustomizedStruct(FFluxPrimeDataConfig::StaticStruct(), EmptyMap));

	TSharedRef<FFluxPrimeWorkbenchSession> Session = MakeShared<FFluxPrimeWorkbenchSession>();
	const FGameplayTag SpeedTag = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.Data.Crowds.EntityMaxSpeed"), false);
	if (SpeedTag.IsValid())
	{
		FFluxPrimeDataConfigEditor Entry;
		Entry.DataTag = SpeedTag;
		Entry.StructType = TBaseStructure<FVector>::Get();
		Entry.AvailableOnLocalClient = false;
		Fixture.DataStore->DataConfigEditors.Add(Entry);
	}
	Session->PopulateFromManagerConfig(Fixture.Manager);
	TestTrue(TEXT("Session resolves effective DataStore"),
		Session->ResolveEffectiveDataStore() == Fixture.DataStore);

	const TSharedRef<IPropertyTypeCustomization> Customization =
		FFluxPrimeDataConfigCustomization::MakeInstance(Session);
	TestTrue(TEXT("Session-scoped FFluxPrimeDataConfigCustomization constructs"), true);

	if (FSlateApplication::IsInitialized())
	{
		UPackage* Pkg = MakeDirtyTestablePackage(TEXT("StateGraphInspectorTest"));
		ON_SCOPE_EXIT
		{
			Pkg->SetDirtyFlag(false);
		};

		UFluxPrimeStateConfiguration* StateConfig = NewObject<UFluxPrimeStateConfiguration>(Pkg, NAME_None, RF_Transactional);
		ON_SCOPE_EXIT
		{
			UFluxPrimeWorkbenchUserSettings* UserSettings = GetMutableDefault<UFluxPrimeWorkbenchUserSettings>();
			UserSettings->ClearStateNodePositions(StateConfig->GetPathName());
		};

		FFluxPrimeStateGraphModel Model(StateConfig, FluxPrimeEditorTest::EditorTestDomainName);
		const FGameplayTag Idle = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Idle"), false);
		const FGameplayTag Walk = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Walk"), false);
		const FGameplayTag Dead = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Dead"), false);
		FString Error;
		Model.AddState(Idle, FFluxPrimeEditorTestStateA::StaticStruct(), Error);
		Model.AddState(Walk, FFluxPrimeEditorTestStateB::StaticStruct(), Error);
		Model.AddTransition(0, Idle, Walk, FFluxPrimeEditorTestTransitionA::StaticStruct(), Error);
		Pkg->SetDirtyFlag(false);

		TSharedRef<SFluxPrimeStateGraphPanel> Panel = SNew(SFluxPrimeStateGraphPanel)
			.Session(Session);
		Panel->SetIdentity(StateConfig, FluxPrimeEditorTest::EditorTestDomainName);

		TSharedPtr<IStructureDetailsView> Inspector = Panel->GetInspector();
		TestTrue(TEXT("Inspector is created"), Inspector.IsValid());
		if (!Inspector.IsValid()) return false;

		IDetailsView* DetailsView = Inspector->GetDetailsView();
		TestNotNull(TEXT("IStructureDetailsView exposes underlying IDetailsView"), DetailsView);
		if (DetailsView)
		{
			TestTrue(TEXT("PIE editing-enabled delegate is bound"),
				DetailsView->GetIsPropertyEditingEnabledDelegate().IsBound());
			TestTrue(TEXT("Editing is enabled outside PIE"),
				DetailsView->GetIsPropertyEditingEnabledDelegate().Execute());
		}

		// Observe OnObjectPropertyChanged broadcast when Inspector notifies a change.
		bool bBroadcastReceived = false;
		FDelegateHandle BroadcastHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddLambda(
			[StateConfig, &bBroadcastReceived](UObject* Obj, FPropertyChangedEvent&)
			{
				if (Obj == StateConfig) bBroadcastReceived = true;
			});
		ON_SCOPE_EXIT
		{
			FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(BroadcastHandle);
		};

		// 1. Test regular property edit via FNotifyHook (no pre-existing transaction) -> marks dirty & broadcasts.
		Panel->SelectStateAt(0);
		FNotifyHook* Hook = Panel->GetInspectorNotifyHook();
		TestNotNull(TEXT("Panel exposes FNotifyHook"), Hook);
		FProperty* IdentityStateProp = FindFProperty<FProperty>(
			FFluxPrimeStateDataEditor::StaticStruct(), GET_MEMBER_NAME_CHECKED(FFluxPrimeStateDataEditor, IdentityState));

		// Seed a saved node position for Idle so we also verify IdentityState rename migration!
		UFluxPrimeWorkbenchUserSettings* UserSettings = GetMutableDefault<UFluxPrimeWorkbenchUserSettings>();
		const FString OldKey = UFluxPrimeWorkbenchUserSettings::MakeNodePositionKey(StateConfig, Idle);
		const FString NewKey = UFluxPrimeWorkbenchUserSettings::MakeNodePositionKey(StateConfig, Dead);
		UserSettings->SetStateNodePosition(OldKey, FVector2D(420.0, 180.0));
		Panel->SetIdentity(StateConfig, FluxPrimeEditorTest::EditorTestDomainName);

		if (Hook && IdentityStateProp)
		{
			Hook->NotifyPreChange(IdentityStateProp);
			StateConfig->StateData[0].IdentityState = Dead;
			FPropertyChangedEvent ChangeEvent(IdentityStateProp, EPropertyChangeType::ValueSet);
			Hook->NotifyPostChange(ChangeEvent, IdentityStateProp);
		}

		TestTrue(TEXT("Regular Inspector edit marks StateConfig package dirty"), Pkg->IsDirty());
		TestTrue(TEXT("Regular Inspector edit broadcasts OnObjectPropertyChanged"), bBroadcastReceived);
		TestNull(TEXT("Old IdentityState position key removed after rename"), UserSettings->FindStateNodePosition(OldKey));
		const FVector2D* MigratedPos = UserSettings->FindStateNodePosition(NewKey);
		TestNotNull(TEXT("New IdentityState position key migrated after rename"), MigratedPos);
		if (MigratedPos)
		{
			TestTrue(TEXT("Migrated position coordinates preserved"), MigratedPos->Equals(FVector2D(420.0, 180.0)));
		}

		// Verify Undo/Redo transaction recorded by FNotifyHook actually restores & reapplies the property edit.
		if (GEditor && GEditor->Trans)
		{
			TestTrue(TEXT("Undo restores previous IdentityState"), GEditor->UndoTransaction(/*bCanRedo=*/true));
			TestTrue(TEXT("IdentityState reverted to Idle after Undo"), StateConfig->StateData[0].IdentityState == Idle);
			TestTrue(TEXT("Redo reapplies IdentityState"), GEditor->RedoTransaction());
			TestTrue(TEXT("IdentityState reapplied to Dead after Redo"), StateConfig->StateData[0].IdentityState == Dead);
		}

		// 2. Test focused transition edge inspection binds the ACTUAL inner TransitionFragment struct
		//    (NOT FInstancedStruct::StaticStruct() which has zero UPROPERTY children) with FFluxPrimeDataConfig fields.
		Pkg->SetDirtyFlag(false);
		bBroadcastReceived = false;
		Panel->SelectEdge(FFluxPrimeGraphEdgeId{ 0, 0 });
		TestEqual(TEXT("Edge selection active"), Panel->GetSelectedFragmentIndex(), 0);

		const UScriptStruct* InspectedEdgeStruct = Panel->GetInspectedScriptStruct();
		TestEqual(TEXT("Edge inspector binds inner transition struct, not FInstancedStruct"),
			InspectedEdgeStruct,
			static_cast<const UScriptStruct*>(FFluxPrimeEditorTestTransitionA::StaticStruct()));
		TestTrue(TEXT("Edge inspector is not bound to empty FInstancedStruct wrapper"),
			InspectedEdgeStruct != TBaseStructure<FInstancedStruct>::Get());

		if (InspectedEdgeStruct)
		{
			const FStructProperty* DataConfigProp = FindFProperty<FStructProperty>(
				InspectedEdgeStruct, GET_MEMBER_NAME_CHECKED(FFluxPrimeEditorTestTransitionA, TestTransitionDataConfig));
			TestNotNull(TEXT("Focused transition struct exposes FFluxPrimeDataConfig child property"), DataConfigProp);
			if (DataConfigProp)
			{
				TestEqual(TEXT("Child property type is FFluxPrimeDataConfig"),
					DataConfigProp->Struct.Get(), FFluxPrimeDataConfig::StaticStruct());
			}
		}

		// Edit a scalar field on the focused transition fragment -> verify Undo/Redo, dirty, and selection preservation.
		FFluxPrimeBaseStateTransition* MutableWrapper = const_cast<FFluxPrimeBaseStateTransition*>(Model.GetTransitionWrapper(0));
		FInstancedStruct* MutableFrag = MutableWrapper ? MutableWrapper->GetMutableTransitionFragment(0) : nullptr;
		FFluxPrimeEditorTestTransitionA* TransitionData = MutableFrag ? MutableFrag->GetMutablePtr<FFluxPrimeEditorTestTransitionA>() : nullptr;
		TestNotNull(TEXT("Mutable transition fragment resolves"), TransitionData);
		FProperty* ThresholdProp = FindFProperty<FProperty>(
			FFluxPrimeEditorTestTransitionA::StaticStruct(),
			GET_MEMBER_NAME_CHECKED(FFluxPrimeEditorTestTransitionA, TestThreshold));

		if (Hook && TransitionData && ThresholdProp)
		{
			const float OldThreshold = TransitionData->TestThreshold;
			Hook->NotifyPreChange(ThresholdProp);
			TransitionData->TestThreshold = 250.0f;
			FPropertyChangedEvent ThresholdEvent(ThresholdProp, EPropertyChangeType::ValueSet);
			Hook->NotifyPostChange(ThresholdEvent, ThresholdProp);

			TestTrue(TEXT("Focused edge edit marks StateConfig package dirty"), Pkg->IsDirty());
			TestTrue(TEXT("Focused edge edit broadcasts OnObjectPropertyChanged"), bBroadcastReceived);

			// Simulate SWorkbench::Tick 0.25s debounce calling SetIdentity with the same asset -> must keep SelectedEdge!
			Panel->SetIdentity(StateConfig, FluxPrimeEditorTest::EditorTestDomainName);
			TestEqual(TEXT("Same-asset SetIdentity preserves SelectedState after edge edit"), Panel->GetSelectedStateIndex(), 0);
			TestEqual(TEXT("Same-asset SetIdentity preserves SelectedFragment after edge edit"), Panel->GetSelectedFragmentIndex(), 0);
			TestEqual(TEXT("Inspector remains bound to inner transition struct"),
				Panel->GetInspectedScriptStruct(),
				static_cast<const UScriptStruct*>(FFluxPrimeEditorTestTransitionA::StaticStruct()));

			if (GEditor && GEditor->Trans)
			{
				TestTrue(TEXT("Undo restores focused edge property"), GEditor->UndoTransaction(/*bCanRedo=*/true));
				const FFluxPrimeTransitionFragment* AfterUndo = Model.GetTransition(0, 0);
				const FFluxPrimeEditorTestTransitionA* UndoData = AfterUndo
					? AfterUndo->TransitionFragment.GetPtr<FFluxPrimeEditorTestTransitionA>() : nullptr;
				TestTrue(TEXT("Transition threshold reverted on Undo"),
					UndoData && FMath::IsNearlyEqual(UndoData->TestThreshold, OldThreshold));

				TestTrue(TEXT("Redo reapplies focused edge property"), GEditor->RedoTransaction());
				const FFluxPrimeTransitionFragment* AfterRedo = Model.GetTransition(0, 0);
				const FFluxPrimeEditorTestTransitionA* RedoData = AfterRedo
					? AfterRedo->TransitionFragment.GetPtr<FFluxPrimeEditorTestTransitionA>() : nullptr;
				TestTrue(TEXT("Transition threshold reapplied on Redo"),
					RedoData && FMath::IsNearlyEqual(RedoData->TestThreshold, 250.0f));
			}
		}

		// 3. Test Bind-from-schema style edit (inside an active FScopedTransaction) on the selected edge.
		Pkg->SetDirtyFlag(false);
		bBroadcastReceived = false;
		if (Hook)
		{
			FScopedTransaction BindTx(FText::FromString(TEXT("Test Bind From Schema")));
			Hook->NotifyPreChange(static_cast<FProperty*>(nullptr));
			FPropertyChangedEvent BindEvent(nullptr, EPropertyChangeType::ValueSet);
			Hook->NotifyPostChange(BindEvent, static_cast<FProperty*>(nullptr));
		}

		TestTrue(TEXT("Bind-from-schema path marks StateConfig package dirty"), Pkg->IsDirty());
		TestTrue(TEXT("Bind-from-schema path broadcasts OnObjectPropertyChanged"), bBroadcastReceived);

		// 4. Test "Back to State" restores FFluxPrimeStateDataEditor binding, and empty transition fragment degrades cleanly.
		Panel->SelectStateAt(0);
		TestEqual(TEXT("Back to State binds FFluxPrimeStateDataEditor"),
			Panel->GetInspectedScriptStruct(),
			static_cast<const UScriptStruct*>(FFluxPrimeStateDataEditor::StaticStruct()));

		// Re-fetch after Undo/Redo because transaction serialization reallocates StateData.
		FFluxPrimeBaseStateTransition* PostRedoWrapper =
			const_cast<FFluxPrimeBaseStateTransition*>(Model.GetTransitionWrapper(0));
		FInstancedStruct* PostRedoFrag = PostRedoWrapper ? PostRedoWrapper->GetMutableTransitionFragment(0) : nullptr;
		if (PostRedoFrag)
		{
			PostRedoFrag->Reset();
			Panel->SelectEdge(FFluxPrimeGraphEdgeId{ 0, 0 });
			TestNull(TEXT("Empty transition fragment binds null structure safely"), Panel->GetInspectedScriptStruct());
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeWorkspaceConfigSlotsTest,
	"FluxPrime.Editor.Session.WorkspaceConfigSlots",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeWorkspaceConfigSlotsTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;
	FluxPrimeEditorTest::ConfigureValidManager(Fixture);

	UPackage* CleanPkg = MakeDirtyTestablePackage(TEXT("WorkspaceConfigSlotsTest"));
	ON_SCOPE_EXIT
	{
		CleanPkg->SetDirtyFlag(false);
	};

	UFluxPrimeDataStoreConfiguration* OverrideDataStore = NewObject<UFluxPrimeDataStoreConfiguration>(CleanPkg);
	UFluxPrimeSystemsConfiguration* OverrideSystems = NewObject<UFluxPrimeSystemsConfiguration>(CleanPkg);
	UFluxPrimeDebugConfiguration* DebugConfig = NewObject<UFluxPrimeDebugConfiguration>(CleanPkg);
	UFluxPrimeEntityCatalogConfiguration* Catalog = NewObject<UFluxPrimeEntityCatalogConfiguration>(CleanPkg);
	UFluxPrimeEditorTestIdentity* Identity = NewObject<UFluxPrimeEditorTestIdentity>(CleanPkg);
	FFluxPrimeArchetypeEntityCatalog CatalogEntry;
	CatalogEntry.EntityIdentity = Identity;
	CatalogEntry.TotalEntityOnPool = 4;
	Catalog->ArchetypeEntityCatalog.Add(CatalogEntry);
	CleanPkg->SetDirtyFlag(false);

	FFluxPrimeWorkbenchSession Session;
	int32 ChangeCount = 0;
	Session.OnSessionChanged.AddLambda([&ChangeCount] { ++ChangeCount; });

	// Verify AllowedClass mapping for all 5 slots.
	TestEqual(TEXT("Module allowed class"),
		FFluxPrimeWorkbenchSession::GetAllowedClassForConfigSlot(EFluxPrimeConfigSlot::Module),
		UFluxPrimeModuleConfiguration::StaticClass());
	TestEqual(TEXT("DataStore allowed class"),
		FFluxPrimeWorkbenchSession::GetAllowedClassForConfigSlot(EFluxPrimeConfigSlot::DataStore),
		UFluxPrimeDataStoreConfiguration::StaticClass());
	TestEqual(TEXT("Systems allowed class"),
		FFluxPrimeWorkbenchSession::GetAllowedClassForConfigSlot(EFluxPrimeConfigSlot::Systems),
		UFluxPrimeSystemsConfiguration::StaticClass());
	TestEqual(TEXT("Debug allowed class"),
		FFluxPrimeWorkbenchSession::GetAllowedClassForConfigSlot(EFluxPrimeConfigSlot::Debug),
		UFluxPrimeDebugConfiguration::StaticClass());
	TestEqual(TEXT("Catalog allowed class"),
		FFluxPrimeWorkbenchSession::GetAllowedClassForConfigSlot(EFluxPrimeConfigSlot::Catalog),
		UFluxPrimeEntityCatalogConfiguration::StaticClass());

	// Wrong-class assignment is rejected cleanly.
	TestFalse(TEXT("Wrong class rejected for Module slot"),
		Session.SetConfigSlotAsset(EFluxPrimeConfigSlot::Module, DebugConfig));
	TestEqual(TEXT("Rejected assignment does not broadcast"), ChangeCount, 0);

	// Setting Module inherits DataStore and Systems automatically.
	TestTrue(TEXT("Assigning Module succeeds"),
		Session.SetConfigSlotAsset(EFluxPrimeConfigSlot::Module, Fixture.Manager));
	TestEqual(TEXT("Effective DataStore inherited from Module"),
		Session.GetEffectiveConfigSlotAsset(EFluxPrimeConfigSlot::DataStore),
		static_cast<UObject*>(Fixture.DataStore));
	TestTrue(TEXT("DataStore marked inherited"), Session.IsConfigSlotInherited(EFluxPrimeConfigSlot::DataStore));
	TestNull(TEXT("DataStore has no explicit override"), Session.GetExplicitConfigSlotAsset(EFluxPrimeConfigSlot::DataStore));
	TestEqual(TEXT("Effective Systems inherited from Module"),
		Session.GetEffectiveConfigSlotAsset(EFluxPrimeConfigSlot::Systems),
		static_cast<UObject*>(Fixture.Systems));
	TestTrue(TEXT("Systems marked inherited"), Session.IsConfigSlotInherited(EFluxPrimeConfigSlot::Systems));

	// Explicit override wins over Module, and clearing falls back cleanly to Module.
	TestTrue(TEXT("Assigning DataStore override succeeds"),
		Session.SetConfigSlotAsset(EFluxPrimeConfigSlot::DataStore, OverrideDataStore));
	TestEqual(TEXT("Explicit DataStore override wins"),
		Session.GetEffectiveConfigSlotAsset(EFluxPrimeConfigSlot::DataStore),
		static_cast<UObject*>(OverrideDataStore));
	TestFalse(TEXT("Overridden DataStore is not inherited"), Session.IsConfigSlotInherited(EFluxPrimeConfigSlot::DataStore));
	TestTrue(TEXT("Clearing DataStore override succeeds"),
		Session.SetConfigSlotAsset(EFluxPrimeConfigSlot::DataStore, nullptr));
	TestEqual(TEXT("Clearing override falls back to Module DataStore"),
		Session.GetEffectiveConfigSlotAsset(EFluxPrimeConfigSlot::DataStore),
		static_cast<UObject*>(Fixture.DataStore));
	TestTrue(TEXT("Fallback DataStore marked inherited again"), Session.IsConfigSlotInherited(EFluxPrimeConfigSlot::DataStore));

	// Clearing Module drops inherited DataStore while preserving explicit Systems override.
	TestTrue(TEXT("Assigning Systems override succeeds"),
		Session.SetConfigSlotAsset(EFluxPrimeConfigSlot::Systems, OverrideSystems));
	TestTrue(TEXT("Clearing Module succeeds"),
		Session.SetConfigSlotAsset(EFluxPrimeConfigSlot::Module, nullptr));
	TestNull(TEXT("Inherited DataStore clears when Module clears"),
		Session.GetEffectiveConfigSlotAsset(EFluxPrimeConfigSlot::DataStore));
	TestEqual(TEXT("Explicit Systems override survives Module clear"),
		Session.GetEffectiveConfigSlotAsset(EFluxPrimeConfigSlot::Systems),
		static_cast<UObject*>(OverrideSystems));

	// Debug and Catalog slots assign/clear identically to drag-and-drop (Catalog imports identities).
	TestTrue(TEXT("Assigning Debug succeeds"), Session.SetConfigSlotAsset(EFluxPrimeConfigSlot::Debug, DebugConfig));
	TestEqual(TEXT("Debug slot effective"), Session.GetEffectiveConfigSlotAsset(EFluxPrimeConfigSlot::Debug), static_cast<UObject*>(DebugConfig));
	TestTrue(TEXT("Clearing Debug succeeds"), Session.SetConfigSlotAsset(EFluxPrimeConfigSlot::Debug, nullptr));
	TestNull(TEXT("Debug slot cleared"), Session.GetEffectiveConfigSlotAsset(EFluxPrimeConfigSlot::Debug));

	TestTrue(TEXT("Assigning Catalog succeeds"), Session.SetConfigSlotAsset(EFluxPrimeConfigSlot::Catalog, Catalog));
	TestEqual(TEXT("Catalog slot effective"), Session.GetEffectiveConfigSlotAsset(EFluxPrimeConfigSlot::Catalog), static_cast<UObject*>(Catalog));
	TestEqual(TEXT("Catalog picker assignment imports identities like drag-and-drop"), Session.WorkspaceIdentities.Num(), 1);
	TestTrue(TEXT("Clearing Catalog succeeds"), Session.SetConfigSlotAsset(EFluxPrimeConfigSlot::Catalog, nullptr));
	TestNull(TEXT("Catalog slot cleared"), Session.GetEffectiveConfigSlotAsset(EFluxPrimeConfigSlot::Catalog));

	TestFalse(TEXT("Slot assignments and clears never dirty asset packages"), CleanPkg->IsDirty());
	TestFalse(TEXT("Fixture package stays clean"), Fixture.Package->IsDirty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeStateGraphNodeSizingAndZoomLODTest,
	"FluxPrime.Editor.StateGraph.NodeSizingAndZoomLOD",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeStateGraphNodeSizingAndZoomLODTest::RunTest(const FString& Parameters)
{
	// 1. Node width clamping [140, 280].
	TestEqual(TEXT("Short text clamps to MinNodeWidth"),
		FFluxPrimeStateGraphGeometry::ComputeNodeWidth(20.0f, 30.0f),
		FFluxPrimeStateGraphGeometry::MinNodeWidth);
	TestEqual(TEXT("Very long text clamps to MaxNodeWidth"),
		FFluxPrimeStateGraphGeometry::ComputeNodeWidth(500.0f, 600.0f),
		FFluxPrimeStateGraphGeometry::MaxNodeWidth);
	TestEqual(TEXT("Mid-range text includes horizontal padding"),
		FFluxPrimeStateGraphGeometry::ComputeNodeWidth(180.0f, 150.0f),
		180.0f + FFluxPrimeStateGraphGeometry::NodeHorizontalPadding);

	// 2. Auto-Arrange spacing adapts to widest node + guaranteed gap.
	const TArray<FVector2D> Sizes = { FVector2D(150.0, 58.0), FVector2D(260.0, 58.0) };
	const FVector2D Spacing = FFluxPrimeStateGraphGeometry::ComputeAutoArrangeSpacing(Sizes);
	TestTrue(TEXT("Column spacing >= widest node + MinColumnGap"),
		Spacing.X >= 260.0 + FFluxPrimeStateGraphGeometry::MinColumnGap - KINDA_SMALL_NUMBER);
	TestTrue(TEXT("Row spacing >= NodeHeight + MinRowGap"),
		Spacing.Y >= FFluxPrimeStateGraphGeometry::NodeHeight + FFluxPrimeStateGraphGeometry::MinRowGap - KINDA_SMALL_NUMBER);

	// 3. Prefix stripping & singular/plural subtitle grammar (domain-agnostic via DomainName).
	const FName SampleDomain(TEXT("SampleDomain"));
	TestEqual(TEXT("Strips FluxPrime + active DomainName prefix"),
		FFluxPrimeStateGraphGeometry::FormatShortStructName(TEXT("FluxPrimeSampleDomainIdleState"), SampleDomain),
		FString(TEXT("IdleState")));
	TestEqual(TEXT("Strips FluxPrime prefix"),
		FFluxPrimeStateGraphGeometry::FormatShortStructName(TEXT("FluxPrimeStopMovementState"), SampleDomain),
		FString(TEXT("StopMovementState")));
	TestEqual(TEXT("Preserves custom prefix"),
		FFluxPrimeStateGraphGeometry::FormatShortStructName(TEXT("CustomGuardState"), SampleDomain),
		FString(TEXT("CustomGuardState")));
	TestEqual(TEXT("Empty struct name formats as no logic"),
		FFluxPrimeStateGraphGeometry::FormatShortStructName(FString(), SampleDomain),
		FString(TEXT("no logic")));

	TestEqual(TEXT("Zero arrows uses plural"),
		FFluxPrimeStateGraphGeometry::FormatNodeSubtitle(TEXT("FluxPrimeSampleDomainDeadState"), 0, SampleDomain),
		FString(TEXT("DeadState | 0 arrows")));
	TestEqual(TEXT("One arrow uses singular"),
		FFluxPrimeStateGraphGeometry::FormatNodeSubtitle(TEXT("FluxPrimeSampleDomainIdleState"), 1, SampleDomain),
		FString(TEXT("IdleState | 1 arrow")));
	TestEqual(TEXT("Multiple arrows uses plural"),
		FFluxPrimeStateGraphGeometry::FormatNodeSubtitle(TEXT("FluxPrimeSampleDomainWalkState"), 3, SampleDomain),
		FString(TEXT("WalkState | 3 arrows")));

	// 4. Ellipsis truncation fits strictly within MaxWidth.
	const FString LongText = TEXT("VeryLongCustomDomainStateBehaviorName | 12 arrows");
	const float MaxW = 140.0f;
	const FString Truncated = FFluxPrimeStateGraphGeometry::TruncateWithEllipsis(LongText, MaxW, &MockMeasureWidth);
	TestTrue(TEXT("Truncated text ends with ellipsis"), Truncated.EndsWith(TEXT("...")));
	TestTrue(TEXT("Truncated text fits within MaxWidth"), MockMeasureWidth(Truncated) <= MaxW);

	const FString ShortText = TEXT("Idle");
	TestEqual(TEXT("Short text is not truncated"),
		FFluxPrimeStateGraphGeometry::TruncateWithEllipsis(ShortText, MaxW, &MockMeasureWidth),
		ShortText);

	// 5. Semantic zoom LOD thresholds (<0.45 Overview, 0.45..0.65 Compact, >=0.65 Full).
	TestEqual(TEXT("Zoom 0.30 is Overview"),
		FFluxPrimeStateGraphGeometry::ResolveZoomLOD(0.30f), EFluxPrimeGraphZoomLOD::Overview);
	TestEqual(TEXT("Zoom 0.44 is Overview"),
		FFluxPrimeStateGraphGeometry::ResolveZoomLOD(0.44f), EFluxPrimeGraphZoomLOD::Overview);
	TestEqual(TEXT("Zoom 0.45 is Compact"),
		FFluxPrimeStateGraphGeometry::ResolveZoomLOD(0.45f), EFluxPrimeGraphZoomLOD::Compact);
	TestEqual(TEXT("Zoom 0.64 is Compact"),
		FFluxPrimeStateGraphGeometry::ResolveZoomLOD(0.64f), EFluxPrimeGraphZoomLOD::Compact);
	TestEqual(TEXT("Zoom 0.65 is Full"),
		FFluxPrimeStateGraphGeometry::ResolveZoomLOD(0.65f), EFluxPrimeGraphZoomLOD::Full);
	TestEqual(TEXT("Zoom 1.00 is Full"),
		FFluxPrimeStateGraphGeometry::ResolveZoomLOD(1.00f), EFluxPrimeGraphZoomLOD::Full);

	// 6. Local node clip bounds match GraphPos * Zoom + Pan and GraphSize * Zoom across zoom levels.
	const FVector2D GraphPos(100.0, 50.0);
	const FVector2D GraphSize(220.0, 58.0);
	const FVector2D Pan(40.0, 30.0);
	const float ClipZooms[] = { 0.3f, 0.5f, 1.0f, 2.5f };
	for (const float Z : ClipZooms)
	{
		const FBox2D Bounds = FFluxPrimeStateGraphGeometry::ComputeNodeLocalBounds(GraphPos, GraphSize, Pan, Z);
		const FVector2D ExpectedMin = GraphPos * Z + Pan;
		const FVector2D ExpectedSize = GraphSize * Z;
		TestTrue(FString::Printf(TEXT("Clip Min matches at zoom %.2f"), Z), Bounds.Min.Equals(ExpectedMin, 0.01));
		TestTrue(FString::Printf(TEXT("Clip Size matches at zoom %.2f"), Z), Bounds.GetSize().Equals(ExpectedSize, 0.01));
	}

	return true;
}

#endif
