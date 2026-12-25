#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Workbench/FluxPrimeOrderingService.h"
#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"
#include "Editor.h"
#include "Framework/Data/FluxPrimeIdentityData.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Generics/Systems/FluxPrimeMovementSystem.h"
#include "Generics/Systems/FluxPrimeRenderSystem.h"
#include "Generics/Systems/FluxPrimeVisualInterpolationSystem.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationSystem.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationNotifySystem.h"
#include "Generics/Systems/Ability/FluxPrimeAbilitySystem.h"
#include "Generics/Systems/FluxPrimeCompactSystem.h"
#include "Framework/Systems/FluxPrimeSnapshotSystem.h"
#include "Tests/FluxPrimeEditorTestUtils.h"
#include "UObject/UnrealType.h"

namespace
{
	struct FOrderingFixture
	{
		FluxPrimeEditorTest::FFluxPrimeEditorFixture Base;
		UFluxPrimeEntityCatalogConfiguration* Catalog = nullptr;
		FFluxPrimeResolvedProfile Context;

		FOrderingFixture()
		{
			Catalog = NewObject<UFluxPrimeEntityCatalogConfiguration>(Base.Package);
			FluxPrimeEditorTest::ConfigureValidManager(Base);
			Context = FFluxPrimeConfigurationResolver::ResolveObjects(Base.Manager, Catalog);
		}

		template <typename T>
		T* AddSystem(bool bServer, bool bClient)
		{
			FInstancedStruct Fragment = FInstancedStruct::Make<T>();
			T* System = Fragment.GetMutablePtr<T>();
			System->AvailableOnLocalServer = bServer;
			System->AvailableOnLocalClient = bClient;
			Base.Systems->SystemFragments.Add(MoveTemp(Fragment));
			return System;
		}
	};

	/** Sets the protected transition array through reflection, matching the runtime layout. */
	void SetTransitions(FFluxPrimeBaseStateTransition& Transition, const TArray<FInstancedStruct>& Fragments)
	{
		FArrayProperty* Property = FindFProperty<FArrayProperty>(
			FFluxPrimeBaseStateTransition::StaticStruct(), TEXT("TransitionFragments"));
		check(Property);
		FScriptArrayHelper Helper(Property, &Transition);
		Helper.EmptyValues();
		for (const FInstancedStruct& Fragment : Fragments)
		{
			const int32 Index = Helper.AddValue();
			FFluxPrimeTransitionFragment* Entry = reinterpret_cast<FFluxPrimeTransitionFragment*>(Helper.GetRawPtr(Index));
			Entry->FromStateTag = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Walk"));
			Entry->ToStateTag = FGameplayTag::RequestGameplayTag(Index == 0
				? TEXT("fluxPrime.States.Dead") : TEXT("fluxPrime.States.Walk"));
			Entry->TransitionFragment = Fragment;
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeOrderPreviewReadOnlyTest, "FluxPrime.Editor.Ordering.PreviewLeavesPackagesUnchanged",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeOrderPreviewReadOnlyTest::RunTest(const FString& Parameters)
{
	FOrderingFixture Fixture;
	Fixture.AddSystem<FFluxPrimeRenderSystem>(true, true);
	Fixture.AddSystem<FFluxPrimeMovementSystem>(true, true);
	Fixture.AddSystem<FFluxPrimeVisualInterpolationSystem>(true, true);
	TestFalse(TEXT("Fixture starts clean"), Fixture.Base.Package->IsDirty());

	const FFluxPrimeOrderPreview Preview = FFluxPrimeOrderingService::PreviewSystemOrder(Fixture.Context);
	TestTrue(TEXT("Preview succeeds"), Preview.bSucceeded);
	TestFalse(TEXT("Preview leaves the systems package clean"), Fixture.Base.Package->IsDirty());
	TestEqual(TEXT("Preview keeps every fragment"), Preview.Order.Num(), 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeOrderSortTest, "FluxPrime.Editor.Ordering.PreviewSortsConstraints",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeOrderSortTest::RunTest(const FString& Parameters)
{
	FOrderingFixture Fixture;
	Fixture.AddSystem<FFluxPrimeRenderSystem>(true, true);          // 0
	Fixture.AddSystem<FFluxPrimeMovementSystem>(true, true);        // 1
	Fixture.AddSystem<FFluxPrimeVisualInterpolationSystem>(true, true); // 2

	const FFluxPrimeOrderPreview Preview = FFluxPrimeOrderingService::PreviewSystemOrder(Fixture.Context);
	TestTrue(TEXT("Preview succeeds"), Preview.bSucceeded);
	TestEqual(TEXT("Prerequisite runs first"), Preview.Order[0], 1);
	TestEqual(TEXT("Interpolation runs next"), Preview.Order[1], 2);
	TestEqual(TEXT("Render runs last"), Preview.Order[2], 0);
	TestFalse(TEXT("Preview reports no server errors"), Preview.Server.HasErrors());
	TestFalse(TEXT("Preview reports no client errors"), Preview.Client.HasErrors());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeOrderUnrecognizedTest, "FluxPrime.Editor.Ordering.RejectUnrecognizedFragment",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeOrderUnrecognizedTest::RunTest(const FString& Parameters)
{
	FOrderingFixture Fixture;
	Fixture.AddSystem<FFluxPrimeMovementSystem>(true, true);
	Fixture.AddSystem<FFluxPrimeVisualInterpolationSystem>(true, true);
	Fixture.Base.Systems->SystemFragments.Add(FInstancedStruct::Make<FFluxPrimeTransitionFragment>());

	const FFluxPrimeOrderPreview Preview = FFluxPrimeOrderingService::PreviewSystemOrder(Fixture.Context);
	TestFalse(TEXT("Unrecognized fragment blocks the preview"), Preview.bSucceeded);
	TestFalse(TEXT("Rejection explains the fragment"), Preview.Error.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeOrderStaleTest, "FluxPrime.Editor.Ordering.RejectStalePreview",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeOrderStaleTest::RunTest(const FString& Parameters)
{
	FOrderingFixture Fixture;
	Fixture.AddSystem<FFluxPrimeRenderSystem>(true, true);
	Fixture.AddSystem<FFluxPrimeMovementSystem>(true, true);
	Fixture.AddSystem<FFluxPrimeVisualInterpolationSystem>(true, true);

	const FFluxPrimeOrderPreview Preview = FFluxPrimeOrderingService::PreviewSystemOrder(Fixture.Context);
	TestTrue(TEXT("Preview succeeds"), Preview.bSucceeded);
	Fixture.Base.Systems->SystemFragments[0].GetMutable<FFluxPrimeRenderSystem>().AvailableOnLocalServer = false;
	TestTrue(TEXT("Property edit keeps the same proposed order"),
		FFluxPrimeOrderingService::PreviewSystemOrder(Fixture.Context).Order == Preview.Order);

	FString Error;
	TestFalse(TEXT("Stale preview is rejected"), FFluxPrimeOrderingService::ApplySystemOrder(Fixture.Context, Preview, Error));
	TestFalse(TEXT("Rejection explains the stale preview"), Error.IsEmpty());
	TestEqual(TEXT("Rejected apply leaves the array untouched"), Fixture.Base.Systems->SystemFragments.Num(), 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeOrderInvalidTest, "FluxPrime.Editor.Ordering.RejectInvalidProposedOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeOrderInvalidTest::RunTest(const FString& Parameters)
{
	FOrderingFixture Fixture;
	Fixture.AddSystem<FFluxPrimeRenderSystem>(true, true);
	Fixture.AddSystem<FFluxPrimeMovementSystem>(true, true);
	Fixture.AddSystem<FFluxPrimeVisualInterpolationSystem>(true, true);

	FFluxPrimeOrderPreview Manual = FFluxPrimeOrderingService::PreviewSystemOrder(Fixture.Context);
	TestTrue(TEXT("Preview succeeds"), Manual.bSucceeded);
	Manual.Order = {2, 1, 0}; // render first, prerequisite last: violates both rules.

	FString Error;
	TestFalse(TEXT("Rules failing on either role reject the apply"),
		FFluxPrimeOrderingService::ApplySystemOrder(Fixture.Context, Manual, Error));
	TestEqual(TEXT("Rejected apply leaves the array untouched"),
		Fixture.Base.Systems->SystemFragments[0].GetPtr<FFluxPrimeRenderSystem>() != nullptr, true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeOrderApplyTest, "FluxPrime.Editor.Ordering.ApplyIsTransactional",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeOrderApplyTest::RunTest(const FString& Parameters)
{
	FOrderingFixture Fixture;
	Fixture.AddSystem<FFluxPrimeRenderSystem>(true, true);
	Fixture.AddSystem<FFluxPrimeMovementSystem>(true, true);
	Fixture.AddSystem<FFluxPrimeVisualInterpolationSystem>(true, true);

	const FFluxPrimeOrderPreview Preview = FFluxPrimeOrderingService::PreviewSystemOrder(Fixture.Context);
	FString Error;
	TestTrue(TEXT("Apply succeeds"), FFluxPrimeOrderingService::ApplySystemOrder(Fixture.Context, Preview, Error));
	TestTrue(TEXT("Movement now runs first"),
		Fixture.Base.Systems->SystemFragments[0].GetPtr<FFluxPrimeMovementSystem>() != nullptr);
	TestTrue(TEXT("Render now runs last"),
		Fixture.Base.Systems->SystemFragments[2].GetPtr<FFluxPrimeRenderSystem>() != nullptr);

	TestTrue(TEXT("Apply is undoable"), GEditor && GEditor->UndoTransaction());
	TestTrue(TEXT("Undo restores render first"),
		Fixture.Base.Systems->SystemFragments[0].GetPtr<FFluxPrimeRenderSystem>() != nullptr);

	FString ReapplyError;
	TestTrue(TEXT("Undo-equivalent values accept the original preview"), FFluxPrimeOrderingService::ApplySystemOrder(Fixture.Context, Preview, ReapplyError));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCatalogReorderTest, "FluxPrime.Editor.Ordering.CatalogReorderIsTransactional",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeCatalogReorderTest::RunTest(const FString& Parameters)
{
	FOrderingFixture Fixture;
	for (const TCHAR* Name : {TEXT("A"), TEXT("B"), TEXT("C")})
	{
		UFluxPrimeEditorTestIdentity* Identity = NewObject<UFluxPrimeEditorTestIdentity>(Fixture.Base.Package);
		Identity->Identity = FName(Name);
		FFluxPrimeArchetypeEntityCatalog Entry;
		Entry.EntityIdentity = Identity;
		Entry.TotalEntityOnPool = 1;
		Fixture.Catalog->ArchetypeEntityCatalog.Add(Entry);
	}

	const FFluxPrimeOrderPreview Preview = FFluxPrimeOrderingService::PreviewCatalogReorder(Fixture.Context, 0, 2);
	TestTrue(TEXT("Reorder preview succeeds"), Preview.bSucceeded);
	TestEqual(TEXT("A moves to the last ordinal"), Preview.Order[2], 0);
	TestFalse(TEXT("Preview leaves the catalog clean"), Fixture.Base.Package->IsDirty());

	FString Error;
	TestTrue(TEXT("Apply succeeds"), FFluxPrimeOrderingService::ApplyCatalogReorder(Fixture.Context, Preview, Error));
	TestEqual(TEXT("B is now first"),
		Fixture.Catalog->ArchetypeEntityCatalog[0].EntityIdentity->Identity.ToString(), FString(TEXT("B")));
	TestEqual(TEXT("A is now last"),
		Fixture.Catalog->ArchetypeEntityCatalog[2].EntityIdentity->Identity.ToString(), FString(TEXT("A")));

	TestTrue(TEXT("Catalog reorder is undoable"), GEditor && GEditor->UndoTransaction());
	TestEqual(TEXT("Undo restores the first entry"),
		Fixture.Catalog->ArchetypeEntityCatalog[0].EntityIdentity->Identity.ToString(), FString(TEXT("A")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCatalogStaleTest, "FluxPrime.Editor.Ordering.RejectStaleCatalogPreview",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeCatalogStaleTest::RunTest(const FString& Parameters)
{
	FOrderingFixture Fixture;
	for (const TCHAR* Name : {TEXT("A"), TEXT("B"), TEXT("C")})
	{
		UFluxPrimeEditorTestIdentity* Identity = NewObject<UFluxPrimeEditorTestIdentity>(Fixture.Base.Package);
		Identity->Identity = FName(Name);
		FFluxPrimeArchetypeEntityCatalog Entry;
		Entry.EntityIdentity = Identity;
		Entry.TotalEntityOnPool = 1;
		Fixture.Catalog->ArchetypeEntityCatalog.Add(Entry);
	}

	const FFluxPrimeOrderPreview Preview = FFluxPrimeOrderingService::PreviewCatalogReorder(Fixture.Context, 0, 2);
	TestTrue(TEXT("Preview succeeds"), Preview.bSucceeded);
	Fixture.Catalog->ArchetypeEntityCatalog[1].TotalEntityOnPool = 7;

	FString Error;
	TestFalse(TEXT("Stale catalog preview is rejected"),
		FFluxPrimeOrderingService::ApplyCatalogReorder(Fixture.Context, Preview, Error));
	TestEqual(TEXT("Rejected apply leaves ordinals untouched"),
		Fixture.Catalog->ArchetypeEntityCatalog[0].EntityIdentity->Identity.ToString(), FString(TEXT("A")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeTransitionMoveTest, "FluxPrime.Editor.Ordering.MoveTransition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeTransitionMoveTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FScopedEditorTestDomain DomainScope;
	UFluxPrimeStateConfiguration* State = NewObject<UFluxPrimeStateConfiguration>(GetTransientPackage());
	FFluxPrimeStateDataEditor Entry;
	Entry.IdentityState = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Walk"));
	Entry.Transition = FInstancedStruct::Make<FFluxPrimeEditorTestTransitionWrapper>();
	State->StateData.Add(Entry);

	FFluxPrimeBaseStateTransition& Transition = State->StateData[0].Transition.GetMutable<FFluxPrimeBaseStateTransition>();
	TArray<FInstancedStruct> Fragments;
	Fragments.Add(FInstancedStruct::Make<FFluxPrimeEditorTestTransitionA>());
	Fragments.Add(FInstancedStruct::Make<FFluxPrimeEditorTestTransitionA>());
	SetTransitions(Transition, Fragments);
	TestEqual(TEXT("Fixture has two transitions"), Transition.GetTransitionFragments().Num(), 2);

	FString Error;
	TestTrue(TEXT("Move down succeeds"), FFluxPrimeOrderingService::MoveTransition(State, 0, 0, 1, Error));
	TestEqual(TEXT("Distinct second entry moves first"), Transition.GetTransitionFragments()[0].ToStateTag,
		FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Walk")));
	TestEqual(TEXT("Distinct first entry moves second"), Transition.GetTransitionFragments()[1].ToStateTag,
		FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Dead")));
	TestFalse(TEXT("Out-of-range move is rejected"), FFluxPrimeOrderingService::MoveTransition(State, 0, 0, -1, Error));
	TestTrue(TEXT("Transition move is undoable"), GEditor && GEditor->UndoTransaction());
	const auto& Restored = State->StateData[0].Transition.Get<FFluxPrimeBaseStateTransition>().GetTransitionFragments();
	TestEqual(TEXT("Undo restores first transition"), Restored[0].ToStateTag,
		FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Dead")));
	TestEqual(TEXT("Undo restores second transition"), Restored[1].ToStateTag,
		FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Walk")));

	FFluxPrimeBaseStateTransition& BlockedTransition = State->StateData[0].Transition.GetMutable<FFluxPrimeBaseStateTransition>();
	TArray<FInstancedStruct> BlockedFragments;
	BlockedFragments.Add(FInstancedStruct::Make<FFluxPrimeEditorTestTransitionA>());
	BlockedFragments.Add(FInstancedStruct::Make<FFluxPrimeEditorTestBlockedTransition>());
	SetTransitions(BlockedTransition, BlockedFragments);
	TestFalse(TEXT("Blocked transition is rejected"),
		FFluxPrimeOrderingService::MoveTransition(State, 0, 0, 1, Error));
	TestFalse(TEXT("Blocked rejection explains the reason"), Error.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeOrderSourceTest, "FluxPrime.Editor.Ordering.RejectDifferentSourceAsset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeOrderSourceTest::RunTest(const FString& Parameters)
{
	FOrderingFixture Fixture;
	Fixture.AddSystem<FFluxPrimeMovementSystem>(true, true);
	const auto SystemPreview = FFluxPrimeOrderingService::PreviewSystemOrder(Fixture.Context);
	FFluxPrimeResolvedProfile Other = Fixture.Context;
	Other.SystemsConfiguration = DuplicateObject<UFluxPrimeSystemsConfiguration>(Fixture.Base.Systems, Fixture.Base.Package);
	FString Error;
	TestFalse(TEXT("Equivalent systems on a different asset cannot consume preview"),
		FFluxPrimeOrderingService::ApplySystemOrder(Other, SystemPreview, Error));
	Fixture.Catalog->ArchetypeEntityCatalog.SetNum(2);
	const auto CatalogPreview = FFluxPrimeOrderingService::PreviewCatalogReorder(Fixture.Context, 0, 1);
	TestTrue(TEXT("Preexisting catalog errors do not block reorder"), CatalogPreview.bSucceeded);
	Other.EntityCatalog = DuplicateObject<UFluxPrimeEntityCatalogConfiguration>(Fixture.Catalog, Fixture.Base.Package);
	TestFalse(TEXT("Equivalent catalog on a different asset cannot consume preview"),
		FFluxPrimeOrderingService::ApplyCatalogReorder(Other, CatalogPreview, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCatalogOrdinalErrorsTest, "FluxPrime.Editor.Ordering.ExistingErrorsFollowEntries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeCatalogOrdinalErrorsTest::RunTest(const FString& Parameters)
{
	FOrderingFixture Fixture;
	Fixture.Catalog->ArchetypeEntityCatalog.SetNum(2);
	Fixture.Catalog->ArchetypeEntityCatalog[0].TotalEntityOnPool = 0;
	Fixture.Catalog->ArchetypeEntityCatalog[1].TotalEntityOnPool = 1;
	const auto Preview = FFluxPrimeOrderingService::PreviewCatalogReorder(Fixture.Context, 0, 1);
	TestTrue(TEXT("Existing pool error follows entry rather than becoming a new error at another ordinal"), Preview.bSucceeded);
	FString Error;
	TestTrue(TEXT("Unrelated preexisting errors permit apply"),
		FFluxPrimeOrderingService::ApplyCatalogReorder(Fixture.Context, Preview, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCatalogRevalidateTest, "FluxPrime.Editor.Ordering.CatalogApplyRevalidatesDependencies",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeCatalogRevalidateTest::RunTest(const FString& Parameters)
{
	FOrderingFixture Fixture;
	for (const TCHAR* Name : {TEXT("A"), TEXT("B"), TEXT("B")})
	{
		auto* Identity = NewObject<UFluxPrimeEditorTestIdentity>(Fixture.Base.Package);
		Identity->Identity = FName(Name);
		FFluxPrimeArchetypeEntityCatalog Entry{};
		Entry.EntityIdentity = Identity;
		Entry.TotalEntityOnPool = 1;
		Fixture.Catalog->ArchetypeEntityCatalog.Add(Entry);
	}
	const auto Preview = FFluxPrimeOrderingService::PreviewCatalogReorder(Fixture.Context, 0, 2);
	TestTrue(TEXT("Existing duplicate and missing dependencies permit preview"), Preview.bSucceeded);
	Fixture.Catalog->ArchetypeEntityCatalog[0].EntityIdentity->Identity = TEXT("B");
	FString Error;
	TestFalse(TEXT("Apply revalidates referenced identities and rejects a newly affected duplicate"),
		FFluxPrimeOrderingService::ApplyCatalogReorder(Fixture.Context, Preview, Error));
	TestFalse(TEXT("Revalidation rejection leaves package clean"), Fixture.Base.Package->IsDirty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeOrderReadOnlyTargetTest,
	"FluxPrime.Editor.Ordering.RejectNonProjectTarget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeOrderReadOnlyTargetTest::RunTest(const FString& Parameters)
{
	FOrderingFixture Fixture;
	Fixture.AddSystem<FFluxPrimeRenderSystem>(true, true);
	Fixture.AddSystem<FFluxPrimeMovementSystem>(true, true);
	Fixture.AddSystem<FFluxPrimeVisualInterpolationSystem>(true, true);

	UPackage* EnginePackage = NewObject<UPackage>(nullptr, TEXT("/Engine/FluxPrimeOrderingFixture"), RF_Transient);
	UFluxPrimeSystemsConfiguration* EngineSystems = NewObject<UFluxPrimeSystemsConfiguration>(EnginePackage);
	EngineSystems->SystemFragments = Fixture.Base.Systems->SystemFragments;
	FFluxPrimeResolvedProfile Context = Fixture.Context;
	Context.SystemsConfiguration = EngineSystems;

	const FFluxPrimeOrderPreview Preview = FFluxPrimeOrderingService::PreviewSystemOrder(Context);
	TestTrue(TEXT("Preview is still read-only"), Preview.bSucceeded);
	FString Error;
	TestFalse(TEXT("Non-project systems asset is rejected"), FFluxPrimeOrderingService::ApplySystemOrder(Context, Preview, Error));
	TestFalse(TEXT("Rejection explains the target"), Error.IsEmpty());
	TestTrue(TEXT("Rejected apply leaves the engine asset untouched"),
		EngineSystems->SystemFragments[0].GetPtr<FFluxPrimeRenderSystem>() != nullptr);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeOrderAnimationBeforeSnapshotTest,
	"FluxPrime.Editor.Ordering.AnimationBeforeSnapshotAndRank5",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeOrderAnimationBeforeSnapshotTest::RunTest(const FString& Parameters)
{
	FOrderingFixture Fixture;
	// Deliberately reverse the full pipeline order, including rank-5 Prerequisite (Movement).
	Fixture.AddSystem<FFluxPrimeRenderSystem>(false, true);              // 0: Render (13)
	Fixture.AddSystem<FFluxPrimeVisualInterpolationSystem>(false, true); // 1: Interpolation (12)
	Fixture.AddSystem<FFluxPrimeSnapshotSystem>(true, true);             // 2: Snapshot (10)
	Fixture.AddSystem<FFluxPrimeCompactSystem>(true, false);             // 3: Compact (9)
	Fixture.AddSystem<FFluxPrimeAbilitySystem>(true, false);             // 4: Ability (8)
	Fixture.AddSystem<FFluxPrimeAnimationNotifySystem>(true, true);      // 5: Notify (7)
	Fixture.AddSystem<FFluxPrimeAnimationSystem>(true, true);            // 6: Animation (6)
	Fixture.AddSystem<FFluxPrimeMovementSystem>(true, false);            // 7: Prerequisite (rank 5)

	TestFalse(TEXT("Package starts clean"), Fixture.Base.Package->IsDirty());

	const FFluxPrimeOrderPreview Preview = FFluxPrimeOrderingService::PreviewSystemOrder(Fixture.Context);
	if (!TestTrue(TEXT("Full pipeline preview succeeds with valid rank 5"), Preview.bSucceeded))
	{
		return false;
	}
	TestFalse(TEXT("Preview leaves systems package clean"), Fixture.Base.Package->IsDirty());

	const TArray<int32> ExpectedOrder = { 7, 6, 5, 4, 3, 2, 1, 0 };
	TestEqual(TEXT("Canonical order sorts Prerequisite(5) < Animation(6) < Notify(7) < Ability(8) < Compact(9) < Snapshot(10) < Interpolation(12) < Render(13)"),
		Preview.Order, ExpectedOrder);
	TestFalse(TEXT("Server role introduces no new validation errors"), Preview.Server.HasErrors());
	TestFalse(TEXT("Client role introduces no new validation errors"), Preview.Client.HasErrors());

	FString Error;
	TestTrue(TEXT("Apply succeeds on valid preview"), FFluxPrimeOrderingService::ApplySystemOrder(Fixture.Context, Preview, Error));
	TestNotNull(TEXT("Index 0 after apply is Movement (rank 5)"), Fixture.Base.Systems->SystemFragments[0].GetPtr<FFluxPrimeMovementSystem>());
	TestNotNull(TEXT("Index 1 after apply is Animation (rank 6)"), Fixture.Base.Systems->SystemFragments[1].GetPtr<FFluxPrimeAnimationSystem>());
	TestNotNull(TEXT("Index 5 after apply is Snapshot (rank 10)"), Fixture.Base.Systems->SystemFragments[5].GetPtr<FFluxPrimeSnapshotSystem>());

	TestTrue(TEXT("Apply is undoable"), GEditor && GEditor->UndoTransaction());
	TestNotNull(TEXT("Undo restores Render to index 0"), Fixture.Base.Systems->SystemFragments[0].GetPtr<FFluxPrimeRenderSystem>());
	TestNotNull(TEXT("Undo restores Movement to index 7"), Fixture.Base.Systems->SystemFragments[7].GetPtr<FFluxPrimeMovementSystem>());
	return true;
}

#endif
