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

#include "Framework/Systems/FluxPrimeSnapshotSystem.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseStateMachineSystem.h"
#include "Generics/Systems/Ability/FluxPrimeBaseAbilitySystem.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationSystem.h"
#include "Generics/Systems/Animation/FluxPrimeBaseAnimationNotifySystem.h"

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
	Fixture.AddSystem<FFluxPrimeRenderSystem>(true, true);               // 0
	Fixture.AddSystem<FFluxPrimeVisualInterpolationSystem>(false, true); // 1
	Fixture.AddSystem<FFluxPrimeSnapshotSystem>(true, true);             // 2
	Fixture.AddSystem<FFluxPrimeBaseAbilitySystem>(true, false);         // 3
	Fixture.AddSystem<FFluxPrimeBaseAnimationNotifySystem>(true, true);  // 4
	Fixture.AddSystem<FFluxPrimeMovementSystem>(true, true);             // 5
	Fixture.AddSystem<FFluxPrimeAnimationSystem>(true, true);            // 6
	Fixture.AddSystem<FFluxPrimeMovementSystem>(true, true);             // 7
	Fixture.AddSystem<FFluxPrimeBaseStateMachineSystem>(true, true);     // 8

	const FFluxPrimeOrderPreview Preview = FFluxPrimeOrderingService::PreviewSystemOrder(Fixture.Context);
	TestTrue(TEXT("Rank 5 prerequisites are valid"), Preview.bSucceeded);
	TestTrue(TEXT("Shared order preserves both prerequisites and places animation before snapshot on both roles"),
		Preview.Order == TArray<int32>{8, 5, 7, 6, 4, 3, 2, 1, 0});
	TestTrue(TEXT("Preview leaves snapshot in its original slot"),
		Fixture.Base.Systems->SystemFragments[2].GetPtr<FFluxPrimeSnapshotSystem>() != nullptr);
	TestFalse(TEXT("Preview leaves the package clean"), Fixture.Base.Package->IsDirty());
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
	TestTrue(TEXT("Rejection identifies the source slot"), Preview.Error.Contains(TEXT("SystemFragments[2]")));
	Fixture.Base.Systems->SystemFragments[2].Reset();
	const FFluxPrimeOrderPreview Empty = FFluxPrimeOrderingService::PreviewSystemOrder(Fixture.Context);
	TestFalse(TEXT("An empty fragment also blocks preview"), Empty.bSucceeded);
	TestTrue(TEXT("Invalid input produces no partial order"), Empty.Order.IsEmpty());
	TestFalse(TEXT("Rejected previews leave the package clean"), Fixture.Base.Package->IsDirty());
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
	Fixture.AddSystem<FFluxPrimeSnapshotSystem>(true, true);
	Fixture.AddSystem<FFluxPrimeAnimationSystem>(true, true);

	const FFluxPrimeOrderPreview Preview = FFluxPrimeOrderingService::PreviewSystemOrder(Fixture.Context);
	FString Error;
	if (!TestTrue(TEXT("Apply succeeds"), FFluxPrimeOrderingService::ApplySystemOrder(Fixture.Context, Preview, Error)))
	{
		return false;
	}
	TestTrue(TEXT("Movement now runs first"),
		Fixture.Base.Systems->SystemFragments[0].GetPtr<FFluxPrimeMovementSystem>() != nullptr);
	TestTrue(TEXT("Animation runs before snapshot"),
		Fixture.Base.Systems->SystemFragments[1].GetPtr<FFluxPrimeAnimationSystem>() != nullptr &&
		Fixture.Base.Systems->SystemFragments[2].GetPtr<FFluxPrimeSnapshotSystem>() != nullptr);
	TestTrue(TEXT("Render now runs last"),
		Fixture.Base.Systems->SystemFragments[3].GetPtr<FFluxPrimeRenderSystem>() != nullptr);

	TestTrue(TEXT("Apply is undoable"), GEditor && GEditor->UndoTransaction());
	TestTrue(TEXT("Undo restores render first"),
		Fixture.Base.Systems->SystemFragments[0].GetPtr<FFluxPrimeRenderSystem>() != nullptr);
	TestTrue(TEXT("Undo restores animation last"),
		Fixture.Base.Systems->SystemFragments[3].GetPtr<FFluxPrimeAnimationSystem>() != nullptr);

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

#endif
